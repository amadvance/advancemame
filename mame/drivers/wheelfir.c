// license:BSD-3-Clause
// copyright-holders:Tomasz Slanina, Marcos Hernández
/*
 * Wheels & Fire
 *
 * Original driver by Tomasz Slanina.
 * The video model and the blitter rewritten from the games' use of the hardware by Marcos
 * Hernández, in collaboration, within MS-DOS Club's TCH preservation project
 * (github.com/MS-DOS-Club/tch-blitter).
 *
 * The Wheels & Fire PCB:
 * ----------------------------------
 * Produttore  TCH
 * N.revisione E133
 *
 * CPU
 *
 * 2x MC68HC000FN16
 *
 * 2x TPC1020BFN-084C
 * 1x BT478KPJ50-615-9132F
 * 1x S9530AG-ADC0808-CCV
 * 1x oscillator 32.000000MHz
 * 1x ST93C46 EEPROM
 *
 * ROMs
 *
 * 12x TMS27C040
 *
 * 1x GAL16V8QS
 * 2x GAL22V10
 *
 * Note
 *
 * 1x JAMMA connector
 * 1x VGA connector - Used to link 2 PCBs together
 * 2x trimmer (volume)
 *
 * ----
 *
 * Main 68000 interrupts:
 * - level 1: the blitter, a level asserted while it is idle and when a blit completes, cleared
 *   by the arming write; the games pace their blit chain with their own interrupt mask
 * - level 3: vblank
 * - level 5: the line counter loaded at 0x7a0000, counting the 256 scanned lines (not the vblank
 *   ones) and only while bit 5 of the byte at 0x7c0000 is set; it clocks the sound streamer (one
 *   word per line to the sub CPU) and the road's per-line scroll
 *
 * Sub 68000: level 1 on every line, the 15625 Hz rate the sound mixer counts against.
 *
 * The blitter (register map in blit_w):
 * - armed by writing 0x0000 to word 15, fired by writing 0xffff
 * - transparency is selected by writing word 12 (transparent) or word 13 (opaque), reset by
 *   the arming write
 * - word 14 makes the command a fill of the band of rows it declares, edge to edge of the
 *   plane; word 7 bit 2 reads the source and bit 3 writes index 0 too (both: a colour fill,
 *   bit 3 alone: an erase that walks its destination in columns)
 * - a page above the ROM opens the direct-write channel: the command defines a window, and the
 *   low byte of word 6 streams pixels into it
 * - two 512x512 planes, both wrapping: a scrolled background, with a per-line vertical scroll
 *   for the road, and a sprite plane of two 256-line pages, one displayed while the game draws
 *   into the other
 * - the zoom is two counters per axis: a repeat field of n reads one source pixel of every n - 1
 *   twice, a stall field of n drops one write of every n + 1 (0 is idle), and a clock bit halves
 *   or doubles the result, which spans 25% to 400%
 *
 * The field is derived from the 32 MHz crystal: 512 pixels by 312 lines, a 15625 Hz line rate.
 *
 * TODO:
 * - the zoom counters' starting phase, and what bit 5 of each field does, are not known
 * - a zoomed blit stopping one step short of its endpoint, and a 1:1 vertical blit skipping its
 *   first source row, are fitted to the games' output
 * - DISPLAY_LAG_LINES is fitted to Wheels & Fire; the write for screen line 251 lands after the
 *   frame is drawn
 * - Wheels & Fire's race shows two rows of ground fill above its horizon, and the width its road
 *   starts at is not confirmed
 * - how the board acknowledges a line-counter request is not known
 * - no layer enable is identified, so both planes are always composed
 * - word 4's low byte, with its bit 8 in word 8, is written by the games and read by nothing
 * - the link between two cabinets (0x7c0000) is not emulated
 */

/*
 * Differences from MAME:
 *
 * Only Wheels & Fire and Power Ball are included, not the Kong Ball and Radical Enduro
 * prototypes of the same board.
 *
 * Only the steering wheel cabinet of Wheels & Fire is emulated: MAME's joystick cabinet setting
 * needs input conditions on the control bits, which the 0.106 input system lacks. The joystick
 * directions of the first player are unused, as in MAME's default steering wheel setting.
 *
 * The gear of Wheels & Fire is drawn on the screen with draw_gear_indicator(), because MAME
 * shows the shifter with layout artwork that is not available here.
 *
 * The 0.106 68000 interface keeps a single interrupt level and clearing any line drops it to
 * zero, so the pending levels are tracked here and the highest one is presented (see
 * wheelfir_update_irq()).
 *
 * The 312 lines of the field are clocked by a 312 per frame interrupt of the main CPU, which
 * also gives the current line, instead of a scanline timer of the screen. The ADC0808, the
 * RAMDAC, the sound latch and the DACs are emulated in the driver. The planes are 8 bit, and
 * the graphics region is 8 MB instead of 16 MB, enough for all the pages below the direct-write
 * channel.
 *
 * The buttons of Wheels & Fire start from the first one, instead of
 * skipping the ones that in MAME have the same default keys of the
 * pedals, because here the pedals are on the triggers of the gamepad.
 */

#include "driver.h"
#include "cpu/m68000/m68k.h"
#include "machine/eeprom.h"
#include "sound/dac.h"

#define NUM_SCANLINES 256 /* the scanned lines, the games clip their sprites to 0..255 */
#define NUM_VBLANK_LINES 56 /* the rest of the 312-line field */
#define TOTAL_LINES (NUM_SCANLINES + NUM_VBLANK_LINES)
#define VISIBLE_LINES 252 /* of the 256 scanned, the lines shown */
#define VISIBLE_COLUMNS 336 /* the width the games clip to */
#define DISPLAY_LAG_LINES 1 /* how far the screen runs behind the line counter, fitted (see the TODO) */
#define PIXELS_PER_LINE 512
#define MASTER_CLOCK 32000000 /* the board's only crystal */
#define LAYER_BG 0
#define LAYER_FG 1
#define NUM_COLORS 256
#define GFX_PAGE_BYTES (512 * 512) /* one 8-bit graphics page */
#define GFX_BYTES 0x800000 /* the graphics region, a power of two above the direct-write pages */
#define DIRECT_WRITE_PAGE 0x700000 /* the first page that names no ROM */

