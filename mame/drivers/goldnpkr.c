// license:BSD-3-Clause
// copyright-holders:Roberto Fresca
/**
 * Golden Poker Double Up (Bonanza Enterprises, Ltd)
 *
 * Driver by Roberto Fresca.
 */

/*
 * Differences from MAME:
 * Use the legacy 6821 PIA, 6845 register interface and ticket dispenser.
 * Generate the CRTC interrupts at vblank and derive the visible area and
 * frame rate from its registers. Use the existing discrete sound interface
 * for the 555 circuit and map poker buttons to the available input types.
 * The modern clickable artwork layouts are omitted. The AY8910 gain
 * accounts for the legacy core exposing three full-scale outputs.
 */

#include "driver.h"
#include "machine/6821pia.h"
#include "machine/generic.h"
#include "machine/ticket.h"
#include "vidhrdw/crtc6845.h"
#include "vidhrdw/generic.h"
#include "sound/ay8910.h"
#include "sound/discrete.h"

#define MASTER_CLOCK 10000000
#define CPU_CLOCK (MASTER_CLOCK / 16)
#define PIXEL_CLOCK (MASTER_CLOCK / 2)

static tilemap* bg_tilemap;
static UINT8 mux_data;
static UINT8 ay_control;
static UINT8 ay_data;

static void get_tile_info(int tile_index)
{
	UINT8 attr = colorram[tile_index];
	SET_TILE_INFO((attr >> 1) & 1, ((attr & 1) << 8) | videoram[tile_index], (attr >> 2) & 15, 0);
}

static void get_four_bank_tile_info(int tile_index)
{
	UINT8 attr = colorram[tile_index];
	int bank = ((attr & 0x40) >> 5) | ((attr & 2) >> 1);
	SET_TILE_INFO(bank, ((attr & 1) << 8) | videoram[tile_index], (attr >> 2) & 15, 0);
}

static void get_phnxjokr_tile_info(int tile_index)
{
	UINT8 attr = colorram[tile_index];
	int color = ((attr & 0x70) >> 3) | ((attr & 4) >> 2);
	SET_TILE_INFO((attr >> 1) & 1, ((attr & 1) << 8) | videoram[tile_index], color, 0);
}

static VIDEO_START(goldnpkr)
{
	bg_tilemap = tilemap_create(get_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);
	return bg_tilemap == 0;
}

static VIDEO_START(four_bank)
{
	bg_tilemap = tilemap_create(get_four_bank_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);
	return bg_tilemap == 0;
}

static VIDEO_START(phnxjokr)
{
	bg_tilemap = tilemap_create(get_phnxjokr_tile_info, tilemap_scan_rows, TILEMAP_OPAQUE, 8, 8, 32, 32);
	return bg_tilemap == 0;
}

static VIDEO_UPDATE(goldnpkr)
{
	tilemap_draw(bitmap, cliprect, bg_tilemap, 0, 0);
}

static WRITE8_HANDLER(video_w)
{
	videoram[offset] = data;
	tilemap_mark_tile_dirty(bg_tilemap, offset);
}

static WRITE8_HANDLER(color_w)
{
	colorram[offset] = data;
	tilemap_mark_tile_dirty(bg_tilemap, offset);
}

static PALETTE_INIT(goldnpkr)
{
	for (int i = 0; i < 256; ++i) {
		int intensity = (color_prom[i] & 8) ? 0xff : 0xd0;
		palette_set_color(i, (color_prom[i] & 1) ? intensity : 0,
			(color_prom[i] & 2) ? intensity : 0, (color_prom[i] & 4) ? intensity : 0);
	}
}

static PALETTE_INIT(phnxjokr)
{
	for (int i = 0; i < 256; ++i)
		palette_set_color(i, pal4bit(color_prom[i]), pal4bit(color_prom[i + 0x100]), pal4bit(color_prom[i + 0x200]));
}

static void update_crtc(void)
{
	int width = crtc6845_horiz_disp * 8;
	int height = crtc6845_vert_disp * (crtc6845_max_ras_addr + 1);
	int htotal = (crtc6845_horiz_total + 1) * 8;
	int vtotal = (crtc6845_vert_total + 1) * (crtc6845_max_ras_addr + 1) + crtc6845_vert_total_adj;

	/* The games program the CRTC during boot. Wait for a complete raster
	 * before applying the timing, since the partial register values are invalid. */
	if (width > 0 && width <= 256 && height > 0 && height <= 256 && htotal > width && vtotal > height) {
		float fps = (float)PIXEL_CLOCK / (htotal * vtotal);
		if (fps >= 40 && fps <= 75) {
			if (Machine->visible_area.max_x != width - 1 || Machine->visible_area.max_y != height - 1)
				set_visible_area(0, width - 1, 0, height - 1);
			if (Machine->refresh_rate != fps)
				set_refresh_rate(fps);
		}
	}
}

