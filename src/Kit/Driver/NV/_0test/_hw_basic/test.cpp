/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file

    Platform-independent hardware test for the Kit::Driver::NV driver.
    A single test that can be re-used for all concrete NV drivers.
*/

#include "Kit/System/Api.h"
#include "kit_config.h"
#include "test.h"
#include "Kit/System/Trace.h"
#include "Kit/System/ElapsedTime.h"
#include "Kit/Text/format.h"
#include "Kit/Text/FString.h"
#include "Kit/Bsp/Api.h"
#include <memory.h>
#include <inttypes.h>

#ifndef OPTION_MAX_PAGE_SIZE
#define OPTION_MAX_PAGE_SIZE 1024
#endif

#define LED_BLINK_FAIL() blinkLed( 10, 100 )
#define LED_BLINK_PASS() blinkLed( 8, 500 )

///
using namespace Kit::Driver::NV;


#define SECT_ "_0test"

static uint8_t pageBuffer_[OPTION_MAX_PAGE_SIZE];
static uint8_t pageBuffer2_[OPTION_MAX_PAGE_SIZE];
static uint8_t expectedBuffer_[OPTION_MAX_PAGE_SIZE * 2];
static uint8_t expectedBuffer2_[OPTION_MAX_PAGE_SIZE];

static Kit::Text::FString<1024> tmpBuffer_;

static void printBuffer( const char* header, uint8_t* buffer, size_t numberBytes )
{
    KIT_SYSTEM_TRACE_MSG( SECT_, "BUFFER: %s", header );
    while ( numberBytes )
    {
        size_t nbytes = numberBytes > 16 ? 16 : numberBytes;

        Kit::Text::Format::asciiHex( buffer, nbytes, tmpBuffer_ );
        KIT_SYSTEM_TRACE_MSG( SECT_, "  %s", tmpBuffer_.getString() );
        numberBytes -= 16;
        buffer      += 16;
    }
}

static void fillBuffer( uint8_t* dstBuffer, uint8_t marker )
{
    int i;
    for ( i = 0; i < 256; i++ )
    {
        dstBuffer[i] = i;
    }
    dstBuffer[i] = marker;
}

