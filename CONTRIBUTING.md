# Contributing

GIGFLIGHT is currently focused on GIGFPV hardware, starting with the `GIGRACE` H743 target. Keep changes small, hardware-specific where possible, and easy to test.

Before opening a pull request:

1. Build the affected target with `make CONFIG=GIGRACE -j4`.
2. Describe the hardware used for testing.
3. Include the exact behavior changed and any remaining risk.
4. Keep upstream merges separate from GIGFLIGHT-specific changes.

GPLv3 license and copyright notices from upstream source files must be preserved.
