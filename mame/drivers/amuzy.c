// license:BSD-3-Clause
// copyright-holders:R. Belmont
/**
 * amuzy.cpp - Amuzy cartridge arcade/medal system
 *
 * Amuzy HA01-00053 MAIN PCB
 *
 * H8/3007 CPU
 * 20 MHz XTAL (near H8)
 * 2x D43256BGU-70LL RAM (near H8)
 * Yamaha YGV625-H sprite processor and CRTC
 * NEC DX-102 (I/O chip?)
 * 12.8TQ XTAL (near DX-102)
 * Lattice iM4A5-32 CPLD (marked FVS1A)
 * NEC D4992 RTC
 * CR2032 battery
 * OKI M9810B sound
 * blue resonator (near M9810B) marked 409C 849, i.e. 4.096 MHz
 * 93C46A serial EEPROM at U15 (settings and meters)
 * coin hopper
 *
 * The control box is shared by all games: a cartridge holds the program
 * (U1), the OKI samples (U2) and the sprite data (U3). The BIOS part of
 * the program provides a management menu (TEST -> TEST, then UP/DOWN and
 * SERVICE) with an I/O test, monitor colour test, RAM test, sound test,
 * meter display and settings. Holding UP+DOWN at power on offers a backup
 * data clear.
 */

/**
 * Differences from MAME:
 *
 * - Only Katori Attack and Shippe Champion are included, the other games
 *   of the system are medal and slot machine games.
 * - The uPD4992 RTC is reduced to a clock that reads the host time at
 *   start and then follows the emulated time; writes to the time
 *   registers are ignored.
 * - The lamps are not output.
 * - The hopper uses the old ticket dispenser.
 */

#include "driver.h"
#include "cpu/h83002/h83002.h"
#include "machine/eeprom.h"
#include "machine/ticket.h"
#include "sound/okim9810.h"
#include "includes/ygv625.h"

#include <time.h>

static UINT8 amuzy_port6;
static UINT8 amuzy_portb;
static time_t amuzy_rtc_base;

/* 93C46 serial EEPROM: port 6 bit 1 = CLK, bit 2 = DI, bit 7 = DO; port 8 bit 0 = CS */
static READ8_HANDLER(amuzy_port6_r)
{
	return (amuzy_port6 & 0x7f) | (EEPROM_read_bit() ? 0x80 : 0x00);
}

static WRITE8_HANDLER(amuzy_port6_w)
{
	amuzy_port6 = data;
	EEPROM_write_bit((data >> 2) & 1);
	EEPROM_set_clock_line((data & 0x02) ? ASSERT_LINE : CLEAR_LINE);
}

static WRITE8_HANDLER(amuzy_port8_w)
{
	EEPROM_set_cs_line((data & 0x01) ? CLEAR_LINE : ASSERT_LINE);
}

static READ8_HANDLER(amuzy_port7_r)
{
	UINT8 data = readinputport(0);

	/* the hopper sense line is low while a coin is paid out */
	if (ticket_dispenser_0_r(0) & 0x80)
		data &= ~0x10;

	return data;
}

static WRITE8_HANDLER(amuzy_porta_w)
{
	coin_counter_w(0, (data >> 4) & 1);
	coin_counter_w(1, (data >> 5) & 1);
	coin_counter_w(2, (data >> 6) & 1);
}

static READ8_HANDLER(amuzy_portb_r)
{
	return (readinputport(1) & 0xf8) | (amuzy_portb & 0x07);
}

static WRITE8_HANDLER(amuzy_portb_w)
{
	ticket_dispenser_0_w(0, (data & 0x01) ? 0x80 : 0);
	/* lockouts are released (bits high) while the game accepts coins and pulled low in the BIOS menus */
	coin_lockout_w(0, !(data & 0x04));
	coin_lockout_w(1, !(data & 0x02));
	coin_lockout_w(2, !(data & 0x02));
	amuzy_portb = data;
}

static UINT8 to_bcd(int value)
{
	return ((value / 10) << 4) | (value % 10);
}

