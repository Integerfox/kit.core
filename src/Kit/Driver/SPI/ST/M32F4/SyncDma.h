#ifndef KIT_DRIVER_SPI_ST_M32F4_SYNCDMA_H_
#define KIT_DRIVER_SPI_ST_M32F4_SYNCDMA_H_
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
#error "SyncDma requires USE_HAL_SPI_REGISTER_CALLBACKS enabled"
#endif

/// Default semaphore wait timeout, in milliseconds.
#ifndef OPTION_KIT_DRIVER_SPI_ST_M32F4_SYNC_DMA_DEFAULT_TIMEOUT_MS
#define OPTION_KIT_DRIVER_SPI_ST_M32F4_SYNC_DMA_DEFAULT_TIMEOUT_MS 1000
#endif

namespace Kit {
namespace Driver {
namespace SPI {
namespace ST {
namespace M32F4 {

/** Synchronous, DMA-based implementation of IHalfDuplex.

    The configuration/initialization of the HAL is assumed to be handled by
    CubeMX/application.  The HAL handle must be initialized by the application
    and remain valid for the driver's lifetime. Chip select is managed by
    the caller.

    Configure an 8-bit, two-line master with CRC disabled; start() fails if the
    HAL handle is configured otherwise or the peripheral is not in master mode
    (e.g. after a mode fault). Any NSS and TI mode setting is supported. Both
    hdmatx and hdmarx must be linked to initialized, dedicated
    DMA streams in normal mode, byte alignment, memory increment enabled,
    peripheral increment disabled, and FIFO disabled. Reads transmit zero dummy
    bytes using the receive buffer. Buffers must be DMA-accessible (not STM32F4
    CCM RAM) and valid until return.

    Writes run with the SPI error interrupt disabled (the undrained RX path
    would otherwise raise an overrun interrupt for about every second byte),
    unless NSS is SPI_NSS_HARD_INPUT. Only a hardware NSS input can raise a
    mode fault, so it keeps the error interrupt enabled for prompt fault
    reporting at the cost of about one overrun interrupt per two written bytes,
    even when no error occurs. A mode fault drops the peripheral out of master
    mode, so the driver stops itself; re-initialize the HAL handle
    (HAL_SPI_Init()) before restarting.

    A failed transfer stops both DMA streams before returning. If a stream
    cannot be stopped (its enable bit does not clear within 5 ms, which
    indicates a hardware fault), the driver stops itself and the transfer
    returns false, but that stream may still access the caller's buffer: treat
    the buffer as unusable and the system as faulted. start() fails while
    either stream is still enabled.

    The application must enable and forward the SPI IRQ to HAL_SPI_IRQHandler()
    and both DMA stream IRQs to HAL_DMA_IRQHandler(). All three IRQs must have
    the same preemption priority, permitting BSemaphore::su_signal(), so HAL
    handlers cannot nest. The HAL tick must be able to preempt these IRQs.
    HAL SPI completion callbacks are registered automatically; do not replace
    HAL's DMA callbacks. For reads, the driver installs its own TX stream error
    callback after starting the transfer, because HAL_SPI_Receive_DMA() leaves
    TX DMA errors unreported (the dummy clocks would stop and RX would stall).
 */
class SyncDmaBase : public IHalfDuplex
{
protected:
    /** Construct with a non-null initialized HAL handle and HAL callbacks.
        UINT32_MAX selects an untimed semaphore wait.
     */
    SyncDmaBase( SPI_HandleTypeDef* handle, uint32_t timeoutMs, pSPI_CallbackTypeDef txCallback, pSPI_CallbackTypeDef rxCallback, pSPI_CallbackTypeDef errorCallback ) noexcept;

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

    /** Stop all buffer accesses; stop the driver if a DMA stream cannot be
        stopped, HAL abort fails, or on a mode fault.
     */
    void recover() noexcept;

    /// Install callbacks, rolling back partial registrations on failure.
    bool registerCallbacks() noexcept;

    /// Restore HAL's default callbacks.
    void unregisterCallbacks() noexcept;

    /// Prevent copying and moving.
    SyncDmaBase( const SyncDmaBase& )            = delete;
    SyncDmaBase& operator=( const SyncDmaBase& ) = delete;
    SyncDmaBase( SyncDmaBase&& )                 = delete;
    SyncDmaBase& operator=( SyncDmaBase&& )      = delete;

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
class SyncDma : public SyncDmaBase
{
public:
    /// See SyncDmaBase for configuration and threading requirements.
    explicit SyncDma( SPI_HandleTypeDef* handle, uint32_t timeoutMs = OPTION_KIT_DRIVER_SPI_ST_M32F4_SYNC_DMA_DEFAULT_TIMEOUT_MS ) noexcept
        : SyncDmaBase( handle, timeoutMs, su_txCallback, su_rxCallback, su_errorCallback )
    {
    }

    ~SyncDma() noexcept override { stop(); }

    bool start( void* startArgs = nullptr ) noexcept override
    {
        if ( !m_started && SyncDmaBase::start( startArgs ) )
        {
            g_instance = this;
        }
        return m_started;
    }

    void stop() noexcept override
    {
        // Clear unconditionally: a failed recovery stops the base without going through this method.
        SyncDma* expected = this;
        g_instance.compare_exchange_strong( expected, nullptr );
        if ( m_started )
        {
            SyncDmaBase::stop();
        }
    }

private:
    static void su_txCallback( SPI_HandleTypeDef* handle )
    {
        SyncDma* instance = g_instance;
        if ( instance )
        {
            instance->su_onTransmitComplete( handle );
        }
    }
    static void su_rxCallback( SPI_HandleTypeDef* handle )
    {
        SyncDma* instance = g_instance;
        if ( instance )
        {
            instance->su_onReceiveComplete( handle );
        }
    }
    static void su_errorCallback( SPI_HandleTypeDef* handle )
    {
        SyncDma* instance = g_instance;
        if ( instance )
        {
            instance->su_onError( handle );
        }
    }
    static std::atomic<SyncDma*> g_instance;  //!< Callback target for this INSTANCE
};

template <uintptr_t INSTANCE>
std::atomic<SyncDma<INSTANCE>*> SyncDma<INSTANCE>::g_instance( nullptr );

}
}
}
}
}
#endif
