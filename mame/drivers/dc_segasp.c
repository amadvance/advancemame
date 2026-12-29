// license:GPL-2.0+
// copyright-holders:David Haywood, MetalliC, flyinghead, Andrea Mazzoleni
/*
 *
 * Sega System SP (Spider)
 * skeleton driver
 *
 * this is another 'Naomi-derived' system
 *
 * as for SP... it must be done having few things in mind:
 * differences with Naomi in SH4 memory map only:
 * 0x00200000 - 0x00207fff - no SRAM here
 * 0x01000000 - 0x0100ffff - banked access to ROM board address space, see later
 * 0x01010000 - 0x010101ff - I/O registers, IRQ control, reg 0 - upper 16bits of rombd bank address
 *
 * as for ROM board - unlike regular Naomi M4 it have not only ROM itself,
 * but the other hardware too*:
 * 0x00000000 - 0x1fffffff - FlashROM, like in regular Naomi M4 cart
 * 0x39xxxxxx - SRAM(128KB)**
 * 0x3axxxxxx - CF IDE registers (0 - data, 4 - error, 8 - sector count, etc)
 * 0x3bxxxxxx - CF IDE AltStatus/Device Ctrl register
 * 0x3dxxxxxx - Network aka Media board shared buffer/RAM
 * 0x3fxxxxxx - Network board present flag (0x01)**
 *
 * *note: M4-decryption works for all areas if address bit 30 is 1,
 * for example BIOS can read CF IDE data with on-fly data decryption
 *
 * **note: this is 8bit device on 16bit bus, each even byte access actual
 * data, each odd byte is 0xFF.
 *
 * so, unlike regular Naomi this "rom board" can be accessed via BOTH regular
 * G1 bus PIO or DMA, or directly via banked  area 0x0100xxxx in SH4 address space.
 *
 *
 *
 * todo: make this actually readable, we don't support unicode source files
 *
 *  Title                                       PCB ID     REV CFID    Dumped Region  PIC             MAIN BD Serial
 * 100&Medal Kazaaan!!                         834-15052                 ROM  JP     253-5508-0626J  AAFE-xxxxxxxxxxx
 * 100&Medal Kazaaan!!                         834-15052      MDA-C0091A CF   JP     253-5508-0626J  AAFE-xxxxxxxxxxx
 * 100&Medal Gekikazaaan!!                     834-15148      MDA-C0098  CF   JP     253-5508-0637J  AAFE-xxxxxxxxxxx
 * 100&Medal Gekikazaaan!!                     834-15148      MDA-C0098C CF   JP     253-5508-0637J  AAFE-xxxxxxxxxxx
 * 100&Medal Gekikazaaan!!                     834-15148      MDA-C0098D CF   JP     253-5508-0637J  AAFE-xxxxxxxxxxx
 * Aminosan (satellite)                        837-15041    F*           ROM  JP     253-5508-0613J  AAFG-01A40195003, Medal
 * Arabian Jewel                               834-15011      MDA-C0090  CF   JP     253-5508-616J   AAFE-xxxxxxxxxxx
 * Arabian Jewel (main)                        834-15011                 ROM  JP     253-5508-616J   AAFE-xxxxxxxxxxx
 * Arabian Jewel (satellite)                   837-15019                 ROM  JP     not used        AAFE-xxxxxxxxxxx
 * Battle Police                               ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * Battle Racer                                834-14882NRU              ROM  JP     253-5508-0579J  AAFE-xxxxxxxxxxx, GAME BD SP BTR NRU
 * Beetle DASH!!                               ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * Bingo Galaxy (main)                         834-14788    C            ROM  JP     253-5508-0513J  AAFE-01A37754716, AAFE-01E10924916, AAFE-01D67304905, Medal
 * Bingo Galaxy (main)                         834-14788    C MDA-C0039A CF   JP     253-5508-0513J  AAFE-xxxxxxxxxxx
 * Bingo Galaxy (main)                         834-14788    C MDA-C0039B CF   JP     253-5508-0513J  AAFE-xxxxxxxxxxx
 * Bingo Galaxy (main)                         834-14788    C MDA-C0039C CF   JP     253-5508-0513J  AAFE-xxxxxxxxxxx
 * Bingo Galaxy (satellite)                    837-14481    C            ROM  JP     not used        AAFE-01A36474716, Medal
 * Bingo Galaxy (satellite)                    837-14789    F*           ROM  JP     not used        AAFE-xxxxxxxxxxx, game is same as above
 * Bingo Parade                                ???-?????      MDA-C0008E CF   JP     253-5508-0407J  AAFE-xxxxxxxxxxx, Medal
 * Brick People / Block People                 834-14881                 ROM  ANY    253-5508-0558   AAFE-01F67905202, AAFE-01F68275202
 * Dinosaur King                               834-14493                 no   JP     ???-????-????   AAFE-xxxxxxxxxxx
 * Dinosaur King                               834-14493-01 D            ROM  US     253-5508-0408   AAFE-01D1132xxxx, AAFE-01D15924816
 * Dinosaur King (tournament mode update)      834-14622                 no   JP     ???-????-????   AAFE-xxxxxxxxxxx
 * Dinosaur King - Operation: Dinosaur Rescue  837-14434-91              ROM  US/EXP 253-5508-0408   AAFE-01A30164715, AAFE-01B92094811
 * - // -                                      834-14662-01    MDA-C0021 CF                          AAFE-01B87574811
 * Dinosaur King 2                             ???-?????                 no          253-5508-0408   AAFE-xxxxxxxxxxx
 * Dinosaur King 2 Ver 2.5                     834-14739       MDA-C0030 no   JP     253-5508-0408   AAFE-xxxxxxxxxxx
 * Dinosaur King 2 Ver 2.5                     834-14792-02 F  MDA-C0047 CF   EXP    253-5508-0408   AAFE-01D73384904
 * Dinosaur King 2 Ver 2.501 China             ???-?????       MDA-C0081 CF   EXP    253-5508-0408   AAFE-xxxxxxxxxxx
 * Dinosaur King Ver 4.000                     ???-?????       MDA-C0061 CF   JP     253-5508-0408   AAFE-xxxxxxxxxxx
 * Disney: Magical Dream Dance on Stage        ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * Future Police Patrol Chase                  ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * Galileo Factory (main)                      834-14773    F*           ROM  JP     ???-????-????   AAFE-01F9856xxxx
 * Heat Up Hockey Image                        834000201  TSB0-SEGA00001 CF   JP     253-5508-0606J  AAFE-xxxxxxxxxxx also seen on PCB# 8340002
 * Heat Up Hockey Image                        8340002         MDA-C0099 no   JP     253-5508-0606J  AAFE-xxxxxxxxxxx
 * Heat Up Hockey Image                        8340002         MDA-C0100 no   JP     253-5508-0606J  AAFE-xxxxxxxxxxx
 * Issyouni Turbo Drive                        ???-?????                 no          ???-????-????   AAFE-01E91305101
 * Isshoni Wanwan Waiwai Puppy 2008            834-14747                 ROM         253-5508-0496J  AAFE-01E34655005
 * Isshoni Wanwan Waiwai Puppy (INW PUPPY)     834-14826       MDA-C0052 no          ???-????-????   AAFE-xxxxxxxxxxx
 * King of Beetle: Battle Terminal             ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * Kouchu ouja Mushiking Popo no boukenhen     834-14583                 no   JP     ???-????-????   AAFE-xxxxxxxxxxx
 * Love & Berry 2K5 Spring/Summer              834-14535       MDA-C0003 no   JP     ???-????-????   AAFE-xxxxxxxxxxx
 * Love & Berry 2K5 Autumn/Winter              834-14556                 no   JP     ???-????-????   AAFE-xxxxxxxxxxx
 * Love & Berry Ver 1.003                      834-14661-02              ROM  EXP    253-5508-0446   AAFE-01D84934906
 * Love & Berry Ver 2.000                      834-14661-02              ROM  EXP    253-5508-0446   AAFE-01D8493xxxx
 * Love & Berry 3 EXP Ver 1.002                834-14661-01    MDA-C0042 CF   US/EXP 253-5508-0446   AAFE-01D64704904
 * Love & Berry 3 CHN                          ???-?????       MDA-C0071 CF   EXP    253-5508-0446   AAFE-01G15765216
 * Magical Poppins (Medalink)                  837-14700    F*           ROM  JP     253-5508-0474J  AAFE-xxxxxxxxxxx, Satellite Medal
 * Manpuku Suizokukan                          8340004      F            ROM  JP     253-5508-0640JN AAFE-01E32815002
 * Marine & Marine 2K7 1ST                     834-14749                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * Mirage World (SP MRW SATL)                  834-14713                 ROM  ANY    ???-????-????   AAFG-01A3xxxxxxx, Medal
 * Monopoly: The Medal                         ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx, Medal
 * Monopoly: The Medal 2nd Edition (main)      ???-?????       MDA-C0056A     JP     253-5508-0528J  AAFE-xxxxxxxxxxx, Medal
 * Monopoly: The Medal 2nd Edition (satellite) 837-14528                 ROM  JP     not used        AAFE-xxxxxxxxxxx, Medal
 * Mushiking 2K6 2ND                           ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * Mushiking 2K7 1ST                           834-14734       MDA-C0028 no   JP     ???-????-????   AAFE-xxxxxxxxxxx
 * Ocha-Ken Hot Medal (Medalink)               837-14790    G            ROM  JP     unknown         AAFE-01G03115212, Satellite Medal
 * Puyo Puyo! The Medal Edition (Medalink)     837-14875    F            ROM  JP     253-5508-0568J  AAFE-01E78365014
 * Tetris Giant / Tetris Dekaris               834-14970    G  MDA-C0076 CF   ANY    253-5508-0604   AAFE-01G03025212
 * Tetris Giant / Tetris Dekaris Ver.2.000     834-14970    G            ROM  ANY    253-5508-0604   AAFE-xxxxxxxxxxx
 * Thomas: The Tank Engine                     ???-?????                 no          ???-????-????   AAFE-xxxxxxxxxxx
 * UNO the Medal (Medalink)                    837-14804    F*           ROM  JP     253-5508-0526J  AAFE-01G00225212, Satellite Medal
 * Western Dream Gold (Medalink)               837-14699    F*           ROM  JP     253-5508-0473J  AAFE-xxxxxxxxxxx, Satellite Medal
 * Yataimura Kingyosukui (1-player, Japan)     8340003      D            ROM  JP     253-5509-5151J  AAFE-01C68774814
 * Yataimura Kingyosukui (4-player, China)     834000101    F          ROM/CF EXP    253-5509-5142E  AAFE-01D84514911
 * Yataimura Shateki (1-player, Japan)         834000301    D            ROM  JP     253-5508-0628J  AAFE-01C37464814
 * Unknown                                     834-14865                      JAP
 *
 * REV PCB       IC6s      Flash       AU1500
 * C  171-8278C  315-6370  8x 128Mbit  AMD
 * D  171-8278D  315-6370  8x 128Mbit  AMD
 * F  171-8278F  315-6416  8x 512Mbit  AMD
 * F* 171-8278F  315-6416  2x 512Mbit  RMI
 * G  171-8278G  315-6416  2x 512Mbit  RMI
 */
