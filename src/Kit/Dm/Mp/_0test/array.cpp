/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "Kit/System/_testsupport/ShutdownUnitTesting.h"
#include "catch2/catch_test_macros.hpp"
#include "Kit/Text/FString.h"
#include "Kit/Dm/ModelDatabase.h"
#include "Kit/Dm/Mp/NumericArray.h"
#include "common.h"
#include "Kit/_support/testing/ManualEventQueue.h"
#include <string.h>
#include <sys/types.h>

#define STRCMP( s1, s2 )   ( strcmp( s1, s2 ) == 0 )
#define MAX_STR_LENG       1024
#define SECT_              "_0test"


#define MY_ARRAY_SIZE      10

#define INITIAL_VALUE      initValuArray_

#define STREAM_BUFFER_SIZE 1024

static uint8_t initValuArray_[MY_ARRAY_SIZE] = { 10, 9, 8, 7, 6, 5, 4, 3, 2, 1 };
static uint8_t otherValue_[MY_ARRAY_SIZE]    = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };

using namespace Kit::Dm;
using namespace Kit::Dm::Mp;


////////////////////////////////////////////////////////////////////////////////

// Allocate/create my Model Database
static ModelDatabase modelDb_( "ignoreThisParameter_usedToInvokeTheStaticConstructor" );

// Allocate my Model Points
static ArrayUint8<MY_ARRAY_SIZE> mp_apple_( modelDb_, "APPLE" );
static ArrayUint8<MY_ARRAY_SIZE> mp_orange_( modelDb_, "ORANGE", INITIAL_VALUE );


////////////////////////////////////////////////////////////////////////////////

