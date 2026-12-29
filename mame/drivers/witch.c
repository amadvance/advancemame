// license:BSD-3-Clause
// copyright-holders:Tomasz Slanina
/*
 * Witch / Pinball Champ '95
 *
 *             Witch: press Memory Reset to initialize NVRAM
 *
 * Pinball Champ '95: Seems to be a simple mod with the following differences:
 *                    -The title screen is changed
 *                    -The sample saying "witch" is not played (obviously)
 *                    -Different configuration values (time limit, etc)
 *                    -Auto-initialization on NVRAM error(?)
 *                    -Stars keep falling at the title screen
 *
 * ES-9104 PCB:
 * +-------------------------------------+
 * |        12.00MHz                5.1A |
 * |                                     |
 * |   6116                         6116 |
 * |   6116                         6116 |
 * |          24S10N                     |
 * |                                     |
 * |       SW2         Z80A     6116     |
 * |SW1 8255     SW5   Z80A              |
 * |                                     |
 * |      SW3                       6116 |
 * |      SW4 YM2203                     |
 * |          YM2203    U_5B.5U   3.3U   |
 * |X2 M5202  1.10V     HM6264           |
 * |  VR1     ES8712    BAT1             |
 * +-------------------------------------+
 *
 *        Z80A: Two Z80A CPUs frequency unknown (4MHz? 12MHz/3) (CPU2 used mainly for sound effects)
 *      YM2203: Two Yamaha YM2203+YM3014B sound chip combos. Frequency unknown (music + sound effects + video scrolling access)
 *       M5202: OKI M5202 ADPCM Speech Synthesis IC @ 384kHz
 *      ES8712: Excellent System ES-8712 Streaming single channel ADPCM, frequency unknown (samples)
 *        8255: M5M82C255ASP Programmable Peripheral Interface
 *         OSC: 12.000MHz
 *          X2: 384kHz Resonator to drive M5202
 *         VR1: Volume pot
 *        BAT1: 3.6V battery
 *         SW1: Service push button
 *       other: 8-position dipswitch x 4 (labeled SW2 through SW5)
 *              Standard 8-liner harness connectors (36x2 edge connector + 10x2 edge connector).
 *
 * This is so far what could be reverse-engineered from the code.
 * BEWARE : these are only suppositions, not facts.
 *
 * GFX
 *
 *     2 gfx layers accessed by cpu1 (& cpu2 for scrolling) + 1 sprite layer
 *
 *     In (assumed) order of priority :
 *         - Top layer @0xc000-0xc3ff(vram) + 0xc400-0xc7ff(cram) apparently not scrollable (gfx0)
 *             Uses tiles from REGION_GFX2
 *
 *             tileno =    vram | ((cram & 0xe0) << 3)
 *             color  =    cram & 0x0f
 *             priority =  cram & 0x10 (0x10 = under sprites, 0x00 = over sprites)
 *
 *         - Sprites @0xd000-0xd7ff + 0xd800-0xdfff
 *                 One sprite every 0x20 bytes
 *                 0x40 sprites
 *                 Tiles are from REGION_GFX2
 *                 Seems to be only 16x16 sprites (2x2 tiles)
 *                 xflip and yflip available
 *
 *                 tileno                = sprite_ram[i*0x20] << 2 | (( sprite_ram[i*0x20+0x800] & 0x07 ) << 10 );
 *                 sx                    = sprite_ram[i*0x20+1];
 *                 sy              = sprite_ram[i*0x20+2];
 *                 flags+colors    = sprite_ram[i*0x20+3];
 *
 *         - Background layer @0xc800-0xcbff(vram) + 0xcc00-0xcfff(cram) (gfx1)
 *                 Uses tiles from REGION_GFX1
 *                     tileno = vram | ((cram & 0xf0) << 4),
 *                     color  = cram & 0x0f
 *
 *                 The background is scrolled via 2 registers accessed through one of the ym2203, port A&B
 *                 The scrolling is set by CPU2 in its interrupt handler.
 *                 CPU1 doesn't seem to offset vram accesses for the scrolling, so it's assumed to be done
 *                 in hardware.
 *                 This layer looks misaligned with the sprites, but the top layer is not. This is perhaps
 *                 due to the weird handling of the scrolling. For now we just offset it by 7 pixels.
 *
 * Palette
 *
 *     3*0x100 palette banks @ 0xe000-0xe300 & 0xe800-0xe8ff (xBBBBBGGGGGRRRRR_split format?)
 *     Bank 1 is used for gfx0 (top layer) and sprites
 *     Bank 2 is for gfx1 (background layer)
 *
 * Sound
 *
 *     Mainly handled by CPU2
 *
 *     2xYM2203
 *
 *     0x8000-0x8001 : Mainly used for sound effects & to read dipswitches
 *     0x8008-0x8009 : Music & scrolling
 *
 *     1xES8712
 *
 *     Mapped @0x8010-0x8016
 *     Bit 0 at offset 0 (0x8010) is the busy status.
 *
 * Ports
 *
 *     0xA000-0xA00f : Various ports yet to figure out...
 *
 *       - 0xA000 : unknown ; seems muxed with a002
 *       - 0xA002 : banking?
 *                          bank number = bits 7&6 (swapped?)
 *                  mapped 0x0800-0x7fff?
 *                  0x0000-0x07ff ignored?
 *                  see code @ 61d
 *                  lower bits seems to mux port A000 reads
 *       - 0xA003 : ?
 *       - 0xA004 : dipswitches
 *       - 0xA005 : dipswitches
 *       - 0xA006 : bit1(out) = release coin?
 *       - 0xA007 : ?
 *       - 0xA008 : cpu1 sets it to 0x80 on reset ; cleared in interrupt handler
 *                              cpu2 sets it to 0x40 on reset ; cleared in interrupt handler
 *       - 0xA00C : bit0 = payout related?
 *                          bit3 = reset? (see cpu2 code @14C)
 *       - 0xA00E : ?
 *
 * Memory
 *
 *     RAM:
 *         Considering that
 *             -CPU1 busy loops on fd00 and that CPU2 modifies fd00 once it is initialized
 *             -CPU1 writes to fd01-fd05 and CPU2 reads there and plays sounds accordingly
 *             -CPU1 writes to f208-f209 and CPU2 forwards this to the scrolling registers
 *         we can assume that the 0xf2xx and 0fdxx segments are shared.
 *
 *         From the fact that
 *             -CPU1's SP is set to 0xf100 on reset
 *             -CPU2's SP is set to 0xf080 on reset
 *         we may suppose that this memory range (0xf000-0xf0ff) is shared too.
 *
 *         Moreover, range 0xf100-0xf1ff is checked after reset without prior initialization and
 *         is being reset ONLY by changing a particular port bit whose modification ends up with
 *         a soft reboot. This looks like a good candidate for an NVRAM segment.
 *
 *         From these we consider that the 0xfxxx segment is shared between the two CPUs.
 *
 *   CPU1:
 *       The ROM segment (0x0000-0x7fff) is banked, but the 0x0000-0x07ff region does not look
 *       like being affected (the SEGA Master System did something similar IIRC). A particular
 *       bank is selected by changing the two most significant bits of port 0xa002.
 *
 *   CPU2:
 *       No banking
 *       Protection(?) check @ $21a
 *
 * Interesting memory locations
 *
 *         +f180-f183 : dipswitches stored here (see code@2746). Beware, all values are "CPL"ed!
 *             *f180   : kkkbbppp / A005
 *                              ppp  = PAY OUT | 60 ; 65 ; 70 ; 75 ; 80 ; 85 ; 90 ; 95
 *                              bb   = MAX BET | 20 ; 30 ; 40 ; 60
 *                              kkk  = KEY IN  | 1-10 ; 1-20 ; 1-40 ; 1-50 ; 1-100 ; 1-200 ; 1-250 ; 1-500
 *
 *             *f181   : ccccxxxd / A004
 *                              d    = DOUBLE UP | ON ; OFF
 *                              cccc = COIN IN1 | 1-1 ; 1-2 ; 1-3 ; 1-4 ; 1-5 ; 1-6 ; 1-7 ; 1-8 ; 1-9 ; 1-10 ; 1-15 ; 1-20 ; 1-25 ; 1-30 ; 1-40 ; 1-50
 *
 *             *f182   : sttpcccc / portA
 *                              cccc = COIN IN2 | 1-1 ; 1-2 ; 1-3 ; 1-4 ; 1-5 ; 1-6 ; 1-7 ; 1-8 ; 1-9 ; 1-10 ; 2-1 ; 3-1 ; 4-1 ; 5-1 ; 6-1 ; 10-1
 *                              p    = PAYOUT SWITCH | ON ; OFF
 *                              tt   = TIME | 40 ; 45 ; 50 ; 55
 *                              s    = DEMO SOUND | ON ; OFF
 *             *f183 : xxxxhllb / portB
 *                              b    = AUTO BET | ON ; OFF
 *                              ll   = GAME LIMIT | 500 ; 1000 ; 5000 ; 990000
 *                              h    = HOPPER ACTIVE | LOW ; HIGH
 *
 *         +f15c-f15e : MAX WIN
 *         +f161      : JACK POT
 *         +f166-f168 : DOUBLE UP
 *         +f16b-f16d : MAX D-UP WIN
 *
 *         +f107-f109 : TOTAL IN
 *         +f10c-f10e : TOTAL OUT
 *
 *         +f192-f194 : credits (bcd)
 *
 *         +fd00 = cpu2 ready
 *         +f211 = input port cache?
 *
 *     CPU2 Commands :
 *         -0xfd01 start music
 *         -0xfd02 play sound effect
 *         -0xfd03 play sample on the ES8712
 *         -0xfd04 ?
 *         -0xfd05 ?
 *
 * TODO :
 *     - lagging sprites on witch (especially noticeable when game scrolls up/down)
 */

