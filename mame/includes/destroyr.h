// license:BSD-3-Clause
// copyright-holders:Stefan Jokisch, Ryan Holtz

#ifndef DESTROYR_H
#define DESTROYR_H

#include "sound/discrete.h"

#define DESTROYR_ATTRACT NODE_01
#define DESTROYR_NOISE NODE_02
#define DESTROYR_MOTOR_SPEED NODE_03
#define DESTROYR_SONGATE NODE_04
#define DESTROYR_LAUNCH NODE_05
#define DESTROYR_EXPLO NODE_06
#define DESTROYR_SONLAT NODE_07
#define DESTROYR_HE NODE_08
#define DESTROYR_LE NODE_09

extern struct discrete_sound_block destroyr_sound[];

#endif

void destroyr_video_state_save_register(void);

