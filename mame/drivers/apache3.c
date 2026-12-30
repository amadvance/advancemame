// license:BSD-3-Clause
// copyright-holders:Bryan McPhail, Angelo Salese
/**
 * Apache 3                                            ATF-011
 *
 * TODO:
 *
 * - verify the sky gradient mapping and the ground start line timing against hardware (both are
 *   inferred from the game's code)
 */

/*
 * Differences from MAME:
 *
 * The driver merges apache3.cpp with the parts of tatsumi.cpp (shared RAM and sub CPU banking)
 * and tzbx15_sprites.cpp (TZB215 rotating sprites) used by Apache 3, using the 0.106 C
 * interfaces. The V30 map is byte wide, so the word handlers of MAME are split in even and odd
 * bytes.
 *
 * The M58990 ADC converts instantly on read instead of after 64 clocks, and the i8255 PPI uses
 * the 0.106 ppi8255 emulation with no ports connected.
 *
 * The sprite CLUT indices and shadow flags are computed once from the ROM at video start, and
 * only the pens are refreshed each frame. The divisions per pixel of the sprite drawing use exact
 * reciprocal multiplies, which gives the same output about 35% faster.
 *
 * The 0.106 YM2151 has no busy flag, which the sound test of the game checks, so the driver
 * reports it for 64 chip clocks after each data write, as ymfm does.
 *
 * The V30 VBLANK interrupt is held until acknowledged, instead of asserted for the VBLANK
 * duration.
 *
 * The HD6445 CRTC is not emulated; the screen uses the 320x240 visible area at the refresh
 * rate of the CRTC programming of the game (6.25 MHz, 400x280 total).
 *
 * The throttle is reversed, to accelerate when the stick is moved up.
 */

#include "driver.h"
#include "cpu/m68000/m68000.h"
#include "machine/8255ppi.h"
#include "sound/2151intf.h"
#include "sound/okim6295.h"

#define CLOCK_1 16000000
#define CLOCK_2 50000000

#define SPRITE_CLUT_SIZE 0x800
#define SPRITE_ELEMENT_MASK 0x7fff /* 0x100000 bytes of 8x8x4 tiles per bank */

static UINT16 apache3_control_word;
static UINT16* apache3_sharedram;
static UINT16* apache3_sprite_control_ram;
static UINT16* apache3_g_ram;
static UINT8* apache3_z80_ram;

static UINT16 apache3_rotate_ctrl[12];
static int apache3_rot_idx;
static INT16 apache3_road_x_ram[256];
static UINT8 apache3_road_z;
static UINT8 apache3_adc_channel;

static tilemap* apache3_tx_layer;
static mame_bitmap* apache3_shadow_bitmap;

/* sprite CLUT: base palette index and shadow flag of each pen, from the ROM */
static UINT8 apache3_clut_index[SPRITE_CLUT_SIZE * 2];
static UINT8 apache3_clut_shadow[SPRITE_CLUT_SIZE * 2];
static pen_t apache3_clut_pen[SPRITE_CLUT_SIZE * 2];

INLINE INT32 sext(UINT32 value, int bits)
{
	return (INT32)(value << (32 - bits)) >> (32 - bits);
}

static WRITE8_HANDLER(apache3_palette_w)
{
	int word;

	paletteram[offset] = data;
	offset &= ~1;
	word = paletteram[offset] | (paletteram[offset + 1] << 8);
	palette_set_color(offset / 2, pal5bit(word >> 10), pal5bit(word >> 5), pal5bit(word));
}

static WRITE8_HANDLER(apache3_text_w)
{
	videoram[offset] = data;
	tilemap_mark_tile_dirty(apache3_tx_layer, offset / 2);
}

static void get_text_tile_info(int tile_index)
{
	int tile = videoram[2 * tile_index] | (videoram[2 * tile_index + 1] << 8);

	SET_TILE_INFO(0, tile & 0xfff, tile >> 12, 0);
}

static WRITE16_HANDLER(apache3_road_z_w)
{
	apache3_road_z = data & 0xff;
}

static WRITE8_HANDLER(apache3_road_x_w)
{
	/*
	 * The Z80 puts the value on the address bus and the ground row on the data bus: a 12-bit
	 * signed horizontal offset per row of the ground pattern (address bits 12-14 look like its sign extension)
	 */
	apache3_road_x_ram[data] = sext(offset, 12);
}

/*
 * Ground and sky
 *
 * The 68000 writes 12 words per frame to the TZ2213 accumulators (code at 0x8e06). They appear
 * to form three 24-bit accumulators with 8 fractional bits, each stepped per pixel and per line
 * (rN is the Nth word written):
 *
 *   horizontal  start r0:r4 (low byte of r0 = bits 16-23, r4 = bits 0-15), +r2 per pixel, +r6 per line
 *   sky         start r1:r5 (r1 = bits 8-23, low byte of r5 = bits 0-7),   +r3 per pixel, +r7 per line
 *   ground      start r9:r10 (r9 = bits 8-23, low byte of r10 = bits 0-7), +r8 per pixel, +r11 per line
 *
 * The per-pixel and per-line steps appear to be the cos and sin of the bank angle (scaled 1.0 for
 * the ground, by a game-set sky scale for the sky, and with an extra shear term for the horizontal
 * accumulator). The ground accumulator is the distance below the horizon, which picks a row of
 * the ground pattern RAM (512 pixels x 256 rows, 2 bits per pixel, pre-scaled for perspective and
 * mirrored about the centre). Above the horizon the same accumulator goes negative and its low 7
 * bits appear to address the sky gradient (palette entries 0x100-0x17f): one entry per line, the
 * lightest at the horizon. The gradient keeps the same height whatever the pitch, while the words
 * the game writes for the sky accumulator follow it, so they do not appear to select the gradient.
 */
