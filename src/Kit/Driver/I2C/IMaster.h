#ifndef Driver_I2C_Master_h_
#define Driver_I2C_Master_h_
/*-----------------------------------------------------------------------------
 * This file is part of the Colony.Core Project.  The Colony.Core Project is an
 * open source project with a BSD type of licensing agreement.  See the license
 * agreement (license.txt) in the top/ directory or on the Internet at
 * http://integerfox.com/colony.core/license.txt
 *
 * Copyright (c) 2014-2025  John T. Taylor
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */


#include <stdint.h>
#include <stdlib.h>
#include "Kit/Driver/IStart.h"
#include "Kit/Driver/IStop.h"

///
namespace Kit {
///
namespace Driver {
///
namespace I2C {


/** This class defines a non-platform specific interface for an I2C master device
    driver. The intended usage is to create ONE driver per physical I2C bus, i.e.
    the driver instance can shared with multiple clients.

    NOTE: Zero length transfers (writeToDevice(), readFromDevice() and 
          writeToReadFromDevice()) are NOT allowed.

    The driver is NOT thread safe.  It is the responsibility of the Application
    to ensure thread safety when driver is used and/or shared with multiple
    clients.
 */
class IMaster : public virtual Kit::Driver::IStart,
                public virtual Kit::Driver::IStop
{
public:
    /// Result codes
    enum Result_T
    {
        eSUCCESS = 0,  //!< Operation was successful
        eNO_ACK,       //!< No acknowledgment received for the device address or the device is not present
        eDATA_NACK,    //!< No acknowledgment received for a data byte
        eLOST_ARB,     //!< Arbitration was lost during the operation
        eTIMEOUT,      //!< The operation was aborted due to a timeout error
        eNOT_STARTED,  //!< The driver was not properly started
        eERROR         //!< Generic/non-classified error
    };

public:
    /** This method writes 'numBytesToTransmit' from 'srcData' to the I2C
        peripheral device.

        If 'noStop' is true, the driver retains control of the bus at the end
        of the transfer (no Stop is issued), and the next I2C transaction will
        begin with a Restart rather than a Start.
     */
    virtual Result_T writeToDevice( uint8_t     device7BitAddress,
                                    uint16_t    numBytesToTransmit,
                                    const void* srcData,
                                    bool        noStop     = false,
                                    uint8_t     numRetries = 0 ) noexcept = 0;

    /** This method reads 'numBytesToRead' bytes from the I2C peripheral device
        into 'dstData'. The application is RESPONSIBLE for ensure that 'dstData'
        is AT LEAST 'numBytesToRead' in size.

        If 'noStop' is true, the driver retains control of the bus at the end
        of the transfer (no Stop is issued), and the next transfer will begin
        with a Restart rather than a Start.
     */
    virtual Result_T readFromDevice( uint8_t  device7BitAddress,
                                     uint16_t numBytesToRead,
                                     void*    dstData,
                                     bool     noStop     = false,
                                     uint8_t  numRetries = 0 ) noexcept = 0;

public:
    /** The method performs an atomic write-then-read operation - i.e., the write
        and read phases are executed as a single, uninterrupted transaction at
        the driver level.  Because the operation is done at the driver level, the
        timing between the write and read transaction is not subject to
        thread scheduling and will not be artificially extended by a thread
        switch.

        Retry behaviour: on arbitration loss or timeout the ENTIRE combined
        transaction is retried (when 'numRetries >0), including the write phase.
        Callers whose write payload has side effects (e.g. writing a word value
        to a device register) must be aware that the device may receive the
        write more than once before a successful read is obtained.
     */
    virtual Result_T writeToReadFromDevice( uint8_t     device7BitAddr,
                                            uint16_t    numBytesToTransmit,
                                            const void* srcData,
                                            uint16_t    numBytesToRead,
                                            void*       dstData,
                                            uint8_t     numRetries = 0 ) noexcept = 0;

public:
    /// Convenience method for common I2C operation
    inline Result_T registerWriteByte( uint8_t device7BitAddress,
                                       uint8_t reg,
                                       uint8_t value,
                                       bool    noStop     = false,
                                       uint8_t numRetries = 0 )
    {
        uint8_t buffer[2] = { reg, value };
        return writeToDevice( device7BitAddress, sizeof( buffer ), buffer, noStop, numRetries );
    }

    /// Convenience method for common I2C operation
    inline Result_T registerWriteWord( uint8_t  device7BitAddress,
                                       uint8_t  reg,
                                       uint16_t value,
                                       bool     noStop     = false,
                                       uint8_t  numRetries = 0 )
    {
        uint8_t buffer[3] = { reg, static_cast<uint8_t>( value >> 8 ), static_cast<uint8_t>( value & 0xFF ) };
        return writeToDevice( device7BitAddress, sizeof( buffer ), buffer, noStop, numRetries );
    }

    /// Convenience method for common I2C operation
    template <class READ_TYPE>
    inline Result_T registerRead( uint8_t    device7BitAddress,
                                  uint8_t    reg,
                                  READ_TYPE& dstReadResult,
                                  uint8_t    numRetries = 0 )
    {
        Result_T result;
        result = writeToReadFromDevice( device7BitAddress,
                                        sizeof( reg ),
                                        &reg,
                                        sizeof( dstReadResult ),
                                        &dstReadResult,
                                        numRetries );
        return result;
    }

public:
    /** This method changes the default/current I2C baud-rate.  The application
        is responsible for setting values that are supported by the actual
        platform hardware.  The method returns the previous baud rate setting.
        
        A return value of of SIZE_MAX indicates an error occurred (e.g. driver
        has not been started).

        Baud rate is Hz, e.g. 100kHz is 100000.

        The default baud rate is specific to the concrete driver.

        NOTE: This method can ONLY be called when there is no I2C transaction
              in progress.  The Application is RESPONSIBLE for enforcing this
              constraint.

        This method can NOT be called before start() is called.
     */
    virtual size_t setBaudRate( size_t newBaudRateHz ) noexcept = 0;

    /** This method changes the default/current timeout duration.  The timeout
        duration is the maximum amount of time, in milliseconds, the driver
        will wait for a I2C transaction to complete.   The method returns the
        previous timeout setting.  A return value of UINT32_MAX indicates an
        error occurred (e.g. driver has not been started).

        The default timeout is specific to the concrete driver.

        NOTE: This method can ONLY be called when there is no I2C transaction
              in progress.  The Application is RESPONSIBLE for enforcing this
              constraint.

        This method can NOT be called before start() is called.
     */
    virtual uint32_t setTransactionTimeout( uint32_t maxTimeMs ) noexcept = 0;


public:
    /// Virtual destructor
    virtual ~IMaster() {}
};


}  // end namespaces
}
}
#endif  // end header latch