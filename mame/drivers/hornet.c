// license:BSD-3-Clause
// copyright-holders:Ville Linde
/*
 * Konami Hornet System
 *
 * Driver by Ville Linde
 *
 * Hardware configurations:
 *
 * Game            | ID        | CPU PCB      | CG Board(s)   | LAN PCB
 * Gradius 4       | GX837     | GN715(A)     | GN715(B)      |
 * Silent Scope    | GQ830     | GN715(A)     | 2x GN715(B)   |
 * Silent Scope 2  | GQ931     | GN715(A)     | 2x GQ871(B)   | GQ931(H)
 *
 * Top Board GN715 PWB(A)A
 * |--------------------------------------------------------------|
 * |                                                              |
 * |                                                        PAL   |
 * |               PAL               68EC000          837A08.7S   |
 * |NE5532         PAL                                            |
 * |                         DRM1M4SJ8                            |
 * |NE5532                                                        |
 * |     SM5877              RF5C400                              |
 * |                                                              |
 * |     SM5877     16.9344MHz                                    |
 * |                SRAM256K               837A10.14P  837A05.14T |
 * |                                                              |
 * |                SRAM256K               837A09.16P  837A04.16T |
 * |  ADC12138                                                    |
 * |             056800                                           |
 * |                                                              |
 * |                      MACH111                                 |
 * |                                                              |
 * |                      DRAM16X16                      PPC403GA |
 * |                                   837C01.27P                 |
 * |                                                              |
 * |                      DRAM16X16                               |
 * | 4AK16                                                        |
 * |                                                              |
 * |                                                              |
 * | 0038323  PAL                                        7.3728MHz|
 * | E9825                                                        |
 * |                                                     50.000MHz|
 * |                                                              |
 * |M48T58Y-70PC1                                        64.000MHz|
 * |--------------------------------------------------------------|
 *
 * Notes:
 *     DRM1M4SJ8 = Fujitsu 81C4256 DRAM (SOJ24)
 *     SRAM256K = Cypress CY7C199 SRAM (SOJ28)
 *     DRAM16X16 = Fujitsu 8118160A-60 DRAM (SOJ42)
 *     0038323 E9825 = SOIC8, I've seen a similar chip in the security cart of System573
 *     M48T58Y-70PC1 = ST Timekeeper RAM
 *
 * Bottom Board GN715 PWB(B)A
 * |--------------------------------------------------------------|
 * |                                                              |
 * |JP1                                          4M EDO   4M EDO  |
 * |                                                              |
 * |  4M EDO 4M EDO      TEXELFX                                  |
 * |                                                       4M EDO |
 * |  4M EDO 4M EDO                  PIXELFX               4M EDO |
 * |                                                              |
 * |  4M EDO 4M EDO                                KONAMI         |
 * |                                   50MHz       0000033906     |
 * |  4M EDO 4M EDO                                               |
 * |                       256KSRAM 256KSRAM                      |
 * |                                                              |
 * |         AV9170                     1MSRAM 1MSRAM             |
 * | MC44200                                                      |
 * |                       256KSRAM 256KSRAM                      |
 * |                                    1MSRAM 1MSRAM             |
 * |                                               837A13.24U     |
 * |  KONAMI    MACH111                                 837A15.24V|
 * |  0000037122                        1MSRAM 1MSRAM             |
 * |                       ADSP-21062                             |
 * |                       SHARC    36.00MHz                      |
 * |1MSRAM                              1MSRAM 1MSRAM             |
 * |                                                              |
 * |1MSRAM                  PAL  PAL                              |
 * |           256KSRAM                            837A14.32U     |
 * |1MSRAM     256KSRAM                                 837A16.32V|
 * |           256KSRAM                                           |
 * |1MSRAM                                                        |
 * |           JP2                                                |
 * |--------------------------------------------------------------|
 *
 * Notes:
 *     4M EDO = SM81C256K16CJ-35 RAM 66MHz
 *     1MSRAM = CY7C109-25VC
 *     256KSRAM = W24257AJ-15
 *     TEXELFX = 3DFX 500-0004-02 BD0665.1 TMU (QFP208)
 *     PIXELFX = 3DFX 500-0003-03 F001701.1 FBI (QFP240)
 *     JP1 = Jumper set to SCR. Alt. setting is TWN
 *     JP2 = Jumper set for MASTER, Alt. setting SLAVE
 *
 * LAN PCB: GQ931 PWB(H)      (C) 1999 Konami
 *
 * 2 x LAN ports, LANC(1) & LANC(2)
 * 1 x 32.0000MHz Oscillator
 *
 *      HYC2485S  SMC ARCNET Media Transceiver, RS485 5Mbps-2.5Mbps
 * 8E   931A19    Konami 32meg masked ROM, ROM0 (compressed GFX data?)
 * 6E   931A20    Konami 32meg masked ROM, ROM1 (compressed GFX data?)
 * 12F  XC9536    Xilinx  CPLD,  44 pin PLCC, Konami no. Q931H1
 * 12C  XCS10XL   Xilinx  FPGA, 100 pin PQFP, Konami no. 4C
 * 12B  CY7C199   Cypress 32kx8 SRAM
 * 8B   AT93C46   Atmel 1K serial EEPROM, 8 pin SOP
 * 16G  DS2401    Dallas Silicon Serial Number IC, 6 pin SOP
 *
 * GFX PCB:  GQ871 PWB(B)A    (C) 1999 Konami
 *
 * There are no ROMs on the two GFX PCBs, all sockets are empty.
 * Prior to the game starting there is a message saying downloading data.
 *
 * Jumpers set on GFX PCB to main monitor:
 * 4A   set to TWN (twin GFX PCBs)
 * 37D  set to Master
 *
 * Jumpers set on GFX PCB to scope monitor:
 * 4A   set to TWN (twin GFX PCBs)
 * 37D  set to Slave
 *
 * 1 x 64.0000MHz
 * 1 x 36.0000MHz  (to 27L, ADSP)
 *
 * 21E  AV9170           ICS, Clock synchroniser and multiplier
 *
 * 27L  ADSP-21062       Analog Devices SHARC ADSP, 512k flash, Konami no. 022M16C
 * 15T  0000033906       Konami Custom, 160 pin PQFP
 * 19R  W241024AI-20     Winbond, 1Meg SRAM
 * 22R  W241024AI-20     Winbond, 1Meg SRAM
 * 25R  W241024AI-20     Winbond, 1Meg SRAM
 * 29R  W241024AI-20     Winbond, 1Meg SRAM
 * 19P  W241024AI-20     Winbond, 1Meg SRAM
 * 22P  W241024AI-20     Winbond, 1Meg SRAM
 * 25P  W241024AI-20     Winbond, 1Meg SRAM
 * 29P  W241024AI-20     Winbond, 1Meg SRAM
 * 18N  W24257AJ-15      Winbond, 256K SRAM
 * 14N  W24257AJ-15      Winbond, 256K SRAM
 * 18M  W24257AJ-15      Winbond, 256K SRAM
 * 14M  W24257AJ-15      Winbond, 256K SRAM
 *
 * 28D  000037122        Konami Custom, 208 pin PQFP
 * 33E  W24257AJ-15      Winbond, 256K SRAM
 * 33D  W24257AJ-15      Winbond, 256K SRAM
 * 33C  W24257AJ-15      Winbond, 256K SRAM
 * 27A  W241024AI-20     Winbond, 1Meg SRAM
 * 30A  W241024AI-20     Winbond, 1Meg SRAM
 * 32A  W241024AI-20     Winbond, 1Meg SRAM
 * 35A  W241024AI-20     Winbond, 1Meg SRAM
 *
 * 7K   500-0010-01      3DFX, Texture processor
 * 16F  SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 13F  SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 9F   SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 5F   SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 16D  SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 13D  SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 9D   SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 5D   SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 *
 * 9P   500-0009-01      3DFX, Pixel processor
 * 10U  SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 7U   SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 3S   SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 * 3R   SM81C256K16CJ-25 Silicon Magic 100MHz EDO RAM, 4Meg
 *
 * 27G  XC9536           Xilinx, CPLD, Konami no. Q830B1
 * 21C  MC44200FT        Motorola, 3 Channel video D/A converter
 */

/*
 * Differences from MAME:
 * The machine with a single video board declares the OpenGL rendering of
 * voodoogl.c, and the rows of the K037122 drawn over it.
 *
 * The backup memory of Gradius IV starts with the factory settings, so the game starts without
 * passing from the test menu.
 *
 * Silent Scope and Silent Scope 2:
 * - The two monitors are drawn side by side in a single screen, with the one of the scope
 *   scaled to the size of the main one.
 * - The backup memory starts with the default settings and with the rifle calibrated for the
 *   range of the inputs, so the games start without passing from the test menu.
 * - The serial number and the eeprom of the network board of Silent Scope 2, not dumped, are
 *   replaced by a pair accepted by the game, that otherwise stops with a hardware error.
 * - The interrupt of the second video board is asserted again during its vblank, because the
 *   PowerPC core takes only one interrupt for each assertion, and the games count them.
 * - The CPUs don't wait for each other in the accesses to the shared memory of the video boards,
 *   to halve the time of the boot.
 * - The table with the positions of the blocks of the textures of Silent Scope 2 is replaced in
 *   RAM, because with the original one the textures 256 texels wide have holes.
 */

#include "driver.h"
#include "osdgl.h"
#include "cpu/powerpc/ppc.h"
#include "cpu/sharc/sharc.h"
#include "machine/adc1213x.h"
#include "machine/ds2401.h"
#include "machine/eeprom.h"
#include "machine/konppc.h"
#include "vidhrdw/voodoo.h"
#include "machine/timekpr.h"
#include "machine/x76f041.h"
#include "sound/rf5c400.h"

/* K037122 Tilemap chip (move to konamiic.c ?) */

#define MAX_K037122_CHIPS 2

#define K037122_NUM_TILES 16384
#define K037122_NUM_COLORS 8192

/* origin of the visible area in the screen timing */
typedef struct {
	int x;
	int y;
} K037122_origin;

typedef struct {
	UINT32* tile_ram;
	UINT32* char_ram;
	UINT8* dirty_map;
	int gfx_index;
	int char_dirty;
	tilemap* layer_128; /* 128x128 */
	tilemap* layer_256; /* 256x64 */
	UINT32 tilemap_base;
	UINT32 palette_base;
	UINT32 reg[256];
} K037122_chip;

