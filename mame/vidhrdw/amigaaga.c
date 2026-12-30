// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Mariusz Wojcieszek, Ernesto Corvi
/*
 * Amiga Advanced Graphics Architecture
 */

#include "driver.h"
#include "includes/amiga.h"

#define LOG_COPPER 0
#define GUESS_COPPER_OFFSET 0
#define LOG_SPRITE_DMA 0

#define COPPER_CYCLES_TO_PIXELS(x) (4 * (x))

static pen_t aga_palette[256];

static UINT64 aga_bpldat[8];

static UINT8 sprite_comparitor_enable_mask;
static UINT8 sprite_dma_reload_mask;
static UINT8 sprite_dma_live_mask;
static UINT8 sprite_ctl_written;
static UINT32 sprite_shiftreg[8];
static UINT8 sprite_remain[8];
static UINT16 aga_sprdata[8][4];
static UINT16 aga_sprdatb[8][4];
static int aga_sprite_fetched_words;
static int aga_sprite_dma_used_words[8];

static int last_scanline;
static pen_t ham_color;
static int diwhigh_written;

static UINT32 copper_pc;
static UINT8 copper_waiting;
static UINT8 copper_waitblit;
static UINT16 copper_waitval;
static UINT16 copper_waitmask;
static UINT16 copper_pending_offset;
static UINT16 copper_pending_data;

static UINT16 genlock_color;

#if GUESS_COPPER_OFFSET
static int wait_offset = 3;
#endif

static const UINT16 expand_byte[256] =
{
	0x0000, 0x0001, 0x0004, 0x0005, 0x0010, 0x0011, 0x0014, 0x0015,
	0x0040, 0x0041, 0x0044, 0x0045, 0x0050, 0x0051, 0x0054, 0x0055,
	0x0100, 0x0101, 0x0104, 0x0105, 0x0110, 0x0111, 0x0114, 0x0115,
	0x0140, 0x0141, 0x0144, 0x0145, 0x0150, 0x0151, 0x0154, 0x0155,
	0x0400, 0x0401, 0x0404, 0x0405, 0x0410, 0x0411, 0x0414, 0x0415,
	0x0440, 0x0441, 0x0444, 0x0445, 0x0450, 0x0451, 0x0454, 0x0455,
	0x0500, 0x0501, 0x0504, 0x0505, 0x0510, 0x0511, 0x0514, 0x0515,
	0x0540, 0x0541, 0x0544, 0x0545, 0x0550, 0x0551, 0x0554, 0x0555,
	0x1000, 0x1001, 0x1004, 0x1005, 0x1010, 0x1011, 0x1014, 0x1015,
	0x1040, 0x1041, 0x1044, 0x1045, 0x1050, 0x1051, 0x1054, 0x1055,
	0x1100, 0x1101, 0x1104, 0x1105, 0x1110, 0x1111, 0x1114, 0x1115,
	0x1140, 0x1141, 0x1144, 0x1145, 0x1150, 0x1151, 0x1154, 0x1155,
	0x1400, 0x1401, 0x1404, 0x1405, 0x1410, 0x1411, 0x1414, 0x1415,
	0x1440, 0x1441, 0x1444, 0x1445, 0x1450, 0x1451, 0x1454, 0x1455,
	0x1500, 0x1501, 0x1504, 0x1505, 0x1510, 0x1511, 0x1514, 0x1515,
	0x1540, 0x1541, 0x1544, 0x1545, 0x1550, 0x1551, 0x1554, 0x1555,

	0x4000, 0x4001, 0x4004, 0x4005, 0x4010, 0x4011, 0x4014, 0x4015,
	0x4040, 0x4041, 0x4044, 0x4045, 0x4050, 0x4051, 0x4054, 0x4055,
	0x4100, 0x4101, 0x4104, 0x4105, 0x4110, 0x4111, 0x4114, 0x4115,
	0x4140, 0x4141, 0x4144, 0x4145, 0x4150, 0x4151, 0x4154, 0x4155,
	0x4400, 0x4401, 0x4404, 0x4405, 0x4410, 0x4411, 0x4414, 0x4415,
	0x4440, 0x4441, 0x4444, 0x4445, 0x4450, 0x4451, 0x4454, 0x4455,
	0x4500, 0x4501, 0x4504, 0x4505, 0x4510, 0x4511, 0x4514, 0x4515,
	0x4540, 0x4541, 0x4544, 0x4545, 0x4550, 0x4551, 0x4554, 0x4555,
	0x5000, 0x5001, 0x5004, 0x5005, 0x5010, 0x5011, 0x5014, 0x5015,
	0x5040, 0x5041, 0x5044, 0x5045, 0x5050, 0x5051, 0x5054, 0x5055,
	0x5100, 0x5101, 0x5104, 0x5105, 0x5110, 0x5111, 0x5114, 0x5115,
	0x5140, 0x5141, 0x5144, 0x5145, 0x5150, 0x5151, 0x5154, 0x5155,
	0x5400, 0x5401, 0x5404, 0x5405, 0x5410, 0x5411, 0x5414, 0x5415,
	0x5440, 0x5441, 0x5444, 0x5445, 0x5450, 0x5451, 0x5454, 0x5455,
	0x5500, 0x5501, 0x5504, 0x5505, 0x5510, 0x5511, 0x5514, 0x5515,
	0x5540, 0x5541, 0x5544, 0x5545, 0x5550, 0x5551, 0x5554, 0x5555
};