static READ16_HANDLER(amuzy_rtc_r)
{
	time_t now = amuzy_rtc_base + (time_t)timer_get_time();
	struct tm* t = localtime(&now);

	switch (offset) {
	case 0 : return to_bcd(t->tm_sec);
	case 1 : return to_bcd(t->tm_min);
	case 2 : return to_bcd(t->tm_hour);
	case 3 : return ((t->tm_year & 3) << 4) | t->tm_wday;
	case 4 : return to_bcd(t->tm_mday);
	case 5 : return to_bcd(t->tm_mon + 1);
	case 6 : return to_bcd(t->tm_year % 100);
	}

	return 0;
}

static READ16_HANDLER(amuzy_oki_r)
{
	return OKIM9810_status_0_r(0);
}

static WRITE16_HANDLER(amuzy_oki_w)
{
	if (ACCESSING_LSB)
		OKIM9810_data_0_w(0, data & 0xff);
}

static WRITE16_HANDLER(amuzy_oki_tmp_w)
{
	if (ACCESSING_LSB)
		OKIM9810_tmp_0_w(0, data & 0xff);
}

static ADDRESS_MAP_START(amuzy_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x07ffff) AM_ROM
	AM_RANGE(0x200000, 0x20ffff) AM_RAM
	AM_RANGE(0x220000, 0x22000f) AM_READWRITE(amuzy_rtc_r, MWA16_NOP)
	AM_RANGE(0x400000, 0x400001) AM_READWRITE(amuzy_oki_r, amuzy_oki_w)
	AM_RANGE(0x400002, 0x400003) AM_WRITE(amuzy_oki_tmp_w)
	AM_RANGE(0x600000, 0x603fff) AM_READWRITE(ygv625_r, ygv625_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(amuzy_io, ADDRESS_SPACE_IO, 8)
	AM_RANGE(H8_PORT6, H8_PORT6) AM_READWRITE(amuzy_port6_r, amuzy_port6_w)
	AM_RANGE(H8_PORT7, H8_PORT7) AM_READ(amuzy_port7_r)
	AM_RANGE(H8_PORT8, H8_PORT8) AM_WRITE(amuzy_port8_w)
	AM_RANGE(H8_PORTA, H8_PORTA) AM_WRITE(amuzy_porta_w)
	AM_RANGE(H8_PORTB, H8_PORTB) AM_READWRITE(amuzy_portb_r, amuzy_portb_w)
ADDRESS_MAP_END

INPUT_PORTS_START(amuzy)
	PORT_START_TAG("IN0") /* H8 port 7 */
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON4)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_SPECIAL) /* hopper sense */
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN1) /* 100 Yen */
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_COIN2) /* 10 Yen */
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_COIN3) /* Medal */

	PORT_START_TAG("IN1") /* H8 port B */
	PORT_BIT(0x07, IP_ACTIVE_LOW, IPT_UNUSED) /* outputs */
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED) /* battery OK when high */
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_VOLUME_DOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_VOLUME_UP)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_SERVICE_NO_TOGGLE(0x80, IP_ACTIVE_LOW)
INPUT_PORTS_END

static NVRAM_HANDLER(amuzy)
{
	if (read_or_write) {
		EEPROM_save(file);
	} else {
		EEPROM_init(&eeprom_interface_93C46);
		if (file)
			EEPROM_load(file);
	}
}

static MACHINE_RESET(amuzy)
{
	amuzy_port6 = 0;
	amuzy_portb = 0;
	amuzy_rtc_base = time(0);
	ygv625_reset();
}

static VIDEO_START(amuzy)
{
	return ygv625_start(REGION_GFX1);
}

static VIDEO_UPDATE(amuzy)
{
	ygv625_update(bitmap, cliprect);
}

static struct OKIM9810interface amuzy_okim9810_intf =
{
	REGION_SOUND1
};

