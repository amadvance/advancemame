// license:LGPL-2.1+
// copyright-holders:Samuele Zannoli, R. Belmont, ElSemi, David Haywood, Angelo Salese, Olivier Galibert, MetalliC, Andrea Mazzoleni
/*
 * Sega Dreamcast hardware
 *
 * Misc interfacing to common DC buses over the various clients.
 */

/*
 * Differences from MAME:
 * The system bus registers, the interrupt controller, the channel 2 DMA,
 * the AICA registers and RTC, and the sound RAM are C handlers shared by the
 * Atomiswave and NAOMI drivers. The drivers own the memory maps and set the
 * memory bases with AM_BASE. The sort DMA only raises its interrupt.
 * The machine driver declares the OpenGL rendering of powervr2gl.c.
 * The second CLX2 of the NAOMI 2 has only its interrupt registers, with their
 * own masks as in MAME. All the other registers are the ones of the first
 * CLX2, because a single PowerVR2 draws the whole screen, as in Flycast.
 */

#include "driver.h"
#include "cpu/arm7/arm7core.h"
#include "cpu/sh4/sh4.h"
#include "machine/dc.h"
#include "machine/dc_g2if.h"
#include "machine/maple-dc.h"
#include "sound/aica.h"
#include "vidhrdw/powervr2.h"

UINT64* dc_mainram;
UINT64* dc_texture;
UINT64* dc_framebuffer;
UINT32* dc_soundram;
UINT32 dc_sysctrl[0x200 / 4];
UINT32 dc_clxb_sysctrl[0x200 / 4];

static int dc_clxb_enabled;
static UINT32 dc_mainram_mask;
static mame_timer* dc_ch2_timer;
static UINT32 dc_rtc;
static mame_timer* dc_rtc_timer;
static int dc_rtc_write_enable;
static int dc_arm_reset;

/**
 * Update the summary bits of an interrupt controller, and return its level.
 */
static int dc_interrupt_level(UINT32* regs)
{
	int level;

	regs[SB_ISTNRM] &= 0x3fffffff;
	if (regs[SB_ISTEXT])
		regs[SB_ISTNRM] |= 0x40000000;
	if (regs[SB_ISTERR])
		regs[SB_ISTNRM] |= 0x80000000;

	for (level = 6; level > 0; level -= 2) {
		int mask = SB_IML2NRM + (level - 2) * 2;
		if ((regs[mask] & regs[SB_ISTNRM])
			|| (regs[mask + 1] & regs[SB_ISTEXT])
			|| (regs[mask + 2] & regs[SB_ISTERR]))
			break;
	}
	return level;
}

void dc_update_interrupts(void)
{
	int level = dc_interrupt_level(dc_sysctrl);

	if (dc_clxb_enabled) {
		int clxb_level = dc_interrupt_level(dc_clxb_sysctrl);
		level = MAX(level, clxb_level);
	}
	sh4_set_irln_input(0, 15 - level);
	pvr_dma_trigger((dc_sysctrl[SB_PDTNRM] & dc_sysctrl[SB_ISTNRM])
		|| (dc_sysctrl[SB_PDTEXT] & dc_sysctrl[SB_ISTEXT]));
	dc_g2_trigger((dc_sysctrl[SB_G2DTNRM] & dc_sysctrl[SB_ISTNRM])
		|| (dc_sysctrl[SB_G2DTEXT] & dc_sysctrl[SB_ISTEXT]));
}

void dc_g1_irq(void)
{
	dc_sysctrl[SB_ISTNRM] |= IST_DMA_G1;
	dc_update_interrupts();
}

void dc_maple_irq(void)
{
	dc_sysctrl[SB_ISTNRM] |= IST_DMA_MAPLE;
	dc_update_interrupts();
}

static void dc_pvr_irq(unsigned source)
{
	static const UINT32 normal[] = {
		0x40, 0x80, 0x100, 0x200, 0x400, 0x200000,
		0x08, 0x10, 0x20, 0x01, 0x04, 0x02, 0x0800
	};
	if (source == ERR_ISP_LIMIT_IRQ)
		dc_sysctrl[SB_ISTERR] |= 0x04;
	else if (source == ERR_PVRIF_ILL_ADDR_IRQ)
		dc_sysctrl[SB_ISTERR] |= 0x40;
	else {
		dc_sysctrl[SB_ISTNRM] |= normal[source];
		/* the two CLX2 work together, the game selects the events of each one with the masks */
		if (dc_clxb_enabled)
			dc_clxb_sysctrl[SB_ISTNRM] |= normal[source];
	}
	dc_update_interrupts();
}

