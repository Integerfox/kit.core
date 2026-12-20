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
#include <initializer_list>

namespace MockHal {
Outcome            outcome;
int                failRegistration;
bool               failAbort;
unsigned           callCount;
unsigned           abortCount;
unsigned           dmaAbortCount;
bool               failDmaAbort;
bool               completeDuringDmaAbort;
bool               abortWasQuiesced;
bool               dummyWasZero;
const uint8_t*     txBuffer;
uint16_t           transferSize;
std::atomic<bool>  entered;
HAL_StatusTypeDef  pollingStatus;
SPI_HandleTypeDef* transferHandle;
uint8_t*           rxBuffer;
uint32_t           transferTimeout;
unsigned           abortCallbackCount;

void reset()
{
    outcome                = Outcome::complete;
    failRegistration       = -1;
    failAbort              = false;
    failDmaAbort           = false;
    completeDuringDmaAbort = false;
    dmaAbortCount          = 0;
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
    abortCallbackCount     = 0;
}

void dmaIrq( DMA_HandleTypeDef* dma )
{
    // HAL_DMA_IRQHandler(): the TC flag of an aborted stream completes the abort.
    if ( dma->State == HAL_DMA_STATE_ABORT && ( dma->flags & DMA_FLAG_TC ) && !dma->stuck )
    {
        dma->Instance->CR &= ~DMA_SxCR_EN;
        dma->flags         = 0;
        dma->State         = HAL_DMA_STATE_READY;
        __HAL_UNLOCK( dma );
        if ( dma->XferAbortCallback )
        {
            dma->XferAbortCallback( dma );
        }
    }
}
}

using namespace MockHal;

// The stream's enable bit follows the HAL state for normal transitions, and
// leaving BUSY releases the lock taken by HAL_DMA_Start_IT().
static void setStreamState( DMA_HandleTypeDef* dma, HAL_DMA_StateTypeDef state )
{
    dma->State = state;
    if ( state == HAL_DMA_STATE_BUSY )
    {
        dma->Instance->CR |= DMA_SxCR_EN;
    }
    else
    {
        dma->Instance->CR &= ~DMA_SxCR_EN;
        __HAL_UNLOCK( dma );
    }
}

// HAL_DMA_Start_IT(): fails with HAL_BUSY if locked or not READY; holds the lock on success.
static bool startStream( DMA_HandleTypeDef* dma )
{
    if ( dma->Lock == HAL_LOCKED || dma->State != HAL_DMA_STATE_READY )
    {
        return false;
    }
    dma->Lock = HAL_LOCKED;
    setStreamState( dma, HAL_DMA_STATE_BUSY );
    return true;
}

// HAL_SPI_*_DMA() when HAL_DMA_Start_IT() fails
static HAL_StatusTypeDef dmaStartFailed( SPI_HandleTypeDef* handle )
{
    handle->ErrorCode |= HAL_SPI_ERROR_DMA;
    handle->State      = HAL_SPI_STATE_READY;
    return HAL_ERROR;
}

// HAL's SPI_DMAAbortOnError()
static void abortOnError( DMA_HandleTypeDef* dma )
{
    ++abortCallbackCount;
    SPI_HandleTypeDef* spi = static_cast<SPI_HandleTypeDef*>( dma->Parent );
    if ( spi->ErrorCallback )
    {
        spi->ErrorCallback( spi );
    }
}

uint32_t HAL_GetTick()
{
    // Advances on every call so bounded polling loops terminate without real time.
    static uint32_t tick;
    return ++tick;
}

HAL_SPI_StateTypeDef HAL_SPI_GetState( SPI_HandleTypeDef* handle )
{
    return handle->State;
}

uint32_t HAL_SPI_GetError( SPI_HandleTypeDef* handle )
{
    return handle->ErrorCode;
}

