# Devlog

Short entries, newest at the top. What was done, what broke, what is next.

---

## 2026-12-16
- MCP2515 CAN controller over `SPI2` (`drivers/mcp2515.h`, `drivers/mcp2515.c`):
  - Verified hardware details in `docs/HARDWARE.md`: 8.000 MHz crystal on the MCP2515 +
    TJA1050 module, `PC0`/`PC1` corrected to `CN10` (Morpho), `PC2`/`PC3` on `CN7`. Noted
    bench-only `3.3 V -> 5 V` `V_IH` margin (`0.7 * VDD = 3.5 V`, DS20001801 §13.1).
  - Implemented SPI register primitives (`mcp2515_reset`, `read_reg`, `write_reg`,
    `bit_modify`), 500 kbps bit timing for 8 MHz (`CNF1=0x00`, `CNF2=0x91`, `CNF3=0x01`:
    8 TQ/bit, 75% sample point), `RXB0CTRL` accept-all, mode switching (`mcp2515_set_mode`),
    and standard 11-bit CAN 2.0A `mcp2515_send()` (`TXB0` + `RTS_TXB0`) / non-blocking
    `mcp2515_recv()` (`RXB0` + `RX0IF` clear).
  - Verified on Nucleo-G071RB + MCP2515: `can probe` returned `CANSTAT: 0x80`,
    `CANCTRL: 0x87`; `can loopback` returned `rx id=0x01 0x23 dlc=4 data=0xDE 0xAD 0xBE 0xEF PASS`.
  - Passed `misra-reviewer`, `register-checker`, and `errata-checker` (ES0418 Rev Y).
- Next: Step 5 — wire second CAN node (120 Ω `J1` termination on both ends) for a real
  two-node 500 kbps bus test + PulseView CAN capture.

---

## 2026-12-12
- Shared `drivers/gpio.h`: extracted `GPIO_MODE_*`, `GPIO_SPEED_*`, and `GPIO_PULL_*`
  field encodings (RM0444 §7.5.1, §7.5.3, §7.5.4) out of `uart.c` and `i2c.c`.
- Bare-metal `SPI2` driver (`drivers/spi.h`, `drivers/spi.c`):
  - Pinout locked in `docs/HARDWARE.md`: `PA0` (`AF0` SCK, `FT_a`), `PC2` (`AF1` MISO, `FT`),
    `PC3` (`AF1` MOSI, `FT`), `PC0` (`CS_SD`, `FT`), `PC1` (`CS_CAN`, `FT`) — all 5 V-tolerant
    for the 5 V MCP2515 and free of on-board conflicts (`PA5` is `TT_a` + LD4).
  - Master Mode 0, 8-bit (`DS = 7`, `FRXTH = 1`), `SSM | SSI` for software CS, 8-bit `DR`
    bus accesses (`*(volatile uint8_t *)&SPI2->DR`) to prevent 16-bit FIFO packing (RM0444
    §35.5.9), `spi_set_speed()` (250 kHz / 2 MHz / 4 MHz), bounded polling timeouts.
  - Review catches fixed: `spi_cs_high()` waits for `BSY = 0` before releasing CS (RM0444
    §35.5.9), and `spi_set_speed()` waits for `TXE = 1` and `BSY = 0` before clearing `SPE`
    (ES0418 §2.14.1, Rev Y).
  - Verified on Nucleo-G071RB via `spi loopback` (`PC3 -> PC2` jumper): all 5 test bytes
    (`0x55 0xAA 0x00 0xFF 0x42`) passed.
- Next: microSD or MCP2515 CAN driver over `SPI2` (plus optional PulseView SPI capture).

---