void dc_dma_write(UINT32 address, const UINT8* data, UINT32 length)
{
	address &= 0x1fffffff;

#ifdef LSB_FIRST
	/* The main RAM keeps the bytes in the SH-4 order on a little endian host. */
	if ((address & 0x1c000000) == 0x0c000000) {
		while (length) {
			UINT32 offset = address & dc_mainram_mask;
			UINT32 chunk = MIN(length, dc_mainram_mask + 1 - offset);
			memcpy((UINT8*)dc_mainram + offset, data, chunk);
			address += chunk;
			data += chunk;
			length -= chunk;
		}
		return;
	}
#endif

	cpuintrf_push_context(0);
	for (; length >= 8; length -= 8, address += 8, data += 8)
		program_write_qword_64le(address, (UINT64)data[0] | ((UINT64)data[1] << 8)
			| ((UINT64)data[2] << 16) | ((UINT64)data[3] << 24) | ((UINT64)data[4] << 32)
			| ((UINT64)data[5] << 40) | ((UINT64)data[6] << 48) | ((UINT64)data[7] << 56));
	for (; length; length--, address++, data++)
		program_write_byte_64le(address, *data);
	cpuintrf_pop_context();
}

static void dc_ch2_done(int param)
{
	dc_sysctrl[SB_C2DLEN] = 0;
	dc_sysctrl[SB_C2DST] = 0;
	dc_sysctrl[SB_ISTNRM] |= IST_DMA_CH2;
	dc_update_interrupts();
}

static void dc_ch2_start(void)
{
	struct sh4_ddt_dma ddt = { 0 };
	UINT32 address = (dc_sysctrl[SB_C2DSTAT] & 0x03ffffe0) | 0x10000000;

	ddt.destination = address;
	ddt.length = dc_sysctrl[SB_C2DLEN] ? dc_sysctrl[SB_C2DLEN] : 0x1000000;
	ddt.size = 1;
	ddt.channel = 2;
	ddt.mode = 25;
	sh4_dma_ddt(0, &ddt);

	/* Only direct texture transfers advance the visible destination register. */
	dc_sysctrl[SB_C2DSTAT] = address + ((address & 0x01000000) ? ddt.length : 0);
	timer_adjust(dc_ch2_timer, TIME_IN_CYCLES(ddt.length / 4, 0), 0, TIME_NEVER);
}

static void dc_g2_irq(unsigned channel, unsigned event)
{
	if (event == G2_DMA_DONE)
		dc_sysctrl[SB_ISTNRM] |= IST_DMA_AICA << channel;
	else if (event == G2_DMA_ILLEGAL_ADDRESS)
		dc_sysctrl[SB_ISTERR] |= 0x8000 << channel;
	else
		dc_sysctrl[SB_ISTERR] |= 0x80000 << channel;
	dc_update_interrupts();
}

static void dc_aica_arm_irq(int state)
{
	cpunum_set_input_line(1, ARM7_FIRQ_LINE, state ? ASSERT_LINE : CLEAR_LINE);
}

static void dc_aica_sh4_irq(int state)
{
	if (state)
		dc_sysctrl[SB_ISTEXT] |= IST_EXT_AICA;
	else
		dc_sysctrl[SB_ISTEXT] &= ~IST_EXT_AICA;
	dc_update_interrupts();
}

static const struct aica_interface dc_aica_interface = {
	dc_aica_arm_irq,
	dc_aica_sh4_irq
};

READ64_HANDLER(dc_soundram_r)
{
	return dc_soundram[offset * 2] | ((UINT64)dc_soundram[offset * 2 + 1] << 32);
}

WRITE64_HANDLER(dc_soundram_w)
{
	UINT64 value = (dc_soundram_r(offset, 0) & mem_mask) | (data & ~mem_mask);
	dc_soundram[offset * 2] = value;
	dc_soundram[offset * 2 + 1] = value >> 32;
}

static READ32_HANDLER(dc_arm_aica_r)
{
	return (UINT16)mem_mask != 0xffff ? aica_r(offset * 2, (UINT16)mem_mask) : 0;
}

static WRITE32_HANDLER(dc_arm_aica_w)
{
	if ((UINT16)mem_mask != 0xffff)
		aica_w(offset * 2, (UINT16)data, (UINT16)mem_mask);
}

