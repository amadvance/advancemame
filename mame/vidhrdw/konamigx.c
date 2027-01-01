// license:BSD-3-Clause
// copyright-holders:R. Belmont, Acho A. Tang, Phil Stroffolino, Olivier Galibert
#define VERBOSE 0

/* vidhrdw/konamigx.c - Konami GX video hardware (here there be dragons) */

/*
 * Differences from MAME:
 * - The 056540 terrain of Racin' Force and of the golf games is drawn directly
 *   from the ROM tiles and only in the clipped columns, without the
 *   intermediate ROZ bitmaps, and it is mixed only in the rows used by each
 *   priority. The vertical origin of each field is latched at the screen
 *   update, after VBLANK, instead of with a VBLANK callback.
 * - The type 3 and type 4 dual monitor games render only the frames of the
 *   main monitor and repeat them on the frames of the sub monitor.
 * - The gear of Racin' Force is drawn on the screen with
 *   draw_gear_indicator(), because MAME shows it with layout artwork.
 */

#include "driver.h"
#include "vidhrdw/konamiic.h"
#include "machine/konamigx.h"

static int layer_colorbase[4];
static INT32 gx_tilebanks[8], gx_oldbanks[8];
static int gx_invertlayersBC;
int gx_rushingheroes_hack;
static int gx_tilemode, gx_rozenable, psac_colorbase, last_psac_colorbase;
static tilemap* gx_psac_tilemap, * gx_psac_tilemap2;
extern UINT32* gx_psacram, * gx_subpaletteram32;

/*
 * Type 3 and 4 boards drive two monitors with frames alternated by the
 * demultiplexer on the JAMMA connector: only the main monitor is shown, and
 * the frames prepared for the sub monitor repeat the last main frame.
 */
int gx_dualscreen;
static mame_bitmap* gx_dualscreen_bitmap;

/* the game of the sub monitor is not emulated, and its frames are idle */
int gx_main_monitor_only;
/* frame number of the last image drawn in gx_dualscreen_bitmap */
static int gx_dualscreen_frame;
static int gx_type3_roz_bank;

/*
 * PSAC4 terrain of Racin' Force and of the golf games: the K053936 addresses
 * a colour (CROM) and a height (HROM) map, and the 056540 extrudes each sample
 * vertically from the line parameters in LRAM. The terrain is rendered in screen coordinates
 * before the mixer, which then merges it at the priority of each sample.
 */
UINT32* gx_type1_psac4_ctrl;
UINT32* gx_type1_psac4_lram;
UINT16 gx_type1_bank;
UINT8 gx_type1_lookup[16 * 128];
/* the golf games have 8 bit colours, four colour ROMs and two interlaced fields of LRAM */
int gx_type1_golf;
/* vertical origin of each field, latched at the end of VBLANK */
static int gx_type1_yorigin[2];
static int gx_type1_yorigin_valid;
static UINT16* gx_terrain; /* pen of each pixel, 0xffff if transparent */
static UINT8* gx_terrain_pri;
static int gx_terrain_miny[256], gx_terrain_maxy[256];

/* K053936 registers of the 16 bit chip in 32 bit RAM, in host order */
#define T1_ROZ(reg, i) ((reg)[(i) ^ (WORD_XOR_BE(0) >> 1)])

static void (*game_tile_callback)(int, int*, int*);

/**
 * Run and Gun 2 / Rushing Heroes
 */
static void get_gx_psac_tile_info(int tile_index)
{
	int data = gx_psacram[tile_index / 2];
	int tileno, colour, flip = 0;

	if (!(tile_index & 1)) data >>= 16;
	tileno = data & 0x1fff;
	colour = ((psac_colorbase << 4) + ((data >> 13) & 1)) % Machine->gfx[0]->total_colors;
	if (data & 0x4000) flip |= TILE_FLIPX;
	if (data & 0x8000) flip |= TILE_FLIPY;
	SET_TILE_INFO(0, tileno, colour, TILE_FLIPYX(flip));
}

/**
 * Soccer Superstars ROZ layer, from the K053936 registers and the tile map in ROM.
 *
 * MAME renders it through two 4096x4096 tilemaps (one for each map bank); here
 * each sample reads the map and the tile directly. The layer runs at half the
 * horizontal resolution of the 576 pixel wide screen, so each sample covers two
 * pixels.
 */
