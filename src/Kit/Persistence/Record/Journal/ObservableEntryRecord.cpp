/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "ObservableEntryRecord.h"

//------------------------------------------------------------------------------
namespace Kit {
namespace Persistence {
namespace Record {
namespace Journal {

ObservableEntryRecord::ObservableEntryRecord( Kit::Dm::Mp::Uint64& mpStartTimestamp,
                                              Kit::Dm::Mp::Uint64& mpLatestTimestamp,
                                              IChunk&              entryChunkHandler,
                                              Size_T               singleEntrySizeInBytes,
                                              IMedia&              entryMedia,
                                              IHead&               headRecord,
                                              Size_T               maxCorruptScan,
                                              Size_T               maxConsecutiveCorruptSkip ) noexcept
    : EntryRecord( entryChunkHandler, singleEntrySizeInBytes, entryMedia, headRecord, maxCorruptScan, maxConsecutiveCorruptSkip )
    , m_mpStartTimestamp( mpStartTimestamp )
    , m_mpLatestTimestamp( mpLatestTimestamp )
    , m_starting( false )
{
}

bool ObservableEntryRecord::start( Kit::EventQueue::IQueue& myEventQueue ) noexcept
{
    m_starting  = true;
    bool result = EntryRecord::start( myEventQueue );
    m_starting  = false;
    return result;
}

void ObservableEntryRecord::stop() noexcept
{
    if ( m_started )
    {
        m_mpStartTimestamp.setInvalid();
        m_mpLatestTimestamp.setInvalid();
    }
    EntryRecord::stop();
}

void ObservableEntryRecord::hookOnLatestTimestampUpdated( uint64_t newTimestampValue ) noexcept
{
    // The base class reports the starting timestamp from start()
    if ( m_starting )
    {
        m_mpStartTimestamp.write( newTimestampValue );
    }
    m_mpLatestTimestamp.write( newTimestampValue );
}

}  // end namespaces
}
}
}
//------------------------------------------------------------------------------
