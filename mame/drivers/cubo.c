// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Mariusz Wojcieszek, Ernesto Corvi, Dirk Best, Stephane Humbert
/*
 * Cubo CD32 (additional hardware and games by CD Express, Milan, Italy)
 */

/*
 * Differences from MAME:
 * The visible area has 672 columns instead of 724, the low resolution screen of
 * 320 pixels with a border of 8 at each side.
 */

#include "driver.h"
#include "cpu/m68000/m68000.h"
#include "sound/cdda.h"
#include "includes/amiga.h"
#include "includes/cubo.h"
#include "machine/6526cia.h"
#include "machine/i2cmem.h"

/* state of the functions */
static int handle_cd32_joystick_cia_oldstate[2];

static int rom_overlay;

/**
 * Install the handlers of the ROM overlay, also after loading a state
 */
static void install_rom_overlay(void)
{
	if (rom_overlay)
		memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0, 0x1fffff, 0, 0, MWA32_NOP);
	else
		memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0, 0x1fffff, 0, 0, MWA32_BANK1);
}

static WRITE32_HANDLER(aga_overlay_w)
{
	if (!(mem_mask & 0x00ff0000)) {
		/* ROM overlay must also inhibit writes into the chip RAM underneath. */
		memory_set_bank(1, (data >> 16) & 1);
		rom_overlay = (data >> 16) & 1;
		install_rom_overlay();
	}
}
static void handle_cd32_joystick_cia(UINT8 pra, UINT8 dra);
static void cd32_cia_0_porta_w(UINT8 data)
{
	sndti_set_output_gain(SOUND_CDDA, 0, 0, (data & 1) ? 0.0 : 1.0);
	handle_cd32_joystick_cia(data, cia_read(0, 2));
}
static READ32_HANDLER(cd32_cia_r)
{
	UINT32 result = 0xffffffff;
	if ((mem_mask & 0xffff0000) != 0xffff0000) result = (result & 0xffff) | (amiga_cia_r(offset * 2, mem_mask >> 16) << 16);
	if ((mem_mask & 0x0000ffff) != 0x0000ffff) result = (result & 0xffff0000) | amiga_cia_r(offset * 2 + 1, mem_mask);
	return result;
}
static WRITE32_HANDLER(cd32_cia_w)
{
	if ((mem_mask & 0xffff0000) != 0xffff0000) amiga_cia_w(offset * 2, data >> 16, mem_mask >> 16);
	if ((mem_mask & 0x0000ffff) != 0x0000ffff) amiga_cia_w(offset * 2 + 1, data, mem_mask);
}
static READ32_HANDLER(cd32_custom_r)
{
	UINT32 result = 0xffffffff;
	if ((mem_mask & 0xffff0000) != 0xffff0000) result = (result & 0xffff) | (amiga_custom_r(offset * 2, mem_mask >> 16) << 16);
	if ((mem_mask & 0x0000ffff) != 0x0000ffff) result = (result & 0xffff0000) | amiga_custom_r(offset * 2 + 1, mem_mask);
	return result;
}
static WRITE32_HANDLER(cd32_custom_w)
{
	if ((mem_mask & 0xffff0000) != 0xffff0000) amiga_custom_w(offset * 2, data >> 16, mem_mask >> 16);
	if ((mem_mask & 0x0000ffff) != 0x0000ffff) amiga_custom_w(offset * 2 + 1, data, mem_mask);
}
static ADDRESS_MAP_START(cd32_map, ADDRESS_SPACE_PROGRAM, 32)
	ADDRESS_MAP_FLAGS(AMEF_UNMAP(1))
	AM_RANGE(0x000000, 0x1fffff) AM_RAMBANK(1) AM_BASE(&amiga_chip_ram32) AM_SIZE(&amiga_chip_ram_size)
	AM_RANGE(0x800000, 0x800003) AM_READ(input_port_9_dword_r)
	AM_RANGE(0x800010, 0x800013) AM_READ(input_port_10_dword_r)
	AM_RANGE(0xb80000, 0xb8003f) AM_READWRITE(amiga_akiko32_r, amiga_akiko32_w)
	AM_RANGE(0xbfa000, 0xbfa003) AM_WRITE(aga_overlay_w)
	AM_RANGE(0xbfd000, 0xbfefff) AM_READWRITE(cd32_cia_r, cd32_cia_w)
	AM_RANGE(0xc00000, 0xdfffff) AM_READWRITE(cd32_custom_r, cd32_custom_w) AM_BASE((UINT32**)&amiga_custom_regs)
	AM_RANGE(0xe00000, 0xe7ffff) AM_ROM AM_REGION(REGION_USER1, 0x80000)
	AM_RANGE(0xf80000, 0xffffff) AM_ROM AM_REGION(REGION_USER1, 0)
