// license:BSD-3-Clause
// copyright-holders:Tomasz Slanina, Roberto Fresca
/*
 * Driver by Tomasz Slanina  dox@space.pl
 *
 * RAM :
 *     1 x GM76c28-10 (6116) RAM
 *     3 x 2114  - VRAM (only 10 bits are used )
 *
 * ROM:
 *   27256 + 27128 for code/data
 *   3x2764 for gfx
 *
 * PROM:
 *  82S123 32x8
 *  Used for system control
 *     (d0 - connected to ROM5 /CS , d1 - ROM4 /CS, d2 - RAM /CS , d3 - to some logic(gfx control), and Z80 WAIT )
 *
 * Memory Map :
 *   0x0000 - 0xbfff - ROM
 *   0xc000 - 0xcfff - RAM
 *   0xd000 - 0xdfff - VRAM mirrored write,
 *         tilemap offset = address & 0x3ff
 *         tile number =  bits 0-7 = data, bits 8,9  = address bits 10,11
 *
 * Video :
 *     No scrolling , no sprites.
 *     32x32 Tilemap stored in VRAM (10 bits/tile (tile numebr 0-1023))
 *
 *     3 gfx ROMS
 *     ROM1 - R component (ROM ->(parallel in) shift register 74166 (serial out) -> jamma output
 *     ROM2 - B component
 *     ROM3 - G component
 *
 *     Default MAME color palette is used
 *
 * Sound :
 *  AY 3 8910
 *
 *  sound_control :
 *
 *   bit 0 - BC1
 *   bit 1 - BC2
 *   bit 2 - BDIR
 *
 *   bits 3-7 - not connected
 *
 *
 * Unknown Pac-Man gambling game (Coco Louco).
 *
 * It's a basic Pac-Man front game, that has a gambling game hidden inside.
 * The purpose of this "stealth" game, is just to be a "camouflage" for the
 * real gambling game, for locations where the gambling games are forbidden.
 *
 * How to play the Pac-Man front game:
 *
 * Just Coin using Coin A or B, Start the game with START button, and use
 * the arrow keys to control the Pac-Man.
 *
 * The program checks the port 01h, bit7, for the sound hardware type.
 *
 * - Type 1: AY-3-8910 mapped at 17h, 27h, 37h.
 * - Type 2: Unknown device mapped at 20h, 30h.
 */

/**
 * Differences from MAME:
 *
 * - Only Coco Louco of the unknown Pac-Man gambling games, without its
 *   MAME parent unkpacg, a gambling game, so it loads all its ROMs.
 */

#include "driver.h"
#include "cpu/z80/z80.h"
#include "sound/ay8910.h"

VIDEO_START(4enraya);
VIDEO_UPDATE(4enraya);

WRITE8_HANDLER(fenraya_videoram_w);

static int soundlatch;

/* state of the functions */
static int sound_control_last;

static WRITE8_HANDLER(sound_data_w)
{
	soundlatch = data;
}

static WRITE8_HANDLER(sound_control_w)
{
	if ((sound_control_last & 0x04) == 0x04 && (data & 0x4) == 0x00) {
		if (sound_control_last & 0x01)
			AY8910_control_port_0_w(0, soundlatch);
		else
			AY8910_write_port_0_w(0, soundlatch);
	}
	sound_control_last = data;
}

static ADDRESS_MAP_START(readmem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0xbfff) AM_READ(MRA8_ROM)
	AM_RANGE(0xc000, 0xcfff) AM_READ(MRA8_RAM)
	AM_RANGE(0xd000, 0xffff) AM_READ(MRA8_NOP)
ADDRESS_MAP_END

static ADDRESS_MAP_START(writemem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0xbfff) AM_WRITE(MWA8_ROM)
	AM_RANGE(0xc000, 0xcfff) AM_WRITE(MWA8_RAM)
	AM_RANGE(0xd000, 0xdfff) AM_WRITE(fenraya_videoram_w) AM_BASE(&videoram) AM_SIZE(&videoram_size)
