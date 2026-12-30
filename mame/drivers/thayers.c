// license:BSD-3-Clause
// copyright-holders:Andrew Gardner
/*
 * RDI Video Systems' Thayer's Quest
 *
 * Keypad 0: Yes; keypad 1-8: Items, Drop Item, Give Score, Replay,
 * Combine Action, Save Game, Update, Hint; keypad decimal: No.
 * Number keys 1-4 select choices; Backspace clears, Enter confirms.
 */

#include "driver.h"
#include "cpu/cop400/cop400.h"
#include "machine/ldv1000.h"
#include "sound/custom.h"
#include "sound/ssi263.h"

static mame_timer* intrq_timer;
static UINT8 laserdisc_data, laserdisc_control;
static UINT8 rx_bit, keylatch, keydata, kbdata, kbclk;
static UINT8 cop_data_latch, cop_data_latch_enable, cop_l, cop_cmd_latch;
static UINT8 z80_int, periodic_int, timer_int, data_rdy_int, ssi_data_request;
static UINT8 digits[16];
static void check_interrupt(void);

static void intrq_tick(int param)
{
	periodic_int = 0;
	check_interrupt();
}

static void ssi_data_request_w(int state)
{
	ssi_data_request = state;
	check_interrupt();
}

static void check_interrupt(void)
{
	/* Each source stays asserted until its own acknowledgement arrives. */
	const int old_int = z80_int;
	z80_int = (!timer_int || !data_rdy_int || !ssi_data_request || !periodic_int);
	if (z80_int == old_int)
		return;

	cpunum_set_input_line(0, 0, z80_int ? ASSERT_LINE : CLEAR_LINE);
}

static WRITE8_HANDLER(periodic_int_ack_w)
{
	/* The board retriggers its 8.25 ms monostable when the Z80 acknowledges it. */
	periodic_int = 1;
	check_interrupt();

	timer_adjust(intrq_timer, TIME_IN_USEC(8250), 0, 0);
}

static READ8_HANDLER(irqstate_r)
{
	const UINT8 data = 0x40 | (data_rdy_int << 5) | (timer_int << 4) | 0x08 | (ssi_data_request << 2);

	return data;
}

static WRITE8_HANDLER(timer_int_ack_w)
{
	timer_int = 1;
	check_interrupt();
}

static WRITE8_HANDLER(data_rdy_int_ack_w)
{
	data_rdy_int = 1;
	check_interrupt();
}

static WRITE8_HANDLER(cop_d_w)
{
	if (!BIT(data, 0)) {
		timer_int = 0;
	}

	if (!BIT(data, 1)) {
		data_rdy_int = 0;
	}

	check_interrupt();
}

static READ8_HANDLER(cop_data_r)
{
	UINT8 data = cop_l;
	if (!cop_data_latch_enable) {
		data = cop_data_latch;
	}

	return data;
}

static WRITE8_HANDLER(cop_data_w)
{
	cop_data_latch = data;
}

static READ8_HANDLER(cop_l_r)
{
	UINT8 data = 0;
	if (!cop_data_latch_enable) {
		data = cop_data_latch;
	}

	return data;
}

static WRITE8_HANDLER(cop_l_w)
{
	cop_l = data;
}

static READ8_HANDLER(cop_g_r)
{
	const UINT8 data = cop_cmd_latch;

	return data;
}

static WRITE8_HANDLER(control_w)
{
	cop_cmd_latch = (data >> 5) & 0x07;
}

static WRITE8_HANDLER(cop_g_w)
{
	cop_data_latch_enable = BIT(data, 3);
}

static READ8_HANDLER(kbdata_r)
{
	const UINT8 data = kbdata;

	return data;
}

