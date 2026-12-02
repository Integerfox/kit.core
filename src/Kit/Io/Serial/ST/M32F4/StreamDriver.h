#ifndef KIT_IO_SERIAL_ST_M32F4_STREAMDRIVER_H_
#define KIT_IO_SERIAL_ST_M32F4_STREAMDRIVER_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/Bsp/Api.h"
#include "Kit/Container/RingBuffer.h"
#include "Kit/System/Thread.h"
#include "Kit/Io/Types.h"
#include <atomic>
#include <cstdint>

#if !defined( USE_HAL_UART_REGISTER_CALLBACKS ) || ( USE_HAL_UART_REGISTER_CALLBACKS != 1 )
#error "StreamDriver requires USE_HAL_UART_REGISTER_CALLBACKS enabled"
#endif


///
namespace Kit {
///
namespace Io {
///
namespace Serial {
///
namespace ST {
///
namespace M32F4 {

/** This abstract base class implements a non-busy-wait blocking Transmit/Receive
    Stream UART driver with a SOFTWARE FIFO.  The concrete StreamDriver<INSTANCE>
    child class routes the HAL UART callbacks to the started driver instance.

    This driver ASSUMES that at most there is only ONE client (per TX/RX operations)
    attempting to use the driver at any given time.  The TX and RX clients can
    be different clients/threads.

    It is okay to call the start(), stop(), write() from  different threads -
    but the calls CANNOT be concurrent.  It is the application's  responsibility
    to provide additional thread-safety/concurrence protection.  The exception
    is stop(): it can be called while other thread(s) are blocked in read()
    and/or write() - the blocked calls are released and return false.

    Callback registration is automatic.  The application must not replace the
    driver's HAL UART callbacks while the driver is started.
 */
class StreamDriverBase
{
protected:
    /** Constructor. Note: The driver does not begin operating until start() is
        called.

        @param txBuffer         Transmit software FIFO
        @param rxBuffer         Receive software FIFO
        @param txCallback       HAL transmit-complete callback
        @param rxEventCallback  HAL receive-event callback
        @param errorCallback    HAL error callback
     */
    StreamDriverBase( Kit::Container::RingBuffer<uint8_t>& txBuffer,
                      Kit::Container::RingBuffer<uint8_t>& rxBuffer,
                      pUART_CallbackTypeDef                txCallback,
                      pUART_RxEventCallbackTypeDef         rxEventCallback,
                      pUART_CallbackTypeDef                errorCallback ) noexcept;

public:
    /// Destructor
    virtual ~StreamDriverBase() noexcept = default;

public:
    /** This method starts/enables the driver.  Note: The application is
        RESPONSIBLE for performing the low level initialization (Baud Rate,
        framing, etc.) of the UART BEFORE this method is called. For the
        application to change the Baud rate, framing, etc - it must first stop
        the driver and then restart it.  Calling start() on a started driver
        implicitly stops it first.  Returns false if the HAL callbacks could
        not be registered (e.g. the UART is not idle); the driver is left
        stopped.
     */
    virtual bool start( IRQn_Type           uartIrqNum,
                        UART_HandleTypeDef* uartHdl ) noexcept;

    /** This method will stop/disable the driver.  The driver can be restarted
        by call start() again.  The state of the contents of the outbound buffer
        and the byte(s) 'in transmit' when the driver is stop is undetermined.
        A client that is blocked in read() or write() is released, i.e. its
        call returns false.  Calling stop() on a driver that is not started
        does nothing.
     */
    virtual void stop( void ) noexcept;



public:
    /** Transmits the specified number of bytes.  The method does not return
        until all bytes have been transferred to the outbound buffer. The
        application CANNOT  assume that the byte(s) have been physically
        transmitted on the 'wire' when this method returns. The method returns
        true if successful; else false is returned (e.g. the driver is not
        started or was stopped while the method was blocked).  When an error is
        encounter there is no guaranty/information-available with  respect to
        how many (if any) bytes where transmitted.

        NOTE: Only a Kit thread can block - and only after the scheduler has
              been started.  When the caller can't block (i.e. it is not a Kit
              thread or the scheduler has not been started) the method fails if
              not all of the data fits in the outbound buffer; the data that
              did fit is still transmitted.
     */
    bool write( const void* data, Kit::Type::SSize_T numBytesToTx ) noexcept;


public:
    /** Receives at most the specified maximum number of bytes.  The actual
        number of bytes received is returned via 'numBytesRx'.  The method does
        not  return until at least one byte is available in the inbound buffer.
        The  method returns true if successful; else false is returned (e.g.
        the driver is not started or was stopped while the method was blocked).

        NOTE: Only a Kit thread can block - and only after the scheduler has
              been started.  When the caller can't block (i.e. it is not a Kit
              thread or the scheduler has not been started) the method fails if
              there is no data in the inbound buffer.

        NOTE: RX errors are NOT reported to the reader.  A byte received with
              a parity, noise, or framing error is still put into the inbound
              buffer.  An overrun error loses the incoming byte(s) that arrived
              while the UART's data register was full; the bytes received
              before the overrun are still put into the inbound buffer.
              A free running counter is maintained of the number of RX error
              events (see getRXErrorsCounts()).
     */
    bool read( void* data, Kit::Type::SSize_T maxBytes, Kit::Type::SSize_T& numBytesRx ) noexcept;


