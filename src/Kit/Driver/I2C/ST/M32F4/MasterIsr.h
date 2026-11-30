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


#include "kit_config.h"
#include "Kit/Driver/I2C/IMaster.h"
#include "Kit/Bsp/Api.h"
#include "Kit/System/BSemaphore.h"
#include <atomic>
#include <cstdint>

#if !defined( USE_HAL_I2C_REGISTER_CALLBACKS ) || ( USE_HAL_I2C_REGISTER_CALLBACKS != 1 )
#error "MasterIsr requires USE_HAL_I2C_REGISTER_CALLBACKS enabled"
#endif

/** Default maximum transaction duration, in milliseconds
 */
#ifndef OPTION_KIT_DRIVER_I2C_ST_M32F4_MASTER_ISR_DEFAULT_TIMEOUT_MS
#define OPTION_KIT_DRIVER_I2C_ST_M32F4_MASTER_ISR_DEFAULT_TIMEOUT_MS 1000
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

/** Concrete synchronous I2C master using STM32F4 HAL interrupt transfers.

    The 'i2cHandle' must be a pointer to a fully initialized
    I2C_HandleTypeDef (e.g., &hi2c1 from CubeMX).
    The application is responsible for ensuring that no two drivers use
    the same I2C handle concurrently. Duplicate handles are not checked.

    The application must enable the I2C event and error interrupts, forward
    them to the HAL IRQ handlers. Callback registration is automatic.
    Transactions must run in thread context after Kit scheduling has been
    enabled.  The I2C interrupt priorities must permit calling the Kit
    BSemaphore su_signal() method from the ISR.  The I2C event and error
    interrupts MUST have the same preemption priority, i.e. their handlers
    must not nest, because neither the driver's callbacks nor the ST HAL I2C
    IRQ handlers are re-entrant.  The driver waits on a Kit binary semaphore
    for completion.
 */
class MasterIsrBase : public IMaster
{
protected:
    /** Constructor.

        @param i2cHandle      Pointer to the STM32 HAL I2C handle.  Must not be
                              nullptr.  Must remain valid for the lifetime of
                              this object.
        @param timeoutMs      Maximum transaction duration in milliseconds.
                              UINT32_MAX means wait forever.
        @param txCallback     HAL master transmit-complete callback
        @param rxCallback     HAL master receive-complete callback
        @param errorCallback  HAL error callback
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

    /** See Kit::Driver::I2C::IMaster. The maximum rate is 400000 Hz. The minimum
        rate depends on the APB1 clock: approximately PCLK1 / 8190 Hz (e.g.
        ~5.9 kHz with a 48 MHz PCLK1).
     */
    size_t setBaudRate( size_t newBaudRateHz ) noexcept override;

    /// See Kit::Driver::I2C::IMaster
    uint32_t setTransactionTimeout( uint32_t maxTimeMs ) noexcept override;

protected:
    /// Handle a completed transmit interrupt.
    void su_onTransmitComplete( I2C_HandleTypeDef* handle ) noexcept;

    /// Handle a completed receive interrupt.
    void su_onReceiveComplete( I2C_HandleTypeDef* handle ) noexcept;

    /// Handle an error interrupt.
    void su_onError( I2C_HandleTypeDef* handle ) noexcept;

    /// Helper method: Complete the pending transfer, unless the waiting thread has already claimed it on timeout.
    void su_complete( Result_T result ) noexcept;

protected:
    /// Execute a transfer, including retries.  A zero 'txSize' or 'rxSize' omits that phase.
    Result_T transfer( uint8_t address, uint16_t txSize, const void* txData, uint16_t rxSize, void* rxData, bool noStop, uint8_t retries ) noexcept;

    /// Release the bus and return the HAL to a ready state.  Stops the driver if the peripheral cannot be reinitialized.
    void recover() noexcept;

    /// Register the HAL callbacks.  Partial registrations are rolled back on failure.
    bool registerCallbacks() noexcept;

    /// Restore the HAL default callbacks.
    void unregisterCallbacks() noexcept;

