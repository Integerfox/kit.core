# NUCLEO-F413ZH I2C EEPROM Test

The CubeMX BSP initializes I2C2 and forwards its event and error interrupts to
the HAL. Connect the EEPROM SDA to PF0 and SCL to PF1, with suitable external
pull-ups, a compatible supply and common ground. Configure write protection to
allow writes. Confirm the EEPROM electrical ratings and connection against the
exact device and board documentation before powering the hardware.

The test assumes a 64 KiB device with two-byte big-endian word addressing. The
target-specific `main.cpp` currently selects 7-bit address `0x50`, scratch
addresses `0xfffc` through `0xffff`, and a 20 ms write-cycle delay. These are
configuration assumptions, not detected hardware settings: verify the exact
Onsemi part, address pins and maximum write-cycle time, and change them to
match the board before running. Reserve the scratch bytes for testing.

The test reads the original bytes, writes and verifies a pattern, and attempts
to restore and verify the original contents. Power loss, communication errors,
or reset can leave the scratch bytes modified. It executes one test cycle per
boot to avoid continuous EEPROM wear. A passing test toggles debug LED 1; a
failure invokes the Kit fatal-error handler.

Build using the NQBP build directory for the host operating system. For example,
on Linux source `. env.sh 2` at the repository root, then run `./nqbp.py` from
`linux/gcc-arm-mcu`. On Windows run `env.bat 4` and then `nqbp.py` from
`windows/gcc-arm-mcu`. The resulting firmware is named `hw_i2c` on Linux and
`hw_basic` on Windows. Flash it with the board's normal programming tools.