static void apache3_draw_ground(mame_bitmap* bitmap, const rectangle* cliprect)
{
	const UINT8* prom = memory_region(REGION_PROMS);
	const pen_t* pens = Machine->pens;
	INT32 h0 = sext(((apache3_rotate_ctrl[0] & 0xff) << 16) | apache3_rotate_ctrl[4], 24);
	INT32 g0 = sext((apache3_rotate_ctrl[9] << 8) | (apache3_rotate_ctrl[10] & 0xff), 24);
	INT32 h_dx = (INT16)apache3_rotate_ctrl[2];
	INT32 h_dy = (INT16)apache3_rotate_ctrl[6];
	INT32 g_dx = (INT16)apache3_rotate_ctrl[8];
	INT32 g_dy = (INT16)apache3_rotate_ctrl[11];
	int x, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		UINT32* dest = (UINT32*)bitmap->line[y];
		INT32 h = h0 + y * h_dy + cliprect->min_x * h_dx;
		INT32 g = g0 + y * g_dy + cliprect->min_x * g_dx;

		for (x = cliprect->min_x; x <= cliprect->max_x; ++x) {
			int row = g >> 8;

			if (row < 0) {
				/* sky: one gradient entry per line above the horizon, stopping at the darkest */
				int entry = row + 0x80;
				dest[x] = pens[0x100 + (entry < 0 ? 0 : entry)];
			} else {
				int r = row > 0xff ? 0xff : row;
				int hval = sext((h >> 8) + apache3_road_x_ram[r], 12);
				int side = hval < 0;
				int pix = 0;
				int ln;

				if (side)
					hval = ~hval;
				if (hval < 0x200) {
					UINT8 pixels = apache3_g_ram[(r << 7) | (hval >> 2)] & 0xff;
					pix = (pixels >> ((hval & 3) << 1)) & 3;
				}
				ln = ((prom[r] + apache3_road_z) >> 5) & 3;
				dest[x] = pens[0x200 + (side ? 0x10 : 0) + (pix << 2) + ln];
			}
			h += h_dx;
			g += g_dx;
		}
	}
}

/*
 * Sprite RAM itself uses an index into two ROM tables to actually draw the object.
 *
 * Sprite RAM format:
 *
 * Word 0: 0xf000 - ?
 *         0x0fff - Index into ROM sprite table
 * Word 1: 0x8000 - X Flip
 *         0x4000 - Y Flip
 *         0x3000 - ?
 *         0x0ff8 - Color
 *         0x0007 - ?
 * Word 2: 0xffff - X position
 * Word 3: 0xffff - Y position
 * Word 4: 0x01ff - Scale
 * Word 5: 0x01ff - Rotation
 *
 * Sprite ROM table format, alternate lines come from each bank, with the
 * very first line indicating control information:
 *
 * First bank:
 * Byte 0: Y destination offset (in scanlines, unaffected by scale).
 * Byte 1: Always 0?
 * Byte 2: Number of source scanlines to render from (so unaffected by destination scale).
 * Byte 3: Bit 0 is bit 8 of the scanline count (tall buildings in Apache 3 need more than 255 lines).
 *         Bit 7 repeats each line's tiles on towards the screen edge
 *
 * Other banks:
 * Byte 0: Width of line in tiles (-1)
 * Byte 1: X offset to start drawing line at (multipled by scale * 8)
 * Bytes 2/3: Tile index to start fetching tiles from (increments per tile).
 *
 * The rotation value is a signed 9-bit slope t (0x100 = 1.0). The chip maps the drawn (flipped
 * and scaled) sprite through [1 -t; t 1] about its origin, which lands on screen position
 * (x, y). That turns the sprite by atan(t) and enlarges it by sqrt(1 + t^2); flipping X
 * negates the turn. Games compensate for the enlargement by reducing the scale.
 *
 * Sprites are drawn a scanline at a time: each screen pixel is traced back through the
 * rotation to a pixel of the scaled sprite, then through the scaling to a pixel of the sprite
 * ROM tiles. The rotation step advances by a fixed amount per pixel, so it is stepped in
 * fixed point.
 */