static K037122_chip K037122[MAX_K037122_CHIPS];

static const gfx_layout K037122_char_layout =
{
	8, 8,
	K037122_NUM_TILES,
	8,
	{ 0, 1, 2, 3, 4, 5, 6, 7 },
	{ 1 * 16, 0 * 16, 3 * 16, 2 * 16, 5 * 16, 4 * 16, 7 * 16, 6 * 16 },
	{ 0 * 128, 1 * 128, 2 * 128, 3 * 128, 4 * 128, 5 * 128, 6 * 128, 7 * 128 },
	8 * 128
};

INLINE void K037122_tile_info(int which, int tile_index)
{
	const K037122_chip* k = &K037122[which];
	UINT32 val = k->tile_ram[tile_index + (k->tilemap_base / 4)];
	int color = ((val >> 17) & 0x1f) + which * (K037122_NUM_COLORS / 256);
	int tile = val & 0x3fff;
	int flags = 0;

	if (val & 0x400000)
		flags |= TILE_FLIPX;
	if (val & 0x800000)
		flags |= TILE_FLIPY;

	SET_TILE_INFO(k->gfx_index, tile, color, flags);
}

static void K037122_tile_info_0(int tile_index)
{
	K037122_tile_info(0, tile_index);
}

static void K037122_tile_info_1(int tile_index)
{
	K037122_tile_info(1, tile_index);
}

/**
 * Decode again all the characters
 */
static void K037122_postload(void* param)
{
	K037122_chip* k = param;

	memset(k->dirty_map, 1, K037122_NUM_TILES);
	k->char_dirty = 1;
}

static int K037122_vh_start(int which)
{
	K037122_chip* k = &K037122[which];
	void (*tile_info)(int) = which ? K037122_tile_info_1 : K037122_tile_info_0;

	memset(k, 0, sizeof(*k));
	k->tilemap_base = 0x8000;

	for (k->gfx_index = 0; k->gfx_index < MAX_GFX_ELEMENTS; ++k->gfx_index)
		if (Machine->gfx[k->gfx_index] == 0)
			break;
	if (k->gfx_index == MAX_GFX_ELEMENTS)
		return 1;

	k->char_ram = auto_malloc(0x200000);
	k->tile_ram = auto_malloc(0x20000);
	k->dirty_map = auto_malloc(K037122_NUM_TILES);

	k->layer_128 = tilemap_create(tile_info, tilemap_scan_rows, TILEMAP_TRANSPARENT, 8, 8, 128, 128);
	k->layer_256 = tilemap_create(tile_info, tilemap_scan_rows, TILEMAP_TRANSPARENT, 8, 8, 256, 64);
	if (!k->layer_128 || !k->layer_256)
		return 1;

	tilemap_set_transparent_pen(k->layer_128, 0);
	tilemap_set_transparent_pen(k->layer_256, 0);

	memset(k->char_ram, 0, 0x200000);
	memset(k->tile_ram, 0, 0x20000);
	memset(k->dirty_map, 0, K037122_NUM_TILES);

	state_save_register_item_pointer("K037122", which, k->char_ram, 0x200000 / 4);
	state_save_register_item_pointer("K037122", which, k->tile_ram, 0x20000 / 4);
	state_save_register_item("K037122", which, k->tilemap_base);
	state_save_register_item("K037122", which, k->palette_base);
	state_save_register_item_array("K037122", which, k->reg);
	state_save_register_func_postload_ptr(K037122_postload, k);

	Machine->gfx[k->gfx_index] = allocgfx(&K037122_char_layout);
	if (!Machine->gfx[k->gfx_index])
		return 1;
	decodegfx(Machine->gfx[k->gfx_index], (UINT8*)k->char_ram, 0, Machine->gfx[k->gfx_index]->total_elements);

	if (Machine->drv->color_table_len) {
		Machine->gfx[k->gfx_index]->colortable = Machine->remapped_colortable;
		Machine->gfx[k->gfx_index]->total_colors = Machine->drv->color_table_len / 256;
	} else {
		Machine->gfx[k->gfx_index]->colortable = Machine->pens;
		Machine->gfx[k->gfx_index]->total_colors = Machine->drv->total_colors / 256;
	}

	return 0;
}

static void K037122_tile_update(int which)
{
	K037122_chip* k = &K037122[which];

	if (k->char_dirty) {
		int i;
		for (i = 0; i < K037122_NUM_TILES; i++) {
			if (k->dirty_map[i]) {
				k->dirty_map[i] = 0;
				decodechar(Machine->gfx[k->gfx_index], i, (UINT8*)k->char_ram, &K037122_char_layout);
			}
		}
		tilemap_mark_all_tiles_dirty(k->layer_128);
		tilemap_mark_all_tiles_dirty(k->layer_256);
		k->char_dirty = 0;
	}
}

static void K037122_tile_draw(int which, mame_bitmap* bitmap, const rectangle* cliprect, const K037122_origin* origin)
{
	K037122_chip* k = &K037122[which];
	tilemap* layer;
	INT32 x = (INT16)(k->reg[0x8] >> 16);
	INT32 y = (INT16)(k->reg[0x8] & 0xffff);
	INT32 incxx = (INT16)(k->reg[0xa] >> 16);
	INT32 incxy = (INT16)(k->reg[0xa] & 0xffff);
	INT32 incyx = (INT16)(k->reg[0x9] >> 16);
	INT32 incyy = (INT16)(k->reg[0x9] & 0xffff);

	if (k->reg[0xc] & 0x10000) {
		layer = k->layer_128;
		if (!(k->reg[0xd] & 0x10000))
			y -= 0x2000;
	} else {
		layer = k->layer_256;
		if (!(k->reg[0xd] & 0x10000))
			y -= 0x1000;
	}

	/* from 12.4 and 4.12 to 16.16, moving to the visible area */
	incxx <<= 4;
	incxy <<= 4;
	incyx <<= 4;
	incyy <<= 4;
	x = (x << 12) + origin->x * incxx + origin->y * incyx;
	y = (y << 12) + origin->x * incxy + origin->y * incyy;

	if (incxx == 1 << 16 && !incxy && !incyx && incyy == 1 << 16) {
		tilemap_set_scrollx(layer, 0, x >> 16);
		tilemap_set_scrolly(layer, 0, y >> 16);
		tilemap_draw(bitmap, cliprect, layer, 0, 0);
	} else
		tilemap_draw_roz(bitmap, cliprect, layer, x, y, incxx, incxy, incyx, incyy, 0, 0, 0);
}

static void K037122_update_color(int which, int color)
{
	int r, g, b;
	UINT32 data = K037122[which].tile_ram[(K037122[which].palette_base / 4) + color];

	r = ((data >> 6) & 0x1f);
	g = ((data >> 0) & 0x3f);
	b = ((data >> 11) & 0x1f);

	b = (b << 3) | (b >> 2);
	g = (g << 2) | (g >> 3);
	r = (r << 3) | (r >> 2);

	palette_set_color(which * K037122_NUM_COLORS + color, r, g, b);
}

/* the PowerPC accesses the chip of the selected board */

static READ32_HANDLER(K037122_sram_r)
{
	return K037122[get_cgboard_id()].tile_ram[offset];
}

static WRITE32_HANDLER(K037122_sram_w)
{
	int which = get_cgboard_id();
	K037122_chip* k = &K037122[which];
	UINT32 address = offset * 4;

	COMBINE_DATA(k->tile_ram + offset);

	if (address >= k->palette_base && address < k->palette_base + 0x8000)
		K037122_update_color(which, (address - k->palette_base) / 4);

	if (address >= k->tilemap_base && address < k->tilemap_base + 0x10000) {
		tilemap_mark_tile_dirty(k->layer_128, (address - k->tilemap_base) / 4);
		tilemap_mark_tile_dirty(k->layer_256, (address - k->tilemap_base) / 4);
	}
}

static READ32_HANDLER(K037122_char_r)
{
	const K037122_chip* k = &K037122[get_cgboard_id()];
	int bank = k->reg[0x30 / 4] & 0x7;

	return k->char_ram[offset + (bank * (0x40000 / 4))];
}

static WRITE32_HANDLER(K037122_char_w)
{
	K037122_chip* k = &K037122[get_cgboard_id()];
	int bank = k->reg[0x30 / 4] & 0x7;
	UINT32 addr = offset + (bank * (0x40000 / 4));

	COMBINE_DATA(k->char_ram + addr);
	k->dirty_map[addr / 32] = 1;
	k->char_dirty = 1;
}

static READ32_HANDLER(K037122_reg_r)
{
	switch (offset) {
	case 0x14 / 4 :
		return 0x000003fa;
	}
	return K037122[get_cgboard_id()].reg[offset];
}

static WRITE32_HANDLER(K037122_reg_w)
{
	int which = get_cgboard_id();
	K037122_chip* k = &K037122[which];

	COMBINE_DATA(k->reg + offset);

	if (offset == 0x34 / 4 && !(mem_mask & 0x0000ffff)) {
		/* the tilemap is at the start unless the palette is there */
		UINT32 palette_base = (k->reg[offset] & 4) ? 0x18000 : 0;
		UINT32 tilemap_base = (k->reg[offset] & 4) ? 0 : 0x8000;

		if (palette_base != k->palette_base) {
			int i;

			k->palette_base = palette_base;
			k->tilemap_base = tilemap_base;
			for (i = 0; i < K037122_NUM_COLORS; ++i)
				K037122_update_color(which, i);
			tilemap_mark_all_tiles_dirty(k->layer_128);
			tilemap_mark_all_tiles_dirty(k->layer_256);
		}
	}
}

static int voodoo_version = 0;

/* the two monitors are side by side, the main one and the one in the scope of the rifle */
#define SCREEN_WIDTH 512
#define SCREEN_HEIGHT 384
#define SCOPE_WIDTH 768
#define SCOPE_HEIGHT 236

static const K037122_origin main_origin = { 41, 27 };
static const K037122_origin scope_origin = { 106, 17 };

static mame_bitmap* scope_bitmap;

static UINT32* work_ram;

/* position in the work RAM of the table of the texture blocks, 0 if the game doesn't have it */
static offs_t texture_table;

