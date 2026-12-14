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
    if ( !m_spiHandle->hdmatx || !m_spiHandle->hdmarx )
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

    // Perform the transfer
    m_pending                = true;
    HAL_StatusTypeDef status = m_readPhase
                                   ? HAL_SPI_Receive_DMA( m_spiHandle, static_cast<uint8_t*>( rxData ), static_cast<uint16_t>( size ) )
                                   : HAL_SPI_Transmit_DMA( m_spiHandle, static_cast<const uint8_t*>( txData ), static_cast<uint16_t>( size ) );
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

    // Reset the HAL if the transfer was not successful.
    if ( !m_success )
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
    __HAL_SPI_DISABLE_IT( m_spiHandle, SPI_IT_TXE | SPI_IT_RXNE | SPI_IT_ERR );
    __HAL_SPI_DISABLE( m_spiHandle );
    bool recovered = HAL_SPI_Abort( m_spiHandle ) == HAL_OK;
    
    // HAL's DMA-error path can clear SPI DMA requests without stopping the other stream.
    if ( HAL_DMA_GetState( m_spiHandle->hdmatx ) == HAL_DMA_STATE_BUSY )
    {
        recovered = ( HAL_DMA_Abort( m_spiHandle->hdmatx ) == HAL_OK ) && recovered;
    }
    if ( HAL_DMA_GetState( m_spiHandle->hdmarx ) == HAL_DMA_STATE_BUSY )
    {
        recovered = ( HAL_DMA_Abort( m_spiHandle->hdmarx ) == HAL_OK ) && recovered;
    }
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
