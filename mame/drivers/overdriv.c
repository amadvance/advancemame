// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
/*
 * Over Drive (GX789) (c) 1990 Konami
 *
 * driver by Nicola Salmoria
 *
 * Notes:
 * - CCU frame-counter and VBLANK edge timing need cycle-level verification.
 * - K053250 DMA timing, clipping and descriptor flags need hardware verification.
 * - K053249 commands are approximated without its internal program.
 * - K053246 DMA duration and sprite coordinate wrapping need hardware verification.
 * - Visible area and relative placement of sprites and tiles is most likely wrong.
 * - The "Continue?" sprites are not visible until you press start
 * - priorities
 */

/*
 * Differences from MAME:
 * - The interrupts waiting for each 68000 are kept in a mask, because this CPU core
 *   discards a pending interrupt when another level is asserted.
 * - The visible area is 304 pixels wide and not 305, to have an even size.
 */

#include "driver.h"
#include "vidhrdw/konamiic.h"
#include "machine/eeprom.h"
#include "cpu/m68000/m68000.h"
#include "cpu/m6809/m6809.h"
#include "sound/2151intf.h"
#include "sound/k053260.h"

VIDEO_START(overdriv);
VIDEO_UPDATE(overdriv);

extern UINT16* overdriv_roadram;

static READ16_HANDLER(K051316_0_msb_r)
{
	return K051316_0_r(offset) << 8;
}

static READ16_HANDLER(K051316_1_msb_r)
{
	return K051316_1_r(offset) << 8;
}

static READ16_HANDLER(K051316_rom_0_msb_r)
{
	return K051316_rom_0_r(offset) << 8;
}

static READ16_HANDLER(K051316_rom_1_msb_r)
{
	return K051316_rom_1_r(offset) << 8;
}

static WRITE16_HANDLER(K051316_0_msb_w)
{
	if (ACCESSING_MSB)
		K051316_0_w(offset, data >> 8);
}

static WRITE16_HANDLER(K051316_1_msb_w)
{
	if (ACCESSING_MSB)
		K051316_1_w(offset, data >> 8);
}

static WRITE16_HANDLER(K051316_ctrl_0_msb_w)
{
	if (ACCESSING_MSB)
		K051316_ctrl_0_w(offset, data >> 8);
}

static WRITE16_HANDLER(K051316_ctrl_1_msb_w)
{
	if (ACCESSING_MSB)
		K051316_ctrl_1_w(offset, data >> 8);
}

static UINT8 default_eeprom[128] =
{
	0x77, 0x58, 0xFF, 0xFF, 0x00, 0x78, 0x90, 0x00, 0x00, 0x78, 0x70, 0x00, 0x00, 0x78, 0x50, 0x00,
	0x54, 0x41, 0x4B, 0x51, 0x31, 0x36, 0x46, 0x55, 0x4A, 0xFF, 0x03, 0x00, 0x02, 0x70, 0x02, 0x50,
	0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00,
	0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4,
	0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03,
	0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00,
	0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4,
	0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03, 0x00, 0xB4, 0x03
};

static struct EEPROM_interface eeprom_interface =
{
	6, /* address bits */
	16, /* data bits */
	"011000", /*  read command */
	"010100", /* write command */
	0, /* erase command */
	"010000000000", /* lock command */
	"010011000000" /* unlock command */
};

static NVRAM_HANDLER(overdriv)
{
	if (read_or_write)
		EEPROM_save(file, "eeprom");
	else {
		EEPROM_init(&eeprom_interface);

		if (!EEPROM_load(file, "eeprom"))
			EEPROM_set_data(default_eeprom, sizeof(default_eeprom));
	}
}

static READ16_HANDLER(eeprom_r)
{
	int res;

	/* bit 6 is EEPROM data */
	res = (EEPROM_read_bit() << 6) | input_port_0_word_r(0, 0);

	return res;
}

static WRITE16_HANDLER(eeprom_w)
{
	if (ACCESSING_LSB) {
		/* bit 0 is data */
		/* bit 1 is clock (active high) */
		/* bit 2 is cs (active low) */
		EEPROM_write_bit(data & 0x01);
		EEPROM_set_cs_line((data & 0x04) ? CLEAR_LINE : ASSERT_LINE);
		EEPROM_set_clock_line((data & 0x02) ? ASSERT_LINE : CLEAR_LINE);
	}
}

