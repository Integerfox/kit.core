/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "MockHalTest.h"
#include "Kit/System/Api.h"
#include "Kit/System/Thread.h"
#include <mutex>
#include <string.h>

/** Host HAL substitute: records the driver's HAL calls and lets the tests
    invoke the registered callbacks to model the UART interrupts.  Like the ST
    HAL, callbacks can only be (un)registered while the UART is idle.

    Disabling the UART IRQ locks a mutex that the modeled interrupts also hold,
    so a modeled interrupt delivered from another thread cannot run inside the
    driver's critical sections.
 */
namespace MockHal {
Fail     failRegistration = Fail::none;
unsigned abortCount;
unsigned transmitCount;
unsigned receiveCount;
unsigned nvicDisableCount;
unsigned nvicEnableCount;
bool     schedulingEnabled = true;

std::function<void()> onPreemptionPoint;

static std::mutex irqLock;

void resetMock()
{
    failRegistration  = Fail::none;
    onPreemptionPoint = nullptr;
    schedulingEnabled = true;
    abortCount = transmitCount = receiveCount = nvicDisableCount = nvicEnableCount = 0;
}

unsigned lockedRead( const unsigned& counter )
{
    std::lock_guard<std::mutex> lock( irqLock );
    return counter;
}

void initHandle( UART_HandleTypeDef& handle, USART_TypeDef& registers )
{
    memset( &handle, 0, sizeof( handle ) );
    registers.SR    = 0;
    handle.Instance = &registers;
    handle.gState   = HAL_UART_STATE_READY;
    handle.RxState  = HAL_UART_STATE_READY;
}

void completeTransmit( UART_HandleTypeDef& handle )
{
    // The HAL marks the transmitter idle before invoking the callback
    std::lock_guard<std::mutex> lock( irqLock );
    handle.gState = HAL_UART_STATE_READY;
    handle.TxCpltCallback( &handle );
}

// Append bytes to the armed receive buffer the way the HAL's RXNE handling does
static void append( UART_HandleTypeDef& handle, const char* data )
{
    size_t   len   = strlen( data );
    uint16_t count = len < handle.RxXferCount ? static_cast<uint16_t>( len ) : handle.RxXferCount;
    memcpy( handle.pRxBuffPtr + ( handle.RxXferSize - handle.RxXferCount ), data, count );
    handle.RxXferCount -= count;
}

uint16_t receive( UART_HandleTypeDef& handle, const char* data )
{
    std::lock_guard<std::mutex> lock( irqLock );
    if ( handle.RxState != HAL_UART_STATE_BUSY_RX )
    {
        return 0;
    }
    append( handle, data );
    uint16_t count = handle.RxXferSize - handle.RxXferCount;
    handle.RxState = HAL_UART_STATE_READY;
    handle.RxEventCallback( &handle, count );
    return count;
}

void error( UART_HandleTypeDef& handle, bool overrun, const char* data )
{
    std::lock_guard<std::mutex> lock( irqLock );
    if ( handle.RxState == HAL_UART_STATE_BUSY_RX )
    {
        append( handle, data );
    }
    if ( overrun )
    {
        handle.RxState = HAL_UART_STATE_READY;
    }
    handle.ErrorCallback( &handle );
}
}

using namespace MockHal;

// Replaces the default implementation (Thread2.cpp is excluded from the build)
// so that the tests can model the scheduler not yet being started.  The host
// always reports scheduling as enabled.
Kit::System::Thread* Kit::System::getBlockableThread() noexcept
{
    return schedulingEnabled ? Kit::System::Thread::tryGetCurrent() : nullptr;
}

// The driver's critical sections are not nested, so a plain mutex suffices
void HAL_NVIC_DisableIRQ( IRQn_Type )
{
    irqLock.lock();
    ++nvicDisableCount;
}
void HAL_NVIC_EnableIRQ( IRQn_Type )
{
    ++nvicEnableCount;
    irqLock.unlock();

    // Clear the hook before calling it: the hook can enter critical sections
    if ( onPreemptionPoint )
    {
        std::function<void()> hook = std::move( onPreemptionPoint );
        onPreemptionPoint          = nullptr;
        hook();
    }
}

HAL_UART_StateTypeDef HAL_UART_GetState( const UART_HandleTypeDef* handle )
{
    return static_cast<HAL_UART_StateTypeDef>( handle->gState | handle->RxState );
}

HAL_StatusTypeDef HAL_UART_Transmit_IT( UART_HandleTypeDef* handle, const uint8_t* data, uint16_t size )
{
    ++transmitCount;
    if ( handle->gState != HAL_UART_STATE_READY )
    {
        return HAL_BUSY;
    }
    handle->pTxBuffPtr = data;
    handle->TxXferSize = size;
    handle->gState     = HAL_UART_STATE_BUSY_TX;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UARTEx_ReceiveToIdle_IT( UART_HandleTypeDef* handle, uint8_t* data, uint16_t size )
{
    ++receiveCount;
    if ( handle->RxState != HAL_UART_STATE_READY )
    {
        return HAL_BUSY;
    }
    if ( data == nullptr || size == 0 )
    {
        return HAL_ERROR;
    }
    handle->pRxBuffPtr  = data;
    handle->RxXferSize  = size;
    handle->RxXferCount = size;
    handle->RxState     = HAL_UART_STATE_BUSY_RX;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_Abort_IT( UART_HandleTypeDef* handle )
{
    ++abortCount;
    handle->gState  = HAL_UART_STATE_READY;
    handle->RxState = HAL_UART_STATE_READY;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_RegisterCallback( UART_HandleTypeDef* handle, HAL_UART_CallbackIDTypeDef id, pUART_CallbackTypeDef callback )
{
    if ( handle->gState != HAL_UART_STATE_READY ||
         ( id == HAL_UART_TX_COMPLETE_CB_ID && failRegistration == Fail::txComplete ) ||
         ( id == HAL_UART_ERROR_CB_ID && failRegistration == Fail::error ) )
    {
        return HAL_ERROR;
    }
    if ( id == HAL_UART_TX_COMPLETE_CB_ID )
    {
        handle->TxCpltCallback = callback;
    }
    else
    {
        handle->ErrorCallback = callback;
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_UnRegisterCallback( UART_HandleTypeDef* handle, HAL_UART_CallbackIDTypeDef id )
{
    // Clearing the pointer (instead of restoring a weak default) makes unregistration visible to the test
    if ( handle->gState != HAL_UART_STATE_READY )
    {
        return HAL_ERROR;
    }
    if ( id == HAL_UART_TX_COMPLETE_CB_ID )
    {
        handle->TxCpltCallback = nullptr;
    }
    else
    {
        handle->ErrorCallback = nullptr;
    }
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_RegisterRxEventCallback( UART_HandleTypeDef* handle, pUART_RxEventCallbackTypeDef callback )
{
    if ( handle->gState != HAL_UART_STATE_READY || failRegistration == Fail::rxEvent )
    {
        return HAL_ERROR;
    }
    handle->RxEventCallback = callback;
    return HAL_OK;
}

HAL_StatusTypeDef HAL_UART_UnRegisterRxEventCallback( UART_HandleTypeDef* handle )
{
    if ( handle->gState != HAL_UART_STATE_READY )
    {
        return HAL_ERROR;
    }
    handle->RxEventCallback = nullptr;
    return HAL_OK;
}
