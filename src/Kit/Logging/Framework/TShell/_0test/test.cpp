/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "test.h"
#include "Kit/TShell/Processor.h"
#include "Kit/TShell/NoSecurity.h"
#include "Kit/System/Api.h"
#include "Kit/System/Private.h"
#include "Kit/TShell/Command/Bye.h"
#include "Kit/TShell/Command/Help.h"
#include "Kit/TShell/Command/Echo.h"
#include "Kit/TShell/Command/Trace.h"
#include "Kit/TShell/Command/Wait.h"
#include "Kit/TShell/StdioThread.h"
#include "Kit/System/Shutdown.h"
#include "Kit/Dm/TShell/Read.h"
#include "Kit/Dm/TShell/Write.h"
#include "Kit/Dm/ModelDatabase.h"
#include "Kit/Logging/Framework/TShell/Viewer.h"
#include "Kit/Logging/Framework/TShell/Manage.h"
#include "Kit/Logging/Framework/IApplication.h"
#include "Kit/Logging/Framework/EntryData.h"
#include "Kit/Persistence/Record/Journal/Server.h"
#include "Kit/Persistence/Record/Journal/EntryRecord.h"
#include "Kit/Persistence/Record/Journal/HeadRecord.h"
#include "Kit/Persistence/Record/Chunk/Crc.h"
#include "Kit/Persistence/Record/Media/FileAdapter.h"
#include "Kit/Checksum/Crc16CcittFast.h"
#include "Kit/EventQueue/Server.h"
#include "Kit/Container/RingBufferMP.h"
#include "Kit/Dm/Mp/Uint32.h"
#include "Kit/Io/File/System.h"
#include "Kit/Logging/Pkg/Log.h"
#include "Kit/Logging/Framework/Logger.h"
#include "Kit/Time/BootTime.h"
#include "Kit/System/ElapsedTime.h"
#include "Kit/Text/Tokenizer/TextBlock.h"
#include "Kit/Text/StringTo.h"
#include <inttypes.h>
#include <string.h>

#define SECT_ "_0test"

///
using namespace Kit::System;
using namespace Kit::TShell;
using namespace Kit::Type;
using namespace Kit::Dm;
using namespace Kit::Dm::TShell;

namespace {

class KitLoggingOnlyApp : public Kit::Logging::Framework::IApplication
{
public:
    /// Constructor
    KitLoggingOnlyApp( Kit::Container::RingBufferMP<Kit::Logging::Framework::EntryData_T>& logFifo ) noexcept
        : m_kitPackage()
    {
        Kit::Logging::Framework::initialize( *this, logFifo );
    }

public:
    bool isClassificationIdValid( uint8_t classificationId ) noexcept override
    {
        return Kit::Logging::Pkg::ClassificationId::_from_integral_nothrow( classificationId );
    }

    const char* classificationIdToString( uint8_t classificationId ) noexcept override
    {
        return Kit::Type::numToBEString<Kit::Logging::Pkg::ClassificationId, uint8_t>(
            classificationId,
            NULL_CLASSIFICATION_ID_TEXT );
    }

    Kit::Logging::Framework::IPackage* getPackage( uint8_t packageId ) noexcept override
    {
        if ( packageId == m_kitPackage.PACKAGE_ID )
        {
            return &m_kitPackage;
        }
        return nullptr;
    }

public:
    Kit::Logging::Pkg::Package m_kitPackage;
};

}  // end anonymous namespace


static ModelDatabase       mpDatabase_( "ignore_static_constructor" );
static Kit::Dm::Mp::Uint32 logQueueCount_( mpDatabase_, "logQueueCount" );

static constexpr unsigned    ENTRY_FIFO_SIZE     = 12;
static constexpr unsigned    ENTRY_REGION_SIZE   = 4096;
static constexpr const char* MEDIA_FILE_NAME     = "logs.bin";
static constexpr const char* MEDIA_IDX_FILE_NAME = "logidx.bin";

static Kit::Logging::Framework::EntryData_T                               entryFifoMem_[ENTRY_FIFO_SIZE];
static Kit::Container::RingBufferMP<Kit::Logging::Framework::EntryData_T> entryFifo_( logQueueCount_, entryFifoMem_, ENTRY_FIFO_SIZE, false );

static Kit::Persistence::Record::Media::FileAdapter indexFd_( MEDIA_IDX_FILE_NAME, 128 );
static Kit::Persistence::Record::Media::FileAdapter entriesFd_( MEDIA_FILE_NAME, ENTRY_REGION_SIZE );
static Kit::Checksum::Crc16CcittFast                indexCrc_;
static Kit::Checksum::Crc16CcittFast                entriesCrc_;
static Kit::Persistence::Record::Chunk::Crc         indexChunk_( indexFd_, indexCrc_ );
static Kit::Persistence::Record::Chunk::Crc         entriesChunk_( entriesFd_, entriesCrc_ );
//
static Kit::Persistence::Record::Journal::HeadRecord  headRecord_( indexChunk_ );
static Kit::Persistence::Record::Journal::EntryRecord entryRecord_( entriesChunk_,
                                                                    Kit::Logging::Framework::EntryData_T::entryLen,
                                                                    entriesFd_,
                                                                    headRecord_ );
