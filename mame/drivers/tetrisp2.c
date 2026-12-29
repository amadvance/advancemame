// license:BSD-3-Clause
// copyright-holders:Luca Elia
/*
 *                               -= Tetris Plus 2 =-
 *
 *                     driver by   Luca Elia (l.elia@tin.it)
 *
 * Main  CPU    :  TMP68HC000P-12
 *
 * Video Chips  :  SS91022-03 9428XX001
 *                 GS91022-04 9721PD008
 *                 SS91022-05 9347EX002
 *                 GS91022-05 048 9726HX002
 *
 * Sound Chips  :  Yamaha YMZ280B-F
 *
 * Other        :  XILINX XC5210 PQ240C X68710M AKJ9544
 *                 XC7336 PC44ACK9633 A63458A
 *                 NVRAM
 *
 * To Do:
 *
 * -   There is a 3rd unimplemented layer capable of rotation (not used by
 *     the game, can be tested in service mode).
 * -   Priority RAM is not taken into account.
 * -   The video system on this hardware is almost the same as the MegaSystem 32 board
 *
 * Notes:
 *
 * -   The Japan set doesn't seem to have (or use) NVRAM. I can't enter
 *     a test mode or use the service coin either !?
 */

#include "driver.h"
#include "sound/ymz280b.h"

UINT16 tetrisp2_systemregs[0x10];

/* Variables defined in vidhrdw: */

extern UINT16* tetrisp2_vram_bg, * tetrisp2_scroll_bg;
extern UINT16* tetrisp2_vram_fg, * tetrisp2_scroll_fg;
extern UINT16* tetrisp2_vram_rot, * tetrisp2_rotregs;

extern UINT16* tetrisp2_priority;

/* Functions defined in vidhrdw: */

WRITE16_HANDLER(tetrisp2_palette_w);
READ16_HANDLER(tetrisp2_priority_r);
WRITE16_HANDLER(tetrisp2_priority_w);

WRITE16_HANDLER(tetrisp2_vram_bg_w);
WRITE16_HANDLER(tetrisp2_vram_fg_w);
WRITE16_HANDLER(tetrisp2_vram_rot_w);

VIDEO_START(tetrisp2);
VIDEO_UPDATE(tetrisp2);

static WRITE16_HANDLER(tetrisp2_systemregs_w)
{
	if (ACCESSING_LSB) {
		tetrisp2_systemregs[offset] = data;
	}
}

static READ16_HANDLER(tetrisp2_sound_r)
{
	return YMZ280B_status_0_r(offset);
}

static WRITE16_HANDLER(tetrisp2_sound_w)
{
	if (ACCESSING_LSB) {
		if (offset) YMZ280B_data_0_w(offset, data & 0xff);
		else YMZ280B_register_0_w(offset, data & 0xff);
	}
}

static READ16_HANDLER(tetrisp2_ip_1_word_r)
{
	return (readinputportbytag("IN1") & 0xfcff) |
		(mame_rand() & ~0xfcff) |
		(1 << (8 + (mame_rand() & 1)));
}

static UINT16* tetrisp2_nvram;
static size_t tetrisp2_nvram_size;

NVRAM_HANDLER(tetrisp2)
{
	if (read_or_write)
		nvram_write(file, "nvram", tetrisp2_nvram, tetrisp2_nvram_size);
	else {
		if (!nvram_read(file, "nvram", tetrisp2_nvram, tetrisp2_nvram_size)) {
			/* fill in the default values */
			memset(tetrisp2_nvram, 0, tetrisp2_nvram_size);
		}
	}
}

/**
 * The game only ever writes even bytes and reads odd bytes
 */
READ16_HANDLER(tetrisp2_nvram_r)
{
	return ((tetrisp2_nvram[offset] >> 8) & 0x00ff) |
		((tetrisp2_nvram[offset] << 8) & 0xff00);
}

WRITE16_HANDLER(tetrisp2_nvram_w)
{
	COMBINE_DATA(&tetrisp2_nvram[offset]);
}

WRITE16_HANDLER(tetrisp2_coincounter_w)
{
	coin_counter_w(0, (data & 0x0001));
}

