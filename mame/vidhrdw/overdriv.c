// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
/*
 * Differences from MAME:
 * - The gear of Over Drive is drawn on the screen,
 *   because MAME shows it with layout artwork that is not available here.
 */

#include "driver.h"
#include "vidhrdw/konamiic.h"

static int zoom_colorbase[2], road_colorbase[2], sprite_colorbase;

static void overdriv_sprite_callback(int* code, int* color, int* priority_mask)
{
	int pri = (*color & 0xffe0) >> 5; /* ??????? */
	if (pri) *priority_mask = 0x02;
	else *priority_mask = 0x00;

	*color = sprite_colorbase + (*color & 0x001f);
}

static void zoom_callback_0(int* code, int* color)
{
	tile_info.flags = (*color & 0x40) ? TILE_FLIPX : 0;
	*code |= ((*color & 0x03) << 8);
	*color = zoom_colorbase[0] + ((*color & 0x3c) >> 2);
}

static void zoom_callback_1(int* code, int* color)
{
	tile_info.flags = (*color & 0x40) ? TILE_FLIPX : 0;
	*code |= ((*color & 0x03) << 8);
	*color = zoom_colorbase[1] + ((*color & 0x3c) >> 2);
}

/**
 * Start the video hardware emulation.
 */
VIDEO_START(overdriv)
{
	K053251_vh_start();

	if (K051316_vh_start_0(REGION_GFX2, 4, TILEMAP_OPAQUE, 0, zoom_callback_0))
		return 1;

	if (K051316_vh_start_1(REGION_GFX3, 4, TILEMAP_TRANSPARENT, 0, zoom_callback_1))
		return 1;

	if (K053247_vh_start(REGION_GFX1, 77, 22, NORMAL_PLANE_ORDER, overdriv_sprite_callback))
		return 1;

	K051316_wraparound_enable(0, 1);
	K051316_set_offset(0, 14, -1);
	K051316_set_offset(1, 15, 0);

	state_save_register_global_array(zoom_colorbase);
	state_save_register_global_array(road_colorbase);
	state_save_register_global(sprite_colorbase);

	return 0;
}

VIDEO_UPDATE(overdriv)
{
	sprite_colorbase = K053251_get_palette_index(K053251_CI0);
	road_colorbase[1] = K053251_get_palette_index(K053251_CI1);
	road_colorbase[0] = K053251_get_palette_index(K053251_CI2);
	zoom_colorbase[1] = K053251_get_palette_index(K053251_CI3);
	zoom_colorbase[0] = K053251_get_palette_index(K053251_CI4);

	fillbitmap(priority_bitmap, 0, cliprect);

	K051316_zoom_draw_0(bitmap, cliprect, 0, 0);
	K051316_zoom_draw_1(bitmap, cliprect, 0, 1);

	K053247_sprites_draw(bitmap, cliprect);

	draw_gear_indicator(bitmap, cliprect, (readinputport(0) & 0x01) == 0, get_red_pen(), get_green_pen());
}