static void blinkLed( unsigned numTimes, unsigned delayMs )
{
    for ( unsigned i = 0; i < numTimes; ++i )
    {
        Bsp_turn_on_debug1();
        Kit::System::sleep( delayMs );
        Bsp_turn_off_debug1();
        Kit::System::sleep( delayMs );
    }
}
///////////////////////////////////////////////////////////////////////
bool runtests( Kit::Driver::NV::IApi& uut,
               size_t                 expectedPages,
               size_t                 expectedBytesPerPage,
               size_t                 expectedTotalSize ) noexcept
{
    // Leave the LED on while the test is running
    Bsp_turn_on_debug1();
    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Starting test for the NV RAM tests\nNum Page=%" PRIu32 ", BytesPerPage=%" PRIu32 ", TotalSize=%" PRIu32,
                          static_cast<uint32_t>( expectedPages ),
                          static_cast<uint32_t>( expectedBytesPerPage ),
                          static_cast<uint32_t>( expectedTotalSize ) );

    // Verify page info
    if ( uut.getNumPages() != expectedPages )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "Incorrect number of pages. expected=%" PRIu32 ", actual=%" PRIu32,
                              static_cast<uint32_t>( expectedPages ),
                              static_cast<uint32_t>( uut.getNumPages() ) );
        LED_BLINK_FAIL();
        return false;
    }
    if ( uut.getPageSize() != expectedBytesPerPage )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "Incorrect page size. expected=%" PRIu32 ", actual=%" PRIu32,
                              static_cast<uint32_t>( expectedBytesPerPage ),
                              static_cast<uint32_t>( uut.getPageSize() ) );
        LED_BLINK_FAIL();
        return false;
    }
    if ( uut.getTotalSize() != expectedTotalSize )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "Incorrect total size. expected=%" PRIu32 ", actual=%" PRIu32,
                              static_cast<uint32_t>( expectedTotalSize ),
                              static_cast<uint32_t>( uut.getTotalSize() ) );
        LED_BLINK_FAIL();
        return false;
    }

    // Start the NV driver
    if ( !uut.start() )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Failed to start the NV driver" );
        LED_BLINK_FAIL();
        return false;
    }

    // Attempt to write pass the end of the memory
    size_t offset = uut.getTotalSize() - 10;
    size_t len    = 11;
    if ( uut.write( offset, expectedBuffer_, len ) )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED writing passed end of memory. offset=%" PRIu32 ", len=%" PRIu32 "...",
                              static_cast<uint32_t>( offset ),
                              static_cast<uint32_t>( len ) );
        LED_BLINK_FAIL();
        return false;
    }

    // Attempt to read pass the end of the memory
    offset = uut.getTotalSize() - 10;
    len    = 11;
    if ( uut.read( offset, pageBuffer_, sizeof(pageBuffer_), len ) )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED reading passed end of memory. offset=%" PRIu32 ", len=%" PRIu32 "...",
                              static_cast<uint32_t>( offset ),
                              static_cast<uint32_t>( len ) );
        LED_BLINK_FAIL();
        return false;
    }

    // Erase the entire NV storage
    KIT_SYSTEM_TRACE_MSG( SECT_, "Erasing..." );
    memset( expectedBuffer_, 0xFF, uut.getPageSize() );
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();
    for ( size_t i = 0; i < uut.getNumPages(); i++ )
    {
        if ( !uut.write( i * uut.getPageSize(), expectedBuffer_, uut.getPageSize() ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_,
                                  "FAILED to erase page %" PRIu32,
                                  static_cast<uint32_t>( i ) );
            LED_BLINK_FAIL();
            return false;
        }
    }
    uint32_t endTime = Kit::System::ElapsedTime::milliseconds();
    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Erase completed. duration = %" PRIu32 " ms",
                          Kit::System::ElapsedTime::deltaMilliseconds( startTime, endTime ) );

    // Verify the erase
    KIT_SYSTEM_TRACE_MSG( SECT_, "Verifying the erase..." );
    startTime = Kit::System::ElapsedTime::milliseconds();
    for ( size_t i = 0; i < uut.getNumPages(); i++ )
    {
        memset( pageBuffer_, 0x01, uut.getPageSize() );
        if ( !uut.read( i * uut.getPageSize(), pageBuffer_, sizeof(pageBuffer_), uut.getPageSize() ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_, "FAILED to read page %" PRIu32, static_cast<uint32_t>( i ) );
            LED_BLINK_FAIL();
            return false;
        }
        if ( memcmp( pageBuffer_, expectedBuffer_, uut.getPageSize() ) != 0 )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_, "Page read contents bad! (%" PRIu32 ").", static_cast<uint32_t>( i ) );
            printBuffer( "PageBuffer", pageBuffer_, uut.getPageSize() );
            printBuffer( "ExpectedBuffer", expectedBuffer_, uut.getPageSize() );
            LED_BLINK_FAIL();
            return false;
        }
    }
    endTime = Kit::System::ElapsedTime::milliseconds();
    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Verify completed. duration = %" PRIu32 " ms",
                          Kit::System::ElapsedTime::deltaMilliseconds( startTime, endTime ) );

    // Non page aligned writes
    size_t  totalBytes     = uut.getPageSize() + 3;
    size_t  startingOffset = uut.getPageSize() / 2 + 10;
    size_t  page0Bytes     = uut.getPageSize() - startingOffset;
    size_t  page1Bytes     = totalBytes - page0Bytes;
    uint8_t startVal       = 0xAA;
    memset( expectedBuffer_, startVal, sizeof( expectedBuffer_ ) );
    memset( expectedBuffer2_, 0xFF, uut.getPageSize() );
    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Writing non-aligned buffer (start=%" PRIu32 ", val=%02X)...",
                          static_cast<uint32_t>( startingOffset ),
                          startVal );
    if ( !uut.write( startingOffset, expectedBuffer_, totalBytes ) )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED#0 Writing non-aligned buffer (start=%" PRIu32 ", val=%02X)",
                              static_cast<uint32_t>( startingOffset ),
                              startVal );
        LED_BLINK_FAIL();
        return false;
    }
    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Verifying non-aligned buffer - Check1 (start=%" PRIu32 ", val=%02X)...",
                          static_cast<uint32_t>( startingOffset ),
                          startVal );
    if ( !uut.read( 0, pageBuffer_, sizeof(pageBuffer_), uut.getPageSize() ) )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED#1 reading back page0 for non-aligned verify - Check1 (start=%" PRIu32 ", val=%02X)",
                              static_cast<uint32_t>( startingOffset ),
                              startVal );
        LED_BLINK_FAIL();
        return false;
    }
    if ( !uut.read( uut.getPageSize(), pageBuffer2_, sizeof(pageBuffer2_), uut.getPageSize() ) )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED#3 reading back page1 for non-aligned verify - Check1 (start=%" PRIu32 ", val=%02X)",
                              static_cast<uint32_t>( startingOffset ),
                              startVal );
        LED_BLINK_FAIL();
        return false;
    }

    // Verify the write contents on the 1st page
    if ( memcmp( pageBuffer_ + startingOffset, expectedBuffer_, page0Bytes ) != 0 )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED#1 verify for non-aligned verify: 1st page content (start=%" PRIu32 ", val=%02X)",
                              static_cast<uint32_t>( startingOffset ),
                              startVal );
        printBuffer( "PageBuffer0", pageBuffer_ + startingOffset, page0Bytes );
        printBuffer( "PageBuffer1", pageBuffer2_ + startingOffset, page0Bytes );
        LED_BLINK_FAIL();
        return false;
    }
    KIT_SYSTEM_TRACE_MSG( SECT_, "Verified non-aligned buffer - Check1 (start=%" PRIu32 ", val=%02X).", static_cast<uint32_t>( startingOffset ), startVal );

    // Verity that no wrap around happened on the 1st page
    if ( memcmp( pageBuffer_, expectedBuffer2_, startingOffset ) != 0 )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "FAILED#4 verify for non-aligned verify: 1st page wrap-around (start=%" PRIu32 ", val=%02X)", static_cast<uint32_t>( startingOffset ), startVal );
        printBuffer( "PageBuffer0", pageBuffer_, uut.getPageSize() );
        printBuffer( "PageBuffer1", pageBuffer2_, uut.getPageSize() );
        LED_BLINK_FAIL();
        return false;
    }
    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Verified non-aligned buffer - Check1 (start=%" PRIu32 ", val=%02X).",
                          static_cast<uint32_t>( startingOffset ),
                          startVal );

    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Verifying non-aligned buffer - Check2 (start=%" PRIu32 ", val=%02X)...",
                          static_cast<uint32_t>( startingOffset ),
                          startVal );

    // Verify the write contents on the 2nd page
    if ( memcmp( pageBuffer2_, expectedBuffer_, page1Bytes ) != 0 )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED#5 verify for non-aligned verify: 2nd page content (start=%" PRIu32 ", val=%02X)",
                              static_cast<uint32_t>( startingOffset ),
                              startVal );
        printBuffer( "PageBuffer0", pageBuffer_, uut.getPageSize() );
        printBuffer( "PageBuffer1", pageBuffer2_, uut.getPageSize() );
        LED_BLINK_FAIL();
        return false;
    }
    // Verity that no extra writes on the 2nd page
    if ( memcmp( pageBuffer2_ + page1Bytes, expectedBuffer2_, uut.getPageSize() - page1Bytes ) != 0 )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "FAILED#6 verify for non-aligned verify: 2nd page no-extras (start=%" PRIu32 ", val=%02X)",
                              static_cast<uint32_t>( startingOffset ),
                              startVal );
        printBuffer( "PageBuffer0", pageBuffer_, uut.getPageSize() );
        printBuffer( "PageBuffer1", pageBuffer2_, uut.getPageSize() );
        LED_BLINK_FAIL();
        return false;
    }
    KIT_SYSTEM_TRACE_MSG( SECT_,
                          "Verified non-aligned buffer - Check2 (start=%" PRIu32 ", val=%02X).",
                          static_cast<uint32_t>( startingOffset ),
                          startVal );

    // Walking counter, non-page size writes
    fillBuffer( expectedBuffer_, 0xAA );
    size_t bytesRemaining = uut.getTotalSize();
    offset                = 0;
    KIT_SYSTEM_TRACE_MSG( SECT_, "Walking counter test (total size=%" PRIu32 ", page=%" PRIu32 ", size=%" PRIu32 ")...", static_cast<uint32_t>( bytesRemaining ), static_cast<uint32_t>( uut.getNumPages() ), static_cast<uint32_t>( uut.getPageSize() ) );
    while ( bytesRemaining )
    {
        size_t bytesToWrite = bytesRemaining > 257 ? 257 : bytesRemaining;
        if ( !uut.write( offset, expectedBuffer_, bytesToWrite ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_,
                                  "FAILED#7 Writing walking counter (start=%" PRIu32 ", bytes=%" PRIu32 ")",
                                  static_cast<uint32_t>( offset ),
                                  static_cast<uint32_t>( bytesToWrite ) );
            LED_BLINK_FAIL();
            return false;
        }
        bytesRemaining -= bytesToWrite;
        offset         += bytesToWrite;
    }
    KIT_SYSTEM_TRACE_MSG( SECT_, "Verifying walking counter test..." );
    bytesRemaining = uut.getTotalSize();
    offset         = 0;
    while ( bytesRemaining )
    {
        size_t bytesToRead = bytesRemaining > 257 ? 257 : bytesRemaining;
        memset( pageBuffer_, 0, 257 );
        if ( !uut.read( offset, pageBuffer_, sizeof(pageBuffer_), bytesToRead ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_,
                                  "FAILED#8 Read-back walking counter (start=%" PRIu32 ", bytes=%" PRIu32 ")",
                                  static_cast<uint32_t>( offset ),
                                  static_cast<uint32_t>( bytesToRead ) );
            LED_BLINK_FAIL();
            return false;
        }
        if ( memcmp( pageBuffer_, expectedBuffer_, bytesToRead ) != 0 )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_,
                                  "FAILED#9 Verify walking counter (start=%" PRIu32 ", bytes=%" PRIu32 ")",
                                  static_cast<uint32_t>( offset ),
                                  static_cast<uint32_t>( bytesToRead ) );
            LED_BLINK_FAIL();
            return false;
        }
        bytesRemaining -= bytesToRead;
        offset         += bytesToRead;
    }


    KIT_SYSTEM_TRACE_MSG( SECT_, "\n*** ALL TESTS PASSED ***\n" );
    LED_BLINK_PASS();
    return true;
}