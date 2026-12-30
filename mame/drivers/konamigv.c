// license:BSD-3-Clause
// copyright-holders:R. Belmont, smf
/*
 *   Konami GV System (aka "Baby Phoenix") - Arcade PSX Hardware
 *   Driver by R. Belmont & smf
 *
 * Known Dumps
 *
 * Game       Description                  Mother Board   Code       Version       Date   Time
 *
 * powyak96   Jikkyou Powerful Pro Yakyuu '96 GV999       GV017   JAPAN 1.03   96.05.27  18:00
 * hyperath   Hyper Athlete                ZV610          GV021   JAPAN 1.00   96.06.09  19:00
 * lacrazyc   Let's Attack Crazy Cross     ZV610          GV027   ASIA  1.10   96.01.18  12:00
 * susume     Susume! Taisen Puzzle-Dama   ZV610          GV027   JAPAN 1.20   96.03.04  12:00
 * btchamp    Beat the Champ               GV999          GV053   UAA01        ?
 * kdeadeye   Dead Eye                     GV999          GV054   UAA01        ?
 * weddingr   Wedding Rhapsody             ?              GX624   JAA          97.05.29   9:12
 * nagano98   Winter Olypmics in Nagano 98 GV999          GX720   EAA01 1.03   98.01.08  10:45
 * simpbowl   The Simpsons Bowling         GV999          GQ829   UAA          ?
 *
 * PCB Layouts
 *
 * ZV610 PWB301331
 * |---------------------------------------|
 * |   000180       056602      LM324   CN8|
 * |CN2                                    |
 * |                                       |
 * |      999A01.7E                     CN6|
 * |                         CXD2922BQ     |
 * |      10E                KM416V256BLT-7|
 * |                                       |
 * |J     12E                              |
 * |A CXD2923AR     058239                 |
 * |M                                      |
 * |M                     CXD8530BQ        |
 * |A   D482445LGW-A70            93CF96-2 |
 * |               CXD8514Q               S|
 * |    D482445LGW-A70                    C|
 * |                      67.7376MHz      S|
 * |         53.693175MHz                 I|
 * |                                 32MHz |
 * |    93C46   KM48V514BJ-6  KM48V514BJ-6 |
 * |            KM48V514BJ-6  KM48V514BJ-6 |
 * |    CN5      CN3                001231 |
 * |---------------------------------------|
 *
 * GV999 PWB301949A
 * |---------------------------------------|
 * |                056602      LM324   CN8|
 * |CN2                                    |
 * |TEST_SW                                |
 * |      999A01.7E                     CN6|
 * |MC44200                  CXD2925Q      |
 * |      9E                 TC51V4260BJ-80|
 * |                                       |
 * |J     12E                              |
 * |A               058239                 |
 * |M  53.693175MHz                        |
 * |M                     CXD8530CQ        |
 * |A                             93CF96-2 |
 * |      CXD8561Q                        S|
 * |              KM4132G271Q-12          C|
 * |                      67.7376MHz      S|
 * |         53.693175MHz                 I|
 * |                                 32MHz |
 * |    93C46   KM48V514BJ-6  KM48V514BJ-6 |
 * |            KM48V514BJ-6  KM48V514BJ-6 |
 * |    CN5      CN3                001231 |
 * |---------------------------------------|
 *
 * Notes:
 *       - Simpsons Bowling uses an unknown board revision with 4 x 16M FLASHROMs & a trackball.
 *
 *       - 000180 is used for driving the RGB output. It's a very thin piece of very brittle ceramic
 *         containing a circuit, a LM1203 chip, some smt transistors/caps/resistors etc (let's just say
 *         placing this thing on the edge of the PCB wasn't a good design choice!)
 *         On GV999, it has been replaced by three transistors and a MC44200.
 *
 *       - 056602 seems to be some sort of A/D converter (another ceramic thing containing caps/resistors/transistors and a chip)
 *
 *       - CXD2922 and CXD2925 are SPU's.
 *
 *       - The BIOS on ZV610 and GV999 is identical. It's a 4M MASK ROM, compatible with 27C040.
 *
 *       - The CD contains one MODE 1 data track and several Redbook audio tracks which are streamed to the speaker via CN8.
 *
 *       - The ZV and GV PCB's are virtually identical aside from some minor component shuffling and the RGB output mechanism.
 *         However note that the GPU revision is different between the two boards and so are some of the other Sony IC's.
 *
 *       - CN8 used to connect redbook audio output from CD drive to PCB.
 *
 *       - CN6 used to connect power to CD drive.
 *
 *       - CN2 used for extra speaker connection for stereo output.
 *
 *       - CN3, CN5 used for connecting 3rd and 4th player controls.
 *
 *       - 001231, 058239 are PALCE16V8H PALs.
 *
 *       - 10E, 12E are unpopulated positions for 16M TSOP56 FLASHROMs (10E is 9E on GV999).
 *
 *       - If the CD is swapped to another GV game, the game will boot but will stop with an error '25C MBAD' (the EEPROM is 25C)
 *         So the games can not be swapped by simply exchanging CDs because the EEPROM will not re-init itself if the CDROM is swapped.
 *         This appears to be some form of mild protection to stop operators swapping CD's.
 *         However it is possible to swap games to another PCB by exchanging the CD _AND_ the EEPROM from another PCB which belongs
 *         to that same game. It won't work with a blank EEPROM or a different games' EEPROM.
 */