/*
 * Differences from MAME:
 * Only the video games, without the medal, gambling, redemption and music
 * games. In MAME all of them are not working. The devices of the ROM board
 * and of the G2 bus are in segasp.c, derived from Flycast. The BIOS defaults
 * to the version 2.01 for all the games, as in Flycast. The Dreamcast system
 * bus, AICA and PowerVR2 are shared with the NAOMI and Atomiswave drivers.
 * The ic65 of kingyo is loaded after the ic64, as in Flycast, and not over it
 * as in MAME. The games on CompactFlash are copied in the flash memory at the
 * start, instead of being installed by the BIOS, that needs two minutes at each
 * boot as the flash memory is not saved. The orientation of huhimage is the one
 * of Flycast. The hopper of kingyo is always full and pays immediately.
 * The visible area is the one that the games set, to not change it at the start.
 */

#include <math.h>
#include "driver.h"
#include "cpu/sh4/sh4.h"
#include "machine/dc.h"
#include "machine/dc_g2if.h"
#include "machine/eeprom.h"
#include "machine/maple-dc.h"
#include "machine/naomibd.h"
#include "machine/naomig1.h"
#include "machine/segasp.h"
#include "machine/segaspcr.h"
#include "machine/x76f100.h"
#include "vidhrdw/powervr2.h"