static ADDRESS_MAP_START(tetrisp2_readmem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_READ(MRA16_ROM) /* ROM */
	AM_RANGE(0x100000, 0x103fff) AM_READ(MRA16_RAM) /* Object RAM */
	AM_RANGE(0x104000, 0x107fff) AM_READ(MRA16_RAM) /* Spare Object RAM */
	AM_RANGE(0x108000, 0x10ffff) AM_READ(MRA16_RAM) /* Work RAM */
	AM_RANGE(0x200000, 0x23ffff) AM_READ(tetrisp2_priority_r) /* Priority */
	AM_RANGE(0x300000, 0x31ffff) AM_READ(MRA16_RAM) /* Palette */
	AM_RANGE(0x400000, 0x403fff) AM_READ(MRA16_RAM) /* Foreground */
	AM_RANGE(0x404000, 0x407fff) AM_READ(MRA16_RAM) /* Background */
	AM_RANGE(0x408000, 0x409fff) AM_READ(MRA16_RAM) /* ??? */
	AM_RANGE(0x500000, 0x50ffff) AM_READ(MRA16_RAM) /* Line */
	AM_RANGE(0x600000, 0x60ffff) AM_READ(MRA16_RAM) /* Rotation */
	AM_RANGE(0x650000, 0x651fff) AM_READ(MRA16_RAM) /* Rotation (mirror) */
	AM_RANGE(0x800002, 0x800003) AM_READ(tetrisp2_sound_r) /* Sound */
	AM_RANGE(0x900000, 0x903fff) AM_READ(tetrisp2_nvram_r) /* NVRAM */
	AM_RANGE(0x904000, 0x907fff) AM_READ(tetrisp2_nvram_r) /* NVRAM (mirror) */
	AM_RANGE(0xbe0000, 0xbe0001) AM_READ(MRA16_NOP) /* INT-level1 dummy read */
	AM_RANGE(0xbe0002, 0xbe0003) AM_READ(input_port_0_word_r) /* Inputs */
	AM_RANGE(0xbe0004, 0xbe0005) AM_READ(tetrisp2_ip_1_word_r) /* Inputs & protection */
	AM_RANGE(0xbe0008, 0xbe0009) AM_READ(input_port_2_word_r) /* Inputs */
	AM_RANGE(0xbe000a, 0xbe000b) AM_READ(watchdog_reset16_r) /* Watchdog */
ADDRESS_MAP_END

static ADDRESS_MAP_START(tetrisp2_writemem, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_WRITE(MWA16_ROM) /* ROM */
	AM_RANGE(0x100000, 0x103fff) AM_WRITE(MWA16_RAM) AM_BASE(&spriteram16) AM_SIZE(&spriteram_size) /* Object RAM */
	AM_RANGE(0x104000, 0x107fff) AM_WRITE(MWA16_RAM) /* Spare Object RAM */
	AM_RANGE(0x108000, 0x10ffff) AM_WRITE(MWA16_RAM) /* Work RAM */
	AM_RANGE(0x200000, 0x23ffff) AM_WRITE(tetrisp2_priority_w) AM_BASE(&tetrisp2_priority) /* Priority */
	AM_RANGE(0x300000, 0x31ffff) AM_WRITE(tetrisp2_palette_w) AM_BASE(&paletteram16) /* Palette */
	AM_RANGE(0x400000, 0x403fff) AM_WRITE(tetrisp2_vram_fg_w) AM_BASE(&tetrisp2_vram_fg) /* Foreground */
	AM_RANGE(0x404000, 0x407fff) AM_WRITE(tetrisp2_vram_bg_w) AM_BASE(&tetrisp2_vram_bg) /* Background */
	AM_RANGE(0x408000, 0x409fff) AM_WRITE(MWA16_RAM) /* ??? */
	AM_RANGE(0x500000, 0x50ffff) AM_WRITE(MWA16_RAM) /* Line */
	AM_RANGE(0x600000, 0x60ffff) AM_WRITE(tetrisp2_vram_rot_w) AM_BASE(&tetrisp2_vram_rot) /* Rotation */
	AM_RANGE(0x650000, 0x651fff) AM_WRITE(tetrisp2_vram_rot_w) /* Rotation (mirror) */
	AM_RANGE(0x800000, 0x800003) AM_WRITE(tetrisp2_sound_w) /* Sound */
	AM_RANGE(0x900000, 0x903fff) AM_WRITE(tetrisp2_nvram_w) AM_BASE(&tetrisp2_nvram) AM_SIZE(&tetrisp2_nvram_size) /* NVRAM */
	AM_RANGE(0x904000, 0x907fff) AM_WRITE(tetrisp2_nvram_w) /* NVRAM (mirror) */
	AM_RANGE(0xb00000, 0xb00001) AM_WRITE(tetrisp2_coincounter_w) /* Coin Counter */
	AM_RANGE(0xb20000, 0xb20001) AM_WRITE(MWA16_NOP) /* ??? */
	AM_RANGE(0xb40000, 0xb4000b) AM_WRITE(MWA16_RAM) AM_BASE(&tetrisp2_scroll_fg) /* Foreground Scrolling */
	AM_RANGE(0xb40010, 0xb4001b) AM_WRITE(MWA16_RAM) AM_BASE(&tetrisp2_scroll_bg) /* Background Scrolling */
	AM_RANGE(0xb4003e, 0xb4003f) AM_WRITE(MWA16_NOP) /* scr_size */
	AM_RANGE(0xb60000, 0xb6002f) AM_WRITE(MWA16_RAM) AM_BASE(&tetrisp2_rotregs) /* Rotation Registers */
	AM_RANGE(0xba0000, 0xba001f) AM_WRITE(tetrisp2_systemregs_w) /* system param */
	AM_RANGE(0xba001a, 0xba001b) AM_WRITE(MWA16_NOP) /* Lev 4 irq ack */
	AM_RANGE(0xba001e, 0xba001f) AM_WRITE(MWA16_NOP) /* Lev 2 irq ack */
ADDRESS_MAP_END

#define TETPLUS2_COMMON \
	PORT_START_TAG("IN0") /*$be0002.w*/ \
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_PLAYER(1) \
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_PLAYER(1) \
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_PLAYER(1) \
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_PLAYER(1) \
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) \
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1) \
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1) \
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNUSED) \
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_PLAYER(2) \
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_PLAYER(2) \
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_PLAYER(2) \
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_PLAYER(2) \
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) \
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) \
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2) \
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNUSED) \
	PORT_START_TAG("IN1") /*$be0004.w*/ \
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_START1) \
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_START2) \
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_SERVICE1) \
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_COIN1) \
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_COIN2) \
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_SPECIAL) /* ?*/ \
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_SPECIAL) /* ?*/ \
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_UNKNOWN) \
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_UNKNOWN)

