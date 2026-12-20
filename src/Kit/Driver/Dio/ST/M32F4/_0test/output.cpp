/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "catch2/catch_test_macros.hpp"
#include "Kit/Driver/Dio/ST/M32F4/Output.h"
#include "MockHal.h"

using Kit::Driver::Dio::ST::M32F4::Output;
using namespace MockHal;

TEST_CASE( "STM32F4 DIO Output" )
{
    reset();
    GPIO_TypeDef       port = {};
    constexpr uint16_t pin  = GPIO_PIN_5;

    SECTION( "start and stop control the configured logical state" )
    {
        Output output( &port, pin, true, false );
        REQUIRE_FALSE( output.start( nullptr ) );
        REQUIRE( writeCount == 0 );

        Output::StartArgs_T args( true );
        REQUIRE( output.start( &args ) );
        REQUIRE( output.start( &args ) );
        REQUIRE( output.isAsserted() );
        REQUIRE( writeCount == 1 );
        REQUIRE( lastPort == &port );
        REQUIRE( lastPin == pin );

        output.stop();
        REQUIRE_FALSE( output.isAsserted() );
        REQUIRE( writeCount == 2 );
        output.stop();
        REQUIRE( writeCount == 2 );
    }
    SECTION( "active-high output maps logical states to pin states" )
    {
        Output output( &port, pin );
        output.assertPin();
        REQUIRE( ( port.ODR & pin ) != 0 );
        REQUIRE( output.isAsserted() );
        output.deassertPin();
        REQUIRE( ( port.ODR & pin ) == 0 );
        REQUIRE_FALSE( output.isAsserted() );

        output.set( true );
        REQUIRE( output.isAsserted() );
        output.set( false );
        REQUIRE_FALSE( output.isAsserted() );
    }
    SECTION( "active-low output inverts the physical pin state" )
    {
        Output output( &port, pin, false );
        output.assertPin();
        REQUIRE( ( port.ODR & pin ) == 0 );
        REQUIRE( output.isAsserted() );
        output.deassertPin();
        REQUIRE( ( port.ODR & pin ) != 0 );
        REQUIRE_FALSE( output.isAsserted() );
    }
    SECTION( "toggle delegates to HAL and updates the logical state" )
    {
        Output output( &port, pin );
        output.toggle();
        REQUIRE( toggleCount == 1 );
        REQUIRE( output.isAsserted() );
        output.toggle();
        REQUIRE( toggleCount == 2 );
        REQUIRE_FALSE( output.isAsserted() );
        REQUIRE( lastPort == &port );
        REQUIRE( lastPin == pin );
    }
    SECTION( "stop drives the configured active-low state" )
    {
        Output              output( &port, pin, false, true );
        Output::StartArgs_T args;
        REQUIRE( output.start( &args ) );
        REQUIRE_FALSE( output.isAsserted() );
        output.stop();
        REQUIRE( output.isAsserted() );
        REQUIRE( ( port.ODR & pin ) == 0 );
    }
}
