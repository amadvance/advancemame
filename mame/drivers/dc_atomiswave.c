// license:LGPL-2.1+
// copyright-holders:Samuele Zannoli, R. Belmont, ElSemi, David Haywood, Angelo Salese, Olivier Galibert, MetalliC, Andrea Mazzoleni
/*
 * Sammy Atomiswave
 *
 * The SH7091 boots from a Macronix flash and loads game data into main RAM
 * from a cartridge on the Dreamcast G1 bus.
 */

/*
 * Differences from MAME:
 * The legacy driver connects the devices through C memory handlers and IRQ
 * callbacks. Driver initialization selects the cartridge key for each set.
 * The BIOS flash, cartridge and PowerVR2 are wired to the legacy 64-bit
 * SH-4 map. The ARM7 and AICA share sound RAM through the G2 bus,
 * and Maple reads the legacy input ports.
 *
 * PowerVR2 renders on the OSD worker. When direct scanout is enabled, full
 * 640x480 RGB555 and RGB565 render targets can stay in host 32-bit bitmaps. The
 * display can read one bitmap while the worker draws into the other. It waits
 * when reading the worker's target or when falling back to the native framebuffer.
 * The native pixels are packed into VRAM on demand.
 *
 * The 2D span renderer uses fixed-point texture coordinates for nearest VQ
 * sampling when depth and the texture row are constant across the span.
 * Texture rounding can differ from the perspective renderer.
 *
 * MACHINE_START(atomiswave) enables direct scanout and the 2D span renderer
 * for all sets, through the flags passed to pvr_start. The spans not meeting
 * the 2D conditions use the perspective renderer. Clear PVR_RENDER_FAST_2D to
 * always use it while keeping direct scanout.
 *
 * PVR_RENDER_CROP_448 removes the 16 black lines above and below the mslug6
 * gameplay, also cropping the screens using all the 480 lines.
 *
 * PVR_RENDER_VQ_TEXTURE_CACHE enables a bounded cache of decoded VQ textures
 * for all Atomiswave sets. Clear it to sample the compressed textures directly.
 *
 * SH4_JIT_SKIP_ATOMISWAVE_POLL_LOOPS enables the SH-4 polling and retry
 * loop shortcuts for all Atomiswave sets. Clear it to execute these loops
 * normally while keeping the JIT and direct RAM available.
 * SH4_JIT_NATIVE_DIVISION replaces complete DIV0U/DIV0S and ROTCL/DIV1
 * sequences with a native division for supported operands when a full
 * sequence fits in the timeslice. Clear it to execute the individual steps.
 */

#include "driver.h"
#include "cpu/arm7/arm7core.h"
#include "cpu/sh4/sh4.h"
#include "machine/awboard.h"
#include "machine/dc_g2if.h"
#include "machine/intelfsh.h"
#include "machine/maple-dc.h"
#include "sound/aica.h"
#include "vidhrdw/powervr2.h"

#define AW_NVRAM_SIZE 0x20000

#define SB_C2DSTAT (0x000 / 4)
#define SB_C2DLEN (0x004 / 4)
#define SB_C2DST (0x008 / 4)
#define SB_SDST (0x020 / 4)
#define SB_LMMODE0 (0x084 / 4)
#define SB_LMMODE1 (0x088 / 4)
#define SB_SBREV (0x09c / 4)
#define SB_ISTNRM (0x100 / 4)
#define SB_ISTEXT (0x104 / 4)
#define SB_ISTERR (0x108 / 4)
#define SB_IML2NRM (0x110 / 4)
#define SB_IML4NRM (0x120 / 4)
#define SB_IML6NRM (0x130 / 4)
#define SB_PDTNRM (0x140 / 4)
#define SB_PDTEXT (0x144 / 4)
#define SB_G2DTNRM (0x150 / 4)
#define SB_G2DTEXT (0x154 / 4)
#define IST_DMA_G1 0x00004000
#define IST_DMA_MAPLE 0x00001000
#define IST_DMA_CH2 0x00080000
#define IST_DMA_SORT 0x00100000
#define IST_DMA_AICA 0x00008000
#define IST_EXT_AICA 0x00000002

static UINT64* aw_sram;
static UINT64* aw_mainram;
static UINT64* aw_texture;
static UINT64* aw_framebuffer;
static mame_timer* aw_ch2_timer;
static UINT32* aw_soundram;
static UINT32 aw_rtc;
static mame_timer* aw_rtc_timer;
static int aw_rtc_write_enable;
static int aw_arm_reset;
static UINT8 aw_key;
static UINT32 aw_sysctrl[0x200 / 4];
static UINT8 aw_ctrl_type;

static READ64_HANDLER(aw_flash_r)
{
	return intelflash_read8_64le(0, offset * 8, mem_mask);
}

static WRITE64_HANDLER(aw_flash_w)
{
	int i;
	for (i = 0; i < 8; i++)
		if (!(mem_mask & (U64(0xff) << (i * 8))))
			intelflash_write(0, offset * 8 + i, (UINT8)(data >> (i * 8)));
}

static void aw_update_interrupts(void)
{
	int level;
	aw_sysctrl[SB_ISTNRM] &= 0x3fffffff;
	if (aw_sysctrl[SB_ISTEXT])
		aw_sysctrl[SB_ISTNRM] |= 0x40000000;
	if (aw_sysctrl[SB_ISTERR])
		aw_sysctrl[SB_ISTNRM] |= 0x80000000;

	for (level = 6; level > 0; level -= 2) {
		int mask = SB_IML2NRM + (level - 2) * 2;
		if ((aw_sysctrl[mask] & aw_sysctrl[SB_ISTNRM])
			|| (aw_sysctrl[mask + 1] & aw_sysctrl[SB_ISTEXT])
			|| (aw_sysctrl[mask + 2] & aw_sysctrl[SB_ISTERR]))
			break;
	}
	sh4_set_irln_input(0, 15 - level);
	pvr_dma_trigger((aw_sysctrl[SB_PDTNRM] & aw_sysctrl[SB_ISTNRM])
		|| (aw_sysctrl[SB_PDTEXT] & aw_sysctrl[SB_ISTEXT]));
	dc_g2_trigger((aw_sysctrl[SB_G2DTNRM] & aw_sysctrl[SB_ISTNRM])
		|| (aw_sysctrl[SB_G2DTEXT] & aw_sysctrl[SB_ISTEXT]));
}

static void aw_g1_irq(void)
{
	aw_sysctrl[SB_ISTNRM] |= IST_DMA_G1;
	aw_update_interrupts();
}

static void aw_maple_irq(void)
{
	aw_sysctrl[SB_ISTNRM] |= IST_DMA_MAPLE;
	aw_update_interrupts();
}

static int aw_maple_input(unsigned port, unsigned field)
{
	static const char* const tags[4][8] = {
		{ "P1.0", "P1.1", "P1.A0", "P1.A1", "P1.A2", "P1.A3", "P1.A4", "P1.A5" },
		{ "P2.0", "P2.1", "P2.A0", "P2.A1", "P2.A2", "P2.A3", "P2.A4", "P2.A5" },
		{ "P3.0", "P3.1", "P3.A0", "P3.A1", "P3.A2", "P3.A3", "P3.A4", "P3.A5" },
		{ "P4.0", "P4.1", "P4.A0", "P4.A1", "P4.A2", "P4.A3", "P4.A4", "P4.A5" }
	};
	static const char* const wheel[3] = { "WHEEL", "GAS", "BRAKE" };
	static const char* const sticks[2][2] = {
		{ "STICK1X", "STICK1Y" },
		{ "STICK2X", "STICK2Y" }
	};

	/* the driving games read the wheel and the pedals as the axes 2 to 4 */
	/* of the maple ports 0 and 2, the second player has an idle wheel */
	if (field >= 2 && readinputportbytag_safe("WHEEL", (UINT32)-1) != (UINT32)-1) {
		if (field < 4 || field == 7)
			return 0x80;
		if ((port & 1) == 0)
			return readinputportbytag(wheel[field - 4]);
		return field == 4 ? 0x80 : 0;
	}

	/* the games with only a stick have it on the maple ports 2 and 3, */
	/* and read it as X reversed, Y, X and Y */
	if (field >= 4 && port >= 2) {
		int value = (int)readinputportbytag_safe(sticks[port - 2][field & 1], (UINT32)-1);
		if (value >= 0)
			return (field == 4) ? MIN(0x100 - value, 0xff) : value;
	}

	return (int)readinputportbytag_safe(tags[port][field], (UINT32)-1);
}

static void aw_pvr_irq(unsigned source)
{
	static const UINT32 normal[] = {
		0x40, 0x80, 0x100, 0x200, 0x400, 0x200000,
		0x08, 0x10, 0x20, 0x01, 0x04, 0x02, 0x0800
	};
	if (source == ERR_ISP_LIMIT_IRQ)
		aw_sysctrl[SB_ISTERR] |= 0x04;
	else if (source == ERR_PVRIF_ILL_ADDR_IRQ)
		aw_sysctrl[SB_ISTERR] |= 0x40;
	else
		aw_sysctrl[SB_ISTNRM] |= normal[source];
	aw_update_interrupts();
}

static void aw_ch2_done(int param)
{
	aw_sysctrl[SB_C2DLEN] = 0;
	aw_sysctrl[SB_C2DST] = 0;
	aw_sysctrl[SB_ISTNRM] |= IST_DMA_CH2;
	aw_update_interrupts();
}

static void aw_ch2_start(void)
{
	struct sh4_ddt_dma ddt = { 0 };
	UINT32 address = (aw_sysctrl[SB_C2DSTAT] & 0x03ffffe0) | 0x10000000;

	ddt.destination = address;
	ddt.length = aw_sysctrl[SB_C2DLEN] ? aw_sysctrl[SB_C2DLEN] : 0x1000000;
	ddt.size = 1;
	ddt.channel = 2;
	ddt.mode = 25;
	sh4_dma_ddt(0, &ddt);

	/* Only direct texture transfers advance the visible destination register. */
	aw_sysctrl[SB_C2DSTAT] = address + ((address & 0x01000000) ? ddt.length : 0);
	timer_adjust(aw_ch2_timer, TIME_IN_CYCLES(ddt.length / 4, 0), 0, TIME_NEVER);
}

static void aw_g2_irq(unsigned channel, unsigned event)
{
	if (event == G2_DMA_DONE)
		aw_sysctrl[SB_ISTNRM] |= IST_DMA_AICA << channel;
	else if (event == G2_DMA_ILLEGAL_ADDRESS)
		aw_sysctrl[SB_ISTERR] |= 0x8000 << channel;
	else
		aw_sysctrl[SB_ISTERR] |= 0x80000 << channel;
	aw_update_interrupts();
}

static void aw_aica_arm_irq(int state)
{
	cpunum_set_input_line(1, ARM7_FIRQ_LINE, state ? ASSERT_LINE : CLEAR_LINE);
}

static void aw_aica_sh4_irq(int state)
{
	if (state)
		aw_sysctrl[SB_ISTEXT] |= IST_EXT_AICA;
	else
		aw_sysctrl[SB_ISTEXT] &= ~IST_EXT_AICA;
	aw_update_interrupts();
}

static const struct aica_interface aw_aica_interface = {
	aw_aica_arm_irq,
	aw_aica_sh4_irq
};

static READ64_HANDLER(aw_soundram_r)
{
	return aw_soundram[offset * 2] | ((UINT64)aw_soundram[offset * 2 + 1] << 32);
}

static WRITE64_HANDLER(aw_soundram_w)
{
	UINT64 value = (aw_soundram_r(offset, 0) & mem_mask) | (data & ~mem_mask);
	aw_soundram[offset * 2] = value;
	aw_soundram[offset * 2 + 1] = value >> 32;
}

static READ32_HANDLER(aw_arm_aica_r)
{
	return (UINT16)mem_mask != 0xffff ? aica_r(offset * 2, (UINT16)mem_mask) : 0;
}

static WRITE32_HANDLER(aw_arm_aica_w)
{
	if ((UINT16)mem_mask != 0xffff)
		aica_w(offset * 2, (UINT16)data, (UINT16)mem_mask);
}

static UINT16 aw_aica_read(unsigned reg, UINT16 mem_mask)
{
	return reg == 0x2c00 / 4 ? aw_arm_reset : aica_r(reg * 2, mem_mask);
}

static READ64_HANDLER(aw_aica_r)
{
	UINT64 value = 0;
	if ((UINT16)mem_mask != 0xffff)
		value = aw_aica_read(offset * 2, (UINT16)mem_mask);
	if ((UINT16)(mem_mask >> 32) != 0xffff)
		value |= (UINT64)aw_aica_read(offset * 2 + 1, mem_mask >> 32) << 32;
	return value;
}

static void aw_aica_write(unsigned reg, UINT16 data, UINT16 mem_mask)
{
	if (reg == 0x2c00 / 4 && !(mem_mask & 0xff)) {
		aw_arm_reset = data & 1;
		cpunum_set_input_line(1, INPUT_LINE_RESET, aw_arm_reset ? ASSERT_LINE : CLEAR_LINE);
	}
	aica_w(reg * 2, data, mem_mask);
}

