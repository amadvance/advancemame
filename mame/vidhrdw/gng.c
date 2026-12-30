// license:BSD-3-Clause
// copyright-holders:Pierpaolo Prazzoli
/*
 * Functions to emulate the video hardware of the machine.
 */

#include "driver.h"

unsigned char* gng_fgvideoram;
unsigned char* gng_bgvideoram;

static tilemap* bg_tilemap, * fg_tilemap;

/* state of the functions */
static unsigned char gng_bgscrollx_scrollx[2];
static unsigned char gng_bgscrolly_scrolly[2];

static void get_fg_tile_info(int tile_index)
{
	unsigned char attr = gng_fgvideoram[tile_index + 0x400];
	SET_TILE_INFO(
		0,
		gng_fgvideoram[tile_index] + ((attr & 0xc0) << 2),
		attr & 0x0f,
		TILE_FLIPYX((attr & 0x30) >> 4));
}

static void get_bg_tile_info(int tile_index)
{
	unsigned char attr = gng_bgvideoram[tile_index + 0x400];
	SET_TILE_INFO(
		1,
		gng_bgvideoram[tile_index] + ((attr & 0xc0) << 2),
		attr & 0x07,
		TILE_FLIPYX((attr & 0x30) >> 4) | TILE_SPLIT((attr & 0x08) >> 3));
}

/**
 * Start the video hardware emulation.
 */
VIDEO_START(gng)
{
	fg_tilemap = tilemap_create(get_fg_tile_info, tilemap_scan_rows, TILEMAP_TRANSPARENT, 8, 8, 32, 32);
	bg_tilemap = tilemap_create(get_bg_tile_info, tilemap_scan_cols, TILEMAP_SPLIT, 16, 16, 32, 32);

	if (!fg_tilemap || !bg_tilemap)
		return 1;

	tilemap_set_transparent_pen(fg_tilemap, 3);

	tilemap_set_transmask(bg_tilemap, 0, 0xff, 0x00); /* split type 0 is totally transparent in front half */
	tilemap_set_transmask(bg_tilemap, 1, 0x41, 0xbe); /* split type 1 has pens 0 and 6 transparent in front half */

	state_save_register_global_array(gng_bgscrollx_scrollx);
	state_save_register_global_array(gng_bgscrolly_scrolly);

	return 0;
}

WRITE8_HANDLER(gng_fgvideoram_w)
{
	gng_fgvideoram[offset] = data;
	tilemap_mark_tile_dirty(fg_tilemap, offset & 0x3ff);
}

WRITE8_HANDLER(gng_bgvideoram_w)
{
	gng_bgvideoram[offset] = data;
	tilemap_mark_tile_dirty(bg_tilemap, offset & 0x3ff);
}

WRITE8_HANDLER(gng_bgscrollx_w)
{
	gng_bgscrollx_scrollx[offset] = data;
	tilemap_set_scrollx(bg_tilemap, 0, gng_bgscrollx_scrollx[0] + 256 * gng_bgscrollx_scrollx[1]);
}

WRITE8_HANDLER(gng_bgscrolly_w)
{
	gng_bgscrolly_scrolly[offset] = data;
	tilemap_set_scrolly(bg_tilemap, 0, gng_bgscrolly_scrolly[0] + 256 * gng_bgscrolly_scrolly[1]);
}

WRITE8_HANDLER(gng_flipscreen_w)
{
	flip_screen_set(~data & 1);
}

static void draw_sprites(mame_bitmap* bitmap, const rectangle* cliprect)
{
	const gfx_element* gfx = Machine->gfx[2];
	int offs;

	for (offs = spriteram_size - 4; offs >= 0; offs -= 4) {
		unsigned char attributes = buffered_spriteram[offs + 1];
		int sx = buffered_spriteram[offs + 3] - 0x100 * (attributes & 0x01);
		int sy = buffered_spriteram[offs + 2];
		int flipx = attributes & 0x04;
		int flipy = attributes & 0x08;

		if (flip_screen) {
			sx = 240 - sx;
			sy = 240 - sy;
			flipx = !flipx;
			flipy = !flipy;
		}

		drawgfx(bitmap, gfx,
			buffered_spriteram[offs] + ((attributes << 2) & 0x300),
			(attributes >> 4) & 3,
			flipx, flipy,
			sx, sy,
			cliprect, TRANSPARENCY_PEN, 15);
	}
}

VIDEO_UPDATE(gng)
{
	tilemap_draw(bitmap, cliprect, bg_tilemap, TILEMAP_BACK, 0);
	draw_sprites(bitmap, cliprect);
	tilemap_draw(bitmap, cliprect, bg_tilemap, TILEMAP_FRONT, 0);
	tilemap_draw(bitmap, cliprect, fg_tilemap, 0, 0);
}

VIDEO_EOF(gng)
{
	buffer_spriteram_w(0, 0);
}

