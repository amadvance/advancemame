// license:BSD-3-Clause
// copyright-holders:Dirk Best
/*
 * SNES bootlegs controlled by an MCS-51 core
 *
 * The following systems are dumped:
 * - Fatal Fury Special
 * - Mortal Kombat 3
 * - 1993 4 Slot board (two different BIOS versions)
 * - 1994 4 Slot board
 * - 4 Slot board with built-in NBA Jam
 *
 * Dumper's notes for MK3:
 * "Ok can confirm with this style the MCU provides an overlay similar to the "NBA jam 4 slot" snes bootlegs.
 * I have an onscreen insert coin display from the MCU but the underlying snes hardware is dead so actual game is not running."
 */

/*
 * Differences from MAME:
 * - Only Mortal Kombat 3 and Killer Instinct are included. The 4 slot
 *   switchers are utilities and Fatal Fury Special does not work in MAME.
 * - The SNES is emulated by the old SNES core, with a 256 pixels wide
 *   screen, and the overlay is drawn at the same resolution.
 * - The MCU bus watcher compares the addresses in the SNES read handlers
 *   instead of installing memory taps, and does not see the reads of the
 *   work RAM at 0x7e0000-0x7fffff.
 * - The SNES PPU is not reset when the MCU releases the SNES reset, the
 *   game program initializes it.
 * - The CPUs are interleaved 1200 times per frame instead of using a
 *   perfect quantum on the 65816.
 */

#include "driver.h"
#include "includes/snes.h"
#include "cpu/i8051/i8051.h"
#include "sound/custom.h"
#include "sound/dac.h"

#define MCU_CPU 2

extern DRIVER_INIT(snes_hirom);

static UINT8* overlay_vram;
static UINT16 overlay_vram_address;
static UINT8 mcu_p1, mcu_p3;
static UINT8 mk3_controller, mk3_controller_aux;
static int overlay_start;
static UINT8 overlay_y;
static pen_t overlay_pen;
static int mcu_vblank, mcu_hblank;

/* MCU watcher of the SNES bus, it reports when the SNES reads a programmed address */
static int watch_active;
static int watch_tap_active[4];
static UINT32 watch_offset[4];
static UINT32 watch_offset_latch[4];
static int watch_status[4];

static void watch_check(UINT32 address)
{
	int n;

	for (n = 0; n < 4; ++n) {
		if (watch_tap_active[n] && watch_offset_latch[n] == address) {
			watch_status[n] = 1;
			watch_tap_active[n] = 0;
		}
	}
	watch_active = watch_tap_active[0] | watch_tap_active[1] | watch_tap_active[2] | watch_tap_active[3];
}

static READ8_HANDLER(snesb51_r_bank1)
{
	if (watch_active)
		watch_check(offset);
	return snes_r_bank1(offset);
}

static READ8_HANDLER(snesb51_r_bank2)
{
	if (watch_active)
		watch_check(0x300000 + offset);
	return snes_r_bank2(offset);
}

static READ8_HANDLER(snesb51_r_bank3)
{
	if (watch_active)
		watch_check(0x400000 + offset);
	return snes_r_bank3(offset);
}

static READ8_HANDLER(snesb51_r_bank4)
{
	if (watch_active)
		watch_check(0x800000 + offset);
	return snes_r_bank4(offset);
}

static UINT8 watch_ack(int n)
{
	watch_tap_active[n] = 1;
	watch_offset_latch[n] = watch_offset[n];
	watch_status[n] = 0;
	watch_active = 1;
	return 0xff;
}

static void watch_w(int n, UINT8 data)
{
	watch_offset[n] = (data << 16) | (watch_offset[n] >> 8);
}

static READ8_HANDLER(watch_ack0_r)
{
	return watch_ack(0);
}

static READ8_HANDLER(watch_ack1_r)
{
	return watch_ack(1);
}

static READ8_HANDLER(watch_ack2_r)
{
	return watch_ack(2);
}

static READ8_HANDLER(watch_ack3_r)
{
	return watch_ack(3);
}

