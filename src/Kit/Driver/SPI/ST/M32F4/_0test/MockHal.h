#ifndef KIT_DRIVER_SPI_ST_M32F4_TEST_MOCKHAL_H_
#define KIT_DRIVER_SPI_ST_M32F4_TEST_MOCKHAL_H_
/*------------------------------------------------------------------------------
 * Copyright Integer Fox Authors
 *
 * Distributed under the BSD 3 Clause License. See the license agreement at:
 * https://github.com/Integerfox/kit.core/blob/main/LICENSE
 *
 * Redistributions of the source code must retain the above copyright notice.
 *----------------------------------------------------------------------------*/

#include <cstdint>
#include <atomic>

// Host-only HAL subset. Register constants model behavior, not hardware values.
#define USE_HAL_SPI_REGISTER_CALLBACKS       1
#define Bsp_yield_on_exit_MAP( value )       ( (void)( value ) )
#define Bsp_disable_irqs_MAP()               ( (void)0 )
#define Bsp_enable_irqs_MAP()                ( (void)0 )
#define SPI_MODE_SLAVE                       0u
#define SPI_MODE_MASTER                      1u
#define SPI_DIRECTION_2LINES                 2u
#define SPI_DIRECTION_1LINE                  3u
#define SPI_DATASIZE_8BIT                    8u
#define SPI_DATASIZE_16BIT                   16u
#define SPI_CRCCALCULATION_DISABLE           0u
#define SPI_CRCCALCULATION_ENABLE            1u
#define SPI_NSS_HARD_INPUT                   0u
#define SPI_NSS_SOFT                         1u
#define SPI_NSS_HARD_OUTPUT                  2u
#define SPI_CR1_MSTR                         1u
#define SPI_IT_TXE                           1u
#define SPI_IT_RXNE                          2u
#define SPI_IT_ERR                           4u
#define SPI_CR2_TXDMAEN                      1u
#define SPI_CR2_RXDMAEN                      2u
#define SPI_FLAG_MODF                        1u
#define HAL_SPI_ERROR_NONE                   0u
#define HAL_SPI_ERROR_MODF                   1u
#define HAL_SPI_ERROR_DMA                    2u
#define HAL_DMA_ERROR_NONE                   0u
#define HAL_DMA_ERROR_TIMEOUT                1u
#define HAL_DMA_ERROR_NO_XFER                2u
#define CLEAR_BIT( reg, bits )               ( ( reg ) &= ~( bits ) )
#define SET_BIT( reg, bits )                 ( ( reg ) |= ( bits ) )
#define HAL_SPI_ERROR_OVR                    4u
#define DMA_SxCR_EN                          1u
#define DMA_FLAG_TC                          1u
#define DMA_FLAG_HT                          2u
#define DMA_FLAG_TE                          4u
#define DMA_FLAG_FE                          8u
#define DMA_FLAG_DME                         16u
#define __HAL_DMA_GET_TC_FLAG_INDEX( h )     DMA_FLAG_TC
#define __HAL_DMA_GET_HT_FLAG_INDEX( h )     DMA_FLAG_HT
#define __HAL_DMA_GET_TE_FLAG_INDEX( h )     DMA_FLAG_TE
#define __HAL_DMA_GET_FE_FLAG_INDEX( h )     DMA_FLAG_FE
#define __HAL_DMA_GET_DME_FLAG_INDEX( h )    DMA_FLAG_DME
#define __HAL_DMA_CLEAR_FLAG( h, f )         ( ( h )->flags &= ~( f ) )
#define __HAL_DMA_DISABLE( h )               ( ( h )->stuck ? (void)0 : (void)( ( h )->Instance->CR &= ~DMA_SxCR_EN ) )
#define __HAL_UNLOCK( h )                    ( ( h )->Lock = HAL_UNLOCKED )
#define __HAL_SPI_DISABLE_IT( handle, mask ) ( ( handle )->interrupts &= ~( mask ) )
#define __HAL_SPI_DISABLE( handle )          ( ( handle )->enabled = false )
#define __HAL_SPI_GET_FLAG( handle, flag )   ( ( ( handle )->Instance->SR & ( flag ) ) == ( flag ) )
#define __HAL_SPI_CLEAR_MODFFLAG( handle )   ( ( handle )->Instance->SR &= ~SPI_FLAG_MODF, ( handle )->enabled = false )

