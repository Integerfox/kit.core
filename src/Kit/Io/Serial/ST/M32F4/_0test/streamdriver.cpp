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
#include "Kit/Io/Serial/ST/M32F4/InputOutput.h"
#include "Kit/Container/RingBufferAllocate.h"
#include "MockHalTest.h"
#include <chrono>
#include <string.h>
#include <thread>

using Kit::Io::Serial::ST::M32F4::InputOutput;
using Kit::Io::Serial::ST::M32F4::StreamDriver;
using namespace MockHal;

#define FIFO_SIZE 8

using Fifo = Kit::Container::RingBufferAllocate<uint8_t, FIFO_SIZE + 1>;

// Catch2 reruns this fixture for each section, keeping the driver and HAL state independent.
TEST_CASE( "StreamDriver" )
{
    resetMock();
    USART_TypeDef      registers;
    UART_HandleTypeDef handle;
    initHandle( handle, registers );
    Fifo               txFifo;
    Fifo               rxFifo;
    StreamDriver<1>    driver( txFifo, rxFifo );
    char               buf[FIFO_SIZE] = {};
    Kit::Type::SSize_T numRx          = 0;

    SECTION( "a driver that is not started does not touch the HAL" )
    {
        REQUIRE_FALSE( driver.write( "a", 1 ) );
        REQUIRE_FALSE( driver.read( buf, sizeof( buf ), numRx ) );
        REQUIRE_FALSE( driver.available() );
        REQUIRE( driver.getRXErrorsCounts() == 0 );
        driver.stop();
        InputOutput io( driver );
        io.close();
        REQUIRE( abortCount == 0 );
        REQUIRE( nvicDisableCount == 0 );
        REQUIRE( nvicEnableCount == 0 );
    }

    SECTION( "start and stop manage the HAL callbacks" )
    {
        REQUIRE( driver.start( USART3_IRQn, &handle ) );
        REQUIRE( handle.TxCpltCallback != nullptr );
        REQUIRE( handle.RxEventCallback != nullptr );
        REQUIRE( handle.ErrorCallback != nullptr );
        REQUIRE( handle.RxState == HAL_UART_STATE_BUSY_RX );

        // Once started, the error counter is read inside a UART critical section
        REQUIRE( driver.getRXErrorsCounts() == 0 );
        REQUIRE( nvicDisableCount == 1 );
        REQUIRE( nvicEnableCount == 1 );

        driver.stop();
        REQUIRE( abortCount == 1 );
        REQUIRE( handle.TxCpltCallback == nullptr );
        REQUIRE( handle.RxEventCallback == nullptr );
        REQUIRE( handle.ErrorCallback == nullptr );
        driver.stop();
        REQUIRE( abortCount == 1 );
    }

    SECTION( "a failed start rolls back the callback registrations" )
    {
        for ( Fail failure : { Fail::txComplete, Fail::rxEvent, Fail::error } )
        {
            failRegistration = failure;
            REQUIRE_FALSE( driver.start( USART3_IRQn, &handle ) );
            REQUIRE( handle.TxCpltCallback == nullptr );
            REQUIRE( handle.RxEventCallback == nullptr );
            REQUIRE( handle.ErrorCallback == nullptr );
            REQUIRE( receiveCount == 0 );
            REQUIRE_FALSE( driver.write( "a", 1 ) );
        }

        // The HAL rejects registration while the UART is busy
        failRegistration = Fail::none;
        handle.gState    = HAL_UART_STATE_BUSY_TX;
        InputOutput io( driver );
        REQUIRE_FALSE( io.start( USART3_IRQn, &handle ) );
        handle.gState = HAL_UART_STATE_READY;
        REQUIRE( io.start( USART3_IRQn, &handle ) );
    }

    SECTION( "restarting stops the driver first" )
    {
        USART_TypeDef      otherRegisters;
        UART_HandleTypeDef other;
        initHandle( other, otherRegisters );
        REQUIRE( driver.start( USART3_IRQn, &handle ) );
        REQUIRE( driver.start( USART2_IRQn, &other ) );
        REQUIRE( abortCount == 1 );
        REQUIRE( handle.RxEventCallback == nullptr );
        REQUIRE( other.RxEventCallback != nullptr );
        REQUIRE( receive( other, "x" ) == 1 );
        REQUIRE( driver.available() );
    }

    SECTION( "interrupts are routed to the driver that owns the UART" )
    {
        REQUIRE( driver.start( USART3_IRQn, &handle ) );
        REQUIRE( receiveCount == 1 );

        // Interrupts reported for a different UART handle are ignored
        USART_TypeDef      foreignRegisters;
        UART_HandleTypeDef foreign;
        initHandle( foreign, foreignRegisters );
        handle.RxEventCallback( &foreign, 2 );
        handle.ErrorCallback( &foreign );
        REQUIRE_FALSE( driver.available() );
        REQUIRE( receiveCount == 1 );
        REQUIRE( driver.getRXErrorsCounts( false ) == 0 );

        // Received data is committed to the RX FIFO and the receiver is re-armed
        REQUIRE( receive( handle, "ab" ) == 2 );
        REQUIRE( receiveCount == 2 );
        REQUIRE( driver.read( buf, sizeof( buf ), numRx ) );
        REQUIRE( numRx == 2 );
        REQUIRE( memcmp( buf, "ab", 2 ) == 0 );

        // An overrun re-arms the receiver without adding data
        error( handle, true );
        REQUIRE( receiveCount == 3 );
        REQUIRE_FALSE( driver.available() );

        // The second write is queued behind the in-progress transmit
        REQUIRE( driver.write( "hi", 2 ) );
        REQUIRE( driver.write( "jk", 2 ) );
        REQUIRE( transmitCount == 1 );
        REQUIRE( handle.TxXferSize == 2 );
        REQUIRE( memcmp( handle.pTxBuffPtr, "hi", 2 ) == 0 );
        handle.TxCpltCallback( &foreign );
        REQUIRE( transmitCount == 1 );
        completeTransmit( handle );
        REQUIRE( transmitCount == 2 );
        REQUIRE( handle.TxXferSize == 2 );
        REQUIRE( memcmp( handle.pTxBuffPtr, "jk", 2 ) == 0 );
    }

    SECTION( "RX error events are counted" )
    {
        REQUIRE( driver.start( USART3_IRQn, &handle ) );

        // A framing/parity/noise error leaves the reception running
        error( handle, false );
        REQUIRE( driver.getRXErrorsCounts( false ) == 1 );
        REQUIRE( receive( handle, "ab" ) == 2 );
        REQUIRE( driver.available() );

        // An overrun aborts the reception, which the driver restarts
        error( handle, true );
        REQUIRE( handle.RxState == HAL_UART_STATE_BUSY_RX );
        REQUIRE( driver.getRXErrorsCounts() == 2 );
        REQUIRE( driver.getRXErrorsCounts() == 0 );

        // Restarting the driver clears the counter
        error( handle, false );
        REQUIRE( driver.start( USART3_IRQn, &handle ) );
        REQUIRE( driver.getRXErrorsCounts() == 0 );
    }

    SECTION( "bytes received before an overrun are kept" )
    {
        REQUIRE( driver.start( USART3_IRQn, &handle ) );

        // The overrun aborts the reception: its bytes are committed and the receiver restarted
        error( handle, true, "xy" );
        REQUIRE( handle.RxState == HAL_UART_STATE_BUSY_RX );
        REQUIRE( receiveCount == 2 );
        REQUIRE( receive( handle, "z" ) == 1 );
        REQUIRE( driver.read( buf, sizeof( buf ), numRx ) );
        REQUIRE( numRx == 3 );
        REQUIRE( memcmp( buf, "xyz", 3 ) == 0 );

        // Other errors leave the bytes in the running reception for the next receive event
        error( handle, false, "ab" );
        REQUIRE_FALSE( driver.available() );
        REQUIRE( receive( handle, "c" ) == 3 );
        REQUIRE( driver.read( buf, sizeof( buf ), numRx ) );
        REQUIRE( numRx == 3 );
        REQUIRE( memcmp( buf, "abc", 3 ) == 0 );
    }

    SECTION( "an overrun after a reception that filled the FIFO commits nothing" )
    {
        // The HAL reports the completed reception and then the overrun of the same interrupt
        REQUIRE( driver.start( USART3_IRQn, &handle ) );
        REQUIRE( receive( handle, "abcdefgh" ) == FIFO_SIZE );
        REQUIRE( receiveCount == 1 );
        error( handle, true );
        REQUIRE( driver.read( buf, sizeof( buf ), numRx ) );
        REQUIRE( numRx == FIFO_SIZE );
        REQUIRE( memcmp( buf, "abcdefgh", FIFO_SIZE ) == 0 );
        REQUIRE_FALSE( driver.available() );

        // Reading restarted the receiver
        REQUIRE( handle.RxState == HAL_UART_STATE_BUSY_RX );
    }

    SECTION( "drivers with different instance numbers are independent" )
    {
        USART_TypeDef      otherRegisters;
        UART_HandleTypeDef other;
        initHandle( other, otherRegisters );
        Fifo            otherTxFifo;
        Fifo            otherRxFifo;
        StreamDriver<2> otherDriver( otherTxFifo, otherRxFifo );
        REQUIRE( driver.start( USART3_IRQn, &handle ) );
        REQUIRE( otherDriver.start( USART2_IRQn, &other ) );

        REQUIRE( receive( other, "b" ) == 1 );
        REQUIRE_FALSE( driver.available() );
        REQUIRE( otherDriver.available() );

        otherDriver.stop();
        REQUIRE( receive( handle, "a" ) == 1 );
        REQUIRE( driver.available() );
    }

    SECTION( "an interrupt in flight when the driver is destroyed is dropped" )
    {
        pUART_RxEventCallbackTypeDef rxCallback;
        {
            StreamDriver<3> scoped( txFifo, rxFifo );
            REQUIRE( scoped.start( USART3_IRQn, &handle ) );
            rxCallback = handle.RxEventCallback;
        }
        REQUIRE( handle.RxEventCallback == nullptr );
        rxCallback( &handle, 1 );
        REQUIRE( receiveCount == 1 );
    }

    SECTION( "the receive interrupt wakes a blocked reader" )
    {
        REQUIRE( driver.start( USART3_IRQn, &handle ) );

        // Deliver the data after the reader has blocked
        std::thread isr( [&handle]() {
            std::this_thread::sleep_for( std::chrono::milliseconds( 20 ) );
            receive( handle, "z" );
        } );
        bool        result = driver.read( buf, sizeof( buf ), numRx );
        isr.join();
        REQUIRE( result );
        REQUIRE( numRx == 1 );
        REQUIRE( buf[0] == 'z' );
    }
}