static WRITE8_HANDLER(kbclk_w)
{
	if (kbclk == data)
		return;

	kbclk = data;

	if (kbclk)
		return;

	/* The keyboard advances on SO falling edges and holds SI between edges. */
	rx_bit++;

	switch (rx_bit) {
	case 0 :
	case 1 :
	case 3 :
		kbdata = 1;
		break;

	case 2 :
	case 9 :
		kbdata = 0;
		break;

	case 10 :
		rx_bit = 0;
		kbdata = 1;

		keylatch++;

		if (keylatch == 10)
			keylatch = 0;

		keydata = readinputport(3 + keylatch);
		break;

	case 4 :
		kbdata = (keylatch == 9);
		break;

	default :
		kbdata = BIT(keydata, 3);
		keydata <<= 1;
		break;
	}
}

static WRITE8_HANDLER(control2_w)
{
}

static READ8_HANDLER(dsw_b_r)
{
	const UINT8 data = ((readinputport(2) & 0x30) | (ldv1000_status_strobe() << 6) | (ldv1000_ready() << 7)) | (readinputport(1) & 0x0f);

	return data;
}

static READ8_HANDLER(laserdisc_data_r)
{
	const UINT8 data = ldv1000_read();

	return data;
}

static WRITE8_HANDLER(laserdisc_data_w)
{
	laserdisc_data = data;
	if (BIT(laserdisc_control, 5)) {
		ldv1000_write(laserdisc_data);
	}
}

static WRITE8_HANDLER(laserdisc_control_w)
{
	const UINT8 diff = laserdisc_control ^ data;
	laserdisc_control = data;

	coin_counter_w(0, BIT(data, 4));

	if (BIT(diff, 5) && BIT(data, 5)) {
		ldv1000_write(laserdisc_data);
	}
}

static WRITE8_HANDLER(den_w)
{
	static const UINT8 LED_MAP[16] = { 0x3f, 0x06, 0x5b, 0x4f, 0x66, 0x6d, 0x7c, 0x07, 0x7f, 0x67, 0x77, 0x7c, 0x39, 0x5e, 0x79, 0x00 };
	digits[(offset << 3 & 8) | (data >> 4 & 7)] = LED_MAP[data & 0x0f];
}