static WRITE64_HANDLER(aw_aica_w)
{
	if ((UINT16)mem_mask != 0xffff)
		aw_aica_write(offset * 2, (UINT16)data, (UINT16)mem_mask);
	if ((UINT16)(mem_mask >> 32) != 0xffff)
		aw_aica_write(offset * 2 + 1, data >> 32, mem_mask >> 32);
}

static void aw_rtc_tick(int param)
{
	aw_rtc++;
}

static READ64_HANDLER(aw_rtc_r)
{
	return offset == 0 ? (aw_rtc >> 16) | ((UINT64)(UINT16)aw_rtc << 32) : 0;
}

static WRITE64_HANDLER(aw_rtc_w)
{
	if (offset == 1 && !(mem_mask & 0xff))
		aw_rtc_write_enable = data & 1;
	if (offset == 0 && aw_rtc_write_enable) {
		UINT32 mask = ((UINT32)(UINT16)mem_mask << 16) | (UINT16)(mem_mask >> 32);
		UINT32 updated = ((UINT32)(UINT16)data << 16) | (UINT16)(data >> 32);
		aw_rtc = (aw_rtc & mask) | (updated & ~mask);
		if ((UINT16)(mem_mask >> 32) != 0xffff)
			timer_adjust(aw_rtc_timer, TIME_IN_SEC(1), 0, TIME_IN_SEC(1));
	}
}

static READ64_HANDLER(aw_sysctrl_r)
{
	return aw_sysctrl[offset * 2] | ((UINT64)aw_sysctrl[offset * 2 + 1] << 32);
}

static void aw_sysctrl_write(unsigned reg, UINT32 data, UINT32 mem_mask)
{
	UINT32 old = aw_sysctrl[reg];
	switch (reg) {
	case SB_C2DST :
		COMBINE_DATA(&aw_sysctrl[reg]);
		if (!(old & 1) && (aw_sysctrl[reg] & 1))
			aw_ch2_start();
		break;
	case SB_SDST :
		if (data & ~mem_mask & 1) {
			aw_sysctrl[reg] = 0;
			aw_sysctrl[SB_ISTNRM] |= IST_DMA_SORT;
			aw_update_interrupts();
		}
		break;
	case SB_ISTNRM :
	case SB_ISTERR :
		aw_sysctrl[reg] &= ~(data & ~mem_mask);
		break;
	case SB_ISTEXT :
		/* External interrupts are cleared by the originating device. */
		break;
	default :
		COMBINE_DATA(&aw_sysctrl[reg]);
		break;
	}
}

