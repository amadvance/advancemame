// license:BSD-3-Clause
// copyright-holders:Philip Bennett
/***************************************************************************

    Super Dead Heat hardware

    driver by Phil Bennett

***************************************************************************/

#include "driver.h"
#include "sound/2203intf.h"
#include "sound/ay8910.h"
#include "sound/dac.h"

static UINT16 *fg_ram[4];
static UINT16 *sprite_ram;
static UINT16 *palette_ram[4];
static tilemap *fg_tilemap[4];
static mame_bitmap *screen_bitmap;
static UINT16 sound_data[4];
static UINT8 sound_status, sub_data, sub_status;
static UINT8 audio_irq[2];

static void update_audio_irq(void)
{
	/* Either FM timer can keep the shared interrupt line asserted. */
	cpunum_set_input_line(1, 0, (audio_irq[0] || audio_irq[1]) ? ASSERT_LINE : CLEAR_LINE);
}

static void ym1_irq(int state)
{
	audio_irq[0] = state;
	update_audio_irq();
}

static void ym2_irq(int state)
{
	audio_irq[1] = state;
	update_audio_irq();
}

static MACHINE_START( spdheat )
{
	state_save_register_global_array(sound_data);
	state_save_register_global(sound_status);
	state_save_register_global(sub_data);
	state_save_register_global(sub_status);
	state_save_register_global_array(audio_irq);
	state_save_register_func_postload(update_audio_irq);
	return 0;
}

static MACHINE_RESET( spdheat )
{
	memset(sound_data, 0, sizeof(sound_data));
	sound_status = 0x0f;
	sub_data = sub_status = 0;
	audio_irq[0] = audio_irq[1] = 0;
	update_audio_irq();
}

static READ16_HANDLER( sound_status_r )
{
	return sound_status;
}

static WRITE16_HANDLER( sound_w )
{
	COMBINE_DATA(&sound_data[offset]);
	sound_status &= ~(1 << offset);
}

static READ8_HANDLER( soundstatus_r )
{
	return sound_status ^ 0x0f;
}

static READ8_HANDLER( sound_r )
{
	sound_status |= 1 << offset;
	return sound_data[offset];
}

static WRITE8_HANDLER( sub_nmi_w )
{
	sub_data = data;
	sub_status = 1;
	cpunum_set_input_line(2, INPUT_LINE_NMI, PULSE_LINE);
}

static READ8_HANDLER( sub_status_r )
{
	return sub_status ? 0x80 : 0;
}

static READ8_HANDLER( sub_sound_r )
{
	return sub_data;
}

static WRITE8_HANDLER( sub_status_w )
{
	sub_status = 0;
}

static void get_fg_tile_info(int tile_index, int screen)
{
	UINT16 data = fg_ram[screen][tile_index];
	SET_TILE_INFO(0, data & 0x07ff, (data & 0x3800) >> 12, TILE_FLIPYX(data >> 14));
}

static void text_w(int screen, int offset, int data, int mem_mask)
{
	COMBINE_DATA(&fg_ram[screen][offset]);
	tilemap_mark_tile_dirty(fg_tilemap[screen], offset);
}

static void palette_w(int screen, int offset, int data, int mem_mask)
{
	int color;
	COMBINE_DATA(&palette_ram[screen][offset]);
	color = palette_ram[screen][offset];
	palette_set_color(screen * 1024 + offset, pal5bit(color), pal5bit(color >> 5), pal5bit(color >> 10));
}

static void get_fg0_tile_info(int tile_index)
{
	get_fg_tile_info(tile_index, 0);
}

static WRITE16_HANDLER( text0_w )
{
	text_w(0, offset, data, mem_mask);
}

static WRITE16_HANDLER( palette0_w )
{
	palette_w(0, offset, data, mem_mask);
}

static void get_fg1_tile_info(int tile_index)
{
	get_fg_tile_info(tile_index, 1);
}

static WRITE16_HANDLER( text1_w )
{
	text_w(1, offset, data, mem_mask);
}

static WRITE16_HANDLER( palette1_w )
{
	palette_w(1, offset, data, mem_mask);
}

