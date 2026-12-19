#ifndef KIT_DRIVER_DIO_ST_M32F4_TEST_MOCKHAL_H_
#define KIT_DRIVER_DIO_ST_M32F4_TEST_MOCKHAL_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/
/** @file */

#include <stdint.h>

struct GPIO_TypeDef
{
    uint32_t ODR;
};

enum GPIO_PinState
{
    GPIO_PIN_RESET,
    GPIO_PIN_SET
};

#define GPIO_PIN_5 ( 1u << 5 )

namespace MockHal {
extern GPIO_TypeDef* lastPort;
extern uint16_t      lastPin;
extern unsigned      writeCount;
extern unsigned      readCount;
extern unsigned      toggleCount;

void reset();
}

extern "C"
{
    void          HAL_GPIO_WritePin( GPIO_TypeDef*, uint16_t, GPIO_PinState );
    GPIO_PinState HAL_GPIO_ReadPin( GPIO_TypeDef*, uint16_t );
    void          HAL_GPIO_TogglePin( GPIO_TypeDef*, uint16_t );
}

#endif
