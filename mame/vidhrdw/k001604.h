// license:BSD-3-Clause
// copyright-holders:David Haywood
#ifndef _K001604_H
#define _K001604_H

#include "driver.h"

#define K001604_MAX_CHIPS 2

/* number of palette entries used by a chip, from its palette_base */
#define K001604_PENS 0x2000

/* layer ready to be drawn */
typedef struct {
	const mame_bitmap* pixmap;
	int front;
	int min_x, min_y;
	INT32 startx, starty, incxx, incxy, incyx, incyy;
	UINT32 sub_x, sub_y, sub_xmask, sub_ymask;
} k001604_layer;

/* palette_base is the first palette entry used by the chip */
int k001604_start(int chip, int palette_base);
/* position of the visible area in the screen timing, by default the visible area origin */
void k001604_set_layer_offset(int chip, int x, int y);
void k001604_draw_back_layer(int chip, mame_bitmap* bitmap, const rectangle* cliprect);
void k001604_draw_front_layer(int chip, mame_bitmap* bitmap, const rectangle* cliprect);
/* get a layer, updating its pixmap; return 0 if it is disabled */
int k001604_get_layer(int chip, int front, k001604_layer* layer);
/* draw some rows of a layer, first_y is the first row of the whole image; it does not read the state of the chip */
void k001604_draw_layer(const k001604_layer* layer, const pen_t* clut, mame_bitmap* bitmap, const rectangle* cliprect, int first_y);

READ32_HANDLER(k001604_0_tile_r);
WRITE32_HANDLER(k001604_0_tile_w);
READ32_HANDLER(k001604_0_char_r);
WRITE32_HANDLER(k001604_0_char_w);
READ32_HANDLER(k001604_0_reg_r);
WRITE32_HANDLER(k001604_0_reg_w);

READ32_HANDLER(k001604_1_tile_r);
WRITE32_HANDLER(k001604_1_tile_w);
READ32_HANDLER(k001604_1_char_r);
WRITE32_HANDLER(k001604_1_char_w);
READ32_HANDLER(k001604_1_reg_r);
WRITE32_HANDLER(k001604_1_reg_w);

#endif

