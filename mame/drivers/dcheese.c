// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * HAR MadMax hardware
 *
 * Games supported:
 *     * Double Cheese
 *     * Lotto Fun 2
 *     * Fred Flintstones' Memory Match
 *
 * Known bugs:
 *     * Test/tilt buttons seem to be swapped compared to test mode
 *     * Don't know what the opto switches do
 *
 * [fredmem]
 * * Controls are set up as a 3 x 3 matrix of buttons that match the 9
 *   positions on the screen.
 */

#include "driver.h"
#include "machine/eeprom.h"
#include "machine/ticket.h"
#include "sound/bsmt2000.h"
#include "dcheese.h"

#define MAIN_OSC 14318180
#define SOUND_OSC 24000000

static UINT8 irq_state[5];
static UINT8 soundlatch_full;
static UINT8 bsmt_latch;

static void update_irq_state(void)
{
	int i;

	/* loop from high priority to low; if we find a live IRQ, assert it */
	for (i = 4; i >= 0; i--)
		if (irq_state[i]) {
			cpunum_set_input_line(0, i, ASSERT_LINE);
			return;
		}

	/* otherwise, clear them all */
	cpunum_set_input_line(0, 7, CLEAR_LINE);
}

static int irq_callback(int which)
{
	/* auto-ack the IRQ */
	irq_state[which] = 0;
	update_irq_state();

	/* vector is 0x40 + index */
	return 0x40 + which;
}

void dcheese_signal_irq(int which)
{
	irq_state[which] = 1;
	update_irq_state();
}

static INTERRUPT_GEN(dcheese_vblank)
{
	logerror("---- VBLANK ----\n");
	dcheese_signal_irq(4);
}

static MACHINE_START(dcheese)
{
	cpunum_set_irq_callback(0, irq_callback);

	state_save_register_global_array(irq_state);
	state_save_register_global(soundlatch_full);
	state_save_register_global(bsmt_latch);

	return 0;
}

static READ16_HANDLER(port_0_r)
{
	return (readinputport(0) & 0xff7f) | (EEPROM_read_bit() << 7);
}

static READ16_HANDLER(port_2_r)
{
	return (readinputport(2) & 0xff1f) | (!soundlatch_full << 7) | (ticket_dispenser_r(0) >> 2);
}

static WRITE16_HANDLER(eeprom_control_w)
{
	/* toggles bit $0100 very frequently while waiting for things */
	/* bits $0080-$0010 are probably lamps */
	if (ACCESSING_LSB) {
		EEPROM_set_cs_line(~data & 8);
		EEPROM_write_bit(data & 2);
		EEPROM_set_clock_line(data & 4);
		ticket_dispenser_w(0, (data & 1) << 7);
	}
}

static WRITE16_HANDLER(sound_command_w)
{
	if (ACCESSING_LSB) {
		/* write the latch and set the IRQ */
		soundlatch_full = 1;
		cpunum_set_input_line(1, 0, ASSERT_LINE);
		soundlatch_w(0, data & 0xff);
	}
}

static READ8_HANDLER(sound_command_r)
{
	/* read the latch and clear the IRQ */
	soundlatch_full = 0;
	cpunum_set_input_line(1, 0, CLEAR_LINE);
	return soundlatch_r(0);
}

static READ8_HANDLER(sound_status_r)
{
	/* seems to be ready signal on BSMT or latching hardware */
	return 0x80;
}

static WRITE8_HANDLER(sound_control_w)
{
	/* bit 0x20 = LED */
	if (data != 0x40 && data != 0x60)
		logerror("%04X:sound_control_w = %02X\n", activecpu_get_pc(), data);
}

static WRITE8_HANDLER(bsmt_data_w)
{
	/* writes come in pairs; even bytes latch, odd bytes write */
	if (offset % 2 == 0)
		bsmt_latch = data;
	else
		BSMT2000_data_0_w(offset / 2, (bsmt_latch << 8) | data, 0);
}