/* the two pens of the gear indicator, beyond the RAMDAC palette */
#define GEAR_PEN_LOW NUM_COLORS
#define GEAR_PEN_HIGH (NUM_COLORS + 1)

/* the flag bits of the blitter registers, by word (register map in blit_w) */
#define SRC_U_BIT8 0x0100 /* word 6: bit 8 of the source column */
#define SRC_V_BIT8 0x0200 /* word 6: bit 8 of the source row */
#define DST_X_FORWARD 0x0001 /* word 7: the destination walks with increasing x */
#define DST_Y_FORWARD 0x0002 /* word 7: and with increasing y */
#define READS_SOURCE 0x0004 /* word 7: the blit reads its graphic */
#define WRITES_ZERO 0x0008 /* word 7: the blit also writes index 0 */
#define DST_PLANE_BG 0x0010 /* word 7: destination plane, set = background */
#define DST_X_BIT8 0x0040 /* word 7: bit 8 of the destination x0 */
#define DST_Y_BIT8 0x0080 /* word 7: bit 8 of the destination y0 */
#define VISIBLE_PAGE 0x0020 /* word 8: the sprite page displayed */
#define SCROLL_X_BIT8 0x0040 /* word 8: bit 8 of the background scroll x */
#define SCROLL_Y_BIT8 0x0080 /* word 8: bit 8 of the background scroll y */
#define SRC_U_FORWARD 0x4000 /* word 8: the source walks with increasing u */
#define SRC_V_FORWARD 0x8000 /* word 8: and with increasing v */
#define DST_X1_BIT8 0x0004 /* word 9: bit 8 of the destination x1 */
#define DST_Y1_BIT8 0x0008 /* word 9: bit 8 of the destination y1 */

/* the zoom of one axis (see the top comment): the period of each counter, 0 when it is idle */
struct axis_scale {
	int stall_period;
	int repeat_period;
	int clock_halve;
	int clock_double;
};

static UINT16 blitter_data[16];

/* the two 512x512 planes, LAYER_BG and LAYER_FG */
static UINT8 planes[2][512 * 512];

/*
 * The sprite plane page the game selected on line 0 of the frame, the half displayed. Word 8 is
 * rewritten by every blit, and from line 1 on the road writer reuses it without the page bit,
 * so it is sampled here.
 */
static UINT8 page_at_line0;
/* 0xffff was written to word 14 since the last arming: the next trigger is a fill, not a blit */
static UINT8 word14_fill;
static UINT8 blit_opaque; /* the last mode write since the arming selected opaque */

static INT32 direct_write_x0;
static INT32 direct_write_x1;
static INT32 direct_write_y0;
static INT32 direct_write_y1;
static INT32 direct_write_idx;
/* the plane the direct-write channel streams into: the plane bit of the command that opened it */
static INT32 direct_write_layer;

static INT16 scanline_cnt;
static UINT8 counter_enabled;

/*
 * The 9-bit background scroll, latched when the game writes the Y byte. Its bit 8s live in
 * word 8, which every blit rewrites, so they are captured with the coordinates.
 */
static INT32 scroll_x_latched;
static INT32 scroll_y_latched;
static INT32 current_yscroll;

/* the line of the field being scanned, 0..311, the first 256 are the scanned ones */
static INT32 current_line;

static UINT8 irq_pending; /* the pending levels of the main CPU, a bit for each */

static UINT8 adc_channel;
static UINT8 adc_value;
static UINT8 adc_eoc; /* the end of conversion flip-flop, cleared by reading the result */

static UINT8 ramdac_index;
static UINT8 ramdac_component;
static UINT8 ramdac_palram[3][256];

static UINT16 sound_latch;

static int has_gear_shifter; /* set by the driver init of the games with the gear shifter */

/*
 * Present the highest pending level to the main CPU. The blitter level 1 is held for most of
 * the time, while the vblank and the line counter come on top of it: with the single level of
 * the 0.106 68000 interface, acknowledging one of them would otherwise also drop the blitter
 * level, and the game would wait forever for its next blit interrupt.
 */
static void wheelfir_update_irq(void)
{
	if (irq_pending & (1 << 5))
		cpunum_set_input_line(0, 5, ASSERT_LINE);
	else if (irq_pending & (1 << 3))
		cpunum_set_input_line(0, 3, ASSERT_LINE);
	else if (irq_pending & (1 << 1))
		cpunum_set_input_line(0, 1, ASSERT_LINE);
	else
		cpunum_set_input_line(0, 1, CLEAR_LINE);
}

static void wheelfir_set_irq(int level, int state)
{
	if (state)
		irq_pending |= 1 << level;
	else
		irq_pending &= ~(1 << level);
	wheelfir_update_irq();
}

/* the vblank and the line counter are held until acknowledged, the blitter level stays up */
static int wheelfir_irq_callback(int line)
{
	if (line == 3 || line == 5) {
		irq_pending &= ~(1 << line);
		wheelfir_update_irq();
	}

	return M68K_INT_ACK_AUTOVECTOR;
}

/* the 9-bit background scroll the registers hold, bit 8 from word 8 */
static int scroll_x_registers(void)
{
	return (blitter_data[0xa] & 0x00ff) | ((blitter_data[0x8] & SCROLL_X_BIT8) ? 0x100 : 0);
}

static int scroll_y_registers(void)
{
	return (blitter_data[0xb] & 0x00ff) | ((blitter_data[0x8] & SCROLL_Y_BIT8) ? 0x100 : 0);
}