ADDRESS_MAP_END

static UINT16 potgo_value = 0;
static int cd32_shifter[2];
static void (*cubocd32_input_hack)(void) = 0;

static void cubocd32_potgo_w(UINT16 data)
{
	int i;

	if (cubocd32_input_hack != NULL)
		cubocd32_input_hack();

	potgo_value = potgo_value & 0x5500;
	potgo_value |= data & 0xaa00;

	for (i = 0; i < 8; i += 2) {
		UINT16 dir = 0x0200 << i;
		if (data & dir) {
			UINT16 d = 0x0100 << i;
			potgo_value &= ~d;
			potgo_value |= data & d;
		}
	}
	for (i = 0; i < 2; i++) {
		UINT16 p5dir = 0x0200 << (i * 4);
		UINT16 p5dat = 0x0100 << (i * 4);
		if ((potgo_value & p5dir) && (potgo_value & p5dat))
			cd32_shifter[i] = 8;
	}
}

static void handle_cd32_joystick_cia(UINT8 pra, UINT8 dra)
{
	int i;

	for (i = 0; i < 2; i++) {
		UINT8 but = 0x40 << i;
		UINT16 p5dir = 0x0200 << (i * 4);
		UINT16 p5dat = 0x0100 << (i * 4);

		if (!(potgo_value & p5dir) || !(potgo_value & p5dat)) {
			if ((dra & but) && (pra & but) != handle_cd32_joystick_cia_oldstate[i]) {
				if (!(pra & but)) {
					cd32_shifter[i]--;
					if (cd32_shifter[i] < 0)
						cd32_shifter[i] = 0;
				}
			}
		}
		handle_cd32_joystick_cia_oldstate[i] = pra & but;
	}
}

static UINT16 handle_joystick_potgor(UINT16 potgor)
{
	static const char* const player_portname[] = { "P2", "P1" };
	int i;

	for (i = 0; i < 2; i++) {
		UINT16 p9dir = 0x0800 << (i * 4);
		UINT16 p9dat = 0x0400 << (i * 4);
		UINT16 p5dir = 0x0200 << (i * 4);
		UINT16 p5dat = 0x0100 << (i * 4);

		potgor &= ~p5dat;
		potgor |= potgo_value & p5dat;
		if (!(potgo_value & p9dir))
			potgor |= p9dat;

		if ((potgo_value & p5dir) && (potgo_value & p5dat))
			cd32_shifter[i] = 8;

		if (cd32_shifter[i] == 0)
			potgor &= ~p9dat;
		if (cd32_shifter[i] >= 2 && (readinputportbytag(player_portname[i]) & (1 << (cd32_shifter[i] - 2))))
			potgor &= ~p9dat;
	}
	return potgor;
}

static UINT32 cubo_input(void* param)
{
	return handle_joystick_potgor(potgo_value) >> 10;
}