static ADDRESS_MAP_START(main_cpu_map, ADDRESS_SPACE_PROGRAM, 16)
	ADDRESS_MAP_FLAGS(AMEF_UNMAP(1))
	AM_RANGE(0x000000, 0x03ffff) AM_ROM
	AM_RANGE(0x100000, 0x10ffff) AM_RAM
	AM_RANGE(0x200000, 0x200001) AM_READWRITE(port_0_r, watchdog_reset16_w)
	AM_RANGE(0x220000, 0x220001) AM_READWRITE(input_port_1_word_r, madmax_blitter_color_w)
	AM_RANGE(0x240000, 0x240001) AM_READWRITE(port_2_r, eeprom_control_w)
	AM_RANGE(0x260000, 0x26001f) AM_WRITE(madmax_blitter_xparam_w)
	AM_RANGE(0x280000, 0x28001f) AM_WRITE(madmax_blitter_yparam_w)
	AM_RANGE(0x2a0000, 0x2a003f) AM_READWRITE(madmax_blitter_vidparam_r, madmax_blitter_vidparam_w)
	AM_RANGE(0x2e0000, 0x2e0001) AM_WRITE(sound_command_w)
	AM_RANGE(0x300000, 0x300001) AM_WRITE(madmax_blitter_unknown_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(sound_cpu_map, ADDRESS_SPACE_PROGRAM, 8)
	ADDRESS_MAP_FLAGS(AMEF_UNMAP(1))
	AM_RANGE(0x0000, 0x07ff) AM_READWRITE(sound_status_r, sound_control_w)
	AM_RANGE(0x0800, 0x0fff) AM_READ(sound_command_r)
	AM_RANGE(0x1000, 0x10ff) AM_MIRROR(0x0700) AM_WRITE(bsmt_data_w)
	AM_RANGE(0x1800, 0x1fff) AM_RAM
	AM_RANGE(0x2000, 0xffff) AM_ROM
ADDRESS_MAP_END

INPUT_PORTS_START(fredmem)
	PORT_START /* 200000 */
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x000c, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_SERVICE)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_TILT)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_SPECIAL) /* EEPROM data */
	PORT_BIT(0x1f00, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_CODE(KEYCODE_5_PAD)
	PORT_BIT(0xc000, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START /* 220000 */
	PORT_BIT(0xffff, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START /* 240000 */
	PORT_BIT(0x001f, IP_ACTIVE_LOW, IPT_UNKNOWN) /* low 5 bits read as a unit */
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_SPECIAL) /* ticket status */
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_SPECIAL) /* sound->main buffer status (0=empty) */
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_SPECIAL) /* main->sound buffer status (1=empty) */
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_VOLUME_DOWN)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_VOLUME_UP)
	PORT_BIT(0xf000, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START /* 2a0002 */
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_CODE(KEYCODE_6_PAD)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_BUTTON7) PORT_CODE(KEYCODE_1_PAD)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON8) PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON9) PORT_CODE(KEYCODE_3_PAD)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_CODE(KEYCODE_9_PAD)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_CODE(KEYCODE_4_PAD)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_SPECIAL)
	PORT_BIT(0xfc00, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START /* 2a000e */
	PORT_BIT(0xffff, IP_ACTIVE_LOW, IPT_UNKNOWN)
INPUT_PORTS_END

static struct BSMT2000interface bsmt2000_interface =
{
	11,
	REGION_SOUND1
};

static MACHINE_DRIVER_START(dcheese)

	/* basic machine hardware */
	MDRV_CPU_ADD(M68000, MAIN_OSC)
	MDRV_CPU_PROGRAM_MAP(main_cpu_map, 0)
	MDRV_CPU_VBLANK_INT(dcheese_vblank, 1)

	MDRV_CPU_ADD(M6809, SOUND_OSC / 16)
	MDRV_CPU_PROGRAM_MAP(sound_cpu_map, 0)
	MDRV_CPU_PERIODIC_INT(irq1_line_hold, TIME_IN_HZ(480)) /* accurate for fredmem */

	MDRV_MACHINE_START(dcheese)
	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_NVRAM_HANDLER(93C46)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(360, 240)
	MDRV_VISIBLE_AREA(0, 319, 0, 239)

	MDRV_PALETTE_LENGTH(65534)

	MDRV_PALETTE_INIT(dcheese)
	MDRV_VIDEO_START(dcheese)
	MDRV_VIDEO_UPDATE(dcheese)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(BSMT2000, SOUND_OSC)
	MDRV_SOUND_CONFIG(bsmt2000_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.8)
	MDRV_SOUND_ROUTE(1, "right", 1.8)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(fredmem)
	MDRV_IMPORT_FROM(dcheese)
	MDRV_VISIBLE_AREA(0, 359, 0, 239)
MACHINE_DRIVER_END

ROM_START(cecmatch)
	ROM_REGION(0x40000, REGION_CPU1, 0)
	ROM_LOAD16_BYTE("prog0.104", 0x00000, 0x20000, CRC(b13585e2) SHA1(dbf6db79e319157b5ac540471348682b45508c1f))
	ROM_LOAD16_BYTE("prog1.103", 0x00001, 0x20000, CRC(5baf4f50) SHA1(e7529a4cffa292a491093a74f9ea49f59e41617f))

	ROM_REGION(0x10000, REGION_CPU2, 0)
	ROM_LOAD("prog.102", 0x00000, 0x8000, CRC(d452ccf4) SHA1(7de9a4f39bf0ba448fe4ebeb459e98a1910a66be))
	ROM_RELOAD(0x8000, 0x8000)

	ROM_REGION(0x100000, REGION_GFX1, ROMREGION_ERASEFF)
	ROM_LOAD("art-rom.123", 0x000000, 0x40000, CRC(1bab1a52) SHA1(f713ba1bc755c41d38d9846444d753c9c7fb1f9d))
	ROM_LOAD("art-rom.127", 0x040000, 0x40000, CRC(dc9be2ca) SHA1(d5059a49a3aad309e242c9c4791d10aa5ecd5d1a))
	ROM_LOAD("art-rom.125", 0x080000, 0x40000, CRC(7abe18d9) SHA1(c5a582ded7c1b0a02847b342111c64ac0ccb70c2))

	ROM_REGION(0x400000, REGION_SOUND1, 0)
	ROM_LOAD("arom0", 0x000000, 0x40000, CRC(82129830) SHA1(2fa3a32ac4f81dd9c2ab11f34257df4074447f3a))
	ROM_RELOAD(0x040000, 0x40000)
	ROM_RELOAD(0x080000, 0x40000)
	ROM_RELOAD(0x0c0000, 0x40000)
	ROM_LOAD("arom1", 0x100000, 0x40000, CRC(0d07ac31) SHA1(f1721c34d076a1695f01b90e99428736471cae49))
	ROM_RELOAD(0x140000, 0x40000)
	ROM_RELOAD(0x180000, 0x40000)
	ROM_RELOAD(0x1c0000, 0x40000)
	ROM_LOAD("arom2", 0x200000, 0x40000, CRC(625f3bf5) SHA1(e6a2ca8e105327d8f6a8245483dab29fe1b513fa))
	ROM_RELOAD(0x240000, 0x40000)
	ROM_RELOAD(0x280000, 0x40000)
	ROM_RELOAD(0x2c0000, 0x40000)
	ROM_LOAD("arom3", 0x300000, 0x40000, CRC(f3c9d554) SHA1(55daf85cec511010832d1d65bc734ec0c19b7c3f))
	ROM_RELOAD(0x340000, 0x40000)
	ROM_RELOAD(0x380000, 0x40000)
	ROM_RELOAD(0x3c0000, 0x40000)

	ROM_REGION16_LE(0x20000, REGION_USER1, 0)
	ROM_LOAD16_BYTE("0.144", 0x00000, 0x10000, CRC(69b3cc85) SHA1(05f7204ac961274b5d2f42cc6c0d06e5fa146aef))
	ROM_LOAD16_BYTE("1.145", 0x00001, 0x10000, CRC(e64a8511) SHA1(0e3a1fe936c841b8acfb150bf63e564b1dec2363))
ROM_END

ROM_START(fredmem)
	ROM_REGION(0x40000, REGION_CPU1, 0) /* 68k */
	ROM_LOAD16_BYTE("prog0.104", 0x00000, 0x20000, CRC(9e90ebc3) SHA1(ef86e5070ec64772b8e8b9b30910b88bbd46285b)) /* Program 0 - V2.0 at U104 */
	ROM_LOAD16_BYTE("prog1.103", 0x00001, 0x20000, CRC(79cadede) SHA1(bfc04edf6dc3beb942ffba442fe4203d1e1a3c0e)) /* Program 1 - V2.0 at U103 */

	ROM_REGION(0x10000, REGION_CPU2, 0) /* M6809 */
	ROM_LOAD("prog.102", 0x00000, 0x10000, CRC(b1526a1a) SHA1(456c44a0a908b3cd054b7c6741d7a1033c9b12fb)) /* Sound Program 6809 code at U102 */

	ROM_REGION(0x200000, REGION_GFX1, 0)
	ROM_LOAD("art-rom.123", 0x000000, 0x80000, CRC(48133505) SHA1(60f69b053e67256928db57e0a5335bbd5a72ddfc)) /* Graphics / Art at U123 */
	ROM_LOAD("art-rom.125", 0x080000, 0x80000, CRC(8181e154) SHA1(4d16b84ad52d8e3d3bcad3fdf5f8da23df198d46)) /* Graphics / Art at U125 */
	ROM_LOAD("art-rom.127", 0x100000, 0x80000, CRC(93095f3b) SHA1(de746829e04bf153024e94e6ef0ceffb1eae2b14)) /* Graphics / Art at U127 */
	ROM_LOAD("art-rom.129", 0x180000, 0x80000, CRC(d5715a02) SHA1(b7d9d29f2fc5d74adff1fefce312e6472c0f7565)) /* Graphics / Art at U129 */

	ROM_REGION(0x400000, REGION_SOUND1, 0)
	ROM_LOAD("arom0", 0x000000, 0x80000, CRC(3b85ea34) SHA1(0a68e7df20a2c36e230c7935415dd5068c338669))
	ROM_RELOAD(0x080000, 0x80000)
	ROM_LOAD("arom1", 0x100000, 0x80000, CRC(405df3d4) SHA1(190b928789a879408beadd1647136bd85b018c63))
	ROM_RELOAD(0x180000, 0x80000)
	ROM_LOAD("arom2", 0x200000, 0x80000, CRC(48ecd5c9) SHA1(6aad371db7b658454c5feed548ffd19b81a8fcf4))
	ROM_RELOAD(0x280000, 0x80000)
	ROM_LOAD("arom3", 0x300000, 0x80000, CRC(411900b0) SHA1(ddc5b387c89baab0fd5c654f3768c6e27972c06a))
	ROM_RELOAD(0x380000, 0x80000)

	ROM_REGION16_LE(0x20000, REGION_USER1, 0)
	ROM_LOAD16_BYTE("0.144", 0x00000, 0x10000, CRC(793c4bda) SHA1(5a8a2981b48922f4d9e617a9bf9ef6a47ab702b7)) /* Pallette - 0 at U144 */
	ROM_LOAD16_BYTE("1.145", 0x00001, 0x10000, CRC(fe2c3521) SHA1(896e53427c7831620ca565be9c0b76aabc36b9f4)) /* Pallette - 1 at U145 */

	ROM_REGION(0x100, REGION_USER2, 0)
	ROM_LOAD16_BYTE("93c46.u158", 0x00000, 0x0080, CRC(a40a7b87) SHA1(3632b7538b3bf41ee0cbe7541a0f5951f70b4a9b)) /* EEPROM data at U158 */
ROM_END

static DRIVER_INIT(dcheese)
{
	ticket_dispenser_init(200, TICKET_MOTOR_ACTIVE_HIGH, TICKET_STATUS_ACTIVE_LOW);
}

GAME(1993, cecmatch, 0, fredmem, fredmem, dcheese, ROT0, "Coastal Amusements", "ChuckECheese's Match Game", GAME_SUPPORTS_SAVE)
GAME(1994, fredmem, 0, fredmem, fredmem, dcheese, ROT0, "Coastal Amusements", "Fred Flintstone's Memory Match (World?, Ticket version, 3/17/95)", GAME_SUPPORTS_SAVE)

