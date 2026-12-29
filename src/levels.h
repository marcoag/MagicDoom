/* SPDX-License-Identifier: Apache-2.0 */
/*
 * MagicDoom level maps.
 *
 *   #  wall            %  ribbed wall       .  floor
 *   D  door            L  locked door (needs the key)
 *   X  exit switch     > v < ^  player start and facing
 *   g  grub (melee)    w  wisp (shoots)     h  hulk (tough melee)
 *   +  health          a  ammo              k  key
 *   S  scatter gun
 */
#ifndef MAGICDOOM_LEVELS_H
#define MAGICDOOM_LEVELS_H

#define MAP_MAX_W 24
#define MAP_MAX_H 16

typedef struct {
	const char *name;
	int w, h;
	const char *const *rows;
} level_t;

static const char *const level1_rows[] = {
	"####################",
	"#>...#.....#.......#",
	"#....D..g..D...g...#",
	"#....#.....#.......#",
	"###D####.#####.#####",
	"#......#.#...#.#a..#",
	"#.a....#.#.+.#.D...#",
	"#......#.#...#.#..g#",
	"#..g...#.##D##.#...#",
	"#......#.......#...X",
	"#......#.......#####",
	"####################",
};

static const char *const level2_rows[] = {
	"######################",
	"#>..#......%.....#...#",
	"#...D......%..w..L..X#",
	"#...#..g...%.....#...#",
	"#.###......%%%D%%#####",
	"#.#.....a..%.....#k..#",
	"#.#%%%D%%%%%..g..#...#",
	"#.#.....#S.%.....D.w.#",
	"#.#..g..#..D.....#...#",
	"#.#.....#..%%%%%%#####",
	"#.####D##..........a.#",
	"#.........+..g.......#",
	"#....................#",
	"######################",
};

static const char *const level3_rows[] = {
	"########################",
	"#>....#........#.......#",
	"#.....D...g....D...h...#",
	"#.....#........#.......#",
	"##D####%%%%.%%%###D#####",
	"#....#.....a.....#.....#",
	"#.g..#..%%...%%..#..w..#",
	"#....D..%%.h.%%..D.....#",
	"#....#...........#...k.#",
	"#a...#..%%...%%..#######",
	"######..%%.+.%%..L....X#",
	"#S...D...........#######",
	"#....#....g...g..#.a.+.#",
	"#..w.#...........D.....#",
	"#....#...........#.....#",
	"########################",
};

static const level_t levels[] = {
	{ "LEVEL 1", 20, 12, level1_rows },
	{ "LEVEL 2", 22, 14, level2_rows },
	{ "LEVEL 3", 24, 16, level3_rows },
};

#define LEVEL_COUNT ((int)(sizeof(levels) / sizeof(levels[0])))

#endif
