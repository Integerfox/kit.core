#ifndef KIT_TESTING_SUPPORT_HELPERS_H_
#define KIT_TESTING_SUPPORT_HELPERS_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file

    This file defines helper functions/interface for writing unit tests
 */

#include "kit_config.h"
#include "Kit/System/Api.h"
#include "Kit/System/Thread.h"
#include "Kit/System/EventLoop.h"
#include "Kit/System/Trace.h"
#include "Kit/System/ElapsedTime.h"
#include "Kit/System/Mutex.h"
#include "Kit/System/Semaphore.h"
#include "Kit/System/IEventFlag.h"
#include "Kit/Dm/IModelPoint.h"
#include "Kit/EventQueue/Server.h"
#include "Kit/Itc/OpenCloseSync.h"
#include "Kit/Io/IInput.h"

/// Trace section used by the helper functions
#ifndef OPTION_KIT_TESTING_HELPERS_TRACE_SECT
#define OPTION_KIT_TESTING_HELPERS_TRACE_SECT "_0test"
#endif

/*----------------------------------------------------------------------------*/
/** This function performs a blocking wait by polling a caller-supplied
    predicate, i.e,. generic wait-for-condition method. The method returns true
    as soon as the predicate returns true;
    else it polls every 'waitDelayMs' until the predicate is true or 'maxWaitMs'
    elapses, in which case it returns false.

    Example usage (C++11 lambda):
    \code

    // Wait (up to 2 seconds) for the driver to consume the outbound buffer.
    // The initial 50msec delay gives the driver's thread time to start
    REQUIRE( waitForCondition( [&driver] { return driver.getTxCount() >= 10; }, 50, 2000 ) );

    // Capture-by-value works as well, e.g. polling a free function
    bool result = waitForCondition( [] { return isSystemReady(); }, 0 );
    REQUIRE( result );

    \endcode
 */
template <typename PREDICATE>
inline bool waitForCondition( PREDICATE predicate, unsigned long minWait, unsigned long maxWaitMs = 10000, unsigned long waitDelayMs = 10 )
{
    Kit::System::sleep( minWait );
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();

    for ( ;; )
    {
        if ( predicate() )
        {
            return true;
        }
        if ( Kit::System::ElapsedTime::expiredMilliseconds( startTime, static_cast<uint32_t>( maxWaitMs ) ) )
        {
            break;
        }

        Kit::System::sleep( waitDelayMs );
    }
    return false;
}

/*----------------------------------------------------------------------------*/
/** This function performs a blocking wait by monitoring a Model Point for
    a specific value.  The method waits a specified amount of time BEFORE
    checking for the expected value. The method returns true if the specified
    MP's values matches the expected value; else the method will eventually time
    out and return false.
 */
template <class MPTYPE, class VALTYPE>
bool minWaitOnModelPoint( MPTYPE& src, VALTYPE expectedVal, unsigned long minWait, VALTYPE* lastVal = nullptr, unsigned long maxWaitMs = 10000, unsigned long waitDelayMs = 10 )
{
    Kit::System::sleep( minWait );
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();

    VALTYPE val;
    bool    valid = src.read( val );
    for ( ;; )
    {
        if ( valid && val == expectedVal )
        {
            // Return the last read value
            if ( lastVal )
            {
                *lastVal = val;
            }
            return true;
        }
        if ( Kit::System::ElapsedTime::expiredMilliseconds( startTime, static_cast<uint32_t>( maxWaitMs ) ) )
        {
            break;
        }

        Kit::System::sleep( waitDelayMs );
        valid = src.read( val );
    }

    // Return the last read value
    if ( lastVal )
    {
        *lastVal = val;
    }
    return false;
};

/** This function is the same minWaitOnModelPoint() above, expect that it
    expected VALTYPE to be BETTER_NUM
 */
