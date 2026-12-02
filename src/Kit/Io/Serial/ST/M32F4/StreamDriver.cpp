/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "StreamDriver.h"
#include "Kit/System/Api.h"

///
using namespace Kit::Io::Serial::ST::M32F4;

#define ENTER_CRITICAL_SECTION()              \
    do                                        \
    {                                         \
        Kit::System::suspendScheduling();     \
        Bsp_NVIC_disable_irq( m_uartIrqNum ); \
    }                                         \
    while ( 0 )
#define EXIT_CRITICAL_SECTION()              \
    do                                       \
    {                                        \
        Bsp_NVIC_enable_irq( m_uartIrqNum ); \
        Kit::System::resumeScheduling();     \
    }                                        \
    while ( 0 )

////////////////////////
StreamDriverBase::StreamDriverBase( Kit::Container::RingBuffer<uint8_t>& txBuffer,
                                    Kit::Container::RingBuffer<uint8_t>& rxBuffer,
                                    pUART_CallbackTypeDef                txCallback,
                                    pUART_RxEventCallbackTypeDef         rxEventCallback,
                                    pUART_CallbackTypeDef                errorCallback ) noexcept
    : m_uartHdl( nullptr )
    , m_txCallback( txCallback )
    , m_rxEventCallback( rxEventCallback )
    , m_errorCallback( errorCallback )
    , m_txWaiterPtr( nullptr )
    , m_rxWaiterPtr( nullptr )
    , m_uartIrqNum( static_cast<IRQn_Type>( 0 ) )
    , m_txBuffer( txBuffer )
    , m_rxBuffer( rxBuffer )
    , m_errCount( 0 )
    , m_txSize( 0 )
    , m_rxActive( false )
{
}


////////////////////////
bool StreamDriverBase::start( IRQn_Type           uartIrqNum,
                              UART_HandleTypeDef* uartHdl ) noexcept
{
    // Register ISR callbacks. Roll back earlier registrations if any later registration fails.
    if ( HAL_UART_RegisterCallback( uartHdl, HAL_UART_TX_COMPLETE_CB_ID, m_txCallback ) != HAL_OK )
    {
        return false;
    }
    if ( HAL_UART_RegisterRxEventCallback( uartHdl, m_rxEventCallback ) != HAL_OK )
    {
        HAL_UART_UnRegisterCallback( uartHdl, HAL_UART_TX_COMPLETE_CB_ID );
        return false;
    }
    if ( HAL_UART_RegisterCallback( uartHdl, HAL_UART_ERROR_CB_ID, m_errorCallback ) != HAL_OK )
    {
        HAL_UART_UnRegisterRxEventCallback( uartHdl );
        HAL_UART_UnRegisterCallback( uartHdl, HAL_UART_TX_COMPLETE_CB_ID );
        return false;
    }

    // Housekeeping
    m_uartHdl    = uartHdl;
    m_uartIrqNum = uartIrqNum;
    m_errCount   = 0;
    m_txBuffer.clearTheBuffer();
    m_rxBuffer.clearTheBuffer();

    // The HAL expects a 'flat' buffer (not a ring buffer) - so we have to
    // extract the 'flat portion' of ring buffer to pass to the HAL.
    unsigned availBytes = 0;
    uint8_t* rxPtr      = m_rxBuffer.peekNextAddItems( availBytes );

    // Start the receiver
    m_rxActive = true;
    HAL_UARTEx_ReceiveToIdle_IT( m_uartHdl, rxPtr, availBytes );
    return true;
}

void StreamDriverBase::stop( void ) noexcept
{
    // Nothing to do if not started
    if ( m_uartHdl == nullptr )
    {
        return;
    }

    // Stop any in-progress transactions
    HAL_UART_Abort_IT( m_uartHdl );

    // HAL restores its default callbacks for this handle
    HAL_UART_UnRegisterCallback( m_uartHdl, HAL_UART_TX_COMPLETE_CB_ID );
    HAL_UART_UnRegisterRxEventCallback( m_uartHdl );
    HAL_UART_UnRegisterCallback( m_uartHdl, HAL_UART_ERROR_CB_ID );

    // Mark the driver as stopped BEFORE releasing the blocked clients (if there
    // are any) so that a released client sees that the driver was stopped
    ENTER_CRITICAL_SECTION();
    Kit::System::Thread* txWaiter = m_txWaiterPtr;
    Kit::System::Thread* rxWaiter = m_rxWaiterPtr;
    m_txWaiterPtr                 = nullptr;
    m_rxWaiterPtr                 = nullptr;
    m_uartHdl                     = nullptr;
    EXIT_CRITICAL_SECTION();

    // Free up any blocked clients
    if ( txWaiter )
    {
        txWaiter->signal();
    }
    if ( rxWaiter )
    {
        rxWaiter->signal();
    }
}