static void get_fg2_tile_info(int tile_index)
{
	get_fg_tile_info(tile_index, 2);
}

static WRITE16_HANDLER( text2_w )
{
	text_w(2, offset, data, mem_mask);
}

static WRITE16_HANDLER( palette2_w )
{
	palette_w(2, offset, data, mem_mask);
}

static void get_fg3_tile_info(int tile_index)
{
	get_fg_tile_info(tile_index, 3);
}

static WRITE16_HANDLER( text3_w )
{
	text_w(3, offset, data, mem_mask);
}

static WRITE16_HANDLER( palette3_w )
{
	palette_w(3, offset, data, mem_mask);
}

static VIDEO_START( spdheat )
{
	int screen;
	fg_tilemap[0] = tilemap_create(get_fg0_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);
	fg_tilemap[1] = tilemap_create(get_fg1_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);
	fg_tilemap[2] = tilemap_create(get_fg2_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);
	fg_tilemap[3] = tilemap_create(get_fg3_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);
	screen_bitmap = auto_bitmap_alloc(256, 256);
	if (!screen_bitmap)
		return 1;
	for (screen = 0; screen < 4; ++screen)
	{
		if (!fg_tilemap[screen])
			return 1;
		tilemap_set_palette_offset(fg_tilemap[screen], screen * 1024);
	}
	return 0;
}

static void draw_sprites(mame_bitmap *bitmap, const rectangle *cliprect, int screen)
{
	int offs;
	for (offs = 0x400 - 4; offs >= 0; offs -= 4)
	{
		int code = (sprite_ram[offs + 2] & 0x3ff) ^ 0x200;
		int color = ((sprite_ram[offs + 2] >> 10) & 0x0f) + screen * 64;
		int y = 256 - (sprite_ram[offs + 1] & 0xff);
		int x = sprite_ram[offs + 3] & 0x3ff;
		int flipx = (sprite_ram[offs + 2] >> 14) & 1;
		int flipy = (sprite_ram[offs + 2] >> 15) & 1;

		if (screen & 1)
			x -= 0x200;
		else if (x & 0x200)
			x -= 0x400;

		if ((screen >> 1) != ((sprite_ram[offs + 1] >> 9) & 1))
			continue;

		if (!(sprite_ram[offs + 1] & 0x8000))
		{
			drawgfx(bitmap, Machine->gfx[1], code, color, flipx, flipy,
				x, flipy ? y : y - 16, cliprect, TRANSPARENCY_PEN, 0);
			drawgfx(bitmap, Machine->gfx[1], code + 1, color, flipx, flipy,
				x, flipy ? y - 16 : y, cliprect, TRANSPARENCY_PEN, 0);
		}
		else
			drawgfx(bitmap, Machine->gfx[1], code, color, flipx, flipy,
				x, y, cliprect, TRANSPARENCY_PEN, 0);
	}
}

static VIDEO_UPDATE( spdheat )
{
	const rectangle source_clip = { 0, 255, 16, 239 };
	int monitor;

	/* Keep the four independent palettes while composing the cabinet's 2x2 view.
	   Remove each monitor's blank lines before placing it in the shared bitmap. */
	for (monitor = 0; monitor < 4; ++monitor)
	{
		rectangle dest_clip;
		int x = (monitor & 1) * 256;
		int y = (monitor < 2) ? 224 : 0;
		dest_clip.min_x = MAX(x, cliprect->min_x);
		dest_clip.max_x = MIN(x + 255, cliprect->max_x);
		dest_clip.min_y = MAX(y, cliprect->min_y);
		dest_clip.max_y = MIN(y + 223, cliprect->max_y);
		if (dest_clip.min_x > dest_clip.max_x || dest_clip.min_y > dest_clip.max_y)
			continue;
		tilemap_draw(screen_bitmap, &source_clip, fg_tilemap[monitor], 0, 0);
		draw_sprites(screen_bitmap, &source_clip, monitor);
		copybitmap(bitmap, screen_bitmap, 0, 0, x, y - 16, &dest_clip, TRANSPARENCY_NONE, 0);
	}
}

