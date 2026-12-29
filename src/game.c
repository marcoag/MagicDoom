/* SPDX-License-Identifier: Apache-2.0 */
/*
 * MagicDoom - an original first-person maze shooter for the 44x11 LED badge.
 *
 * Fixed-point raycaster with three brightness levels, sprites, doors, keys,
 * two weapons and three kinds of creature. Everything here is portable C:
 * the badge build and the desktop simulator share this file unchanged.
 *
 * Controls (two buttons):
 *   hold one          turn that way
 *   hold both         walk forward
 *   tap one           fire
 *   while walking, briefly let go of one button and press it again: fire
 */
#include "game.h"
#include "levels.h"
#include "sprites.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

extern uint8_t font3x5[][4];

/* ---------- fixed point ---------- */

typedef int32_t fx;
#define FP 16
#define ONE (1 << FP)
#define HALF (ONE / 2)
#define F(x) ((fx)((x) * ONE))

static inline fx fxmul(fx a, fx b) { return (fx)(((int64_t)a * b) >> FP); }
static inline fx fxdiv(fx a, fx b) { return (fx)((((int64_t)a) << FP) / b); }
static inline fx fabs_(fx a) { return a < 0 ? -a : a; }
static inline int ffloor(fx a) { return a >> FP; }
static inline int fceil(fx a) { return (a + ONE - 1) >> FP; }

#define ANGLES 1024
static int16_t sintab[ANGLES]; /* Q14 */
static inline fx fsin(int a) { return (fx)sintab[a & (ANGLES - 1)] * 4; }
static inline fx fcos(int a) { return fsin(a + ANGLES / 4); }

static uint32_t isqrt64(uint64_t v)
{
	uint64_t r = 0, bit = (uint64_t)1 << 62;
	while (bit > v) bit >>= 2;
	while (bit) {
		if (v >= r + bit) {
			v -= r + bit;
			r = (r >> 1) + bit;
		} else {
			r >>= 1;
		}
		bit >>= 2;
	}
	return (uint32_t)r;
}

static fx fdist(fx dx, fx dy)
{
	return (fx)isqrt64((uint64_t)((int64_t)dx * dx) + (uint64_t)((int64_t)dy * dy));
}

static uint32_t rng_state = 0x1234567;
static uint32_t rnd(void)
{
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 17;
	rng_state ^= rng_state << 5;
	return rng_state;
}

/* ---------- tuning ---------- */

#define VW 40  /* width of the 3D view in LEDs */
#define VX0 2  /* its first column; columns 0 and 43 are the status bars */
#define CYF F(5.5)
#define WALLH F(7.0) /* half wall height in LEDs at distance 1 */

#define PLAYER_R F(0.22)
#define PLAYER_SPEED (F(2.8) / MD_TICK_HZ)
#define TURN_DELAY 3 /* ticks a button is held before turning starts */
#define TAP_MAX 5    /* longest press that still counts as a tap */
#define FLICK_MAX 4  /* longest release-and-repress that fires while walking */

#define MAX_MON 24
#define MAX_ITEM 24
#define MAX_SHOT 8
#define MAX_DOOR 16
#define DOOR_MAX 12

#define AMMO_MAX 60
#define IDLE_OFF_TICKS (300 * MD_TICK_HZ)
#define DEMO_AFTER_TICKS (8 * MD_TICK_HZ) /* idle time on the title before the demo starts */
#define HOLD_TICKS (3 * MD_TICK_HZ)
#define MENU_HOLD_TICKS MD_TICK_HZ       /* hold to confirm USB flashing in the menu */
#define MENU_IDLE_TICKS (8 * MD_TICK_HZ) /* an untouched menu goes back to the title */

/* ---------- state ---------- */

enum { T_FLOOR, T_WALL, T_WALL2, T_DOOR, T_LOCK, T_EXIT };
enum { GS_TITLE, GS_INTRO, GS_PLAY, GS_DEAD, GS_DONE, GS_WIN, GS_MENU, GS_BATT };
enum { M_GRUB, M_WISP, M_HULK };
enum { MS_SLEEP, MS_CHASE, MS_PAIN, MS_DYING, MS_DEAD };
enum { I_HEALTH, I_AMMO, I_KEY, I_GUN };
enum { DS_CLOSED, DS_OPENING, DS_OPEN, DS_CLOSING };

typedef struct {
	uint8_t hp, dmg, ranged;
	fx speed, w, h;
	const char *const *spr[2];
} montype_t;

static const montype_t montypes[] = {
	[M_GRUB] = { 2, 8, 0, F(1.7) / MD_TICK_HZ, F(0.6), F(0.6), { spr_grub_a, spr_grub_b } },
	[M_WISP] = { 2, 10, 1, F(1.1) / MD_TICK_HZ, F(0.5), F(0.5), { spr_wisp_a, spr_wisp_b } },
	[M_HULK] = { 7, 20, 0, F(1.1) / MD_TICK_HZ, F(0.8), F(0.9), { spr_hulk_a, spr_hulk_b } },
};

typedef struct {
	fx x, y;
	uint8_t type, state, hp, timer, cool, sees;
} mon_t;
typedef struct {
	fx x, y;
	uint8_t type, live;
} item_t;
typedef struct {
	fx x, y, dx, dy;
	uint8_t live;
} shot_t;
typedef struct {
	uint8_t x, y, open, state, timer, locked;
} door_t;

uint8_t md_px[MD_W][MD_H];

static uint8_t map[MAP_MAX_H][MAP_MAX_W];
static int map_w, map_h;
static mon_t mons[MAX_MON];
static item_t items[MAX_ITEM];
static shot_t shots[MAX_SHOT];
static door_t doors[MAX_DOOR];
static int n_mon, n_item, n_door;

static struct {
	fx x, y;
	int a;
	int hp, ammo;
	int scatter, key;
	int cool, flash, hurt, walking;
} P;

static struct {
	int hp, ammo, scatter;
} saved; /* what the player had when the level began */

static struct {
	int combo, pend, hold, dir;
} in;

static int gstate, gtimer, level_no;
static int kills, kill_total, level_kills, level_mons;
static uint32_t tick_no;
static int idle_ticks, hold_l, hold_r, request;
static const char *msg;
static int msg_timer;
static fx zbuf[VW];
static uint8_t fire[MD_W][5];

/* self-playing demo: a bot that presses the same two buttons a player would */
static struct {
	int on, loop, seq, walking, stuck, last_tx, last_ty;
	int wins, deaths;
	uint8_t out;
} bot;
static int title_idle, swallow, tap_held;
static uint8_t tap_btn; /* buttons that took part in the press being timed */
static uint8_t bdist[MAP_MAX_H][MAP_MAX_W];

/* ---------- drawing helpers ---------- */

static void put(int x, int y, int v)
{
	if ((unsigned)x < MD_W && (unsigned)y < MD_H) md_px[x][y] = (uint8_t)v;
}