/*
 * Differences from MAME:
 *
 * The keirinou driver is not included.
 *
 * The M5M82C255 is emulated with the two 8255 PPIs of the 8255ppi core, and the ES8712 with the
 * legacy core that decodes the ADPCM data itself at 8 kHz instead of driving an MSM5205 device.
 * The hopper uses the legacy ticket dispenser core.
 *
 * The gamble inputs that are missing from the 0.106 input system are mapped to IPT_OTHER with
 * the default keys of MAME, and Memory Reset and Book to IPT_SERVICE3 and IPT_SERVICE1.
 *
 * Without a saved NVRAM the game stops with "RAM ERROR" until Memory Reset is pressed. To make
 * the game start without user intervention, Memory Reset is held automatically during the first
 * second of emulation when no NVRAM file is loaded.
 *
 * Tiles of the background layer are marked dirty when the X scroll changes, and not at every
 * scroll write, because the tilemap content does not depend on the scroll value.
 */

#include "driver.h"
#include "machine/8255ppi.h"
#include "machine/ticket.h"
#include "sound/es8712.h"
#include "sound/2203intf.h"

#define UNBANKED_SIZE 0x800

/* frames during which Memory Reset is held to initialize a missing NVRAM */
#define MEMORY_RESET_FRAMES 60

static tilemap* gfx_tilemap[2];
static UINT8* gfx_vram[2];
static UINT8* gfx_cram[2];
static UINT8* sprite_ram;

static UINT8 scrollx;
static UINT8 scrolly;
static UINT8 reg_a002;
static UINT8 motor_active;
static int nvram_missing;

static void get_gfx0_tile_info(int tile_index)
{
	int code = gfx_vram[0][tile_index];
	int color = gfx_cram[0][tile_index];

	code |= (color & 0xe0) << 3;

	SET_TILE_INFO(
		1,
		code, /* tiles beyond 0x7ff only for sprites? */
		color & 0x0f,
		0);

	tile_info.priority = (color & 0x10) >> 4;
}

static void get_gfx1_tile_info(int tile_index)
{
	int code = gfx_vram[1][tile_index];
	int color = gfx_cram[1][tile_index];

	SET_TILE_INFO(
		0,
		code | ((color & 0xf0) << 4),
		color & 0x0f,
		0);
}

