/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "SyncDma.h"
#include "Kit/System/Assert.h"
#include <cstring>

namespace Kit {
namespace Driver {
namespace SPI {
namespace ST {
namespace M32F4 {

namespace {

bool isSupportedConfig( const SPI_HandleTypeDef* handle ) noexcept
{
    // CR1.MSTR is cleared by hardware on a mode fault and only restored by HAL_SPI_Init().
    return handle->Init.Mode == SPI_MODE_MASTER &&
           handle->Init.Direction == SPI_DIRECTION_2LINES &&
           handle->Init.DataSize == SPI_DATASIZE_8BIT &&
           handle->Init.CRCCalculation == SPI_CRCCALCULATION_DISABLE &&
           ( handle->Instance->CR1 & SPI_CR1_MSTR ) != 0;
}

bool isStreamEnabled( const DMA_HandleTypeDef* dma ) noexcept
{
    return ( dma->Instance->CR & DMA_SxCR_EN ) != 0;
}

/// Same bound as HAL_DMA_Abort()
constexpr uint32_t DMA_STOP_TIMEOUT_MS = 5;

/** Returns true once the stream can no longer access memory. The hardware
    enable bit is authoritative: HAL's SPI error ISR aborts the streams with
    HAL_DMA_Abort_IT(), which leaves them in the ABORT state (possibly still
    enabled) until each stream's IRQ runs.
 */
bool quiesceStream( DMA_HandleTypeDef* dma ) noexcept
{
    // NO_XFER: the stream completed between the state check and the abort.
    if ( HAL_DMA_GetState( dma ) == HAL_DMA_STATE_BUSY &&
         HAL_DMA_Abort( dma ) != HAL_OK &&
         HAL_DMA_GetError( dma ) != HAL_DMA_ERROR_NO_XFER )
    {
        return false;
    }

    __HAL_DMA_DISABLE( dma );
    uint32_t start = HAL_GetTick();
    while ( isStreamEnabled( dma ) )
    {
        if ( HAL_GetTick() - start > DMA_STOP_TIMEOUT_MS )
        {
            return false;
        }
    }

    // Finish an interrupt-driven abort here, as HAL_DMA_IRQHandler()'s ABORT
    // branch would, so its deferred abort callback (HAL's SPI_DMAAbortOnError)
    // cannot reach a later transfer. HAL_DMA_Start_IT() took the stream lock;
    // only that branch releases it, so it must be released here too.
    Bsp_disable_irqs();
    if ( dma->State == HAL_DMA_STATE_ABORT )
    {
        dma->XferAbortCallback = nullptr;
        __HAL_DMA_CLEAR_FLAG( dma, __HAL_DMA_GET_TC_FLAG_INDEX( dma ) | __HAL_DMA_GET_HT_FLAG_INDEX( dma ) | __HAL_DMA_GET_TE_FLAG_INDEX( dma ) | __HAL_DMA_GET_FE_FLAG_INDEX( dma ) | __HAL_DMA_GET_DME_FLAG_INDEX( dma ) );
        dma->State = HAL_DMA_STATE_READY;
        __HAL_UNLOCK( dma );
    }
    Bsp_enable_irqs();
    return true;
}

// Mirrors HAL's (static) SPI_DMAError(): report through the SPI error
// callback, which routes to the owning driver instance.
void su_txDmaError( DMA_HandleTypeDef* dma ) noexcept
{
    SPI_HandleTypeDef* spi = static_cast<SPI_HandleTypeDef*>( dma->Parent );
    CLEAR_BIT( spi->Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN );
    SET_BIT( spi->ErrorCode, HAL_SPI_ERROR_DMA );
    spi->State = HAL_SPI_STATE_READY;
    spi->ErrorCallback( spi );
}

}  // end anonymous namespace

SyncDmaBase::SyncDmaBase( SPI_HandleTypeDef* handle, uint32_t timeoutMs, pSPI_CallbackTypeDef txCallback, pSPI_CallbackTypeDef rxCallback, pSPI_CallbackTypeDef errorCallback ) noexcept
    : m_spiHandle( handle )
    , m_txCallback( txCallback )
    , m_rxCallback( rxCallback )
    , m_errorCallback( errorCallback )
    , m_timeoutMs( timeoutMs )
    , m_started( false )
    , m_readPhase( false )
    , m_pending( false )
    , m_success( false )
{
    KIT_SYSTEM_ASSERT( handle != nullptr );
}

bool SyncDmaBase::start( void* ) noexcept
{
    // A stream left enabled by a failed recovery may still access a previous
    // caller's buffer.
    if ( !m_spiHandle->hdmatx || !m_spiHandle->hdmarx || !isSupportedConfig( m_spiHandle ) ||
         isStreamEnabled( m_spiHandle->hdmatx ) || isStreamEnabled( m_spiHandle->hdmarx ) )
    {
        return false;
    }
    m_started = registerCallbacks();
    return m_started;
}

void SyncDmaBase::stop() noexcept
{
    unregisterCallbacks();
    m_started = false;
}

bool SyncDmaBase::registerCallbacks() noexcept
{
    if ( HAL_SPI_RegisterCallback( m_spiHandle, HAL_SPI_TX_COMPLETE_CB_ID, m_txCallback ) != HAL_OK )
    {
        return false;
    }
    if ( HAL_SPI_RegisterCallback( m_spiHandle, HAL_SPI_RX_COMPLETE_CB_ID, m_rxCallback ) != HAL_OK )
    {
        HAL_SPI_UnRegisterCallback( m_spiHandle, HAL_SPI_TX_COMPLETE_CB_ID );
        return false;
    }
    if ( HAL_SPI_RegisterCallback( m_spiHandle, HAL_SPI_ERROR_CB_ID, m_errorCallback ) != HAL_OK )
    {
        HAL_SPI_UnRegisterCallback( m_spiHandle, HAL_SPI_RX_COMPLETE_CB_ID );
        HAL_SPI_UnRegisterCallback( m_spiHandle, HAL_SPI_TX_COMPLETE_CB_ID );
        return false;
    }
    return true;
}

void SyncDmaBase::unregisterCallbacks() noexcept
{
    HAL_SPI_UnRegisterCallback( m_spiHandle, HAL_SPI_TX_COMPLETE_CB_ID );
    HAL_SPI_UnRegisterCallback( m_spiHandle, HAL_SPI_RX_COMPLETE_CB_ID );
    HAL_SPI_UnRegisterCallback( m_spiHandle, HAL_SPI_ERROR_CB_ID );
}

bool SyncDmaBase::write( const void* data, size_t size ) noexcept
{
    return transfer( data, nullptr, size );
}

bool SyncDmaBase::read( void* data, size_t size ) noexcept
{
    return transfer( nullptr, data, size );
}

bool SyncDmaBase::transfer( const void* txData, void* rxData, size_t size ) noexcept
{
    if ( !m_started || ( !txData && !rxData ) || size == 0 || size > UINT16_MAX )
    {
        return false;
    }

    // Read phase if rxData is provided.
    m_readPhase = false;
    m_success   = false;
    if ( rxData )
    {
        // HAL supports aliased buffers; each dummy byte is sent before it is overwritten.
        m_readPhase = true;
        std::memset( rxData, 0, size );
    }

    // Perform the transfer. IRQs stay masked until the started transfer is
    // fully configured, so no ISR can observe it half set up. HAL's DMA start
    // functions do not wait, so the critical section is short.
    m_pending = true;
    Bsp_disable_irqs();
    HAL_StatusTypeDef status = m_readPhase
                                   ? HAL_SPI_Receive_DMA( m_spiHandle, static_cast<uint8_t*>( rxData ), static_cast<uint16_t>( size ) )
                                   : HAL_SPI_Transmit_DMA( m_spiHandle, static_cast<const uint8_t*>( txData ), static_cast<uint16_t>( size ) );
    if ( status == HAL_OK )
    {
        if ( m_readPhase )
        {
            // HAL_SPI_Receive_DMA() (2-line master) clears the TX stream's error
            // callback; a TX DMA error would stop the dummy clocks and stall RX
            // with nothing reported.
            m_spiHandle->hdmatx->XferErrorCallback = su_txDmaError;
        }
        else if ( m_spiHandle->Init.NSS != SPI_NSS_HARD_INPUT )
        {
            // A write never drains RX, so OVR is raised for every second byte
            // (HAL's OVR clear also reads DR, clearing RXNE) and HAL services
            // and discards each one in its IRQ handler. In master mode the only
            // other SPI error source is MODF, which requires a hardware NSS
            // input (soft NSS forces SSI high; hardware NSS output sets SSOE).
            // MODF stalls the DMA, so ERRIE must stay enabled whenever MODF is
            // possible.
            __HAL_SPI_DISABLE_IT( m_spiHandle, SPI_IT_ERR );
        }
    }
    Bsp_enable_irqs();
    if ( status != HAL_OK )
    {
        m_pending = false;
        // A failed DMA start can leave the RX stream running or HAL busy.
        if ( status != HAL_BUSY )
        {
            recover();
        }
        return false;
    }

    // Wait for transfer completion or timeout.
    bool completed = true;
    if ( m_timeoutMs == UINT32_MAX )
    {
        m_completion.wait();
    }
    else
    {
        completed = m_completion.timedWait( m_timeoutMs );
    }

    // Handle timeout scenario
    if ( !completed )
    {
        if ( m_pending.exchange( false ) )
        {
            recover();
            return false;
        }

        // The callback claimed the transfer first; consume its imminent signal.
        m_completion.wait();
    }

    // Reset the HAL if the transfer was not successful. HAL's DMA IRQ handler
    // runs the completion callback before the error callback when TC and TE
    // are pending together, so the ignored error is only visible in the HAL
    // error code (HAL resets it when each transfer starts).
    if ( !m_success || HAL_SPI_GetError( m_spiHandle ) != HAL_SPI_ERROR_NONE ||
         __HAL_SPI_GET_FLAG( m_spiHandle, SPI_FLAG_MODF ) )
    {
        recover();
        return false;
    }

    return true;
}

void SyncDmaBase::su_onTransmitComplete( SPI_HandleTypeDef* handle ) noexcept
{
    if ( handle == m_spiHandle && !m_readPhase )
    {
        su_complete( true );
    }
}

void SyncDmaBase::su_onReceiveComplete( SPI_HandleTypeDef* handle ) noexcept
{
    if ( handle == m_spiHandle && m_readPhase )
    {
        su_complete( true );
    }
}

void SyncDmaBase::su_onError( SPI_HandleTypeDef* handle ) noexcept
{
    if ( handle == m_spiHandle )
    {
        su_complete( false );
    }
}

void SyncDmaBase::su_complete( bool success ) noexcept
{
    if ( m_pending.exchange( false ) )
    {
        m_success = success;
        Bsp_yield_on_exit( m_completion.su_signal() );
    }
}

void SyncDmaBase::recover() noexcept
{
    Bsp_disable_irqs();
    __HAL_SPI_DISABLE_IT( m_spiHandle, SPI_IT_TXE | SPI_IT_RXNE | SPI_IT_ERR );
    Bsp_enable_irqs();

    // A mode fault drops the peripheral out of master mode; only re-initializing
    // the HAL handle restores it. HAL's IRQ handler reports it via the error
    // code when ERRIE is enabled; otherwise the flag is still set.
    bool modeFault = __HAL_SPI_GET_FLAG( m_spiHandle, SPI_FLAG_MODF ) ||
                     ( HAL_SPI_GetError( m_spiHandle ) & HAL_SPI_ERROR_MODF ) != 0;
    if ( modeFault )
    {
        __HAL_SPI_CLEAR_MODFFLAG( m_spiHandle );
    }
    __HAL_SPI_DISABLE( m_spiHandle );

    // Stop the streams directly. HAL_SPI_Abort() selects streams by their SPI
    // DMA request bits, which can be stale in both directions: a stream that
    // already completed (e.g. TX during a read timeout) fails HAL_DMA_Abort()
    // with NO_XFER, and HAL's DMA-error path clears the requests without
    // stopping the companion stream. If a stream cannot be stopped, the driver
    // stops itself; the stream may still access the caller's buffer.
    bool recovered = quiesceStream( m_spiHandle->hdmatx );
    recovered      = quiesceStream( m_spiHandle->hdmarx ) && recovered;
    CLEAR_BIT( m_spiHandle->Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN );
    recovered = ( HAL_SPI_Abort( m_spiHandle ) == HAL_OK ) && recovered && !modeFault;
    if ( !recovered )
    {
        stop();
    }
}

}
}
}
}
}