//
static Kit::EventQueue::Server                                                         persistentEventQueue_;
static Kit::Persistence::Record::Journal::Server<Kit::Logging::Framework::EntryData_T> journalServer_( persistentEventQueue_,
                                                                                                       entryRecord_,
                                                                                                       entryFifo_ );
static Kit::System::Thread*                                                            persistentThread_ = nullptr;

static KitLoggingOnlyApp appLogInfo_( entryFifo_ );

namespace {

class PersistenceShutdownHandler : public Kit::System::Shutdown::IHandler
{
public:
    PersistenceShutdownHandler() noexcept
    {
        Kit::System::Shutdown::registerHandler( *this );
    }

    int notify( int exitCode ) noexcept override
    {
        if ( persistentThread_ != nullptr )
        {
            journalServer_.close();
            persistentEventQueue_.pleaseStop();
            Kit::System::Thread::destroy( *persistentThread_, 100 );
            persistentThread_ = nullptr;
        }
        return exitCode;
    }
};

/** Test-only command: corrupts the newest <n> log entries (overwrites their slots
    in the media).  NOTE: Writes the media from the TShell thread, i.e. only use
    it while no entries are being added
 */
class CorruptCmd : public Kit::TShell::Command::Base
{
public:
    CorruptCmd( Kit::Container::OrderedList<Kit::TShell::ICommand>& commandList ) noexcept
        : Base( commandList, "corrupt", OPTION_KIT_TSHELL_SECURITY_DEFAULT_PERMISSIONS )
    {
    }

    Kit::TShell::Result_T execute( Kit::TShell::IContext& context, char* cmdString ) noexcept override
    {
        Kit::Text::Tokenizer::TextBlock tokens( cmdString );
        unsigned                        numEntries = 0;
        if ( tokens.numParameters() != 2 || !Kit::Text::StringTo::unsignedInt( numEntries, tokens.getParameter( 1 ) ) )
        {
            return Kit::TShell::Result_T::CMD_ERR_BAD_SYNTAX;
        }

        Kit::Logging::Framework::EntryData_T                entry;
        Kit::Persistence::Record::Journal::IEntry::Marker_T latest;
        journalServer_.retrieveLatest( entry, latest );
        Kit::Persistence::Size_T numSlots  = journalServer_.maxIndex() + 1;
        Kit::Persistence::Size_T entrySize = entryRecord_.getSize();
        memset( m_garbage, 0xFF, sizeof( m_garbage ) );
        for ( unsigned i = 0; i < numEntries && entrySize <= sizeof( m_garbage ); i++ )
        {
            // See EntryRecord::getByEntryIndex(): entry index 'n' is stored at offset (n+1)*entrySize (wraps to zero)
            Kit::Persistence::Size_T entryIndex = ( latest.entryIndex + numSlots - i ) % numSlots;
            entriesFd_.write( ( ( entryIndex + 1 ) % numSlots ) * entrySize, m_garbage, entrySize );
        }
        return writeLastFrame( context, "corrupted" );
    }

    const char* getUsage() const noexcept override { return "corrupt <n>"; }

    const char* getHelp() const noexcept override { return nullptr; }

protected:
    uint8_t m_garbage[ENTRY_REGION_SIZE];
};

/** Test-only reader: when armed, resets the Journal right after the next read,
    i.e. simulates a reset while the Viewer is reading the Journal
 */
class ResettingReader : public Kit::Persistence::Record::Journal::IReader
{
public:
    using IEntry = Kit::Persistence::Record::Journal::IEntry;

    ResettingReader( IReader& reader, Kit::Persistence::Record::Journal::IReset& resetter ) noexcept
        : m_armed( false ), m_reader( reader ), m_resetter( resetter )
    {
    }

    bool retrieveLatest( Kit::Persistence::Record::IPayload& dst, IEntry::Marker_T& entryMarker ) noexcept override
    {
        return afterRead( m_reader.retrieveLatest( dst, entryMarker ) );
    }

    bool retrieveNext( uint64_t newerThanTimestamp, const IEntry::Marker_T beginHereMarker, Kit::Persistence::Record::IPayload& dst, IEntry::Marker_T& entryMarker ) noexcept override
    {
        return afterRead( m_reader.retrieveNext( newerThanTimestamp, beginHereMarker, dst, entryMarker ) );
    }

    bool retrievePrevious( uint64_t olderThanTimestamp, const IEntry::Marker_T beginHereMarker, Kit::Persistence::Record::IPayload& dst, IEntry::Marker_T& entryMarker ) noexcept override
    {
        return afterRead( m_reader.retrievePrevious( olderThanTimestamp, beginHereMarker, dst, entryMarker ) );
    }

