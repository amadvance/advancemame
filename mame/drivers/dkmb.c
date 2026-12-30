// license:BSD-3-Clause
// copyright-holders:R. Belmont, David Haywood
/**
 * Donkey Kong / Donkey Kong Jr / Mario Bros
 * Namco / Nintendo / Cosmodog 2003
 *
 * PCB LUNA REV. 1.0 (C) 2003 COSMODOG, LTD.
 *
 * Maincpu: Motorola MPC603RRX266LC
 * XTAL: SG-8002CA @ 75 MHz (not clearly readable)
 * Video: Xilinx Spartan XC2S200 FPGA
 * Memory: 2 x 48LC2M32B2 SDR SDRAM
 * PIC12C508 Microcontroller
 *
 * Some interesting notes from the dumper:
 * - Donkey Kong and Donkey Kong Jr are vertical games, while Mario Bros is
 *   originally Horizontal. This is achieved on this board by cropping Mario
 *   Bros slightly on the sides, while the life bar BG area is compressed
 *   slightly.
 * - It appears that the program ROM is responsible for programming the FPGA
 *   bitstream. Sound effects are supported as samples and triggers are
 *   caught by the emulator.
 * - The continue features are not implemented through modifications of the
 *   game, but rather through hacks applied with the emulator.
 */

/**
 * Differences from MAME:
 *
 * - The PIC12C508 is not included, its dump is bad and the game does not
 *   use it.
 * - The CPU sleeps in the loops that wait for an interrupt.
 * - The CPU runs with the recompiler shared with the PPC602.
 * - The code runs from the flash array also while the flash is in a
 *   command mode, since the firmware sends its commands from RAM.
 */

#include "driver.h"
#include "cpu/powerpc/ppc.h"
#include "machine/intelfsh.h"
#include "sound/dmadac.h"

#define FB_WIDTH 512
#define FB_HEIGHT 1024

#define BUS_CLOCK 75000000

/* the sound mixer produces one sample every 423 time base ticks, the time base runs at bus/4 */
#define TB_HZ (BUS_CLOCK / 4)
#define TB_PER_SAMPLE 423

/* video registers, they're 32 bit quantities aligned on 64-bit boundaries */
enum {
	VID_SCANBASE = 0x48 / 4, /* framebuffer scanout base */
	VID_STATUS = 0x58 / 4, /* interrupt status & acknowledge */
	VID_DSTX1 = 0x90 / 4, /* destination rectangle; writing X1 executes the blit */
	VID_DSTY1 = 0x98 / 4,
	VID_SRCSIZEX = 0xc0 / 4, /* source size X - 1 */
	VID_SRCSIZEY = 0xc8 / 4, /* source size Y - 1 */
	VID_DSTX2 = 0xd0 / 4,
	VID_DSTY2 = 0xd8 / 4,
	VID_SRCSTEPX = 0xe0 / 4, /* source texel step per destination X and per Y, <<9 */
	VID_SRCSTEPY = 0xe8 / 4,
	VID_SRCADDR = 0xf0 / 4 /* source texel address; byte address = (v >> 9) * 4 */
};

static UINT64* dkmb_ram;
static UINT8 dkmb_vid_status;
static UINT32 dkmb_vid_regs[0x40];
static int dkmb_sound_irq;
static UINT32 dkmb_scanbase;
static INT32 dkmb_snd_dc;

static void dkmb_update_irq(void)
{
	cpunum_set_input_line(0, INPUT_LINE_IRQ0, (dkmb_vid_status || dkmb_sound_irq) ? ASSERT_LINE : CLEAR_LINE);
}

/* fires when it's time to push 128 audio samples */
static void dkmb_sound_tick(int param)
{
	dkmb_sound_irq = 1;
	dkmb_update_irq();
}

/* blitter completion */
static void dkmb_vid_tick(int param)
{
	dkmb_vid_status |= 0x20;
	dkmb_update_irq();
}