ADDRESS_MAP_END

static ADDRESS_MAP_START(readport, ADDRESS_SPACE_IO, 8)
	ADDRESS_MAP_FLAGS(AMEF_ABITS(8))
	AM_RANGE(0x00, 0x00) AM_READ(input_port_0_r)
	AM_RANGE(0x01, 0x01) AM_READ(input_port_1_r)
	AM_RANGE(0x02, 0x02) AM_READ(input_port_2_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(writeport, ADDRESS_SPACE_IO, 8)
	ADDRESS_MAP_FLAGS(AMEF_ABITS(8))
	AM_RANGE(0x23, 0x23) AM_WRITE(sound_data_w)
	AM_RANGE(0x33, 0x33) AM_WRITE(sound_control_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(unkpacg_readmem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x1fff) AM_READ(MRA8_ROM)
	AM_RANGE(0x6000, 0x67ff) AM_READ(MRA8_RAM)
	AM_RANGE(0x8000, 0x9fff) AM_READ(MRA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(unkpacg_writemem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x1fff) AM_WRITE(MWA8_ROM)
	AM_RANGE(0x6000, 0x67ff) AM_WRITE(MWA8_RAM) AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0x7000, 0x7fff) AM_WRITE(fenraya_videoram_w) AM_BASE(&videoram) AM_SIZE(&videoram_size)
	AM_RANGE(0x8000, 0x9fff) AM_WRITE(MWA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(unkpacg_readport, ADDRESS_SPACE_IO, 8)
	ADDRESS_MAP_FLAGS(AMEF_ABITS(8))
	AM_RANGE(0x00, 0x00) AM_READ(input_port_2_r)
	AM_RANGE(0x01, 0x01) AM_READ(input_port_0_r)
	AM_RANGE(0x02, 0x02) AM_READ(input_port_1_r)
	AM_RANGE(0x27, 0x27) AM_READ(AY8910_read_port_0_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(unkpacg_writeport, ADDRESS_SPACE_IO, 8)
	ADDRESS_MAP_FLAGS(AMEF_ABITS(8))
	AM_RANGE(0x17, 0x17) AM_WRITE(AY8910_write_port_0_w)
	AM_RANGE(0x37, 0x37) AM_WRITE(AY8910_control_port_0_w)
ADDRESS_MAP_END

INPUT_PORTS_START(4enraya)
	PORT_START_TAG("DSW")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Difficulty))
	PORT_DIPSETTING(0x01, DEF_STR(Easy))
	PORT_DIPSETTING(0x00, DEF_STR(Hard))
	PORT_DIPNAME(0x02, 0x00, DEF_STR(Demo_Sounds))
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, "Pieces")
	PORT_DIPSETTING(0x04, "30")
	PORT_DIPSETTING(0x00, "16")
	PORT_DIPNAME(0x08, 0x08, "Speed")
	PORT_DIPSETTING(0x08, "Slow")
	PORT_DIPSETTING(0x00, "Fast")
	PORT_DIPNAME(0x30, 0x30, DEF_STR(Coin_B))
	PORT_DIPSETTING(0x30, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x00, DEF_STR(2C_3C))
	PORT_DIPSETTING(0x10, DEF_STR(1C_3C))
	PORT_DIPSETTING(0x20, DEF_STR(1C_4C))
	PORT_DIPNAME(0xc0, 0xc0, DEF_STR(Coin_A))
	PORT_DIPSETTING(0x40, DEF_STR(2C_1C))
	PORT_DIPSETTING(0xc0, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x00, DEF_STR(2C_3C))
	PORT_DIPSETTING(0x80, DEF_STR(1C_2C))

	PORT_START_TAG("IN1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_2WAY PORT_PLAYER(2)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_2WAY PORT_PLAYER(1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) PORT_NAME("P1 Down") /* "drop" ("down") */
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_2WAY PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)     PORT_NAME("P2 Down") /* "drop" ("down") */
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_2WAY PORT_PLAYER(1)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1) PORT_NAME("P1 Shot") /* "fire" ("shot") */
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)     PORT_NAME("P2 Shot") /* "fire" ("shot") */

	PORT_START_TAG("IN2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_COIN2)
INPUT_PORTS_END

INPUT_PORTS_START(unkpacg)
	PORT_START_TAG("IN1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_COIN1) PORT_NAME("Front Game Coin A")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_COIN3) PORT_NAME("Gambling Game Coin In")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_COIN2) PORT_NAME("Front Game Coin B")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_DIPNAME(0x80, 0x00, "Sound Hardware")
	PORT_DIPSETTING(0x00, "Type 1 (AY-3-8910 mapped at 17h, 27h, 37h)")
	PORT_DIPSETTING(0x80, "Type 2 (Unknown device mapped at 20h, 30h)")

	PORT_START_TAG("IN2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_START1) PORT_NAME("Start / Bet / Discard")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_NAME("Up / Deal / Take")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_NAME("Left / Small")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_NAME("Right / Big")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_NAME("Down / Double-Up")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("DSW1")
	PORT_DIPNAME(0x01, 0x00, "DSW1-1")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x01, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x00, "DSW1-2")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x02, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x00, "DSW1-3")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x04, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x00, "DSW1-4")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x00, "DSW1-5")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x10, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x00, "DSW1-6")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x20, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x00, "DSW1-7")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x40, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x00, "DSW1-8")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x80, DEF_STR(On))

	PORT_START_TAG("DSW2")
	PORT_DIPNAME(0x01, 0x00, "DSW2-1")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x01, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x00, "Gambling Game")
	PORT_DIPSETTING(0x02, DEF_STR(No))
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
	PORT_DIPNAME(0x04, 0x00, "DSW2-3")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x04, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x00, "DSW2-4")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x00, "DSW2-5")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x10, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x00, "DSW2-6")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x20, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x00, "Gambling Game Credits Value")
	PORT_DIPSETTING(0x40, "1 Credit/Point = 100")
	PORT_DIPSETTING(0x00, "1 Credit/Point = 500")
	PORT_DIPNAME(0x80, 0x00, "Clear NVRAM (On, reset, Off, reset)")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x80, DEF_STR(On))