/* timing of the video, from the 24 MHz clock divided by 4 */
#define OVERDRIV_HTOTAL 384
#define OVERDRIV_VTOTAL 264
#define OVERDRIV_VBLANK_START 240
#define OVERDRIV_LINE_TIME TIME_IN_HZ(6000000.0 / OVERDRIV_HTOTAL)

static UINT8 irq_pending[2];
static UINT8 ccu_regs[16];
static UINT8 ccu_frame;
static mame_timer* vsync_timer;

/**
 * Assert only the highest level, the 68000 core doesn't keep the other ones
 */
static void overdriv_update_irq(int cpu)
{
	int level;

	for (level = 6; level > 0; --level) {
		if (irq_pending[cpu] & (1 << level)) {
			cpunum_set_input_line(cpu, level, ASSERT_LINE);
			return;
		}
	}

	cpunum_set_input_line(cpu, 1, CLEAR_LINE);
}

static void overdriv_set_irq(int cpu, int level)
{
	irq_pending[cpu] |= 1 << level;
	overdriv_update_irq(cpu);
}

static int cpuA_irq_callback(int level)
{
	irq_pending[0] &= ~(1 << level);
	overdriv_update_irq(0);

	return MC68000_INT_ACK_AUTOVECTOR;
}

static int cpuB_irq_callback(int level)
{
	irq_pending[1] &= ~(1 << level);
	overdriv_update_irq(1);

	return MC68000_INT_ACK_AUTOVECTOR;
}

/**
 * The VSYNC interrupts the CPU B, that starts the DMA of the sprites and of the road
 * prepared in the last frame, and also the CPU A at the rate of the CCU frame counter
 */
static void overdriv_vsync(int param)
{
	int control = ccu_regs[7];

	overdriv_set_irq(1, 4);

	/* bit 1 enables the counter, bit 0 selects its output */
	if (control & 0x02) {
		int bit = 1 << (control & 0x01);
		int previous = ccu_frame & bit;

		ccu_frame = (ccu_frame + 1) & 3;
		if (!previous && (ccu_frame & bit))
			overdriv_set_irq(0, 4);
	}
}

static INTERRUPT_GEN(cpuA_interrupt)
{
	int vsync_start = OVERDRIV_VTOTAL - ((ccu_regs[0x0c] >> 4) + 1);

	overdriv_set_irq(0, 5);

	timer_adjust(vsync_timer, OVERDRIV_LINE_TIME * (vsync_start - OVERDRIV_VBLANK_START), 0, 0);
}

static WRITE16_HANDLER(ccu_w)
{
	if (ACCESSING_LSB)
		ccu_regs[offset] = data & 0xff;
}

static UINT16 cpuB_ctrl;

static MACHINE_RESET(overdriv)
{
	cpunum_set_irq_callback(0, cpuA_irq_callback);
	cpunum_set_irq_callback(1, cpuB_irq_callback);

	irq_pending[0] = 0;
	irq_pending[1] = 0;
	memset(ccu_regs, 0, sizeof(ccu_regs));
	ccu_frame = 0;
	cpuB_ctrl = 0;

	/* start with cpu B halted */
	cpunum_set_input_line(1, INPUT_LINE_RESET, ASSERT_LINE);
}

static WRITE16_HANDLER(cpuA_ctrl_w)
{
	if (ACCESSING_LSB) {
		/* bit 0 probably enables the second 68000 */
		cpunum_set_input_line(1, INPUT_LINE_RESET, (data & 0x01) ? CLEAR_LINE : ASSERT_LINE);

		/* bit 1 is clear during service mode - function unknown */

		set_led_status(0, data & 0x08);
		coin_counter_w(0, data & 0x10);
		coin_counter_w(1, data & 0x20);

	}
}

static READ16_HANDLER(cpuB_ctrl_r)
{
	return cpuB_ctrl;
}

static WRITE16_HANDLER(cpuB_ctrl_w)
{
	COMBINE_DATA(&cpuB_ctrl);

	if (ACCESSING_LSB) {
		/* bit 0 = enable sprite ROM reading */
		K053246_set_OBJCHA_line((data & 0x01) ? ASSERT_LINE : CLEAR_LINE);

		/* bit 1 used but unknown (irq enable?) */

		/* other bits unused? */
	}
}