static void konamigx_type3_roz_draw(mame_bitmap* bitmap, const rectangle* cliprect)
{
	const gfx_element* gfx = Machine->gfx[0];
	const UINT8* map = memory_region(REGION_GFX4) + (gx_type3_roz_bank ? 0x20000 : 0);
	UINT16* ctrl = K053936_0_ctrl;
	UINT16* linectrl = K053936_0_linectrl;
	const int offsx = -30;
	const int offsy = 1;
	int startx = 0, starty = 0, incxx = 0, incxy = 0, incyx = 0, incyy = 0;
	int super = ctrl[0x07] & 0x0040;
	int y;

	if (!super) {
		startx = 256 * (INT16)(ctrl[0x00]);
		starty = 256 * (INT16)(ctrl[0x01]);
		incyx = (INT16)(ctrl[0x02]);
		incyy = (INT16)(ctrl[0x03]);
		incxx = (INT16)(ctrl[0x04]);
		incxy = (INT16)(ctrl[0x05]);
		if (ctrl[0x06] & 0x4000) {
			incyx *= 256; incyy *= 256;
		}
		if (ctrl[0x06] & 0x0040) {
			incxx *= 256; incxy *= 256;
		}
		startx -= offsy * incyx + offsx * incxx;
		starty -= offsy * incyy + offsx * incxy;
	}

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		UINT32* dst = (UINT32*)bitmap->line[y];
		UINT32 cx, cy;
		int x;

		if (super) {
			UINT16* lineaddr = linectrl + 4 * ((y - offsy) & 0x1ff);
			cx = 256 * (INT16)(lineaddr[0] + ctrl[0x00]);
			cy = 256 * (INT16)(lineaddr[1] + ctrl[0x01]);
			incxx = (INT16)(lineaddr[2]);
			incxy = (INT16)(lineaddr[3]);
			if (ctrl[0x06] & 0x8000) incxx *= 256;
			if (ctrl[0x06] & 0x0080) incxy *= 256;
			cx -= offsx * incxx;
			cy -= offsx * incxy;
		} else {
			cx = startx + y * incyx;
			cy = starty + y * incyy;
		}

		/* sample the ROZ column x / 2 */
		x = cliprect->min_x & ~1;
		cx += (x / 2) * incxx;
		cy += (x / 2) * incxy;

		for (; x <= cliprect->max_x; x += 2) {
			/* the K053936 coordinates have 3 more fractional bits than the 16.16 of the tilemap code */
			int px = ((cx << 5) >> 16) & 0xfff;
			int py = ((cy << 5) >> 16) & 0xfff;
			const UINT8* entry = map + (((px >> 4) << 8) + (py >> 4)) * 2;
			int tile = entry[0] | ((entry[1] & 0x0f) << 8);
			int fx = (entry[1] & 0x10) ? 15 : 0;
			int fy = (entry[1] & 0x20) ? 15 : 0;
			int pixel = gfx->gfxdata[(tile % gfx->total_elements) * gfx->char_modulo + ((py & 15) ^ fy) * gfx->line_modulo + ((px & 15) ^ fx)];

			cx += incxx;
			cy += incxy;

			if (pixel) {
				UINT32 pen = gfx->colortable[((entry[1] >> 6) * gfx->color_granularity + pixel) % (gfx->total_colors * gfx->color_granularity)];
				if (x >= cliprect->min_x)
					dst[x] = pen;
				if (x + 1 <= cliprect->max_x)
					dst[x + 1] = pen;
			}
		}
	}
}

/* PSAC4 */
/**
 * These tilemaps are weird in both format and content, one of them
 * doesn't really look like it should be displayed?
 */
static void get_gx_psac1a_tile_info(int tile_index)
{
	int tileno, colour, flipx, flipy;
	int flip;
	flip = 0;
	colour = 0;

	tileno = (gx_psacram[tile_index * 2] & 0x00003fff) >> 0;
	flipx = (gx_psacram[tile_index * 2 + 1] & 0x00800000) >> 23;
	flipy = (gx_psacram[tile_index * 2 + 1] & 0x00400000) >> 22;

	if (flipx) flip |= TILE_FLIPX;
	if (flipy) flip |= TILE_FLIPY;

	SET_TILE_INFO(1, tileno, colour, flip);
}

static void get_gx_psac1b_tile_info(int tile_index)
{
	int tileno, colour, flipx, flipy;
	int flip;
	flip = 0;

	colour = 0;
	tileno = (gx_psacram[tile_index * 2 + 1] & 0x00003fff) >> 0;
	flipx = (gx_psacram[tile_index * 2 + 1] & 0x00200000) >> 21;
	flipy = (gx_psacram[tile_index * 2 + 1] & 0x00100000) >> 20;

	if (flipx) flip |= TILE_FLIPX;
	if (flipy) flip |= TILE_FLIPY;

	SET_TILE_INFO(0, tileno, colour, flip);
}

static void konamigx_type2_tile_callback(int layer, int* code, int* color)
{
	int d = *code;

	*code = (gx_tilebanks[(d & 0xe000) >> 13] << 13) + (d & 0x1fff);
	K055555GX_decode_vmixcolor(layer, color);
}

static void konamigx_alpha_tile_callback(int layer, int* code, int* color)
{
	int mixcode;
	int d = *code;

	mixcode = K055555GX_decode_vmixcolor(layer, color);

	if (mixcode < 0)
		*code = (gx_tilebanks[(d & 0xe000) >> 13] << 13) + (d & 0x1fff);
	else {
		/* save mixcode and mark tile alpha (unimplemented) */
		*code = 0;

#if VERBOSE
		ui_popup("skipped alpha tile(layer=%d mix=%d)", layer, mixcode);
#endif
	}
}

