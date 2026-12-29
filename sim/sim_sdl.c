/* SPDX-License-Identifier: Apache-2.0 */
/*
 * MagicDoom desktop simulator (SDL2).
 *
 *   Left arrow / Z   left button        Right arrow / X   right button
 *   Esc              quit
 *
 * Run with the argument "demo" to watch the game play itself in a loop.
 *
 * The window shows the 44x11 LED matrix with the badge's brightness levels.
 */
#include "game.h"

#include <SDL2/SDL.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define CELL 26

int main(int argc, char **argv)
{
	if (SDL_Init(SDL_INIT_VIDEO) != 0) {
		fprintf(stderr, "SDL: %s\n", SDL_GetError());
		return 1;
	}
	SDL_Window *win = SDL_CreateWindow("MagicDoom - badge simulator", SDL_WINDOWPOS_CENTERED,
					   SDL_WINDOWPOS_CENTERED, MD_W * CELL, MD_H * CELL, 0);
	SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
	/* LED duty cycles are 1/4, 2/4 and 4/4; shown here roughly as the eye sees them */
	static const uint8_t shade[4] = { 22, 105, 165, 255 };
	uint32_t next = SDL_GetTicks();
	int running = 1;

	md_init((uint32_t)time(NULL));
	if (argc > 1 && !strcmp(argv[1], "demo")) md_demo_loop(1);
	while (running) {
		SDL_Event e;
		while (SDL_PollEvent(&e))
			if (e.type == SDL_QUIT || (e.type == SDL_KEYDOWN && e.key.keysym.sym == SDLK_ESCAPE)) running = 0;

		const uint8_t *k = SDL_GetKeyboardState(NULL);
		uint8_t b = 0;
		if (k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_Z]) b |= MD_BTN_L;
		if (k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_X]) b |= MD_BTN_R;

		/* C held: charging. 1..5: battery at 0, 25, 50, 75, 100 percent */
		static int pct = -1;
		for (int i = 0; i < 5; i++)
			if (k[SDL_SCANCODE_1 + i]) pct = i * 25;
		md_set_power(k[SDL_SCANCODE_C], pct);

		uint32_t now = SDL_GetTicks();
		if ((int32_t)(now - next) >= 0) {
			next += 1000 / MD_TICK_HZ;
			if ((int32_t)(now - next) > 200) next = now;
			md_tick(b);
			int req = md_request();
			if (req == MD_REQ_POWEROFF) running = 0;
			if (req == MD_REQ_FLASH) printf("(the badge would enter USB flashing mode here)\n");
		}

		SDL_SetRenderDrawColor(ren, 8, 8, 8, 255);
		SDL_RenderClear(ren);
		for (int x = 0; x < MD_W; x++)
			for (int y = 0; y < MD_H; y++) {
				uint8_t v = shade[md_px[x][y] & 3];
				SDL_Rect r = { x * CELL + 3, y * CELL + 3, CELL - 6, CELL - 6 };
				SDL_SetRenderDrawColor(ren, v, (uint8_t)(v / 6), (uint8_t)(v / 10), 255);
				SDL_RenderFillRect(ren, &r);
			}
		SDL_RenderPresent(ren);
		SDL_Delay(2);
	}
	SDL_Quit();
	return 0;
}