## 2026-12-05
- Gyro bias calibration end-to-end (Steps 1–4):
  - Split `mpu6050` decoding into raw (`decode_raw_*`, `mpu6050_read_raw_sample` 14-byte burst)
    and unit conversion (`convert_accel`, `convert_gyro`). Added `mpu6050_set_gyro_bias` /
    `mpu6050_get_gyro_bias` (reset to 0 in `mpu6050_init`; subtracted on raw `int32_t` counts
    before `imu_gyro_mdps_250`, widened to `int32_t`).
  - Added pure integer stillness + datasheet ZRO validator `imu_calib_check` in `imu_conv`
    (gyro spread <= 131 counts, |mean| <= 2620, accel spread <= 819, orientation-independent
    squared 1 g magnitude in `[0.85 g, 1.15 g]` using `int64_t`), plus 12 host tests (56/56
    `test_imu_conv` passing under ASan/UBSan).
  - Wired `imu calib` in `commands.c`: 30-sample (~300 ms) settling discard to ride out
    Enter-key desk vibration (reproduced experimentally: quiet spread ~30 vs smashed Enter
    ~270–400 on pitch/roll), followed by 200 synchronized 14-byte bursts.
  - Verified on board: still desk gyro dropped from -1824 / 23 / 649 mdps to 8 / -92 / -23
    mdps (bias -249 / -2 / 75 counts); moving board rejected (`gyro moving, spread too big`);
    sleeping sensor returned `calib: timeout`.
- What broke: uninstalled CubeMX along with STM32CubeCLT 1.22; reinstalled STM32CubeCLT 1.23
  and cleared the stale CLion CMake cache/profile collision.
- Next: SPI driver (move `GPIO_MODE_AF` to shared `gpio.h`), or flash persistence for gyro bias.

---

## 2026-11-30
- D-007: no mounting correction for now, `imu accel` stays in the sensor frame.
- Fixed a broken host-test build: a `//` comment ending in a backslash (added in f9c6bf1)
  continued onto the next line and failed `-Werror=comment`. Lesson: rerun the tests after
  any edit, comments included.
- Gyro and temperature: `imu_gyro_mdps_250` and `imu_temp_cdeg` in `imu_conv` (30 host
  tests). Driver: `mpu6050_read_sample` reads all 14 bytes from 0x3B in one burst, which the
  register map (rev 4.0, section 4.18) guarantees to come from one sampling instant; single
  reads (`read_accel_mg`, `read_gyro_mdps`, `read_temp_cdeg`) are kept and documented as
  possibly from different samples. Shared `decode_accel` / `decode_gyro` hold the
  conversions that must match the configured ranges. CLI: `imu read`.
- "Bus stuck" on the first try: only 3V3 and GND were wired. Without SDA/SCL the STM32 side
  has no pull-ups (they are on the GY-521), the lines float and BUSY never clears. The
  timeouts did their job: the scan stopped with a message instead of hanging.
- Verified at rest: accel 38 31 -1018 mg; gyro bias about -1.9 / -0.2 / +0.7 deg/s (would
  integrate to ~117 deg of false rotation per minute: calibration needed before any angle
  estimate). Spinning the board flat, counter-clockwise seen from above: gz -14 to -24
  deg/s, gx and gy stay at bias. Negative is right for a chip-down sensor (its Z points
  down).
- Temperature reads 41-42 C, too high for the room. Hypothesis: the 0x72 clone uses the
  MPU-6500 formula (raw / 333.87 + 21 C), which gives ~25.7 C for the same raw value.
- Decided: init picks the temperature formula from WHO_AM_I through a function pointer
  (0x70/0x72 -> MPU-6500 formula, 0x68 and the unverified 0x98 -> MPU-6050 formula), so
  `decode_temp` never needs the ID. `imu read` now gives 27.13 C at home with the heating on
  low: room plus a few degrees of self-heating. Still no reference thermometer.

---

## 2026-11-29
- `i2c_probe(addr)` written (owner): BUSY wait, one CR2 write (SADD = addr << 1, AUTOEND,
  START, NBYTES = 0), STOPF wait, NACKF decides OK/NACK, STOPCF + NACKCF cleared on every
  path. Waits go through `wait_flag(mask, set)` bounded by `I2C_TIMEOUT_LOOPS`.
