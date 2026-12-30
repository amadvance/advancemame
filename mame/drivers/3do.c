// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Wilbert Pol
/**
 * American Laser Games 3DO hardware.
 * ARM60 at 12.5 MHz, 2 MB DRAM, 1 MB VRAM, Madam, Clio and DSPP.
 *
 * Notes:
 * - crime3do/md23do: to calibrate, go in service mode -> gun aiming and hit
 *   the center of the target twice;
 * - sht3do has its own calibration scheme, just follow on-screen instructions.
 */

/*
 * Differences from MAME:
 * Only the American Laser Games arcade sets, without the 3DO consoles.
 * The memory decoder uses a table of 1 MB banks and a read handler for the
 * boot ROM overlay. The arcade player bus is connected directly to Madam.
 * Render at the native 320 pixel width. The visible area is 230 lines
 * instead of 240, and for md23do also 288 pixels wide and 216 lines high,
 * because the games never draw there and it would show as a black border.
 * The gun positions are scaled from the cropped to the full screen, and
 * the driver draws the gun crosshairs. The gun beam counter has a base
 * for each game, so that the shots hit the crosshair with the factory
 * calibration, without calibrating the guns in the service mode. Aiming
 * at the border of the visible area shoots off screen, to reload with a
 * mouse or a lightgun. Use the legacy CHD and NVRAM APIs.
 */

#include "includes/3do.h"
#include "sound/dac.h"
#include "sound/cdda.h"
#include "machine/generic.h"

#define MB 0x100000
static u32* dram, * vram, * bios;
static u32* banks[16];
static bool overlay;
static int bios_bank;
static u8 nvram_data[0x8000];
static u32 sport[512], sport_color;
static u32 slow_input, slow_output, slow_count, uncle_addr;
static int game_type;
static u16 track_previous[4], track_delta[4];

void three_do_memory_config(u8 data)
{
	unsigned set_size[2] = { (1U << (((data >> 5) & 3) * 2)) >> 2, (1U << (((data >> 3) & 3) * 2)) >> 2 };
	unsigned vramsize = data & 7;
	unsigned dramsize = MIN(set_size[0] + set_size[1], 16 - vramsize);
	memset(banks, 0, sizeof(banks));
	for (unsigned bank = 0; bank < dramsize; ++bank)
		banks[bank] = dram + (bank < set_size[0] ? 0 : MB / 4);
	if (vramsize)
		banks[dramsize] = vram;
}

static READ32_HANDLER(ram_r)
{
	if (overlay && offset < 2 * MB / 4)
		return bios[offset];
	u32* bank = banks[offset / (MB / 4)];
	return bank ? bank[offset & (MB / 4 - 1)] : 0;
}

static WRITE32_HANDLER(ram_w)
{
	if (overlay && offset < 2 * MB / 4) {
		overlay = false;
		return;
	}
	u32* bank = banks[offset / (MB / 4)];
	if (bank)
		COMBINE_DATA(&bank[offset & (MB / 4 - 1)]);
}

u32 three_do_dma_read32(u32 addr)
{
	if (addr < 16 * MB)
		return ram_r(addr / 4, 0);
	if (addr >= 0x03000000 && addr < 0x03100000)
		return bios[(addr & 0xfffff) / 4];
	return 0;
}

u8 three_do_dma_read8(u32 addr)
{
	return three_do_dma_read32(addr & ~3U) >> ((3 - (addr & 3)) * 8);
}

void three_do_dma_write32(u32 addr, u32 data)
{
	if (addr < 16 * MB)
		ram_w(addr / 4, data, 0);
}

void three_do_dma_write8(u32 addr, u8 data)
{
	unsigned shift = (3 - (addr & 3)) * 8;
	if (addr < 16 * MB)
		ram_w(addr / 4, (u32)data << shift, ~(0xffU << shift));
}

static READ32_HANDLER(bios_r)
{
	return bios_bank ? 0xffffffff : bios[offset];
}

void three_do_bios_bank(int state)
{
	bios_bank = state & 1;
}

static READ32_HANDLER(nvram_r)
{
	return nvram_data[offset & 0x7fff];
}

static WRITE32_HANDLER(nvram_w)
{
	if (!(mem_mask & 0xff))
		nvram_data[offset & 0x7fff] = data;
}