static void apache3_draw_sprite(mame_bitmap* bitmap, const rectangle* cliprect,
	int index, int color, int x, int y, int scale, int rotate, int flip_x, int flip_y,
	int write_priority_only)
{
	const UINT8* src1 = memory_region(REGION_GFX2) + index * 4;
	const UINT8* src2 = memory_region(REGION_GFX3) + index * 4;
	int repeat = src1[3] & 0x80;
	int top = src1[0] & 0xf8;
	int lines = src1[2] | ((src1[3] & 0x01) << 8);
	int rows = (lines - top + 7) / 8;
	int bottom;
	int run_left[64], run_right[64], run_base[64];
	UINT64 run_recip[64];
	int width = 0;
	int slope;
	INT64 shrink;
	int scaled_top, scaled_bottom, scaled_left, scaled_right;
	INT64 minx, maxx, miny, maxy;
	rectangle bounds;
	int palette;
	const pen_t* pens;
	const UINT8* shadows;
	INT64 step_x, step_y;
	UINT64 col_recip;
	int h, corner, px, py;

	if (!scale || rows <= 0)
		return;
	bottom = top + rows * 8;

	/* one run of tiles per row of 8 lines, taken from alternate banks */
	for (h = 0; h < rows; ++h) {
		const UINT8* entry = (h & 1) ? (src1 + 4 + (h / 2) * 4) : (src2 + (h / 2) * 4);
		run_left[h] = entry[1] * 8;
		run_right[h] = run_left[h] + (entry[0] + 1) * 8;
		run_base[h] = (entry[2] | (entry[3] << 8)) * 2;
		/* run width up to 2^11, see the reciprocal of the scale below */
		run_recip[h] = ((UINT64)1 << 35) / (run_right[h] - run_left[h]) + 1;
		if (run_right[h] > width)
			width = run_right[h];
	}

	/* slope t in 8 fractional bits, and 1 / (1 + t^2) in 24 fractional bits */
	slope = sext(rotate, 9) * (flip_x ? -1 : 1);
	shrink = ((INT64)1 << 40) / (65536 + slope * slope);

	/* size of the scaled sprite, scale 0x80 is 1:1 */
	scaled_top = (top * scale) >> 7;
	scaled_bottom = (bottom * scale + 127) >> 7;
	scaled_left = 0;
	scaled_right = (width * scale + 127) >> 7;
	if (repeat) {
		/* repeated lines run on to the edge of the screen, so find how far that is in the sprite */
		int i;
		for (i = 0; i < 4; ++i) {
			INT64 cx = (INT64)(((i & 1) ? cliprect->max_x + 1 : cliprect->min_x) - x) << 16;
			INT64 cy = (INT64)(((i & 2) ? cliprect->max_y + 1 : cliprect->min_y) - y) << 16;
			INT64 zx = (cx + ((slope * cy) >> 8)) * shrink;
			int edge = (int)(-((flip_x ? zx : -zx) >> 40)) + 1;
			if (edge > scaled_right)
				scaled_right = edge;
		}
	}

	/* screen bounds: rotate the corners of the scaled sprite (8 fractional bits) */
	minx = miny = (INT64)0x7fffffffffffffffLL;
	maxx = maxy = -minx - 1;
	for (corner = 0; corner < 4; ++corner) {
		int cx = (corner & 1) ? scaled_right : scaled_left;
		int cy = (corner & 2) ? scaled_bottom : scaled_top;
		int lx = flip_x ? -cx : cx;
		int ly = flip_y ? -cy : cy;
		INT64 rx = ((INT64)lx << 8) - (INT64)slope * ly;
		INT64 ry = (INT64)slope * lx + ((INT64)ly << 8);
		if (rx < minx) minx = rx;
		if (rx > maxx) maxx = rx;
		if (ry < miny) miny = ry;
		if (ry > maxy) maxy = ry;
	}
	bounds.min_x = x + (int)(minx >> 8) - 1;
	bounds.max_x = x + (int)(-((-maxx) >> 8)) + 1;
	bounds.min_y = y + (int)(miny >> 8) - 1;
	bounds.max_y = y + (int)(-((-maxy) >> 8)) + 1;
	if (bounds.min_x < cliprect->min_x) bounds.min_x = cliprect->min_x;
	if (bounds.max_x > cliprect->max_x) bounds.max_x = cliprect->max_x;
	if (bounds.min_y < cliprect->min_y) bounds.min_y = cliprect->min_y;
	if (bounds.max_y > cliprect->max_y) bounds.max_y = cliprect->max_y;
	if (bounds.min_x > bounds.max_x || bounds.min_y > bounds.max_y)
		return;

	palette = 16 * (color % (SPRITE_CLUT_SIZE / 8));
	pens = apache3_clut_pen + palette;
	shadows = apache3_clut_shadow + palette;

	/* moving one pixel along a scanline moves the same amount through the scaled sprite each time */
	step_x = shrink << 16;
	step_y = -((INT64)slope << 8) * shrink;

	/*
	 * The divisions per pixel use an exact reciprocal multiply: with m = 2^(24 + l) / d + 1 and
	 * d <= 2^l, (n * m) >> (24 + l) equals n / d for every n < 2^24. Here d is the scale (l = 9)
	 * or the run width (l = 11), and n stays below 2^24 because the distances in the scaled
	 * sprite stay below 2^17 with 16-bit positions.
	 */
	col_recip = ((UINT64)1 << 33) / scale + 1;

	for (py = bounds.min_y; py <= bounds.max_y; ++py) {
		/* pixel centres, from screen position relative to the origin (16 fractional bits) to position in the scaled sprite (40 fractional bits), before flipping */
		INT64 ox = ((INT64)(bounds.min_x - x) << 16) + 0x8000;
		INT64 oy = ((INT64)(py - y) << 16) + 0x8000;
		INT64 sprite_x = (ox + ((slope * oy) >> 8)) * shrink;
		INT64 sprite_y = (oy - ((slope * ox) >> 8)) * shrink;
		UINT32* dest = (UINT32*)bitmap->line[py];
		UINT8* pri = (UINT8*)bitmap->line[py];
		int last_dist_y = -1, line = 0, line_ok = 0;

		h = 0;
		for (px = bounds.min_x; px <= bounds.max_x; ++px, sprite_x += step_x, sprite_y += step_y) {
			/* distance from the origin in the scaled sprite, which grows away from it whichever way it is flipped */
			int dist_x = flip_x ? (int)(-(sprite_x >> 40) - 1) : (int)(sprite_x >> 40);
			int dist_y = flip_y ? (int)(-(sprite_y >> 40) - 1) : (int)(sprite_y >> 40);
			int col, tile;
			const gfx_element* tiles;
			UINT8 pixel;

			if (dist_x < 0 || dist_y < 0)
				continue;

			/* back through the scaling to the tile pixel */
			if (dist_y != last_dist_y) {
				last_dist_y = dist_y;
				line = (int)(((UINT64)dist_y << 7) * col_recip >> 33);
				line_ok = line >= top && line < bottom;
				h = (line - top) >> 3;
			}
			if (!line_ok)
				continue;
			col = (int)(((UINT64)dist_x << 7) * col_recip >> 33);
			if (col < run_left[h])
				continue;
			if (col >= run_right[h]) {
				if (!repeat)
					continue;
				int n = col - run_left[h];
				int q = (int)((UINT64)n * run_recip[h] >> 35);
				col = run_left[h] + n - q * (run_right[h] - run_left[h]);
			}

			tile = run_base[h] + ((col - run_left[h]) >> 3);
			tiles = Machine->gfx[1 + (tile & 1)];
			pixel = tiles->gfxdata[((tile >> 1) & SPRITE_ELEMENT_MASK) * tiles->char_modulo + (line & 7) * tiles->line_modulo + (col & 7)];
			if (pixel) {
				/* only draw shadow pens if writing priority buffer */
				if (write_priority_only)
					pri[px] = shadows[pixel];
				else if (!shadows[pixel])
					dest[px] = pens[pixel];
			}
		}
	}
}

static void apache3_draw_sprites(mame_bitmap* bitmap, const rectangle* cliprect, int write_priority_only, int rambank)
{
	int offs;

	/* sprite data is double buffered */
	for (offs = rambank; offs < rambank + 0x800; offs += 6) {
		int index = spriteram16[offs];
		int color = (spriteram16[offs + 1] >> 3) & 0x1ff;

		/* end of sprite list marker */
		if (index == 0xffff || spriteram16[offs + 4] == 0xffff)
			return;

		if (index >= 0x4000)
			continue;

		apache3_draw_sprite(bitmap, cliprect, index, color,
			(INT16)spriteram16[offs + 2], (INT16)spriteram16[offs + 3],
			spriteram16[offs + 4] & 0x1ff, spriteram16[offs + 5] & 0x1ff,
			spriteram16[offs + 1] & 0x8000, spriteram16[offs + 1] & 0x4000,
			write_priority_only);
	}
}

/* apply shadowing to underlying layers */
static void apache3_apply_shadow_bitmap(mame_bitmap* bitmap, const rectangle* cliprect)
{
	int x, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		const UINT8* shadow = (const UINT8*)apache3_shadow_bitmap->line[y];
		UINT32* dest = (UINT32*)bitmap->line[y];
		for (x = cliprect->min_x; x <= cliprect->max_x; ++x)
			if (shadow[x])
				dest[x] = (dest[x] >> 1) & 0x7f7f7f;
	}
}