template <class MPTYPE, class VALTYPE>
bool minWaitOnEnumModelPoint( MPTYPE& src, VALTYPE expectedVal, unsigned long minWait, VALTYPE* lastVal = nullptr, unsigned long maxWaitMs = 10000, unsigned long waitDelayMs = 10 )
{
    Kit::System::sleep( minWait );
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();

    VALTYPE val   = VALTYPE::_from_integral_unchecked( 0 );
    bool    valid = src.read( val );
    for ( ;; )
    {
        if ( valid && val == expectedVal )
        {
            // Return the last read value
            if ( lastVal )
            {
                *lastVal = val;
            }
            return true;
        }
        if ( Kit::System::ElapsedTime::expiredMilliseconds( startTime, static_cast<uint32_t>( maxWaitMs ) ) )
        {
            break;
        }

        Kit::System::sleep( waitDelayMs );
        valid = src.read( val );
    }

    // Return the last read value
    if ( lastVal )
    {
        *lastVal = val;
    }
    return false;
};

/** This method is similar to minWaitOnModelPoint<>(), except that it waits on
    valid/invalid state of the MP
 */
template <class MPTYPE>
bool minWaitOnModelPointValidState( MPTYPE& src, bool expectedValidState, unsigned long minWait, int8_t* lastVal = nullptr, unsigned long maxWaitMs = 10000, unsigned long waitDelayMs = 10 )
{
    Kit::System::sleep( minWait );
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();

    bool state = !src.isNotValid();
    for ( ;; )
    {
        if ( state == expectedValidState )
        {
            // Return the last read state
            if ( lastVal )
            {
                *lastVal = state;
            }
            return true;
        }
        if ( Kit::System::ElapsedTime::expiredMilliseconds( startTime, static_cast<uint32_t>( maxWaitMs ) ) )
        {
            break;
        }

        Kit::System::sleep( waitDelayMs );
        state = !src.isNotValid();
    }

    // Return the last read value
    if ( lastVal )
    {
        *lastVal = state;
    }
    return false;
};

/** This method is similar to minWaitOnModelPoint<>(), except that it waits for
    a change in the MP's sequence number
 */
template <class MPTYPE>
bool minWaitOnModelPointSeqNumChange( MPTYPE& src, uint16_t currentSeqNum, unsigned long minWait, uint16_t* newSeqNum = nullptr, unsigned long maxWaitMs = 10000, unsigned long waitDelayMs = 10 )
{
    Kit::System::sleep( minWait );
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();

    uint16_t seqNum = src.getSequenceNumber();
    for ( ;; )
    {
        if ( seqNum != currentSeqNum )
        {
            // Return the new sequence number
            if ( newSeqNum )
            {
                *newSeqNum = seqNum;
            }
            return true;
        }
        if ( Kit::System::ElapsedTime::expiredMilliseconds( startTime, static_cast<uint32_t>( maxWaitMs ) ) )
        {
            break;
        }

        Kit::System::sleep( waitDelayMs );
        seqNum = src.getSequenceNumber();
    }

    // Return the last read value
    if ( newSeqNum )
    {
        *newSeqNum = seqNum;
    }
    return false;
};

/// This method busy waits till the specified thread is active/running. Returns false if TIMED-OUT
inline bool waitThreadActive( Kit::System::Thread* threadPtr, uint32_t maxWaitMs = 1000, uint32_t waitDelayMs = 10 )
{
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();
    while ( !Kit::System::Thread::isActiveThread( threadPtr ) && !Kit::System::ElapsedTime::expiredMilliseconds( startTime, maxWaitMs ) )
    {
        Kit::System::sleep( waitDelayMs );
    }
    return Kit::System::Thread::isActiveThread( threadPtr );
};

/// This method busy waits till the specified thread is NOT active/running. Returns false if TIMED-OUT
inline bool waitThreadInactive( Kit::System::Thread* threadPtr, uint32_t maxWaitMs = 1000, uint32_t waitDelayMs = 10 )
{
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();
    while ( Kit::System::Thread::isActiveThread( threadPtr ) && !Kit::System::ElapsedTime::expiredMilliseconds( startTime, maxWaitMs ) )
    {
        Kit::System::sleep( waitDelayMs );
    }
    return !Kit::System::Thread::isActiveThread( threadPtr );
};