INPUT_PORTS_END

static const gfx_layout charlayout =
{
	8, 8, /* 8*8 characters */
	RGN_FRAC(1, 3), /* 1024 characters */
	3, /* 3 bits per pixel */
	{ RGN_FRAC(1, 3), RGN_FRAC(2, 3), RGN_FRAC(0, 3) }, /* the bitplanes are separated */
	{ 0, 1, 2, 3, 4, 5, 6, 7 },
	{ 0 * 8, 1 * 8, 2 * 8, 3 * 8, 4 * 8, 5 * 8, 6 * 8, 7 * 8 },
	8 * 8 /* every char takes 8 consecutive bytes */
};

static const gfx_decode gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0, &charlayout, 0, 8 },
	{ -1 } /* end of array */
};

static MACHINE_START(4enraya)
{
	state_save_register_global(soundlatch);
	state_save_register_global(sound_control_last);

	return 0;
}

static MACHINE_DRIVER_START(4enraya)

	/* basic machine hardware */
	MDRV_CPU_ADD_TAG("main", Z80, 8000000 / 2)
	MDRV_CPU_PROGRAM_MAP(readmem, writemem)
	MDRV_CPU_IO_MAP(readport, writeport)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 4)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)

	MDRV_MACHINE_START(4enraya)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(32 * 8, 32 * 8)
	MDRV_VISIBLE_AREA(0 * 8, 32 * 8 - 1, 2 * 8, 30 * 8 - 1)
	MDRV_GFXDECODE(gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(512)

	MDRV_VIDEO_START(4enraya)
	MDRV_VIDEO_UPDATE(4enraya)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_MONO("mono")
	MDRV_SOUND_ADD_TAG("ay", AY8910, 8000000 / 4 /* guess */)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.30)
