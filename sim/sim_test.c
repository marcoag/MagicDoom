/* SPDX-License-Identifier: Apache-2.0 */
/*
 * Headless checks for MagicDoom, run on the desktop.
 *
 *   sim_test levels          validate every map (shape, reachability)
 *   sim_test rules           scripted checks of the game rules
 *   sim_test demo N [every]  let the demo bot play N ticks; it must win at least once
 *   sim_test fuzz N          N ticks of random input (run under ASan)
 *   sim_test play "script"   run a script and print frames as text
 *
 * Script: space separated steps "<keys><ticks>[!]" where keys is one of
 *   -  nothing   L  left   R  right   B  both
 * and a trailing ! prints the frame after the step. Example: "L3 -1 B40!"
 */
#include "game.h"
#include "levels.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void dump(void)
{
	static const char *shade[] = { " ", "░", "▒", "█" };

	printf("+--------------------------------------------+\n");
	for (int y = 0; y < MD_H; y++) {
		printf("|");
		for (int x = 0; x < MD_W; x++) printf("%s", shade[md_px[x][y] & 3]);
		printf("|\n");
	}
	printf("+--------------------------------------------+\n");
}

static int walkable(char c, int with_key)
{
	if (c == '#' || c == '%' || c == 'X') return 0;
	if (c == 'L') return with_key;
	return 1;
}

static void flood(const level_t *L, char seen[MAP_MAX_H][MAP_MAX_W], int sx, int sy, int with_key)
{
	static int qx[MAP_MAX_W * MAP_MAX_H], qy[MAP_MAX_W * MAP_MAX_H];
	int head = 0, tail = 0;

	memset(seen, 0, MAP_MAX_H * MAP_MAX_W);
	seen[sy][sx] = 1;
	qx[tail] = sx;
	qy[tail++] = sy;
	while (head < tail) {
		int x = qx[head], y = qy[head++];
		static const int d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
		for (int i = 0; i < 4; i++) {
			int nx = x + d[i][0], ny = y + d[i][1];
			if (nx < 0 || ny < 0 || nx >= L->w || ny >= L->h || seen[ny][nx]) continue;
			if (!walkable(L->rows[ny][nx], with_key)) continue;
			seen[ny][nx] = 1;
			qx[tail] = nx;
			qy[tail++] = ny;
		}
	}
}

static int check_levels(void)
{
	int bad = 0;

	for (int n = 0; n < LEVEL_COUNT; n++) {
		const level_t *L = &levels[n];
		static char seen[MAP_MAX_H][MAP_MAX_W];
		int sx = -1, sy = -1, starts = 0, locks = 0, keys = 0, exits = 0;

		if (L->w > MAP_MAX_W || L->h > MAP_MAX_H) {
			printf("%s: too big\n", L->name);
			bad++;
			continue;
		}
		for (int y = 0; y < L->h; y++) {
			if ((int)strlen(L->rows[y]) != L->w) {
				printf("%s: row %d is %zu wide, expected %d\n", L->name, y, strlen(L->rows[y]), L->w);
				bad++;
			}
		}
		if (bad) continue;
		for (int y = 0; y < L->h; y++)
			for (int x = 0; x < L->w; x++) {
				char c = L->rows[y][x];
				int edge = x == 0 || y == 0 || x == L->w - 1 || y == L->h - 1;
				if (!strchr("#%.DLX><v^gwh+akS", c)) {
					printf("%s: unknown tile '%c' at %d,%d\n", L->name, c, x, y);
					bad++;
				}
				if (edge && !strchr("#%X", c)) {
					printf("%s: open border at %d,%d\n", L->name, x, y);
					bad++;
				}
				if (strchr("><v^", c)) { sx = x; sy = y; starts++; }
				if (c == 'L') locks++;
				if (c == 'k') keys++;
				if (c == 'X') exits++;
			}
		if (starts != 1 || exits < 1) {
			printf("%s: needs exactly one start and an exit\n", L->name);
			bad++;
			continue;
		}

		/* the key must be reachable before any locked door is opened */
		flood(L, seen, sx, sy, 0);
		for (int y = 0; y < L->h; y++)
			for (int x = 0; x < L->w; x++)
				if (L->rows[y][x] == 'k' && !seen[y][x]) {
					printf("%s: key at %d,%d is behind a locked door\n", L->name, x, y);
					bad++;
				}
		if (locks && !keys) {
			printf("%s: locked door but no key\n", L->name);
			bad++;
		}

		/* with the key, everything placed must be reachable, and so must an exit */
		flood(L, seen, sx, sy, 1);
		int exit_ok = 0;
		for (int y = 0; y < L->h; y++)
			for (int x = 0; x < L->w; x++) {
				char c = L->rows[y][x];
				if (strchr("gwh+akSDL", c) && !seen[y][x]) {
					printf("%s: '%c' at %d,%d cannot be reached\n", L->name, c, x, y);
					bad++;
				}
				if (c == 'X') {
					if (x > 0 && seen[y][x - 1]) exit_ok = 1;
					if (x < L->w - 1 && seen[y][x + 1]) exit_ok = 1;
					if (y > 0 && seen[y - 1][x]) exit_ok = 1;
					if (y < L->h - 1 && seen[y + 1][x]) exit_ok = 1;
				}
			}
		if (!exit_ok) {
			printf("%s: exit cannot be reached\n", L->name);
			bad++;
		}
		printf("%s: %dx%d %s\n", L->name, L->w, L->h, bad ? "FAILED" : "ok");
	}
	return bad;
}

