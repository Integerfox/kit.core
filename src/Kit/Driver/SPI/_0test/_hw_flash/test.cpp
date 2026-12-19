/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file
    Hardware test for Kit::Driver::SPI.  Exercises the SPI half-duplex driver
    with a destructive, one-time SPI NOR erase/program test followed by
    continuous read-only verification of the JEDEC ID and reserved sector.
    Visual pass indicator is a toggling debug LED.

    This test is platform-independent: it operates solely on the
    Kit::Driver::SPI::IHalfDuplex and Kit::Driver::Dio::IOutput interfaces so
    that it can be re-used for all concrete SPI drivers.  The caller (e.g. a
    platform-specific main()) is responsible for creating/starting the
    concrete drivers, creating the thread this runs in, and starting the OSAL
    scheduler.

    See test.h for flash requirements and reserved-region configuration.
*/

#include "kit_config.h"
#include "test.h"
#include "Kit/System/Api.h"
#include "Kit/System/ElapsedTime.h"
#include "Kit/System/Shutdown.h"
#include "Kit/System/FatalError.h"
#include "Kit/System/Trace.h"
#include "Kit/Bsp/Api.h"
#include <cstring>

#ifndef OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_ADDRESS
#define OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_ADDRESS 0x00100000U
#endif

#ifndef OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_REGION_SIZE
#define OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_REGION_SIZE 4096U
#endif


#define SECT_ "_0test"

///
using namespace Kit::System;


////////////////////////////////////////////////////////////////////////////////
static constexpr uint8_t  CMD_READ_JEDEC_ID  = 0x9F;
static constexpr size_t   JEDEC_ID_SIZE      = 3;  // Manufacturer, Memory Type, Capacity
static constexpr uint32_t SECTOR_SIZE        = 4096;
static constexpr uint32_t PATTERN_SIZE       = 256;
static constexpr uint32_t ERASE_TIMEOUT_MS   = 10000;
static constexpr uint32_t PROGRAM_TIMEOUT_MS = 1000;

static bool validRegion( uint32_t address, uint32_t size ) noexcept
{
    return address < 0x01000000U && address % SECTOR_SIZE == 0 &&
           size >= SECTOR_SIZE && size % SECTOR_SIZE == 0 &&
           size <= 0x01000000U - address;
}

static bool command( Kit::Driver::SPI::IHalfDuplex& spi,
                     Kit::Driver::Dio::IOutput&     cs,
                     uint8_t                        opcode,
                     void*                          response = nullptr,
                     size_t                         size     = 0 ) noexcept
{
    cs.assertPin();
    bool ok = spi.write( &opcode, 1 ) && ( size == 0 || spi.read( response, size ) );
    cs.deassertPin();
    return ok;
}

static bool waitReady( Kit::Driver::SPI::IHalfDuplex& spi,
                       Kit::Driver::Dio::IOutput&     cs,
                       uint32_t                       timeoutMs ) noexcept
{
    uint32_t start = ElapsedTime::milliseconds();
    for ( ;; )
    {
        uint8_t status = 0xFF;
        if ( !command( spi, cs, 0x05, &status, 1 ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_, "Status read failed" );
            return false;
        }
        if ( ( status & 0x01 ) == 0 )
        {
            return true;
        }
        if ( ElapsedTime::expiredMilliseconds( start, timeoutMs ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_, "Flash busy timeout: status=%02X", status );
            return false;
        }
        sleep( 1 );
    }
}

static bool writeEnable( Kit::Driver::SPI::IHalfDuplex& spi,
                         Kit::Driver::Dio::IOutput&     cs ) noexcept
{
    uint8_t status = 0xFF;
    bool    ok     = command( spi, cs, 0x06 ) && command( spi, cs, 0x05, &status, 1 );
    if ( !ok || ( status & 0x03 ) != 0x02 )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Write enable failed (requires WEL=1, WIP=0)" );
        return false;
    }
    return true;
}

