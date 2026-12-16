# Hardware

Fill in as wiring is decided. If something is not written here, it is not decided yet.

## Boards
| Board | Role | Logic level | Notes |
|---|---|---|---|
| Nucleo-G071RB | Main MCU | 3.3 V | ST-LINK virtual COM port on USART2 (PA2 TX / PA3 RX, AF1; UM2324 §6.9). PA2/PA3 are NOT on Arduino D1/D0 (those are PC4/PC5, USART1); probe PA2 on the ST morpho header |
| Arduino Due R3 (SAM3X8E, Cortex-M3, 84 MHz) | Second node: I2C slave, CAN node 2, TMR diversity | **3.3 V** | I/O pins are NOT 5 V tolerant: never feed them 5 V signals. Has 2 on-chip CAN controllers (CAN0/CAN1) → can use the spare TJA1050 boards directly, with RX level-shifted |
| Raspberry Pi 2 | Host tools / logging prototypes | 3.3 V | |

## Modules
| Module | Bus | Supply | Notes |
|---|---|---|---|
| MPU6050 (GY-521) | I2C, addr 0x68 | 3.3–5 V | Genuine WHO_AM_I = 0x68; **this board reads 0x72** (not a genuine die, register map matches: PWR_MGMT_1 resets to 0x40, accel gives 1 g). On-board pull-ups present (lines idle at 3.31 V). **Mounted chip-down** on the breadboard (long header pins on the chip side), so Z reads -1 g at rest |
| MicroSD module | SPI | TODO | |
| GPS (NEO-6M or similar) | UART, 9600 baud NMEA | TODO | Header pins need soldering |
| MCP2515 + TJA1050 (x2) | SPI2 (`CS=PC1`) | **5 V** | **8.000 MHz crystal**. TJA1050 requires 5 V; MCP2515 `SO` outputs 5 V → safe on `PC2` (`FT`). `3.3 V` MCU outputs into 5 V MCP2515 (`V_IH` = 0.7×VDD ≈ 3.5 V, DS20001801 §13.1) works on bench (USB 5 V ≈ 4.7–4.9 V), would need level-shifting or 3.3 V transceiver (e.g. TJA1051T/3) in production. Never connect directly to Due. J1 = 120 Ω termination on both bus ends |
| TJA1050 transceiver (x2, spare) | — | 5 V | No CAN controller. Usable with the Due's on-chip CAN; its RXD outputs 5 V → level-shift or divide before the Due |

## Pin map (STM32G071RB)
| Function | Pin | AF | Connected to | 5 V tolerant? |
|---|---|---|---|---|
| USART2 TX | PA2 | AF1 | ST-LINK VCP | FT_a: 5 V tolerant except in analog mode |
| USART2 RX | PA3 | AF1 | ST-LINK VCP | FT_a: 5 V tolerant except in analog mode |
| I2C SCL | PB8 (D15) | AF6 | MPU6050 | FT_f: 5 V tolerant (configured open-drain) |
| I2C SDA | PB9 (D14) | AF6 | MPU6050 | FT_f: 5 V tolerant (configured open-drain) |
| SPI2 SCK | PA0 (A0 / CN7) | AF0 | SD / MCP2515 | FT_a: 5 V tolerant except in analog mode |
| SPI2 MISO | PC2 (CN7) | AF1 | SD / MCP2515 | FT: 5 V tolerant (safe for 5 V MCP2515 SO) |
| SPI2 MOSI | PC3 (CN7) | AF1 | SD / MCP2515 | FT: 5 V tolerant |
| SPI2 CS_SD | PC0 (CN10) | GPIO out | MicroSD | FT: 5 V tolerant, active-low software CS |
| SPI2 CS_CAN | PC1 (CN10) | GPIO out | MCP2515 | FT: 5 V tolerant, active-low software CS |

## Silicon revision
- Revision **Y** (REV_ID 0x2001), device ID 0x460, read by STM32CubeProgrammer on 2026-11-09.
  ES0418 errata listed for rev Y apply to this board.

## Clock
- SYSCLK: HSI16 = 16 MHz (no PLL yet); UART BRR and I2C TIMINGR assume 16 MHz
- Constraint: keep APB / I2C1 kernel clock below 1.5 or above 3 (ES0418 2.11.6), e.g. not
  APB 32 MHz with I2C1 on HSI16. Today both are 16 MHz (ratio 1).
- APB: TODO

## Bench equipment
- 8-channel USB logic analyzer (Saleae-compatible, PulseView/fx2lafw). Plug directly into the PC, not through a USB hub
- Multimeter
