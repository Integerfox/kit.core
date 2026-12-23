/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/System/Watchdog/Hal.h"
#include "Kit/System/_testsupport/ShutdownUnitTesting.h"
#include "catch2/catch_test_macros.hpp"
#include "Kit/System/Trace.h"
#include "Kit/System/Api.h"
#include "Kit/EventQueue/Server.h"
#include "Kit/System/Watchdog/WatchedEventThread.h"
#include "Kit/System/Watchdog/Supervisor.h"
#include "wdoghal.h"

#define SECT_ "_0test"


//------------------------------------------------------------------------------
// Test Constants
//------------------------------------------------------------------------------

// Long enough that a stalled host can not cause a trip
#define WDOG_TIMEOUT_MS             60000
#define WDOG_THREAD_HEALTH_CHECK_MS 30000

#define NUM_KICKS                   10
#define NUM_PASSES                  ( NUM_KICKS * OPTION_KIT_SYSTEM_WATCHDOG_SUPERVISOR_TICK_DIVIDER )

using namespace Kit::System;
using namespace Kit::System::Watchdog;
using namespace Kit::EventQueue;

////////////////////////////////////////////////////////////////////////////////
namespace {

/// Runs the server's event loop in the calling thread, for a fixed number of passes
class PassLimitedServer : public Server
{
public:
    ///
    PassLimitedServer( unsigned numPasses, IWatchedEventLoop* watchdog = nullptr )
        : Server( 1, nullptr, watchdog )
        , m_passesLeft( numPasses )
    {
    }

    ///
    void run() noexcept { entry(); }

protected:
    ///
    bool serverWaitAndProcessEvents() noexcept override
    {
        m_passesLeft--;
        return Server::serverWaitAndProcessEvents() && m_passesLeft > 0;
    }

protected:
    ///
    unsigned m_passesLeft;
};

}  // end anonymous namespace

////////////////////////////////////////////////////////////////////////////////
TEST_CASE( "watchdog" )
{
    KIT_SYSTEM_TRACE_FUNC( SECT_ );
    resetWatchdogHalMocks();

    SECTION( "server - with watchdog" )
    {
        // Server with with the thread's watchdog "enabled"
        WatchedEventThread wdogSetup( WDOG_TIMEOUT_MS, WDOG_THREAD_HEALTH_CHECK_MS, true );
        PassLimitedServer  uut( NUM_PASSES, &wdogSetup );

        Supervisor::enableWdog();
        uut.run();

        REQUIRE( g_watchdogEnabled == true );
        REQUIRE( g_kickCount == NUM_KICKS );
        REQUIRE( g_tripCount == 0 );
        REQUIRE( wdogSetup.m_inListPtr_ == nullptr );
    }

    SECTION( "server - no watchdog" )
    {
        // Server with no thread watchdog
        PassLimitedServer uut( NUM_PASSES );

        Supervisor::enableWdog();
        uut.run();

        REQUIRE( g_watchdogEnabled == true );
        REQUIRE( g_kickCount == 0 );
        REQUIRE( g_tripCount == 0 );
    }

    REQUIRE( ShutdownUnitTesting::getAndClearCounter() == 0u );
}