static INTERRUPT_GEN(goldnpkr_vblank)
{
	update_crtc();
	cpunum_set_input_line(0, INPUT_LINE_NMI, PULSE_LINE);
}

static INTERRUPT_GEN(smb_vblank)
{
	update_crtc();
	cpunum_set_input_line(0, 0, HOLD_LINE);
}

static UINT32 hopper_r(void* param)
{
	return (ticket_dispenser_r(0) & 0x80) != 0;
}

static READ8_HANDLER(mux_r)
{
	switch (mux_data & 0xf0) {
	case 0x10 :
	case 0xf0 : return readinputport(0);
	case 0x20 :
	case 0xe0 : return readinputport(1);
	case 0x40 :
	case 0xd0 : return readinputport(2);
	case 0x80 :
	case 0xc0 : return readinputport(3);
	case 0 : return 0x1f;
	}
	return 0xff;
}

static WRITE8_HANDLER(mux_w)
{
	mux_data = data ^ 0xf0;
	ticket_dispenser_w(0, (data & 3) == 0 ? 0x80 : 0);
}

static WRITE8_HANDLER(lamps_w)
{
	data ^= 0xff;
	for (int i = 0; i < 5; ++i)
		set_led_status(i, (data >> i) & 1);
	coin_counter_w(0, data & 0x40);
	coin_counter_w(1, data & 0x80);
	coin_counter_w(2, data & 0x20);
}

static WRITE8_HANDLER(sound_w)
{
	discrete_sound_w(NODE_01, (data >> 3) & 1);
	discrete_sound_w(NODE_10, data & 7);
}

static READ8_HANDLER(ay_data_r)
{
	return (ay_control & 0xc0) == 0x40 ? AY8910_read_port_0_r(0) : 0xff;
}

static WRITE8_HANDLER(ay_data_w)
{
	ay_data = data;
}

static WRITE8_HANDLER(phnxjokr_mux_w)
{
	ticket_dispenser_w(0, (data & 3) == 0 ? 0x80 : 0);
	if (data & 0x80) {
		if (data & 0x40)
			AY8910_control_port_0_w(0, ay_data);
		else
			AY8910_write_port_0_w(0, ay_data);
	}
	ay_control = data;
	mux_data = (data << 2) & 0xf0;
}

static const pia6821_interface pia0_intf = {
	mux_r, 0, 0, 0, 0, 0,
	0, lamps_w, 0, 0,
	0, 0
};

static const pia6821_interface pia0_touk_intf = {
	mux_r, 0, 0, 0, 0, 0,
	0, 0, 0, 0,
	0, 0
};

static const pia6821_interface pia1_intf = {
	input_port_4_r, 0, 0, 0, 0, 0,
	sound_w, mux_w, 0, 0,
	0, 0
};

static const pia6821_interface pia0_phnxjokr_intf = {
	ay_data_r, 0, 0, 0, 0, 0,
	ay_data_w, phnxjokr_mux_w, 0, 0,
	0, 0
};

static const struct AY8910interface phnxjokr_ay_intf = {
	input_port_4_r, input_port_5_r, 0, 0
};

static MACHINE_START(goldnpkr)
{
	ticket_dispenser_init(50, TICKET_MOTOR_ACTIVE_HIGH, TICKET_STATUS_ACTIVE_HIGH);
	return 0;
}

static MACHINE_RESET(goldnpkr)
{
	mux_data = 0;
	ay_data = 0;
	ay_control = 0;
	pia_reset();
	ticket_dispenser_w(0, 0);
}

static DRIVER_INIT(goldnpkr)
{
	pia_config(0, PIA_STANDARD_ORDERING, &pia0_intf);
	pia_config(1, PIA_STANDARD_ORDERING, &pia1_intf);
}

static DRIVER_INIT(phnxjokr)
{
	pia_config(0, PIA_STANDARD_ORDERING, &pia0_phnxjokr_intf);
}

static DRIVER_INIT(touksysp)
{
	UINT8* rom = memory_region(REGION_CPU1) + 0x8000;
	UINT8* opcodes = auto_malloc(0x8000);
	pia_config(0, PIA_STANDARD_ORDERING, &pia0_touk_intf);
	pia_config(1, PIA_STANDARD_ORDERING, &pia1_intf);

	/* The XOR is applied only during opcode fetches. Operands and data
	 * must be read from the original ROM. */
	for (int i = 0; i < 0x8000; ++i)
		opcodes[i] = rom[i] ^ 2;
	memory_set_decrypted_region(0, 0x8000, 0xffff, opcodes);
}

static DRIVER_INIT(jokerush)
{
	UINT8* rom = memory_region(REGION_CPU1);
	init_goldnpkr();
	for (int i = 0x9000; i < 0x10000; ++i)
		rom[i] = BITSWAP8(rom[i], 7, 6, 0, 4, 3, 2, 1, 5) ^ 0x14;
}