static VIDEO_START(apache3)
{
	const UINT8* bank1 = memory_region(REGION_GFX2) + memory_region_length(REGION_GFX2) - SPRITE_CLUT_SIZE;
	const UINT8* bank2 = memory_region(REGION_GFX3) + memory_region_length(REGION_GFX3) - SPRITE_CLUT_SIZE;
	int i;

	apache3_tx_layer = tilemap_create(get_text_tile_info, tilemap_scan_rows, TILEMAP_TRANSPARENT, 8, 8, 64, 64);
	apache3_shadow_bitmap = auto_bitmap_alloc_depth(Machine->drv->screen_width, Machine->drv->screen_height, 8);
	if (!apache3_tx_layer || !apache3_shadow_bitmap)
		return 1;

	tilemap_set_transparent_pen(apache3_tx_layer, 0);
	tilemap_set_scrollx(apache3_tx_layer, 0, 24);

	/*
	 * Object palettes are build from a series of cluts stored in the object roms.
	 * Pen 255 of the base palette is the shadow pen.
	 */
	for (i = 0; i < SPRITE_CLUT_SIZE * 2; i += 8) {
		apache3_clut_index[i + 0] = bank1[1];
		apache3_clut_index[i + 1] = bank1[0];
		apache3_clut_index[i + 2] = bank1[3];
		apache3_clut_index[i + 3] = bank1[2];
		apache3_clut_index[i + 4] = bank2[1];
		apache3_clut_index[i + 5] = bank2[0];
		apache3_clut_index[i + 6] = bank2[3];
		apache3_clut_index[i + 7] = bank2[2];
		bank1 += 4;
		bank2 += 4;
	}

	for (i = 0; i < SPRITE_CLUT_SIZE * 2; ++i)
		apache3_clut_shadow[i] = apache3_clut_index[i] == 255;
	state_save_register_global_bitmap(apache3_shadow_bitmap);

	return 0;
}

static VIDEO_UPDATE(apache3)
{
	int shadow_bank = (apache3_sprite_control_ram[0xe0] & 0x1000) ? 0x1000 : 0;
	int color_bank = (apache3_sprite_control_ram[0x20] & 0x1000) ? 0x1000 : 0;
	int i;

	for (i = 0; i < SPRITE_CLUT_SIZE * 2; ++i)
		apache3_clut_pen[i] = Machine->pens[apache3_clut_index[i]];

	fillbitmap(apache3_shadow_bitmap, 0, cliprect);
	apache3_draw_sprites(apache3_shadow_bitmap, cliprect, 1, shadow_bank); /* alpha pass only */
	apache3_draw_ground(bitmap, cliprect);
	apache3_apply_shadow_bitmap(bitmap, cliprect);
	apache3_draw_sprites(bitmap, cliprect, 0, color_bank);
	tilemap_draw(bitmap, cliprect, apache3_tx_layer, 0, 0);
}

static READ8_HANDLER(apache3_bank_r)
{
	return offset ? apache3_control_word >> 8 : apache3_control_word & 0xff;
}

static WRITE8_HANDLER(apache3_bank_w)
{
	/*
	 * 0x8000  - Set when accessing palette ram (not implemented, perhaps blank screen?)
	 * 0x0080  - Set when accessing IO cpu RAM/ROM (implemented as halt cpu)
	 * 0x0060  - IOP bank to access from main cpu (0x0 = RAM, 0x20 = lower ROM, 0x60 = upper ROM)
	 * 0x0010  - Set when accessing OBJ cpu RAM/ROM (implemented as halt cpu)
	 * 0x000f  - OBJ bank to access from main cpu (0x8 = RAM, 0x0 to 0x7 = ROM)
	 */
	if (offset)
		apache3_control_word = (apache3_control_word & 0x00ff) | (data << 8);
	else
		apache3_control_word = (apache3_control_word & 0xff00) | data;

	if (apache3_control_word & 0x7f00) {
		logerror("Unknown control Word: %04x\n", apache3_control_word);
		cpunum_set_input_line(3, INPUT_LINE_HALT, CLEAR_LINE); /* ? */
	}

	cpunum_set_input_line(1, INPUT_LINE_HALT, (apache3_control_word & 0x10) ? ASSERT_LINE : CLEAR_LINE);
	cpunum_set_input_line(2, INPUT_LINE_HALT, (apache3_control_word & 0x80) ? ASSERT_LINE : CLEAR_LINE);
}

/*
 * D1 = /ZBREQ  - Z80 bus request
 * D0 = /GRDACC - Allow 68000 access to road pattern RAM
 */
static WRITE16_HANDLER(apache3_z80_ctrl_w)
{
	cpunum_set_input_line(3, INPUT_LINE_HALT, (data & 2) ? ASSERT_LINE : CLEAR_LINE);
}

/* each V20 byte maps to the low byte of a V30 word */
static READ8_HANDLER(apache3_v30_v20_r)
{
	UINT8 value;

	if (offset & 1)
		return 0xff;
	offset >>= 1;

	if ((apache3_control_word & 0xe0) == 0xe0)
		offset += 0xf8000; /* upper half */
	else if ((apache3_control_word & 0xe0) == 0xc0)
		offset += 0xf0000;
	else if ((apache3_control_word & 0xe0) != 0x80) /* 0x80 is main ram */
		logerror("%08x: unmapped read z80 rom %08x\n", activecpu_get_pc(), offset);

	cpuintrf_push_context(2);
	value = program_read_byte(offset);
	cpuintrf_pop_context();
	return value;
}

static WRITE8_HANDLER(apache3_v30_v20_w)
{
	if ((apache3_control_word & 0xe0) != 0x80)
		logerror("%08x: write unmapped v30 rom %08x\n", activecpu_get_pc(), offset);

	/* only 8 bits of the V30 data bus are connected - ignore writes to the other half */
	if (offset & 1)
		return;

	cpuintrf_push_context(2);
	program_write_byte(offset >> 1, data);
	cpuintrf_pop_context();
}

static READ8_HANDLER(apache3_v30_68000_r)
{
	UINT16 word;

	if ((apache3_control_word & 0x1f) == 0x18) {
		/* read from 68k RAM */
		word = apache3_sharedram[(offset >> 1) & 0x1fff];
	} else {
		/* read from 68k ROM */
		const UINT16* rom = (const UINT16*)memory_region(REGION_CPU2);
		word = rom[(offset >> 1) + (apache3_control_word & 0x7) * 0x8000];
	}

	return (offset & 1) ? word >> 8 : word & 0xff;
}