/*
 * Differences from MAME:
 * - the visible area is the one that the games set when they are played, to
 *   select the right video mode from the start.
 */

#include "driver.h"
#include "cdrom.h"
#include "cpu/mips/psx.h"
#include "includes/psx.h"
#include "machine/eeprom.h"
#include "machine/intelfsh.h"
#include "machine/am53cf96.h"
#include "sound/psx.h"
#include "sound/cdda.h"

/**
 * EEPROM handlers
 */
static NVRAM_HANDLER(konamigv_93C46)
{
	if (read_or_write) {
		EEPROM_save(file, "eeprom");
	} else {
		EEPROM_init(&eeprom_interface_93C46);

		if (!EEPROM_load(file, "eeprom")) {
			EEPROM_set_data(memory_region(REGION_USER2), memory_region_length(REGION_USER2));
		}
	}
}

static READ32_HANDLER(eeprom_r)
{
	return 0xffff0000 | (EEPROM_read_bit() << 13) | readinputport(0);
}

static WRITE32_HANDLER(eeprom_w)
{
	EEPROM_write_bit((data & 0x01) ? 1 : 0);
	EEPROM_set_clock_line((data & 0x04) ? ASSERT_LINE : CLEAR_LINE);
	EEPROM_set_cs_line((data & 0x02) ? CLEAR_LINE : ASSERT_LINE);
}

static READ32_HANDLER(inputs_0_r)
{
	return 0xffff0000 | readinputport(1);
}

static READ32_HANDLER(inputs_1_r)
{
	return 0xffff0000 | readinputport(2);
}

static WRITE32_HANDLER(mb89371_w)
{
}

static READ32_HANDLER(mb89371_r)
{
	return 0xffffffff;
}

static ADDRESS_MAP_START(konamigv_map, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x001fffff) AM_RAM AM_SHARE(1) AM_BASE(&g_p_n_psxram) AM_SIZE(&g_n_psxramsize) /* ram */
	AM_RANGE(0x1f000000, 0x1f00001f) AM_READWRITE(am53cf96_r, am53cf96_w)
	AM_RANGE(0x1f100000, 0x1f100003) AM_READ(eeprom_r)
	AM_RANGE(0x1f100004, 0x1f100007) AM_READ(inputs_0_r)
	AM_RANGE(0x1f100008, 0x1f10000b) AM_READ(inputs_1_r)
	AM_RANGE(0x1f180000, 0x1f180003) AM_WRITE(eeprom_w)
	AM_RANGE(0x1f680000, 0x1f68001f) AM_READWRITE(mb89371_r, mb89371_w)
	AM_RANGE(0x1f780000, 0x1f780003) AM_WRITENOP /* watchdog? */
	AM_RANGE(0x1f800000, 0x1f8003ff) AM_RAM /* scratchpad */
	AM_RANGE(0x1f801000, 0x1f801007) AM_WRITENOP
	AM_RANGE(0x1f801008, 0x1f80100b) AM_RAM /* ?? */
	AM_RANGE(0x1f80100c, 0x1f80102f) AM_WRITENOP
	AM_RANGE(0x1f801010, 0x1f801013) AM_READNOP
	AM_RANGE(0x1f801014, 0x1f801017) AM_READ(psx_spu_delay_r)
	AM_RANGE(0x1f801040, 0x1f80105f) AM_READWRITE(psx_sio_r, psx_sio_w)
	AM_RANGE(0x1f801060, 0x1f80106f) AM_WRITENOP
	AM_RANGE(0x1f801070, 0x1f801077) AM_READWRITE(psx_irq_r, psx_irq_w)
	AM_RANGE(0x1f801080, 0x1f8010ff) AM_READWRITE(psx_dma_r, psx_dma_w)
	AM_RANGE(0x1f801100, 0x1f80112f) AM_READWRITE(psx_counter_r, psx_counter_w)
	AM_RANGE(0x1f801810, 0x1f801817) AM_READWRITE(psx_gpu_r, psx_gpu_w)
	AM_RANGE(0x1f801820, 0x1f801827) AM_READWRITE(psx_mdec_r, psx_mdec_w)
	AM_RANGE(0x1f801c00, 0x1f801dff) AM_READWRITE(psx_spu_r, psx_spu_w)
	AM_RANGE(0x1f802020, 0x1f802033) AM_RAM /* ?? */
	AM_RANGE(0x1f802040, 0x1f802043) AM_WRITENOP
	AM_RANGE(0x1fc00000, 0x1fc7ffff) AM_ROM AM_SHARE(2) AM_REGION(REGION_USER1, 0) /* bios */
	AM_RANGE(0x80000000, 0x801fffff) AM_RAM AM_SHARE(1) /* ram mirror */
	AM_RANGE(0x9fc00000, 0x9fc7ffff) AM_ROM AM_SHARE(2) /* bios mirror */
	AM_RANGE(0xa0000000, 0xa01fffff) AM_RAM AM_SHARE(1) /* ram mirror */
	AM_RANGE(0xbfc00000, 0xbfc7ffff) AM_ROM AM_SHARE(2) /* bios mirror */
	AM_RANGE(0xfffe0130, 0xfffe0133) AM_WRITENOP
