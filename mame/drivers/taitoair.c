// license:LGPL-2.1+
// copyright-holders:Angelo Salese, Olivier Galibert
/*
 * Taito Air System
 *
 * Midnight Landing        *** not dumped, 1987? ***
 * Top Landing             (c) 1988 Taito
 * Air Inferno             (c) 1990 Taito
 *
 * (Thanks to Raine team for their preliminary drivers)
 *
 * Controls:
 *
 *     P2 y analogue = throttle
 *     P1 analogue = pitch/yaw control
 *
 * Can someone with flight sim stick confirm this is sensible.
 * I think we need OSD display for P1 l/r.
 *
 * System specs    (from TaitoH: incorrect!)
 *
 *  CPU   : MC68000 (12 MHz) x 1, Z80 (4 MHz?, sound CPU) x 1
 *  Sound : YM2610, YM3016?
 *  OSC   : 20.000 MHz, 8.000 MHz, 24.000 MHz
 *  Chips : TC0070RGB (Palette?)
 *          TC0220IOC (Input)
 *          TC0140SYT (Sound communication)
 *          TC0130LNB (???)
 *          TC0160ROM (???)
 *          TC0080VCO (Video?)
 *
 * From Ainferno readme
 *
 * Location     Type       File ID
 * CPU IC5       9016*     C45-01
 * CPU IC4       9016*     C45-02
 * CPU IC3       9016*     C45-03
 * CPU IC2       9016*     C45-04
 * CPU IC1       9016*     C45-05
 * CPU IC31      9016*     C45-06
 * VID IC28     27C010     C45-11
 * VID IC29     27C010     C45-12
 * VID IC30     27C010     C45-13
 * VID IC31     27C010     C45-14
 * VID IC40     27C010     C45-15
 * VID IC41     27C010     C45-16
 * VID IC42     27C010     C45-17
 * VID IC43     27C010     C45-18
 * CPU IC14     27C010     C45-20
 * CPU IC42     27C010     C45-21
 * CPU IC43     27C010     C45-22
 * CPU IC43     27C010     C45-23
 * CPU IC6      LH5763     C45-24
 * CPU IC35     LH5763     C45-25
 * CPU IC13     27C010     C45-28
 *
 * VID IC6    PAL16L8B     C45-07
 * VID IC62   PAL16L8B     C45-08
 * VID IC63   PAL16L8B     C45-09
 * VID IC2    PAL20L8B     C45-10
 * CPU IC76   PAL16L8B     C45-26
 * CPU IC114  PAL16L8B     C45-27
 * CPU IC60   PAL20L8B     B62-02
 * CPU IC62   PAL20L8B     B62-03
 * CPU IC63   PAL20L8B     B62-04
 * CPU IC82   PAL16L8B     B62-07
 * VID IC23   PAL16L8B     B62-08
 * VID IC26   PAL16L8B     B62-11
 * VID IC27   PAL16L8B     B62-12
 *
 * Notes:  CPU - CPU PCB      K1100586A  M4300186A
 *         VID - Video PCB    K1100576A  M4300186A
 *
 * Known TC0080VCO issues  (from TaitoH driver)
 *
 *  - Y coordinate of sprite zooming is non-linear, so currently implemented
 *    hand-tuned value and this is used for only Record Breaker.
 *  - Sprite and BG1 priority bit is not understood. It is defined by sprite
 *    priority in Record Breaker and by zoom value and some scroll value in
 *    Dynamite League. So, some priority problems still remain.
 *  - Background zoom effect is not working in flip screen mode.
 *  - Sprite zoom is a bit wrong.
 *
 * TODO    (TC0080VCO issues shared with TaitoH driver)
 *
 *  - Need to implement BG1 : sprite priority. Currently not clear how this works.
 *  - Fix sprite coordinates.
 *  - Improve zoom y coordinate.
 *
 * TODO
 *
 * Video section hung off TaitoH driver, it should be separate.
 *
 * 3d graphics h/w: do the gradiation ram and line ram map to
 * hardware which creates the 3d background scenes? It seems
 * the TMS320C25 is being used as a co-processor to relieve the
 * 68000 of 3d calculations... it has direct access to line ram
 * along with the 68000. Seems gradiation ram is responsibility
 * of 68000. Unless - unlikely IMO - there is banking
 * allowing the 32025 to select this area in its address map.
 *
 * "Power common ram" is presumably for communication with an MCU
 * controlling the sit-in-cabinet (deluxe mechanized version only).
 *
 * [Offer dip-selectable kludge of the analogue stick inputs so that
 * keyboard play is possible?]
 *
 * Unknown control bits remain in the 0x140000 write.
 *
 * DIPs
 *
 * Topland
 *
 * Sprite/tile priority bad.
 *
 * After demo game in attract, palette seems too dark for a while.
 * Palette corruption has occured with areas not restored after a fade.
 * Don't know why. (Perhaps 68000 relies on feedback from co-processor
 * in determining what parts of palette ram to write... but this would
 * then be fixed by hookup of 32025 core, which it isn't.)
 *
 * Mechanized cabinet has a problem with test mode: there is
 * code at $d72 calling a sub which tests a silly amount of "power
 * common ram"; $80000 words (only one byte per word used).
 * Probably the address map wraps, and only $400 separate words
 * are actually accessed ?
 *
 * TMS320C25 emulation: one unmapped read which appears to be
 * discarded. But the cpu waits for a bit to be zero... some
 * sort of frame flag or some "ready" message from the 3d h/w
 * perhaps? The two writes seem to take only two values.
 *
 * Ainferno
 *
 * Sprite/tile priority bad.
 *
 * More unmapped 320C25 reads and writes. This could be some sort of
 * I/O device?? The MCU program is longer than the Topland one.
 *
 * cpu #2 (PC=000000C3): unmapped memory word write to 00006808 = 00FD & FFFF
 * cpu #2 (PC=000000C8): unmapped memory word write to 00006810 = FF38 & FFFF
 * cpu #2 (PC=000005A0): unmapped memory word write to 00006836 = 804E & FFFF
 * cpu #2 (PC=000005B2): unmapped memory word write to 00006830 = FFFF & FFFF
 * cpu #2 (PC=000005B5): unmapped memory word write to 00006832 = FFFE & FFFF
 * cpu #2 (PC=000005B8): unmapped memory word write to 00006834 = FBCA & FFFF
 * cpu #2 (PC=000005B9): unmapped memory word read from 00006836 & FFFF
 * cpu #2 (PC=000005CC): unmapped memory word write to 00006830 = FFFF & FFFF
 * cpu #2 (PC=000005CF): unmapped memory word write to 00006832 = FFFE & FFFF
 * cpu #2 (PC=000005D2): unmapped memory word write to 00006834 = FBCA & FFFF
 * cpu #2 (PC=000005D3): unmapped memory word read from 00006836 & FFFF
 * cpu #2 (PC=000005E6): unmapped memory word write to 00006830 = FFFF & FFFF
 * cpu #2 (PC=000005E9): unmapped memory word write to 00006832 = FFFE & FFFF
 * cpu #2 (PC=000005EC): unmapped memory word write to 00006834 = FC8F & FFFF
 * cpu #2 (PC=000005ED): unmapped memory word read from 00006836 & FFFF
 * cpu #2 (PC=00000600): unmapped memory word write to 00006830 = FFFF & FFFF
 * cpu #2 (PC=00000603): unmapped memory word write to 00006832 = FFFE & FFFF
 * cpu #2 (PC=00000606): unmapped memory word write to 00006834 = FC8F & FFFF
 * cpu #2 (PC=00000607): unmapped memory word read from 00006836 & FFFF
 * cpu #2 (PC=00000609): unmapped memory word read from 00006838 & FFFF
 * cpu #2 (PC=0000060E): unmapped memory word read from 0000683A & FFFF
 */