/* a repeat field of 1 would never advance the source, so it is treated as idle */
static void decode_scale(struct axis_scale* scale, int stall, int repeat, int clock_halve, int clock_double)
{
	scale->stall_period = stall ? stall + 1 : 0;
	scale->repeat_period = repeat > 1 ? repeat - 1 : 0;
	scale->clock_halve = clock_halve;
	scale->clock_double = clock_double;
}

static int scale_identity(const struct axis_scale* scale)
{
	return !scale->stall_period && !scale->repeat_period && !scale->clock_halve && !scale->clock_double;
}

/* each source pixel read moves the write position on once, but a move is lost when the stall counter wraps */
static void scale_move(const struct axis_scale* scale, int* stall, int* written)
{
	if (scale->stall_period && ++*stall == scale->stall_period)
		*stall = 0;
	else
		++*written;
}

/**
 * The source walk of one axis: each source pixel read moves the write position on once, twice
 * when the repeat counter wraps, and a move is lost when the stall counter wraps; the clock bit
 * halves or doubles the position. Each destination step takes the first source pixel to reach it.
 */
static void source_map(const struct axis_scale* scale, int steps, int* src)
{
	int x = 0, written = 0, repeat = 0, stall = 0;
	int d;

	for (d = 0; d <= steps; ++d) {
		while ((scale->clock_halve ? (written >> 1) : scale->clock_double ? (written << 1) : written) < d) {
			++x;
			scale_move(scale, &stall, &written);
			if (scale->repeat_period && ++repeat == scale->repeat_period) {
				repeat = 0;
				scale_move(scale, &stall, &written);
			}
		}
		src[d] = x;
	}
}

static void do_blit(void)
{
	const UINT8* rom = memory_region(REGION_GFX1);
	int src_u0, src_v0, dst_x0, dst_y0, dst_x1, dst_y1;
	int page, fill_band, writes_zero, erase, opaque, inclusive;
	int x_dst_step, y_dst_step, u_src_step, v_src_step;
	int vpage, steps_x, steps_y, y, step_y;
	struct axis_scale scale_u, scale_v;
	int ident_u, ident_v;
	int src_u[512], src_v[512];
	UINT8* plane;

	/*
	 * The blitter IRQ is a held level: up when a blit completes, down at the arming write. The game
	 * paces the chain with its own mask (#$2000 opens it, #$2100 closes it), one blit per interrupt.
	 */
	wheelfir_set_irq(1, 1);

	src_u0 = (blitter_data[0] >> 8) + ((blitter_data[6] & SRC_U_BIT8) ? 256 : 0);
	src_v0 = (blitter_data[2] >> 8) + ((blitter_data[6] & SRC_V_BIT8) ? 256 : 0);

	dst_x0 = (blitter_data[0] & 0xff) + ((blitter_data[7] & DST_X_BIT8) ? 256 : 0);
	dst_y0 = (blitter_data[2] & 0xff) + ((blitter_data[7] & DST_Y_BIT8) ? 256 : 0);

	dst_x1 = (blitter_data[1] & 0xff) + ((blitter_data[9] & DST_X1_BIT8) ? 256 : 0);
	dst_y1 = (blitter_data[3] & 0xff) + ((blitter_data[9] & DST_Y1_BIT8) ? 256 : 0);

	/* a word 14 fill clears the band of rows it declares, edge to edge of the plane; one naming no ROM page draws nothing */
	page = (blitter_data[6] >> 10) * GFX_PAGE_BYTES;
	fill_band = word14_fill && page < DIRECT_WRITE_PAGE;
	if (word14_fill && !fill_band)
		return;

	/*
	 * Word 7 bits 0 and 1 are the destination walk (set = increasing), word 8 bits 14 and 15 the
	 * source walk: a mirror is a backward destination under a forward source.
	 */
	x_dst_step = (blitter_data[7] & DST_X_FORWARD) ? 1 : -1;
	y_dst_step = (blitter_data[7] & DST_Y_FORWARD) ? 1 : -1;

	/* bit 3 alone is an erase: it writes zeros and walks its destination in columns */
	writes_zero = (blitter_data[7] & WRITES_ZERO) != 0;
	erase = writes_zero && !(blitter_data[7] & READS_SOURCE);

	u_src_step = (blitter_data[8] & SRC_U_FORWARD) ? 1 : -1;
	v_src_step = (blitter_data[8] & SRC_V_FORWARD) ? 1 : -1;

	/* the source set to a page above the ROM opens the direct write to the framebuffer */
	if (page >= DIRECT_WRITE_PAGE) {
		direct_write_x0 = dst_x0;
		direct_write_x1 = dst_x1;
		direct_write_y0 = dst_y0;
		direct_write_y1 = dst_y1;
		direct_write_idx = 0;
		/* the channel writes to the plane selected by the blit's plane bit */
		direct_write_layer = (blitter_data[7] & DST_PLANE_BG) ? LAYER_BG : LAYER_FG;
		return;
	}

	dst_x0 &= 0x1ff;
	dst_x1 &= 0x1ff;
	dst_y0 &= 0x1ff;
	dst_y1 &= 0x1ff;

	vpage = (blitter_data[7] & DST_PLANE_BG) ? LAYER_BG : LAYER_FG;
	plane = planes[vpage];

	/* the height is counted on the torus: the screen clear on a transition arrives as y=511..510, 512 rows going round */
	if (fill_band) {
		int rows = ((dst_y1 - dst_y0) & 0x1ff) + 1;
		int end = dst_y0 + rows - 1;
		memset(plane + dst_y0 * 512, 0, ((end < 511 ? end : 511) - dst_y0 + 1) * 512);
		if (end > 511)
			memset(plane, 0, (end - 511) * 512);
		return;
	}

	if (erase) {
		int t;
		t = dst_x0; dst_x0 = dst_y0; dst_y0 = t;
		t = dst_x1; dst_x1 = dst_y1; dst_y1 = t;
		t = x_dst_step; x_dst_step = y_dst_step; y_dst_step = t;
	}

	/* each axis's stall and repeat fields and its two clock bits (register map in blit_w) */
	decode_scale(&scale_u,
		(blitter_data[0xa] >> 8) & 0x1f,
		(blitter_data[0xb] >> 8) & 0x1f,
		blitter_data[0x9] & 1, (blitter_data[0x8] >> 12) & 1);
	decode_scale(&scale_v,
		((blitter_data[0xb] >> 14) & 3) | (((blitter_data[0xc] >> 14) & 3) << 2) | (((blitter_data[0xa] >> 14) & 1) << 4),
		(blitter_data[0xc] >> 8) & 0x1f,
		(blitter_data[0x9] >> 1) & 1, (blitter_data[0x8] >> 13) & 1);
	ident_u = scale_identity(&scale_u);
	ident_v = scale_identity(&scale_v);

	/* 1:1 blits draw their endpoint, zoomed ones do not (fitted, see the TODO) */
	inclusive = ident_u && ident_v;

	/*
	 * Both planes wrap: the walk is counted with the 9-bit destination counters, which carry a walk
	 * past 511 onto row or column 0, so every write lands on the plane.
	 */
	steps_x = ((dst_x1 - dst_x0) * x_dst_step) & 0x1ff;
	steps_y = ((dst_y1 - dst_y0) * y_dst_step) & 0x1ff;

	/* each destination step's source offset, per zoomed axis */
	if (!ident_u)
		source_map(&scale_u, steps_x, src_u);
	if (!ident_v)
		source_map(&scale_v, steps_y, src_v);

	opaque = writes_zero || blit_opaque;

	y = dst_y0;
	step_y = 0;
	for (;;) {
		int x = dst_x0;
		int step_x = 0;
		/*
		 * at 1:1 vertically the first source row, a border the art carries, is skipped (fitted, see
		 * the TODO); at other scales, whether the board does the same is not known
		 */
		int yy = src_v0 + v_src_step * (ident_v ? step_y + 1 : src_v[step_y]);
		const UINT8* src_row = rom + ((page + (yy & 0x1ff) * 512) & (GFX_BYTES - 1));
		UINT8* row = plane + (y & 0x1ff) * 512;

		for (;;) {
			int xx = src_u0 + u_src_step * (ident_u ? step_x : src_u[step_x]);
			/* keep the source inside its own 512x512 page */
			int pix = erase ? 0 : src_row[xx & 0x1ff];

			if (pix || opaque)
				row[x & 0x1ff] = pix;

			if (step_x >= steps_x + (inclusive ? 0 : -1))
				break;
			++step_x;
			x += x_dst_step;
		}

		if (step_y >= steps_y + (inclusive ? 0 : -1))
			break;
		++step_y;
		y += y_dst_step;
	}
}