- Bugs caught in review: `I2C_CR2_NBYTES` is the field mask (0xFF << 16), so it asked for
  255 bytes; an ACKing device would stretch SCL forever and return TIMEOUT, while empty
  addresses still looked fine (NACK). Missing ICR clear: STOPF stays set, so the next probe
  returns at once with a stale NACKF and every later address looks like NACK.
- `i2c scan` command: probes 0x08 to 0x77 (0x00-0x07 and 0x78-0x7F are reserved), prints
  each ACKing address, stops with "bus stuck?" on TIMEOUT.
- Verified: `i2c scan` -> `0x68`, `1 device(s) found` (three runs). Logic analyzer
  (1 MHz, PulseView I2C decoder): `Address write: 67` + NACK + STOP, then
  `Address write: 68` (bits 1101000, W = 0) + ACK + STOP. SCL period ~10 us (100 kHz).
  The short SDA spike after the ACK is the hand-over: the MPU6050 releases SDA after the
  9th clock, then the master pulls it low again to make the STOP (SDA rising while SCL high).
- `i2c_read_regs(addr, reg, buf, len)` (owner): phase 1 writes the register number with
  AUTOEND = 0 and ends on TC (SCL held low); phase 2 sets START again (repeated start) with
  RD_WRN, NBYTES = len, AUTOEND. `wait_or_nack(flag)` waits for a flag or NACKF and, on NACK,
  for the STOP the hardware sends by itself (RM0444 §32.4.9). Args checked first:
  `len` 1..255 (NBYTES without RELOAD), `buf != NULL`, else `I2C_BAD_ARG`.
- Bugs caught in review: reading RXDR before RXNE plus `buf[i-1]` (with `size_t i = 0`
  that is `buf[SIZE_MAX]`, a silent RAM write); a trailing `else` that turned NACK into
  TIMEOUT; `buf == NULL` instead of `!=` in the argument check; missing ICR clear.
  No BUSY wait in phase 2: the bus is still ours (BUSY = 1 until STOP), it would always
  time out. MISRA 15.7 only asks for `else` after an `if ... else if` chain, not after a
  single `if`.
- `imu whoami` -> `WHO_AM_I: 0x72`, not 0x68. The transfer works (address 0x68 ACKs, a
  value comes back); 0x72 is a known value on GY-521 boards whose die is not a genuine
  MPU-6050. Bus address and chip ID are different things that only match on the genuine
  part. To check before trusting the data: wake it (PWR_MGMT_1) and read the accelerometer
  at rest.
- `imu status`: PWR_MGMT_1 = 0x40 at power-up, the genuine reset value (SLEEP = 1), so the
  register map matches at least there.
- `i2c_write_reg(addr, reg, value)` (AI-written from here on, owner reviews; D-006 now
  applies to the rest of I2C): one transfer, NBYTES = 2, AUTOEND, TXIS twice, end on STOPF
  (with AUTOEND = 1 there is no TC). Sequential `if (status == I2C_OK)` blocks instead of
  nesting.
- `imu wake` (PWR_MGMT_1 = 0x00) and `imu accel` (6 raw bytes from 0x3B).
  Asleep: all zero. Awake, board flat: ax 0xFB3C (-1220), ay 0xFFC0 (-64), az 0xBF40
  (-16576). |a| = 16621 counts = 1.01 g at +-2 g (16384/g), so the data is physically
  right; the 0x72 clone behaves like an MPU-6050. Z reads -1 g: sign depends on which way
  the board faces (to be checked by flipping it). ax -0.07 g = ~4 deg tilt or offset.
- `drivers/mpu6050.c/.h` (AI-written, owner reviewed): `mpu6050_init` = WHO_AM_I check
  (0x68 OK; 0x70/0x72/0x98 accepted as known clones with a warning; anything else is left
  untouched) -> DEVICE_RESET, polled until the bit clears (the register map gives no reset
  time) -> wake with CLKSEL = PLL on the X gyro -> +-2 g, +-250 deg/s, 44 Hz DLPF, 100 Hz.
  Reset is there because an MCU reset or reflash does not reset the sensor. The CLI no
  longer knows register numbers. Settings are fine for the bench; the black box will
  likely need +-8/16 g.
