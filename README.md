# MagicDoom

**MagicDoom** is an original first-person maze shooter for the 44×11 LED name
badge that runs the [Badge Magic firmware](https://github.com/fossasia/badgemagic-firmware)
(WCH CH582M, two buttons). It is a game-only firmware image: no Bluetooth, no
USB data mode, no text animations, just the game and the two buttons.

It started from the question "can this badge run Doom?". With 32 KB of RAM it
cannot, so this is a new game written for the hardware instead, with its own
maps, creatures and art. The whole image is about 37 KB.

MagicDoom is inspired by the original Doom (id Software, 1993), but it is not a
port or a remake: no code, levels, characters, art or sound from Doom are used,
and the project is not affiliated with id Software or its owners.

- First-person 3D maze view with three brightness levels for depth
- Three levels with sliding doors, a key and a locked door, and an exit switch
- Three creatures: grubs (melee), wisps (shoot bolts), hulks (slow and tough)
- Two weapons: a blaster and a scatter gun you find on the way
- A demo mode where the game plays itself
- A desktop simulator, so you can play and test without a badge

## Controls

| Action | Buttons |
|---|---|
| Start (title screen) | Tap either button |
| Turn | Hold one button |
| Walk forward | Hold both |
| Fire | Tap either button |
| Fire while walking | Briefly let go of one button and press it again |
| Continue after dying or clearing a level | Tap either button |

Doors open when you walk up to them. The striped door is locked and needs the
key. Walking into the blinking wall ends the level. The left edge of the
display is your health, the right edge your ammo.

On the title screen: hold the left button for 3 seconds to power off, hold the
right button for 3 seconds for USB flashing mode. Leave it alone for 8 seconds
and the demo starts; any button takes over again. The badge powers off after
5 idle minutes and KEY1 wakes it.

## Play it on the desktop

Needs `gcc`, `make` and SDL2.

```sh
git clone https://github.com/marcoag/MagicDoom.git
cd MagicDoom
make run     # play: arrow keys or Z/X are the two buttons, Esc quits
make demo    # watch the game play itself
make test    # map checks, rule checks, a demo run and random input
```

## Put it on a badge

> **Warning:** this replaces the firmware on the badge. Bluetooth, wireless
> updates and everything else the normal firmware does are gone until you
> flash that firmware back over USB. Only flash a badge that the Badge Magic
> firmware supports (CH582M chip, 44 LED columns); read the warnings in the
> [Badge Magic firmware README](https://github.com/fossasia/badgemagic-firmware#readme)
> first. Flashing the wrong badge can brick it.

Build with the `riscv-none-embed-gcc` toolchain (MounRiver / WCH). The
Makefile uses `../MRS_Toolchain_Linux_x64_V1.92` if it is unpacked next to the
repository, and otherwise the one on your `PATH`; you can also pass
`PREFIX=/path/to/bin/riscv-none-embed-`:

```sh
make              # build/magicdoom.bin
make DEMO=1       # build/magicdoom-demo.bin: plays itself for ever, never powers off
```

Install [wchisp](https://github.com/ch32-rs/wchisp), put the badge in USB
flashing mode (hold KEY2, the button near the USB port, while plugging in USB
with the battery disconnected; the Badge Magic README has the details), then:

```sh
wchisp config reset
make flash        # or: make DEMO=1 flash
```

If left and right feel swapped on your badge, build with `SWAP_BUTTONS=1`.

To go back, flash the normal Badge Magic firmware the same way.

## Status

The game logic is covered by automated checks on the desktop. The brightness
levels (made by lighting each LED for 1, 2 or 4 of 4 scan ticks) and the
flashing-mode shortcut depend on the hardware; please open an issue if either
misbehaves on your badge.

## How it is put together

| Path | What it is |
|---|---|
| `src/game.c` | The whole game, in portable fixed-point C: raycaster, sprites, creatures, doors, input, demo bot |
| `src/levels.h` | The maps, as text you can edit |
| `src/sprites.h` | The 8×8 sprites, as text |
| `src/main.c` | Badge glue: display scan with brightness planes, buttons, power |
| `sim/sim_sdl.c` | Desktop simulator |
| `sim/sim_test.c` | Headless checks |
| `third_party/` | The LED driver, fonts and power code from the Badge Magic firmware, and the parts of WCH's chip library the game links against. See [third_party/README.md](third_party/README.md) |

## Licence and credits

Apache-2.0, like the firmware it builds on. See [LICENSE.md](LICENSE.md).

The LED driver, fonts and power handling come from
[fossasia/badgemagic-firmware](https://github.com/fossasia/badgemagic-firmware);
the chip support comes from WCH's CH58x library. MagicDoom itself is new code.