ADDRESS_MAP_END

/* SCSI */

static UINT8 sector_buffer[ 4096 ];

static void scsi_dma_read(UINT32 n_address, INT32 n_size)
{
	int i;
	int n_this;

	while (n_size > 0) {
		if (n_size > sizeof(sector_buffer) / 4) {
			n_this = sizeof(sector_buffer) / 4;
		} else {
			n_this = n_size;
		}
		if (n_this < 2048 / 4) {
			/* non-READ commands */
			am53cf96_read_data(n_this * 4, sector_buffer);
		} else {
			/* assume normal 2048 byte data for now */
			am53cf96_read_data(2048, sector_buffer);
			n_this = 2048 / 4;
		}
		n_size -= n_this;

		i = 0;
		while (n_this > 0) {
			g_p_n_psxram[ n_address / 4 ] =
				(sector_buffer[ i + 0 ] << 0) |
				(sector_buffer[ i + 1 ] << 8) |
				(sector_buffer[ i + 2 ] << 16) |
				(sector_buffer[ i + 3 ] << 24);
			n_address += 4;
			i += 4;
			n_this--;
		}
	}
}

static void scsi_dma_write(UINT32 n_address, INT32 n_size)
{
	int i;
	int n_this;

	while (n_size > 0) {
		if (n_size > sizeof(sector_buffer) / 4) {
			n_this = sizeof(sector_buffer) / 4;
		} else {
			n_this = n_size;
		}
		n_size -= n_this;

		i = 0;
		while (n_this > 0) {
			sector_buffer[ i + 0 ] = (g_p_n_psxram[ n_address / 4 ] >> 0) & 0xff;
			sector_buffer[ i + 1 ] = (g_p_n_psxram[ n_address / 4 ] >> 8) & 0xff;
			sector_buffer[ i + 2 ] = (g_p_n_psxram[ n_address / 4 ] >> 16) & 0xff;
			sector_buffer[ i + 3 ] = (g_p_n_psxram[ n_address / 4 ] >> 24) & 0xff;
			n_address += 4;
			i += 4;
			n_this--;
		}

		am53cf96_write_data(n_this * 4, sector_buffer);
	}
}

static void scsi_irq(void)
{
	psx_irq_set(0x400);
}

static SCSIConfigTable dev_table =
{
	1, /* 1 SCSI device */
	{
		{ SCSI_ID_4, 0, SCSI_DEVICE_CDROM } /* SCSI ID 4, using CHD 0, and it's a CD-ROM */
	}
};

static struct AM53CF96interface scsi_intf =
{
	&dev_table, /* SCSI device table */
	&scsi_irq, /* command completion IRQ */
};

static DRIVER_INIT(konamigv)
{
	psx_driver_init();

	/* init the scsi controller and hook up it's DMA */
	am53cf96_init(&scsi_intf);
	psx_dma_install_read_handler(5, scsi_dma_read);
	psx_dma_install_write_handler(5, scsi_dma_write);
}

static MACHINE_RESET(konamigv)
{
	psx_machine_init();

	/* also hook up CDDA audio to the CD-ROM drive */
	CDDA_set_cdrom(0, am53cf96_get_device(SCSI_ID_4));
}