/* the main RAM is accessed as big-endian 32-bit words by the blitter and the scan-out */
INLINE UINT32 ram32_r(UINT32 addr)
{
	UINT64 v = dkmb_ram[(addr & 0xfffff8) >> 3];
	return (addr & 4) ? (UINT32)v : (UINT32)(v >> 32);
}

INLINE void ram32_w(UINT32 addr, UINT32 data)
{
	UINT64* p = &dkmb_ram[(addr & 0xfffff8) >> 3];
	if (addr & 4)
		*p = (*p & U64(0xffffffff00000000)) | data;
	else
		*p = (*p & U64(0x00000000ffffffff)) | ((UINT64)data << 32);
}

static WRITE64_HANDLER(dkmb_sound_fifo_w)
{
	if (offset == 0 && !(mem_mask & U64(0xffff000000000000))) {
		/*
		 * Cosmodog's mixer firmware introduces a DC offset as part of the
		 * volume scaling, so a very simple DC blocking filter is applied
		 */
		INT32 in = (INT32)((data >> 48) & 0xffff) - 0x8000;
		INT32 s;
		INT16 sample;

		dkmb_snd_dc += ((in << 8) - dkmb_snd_dc) >> 9;
		s = in - (dkmb_snd_dc >> 8);
		if (s < -32768)
			s = -32768;
		if (s > 32767)
			s = 32767;
		sample = s;
		dmadac_transfer(0, 1, 1, 1, 1, &sample);
	}
	dkmb_sound_irq = 0;
	dkmb_update_irq();
}

static INTERRUPT_GEN(dkmb_vblank)
{
	/* latch where to scan out the just-completed frame */
	dkmb_scanbase = dkmb_vid_regs[VID_SCANBASE] & 0xfffffc;
	/* this IRQ flips VID_SCANBASE and starts emulating and rendering the next frame */
	dkmb_vid_status |= 0x80;
	dkmb_update_irq();
}

static READ64_HANDLER(dkmb_irqcause_r)
{
	UINT32 cause = 0;

	if (dkmb_vid_status)
		cause |= 0x00010000;
	if (dkmb_sound_irq)
		cause |= 0x00000100;

	return (UINT64)cause << 32;
}

static UINT32 dkmb_vidreg_r(int offset)
{
	if (offset == VID_STATUS)
		return (UINT32)dkmb_vid_status << 24;
	return dkmb_vid_regs[offset];
}

static INT32 min32(INT32 a, INT32 b)
{
	return a < b ? a : b;
}

static INT32 max32(INT32 a, INT32 b)
{
	return a > b ? a : b;
}

/*
 * A blit command executes when the destination X1 is written (the last
 * coordinate). It copies an ARGB source image from main RAM to the
 * destination rectangle, whose coordinates are <<9.
 */
static void dkmb_blit(void)
{
	UINT32 base = (dkmb_vid_regs[VID_SRCADDR] >> 9) * 4;
	INT64 lx = min32(dkmb_vid_regs[VID_DSTX1], dkmb_vid_regs[VID_DSTX2]);
	INT64 ty = min32(dkmb_vid_regs[VID_DSTY1], dkmb_vid_regs[VID_DSTY2]);
	int x0 = (int)(lx + 511) >> 9;
	int x1 = max32(dkmb_vid_regs[VID_DSTX1], dkmb_vid_regs[VID_DSTX2]) >> 9;
	int y0 = (int)(ty + 511) >> 9;
	int y1 = max32(dkmb_vid_regs[VID_DSTY1], dkmb_vid_regs[VID_DSTY2]) >> 9;
	INT64 xstep = (INT32)dkmb_vid_regs[VID_SRCSTEPX];
	INT64 ystep = (INT32)dkmb_vid_regs[VID_SRCSTEPY];
	UINT32 npix;
	int x, y;

	for (y = max32(y0, 0); y <= min32(y1, FB_HEIGHT - 1); ++y) {
		INT64 yoff = ((((INT64)y << 9) - ty) * ystep) >> 18;
		for (x = max32(x0, 0); x <= min32(x1, FB_WIDTH - 1); ++x) {
			INT64 xoff = ((((INT64)x << 9) - lx) * xstep) >> 18;
			UINT32 texel = ram32_r(base + (UINT32)(xoff + yoff) * 4);
			/* bit 31 set means opaque */
			if (texel & 0x80000000)
				ram32_w((x << 12) | (y << 2), texel);
		}
	}

	/* the blit completion IRQ assumes a 150 MPixel/second rate */
	npix = (UINT32)max32(x1 - x0 + 1, 1) * (UINT32)max32(y1 - y0 + 1, 1);
	if (npix < 64)
		npix = 64;
	timer_set(TIME_IN_HZ(BUS_CLOCK * 2.0 / npix), 0, dkmb_vid_tick);
}