static READ32_HANDLER(slow_r)
{
	if (!offset) {
		u32 data = slow_output & 1;
		slow_output >>= 1;
		slow_count = 0;
		return data;
	}
	return 0;
}

static WRITE32_HANDLER(slow_w)
{
	if (!offset) {
		slow_input = (slow_input << 1) | (data & 1);
		++slow_count;
	}
}

static READ32_HANDLER(svf_r)
{
	u32* p = vram + ((offset & (0x07fc / 4)) << 9);
	switch (offset & (0xe000 / 4)) {
	case 0 : memcpy(sport, p, sizeof(sport)); break;
	case 0x2000 / 4 : return sport_color;
	}
	return 0;
}

static WRITE32_HANDLER(svf_w)
{
	u32* p = vram + ((offset & (0x07fc / 4)) << 9);
	switch (offset & (0xe000 / 4)) {
	case 0 :
		for (int i = 0; i < 512; ++i)
			p[i] = (p[i] & ~data) | (sport[i] & data);
		break;
	case 0x2000 / 4 : sport_color = data; break;
	case 0x4000 / 4 :
		for (int i = 0; i < 512; ++i)
			p[i] = (p[i] & ~data) | (sport_color & data);
		break;
	}
}

static READ32_HANDLER(uncle_r)
{
	if (!offset)
		return 0x03800000;
	if (offset == 2)
		return uncle_addr;
	return 0;
}

static WRITE32_HANDLER(uncle_w)
{
	if (offset == 2)
		COMBINE_DATA(&uncle_addr);
}

static void soft_reset_cb(int param)
{
	overlay = true;
	bios_bank = 0;
	cpunum_set_input_line(0, INPUT_LINE_RESET, PULSE_LINE);
}

void three_do_soft_reset(int state)
{
	if (state)
		timer_set(0, 0, soft_reset_cb);
}

/**
 * Beam counter of the top left pixel of the screen, chosen so that the
 * factory calibration of the game puts the shot under the crosshair, and
 * no calibration in the service mode is needed with a new NVRAM. The
 * counter has 1271 steps per line and 3.2 steps per pixel. MAME uses 4947
 * for all the games, and without a calibration md23do shoots 115 pixels to
 * the left and sht3do 47 pixels to the right and 21 lines above the gun.
 * - crime3do/md23do: the left edge of the screen comes after the
 *   horizontal blanking (254 of 1560 dots);
 * - sht3do: the factory calibration adds 90 pixels to x and subtracts 25
 *   lines from y, as shown in its gun aiming screen.
 */
#define GUN_COUNTER_BASE (4 * 1271 + 231)
#define GUN_COUNTER_BASE_SHT3DO (25 * 1271 - 288)

static u32 gun_counter_base;

/**
 * Convert the gun position to the beam counter of the 320x240 screen that
 * starts at line 22. The gun ports span the visible area, which is cropped
 * to remove the black borders, so first scale them to the position they
 * have in the full screen, otherwise the aim would be offset.
 */
static u32 gun_counter(unsigned which)
{
	const rectangle* visible = &Machine->visible_area;
	u32 x = (visible->min_x * 0x800 + readinputport(2 + which * 2) * (visible->max_x - visible->min_x + 1)) / 320;
	u32 line = visible->min_y - 22 + readinputport(3 + which * 2) * (visible->max_y - visible->min_y + 1) / 0x800;
	return gun_counter_base + x / 2 + line * 1271;
}

/**
 * Tell if the gun sees the screen. The games reload when shooting off
 * screen, but a mouse or a lightgun stops at the border of the window,
 * and in md23do it cannot even reach the first and last line checked by
 * MAME because the visible area is cropped. So aiming at the border of
 * the visible area also counts as off screen.
 */
static u8 gun_trigger(unsigned which, u32 counter)
{
	unsigned x = readinputport(2 + which * 2);
	unsigned y = readinputport(3 + which * 2);

	if (x == 0 || x == 0x7ff || y == 0 || y == 0x7ff)
		return 0;

	/* off screen on the first and last line, as in MAME */
	return counter > gun_counter_base + 1023 && counter < gun_counter_base + 239 * 1271;
}

