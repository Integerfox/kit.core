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
Kit::Driver::I2C::ST::M32F4::MasterIsr<I2C1_BASE> bus1( &hi2c1 );
Kit::Driver::I2C::ST::M32F4::MasterIsr<I2C2_BASE> bus2( &hi2c2 );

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
after Kit scheduling has been enabled. Configure both I2C IRQ priorities to
permit calling the Kit `BSemaphore::su_signal()` method from an ISR. The event
and error IRQs **must** have the same preemption priority so that their
handlers never nest; neither the driver's callbacks nor the ST HAL I2C IRQ
handlers are re-entrant. The HAL itself can spend additional time checking a
busy bus when a transfer is initiated. A `noStop` transfer retains the bus until the
next transfer or `stop()`; baud-rate changes are rejected while it is retained.
The baud rate can be at most 400 kHz and at least about PCLK1 / 8190 Hz
(~5.9 kHz with a 48 MHz APB1 clock); slower rates overflow the peripheral's
clock divider and are rejected.
Only arbitration loss and timeout are retried, and never for a transfer that
continues a bus retained by a `noStop` transfer. A timeout may require HAL
deinitialization and reinitialization of the peripheral; a physically stuck
bus can require board-specific recovery.

The semaphore is constructed with the driver. Depending on the Kit OSAL
platform, constructing a semaphore may allocate memory, so create drivers
during initialization if the application prohibits dynamic allocation after
startup.

The default transaction timeout is set by
`OPTION_KIT_DRIVER_I2C_ST_M32F4_MASTER_ISR_DEFAULT_TIMEOUT_MS` (1000 ms), which
can be overridden in the project's `kit_config.h`.