/*----------------------------------------------------------------------------*/
/** This function tears down a thread whose runnable object is an Event Loop
    (e.g. a Kit::EventQueue::Server). It requests the Event Loop to stop, waits
    up to 'maxWaitMs' milliseconds for the thread to terminate (i.e. the Event
    Loop's entry() method has returned), and then destroys the thread.

    The method returns true if the thread stopped within 'maxWaitMs'; else
    false is returned and the thread is NOT destroyed (there is no portable, safe
    way to terminate a running thread).  The caller must fail the test, e.g.
    REQUIRE( tearDownThread( ... ) ).

    NOTE: The thread MUST have started executing before this method is called
          (e.g. the test has completed at least one synchronous call to the
          Event Loop, or see waitThreadActive()), otherwise a not-yet-started
          thread is indistinguishable from a stopped one.
 */
inline bool tearDownThread( Kit::System::Thread& thread, Kit::System::EventLoop& eventLoop, unsigned long maxWaitMs = 5000 )
{
    eventLoop.pleaseStop();

    if ( !waitThreadInactive( &thread, static_cast<uint32_t>( maxWaitMs ) ) )
    {
        KIT_SYSTEM_TRACE_MSG( OPTION_KIT_TESTING_HELPERS_TRACE_SECT, "tearDownThread(): thread '%s' did not stop within %lu ms", thread.getName(), maxWaitMs );
        return false;
    }
    Kit::System::Thread::destroy( thread );
    return true;
}

/** This class is a EventQueue Server that signals the provided semaphore when
    it begins execution.  This is helpful when you need synchronize your test
    with the EventQueue Server thread actually running

    The class also supports 'Pausing' the EventQueue Server (see freeze() and thaw()
    methods).  When the server is paused the thread essentially stops executing -
    providing a pseudo thread safe mechanism for the test manager to operate on
    objects/data/methods that execute in the paused thread.
 */
class TestEventQueueServer : public Kit::EventQueue::Server
{
public:
    /// Constructor
    TestEventQueueServer( Kit::System::Semaphore&                         signalToNotify,
                          uint32_t                                        timeOutPeriodInMsec = OPTION_KIT_SYSTEM_EVENT_LOOP_TIMEOUT_PERIOD,
                          Kit::Container::SList<Kit::System::IEventFlag>* eventFlagsList      = nullptr,
                          Kit::System::IWatchedEventLoop*                 watchdog            = nullptr )
        : Kit::EventQueue::Server( timeOutPeriodInMsec, eventFlagsList, watchdog )
        , m_sema( signalToNotify )
    {
    }

public:
    /// See Kit::System::IRunnable
    void entry() noexcept override
    {
        m_sema.signal();
        Kit::EventQueue::Server::entry();
    }


public:
    /// See Kit::EventQueue::Server
    void serverProcessEvents() noexcept override
    {
        if ( m_frozen )
        {
            // Wait to be signaled to resume the thread (i.e. thaw the thread)
            m_semaPauseTread.wait();
            m_frozen = false;

            // Signal that I have resumed and processed events
            m_sema.signal();
            return;
        }

        // Call the base class to process events as normal
        Kit::EventQueue::Server::serverProcessEvents();
    }

    /// This method freezes/Pauses the Mailbox
    void freeze()
    {
        m_frozen = true;
        this->signal();  // Wake up the thread so that it can process the frozen state
    }

    /** This method resumes/unfreezes the Mailbox. The method does NOT return
        until the Server has resumed
     */
    void thaw()
    {
        // Signal the paused thread to wake up and then wait for it to actually wake up
        m_semaPauseTread.signal();
        m_sema.wait();
    }

public:
    /// Semaphore to signal when I run
    Kit::System::Semaphore& m_sema;

    /// Semaphore used to pause the Mailbox
    Kit::System::Semaphore m_semaPauseTread;

    /// Freeze state
    volatile bool m_frozen;
};


/** This class is used to 'convert' the synchronous ITC semantics of open/close
    requests to asynchronous.  The initial use case is when using Simulate
    time and the thread calling the open/close is also the thread that is
    responsible for advancing simulated time.  There use case is essentially
    a dead-lock scenario. By changing the open/close semantics to asynchronous
    the dead-lock is avoid (albeit polling and an extra thread is required).
 */