static WRITE8_HANDLER(apache3_v30_68000_w)
{
	UINT16* ram = &apache3_sharedram[(offset >> 1) & 0x1fff];

	if ((apache3_control_word & 0x1f) != 0x18)
		logerror("68k write in bank %05x\n", apache3_control_word);

	if (offset & 1)
		*ram = (*ram & 0x00ff) | (data << 8);
	else
		*ram = (*ram & 0xff00) | data;
}

static READ16_HANDLER(apache3_z80_r)
{
	return apache3_z80_ram[offset & 0x1fff];
}

static WRITE16_HANDLER(apache3_z80_w)
{
	apache3_z80_ram[offset & 0x1fff] = data & 0xff;
}

/*
 * Ground/sky rotation control
 *
 * There are 12 16-bit values that are
 * presumably loaded into the 8 TZ2213 custom
 * accumulators and counters.
 */
static WRITE16_HANDLER(apache3_rotate_w)
{
	apache3_rotate_ctrl[apache3_rot_idx] = data;
	apache3_rot_idx = (apache3_rot_idx + 1) % 12;
}

/*
 * The 0.106 YM2151 has no busy flag, but the sound test of the game fails with "Opm busy is
 * hold" if it does not see it set after a data write. As in ymfm, the chip stays busy for 64
 * clocks (16 usec, 128 cycles of the V20) after each data write.
 */
#define APACHE3_YM2151_BUSY_CYCLES (64 * (CLOCK_1 / 2) / (CLOCK_1 / 4))

static UINT64 apache3_ym2151_busy_end;

static READ8_HANDLER(apache3_ym2151_status_r)
{
	UINT8 status = YM2151_status_port_0_r(0);

	if (activecpu_gettotalcycles64() < apache3_ym2151_busy_end)
		status |= 0x80;
	return status;
}

static WRITE8_HANDLER(apache3_ym2151_data_w)
{
	YM2151_data_port_0_w(0, data);
	apache3_ym2151_busy_end = activecpu_gettotalcycles64() + APACHE3_YM2151_BUSY_CYCLES;
}

/* M58990 ADC: the write offset selects the channel and starts the conversion */
static WRITE8_HANDLER(apache3_adc_w)
{
	apache3_adc_channel = offset & 7;
}

static READ8_HANDLER(apache3_adc_r)
{
	switch (apache3_adc_channel) {
	case 0 : return readinputport(1); /* stick X */
	case 1 : return readinputport(2); /* stick Y */
	case 3 : return 0xff; /* not connected */
	case 4 : return 255 * (100 - readinputport(4)) / 100; /* VR1 */
	case 5 : return readinputport(3); /* throttle */
	default : return 0; /* VSP1, RPSNC, LPSNC */
	}
}

static ADDRESS_MAP_START(apache3_v30_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x00000, 0x03fff) AM_RAM
	AM_RANGE(0x04000, 0x07fff) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0x08000, 0x08fff) AM_READWRITE(MRA8_RAM, apache3_palette_w) AM_BASE(&paletteram)
	AM_RANGE(0x0c000, 0x0dfff) AM_READWRITE(MRA8_RAM, apache3_text_w) AM_BASE(&videoram)
	AM_RANGE(0x0e800, 0x0e803) AM_WRITENOP /* HD6445 CRTC */
	AM_RANGE(0x0f000, 0x0f000) AM_READ(input_port_5_r)
	AM_RANGE(0x0f001, 0x0f001) AM_READ(input_port_6_r)
	AM_RANGE(0x0f000, 0x0f001) AM_WRITENOP /* todo */
	AM_RANGE(0x0f800, 0x0f801) AM_READWRITE(apache3_bank_r, apache3_bank_w)
	AM_RANGE(0x10000, 0x1ffff) AM_READWRITE(apache3_v30_v20_r, apache3_v30_v20_w)
	AM_RANGE(0x20000, 0x2ffff) AM_READWRITE(apache3_v30_68000_r, apache3_v30_68000_w)
	AM_RANGE(0x80000, 0xfffff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(apache3_68000_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x00000, 0x7ffff) AM_ROM
	AM_RANGE(0x80000, 0x83fff) AM_RAM AM_BASE(&apache3_sharedram)
	AM_RANGE(0x90000, 0x93fff) AM_RAM AM_BASE(&spriteram16)
	AM_RANGE(0x9a000, 0x9a1ff) AM_RAM AM_BASE(&apache3_sprite_control_ram)
	AM_RANGE(0xa0000, 0xa0001) AM_WRITE(apache3_rotate_w) /* /BNKCS */
	AM_RANGE(0xb0000, 0xb0001) AM_WRITE(apache3_z80_ctrl_w)
	AM_RANGE(0xc0000, 0xc0001) AM_WRITE(apache3_road_z_w) /* /LINCS */
	AM_RANGE(0xd0000, 0xdffff) AM_RAM AM_BASE(&apache3_g_ram) /* /GRDCS */
	AM_RANGE(0xe0000, 0xe7fff) AM_READWRITE(apache3_z80_r, apache3_z80_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(apache3_v20_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x00000, 0x01fff) AM_RAM
	AM_RANGE(0x04000, 0x04003) AM_READWRITE(ppi8255_0_r, ppi8255_0_w)
	AM_RANGE(0x06000, 0x06001) AM_READ(input_port_0_r) /* esw */
	AM_RANGE(0x08000, 0x08000) AM_READWRITE(apache3_ym2151_status_r, YM2151_register_port_0_w)
	AM_RANGE(0x08001, 0x08001) AM_READWRITE(apache3_ym2151_status_r, apache3_ym2151_data_w)
	AM_RANGE(0x0a000, 0x0a000) AM_READWRITE(OKIM6295_status_0_r, OKIM6295_data_0_w)
	AM_RANGE(0x0e000, 0x0e007) AM_READWRITE(apache3_adc_r, apache3_adc_w)
	AM_RANGE(0xf0000, 0xfffff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(apache3_z80_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x1fff) AM_RAM AM_BASE(&apache3_z80_ram)
	AM_RANGE(0x8000, 0xffff) AM_WRITE(apache3_road_x_w)
ADDRESS_MAP_END

INPUT_PORTS_START(apache3)
	PORT_START /* IN0 */
	PORT_SERVICE(0x01, IP_ACTIVE_LOW)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Trigger")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Power")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Missile")

	PORT_START /* STICK_X */
	PORT_BIT(0xff, 0x7f, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(15) PORT_PLAYER(1)

	PORT_START /* STICK_Y */
	PORT_BIT(0xff, 0x7f, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(15) PORT_PLAYER(1)

	PORT_START /* THROTTLE */
	PORT_BIT(0xff, 0x7f, IPT_AD_STICK_Z) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(79) PORT_REVERSE

	PORT_START /* VR1 */
	PORT_ADJUSTER(100, "VR1")

	PORT_START /* DSW, low byte */
	PORT_DIPNAME(0x03, 0x00, DEF_STR(Lives)) PORT_DIPLOCATION("SW2:1,2")
	PORT_DIPSETTING(0x00, "3")
	PORT_DIPSETTING(0x01, "4")
	PORT_DIPSETTING(0x02, "5")
	PORT_DIPSETTING(0x03, "6")
	PORT_DIPNAME(0x0c, 0x00, DEF_STR(Difficulty)) PORT_DIPLOCATION("SW2:3,4")
	PORT_DIPSETTING(0x04, DEF_STR(Easy))
	PORT_DIPSETTING(0x00, DEF_STR(Normal))
	PORT_DIPSETTING(0x08, DEF_STR(Hard))
	PORT_DIPSETTING(0x0c, DEF_STR(Hardest))
	PORT_DIPNAME(0x10, 0x00, DEF_STR(Demo_Sounds))
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("SW2:6") /* Listed as "Always On" */
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "Use Throttle") PORT_DIPLOCATION("SW2:7")
	PORT_DIPSETTING(0x00, DEF_STR(No))
	PORT_DIPSETTING(0x40, DEF_STR(Yes))
	PORT_DIPNAME(0x80, 0x00, "Disable Coins") PORT_DIPLOCATION("SW2:8")
	PORT_DIPSETTING(0x00, DEF_STR(No))
	PORT_DIPSETTING(0x80, DEF_STR(Yes))

	PORT_START /* DSW, high byte */
	PORT_DIPNAME(0x07, 0x00, DEF_STR(Coinage)) PORT_DIPLOCATION("SW1:1,2,3")
	PORT_DIPSETTING(0x02, DEF_STR(3C_1C))
	PORT_DIPSETTING(0x01, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x07, DEF_STR(3C_2C))
	PORT_DIPSETTING(0x00, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x06, DEF_STR(2C_3C))
	PORT_DIPSETTING(0x03, DEF_STR(1C_2C))
	PORT_DIPSETTING(0x04, DEF_STR(1C_5C))
	PORT_DIPSETTING(0x05, DEF_STR(1C_6C))
	PORT_DIPNAME(0x08, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("SW1:4") /* Manual only shows a 3-Way dip box, so 4-8 are unknown */
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x10, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x20, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x40, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Test)) PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
INPUT_PORTS_END

static const gfx_layout apache3_textlayout =
{
	8, 8,
	RGN_FRAC(1, 3),
	3,
	{ RGN_FRAC(2, 3), RGN_FRAC(1, 3), RGN_FRAC(0, 3) },
	{ 0, 1, 2, 3, 4, 5, 6, 7 },
	{ 0 * 8, 1 * 8, 2 * 8, 3 * 8, 4 * 8, 5 * 8, 6 * 8, 7 * 8 },
	8 * 8
};

static const gfx_layout apache3_spritelayout =
{
	8, 8,
	RGN_FRAC(1, 1),
	4,
	{ 0, 1, 2, 3 },
	{ 8, 12, 0, 4, 24, 28, 16, 20 },
	{ 0 * 32, 1 * 32, 2 * 32, 3 * 32, 4 * 32, 5 * 32, 6 * 32, 7 * 32 },
	32 * 8
};

/* the sprites are drawn with the CLUT pens, not with the colors of the gfx elements */
static const gfx_decode apache3_gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0, &apache3_textlayout, 768, 16 },
	{ REGION_GFX2, 0, &apache3_spritelayout, 0, 1 },
	{ REGION_GFX3, 0, &apache3_spritelayout, 0, 1 },
	{ -1 } /* end of array */
};