static INPUT_PORTS_START(cd32)
	PORT_START_TAG("CIA0PORTA")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("CIA0PORTB")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("JOY0DAT")
	PORT_BIT(0x0303, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(amiga_joystick_convert, "P2JOY")
	PORT_BIT(0xfcfc, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("JOY1DAT")
	PORT_BIT(0x0303, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(amiga_joystick_convert, "P1JOY")
	PORT_BIT(0xfcfc, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("POTGO")
	PORT_BIT(0x4400, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(cubo_input, 0)
	PORT_BIT(0xbbff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P1JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP)    PORT_PLAYER(1)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN)  PORT_PLAYER(1)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT)  PORT_PLAYER(1)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_PLAYER(1)

	PORT_START_TAG("P2JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP)    PORT_PLAYER(2)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN)  PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT)  PORT_PLAYER(2)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_PLAYER(2)

	PORT_START_TAG("P1")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1) PORT_NAME("P1 Play/Pause")
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(1) PORT_NAME("P1 Left Trigger/Rewind")
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(1) PORT_NAME("P1 Right Trigger/Forward")
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(1) PORT_NAME("P1 Green/Stop")
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_PLAYER(1) PORT_NAME("P1 Yellow/Shuffle")
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON6) PORT_PLAYER(1) PORT_NAME("P1 Red/Select")
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON7) PORT_PLAYER(1) PORT_NAME("P1 Blue/Loop")
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON8) PORT_PLAYER(1)

	PORT_START_TAG("P2")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Play/Pause")
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(2) PORT_NAME("P2 Left Trigger/Rewind")
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(2) PORT_NAME("P2 Right Trigger/Forward")
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(2) PORT_NAME("P2 Green/Stop")
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_PLAYER(2) PORT_NAME("P2 Yellow/Shuffle")
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON6) PORT_PLAYER(2) PORT_NAME("P2 Red/Select")
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON7) PORT_PLAYER(2) PORT_NAME("P2 Blue/Loop")
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON8) PORT_PLAYER(2)

	PORT_START_TAG("DIPSW1")
	PORT_DIPNAME(0x01, 0x01, "DSW1 1")
	PORT_DIPSETTING(0x01, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x02, 0x02, "DSW1 2")
	PORT_DIPSETTING(0x02, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x04, 0x04, "DSW1 3")
	PORT_DIPSETTING(0x04, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x08, 0x08, "DSW1 4")
	PORT_DIPSETTING(0x08, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x10, 0x10, "DSW1 5")
	PORT_DIPSETTING(0x10, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x20, 0x20, "DSW1 6")
	PORT_DIPSETTING(0x20, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x40, 0x40, "DSW1 6")
	PORT_DIPSETTING(0x40, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x80, 0x80, "DSW1 8")
	PORT_DIPSETTING(0x80, "Reset")
	PORT_DIPSETTING(0x00, "Set")

	PORT_START_TAG("DIPSW2")
	PORT_DIPNAME(0x01, 0x01, "DSW2 1")
	PORT_DIPSETTING(0x01, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x02, 0x02, "DSW2 2")
	PORT_DIPSETTING(0x02, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x04, 0x04, "DSW2 3")
	PORT_DIPSETTING(0x04, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x08, 0x08, "DSW2 4")
	PORT_DIPSETTING(0x08, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x10, 0x10, "DSW2 5")
	PORT_DIPSETTING(0x10, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x20, 0x20, "DSW2 6")
	PORT_DIPSETTING(0x20, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x40, 0x40, "DSW2 7")
	PORT_DIPSETTING(0x40, "Reset")
	PORT_DIPSETTING(0x00, "Set")
	PORT_DIPNAME(0x80, 0x80, "DSW2 8")
	PORT_DIPSETTING(0x80, "Reset")
	PORT_DIPSETTING(0x00, "Set")

INPUT_PORTS_END

static INPUT_PORTS_START(cndypuzl)
	PORT_INCLUDE(cd32)

	PORT_MODIFY("P1")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P2")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("DIPSW1")
	PORT_BIT(0x003f, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_SERVICE(0x0040, IP_ACTIVE_HIGH)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_COIN1)

	PORT_MODIFY("DIPSW2")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNKNOWN)

INPUT_PORTS_END

static INPUT_PORTS_START(haremchl)
	PORT_INCLUDE(cd32)

	PORT_MODIFY("P1")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P2")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("DIPSW1")
	PORT_BIT(0x003f, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_SERVICE(0x0040, IP_ACTIVE_HIGH)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_COIN1)

	PORT_MODIFY("DIPSW2")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNKNOWN)

INPUT_PORTS_END