    /** This method returns true if at least one byte is available in the
        inbound buffer.
     */
    bool available( void ) const noexcept;


    /** This method returns and optionally clears the driver's RX error
        counter, i.e. the number of RX error events (parity, noise, framing,
        and/or overrun) reported by the HAL.  The counter is cleared when the
        driver is started.
     */
    size_t getRXErrorsCounts( bool clearCount = true ) noexcept;

protected:
    /// Handle a completed transmit interrupt (ISR context)
    void su_onTransmitComplete( UART_HandleTypeDef* handle ) noexcept;

    /// Handle a receive event interrupt (ISR context)
    void su_onRxEvent( UART_HandleTypeDef* handle, uint16_t bytesReceived ) noexcept;

    /// Handle an error interrupt (ISR context)
    void su_onError( UART_HandleTypeDef* handle ) noexcept;

    /// Helper method: Commit received data, wake the reader, and restart the receiver (ISR context)
    void su_rxDataAndErrorIsr( uint16_t bytesReceived ) noexcept;

protected:
    /// Prevent copying and moving
    StreamDriverBase( const StreamDriverBase& )            = delete;
    StreamDriverBase& operator=( const StreamDriverBase& ) = delete;
    StreamDriverBase( StreamDriverBase&& )                 = delete;
    StreamDriverBase& operator=( StreamDriverBase&& )      = delete;

protected:
    /// Handle to my low level hardware
    UART_HandleTypeDef* m_uartHdl;

    /// HAL transmit-complete callback
    pUART_CallbackTypeDef m_txCallback;

    /// HAL receive-event callback
    pUART_RxEventCallbackTypeDef m_rxEventCallback;

    /// HAL error callback
    pUART_CallbackTypeDef m_errorCallback;

    /// Handle of the blocked TX client thread (if there is one)
    Kit::System::Thread* m_txWaiterPtr;

    /// Handle of the blocked RX client thread (if there is one)
    Kit::System::Thread* m_rxWaiterPtr;

    /// IRQ number of the UART being used
    IRQn_Type m_uartIrqNum;

    /// Transmit buffer
    Kit::Container::RingBuffer<uint8_t>& m_txBuffer;

    /// Receive buffer
    Kit::Container::RingBuffer<uint8_t>& m_rxBuffer;

    /// A Receive error was encountered
    size_t m_errCount;

    /// Number of bytes requested to be transmitted by the HAL
    unsigned m_txSize;

    /// Receive state
    bool m_rxActive;
};

/** Use a distinct INSTANCE value for each concurrently started driver,
    e.g. the UART peripheral base address.
 */
template <uintptr_t INSTANCE>
class StreamDriver : public StreamDriverBase
{
public:
    /// Constructor.  See StreamDriverBase for the parameter requirements.
    StreamDriver( Kit::Container::RingBuffer<uint8_t>& txBuffer,
                  Kit::Container::RingBuffer<uint8_t>& rxBuffer ) noexcept
        : StreamDriverBase( txBuffer, rxBuffer, su_txCallback, su_rxEventCallback, su_errorCallback )
    {
    }

    /** Destructor.  Stops the driver.  Note: The application must ensure that
        no client is blocked in read()/write() when the driver is destroyed,
        e.g. by stopping the driver and waiting for the clients to return.
     */
    ~StreamDriver() noexcept override { stop(); }

    /// See StreamDriverBase::start()
    bool start( IRQn_Type           uartIrqNum,
                UART_HandleTypeDef* uartHdl ) noexcept override
    {
        stop();

        // Publish the instance first: the base starts the receiver before returning.
        g_instance = this;
        if ( !StreamDriverBase::start( uartIrqNum, uartHdl ) )
        {
            g_instance = nullptr;
            return false;
        }
        return true;
    }

    /// See StreamDriverBase::stop()
    void stop() noexcept override
    {
        StreamDriver* expected = this;
        g_instance.compare_exchange_strong( expected, nullptr );
        StreamDriverBase::stop();
    }

private:
    /// HAL transmit-complete callback (ISR context)
    static void su_txCallback( UART_HandleTypeDef* handle )
    {
        StreamDriver* instance = g_instance;
        if ( instance )
        {
            instance->su_onTransmitComplete( handle );
        }
    }
    /// HAL receive-event callback (ISR context)
    static void su_rxEventCallback( UART_HandleTypeDef* handle, uint16_t bytesReceived )
    {
        StreamDriver* instance = g_instance;
        if ( instance )
        {
            instance->su_onRxEvent( handle, bytesReceived );
        }
    }
    /// HAL error callback (ISR context)
    static void su_errorCallback( UART_HandleTypeDef* handle )
    {
        StreamDriver* instance = g_instance;
        if ( instance )
        {
            instance->su_onError( handle );
        }
    }
    /// Started driver that receives this INSTANCE's HAL callbacks
    static std::atomic<StreamDriver*> g_instance;
};

template <uintptr_t INSTANCE>
std::atomic<StreamDriver<INSTANCE>*> StreamDriver<INSTANCE>::g_instance( nullptr );


}  // end namespaces
}
}
}
}
#endif  // end header latch