static void apache3_sound_irq(int state)
{
	cpunum_set_input_line(2, 0, state);
}

static struct YM2151interface apache3_ym2151_interface =
{
	apache3_sound_irq
};

static INTERRUPT_GEN(apache3_interrupt)
{
	cpunum_set_input_line_and_vector(0, 0, HOLD_LINE, 0xc8 / 4); /* VBL */
}

static void apache3_68000_reset(void)
{
	/* the RESET instruction of the 68000 starts the Z80 program it has loaded */
	cpunum_set_input_line(3, INPUT_LINE_RESET, PULSE_LINE);
}

static MACHINE_RESET(apache3)
{
	/* the Z80 has no ROM: it waits in reset until the 68000 has loaded its program */
	cpunum_set_input_line(3, INPUT_LINE_RESET, ASSERT_LINE);
	cpunum_set_info_fct(1, CPUINFO_PTR_M68K_RESET_CALLBACK, (genf*)apache3_68000_reset);
}

static MACHINE_START(apache3)
{
	state_save_register_global_array(apache3_clut_pen);
	state_save_register_global(apache3_ym2151_busy_end);

	return 0;
}

static MACHINE_DRIVER_START(apache3)

	/* basic machine hardware */
	MDRV_CPU_ADD(V30, CLOCK_1 / 2)
	MDRV_CPU_PROGRAM_MAP(apache3_v30_map, 0)
	MDRV_CPU_VBLANK_INT(apache3_interrupt, 1)

	MDRV_CPU_ADD(M68000, CLOCK_2 / 4)
	MDRV_CPU_PROGRAM_MAP(apache3_68000_map, 0)
	MDRV_CPU_VBLANK_INT(irq4_line_hold, 1)

	MDRV_CPU_ADD(V20, CLOCK_1 / 2)
	MDRV_CPU_PROGRAM_MAP(apache3_v20_map, 0)

	MDRV_CPU_ADD(Z80, CLOCK_2 / 8)
	MDRV_CPU_PROGRAM_MAP(apache3_z80_map, 0)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 1)

	/* the game programs the HD6445 for 50 x 35 characters of 8 x 8 (400 x 280), 40 x 30 visible */
	MDRV_FRAMES_PER_SECOND((double)(CLOCK_2 / 8) / (400 * 280))
	MDRV_VBLANK_DURATION(2560) /* 40 lines of 64 usec */
	MDRV_INTERLEAVE(108) /* 6000 Hz */

	MDRV_MACHINE_START(apache3)
	MDRV_MACHINE_RESET(apache3)
	MDRV_NVRAM_HANDLER(generic_0fill)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_RGB_DIRECT)
	MDRV_SCREEN_SIZE(40 * 8, 30 * 8)
	MDRV_VISIBLE_AREA(0 * 8, 40 * 8 - 1, 0 * 8, 30 * 8 - 1)
	MDRV_GFXDECODE(apache3_gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(2048)

	MDRV_VIDEO_START(apache3)
	MDRV_VIDEO_UPDATE(apache3)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(YM2151, CLOCK_1 / 4)
	MDRV_SOUND_CONFIG(apache3_ym2151_interface)
	MDRV_SOUND_ROUTE(0, "left", 0.45)
	MDRV_SOUND_ROUTE(1, "right", 0.45)

	MDRV_SOUND_ADD(OKIM6295, CLOCK_1 / 4 / 2 / 132)
	MDRV_SOUND_CONFIG(okim6295_interface_region_1) /* pin 7 high */
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 0.75)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "right", 0.75)
MACHINE_DRIVER_END

