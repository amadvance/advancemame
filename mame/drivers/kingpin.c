// license:BSD-3-Clause
// copyright-holders:Andrew Gardner

/*
 * ACL Manufacturing 1983 hardware (a division of American Communication Laboratories)
 * Driver by Andrew Gardner
 *
 * 2 x Sharp Z80
 * 2 x NEC 8255
 * 2 x OKI MSM5126-25RS (2Kx8 RAM), 3.6V battery connected to main RAM
 * TI TMS9928ANL
 * GI AY-3-8912
 * DSW bank at S1
 * 3.579545MHz XTAL for CPU/sound, 10.7386MHz XTAL for video
 *
 * Games: Kingpin, Maxi-Dealer, The Dealer (bad dump).
 *
 * Boot with switches 1, 4, 5 and 7 on to enter setup.
 */

#include "driver.h"
#include "machine/8255ppi.h"
#include "sound/ay8910.h"
#include "vidhrdw/tms9928a.h"

static void *hopper_timer;
static UINT8 hopper_motor, hopper_sensor;

static void hopper_tick(int param)
{
	hopper_sensor ^= 1;
	if (hopper_motor)
		timer_adjust(hopper_timer, TIME_IN_MSEC(100), 0, 0);
}

static READ8_HANDLER( controls_r )
{
	return (readinputport(1) & ~0x04) | (hopper_sensor << 2);
}

static WRITE8_HANDLER( output1_w )
{
	int i;
	for (i = 0; i < 8; i++)
		set_led_status(i, (data >> i) & 1);
}

static WRITE8_HANDLER( output2_w )
{
	int i;
	int motor = (data >> 2) & 1;

	for (i = 0; i < 8; i++)
		set_led_status(8 + i, (data >> i) & 1);

	if (motor && !hopper_motor)
	{
		hopper_sensor = 0;
		timer_adjust(hopper_timer, TIME_IN_MSEC(100), 0, 0);
	}
	else if (!motor && hopper_motor && !hopper_sensor)
		timer_adjust(hopper_timer, TIME_NEVER, 0, 0);
	/* Finish an active sensor pulse after stopping, so payout sees its trailing edge. */
	hopper_motor = motor;
}

static WRITE8_HANDLER( sound_nmi_w )
{
	soundlatch_w(0, data);
	cpunum_set_input_line(1, INPUT_LINE_NMI, PULSE_LINE);
}

static ADDRESS_MAP_START( kingpin_program_map, ADDRESS_SPACE_PROGRAM, 8 )
	ADDRESS_MAP_FLAGS( AMEF_UNMAP(1) )
	AM_RANGE(0x0000, 0xdfff) AM_ROM
	AM_RANGE(0xf000, 0xf7ff) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
ADDRESS_MAP_END

static ADDRESS_MAP_START( dealracl_program_map, ADDRESS_SPACE_PROGRAM, 8 )
	ADDRESS_MAP_FLAGS( AMEF_UNMAP(1) )
	AM_RANGE(0x0000, 0x4fff) AM_ROM
	AM_RANGE(0xc000, 0xc7ff) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
ADDRESS_MAP_END

