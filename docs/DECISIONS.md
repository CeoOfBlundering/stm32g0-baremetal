# Decisions

One entry per decision that is hard to reverse or worth explaining in an interview.
Newest at the top. Keep each entry under ~10 lines.

---

## D-009 — Gyro bias calibration: raw subtraction, stillness checks, flash deferred
- **Date:** 2026-12-05
- **Context:** At rest the GY-521 gyro reads ~-1.9 / -0.2 / +0.75 deg/s (datasheet ZRO
  tolerance +-20 deg/s). Integrating raw readings would drift >100 deg/min.
- **Options considered:** hardcoded offsets; fresh calibration on boot/command with default
  0; fresh calibration with flash persistence (CRC + magic + range check + wear limit).
- **Decision:** Fresh on-demand calibration via `imu calib` (30-sample ~300 ms settle +
  200 synchronized 14-byte bursts at 100 Hz), validated by pure integer checks in `imu_conv`
  (gyro spread <= 1 deg/s, |mean| <= 20 deg/s, accel spread <= 0.05 g, orientation-independent
  squared magnitude in `[0.85 g, 1.15 g]`). Bias is subtracted on raw counts (widened to
  `int32_t`) before scaling; defaults to 0 on boot/init. Flash persistence (CRC/magic,
  |bias| <= 20 deg/s check, wear budget) is deferred until the black-box storage work.
- **Consequences:** Stillness check rejects desk taps and hand motion, and works in any board
  orientation without `sqrt`/FPU. Slow constant yaw strictly around gravity is a known limit.
  Bias must be re-run after power cycle until flash storage is added.

## D-008 — The owner writes the code again; the AI guides and reviews (replaces D-006)
- **Date:** 2026-12-01
- **Context:** Under D-006 the AI wrote most of the MPU6050 work. It was fast, but the
  owner lost track of steps finished in one go and felt he was not doing the work.
- **Options considered:** keep D-006 with slower, explained steps; owner writes everything
  with no AI; owner writes, AI points to sources and reviews.
- **Decision:** The owner writes code, headers and tests. The AI says what the next step
  solves, which document and section to read and which questions to answer, then reviews
  the result. It writes code only when asked for a specific change (AGENTS.md, Roles).
- **Consequences:** Slower drivers, but every line is the owner's. Datasheet reading
  becomes part of each step. Docs can still be updated by the AI.

## D-007 — IMU axes stay in the sensor frame; mounting correction deferred to the black box
- **Date:** 2026-11-30
- **Context:** The GY-521 sits chip-down on the breadboard (long header pins on the chip
  side), so `az` reads about -1 g at rest. Turning a board over is a 180-degree rotation,
  which flips two axes, not only Z.
- **Options considered:** per-axis signs; signs plus axis swap (needed if the black box is
  mounted in any orientation); rejecting mappings that are mirrors, since no real mounting
  can produce them.
- **Decision:** No correction for now: `imu accel` reports the sensor frame. Decide in the
  black-box design, together with what to log: raw counts plus range and mounting (can be
  recomputed if a setting was wrong) or corrected values.
- **Consequences:** On this board Z is negative at rest; anyone reading the numbers needs
  the mounting note in HARDWARE.md.

## D-006 — After the first I2C transfers: AI writes driver code, owner reviews
- **Status:** superseded by D-008 (2026-12-01).
- **Date:** 2026-11-25
- **Context:** UART and I2C were written by hand to learn register-level work. Repeating
  that for every protocol is slow and trains typing more than design, which is the weaker
  skill.
- **Decision:** `i2c_probe` and `i2c_read_regs` written by hand; from `i2c_write_reg` on
  (2026-11-29, moved forward from SPI), the owner writes the design
  (API, states, error and timeout handling) and the test cases; the AI writes the code;
  the owner reviews it and must be able to explain every line (AGENTS.md, Roles).
- **Options considered:** keep writing every driver by hand; let the AI design and code.
- **Consequences:** faster drivers, more time for system design (black-box logger, TMR).
  Risk: shallow understanding of code not typed by hand; mitigated by the explain-every-line
  rule and by asking "why" in review.

## D-005 — CLI split into editor, tokenizer and command table; output through a callback
- **Date:** 2026-11-22
- **Context:** The CLI will grow a command per driver (I2C, SPI, CAN) and must be testable
  without the board.
