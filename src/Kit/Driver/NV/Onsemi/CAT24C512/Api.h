#ifndef KIT_DRIVER_NV_ONSEMI_CAT24C512_API_H_
#define KIT_DRIVER_NV_ONSEMI_CAT24C512_API_H_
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
#include "Kit/Driver/NV/IApi.h"
#include "Kit/Driver/I2C/IMaster.h"


/// Number of Pages
#ifndef OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_NUM_PAGES
#define OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_NUM_PAGES 512
#endif

/** Number of bytes per page.  Must be a power of two and must NOT exceed the
    physical write-page size of the EEPROM device (128 bytes for the CAT24C512).
    A larger value causes writes to wrap within a device page and corrupt data.
    Override (along with NUM_PAGES) when using a compatible 2-byte-address
    EEPROM, e.g. 64 for a 24xx256 or 256 for a 64KB part with 256-byte pages.

    NOTICE: A local buffer is allocated on the stack to hold a single
    page (+2 bytes) during write operations.
 */
#ifndef OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE
#define OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE 128
#endif

/** The amount of time, in milliseconds, to wait between queries
    to determine if the current write cycles has completed
 */
#ifndef OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_WAIT_WRITE_COMPLETE_MS
#define OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_WAIT_WRITE_COMPLETE_MS 1  // 1ms
#endif

/** Number of retry-attempts (while waiting on the write cycle to
    complete) before failing the write/read operation.  This value
    should be such that: OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_MAX_WAIT_RETRIES * OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_WAIT_WRITE_COMPLETE_MS
    is greater than the maximum write/erase cycle time.
 */
#ifndef OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_MAX_WAIT_RETRIES
#define OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_MAX_WAIT_RETRIES 8  // leave some margin for write completion
#endif


///
namespace Kit {
///
namespace Driver {
///
namespace NV {
///
namespace Onsemi {
///
namespace CAT24C512 {


/** This class implements the Non-volatile storage driver for the Onsemi
    CAT24C512 serial 512Kb (64KB) I2C EEPROM.

    The implementation ASSUMES (i.e. requires) that the Application is RESPONSIBLE
    for starting/stopping the i2cDriver since it is a shared resource.

    The interface itself is NOT thread safe. It is the responsibility of
    the users/clients of the driver to handle any threading issues.
 */
class Api : public Driver::NV::IApi
{
public:
    /// Total number of bytes in the EEPROM
    static constexpr size_t TOTAL_SIZE = ( OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_NUM_PAGES * OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE );

public:
    /// Constructor
    Api( Driver::I2C::IMaster& i2cDriver, uint8_t i2cDevice7BitAddress );

public:
    /// See Kit::Driver::IStart
    bool start( void* startArgs = nullptr ) noexcept override;

    /// See Kit::Driver::IStop
    void stop() noexcept override;

public:
    /// See Kit::Driver::NV::IApi
    bool write( size_t      dstOffset,
                const void* srcData,
                size_t      numBytesToWrite ) noexcept override;

    /// See Kit::Driver::NV::IApi
    bool read( size_t srcOffset,
               void*  dstData,
               size_t sizeDstData,
               size_t numBytesToRead ) noexcept override;

    /// See Kit::Driver::NV::IApi
    size_t getNumPages() const noexcept override;

    /// See Kit::Driver::NV::IApi
    size_t getPageSize() const noexcept override;

    /// See Kit::Driver::NV::IApi
    size_t getTotalSize() const noexcept override;

protected:
    /// Helper method to write data to the EEPROM
    bool writePage( size_t offset, const uint8_t* srcBuffer, size_t numBytesToWrite );

protected:
    /// I2C driver
    Driver::I2C::IMaster& m_i2cDriver;

    /// I2C 7-bit Device address of 'my' EEPROM IC
    uint8_t m_devAddress;

    /// Started state
    bool m_started;
};


}  // end namespaces
}
}
}
}
#endif  // end header latch