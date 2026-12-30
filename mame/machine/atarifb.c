// license:BSD-3-Clause
// copyright-holders:Mike Balfour, Patrick Lawrence, Brad Oliver
/*
 * Atari Football hardware
 */

#include "driver.h"
#include "atarifb.h"
#include "artwork.h"
#include "sound/discrete.h"

static int CTRLD;
static int sign_x_1, sign_y_1;
static int sign_x_2, sign_y_2;
static int sign_x_3, sign_y_3;
static int sign_x_4, sign_y_4;

/* state of the functions */
static int atarifb_in0_counter_x;
static int atarifb_in0_counter_y;
static int atarifb_in2_counter_x;
static int atarifb_in2_counter_y;
static int trackball_x[4];
static int trackball_y[4];

WRITE8_HANDLER(atarifb_out1_w)
{
	CTRLD = data;

	discrete_sound_w(ATARIFB_WHISTLE_EN, data & 0x01); /* Whistle */
	discrete_sound_w(ATARIFB_HIT_EN, data & 0x02); /* Hit */
	discrete_sound_w(ATARIFB_ATTRACT_EN, data & 0x10); /* Attract */
	discrete_sound_w(ATARIFB_NOISE_EN, data & 0x04); /* Noise Enable / Kicker */

	if (GAME_IS_SOCCER) {
		/* bit 0 = whistle */
		/* bit 1 = hit */
		/* bit 2 = kicker */
		/* bit 3 = unused */
		/* bit 4 = 2/4 Player LED */	/* Say what? */
		/* bit 5-6 = trackball CTRL bits */
		/* bit 7 = Rule LED */
/* set_led_status(0,data & 0x10);  // !!!!!!!!!! Is this correct???? */
		set_led_status(1, data & 0x80);
	}

	if (GAME_IS_FOOTBALL4)
		coin_counter_w(1, data & 0x80);

	if (GAME_IS_BASEBALL) {
		if (data & 0x80) {
			/* Invert video */
			palette_set_color(2, 0x00, 0x00, 0x00); /* black  */
			palette_set_color(0, 0xff, 0xff, 0xff); /* white  */
		} else {
			/* Regular video */
			palette_set_color(0, 0x00, 0x00, 0x00); /* black  */
			palette_set_color(2, 0xff, 0xff, 0xff); /* white  */
		}
	}
}

WRITE8_HANDLER(atarifb_out2_w)
{
	discrete_sound_w(ATARIFB_CROWD_DATA, data & 0x0f); /* Crowd */

	coin_counter_w(0, data & 0x10);

	if (GAME_IS_SOCCER) {
		coin_counter_w(1, data & 0x20);
		coin_counter_w(2, data & 0x40);
	}
}

WRITE8_HANDLER(atarifb_out3_w)
{
	int loop = cpu_getiloops();

	switch (loop) {
	case 0x00 :
		/* Player 1 play select lamp */
		atarifb_lamp1 = data;
		artwork_show("ledleft0", (atarifb_lamp1 >> 0) & 1);
		artwork_show("ledleft1", (atarifb_lamp1 >> 1) & 1);
		artwork_show("ledleft2", (atarifb_lamp1 >> 2) & 1);
		artwork_show("ledleft3", (atarifb_lamp1 >> 3) & 1);
		break;
	case 0x01 :
		break;
	case 0x02 :
		/* Player 2 play select lamp */
		atarifb_lamp2 = data;
		artwork_show("ledright0", (atarifb_lamp2 >> 0) & 1);
		artwork_show("ledright1", (atarifb_lamp2 >> 1) & 1);
		artwork_show("ledright2", (atarifb_lamp2 >> 2) & 1);
		artwork_show("ledright3", (atarifb_lamp2 >> 3) & 1);
		break;
	case 0x03 :
		break;
	}
}

READ8_HANDLER(atarifb_in0_r)
{
	if ((CTRLD & 0x20) == 0x00) {
		int val;

		val = (sign_y_2 >> 7) |
			(sign_x_2 >> 6) |
			(sign_y_1 >> 5) |
			(sign_x_1 >> 4) |
			input_port_0_r(offset);
		return val;
	} else {
		int new_x, new_y;

		/* Read player 1 trackball */
		new_x = readinputport(3);
		if (new_x != atarifb_in0_counter_x) {
			sign_x_1 = (new_x - atarifb_in0_counter_x) & 0x80;
			atarifb_in0_counter_x = new_x;
		}

		new_y = readinputport(2);
		if (new_y != atarifb_in0_counter_y) {
			sign_y_1 = (new_y - atarifb_in0_counter_y) & 0x80;
			atarifb_in0_counter_y = new_y;
		}

		return ((atarifb_in0_counter_y & 0x0f) << 4) | (atarifb_in0_counter_x & 0x0f);
	}
}