MACHINE_DRIVER_END

static struct AY8910interface unkpacg_ay8910_interface = {
	input_port_3_r /* DSW2 */
};

static MACHINE_DRIVER_START(unkpacg)
	MDRV_IMPORT_FROM(4enraya)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(unkpacg_readmem, unkpacg_writemem)
	MDRV_CPU_IO_MAP(unkpacg_readport, unkpacg_writeport)

	MDRV_NVRAM_HANDLER(generic_0fill)

	MDRV_SOUND_REPLACE("ay", AY8910, 8000000 / 4 /* guess */)
	MDRV_SOUND_CONFIG(unkpacg_ay8910_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 1.0)
MACHINE_DRIVER_END

ROM_START(4enraya)
	ROM_REGION(0x10000, REGION_CPU1, 0)
	ROM_LOAD("5.bin", 0x0000, 0x8000, CRC(cf1cd151) SHA1(3920b0a6ed5798859158871b578b01ec742b0d13))
	ROM_LOAD("4.bin", 0x8000, 0x4000, CRC(f9ec1be7) SHA1(189159129ecbc4f6909c086867b0e02821f5b976))

	ROM_REGION(0x6000, REGION_GFX1, ROMREGION_DISPOSE)
	ROM_LOAD("1.bin", 0x0000, 0x2000, CRC(0e5072fd) SHA1(0960e81f7fd52b38111eab2c124cfded5b35aa0b))
	ROM_LOAD("2.bin", 0x2000, 0x2000, CRC(2b0a3793) SHA1(2c3d224251557824bb9641dc2f98a000ab72c4a2))
	ROM_LOAD("3.bin", 0x4000, 0x2000, CRC(f6940836) SHA1(afde21ffa0c141cf73243e50da62ecfd474aaac2))

	ROM_REGION(0x0020, REGION_PROMS, 0)
	ROM_LOAD("1.bpr", 0x0000, 0x0020, CRC(dcbd2352) SHA1(ce72e84129ed1b455aaf648e1dfaa4333e7e7628)) /* not used */
ROM_END

ROM_START(unkpacgc)
	ROM_REGION(0x10000, REGION_CPU1, 0)
	ROM_LOAD("4", 0x0000, 0x2000, CRC(9f620694) SHA1(957d5c6636d40a74579d3f20be8f0b7e58516935))
	ROM_LOAD("5", 0x8000, 0x2000, CRC(b107ad7e) SHA1(33ab0a63f8a57dd7efd5c5efae7c6e8bda1a65cc))

	ROM_REGION(0x6000, REGION_GFX1, ROMREGION_DISPOSE)
	ROM_LOAD("1", 0x2000, 0x2000, CRC(d00b04ea) SHA1(e65901d8586507257d74ab103001207e28fa28af))
	ROM_LOAD("2", 0x4000, 0x2000, CRC(4a123a3d) SHA1(26300b8af0d0df0023a153a212699727311d1b74))
	ROM_LOAD("3", 0x0000, 0x2000, CRC(f7cd9de0) SHA1(e0a6b316811ef7c3d3aeb853a9c50f9fdf1f2ff2))
ROM_END

GAME(1990, 4enraya, 0, 4enraya, 4enraya, 0, ROT0, "IDSA", "4 En Raya (set 1)", GAME_SUPPORTS_SAVE)
GAMEO(1988, unkpacgc, 0, 0, unkpacg, unkpacg, 0, ROT0, "<unknown>", "Coco Louco", GAME_SUPPORTS_SAVE) /* the MAME parent unkpacg is a gambling game not included */