static UINT16 segasp_board_id;
static UINT8 segasp_card; /* type of the card devices */
static UINT8 segasp_hopper; /* set if the game has a coin hopper */
static UINT8 hopper_running;
static double hopper_start;

/**
 * Sensor of the coins paid by the hopper, one every 50 ms for 10 ms, as in Flycast
 */
static int hopper_sensor(void)
{
	return hopper_running && fmod(timer_get_time() - hopper_start, 0.050) >= 0.040;
}

static UINT8 segasp_port_r(unsigned port)
{
	switch (port) {
	case SEGASP_CN9_17 :
		segasp_card_update();
		return readinputportbytag("IN_PORT0");
	case SEGASP_CN9_41 : return readinputportbytag("IN_PORT1") | (hopper_sensor() ? 0x40 : 0);
	case SEGASP_CN9_25 : return readinputportbytag("IN_PORT3");
	case SEGASP_CN9_33 : return readinputportbytag_safe("IN_CN9_33", 0xff);
	case SEGASP_DSW : return readinputportbytag("DSW") | readinputportbytag("IN_PORT2");
	case SEGASP_CONFIG : return readinputportbytag("CFG");
	}
	return 0;
}

static void segasp_port_w(unsigned port, UINT8 data)
{
	if (port == SEGASP_CN9_49 && segasp_hopper) {
		/* bit 4 is the motor of the hopper */
		if ((data & 0x10) && !hopper_running)
			hopper_start = timer_get_time();
		hopper_running = (data >> 4) & 1;
	}
}

static const struct segasp_interface segasp_intf = {
	segasp_port_r,
	segasp_port_w
};

/**
 * No maple devices
 */
static int segasp_maple_input(unsigned port, unsigned field)
{
	return -1;
}

/**
 * Bit 4 is the EEPROM data
 */
static READ64_HANDLER(sn_93c46a_r)
{
	/* only the old REV D PCB has the DIP switches 3 and 4 here, the newer ones always read 0 */
	return EEPROM_read_bit() << 4;
}

static WRITE64_HANDLER(sn_93c46a_w)
{
	if (!(mem_mask & 0xff)) {
		/* bit 3 is data, bit 2 is clock, bit 5 is cs */
		EEPROM_write_bit((data >> 3) & 1);
		EEPROM_set_cs_line((data & 0x20) ? CLEAR_LINE : ASSERT_LINE);
		EEPROM_set_clock_line((data & 0x04) ? ASSERT_LINE : CLEAR_LINE);
	}
}

