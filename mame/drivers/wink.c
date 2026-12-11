// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria, Pierpaolo Prazzoli
// thanks-to:HIGHWAYMAN
/*
 * Wink    -   (c) 1985 Midcoin
 *
 * TODO:
 * - verify refresh rate, interrupts, sound and colors;
 * - protection was reverse engineered by AI from schematics. Needs verifying;
 * - hookup knocker;
 *
 * non-JAMMA pinout at:
 * https://github.com/angelosa/hw_docs/blob/main/arcade_prejamma/wink_pinout.md
 */

#include "driver.h"
#include "vidhrdw/generic.h"
#include "sound/ay8910.h"

static tilemap *bg_tilemap;
static UINT8 sound_flag;
static UINT8 tile_bank;
static UINT8 prot_key;
static UINT8 nmi_enable;


static WRITE8_HANDLER( bgram_w )
{
	videoram[offset] = data;
	tilemap_mark_tile_dirty(bg_tilemap, offset);
}

/* 74LS259 addressable latch */
static WRITE8_HANDLER( mainlatch_w )
{
	data &= 1;

	switch (offset)
	{
		case 0 :
			nmi_enable = data;
			if (!nmi_enable)
				cpunum_set_input_line(0, INPUT_LINE_NMI, CLEAR_LINE);
			break;
		case 1 :
			/* player mux, no mux / cocktail mode in the real PCB? strange... */
			break;
		case 2 :
			tile_bank = data;
			tilemap_mark_all_tiles_dirty(bg_tilemap);
			break;
		case 5 :
		case 6 :
		case 7 :
			coin_counter_w(offset - 5, data);
			break;
		/* 3 is unknown, 4 is the cab knocker like in q-bert! */
	}
}

static INTERRUPT_GEN( wink_vblank )
{
	if (nmi_enable)
		cpunum_set_input_line(0, INPUT_LINE_NMI, ASSERT_LINE);
}

static WRITE8_HANDLER( sound_irq_w )
{
	cpunum_set_input_line(1, 0, HOLD_LINE);
	/*
	 * sync with sound CPU (but it still loses some soundlatches...)
	 * timer_set(TIME_NOW, 0, NULL);
	 */
}

/*
 * Protection ports 0xc0-0xff use the upper address lines, so they are
 * decoded here on the full 16 bit I/O address.
 */
static READ8_HANDLER( prot_r )
{
	UINT8 port = offset & 0xff;

	if (port >= 0xe0)
		return prot_key;

	if (port >= 0xc0)
	{
		prot_key = offset >> 8;
		return 0xff;
	}

	return 0;
}

static WRITE8_HANDLER( prot_w )
{
	UINT8 port = offset & 0xff;

	if (port >= 0xc0 && port <= 0xdf)
		prot_key = offset >> 8;
}

static READ8_HANDLER( unused_inputs_r )
{
	return 0xff;
}

/*
 * game checksum NVRAM at $9xxx, but uses it at $8xxx
 * This holds true particularly for cold boots.
 */
static ADDRESS_MAP_START( wink_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x0000, 0x7fff) AM_ROM
	AM_RANGE(0x8000, 0x87ff) AM_MIRROR(0x1000) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0xa000, 0xa3ff) AM_RAM AM_WRITE(bgram_w) AM_BASE(&videoram)
ADDRESS_MAP_END


