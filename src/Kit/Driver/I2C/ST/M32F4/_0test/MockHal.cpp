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
#include <chrono>
#include <string.h>
#include <thread>

/** Host HAL substitute: consumes scripted transfer results and invokes the
    driver's registered callbacks without simulating actual I2C hardware.
    The non-async paths invoke callbacks during the HAL start call, allowing
    the tests to exercise completion before the driver begins waiting.
 */
namespace MockHal {
static Outcome     outcomes[8];
static unsigned    outcomeCount;
static unsigned    outcomeIndex;
TransferCall       calls[8];
unsigned           callCount;
int                failRegistration = -1;
unsigned           abortCount;
unsigned           initCount;
unsigned           failInitCount;
bool               failDeInit;
bool               failAbort;
uint8_t            rxBytes[4];
bool               asyncCompletion;
static std::thread callbackThread;

void resetMock()
{
    // Catch2 provides a fresh driver and handle for each section.
    outcomeCount = outcomeIndex = callCount = abortCount = initCount = failInitCount = 0;
    failRegistration                                                                 = -1;
    failDeInit = failAbort = asyncCompletion = false;
    memset( rxBytes, 0, sizeof( rxBytes ) );
}

void script( Outcome outcome )
{
    // The test controls are responsible for keeping the script within eight entries.
    outcomes[outcomeCount++] = outcome;
}
void joinCallback()
{
    // The test calls this after its asynchronous transfer has returned.
    callbackThread.join();
}
}

using namespace MockHal;

// Provide the state and error queries used by the production driver.
HAL_I2C_StateTypeDef HAL_I2C_GetState( I2C_HandleTypeDef* handle )
{
    return handle->State;
}
uint32_t HAL_I2C_GetError( I2C_HandleTypeDef* handle )
{
    return handle->ErrorCode;
}
// Match the 48 MHz APB1 clock of the NUCLEO-F413ZH BSPs.
uint32_t HAL_RCC_GetPCLK1Freq()
{
    return 48000000;
}

static HAL_StatusTypeDef begin( I2C_HandleTypeDef* handle, uint16_t address, uint8_t* buffer, uint16_t size, uint32_t options, bool read )
{
    // Consume one scripted outcome per HAL start and retain the call for assertions.
    if ( outcomeIndex >= outcomeCount || callCount >= 8 )
    {
        return HAL_ERROR;
    }
    Outcome       outcome = outcomes[outcomeIndex++];
    TransferCall& call    = calls[callCount++];
    call                  = { read, address, options, size, {} };
    if ( !read )
    {
        memcpy( call.data, buffer, size < sizeof( call.data ) ? size : sizeof( call.data ) );
    }
    if ( outcome == Outcome::startFailure )
    {
        return HAL_ERROR;
    }
    if ( outcome == Outcome::busyTimeout )
    {
        handle->ErrorCode |= HAL_I2C_ERROR_TIMEOUT;
        return HAL_BUSY;
    }
    handle->ErrorCode     = 0;
    handle->XferCount     = size;
    handle->State         = read ? HAL_I2C_STATE_BUSY_RX : HAL_I2C_STATE_BUSY_TX;
    handle->Instance->SR2 = I2C_SR2_MSL;
    // A hung transfer leaves HAL busy and deliberately never calls back.
    if ( outcome == Outcome::hang )
    {
        return HAL_OK;
    }
    if ( outcome == Outcome::foreignEvent )
    {
        I2C_TypeDef       foreignRegisters = {};
        I2C_HandleTypeDef foreign          = { &foreignRegisters, { 100000 }, 0, 0, HAL_I2C_ERROR_AF, HAL_I2C_STATE_READY, {} };
        handle->callbacks[HAL_I2C_MASTER_TX_COMPLETE_CB_ID]( &foreign );
        handle->callbacks[HAL_I2C_MASTER_RX_COMPLETE_CB_ID]( &foreign );
        handle->callbacks[HAL_I2C_ERROR_CB_ID]( &foreign );
        return HAL_OK;
    }
    if ( asyncCompletion && outcome == Outcome::complete )
    {
        // The worker allows the caller to enter the real Kit semaphore wait.
        callbackThread = std::thread( [handle, read, buffer, size]() {
            std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
            if ( read )
            {
                memcpy( buffer, rxBytes, size < sizeof( rxBytes ) ? size : sizeof( rxBytes ) );
            }
            handle->State         = HAL_I2C_STATE_READY;
            handle->Instance->SR2 = 0;
            handle->callbacks[read ? HAL_I2C_MASTER_RX_COMPLETE_CB_ID : HAL_I2C_MASTER_TX_COMPLETE_CB_ID]( handle );
        } );
        return HAL_OK;
    }
    handle->State = HAL_I2C_STATE_READY;
    if ( outcome == Outcome::complete )
    {
        if ( read )
        {
            memcpy( buffer, rxBytes, size < sizeof( rxBytes ) ? size : sizeof( rxBytes ) );
        }
        // Retain master ownership for no-stop frames; otherwise model the stop.
        if ( options == I2C_FIRST_AND_LAST_FRAME || options == I2C_OTHER_AND_LAST_FRAME )
        {
            handle->Instance->SR2 = 0;
        }
        handle->callbacks[read ? HAL_I2C_MASTER_RX_COMPLETE_CB_ID : HAL_I2C_MASTER_TX_COMPLETE_CB_ID]( handle );
    }
    else if ( outcome == Outcome::busError )
    {
        // Like the real HAL, a bus error does not generate a STOP, so master ownership is retained.
        handle->ErrorCode = HAL_I2C_ERROR_BERR;
        handle->callbacks[HAL_I2C_ERROR_CB_ID]( handle );
    }
    else
    {
        // A reduced transfer count distinguishes a data NACK from an address NACK.
        handle->ErrorCode = outcome == Outcome::arbitrationLost ? HAL_I2C_ERROR_ARLO : HAL_I2C_ERROR_AF;
        if ( outcome == Outcome::dataNack )
        {
            --handle->XferCount;
        }
        handle->Instance->SR2 = 0;
        handle->callbacks[HAL_I2C_ERROR_CB_ID]( handle );
    }
    return HAL_OK;
}