static ADDRESS_MAP_START(jokerush_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0800, 0x0800) AM_WRITE(crtc6845_address_w)
	AM_RANGE(0x0801, 0x0801) AM_READWRITE(crtc6845_register_r, crtc6845_register_w)
	AM_RANGE(0x0844, 0x0847) AM_READWRITE(pia_0_r, pia_0_w)
	AM_RANGE(0x0848, 0x084b) AM_READWRITE(pia_1_r, pia_1_w)
	AM_RANGE(0x1000, 0x13ff) AM_RAM AM_WRITE(video_w) AM_BASE(&videoram)
	AM_RANGE(0x1800, 0x1bff) AM_RAM AM_WRITE(color_w) AM_BASE(&colorram)
	AM_RANGE(0x0000, 0x07ff) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0x8000, 0xffff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(touksysp_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0800, 0x0800) AM_WRITE(crtc6845_address_w)
	AM_RANGE(0x0801, 0x0801) AM_READWRITE(crtc6845_register_r, crtc6845_register_w)
	AM_RANGE(0x0844, 0x0847) AM_READWRITE(pia_0_r, pia_0_w)
	AM_RANGE(0x0848, 0x084b) AM_READWRITE(pia_1_r, pia_1_w)
	AM_RANGE(0x1000, 0x13ff) AM_RAM AM_WRITE(video_w) AM_BASE(&videoram)
	AM_RANGE(0x1800, 0x1bff) AM_RAM AM_WRITE(color_w) AM_BASE(&colorram)
	AM_RANGE(0x0000, 0x07ff) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0x8000, 0xffff) AM_ROM
	AM_RANGE(0x6000, 0x6000) AM_READ(input_port_5_r)
	AM_RANGE(0x6800, 0x6800) AM_READ(input_port_6_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(smb_be4k_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x07ff) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0x0800, 0x0bff) AM_RAM AM_WRITE(video_w) AM_BASE(&videoram)
	AM_RANGE(0x0c00, 0x0fff) AM_RAM AM_WRITE(color_w) AM_BASE(&colorram)
	AM_RANGE(0x10b0, 0x10b0) AM_WRITE(crtc6845_address_w)
	AM_RANGE(0x10b1, 0x10b1) AM_READWRITE(crtc6845_register_r, crtc6845_register_w)
	AM_RANGE(0x10f4, 0x10f7) AM_READWRITE(pia_0_r, pia_0_w)
	AM_RANGE(0x10f8, 0x10fb) AM_READWRITE(pia_1_r, pia_1_w)
	AM_RANGE(0x8000, 0xffff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(phnxjokr_map, ADDRESS_SPACE_PROGRAM, 8)
	ADDRESS_MAP_FLAGS(AMEF_ABITS(15))
	AM_RANGE(0x0000, 0x07ff) AM_RAM AM_BASE(&generic_nvram) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0x0800, 0x0800) AM_WRITE(crtc6845_address_w)
	AM_RANGE(0x0801, 0x0801) AM_READWRITE(crtc6845_register_r, crtc6845_register_w)
	AM_RANGE(0x0844, 0x0847) AM_READWRITE(pia_0_r, pia_0_w)
	AM_RANGE(0x1000, 0x13ff) AM_RAM AM_WRITE(video_w) AM_BASE(&videoram)
	AM_RANGE(0x1800, 0x1bff) AM_RAM AM_WRITE(color_w) AM_BASE(&colorram)
	AM_RANGE(0x2000, 0x2000) AM_READ(mux_r)
	AM_RANGE(0x4000, 0x7fff) AM_ROM
ADDRESS_MAP_END

INPUT_PORTS_START(goldnpkr)

	PORT_START_TAG("IN0-0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Bet")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE1)    PORT_NAME("Meters")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Double Up")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START1)    PORT_NAME("Deal / Draw")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Cancel") PORT_CODE(KEYCODE_C)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN0-1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SPECIAL) PORT_CUSTOM(hopper_r, 0)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE2) PORT_NAME("Key Out")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Take")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON4)    PORT_NAME("Big")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON5)     PORT_NAME("Small")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN0-2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_NAME("Hold 1")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON7) PORT_NAME("Hold 2")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON8) PORT_NAME("Hold 3")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON9) PORT_NAME("Hold 4")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON10) PORT_NAME("Hold 5")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN0-3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Learn Mode") PORT_CODE(KEYCODE_F2)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("D-31") PORT_CODE(KEYCODE_E) PORT_TOGGLE
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_COIN2)   PORT_IMPULSE(3) PORT_NAME("Coupon (Note In)")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN1)   PORT_IMPULSE(3) PORT_NAME("Coin In")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN3)   PORT_NAME("Weight (Coupon In)")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("SW1")

	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_DIPNAME(0x10, 0x00, "Jacks or Better")   PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(0x10, DEF_STR(No))
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
	PORT_DIPNAME(0x20, 0x00, "50hz/60hz")         PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(0x20, "50hz")
	PORT_DIPSETTING(0x00, "60hz")
	PORT_DIPNAME(0x40, 0x00, "Payout Mode")       PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(0x40, "Auto")
	PORT_DIPSETTING(0x00, "Manual")
	PORT_DIPNAME(0x80, 0x00, "Royal Flush")       PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(0x80, DEF_STR(No))
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
INPUT_PORTS_END

