// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
/*
 * Differences from MAME:
 * - The gear of Over Drive is drawn on the screen,
 *   because MAME shows it with layout artwork that is not available here.
 * - The sprites are drawn only one time, instead of one time for each group of 31
 *   priorities, by numbering again only the priorities present in the image.
 */

#include "driver.h"
#include "vidhrdw/konamiic.h"

static int zoom_colorbase[2], road_colorbase[2], sprite_colorbase;

UINT16* overdriv_roadram;

/* the background priorities that hide the sprites of each priority */
static UINT32 sprite_priority_mask[64];

static void overdriv_sprite_callback(int* code, int* color, int* priority_mask)
{
	*priority_mask = sprite_priority_mask[(*color >> 5) & 0x3f];

	*color = sprite_colorbase + (*color & 0x001f);
}

static void zoom_callback_0(int* code, int* color)
{
	/* the game enables both the flips */
	tile_info.flags = TILE_FLIPYX((*color & 0xc0) >> 6);
	*code |= ((*color & 0x03) << 8);
	*color = zoom_colorbase[0] + ((*color & 0x3c) >> 2);
}

static void zoom_callback_1(int* code, int* color)
{
	/* the game enables only the horizontal flip */
	tile_info.flags = (*color & 0x40) ? TILE_FLIPX : 0;
	*code |= ((*color & 0x03) << 8);
	*color = zoom_colorbase[1] + ((*color & 0x3c) >> 2);
}

/**
 * Start the video hardware emulation.
 */
VIDEO_START(overdriv)
{
	int road_region[2] = { REGION_GFX4, REGION_GFX5 };

	K053251_vh_start();

	if (K051316_vh_start_0(REGION_GFX2, 4, TILEMAP_OPAQUE, 0, zoom_callback_0))
		return 1;

	if (K051316_vh_start_1(REGION_GFX3, 4, TILEMAP_TRANSPARENT, 0, zoom_callback_1))
		return 1;

	if (K053247_vh_start(REGION_GFX1, 59, 22, NORMAL_PLANE_ORDER, overdriv_sprite_callback))
		return 1;

	if (K053250_vh_start(2, road_region))
		return 1;

	K051316_wraparound_enable(0, 1);
	K051316_set_offset(0, 14, -1);
	K051316_set_offset(1, 15, 1);

	/* the two road chips use different tables of the same RAM */
	K053250_set_ram(0, overdriv_roadram + 0x800);
	K053250_set_ram(1, overdriv_roadram);
	K053250_set_LayerOffset(0, 86, 16);
	K053250_set_LayerOffset(1, 95, 16);

	state_save_register_global_array(zoom_colorbase);
	state_save_register_global_array(road_colorbase);
	state_save_register_global(sprite_colorbase);

	return 0;
}

/**
 * The mixer has 64 priorities, but the sprites support only 31 of them in the
 * background. Number again the ones present in the image, keeping their order.
 */
static void overdriv_sprite_priority(const rectangle* cliprect)
{
	UINT8 used[65], rank[65];
	int x, y, pri, count;

	memset(used, 0, sizeof(used));
	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		const UINT8* line = (const UINT8*)priority_bitmap->line[y];

		for (x = cliprect->min_x; x <= cliprect->max_x; ++x)
			used[line[x]] = 1;
	}

	/* the priorities in the bitmap start from 1 */
	count = 0;
	for (pri = 0; pri < 64; ++pri) {
		/* a sprite is hidden by the lower priorities */
		sprite_priority_mask[pri] = (1U << count) - 1;
		rank[pri + 1] = count;
		if (used[pri + 1] && count < 30)
			++count;
	}

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		UINT8* line = (UINT8*)priority_bitmap->line[y];

		for (x = cliprect->min_x; x <= cliprect->max_x; ++x)
			line[x] = rank[line[x]];
	}
}

VIDEO_UPDATE(overdriv)
{
	int zoom_priority[2];

	sprite_colorbase = K053251_get_palette_index(K053251_CI0);
	road_colorbase[0] = K053251_get_palette_index(K053251_CI1);
	road_colorbase[1] = K053251_get_palette_index(K053251_CI2);
	zoom_colorbase[1] = K053251_get_palette_index(K053251_CI3);
	zoom_colorbase[0] = K053251_get_palette_index(K053251_CI4);

	/* the priority 0 is not drawn in the priority bitmap, start from 1 */
	zoom_priority[1] = K053251_get_priority(K053251_CI3) + 1;
	zoom_priority[0] = K053251_get_priority(K053251_CI4) + 1;

	K051316_zoom_draw_0(bitmap, cliprect, 0, 0);
	fillbitmap(priority_bitmap, zoom_priority[0], cliprect);

	if (zoom_priority[1] <= zoom_priority[0]) {
		/* replace the priority already present, instead of combining it */
		K051316_zoom_draw_primask(1, bitmap, cliprect, 0, zoom_priority[1], 0);
	}

	K053250_draw(bitmap, cliprect, 1, road_colorbase[1], K053250_OVERDRIVE, 0);
	K053250_draw(bitmap, cliprect, 0, road_colorbase[0], K053250_OVERDRIVE, 0);

	overdriv_sprite_priority(cliprect);
	K053247_sprites_draw(bitmap, cliprect);

	draw_gear_indicator(bitmap, cliprect, (readinputport(0) & 0x01) == 0, get_red_pen(), get_green_pen());
}

