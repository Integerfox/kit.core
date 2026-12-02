#ifndef KIT_PERSISTENCE_RECORD_JOURNAL_IENTRY_H
#define KIT_PERSISTENCE_RECORD_JOURNAL_IENTRY_H
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/Persistence/Record/IDataRecord.h"

///
namespace Kit {
///
namespace Persistence {
///
namespace Record {
///
namespace Journal {

/** This abstract class defines interface for managing 'entries' from a
    a collection of entries (i.e. read an entry from a Journal EntryRecord).

    See the README.md file for more details about "Journal Records".

    NOTE: This interface/class is NOT THREAD SAFE and should only be 'used' from
          the Record Server's thread.
*/
class IEntry : public Kit::Persistence::Record::IDataRecord
{
public:
    /** This structure define an 'marker' that identifies an entry's location
        in persistent media.
     */
    struct Marker_T
    {
        uint64_t timestamp;    //!< The timestamp value for the entry (Note: this is free-running counter, i.e. is NOT elapsed based)
        Size_T   mediaOffset;  //!< Offset, within the IMedia storage to the start of the Entry
        Size_T   entryIndex;   //!< The entry's 'entry index', i.e. the index to use with getByEntryIndex()

        /** The number of times the Journal has been reset (see resetHead()) when
            the marker was reported.  The timestamps restart at one after a
            reset, i.e. a timestamp identifies an entry ONLY together with its
            reset count.  The reset count is NOT persistently stored, i.e. it
            starts at zero each time the Journal is constructed (typically:
            each boot cycle).  NOTE: The getXxx() methods ALWAYS set the reset
            count - EVEN when they fail.
         */
        uint32_t resetCount;

        /// Constructor
        Marker_T()
            : timestamp( 0 )
            , mediaOffset( 0 )
            , entryIndex( 0 )
            , resetCount( 0 )
        {
        }
    };

public:
    /** This method reads/retrieves the latest entry (from the list of Journal
        Entries) stored in the persistent media.  The method is synchronous in
        that the method does not return until the entry has been 'read' from
        the persistent media.

        Returns true if the latest entry is valid and has been read into 'dst';
        else false is returned, i.e. there are NO entries stored, or the latest
        entry could not be read.

        NOTE: Once the Journal has been started, 'entryMarker' is ALWAYS
              updated with the latest entry's marker - EVEN when the entry
              could not be read (the marker is known without reading the
              entry).  When there are no entries stored, the marker's
              timestamp is zero.  While the Journal is NOT started (i.e. before
              start() or after stop()), ONLY the marker's reset count is
              updated, i.e. its timestamp, media offset, and entry index are
              NOT changed.

        NOTE: 'dst' is ALWAYS updated EVEN if no entry was 'found', basically 'dst'
              is used as a work buffer when traversing the list.
     */
    virtual bool getLatest( IPayload& dst, Marker_T& entryMarker ) noexcept = 0;

public:
    /** This method walks the list of entries - starting after the
        'beginHereMarker' - and returns the next newer entry as specified by
        the 'newerThan' value.  The method is synchronous in that the
        method does not return until the entry has been 'read' from the persistent
        media.

        Returns true if the 'next' entry was found and has been read into 'dst';
        else false is returned.

        NOTE: 'dst' is ALWAYS updated EVEN if no entry was 'found', basically 'dst'
              is used as a work buffer when traversing the list.

        NOTE: The traversal stops at the latest entry, i.e. it does NOT walk
              the entire Journal: its duration is bounded by the number of
              entries between 'beginHereMarker' and the latest entry.

        NOTE: 'entryMarker' is only updated when an entry is found (except its
              reset count, which is always updated), i.e. on failure it is NOT
              changed.

     */
    virtual bool getNext( uint64_t       newerThanTimestamp,
                          const Marker_T beginHereMarker,
                          IPayload&      dst,
                          Marker_T&      entryMarker ) noexcept = 0;

    /** This method is similar to getNext(), except that it returns the next
        oldest entry.

        NOTE: The traversal stops when it passes the oldest entry, i.e. when the
              timestamps of the entries stop decreasing (the slot before the
              oldest entry holds the newest entry, or an entry from before a
              reset): it does NOT walk the entire Journal.  A 'beginHereMarker'
              with a timestamp of zero has no starting timestamp, i.e. the
              order is checked from the first entry that is read.

        KNOWN LIMITATION: When the first entry after a reset is corrupt AND
              failed adds have left a timestamp gap after it, skipping the
              corrupt entry can return an entry from before the reset (see the
              Journal README).
     */
    virtual bool getPrevious( uint64_t       olderThanTimestamp,
                              const Marker_T beginHereMarker,
                              IPayload&      dst,
                              Marker_T&      entryMarker ) noexcept = 0;

public:
    /** This method can be used to read an entry by its 'entry index'.  The
        entry index is a zero based index.

        Returns true if the entry at 'entryIndex' is a valid entry; else false
        is returned. Note: if 'entryIndex' is out of range, false is returned.

        NOTE: 'dst' is ALWAYS updated EVEN if no valid entry was 'found',
              basically 'dst' is used as a work buffer when traversing the list.
     */
    virtual bool getByEntryIndex( Size_T    entryIndex,
                                  IPayload& dst,
                                  Marker_T& entryMarker ) noexcept = 0;


    /** This method returns the maximum allowed 'entryIndex' when calling
        getByEntryIndex().
     */
    virtual Size_T getMaxIndex() const noexcept = 0;

public:
    /** This method appends an entry to the list of Journal Entries.  The method
        is synchronous in that the method does not return until the entry has
        been 'written' the persistent media.

        Returns true on success; else if an error occurred (e.g. IO error while
        writing) false is returned.

        NOTE: Each call consumes the next timestamp value - EVEN when the add
              fails.  This means the timestamps of the stored entries are
              consecutive, except that a failed add leaves a gap, i.e. a reader
              can detect - and count - the entries that were lost.  The
              exception is a failed add while there are NO stored entries (e.g.
              after resetHead()): it does NOT consume a timestamp, i.e. the
              first stored entry always has a timestamp of one (which is what
              distinguishes it from the entries left over from before a reset).
              The consumed values are not persistently stored, i.e. after a
              restart the timestamps continue from the latest stored entry.
     */
    virtual bool addEntry( const IPayload& src ) noexcept = 0;

public:
    /** This method resets the head pointer and the timestamp to zero.  It is
         essentially a logical erase of the entries.  The method returns true if
         the reset was successful; else false is returned when an error occurred.

         NOTE: With respect to 'make room' for more entries, there is no actual
               need to either logical or physical the entries, since the the
               design always guarantees that the latest N entries are persistently
               stored.

         NOTE: A successful reset increments the reset count (see
               Marker_T::resetCount), i.e. a reader can detect the reset -
               even after new entries have reused the timestamps.
     */
    virtual bool resetHead() noexcept = 0;
};


}  // end namespaces
}
}
}
#endif  // end header latch