/**
 * Fix the position of the blocks of the textures of Silent Scope 2.
 *
 * The program uploads the big textures in blocks of 0x2000 texels, and takes the position
 * of each block from this table, with a group of entries for each shape of the texture.
 * For the textures 256 texels wide the positions are not consecutive, and with the linear
 * texture memory of the emulated Voodoo the blocks overlap and leave holes. It's not a bad dump,
 * as two versions of the program have the same table. How the real board uses these positions
 * is unknown, so the table is replaced with consecutive blocks.
 *
 * The program is decompressed in RAM at every boot, also after a reset, so the table is
 * checked at every frame. Nothing is written if any entry is different, because the RAM
 * holds something else until the end of the decompression.
 */
static void texture_table_fix(void)
{
	static const UINT32 original[] = {
		0x0800, 0x2000, 0x2800, 0x8000, 0x8800, 0xa000, 0xa800, /* 256x256 */
		0x2000, 0x4000, 0x6000, /* 128x256 */
		0x2000, /* 64x256 */
		0x0800, 0x2000, 0x2800, /* 256x128 */
		0x0800, /* 256x64 */
		0x2000 /* 128x128 */
	};
	static const UINT32 linear[] = {
		0x2000, 0x4000, 0x6000, 0x8000, 0xa000, 0xc000, 0xe000,
		0x2000, 0x4000, 0x6000,
		0x2000,
		0x2000, 0x4000, 0x6000,
		0x2000,
		0x2000
	};

	if (texture_table != 0 && memcmp(work_ram + texture_table, original, sizeof(original)) == 0)
		memcpy(work_ram + texture_table, linear, sizeof(linear));
}

static void voodoo_vblank_0(int state)
{
	cpunum_set_input_line(0, INPUT_LINE_IRQ0, state ? ASSERT_LINE : CLEAR_LINE);
}

static mame_timer* scope_irq_timer;

static void scope_irq_callback(int param)
{
	cpunum_set_input_line(0, INPUT_LINE_IRQ1, ASSERT_LINE);
}

/**
 * The interrupt line is active for the whole vblank, and the handler runs again and again.
 *
 * The game relies on it, because it updates the scope only once every 57 interrupts.
 * The PowerPC core generates a single interrupt when the line is asserted, and none if it's
 * masked, like it is inside the handler, so the line is asserted continuously.
 */
static void voodoo_vblank_1(int state)
{
	if (state) {
		texture_table_fix();
		timer_adjust(scope_irq_timer, TIME_NOW, 0, TIME_IN_USEC(20));
	} else {
		timer_adjust(scope_irq_timer, TIME_NEVER, 0, 0);
		cpunum_set_input_line(0, INPUT_LINE_IRQ1, CLEAR_LINE);
	}
}

VIDEO_START(hornet)
{
	if (voodoo_start(0, voodoo_version ? VOODOO_2 : VOODOO_1, 2, 4, 0))
		return 1;

	return K037122_vh_start(0);
}

VIDEO_START(hornet_2board)
{
	int i;

	scope_bitmap = auto_bitmap_alloc(SCOPE_WIDTH, SCOPE_HEIGHT);
	if (!scope_bitmap)
		return 1;

	for (i = 0; i < 2; ++i) {
		if (voodoo_start(i, voodoo_version ? VOODOO_2 : VOODOO_1, 2, 4, 0))
			return 1;
		voodoo_set_fixed_screen(i, 1);
		if (K037122_vh_start(i))
			return 1;
	}

	scope_irq_timer = timer_alloc(scope_irq_callback);
	voodoo_set_vblank_callback(0, voodoo_vblank_0);
	voodoo_set_vblank_callback(1, voodoo_vblank_1);

	state_save_register_global_bitmap(scope_bitmap);

	return 0;
}

VIDEO_UPDATE(hornet)
{
	voodoo_update(0, bitmap, cliprect);

	osd_gl_layer_write(cliprect->min_y, cliprect->max_y);
	K037122_tile_update(0);
	K037122_tile_draw(0, bitmap, cliprect, &main_origin);
}

/**
 * Draw the image of the scope at the right of the main one.
 *
 * It has a different resolution, but both the monitors are 4:3, so it's interpolated
 * at the size of the main one.
 */
static void scope_draw(mame_bitmap* bitmap, const rectangle* cliprect)
{
	int x, y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		int sy = y * ((SCOPE_HEIGHT - 1) * 256) / (SCREEN_HEIGHT - 1);
		int fy = sy & 0xff;
		const UINT32* line0 = (const UINT32*)scope_bitmap->line[sy >> 8];
		const UINT32* line1 = (const UINT32*)scope_bitmap->line[(sy >> 8) + (fy != 0)];
		UINT32* dst = (UINT32*)bitmap->line[y] + SCREEN_WIDTH;

		/* every two pixels are made from three ones */
		for (x = 0; x < SCOPE_WIDTH; x += 3) {
			UINT32 rb[3], g[3];
			int i;

			for (i = 0; i < 3; ++i) {
				UINT32 p0 = line0[x + i];
				UINT32 p1 = line1[x + i];

				rb[i] = (((p0 & 0xff00ff) * (256 - fy) + (p1 & 0xff00ff) * fy) >> 8) & 0xff00ff;
				g[i] = (((p0 & 0x00ff00) * (256 - fy) + (p1 & 0x00ff00) * fy) >> 8) & 0x00ff00;
			}

			*dst++ = (((rb[0] * 171 + rb[1] * 85) >> 8) & 0xff00ff) | (((g[0] * 171 + g[1] * 85) >> 8) & 0x00ff00);
			*dst++ = (((rb[2] * 171 + rb[1] * 85) >> 8) & 0xff00ff) | (((g[2] * 171 + g[1] * 85) >> 8) & 0x00ff00);
		}
	}
}

VIDEO_UPDATE(hornet_2board)
{
	rectangle clip;

	clip.min_x = 0;
	clip.max_x = SCREEN_WIDTH - 1;
	clip.min_y = cliprect->min_y;
	clip.max_y = cliprect->max_y;
	voodoo_update(0, bitmap, &clip);
	K037122_tile_update(0);
	K037122_tile_draw(0, bitmap, &clip, &main_origin);

	clip.max_x = SCOPE_WIDTH - 1;
	clip.min_y = 0;
	clip.max_y = SCOPE_HEIGHT - 1;
	voodoo_update(1, scope_bitmap, &clip);
	K037122_tile_update(1);
	K037122_tile_draw(1, scope_bitmap, &clip, &scope_origin);
	scope_draw(bitmap, cliprect);
}

/* the boards with the rifle have two converters, both of them connected to it */
static int has_rifle;

static double rifle_adc_callback(int input)
{
	return input < 2 ? readinputport(4 + input) / 2047.0 : 0;
}

/* the X76F041 security eeprom is fitted only on the sets that provide its content */
static int has_x76f041;

static READ32_HANDLER(sysreg_r)
{
	UINT32 r = 0;
	if (offset == 0) {
		if (!(mem_mask & 0xff000000)) {
			r |= readinputport(0) << 24;
		}
		if (!(mem_mask & 0x00ff0000)) {
			UINT32 value = readinputport(1);

			if (has_rifle)
				value = (value & ~0x07) | adc1213x_do_r(1) | (adc1213x_eoc_r(1) << 2);
			r |= value << 16;
		}
		if (!(mem_mask & 0x0000ff00)) {
			r |= readinputport(2) << 8;
		}
		if (!(mem_mask & 0x000000ff)) {
			if (has_rifle)
				r |= 0xf0 | adc1213x_do_r(0) | (adc1213x_eoc_r(0) << 2);
			else
				r |= 0xf7;
			if (has_x76f041) /* EEPDO */
				r |= x76f041_sda_read(0) << 3;
		}
	} else if (offset == 1) {
		if (!(mem_mask & 0xff000000)) {
			r |= readinputport(3) << 24;
		}
	}
	return r;
}

static WRITE32_HANDLER(sysreg_w)
{
	if (offset == 0) {
		if (!(mem_mask & 0x0000ff00) && has_rifle) { /* Parallel data register */
			adc1213x_cs_w(1, (data >> 12) & 1);
			adc1213x_conv_w(1, (data >> 11) & 1);
			adc1213x_di_w(1, (data >> 13) & 1);
			adc1213x_sclk_w(1, (data >> 15) & 1);
		}
		if (!(mem_mask & 0x000000ff) && has_x76f041) /* System Register 0, EEPCS */
			x76f041_cs_write(0, (data >> 6) & 1);
		return;
	}
	if (offset == 1) {
		if (!(mem_mask & 0xff000000) && has_x76f041) { /* System Register 1 */
			x76f041_rst_write(0, (data >> 26) & 1);
			x76f041_sda_write(0, (data >> 25) & 1);
			x76f041_scl_write(0, (data >> 24) & 1);
		}
		if (!(mem_mask & 0xff000000) && has_rifle) {
			adc1213x_cs_w(0, (data >> 27) & 1);
			adc1213x_conv_w(0, (data >> 26) & 1);
			adc1213x_di_w(0, (data >> 25) & 1);
			adc1213x_sclk_w(0, (data >> 24) & 1);
		}
		if (!(mem_mask & 0x000000ff)) {
			/*
			 * With two boards the bit is always set, also when the interrupt is not the one
			 * acknowledged. It's cleared at the end of the vblank.
			 */
			if ((data & 0x80) && !has_rifle) { /* CG Board 1 IRQ Ack */
				cpunum_set_input_line(0, INPUT_LINE_IRQ1, CLEAR_LINE);
			}
			if (data & 0x40) { /* CG Board 0 IRQ Ack */
				cpunum_set_input_line(0, INPUT_LINE_IRQ0, CLEAR_LINE);
			}
			set_cgboard_id((data >> 4) & 0x3);
		}
		return;
	}
}

static UINT8 sndto68k[16], sndtoppc[2]; /* read/write split mapping */

static READ32_HANDLER(ppc_sound_r)
{
	UINT32 r = 0;

	if (!(mem_mask & 0xff000000)) {
		r |= sndtoppc[0] << 24;
	}
	if (!(mem_mask & 0x00ff0000)) {
		r |= sndtoppc[1] << 16;
	}

	return r;
}

INLINE void write_snd_ppc(int reg, int val)
{
	sndto68k[reg] = val;

	if (reg == 7) {
		cpunum_set_input_line(1, INPUT_LINE_IRQ2, PULSE_LINE);
	}
}