/*
 * Differences from MAME:
 *
 * The levers of Top Landing have the range used by the game, about 40 counts
 * for each side instead of 2048, because the game clamps the counters. With the
 * range of MAME only 2% of the travel of an analog stick has effect. The limit
 * contacts are scaled in the same way. The real range of the hardware counters
 * is not known.
 */

#include "driver.h"
#include "sndhrdw/taitosnd.h"
#include "vidhrdw/taitoic.h"
#include "cpu/tms32025/tms32025.h"
#include "sound/2610intf.h"

static int dsp_HOLD_signal;
UINT16* taitoair_gradram;
UINT16* taitoair_tc0430grw;
int taitoair_gradbank;
void taitoair_fb_copy(void);
void taitoair_fb_erase(void);
WRITE16_HANDLER(taitoair_dsp_flags_w);

static INT16 dsp_test_x, dsp_test_y, dsp_test_z;
static UINT16 dsp_test_or_clip, dsp_test_and_clip;
static INT16 dsp_muldiv_a_1, dsp_muldiv_b_1, dsp_muldiv_c_1;
static INT16 dsp_muldiv_a_2, dsp_muldiv_b_2, dsp_muldiv_c_2;

static UINT16* taitoh_68000_mainram;
UINT16* taitoair_line_ram;
static UINT16* dsp_ram; /* Shared 68000/TMS32025 RAM */

VIDEO_START(taitoair);
VIDEO_UPDATE(taitoair);

static WRITE16_HANDLER(system_control_w)
{
	if ((ACCESSING_LSB == 0) && ACCESSING_MSB) {
		data >>= 8;
	}

	taitoair_gradbank = data & 0x40;
	dsp_HOLD_signal = (data & 4) ? CLEAR_LINE : ASSERT_LINE;

	cpunum_set_input_line(2, INPUT_LINE_RESET, (data & 1) ? CLEAR_LINE : ASSERT_LINE);

	logerror("68K:%06x writing %04x to TMS32025.  %s HOLD , %s RESET\n", activecpu_get_previouspc(), data, ((data & 4) ? "Clear" : "Assert"), ((data & 1) ? "Clear" : "Assert"));
}

static READ16_HANDLER(lineram_r)
{
	return taitoair_line_ram[offset];
}

static WRITE16_HANDLER(lineram_w)
{
	if (ACCESSING_MSB && ACCESSING_LSB)
		taitoair_line_ram[offset] = data;
}

static READ16_HANDLER(dspram_r)
{
	return dsp_ram[offset];
}

static WRITE16_HANDLER(dspram_w)
{
	if (ACCESSING_MSB && ACCESSING_LSB)
		dsp_ram[offset] = data;
}

static READ16_HANDLER(dsp_HOLD_signal_r)
{
	/* HOLD signal is active low */

	return dsp_HOLD_signal;
}

static WRITE16_HANDLER(dsp_HOLDA_signal_w)
{
	if (offset)
		logerror("TMS32025:%04x Writing %01x level to HOLD-Acknowledge signal\n", activecpu_get_previouspc(), data);
}

static WRITE16_HANDLER(airsys_paletteram16_w) /* xxBBBBxRRRRxGGGG */
{
	int a, r, g, b;
	COMBINE_DATA(&paletteram16[offset]);

	a = paletteram16[offset];
	/* A12 is not decoded, so byte writes must share the mirrored word. */
	offset &= 0xfff;
	paletteram16[offset] = a;
	paletteram16[offset + 0x1000] = a;

	r = (a >> 0) & 0x0f;
	g = (a >> 5) & 0x0f;
	b = (a >> 10) & 0x0f;

	r = (r << 4) | r;
	g = (g << 4) | g;
	b = (b << 4) | b;

	palette_set_color(offset, r, g, b);
}

static WRITE16_HANDLER(gradram_w)
{
	UINT32 pen;
	UINT8 r, g, b;

	COMBINE_DATA(&taitoair_gradram[offset]);
	offset &= 0x1fff;

	pen = (taitoair_gradram[offset]) | (taitoair_gradram[(offset + 0x2000)] << 16);

	r = (pen & 0x00007f) >> 0;
	g = (pen & 0x007f00) >> (8);
	b = (pen & 0x7f0000) >> (16);

	r = (r << 1) | (r & 1);
	g = (g << 1) | (g & 1);
	b = (b << 1) | (b & 1);

	palette_set_color(offset + 0x2000, r, g, b);
}

static WRITE16_HANDLER(dma_regs_w)
{
	if (offset == 0 && ACCESSING_MSB) {
		if (data == 0x1fff)
			taitoair_fb_erase();
		else if (data & 0x8000)
			taitoair_fb_copy();
	}
}

static READ16_HANDLER(airsys_input_r)
{
	/* The spare IOC input is disconnected from the analog counter ports. */
	return offset == 7 ? 0xff : TC0220IOC_halfword_r(offset, mem_mask);
}

static READ16_HANDLER(stick_input_r)
{
	switch (offset) {
	case 0x00 : /* "counter 1" lo */
		return input_port_4_word_r(0, 0) & 0xff;

	case 0x01 : /* "counter 2" lo */
		return input_port_5_word_r(0, 0) & 0xff;

	case 0x02 : /* "counter 1" hi */
		return (input_port_4_word_r(0, 0) & 0xff00) >> 8;

	case 0x03 : /* "counter 2" hi */
		return (input_port_5_word_r(0, 0) & 0xff00) >> 8;
	}

	return 0;
}

static READ16_HANDLER(stick2_input_r)
{
	switch (offset) {
	case 0x00 : /* "counter 3" lo */
		return input_port_6_word_r(0, 0);

	case 0x02 : /* "counter 3" hi */
		return (input_port_6_word_r(0, 0) & 0xff00) >> 8;
	}

	return 0;
}

/**
 * Limits of the lever counters of Top Landing.
 *
 * The game multiplies the counters by 409/256, 341/256 and 2, and clamps the
 * results to -63..63. These are the smallest ranges reaching both the ends.
 */
#define TOPLAND_THROTTLE_MAX 40
#define TOPLAND_YOKE_X_MAX 48
#define TOPLAND_YOKE_Y_MAX 32

