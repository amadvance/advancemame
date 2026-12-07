// license:BSD-3-Clause
// copyright-holders:Frank Palazzolo
#include "sound/discrete.h"

WRITE8_HANDLER( blockade_videoram_w );

VIDEO_START( blockade );
VIDEO_UPDATE( blockade );

extern struct Samplesinterface blockade_samples_interface;
extern struct discrete_sound_block blockade_discrete_interface[];

WRITE8_HANDLER( blockade_sound_freq_w );
WRITE8_HANDLER( blockade_env_on_w );
WRITE8_HANDLER( blockade_env_off_w );