u32 three_do_playerbus_read(unsigned offset)
{
	if (game_type == 1) {
		if (!offset) {
			for (int i = 0; i < 4; ++i) {
				u16 raw = readinputport(2 + i);
				track_delta[i] = (raw - track_previous[i]) & 0x3ff;
				track_previous[i] = raw;
			}
			return 0xc0000049 | (readinputport(0) << 16) | (readinputport(1) << 8);
		}
		if (offset <= 2) {
			unsigned p = (offset - 1) * 2;
			return ((u32)track_delta[p] << 18) | ((u32)track_delta[p + 1] << 8) | (offset == 1 ? 0x49 : 0);
		}
		return 0;
	}
	if (game_type == 2) {
		u32 p1 = gun_counter(0), p2 = gun_counter(1);
		switch (offset) {
		case 0 : return 0x4d000000 | ((readinputport(1) & 0xfe) << 16) | ((p2 >> 3) & 0x1ffff);
		case 1 : return ((p2 & 7) << 29) | (gun_trigger(1, p2) << 24) | 0x4d0000 | ((readinputport(0) & 0xfe) << 8) | ((p1 >> 11) & 0x1ff);
		case 2 : return ((p1 & 0x7ff) << 21) | (gun_trigger(0, p1) << 16);
		}
		return 0xffffffff;
	}
	return offset ? 0xffffffff : 0x80008000;
}

static ADDRESS_MAP_START(three_do_map, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x00ffffff) AM_READWRITE(ram_r, ram_w)
	AM_RANGE(0x03000000, 0x030fffff) AM_READ(bios_r)
	AM_RANGE(0x03100000, 0x0313ffff) AM_RAM
	AM_RANGE(0x03140000, 0x0317ffff) AM_READWRITE(nvram_r, nvram_w)
	AM_RANGE(0x03180000, 0x031bffff) AM_READWRITE(slow_r, slow_w)
	AM_RANGE(0x03200000, 0x0320ffff) AM_READWRITE(svf_r, svf_w)
	AM_RANGE(0x03300000, 0x033007ff) AM_READWRITE(madam_r, madam_w)
	AM_RANGE(0x03400000, 0x03403fff) AM_READWRITE(clio_r, clio_w)
	AM_RANGE(0x0340c000, 0x0340ffff) AM_READWRITE(uncle_r, uncle_w)
ADDRESS_MAP_END

static void three_do_state_save_register(void);

void m3do_cdrom_machine_state_save_register(void);

void m3do_clio_machine_state_save_register(void);

void m3do_dspp_machine_state_save_register(void);

void m3do_madam_machine_state_save_register(void);

void m3do_amy_video_state_save_register(void);

static MACHINE_START(three_do)
{
	dram = auto_malloc(2 * MB);
	state_save_register_global_pointer(dram, (2 * MB) / 4);
	vram = auto_malloc(MB);
	state_save_register_global_pointer(vram, MB / 4);
	memset(dram, 0, 2 * MB);
	memset(vram, 0, MB);
	bios = (u32*)memory_region(REGION_USER1);
	generic_nvram = nvram_data;
	generic_nvram_size = sizeof(nvram_data);
	amy_start();
	clio_start();
	madam_start();
	cr560b_start();

	three_do_state_save_register();

	m3do_cdrom_machine_state_save_register();

	m3do_clio_machine_state_save_register();

	m3do_dspp_machine_state_save_register();

	m3do_madam_machine_state_save_register();

	m3do_amy_video_state_save_register();

	return 0;
}

static MACHINE_RESET(three_do)
{
	overlay = true;
	bios_bank = 0;
	slow_input = slow_count = 0;
	slow_output = 4;
	memset(track_previous, 0, sizeof(track_previous));
	memset(track_delta, 0, sizeof(track_delta));
	amy_reset();
	clio_reset();
	madam_reset();
	dspp_reset();
	cr560b_reset();
}

static DRIVER_INIT(alg3do)
{
	game_type = 0;
}

static DRIVER_INIT(orbatak)
{
	game_type = 1;
}

static DRIVER_INIT(alg_gun)
{
	game_type = 2;
	gun_counter_base = GUN_COUNTER_BASE;
}

static DRIVER_INIT(sht3do)
{
	game_type = 2;
	gun_counter_base = GUN_COUNTER_BASE_SHT3DO;
}

