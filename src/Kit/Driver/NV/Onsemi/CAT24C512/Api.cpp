/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/Driver/NV/Onsemi/CAT24C512/Api.h"
#include "Kit/System/Api.h"
#include <string.h>

//------------------------------------------------------------------------------
namespace Kit {
namespace Driver {
namespace NV {
namespace Onsemi {
namespace CAT24C512 {

static_assert( Api::TOTAL_SIZE <= UINT16_MAX + 1, "TOTAL_SIZE exceeds the 16-bit EEPROM address range" );
static_assert( OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE > 0 &&
                   ( OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE & ( OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE - 1 ) ) == 0,
               "BYTES_PER_PAGE must be a power of two" );


//////////////////////////////////////////////////////////////////////////////
Api::Api( Driver::I2C::IMaster& i2cDriver, uint8_t i2cDevice7BitAddress )
    : m_i2cDriver( i2cDriver )
    , m_devAddress( i2cDevice7BitAddress )
    , m_started( false )
{
}

bool Api::start( void* startArgs_notUsed ) noexcept
{
    // Skip processing if already started
    if ( !m_started )
    {
        // Check if the EEPROM is responsive/connected
        char dummyValue;
        auto result = m_i2cDriver.readFromDevice( m_devAddress, 1, &dummyValue );
        if ( result == Driver::I2C::IMaster::eSUCCESS )
        {
            m_started = true;
        }
    }

    return m_started;
}

void Api::stop() noexcept
{
    m_started = false;
}

//////////////////////////////////////////////////////////////////////////////
bool Api::write( size_t      dstOffset,
                 const void* srcData,
                 size_t      numBytesToWrite ) noexcept
{
    // Fail if not started or write is out of range
    // NOTE: Reject reads that exceed the I2C driver capability or the addressable range
    if ( !m_started ||
         dstOffset > TOTAL_SIZE ||
         numBytesToWrite > TOTAL_SIZE - dstOffset ||
         numBytesToWrite > UINT16_MAX )
    {
        return false;
    }

    // Do nothing if there are no bytes to write
    if ( numBytesToWrite == 0 )
    {
        return true;
    }

    // The writes transactions can not cross page boundaries - so break up the write
    // into multiple page writes
    size_t startPage            = dstOffset / OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE;
    size_t bytesRemainingInPage = ( startPage + 1 ) * OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE - dstOffset;
    auto*  srcPtr               = static_cast<const uint8_t*>( srcData );

    while ( numBytesToWrite )
    {
        size_t bytesToWrite = numBytesToWrite > bytesRemainingInPage ? bytesRemainingInPage : numBytesToWrite;
        if ( !writePage( dstOffset, srcPtr, bytesToWrite ) )
        {
            return false;
        }

        numBytesToWrite      -= bytesToWrite;
        dstOffset            += bytesToWrite;
        srcPtr               += bytesToWrite;
        bytesRemainingInPage  = OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE;
    }

    // If get here - all of the provided bytes have been written
    return true;
}

bool Api::read( size_t srcOffset,
                void*  dstData,
                size_t sizeDstData,
                size_t numBytesToRead ) noexcept
{
    // Fail if not started or read is out of range
    // NOTE: Reject reads that exceed the I2C driver capability or the addressable range
    if ( !m_started ||
         numBytesToRead > sizeDstData ||
         srcOffset > TOTAL_SIZE ||
         numBytesToRead > TOTAL_SIZE - srcOffset ||
         numBytesToRead > UINT16_MAX )
    {
        return false;
    }

    // Do nothing for zero-byte reads
    if ( numBytesToRead == 0 )
    {
        return true;
    }

    // Set the address pointer and read the data as a single atomic I2C transaction
    unsigned retryCount = OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_MAX_WAIT_RETRIES;
    uint8_t  address[2];
    address[0] = static_cast<uint8_t>( ( srcOffset >> 8 ) & 0xFF );
    address[1] = static_cast<uint8_t>( srcOffset & 0xFF );

    // Retry the transaction if there write-cycle-in-progress
    do
    {
        auto result = m_i2cDriver.writeToReadFromDevice( m_devAddress,
                                                         sizeof( address ),
                                                         address,
                                                         static_cast<uint16_t>( numBytesToRead ),
                                                         dstData );
        if ( result == Driver::I2C::IMaster::eSUCCESS )
        {
            return true;
        }
        Kit::System::sleep( OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_WAIT_WRITE_COMPLETE_MS );
    }
    while ( retryCount-- );

    return false;
}

bool Api::writePage( size_t offset, const uint8_t* srcBuffer, size_t numBytesToWrite )
{
    // Setup temporary page buffer that contains the eeprom offset of the page being written
    unsigned retryCount = OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_MAX_WAIT_RETRIES;
    uint8_t  pageBuffer[OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE + 2];
    pageBuffer[0] = static_cast<uint8_t>( ( offset >> 8 ) & 0xff );
    pageBuffer[1] = static_cast<uint8_t>( ( offset & 0xFF ) );
    memcpy( pageBuffer + 2, srcBuffer, numBytesToWrite );

    // Retry the transaction if there write-cycle-in-progress
    do
    {
        auto result = m_i2cDriver.writeToDevice( m_devAddress, 2 + numBytesToWrite, pageBuffer );
        if ( result == Driver::I2C::IMaster::eSUCCESS )
        {
            return true;
        }
        Kit::System::sleep( OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_WAIT_WRITE_COMPLETE_MS );
    }
    while ( retryCount-- );

    return false;
}


size_t Api::getNumPages() const noexcept
{
    return OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_NUM_PAGES;
}

size_t Api::getPageSize() const noexcept
{
    return OPTION_KIT_DRIVER_NV_ONSEMI_CAT24C512_BYTES_PER_PAGE;
}

size_t Api::getTotalSize() const noexcept
{
    return TOTAL_SIZE;
}

}  // end namespaces
}
}
}
}
//------------------------------------------------------------------------------