static WRITE32_HANDLER(ppc_sound_w)
{
	int reg = 0, val = 0;

	if (!(mem_mask & 0xff000000)) {
		reg = offset * 4;
		val = data >> 24;
		write_snd_ppc(reg, val);
	}

	if (!(mem_mask & 0x00ff0000)) {
		reg = (offset * 4) + 1;
		val = (data >> 16) & 0xff;
		write_snd_ppc(reg, val);
	}

	if (!(mem_mask & 0x0000ff00)) {
		reg = (offset * 4) + 2;
		val = (data >> 8) & 0xff;
		write_snd_ppc(reg, val);
	}

	if (!(mem_mask & 0x000000ff)) {
		reg = (offset * 4) + 3;
		val = (data >> 0) & 0xff;
		write_snd_ppc(reg, val);
	}
}

static int comm_rombank = 0;

static WRITE32_HANDLER(comm1_w)
{
	logerror("comm1_w: %08X, %08X, %08X\n", offset, data, mem_mask);
}

static WRITE32_HANDLER(comm_rombank_w)
{
	int bank = data >> 24;
	if (memory_region(REGION_USER3))
		if (bank != comm_rombank) {
			comm_rombank = bank & 0x7f;
			memory_set_bankptr(1, memory_region(REGION_USER3) + (comm_rombank * 0x10000));
		}
}

static READ32_HANDLER(comm0_unk_r)
{
	logerror("comm0_unk_r: %08X, %08X\n", offset, mem_mask);
	return 0xffffffff;
}

static ADDRESS_MAP_START(hornet_map, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x003fffff) AM_MIRROR(0x80000000) AM_RAM AM_BASE(&work_ram) /* Work RAM */
	AM_RANGE(0x74000000, 0x740000ff) AM_MIRROR(0x80000000) AM_READWRITE(K037122_reg_r, K037122_reg_w)
	AM_RANGE(0x74020000, 0x7403ffff) AM_MIRROR(0x80000000) AM_READWRITE(K037122_sram_r, K037122_sram_w)
	AM_RANGE(0x74040000, 0x7407ffff) AM_MIRROR(0x80000000) AM_READWRITE(K037122_char_r, K037122_char_w)
	AM_RANGE(0x78000000, 0x7800ffff) AM_MIRROR(0x80000000) AM_READWRITE(cgboard_dsp_shared_r_ppc, cgboard_dsp_shared_w_ppc)
	AM_RANGE(0x780c0000, 0x780c0003) AM_MIRROR(0x80000000) AM_READWRITE(cgboard_dsp_comm_r_ppc, cgboard_dsp_comm_w_ppc)
	AM_RANGE(0x7d000000, 0x7d00ffff) AM_MIRROR(0x80000000) AM_READ(sysreg_r)
	AM_RANGE(0x7d010000, 0x7d01ffff) AM_MIRROR(0x80000000) AM_WRITE(sysreg_w)
	AM_RANGE(0x7d020000, 0x7d021fff) AM_MIRROR(0x80000000) AM_READWRITE(timekeeper_0_32be_r, timekeeper_0_32be_w) /* M48T58Y RTC/NVRAM */
	AM_RANGE(0x7d030000, 0x7d030007) AM_MIRROR(0x80000000) AM_READWRITE(ppc_sound_r, ppc_sound_w)
	AM_RANGE(0x7d042000, 0x7d043fff) AM_MIRROR(0x80000000) AM_RAM /* COMM BOARD 0 */
	AM_RANGE(0x7d044000, 0x7d044007) AM_MIRROR(0x80000000) AM_READ(comm0_unk_r)
	AM_RANGE(0x7d048000, 0x7d048003) AM_MIRROR(0x80000000) AM_WRITE(comm1_w)
	AM_RANGE(0x7d04a000, 0x7d04a003) AM_MIRROR(0x80000000) AM_WRITE(comm_rombank_w)
	AM_RANGE(0x7d050000, 0x7d05ffff) AM_MIRROR(0x80000000) AM_ROMBANK(1) /* COMM BOARD 1 */
	AM_RANGE(0x7e000000, 0x7e7fffff) AM_MIRROR(0x80000000) AM_ROM AM_REGION(REGION_USER2, 0) /* Data ROM */
	AM_RANGE(0x7f000000, 0x7f1fffff) AM_MIRROR(0x80000000) AM_ROM AM_SHARE(2)
	AM_RANGE(0x7fe00000, 0x7fffffff) AM_MIRROR(0x80000000) AM_ROM AM_REGION(REGION_USER1, 0) AM_SHARE(2) /* Program ROM */
ADDRESS_MAP_END

static void* m68k_timer;
static int m68k_irq1_enable;

static void m68k_timer_tick(int param)
{
	if (m68k_irq1_enable) {
		cpunum_set_input_line(1, INPUT_LINE_IRQ1, PULSE_LINE);
	}
}

static READ16_HANDLER(sndcomm68k_r)
{
	return sndto68k[offset];
}

static WRITE16_HANDLER(sndcomm68k_w)
{
	if (offset == 4) {
		m68k_irq1_enable = data & 0x1;
	}

	logerror("sndcomm68k_w: %08X, %08X, %08X at %08X\n", data, offset, mem_mask, activecpu_get_pc());
	sndtoppc[offset] = data;
}

static ADDRESS_MAP_START(sound_memmap, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x07ffff) AM_ROM
	AM_RANGE(0x100000, 0x10ffff) AM_RAM /* Work RAM */
	AM_RANGE(0x200000, 0x200fff) AM_READWRITE(RF5C400_0_r, RF5C400_0_w) /* Ricoh RF5C400 */
	AM_RANGE(0x300000, 0x30000f) AM_READ(sndcomm68k_r)
	AM_RANGE(0x300000, 0x30000f) AM_WRITE(sndcomm68k_w)
ADDRESS_MAP_END

static UINT32 * sharc_dataram[2];

static READ32_HANDLER(dsp_dataram0_r)
{
	return sharc_dataram[0][offset] & 0xffff;
}

static WRITE32_HANDLER(dsp_dataram0_w)
{
	sharc_dataram[0][offset] = data;
}

static READ32_HANDLER(dsp_dataram1_r)
{
	return sharc_dataram[1][offset] & 0xffff;
}

static WRITE32_HANDLER(dsp_dataram1_w)
{
	sharc_dataram[1][offset] = data;
}

/* Konami 033906 seems to be a PCI bridge chip between SHARC and 3dfx chips */

static UINT32 pci_3dfx_reg[256];

READ32_HANDLER(pci_3dfx_r)
{
	switch (offset) {
	case 0x00 :              return 0x0001121a; /* PCI Vendor ID (0x121a = 3dfx), Device ID (0x0001 = Voodoo) */
	case 0x02 :              return 0x04000000; /* Revision ID */
	case 0x04 :              return pci_3dfx_reg[0x04]; /* memBaseAddr */
	case 0x0f :              return pci_3dfx_reg[0x0f]; /* interrupt_line, interrupt_pin, min_gnt, max_lat */

	default :
		fatalerror("pci_3dfx_r: %08X at %08X", offset, activecpu_get_pc());
	}
	return 0;
}

WRITE32_HANDLER(pci_3dfx_w)
{
	switch (offset) {
	case 0x00 :
		break;

	case 0x01 : /* command register */
		break;

	case 0x04 : /* memBaseAddr */
	{
		if (data == 0xffffffff) {
			pci_3dfx_reg[0x04] = 0xff000000;
		} else {
			pci_3dfx_reg[0x04] = data & 0xff000000;
		}
		break;
	}

	case 0x0f : /* interrupt_line, interrupt_pin, min_gnt, max_lat */
	{
		pci_3dfx_reg[0x0f] = data;
		break;
	}

	case 0x10 : /* initEnable */
	{
		voodoo_set_init_enable(0, data);
		break;
	}

	case 0x11 : /* busSnoop0 */
	case 0x12 : /* busSnoop1 */
		break;

	case 0x38 : /* ??? */
		break;

	default :
		fatalerror("pci_3dfx_w: %08X, %08X at %08X", data, offset, activecpu_get_pc());
	}
}

static ADDRESS_MAP_START(sharc0_map, ADDRESS_SPACE_DATA, 32)
	AM_RANGE(0x0400000, 0x041ffff) AM_READWRITE(cgboard_dsp_shared_r_sharc, cgboard_dsp_shared_w_sharc)
	AM_RANGE(0x0500000, 0x05fffff) AM_READWRITE(dsp_dataram0_r, dsp_dataram0_w)
	AM_RANGE(0x1400000, 0x14fffff) AM_RAM
	AM_RANGE(0x2400000, 0x27fffff) AM_READWRITE(voodoo_0_r, voodoo_0_w)
	AM_RANGE(0x3400000, 0x34000ff) AM_READWRITE(cgboard_dsp_comm_r_sharc, cgboard_dsp_comm_w_sharc)
	AM_RANGE(0x3500000, 0x35000ff) AM_READWRITE(pci_3dfx_r, pci_3dfx_w)
	AM_RANGE(0x3600000, 0x37fffff) AM_ROMBANK(5)
ADDRESS_MAP_END

static ADDRESS_MAP_START(hornet_2board_sharc0_map, ADDRESS_SPACE_DATA, 32)
	AM_RANGE(0x0400000, 0x041ffff) AM_READWRITE(cgboard_0_shared_sharc_r, cgboard_0_shared_sharc_w)
	AM_RANGE(0x0500000, 0x05fffff) AM_READWRITE(dsp_dataram0_r, dsp_dataram0_w)
	AM_RANGE(0x1400000, 0x14fffff) AM_RAM
	AM_RANGE(0x2400000, 0x27fffff) AM_READWRITE(voodoo_0_r, voodoo_0_w)
	AM_RANGE(0x3400000, 0x34000ff) AM_READWRITE(cgboard_0_comm_sharc_r, cgboard_0_comm_sharc_w)
	AM_RANGE(0x3500000, 0x35000ff) AM_READWRITE(cgboard_0_k033906_r, cgboard_0_k033906_w)
	AM_RANGE(0x3600000, 0x37fffff) AM_ROMBANK(5)
ADDRESS_MAP_END

