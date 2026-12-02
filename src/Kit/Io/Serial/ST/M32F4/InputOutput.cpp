/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "InputOutput.h"

///
using namespace Kit::Io::Serial::ST::M32F4;


////////////////////////////////////
InputOutput::InputOutput( StreamDriverBase& driver ) noexcept
    : m_driver( driver )
{
}


InputOutput::~InputOutput( void )
{
    close();
}


bool InputOutput::start( IRQn_Type           uartIrqNum,
                         UART_HandleTypeDef* uartHdlToUse ) noexcept
{
    return m_driver.start( uartIrqNum, uartHdlToUse );
}


////////////////////////////////////
bool InputOutput::read( void* buffer, Kit::Type::SSize_T numBytes, Kit::Type::SSize_T& bytesRead ) noexcept
{
    return m_driver.read( buffer, numBytes, bytesRead );
}

bool InputOutput::available() noexcept
{
    return m_driver.available();
}

size_t InputOutput::getRxErrorsCounts( bool clearCount ) noexcept
{
    return m_driver.getRXErrorsCounts( clearCount );
}


////////////////////////////////////
bool InputOutput::write( const void* buffer, Kit::Type::SSize_T maxBytes, Kit::Type::SSize_T& bytesWritten ) noexcept
{
    // On failure the number of bytes queued (if any) is unknown -->report none
    bool result  = m_driver.write( buffer, maxBytes );
    bytesWritten = result ? maxBytes : 0;
    return result;
}


void InputOutput::flush() noexcept
{
    // Not supported/has no meaning for a serial port
}

bool InputOutput::isEos() noexcept
{
    // Does not really have meaning for serial port (assuming the serial port is opened/active)
    return false;
}

void InputOutput::close() noexcept
{
    m_driver.stop();
}