VIDEO_START(witch)
{
	gfx_tilemap[0] = tilemap_create(get_gfx0_tile_info, tilemap_scan_rows, TILEMAP_TRANSPARENT, 8, 8, 32, 32);
	gfx_tilemap[1] = tilemap_create(get_gfx1_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);

	if (!gfx_tilemap[0] || !gfx_tilemap[1])
		return 1;

	tilemap_set_transparent_pen(gfx_tilemap[0], 0);

	tilemap_set_palette_offset(gfx_tilemap[0], 0x100);
	tilemap_set_palette_offset(gfx_tilemap[1], 0x200);

	state_save_register_global(scrollx);
	state_save_register_global(scrolly);
	state_save_register_global(reg_a002);
	state_save_register_global(motor_active);

	return 0;
}

static void draw_sprites(mame_bitmap* bitmap, const rectangle* cliprect)
{
	const gfx_element* gfx = Machine->gfx[1];
	int i;

	for (i = 0; i < 0x800; i += 0x20) {
		int sx = sprite_ram[i + 1];
		if (sx != 0xf8) {
			int tileno = (sprite_ram[i] << 2) + ((sprite_ram[i + 0x800] & 0x07) << 10);
			int sy = sprite_ram[i + 2];
			int flags = sprite_ram[i + 3];
			int flipx = (flags >> 4) & 1;
			int flipy = (flags >> 5) & 1;
			int color = flags & 0x0f;

			drawgfx(bitmap, gfx, tileno, color, flipx, flipy,
				sx + 8 * flipx, sy + 8 * flipy, cliprect, TRANSPARENCY_PEN, 0);

			drawgfx(bitmap, gfx, tileno + 1, color, flipx, flipy,
				sx + 8 - 8 * flipx, sy + 8 * flipy, cliprect, TRANSPARENCY_PEN, 0);

			drawgfx(bitmap, gfx, tileno + 2, color, flipx, flipy,
				sx + 8 * flipx, sy + 8 - 8 * flipy, cliprect, TRANSPARENCY_PEN, 0);

			drawgfx(bitmap, gfx, tileno + 3, color, flipx, flipy,
				sx + 8 - 8 * flipx, sy + 8 - 8 * flipy, cliprect, TRANSPARENCY_PEN, 0);
		}
	}
}

VIDEO_UPDATE(witch)
{
	tilemap_set_scrollx(gfx_tilemap[1], 0, scrollx - 7); /* offset to have it aligned with the sprites */
	tilemap_set_scrolly(gfx_tilemap[1], 0, scrolly + 8);

	tilemap_draw(bitmap, cliprect, gfx_tilemap[1], 0, 0);
	tilemap_draw(bitmap, cliprect, gfx_tilemap[0], 1, 0);
	draw_sprites(bitmap, cliprect);
	tilemap_draw(bitmap, cliprect, gfx_tilemap[0], 0, 0);
}

/* the CPUs access the background layer relative to the current scroll position */
#define FIX_OFFSET() do { \
		offset = (((offset + ((scrolly & 0xf8) << 2)) & 0x3e0) + ((offset + (scrollx >> 3)) & 0x1f) + 32) & 0x3ff; \
} while (0)

static WRITE8_HANDLER(gfx0_vram_w)
{
	gfx_vram[0][offset] = data;
	tilemap_mark_tile_dirty(gfx_tilemap[0], offset);
}

static WRITE8_HANDLER(gfx0_cram_w)
{
	gfx_cram[0][offset] = data;
	tilemap_mark_tile_dirty(gfx_tilemap[0], offset);
}

static WRITE8_HANDLER(gfx1_vram_w)
{
	FIX_OFFSET();
	gfx_vram[1][offset] = data;
	tilemap_mark_tile_dirty(gfx_tilemap[1], offset);
}

static WRITE8_HANDLER(gfx1_cram_w)
{
	FIX_OFFSET();
	gfx_cram[1][offset] = data;
	tilemap_mark_tile_dirty(gfx_tilemap[1], offset);
}

static READ8_HANDLER(gfx1_vram_r)
{
	FIX_OFFSET();
	return gfx_vram[1][offset];
}

static READ8_HANDLER(gfx1_cram_r)
{
	FIX_OFFSET();
	return gfx_cram[1][offset];
}

static READ8_HANDLER(a000_r)
{
	switch (reg_a002 & 0x3f) {
	case 0x3b :
		return readinputportbytag("UNK"); /* bet10 / pay out */
	case 0x3e :
		return readinputportbytag("INPUTS"); /* TODO : trace f564 */
	case 0x3d :
		return readinputportbytag("A005");
	default :
		return 0xff;
	}
}

static READ8_HANDLER(unk_r)
{
	return readinputportbytag("UNK");
}

static READ8_HANDLER(a004_r)
{
	return readinputportbytag("A004");
}

static READ8_HANDLER(a005_r)
{
	return readinputportbytag("A005");
}

static WRITE8_HANDLER(a002_w)
{
	/* A002 bit 7&6 = bank ???? */
	reg_a002 = data;

	memory_set_bank(1, (data >> 6) & 3);
}

static WRITE8_HANDLER(a006_w)
{
	/* don't write when zeroed on reset */
	if (data == 0)
		return;

	ticket_dispenser_w(0, ((!((data >> 1) & 1)) ^ motor_active) ? 0x80 : 0x00);

	/* TODO: Bit 3 = Attendant Pay */

	coin_counter_w(2, !((data >> 5) & 1)); /* key in counter */
	coin_counter_w(0, !((data >> 6) & 1)); /* coin in counter */
}

static READ8_HANDLER(ppi0_r)
{
	return ppi8255_r(0, offset);
}

static WRITE8_HANDLER(ppi0_w)
{
	ppi8255_w(0, offset, data);
}

static READ8_HANDLER(ppi1_r)
{
	return ppi8255_r(1, offset);
}

static WRITE8_HANDLER(ppi1_w)
{
	ppi8255_w(1, offset, data);
}