//
// Note: The bare minimum I need to test code that is 'new' to concrete MP type
//
TEST_CASE( "Array" )
{
    Kit::System::ShutdownUnitTesting::clearAndUseCounter();

    Kit::Text::FString<MAX_STR_LENG> errorMsg                 = "noerror";
    uint8_t                          readValue[MY_ARRAY_SIZE] = {
        0,
    };
    char     string[MAX_STR_LENG + 1];
    bool     valid;
    bool     truncated;
    uint16_t seqNum;
    uint16_t seqNum2;
    mp_apple_.setInvalid( ChangeNotice_T::eNORMAL, LockRequest_T::eUNLOCK );

    SECTION( "gets" )
    {
        // Gets...
        const char* name = mp_apple_.getName();
        REQUIRE( strcmp( name, "APPLE" ) == 0 );

        size_t s = mp_apple_.getSize();
        REQUIRE( s == MY_ARRAY_SIZE * sizeof( uint8_t ) );

        s = mp_apple_.getExternalSize();
        REQUIRE( s == MY_ARRAY_SIZE * sizeof( uint8_t ) + sizeof( bool ) + 2 * sizeof( size_t ) );

        const char* mpType = mp_apple_.getTypeAsText();
        KIT_SYSTEM_TRACE_MSG( SECT_, "typeText: [%s]", mpType );
        REQUIRE( strcmp( mpType, "Kit::Dm::Mp::ArrayUint8" ) == 0 );
    }

    SECTION( "read/writes" )
    {
        mp_orange_.read( readValue, MY_ARRAY_SIZE );
        valid = mp_orange_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        REQUIRE( memcmp( readValue, INITIAL_VALUE, sizeof( readValue ) ) == 0 );

        uint8_t arrayVal[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
        seqNum             = mp_apple_.getSequenceNumber();
        seqNum2            = mp_apple_.write( arrayVal, MY_ARRAY_SIZE );
        valid              = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        REQUIRE( memcmp( arrayVal, readValue, sizeof( readValue ) ) == 0 );
        REQUIRE( seqNum + 1 == seqNum2 );

        uint8_t array2[] = { 12, 11, 10 };
        seqNum           = mp_apple_.write( array2, 3, 2 );
        REQUIRE( seqNum == seqNum2 + 1 );
        valid = mp_apple_.read( readValue, 3, 2, &seqNum2 );
        REQUIRE( seqNum2 == seqNum );
        REQUIRE( valid );
        REQUIRE( memcmp( array2, readValue, sizeof( array2 ) ) == 0 );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        uint8_t expectedVal[] = { 1, 2, 12, 11, 10, 6, 7, 8, 9, 10 };
        REQUIRE( memcmp( expectedVal, readValue, sizeof( expectedVal ) ) == 0 );

        mp_apple_.write( array2, 3, MY_ARRAY_SIZE - 1 );
        valid = mp_apple_.read( readValue, 3, MY_ARRAY_SIZE - 1 );
        REQUIRE( valid );
        REQUIRE( memcmp( array2, readValue, sizeof( uint8_t ) ) == 0 );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        uint8_t expectedVal2[] = { 1, 2, 12, 11, 10, 6, 7, 8, 9, 12 };
        REQUIRE( memcmp( expectedVal2, readValue, sizeof( expectedVal2 ) ) == 0 );
    }

    SECTION( "forceNotification" )
    {
        uint8_t arrayVal[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
        mp_apple_.write( arrayVal, MY_ARRAY_SIZE );
        seqNum = mp_apple_.getSequenceNumber();

        // Re-writing the same value is 'silent' by default
        seqNum2 = mp_apple_.write( arrayVal, MY_ARRAY_SIZE );
        REQUIRE( seqNum2 == seqNum );

        // ...but eFORCE always triggers a change notification
        seqNum2 = mp_apple_.write( arrayVal, MY_ARRAY_SIZE, 0, ChangeNotice_T::eFORCE );
        REQUIRE( seqNum2 == seqNum + 1 );

        // eFORCE skips isDataEqual_() -->the element count must still get clamped to the array size
        uint8_t tooMany[] = { 100, 101, 102, 103, 104 };
        mp_apple_.write( tooMany, 5, MY_ARRAY_SIZE - 2, ChangeNotice_T::eFORCE );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        uint8_t expectedClamped[] = { 1, 2, 3, 4, 5, 6, 7, 8, 100, 101 };
        REQUIRE( memcmp( expectedClamped, readValue, sizeof( expectedClamped ) ) == 0 );
    }

    SECTION( "copy" )
    {
        mp_apple_.copyFrom( mp_orange_ );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        REQUIRE( memcmp( readValue, INITIAL_VALUE, sizeof( readValue ) ) == 0 );

        mp_apple_.setInvalid();
        mp_orange_.copyFrom( mp_apple_ );
        REQUIRE( mp_orange_.isNotValid() );
    }

    SECTION( "toJSON-pretty" )
    {
        mp_orange_.write( INITIAL_VALUE, MY_ARRAY_SIZE );
        mp_orange_.toJSON( string, MAX_STR_LENG, truncated, true, true );
        KIT_SYSTEM_TRACE_MSG( SECT_, "toJSON: %s", string );

        StaticJsonDocument<1024> doc;
        DeserializationError     err = deserializeJson( doc, string );
        REQUIRE( err == DeserializationError::Ok );
        REQUIRE( doc["locked"] == false );
        REQUIRE( doc["valid"] == true );
        REQUIRE( doc["val"]["elems"][0] == 10 );
        REQUIRE( doc["val"]["elems"][2] == 8 );
        REQUIRE( doc["val"]["elems"][7] == 3 );
        REQUIRE( doc["val"]["elems"][9] == 1 );
    }

    SECTION( "fromJSON" )
    {
        const char* json   = "{name:\"APPLE\", val:{start:1,elems:[111,222,255]}}";
        bool        result = modelDb_.fromJSON( json );
        REQUIRE( result == true );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        uint8_t expectedVal[] = { 0, 111, 222, 255, 0, 0, 0, 0, 0, 0 };
        REQUIRE( memcmp( expectedVal, readValue, sizeof( expectedVal ) ) == 0 );

        json   = "{name:\"APPLE\", val:true}";
        result = modelDb_.fromJSON( json, &errorMsg );
        REQUIRE( result == false );
        REQUIRE( errorMsg != "noerror" );

        result = modelDb_.fromJSON( json );
        REQUIRE( result == false );

        json   = "{name:\"APPLE\", val:{start:0,elems:[9,8,7]}, locked:true}";
        result = modelDb_.fromJSON( json );
        REQUIRE( result == true );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid == true );
        REQUIRE( readValue[0] == 9 );
        REQUIRE( readValue[1] == 8 );
        REQUIRE( readValue[2] == 7 );
        REQUIRE( mp_apple_.isLocked() == true );

        // Avoid leaking lock state across sections (static MP instance)
        mp_apple_.removeLock();
    }

    SECTION( "fromJSON - error cases" )
    {
        mp_orange_.write( INITIAL_VALUE, MY_ARRAY_SIZE );
        const char* json   = "{name:\"ORANGE\", val:{start:10,elems:[111,222,255]}}";
        bool        result = modelDb_.fromJSON( json );
        REQUIRE( result == false );
        valid = mp_orange_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        REQUIRE( memcmp( INITIAL_VALUE, readValue, sizeof( INITIAL_VALUE ) ) == 0 );

        result = modelDb_.fromJSON( json, &errorMsg );
        KIT_SYSTEM_TRACE_MSG( SECT_, "errorMsg: %s", errorMsg.getString() );
        REQUIRE( result == false );

        const char* badStarts[] = { "-1", "10", "3000000000", "4294967297", "18446744073709551615", "1.5", "\"abc\"", "true", "{}" };
        for ( const char* badStart : badStarts )
        {
            CAPTURE( badStart );
            Kit::Text::FString<MAX_STR_LENG> badJson;
            badJson.format( "{name:\"ORANGE\", val:{start:%s,elems:[111]}}", badStart );
            REQUIRE( modelDb_.fromJSON( badJson.getString() ) == false );
            errorMsg = "noerror";
            REQUIRE( modelDb_.fromJSON( badJson.getString(), &errorMsg ) == false );
            REQUIRE( errorMsg != "noerror" );
            valid = mp_orange_.read( readValue, MY_ARRAY_SIZE );
            REQUIRE( valid );
            REQUIRE( memcmp( INITIAL_VALUE, readValue, sizeof( INITIAL_VALUE ) ) == 0 );
        }

        json   = "{name:\"ORANGE\", val:{elems:[\"abc\",222,255]}}";
        result = modelDb_.fromJSON( json );
        REQUIRE( result == false );
        valid = mp_orange_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        REQUIRE( memcmp( INITIAL_VALUE, readValue, sizeof( INITIAL_VALUE ) ) == 0 );

        result = modelDb_.fromJSON( json, &errorMsg );
        KIT_SYSTEM_TRACE_MSG( SECT_, "errorMsg: %s", errorMsg.getString() );
        REQUIRE( result == false );

        json   = "{name:\"ORANGE\", val:{start:0}}";
        result = modelDb_.fromJSON( json );
        REQUIRE( result == false );
        valid = mp_orange_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        REQUIRE( memcmp( INITIAL_VALUE, readValue, sizeof( INITIAL_VALUE ) ) == 0 );

        result = modelDb_.fromJSON( json, &errorMsg );
        KIT_SYSTEM_TRACE_MSG( SECT_, "errorMsg: %s", errorMsg.getString() );
        REQUIRE( result == false );
    }

    SECTION( "other/error cases" )
    {
        Mp::ArrayUint8<MY_ARRAY_SIZE> mp_cherry( modelDb_, "CHERRY", 0 );
        uint8_t                       largeDst[MY_ARRAY_SIZE + 1] = {
            0,
        };
        valid = mp_cherry.read( largeDst, MY_ARRAY_SIZE + 1 );
        REQUIRE( valid );
        uint8_t expectedVal[MY_ARRAY_SIZE] = {
            0,
        };
        REQUIRE( memcmp( expectedVal, largeDst, sizeof( expectedVal ) ) == 0 );

        uint8_t tooLarge[] = { 100, 2, 3, 4, 5, 6, 7, 8, 9, 99, 11 };
        seqNum             = mp_apple_.getSequenceNumber();
        seqNum2            = mp_apple_.write( tooLarge, MY_ARRAY_SIZE + 1 );
        REQUIRE( seqNum + 1 == seqNum2 );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid );
        uint8_t expectedVal2[] = { 100, 2, 3, 4, 5, 6, 7, 8, 9, 99 };
        REQUIRE( memcmp( expectedVal2, readValue, sizeof( expectedVal2 ) ) == 0 );
    }

    SECTION( "index past the end of the array" )
    {
        // An invalid MP stays invalid
        uint8_t newVal = 0xA5;
        seqNum         = mp_apple_.getSequenceNumber();
        REQUIRE( mp_apple_.write( &newVal, 1, MY_ARRAY_SIZE, ChangeNotice_T::eFORCE ) == seqNum );
        REQUIRE( mp_apple_.isNotValid() );
        REQUIRE( mp_apple_.getSequenceNumber() == seqNum );

        mp_apple_.write( otherValue_, MY_ARRAY_SIZE );
        seqNum = mp_apple_.getSequenceNumber();

        const size_t badIndexes[] = { MY_ARRAY_SIZE, MY_ARRAY_SIZE + 5, SIZE_MAX };
        for ( size_t index : badIndexes )
        {
            CAPTURE( index );

            // Nothing to write -->the MP is not changed (not even by eFORCE or a lock request)
            REQUIRE( mp_apple_.write( &newVal, 1, index ) == seqNum );
            REQUIRE( mp_apple_.write( &newVal, 1, index, ChangeNotice_T::eFORCE, LockRequest_T::eLOCK ) == seqNum );
            REQUIRE( mp_apple_.isLocked() == false );

            // Nothing to read -->the destination is not updated
            uint8_t dst = 0x5A;
            REQUIRE( mp_apple_.read( &dst, 1, index ) );
            REQUIRE( dst == 0x5A );

            REQUIRE( mp_apple_.getNumElements() == MY_ARRAY_SIZE );
            REQUIRE( mp_apple_.read( readValue, MY_ARRAY_SIZE ) );
            REQUIRE( memcmp( otherValue_, readValue, sizeof( readValue ) ) == 0 );
        }

        // Zero elements -->nothing to write
        REQUIRE( mp_apple_.write( &newVal, 0, 0, ChangeNotice_T::eFORCE ) == seqNum );
        REQUIRE( mp_apple_.getSequenceNumber() == seqNum );
    }

    SECTION( "observer" )
    {
        KIT_SYSTEM_TRACE_SCOPE( SECT_, "observer test" );
        ManualEventQueue                                                   eventQueue;  // No thread: the test thread runs the queue
        ViewerArray<Mp::ArrayUint8<MY_ARRAY_SIZE>, uint8_t, MY_ARRAY_SIZE> viewer( eventQueue, mp_apple_ );

        // NOTE: The MP MUST be in the INVALID state at the start of this test
        // Attaching (with an unknown sequence number) generates a notification of the current state
        REQUIRE( eventQueue.requestOpen( viewer ) );
        REQUIRE( viewer.m_notificationCount == 1 );
        REQUIRE( viewer.m_lastValid == false );

        mp_apple_.write( INITIAL_VALUE, MY_ARRAY_SIZE );
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 2 );
        REQUIRE( viewer.m_lastValid );
        REQUIRE( viewer.lastValueEquals( INITIAL_VALUE ) );

        // Same value -->no change notification
        mp_apple_.write( INITIAL_VALUE, MY_ARRAY_SIZE );
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 2 );

        mp_apple_.write( otherValue_, MY_ARRAY_SIZE );
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 3 );
        REQUIRE( viewer.m_lastValid );
        REQUIRE( viewer.lastValueEquals( otherValue_ ) );

        // Writing a single element with its current value -->no change notification
        uint8_t sameElem = viewer.m_lastValue[3];
        mp_apple_.write( &sameElem, 1, 3 );
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 3 );

        // Changing a single element -->change notification
        uint8_t newElem = sameElem + 1;
        mp_apple_.write( &newElem, 1, 3 );
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 4 );
        REQUIRE( viewer.m_lastValue[3] == newElem );

        // Valid -->invalid is a change, invalid -->invalid is not
        mp_apple_.setInvalid();
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 5 );
        REQUIRE( viewer.m_lastValid == false );
        mp_apple_.setInvalid();
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 5 );

        // Detached -->no change notification
        REQUIRE( eventQueue.requestClose( viewer ) );
        mp_apple_.write( INITIAL_VALUE, MY_ARRAY_SIZE );
        REQUIRE( eventQueue.runUntilIdle() );
        REQUIRE( viewer.m_notificationCount == 5 );
    }

    SECTION( "export" )
    {
        //  Export/Import Buffer
        uint8_t streamBuffer[STREAM_BUFFER_SIZE];
        REQUIRE( mp_apple_.getExternalSize() <= STREAM_BUFFER_SIZE );

        // Export...
        REQUIRE( mp_apple_.isNotValid() == true );
        seqNum   = mp_apple_.getSequenceNumber();
        seqNum2  = mp_apple_.getSequenceNumber();
        size_t b = mp_apple_.exportData( streamBuffer, sizeof( streamBuffer ), &seqNum2 );
        REQUIRE( b != 0 );
        REQUIRE( b == mp_apple_.getExternalSize() );
        REQUIRE( seqNum == seqNum2 );

        // Update the MP
        seqNum = mp_apple_.write( INITIAL_VALUE, MY_ARRAY_SIZE );
        REQUIRE( seqNum == seqNum2 + 1 );
        bool valid;
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid == true );
        REQUIRE( mp_apple_.isNotValid() == false );
        REQUIRE( memcmp( INITIAL_VALUE, readValue, sizeof( readValue ) ) == 0 );

        // Import...
        b = mp_apple_.importData( streamBuffer, sizeof( streamBuffer ), &seqNum2 );
        REQUIRE( b != 0 );
        REQUIRE( b == mp_apple_.getExternalSize() );
        REQUIRE( seqNum + 1 == seqNum2 );

        // Read import value/state
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( mp_apple_.isNotValid() == true );
        REQUIRE( valid == false );

        // Update the MP
        uint8_t expectedVal[] = { 4, 5, 6, 7, 8, 10, 11, 12, 13, 14 };
        seqNum                = mp_apple_.write( expectedVal, MY_ARRAY_SIZE );
        REQUIRE( seqNum == seqNum2 + 1 );
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid == true );
        REQUIRE( mp_apple_.isNotValid() == false );
        REQUIRE( memcmp( expectedVal, readValue, sizeof( expectedVal ) ) == 0 );

        // Export...
        REQUIRE( mp_apple_.isNotValid() == false );
        b = mp_apple_.exportData( streamBuffer, sizeof( streamBuffer ), &seqNum2 );
        REQUIRE( b != 0 );
        REQUIRE( b == mp_apple_.getExternalSize() );
        REQUIRE( seqNum == seqNum2 );

        // invalidate the MP
        seqNum = mp_apple_.setInvalid();
        REQUIRE( seqNum == seqNum2 + 1 );
        REQUIRE( mp_apple_.isNotValid() == true );

        // Import...
        b = mp_apple_.importData( streamBuffer, sizeof( streamBuffer ), &seqNum2 );
        REQUIRE( b != 0 );
        REQUIRE( b == mp_apple_.getExternalSize() );
        REQUIRE( seqNum + 1 == seqNum2 );

        // Read import value/state
        valid = mp_apple_.read( readValue, MY_ARRAY_SIZE );
        REQUIRE( valid == true );
        REQUIRE( mp_apple_.isNotValid() == false );
        REQUIRE( memcmp( expectedVal, readValue, sizeof( expectedVal ) ) == 0 );
    }

    REQUIRE( Kit::System::ShutdownUnitTesting::getAndClearCounter() == 0u );
}
