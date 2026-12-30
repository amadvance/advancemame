// license:BSD-3-Clause
// copyright-holders:Couriersud
#include "driver.h"
#include "cpu/i8039/i8039.h"
#include "sound/samples.h"

/* state of the functions */
static int mario_sh1_last;
static int mario_sh2_last;
static int mario_sh3_state[8];

WRITE8_HANDLER(mario_sh_w)
{
	if (data)
		cpunum_set_input_line(1, 0, ASSERT_LINE);
	else
		cpunum_set_input_line(1, 0, CLEAR_LINE);
}

/**
 * Mario running sample
 */
WRITE8_HANDLER(mario_sh1_w)
{
	if (mario_sh1_last != data) {
		mario_sh1_last = data;
		if (data && sample_playing(0) == 0) sample_start(0, 3, 0);
	}
}

/**
 * Luigi running sample
 */
WRITE8_HANDLER(mario_sh2_w)
{
	if (mario_sh2_last != data) {
		mario_sh2_last = data;
		if (data && sample_playing(1) == 0) sample_start(1, 4, 0);
	}
}

/**
 * Misc samples
 */
WRITE8_HANDLER(mario_sh3_w)
{
	/* Don't trigger the sample if it's still playing */
	if (mario_sh3_state[offset] == data) return;

	mario_sh3_state[offset] = data;
	if (data) {
		switch (offset) {
		case 2 : /* ice */
			sample_start(2, 0, 0);
			break;
		case 6 : /* coin */
			sample_start(2, 1, 0);
			break;
		case 7 : /* skid */
			sample_start(2, 2, 0);
			break;
		}
	}
}

/**
 * Register the state of the sound hardware
 */
void mario_sound_state_save_register(void)
{
	state_save_register_global(mario_sh1_last);
	state_save_register_global(mario_sh2_last);
	state_save_register_global_array(mario_sh3_state);
}