static READ8_HANDLER(service_r)
{
	UINT8 data = readinputportbytag("SERVICE");

	/* hopper status line, active low */
	data = (data & ~0x01) | ((ticket_dispenser_r(0) >> 7) & 0x01);

	/*
	 * Without a valid NVRAM the game stops with "RAM ERROR" until Memory Reset is pressed,
	 * so hold it at the first boot. The frame counter is not reset by a soft reset, so a
	 * later reset never clears the NVRAM saved after the initialization.
	 */
	if (nvram_missing && cpu_getcurrentframe() < MEMORY_RESET_FRAMES)
		data &= ~0x08;

	return data;
}

static WRITE8_HANDLER(main_a008_w)
{
	cpunum_set_input_line(0, 0, CLEAR_LINE);
}

static WRITE8_HANDLER(sub_a008_w)
{
	cpunum_set_input_line(1, 0, CLEAR_LINE);
}

static READ8_HANDLER(prot_read_700x)
{
	/*
	 * Code @$21a looks like a simple protection check.
	 *
	 * - write 7,6,0 to $700f
	 * - read 5 bytes from $7000-$7004 (bit 1 of $700d is data "READY" status)
	 *
	 * Data @ $7000 must differ from data @$7001-04.
	 * Otherwise later in game some I/O (controls) reads are skipped.
	 */
	switch (activecpu_get_pc()) {
	case 0x23f :
	case 0x246 :
	case 0x24c :
	case 0x252 :
	case 0x258 :
	case 0x25e :
		return offset; /* enough to pass... */
	}
	return memory_region(REGION_CPU2)[0x7000 + offset];
}

static WRITE8_HANDLER(xscroll_w)
{
	if (scrollx != data) {
		scrollx = data;
		/* the CPU accesses to the tilemap depend on the X scroll, see FIX_OFFSET */
		tilemap_mark_all_tiles_dirty(gfx_tilemap[1]);
	}
}

static WRITE8_HANDLER(yscroll_w)
{
	scrolly = data;
}

/* the whole map is shared by the two CPUs, except the ROM and the IRQ acknowledge */
static ADDRESS_MAP_START(main_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, UNBANKED_SIZE - 1) AM_ROM
	AM_RANGE(UNBANKED_SIZE, 0x7fff) AM_READWRITE(MRA8_BANK1, MWA8_ROM)
	AM_RANGE(0x8000, 0x8000) AM_READWRITE(YM2203_status_port_0_r, YM2203_control_port_0_w)
	AM_RANGE(0x8001, 0x8001) AM_READWRITE(YM2203_read_port_0_r, YM2203_write_port_0_w)
	AM_RANGE(0x8008, 0x8008) AM_READWRITE(YM2203_status_port_1_r, YM2203_control_port_1_w)
	AM_RANGE(0x8009, 0x8009) AM_READWRITE(YM2203_read_port_1_r, YM2203_write_port_1_w)
	AM_RANGE(0x8010, 0x8016) AM_READWRITE(ES8712_status_0_r, ES8712_data_0_w)
	AM_RANGE(0xa000, 0xa003) AM_READWRITE(ppi0_r, ppi0_w)
	AM_RANGE(0xa004, 0xa007) AM_READWRITE(ppi1_r, ppi1_w)
	AM_RANGE(0xa008, 0xa008) AM_WRITE(main_a008_w)
	AM_RANGE(0xa00c, 0xa00c) AM_READ(service_r) /* stats / reset */
	AM_RANGE(0xa00e, 0xa00e) AM_READ(input_port_1_r) /* coins/attendant keys */
	AM_RANGE(0xc000, 0xc3ff) AM_READWRITE(MRA8_RAM, gfx0_vram_w) AM_SHARE(1) AM_BASE(&gfx_vram[0])
	AM_RANGE(0xc400, 0xc7ff) AM_READWRITE(MRA8_RAM, gfx0_cram_w) AM_SHARE(2) AM_BASE(&gfx_cram[0])
	AM_RANGE(0xc800, 0xcbff) AM_READWRITE(gfx1_vram_r, gfx1_vram_w) AM_SHARE(3) AM_BASE(&gfx_vram[1])
	AM_RANGE(0xcc00, 0xcfff) AM_READWRITE(gfx1_cram_r, gfx1_cram_w) AM_SHARE(4) AM_BASE(&gfx_cram[1])
	AM_RANGE(0xd000, 0xdfff) AM_RAM AM_SHARE(5) AM_BASE(&sprite_ram)
	AM_RANGE(0xe000, 0xe7ff) AM_READWRITE(MRA8_RAM, paletteram_xBBBBBGGGGGRRRRR_split1_w) AM_SHARE(6) AM_BASE(&paletteram)
	AM_RANGE(0xe800, 0xefff) AM_READWRITE(MRA8_RAM, paletteram_xBBBBBGGGGGRRRRR_split2_w) AM_SHARE(7) AM_BASE(&paletteram_2)
	AM_RANGE(0xf000, 0xf0ff) AM_RAM AM_SHARE(8)
	AM_RANGE(0xf100, 0xf1ff) AM_RAM AM_SHARE(9) AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0xf200, 0xffff) AM_RAM AM_SHARE(10)
ADDRESS_MAP_END