static struct PSXSPUinterface konamigv_psxspu_interface =
{
	&g_p_n_psxram,
	psx_irq_set,
	psx_dma_install_read_handler,
	psx_dma_install_write_handler
};

static void konamigv_driver_state_save_register(void);

static MACHINE_START(konamigv)
{
	konamigv_driver_state_save_register();

	return 0;
}

static MACHINE_DRIVER_START(konamigv)
	/* basic machine hardware */
	MDRV_CPU_ADD(PSXCPU, 33868800 / 2) /* 33MHz ?? */
	MDRV_CPU_PROGRAM_MAP(konamigv_map, 0)
	MDRV_CPU_VBLANK_INT(psx_vblank, 1)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(0)

	MDRV_MACHINE_START(konamigv)
	MDRV_MACHINE_RESET(konamigv)
	MDRV_NVRAM_HANDLER(konamigv_93C46)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(1024, 512)
	MDRV_VISIBLE_AREA(0, 511, 0, 239)
	MDRV_PALETTE_LENGTH(65536)

	MDRV_PALETTE_INIT(psx)
	MDRV_VIDEO_START(psx_type2)
	MDRV_VIDEO_UPDATE(psx)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(PSXSPU, 0)
	MDRV_SOUND_CONFIG(konamigv_psxspu_interface)
	MDRV_SOUND_ROUTE(0, "left", 0.75)
	MDRV_SOUND_ROUTE(1, "right", 0.75)

	MDRV_SOUND_ADD(CDDA, 0)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(powyak96)
	MDRV_IMPORT_FROM(konamigv)
	MDRV_VISIBLE_AREA(0, 319, 0, 239)
MACHINE_DRIVER_END

INPUT_PORTS_START(konamigv)
	/* IN0 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Test Switch") PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_SPECIAL) /* EEPROM data */
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN1 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN2 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_START3)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(4)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(4)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_START4)

INPUT_PORTS_END

/* Control Type must match the selection in the service mode (no sense line to detect the control panel type) */
INPUT_PORTS_START(weddingr)
	/* IN0 */
	PORT_START_TAG("P1")
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1) PORT_NAME("P1 Answer 3/Zoom In") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(1) PORT_NAME("P1 Answer 4/Zoom Out") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) PORT_NAME("P1 Answer 1/Pan Left") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1) PORT_NAME("P1 Answer 2/Pan Right") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0070, IP_ACTIVE_LOW, IPT_UNKNOWN) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(1) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(1) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(1) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(1) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Test Switch") PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_SPECIAL) /* EEPROM data */
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN1 */
	PORT_START_TAG("P2")
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2) PORT_NAME("P2 Answer 3/Zoom In") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(2) PORT_NAME("P2 Answer 4/Zoom Out") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Answer 1/Pan Left") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) PORT_NAME("P2 Answer 2/Pan Right") PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0070, IP_ACTIVE_LOW, IPT_UNKNOWN) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x01)
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2) PORT_CONDITION("CFG", 0x01, PORTCOND_EQUALS, 0x00)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN2 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_START3)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(4)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(4)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_START4)

	PORT_START_TAG("CFG")
	PORT_DIPNAME(0x01, 0x01, "Control Type")
	PORT_DIPSETTING(0x01, "4 Buttons")
	PORT_DIPSETTING(0x00, "Joystick and Button")
INPUT_PORTS_END

/**
 * Simpsons Bowling
 *
 * With empty flash ROMs the game stops with "SEE MANUAL". To install them from
 * the CD, hold the test switch at the power on until "NOW WRITING" is shown.
 * It takes about two minutes, then the game restarts.
 */
static NVRAM_HANDLER(simpbowl)
{
	nvram_handler_konamigv_93C46(file, read_or_write);
	nvram_handler_intelflash(0, file, "flash0", read_or_write);
	nvram_handler_intelflash(1, file, "flash1", read_or_write);
	nvram_handler_intelflash(2, file, "flash2", read_or_write);
	nvram_handler_intelflash(3, file, "flash3", read_or_write);
}

static int flash_address;

static READ32_HANDLER(flash_r)
{
	int reg = offset * 2;
	int shift = 0;

	if (mem_mask == 0x0000ffff) {
		reg++;
		shift = 16;
	}

	if (reg == 4) { /* set odd address */
		flash_address |= 1;
	}

	if (reg == 0) {
		int chip = (flash_address >= 0x200000) ? 2 : 0;
		int ret;

		ret = intelflash_read(chip, flash_address & 0x1fffff) & 0xff;
		ret |= intelflash_read(chip + 1, flash_address & 0x1fffff) << 8;
		flash_address++;

		return ret;
	}
	return 0;
}