static UINT16* sharedram;

static READ16_HANDLER(sharedram_r)
{
	return sharedram[offset];
}

static WRITE16_HANDLER(sharedram_w)
{
	COMBINE_DATA(&sharedram[offset]);
}

static READ16_HANDLER(overdriv_sound_0_r)
{
	return K053260_0_r(2 + offset);
}

static READ16_HANDLER(overdriv_sound_1_r)
{
	return K053260_1_r(2 + offset);
}

static WRITE16_HANDLER(overdriv_soundirq_w)
{
	cpunum_set_input_line(2, M6809_IRQ_LINE, HOLD_LINE);
}

static WRITE16_HANDLER(overdriv_cpuB_irq5_w)
{
	/* used only in test mode, to request the checksums of the gfx ROMs */
	overdriv_set_irq(1, 5);
}

static WRITE16_HANDLER(overdriv_cpuB_irq6_w)
{
	/* the CPU A has prepared the shared data of the next frame */
	overdriv_set_irq(1, 6);
}

static WRITE16_HANDLER(overdriv_K053246_w)
{
	/* the DMA of the sprites starts when bit 4 of the register 5 is set */
	if (offset == 2 && ACCESSING_LSB && (data & 0x10) && !(K053246_read_register(5) & 0x10)) {
		UINT16* dst;

		K053247_export_config(&dst, 0, 0, 0, 0);
		memcpy(dst, spriteram16, 0x1000);
	}

	K053246_word_w(offset, data, mem_mask);
}

/**
 * Read the graphics of the road, that is unpacked in memory
 */
static int road_rom_r(int region, int bank, int page, int offset)
{
	int addr = (0x80000 * bank + 0x800 * page + offset / 2) * 2 % memory_region_length(region);
	const UINT8* rom = memory_region(region) + addr;

	return (rom[0] << 4) | rom[1];
}

static READ16_HANDLER(road_rom_0_r)
{
	return road_rom_r(REGION_GFX4, K053250_0_r(6, 0), K053250_0_r(7, 0), offset);
}

static READ16_HANDLER(road_rom_1_r)
{
	return road_rom_r(REGION_GFX5, K053250_1_r(6, 0), K053250_1_r(7, 0), offset);
}

static UINT16* alu_ram;

static UINT16 alu_read_word(unsigned address)
{
	return alu_ram[(address & 0x3fff) >> 1];
}

static void alu_write_word(unsigned address, UINT16 value)
{
	alu_ram[(address & 0x3fff) >> 1] = value;
}

static INT32 alu_read_long(unsigned address)
{
	return ((UINT32)alu_read_word(address) << 16) | alu_read_word(address + 2);
}

static void alu_write_long(unsigned address, UINT32 value)
{
	alu_write_word(address, value >> 16);
	alu_write_word(address + 2, value);
}

/**
 * The result of a division by zero is unknown, zero is a placeholder
 */
static UINT32 alu_divide(INT64 numerator, INT16 denominator)
{
	return denominator ? numerator / denominator : 0;
}

/**
 * Read the cosine from the table prepared by the game, with 256 steps for a full turn
 */
static INT16 alu_cosine(unsigned angle)
{
	angle &= 0xff;
	if (angle > 0x80)
		angle = 0x100 - angle;

	return alu_read_word(0xbe80 + 2 * angle);
}

/**
 * Rotate the X and Z coordinates of a list of points
 */
static void alu_rotate(unsigned address, unsigned stride, unsigned count, unsigned angle)
{
	INT32 cos = alu_cosine(angle);
	INT32 sin = alu_cosine(angle - 0x40);

	for (; count; --count, address += stride) {
		INT16 x = alu_read_word(address + 2);
		INT16 z = alu_read_word(address + 6);

		/* the Q14 normalization is inferred, the rounding needs hardware tests */
		alu_write_word(address + 0x0a, ((INT64)x * cos + (INT64)z * sin) >> 14);
		alu_write_word(address + 0x0c, ((INT64)z * cos - (INT64)x * sin) >> 14);
	}
}

/**
 * Project a list of points on the screen
 */