static INPUT_PORTS_START(lsrquiz)
	PORT_INCLUDE(cd32)

	PORT_MODIFY("P1JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P2JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P1")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(1)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P2")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("DIPSW1")
	PORT_BIT(0x003f, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_SERVICE(0x0040, IP_ACTIVE_HIGH)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_COIN1)

	PORT_MODIFY("DIPSW2")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNKNOWN)

INPUT_PORTS_END

static INPUT_PORTS_START(lsrquiz2)
	PORT_INCLUDE(cd32)

	PORT_MODIFY("P1JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P2JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P1")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(1)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P2")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("DIPSW1")
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(3)
	PORT_DIPNAME(0x0010, 0x0000, DEF_STR(Free_Play))
	PORT_DIPSETTING(0x0000, DEF_STR(Off))
	PORT_DIPSETTING(0x0010, DEF_STR(On))
	PORT_DIPNAME(0x0020, 0x0000, "Speed")
	PORT_DIPSETTING(0x0000, DEF_STR(Normal))
	PORT_DIPSETTING(0x0020, "Ultra Turbo")
	PORT_SERVICE(0x0040, IP_ACTIVE_HIGH)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_COIN1)

	PORT_MODIFY("DIPSW2")
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(4)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(4)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(4)
	PORT_BIT(0x00f0, IP_ACTIVE_HIGH, IPT_UNKNOWN)

INPUT_PORTS_END

static INPUT_PORTS_START(lasstixx)
	PORT_INCLUDE(cd32)

	PORT_MODIFY("CIA0PORTA")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START1)

	PORT_MODIFY("P2JOY")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P1")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("P2")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	PORT_MODIFY("DIPSW1")
	PORT_BIT(0x003f, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_SERVICE(0x0040, IP_ACTIVE_HIGH)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_COIN1)

	PORT_MODIFY("DIPSW2")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNKNOWN)

INPUT_PORTS_END

static INPUT_PORTS_START(eldoralg)
	PORT_INCLUDE(cd32)

	PORT_MODIFY("P1")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_BUTTON7) PORT_NAME("P1 G") PORT_PLAYER(1)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_BUTTON6) PORT_NAME("P1 F") PORT_PLAYER(1)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("P1 C") PORT_PLAYER(1)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("P1 D") PORT_PLAYER(1)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("P1 A") PORT_PLAYER(1)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_NAME("P1 E") PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("P1 B") PORT_PLAYER(1)

	PORT_MODIFY("P2")
	PORT_BIT(0x0001, IP_ACTIVE_HIGH, IPT_BUTTON7) PORT_NAME("P2 G") PORT_PLAYER(2)
	PORT_BIT(0x0002, IP_ACTIVE_HIGH, IPT_BUTTON6) PORT_NAME("P2 F") PORT_PLAYER(2)
	PORT_BIT(0x0004, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("P2 C") PORT_PLAYER(2)
	PORT_BIT(0x0008, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("P2 D") PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("P2 A") PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_NAME("P2 E") PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("P2 B") PORT_PLAYER(2)

	PORT_MODIFY("DIPSW1")
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_COIN1)

	PORT_MODIFY("DIPSW2")
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_COIN2)
INPUT_PORTS_END

static struct CustomSound_interface amiga_custom_interface =
{
	amiga_sh_start
};

void amiga_machine_state_save_register(void);

static MACHINE_START(cubo)
{
	state_save_register_global(rom_overlay);
	state_save_register_func_postload(install_rom_overlay);
	state_save_register_global(potgo_value);
	state_save_register_global_array(cd32_shifter);
	state_save_register_global_array(handle_cd32_joystick_cia_oldstate);

	amiga_machine_state_save_register();

	return 0;
}