static ADDRESS_MAP_START( main_map, ADDRESS_SPACE_PROGRAM, 16 )
	AM_RANGE(0x000000, 0x02ffff) AM_ROM
	AM_RANGE(0x080000, 0x083fff) AM_RAM
	AM_RANGE(0x088000, 0x0887ff) AM_RAM AM_WRITE(text0_w) AM_BASE(&fg_ram[0])
	AM_RANGE(0x088800, 0x088fff) AM_RAM AM_WRITE(text1_w) AM_BASE(&fg_ram[1])
	AM_RANGE(0x08c000, 0x08c7ff) AM_RAM AM_WRITE(text2_w) AM_BASE(&fg_ram[2])
	AM_RANGE(0x08c800, 0x08cfff) AM_RAM AM_WRITE(text3_w) AM_BASE(&fg_ram[3])
	AM_RANGE(0x090000, 0x0907ff) AM_RAM AM_BASE(&sprite_ram)
	AM_RANGE(0x094000, 0x094001) AM_READ(sound_status_r)
	AM_RANGE(0x094000, 0x094007) AM_WRITE(sound_w)
	AM_RANGE(0x098000, 0x0987ff) AM_RAM AM_WRITE(palette0_w) AM_BASE(&palette_ram[0])
	AM_RANGE(0x099000, 0x0997ff) AM_RAM AM_WRITE(palette1_w) AM_BASE(&palette_ram[1])
	AM_RANGE(0x09a000, 0x09a7ff) AM_RAM AM_WRITE(palette2_w) AM_BASE(&palette_ram[2])
	AM_RANGE(0x09b000, 0x09b7ff) AM_RAM AM_WRITE(palette3_w) AM_BASE(&palette_ram[3])
	AM_RANGE(0x09c000, 0x09c001) AM_READ(input_port_8_word_r)
	AM_RANGE(0x09c002, 0x09c003) AM_READ(input_port_9_word_r)
	AM_RANGE(0x09c004, 0x09c005) AM_READ(input_port_10_word_r)
	AM_RANGE(0x09c006, 0x09c007) AM_READ(input_port_11_word_r)
	AM_RANGE(0x09c008, 0x09c009) AM_READ(input_port_12_word_r)
	AM_RANGE(0x09c00a, 0x09c00b) AM_READ(input_port_13_word_r)
	AM_RANGE(0x09c00c, 0x09c00d) AM_READ(input_port_14_word_r)
	AM_RANGE(0x09c00e, 0x09c00f) AM_READ(input_port_15_word_r)
	AM_RANGE(0x09c010, 0x09c011) AM_READ(input_port_5_word_r)
	AM_RANGE(0x09c012, 0x09c013) AM_READ(input_port_6_word_r)
	AM_RANGE(0x09c014, 0x09c015) AM_READ(input_port_0_word_r)
	AM_RANGE(0x09c016, 0x09c017) AM_READ(input_port_7_word_r)
	AM_RANGE(0x09c018, 0x09c019) AM_READ(input_port_1_word_r)
	AM_RANGE(0x09c01a, 0x09c01b) AM_READ(input_port_2_word_r)
	AM_RANGE(0x09c01c, 0x09c01d) AM_READ(input_port_3_word_r)
	AM_RANGE(0x09c01e, 0x09c01f) AM_READ(input_port_4_word_r)
	AM_RANGE(0x09c020, 0x09c027) AM_WRITENOP
ADDRESS_MAP_END