- **Decision:** Three layers in `src/cli.c`: a line editor fed one byte at a time, an
  in-place tokenizer and a dispatcher over a `const {name, fn, help}` table kept in
  `src/commands.c`. Neither layer touches the UART: echo and command output go through a
  `void (*)(char)` callback, so `tests/test_cli.c` runs on the PC with a capturing fake.
  Two-word commands are subcommands of one table entry (`uart stats`), like `git commit`.
- **Options considered:** `if`/`strcmp` chain (grows with every command), `strtok` (hidden
  global state, not reentrant), `printf` (several KB of flash, unclear stack use).
- **Consequences:** a new command is one function and one table row. The tokenizer reports
  overflow instead of printing, so a future `echo` can accept the rest of the line.

## D-004 — USART2 TX is interrupt-driven; writers block only when the buffer is full
- **Date:** 2026-11-14
- **Context:** Polling TX blocks `main` ~87 µs per byte (~9 ms for a 100-character CLI help
  text).
- **Decision:** 64-byte TX ring buffer. `main` is the producer (`tx_head`), the ISR the
  consumer (`tx_tail`). TXEIE is enabled only while there is data: TXE stays set whenever the
  transmitter is idle, so an always-on TXE interrupt would fire continuously. The writer sets
  TXEIE after queueing; the ISR clears it when the buffer is empty.
  Unlike RX, a full TX buffer makes `uart_write_byte()` wait instead of dropping, because
  we produce the data and losing half a message is worse than a short wait.
- **Race note:** CR1 is now written from both `main` and the ISR. `main` uses
  `ATOMIC_SET_BIT` (briefly masks interrupts on the M0+, which has no LDREX/STREX) so its
  read-modify-write cannot overwrite a change the ISR made in between. The ISR uses plain
  `&=`, since `main` cannot preempt it.
- **Consequences:** printing no longer stalls `main` unless more than 63 bytes are queued at
  once. Output order is preserved. DMA could replace the ISR later behind the same API.

---

## D-003 — USART2 RX is interrupt-driven with a lock-free ring buffer
- **Date:** 2026-11-14
- **Context:** Polling RX loses bytes whenever `main` is busy for more than one frame
  (~87 µs at 115200 baud): the second byte overruns RDR and ORE blocks the receiver.
  The CLI and later the GPS parser need every byte while `main` does other work.
- **Options considered:** polling; polling with the 8-byte RX FIFO (`FIFOEN`, delays the
  problem to ~0.7 ms); RXNE interrupt + ring buffer; DMA into a circular buffer.
- **Decision:** RXNE interrupt + 64-byte single-producer/single-consumer ring buffer.
  The ISR only writes `head`, the reader only writes `tail`; both are `volatile uint8_t`,
  so no lock is needed on the single-core M0+. Size is a power of two so wrap is `& 63`
  (the M0+ has no hardware divide). Full buffer drops the new byte and counts it in
  `rx_dropped`. ORE is cleared in the ISR to avoid an interrupt storm.
- **Consequences:** `uart_read_byte()` is non-blocking. ~87 µs × 63 bytes of slack before
  data loss. DMA can replace the ISR later without changing the API. FIFO stays disabled
  for now so RXNE/RDR behave one byte at a time.

---

## D-002 — CMSIS from upstream GitHub, CMake instead of a CubeIDE project
- **Date:** 2026-11-09
- **Context:** CubeIDE projects pull in HAL, `.ioc` and Eclipse metadata, which conflict with
  D-001 and with the CLion/CMake workflow.
- **Decision:** Device and core headers, startup file and `system_stm32g0xx.c` copied
  unmodified from `STMicroelectronics/cmsis_device_g0` v1.4.5 and `ARM-software/CMSIS_5`
  (versions in `third_party/README.md`). Linker script written by hand for 128 KB flash /
  36 KB RAM. Build with CMake presets and arm-none-eabi-gcc.
- **Consequences:** No code generation; clock, pins and peripherals are configured by hand.
  Vendor files are updated by copying a newer release.

---

## D-001 — No HAL, register-level drivers only
- **Date:** 2026-11
- **Context:** The goal of this repo is to understand peripherals at the register level.
- **Decision:** All drivers use CMSIS register definitions only; no HAL/LL/CubeMX.
- **Consequences:** Slower progress, more reading of RM0444; every driver must be tested
  on hardware. Portability to other STM32 families is not a goal.

<!-- Template:
## D-XXX — Title
- **Date:**
- **Context:** what problem forced a choice
- **Options considered:**
- **Decision:**
- **Consequences:** what gets easier, what gets harder
-->
