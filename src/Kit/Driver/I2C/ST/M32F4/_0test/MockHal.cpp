#include "MockHalTest.h"
#include <chrono>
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
bool               asyncCompletion;
static std::thread callbackThread;

void resetMock()
{
    // Catch2 provides a fresh driver and handle for each section.
    outcomeCount = outcomeIndex = callCount = abortCount = 0;
    failRegistration                                     = -1;
    asyncCompletion                                      = false;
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
// Keep HAL start-up elapsed time at zero; semaphore timeouts use the host OS clock.
uint32_t HAL_GetTick()
{
    return 0;
}

static HAL_StatusTypeDef begin( I2C_HandleTypeDef* handle, uint16_t address, uint16_t size, uint32_t options, bool read )
{
    // Consume one scripted outcome per HAL start and retain the call for assertions.
    if ( outcomeIndex >= outcomeCount || callCount >= 8 )
    {
        return HAL_ERROR;
    }
    Outcome outcome    = outcomes[outcomeIndex++];
    calls[callCount++] = { read, address, options };
    if ( outcome == Outcome::startFailure )
    {
        return HAL_ERROR;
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
    if ( asyncCompletion && outcome == Outcome::complete )
    {
        // The worker allows the caller to enter the real Kit semaphore wait.
        callbackThread = std::thread( [handle, read]() {
            std::this_thread::sleep_for( std::chrono::milliseconds( 5 ) );
            handle->State         = HAL_I2C_STATE_READY;
            handle->Instance->SR2 = 0;
            handle->callbacks[read ? HAL_I2C_MASTER_RX_COMPLETE_CB_ID : HAL_I2C_MASTER_TX_COMPLETE_CB_ID]( handle );
        } );
        return HAL_OK;
    }
    handle->State = HAL_I2C_STATE_READY;
    if ( outcome == Outcome::complete )
    {
        // Retain master ownership for no-stop frames; otherwise model the stop.
        if ( options == I2C_FIRST_AND_LAST_FRAME || options == I2C_OTHER_AND_LAST_FRAME )
        {
            handle->Instance->SR2 = 0;
        }
        handle->callbacks[read ? HAL_I2C_MASTER_RX_COMPLETE_CB_ID : HAL_I2C_MASTER_TX_COMPLETE_CB_ID]( handle );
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
HAL_StatusTypeDef HAL_I2C_Master_Seq_Transmit_IT( I2C_HandleTypeDef* handle, uint16_t address, uint8_t*, uint16_t size, uint32_t options )
{
    return begin( handle, address, size, options, false );
}
HAL_StatusTypeDef HAL_I2C_Master_Seq_Receive_IT( I2C_HandleTypeDef* handle, uint16_t address, uint8_t*, uint16_t size, uint32_t options )
{
    return begin( handle, address, size, options, true );
}
HAL_StatusTypeDef HAL_I2C_Master_Abort_IT( I2C_HandleTypeDef* handle, uint16_t )
{
    // Model a successful abort only while a transfer is active.
    if ( handle->State == HAL_I2C_STATE_READY )
    {
        return HAL_ERROR;
    }
    ++abortCount;
    handle->State         = HAL_I2C_STATE_READY;
    handle->Instance->SR2 = 0;
    return HAL_OK;
}
// These simple host stubs do not model MSP initialization or callback reset.
HAL_StatusTypeDef HAL_I2C_Init( I2C_HandleTypeDef* handle )
{
    handle->State = HAL_I2C_STATE_READY;
    return HAL_OK;
}
HAL_StatusTypeDef HAL_I2C_DeInit( I2C_HandleTypeDef* handle )
{
    handle->State = HAL_I2C_STATE_READY;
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