// license:BSD-3-Clause
// copyright-holders:Brad Oliver, Nicola Salmoria
/*
 * Atari Battle Zone hardware
 */

#include "sound/custom.h"

READ8_HANDLER(bzone_IN0_r);

WRITE8_HANDLER(bzone_sounds_w);

void* bzone_sh_start(int clock, const struct CustomSound_interface* config);

WRITE8_HANDLER(redbaron_sounds_w);
WRITE8_HANDLER(redbaron_pokey_w);

void* redbaron_sh_start(int clock, const struct CustomSound_interface* config);

void bzone_sound_state_save_register(void);