INPUT_PORTS_START(tetrisp2)
	TETPLUS2_COMMON

	PORT_START_TAG("IN2") /* $be0008.w */
	PORT_DIPNAME(0x0007, 0x0007, DEF_STR(Coin_A))
	PORT_DIPSETTING(0x0000, DEF_STR(5C_1C))
	PORT_DIPSETTING(0x0001, DEF_STR(4C_1C))
	PORT_DIPSETTING(0x0002, DEF_STR(3C_1C))
	PORT_DIPSETTING(0x0003, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x0007, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x0006, DEF_STR(1C_2C))
	PORT_DIPSETTING(0x0005, DEF_STR(1C_3C))
	PORT_DIPSETTING(0x0004, DEF_STR(1C_4C))
	PORT_DIPNAME(0x0038, 0x0038, DEF_STR(Coin_B))
	PORT_DIPSETTING(0x0000, DEF_STR(5C_1C))
	PORT_DIPSETTING(0x0008, DEF_STR(4C_1C))
	PORT_DIPSETTING(0x0010, DEF_STR(3C_1C))
	PORT_DIPSETTING(0x0018, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x0038, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x0030, DEF_STR(1C_2C))
	PORT_DIPSETTING(0x0028, DEF_STR(1C_3C))
	PORT_DIPSETTING(0x0020, DEF_STR(1C_4C))
	PORT_DIPNAME(0x0040, 0x0040, DEF_STR(Free_Play))
	PORT_DIPSETTING(0x0040, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))
	PORT_SERVICE(0x0080, IP_ACTIVE_LOW)
	PORT_DIPNAME(0x0300, 0x0300, DEF_STR(Difficulty))
	PORT_DIPSETTING(0x0000, DEF_STR(Easy))
	PORT_DIPSETTING(0x0300, DEF_STR(Normal))
	PORT_DIPSETTING(0x0100, DEF_STR(Hard))
	PORT_DIPSETTING(0x0200, DEF_STR(Hardest))
	PORT_DIPNAME(0x0400, 0x0400, "Vs Mode Rounds")
	PORT_DIPSETTING(0x0000, "1")
	PORT_DIPSETTING(0x0400, "3")
	PORT_DIPNAME(0x0800, 0x0000, DEF_STR(Language))
	PORT_DIPSETTING(0x0800, DEF_STR(Japanese))
	PORT_DIPSETTING(0x0000, DEF_STR(English))
	PORT_DIPNAME(0x1000, 0x1000, "F.B.I Logo")
	PORT_DIPSETTING(0x1000, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))
	PORT_DIPNAME(0x2000, 0x2000, "Voice")
	PORT_DIPSETTING(0x0000, DEF_STR(Off))
	PORT_DIPSETTING(0x2000, DEF_STR(On))
	PORT_DIPNAME(0x4000, 0x4000, DEF_STR(Demo_Sounds))
	PORT_DIPSETTING(0x0000, DEF_STR(Off))
	PORT_DIPSETTING(0x4000, DEF_STR(On))
	PORT_DIPNAME(0x8000, 0x8000, DEF_STR(Flip_Screen))
	PORT_DIPSETTING(0x8000, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))

