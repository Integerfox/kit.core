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
#include "Kit/System/FatalError.h"
#include "Kit/Driver/SPI/ST/M32F4/SyncDma.h"
#include "Kit/Driver/Dio/ST/M32F4/Output.h"
#include "Kit/Driver/SPI/_0test/_hw_flash/test.h"
#include <new>

#define SECT_ "_0test"

///
using namespace Kit::System;

////////////////////////////////////////////////////////////////////////////////
namespace {

/// Runnable that executes the platform-independent SPI test in its own thread
class TestRunnable : public IRunnable
{
public:
    Kit::Driver::SPI::IHalfDuplex& m_spi;
    Kit::Driver::Dio::IOutput&     m_cs;

public:
    TestRunnable( Kit::Driver::SPI::IHalfDuplex& spi,
                  Kit::Driver::Dio::IOutput&     cs )
        : m_spi( spi )
        , m_cs( cs )
    {
    }

public:
    void entry() noexcept override { runtests( m_spi, m_cs ); }
};

};  // end namespace


////////////////////////////////////////////////////////////////////////////////
int main( void )
{
    // Initialize the board
    Bsp_initialize();
    printf( "\n**** KIT-DRIVER-SPI TEST APPLICATION STARTED ****\n\n" );  // May not print on all targets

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
    // Uses the SPI3 peripheral and the CS_SPI_Flash pin (GPIOD, GPIO_PIN_14 on
    // NUCLEO-F413ZH) as the chip-select
    auto spiDriver = new ( std::nothrow ) Kit::Driver::SPI::ST::M32F4::SyncDma<SPI3_BASE>( &hspi3 );

    // SPI flash chip-select is active-low
    auto* csPin = new ( std::nothrow ) Kit::Driver::Dio::ST::M32F4::Output( CS_SPI_Flash_GPIO_Port, CS_SPI_Flash_Pin, false );

    // Start the drivers (caller responsibility).  The chip-select idles
    // de-asserted (logical false).
    if ( !spiDriver || !csPin )
    {
        FatalError::logRaw( Shutdown::eFAILURE, "SPI test driver allocation failed" );
        return 1;
    }
    if ( !spiDriver->start() )
    {
        FatalError::logRaw( Shutdown::eFAILURE, "SPI driver start failed" );
        return 1;
    }
    static Kit::Driver::Dio::ST::M32F4::Output::StartArgs_T csStartArgs( false );
    if ( !csPin->start( &csStartArgs ) )
    {
        FatalError::logRaw( Shutdown::eFAILURE, "SPI chip-select start failed" );
        return 1;
    }

    // Create the test thread (caller responsibility)
    TestRunnable* testRunnable = new ( std::nothrow ) TestRunnable( *spiDriver, *csPin );
    if ( !testRunnable )
    {
        FatalError::logRaw( Shutdown::eFAILURE, "SPI test runnable allocation failed" );
        return 1;
    }
    Thread::create( *testRunnable, "SpiTest" );

    // Start the scheduler (caller responsibility)
    KIT_SYSTEM_TRACE_MSG( SECT_, "Starting scheduler..." );
    enableScheduling();

    // I should never get here!
    for ( ;; )
        ;
    return 0;
}
