# stm32-baremetal

Register-level firmware for the **STM32G071RB** (Arm Cortex-M0+, Nucleo-G071RB board),
written without HAL, LL or CubeMX code generation. Every peripheral is configured directly
through the registers described in the reference manual (RM0444), using only the CMSIS
device header for register and bit names.

The goal is to understand each peripheral from first principles and build up to larger
projects on top of these drivers: an embedded command-line interface, a CAN telemetry
network, a triple-modular-redundancy (TMR) fault-voting demo and a black-box data logger.

## Status

| Driver | Mode | Status | Verified on |
|---|---|---|---|
| USART2 TX | Interrupt + 64-byte ring buffer | Done | Logic analyzer (polling version), 92-char string through a 63-byte buffer |
| USART2 RX | Interrupt + 64-byte ring buffer | Done | Echo test with a busy `main` loop, overrun recovery |
| CLI | Line editor, tokenizer, command table | Done | 50 host-side unit tests (with sanitizers); on the board via the ST-LINK virtual COM port |
| I2C1 | Controller, polling, 100 kHz, bounded waits | Done | `i2c scan` finds 0x68; logic analyzer shows ACK only at 0x68; register read with repeated start and register write on the MPU6050 |
| MPU6050 IMU | Verified init; 14-byte burst + `DATA_RDY_INT` polling; stillness-validated gyro bias calibration; integer math | Done | `imu read` / `imu stats` / `imu calib` on a 0x72 clone: still desk gyro drops from -1824 / 23 / 649 mdps to 8 / -92 / -23 mdps; motion rejected; sleep timeout verified; 56 host tests for `imu_conv` |
| SPI2 (microSD, MCP2515) | Master, polling, Mode 0, 8-bit, software CS (`PC0`/`PC1`), 250 kHz / 2 MHz / 4 MHz | Done | `spi loopback` (`PC3 -> PC2` jumper): 5-byte pattern `0x55 0xAA 0x00 0xFF 0x42` passes; ES0418 §2.14.1 & RM0444 §35.5.9 checked |
| CAN via MCP2515 | SPI2 (`PC1` CS), 500 kbps @ 8 MHz, 11-bit standard frames (`TXB0`/`RXB0`), non-blocking RX | In progress | `can probe` (`CANSTAT 0x80`, `CANCTRL 0x87`); `can loopback` (`id=0x123`, `dlc=4`, `DE AD BE EF PASS`); two-node bus next |
| DMA | | Planned | |

### USART2 RX

Each received byte raises the RXNE interrupt; `USART2_IRQHandler` moves it from RDR into a
lock-free single-producer/single-consumer ring buffer (64 bytes, ISR owns `head`, reader owns
`tail`), clears overrun (ORE) so the receiver never locks up, and counts bytes dropped when
the buffer is full. `uart_read_byte()` is non-blocking, so `main` can keep working while input
arrives. Verified by echoing text typed while `main` sat in a ~1 s busy loop: everything
arrived complete once the loop ended.

### Command-line interface

Over the USART2 driver (115200 8N1, ST-LINK virtual COM port):

```
> help
help  list commands
version  firmware version
uart  uart stats: RX drop counter
> uart stats
rx_dropped: 0
> foo
unknown command: foo
```

The line editor handles Backspace, Enter as CR, LF or CRLF, arrow keys and other ANSI
escape sequences (swallowed by a small state machine), Ctrl+C and an 80-character limit
(BEL when full). The tokenizer splits the line in place and the dispatcher looks the
first word up in a `const` command table. No part of the CLI calls the UART directly:
output goes through a callback, so the whole thing is unit-tested on the PC:

```sh
gcc -std=c11 -g -Wall -Wextra -Werror -Wshadow -Wconversion -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc src/cli.c tests/test_cli.c -o test_cli && ./test_cli
gcc -std=c11 -g -Wall -Wextra -Werror -Wshadow -Wconversion -fsanitize=address,undefined -fno-sanitize-recover=all -Isrc src/imu_conv.c tests/test_imu_conv.c -o test_imu_conv && ./test_imu_conv
```

The sanitizers stop a test run on undefined behaviour or an out-of-bounds access even when
the output happens to look right (a `-value` on `INT32_MIN` passes the plain build).

### USART2 TX

`uart_write_byte()` queues into a 64-byte ring buffer and returns immediately; the same ISR
feeds TDR whenever it empties and switches the TXE interrupt off once the buffer is drained
(TXE stays high while idle, so leaving it on would fire forever). If more than 63 bytes are
queued at once, the writer waits for space instead of dropping output.

The first, polling version was verified on the wire: 115200 baud, 8N1, from the 16 MHz HSI16 clock (BRR = 139, -0.08 % baud error).
"hello\r\n" decoded on the TX line (PA2) with a logic analyzer in PulseView:
`68 65 6C 6C 6F 0D 0A`, LSB first, ~86 µs per byte, no idle gap between bytes.

![USART2 TX decoded in PulseView](docs/results/uart2_tx_hello_pulseview.png)

## Hardware

- NUCLEO-G071RB (STM32G071RB, 128 KB flash, 36 KB RAM, silicon revision Y)
- 8-channel USB logic analyzer, multimeter
- Modules for later drivers: MPU6050, microSD, GPS, 2× MCP2515 + TJA1050 CAN, Arduino Due

Pin assignments, voltage levels and board notes: [`docs/HARDWARE.md`](docs/HARDWARE.md).

## Build and flash

Requirements: `arm-none-eabi-gcc` (tested with GCC 14.3 from STM32CubeCLT 1.23), CMake ≥ 3.20, Ninja.

```sh
cmake --preset debug
cmake --build --preset debug
```

Output: `build/debug/firmware.elf`, `.hex` and `.bin`. Flash and debug through the on-board
ST-LINK, e.g. with the ST-LINK GDB server from STM32CubeCLT or STM32CubeProgrammer.

## Repository layout

```
src/            main.c, CLI (cli.c) and the command table (commands.c)
tests/          host-side unit tests for the CLI and IMU conversions (gcc on the PC)
drivers/        peripheral drivers, one .h/.c pair per peripheral
startup/        vector table and reset handler (CMSIS template)
linker/         linker script for 128 KB flash / 36 KB RAM
cmake/          arm-none-eabi toolchain file
third_party/    unmodified CMSIS core and STM32G0 device headers (Apache-2.0)
docs/           hardware notes, design decisions, development log
docs/results/   verification captures (logic analyzer, terminal output)
```

## Documentation

- [`docs/DECISIONS.md`](docs/DECISIONS.md): why things are done the way they are
- [`docs/DEVLOG.md`](docs/DEVLOG.md): what was built, what broke, what is next

## Development workflow

AI coding assistants (Claude Code, OpenCode) are used in this repository. The rules they
follow are in [`AGENTS.md`](AGENTS.md). The UART driver and the first I2C transfers
(`i2c_probe`, `i2c_read_regs`) were written by hand. Most of the MPU6050 driver and the
IMU conversions were written by the assistant with the owner setting the requirements and
reviewing every line ([D-006](docs/DECISIONS.md)). Since 2026-12-01 the owner writes the
code again and the assistant points to the documentation and reviews
([D-008](docs/DECISIONS.md)). Register-level changes are checked by read-only review agents
against the reference manual and the silicon errata, and every change is verified on
hardware.

## License

MIT for the code in this repository. Files under `third_party/` keep their original
Apache-2.0 licenses.
