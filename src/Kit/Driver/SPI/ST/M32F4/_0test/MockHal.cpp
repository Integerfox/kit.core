/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/

#include "MockHal.h"
#include <cstring>

namespace MockHal {
Outcome            outcome;
int                failRegistration;
bool               failAbort;
unsigned           callCount;
unsigned           abortCount;
unsigned           dmaAbortCount;
bool               failDmaAbort;
bool               abortWasQuiesced;
bool               dummyWasZero;
const uint8_t*     txBuffer;
uint16_t           transferSize;
std::atomic<bool>  entered;
HAL_StatusTypeDef  pollingStatus;
SPI_HandleTypeDef* transferHandle;
uint8_t*           rxBuffer;
uint32_t           transferTimeout;

void reset()
{
    outcome          = Outcome::complete;
    failRegistration = -1;
    failAbort        = false;
    failDmaAbort     = false;
    dmaAbortCount    = 0;
    callCount = abortCount = 0;
    abortWasQuiesced       = false;
    dummyWasZero           = true;
    txBuffer               = nullptr;
    transferSize           = 0;
    entered                = false;
    pollingStatus          = HAL_OK;
    transferHandle         = nullptr;
    rxBuffer               = nullptr;
    transferTimeout        = 0;
}
}

using namespace MockHal;

HAL_SPI_StateTypeDef HAL_SPI_GetState( SPI_HandleTypeDef* handle )
{
    return handle->State;
}

HAL_StatusTypeDef HAL_SPI_RegisterCallback( SPI_HandleTypeDef* handle, HAL_SPI_CallbackIDTypeDef id, pSPI_CallbackTypeDef callback )
{
    if ( id == failRegistration )
    {
        return HAL_ERROR;
    }
    handle->callbacks[id] = callback;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_UnRegisterCallback( SPI_HandleTypeDef* handle, HAL_SPI_CallbackIDTypeDef id )
{
    handle->callbacks[id] = nullptr;
    return HAL_OK;
}

static HAL_StatusTypeDef begin( SPI_HandleTypeDef* handle, const uint8_t* tx, uint8_t* rx, uint16_t size )
{
    ++callCount;
    txBuffer     = tx;
    transferSize = size;
    if ( outcome == Outcome::startFailure )
    {
        return HAL_BUSY;
    }
    if ( rx )
    {
        for ( uint16_t i = 0; i < size; ++i )
        {
            dummyWasZero = dummyWasZero && tx[i] == 0;
        }
    }
    handle->State      = HAL_SPI_STATE_BUSY;
    handle->interrupts = SPI_IT_ERR;
    handle->enabled    = true;
    if ( rx )
    {
        handle->hdmarx->State = HAL_DMA_STATE_BUSY;
        handle->rxDmaRequest  = true;
        if ( outcome == Outcome::partialStartFailure )
        {
            return HAL_ERROR;
        }
    }
    handle->hdmatx->State = HAL_DMA_STATE_BUSY;
    handle->txDmaRequest  = true;
    entered               = true;
    if ( outcome == Outcome::hang )
    {
        return HAL_OK;
    }
    if ( outcome == Outcome::foreignEvent )
    {
        SPI_HandleTypeDef foreign;
        for ( auto callback : handle->callbacks )
        {
            callback( &foreign );
        }
        return HAL_OK;
    }
    if ( outcome == Outcome::wrongDirection )
    {
        handle->callbacks[rx ? HAL_SPI_TX_COMPLETE_CB_ID : HAL_SPI_RX_COMPLETE_CB_ID]( handle );
        return HAL_OK;
    }
    handle->State      = HAL_SPI_STATE_READY;
    handle->interrupts = 0;
    if ( outcome == Outcome::dmaError )
    {
        // HAL can report an RX DMA error after clearing both peripheral requests,
        // leaving the TX stream busy and invisible to HAL_SPI_Abort.
        handle->hdmarx->State = HAL_DMA_STATE_READY;
        handle->rxDmaRequest = handle->txDmaRequest = false;
        handle->callbacks[HAL_SPI_ERROR_CB_ID]( handle );
    }
    else if ( outcome == Outcome::error )
    {
        handle->callbacks[HAL_SPI_ERROR_CB_ID]( handle );
    }
    else
    {
        handle->hdmatx->State = HAL_DMA_STATE_READY;
        handle->hdmarx->State = HAL_DMA_STATE_READY;
        handle->rxDmaRequest = handle->txDmaRequest = false;
        if ( rx )
        {
            std::memset( rx, 0xA5, size );
        }
        auto callback = handle->callbacks[rx ? HAL_SPI_RX_COMPLETE_CB_ID : HAL_SPI_TX_COMPLETE_CB_ID];
        callback( handle );
        callback( handle );
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_Transmit_DMA( SPI_HandleTypeDef* handle, const uint8_t* data, uint16_t size )
{
    return begin( handle, data, nullptr, size );
}

HAL_StatusTypeDef HAL_SPI_Receive_DMA( SPI_HandleTypeDef* handle, uint8_t* rx, uint16_t size )
{
    return begin( handle, rx, rx, size );
}

HAL_StatusTypeDef HAL_SPI_Abort( SPI_HandleTypeDef* handle )
{
    ++abortCount;
    abortWasQuiesced = handle->interrupts == 0 && !handle->enabled;
    if ( handle->txDmaRequest )
    {
        handle->hdmatx->State = HAL_DMA_STATE_READY;
    }
    if ( handle->rxDmaRequest )
    {
        handle->hdmarx->State = HAL_DMA_STATE_READY;
    }
    handle->rxDmaRequest = handle->txDmaRequest = false;
    handle->State                               = HAL_SPI_STATE_READY;
    return failAbort ? HAL_ERROR : HAL_OK;
}

HAL_DMA_StateTypeDef HAL_DMA_GetState( DMA_HandleTypeDef* handle )
{
    return handle->State;
}

HAL_StatusTypeDef HAL_DMA_Abort( DMA_HandleTypeDef* handle )
{
    ++dmaAbortCount;
    handle->State = HAL_DMA_STATE_READY;
    return failDmaAbort ? HAL_ERROR : HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_Transmit( SPI_HandleTypeDef* handle, const uint8_t* data, uint16_t size, uint32_t timeout )
{
    ++callCount;
    transferHandle  = handle;
    txBuffer        = data;
    rxBuffer        = nullptr;
    transferSize    = size;
    transferTimeout = timeout;
    return pollingStatus;
}

HAL_StatusTypeDef HAL_SPI_Receive( SPI_HandleTypeDef* handle, uint8_t* data, uint16_t size, uint32_t timeout )
{
    ++callCount;
    transferHandle  = handle;
    txBuffer        = nullptr;
    rxBuffer        = data;
    transferSize    = size;
    transferTimeout = timeout;
    if ( pollingStatus == HAL_OK )
    {
        std::memset( data, 0xA5, size );
    }
    return pollingStatus;
}