/**
 * > bits 8-13 are the low priority bits
 * > i.e. pri 0-5
 * > pri 6-7 can be either 1, bits 14,15 or bits 16,17
 * > contro.bit 2 being 0 forces the 1
 * > when control.bit 2 is 1, control.bit 3 selects between the two
 * > 0 selects 16,17
 * > that gives you the entire 8 bits of the sprite priority
 * > ok, lemme see if I've got this.  bit2 = 0 means the top bits are 11, bit2=1 means the top bits are bits 14/15 (of the whatever word?) else
 * +16+17?
 * > bit3=1 for the second
 *
 *  *   6  | ---------xxxxxxx | "color", but depends on external connections
 *
 * > there are 8 color lines entering the 5x5
 * > that means the palette is 4 bits, not 5 as you currently have
 * > the bits 4-9 are the low priority bits
 * > bits 10/11 or 12/13 are the two high priority bits, depending on the control word
 * > and bits 14/15 are the shadow bits
 * > mix0/1 and brit0/1 come from elsewhere
 * > they come from the '673 all right, but not from word 6
 * > and in fact the top address bits are highly suspect
 * > only 18 of the address bits go to the roms
 * > the next 2 go to cai0/1 and the next 4 to bk0-3
 * > (the '246 indexes the roms, the '673 reads the result)
 * > the roms are 64 bits wide
 * > so, well, the top bits of the code are suspicious
 */
static int _gxcommoninitnosprites(void)
{
	int i;

	K054338_vh_start();
	K055555_vh_start();

	if (konamigx_mixer_init(0)) return 1;

	for (i = 0; i < 8; i++) {
		gx_tilebanks[i] = gx_oldbanks[i] = 0;
	}

	state_save_register_global_array(gx_tilebanks);

	gx_invertlayersBC = 0;
	gx_tilemode = 0;

	/*
	 * Documented relative offsets of non-flipped games are (-2, 0, 2, 3),(0, 0, 0, 0).
	 * (+ve values move layers to the right and -ve values move layers to the left)
	 * In most cases only a constant is needed to add to the X offsets to yield correct
	 * displacement. This should be done by the CCU but the CRT timings have not been
	 * figured out.
	 */
	K056832_set_LayerOffset(0, -2, 0);
	K056832_set_LayerOffset(1, 0, 0);
	K056832_set_LayerOffset(2, 2, 0);
	K056832_set_LayerOffset(3, 3, 0);

	return 0;
}

static int _gxcommoninit(void)
{
	/* (+ve values move objects to the right and -ve values move objects to the left) */
	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX, -26, -23, konamigx_type2_sprite_callback)) {
		return 1;
	}

	gx_rozenable = 0;

	return _gxcommoninitnosprites();
}

/**
 * Register the state of the video hardware
 */
static void konamigx_video_state_save_register(void)
{
	state_save_register_global_array(layer_colorbase);
	state_save_register_global_array(gx_oldbanks);
	state_save_register_global(psac_colorbase);
	state_save_register_global(last_psac_colorbase);
	state_save_register_global_array(gx_terrain_miny);
	state_save_register_global_array(gx_terrain_maxy);
}

VIDEO_START(konamigx_5bpp)
{
	if (!strcmp(Machine->gamedrv->name, "sexyparo"))
		game_tile_callback = konamigx_alpha_tile_callback;
	else
		game_tile_callback = konamigx_type2_tile_callback;

	if (K056832_vh_start(REGION_GFX1, K056832_BPP_5, 0, NULL, game_tile_callback, 0)) {
		return 1;
	}

	if (_gxcommoninit()) return 1;

	/*
	 * here are some hand tuned per game scroll offsets to go with the per game visible areas,
	 * i see no better way of doing this for now...
	 */

	if (!strcmp(Machine->gamedrv->name, "tbyahhoo")) {
		K056832_set_UpdateMode(1);
		gx_tilemode = 1;
	} else if (!strcmp(Machine->gamedrv->name, "puzldama") || !strcmp(Machine->gamedrv->name, "crzcross")) {
		K053247GP_set_SpriteOffset(-46, -23);
		konamigx_mixer_primode(5);
	} else if (!strcmp(Machine->gamedrv->name, "daiskiss")) {
		konamigx_mixer_primode(4);
	} else if (!strcmp(Machine->gamedrv->name, "gokuparo") || !strcmp(Machine->gamedrv->name, "fantjour")) {
		K053247GP_set_SpriteOffset(-46, -23);
	} else if (!strcmp(Machine->gamedrv->name, "sexyparo")) {
		K053247GP_set_SpriteOffset(-42, -23);
	}

	konamigx_video_state_save_register();

	return 0;
}

VIDEO_START(winspike)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_8, 0, NULL, konamigx_alpha_tile_callback, 0)) {
		return 1;
	}

	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_LE2, -53, -23, konamigx_type2_sprite_callback)) {
		return 1;
	}

	if (_gxcommoninitnosprites()) return 1;

	konamigx_video_state_save_register();

	return 0;
}

VIDEO_START(dragoonj)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_5, 1, NULL, konamigx_type2_tile_callback, 0)) {
		return 1;
	}

	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_RNG, -53, -23, konamigx_dragoonj_sprite_callback)) {
		return 1;
	}

	if (_gxcommoninitnosprites()) return 1;

	K056832_set_LayerOffset(0, -2 + 1, 0);
	K056832_set_LayerOffset(1, 0 + 1, 0);
	K056832_set_LayerOffset(2, 2 + 1, 0);
	K056832_set_LayerOffset(3, 3 + 1, 0);

	konamigx_video_state_save_register();

	return 0;
}

