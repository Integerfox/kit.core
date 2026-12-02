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
#include "Kit/System/_testsupport/ShutdownUnitTesting.h"
#include "Kit/Persistence/Record/Journal/ObservableEntryRecord.h"
#include "Kit/Persistence/Record/Journal/HeadRecord.h"
#include "Kit/Persistence/Record/Chunk/Crc.h"
#include "Kit/Persistence/Record/Media/FileAdapter.h"
#include "Kit/Checksum/Crc16CcittFast.h"
#include "Kit/Dm/ModelDatabase.h"
#include "Kit/EventQueue/Server.h"
#include "Kit/Io/File/System.h"
#include <string.h>

using namespace Kit::Persistence::Record::Journal;
using namespace Kit::Persistence::Record;
using namespace Kit::Persistence;

#define ENTRY_SIZE          4
#define MEDIA_FILE_NAME     "observable.bin"
#define MEDIA_MAX_SIZE      128
#define MEDIA_IDX_FILE_NAME "observable.idx.bin"
#define MEDIA_IDX_MAX_SIZE  128

namespace {

class Payload : public IPayload
{
public:
    uint8_t m_buffer[ENTRY_SIZE] = {};

    Size_T copyTo( void* dst, Size_T maxDstLen ) noexcept override
    {
        memcpy( dst, m_buffer, ENTRY_SIZE );
        return ENTRY_SIZE;
    }
    bool copyFrom( const void* src, Size_T srcLen ) noexcept override
    {
        memcpy( m_buffer, src, ENTRY_SIZE );
        return true;
    }
    Size_T getMaxPayloadSize() const noexcept override { return ENTRY_SIZE; }
};

}  // end anonymous namespace

static Kit::Dm::ModelDatabase modelDb_( "ignoreThisParameter_usedToInvokeTheStaticConstructor" );
static Kit::Dm::Mp::Uint64    mp_start_( modelDb_, "start" );
static Kit::Dm::Mp::Uint64    mp_latest_( modelDb_, "latest" );

static bool valueOf( Kit::Dm::Mp::Uint64& mp, uint64_t expected )
{
    uint64_t value = 0;
    return mp.read( value ) && value == expected;
}

////////////////////////////////////////////////////////////////////////////////
TEST_CASE( "ObservableEntryRecord" )
{
    Kit::System::ShutdownUnitTesting::clearAndUseCounter();
    Kit::Io::File::System::remove( MEDIA_FILE_NAME );
    Kit::Io::File::System::remove( MEDIA_IDX_FILE_NAME );

    Kit::EventQueue::Server       eventQueue;
    Media::FileAdapter            entryFd( MEDIA_FILE_NAME, MEDIA_MAX_SIZE );
    Media::FileAdapter            headFd( MEDIA_IDX_FILE_NAME, MEDIA_IDX_MAX_SIZE );
    Kit::Checksum::Crc16CcittFast entryCrc;
    Chunk::Crc                    entryChunk( entryFd, entryCrc );
    Kit::Checksum::Crc16CcittFast headCrc;
    Chunk::Crc                    headChunk( headFd, headCrc );
    HeadRecord                    headRecord( headChunk );
    ObservableEntryRecord         uut( mp_start_, mp_latest_, entryChunk, ENTRY_SIZE, entryFd, headRecord );
    Payload                       payload;
    mp_start_.setInvalid();
    mp_latest_.setInvalid();

    // No entries
    REQUIRE( uut.start( eventQueue ) );
    REQUIRE( valueOf( mp_start_, 0 ) );
    REQUIRE( valueOf( mp_latest_, 0 ) );

    // Only the latest timestamp changes when entries are added
    REQUIRE( uut.addEntry( payload ) );
    REQUIRE( uut.addEntry( payload ) );
    REQUIRE( valueOf( mp_start_, 0 ) );
    REQUIRE( valueOf( mp_latest_, 2 ) );

    // Stopping invalidates the timestamps
    uut.stop();
    REQUIRE( mp_start_.isNotValid() );
    REQUIRE( mp_latest_.isNotValid() );
    uut.stop();

    // Restart: the start timestamp is the latest entry when started
    REQUIRE( uut.start( eventQueue ) );
    REQUIRE( valueOf( mp_start_, 2 ) );
    REQUIRE( valueOf( mp_latest_, 2 ) );
    REQUIRE( uut.addEntry( payload ) );
    REQUIRE( valueOf( mp_start_, 2 ) );
    REQUIRE( valueOf( mp_latest_, 3 ) );

    // Reset: only the latest timestamp changes
    REQUIRE( uut.resetHead() );
    REQUIRE( valueOf( mp_start_, 2 ) );
    REQUIRE( valueOf( mp_latest_, 0 ) );
    uut.stop();

    REQUIRE( Kit::System::ShutdownUnitTesting::getAndClearCounter() == 0u );
}
