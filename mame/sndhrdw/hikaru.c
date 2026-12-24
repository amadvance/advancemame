// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Hikaru sound boards
 *
 * Two boards with the same AICA, ARM7 and RTC of the NAOMI, and 8 MB of RAM.
 * The main one is always there, and the optional one is required by most of
 * the games. No schematics are known of the optional one: the games open the
 * external inputs of the main AICA while the other plays the music, so its
 * output is taken to be connected there.
 *
 * bus:
 *  700000 AICA -707fff
 *  702c00 bit 0, reset of the ARM7
 *  710000 RTC, seconds from 1950, high word
 *  710004 RTC, low word
 *  710008 RTC, write enable
 *  800000 RAM -ffffff
 */

#include "driver.h"
#include "timer.h"
#include "cpu/arm7/arm7core.h"
#include "sound/aica.h"
#include "includes/hikaru.h"

#define AICA_CLOCK 22579200

UINT32* hikaru_soundram[2];

static UINT32 rtc[2];
static UINT8 rtc_write_enable[2];
static UINT8 arm_reset[2];
static UINT8 main_irq[2];
static mame_timer* rtc_timer;

static void rtc_tick(int param)
{
	++rtc[0];
	++rtc[1];
}

static void arm_reset_w(int board, int state)
{
	arm_reset[board] = state;
	cpunum_set_input_line(HIKARU_CPU_SOUND + board, INPUT_LINE_RESET, state ? ASSERT_LINE : CLEAR_LINE);
}

static UINT16 aica_board_r(int board, unsigned reg, UINT16 mem_mask)
{
	return board ? aica_1_r(reg * 2, mem_mask) : aica_r(reg * 2, mem_mask);
}

static void aica_board_w(int board, unsigned reg, UINT16 data, UINT16 mem_mask)
{
	if (board)
		aica_1_w(reg * 2, data, mem_mask);
	else
		aica_w(reg * 2, data, mem_mask);
}

UINT32 hikaru_sound_r(int board, UINT32 offset, UINT32 mem_mask)
{
	if (offset >= 0x700000 && offset < 0x708000) {
		if (offset == 0x702c00)
			return arm_reset[board];
		return (UINT16)mem_mask != 0xffff ? aica_board_r(board, (offset & 0x7fff) / 4, mem_mask) : 0;
	}
	switch (offset) {
	case 0x000000 :
		/* tested by pharrier on the main board, to know that the optional one is present */
		return 4;
	case 0x710000 :
		return rtc[board] >> 16;
	case 0x710004 :
		return rtc[board] & 0xffff;
	}
	return 0;
}

void hikaru_sound_w(int board, UINT32 offset, UINT32 data, UINT32 mem_mask)
{
	if ((UINT16)mem_mask == 0xffff)
		return;
	if (offset >= 0x700000 && offset < 0x708000) {
		if (offset == 0x702c00 && !(mem_mask & 0xff))
			arm_reset_w(board, data & 1);
		aica_board_w(board, (offset & 0x7fff) / 4, data, mem_mask);
		return;
	}
	switch (offset) {
	case 0x710000 :
		if (rtc_write_enable[board])
			rtc[board] = (rtc[board] & 0xffff) | (data << 16);
		break;
	case 0x710004 :
		if (rtc_write_enable[board])
			rtc[board] = (rtc[board] & 0xffff0000) | (data & 0xffff);
		break;
	case 0x710008 :
		rtc_write_enable[board] = data & 1;
		break;
	}
}

static void aica_0_arm_irq(int state)
{
	cpunum_set_input_line(HIKARU_CPU_SOUND, ARM7_FIRQ_LINE, state ? ASSERT_LINE : CLEAR_LINE);
}

static void aica_1_arm_irq(int state)
{
	cpunum_set_input_line(HIKARU_CPU_SOUND + 1, ARM7_FIRQ_LINE, state ? ASSERT_LINE : CLEAR_LINE);
}