static WRITE32_HANDLER(flash_w)
{
	int reg = offset * 2;
	int chip;

	if (mem_mask == 0x0000ffff) {
		reg++;
		data >>= 16;
	}

	switch (reg) {
	case 0 :
		chip = (flash_address >= 0x200000) ? 2 : 0;
		intelflash_write(chip, flash_address & 0x1fffff, data & 0xff);
		intelflash_write(chip + 1, flash_address & 0x1fffff, (data >> 8) & 0xff);
		break;

	case 1 :
		flash_address = 0;
		flash_address |= (data << 1);
		break;
	case 2 :
		flash_address &= 0xff00ff;
		flash_address |= (data << 8);
		break;
	case 3 :
		flash_address &= 0x00ffff;
		flash_address |= (data << 15);
		break;
	}
}

static UINT16 trackball_prev[ 2 ];
static UINT32 trackball_data[ 2 ];

static READ32_HANDLER(trackball_r)
{
	if (offset == 0 && mem_mask == 0xffff0000) {
		int axis;
		UINT16 diff;
		UINT16 value;

		for ( axis = 0; axis < 2; axis++ ) {
			value = readinputport(axis + 3);
			diff = value - trackball_prev[ axis ];
			trackball_prev[ axis ] = value;
			trackball_data[ axis ] = ((diff & 0xf00) << 16) | ((diff & 0xff) << 8);
		}
	}
	return trackball_data[ offset ];
}

static READ32_HANDLER(unknown_r)
{
	return 0xffffffff;
}

static DRIVER_INIT(simpbowl)
{
	intelflash_init(0, FLASH_INTEL_28F016S5, NULL);
	intelflash_init(1, FLASH_INTEL_28F016S5, NULL);
	intelflash_init(2, FLASH_INTEL_28F016S5, NULL);
	intelflash_init(3, FLASH_INTEL_28F016S5, NULL);

	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f680080, 0x1f68008f, 0, 0, flash_r);
	memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f680080, 0x1f68008f, 0, 0, flash_w);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f6800c0, 0x1f6800c7, 0, 0, trackball_r);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f6800c8, 0x1f6800cb, 0, 0, unknown_r); /* ?? */

	init_konamigv();
}

static MACHINE_DRIVER_START(simpbowl)
	MDRV_IMPORT_FROM(konamigv)
	MDRV_NVRAM_HANDLER(simpbowl)
MACHINE_DRIVER_END

INPUT_PORTS_START(simpbowl)
	/* IN0 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Test Switch") PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_SPECIAL) /* EEPROM data */
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN1 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN2 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_START3)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(4)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(4)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_START4)

	/* IN3 */
	PORT_START
	PORT_BIT(0x7ff, 0x0000, IPT_TRACKBALL_X) PORT_SENSITIVITY(100) PORT_KEYDELTA(63) PORT_REVERSE PORT_PLAYER(1)

	/* IN4 */
	PORT_START
	PORT_BIT(0x7ff, 0x0000, IPT_TRACKBALL_Y) PORT_SENSITIVITY(100) PORT_KEYDELTA(63) PORT_PLAYER(1)

INPUT_PORTS_END

/**
 * Beat the Champ
 */
static READ32_HANDLER(btcflash_r)
{
	if (mem_mask == 0xffff0000) {
		return intelflash_read(0, offset * 2);
	} else if (mem_mask == 0x0000ffff) {
		return intelflash_read(0, (offset * 2) + 1) << 16;
	}

	return 0;
}

static WRITE32_HANDLER(btcflash_w)
{
	if (mem_mask == 0xffff0000) {
		intelflash_write(0, offset * 2, data & 0xffff);
	} else if (mem_mask == 0x0000ffff) {
		intelflash_write(0, (offset * 2) + 1, (data >> 16) & 0xffff);
	}
}

static UINT16 btc_trackball_prev[ 4 ];
static UINT32 btc_trackball_data[ 4 ];

static READ32_HANDLER(btc_trackball_r)
{

	if (offset == 1 && mem_mask == 0x0000ffff) {
		int axis;
		UINT16 diff;
		UINT16 value;

		for ( axis = 0; axis < 4; axis++ ) {
			value = readinputport(axis + 3);
			diff = value - btc_trackball_prev[ axis ];
			btc_trackball_prev[ axis ] = value;
			btc_trackball_data[ axis ] = ((diff & 0xf00) << 16) | ((diff & 0xff) << 8);
		}
	}
	return btc_trackball_data[ offset ] | (btc_trackball_data[ offset + 2 ] >> 8);
}