static WRITE8_HANDLER(watch0_w)
{
	watch_w(0, data);
}

static WRITE8_HANDLER(watch1_w)
{
	watch_w(1, data);
}

static WRITE8_HANDLER(watch2_w)
{
	watch_w(2, data);
}

static WRITE8_HANDLER(watch3_w)
{
	watch_w(3, data);
}

static READ8_HANDLER(mcu_status_r)
{
	return (readinputportbytag("MCU") & 0xc3) | (watch_status[0] << 2) | (watch_status[1] << 3) | (watch_status[2] << 4) | (watch_status[3] << 5);
}

static WRITE8_HANDLER(mk3_sound_ctrl_w)
{
	/* bit 1 mutes the audio, which is unmuted after inserting a coin */
	float gain = (data & 0x02) ? 0.0 : 1.0;

	sndti_set_output_gain(SOUND_CUSTOM, 0, 0, gain);
	sndti_set_output_gain(SOUND_CUSTOM, 0, 1, gain);
}

static WRITE8_HANDLER(vram_address_high_w)
{
	overlay_vram_address = ((data & 0x1f) << 8) | (overlay_vram_address & 0x00ff);
}

static WRITE8_HANDLER(vram_address_low_w)
{
	overlay_vram_address = (overlay_vram_address & 0xff00) | data;
}

static WRITE8_HANDLER(vram_w)
{
	overlay_vram[overlay_vram_address] = data;
}

static WRITE8_HANDLER(mk3_controller_w)
{
	/* bit 7 player 2 start, bit 3 player 1 start */
	mk3_controller = data;
}

static WRITE8_HANDLER(mk3_controller_aux_w)
{
	/* bit 5 player 1 down */
	mk3_controller_aux = data;
}

static WRITE8_HANDLER(mk3_overlay_color_w)
{
	/* bits 7-2 overlay color in the rrbbgg format */
	int r = (data >> 6) & 3;
	int b = (data >> 4) & 3;
	int g = (data >> 2) & 3;

	/* the SNES palette is BGR555 */
	overlay_pen = Machine->pens[((r * 0x55) >> 3) | (((g * 0x55) >> 3) << 5) | (((b * 0x55) >> 3) << 10)];
}

static READ8_HANDLER(mcu_p1_r)
{
	return readinputportbytag("START") & mcu_p1;
}

static WRITE8_HANDLER(mcu_p1_w)
{
	/*
	 * bit 7 screen overlay active
	 * bit 4 player 2 start to snes
	 * bit 3 player 1 start to snes
	 * bit 2 player 2 panel start
	 * bit 1 player 1 panel start
	 */

	/* enable the overlay on the 1->0 transition */
	if ((mcu_p1 & 0x80) && !(data & 0x80))
		overlay_start = 1;

	mcu_p1 = data;
}

static READ8_HANDLER(mcu_p3_r)
{
	/* the asserted INT0 (vblank) and T0 (hblank) inputs read as low pins, polled by the MCU */
	return mcu_p3 & (mcu_vblank ? ~0x04 : 0xff) & (mcu_hblank ? ~0x10 : 0xff);
}

static WRITE8_HANDLER(mcu_p3_w)
{
	/* bit 3 resets the snes, bits 1-0 generate the mcu audio (insert coin sound) */
	if ((mcu_p3 ^ data) & 0x08) {
		cpunum_set_input_line(0, INPUT_LINE_RESET, (data & 0x08) ? ASSERT_LINE : CLEAR_LINE);
		cpunum_set_input_line(1, INPUT_LINE_RESET, (data & 0x08) ? ASSERT_LINE : CLEAR_LINE);
	}

	DAC_data_w(0, (data & 0x03) * 0x55);

	mcu_p3 = data;
}

static UINT32 mk3_controller_r(void* param)
{
	int n = (int)(FPTR)param >> 1;
	UINT16 data = 0;

	/* controller enabled? */
	if (!((mk3_controller >> (3 + n * 4)) & 1))
		data = readinputportbytag(n ? "P2" : "P1");

	/* start buttons */
	if (!((mcu_p1 >> (3 + n)) & 1))
		data |= 0x1000;

	/* down button: kinstsnes can automatically push it to select 2 player mode */
	if (n == 0 && !(mk3_controller_aux & 0x20))
		data |= 0x0400;

	return ((FPTR)param & 1) ? data >> 8 : data & 0xff;
}