// Both sequential HAL operations use the same script and call recorder.
HAL_StatusTypeDef HAL_I2C_Master_Seq_Transmit_IT( I2C_HandleTypeDef* handle, uint16_t address, uint8_t* buffer, uint16_t size, uint32_t options )
{
    return begin( handle, address, buffer, size, options, false );
}
HAL_StatusTypeDef HAL_I2C_Master_Seq_Receive_IT( I2C_HandleTypeDef* handle, uint16_t address, uint8_t* buffer, uint16_t size, uint32_t options )
{
    return begin( handle, address, buffer, size, options, true );
}
HAL_StatusTypeDef HAL_I2C_Master_Abort_IT( I2C_HandleTypeDef* handle, uint16_t )
{
    // Model a successful abort only while a transfer is active.
    if ( handle->State == HAL_I2C_STATE_READY || failAbort )
    {
        return HAL_ERROR;
    }
    ++abortCount;
    handle->State         = HAL_I2C_STATE_READY;
    handle->Instance->SR2 = 0;
    return HAL_OK;
}
// Model the HAL resetting callbacks when initialized from the reset state.
HAL_StatusTypeDef HAL_I2C_Init( I2C_HandleTypeDef* handle )
{
    ++initCount;
    if ( failInitCount )
    {
        --failInitCount;
        return HAL_ERROR;
    }
    if ( handle->State == HAL_I2C_STATE_RESET )
    {
        handle->callbacks[0] = handle->callbacks[1] = handle->callbacks[2] = nullptr;
    }
    handle->State = HAL_I2C_STATE_READY;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_DeInit( I2C_HandleTypeDef* handle )
{
    if ( failDeInit )
    {
        return HAL_ERROR;
    }
    handle->State = HAL_I2C_STATE_RESET;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_RegisterCallback( I2C_HandleTypeDef* handle, HAL_I2C_CallbackIDTypeDef id, pI2C_CallbackTypeDef callback )
{
    // Allow tests to inject a registration failure at a particular callback ID.
    if ( static_cast<int>( id ) == failRegistration )
    {
        return HAL_ERROR;
    }
    handle->callbacks[id] = callback;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_UnRegisterCallback( I2C_HandleTypeDef* handle, HAL_I2C_CallbackIDTypeDef id )
{
    // Clearing the pointer makes registration rollback visible to the test.
    handle->callbacks[id] = nullptr;
    return HAL_OK;
}