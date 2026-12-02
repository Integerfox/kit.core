#ifndef KIT_PERSISTENCE_RECORD_JOURNAL_OBSERVABLEENTRYRECORD_H
#define KIT_PERSISTENCE_RECORD_JOURNAL_OBSERVABLEENTRYRECORD_H
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/Persistence/Record/Journal/EntryRecord.h"
#include "Kit/Dm/Mp/Uint64.h"

///
namespace Kit {
///
namespace Persistence {
///
namespace Record {
///
namespace Journal {

/** This concrete class extends the EntryRecord class to publish the Record's
    timestamps via Model Points, i.e. it allows other threads to monitor the
    Journal without polling the Journal Server.

    - 'mpStartTimestamp' is the timestamp of the latest entry when the Record
       was started, i.e. every entry with a larger timestamp was added after
       the Record was started (typically: during the current boot cycle).  It
       is updated once per start().

    - 'mpLatestTimestamp' is the timestamp of the latest entry stored.  It is
       updated when the Record is started, each time an entry is successfully
       added, and when the head is reset (the timestamp is reset to zero).  A
       change notification therefore means that a new entry can be read from
       the Journal.  Note: 'mpStartTimestamp' is updated BEFORE
       'mpLatestTimestamp' when the Record is started.

    A timestamp value of zero means there are no entries.  Both Model Points
    are invalid while the Record is stopped.

    NOTE: The Model Points are written from the Journal Server's thread.
 */
class ObservableEntryRecord : public EntryRecord
{
public:
    /// Constructor.  See EntryRecord for the other arguments
    ObservableEntryRecord( Kit::Dm::Mp::Uint64& mpStartTimestamp,
                           Kit::Dm::Mp::Uint64& mpLatestTimestamp,
                           IChunk&              entryChunkHandler,
                           Size_T               singleEntrySizeInBytes,
                           IMedia&              entryMedia,
                           IHead&               headRecord,
                           Size_T               maxCorruptScan            = OPTION_KIT_PERSISTENCE_JOURNAL_ENTRY_RECORD_MAX_CORRUPT_SCAN,
                           Size_T               maxConsecutiveCorruptSkip = OPTION_KIT_PERSISTENCE_JOURNAL_ENTRY_RECORD_MAX_CONSECUTIVE_CORRUPT_SKIP ) noexcept;

public:
    /// See Kit::Persistence::Record::IRecord
    bool start( Kit::EventQueue::IQueue& myEventQueue ) noexcept override;

    /// See Kit::Persistence::Record::IRecord
    void stop() noexcept override;

protected:
    /// See Kit::Persistence::Record::Journal::EntryRecord
    void hookOnLatestTimestampUpdated( uint64_t newTimestampValue ) noexcept override;

protected:
    /// Timestamp of the latest entry when the Record was started
    Kit::Dm::Mp::Uint64& m_mpStartTimestamp;

    /// Timestamp of the latest entry
    Kit::Dm::Mp::Uint64& m_mpLatestTimestamp;

    /// True while the Record is being started
    bool m_starting;
};


}  // end namespaces
}
}
}
#endif  // end header latch
