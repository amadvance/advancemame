// license:BSD-3-Clause
// copyright-holders:Mike Coates
/*
 * Functions to emulate the video hardware of the machine.
 *
 * CHANGES:
 * MAB 05 MAR 99 - changed overlay support to use artwork functions
 * AAT 12 MAY 02 - rewrote Ripcord and added pixel-wise collision
 */

#include "driver.h"
#include "artwork.h"
#include "sound/samples.h"
#include "circus.h"

static int clown_x = 0, clown_y = 0;
int clown_z = 0;

static tilemap* bg_tilemap;

WRITE8_HANDLER(circus_videoram_w)
{
	if (videoram[offset] != data) {
		videoram[offset] = data;
		tilemap_mark_tile_dirty(bg_tilemap, offset);
	}
}

WRITE8_HANDLER(circus_clown_x_w)
{
	clown_x = 240 - data;
}

WRITE8_HANDLER(circus_clown_y_w)
{
	clown_y = 240 - data;
}

static void get_bg_tile_info(int tile_index)
{
	int code = videoram[tile_index];

	SET_TILE_INFO(0, code, 0, 0);
}

static void circus_video_state_save_register(void);

VIDEO_START(circus)
{
	bg_tilemap = tilemap_create(get_bg_tile_info, tilemap_scan_rows,
			TILEMAP_OPAQUE, 8, 8, 32, 32);

	if (!bg_tilemap)
		return 1;

	circus_video_state_save_register();

	return 0;
}

static void draw_line(mame_bitmap* bitmap, int x1, int y1, int x2, int y2, int dotted)
{
	/* Draws horizontal and Vertical lines only! */
	int col = Machine->pens[1];

	int count, skip;

	/* Draw the Line */

	if (dotted > 0)
		skip = 2;
	else
		skip = 1;

	if (x1 == x2) {
		for (count = y2; count >= y1; count -= skip) {
			plot_pixel(bitmap, x1, count, col);
		}
	} else {
		for (count = x2; count >= x1; count -= skip) {
			plot_pixel(bitmap, count, y1, col);
		}
	}
}

static void draw_robot_box(mame_bitmap* bitmap, int x, int y)
{
	/* Box */

	int ex = x + 24;
	int ey = y + 26;

	draw_line(bitmap, x, y, ex, y, 0); /* Top */
	draw_line(bitmap, x, ey, ex, ey, 0); /* Bottom */
	draw_line(bitmap, x, y, x, ey, 0); /* Left */
	draw_line(bitmap, ex, y, ex, ey, 0); /* Right */

	/* Score Grid */

	ey = y + 10;
	draw_line(bitmap, x + 8, ey, ex, ey, 0); /* Horizontal Divide Line */
	draw_line(bitmap, x + 8, y, x + 8, ey, 0);
	draw_line(bitmap, x + 16, y, x + 16, ey, 0);
}

static void circus_draw_fg(mame_bitmap* bitmap)
{
	/* The sync generator hardware is used to */
	/* draw the border and diving boards */

	draw_line(bitmap, 0, 18, 255, 18, 0);
	draw_line(bitmap, 0, 249, 255, 249, 1);
	draw_line(bitmap, 0, 18, 0, 248, 0);
	draw_line(bitmap, 247, 18, 247, 248, 0);

	draw_line(bitmap, 0, 137, 17, 137, 0);
	draw_line(bitmap, 231, 137, 248, 137, 0);
	draw_line(bitmap, 0, 193, 17, 193, 0);
	draw_line(bitmap, 231, 193, 248, 193, 0);

	drawgfx(bitmap, Machine->gfx[1],
		clown_z,
		0,
		0, 0,
		clown_y, clown_x,
		&Machine->visible_area, TRANSPARENCY_PEN, 0);
}

VIDEO_UPDATE(circus)
{
	tilemap_draw(bitmap, &Machine->visible_area, bg_tilemap, 0, 0);
	circus_draw_fg(bitmap);
}

static mame_bitmap* trapeze_bitmap;
static int trapeze_rendered;

VIDEO_START(trapeze)
{
	if (video_start_circus()) return 1;
	trapeze_bitmap = auto_bitmap_alloc(256, 256);
	trapeze_rendered = 0;
	state_save_register_global_bitmap(trapeze_bitmap);

	return trapeze_bitmap == 0;
}

VIDEO_UPDATE(trapeze)
{
	const gfx_element* gfx = Machine->gfx[1];
	const UINT8* src = gfx->gfxdata + clown_z * gfx->char_modulo;
	int x, y, collision = 0;

	trapeze_rendered = 1;
	tilemap_draw(bitmap, cliprect, bg_tilemap, 0, 0);
	draw_line(bitmap, 0, 18, 255, 18, 0);
	draw_line(bitmap, 0, 249, 255, 249, 1);
	draw_line(bitmap, 0, 18, 0, 248, 0);
	draw_line(bitmap, 247, 18, 247, 248, 0);
	draw_line(bitmap, 0, 136, 17, 136, 0);
	draw_line(bitmap, 231, 136, 248, 136, 0);
	draw_line(bitmap, 0, 192, 17, 192, 0);
	draw_line(bitmap, 231, 192, 248, 192, 0);
	for (y = 0; y < 16; y++) {
		int dy = clown_x + y - 1;
		if (dy < 0 || dy >= bitmap->height) continue;
		for (x = 0; x < 16; x++) {
			int dx = clown_y + x;
			if (dx >= 0 && dx < bitmap->width && src[y * gfx->line_modulo + x]) {
				if (read_pixel(bitmap, dx, dy) != Machine->pens[0]) collision = 1;
				plot_pixel(bitmap, dx, dy, Machine->pens[1]);
			}
		}
	}
	if (collision) cpunum_set_input_line(0, 0, ASSERT_LINE);
}

