/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/System/Watchdog/Supervisor.h"
#include "Kit/System/Watchdog/WatchedThread.h"
#include "Kit/System/Watchdog/WatchedEventThread.h"
#include "Kit/System/Watchdog/WatchedRawThread.h"
#include "Kit/System/Watchdog/Hal.h"
#include "Kit/System/_testsupport/ShutdownUnitTesting.h"
#include "catch2/catch_test_macros.hpp"
#include "Kit/System/Trace.h"
#include "Kit/System/Api.h"
#include "Kit/System/ElapsedTime.h"
#include "Kit/System/EventLoop.h"
#include "Kit/System/Semaphore.h"
#include "Kit/System/Thread.h"
#include <atomic>
#include <functional>
#include <string>
#include <thread>

#define SECT_ "_0test"

//------------------------------------------------------------------------------
// Test clock: time only advances when the test says so
//------------------------------------------------------------------------------

static std::atomic<uint32_t> nowMs_( 0 );

uint32_t Kit::System::ElapsedTime::milliseconds() noexcept
{
    return nowMs_;
}

uint64_t Kit::System::ElapsedTime::millisecondsEx() noexcept
{
    return nowMs_;
}

//------------------------------------------------------------------------------
// HAL Stub Implementation for Testing
//------------------------------------------------------------------------------

static bool          watchdogEnabled_ = false;
static unsigned long kickCount_       = 0;
static unsigned long tripCount_       = 0;
static std::string   tripThreadName_;

/// Optional action that is executed while the watchdog is being tripped
static std::function<void()> onTrip_;

bool Kit_System_Watchdog_hal_enable_wdog( void )
{
    KIT_SYSTEM_TRACE_MSG( SECT_, "WATCHDOG_HAL: Enabling watchdog (stub implementation)" );
    watchdogEnabled_ = true;
    kickCount_       = 0;
    tripCount_       = 0;
    return true;  // Success
}

void Kit_System_Watchdog_hal_kick_wdog( void )
{
    if ( watchdogEnabled_ )
    {
        kickCount_++;
        KIT_SYSTEM_TRACE_MSG( SECT_, "WATCHDOG_HAL: Kick #%lu", kickCount_ );
    }
}

void Kit_System_Watchdog_hal_trip_wdog( const char* threadName )
{
    tripCount_++;
    tripThreadName_ = threadName;
    KIT_SYSTEM_TRACE_MSG( SECT_, "WATCHDOG_HAL: TRIP WATCHDOG #%lu, thread=%s - System would reset here!", tripCount_, threadName );
    KIT_SYSTEM_TRACE_MSG( SECT_, "*** WATCHDOG TRIP: System would reset now! ***" );
    if ( onTrip_ )
    {
        onTrip_();
    }
}

//------------------------------------------------------------------------------
// Test Constants
//------------------------------------------------------------------------------

#define TICK_MS 10
#define PASS_MS ( TICK_MS * OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER )

// Expires in the 4th pass of the Supervisor's thread checks
#define TEST_TIMEOUT_SHORT_MS  ( 3 * PASS_MS + TICK_MS )
#define TEST_TIMEOUT_MEDIUM_MS 1000
#define TEST_TIMEOUT_LONG_MS   2000
#define TEST_HEALTH_CHECK_MS   50

// Only reached when a test fails
#define TEST_MAX_WAIT_MS 5000

using namespace Kit::System;
using namespace Kit::System::Watchdog;