static ADDRESS_MAP_START(sub_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x6fff) AM_ROM
	AM_RANGE(0x7000, 0x700f) AM_READWRITE(prot_read_700x, MWA8_ROM)
	AM_RANGE(0x7010, 0x7fff) AM_ROM
	AM_RANGE(0x8000, 0x8000) AM_READWRITE(YM2203_status_port_0_r, YM2203_control_port_0_w)
	AM_RANGE(0x8001, 0x8001) AM_READWRITE(YM2203_read_port_0_r, YM2203_write_port_0_w)
	AM_RANGE(0x8008, 0x8008) AM_READWRITE(YM2203_status_port_1_r, YM2203_control_port_1_w)
	AM_RANGE(0x8009, 0x8009) AM_READWRITE(YM2203_read_port_1_r, YM2203_write_port_1_w)
	AM_RANGE(0x8010, 0x8016) AM_READWRITE(ES8712_status_0_r, ES8712_data_0_w)
	AM_RANGE(0xa000, 0xa003) AM_READWRITE(ppi0_r, ppi0_w)
	AM_RANGE(0xa004, 0xa007) AM_READWRITE(ppi1_r, ppi1_w)
	AM_RANGE(0xa008, 0xa008) AM_WRITE(sub_a008_w)
	AM_RANGE(0xa00c, 0xa00c) AM_READ(service_r) /* stats / reset */
	AM_RANGE(0xa00e, 0xa00e) AM_READ(input_port_1_r) /* coins/attendant keys */
	AM_RANGE(0xc000, 0xc3ff) AM_READWRITE(MRA8_RAM, gfx0_vram_w) AM_SHARE(1)
	AM_RANGE(0xc400, 0xc7ff) AM_READWRITE(MRA8_RAM, gfx0_cram_w) AM_SHARE(2)
	AM_RANGE(0xc800, 0xcbff) AM_READWRITE(gfx1_vram_r, gfx1_vram_w) AM_SHARE(3)
	AM_RANGE(0xcc00, 0xcfff) AM_READWRITE(gfx1_cram_r, gfx1_cram_w) AM_SHARE(4)
	AM_RANGE(0xd000, 0xdfff) AM_RAM AM_SHARE(5)
	AM_RANGE(0xe000, 0xe7ff) AM_READWRITE(MRA8_RAM, paletteram_xBBBBBGGGGGRRRRR_split1_w) AM_SHARE(6)
	AM_RANGE(0xe800, 0xefff) AM_READWRITE(MRA8_RAM, paletteram_xBBBBBGGGGGRRRRR_split2_w) AM_SHARE(7)
	AM_RANGE(0xf000, 0xf0ff) AM_RAM AM_SHARE(8)
	AM_RANGE(0xf100, 0xf1ff) AM_RAM AM_SHARE(9)
	AM_RANGE(0xf200, 0xffff) AM_RAM AM_SHARE(10)
ADDRESS_MAP_END