static bool addressedCommand( Kit::Driver::SPI::IHalfDuplex& spi,
                              uint8_t                        opcode,
                              uint32_t                       address,
                              bool                           split ) noexcept
{
    uint8_t header[] = { opcode, static_cast<uint8_t>( address >> 16 ), static_cast<uint8_t>( address >> 8 ), static_cast<uint8_t>( address ) };
    return split ? spi.write( header, 1 ) && spi.write( header + 1, 3 )
                 : spi.write( header, sizeof( header ) );
}

static uint8_t expectedByte( uint32_t offset ) noexcept
{
    if ( offset < PATTERN_SIZE )
    {
        return static_cast<uint8_t>( offset );
    }
    if ( offset >= SECTOR_SIZE - PATTERN_SIZE )
    {
        return static_cast<uint8_t>( ~( offset - ( SECTOR_SIZE - PATTERN_SIZE ) ) );
    }
    return 0xFF;
}

static bool verifySector( Kit::Driver::SPI::IHalfDuplex& spi,
                          Kit::Driver::Dio::IOutput&     cs,
                          uint32_t                       address,
                          bool                           erased,
                          bool                           split ) noexcept
{
    static const size_t lengths[] = { 1, 3, 7, 16, 31, 64, 127, 256 };
    static uint8_t      buffer[258];
    cs.assertPin();
    bool     ok     = addressedCommand( spi, 0x03, address, split );
    uint32_t offset = 0;
    size_t   index  = 0;
    while ( ok && offset < SECTOR_SIZE )
    {
        size_t size = lengths[index++ % ( sizeof( lengths ) / sizeof( lengths[0] ) )];
        if ( size > SECTOR_SIZE - offset )
        {
            size = SECTOR_SIZE - offset;
        }
        std::memset( buffer, 0xA6, sizeof( buffer ) );
        ok = spi.read( buffer + 1, size );
        if ( ok && ( buffer[0] != 0xA6 || buffer[size + 1] != 0xA6 ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_, "Read buffer overrun at offset %lu", static_cast<unsigned long>( offset ) );
            ok = false;
        }
        for ( size_t i = 0; ok && i < size; ++i )
        {
            uint8_t expected = erased ? 0xFF : expectedByte( offset + static_cast<uint32_t>( i ) );
            if ( buffer[i + 1] != expected )
            {
                KIT_SYSTEM_TRACE_MSG( SECT_, "Mismatch at %06lX: expected=%02X actual=%02X", static_cast<unsigned long>( address + offset + i ), expected, buffer[i + 1] );
                ok = false;
            }
        }
        offset += static_cast<uint32_t>( size );
    }
    cs.deassertPin();
    return ok;
}

static bool eraseAndProgram( Kit::Driver::SPI::IHalfDuplex& spi,
                             Kit::Driver::Dio::IOutput&     cs,
                             uint32_t                       address ) noexcept
{
    if ( !writeEnable( spi, cs ) )
    {
        return false;
    }
    cs.assertPin();
    bool ok = addressedCommand( spi, 0x20, address, false );
    cs.deassertPin();
    if ( !ok || !waitReady( spi, cs, ERASE_TIMEOUT_MS ) || !verifySector( spi, cs, address, true, false ) )
    {
        KIT_SYSTEM_TRACE_MSG( SECT_, "Sector erase/blank check failed" );
        return false;
    }

    // Single-byte programs avoid any assumption about the vendor's page size.
    for ( uint32_t index = 0; index < 2 * PATTERN_SIZE; ++index )
    {
        uint32_t offset = index < PATTERN_SIZE ? index : SECTOR_SIZE - 2 * PATTERN_SIZE + index;
        uint8_t  value  = expectedByte( offset );
        if ( !writeEnable( spi, cs ) )
        {
            return false;
        }
        cs.assertPin();
        ok = addressedCommand( spi, 0x02, address + offset, ( index & 1 ) != 0 ) &&
             spi.write( &value, 1 );
        cs.deassertPin();
        if ( !ok || !waitReady( spi, cs, PROGRAM_TIMEOUT_MS ) )
        {
            KIT_SYSTEM_TRACE_MSG( SECT_, "Program failed at %06lX", static_cast<unsigned long>( address + offset ) );
            return false;
        }
    }
    return verifySector( spi, cs, address, false, false ) &&
           verifySector( spi, cs, address, false, true );
}