static ADDRESS_MAP_START( sound_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x0000, 0x7fff) AM_ROM
	AM_RANGE(0xc000, 0xc7ff) AM_RAM
	AM_RANGE(0xd000, 0xd000) AM_READ(YM2203_status_port_0_r) AM_WRITE(YM2203_control_port_0_w)
	AM_RANGE(0xd001, 0xd001) AM_READ(YM2203_read_port_0_r) AM_WRITE(YM2203_write_port_0_w)
	AM_RANGE(0xd100, 0xd100) AM_READ(YM2203_status_port_1_r) AM_WRITE(YM2203_control_port_1_w)
	AM_RANGE(0xd101, 0xd101) AM_READ(YM2203_read_port_1_r) AM_WRITE(YM2203_write_port_1_w)
	AM_RANGE(0xd200, 0xd200) AM_WRITE(AY8910_control_port_0_w)
	AM_RANGE(0xd201, 0xd201) AM_READ(AY8910_read_port_0_r) AM_WRITE(AY8910_write_port_0_w)
	AM_RANGE(0xd300, 0xd300) AM_WRITE(AY8910_control_port_1_w)
	AM_RANGE(0xd301, 0xd301) AM_READ(AY8910_read_port_1_r) AM_WRITE(AY8910_write_port_1_w)
	AM_RANGE(0xd400, 0xd5ff) AM_WRITENOP
	AM_RANGE(0xd600, 0xd600) AM_READ(soundstatus_r)
	AM_RANGE(0xd700, 0xd700) AM_RAM
	AM_RANGE(0xd800, 0xd803) AM_READ(sound_r)
	AM_RANGE(0xd800, 0xd800) AM_WRITE(sub_nmi_w)
	AM_RANGE(0xd807, 0xd807) AM_READ(sub_status_r)
	AM_RANGE(0xe000, 0xffff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START( sub_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x0000, 0xf7ff) AM_ROM
	AM_RANGE(0x8000, 0x8000) AM_WRITE(DAC_0_data_w)
	AM_RANGE(0xf800, 0xffff) AM_RAM
ADDRESS_MAP_END

static ADDRESS_MAP_START( sub_io_map, ADDRESS_SPACE_IO, 8 )
	ADDRESS_MAP_FLAGS( AMEF_ABITS(8) )
	AM_RANGE(0xff, 0xff) AM_READ(sub_sound_r) AM_WRITE(sub_status_w)
ADDRESS_MAP_END

INPUT_PORTS_START( spdheat )
	PORT_START_TAG("SYSTEM")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_COIN1 )
	PORT_BIT( 0x0002, IP_ACTIVE_HIGH, IPT_COIN2 )
	PORT_BIT( 0x0004, IP_ACTIVE_HIGH, IPT_COIN4 )
	PORT_BIT( 0x0008, IP_ACTIVE_HIGH, IPT_COIN3 )
	PORT_BIT( 0x0010, IP_ACTIVE_LOW, IPT_SERVICE1 )
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_SERVICE3 )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_TILT )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START_TAG("DSWA")
	PORT_DIPNAME( 0x0001, 0x0001, "Screen Stop" )
	PORT_DIPSETTING(      0x0001, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0002, 0x0002, "Timer Stop" )
	PORT_DIPSETTING(      0x0002, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Free_Play ) )
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_SERVICE( 0x0008, IP_ACTIVE_LOW )
	PORT_DIPNAME( 0x0010, 0x0000, DEF_STR( Demo_Sounds ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, "Color Bar Display" )
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, "Round Skip (With Select Buttons)" )
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, "CPU Keeps Collected Upgrades Between Races" )
	PORT_DIPSETTING(      0x0000, DEF_STR( No ) )
	PORT_DIPSETTING(      0x0080, DEF_STR( Yes ) )

	PORT_START_TAG("DSWB")
	PORT_DIPNAME( 0x000F, 0x0000, DEF_STR( Coinage ) )
	PORT_DIPSETTING(      0x000F, DEF_STR( 9C_1C ) )
	PORT_DIPSETTING(      0x000E, DEF_STR( 8C_1C ) )
	PORT_DIPSETTING(      0x000D, DEF_STR( 7C_1C ) )
	PORT_DIPSETTING(      0x000C, DEF_STR( 6C_1C ) )
	PORT_DIPSETTING(      0x000B, DEF_STR( 5C_1C ) )
	PORT_DIPSETTING(      0x000A, DEF_STR( 4C_1C ) )
	PORT_DIPSETTING(      0x0009, DEF_STR( 3C_1C ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( 2C_1C ) )
	PORT_DIPSETTING(      0x0007, DEF_STR( 1C_8C ) )
	PORT_DIPSETTING(      0x0006, DEF_STR( 1C_7C ) )
	PORT_DIPSETTING(      0x0005, DEF_STR( 1C_6C ) )
	PORT_DIPSETTING(      0x0004, DEF_STR( 1C_5C ) )
	PORT_DIPSETTING(      0x0003, DEF_STR( 1C_4C ) )
	PORT_DIPSETTING(      0x0002, DEF_STR( 1C_3C ) )
	PORT_DIPSETTING(      0x0001, DEF_STR( 1C_2C ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( 1C_1C ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START_TAG("DSWC")
	PORT_DIPNAME( 0x0003, 0x0003, "Race Number of Setting Car Functions" )
	PORT_DIPSETTING(      0x0003, "1st Race" )
	PORT_DIPSETTING(      0x0002, "2nd Race" )
	PORT_DIPSETTING(      0x0001, "3rd Race" )
	PORT_DIPSETTING(      0x0000, "4th Race" )
	PORT_DIPNAME( 0x000C, 0x0008, "Timer Setting" )
	PORT_DIPSETTING(      0x000C, DEF_STR( Easy ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( Normal ) )
	PORT_DIPSETTING(      0x0004, DEF_STR( Hard ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( Hardest ) )
	PORT_DIPNAME( 0x0010, 0x0010, "Display Coins per Credit" )
	PORT_DIPSETTING(      0x0000, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0000, DEF_STR( Language ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( Japanese ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( English ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, "Coin System" )
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START_TAG("DSWD")
	PORT_DIPNAME( 0x0001, 0x0001, "Irrespective of Joining In Halfway" )
	PORT_DIPSETTING(      0x0001, "Game Over After Final" )
	PORT_DIPSETTING(      0x0000, "All Races Playable" )
	PORT_DIPNAME( 0x0002, 0x0002, "Drag Race" )
	PORT_DIPSETTING(      0x0002, "First One Only" )
	PORT_DIPSETTING(      0x0000, "Twice" )
	PORT_DIPNAME( 0x0004, 0x0004, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0004, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0008, 0x0008, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0008, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0010, 0x0010, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0010, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0040, 0x0040, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0040, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )
	PORT_DIPNAME( 0x0080, 0x0080, DEF_STR( Unused ) )
	PORT_DIPSETTING(      0x0080, DEF_STR( Off ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( On ) )

	PORT_START_TAG("IN0")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_TOGGLE PORT_NAME("P1 Shift") PORT_PLAYER(1)
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_UNUSED ) PORT_NAME("Reserved 2")
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNUSED ) PORT_NAME("Reserved 1")
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_TOGGLE PORT_NAME("P2 Shift") PORT_PLAYER(2)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_SERVICE2 )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START_TAG("IN1")
	PORT_BIT( 0x0001, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_TOGGLE PORT_NAME("P3 Shift") PORT_PLAYER(3)
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_UNUSED ) PORT_NAME("Reserved 3")
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x0010, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_TOGGLE PORT_NAME("P4 Shift") PORT_PLAYER(4)
	PORT_BIT( 0x0020, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x0040, IP_ACTIVE_LOW, IPT_SERVICE4 )
	PORT_BIT( 0x0080, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START_TAG("IN2")
	PORT_BIT( 0x0001, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x0002, IP_ACTIVE_LOW, IPT_START2 )
	PORT_BIT( 0x0004, IP_ACTIVE_LOW, IPT_START3 )
	PORT_BIT( 0x0008, IP_ACTIVE_LOW, IPT_START4 )

	PORT_START_TAG("HANDLE1")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_REVERSE PORT_PLAYER(1)

	PORT_START_TAG("ACCEL1")
	PORT_BIT( 0xff, 0x40, IPT_PEDAL ) PORT_MINMAX(0x40,0xFF) PORT_SENSITIVITY(25) PORT_KEYDELTA(10)  PORT_PLAYER(1)

	PORT_START_TAG("HANDLE2")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_REVERSE PORT_PLAYER(2)

	PORT_START_TAG("ACCEL2")
	PORT_BIT( 0xff, 0x40, IPT_PEDAL ) PORT_MINMAX(0x40,0xFF) PORT_SENSITIVITY(25) PORT_KEYDELTA(10)  PORT_PLAYER(2)

	PORT_START_TAG("HANDLE3")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_REVERSE PORT_PLAYER(3)

	PORT_START_TAG("ACCEL3")
	PORT_BIT( 0xff, 0x40, IPT_PEDAL ) PORT_MINMAX(0x40,0xFF) PORT_SENSITIVITY(25) PORT_KEYDELTA(10)  PORT_PLAYER(3)

	PORT_START_TAG("HANDLE4")
	PORT_BIT( 0xff, 0x00, IPT_DIAL ) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_REVERSE PORT_PLAYER(4)

	PORT_START_TAG("ACCEL4")
	PORT_BIT( 0xff, 0x40, IPT_PEDAL ) PORT_MINMAX(0x40,0xFF) PORT_SENSITIVITY(25) PORT_KEYDELTA(10)  PORT_PLAYER(4)
INPUT_PORTS_END


INPUT_PORTS_START( spdheatj )
	PORT_INCLUDE( spdheat )

	PORT_MODIFY("DSWC")
	PORT_DIPNAME( 0x0020, 0x0020, DEF_STR( Language ) )
	PORT_DIPSETTING(      0x0020, DEF_STR( Japanese ) )
	PORT_DIPSETTING(      0x0000, DEF_STR( English ) )
INPUT_PORTS_END

static const gfx_layout sprite_layout =
{
	16,16,
	1024,
	4,
	{ 3*1024*16*16, 2*1024*16*16, 1024*16*16, 0 },
	{ 0, 1, 2, 3, 4, 5, 6, 7,
		8*8+0, 8*8+1, 8*8+2, 8*8+3, 8*8+4, 8*8+5, 8*8+6, 8*8+7 },
	{ 0*8, 1*8, 2*8, 3*8, 4*8, 5*8, 6*8, 7*8,
		16*8, 17*8, 18*8, 19*8, 20*8, 21*8, 22*8, 23*8 },
	8*8*4
};

static const gfx_layout char_layout =
{
	8,8,
	2048,
	4,
	{ 3*2048*8*8, 2*2048*8*8, 2048*8*8, 0 },
	{ 0, 1, 2, 3, 4, 5, 6, 7 },
	{ 0*8, 1*8, 2*8, 3*8, 4*8, 5*8, 6*8, 7*8 },
	8*8
};


static const gfx_decode gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0, &char_layout, 256, 4 },
	{ REGION_GFX2, 0, &sprite_layout, 0, 4*64 },
	{ -1 }
};

static const struct YM2203interface ym1_interface = { 0, 0, 0, 0, ym1_irq };
static const struct YM2203interface ym2_interface = { 0, 0, 0, 0, ym2_irq };

static MACHINE_DRIVER_START( spdheat )
	MDRV_CPU_ADD(M68000, 16000000 / 2)
	MDRV_CPU_PROGRAM_MAP(main_map, 0)
	MDRV_CPU_VBLANK_INT(irq1_line_hold, 1)

	MDRV_CPU_ADD(Z80, 4000000)
	MDRV_CPU_PROGRAM_MAP(sound_map, 0)

	MDRV_CPU_ADD(Z80, 4000000)
	MDRV_CPU_PROGRAM_MAP(sub_map, 0)
	MDRV_CPU_IO_MAP(sub_io_map, 0)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(0)
	MDRV_INTERLEAVE(10)
	MDRV_MACHINE_START(spdheat)
	MDRV_MACHINE_RESET(spdheat)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(512, 448)
	MDRV_VISIBLE_AREA(0, 511, 0, 447)
	MDRV_ASPECT_RATIO(4, 3)
	MDRV_GFXDECODE(gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(4096)
	MDRV_VIDEO_START(spdheat)
	MDRV_VIDEO_UPDATE(spdheat)

	/* Leave mixing headroom for the four PSGs, two FM outputs and DAC. */
	MDRV_SPEAKER_STANDARD_MONO("mono")
	MDRV_SOUND_ADD(YM2203, 4000000 / 2)
	MDRV_SOUND_CONFIG(ym1_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.15)
	MDRV_SOUND_ADD(YM2203, 4000000 / 2)
	MDRV_SOUND_CONFIG(ym2_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.15)
	MDRV_SOUND_ADD(AY8910, 4000000)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.15)
	MDRV_SOUND_ADD(AY8910, 4000000)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.15)
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.15)
MACHINE_DRIVER_END

ROM_START( spdheat )
	ROM_REGION( 0x30000, REGION_CPU1, 0 )
	ROM_LOAD16_BYTE( "a55-04.ic37", 0x00000, 0x08000, CRC(bb1dd6b2) SHA1(f0d45f82e643fbc5cf6ec75fd8d7ae4c4b7d8b23) )
	ROM_LOAD16_BYTE( "a55-01.ic26", 0x00001, 0x08000, CRC(7ee12547) SHA1(79395cc622a315c3b3c3000224e150311da8073d) )
	ROM_LOAD16_BYTE( "a55-05.ic36", 0x10000, 0x08000, CRC(b396ef0b) SHA1(7a7f59faf4478c417f0928b22fb81462cb2628c2) )
	ROM_LOAD16_BYTE( "a55-02.ic25", 0x10001, 0x08000, CRC(4b76870a) SHA1(6bc1a594e37e2e3f2f0b4f23ba9bd7c87c3a27d9) )
	ROM_LOAD16_BYTE( "a55-06.ic34", 0x20000, 0x08000, CRC(900ecd44) SHA1(352b196bfe3b61cfbcdde72a03d3064be05be41e) )
	ROM_LOAD16_BYTE( "a55-03.ic23", 0x20001, 0x08000, CRC(6a5d2fe5) SHA1(595cc6028dbd0ceaf519b9a5eddfeffa74e2d27c) )

	ROM_REGION( 0x10000, REGION_CPU2, 0 )
	ROM_LOAD( "a55-17.ic11",  0x00000, 0x08000, CRC(43c2318f) SHA1(472e9cc68bb8ff3c5c3d4ec475491ad1a97261e7) )

	ROM_REGION( 0x10000, REGION_CPU3, 0 )
	ROM_LOAD( "a55-15.ic5", 0x00000, 0x08000, CRC(c43b85ee) SHA1(7d7ed6b5f3e48a38b3e387f2dbc2f2bb0662db94) )
	ROM_LOAD( "a55-16.ic6", 0x08000, 0x08000, CRC(8f45edbd) SHA1(29a696691bd199b6fff0fe0e9fd9241cec9f3fbe) )

	ROM_REGION( 0x10000, REGION_GFX1, ROMREGION_DISPOSE )
	ROM_LOAD( "a55-07.ic6",   0x00000, 0x04000, CRC(cf85d3a0) SHA1(8ad330fd33b94b7bc0eb49edc4e5eafd2df54010) )
	ROM_LOAD( "a55-08.ic5",   0x04000, 0x04000, CRC(9ce4214d) SHA1(ea461d00af87bb0618604a02bd72338bcfb31f5b) )
	ROM_LOAD( "a55-09.ic22",  0x08000, 0x04000, CRC(00d7fba1) SHA1(ff0418856f469aa0b570c7a9c9af6cd3442e9b97) )
	ROM_LOAD( "a55-10.ic21",  0x0c000, 0x04000, CRC(743a04c5) SHA1(b878f4cdf1585eedddb8d18453474996a10b0804) )

	ROM_REGION( 0x20000, REGION_GFX2, ROMREGION_DISPOSE )
	ROM_LOAD( "a55-11.ic55",  0x00000, 0x08000, CRC(db979542) SHA1(a857e2ad12b07ccedd4453819fcb8f946893eedf) )
	ROM_LOAD( "a55-12.ic53",  0x08000, 0x08000, CRC(3d8211c2) SHA1(587caaf5775001a9aa2f266b3d084bd93fa0d575) )
	ROM_LOAD( "a55-13.ic52",  0x10000, 0x08000, CRC(38085e40) SHA1(5e4d6f9ce39a95bdddf5b2f4504fe3c34b5a8585) )
	ROM_LOAD( "a55-14.ic36",  0x18000, 0x08000, CRC(31c38779) SHA1(42ce3441a540644d17f27e84f8c5693cbee3e9f1) )
ROM_END


ROM_START( spdheatj )
	ROM_REGION( 0x30000, REGION_CPU1, 0 )
	ROM_LOAD16_BYTE( "a55-04.ic37", 0x00000, 0x08000, CRC(bb1dd6b2) SHA1(f0d45f82e643fbc5cf6ec75fd8d7ae4c4b7d8b23) )
	ROM_LOAD16_BYTE( "a55-01.ic26", 0x00001, 0x08000, CRC(7ee12547) SHA1(79395cc622a315c3b3c3000224e150311da8073d) )
	ROM_LOAD16_BYTE( "a55-05.ic36", 0x10000, 0x08000, CRC(b396ef0b) SHA1(7a7f59faf4478c417f0928b22fb81462cb2628c2) )
	ROM_LOAD16_BYTE( "a55-02.ic25", 0x10001, 0x08000, CRC(4b76870a) SHA1(6bc1a594e37e2e3f2f0b4f23ba9bd7c87c3a27d9) )
	ROM_LOAD16_BYTE( "a55-06.ic34", 0x20000, 0x08000, CRC(900ecd44) SHA1(352b196bfe3b61cfbcdde72a03d3064be05be41e) )
	ROM_LOAD16_BYTE( "a55-03.ic23", 0x20001, 0x08000, CRC(6a5d2fe5) SHA1(595cc6028dbd0ceaf519b9a5eddfeffa74e2d27c) )

	ROM_REGION( 0x10000, REGION_CPU2, 0 )
	ROM_LOAD( "a55-17.ic11",  0x00000, 0x08000, CRC(43c2318f) SHA1(472e9cc68bb8ff3c5c3d4ec475491ad1a97261e7) )

	ROM_REGION( 0x10000, REGION_CPU3, 0 )
	ROM_LOAD( "a55-15.ic5",   0x00000, 0x08000, CRC(d076c1b7) SHA1(925390d09471f946b31a0a65da7d62eda4c05ec0) )
	ROM_LOAD( "a55-16.ic6",   0x08000, 0x08000, CRC(0b091bdb) SHA1(f86d2cc32eb8008b27035d7622f16ce7fb4daa61) )

	ROM_REGION( 0x10000, REGION_GFX1, ROMREGION_DISPOSE )
	ROM_LOAD( "a55-07.ic6",   0x00000, 0x04000, CRC(cf85d3a0) SHA1(8ad330fd33b94b7bc0eb49edc4e5eafd2df54010) )
	ROM_LOAD( "a55-08.ic5",   0x04000, 0x04000, CRC(9ce4214d) SHA1(ea461d00af87bb0618604a02bd72338bcfb31f5b) )
	ROM_LOAD( "a55-09.ic22",  0x08000, 0x04000, CRC(00d7fba1) SHA1(ff0418856f469aa0b570c7a9c9af6cd3442e9b97) )
	ROM_LOAD( "a55-10.ic21",  0x0c000, 0x04000, CRC(743a04c5) SHA1(b878f4cdf1585eedddb8d18453474996a10b0804) )

	ROM_REGION( 0x20000, REGION_GFX2, ROMREGION_DISPOSE )
	ROM_LOAD( "a55-11.ic55",  0x00000, 0x08000, CRC(db979542) SHA1(a857e2ad12b07ccedd4453819fcb8f946893eedf) )
	ROM_LOAD( "a55-12.ic53",  0x08000, 0x08000, CRC(3d8211c2) SHA1(587caaf5775001a9aa2f266b3d084bd93fa0d575) )
	ROM_LOAD( "a55-13.ic52",  0x10000, 0x08000, CRC(38085e40) SHA1(5e4d6f9ce39a95bdddf5b2f4504fe3c34b5a8585) )
	ROM_LOAD( "a55-14.ic36",  0x18000, 0x08000, CRC(31c38779) SHA1(42ce3441a540644d17f27e84f8c5693cbee3e9f1) )
ROM_END

GAME( 1985, spdheat,  0,       spdheat, spdheat,  0, ROT0, "Taito", "Super Dead Heat (World)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE )
GAME( 1985, spdheatj, spdheat, spdheat, spdheatj, 0, ROT0, "Taito", "Super Dead Heat (Japan)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE )
