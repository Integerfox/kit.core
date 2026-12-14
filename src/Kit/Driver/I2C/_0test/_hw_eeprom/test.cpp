/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file Target-independent hardware test for 64 KiB I2C EEPROMs. */

#include "test.h"
#include "Kit/System/Api.h"
#include "Kit/System/Trace.h"

using Kit::Driver::I2C::IMaster;

namespace {
// Test a small scratch region once per boot to limit EEPROM wear.
constexpr uint16_t TEST_SIZE                      = 4;
constexpr uint8_t  EEPROM_TEST_PATTERN[TEST_SIZE] = { 0x00, 0x55, 0xaa, 0xff };

// Set the 16-bit EEPROM word address and read with a repeated start.
bool readBytes( IMaster& driver, const EepromTestConfig& config, uint8_t* data ) noexcept
{
    const uint8_t address[2] = { static_cast<uint8_t>( config.scratchAddress >> 8 ),
                                 static_cast<uint8_t>( config.scratchAddress ) };
    return driver.writeToReadFromDevice( config.deviceAddress, sizeof( address ), address, TEST_SIZE, data ) == IMaster::eSUCCESS;
}

// Exercise the separate no-stop write and read APIs for the same operation.
bool readBytesNoStop( IMaster& driver, const EepromTestConfig& config, uint8_t* data ) noexcept
{
    const uint8_t address[2] = { static_cast<uint8_t>( config.scratchAddress >> 8 ),
                                 static_cast<uint8_t>( config.scratchAddress ) };
    if ( driver.writeToDevice( config.deviceAddress, sizeof( address ), address, true ) != IMaster::eSUCCESS )
    {
        return false;
    }
    return driver.readFromDevice( config.deviceAddress, TEST_SIZE, data ) == IMaster::eSUCCESS;
}

// Use single-byte writes so the test does not depend on EEPROM page size.
bool writeByte( IMaster& driver, const EepromTestConfig& config, uint16_t address, uint8_t value ) noexcept
{
    const uint8_t     data[3] = { static_cast<uint8_t>( address >> 8 ), static_cast<uint8_t>( address ), value };
    IMaster::Result_T result  = driver.writeToDevice( config.deviceAddress, sizeof( data ), data );
    // Even a failed transfer may have reached the device; allow its write cycle to finish.
    Kit::System::sleep( config.writeCycleMs );
    return result == IMaster::eSUCCESS;
}
}

bool runEepromTests( IMaster& driver, const EepromTestConfig& config ) noexcept
{
    // Reject invalid parameters before accessing or modifying EEPROM contents.
    if ( config.deviceAddress > 0x7f || config.scratchAddress > UINT16_MAX - ( TEST_SIZE - 1 ) || config.writeCycleMs == 0 )
    {
        return false;
    }

    // Save the complete scratch region before performing any destructive operation.
    uint8_t original[TEST_SIZE];
    uint8_t actual[TEST_SIZE];
    if ( !readBytes( driver, config, original ) )
    {
        KIT_SYSTEM_TRACE_MSG( "_0test", "EEPROM initial read failed" );
        return false;
    }

    // Count attempted writes, including a failed write that may have changed a byte.
    bool     passed    = true;
    uint16_t attempted = 0;
    for ( uint16_t index = 0; index < TEST_SIZE; ++index )
    {
        ++attempted;
        if ( !writeByte( driver, config, static_cast<uint16_t>( config.scratchAddress + index ), EEPROM_TEST_PATTERN[index] ) )
        {
            passed = false;
            break;
        }
    }

    // Verify the pattern first with the combined write/read operation.
    if ( passed )
    {
        passed = readBytes( driver, config, actual );
        for ( uint16_t index = 0; passed && index < TEST_SIZE; ++index )
        {
            passed = actual[index] == EEPROM_TEST_PATTERN[index];
        }
    }

    // Verify it again using separate operations joined by a repeated start.
    if ( passed )
    {
        passed = readBytesNoStop( driver, config, actual );
        for ( uint16_t index = 0; passed && index < TEST_SIZE; ++index )
        {
            passed = actual[index] == EEPROM_TEST_PATTERN[index];
        }
    }

    // Restore every attempted byte even when the test failed partway through.
    bool restored = true;
    for ( uint16_t index = 0; index < attempted; ++index )
    {
        if ( !writeByte( driver, config, static_cast<uint16_t>( config.scratchAddress + index ), original[index] ) )
        {
            restored = false;
        }
    }
    // Check the entire region, including bytes that were not intentionally written.
    if ( !readBytes( driver, config, actual ) )
    {
        restored = false;
    }
    else
    {
        for ( uint16_t index = 0; index < TEST_SIZE; ++index )
        {
            if ( actual[index] != original[index] )
            {
                restored = false;
            }
        }
    }
    return passed && restored;
}
