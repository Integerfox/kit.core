#ifndef KIT_DRIVER_I2C_ST_M32F4_TEST_MOCKHALTEST_H_
#define KIT_DRIVER_I2C_ST_M32F4_TEST_MOCKHALTEST_H_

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
    startFailure
};

/// Parameters recorded for each transmit or receive start, in call order.
struct TransferCall
{
    bool     read;
    uint16_t address;
    uint32_t options;
};

/// Recorded HAL starts and the number of entries written to the array.
extern TransferCall calls[8];
extern unsigned     callCount;

/// Callback ID whose registration fails; -1 permits all registrations.
extern int      failRegistration;
/// Number of active transfers successfully aborted by the mock.
extern unsigned abortCount;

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