static void do_direct_write(UINT8 data)
{
	int direct_width = direct_write_x1 - direct_write_x0 + 1;
	int direct_height = direct_write_y1 - direct_write_y0 + 1;

	if (direct_width > 0 && direct_height > 0) {
		int x = direct_write_idx % direct_width + direct_write_x0;
		int y = (direct_write_idx / direct_width) % direct_height + direct_write_y0;

		if (x < 512 && y < 512)
			planes[direct_write_layer][y * 512 + x] = data;
	}

	++direct_write_idx;
}

/*
 * Blitter data format ( offset in words, offset in bytes )
 *
 * 0  0    uuuuuuuu   u = src_u0 bits 0-7
 *    1    xxxxxxxx   x = dest_x0 bits 0-7
 * 1  2    --------
 *    3    XXXXXXXX   X = dest_x1 bits 0-7
 * 2  4    vvvvvvvv   v = src_v0 bits 0-7
 *    5    yyyyyyyy   y = dest_y0 bits 0-7
 * 3  6    --------
 *    7    YYYYYYYY   Y = dest_y1 bits 0-7
 * 4  8    --------
 *    9    wwwwwwww   w = a 9-bit value's low byte, bit 8 in word 8 bit 0x10; the games write it, nothing here reads it
 * 5  a    --------
 *    b    --------
 * 6  c    ppppppvu   p = gfx page (six bits; 0x1c and above name no ROM and open the direct-write channel), v = src_v0 bit 8, u = src_u0 bit 8
 *    d    DDDDDDDD   D = direct bitmap/framebuffer write port
 * 7  e    --------
 *    f    yx-Ledff   y = dest_y0 bit 8, x = dest_x0 bit 8, L = dest layer (1 = background), e = writes index 0 too, d = reads the source
 *                    (e+d = colour fill, e alone = erase, which walks the destination in columns), ff = Y/X direction of the destination walk
 * 8 10    FFZzZzZz   FF = Y/X direction of the source walk, Z = y clock doubled, z = x clock doubled, Z = y repeat field bit 5, z = x repeat field bit 5, Z = y stall field bit 5, z = x stall field bit 5 (see the TODO)
 *   11    SsPW----   s = scroll x of back layer bit 8, S = scroll y of back layer bit 8, P = which page of the sprite plane is displayed, sampled on line 0, W = bit 8 of word 4's value
 * 9 12    --------
 *   13    ----YXZz   Y = dest_y1 bit 8, X = dest_x1 bit 8, Z = y clock halved, z = x clock halved
 * a 14    -Z-zzzzz   Z = y stall field bit 4, z = x stall field bits 0-4,
 *   15    ssssssss   s = scroll x of back layer
 * b 16    ZZ-zzzzz   Z = y stall field bits 0-1, z = x repeat field bits 0-4
 *   17    SSSSSSSS   S = scroll y of back layer
 * c 18    ZZ-ZZZZZ   Z = y stall field bits 2-3, Z = y repeat field bits 0-4
 *   19    tttttttt   t = a write here selects the transparent mode (index 0 is not written); the games write 0xff
 * d 1a    --------
 *   1b    oooooooo   o = a write here selects the opaque mode (index 0 is written); the games write 0xff
 * e 1c    FFFFFFFF
 *   1d    FFFFFFFF   F = 0xffff marks the next trigger as a fill: it clears the declared band of rows, edge to edge, to index 0
 * f 1e    TTTTTTTT
 *   1f    TTTTTTTT   T = trigger: 0x0000 arms the command (resets the mode latch and the fill mark, drops the IRQ line), 0xffff fires it
 */