- Bug: right after `imu init` the accelerometer read all zeros; a manual sleep + wake fixed
  it. Cause: the first write after DEVICE_RESET was ACKed but not applied, so the sensor
  stayed asleep. Fix: every config write is read back and retried (`write_verify`, at most
  300 tries); `imu init` prints the retry count: 1 on this board, and data is live right
  after init. Status `MPU6050_VERIFY_FAILED` if a value never sticks.
- Side observation: before init the low two bits of every sample were 0; with the 44 Hz
  low-pass on they are not, consistent with the filter averaging samples. Also confirms the
  config writes took effect.
- Sleep test: values read while asleep are the last sample before sleep (frozen), not the
  last value read.
- Orientation test (hand-held): chip down az = -16600, chip up az = +16688, 90 deg ax =
  +16092. Z two-point: scale 16644 counts/g (+1.6 % vs 16384), offset +44 counts (~3 mg):
  the 1.01 g is mostly scale error, not offset.
- Accelerometer in mg end to end: `imu_conv` (be16 + counts -> mg, integer, round to
  nearest, 16 host tests), `cli_print_i32` (magnitude as `0U - (uint32_t)value`, since
  `-value` overflows for INT32_MIN), `mpu6050_read_accel_mg` (the driver converts because
  it owns the +-2 g setting; a separate `struct mpu6050_mg` keeps counts and mg apart).
  Host tests now run with ASan + UBSan: a `-value` version passed the plain build and only
  UBSan caught it.
- Verified: `imu accel` chip down ax -62, ay -6, az -1009 mg; chip up az +1016 mg.
- Errata (ES0418, rev Y) checked for I2C controller use: 2.11.1 not hit (I2CCLK 16 MHz,
  needs >= 4 MHz in Standard mode); 2.11.2 spurious BERR has no effect on the transfer and
  we do not enable its interrupt; 2.11.3/2.11.4 are target-mode only. **2.11.6** (second
  byte lost, peripheral stalls) applies when APB / I2CCLK is between 1.5 and 3: today both
  are 16 MHz (ratio 1), but it would hit `i2c_write_reg` if the clocks change. Noted in
  HARDWARE.md.
- Next: repeated-start capture, signed print (`cli_print_i32`, host-tested), conversion
  to mg, decide what to do with a non-0x68 WHO_AM_I.

---

## 2026-11-24 / 25
- I2C1 init in `drivers/i2c.c`: PB8 = SCL, PB9 = SDA (Arduino D15/D14), open-drain, AF6
  (DS12232), clock from RCC IOPENR + APBENR1. TIMINGR from RM0444 Table 173 (16 MHz HSI,
  100 kHz standard mode), then PE (Peripheral Enable).
- Verified: debugger shows `TIMINGR = 0x30420F13`, `PE = 1`. GY-521 (MPU6050) on a
  breadboard: SCL and SDA idle at 3.31 V, so the pull-ups work. Logic analyzer shows both
  lines flat high, as expected with no transfer yet.
- `cli_print_hex8` for addresses and register values (two nibbles through a lookup table).
  Bug on the way: `cli_print(&hex[n])` printed the rest of the table, not one character.
- Design for `i2c_probe(addr)` (code still to be written): BUSY wait, then one write to
  CR2 with SADD = addr << 1, NBYTES = 0, AUTOEND, START. Wait for STOPF (a STOP is sent
  automatically on NACK too), then NACKF decides `I2C_NACK` or `I2C_OK`; clear STOPCF and
  NACKCF always. Every wait goes through `wait_flag(mask, set)` with `I2C_TIMEOUT_LOOPS`.
  `enum i2c_status` and the prototype are in `i2c.h`.
