# Kit::Driver::SPI::ST::M32F4
@brief namespace description for Kit::Driver::SPI::ST::M32F4
@namespace Kit::Driver::SPI::ST::M32F4 @brief

The M32F4 namespace contains the STM32F4 HAL-based SPI driver 
implementations.  These drivers wrap the STM32 HAL SPI functions into the
Kit::Driver::SPI interface(s).

## SyncDma

`SyncDma<INSTANCE>` implements synchronous reads and writes using HAL DMA
transfers. The calling thread blocks on a Kit binary semaphore until a DMA/SPI
completion callback signals it, or the timeout expires. Use a distinct
`INSTANCE` (for example `SPI3_BASE`) and exclusively owned HAL handle per driver.
Calls must be serialized; chip select remains the caller's responsibility.

The former `SyncIsr` class/header is now `SyncDma`/`SyncDma.h`. The default timeout
override is `OPTION_KIT_DRIVER_SPI_ST_M32F4_SYNC_DMA_DEFAULT_TIMEOUT_MS`.

### CubeMX setup: SPI3 on NUCLEO-F413ZH

1. Keep SPI3 in **Full-Duplex Master**, **8 Bits**, **Software NSS**, with CRC
   disabled. The driver exposes half-duplex operations over this two-line setup.
   DMA does not require the temporary slow-clock override; the existing /8
   prescaler can be tested again, subject to the slave's timing limits.
2. Under **SPI3 > DMA Settings**, add both requests:

   | Request | DMA stream | Channel | Direction |
   | --- | --- | --- | --- |
   | SPI3_RX | DMA1 Stream 0 | 0 | Peripheral to Memory |
   | SPI3_TX | DMA1 Stream 5 | 0 | Memory to Peripheral |

   These mappings are supported by STM32F413. If those streams are occupied,
   Stream 2 is an alternative for RX and Stream 7 for TX, also Channel 0.
   For both requests select **Normal** mode, **Byte** peripheral/memory data
   alignment, **Memory increment enabled**, **Peripheral increment disabled**,
   **FIFO disabled**, and **High** DMA priority.
3. Enable the SPI3 global interrupt and both selected DMA stream interrupts in
   NVIC. On this FreeRTOS BSP, set all three to **preemption priority 5,
   subpriority 0**. Equal preemption priorities prevent nested HAL handlers.
   Keep the HAL timebase interrupt at priority **0**, so HAL's bounded waits
   inside completion handlers can time out.
4. Generate code. Verify that `hspi3.hdmarx` and `hspi3.hdmatx` are linked with
   `__HAL_LINKDMA`, the DMA IRQ handlers call `HAL_DMA_IRQHandler` with their
   respective handles, and the SPI3 handler calls `HAL_SPI_IRQHandler`.
   Keep `USE_HAL_SPI_REGISTER_CALLBACKS` set to **1**.
5. Ensure **`MX_DMA_Init()` runs before `MX_SPI3_Init()`**. This BSP initializes
   peripherals in its hand-written `Bsp_initialize()` in `Api.cpp`, not the
   generated `main.c`: include generated `dma.h` there and call `MX_DMA_Init()`
   after `MX_GPIO_Init()`. CubeMX regeneration alone does not update that
   wrapper.

No application-local IRQ handlers or prescaler overrides are needed. Both DMA
handles must be linked before `start()`; otherwise it returns false. The
checked-in BSP still requires the CubeMX DMA setup above before this driver
can run on hardware.

Read/write buffers must remain valid until the method returns and must be
DMA-accessible (not CCM RAM). Reads zero-fill the receive buffer, then use
`HAL_SPI_Receive_DMA`; HAL sends those dummy bytes while receiving into the
same buffer. Transfers accept 1 through 65535 bytes without allocation.

Errors, timeouts, and partial DMA starts trigger blocking abort/recovery before
returning false. Recovery also aborts companion DMA streams left running by
HAL's error path. If recovery fails, the driver stops; reinitialize the SPI/DMA
hardware before restarting it. The timeout covers the semaphore wait, not HAL
start/cleanup time. `UINT32_MAX` selects an untimed wait.