void md_dbg_place(int level, int x10, int y10, int angle);
int md_dbg_get(int what);
enum { G_STATE, G_LEVEL, G_HP, G_KILLS, G_KEY, G_X, G_Y, G_AMMO, G_SCATTER };

static void hold(uint8_t b, int n)
{
	for (int i = 0; i < n; i++) md_tick(b);
}

static int fails;
static void expect(const char *what, int got, int want)
{
	printf("%-52s %s (got %d, want %d)\n", what, got == want ? "ok" : "FAIL", got, want);
	if (got != want) fails++;
}

static int check_rules(void)
{
	const uint8_t B = MD_BTN_L | MD_BTN_R;

	/* level 1: the grub two tiles ahead dies to two blaster taps */
	md_dbg_place(0, 65, 25, 0);
	hold(MD_BTN_L, 2); hold(0, 12);
	expect("one tap hurts but does not kill a grub", md_dbg_get(G_KILLS), 0);
	hold(MD_BTN_R, 2); hold(0, 12);
	expect("second tap kills it", md_dbg_get(G_KILLS), 1);
	expect("two shots used two ammo", md_dbg_get(G_AMMO), 18);

	/* a long press turns and does not fire */
	md_dbg_place(0, 15, 15, 0);
	hold(MD_BTN_L, 20); hold(0, 3);
	expect("holding a button does not fire", md_dbg_get(G_AMMO), 20);

	/* flick while walking fires */
	md_dbg_place(0, 15, 15, 0);
	hold(B, 5); hold(MD_BTN_L, 2); hold(B, 3); hold(0, 3);
	expect("flick while walking fires once", md_dbg_get(G_AMMO), 19);

	/* walls stop the player */
	md_dbg_place(0, 15, 15, 512);
	hold(B, 60);
	expect("west wall stops the player (x)", md_dbg_get(G_X) >= 12, 1);

	/* doors open when approached and let the player through */
	md_dbg_place(0, 35, 25, 0);
	hold(B, 60);
	expect("player passes the first door", md_dbg_get(G_X) > 60, 1);

	/* exit switch ends the level, a tap moves on */
	md_dbg_place(0, 175, 95, 0);
	hold(B, 40);
	expect("walking into the exit clears level 1", md_dbg_get(G_STATE), 4);
	hold(0, 40); hold(MD_BTN_L, 3); hold(0, 2);
	expect("tap starts level 2", md_dbg_get(G_LEVEL), 1);

	/* level 2: locked door holds without the key, opens with it */
	md_dbg_place(1, 155, 25, 0);
	hold(B, 60);
	expect("locked door blocks without key", md_dbg_get(G_X) < 170, 1);
	md_dbg_place(-1, 185, 65, 768);
	hold(B, 30);
	expect("key picked up", md_dbg_get(G_KEY), 1);
	md_dbg_place(-1, 155, 25, 0);
	hold(B, 90);
	expect("locked door opens with key and exit clears level 2", md_dbg_get(G_STATE), 4);

	/* scatter gun pickup */
	md_dbg_place(1, 95, 85, 768);
	hold(B, 30);
	expect("scatter gun picked up", md_dbg_get(G_SCATTER), 1);

	/* monsters hurt, and death can be restarted from */
	md_dbg_place(2, 115, 65, 256);
	hold(0, 30 * 60);
	expect("standing next to a hulk is fatal", md_dbg_get(G_STATE), 3);
	hold(0, 60); hold(MD_BTN_R, 3); hold(0, 2);
	expect("tap after death restarts the level", md_dbg_get(G_STATE), 1);
	expect("...with health restored", md_dbg_get(G_HP), 100);

	/* last exit wins the game */
	md_dbg_place(2, 205, 105, 0);
	hold(B, 40);
	expect("last exit wins", md_dbg_get(G_STATE), 5);

	/* battery on the title screen */
	md_init(1);
	hold(0, 1);
	expect("no battery shown while the charge is unknown", md_px[MD_W - 2][0], 0);
	md_set_power(0, 50);
	hold(0, 1);
	expect("half charge lights two of four cells", (md_px[MD_W - 2][4] == 3) + (md_px[MD_W - 2][3] == 3) +
		(md_px[MD_W - 2][2] == 3) + (md_px[MD_W - 2][1] == 3), 2);
	md_set_power(1, 50);
	hold(0, 1);
	expect("connecting the cable shows the charging screen", md_dbg_get(G_STATE), 7);
	int seen = 0;
	for (int i = 0; i < 40; i++) {
		hold(0, 1);
		seen |= 1 << ((md_px[6][5] == 3) + (md_px[10][5] == 3) + (md_px[14][5] == 3) + (md_px[18][5] == 3));
	}
	expect("charging animates through empty to full", seen, 31);
	hold(0, 20 * MD_TICK_HZ);
	expect("it stays up while charging", md_dbg_get(G_STATE), 7);
	md_set_power(0, 50);
	hold(0, 9 * MD_TICK_HZ);
	expect("and goes back to the title afterwards", md_dbg_get(G_STATE), 0);

	/* menu: left is next, right chooses */
	md_init(1);
	hold(MD_BTN_L, 2); hold(0, 2);
	expect("a tap on the title opens the menu", md_dbg_get(G_STATE), 6);
	hold(MD_BTN_R, 2); hold(0, 2);
	expect("PLAY starts level 1", md_dbg_get(G_STATE), 1);
	hold(0, 3 * MD_TICK_HZ);
	hold(MD_BTN_L, 3 * MD_TICK_HZ + 2); hold(0, 2);
	expect("holding one button in a game opens the menu", md_dbg_get(G_STATE), 6);
	hold(MD_BTN_R, 2); hold(0, 2);
	expect("RESUME goes back to the game", md_dbg_get(G_STATE), 2);
	hold(MD_BTN_R, 3 * MD_TICK_HZ + 2); hold(0, 2);
	hold(MD_BTN_L, 2); hold(0, 2);
	hold(MD_BTN_R, 2); hold(0, 2);
	expect("QUIT leaves the game for the title", md_dbg_get(G_STATE), 0);
	hold(MD_BTN_R, 2); hold(0, 2);
	hold(MD_BTN_L, 2); hold(0, 2);
	hold(MD_BTN_R, 2); hold(0, 2);
	expect("DEMO starts the demo", md_dbg_get(11), 1);
	(void)md_request();
	hold(0, 15 * 60 * MD_TICK_HZ);
	expect("a demo chosen from the menu never powers off", md_request(), MD_REQ_NONE);
	expect("...and is still playing", md_dbg_get(11), 1);
	hold(MD_BTN_L, 2); hold(0, 2);
	expect("a button ends the demo", md_dbg_get(G_STATE), 0);
	hold(MD_BTN_R, 2); hold(0, 2);
	for (int i = 0; i < 3; i++) { hold(MD_BTN_L, 2); hold(0, 2); }
	(void)md_request();
	hold(MD_BTN_R, 2); hold(0, 2);
	expect("a tap on USB FLASH is not enough", md_request(), MD_REQ_NONE);
	hold(MD_BTN_R, MD_TICK_HZ + 1);
	expect("holding right on USB FLASH asks for flashing mode", md_request(), MD_REQ_FLASH);
	hold(0, 2);
	hold(MD_BTN_L, 2); hold(0, 2);
	hold(MD_BTN_R, 2); hold(0, 2);
	expect("POWER OFF asks to switch off", md_request(), MD_REQ_POWEROFF);
	md_init(1);
	hold(MD_BTN_L, 2); hold(0, 2);
	hold(0, 9 * MD_TICK_HZ);
	expect("an untouched menu goes back to the title", md_dbg_get(G_STATE), 0);

	/* idle power-off waits while the charger is on */
	md_init(1);
	md_set_power(1, 50);
	(void)md_request();
	hold(0, 301 * MD_TICK_HZ);
	expect("no idle power-off while charging", md_request(), MD_REQ_NONE);
	md_set_power(0, 50);
	hold(0, 301 * MD_TICK_HZ);
	expect("idle power-off once the charger is off", md_request(), MD_REQ_POWEROFF);
	md_init(1);
	(void)md_request();
	hold(0, 9 * MD_TICK_HZ);
	expect("the title starts the demo by itself", md_dbg_get(11), 1);
	hold(0, 300 * MD_TICK_HZ);
	expect("that demo still powers off after 5 idle minutes", md_request(), MD_REQ_POWEROFF);
	return fails;
}