/// Reads the flash's JEDEC ID into 'jedecId'.  Returns false on an SPI error.
static bool readJedecId( Kit::Driver::SPI::IHalfDuplex& spi,
                         Kit::Driver::Dio::IOutput&     cs,
                         uint8_t                        jedecId[JEDEC_ID_SIZE] ) noexcept
{
    return command( spi, cs, CMD_READ_JEDEC_ID, jedecId, JEDEC_ID_SIZE );
}

void runtests( Kit::Driver::SPI::IHalfDuplex& spi,
               Kit::Driver::Dio::IOutput&     cs )
{
    KIT_SYSTEM_TRACE_MSG( SECT_, "Starting SPI NOR hardware test..." );

    // Deassert CS (idle high)
    cs.deassertPin();

    constexpr uint32_t address    = OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_ADDRESS;
    constexpr uint32_t regionSize = OPTION_KIT_DRIVER_SPI_HW_TEST_FLASH_REGION_SIZE;
    if ( !validRegion( address, regionSize ) )
    {
        FatalError::log( Shutdown::eFAILURE, "Configure an explicitly reserved, 4-KiB-aligned SPI HW test region below 16 MiB" );
        return;
    }
    if ( !waitReady( spi, cs, ERASE_TIMEOUT_MS ) )
    {
        FatalError::log( Shutdown::eFAILURE, "Flash not ready before SPI hardware test" );
        return;
    }

    uint8_t baseline[JEDEC_ID_SIZE];
    if ( !readJedecId( spi, cs, baseline ) || baseline[0] == 0 || baseline[0] == 0xFF )
    {
        FatalError::log( Shutdown::eFAILURE, "Invalid JEDEC ID or flash not responding" );
        return;
    }
    uint8_t jedecId[JEDEC_ID_SIZE];
    for ( unsigned i = 0; i < 8; ++i )
    {
        if ( !readJedecId( spi, cs, jedecId ) || std::memcmp( baseline, jedecId, JEDEC_ID_SIZE ) != 0 )
        {
            FatalError::log( Shutdown::eFAILURE, "JEDEC ID is not repeatable" );
            return;
        }
    }
    KIT_SYSTEM_TRACE_MSG( SECT_, "JEDEC ID: %02X %02X %02X; erasing reserved sector %06lX ONCE", baseline[0], baseline[1], baseline[2], static_cast<unsigned long>( address ) );
    if ( !eraseAndProgram( spi, cs, address ) )
    {
        FatalError::log( Shutdown::eFAILURE, "SPI flash erase/program/verification failed" );
        return;
    }
    KIT_SYSTEM_TRACE_MSG( SECT_, "Erase/program passed; repeating READ-ONLY verification" );
    unsigned iteration = 0;

    for ( ;; )
    {
        if ( !readJedecId( spi, cs, jedecId ) ||
             std::memcmp( baseline, jedecId, JEDEC_ID_SIZE ) != 0 ||
             !verifySector( spi, cs, address, false, ( iteration & 1 ) != 0 ) )
        {
            FatalError::logf( Shutdown::eFAILURE, "SPI read-only verification failed on iteration %u", iteration );
            return;
        }

        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "PASS %u: JEDEC ID=%02X %02X %02X; reserved sector verified",
                              iteration,
                              jedecId[0],
                              jedecId[1],
                              jedecId[2] );

        // Visual heartbeat - toggles debug LED to indicate test is running
        Bsp_toggle_debug1();
        iteration++;
        sleep( 500 );
    }
}