static WRITE16_HANDLER(wheelfir_blit_w)
{
	/* the screen trails the line counter by DISPLAY_LAG_LINES: lines before the one this write reaches are final */
	if (current_line < NUM_SCANLINES)
		force_partial_update(current_line - 1 - DISPLAY_LAG_LINES);
	COMBINE_DATA(&blitter_data[offset]);

	if (offset == 0xe && blitter_data[0xe] == 0xffff)
		word14_fill = 1;

	/* a write reaching the low byte of word 12 selects transparent and of word 13 opaque; the arming write resets it */
	if (offset == 0xc && ACCESSING_LSB)
		blit_opaque = 0;
	if (offset == 0xd && ACCESSING_LSB)
		blit_opaque = 1;

	/* only a write of the low byte alone streams a pixel */
	if (offset == 0x6 && !ACCESSING_MSB) {
		do_direct_write(data & 0xff);
		return;
	}

	/* bit 8 of the scroll x is live in word 8: Wheels & Fire rewrites it without the coordinates */
	if (offset == 0x8 && !ACCESSING_MSB)
		scroll_x_latched = (scroll_x_latched & 0x0ff) | ((blitter_data[0x8] & SCROLL_X_BIT8) ? 0x100 : 0);

	/*
	 * The scroll is latched when the Y byte is written, which always follows the X, and the row
	 * counter loaded here advances one row per line from the screen line the write reaches; one
	 * written in vblank or on lines 0..DISPLAY_LAG_LINES is where the frame starts.
	 */
	if (offset == 0xb && !ACCESSING_MSB) {
		int line = current_line - DISPLAY_LAG_LINES;
		scroll_y_latched = scroll_y_registers();
		scroll_x_latched = scroll_x_registers();
		current_yscroll = scroll_y_latched - (line > 0 ? line : 0);
		return;
	}

	if (offset == 0xf) {
		if (blitter_data[0xf] == 0xffff) {
			do_blit();
		} else if (blitter_data[0xf] == 0x0000) {
			/* arming resets the mode and the fill mark and acknowledges the blitter: the held IRQ line drops here */
			blit_opaque = 0;
			word14_fill = 0;
			wheelfir_set_irq(1, 0);
		}
	}
}

VIDEO_START(wheelfir)
{
	palette_set_color(GEAR_PEN_LOW, 255, 0, 0);
	palette_set_color(GEAR_PEN_HIGH, 0, 255, 0);
	return 0;
}

VIDEO_UPDATE(wheelfir)
{
	const UINT8* bg = planes[LAYER_BG];
	/* the sprite plane is not scrolled, its displayed 256-line page is selected on line 0 */
	const UINT8* fg = planes[LAYER_FG] + page_at_line0 * 256 * 512;
	int x, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		const UINT8* bg_row = bg + ((y + current_yscroll) & 0x1ff) * 512;
		const UINT8* fg_row = fg + (y & 0x1ff) * 512;
		UINT16* dest = (UINT16*)bitmap->line[y];

		for (x = cliprect->min_x; x <= cliprect->max_x; ++x) {
			int pix = fg_row[x];
			dest[x] = pix ? pix : bg_row[(x + scroll_x_latched) & 0x1ff];
		}
	}

	/* the gear switch is active low, so a cleared bit selects high gear */
	if (has_gear_shifter && cliprect->max_y == Machine->visible_area.max_y)
		draw_gear_indicator(bitmap, &Machine->visible_area, (readinputport(0) & 0x10) == 0, Machine->pens[GEAR_PEN_LOW], Machine->pens[GEAR_PEN_HIGH]);
}

/* the BT478 RAMDAC: an index, then the red, green and blue bytes with the index advancing after the blue */
static WRITE16_HANDLER(ramdac_index_w)
{
	if (ACCESSING_LSB) {
		ramdac_index = data & 0xff;
		ramdac_component = 0;
	}
}

static WRITE16_HANDLER(ramdac_pal_w)
{
	if (ACCESSING_LSB) {
		ramdac_palram[ramdac_component][ramdac_index] = data & 0xff;
		palette_set_color(ramdac_index, ramdac_palram[0][ramdac_index], ramdac_palram[1][ramdac_index], ramdac_palram[2][ramdac_index]);
		if (++ramdac_component == 3) {
			ramdac_component = 0;
			++ramdac_index;
		}
	}
}

static WRITE16_HANDLER(scanline_cnt_w)
{
	COMBINE_DATA((UINT16*)&scanline_cnt);
}

static READ16_HANDLER(control_r)
{
	/* bit 5 is the link receiver's status: at 1, nothing pending, a cabinet with no partner */
	return (0x20 | (EEPROM_read_bit() << 7)) << 8;
}

static WRITE16_HANDLER(control_w)
{
	/* the low byte is the link's data byte to a second cabinet, which is not emulated */
	if (ACCESSING_MSB) {
		int was_enabled = counter_enabled;

		data >>= 8;
		/* in the order of MAME, as the clock edge sees the chip select of the previous write */
		EEPROM_write_bit(data & 0x02);
		EEPROM_set_clock_line((data & 0x01) ? ASSERT_LINE : CLEAR_LINE);
		EEPROM_set_cs_line((data & 0x04) ? CLEAR_LINE : ASSERT_LINE);

		/* bit 5 enables the line counter; clearing it withdraws a pending level-5 request */
		counter_enabled = (data & 0x20) != 0;
		if (was_enabled && !counter_enabled)
			wheelfir_set_irq(5, 0);
	}
}

