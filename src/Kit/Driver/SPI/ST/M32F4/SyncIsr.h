#ifndef KIT_DRIVER_SPI_ST_M32F4_SYNCISR_H_
#define KIT_DRIVER_SPI_ST_M32F4_SYNCISR_H_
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
#include "Kit/Driver/SPI/IHalfDuplex.h"
#include "Kit/Bsp/Api.h"
#include "Kit/System/BSemaphore.h"
#include <atomic>
#include <cstdint>

#if !defined( USE_HAL_SPI_REGISTER_CALLBACKS ) || ( USE_HAL_SPI_REGISTER_CALLBACKS != 1 )
#error "SyncIsr requires USE_HAL_SPI_REGISTER_CALLBACKS enabled"
#endif

/// Default semaphore wait timeout, in milliseconds.
#ifndef OPTION_KIT_DRIVER_SPI_ST_M32F4_SYNC_ISR_DEFAULT_TIMEOUT_MS
#define OPTION_KIT_DRIVER_SPI_ST_M32F4_SYNC_ISR_DEFAULT_TIMEOUT_MS 1000
#endif

namespace Kit {
namespace Driver {
namespace SPI {
namespace ST {
namespace M32F4 {

/** Synchronous, interrupt-driven implementation of IHalfDuplex.

    The configuration/initialization of the HAL is assumed to be handled by
    CubeMX/application.  The HAL handle must be initialized by the application
    and remain valid for the driver's lifetime. Chip select is managed by
    the caller.

    The application must enable the SPI IRQ and forward it to HAL_SPI_IRQHandler().
    Its priority must permit Kit::System::BSemaphore::su_signal().
 */
class SyncIsrBase : public IHalfDuplex
{
protected:
    /** Construct with a non-null initialized HAL handle and HAL callbacks.
        UINT32_MAX selects an untimed semaphore wait.
     */
    SyncIsrBase( SPI_HandleTypeDef* handle, uint32_t timeoutMs, pSPI_CallbackTypeDef txCallback, pSPI_CallbackTypeDef rxCallback, pSPI_CallbackTypeDef errorCallback ) noexcept;

public:
    /// See Kit::Driver::IStart
    bool start( void* startArgs = nullptr ) noexcept override;

    /// See Kit::Driver::IStop.
    void stop() noexcept override;

    /// See  Kit::Driver::IHalfDuplex.
    bool write( const void* txData, size_t numBytes ) noexcept override;

    /// See Kit::Driver::IHalfDuplex.
    bool read( void* rxData, size_t numBytes ) noexcept override;

protected:
    /// ISR completion handlers for transmit events
    void su_onTransmitComplete( SPI_HandleTypeDef* handle ) noexcept;

    /// ISR Completion handler for receive events
    void su_onReceiveComplete( SPI_HandleTypeDef* handle ) noexcept;

    /// ISR Completion handler for error events
    void su_onError( SPI_HandleTypeDef* handle ) noexcept;

    /// ISR Completion handler
    void su_complete( bool success ) noexcept;

protected:
    /// Start a transfer and wait for completion.
    bool transfer( const void* txData, void* rxData, size_t numBytes ) noexcept;

    /// Stop all buffer accesses; stop the driver if HAL abort fails.
    void recover() noexcept;

    /// Install callbacks, rolling back partial registrations on failure.
    bool registerCallbacks() noexcept;

    /// Restore HAL's default callbacks.
    void unregisterCallbacks() noexcept;

    /// Prevent copying and moving.
    SyncIsrBase( const SyncIsrBase& )            = delete;
    SyncIsrBase& operator=( const SyncIsrBase& ) = delete;
    SyncIsrBase( SyncIsrBase&& )                 = delete;
    SyncIsrBase& operator=( SyncIsrBase&& )      = delete;

    Kit::System::BSemaphore m_completion;     //!< Transfer completion notification
    SPI_HandleTypeDef*      m_spiHandle;      //!< Application-owned HAL handle
    pSPI_CallbackTypeDef    m_txCallback;     //!< Transmit callback
    pSPI_CallbackTypeDef    m_rxCallback;     //!< Receive callback
    pSPI_CallbackTypeDef    m_errorCallback;  //!< Error callback
    uint32_t                m_timeoutMs;      //!< Semaphore wait timeout
    bool                    m_started;        //!< Thread-context lifecycle state
    bool                    m_readPhase;      //!< Transfer direction, set before enabling IRQs
    std::atomic<bool>       m_pending;        //!< ISR/timeout completion ownership
    std::atomic<bool>       m_success;        //!< Published transfer result
};

/** Use a distinct INSTANCE for each concurrently started driver, e.g. the SPI
    peripheral base address. The application is responsible for ensuring
    uniqueness; duplicate instances are not checked.
 */
template <uintptr_t INSTANCE>
class SyncIsr : public SyncIsrBase
{
public:
    /// See SyncIsrBase for configuration and threading requirements.
    explicit SyncIsr( SPI_HandleTypeDef* handle, uint32_t timeoutMs = OPTION_KIT_DRIVER_SPI_ST_M32F4_SYNC_ISR_DEFAULT_TIMEOUT_MS ) noexcept
        : SyncIsrBase( handle, timeoutMs, su_txCallback, su_rxCallback, su_errorCallback )
    {
    }

    ~SyncIsr() noexcept override { stop(); }

    bool start( void* startArgs = nullptr ) noexcept override
    {
        if ( !m_started && SyncIsrBase::start( startArgs ) )
        {
            g_instance = this;
        }
        return m_started;
    }

    void stop() noexcept override
    {
        // Clear unconditionally: a failed recovery stops the base without going through this method.
        SyncIsr* expected = this;
        g_instance.compare_exchange_strong( expected, nullptr );
        if ( m_started )
        {
            SyncIsrBase::stop();
        }
    }

private:
    static void su_txCallback( SPI_HandleTypeDef* handle )
    {
        SyncIsr* instance = g_instance;
        if ( instance )
        {
            instance->su_onTransmitComplete( handle );
        }
    }
    static void su_rxCallback( SPI_HandleTypeDef* handle )
    {
        SyncIsr* instance = g_instance;
        if ( instance )
        {
            instance->su_onReceiveComplete( handle );
        }
    }
    static void su_errorCallback( SPI_HandleTypeDef* handle )
    {
        SyncIsr* instance = g_instance;
        if ( instance )
        {
            instance->su_onError( handle );
        }
    }
    static std::atomic<SyncIsr*> g_instance;  //!< Callback target for this INSTANCE
};

template <uintptr_t INSTANCE>
std::atomic<SyncIsr<INSTANCE>*> SyncIsr<INSTANCE>::g_instance( nullptr );

}
}
}
}
}
#endif