#define APACHE3_COMMON_ROMS \
	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68000 sub cpu */ \
	ROM_LOAD16_BYTE("ap-19c.80", 0x000001, 0x10000, CRC(0908e468) SHA1(a2d725993bd4cd5425468736154fd3dd9dd7b060)) \
	ROM_LOAD16_BYTE("ap-21c.97", 0x000000, 0x10000, CRC(38a056fb) SHA1(67c8ae58670cebde0771854e1fb5fc2eb2543ecc)) \
	ROM_LOAD16_BYTE("ap-20a.89", 0x040001, 0x20000, CRC(92d24b5e) SHA1(1ea270d46a607e47b7e0961b532316aa05dc8f4e)) \
	ROM_LOAD16_BYTE("ap-22a.105", 0x040000, 0x20000, CRC(a8458a92) SHA1(43674731c2e9962c2bfbb73a85484cf03d6be223)) \
 \
	ROM_REGION(0x100000, REGION_CPU3, 0) /* 64k code for sound V20 */ \
	ROM_LOAD("ap-27d.151", 0x0f0000, 0x10000, CRC(294b4d79) SHA1(2b03418a12a2aaf3919b98161d8d0ce6ae29a2bb)) \
 \
	ROM_REGION(0x100000, REGION_GFX2, 0) /* sprites, low bank */ \
	ROM_LOAD32_BYTE("ap-00c.15", 0x000000, 0x20000, CRC(ad1ddc2b) SHA1(81f64663c4892ab5fb0e2dc99513dbfee73f15b8)) \
	ROM_LOAD32_BYTE("ap-01c.22", 0x000001, 0x20000, CRC(6286ff00) SHA1(920da4a3a441dbf54ad86c0f4fb6f47a867e9cda)) \
	ROM_LOAD32_BYTE("ap-04c.58", 0x000002, 0x20000, CRC(dc6d55e4) SHA1(9f48f8d6aa1a329a71913139a8d5a50d95a9b9e5)) \
	ROM_LOAD32_BYTE("ap-05c.65", 0x000003, 0x20000, CRC(2e6e495f) SHA1(af610f265da53735b20ddc6df1bda47fc54ee0c3)) \
	ROM_LOAD32_BYTE("ap-02c.34", 0x080000, 0x20000, CRC(af4ee7cb) SHA1(4fe2361b7431971b07671f145abf1ea5861d01db)) \
	ROM_LOAD32_BYTE("ap-03c.46", 0x080001, 0x20000, CRC(60ab495c) SHA1(18340d4fba550495b1e52f8023a0a2ec6349dfeb)) \
	ROM_LOAD32_BYTE("ap-06c.71", 0x080002, 0x20000, CRC(0ea90e55) SHA1(b16d6b8be4853797507d3e5c933a9dd1d451308e)) \
	ROM_LOAD32_BYTE("ap-07c.75", 0x080003, 0x20000, CRC(ba685543) SHA1(140a2b708d4e4de4d207fc2c4a96a5cab8639988)) \
 \
	ROM_REGION(0x100000, REGION_GFX3, 0) /* sprites, high bank */ \
	ROM_LOAD32_BYTE("ap-08c.14", 0x000000, 0x20000, CRC(6437b580) SHA1(2b2ba42add18bbec04fbcf53645a8d44b972e26a)) \
	ROM_LOAD32_BYTE("ap-09c.21", 0x000001, 0x20000, CRC(54d18ef9) SHA1(40ebc6ea49b2a501fe843d60bec8c32d07f2d25d)) \
	ROM_LOAD32_BYTE("ap-12c.57", 0x000002, 0x20000, CRC(f95cf5cf) SHA1(ce373c648cbf3e4863bbc3a1175efe065c75eb13)) \
	ROM_LOAD32_BYTE("ap-13c.64", 0x000003, 0x20000, CRC(67a248c3) SHA1(cc945f7cfecaaab5075c1a3d202369b070d4c656)) \
	ROM_LOAD32_BYTE("ap-10c.33", 0x080000, 0x20000, CRC(74418df4) SHA1(cc1206b10afc2de919b2fb9899486122d27290a4)) \
	ROM_LOAD32_BYTE("ap-11c.45", 0x080001, 0x20000, CRC(195bf78e) SHA1(c3c472f3c4244545b89491b6ebec4f838a6bbb73)) \
	ROM_LOAD32_BYTE("ap-14c.70", 0x080002, 0x20000, CRC(58f7fe16) SHA1(a5b87b42b85808c226df0d2a7b7cdde12d474a41)) \
	ROM_LOAD32_BYTE("ap-15c.74", 0x080003, 0x20000, CRC(1ffd5496) SHA1(25efb568957fc9441a40a7d64cc6afe1a14b392b))

#define APACHE3_SOUND_PROM_ROMS \
	ROM_REGION(0x40000, REGION_SOUND1, 0) /* ADPCM samples */ \
	ROM_LOAD("ap-28c.171", 0x000000, 0x20000, CRC(b349f0c2) SHA1(cb1ff1c0e784f669c87ab1eccd3b358950761b74)) \
	ROM_LOAD("ap-29c.176", 0x020000, 0x10000, CRC(b38fced3) SHA1(72f61a719f393957bcccf14687bfbb2e7a5f7aee)) \
 \
	ROM_REGION(0x200, REGION_PROMS, 0) /* Road stripe PROM */ \
	ROM_LOAD("am27s29.ic41", 0x000, 0x200, CRC(c981f1e0) SHA1(7d8492d9f4033ab3734c09ee23016a0b210648b5))

