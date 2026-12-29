/* SPDX-License-Identifier: Apache-2.0 */
/*
 * MagicDoom - an original first-person maze shooter for the 44x11 LED badge.
 *
 * This file is the hardware-independent game. The platform calls md_tick()
 * 30 times a second with the button state and shows md_px[][] afterwards.
 */
#ifndef MAGICDOOM_GAME_H
#define MAGICDOOM_GAME_H

#include <stdint.h>

#define MD_W 44
#define MD_H 11
#define MD_TICK_HZ 30

#define MD_BTN_L 1 /* left button  */
#define MD_BTN_R 2 /* right button */

enum {
	MD_REQ_NONE = 0,
	MD_REQ_POWEROFF, /* player asked to switch off (or was idle) */
	MD_REQ_FLASH,    /* player asked for USB flashing mode */
};

/* Brightness of every LED, 0 (off) .. 3 (full). Indexed [column][row]. */
extern uint8_t md_px[MD_W][MD_H];

void md_init(uint32_t seed);
void md_tick(uint8_t buttons);
int md_request(void); /* returns and clears a pending MD_REQ_* */

/*
 * The game plays itself after a few idle seconds on the title screen; any
 * button takes over again. With md_demo_loop(1) it does so as a display
 * piece: the demo restarts for ever and the idle power-off is disabled.
 */
void md_demo_loop(int on);

/*
 * Tells the game about the battery so the title screen can show it.
 * charging: the charger is filling the battery (USB cable connected).
 * percent: charge 0..100, or -1 if unknown. While charging, the badge
 * does not power itself off for being idle.
 */
void md_set_power(int charging, int percent);

#endif
