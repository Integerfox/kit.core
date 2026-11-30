/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */


#include "MasterIsr.h"
#include "Kit/System/Assert.h"

///
//------------------------------------------------------------------------------
namespace Kit {
namespace Driver {
namespace I2C {
namespace ST {
namespace M32F4 {


//////////////////////////////////////////////////////////////////////////////
MasterIsrBase::MasterIsrBase( I2C_HandleTypeDef* i2cHandle, uint32_t timeoutMs, pI2C_CallbackTypeDef txCallback, pI2C_CallbackTypeDef rxCallback, pI2C_CallbackTypeDef errorCallback ) noexcept
    : m_i2cHandle( i2cHandle )
    , m_txCallback( txCallback )
    , m_rxCallback( rxCallback )
    , m_errorCallback( errorCallback )
    , m_rxData( nullptr )
    , m_timeoutMs( timeoutMs )
    , m_result( eERROR )
    , m_rxSize( 0 )
    , m_address( 0 )
    , m_txSize( 0 )
    , m_started( false )
    , m_busHeld( false )
    , m_pending( false )
    , m_readPhase( false )
{
    // The CubeMX-initialized handle must outlive the driver.
    KIT_SYSTEM_ASSERT( i2cHandle != nullptr );
}

bool MasterIsrBase::start( void* ) noexcept
{
    // Only install callbacks on an initialized, idle HAL handle.
    m_started = HAL_I2C_GetState( m_i2cHandle ) == HAL_I2C_STATE_READY;
    if ( m_started )
    {
        m_started = registerCallbacks();
    }
    return m_started;
}

void MasterIsrBase::stop() noexcept
{
    // Release a retained bus before removing the HAL callbacks.
    if ( m_busHeld )
    {
        recover();
    }
    unregisterCallbacks();
    m_started = false;
}

bool MasterIsrBase::registerCallbacks() noexcept
{
    // Roll back earlier registrations if any later registration fails.
    if ( HAL_I2C_RegisterCallback( m_i2cHandle, HAL_I2C_MASTER_TX_COMPLETE_CB_ID, m_txCallback ) != HAL_OK )
    {
        return false;
    }
    if ( HAL_I2C_RegisterCallback( m_i2cHandle, HAL_I2C_MASTER_RX_COMPLETE_CB_ID, m_rxCallback ) != HAL_OK )
    {
        HAL_I2C_UnRegisterCallback( m_i2cHandle, HAL_I2C_MASTER_TX_COMPLETE_CB_ID );
        return false;
    }
    if ( HAL_I2C_RegisterCallback( m_i2cHandle, HAL_I2C_ERROR_CB_ID, m_errorCallback ) != HAL_OK )
    {
        HAL_I2C_UnRegisterCallback( m_i2cHandle, HAL_I2C_MASTER_RX_COMPLETE_CB_ID );
        HAL_I2C_UnRegisterCallback( m_i2cHandle, HAL_I2C_MASTER_TX_COMPLETE_CB_ID );
        return false;
    }
    return true;
}

void MasterIsrBase::unregisterCallbacks() noexcept
{
    // HAL restores its default callbacks for this handle.
    HAL_I2C_UnRegisterCallback( m_i2cHandle, HAL_I2C_MASTER_TX_COMPLETE_CB_ID );
    HAL_I2C_UnRegisterCallback( m_i2cHandle, HAL_I2C_MASTER_RX_COMPLETE_CB_ID );
    HAL_I2C_UnRegisterCallback( m_i2cHandle, HAL_I2C_ERROR_CB_ID );
}

IMaster::Result_T MasterIsrBase::writeToDevice( uint8_t address, uint16_t size, const void* data, bool noStop, uint8_t retries ) noexcept
{
    // A write-only transfer has no receive phase.
    return transfer( address, size, data, 0, nullptr, noStop, retries );
}

IMaster::Result_T MasterIsrBase::readFromDevice( uint8_t address, uint16_t size, void* data, bool noStop, uint8_t retries ) noexcept
{
    // A read-only transfer has no transmit phase.
    return transfer( address, 0, nullptr, size, data, noStop, retries );
}

IMaster::Result_T MasterIsrBase::writeToReadFromDevice( uint8_t address, uint16_t txSize, const void* txData, uint16_t rxSize, void* rxData, uint8_t retries ) noexcept
{
    // A combined transaction requires both phases and ends with a stop.
    if ( txSize == 0 || rxSize == 0 )
    {
        return m_started ? eERROR : eNOT_STARTED;
    }
    return transfer( address, txSize, txData, rxSize, rxData, false, retries );
}

IMaster::Result_T MasterIsrBase::transfer( uint8_t address, uint16_t txSize, const void* txData, uint16_t rxSize, void* rxData, bool noStop, uint8_t retries ) noexcept
{
    // Reject invalid requests before passing buffers or addresses to HAL.
    if ( !m_started )
    {
        return eNOT_STARTED;
    }
    if ( address > 0x7f ||
         ( txSize == 0 && rxSize == 0 ) || ( txSize && !txData ) || ( rxSize && !rxData ) )
    {
        return eERROR;
    }

    // HAL expects the address shifted left and retains the buffers until completion.
    m_address = static_cast<uint16_t>( address ) << 1;
    m_rxData  = static_cast<uint8_t*>( rxData );
    m_rxSize  = rxSize;
    m_txSize  = txSize;

    // Recovery releases a retained bus, so a retry would lose the prior no-stop context.
    bool continuesHeldBus = m_busHeld;

    for ( unsigned attempt = 0; attempt <= retries; ++attempt )
    {
        m_readPhase = txSize == 0;
        m_result    = eERROR;
        m_pending   = true;

        // HAL can return HAL_BUSY without updating ErrorCode, so clear any stale error first.
        m_i2cHandle->ErrorCode = HAL_I2C_ERROR_NONE;

        // A retained bus needs OTHER to force a repeated start; combined transfers retain it for the read phase.
        uint32_t          options = m_busHeld ? ( noStop || ( txSize && rxSize ) ? I2C_OTHER_FRAME : I2C_OTHER_AND_LAST_FRAME )
                                              : ( noStop || ( txSize && rxSize ) ? I2C_FIRST_FRAME : I2C_FIRST_AND_LAST_FRAME );
        HAL_StatusTypeDef status  = txSize
                                        ? HAL_I2C_Master_Seq_Transmit_IT( m_i2cHandle, m_address, const_cast<uint8_t*>( static_cast<const uint8_t*>( txData ) ), m_txSize, options )
                                        : HAL_I2C_Master_Seq_Receive_IT( m_i2cHandle, m_address, m_rxData, m_rxSize, options );

        // A failed HAL start has no completion callback to wait for.
        if ( status != HAL_OK )
        {
            m_pending      = false;
            uint32_t error = HAL_I2C_GetError( m_i2cHandle );
            m_result       = ( error & HAL_I2C_ERROR_TIMEOUT ) ? eTIMEOUT : eERROR;
        }
        else
        {
            bool completed;
            if ( m_timeoutMs == UINT32_MAX )
            {
                m_completion.wait();
                completed = true;
            }
            else
            {
                completed = m_completion.timedWait( m_timeoutMs );
            }
            if ( !completed )
            {
                // Claim the pending transfer before disabling its interrupts and recovering.
                if ( m_pending.exchange( false ) )
                {
                    m_result = eTIMEOUT;
                    __HAL_I2C_DISABLE_IT( m_i2cHandle, I2C_IT_EVT | I2C_IT_BUF | I2C_IT_ERR );
                    recover();
                }
                else
                {
                    // The callback claimed the transfer first; consume its imminent signal.
                    m_completion.wait();
                }
            }
        }

        // A completed callback published the result before signaling the semaphore.
        Result_T result = m_result;
        if ( result == eSUCCESS )
        {
            m_busHeld = noStop;
            return result;
        }
        // HAL does not issue a STOP after a bus error, so check the hardware's master ownership too.
        if ( m_busHeld || ( m_i2cHandle->Instance->SR2 & I2C_SR2_MSL ) != 0 )
        {
            recover();
        }

        // Only arbitration loss and timeout retry the entire transaction.
        if ( ( result != eLOST_ARB && result != eTIMEOUT ) || attempt == retries || !m_started || continuesHeldBus )
        {
            return result;
        }
    }
    return eERROR;
}

void MasterIsrBase::su_onTransmitComplete( I2C_HandleTypeDef* handle ) noexcept
{
    // Ignore callbacks not belonging to the pending transmit phase.
    if ( handle != m_i2cHandle || !m_pending || m_readPhase )
    {
        return;
    }
    if ( m_rxSize )
    {
        // Begin the read from the ISR to keep the combined transaction uninterrupted.
        m_busHeld   = true;
        m_readPhase = true;
        if ( HAL_I2C_Master_Seq_Receive_IT( handle, m_address, m_rxData, m_rxSize, I2C_OTHER_AND_LAST_FRAME ) != HAL_OK )
        {
            su_complete( ( HAL_I2C_GetError( handle ) & HAL_I2C_ERROR_TIMEOUT ) ? eTIMEOUT : eERROR );
        }
    }
    else
    {
        // A write-only transaction is complete and can wake the caller.
        su_complete( eSUCCESS );
    }
}

void MasterIsrBase::su_onReceiveComplete( I2C_HandleTypeDef* handle ) noexcept
{
    // Publish completion only for the active read phase.
    if ( handle == m_i2cHandle && m_readPhase )
    {
        su_complete( eSUCCESS );
    }
}

void MasterIsrBase::su_onError( I2C_HandleTypeDef* handle ) noexcept
{
    // Ignore unrelated or late errors, then translate HAL's error flags.
    if ( handle != m_i2cHandle || !m_pending )
    {
        return;
    }
    uint32_t error = HAL_I2C_GetError( handle );
    su_complete( ( error & HAL_I2C_ERROR_ARLO )      ? eLOST_ARB
                 : ( error & HAL_I2C_ERROR_TIMEOUT ) ? eTIMEOUT
                 : ( error & HAL_I2C_ERROR_AF )      ? ( !m_readPhase && handle->XferCount < m_txSize ? eDATA_NACK : eNO_ACK )
                                                     : eERROR );
}

void MasterIsrBase::su_complete( Result_T result ) noexcept
{
    // Claim the transfer so that a concurrent timeout cannot also complete it.
    if ( m_pending.exchange( false ) )
    {
        m_result  = result;
        int yield = m_completion.su_signal();
        Bsp_yield_on_exit( yield );
    }
}

void MasterIsrBase::recover() noexcept
{
    // Abort an active master transfer first; HAL abort can complete synchronously.
    m_busHeld = false;
    if ( HAL_I2C_Master_Abort_IT( m_i2cHandle, m_address ) == HAL_OK )
    {
        return;
    }
    if ( HAL_I2C_GetState( m_i2cHandle ) == HAL_I2C_STATE_READY )
    {
        // A completed no-stop frame can leave the bus owned despite HAL being ready.
        if ( ( m_i2cHandle->Instance->SR2 & I2C_SR2_MSL ) != 0 )
        {
            SET_BIT( m_i2cHandle->Instance->CR1, I2C_CR1_STOP );
        }
        m_i2cHandle->PreviousState = 0;
        return;
    }

    // Reset an unrecoverable HAL state and restore callbacks reset by HAL initialization.
    if ( HAL_I2C_DeInit( m_i2cHandle ) != HAL_OK || HAL_I2C_Init( m_i2cHandle ) != HAL_OK || !registerCallbacks() )
    {
        MasterIsrBase::stop();
    }
}

size_t MasterIsrBase::setBaudRate( size_t rate ) noexcept
{
    constexpr size_t MAX_BAUD_RATE_HZ = 400000;

    // Reject requests that cannot be applied so the caller can detect them.
    if ( !m_started || rate == 0 || rate > MAX_BAUD_RATE_HZ || m_busHeld )
    {
        return SIZE_MAX;
    }

    // HAL masks the clock divider to 12 bits instead of rejecting an overflow.
    uint32_t coeff = rate <= 100000 ? 2u : ( m_i2cHandle->Init.DutyCycle == I2C_DUTYCYCLE_2 ? 3u : 25u );
    if ( ( HAL_RCC_GetPCLK1Freq() - 1u ) / ( static_cast<uint32_t>( rate ) * coeff ) + 1u > I2C_CCR_CCR )
    {
        return SIZE_MAX;
    }

    size_t previous = m_i2cHandle->Init.ClockSpeed;
    if ( rate != previous )
    {
        m_i2cHandle->Init.ClockSpeed = static_cast<uint32_t>( rate );
        if ( HAL_I2C_Init( m_i2cHandle ) != HAL_OK )
        {
            // A peripheral that cannot be restored to the previous clock is unusable.
            m_i2cHandle->Init.ClockSpeed = static_cast<uint32_t>( previous );
            if ( HAL_I2C_Init( m_i2cHandle ) != HAL_OK )
            {
                stop();
            }
            return SIZE_MAX;
        }
    }
    return previous;
}

uint32_t MasterIsrBase::setTransactionTimeout( uint32_t timeout ) noexcept
{
    // Zero is reserved as the error return value.
    if ( !m_started || timeout == 0 )
    {
        return 0;
    }

    // Cache the new timeout value
    uint32_t previous = m_timeoutMs;
    m_timeoutMs       = timeout;
    return previous;
}

}  // end namespaces
}
}
}
}
//------------------------------------------------------------------------------