    /// Prevent copying and moving
    MasterIsrBase( const MasterIsrBase& )            = delete;
    MasterIsrBase& operator=( const MasterIsrBase& ) = delete;
    MasterIsrBase( MasterIsrBase&& )                 = delete;
    MasterIsrBase& operator=( MasterIsrBase&& )      = delete;

    // Ordered by descending alignment to minimize padding.
    Kit::System::BSemaphore m_completion;     //!< Signaled by the ISR when a transfer completes
    I2C_HandleTypeDef*      m_i2cHandle;      //!< Pointer to STM32 HAL I2C handle
    pI2C_CallbackTypeDef    m_txCallback;     //!< HAL transmit-complete callback
    pI2C_CallbackTypeDef    m_rxCallback;     //!< HAL receive-complete callback
    pI2C_CallbackTypeDef    m_errorCallback;  //!< HAL error callback
    uint8_t*                m_rxData;         //!< Receive buffer of the current transfer
    uint32_t                m_timeoutMs;      //!< Maximum transaction duration; UINT32_MAX waits forever
    std::atomic<Result_T>   m_result;         //!< Result published by the party that claimed the transfer
    uint16_t                m_rxSize;         //!< Receive length of the current transfer
    uint16_t                m_address;        //!< Device address of the current transfer, shifted for the HAL
    uint16_t                m_txSize;         //!< Transmit length of the current transfer
    std::atomic<bool>       m_started;        //!< True while the driver is started
    std::atomic<bool>       m_busHeld;        //!< True while a no-stop transfer retains the bus
    std::atomic<bool>       m_pending;        //!< True until the ISR or the timeout path claims the transfer
    std::atomic<bool>       m_readPhase;      //!< True once the current transfer is in its receive phase
};

/** Use a distinct INSTANCE value for each concurrently started driver,
    e.g. the I2C peripheral base address.
 */
template <uintptr_t INSTANCE>
class MasterIsr : public MasterIsrBase
{
public:
    /// Constructor.  See MasterIsrBase for the parameter requirements.
    explicit MasterIsr( I2C_HandleTypeDef* handle, uint32_t timeoutMs = OPTION_KIT_DRIVER_I2C_ST_M32F4_MASTER_ISR_DEFAULT_TIMEOUT_MS ) noexcept
        : MasterIsrBase( handle, timeoutMs, su_txCallback, su_rxCallback, su_errorCallback )
    {
    }

    ~MasterIsr() noexcept override { stop(); }

    bool start( void* startArgs = nullptr ) noexcept override
    {
        if ( !m_started && MasterIsrBase::start( startArgs ) )
        {
            g_instance = this;
        }
        return m_started;
    }

    void stop() noexcept override
    {
        // Clear unconditionally: a failed recovery stops the base without going through this method.
        MasterIsr* expected = this;
        g_instance.compare_exchange_strong( expected, nullptr );
        if ( m_started )
        {
            MasterIsrBase::stop();
        }
    }

private:
    /// HAL transmit-complete callback (ISR context)
    static void su_txCallback( I2C_HandleTypeDef* handle )
    {
        MasterIsr* instance = g_instance;
        if ( instance )
        {
            instance->su_onTransmitComplete( handle );
        }
    }
    /// HAL receive-complete callback (ISR context)
    static void su_rxCallback( I2C_HandleTypeDef* handle )
    {
        MasterIsr* instance = g_instance;
        if ( instance )
        {
            instance->su_onReceiveComplete( handle );
        }
    }
    /// HAL error callback (ISR context)
    static void su_errorCallback( I2C_HandleTypeDef* handle )
    {
        MasterIsr* instance = g_instance;
        if ( instance )
        {
            instance->su_onError( handle );
        }
    }
    /// Started driver that receives this INSTANCE's HAL callbacks
    static std::atomic<MasterIsr*> g_instance;
};

template <uintptr_t INSTANCE>
std::atomic<MasterIsr<INSTANCE>*> MasterIsr<INSTANCE>::g_instance( nullptr );


}  // end namespaces
}
}
}
}
#endif  // end header latch