static WRITE16_HANDLER(coin_cnt_w)
{
	coin_counter_w(0, data & 0x01);
	coin_counter_w(1, data & 0x02);
}

static void adc_done(int channel)
{
	adc_value = readinputport(2 + channel);
	adc_eoc = 1;
}

/* the ADC0808: a write selects the channel by its offset and starts the conversion */
static WRITE16_HANDLER(adc_w)
{
	adc_channel = offset & 7;
	adc_eoc = 0;
	/* 2 cycles to start and 64 to convert at the guessed 500 kHz clock of MAME */
	timer_set(TIME_IN_HZ(500000) * 66, adc_channel < 3 ? adc_channel : 0, adc_done);
}

static READ16_HANDLER(adc_r)
{
	/* the output enable is connected to the flip-flop clear */
	adc_eoc = 0;
	return adc_value;
}

static READ16_HANDLER(p1_r)
{
	return (readinputport(0) & ~0x2000) | (adc_eoc ? 0x2000 : 0);
}

static WRITE16_HANDLER(sound_latch_w)
{
	COMBINE_DATA(&sound_latch);
}

static READ16_HANDLER(sound_latch_r)
{
	return sound_latch;
}

/* the 10-bit DACs, with their range spread over the whole output as in MAME */
static WRITE16_HANDLER(ldac_w)
{
	DAC_signed_data_16_w(0, (data & 0x3ff) << 6);
}

static WRITE16_HANDLER(rdac_w)
{
	DAC_signed_data_16_w(1, (data & 0x3ff) << 6);
}

static ADDRESS_MAP_START(wheelfir_main, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_ROM
	AM_RANGE(0x200000, 0x20ffff) AM_MIRROR(0x010000) AM_RAM
	AM_RANGE(0x700000, 0x70001f) AM_WRITE(wheelfir_blit_w)
	AM_RANGE(0x720000, 0x720001) AM_WRITE(ramdac_index_w)
	AM_RANGE(0x720002, 0x720003) AM_WRITE(ramdac_pal_w)
	AM_RANGE(0x720004, 0x720005) AM_WRITENOP /* the RAMDAC read mask */
	AM_RANGE(0x740000, 0x740001) AM_WRITE(sound_latch_w)
	AM_RANGE(0x760000, 0x760001) AM_WRITE(coin_cnt_w)
	AM_RANGE(0x780000, 0x78000f) AM_READWRITE(adc_r, adc_w)
	AM_RANGE(0x7a0000, 0x7a0001) AM_WRITE(scanline_cnt_w)
	AM_RANGE(0x7c0000, 0x7c0001) AM_READWRITE(control_r, control_w)
	AM_RANGE(0x7e0000, 0x7e0001) AM_READ(p1_r)
	AM_RANGE(0x7e0002, 0x7e0003) AM_READ(input_port_1_word_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(wheelfir_sub, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_ROM
	AM_RANGE(0x200000, 0x20ffff) AM_RAM
	AM_RANGE(0x700000, 0x700001) AM_WRITE(ldac_w)
	AM_RANGE(0x740000, 0x740001) AM_WRITE(rdac_w)
	AM_RANGE(0x780000, 0x780001) AM_READ(sound_latch_r)
ADDRESS_MAP_END

INPUT_PORTS_START(pwball)
	PORT_START /* 16bit */
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Test")
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_SPECIAL) /* the ADC end of conversion */
	PORT_BIT(0xc000, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START /* 16bit */
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0xff80, IP_ACTIVE_LOW, IPT_UNUSED)

	/* the ADC channels 0, 1 and 2 have nothing connected */
	PORT_START
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

INPUT_PORTS_START(wheelfir)
	PORT_START /* 16bit */
	PORT_BIT(0x000f, IP_ACTIVE_LOW, IPT_UNUSED)
	/* the gear shifter, a low/high lever that stays where it is put */
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1) PORT_NAME("Gear Shift") PORT_TOGGLE
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Test")
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_SPECIAL) /* the ADC end of conversion */
	PORT_BIT(0xc000, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START /* 16bit */
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0xff80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START /* ADC channel 0 */
	PORT_BIT(0xff, 0x80, IPT_PADDLE) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(12) PORT_NAME("Steering Wheel")

	/* the game reads each pedal as a switch, pressed above 128, so a key takes a pedal to full travel at once and a tap registers in the menus */
	PORT_START /* ADC channel 1 */
	PORT_BIT(0xff, 0x00, IPT_PEDAL) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(255) PORT_NAME("Accelerator Pedal")

	PORT_START /* ADC channel 2 */
	PORT_BIT(0xff, 0x00, IPT_PEDAL2) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(255) PORT_NAME("Brake Pedal")
INPUT_PORTS_END

/**
 * Clock the 312 lines of the field, called at the start of each one. The interrupts of the frame
 * are spread evenly, and the last one of the frame is the real vblank at the start of line 256:
 * with the iloops counting down from 311 to 0, the line is 256 - iloops modulo 312. The vblank
 * duration of 56 lines then starts the next frame of the video at line 0.
 */
static INTERRUPT_GEN(wheelfir_line)
{
	current_line = (NUM_SCANLINES + TOTAL_LINES - cpu_getiloops()) % TOTAL_LINES;

	if (current_line == 0) {
		current_yscroll = scroll_y_latched;
		/* the displayed half, sampled on line 0 (see page_at_line0) */
		page_at_line0 = (blitter_data[0x8] & VISIBLE_PAGE) ? 1 : 0;
	}

	if (current_line < NUM_SCANLINES) {
		/* the line counter: the game writes how many lines to wait and level 5 fires at zero */
		if (counter_enabled && scanline_cnt > 0) {
			--scanline_cnt;
			if (scanline_cnt == 0)
				wheelfir_set_irq(5, 1);
		}
	} else if (current_line == NUM_SCANLINES) {
		/* withdrawing a pending level-5 request at vblank is fitted to Power Ball's boot in MAME */
		irq_pending &= ~(1 << 5);
		wheelfir_set_irq(3, 1);
	}

	cpunum_set_input_line(1, 1, HOLD_LINE);
}

/*
 * The blitter is idle after reset, so its line is asserted. The driver also clears the
 * blitter's command state and the line counter.
 */
static MACHINE_RESET(wheelfir)
{
	cpunum_set_irq_callback(0, wheelfir_irq_callback);
	irq_pending = 0;
	wheelfir_set_irq(1, 1);
	counter_enabled = 0;
	scanline_cnt = 0;
	word14_fill = 0;
	blit_opaque = 0;
	direct_write_x0 = 0;
	direct_write_x1 = 0;
	direct_write_y0 = 0;
	direct_write_y1 = 0;
	direct_write_idx = 0;
	direct_write_layer = LAYER_BG;
	current_line = NUM_SCANLINES;
	adc_eoc = 0;
}

static NVRAM_HANDLER(wheelfir)
{
	if (read_or_write)
		EEPROM_save(file, "eeprom");
	else {
		EEPROM_init(&eeprom_interface_93C46);
		if (!EEPROM_load(file, "eeprom") && memory_region(REGION_USER1)) /* Power Ball has no default content, its game initializes it */
			EEPROM_set_data(memory_region(REGION_USER1), 0x80);
	}
}

static MACHINE_START(wheelfir)
{
	state_save_register_global(current_line);
	timer_register_callback(adc_done);

	return 0;
}

static MACHINE_DRIVER_START(wheelfir)
	MDRV_CPU_ADD(M68000, MASTER_CLOCK / 2)
	MDRV_CPU_PROGRAM_MAP(wheelfir_main, 0)
	MDRV_CPU_VBLANK_INT(wheelfir_line, TOTAL_LINES)

	MDRV_CPU_ADD(M68000, MASTER_CLOCK / 2)
	MDRV_CPU_PROGRAM_MAP(wheelfir_sub, 0)

	/* 32 MHz / 4 over 512 pixels is the 15625 Hz line rate the sound mixer counts against, and 312 lines give 50.08 Hz */
	MDRV_FRAMES_PER_SECOND((double)MASTER_CLOCK / 4 / PIXELS_PER_LINE / TOTAL_LINES)
	MDRV_VBLANK_DURATION(1000000.0 * PIXELS_PER_LINE / (MASTER_CLOCK / 4) * NUM_VBLANK_LINES)

	MDRV_MACHINE_START(wheelfir)
	MDRV_MACHINE_RESET(wheelfir)
	MDRV_NVRAM_HANDLER(wheelfir)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(PIXELS_PER_LINE, NUM_SCANLINES)
	MDRV_VISIBLE_AREA(0, VISIBLE_COLUMNS - 1, 0, VISIBLE_LINES - 1)
	MDRV_PALETTE_LENGTH(NUM_COLORS + 2)

	MDRV_VIDEO_START(wheelfir)
	MDRV_VIDEO_UPDATE(wheelfir)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 1.0)

	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "right", 1.0)