static UINT8 separate_bitplanes[2][64];

void aga_palette_write(int color_reg, UINT16 data)
{
	int r, g, b;
	int cr, cg, cb;
	int color;

	color = ((CUSTOM_REG(REG_BPLCON3) >> 13) & 0x07) * 32 + color_reg;
	r = (data & 0xf00) >> 8;
	g = (data & 0x0f0) >> 4;
	b = (data & 0x00f) >> 0;
	cr = RGB_RED(aga_palette[color]);
	cg = RGB_GREEN(aga_palette[color]);
	cb = RGB_BLUE(aga_palette[color]);
	if (BIT(CUSTOM_REG(REG_BPLCON3), 9)) {

		cr = (cr & 0xf0) | r;
		cg = (cg & 0xf0) | g;
		cb = (cb & 0xf0) | b;
	} else {
		cr = (r << 4) | r;
		cg = (g << 4) | g;
		cb = (b << 4) | b;
	}
	aga_palette[color] = MAKE_RGB(cr, cg, cb);
}

/**
 * Register the state of the video hardware
 */
static void amigaaga_video_state_save_register(void)
{
	state_save_register_global_array(aga_palette);
	state_save_register_global_array(aga_bpldat);
	state_save_register_global(sprite_comparitor_enable_mask);
	state_save_register_global(sprite_dma_reload_mask);
	state_save_register_global(sprite_dma_live_mask);
	state_save_register_global_array(sprite_shiftreg);
	state_save_register_global_array(sprite_remain);
	state_save_register_global(last_scanline);
	state_save_register_global(ham_color);
	state_save_register_global(copper_pc);
	state_save_register_global(copper_waiting);
	state_save_register_global(copper_waitblit);
	state_save_register_global(copper_waitval);
	state_save_register_global(copper_waitmask);
	state_save_register_global(copper_pending_offset);
	state_save_register_global(copper_pending_data);
	state_save_register_global(sprite_ctl_written);
	state_save_register_global_2d_array(aga_sprdata);
	state_save_register_global_2d_array(aga_sprdatb);
	state_save_register_global(aga_sprite_fetched_words);
	state_save_register_global_array(aga_sprite_dma_used_words);
	state_save_register_global(diwhigh_written);
	state_save_register_global(genlock_color);
}

VIDEO_START(amiga_aga)
{
	int j;

	for (j = 0; j < 64; j++) {
		int pf1pix = ((j >> 0) & 1) | ((j >> 1) & 2) | ((j >> 2) & 4);
		int pf2pix = ((j >> 1) & 1) | ((j >> 2) & 2) | ((j >> 3) & 4);

		separate_bitplanes[0][j] = (pf1pix || !pf2pix) ? pf1pix : (pf2pix + 8);
		separate_bitplanes[1][j] = pf2pix ? (pf2pix + 8) : pf1pix;
	}

	genlock_color = 0xffff;

	sprite_ctl_written = 0;
	diwhigh_written = 0;
	amigaaga_video_state_save_register();

	return video_start_generic_bitmapped();
}

UINT32 amiga_aga_gethvpos(void)
{
	UINT32 hvpos = (last_scanline << 8) | (cpu_gethorzbeampos() >> 2);
	UINT32 latchedpos = readinputportbytag_safe("HVPOS", 0);

	if ((CUSTOM_REG(REG_BPLCON0) & 0x0008) == 0 || latchedpos == 0 || (last_scanline >= 20 && hvpos < latchedpos))
		return hvpos;

	return latchedpos;
}

void amiga_aga_set_genlock_color(UINT16 color)
{
	genlock_color = color;
}

void aga_copper_setpc(UINT32 pc)
{
	if (LOG_COPPER)
		logerror("copper_setpc(%06x)\n", pc);

	copper_pc = pc;
	copper_waiting = FALSE;
}