- Decided: from SPI on, design and tests by the owner, code by the AI (D-006).
- Next: write `i2c_probe`, add an `i2c scan` command (0x08 to 0x77), expect 0x68 on the
  board and capture the address phase with the logic analyzer.

---

## 2026-11-23
- Full review with all three agents (misra / register / errata) over uart + CLI. No code
  changed; suggestions left for the owner.
- register-checker: all accesses pass (BRR=139, PA2/PA3 AF1, combined CR1 write legal,
  TXEIE set/clear scheme correct, RM0444 §5.2.17 clock-enable delay satisfied implicitly).
- errata-checker: nothing triggered on rev Y. Environmental notes: 2.12.2 (RX line noise,
  matters for the future GPS wiring) and 2.2.11 (brownout POR can drive PA2 as LSCO).
- misra-reviewer flagged missing ISR-side compiler barriers: rejected. `main` cannot
  preempt the ISR, so intra-ISR ordering is unobservable (see 2026-11-19 entry).
- Applied: single-exit `uart_read_byte`; `GPIO_MODE_AF 2U` (`0b10U` is a GCC extension,
  not C11); `GPIO_AF1_USART2` instead of a bare `1U` in AFRL; ISR reads `USART2->ISR` once
  (CR1 TXEIE is still read from the register, since main changes it); comment in the ISR
  on why its buffer writes need no barrier, so the finding is not raised again.
- New `rx_overruns` counter (+ `uart_get_rx_overruns()`), kept separate from
  `rx_dropped`. The review suggested adding ORE to `rx_dropped` as "one lost byte each",
  but RM0444 §33.5.6 says data received during an overrun is lost, so one ORE is at least
  one byte. The two counters also point at different problems: `rx_dropped` = main loop
  too slow to drain the ring, `rx_overruns` = ISR ran too late (interrupt latency, e.g.
  long critical sections or a debugger halt). `uart stats` prints both.
- Not applied (decided): skipping the PRIMASK toggle when TXEIE is already set (no
  measurable gain); RCC clock-enable read-back (current init order already satisfies
  RM0444 §5.2.17; revisit if `uart_init` is reordered).
- Verified: 37 host tests pass (signed and unsigned `char`). On the board: halted at a
  breakpoint, typed several characters, resumed -> `rx_overruns: 1`, `rx_dropped: 0`.
  Several bytes were lost but only one ORE was counted: the flag stays set for the whole
  halt, which confirms "one ORE = at least one lost byte", not exactly one.
- Next: I2C driver and MPU6050.

---

## 2026-11-22
- Line editor finished (written and unit-tested on the PC on 11-21, ported today):
  - ANSI escape sequences: a 3-state parser (`LE_ST_NORMAL`, `LE_ST_ESC`, `LE_ST_CSI`)
    swallows `ESC [ params final`, so arrow keys no longer insert `[A`. A byte that breaks
    a sequence goes back to NORMAL and is handled as normal input (Enter inside a broken
    sequence still ends the line). A `consumed` flag keeps a single exit point.
  - Ctrl+C (ETX, 0x03) prints `^C`, clears the line and returns an empty ready line so
    `main` prints a new prompt. BEL (0x07) when a printable char arrives on a full line.
  - Bugs on the way: final-byte range copy-pasted as `CSI_PARAM_MAX` (never true);
    Ctrl+C first wrote `'\0'` at `line[len]` (copied from Enter), which kept the text.
- Renames and style: `last_was_cr` -> `skip_next_lf` (says why it exists), `le_t` ->
  `struct line_editor`, `enum le_state` without typedef. Style rules added to AGENTS.md.
- `tests/test_cli.c`: 20 host-side tests (Enter CR/LF/CRLF, Backspace, escape sequences,
  Ctrl+C, BEL at the 80-char limit), written test-first for Ctrl+C and BEL. A fake `out`
  callback counts BELs. Built with gcc and the project warning flags; all pass.
- Board test: arrow keys, Delete, Ctrl+C and BEL behave as on the PC.
- Refactor: `le_feed` is now a dispatcher: `esc_consume()` for escape sequences, then a
  `switch` on the byte calling one static handler per action. No behaviour change.