static void text3(const char *s, int x, int y, int lv)
{
	for (; *s; s++, x += 4)
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 5; j++)
				if (font3x5[*s - ' '][i] & (1 << j)) put(x + i, y + j, lv);
}

static void text3c(const char *s, int y, int lv)
{
	int w = (int)strlen(s) * 4 - 1;
	text3(s, (MD_W - w) / 2, y, lv);
}

static void say(const char *s)
{
	msg = s;
	msg_timer = MD_TICK_HZ;
}

/* ---------- map ---------- */

static door_t *door_at(int tx, int ty)
{
	for (int i = 0; i < n_door; i++)
		if (doors[i].x == tx && doors[i].y == ty) return &doors[i];
	return NULL;
}

static int tile(int tx, int ty)
{
	if (tx < 0 || ty < 0 || tx >= map_w || ty >= map_h) return T_WALL;
	return map[ty][tx];
}

static int solid(int tx, int ty)
{
	int t = tile(tx, ty);
	if (t == T_FLOOR) return 0;
	if (t == T_DOOR || t == T_LOCK) {
		door_t *d = door_at(tx, ty);
		return !d || d->open < DOOR_MAX;
	}
	return 1;
}

static int blocked(fx x, fx y, fx r)
{
	return solid(ffloor(x - r), ffloor(y - r)) || solid(ffloor(x + r), ffloor(y - r)) ||
	       solid(ffloor(x - r), ffloor(y + r)) || solid(ffloor(x + r), ffloor(y + r));
}

static int los(fx x0, fx y0, fx x1, fx y1)
{
	fx dx = x1 - x0, dy = y1 - y0;
	int n = (fabs_(dx) + fabs_(dy)) >> (FP - 2);
	if (n < 1) n = 1;
	for (int i = 1; i < n; i++) {
		fx x = x0 + (fx)((int64_t)dx * i / n);
		fx y = y0 + (fx)((int64_t)dy * i / n);
		if (solid(ffloor(x), ffloor(y))) return 0;
	}
	return 1;
}

static void load_level(int n)
{
	const level_t *L = &levels[n];

	memset(map, T_WALL, sizeof(map));
	memset(mons, 0, sizeof(mons));
	memset(items, 0, sizeof(items));
	memset(shots, 0, sizeof(shots));
	memset(doors, 0, sizeof(doors));
	memset(&in, 0, sizeof(in));
	n_mon = n_item = n_door = 0;
	map_w = L->w;
	map_h = L->h;
	level_no = n;
	level_kills = 0;

	P.hp = saved.hp;
	P.ammo = saved.ammo;
	P.scatter = saved.scatter;
	P.key = P.cool = P.flash = P.hurt = P.walking = 0;

	for (int y = 0; y < map_h; y++) {
		for (int x = 0; x < map_w; x++) {
			char c = L->rows[y][x];
			fx cx = (x << FP) + HALF, cy = (y << FP) + HALF;
			int t = T_FLOOR, mt = -1, it = -1;

			switch (c) {
			case '#': t = T_WALL; break;
			case '%': t = T_WALL2; break;
			case 'D': t = T_DOOR; break;
			case 'L': t = T_LOCK; break;
			case 'X': t = T_EXIT; break;
			case '>': P.x = cx; P.y = cy; P.a = 0; break;
			case 'v': P.x = cx; P.y = cy; P.a = ANGLES / 4; break;
			case '<': P.x = cx; P.y = cy; P.a = ANGLES / 2; break;
			case '^': P.x = cx; P.y = cy; P.a = ANGLES * 3 / 4; break;
			case 'g': mt = M_GRUB; break;
			case 'w': mt = M_WISP; break;
			case 'h': mt = M_HULK; break;
			case '+': it = I_HEALTH; break;
			case 'a': it = I_AMMO; break;
			case 'k': it = I_KEY; break;
			case 'S': it = I_GUN; break;
			default: break;
			}
			map[y][x] = (uint8_t)t;
			if ((t == T_DOOR || t == T_LOCK) && n_door < MAX_DOOR) {
				doors[n_door].x = (uint8_t)x;
				doors[n_door].y = (uint8_t)y;
				doors[n_door].locked = (t == T_LOCK);
				n_door++;
			}
			if (mt >= 0 && n_mon < MAX_MON) {
				mon_t *m = &mons[n_mon++];
				m->x = cx;
				m->y = cy;
				m->type = (uint8_t)mt;
				m->hp = montypes[mt].hp;
				m->state = MS_SLEEP;
			}
			if (it >= 0 && n_item < MAX_ITEM) {
				item_t *i = &items[n_item++];
				i->x = cx;
				i->y = cy;
				i->type = (uint8_t)it;
				i->live = 1;
			}
		}
	}
	level_mons = n_mon;
}

static void start_level(int n)
{
	load_level(n);
	gstate = GS_INTRO;
	gtimer = MD_TICK_HZ * 3 / 2;
}

static void new_game(void)
{
	saved.hp = 100;
	saved.ammo = 20;
	saved.scatter = 0;
	kills = kill_total = 0;
	start_level(0);
}

/* ---------- player ---------- */

static void hurt_player(int dmg)
{
	if (gstate != GS_PLAY) return;
	P.hp -= dmg;
	P.hurt = 5;
	if (P.hp <= 0) {
		P.hp = 0;
		gstate = GS_DEAD;
		gtimer = 0;
	}
}

static void level_done(void)
{
	kills += level_kills;
	kill_total += level_mons;
	gstate = (level_no + 1 >= LEVEL_COUNT) ? GS_WIN : GS_DONE;
	gtimer = 0;
}

static int mon_alive(const mon_t *m)
{
	return m->state != MS_DYING && m->state != MS_DEAD;
}

static int mon_near(fx x, fx y, fx r, const mon_t *skip)
{
	for (int i = 0; i < n_mon; i++) {
		const mon_t *m = &mons[i];
		if (m == skip || !mon_alive(m)) continue;
		if (fabs_(m->x - x) < r && fabs_(m->y - y) < r) return 1;
	}
	return 0;
}

static void move_player(fx dx, fx dy)
{
	fx nx = P.x + dx, ny = P.y + dy;

	/* walking into the exit switch ends the level */
	fx px = P.x + (dx > 0 ? PLAYER_R : -PLAYER_R) + dx;
	fx py = P.y + (dy > 0 ? PLAYER_R : -PLAYER_R) + dy;
	if (tile(ffloor(px), ffloor(P.y)) == T_EXIT || tile(ffloor(P.x), ffloor(py)) == T_EXIT) {
		level_done();
		return;
	}

	if (!blocked(nx, P.y, PLAYER_R) && !mon_near(nx, P.y, F(0.45), NULL)) P.x = nx;
	if (!blocked(P.x, ny, PLAYER_R) && !mon_near(P.x, ny, F(0.45), NULL)) P.y = ny;
}