/**
 * Return the limit contact closed by a 12 bits signed counter.
 *
 * The contacts close in the last quarter of the travel.
 *
 * \return 1 at the positive end, -1 at the negative end, 0 otherwise.
 */
static int yoke_limit(int port, int max)
{
	int value = readinputport(port);

	if (value & 0x800)
		value -= 0x1000;

	if (value >= max * 3 / 4)
		return 1;
	if (value <= -max * 3 / 4)
		return -1;
	return 0;
}

static UINT32 yoke_limits_r(void* param)
{
	int throttle = yoke_limit(4, TOPLAND_THROTTLE_MAX);
	int x = yoke_limit(5, TOPLAND_YOKE_X_MAX);
	int y = yoke_limit(6, TOPLAND_YOKE_Y_MAX);

	/* The digital contacts and counters must describe the same lever position. */
	return (throttle > 0) | ((throttle < 0) << 1)
		| ((x < 0) << 2) | ((x > 0) << 3)
		| ((y > 0) << 4) | ((y < 0) << 5);
}

static INT32 banknum = -1;

static void reset_sound_region(void)
{
	memory_set_bankptr(1, memory_region(REGION_CPU2) + (banknum * 0x4000) + 0x10000);
}

static WRITE8_HANDLER(sound_bankswitch_w)
{
	banknum = (data - 1) & 3;
	reset_sound_region();
}

static MACHINE_RESET(taitoair)
{
	dsp_HOLD_signal = ASSERT_LINE;
	taitoair_gradbank = 0;
	dsp_test_x = dsp_test_y = dsp_test_z = 0;
	dsp_test_or_clip = dsp_test_and_clip = 0;
	dsp_muldiv_a_1 = dsp_muldiv_b_1 = dsp_muldiv_c_1 = 0;
	dsp_muldiv_a_2 = dsp_muldiv_b_2 = dsp_muldiv_c_2 = 0;
}

static MACHINE_START(taitoair)
{
	taitosound_state_register();
	state_save_register_global(dsp_HOLD_signal);
	state_save_register_global(taitoair_gradbank);
	state_save_register_global(dsp_test_x);
	state_save_register_global(dsp_test_y);
	state_save_register_global(dsp_test_z);
	state_save_register_global(dsp_test_or_clip);
	state_save_register_global(dsp_test_and_clip);
	state_save_register_global(dsp_muldiv_a_1);
	state_save_register_global(dsp_muldiv_b_1);
	state_save_register_global(dsp_muldiv_c_1);
	state_save_register_global(dsp_muldiv_a_2);
	state_save_register_global(dsp_muldiv_b_2);
	state_save_register_global(dsp_muldiv_c_2);

	state_save_register_global(banknum);
	state_save_register_func_postload(reset_sound_region);

	taitoic_io_state_save_register();

	return 0;
}

static ADDRESS_MAP_START(airsys_readmem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0bffff) AM_READ(MRA16_ROM)
	AM_RANGE(0x0c0000, 0x0cffff) AM_READ(MRA16_RAM) /* 68000 RAM */
	AM_RANGE(0x180000, 0x183fff) AM_READ(MRA16_RAM) /* "gradiation ram (0)" */
	AM_RANGE(0x184000, 0x187fff) AM_READ(MRA16_RAM) /* "gradiation ram (1)" */
	AM_RANGE(0x188000, 0x18bfff) AM_READ(paletteram16_word_r) /* "color ram" */
	AM_RANGE(0x800000, 0x820fff) AM_READ(TC0080VCO_word_r) /* tilemaps, sprites */
	AM_RANGE(0x908000, 0x90ffff) AM_READ(MRA16_RAM) /* "line ram" */
	AM_RANGE(0x910000, 0x91ffff) AM_READ(MRA16_RAM) /* "dsp common ram" (TMS320C25) */
	AM_RANGE(0x980000, 0x98000f) AM_READ(MRA16_RAM)
	AM_RANGE(0xa00000, 0xa00007) AM_READ(stick_input_r)
	AM_RANGE(0xa00100, 0xa00107) AM_READ(stick2_input_r)
	AM_RANGE(0xa00200, 0xa0020f) AM_READ(airsys_input_r) /* other I/O */
	AM_RANGE(0xa80000, 0xa80001) AM_READ(MRA16_NOP)
	AM_RANGE(0xa80002, 0xa80003) AM_READ(taitosound_comm16_lsb_r)
	AM_RANGE(0xb00000, 0xb007ff) AM_READ(MRA16_RAM) /* "power common ram" (mecha drive) */
ADDRESS_MAP_END

static ADDRESS_MAP_START(airsys_writemem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0bffff) AM_WRITE(MWA16_ROM)
	AM_RANGE(0x0c0000, 0x0cffff) AM_WRITE(MWA16_RAM) AM_BASE(&taitoh_68000_mainram)
	AM_RANGE(0x140000, 0x140001) AM_WRITE(system_control_w) /* Pause the TMS32025 */
	AM_RANGE(0x180000, 0x187fff) AM_WRITE(gradram_w) AM_BASE(&taitoair_gradram)
	AM_RANGE(0x188000, 0x18bfff) AM_WRITE(airsys_paletteram16_w) AM_BASE(&paletteram16)
	AM_RANGE(0x800000, 0x820fff) AM_WRITE(TC0080VCO_word_w) /* tilemaps, sprites */
	AM_RANGE(0x906000, 0x906007) AM_WRITE(dma_regs_w)
	AM_RANGE(0x908000, 0x90ffff) AM_WRITE(MWA16_RAM) AM_BASE(&taitoair_line_ram) /* "line ram" */
	AM_RANGE(0x910000, 0x91ffff) AM_WRITE(MWA16_RAM) AM_BASE(&dsp_ram) /* "dsp common ram" (TMS320C25) */
	AM_RANGE(0x980000, 0x98000f) AM_WRITE(MWA16_RAM) AM_BASE(&taitoair_tc0430grw)
	AM_RANGE(0xa00200, 0xa0020f) AM_WRITE(TC0220IOC_halfword_w) /* I/O */
	AM_RANGE(0xa80000, 0xa80001) AM_WRITE(taitosound_port16_lsb_w)
	AM_RANGE(0xa80002, 0xa80003) AM_WRITE(taitosound_comm16_lsb_w)
	AM_RANGE(0xb00000, 0xb007ff) AM_WRITE(MWA16_RAM) /* "power common ram" (mecha drive) */
ADDRESS_MAP_END

static ADDRESS_MAP_START(sound_readmem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x3fff) AM_READ(MRA8_ROM)
	AM_RANGE(0x4000, 0x7fff) AM_READ(MRA8_BANK1)
	AM_RANGE(0xc000, 0xdfff) AM_READ(MRA8_RAM)
	AM_RANGE(0xe000, 0xe000) AM_READ(YM2610_status_port_0_A_r)
	AM_RANGE(0xe001, 0xe001) AM_READ(YM2610_read_port_0_r)
	AM_RANGE(0xe002, 0xe002) AM_READ(YM2610_status_port_0_B_r)
	AM_RANGE(0xe200, 0xe200) AM_READ(MRA8_NOP)
	AM_RANGE(0xe201, 0xe201) AM_READ(taitosound_slave_comm_r)
	AM_RANGE(0xea00, 0xea00) AM_READ(MRA8_NOP)
