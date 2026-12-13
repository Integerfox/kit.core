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
    by reading the JEDEC ID (command 0x9F) from an external SPI flash chip.
    Visual pass indicator is a toggling debug LED.

    This test is platform-independent: it operates solely on the
    Kit::Driver::SPI::IHalfDuplex and Kit::Driver::Dio::IOutput interfaces so
    that it can be re-used for all concrete SPI drivers.  The caller (e.g. a
    platform-specific main()) is responsible for creating/starting the
    concrete drivers, creating the thread this runs in, and starting the OSAL
    scheduler.

    NOTE: This test requires a JEDEC compliant SPI flash chip connected to the
          SPI bus, with its chip select driven by the 'cs' output.
*/

#include "test.h"
#include "Kit/System/Api.h"
#include "Kit/System/Shutdown.h"
#include "Kit/System/FatalError.h"
#include "Kit/System/Trace.h"
#include "Kit/Bsp/Api.h"


#define SECT_ "_0test"

///
using namespace Kit::System;


////////////////////////////////////////////////////////////////////////////////
static constexpr uint8_t CMD_READ_JEDEC_ID = 0x9F;
static constexpr size_t  JEDEC_ID_SIZE     = 3;  // Manufacturer, Memory Type, Capacity

/// Reads the flash's JEDEC ID into 'jedecId'.  Returns false on an SPI error.
static bool readJedecId( Kit::Driver::SPI::IHalfDuplex& spi,
                         Kit::Driver::Dio::IOutput&     cs,
                         uint8_t                        jedecId[JEDEC_ID_SIZE] ) noexcept
{
    // CS must stay asserted across the command and the response
    cs.assertPin();
    bool ok = spi.write( &CMD_READ_JEDEC_ID, sizeof( CMD_READ_JEDEC_ID ) ) &&
              spi.read( jedecId, JEDEC_ID_SIZE );
    cs.deassertPin();
    return ok;
}

void runtests( Kit::Driver::SPI::IHalfDuplex& spi,
               Kit::Driver::Dio::IOutput&     cs )
{
    KIT_SYSTEM_TRACE_MSG( SECT_, "Starting SPI test (read flash JEDEC ID)..." );

    // Deassert CS (idle high)
    cs.deassertPin();

    uint8_t  jedecId[JEDEC_ID_SIZE];
    unsigned iteration = 0;

    for ( ;; )
    {
        if ( !readJedecId( spi, cs, jedecId ) )
        {
            FatalError::logf( Shutdown::eFAILURE, "SPI JEDEC ID read failed on iteration %u", iteration );
        }

        KIT_SYSTEM_TRACE_MSG( SECT_,
                              "JEDEC ID: Manufacturer=%02X, Type=%02X, Capacity=%02X",
                              jedecId[0],
                              jedecId[1],
                              jedecId[2] );

        // All 0x00 or all 0xFF indicates no flash chip is responding
        if ( ( jedecId[0] == 0x00 && jedecId[1] == 0x00 && jedecId[2] == 0x00 ) ||
             ( jedecId[0] == 0xFF && jedecId[1] == 0xFF && jedecId[2] == 0xFF ) )
        {
            FatalError::logf( Shutdown::eFAILURE, "Invalid JEDEC ID (%02X %02X %02X) - no flash chip detected", jedecId[0], jedecId[1], jedecId[2] );
        }

        // Visual heartbeat - toggles debug LED to indicate test is running
        Bsp_toggle_debug1();
        iteration++;
        sleep( 500 );
    }
}
