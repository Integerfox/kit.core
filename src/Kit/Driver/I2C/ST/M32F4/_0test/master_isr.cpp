#include "catch2/catch_test_macros.hpp"
#include "Kit/Driver/I2C/ST/M32F4/MasterIsr.h"
#include "MockHalTest.h"

using Kit::Driver::I2C::IMaster;
using Kit::Driver::I2C::ST::M32F4::MasterIsr;
using namespace MockHal;

// Catch2 reruns this fixture for each section, keeping scripts and HAL state independent.
TEST_CASE( "I2C MasterIsr" )
{
    resetMock();
    I2C_TypeDef       registers = {};
    I2C_HandleTypeDef handle    = { &registers, { 100000 }, 0, 0, 0, HAL_I2C_STATE_READY, {} };
    MasterIsr<0>      driver( &handle, 10 );
    uint8_t           data[2] = {};

    SECTION( "start and stop register callbacks" )
    {
        // A failed partial registration must be rolled back before a successful restart.
        REQUIRE( driver.writeToDevice( 0x42, 1, data ) == IMaster::eNOT_STARTED );
        REQUIRE( driver.setBaudRate( 400000 ) == SIZE_MAX );
        failRegistration = HAL_I2C_ERROR_CB_ID;
        REQUIRE_FALSE( driver.start() );
        REQUIRE( handle.callbacks[0] == nullptr );
        REQUIRE( handle.callbacks[1] == nullptr );
        failRegistration = -1;
        REQUIRE( driver.start() );
        REQUIRE( driver.start() );
        REQUIRE( handle.callbacks[0] != nullptr );
        REQUIRE( handle.callbacks[1] != nullptr );
        REQUIRE( handle.callbacks[2] != nullptr );
        driver.stop();
        driver.stop();
        REQUIRE( handle.callbacks[0] == nullptr );
        REQUIRE( handle.callbacks[1] == nullptr );
        REQUIRE( handle.callbacks[2] == nullptr );
    }
    SECTION( "write and read use a repeated start" )
    {
        // One combined transaction starts the receive from the transmit callback.
        REQUIRE( driver.start() );
        script( Outcome::complete );
        script( Outcome::complete );
        REQUIRE( driver.writeToReadFromDevice( 0x42, 1, data, 1, data ) == IMaster::eSUCCESS );
        REQUIRE( callCount == 2 );
        REQUIRE( calls[0].address == 0x84 );
        REQUIRE_FALSE( calls[0].read );
        REQUIRE( calls[0].options == I2C_FIRST_FRAME );
        REQUIRE( calls[1].read );
        REQUIRE( calls[1].options == I2C_OTHER_AND_LAST_FRAME );
    }
    SECTION( "no-stop retains bus for next transfer" )
    {
        // Consecutive writes still need a repeated start after a no-stop frame.
        REQUIRE( driver.start() );
        script( Outcome::complete );
        script( Outcome::complete );
        REQUIRE( driver.writeToDevice( 0x42, 1, data, true ) == IMaster::eSUCCESS );
        REQUIRE( driver.writeToDevice( 0x42, 1, data ) == IMaster::eSUCCESS );
        REQUIRE( calls[1].options == I2C_OTHER_AND_LAST_FRAME );
    }
    SECTION( "interrupt wakes a blocked caller" )
    {
        // Deliver completion on another thread and join before the handle is destroyed.
        REQUIRE( driver.start() );
        REQUIRE( driver.setTransactionTimeout( 1000 ) == 10 );
        asyncCompletion = true;
        script( Outcome::complete );
        IMaster::Result_T result = driver.readFromDevice( 0x42, 1, data );
        joinCallback();
        REQUIRE( result == IMaster::eSUCCESS );
    }
    SECTION( "configuration requires a started driver" )
    {
        // Setters fail before start and return the previous value after start.
        REQUIRE( driver.setTransactionTimeout( 20 ) == UINT32_MAX );
        REQUIRE( driver.start() );
        REQUIRE( driver.setBaudRate( 400000 ) == 100000 );
        REQUIRE( handle.Init.ClockSpeed == 400000 );
        REQUIRE( driver.setTransactionTimeout( 20 ) == 10 );
        REQUIRE( driver.setTransactionTimeout( 10 ) == 20 );
    }
    SECTION( "nacks are reported without retry" )
    {
        // Address and data NACKs are distinct and are not retryable errors.
        REQUIRE( driver.start() );
        script( Outcome::addressNack );
        REQUIRE( driver.writeToDevice( 0x42, 2, data, false, 1 ) == IMaster::eNO_ACK );
        REQUIRE( callCount == 1 );
        script( Outcome::dataNack );
        REQUIRE( driver.writeToDevice( 0x42, 2, data ) == IMaster::eDATA_NACK );
    }
    SECTION( "arbitration loss retries both phases" )
    {
        // A read-phase failure restarts the complete write/read sequence.
        REQUIRE( driver.start() );
        script( Outcome::complete );
        script( Outcome::arbitrationLost );
        script( Outcome::complete );
        script( Outcome::complete );
        REQUIRE( driver.writeToReadFromDevice( 0x42, 1, data, 1, data, 1 ) == IMaster::eSUCCESS );
        REQUIRE( callCount == 4 );
        REQUIRE_FALSE( calls[2].read );
        REQUIRE( calls[2].options == I2C_FIRST_FRAME );
    }
    SECTION( "timeout aborts and retries" )
    {
        // The first HAL transfer never calls back, so the semaphore wait must expire.
        REQUIRE( driver.start() );
        REQUIRE( driver.setTransactionTimeout( 1 ) == 10 );
        script( Outcome::hang );
        script( Outcome::complete );
        REQUIRE( driver.readFromDevice( 0x42, 1, data, false, 1 ) == IMaster::eSUCCESS );
        REQUIRE( abortCount == 1 );
        REQUIRE( callCount == 2 );
    }
    SECTION( "invalid requests and HAL start failures" )
    {
        // Invalid arguments and a rejected HAL start fail without a completion callback.
        REQUIRE( driver.start() );
        REQUIRE( driver.writeToDevice( 0x80, 1, data ) == IMaster::eERROR );
        REQUIRE( driver.readFromDevice( 0x42, 0, data ) == IMaster::eERROR );
        script( Outcome::startFailure );
        REQUIRE( driver.readFromDevice( 0x42, 1, data ) == IMaster::eERROR );
    }
}