static void alu_project(unsigned address, unsigned stride, unsigned count)
{
	INT32 focal_length = alu_read_long(0xbf94);

	for (; count; --count, address += stride) {
		INT16 x = alu_read_word(address + 0x0a);
		INT16 y = alu_read_word(address + 0x04);
		INT16 z = alu_read_word(address + 0x0c);

		alu_write_long(address + 0x0e, alu_divide((INT64)x * focal_length, z));
		alu_write_long(address + 0x12, alu_divide((INT64)y * focal_length, z));
	}
}

/**
 * The K053249 has the pinout of the Konami CPU, but its internal program is unavailable.
 * These operations are inferred from the callers and from the geometry routines of the game.
 */
static WRITE16_HANDLER(alu_w)
{
	UINT16 control;
	unsigned address, stride;

	if (!ACCESSING_LSB)
		return;

	control = alu_read_word(0xbf98);
	stride = alu_read_word(0xbffc) & 0xff;
	address = alu_read_word(0xbffe);

	switch (data & 0xff) {
	case 0x18 :
		alu_write_long(0xbfcc, alu_divide((INT64)(INT16)alu_read_word(0xbfc8) * 0x10000, alu_read_word(0xbfca)));
		break;
	case 0x1b :
		alu_write_long(0xbfea, alu_divide(alu_read_long(0xbfe4), alu_read_word(0xbfe8)));
		break;
	case 0x1d :
		alu_rotate(address, stride, control & 0xff, control >> 8);
		break;
	case 0x1e :
		alu_project(address, stride, control & 0xff);
		break;
	default :
		logerror("%06x: unknown K053249 command %02x\n", activecpu_get_pc(), data & 0xff);
		break;
	}
}

