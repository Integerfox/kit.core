/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include "MockHal.h"

namespace MockHal {
GPIO_TypeDef* lastPort;
uint16_t      lastPin;
unsigned      writeCount;
unsigned      readCount;
unsigned      toggleCount;

void reset()
{
    lastPort    = nullptr;
    lastPin     = 0;
    writeCount  = 0;
    readCount   = 0;
    toggleCount = 0;
}
}

extern "C"
{
    void HAL_GPIO_WritePin( GPIO_TypeDef* port, uint16_t pin, GPIO_PinState state )
    {
        MockHal::lastPort = port;
        MockHal::lastPin  = pin;
        ++MockHal::writeCount;
        if ( state == GPIO_PIN_SET )
        {
            port->ODR |= pin;
        }
        else
        {
            port->ODR &= ~static_cast<uint32_t>( pin );
        }
    }

    GPIO_PinState HAL_GPIO_ReadPin( GPIO_TypeDef* port, uint16_t pin )
    {
        MockHal::lastPort = port;
        MockHal::lastPin  = pin;
        ++MockHal::readCount;
        return ( port->ODR & pin ) != 0 ? GPIO_PIN_SET : GPIO_PIN_RESET;
    }

    void HAL_GPIO_TogglePin( GPIO_TypeDef* port, uint16_t pin )
    {
        MockHal::lastPort = port;
        MockHal::lastPin  = pin;
        ++MockHal::toggleCount;
        port->ODR ^= pin;
    }
}
