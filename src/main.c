/* SPDX-License-Identifier: Apache-2.0 */
/*
 * MagicDoom on the CH582 LED badge: display scan, buttons, power.
 *
 * This image contains only the game. There is no Bluetooth, no USB data
 * mode and no text animations; reflash the normal firmware to get those back.
 */
#include "CH58x_common.h"

#include "button.h"
#include "leddrv.h"
#include "power.h"
#include "game.h"

#define SCAN_HZ 4000 /* same column scan rate as the stock firmware */
#define DCOLS (LED_COLS / 2)

/*
 * Three brightness levels without flicker: every column pair is shown for
 * four scan ticks. plane[0] is lit for the first tick, plane[1] for the
 * second and plane[2] for the last two, so a level 1/2/3 LED is on for
 * 1, 2 or 4 ticks out of 4.
 */
static volatile uint16_t plane[3][LED_COLS];
static volatile uint32_t scan_ticks;

__INTERRUPT
__HIGH_CODE
void TMR0_IRQHandler(void)
{
	static int i;

	if (TMR0_GetITFlag(TMR0_3_IT_CYC_END)) {
		int sub = i & 3, dcol = i >> 2;

		if (sub < 3) led_write2dcol(dcol, plane[sub][dcol * 2], plane[sub][dcol * 2 + 1]);
		if (++i >= DCOLS * 4) i = 0;
		scan_ticks++;
		TMR0_ClearITFlag(TMR0_3_IT_CYC_END);
	}
}

static void show(void)
{
	for (int x = 0; x < LED_COLS; x++) {
		uint16_t p0 = 0, p1 = 0, p2 = 0;

		for (int y = 0; y < LED_ROWS; y++) {
			uint8_t v = md_px[x][y];
			if (v >= 1) p0 |= 1u << y;
			if (v >= 2) p1 |= 1u << y;
			if (v >= 3) p2 |= 1u << y;
		}
		plane[0][x] = p0;
		plane[1][x] = p1;
		plane[2][x] = p2;
	}
}

static uint8_t read_buttons(void)
{
	uint8_t b = 0;

#ifdef MAGICDOOM_SWAP_BUTTONS
	if (isPressed(KEY1)) b |= MD_BTN_R;
	if (isPressed(KEY2)) b |= MD_BTN_L;
#else
	if (isPressed(KEY1)) b |= MD_BTN_L;
	if (isPressed(KEY2)) b |= MD_BTN_R;
#endif
	return b;
}

/*
 * Battery voltage in percent, from the divider on PA5 (182k/100k, 2.1 V
 * full scale, 12 bit): 3.3 V is shown as empty and 4.2 V as full.
 */
static int battery_percent(void)
{
	int mv = batt_raw() * 5922 / 4096;
	int pct = (mv - 3300) / 9;

	return pct < 0 ? 0 : pct > 100 ? 100 : pct;
}

static void display_off(void)
{
	PFIC_DisableIRQ(TMR0_IRQn);
	leds_releaseall();
}

int main(void)
{
	SetSysClock(CLK_SOURCE_PLL_60MHz);

	GPIOA_ModeCfg(KEY1_PIN, KEY1_PULL_MODE);
	GPIOB_ModeCfg(KEY2_PIN, GPIO_ModeIN_PU);

	led_init();
	TMR0_TimerInit(FREQ_SYS / SCAN_HZ);
	TMR0_ITCfg(ENABLE, TMR0_3_IT_CYC_END);
	PFIC_EnableIRQ(TMR0_IRQn);

	power_init();
	md_init(1);
	md_set_power(charging_status(), battery_percent());
#ifdef MAGICDOOM_DEMO
	md_demo_loop(1);
#endif

	uint32_t next = scan_ticks;
	int power_poll = 0;
	while (1) {
		while ((int32_t)(scan_ticks - next) < 0)
			;
		next += SCAN_HZ / MD_TICK_HZ;

		if (++power_poll >= 2 * MD_TICK_HZ) { /* every two seconds */
			power_poll = 0;
			md_set_power(charging_status(), battery_percent());
		}
		md_tick(read_buttons());
		show();

		switch (md_request()) {
		case MD_REQ_POWEROFF:
			display_off();
			/* KEY1 wakes the badge, so wait until it is let go */
			while (isPressed(KEY1) || isPressed(KEY2))
				;
			DelayMs(100);
			poweroff();
			break;
		case MD_REQ_FLASH:
			/* KEY2 is the chip's boot pin: resetting while it is held
			 * down hands over to the built-in USB bootloader. */
			display_off();
			DelayMs(50);
			SYS_ResetExecute();
			break;
		default:
			break;
		}
	}
}
