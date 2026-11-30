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
#include "Kit/Driver/I2C/_0test/_hw_basic/test.h"

// Exercise the target-independent hardware test without an EEPROM or MCU BSP.
using Kit::Driver::I2C::IMaster;

namespace {
// Model only the four reserved bytes and operations used by runEepromTests().
class EepromFake : public IMaster
{
public:
    uint8_t  bytes[4]           = { 0x13, 0x24, 0x35, 0x46 };
    unsigned reads              = 0;
    unsigned writes             = 0;
    unsigned separateReads      = 0;
    unsigned failWrite          = 0;  // One-based write to report as failed; zero disables injection.
    bool     failInitialRead    = false;
    bool     corruptPatternRead = false;
    bool     addressSelected    = false;

    bool     start( void* = nullptr ) noexcept override { return true; }
    void     stop() noexcept override {}
    size_t   setBaudRate( size_t ) noexcept override { return 100000; }
    uint32_t setTransactionTimeout( uint32_t ) noexcept override { return 10; }
    Result_T readFromDevice( uint8_t device, uint16_t size, void* dst, bool noStop, uint8_t ) noexcept override
    {
        // A separate read is valid only after the no-stop address write.
        if ( device != 0x50 || size != 4 || !dst || noStop || !addressSelected )
        {
            return eERROR;
        }
        addressSelected = false;
        ++separateReads;
        uint8_t* output = static_cast<uint8_t*>( dst );
        for ( unsigned index = 0; index < 4; ++index )
        {
            output[index] = bytes[index];
        }
        return eSUCCESS;
    }

    Result_T writeToDevice( uint8_t device, uint16_t length, const void* src, bool noStop, uint8_t ) noexcept override
    {
        if ( device != 0x50 || !src )
        {
            return eERROR;
        }
        const uint8_t* data = static_cast<const uint8_t*>( src );
        // The two-byte no-stop write selects the EEPROM's sequential-read address.
        if ( length == 2 && noStop && data[0] == 0xff && data[1] == 0xfc )
        {
            addressSelected = true;
            return eSUCCESS;
        }
        if ( length != 3 || noStop )
        {
            return eERROR;
        }
        uint16_t address = static_cast<uint16_t>( ( data[0] << 8 ) | data[1] );
        if ( address < 0xfffc )
        {
            return eERROR;
        }
        ++writes;
        // Simulate an ambiguous I2C failure: the device may still accept the byte.
        bytes[address - 0xfffc] = data[2];
        return writes == failWrite ? eERROR : eSUCCESS;
    }

    Result_T writeToReadFromDevice( uint8_t device, uint16_t txSize, const void* tx, uint16_t rxSize, void* rx, uint8_t ) noexcept override
    {
        // Accept only the expected address phase and four-byte sequential read.
        ++reads;
        if ( failInitialRead && reads == 1 )
        {
            return eNO_ACK;
        }
        if ( device != 0x50 || txSize != 2 || rxSize != 4 || !tx || !rx )
        {
            return eERROR;
        }
        const uint8_t* address = static_cast<const uint8_t*>( tx );
        if ( address[0] != 0xff || address[1] != 0xfc )
        {
            return eERROR;
        }
        uint8_t* output = static_cast<uint8_t*>( rx );
        for ( unsigned index = 0; index < 4; ++index )
        {
            output[index] = bytes[index];
        }
        // Corrupt the verification response without changing the saved EEPROM bytes.
        if ( corruptPatternRead && reads == 2 )
        {
            output[0] ^= 1;
        }
        return eSUCCESS;
    }
};
}

TEST_CASE( "I2C EEPROM hardware test logic" )
{
    // Each Catch2 section receives a fresh EEPROM image and scratch configuration.
    EepromFake       driver;
    EepromTestConfig config = { 0x50, 0xfffc, 1 };

    SECTION( "writes verifies and restores scratch bytes" )
    {
        // Both repeated-start forms are exercised before all four bytes are restored.
        REQUIRE( runEepromTests( driver, config ) );
        REQUIRE( driver.writes == 8 );
        REQUIRE( driver.reads == 3 );
        REQUIRE( driver.separateReads == 1 );
    }
    SECTION( "initial read failure does not write" )
    {
        // Never modify an EEPROM when the original data could not be saved.
        driver.failInitialRead = true;
        REQUIRE_FALSE( runEepromTests( driver, config ) );
        REQUIRE( driver.writes == 0 );
    }
    SECTION( "write failure restores every attempted byte" )
    {
        // The second write reports an error after its data has reached the fake device.
        driver.failWrite = 2;
        REQUIRE_FALSE( runEepromTests( driver, config ) );
        REQUIRE( driver.writes == 4 );
    }
    SECTION( "mismatched pattern is restored" )
    {
        // A readback mismatch still triggers restoration of the entire scratch region.
        driver.corruptPatternRead = true;
        REQUIRE_FALSE( runEepromTests( driver, config ) );
        REQUIRE( driver.writes == 8 );
    }
    SECTION( "restoration failure is reported" )
    {
        // Even when the byte is restored, a reported write failure fails the test.
        driver.failWrite = 5;
        REQUIRE_FALSE( runEepromTests( driver, config ) );
        REQUIRE( driver.writes == 8 );
    }
    SECTION( "invalid scratch region performs no I2C operations" )
    {
        // The four-byte scratch region cannot wrap past the end of the EEPROM.
        config.scratchAddress = 0xffff;
        REQUIRE_FALSE( runEepromTests( driver, config ) );
        REQUIRE( driver.reads == 0 );
        REQUIRE( driver.writes == 0 );
    }
    // Every scenario must leave the fake's initial contents intact.
    REQUIRE( driver.bytes[0] == 0x13 );
    REQUIRE( driver.bytes[1] == 0x24 );
    REQUIRE( driver.bytes[2] == 0x35 );
    REQUIRE( driver.bytes[3] == 0x46 );
}