static ADDRESS_MAP_START(overdriv_readmem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x03ffff) AM_READ(MRA16_ROM)
	AM_RANGE(0x040000, 0x043fff) AM_READ(MRA16_RAM)
	AM_RANGE(0x080000, 0x080fff) AM_READ(MRA16_RAM)
	AM_RANGE(0x0c0000, 0x0c0001) AM_READ(eeprom_r)
	AM_RANGE(0x0c0002, 0x0c0003) AM_READ(input_port_1_word_r)
	AM_RANGE(0x180000, 0x180001) AM_READ(input_port_2_word_r)
	AM_RANGE(0x1d8000, 0x1d8003) AM_READ(overdriv_sound_0_r) /* K053260 */
	AM_RANGE(0x1e0000, 0x1e0003) AM_READ(overdriv_sound_1_r) /* K053260 */
	AM_RANGE(0x200000, 0x203fff) AM_READ(sharedram_r)
	AM_RANGE(0x210000, 0x210fff) AM_READ(K051316_0_msb_r)
	AM_RANGE(0x218000, 0x218fff) AM_READ(K051316_1_msb_r)
	AM_RANGE(0x220000, 0x220fff) AM_READ(K051316_rom_0_msb_r)
	AM_RANGE(0x228000, 0x228fff) AM_READ(K051316_rom_1_msb_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(overdriv_writemem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x03ffff) AM_WRITE(MWA16_ROM)
	AM_RANGE(0x040000, 0x043fff) AM_WRITE(MWA16_RAM) /* work RAM */
	AM_RANGE(0x080000, 0x080fff) AM_WRITE(paletteram16_xBBBBBGGGGGRRRRR_word_w) AM_BASE(&paletteram16)
	AM_RANGE(0x0e0000, 0x0e0001) AM_WRITE(MWA16_NOP) /* unknown (always 0x30) */
	AM_RANGE(0x100000, 0x10001f) AM_WRITE(ccu_w) /* K053252 (LSB) */
	AM_RANGE(0x140000, 0x140001) AM_WRITE(watchdog_reset16_w)
	AM_RANGE(0x1c0000, 0x1c001f) AM_WRITE(K051316_ctrl_0_msb_w)
	AM_RANGE(0x1c8000, 0x1c801f) AM_WRITE(K051316_ctrl_1_msb_w)
	AM_RANGE(0x1d0000, 0x1d001f) AM_WRITE(K053251_msb_w)
	AM_RANGE(0x1d8000, 0x1d8003) AM_WRITE(K053260_0_lsb_w)
	AM_RANGE(0x1e0000, 0x1e0003) AM_WRITE(K053260_1_lsb_w)
	AM_RANGE(0x1e8000, 0x1e8001) AM_WRITE(overdriv_soundirq_w)
	AM_RANGE(0x1f0000, 0x1f0001) AM_WRITE(cpuA_ctrl_w) /* halt cpu B, coin counter, start lamp, other? */
	AM_RANGE(0x1f8000, 0x1f8001) AM_WRITE(eeprom_w)
	AM_RANGE(0x200000, 0x203fff) AM_WRITE(sharedram_w) AM_BASE(&sharedram)
	AM_RANGE(0x210000, 0x210fff) AM_WRITE(K051316_0_msb_w)
	AM_RANGE(0x218000, 0x218fff) AM_WRITE(K051316_1_msb_w)
	AM_RANGE(0x230000, 0x230001) AM_WRITE(overdriv_cpuB_irq6_w)
	AM_RANGE(0x238000, 0x238001) AM_WRITE(overdriv_cpuB_irq5_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(overdriv_readmem2, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x03ffff) AM_READ(MRA16_ROM)
	AM_RANGE(0x080000, 0x083fff) AM_READ(MRA16_RAM)
	AM_RANGE(0x0c0000, 0x0c3fff) AM_READ(MRA16_RAM)
	AM_RANGE(0x100000, 0x10000f) AM_READ(K053250_0_r)
	AM_RANGE(0x108000, 0x10800f) AM_READ(K053250_1_r)
	AM_RANGE(0x118000, 0x118fff) AM_READ(MRA16_RAM)
	AM_RANGE(0x120000, 0x120001) AM_READ(K053246_word_r)
	AM_RANGE(0x128000, 0x128001) AM_READ(cpuB_ctrl_r)
	AM_RANGE(0x200000, 0x203fff) AM_READ(sharedram_r)
	AM_RANGE(0x208000, 0x20bfff) AM_READ(MRA16_RAM)

	AM_RANGE(0x218000, 0x219fff) AM_READ(road_rom_0_r) /* K053250 #0 gfx ROM read (LSB) */
	AM_RANGE(0x220000, 0x221fff) AM_READ(road_rom_1_r) /* K053250 #1 gfx ROM read (LSB) */
ADDRESS_MAP_END

static ADDRESS_MAP_START(overdriv_writemem2, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x03ffff) AM_WRITE(MWA16_ROM)
	AM_RANGE(0x080000, 0x083fff) AM_WRITE(MWA16_RAM) /* work RAM */
	AM_RANGE(0x0c0000, 0x0c3fff) AM_WRITE(MWA16_RAM) AM_BASE(&overdriv_roadram) /* tables of the two K053250 */
	AM_RANGE(0x100000, 0x10000f) AM_WRITE(K053250_0_w)
	AM_RANGE(0x108000, 0x10800f) AM_WRITE(K053250_1_w)
	AM_RANGE(0x118000, 0x118fff) AM_WRITE(MWA16_RAM) AM_BASE(&spriteram16) /* copied by the DMA of the K053246 */
	AM_RANGE(0x128000, 0x128001) AM_WRITE(cpuB_ctrl_w) /* enable K053247 ROM reading, plus something else */
	AM_RANGE(0x130000, 0x130007) AM_WRITE(overdriv_K053246_w)
	AM_RANGE(0x140000, 0x140001) AM_WRITE(alu_w) /* K053249 */
	AM_RANGE(0x200000, 0x203fff) AM_WRITE(sharedram_w)
	AM_RANGE(0x208000, 0x20bfff) AM_WRITE(MWA16_RAM) AM_BASE(&alu_ram)
ADDRESS_MAP_END

static ADDRESS_MAP_START(overdriv_s_readmem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0201, 0x0201) AM_READ(YM2151_status_port_0_r)
	AM_RANGE(0x0400, 0x042f) AM_READ(K053260_0_r)
	AM_RANGE(0x0600, 0x062f) AM_READ(K053260_1_r)
	AM_RANGE(0x0800, 0x0fff) AM_READ(MRA8_RAM)
	AM_RANGE(0x1000, 0xffff) AM_READ(MRA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(overdriv_s_writemem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0200, 0x0200) AM_WRITE(YM2151_register_port_0_w)
	AM_RANGE(0x0201, 0x0201) AM_WRITE(YM2151_data_port_0_w)
	AM_RANGE(0x0400, 0x042f) AM_WRITE(K053260_0_w)
	AM_RANGE(0x0600, 0x062f) AM_WRITE(K053260_1_w)
	AM_RANGE(0x0800, 0x0fff) AM_WRITE(MWA8_RAM)
	AM_RANGE(0x1000, 0xffff) AM_WRITE(MWA8_ROM)
ADDRESS_MAP_END

INPUT_PORTS_START(overdriv)
	PORT_START
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_TOGGLE
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SPECIAL) /* EEPROM data */
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME(DEF_STR(Service_Mode)) PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_SPECIAL) /* ? */

	PORT_START
	PORT_BIT(0xff, 0x80, IPT_DIAL) PORT_SENSITIVITY(100) PORT_KEYDELTA(50) PORT_RESET
INPUT_PORTS_END

static struct K053260_interface k053260_interface =
{
	REGION_SOUND1
};

static MACHINE_START(overdriv)
{
	vsync_timer = timer_alloc(overdriv_vsync);

	state_save_register_global(cpuB_ctrl);
	state_save_register_global_array(irq_pending);
	state_save_register_global_array(ccu_regs);
	state_save_register_global(ccu_frame);

	return 0;
}

static MACHINE_DRIVER_START(overdriv)

	/* basic machine hardware */
	MDRV_CPU_ADD(M68000, 24000000 / 2) /* 12 MHz */
	MDRV_CPU_PROGRAM_MAP(overdriv_readmem, overdriv_writemem)
	MDRV_CPU_VBLANK_INT(cpuA_interrupt, 1) /* IRQ 5 is the VBLANK, IRQ 4 the CCU frame counter */

	MDRV_CPU_ADD(M68000, 24000000 / 2) /* 12 MHz */
	MDRV_CPU_PROGRAM_MAP(overdriv_readmem2, overdriv_writemem2)
	/* IRQ 4 is the VSYNC, IRQ 5 and 6 are generated by the main CPU */

	MDRV_CPU_ADD(M6809, 3579545 / 2) /* 1.789 MHz?? This might be the right speed, but ROM testing */
	/* takes a little too much (the counter wraps from 0000 to 9999). */
	/* This might just mean that the video refresh rate is less than */
	/* 60 fps, that's how I fixed it for now. */
	MDRV_CPU_PROGRAM_MAP(overdriv_s_readmem, overdriv_s_writemem)

	MDRV_FRAMES_PER_SECOND(6000000.0 / (OVERDRIV_HTOTAL * OVERDRIV_VTOTAL))
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_INTERLEAVE(200)

	MDRV_MACHINE_START(overdriv)
	MDRV_MACHINE_RESET(overdriv)
	MDRV_NVRAM_HANDLER(overdriv)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_HAS_SHADOWS)
	MDRV_SCREEN_SIZE(64 * 8, 32 * 8)
	MDRV_VISIBLE_AREA(13 * 8, (64 - 13) * 8 - 1, 2 * 8, OVERDRIV_VBLANK_START - 1)
	MDRV_PALETTE_LENGTH(2048)

	MDRV_VIDEO_START(overdriv)
	MDRV_VIDEO_UPDATE(overdriv)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(YM2151, 3579545)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)

	MDRV_SOUND_ADD(K053260, 3579545)
	MDRV_SOUND_CONFIG(k053260_interface)
	MDRV_SOUND_ROUTE(0, "left", 0.70)
	MDRV_SOUND_ROUTE(1, "right", 0.70)

	MDRV_SOUND_ADD(K053260, 3579545)
	MDRV_SOUND_CONFIG(k053260_interface)
	MDRV_SOUND_ROUTE(0, "left", 0.70)
	MDRV_SOUND_ROUTE(1, "right", 0.70)