static WRITE32_HANDLER(btc_trackball_w)
{
}

static NVRAM_HANDLER(btchamp)
{
	nvram_handler_konamigv_93C46(file, read_or_write);
	nvram_handler_intelflash(0, file, "flash", read_or_write);
}

static DRIVER_INIT(btchamp)
{
	intelflash_init(0, FLASH_SHARP_LH28F400, NULL);

	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f680080, 0x1f68008f, 0, 0, btc_trackball_r);
	memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f680080, 0x1f68008f, 0, 0, btc_trackball_w);
	memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f6800e0, 0x1f6800e3, 0, 0, MWA32_NOP);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f380000, 0x1f3fffff, 0, 0, btcflash_r);
	memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f380000, 0x1f3fffff, 0, 0, btcflash_w);

	init_konamigv();
}

/**
 * Register the state of the driver
 */
static void konamigv_driver_state_save_register(void)
{
	state_save_register_global_array(sector_buffer);
	state_save_register_global(flash_address);
	state_save_register_global_array(trackball_prev);
	state_save_register_global_array(trackball_data);
	state_save_register_global_array(btc_trackball_prev);
	state_save_register_global_array(btc_trackball_data);
}

static MACHINE_DRIVER_START(btchamp)
	MDRV_IMPORT_FROM(konamigv)
	MDRV_NVRAM_HANDLER(btchamp)
MACHINE_DRIVER_END

INPUT_PORTS_START(btchamp)
	/* IN0 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Test Switch") PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_SPECIAL) /* EEPROM data */
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN1 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN2 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(3)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_START3)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(4)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(4)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(4)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_START4)

	/* IN3 */
	PORT_START
	PORT_BIT(0x7ff, 0x0000, IPT_TRACKBALL_X) PORT_SENSITIVITY(100) PORT_KEYDELTA(63) PORT_REVERSE PORT_PLAYER(1)

	/* IN4 */
	PORT_START
	PORT_BIT(0x7ff, 0x0000, IPT_TRACKBALL_Y) PORT_SENSITIVITY(100) PORT_KEYDELTA(63) PORT_PLAYER(1)

	/* IN5 */
	PORT_START
	PORT_BIT(0x7ff, 0x0000, IPT_TRACKBALL_X) PORT_SENSITIVITY(100) PORT_KEYDELTA(63) PORT_REVERSE PORT_PLAYER(2)

	/* IN6 */
	PORT_START
	PORT_BIT(0x7ff, 0x0000, IPT_TRACKBALL_Y) PORT_SENSITIVITY(100) PORT_KEYDELTA(63) PORT_PLAYER(2)

INPUT_PORTS_END

/**
 * Dead Eye
 *
 * Top board:
 *     PWB402610
 *     Xilinx XC3020A
 *     Xilinx 1718DPC
 *     74F244N (2 of these)
 *     LVT245SS (2 of theses)
 *
 * CD:
 *     P/N 002715
 *     054
 *     UA
 *     A01
 */
static READ32_HANDLER(kdeadeye_0_r)
{
	return readinputport(3);
}

static READ32_HANDLER(kdeadeye_1_r)
{
	return readinputport(4);
}

static READ32_HANDLER(kdeadeye_2_r)
{
	return readinputport(5);
}

static READ32_HANDLER(kdeadeye_3_r)
{
	return readinputport(6);
}

static READ32_HANDLER(kdeadeye_4_r)
{
	return readinputport(7);
}

static WRITE32_HANDLER(kdeadeye_0_w)
{
}

static int kdeadeye_crosshair_x(int port)
{
	const int portmin = 0x004c;
	const int portmax = 0x01bb;
	int x = (readinputport(port) - portmin);
	x *= (Machine->visible_area.max_x - Machine->visible_area.min_x);
	x /= (portmax - portmin);
	return Machine->visible_area.min_x + x;
}

static int kdeadeye_crosshair_y(int port)
{
	const int portmin = 0x0000;
	const int portmax = 0x00ef;
	int y = (readinputport(port) - portmin);
	y *= (Machine->visible_area.max_y - Machine->visible_area.min_y);
	y /= (portmax - portmin);
	return Machine->visible_area.min_y + y;
}

static VIDEO_UPDATE(kdeadeye)
{
	video_update_psx(screen, bitmap, cliprect);

	draw_crosshair(bitmap, kdeadeye_crosshair_x(3), kdeadeye_crosshair_y(4), cliprect, 0);
	draw_crosshair(bitmap, kdeadeye_crosshair_x(5), kdeadeye_crosshair_y(6), cliprect, 1);
}

