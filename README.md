# MagicDoom

**MagicDoom** is an original first-person maze shooter for the 44×11 LED name
badge that runs the [Badge Magic firmware](https://github.com/fossasia/badgemagic-firmware)
(WCH CH582M, two buttons). It is a game-only firmware image: no Bluetooth, no
USB data mode, no text animations, just the game and the two buttons.

It started from the question "can this badge run Doom?". With 32 KB of RAM it
cannot, so this is a new game written for the hardware instead, with its own
maps, creatures and art. The whole image is about 40 KB.

MagicDoom is inspired by the original Doom (id Software, 1993), but it is not a
port or a remake: no code, levels, characters, art or sound from Doom are used,
and the project is not affiliated with id Software or its owners.

- First-person 3D maze view with three brightness levels for depth
- Three levels with sliding doors, a key and a locked door, and an exit switch
- Three creatures: grubs (melee), wisps (shoot bolts), hulks (slow and tough)
- Two weapons: a blaster and a scatter gun you find on the way
- A demo mode where the game plays itself
- A desktop simulator, so you can play and test without a badge

## Screenshots

These come from the desktop simulator, which draws the same 44×11 LEDs the
badge has.

| | |
|---|---|
| ![Title screen](docs/screenshots/title.png) | The title screen, with the battery in the top right corner |
| ![A corridor in level 1](docs/screenshots/play.png) | Level 1: a grub in the corridor ahead, your blaster at the bottom |
| ![A room in level 2](docs/screenshots/play-level2.png) | Level 2: nearer walls are brighter, farther ones dimmer |
| ![Menu](docs/screenshots/menu.png) | The menu on PLAY, the first of five entries |
| ![Menu in a game](docs/screenshots/menu-paused.png) | The menu opened during a game, on RESUME |
| ![Battery screen](docs/screenshots/battery.png) | The battery screen at 75 percent |

## Controls

| Action | Buttons |
|---|---|
| Open the menu (title screen) | Tap either button |
| Menu: next entry | Tap the left button |
| Menu: choose the entry | Tap the right button |
| Turn | Hold one button |
| Walk forward | Hold both |
| Fire | Tap either button |
| Fire while walking | Briefly let go of one button and press it again |
| Continue after dying or clearing a level | Tap either button |
| Open the menu during a game | Hold one button for 3 seconds |

Doors open when you walk up to them. The striped door is locked and needs the
key. Walking into the blinking wall ends the level.

### The bars at the sides

![A corridor in level 1](docs/screenshots/play.png)

The outer columns of the display are gauges; the 3D view is everything in
between.

| Where | What it shows |
|---|---|
| Left edge, bright bar | Health. A full column is 100, and each LED is about 9 points. It blinks at 25 or less |
| Right edge, dimmer bar | Ammo. A full column is 60 shots, and each LED is about 5. Below 4 it slowly refills by itself |
| Columns next to both bars | Flash for a moment when you are hit |
| Top LED next to the ammo bar | Lit while you carry the key |

In the picture, health is full and ammo is at 20, the amount you start with.
The bright shape at the bottom centre is your weapon.

### Menu

![Menu](docs/screenshots/menu.png)

The menu shows one entry at a time. The dots along the bottom show how many
entries there are, and the taller, brighter one is where you are. Tap the left
button to move to the next entry and the right button to choose it. After the
last entry it starts again at the first.

| Entry | What it does |
|---|---|
| PLAY | Starts a new game |
| RESUME | Goes back to the paused game (only in a game) |
| QUIT | Leaves the game for the title screen (only in a game) |
| DEMO | The game plays itself over and over, and the badge stays on, until a button is pressed |
| BATTERY | Shows the charge in percent |
| USB FLASH | Hold the right button for a second for USB flashing mode |
| POWER OFF | Switches the badge off; KEY1 wakes it |

The title screen also keeps its shortcuts: hold the left button for 3 seconds
to power off, hold the right button for 3 seconds for USB flashing mode. Leave
the title alone for 8 seconds and the demo starts. The badge powers off after
5 minutes without a button press, including during that demo; a demo chosen
from the menu keeps running.

### Charging

Connecting the USB cable brings up the battery screen, where the cells fill up
over and over while the badge charges. It stays on that screen, without
powering off, until charging ends or you press a button. A game in progress is
not interrupted; use BATTERY in the menu there. Plugging in the cable also
wakes a badge that is switched off. The title screen shows a small battery in
its top right corner.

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

The default build is for the 2-key USB-C badge with alternate wiring: LED pin T
on PB6 and KEY1 connecting to GND. For the standard second-gen wiring use:

```sh
make LED_T_PB6=0 KEY1_ACTIVE_LOW=0 flash
```

If columns 39 and 40 stay dark, `LED_T_PB6` is wrong for your badge. If one
button does nothing, `KEY1_ACTIVE_LOW` is.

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