class AsyncOpenClose : public Kit::System::IRunnable
{
public:
    /// Synchronize open/close calls
    Kit::System::Semaphore m_sema;

    /// Synchronize the thread is ready (for an open call)
    Kit::System::Semaphore m_semaReady;

    /// Critical section for flags
    Kit::System::Mutex m_lock;

    /// The instance to be opened/closed
    Kit::Itc::OpenCloseSync& m_target;

    /// Optional open argument
    void* m_openArgs;

    /// Open/close state
    volatile bool m_opened;

    /// Option to exit the runnable object/thread when closeSubject() is called
    volatile bool m_exitOnClose;

public:
    /// Constructor
    AsyncOpenClose( Kit::Itc::OpenCloseSync& target )
        : m_target( target )
        , m_openArgs( nullptr )
        , m_opened( false )
        , m_exitOnClose( true )
    {
    }

public:
    /// Used to invoke the open() request using asynchronous semantics (with respect to the caller)
    void openSubject( void* args = nullptr )
    {
        m_semaReady.wait();
        m_openArgs = args;
        m_sema.signal();
    }

    /// Used to invoke the close() request using asynchronous semantics (with respect to the caller)
    void closeSubject( bool exitThreadOnClose = false )
    {
        m_exitOnClose = exitThreadOnClose;
        m_sema.signal();
    }

    /// Test executive calls this method to get the status of open/close class
    bool isOpened()
    {
        Kit::System::Mutex::ScopeLock criticalSection( m_lock );
        return m_opened;
    }

protected:
    /// See Kit::System::IRunnable
    void entry() noexcept override
    {
        for ( ;; )
        {
            m_semaReady.signal();
            m_sema.wait();
            m_target.open( m_openArgs );
            setState( true );
            m_sema.wait();
            m_target.close();
            setState( false );
            if ( m_exitOnClose )
            {
                break;
            }
        }
    }

    /// Helper method
    inline void setState( bool opened )
    {
        Kit::System::Mutex::ScopeLock criticalSection( m_lock );
        m_opened = opened;
    }
};

/*----------------------------------------------------------------------------*/
/** This function performs a blocking wait by monitoring an input stream for
    available data. The method waits a specified amount of time BEFORE
    checking for available data. The method returns true if there is data
    available; else the method will eventually time out and return false.
 */
inline bool minWaitOnStreamData( Kit::Io::IInput& stream, unsigned long minWait = 10, unsigned long maxWaitMs = 10000, unsigned long waitDelayMs = 10 )
{
    Kit::System::sleep( minWait );
    uint32_t startTime = Kit::System::ElapsedTime::milliseconds();

    bool avail = stream.available();
    while ( !avail && !Kit::System::ElapsedTime::expiredMilliseconds( startTime, static_cast<uint32_t>( maxWaitMs ) ) )
    {
        Kit::System::sleep( waitDelayMs );
        avail = stream.available();
    }
    return avail;
};


#ifdef USE_KIT_SYSTEM_SIM_TICK
#include "Kit/System/SimTick.h"

/** This is a convenience method that for the 'test executive' to advance simulated
    time AND poll the status of the asynchronous open call.

    Returns the number of ticks advanced
 */
static inline size_t simAdvanceTillOpened( AsyncOpenClose& openerCloser, size_t advanceStep = 1 )
{
    size_t ticks = 0;
    while ( openerCloser.isOpened() == false )
    {
        ticks += advanceStep;
        Kit::System::SimTick::advance( advanceStep );
        Kit::System::Api::sleepInRealTime( 10 );
    }

    return ticks;
}

/** This is a convenience method that for the 'test executive' to advance simulated
    time AND poll the status of the asynchronous close call.

    Returns the number of ticks advanced
 */
static inline size_t simAdvanceTillClosed( AsyncOpenClose& openerCloser, size_t advanceStep = 1 )
{
    size_t ticks = 0;
    while ( openerCloser.isOpened() == true )
    {
        ticks += advanceStep;
        Kit::System::SimTick::advance( advanceStep );
        Kit::System::Api::sleepInRealTime( 10 );
    }

    return ticks;
}
#endif

#endif  // end header latch