ADDRESS_MAP_END

static ADDRESS_MAP_START(sound_writemem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x7fff) AM_WRITE(MWA8_ROM)
	AM_RANGE(0xc000, 0xdfff) AM_WRITE(MWA8_RAM)
	AM_RANGE(0xe000, 0xe000) AM_WRITE(YM2610_control_port_0_A_w)
	AM_RANGE(0xe001, 0xe001) AM_WRITE(YM2610_data_port_0_A_w)
	AM_RANGE(0xe002, 0xe002) AM_WRITE(YM2610_control_port_0_B_w)
	AM_RANGE(0xe003, 0xe003) AM_WRITE(YM2610_data_port_0_B_w)
	AM_RANGE(0xe200, 0xe200) AM_WRITE(taitosound_slave_port_w)
	AM_RANGE(0xe201, 0xe201) AM_WRITE(taitosound_slave_comm_w)
	AM_RANGE(0xe400, 0xe403) AM_WRITE(MWA8_NOP) /* pan control */
	AM_RANGE(0xee00, 0xee00) AM_WRITE(MWA8_NOP) /* ? */
	AM_RANGE(0xf000, 0xf000) AM_WRITE(MWA8_NOP) /* ? */
	AM_RANGE(0xf200, 0xf200) AM_WRITE(sound_bankswitch_w)
ADDRESS_MAP_END

static WRITE16_HANDLER(dsp_test_start_w)
{
	dsp_test_or_clip = 0;
	dsp_test_and_clip = 0xf;
}

static WRITE16_HANDLER(dsp_test_x_w)
{
	dsp_test_x = data;
}

static WRITE16_HANDLER(dsp_test_y_w)
{
	dsp_test_y = data;
}

static WRITE16_HANDLER(dsp_test_z_w)
{
	dsp_test_z = data;
}

static READ16_HANDLER(dsp_test_point_r)
{
	UINT16 r = 0;
	if (dsp_test_x < -dsp_test_z)
		r |= 1;
	if (dsp_test_x > dsp_test_z)
		r |= 2;
	if (dsp_test_y < -dsp_test_z)
		r |= 4;
	if (dsp_test_y > dsp_test_z)
		r |= 8;

	dsp_test_or_clip |= r;
	dsp_test_and_clip &= r;
	return r;
}

static READ16_HANDLER(dsp_test_or_clip_r)
{
	return dsp_test_or_clip;
}

static READ16_HANDLER(dsp_test_and_clip_r)
{
	return dsp_test_and_clip;
}

static WRITE16_HANDLER(dsp_muldiv_a_1_w)
{
	dsp_muldiv_a_1 = data;
}

static WRITE16_HANDLER(dsp_muldiv_b_1_w)
{
	dsp_muldiv_b_1 = data;
}

static WRITE16_HANDLER(dsp_muldiv_c_1_w)
{
	dsp_muldiv_c_1 = data;
}

static READ16_HANDLER(dsp_muldiv_1_r)
{
	if (dsp_muldiv_c_1 == 0)
		return 0xffff;

	return dsp_muldiv_a_1 * dsp_muldiv_b_1 / dsp_muldiv_c_1;
}

static WRITE16_HANDLER(dsp_muldiv_a_2_w)
{
	dsp_muldiv_a_2 = data;
}

static WRITE16_HANDLER(dsp_muldiv_b_2_w)
{
	dsp_muldiv_b_2 = data;
}

static WRITE16_HANDLER(dsp_muldiv_c_2_w)
{
	dsp_muldiv_c_2 = data;
}

static READ16_HANDLER(dsp_muldiv_2_r)
{
	if (dsp_muldiv_c_2 == 0)
		return 0xffff;

	return dsp_muldiv_a_2 * dsp_muldiv_b_2 / dsp_muldiv_c_2;
}

static ADDRESS_MAP_START(DSP_read_program, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x0000, 0x1fff) AM_READ(MRA16_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(DSP_write_program, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x0000, 0x1fff) AM_WRITE(MWA16_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(DSP_read_data, ADDRESS_SPACE_DATA, 16)
	AM_RANGE(0x2003, 0x2003) AM_READ(MRA16_NOP)
	AM_RANGE(0x3407, 0x3407) AM_READ(dsp_muldiv_1_r)
	AM_RANGE(0x340b, 0x340b) AM_READ(dsp_muldiv_2_r)
	AM_RANGE(0x341b, 0x341b) AM_READ(dsp_test_point_r)
	AM_RANGE(0x341c, 0x341c) AM_READ(dsp_test_and_clip_r)
	AM_RANGE(0x341d, 0x341d) AM_READ(dsp_test_or_clip_r)
	AM_RANGE(0x4000, 0x7fff) AM_READ(lineram_r)
	AM_RANGE(0x8000, 0xffff) AM_READ(dspram_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(DSP_write_data, ADDRESS_SPACE_DATA, 16)
	AM_RANGE(0x3000, 0x3002) AM_WRITE(taitoair_dsp_flags_w)
	AM_RANGE(0x3404, 0x3404) AM_WRITE(dsp_muldiv_a_1_w)
	AM_RANGE(0x3405, 0x3405) AM_WRITE(dsp_muldiv_b_1_w)
	AM_RANGE(0x3406, 0x3406) AM_WRITE(dsp_muldiv_c_1_w)
	AM_RANGE(0x3408, 0x3408) AM_WRITE(dsp_muldiv_a_2_w)
	AM_RANGE(0x3409, 0x3409) AM_WRITE(dsp_muldiv_b_2_w)
	AM_RANGE(0x340a, 0x340a) AM_WRITE(dsp_muldiv_c_2_w)
	AM_RANGE(0x3418, 0x3418) AM_WRITE(dsp_test_x_w)
	AM_RANGE(0x3419, 0x3419) AM_WRITE(dsp_test_y_w)
	AM_RANGE(0x341a, 0x341a) AM_WRITE(dsp_test_z_w)
	AM_RANGE(0x341b, 0x341b) AM_WRITE(dsp_test_start_w)
	AM_RANGE(0x4000, 0x7fff) AM_WRITE(lineram_w)
	AM_RANGE(0x8000, 0xffff) AM_WRITE(dspram_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(DSP_read_io, ADDRESS_SPACE_IO, 16)
	AM_RANGE(TMS32025_HOLD, TMS32025_HOLD) AM_READ(dsp_HOLD_signal_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(DSP_write_io, ADDRESS_SPACE_IO, 16)
	AM_RANGE(TMS32025_HOLDA, TMS32025_HOLDA) AM_WRITE(dsp_HOLDA_signal_w)
ADDRESS_MAP_END

#define TAITO_COINAGE_WORLD_8 \
	PORT_DIPNAME(0x30, 0x30, DEF_STR(Coin_A)) \
	PORT_DIPSETTING(0x00, DEF_STR(4C_1C)) \
	PORT_DIPSETTING(0x10, DEF_STR(3C_1C)) \
	PORT_DIPSETTING(0x20, DEF_STR(2C_1C)) \
	PORT_DIPSETTING(0x30, DEF_STR(1C_1C)) \
	PORT_DIPNAME(0xc0, 0xc0, DEF_STR(Coin_B)) \
	PORT_DIPSETTING(0xc0, DEF_STR(1C_2C)) \
	PORT_DIPSETTING(0x80, DEF_STR(1C_3C)) \
	PORT_DIPSETTING(0x40, DEF_STR(1C_4C)) \
	PORT_DIPSETTING(0x00, DEF_STR(1C_6C))

#define TAITO_COINAGE_JAPAN_8 \
	PORT_DIPNAME(0x30, 0x30, DEF_STR(Coin_A)) \
	PORT_DIPSETTING(0x10, DEF_STR(2C_1C)) \
	PORT_DIPSETTING(0x30, DEF_STR(1C_1C)) \
	PORT_DIPSETTING(0x00, DEF_STR(2C_3C)) \
	PORT_DIPSETTING(0x20, DEF_STR(1C_2C)) \
	PORT_DIPNAME(0xc0, 0xc0, DEF_STR(Coin_B)) \
	PORT_DIPSETTING(0x40, DEF_STR(2C_1C)) \
	PORT_DIPSETTING(0xc0, DEF_STR(1C_1C)) \
	PORT_DIPSETTING(0x00, DEF_STR(2C_3C)) \
	PORT_DIPSETTING(0x80, DEF_STR(1C_2C))

#define TAITO_COINAGE_US_8 \
	PORT_DIPNAME(0x30, 0x30, DEF_STR(Coinage)) \
	PORT_DIPSETTING(0x00, DEF_STR(4C_1C)) \
	PORT_DIPSETTING(0x10, DEF_STR(3C_1C)) \
	PORT_DIPSETTING(0x20, DEF_STR(2C_1C)) \
	PORT_DIPSETTING(0x30, DEF_STR(1C_1C)) \
	PORT_DIPNAME(0xc0, 0xc0, "Price to Continue") \
	PORT_DIPSETTING(0x00, DEF_STR(3C_1C)) \
	PORT_DIPSETTING(0x40, DEF_STR(2C_1C)) \
	PORT_DIPSETTING(0x80, DEF_STR(1C_1C)) \
	PORT_DIPSETTING(0xc0, "Same as Start")

#define TAITO_DIFFICULTY_8 \
	PORT_DIPNAME(0x03, 0x03, DEF_STR(Difficulty)) \
	PORT_DIPSETTING(0x02, DEF_STR(Easy)) \
	PORT_DIPSETTING(0x03, DEF_STR(Medium)) \
	PORT_DIPSETTING(0x01, DEF_STR(Hard)) \
	PORT_DIPSETTING(0x00, DEF_STR(Hardest))

INPUT_PORTS_START(topland)
	PORT_START /* DSWA */
	PORT_DIPNAME(0x03, 0x03, DEF_STR( Cabinet ))
	PORT_DIPSETTING(0x00, "Mechanized (alt)?")
	PORT_DIPSETTING(0x01, "Standard (alt) ?")
	PORT_DIPSETTING(0x02, "Mechanized")
	PORT_DIPSETTING(0x03, DEF_STR(Standard))
	PORT_SERVICE(0x04, IP_ACTIVE_LOW)
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Demo_Sounds))
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x08, DEF_STR(On))
	TAITO_COINAGE_WORLD_8

	PORT_START /* DSWB */
	TAITO_DIFFICULTY_8
	PORT_DIPNAME(0xfc, 0xfc, DEF_STR( Unused ))
	PORT_DIPSETTING(0xfc, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START /* IN0 */
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_COIN1)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_COIN2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_TILT)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1) PORT_NAME("Door Switch")

	PORT_START /* IN1 */
	PORT_BIT(0x3f, IP_ACTIVE_LOW, IPT_SPECIAL) PORT_CUSTOM(yoke_limits_r, 0)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SPECIAL)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START /* Stick 1 (4) */
	PORT_BIT(0x0fff, 0x0000, IPT_AD_STICK_Z) PORT_MINMAX(0x1000 - TOPLAND_THROTTLE_MAX, TOPLAND_THROTTLE_MAX) PORT_SENSITIVITY(30) PORT_KEYDELTA(2) PORT_CENTERDELTA(0) PORT_PLAYER(1) PORT_NAME("Throttle Lever")

	PORT_START /* Stick 2 (5) */
	PORT_BIT(0x0fff, 0x0000, IPT_AD_STICK_X) PORT_MINMAX(0x1000 - TOPLAND_YOKE_X_MAX, TOPLAND_YOKE_X_MAX) PORT_SENSITIVITY(100) PORT_KEYDELTA(1) PORT_PLAYER(1) PORT_NAME("Yoke X")

	PORT_START /* Stick 3 (6) */
	PORT_BIT(0x0fff, 0x0000, IPT_AD_STICK_Y) PORT_MINMAX(0x1000 - TOPLAND_YOKE_Y_MAX, TOPLAND_YOKE_Y_MAX) PORT_SENSITIVITY(100) PORT_KEYDELTA(1) PORT_PLAYER(1) PORT_NAME("Yoke Y")
INPUT_PORTS_END

INPUT_PORTS_START(ainferno)
	PORT_START /* DSWA */
	PORT_DIPNAME(0x03, 0x03, DEF_STR( Cabinet ))
	PORT_DIPSETTING(0x00, "Mechanized (alt)?")
	PORT_DIPSETTING(0x01, "Special Sensors") /* on its test mode screen */
	PORT_DIPSETTING(0x02, "Mechanized")
	PORT_DIPSETTING(0x03, DEF_STR(Standard))
	PORT_SERVICE(0x04, IP_ACTIVE_LOW)
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Demo_Sounds))
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x08, DEF_STR(On))
	TAITO_COINAGE_US_8

	PORT_START /* DSWB, all bogus !!! */
	TAITO_DIFFICULTY_8
	PORT_DIPNAME(0x0c, 0x0c, DEF_STR( Bonus_Life ))
	PORT_DIPSETTING(0x08, "1000k only")
	PORT_DIPSETTING(0x0c, "1500k only")
	PORT_DIPSETTING(0x04, "2000k only")
	PORT_DIPSETTING(0x00, DEF_STR(None))
	PORT_DIPNAME(0x30, 0x30, DEF_STR(Lives))
	PORT_DIPSETTING(0x00, "2")
	PORT_DIPSETTING(0x30, "3")
	PORT_DIPSETTING(0x20, "4")
	PORT_DIPSETTING(0x10, "5")
	PORT_DIPNAME(0x40, 0x40, DEF_STR(Unused))
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Unused))
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START /* IN0 */
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_COIN1)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_COIN2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_TILT)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START2)

	PORT_START /* IN1 */
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) /* lever */
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1) /* handle x */
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1) /* handle y */
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(1) /* fire */
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_PLAYER(1) /* pedal r */
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_PLAYER(1) /* pedal l */
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_BUTTON7) PORT_PLAYER(1) /* freeze (code at $7d6 hangs) */
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/*
	 * The range of these sticks reflects the range test mode displays.
	 * Eventually we want standard 0-0xff input range and a scale-up later
	 * in the stick_r routines. And fake DSW with self-centering option
	 * to make keyboard control feasible!
	 */

	PORT_START /* Stick 1 (4) */
	PORT_BIT(0xffff, 0x0000, IPT_AD_STICK_X) PORT_MINMAX(0xf800, 0x7ff) PORT_SENSITIVITY(30) PORT_KEYDELTA(40) PORT_PLAYER(1)

	PORT_START /* Stick 2 (5) */
	PORT_BIT(0xffff, 0x0000, IPT_AD_STICK_Y) PORT_MINMAX(0xf800, 0x7ff) PORT_SENSITIVITY(30) PORT_KEYDELTA(40) PORT_PLAYER(1)

	PORT_START /* Stick 3 (6) */
	PORT_BIT(0xffff, 0x0000, IPT_AD_STICK_Y) PORT_MINMAX(0xf800, 0x7ff) PORT_SENSITIVITY(30) PORT_KEYDELTA(40) PORT_PLAYER(2)
INPUT_PORTS_END

static const gfx_layout tilelayout =
{
	16, 16, /* 16x16 pixels */
	RGN_FRAC(1, 4),
	4,
	{ 0, 1, 2, 3 },
	{ 4, 0, 12, 8,
	  RGN_FRAC(1, 4) + 4, RGN_FRAC(1, 4), RGN_FRAC(1, 4) + 12, RGN_FRAC(1, 4) + 8,
	  RGN_FRAC(2, 4) + 4, RGN_FRAC(2, 4), RGN_FRAC(2, 4) + 12, RGN_FRAC(2, 4) + 8,
	  RGN_FRAC(3, 4) + 4, RGN_FRAC(3, 4), RGN_FRAC(3, 4) + 12, RGN_FRAC(3, 4) + 8 },
	{ 0 * 16, 1 * 16, 2 * 16, 3 * 16, 4 * 16, 5 * 16, 6 * 16, 7 * 16,
	  8 * 16, 9 * 16, 10 * 16, 11 * 16, 12 * 16, 13 * 16, 14 * 16, 15 * 16 },
	16 * 16
};

static const gfx_decode airsys_gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0, &tilelayout, 0, 32 * 16 },
	{ -1 } /* end of array */
};

/**
 * Handler called by the YM2610 emulator when the internal timers cause an IRQ
 */
static void irqhandler(int irq)
{
	cpunum_set_input_line(1, 0, irq ? ASSERT_LINE : CLEAR_LINE);
}

static struct YM2610interface airsys_ym2610_interface =
{
	irqhandler,
	REGION_SOUND2,
	REGION_SOUND1
};

