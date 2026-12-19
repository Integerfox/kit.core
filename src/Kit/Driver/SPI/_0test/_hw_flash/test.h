#ifndef KIT_DRIVER_SPI_0TEST_HW_FLASH_TEST_H_
#define KIT_DRIVER_SPI_0TEST_HW_FLASH_TEST_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file
    Platform-independent hardware test for the Kit::Driver::SPI half-duplex
    driver.  A single test that can be re-used for all concrete SPI drivers.
*/

#include "kit_config.h"
#include "Kit/Driver/SPI/IHalfDuplex.h"
#include "Kit/Driver/Dio/IOutput.h"

#ifndef OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_ADDRESS
#define OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_ADDRESS 0x00100000U
#endif

#ifndef OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_REGION_SIZE
#define OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_REGION_SIZE 4096U
#endif


/** Runs a destructive startup test, then continuous read-only verification.
    Normal operation does not return; failures stop through FatalError.

    WARNING: All 4096 bytes of the first sector of the reserved region are
    erased ONCE PER INVOCATION (including each reboot), with test patterns
    programmed into its first/last 256 bytes. Contents are NOT restored.

    Define OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_ADDRESS in kit_config.h to an
    explicitly reserved, 4096-byte-aligned sector address.
    
    OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_REGION_SIZE defaults to 4096 bytes;
    larger regions must also be sector-aligned. Only the first sector is used.
    The region must fit in the actual chip AND below the 16-MiB address limit.

    Requires SPI NOR in standard single-SPI, 3-byte address mode supporting
    0x9F JEDEC ID, 0x03 read, 0x05 status (bit 0 WIP, bit 1 WEL), 0x06 write
    enable, 0x20 4-KiB erase, and 0x02 page program (one byte per command).
    The caller must ensure the region is unprotected, in range, and supports
    4-KiB erase. No vendor IDs, density encodings, or page sizes are assumed.
    The test does not change protection/address-mode registers or wake/reset
    the device. Program/erase ready timeouts are 1/10 seconds, respectively.

    Checks repeatable JEDEC ID, WEL, complete sector blank verification,
    ascending/descending byte patterns with an erased gap, read-buffer
    canaries, and 1..256-byte split reads while CS stays asserted. Command
    headers are exercised both as one write and split opcode/address writes.

    The verification buffer uses static storage. Only one invocation of this
    test may be active at a time.

    The caller is responsible for:
      - Creating the thread that this method executes in
      - Ensuring that the OSAL scheduler is running
      - Creating and starting the concrete SPI and DIO (chip select) drivers

    @param spiDriver  The (already started) half-duplex SPI driver under test
    @param csDriver   The (already started) chip select digital output driver
 */
void runtests( Kit::Driver::SPI::IHalfDuplex& spiDriver,
               Kit::Driver::Dio::IOutput&     csDriver );


#endif  // end header latch
