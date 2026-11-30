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
        failRegistration = HAL_I2C_MASTER_TX_COMPLETE_CB_ID;
        REQUIRE_FALSE( driver.start() );
        REQUIRE( handle.callbacks[0] == nullptr );
        failRegistration = HAL_I2C_MASTER_RX_COMPLETE_CB_ID;
        REQUIRE_FALSE( driver.start() );
        REQUIRE( handle.callbacks[0] == nullptr );
        REQUIRE( handle.callbacks[1] == nullptr );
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
    SECTION( "wait forever timeout" )
    {
        // UINT32_MAX selects the untimed semaphore wait.
        REQUIRE( driver.start() );
        REQUIRE( driver.setTransactionTimeout( UINT32_MAX ) == 10 );
        asyncCompletion = true;
        script( Outcome::complete );
        IMaster::Result_T result = driver.readFromDevice( 0x42, 1, data );
        joinCallback();
        REQUIRE( result == IMaster::eSUCCESS );
        REQUIRE( driver.setTransactionTimeout( 10 ) == UINT32_MAX );
    }
    SECTION( "configuration requires a started driver" )
    {
        // Setters fail before start and return the previous value after start.
        REQUIRE( driver.setTransactionTimeout( 20 ) == 0 );
        REQUIRE( driver.start() );
        REQUIRE( driver.setBaudRate( 400000 ) == 100000 );
        REQUIRE( handle.Init.ClockSpeed == 400000 );
        REQUIRE( driver.setTransactionTimeout( 20 ) == 10 );
        REQUIRE( driver.setTransactionTimeout( 0 ) == 0 );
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
    SECTION( "no retry after the retained bus is released" )
    {
        // Retrying with a fresh start would read from a lost device address pointer.
        REQUIRE( driver.start() );
        script( Outcome::complete );
        script( Outcome::hang );
        script( Outcome::complete );
        REQUIRE( driver.writeToDevice( 0x42, 1, data, true ) == IMaster::eSUCCESS );
        REQUIRE( driver.readFromDevice( 0x42, 1, data, false, 1 ) == IMaster::eTIMEOUT );
        REQUIRE( callCount == 2 );
        REQUIRE( calls[1].options == I2C_OTHER_AND_LAST_FRAME );
        REQUIRE( abortCount == 1 );

        // The bus is released, so the next transfer begins with a start.
        REQUIRE( driver.readFromDevice( 0x42, 1, data ) == IMaster::eSUCCESS );
        REQUIRE( calls[2].options == I2C_FIRST_AND_LAST_FRAME );
    }
    SECTION( "invalid requests and HAL start failures" )
    {
        // Invalid arguments and a rejected HAL start fail without a completion callback.
        REQUIRE( driver.writeToReadFromDevice( 0x42, 0, data, 1, data ) == IMaster::eNOT_STARTED );
        REQUIRE( driver.start() );
        REQUIRE( driver.writeToDevice( 0x80, 1, data ) == IMaster::eERROR );
        REQUIRE( driver.readFromDevice( 0x42, 0, data ) == IMaster::eERROR );
        REQUIRE( driver.writeToReadFromDevice( 0x42, 0, data, 1, data ) == IMaster::eERROR );
        REQUIRE( driver.writeToReadFromDevice( 0x42, 1, data, 0, data ) == IMaster::eERROR );
        REQUIRE( callCount == 0 );
        script( Outcome::startFailure );
        REQUIRE( driver.readFromDevice( 0x42, 1, data ) == IMaster::eERROR );
    }
    SECTION( "baud rate rejects unsupported requests" )
    {
        // Rejected requests report an error and leave the clock unchanged.
        REQUIRE( driver.start() );
        REQUIRE( driver.setBaudRate( 0 ) == SIZE_MAX );
        REQUIRE( driver.setBaudRate( 400001 ) == SIZE_MAX );
        REQUIRE( driver.setBaudRate( 100000 ) == 100000 );
        REQUIRE( initCount == 0 );
        script( Outcome::complete );
        REQUIRE( driver.writeToDevice( 0x42, 1, data, true ) == IMaster::eSUCCESS );
        REQUIRE( driver.setBaudRate( 400000 ) == SIZE_MAX );
        REQUIRE( handle.Init.ClockSpeed == 100000 );
    }
    SECTION( "baud rate rejects clock divider overflow" )
    {
        // With a 48 MHz PCLK1 the 12-bit standard-mode divider limits the rate to ~5.9 kHz.
        REQUIRE( driver.start() );
        REQUIRE( driver.setBaudRate( 1000 ) == SIZE_MAX );
        REQUIRE( driver.setBaudRate( 5000 ) == SIZE_MAX );
        REQUIRE( handle.Init.ClockSpeed == 100000 );
        REQUIRE( initCount == 0 );
        REQUIRE( driver.setBaudRate( 6000 ) == 100000 );
        REQUIRE( handle.Init.ClockSpeed == 6000 );

        // Fast mode with the 16/9 duty cycle uses a different divider coefficient.
        handle.Init.DutyCycle = I2C_DUTYCYCLE_16_9;
        REQUIRE( driver.setBaudRate( 400000 ) == 6000 );
    }
    SECTION( "bus error releases a bus the peripheral still owns" )
    {
        // The transfer did not use no-stop, so only the hardware state shows the bus is held.
        REQUIRE( driver.start() );
        script( Outcome::busError );
        script( Outcome::complete );
        REQUIRE( driver.writeToDevice( 0x42, 1, data ) == IMaster::eERROR );
        REQUIRE( ( registers.CR1 & I2C_CR1_STOP ) != 0 );
        REQUIRE( driver.writeToDevice( 0x42, 1, data ) == IMaster::eSUCCESS );
        REQUIRE( calls[1].options == I2C_FIRST_AND_LAST_FRAME );
    }
    SECTION( "baud rate failure restores the clock or stops the driver" )
    {
        // One failed init is restored; a failed restore leaves the peripheral unusable.
        REQUIRE( driver.start() );
        failInitCount = 1;
        REQUIRE( driver.setBaudRate( 400000 ) == SIZE_MAX );
        REQUIRE( handle.Init.ClockSpeed == 100000 );
        REQUIRE( initCount == 2 );
        REQUIRE( driver.setTransactionTimeout( 10 ) == 10 );
        failInitCount = 2;
        REQUIRE( driver.setBaudRate( 400000 ) == SIZE_MAX );
        REQUIRE( driver.writeToDevice( 0x42, 1, data ) == IMaster::eNOT_STARTED );
        REQUIRE( handle.callbacks[HAL_I2C_MASTER_TX_COMPLETE_CB_ID] == nullptr );
    }
    SECTION( "stale HAL error is not reported as a timeout" )
    {
        // A start failure must not inherit the timeout flag of an earlier transfer.
        REQUIRE( driver.start() );
        handle.ErrorCode = HAL_I2C_ERROR_TIMEOUT;
        script( Outcome::startFailure );
        REQUIRE( driver.readFromDevice( 0x42, 1, data, false, 1 ) == IMaster::eERROR );
        REQUIRE( callCount == 1 );

        // A genuine busy-flag timeout is retried.
        script( Outcome::busyTimeout );
        script( Outcome::complete );
        REQUIRE( driver.readFromDevice( 0x42, 1, data, false, 1 ) == IMaster::eSUCCESS );
        REQUIRE( callCount == 3 );
    }
    SECTION( "register helpers use big-endian words" )
    {
        REQUIRE( driver.start() );
        script( Outcome::complete );
        REQUIRE( driver.registerWriteWordBE( 0x42, 0x10, 0x1234 ) == IMaster::eSUCCESS );
        REQUIRE( calls[0].size == 3 );
        REQUIRE( calls[0].data[0] == 0x10 );
        REQUIRE( calls[0].data[1] == 0x12 );
        REQUIRE( calls[0].data[2] == 0x34 );

        script( Outcome::complete );
        REQUIRE( driver.registerWriteByte( 0x42, 0x11, 0x56 ) == IMaster::eSUCCESS );
        REQUIRE( calls[1].size == 2 );
        REQUIRE( calls[1].data[1] == 0x56 );

        rxBytes[0] = 0xab;
        rxBytes[1] = 0xcd;
        script( Outcome::complete );
        script( Outcome::complete );
        uint16_t word = 0;
        REQUIRE( driver.registerReadWordBE( 0x42, 0x20, word ) == IMaster::eSUCCESS );
        REQUIRE( word == 0xabcd );
        REQUIRE( calls[2].data[0] == 0x20 );

        script( Outcome::complete );
        script( Outcome::complete );
        uint8_t byte = 0;
        REQUIRE( driver.registerReadByte( 0x42, 0x21, byte ) == IMaster::eSUCCESS );
        REQUIRE( byte == 0xab );

        // The destination is only updated on success.
        script( Outcome::addressNack );
        REQUIRE( driver.registerReadWordBE( 0x42, 0x20, word ) == IMaster::eNO_ACK );
        REQUIRE( word == 0xabcd );
    }
    SECTION( "register helpers use little-endian words" )
    {
        REQUIRE( driver.start() );
        script( Outcome::complete );
        REQUIRE( driver.registerWriteWordLE( 0x42, 0x10, 0x1234 ) == IMaster::eSUCCESS );
        REQUIRE( calls[0].size == 3 );
        REQUIRE( calls[0].data[0] == 0x10 );
        REQUIRE( calls[0].data[1] == 0x34 );
        REQUIRE( calls[0].data[2] == 0x12 );

        rxBytes[0] = 0xab;
        rxBytes[1] = 0xcd;
        script( Outcome::complete );
        script( Outcome::complete );
        uint16_t word = 0;
        REQUIRE( driver.registerReadWordLE( 0x42, 0x20, word ) == IMaster::eSUCCESS );
        REQUIRE( word == 0xcdab );
        REQUIRE( calls[1].data[0] == 0x20 );

        // The destination is only updated on success.
        script( Outcome::addressNack );
        REQUIRE( driver.registerReadWordLE( 0x42, 0x20, word ) == IMaster::eNO_ACK );
        REQUIRE( word == 0xcdab );
    }
    SECTION( "receive start failure from the transmit callback" )
    {
        // The retained bus is released with a stop after the read phase fails to start.
        REQUIRE( driver.start() );
        script( Outcome::complete );
        script( Outcome::startFailure );
        REQUIRE( driver.writeToReadFromDevice( 0x42, 1, data, 1, data ) == IMaster::eERROR );
        REQUIRE( ( registers.CR1 & I2C_CR1_STOP ) != 0 );

        // A busy-flag timeout for the read phase retries the whole transaction.
        script( Outcome::complete );
        script( Outcome::busyTimeout );
        script( Outcome::complete );
        script( Outcome::complete );
        REQUIRE( driver.writeToReadFromDevice( 0x42, 1, data, 1, data, 1 ) == IMaster::eSUCCESS );
        REQUIRE( callCount == 6 );
    }
    SECTION( "read phase timeout aborts the transfer" )
    {
        REQUIRE( driver.start() );
        script( Outcome::complete );
        script( Outcome::hang );
        REQUIRE( driver.writeToReadFromDevice( 0x42, 1, data, 1, data ) == IMaster::eTIMEOUT );
        REQUIRE( abortCount == 1 );
    }
    SECTION( "stop releases a retained bus" )
    {
        REQUIRE( driver.start() );
        script( Outcome::complete );
        REQUIRE( driver.writeToDevice( 0x42, 1, data, true ) == IMaster::eSUCCESS );
        driver.stop();
        REQUIRE( ( registers.CR1 & I2C_CR1_STOP ) != 0 );
        REQUIRE( handle.callbacks[HAL_I2C_MASTER_TX_COMPLETE_CB_ID] == nullptr );
    }
    SECTION( "recovery reinitializes the peripheral" )
    {
        // A failed abort forces deinit/init, which resets the HAL callbacks.
        REQUIRE( driver.start() );
        failAbort = true;
        script( Outcome::hang );
        script( Outcome::complete );
        REQUIRE( driver.readFromDevice( 0x42, 1, data, false, 1 ) == IMaster::eSUCCESS );
        REQUIRE( initCount == 1 );
        REQUIRE( handle.callbacks[HAL_I2C_MASTER_TX_COMPLETE_CB_ID] != nullptr );
        REQUIRE( handle.callbacks[HAL_I2C_MASTER_RX_COMPLETE_CB_ID] != nullptr );
        REQUIRE( handle.callbacks[HAL_I2C_ERROR_CB_ID] != nullptr );
    }
    SECTION( "failed recovery stops the driver" )
    {
        // No retry is attempted once the driver has stopped itself.
        REQUIRE( driver.start() );
        failAbort  = true;
        failDeInit = true;
        script( Outcome::hang );
        REQUIRE( driver.readFromDevice( 0x42, 1, data, false, 1 ) == IMaster::eTIMEOUT );
        REQUIRE( callCount == 1 );
        REQUIRE( driver.writeToDevice( 0x42, 1, data ) == IMaster::eNOT_STARTED );
        REQUIRE( handle.callbacks[HAL_I2C_MASTER_TX_COMPLETE_CB_ID] == nullptr );
    }
    SECTION( "callbacks ignore unrelated and late events" )
    {
        REQUIRE( driver.start() );
        pI2C_CallbackTypeDef txCallback    = handle.callbacks[HAL_I2C_MASTER_TX_COMPLETE_CB_ID];
        pI2C_CallbackTypeDef rxCallback    = handle.callbacks[HAL_I2C_MASTER_RX_COMPLETE_CB_ID];
        pI2C_CallbackTypeDef errorCallback = handle.callbacks[HAL_I2C_ERROR_CB_ID];

        // Events for another bus must not complete this transfer.
        script( Outcome::foreignEvent );
        REQUIRE( driver.readFromDevice( 0x42, 1, data ) == IMaster::eTIMEOUT );

        // Late events must not leave a stale signal that completes the next transfer early.
        txCallback( &handle );
        rxCallback( &handle );
        errorCallback( &handle );
        script( Outcome::hang );
        REQUIRE( driver.readFromDevice( 0x42, 1, data ) == IMaster::eTIMEOUT );

        // Callbacks after stop have no active driver instance.
        driver.stop();
        txCallback( &handle );
        rxCallback( &handle );
        errorCallback( &handle );
    }
    SECTION( "read NACK is an address NACK" )
    {
        // A slave cannot NACK data during a read, so any read-phase NACK is the address.
        REQUIRE( driver.start() );
        script( Outcome::dataNack );
        REQUIRE( driver.readFromDevice( 0x42, 2, data ) == IMaster::eNO_ACK );
    }
}