/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/Bsp/Api.h"
#include "Kit/System/Api.h"
#include "Kit/System/Thread.h"
#include "Kit/System/Trace.h"
#include "Kit/Driver/I2C/ST/M32F4/MasterIsr.h"
#include "Kit/Driver/I2C/_0test/_hw_eeprom/test.h"
#include "Kit/System/FatalError.h"
#include "Kit/System/Shutdown.h"
#include <new>
#include <stdio.h>

#define SECT_ "_0test"

///
using namespace Kit::System;


////////////////////////////////////////////////////////////////////////////////
namespace {

/// Runnable that executes the platform-independent EEPROM test in its own thread
class TestRunnable : public IRunnable
{
public:
    Kit::Driver::I2C::IMaster& m_i2c;
    EepromTestConfig           m_config;

public:
    TestRunnable( Kit::Driver::I2C::IMaster& i2c, const EepromTestConfig& config )
        : m_i2c( i2c )
        , m_config( config )
    {
    }

public:
    void entry() noexcept override
    {
        // Run the EEPROM test once so the hardware does not incur continuous writes.
        if ( !runEepromTests( m_i2c, m_config ) )
        {
            FatalError::logf( Shutdown::eFAILURE, "I2C EEPROM test or restoration failed" );
            return;
        }

        // Keep a visible heartbeat after success; the error path invokes FatalError.
        KIT_SYSTEM_TRACE_MSG( SECT_, "I2C EEPROM test passed; scratch bytes restored" );
        for ( ;; )
        {
            Bsp_toggle_debug1();
            sleep( 500 );
        }
    }
};

}  // end namespace


////////////////////////////////////////////////////////////////////////////////
int main( void )
{
    // Initialize the board
    Bsp_initialize();
    printf( "\n**** KIT-DRIVER-I2C TEST APPLICATION STARTED ****\n\n" );

    // Initialize KIT
    Kit::System::initialize();

    KIT_SYSTEM_TRACE_ENABLE();
    KIT_SYSTEM_TRACE_ENABLE_SECTION( SECT_ );
    KIT_SYSTEM_TRACE_SET_INFO_LEVEL( Kit::System::TraceLevel::eVERBOSE );
    KIT_SYSTEM_TRACE_MSG( SECT_, "KIT System initialized" );

    // NOTE: The Runnable objects are created on the Heap - because depending on
    //       the platform - FreeRTOS will corrupt the raw 'main stack' when it
    //       starts the first thread.

    // Verify the 7-bit device address, four-byte scratch region and maximum
    // write-cycle delay against the fitted EEPROM before running this test.
    const EepromTestConfig                             config    = { 0x50, 0xfffc, 20 };
    Kit::Driver::I2C::ST::M32F4::MasterIsr<I2C2_BASE>* i2cDriver = new ( std::nothrow ) Kit::Driver::I2C::ST::M32F4::MasterIsr<I2C2_BASE>( &hi2c2 );
    if ( !i2cDriver || !i2cDriver->start() )
    {
        FatalError::logf( Shutdown::eFAILURE, "I2C driver initialization failed" );
        return 1;
    }

    // Create the test thread (caller responsibility)
    TestRunnable* testRunnable = new ( std::nothrow ) TestRunnable( *i2cDriver, config );
    if ( !testRunnable )
    {
        FatalError::logf( Shutdown::eFAILURE, "I2C test allocation failed" );
        return 1;
    }
    Thread::create( *testRunnable, "I2cTest" );

    // Start the scheduler (caller responsibility)
    KIT_SYSTEM_TRACE_MSG( SECT_, "Starting scheduler..." );
    enableScheduling();

    // I should never get here!
    for ( ;; )
        ;
    return 0;
}