static ADDRESS_MAP_START(hornet_2board_sharc1_map, ADDRESS_SPACE_DATA, 32)
	AM_RANGE(0x0400000, 0x041ffff) AM_READWRITE(cgboard_1_shared_sharc_r, cgboard_1_shared_sharc_w)
	AM_RANGE(0x0500000, 0x05fffff) AM_READWRITE(dsp_dataram1_r, dsp_dataram1_w)
	AM_RANGE(0x1400000, 0x14fffff) AM_RAM
	AM_RANGE(0x2400000, 0x27fffff) AM_READWRITE(voodoo_1_r, voodoo_1_w)
	AM_RANGE(0x3400000, 0x34000ff) AM_READWRITE(cgboard_1_comm_sharc_r, cgboard_1_comm_sharc_w)
	AM_RANGE(0x3500000, 0x35000ff) AM_READWRITE(cgboard_1_k033906_r, cgboard_1_k033906_w)
	AM_RANGE(0x3600000, 0x37fffff) AM_ROMBANK(6)
ADDRESS_MAP_END

INPUT_PORTS_START(hornet)
	PORT_START_TAG("IN0")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1)

	PORT_START_TAG("IN1")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)

	PORT_START_TAG("IN2")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Service Button") PORT_CODE(KEYCODE_7)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME(DEF_STR(Service_Mode)) PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("DSW")
	PORT_DIPNAME(0x80, 0x00, "Test Mode")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x80, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "Screen Flip (H)")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, "Screen Flip (V)")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, "DIP4")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, "DIP5")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x00, "Harness")
	PORT_DIPSETTING(0x04, "JVS")
	PORT_DIPSETTING(0x00, "JAMMA")
	PORT_DIPNAME(0x02, 0x02, "DIP7")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x01, 0x01, "Monitor Type")
	PORT_DIPSETTING(0x01, "24KHz")
	PORT_DIPSETTING(0x00, "15KHz")

INPUT_PORTS_END

INPUT_PORTS_START(sscope)
	PORT_INCLUDE(hornet)

	PORT_MODIFY("IN0")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Trigger")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_MODIFY("IN1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_MODIFY("DSW")
	PORT_DIPNAME(0x80, 0x00, "Skip Post")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "Disable Machine Init") /* it disables also the rifle */
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START_TAG("GUNX")
	PORT_BIT(0x7ff, 1000, IPT_LIGHTGUN_X) PORT_MINMAX(400, 1600) PORT_SENSITIVITY(60) PORT_KEYDELTA(15)

	PORT_START_TAG("GUNY")
	PORT_BIT(0x7ff, 1000, IPT_LIGHTGUN_Y) PORT_MINMAX(400, 1600) PORT_SENSITIVITY(60) PORT_KEYDELTA(15) PORT_REVERSE
INPUT_PORTS_END

static struct RF5C400interface rf5c400_interface =
{
	REGION_SOUND1
};

static ppc_config hornet_ppc_cfg =
{
	PPC_MODEL_403GA
};

static sharc_config sharc_cfg =
{
	BOOT_MODE_EPROM
};

/**
 * PowerPC interrupts
 *
 *  IRQ0:   Vblank
 *  IRQ2:   LANC
 *  DMA0
 *  NMI:    SCI
 */
static INTERRUPT_GEN(hornet_vblank)
{
	cpunum_set_input_line(0, INPUT_LINE_IRQ0, ASSERT_LINE);
}

static MACHINE_RESET(hornet)
{
	if (memory_region(REGION_USER3))
		memory_set_bankptr(1, memory_region(REGION_USER3));
	cpunum_set_input_line(2, INPUT_LINE_RESET, ASSERT_LINE);

	if (memory_region(REGION_USER5))
		memory_set_bankptr(5, memory_region(REGION_USER5));

	if (has_x76f041)
		x76f041_reset(0);
}

static void hornet_driver_state_save_register(void);

static MACHINE_START(hornet)
{
	hornet_driver_state_save_register();

	return 0;
}

static MACHINE_DRIVER_START(hornet)

	/* basic machine hardware */
	MDRV_CPU_ADD_TAG("main", PPC403, 64000000 / 2) /* PowerPC 403GA 32MHz */
	MDRV_CPU_CONFIG(hornet_ppc_cfg)
	MDRV_CPU_PROGRAM_MAP(hornet_map, 0)
	MDRV_CPU_VBLANK_INT(hornet_vblank, 1)

	MDRV_CPU_ADD(M68000, 64000000 / 4) /* 16MHz */
	MDRV_CPU_PROGRAM_MAP(sound_memmap, 0)

	MDRV_CPU_ADD_TAG("dsp", ADSP21062, 36000000)
	MDRV_CPU_CONFIG(sharc_cfg)
	MDRV_CPU_DATA_MAP(sharc0_map, 0)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_REAL_60HZ_VBLANK_DURATION)

	MDRV_MACHINE_START(hornet)
	MDRV_MACHINE_RESET(hornet)

	MDRV_NVRAM_HANDLER(timekeeper_0)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_RGB_DIRECT | VIDEO_SUPPORTS_OPENGL)
	MDRV_SCREEN_SIZE(64 * 8, 48 * 8)
	MDRV_VISIBLE_AREA(0 * 8, 64 * 8 - 1, 0 * 8, 48 * 8 - 1)
	MDRV_PALETTE_LENGTH(65536)

	MDRV_VIDEO_START(hornet)
	MDRV_VIDEO_UPDATE(hornet)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(RF5C400, 0)
	MDRV_SOUND_CONFIG(rf5c400_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)

MACHINE_DRIVER_END

static MACHINE_RESET(hornet_2board)
{
	if (memory_region(REGION_USER3))
		memory_set_bankptr(1, memory_region(REGION_USER3));
	cpunum_set_input_line(2, INPUT_LINE_RESET, ASSERT_LINE);
	cpunum_set_input_line(3, INPUT_LINE_RESET, ASSERT_LINE);

	memory_set_bankptr(5, memory_region(REGION_USER5));
	memory_set_bankptr(6, memory_region(REGION_USER5));

	adc1213x_reset(0);
	adc1213x_reset(1);
}

static MACHINE_DRIVER_START(nbapbp)
	MDRV_IMPORT_FROM(hornet)
	/*
	 * The revision B program polls the DSP in a handshake with timeouts of
	 * about 100us, at boot and at every frame. With the default interleave the
	 * PowerPC reaches the timeouts in its timeslice before the DSP answers,
	 * and the game stops with error 2 or waits forever for a frame.
	 */
	MDRV_INTERLEAVE(100)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(hornet_2board)

	MDRV_IMPORT_FROM(hornet)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_VBLANK_INT(NULL, 0) /* from the video boards */

	MDRV_CPU_MODIFY("dsp")
	MDRV_CPU_DATA_MAP(hornet_2board_sharc0_map, 0)

	MDRV_CPU_ADD(ADSP21062, 36000000)
	MDRV_CPU_CONFIG(sharc_cfg)
	MDRV_CPU_DATA_MAP(hornet_2board_sharc1_map, 0)

	MDRV_INTERLEAVE(100)

	MDRV_MACHINE_RESET(hornet_2board)

	MDRV_VIDEO_START(hornet_2board)
	MDRV_VIDEO_UPDATE(hornet_2board)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_RGB_DIRECT)
	MDRV_ASPECT_RATIO(8, 3)
	MDRV_SCREEN_SIZE(SCREEN_WIDTH * 2, SCREEN_HEIGHT)
	MDRV_VISIBLE_AREA(0, SCREEN_WIDTH * 2 - 1, 0, SCREEN_HEIGHT - 1)
	MDRV_PALETTE_LENGTH(65536)
MACHINE_DRIVER_END

static UINT8 jamma_rdata[1024];
static void jamma_r(int length)
{
	int i;
	for (i = 0; i < length; i++) {
		jamma_rdata[i] = 0;
	}
}

static UINT8 jamma_wdata[1024];
static void jamma_w(int length)
{
}

static UINT8 backup_ram[0x2000];
static DRIVER_INIT(hornet)
{
	init_konami_cgboard(0, CGBOARD_TYPE_HORNET);
	set_cgboard_texture_bank(5);
	sharc_dataram[0] = auto_malloc(0x100000 * sizeof(UINT32));

	m68k_timer = timer_alloc(m68k_timer_tick);
	timer_adjust(m68k_timer, TIME_IN_MSEC(1000.0 / (44100.0 / 128.0)), 0, TIME_IN_MSEC(1000.0 / (44100.0 / 128.0)));

	timekeeper_init(0, TIMEKEEPER_M48T58, backup_ram);
	has_x76f041 = 0;
	has_rifle = 0;

	ppc403_install_spu_tx_dma_handler(jamma_w, jamma_wdata);
	ppc403_install_spu_rx_dma_handler(jamma_r, jamma_rdata);
}

static DRIVER_INIT(hornet_2board)
{
	init_konami_cgboard(0, CGBOARD_TYPE_HORNET);
	init_konami_cgboard(1, CGBOARD_TYPE_HORNET);

	set_cgboard_texture_bank(5);
	sharc_dataram[0] = auto_malloc(0x100000 * sizeof(UINT32));
	sharc_dataram[1] = auto_malloc(0x100000 * sizeof(UINT32));

	m68k_timer = timer_alloc(m68k_timer_tick);
	timer_adjust(m68k_timer, TIME_IN_MSEC(1000.0 / (44100.0 / 128.0)), 0, TIME_IN_MSEC(1000.0 / (44100.0 / 128.0)));

	timekeeper_init(0, TIMEKEEPER_M48T58, backup_ram);
	has_x76f041 = 0;
	has_rifle = 1;
	adc1213x_init(0, rifle_adc_callback);
	adc1213x_init(1, rifle_adc_callback);

	ppc403_install_spu_tx_dma_handler(jamma_w, jamma_wdata);
	ppc403_install_spu_rx_dma_handler(jamma_r, jamma_rdata);

	/* the CPUs are interleaved enough, and the waits double the time of the boot */
	set_cgboard_cpu_wait(0);
}

static void nvram_patch(const UINT8* patch, int delta)
{
	while (*patch != 0xff) {
		int offset = (patch[0] << 8) | patch[1];
		memcpy(backup_ram + offset + delta, patch + 3, patch[2]);
		patch += 3 + patch[2];
	}
}

/*
 * Factory settings of Gradius IV, with the clock already adjusted, as offset, size and data.
 * The game stops with RTC CHECKSUM ERROR without them.
 */