/* earlier entries take precedence, the protection decode must be the last one */
static ADDRESS_MAP_START( wink_io, ADDRESS_SPACE_IO, 8 )
	ADDRESS_MAP_FLAGS( AMEF_ABITS(16) )
	AM_RANGE(0x00, 0x1f) AM_MIRROR(0xff00) AM_READWRITE(MRA8_RAM, paletteram_xxxxBBBBRRRRGGGG_le_w) AM_BASE(&paletteram) /* 0x10-0x1f is likely to be something else */
	AM_RANGE(0x20, 0x27) AM_MIRROR(0xff00) AM_WRITE(mainlatch_w)
	AM_RANGE(0x40, 0x40) AM_MIRROR(0xff00) AM_WRITE(soundlatch_w)
	AM_RANGE(0x60, 0x60) AM_MIRROR(0xff00) AM_WRITE(sound_irq_w)
	AM_RANGE(0x80, 0x80) AM_MIRROR(0xff00) AM_READ(input_port_0_r)
	AM_RANGE(0xa0, 0xa0) AM_MIRROR(0xff00) AM_READ(input_port_1_r)
	AM_RANGE(0xa4, 0xa4) AM_MIRROR(0xff00) AM_READ(input_port_3_r) /* dipswitch bank2 */
	AM_RANGE(0xa8, 0xa8) AM_MIRROR(0xff00) AM_READ(input_port_2_r) /* dipswitch bank1 */
	AM_RANGE(0xac, 0xaf) AM_MIRROR(0xff00) AM_WRITENOP /* protection - loads video xor unit (written only once at startup) */
	AM_RANGE(0xb0, 0xb0) AM_MIRROR(0xff00) AM_READ(unused_inputs_r)
	AM_RANGE(0xb4, 0xb4) AM_MIRROR(0xff00) AM_READ(input_port_4_r) /* dipswitch bank3 */
	AM_RANGE(0x0000, 0xffff) AM_READWRITE(prot_r, prot_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START( wink_sound_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x0000, 0x1fff) AM_ROM
	AM_RANGE(0x4000, 0x43ff) AM_RAM
	AM_RANGE(0x8000, 0x8000) AM_READ(soundlatch_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START( wink_sound_io, ADDRESS_SPACE_IO, 8 )
	ADDRESS_MAP_FLAGS( AMEF_ABITS(8) )
	AM_RANGE(0x00, 0x00) AM_READWRITE(AY8910_read_port_0_r, AY8910_write_port_0_w)
	AM_RANGE(0x80, 0x80) AM_WRITE(AY8910_control_port_0_w)
ADDRESS_MAP_END

INPUT_PORTS_START( wink )
	PORT_START_TAG("DIAL1")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(50) PORT_KEYDELTA(3) PORT_REVERSE

	PORT_START_TAG("INPUTS1")
	PORT_BIT( 0x01, IP_ACTIVE_LOW, IPT_BUTTON2 ) /* right curve */
	PORT_BIT( 0x02, IP_ACTIVE_LOW, IPT_BUTTON1 ) /* left curve */
	PORT_BIT( 0x04, IP_ACTIVE_LOW, IPT_START2 )
	PORT_BIT( 0x08, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x10, IP_ACTIVE_LOW, IPT_COIN3 )
	PORT_BIT( 0x20, IP_ACTIVE_LOW, IPT_COIN2 )
	PORT_BIT( 0x40, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x80, IP_ACTIVE_LOW, IPT_TILT ) PORT_NAME("Slam Tilt")

	PORT_START_TAG("DSW1")
	/**
	 * TODO: following two needs verifying
	 * "number of times the ball hits the barrier before knocking off a slice
	 * (first level only)"
	 * SW7   SW8
	 * off | off | 1 hit
	 * off | on  | 2 hits
	 * on  | off | 4 hits
	 * on  | on  | no barrier
	 */
	PORT_DIPNAME( 0x11, 0x11, "Ball Save Barrier" ) PORT_DIPLOCATION("SW1:8,7")
	PORT_DIPSETTING(    0x00, "Yes" )
	PORT_DIPSETTING(    0x11, "No" )
	/* "number of green balls when hitting the powerup" (looks stuck at 3) */
	PORT_DIPNAME( 0x02, 0x02, "Green Balls Bonus" ) PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(    0x02, "3" )
	PORT_DIPSETTING(    0x00, "4" )
	PORT_DIPNAME( 0x04, 0x04, "1 Credit Award" ) PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(    0x04, DEF_STR( Yes ) )
	PORT_DIPSETTING(    0x00, DEF_STR( No ) )
	PORT_DIPNAME( 0x88, 0x80, DEF_STR( Lives ) ) PORT_DIPLOCATION("SW1:2,1")
	PORT_DIPSETTING(    0x88, "2" )
	PORT_DIPSETTING(    0x80, "3" )
	PORT_DIPSETTING(    0x08, "5" )
	PORT_DIPSETTING(    0x00, "7" )
	PORT_DIPNAME( 0x60, 0x40, "Timer Speed" ) PORT_DIPLOCATION("SW1:6,5")
	PORT_DIPSETTING(    0x00, "Slow" )
	PORT_DIPSETTING(    0x40, DEF_STR( Normal ) )
	PORT_DIPSETTING(    0x60, "Fast" )
	PORT_DIPSETTING(    0x20, "Very Fast" )

	PORT_START_TAG("DSW2")
	PORT_DIPNAME( 0x11, 0x10, DEF_STR( Bonus_Life ) ) PORT_DIPLOCATION("SW2:8,7")
	PORT_DIPSETTING(    0x10, "60k/120k/240k/480k" )
	PORT_DIPSETTING(    0x01, "80k/160k/320k/640k" )
	PORT_DIPSETTING(    0x00, "100k/200k/400k/800k" )
	PORT_DIPSETTING(    0x11, DEF_STR( None ) )
	PORT_DIPNAME( 0x26, 0x26, DEF_STR( Coin_B ) ) PORT_DIPLOCATION("SW2:6,5,4")
	PORT_DIPSETTING(    0x26, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x24, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0x06, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x04, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x22, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x20, DEF_STR( 2C_2C ) )
	PORT_DIPSETTING(    0x02, DEF_STR( 2C_3C ) )
	PORT_DIPSETTING(    0x00, DEF_STR( 2C_5C ) )
	PORT_DIPNAME( 0xc8, 0xc8, DEF_STR( Coin_A ) ) PORT_DIPLOCATION("SW2:3,2,1")
	PORT_DIPSETTING(    0xc8, DEF_STR( 1C_1C ) )
	PORT_DIPSETTING(    0x88, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(    0xc0, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(    0x80, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(    0x48, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(    0x08, DEF_STR( 2C_2C ) )
	PORT_DIPSETTING(    0x40, DEF_STR( 2C_3C ) )
	PORT_DIPSETTING(    0x00, DEF_STR( 2C_5C ) )

	PORT_START_TAG("DSW3")
	PORT_DIPNAME( 0x01, 0x01, "Summary" ) PORT_DIPLOCATION("SW3:8")
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	/* 1st, 2nd and 4th spins are fixed: 10, 19 and 136 respectively */
	PORT_DIPNAME( 0x22, 0x22, "Number of lip hits at 3rd spin" ) PORT_DIPLOCATION("SW3:6,5")
	PORT_DIPSETTING(    0x22, "73" )
	PORT_DIPSETTING(    0x20, "46" )
	PORT_DIPSETTING(    0x02, "37" )
	PORT_DIPSETTING(    0x00, "28" )
	PORT_DIPNAME( 0x44, 0x44, "Credit Payout" ) PORT_DIPLOCATION("SW3:4,3")
	PORT_DIPSETTING(    0x44, "2.5%" )
	PORT_DIPSETTING(    0x40, "5%" )
	PORT_DIPSETTING(    0x04, "10%" )
	PORT_DIPSETTING(    0x00, "20%" )
	PORT_DIPNAME( 0x08, 0x00, DEF_STR( Demo_Sounds ) ) PORT_DIPLOCATION("SW3:2")
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_SERVICE( 0x10, IP_ACTIVE_LOW )
	/* Enable in Summary screen then flip this */
	PORT_DIPNAME( 0x80, 0x80, "Reset Summary Stats" ) PORT_DIPLOCATION("SW3:1")
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
INPUT_PORTS_END

static void get_bg_tile_info(int tile_index)
{
	int code = videoram[tile_index];
	code |= 0x200 * tile_bank;

	/* the 2 parts of the screen use different tile banking */
	if(tile_index < 0x360)
	{
		code |= 0x100;
	}

	SET_TILE_INFO(0, code, 0, 0);
}

VIDEO_START( wink )
{
	bg_tilemap = tilemap_create(get_bg_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);

	if ( !bg_tilemap )
		return 1;

	return 0;
}

VIDEO_UPDATE( wink )
{
	tilemap_draw(bitmap, cliprect, bg_tilemap, 0, 0);
}

static const gfx_layout charlayout =
{
	8,8,	/* 8*8 characters */
	RGN_FRAC(1,3),
	3,
	{ RGN_FRAC(2,3), RGN_FRAC(1,3), RGN_FRAC(0,3) },
	{ 0, 1, 2, 3, 4, 5, 6, 7 },
	{ 0*8, 1*8, 2*8, 3*8, 4*8, 5*8, 6*8, 7*8 },
	8*8 /* every char takes 8 consecutive bytes */
};

static const gfx_decode gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0, &charlayout, 0, 2 },
	{ -1 } /* end of array */
};

static READ8_HANDLER( sound_r )
{
	return sound_flag;
}

static struct AY8910interface ay8912_interface =
{
	sound_r
};

/**
 * AY portA is fed by an input clock at 15625 Hz
 */
static INTERRUPT_GEN( wink_sound )
{
	sound_flag ^= 0x80;
}

static MACHINE_START( wink )
{
	state_save_register_global(sound_flag);
	state_save_register_global(tile_bank);
	state_save_register_global(prot_key);
	state_save_register_global(nmi_enable);

	return 0;
}

static MACHINE_RESET( wink )
{
	sound_flag = 0;
	tile_bank = 0;
	nmi_enable = 0;
}

static MACHINE_DRIVER_START( wink )
	/* basic machine hardware */
	MDRV_CPU_ADD(Z80, 12000000 / 4)
	MDRV_CPU_PROGRAM_MAP(wink_map,0)
	MDRV_CPU_IO_MAP(wink_io,0)
	MDRV_CPU_VBLANK_INT(wink_vblank,1)

	MDRV_CPU_ADD(Z80, 12000000 / 8)
	MDRV_CPU_PROGRAM_MAP(wink_sound_map,0)
	MDRV_CPU_IO_MAP(wink_sound_io,0)
	MDRV_CPU_PERIODIC_INT(wink_sound, TIME_IN_HZ(15625))

	/* composite video sync, assume PAL refresh rate */
	MDRV_FRAMES_PER_SECOND(50)
	MDRV_VBLANK_DURATION(TIME_IN_USEC(0))

	MDRV_NVRAM_HANDLER(generic_1fill)
	MDRV_MACHINE_START(wink)
	MDRV_MACHINE_RESET(wink)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(32*8, 32*8)
	MDRV_VISIBLE_AREA(0*8, 32*8-1, 0*8, 32*8-1)
	MDRV_GFXDECODE(gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(16)

	MDRV_VIDEO_START(wink)
	MDRV_VIDEO_UPDATE(wink)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_MONO("mono")
	MDRV_SOUND_ADD(AY8910, 12000000 / 8) /* AY8912 actually */
	MDRV_SOUND_CONFIG(ay8912_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 1.0)
MACHINE_DRIVER_END

ROM_START( wink )
	ROM_REGION( 0x8000, REGION_CPU1, 0 )
	ROM_LOAD( "wink0.bin", 0x0000, 0x4000, CRC(554d86e5) SHA1(bf2de874a62d9137f79063d6ca1906b1ed0c87e6) )
	ROM_LOAD( "wink1.bin", 0x4000, 0x4000, CRC(9d8ad539) SHA1(77246df8195f7e3f3b06edc08d344801bf62e1ba) )

	ROM_REGION( 0x2000, REGION_CPU2, 0 )
	ROM_LOAD( "wink5.bin", 0x0000, 0x2000, CRC(c6c9d9cf) SHA1(99984905282c2310058d1ce93aec68d8a920b2c0) )

	ROM_REGION( 0x6000, REGION_GFX1, ROMREGION_DISPOSE )
	ROM_LOAD( "wink4.bin", 0x0000, 0x2000, CRC(06dd229b) SHA1(9057cf10e9ec4119297c2d40b26f0ce0c1d7b86a) )
	ROM_LOAD( "wink3.bin", 0x2000, 0x2000, CRC(2346f50c) SHA1(a8535fcde0e9782ea61ad18443186fd5a6ebdc7d) )
	ROM_LOAD( "wink2.bin", 0x4000, 0x2000, CRC(d1cd9d06) SHA1(3b3ce61a0516cc94663f6d3aff3fea46aceb771f) )
ROM_END

ROM_START( winkob )
	ROM_REGION( 0x8000, REGION_CPU1, 0 )
	ROM_LOAD( "midcoin-wink00.rom", 0x0000, 0x4000, CRC(044f82d6) SHA1(4269333578c4fb14891b937c683aa5b105a193e7) )
	ROM_LOAD( "midcoin-wink01.rom", 0x4000, 0x4000, CRC(acb0a392) SHA1(428c24845a27b8021823a4a930071b3b47108f01) )

	ROM_REGION( 0x2000, REGION_CPU2, 0 )
	ROM_LOAD( "midcoin-wink05.rom", 0x0000, 0x2000, CRC(c6c9d9cf) SHA1(99984905282c2310058d1ce93aec68d8a920b2c0) )

	ROM_REGION( 0x6000, REGION_GFX1, ROMREGION_DISPOSE )
	ROM_LOAD( "midcoin-wink04.rom", 0x0000, 0x2000, CRC(06dd229b) SHA1(9057cf10e9ec4119297c2d40b26f0ce0c1d7b86a) )
	ROM_LOAD( "midcoin-wink03.rom", 0x2000, 0x2000, CRC(2346f50c) SHA1(a8535fcde0e9782ea61ad18443186fd5a6ebdc7d) )
	ROM_LOAD( "midcoin-wink02.rom", 0x4000, 0x2000, CRC(d1cd9d06) SHA1(3b3ce61a0516cc94663f6d3aff3fea46aceb771f) )
ROM_END

ROM_START( winko )
	ROM_REGION( 0x8000, REGION_CPU1, 0 )
	ROM_LOAD( "midcoin_0.j12.2h", 0x0000, 0x4000, CRC(044f82d6) SHA1(4269333578c4fb14891b937c683aa5b105a193e7) )
	ROM_LOAD( "midcoin_1.j15.2g", 0x4000, 0x4000, CRC(93fd9bd7) SHA1(89884a4f004ea019eb6c60a3343829b465f31446) )

	ROM_REGION( 0x2000, REGION_CPU2, 0 )
	ROM_LOAD( "midcoin_5.j46.11h", 0x0000, 0x2000, CRC(c6c9d9cf) SHA1(99984905282c2310058d1ce93aec68d8a920b2c0) )

	ROM_REGION( 0x6000, REGION_GFX1, ROMREGION_DISPOSE )
	ROM_LOAD( "midcoin_4.j32.10e", 0x0000, 0x2000, CRC(06dd229b) SHA1(9057cf10e9ec4119297c2d40b26f0ce0c1d7b86a) )
	ROM_LOAD( "midcoin_3.j30.9e",  0x2000, 0x2000, CRC(2346f50c) SHA1(a8535fcde0e9782ea61ad18443186fd5a6ebdc7d) )
	ROM_LOAD( "midcoin_2.j28.7e",  0x4000, 0x2000, CRC(d1cd9d06) SHA1(3b3ce61a0516cc94663f6d3aff3fea46aceb771f) )
ROM_END

static DRIVER_INIT( wink )
{
	unsigned int i;
	UINT8 *ROM = memory_region(REGION_CPU1);
	UINT8 *buffer = malloc(0x8000);

	/* protection module reverse engineered by HIGHWAYMAN */

	if (buffer)
	{
		memcpy(buffer,ROM,0x8000);

		for (i = 0x0000; i <= 0x1fff; i++)
			ROM[i] = buffer[BITSWAP16(i,15,14,13, 11,12, 7, 9, 8,10, 6, 4, 5, 1, 2, 3, 0)];

		for (i = 0x2000; i <= 0x3fff; i++)
			ROM[i] = buffer[BITSWAP16(i,15,14,13, 10, 7,12, 9, 8,11, 6, 3, 1, 5, 2, 4, 0)];

		for (i = 0x4000; i <= 0x5fff; i++)
			ROM[i] = buffer[BITSWAP16(i,15,14,13,  7,10,11, 9, 8,12, 6, 1, 3, 4, 2, 5, 0)];

		for (i = 0x6000; i <= 0x7fff; i++)
			ROM[i] = buffer[BITSWAP16(i,15,14,13, 11,12, 7, 9, 8,10, 6, 4, 5, 1, 2, 3, 0)];

		free(buffer);
	}

	for (i = 0; i < 0x8000; i++)
		ROM[i] += BITSWAP8(i & 0xff, 7,5,3,1,6,4,2,0);
}

GAME( 1985, wink,   0,    wink, wink, wink, ROT0, "Midcoin", "Wink (newer)",           GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE )
GAME( 1985, winkob, wink, wink, wink, wink, ROT0, "Midcoin", "Wink (older, bugfixed)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE )
GAME( 1985, winko,  wink, wink, wink, wink, ROT0, "Midcoin", "Wink (older)",           GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE )
