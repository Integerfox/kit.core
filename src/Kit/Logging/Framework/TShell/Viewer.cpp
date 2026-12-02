/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Viewer.h"
#include "Kit/Logging/Framework/Formatter.h"
#include "Kit/Logging/Framework/types.h"
#include "Kit/Text/Tokenizer/TextBlock.h"
#include "Kit/Text/StringTo.h"
#include "Kit/Logging/Framework/IApplication.h"
#include "Kit/Logging/Framework/Logger.h"
#include "Kit/Logging/Pkg/ClassificationId.h"
#include "Kit/Logging/Pkg/Package.h"
#include <inttypes.h>

using namespace Kit::Logging::Framework;
using namespace Kit::Persistence::Record::Journal;
//------------------------------------------------------------------------------
namespace Kit {
namespace Logging {
namespace Framework {
namespace TShell {

namespace {

static Kit::TShell::Result_T displayClassificationInfo( IApplication&          appLogInfo,
                                                        Kit::TShell::IContext& context,
                                                        Kit::Text::IString&    outtext ) noexcept
{
    KitLoggingClassificationMask_T enabledMask = getClassificationEnabledMask();
    bool                           io          = true;
    for ( uint16_t classificationId = 0; classificationId <= UINT8_MAX && io; ++classificationId )
    {
        if ( !appLogInfo.isClassificationIdValid( static_cast<uint8_t>( classificationId ) ) )
        {
            continue;
        }
        const char*                    classificationText = appLogInfo.classificationIdToString( static_cast<uint8_t>( classificationId ) );
        KitLoggingClassificationMask_T classificationMask = classificationIdToMask( static_cast<uint8_t>( classificationId ) );
        outtext.format( "%3u  %-20s  %s",
                        classificationId,
                        classificationText,
                        ( enabledMask & classificationMask ) ? "ENABLED" : "" );
        io &= context.writeFrame( outtext );
    }

    if ( io )
    {
        outtext.format( "Classification Mask: 0x%08" PRIX32, static_cast<uint32_t>( enabledMask ) );
        io &= context.writeFrame( outtext );
    }
    return io ? Kit::TShell::Result_T::CMD_SUCCESS : Kit::TShell::Result_T::CMD_ERR_IO;
}

static Kit::TShell::Result_T displayPackageInfo( IApplication& appLogInfo, Kit::TShell::IContext& context, Kit::Text::IString& outtext ) noexcept
{
    KitLoggingPackageMask_T enabledMask = getPackageEnabledMask();
    bool                    io          = true;
    for ( uint16_t packageId = 0; packageId <= UINT8_MAX && io; ++packageId )
    {
        IPackage* pkgPtr = appLogInfo.getPackage( static_cast<uint8_t>( packageId ) );
        if ( pkgPtr == nullptr )
        {
            continue;
        }
        const char*             packageText = pkgPtr->packageIdString();
        KitLoggingPackageMask_T packageMask = packageIdToMask( static_cast<uint8_t>( packageId ) );
        outtext.format( "%3u  %-20s  %s",
                        packageId,
                        packageText,
                        ( enabledMask & packageMask ) ? "ENABLED" : "" );
        io &= context.writeFrame( outtext );
    }
    if ( io )
    {
        outtext.format( "Package Mask: 0x%08" PRIX32, static_cast<uint32_t>( enabledMask ) );
        io &= context.writeFrame( outtext );
    }

    return io ? Kit::TShell::Result_T::CMD_SUCCESS : Kit::TShell::Result_T::CMD_ERR_IO;
}

/// Result of searching for the newest readable entry
enum class ProbeResult_T
{
    eFOUND,             //!< A readable entry was found
    eNO_OLDER_ENTRIES,  //!< There are no entries older than the unreadable newest entry
    eLIMIT_REACHED,     //!< No readable entry within OPTION_KIT_LOGGING_FRAMEWORK_TSHELL_VIEWER_MAX_UNREADABLE_PROBES entries
    eJOURNAL_RESET,     //!< The Journal was reset during the search
};

/// Reports that the Journal was reset while its entries were being read (i.e. the entries read so far are stale)
static void reportJournalReset( Kit::TShell::IContext& context, Kit::Text::IString& outtext ) noexcept
{
    outtext.format( "The log was reset while being read." );
    context.writeFrame( outtext );
}

/** Searches - by entry index - for the newest readable entry that precedes the
    unreadable newest entry 'marker'.  At most
    OPTION_KIT_LOGGING_FRAMEWORK_TSHELL_VIEWER_MAX_UNREADABLE_PROBES entries
    are read (the search does not depend on the Journal's corrupt-entry skip limit).
    On success 'logEntry' and 'marker' are updated.  'numUnreadable' returns the
    number of unreadable entries that were skipped (excluding the newest entry).
    The search stops when the Journal's reset count no longer matches 'marker'.

    KNOWN LIMITATION: The search relies on the timestamp order to stop at the
    oldest entry, i.e. when the first entry after a Journal reset is unreadable
    AND failed adds have left a timestamp gap after it, an entry from before the
    reset can be returned (see the Kit::Persistence::Record::Journal README).
 */
static ProbeResult_T findNewestReadable( IReader& logReader, EntryData_T& logEntry, IEntry::Marker_T& marker, unsigned& numUnreadable ) noexcept
{
    Kit::Persistence::Size_T numSlots  = logReader.maxIndex() + 1;
    Kit::Persistence::Size_T maxProbes = OPTION_KIT_LOGGING_FRAMEWORK_TSHELL_VIEWER_MAX_UNREADABLE_PROBES;
    if ( maxProbes > numSlots - 1 )
    {
        maxProbes = numSlots - 1;
    }

    Kit::Persistence::Size_T entryIndex = marker.entryIndex;
    numUnreadable                       = 0;
    for ( Kit::Persistence::Size_T i = 0; i < maxProbes; i++ )
    {
        entryIndex = entryIndex == 0 ? numSlots - 1 : entryIndex - 1;
        IEntry::Marker_T probe;
        bool             found = logReader.retrieveByEntryIndex( entryIndex, logEntry, probe );
        if ( probe.resetCount != marker.resetCount )
        {
            return ProbeResult_T::eJOURNAL_RESET;
        }
        if ( found )
        {
            // An entry that is NOT older than the newest entry precedes the oldest entry (e.g. the Journal was reset)
            if ( probe.timestamp >= marker.timestamp )
            {
                return ProbeResult_T::eNO_OLDER_ENTRIES;
            }
            marker = probe;
            return ProbeResult_T::eFOUND;
        }
        numUnreadable++;
    }
    return ProbeResult_T::eLIMIT_REACHED;
}

}  // end anonymous namespace
// end anonymous namespace


///////////////////////////
Kit::TShell::Result_T Viewer::execute( Kit::TShell::IContext& context, char* cmdString ) noexcept
{
    Kit::Text::Tokenizer::TextBlock tokens( cmdString );
    Kit::Text::IString&             outtext = context.getOutputBuffer();
    unsigned                        numArgs = tokens.numParameters();

    // Default: Display ONLY the latest record
    size_t startNth = 0;
    size_t maxCount = 1;

    if ( numArgs == 2 )
    {
        //
        // Display Classification/Package Info
        //
        if ( tokens.getParameter( 1 )[0] == 'c' )
        {
            return displayClassificationInfo( m_appLogInfo, context, outtext );
        }
        else if ( tokens.getParameter( 1 )[0] == 'p' )
        {
            return displayPackageInfo( m_appLogInfo, context, outtext );
        }

        //
        // Parse: Display all/N Entries
        //

        // ALL
        const char* arg1 = tokens.getParameter( 1 );
        if ( arg1[0] == '*' )
        {
            maxCount = m_logReader.maxIndex() + 1;
        }
        else
        {
            // N entries
            if ( !Kit::Text::StringTo::unsignedInt( maxCount, arg1 ) || maxCount == 0 )
            {
                outtext.format( "Invalid argument: '%s'", arg1 );
                context.writeFrame( outtext );
                return Kit::TShell::Result_T::CMD_ERR_BAD_SYNTAX;
            }
        }
    }

    // Parse: Range of Entries
    else if ( numArgs == 3 )
    {
        const char* arg1 = tokens.getParameter( 1 );
        const char* arg2 = tokens.getParameter( 2 );

        if ( !Kit::Text::StringTo::unsignedInt( startNth, arg1 ) )
        {
            outtext.format( "Invalid argument: '%s'", arg1 );
            context.writeFrame( outtext );
            return Kit::TShell::Result_T::CMD_ERR_BAD_SYNTAX;
        }

        if ( arg2[0] == '*' )
        {
            maxCount = m_logReader.maxIndex() + 1;
        }
        else
        {
            if ( !Kit::Text::StringTo::unsignedInt( maxCount, arg2 ) || maxCount == 0 )
            {
                outtext.format( "Invalid argument: '%s'", arg2 );
                context.writeFrame( outtext );
                return Kit::TShell::Result_T::CMD_ERR_BAD_SYNTAX;
            }
        }
    }

    // Bad syntax: Too many arguments
    else if ( numArgs > 3 )
    {
        return Kit::TShell::Result_T::CMD_ERR_BAD_SYNTAX;
    }

    // Get the latest entry
    EntryData_T      logEntry;
    IEntry::Marker_T marker;
    if ( !m_logReader.retrieveLatest( logEntry, marker ) )
    {
        // A zero timestamp means there are no entries (or the Journal has not been started)
        if ( marker.timestamp == 0 )
        {
            bool io = context.writeFrame( "No log entries found" );
            return io ? Kit::TShell::Result_T::CMD_SUCCESS : Kit::TShell::Result_T::CMD_ERR_IO;
        }

        // The latest entry could not be read: report it, and start with the newest readable entry.  NOTE: Unreadable
        // entries are NOT counted as entries, i.e. <skip> and <max> apply to the readable entries
        uint64_t      latestTimestamp = marker.timestamp;
        unsigned      numUnreadable   = 0;
        ProbeResult_T result          = findNewestReadable( m_logReader, logEntry, marker, numUnreadable );
        if ( result == ProbeResult_T::eJOURNAL_RESET )
        {
            reportJournalReset( context, outtext );
            return Kit::TShell::Result_T::CMD_ERR_CMD_FAILED;
        }
        if ( numUnreadable == 0 )
        {
            outtext.format( "Latest entry [%" PRIX64 "] could not be read.", latestTimestamp );
        }
        else
        {
            outtext.format( "Latest entry [%" PRIX64 "] and the %u entries before it could not be read.", latestTimestamp, numUnreadable );
        }
        if ( !context.writeFrame( outtext ) )
        {
            return Kit::TShell::Result_T::CMD_ERR_IO;
        }

        if ( result == ProbeResult_T::eNO_OLDER_ENTRIES )
        {
            return writeLastFrame( context, "log entries found = 0." );
        }
        if ( result == ProbeResult_T::eLIMIT_REACHED )
        {
            outtext.format( "No readable entry found (searched %u entries).", numUnreadable );
            context.writeFrame( outtext );
            return Kit::TShell::Result_T::CMD_ERR_CMD_FAILED;
        }
    }

    // A reset of the Journal - while its entries are being read - invalidates the markers (i.e. the walk could return
    // entries from before the reset, or mix entries from before and after the reset)
    const uint32_t resetCount = marker.resetCount;

    // Skip over entries to display WHEN not starting with the latest.  NOTE: There is nothing to display when ANY skip
    // fails - including the last one (the entry before the oldest entry does not exist)
    for ( size_t i = 0; i < startNth; ++i )
    {
        Kit::Persistence::Record::Journal::IEntry::Marker_T previousMarker;
        bool                                                found = m_logReader.retrievePrevious( marker.timestamp, marker, logEntry, previousMarker );
        if ( previousMarker.resetCount != resetCount )
        {
            reportJournalReset( context, outtext );
            return Kit::TShell::Result_T::CMD_ERR_CMD_FAILED;
        }
        if ( !found )
        {
            outtext.format( "Unable to skip %" PRIu32 " log entries (only found %" PRIu32 " entries.).",
                            static_cast<uint32_t>( startNth ),
                            static_cast<uint32_t>( i + 1 ) );
            context.writeFrame( outtext );
            return Kit::TShell::Result_T::CMD_ERR_CMD_FAILED;
        }
        marker = previousMarker;
    }

    // Display the requested number of entries
    bool   io               = true;
    bool   journalReset     = false;
    size_t entriesDisplayed = 0;
    for ( size_t i = 0; i < maxCount && io; ++i )
    {
        // Display the found log entry
        if ( !Formatter::toString( m_appLogInfo, logEntry, outtext, marker.timestamp ) )
        {
            outtext.format( "Failed to format log entry (%" PRIu64 ").", marker.timestamp );
            context.writeFrame( outtext );
            return Kit::TShell::Result_T::CMD_ERR_CMD_FAILED;
        }
        io &= context.writeFrame( outtext );
        ++entriesDisplayed;

        // Get the next older entry - NOT after the last requested entry (it would read at least one more entry)
        if ( i + 1 >= maxCount )
        {
            break;
        }
        Kit::Persistence::Record::Journal::IEntry::Marker_T previousMarker;
        bool                                                found = m_logReader.retrievePrevious( marker.timestamp, marker, logEntry, previousMarker );
        if ( previousMarker.resetCount != resetCount )
        {
            journalReset = true;
            break;
        }
        if ( !found )
        {
            break;
        }
        marker = previousMarker;
    }

    // Summary of how many entries were displayed
    if ( journalReset )
    {
        reportJournalReset( context, outtext );
    }
    outtext.format( "log entries found = %zu.", entriesDisplayed );
    io &= context.writeFrame( outtext );
    if ( !io )
    {
        return Kit::TShell::Result_T::CMD_ERR_IO;
    }
    return journalReset ? Kit::TShell::Result_T::CMD_ERR_CMD_FAILED : Kit::TShell::Result_T::CMD_SUCCESS;
}

}  // end namespace
}
}
}
//------------------------------------------------------------------------------