static int copper_execute_next(int xpos)
{
	int word0, word1;

	if ((CUSTOM_REG(REG_DMACON) & (DMACON_COPEN | DMACON_DMAEN)) != (DMACON_COPEN | DMACON_DMAEN))
		return 511;

	if (copper_pending_offset) {
		if (LOG_COPPER)
			logerror("%02X.%02X: Write to %s = %04x\n", last_scanline, xpos / 2, amiga_custom_names[copper_pending_offset & 0xff], copper_pending_data);

		amiga_custom_w(copper_pending_offset, copper_pending_data, 0);
		copper_pending_offset = 0;
	}

	if (copper_waiting) {
		int curpos = (last_scanline << 8) | (xpos >> 1);

		if ((curpos & copper_waitmask) >= (copper_waitval & copper_waitmask) &&
			(!copper_waitblit || !(CUSTOM_REG(REG_DMACON) & DMACON_BBUSY))) {
			copper_waiting = FALSE;
#if GUESS_COPPER_OFFSET
			return xpos + COPPER_CYCLES_TO_PIXELS(1 + wait_offset);
#else
			return xpos + COPPER_CYCLES_TO_PIXELS(1 + 3);
#endif
		}

		if (((curpos | 0xff) & copper_waitmask) < (copper_waitval & copper_waitmask))
			return 511;

		xpos += COPPER_CYCLES_TO_PIXELS(1);
		return xpos;
	}

	word0 = amiga_chip_ram_r(copper_pc);
	copper_pc += 2;
	xpos += COPPER_CYCLES_TO_PIXELS(1);

	word1 = amiga_chip_ram_r(copper_pc);
	copper_pc += 2;
	xpos += COPPER_CYCLES_TO_PIXELS(1);

	if (LOG_COPPER)
		logerror("%02X.%02X: Copper inst @ %06x = %04x %04x\n", last_scanline, xpos / 2, copper_pc, word0, word1);

	if ((word0 & 1) == 0) {
		int min = (CUSTOM_REG(REG_COPCON) & 2) ? 0x20 : 0x40;

		word0 = (word0 >> 1) & 0xff;
		if (word0 >= min) {

			copper_pending_offset = word0;
			copper_pending_data = word1;
		} else {
			if (LOG_COPPER)
				logerror("%02X.%02X: Aborting copper on illegal write\n", last_scanline, xpos / 2);

			copper_waitval = 0xffff;
			copper_waitmask = 0xffff;
			copper_waitblit = FALSE;
			copper_waiting = TRUE;
			return 511;
		}
	} else {

		copper_waitval = word0 & 0xfffe;
		copper_waitmask = word1 | 0x8001;
		copper_waitblit = (~word1 >> 15) & 1;

		if ((word1 & 1) == 0) {
			if (LOG_COPPER)
				logerror("  Waiting for %04x & %04x (currently %04x)\n", copper_waitval, copper_waitmask, (last_scanline << 8) | (xpos >> 1));

			copper_waiting = TRUE;
		} else {
			int curpos = (last_scanline << 8) | (xpos >> 1);

			if (LOG_COPPER)
				logerror("  Skipping if %04x & %04x (currently %04x)\n", copper_waitval, copper_waitmask, (last_scanline << 8) | (xpos >> 1));

			if ((curpos & copper_waitmask) >= (copper_waitval & copper_waitmask) &&
				(!copper_waitblit || !(CUSTOM_REG(REG_DMACON) & DMACON_BBUSY))) {
				if (LOG_COPPER)
					logerror("  Skipped\n");

				copper_pc += 4;
				xpos += COPPER_CYCLES_TO_PIXELS(2);
			}
		}
	}

	return xpos;
}

void amiga_aga_sprite_dma_reset(int which)
{
	if (LOG_SPRITE_DMA) logerror("sprite %d dma reset\n", which);
	sprite_dma_reload_mask |= 1 << which;
	sprite_dma_live_mask |= 1 << which;
}

void amiga_aga_sprite_enable_comparitor(int which, int enable)
{
	if (LOG_SPRITE_DMA) logerror("sprite %d comparitor %sable\n", which, enable ? "en" : "dis");
	if (enable) {
		sprite_comparitor_enable_mask |= 1 << which;
		sprite_dma_live_mask &= ~(1 << which);
	} else {
		sprite_comparitor_enable_mask &= ~(1 << which);
		sprite_ctl_written |= (1 << which);
	}
}