INPUT_PORTS_START(smb_be4k)

	PORT_START_TAG("IN0-0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1)     PORT_NAME("Play / Bet / Raise")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE1)    PORT_NAME("Books / Meters")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2)    PORT_NAME("Double-Up / BJ Hit")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START1)         PORT_NAME("Start / Deal / Draw")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER)   PORT_NAME("Cancel / Game Select") PORT_CODE(KEYCODE_C)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN0-1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SPECIAL) PORT_CUSTOM(hopper_r, 0)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE2) PORT_NAME("Key Out")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3)    PORT_NAME("Take / BJ Stand")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON4)    PORT_NAME("Big")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON5)     PORT_NAME("Small")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN0-2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON6)    PORT_NAME("Hold 1 / Coin1 Set / Turns Set")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON7)    PORT_NAME("Hold 2 / Note1 Set")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON8)    PORT_NAME("Hold 3 / Note2 Set")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON9) PORT_NAME("Hold 4")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON10) PORT_NAME("Hold 5")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN0-3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Learn Mode (Coin-Notes-Turns set)") PORT_CODE(KEYCODE_9)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER)   PORT_NAME("IN0-3-02")                          PORT_CODE(KEYCODE_E)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_COIN2)   PORT_NAME("Note 1 In")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN1)   PORT_NAME("Coin In")   PORT_IMPULSE(3)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN3)   PORT_NAME("Note 2 In")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("SW1")

	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_DIPNAME(0x10, 0x10, "Jacks or Better")   PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(0x10, DEF_STR(No))
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
	PORT_DIPNAME(0x20, 0x00, "Factory Set")       PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "Play Mode")         PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(0x40, "Points")
	PORT_DIPSETTING(0x00, "Turns")
	PORT_DIPNAME(0x80, 0x00, "Top Hand")          PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(0x80, DEF_STR(No))
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
INPUT_PORTS_END