- Tokenizer `cli_tokenize()`: splits in place (separators become `'\0'`, `argv[]` points
  into the line), one pass with an "at word start" flag. With more than `max_args` tokens
  the last entry keeps the rest of the line as typed and `*truncated` is set; the caller
  decides what to do. Bugs on the way: loop bound was `LE_LINE_MAX` instead of `'\0'`
  (empty tokens from the terminator), `truncated` set as soon as the slots were full
  (wrong for exactly `max_args` words), and the space branch doing two jobs (`'\0'` and
  the word-start flag), so guarding it whole lost the overflow detection.
- Command table: `struct cli_command {name, fn, help}`, a `const` table in flash
  (`src/commands.c`). `cli_dispatch()` does a linear search on `argv[0]`; unknown name ->
  `unknown command: x`, truncated line -> `too many arguments` (command not run), empty
  line -> nothing. Two-word commands are subcommands (`uart stats`: `argv[1]`).
- `cli_print()` / `cli_print_u32()`: output through the same callback as the editor, so
  everything is host-testable. `cli_print_u32` fills a buffer from the end with a
  `do-while` (a plain `while` prints nothing for 0). No `printf`.
- `uart_get_rx_dropped()`: first addition to the UART API. Safe without a critical
  section: aligned 32-bit read is one LDR, only the ISR writes the counter.
- Commands: `help`, `version`, `uart stats`. Caught in review: `cmd_uart` called
  `strcmp(argv[1], ...)` before checking `argc`, so plain `uart` passed NULL. On this
  chip that does not fault (address 0 maps to flash), it silently compares garbage.
- Verified: 37 host tests pass (signed and unsigned `char`); on the board `help`,
  `version`, `uart stats`, `uart`, unknown command, empty line, 9 words and arrow keys.
- Pitfall: one "ALL PASS" run was a stale binary; always build and run in one command
  (`gcc ... && ./test_cli`) and check the test count.
- Next: I2C driver and MPU6050 (`i2c scan`, `imu read`).

---

## 2026-11-19
- Ring buffers: added `__COMPILER_BARRIER()` (CMSIS, `cmsis_gcc.h`) between the data access
  and the index update on the main-context side: `uart_write_byte()` (write `tx_buf`, then
  publish `tx_head`) and `uart_read_byte()` (read `rx_buf`, then advance `rx_tail`).
  `volatile` only orders the volatile accesses; the plain `rx_buf`/`tx_buf` accesses may be
  moved across them, letting the ISR see a slot before it is written or after it is freed.
- No barrier on the ISR side: `main` cannot preempt `USART2_IRQHandler`, so it never sees the
  ISR's two steps half-done (an RX-side barrier was tried and removed). On TX, `tx_buf` must
  be read before the volatile `TDR` store anyway. Revisit if another ISR ever touches the
  buffers (calling the UART API from an ISR also breaks SPSC and can deadlock on a full TX
  buffer).
- Verified: echo, and the 92-character string arrives complete and in order. "echo ready"
  twice after flashing is the debugger reset (one line per RESET button press).
- CLI step 1, line editor (`src/cli.c`, `src/cli.h`): `le_feed()` takes one byte and
  returns true when a line is ready in `le->line`. It does not know about the UART: echo
  goes through an `le_out_fn` callback, so the editor can be built and tested on the PC.
  `main` wires it with a small `echo_uart(char)` wrapper (`uart_write_byte` takes
  `uint8_t`). Handles printable 0x20..0x7E, Backspace (BS 0x08 and DEL 0x7F, `"\b \b"`,
  stops at an empty line), and Enter as CR, LF or CRLF: a `last_was_cr` flag swallows the
  LF of a CRLF pair, so CRLF terminals do not get an extra empty line. Lines are capped at
  `LE_LINE_MAX` = 80; extra input is ignored.