INLINE void fetch_sprite_data(int scanline, int sprite)
{
	switch ((CUSTOM_REG(REG_FMODE) >> 2) & 0x03) {
	case 0 :
		aga_sprdata[sprite][0] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 0);
		aga_sprdatb[sprite][0] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 2);
		CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) += 4;
		aga_sprite_fetched_words = 1;
		if (LOG_SPRITE_DMA) logerror("%3d:sprite %d fetch: data=%04X-%04X\n", scanline, sprite, aga_sprdata[sprite][0], aga_sprdatb[sprite][0]);
		break;
	case 1 :
	case 2 :
		aga_sprdata[sprite][0] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 0);
		aga_sprdata[sprite][1] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 2);
		CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) += 4;
		aga_sprdatb[sprite][0] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 0);
		aga_sprdatb[sprite][1] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 2);
		CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) += 4;
		aga_sprite_fetched_words = 2;
		if (LOG_SPRITE_DMA) logerror("%3d:sprite %d fetch: data=%04X-%04X %04X-%04X\n", scanline, sprite, aga_sprdata[sprite][0], aga_sprdatb[sprite][0], aga_sprdata[sprite][1], aga_sprdatb[sprite][1]);
		break;
	case 3 :
		aga_sprdata[sprite][0] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 0);
		aga_sprdata[sprite][1] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 2);
		CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) += 4;
		aga_sprdata[sprite][2] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 0);
		aga_sprdata[sprite][3] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 2);
		CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) += 4;
		aga_sprdatb[sprite][0] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 0);
		aga_sprdatb[sprite][1] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 2);
		CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) += 4;
		aga_sprdatb[sprite][2] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 0);
		aga_sprdatb[sprite][3] = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) + 2);
		CUSTOM_REG_LONG(REG_SPR0PTH + 2 * sprite) += 4;
		aga_sprite_fetched_words = 4;
		if (LOG_SPRITE_DMA) logerror("%3d:sprite %d fetch: data=%04X-%04X %04X-%04X %04X-%04X %04X-%04X\n",
				scanline, sprite,
				aga_sprdata[sprite][0], aga_sprdatb[sprite][0],
				aga_sprdata[sprite][1], aga_sprdatb[sprite][1],
				aga_sprdata[sprite][2], aga_sprdatb[sprite][2],
				aga_sprdata[sprite][3], aga_sprdatb[sprite][3]);
		break;
	}
	aga_sprite_dma_used_words[sprite] = 0;
}

static void update_sprite_dma(int scanline)
{
	int dmaenable = (CUSTOM_REG(REG_DMACON) & (DMACON_SPREN | DMACON_DMAEN)) == (DMACON_SPREN | DMACON_DMAEN);
	int num, maxdma;

	maxdma = (CUSTOM_REG(REG_DDFSTRT) - 0x14) / 4;
	if (maxdma > 8)
		maxdma = 8;

	for (num = 0; num < maxdma; num++) {
		int bitmask = 1 << num;
		int vstart, vstop;

		if (dmaenable && (sprite_dma_live_mask & bitmask) && (sprite_dma_reload_mask & bitmask) && !(sprite_ctl_written & bitmask)) {

			sprite_comparitor_enable_mask &= ~bitmask;
			sprite_dma_reload_mask &= ~bitmask;

			CUSTOM_REG(REG_SPR0POS + 4 * num) = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * num) + 0);
			CUSTOM_REG(REG_SPR0CTL + 4 * num) = amiga_chip_ram_r(CUSTOM_REG_LONG(REG_SPR0PTH + 2 * num) + 2);
			CUSTOM_REG_LONG(REG_SPR0PTH + 2 * num) += 4;

			switch ((CUSTOM_REG(REG_FMODE) >> 2) & 0x03) {
			case 0 :
				break;
			case 1 :
			case 2 :
				CUSTOM_REG_LONG(REG_SPR0PTH + 2 * num) += 4;
				break;
			case 3 :
				CUSTOM_REG_LONG(REG_SPR0PTH + 2 * num) += 3 * 4;
				break;
			}
			if (LOG_SPRITE_DMA) logerror("%3d:sprite %d fetch: pos=%04X ctl=%04X\n", scanline, num, CUSTOM_REG(REG_SPR0POS + 4 * num), CUSTOM_REG(REG_SPR0CTL + 4 * num));
		}

		vstart = (CUSTOM_REG(REG_SPR0POS + 4 * num) >> 8) | ((CUSTOM_REG(REG_SPR0CTL + 4 * num) << 6) & 0x100);
		vstop = (CUSTOM_REG(REG_SPR0CTL + 4 * num) >> 8) | ((CUSTOM_REG(REG_SPR0CTL + 4 * num) << 7) & 0x100);

		if (scanline == vstart) {
			sprite_comparitor_enable_mask |= 1 << num;
			if (LOG_SPRITE_DMA) logerror("%3d:sprite %d comparitor enable\n", scanline, num);
		}

		if (scanline == vstop) {
			sprite_ctl_written &= ~bitmask;
			sprite_comparitor_enable_mask &= ~bitmask;
			sprite_dma_reload_mask |= 1 << num;
			CUSTOM_REG(REG_SPR0DATA + 4 * num) = 0;
			CUSTOM_REG(REG_SPR0DATB + 4 * num) = 0;
			if (LOG_SPRITE_DMA) logerror("%3d:sprite %d comparitor disable, prepare for reload\n", scanline, num);
		}

		if (dmaenable && (sprite_dma_live_mask & bitmask) && (sprite_comparitor_enable_mask & bitmask)) {
			fetch_sprite_data(scanline, num);
		}
	}
}