static void damage_mon(mon_t *m, int dmg)
{
	if (m->hp <= dmg) {
		m->hp = 0;
		m->state = MS_DYING;
		m->timer = 10;
		level_kills++;
	} else {
		m->hp -= (uint8_t)dmg;
		m->state = MS_PAIN;
		m->timer = 5;
	}
}

static void fire_weapon(void)
{
	if (P.cool > 0) return;
	if (P.ammo <= 0) {
		say("EMPTY");
		return;
	}
	int scatter = P.scatter && P.ammo >= 2;
	P.ammo -= scatter ? 2 : 1;
	P.cool = scatter ? 16 : 8;
	P.flash = 3;

	fx c = fcos(P.a), s = fsin(P.a);
	mon_t *best = NULL;
	fx bestd = F(100);

	for (int i = 0; i < n_mon; i++) {
		mon_t *m = &mons[i];
		if (!mon_alive(m)) continue;
		fx dx = m->x - P.x, dy = m->y - P.y;

		/* the noise wakes anything close by */
		if (m->state == MS_SLEEP && fabs_(dx) < F(6) && fabs_(dy) < F(6)) m->state = MS_CHASE;

		fx depth = fxmul(dx, c) + fxmul(dy, s);
		fx lat = fxmul(dy, c) - fxmul(dx, s);
		if (depth < F(0.2) || depth >= bestd) continue;
		fx cone = scatter ? F(0.45) + depth / 5 : F(0.3) + depth / 12;
		if (fabs_(lat) > cone) continue;
		if (!los(P.x, P.y, m->x, m->y)) continue;
		best = m;
		bestd = depth;
	}
	if (best) {
		int dmg = 1;
		if (scatter) dmg = bestd < F(3) ? 4 : bestd < F(6) ? 2 : 1;
		damage_mon(best, dmg);
	}
}

static void read_input(uint8_t b, int *turn, int *fwd, int *fire_now)
{
	int l = b & MD_BTN_L, r = b & MD_BTN_R;

	*turn = *fwd = *fire_now = 0;
	if (l && r) {
		if (in.combo && in.pend > 0) *fire_now = 1;
		in.combo = 1;
		in.pend = 0;
		in.hold = 0;
		*fwd = 1;
	} else if (l || r) {
		if (in.combo) {
			if (++in.pend <= FLICK_MAX) {
				*fwd = 1; /* keep walking while we wait to see if it is a flick */
			} else {
				in.combo = 0;
				in.pend = 0;
				in.hold = TAP_MAX + 1;
			}
		}
		if (!in.combo) {
			in.hold++;
			in.dir = l ? -1 : 1;
			if (in.hold > TURN_DELAY) {
				int rate = 4 + (in.hold - TURN_DELAY);
				if (rate > 16) rate = 16;
				*turn = in.dir * rate;
			}
		}
	} else {
		if (!in.combo && in.hold > 0 && in.hold <= TAP_MAX) *fire_now = 1;
		in.combo = in.pend = in.hold = 0;
	}
}

/* ---------- world update ---------- */

static void update_doors(void)
{
	for (int i = 0; i < n_door; i++) {
		door_t *d = &doors[i];
		fx cx = (d->x << FP) + HALF, cy = (d->y << FP) + HALF;
		int near = fabs_(P.x - cx) < F(1.4) && fabs_(P.y - cy) < F(1.4);

		switch (d->state) {
		case DS_CLOSED:
			if (!near) break;
			if (d->locked && !P.key) {
				if (!msg_timer) say("LOCKED");
				break;
			}
			d->state = DS_OPENING;
			break;
		case DS_OPENING:
			if (++d->open >= DOOR_MAX) {
				d->open = DOOR_MAX;
				d->state = DS_OPEN;
				d->timer = 4 * MD_TICK_HZ;
			}
			break;
		case DS_OPEN:
			if (d->timer > 0) {
				d->timer--;
			} else if (!near && !mon_near(cx, cy, F(0.9), NULL)) {
				d->state = DS_CLOSING;
			}
			break;
		case DS_CLOSING:
			if (near) {
				d->state = DS_OPENING;
			} else if (--d->open == 0) {
				d->state = DS_CLOSED;
			}
			break;
		}
	}
}

static void move_mon(mon_t *m, fx dx, fx dy)
{
	const fx r = F(0.28);
	fx nx = m->x + dx, ny = m->y + dy;

	if (!blocked(nx, m->y, r) && !mon_near(nx, m->y, F(0.5), m)) m->x = nx;
	if (!blocked(m->x, ny, r) && !mon_near(m->x, ny, F(0.5), m)) m->y = ny;
}

static void update_mons(void)
{
	for (int i = 0; i < n_mon; i++) {
		mon_t *m = &mons[i];
		const montype_t *T = &montypes[m->type];
		fx dx = P.x - m->x, dy = P.y - m->y;
		int look = ((tick_no + (uint32_t)i * 3) & 7) == 0;

		switch (m->state) {
		case MS_SLEEP:
			if (look && fabs_(dx) < F(9) && fabs_(dy) < F(9) && los(m->x, m->y, P.x, P.y))
				m->state = MS_CHASE;
			break;
		case MS_PAIN:
			if (--m->timer == 0) m->state = MS_CHASE;
			break;
		case MS_DYING:
			if (--m->timer == 0) m->state = MS_DEAD;
			break;
		case MS_CHASE: {
			fx dist = fdist(dx, dy);
			if (m->cool > 0) m->cool--;
			if (look) m->sees = (uint8_t)los(m->x, m->y, P.x, P.y);
			if (dist < F(0.05)) break;

			fx vx = (fx)((int64_t)dx * T->speed / dist);
			fx vy = (fx)((int64_t)dy * T->speed / dist);

			if (T->ranged) {
				if (dist > F(3.5) || !m->sees) move_mon(m, vx, vy);
				if (m->sees && m->cool == 0 && dist < F(10)) {
					for (int k = 0; k < MAX_SHOT; k++) {
						if (shots[k].live) continue;
						shots[k].live = 1;
						shots[k].x = m->x;
						shots[k].y = m->y;
						shots[k].dx = (fx)((int64_t)dx * (F(5.0) / MD_TICK_HZ) / dist);
						shots[k].dy = (fx)((int64_t)dy * (F(5.0) / MD_TICK_HZ) / dist);
						break;
					}
					m->cool = (uint8_t)(60 + rnd() % 30);
				}
			} else if (dist > F(0.75)) {
				move_mon(m, vx, vy);
			} else if (m->cool == 0) {
				hurt_player(T->dmg);
				m->cool = 30;
			}
			break;
		}
		default:
			break;
		}
	}
}

static void update_shots(void)
{
	for (int k = 0; k < MAX_SHOT; k++) {
		shot_t *s = &shots[k];
		if (!s->live) continue;
		s->x += s->dx;
		s->y += s->dy;
		if (solid(ffloor(s->x), ffloor(s->y))) {
			s->live = 0;
		} else if (fabs_(s->x - P.x) < F(0.35) && fabs_(s->y - P.y) < F(0.35)) {
			s->live = 0;
			hurt_player(montypes[M_WISP].dmg);
		}
	}
}