static DRIVER_INIT(kdeadeye)
{
	intelflash_init(0, FLASH_SHARP_LH28F400, NULL);

	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f680080, 0x1f680083, 0, 0, kdeadeye_0_r);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f680090, 0x1f680093, 0, 0, kdeadeye_1_r);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f6800a0, 0x1f6800a3, 0, 0, kdeadeye_2_r);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f6800b0, 0x1f6800b3, 0, 0, kdeadeye_3_r);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f6800c0, 0x1f6800c3, 0, 0, kdeadeye_4_r);
	memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f6800e0, 0x1f6800e3, 0, 0, kdeadeye_0_w);
	memory_install_read32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f380000, 0x1f3fffff, 0, 0, btcflash_r);
	memory_install_write32_handler(0, ADDRESS_SPACE_PROGRAM, 0x1f380000, 0x1f3fffff, 0, 0, btcflash_w);

	init_konamigv();
}

static MACHINE_DRIVER_START(kdeadeye)
	MDRV_IMPORT_FROM(konamigv)
	MDRV_VIDEO_UPDATE(kdeadeye)
	MDRV_NVRAM_HANDLER(btchamp)
	MDRV_VISIBLE_AREA(0, 367, 0, 239)
MACHINE_DRIVER_END

INPUT_PORTS_START(kdeadeye)
	/* IN0 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Test Switch") PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_SPECIAL) /* EEPROM data */
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN1 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN2 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* IN3 */
	PORT_START
	PORT_BIT(0xffff, 0x0100, IPT_LIGHTGUN_X) PORT_MINMAX(0x004c, 0x01bb) PORT_SENSITIVITY(100) PORT_KEYDELTA(5) PORT_PLAYER(1)

	/* IN4 */
	PORT_START
	PORT_BIT(0xffff, 0x0077, IPT_LIGHTGUN_Y) PORT_MINMAX(0x0000, 0x00ef) PORT_SENSITIVITY(100) PORT_KEYDELTA(5) PORT_PLAYER(1)

	/* IN5 */
	PORT_START
	PORT_BIT(0xffff, 0x0100, IPT_LIGHTGUN_X) PORT_MINMAX(0x004c, 0x01bb) PORT_SENSITIVITY(100) PORT_KEYDELTA(5) PORT_PLAYER(2)

	/* IN6 */
	PORT_START
	PORT_BIT(0xffff, 0x0077, IPT_LIGHTGUN_Y) PORT_MINMAX(0x0000, 0x00ef) PORT_SENSITIVITY(100) PORT_KEYDELTA(5) PORT_PLAYER(2)

	/* IN7 */
	PORT_START
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

INPUT_PORTS_END

#define GV_BIOS \
	ROM_REGION32_LE(0x080000, REGION_USER1, 0) \
	ROM_LOAD("999a01.7e", 0x0000000, 0x080000, CRC(ad498d2d) SHA1(02a82a2fe1fba0404517c3602324bfa64e23e478))

/**
 * Visible area of the game play, without the black borders
 */
static DRIVER_INIT(lacrazyc_crop)
{
	init_konamigv();
	psx_gpu_crop_display(0, 0, 0, 0);
}

static MACHINE_DRIVER_START(lacrazyc_crop)
	MDRV_IMPORT_FROM(konamigv)
	MDRV_VISIBLE_AREA(0, 319, 0, 235)
MACHINE_DRIVER_END

static DRIVER_INIT(weddingr_crop)
{
	init_konamigv();
	psx_gpu_crop_display(0, 0, 0, 0);
}

static MACHINE_DRIVER_START(weddingr_crop)
	MDRV_IMPORT_FROM(konamigv)
	MDRV_VISIBLE_AREA(0, 314, 10, 233)
MACHINE_DRIVER_END

static DRIVER_INIT(nagano98_crop)
{
	init_konamigv();
	psx_gpu_crop_display(0, 0, 0, 0);
}

static MACHINE_DRIVER_START(nagano98_crop)
	MDRV_IMPORT_FROM(konamigv)
	MDRV_VISIBLE_AREA(0, 511, 8, 231)
MACHINE_DRIVER_END

ROM_START(konamigv)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, ROMREGION_ERASE00) /* default eeprom */
ROM_END

ROM_START(lacrazyc)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("lacrazyc.25c", 0x000000, 0x000080, CRC(e20e5730) SHA1(066b49236c658a4ef2930f7bacc4b2354dd7f240))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("gv027-a1", 0, BAD_DUMP SHA1(840d0d4876cf1b814c9d8db975aa6c92e1fe4039))
ROM_END