INLINE UINT32 interleave_sprite_data(UINT16 lobits, UINT16 hibits)
{
	return (expand_byte[lobits & 0xff] << 0) | (expand_byte[lobits >> 8] << 16) |
		(expand_byte[hibits & 0xff] << 1) | (expand_byte[hibits >> 8] << 17);
}

static int get_sprite_pixel(int x)
{
	int pixels = 0;
	int num, pair;

	for (num = 0; num < 8; num++)
		if (sprite_comparitor_enable_mask & (1 << num)) {

			if (sprite_remain[num] == 0) {
				int hstart = ((CUSTOM_REG(REG_SPR0POS + 4 * num) & 0xff) << 1) | (CUSTOM_REG(REG_SPR0CTL + 4 * num) & 1);
				if (hstart == x) {
					sprite_remain[num] = 16;
					sprite_shiftreg[num] = interleave_sprite_data(aga_sprdata[num][0], aga_sprdatb[num][0]);
					aga_sprite_dma_used_words[num] = 1;
				}
			}

			if (sprite_remain[num] != 0) {
				sprite_remain[num]--;
				pixels |= (sprite_shiftreg[num] & 0xc0000000) >> (16 + 2 * (7 - num));
				sprite_shiftreg[num] <<= 2;

				if (sprite_remain[num] == 0) {
					if (aga_sprite_dma_used_words[num] < aga_sprite_fetched_words) {
						sprite_remain[num] = 16;
						sprite_shiftreg[num] = interleave_sprite_data(aga_sprdata[num][aga_sprite_dma_used_words[num]], aga_sprdatb[num][aga_sprite_dma_used_words[num]]);
						aga_sprite_dma_used_words[num]++;
					}
				}
			}
		}

	if (pixels) {
		static const UINT16 ormask[16] =
		{
			0x0000, 0x000c, 0x00c0, 0x00cc, 0x0c00, 0x0c0c, 0x0cc0, 0x0ccc,
			0xc000, 0xc00c, 0xc0c0, 0xc0cc, 0xcc00, 0xcc0c, 0xccc0, 0xcccc
		};
		static const UINT16 spritecollide[16] =
		{
			0x0000, 0x0000, 0x0000, 0x0200, 0x0000, 0x0400, 0x1000, 0x1600,
			0x0000, 0x0800, 0x2000, 0x2a00, 0x4000, 0x4c00, 0x7000, 0x7e00
		};
		int collide;
		int esprm, osprm;

		esprm = CUSTOM_REG(REG_BPLCON4) & 0x00f0;
		osprm = (CUSTOM_REG(REG_BPLCON4) & 0x000f) << 4;

		collide = pixels | (pixels >> 1);

		collide |= (collide & ormask[CUSTOM_REG(REG_CLXCON) >> 12]) >> 2;

		collide = (collide & 1) | ((collide >> 3) & 2) | ((collide >> 6) & 4) | ((collide >> 9) & 8);

		CUSTOM_REG(REG_CLXDAT) |= spritecollide[collide];

		for (pair = 0; pixels; pair++, pixels >>= 4)
			if (pixels & 0x0f) {

				if (CUSTOM_REG(REG_SPR1CTL + 8 * pair) & 0x0080)
					return (pixels & 0xf) | osprm | (collide << 8) | (pair << 12);

				else if (pixels & 3)
					return (pixels & 3) | esprm | (pair << 2) | (collide << 8) | (pair << 12);

				else
					return ((pixels >> 2) & 3) | osprm | (pair << 2) | (collide << 8) | (pair << 12);
			}
	}

	return 0;
}

INLINE UINT8 assemble_odd_bitplanes(int planes, int obitoffs)
{
	UINT8 pix = (aga_bpldat[0] >> obitoffs) & 1;
	if (planes >= 3) {
		pix |= ((aga_bpldat[2] >> obitoffs) & 1) << 2;
		if (planes >= 5) {
			pix |= ((aga_bpldat[4] >> obitoffs) & 1) << 4;
			if (planes >= 7)
				pix |= ((aga_bpldat[6] >> obitoffs) & 1) << 6;
		}
	}
	return pix;
}