static void dkmb_vidreg_w(int offset, UINT32 data, UINT32 mem_mask)
{
	if (offset == VID_STATUS) {
		/* writing a status bit back clears that interrupt */
		if (!(mem_mask & 0xff000000)) {
			dkmb_vid_status &= ~(UINT8)(data >> 24);
			dkmb_update_irq();
		}
		return;
	}

	COMBINE_DATA(&dkmb_vid_regs[offset]);

	if (offset == VID_DSTX1)
		dkmb_blit();
}

static READ64_HANDLER(dkmb_vidreg64_r)
{
	return ((UINT64)dkmb_vidreg_r(offset * 2) << 32) | dkmb_vidreg_r(offset * 2 + 1);
}

static WRITE64_HANDLER(dkmb_vidreg64_w)
{
	if ((mem_mask & U64(0xffffffff00000000)) != U64(0xffffffff00000000))
		dkmb_vidreg_w(offset * 2, data >> 32, mem_mask >> 32);
	if ((mem_mask & U64(0x00000000ffffffff)) != U64(0x00000000ffffffff))
		dkmb_vidreg_w(offset * 2 + 1, data, mem_mask);
}

static READ64_HANDLER(dkmb_inputs_r)
{
	return (UINT64)readinputport(offset & 3) << 56;
}

/* the Am29LV160 flash in byte mode, it holds the program, the operator settings and the audits */
static READ64_HANDLER(dkmb_flash_r)
{
	return intelflash_read8_64be(0, offset * 8, mem_mask);
}

static WRITE64_HANDLER(dkmb_flash_w)
{
	intelflash_write8_64be(0, offset * 8, data, mem_mask);
#if PPC602_JIT_SUPPORTED
	/* a program or an erase can change code translated from the flash */
	ppc602_jit_flush_ram();
#endif
}

/* the flash range has handlers, the opcodes are read from its array */
static OPBASE_HANDLER(dkmb_opbase)
{
	if (address >= 0xff800000) {
		opcode_base = opcode_arg_base = memory_region(REGION_USER1);
		opcode_mask = 0x1fffff;
		opcode_memory_min = address & ~0x1fffff;
		opcode_memory_max = opcode_memory_min | 0x1fffff;
		/* force a new lookup on the next branch, as the bus entry is not a bank */
		opcode_entry = 0xff;
		return ~0;
	}
	return address;
}

static NVRAM_HANDLER(dkmb)
{
	nvram_handler_intelflash(0, file, "flash", read_or_write);
}

/* flash RY/BY# status, bit 7 = ready, the program and the erase complete at once */
static READ64_HANDLER(dkmb_flash_status_r)
{
	return U64(0x80) << 56;
}

/* debug UART status, bit 2 = transmitter ready */
static READ64_HANDLER(dkmb_debug_status_r)
{
	return U64(0x04) << 56;
}

/*
 * The main loop waits for the frame interrupt reading the frame counter at
 * 0xadbdc until it changes (0xf64c-0xf654, through the function at 0x8548):
 * the CPU sleeps until the next interrupt instead, since only an interrupt
 * handler can change it.
 */
static READ64_HANDLER(dkmb_frame_counter_r)
{
	if (activecpu_get_pc() == 0x854c && activecpu_get_reg(PPC_LR) == 0xf650)
		cpu_spinuntil_int();

	return dkmb_ram[0xadbd8 / 8];
}

