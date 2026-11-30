# Kit::Driver::I2C::ST::M32F4
@brief namespace description for Kit::Driver::I2C::ST::M32F4
@namespace Kit::Driver::I2C::ST::M32F4 @brief

The M32F4 namespace contains the STM32F4 HAL-based I2C driver 
implementations.  These drivers wrap the STM32 HAL I2C functions into the
Kit::Driver::I2C interface(s).

## MasterIsr integration

Enable `USE_HAL_I2C_REGISTER_CALLBACKS` and the peripheral's event and error
interrupts in CubeMX. Ensure the generated IRQ handlers call
`HAL_I2C_EV_IRQHandler` and `HAL_I2C_ER_IRQHandler` with the appropriate
handle. Construct one driver for each initialized handle, using a distinct
template instance number for each concurrently started driver:

```cpp
Kit::Driver::I2C::ST::M32F4::MasterIsr<0> bus1( &hi2c1 );
Kit::Driver::I2C::ST::M32F4::MasterIsr<1> bus2( &hi2c2 );

bool started = bus1.start();
```

`start()` registers the transmit, receive and error callbacks; no application
callback forwarding is needed. It fails if registration fails or the handle is
not ready. The application must ensure that no two started drivers use the
same instance number or I2C handle; the driver does not check for duplicates.
`stop()` unregisters these callbacks, restoring the HAL's default callbacks,
and releases the instance number. The application must not replace these HAL
callbacks while the driver is started. Keep each handle alive until its driver
is stopped or destroyed. Start, stop and transaction calls must not overlap,
including start and stop calls on different driver instances.

The interface is synchronous: the calling thread blocks on a Kit binary
semaphore while interrupts perform the transfer. Call it from thread context
with scheduling enabled. On FreeRTOS, configure both I2C IRQ priorities to
permit calls to ISR-safe FreeRTOS APIs. The HAL itself can spend additional time checking a busy bus
when a transfer is initiated. A `noStop` transfer retains the bus until the
next transfer or `stop()`; baud-rate changes are ignored while it is retained.
Only arbitration loss and timeout are retried. A timeout may require HAL
deinitialization and reinitialization of the peripheral; a physically stuck
bus can require board-specific recovery.

The semaphore is constructed with the driver. On FreeRTOS, its implementation
uses `xSemaphoreCreateBinary`, so create drivers during initialization if the
application prohibits dynamic allocation after startup. On bare-metal Kit
platforms the semaphore wait itself polls because there is no scheduler.