static ADDRESS_MAP_START( kingpin_io_map, ADDRESS_SPACE_IO, 8 )
	ADDRESS_MAP_FLAGS( AMEF_ABITS(8) | AMEF_UNMAP(1) )
	AM_RANGE(0x00, 0x03) AM_READWRITE(ppi8255_0_r, ppi8255_0_w)
	AM_RANGE(0x10, 0x13) AM_READWRITE(ppi8255_1_r, ppi8255_1_w)
	AM_RANGE(0x20, 0x20) AM_READWRITE(TMS9928A_vram_r, TMS9928A_vram_w)
	AM_RANGE(0x21, 0x21) AM_READWRITE(TMS9928A_register_r, TMS9928A_register_w)
	AM_RANGE(0x30, 0x30) AM_WRITE(output1_w)
	AM_RANGE(0x40, 0x40) AM_WRITE(output2_w)
	AM_RANGE(0x60, 0x60) AM_WRITE(sound_nmi_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START( kingpin_sound_map, ADDRESS_SPACE_PROGRAM, 8 )
	ADDRESS_MAP_FLAGS( AMEF_UNMAP(1) )
	AM_RANGE(0x0000, 0x1fff) AM_ROM
	AM_RANGE(0x8000, 0x8000) AM_WRITE(AY8910_control_port_0_w)
	AM_RANGE(0x8001, 0x8001) AM_WRITE(AY8910_write_port_0_w)
	AM_RANGE(0x8800, 0x8fff) AM_RAM
	AM_RANGE(0x9000, 0x9000) AM_READ(soundlatch_r)
ADDRESS_MAP_END

INPUT_PORTS_START( kingpin )
	PORT_START
	PORT_BIT ( 0x01, IP_ACTIVE_LOW, IPT_BUTTON1 )    PORT_NAME("Choice 1")
	PORT_BIT ( 0x02, IP_ACTIVE_LOW, IPT_BUTTON2 )    PORT_NAME("Choice 2")
	PORT_BIT ( 0x04, IP_ACTIVE_LOW, IPT_BUTTON3 )    PORT_NAME("Choice 3")
	PORT_BIT ( 0x08, IP_ACTIVE_LOW, IPT_BUTTON4 )    PORT_NAME("Choice 4")
	PORT_BIT ( 0x10, IP_ACTIVE_LOW, IPT_BUTTON5 )    PORT_NAME("Choice 5")
	PORT_BIT ( 0x20, IP_ACTIVE_LOW, IPT_BUTTON6 )    PORT_NAME("Even")
	PORT_BIT ( 0x40, IP_ACTIVE_LOW, IPT_START1 )     PORT_NAME("Start / Bowl")
	PORT_BIT ( 0x80, IP_ACTIVE_LOW, IPT_START2 )     PORT_NAME("Credits / Kingpin")

	PORT_START
	PORT_BIT ( 0x01, IP_ACTIVE_LOW, IPT_BUTTON7 )    PORT_NAME("Quit")
	PORT_BIT ( 0x02, IP_ACTIVE_LOW, IPT_BUTTON8 )    PORT_NAME("Odd")
	PORT_BIT ( 0x04, IP_ACTIVE_HIGH, IPT_SPECIAL )
	PORT_BIT ( 0x08, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT ( 0x10, IP_ACTIVE_LOW, IPT_COIN2 )
	PORT_BIT ( 0x20, IP_ACTIVE_LOW, IPT_SERVICE ) PORT_NAME("Service Mode") PORT_CODE(KEYCODE_F2)
	PORT_BIT ( 0x40, IP_ACTIVE_LOW, IPT_OTHER ) PORT_NAME("Payout") PORT_CODE(KEYCODE_Q)
	PORT_BIT ( 0x80, IP_ACTIVE_LOW, IPT_SERVICE1 )

	PORT_START
	PORT_DIPNAME( 0x01, 0x01, "Setup (1 of 4)" )
	PORT_DIPSETTING(    0x01, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x02, 0x02, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x02, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x04, 0x04, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x04, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x08, 0x08, "Setup (2 of 4)" )
	PORT_DIPSETTING(    0x08, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x10, 0x10, "Setup (3 of 4)" )
	PORT_DIPSETTING(    0x10, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x20, 0x20, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x20, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x40, 0x40, "Setup (4 of 4)" )
	PORT_DIPSETTING(    0x40, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
	PORT_DIPNAME( 0x80, 0x80, DEF_STR( Unknown ) )
	PORT_DIPSETTING(    0x80, DEF_STR( Off ) )
	PORT_DIPSETTING(    0x00, DEF_STR( On ) )
INPUT_PORTS_END

static const ppi8255_interface ppi_interface =
{
	2,
	{ 0, input_port_0_r },
	{ input_port_2_r, controls_r },
	{ 0, 0 },
	{ 0, 0 },
	{ 0, 0 },
	{ 0, 0 }
};

static void vdp_irq(int state)
{
	/* The VDP holds IRQ until the CPU reads its status register. */
	cpunum_set_input_line(0, 0, state ? ASSERT_LINE : CLEAR_LINE);
}

static const TMS9928a_interface vdp_interface = { TMS99x8A, 0x4000, vdp_irq };

static INTERRUPT_GEN( video_interrupt )
{
	TMS9928A_interrupt();
}

static NVRAM_HANDLER( kingpin )
{
	if (read_or_write)
		mame_fwrite(file, generic_nvram, generic_nvram_size);
	else if (file)
		mame_fread(file, generic_nvram, generic_nvram_size);
	else
	{
		/* Factory settings include a checksum and must be loaded before the first boot. */
		memcpy(generic_nvram, memory_region(REGION_USER1), generic_nvram_size);
	}
}

static MACHINE_START( kingpin )
{
	ppi8255_init(&ppi_interface);
	hopper_timer = timer_alloc(hopper_tick);
	state_save_register_global(hopper_motor);
	state_save_register_global(hopper_sensor);
	state_save_register_func_postload(TMS9928A_post_load);
	return 0;
}

static MACHINE_RESET( kingpin )
{
	int i;

	ppi8255_0_w(3, 0x9b);
	ppi8255_1_w(3, 0x9b);
	TMS9928A_reset();
	cpunum_set_input_line(0, 0, CLEAR_LINE);
	hopper_motor = hopper_sensor = 0;
	timer_adjust(hopper_timer, TIME_NEVER, 0, 0);
	for (i = 0; i < 16; i++)
		set_led_status(i, 0);
}

static MACHINE_DRIVER_START( kingpin )
	MDRV_CPU_ADD_TAG("main", Z80, 3579545)
	MDRV_CPU_PROGRAM_MAP(kingpin_program_map, 0)
	MDRV_CPU_IO_MAP(kingpin_io_map, 0)
	MDRV_CPU_VBLANK_INT(video_interrupt, 1)

	MDRV_CPU_ADD(Z80, 3579545)
	MDRV_CPU_PROGRAM_MAP(kingpin_sound_map, 0)
	MDRV_CPU_PERIODIC_INT(irq0_line_hold, TIME_IN_HZ(1000))

	MDRV_MACHINE_START(kingpin)
	MDRV_MACHINE_RESET(kingpin)
	MDRV_NVRAM_HANDLER(kingpin)

	MDRV_FRAMES_PER_SECOND(10738635.0 / 2 / 342 / 262)
	MDRV_VBLANK_DURATION(4458)
	MDRV_TMS9928A(&vdp_interface)

	MDRV_SPEAKER_STANDARD_MONO("mono")
	MDRV_SOUND_ADD(AY8910, 3579545)
	/* Leave headroom when all three PSG channels sound together. */
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.25)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( dealracl )
	MDRV_IMPORT_FROM(kingpin)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(dealracl_program_map, 0)
MACHINE_DRIVER_END

ROM_START( kingpin )
	ROM_REGION( 0x10000, REGION_CPU1, 0 )
	ROM_LOAD( "1.u12", 0x0000, 0x2000, CRC(5ba9aca3) SHA1(480bfcf4d6223c00f50ff9ef9dc3b5a7a8a2982c) )
	ROM_LOAD( "2.u13", 0x2000, 0x2000, CRC(aedb5cc6) SHA1(7800d8d757180089d5ff4de0386bbb264b9f65e0) )
	ROM_LOAD( "3.u14", 0x4000, 0x2000, CRC(27849017) SHA1(60dd3d0448b5ee96df207c57644569dab630e3e6) )
	ROM_LOAD( "4.u15", 0x6000, 0x2000, CRC(1a483d5c) SHA1(b0775f70be7fff334fd7991d8852127739373b3b) )
	ROM_LOAD( "5.u16", 0x8000, 0x2000, CRC(70a52bcd) SHA1(9c72e501777d4d36933242276a5b0c4a01bc5543) )

	ROM_REGION( 0x10000, REGION_CPU2, 0 )
	ROM_LOAD( "7.u22", 0x0000, 0x2000, CRC(077f533d) SHA1(74d0115b2cef5c35294ecb29771689b40ad1c25a) )

	ROM_REGION( 0x0800, REGION_USER1, 0 )
	ROM_LOAD( "nvram.u19", 0x0000, 0x0800, CRC(391453cf) SHA1(22f2df50e1c87d3d04f44c9b88a4f7ccfb893d5f) )

	ROM_REGION( 0x40, REGION_PROMS, 0 )
	ROM_LOAD( "n82s123n.u29", 0x00, 0x20, CRC(ce8b1a6f) SHA1(9b8f564efa4efea867884970f4a5850d598bc7a7) )
	ROM_LOAD( "n82s123n.u43", 0x20, 0x20, CRC(55569a2a) SHA1(5b0482546161c9d14a7d2c719d40774539cb41ca) )
ROM_END

ROM_START( maxideal )
	ROM_REGION( 0x10000, REGION_CPU1, 0 )
	ROM_LOAD( "mdc0.u12", 0x0000, 0x2000, CRC(0a73dd98) SHA1(ef3e20ecae646c2eda7364f566f3841747f982a5) )
	ROM_LOAD( "mdc1.u13", 0x2000, 0x2000, CRC(18c2550c) SHA1(1466f7d9601c336b4c802821bd2ba0091c9ff143) )
	ROM_LOAD( "mdc2.u14", 0x4000, 0x2000, CRC(ae2dd544) SHA1(c1380be538e4e952fad30a1725b23eb7358889dd) )
	ROM_LOAD( "mdc3.u15", 0x6000, 0x2000, CRC(f9e178e5) SHA1(66a8dbe5dbe595c9a3e083fc8cb89aa66d5cdabc) )
	ROM_LOAD( "mdc4.u16", 0x8000, 0x2000, CRC(a6b364b8) SHA1(a5d782f2e89ec8770407b247306a69cdd90a1214) )
	ROM_LOAD( "mdc5.u17", 0xa000, 0x2000, CRC(1df82ad1) SHA1(03efe6fb5362a7488e325f1f7e35376e6b7455b2) )
	ROM_LOAD( "mdc6.u18", 0xc000, 0x2000, CRC(c59f8f92) SHA1(d95e38bec50f0e6522e4d75a50702e09aced3d1c) )

	ROM_REGION( 0x10000, REGION_CPU2, 0 )
	ROM_LOAD( "7.u22", 0x0000, 0x2000, CRC(077f533d) SHA1(74d0115b2cef5c35294ecb29771689b40ad1c25a) )

	ROM_REGION( 0x0800, REGION_USER1, 0 )
	ROM_LOAD( "nvram.u19", 0x0000, 0x0800, CRC(d11c75bd) SHA1(80cd63fdbc8f02800aaabc43f869562b88203274) )

	ROM_REGION( 0x40, REGION_PROMS, 0 )
	ROM_LOAD( "n82s123n.u29", 0x00, 0x20, CRC(ce8b1a6f) SHA1(9b8f564efa4efea867884970f4a5850d598bc7a7) )
	ROM_LOAD( "n82s123n.u43", 0x20, 0x20, CRC(55569a2a) SHA1(5b0482546161c9d14a7d2c719d40774539cb41ca) )
ROM_END

ROM_START( dealracl )
	ROM_REGION( 0x10000, REGION_CPU1, 0 )
	ROM_LOAD( "1",   0x0000, 0x0800, CRC(6191abc7) SHA1(2decc88be89f081043c7a2604d7b17dc6b72f49a) )
	ROM_LOAD( "10",  0x0800, 0x0800, CRC(10b9bafd) SHA1(efda9245d9bba7cc7c97d411757b7a0a87e65e12) )
	ROM_LOAD( "11a", 0x1000, 0x0800, BAD_DUMP CRC(3f5d55b5) SHA1(5c2e7d11fb26aaf4759751e9c00003f070df648b) )
	ROM_FILL(0x12CD, 1 , 0x16)
	ROM_LOAD( "8",   0x1800, 0x0800, CRC(9f1621f8) SHA1(164e117479edfe478942054378e78125f40fe4f7) )
	ROM_LOAD( "7",   0x2000, 0x0800, CRC(8c491dd0) SHA1(9e77d50198e93d243d5a06893d3a29fc43f21b7d) )
	ROM_LOAD( "13",  0x2800, 0x0800, CRC(626fea42) SHA1(ed7727231b4bcb63928efb105ede9f42aee4c2df) )
	ROM_LOAD( "6",   0x3000, 0x0800, CRC(72dedb38) SHA1(d1e12b3d8b1c2170100802e6071df59fc72a211f) )
	ROM_LOAD( "2",   0x3800, 0x0800, CRC(f21652fb) SHA1(2f5d6bccc570425440d6ca4712ce0d8814bdada5) )
	ROM_LOAD( "12",  0x4000, 0x0800, CRC(4534cb68) SHA1(235aa0864762da86c30d6f6d64acb593873a8a12) )

	ROM_REGION( 0x10000, REGION_CPU2, 0 )
	ROM_LOAD( "5",   0x0000, 0x0800, CRC(0d77ffb4) SHA1(519a1c9efdbafa545640c9a124d81bbfa6fc0791) )
	ROM_LOAD( "9",   0x0800, 0x0800, CRC(3771b8ae) SHA1(3cc0c16219260c47390df43049665a9159c5c872) )
	ROM_LOAD( "4",   0x1000, 0x0800, CRC(cea5c377) SHA1(55cb9d45ae315a50dbab2b7082c942b6fb65017a) )
	ROM_LOAD( "3",   0x1800, 0x0800, CRC(bc1722d6) SHA1(1c00bc789b71669f591bec0fcaebe099a0ae00f1) )

	ROM_REGION( 0x0800, REGION_USER1, ROMREGION_ERASE00 )

	ROM_REGION( 0x40, REGION_PROMS, 0 )
	ROM_LOAD( "n82s123n.u29", 0x00, 0x20, NO_DUMP )
	ROM_LOAD( "n82s123n.u43", 0x20, 0x20, NO_DUMP )

	ROM_REGION( 0x800, REGION_USER2, 0 )
	ROM_LOAD( "11",  0x0000, 0x0800, BAD_DUMP CRC(91a12c65) SHA1(d6c24888937c01ebbc96e28cdd9bee83ad01a1cd) )
ROM_END


GAME( 1983, kingpin,  0, kingpin,  kingpin, 0, ROT0, "ACL Manufacturing", "Kingpin",          GAME_SUPPORTS_SAVE )
GAME( 1983, maxideal, 0, kingpin,  kingpin, 0, ROT0, "ACL Manufacturing", "Maxi-Dealer",      GAME_SUPPORTS_SAVE )
GAME( 1981, dealracl, 0, dealracl, kingpin, 0, ROT0, "ACL Manufacturing", "The Dealer (ACL)", GAME_NOT_WORKING | GAME_SUPPORTS_SAVE )