////////////////////////////////////////////////////////////////////////////////
namespace {
class FailingHealthCheckThread : public Kit::System::Watchdog::WatchedEventThread
{
public:
    ///
    bool m_shouldFailHealthCheck;
    ///
    int m_healthCheckCallCount;

public:
    FailingHealthCheckThread( uint32_t wdogTimeoutMs, uint32_t healthCheckIntervalMs, bool isSupervisor = false )
        : Kit::System::Watchdog::WatchedEventThread( wdogTimeoutMs, healthCheckIntervalMs, isSupervisor )
        , m_shouldFailHealthCheck( false )
        , m_healthCheckCallCount( 0 )
    {
    }


protected:
    bool performHealthCheck() noexcept override
    {
        m_healthCheckCallCount++;
        KIT_SYSTEM_TRACE_MSG( SECT_, "Health check called %d times, should fail: %s", m_healthCheckCallCount, m_shouldFailHealthCheck ? "true" : "false" );
        return !m_shouldFailHealthCheck;
    }
};

/// Watches the thread that it runs in, until it is told to stop
class WatchedRunnable : public Kit::System::IRunnable
{
public:
    ///
    RawThread m_wdog{ 60000 };
    ///
    Semaphore m_started;
    ///
    Semaphore m_stop;
    ///
    Semaphore m_stopped;

protected:
    void entry() noexcept override
    {
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( m_wdog );
        m_started.signal();
        m_stop.wait();
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( m_wdog );
        m_stopped.signal();
    }
};

/// Runs exactly one pass of the Supervisor's thread checks, without advancing the time
void runMonitorPass( WatchedEventThread& supervisor )
{
    for ( int i = 0; i < OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER; i++ )
    {
        supervisor.monitorWdog();
    }
}

/// Runs passes of the Supervisor's thread checks. Each pass takes PASS_MS
void runTimedMonitorPasses( int numPasses )
{
    for ( int i = 0; i < numPasses * OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER; i++ )
    {
        nowMs_ += TICK_MS;
        Supervisor::monitorThreads();
    }
}

/// The Supervisor can not be disabled by the application
class DisableableSupervisor : public Supervisor
{
public:
    static void disable() { m_isEnabled = false; }
};

/// Runs a fixed number of event loop iterations, that take TICK_MS each, and then terminates
class SteppedEventLoop : public EventLoop
{
public:
    ///
    Semaphore m_done;

public:
    ///
    SteppedEventLoop( int numIterations, IWatchedEventLoop& watchdog )
        : EventLoop( TICK_MS, nullptr, &watchdog )
        , m_iterationsLeft( numIterations )
    {
    }

protected:
    ///
    bool waitAndProcessEvents( bool skipWait = false ) noexcept override
    {
        if ( m_iterationsLeft == 0 )
        {
            return false;
        }
        m_iterationsLeft--;
        nowMs_ += TICK_MS;
        return EventLoop::waitAndProcessEvents( true );
    }

    ///
    void stopEventLoop() noexcept override
    {
        EventLoop::stopEventLoop();
        m_done.signal();
    }

protected:
    ///
    int m_iterationsLeft;
};

}  // end anonymous namespace