    bool retrieveByEntryIndex( Kit::Persistence::Size_T entryIndex, Kit::Persistence::Record::IPayload& dst, IEntry::Marker_T& entryMarker ) noexcept override
    {
        return afterRead( m_reader.retrieveByEntryIndex( entryIndex, dst, entryMarker ) );
    }

    Kit::Persistence::Size_T maxIndex() const noexcept override { return m_reader.maxIndex(); }

public:
    bool m_armed;

protected:
    bool afterRead( bool result ) noexcept
    {
        if ( m_armed )
        {
            m_armed = false;
            m_resetter.logicalReset();
        }
        return result;
    }

    IReader&                                   m_reader;
    Kit::Persistence::Record::Journal::IReset& m_resetter;
};

static ResettingReader resettingReader_( journalServer_, journalServer_ );

/// Test-only command: arms the ResettingReader (used by the Viewer command)
class ArmResetCmd : public Kit::TShell::Command::Base
{
public:
    ArmResetCmd( Kit::Container::OrderedList<Kit::TShell::ICommand>& commandList ) noexcept
        : Base( commandList, "armreset", OPTION_KIT_TSHELL_SECURITY_DEFAULT_PERMISSIONS )
    {
    }

    Kit::TShell::Result_T execute( Kit::TShell::IContext& context, char* cmdString ) noexcept override
    {
        resettingReader_.m_armed = true;
        return writeLastFrame( context, "armed" );
    }

    const char* getUsage() const noexcept override { return "armreset"; }

    const char* getHelp() const noexcept override { return nullptr; }
};

}  // end anonymous namespace

static PersistenceShutdownHandler persistenceShutdownHandler_;


Kit::Container::OrderedList<Kit::TShell::ICommand> g_commandList( "ignore_static_constructor" );
static NoSecurity                                  securityPolicy_;
static Kit::Framing::StreamSource                  streamSrc_;
static Kit::Framing::StreamDestination             streamDst_;

static Processor tshell_( g_commandList,
                          streamSrc_,
                          streamDst_,
                          securityPolicy_,
                          Kit::System::PrivateLocks::tracingOutput() );

static StdioThread                             stdioThread_( tshell_ );
static Command::Bye                            byeCmd_( g_commandList );
static Command::Help                           helpCmd_( g_commandList );
static Command::Echo                           echoCmd_( g_commandList );
static Command::Trace                          traceCmd_( g_commandList );
static Command::Wait                           waitCmd_( g_commandList );
static Read                                    dmrCmd_( g_commandList, mpDatabase_ );
static Write                                   dmwCmd_( g_commandList, mpDatabase_ );
static Kit::Logging::Framework::TShell::Viewer viewerCmd_( g_commandList, appLogInfo_, resettingReader_ );
static Kit::Logging::Framework::TShell::Manage manageCmd_( g_commandList, appLogInfo_, journalServer_ );
static CorruptCmd                              corruptCmd_( g_commandList );
static ArmResetCmd                             armResetCmd_( g_commandList );

// All timestamps WILL BE ZERO.  This makes it possible to compare the actual output against a 'golden' expected output file for the test's Pass/Fail criteria.
uint64_t Kit::Time::getBootTime() noexcept
{
    return 0;
}
uint64_t Kit::System::ElapsedTime::millisecondsEx() noexcept
{
    return 0;
}
uint32_t Kit::System::ElapsedTime::milliseconds() noexcept
{
    return 0;
}


void shell_test( Kit::Io::IInput& infd, Kit::Io::IOutput& outfd )
{
    Kit::Io::File::System::remove( MEDIA_IDX_FILE_NAME );
    Kit::Io::File::System::remove( MEDIA_FILE_NAME );

    // Seed a few log entries before persistent storage is opened/started.
    KIT_LOGGING_LOG_SYSTEM( Kit::Logging::Pkg::ClassificationId::WARNING,
                            Kit::Logging::Pkg::SystemMsgId::SHUTDOWN,
                            "persisted entry ONE" );

    KIT_LOGGING_LOG_SYSTEM( Kit::Logging::Pkg::ClassificationId::EVENT,
                            Kit::Logging::Pkg::SystemMsgId::SHUTDOWN,
                            "persisted entry TWO" );
    KIT_LOGGING_LOG_DRIVER( Kit::Logging::Pkg::ClassificationId::INFO,
                            Kit::Logging::Pkg::DriverMsgId::STOP_ERR,
                            "persisted entry THREE" );
    KIT_LOGGING_LOG_DRIVER( Kit::Logging::Pkg::ClassificationId::WARNING,
                            Kit::Logging::Pkg::DriverMsgId::START_ERR,
                            "persisted entry FOUR" );

    // Bring up the persistence server used by the Viewer command.
    persistentThread_ = Kit::System::Thread::create( persistentEventQueue_, "LOG-PERSIST" );
    if ( persistentThread_ != nullptr )
    {
        journalServer_.open();
    }

    stdioThread_.launchTShell( infd, outfd );

    // Wait forever - the 'bye' command is responsible for exiting
    Kit::System::sleep( 0xFFFFFFFF );
}