MACHINE_DRIVER_END

ROM_START(overdriv)
	ROM_REGION(0x40000, REGION_CPU1, 0)
	ROM_LOAD16_BYTE("789_n05.d17", 0x00000, 0x20000, CRC(f7885713) SHA1(8e84929dcc6ab889c3e11c450d22c56b183b0198))
	ROM_LOAD16_BYTE("789_n04.b17", 0x00001, 0x20000, CRC(aefe87a6) SHA1(1bdf5a1f4c5e2b84d02b2981b3be91ed2406a1f8))

	ROM_REGION(0x40000, REGION_CPU2, 0)
	ROM_LOAD16_BYTE("789_e09.l10", 0x00000, 0x20000, CRC(46fb7e88) SHA1(f706a76aff9bec64abe6da325cba0715d6e6ed0a))
	ROM_LOAD16_BYTE("789_e08.k10", 0x00001, 0x20000, CRC(24427195) SHA1(48f4f81729acc0e497b40fddbde11242c5c4c573))

	ROM_REGION(0x10000, REGION_CPU3, 0) /* 64k for the audio CPU */
	ROM_LOAD("789_e01.e4", 0x00000, 0x10000, CRC(1085f069) SHA1(27228cedb357ff2e130a4bd6d8aa01cf537e034f))

	ROM_REGION(0x400000, REGION_GFX1, 0) /* graphics (addressable by the CPU) */
	ROM_LOAD("789e12.r1", 0x000000, 0x100000, CRC(14a10fb2) SHA1(03fb9c15514c5ecc2d9ae4a53961c4bbb49cec73)) /* sprites */
	ROM_LOAD("789e13.r4", 0x100000, 0x100000, CRC(6314a628) SHA1(f8a8918998c266109348c77427a7696b503daeb3))
	ROM_LOAD("789e14.r10", 0x200000, 0x100000, CRC(b5eca14b) SHA1(a1c5f5e9cd8bbcfc875e2acb33be024724da63aa))
	ROM_LOAD("789e15.r15", 0x300000, 0x100000, CRC(5d93e0c3) SHA1(d5cb7666c0c28fd465c860c7f9dbb18a7f739a93))

	ROM_REGION(0x020000, REGION_GFX2, 0) /* graphics (addressable by the CPU) */
	ROM_LOAD("789e06.a21", 0x000000, 0x020000, CRC(14a085e6) SHA1(86dad6f223e13ff8af7075c3d99bb0a83784c384)) /* zoom/rotate */

	ROM_REGION(0x020000, REGION_GFX3, 0) /* graphics (addressable by the CPU) */
	ROM_LOAD("789e07.c23", 0x000000, 0x020000, CRC(8a6ceab9) SHA1(1a52b7361f71a6126cd648a76af00223d5b25c7a)) /* zoom/rotate */

	ROM_REGION(0x180000, REGION_GFX4, 0) /* NOTE: region must be 2xROM size for unpacking */
	ROM_LOAD("789e18.p22", 0x000000, 0x040000, CRC(985a4a75) SHA1(b726166c295be6fbec38a9d11098cc4a4a5de456)) /* 053250 #0 */
	ROM_LOAD("789e19.r22", 0x040000, 0x040000, CRC(15c54ea2) SHA1(5b10bd28e48e51613359820ba8c75d4a91c2d322))
	ROM_LOAD("789e20.s22", 0x080000, 0x040000, CRC(ea204acd) SHA1(52b8c30234eaefcba1074496028a4ac2bca48e95))

	ROM_REGION(0x100000, REGION_GFX5, 0) /* NOTE: region must be 2xROM size for unpacking */
	ROM_LOAD("789e17.p17", 0x000000, 0x040000, CRC(04c07248) SHA1(873445002cbf90c9fc5a35bf4a8f6c43193ee342)) /* 053250 #1 */
	ROM_LOAD("789e16.p12", 0x040000, 0x040000, CRC(9348dee1) SHA1(367193373e28962b5b0e54cc15d68ed88ab83f12))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* 053260 samples */
	ROM_LOAD("789e03.j1", 0x000000, 0x100000, CRC(51ebfebe) SHA1(17f0c23189258e801f48d5833fe934e7a48d071b))
	ROM_LOAD("789e02.f1", 0x100000, 0x100000, CRC(bdd3b5c6) SHA1(412332d64052c0a3714f4002c944b0e7d32980a4))