static const UINT8 gradius4_nvram[] = {
	0x00, 0x10, 2, /* checksum */
	0x1e, 0xbd,
	0x00, 0x1a, 18,
	0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x14, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x03, 0x00,
	0x03, 0x00,
	0x00, 0x32, 78, /* best scores */
	0xdf, 0xd4, 0x46, 0xb5, 0xb1, 0x86, 0x00, 0x00, 0xaf, 0xc8, 0x52, 0xb5, 0xb1, 0x81, 0x00, 0x00,
	0x9c, 0x40, 0x4e, 0xb6, 0x31, 0x84, 0x00, 0x00, 0x88, 0xb8, 0x36, 0xb8, 0xb1, 0x85, 0x00, 0x00,
	0x75, 0x30, 0x36, 0xb3, 0x31, 0x82, 0x00, 0x00, 0x61, 0xa8, 0x2a, 0xb4, 0x71, 0x82, 0x00, 0x00,
	0x4e, 0x20, 0x8a, 0xb5, 0xf1, 0x8b, 0x00, 0x00, 0x3a, 0x98, 0x76, 0xb2, 0xb1, 0x85, 0x00, 0x00,
	0x27, 0x10, 0x5e, 0xb5, 0xf1, 0x81, 0x00, 0x00, 0x13, 0x88, 0x5e, 0xb5, 0xb1, 0x84,
	0xff
};

static DRIVER_INIT(gradius4)
{
	/* RTC data */
	backup_ram[0x00] = 0x47; /* 'G' */
	backup_ram[0x01] = 0x58; /* 'X' */
	backup_ram[0x02] = 0x38; /* '8' */
	backup_ram[0x03] = 0x33; /* '3' */
	backup_ram[0x04] = 0x37; /* '7' */
	backup_ram[0x05] = 0x00;
	backup_ram[0x06] = 0x11;
	backup_ram[0x07] = 0x06; /* 06 / 11 */
	backup_ram[0x08] = 0x19;
	backup_ram[0x09] = 0x98; /* 1998 */
	backup_ram[0x0a] = 0x4a; /* 'J' */
	backup_ram[0x0b] = 0x41; /* 'A' */
	backup_ram[0x0c] = 0x43; /* 'C' */
	backup_ram[0x0d] = 0x00;
	backup_ram[0x0e] = 0x02; /* checksum */
	backup_ram[0x0f] = 0xd7; /* checksum */

	nvram_patch(gradius4_nvram, 0);

	voodoo_version = 0;
	init_hornet();
}

static DRIVER_INIT(nbapbp)
{
	int i;
	UINT16 checksum;

	/* RTC data */
	backup_ram[0x00] = 0x47; /* 'G' */
	backup_ram[0x01] = 0x58; /* 'X' */
	backup_ram[0x02] = 0x37; /* '7' */
	backup_ram[0x03] = 0x37; /* '7' */
	backup_ram[0x04] = 0x38; /* '8' */
	backup_ram[0x05] = 0x00;
	backup_ram[0x06] = 0x00;
	backup_ram[0x07] = 0x00;
	backup_ram[0x08] = 0x19;
	backup_ram[0x09] = 0x98; /* 1998 */
	backup_ram[0x0a] = 0x4a; /* 'J' */
	backup_ram[0x0b] = 0x41; /* 'A' */
	backup_ram[0x0c] = 0x41; /* 'A' */
	backup_ram[0x0d] = 0x00;

	checksum = 0;
	for (i = 0; i < 14; i++) {
		checksum += backup_ram[i];
		checksum &= 0xffff;
	}
	backup_ram[0x0e] = (checksum >> 8) & 0xff; /* checksum */
	backup_ram[0x0f] = (checksum >> 0) & 0xff; /* checksum */

	voodoo_version = 0;
	init_hornet();

	/* the program reads the region from the security eeprom */
	x76f041_init(0, memory_region(REGION_USER4));
	has_x76f041 = 1;
}

/*
 * Settings of an already initialized cabinet, as offset, size and data. The game stops
 * with BACKUP DATA ERROR without them, and the rifle must be calibrated.
 *
 * They are the default settings, with the rifle calibrated for the range of the input ports.
 * The game keeps two copies of them.
 */
static const UINT8 sscope_nvram[] = {
	0x00, 0xc0, 32,
	0x00, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e,
	0x0f, 0x10, 0x11, 0x00, 0x51, 0x4e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xfe, 0xc7, 0x01, 0x38,
	0x00, 0xe0, 12,
	0xf7, 0x20, 0x07, 0xd0, 0x08, 0xe0, 0x08, 0x2f, 0xfc, 0xf2, 0x03, 0x0d,
	0x00, 0xf7, 5,
	0x01, 0xff, 0xfe, 0x00, 0x01,
	0x01, 0x00, 16,
	0x29, 0x80, 0x00, 0x00, 0x74, 0x09, 0x44, 0x00, 0x00, 0x02, 0x10, 0x00, 0xfe, 0x83, 0x01, 0x7c,
	0x01, 0x20, 11, /* start of the book keeping, 2000-01-01 */
	0x01, 0x12, 0x00, 0x01, 0x00, 0x00, 0x00, 0x06, 0x01, 0x01, 0x00,
	0x02, 0x88, 4,
	0xff, 0xe3, 0x00, 0x1c,
	0x02, 0xc8, 4,
	0xff, 0xff, 0x00, 0x00,
	0xff
};

/* the version 1.00 has them at other offsets */
static const UINT8 sscopeaa_nvram[] = {
	0x00, 0xc0, 12,
	0xf7, 0x20, 0x07, 0xd0, 0x08, 0xe0, 0x08, 0x2f, 0xfc, 0xf2, 0x03, 0x0d,
	0x00, 0xd8, 8,
	0xff, 0xff, 0x00, 0x00, 0xfe, 0xc7, 0x01, 0x38,
	0x00, 0xe0, 16,
	0x29, 0x80, 0x00, 0x00, 0x74, 0x12, 0x88, 0x00, 0x00, 0x02, 0x10, 0x00, 0xfe, 0x36, 0x01, 0xc9,
	0x00, 0xf7, 5,
	0x01, 0xff, 0xfe, 0x00, 0x01,
	0x02, 0x68, 4,
	0xff, 0xff, 0x00, 0x00,
	0x02, 0x88, 4,
	0xff, 0xe3, 0x00, 0x1c,
	0x02, 0xc8, 4,
	0xff, 0xff, 0x00, 0x00,
	0xff
};

static const UINT8 sscope2_nvram[] = {
	0x00, 0x4c, 4,
	0x4b, 0x49, 0xb4, 0xb6,
	0x00, 0x8c, 4,
	0x48, 0x50, 0xb7, 0xaf,
	0x00, 0x94, 28,
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f,
	0x10, 0x11, 0x51, 0x4f, 0x00, 0x00, 0x00, 0x4c, 0xfe, 0x7a, 0x01, 0x85,
	0x00, 0xb0, 16,
	0xf7, 0x20, 0x07, 0xd0, 0x08, 0xe0, 0x08, 0x2f, 0x41, 0x4e, 0x4c, 0x47, 0xfb, 0xd0, 0x04, 0x2f,
	0x00, 0xc8, 8,
	0x53, 0x43, 0x52, 0x4e, 0xfe, 0xc9, 0x01, 0x36,
	0x00, 0xd0, 32,
	0x29, 0x00, 0x00, 0x00, 0x62, 0x09, 0x44, 0x00, 0x45, 0x00, 0x00, 0x00, 0x00, 0x02, 0x10, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x4f, 0x50, 0x54, 0x4e, 0xfd, 0x8f, 0x02, 0x70,
	0x00, 0xf0, 11, /* start of the book keeping, 2000-01-01 */
	0x01, 0x12, 0x00, 0x01, 0x00, 0x00, 0x00, 0x06, 0x01, 0x01, 0x64,
	0x02, 0x58, 8,
	0x42, 0x4f, 0x4f, 0x4b, 0xfe, 0x54, 0x01, 0xab,
	0x06, 0x34, 8,
	0x50, 0x4c, 0x41, 0x59, 0xfe, 0xc9, 0x01, 0x36,
	0xff
};

static void sscope_init(const UINT8* patch, int delta)
{
	int i;
	UINT16 checksum;

	/* RTC data */
	backup_ram[0x00] = 0x47; /* 'G' */
	backup_ram[0x01] = 0x51; /* 'Q' */
	backup_ram[0x02] = 0x38; /* '8' */
	backup_ram[0x03] = 0x33; /* '3' */
	backup_ram[0x04] = 0x30; /* '0' */
	backup_ram[0x05] = 0x00;
	backup_ram[0x06] = 0x00;
	backup_ram[0x07] = 0x00;
	backup_ram[0x08] = 0x20;
	backup_ram[0x09] = 0x00; /* 2000 */
	backup_ram[0x0a] = 0x55; /* 'U' */
	backup_ram[0x0b] = 0x41; /* 'A' */
	backup_ram[0x0c] = 0x41; /* 'A' */
	backup_ram[0x0d] = 0x00;

	checksum = 0;
	for (i = 0; i < 14; i += 2) {
		checksum += (backup_ram[i] << 8) | (backup_ram[i + 1]);
	}
	checksum = ~checksum - 1;
	backup_ram[0x0e] = (checksum >> 8) & 0xff; /* checksum */
	backup_ram[0x0f] = (checksum >> 0) & 0xff; /* checksum */

	nvram_patch(patch, 0);
	nvram_patch(patch, delta);

	texture_table = 0;
	voodoo_version = 0;
	init_hornet_2board();
}

static DRIVER_INIT(sscope)
{
	sscope_init(sscope_nvram, 0x5d0);
}

static DRIVER_INIT(sscopeaa)
{
	sscope_init(sscopeaa_nvram, 0x5b0);
}

/*
 * The network board of Silent Scope 2 has a serial number and an eeprom with the same number,
 * a hash that also includes the game code, the game code and the region. The game stops
 * with HARDWARE ERROR(-8B) if they don't match.
 *
 * The real ones are not dumped, so it's a null serial number, with the hash computed by the
 * game itself for it.
 */
static UINT8 lan_serial[8] = {
	0x3d, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01
};

static const UINT8 lan_eeprom[] = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, /* serial number */
	0xbe, 0xd1, 0x6d, 0x2c, 0x5e, 0xf1, /* hash */
	0x47, 0x4b, 0x39, 0x33, 0x31, 0x55, 0x41, 0x00 /* GK931UA */
};

static READ32_HANDLER(lan_serial_r)
{
	return ((EEPROM_read_bit() << 1) | ds2401_read(0)) * 0x01010101;
}