static ADDRESS_MAP_START(thayers_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x7fff) AM_ROM
	AM_RANGE(0x8000, 0xbfff) AM_RAM
	AM_RANGE(0xc000, 0xdfff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(thayers_io, ADDRESS_SPACE_IO, 8)
	ADDRESS_MAP_FLAGS(AMEF_ABITS(8))
	AM_RANGE(0x00, 0x07) AM_READWRITE(ssi263_r, ssi263_w)
	AM_RANGE(0x20, 0x20) AM_WRITE(control_w)
	AM_RANGE(0x40, 0x40) AM_READWRITE(irqstate_r, control2_w)
	AM_RANGE(0x80, 0x80) AM_READWRITE(cop_data_r, cop_data_w)
	AM_RANGE(0xa0, 0xa0) AM_WRITE(timer_int_ack_w)
	AM_RANGE(0xc0, 0xc0) AM_WRITE(data_rdy_int_ack_w)
	AM_RANGE(0xf0, 0xf0) AM_READ(laserdisc_data_r)
	AM_RANGE(0xf1, 0xf1) AM_READ(dsw_b_r)
	AM_RANGE(0xf2, 0xf2) AM_READ(input_port_0_r)
	AM_RANGE(0xf3, 0xf3) AM_WRITE(periodic_int_ack_w)
	AM_RANGE(0xf4, 0xf4) AM_WRITE(laserdisc_data_w)
	AM_RANGE(0xf5, 0xf5) AM_WRITE(laserdisc_control_w)
	AM_RANGE(0xf6, 0xf7) AM_WRITE(den_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(cop_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x000, 0x3ff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(cop_io, ADDRESS_SPACE_IO, 8)
	AM_RANGE(COP400_PORT_L, COP400_PORT_L) AM_READWRITE(cop_l_r, cop_l_w)
	AM_RANGE(COP400_PORT_G, COP400_PORT_G) AM_READWRITE(cop_g_r, cop_g_w)
	AM_RANGE(COP400_PORT_D, COP400_PORT_D) AM_WRITE(cop_d_w)
	AM_RANGE(COP400_PORT_SK, COP400_PORT_SK) AM_WRITENOP
	AM_RANGE(COP400_PORT_SIO, COP400_PORT_SIO) AM_READWRITE(kbdata_r, kbclk_w)
ADDRESS_MAP_END

void ldv1000_machine_state_save_register(void);

static MACHINE_START(thayers)
{
	intrq_timer = timer_alloc(intrq_tick);

	state_save_register_global(laserdisc_data);
	state_save_register_global(laserdisc_control);
	state_save_register_global(rx_bit);
	state_save_register_global(keylatch);
	state_save_register_global(keydata);
	state_save_register_global(kbdata);
	state_save_register_global(kbclk);
	state_save_register_global(cop_data_latch);
	state_save_register_global(cop_data_latch_enable);
	state_save_register_global(cop_l);
	state_save_register_global(cop_cmd_latch);
	state_save_register_global(z80_int);
	state_save_register_global(periodic_int);
	state_save_register_global(timer_int);
	state_save_register_global(data_rdy_int);
	state_save_register_global(ssi_data_request);
	state_save_register_global_array(digits);

	ldv1000_machine_state_save_register();

	return ldv1000_init();
}

static MACHINE_RESET(thayers)
{
	timer_adjust(intrq_timer, TIME_NEVER, 0, 0);
	laserdisc_data = laserdisc_control = 0;
	rx_bit = keylatch = kbclk = 0;
	keydata = readinputport(3);
	kbdata = 1;
	cop_data_latch = cop_data_latch_enable = cop_l = cop_cmd_latch = 0;
	z80_int = periodic_int = 0;
	timer_int = data_rdy_int = ssi_data_request = 1;
	memset(digits, 0, sizeof(digits));
	ldv1000_reset();
	ssi263_reset();
	check_interrupt();
}

static INTERRUPT_GEN(thayers_field)
{
	ldv1000_field();
}
static VIDEO_UPDATE(thayers)
{
	static const rectangle panel = { 0, 703, 0, 43 };
	static const UINT8 segments[7][4] =
	{
		{ 3, 0, 14, 3 }, { 17, 3, 3, 11 }, { 17, 17, 3, 11 },
		{ 3, 28, 14, 3 }, { 0, 17, 3, 11 }, { 0, 3, 3, 11 },
		{ 3, 14, 14, 3 }
	};
	static const UINT8 time_label[4][7] =
	{
		{ 31, 4, 4, 4, 4, 4, 4 }, { 31, 4, 4, 4, 4, 4, 31 },
		{ 17, 27, 21, 21, 17, 17, 17 }, { 31, 16, 16, 30, 16, 16, 31 }
	};
	int digit, segment, letter, x, y;

	ldv1000_video(bitmap, cliprect);
	/* The cabinet timer is outside the disc's picture, in the top border. */
	fillbitmap(bitmap, 0, &panel);
	for (digit = 0; digit < 2; ++digit)
		for (segment = 0; segment < 7; ++segment)
			plot_box(bitmap, 310 + digit * 26 + segments[segment][0], 5 + segments[segment][1],
				segments[segment][2], segments[segment][3],
				BIT(digits[14 + digit], segment) ? MAKE_RGB(255, 76, 0) : MAKE_RGB(32, 10, 0));
	for (letter = 0; letter < 4; ++letter)
		for (y = 0; y < 7; ++y)
			for (x = 0; x < 5; ++x)
				if (BIT(time_label[letter][y], 4 - x))
					plot_box(bitmap, 374 + letter * 12 + x * 2, 14 + y * 2, 2, 2, MAKE_RGB(255, 222, 102));
}
static struct ssi263_interface speech = { ssi_data_request_w };
static const struct CustomSound_interface thayers_speech_sound = { ssi263_start, 0, 0, &speech };

static MACHINE_DRIVER_START(thayers)
	MDRV_CPU_ADD(Z80, 4000000)
	MDRV_CPU_PROGRAM_MAP(thayers_map, 0)
	MDRV_CPU_IO_MAP(thayers_io, 0)
	MDRV_CPU_VBLANK_INT(thayers_field, 1)
	/* The COP421 divides its 2 MHz input by 32 before executing instructions. */
	MDRV_CPU_ADD(COP420, 2000000 / 32)
	MDRV_CPU_PROGRAM_MAP(cop_map, 0)
	MDRV_CPU_IO_MAP(cop_io, 0)
	MDRV_INTERLEAVE(5)
	MDRV_MACHINE_START(thayers)
	MDRV_MACHINE_RESET(thayers)
	MDRV_FRAMES_PER_SECOND(60000.0 / 1001)
	MDRV_VBLANK_DURATION(0)
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(720, 524)
	MDRV_VISIBLE_AREA(0, 703, 0, 523)
	MDRV_ASPECT_RATIO(4 * 480, 3 * 524)
	MDRV_VIDEO_UPDATE(thayers)
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(ldv1000_sound)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
	MDRV_SOUND_ADD(CUSTOM, 860000)
	MDRV_SOUND_CONFIG(thayers_speech_sound)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 1.0)
MACHINE_DRIVER_END

static INPUT_PORTS_START(thayers)
	PORT_START_TAG("DSWA")
	PORT_DIPNAME(0x07, 0x07, "Time Per Coin") PORT_DIPLOCATION("A:3,2,1")
	PORT_DIPSETTING(0x07, "110 Seconds")
	PORT_DIPSETTING(0x06, "95 Seconds")
	PORT_DIPSETTING(0x05, "80 Seconds")
	PORT_DIPSETTING(0x04, "70 Seconds")
	PORT_DIPSETTING(0x03, "60 Seconds")
	PORT_DIPSETTING(0x02, "45 Seconds")
	PORT_DIPSETTING(0x01, "30 Seconds")
	PORT_DIPSETTING(0x00, DEF_STR(Free_Play))
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Coinage)) PORT_DIPLOCATION("A:4")
	PORT_DIPSETTING(0x00, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x08, DEF_STR(1C_1C))
	PORT_DIPNAME(0x10, 0x10, DEF_STR(Lives)) PORT_DIPLOCATION("A:5")
	PORT_DIPSETTING(0x10, "3")
	PORT_DIPSETTING(0x00, "5")
	PORT_DIPNAME(0x20, 0x20, DEF_STR(Demo_Sounds)) PORT_DIPLOCATION("A:6")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x20, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "Attract Mode Audio") PORT_DIPLOCATION("A:7")
	PORT_DIPSETTING(0x40, "Always Playing")
	PORT_DIPSETTING(0x00, "One Out of 8 Times")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("DSWB")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Service_Mode))
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_DIPNAME(0x18, 0x18, "LD Player") PORT_DIPLOCATION("B:5,4")
	PORT_DIPSETTING(0x18, "LDV-1000")

	PORT_BIT(0xe0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("COIN")
	PORT_BIT(0x0f, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0xc0, IP_ACTIVE_HIGH, IPT_SPECIAL)

	PORT_START_TAG("ROW.0")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Yes") PORT_CODE(KEYCODE_0_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Q") PORT_CODE(KEYCODE_Q)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("1 / Clear") PORT_CODE(KEYCODE_1) PORT_CODE(KEYCODE_DEL) PORT_CODE(KEYCODE_BACKSPACE)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("2") PORT_CODE(KEYCODE_2)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.1")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Items") PORT_CODE(KEYCODE_1_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("W / Amulet") PORT_CODE(KEYCODE_W)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("A") PORT_CODE(KEYCODE_A)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Z / Spell of Release") PORT_CODE(KEYCODE_Z)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.2")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Drop Item") PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("E / Black Mace") PORT_CODE(KEYCODE_E)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("S / Dagger") PORT_CODE(KEYCODE_S)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("X / Scepter") PORT_CODE(KEYCODE_X)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.3")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Give Score") PORT_CODE(KEYCODE_3_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("R / Blood Sword") PORT_CODE(KEYCODE_R)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("D / Great Circlet") PORT_CODE(KEYCODE_D)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("C / Spell of Seeing") PORT_CODE(KEYCODE_C)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.4")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Replay") PORT_CODE(KEYCODE_4_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("T / Chalice") PORT_CODE(KEYCODE_T)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("F / Hunting Horn") PORT_CODE(KEYCODE_F)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("V / Shield") PORT_CODE(KEYCODE_V)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.5")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Combine Action") PORT_CODE(KEYCODE_5_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Y / Coins") PORT_CODE(KEYCODE_Y)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("G / Long Bow") PORT_CODE(KEYCODE_G)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("B / Silver Wheat") PORT_CODE(KEYCODE_B)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.6")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Save Game") PORT_CODE(KEYCODE_6_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("U / Cold Fire") PORT_CODE(KEYCODE_U)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("H / Medallion") PORT_CODE(KEYCODE_H)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("N / Staff") PORT_CODE(KEYCODE_N)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.7")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Update") PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("I / Crown") PORT_CODE(KEYCODE_I)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("J / Onyx Seal") PORT_CODE(KEYCODE_J)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("M / Spell of Understanding") PORT_CODE(KEYCODE_M)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.8")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("Hint") PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("O / Crystal") PORT_CODE(KEYCODE_O)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("K / Orb of Quoid") PORT_CODE(KEYCODE_K)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("4 / Space") PORT_CODE(KEYCODE_4) PORT_CODE(KEYCODE_SPACE)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("ROW.9")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("No") PORT_CODE(KEYCODE_DEL_PAD)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("P") PORT_CODE(KEYCODE_P)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("L") PORT_CODE(KEYCODE_L)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_OTHER) PORT_NAME("3 / Enter") PORT_CODE(KEYCODE_3) PORT_CODE(KEYCODE_ENTER) PORT_CODE(KEYCODE_ENTER_PAD)
	PORT_BIT(0xf0, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

ROM_START(thayers)
	ROM_REGION(0xe000, REGION_CPU1, 0)
	ROM_LOAD("tq_u33.bin", 0x0000, 0x8000, CRC(82df5d89) SHA1(58dfd62bf8c5a55d1eba397d2c284e99a4685a3f))
	ROM_LOAD("tq_u1.bin", 0xc000, 0x2000, CRC(e8e7f566) SHA1(df7b83ef465c65446c8418bc6007447693b75021))

	ROM_REGION(0x400, REGION_CPU2, 0)
	ROM_LOAD("tq_cop.bin", 0x000, 0x400, CRC(6748e6b3) SHA1(5d7d1ecb57c1501ef6a2d9691eecc9970586606b))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("thayers", 0, SHA1(cfc517b1cc6f756ef76ae18e84092435b9af0511))
ROM_END

ROM_START(thayersa)
	ROM_REGION(0xe000, REGION_CPU1, 0)
	ROM_LOAD("tq_u33.bin", 0x0000, 0x8000, CRC(82df5d89) SHA1(58dfd62bf8c5a55d1eba397d2c284e99a4685a3f))
	ROM_LOAD("tq_u1.bin", 0xc000, 0x2000, CRC(33817e25) SHA1(f9750da863dd57fe2f5b6e8fce9c6695dc5c9adc))

	ROM_REGION(0x400, REGION_CPU2, 0)
	ROM_LOAD("tq_cop.bin", 0x000, 0x400, CRC(6748e6b3) SHA1(5d7d1ecb57c1501ef6a2d9691eecc9970586606b))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("thayers", 0, SHA1(cfc517b1cc6f756ef76ae18e84092435b9af0511))
ROM_END

GAME(1984, thayers, 0, thayers, thayers, 0, ROT0, "RDI Video Systems", "Thayer's Quest (set 1)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1984, thayersa, thayers, thayers, thayers, 0, ROT0, "RDI Video Systems", "Thayer's Quest (set 2)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)

