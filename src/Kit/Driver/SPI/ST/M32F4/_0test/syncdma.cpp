/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/

#include "catch2/catch_test_macros.hpp"
#include "Kit/Driver/SPI/ST/M32F4/SyncDma.h"
#include "MockHal.h"
#include <chrono>
#include <future>
#include <thread>

using Kit::Driver::SPI::ST::M32F4::SyncDma;
using namespace MockHal;

TEST_CASE( "STM32F4 SPI SyncDma" )
{
    reset();
    SPI_HandleTypeDef handle;
    SyncDma<0>        driver( &handle, 10 );
    uint8_t           data[3] = { 1, 2, 3 };

    SECTION( "lifecycle and registration rollback" )
    {
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        for ( int id = 0; id < 3; ++id )
        {
            failRegistration = id;
            REQUIRE_FALSE( driver.start() );
            for ( auto callback : handle.callbacks )
            {
                REQUIRE( callback == nullptr );
            }
        }
        failRegistration = -1;
        REQUIRE( driver.start() );
        REQUIRE( driver.start() );
        driver.stop();
        driver.stop();
        for ( auto callback : handle.callbacks )
        {
            REQUIRE( callback == nullptr );
        }
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( driver.start() );
    }
    SECTION( "instance can be reused after the previous owner stops" )
    {
        SPI_HandleTypeDef other;
        SyncDma<0>        duplicate( &other );
        REQUIRE( driver.start() );
        duplicate.stop();
        REQUIRE( driver.write( data, sizeof( data ) ) );
        driver.stop();
        REQUIRE( duplicate.start() );
        REQUIRE( duplicate.write( data, sizeof( data ) ) );
        driver.stop();
        REQUIRE( duplicate.read( data, sizeof( data ) ) );
    }
    SECTION( "both DMA handles must be linked before start" )
    {
        handle.hdmatx = nullptr;
        REQUIRE_FALSE( driver.start() );
        REQUIRE( handle.callbacks[HAL_SPI_TX_COMPLETE_CB_ID] == nullptr );
        handle.hdmatx = &handle.txDma;
        handle.hdmarx = nullptr;
        REQUIRE_FALSE( driver.start() );
        handle.hdmarx = &handle.rxDma;
        REQUIRE( driver.start() );
    }
    SECTION( "start rejects unsupported SPI configurations" )
    {
        handle.Init.Mode = SPI_MODE_SLAVE;
        REQUIRE_FALSE( driver.start() );
        handle.Init.Mode      = SPI_MODE_MASTER;
        handle.Init.Direction = SPI_DIRECTION_1LINE;
        REQUIRE_FALSE( driver.start() );
        handle.Init.Direction = SPI_DIRECTION_2LINES;
        handle.Init.DataSize  = SPI_DATASIZE_16BIT;
        REQUIRE_FALSE( driver.start() );
        handle.Init.DataSize       = SPI_DATASIZE_8BIT;
        handle.Init.CRCCalculation = SPI_CRCCALCULATION_ENABLE;
        REQUIRE_FALSE( driver.start() );
        REQUIRE( handle.callbacks[HAL_SPI_TX_COMPLETE_CB_ID] == nullptr );
        handle.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
        handle.Instance->CR1       = 0;
        REQUIRE_FALSE( driver.start() );
        handle.Instance->CR1 = SPI_CR1_MSTR;
        REQUIRE( driver.start() );
    }
    SECTION( "distinct instances route independently" )
    {
        SPI_HandleTypeDef other;
        SyncDma<1>        second( &other );
        REQUIRE( driver.start() );
        REQUIRE( second.start() );
        REQUIRE( driver.write( data, sizeof( data ) ) );
        REQUIRE( second.read( data, sizeof( data ) ) );
    }
    SECTION( "synchronous completion and dummy bytes" )
    {
        REQUIRE( driver.start() );
        REQUIRE( driver.write( data, sizeof( data ) ) );
        REQUIRE( txBuffer == data );
        REQUIRE( transferSize == sizeof( data ) );
        REQUIRE( data[0] == 1 );
        REQUIRE( driver.read( data, sizeof( data ) ) );
        REQUIRE( dummyWasZero );
        REQUIRE( data[0] == 0xA5 );
        REQUIRE( data[2] == 0xA5 );
        outcome = Outcome::hang;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( abortCount == 1 );
    }
    SECTION( "byte count boundaries" )
    {
        REQUIRE( driver.start() );
        REQUIRE_FALSE( driver.write( nullptr, 1 ) );
        REQUIRE_FALSE( driver.read( nullptr, 1 ) );
        REQUIRE_FALSE( driver.write( data, 0 ) );
        REQUIRE_FALSE( driver.read( data, 0 ) );
        REQUIRE_FALSE( driver.write( data, size_t( UINT16_MAX ) + 1 ) );
        REQUIRE_FALSE( driver.read( data, size_t( UINT16_MAX ) + 1 ) );
        REQUIRE( callCount == 0 );
        static uint8_t maximum[UINT16_MAX];
        REQUIRE( driver.write( maximum, sizeof( maximum ) ) );
        REQUIRE( transferSize == UINT16_MAX );
        REQUIRE( driver.read( maximum, sizeof( maximum ) ) );
        REQUIRE( dummyWasZero );
    }
    SECTION( "failed start does not wait or abort" )
    {
        REQUIRE( driver.start() );
        outcome = Outcome::startFailure;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( abortCount == 0 );
        outcome = Outcome::complete;
        REQUIRE( driver.write( data, sizeof( data ) ) );
    }
    SECTION( "errors and timeouts quiesce buffers and permit next transfer" )
    {
        REQUIRE( driver.start() );
        for ( auto failure : { Outcome::error, Outcome::hang, Outcome::foreignEvent, Outcome::wrongDirection } )
        {
            outcome = failure;
            REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
            REQUIRE( abortWasQuiesced );
            REQUIRE( handle.hdmatx->State == HAL_DMA_STATE_READY );
            REQUIRE( handle.hdmarx->State == HAL_DMA_STATE_READY );
            outcome = Outcome::complete;
            REQUIRE( driver.write( data, sizeof( data ) ) );
        }
        REQUIRE( abortCount == 4 );
    }
    SECTION( "partial DMA start failure aborts the already started RX stream" )
    {
        REQUIRE( driver.start() );
        outcome = Outcome::partialStartFailure;
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( abortCount == 1 );
        REQUIRE( abortWasQuiesced );
        REQUIRE( handle.hdmarx->State == HAL_DMA_STATE_READY );
        outcome = Outcome::complete;
        REQUIRE( driver.read( data, sizeof( data ) ) );
    }
    SECTION( "DMA errors abort a companion stream even when SPI requests are cleared" )
    {
        REQUIRE( driver.start() );
        outcome = Outcome::dmaError;
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( dmaAbortCount == 1 );
        REQUIRE( handle.hdmatx->State == HAL_DMA_STATE_READY );
        REQUIRE( handle.hdmarx->State == HAL_DMA_STATE_READY );
        outcome = Outcome::complete;
        REQUIRE( driver.read( data, sizeof( data ) ) );
    }
    SECTION( "error reported after completion fails the transfer and recovers" )
    {
        REQUIRE( driver.start() );
        outcome = Outcome::completeThenError;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( abortCount == 1 );
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( abortCount == 2 );
        outcome = Outcome::complete;
        REQUIRE( driver.write( data, sizeof( data ) ) );
        REQUIRE( driver.read( data, sizeof( data ) ) );
    }
    SECTION( "read timeout after TX DMA completion recovers without stopping" )
    {
        REQUIRE( driver.start() );
        outcome = Outcome::txCompleteHang;
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( abortCount == 1 );
        REQUIRE( handle.hdmatx->State == HAL_DMA_STATE_READY );
        REQUIRE( handle.hdmarx->State == HAL_DMA_STATE_READY );
        outcome = Outcome::complete;
        REQUIRE( driver.read( data, sizeof( data ) ) );
    }
    SECTION( "DMA stream finishing during abort is not an abort failure" )
    {
        REQUIRE( driver.start() );
        outcome                = Outcome::hang;
        completeDuringDmaAbort = true;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( dmaAbortCount == 1 );
        REQUIRE_FALSE( completeDuringDmaAbort );
        outcome = Outcome::complete;
        REQUIRE( driver.write( data, sizeof( data ) ) );
    }
    SECTION( "mode fault stops the driver until the HAL is re-initialized" )
    {
        REQUIRE( driver.start() );
        outcome = Outcome::modeFault;
        SECTION( "write with hardware NSS input (HAL error code)" )
        {
            handle.Init.NSS = SPI_NSS_HARD_INPUT;
            REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        }
        SECTION( "write (flag polled after completion)" )
        {
            REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
            REQUIRE_FALSE( __HAL_SPI_GET_FLAG( &handle, SPI_FLAG_MODF ) );
        }
        SECTION( "stalled write (flag polled after timeout)" )
        {
            outcome = Outcome::modeFaultStall;
            REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
            REQUIRE( abortCount == 1 );
            REQUIRE_FALSE( __HAL_SPI_GET_FLAG( &handle, SPI_FLAG_MODF ) );
        }
        SECTION( "read (HAL error code)" )
        {
            REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        }
        outcome = Outcome::complete;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( callCount == 1 );
        REQUIRE_FALSE( driver.start() );
        handle.Instance->CR1 |= SPI_CR1_MSTR;  // HAL_SPI_Init()
        REQUIRE( driver.start() );
        REQUIRE( driver.write( data, sizeof( data ) ) );
    }
    SECTION( "stream left mid-abort by the SPI error ISR is stopped and its abort completed" )
    {
        REQUIRE( driver.start() );
        outcome = Outcome::spiErrorAbortIt;
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( abortCallbackCount == 1 );
        REQUIRE( ( handle.hdmatx->Instance->CR & DMA_SxCR_EN ) == 0 );
        REQUIRE( handle.hdmatx->State == HAL_DMA_STATE_READY );
        REQUIRE( handle.hdmatx->Lock == HAL_UNLOCKED );
        REQUIRE( handle.hdmatx->XferAbortCallback == nullptr );
        REQUIRE( handle.hdmatx->flags == 0 );

        // The stream's deferred IRQ cannot report a stale abort.
        dmaIrq( handle.hdmatx );
        REQUIRE( abortCallbackCount == 1 );
        outcome = Outcome::complete;
        REQUIRE( driver.read( data, sizeof( data ) ) );
    }
    SECTION( "stream that cannot be stopped stops the driver and blocks restart" )
    {
        REQUIRE( driver.start() );
        outcome            = Outcome::spiErrorAbortIt;
        handle.txDma.stuck = true;
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        outcome = Outcome::complete;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( callCount == 1 );
        REQUIRE_FALSE( driver.start() );

        // Once the hardware stops the stream, the driver can be restarted.
        handle.txDma.stuck = false;
        dmaIrq( handle.hdmatx );
        REQUIRE( driver.start() );
        REQUIRE( driver.write( data, sizeof( data ) ) );
    }
    SECTION( "companion DMA abort failure stops the driver" )
    {
        REQUIRE( driver.start() );
        outcome      = Outcome::dmaError;
        failDmaAbort = true;
        REQUIRE_FALSE( driver.read( data, sizeof( data ) ) );
        REQUIRE( dmaAbortCount == 1 );
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( callCount == 1 );
    }
    SECTION( "late callback cannot leave a stale semaphore signal" )
    {
        REQUIRE( driver.start() );
        auto callback = handle.callbacks[HAL_SPI_TX_COMPLETE_CB_ID];
        outcome       = Outcome::hang;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        callback( &handle );
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( abortCount == 2 );
    }
    SECTION( "abort failure stops driver and allows explicit restart" )
    {
        REQUIRE( driver.start() );
        outcome   = Outcome::hang;
        failAbort = true;
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE_FALSE( driver.write( data, sizeof( data ) ) );
        REQUIRE( callCount == 1 );
        for ( auto callback : handle.callbacks )
        {
            REQUIRE( callback == nullptr );
        }
        failAbort = false;
        outcome   = Outcome::complete;
        REQUIRE( driver.start() );
        REQUIRE( driver.write( data, sizeof( data ) ) );
    }
}