INPUT_PORTS_END

INPUT_PORTS_START(teplus2j)
	TETPLUS2_COMMON

/*
 * The code for checking the "service mode" and "free play" DSWs
 * is (deliberately?) bugged in this set
 */
	PORT_START_TAG("IN2") /* $be0008.w */
	PORT_DIPNAME(0x0007, 0x0007, DEF_STR(Coin_A))
	PORT_DIPSETTING(0x0000, DEF_STR(5C_1C))
	PORT_DIPSETTING(0x0001, DEF_STR(4C_1C))
	PORT_DIPSETTING(0x0002, DEF_STR(3C_1C))
	PORT_DIPSETTING(0x0003, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x0007, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x0006, DEF_STR(1C_2C))
	PORT_DIPSETTING(0x0005, DEF_STR(1C_3C))
	PORT_DIPSETTING(0x0004, DEF_STR(1C_4C))
	PORT_DIPNAME(0x0038, 0x0038, DEF_STR(Coin_B))
	PORT_DIPSETTING(0x0000, DEF_STR(5C_1C))
	PORT_DIPSETTING(0x0008, DEF_STR(4C_1C))
	PORT_DIPSETTING(0x0010, DEF_STR(3C_1C))
	PORT_DIPSETTING(0x0018, DEF_STR(2C_1C))
	PORT_DIPSETTING(0x0038, DEF_STR(1C_1C))
	PORT_DIPSETTING(0x0030, DEF_STR(1C_2C))
	PORT_DIPSETTING(0x0028, DEF_STR(1C_3C))
	PORT_DIPSETTING(0x0020, DEF_STR(1C_4C))
	PORT_DIPNAME(0x0040, 0x0040, "Unknown 1-6")
	PORT_DIPSETTING(0x0040, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))
	PORT_DIPNAME(0x0080, 0x0080, "Unknown 1-7")
	PORT_DIPSETTING(0x0080, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))
	PORT_DIPNAME(0x0300, 0x0300, DEF_STR(Difficulty))
	PORT_DIPSETTING(0x0000, DEF_STR(Easy))
	PORT_DIPSETTING(0x0300, DEF_STR(Normal))
	PORT_DIPSETTING(0x0100, DEF_STR(Hard))
	PORT_DIPSETTING(0x0200, DEF_STR(Hardest))
	PORT_DIPNAME(0x0400, 0x0400, "Vs Mode Rounds")
	PORT_DIPSETTING(0x0000, "1")
	PORT_DIPSETTING(0x0400, "3")
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNUSED) /* Language dip */
	PORT_DIPNAME(0x1000, 0x1000, "Unknown 2-4") /* F.B.I. Logo (in the USA set?) */
	PORT_DIPSETTING(0x1000, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))
	PORT_DIPNAME(0x2000, 0x2000, "Voice")
	PORT_DIPSETTING(0x0000, DEF_STR(Off))
	PORT_DIPSETTING(0x2000, DEF_STR(On))
	PORT_DIPNAME(0x4000, 0x4000, DEF_STR(Demo_Sounds))
	PORT_DIPSETTING(0x0000, DEF_STR(Off))
	PORT_DIPSETTING(0x4000, DEF_STR(On))
	PORT_DIPNAME(0x8000, 0x8000, DEF_STR(Flip_Screen))
	PORT_DIPSETTING(0x8000, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))

INPUT_PORTS_END

/* 8x8x8 tiles */
static const gfx_layout layout_8x8x8 =
{
	8, 8,
	RGN_FRAC(1, 1),
	8,
	{ STEP8(0, 1) },
	{ STEP8(0, 8) },
	{ STEP8(0, 8 * 8) },
	8 * 8 * 8
};