static void aica_0_main_irq(int state)
{
	main_irq[0] = state != 0;
	hikaru_sound_irq(main_irq[0] | main_irq[1]);
}

static void aica_1_main_irq(int state)
{
	main_irq[1] = state != 0;
	hikaru_sound_irq(main_irq[0] | main_irq[1]);
}

static const struct aica_interface aica_0_interface = {
	aica_0_arm_irq, aica_0_main_irq, 1
};

static const struct aica_interface aica_1_interface = {
	aica_1_arm_irq, aica_1_main_irq, 0
};

static READ32_HANDLER(arm_0_aica_r)
{
	return (UINT16)mem_mask != 0xffff ? aica_r(offset * 2, (UINT16)mem_mask) : 0;
}

static WRITE32_HANDLER(arm_0_aica_w)
{
	if ((UINT16)mem_mask != 0xffff)
		aica_w(offset * 2, (UINT16)data, (UINT16)mem_mask);
}

static READ32_HANDLER(arm_1_aica_r)
{
	return (UINT16)mem_mask != 0xffff ? aica_1_r(offset * 2, (UINT16)mem_mask) : 0;
}

static WRITE32_HANDLER(arm_1_aica_w)
{
	if ((UINT16)mem_mask != 0xffff)
		aica_1_w(offset * 2, (UINT16)data, (UINT16)mem_mask);
}

static ADDRESS_MAP_START(sound_0_map, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x007fffff) AM_RAM AM_BASE(&hikaru_soundram[0])
	AM_RANGE(0x00800000, 0x00807fff) AM_READWRITE(arm_0_aica_r, arm_0_aica_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(sound_1_map, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x007fffff) AM_RAM AM_BASE(&hikaru_soundram[1])
	AM_RANGE(0x00800000, 0x00807fff) AM_READWRITE(arm_1_aica_r, arm_1_aica_w)
ADDRESS_MAP_END

void hikaru_sound_init(void)
{
	int i;

	aica_set_ram(0, hikaru_soundram[0], HIKARU_SOUNDRAM_SIZE);
	aica_set_ram(1, hikaru_soundram[1], HIKARU_SOUNDRAM_SIZE);
	aica_connect(0, 1);
	/*
	 * The sound program of Brave Firefighters starts looking for a playing
	 * voice after its last one, and goes on in the memory until it finds a
	 * byte with the high bit set. With an empty memory it takes seconds, and
	 * the game gives up loading its first sounds.
	 */
	for (i = 0; i < 2; ++i)
		memset(hikaru_soundram[i], 0xff, HIKARU_SOUNDRAM_SIZE);
	/* the RTC counts the seconds from 1950 */
	rtc[0] = rtc[1] = (UINT32)mame_get_time(NULL) + 631152000U;
	rtc_timer = timer_alloc(rtc_tick);
	timer_adjust(rtc_timer, TIME_IN_SEC(1), 0, TIME_IN_SEC(1));

	state_save_register_global_array(rtc);
	state_save_register_global_array(rtc_write_enable);
	state_save_register_global_array(arm_reset);
	state_save_register_global_array(main_irq);
}

void hikaru_sound_reset(void)
{
	int i;

	for (i = 0; i < 2; ++i) {
		rtc_write_enable[i] = 0;
		arm_reset_w(i, 1);
	}
}

MACHINE_DRIVER_START(hikaru_sound)
	MDRV_CPU_ADD_TAG("audio", ARM7, AICA_CLOCK / 8)
	MDRV_CPU_PROGRAM_MAP(sound_0_map, 0)

	MDRV_CPU_ADD_TAG("audio2", ARM7, AICA_CLOCK / 8)
	MDRV_CPU_PROGRAM_MAP(sound_1_map, 0)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(AICA, AICA_CLOCK)
	MDRV_SOUND_CONFIG(aica_0_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)

	MDRV_SOUND_ADD(AICA, AICA_CLOCK)
	MDRV_SOUND_CONFIG(aica_1_interface)
MACHINE_DRIVER_END