TEST_CASE( "SPI DMA completion wakes a caller blocked on a Kit semaphore" )
{
    reset();
    SPI_HandleTypeDef handle;
    uint32_t          timeout = 1000;
    SECTION( "finite wait" )
    {
    }
    SECTION( "untimed wait" )
    {
        timeout = UINT32_MAX;
    }
    SyncDma<0> driver( &handle, timeout );
    uint8_t    data = 1;
    REQUIRE( driver.start() );
    outcome       = Outcome::hang;
    auto caller   = std::async( std::launch::async, [&]() { return driver.write( &data, 1 ); } );
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds( 1 );
    while ( !entered && std::chrono::steady_clock::now() < deadline )
    {
        std::this_thread::yield();
    }
    bool didEnter        = entered;
    auto beforeInterrupt = caller.wait_for( std::chrono::milliseconds( 20 ) );
    handle.State         = HAL_SPI_STATE_READY;
    handle.interrupts    = 0;
    handle.callbacks[HAL_SPI_TX_COMPLETE_CB_ID]( &handle );
    bool result = caller.get();
    REQUIRE( didEnter );
    REQUIRE( beforeInterrupt == std::future_status::timeout );
    REQUIRE( result );
}

TEST_CASE( "SPI DMA error interrupt state while a transfer waits" )
{
    reset();
    SPI_HandleTypeDef handle;
    bool              readTransfer     = false;
    bool              expectErrEnabled = true;
    SECTION( "write with soft NSS disables ERRIE" )
    {
        expectErrEnabled = false;
    }
    SECTION( "write with hardware NSS output disables ERRIE" )
    {
        handle.Init.NSS  = SPI_NSS_HARD_OUTPUT;
        expectErrEnabled = false;
    }
    SECTION( "write with hardware NSS input keeps ERRIE for mode faults" )
    {
        handle.Init.NSS = SPI_NSS_HARD_INPUT;
    }
    SECTION( "read keeps ERRIE" )
    {
        readTransfer = true;
    }
    SyncDma<0> driver( &handle, 1000 );
    uint8_t    data = 1;
    REQUIRE( driver.start() );
    outcome       = Outcome::hang;
    auto caller   = std::async( std::launch::async, [&]() { return readTransfer ? driver.read( &data, 1 ) : driver.write( &data, 1 ); } );
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds( 1 );
    while ( !entered && std::chrono::steady_clock::now() < deadline )
    {
        std::this_thread::yield();
    }

    // Once the caller is blocked, the driver has finished configuring interrupts.
    bool blocked      = caller.wait_for( std::chrono::milliseconds( 50 ) ) == std::future_status::timeout;
    bool errEnabled   = ( handle.interrupts & SPI_IT_ERR ) != 0;
    handle.State      = HAL_SPI_STATE_READY;
    handle.interrupts = 0;
    handle.callbacks[readTransfer ? HAL_SPI_RX_COMPLETE_CB_ID : HAL_SPI_TX_COMPLETE_CB_ID]( &handle );
    REQUIRE( caller.get() );
    REQUIRE( blocked );
    REQUIRE( errEnabled == expectErrEnabled );
}