////////////////////////
bool StreamDriverBase::write( const void* data, Kit::Type::SSize_T numBytesToTx ) noexcept
{
    // Fail the write if the driver has not been started
    if ( m_uartHdl == nullptr )
    {
        return false;
    }

    // Do nothing if no data needs to be transmitted
    if ( numBytesToTx == 0 )
    {
        return true;
    }

    // Loop until all data has been transferred to the outbound buffer.  Note:
    // Only a caller that can block (i.e. a Kit thread after the scheduler has
    // been started) can write more than what fits in the buffer.
    Kit::System::Thread* myThread = Kit::System::getBlockableThread();
    uint8_t*             ptr      = (uint8_t*)data;
    for ( ;; )
    {
        // Transfer my data to the outbound buffer
        while ( numBytesToTx )
        {
            // Populate Ring Buffer
            bool result = m_txBuffer.add( *ptr );

            // Get the next byte if my Ring Buffer was not full
            if ( result )
            {
                ptr++;
                numBytesToTx--;
            }

            // Ring Buffer is full -->skip to transmitting
            else
            {
                break;
            }
        }

        // INTERRUPT/CRITICAL SECTION: Register as the waiter (if not all my
        // outbound data fits in the buffer) and start transmitting (if there is
        // no 'transmit in progress').  NOTE: Once I am the registered waiter the
        // driver can be stopped (from another thread) - so the UART MUST NOT be
        // accessed after the critical section (until I have been released).
        ENTER_CRITICAL_SECTION();
        if ( m_uartHdl == nullptr )
        {
            EXIT_CRITICAL_SECTION();
            return false;
        }
        if ( numBytesToTx && myThread != nullptr )
        {
            m_txWaiterPtr = myThread;
        }
        if ( ( HAL_UART_GetState( m_uartHdl ) & HAL_UART_STATE_BUSY_TX ) != HAL_UART_STATE_BUSY_TX )
        {
            // The HAL expects a 'flat' buffer (not a ring buffer) - so we have to
            // extract the 'flat portion' of ring buffer to pass to the HAL.
            uint8_t* txPtr = m_txBuffer.peekNextRemoveItems( m_txSize );
            if ( txPtr )
            {
                HAL_UART_Transmit_IT( m_uartHdl, txPtr, m_txSize );
            }
        }
        EXIT_CRITICAL_SECTION();

        // Wait (if necessary) for buffer to be transmitted/drained
        if ( numBytesToTx )
        {
            // Fail the write if I can't block (the queued bytes are still transmitted)
            if ( myThread == nullptr )
            {
                return false;
            }

            Kit::System::Thread::wait();

            // Fail the write if the driver was stopped while I was waiting
            if ( m_uartHdl == nullptr )
            {
                return false;
            }
        }

        // All done -->exit outer loop
        else
        {
            break;
        }
    }

    return true;
}

void StreamDriverBase::su_onTransmitComplete( UART_HandleTypeDef* handle ) noexcept
{
    // Ignore callbacks not belonging to my UART
    if ( handle != m_uartHdl )
    {
        return;
    }

    // Remove the transmitted bytes from TX FIFO and check if there still more data to transmit
    m_txBuffer.removeElements( m_txSize );
    uint8_t* txPtr = m_txBuffer.peekNextRemoveItems( m_txSize );

    // Start a new transmit if the TX FIFO is NOT empty
    if ( txPtr != nullptr )
    {
        // Start transmitting
        HAL_UART_Transmit_IT( m_uartHdl, txPtr, m_txSize );
    }

    // By definition if I get here - there is space available in the TX FIFO.
    // Unblock waiting client (if there is one) now that there is space in the FIFO
    if ( m_txWaiterPtr )
    {
        int result    = m_txWaiterPtr->su_signal();
        m_txWaiterPtr = nullptr;
        Bsp_yield_on_exit( result );
    }
}

///////////////////////////////////////////////////////////////////////////////

bool StreamDriverBase::available( void ) const noexcept
{
    if ( m_uartHdl != nullptr )
    {
        ENTER_CRITICAL_SECTION();
        unsigned count = m_rxBuffer.getNumItems();
        EXIT_CRITICAL_SECTION();

        return count > 0;
    }

    return false;
}


size_t StreamDriverBase::getRXErrorsCounts( bool clearCount ) noexcept
{
    // The UART IRQ number is only valid - and the ISR can only update the
    // counter - while the driver is started
    bool started = m_uartHdl != nullptr;

    // INTERRUPT/CRITICAL SECTION: Get RX Framing Error counts
    if ( started )
    {
        ENTER_CRITICAL_SECTION();
    }
    size_t count = m_errCount;
    if ( clearCount )
    {
        m_errCount = 0;
    }
    if ( started )
    {
        EXIT_CRITICAL_SECTION();
    }

    return count;
}