- Bugs on the way: `'n'` instead of `'\n'` (twice); returning true for every printable
  char; `last_was_cr` set on LF too and never cleared, so on an LF-only terminal every
  Enter after the first was swallowed. Fixed by updating the flag once at the end:
  `last_was_cr = (c == '\r')`.
- Verified on the board: `help`, empty line, a 92-character paste cut to exactly 80 chars
  (no overflow), Backspace, Enter (CR), Ctrl+J (LF), repeated LF. On the PC, `cli.c` builds
  with the project warning flags under x86 gcc (signed `char`), and CR/LF/CRLF cases pass.
- Next: swallow ESC sequences (arrow keys currently insert `[A`), Ctrl+C to cancel a line,
  BEL when the line is full, then the tokenizer.

---

## 2026-11-14
- USART2 RX, first polling (PA3/AF1, RE) with an echo test, then interrupt-driven:
  RXNEIE + `NVIC_EnableIRQ(USART2_IRQn)`, `USART2_IRQHandler` pushes into a 64-byte SPSC
  ring buffer, `uart_read_byte()` is now non-blocking. 920 B flash.
- Overrun seen live: halting the core while typing sets ORE; only the first byte survives
  in RDR and, until ORE is cleared via `ICR.ORECF`, the receiver accepts nothing more.
  Polling version now clears ORE while waiting; the ISR clears it on entry.
- Gotchas: the CLion SVD view reads RDR when USART2 is expanded, which consumes the byte
  and clears RXNE (keep USART2 collapsed when testing RX). A debugger halt also stops the
  ISR, so "pause and type" is not a test of interrupts; a busy loop in `main` is. Inverted
  `while` on RXNE froze the read on first byte. Ring-buffer "full" must test
  `(head + 1) & MASK == tail`, not `head != tail` (which drops everything when empty).
- Verified: echo with a ~1 s busy loop in `main`; text typed during the loop arrives
  complete afterwards.
- USART2 TX moved to interrupts: `uart_write_byte()` queues into a 64-byte TX ring buffer
  and returns; the ISR feeds TDR on TXE and turns TXEIE off when the buffer is empty.
  First attempt put the TX code inside the RX branch and made the ISR the *producer*
  (pushing received bytes into the TX buffer); in TX the ISR is the consumer and only
  touches `tx_tail`.
- Verified: a 92-character string (longer than the 63-byte capacity) arrives complete and in
  order, so the buffer wraps and the full-buffer wait works; echo still works with both
  directions interrupt-driven.
- Next: line editor for the CLI (backspace, Enter, command dispatch).

## 2026-11-09
- Added reference extracts in `ref/` (git-ignored), ES0418 errata.
- Project skeleton: CMake + presets, toolchain file, linker script, CMSIS headers, startup.
  Empty `main` builds with `-Wall -Wextra -Werror`: 532 B flash. Vector table checked:
  SP = 0x20009000, reset handler in flash. Flashed and debugged from CLion via
  STM32CubeCLT 1.22 (ST-LINK GDB server, GCC 14.3): download verified, silicon rev Y.
- USART2 TX driver (polling) in `drivers/uart.c`: `uart_init`, `uart_write_byte`,
  `uart_write_string`. HSI16, BRR = 139 for 115200 baud (-0.08 % error). "hello" seen on the
  ST-LINK VCP (CLion Serial Port Monitor) and decoded with the logic analyzer in PulseView:
  68 65 6C 6C 6F 0D 0A, LSB first, ~86 us per byte, no idle gap between bytes.
- Gotchas: CLion created `uart.cpp` (project is C only, so it was silently skipped →
  undefined reference at link). Arduino D1 on this Nucleo is PC4, not PA2; PA2 is only on
  the ST morpho header. Cheap logic analyzer fails through a USB hub.
- Next: interrupt-driven TX with a ring buffer, then RX (PA3) for the CLI.

## 2026-11-06
- Set up AGENTS.md / CLAUDE.md and docs structure.
- Next: USART2 TX driver (polling), verify on ST-LINK VCP and logic analyzer.