INPUT_PORTS_START(phnxjokr)

	PORT_START_TAG("IN0-0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Bet")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE1)    PORT_NAME("Meters")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Double Up")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START1)    PORT_NAME("Deal / Draw")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_OTHER) PORT_NAME("Cancel") PORT_CODE(KEYCODE_C)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER)          PORT_NAME("IN0-0 Bit 5") PORT_CODE(KEYCODE_U)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN0-1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SPECIAL) PORT_CUSTOM(hopper_r, 0)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE2) PORT_NAME("Key Out")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Take")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON4)    PORT_NAME("Big")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON5)     PORT_NAME("Small")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER)          PORT_NAME("IN0-1 Bit 5") PORT_CODE(KEYCODE_I)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN0-2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_NAME("Hold 1")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON7) PORT_NAME("Hold 2")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON8) PORT_NAME("Hold 3")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON9) PORT_NAME("Hold 4")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON10) PORT_NAME("Hold 5")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER)          PORT_NAME("IN0-2 Bit 5") PORT_CODE(KEYCODE_O)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN0-3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_OTHER)          PORT_NAME("IN0-3 Bit 0") PORT_CODE(KEYCODE_J)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_OTHER)          PORT_NAME("IN0-3 Bit 1") PORT_CODE(KEYCODE_K)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_COIN2)          PORT_IMPULSE(3) PORT_NAME("Note 1 In")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN1)          PORT_IMPULSE(3) PORT_NAME("Coin In")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN3)          PORT_IMPULSE(3) PORT_NAME("Note 2 In")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_OTHER)          PORT_NAME("IN0-3 Bit 5") PORT_CODE(KEYCODE_P)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("SW1")
	PORT_DIPNAME(0x01, 0x01, "2-Card Open Mode")      PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, "2-Card Open Type")      PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(0x02, "Manual (HOLD Buttons)")
	PORT_DIPSETTING(0x00, "Auto Open")
	PORT_DIPNAME(0x04, 0x04, "Royal Flush")           PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(0x04, "OK")
	PORT_DIPSETTING(0x00, "Lose")
	PORT_DIPNAME(0x08, 0x08, "Credit Limit")          PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, "Credit Limit Value")    PORT_DIPLOCATION("SW1:5")
	PORT_DIPSETTING(0x10, "200")
	PORT_DIPSETTING(0x00, "500")
	PORT_DIPNAME(0x20, 0x20, "Straight Flush Payout") PORT_DIPLOCATION("SW1:6")
	PORT_DIPSETTING(0x20, "100")
	PORT_DIPSETTING(0x00, "150")
	PORT_DIPNAME(0x40, 0x40, "Double-Up Rate")        PORT_DIPLOCATION("SW1:7")
	PORT_DIPSETTING(0x40, "90%")
	PORT_DIPSETTING(0x00, "80%")
	PORT_DIPNAME(0x80, 0x80, "Double-Up Joker")       PORT_DIPLOCATION("SW1:8")
	PORT_DIPSETTING(0x80, "Few")
	PORT_DIPSETTING(0x00, "Many")

	PORT_START_TAG("SW2")
	PORT_DIPNAME(0x07, 0x07, DEF_STR(Coinage))      PORT_DIPLOCATION("SW2:1,2,3")
	PORT_DIPSETTING(0x00, "1 Coin / 1 Credit (Note1: 2, Note2: 20)")
	PORT_DIPSETTING(0x01, "1 Coin / 1 Credit (Note1: 5, Note2: 50)")
	PORT_DIPSETTING(0x02, "1 Coin / 1 Credit (Note1: 10, Note2: 100)")
	PORT_DIPSETTING(0x03, "1 Coin / 2 Credits (Note1: 20, Note2: 200)")
	PORT_DIPSETTING(0x04, "1 Coin / 3 Credits (Note1: 30, Note2: 300)")
	PORT_DIPSETTING(0x05, "1 Coin / 4 Credits (Note1: 40, Note2: 400)")
	PORT_DIPSETTING(0x06, "1 Coin / 5 Credits (Note1: 50, Note2: 500)")
	PORT_DIPSETTING(0x07, "1 Coin / 10 Credits (Note1: 100, Note2: 1000)")
	PORT_DIPNAME(0x08, 0x08, "Max Bet")               PORT_DIPLOCATION("SW2:4")
	PORT_DIPSETTING(0x08, "10 (Payout Limit 10,000)")
	PORT_DIPSETTING(0x00, "20 (Payout Limit 20,000)")
	PORT_DIPNAME(0x10, 0x10, "Main Game Joker")       PORT_DIPLOCATION("SW2:5")
	PORT_DIPSETTING(0x10, "Few")
	PORT_DIPSETTING(0x00, "Many")
	PORT_DIPNAME(0xe0, 0xe0, "Main Game Pay Rate")    PORT_DIPLOCATION("SW2:6,7,8")
	PORT_DIPSETTING(0xe0, "90% (80~95%)")
	PORT_DIPSETTING(0xc0, "90% (85~99%)")
	PORT_DIPSETTING(0xa0, "80% (70~85%)")
	PORT_DIPSETTING(0x80, "80% (75~89%)")
	PORT_DIPSETTING(0x60, "70% (60~75%)")
	PORT_DIPSETTING(0x40, "70% (65~79%)")
	PORT_DIPSETTING(0x20, "60% (50~65%)")
	PORT_DIPSETTING(0x00, "60% (55~69%)")
INPUT_PORTS_END