VIDEO_EOF(trapeze)
{
	if (!trapeze_rendered)
		video_update_trapeze(0, trapeze_bitmap, &Machine->visible_area);
	trapeze_rendered = 0;
}

static void robotbwl_draw_scoreboard(mame_bitmap* bitmap)
{
	int offs;

	/* The sync generator hardware is used to */
	/* draw the bowling alley & scorecards */

	for (offs = 15; offs <= 63; offs += 24) {
		draw_robot_box(bitmap, offs, 31);
		draw_robot_box(bitmap, offs, 63);
		draw_robot_box(bitmap, offs, 95);

		draw_robot_box(bitmap, offs + 152, 31);
		draw_robot_box(bitmap, offs + 152, 63);
		draw_robot_box(bitmap, offs + 152, 95);
	}

	draw_robot_box(bitmap, 39, 127); /* 10th Frame */
	draw_line(bitmap, 39, 137, 47, 137, 0); /* Extra digit box */

	draw_robot_box(bitmap, 39 + 152, 127);
	draw_line(bitmap, 39 + 152, 137, 47 + 152, 137, 0);
}

static void robotbwl_draw_bowling_alley(mame_bitmap* bitmap)
{
	draw_line(bitmap, 103, 17, 103, 205, 0);
	draw_line(bitmap, 111, 17, 111, 203, 1);
	draw_line(bitmap, 152, 17, 152, 205, 0);
	draw_line(bitmap, 144, 17, 144, 203, 1);
}

static void robotbwl_draw_ball(mame_bitmap* bitmap)
{
	drawgfx(bitmap, Machine->gfx[1],
		clown_z,
		0,
		0, 0,
		clown_y + 8, clown_x + 8, /* Y is horizontal position */
		&Machine->visible_area, TRANSPARENCY_PEN, 0);
}

VIDEO_UPDATE(robotbwl)
{
	tilemap_draw(bitmap, &Machine->visible_area, bg_tilemap, 0, 0);
	robotbwl_draw_scoreboard(bitmap);
	robotbwl_draw_bowling_alley(bitmap);
	robotbwl_draw_ball(bitmap);
}

static void crash_draw_car(mame_bitmap* bitmap)
{
	drawgfx(bitmap, Machine->gfx[1],
		clown_z,
		0,
		0, 0,
		clown_y, clown_x, /* Y is horizontal position */
		&Machine->visible_area, TRANSPARENCY_PEN, 0);
}

VIDEO_UPDATE(crash)
{
	tilemap_draw(bitmap, &Machine->visible_area, bg_tilemap, 0, 0);
	crash_draw_car(bitmap);
}

static void ripcord_draw_skydiver(mame_bitmap* bitmap)
{
	const gfx_element* gfx;
	const rectangle* clip;
	pen_t* pal_ptr;
	UINT8* src_lineptr, * src_pixptr;
	UINT16* dst_lineptr, * dst_lineend;
	unsigned int code, color;
	int sx, sy;
	int src_pitch, dst_width, dst_height, dst_pitch, dst_pixoffs, dst_pixend;
	int collision, eax, edx;

	gfx = Machine->gfx[0];
	clip = &Machine->visible_area;

	code = clown_z;
	color = 0;

	sx = clown_y;
	sy = clown_x - 1;
	dst_width = 16;
	dst_height = 16;
	edx = 1;

	gfx = Machine->gfx[1];
	pal_ptr = gfx->colortable + color * gfx->color_granularity;
	src_lineptr = gfx->gfxdata + code * gfx->char_modulo;
	src_pitch = gfx->line_modulo;
	dst_pitch = bitmap->rowpixels;

	dst_lineptr = (UINT16*)bitmap->line[sy];
	dst_pixend = (sx + dst_width) & 0xff;
	dst_lineend = dst_lineptr + dst_pitch * dst_height;

	/* draw sky diver and check collision on a pixel basis */
	collision = 0;
	do{
		src_pixptr = src_lineptr;
		dst_pixoffs = sx;

		do{
			eax = *src_pixptr;
			src_pixptr++;
			if (eax) {
				eax = pal_ptr[eax];
				collision |= dst_lineptr[dst_pixoffs];
				dst_lineptr[dst_pixoffs] = eax;
			}
			dst_pixoffs += edx;

		} while ((dst_pixoffs &= 0xff) != dst_pixend);

		src_lineptr += src_pitch;

	} while ((dst_lineptr += dst_pitch) != dst_lineend);

	/* report collision only when the character is not blank and within display area */
	if (collision && code != 0xf && clown_x > 0 && clown_x < 240 && clown_y > -12 && clown_y < 240) {
		cpunum_set_input_line(0, 0, ASSERT_LINE); /* interrupt accuracy is critical in Ripcord */
		cpunum_set_input_line(0, 0, CLEAR_LINE);
	}
}

VIDEO_UPDATE(ripcord)
{
	tilemap_draw(bitmap, &Machine->visible_area, bg_tilemap, 0, 0);
	ripcord_draw_skydiver(bitmap);
}

/**
 * Register the state of the video hardware
 */
static void circus_video_state_save_register(void)
{
	state_save_register_global(clown_x);
	state_save_register_global(clown_y);
	state_save_register_global(clown_z);
	/* read back by the CPU */
	state_save_register_memory("circus", 0, "clown_z_ram", memory_region(REGION_CPU1) + 0x8000, 1, 1);
	state_save_register_global(trapeze_rendered);
}