static void update_items(void)
{
	for (int i = 0; i < n_item; i++) {
		item_t *it = &items[i];
		if (!it->live) continue;
		if (fabs_(it->x - P.x) > F(0.5) || fabs_(it->y - P.y) > F(0.5)) continue;

		switch (it->type) {
		case I_HEALTH:
			if (P.hp >= 100) continue;
			P.hp = P.hp + 25 > 100 ? 100 : P.hp + 25;
			say("HEALTH");
			break;
		case I_AMMO:
			if (P.ammo >= AMMO_MAX) continue;
			P.ammo = P.ammo + 12 > AMMO_MAX ? AMMO_MAX : P.ammo + 12;
			say("AMMO");
			break;
		case I_KEY:
			P.key = 1;
			say("KEY");
			break;
		case I_GUN:
			P.scatter = 1;
			P.ammo = P.ammo + 12 > AMMO_MAX ? AMMO_MAX : P.ammo + 12;
			say("SCATTER");
			break;
		}
		it->live = 0;
	}
}

static void update_play(uint8_t buttons)
{
	int turn, fwd, fire_now;

	read_input(buttons, &turn, &fwd, &fire_now);

	P.a = (P.a + turn) & (ANGLES - 1);
	P.walking = fwd;
	if (fwd) move_player(fxmul(fcos(P.a), PLAYER_SPEED), fxmul(fsin(P.a), PLAYER_SPEED));
	if (gstate != GS_PLAY) return;

	if (P.cool > 0) P.cool--;
	if (P.flash > 0) P.flash--;
	if (P.hurt > 0) P.hurt--;
	if (msg_timer > 0) msg_timer--;
	if (fire_now) fire_weapon();

	/* a trickle of ammo so an empty gun is never a dead end */
	if (P.ammo < 4 && tick_no % (2 * MD_TICK_HZ) == 0) P.ammo++;

	update_doors();
	update_mons();
	update_shots();
	update_items();
}


/* ---------- demo bot ---------- */

static int bot_pass(int x, int y)
{
	int t = tile(x, y);

	if (t == T_FLOOR || t == T_DOOR) return 1;
	return t == T_LOCK && P.key;
}

/* steps from the player's tile to every tile it can walk to (255 = cannot) */
static void bot_flood(void)
{
	static uint16_t q[MAP_MAX_W * MAP_MAX_H];
	static const int8_t d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	int head = 0, tail = 0;
	int px = ffloor(P.x), py = ffloor(P.y);

	memset(bdist, 255, sizeof(bdist));
	bdist[py][px] = 0;
	q[tail++] = (uint16_t)(py * MAP_MAX_W + px);
	while (head < tail) {
		int x = q[head] % MAP_MAX_W, y = q[head] / MAP_MAX_W;
		head++;
		for (int i = 0; i < 4; i++) {
			int nx = x + d[i][0], ny = y + d[i][1];
			if (nx < 0 || ny < 0 || nx >= map_w || ny >= map_h || bdist[ny][nx] != 255) continue;
			if (tile(nx, ny) == T_EXIT) {
				bdist[ny][nx] = (uint8_t)(bdist[y][x] + 1); /* a place to go, not to walk through */
				continue;
			}
			if (!bot_pass(nx, ny)) continue;
			bdist[ny][nx] = (uint8_t)(bdist[y][x] + 1);
			q[tail++] = (uint16_t)(ny * MAP_MAX_W + nx);
		}
	}
}