ROM_START(apache3)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* v30 main cpu */
	ROM_LOAD16_BYTE("ap-25f.125", 0x0a0001, 0x10000, CRC(3c7530f4) SHA1(9f7b58a3abddbdc3081ba9dfc1732406eb8c1752))
	ROM_LOAD16_BYTE("ap-26f.133", 0x0a0000, 0x10000, CRC(2955997f) SHA1(86e37def923d9cf4eb33e7979118ec6f1ef62678))
	ROM_LOAD16_BYTE("ap-23f.110", 0x0e0001, 0x10000, CRC(d7077149) SHA1(b08f5a9ee03641c20bdd5e5c9671a22c740150c6))
	ROM_LOAD16_BYTE("ap-24f.118", 0x0e0000, 0x10000, CRC(0bdef11b) SHA1(ed687600962ed2ca3a8e67cbd84fa5486778eade))

	APACHE3_COMMON_ROMS

	ROM_REGION(0x18000, REGION_GFX1, ROMREGION_DISPOSE) /* text */
	ROM_LOAD("ap-18d.73", 0x000000, 0x8000, CRC(55e664bf) SHA1(505bec8b5ff3f9fa2c5fb1213d54683347905be1))
	ROM_LOAD("ap-17d.68", 0x008000, 0x8000, CRC(6199afe4) SHA1(ad8c0ed6c33d984bb29c89f2e7fc7e5a923cefe3))
	ROM_LOAD("ap-16d.63", 0x010000, 0x8000, CRC(f115656d) SHA1(61798858dc0172192d89e666696b2c7642756899))

	APACHE3_SOUND_PROM_ROMS
ROM_END

ROM_START(apache3a)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* v30 main cpu */
	ROM_LOAD16_BYTE("ap-25c.125", 0x0a0001, 0x10000, CRC(7bc496a6) SHA1(5491d06181d729407e975b85a8715fdc3b489c67))
	ROM_LOAD16_BYTE("ap-26c.133", 0x0a0000, 0x10000, CRC(9393a470) SHA1(00376f7a545629a83eb5a90b9d1685a68430e4ce))
	ROM_LOAD16_BYTE("ap-23e.110", 0x0e0001, 0x10000, CRC(3e465b8e) SHA1(dfd009221974eb43263dd3f4f80f39bb32c30ced)) /* hand written label:  23E   DD65 */
	ROM_LOAD16_BYTE("ap-24e.118", 0x0e0000, 0x10000, CRC(1ef746f2) SHA1(31d77bd954ea6cc00cac40a3a514281da371030b)) /* hand written label:  24E   E2A2 */

	APACHE3_COMMON_ROMS

	ROM_REGION(0x18000, REGION_GFX1, ROMREGION_DISPOSE) /* text */
	ROM_LOAD("ap-18e.73", 0x000000, 0x10000, CRC(d7861a26) SHA1(b1a1e089a293a5536d342c9edafbea303f4f128c))
	ROM_LOAD("ap-16e.63", 0x008000, 0x10000, CRC(d3251965) SHA1(aef4f58a6f773060434abda9d7f5f003693577bf))
	ROM_LOAD("ap-17e.68", 0x008000, 0x08000, CRC(4509c2ed) SHA1(97a6a6710e83aca212ce43d06c3f26c35f9782b8))

	APACHE3_SOUND_PROM_ROMS
ROM_END

ROM_START(apache3b)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* v30 main cpu */
	ROM_LOAD16_BYTE("ap-25c.125", 0x0a0001, 0x10000, CRC(7bc496a6) SHA1(5491d06181d729407e975b85a8715fdc3b489c67))
	ROM_LOAD16_BYTE("ap-26c.133", 0x0a0000, 0x10000, CRC(9393a470) SHA1(00376f7a545629a83eb5a90b9d1685a68430e4ce))
	ROM_LOAD16_BYTE("ap-23g.110", 0x0e0001, 0x10000, CRC(0ab485e4) SHA1(d8d0695312732c31cedcb1c298810a6793835e80)) /* Kana Corporation license program ROMs */
	ROM_LOAD16_BYTE("ap-24g.118", 0x0e0000, 0x10000, CRC(6348e196) SHA1(6be537491a56a28b62981cae6db8dfc4eb2fece2)) /* Kana Corporation license program ROMs */

	APACHE3_COMMON_ROMS

	ROM_REGION(0x18000, REGION_GFX1, ROMREGION_DISPOSE) /* text */
	ROM_LOAD("ap-18e.73", 0x000000, 0x10000, CRC(d7861a26) SHA1(b1a1e089a293a5536d342c9edafbea303f4f128c))
	ROM_LOAD("ap-16e.63", 0x008000, 0x10000, CRC(d3251965) SHA1(aef4f58a6f773060434abda9d7f5f003693577bf))
	ROM_LOAD("ap-17e.68", 0x008000, 0x08000, CRC(4509c2ed) SHA1(97a6a6710e83aca212ce43d06c3f26c35f9782b8))

	APACHE3_SOUND_PROM_ROMS
ROM_END

static const ppi8255_interface apache3_ppi8255_intf =
{
	1, /* no ports connected */
	{ 0 }, { 0 }, { 0 },
	{ 0 }, { 0 }, { 0 }
};

static DRIVER_INIT(apache3)
{
	apache3_control_word = 0;
	apache3_rot_idx = 0;
	apache3_road_z = 0;
	apache3_adc_channel = 0;
	memset(apache3_rotate_ctrl, 0, sizeof(apache3_rotate_ctrl));
	memset(apache3_road_x_ram, 0, sizeof(apache3_road_x_ram));

	ppi8255_init(&apache3_ppi8255_intf);

	state_save_register_global(apache3_control_word);
	state_save_register_global(apache3_rot_idx);
	state_save_register_global_array(apache3_rotate_ctrl);
	state_save_register_global_array(apache3_road_x_ram);
	state_save_register_global(apache3_road_z);
	state_save_register_global(apache3_adc_channel);

	/* TODO: ym2151_set_port_write_handler for CT1/CT2 outputs */
}

GAME(1988, apache3, 0, apache3, apache3, apache3, ROT0, "Tatsumi", "Apache 3 (rev F)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE) /* Rev F CPU code */
GAME(1988, apache3a, apache3, apache3, apache3, apache3, ROT0, "Tatsumi", "Apache 3 (rev E)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE) /* Rev C & E CPU code */
GAME(1988, apache3b, apache3, apache3, apache3, apache3, ROT0, "Tatsumi (Kana Corporation license)", "Apache 3 (Kana Corporation license, rev G)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE) /* Rev C & G CPU code */