static UINT16 dc_aica_read(unsigned reg, UINT16 mem_mask)
{
	return reg == 0x2c00 / 4 ? dc_arm_reset : aica_r(reg * 2, mem_mask);
}

READ64_HANDLER(dc_aica_r)
{
	UINT64 value = 0;
	if ((UINT16)mem_mask != 0xffff)
		value = dc_aica_read(offset * 2, (UINT16)mem_mask);
	if ((UINT16)(mem_mask >> 32) != 0xffff)
		value |= (UINT64)dc_aica_read(offset * 2 + 1, mem_mask >> 32) << 32;
	return value;
}

static void dc_aica_write(unsigned reg, UINT16 data, UINT16 mem_mask)
{
	if (reg == 0x2c00 / 4 && !(mem_mask & 0xff)) {
		dc_arm_reset = data & 1;
		cpunum_set_input_line(1, INPUT_LINE_RESET, dc_arm_reset ? ASSERT_LINE : CLEAR_LINE);
	}
	aica_w(reg * 2, data, mem_mask);
}

WRITE64_HANDLER(dc_aica_w)
{
	if ((UINT16)mem_mask != 0xffff)
		dc_aica_write(offset * 2, (UINT16)data, (UINT16)mem_mask);
	if ((UINT16)(mem_mask >> 32) != 0xffff)
		dc_aica_write(offset * 2 + 1, data >> 32, mem_mask >> 32);
}

static void dc_rtc_tick(int param)
{
	dc_rtc++;
}

READ64_HANDLER(dc_rtc_r)
{
	return offset == 0 ? (dc_rtc >> 16) | ((UINT64)(UINT16)dc_rtc << 32) : 0;
}

WRITE64_HANDLER(dc_rtc_w)
{
	if (offset == 1 && !(mem_mask & 0xff))
		dc_rtc_write_enable = data & 1;
	if (offset == 0 && dc_rtc_write_enable) {
		UINT32 mask = ((UINT32)(UINT16)mem_mask << 16) | (UINT16)(mem_mask >> 32);
		UINT32 updated = ((UINT32)(UINT16)data << 16) | (UINT16)(data >> 32);
		dc_rtc = (dc_rtc & mask) | (updated & ~mask);
		if ((UINT16)(mem_mask >> 32) != 0xffff)
			timer_adjust(dc_rtc_timer, TIME_IN_SEC(1), 0, TIME_IN_SEC(1));
	}
}

READ64_HANDLER(dc_sysctrl_r)
{
	return dc_sysctrl[offset * 2] | ((UINT64)dc_sysctrl[offset * 2 + 1] << 32);
}

static void dc_sysctrl_write(unsigned reg, UINT32 data, UINT32 mem_mask)
{
	UINT32 old = dc_sysctrl[reg];
	switch (reg) {
	case SB_C2DST :
		COMBINE_DATA(&dc_sysctrl[reg]);
		if (!(old & 1) && (dc_sysctrl[reg] & 1))
			dc_ch2_start();
		break;
	case SB_SDST :
		if (data & ~mem_mask & 1) {
			dc_sysctrl[reg] = 0;
			dc_sysctrl[SB_ISTNRM] |= IST_DMA_SORT;
			dc_update_interrupts();
		}
		break;
	case SB_ISTNRM :
	case SB_ISTERR :
		dc_sysctrl[reg] &= ~(data & ~mem_mask);
		break;
	case SB_ISTEXT :
		/* External interrupts are cleared by the originating device. */
		break;
	default :
		COMBINE_DATA(&dc_sysctrl[reg]);
		break;
	}
}