static WRITE64_HANDLER(dkmb_frame_counter_w)
{
	COMBINE_DATA(&dkmb_ram[0xadbd8 / 8]);
}

/*
 * The loops at 0xf628 and 0x10928 wait for the flag at 0x97d80, set by an
 * interrupt handler: the CPU sleeps until the next interrupt instead.
 */
static READ64_HANDLER(dkmb_flag_r)
{
	UINT32 pc = activecpu_get_pc();

	if ((pc == 0x10928 || pc == 0xf62c) && !(dkmb_ram[0x97d80 / 8] >> 32))
		cpu_spinuntil_int();

	return dkmb_ram[0x97d80 / 8];
}

static WRITE64_HANDLER(dkmb_flag_w)
{
	COMBINE_DATA(&dkmb_ram[0x97d80 / 8]);
}

/* the recompiler translates the code in RAM, the CPU writes must invalidate it */
static WRITE64_HANDLER(dkmb_ram_w)
{
	COMBINE_DATA(&dkmb_ram[offset]);
	ppc602_ram_written_masked(&dkmb_ram[offset], mem_mask);
}

static ADDRESS_MAP_START(dkmb_map, ADDRESS_SPACE_PROGRAM, 64)
	/* code is copied to and run from the bottom, 0x100000-0x1fffff holds the framebuffer */
	AM_RANGE(0x00097d80, 0x00097d87) AM_READWRITE(dkmb_flag_r, dkmb_flag_w)
	AM_RANGE(0x000adbd8, 0x000adbdf) AM_READWRITE(dkmb_frame_counter_r, dkmb_frame_counter_w)
	AM_RANGE(0x00000000, 0x00ffffff) AM_READWRITE(MRA64_RAM, dkmb_ram_w) AM_BASE(&dkmb_ram)
	AM_RANGE(0x02060000, 0x0206001f) AM_READ(dkmb_inputs_r)
	AM_RANGE(0x02060020, 0x0206003f) AM_RAM /* control/output writes (coin counters, watchdog, etc.) */
	AM_RANGE(0x02080000, 0x02080007) AM_RAM
	AM_RANGE(0x02090000, 0x02090007) AM_READ(dkmb_flash_status_r)
	AM_RANGE(0x020b0000, 0x020bffff) AM_WRITE(dkmb_sound_fifo_w)
	AM_RANGE(0x020c0000, 0x020c0007) AM_WRITENOP /* debug UART transmit data */
	AM_RANGE(0x020c0010, 0x020c0017) AM_READ(dkmb_debug_status_r)
	AM_RANGE(0x020d0000, 0x020d0007) AM_READ(dkmb_irqcause_r)
	AM_RANGE(0x020f0000, 0x020f00ff) AM_READWRITE(dkmb_vidreg64_r, dkmb_vidreg64_w)
	AM_RANGE(0x04090000, 0x0409ffff) AM_RAM
	/*
	 * 0xff000000-0xff7fffff is the development ROM emulator slot: it's left
	 * unmapped so the firmware takes the "booting from FLASH..." path
	 */
	AM_RANGE(0xff800000, 0xff9fffff) AM_MIRROR(0x00600000) AM_READWRITE(dkmb_flash_r, dkmb_flash_w)
ADDRESS_MAP_END