INPUT_PORTS_START(alg_gun)
	PORT_START_TAG("P1.0")
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SERVICE2)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_COIN1)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Holster") PORT_PLAYER(1)
	PORT_BIT(0x07, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START_TAG("P1.1")
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SERVICE1)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_COIN2)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_START2)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Holster") PORT_PLAYER(2)
	PORT_BIT(0x07, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START_TAG("P1_GUNX")
	PORT_BIT(0x7ff, 0x400, IPT_LIGHTGUN_X) PORT_MINMAX(0x000, 0x7ff) PORT_SENSITIVITY(70) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_START_TAG("P1_GUNY")
	PORT_BIT(0x7ff, 0x400, IPT_LIGHTGUN_Y) PORT_MINMAX(0x000, 0x7ff) PORT_SENSITIVITY(70) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_START_TAG("P2_GUNX")
	PORT_BIT(0x7ff, 0x400, IPT_LIGHTGUN_X) PORT_MINMAX(0x000, 0x7ff) PORT_SENSITIVITY(70) PORT_KEYDELTA(10) PORT_PLAYER(2)
	PORT_START_TAG("P2_GUNY")
	PORT_BIT(0x7ff, 0x400, IPT_LIGHTGUN_Y) PORT_MINMAX(0x000, 0x7ff) PORT_SENSITIVITY(70) PORT_KEYDELTA(10) PORT_PLAYER(2)
INPUT_PORTS_END

INPUT_PORTS_START(orbatak)
	PORT_START_TAG("P1.0")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_START_TAG("P1.1")
	PORT_BIT(0xc0, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_COIN1)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_COIN2)
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_START2)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_SERVICE1)
	PORT_START_TAG("TRACK1_Y")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_Y) PORT_SENSITIVITY(40) PORT_KEYDELTA(25) PORT_PLAYER(1)
	PORT_START_TAG("TRACK1_X")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_X) PORT_SENSITIVITY(40) PORT_KEYDELTA(25) PORT_PLAYER(1)
	PORT_START_TAG("TRACK2_Y")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_Y) PORT_SENSITIVITY(40) PORT_KEYDELTA(25) PORT_PLAYER(2)
	PORT_START_TAG("TRACK2_X")
	PORT_BIT(0x3ff, 0, IPT_TRACKBALL_X) PORT_SENSITIVITY(40) PORT_KEYDELTA(25) PORT_PLAYER(2)
INPUT_PORTS_END

static MACHINE_DRIVER_START(three_do)
	MDRV_CPU_ADD(ARM60BE, THREE_DO_CLOCK)
	MDRV_CPU_PROGRAM_MAP(three_do_map, 0)
	MDRV_FRAMES_PER_SECOND(THREE_DO_FPS)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_MACHINE_START(three_do)
	MDRV_MACHINE_RESET(three_do)
	MDRV_NVRAM_HANDLER(generic_1fill)
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(320, THREE_DO_LINES)
	MDRV_VISIBLE_AREA(0, 319, 22, 251)
	MDRV_PALETTE_LENGTH(32768)
	MDRV_VIDEO_UPDATE(three_do)
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 1.0)
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "right", 1.0)
	MDRV_SOUND_ADD(CDDA, 0)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

/* frames the player 2 crosshair stays visible after the last player 2 input */
#define P2_CROSSHAIR_FRAMES (10 * 60)

static u32 p2_previous;
static int p2_countdown;

static u32 p2_gun_position(void)
{
	return (readinputport(4) << 16) | readinputport(5);
}

static MACHINE_RESET(alg_gun)
{
	machine_reset_three_do();
	p2_previous = p2_gun_position();
	p2_countdown = 0;
}

/**
 * Draw the crosshairs of the two guns, which span the visible area like the
 * gun positions scaled by gun_counter(). The player 2 crosshair is shown
 * only while player 2 is playing, recognized by the gun moving or by the
 * trigger or start button pressed in the last seconds, otherwise it would
 * stay in the middle of the screen in single player games.
 */
