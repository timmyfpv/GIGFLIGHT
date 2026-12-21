# GIGFLIGHT

GIGFLIGHT is a GIGFPV-focused flight-controller firmware fork derived from the GPLv3 Betaflight project. It starts from the tested upstream firmware base, then narrows the target scope around GIGFPV hardware and adds changes that are verified for that hardware before release.

This is an independent project. The upstream project name is used here only to identify the original GPL source; its name and logo are not used as GIGFLIGHT branding.

## Targets

| Target | MCU | Board | Config repo |
| - | - | - | - |
| `GIGRACE` | `STM32H743VIH6` | GIGFPV GIGRACE | `src/config/configs/GIGF/GIGRACE` |
| `GIGFPV_AIO` | `RP2354A` | GIGFPV AIO V1.6 | `src/config/configs/GIGF/GIGFPV_AIO` |

`GIGFPV_AIO` support is early: it builds and passes the unit tests, but this version still needs bench testing. See [docs/GIGFPV_AIO.md](docs/GIGFPV_AIO.md) for its pin map, flashing steps and bench checklist.

The current upstream base is Betaflight 2026.6.2.

## Current GIGFLIGHT Changes

- Power-loss-safe redundant user configuration storage for the H743 internal flash layout.
- Automatic repair/mirroring when only one valid config slot remains.
- GIGRACE H743 target config with redundant config storage enabled.
- Motor MSP write limiting for safer bench and tooling behavior.
- SPI ExpressLRS 4.x receiver on RP2350, running on the second core.
- `elrs_bindphrase` CLI command, mirrored LED strip outputs and a WS2812 status LED.

## Building

Install the toolchain and fetch the target configs:

```sh
make arm_sdk_install
make configs
```

Build GIGRACE:

```sh
git submodule update --init lib/modules/dronecan/libcanard
make CONFIG=GIGRACE -j4
```

Build GIGFPV_AIO, which also needs the Pico SDK and `picotool`:

```sh
make picotool_install
make CONFIG=GIGFPV_AIO -j4
```

Build artifacts are written under `obj/`.

## Upstream Merging

This fork keeps the upstream repository as a separate remote so fixes and features can still be reviewed, tested, and merged intentionally. The intended flow is to pull upstream changes into a test branch, verify them on GIGFPV hardware, then merge into `main`.

## License And Attribution

GIGFLIGHT remains GPLv3-or-later, matching the upstream license. Original copyright and license notices in source files are preserved. Modified versions are marked through this repository, commit history, and project documentation so responsibility for GIGFLIGHT-specific behavior is separate from the upstream project.

See [LICENSE](LICENSE) for the full license text.
