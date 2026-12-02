#ifndef KIT_IO_SERIAL_ST_M32F4_TEST_MOCKHALTEST_H_
#define KIT_IO_SERIAL_ST_M32F4_TEST_MOCKHALTEST_H_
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
#include <functional>

namespace MockHal {

/// Callback registration that the mock HAL rejects
enum class Fail
{
    none,
    txComplete,
    rxEvent,
    error
};

/// Registration to fail (Fail::none permits all registrations)
extern Fail failRegistration;
/// Number of HAL_UART_Abort_IT calls
extern unsigned abortCount;
/// Number of HAL_UART_Transmit_IT calls (including rejected calls)
extern unsigned transmitCount;
/// Number of HAL_UARTEx_ReceiveToIdle_IT calls (including rejected calls)
extern unsigned receiveCount;
/// Number of HAL_NVIC_DisableIRQ calls
extern unsigned nvicDisableCount;
/// Number of HAL_NVIC_EnableIRQ calls
extern unsigned nvicEnableCount;

/** Controls the test's Kit::System::getBlockableThread(): false models the
    scheduler not yet being started, i.e. no caller can block.
 */
extern bool schedulingEnabled;

/// Reset the observations and failure injection before each test section.
void resetMock();

/** Returns 'counter' read under the modeled IRQ lock.  The NVIC and transmit
    counters only change inside the driver's (modeled) critical sections or
    inside a modeled interrupt, so observing a value also proves that the
    critical section/interrupt that changed it has completed.  Intended for
    waitForCondition() predicates.
 */
unsigned lockedRead( const unsigned& counter );

/** One-shot hook that is called (and cleared) when the driver next exits a
    critical section, i.e. at the first point where the calling thread could
    be preempted.  Used to model another thread running at that point.
 */
extern std::function<void()> onPreemptionPoint;

/// Initialize an idle UART handle that uses the specified registers.
void initHandle( UART_HandleTypeDef& handle, USART_TypeDef& registers );

/// Model the transmit-complete interrupt of the in-progress transmit.
void completeTransmit( UART_HandleTypeDef& handle );

/** Model a receive-to-idle event: appends 'data' (truncated to the remaining
    armed buffer space) to the armed receive buffer and invokes the registered
    callback with the total number of bytes received by the reception.
    Returns the number of bytes reported (zero when the receiver is not armed).
 */
uint16_t receive( UART_HandleTypeDef& handle, const char* data );

/** Model an RX error interrupt, after the HAL has appended 'data' to the
    armed receive buffer.  Like the HAL, an overrun aborts the in-progress
    reception (without reporting its bytes) before the callback is invoked;
    parity, noise, and framing errors leave the reception running.
 */
void error( UART_HandleTypeDef& handle, bool overrun, const char* data = "" );
}
#endif
