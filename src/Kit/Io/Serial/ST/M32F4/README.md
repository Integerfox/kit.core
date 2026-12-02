# Kit::Io::Serial::ST::M32F4
@brief namespace description for Kit::Io::Serial::ST::M32F4
@namespace Kit::Io::Serial::ST::M32F4 @brief

The M32F4 namespace provides implementation of the Kit::Io::Output interface over a serial port using a STM32F4xxx MCU.

NOTE: There appears to be a macro defined as STM32F4 in the HAL stuff -->e.g. cant use STM32F4 as namespace name

The implementation is DEPENDANT on FreeRTOS and ST's HAL layer/SDK for managing the UART registers, state, interrupts, etc.

## StreamDriver integration

Enable `USE_HAL_UART_REGISTER_CALLBACKS` in CubeMX. Construct one driver for
each UART, using a distinct template instance number (e.g. the UART base
address) for each concurrently started driver:

```cpp
Kit::Io::Serial::ST::M32F4::StreamDriver<USART3_BASE> driver( txFifo, rxFifo );
Kit::Io::Serial::ST::M32F4::InputOutput               console( driver );

bool started = console.start( USART3_IRQn, &huart3 );
```

`start()` registers the transmit-complete, receive-event and error callbacks;
no application callback forwarding is needed. `stop()` unregisters them,
restoring the HAL's default callbacks, and releases the instance number.