INPUT_PORTS_START(touksysp)
	PORT_INCLUDE(goldnpkr)

	PORT_MODIFY("SW1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_DIPNAME(0x10, 0x10, DEF_STR(Unknown))  PORT_DIPLOCATION("SW1:1")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, DEF_STR(Unknown))  PORT_DIPLOCATION("SW1:2")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, DEF_STR(Unknown))  PORT_DIPLOCATION("SW1:3")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Unknown))  PORT_DIPLOCATION("SW1:4")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START_TAG("SW2")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:3")
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:5")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:6")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:7")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Unknown))  PORT_DIPLOCATION("SW2:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START_TAG("SW3")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Unknown))  PORT_DIPLOCATION("SW3:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, DEF_STR(Unknown))  PORT_DIPLOCATION("SW3:2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x1c, 0x1c, DEF_STR(Coinage))  PORT_DIPLOCATION("SW3:3,4,5")
	PORT_DIPSETTING(0x00, "Coin: 1; Note1: 1; Note2: 1")
	PORT_DIPSETTING(0x0c, "Coin: 1; Note1: 5; Note2: 10")
	PORT_DIPSETTING(0x1c, "Coin: 1; Note1: 10; Note2: 5")
	PORT_DIPSETTING(0x18, "Coin: 2; Note1: 20; Note2: 10")
	PORT_DIPSETTING(0x08, "Coin: 5; Note1: 25; Note2: 50")
	PORT_DIPSETTING(0x14, "Coin: 5; Note1: 50; Note2: 25")
	PORT_DIPSETTING(0x04, "Coin: 10; Note1: 50; Note2: 100")
	PORT_DIPSETTING(0x10, "Coin: 10; Note1: 100; Note2: 50")

	PORT_DIPNAME(0x20, 0x20, DEF_STR(Unknown))  PORT_DIPLOCATION("SW3:6")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, DEF_STR(Unknown))  PORT_DIPLOCATION("SW3:7")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Unknown))  PORT_DIPLOCATION("SW3:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
INPUT_PORTS_END

static const gfx_layout tilelayout = {
	8, 8, RGN_FRAC(1, 3), 3,
	{ 0, RGN_FRAC(1, 3), RGN_FRAC(2, 3) },
	{ 0, 1, 2, 3, 4, 5, 6, 7 },
	{ 0, 8, 16, 24, 32, 40, 48, 56 },
	64
};

static const gfx_decode gfxdecode[] = {
	{ REGION_GFX1, 0, &tilelayout, 0, 16 },
	{ REGION_GFX2, 0, &tilelayout, 0, 16 },
	{ -1 }
};

static const gfx_decode four_bank_gfxdecode[] = {
	{ REGION_GFX1, 0, &tilelayout, 0, 16 },
	{ REGION_GFX2, 0, &tilelayout, 0, 16 },
	{ REGION_GFX3, 0, &tilelayout, 0, 16 },
	{ REGION_GFX4, 0, &tilelayout, 0, 16 },
	{ -1 }
};

static const struct discrete_555_desc goldnpkr_555 = {
	DISC_555_OUT_DC | DISC_555_OUT_ENERGY, 5, DEFAULT_555_VALUES
};

static const struct discrete_dac_r1_ladder goldnpkr_ladder = {
	3, { RES_K(30), RES_K(15), RES_K(7.5) },
	5, RES_K(5), RES_K(10), CAP_U(4.7)
};

static DISCRETE_SOUND_START(goldnpkr_discrete)
	DISCRETE_INPUT_NOT(NODE_01)
	DISCRETE_INPUT_DATA(NODE_10)
	DISCRETE_DAC_R1(NODE_20, 1, NODE_10, 5, &goldnpkr_ladder)
	DISCRETE_555_ASTABLE_CV(NODE_30, NODE_01, RES_K(1), RES_K(10), CAP_U(0.1), NODE_20, &goldnpkr_555)
	DISCRETE_OUTPUT(NODE_30, 3000)
DISCRETE_SOUND_END

static MACHINE_DRIVER_START(goldnpkr_base)
	MDRV_CPU_ADD_TAG("main", M6502, CPU_CLOCK)
	MDRV_CPU_VBLANK_INT(goldnpkr_vblank, 1)

	MDRV_FRAMES_PER_SECOND(PIXEL_CLOCK / (320.0 * 260))
	MDRV_VBLANK_DURATION(DEFAULT_REAL_60HZ_VBLANK_DURATION)
	MDRV_MACHINE_START(goldnpkr)
	MDRV_MACHINE_RESET(goldnpkr)
	MDRV_NVRAM_HANDLER(generic_0fill)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(256, 256)
	MDRV_VISIBLE_AREA(0, 255, 0, 231)
	MDRV_GFXDECODE(gfxdecode)
	MDRV_PALETTE_LENGTH(256)
	MDRV_PALETTE_INIT(goldnpkr)
	MDRV_VIDEO_START(goldnpkr)
	MDRV_VIDEO_UPDATE(goldnpkr)

	MDRV_SPEAKER_STANDARD_MONO("mono")
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(jokerush)
	MDRV_IMPORT_FROM(goldnpkr_base)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(jokerush_map, 0)
	MDRV_GFXDECODE(four_bank_gfxdecode)
	MDRV_VIDEO_START(four_bank)

	MDRV_SOUND_ADD(DISCRETE, 0)
	MDRV_SOUND_CONFIG(goldnpkr_discrete)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(smb_be4k)
	MDRV_IMPORT_FROM(jokerush)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(smb_be4k_map, 0)
	MDRV_CPU_VBLANK_INT(smb_vblank, 1)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(touksysp)
	MDRV_IMPORT_FROM(goldnpkr_base)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(touksysp_map, 0)
	MDRV_SOUND_ADD(DISCRETE, 0)
	MDRV_SOUND_CONFIG(goldnpkr_discrete)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(phnxjokr)
	MDRV_IMPORT_FROM(goldnpkr_base)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(phnxjokr_map, 0)
	MDRV_PALETTE_INIT(phnxjokr)
	MDRV_VIDEO_START(phnxjokr)

	MDRV_SOUND_ADD(AY8910, MASTER_CLOCK / 4)
	MDRV_SOUND_CONFIG(phnxjokr_ay_intf)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.30)
MACHINE_DRIVER_END