INPUT_PORTS_START(witch)
	PORT_START_TAG("SERVICE")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SPECIAL) /* hopper */
	PORT_BIT(0x06, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_SERVICE3) PORT_NAME("Memory Reset")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_SERVICE1) PORT_NAME("Book") /* IPT_GAMBLE_BOOK in MAME */
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("COINS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Key In") PORT_CODE(KEYCODE_Q) /* IPT_GAMBLE_KEYIN in MAME */
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Attendant Pay") PORT_CODE(KEYCODE_W) /* IPT_GAMBLE_KEYOUT in MAME */
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0xf0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("UNK") /* Not a DSW */
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Payout 2")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Payout") PORT_CODE(KEYCODE_I) /* IPT_GAMBLE_PAYOUT in MAME */
	PORT_BIT(0xfc, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("INPUTS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Left Flipper")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Big") PORT_CODE(KEYCODE_A) /* IPT_GAMBLE_HIGH in MAME */
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Small") PORT_CODE(KEYCODE_S) /* IPT_GAMBLE_LOW in MAME */
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Take") PORT_CODE(KEYCODE_4) /* IPT_GAMBLE_TAKE in MAME */
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Double Up") PORT_CODE(KEYCODE_3) /* IPT_GAMBLE_D_UP in MAME */
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Bet") PORT_CODE(KEYCODE_M) /* IPT_GAMBLE_BET in MAME */
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Right Flipper")

	/*
	 * F180 kkkbbppp ; Read onPORT 0xA005
	 *  ppp  = PAY OUT | 60 ; 65 ; 70 ; 75 ; 80 ; 85 ; 90 ; 95
	 *  bb   = MAX BET | 20 ; 30 ; 40 ; 60
	 *  kkk  = KEY IN  | 1-10 ; 1-20 ; 1-40 ; 1-50 ; 1-100 ; 1-200 ; 1-250 ; 1-500
	 */
	PORT_START_TAG("A005") /* DSW "SW2" */
	PORT_DIPNAME(0x07, 0x07, "Pay Out") PORT_DIPLOCATION("SW2:1,2,3")
	PORT_DIPSETTING(0x07, "60")
	PORT_DIPSETTING(0x06, "65")
	PORT_DIPSETTING(0x05, "70")
	PORT_DIPSETTING(0x04, "75")
	PORT_DIPSETTING(0x03, "80")
	PORT_DIPSETTING(0x02, "85")
	PORT_DIPSETTING(0x01, "90")
	PORT_DIPSETTING(0x00, "95")
	PORT_DIPNAME(0x18, 0x00, "Max Bet") PORT_DIPLOCATION("SW2:4,5")
	PORT_DIPSETTING(0x18, "20")
	PORT_DIPSETTING(0x10, "30")
	PORT_DIPSETTING(0x08, "40")
	PORT_DIPSETTING(0x00, "60")
	PORT_DIPNAME(0xe0, 0xe0, "Key In") PORT_DIPLOCATION("SW2:6,7,8")
	PORT_DIPSETTING(0xE0, "1-10")
	PORT_DIPSETTING(0xC0, "1-20")
	PORT_DIPSETTING(0xA0, "1-40")
	PORT_DIPSETTING(0x80, "1-50")
	PORT_DIPSETTING(0x60, "1-100")
	PORT_DIPSETTING(0x40, "1-200")
	PORT_DIPSETTING(0x20, "1-250")
	PORT_DIPSETTING(0x00, "1-500")

	/*
	 * f181   : ccccxxxd ; Read onPORT 0xA004
	 *  d    = DOUBLE UP | ON ; OFF
	 *  cccc = COIN IN1 | 1-1 ; 1-2 ; 1-3 ; 1-4 ; 1-5 ; 1-6 ; 1-7 ; 1-8 ; 1-9 ; 1-10 ; 1-15 ; 1-20 ; 1-25 ; 1-30 ; 1-40 ; 1-50
	 */
	PORT_START_TAG("A004") /* DSW "SW3" Switches 2-4 not defined in manual */
	PORT_DIPNAME(0x01, 0x00, "Double Up") PORT_DIPLOCATION("SW3:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, DEF_STR(Unused)) PORT_DIPLOCATION("SW3:2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, DEF_STR(Unused)) PORT_DIPLOCATION("SW3:3")
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Unused)) PORT_DIPLOCATION("SW3:4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0xf0, 0xf0, "Coin In 1") PORT_DIPLOCATION("SW3:5,6,7,8")
	PORT_DIPSETTING(0xf0, "1-1")
	PORT_DIPSETTING(0xe0, "1-2")
	PORT_DIPSETTING(0xd0, "1-3")
	PORT_DIPSETTING(0xc0, "1-4")
	PORT_DIPSETTING(0xb0, "1-5")
	PORT_DIPSETTING(0xa0, "1-6")
	PORT_DIPSETTING(0x90, "1-7")
	PORT_DIPSETTING(0x80, "1-8")
	PORT_DIPSETTING(0x70, "1-9")
	PORT_DIPSETTING(0x60, "1-10")
	PORT_DIPSETTING(0x50, "1-15")
	PORT_DIPSETTING(0x40, "1-20")
	PORT_DIPSETTING(0x30, "1-25")
	PORT_DIPSETTING(0x20, "1-30")
	PORT_DIPSETTING(0x10, "1-40")
	PORT_DIPSETTING(0x00, "1-50")

	/*
	 * f182   : sttpcccc ; Read onPORT A of YM2203 @ 0x8001
	 *  cccc = COIN IN2 | 1-1 ; 1-2 ; 1-3 ; 1-4 ; 1-5 ; 1-6 ; 1-7 ; 1-8 ; 1-9 ; 1-10 ; 2-1 ; 3-1 ; 4-1 ; 5-1 ; 6-1 ; 10-1
	 *  p    = PAYOUT SWITCH | ON ; OFF
	 *  tt   = TIME | 40 ; 45 ; 50 ; 55
	 *  s    = DEMO SOUND | ON ; OFF
	 */
	PORT_START_TAG("YM_PortA") /* DSW "SW4" */
	PORT_DIPNAME(0x0f, 0x0f, "Coin In 2") PORT_DIPLOCATION("SW4:1,2,3,4")
	PORT_DIPSETTING(0x0f, "1-1")
	PORT_DIPSETTING(0x0e, "1-2")
	PORT_DIPSETTING(0x0d, "1-3")
	PORT_DIPSETTING(0x0c, "1-4")
	PORT_DIPSETTING(0x0b, "1-5")
	PORT_DIPSETTING(0x0a, "1-6")
	PORT_DIPSETTING(0x09, "1-7")
	PORT_DIPSETTING(0x08, "1-8")
	PORT_DIPSETTING(0x07, "1-9")
	PORT_DIPSETTING(0x06, "1-10")
	PORT_DIPSETTING(0x05, "2-1")
	PORT_DIPSETTING(0x04, "3-1")
	PORT_DIPSETTING(0x03, "4-1")
	PORT_DIPSETTING(0x02, "5-1")
	PORT_DIPSETTING(0x01, "6-1")
	PORT_DIPSETTING(0x00, "10-1")
	PORT_DIPNAME(0x10, 0x00, "Payout Switch") PORT_DIPLOCATION("SW4:5")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x60, 0x00, "Time") PORT_DIPLOCATION("SW4:6,7")
	PORT_DIPSETTING(0x60, "40")
	PORT_DIPSETTING(0x40, "45")
	PORT_DIPSETTING(0x20, "50")
	PORT_DIPSETTING(0x00, "55")
	PORT_DIPNAME(0x80, 0x00, DEF_STR(Demo_Sounds)) PORT_DIPLOCATION("SW4:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	/*
	 * f183 : xxxxhllb ; Read onPORT B of YM2203 @ 0x8001
	 *  b    = AUTO BET | ON ; OFF
	 *  ll   = GAME LIMIT | 500 ; 1000 ; 5000 ; 990000
	 *  h    = HOPPER ACTIVE | LOW ; HIGH
	 */
	PORT_START_TAG("YM_PortB") /* DSW "SW5" Switches 5, 6 & 8 undefined in manual */
	PORT_DIPNAME(0x01, 0x01, "Auto Bet") PORT_DIPLOCATION("SW5:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x06, 0x06, "Game Limit") PORT_DIPLOCATION("SW5:2,3")
	PORT_DIPSETTING(0x06, "500")
	PORT_DIPSETTING(0x04, "1000")
	PORT_DIPSETTING(0x02, "5000")
	PORT_DIPSETTING(0x00, "990000") /* 10000 as defined in the Excellent System version manual */
	PORT_DIPNAME(0x08, 0x08, "Hopper Active") PORT_DIPLOCATION("SW5:4")
	PORT_DIPSETTING(0x08, DEF_STR(Low))
	PORT_DIPSETTING(0x00, DEF_STR(High))
	PORT_DIPNAME(0x10, 0x10, DEF_STR(Unused)) PORT_DIPLOCATION("SW5:5")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, DEF_STR(Unused)) PORT_DIPLOCATION("SW5:6")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x00, "Unknown Use") PORT_DIPLOCATION("SW5:7") /* As defined in the Excellent System version manual */
	PORT_DIPSETTING(0x40, "Matrix")
	PORT_DIPSETTING(0x00, "Straight (Normal)")
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Unused)) PORT_DIPLOCATION("SW5:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
INPUT_PORTS_END

static const gfx_layout tiles8x8_layout =
{
	8, 8,
	RGN_FRAC(1, 2),
	4,
	{ 0, 1, 2, 3 },
	{ 0, 4, RGN_FRAC(1, 2) + 0, RGN_FRAC(1, 2) + 4, 8, 12, RGN_FRAC(1, 2) + 8, RGN_FRAC(1, 2) + 12 },
	{ 0 * 16, 1 * 16, 2 * 16, 3 * 16, 4 * 16, 5 * 16, 6 * 16, 7 * 16 },
	16 * 8
};

static const gfx_decode gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0, &tiles8x8_layout, 0, 16 },
	{ REGION_GFX2, 0, &tiles8x8_layout, 0, 16 },
	{ -1 }
};