INLINE UINT8 assemble_even_bitplanes(int planes, int ebitoffs)
{
	UINT8 pix = 0;
	if (planes >= 2) {
		pix |= ((aga_bpldat[1] >> ebitoffs) & 1) << 1;
		if (planes >= 4) {
			pix |= ((aga_bpldat[3] >> ebitoffs) & 1) << 3;
			if (planes >= 6) {
				pix |= ((aga_bpldat[5] >> ebitoffs) & 1) << 5;
				if (planes >= 8)
					pix |= ((aga_bpldat[7] >> ebitoffs) & 1) << 7;
			}
		}
	}
	return pix;
}

INLINE void fetch_bitplane_data(int plane)
{
	switch (CUSTOM_REG(REG_FMODE) & 0x03) {
	case 0 :
		aga_bpldat[plane] = (UINT64)amiga_chip_ram_r(CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2));
		CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2) += 2;
		break;
	case 1 :
	case 2 :
		aga_bpldat[plane] = (UINT64)amiga_chip_ram_r(CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2)) << 16;
		CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2) += 2;
		aga_bpldat[plane] |= ((UINT64)amiga_chip_ram_r(CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2)));
		CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2) += 2;
		break;
	case 3 :
		aga_bpldat[plane] = (UINT64)amiga_chip_ram_r(CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2)) << 48;
		CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2) += 2;
		aga_bpldat[plane] |= ((UINT64)amiga_chip_ram_r(CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2))) << 32;
		CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2) += 2;
		aga_bpldat[plane] |= ((UINT64)amiga_chip_ram_r(CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2))) << 16;
		CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2) += 2;
		aga_bpldat[plane] |= (UINT64)amiga_chip_ram_r(CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2));
		CUSTOM_REG_LONG(REG_BPL1PTH + plane * 2) += 2;
		break;
	}
}

void aga_diwhigh_written(int written)
{
	diwhigh_written = written;
}

INLINE int update_ham(int newpix)
{
	switch (newpix & 0x03) {
	case 0 :
		ham_color = aga_palette[(newpix >> 2) & 0x3f];
		break;

	case 1 :
		ham_color = MAKE_RGB(RGB_RED(ham_color), RGB_GREEN(ham_color), (newpix & 0xfc) | (RGB_BLUE(ham_color) & 0x03));
		break;

	case 2 :
		ham_color = MAKE_RGB((newpix & 0xfc) | (RGB_RED(ham_color) & 0x03), RGB_GREEN(ham_color), RGB_BLUE(ham_color));
		break;

	case 3 :
		ham_color = MAKE_RGB(RGB_RED(ham_color), (newpix & 0xfc) | (RGB_GREEN(ham_color) & 0x03), RGB_BLUE(ham_color));
		break;
	}
	return ham_color;
}

