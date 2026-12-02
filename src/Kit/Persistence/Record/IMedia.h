#ifndef KIT_PERSISTENCE_RECORD_IMEDIA_H
#define KIT_PERSISTENCE_RECORD_IMEDIA_H
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/EventQueue/IQueue.h"
#include "Kit/Persistence/Types.h"


///
namespace Kit {
///
namespace Persistence {
///
namespace Record {

/** This abstract class defines the operations that can be performed on a
    persistent media.  The application is responsible for managing the
    physical storage provided by each concrete IMedia instance.

    There is a one-to-one relationship between IChunk and IMedia instances.

    Transfer errors:
        The IMedia instance (i.e. the concrete media and/or its driver) is
        responsible for managing TRANSFER errors - errors that the driver can
        detect while moving the data to/from the physical media, e.g. a bus
        error, a timeout, or a NAK.  When the media/driver can recover from a
        transient transfer error (e.g. noise on a serial bus), the instance
        is REQUIRED to perform bounded, immediate retries BEFORE reporting the
        failure.  The bound is media/driver specific, but MUST keep the call's
        worst-case duration short (the calls are synchronous and execute in the
        Record Server's thread).  Media that has no transient failure modes
        (e.g. a file system) does not need to retry.

        A failure reported by write() or read() is therefore treated as final
        by the layers above IMedia, i.e. they do NOT retry the transfer.

        Logging transfer failures: a media/driver that logs its transfer
        failures MUST log edges only (e.g. the first failure after a
        successful transfer), or rate limit the log entries - it MUST NOT log
        every failed transfer.  The media can hold the application's
        persistent log, and log readers react to each new entry: when reads
        fail but writes succeed, a log entry per failed read creates a
        feedback loop (failed read -->new log entry -->read -->...).

        The IMedia layer can NOT detect data that is corrupted without a
        transfer error, e.g. a bit flipped by noise while the transfer
        reported success.  Detecting - and re-reading - corrupted data is
        done by the IChunk layer (see Kit::Persistence::Record::IChunk).
 */
class IMedia
{
public:
    /** This method is used to start/initialize the IMedia instance.  It is typically
        only called once at the startup of the application.  However, start()
        can be called after a previous call to the stop() method.

        This method is called when the corresponding IChunk instance is 'started'

        The 'myEventQueue' is a reference to the Record Server's Event Queue,
        i.e. the event loop for the thread that the Record Server executes in.
        Example usage of 'myEventQueue' is if the IMedia needs/uses a software
        timer.

        The method returns true on success; else false is returned when an error
        occurred during the start.
     */
    virtual bool start( Kit::EventQueue::IQueue& myEventQueue ) noexcept = 0;

    /** This method is used to stop/shutdown the IMedia instance.  It is typically only
        called once during an orderly shutdown of the application. However,
        start() can be called after a previous call to the stop() method.
     */
    virtual void stop() noexcept = 0;


public:
    /** This method writes 'srcLen' bytes to the media at the specified offset.

        The method return true of the write operation was successful, else false
        is returned.  A transient transfer error is retried before false is
        returned (see the class description).
     */
    virtual bool write( Size_T      offset,
                        const void* srcData,
                        Size_T      srcLen ) noexcept = 0;

    /** This method reads 'bytesToRead' bytes from the media at the specified
        offset. The 'dstBuffer' is REQUIRED to be at least 'bytesToRead' bytes
        in size.

        The method returns 'bytesToRead' on success. KIT_PERSISTENCE_SIZE_MAX
        is returned when an error occurred, which INCLUDES a request that
        extends past getMaxSize() (i.e. there are no partial reads).  A
        transient transfer error is retried before KIT_PERSISTENCE_SIZE_MAX is
        returned (see the class description).
     */
    virtual Size_T read( Size_T offset,
                         void*  dstBuffer,
                         Size_T bytesToRead ) noexcept = 0;


public:
    /// Returns the maximum amount of storage, in bytes, the IMedia instance supports
    virtual Size_T getMaxSize() const noexcept = 0;


public:
    /// Virtual destructor
    virtual ~IMedia() = default;
};

}  // end namespaces
}
}
#endif  // end header latch