static READ8_HANDLER(ym_porta_r)
{
	return readinputportbytag("YM_PortA");
}

static READ8_HANDLER(ym_portb_r)
{
	return readinputportbytag("YM_PortB");
}

static struct YM2203interface ym2203_interface_0 =
{
	ym_porta_r,
	ym_portb_r,
	0,
	0
};

static struct YM2203interface ym2203_interface_1 =
{
	0,
	0,
	xscroll_w,
	yscroll_w
};

/* 82C255 (actual chip on PCB) is equivalent to two 8255s */
static ppi8255_interface ppi8255_intf =
{
	2,
	{ a000_r, a004_r },
	{ unk_r, a005_r },
	{ 0, 0 },
	{ 0, 0 },
	{ 0, 0 },
	{ a002_w, a006_w }
};

static NVRAM_HANDLER(witch)
{
	nvram_handler_generic_0fill(file, read_or_write);

	if (!read_or_write)
		nvram_missing = nvram_get_size(file, "nvram") != generic_nvram_size;
}

static MACHINE_RESET(witch)
{
	ppi8255_init(&ppi8255_intf);

	/* Keep track of the "Hopper Active" DSW value because the program will use it */
	motor_active = (readinputportbytag("YM_PortB") & 0x08) ? 0 : 1;
}

static MACHINE_DRIVER_START(witch)
	/* basic machine hardware */
	MDRV_CPU_ADD(Z80, 12000000 / 4) /* 3 MHz */
	MDRV_CPU_PROGRAM_MAP(main_map, 0)
	MDRV_CPU_VBLANK_INT(irq0_line_assert, 1)

	MDRV_CPU_ADD(Z80, 12000000 / 4) /* 3 MHz */
	MDRV_CPU_PROGRAM_MAP(sub_map, 0)
	MDRV_CPU_VBLANK_INT(irq0_line_assert, 1)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(0)
	MDRV_INTERLEAVE(100) /* 6000 Hz, as the maximum quantum of MAME */

	MDRV_MACHINE_RESET(witch)
	MDRV_NVRAM_HANDLER(witch)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(256, 256)
	MDRV_VISIBLE_AREA(8, 256 - 1 - 8, 8 * 4, 256 - 8 * 4 - 1)
	MDRV_GFXDECODE(gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(0x800)

	MDRV_VIDEO_START(witch)
	MDRV_VIDEO_UPDATE(witch)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(ES8712, 384000 / 48) /* MSM5202 at 384 kHz, 8 kHz sample rate */
	MDRV_SOUND_CONFIG(es8712_interface_region_1)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 1.0)

	MDRV_SOUND_ADD(YM2203, 12000000 / 4) /* 3 MHz */
	MDRV_SOUND_CONFIG(ym2203_interface_0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.5)

	MDRV_SOUND_ADD(YM2203, 12000000 / 4) /* 3 MHz */
	MDRV_SOUND_CONFIG(ym2203_interface_1)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.5)
MACHINE_DRIVER_END

ROM_START(witch)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("u_5b.u5", 0x00000, 0x20000, CRC(5c9f685a) SHA1(b75950048009ffb8c3b356592b1c69f905a1a2bd))

	ROM_REGION(0x10000, REGION_CPU2, 0)
	ROM_LOAD("6.s6", 0x00000, 0x08000, CRC(82460b82) SHA1(d85a9d77edaa67dfab8ff6ac4cb6273f0904b3c0))

	ROM_REGION(0x20000, REGION_GFX1, 0)
	ROM_LOAD("3.u3", 0x00000, 0x20000, CRC(7007ced4) SHA1(6a0aac3ff9a4d5360c8ba1142f010add1b430ada))

	ROM_REGION(0x40000, REGION_GFX2, 0)
	ROM_LOAD("5.a1", 0x00000, 0x40000, CRC(fc37a9c2) SHA1(940d8c53d47eaa93a85a91e4ecb92fc4912d331d))

	ROM_REGION(0x40000, REGION_SOUND1, 0)
	ROM_LOAD("1.v10", 0x00000, 0x40000, CRC(62e42371) SHA1(5042abc2176d0c35fd6b698eca4145f93b0a3944))

	ROM_REGION(0x100, REGION_PROMS, 0)
	ROM_LOAD("tbp24s10n.10k", 0x000, 0x100, CRC(ee7b9d8f) SHA1(3a7b75befab83bc37e4e403ad3632841c2d37707)) /* Currently unused, unknown use */
ROM_END

/* Witch (with ranking) */
ROM_START(witchb)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("x.u5", 0x00000, 0x20000, CRC(d0818777) SHA1(a6232fef84bec3cfb4a6122a48e96e7b7950e013))

	ROM_REGION(0x10000, REGION_CPU2, 0)
	ROM_LOAD("6.s6", 0x00000, 0x08000, CRC(82460b82) SHA1(d85a9d77edaa67dfab8ff6ac4cb6273f0904b3c0))

	ROM_REGION(0x20000, REGION_GFX1, 0)
	ROM_LOAD("3.u3", 0x00000, 0x20000, CRC(7007ced4) SHA1(6a0aac3ff9a4d5360c8ba1142f010add1b430ada))

	ROM_REGION(0x40000, REGION_GFX2, 0)
	ROM_LOAD("5.a1", 0x00000, 0x40000, CRC(fc37a9c2) SHA1(940d8c53d47eaa93a85a91e4ecb92fc4912d331d))

	ROM_REGION(0x40000, REGION_SOUND1, 0)
	ROM_LOAD("1.v10", 0x00000, 0x40000, CRC(62e42371) SHA1(5042abc2176d0c35fd6b698eca4145f93b0a3944))

	ROM_REGION(0x100, REGION_PROMS, 0)
	ROM_LOAD("tbp24s10n.10k", 0x000, 0x100, CRC(ee7b9d8f) SHA1(3a7b75befab83bc37e4e403ad3632841c2d37707)) /* Currently unused, unknown use */
ROM_END