void amiga_aga_render_scanline(mame_bitmap* bitmap, int scanline)
{
	UINT16 save_color0 = CUSTOM_REG(REG_COLOR00);
	int ddf_start_pixel = 0, ddf_stop_pixel = 0;
	int hires = 0, dualpf = 0, lace = 0, ham = 0;
	int hstart = 0, hstop = 0;
	int vstart = 0, vstop = 0;
	int pf1pri = 0, pf2pri = 0;
	int planes = 0;

	int x;
	UINT32* dst = NULL;
	int ebitoffs = 0, obitoffs = 0;
	int ecolmask = 0, ocolmask = 0;
	int edelay = 0, odelay = 0;
	int next_copper_x;
	int pl;
	pen_t ham_pix;
	int defbitoffs = 0;

	last_scanline = scanline;

	if (scanline == 0) {
		aga_copper_setpc(CUSTOM_REG_LONG(REG_COP1LCH));
		ham_color = CUSTOM_REG(REG_COLOR00);
	}

	update_sprite_dma(scanline);

	if (bitmap != NULL)
		dst = ((UINT32*)bitmap->line[scanline]);

	memset(sprite_remain, 0, sizeof(sprite_remain));

	if (genlock_color != 0xffff)
		CUSTOM_REG(REG_COLOR00) = genlock_color;

	next_copper_x = 2;
	for (x = 0; x < 0xe8 * 2; x++) {
		int sprpix;

		if (x == next_copper_x) {

			CUSTOM_REG(REG_COLOR00) = save_color0;
			next_copper_x = copper_execute_next(x);
			save_color0 = CUSTOM_REG(REG_COLOR00);
			if (genlock_color != 0xffff)
				CUSTOM_REG(REG_COLOR00) = genlock_color;

			planes = (CUSTOM_REG(REG_BPLCON0) & (BPLCON0_BPU0 | BPLCON0_BPU1 | BPLCON0_BPU2)) >> 12;
			if (CUSTOM_REG(REG_BPLCON0) & BPLCON0_BPU3)
				planes |= 8;

			hires = CUSTOM_REG(REG_BPLCON0) & BPLCON0_HIRES;
			ham = CUSTOM_REG(REG_BPLCON0) & BPLCON0_HOMOD;
			dualpf = CUSTOM_REG(REG_BPLCON0) & BPLCON0_DBLPF;
			lace = CUSTOM_REG(REG_BPLCON0) & BPLCON0_LACE;

			switch (CUSTOM_REG(REG_FMODE) & 0x3) {
			case 0 : defbitoffs = 15; break;
			case 1 :
			case 2 : defbitoffs = 31; break;
			case 3 : defbitoffs = 63; break;
			}

			ddf_start_pixel = (CUSTOM_REG(REG_DDFSTRT) & 0xfc) * 2 + (hires ? 9 : 17);
			ddf_stop_pixel = (CUSTOM_REG(REG_DDFSTOP) & 0xfc) * 2 + (hires ? (9 + defbitoffs - ((defbitoffs >= 31) ? 16 : 0)) : (17 + defbitoffs));

			if ((CUSTOM_REG(REG_DDFSTRT) ^ CUSTOM_REG(REG_DDFSTOP)) & 0x04)
				ddf_stop_pixel += 8;

			hstart = CUSTOM_REG(REG_DIWSTRT) & 0xff;
			hstop = (CUSTOM_REG(REG_DIWSTOP) & 0xff);

			if (diwhigh_written) {
				hstart |= ((CUSTOM_REG(REG_DIWHIGH) >> 5) & 1) << 8;
				hstop |= ((CUSTOM_REG(REG_DIWHIGH) >> 13) & 1) << 8;
			} else {
				hstop |= 0x100;
			}
			if (hstop < hstart) {
				hstart = 0x00;
				hstop = 0x1ff;
			}

			vstart = CUSTOM_REG(REG_DIWSTRT) >> 8;
			vstop = (CUSTOM_REG(REG_DIWSTOP) >> 8);
			if (diwhigh_written) {
				vstart |= (CUSTOM_REG(REG_DIWHIGH) & 7) << 8;
				vstop |= ((CUSTOM_REG(REG_DIWHIGH) >> 8) & 7) << 8;
			} else {
				if ((vstop & 0x80) == 0)
					vstop |= 0x100;
			}

			pf1pri = CUSTOM_REG(REG_BPLCON2) & 7;
			pf2pri = (CUSTOM_REG(REG_BPLCON2) >> 3) & 7;

			ocolmask = (CUSTOM_REG(REG_CLXCON) >> 6) & 0x15;
			ecolmask = (CUSTOM_REG(REG_CLXCON) >> 6) & 0x2a;

		}

		if (dst != NULL)
			dst[x * 2 + 0] =
				dst[x * 2 + 1] = aga_palette[0];

		if (x == ddf_start_pixel) {
			odelay = CUSTOM_REG(REG_BPLCON1) & 0xf;
			edelay = (CUSTOM_REG(REG_BPLCON1) >> 4) & 0x0f;

			if (hires) {
				obitoffs = defbitoffs + (odelay << 1);
				ebitoffs = defbitoffs + (edelay << 1);
			} else {
				if (CUSTOM_REG(REG_DDFSTRT) & 0x04) {
					odelay = (odelay + 8) & 0x0f;
					edelay = (edelay + 8) & 0x0f;
				}

				obitoffs = defbitoffs + odelay;
				ebitoffs = defbitoffs + edelay;
			}

			for (pl = 0; pl < 8; pl++)
				aga_bpldat[pl] = 0;
		}

		sprpix = get_sprite_pixel(x);

		if ((CUSTOM_REG(REG_DMACON) & (DMACON_BPLEN | DMACON_DMAEN)) == (DMACON_BPLEN | DMACON_DMAEN) &&
			planes > 0 && scanline >= vstart && scanline < vstop) {
			int pfpix0 = 0, pfpix1 = 0, collide;

			if (x >= ddf_start_pixel && x <= ddf_stop_pixel + odelay) {

				if (obitoffs == defbitoffs) {
					for (pl = 0; pl < planes; pl += 2) {
						fetch_bitplane_data(pl);
					}
				}

				pfpix0 |= assemble_odd_bitplanes(planes, obitoffs);
				obitoffs--;

				if (hires) {

					if (obitoffs < 0) {
						obitoffs = defbitoffs;

						for (pl = 0; pl < planes; pl += 2) {
							fetch_bitplane_data(pl);
						}
					}

					pfpix1 |= assemble_odd_bitplanes(planes, obitoffs);
					obitoffs--;
				} else
					pfpix1 |= pfpix0 & 0x55;

				if (obitoffs < 0)
					obitoffs = defbitoffs;
			}

			if (x >= ddf_start_pixel && x <= ddf_stop_pixel + edelay) {

				if (ebitoffs == defbitoffs) {
					for (pl = 1; pl < planes; pl += 2) {
						fetch_bitplane_data(pl);
					}
				}

				pfpix0 |= assemble_even_bitplanes(planes, ebitoffs);
				ebitoffs--;

				if (hires) {

					if (ebitoffs < 0) {
						ebitoffs = defbitoffs;

						for (pl = 1; pl < planes; pl += 2) {
							fetch_bitplane_data(pl);
						}
					}

					pfpix1 |= assemble_even_bitplanes(planes, ebitoffs);
					ebitoffs--;
				} else
					pfpix1 |= pfpix0 & 0xaa;

				if (ebitoffs < 0)
					ebitoffs = defbitoffs;
			}

			collide = pfpix0 ^ CUSTOM_REG(REG_CLXCON);
			if ((collide & ocolmask) == 0)
				CUSTOM_REG(REG_CLXDAT) |= (sprpix >> 5) & 0x01e;
			if ((collide & ecolmask) == 0)
				CUSTOM_REG(REG_CLXDAT) |= (sprpix >> 1) & 0x1e0;
			if ((collide & (ecolmask | ocolmask)) == 0)
				CUSTOM_REG(REG_CLXDAT) |= 0x001;

			collide = pfpix1 ^ CUSTOM_REG(REG_CLXCON);
			if ((collide & ocolmask) == 0)
				CUSTOM_REG(REG_CLXDAT) |= (sprpix >> 5) & 0x01e;
			if ((collide & ecolmask) == 0)
				CUSTOM_REG(REG_CLXDAT) |= (sprpix >> 1) & 0x1e0;
			if ((collide & (ecolmask | ocolmask)) == 0)
				CUSTOM_REG(REG_CLXDAT) |= 0x001;

			if (dst != NULL && x >= hstart && x < hstop) {

				if (ham) {

					ham_pix = update_ham(pfpix0);

					if (sprpix && pf1pri > (sprpix >> 10)) {
						dst[x * 2 + 0] =
							dst[x * 2 + 1] = aga_palette[sprpix & 0xff];
					} else {
						dst[x * 2 + 0] =
							dst[x * 2 + 1] = ham_pix;
					}
				} else if (dualpf) {
					int pix;

					pix = sprpix & 0x1f;
					if (pix) {
						if ((pfpix0 & 0x15) && pf1pri <= (sprpix >> 12))
							pix = 0;
						if ((pfpix0 & 0x2a) && pf2pri <= (sprpix >> 12))
							pix = 0;
					}

					if (pix)
						dst[x * 2 + 0] = aga_palette[pix];
					else
						dst[x * 2 + 0] = aga_palette[separate_bitplanes[(CUSTOM_REG(REG_BPLCON2) >> 6) & 1][pfpix0]];

					pix = sprpix & 0xff;
					if (pix) {
						if ((pfpix1 & 0x15) && pf1pri <= (sprpix >> 12))
							pix = 0;
						if ((pfpix1 & 0x2a) && pf2pri <= (sprpix >> 12))
							pix = 0;
					}

					if (pix)
						dst[x * 2 + 1] = aga_palette[pix];
					else
						dst[x * 2 + 1] = aga_palette[separate_bitplanes[(CUSTOM_REG(REG_BPLCON2) >> 6) & 1][pfpix1]];
				} else {

					if (sprpix && pf1pri > (sprpix >> 12)) {
						dst[x * 2 + 0] =
							dst[x * 2 + 1] = aga_palette[(sprpix & 0xff)];
					} else {
						dst[x * 2 + 0] = aga_palette[pfpix0];
						dst[x * 2 + 1] = aga_palette[pfpix1];
					}
				}
			}
		}
	}

	if (scanline >= vstart && scanline < vstop) {

		for (pl = 0; pl < planes; pl += 2)
			CUSTOM_REG_LONG(REG_BPL1PTH + pl * 2) += CUSTOM_REG_SIGNED(REG_BPL1MOD);

		for (pl = 1; pl < planes; pl += 2)
			CUSTOM_REG_LONG(REG_BPL1PTH + pl * 2) += CUSTOM_REG_SIGNED(REG_BPL2MOD);
	}

	CUSTOM_REG(REG_COLOR00) = save_color0;

#if GUESS_COPPER_OFFSET
	if (machine->primary_screen->frame_number() % 64 == 0 && scanline == 0) {
		if (input_code_pressed(KEYCODE_Q))
			popmessage("%d", wait_offset -= 1);
		if (input_code_pressed(KEYCODE_W))
			popmessage("%d", wait_offset += 1);
	}
#endif
}