static MACHINE_DRIVER_START(airsys)

	/* basic machine hardware */
	MDRV_CPU_ADD(M68000, 18000000 / 2)
	MDRV_CPU_PROGRAM_MAP(airsys_readmem, airsys_writemem)
	MDRV_CPU_VBLANK_INT(irq5_line_hold, 1)

	MDRV_CPU_ADD(Z80, 8000000 / 2) /* 4 MHz ??? */
	MDRV_CPU_PROGRAM_MAP(sound_readmem, sound_writemem)

	MDRV_CPU_ADD(TMS32025, 36000000)
	MDRV_CPU_PROGRAM_MAP(DSP_read_program, DSP_write_program)
	MDRV_CPU_DATA_MAP(DSP_read_data, DSP_write_data)
	MDRV_CPU_IO_MAP(DSP_read_io, DSP_write_io)

	MDRV_FRAMES_PER_SECOND(16000000.0 / 640 / 462)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_INTERLEAVE(1000)

	MDRV_MACHINE_START(taitoair)
	MDRV_MACHINE_RESET(taitoair)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(640, 462)
	MDRV_VISIBLE_AREA(0 * 16, 32 * 16 - 1, 3 * 16, 28 * 16 - 1)
	MDRV_GFXDECODE(airsys_gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(512 * 16 * 2)

	MDRV_VIDEO_START(taitoair)
	MDRV_VIDEO_UPDATE(taitoair)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(YM2610, 8000000)
	MDRV_SOUND_CONFIG(airsys_ym2610_interface)
	MDRV_SOUND_ROUTE(0, "mono", 0.30)
	MDRV_SOUND_ROUTE(1, "mono", 0.60)
	MDRV_SOUND_ROUTE(2, "mono", 0.60)
MACHINE_DRIVER_END

/*
 *                    DRIVERS
 *
 * Ainferno may be missing an 0x2000 byte rom from the video
 * board - possibly?
 */

ROM_START(topland)
	ROM_REGION(0xc0000, REGION_CPU1, 0) /* 68000 */
	ROM_LOAD16_BYTE("b62_41.43", 0x00000, 0x20000, CRC(28264798) SHA1(72e4441ad468f37cff69c36699867119ad28274c))
	ROM_LOAD16_BYTE("b62_40.14", 0x00001, 0x20000, CRC(db872f7d) SHA1(6932c62d8051b1811c30139dbd0375115305c731))
	ROM_LOAD16_BYTE("b62_25.42", 0x40000, 0x20000, CRC(1bd53a72) SHA1(ada679198739cd6a419d3fa4311bb92dc385099c))
	ROM_LOAD16_BYTE("b62_24.13", 0x40001, 0x20000, CRC(845026c5) SHA1(ab8d8f5f6597bfcde4e9ccf9e0181b8b6e769ada))
	ROM_LOAD16_BYTE("b62_23.41", 0x80000, 0x20000, CRC(ef3a971c) SHA1(0840668dda48f4c9a85410361bfba3ae9580a71f))
	ROM_LOAD16_BYTE("b62_22.12", 0x80001, 0x20000, CRC(94279201) SHA1(8518d8e722d4f2516f75224d9a21ab20d8ee6c78))

	ROM_REGION(0x1c000, REGION_CPU2, 0) /* Z80 */
	ROM_LOAD("b62-42.34", 0x00000, 0x04000, CRC(389230e0) SHA1(3a336987aad7bf4df658f924de4bbe6f0fff6d59))
	ROM_CONTINUE(0x10000, 0x0c000)

	ROM_REGION(0x20000, REGION_CPU3, 0) /* TMS320C25 */
	ROM_LOAD16_BYTE("b62-21.35", 0x00000, 0x02000, CRC(5f38460d) SHA1(0593718d15b30b10f7686959932e2c934de2a529)) /* cpu board */
	ROM_LOAD16_BYTE("b62-20.6", 0x00001, 0x02000, CRC(a4afe958) SHA1(7593a327f4ea0cc9e28fd3269278871f62fb0598)) /* cpu board */

	ROM_REGION(0x100000, REGION_GFX1, ROMREGION_DISPOSE) /* 16x16 tiles */
	ROM_LOAD16_BYTE("b62-33.39", 0x000000, 0x20000, CRC(38786867) SHA1(7292e3fa69cad6494f2e8e7efa9c3f989bdf958d))
	ROM_LOAD16_BYTE("b62-36.48", 0x000001, 0x20000, CRC(4259e76a) SHA1(eb0dc5d0a6f875e3b8335fb30d4c2ad3880c31b9))
	ROM_LOAD16_BYTE("b62-29.27", 0x040000, 0x20000, CRC(efdd5c51) SHA1(6df3e9782946cf6f4a21ee3d335548c53cd21e3a))
	ROM_LOAD16_BYTE("b62-34.40", 0x040001, 0x20000, CRC(a7e10ca4) SHA1(862c23c095f96f9e0cae00d70947782d5f4e45e6))
	ROM_LOAD16_BYTE("b62-35.47", 0x080000, 0x20000, CRC(cba7bac5) SHA1(5305c84abcbcc23281744454803b849853b26632))
	ROM_LOAD16_BYTE("b62-30.28", 0x080001, 0x20000, CRC(30e37cb8) SHA1(6bc777bdf1a56952dbfbe2f595279a43e2fa98fd))
	ROM_LOAD16_BYTE("b62-31.29", 0x0c0000, 0x20000, CRC(3feebfe3) SHA1(5b014d7d6fa1daf400ac1a437f551281debfdba6))
	ROM_LOAD16_BYTE("b62-32.30", 0x0c0001, 0x20000, CRC(66806646) SHA1(d8e0c37b5227d8583d523164ffc6828b4508d5a3))

	ROM_REGION(0xa0000, REGION_SOUND1, 0) /* ADPCM samples */
	ROM_LOAD("b62-17.5", 0x00000, 0x20000, CRC(36447066) SHA1(91c8cc4e99534b2d533895a342abb22766a20090))
	ROM_LOAD("b62-16.4", 0x20000, 0x20000, CRC(203a5c27) SHA1(f6fc9322dea8d82bfec3be3fdc8616dc6adf666e))
	ROM_LOAD("b62-15.3", 0x40000, 0x20000, CRC(e35ffe81) SHA1(f35afdd7cfd4c09907fb062beb5ae46c2286a381))
	ROM_LOAD("b62-14.2", 0x60000, 0x20000, CRC(617948a3) SHA1(4660570fa6263c28cfae7ccdf154763cc6144896))
	ROM_LOAD("b62-13.1", 0x80000, 0x20000, CRC(b37dc3ea) SHA1(198d4f828132316c624da998e49b1873b9886bf0))

	ROM_REGION(0x20000, REGION_SOUND2, 0) /* Delta-T samples */
	ROM_LOAD("b62-18.31", 0x00000, 0x20000, CRC(3a4e687a) SHA1(43f07fe19dec351e851defdf9c7810fb9df04736))

	ROM_REGION(0x02000, REGION_USER1, 0) /* unknown */
	ROM_LOAD("b62-28.22", 0x00000, 0x02000, CRC(c4be68a6) SHA1(2c07a0e71d11bca67427331217c507d849500ec1)) /* video board */
ROM_END

ROM_START(ainferno)
	ROM_REGION(0xc0000, REGION_CPU1, 0) /* 68000 */
	ROM_LOAD16_BYTE("c45_22.43", 0x00000, 0x20000, CRC(50300926) SHA1(9c2a60282d3f9f115b94cb5b6d64bbfc9d726d1d))
	ROM_LOAD16_BYTE("c45_20.14", 0x00001, 0x20000, CRC(39b189d9) SHA1(002013c02b546d3f5a9f3a3149971975a73cc8ce))
	ROM_LOAD16_BYTE("c45_21.42", 0x40000, 0x20000, CRC(1b687241) SHA1(309e42f79cbd48ceae58a15afb648aef838822f0))
	ROM_LOAD16_BYTE("c45_29.13", 0x40001, 0x20000, CRC(b0ca15f1) SHA1(b02805d934b4b7dcfb4fa48bd707a1b81ccb40cf))

	/* 0x80000 to 0xbffff is empty for this game */

	ROM_REGION(0x1c000, REGION_CPU2, 0) /* Z80 */
	ROM_LOAD("c45-23.34", 0x00000, 0x04000, CRC(d0750c78) SHA1(63232c2acef86e8c8ffaad36ab0b6c4cc1eb48f8))
	ROM_CONTINUE(0x10000, 0x0c000)

	ROM_REGION(0x20000, REGION_CPU3, 0) /* TMS320C25 */
	ROM_LOAD16_BYTE("c45-25.35", 0x00000, 0x02000, CRC(c0d39f95) SHA1(542aa6e2af510aea00db40bf803cb6653d4e7747))
	ROM_LOAD16_BYTE("c45-24.6", 0x00001, 0x02000, CRC(1013d937) SHA1(817769d21583f5281ba044ce8c134c9239d1e83e))

	ROM_REGION(0x100000, REGION_GFX1, ROMREGION_DISPOSE) /* 16x16 tiles */
	ROM_LOAD16_BYTE("c45-11.28", 0x000000, 0x20000, CRC(d9b4b77c) SHA1(69d570efa8146fb0a712ff45e77bda6fd85769f8))
	ROM_LOAD16_BYTE("c45-15.40", 0x000001, 0x20000, CRC(d4610698) SHA1(5de519a23300d5b3b09ce7cf8c02a1a6b2fb985c))
	ROM_LOAD16_BYTE("c45-12.29", 0x040000, 0x20000, CRC(4ae305b8) SHA1(2bbb981853a7abbba90afb8eb58f6869357551d3))
	ROM_LOAD16_BYTE("c45-16.41", 0x040001, 0x20000, CRC(c6eb93b0) SHA1(d0b1adfce5c1f4e21c5d84527d22ace14578f2d7))
	ROM_LOAD16_BYTE("c45-13.30", 0x080000, 0x20000, CRC(69b82af6) SHA1(13c035e84affa59734c6dd1b07963c08654b5f5a))
	ROM_LOAD16_BYTE("c45-17.42", 0x080001, 0x20000, CRC(0dbee000) SHA1(41073d5cf20df12d5ba1c424c9d9f0b2d9836d5d))
	ROM_LOAD16_BYTE("c45-14.31", 0x0c0000, 0x20000, CRC(481b6f29) SHA1(0b047e805663b144dc2388c86438950fcdc29658))
	ROM_LOAD16_BYTE("c45-18.43", 0x0c0001, 0x20000, CRC(ba7ecf3b) SHA1(dd073b7bfbf2f88432337027ae9fb6c4f02a538f))

	ROM_REGION(0xa0000, REGION_SOUND1, 0) /* ADPCM samples */
	ROM_LOAD("c45-01.5", 0x00000, 0x20000, CRC(052997b2) SHA1(3aa8b4f759a1c196de39754a9ccdf4fabdbab388))
	ROM_LOAD("c45-02.4", 0x20000, 0x20000, CRC(2fc0a88e) SHA1(6a635671fa2518f74015429ce580d7b7f00299ad))
	ROM_LOAD("c45-03.3", 0x40000, 0x20000, CRC(0e1e5b5f) SHA1(a53d5ba01825f825e31a014cb4808f59ef86f0c9))
	ROM_LOAD("c45-04.2", 0x60000, 0x20000, CRC(6d081044) SHA1(2d98bde55621762509dfc645d9ca5e267b1757ae))
	ROM_LOAD("c45-05.1", 0x80000, 0x20000, CRC(6c59a808) SHA1(6264bbe4d7ad3070c6441859eb704a42910a82f0))

	ROM_REGION(0x20000, REGION_SOUND2, 0) /* Delta-T samples */
	ROM_LOAD("c45-06.31", 0x00000, 0x20000, CRC(6a7976d4) SHA1(a465f9bb874b1eff08742b33cc3c364703b281ca))

	ROM_REGION(0x02000, REGION_USER1, 0)
	ROM_LOAD("c45-xx.22", 0x00000, 0x02000, NO_DUMP) /* video board */
	/* Readme says 7 pals on video board and 6 on cpu board */
ROM_END

ROM_START(ainfernou)
	ROM_REGION(0xc0000, REGION_CPU1, 0) /* 68000 */
	ROM_LOAD16_BYTE("c45_22.43", 0x00000, 0x20000, CRC(50300926) SHA1(9c2a60282d3f9f115b94cb5b6d64bbfc9d726d1d))
	ROM_LOAD16_BYTE("c45_20.14", 0x00001, 0x20000, CRC(39b189d9) SHA1(002013c02b546d3f5a9f3a3149971975a73cc8ce))
	ROM_LOAD16_BYTE("c45_21.42", 0x40000, 0x20000, CRC(1b687241) SHA1(309e42f79cbd48ceae58a15afb648aef838822f0))
	ROM_LOAD16_BYTE("c45_28.13", 0x40001, 0x20000, CRC(c7cd2567) SHA1(cf1f163ec252e9986132095f22bca8d061bfdf9a))

	/* 0x80000 to 0xbffff is empty for this game */

	ROM_REGION(0x1c000, REGION_CPU2, 0) /* Z80 */
	ROM_LOAD("c45-23.34", 0x00000, 0x04000, CRC(d0750c78) SHA1(63232c2acef86e8c8ffaad36ab0b6c4cc1eb48f8))
	ROM_CONTINUE(0x10000, 0x0c000)

	ROM_REGION(0x20000, REGION_CPU3, 0) /* TMS320C25 */
	ROM_LOAD16_BYTE("c45-25.35", 0x00000, 0x02000, CRC(c0d39f95) SHA1(542aa6e2af510aea00db40bf803cb6653d4e7747))
	ROM_LOAD16_BYTE("c45-24.6", 0x00001, 0x02000, CRC(1013d937) SHA1(817769d21583f5281ba044ce8c134c9239d1e83e))

	ROM_REGION(0x100000, REGION_GFX1, ROMREGION_DISPOSE) /* 16x16 tiles */
	ROM_LOAD16_BYTE("c45-11.28", 0x000000, 0x20000, CRC(d9b4b77c) SHA1(69d570efa8146fb0a712ff45e77bda6fd85769f8))
	ROM_LOAD16_BYTE("c45-15.40", 0x000001, 0x20000, CRC(d4610698) SHA1(5de519a23300d5b3b09ce7cf8c02a1a6b2fb985c))
	ROM_LOAD16_BYTE("c45-12.29", 0x040000, 0x20000, CRC(4ae305b8) SHA1(2bbb981853a7abbba90afb8eb58f6869357551d3))
	ROM_LOAD16_BYTE("c45-16.41", 0x040001, 0x20000, CRC(c6eb93b0) SHA1(d0b1adfce5c1f4e21c5d84527d22ace14578f2d7))
	ROM_LOAD16_BYTE("c45-13.30", 0x080000, 0x20000, CRC(69b82af6) SHA1(13c035e84affa59734c6dd1b07963c08654b5f5a))
	ROM_LOAD16_BYTE("c45-17.42", 0x080001, 0x20000, CRC(0dbee000) SHA1(41073d5cf20df12d5ba1c424c9d9f0b2d9836d5d))
	ROM_LOAD16_BYTE("c45-14.31", 0x0c0000, 0x20000, CRC(481b6f29) SHA1(0b047e805663b144dc2388c86438950fcdc29658))
	ROM_LOAD16_BYTE("c45-18.43", 0x0c0001, 0x20000, CRC(ba7ecf3b) SHA1(dd073b7bfbf2f88432337027ae9fb6c4f02a538f))

	ROM_REGION(0xa0000, REGION_SOUND1, 0) /* ADPCM samples */
	ROM_LOAD("c45-01.5", 0x00000, 0x20000, CRC(052997b2) SHA1(3aa8b4f759a1c196de39754a9ccdf4fabdbab388))
	ROM_LOAD("c45-02.4", 0x20000, 0x20000, CRC(2fc0a88e) SHA1(6a635671fa2518f74015429ce580d7b7f00299ad))
	ROM_LOAD("c45-03.3", 0x40000, 0x20000, CRC(0e1e5b5f) SHA1(a53d5ba01825f825e31a014cb4808f59ef86f0c9))
	ROM_LOAD("c45-04.2", 0x60000, 0x20000, CRC(6d081044) SHA1(2d98bde55621762509dfc645d9ca5e267b1757ae))
	ROM_LOAD("c45-05.1", 0x80000, 0x20000, CRC(6c59a808) SHA1(6264bbe4d7ad3070c6441859eb704a42910a82f0))

	ROM_REGION(0x20000, REGION_SOUND2, 0) /* Delta-T samples */
	ROM_LOAD("c45-06.31", 0x00000, 0x20000, CRC(6a7976d4) SHA1(a465f9bb874b1eff08742b33cc3c364703b281ca))

	ROM_REGION(0x02000, REGION_USER1, 0)
	ROM_LOAD("c45-xx.22", 0x00000, 0x02000, NO_DUMP) /* video board */
	/* Readme says 7 pals on video board and 6 on cpu board */
ROM_END

/* ( YEAR  NAME      PARENT    MACHINE   INPUT     INIT      MONITOR  COMPANY  FULLNAME */
GAME(1988, topland, 0, airsys, topland, 0, ROT0, "Taito", "Top Landing (World)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1990, ainferno, 0, airsys, ainferno, 0, ROT0, "Taito", "Air Inferno (World)", GAME_NOT_WORKING)
GAME(1990, ainfernou, ainferno, airsys, ainferno, 0, ROT0, "Taito America", "Air Inferno (US)", GAME_NOT_WORKING)