static MACHINE_DRIVER_START(cd32)

	MDRV_CPU_ADD(M68EC020, 14187580)
	MDRV_CPU_PROGRAM_MAP(cd32_map, 0)
	MDRV_CPU_VBLANK_INT(amiga_scanline_callback, 312)

	MDRV_FRAMES_PER_SECOND(50)
	MDRV_VBLANK_DURATION(0)

	MDRV_MACHINE_START(cubo)
	MDRV_MACHINE_RESET(amiga)
	MDRV_NVRAM_HANDLER(cd32)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_UPDATE_BEFORE_VBLANK)
	MDRV_SCREEN_SIZE(512 * 2, 312)
	MDRV_VISIBLE_AREA((129 - 8) * 2, (449 + 8) * 2 - 1, 44 - 8, 300 + 8 - 1)
	MDRV_PALETTE_LENGTH(32768)

	MDRV_VIDEO_START(amiga_aga)
	MDRV_VIDEO_UPDATE(generic_bitmapped)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(CUSTOM, 3579545)
	MDRV_SOUND_CONFIG(amiga_custom_interface)
	MDRV_SOUND_ROUTE(0, "left", 0.25)
	MDRV_SOUND_ROUTE(1, "right", 0.25)
	MDRV_SOUND_ROUTE(2, "right", 0.25)
	MDRV_SOUND_ROUTE(3, "left", 0.25)

	MDRV_SOUND_ADD(CDDA, 0)
	MDRV_SOUND_ROUTE(0, "left", 0.50)
	MDRV_SOUND_ROUTE(1, "right", 0.50)
MACHINE_DRIVER_END

#define CD32_BIOS \
	ROM_REGION32_BE(0x100000, REGION_USER1, 0) \
	ROM_LOAD16_WORD("391640-03.u6a", 0x000000, 0x100000, CRC(d3837ae4) SHA1(06807db3181637455f4d46582d9972afec8956d9)) \

ROM_START(cubo)
	CD32_BIOS
ROM_END

ROM_START(cndypuzl)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("cndypuzl", 0, BAD_DUMP SHA1(5f41ed3521b3e05d233ac1245b78cb0b118b2b90))
ROM_END

ROM_START(haremchl)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("haremchl", 0, BAD_DUMP SHA1(abbab347c0d7c5eef0465d0eee770754a452e874))
ROM_END

ROM_START(lsrquiz)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("lsrquiz", 0, BAD_DUMP SHA1(41fb6cd0c9d36bd77e9c3db69d36801edc791e96))
ROM_END

ROM_START(lsrquiz2i)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("lsrquiz2", 0, BAD_DUMP SHA1(78e261df1c548fa492e6cf37a9469640bb8816bf))
ROM_END

ROM_START(lsrquizg)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("laserquizgreek2pro", 0, BAD_DUMP SHA1(8538915b4a0078f19197a5562e37ed3e6d0429a4))
ROM_END

ROM_START(lasstixx)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("lasstixx", 0, BAD_DUMP SHA1(b8f6138e1f1840c193e786c56dab03c512f3e21f))
ROM_END

ROM_START(odeontw)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("twister32_17_3", 0, BAD_DUMP SHA1(a40ec484708e22059f7186415283084ebf01323e))
ROM_END

ROM_START(odeontw2)
	CD32_BIOS

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("odeontw2", 0, BAD_DUMP SHA1(f39e09f35b65a6ae9f1eba4a22f970626b7d3b71))
ROM_END

static void cubo_reset(void)
{
	aga_overlay_w(0, 0x10000, 0);
	potgo_value = 0;
	cd32_shifter[0] = cd32_shifter[1] = 8;
}

static UINT8 cubo_cia_porta_r(void)
{
	return readinputportbytag("CIA0PORTA");
}

static DRIVER_INIT(cd32)
{
	static const amiga_machine_interface intf =
	{
		AGA_CHIP_RAM_MASK,
		cubo_cia_porta_r, 0, cd32_cia_0_porta_w, 0,
		0, 0, 0, 0,
		0, 0, 0, 0, 0, cubo_reset,
		cubocd32_potgo_w, FLAGS_AGA_CHIPSET
	};
	amiga_machine_config(&intf);
	memory_configure_bank(1, 0, 1, amiga_chip_ram32, 0);
	memory_configure_bank(1, 1, 1, memory_region(REGION_USER1), 0);
	memory_set_bank(1, 1);
	amiga_akiko_init();
	cubocd32_input_hack = 0;
}

/**
 * The cabinet coin gate is supplied by the undumped protection controller.
 */