static WRITE32_HANDLER(lan_serial_w)
{
	if (!(mem_mask & 0xff000000)) {
		data >>= 24;
		EEPROM_write_bit(data & 0x80);
		EEPROM_set_cs_line((data & 0x20) ? CLEAR_LINE : ASSERT_LINE);
		EEPROM_set_clock_line((data & 0x40) ? ASSERT_LINE : CLEAR_LINE);
		ds2401_write(0, (data >> 4) & 1);
	}
}

static DRIVER_INIT(sscope2)
{
	UINT8 eeprom[sizeof(lan_eeprom) * 2];
	int i;
	int checksum;

	/* RTC data */
	backup_ram[0x00] = 0x47; /* 'G' */
	backup_ram[0x01] = 0x4b; /* 'K' */
	backup_ram[0x02] = 0x39; /* '9' */
	backup_ram[0x03] = 0x33; /* '3' */
	backup_ram[0x04] = 0x31; /* '1' */
	backup_ram[0x05] = 0x00;
	backup_ram[0x06] = 0x00;
	backup_ram[0x07] = 0x00;
	backup_ram[0x08] = 0x20;
	backup_ram[0x09] = 0x00; /* 2000 */
	backup_ram[0x0a] = 0x55; /* 'U' */
	backup_ram[0x0b] = 0x41; /* 'A' */
	backup_ram[0x0c] = 0x41; /* 'A' */
	backup_ram[0x0d] = 0x00;

	checksum = 0;
	for (i = 0; i < 14; i += 2) {
		checksum += (backup_ram[i] << 8) | (backup_ram[i + 1]);
		checksum &= 0xffff;
	}
	checksum = (-1 - checksum) - 1;
	backup_ram[0x0e] = (checksum >> 8) & 0xff; /* checksum */
	backup_ram[0x0f] = (checksum >> 0) & 0xff; /* checksum */

	/* Silent Scope data */
	backup_ram[0x1f40] = 0x47; /* 'G' */
	backup_ram[0x1f41] = 0x4b; /* 'Q' */
	backup_ram[0x1f42] = 0x38; /* '8' */
	backup_ram[0x1f43] = 0x33; /* '3' */
	backup_ram[0x1f44] = 0x30; /* '0' */
	backup_ram[0x1f45] = 0x00;
	backup_ram[0x1f46] = 0x00;
	backup_ram[0x1f47] = 0x00;
	backup_ram[0x1f48] = 0x20;
	backup_ram[0x1f49] = 0x00; /* 2000 */
	backup_ram[0x1f4a] = 0x55; /* 'U' */
	backup_ram[0x1f4b] = 0x41; /* 'A' */
	backup_ram[0x1f4c] = 0x41; /* 'A' */
	backup_ram[0x1f4d] = 0x00;

	checksum = 0;
	for (i = 0x1f40; i < 0x1f4e; i += 2) {
		checksum += (backup_ram[i] << 8) | (backup_ram[i + 1]);
		checksum &= 0xffff;
	}
	checksum = (-1 - checksum) - 1;
	backup_ram[0x1f4e] = (checksum >> 8) & 0xff; /* checksum */
	backup_ram[0x1f4f] = (checksum >> 0) & 0xff; /* checksum */

	nvram_patch(sscope2_nvram, 0);
	nvram_patch(sscope2_nvram, 0x670);

	texture_table = 0xb8d28 / 4;
	voodoo_version = 1;
	init_hornet_2board();

	/* one byte in each word */
	for (i = 0; i < sizeof(lan_eeprom); ++i) {
		eeprom[i * 2] = 0;
		eeprom[i * 2 + 1] = lan_eeprom[i];
	}
	EEPROM_init(&eeprom_interface_93C46);
	EEPROM_set_data(eeprom, sizeof(eeprom));
	ds2401_init(0, lan_serial);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x7d040004, 0x7d040007, 0, 0x80000000, lan_serial_r);
	memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0x7d040004, 0x7d040007, 0, 0x80000000, lan_serial_w);
}

/**
 * Register the state of the driver
 */
static void hornet_driver_state_save_register(void)
{
	int i;

	state_save_register_global_array(sndto68k);
	state_save_register_global_array(sndtoppc);
	state_save_register_global(comm_rombank);
	state_save_register_global(m68k_irq1_enable);
	state_save_register_global_array(pci_3dfx_reg);
	state_save_register_global_array(jamma_rdata);

	for (i = 0; i < sizeof(sharc_dataram) / sizeof(sharc_dataram[0]); ++i) {
		if (sharc_dataram[i])
			state_save_register_item_pointer("sharc_dataram", i, sharc_dataram[i], 0x100000);
	}
}

ROM_START(sscope)
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) /* PowerPC program */
	ROM_LOAD16_WORD_SWAP("830d01.27p", 0x000000, 0x200000, CRC(de9b3dfa) SHA1(660652a5f745cb04687481c3626d8a43cd169193))

	ROM_REGION32_BE(0x800000, REGION_USER2, ROMREGION_ERASE00) /* Data roms */

	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68K Program */
	ROM_LOAD16_WORD_SWAP("830a08.7s", 0x000000, 0x80000, CRC(2805ea1d) SHA1(2556a51ee98cb8f59bf081e916c69a24532196f1))

	ROM_REGION(0x1000000, REGION_USER5, ROMREGION_ERASE00) /* CG Board texture roms */
	ROM_LOAD32_WORD("830a14.32u", 0x000000, 0x400000, CRC(335793e1) SHA1(d582b53c3853abd59bc728f619a30c27cfc9497c))
	ROM_LOAD32_WORD("830a13.24u", 0x000002, 0x400000, CRC(d6e7877e) SHA1(b4d0e17ada7dd126ec564a20e7140775b4b3fdb7))

	ROM_REGION16_LE(0x1000000, REGION_SOUND1, 0) /* PCM sample roms */
	ROM_LOAD("830a09.16p", 0x000000, 0x400000, CRC(e4b9f305) SHA1(ce2c6f63bdc9374dde48d8359102b57e48b4fdeb))
	ROM_LOAD("830a10.14p", 0x400000, 0x400000, CRC(8b8aaf7e) SHA1(49b694dc171c149056b87c15410a6bf37ff2987f))
ROM_END

ROM_START(sscopeab)
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) /* PowerPC program */
	ROM_LOAD16_WORD_SWAP("830b01.27p", 0x000000, 0x200000, CRC(3b6bb075) SHA1(babc134c3a20c7cdcaa735d5f1fd5cab38667a14))

	ROM_REGION32_BE(0x800000, REGION_USER2, ROMREGION_ERASE00) /* Data roms */

	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68K Program */
	ROM_LOAD16_WORD_SWAP("830a08.7s", 0x000000, 0x80000, CRC(2805ea1d) SHA1(2556a51ee98cb8f59bf081e916c69a24532196f1))

	ROM_REGION(0x1000000, REGION_USER5, ROMREGION_ERASE00) /* CG Board texture roms */
	ROM_LOAD32_WORD("830a14.32u", 0x000000, 0x400000, CRC(335793e1) SHA1(d582b53c3853abd59bc728f619a30c27cfc9497c))
	ROM_LOAD32_WORD("830a13.24u", 0x000002, 0x400000, CRC(d6e7877e) SHA1(b4d0e17ada7dd126ec564a20e7140775b4b3fdb7))

	ROM_REGION16_LE(0x1000000, REGION_SOUND1, 0) /* PCM sample roms */
	ROM_LOAD("830a09.16p", 0x000000, 0x400000, CRC(e4b9f305) SHA1(ce2c6f63bdc9374dde48d8359102b57e48b4fdeb))
	ROM_LOAD("830a10.14p", 0x400000, 0x400000, CRC(8b8aaf7e) SHA1(49b694dc171c149056b87c15410a6bf37ff2987f))
ROM_END

ROM_START(sscopeaa)
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) /* PowerPC program */
	ROM_LOAD16_WORD_SWAP("830a01.27p", 0x000000, 0x200000, CRC(39e353f1) SHA1(569b06969ae7a690f6d6e63cc3b5336061663a37))

	ROM_REGION32_BE(0x800000, REGION_USER2, ROMREGION_ERASE00) /* Data roms */

	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68K Program */
	ROM_LOAD16_WORD_SWAP("830a08.7s", 0x000000, 0x80000, CRC(2805ea1d) SHA1(2556a51ee98cb8f59bf081e916c69a24532196f1))

	ROM_REGION(0x1000000, REGION_USER5, ROMREGION_ERASE00) /* CG Board texture roms */
	ROM_LOAD32_WORD("830a14.32u", 0x000000, 0x400000, CRC(335793e1) SHA1(d582b53c3853abd59bc728f619a30c27cfc9497c))
	ROM_LOAD32_WORD("830a13.24u", 0x000002, 0x400000, CRC(d6e7877e) SHA1(b4d0e17ada7dd126ec564a20e7140775b4b3fdb7))

	ROM_REGION16_LE(0x1000000, REGION_SOUND1, 0) /* PCM sample roms */
	ROM_LOAD("830a09.16p", 0x000000, 0x400000, CRC(e4b9f305) SHA1(ce2c6f63bdc9374dde48d8359102b57e48b4fdeb))
	ROM_LOAD("830a10.14p", 0x400000, 0x400000, CRC(8b8aaf7e) SHA1(49b694dc171c149056b87c15410a6bf37ff2987f))
ROM_END

ROM_START(sscope2)
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) /* PowerPC program */
	ROM_LOAD16_WORD_SWAP("931d01.bin", 0x000000, 0x200000, CRC(4065fde6) SHA1(84f2dedc3e8f61651b22c0a21433a64993e1b9e2))

	ROM_REGION32_BE(0x800000, REGION_USER2, 0) /* Data roms */
	ROM_LOAD32_WORD_SWAP("931a04.bin", 0x000000, 0x200000, CRC(4f5917e6) SHA1(a63a107f1d6d9756e4ab0965d72ea446f0692814))

	ROM_REGION32_BE(0x800000, REGION_USER3, 0) /* Comm board roms */
	ROM_LOAD("931a19.8e", 0x000000, 0x400000, CRC(0417b528) SHA1(ebd7f06b83256b94784de164f9d0642bfb2c94d4))
	ROM_LOAD("931a20.6e", 0x400000, 0x400000, CRC(d367a4c9) SHA1(8bf029841d9d3be20dea0423240bfec825477a1d))

	ROM_REGION(0x1000000, REGION_USER5, ROMREGION_ERASE00) /* CG Board texture roms */

	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68K Program */
	ROM_LOAD16_WORD_SWAP("931a08.bin", 0x000000, 0x80000, CRC(1597d604) SHA1(a1eab4d25907930b59ea558b484c3b6ddcb9303c))

	ROM_REGION(0xc00000, REGION_SOUND1, 0) /* PCM sample roms */
	ROM_LOAD("931a09.bin", 0x000000, 0x400000, CRC(694c354c) SHA1(42f54254a5959e1b341f2801f1ad032c4ed6f329))
	ROM_LOAD("931a10.bin", 0x400000, 0x400000, CRC(78ceb519) SHA1(e61c0d21b6dc37a9293e72814474f5aee59115ad))
	ROM_LOAD("931a11.bin", 0x800000, 0x400000, CRC(9c8362b2) SHA1(a8158c4db386e2bbd61dc9a600720f07a1eba294))