////////////////////////////////////////////////////////////////////////////////
TEST_CASE( "watchdog" )
{
    KIT_SYSTEM_TRACE_FUNC( SECT_ );

    SECTION( "supervisor basic operations" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing Supervisor class basic operations" );

        watchdogEnabled_ = false;
        kickCount_       = 0;
        tripCount_       = 0;

        bool enabled = Supervisor::enableWdog();
        REQUIRE( enabled == true );
        REQUIRE( watchdogEnabled_ == true );

        unsigned long tripCountBefore = tripCount_;
        Supervisor::tripWdog();
        KIT_SYSTEM_TRACE_MSG( SECT_, "Supervisor tripped hardware watchdog via API" );
        REQUIRE( tripCount_ == tripCountBefore + 1 );
        REQUIRE( tripThreadName_ == OPTION_KIT_SYSTEM_WATCHDOG_UNKNOWN_THREAD_NAME );
    }

    SECTION( "supervisor not enabled" )
    {
        Supervisor::enableWdog();
        DisableableSupervisor::disable();
        watchdogEnabled_ = false;

        // The threads are not checked
        runTimedMonitorPasses( 1 );
        REQUIRE( kickCount_ == 0 );
        REQUIRE( tripCount_ == 0 );

        // A trip enables the watchdog first
        Supervisor::tripWdog( "CULPRIT" );
        REQUIRE( watchdogEnabled_ == true );
        REQUIRE( tripCount_ == 1 );
        REQUIRE( tripThreadName_ == "CULPRIT" );
        runTimedMonitorPasses( 1 );
        REQUIRE( kickCount_ == 1 );
    }

    SECTION( "endWatching() from a different thread does not clear the captured name" )
    {
        RawThread captured( 60000 );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( captured );
        const char* capturedName = captured.m_threadName;
        REQUIRE( capturedName != nullptr );

        std::thread nativeThread( [&captured]() { KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( captured ); } );
        nativeThread.join();
        REQUIRE( captured.m_inListPtr_ == nullptr );
        REQUIRE( captured.m_threadName == capturedName );
    }

    SECTION( "thread name capture" )
    {
        // Captured from the calling KIT thread
        RawThread captured( 60000 );
        REQUIRE( captured.m_threadName == nullptr );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( captured );
        REQUIRE( std::string( captured.m_threadName ) == Thread::myName() );
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( captured );
        REQUIRE( captured.m_threadName == nullptr );

        // A name provided by the application is never replaced
        RawThread named( 60000, "NAMED" );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( named );
        REQUIRE( std::string( named.m_threadName ) == "NAMED" );
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( named );
        REQUIRE( std::string( named.m_threadName ) == "NAMED" );

        // A non-KIT thread does not have a name
        RawThread   nonKit( 60000 );
        std::thread nativeThread( [&nonKit]() { KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( nonKit ); } );
        nativeThread.join();
        REQUIRE( nonKit.m_threadName == nullptr );
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( nonKit );
    }

    SECTION( "restart in a different thread captures the new name" )
    {
        WatchedRunnable runnable;
        for ( const char* name : { "FIRST", "SECOND" } )
        {
            Thread* thread = Thread::create( runnable, name );
            REQUIRE( thread );
            REQUIRE( runnable.m_started.timedWait( TEST_MAX_WAIT_MS ) );
            REQUIRE( runnable.m_wdog.m_threadName == thread->getName() );
            REQUIRE( std::string( runnable.m_wdog.m_threadName ) == name );

            runnable.m_stop.signal();
            REQUIRE( runnable.m_stopped.timedWait( TEST_MAX_WAIT_MS ) );
            Thread::destroy( *thread, 100 );
            REQUIRE( runnable.m_wdog.m_threadName == nullptr );
        }
    }

    SECTION( "late supervisor is reported instead of a healthy thread" )
    {
        static constexpr uint32_t shortTimeoutMs = 50;

        TimerManager       timerManager;
        RawThread          hung( 60000, "HUNG" );
        RawThread          healthy( shortTimeoutMs, "HEALTHY" );
        WatchedEventThread supervisor( 60000, 30000, true );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( healthy );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( hung );
        supervisor.startWatcher( timerManager );
        Supervisor::enableWdog();

        // Just in time
        nowMs_ += shortTimeoutMs - 1;
        runMonitorPass( supervisor );
        REQUIRE( tripCount_ == 0 );
        REQUIRE( kickCount_ == 1 );

        // Late
        nowMs_ += shortTimeoutMs;
        Supervisor::reloadThread( healthy );
        runMonitorPass( supervisor );
        REQUIRE( tripCount_ == 1 );
        REQUIRE( tripThreadName_ == Thread::myName() );

        // The supervisor's WatchedThread is not known
        nowMs_ += shortTimeoutMs;
        Supervisor::reloadThread( healthy );
        for ( int i = 0; i < OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER; i++ )
        {
            Supervisor::monitorThreads();
        }
        REQUIRE( tripCount_ == 2 );
        REQUIRE( tripThreadName_ == OPTION_KIT_SYSTEM_WATCHDOG_UNKNOWN_THREAD_NAME );

        // A trip does not make the supervisor appear late in the next pass
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( healthy );
        hung.m_currentCountMs = 0;
        runMonitorPass( supervisor );
        runMonitorPass( supervisor );
        REQUIRE( tripCount_ == 4 );
        REQUIRE( tripThreadName_ == "HUNG" );
        REQUIRE( kickCount_ == 1 );

        supervisor.stopWatcher();
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( hung );
    }

    SECTION( "other threads are not blocked while the watchdog is tripped" )
    {
        RawThread   expired( TEST_TIMEOUT_SHORT_MS, "EXPIRED" );
        RawThread   other( TEST_TIMEOUT_LONG_MS, "OTHER" );
        Semaphore   reloaded;
        std::thread otherThread;
        bool        wasReloaded = false;
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( expired );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( other );
        Supervisor::enableWdog();

        // The timeout is only reached when the test fails
        onTrip_ = [&]() {
            otherThread = std::thread( [&]() { Supervisor::reloadThread( other ); reloaded.signal(); } );
            wasReloaded = reloaded.timedWait( 5000 );
        };
        expired.m_currentCountMs = 0;
        runTimedMonitorPasses( 1 );
        onTrip_ = nullptr;
        REQUIRE( otherThread.joinable() );
        otherThread.join();

        REQUIRE( tripCount_ == 1 );
        REQUIRE( tripThreadName_ == "EXPIRED" );
        REQUIRE( wasReloaded );
        REQUIRE( other.m_currentCountMs == TEST_TIMEOUT_LONG_MS );

        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( expired );
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( other );
    }

    SECTION( "long thread names are truncated" )
    {
        const std::string maxName( OPTION_KIT_SYSTEM_WATCHDOG_MAX_THREAD_NAME, 'x' );
        const std::string longName = maxName + "y";
        RawThread         expired( TEST_TIMEOUT_SHORT_MS, longName.c_str() );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( expired );
        Supervisor::enableWdog();

        expired.m_currentCountMs = 0;
        runTimedMonitorPasses( 1 );
        REQUIRE( tripCount_ == 1 );
        REQUIRE( tripThreadName_ == maxName );

        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( expired );
    }

    SECTION( "expired thread is reported, supervisor first" )
    {
        TimerManager       timerManager;
        RawThread          other( 60000, "OTHER" );
        RawThread          unknown( 60000 );
        WatchedEventThread supervisor( 60000, 30000, true );
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( other );
        std::thread nativeThread( [&unknown]() { KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( unknown ); } );
        nativeThread.join();
        supervisor.startWatcher( timerManager );
        Supervisor::enableWdog();

        // All healthy
        runMonitorPass( supervisor );
        REQUIRE( tripCount_ == 0 );
        REQUIRE( kickCount_ == 1 );

        // Late supervisor: it is the last thread in the list, but it is reported
        supervisor.m_currentCountMs = 0;
        other.m_currentCountMs      = 0;
        runMonitorPass( supervisor );
        REQUIRE( tripCount_ == 1 );
        REQUIRE( tripThreadName_ == Thread::myName() );

        // Supervisor on time
        Supervisor::reloadThread( supervisor );
        runMonitorPass( supervisor );
        REQUIRE( tripCount_ == 2 );
        REQUIRE( tripThreadName_ == "OTHER" );

        // Thread without a name
        Supervisor::reloadThread( other );
        unknown.m_currentCountMs = 0;
        runMonitorPass( supervisor );
        REQUIRE( tripCount_ == 3 );
        REQUIRE( tripThreadName_ == OPTION_KIT_SYSTEM_WATCHDOG_UNKNOWN_THREAD_NAME );
        REQUIRE( kickCount_ == 1 );

        supervisor.stopWatcher();
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( unknown );
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( other );
    }

    SECTION( "watched thread construction" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing WatchedThread construction and properties" );

        WatchedThread thread1( TEST_TIMEOUT_LONG_MS );
        REQUIRE( thread1.m_wdogTimeoutMs == TEST_TIMEOUT_LONG_MS );
        REQUIRE( thread1.m_currentCountMs == TEST_TIMEOUT_LONG_MS );

        WatchedThread thread2( TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( thread2.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( thread2.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS );
    }

    SECTION( "supervisor thread management" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing Supervisor thread management" );

        Supervisor::enableWdog();

        WatchedThread thread1( TEST_TIMEOUT_MEDIUM_MS );
        WatchedThread thread2( TEST_TIMEOUT_LONG_MS );

        // Verify not in list initially
        REQUIRE( thread1.m_inListPtr_ == nullptr );
        REQUIRE( thread2.m_inListPtr_ == nullptr );

        // Begin watching and verify they are added to supervisor's list
        thread1.m_currentCountMs = thread1.m_wdogTimeoutMs - 1;
        thread2.m_currentCountMs = thread2.m_wdogTimeoutMs - 1;
        Supervisor::beginWatching( thread1 );
        Supervisor::beginWatching( thread2 );

        REQUIRE( thread1.m_currentCountMs == thread1.m_wdogTimeoutMs );
        REQUIRE( thread2.m_currentCountMs == thread2.m_wdogTimeoutMs );
        REQUIRE( thread1.m_inListPtr_ != nullptr );
        REQUIRE( thread2.m_inListPtr_ != nullptr );

        thread1.m_currentCountMs = TEST_TIMEOUT_SHORT_MS;
        Supervisor::reloadThread( thread1 );
        REQUIRE( thread1.m_currentCountMs == thread1.m_wdogTimeoutMs );

        runTimedMonitorPasses( 1 );
        REQUIRE( kickCount_ == 1 );
        REQUIRE( thread1.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS - PASS_MS );
        REQUIRE( thread2.m_currentCountMs == TEST_TIMEOUT_LONG_MS - PASS_MS );

        // End watching and verify they are removed from supervisor's list
        Supervisor::endWatching( thread1 );
        Supervisor::endWatching( thread2 );
        REQUIRE( thread1.m_inListPtr_ == nullptr );
        REQUIRE( thread2.m_inListPtr_ == nullptr );

        runTimedMonitorPasses( 1 );
        REQUIRE( kickCount_ == 2 );
        REQUIRE( thread1.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS - PASS_MS );
        REQUIRE( thread2.m_currentCountMs == TEST_TIMEOUT_LONG_MS - PASS_MS );
    }

    SECTION( "monitor threads with timeout" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing thread timeout scenario" );

        Supervisor::enableWdog();

        WatchedThread thread( TEST_TIMEOUT_SHORT_MS );

        // Verify not in list initially
        REQUIRE( thread.m_inListPtr_ == nullptr );

        // Begin watching and verify it's added to supervisor's list
        thread.m_currentCountMs = thread.m_wdogTimeoutMs - 1;
        Supervisor::beginWatching( thread );
        REQUIRE( thread.m_inListPtr_ != nullptr );
        REQUIRE( thread.m_currentCountMs == thread.m_wdogTimeoutMs );

        runTimedMonitorPasses( 3 );
        REQUIRE( tripCount_ == 0 );
        REQUIRE( kickCount_ == 3 );
        REQUIRE( thread.m_currentCountMs == TICK_MS );

        runTimedMonitorPasses( 1 );
        REQUIRE( tripCount_ == 1 );
        REQUIRE( tripThreadName_ == Thread::myName() );
        REQUIRE( kickCount_ == 3 );

        // End watching and verify it's removed from supervisor's list
        Supervisor::endWatching( thread );
        REQUIRE( thread.m_inListPtr_ == nullptr );
    }

    SECTION( "watched event thread construction" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing WatchedEventThread construction" );

        WatchedEventThread supervisorThread( 1500, 750, true );
        REQUIRE( supervisorThread.m_wdogTimeoutMs == 1500 );
        REQUIRE( supervisorThread.m_currentCountMs == 1500 );
        REQUIRE( supervisorThread.isSupervisorThread() == true );

        WatchedEventThread regularThread( TEST_TIMEOUT_MEDIUM_MS, TEST_TIMEOUT_MEDIUM_MS / 2, false );
        REQUIRE( regularThread.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( regularThread.isSupervisorThread() == false );

        WatchedEventThread defaultThread( TEST_TIMEOUT_MEDIUM_MS, TEST_TIMEOUT_MEDIUM_MS / 2 );
        REQUIRE( defaultThread.isSupervisorThread() == false );
    }

    SECTION( "watched event thread operations" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing WatchedEventThread start/stop operations" );

        Supervisor::enableWdog();
        TimerManager timerManager;

        FailingHealthCheckThread eventThread( TEST_TIMEOUT_MEDIUM_MS, TEST_TIMEOUT_SHORT_MS, false );

        REQUIRE( eventThread.m_inListPtr_ == nullptr );
        eventThread.startWatcher( timerManager );
        REQUIRE( eventThread.m_currentCountMs == eventThread.m_wdogTimeoutMs );
        REQUIRE( eventThread.m_inListPtr_ != nullptr );

        eventThread.stopWatcher();
        REQUIRE( eventThread.m_inListPtr_ == nullptr );

        eventThread.startWatcher( timerManager );
        REQUIRE( eventThread.m_currentCountMs == eventThread.m_wdogTimeoutMs );
        REQUIRE( eventThread.m_inListPtr_ != nullptr );

        eventThread.stopWatcher();
        REQUIRE( eventThread.m_inListPtr_ == nullptr );
        eventThread.stopWatcher();
        REQUIRE( eventThread.m_inListPtr_ == nullptr );

        eventThread.startWatcher( timerManager );
        REQUIRE( eventThread.m_currentCountMs == eventThread.m_wdogTimeoutMs );
        REQUIRE( eventThread.m_inListPtr_ != nullptr );
        eventThread.stopWatcher();
        REQUIRE( eventThread.m_inListPtr_ == nullptr );
    }

    SECTION( "health check success" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing successful health checks" );

        static constexpr int numPasses = 20;

        FailingHealthCheckThread uut( TEST_TIMEOUT_MEDIUM_MS, TEST_HEALTH_CHECK_MS, true );
        SteppedEventLoop         testEventLoop( numPasses * OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER, uut );
        Supervisor::enableWdog();

        auto* t1 = Kit::System::Thread::create( testEventLoop, "TEST" );
        REQUIRE( t1 );
        REQUIRE( testEventLoop.m_done.timedWait( TEST_MAX_WAIT_MS ) );
        Kit::System::Thread::destroy( *t1, 100 );

        REQUIRE( uut.m_healthCheckCallCount == numPasses * PASS_MS / TEST_HEALTH_CHECK_MS );
        REQUIRE( kickCount_ == numPasses );
        REQUIRE( tripCount_ == 0 );
    }

    SECTION( "health check failure" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing health check failure triggers watchdog trip" );

        FailingHealthCheckThread uut( TEST_TIMEOUT_MEDIUM_MS, TEST_HEALTH_CHECK_MS, true );
        SteppedEventLoop         testEventLoop( 4 * OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER, uut );
        uut.m_shouldFailHealthCheck = true;
        Supervisor::enableWdog();

        auto* t1 = Kit::System::Thread::create( testEventLoop, "TEST" );
        REQUIRE( t1 );
        REQUIRE( testEventLoop.m_done.timedWait( TEST_MAX_WAIT_MS ) );
        Kit::System::Thread::destroy( *t1, 100 );

        // The health check timer is not restarted after a failure
        REQUIRE( uut.m_healthCheckCallCount == 1 );
        REQUIRE( tripCount_ == 1 );
        REQUIRE( tripThreadName_ == "TEST" );
    }

    SECTION( "supervisor timing and tick divider" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing supervisor timing and tick divider behavior" );

        Supervisor::enableWdog();

        WatchedThread thread( TEST_TIMEOUT_MEDIUM_MS );

        // Verify not in list initially
        REQUIRE( thread.m_inListPtr_ == nullptr );

        // Begin watching and verify it's added to supervisor's list
        thread.m_currentCountMs = thread.m_wdogTimeoutMs - 1;
        Supervisor::beginWatching( thread );
        REQUIRE( thread.m_inListPtr_ != nullptr );
        REQUIRE( thread.m_currentCountMs == thread.m_wdogTimeoutMs );

        // Align to the start of a pass
        for ( int i = 0; i < OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER && kickCount_ == 0; i++ )
        {
            Supervisor::monitorThreads();
        }
        REQUIRE( kickCount_ == 1 );

        // The threads are only checked on the last tick of a pass
        for ( int i = 1; i < OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER; i++ )
        {
            nowMs_ += TICK_MS;
            Supervisor::monitorThreads();
        }
        REQUIRE( kickCount_ == 1 );
        REQUIRE( thread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS );

        nowMs_ += TICK_MS;
        Supervisor::monitorThreads();
        REQUIRE( kickCount_ == 2 );
        REQUIRE( thread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS - PASS_MS );

        // End watching and verify it's removed from supervisor's list
        Supervisor::endWatching( thread );
        REQUIRE( thread.m_inListPtr_ == nullptr );
    }

    SECTION( "multiple threads with different timeouts" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing multiple threads with varying timeout values" );

        Supervisor::enableWdog();

        WatchedThread shortThread( TEST_TIMEOUT_SHORT_MS );
        WatchedThread mediumThread( TEST_TIMEOUT_MEDIUM_MS );
        WatchedThread longThread( TEST_TIMEOUT_LONG_MS );

        REQUIRE( shortThread.m_wdogTimeoutMs == TEST_TIMEOUT_SHORT_MS );
        REQUIRE( mediumThread.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( longThread.m_wdogTimeoutMs == TEST_TIMEOUT_LONG_MS );

        // Verify not in list initially
        REQUIRE( shortThread.m_inListPtr_ == nullptr );
        REQUIRE( mediumThread.m_inListPtr_ == nullptr );
        REQUIRE( longThread.m_inListPtr_ == nullptr );

        // Begin watching and verify they are added to supervisor's list
        shortThread.m_currentCountMs  = shortThread.m_wdogTimeoutMs - 1;
        mediumThread.m_currentCountMs = mediumThread.m_wdogTimeoutMs - 1;
        longThread.m_currentCountMs   = longThread.m_wdogTimeoutMs - 1;
        Supervisor::beginWatching( shortThread );
        Supervisor::beginWatching( mediumThread );
        Supervisor::beginWatching( longThread );

        REQUIRE( shortThread.m_currentCountMs == shortThread.m_wdogTimeoutMs );
        REQUIRE( mediumThread.m_currentCountMs == mediumThread.m_wdogTimeoutMs );
        REQUIRE( longThread.m_currentCountMs == longThread.m_wdogTimeoutMs );
        REQUIRE( shortThread.m_inListPtr_ != nullptr );
        REQUIRE( mediumThread.m_inListPtr_ != nullptr );
        REQUIRE( longThread.m_inListPtr_ != nullptr );

        mediumThread.m_currentCountMs = TEST_TIMEOUT_SHORT_MS;
        REQUIRE( mediumThread.m_currentCountMs != mediumThread.m_wdogTimeoutMs );

        Supervisor::reloadThread( mediumThread );
        REQUIRE( mediumThread.m_currentCountMs == mediumThread.m_wdogTimeoutMs );

        REQUIRE( shortThread.m_currentCountMs == shortThread.m_wdogTimeoutMs );
        REQUIRE( longThread.m_currentCountMs == longThread.m_wdogTimeoutMs );

        runTimedMonitorPasses( 2 );
        REQUIRE( shortThread.m_currentCountMs == TEST_TIMEOUT_SHORT_MS - 2 * PASS_MS );
        REQUIRE( mediumThread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS - 2 * PASS_MS );
        REQUIRE( longThread.m_currentCountMs == TEST_TIMEOUT_LONG_MS - 2 * PASS_MS );
        REQUIRE( kickCount_ == 2 );
        REQUIRE( tripCount_ == 0 );

        // End watching and verify they are removed from supervisor's list
        Supervisor::endWatching( shortThread );
        Supervisor::endWatching( mediumThread );
        Supervisor::endWatching( longThread );
        REQUIRE( shortThread.m_inListPtr_ == nullptr );
        REQUIRE( mediumThread.m_inListPtr_ == nullptr );
        REQUIRE( longThread.m_inListPtr_ == nullptr );
    }

    SECTION( "watchedeventthread supervisor mode" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing WatchedEventThread in supervisor mode" );

        Supervisor::enableWdog();
        TimerManager timerManager;

        FailingHealthCheckThread supervisorThread( TEST_TIMEOUT_MEDIUM_MS, TEST_HEALTH_CHECK_MS, true );

        REQUIRE( supervisorThread.isSupervisorThread() == true );
        REQUIRE( supervisorThread.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( supervisorThread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS );

        KIT_SYSTEM_WATCHDOG_START_EVENTLOOP( &supervisorThread, timerManager );
        REQUIRE( supervisorThread.m_currentCountMs == supervisorThread.m_wdogTimeoutMs );

        for ( int i = 0; i < 2 * OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER; i++ )
        {
            nowMs_ += TICK_MS;
            KIT_SYSTEM_WATCHDOG_EVENTLOOP_MONITOR( &supervisorThread );
        }

        REQUIRE( kickCount_ == 2 );
        REQUIRE( supervisorThread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS - 2 * PASS_MS );
        KIT_SYSTEM_WATCHDOG_STOP_EVENTLOOP( &supervisorThread );
    }

    SECTION( "watchedeventthread NON supervisor mode" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing WatchedEventThread in non-supervisor mode" );

        Supervisor::enableWdog();
        TimerManager timerManager;

        FailingHealthCheckThread nonSupervisorThread( TEST_TIMEOUT_MEDIUM_MS, TEST_HEALTH_CHECK_MS, false );

        REQUIRE( nonSupervisorThread.isSupervisorThread() == false );
        REQUIRE( nonSupervisorThread.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( nonSupervisorThread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS );

        KIT_SYSTEM_WATCHDOG_START_EVENTLOOP( &nonSupervisorThread, timerManager );
        REQUIRE( nonSupervisorThread.m_currentCountMs == nonSupervisorThread.m_wdogTimeoutMs );

        for ( int i = 0; i < 2 * OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER; i++ )
        {
            nowMs_ += TICK_MS;
            KIT_SYSTEM_WATCHDOG_EVENTLOOP_MONITOR( &nonSupervisorThread );
        }

        REQUIRE( kickCount_ == 0 );
        REQUIRE( nonSupervisorThread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS );

        KIT_SYSTEM_WATCHDOG_STOP_EVENTLOOP( &nonSupervisorThread );
    }

    SECTION( "edge cases" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing edge cases and error conditions" );

        Supervisor::enableWdog();

        WatchedThread zeroThread( 0 );
        REQUIRE( zeroThread.m_wdogTimeoutMs == 0 );
        REQUIRE( zeroThread.m_currentCountMs == 0 );

        WatchedThread orphanThread( TEST_TIMEOUT_MEDIUM_MS );
        uint32_t      originalCount = orphanThread.m_currentCountMs;
        REQUIRE( orphanThread.m_inListPtr_ == nullptr );  // Not in supervisor's list
        Supervisor::reloadThread( orphanThread );
        REQUIRE( orphanThread.m_currentCountMs == originalCount );
        REQUIRE( orphanThread.m_inListPtr_ == nullptr );  // Still not in supervisor's list

        // No watched threads
        runTimedMonitorPasses( 1 );
        REQUIRE( kickCount_ == 1 );

        WatchedThread thread( TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( thread.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( thread.m_inListPtr_ == nullptr );

        // Begin watching and verify it's added to supervisor's list
        thread.m_currentCountMs = thread.m_wdogTimeoutMs - 1;
        Supervisor::beginWatching( thread );
        REQUIRE( thread.m_currentCountMs == thread.m_wdogTimeoutMs );
        REQUIRE( thread.m_inListPtr_ != nullptr );

        // End watching and verify it's removed from supervisor's list
        Supervisor::endWatching( thread );
        REQUIRE( thread.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( thread.m_inListPtr_ == nullptr );

        // Begin watching again and verify it's added back to supervisor's list
        thread.m_currentCountMs = thread.m_wdogTimeoutMs - 1;
        Supervisor::beginWatching( thread );
        REQUIRE( thread.m_currentCountMs == thread.m_wdogTimeoutMs );
        REQUIRE( thread.m_inListPtr_ != nullptr );

        // End watching and verify it's removed from supervisor's list
        Supervisor::endWatching( thread );
        REQUIRE( thread.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( thread.m_inListPtr_ == nullptr );

        unsigned long tripCountBefore = tripCount_;

        Supervisor::tripWdog();
        REQUIRE( tripCount_ == tripCountBefore + 1 );

        tripCountBefore = tripCount_;
        Supervisor::tripWdog();
        REQUIRE( tripCount_ == tripCountBefore + 1 );

        Supervisor::tripWdog();
        REQUIRE( tripCount_ == tripCountBefore + 2 );
    }

    SECTION( "rawthread inline implementation" )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Testing RawThread inlined wrapper methods" );

        Supervisor::enableWdog();

        RawThread rawThread1( TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( rawThread1.m_wdogTimeoutMs == TEST_TIMEOUT_MEDIUM_MS );
        REQUIRE( rawThread1.m_currentCountMs == TEST_TIMEOUT_MEDIUM_MS );

        RawThread rawThread2( TEST_TIMEOUT_SHORT_MS );
        REQUIRE( rawThread2.m_wdogTimeoutMs == TEST_TIMEOUT_SHORT_MS );
        REQUIRE( rawThread2.m_currentCountMs == TEST_TIMEOUT_SHORT_MS );

        // Test macro usage scenario with proper verification
        REQUIRE( rawThread1.m_inListPtr_ == nullptr );                 // Not in a list
        rawThread1.m_currentCountMs = rawThread1.m_wdogTimeoutMs - 1;  // Some other value than the reload timeout
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( rawThread1 );
        REQUIRE( rawThread1.m_currentCountMs == rawThread1.m_wdogTimeoutMs );  // Now is the Reload timeout
        REQUIRE( rawThread1.m_inListPtr_ != nullptr );                         // In a list

        REQUIRE( rawThread2.m_inListPtr_ == nullptr );
        rawThread2.m_currentCountMs = rawThread2.m_wdogTimeoutMs - 1;
        KIT_SYSTEM_WATCHDOG_START_RAWTHREAD( rawThread2 );
        REQUIRE( rawThread2.m_currentCountMs == rawThread2.m_wdogTimeoutMs );
        REQUIRE( rawThread2.m_inListPtr_ != nullptr );

        rawThread1.m_currentCountMs = rawThread1.m_wdogTimeoutMs - 1;
        KIT_SYSTEM_WATCHDOG_KICK_RAWTHREAD( rawThread1 );
        REQUIRE( rawThread1.m_currentCountMs == rawThread1.m_wdogTimeoutMs );

        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( rawThread1 );
        REQUIRE( rawThread1.m_inListPtr_ == nullptr );
        KIT_SYSTEM_WATCHDOG_STOP_RAWTHREAD( rawThread2 );
        REQUIRE( rawThread2.m_inListPtr_ == nullptr );

        runTimedMonitorPasses( 1 );
        REQUIRE( kickCount_ == 1 );
    }

    REQUIRE( ShutdownUnitTesting::getAndClearCounter() == 0u );
}