HAL_StatusTypeDef HAL_SPI_RegisterCallback( SPI_HandleTypeDef* handle, HAL_SPI_CallbackIDTypeDef id, pSPI_CallbackTypeDef callback )
{
    if ( id == failRegistration )
    {
        return HAL_ERROR;
    }
    handle->callbacks[id] = callback;
    if ( id == HAL_SPI_ERROR_CB_ID )
    {
        handle->ErrorCallback = callback;
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_SPI_UnRegisterCallback( SPI_HandleTypeDef* handle, HAL_SPI_CallbackIDTypeDef id )
{
    handle->callbacks[id] = nullptr;
    if ( id == HAL_SPI_ERROR_CB_ID )
    {
        handle->ErrorCallback = nullptr;
    }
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
        // HAL_SPI_Receive_DMA() delegates to HAL_SPI_TransmitReceive_DMA(),
        // which clears the TX stream's error callback.
        handle->hdmatx->XferErrorCallback = nullptr;
        for ( uint16_t i = 0; i < size; ++i )
        {
            dummyWasZero = dummyWasZero && tx[i] == 0;
        }
    }
    handle->State      = HAL_SPI_STATE_BUSY;
    handle->ErrorCode  = HAL_SPI_ERROR_NONE;
    handle->interrupts = SPI_IT_ERR;
    handle->enabled    = true;
    if ( rx )
    {
        if ( !startStream( handle->hdmarx ) )
        {
            return dmaStartFailed( handle );
        }
        handle->Instance->CR2 |= SPI_CR2_RXDMAEN;
        if ( outcome == Outcome::partialStartFailure )
        {
            return HAL_ERROR;
        }
    }
    if ( !startStream( handle->hdmatx ) )
    {
        return dmaStartFailed( handle );
    }
    handle->Instance->CR2 |= SPI_CR2_TXDMAEN;
    entered                = true;
    if ( outcome == Outcome::hang )
    {
        return HAL_OK;
    }
    if ( outcome == Outcome::txCompleteHang )
    {
        // A read stalls after its TX stream completes; HAL leaves TXDMAEN set
        // until the RX stream completes.
        setStreamState( handle->hdmatx, HAL_DMA_STATE_READY );
        return HAL_OK;
    }
    if ( outcome == Outcome::modeFaultStall )
    {
        // Hardware clears SPE and MSTR; with ERRIE off the DMA stalls unseen.
        handle->Instance->SR  |= SPI_FLAG_MODF;
        handle->Instance->CR1 &= ~SPI_CR1_MSTR;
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
        setStreamState( handle->hdmarx, HAL_DMA_STATE_READY );
        CLEAR_BIT( handle->Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN );
        handle->callbacks[HAL_SPI_ERROR_CB_ID]( handle );
    }
    else if ( outcome == Outcome::error )
    {
        handle->callbacks[HAL_SPI_ERROR_CB_ID]( handle );
    }
    else if ( outcome == Outcome::spiErrorAbortIt )
    {
        // HAL_SPI_IRQHandler() error path: requests are cleared and both
        // streams are aborted with HAL_DMA_Abort_IT() (ABORT state, enable bit
        // not yet cleared by hardware, abort callback armed). The RX stream's
        // abort completes first and its IRQ reports the error; the TX stream's
        // IRQ is still pending when the caller wakes.
        handle->ErrorCode = HAL_SPI_ERROR_OVR;
        CLEAR_BIT( handle->Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN );
        for ( DMA_HandleTypeDef* dma : { handle->hdmarx, handle->hdmatx } )
        {
            dma->XferAbortCallback  = abortOnError;
            dma->State              = HAL_DMA_STATE_ABORT;
            dma->flags             |= DMA_FLAG_TC;
        }
        dmaIrq( handle->hdmarx );
    }
    else if ( outcome == Outcome::modeFault && ( rx || handle->Init.NSS == SPI_NSS_HARD_INPUT ) )
    {
        // ERRIE is enabled (reads, and writes with a hardware NSS input): HAL
        // clears MODF, records it, and aborts. Hardware has cleared MSTR.
        handle->Instance->CR1 &= ~SPI_CR1_MSTR;
        handle->ErrorCode      = HAL_SPI_ERROR_MODF;
        setStreamState( handle->hdmatx, HAL_DMA_STATE_READY );
        setStreamState( handle->hdmarx, HAL_DMA_STATE_READY );
        CLEAR_BIT( handle->Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN );
        handle->callbacks[HAL_SPI_ERROR_CB_ID]( handle );
    }
    else
    {
        if ( outcome == Outcome::modeFault )
        {
            // ERRIE is disabled for this write, so HAL never observes the fault.
            handle->Instance->SR  |= SPI_FLAG_MODF;
            handle->Instance->CR1 &= ~SPI_CR1_MSTR;
        }
        setStreamState( handle->hdmatx, HAL_DMA_STATE_READY );
        setStreamState( handle->hdmarx, HAL_DMA_STATE_READY );
        CLEAR_BIT( handle->Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN );
        if ( rx )
        {
            std::memset( rx, 0xA5, size );
        }
        auto callback = handle->callbacks[rx ? HAL_SPI_RX_COMPLETE_CB_ID : HAL_SPI_TX_COMPLETE_CB_ID];
        callback( handle );
        callback( handle );
        if ( outcome == Outcome::completeThenError )
        {
            // TC and TE pending together: HAL_DMA_IRQHandler runs the completion
            // path first, then SPI_DMAError records the error and reports it.
            handle->ErrorCode |= HAL_SPI_ERROR_DMA;
            handle->callbacks[HAL_SPI_ERROR_CB_ID]( handle );
        }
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

    // Like HAL, abort the streams selected by the SPI DMA request bits.
    bool dmaFailed = false;
    if ( handle->Instance->CR2 & SPI_CR2_TXDMAEN )
    {
        dmaFailed = HAL_DMA_Abort( handle->hdmatx ) != HAL_OK;
    }
    if ( handle->Instance->CR2 & SPI_CR2_RXDMAEN )
    {
        dmaFailed = HAL_DMA_Abort( handle->hdmarx ) != HAL_OK || dmaFailed;
    }
    CLEAR_BIT( handle->Instance->CR2, SPI_CR2_TXDMAEN | SPI_CR2_RXDMAEN );
    handle->State     = HAL_SPI_STATE_READY;
    handle->ErrorCode = HAL_SPI_ERROR_NONE;
    return failAbort || dmaFailed ? HAL_ERROR : HAL_OK;
}

HAL_DMA_StateTypeDef HAL_DMA_GetState( DMA_HandleTypeDef* handle )
{
    return handle->State;
}

uint32_t HAL_DMA_GetError( DMA_HandleTypeDef* handle )
{
    return handle->ErrorCode;
}

HAL_StatusTypeDef HAL_DMA_Abort( DMA_HandleTypeDef* handle )
{
    ++dmaAbortCount;
    if ( completeDuringDmaAbort && handle->State == HAL_DMA_STATE_BUSY )
    {
        completeDuringDmaAbort = false;
        setStreamState( handle, HAL_DMA_STATE_READY );
    }
    if ( handle->State != HAL_DMA_STATE_BUSY )
    {
        handle->ErrorCode = HAL_DMA_ERROR_NO_XFER;
        __HAL_UNLOCK( handle );
        return HAL_ERROR;
    }
    if ( failDmaAbort )
    {
        // The enable bit never clears: HAL gives up after HAL_TIMEOUT_DMA_ABORT.
        handle->stuck     = true;
        handle->State     = HAL_DMA_STATE_TIMEOUT;
        handle->ErrorCode = HAL_DMA_ERROR_TIMEOUT;
        __HAL_UNLOCK( handle );
        return HAL_TIMEOUT;
    }
    setStreamState( handle, HAL_DMA_STATE_READY );
    return HAL_OK;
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