static WRITE64_HANDLER(aw_sysctrl_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		aw_sysctrl_write(offset * 2, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		aw_sysctrl_write(offset * 2 + 1, data >> 32, mem_mask >> 32);
	if (offset >= SB_ISTNRM / 2)
		aw_update_interrupts();
}

static READ64_HANDLER(aw_modem_r)
{
	if (offset == 0x280 / 8)
		return (readinputportbytag("COINS") & 0x0f)
			| ((UINT64)readinputportbytag_safe("EXID_IN", aw_ctrl_type) << 32);
	return 0;
}

static WRITE64_HANDLER(aw_modem_w)
{
	if (offset == 0x280 / 8 && !(mem_mask & (U64(0xff) << 32)))
		aw_ctrl_type = (data >> 32) & 0xf0;
}

static READ64_HANDLER(aw_allnet_r)
{
	UINT32 pc = activecpu_get_pc() & 0x1fffffff;

	/* Bypass the checks for the unemulated ALL.Net board and its protection PIC. */
	switch (pc) {
	case 0x0c03cb10 :
	case 0x0c03cb2e :
	case 0x0c03cb30 :
		aw_mainram[0x357fe / 8] |= U64(0x0200) << 48;
		aw_mainram[0x358e2 / 8] |= U64(0x0200) << 16;
		aw_mainram[0x38bb2 / 8] |= U64(0x0200) << 16;
		aw_mainram[0x38bee / 8] |= U64(0x0200) << 48;
		break;

	case 0x0c108210 :
	case 0x0c10823e :
	case 0x0c108240 :
		aw_mainram[0x9acc8 / 8] = (aw_mainram[0x9acc8 / 8] & ~U64(0xffff)) | 9;
		break;
	}
	return 0;
}

static WRITE64_HANDLER(aw_texture0_w)
{
	pvr_texture_write(offset, data, mem_mask, aw_sysctrl[SB_LMMODE0]);
}

static WRITE64_HANDLER(aw_texture1_w)
{
	pvr_texture_write(offset, data, mem_mask, aw_sysctrl[SB_LMMODE1]);
}

static ADDRESS_MAP_START(aw_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x00000000, 0x0001ffff) AM_READWRITE(aw_flash_r, aw_flash_w)
	AM_RANGE(0x00200000, 0x0021ffff) AM_RAM AM_BASE(&aw_sram)
	AM_RANGE(0x005f6800, 0x005f69ff) AM_READWRITE(aw_sysctrl_r, aw_sysctrl_w)
	AM_RANGE(0x005f6c00, 0x005f6cff) AM_MIRROR(0x02000000) AM_READWRITE(maple_r, maple_w)
	AM_RANGE(0x005f7000, 0x005f70ff) AM_MIRROR(0x02000000) AM_READWRITE(aw_board_r, aw_board_w)
	AM_RANGE(0x005f7400, 0x005f74ff) AM_MIRROR(0x02000000) AM_READWRITE(aw_g1_r, aw_g1_w)
	AM_RANGE(0x005f7800, 0x005f78ff) AM_MIRROR(0x02000000) AM_READWRITE(dc_g2_r, dc_g2_w)
	AM_RANGE(0x005f7c00, 0x005f7cff) AM_MIRROR(0x02000000) AM_READWRITE(pvr_dma_r, pvr_dma_w)
	AM_RANGE(0x005f8000, 0x005f9fff) AM_MIRROR(0x02000000) AM_READWRITE(pvr_ta_r, pvr_ta_w)
	AM_RANGE(0x00600000, 0x006007ff) AM_READWRITE(aw_modem_r, aw_modem_w)
	AM_RANGE(0x00700000, 0x00707fff) AM_READWRITE(aw_aica_r, aw_aica_w)
	AM_RANGE(0x00710000, 0x0071000f) AM_MIRROR(0x02000000) AM_READWRITE(aw_rtc_r, aw_rtc_w)
	AM_RANGE(0x00800000, 0x00ffffff) AM_READWRITE(aw_soundram_r, aw_soundram_w)
	AM_RANGE(0x04000000, 0x047fffff) AM_MIRROR(0x02800000) AM_RAM AM_WRITE(pvr_texture_ram_w) AM_BASE(&aw_texture)
	AM_RANGE(0x05000000, 0x057fffff) AM_MIRROR(0x02800000) AM_READWRITE(pvr_framebuffer_r, pvr_framebuffer_w) AM_BASE(&aw_framebuffer)
	AM_RANGE(0x0c000000, 0x0cffffff) AM_MIRROR(0x03000000) AM_RAM AM_BASE(&aw_mainram)
	AM_RANGE(0x10000000, 0x107fffff) AM_MIRROR(0x02000000) AM_WRITE(ta_fifo_poly_w)
	AM_RANGE(0x10800000, 0x10ffffff) AM_WRITE(pvr_yuv_w)
	AM_RANGE(0x11000000, 0x117fffff) AM_MIRROR(0x00800000) AM_WRITE(aw_texture0_w)
	AM_RANGE(0x13000000, 0x137fffff) AM_MIRROR(0x00800000) AM_WRITE(aw_texture1_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(aw_audio_map, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x007fffff) AM_RAM AM_BASE(&aw_soundram)
	AM_RANGE(0x00800000, 0x00807fff) AM_READWRITE(aw_arm_aica_r, aw_arm_aica_w)
ADDRESS_MAP_END

/* The guns are on the maple ports 2 and 3, the sets using them have the GUN ports. */
/*
 * The gun games convert the raw position of the gun with their own calibration,
 * which by default is missing or wrong for the emulated guns. All of them use the
 * same library, which keeps in main RAM a table of pointers: the calibration X
 * of the gun 1 and 2, the calibration Y of the gun 1 and 2, and the positions of
 * the calibration targets in the same order, relative to the screen center.
 * This is the address of that table for each game.
 */
static const struct {
	const char* name;
	UINT32 table;
} aw_gun_tables[] = {
	{ "sprtshot", 0x8c24b798 },
	{ "rangrmsn", 0x8c6e87a4 },
	{ "xtrmhunt", 0x8c2841e0 },
	{ "xtrmhnt2", 0x8c2493e4 },
	{ "claychal", 0x8c1f4090 }
};

static UINT32* aw_ram_pointer(UINT32 address)
{
	if ((address >> 24) != 0x8c)
		return NULL;
	return (UINT32*)aw_mainram + (address & 0xffffff) / 4;
}

/*
 * Set the exact calibration, computed from the targets of the game. We cannot
 * set it in the backup RAM, as it is protected by a CRC.
 */
static void aw_gun_calibrate(void)
{
	/* raw position of the screen center, line and horizontal counter */
	static const int center[2] = { 286 + 320, 21 + 240 };
	const UINT32* table;
	int i, j, k;

	for (i = 0; i < ARRAY_LENGTH(aw_gun_tables); i++)
		if (strcmp(Machine->gamedrv->name, aw_gun_tables[i].name) == 0)
			break;
	if (i == ARRAY_LENGTH(aw_gun_tables))
		return;

	table = aw_ram_pointer(aw_gun_tables[i].table);
	for (j = 0; j < 4; j++) {
		UINT32* calibration = aw_ram_pointer(table[j]);
		const INT32* target = (const INT32*)aw_ram_pointer(table[j + 4]);

		/* the table may be not yet initialized by the game */
		if (calibration && target && target[0] < 0 && target[1] == 0)
			for (k = 0; k < 3; k++)
				calibration[k] = center[j / 2] + target[k];
	}
}

static double aw_gun_aim(unsigned port)
{
	int player = port - 2;
	aw_gun_calibrate();
	return pvr_aim_lightgun(readinputportbytag(player ? "GUN2X" : "GUN1X"),
			readinputportbytag(player ? "GUN2Y" : "GUN1Y"));
}

/* the crosshair of the player 2 is shown only after its gun is used */
static int aw_gun2_used;

static int aw_mouse_last[2][2];

/* movement of the trackballs from the previous request */
static void aw_mouse_move(unsigned port, int* x, int* y)
{
	static const char* const tags[2][2] = {
		{ "TRACK1X", "TRACK1Y" },
		{ "TRACK2X", "TRACK2Y" }
	};
	int delta[2];
	int i;

	for (i = 0; i < 2; i++) {
		int value = readinputportbytag(tags[port - 2][i]);

		/* the ports are 10 bit counters that wrap around */
		delta[i] = ((value - aw_mouse_last[port - 2][i] + 0x200) & 0x3ff) - 0x200;
		aw_mouse_last[port - 2][i] = value;
	}
	*x = delta[0];
	*y = delta[1];
}

static MACHINE_START(atomiswave)
{
	UINT8* bios = memory_region(REGION_USER1);
	int crop = !strcmp(Machine->gamedrv->name, "mslug6") ? PVR_RENDER_CROP_448 : 0;

	/* Skip the long delay on the Sammy BIOS startup logo, as in MAME. */
	if (bios[0x98e] == 0xf7 && bios[0x98f] == 0x8b) {
		bios[0x98e] = 0x09;
		bios[0x98f] = 0x00;
	}
	intelflash_init(0, FLASH_MACRONIX_29L001MC, bios);
	sh4_set_fastram(0, 0x0c000000, 0x0cffffff, 0x03000000, aw_mainram);
	sh4_set_jit_flags(0, SH4_JIT_SKIP_ATOMISWAVE_POLL_LOOPS | SH4_JIT_NATIVE_DIVISION);
	aw_board_init(memory_region(REGION_USER2), memory_region_length(REGION_USER2), aw_key, aw_g1_irq);
	aw_ch2_timer = timer_alloc(aw_ch2_done);
	aw_rtc_timer = timer_alloc(aw_rtc_tick);
	aw_rtc = (UINT32)mame_get_time(NULL) + 631152000U;
	timer_adjust(aw_rtc_timer, TIME_IN_SEC(1), 0, TIME_IN_SEC(1));
	pvr_start(aw_texture, aw_framebuffer, aw_pvr_irq,
		PVR_RENDER_VQ_TEXTURE_CACHE | PVR_RENDER_DIRECT_SCANOUT | PVR_RENDER_FAST_2D | crop);
	maple_start(aw_maple_input, aw_maple_irq);
	if (readinputportbytag_safe("GUN1X", (UINT32)-1) != (UINT32)-1)
		maple_set_lightguns(aw_gun_aim);
	if (readinputportbytag_safe("TRACK1X", (UINT32)-1) != (UINT32)-1)
		maple_set_mice(aw_mouse_move);
	memset(aw_mouse_last, 0, sizeof(aw_mouse_last));
	aw_gun2_used = 0;
	pvr_set_maple_trigger(maple_hw_trigger);
	dc_g2_start(aw_g2_irq);
	aica_set_ram(aw_soundram, 0x800000);
	return 0;
}

static MACHINE_RESET(atomiswave)
{
	memset(aw_sysctrl, 0, sizeof(aw_sysctrl));
	aw_sysctrl[SB_SBREV] = 0x0b;
	aw_ctrl_type = 0xf0;
	aw_rtc_write_enable = 0;
	aw_arm_reset = 1;
	cpunum_set_input_line(1, INPUT_LINE_RESET, ASSERT_LINE);
	intelflash_reset(0);
	aw_board_reset();
	timer_adjust(aw_ch2_timer, TIME_NEVER, 0, TIME_NEVER);
	pvr_reset();
	maple_reset();
	dc_g2_reset();
}

static NVRAM_HANDLER(atomiswave)
{
	if (!file)
		memset(aw_sram, 0, AW_NVRAM_SIZE);
	else if (read_or_write)
		mame_fwrite(file, aw_sram, AW_NVRAM_SIZE);
	else
		mame_fread(file, aw_sram, AW_NVRAM_SIZE);

	if (file)
		nvram_handler_intelflash(0, file, read_or_write);
}

INPUT_PORTS_START(atomiswave)
	PORT_START_TAG("COINS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0c, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("P1.0")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3)

	PORT_START_TAG("P1.1")
	PORT_BIT(0x98, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_SERVICE_NO_TOGGLE(0x40, IP_ACTIVE_LOW)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON4)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON5)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON6)

	PORT_START_TAG("P2.0")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)

	PORT_START_TAG("P2.1")
	PORT_BIT(0xd8, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_SERVICE2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(2)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_PLAYER(2)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_PLAYER(2)
INPUT_PORTS_END

/* games with five, four and three buttons */
INPUT_PORTS_START(atomiswave_b5)
	PORT_INCLUDE(atomiswave)

	PORT_MODIFY("P1.1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P2.1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

INPUT_PORTS_START(atomiswave_b4)
	PORT_INCLUDE(atomiswave)

	PORT_MODIFY("P1.1")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P2.1")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

INPUT_PORTS_START(atomiswave_b3)
	PORT_INCLUDE(atomiswave)

	PORT_MODIFY("P1.1")
	PORT_BIT(0x07, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P2.1")
	PORT_BIT(0x07, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

/* rotation on two buttons and pointing with left and right */
INPUT_PORTS_START(atomiswave_bass)
	PORT_INCLUDE(atomiswave_b3)

	/* the rod is pointed with buttons, the arrows move the trackball */
	PORT_MODIFY("P1.0")
	PORT_BIT(0x31, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_NAME("P1 Point Left") PORT_PLAYER(1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_NAME("P1 Point Right") PORT_PLAYER(1)
	PORT_MODIFY("P2.0")
	PORT_BIT(0x31, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_NAME("P2 Point Left") PORT_PLAYER(2)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_NAME("P2 Point Right") PORT_PLAYER(2)
INPUT_PORTS_END

/* only an analog stick, see aw_maple_input() */
INPUT_PORTS_START(atomiswave_pong)
	PORT_INCLUDE(atomiswave_b3)

	PORT_MODIFY("P1.0")
	PORT_BIT(0xf7, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P2.0")
	PORT_BIT(0xf7, IP_ACTIVE_LOW, IPT_UNUSED)

	/* two more standard controllers on the maple ports 2 and 3 */
	PORT_START_TAG("EXID_IN")
	PORT_BIT(0xff, 0x00, IPT_UNUSED)
	PORT_START_TAG("P3.0")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("P3.1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("P4.0")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("P4.1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("STICK1X")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_START_TAG("STICK1Y")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_START_TAG("STICK2X")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_PLAYER(2)
	PORT_START_TAG("STICK2Y")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_PLAYER(2)
INPUT_PORTS_END

/* rotation, pointing and a trackball for each player on the maple ports 2 and 3 */
INPUT_PORTS_START(atomiswave_fishing)
	PORT_INCLUDE(atomiswave_bass)

	PORT_START_TAG("TRACK1X")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_X) PORT_SENSITIVITY(300) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_START_TAG("TRACK1Y")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_Y) PORT_SENSITIVITY(300) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_START_TAG("TRACK2X")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_X) PORT_SENSITIVITY(300) PORT_KEYDELTA(10) PORT_PLAYER(2)
	PORT_START_TAG("TRACK2Y")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_Y) PORT_SENSITIVITY(300) PORT_KEYDELTA(10) PORT_PLAYER(2)
INPUT_PORTS_END

/* a steering dial for each player, the game reads it as the Y axis of a mouse */
INPUT_PORTS_START(atomiswave_drive)
	PORT_INCLUDE(atomiswave)

	/* the arrows move the trackball, they must not press the joystick too */
	PORT_MODIFY("P1.0")
	PORT_BIT(0xf0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_MODIFY("P2.0")
	PORT_BIT(0xf0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("TRACK1X")
	PORT_BIT(0x3ff, 0, IPT_UNUSED)
	PORT_START_TAG("TRACK1Y")
	PORT_BIT(0x3ff, 0, IPT_DIAL) PORT_REVERSE PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_START_TAG("TRACK2X")
	PORT_BIT(0x3ff, 0, IPT_UNUSED)
	PORT_START_TAG("TRACK2Y")
	PORT_BIT(0x3ff, 0, IPT_DIAL) PORT_REVERSE PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_PLAYER(2)
INPUT_PORTS_END

INPUT_PORTS_START(atomiswave_gun)
	PORT_INCLUDE(atomiswave)

	/* the controllers have only the pump, the triggers are on the guns */
	PORT_MODIFY("P1.0")
	PORT_BIT(0xf3, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("P1 Pump")
	PORT_MODIFY("P2.0")
	PORT_BIT(0xf3, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) PORT_NAME("P2 Pump")
	PORT_MODIFY("P1.1")
	PORT_BIT(0x07, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P2.1")
	PORT_BIT(0x07, IP_ACTIVE_LOW, IPT_UNUSED)

	/* the types of the devices on the maple ports 2 and 3, both light guns */
	PORT_START_TAG("EXID_IN")
	PORT_BIT(0xff, 0x50, IPT_UNUSED)
	PORT_START_TAG("P3.0")
	PORT_BIT(0xfb, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_START_TAG("P3.1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("P4.0")
	PORT_BIT(0xfb, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_START_TAG("P4.1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	/* aim in the pixels of the 640x480 framebuffer */
	PORT_START_TAG("GUN1X")
	PORT_BIT(0x3ff, 320, IPT_LIGHTGUN_X) PORT_MINMAX(0, 639) PORT_SENSITIVITY(50) PORT_KEYDELTA(10)
	PORT_START_TAG("GUN1Y")
	PORT_BIT(0x3ff, 240, IPT_LIGHTGUN_Y) PORT_MINMAX(0, 479) PORT_SENSITIVITY(50) PORT_KEYDELTA(10)
	PORT_START_TAG("GUN2X")
	PORT_BIT(0x3ff, 320, IPT_LIGHTGUN_X) PORT_MINMAX(0, 639) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_PLAYER(2)
	PORT_START_TAG("GUN2Y")
	PORT_BIT(0x3ff, 240, IPT_LIGHTGUN_Y) PORT_MINMAX(0, 479) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_PLAYER(2)
INPUT_PORTS_END

INPUT_PORTS_START(atomiswave4)
	PORT_INCLUDE(atomiswave)

	PORT_MODIFY("COINS")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_COIN3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN4)

	PORT_MODIFY("P1.1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P2.1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("EXID_IN")
	// return 0x0x for p3/p4 connectors to work properly
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P3.0")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START3)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3)

	PORT_START_TAG("P3.1")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN) // IPT_SERVICE3 )
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(3)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_PLAYER(3)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("P4.0")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START4)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(4)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(4)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4)

	PORT_START_TAG("P4.1")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN) //IPT_SERVICE4 )
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(4)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_PLAYER(4)
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

INPUT_PORTS_START(atomiswave_wheel)
	PORT_START_TAG("P1.0")
	PORT_BIT(0xc7, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_NAME("High Gear")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_NAME("Low Gear")

	PORT_START_TAG("P1.1")
	PORT_SERVICE_NO_TOGGLE(0x40, IP_ACTIVE_LOW)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x9f, IP_ACTIVE_LOW, IPT_UNUSED)

	/* two more standard controllers on the maple ports 2 and 3 */
	PORT_START_TAG("EXID_IN")
	PORT_BIT(0xff, 0x00, IPT_UNUSED)
	PORT_START_TAG("P3.0")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("P3.1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("P4.0")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("P4.1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	/* see aw_maple_input() */
	PORT_START_TAG("WHEEL") /* steering */
	PORT_BIT(0xff, 0x80, IPT_PADDLE) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(4)

	PORT_START_TAG("GAS") /* gas pedal */
	PORT_BIT(0xff, 0x00, IPT_PEDAL) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(20)

	PORT_START_TAG("BRAKE") /* brake */
	PORT_BIT(0xff, 0x00, IPT_PEDAL2) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(40)

	PORT_START_TAG("COINS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0c, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

INPUT_PORTS_START(atomiswave_ftspeed)
	PORT_INCLUDE(atomiswave_wheel)

	/* not the buttons 1 and 2, their default keys are the ones of the pedals */
	PORT_MODIFY("P1.0")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Boost")
INPUT_PORTS_END

static VIDEO_UPDATE(atomiswave_gun)
{
	int player;
	video_update_powervr2(screen, bitmap, cliprect);
	if (readinputportbytag("GUN2X") != 320 || readinputportbytag("GUN2Y") != 240
		|| !(readinputportbytag("P4.0") & 0x04))
		aw_gun2_used = 1;
	for (player = 0; player <= aw_gun2_used; player++)
		draw_crosshair(bitmap,
			Machine->visible_area.min_x + readinputportbytag(player ? "GUN2X" : "GUN1X"),
			Machine->visible_area.min_y + readinputportbytag(player ? "GUN2Y" : "GUN1Y"),
			cliprect, player);
}

static MACHINE_DRIVER_START(atomiswave)
	MDRV_CPU_ADD(SH4LE, 200000000)
	MDRV_CPU_PROGRAM_MAP(aw_map, 0)
	MDRV_CPU_ADD(ARM7, 2822400)
	MDRV_CPU_PROGRAM_MAP(aw_audio_map, 0)

	MDRV_MACHINE_START(atomiswave)
	MDRV_MACHINE_RESET(atomiswave)
	MDRV_NVRAM_HANDLER(atomiswave)

	MDRV_FRAMES_PER_SECOND(26917136.0 / (820 * 532))
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(820, 532)
	/* the area selected by the games at startup, to avoid a video mode change */
	MDRV_VISIBLE_AREA(42, 681, 0, 479)
	MDRV_PALETTE_LENGTH(32768)
	MDRV_VIDEO_UPDATE(powervr2)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(AICA, 22579200)
	MDRV_SOUND_CONFIG(aw_aica_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(atomiswave_gun)
	MDRV_IMPORT_FROM(atomiswave)
	MDRV_VIDEO_UPDATE(atomiswave_gun)
MACHINE_DRIVER_END

/* mslug6 draws only the central 448 lines */
static MACHINE_DRIVER_START(mslug6)
	MDRV_IMPORT_FROM(atomiswave)
	MDRV_VISIBLE_AREA(42, 681, 16, 463)
MACHINE_DRIVER_END

static DRIVER_INIT(awbios)
{
	aw_key = 0;
}

static DRIVER_INIT(xtrmhnt2)
{
	aw_key = 0x2a;
	memory_install_read64_handler(0, ADDRESS_SPACE_PROGRAM, 0x01000000, 0x0100011f, 0, 0, aw_allnet_r);
}

#define AW_CART_INIT(name, key) static DRIVER_INIT(name) { aw_key = key; }

AW_CART_INIT(fotns, 0xc2)
AW_CART_INIT(rangrmsn, 0x88)
AW_CART_INIT(sprtshot, 0x64)
AW_CART_INIT(xtrmhunt, 0xe4)
AW_CART_INIT(anmlbskt, 0x45)
AW_CART_INIT(anmlbskta, 0x45)
AW_CART_INIT(blokpong, 0x45)
AW_CART_INIT(dolphin, 0x40)
AW_CART_INIT(demofist, 0x90)
AW_CART_INIT(rumblef, 0xaa)
AW_CART_INIT(rumblefp, 0x25)
AW_CART_INIT(ngbc, 0xa0)
AW_CART_INIT(ngbcj, 0xa0)
AW_CART_INIT(kofnw, 0x99)
AW_CART_INIT(kofnwj, 0x99)
AW_CART_INIT(kov7sprt, 0x35)
AW_CART_INIT(ggisuka, 0xed)
AW_CART_INIT(maxspeed, 0x55)
AW_CART_INIT(vfurlong, 0xdb)
AW_CART_INIT(salmankt, 0x77)
AW_CART_INIT(ftspeed, 0x6b)
AW_CART_INIT(kofxi, 0xd3)
AW_CART_INIT(dirtypig, 0x2a)
AW_CART_INIT(mslug6, 0x82)
AW_CART_INIT(samsptk, 0x1d)
AW_CART_INIT(ggx15, 0xc9)
AW_CART_INIT(rumblef2, 0x07)
AW_CART_INIT(rumblf2p, 0x25)
AW_CART_INIT(claychal, 0x2a)
AW_CART_INIT(basschalo, 0x2a)
AW_CART_INIT(basschal, 0x2a)
AW_CART_INIT(waidrive, 0x45)
AW_CART_INIT(mirstad, 0x45)
AW_CART_INIT(sushibar, 0x25)
AW_CART_INIT(prem11, 0x25)

#undef AW_CART_INIT

SYSTEM_BIOS_START(awbios)
	SYSTEM_BIOS_ADD(0, "bios0", "Sammy BIOS")
	SYSTEM_BIOS_ADD(1, "bios1", "Sega BIOS")
SYSTEM_BIOS_END

#define AW_BIOS \
	ROM_REGION(0x020000, REGION_USER1, 0) \
	ROMX_LOAD("bios0.ic23", 0x000000, 0x020000, CRC(719b2b0b) SHA1(b4c1a26bc8906d5275eb28c701dff2b9365bcdfa), ROM_BIOS(1)) \
	ROMX_LOAD("bios1.ic23", 0x000000, 0x020000, CRC(d3e80a9f) SHA1(33024f9d51c04884c2b44ce146f340e7a857b959), ROM_BIOS(1)) \
	ROMX_LOAD("fpr-24363.ic48", 0x000000, 0x020000, CRC(82a105f0) SHA1(5128fe2ddcced77332bdcab691c09958051fa564), ROM_BIOS(2)) \
	ROM_CONTINUE(0x000000, 0x020000) \
	ROM_CONTINUE(0x000000, 0x020000) \
	ROM_CONTINUE(0x000000, 0x020000)

ROM_START(awbios)
	AW_BIOS
ROM_END

ROM_START(fotns)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax1901p01.ic18", 0x0000000, 0x0800000, CRC(a06998b0) SHA1(d617691db5170f6db176e40fc732966d523fd8cf))
	ROM_LOAD("ax1901m01.ic11", 0x1000000, 0x1000000, CRC(ff5a1642) SHA1(49cefcce173f9a811fe9c0c07bee53aeba2bc3a8))
	ROM_LOAD("ax1902m01.ic12", 0x2000000, 0x1000000, CRC(d9aae8a9) SHA1(bf87034088be0847b6e297b7665e0ea4d8cba631))
	ROM_LOAD("ax1903m01.ic13", 0x3000000, 0x1000000, CRC(1711b23d) SHA1(ab628b2ec678839c75245e245297818ef1592d3b))
	ROM_LOAD("ax1904m01.ic14", 0x4000000, 0x1000000, CRC(443bfb26) SHA1(6f7751afa0ca55dd0679758b27bed92b31c1b050))
	ROM_LOAD("ax1905m01.ic15", 0x5000000, 0x1000000, CRC(eb1cada0) SHA1(459d21d622c72606f1d3095e8a25b6c4adccf8ab))
	ROM_LOAD("ax1906m01.ic16", 0x6000000, 0x1000000, CRC(fe6da168) SHA1(d4ab6443383469bb5a4337005de917627a2e21cc))
	ROM_LOAD("ax1907m01.ic17", 0x7000000, 0x1000000, CRC(9d3a0520) SHA1(78583fd171b34439f77a04a97ebe3c9d1bab61cc))

ROM_END

ROM_START(rangrmsn)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax1601p01.ic18", 0x0000000, 0x0800000, CRC(00a74fbb) SHA1(57cc1eedd22d1f553956a825e69a597309ee2bef))
	ROM_LOAD("ax1601m01.ic11", 0x1000000, 0x1000000, CRC(f34eed33) SHA1(1c171fb8aa95877f81ed78652d4a9ff80f7713ff))
	ROM_LOAD("ax1602m01.ic12", 0x2000000, 0x1000000, CRC(a7d59efb) SHA1(a40938ce1399babefc8cf02f579a86cf08e211ef))
	ROM_LOAD("ax1603m01.ic13", 0x3000000, 0x1000000, CRC(7c0aa241) SHA1(3e0e5ff3307dcfa52998fb9b4b14bf54bd056a99))
	ROM_LOAD("ax1604m01.ic14", 0x4000000, 0x1000000, CRC(d2369144) SHA1(da1eae9957d27d1682c4191780cf51b32dfe6659))
	ROM_LOAD("ax1605m01.ic15", 0x5000000, 0x1000000, CRC(0c11c1f9) SHA1(0585db60618c5b97f9b7c203baf7e5ac90883ca6))

ROM_END

ROM_START(sprtshot)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax0101p01.ic18", 0x0000000, 0x0800000, CRC(b3642b5d) SHA1(85eabd9551aefb825ae8eb6422092fb5a58d60f6))
	ROM_LOAD("ax0101m01.ic11", 0x1000000, 0x1000000, CRC(1e39184d) SHA1(663e0cb9f43a0f89d9841e04b3d009f6c5e88d5e))
	ROM_LOAD("ax0102m01.ic12", 0x2000000, 0x1000000, CRC(700764d1) SHA1(310f1606f7bbed1012c119f1ef5d89d231d8489e))
	ROM_LOAD("ax0103m01.ic13", 0x3000000, 0x1000000, CRC(6144e7a8) SHA1(4d4341082f008dfd93ef5bf32a44c80869ef02a8))
	ROM_LOAD("ax0104m01.ic14", 0x4000000, 0x1000000, CRC(ccb72150) SHA1(a1032d321c27f9ff43da41f20b8687bf1958ddc9))

ROM_END

ROM_START(xtrmhunt)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax2401p01.ic18", 0x0000000, 0x0800000, CRC(8e2a11f5) SHA1(b5106314fb8d4483254e83ac3982039bb60a78e8))
	ROM_LOAD("ax2401m01.ic11", 0x1000000, 0x1000000, CRC(76dbc286) SHA1(8f36ca94b8e67c76e0f90b21debc5ac7890f0da1))
	ROM_LOAD("ax2402m01.ic12", 0x2000000, 0x1000000, CRC(cd590ea2) SHA1(ee5e38bf68e95da665be478ebba9cc5ffed52bb7))
	ROM_LOAD("ax2403m01.ic13", 0x3000000, 0x1000000, CRC(06f62eb5) SHA1(f7e8d1dda6bb59ca2bc7cfa1105889b9e8e6d55d))
	ROM_LOAD("ax2404m01.ic14", 0x4000000, 0x1000000, CRC(759ef5cb) SHA1(27ac2d12c6fb358b3d631c017c7b693e5ad95fd7))
	ROM_LOAD("ax2405m01.ic15", 0x5000000, 0x1000000, CRC(940d77f1) SHA1(eefdfcb92873032dc7d9ff9310bf5ed715c8bf4f))
	ROM_LOAD("ax2406m01.ic16", 0x6000000, 0x1000000, CRC(cbcf2c5d) SHA1(61362fabcbb3bfc01c996748a7ca65f8a0e02f2f))

ROM_END

ROM_START(xtrmhnt2)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("610-0752.u3", 0x0000000, 0x1000000, CRC(bab6182e) SHA1(4d25256c81941316887cbb4524a203922f5b7104))
	ROM_LOAD("610-0752.u1", 0x1000000, 0x1000000, CRC(3086bc47) SHA1(eb7b04db90d296985528f0cfdd4545f184c40b64))
	ROM_LOAD("610-0752.u4", 0x2000000, 0x1000000, CRC(9787f145) SHA1(8445ede0477f70fbdc113810b80356945ce498d2))
	ROM_LOAD("610-0752.u2", 0x3000000, 0x1000000, CRC(d3a88b31) SHA1(ccf14367e4e7efbc2cc835f3b001fd6d64302a5e))
	ROM_LOAD("610-0752.u15", 0x4000000, 0x1000000, CRC(864a6342) SHA1(fb97532d5dd00f8520fdaf68dfcd1ea627bdf90a))
	ROM_LOAD("610-0752.u17", 0x5000000, 0x1000000, CRC(a79fb1fa) SHA1(f75c5b574fd79677b926c595b369e95605a3c848))
	ROM_LOAD("610-0752.u14", 0x6000000, 0x1000000, CRC(ce83bcc7) SHA1(e2d324a5a7eacbec7b0df9a4b9e276521bb9ab80))
	ROM_LOAD("610-0752.u16", 0x7000000, 0x1000000, CRC(8ac71c76) SHA1(080e41e633bf082fc536781541c6031d1ac81939))

	ROM_REGION(0x1400000, REGION_USER3, 0) // network board
	ROM_LOAD("fpr-24330a.ic2", 0x000000, 0x400000, CRC(8d89877e) SHA1(6caafc49114eb0358e217bc2d1a3ab58a93c8d19))
	ROM_LOAD("flash128.ic4s", 0x400000, 0x1000000, CRC(866ed675) SHA1(2c4c06935b7ab1876e640cede51713b841833567))
ROM_END

// Sammy AM3AHC-01 type board
// Build:Jan 24 2005 14:12:29
ROM_START(anmlbskt)
	AW_BIOS

	ROM_REGION(0x4000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("vm2001f01.u3", 0x0000000, 0x800000, CRC(4fb33380) SHA1(9070990515544e6e9a1d24b1e0597cdea926a4c9))
	// U1 Populated, Empty
	ROM_LOAD("vm2001f01.u4", 0x1000000, 0x800000, CRC(7cb2e7c3) SHA1(8b4e46cf19fbc1d613af75c52faebefb2776280b))
	ROM_LOAD("vm2001f01.u2", 0x1800000, 0x800000, CRC(386070a1) SHA1(bf46980ea822b4cfe67c622f0104bf793031f4ad))
	ROM_LOAD("vm2001f01.u15", 0x2000000, 0x800000, CRC(2bb1be28) SHA1(fda7967d6c0341a608c52087ae3d461554760435)) // data doesn't belong to this game, possibly a left-over from another game
	// U17 Populated, Empty
	// U14 Populated, Empty
	// U16 Populated, Empty

ROM_END

// no case, Sega 171-8355A type board, stickers: VM20-6101-1 V20T0069
// Build:Jan 19 2005 13:09:07
ROM_START(anmlbskta)
	AW_BIOS

	ROM_REGION(0x4000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("u3", 0x0000000, 0x1000000, CRC(cd082af3) SHA1(d0bcce79fc9bdce04ebfe57fe8b5f7c59ef5fdf3))
	ROM_LOAD("u1", 0x1000000, 0x1000000, CRC(4a2a01d3) SHA1(20d98b137efec539451c0573b2928c3a92be5743)) // identical to parent set U4+U2
	ROM_LOAD("u4", 0x2000000, 0x1000000, CRC(646e9773) SHA1(dd081a9a42edca956f96124545772d4687ca2113)) // data not belongs to this game, more looks like random trash
	ROM_LOAD("u2", 0x3000000, 0x1000000, CRC(b9162d97) SHA1(7f561617fa0538da554ad6f6c4d6a20e739491dc)) // data not belongs to this game, more looks like random trash
	// U14-U17 not populated

ROM_END

// game have 2 sets of graphics switched via "LOCATION" setting: SC (Shopping Center) kids oriented, and NORMAL
// since this version SC by default, possible it is special SC ver and there also was earlier regular game version
// no case, Sega 171-8355A type board, stickers: VM20-6101-1 V20T0004
ROM_START(blokpong)
	AW_BIOS

	ROM_REGION(0x4000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("u3", 0x0000000, 0x1000000, CRC(debaf8bd) SHA1(8f007e48828697ff7371998f04b2fdd84329fa22))
	ROM_LOAD("u1", 0x1000000, 0x1000000, CRC(ca097a3f) SHA1(280fc0c9c36fc988b2ab57c229bbec760d09d5eb))
	ROM_LOAD("u4", 0x2000000, 0x1000000, CRC(d235dd29) SHA1(bdd2318a7975fd985b4731700e290a4d0d9cde74)) // 1st half is game data, 2nd half is garbage
	//ROM_LOAD( "u2",  0x3000000, 0x1000000, CRC(b9162d97) SHA1(7f561617fa0538da554ad6f6c4d6a20e739491dc) ) // garbage data not used by this game, match anmlbskta U2
	// U14-U17 not populated

ROM_END

ROM_START(dolphin)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax0401p01.ic18", 0x0000000, 0x0800000, CRC(195d6328) SHA1(cf3b5699f81235919dd3b1974d2ecb0376cb4552))
	ROM_LOAD("ax0401m01.ic11", 0x1000000, 0x1000000, CRC(5e5dca57) SHA1(e0623c84f66cada37d4c9399a7a8fc6866933144))
	ROM_LOAD("ax0402m01.ic12", 0x2000000, 0x1000000, CRC(77dd4771) SHA1(dcd23b8ddc82eab2f325266ffd7ed3fbc1bcdf71))
	ROM_LOAD("ax0403m01.ic13", 0x3000000, 0x1000000, CRC(911d0674) SHA1(eec35badcfbfe412b7104a86c2111f5a1b5fb5cd))
	ROM_LOAD("ax0404m01.ic14", 0x4000000, 0x1000000, CRC(f82a4ca3) SHA1(da686d86e176a9f24874d2916b1932f03a99a52d))
	ROM_LOAD("ax0405m01.ic15", 0x5000000, 0x1000000, CRC(b88298d7) SHA1(490c3ec471018895b7268ee33498dddaccbbfd5a))

ROM_END

ROM_START(demofist)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax0601p01.ic18", 0x0000000, 0x0800000, CRC(0efb38ad) SHA1(9400e37efe3e936474d74400ebdf28ad0869b67b))
	ROM_LOAD("ax0601m01.ic11", 0x1000000, 0x1000000, CRC(12fda2c7) SHA1(3afbac221ffe249386e4cb50b4edd013d9a40062))
	ROM_LOAD("ax0602m01.ic12", 0x2000000, 0x1000000, CRC(aea61fdf) SHA1(0a088848bbf7a47df8b44b69bf72ed0d4a1088f8))
	ROM_LOAD("ax0603m01.ic13", 0x3000000, 0x1000000, CRC(d5879d35) SHA1(977cd3b373c6f94eb21ffb24ff564971d3d633e5))
	ROM_LOAD("ax0604m01.ic14", 0x4000000, 0x1000000, CRC(a7b09048) SHA1(229fa2332b58fec2a712c3ebd672662f35a9485a))
	ROM_LOAD("ax0605m01.ic15", 0x5000000, 0x1000000, CRC(18d8437e) SHA1(fe2e189e40a89141335e754268d29d46e3eb3bb8))
	ROM_LOAD("ax0606m01.ic16", 0x6000000, 0x1000000, CRC(42c81617) SHA1(1cc686af5e3fc56143836e3dcc0067893f82fcf9))
	ROM_LOAD("ax0607m01.ic17", 0x7000000, 0x1000000, CRC(96e5aa84) SHA1(e9841f550f2ef409d97004542bcadabb6b9e84af))

ROM_END

// (C)Dimps Wed Mar 10 19:08:51 2004 TANAKA (build 0028)
ROM_START(rumblef)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax1801p01.ic18", 0x0000000, 0x0800000, CRC(2f7fb163) SHA1(bf819d798d9a3a7bc754e111a3f53b9db6d6042a))
	ROM_LOAD("ax1801m01.ic11", 0x1000000, 0x1000000, CRC(c38aa61c) SHA1(e2f688a0aa8b0119f5fd3d53c8904e035d43a4b1))
	ROM_LOAD("ax1802m01.ic12", 0x2000000, 0x1000000, CRC(72e0ebc8) SHA1(e85300a405ea14c4c9d857eb9685c93faaca1d56))
	ROM_LOAD("ax1803m01.ic13", 0x3000000, 0x1000000, CRC(d0f59d98) SHA1(b854796087e9f76a13a21da8249f7224e451e129))
	ROM_LOAD("ax1804m01.ic14", 0x4000000, 0x1000000, CRC(15595cba) SHA1(8dd06d1f986cd21a58d20b662b11ed7ba8a6ff7a))
	ROM_LOAD("ax1805m01.ic15", 0x5000000, 0x1000000, CRC(3d3f8e0d) SHA1(364a0bda890722b9fb72171f96c742b8f3fef23e))
	ROM_LOAD("ax1806m01.ic16", 0x6000000, 0x1000000, CRC(ac2751bb) SHA1(5070fa12bf109ab87e8f7ea46ac4ae78a73105da))
	ROM_LOAD("ax1807m01.ic17", 0x7000000, 0x1000000, CRC(3b2fbdb0) SHA1(f9f7e06785d3a07282247aaedd9999aa7c2670b9))

ROM_END

// Prototype, (C)Dimps Fri Feb 20 11:00:43 2004 TANAKA (build 0028)
ROM_START(rumblefp)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ic12", 0x00000000, 0x00800000, CRC(79866072) SHA1(aa9decd8878ab5a21fe72afb96ee841e94ee07b5))
	ROM_LOAD("ic13", 0x00800000, 0x00800000, CRC(5630bc83) SHA1(46848b58a55c180d9a92df6914a1a8b9af35cc57))
	ROM_LOAD("ic14", 0x01000000, 0x00800000, CRC(bcd49846) SHA1(d8ab1253a2904ec4f7126880a55c780986cefd66))
	ROM_LOAD("ic15", 0x01800000, 0x00800000, CRC(61257cfb) SHA1(bbb8cdd265a55a9d4c9b133b68aa0434de9e0f5b))
	ROM_LOAD("ic16", 0x02000000, 0x00800000, CRC(c2eb7c61) SHA1(6284ff0fb670011ca9b6ade5acb33211b60cbe43))
	ROM_LOAD("ic17", 0x02800000, 0x00800000, CRC(dcf673d3) SHA1(0abb2087bd35221cd5ec5f4d6b2f03a2234b5634))
	ROM_LOAD("ic18", 0x03000000, 0x00800000, CRC(72c066bb) SHA1(a9d457b17d9dd79f54b71bdab24096ec3fbd00ea))
	ROM_LOAD("ic19", 0x03800000, 0x00800000, CRC(b20bf301) SHA1(3f5754b11f4b621703a21ddbf4762d6ada9f3ca3))
	ROM_LOAD("ic20", 0x04000000, 0x00800000, CRC(d27e7393) SHA1(62b9a880550067829f26ee120fad330257d349ff))
	ROM_LOAD("ic21", 0x04800000, 0x00800000, CRC(c2da1ecf) SHA1(26d14843c256eaf7196e59463adb6581a25e9cca))
	ROM_LOAD("ic22", 0x05000000, 0x00800000, CRC(730e0e1c) SHA1(469a2b34c492408aa70b60c1293481d218b76086))
	ROM_LOAD("ic23", 0x05800000, 0x00800000, CRC(d93afcac) SHA1(69e2d873e5a384d1e14ef47d6f6a3cbcbe782eec))
	ROM_LOAD("ic24", 0x06000000, 0x00800000, CRC(262d97b9) SHA1(1ae41ebea41035d21e174a03532dbaff9fe1ece2))
	ROM_LOAD("ic25", 0x06800000, 0x00800000, CRC(e45cf169) SHA1(3b080d6306262db36c6857e11b8ec506fa20f0f5))
	ROM_LOAD("ic26", 0x07000000, 0x00800000, CRC(6421720d) SHA1(6eaeb93d462542c3cf3e815d5fb309c337a8673b))
	// IC27 populated, empty

ROM_END

// Build:Jun 25 2005 17:00:38
ROM_START(ngbc)
	AW_BIOS

	ROM_REGION(0x14000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ax3301en_p01.fmem1", 0x00000000, 0x0800000, CRC(f7e24e67) SHA1(8eef26d44b294faa509304b1b04f4d801337bc99))
	ROM_LOAD("ax3301m01.mrom1", 0x02000000, 0x2000000, CRC(e6013de9) SHA1(ccbc7c2e76153348646d75938d5c008dc80df17d))
	ROM_LOAD("ax3302m01.mrom2", 0x04000000, 0x2000000, CRC(f7cfef6c) SHA1(c9e6231499a9c9c8650d9e61f34ff1fcce8d442c))
	ROM_LOAD("ax3303m01.mrom3", 0x06000000, 0x2000000, CRC(0cdf8647) SHA1(0423f96842bef2c2ff454318dc6960b5052c0551))
	ROM_LOAD("ax3304m01.mrom4", 0x0a000000, 0x2000000, CRC(2f031db0) SHA1(3214735f04fadf160137f0585bfc1a27eeecfac6))
	ROM_LOAD("ax3305m01.mrom5", 0x0c000000, 0x2000000, CRC(f6668aaa) SHA1(6a78f8f0c7d7a71854ff87329290d38970cfb476))
	ROM_LOAD("ax3306m01.mrom6", 0x0e000000, 0x2000000, CRC(5cf32fbd) SHA1(b6ae0abe5791b3d6f8db07b8c8ca22219a153801))
	ROM_LOAD("ax3307m01.mrom7", 0x12000000, 0x2000000, CRC(26d9da53) SHA1(0015b4be670005a451274de68279b4302fc42a97))

ROM_END

// same as above EN-dump, but CustomerID not FF-filled
// Build:Jun 25 2005 17:00:38
ROM_START(ngbcj)
	AW_BIOS

	ROM_REGION(0x14000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ax3301p01.fmem1", 0x00000000, 0x0800000, CRC(6dd78275) SHA1(72d4cab58dbcebd666db21aeef190378ef447580))
	ROM_LOAD("ax3301m01.mrom1", 0x02000000, 0x2000000, CRC(e6013de9) SHA1(ccbc7c2e76153348646d75938d5c008dc80df17d))
	ROM_LOAD("ax3302m01.mrom2", 0x04000000, 0x2000000, CRC(f7cfef6c) SHA1(c9e6231499a9c9c8650d9e61f34ff1fcce8d442c))
	ROM_LOAD("ax3303m01.mrom3", 0x06000000, 0x2000000, CRC(0cdf8647) SHA1(0423f96842bef2c2ff454318dc6960b5052c0551))
	ROM_LOAD("ax3304m01.mrom4", 0x0a000000, 0x2000000, CRC(2f031db0) SHA1(3214735f04fadf160137f0585bfc1a27eeecfac6))
	ROM_LOAD("ax3305m01.mrom5", 0x0c000000, 0x2000000, CRC(f6668aaa) SHA1(6a78f8f0c7d7a71854ff87329290d38970cfb476))
	ROM_LOAD("ax3306m01.mrom6", 0x0e000000, 0x2000000, CRC(5cf32fbd) SHA1(b6ae0abe5791b3d6f8db07b8c8ca22219a153801))
	ROM_LOAD("ax3307m01.mrom7", 0x12000000, 0x2000000, CRC(26d9da53) SHA1(0015b4be670005a451274de68279b4302fc42a97))

ROM_END

// Build:Jul 09 2004 15:05:53
ROM_START(kofnw)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax2201en_p01.ic18", 0x0000000, 0x0800000, CRC(27aab918) SHA1(41c5ddd8bd4c91481750606ab44aa115b5fe01d0))
	ROM_LOAD("ax2201m01.ic11", 0x1000000, 0x1000000, CRC(22ea665b) SHA1(292c92c9ae43eea2d1c27cedfb89c3956b8dea32))
	ROM_LOAD("ax2202m01.ic12", 0x2000000, 0x1000000, CRC(7fad1bea) SHA1(89f3f88af48973a4685955d86ef97a1487b8e7a8))
	ROM_LOAD("ax2203m01.ic13", 0x3000000, 0x1000000, CRC(78986ca4) SHA1(5a6c8c12955573f33361d2c6f20f85de35ac7bae))
	ROM_LOAD("ax2204m01.ic14", 0x4000000, 0x1000000, CRC(6ffbeb04) SHA1(975062cf364589dbdd5c5cb5ca945f76d87fc120))
	ROM_LOAD("ax2205m01.ic15", 0x5000000, 0x1000000, CRC(2851b791) SHA1(566ef95ea066b7bf548986085670242be217befc))
	ROM_LOAD("ax2206m01.ic16", 0x6000000, 0x1000000, CRC(e53eb965) SHA1(f50cd53a5859f081d8a278d24a519c9d9b49ab96))

ROM_END

// Build:Sep 10 2004 12:05:34
ROM_START(kofnwj)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax2201jp_p01.ic18", 0x0000000, 0x0800000, CRC(ecc4a5c7) SHA1(97c2ef2be95b39bc978474a8243740df50255a8b))

	/* these are taken from the above set, game *seems* to work fine with these ... */
	ROM_LOAD("ax2201m01.ic11", 0x1000000, 0x1000000, CRC(22ea665b) SHA1(292c92c9ae43eea2d1c27cedfb89c3956b8dea32))
	ROM_LOAD("ax2202m01.ic12", 0x2000000, 0x1000000, CRC(7fad1bea) SHA1(89f3f88af48973a4685955d86ef97a1487b8e7a8))
	ROM_LOAD("ax2203m01.ic13", 0x3000000, 0x1000000, CRC(78986ca4) SHA1(5a6c8c12955573f33361d2c6f20f85de35ac7bae))
	ROM_LOAD("ax2204m01.ic14", 0x4000000, 0x1000000, CRC(6ffbeb04) SHA1(975062cf364589dbdd5c5cb5ca945f76d87fc120))
	ROM_LOAD("ax2205m01.ic15", 0x5000000, 0x1000000, CRC(2851b791) SHA1(566ef95ea066b7bf548986085670242be217befc))
	ROM_LOAD("ax2206m01.ic16", 0x6000000, 0x1000000, CRC(e53eb965) SHA1(f50cd53a5859f081d8a278d24a519c9d9b49ab96))

ROM_END

ROM_START(kov7sprt)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax1301p01.ic18", 0x0000000, 0x0800000, CRC(6833a334) SHA1(646aaa578e09ad23bc9c7f4fbdfb3c1486916fd3))
	ROM_LOAD("ax1301m01.ic11", 0x1000000, 0x1000000, CRC(58ae7ca1) SHA1(e91975697b797ea05488ace649cbb9964b4cd500))
	ROM_LOAD("ax1301m02.ic12", 0x2000000, 0x1000000, CRC(871ea03f) SHA1(6806910832ca271a9240aca8e91279556e5b0cb7))
	ROM_LOAD("ax1301m03.ic13", 0x3000000, 0x1000000, CRC(abc328bc) SHA1(d9271d4e5abe76d31de0f60a5c106260338d42e9))
	ROM_LOAD("ax1301m04.ic14", 0x4000000, 0x1000000, CRC(25a176d1) SHA1(6d815bf6acb645fead060733660e24fb0d44282d))
	ROM_LOAD("ax1301m05.ic15", 0x5000000, 0x1000000, CRC(e6573a93) SHA1(0666e52d0088263f28938e4c8aae201e604ec1f2))
	ROM_LOAD("ax1301m06.ic16", 0x6000000, 0x1000000, CRC(cb8cacb4) SHA1(5d008e8a934451b9bfa33fedfd492c86d9226ef5))
	ROM_LOAD("ax1301m07.ic17", 0x7000000, 0x1000000, CRC(0ca92213) SHA1(115c50fa55e6de3439de23e74621695510c6a7ba))

ROM_END

ROM_START(ggisuka)
	AW_BIOS

	ROM_REGION(0x9000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax1201p01.ic18", 0x0000000, 0x0800000, CRC(0a78d52c) SHA1(e9006dc43cd11d5ba49a092a1dff31dc10700c28))
	ROM_LOAD("ax1201m01.ic10", 0x0800000, 0x1000000, CRC(df96ce30) SHA1(25a9f743b1c2b11896d0c7a2dc1c198fc977aaca)) // 2x mirrored 8MB data, TODO: check if IC10 mask ROM not 16MB but 8MB
	ROM_LOAD("ax1202m01.ic11", 0x1000000, 0x1000000, CRC(dfc6fd67) SHA1(f9d35b18a03d22f70feda42d314b0f9dd54eea55))
	ROM_LOAD("ax1203m01.ic12", 0x2000000, 0x1000000, CRC(bf623df9) SHA1(8b9a8e8100ff6d2ce9a982ab8eb1d542f1c7af03))
	ROM_LOAD("ax1204m01.ic13", 0x3000000, 0x1000000, CRC(c80c3930) SHA1(5c39fde36e2ebbfe72967d7d0202eb454a8d3bbe))
	ROM_LOAD("ax1205m01.ic14", 0x4000000, 0x1000000, CRC(e99a269d) SHA1(a52148b82b0338b8bad8b52985302eaf81a4cfde))
	ROM_LOAD("ax1206m01.ic15", 0x5000000, 0x1000000, CRC(807ab795) SHA1(17c86b1a56333c05b68ff84f83e964d013c1819c))
	ROM_LOAD("ax1207m01.ic16", 0x6000000, 0x1000000, CRC(6636d1b8) SHA1(9bd8fc114557f6fbe772f85eeb246f7336d4255e))
	ROM_LOAD("ax1208m01.ic17", 0x7000000, 0x1000000, CRC(38bda476) SHA1(0234a6f5fbaf5e958b3ba0db311dff157f80addc))

/*
  Sammy AM3AHT/AWMPSYSTEM
    4-cabinet splitter device, likely was used in GG Isuka, and maybe in 2-player AW-NET games too.

  Case contains 3x PCB stack:
    AM3AHT-01:
      Renesas 12363VTE33 H8S/2363 MCU
      ROM
      HM62V8512CLFP-5 512K x8bit SRAM
      33MHz OSC
      LEDs 4x
      DIPSW 4x
    AM3AHW-01: 1-to-4 Video-splitter
      DSUB connectors 4x
    AM3AHU-01:
      Card reader connectors 4x
*/
	ROM_REGION(0x80000, REGION_USER3, 0)
	// AM3AHT AWMPSYSTEM
	// WA0101E03
	// U1 SUM:A17C Sammy
	ROM_LOAD("am3aht.u1", 0, 0x80000, CRC(c4a21dbf) SHA1(3200fdf209f8a6c8c9acdb60a2bc1d70af28fc5b)) // H8S/2363 code
ROM_END

ROM_START(maxspeed)
	AW_BIOS

	ROM_REGION(0x9000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax0501p01.ic18", 0x0000000, 0x0800000, CRC(e1651867) SHA1(49caf82f4b111da312b14bb0a9c31e3732b4b24e))
	ROM_LOAD("ax0501m01.ic11", 0x1000000, 0x1000000, CRC(4a847a59) SHA1(7808bcd357b85861082b426dbe34a20ae7016f6a))
	ROM_LOAD("ax0502m01.ic12", 0x2000000, 0x1000000, CRC(2580237f) SHA1(2e92c940f95edae33d6a7e8a071544a9083a0fd6))
	ROM_LOAD("ax0503m01.ic13", 0x3000000, 0x1000000, CRC(e5a3766b) SHA1(1fe6e072adad27ac43c0bff04e3c448678aabc18))
	ROM_LOAD("ax0504m01.ic14", 0x4000000, 0x1000000, CRC(7955b55a) SHA1(927f58d6961e702c2a8afce79bac5e5cff3dfed6))
	ROM_LOAD("ax0505m01.ic15", 0x5000000, 0x1000000, CRC(e8ccc660) SHA1(a5f414f200a0d41e958430d0fc2d4e1fda1cc67c))

ROM_END

ROM_START(vfurlong)
	AW_BIOS

	ROM_REGION(0x9000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax2001p01.ic18", 0x0000000, 0x0800000, CRC(17ea9aa9) SHA1(c68500e9b3407a9d4b20f2678718ce475f179f7d))
	ROM_LOAD("ax2001p01_alt.ic18", 0x0000000, 0x0800000, CRC(845399dd) SHA1(21565b13292cead2b532861d2998e381df2672d5)) // same as above except for Customer ID, included for reference
	ROM_LOAD("ax2001m01.ic11", 0x1000000, 0x1000000, CRC(64460b24) SHA1(044857d6593897d303622e005a63ca7b3acd7453))
	ROM_LOAD("ax2002m01.ic12", 0x2000000, 0x1000000, CRC(d4da357f) SHA1(c462cddec9a369a1a5595676de76499d56683ea9))
	ROM_LOAD("ax2003m01.ic13", 0x3000000, 0x1000000, CRC(aa1e1246) SHA1(788cc9c070f82aeff1704361e3c72116fd5c4c9d))
	ROM_LOAD("ax2004m01.ic14", 0x4000000, 0x1000000, CRC(4d555d7c) SHA1(a5eccc920bdb7ad9cf57c0e1ef6a905c6b9eee45))
	ROM_LOAD("ax2005m01.ic15", 0x5000000, 0x1000000, CRC(785208e2) SHA1(6ba5bd3901c5b1d71abcc8d833a011bd4abae6b6))
	ROM_LOAD("ax2006m01.ic16", 0x6000000, 0x1000000, CRC(8134ec55) SHA1(843e473d4f99237ded641cce9515b7802cfe3742))
	ROM_LOAD("ax2007m01.ic17", 0x7000000, 0x1000000, CRC(d0557e8a) SHA1(df8057597eb690bd18c5d26736f5d4f86e3b1225))

ROM_END

ROM_START(salmankt)
	AW_BIOS

	ROM_REGION(0x9000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax1401p01.ic18", 0x0000000, 0x0800000, CRC(28d779e0) SHA1(dab785a595de5f474c18c713e672949176a5b1b5))
	ROM_LOAD("ax1401m01.ic11", 0x1000000, 0x1000000, CRC(fd7af845) SHA1(0c8f5a91662e46d5c187a0758af95082183cdf69))
	ROM_LOAD("ax1402m01.ic12", 0x2000000, 0x1000000, CRC(f6006f85) SHA1(9275603673c663f73b977d0d14ed1d2a7002c627))
	ROM_LOAD("ax1403m01.ic13", 0x3000000, 0x1000000, CRC(074f7c4b) SHA1(4955e4f333d15d5d9cc69bb9658f29a37e912012))
	ROM_LOAD("ax1404m01.ic14", 0x4000000, 0x1000000, CRC(af4e3829) SHA1(18d9e8a8d8e930ad697b686a98f31ea175f5fd4a))
	ROM_LOAD("ax1405m01.ic15", 0x5000000, 0x1000000, CRC(b548446f) SHA1(8b4661e601e36c067dff2530aff4f7ea76e1c21e))
	ROM_LOAD("ax1406m01.ic16", 0x6000000, 0x1000000, CRC(437673e6) SHA1(66f7e5f246ebbb1bdbf074da41ec16bf32720a82))
	ROM_LOAD("ax1407m01.ic17", 0x7000000, 0x1000000, CRC(6b6acc0a) SHA1(a8c692c875271a0806460caa79c67fd756231273))

ROM_END

ROM_START(ftspeed)
	AW_BIOS

	ROM_REGION(0x9000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax1701p01.ic18", 0x0000000, 0x0800000, CRC(480cade7) SHA1(487d4b27d7e5196d8321c5a80175ec7b1b32c1e8))
	ROM_LOAD("ax1701m01.ic11", 0x1000000, 0x1000000, CRC(7dcdc784) SHA1(5eeef9a760a0b090ed5aad8b7bdee2baa69a088b))
	ROM_LOAD("ax1702m01.ic12", 0x2000000, 0x1000000, CRC(06c9bf85) SHA1(636262dca7140397436646754fb204b97aa08ce9))
	ROM_LOAD("ax1703m01.ic13", 0x3000000, 0x1000000, CRC(8f8e0224) SHA1(2a9a17ed726913c00bf1c6a94bdd4fb32e800868))
	ROM_LOAD("ax1704m01.ic14", 0x4000000, 0x1000000, CRC(fbb4bb16) SHA1(b582680a880166c5bbdd2ad77b7903fedf9b01ad))
	ROM_LOAD("ax1705m01.ic15", 0x5000000, 0x1000000, CRC(996f68e1) SHA1(3fa505c641127d9027bfc7ec0ab16905344a4e2c))
	ROM_LOAD("ax1706m01.ic16", 0x6000000, 0x1000000, CRC(804b2eb2) SHA1(fcca02a5a8c09eb16548255115fb105c9c49c4e0))

ROM_END

// contents of cartridges labeled as JP and EN is the same
// Build:Aug 07 2005 18:11:25
ROM_START(kofxi)
	AW_BIOS

	ROM_REGION(0x14000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ax3201p01.fmem1", 0x00000000, 0x0800000, CRC(6dbdd71b) SHA1(cce3897b104f5d923d8136485fc80eb9717ff4b5))
	ROM_LOAD("ax3201m01.mrom1", 0x02000000, 0x2000000, CRC(7f9d6af9) SHA1(001064ad1b8c3408efe799dc766c2728dc6512a9))
	ROM_LOAD("ax3202m01.mrom2", 0x04000000, 0x2000000, CRC(1ae40afa) SHA1(9ee7957c86cc3a71e6971ddcd906a82c5b1e16f1))
	ROM_LOAD("ax3203m01.mrom3", 0x06000000, 0x2000000, CRC(8c5e3bfd) SHA1(b5443e2a1b88642cc57c5287a3122376c2d48de9))
	ROM_LOAD("ax3204m01.mrom4", 0x0a000000, 0x2000000, CRC(ba97f80c) SHA1(36f672fe833e13f0bab036b02c39123066327e20))
	ROM_LOAD("ax3205m01.mrom5", 0x0c000000, 0x2000000, CRC(3c747067) SHA1(54b7ff73d618e2e4e40c125c6cfe99016e69ad1a))
	ROM_LOAD("ax3206m01.mrom6", 0x0e000000, 0x2000000, CRC(cb81e5f5) SHA1(07faee02a58ac9c600ab3cdd525d22c16b35222d))
	ROM_LOAD("ax3207m01.mrom7", 0x12000000, 0x2000000, CRC(164f6329) SHA1(a72c8cbe4ac7b98edda3d4434f6c81a370b8c39b))

ROM_END

ROM_START(dirtypig)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("695-0014.u3", 0x0000000, 0x1000000, CRC(9fdd7d07) SHA1(56d580dda116823ea5dc5e1bd5154463a476866a))
	ROM_LOAD("695-0014.u1", 0x1000000, 0x1000000, CRC(a91d2fcb) SHA1(8414386c09ba36ea581c8161f6cf2a13cc5ae516))
	ROM_LOAD("695-0014.u4", 0x2000000, 0x1000000, CRC(3342f237) SHA1(e617b0e1f8d8da9783c58ab98eb91de2363ec36f))
	ROM_LOAD("695-0014.u2", 0x3000000, 0x1000000, CRC(4d82152f) SHA1(a448983d4e81eb6485b62f23a6c99d1112a20c21))
	ROM_LOAD("695-0014.u15", 0x4000000, 0x1000000, CRC(d239a549) SHA1(71f3c1c2ae2a9b6f09f30e7be3bb11ba111276ae))
	ROM_LOAD("695-0014.u17", 0x5000000, 0x1000000, CRC(16bb5992) SHA1(18772587272aba1d50a48d384f472276c3b48d96))
	ROM_LOAD("695-0014.u14", 0x6000000, 0x1000000, CRC(55470242) SHA1(789036189ae5488a9da565774bdf91b49cd8264e))
	ROM_LOAD("695-0014.u16", 0x7000000, 0x1000000, CRC(730180a4) SHA1(017b82e2d2744695e3e521d35a8511ecc1c8ab43))

ROM_END

// Ver 2005/12/16
// Build:Jan 13 2006 00:49:12
ROM_START(mslug6)
	AW_BIOS

	ROM_REGION(0xc000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ax3001p01.fmem1", 0x0000000, 0x0800000, CRC(af67dbce) SHA1(5aba108caf3e4ced6994bc26e752d4e225c231e8))
	ROM_LOAD("ax3001m01.mrom1", 0x2000000, 0x2000000, CRC(e56417ee) SHA1(27692ad5c1093aff0973d2aafd01a5e30c7bfbbe))
	ROM_LOAD("ax3002m01.mrom2", 0x4000000, 0x2000000, CRC(1be3bbc1) SHA1(d75ce5c855c9c4eeacdbf84d440c73a94de060fe))
	ROM_LOAD("ax3003m01.mrom3", 0x6000000, 0x2000000, CRC(4fe37370) SHA1(85d51db94c3e34265e37b636d6545ed2801ba5a6))
	ROM_LOAD("ax3004m01.mrom4", 0xa000000, 0x2000000, CRC(2f4c4c6f) SHA1(5815c28fdaf0429003986e725c0015fe4c08721f))

ROM_END

// Build:Aug 05 2005 16:43:48
ROM_START(samsptk)
	AW_BIOS

	ROM_REGION(0x14000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ax2901p01.fmem1", 0x00000000, 0x0800000, CRC(58e0030b) SHA1(ed8a66833beeb56d83770123eff28df0f25221d1))
	ROM_LOAD("ax2901m01.mrom1", 0x02000000, 0x2000000, CRC(dbbbd90d) SHA1(102ee0b249a3e0ca2f659b6c515816c522ad78d0))
	ROM_LOAD("ax2902m01.mrom2", 0x04000000, 0x2000000, CRC(a3bd7890) SHA1(9b8d934d6ebc3ef688cd8a6de47657a0663fea10))
	ROM_LOAD("ax2903m01.mrom3", 0x06000000, 0x2000000, CRC(56f50fdd) SHA1(8a5a4a99108c0279056998046c7b332e80121dee))
	ROM_LOAD("ax2904m01.mrom4", 0x0a000000, 0x2000000, CRC(8a3ae175) SHA1(966f527a92e24c8eb770344697f2edf6140cf971))
	ROM_LOAD("ax2905m01.mrom5", 0x0c000000, 0x2000000, CRC(429877ba) SHA1(88e1f3bc682b18d331e328ef8754065109cf9bda))
	ROM_LOAD("ax2906m01.mrom6", 0x0e000000, 0x2000000, CRC(cb95298d) SHA1(5fb5d5a0d6801df61101a1b23de0c14ff29ef654))
	ROM_LOAD("ax2907m01.mrom7", 0x12000000, 0x2000000, CRC(48015081) SHA1(3c0a0a6dc9ab7bf889579477699e612c3092f9bf))

ROM_END

ROM_START(ggx15)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax0801p01.ic18", 0x0000000, 0x0800000, CRC(d920c6bb) SHA1(ab34bbef3c71396447bc5322d8e8786041fc832a))
	ROM_LOAD("ax0801m01.ic11", 0x1000000, 0x1000000, CRC(61879b2d) SHA1(9592fbd979cef9d8f465cd92d0f00b9c13ecf7ba))
	ROM_LOAD("ax0802m01.ic12", 0x2000000, 0x1000000, CRC(c0ff124d) SHA1(dd403d10de2f097fbaa6b93bc311e2b9e893828d))
	ROM_LOAD("ax0803m01.ic13", 0x3000000, 0x1000000, CRC(4400c89a) SHA1(4e13536c01103ecfbfc9e3e33746ceae7a91a520))
	ROM_LOAD("ax0804m01.ic14", 0x4000000, 0x1000000, CRC(70f58ab4) SHA1(cd2def19bbad945c87567f8d28f3a2a179a7f7f6))
	ROM_LOAD("ax0805m01.ic15", 0x5000000, 0x1000000, CRC(72740e45) SHA1(646eded89f10008c9176cd6772a8ac9d1bf4271a))
	ROM_LOAD("ax0806m01.ic16", 0x6000000, 0x1000000, CRC(3bf8ecba) SHA1(43e7fbf21d8ee60bab72ce558640730fd9c3e3b8))
	ROM_LOAD("ax0807m01.ic17", 0x7000000, 0x1000000, CRC(e397dd79) SHA1(5fec32dc19dd71ef0d451f8058186f998015723b))

ROM_END

// (C)Dimps Fri Mar 4 19:27:57 2005 NONAME (build 2319)
ROM_START(rumblef2)
	AW_BIOS

	ROM_REGION(0xe000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ax3401p01.fmem1", 0x0000000, 0x0800000, CRC(a33601cf) SHA1(2dd60a9c3a2517f2257ab69288fa95645de133fa))
	ROM_LOAD("ax3401m01.mrom1", 0x2000000, 0x2000000, CRC(60894d4c) SHA1(5b21af3c7c82d4d64bfd8498c26283111ada1298))
	ROM_LOAD("ax3402m01.mrom2", 0x4000000, 0x2000000, CRC(e4224cc9) SHA1(dcab06fcf48cda286f93d2b37f03a83abf3230cb))
	ROM_LOAD("ax3403m01.mrom3", 0x6000000, 0x2000000, CRC(081c0edb) SHA1(63a3f1b5f9d7ca4367868c492236406f23996cc3))
	ROM_LOAD("ax3404m01.mrom4", 0xa000000, 0x2000000, CRC(a426b443) SHA1(617aab42e432a80b0663281fb7faa6c14ef4f149))
	ROM_LOAD("ax3405m01.mrom5", 0xc000000, 0x2000000, CRC(4766ce56) SHA1(349b82013a75905ae5520b14a87702c9038a5def))

ROM_END

// Prototype ROM board
// (C)Dimps Tue Jan 11 14:32:45 2005 NONAME (build 0001)
ROM_START(rumblf2p)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ic12", 0x00000000, 0x00800000, CRC(1a0e74ab) SHA1(679787e5fcc0e197f97a00544c1f277d3695df80))
	ROM_LOAD("ic13", 0x00800000, 0x00800000, CRC(5630bc83) SHA1(46848b58a55c180d9a92df6914a1a8b9af35cc57))
	ROM_LOAD("ic14", 0x01000000, 0x00800000, CRC(7fcfc59c) SHA1(ca2b71fe6dd959d89a7e30363090d38032c3697a))
	ROM_LOAD("ic15", 0x01800000, 0x00800000, CRC(eee00692) SHA1(ee630a77c130e64435be544b13cd885ecc7bfeb4))
	ROM_LOAD("ic16", 0x02000000, 0x00800000, CRC(cd029db9) SHA1(d5d70dbb3822538afc67efa1e905c520b63cc978))
	ROM_LOAD("ic17", 0x02800000, 0x00800000, CRC(223a5b58) SHA1(ab540c994598f5cbe34ec8a62fa96181cd2be6e2))
	ROM_LOAD("ic18", 0x03000000, 0x00800000, CRC(5e2d2f67) SHA1(fe348e8e342d0d642a21cd24c57387384f20fa0e))
	ROM_LOAD("ic19", 0x03800000, 0x00800000, CRC(3cfb2adc) SHA1(d731674d80e924c250fe3519aef1392d38167aa3))
	ROM_LOAD("ic20", 0x04000000, 0x00800000, CRC(2c216a05) SHA1(0677146ecf5abe00368e205fd7da19234a997dd2))
	ROM_LOAD("ic21", 0x04800000, 0x00800000, CRC(79540865) SHA1(8ad7b789f25df5405949fef96d0db35ca8e424c3))
	ROM_LOAD("ic22", 0x05000000, 0x00800000, CRC(c91d95a0) SHA1(a50e4fffa3cf70459d9bb36f0155e768d4281f39))
	ROM_LOAD("ic23", 0x05800000, 0x00800000, CRC(5c39ca18) SHA1(6a29c4b1dd6b8eca5824687a1b501594a6676606))
	ROM_LOAD("ic24", 0x06000000, 0x00800000, CRC(858d2775) SHA1(34ca97f348a810c6f950840ef2390334011c6034))
	ROM_LOAD("ic25", 0x06800000, 0x00800000, CRC(975d35fb) SHA1(a4cf97a05cbeb830090426915067b3dd15224939))
	ROM_LOAD("ic26", 0x07000000, 0x00800000, CRC(ff9a2c4c) SHA1(81ac8fb41d7af605da0dcd92104cef0f045777bf))
	// IC27 populated, empty

ROM_END

ROM_START(claychal)
	AW_BIOS

	ROM_REGION(0x8000100, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("608-2161.u3", 0x0000000, 0x1000100, CRC(5bb65194) SHA1(5fa8c38e6aadf5d999e260da24b001c0c7805d48))
	ROM_LOAD("608-2161.u1", 0x1000000, 0x1000100, CRC(526fc1af) SHA1(dd8a37fa73a9ef193b6f4fb962345bdfc4854b5d))
	ROM_LOAD("608-2161.u4", 0x2000000, 0x1000100, CRC(55f4e762) SHA1(a11f7d69458e647dd2b8d86c98a54f309b1f1bbc))
	ROM_LOAD("608-2161.u2", 0x3000000, 0x1000100, CRC(c40dae68) SHA1(29ec47c76373eeaa686684f10907d551de7d9c59))
	ROM_LOAD("608-2161.u15", 0x4000000, 0x1000100, CRC(b82dcb0a) SHA1(36dc89a388ac0c7e0a0e72428c8149cbda12805a))
	ROM_LOAD("608-2161.u17", 0x5000000, 0x1000100, CRC(2f973eb4) SHA1(45409b5517cda119315f198892224889ac3a0f53))
	ROM_LOAD("608-2161.u14", 0x6000000, 0x1000100, CRC(2e7d966f) SHA1(3304fd0c5140a13f6fe2ea9aaa74d7885e1505e1))
	ROM_LOAD("608-2161.u16", 0x7000000, 0x1000100, CRC(14f8ca87) SHA1(778c048da9434ffda600e35ad5aca29e02cc98c0))

ROM_END

// Build:Feb 08 2009 22:35:34
ROM_START(basschalo)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("610-0811.u3", 0x00000000, 0x01000000, CRC(ef31abe7) SHA1(bf8a66da4ceead350c200626792af55b7f258db4))
	ROM_LOAD("610-0811.u1", 0x01000000, 0x01000000, CRC(44c3cf90) SHA1(620a55f8f971f86fd65a3e3e9f0784fed5ca891e))
	ROM_LOAD("vera.u4", 0x02000000, 0x01000000, CRC(bd1f13aa) SHA1(1ef9a7e684418baf8a61fef2610839fd72887d4c))
	ROM_LOAD("610-0811.u2", 0x03000000, 0x01000000, CRC(1c61ed69) SHA1(e5a53362ea3e285a05d69d0fb56e1f8625272c18))
	ROM_LOAD("610-0811.u15", 0x04000000, 0x01000000, CRC(e8f02238) SHA1(f762a0a93e80899f71af6d2e0126a3fe9586815a))
	ROM_LOAD("610-0811.u17", 0x05000000, 0x01000000, CRC(db799f5a) SHA1(f85f35388ffb4399382b676773314f9a651e38df))
	ROM_LOAD("610-0811.u14", 0x06000000, 0x01000000, CRC(f2769383) SHA1(c580577df9d140bb6ecce192efafb0284d22c32d))
	ROM_LOAD("vera.u16", 0x07000000, 0x01000000, CRC(3590072d) SHA1(3375a0334c35de1d7d8231d7cc27775451042f91))

ROM_END

// Version A
// Build:Jul 15 2009 16:27:40
ROM_START(basschal)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("vera.u3", 0x00000000, 0x01000000, CRC(8cbec9d7) SHA1(080f5edd817993946b1008ebe8ba489f818d3f99))
	ROM_LOAD("vera.u1", 0x01000000, 0x01000000, CRC(cfef27e5) SHA1(e0e27adc1b3635a310c50c6374d85572db608675))
	ROM_LOAD("vera.u4", 0x02000000, 0x01000000, CRC(bd1f13aa) SHA1(1ef9a7e684418baf8a61fef2610839fd72887d4c))
	ROM_LOAD("vera.u2", 0x03000000, 0x01000000, CRC(0a463c37) SHA1(630ad98d2f80fd458729bd56e8d665a88263da28))
	ROM_LOAD("vera.u15", 0x04000000, 0x01000000, CRC(e588afd1) SHA1(0ce3aeb2bcea66beaec2410d1df6857c4365aecf))
	ROM_LOAD("vera.u17", 0x05000000, 0x01000000, CRC(d78389a4) SHA1(50babfe3d58929a26a69dd4a4120fd87f507a95e))
	ROM_LOAD("vera.u14", 0x06000000, 0x01000000, CRC(35df044f) SHA1(eeac6c4062f697205558846d6ac262cb5c1b10cf))
	ROM_LOAD("vera.u16", 0x07000000, 0x01000000, CRC(3590072d) SHA1(3375a0334c35de1d7d8231d7cc27775451042f91))

ROM_END

// no case, Sega 171-8355A type board, stickers: VM20-6101-1 V20T0031
ROM_START(waidrive)
	AW_BIOS

	ROM_REGION(0x4000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("u3", 0x0000000, 0x1000000, CRC(7acfb499) SHA1(002a0a84dd7f55e1630e1ec2530d0760b0c12b4e))
	ROM_LOAD("u1", 0x1000000, 0x1000000, CRC(b3c1c3bb) SHA1(bda9b1e214a733cb1716ab130ecd986709ac136e))
	//ROM_LOAD( "u4",  0x2000000, 0x1000000, CRC(646e9773) SHA1(dd081a9a42edca956f96124545772d4687ca2113) ) // garbage data not used by this game, match anmlbskta U4
	//ROM_LOAD( "u2",  0x3000000, 0x1000000, CRC(b9162d97) SHA1(7f561617fa0538da554ad6f6c4d6a20e739491dc) ) // garbage data not used by this game, match anmlbskta U2
	// U14-U17 not populated

ROM_END

// Sammy AM3AHC-01 type board
// Miracle Stadium dump: AM3AHC-01 / WA01-7009-0, eight 29DL64DF-70PFTN flash devices
ROM_START(mirstad)
	AW_BIOS

	ROM_REGION(0x4000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("u3", 0x0000000, 0x0800000, CRC(c42d3ad7) SHA1(11b6801400cc9b64db4f5098c70f98051dadea08))
	// U1 populated, empty
	ROM_LOAD("u4", 0x1000000, 0x0800000, CRC(a158e741) SHA1(3f052f5ae5e3454fddd44e380caa747837806173))
	ROM_LOAD("u2", 0x1800000, 0x0800000, CRC(861dd84e) SHA1(c8cdef4f8edb48b4ad5792d3fb838a6ccbef6833))
	ROM_LOAD("u15", 0x2000000, 0x0800000, CRC(c8305ab3) SHA1(96a9651bf71b65c7c2d8ba9af3ba239ad8466dfb))
	// U17 populated, empty
	// U14 populated, empty
	// U16 populated, empty

ROM_END

// Prototype ROM board
// Build:May 23 2003 14:40:15
ROM_START(sushibar)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ic12", 0x00000000, 0x00800000, CRC(06a2ed58) SHA1(a807fa8c1c83cb8b18595c210479d5f1dd6be4ca))
	// IC 13 populated, empty
	ROM_LOAD("ic14", 0x01000000, 0x00800000, CRC(4860f944) SHA1(55c75630c33cba35512a1349650f28fd56757f9f))
	ROM_LOAD("ic15", 0x01800000, 0x00800000, CRC(7113506c) SHA1(0548d67b3a1c0b8f17fcafd4fe5c1e6b0e91b6e7))
	ROM_LOAD("ic16", 0x02000000, 0x00800000, CRC(77e8e39e) SHA1(1286010cdba5c3c0ad5cbe19718fd0f8e5f579db))
	ROM_LOAD("ic17", 0x02800000, 0x00800000, CRC(0eba54ea) SHA1(51842ec326a5ba65bd280e652e7d9b395a2586c6))
	ROM_LOAD("ic18", 0x03000000, 0x00800000, CRC(b9957c76) SHA1(6d72c7ac8e1e0cbed7eb01b66f71bedf46a833e1))
	// IC19 - IC27 populated, empty

ROM_END

// Prototype ROM board
ROM_START(prem11)
	AW_BIOS

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_LOAD("ic12", 0x00000000, 0x00800000, CRC(537f7c61) SHA1(2af2717eb13cddace0aaf0e47f50d31348a33b8f))
	// IC13 populated, empty
	ROM_LOAD("ic14", 0x01000000, 0x00800000, CRC(40c3df38) SHA1(f1ae7673f146b6a3f3d1480863a4ef276ea4465f))
	ROM_LOAD("ic15", 0x01800000, 0x00800000, CRC(789cfc1d) SHA1(d15570efe6fe57cb6d0adc5982e47cfe8f69203e))
	ROM_LOAD("ic16", 0x02000000, 0x00800000, CRC(c72f0497) SHA1(34a8f83a8d5f369ac1b03e090bb740497ee95ba4))
	ROM_LOAD("ic17", 0x02800000, 0x00800000, CRC(1c7a01ca) SHA1(a645311b92ebea3f11384cf41b8cf0d4a8f48c13))
	ROM_LOAD("ic18", 0x03000000, 0x00800000, CRC(2a74e5da) SHA1(b402a8cc903a1d5165931a5906bc18647ade95fe))
	ROM_LOAD("ic19", 0x03800000, 0x00800000, CRC(24a59e7d) SHA1(41bc8df3dd67d87dde0d1989c931e0dc338b0b5e))
	ROM_LOAD("ic20", 0x04000000, 0x00800000, CRC(3baae0e0) SHA1(32c9559b16d45d497fbb06e89cf2ce67741323b3))
	ROM_LOAD("ic21", 0x04800000, 0x00800000, CRC(824b16fe) SHA1(e0353e20d12d91d669a211d8a29f22a63bff9dd8))
	//ROM_LOAD( "ic22", 0x05000000, 0x00800000, CRC(b04384ff) SHA1(ab9b830260489a33949144e80fe4fcf679b891c9) ) // garbage unused data
	// IC23 populated, empty
	// IC24 populated, empty
	// IC25 populated, empty
	// IC26 populated, empty
	// IC27 populated, empty

ROM_END

BIOSB(2001, awbios, 0, awbios, atomiswave, atomiswave, awbios, ROT0, "Sammy", "Atomiswave BIOS", GAME_NOT_WORKING | GAME_IMPERFECT_SOUND)
GAMEB(2003, ggx15, awbios, awbios, atomiswave, atomiswave_b4, ggx15, ROT0, "Arc System Works / Sammy", "Guilty Gear X ver. 1.5", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // none
GAMEB(2003, sprtshot, awbios, awbios, atomiswave_gun, atomiswave_gun, sprtshot, ROT0, "Sammy USA", "Sports Shooting USA", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // May 02 2003 09:40:31
GAMEB(2003, prem11, awbios, awbios, atomiswave, atomiswave, prem11, ROT0, "Sammy / Dimps", "Premier Eleven (prototype)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // May 15 2003
GAMEB(2003, sushibar, awbios, awbios, atomiswave, atomiswave, sushibar, ROT0, "Sammy", "Sushi Bar / Toretore! Sushi", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // May 23 2003 14:40:15
GAMEB(2003, demofist, awbios, awbios, atomiswave, atomiswave_b3, demofist, ROT0, "Polygon Magic / Dimps", "Demolish Fist", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jun 02 2003 16:45:35
GAMEB(2003, maxspeed, awbios, awbios, atomiswave, atomiswave_wheel, maxspeed, ROT0, "SIMS / Sammy", "Maximum Speed", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jun 09 2003 10:20:37
GAMEB(2003, dolphin, awbios, awbios, atomiswave, atomiswave_b3, dolphin, ROT0, "Sammy", "Dolphin Blue", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jun 27 2003 09:00:03
GAMEB(2003, kov7sprt, awbios, awbios, atomiswave, atomiswave_b3, kov7sprt, ROT0, "IGS / Sammy", "Knights of Valour - The Seven Spirits", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Nov 24 2003 16:56:01
GAMEB(2004, ggisuka, awbios, awbios, atomiswave, atomiswave4, ggisuka, ROT0, "Arc System Works / Sammy", "Guilty Gear Isuka", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jan 14 2004 10:04:24
GAMEB(2004, rumblefp, rumblef, awbios, atomiswave, atomiswave_b5, rumblefp, ROT0, "Sammy / Dimps", "The Rumble Fish (prototype)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Feb 20 2004 09:15:34
GAMEB(2004, rangrmsn, awbios, awbios, atomiswave_gun, atomiswave_gun, rangrmsn, ROT0, "RIZ Inc./ Sammy", "Ranger Mission", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Mar 01 2004 19:08:15
GAMEB(2004, rumblef, awbios, awbios, atomiswave, atomiswave_b5, rumblef, ROT0, "Sammy / Dimps", "The Rumble Fish", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Mar 10 2004 19:07:43
GAMEB(2004, salmankt, awbios, awbios, atomiswave, atomiswave, salmankt, ROT0, "Yuki Enterprise / Sammy", "Net@Select: Salaryman Kintaro", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jun 14 2004 22:50:03
GAMEB(2004, kofnw, awbios, awbios, atomiswave, atomiswave_b5, kofnw, ROT0, "Sammy / SNK Playmore", "The King of Fighters Neowave", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jul 09 2004 15:05:53
GAMEB(2004, kofnwj, kofnw, awbios, atomiswave, atomiswave_b5, kofnwj, ROT0, "Sammy / SNK Playmore", "The King of Fighters Neowave (Japan)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jul 09 2004 15:05:53
GAMEB(2004, ftspeed, awbios, awbios, atomiswave, atomiswave_ftspeed, ftspeed, ROT0, "Sammy", "Faster Than Speed", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Aug 24 2004 18:40:24
GAMEB(2004, xtrmhunt, awbios, awbios, atomiswave_gun, atomiswave_gun, xtrmhunt, ROT0, "Sammy", "Extreme Hunting", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Nov 23 2004 10:14:14
GAMEB(2004, blokpong, awbios, awbios, atomiswave, atomiswave_pong, blokpong, ROT270, "MOSS / Sammy", "Block Pong-Pong", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Dec 22 2004 12:32:52
GAMEB(2005, rumblf2p, rumblef2, awbios, atomiswave, atomiswave_b5, rumblf2p, ROT0, "Sammy / Dimps", "The Rumble Fish 2 (prototype)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jan 11 2005 14:31:05
GAMEB(2005, anmlbskta, anmlbskt, awbios, atomiswave, atomiswave, anmlbskta, ROT270, "MOSS / Sammy", "Animal Basket / Hustle Tamaire Kyousou (19 Jan 2005)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jan 19 2005 13:09:07
GAMEB(2005, anmlbskt, awbios, awbios, atomiswave, atomiswave, anmlbskt, ROT270, "MOSS / Sammy", "Animal Basket / Hustle Tamaire Kyousou (24 Jan 2005)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jan 24 2005 14:12:29
GAMEB(2005, waidrive, awbios, awbios, atomiswave, atomiswave_drive, waidrive, ROT270, "MOSS / Sammy", "WaiWai Drive", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jan 27 2005 16:21:21
GAMEB(2005, vfurlong, awbios, awbios, atomiswave, atomiswave, vfurlong, ROT0, "Progress / Sammy", "Net@Select: Horse Racing - Victory Furlong", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Mar 02 2005 22:10:33
GAMEB(2004, mirstad, awbios, awbios, atomiswave, atomiswave, mirstad, ROT0, "MOSS / Sammy", "Miracle Stadium", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // dumped from AM3AHC-01 / WA01-7009-0 board
GAMEB(2005, rumblef2, awbios, awbios, atomiswave, atomiswave_b5, rumblef2, ROT0, "Sammy / Dimps", "The Rumble Fish 2", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Mar 04 2005 19:26:32
GAMEB(2005, ngbc, awbios, awbios, atomiswave, atomiswave_b5, ngbc, ROT0, "Sammy / SNK Playmore", "NeoGeo Battle Coliseum", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jun 25 2005 17:00:38
GAMEB(2005, ngbcj, ngbc, awbios, atomiswave, atomiswave_b5, ngbcj, ROT0, "Sammy / SNK Playmore", "NeoGeo Battle Coliseum (Japan)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jun 25 2005 17:00:38
GAMEB(2005, samsptk, awbios, awbios, atomiswave, atomiswave_b5, samsptk, ROT0, "Sammy / SNK Playmore", "Samurai Spirits Tenkaichi Kenkakuden", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Aug 05 2005 16:43:48
GAMEB(2005, kofxi, awbios, awbios, atomiswave, atomiswave_b5, kofxi, ROT0, "Sammy / SNK Playmore", "The King of Fighters XI", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Aug 07 2005 18:11:25
GAMEB(2005, fotns, awbios, awbios, atomiswave, atomiswave_b5, fotns, ROT0, "Arc System Works / Sega", "Fist Of The North Star / Hokuto no Ken", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Nov 28 2005 21:04:40
GAMEB(2006, mslug6, awbios, awbios, mslug6, atomiswave_b5, mslug6, ROT0, "Sega / SNK Playmore", "Metal Slug 6", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jan 13 2006 00:49:12
GAMEB(2006, xtrmhnt2, awbios, awbios, atomiswave_gun, atomiswave_gun, xtrmhnt2, ROT0, "Sega", "Extreme Hunting 2", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_UNEMULATED_PROTECTION) // May 26 2006 14:03:22
GAMEB(2006, dirtypig, awbios, awbios, atomiswave, atomiswave_b3, dirtypig, ROT0, "Sammy", "Dirty Pigskin Football", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Sep 10 2006 20:24:14
GAMEB(2008, claychal, awbios, awbios, atomiswave_gun, atomiswave_gun, claychal, ROT0, "Sega", "Sega Clay Challenge", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Oct 15 2008 16:08:20
GAMEB(2009, basschalo, basschal, awbios, atomiswave, atomiswave_fishing, basschalo, ROT0, "Sega", "Sega Bass Fishing Challenge", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Feb 08 2009 22:35:34
GAMEB(2009, basschal, awbios, awbios, atomiswave, atomiswave_fishing, basschal, ROT0, "Sega", "Sega Bass Fishing Challenge Version A", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND) // Jul 25 2009 16:27:40