ROM_END

ROM_START(overdriva)
	ROM_REGION(0x40000, REGION_CPU1, 0)
	ROM_LOAD16_BYTE("2.d17", 0x00000, 0x20000, CRC(77f18f3f) SHA1(a8c91435573c7851a7864d07eeacfb2f142abbe2))
	ROM_LOAD16_BYTE("1.b17", 0x00001, 0x20000, CRC(4f44e6ad) SHA1(9fa871f55e6b2ec353dd979ded568cd9da83f5d6))

	ROM_REGION(0x40000, REGION_CPU2, 0)
	ROM_LOAD16_BYTE("789_e09.l10", 0x00000, 0x20000, CRC(46fb7e88) SHA1(f706a76aff9bec64abe6da325cba0715d6e6ed0a))
	ROM_LOAD16_BYTE("789_e08.k10", 0x00001, 0x20000, CRC(24427195) SHA1(48f4f81729acc0e497b40fddbde11242c5c4c573))

	ROM_REGION(0x10000, REGION_CPU3, 0) /* 64k for the audio CPU */
	ROM_LOAD("789_e01.e4", 0x00000, 0x10000, CRC(1085f069) SHA1(27228cedb357ff2e130a4bd6d8aa01cf537e034f))

	ROM_REGION(0x400000, REGION_GFX1, 0) /* graphics (addressable by the CPU) */
	ROM_LOAD("789e12.r1", 0x000000, 0x100000, CRC(14a10fb2) SHA1(03fb9c15514c5ecc2d9ae4a53961c4bbb49cec73)) /* sprites */
	ROM_LOAD("789e13.r4", 0x100000, 0x100000, CRC(6314a628) SHA1(f8a8918998c266109348c77427a7696b503daeb3))
	ROM_LOAD("789e14.r10", 0x200000, 0x100000, CRC(b5eca14b) SHA1(a1c5f5e9cd8bbcfc875e2acb33be024724da63aa))
	ROM_LOAD("789e15.r15", 0x300000, 0x100000, CRC(5d93e0c3) SHA1(d5cb7666c0c28fd465c860c7f9dbb18a7f739a93))

	ROM_REGION(0x020000, REGION_GFX2, 0) /* graphics (addressable by the CPU) */
	ROM_LOAD("789e06.a21", 0x000000, 0x020000, CRC(14a085e6) SHA1(86dad6f223e13ff8af7075c3d99bb0a83784c384)) /* zoom/rotate */

	ROM_REGION(0x020000, REGION_GFX3, 0) /* graphics (addressable by the CPU) */
	ROM_LOAD("789e07.c23", 0x000000, 0x020000, CRC(8a6ceab9) SHA1(1a52b7361f71a6126cd648a76af00223d5b25c7a)) /* zoom/rotate */

	ROM_REGION(0x180000, REGION_GFX4, 0) /* NOTE: region must be 2xROM size for unpacking */
	ROM_LOAD("789e18.p22", 0x000000, 0x040000, CRC(985a4a75) SHA1(b726166c295be6fbec38a9d11098cc4a4a5de456)) /* 053250 #0 */
	ROM_LOAD("789e19.r22", 0x040000, 0x040000, CRC(15c54ea2) SHA1(5b10bd28e48e51613359820ba8c75d4a91c2d322))
	ROM_LOAD("789e20.s22", 0x080000, 0x040000, CRC(ea204acd) SHA1(52b8c30234eaefcba1074496028a4ac2bca48e95))

	ROM_REGION(0x100000, REGION_GFX5, 0) /* NOTE: region must be 2xROM size for unpacking */
	ROM_LOAD("789e17.p17", 0x000000, 0x040000, CRC(04c07248) SHA1(873445002cbf90c9fc5a35bf4a8f6c43193ee342)) /* 053250 #1 */
	ROM_LOAD("789e16.p12", 0x040000, 0x040000, CRC(9348dee1) SHA1(367193373e28962b5b0e54cc15d68ed88ab83f12))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* 053260 samples */
	ROM_LOAD("789e03.j1", 0x000000, 0x100000, CRC(51ebfebe) SHA1(17f0c23189258e801f48d5833fe934e7a48d071b))
	ROM_LOAD("789e02.f1", 0x100000, 0x100000, CRC(bdd3b5c6) SHA1(412332d64052c0a3714f4002c944b0e7d32980a4))
ROM_END

static DRIVER_INIT(overdriv)
{
	konami_rom_deinterleave_4(REGION_GFX1);
	K053250_unpack_pixels(REGION_GFX4);
	K053250_unpack_pixels(REGION_GFX5);
}

GAME(1990, overdriv, 0, overdriv, overdriv, overdriv, ROT90, "Konami", "Over Drive (set 1)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1990, overdriva, overdriv, overdriv, overdriv, overdriv, ROT90, "Konami", "Over Drive (set 2)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)