VIDEO_START(le2)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_8, 1, NULL, konamigx_type2_tile_callback, 0)) {
		return 1;
	}

	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_LE2, -46, -23, konamigx_le2_sprite_callback)) {
		return 1;
	}

	if (_gxcommoninitnosprites()) return 1;

	gx_invertlayersBC = 1;
	konamigx_mixer_primode(-1); /* swapped layer B and C priorities? */

	konamigx_video_state_save_register();

	return 0;
}

VIDEO_START(konamigx_6bpp)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_6, 0, NULL, konamigx_type2_tile_callback, 0)) {
		return 1;
	}

	if (_gxcommoninit()) return 1;

	if (!strcmp(Machine->gamedrv->name, "tokkae") || !strcmp(Machine->gamedrv->name, "tkmmpzdm")) {
		K053247GP_set_SpriteOffset(-46, -23);
		konamigx_mixer_primode(5);
	}

	konamigx_video_state_save_register();

	return 0;
}

VIDEO_START(konamigx_type3)
{
	/* layer association drops half of the tilemaps */
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_6, 0, 0, konamigx_type2_tile_callback, 2)) {
		return 1;
	}

	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX6, -132, -23, konamigx_type2_sprite_callback)) {
		return 1;
	}

	if (_gxcommoninitnosprites()) return 1;

	K056832_set_LayerOffset(0, -52, 0);
	K056832_set_LayerOffset(1, -48, 0);
	K056832_set_LayerOffset(2, -48, 0);
	K056832_set_LayerOffset(3, -48, 0);

	gx_dualscreen_bitmap = auto_bitmap_alloc(Machine->drv->screen_width, Machine->drv->screen_height);
	if (!gx_dualscreen_bitmap) return 1;
	gx_dualscreen = 1;

	gx_type3_roz_bank = 0;
	state_save_register_global(gx_type3_roz_bank);
	gx_roz_extra_draw = konamigx_type3_roz_draw;
	K053247_export_config(&gx_spriteram_alt, 0, 0, 0, 0);
	gx_spriteram_alt += 0x800;
	gx_rozenable = 0;

	konamigx_video_state_save_register();
	state_save_register_global_bitmap(gx_dualscreen_bitmap);

	return 0;
}

VIDEO_START(konamigx_type4)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_8, 0, NULL, konamigx_type2_tile_callback, 0)) {
		return 1;
	}

	int sd2 = !strcmp(Machine->gamedrv->name, "rungun2") || !strcmp(Machine->gamedrv->name, "slamdnk2");

	gx_rushingheroes_hack = sd2 || !strcmp(Machine->gamedrv->name, "rushhero");

	if (sd2) {
		if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX6, -81, -23, konamigx_type2_sprite_callback)) return 1;
		if (_gxcommoninitnosprites()) return 1;
		K056832_set_LayerOffset(0, -29, -1);
		K056832_set_LayerOffset(1, -27, -1);
		K056832_set_LayerOffset(2, -26, -1);
		K056832_set_LayerOffset(3, -24, -1);
	} else if (!strcmp(Machine->gamedrv->name, "rushhero")) {
		int i;
		if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX6, -78, -24, konamigx_type2_sprite_callback)) return 1;
		if (_gxcommoninitnosprites()) return 1;
		for (i = 0; i < 4; i++) K056832_set_LayerOffset(i, -22, 0);
	} else if (_gxcommoninit()) return 1;

	gx_psac_tilemap = tilemap_create(get_gx_psac_tile_info, tilemap_scan_cols, TILEMAP_TRANSPARENT, 16, 16, 128, 128);
	gx_rozenable = 1;

	K053936_wraparound_enable(0, 0);
	if (sd2)
		K053936GP_set_offset(0, -36, -1);
	else
		K053936GP_set_offset(0, !strcmp(Machine->gamedrv->name, "rushhero") ? -36 : 0, 0);

	gx_dualscreen_bitmap = auto_bitmap_alloc(Machine->drv->screen_width, Machine->drv->screen_height);
	if (!gx_dualscreen_bitmap) return 1;
	gx_dualscreen = 1;
	gx_main_monitor_only = 1;
	gx_dualscreen_frame = -1;

	konamigx_video_state_save_register();
	state_save_register_global_bitmap(gx_dualscreen_bitmap);
	state_save_register_global(gx_dualscreen_frame);

	return 0;
}

VIDEO_START(konamigx_type4_vsn)
{
	/* layer association drops half of the tilemaps */
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_8, 0, 0, konamigx_type2_tile_callback, 2)) {
		return 1;
	}

	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX6, -132, -23, konamigx_type2_sprite_callback)) {
		return 1;
	}

	if (_gxcommoninitnosprites()) return 1;

	K056832_set_LayerOffset(0, -52, 0);
	K056832_set_LayerOffset(1, -48, 0);
	K056832_set_LayerOffset(2, -48, 0);
	K056832_set_LayerOffset(3, -48, 0);

	gx_dualscreen_bitmap = auto_bitmap_alloc(Machine->drv->screen_width, Machine->drv->screen_height);
	if (!gx_dualscreen_bitmap) return 1;
	gx_dualscreen = 1;

	gx_psac_tilemap = tilemap_create(get_gx_psac_tile_info, tilemap_scan_cols, TILEMAP_TRANSPARENT, 16, 16, 128, 128);
	gx_rozenable = 0;
	gx_rushingheroes_hack = 1;
	gx_roz_pixeldouble = 1;

	K053936_wraparound_enable(0, 1);
	K053936GP_set_offset(0, -30, 0);

	konamigx_video_state_save_register();
	state_save_register_global_bitmap(gx_dualscreen_bitmap);

	return 0;
}

