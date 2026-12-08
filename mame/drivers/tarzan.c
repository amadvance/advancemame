// license:BSD-3-Clause
// copyright-holders:David Haywood

/*
 * Old IGS game called Tarzan, don't know much about it, could be gambling
 */
/* CPU might not be z80 */

#include "driver.h"



VIDEO_START(tarzan)
{
	return 0;
}

VIDEO_UPDATE(tarzan)
{

}

static ADDRESS_MAP_START( tarzan_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x0000, 0x7fff) AM_ROM
ADDRESS_MAP_END


INPUT_PORTS_START( tarzan )
INPUT_PORTS_END


static MACHINE_DRIVER_START( tarzan )
	/* basic machine hardware */
	MDRV_CPU_ADD(Z80,8000000)		 /* ? */
	MDRV_CPU_PROGRAM_MAP(tarzan_map,0)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER )
	MDRV_SCREEN_SIZE(256, 256)
	MDRV_VISIBLE_AREA(0, 256-1, 0, 256-1)
	MDRV_PALETTE_LENGTH(0x100)

	MDRV_VIDEO_START(tarzan)
	MDRV_VIDEO_UPDATE(tarzan)
MACHINE_DRIVER_END



ROM_START( tarzanc )
	ROM_REGION( 0x040000, REGION_CPU1, 0 )	/* V109C TARZAN C (same as tarzan set) */
	ROM_LOAD( "u19", 0x00000, 0x40000, CRC(e6c552a5) SHA1(f156de9459833474c85a1f5b35917881b390d34c) )

	ROM_REGION( 0x400000, REGION_USER1, 0 )	/* sprites */
	ROM_LOAD( "igs_a2104_cg_v110.u15", 0x00000, 0x400000, CRC(dcbff16f) SHA1(2bf77ef4448c26124c8d8d18bb7ffe4105cfa940) )	/* FIXED BITS (xxxxxxx0xxxxxxxx) */

	ROM_REGION( 0x080000, REGION_USER2, 0 )	/* tilemaps */
	ROM_LOAD( "igs_t2105_cg_v110.u5", 0x00000, 0x80000, CRC(1d4be260) SHA1(6374c61735144b3ff54d5e490f26adac4a10b14d) )	/* 27C4096 (27C2048 printed on the PCB) */

	ROM_REGION( 0x080000, REGION_SOUND1, 0 )	/* OKI samples */
	ROM_LOAD( "igs_s2102_sp_v102.u14", 0x00000, 0x80000, CRC(90dda82d) SHA1(67fbc1e8d76b85e124136e2f1df09c8b6c5a8f97) )

	ROM_REGION( 0xec, REGION_USER3, 0 )	/* IGS string */
	ROM_LOAD( "tarzan_string.key", 0x00, 0xec, CRC(595fe40c) SHA1(0b46983400d237d8bde97a72eaa99b718a03387e) )
ROM_END


GAME( 1999, tarzanc, 0, tarzan, tarzan, 0, ROT0, "IGS", "Tarzan Chuang Tian Guan (China, V109C, set 1)",GAME_NOT_WORKING|GAME_NO_SOUND )
