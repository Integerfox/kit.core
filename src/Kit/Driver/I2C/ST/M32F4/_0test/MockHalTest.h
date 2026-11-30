#ifndef KIT_DRIVER_I2C_ST_M32F4_TEST_MOCKHALTEST_H_
#define KIT_DRIVER_I2C_ST_M32F4_TEST_MOCKHALTEST_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "MockHal.h"

namespace MockHal {

/// Scripted outcome for one HAL transfer-start call.
enum class Outcome
{
    complete,
    addressNack,
    dataNack,
    arbitrationLost,
    hang,
    startFailure,
    busyTimeout,   //!< HAL_BUSY with HAL_I2C_ERROR_TIMEOUT, i.e. a stuck busy flag
    foreignEvent,  //!< Callbacks for a different handle, then the transfer hangs
    busError       //!< Bus error that leaves the peripheral owning the bus
};

/// Parameters recorded for each transmit or receive start, in call order.
struct TransferCall
{
    bool     read;
    uint16_t address;
    uint32_t options;
    uint16_t size;
    uint8_t  data[4];  //!< First bytes of a transmit buffer
};

/// Recorded HAL starts and the number of entries written to the array.
extern TransferCall calls[8];
extern unsigned     callCount;

/// Callback ID whose registration fails; -1 permits all registrations.
extern int failRegistration;
/// Number of active transfers successfully aborted by the mock.
extern unsigned abortCount;
/// Number of HAL_I2C_Init calls.
extern unsigned initCount;
/// Number of upcoming HAL_I2C_Init calls that fail.
extern unsigned failInitCount;
/// Make HAL_I2C_DeInit fail.
extern bool failDeInit;
/// Make HAL_I2C_Master_Abort_IT fail even when a transfer is active.
extern bool failAbort;
/// Bytes copied into the destination buffer of a completed receive.
extern uint8_t rxBytes[4];

/// Deliver a successful completion on a worker thread instead of synchronously.
extern bool asyncCompletion;

/// Reset the script and observations before each independent test section.
void resetMock();

/// Queue one transfer outcome; the mock supports up to eight per reset.
void script( Outcome outcome );

/// Join the worker after a transfer using asyncCompletion.
void joinCallback();
}
#endif