VIDEO_START(konamigx_6bpp_2)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_6, 1, NULL, konamigx_type2_tile_callback, 0)) {
		return 1;
	}

	if (!strcmp(Machine->gamedrv->name, "salmndr2")) {
		if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX6, -48, -23, konamigx_salmndr2_sprite_callback)) {
			return 1;
		}

		if (_gxcommoninitnosprites()) return 1;
	} else {
		if (_gxcommoninit()) return 1;
	}

	konamigx_video_state_save_register();

	return 0;
}

/**
 * Sample a pixel of a 16x16 PSAC4 tile.
 */
static inline int konamigx_type1_pixel(const gfx_element* gfx, int tile, int flipx, int flipy, int px, int py)
{
	/* both ROMs hold exactly 0x4000 tiles: the unpopulated half of the 15 bit tile number wraps */
	tile &= gfx->total_elements - 1;
	return gfx->gfxdata[tile * gfx->char_modulo + ((py & 15) ^ (flipy ? 15 : 0)) * gfx->line_modulo + ((px & 15) ^ (flipx ? 15 : 0))];
}

/**
 * Approximate PSAC4 height-field renderer, from MAME.
 *
 * The PSAC2 and the PSAC4 records are separated by 14 raster lines. Each line
 * of LRAM gives the ground position, the height scale and the mixer priority
 * of a row of the ROZ output, and each sample of the row is extruded up from
 * the ground by its height. Traversing near to far, a column only fills the
 * portion still exposed above the nearer terrain.
 *
 * MAME renders the two ROZ maps in 512x512 bitmaps; here only the used rows
 * and the visible columns are sampled.
 */
