# Third-party code

MagicDoom is new code, but it needs a few pieces from elsewhere to talk to the
badge. They are copied here unchanged so the repository builds on its own.

## `badgemagic/`

From [fossasia/badgemagic-firmware](https://github.com/fossasia/badgemagic-firmware)
at commit `30e941e` (`button.h`, `leddrv.c` and `power.c` at `9d387d7`),
Apache-2.0 (see [../LICENSE.md](../LICENSE.md)):

| File | Used for |
|---|---|
| `leddrv.c`, `leddrv.h` | Driving the 44×11 LED matrix |
| `power.c`, `power.h` | Power-off and wake-up |
| `button.h` | Button pins |
| `debug.h` | Needed by `power.c` |
| `font.c`, `font3x5.c` | The 5×7 and 3×5 fonts |

## `wch/`

The parts of WCH's CH58x peripheral library that the game links against, as
shipped in the same Badge Magic firmware commit (`CH5xx_ble_firmware_library`):
start-up code, the RISC-V core support files, the GPIO, power, system, clock,
timer, ADC and flash drivers, their headers and `libISP583.a`. Copyright
Nanjing Qinheng Microelectronics; each file carries its own notice.

The Bluetooth library, the USB code and the rest of the firmware are not
included because the game does not use them.
