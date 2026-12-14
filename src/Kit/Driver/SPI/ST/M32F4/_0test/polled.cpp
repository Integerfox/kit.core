/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/

#include "catch2/catch_test_macros.hpp"
#include "Kit/Driver/SPI/ST/M32F4/Polled.h"
#include "MockHal.h"

using Kit::Driver::SPI::ST::M32F4::Polled;
using namespace MockHal;

TEST_CASE( "STM32F4 SPI Polled" )
{
    reset();
    SPI_HandleTypeDef handle;
    Polled            driver( &handle, 37 );
    uint8_t           data[3] = { 1, 2, 3 };

    SECTION( "lifecycle prevents transfers before start and after stop" )
    {
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( callCount == 0 );
        REQUIRE( driver.start() );
        REQUIRE( driver.start() );
        REQUIRE( driver.write( data, sizeof( data ) ) );
        driver.stop();
        driver.stop();
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( callCount == 1 );
        REQUIRE( driver.start() );
        REQUIRE( driver.read( data, sizeof( data ) ) );
        REQUIRE( callCount == 2 );
    }
    SECTION( "write forwards the handle buffer length and timeout" )
    {
        REQUIRE( driver.start() );
        REQUIRE( driver.write( data, sizeof( data ) ) );
        REQUIRE( transferHandle == &handle );
        REQUIRE( txBuffer == data );
        REQUIRE( rxBuffer == nullptr );
        REQUIRE( transferSize == sizeof( data ) );
        REQUIRE( transferTimeout == 37 );
        REQUIRE( data[0] == 1 );
        REQUIRE( data[2] == 3 );
        REQUIRE( callCount == 1 );
    }
    SECTION( "read forwards arguments and delivers received bytes" )
    {
        REQUIRE( driver.start() );
        REQUIRE( driver.read( data, sizeof( data ) ) );
        REQUIRE( transferHandle == &handle );
        REQUIRE( rxBuffer == data );
        REQUIRE( txBuffer == nullptr );
        REQUIRE( transferSize == sizeof( data ) );
        REQUIRE( transferTimeout == 37 );
        REQUIRE( data[0] == 0xA5 );
        REQUIRE( data[1] == 0xA5 );
        REQUIRE( data[2] == 0xA5 );
        REQUIRE( callCount == 1 );
    }
    SECTION( "invalid buffers and zero lengths do not call HAL" )
    {
        REQUIRE( driver.start() );
        REQUIRE_FALSE( driver.write( nullptr, 1 ) );
        REQUIRE_FALSE( driver.read( nullptr, 1 ) );
        REQUIRE_FALSE( driver.write( data, 0 ) );
        REQUIRE_FALSE( driver.read( data, 0 ) );
        REQUIRE( callCount == 0 );
    }
    SECTION( "HAL failures are propagated without retries and permit the next transfer" )
    {
        REQUIRE( driver.start() );
        for ( auto failure : { HAL_ERROR, HAL_BUSY, HAL_TIMEOUT } )
        {
            pollingStatus        = failure;
            unsigned callsBefore = callCount;
            REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
            REQUIRE( callCount == callsBefore + 1 );
            REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
            REQUIRE( callCount == callsBefore + 2 );
            pollingStatus = HAL_OK;
            REQUIRE( driver.write( data, sizeof( data ) ) );
            REQUIRE( driver.read( data, sizeof( data ) ) );
        }
    }
    SECTION( "minimum and maximum HAL transfer lengths" )
    {
        REQUIRE( driver.start() );
        REQUIRE( driver.write( data, 1 ) );
        REQUIRE( transferSize == 1 );
        REQUIRE( driver.read( data, 1 ) );
        REQUIRE( transferSize == 1 );
        static uint8_t maximum[UINT16_MAX];
        REQUIRE( driver.write( maximum, sizeof( maximum ) ) );
        REQUIRE( transferSize == UINT16_MAX );
        REQUIRE( driver.read( maximum, sizeof( maximum ) ) );
        REQUIRE( transferSize == UINT16_MAX );
        REQUIRE( maximum[0] == 0xA5 );
        REQUIRE( maximum[UINT16_MAX - 1] == 0xA5 );
    }
    SECTION( "default timeout is passed to HAL" )
    {
        Polled defaultDriver( &handle );
        REQUIRE( defaultDriver.start() );
        REQUIRE( defaultDriver.write( data, 1 ) );
        REQUIRE( transferTimeout == 1000 );
        REQUIRE( defaultDriver.read( data, 1 ) );
        REQUIRE( transferTimeout == 1000 );
    }
    SECTION( "infinite HAL timeout is passed through unchanged" )
    {
        Polled infiniteDriver( &handle, UINT32_MAX );
        REQUIRE( infiniteDriver.start() );
        REQUIRE( infiniteDriver.write( data, 1 ) );
        REQUIRE( transferTimeout == UINT32_MAX );
        REQUIRE( infiniteDriver.read( data, 1 ) );
        REQUIRE( transferTimeout == UINT32_MAX );
    }
}