/* this set has (c)1992 Sega / Vic Tokai in the ROMs */
ROM_START(witchs)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("rom.u5", 0x00000, 0x20000, CRC(348fccb8) SHA1(947defd86c4a597fbfb9327eec4903aa779b3788))

	ROM_REGION(0x10000, REGION_CPU2, 0)
	ROM_LOAD("6.s6", 0x00000, 0x08000, CRC(82460b82) SHA1(d85a9d77edaa67dfab8ff6ac4cb6273f0904b3c0)) /* Same data as the Witch set */

	ROM_REGION(0x20000, REGION_GFX1, 0)
	ROM_LOAD("3.u3", 0x00000, 0x20000, CRC(7007ced4) SHA1(6a0aac3ff9a4d5360c8ba1142f010add1b430ada)) /* Same data as the Witch set */

	ROM_REGION(0x40000, REGION_GFX2, 0)
	ROM_LOAD("rom.a1", 0x00000, 0x40000, CRC(512300a5) SHA1(1e9ba58d1ddbfb8276c68f6d5c3591e6b77abf21))

	ROM_REGION(0x40000, REGION_SOUND1, 0)
	ROM_LOAD("1.v10", 0x00000, 0x40000, CRC(62e42371) SHA1(5042abc2176d0c35fd6b698eca4145f93b0a3944)) /* Same data as the Witch set */

	ROM_REGION(0x100, REGION_PROMS, 0)
	ROM_LOAD("tbp24s10n.10k", 0x000, 0x100, CRC(ee7b9d8f) SHA1(3a7b75befab83bc37e4e403ad3632841c2d37707)) /* Currently unused, unknown use */
ROM_END

/* Licensed for Korea */
ROM_START(witchstar)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("7_excellent.u5", 0x00000, 0x20000, CRC(303c3a6d) SHA1(38983b0925d2a018b6718b3af5e95cf91b1850d6))

	ROM_REGION(0x10000, REGION_CPU2, 0)
	ROM_LOAD("8_excellent.s6", 0x00000, 0x08000, CRC(82460b82) SHA1(d85a9d77edaa67dfab8ff6ac4cb6273f0904b3c0)) /* Same data as the Witch set */

	ROM_REGION(0x20000, REGION_GFX1, 0)
	ROM_LOAD("6_excellent.u3", 0x00000, 0x20000, CRC(7007ced4) SHA1(6a0aac3ff9a4d5360c8ba1142f010add1b430ada)) /* Same data as the Witch set */

	ROM_REGION(0x40000, REGION_GFX2, 0)
	ROM_LOAD("5_excellent.a1", 0x00000, 0x40000, CRC(257dc030) SHA1(ada08c3f8e93fd00d4ec7d152cdcf49c130be08e))

	ROM_REGION(0x40000, REGION_SOUND1, 0)
	ROM_LOAD("9_excellent.v10", 0x00000, 0x40000, CRC(62e42371) SHA1(5042abc2176d0c35fd6b698eca4145f93b0a3944)) /* Same data as the Witch set */

	ROM_REGION(0x100, REGION_PROMS, 0)
	ROM_LOAD("tbp24s10n.10k", 0x000, 0x100, CRC(ee7b9d8f) SHA1(3a7b75befab83bc37e4e403ad3632841c2d37707)) /* Currently unused, unknown use */
ROM_END

/* Licensed for Netherlands? */
ROM_START(pbchmp95)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("3.bin", 0x00000, 0x20000, CRC(e881aa05) SHA1(10d259396cac4b9a1b72c262c11ffa5efbdac433))

	ROM_REGION(0x10000, REGION_CPU2, 0)
	ROM_LOAD("4.bin", 0x00000, 0x08000, CRC(82460b82) SHA1(d85a9d77edaa67dfab8ff6ac4cb6273f0904b3c0)) /* Same data as the Witch set */

	ROM_REGION(0x20000, REGION_GFX1, 0)
	ROM_LOAD("2.bin", 0x00000, 0x20000, CRC(7007ced4) SHA1(6a0aac3ff9a4d5360c8ba1142f010add1b430ada)) /* Same data as the Witch set */

	ROM_REGION(0x40000, REGION_GFX2, 0)
	ROM_LOAD("1.bin", 0x00000, 0x40000, CRC(f6cf7ed6) SHA1(327580a17eb2740fad974a01d97dad0a4bef9881))

	ROM_REGION(0x40000, REGION_SOUND1, 0)
	ROM_LOAD("5.bin", 0x00000, 0x40000, CRC(62e42371) SHA1(5042abc2176d0c35fd6b698eca4145f93b0a3944)) /* Same data as the Witch set */

	ROM_REGION(0x100, REGION_PROMS, 0)
	ROM_LOAD("tbp24s10n.10k", 0x000, 0x100, CRC(ee7b9d8f) SHA1(3a7b75befab83bc37e4e403ad3632841c2d37707)) /* Currently unused, unknown use */
ROM_END

DRIVER_INIT(witch)
{
	/* the banked window starts after the unbanked area, in every 32 KB page of the ROM */
	memory_configure_bank(1, 0, 4, memory_region(REGION_CPU1) + UNBANKED_SIZE, 0x8000);
	memory_set_bank(1, 0);

	ticket_dispenser_init(50, TICKET_MOTOR_ACTIVE_HIGH, TICKET_STATUS_ACTIVE_LOW);
}

GAME(1992, witch, 0, witch, witch, witch, ROT0, "Vic Tokai (Excellent System license)", "Witch", GAME_SUPPORTS_SAVE)
GAME(1992, witchb, witch, witch, witch, witch, ROT0, "Vic Tokai (Excellent System license)", "Witch (with ranking)", GAME_SUPPORTS_SAVE)
GAME(1992, witchs, witch, witch, witch, witch, ROT0, "Vic Tokai (Sega license)", "Witch (Sega license)", GAME_SUPPORTS_SAVE)
GAME(1994, witchstar, witch, witch, witch, witch, ROT0, "Fovis Korea Co. Ltd.", "Witch Star", GAME_SUPPORTS_SAVE)
GAME(1995, pbchmp95, witch, witch, witch, witch, ROT0, "Veltmeijer Automaten", "Pinball Champ '95", GAME_SUPPORTS_SAVE)