ROM_START(smb_be4k)
	ROM_REGION(0x10000, REGION_CPU1, 0)
	ROM_LOAD("smb1-32_2764.14a", 0x8000, 0x2000, CRC(c152a7b1) SHA1(3f99857b4f927237cb4b4406722eb704f9cfe364))
	ROM_LOAD("smb2-32_2764.13a", 0xa000, 0x2000, CRC(e332b724) SHA1(0257f46f75598f7ec2fa9d9455929d9eb13d3bf1))
	ROM_LOAD("smb3-32_2764.11a", 0xc000, 0x2000, CRC(5aa84150) SHA1(734e9f8a752acd730261fd030428dd53d19a37f9))
	ROM_LOAD("smb4-32_2764.10a", 0xe000, 0x2000, CRC(0a1b644a) SHA1(d85d94567fe0e1e66c35ea0914c4a13f80e737a7))

	ROM_REGION(0x4000, REGION_USER1, 0)
	ROM_LOAD("smba1_2764.4a", 0x0000, 0x2000, CRC(4de28faa) SHA1(bf0b7bd3d1549c3173d3b01fbdb1df707d00d364))
	ROM_LOAD("smb2_2732.3a", 0x2000, 0x1000, CRC(881d28ec) SHA1(463c0ea17cd167402ed134a91ca0105d7a12d5f5))
	ROM_LOAD("smb3_2732.1a", 0x3000, 0x1000, CRC(f64647a5) SHA1(052d876de4fb1f1a4c308fb8c407a939ce57012e))

	ROM_REGION(0x1800, REGION_GFX1, 0)
	ROM_FILL(0x0000, 0x1000, 0x0000)
	ROM_COPY(REGION_USER1, 0x0000, 0x1000, 0x0800)

	ROM_REGION(0x1800, REGION_GFX2, 0)
	ROM_COPY(REGION_USER1, 0x3000, 0x0000, 0x0800)
	ROM_COPY(REGION_USER1, 0x2000, 0x0800, 0x0800)
	ROM_COPY(REGION_USER1, 0x0800, 0x1000, 0x0800)

	ROM_REGION(0x1800, REGION_GFX3, 0)
	ROM_COPY(REGION_USER1, 0x1000, 0x0000, 0x0800)
	ROM_COPY(REGION_USER1, 0x1000, 0x0800, 0x0800)
	ROM_COPY(REGION_USER1, 0x1000, 0x1000, 0x0800)

	ROM_REGION(0x1800, REGION_GFX4, 0)
	ROM_COPY(REGION_USER1, 0x3800, 0x0000, 0x0800)
	ROM_COPY(REGION_USER1, 0x2800, 0x0800, 0x0800)
	ROM_COPY(REGION_USER1, 0x1800, 0x1000, 0x0800)

	ROM_REGION(0x0100, REGION_PROMS, 0)
	ROM_LOAD("smb_82s129.5d", 0x0080, 0x0080, CRC(d45e50ff) SHA1(c9fa48525f042721cc5ccf030431aa1121b32f00))
	ROM_CONTINUE(0x0000, 0x0080)
ROM_END

ROM_START(phnxjokr)
	ROM_REGION(0x10000, REGION_CPU1, 0)
	ROM_LOAD("1.ic4", 0x4000, 0x4000, CRC(bd889cfa) SHA1(1d62dfd66186dfc4a5d32bca99eecab10e7a5ff2))
	ROM_IGNORE(0x4000)

	ROM_REGION(0x8000, REGION_USER1, 0)
	ROM_LOAD("2.ic30", 0x0000, 0x4000, CRC(4cd7c987) SHA1(65dec9bab644bb8e597e8ad9d6c7d0ae2d917b9f))
	ROM_IGNORE(0x4000)
	ROM_LOAD("3.ic38", 0x4000, 0x4000, CRC(d2714443) SHA1(01d812053edcc0f8612fb7e2e63bd23ed74c207e))
	ROM_IGNORE(0x4000)

	ROM_REGION(0x3000, REGION_GFX1, 0)
	ROM_COPY(REGION_USER1, 0x4000, 0x0000, 0x1000)
	ROM_COPY(REGION_USER1, 0x2000, 0x1000, 0x1000)
	ROM_COPY(REGION_USER1, 0x0000, 0x2000, 0x1000)

	ROM_REGION(0x3000, REGION_GFX2, 0)
	ROM_COPY(REGION_USER1, 0x5000, 0x0000, 0x1000)
	ROM_COPY(REGION_USER1, 0x3000, 0x1000, 0x1000)
	ROM_COPY(REGION_USER1, 0x1000, 0x2000, 0x1000)

	ROM_REGION(0x0300, REGION_PROMS, 0)
	ROM_LOAD("129.ic31", 0x0000, 0x0100, CRC(c2054f92) SHA1(be6c9ca2ceef74766c8079fb5a6f6980a30ed4a8))
	ROM_LOAD("129.ic32", 0x0100, 0x0100, CRC(c68a7472) SHA1(e251b43617385cfe068805503b3cda34f803a673))
	ROM_LOAD("129.ic33", 0x0200, 0x0100, CRC(5f500adf) SHA1(25fb932a36d7751739d24324a553c3ace1013d66))