TEST_CASE( "TX DMA error during an untimed read is reported" )
{
    reset();
    SPI_HandleTypeDef handle;
    SyncDma<0>        driver( &handle, UINT32_MAX );
    uint8_t           data[3] = {};
    REQUIRE( driver.start() );
    outcome       = Outcome::hang;
    auto caller   = std::async( std::launch::async, [&]() { return driver.read( data, sizeof( data ) ); } );
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds( 1 );
    while ( handle.hdmatx->XferErrorCallback.load() == nullptr && std::chrono::steady_clock::now() < deadline )
    {
        std::this_thread::yield();
    }

    // Play HAL_DMA_IRQHandler for a TX transfer error: the stream is disabled
    // and unlocked, then its error callback (if any) runs. RX stays busy
    // without clocks.
    handle.hdmatx->Instance->CR &= ~DMA_SxCR_EN;
    handle.hdmatx->State         = HAL_DMA_STATE_READY;
    handle.hdmatx->Lock          = HAL_UNLOCKED;
    auto txError                 = handle.hdmatx->XferErrorCallback.load();
    if ( txError )
    {
        txError( handle.hdmatx );
    }
    bool reported = caller.wait_for( std::chrono::seconds( 1 ) ) == std::future_status::ready;
    if ( !reported )
    {
        // Release the blocked caller so the failure is reported instead of hanging.
        handle.callbacks[HAL_SPI_RX_COMPLETE_CB_ID]( &handle );
    }
    bool result = caller.get();
    REQUIRE( reported );
    REQUIRE_FALSE( result );
    REQUIRE( abortCount == 1 );
    REQUIRE( handle.hdmarx->State == HAL_DMA_STATE_READY );
    outcome = Outcome::complete;
    REQUIRE( driver.read( data, sizeof( data ) ) );
}