READ8_HANDLER(atarifb_in2_r)
{
	if ((CTRLD & 0x20) == 0x00) {
		return input_port_1_r(offset);
	} else {
		int new_x, new_y;

		/* Read player 2 trackball */
		new_x = readinputport(5);
		if (new_x != atarifb_in2_counter_x) {
			sign_x_2 = (new_x - atarifb_in2_counter_x) & 0x80;
			atarifb_in2_counter_x = new_x;
		}

		new_y = readinputport(4);
		if (new_y != atarifb_in2_counter_y) {
			sign_y_2 = (new_y - atarifb_in2_counter_y) & 0x80;
			atarifb_in2_counter_y = new_y;
		}

		return ((atarifb_in2_counter_y & 0x0f) << 4) | (atarifb_in2_counter_x & 0x0f);
	}
}

READ8_HANDLER(atarifb4_in0_r)
{
	/* LD1 and LD2 low, return sign bits */
	if ((CTRLD & 0x60) == 0x00) {
		int val;

		val = (sign_x_4 >> 7) |
			(sign_y_4 >> 6) |
			(sign_x_2 >> 5) |
			(sign_y_2 >> 4) |
			(sign_x_3 >> 3) |
			(sign_y_3 >> 2) |
			(sign_x_1 >> 1) |
			(sign_y_1 >> 0);
		return val;
	} else if ((CTRLD & 0x60) == 0x60) {
		/* LD1 and LD2 both high, return Team 1 right player (player 1) */
		int new_x, new_y;

		/* Read player 1 trackball */
		new_x = readinputport(4);
		if (new_x != trackball_x[0]) {
			sign_x_1 = (new_x - trackball_x[0]) & 0x80;
			trackball_x[0] = new_x;
		}

		new_y = readinputport(3);
		if (new_y != trackball_y[0]) {
			sign_y_1 = (new_y - trackball_y[0]) & 0x80;
			trackball_y[0] = new_y;
		}

		return ((trackball_y[0] & 0x0f) << 4) | (trackball_x[0] & 0x0f);
	} else if ((CTRLD & 0x60) == 0x40) {
		/* LD1 high, LD2 low, return Team 1 left player (player 2) */
		int new_x, new_y;

		/* Read player 2 trackball */
		new_x = readinputport(6);
		if (new_x != trackball_x[1]) {
			sign_x_2 = (new_x - trackball_x[1]) & 0x80;
			trackball_x[1] = new_x;
		}

		new_y = readinputport(5);
		if (new_y != trackball_y[1]) {
			sign_y_2 = (new_y - trackball_y[1]) & 0x80;
			trackball_y[1] = new_y;
		}

		return ((trackball_y[1] & 0x0f) << 4) | (trackball_x[1] & 0x0f);
	} else return 0;
}

READ8_HANDLER(atarifb4_in2_r)
{
	if ((CTRLD & 0x40) == 0x00) {
		return input_port_2_r(offset);
	} else if ((CTRLD & 0x60) == 0x60) {
		/* LD1 and LD2 both high, return Team 2 right player (player 3) */
		int new_x, new_y;

		/* Read player 3 trackball */
		new_x = readinputport(8);
		if (new_x != trackball_x[2]) {
			sign_x_3 = (new_x - trackball_x[2]) & 0x80;
			trackball_x[2] = new_x;
		}

		new_y = readinputport(7);
		if (new_y != trackball_y[2]) {
			sign_y_3 = (new_y - trackball_y[2]) & 0x80;
			trackball_y[2] = new_y;
		}

		return ((trackball_y[2] & 0x0f) << 4) | (trackball_x[2] & 0x0f);
	} else if ((CTRLD & 0x60) == 0x40) {
		/* LD1 high, LD2 low, return Team 2 left player (player 4) */
		int new_x, new_y;

		/* Read player 4 trackball */
		new_x = readinputport(10);
		if (new_x != trackball_x[3]) {
			sign_x_4 = (new_x - trackball_x[3]) & 0x80;
			trackball_x[3] = new_x;
		}

		new_y = readinputport(9);
		if (new_y != trackball_y[3]) {
			sign_y_4 = (new_y - trackball_y[3]) & 0x80;
			trackball_y[3] = new_y;
		}

		return ((trackball_y[3] & 0x0f) << 4) | (trackball_x[3] & 0x0f);
	} else return 0;
}

/**
 * Register the state of the machine
 */
void atarifb_machine_state_save_register(void)
{
	state_save_register_global(CTRLD);
	state_save_register_global(sign_x_1);
	state_save_register_global(sign_y_1);
	state_save_register_global(sign_x_2);
	state_save_register_global(sign_y_2);
	state_save_register_global(sign_x_3);
	state_save_register_global(sign_y_3);
	state_save_register_global(sign_x_4);
	state_save_register_global(sign_y_4);
	state_save_register_global(atarifb_in0_counter_x);
	state_save_register_global(atarifb_in0_counter_y);
	state_save_register_global(atarifb_in2_counter_x);
	state_save_register_global(atarifb_in2_counter_y);
	state_save_register_global_array(trackball_x);
	state_save_register_global_array(trackball_y);
}

