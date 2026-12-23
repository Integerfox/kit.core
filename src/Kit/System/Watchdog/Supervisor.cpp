/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Supervisor.h"
#include "Hal.h"
#include "Kit/System/ElapsedTime.h"
#include "Kit/System/Mutex.h"
#include "Kit/System/Thread.h"
#include "Kit/Text/FString.h"

using namespace Kit::System::Watchdog;
using namespace Kit::System;

/////////////////////////
// Static member definitions
Kit::Container::SList<WatchedThread> Supervisor::m_watchedThreads;
Kit::System::Mutex                   Supervisor::m_mutex;
uint32_t                             Supervisor::m_currentTick;
bool                                 Supervisor::m_isEnabled;
uint32_t                             Supervisor::m_timeMarker;

/////////////////////////

void Supervisor::beginWatching( WatchedThread& threadToMonitor ) noexcept
{
    Kit::System::Mutex::ScopeLock criticalSection( m_mutex );

    // Reset the thread's countdown timer
    threadToMonitor.m_currentCountMs = threadToMonitor.m_wdogTimeoutMs;

    // The caller may be a non-KIT thread, i.e. it does not have a KIT thread name
    if ( threadToMonitor.m_threadName == nullptr )
    {
        Kit::System::Thread* currentThread = Kit::System::Thread::tryGetCurrent();
        threadToMonitor.m_threadName       = currentThread ? currentThread->getName() : nullptr;
    }

    // Add to the list
    m_watchedThreads.put( threadToMonitor );
}

void Supervisor::endWatching( WatchedThread& threadBeingMonitored ) noexcept
{
    Kit::System::Mutex::ScopeLock criticalSection( m_mutex );

    // Remove from the list
    m_watchedThreads.remove( threadBeingMonitored );

    // The name is owned by the Thread object, which can be deleted once it is no longer watched
    Kit::System::Thread* currentThread = Kit::System::Thread::tryGetCurrent();
    if ( currentThread && threadBeingMonitored.m_threadName == currentThread->getName() )
    {
        threadBeingMonitored.m_threadName = nullptr;
    }
}

void Supervisor::monitorThreads( const WatchedThread* supervisorThread ) noexcept
{
    // Not enabled -->do nothing
    if ( !m_isEnabled )
    {
        return;
    }

    // Use tick divider to reduce monitoring frequency
    m_currentTick++;
    if ( m_currentTick >= OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER )
    {
        // Housekeeping
        m_currentTick  = 0;
        uint32_t now   = Kit::System::ElapsedTime::milliseconds();
        uint32_t delta = Kit::System::ElapsedTime::deltaMilliseconds( m_timeMarker, now );
        m_timeMarker   = now;

        // Note: The mutex is NOT held when tripping the watchdog
        Kit::Text::FString<OPTION_KIT_SYSTEM_WATCHDOG_MAX_THREAD_NAME> threadName;
        if ( updateThreads( delta, supervisorThread, threadName ) )
        {
            Kit_System_Watchdog_hal_kick_wdog();
        }
        else
        {
            Supervisor::tripWdog( threadName.isEmpty() ? nullptr : threadName.getString() );
        }
    }
}

bool Supervisor::updateThreads( uint32_t elapsedMs, const WatchedThread* supervisorThread, Kit::Text::IString& dstThreadName ) noexcept
{
    Kit::System::Mutex::ScopeLock criticalSection( m_mutex );

    bool                 isSupervisorLate = supervisorThread && supervisorThread->m_currentCountMs <= elapsedMs;
    const WatchedThread* expiredThread    = nullptr;
    WatchedThread*       thread           = m_watchedThreads.first();
    while ( thread )
    {
        // Even a thread that was just reloaded would appear expired
        if ( thread->m_wdogTimeoutMs <= elapsedMs )
        {
            isSupervisorLate = true;
        }

        if ( thread->m_currentCountMs > elapsedMs )
        {
            thread->m_currentCountMs -= elapsedMs;
        }
        else
        {
            thread->m_currentCountMs = 0;
            if ( expiredThread == nullptr )
            {
                expiredThread = thread;
            }
        }
        thread = m_watchedThreads.next( *thread );
    }

    if ( !isSupervisorLate && expiredThread == nullptr )
    {
        return true;
    }

    // Copy the name because the thread can terminate once the mutex is released
    const WatchedThread* culprit = isSupervisorLate ? supervisorThread : expiredThread;
    dstThreadName                = culprit ? culprit->m_threadName : nullptr;
    return false;
}

void Supervisor::reloadThread( WatchedThread& thread ) noexcept
{
    Kit::System::Mutex::ScopeLock criticalSection( m_mutex );

    // Reset the thread's countdown timer
    thread.m_currentCountMs = thread.m_wdogTimeoutMs;
}

/////////////////////////
// Supervisor class static method implementations

bool Supervisor::enableWdog() noexcept
{
    bool result = Kit_System_Watchdog_hal_enable_wdog();
    if ( result )
    {
        m_timeMarker = Kit::System::ElapsedTime::milliseconds();
        m_isEnabled  = true;
    }
    return result;
}

void Supervisor::tripWdog( const char* threadName ) noexcept
{
    // Ensure watchdog is enabled before tripping
    if ( !m_isEnabled )
    {
        enableWdog();
    }

    // Trip the watchdog to force system reset
    Kit_System_Watchdog_hal_trip_wdog( threadName ? threadName : OPTION_KIT_SYSTEM_WATCHDOG_UNKNOWN_THREAD_NAME );
}