static void cndypuzl_input_hack(void)
{
	if (activecpu_get_pc() < amiga_chip_ram_size) {

		UINT32 r_A5 = activecpu_get_reg(M68K_A5);
		amiga_chip_ram_w(r_A5 - 0x7ebe, 0x0000);
	}
}

static DRIVER_INIT(cndypuzl)
{
	init_cd32();
	cubocd32_input_hack = cndypuzl_input_hack;
}

static void haremchl_input_hack(void)
{
	if (activecpu_get_pc() < amiga_chip_ram_size) {

		UINT32 r_A5 = activecpu_get_reg(M68K_A5);
		UINT32 r_A2 = (amiga_chip_ram_r(r_A5 - 0x7f00 + 0) << 16) | (amiga_chip_ram_r(r_A5 - 0x7f00 + 2));
		amiga_chip_ram_w8(r_A2 + 0x1f, 0x00);
	}
}

static DRIVER_INIT(haremchl)
{
	init_cd32();
	cubocd32_input_hack = haremchl_input_hack;
}

static void lsrquiz_input_hack(void)
{
	if (activecpu_get_pc() < amiga_chip_ram_size) {

		UINT32 r_A5 = activecpu_get_reg(M68K_A5);
		UINT32 r_A2 = (amiga_chip_ram_r(r_A5 - 0x7fe0 + 0) << 16) | (amiga_chip_ram_r(r_A5 - 0x7fe0 + 2));
		amiga_chip_ram_w8(r_A2 + 0x13, 0x00);
	}
}

static DRIVER_INIT(lsrquiz)
{
	init_cd32();
	cubocd32_input_hack = lsrquiz_input_hack;
}

static void lsrquiz2_input_hack(void)
{
	if (activecpu_get_pc() < amiga_chip_ram_size) {

		UINT32 r_A5 = activecpu_get_reg(M68K_A5);
		UINT32 r_A2 = (amiga_chip_ram_r(r_A5 - 0x7fdc + 0) << 16) | (amiga_chip_ram_r(r_A5 - 0x7fdc + 2));
		amiga_chip_ram_w8(r_A2 + 0x17, 0x00);
	}
}

static DRIVER_INIT(lsrquiz2)
{
	init_cd32();
	cubocd32_input_hack = lsrquiz2_input_hack;
}

static void lasstixx_input_hack(void)
{
	if (activecpu_get_pc() < amiga_chip_ram_size) {

		UINT32 r_A5 = activecpu_get_reg(M68K_A5);
		UINT32 r_A2 = (amiga_chip_ram_r(r_A5 - 0x7fa2 + 0) << 16) | (amiga_chip_ram_r(r_A5 - 0x7fa2 + 2));
		amiga_chip_ram_w8(r_A2 + 0x24, 0x00);
	}
}

static DRIVER_INIT(lasstixx)
{
	init_cd32();
	cubocd32_input_hack = lasstixx_input_hack;
}

GAME(1993, cubo, 0, cd32, cd32, cd32, ROT0, "Commodore", "Cubo BIOS", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_IS_BIOS)
GAME(1995, cndypuzl, cubo, cd32, cndypuzl, cndypuzl, ROT0, "CD Express", "Candy Puzzle (v1.0)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1995, haremchl, cubo, cd32, haremchl, haremchl, ROT0, "CD Express", "Harem Challenge", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1995, lsrquiz, cubo, cd32, lsrquiz, lsrquiz, ROT0, "CD Express", "Laser Quiz Italy", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAME(1995, lsrquizg, cubo, cd32, lsrquiz, lsrquiz, ROT0, "CD Express", "Laser Quiz Greece", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAME(1995, lsrquiz2i, cubo, cd32, lsrquiz2, lsrquiz2, ROT0, "CD Express", "Laser Quiz 2 Italy (v1.0)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAME(1995, lasstixx, cubo, cd32, lasstixx, lasstixx, ROT0, "CD Express", "Laser Strixx 2", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1998, odeontw, cubo, cd32, eldoralg, cd32, ROT0, "CD Express", "Odeon Twister (v1.4)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAME(1998, odeontw2, cubo, cd32, eldoralg, cd32, ROT0, "CD Express", "Odeon Twister 2 (v202.19)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)

