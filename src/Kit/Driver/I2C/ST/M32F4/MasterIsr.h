#ifndef KIT_DRIVER_I2C_ST_M32F4_MASTERISR_H_
#define KIT_DRIVER_I2C_ST_M32F4_MASTERISR_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */


#include "Kit/Driver/I2C/IMaster.h"
#include "Kit/Bsp/Api.h"
#include "Kit/System/BSemaphore.h"
#include <atomic>
#include <cstdint>

#if !defined( USE_HAL_I2C_REGISTER_CALLBACKS ) || ( USE_HAL_I2C_REGISTER_CALLBACKS != 1 )
#error "MasterIsr requires USE_HAL_I2C_REGISTER_CALLBACKS enabled"
#endif

///
namespace Kit {
///
namespace Driver {
///
namespace I2C {
///
namespace ST {
///
namespace M32F4 {

static constexpr uint32_t DEFAULT_TIMEOUT_MS = 1000;

/** Concrete synchronous I2C master using STM32F4 HAL interrupt transfers.

    The 'i2cHandle' must be a pointer to a fully initialized
    I2C_HandleTypeDef (e.g., &hi2c1 from CubeMX).
    The application is responsible for ensuring that no two drivers use
    the same I2C handle concurrently. Duplicate handles are not checked.

    The application must enable the I2C event and error interrupts, forward
    them to the HAL IRQ handlers. Callback registration is automatic.
    Transactions must run in thread context with interrupts configured to
    permit ISR-safe semaphore operations. On an RTOS, scheduling must be
    enabled. The driver waits on a Kit binary semaphore for completion.
 */
class MasterIsrBase : public IMaster
{
protected:
    /** Constructor.

        @param i2cHandle  Pointer to the STM32 HAL I2C handle.  Must not be
                          nullptr.  Must remain valid for the lifetime of
                          this object.
        @param timeoutMs  Maximum transaction duration in milliseconds.
     */
    MasterIsrBase( I2C_HandleTypeDef*   i2cHandle,
                   uint32_t             timeoutMs,
                   pI2C_CallbackTypeDef txCallback,
                   pI2C_CallbackTypeDef rxCallback,
                   pI2C_CallbackTypeDef errorCallback ) noexcept;


public:
    /// See Kit::Driver::IStart.  Note: Called by the child class - but only when the driver is NOT yet started.
    bool start( void* startArgs = nullptr ) noexcept override;

    /// See Kit::Driver::IStop.  Note: Called by the child class - but only when the driver is started.
    void stop() noexcept override;


public:
    /// See Kit::Driver::I2C::IMaster
    Result_T writeToDevice( uint8_t     device7BitAddress,
                            uint16_t    numBytesToTransmit,
                            const void* srcData,
                            bool        noStop     = false,
                            uint8_t     numRetries = 0 ) noexcept override;

    /// See Kit::Driver::I2C::IMaster
    Result_T readFromDevice( uint8_t  device7BitAddress,
                             uint16_t numBytesToRead,
                             void*    dstData,
                             bool     noStop     = false,
                             uint8_t  numRetries = 0 ) noexcept override;

    /// See Kit::Driver::I2C::IMaster
    Result_T writeToReadFromDevice( uint8_t     device7BitAddr,
                                    uint16_t    numBytesToTransmit,
                                    const void* srcData,
                                    uint16_t    numBytesToRead,
                                    void*       dstData,
                                    uint8_t     numRetries = 0 ) noexcept override;

    /// See Kit::Driver::I2C::IMaster. When stopped, returns the current setting without changing it.
    size_t setBaudRate( size_t newBaudRateHz ) noexcept override;

    /// See Kit::Driver::I2C::IMaster. When stopped, returns the current setting without changing it.
    uint32_t setTransactionTimeout( uint32_t maxTimeMs ) noexcept override;

protected:
    /// Handle a completed transmit interrupt.
    void su_onTransmitComplete( I2C_HandleTypeDef* handle ) noexcept;

    /// Handle a completed receive interrupt.
    void su_onReceiveComplete( I2C_HandleTypeDef* handle ) noexcept;

    /// Handle an error interrupt.
    void su_onError( I2C_HandleTypeDef* handle ) noexcept;

protected:
    Result_T transfer( uint8_t address, uint16_t txSize, const void* txData, uint16_t rxSize, void* rxData, bool noStop, uint8_t retries ) noexcept;
    void     recover() noexcept;
    bool     registerCallbacks() noexcept;
    void     unregisterCallbacks() noexcept;

    MasterIsrBase( const MasterIsrBase& )            = delete;
    MasterIsrBase& operator=( const MasterIsrBase& ) = delete;
    MasterIsrBase( MasterIsrBase&& )                 = delete;
    MasterIsrBase& operator=( MasterIsrBase&& )      = delete;

    I2C_HandleTypeDef*   m_i2cHandle;  //!< Pointer to STM32 HAL I2C handle
    pI2C_CallbackTypeDef m_txCallback;
    pI2C_CallbackTypeDef m_rxCallback;
    pI2C_CallbackTypeDef m_errorCallback;
    Kit::System::BSemaphore m_completion;
    uint32_t             m_timeoutMs;
    std::atomic<bool>    m_started;
    std::atomic<bool>    m_busHeld;
    std::atomic<bool>    m_pending;
    std::atomic<Result_T> m_result;
    uint8_t*             m_rxData;
    uint16_t             m_rxSize;
    uint16_t             m_address;
    uint16_t             m_txSize;
    bool                 m_readPhase;
};

/** Use a distinct INSTANCE value for each concurrently started driver. */
template <uintptr_t INSTANCE>
class MasterIsr : public MasterIsrBase
{
public:
    explicit MasterIsr( I2C_HandleTypeDef* handle, uint32_t timeoutMs = DEFAULT_TIMEOUT_MS ) noexcept
        : MasterIsrBase( handle, timeoutMs, su_txCallback, su_rxCallback, su_errorCallback )
    {
    }

    ~MasterIsr() noexcept override { stop(); }

    bool start( void* startArgs = nullptr ) noexcept override
    {
        if ( !m_started )
        {
            if ( MasterIsrBase::start( startArgs ) )
            {
                g_instance = this;
                m_started  = true;
            }
        }
        return m_started;
    }

    void stop() noexcept override
    {
        if ( m_started )
        {
            g_instance = nullptr;
            MasterIsrBase::stop();
            m_started = false;
        }
    }

private:
    static void su_txCallback( I2C_HandleTypeDef* handle )
    {
        if ( g_instance )
        {
            g_instance->su_onTransmitComplete( handle );
        }
    }
    static void su_rxCallback( I2C_HandleTypeDef* handle )
    {
        if ( g_instance )
        {
            g_instance->su_onReceiveComplete( handle );
        }
    }
    static void su_errorCallback( I2C_HandleTypeDef* handle )
    {
        if ( g_instance )
        {
            g_instance->su_onError( handle );
        }
    }
    static MasterIsr* g_instance;
};

template <uintptr_t INSTANCE>
MasterIsr<INSTANCE>* MasterIsr<INSTANCE>::g_instance = nullptr;


}  // end namespaces
}
}
}
}
#endif  // end header latch