static void konamigx_type1_draw_terrain(const rectangle* cliprect)
{
	const gfx_element* cgfx = Machine->gfx[0];
	const gfx_element* hgfx = Machine->gfx[1];
	const UINT16* ctrl = K053936_1_ctrl;
	const UINT16* linectrl = K053936_1_linectrl;
	int miny = Machine->visible_area.min_y;
	int maxy = Machine->visible_area.max_y;
	int minx = cliprect->min_x;
	int maxx = cliprect->max_x;
	int super = T1_ROZ(ctrl, 0x07) & 0x0040;
	UINT32 startx = 0, starty = 0;
	int incxx = 0, incxy = 0, incyx = 0, incyy = 0;
	int limit[512];
	int phase, line, x, y;

	/*
	 * The 056540 latches the vertical origin of the current field at the end
	 * of VBLANK, that is just before this update. The golf games alternate
	 * the two fields with bit 7 of the K053936 register 0x0e.
	 */
	phase = gx_type1_golf ? (T1_ROZ(ctrl, 0x0e) >> 7) & 1 : 0;
	gx_type1_yorigin[phase] = (gx_type1_psac4_ctrl[0] >> 8) & 0xffff;
	gx_type1_yorigin_valid |= 1 << phase;

	for (y = miny; y <= maxy; ++y)
		memset(gx_terrain + y * 512 + minx, 0xff, (maxx - minx + 1) * sizeof(UINT16));
	memset(gx_terrain_priority_used, 0, sizeof(gx_terrain_priority_used));

	if (!(T1_ROZ(ctrl, 0x07) & 0x20))
		return;

	if (!super) {
		startx = 256 * (INT16)T1_ROZ(ctrl, 0x00);
		starty = 256 * (INT16)T1_ROZ(ctrl, 0x01);
		incyx = (INT16)T1_ROZ(ctrl, 0x02);
		incyy = (INT16)T1_ROZ(ctrl, 0x03);
		incxx = (INT16)T1_ROZ(ctrl, 0x04);
		incxy = (INT16)T1_ROZ(ctrl, 0x05);
		if (T1_ROZ(ctrl, 0x06) & 0x4000) {
			incyx *= 256; incyy *= 256;
		}
		if (T1_ROZ(ctrl, 0x06) & 0x0040) {
			incxx *= 256; incxy *= 256;
		}
	}

	for (x = minx; x <= maxx; ++x)
		limit[x] = maxy + 1;

	/* the ground position is relative to the first line of the screen bitmap */
	for (line = 1; line <= (gx_type1_golf ? 480 : 255); ++line) {
		UINT32 entry = gx_type1_psac4_lram[line];
		int parameter = (entry >> 8) & 0xff;
		/* the golf games keep the second field after line 224 */
		int field = gx_type1_golf && line > 224;
		/* the displacement wraps past 0x7f during elevated camera views */
		int ground = 256 + gx_type1_yorigin[field] - line - (INT8)entry;
		int scale = entry >> 16;
		int row = line + 14;
		int line_miny = maxy + 1, line_maxy = -1;
		int lookup;
		UINT32 cx, cy;

		if (parameter == 0xff || !(gx_type1_yorigin_valid & (1 << field)))
			continue;

		/* SRAM 22N maps PR to COL8-10 and MIX: PR0 selects a nibble, PR1-7 the byte, BRK0-3 the bank */
		lookup = gx_type1_lookup[((gx_type1_bank >> 12) << 7) | (parameter >> 1)] >> ((parameter & 1) ? 0 : 4);
		lookup = (lookup & 0xf) << 8;

		if (super) {
			const UINT16* lineaddr = linectrl + 4 * (row & 0x1ff);
			cx = 256 * (INT16)(T1_ROZ(lineaddr, 0) + T1_ROZ(ctrl, 0x00));
			cy = 256 * (INT16)(T1_ROZ(lineaddr, 1) + T1_ROZ(ctrl, 0x01));
			incxx = (INT16)T1_ROZ(lineaddr, 2);
			incxy = (INT16)T1_ROZ(lineaddr, 3);
			if (T1_ROZ(ctrl, 0x06) & 0x8000) incxx *= 256;
			if (T1_ROZ(ctrl, 0x06) & 0x0080) incxy *= 256;
		} else {
			cx = startx + row * incyx;
			cy = starty + row * incyy;
		}
		cx += minx * incxx;
		cy += minx * incxy;

		for (x = minx; x <= maxx; ++x, cx += incxx, cy += incxy) {
			/* the K053936 coordinates have 3 more fractional bits than 16.16, and the 2048x2048 map wraps */
			int px = ((cx << 5) >> 16) & 0x7ff;
			int py = ((cy << 5) >> 16) & 0x7ff;
			int index = ((py >> 4) * 128 + (px >> 4)) * 2;
			UINT32 height = gx_psacram[index];
			UINT32 attr = gx_psacram[index + 1];
			int colour, level, top, bottom, pen;

			/* transparency comes from CROM, a height of 0xff is valid */
			colour = konamigx_type1_pixel(cgfx, attr & 0x7fff, attr & 0x200000, attr & 0x100000, px, py);
			if (!colour)
				continue;

			/* the ROM height adds to the height byte of the tile */
			level = (konamigx_type1_pixel(hgfx, height & 0x7fff, attr & 0x800000, attr & 0x400000, px, py) + (height >> 16)) & 0xff;

			/* the extra colour bits PL0/PL1 of the 6 bit colours come from the tile */
			pen = colour | lookup;
			if (!gx_type1_golf)
				pen |= ((attr >> 18) & 3) << 6;

			if (!scale) {
				/* flat artwork (e.g. the title) has no extrusion and keeps the transparency between its rows */
				if (ground >= miny && ground <= maxy) {
					gx_terrain[ground * 512 + x] = pen;
					gx_terrain_pri[ground * 512 + x] = parameter;
					line_miny = line_maxy = ground;
				}
				continue;
			}

			/* the LRAM projection has 6 fractional bits, 8 in the golf games */
			top = ground - level * scale / (gx_type1_golf ? 256 : 64);
			if (top < miny)
				top = miny;
			bottom = ground + 1;
			if (bottom > limit[x])
				bottom = limit[x];
			if (top < bottom) {
				for (y = top; y < bottom; ++y) {
					gx_terrain[y * 512 + x] = pen;
					gx_terrain_pri[y * 512 + x] = parameter;
				}
				if (line_miny > top)
					line_miny = top;
				if (line_maxy < bottom - 1)
					line_maxy = bottom - 1;
			}
			if (limit[x] > top)
				limit[x] = top;
		}

		/* the mixer scans only the rows of each priority */
		if (line_maxy >= 0) {
			if (!gx_terrain_priority_used[parameter]) {
				gx_terrain_priority_used[parameter] = 1;
				gx_terrain_miny[parameter] = line_miny;
				gx_terrain_maxy[parameter] = line_maxy;
			} else {
				if (gx_terrain_miny[parameter] > line_miny)
					gx_terrain_miny[parameter] = line_miny;
				if (gx_terrain_maxy[parameter] < line_maxy)
					gx_terrain_maxy[parameter] = line_maxy;
			}
		}
	}
}

/**
 * Mix the terrain pixels of one priority.
 * @param alpha Blending level of the pens without and with the MIX bit.
 */
static void konamigx_type1_mix_terrain(mame_bitmap* bitmap, const rectangle* cliprect, int priority, const int* alpha)
{
	const pen_t* pens = Machine->pens;
	int miny = gx_terrain_miny[priority];
	int maxy = gx_terrain_maxy[priority];
	int x, y;

	if (miny < cliprect->min_y)
		miny = cliprect->min_y;
	if (maxy > cliprect->max_y)
		maxy = cliprect->max_y;

	for (y = miny; y <= maxy; ++y) {
		UINT32* dst = (UINT32*)bitmap->line[y];
		const UINT16* src = gx_terrain + y * 512;
		const UINT8* pri = gx_terrain_pri + y * 512;

		for (x = cliprect->min_x; x <= cliprect->max_x; ++x) {
			int pen = src[x];
			int a;

			if (pen == 0xffff || pri[x] != priority)
				continue;

			a = alpha[(pen >> 11) & 1];
			if (a >= 255) {
				dst[x] = pens[pen & 0x7ff];
			} else if (a > 0) {
				UINT32 s = pens[pen & 0x7ff];
				UINT32 d = dst[x];
				UINT32 rb = ((s & 0xff00ff) * a + (d & 0xff00ff) * (256 - a)) >> 8;
				UINT32 g = ((s & 0x00ff00) * a + (d & 0x00ff00) * (256 - a)) >> 8;
				dst[x] = (rb & 0xff00ff) | (g & 0x00ff00);
			}
		}
	}
}