ROM_START(susume)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("susume.25c", 0x000000, 0x000080, CRC(52f17df7) SHA1(b8ad7787b0692713439d7d9bebfa0c801c806006))
	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("gv027j1", 0, BAD_DUMP SHA1(e7e6749ac65de7771eb8fed7d5eefaec3f902255))
ROM_END

ROM_START(hyperath)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("hyperath.25c", 0x000000, 0x000080, CRC(20a8c435) SHA1(a0f203a999757fba68b391c525ac4b9684a57ba9))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("gv021-j1", 0, SHA1(579442444025b18da658cd6455c51459fbc3de0e))
ROM_END

ROM_START(powyak96)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("powyak96.25c", 0x000000, 0x000080, CRC(405a7fc9) SHA1(e2d978f49748ba3c4a425188abcd3d272ec23907))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("powyak96", 0, BAD_DUMP SHA1(ebd0ea18ff9ce300ea1e30d66a739a96acfb0621))
ROM_END

ROM_START(weddingr)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("weddingr.25c", 0x000000, 0x000080, CRC(b90509a0) SHA1(41510a0ceded81dcb26a70eba97636d38d3742c3))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("weddingr", 0, BAD_DUMP SHA1(4e7122b191747ab7220fe4ce1b4483d62ab579af))
ROM_END

ROM_START(simpbowl)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("simpbowl.25c", 0x000000, 0x000080, CRC(2c61050c) SHA1(16ae7f81cbe841c429c5c7326cf83e87db1782bf))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("829uaa02", 0, SHA1(2ec4cc608d5582e478ee047b60ccee67b52f060c))
ROM_END

ROM_START(btchamp)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("btchmp.25c", 0x000000, 0x000080, CRC(6d02ea54) SHA1(d3babf481fd89db3aec17f589d0d3d999a2aa6e1))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("btchamp", 0, BAD_DUMP SHA1(c9c858e9034826e1a12c3c003dd068a49a3577e1))
ROM_END

ROM_START(kdeadeye)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("kdeadeye.25c", 0x000000, 0x000080, CRC(3935d2df) SHA1(cbb855c475269077803c380dbc3621e522efe51e))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("054uaa01", 0, SHA1(a05079e4e5024ca66b7f6b81de74695d86c62dd8))
ROM_END

ROM_START(nagano98)
	GV_BIOS

	ROM_REGION(0x0000080, REGION_USER2, 0) /* default eeprom */
	ROM_LOAD("nagano98.25c", 0x000000, 0x000080, CRC(b64b7451) SHA1(a77a37e0cc580934d1e7e05d523bae0acd2c1480))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("nagano98", 0, BAD_DUMP SHA1(1be7bd4531f249ff2233dd40a206c8d60054a8c6))
ROM_END

/* BIOS placeholder */
GAME(1995, konamigv, 0, konamigv, konamigv, konamigv, ROT0, "Konami", "Baby Phoenix/GV System", NOT_A_DRIVER)

GAME(1996, powyak96, konamigv, powyak96, konamigv, konamigv, ROT0, "Konami", "Jikkyou Powerful Pro Yakyuu '96 (GV017 Japan 1.03)", GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1996, hyperath, konamigv, konamigv, konamigv, konamigv, ROT0, "Konami", "Hyper Athlete (GV021 Japan 1.00)", GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1996, lacrazyc, konamigv, lacrazyc_crop, konamigv, lacrazyc_crop, ROT0, "Konami", "Let's Attack Crazy Cross (GV027 Asia 1.10)", GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1996, susume, lacrazyc, lacrazyc_crop, konamigv, lacrazyc_crop, ROT0, "Konami", "Susume! Taisen Puzzle-Dama (GV027 Japan 1.20)", GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1996, btchamp, konamigv, btchamp, btchamp, btchamp, ROT0, "Konami", "Beat the Champ (GV053 UAA01)", GAME_NOT_WORKING | GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS)
GAME(1996, kdeadeye, konamigv, kdeadeye, kdeadeye, kdeadeye, ROT0, "Konami", "Dead Eye (GV054 UAA01)", GAME_NOT_WORKING | GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS)
GAME(1997, weddingr, konamigv, weddingr_crop, weddingr, weddingr_crop, ROT0, "Konami", "Wedding Rhapsody (GX624 JAA)", GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1998, nagano98, konamigv, nagano98_crop, konamigv, nagano98_crop, ROT0, "Konami", "Nagano Winter Olympics '98 (GX720 EAA)", GAME_IMPERFECT_SOUND | GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(2000, simpbowl, konamigv, simpbowl, simpbowl, simpbowl, ROT0, "Konami", "The Simpsons Bowling (GQ829 UAA)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)