bool StreamDriverBase::read( void* data, Kit::Type::SSize_T maxBytes, Kit::Type::SSize_T& numBytesRx ) noexcept
{
    numBytesRx = 0;

    // Return an error if the drive has not yet been started
    if ( m_uartHdl == nullptr )
    {
        return false;
    }

    // Do nothing if the app is requesting zero bytes to read
    if ( maxBytes == 0 )
    {
        return true;
    }

    // Block if there is no data available.  Note: Only a caller that can block
    // (i.e. a Kit thread after the scheduler has been started) can wait for
    // data - other callers can only read data that is already in the inbound
    // buffer.
    // NOTE: A RX Error has the potential to unblock the reader WHILE the RX FIFO is still empty
    Kit::System::Thread* myThread = Kit::System::getBlockableThread();
    for ( ;; )
    {
        ENTER_CRITICAL_SECTION();
        if ( m_rxBuffer.getNumItems() == 0 )
        {
            // Fail the read if I can't block, or if the driver has been stopped
            // (i.e. there is no callback left to wake me up)
            if ( myThread == nullptr || m_uartHdl == nullptr )
            {
                EXIT_CRITICAL_SECTION();
                return false;
            }

            m_rxWaiterPtr = myThread;
            EXIT_CRITICAL_SECTION();

            // Wait for incoming byte
            Kit::System::Thread::wait();

            // Fail the read if the driver was stopped while I was waiting
            if ( m_uartHdl == nullptr )
            {
                return false;
            }
        }
        else
        {
            EXIT_CRITICAL_SECTION();
            break;
        }
    }

    // Housekeeping
    uint8_t  byteIn;
    uint8_t* ptr = (uint8_t*)data;

    // Read as much a possible (at this point there is at least one byte in the inbound buffer)
    while ( maxBytes )
    {
        // Get the next byte from the inbound buffer
        bool result = m_rxBuffer.remove( byteIn );

        // Copy the inbound byte to the client's data buffer
        if ( result )
        {
            *ptr++ = byteIn;
            numBytesRx++;
            maxBytes--;

            // NOW that there is some room in the FIFO - restart the Receiver if
            // it was disabled due to the FIFO being full (unless the driver was
            // stopped while I was reading)
            ENTER_CRITICAL_SECTION();
            if ( m_rxActive == false && m_uartHdl != nullptr )
            {
                unsigned availBytes = 0;
                m_rxActive          = true;
                uint8_t* rxPtr      = m_rxBuffer.peekNextAddItems( availBytes );

                HAL_UARTEx_ReceiveToIdle_IT( m_uartHdl, rxPtr, availBytes );
                EXIT_CRITICAL_SECTION();  // Note: The Critical section MUST include the call to HAL_UARTEx_ReceiveToIdle_IT()
            }
            else
            {
                EXIT_CRITICAL_SECTION();
            }
        }

        // No data (or no more data) is available -->exit the loop
        else
        {
            break;
        }
    }


    // Always return success
    return true;
}

void StreamDriverBase::su_onRxEvent( UART_HandleTypeDef* handle, uint16_t bytesReceived ) noexcept
{
    // Ignore callbacks not belonging to my UART
    if ( handle == m_uartHdl )
    {
        su_rxDataAndErrorIsr( bytesReceived );
    }
}

void StreamDriverBase::su_onError( UART_HandleTypeDef* handle ) noexcept
{
    // Ignore callbacks not belonging to my UART
    if ( handle == m_uartHdl )
    {
        // The HAL only calls this callback after it has latched the error(s)
        // in the handle - and it has already cleared the hardware error flags
        m_errCount++;

        // A blocking error (i.e. an overrun) aborts the reception without the
        // HAL reporting the bytes already received into my FIFO - which
        // includes the still-valid byte that was in the data register.  Commit
        // them before restarting the receiver.  Other errors leave the reception
        // running (its bytes are reported by the next receive event).  Note: if
        // the HAL has already reported a completed reception (that filled the
        // FIFO) the receiver is not active and there is nothing to commit.
        uint16_t bytesReceived = 0;
        if ( m_rxActive && handle->RxState == HAL_UART_STATE_READY )
        {
            bytesReceived = static_cast<uint16_t>( handle->RxXferSize - handle->RxXferCount );
        }
        su_rxDataAndErrorIsr( bytesReceived );
    }
}

void StreamDriverBase::su_rxDataAndErrorIsr( uint16_t bytesReceived ) noexcept
{
    // Update the FIFO's meta data for the received data
    m_rxBuffer.addElements( bytesReceived );

    // unblock waiting client (if there is one) now that I have least one byte
    if ( m_rxWaiterPtr )
    {
        int result    = m_rxWaiterPtr->su_signal();
        m_rxWaiterPtr = nullptr;
        Bsp_yield_on_exit( result );
    }

    // Restart the Receiver if there is space in the RX FIFO
    if ( !m_rxBuffer.isFull() )
    {
        unsigned availBytes = 0;
        m_rxActive          = true;
        uint8_t* rxPtr      = m_rxBuffer.peekNextAddItems( availBytes );
        HAL_UARTEx_ReceiveToIdle_IT( m_uartHdl, rxPtr, availBytes );
    }
    else
    {
        m_rxActive = false;
    }
}