static MACHINE_DRIVER_START(amuzy)
	MDRV_CPU_ADD_TAG("main", H83007, 20000000)
	MDRV_CPU_PROGRAM_MAP(amuzy_map, 0)
	MDRV_CPU_IO_MAP(amuzy_io, 0)

	/* 6.422 MHz pixel clock, 407x263 total */
	MDRV_FRAMES_PER_SECOND(6422000.0 / (407 * 263))
	MDRV_VBLANK_DURATION(1000000.0 * 23 * 407 / 6422000)

	MDRV_MACHINE_RESET(amuzy)
	MDRV_NVRAM_HANDLER(amuzy)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(320, 240)
	MDRV_VISIBLE_AREA(0, 319, 0, 239)
	MDRV_PALETTE_LENGTH(0)

	MDRV_VIDEO_START(amuzy)
	MDRV_VIDEO_UPDATE(amuzy)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(OKIM9810, 4096000)
	MDRV_SOUND_CONFIG(amuzy_okim9810_intf)
	MDRV_SOUND_ROUTE(0, "left", 0.30)
	MDRV_SOUND_ROUTE(1, "right", 0.30)
MACHINE_DRIVER_END

ROM_START(shpchamp)
	ROM_REGION(0x80000, REGION_CPU1, 0)
	ROM_LOAD16_WORD_SWAP("s29al004.u1", 0x000000, 0x080000, CRC(194dc931) SHA1(eae05e6627d09daa4b71154f665237348bf0947c))

	ROM_REGION(0x1000000, REGION_SOUND1, ROMREGION_ERASEFF)
	ROM_LOAD("s29al016.u2", 0x000000, 0x200000, CRC(1c3d4fe9) SHA1(5907c60ea526258937affb0285cd34ac23176c6d))

	ROM_REGION(0x200000, REGION_GFX1, 0)
	ROM_LOAD16_WORD_SWAP("s29al016.u3", 0x000000, 0x200000, CRC(24939e4b) SHA1(1ca8252dc60de4288b5f7ee794e9bf85821d1160))
ROM_END

ROM_START(katori)
	ROM_REGION(0x80000, REGION_CPU1, 0)
	ROM_LOAD16_WORD_SWAP("29f400.u1", 0x000000, 0x080000, CRC(34b03727) SHA1(16d18ff7d322f1c1b297de89de3737d407c5a27e))

	ROM_REGION(0x1000000, REGION_SOUND1, ROMREGION_ERASEFF)
	ROM_LOAD("29f016.u2", 0x000000, 0x200000, CRC(ee7f2bb6) SHA1(1638d5196499fd3669a97fc9e64adacf59bc6108))

	ROM_REGION(0x200000, REGION_GFX1, 0)
	ROM_LOAD16_WORD_SWAP("mx29lv160.u3", 0x000000, 0x200000, CRC(0777b1dc) SHA1(507539b36923121fa9db6fbc35726a33f98e66c8))
ROM_END

static DRIVER_INIT(amuzy_common)
{
	ticket_dispenser_init(100, TICKET_MOTOR_ACTIVE_HIGH, TICKET_STATUS_ACTIVE_HIGH);
}

/*
 * The cartridge wires the OKI's A20 to the byte select pin of the sample
 * flash, so a word-mode dump of the chip holds the two 1 MB halves of the
 * OKI's address space interleaved byte by byte.
 */
static DRIVER_INIT(amuzy)
{
	UINT8* rom = memory_region(REGION_SOUND1);
	UINT8* copy = malloc_or_die(0x200000);
	UINT32 i;

	memcpy(copy, rom, 0x200000);
	for (i = 0; i < 0x100000; ++i) {
		rom[i] = copy[2 * i];
		rom[0x100000 + i] = copy[2 * i + 1];
	}
	free(copy);

	init_amuzy_common();
}

GAME(2005, katori, 0, amuzy, amuzy, amuzy_common, ROT0, "Amuzy Corporation", "Katori Attack (Japan, ver 1.03)", 0)
GAME(2008, shpchamp, 0, amuzy, amuzy, amuzy, ROT0, "Amuzy Corporation", "Shippe Champion (Japan, ver 1.02)", 0)

