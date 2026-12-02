#ifndef KIT_IO_SERIAL_ST_M32F4_TEST_MOCKHAL_H_
#define KIT_IO_SERIAL_ST_M32F4_TEST_MOCKHAL_H_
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

/** Host-only subset of the STM32F4 UART HAL and BSP used by StreamDriver.
    The build-specific kit_map.h includes this shim instead of the STM32 BSP.
    The state values, flag values, and flag macros mirror the ST HAL; the
    handle models only the fields needed by the tests.
 */
#define USE_HAL_UART_REGISTER_CALLBACKS               1
#define Bsp_yield_on_exit_MAP( value )                ( (void)( value ) )
#define Bsp_NVIC_disable_irq( irqNum )                HAL_NVIC_DisableIRQ( irqNum )
#define Bsp_NVIC_enable_irq( irqNum )                 HAL_NVIC_EnableIRQ( irqNum )

#define UART_FLAG_PE                                  0x01u
#define UART_FLAG_FE                                  0x02u
#define UART_FLAG_NE                                  0x04u
#define UART_FLAG_ORE                                 0x08u
#define __HAL_UART_GET_FLAG( __HANDLE__, __FLAG__ )   ( ( ( __HANDLE__ )->Instance->SR & ( __FLAG__ ) ) == ( __FLAG__ ) )
#define __HAL_UART_CLEAR_FLAG( __HANDLE__, __FLAG__ ) ( ( __HANDLE__ )->Instance->SR = ~( __FLAG__ ) )

enum FlagStatus
{
    RESET = 0,
    SET   = 1
};
enum IRQn_Type
{
    WWDG_IRQn   = 0,
    USART2_IRQn = 38,
    USART3_IRQn = 39
};
enum HAL_StatusTypeDef
{
    HAL_OK,
    HAL_ERROR,
    HAL_BUSY
};
enum HAL_UART_StateTypeDef
{
    HAL_UART_STATE_RESET   = 0x00,
    HAL_UART_STATE_READY   = 0x20,
    HAL_UART_STATE_BUSY_TX = 0x21,
    HAL_UART_STATE_BUSY_RX = 0x22
};
enum HAL_UART_CallbackIDTypeDef
{
    HAL_UART_TX_COMPLETE_CB_ID = 0x01,
    HAL_UART_ERROR_CB_ID       = 0x04
};

/// Minimal register and handle state inspected by the driver and mock.
struct USART_TypeDef
{
    uint32_t SR;
};
struct UART_HandleTypeDef;
typedef void ( *pUART_CallbackTypeDef )( UART_HandleTypeDef* );
typedef void ( *pUART_RxEventCallbackTypeDef )( UART_HandleTypeDef*, uint16_t );
struct UART_HandleTypeDef
{
    USART_TypeDef*               Instance;
    HAL_UART_StateTypeDef        gState;
    HAL_UART_StateTypeDef        RxState;
    const uint8_t*               pTxBuffPtr;
    uint16_t                     TxXferSize;
    uint8_t*                     pRxBuffPtr;
    uint16_t                     RxXferSize;
    pUART_CallbackTypeDef        TxCpltCallback;
    pUART_CallbackTypeDef        ErrorCallback;
    pUART_RxEventCallbackTypeDef RxEventCallback;
};

/// HAL entry points implemented by MockHal.cpp for the host test executable.
void                  HAL_NVIC_DisableIRQ( IRQn_Type );
void                  HAL_NVIC_EnableIRQ( IRQn_Type );
HAL_UART_StateTypeDef HAL_UART_GetState( const UART_HandleTypeDef* );
HAL_StatusTypeDef     HAL_UART_Transmit_IT( UART_HandleTypeDef*, const uint8_t*, uint16_t );
HAL_StatusTypeDef     HAL_UARTEx_ReceiveToIdle_IT( UART_HandleTypeDef*, uint8_t*, uint16_t );
HAL_StatusTypeDef     HAL_UART_Abort_IT( UART_HandleTypeDef* );
HAL_StatusTypeDef     HAL_UART_RegisterCallback( UART_HandleTypeDef*, HAL_UART_CallbackIDTypeDef, pUART_CallbackTypeDef );
HAL_StatusTypeDef     HAL_UART_UnRegisterCallback( UART_HandleTypeDef*, HAL_UART_CallbackIDTypeDef );
HAL_StatusTypeDef     HAL_UART_RegisterRxEventCallback( UART_HandleTypeDef*, pUART_RxEventCallbackTypeDef );
HAL_StatusTypeDef     HAL_UART_UnRegisterRxEventCallback( UART_HandleTypeDef* );
#endif