MACHINE_DRIVER_END

ROM_START(wheelfir)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68000 Code */
	ROM_LOAD16_BYTE("tch1.u19", 0x00001, 0x80000, CRC(33bbbc67) SHA1(c2ecc0ab522ee442076ea7b9536aee6e1fad0540))
	ROM_LOAD16_BYTE("tch2.u21", 0x00000, 0x80000, CRC(ed6b9e8a) SHA1(214c5aaf55963a219db33dd5d530492e09ad5e07))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* 68000 Code + sound samples */
	ROM_LOAD16_BYTE("tch3.u83", 0x00001, 0x80000, CRC(43c014a6) SHA1(6c01a08dda204f36e8768795dd5d405576a49140))
	ROM_LOAD16_BYTE("tch11.u65", 0x00000, 0x80000, CRC(fc894b2e) SHA1(ebe6d1adf889731fb6f53b4ce5f09c60e2aefb97))

	ROM_REGION(GFX_BYTES, REGION_GFX1, ROMREGION_ERASE00) /* each ROM contains 2 512x512 8bpp gfx pages */
	ROM_LOAD("tch4.u52", 0x000000, 0x80000, CRC(fe4bc2c7) SHA1(33a2ef79cb13f9e7e7d513915c6e13c4e7fe0188))
	ROM_LOAD("tch5.u53", 0x080000, 0x80000, CRC(a38b9ca5) SHA1(083c9f700b9df1039fb553e918e205c6d32057ad))
	ROM_LOAD("tch6.u54", 0x100000, 0x80000, CRC(2733ae6b) SHA1(ebd91e123b670159f79be19a552d1ae0c8a0faff))
	ROM_LOAD("tch7.u55", 0x180000, 0x80000, CRC(6d98f27f) SHA1(d39f7f184abce645b9165b64e89e3b5354187eea))
	ROM_LOAD("tch8.u56", 0x200000, 0x80000, CRC(22b661fe) SHA1(b6edf8e1e8b479ee8813502157615f54627dc7c1))
	ROM_LOAD("tch9.u57", 0x280000, 0x80000, CRC(83c66de3) SHA1(50deaf3338d590340b928f891548c47ba8f3ca38))
	ROM_LOAD("tch10.u58", 0x300000, 0x80000, CRC(2036ed80) SHA1(910381e2ccdbc2d06f873021d8af02795d22f595))
	ROM_LOAD("tch12.u59", 0x380000, 0x80000, CRC(cce2e675) SHA1(f3d8916077b2e057169d0f254005cd959789a3b3))

	/*
	 * The 93C46 default content, big endian words as eeprom.c reads them. The dump has the bytes of
	 * each word swapped: loaded as is, the game finds a bad signature and resets its settings to
	 * the factory ones, which select the joystick cabinet and never read the steering and pedals.
	 */
	ROM_REGION(0x80, REGION_USER1, 0)
	ROM_LOAD16_WORD_SWAP("eeprom", 0x000000, 0x000080, CRC(961e4bc9) SHA1(8944504bf56a272e9aa08185e73c6b4212d52383))