static ADDRESS_MAP_START(segasp_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x00000000, 0x001fffff) AM_ROM AM_REGION(REGION_USER1, 0) AM_WRITENOP
	AM_RANGE(0x005f6800, 0x005f69ff) AM_MIRROR(0x02000000) AM_READWRITE(dc_sysctrl_r, dc_sysctrl_w)
	AM_RANGE(0x005f6c00, 0x005f6cff) AM_MIRROR(0x02000000) AM_READWRITE(maple_r, maple_w)
	AM_RANGE(0x005f7000, 0x005f70ff) AM_MIRROR(0x02000000) AM_READWRITE(naomi_board_r, naomi_board_w)
	AM_RANGE(0x005f7400, 0x005f74ff) AM_MIRROR(0x02000000) AM_READWRITE(naomi_g1_r, naomi_g1_w)
	AM_RANGE(0x005f7800, 0x005f78ff) AM_MIRROR(0x02000000) AM_READWRITE(dc_g2_r, dc_g2_w)
	AM_RANGE(0x005f7c00, 0x005f7cff) AM_MIRROR(0x02000000) AM_READWRITE(pvr_dma_r, pvr_dma_w)
	AM_RANGE(0x005f8000, 0x005f9fff) AM_MIRROR(0x02000000) AM_READWRITE(pvr_ta_r, pvr_ta_w)
	AM_RANGE(0x00700000, 0x00707fff) AM_MIRROR(0x02000000) AM_READWRITE(dc_aica_r, dc_aica_w)
	AM_RANGE(0x00710000, 0x0071000f) AM_MIRROR(0x02000000) AM_READWRITE(dc_rtc_r, dc_rtc_w)
	AM_RANGE(0x00800000, 0x00ffffff) AM_MIRROR(0x02000000) AM_READWRITE(dc_soundram_r, dc_soundram_w)
	AM_RANGE(0x01000000, 0x0100ffff) AM_READWRITE(segasp_bank_r, segasp_bank_w)
	AM_RANGE(0x01010000, 0x010101ff) AM_READWRITE(segasp_reg_r, segasp_reg_w)
	AM_RANGE(0x04000000, 0x04ffffff) AM_MIRROR(0x02000000) AM_RAM AM_WRITE(pvr_texture_ram_w) AM_BASE(&dc_texture)
	AM_RANGE(0x05000000, 0x05ffffff) AM_MIRROR(0x02000000) AM_READWRITE(pvr_framebuffer_r, pvr_framebuffer_w) AM_BASE(&dc_framebuffer)
	AM_RANGE(0x0c000000, 0x0dffffff) AM_MIRROR(0x02000000) AM_RAM AM_BASE(&dc_mainram)
	AM_RANGE(0x10000000, 0x107fffff) AM_MIRROR(0x02000000) AM_WRITE(ta_fifo_poly_w)
	AM_RANGE(0x10800000, 0x10ffffff) AM_MIRROR(0x02000000) AM_WRITE(pvr_yuv_w)
	AM_RANGE(0x11000000, 0x11ffffff) AM_WRITE(dc_texture0_w)
	AM_RANGE(0x13000000, 0x13ffffff) AM_WRITE(dc_texture1_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(segasp_port, ADDRESS_SPACE_IO, 64)
	AM_RANGE(0x00, 0x0f) AM_READWRITE(sn_93c46a_r, sn_93c46a_w)
ADDRESS_MAP_END

static MACHINE_START(segasp)
{
	struct naomi_board_config config = { NAOMI_BOARD_SP, 0, segasp_board_id };

	segasp_board_init(&segasp_intf, memory_region(REGION_USER2), memory_region_length(REGION_USER2));
	segasp_card_init(segasp_card);
	naomi_board_init(&config, memory_region(REGION_USER2), memory_region_length(REGION_USER2), memory_region(REGION_USER5));
	segasp_board_install();
	/* the security EEPROM of the NAOMI cartridges is not present */
	x76f100_init(0);
	EEPROM_init(&eeprom_interface_93C46);
	sh4_set_fastram(0, 0x0c000000, 0x0dffffff, 0x02000000, dc_mainram);
	sh4_set_jit_flags(0, SH4_JIT_NATIVE_DIVISION);
	dc_start(0x01ffffff, PVR_RENDER_VQ_TEXTURE_CACHE | PVR_RENDER_DIRECT_SCANOUT | PVR_RENDER_FAST_2D | PVR_RENDER_VRAM_16MB | PVR_RENDER_SORT_TRANSLUCENT);
	maple_start(segasp_maple_input, dc_maple_irq);
	state_save_register_global(hopper_running);
	state_save_register_global(hopper_start);
	return 0;
}

static MACHINE_RESET(segasp)
{
	naomi_board_reset();
	segasp_board_reset();
	segasp_card_reset();
	dc_reset();
	hopper_running = 0;
}

static NVRAM_HANDLER(segasp)
{
	if (read_or_write)
		EEPROM_save(file, "main_eeprom");
	else if (!EEPROM_load(file, "main_eeprom"))
		EEPROM_set_data(memory_region(REGION_USER3), memory_region_length(REGION_USER3));
	nvram_handler_segasp_board(file, read_or_write, memory_region(REGION_USER4));
	nvram_handler_segasp_card(file, read_or_write);
}

static MACHINE_DRIVER_START(segasp)
	MDRV_IMPORT_FROM(dc)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(segasp_map, 0)
	MDRV_CPU_IO_MAP(segasp_port, 0)

	MDRV_MACHINE_START(segasp)
	MDRV_MACHINE_RESET(segasp)
	MDRV_NVRAM_HANDLER(segasp)

	/* the area selected by the games at startup, to avoid a video mode change */
	MDRV_VISIBLE_AREA(29, 668, 0, 479)
MACHINE_DRIVER_END

/* the switches of the board and the service inputs */
static INPUT_PORTS_START(segasp_board)
	PORT_START_TAG("CFG")
	PORT_DIPNAME(0x01, 0x01, "ROM Board type")
	PORT_DIPSETTING(0x00, "other")
	PORT_DIPSETTING(0x01, "M4-type")
	PORT_DIPNAME(0x02, 0x00, "BIOS Debug mode")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x02, DEF_STR(On))

	PORT_START_TAG("DSW")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Unknown)) PORT_DIPLOCATION("SW:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, DEF_STR(Unknown)) PORT_DIPLOCATION("SW:2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, "Monitor") PORT_DIPLOCATION("SW:3")
	PORT_DIPSETTING(0x04, "31 kHz")
	PORT_DIPSETTING(0x00, "15 kHz")
	PORT_DIPNAME(0x08, 0x00, DEF_STR(Unknown)) PORT_DIPLOCATION("SW:4") /* Must be ON, with off BIOS bootstrap will deadloop with green screen */
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START_TAG("IN_PORT1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_SERVICE_NO_TOGGLE(0x04, IP_ACTIVE_LOW)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0xca, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* the test and service switches are here only in the old revisions of the PCB */
	PORT_START_TAG("IN_PORT2")
	PORT_BIT(0xf0, IP_ACTIVE_LOW, IPT_UNKNOWN)
INPUT_PORTS_END

static INPUT_PORTS_START(segasp)
	PORT_INCLUDE(segasp_board)

	PORT_START_TAG("IN_PORT0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)

	PORT_START_TAG("IN_PORT3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
INPUT_PORTS_END

static INPUT_PORTS_START(tetgiant)
	PORT_INCLUDE(segasp)

	PORT_MODIFY("IN_PORT0")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_4WAY
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_4WAY PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_4WAY
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_4WAY PORT_PLAYER(2)
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_MODIFY("IN_PORT3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_4WAY
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_4WAY PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("P1 Button L")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Button L")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("P1 Button R")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) PORT_NAME("P2 Button R")
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNKNOWN)
INPUT_PORTS_END

/* the names are the ones of the USA version, few dinosaurs rename their moves */
#define DINOKING_CARDS(name) \
	PORT_DIPNAME(0x003f, 0x0000, name " Dinosaur Card") \
	PORT_DIPSETTING(0x0000, "Tyrannosaurus (Fire)") \
	PORT_DIPSETTING(0x0001, "Spinosaurus (Water)") \
	PORT_DIPSETTING(0x0002, "Styracosaurus (Lightning)") \
	PORT_DIPSETTING(0x0003, "Saichania (Earth)") \
	PORT_DIPSETTING(0x0004, "Parasaurolophus (Grass)") \
	PORT_DIPSETTING(0x0005, "Carnotaurus (Wind)") \
	PORT_DIPSETTING(0x0006, "Carcharodontosaurus (Fire)") \
	PORT_DIPSETTING(0x0007, "Amargasaurus (Water)") \
	PORT_DIPSETTING(0x0008, "Pachyrhinosaurus (Lightning)") \
	PORT_DIPSETTING(0x0009, "Stegosaurus (Earth)") \
	PORT_DIPSETTING(0x000a, "Lambeosaurus (Grass)") \
	PORT_DIPSETTING(0x000b, "Utahraptor (Wind)") \
	PORT_DIPSETTING(0x000c, "Torvosaurus (Fire)") \
	PORT_DIPSETTING(0x000d, "Baryonyx (Water)") \
	PORT_DIPSETTING(0x000e, "Torosaurus (Lightning)") \
	PORT_DIPSETTING(0x000f, "Edmontonia (Earth)") \
	PORT_DIPSETTING(0x0010, "Shantungosaurus (Grass)") \
	PORT_DIPSETTING(0x0011, "Ceratosaurus (Wind)") \
	PORT_DIPSETTING(0x0012, "Acrocanthosaurus (Fire)") \
	PORT_DIPSETTING(0x0013, "Saltasaurus (Water)") \
	PORT_DIPSETTING(0x0014, "Triceratops (Lightning)") \
	PORT_DIPSETTING(0x0015, "Ankylosaurus (Earth)") \
	PORT_DIPSETTING(0x0016, "Maiasaura (Grass)") \
	PORT_DIPSETTING(0x0017, "Allosaurus (Wind)") \
	PORT_DIPSETTING(0x0018, "Giganotosaurus (Fire)") \
	PORT_DIPSETTING(0x0019, "Suchomimus (Water)") \
	PORT_DIPSETTING(0x001a, "Chasmosaurus (Lightning)") \
	PORT_DIPSETTING(0x001b, "Kentrosaurus (Earth)") \
	PORT_DIPSETTING(0x001c, "Iguanodon (Grass)") \
	PORT_DIPSETTING(0x001d, "Neovenator (Wind)") \
	PORT_DIPSETTING(0x001e, "Tarbosaurus (Fire)") \
	PORT_DIPSETTING(0x001f, "Camarasaurus (Water)") \
	PORT_DIPSETTING(0x0020, "Centrosaurus (Lightning)") \
	PORT_DIPSETTING(0x0021, "Sauropelta (Earth)") \
	PORT_DIPSETTING(0x0022, "Tsintaosaurus (Grass)") \
	PORT_DIPSETTING(0x0023, "Monolophosaurus (Wind)") \
	PORT_DIPSETTING(0x0024, "Gorgosaurus (Fire)") \
	PORT_DIPSETTING(0x0025, "Irritator (Water)") \
	PORT_DIPSETTING(0x0026, "Einiosaurus (Lightning)") \
	PORT_DIPSETTING(0x0027, "Wuerhosaurus (Earth)") \
	PORT_DIPSETTING(0x0028, "Ouranosaurus (Grass)") \
	PORT_DIPSETTING(0x0029, "Dilophosaurus (Wind)") \
	PORT_DIPSETTING(0x002a, "Therizinosaurus") \
	PORT_DIPSETTING(0x002b, "Pachycephalosaurus") \
	PORT_DIPSETTING(0x002c, "Deinonychus") \
	PORT_DIPSETTING(0x002d, "Gorgosaurus 2 (Fire)") \
	PORT_DIPSETTING(0x002e, "Irritator 2 (Water)") \
	PORT_DIPSETTING(0x002f, "Einiosaurus 2 (Lightning)") \
	PORT_DIPSETTING(0x0030, "Wuerhosaurus 2 (Earth)") \
	PORT_DIPSETTING(0x0031, "Ouranosaurus 2 (Grass)") \
	PORT_DIPSETTING(0x0032, "Dilophosaurus 2 (Wind)") \
	PORT_DIPNAME(0x01c0, 0x0000, name " Rock Card") \
	PORT_DIPSETTING(0x0000, "Tail Smash") \
	PORT_DIPSETTING(0x0040, "Stomping Hammer") \
	PORT_DIPSETTING(0x0080, "Diving Press") \
	PORT_DIPSETTING(0x00c0, "Critical Block") \
	PORT_DIPSETTING(0x0100, "Final Fury") \
	PORT_DIPSETTING(0x0140, "Super Move") \
	PORT_DIPNAME(0x0e00, 0x0000, name " Scissors Card") \
	PORT_DIPSETTING(0x0000, "Kamikaze Tackle") \
	PORT_DIPSETTING(0x0200, "Death Grind") \
	PORT_DIPSETTING(0x0400, "Hell Smash") \
	PORT_DIPSETTING(0x0600, "Tie Breaker") \
	PORT_DIPSETTING(0x0800, "Quick Strike") \
	PORT_DIPSETTING(0x0a00, "Super Move") \
	PORT_DIPNAME(0x7000, 0x0000, name " Paper Card") \
	PORT_DIPSETTING(0x0000, "Neck Crusher") \
	PORT_DIPSETTING(0x1000, "Atomic Bomb") \
	PORT_DIPSETTING(0x2000, "Dino Swing") \
	PORT_DIPSETTING(0x3000, "Haste") \
	PORT_DIPSETTING(0x4000, "Recovery") \
	PORT_DIPSETTING(0x5000, "Super Move")

static INPUT_PORTS_START(dinoking)
	PORT_INCLUDE(segasp)

	PORT_MODIFY("IN_PORT0")
	PORT_BIT(0xfc, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_MODIFY("IN_PORT3")
	PORT_BIT(0x03, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("P1 Rock")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Rock")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("P1 Scissors")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) PORT_NAME("P2 Scissors")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("P1 Paper")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2) PORT_NAME("P2 Paper")

	PORT_START_TAG("SWIPE")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("P1 Swipe Dinosaur Card")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(2) PORT_NAME("P2 Swipe Dinosaur Card")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_NAME("P1 Swipe Move Card")
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_PLAYER(2) PORT_NAME("P2 Swipe Move Card")

	PORT_START_TAG("CARD1")
	DINOKING_CARDS("P1")

	PORT_START_TAG("CARD2")
	DINOKING_CARDS("P2")

	/* card dispenser: ready, without a jam, and not empty */
	PORT_START_TAG("IN_CN9_33")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0xfb, IP_ACTIVE_LOW, IPT_UNKNOWN)
INPUT_PORTS_END

static INPUT_PORTS_START(kingyo)
	PORT_INCLUDE(segasp_board)

	PORT_START_TAG("IN_PORT0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0xe0, IP_ACTIVE_LOW, IPT_UNKNOWN)

	/* the coin sensors are active for 100 ms, a longer time is a jam */
	PORT_MODIFY("IN_PORT1")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN1) PORT_IMPULSE(6)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN2) PORT_IMPULSE(6)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SPECIAL) /* coins paid by the hopper */
	PORT_BIT(0x8a, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN_PORT3")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNKNOWN)
INPUT_PORTS_END

SYSTEM_BIOS_START(segasp)
	SYSTEM_BIOS_ADD(0, "v201", "BOOT VER 2.01")
	SYSTEM_BIOS_ADD(1, "v200", "BOOT VER 2.00")
	SYSTEM_BIOS_ADD(2, "v101", "BOOT VER 1.01")
SYSTEM_BIOS_END

#define SEGASP_BIOS \
	ROM_REGION(0x200000, REGION_USER1, 0) \
	ROMX_LOAD("epr-24328a.ic50", 0x000000, 0x200000, CRC(03ec3805) SHA1(a8fbaea826ca257be0b2b86952f247254929e046), ROM_BIOS(1)) \
	ROMX_LOAD("epr-24328.ic50", 0x000000, 0x200000, CRC(25f2ef00) SHA1(e58dec9f171e52b3ded213b3fcd9a0de8a438076), ROM_BIOS(2)) \
	ROMX_LOAD("epr-24236a.ic50", 0x000000, 0x200000, CRC(ca7df0de) SHA1(504c74d5fc96c53ef9f7753e9e37fb8b39cb628c), ROM_BIOS(3)) \
	ROM_REGION(0x80, REGION_USER3, 0) \
	ROM_LOAD16_WORD("mb_serial.ic57", 0x0000, 0x0080, CRC(e1e3c009) SHA1(66bc636c527389c3338f631d78c788b4bd4e93be))

/* the region is in the EEPROM of the ROM board, erased in the Japanese ones */
#define SEGASP_JP \
	ROM_REGION(0x80, REGION_USER4, ROMREGION_ERASEFF)

#define SEGASP_US \
	ROM_REGION(0x80, REGION_USER4, 0) \
	ROM_LOAD16_WORD("mb_eeprom_us.ic54s", 0x0000, 0x0080, CRC(4186d7ab) SHA1(fc23da69a511a7643b6a066161bcfc3cdeeacf04))

#define SEGASP_EXP \
	ROM_REGION(0x80, REGION_USER4, 0) \
	ROM_LOAD16_WORD("mb_eeprom_exp.ic54s", 0x0000, 0x0080, CRC(947ddfad) SHA1(832a3db097af680d1d0eb9451b4650565f0cf8c7))

ROM_START(segasp)
	SEGASP_BIOS
	SEGASP_JP

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASEFF)

	ROM_REGION(0x800, REGION_USER5, ROMREGION_ERASE)
ROM_END

ROM_START(brickppl)
	SEGASP_BIOS
	SEGASP_JP

	ROM_REGION(0x10000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ic62", 0x00000000, 0x4000000, CRC(d79afdb6) SHA1(328e535980624d9173164b756ebbdc1ca4cb6f18))
	ROM_LOAD("ic63", 0x04000000, 0x4000000, CRC(4f3c0937) SHA1(72d68b66c57ff539b8058f80f1a15ffa44095460))
	ROM_LOAD("ic64", 0x08000000, 0x4000000, CRC(383e90d9) SHA1(eeca4b1bd0cd1fed7b85f045d71e0c7258d4350b))
	ROM_LOAD("ic65", 0x0c000000, 0x4000000, CRC(4c29b5ac) SHA1(9e6a79ad2d2498eed5b2590c8764222e7d6c0229))

	ROM_REGION(0x800, REGION_USER5, 0)
	ROM_LOAD("317-0558-com.ic15", 0, 0x800, BAD_DUMP CRC(7592d004) SHA1(632373d807f54953d68c95a9f874ed3e8011f085))
ROM_END

ROM_START(dinoking)
	SEGASP_BIOS
	SEGASP_US

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ic62", 0x00000000, 0x01000000, CRC(8bd18bf7) SHA1(8972ed2bf5bc2f8af9b864118f7a22940c392079))
	ROM_LOAD("ic63", 0x01000000, 0x01000000, CRC(8e8c8d1b) SHA1(4ec4a91515e57524d82a0cb98beabe8a286a5cd1))
	ROM_LOAD("ic64", 0x02000000, 0x01000000, CRC(01b32ff7) SHA1(27301813ccd895b16a247ebed5edc3d8e3eab334))
	ROM_LOAD("ic65", 0x03000000, 0x01000000, CRC(4b60cdb3) SHA1(4ad3e97845d6bdd8b32369aa23e622e066c8ba67))
	ROM_LOAD("ic66s", 0x04000000, 0x01000000, CRC(ee3c278e) SHA1(3273a9f1eace78f65ba25bf0f6fcaa77fa421fc4))
	ROM_LOAD("ic67s", 0x05000000, 0x01000000, CRC(42441393) SHA1(7ba94bc12ace699ea1159cece3d070fb35789d31))
	ROM_LOAD("ic68s", 0x06000000, 0x01000000, CRC(4a787a44) SHA1(4d8f348466187fb67ffff8605be151cea1f77ec6))
	ROM_LOAD("ic69s", 0x07000000, 0x01000000, CRC(c78e46c2) SHA1(b8224c68face23010414d13ebb4cc05a2a9dce8a))

	ROM_REGION(0x800, REGION_USER5, 0)
	ROM_LOAD("317-0408-com.ic15", 0, 0x800, CRC(f77c49dc) SHA1(e10173bbbd5930ed159cec9a7dba308e2a3f3c43))
ROM_END

ROM_START(kingyo)
	SEGASP_BIOS
	SEGASP_JP

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ic62", 0x00000000, 0x01000000, CRC(02f8ee37) SHA1(b3c3e28a25d73a5d465e3ac72a393dc8036fe4d4))
	ROM_LOAD("ic63", 0x01000000, 0x01000000, CRC(98b1738a) SHA1(f5e300e7179d9df0bd50055b0c7a780934b526ab))
	ROM_LOAD("ic64", 0x02000000, 0x01000000, CRC(27998de0) SHA1(12321f42472c96461e970287e3edf6a685577350))
	ROM_LOAD("ic65", 0x03000000, 0x01000000, CRC(548b3a81) SHA1(071f3373050b75931027f1ef3e1197acb9f069e4))

	ROM_REGION(0x800, REGION_USER5, 0)
	ROM_LOAD("317-5151-jpn.ic15", 0, 0x800, CRC(d29c911a) SHA1(5e256fd90e6ce039dd065dfc74d3aff999c46de0))
ROM_END

ROM_START(tetgiant)
	SEGASP_BIOS
	SEGASP_JP

	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASE)
	ROM_LOAD("ic62", 0x00000000, 0x4000000, CRC(31ba1938) SHA1(9b5a05193b3df13cd7617a38913e0b0fbd61da44))
	ROM_LOAD("ic63", 0x04000000, 0x4000000, CRC(cb946213) SHA1(6195e33c44a1e8eb464dfc3558dc1c9b4d910ef3))

	ROM_REGION(0x800, REGION_USER5, 0)
	ROM_LOAD("317-0604-com.ic15", 0, 0x800, CRC(a46dfd47) SHA1(9e24739ecaaf85ef3b862485064450db6c607189))
ROM_END

/* games installed in the flash memory from a CompactFlash card */
#define SEGASP_FLASH(name, hash) \
	ROM_REGION(0x8000000, REGION_USER2, ROMREGION_ERASEFF) \
	DISK_REGION(REGION_DISKS) \
	DISK_IMAGE_READONLY(name, 0, hash)

#define SEGASP_KEY(name, hash) \
	ROM_REGION(0x800, REGION_USER5, 0) \
	ROM_LOAD(name, 0, 0x800, hash)

ROM_START(dinokior)
	SEGASP_BIOS
	SEGASP_US
	SEGASP_FLASH("mda-c0021", SHA1(947c987fb93a32c5acf7839e0186de91b5a9facc))
	SEGASP_KEY("317-0408-com.ic15", CRC(f77c49dc) SHA1(e10173bbbd5930ed159cec9a7dba308e2a3f3c43))
ROM_END

ROM_START(dinoki25)
	SEGASP_BIOS
	SEGASP_EXP
	SEGASP_FLASH("mda-c0047", SHA1(0f97291d9c5dbe3e66a5220da05aebdfaa78b35d))
	SEGASP_KEY("317-0408-com.ic15", CRC(f77c49dc) SHA1(e10173bbbd5930ed159cec9a7dba308e2a3f3c43))

	/* management chip with no game run count left, not used */
	ROM_REGION(0x80, REGION_USER6, 0)
	ROM_LOAD("dino_type3.bin", 0, 0x80, CRC(1b6c9ea7) SHA1(2e56a1969c49c347f7facda187e5bf787c74328c))
ROM_END

ROM_START(dinokich)
	SEGASP_BIOS
	SEGASP_EXP
	SEGASP_FLASH("mda-c0081", SHA1(c9b8449666124f52b175a3d3d795bc0e7ea4d91e))
	SEGASP_KEY("317-0408-com.ic15", CRC(f77c49dc) SHA1(e10173bbbd5930ed159cec9a7dba308e2a3f3c43))
ROM_END

ROM_START(dinoki4)
	SEGASP_BIOS
	SEGASP_JP
	SEGASP_FLASH("mda-c0061", BAD_DUMP SHA1(d9e21aff3d33cc5d3d97decacf963cff23c60ff1))
	SEGASP_KEY("317-0408-com.ic15", CRC(f77c49dc) SHA1(e10173bbbd5930ed159cec9a7dba308e2a3f3c43))
ROM_END

ROM_START(huhimage)
	SEGASP_BIOS
	SEGASP_JP
	SEGASP_FLASH("tsb0-sega00001", SHA1(2e5703783e5200ef37845d3ca1f862c3541cc21d))
	SEGASP_KEY("317-0606-jpn.ic15", CRC(75638f59) SHA1(2bf8cb4547034f5c2a14e485c9a3f9fcfb7c609e))
ROM_END

ROM_START(kingyoch)
	SEGASP_BIOS
	SEGASP_EXP
	SEGASP_FLASH("kingyo", SHA1(f3685a0c6109b78f4812972b71bcec4ef9e9198f))
	SEGASP_KEY("317-5142-exp.ic15", CRC(73fa744f) SHA1(c26333909d7cbef4b5b4930cea30753ef27e5185))
ROM_END

ROM_START(tetgiano)
	SEGASP_BIOS
	SEGASP_JP
	SEGASP_FLASH("mda-c0076", SHA1(6987c888d2a3ada2d07f6396d47fdba507ca859d))
	SEGASP_KEY("317-0604-com.ic15", CRC(a46dfd47) SHA1(9e24739ecaaf85ef3b862485064450db6c607189))
ROM_END

/* the board id is the type and the number of the flash chips of the ROM board */
#define SEGASP_INIT(name, id, card, hopper) static DRIVER_INIT(name) { segasp_board_id = id; segasp_card = card; segasp_hopper = hopper; }

SEGASP_INIT(segasp, 0x5502, SEGASP_CARD_NONE, 0)
SEGASP_INIT(brickppl, 0x5508, SEGASP_CARD_NONE, 0)
SEGASP_INIT(dinoking, 0x5502, SEGASP_CARD_RFID_US, 0)
SEGASP_INIT(dinokior, 0x5502, SEGASP_CARD_RFID_US, 0)
SEGASP_INIT(dinoki25, 0x5508, SEGASP_CARD_RFID, 0)
SEGASP_INIT(dinokich, 0x5508, SEGASP_CARD_HIROCON, 0)
SEGASP_INIT(dinoki4, 0x5502, SEGASP_CARD_BARCODE, 0)
SEGASP_INIT(huhimage, 0x5508, SEGASP_CARD_NONE, 0)
SEGASP_INIT(kingyoch, 0x5508, SEGASP_CARD_NONE, 1)
SEGASP_INIT(kingyo, 0x5502, SEGASP_CARD_NONE, 1)
SEGASP_INIT(tetgiant, 0x5502, SEGASP_CARD_NONE, 0)

BIOSB(2004, segasp, 0, segasp, segasp, segasp, segasp, ROT0, "Sega", "System SP BIOS", GAME_NOT_WORKING | GAME_IMPERFECT_SOUND)
GAMEB(2009, brickppl, segasp, segasp, segasp, segasp, brickppl, ROT0, "Sega", "Brick People / Block PeePoo (Ver 1.002)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAMEB(2005, dinoking, segasp, segasp, segasp, dinoking, dinoking, ROT0, "Sega", "Dinosaur King (USA)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAMEB(2009, kingyo, segasp, segasp, segasp, kingyo, kingyo, ROT0, "Sega", "Yataimura Kingyosukui (1-player, Japan, Ver 1.005)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAMEB(2009, tetgiant, segasp, segasp, segasp, tetgiant, tetgiant, ROT0, "Sega", "Tetris Giant / Tetris Dekaris (Ver.2.000)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAMEB(2009, tetgiano, tetgiant, segasp, segasp, tetgiant, tetgiant, ROT0, "Sega", "Tetris Giant / Tetris Dekaris (MDA-C0076)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)

/* never tested, because the images of their CompactFlash cards were not available */
GAMEB(2006, dinokior, segasp, segasp, segasp, dinoking, dinokior, ROT0, "Sega", "Dinosaur King - Operation: Dinosaur Rescue (USA, Export) (MDA-C0021)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAMEB(2008, dinoki25, segasp, segasp, segasp, dinoking, dinoki25, ROT0, "Sega", "Dinosaur King - D-Team VS. the Alpha Fortress (Export, Ver 2.500) (MDA-C0047)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAMEB(2010, dinokich, dinoki25, segasp, segasp, dinoking, dinokich, ROT0, "Sega", "Konglongwang - D-Kids VS Alpha Yaosai (China, Ver 2.501) (MDA-C0081)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAMEB(2008, dinoki4, segasp, segasp, segasp, dinoking, dinoki4, ROT0, "Sega", "Kodai Ouja Kyouryuu King - Mezame yo! Arata-naru Chikara!! (Japan, Ver 4.000) (MDA-C0061)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAMEB(2019, huhimage, segasp, segasp, segasp, segasp, huhimage, ROT270, "Sega", "Heat Up Hockey Image (Ver.1.003R)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)
GAMEB(2009, kingyoch, kingyo, segasp, segasp, kingyo, kingyoch, ROT0, "Sega", "Yataimura Kingyosukui (4-player, China, Ver 1.000)", GAME_NOT_WORKING | GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND)

