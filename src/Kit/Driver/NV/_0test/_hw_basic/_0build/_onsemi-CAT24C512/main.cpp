/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "kit_config.h"
#include "Kit/Bsp/Api.h"
#include "Kit/Driver/NV/Onsemi/CAT24C512/Api.h"
#include "Kit/System/Api.h"
#include "Kit/System/Thread.h"
#include "Kit/System/Trace.h"
#include "Kit/Driver/I2C/ST/M32F4/MasterIsr.h"
#include "Kit/Driver/NV/_0test/_hw_basic/test.h"
#include "Kit/System/FatalError.h"
#include "Kit/System/Shutdown.h"
#include <new>
#include <stdio.h>

#define SECT_ "_0test"

#ifndef OPTION_I2C_DEV_ADDRESS
#define OPTION_I2C_DEV_ADDRESS ( 0x50 )
#endif

///
using namespace Kit::System;


////////////////////////////////////////////////////////////////////////////////
namespace {

/// Runnable that executes the platform-independent NV test in its own thread
class TestRunnable : public IRunnable
{
public:
    Kit::Driver::NV::IApi& m_nvDriver;

public:
    TestRunnable( Kit::Driver::NV::IApi& nvDriver )
        : m_nvDriver( nvDriver )
    {
    }

public:
    void entry() noexcept override
    {
        unsigned count   = 3;
        bool     success = true;
        while ( success && count-- )
        {
            success = runtests( m_nvDriver,
                                OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_NUM_PAGES,
                                OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE,
                                Kit::Driver::NV::Onsemi::CAT24C512::Api::TOTAL_SIZE );
            m_nvDriver.stop();
        }

        // Indicate success by turning on the debug LED if the tests succeeded
        if ( success )
        {
            Bsp_turn_on_debug1();
        }
    }
};

}  // end namespace


////////////////////////////////////////////////////////////////////////////////
int main( void )
{
    // Initialize the board
    Bsp_initialize();
    printf( "\n**** KIT-DRIVER-NV TEST APPLICATION STARTED ****\n\n" );  // May not print on all targets

    // Initialize KIT
    Kit::System::initialize();

    KIT_SYSTEM_TRACE_ENABLE();
    KIT_SYSTEM_TRACE_ENABLE_SECTION( "_0test" );
    KIT_SYSTEM_TRACE_SET_INFO_LEVEL( Kit::System::TraceLevel::eVERBOSE );
    KIT_SYSTEM_TRACE_MSG( SECT_, "KIT System initialized" );

    // NOTE: The Runnable objects are created on the Heap - because depending on
    //       the platform - FreeRTOS will corrupt the raw 'main stack' when it
    //       starts the first thread.

    // Create the concrete drivers (caller responsibility).
    // Uses the I2C2 peripheral for communication with the CAT24C512 NV device.
    auto* i2cDriver = new ( std::nothrow ) Kit::Driver::I2C::ST::M32F4::MasterIsr<I2C2_BASE>( &hi2c2 );
    if ( !i2cDriver )
    {
        FatalError::logf( Shutdown::eFAILURE, "I2C driver allocation failed" );
        return 1;
    }
    auto* nvDriver = new ( std::nothrow ) Kit::Driver::NV::Onsemi::CAT24C512::Api( *i2cDriver, OPTION_I2C_DEV_ADDRESS );
    if ( !nvDriver )
    {
        FatalError::logf( Shutdown::eFAILURE, "NV driver allocation failed" );
        return 1;
    }

    // Start the I2C driver (caller responsibility).
    if ( !i2cDriver->start() )
    {
        FatalError::logf( Shutdown::eFAILURE, "I2C driver start failed" );
        return 1;
    }

    // Create the test thread (caller responsibility)
    TestRunnable* testRunnable = new ( std::nothrow ) TestRunnable( *nvDriver );
    if ( !testRunnable )
    {
        FatalError::logf( Shutdown::eFAILURE, "NV test allocation failed" );
        return 1;
    }
    Thread::create( *testRunnable, "NvTest" );

    // Start the scheduler (caller responsibility)
    KIT_SYSTEM_TRACE_MSG( SECT_, "Starting scheduler..." );
    enableScheduling();

    // I should never get here!
    for ( ;; )
        ;
    return 0;
}
