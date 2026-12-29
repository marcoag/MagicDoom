/* SPDX-License-Identifier: Apache-2.0 */
/*
 * MagicDoom sprites, 8x8.
 *   ' ' see-through   '.' black (outline)   '+' medium   '#' bright
 */
#ifndef MAGICDOOM_SPRITES_H
#define MAGICDOOM_SPRITES_H

typedef const char *const sprite_t[8];

static sprite_t spr_grub_a = {
	"  ....  ",
	" .####. ",
	".#.##.#.",
	".######.",
	".#....#.",
	" .####. ",
	" .#..#. ",
	" ..  .. ",
};
static sprite_t spr_grub_b = {
	"  ....  ",
	" .####. ",
	".#.##.#.",
	".######.",
	".#....#.",
	" .####. ",
	".#.  .#.",
	"..    ..",
};

static sprite_t spr_wisp_a = {
	"   ..   ",
	"  .##.  ",
	" .#++#. ",
	".#+..+#.",
	".#+..+#.",
	" .#++#. ",
	"  .##.  ",
	"   ..   ",
};
static sprite_t spr_wisp_b = {
	"   ..   ",
	"  .++.  ",
	" .+##+. ",
	".+#..#+.",
	".+#..#+.",
	" .+##+. ",
	"  .++.  ",
	"   ..   ",
};

static sprite_t spr_hulk_a = {
	".#.  .#.",
	".##..##.",
	".######.",
	".#.##.#.",
	".######.",
	"..####..",
	" .#..#. ",
	" .#..#. ",
};
static sprite_t spr_hulk_b = {
	".#.  .#.",
	".##..##.",
	".######.",
	".#.##.#.",
	".######.",
	"..####..",
	".#.  .#.",
	".#.  .#.",
};

static sprite_t spr_health = {
	"        ",
	"  ....  ",
	" ..##.. ",
	" .####. ",
	" .####. ",
	" ..##.. ",
	"  ....  ",
	"        ",
};
static sprite_t spr_ammo = {
	"        ",
	"        ",
	" ...... ",
	" .####. ",
	" .#..#. ",
	" .####. ",
	" ...... ",
	"        ",
};
static sprite_t spr_key = {
	"  ...   ",
	" .###.  ",
	" .#.#.  ",
	" .###.  ",
	"  .#.   ",
	"  .##.  ",
	"  .#.   ",
	"  .##.  ",
};
static sprite_t spr_gun = {
	"        ",
	"        ",
	"........",
	".######.",
	".##.....",
	".#.     ",
	"...     ",
	"        ",
};
static sprite_t spr_bolt = {
	"        ",
	"  ....  ",
	" .####. ",
	" .####. ",
	" .####. ",
	" .####. ",
	"  ....  ",
	"        ",
};

#endif