ROM_END

ROM_START(touksysp)
	ROM_REGION(0x10000, REGION_CPU1, 0)
	ROM_LOAD("4313.sub", 0x8000, 0x8000, CRC(59588696) SHA1(88c421747e1146e0d5df21f398166eb3178c843e))

	ROM_REGION(0x1800, REGION_GFX1, 0)
	ROM_FILL(0x0000, 0x1000, 0x0000)
	ROM_LOAD("chars.bin", 0x1000, 0x0800, BAD_DUMP CRC(2c53493f) SHA1(9e71db51499294bb4b16e7d8013e5daf6f1f9d18))

	ROM_REGION(0x1800, REGION_GFX2, 0)
	ROM_LOAD("pk1.4", 0x0000, 0x0800, CRC(c40dfcee) SHA1(095cf657d4ad5f39b8cc79c9aed6ac444b671b77))
	ROM_CONTINUE(0x0000, 0x0800)
	ROM_LOAD("pk2.6", 0x0800, 0x0800, CRC(5d4fa4a2) SHA1(133ebc04168c724b8dbf64e77e01db10dd742905))
	ROM_CONTINUE(0x0800, 0x0800)
	ROM_LOAD("pk4.9", 0x1000, 0x0800, CRC(0667b801) SHA1(b878c5ef792f6dada3d81787d6691d526d6a761b))

	ROM_REGION(0x0100, REGION_PROMS, 0)
	ROM_LOAD("prom.n03", 0x0000, 0x0100, CRC(fa17f40a) SHA1(fac057888c6f75415d86d93e6d0700f5b4b5d3ee))
ROM_END

ROM_START(jokerush)
	ROM_REGION(0x10000, REGION_CPU1, 0)
	ROM_LOAD("jr.sub", 0x8000, 0x8000, CRC(36b7bd79) SHA1(3c9e432ee512be6e5d329ab89e6e5d587924c53f))

	ROM_REGION(0x8000, REGION_USER1, 0)
	ROM_LOAD("1.5l", 0x0000, 0x4000, CRC(1949c708) SHA1(f909caa7b1b6b30ca6c75ade162ae0975227f6ad))
	ROM_LOAD("2.5n", 0x4000, 0x4000, CRC(dce7c83a) SHA1(8fec2fbf5dcde1c1a22952f0214e92548d97a550))

	ROM_REGION(0x1800, REGION_GFX1, 0)
	ROM_COPY(REGION_USER1, 0x0000, 0x0000, 0x0800)
	ROM_COPY(REGION_USER1, 0x0000, 0x0800, 0x0800)
	ROM_COPY(REGION_USER1, 0x5000, 0x1000, 0x0800)

	ROM_REGION(0x1800, REGION_GFX2, 0)
	ROM_COPY(REGION_USER1, 0x1800, 0x0000, 0x0800)
	ROM_COPY(REGION_USER1, 0x0800, 0x0800, 0x0800)
	ROM_COPY(REGION_USER1, 0x5800, 0x1000, 0x0800)

	ROM_REGION(0x1800, REGION_GFX3, 0)
	ROM_COPY(REGION_USER1, 0x0000, 0x0000, 0x0800)
	ROM_COPY(REGION_USER1, 0x0000, 0x0800, 0x0800)
	ROM_COPY(REGION_USER1, 0x6000, 0x1000, 0x0800)

	ROM_REGION(0x1800, REGION_GFX4, 0)
	ROM_COPY(REGION_USER1, 0x3800, 0x0000, 0x0800)
	ROM_COPY(REGION_USER1, 0x2800, 0x0800, 0x0800)
	ROM_COPY(REGION_USER1, 0x6800, 0x1000, 0x0800)

	ROM_REGION(0x0100, REGION_PROMS, 0)
	ROM_LOAD("prom.2m", 0x0000, 0x0100, CRC(c4dcb312) SHA1(777c5c557a8623dd3db7dc558888f3f44ade1890))
ROM_END

GAME(1984, smb_be4k, 0, smb_be4k, smb_be4k, goldnpkr, ROT0, "Bonanza Enterprises, Ltd", "Super Mini-Boy (BE-4000/SMB)", 0)
GAME(198 ? , phnxjokr, 0, phnxjokr, phnxjokr, phnxjokr, ROT0, "STP", "Phoenix Joker (STP, UCGS-80 PCB)", 0)
GAME(1986, touksysp, 0, touksysp, touksysp, touksysp, ROT0, "<unknown>", "Toukyuu System Poker (ROM: NO4313)", 0)
GAME(198 ? , jokerush, 0, jokerush, goldnpkr, jokerush, ROT0, "<unknown>", "Joker Rush!! (SMH-803-J)", 0)