INPUT_PORTS_START(dkmb)
	PORT_START_TAG("IN0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_4WAY
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_4WAY
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_4WAY
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_4WAY
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("P1 Jump")
	PORT_BIT(0xe0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_4WAY PORT_PLAYER(2)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_4WAY PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_4WAY PORT_PLAYER(2)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_4WAY PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("P2 Jump") PORT_PLAYER(2)
	PORT_BIT(0xe0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN2")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Test")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START2)

	PORT_START_TAG("IN3")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0xf8, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

static DRIVER_INIT(dkmb)
{
	intelflash_init_64be(0, FLASH_AMD_29LV160DT, memory_region(REGION_USER1));
	memory_set_opbase_handler(0, dkmb_opbase);
}

static MACHINE_START(dkmb)
{
	double period = (double)128 * TB_PER_SAMPLE / TB_HZ;

	timer_pulse(period, 0, dkmb_sound_tick);

	dmadac_set_frequency(0, 1, (double)TB_HZ / TB_PER_SAMPLE);
	dmadac_enable(0, 1, 1);

	/**
	 * The recompiler accesses the RAM and runs the boot code from the top
	 * flash mirror directly. The blitter writes only the framebuffer, which
	 * never holds code, so it does not invalidate the translations.
	 */
	ppc602_add_direct_memory(0, 0x00000000, 0x01000000, dkmb_ram, 0);
	ppc602_add_direct_memory(0, 0xffe00000, 0x00200000, memory_region(REGION_USER1), 1);
	/* the loads of the idle loops reach the handlers that put the CPU to sleep */
	ppc602_add_interpreted_pc(0, 0x854c);
	ppc602_add_interpreted_pc(0, 0x10928);
	ppc602_add_interpreted_pc(0, 0xf62c);

	state_save_register_global(dkmb_vid_status);
	state_save_register_global_array(dkmb_vid_regs);
	state_save_register_global(dkmb_sound_irq);
	state_save_register_global(dkmb_scanbase);
	state_save_register_global(dkmb_snd_dc);

	timer_register_callback(dkmb_vid_tick);

	return 0;
}

static MACHINE_RESET(dkmb)
{
	/* the blitter is not busy, otherwise the startup code hangs waiting for it */
	dkmb_vid_status |= 0x20;
	dkmb_update_irq();
}

static VIDEO_UPDATE(dkmb)
{
	int r, c;

	for (r = cliprect->min_y; r <= cliprect->max_y; ++r) {
		UINT32* dst = (UINT32*)bitmap->line[r];
		for (c = cliprect->min_x; c <= cliprect->max_x; ++c)
			dst[c] = ram32_r(dkmb_scanbase + (r << 12) + (c << 2)) & 0xffffff;
	}
}

/* the part is rated for 266 MHz, with the 3.5 multiplier */
static ppc_config dkmb_ppc_cfg =
{
	PPC_MODEL_603R,
	0x35,
	BUS_FREQUENCY_75MHZ
};

static MACHINE_DRIVER_START(dkmb)
	MDRV_CPU_ADD(PPC603, BUS_CLOCK * 7 / 2)
	MDRV_CPU_CONFIG(dkmb_ppc_cfg)
	MDRV_CPU_PROGRAM_MAP(dkmb_map, 0)
	MDRV_CPU_VBLANK_INT(dkmb_vblank, 1)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)

	MDRV_MACHINE_START(dkmb)
	MDRV_MACHINE_RESET(dkmb)
	MDRV_NVRAM_HANDLER(dkmb)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(256, 240)
	MDRV_VISIBLE_AREA(0, 255, 0, 239)
	MDRV_PALETTE_LENGTH(0)

	MDRV_VIDEO_UPDATE(dkmb)

	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(DMADAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 1.0)
MACHINE_DRIVER_END

ROM_START(dkmb)
	/* AMD Am29LV160 (or compatible) flash, byte mode; also holds the operator settings/audits */
	ROM_REGION(0x200000, REGION_USER1, ROMREGION_64BIT | ROMREGION_BE)
	ROM_LOAD("donkeykong.u14", 0x000000, 0x200000, CRC(6cb9adc9) SHA1(4f59ac0d6448380f1a18ffacb83f68583a5c0840))

	ROM_REGION(0x1000, REGION_USER2, 0)
	ROM_LOAD("12c508.u12", 0x000, 0x09db, BAD_DUMP CRC(3adb3e33) SHA1(36a96886d83b64633eea83e57bdfa8a20c6d4f6a))
ROM_END

GAME(2003, dkmb, 0, dkmb, dkmb, dkmb, ROT270, "Namco / Nintendo / Cosmodog", "Donkey Kong / Donkey Kong Jr / Mario Bros", GAME_SUPPORTS_SAVE)