WRITE64_HANDLER(dc_sysctrl_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		dc_sysctrl_write(offset * 2, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		dc_sysctrl_write(offset * 2 + 1, data >> 32, mem_mask >> 32);
	if (offset >= SB_ISTNRM / 2)
		dc_update_interrupts();
}

static int dc_clxb_owned(unsigned reg)
{
	return reg >= SB_ISTNRM && reg < SB_PDTNRM;
}

READ64_HANDLER(dc_clxb_sysctrl_r)
{
	/* the two halves are always both interrupt registers or not */
	return dc_clxb_owned(offset * 2) ? dc_clxb_sysctrl[offset * 2] | ((UINT64)dc_clxb_sysctrl[offset * 2 + 1] << 32)
		: dc_sysctrl_r(offset, mem_mask);
}

static void dc_clxb_interrupt_write(unsigned reg, UINT32 data, UINT32 mem_mask)
{
	if (reg == SB_ISTNRM || reg == SB_ISTERR)
		dc_clxb_sysctrl[reg] &= ~(data & ~mem_mask);
	else if (reg != SB_ISTEXT)
		COMBINE_DATA(&dc_clxb_sysctrl[reg]);
}

WRITE64_HANDLER(dc_clxb_sysctrl_w)
{
	if (!dc_clxb_owned(offset * 2)) {
		dc_sysctrl_w(offset, data, mem_mask);
		return;
	}
	if ((UINT32)mem_mask != 0xffffffff)
		dc_clxb_interrupt_write(offset * 2, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		dc_clxb_interrupt_write(offset * 2 + 1, data >> 32, mem_mask >> 32);
	dc_update_interrupts();
}

WRITE64_HANDLER(dc_both_sysctrl_w)
{
	/* the registers in common are written only once, to not start their operations twice */
	if (dc_clxb_owned(offset * 2))
		dc_clxb_sysctrl_w(offset, data, mem_mask);
	dc_sysctrl_w(offset, data, mem_mask);
}

WRITE64_HANDLER(dc_texture0_w)
{
	pvr_texture_write(offset, data, mem_mask, dc_sysctrl[SB_LMMODE0]);
}

WRITE64_HANDLER(dc_texture1_w)
{
	pvr_texture_write(offset, data, mem_mask, dc_sysctrl[SB_LMMODE1]);
}

void dc_start(UINT32 mainram_mask, unsigned pvr_flags)
{
	dc_mainram_mask = mainram_mask;
	dc_clxb_enabled = 0;
	dc_ch2_timer = timer_alloc(dc_ch2_done);
	dc_rtc_timer = timer_alloc(dc_rtc_tick);
	/* the RTC counts the seconds from 1950 */
	dc_rtc = (UINT32)mame_get_time(NULL) + 631152000U;
	timer_adjust(dc_rtc_timer, TIME_IN_SEC(1), 0, TIME_IN_SEC(1));
	pvr_start(dc_texture, dc_framebuffer, dc_pvr_irq, pvr_flags);
	pvr_set_maple_trigger(maple_hw_trigger);
	dc_g2_start(dc_g2_irq);
	aica_set_ram(0, dc_soundram, 0x800000);

	state_save_register_global_array(dc_sysctrl);
	state_save_register_global_array(dc_clxb_sysctrl);
	state_save_register_global(dc_rtc);
	state_save_register_global(dc_rtc_write_enable);
	state_save_register_global(dc_arm_reset);
}

void dc_enable_clxb(void)
{
	dc_clxb_enabled = 1;
}

void dc_reset(void)
{
	memset(dc_sysctrl, 0, sizeof(dc_sysctrl));
	memset(dc_clxb_sysctrl, 0, sizeof(dc_clxb_sysctrl));
	dc_sysctrl[SB_SBREV] = 0x0b;
	dc_rtc_write_enable = 0;
	dc_arm_reset = 1;
	cpunum_set_input_line(1, INPUT_LINE_RESET, ASSERT_LINE);
	timer_adjust(dc_ch2_timer, TIME_NEVER, 0, TIME_NEVER);
	pvr_reset();
	maple_reset();
	dc_g2_reset();
}

static ADDRESS_MAP_START(dc_audio_map, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x007fffff) AM_RAM AM_BASE(&dc_soundram)
	AM_RANGE(0x00800000, 0x00807fff) AM_READWRITE(dc_arm_aica_r, dc_arm_aica_w)
ADDRESS_MAP_END

MACHINE_DRIVER_START(dc)
	MDRV_CPU_ADD_TAG("main", SH4LE, 200000000)
	MDRV_CPU_ADD_TAG("audio", ARM7, 2822400)
	MDRV_CPU_PROGRAM_MAP(dc_audio_map, 0)

	MDRV_FRAMES_PER_SECOND(26917136.0 / (820 * 532))
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_UPDATE_AT_FRAME_END_ONLY | VIDEO_SUPPORTS_OPENGL)
	MDRV_SCREEN_SIZE(820, 532)
	/* the area selected by the games at startup, to avoid a video mode change */
	MDRV_VISIBLE_AREA(42, 681, 0, 479)
	MDRV_PALETTE_LENGTH(32768)
	MDRV_VIDEO_UPDATE(powervr2)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(AICA, 22579200)
	MDRV_SOUND_CONFIG(dc_aica_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

