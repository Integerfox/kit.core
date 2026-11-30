#ifndef KIT_DRIVER_I2C_ST_M32F4_TEST_MOCKHAL_H_
#define KIT_DRIVER_I2C_ST_M32F4_TEST_MOCKHAL_H_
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

/** Host-only subset of the STM32F4 I2C HAL used by MasterIsr.
    The build-specific kit_map.h includes this shim instead of the STM32 BSP.
    Constants and register fields model only the behavior needed by the tests;
    they are not intended to represent real peripheral register values.
 */
#define USE_HAL_I2C_REGISTER_CALLBACKS 1
#define Bsp_yield_on_exit_MAP( value ) ( (void)( value ) )
#define I2C_FIRST_FRAME                1u
#define I2C_FIRST_AND_LAST_FRAME       2u
#define I2C_OTHER_FRAME                3u
#define I2C_OTHER_AND_LAST_FRAME       4u
#define I2C_IT_EVT                     1u
#define I2C_IT_BUF                     2u
#define I2C_IT_ERR                     4u
#define I2C_SR2_MSL                    1u
#define I2C_CR1_STOP                   2u
#define HAL_I2C_ERROR_NONE             0u
#define HAL_I2C_ERROR_BERR             1u
#define HAL_I2C_ERROR_AF               4u
#define HAL_I2C_ERROR_ARLO             2u
#define HAL_I2C_ERROR_TIMEOUT          32u
#define I2C_CCR_CCR                    0x0FFFu
#define I2C_DUTYCYCLE_2                0u
#define I2C_DUTYCYCLE_16_9             0x4000u
// Register writes are modeled in memory; disabling interrupts has no host effect.
#define SET_BIT( reg, bits )                 ( ( reg ) |= ( bits ) )
#define __HAL_I2C_DISABLE_IT( handle, mask ) ( (void)( handle ), (void)( mask ) )

/// Minimal register and handle state inspected by the driver and mock.
struct I2C_TypeDef
{
    uint32_t CR1;
    uint32_t SR2;
};
struct I2C_HandleTypeDef;
typedef void ( *pI2C_CallbackTypeDef )( I2C_HandleTypeDef* );
enum HAL_StatusTypeDef
{
    HAL_OK,
    HAL_ERROR,
    HAL_BUSY
};
enum HAL_I2C_StateTypeDef
{
    HAL_I2C_STATE_RESET,
    HAL_I2C_STATE_READY,
    HAL_I2C_STATE_BUSY_TX,
    HAL_I2C_STATE_BUSY_RX
};
enum HAL_I2C_CallbackIDTypeDef
{
    HAL_I2C_MASTER_TX_COMPLETE_CB_ID,
    HAL_I2C_MASTER_RX_COMPLETE_CB_ID,
    HAL_I2C_ERROR_CB_ID
};
struct I2C_HandleTypeDef
{
    I2C_TypeDef* Instance;
    struct
    {
        uint32_t ClockSpeed;
        uint32_t DutyCycle;
    } Init;
    uint32_t             PreviousState;
    uint16_t             XferCount;
    uint32_t             ErrorCode;
    HAL_I2C_StateTypeDef State;
    pI2C_CallbackTypeDef callbacks[3];
};

/// HAL entry points implemented by MockHal.cpp for the host test executable.
HAL_I2C_StateTypeDef HAL_I2C_GetState( I2C_HandleTypeDef* );
uint32_t             HAL_I2C_GetError( I2C_HandleTypeDef* );
uint32_t             HAL_RCC_GetPCLK1Freq();
HAL_StatusTypeDef    HAL_I2C_Master_Seq_Transmit_IT( I2C_HandleTypeDef*, uint16_t, uint8_t*, uint16_t, uint32_t );
HAL_StatusTypeDef    HAL_I2C_Master_Seq_Receive_IT( I2C_HandleTypeDef*, uint16_t, uint8_t*, uint16_t, uint32_t );
HAL_StatusTypeDef    HAL_I2C_Master_Abort_IT( I2C_HandleTypeDef*, uint16_t );
HAL_StatusTypeDef    HAL_I2C_Init( I2C_HandleTypeDef* );
HAL_StatusTypeDef    HAL_I2C_DeInit( I2C_HandleTypeDef* );
HAL_StatusTypeDef    HAL_I2C_RegisterCallback( I2C_HandleTypeDef*, HAL_I2C_CallbackIDTypeDef, pI2C_CallbackTypeDef );
HAL_StatusTypeDef    HAL_I2C_UnRegisterCallback( I2C_HandleTypeDef*, HAL_I2C_CallbackIDTypeDef );
#endif