struct SPI_HandleTypeDef;
typedef void ( *pSPI_CallbackTypeDef )( SPI_HandleTypeDef* );
enum HAL_StatusTypeDef
{
    HAL_OK,
    HAL_ERROR,
    HAL_BUSY,
    HAL_TIMEOUT
};
enum HAL_SPI_StateTypeDef
{
    HAL_SPI_STATE_RESET,
    HAL_SPI_STATE_READY,
    HAL_SPI_STATE_BUSY
};
enum HAL_SPI_CallbackIDTypeDef
{
    HAL_SPI_TX_COMPLETE_CB_ID,
    HAL_SPI_RX_COMPLETE_CB_ID,
    HAL_SPI_ERROR_CB_ID
};
enum HAL_DMA_StateTypeDef
{
    HAL_DMA_STATE_READY,
    HAL_DMA_STATE_BUSY,
    HAL_DMA_STATE_TIMEOUT,
    HAL_DMA_STATE_ABORT
};
enum HAL_LockTypeDef
{
    HAL_UNLOCKED,
    HAL_LOCKED
};
struct DMA_Stream_TypeDef
{
    uint32_t CR = 0;
};
struct DMA_HandleTypeDef
{
    DMA_Stream_TypeDef   regs;
    DMA_Stream_TypeDef*  Instance  = &regs;
    HAL_DMA_StateTypeDef State     = HAL_DMA_STATE_READY;
    HAL_LockTypeDef      Lock      = HAL_UNLOCKED;  // Held from HAL_DMA_Start_IT() until completion/abort
    uint32_t             ErrorCode = HAL_DMA_ERROR_NONE;
    void*                Parent    = nullptr;
    // Atomic: installed by the driver thread while a test thread plays the DMA ISR
    std::atomic<void ( * )( DMA_HandleTypeDef* )> XferErrorCallback{ nullptr };
    void ( *XferAbortCallback )( DMA_HandleTypeDef* ) = nullptr;
    uint32_t flags                                    = 0;      // Pending stream interrupt flags (LISR/HISR)
    bool     stuck                                    = false;  // The enable bit never clears (hardware fault)
};
struct SPI_TypeDef
{
    uint32_t CR1 = SPI_CR1_MSTR;  // As left by HAL_SPI_Init() for a master
    uint32_t CR2 = 0;
    uint32_t SR  = 0;
};
struct SPI_HandleTypeDef
{
    SPI_HandleTypeDef()
    {
        // __HAL_LINKDMA() equivalent
        txDma.Parent = this;
        rxDma.Parent = this;
    }
    SPI_TypeDef        regs;
    SPI_TypeDef*       Instance = &regs;
    DMA_HandleTypeDef  txDma;
    DMA_HandleTypeDef  rxDma;
    DMA_HandleTypeDef* hdmatx = &txDma;
    DMA_HandleTypeDef* hdmarx = &rxDma;
    struct
    {
        uint32_t Mode           = SPI_MODE_MASTER;
        uint32_t Direction      = SPI_DIRECTION_2LINES;
        uint32_t DataSize       = SPI_DATASIZE_8BIT;
        uint32_t CRCCalculation = SPI_CRCCALCULATION_DISABLE;
        uint32_t NSS            = SPI_NSS_SOFT;
    } Init;
    HAL_SPI_StateTypeDef  State         = HAL_SPI_STATE_READY;
    uint32_t              ErrorCode     = HAL_SPI_ERROR_NONE;
    pSPI_CallbackTypeDef  callbacks[3]  = {};
    pSPI_CallbackTypeDef  ErrorCallback = nullptr;  // HAL's registered error callback field
    std::atomic<uint32_t> interrupts{ 0 };          // Atomic: observed by a test thread while the driver waits
    bool                  enabled = false;
};

HAL_SPI_StateTypeDef HAL_SPI_GetState( SPI_HandleTypeDef* );
uint32_t             HAL_SPI_GetError( SPI_HandleTypeDef* );
HAL_StatusTypeDef    HAL_SPI_RegisterCallback( SPI_HandleTypeDef*, HAL_SPI_CallbackIDTypeDef, pSPI_CallbackTypeDef );
HAL_StatusTypeDef    HAL_SPI_UnRegisterCallback( SPI_HandleTypeDef*, HAL_SPI_CallbackIDTypeDef );
HAL_StatusTypeDef    HAL_SPI_Transmit_DMA( SPI_HandleTypeDef*, const uint8_t*, uint16_t );
HAL_StatusTypeDef    HAL_SPI_Receive_DMA( SPI_HandleTypeDef*, uint8_t*, uint16_t );
HAL_StatusTypeDef    HAL_SPI_Abort( SPI_HandleTypeDef* );
HAL_DMA_StateTypeDef HAL_DMA_GetState( DMA_HandleTypeDef* );
uint32_t             HAL_DMA_GetError( DMA_HandleTypeDef* );
HAL_StatusTypeDef    HAL_DMA_Abort( DMA_HandleTypeDef* );
uint32_t             HAL_GetTick();
HAL_StatusTypeDef    HAL_SPI_Transmit( SPI_HandleTypeDef*, const uint8_t*, uint16_t, uint32_t );
HAL_StatusTypeDef    HAL_SPI_Receive( SPI_HandleTypeDef*, uint8_t*, uint16_t, uint32_t );

namespace MockHal {
enum class Outcome
{
    complete,
    error,
    hang,
    startFailure,
    foreignEvent,
    wrongDirection,
    partialStartFailure,
    dmaError,
    txCompleteHang,
    modeFault,
    modeFaultStall,
    completeThenError,
    spiErrorAbortIt
};
extern Outcome            outcome;
extern int                failRegistration;
extern bool               failAbort;
extern unsigned           callCount;
extern unsigned           abortCount;
extern unsigned           dmaAbortCount;
extern bool               failDmaAbort;
extern bool               completeDuringDmaAbort;  // One-shot: the stream finishes as HAL_DMA_Abort() starts
extern bool               abortWasQuiesced;
extern bool               dummyWasZero;
extern const uint8_t*     txBuffer;
extern uint16_t           transferSize;
extern std::atomic<bool>  entered;
extern HAL_StatusTypeDef  pollingStatus;
extern SPI_HandleTypeDef* transferHandle;
extern uint8_t*           rxBuffer;
extern uint32_t           transferTimeout;
extern unsigned           abortCallbackCount;  // HAL SPI_DMAAbortOnError() invocations
void                      reset();

/// Plays HAL_DMA_IRQHandler() for a stream with a pending interrupt-driven abort.
void dmaIrq( DMA_HandleTypeDef* dma );
}
#endif
