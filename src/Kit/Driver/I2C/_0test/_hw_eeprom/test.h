#ifndef KIT_DRIVER_I2C_0TEST_HW_BASIC_TEST_H_
#define KIT_DRIVER_I2C_0TEST_HW_BASIC_TEST_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file
    Platform-independent hardware test for I2C master drivers.
*/


#include "Kit/Driver/I2C/IMaster.h"


/** Parameters for a 64 KiB EEPROM with a 16-bit, big-endian word address.
 */
struct EepromTestConfig
{
    uint8_t  deviceAddress;   //!< Seven-bit I2C address.
    uint16_t scratchAddress;  //!< First of four consecutive scratch bytes.
    uint32_t writeCycleMs;    //!< Maximum EEPROM write-cycle time in milliseconds.
};

/** Exercise an already-started I2C driver against an EEPROM.

    The application must reserve four consecutive writable bytes and ensure no
    other client accesses the device during the test. The test saves and tries
    to restore those bytes, but a power loss or I2C error can leave them changed.
    The function returns true only when the test and restoration both succeed.
 */
bool runEepromTests( Kit::Driver::I2C::IMaster& driver, const EepromTestConfig& config ) noexcept;


#endif  // end header latch