static VIDEO_UPDATE(alg_gun)
{
	const rectangle* visible = &Machine->visible_area;
	u32 p2 = p2_gun_position();

	video_update_three_do(screen, bitmap, cliprect);

	if (p2 != p2_previous || (readinputport(1) & 0x90))
		p2_countdown = P2_CROSSHAIR_FRAMES;
	else if (p2_countdown)
		--p2_countdown;
	p2_previous = p2;

	for (int player = 0; player < 2; ++player) {
		if (player == 1 && !p2_countdown)
			continue;
		int x = visible->min_x + readinputport(2 + player * 2) * (visible->max_x - visible->min_x + 1) / 0x800;
		int y = visible->min_y + readinputport(3 + player * 2) * (visible->max_y - visible->min_y + 1) / 0x800;
		draw_crosshair(bitmap, x, y, cliprect, player);
	}
}

/**
 * Register the state of the driver
 */
static void three_do_state_save_register(void)
{
	int i;

	state_save_register_global(bios_bank);
	state_save_register_memory("globals", 0, "overlay", &overlay, sizeof(overlay), 1);
	state_save_register_global_array(nvram_data);
	state_save_register_global_array(sport);
	state_save_register_global(sport_color);
	state_save_register_global(slow_input);
	state_save_register_global(slow_output);
	state_save_register_global(slow_count);
	state_save_register_global(uncle_addr);
	state_save_register_global_array(track_previous);
	state_save_register_global_array(track_delta);
	state_save_register_global(p2_previous);
	state_save_register_global(p2_countdown);
	timer_register_callback(soft_reset_cb);

	for (i = 0; i < sizeof(banks) / sizeof(banks[0]); ++i) {
		state_save_register_item_ptr("banks", i, banks[i]);
	}
}

static MACHINE_DRIVER_START(alg_gun)
	MDRV_IMPORT_FROM(three_do)
	MDRV_MACHINE_RESET(alg_gun)
	MDRV_VIDEO_UPDATE(alg_gun)
MACHINE_DRIVER_END

/* the FMV of Mad Dog II never covers the 16 pixels on the sides and the 12 lines on the top and bottom */
static MACHINE_DRIVER_START(md23do)
	MDRV_IMPORT_FROM(alg_gun)
	MDRV_VISIBLE_AREA(16, 303, 34, 249)
MACHINE_DRIVER_END

#define ALG_BIOS \
	ROM_REGION32_BE(0x200000, REGION_USER1, 0) \
	ROM_LOAD("saot_rom2.bin", 0x000000, 0x80000, CRC(b832da9a) SHA1(520d3d1b5897800af47f92efd2444a26b7a7dead))

ROM_START(alg3do)
	ALG_BIOS
ROM_END

ROM_START(orbatak)
	ALG_BIOS
	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("orbatak", 0, SHA1(25cb3b889cf09dbe5faf2b0ca4aae5e03453da00))
ROM_END

ROM_START(crime3do)
	ALG_BIOS
	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("crime patrol", 0, SHA1(674ef07dbb0c2df3c65741ba81bee80cfb929748))
ROM_END

ROM_START(md23do)
	ALG_BIOS
	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("mad dog ii", 0, SHA1(0117c1fd279f42e942648ca55fa75dd45da37a4f))
ROM_END

ROM_START(sht3do)
	ALG_BIOS
	DISK_REGION(REGION_DISKS)
	DISK_IMAGE_READONLY("shootout at old tucson", 0, SHA1(bd42213c6b460b5b6153a8b2b41d0a114171e86e))
ROM_END

GAME(1993, alg3do, 0, three_do, alg_gun, alg3do, ROT0, "American Laser Games / The 3DO Company", "ALG 3DO BIOS", GAME_IS_BIOS)
GAME(1995, orbatak, alg3do, three_do, orbatak, orbatak, ROT0, "American Laser Games", "Orbatak (USA, prototype)", GAME_IMPERFECT_GRAPHICS | GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(1994, sht3do, alg3do, alg_gun, alg_gun, sht3do, ROT0, "American Laser Games", "Shootout at Old Tucson (3DO hardware)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1994, md23do, alg3do, md23do, alg_gun, alg_gun, ROT0, "American Laser Games", "Mad Dog II: The Lost Gold (USA, 3DO hardware)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1995, crime3do, alg3do, alg_gun, alg_gun, alg_gun, ROT0, "American Laser Games", "Crime Patrol (USA, 3DO hardware)", GAME_IMPERFECT_GRAPHICS)