static void snesb51_hblank(int state)
{
	/* the MCU counts the scanlines with the hblank on T0 */
	mcu_hblank = state;
	cpunum_set_input_line(MCU_CPU, I8051_T0_LINE, state ? ASSERT_LINE : CLEAR_LINE);

	if (!state) {
		int vblank = snes_ppu.beam.current_vert >= snes_ppu.beam.last_visible_line;
		if (vblank != mcu_vblank) {
			mcu_vblank = vblank;
			cpunum_set_input_line(MCU_CPU, I8051_INT0_LINE, vblank ? ASSERT_LINE : CLEAR_LINE);
		}
	}
}

static VIDEO_UPDATE(snesb51)
{
	int x, y;

	if (overlay_start) {
		overlay_y = (overlay_vram_address & 0xff) + 1;
		overlay_start = 0;
	}

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		rectangle line = *cliprect;

		line.min_y = y;
		line.max_y = y;
		video_update_snes(screen, bitmap, &line);

		if (!(mcu_p1 & 0x80)) {
			UINT16* dst = (UINT16*)bitmap->line[y];
			for (x = cliprect->min_x; x <= cliprect->max_x; ++x)
				if ((overlay_vram[((x >> 3) << 8) | overlay_y] >> (~x & 7)) & 1)
					dst[x] = overlay_pen;
			++overlay_y;
		}
	}
}

static ADDRESS_MAP_START(snesb51_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x000000, 0x2fffff) AM_READWRITE(snesb51_r_bank1, snes_w_bank1) /* I/O and ROM (repeats for each bank) */
	AM_RANGE(0x300000, 0x3fffff) AM_READWRITE(snesb51_r_bank2, snes_w_bank2) /* I/O and ROM (repeats for each bank) */
	AM_RANGE(0x400000, 0x5fffff) AM_READWRITE(snesb51_r_bank3, MWA8_ROM) /* ROM (and reserved in Mode 20) */
	AM_RANGE(0x600000, 0x6fffff) AM_READWRITE(snes_r_bank6, snes_w_bank6) /* used by Mode 20 DSP-1 */
	AM_RANGE(0x700000, 0x77ffff) AM_READWRITE(snes_r_sram, snes_w_sram) /* 256KB Mode 20 save ram + reserved from 0x8000 - 0xffff */
	AM_RANGE(0x7e0000, 0x7fffff) AM_RAM /* 8KB Low RAM, 24KB High RAM, 96KB Expanded RAM */
	AM_RANGE(0x800000, 0xffffff) AM_READWRITE(snesb51_r_bank4, snes_w_bank4) /* Mirror and ROM */
ADDRESS_MAP_END

static READ8_HANDLER(spc_ram_100_r)
{
	return spc_ram_r(offset + 0x100);
}

static WRITE8_HANDLER(spc_ram_100_w)
{
	spc_ram_w(offset + 0x100, data);
}

