# GIGFPV AIO

RP2354A flight controller with an on-board SX1281 ExpressLRS receiver and four ESCs. The board config is in `src/config/configs/GIGF/GIGFPV_AIO/`.

Status: early. It builds and passes the unit tests; work through the [bench checklist](#to-check-on-the-bench) before flying.

## Build and flash

```sh
make CONFIG=GIGFPV_AIO -j4
```

Hold the BOOT button (U26), plug in USB, and copy the `.uf2` from `obj/` to the `RP2350` drive. Once the firmware is running, `bl rom` in the CLI returns to the bootloader. With `picotool`:

```sh
tools/picotool/picotool load -x obj/gigflight_*_GIGFPV_AIO.uf2
```

## Pin map (from the netlist)

| Function | GPIO | | Function | GPIO |
|---|---|---|---|---|
| Gyro SPI0 MISO/CS/SCK/MOSI | 4 / 5 / 6 / 7 | | ELRS SPI1 MISO/NSS/SCK/MOSI | 24 / 25 / 26 / 27 |
| Gyro INT / CLKIN | 10 / 9 (held low) | | ELRS DIO1 / BUSY / NRST | 22 / 23 / 19 |
| Motor 1..4 (ESC1..4) | 28 / 1 / 16 / 12 | | Flash CS (QSPI CS1) | 0 |
| UART0 TX/RX (J1 pads) | 2 / 3 | | UART1 TX/RX (CN1, VTX) | 20 / 21 |
| LED strip L.LED1..4 | 18 / 8 / 17 / 13 | | Status WS2812 (U15) | 14 |
| Beeper (Q1) | 15 | | VBAT ADC (100k/10k) | 29 |

## Board features

Each is a `#define` in the board config; remove it to revert.

- Each connector has a PIO state machine and DMA channel. By default all
  four follow the same grid. Use the LEDs page to give each connector its
  own grid range, solid RGB colour, brightness and length, or switch it off.
  LEDLOW blanks all outputs. Solid colour replaces grid effects and warnings.
  The CLI arrays `led_lane_1` through `led_lane_4` contain mode (0 profile,
  1 solid, 2 off), R, G, B, brightness percent, zero-based start and count.
  MSP2 0x474A returns a bit mask of allocated lanes, capacity and these 28 bytes.
  0x474B updates all four rows in RAM. EEPROM_WRITE persists them.
- `USE_STATUS_LED_WS2812`: the on-board WS2812 is LED0. Colours:
  solid red = armed, solid green = ready (link up), amber flashing = arming
  disabled (alternates with green if link up, blue if no link / binding).
  Change colours with `STATUS_LED_WS2812_*` defines.
- `USE_RX_EXPRESSLRS_BIND_PHRASE`: CLI `elrs_bindphrase <phrase>`.

## Dual core

ExpressLRS runs on core 1. Three lines in the board config
(`USE_MULTICORE`, `USE_RX_SPI_MULTICORE`, `DMA_IRQ_CORE_NUM 0`); delete them for
a single core build (both are build-tested).

| Core 0 (flight code) | Core 1 (ExpressLRS) |
|---|---|
| gyro, PID, mixer, DShot, OSD, blackbox, LEDs, USB/CLI, all DMA IRQs | SX1281 init, DIO1/BUSY EXTI, tick/tock timer alarm, SPI1 (polled), connection state machine, link stats, telemetry framing, bind |
| reads finished RC frames from a lock-free mailbox (`rx_spi.c`) | publishes each frame with its EXTI timestamp |
| runs work handed back by core 1: config saves, MSP over telemetry | — |

- `multicore.c`: core 1 runs a registered poll function between commands, takes
  its own GPIO interrupts, and registers as lockout victim.
- `config_flash.c`: core 1 is parked (in RAM) during flash erase/program.
- `exti_pico.c`: on core 1 the GPIO IRQ uses the requested EXTI priority, so the
  SX1280 driver's `ATOMIC_BLOCK(NVIC_PRIO_RX_*_EXTI)` masks the radio interrupts
  like on STM32 (this resolves the single core caveat below).
- If core 1 stops, core 0 sees no frames and normal RX-loss failsafe triggers.

## ExpressLRS from the CLI

```
elrs_bindphrase my secret phrase    # sets expresslrs_uid exactly like ELRS does
save
```
```
elrs_bindphrase                     # show current UID
bind_rx                             # enter bind mode (alternative to a phrase)
set expresslrs_uid = 0,0,0,0,0,0    # forget binding (boots into bind mode)
set expresslrs_domain = ISM2400     # or CE2400
set expresslrs_model_id = 255       # 255 = model match off
get expresslrs
save
```
Packet rate, switch mode and telemetry ratio follow the TX (set them in the
TX Lua / ELRS web UI). The Configurator Receiver tab also works: Receiver mode
SPI, provider ExpressLRS, bind phrase field.

## Configurator

Use the GIGFLIGHT Configurator. It only connects to firmware that reports the `GIGF` identifier and
answers `MSP2_GIGFLIGHT_COMPAT` (0x4749) with a compatibility level it supports. When a change would
make an older configurator read or write settings wrongly, raise `GIGFLIGHT_COMPAT_LEVEL` in
`src/main/msp/msp_protocol_v2_gigflight.h` and the supported range in the configurator together.

## To check on the bench

1. **Gyro alignment** set to `CW90_DEG_FLIP`, assuming "forward" is the top edge
   of the PCB layout (U22/U24 side) with CN1/antenna at the rear. Verify with the
   3D model on the Setup tab; fix with `gyro_1_sensor_align` / board alignment.
2. **Motor order**: ESC1..4 → M1..M4. Use the Motors tab "Reorder motors" if needed.
3. **ELRS link** (first ELRS SPI on RP2350): bind, hold link at every packet
   rate incl. F1000, `status`/`tasks` for loop time and jitter. If anything looks
   off, flash the single core variant to tell a dual core issue from an ELRS port
   issue. (Single core only: all GPIO interrupts share one IRQ at priority 0x80,
   so the SX1280 driver's `ATOMIC_BLOCK(NVIC_PRIO_RX_*_EXTI)` does not mask them.)
4. **Dual core hand-offs**: `save` while the link is up (receiver stops on core 1,
   core 1 parked during the flash write, link comes back after reboot); bind via
   `elrs_bindphrase` and via `bind_rx`; MSP over telemetry, e.g. Betaflight TX Lua
   scripts changing a PID and saving.
5. **Blackbox flash** detected on QSPI CS1 (`flash_info` in CLI).
6. **Bidirectional DShot** (on by default, DShot300): with props off, check that the
   Motors tab shows RPM and 0% errors on all four motors, and set `motor_poles`.
   Boards that already have a saved config keep their old settings until `defaults`.
7. **SX1281 output**: no PA/LNA on the board.