/**
 * Common start of the PSAC4 terrain of the type 1 games.
 */
static void konamigx_type1_start(int golf)
{
	gx_terrain = auto_malloc(Machine->drv->screen_height * 512 * sizeof(UINT16));
	gx_terrain_pri = auto_malloc(Machine->drv->screen_height * 512);
	gx_terrain_mix = konamigx_type1_mix_terrain;
	gx_type1_golf = golf;
	gx_type1_bank = 0;
	gx_type1_yorigin[0] = gx_type1_yorigin[1] = 0;
	gx_type1_yorigin_valid = 0;
	state_save_register_global(gx_type1_bank);
	state_save_register_global_array(gx_type1_lookup);
	state_save_register_global_array(gx_type1_yorigin);
	state_save_register_global(gx_type1_yorigin_valid);

	gx_rozenable = 0;

	state_save_register_global_pointer(gx_terrain, Machine->drv->screen_height * 512);

	state_save_register_global_pointer(gx_terrain_pri, Machine->drv->screen_height * 512);
}

VIDEO_START(opengolf)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_5, 0, NULL, konamigx_type2_tile_callback, 0)) {
		return 1;
	}

	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX6, -69, -23, konamigx_type2_sprite_callback)) {
		return 1;
	}

	if (_gxcommoninitnosprites()) return 1;

	K056832_set_LayerOffset(0, -2 + 1, 0);
	K056832_set_LayerOffset(1, 0 + 1, 0);
	K056832_set_LayerOffset(2, 2 + 1, 0);
	K056832_set_LayerOffset(3, 3 + 1, 0);

	konamigx_type1_start(1);

	konamigx_video_state_save_register();

	return 0;
}

VIDEO_START(racinfrc)
{
	if (K056832_vh_start(REGION_GFX1, K056832_BPP_6, 0, NULL, konamigx_type2_tile_callback, 0)) {
		return 1;
	}

	if (K055673_vh_start(REGION_GFX2, K055673_LAYOUT_GX, -53, -34, konamigx_type2_sprite_callback)) {
		return 1;
	}

	if (_gxcommoninitnosprites()) return 1;

	/* the K053252 starts the display 16 lines before the other GX games */
	K056832_set_LayerOffset(0, -2 + 1, -16);
	K056832_set_LayerOffset(1, 0 + 1, -16);
	K056832_set_LayerOffset(2, 2 + 1, -16);
	K056832_set_LayerOffset(3, 3 + 1, -16);

	konamigx_type1_start(0);

	konamigx_video_state_save_register();

	return 0;
}

VIDEO_UPDATE(konamigx)
{
	int i, newbank, newbase, dirty, unchained;
	mame_bitmap* realbitmap = bitmap;

	if (gx_dualscreen) {
		/* the CPU reads the monitor of the frame from type3_sync_r: the main one on odd frames */
		int frame = cpu_getcurrentframe();

		/*
		 * The frames of the sub monitor repeat the main one, as the game can be in the middle of
		 * its update. If the main frame was skipped by the frameskip, draw it now when nothing of
		 * the sub monitor has replaced it, otherwise skipping always the odd frames stops the image.
		 */
		if (!(frame & 1) && !(gx_main_monitor_only && gx_dualscreen_frame != frame - 1)) {
			copybitmap(realbitmap, gx_dualscreen_bitmap, 0, 0, 0, 0, cliprect, TRANSPARENCY_NONE, 0);
			return;
		}
		gx_dualscreen_frame = frame;
		bitmap = gx_dualscreen_bitmap;
	}

	/* if any banks are different from last render, we need to flush the planes */
	for (dirty = 0, i = 0; i < 8; i++) {
		newbank = gx_tilebanks[i];
		if (gx_oldbanks[i] != newbank) {
			gx_oldbanks[i] = newbank; dirty = 1;
		}
	}

	if (gx_tilemode == 0) {
		/* driver approximates tile update in mode 0 for speed */
		unchained = K056832_get_LayerAssociation();
		for (i = 0; i < 4; i++) {
			newbase = K055555_get_palette_index(i) << 6;
			if (layer_colorbase[i] != newbase) {
				layer_colorbase[i] = newbase;

				if (unchained)
					K056832_mark_plane_dirty(i);
				else
					dirty = 1;
			}
		}
	} else {
		/* K056832 does all the tracking in mode 1 for accuracy (Twinbee needs this) */
	}

	/* sub2 is PSAC colorbase on GX */
	if (gx_rozenable) {
		last_psac_colorbase = psac_colorbase;
		psac_colorbase = K055555_get_palette_index(6);

		if (psac_colorbase != last_psac_colorbase) {
			tilemap_mark_all_tiles_dirty(gx_psac_tilemap);
			if (gx_rozenable == 3) {
				tilemap_mark_all_tiles_dirty(gx_psac_tilemap2);
			}
		}
	}

	if (dirty) K056832_MarkAllTilemapsDirty();

	if (gx_terrain_mix)
		konamigx_type1_draw_terrain(cliprect);

	if (gx_psac_tilemap && gx_rushingheroes_hack)
		konamigx_mixer(bitmap, cliprect, gx_psac_tilemap, GXSUB_8BPP, 0, 0, 0);
	else if (gx_rozenable)
		konamigx_mixer(bitmap, cliprect, 0, 0, gx_psac_tilemap, GXSUB_8BPP, 0);
	else
		konamigx_mixer(bitmap, cliprect, 0, 0, 0, 0, 0);

	if (gx_dualscreen)
		copybitmap(realbitmap, gx_dualscreen_bitmap, 0, 0, 0, 0, cliprect, TRANSPARENCY_NONE, 0);

	if (gx_invertlayersBC) {
		draw_crosshair(bitmap, readinputport(9) * 287 / 0xff + 24, readinputport(10) * 223 / 0xff + 16, cliprect, 0);
		draw_crosshair(bitmap, readinputport(11) * 287 / 0xff + 24, readinputport(12) * 223 / 0xff + 16, cliprect, 1);
	}

	/* Racin' Force gear: the toggled shifter bit is active low, so a set bit selects high gear */
	if (gx_terrain_mix && !gx_type1_golf)
		draw_gear_indicator(bitmap, cliprect, readinputport(2) & 0x04, MAKE_RGB(255, 0, 0), MAKE_RGB(0, 255, 0));
}