/* 16x16x8 tiles */
static const gfx_layout layout_16x16x8 =
{
	16, 16,
	RGN_FRAC(1, 1),
	8,
	{ STEP8(0, 1) },
	{ STEP16(0, 8) },
	{ STEP16(0, 16 * 8) },
	16 * 16 * 8
};

static const gfx_decode tetrisp2_gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0, &layout_8x8x8, 0x0000, 0x10 }, /* [0] Sprites */
	{ REGION_GFX2, 0, &layout_16x16x8, 0x1000, 0x10 }, /* [1] Background */
	{ REGION_GFX3, 0, &layout_16x16x8, 0x2000, 0x10 }, /* [2] Rotation */
	{ REGION_GFX4, 0, &layout_8x8x8, 0x6000, 0x10 }, /* [3] Foreground */
	{ -1 }
};

static struct YMZ280Binterface ymz280b_intf =
{
	REGION_SOUND1,
	0 /* irq */
};

static MACHINE_DRIVER_START(tetrisp2)

	/* basic machine hardware */
	MDRV_CPU_ADD(M68000, 12000000)
	MDRV_CPU_PROGRAM_MAP(tetrisp2_readmem, tetrisp2_writemem)
	MDRV_CPU_VBLANK_INT(irq2_line_hold, 1)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)

	MDRV_NVRAM_HANDLER(tetrisp2)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(0x140, 0xe0)
	MDRV_VISIBLE_AREA(0, 0x140 - 1, 0, 0xe0 - 1)
	MDRV_GFXDECODE(tetrisp2_gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(0x8000)

	MDRV_VIDEO_START(tetrisp2)
	MDRV_VIDEO_UPDATE(tetrisp2)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(YMZ280B, 16934400)
	MDRV_SOUND_CONFIG(ymz280b_intf)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

/*
 *                                 Tetris Plus 2
 *
 * (C) Jaleco 1996
 *
 * TP-97222
 * 96019 EB-00-20117-0
 * MDK332V-0
 *
 * BRIEF HARDWARE OVERVIEW
 *
 * Toshiba TMP68HC000P-12
 * Yamaha YMZ280B-F
 * OSC: 12.000MHz, 48.000MHz, 16.9344MHz
 *
 * Listing of custom chips. (Some on scan are hard to read).
 *
 * IC38    JALECO SS91022-03 9428XX001
 * IC31    JALECO SS91022-05 9347EX002
 * IC32    JALECO GS91022-05    048  9726HX002
 * IC30    JALECO GS91022-04 9721PD008
 * IC39    XILINX XC5210 PQ240C X68710M AKJ9544
 * IC49    XILINX XC7336 PC44ACK9633 A63458A
 */

ROM_START(tetrisp2)

	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68000 Code */
	ROM_LOAD16_BYTE("tet2_4_ver2.8.ic59", 0x000000, 0x080000, CRC(e67f9c51) SHA1(d8b2937699d648267b163c7c3f591426877f3701))
	ROM_LOAD16_BYTE("tet2_1_ver2.8.ic65", 0x000001, 0x080000, CRC(5020a4ed) SHA1(9c0f02fe3700761771ac026a2e375144e86e5eb7))

	ROM_REGION(0x800000, REGION_GFX1, ROMREGION_DISPOSE) /* 8x8x8 (Sprites) */
	ROM_LOAD32_WORD("96019-01.9", 0x000000, 0x400000, CRC(06f7dc64) SHA1(722c51b707b9854c0293afdff18b27ec7cae6719))
	ROM_LOAD32_WORD("96019-02.8", 0x000002, 0x400000, CRC(3e613bed) SHA1(038b5e43fa3d69654107c8093126eeb2e8fa4ddc))
	/*
	 * If t2p_m01&2 from this board were correctly read, since they
	 * hold the same data of the above but with swapped halves, it
	 * means they had to invert the top bit of the "page select"
	 * register in the sprite's hardware on this board!
	 */

	ROM_REGION(0x800000, REGION_GFX2, ROMREGION_DISPOSE) /* 16x16x8 (Background) */
	ROM_LOAD("96019-06.13", 0x000000, 0x400000, CRC(16f7093c) SHA1(2be77c6a692c5d762f5553ae24e8c415ab194cc6))
	ROM_LOAD("96019-04.6", 0x400000, 0x100000, CRC(b849dec9) SHA1(fa7ac00fbe587a74c3fb8c74a0f91f7afeb8682f))

	ROM_REGION(0x100000, REGION_GFX3, ROMREGION_DISPOSE) /* 16x16x8 (Rotation) */
	ROM_LOAD("96019-04.6", 0x000000, 0x100000, CRC(b849dec9) SHA1(fa7ac00fbe587a74c3fb8c74a0f91f7afeb8682f))

	ROM_REGION(0x080000, REGION_GFX4, ROMREGION_DISPOSE) /* 8x8x8 (Foreground) */
	ROM_LOAD("tetp2-10.ic27", 0x000000, 0x080000, CRC(34dd1bad) SHA1(9bdf1dde11f82839676400de5dd7acb06ea8cdb2)) /* 11111xxxxxxxxxxxxxx = 0xFF */

	ROM_REGION(0x400000, REGION_SOUND1, 0) /* Samples */
	ROM_LOAD("96019-07.7", 0x000000, 0x400000, CRC(a8a61954) SHA1(86c3db10b348ba1f44ff696877b8b20845fa53de))

ROM_END

/*
 *                             Tetris Plus 2 (Japan)
 *
 * (c)1997 Jaleco / The Tetris Company
 *
 * TP-97222
 * 96019 EB-00-20117-0
 *
 * CPU:    68000-12
 * Sound:  YMZ280B-F
 * OSC:    12.000MHz
 *         48.0000MHz
 *         16.9344MHz
 *
 * Custom: SS91022-03
 *         GS91022-04
 *         GS91022-05
 *         SS91022-05
 */

ROM_START(tetrisp2j)

	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68000 Code */
	ROM_LOAD16_BYTE("tet2_4_ver2.2.ic59", 0x000000, 0x080000, CRC(5bfa32c8) SHA1(55fb2872695fcfbad13f5c0723302e72da69e44a)) /* v2.2 */
	ROM_LOAD16_BYTE("tet2_1_ver2.2.ic65", 0x000001, 0x080000, CRC(919116d0) SHA1(3e1c0fd4c9175b2900a4717fbb9e8b591c5f534d))

	ROM_REGION(0x800000, REGION_GFX1, ROMREGION_DISPOSE) /* 8x8x8 (Sprites) */
	ROM_LOAD32_WORD("96019-01.9", 0x000000, 0x400000, CRC(06f7dc64) SHA1(722c51b707b9854c0293afdff18b27ec7cae6719))
	ROM_LOAD32_WORD("96019-02.8", 0x000002, 0x400000, CRC(3e613bed) SHA1(038b5e43fa3d69654107c8093126eeb2e8fa4ddc))

	ROM_REGION(0x400000, REGION_GFX2, ROMREGION_DISPOSE) /* 16x16x8 (Background) */
	ROM_LOAD("96019-06.13", 0x000000, 0x400000, CRC(16f7093c) SHA1(2be77c6a692c5d762f5553ae24e8c415ab194cc6))

	ROM_REGION(0x100000, REGION_GFX3, ROMREGION_DISPOSE) /* 16x16x8 (Rotation) */
	ROM_LOAD("96019-04.6", 0x000000, 0x100000, CRC(b849dec9) SHA1(fa7ac00fbe587a74c3fb8c74a0f91f7afeb8682f))

	ROM_REGION(0x080000, REGION_GFX4, ROMREGION_DISPOSE) /* 8x8x8 (Foreground) */
	ROM_LOAD("tetp2-10.ic27", 0x000000, 0x080000, CRC(34dd1bad) SHA1(9bdf1dde11f82839676400de5dd7acb06ea8cdb2)) /* 11111xxxxxxxxxxxxxx = 0xFF */

	ROM_REGION(0x400000, REGION_SOUND1, 0) /* Samples */
	ROM_LOAD("96019-07.7", 0x000000, 0x400000, CRC(a8a61954) SHA1(86c3db10b348ba1f44ff696877b8b20845fa53de))

ROM_END

GAME(1997, tetrisp2, 0, tetrisp2, tetrisp2, 0, ROT0, "Jaleco / The Tetris Company", "Tetris Plus 2 (World, V2.8)", GAME_SUPPORTS_SAVE)
GAME(1997, tetrisp2j, tetrisp2, tetrisp2, teplus2j, 0, ROT0, "Jaleco / The Tetris Company", "Tetris Plus 2 (Japan, V2.2)", GAME_SUPPORTS_SAVE)

