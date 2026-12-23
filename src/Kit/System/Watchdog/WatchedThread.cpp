/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "WatchedThread.h"

using namespace Kit::System::Watchdog;

/////////////////////////
WatchedThread::WatchedThread( uint32_t wdogTimeoutMs, const char* threadName ) noexcept
    : m_threadName( threadName )
    , m_currentCountMs( wdogTimeoutMs )
    , m_wdogTimeoutMs( wdogTimeoutMs )
{
}