ROM_END

ROM_START(gradius4)
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) /* PowerPC program */
	ROM_LOAD16_WORD_SWAP("837c01.27p", 0x000000, 0x200000, CRC(ce003123) SHA1(15e33997be2c1b3f71998627c540db378680a7a1))

	ROM_REGION32_BE(0x800000, REGION_USER2, 0) /* Data roms */
	ROM_LOAD32_WORD_SWAP("837a04.16t", 0x000000, 0x200000, CRC(18453b59) SHA1(3c75a54d8c09c0796223b42d30fb3867a911a074))
	ROM_LOAD32_WORD_SWAP("837a05.14t", 0x000002, 0x200000, CRC(77178633) SHA1(ececdd501d0692390325c8dad6dbb068808a8b26))

	ROM_REGION32_BE(0x1000000, REGION_USER5, 0) /* CG Board texture roms */
	ROM_LOAD32_WORD_SWAP("837a14.32u", 0x000002, 0x400000, CRC(ff1b5d18) SHA1(7a38362170133dcc6ea01eb62981845917b85c36))
	ROM_LOAD32_WORD_SWAP("837a13.24u", 0x000000, 0x400000, CRC(d86e10ff) SHA1(6de1179d7081d9a93ab6df47692d3efc190c38ba))
	ROM_LOAD32_WORD_SWAP("837a16.32v", 0x800002, 0x400000, CRC(bb7a7558) SHA1(8c8cc062793c2dcfa72657b6ea0813d7223a0b87))
	ROM_LOAD32_WORD_SWAP("837a15.24v", 0x800000, 0x400000, CRC(e0620737) SHA1(c14078cdb44f75c7c956b3627045d8494941d6b4))

	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68K Program */
	ROM_LOAD16_WORD_SWAP("837a08.7s", 0x000000, 0x080000, CRC(c3a7ff56) SHA1(9d8d033277d560b58da151338d14b4758a9235ea))

	ROM_REGION(0x800000, REGION_SOUND1, 0) /* PCM sample roms */
	ROM_LOAD("837a09.16p", 0x000000, 0x400000, CRC(fb8f3dc2) SHA1(69e314ac06308c5a24309abc3d7b05af6c0302a8))
	ROM_LOAD("837a10.14p", 0x400000, 0x400000, CRC(1419cad2) SHA1(a6369a5c29813fa51e8246d0c091736f32994f3d))
ROM_END

ROM_START(nbapbp)
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) /* PowerPC program */
	ROM_LOAD16_WORD_SWAP("778b01.27p", 0x000000, 0x200000, CRC(8dca96b5) SHA1(7dfa38c4be6c3547ee9c7ad104282510e205ab37))

	ROM_REGION32_BE(0x800000, REGION_USER2, 0) /* Data roms */
	ROM_LOAD32_WORD_SWAP("778a04.16t", 0x000000, 0x400000, CRC(62c70132) SHA1(405aed149fc51e0adfa3ace3c644e47d53cf1ee3))
	ROM_LOAD32_WORD_SWAP("778a05.14t", 0x000002, 0x400000, CRC(03249803) SHA1(f632a5f1dfa0a8500407214df0ec8d98ce09bc2b))

	ROM_REGION32_BE(0x1000000, REGION_USER5, 0) /* CG Board texture roms */
	ROM_LOAD32_WORD_SWAP("778a14.32u", 0x000002, 0x400000, CRC(db0c278d) SHA1(bb9884b6cdcdb707fff7e56e92e2ede062abcfd3))
	ROM_LOAD32_WORD_SWAP("778a13.24u", 0x000000, 0x400000, CRC(47fda9cc) SHA1(4aae01c1f1861b4b12a3f9de6b39eb4d11a9736b))
	ROM_LOAD32_WORD_SWAP("778a16.32v", 0x800002, 0x400000, CRC(6c0f46ea) SHA1(c6b9fbe14e13114a91a5925a0b46496260539687))
	ROM_LOAD32_WORD_SWAP("778a15.24v", 0x800000, 0x400000, CRC(d176ad0d) SHA1(2be755dfa3f60379d396734809bbaaaad49e0db5))

	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68K Program */
	ROM_LOAD16_WORD_SWAP("778a08.7s", 0x000000, 0x080000, CRC(6259b4bf) SHA1(d0c38870495c9a07984b4b85e736d6477dd44832))

	ROM_REGION(0x1000000, REGION_SOUND1, 0) /* PCM sample roms */
	ROM_LOAD("778a09.16p", 0x000000, 0x400000, CRC(e8c6fd93) SHA1(dd378b67b3b7dd932e4b39fbf4321e706522247f))
	ROM_LOAD("778a10.14p", 0x400000, 0x400000, CRC(c6a0857b) SHA1(976734ba56460fcc090619fbba043a3d888c4f4e))
	ROM_LOAD("778a11.12p", 0x800000, 0x400000, CRC(40199382) SHA1(bee268adf9b6634a4f6bb39278ecd02f2bdcb1f4))
	ROM_LOAD("778a12.9p", 0xc00000, 0x400000, CRC(27d0c724) SHA1(48e48cbaea6db0de8c3471a2eda6faaa16eed46e))

	ROM_REGION(0x224, REGION_USER4, 0) /* security eeprom */
	ROM_LOAD("security_eeprom_uab", 0x000000, 0x000224, BAD_DUMP CRC(bdef9a1f) SHA1(9f47efeac272362be0e1a999c71df6b07ed76e8d))
ROM_END

ROM_START(nbaatwa)
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) /* PowerPC program */
	ROM_LOAD16_WORD_SWAP("778a01.27p", 0x000000, 0x200000, CRC(e70019ce) SHA1(8b187b6e670fdc88771da08a56685cd621b139dc))

	ROM_REGION32_BE(0x800000, REGION_USER2, 0) /* Data roms */
	ROM_LOAD32_WORD_SWAP("778a04.16t", 0x000000, 0x400000, CRC(62c70132) SHA1(405aed149fc51e0adfa3ace3c644e47d53cf1ee3))
	ROM_LOAD32_WORD_SWAP("778a05.14t", 0x000002, 0x400000, CRC(03249803) SHA1(f632a5f1dfa0a8500407214df0ec8d98ce09bc2b))

	ROM_REGION32_BE(0x1000000, REGION_USER5, 0) /* CG Board texture roms */
	ROM_LOAD32_WORD_SWAP("778a14.32u", 0x000002, 0x400000, CRC(db0c278d) SHA1(bb9884b6cdcdb707fff7e56e92e2ede062abcfd3))
	ROM_LOAD32_WORD_SWAP("778a13.24u", 0x000000, 0x400000, CRC(47fda9cc) SHA1(4aae01c1f1861b4b12a3f9de6b39eb4d11a9736b))
	ROM_LOAD32_WORD_SWAP("778a16.32v", 0x800002, 0x400000, CRC(6c0f46ea) SHA1(c6b9fbe14e13114a91a5925a0b46496260539687))
	ROM_LOAD32_WORD_SWAP("778a15.24v", 0x800000, 0x400000, CRC(d176ad0d) SHA1(2be755dfa3f60379d396734809bbaaaad49e0db5))

	ROM_REGION(0x80000, REGION_CPU2, 0) /* 68K Program */
	ROM_LOAD16_WORD_SWAP("778a08.7s", 0x000000, 0x080000, CRC(6259b4bf) SHA1(d0c38870495c9a07984b4b85e736d6477dd44832))

	ROM_REGION(0x1000000, REGION_SOUND1, 0) /* PCM sample roms */
	ROM_LOAD("778a09.16p", 0x000000, 0x400000, CRC(e8c6fd93) SHA1(dd378b67b3b7dd932e4b39fbf4321e706522247f))
	ROM_LOAD("778a10.14p", 0x400000, 0x400000, CRC(c6a0857b) SHA1(976734ba56460fcc090619fbba043a3d888c4f4e))
	ROM_LOAD("778a11.12p", 0x800000, 0x400000, CRC(40199382) SHA1(bee268adf9b6634a4f6bb39278ecd02f2bdcb1f4))
	ROM_LOAD("778a12.9p", 0xc00000, 0x400000, CRC(27d0c724) SHA1(48e48cbaea6db0de8c3471a2eda6faaa16eed46e))

	ROM_REGION(0x224, REGION_USER4, 0) /* security eeprom */
	ROM_LOAD("security_eeprom_eaa", 0x000000, 0x000224, BAD_DUMP CRC(7edf223c) SHA1(9af4fd4f042d65edb1294e76e02ab41881f1ee28))
ROM_END

GAME(1998, gradius4, 0, hornet, hornet, gradius4, ROT0, "Konami", "Gradius IV: Fukkatsu (ver JAC)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1998, nbapbp, 0, nbapbp, hornet, nbapbp, ROT0, "Konami", "NBA Play By Play (ver UAB)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1998, nbaatwa, nbapbp, hornet, hornet, nbapbp, ROT0, "Konami", "NBA All The Way (ver EAA)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1999, sscope, 0, hornet_2board, sscope, sscope, ROT0, "Konami", "Silent Scope (ver UAD, Ver 1.33)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1999, sscopeab, sscope, hornet_2board, sscope, sscope, ROT0, "Konami", "Silent Scope (ver AAB, Ver 1.20)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1999, sscopeaa, sscope, hornet_2board, sscope, sscopeaa, ROT0, "Konami", "Silent Scope (ver AAA, Ver 1.00)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(2000, sscope2, 0, hornet_2board, sscope, sscope2, ROT0, "Konami", "Silent Scope 2 : Dark Silhouette (ver UAD, Ver 1.03)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)