ROM_END

ROM_START(pwball)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68000 Code */
	ROM_LOAD16_BYTE("pball.u19", 0x00001, 0x80000, CRC(52f433ce) SHA1(f25c43188c320636d69fec2de2605303ef79a2f8))
	ROM_LOAD16_BYTE("pball.u21", 0x00000, 0x80000, CRC(c0250bc8) SHA1(c7ad2dd0e7fde337a638b09fd325c0cfe1b0b966))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* 68000 Code + sound samples */
	ROM_LOAD16_BYTE("pball.u63", 0x00001, 0x80000, CRC(ab8bba31) SHA1(cc89d1c8b5998b712161dda4283856acd8d91723))
	ROM_LOAD16_BYTE("pball.u65", 0x00000, 0x80000, CRC(f2583796) SHA1(f044a575ae3dafaac8ad05aee6d4b672166af969))

	ROM_REGION(GFX_BYTES, REGION_GFX1, ROMREGION_ERASE00) /* each ROM contains 2 512x512 8bpp gfx pages */
	ROM_LOAD("pball.u52", 0x000000, 0x80000, CRC(ad8567d3) SHA1(348a85388a5a98b3baa9484c947af6f878c4b70b))
	ROM_LOAD("pball.u53", 0x080000, 0x80000, CRC(9b954f59) SHA1(2cd9afea1677bb11e6d914c14e013da84e623356))
	ROM_LOAD("pball.u54", 0x100000, 0x80000, CRC(6979682d) SHA1(517abe80f4a44810427dd6da9187141ffd4a881c))
	ROM_LOAD("pball.u55", 0x180000, 0x80000, CRC(33593547) SHA1(9d13af4644e7fab01005609897c61acc50db8282))
	ROM_LOAD("pball.u56", 0x200000, 0x80000, CRC(bb64c0ed) SHA1(fa39121978412c02e7eb7adcf4d3b0b012904fee))
	ROM_LOAD("pball.u57", 0x280000, 0x80000, CRC(eb187063) SHA1(accd174cf5f582d6ed7ab3373bbe9e1bb1d1dbb8))
	ROM_LOAD("pball.u58", 0x300000, 0x80000, CRC(2cf2057d) SHA1(da075980892b43cac89d11c76d30b91c85c09af6))
	ROM_LOAD("pball.u59", 0x380000, 0x80000, CRC(e1c656f4) SHA1(9bc3713d4b5185b417f4d027ae97dace1feec065))
	ROM_LOAD("pball.u200", 0x400000, 0x80000, CRC(26e68e24) SHA1(d88994a521ad14ac91e2c3cdc646ea7fb1ca8e72))
	ROM_LOAD("pball.u201", 0x480000, 0x80000, CRC(bc8575fc) SHA1(0b1e237ee321f046f9b268e3515d07be206b4d76))
	ROM_LOAD("pball.u202", 0x500000, 0x80000, CRC(97e2cf4f) SHA1(82ce199b0918762b0593b56bc8c19947993cfb59))
	ROM_LOAD("pball.u203", 0x580000, 0x80000, CRC(89605b33) SHA1(6fb4ebacfd686266142317b3f864705d90ce97ca))
	ROM_LOAD("pball.u204", 0x600000, 0x80000, CRC(efddd379) SHA1(903a931a7012f16df516b3cbec8b689a4fc0ba9c))
	/* u205 is empty (missing or unused?) */
ROM_END

static void wheelfir_state_save(void)
{
	state_save_register_global_array(blitter_data);
	state_save_register_global_array(planes[0]);
	state_save_register_global_array(planes[1]);
	state_save_register_global(page_at_line0);
	state_save_register_global(word14_fill);
	state_save_register_global(blit_opaque);
	state_save_register_global(direct_write_x0);
	state_save_register_global(direct_write_x1);
	state_save_register_global(direct_write_y0);
	state_save_register_global(direct_write_y1);
	state_save_register_global(direct_write_idx);
	state_save_register_global(direct_write_layer);
	state_save_register_global(scanline_cnt);
	state_save_register_global(counter_enabled);
	state_save_register_global(scroll_x_latched);
	state_save_register_global(scroll_y_latched);
	state_save_register_global(current_yscroll);
	state_save_register_global(irq_pending);
	state_save_register_global(adc_channel);
	state_save_register_global(adc_value);
	state_save_register_global(adc_eoc);
	state_save_register_global(ramdac_index);
	state_save_register_global(ramdac_component);
	state_save_register_global_array(ramdac_palram[0]);
	state_save_register_global_array(ramdac_palram[1]);
	state_save_register_global_array(ramdac_palram[2]);
	state_save_register_global(sound_latch);
}

static DRIVER_INIT(wheelfir)
{
	has_gear_shifter = 1;
	wheelfir_state_save();
}

static DRIVER_INIT(pwball)
{
	has_gear_shifter = 0;
	wheelfir_state_save();
}

GAME(199 ? , wheelfir, 0, wheelfir, wheelfir, wheelfir, ROT0, "TCH", "Wheels & Fire", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(199 ? , pwball, 0, wheelfir, pwball, pwball, ROT0, "TCH", "Power Ball (prototype)", GAME_SUPPORTS_SAVE)