/* where the bot wants to walk next, as a world position */
static int bot_waypoint(fx *wx, fx *wy)
{
	static const int8_t d[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	const int want[4] = {
		[I_HEALTH] = P.hp <= 50,
		[I_AMMO] = P.ammo < 8,
		[I_KEY] = !P.key,
		[I_GUN] = !P.scatter,
	};
	static const uint8_t order[4] = { I_HEALTH, I_AMMO, I_KEY, I_GUN };
	int gx = -1, gy = -1, best = 255;
	const item_t *goal_item = NULL;

	bot_flood();
	for (int k = 0; k < 4 && !goal_item; k++) {
		if (!want[order[k]]) continue;
		for (int i = 0; i < n_item; i++) {
			const item_t *it = &items[i];
			if (!it->live || it->type != order[k]) continue;
			int dd = bdist[ffloor(it->y)][ffloor(it->x)];
			if (dd < best) {
				best = dd;
				goal_item = it;
				gx = ffloor(it->x);
				gy = ffloor(it->y);
			}
		}
	}
	if (!goal_item) {
		for (int y = 0; y < map_h; y++)
			for (int x = 0; x < map_w; x++)
				if (map[y][x] == T_EXIT && bdist[y][x] < best) {
					best = bdist[y][x];
					gx = x;
					gy = y;
				}
	}
	if (gx < 0) return 0;
	if (best == 0) { /* already standing on the goal's tile */
		*wx = goal_item->x;
		*wy = goal_item->y;
		return 1;
	}
	while (bdist[gy][gx] > 1) { /* walk the route back to its first step */
		int moved = 0;
		for (int i = 0; i < 4 && !moved; i++) {
			int nx = gx + d[i][0], ny = gy + d[i][1];
			if (nx < 0 || ny < 0 || nx >= map_w || ny >= map_h) continue;
			if (bdist[ny][nx] == bdist[gy][gx] - 1 && tile(nx, ny) != T_EXIT) {
				gx = nx;
				gy = ny;
				moved = 1;
			}
		}
		if (!moved) return 0;
	}
	*wx = gx * ONE + HALF;
	*wy = gy * ONE + HALF;
	return 1;
}

static int bot_turn_to(fx tx, fx ty)
{
	int want = (int)lround(atan2((double)(ty - P.y), (double)(tx - P.x)) * (ANGLES / (2.0 * 3.14159265358979323846)));
	int diff = (want - P.a) & (ANGLES - 1);

	return diff > ANGLES / 2 ? diff - ANGLES : diff;
}

static uint8_t bot_play(void)
{
	const uint8_t both = MD_BTN_L | MD_BTN_R;

	if (bot.seq > 0) { /* a tap in progress: let go, press, let go */
		bot.seq--;
		return (bot.seq == 3 || bot.seq == 2) ? MD_BTN_L : 0;
	}

	/* fight whatever is in sight first */
	mon_t *t = NULL;
	fx td = F(8);
	for (int i = 0; i < n_mon; i++) {
		mon_t *m = &mons[i];
		if (!mon_alive(m)) continue;
		fx dd = fdist(m->x - P.x, m->y - P.y);
		if (dd < td && los(P.x, P.y, m->x, m->y)) {
			td = dd;
			t = m;
		}
	}
	if (t && P.ammo > 0) {
		fx c = fcos(P.a), s = fsin(P.a);
		fx dx = t->x - P.x, dy = t->y - P.y;
		fx depth = fxmul(dx, c) + fxmul(dy, s), lat = fxmul(dy, c) - fxmul(dx, s);

		bot.walking = 0;
		if (depth > F(0.2) && fabs_(lat) < (F(0.3) + depth / 12) * 7 / 10) {
			if (P.cool > 0) return 0;
			if (bot.out && bot.out != both && !in.combo && in.hold <= TAP_MAX) return 0; /* that release is the shot */
			bot.seq = 5;
			return 0;
		}
		return bot_turn_to(t->x, t->y) < 0 ? MD_BTN_L : MD_BTN_R;
	}

	fx wx, wy;
	if (!bot_waypoint(&wx, &wy)) return 0;
	int diff = bot_turn_to(wx, wy);
	if (bot.walking) {
		if (abs(diff) > 44) bot.walking = 0;
	} else if (abs(diff) <= 14) {
		bot.walking = 1;
	}
	if (bot.walking) return both;
	return diff < 0 ? MD_BTN_L : MD_BTN_R;
}

static void demo_start(void)
{
	bot.seq = bot.walking = bot.stuck = 0;
	bot.last_tx = bot.last_ty = -1;
	bot.out = 0;
	bot.on = 1;
	new_game();
}

static void demo_end(void)
{
	bot.on = 0;
	title_idle = 0;
	gstate = GS_TITLE;
}

static uint8_t bot_buttons(void)
{
	uint8_t out = 0;

	switch (gstate) {
	case GS_PLAY: {
		int tx = ffloor(P.x), ty = ffloor(P.y);
		if (tx != bot.last_tx || ty != bot.last_ty) {
			bot.last_tx = tx;
			bot.last_ty = ty;
			bot.stuck = 0;
		} else if (++bot.stuck > 30 * MD_TICK_HZ) {
			demo_end(); /* going nowhere: start over */
			break;
		}
		if (!msg_timer && tick_no % (8 * MD_TICK_HZ) == 0) say("DEMO");
		out = bot_play();
		break;
	}
	case GS_DEAD:
	case GS_DONE:
	case GS_WIN:
		/* read the screen for a moment, then tap to go on */
		out = (gtimer % (3 * MD_TICK_HZ) >= 3 * MD_TICK_HZ - 3) ? MD_BTN_L : 0;
		break;
	default:
		break;
	}
	bot.out = out;
	return out;
}

void md_demo_loop(int on)
{
	bot.loop = on;
}

/* ---------- 3D view ---------- */

static void vput(int vx, int y, int lv)
{
	if ((unsigned)vx < VW) put(VX0 + vx, y, lv);
}

static void render_walls(void)
{
	fx dirx = fcos(P.a), diry = fsin(P.a);
	fx plx = -diry, ply = dirx; /* 90 degree field of view */
	const fx BIG = 1 << 28;

	for (int c = 0; c < VW; c++) {
		fx camx = ((2 * c + 1 - VW) * ONE) / VW;
		fx rdx = dirx + fxmul(plx, camx), rdy = diry + fxmul(ply, camx);
		int mx = ffloor(P.x), my = ffloor(P.y);
		fx ddx = fabs_(rdx) < 64 ? BIG : fabs_(fxdiv(ONE, rdx));
		fx ddy = fabs_(rdy) < 64 ? BIG : fabs_(fxdiv(ONE, rdy));
		int stepx = rdx < 0 ? -1 : 1, stepy = rdy < 0 ? -1 : 1;
		fx sdx = fxmul(rdx < 0 ? P.x - mx * ONE : (mx + 1) * ONE - P.x, ddx);
		fx sdy = fxmul(rdy < 0 ? P.y - my * ONE : (my + 1) * ONE - P.y, ddy);
		int side = 0, t = T_WALL, open = 0;

		for (int n = 0; n < 64; n++) {
			if (sdx < sdy) {
				sdx += ddx;
				mx += stepx;
				side = 0;
			} else {
				sdy += ddy;
				my += stepy;
				side = 1;
			}
			t = tile(mx, my);
			if (t == T_FLOOR) continue;
			if (t == T_DOOR || t == T_LOCK) {
				door_t *d = door_at(mx, my);
				open = d ? d->open : 0;
				if (open >= DOOR_MAX) continue;
			}
			break;
		}

		fx perp = side == 0 ? sdx - ddx : sdy - ddy;
		if (perp < F(0.05)) perp = F(0.05);
		zbuf[c] = perp;

		fx u = (side == 0 ? P.y + fxmul(perp, rdy) : P.x + fxmul(perp, rdx)) & (ONE - 1);
		fx hh = fxdiv(WALLH, perp);
		fx top = CYF - hh, bot = CYF + hh;
		int door = (t == T_DOOR || t == T_LOCK);

		if (door) bot = top + (fx)((int64_t)(bot - top) * (DOOR_MAX - open) / DOOR_MAX);

		int y0 = fceil(top - HALF), y1 = ffloor(bot - HALF);
		if (y1 < y0) {
			if (door && open) continue;
			y0 = y1 = MD_H / 2;
		}
		if (y0 < 0) y0 = 0;
		if (y1 > MD_H - 1) y1 = MD_H - 1;

		int lv = perp < F(2.2) ? 3 : perp < F(5) ? 2 : 1;
		if (side == 1 && lv > 1) lv--;

		for (int y = y0; y <= y1; y++) {
			int p = lv;

			switch (t) {
			case T_WALL:
				if (u < ONE / 10 && perp < F(3) && p > 1) p--;
				break;
			case T_WALL2:
				if (((u * 6) >> FP) & 1 && perp < F(5)) p = p > 1 ? p - 1 : 1;
				break;
			case T_DOOR:
				p = ((u * 4) >> FP) & 1 ? 3 : 1;
				break;
			case T_LOCK:
				p = (y & 1) ? 3 : 1;
				break;
			case T_EXIT:
				p = (((c + y) & 1) ^ ((tick_no >> 3) & 1)) ? 3 : 1;
				break;
			}
			vput(c, y, p);
		}
	}
}

/* mode: 0 normal, 1 hit flash, 2 pulsing pickup */
static void draw_sprite(const char *const *spr, fx xc, fx top, fx w, fx h, fx depth, int mode)
{
	fx left = xc - w / 2;
	int x0 = fceil(left - HALF), x1 = ffloor(left + w - HALF);
	int y0 = fceil(top - HALF), y1 = ffloor(top + h - HALF);

	if (x1 < x0) x0 = x1 = ffloor(xc);
	if (y1 < y0) y0 = y1 = ffloor(top + h / 2);
	int small = (x1 - x0 + 1) < 5;

	for (int sx = x0; sx <= x1; sx++) {
		if (sx < 0 || sx >= VW || depth >= zbuf[sx]) continue;
		int u = (int)((((int64_t)sx * ONE + HALF - left) * 8) / (w > 0 ? w : 1));
		if (u < 0) u = 0;
		if (u > 7) u = 7;
		for (int sy = y0; sy <= y1; sy++) {
			if (sy < 0 || sy >= MD_H) continue;
			int v = (int)((((int64_t)sy * ONE + HALF - top) * 8) / (h > 0 ? h : 1));
			if (v < 0) v = 0;
			if (v > 7) v = 7;
			char ch = spr[v][u];
			int p;

			if (ch == ' ') continue;
			if (small) p = 3;
			else p = ch == '#' ? 3 : ch == '+' ? 2 : 0;
			if (mode == 1) p = 3 - p;
			if (mode == 2 && p && (tick_no & 8)) p = 2;
			vput(sx, sy, p);
		}
	}
}

typedef struct {
	fx depth;
	uint8_t kind, idx;
} drawn_t;

static void render_things(void)
{
	static drawn_t list[MAX_MON + MAX_ITEM + MAX_SHOT];
	int n = 0;
	fx c = fcos(P.a), s = fsin(P.a);

	for (int i = 0; i < n_mon; i++)
		if (mons[i].state != MS_DEAD) list[n++] = (drawn_t){ 0, 0, (uint8_t)i };
	for (int i = 0; i < n_item; i++)
		if (items[i].live) list[n++] = (drawn_t){ 0, 1, (uint8_t)i };
	for (int i = 0; i < MAX_SHOT; i++)
		if (shots[i].live) list[n++] = (drawn_t){ 0, 2, (uint8_t)i };

	for (int i = 0; i < n; i++) {
		fx x, y;
		if (list[i].kind == 0) { x = mons[list[i].idx].x; y = mons[list[i].idx].y; }
		else if (list[i].kind == 1) { x = items[list[i].idx].x; y = items[list[i].idx].y; }
		else { x = shots[list[i].idx].x; y = shots[list[i].idx].y; }
		list[i].depth = fxmul(x - P.x, c) + fxmul(y - P.y, s);
	}
	for (int i = 1; i < n; i++) { /* far to near */
		drawn_t k = list[i];
		int j = i - 1;
		for (; j >= 0 && list[j].depth < k.depth; j--) list[j + 1] = list[j];
		list[j + 1] = k;
	}

	for (int i = 0; i < n; i++) {
		fx depth = list[i].depth, x, y, w, h, zoff;
		const char *const *spr;
		int mode = 0, floating = 0;

		if (depth < F(0.15)) continue;
		if (list[i].kind == 0) {
			const mon_t *m = &mons[list[i].idx];
			const montype_t *T = &montypes[m->type];
			x = m->x; y = m->y; w = T->w; h = T->h;
			spr = T->spr[(m->state == MS_CHASE && (tick_no & 8)) ? 1 : 0];
			floating = m->type == M_WISP;
			if (m->state == MS_PAIN) mode = 1;
			if (m->state == MS_DYING) {
				h = h * m->timer / 10;
				floating = 0;
				mode = 1;
			}
		} else if (list[i].kind == 1) {
			static const char *const *const ispr[] = { spr_health, spr_ammo, spr_key, spr_gun };
			x = items[list[i].idx].x; y = items[list[i].idx].y;
			w = h = F(0.4);
			spr = ispr[items[list[i].idx].type];
			mode = 2;
		} else {
			x = shots[list[i].idx].x; y = shots[list[i].idx].y;
			w = h = F(0.3);
			spr = spr_bolt;
			floating = 1;
		}

		fx lat = fxmul(y - P.y, c) - fxmul(x - P.x, s);
		fx ppu = fxdiv(F(VW / 2), depth); /* LEDs per world unit at this depth */
		fx xc = F(VW / 2) + fxmul(lat, ppu);
		fx pw = fxmul(w, ppu), ph = fxmul(h, 2 * fxdiv(WALLH, depth));
		if (pw > F(200) || ph > F(200)) continue;

		zoff = floating ? CYF - ph / 2 : CYF + fxdiv(WALLH, depth) - ph;
		draw_sprite(spr, xc, zoff, pw, ph, depth, mode);
	}
}

static void render_gun(void)
{
	static const char *const blaster[] = { " .##. ", ".####.", ".####." };
	static const char *const blaster_f[] = { "# ## #", " #### " };
	static const char *const scatter[] = { " .#..#. ", ".##..##.", ".######." };
	static const char *const scatter_f[] = { "#.#..#.#", " ##..## " };
	const char *const *g = P.scatter ? scatter : blaster;
	const char *const *f = P.scatter ? scatter_f : blaster_f;
	int w = P.scatter ? 8 : 6;
	int x0 = MD_W / 2 - w / 2;
	int bob = (P.walking && (tick_no & 4)) ? 1 : 0;

	if (P.cool > (P.scatter ? 10 : 5)) bob = 1; /* recoil */

	for (int r = 0; r < 3; r++)
		for (int i = 0; i < w; i++)
			if (g[r][i] != ' ') put(x0 + i, 8 + r + bob, g[r][i] == '#' ? 3 : 0);
	if (P.flash > 0)
		for (int r = 0; r < 2; r++)
			for (int i = 0; i < w; i++)
				if (f[r][i] != ' ') put(x0 + i, 6 + r + bob, f[r][i] == '#' ? 3 : 0);
}

static void render_hud(void)
{
	int hp_rows = (P.hp * MD_H + 99) / 100;
	int am_rows = (P.ammo * MD_H + AMMO_MAX - 1) / AMMO_MAX;
	int low = P.hp <= 25 && (tick_no & 8);

	for (int y = 0; y < MD_H; y++) {
		put(0, y, (MD_H - y <= hp_rows && !low) ? 3 : 0);
		put(1, y, P.hurt ? 3 : 0);
		put(MD_W - 2, y, P.hurt ? 3 : 0);
		put(MD_W - 1, y, MD_H - y <= am_rows ? 2 : 0);
	}
	if (P.key) put(MD_W - 2, 0, 3);

	if (msg_timer > 0 && msg) {
		int w = (int)strlen(msg) * 4 - 1, x0 = (MD_W - w) / 2;
		for (int x = x0 - 1; x <= x0 + w; x++)
			for (int y = 0; y < 6; y++) put(x, y, 0);
		text3(msg, x0, 0, 3);
	}
}

static void render_play(void)
{
	memset(md_px, 0, sizeof(md_px));
	render_walls();
	render_things();
	render_gun();
	render_hud();
}

/* ---------- screens ---------- */

static void num2(char *dst, int v)
{
	dst[0] = (char)('0' + (v / 10) % 10);
	dst[1] = (char)('0' + v % 10);
}

static int pw_charging, pw_percent = -1, pw_plugged;

void md_set_power(int charging, int percent)
{
	charging = charging != 0;
	if (charging && !pw_charging) pw_plugged = 1; /* the cable was just connected */
	pw_charging = charging;
	pw_percent = percent > 100 ? 100 : percent;
}

/* ---------- menu ---------- */

enum { MI_RESUME, MI_QUIT, MI_PLAY, MI_DEMO, MI_BATT, MI_FLASH, MI_OFF };
static const char *const mi_label[] = { "RESUME", "QUIT", "PLAY", "DEMO", "BATTERY", "USB FLASH", "POWER OFF" };
static const uint8_t menu_main[] = { MI_PLAY, MI_DEMO, MI_BATT, MI_FLASH, MI_OFF };
static const uint8_t menu_pause[] = { MI_RESUME, MI_QUIT, MI_DEMO, MI_BATT, MI_FLASH, MI_OFF };

/* menu_resume is the state a paused game goes back to, or -1 without one */
static int menu_sel, menu_resume = -1, menu_idle, menu_hold, menu_hint, pause_hold, batt_ticks;
/* set by DEMO in the menu: the demo was asked for, so it repeats and the
 * badge stays on until somebody presses a button */
static int demo_keep;

static void menu_open(int resume)
{
	menu_resume = resume;
	menu_sel = menu_idle = menu_hold = menu_hint = 0;
	gstate = GS_MENU;
}

static void batt_open(void)
{
	batt_ticks = 0;
	gstate = GS_BATT;
}

/* small battery in the top right corner: four cells under a one-LED cap */
static void render_battery(void)
{
	int cells;

	if (!pw_charging && pw_percent < 0) return;
	if (pw_charging)
		cells = (int)(tick_no / 8) % 5; /* fills up over and over */
	else
		cells = (pw_percent + 12) / 25;
	put(MD_W - 2, 0, 1);
	for (int r = 0; r < 4; r++)
		for (int x = MD_W - 3; x < MD_W; x++) put(x, 4 - r, r < cells ? 3 : 1);
	/* nearly empty and not charging: the last cell blinks */
	if (!pw_charging && cells == 0 && (tick_no / 15) % 2)
		for (int x = MD_W - 3; x < MD_W; x++) put(x, 4, 3);
}

static void render_title(void)
{
	if ((tick_no & 1) == 0) {
		for (int x = 0; x < MD_W; x++) {
			fire[x][4] = (uint8_t)(3 + rnd() % 6);
			for (int r = 0; r < 4; r++) {
				int src = x + (int)(rnd() % 3) - 1;
				if (src < 0) src = 0;
				if (src >= MD_W) src = MD_W - 1;
				int v = fire[src][r + 1] - (int)(rnd() % 3) - 1;
				fire[x][r] = (uint8_t)(v < 0 ? 0 : v);
			}
		}
	}
	memset(md_px, 0, sizeof(md_px));
	for (int x = 0; x < MD_W; x++)
		for (int r = 0; r < 5; r++) {
			int v = fire[x][r];
			put(x, 6 + r, v >= 6 ? 3 : v >= 4 ? 2 : v >= 2 ? 1 : 0);
		}
	for (int dx = -1; dx <= 1; dx++) /* dark halo so the name stays readable */
		for (int dy = -1; dy <= 1; dy++) text3("MAGICDOOM", 4 + dx, dy, 0);
	text3("MAGICDOOM", 4, 0, 3);

	render_battery();

	/* progress bar while a button is held for power-off / flashing mode */
	int hold = hold_l > hold_r ? hold_l : hold_r;
	if (hold > MD_TICK_HZ / 2)
		for (int x = 0; x < hold * MD_W / HOLD_TICKS; x++) put(hold_l ? x : MD_W - 1 - x, 10, 3);
}

static void render_menu(const uint8_t *items, int n)
{
	memset(md_px, 0, sizeof(md_px));
	if (menu_hint)
		text3c("HOLD RIGHT", 1, 2);
	else
		text3c(mi_label[items[menu_sel]], 1, 3);
	/* one dot per entry along the bottom, the current one bright */
	for (int i = 0; i < n; i++) {
		int x = MD_W / 2 - (n * 3 - 2) / 2 + i * 3;
		put(x, 9, i == menu_sel ? 3 : 1);
		if (i == menu_sel) put(x, 8, 3);
	}
	if (menu_hold > MENU_HOLD_TICKS / 4)
		for (int x = 0; x < menu_hold * MD_W / MENU_HOLD_TICKS; x++) put(MD_W - 1 - x, 10, 3);
}

/* full-screen battery: four big cells and the charge in percent */
static void render_batt(void)
{
	char txt[5] = "--";
	int cells = pw_charging ? (int)(tick_no / 8) % 5 : (pw_percent + 12) / 25;

	memset(md_px, 0, sizeof(md_px));
	for (int x = 3; x <= 21; x++) {
		put(x, 2, 2);
		put(x, 8, 2);
	}
	for (int y = 2; y <= 8; y++) {
		put(3, y, 2);
		put(21, y, 2);
	}
	for (int y = 4; y <= 6; y++) put(22, y, 2);
	for (int c = 0; c < cells; c++)
		for (int x = 5 + c * 4; x < 8 + c * 4; x++)
			for (int y = 4; y <= 6; y++) put(x, y, 3);
	if (pw_percent >= 0) {
		int p = pw_percent, i = 0;
		if (p >= 100) txt[i++] = '1';
		if (p >= 10) txt[i++] = (char)('0' + p / 10 % 10);
		txt[i++] = (char)('0' + p % 10);
		txt[i++] = '%';
		txt[i] = 0;
	}
	text3(txt, 26, 3, 3);
}

static void render_stats(const char *head)
{
	char line[] = "KILLS 00/00";
	int k = gstate == GS_WIN ? kills : level_kills;
	int t = gstate == GS_WIN ? kill_total : level_mons;

	memset(md_px, 0, sizeof(md_px));
	num2(line + 6, k);
	num2(line + 9, t);
	text3c(head, 0, 3);
	text3c(line, 6, 2);
}

/* a tap is a press shorter than a second, reported when it is released */
static int tapped(uint8_t buttons)
{
	int was = tap_held;

	if (!was) tap_btn = 0;
	tap_btn |= buttons;
	tap_held = buttons ? tap_held + 1 : 0;
	return !buttons && was > 0 && was < MD_TICK_HZ;
}

void md_tick(uint8_t buttons)
{
	static uint8_t last;
	int real = buttons;

	tick_no++;
	if (buttons != last) rng_state ^= tick_no * 2654435761u; /* human timing is our entropy */
	if (!rng_state) rng_state = 1;
	last = buttons;

	if (real) demo_keep = 0;
	idle_ticks = real || pw_charging || demo_keep ? 0 : idle_ticks + 1;
	if (idle_ticks > IDLE_OFF_TICKS && !bot.loop) {
		idle_ticks = 0;
		request = MD_REQ_POWEROFF;
	}

	if (bot.on) {
		if (real) { /* any button takes the badge back from the demo */
			demo_end();
			swallow = 1;
		} else {
			int was = gstate;
			buttons = bot_buttons();
			if (was == GS_DEAD && gstate == GS_DEAD && buttons) bot.deaths++;
		}
	}
	if (swallow) { /* ignore that press until it is let go */
		if (!real) swallow = 0;
		buttons = 0;
		tap_held = 0;
	}
	int tap = tapped(buttons);

	/* the cable was just connected: show the charging screen, but never
	 * in the middle of somebody's game */
	if (pw_plugged) {
		pw_plugged = 0;
		if (bot.on || gstate == GS_TITLE || gstate == GS_MENU) {
			if (bot.on || gstate == GS_TITLE) menu_resume = -1;
			bot.on = 0;
			batt_open();
		}
	}

	/* in a game, holding one button for three seconds opens the menu */
	if (gstate >= GS_INTRO && gstate <= GS_WIN && !bot.on &&
	    (buttons == MD_BTN_L || buttons == MD_BTN_R)) {
		if (++pause_hold >= HOLD_TICKS) {
			pause_hold = 0;
			swallow = 1;
			menu_open(gstate);
		}
	} else {
		pause_hold = 0;
	}

	switch (gstate) {
	case GS_TITLE:
		hold_l = buttons == MD_BTN_L ? hold_l + 1 : 0;
		hold_r = buttons == MD_BTN_R ? hold_r + 1 : 0;
		render_title();
		if (hold_l >= HOLD_TICKS) {
			hold_l = 0;
			request = MD_REQ_POWEROFF;
		} else if (hold_r >= HOLD_TICKS) {
			hold_r = 0;
			request = MD_REQ_FLASH;
		} else if (tap) {
			menu_open(-1);
		} else if (buttons) {
			title_idle = 0;
		} else if (++title_idle >= (bot.loop || demo_keep ? 3 * MD_TICK_HZ : DEMO_AFTER_TICKS)) {
			demo_start();
		}
		break;

	case GS_INTRO:
		memset(md_px, 0, sizeof(md_px));
		text3c(levels[level_no].name, 3, 3);
		if (--gtimer <= 0 && !buttons) gstate = GS_PLAY;
		break;

	case GS_PLAY:
		update_play(buttons);
		render_play();
		if (pause_hold > HOLD_TICKS / 2) /* the menu is about to open */
			for (int x = 0; x < pause_hold * MD_W / HOLD_TICKS; x++)
				put(buttons == MD_BTN_L ? x : MD_W - 1 - x, 10, 3);
		break;

	case GS_MENU: {
		const uint8_t *items = menu_resume >= 0 ? menu_pause : menu_main;
		int n = menu_resume >= 0 ? (int)sizeof(menu_pause) : (int)sizeof(menu_main);
		int item = items[menu_sel];

		if (menu_hint) menu_hint--;
		menu_idle = buttons || tap ? 0 : menu_idle + 1;
		/* USB flashing needs the right button still held when the chip resets */
		menu_hold = item == MI_FLASH && buttons == MD_BTN_R ? menu_hold + 1 : 0;
		if (menu_hold >= MENU_HOLD_TICKS) {
			menu_hold = 0;
			swallow = 1;
			request = MD_REQ_FLASH;
		} else if (tap && tap_btn == MD_BTN_L) { /* left: next entry */
			menu_sel = (menu_sel + 1) % n;
			menu_hint = 0;
		} else if (tap) { /* right: choose it */
			switch (item) {
			case MI_RESUME: gstate = menu_resume; break;
			case MI_QUIT: demo_end(); break;
			case MI_PLAY: new_game(); break;
			case MI_DEMO:
				demo_keep = 1;
				demo_start();
				break;
			case MI_BATT: batt_open(); break;
			case MI_FLASH: menu_hint = 2 * MD_TICK_HZ; break;
			case MI_OFF: request = MD_REQ_POWEROFF; break;
			}
		} else if (menu_resume < 0 && menu_idle >= MENU_IDLE_TICKS) {
			demo_end(); /* back to the title, which starts the demo */
		}
		if (gstate == GS_MENU) render_menu(items, n);
		break;
	}

	case GS_BATT:
		render_batt();
		/* stays up while charging, except on a demo badge */
		batt_ticks = buttons || (pw_charging && !bot.loop) ? 0 : batt_ticks + 1;
		if (tap)
			menu_open(menu_resume);
		else if (menu_resume < 0 && batt_ticks >= MENU_IDLE_TICKS)
			demo_end();
		break;

	case GS_DEAD:
		gtimer++;
		render_play();
		for (int y = 0; y < MD_H && y < gtimer / 2; y++) /* the view drains away */
			for (int x = 0; x < MD_W; x++) put(x, y, ((x + y) & 1) ? 1 : 0);
		if (gtimer > 2 * MD_H) {
			for (int x = 13; x < 31; x++)
				for (int y = 2; y < 9; y++) put(x, y, 0);
			text3c("DEAD", 3, 3);
			if (tap) start_level(level_no);
		}
		break;

	case GS_DONE:
		gtimer++;
		render_stats("CLEAR");
		if (tap && gtimer > MD_TICK_HZ) {
			saved.hp = P.hp < 50 ? 50 : P.hp;
			saved.ammo = P.ammo < 12 ? 12 : P.ammo;
			saved.scatter = P.scatter;
			start_level(level_no + 1);
		}
		break;

	case GS_WIN:
		gtimer++;
		render_stats("YOU WIN");
		if (tap && gtimer > MD_TICK_HZ) {
			if (bot.on) bot.wins++;
			demo_end();
		}
		break;
	}
}

#ifdef MAGICDOOM_TEST
/* hooks for sim_test only */
void md_dbg_place(int level, int x10, int y10, int angle)
{
	if (level >= 0) {
		saved.hp = 100;
		saved.ammo = 20;
		saved.scatter = 0;
		load_level(level);
	}
	gstate = GS_PLAY;
	P.x = F(1) / 10 * x10;
	P.y = F(1) / 10 * y10;
	P.a = angle;
}
int md_dbg_get(int what)
{
	switch (what) {
	case 0: return gstate;
	case 1: return level_no;
	case 2: return P.hp;
	case 3: return level_kills;
	case 4: return P.key;
	case 5: return P.x / (ONE / 10);
	case 6: return P.y / (ONE / 10);
	case 7: return P.ammo;
	case 8: return P.scatter;
	case 9: return bot.wins;
	case 10: return bot.deaths;
	case 11: return bot.on;
	case 12: return idle_ticks;
	}
	return -1;
}
#endif

int md_request(void)
{
	int r = request;
	request = MD_REQ_NONE;
	return r;
}

void md_init(uint32_t seed)
{
	for (int i = 0; i < ANGLES; i++)
		sintab[i] = (int16_t)lround(sin(i * (2.0 * 3.14159265358979323846 / ANGLES)) * 16384.0);
	rng_state = seed ? seed : 0x1234567;
	tick_no = 0;
	idle_ticks = hold_l = hold_r = 0;
	request = MD_REQ_NONE;
	msg_timer = 0;
	title_idle = swallow = tap_held = 0;
	menu_resume = -1;
	pause_hold = pw_plugged = demo_keep = 0;
	bot.on = 0;
	memset(fire, 0, sizeof(fire));
	memset(md_px, 0, sizeof(md_px));
	gstate = GS_TITLE;
}