static void run_script(const char *script)
{
	char *copy = strdup(script);

	for (char *tok = strtok(copy, " "); tok; tok = strtok(NULL, " ")) {
		uint8_t b = 0;
		int n = atoi(tok + 1);

		switch (tok[0]) {
		case 'L': b = MD_BTN_L; break;
		case 'R': b = MD_BTN_R; break;
		case 'B': b = MD_BTN_L | MD_BTN_R; break;
		default: break;
		}
		for (int i = 0; i < n; i++) md_tick(b);
		if (tok[strlen(tok) - 1] == '!') {
			printf("after %s\n", tok);
			dump();
		}
	}
	free(copy);
}

int main(int argc, char **argv)
{
	if (argc >= 2 && !strcmp(argv[1], "levels")) return check_levels() ? 1 : 0;

	md_init(42);
	if (argc >= 2 && !strcmp(argv[1], "rules")) return check_rules() ? 1 : 0;
	if (argc >= 3 && !strcmp(argv[1], "fuzz")) {
		long n = atol(argv[2]);
		uint8_t b = 0;
		unsigned seed = 7;

		for (long i = 0; i < n; i++) {
			seed = seed * 1103515245u + 12345u;
			if ((seed >> 16) % 6 == 0) b = (seed >> 20) & 3;
			md_tick(b);
			(void)md_request();
			for (int x = 0; x < MD_W; x++)
				for (int y = 0; y < MD_H; y++)
					if (md_px[x][y] > 3) {
						printf("bad brightness at tick %ld\n", i);
						return 1;
					}
		}
		printf("fuzz: %ld ticks ok\n", n);
		dump();
		return 0;
	}
	if (argc >= 3 && !strcmp(argv[1], "demo")) {
		/* the bot must be able to finish the whole game by itself */
		long n = atol(argv[2]);
		int verbose = argc >= 4;
		int last_level = -1, last_state = -1;

		md_demo_loop(1);
		for (long i = 0; i < n; i++) {
			md_tick(0);
			if (md_request() != MD_REQ_NONE) {
				printf("demo asked for power-off or flashing mode\n");
				return 1;
			}
			if (verbose && (md_dbg_get(G_LEVEL) != last_level || md_dbg_get(G_STATE) != last_state)) {
				last_level = md_dbg_get(G_LEVEL);
				last_state = md_dbg_get(G_STATE);
				printf("t=%5.1fs level %d state %d hp %d ammo %d wins %d deaths %d\n", i / 30.0,
				       last_level + 1, last_state, md_dbg_get(G_HP), md_dbg_get(G_AMMO), md_dbg_get(9),
				       md_dbg_get(10));
			}
			if (verbose && i % atol(argv[3]) == 0) dump();
		}
		printf("demo: %ld ticks (%ld min), %d wins, %d deaths\n", n, n / 1800, md_dbg_get(9), md_dbg_get(10));
		return md_dbg_get(9) > 0 ? 0 : 1;
	}
	if (argc >= 3 && !strcmp(argv[1], "play")) {
		run_script(argv[2]);
		return 0;
	}
	fprintf(stderr, "usage: %s levels | fuzz N | play \"script\"\n", argv[0]);
	return 2;
}