WRITE32_HANDLER(konamigx_palette_w)
{
	int r, g, b;

	COMBINE_DATA(&paletteram32[offset]);

	/*
	 * The palette RAM is 24 bits wide. Racin' Force reads it back during the
	 * fades, and a stored top byte leaks into its horizon and the vertical
	 * scroll of the sky through a register left dirty by the fade routine.
	 */
	paletteram32[offset] &= 0x00ffffff;

	r = (paletteram32[offset] >> 16) & 0xff;
	g = (paletteram32[offset] >> 8) & 0xff;
	b = (paletteram32[offset] >> 0) & 0xff;

	palette_set_color(offset, r, g, b);
}

WRITE32_HANDLER(konamigx_palette2_w)
{
	int r, g, b;

	COMBINE_DATA(&gx_subpaletteram32[offset]);

	offset += (0x8000 / 4);

	COMBINE_DATA(&paletteram32[offset]);

	r = (paletteram32[offset] >> 16) & 0xff;
	g = (paletteram32[offset] >> 8) & 0xff;
	b = (paletteram32[offset] >> 0) & 0xff;

	palette_set_color(offset, r, g, b);
}

/**
 * Main monitor for type 3
 */
static void konamigx_set_color_555(int pen, UINT16 data)
{
	int r = data & 0x1f;
	int g = (data >> 5) & 0x1f;
	int b = (data >> 10) & 0x1f;

	palette_set_color(pen, (r << 3) | (r >> 2), (g << 3) | (g >> 2), (b << 3) | (b >> 2));
}

WRITE32_HANDLER(konamigx_555_palette_w)
{
	COMBINE_DATA(&paletteram32[offset]);

	/* two xBBBBBGGGGGRRRRR entries for each long word */
	konamigx_set_color_555(offset * 2, paletteram32[offset] >> 16);
	konamigx_set_color_555(offset * 2 + 1, paletteram32[offset] & 0xffff);
}

/**
 * Sub monitor for type 3: only stored, as the sub monitor is not shown
 */
WRITE32_HANDLER(konamigx_555_palette2_w)
{
	COMBINE_DATA(&gx_subpaletteram32[offset]);
}

/**
 * Type 3 bank register: ROZ tile map bank and sprite list bank of the monitor being drawn
 */
WRITE32_HANDLER(konamigx_type3_bank_w)
{
	if (!(mem_mask & 0xff000000)) {
		gx_type3_roz_bank = (data >> 28) & 1;
		gx_spriteram_bank = (data >> 24) & 1;
	}
}

WRITE32_HANDLER(konamigx_tilebank_w)
{
	if (!(mem_mask & 0xff000000))
		gx_tilebanks[offset * 4] = (data >> 24) & 0xff;
	if (!(mem_mask & 0xff0000))
		gx_tilebanks[offset * 4 + 1] = (data >> 16) & 0xff;
	if (!(mem_mask & 0xff00))
		gx_tilebanks[offset * 4 + 2] = (data >> 8) & 0xff;
	if (!(mem_mask & 0xff))
		gx_tilebanks[offset * 4 + 3] = data & 0xff;
}

/**
 * Type 1 RAM-based PSAC tilemap
 */
WRITE32_HANDLER(konamigx_t1_psacmap_w)
{
	COMBINE_DATA(&gx_psacram[offset]);

	/* Racin' Force samples the map directly and has no tilemaps */
	if (gx_psac_tilemap) {
		tilemap_mark_tile_dirty(gx_psac_tilemap, offset / 2);
		tilemap_mark_tile_dirty(gx_psac_tilemap2, offset / 2);
	}
}

/**
 * Type 4 RAM-based PSAC tilemap
 */
WRITE32_HANDLER(konamigx_t4_psacmap_w)
{
	COMBINE_DATA(&gx_psacram[offset]);

	tilemap_mark_tile_dirty(gx_psac_tilemap, offset * 2);
	tilemap_mark_tile_dirty(gx_psac_tilemap, offset * 2 + 1);
}