static ADDRESS_MAP_START(spc_mem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x00ef) AM_READWRITE(spc_ram_r, spc_ram_w) AM_BASE(&spc_ram) /* lower 32k ram */
	AM_RANGE(0x00f0, 0x00ff) AM_READWRITE(spc_io_r, spc_io_w) /* spc io */
	AM_RANGE(0x0100, 0xffff) AM_WRITE(spc_ram_100_w)
	AM_RANGE(0x0100, 0xffbf) AM_READ(spc_ram_100_r)
	AM_RANGE(0xffc0, 0xffff) AM_READ(spc_ipl_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(mcu_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x0fff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(mk3_mcu_data_map, ADDRESS_SPACE_DATA, 8)
	AM_RANGE(0x8000, 0x8000) AM_READ(mcu_status_r)
	AM_RANGE(0x8200, 0x8200) AM_READ(watch_ack0_r)
	AM_RANGE(0x8401, 0x8401) AM_WRITE(mk3_sound_ctrl_w)
	AM_RANGE(0x8600, 0x8600) AM_READ(watch_ack1_r)
	AM_RANGE(0x8800, 0x8800) AM_WRITE(watch0_w)
	AM_RANGE(0x8c00, 0x8c00) AM_WRITE(vram_address_high_w)
	AM_RANGE(0x8e00, 0x8e00) AM_WRITE(vram_address_low_w)
	AM_RANGE(0x9000, 0x9000) AM_WRITE(mk3_controller_w)
	AM_RANGE(0xa000, 0xa000) AM_WRITE(vram_w)
	AM_RANGE(0xb000, 0xb000) AM_WRITE(mk3_overlay_color_w)
	AM_RANGE(0xc000, 0xc000) AM_READ(watch_ack2_r)
	AM_RANGE(0xd000, 0xd000) AM_READ(watch_ack3_r)
	AM_RANGE(0xd200, 0xd200) AM_READ(input_port_12_r)
	AM_RANGE(0xd400, 0xd400) AM_READ(input_port_13_r)
	AM_RANGE(0xd600, 0xd600) AM_WRITE(watch2_w)
	AM_RANGE(0xda00, 0xda00) AM_WRITE(watch3_w)
	AM_RANGE(0xe000, 0xe000) AM_WRITE(watch1_w)
	AM_RANGE(0xf000, 0xf000) AM_WRITE(mk3_controller_aux_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(mcu_io_map, ADDRESS_SPACE_IO, 8)
	AM_RANGE(0x01, 0x01) AM_READWRITE(mcu_p1_r, mcu_p1_w)
	AM_RANGE(0x03, 0x03) AM_READWRITE(mcu_p3_r, mcu_p3_w)
ADDRESS_MAP_END

#define SNESB51_PAD(player) \
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("P" #player " Button B") PORT_PLAYER(player) \
	PORT_BIT(0x4000, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("P" #player " Button Y") PORT_PLAYER(player) \
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP) PORT_PLAYER(player) \
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN) PORT_PLAYER(player) \
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT) PORT_PLAYER(player) \
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_PLAYER(player) \
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("P" #player " Button A") PORT_PLAYER(player) \
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_NAME("P" #player " Button X") PORT_PLAYER(player) \
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON6) PORT_NAME("P" #player " Button L") PORT_PLAYER(player) \
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("P" #player " Button R") PORT_PLAYER(player)

INPUT_PORTS_START(mk3snes)
	/* ports 0-7 are read by the snes core as the low and high bytes of the four joypads */
	PORT_START_TAG("JOY1L")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(mk3_controller_r, 0)
	PORT_START_TAG("JOY1H")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(mk3_controller_r, 1)
	PORT_START_TAG("JOY2L")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(mk3_controller_r, 2)
	PORT_START_TAG("JOY2H")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(mk3_controller_r, 3)
	PORT_START_TAG("JOY3L")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START_TAG("JOY3H")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START_TAG("JOY4L")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START_TAG("JOY4H")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P1")
	SNESB51_PAD(1)

	PORT_START_TAG("P2")
	SNESB51_PAD(2)

	PORT_START_TAG("MCU")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_COIN1)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_COIN2)
	PORT_BIT(0xfc, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("START")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_START1) PORT_NAME("P1 Panel Start")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_START2) PORT_NAME("P2 Panel Start")
	PORT_BIT(0xf9, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("DSW1")
	PORT_DIPNAME(0x01, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW1:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW1:2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x1c, 0x0c, DEF_STR(Coin_A)) PORT_DIPLOCATION("DSW1:3,4,5")
	PORT_DIPSETTING(0x18, "10 Coins/1 Credit")
	PORT_DIPSETTING(0x14, DEF_STR(5C_1C))
	PORT_DIPSETTING(0x10, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x0c, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x1c, DEF_STR(1C_1C)) /* duplicate */
	PORT_DIPSETTING(0x08, DEF_STR(1C_2C))
	PORT_DIPSETTING(0x04, DEF_STR(1C_5C))
	PORT_DIPSETTING(0x00, "1 Coin/10 Credits")
	PORT_DIPNAME(0xe0, 0x60, DEF_STR(Coin_B)) PORT_DIPLOCATION("DSW1:6,7,8")
	PORT_DIPSETTING(0xc0, "10 Coins/1 Credit")
	PORT_DIPSETTING(0xa0, DEF_STR(5C_1C))
	PORT_DIPSETTING(0x80, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x60, DEF_STR(1C_1C))
	PORT_DIPSETTING(0xe0, DEF_STR(1C_1C)) /* duplicate */
	PORT_DIPSETTING(0x40, DEF_STR(1C_2C))
	PORT_DIPSETTING(0x20, DEF_STR(1C_5C))
	PORT_DIPSETTING(0x00, "1 Coin/10 Credits")

	PORT_START_TAG("DSW2")
	PORT_DIPNAME(0x01, 0x01, "Game Program") PORT_DIPLOCATION("DSW2:1")
	PORT_DIPSETTING(0x00, "Killer Instinct")
	PORT_DIPSETTING(0x01, "Mortal Kombat 3")
	PORT_DIPNAME(0x02, 0x00, "Test/Free Play?") PORT_DIPLOCATION("DSW2:2")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x02, DEF_STR(On)) /* enables controllers without coining up */
	PORT_DIPNAME(0x04, 0x04, DEF_STR(Unused)) PORT_DIPLOCATION("DSW2:3")
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Unused)) PORT_DIPLOCATION("DSW2:4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x70, 0x00, "Time Limit") PORT_DIPLOCATION("DSW2:5,6,7")
	PORT_DIPSETTING(0x00, "3 Minutes")
	PORT_DIPSETTING(0x10, "5 Minutes")
	PORT_DIPSETTING(0x20, "7 Minutes")
	PORT_DIPSETTING(0x30, "9 Minutes")
	PORT_DIPSETTING(0x40, "11 Minutes")
	PORT_DIPSETTING(0x50, "13 Minutes")
	PORT_DIPSETTING(0x60, "15 Minutes")
	PORT_DIPSETTING(0x70, "17 Minutes")
	PORT_DIPNAME(0x80, 0x80, "Time Limit Enable") PORT_DIPLOCATION("DSW2:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
INPUT_PORTS_END

INPUT_PORTS_START(kinstsnes)
	PORT_INCLUDE(mk3snes)

	PORT_MODIFY("DSW2")
	PORT_DIPNAME(0x01, 0x00, "Game Program") PORT_DIPLOCATION("DSW2:1")
	PORT_DIPSETTING(0x00, "Killer Instinct")
	PORT_DIPSETTING(0x01, "Mortal Kombat 3")
INPUT_PORTS_END

static struct CustomSound_interface snes_sound_interface =
{ snes_sh_start };

static const gfx_decode gfxdecodeinfo[] =
{
	{ -1 } /* end of array */
};

static PALETTE_INIT(snes)
{
	int i, r, g, b;

	for (i = 0; i < 32768; ++i) {
		r = (i & 0x1f) << 3;
		g = ((i >> 5) & 0x1f) << 3;
		b = ((i >> 10) & 0x1f) << 3;
		palette_set_color(i, r, g, b);
	}

	/* the colortable can be black */
	for (i = 0; i < 256; ++i)
		colortable[i] = 0;
}

void snes_sound_state_save_register(void);

static MACHINE_START(snesb51)
{
	overlay_vram = auto_malloc(0x2000);
	memset(overlay_vram, 0, 0x2000);

	state_save_register_global_pointer(overlay_vram, 0x2000);

	state_save_register_global(overlay_vram_address);
	state_save_register_global(mcu_p1);
	state_save_register_global(mcu_p3);
	state_save_register_global(mk3_controller);
	state_save_register_global(mk3_controller_aux);
	state_save_register_global(overlay_start);
	state_save_register_global(overlay_y);
	state_save_register_global(overlay_pen);
	state_save_register_global(mcu_vblank);
	state_save_register_global(mcu_hblank);
	state_save_register_global(watch_active);
	state_save_register_global_array(watch_tap_active);
	state_save_register_global_array(watch_offset);
	state_save_register_global_array(watch_offset_latch);
	state_save_register_global_array(watch_status);

	snes_sound_state_save_register();

	return machine_start_snes();
}

static MACHINE_RESET(snesb51)
{
	machine_reset_snes();

	mcu_p1 = 0xff;
	mcu_p3 = 0xff;
	mk3_controller = 0xff;
	mk3_controller_aux = 0xff;
	overlay_start = 0;
	overlay_y = 0;
	overlay_pen = Machine->pens[0x7fff];
	mcu_vblank = 0;
	mcu_hblank = 0;

	watch_active = 0;
	memset(watch_tap_active, 0, sizeof(watch_tap_active));
	memset(watch_offset, 0, sizeof(watch_offset));
	memset(watch_offset_latch, 0, sizeof(watch_offset_latch));
	memset(watch_status, 0, sizeof(watch_status));
}

static MACHINE_DRIVER_START(mk3snes)
	/* basic machine hardware */
	MDRV_CPU_ADD_TAG("main", G65816, 3580000) /* 2.68Mhz, also 3.58Mhz */
	MDRV_CPU_PROGRAM_MAP(snesb51_map, 0)

	/* audio CPU */
	MDRV_CPU_ADD_TAG("sound", SPC700, 2048000 / 2) /* 2.048 Mhz, but internal divider */
	MDRV_CPU_PROGRAM_MAP(spc_mem, 0)
	MDRV_CPU_VBLANK_INT(NULL, 0)

	MDRV_CPU_ADD_TAG("mcu", I8751, 12000000)
	MDRV_CPU_PROGRAM_MAP(mcu_map, 0)
	MDRV_CPU_DATA_MAP(mk3_mcu_data_map, 0)
	MDRV_CPU_IO_MAP(mcu_io_map, 0)

	MDRV_FRAMES_PER_SECOND(60)
	/*
	 * Mortal Kombat 3 loses an APU handshake with longer timeslices: the SPC700 echoes
	 * a command and overwrites the echo about 36 usec later, before the 65816 polls it
	 */
	MDRV_INTERLEAVE(1200)

	MDRV_MACHINE_START(snesb51)
	MDRV_MACHINE_RESET(snesb51)

	/* video hardware */
	MDRV_VIDEO_START(generic_bitmapped)
	MDRV_VIDEO_UPDATE(snesb51)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(SNES_SCR_WIDTH * 2, SNES_SCR_HEIGHT * 2)
	MDRV_VISIBLE_AREA(0, SNES_SCR_WIDTH - 1, 0, 224)
	MDRV_GFXDECODE(gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(32768)
	MDRV_COLORTABLE_LENGTH(257)
	MDRV_PALETTE_INIT(snes)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(snes_sound_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.00)
	MDRV_SOUND_ROUTE(1, "right", 1.00)

	/* unverified weights */
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 0.25)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "right", 0.25)
MACHINE_DRIVER_END

static DRIVER_INIT(snesb51)
{
	snes_hblank_callback = snesb51_hblank;
	init_snes_hirom();
}

/* this is identical to the SNES release apart from a single byte */
ROM_START(mk3snes)
	ROM_REGION(0x400000, REGION_USER3, 0)
	ROM_LOAD("5.u5", 0x000000, 0x080000, CRC(c21ee1ac) SHA1(12fc526e39b0b998b39d558fbe5660e72c7fad14))
	ROM_LOAD("6.u6", 0x080000, 0x080000, CRC(0e064323) SHA1(a11175516892beb862c7cc1e186034ef1b55ee8f))
	ROM_LOAD("7.u7", 0x100000, 0x080000, CRC(7db6b7be) SHA1(a7653c04f5321fd83062425a492c7ed0a4f1fdb0))
	ROM_LOAD("8.u8", 0x180000, 0x080000, CRC(28771750) SHA1(d6c469ca2640935b6687f5bf5f6e85275157abb0))
	ROM_LOAD("1.u1", 0x200000, 0x080000, CRC(4cab6332) SHA1(3c417ba6d35532b4e2ca9ae4a3b730c589d26aee))
	ROM_LOAD("2.u2", 0x280000, 0x080000, CRC(0327999b) SHA1(dc6bb11a925e893453e0e5e5d88b8ace8d6cf859))
	ROM_LOAD("3.u3", 0x300000, 0x080000, CRC(229af2de) SHA1(1bbb02aec08afab979ffbe4b68a48dc4cc923f73))
	/* this ROM has 1 byte changed compared to the SNES cartridge, confirmed on 2 different PCBs */
	ROM_LOAD("4.u4", 0x380000, 0x080000, CRC(b51930d9) SHA1(220f00d64809a6218015a738e53f11d8dc81578f))

	ROM_REGION(0x1000, REGION_CPU3, 0)
	ROM_LOAD("d87c51.u9", 0x0000, 0x1000, CRC(f447620a) SHA1(ac0d78c7b339f13d5f96a6727a0f2147158697f9))

	ROM_REGION(0x100, REGION_USER5, 0)
	ROM_LOAD("spc700.rom", 0x00, 0x40, CRC(44bb3a40) SHA1(97e352553e94242ae823547cd853eecda55c20f0))

	ROM_REGION(0x800, REGION_USER6, ROMREGION_ERASEFF)
ROM_END

ROM_START(kinstsnes)
	ROM_REGION(0x400000, REGION_USER3, 0)
	ROM_LOAD("5.u5", 0x000000, 0x080000, CRC(8212bf7f) SHA1(d52b581f5ec29638b373678b3eac692822c5065e))
	ROM_LOAD("6.u6", 0x080000, 0x080000, CRC(39f2dad2) SHA1(2fa3cb2cd4c984484367bce443c526c399e3efec))
	ROM_LOAD("7.u7", 0x100000, 0x080000, CRC(972b6ba9) SHA1(3f85921b4806b0f3959fa20176a985d2621907d8))
	ROM_LOAD("8.u8", 0x180000, 0x080000, CRC(6d1b3a01) SHA1(3dc26e5e508242330971847d6d132a4742646f4f))
	ROM_LOAD("1.u1", 0x200000, 0x080000, CRC(462362da) SHA1(448f5a363680e2deba0d75935f18eb431d11d151))
	ROM_LOAD("2.u2", 0x280000, 0x080000, CRC(3eaf9f96) SHA1(7c79af81fb16e6aef702af269de9d0411df5be68))
	ROM_LOAD("3.u3", 0x300000, 0x080000, CRC(05f37f39) SHA1(2b4d3c117bb0188620cc3890a7b3a135922d2369))
	ROM_LOAD("4.u4", 0x380000, 0x080000, CRC(7151f37d) SHA1(37106e06fa8c3016d8b03f5272905a3a555729b9))

	/* taken from mk3snes, but likely correct */
	ROM_REGION(0x1000, REGION_CPU3, 0)
	ROM_LOAD("d87c51.u9", 0x0000, 0x1000, BAD_DUMP CRC(f447620a) SHA1(ac0d78c7b339f13d5f96a6727a0f2147158697f9))

	ROM_REGION(0x100, REGION_USER5, 0)
	BIOS_LOAD("s_smp", "spc700.rom", 0, 0x40, CRC(44bb3a40) SHA1(97e352553e94242ae823547cd853eecda55c20f0))

	ROM_REGION(0x800, REGION_USER6, ROMREGION_ERASEFF)
ROM_END

GAME(199 ? , mk3snes, 0, mk3snes, mk3snes, snesb51, ROT0, "bootleg", "Mortal Kombat 3 (SNES bootleg with overlay)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(199 ? , kinstsnes, 0, mk3snes, kinstsnes, snesb51, ROT0, "bootleg", "Killer Instinct (SNES bootleg with overlay)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)

