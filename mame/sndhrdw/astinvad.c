// license:BSD-3-Clause
// copyright-holders:Lee Taylor
/*
 * updated: 1997-04-09 08:46 TT
 * updated  20-3-1998 LT Added colour changes on base explosion
 * updated  02-6-1998 HJB copied from 8080bw and removed unneeded code
 *
 * Author      : Tormod Tjaberg
 * Created     : 1997-04-09
 * Description : Sound routines for the 'astinvad' games
 *
 * The samples were taken from Michael Strutt's (mstrutt@pixie.co.za)
 * excellent space invader emulator and converted to signed samples so
 * they would work under SEAL. The port info was also gleaned from
 * his emulator. These sounds should also work on all the invader games.
 */

#include "driver.h"
#include "sound/samples.h"

extern void astinvad_set_flash(int flag);

static const char* astinvad_sample_names[] =
{
	"*invaders",
	"0.wav",
	"1.wav",
	"2.wav",
	"3.wav",
	"4.wav",
	"5.wav",
	"6.wav",
	"7.wav",
	"8.wav",
	0 /* end of array */
};

/* sample sound IDs - must match sample file name table above */
enum {
	SND_UFO = 0,
	SND_SHOT,
	SND_BASEHIT,
	SND_INVADERHIT,
	SND_FLEET1,
	SND_FLEET2,
	SND_FLEET3,
	SND_FLEET4,
	SND_UFOHIT
};

struct Samplesinterface astinvad_samples_interface =
{
	6, /* channels */
	astinvad_sample_names
};

/* state of the functions */
static int astinvad_sound1_state;
static int astinvad_sound2_state;
static int spaceint_sound1_state;
static int spaceint_sound2_state;

WRITE8_HANDLER(astinvad_sound1_w)
{
	int bitsGoneHi = data & ~astinvad_sound1_state;

	sound_global_enable(data & 0x20);

	if (!(data & 1)) {
		sample_stop(0);
	}

	if (bitsGoneHi & 0x01) sample_start(0, SND_UFO, 1);
	if (bitsGoneHi & 0x02) sample_start(1, SND_SHOT, 0);
	if (bitsGoneHi & 0x04) sample_start(2, SND_BASEHIT, 0);
	if (bitsGoneHi & 0x08) sample_start(3, SND_INVADERHIT, 0);

	astinvad_set_flash(data & 0x04); /* LT 20-3-1998 */

	astinvad_sound1_state = data;
}

WRITE8_HANDLER(astinvad_sound2_w)
{
	int bitsGoneHi = data & ~astinvad_sound2_state;

	if (bitsGoneHi & 0x01) sample_start(5, SND_FLEET1, 0);
	if (bitsGoneHi & 0x02) sample_start(5, SND_FLEET2, 0);
	if (bitsGoneHi & 0x04) sample_start(5, SND_FLEET3, 0);
	if (bitsGoneHi & 0x08) sample_start(5, SND_FLEET4, 0);
	if (bitsGoneHi & 0x10) sample_start(4, SND_UFOHIT, 0);

	flip_screen_set(readinputport(3) & data & 0x20);

	astinvad_sound2_state = data;
}

WRITE8_HANDLER(spaceint_sound1_w)
{
	int bitsGoneHi = data & ~spaceint_sound1_state;

	if (!(data & 0x08)) {
		sample_stop(0);
	}

	if (bitsGoneHi & 0x01) sample_start(1, SND_SHOT, 0);
	if (bitsGoneHi & 0x02) sample_start(2, SND_BASEHIT, 0);
	if (bitsGoneHi & 0x04) sample_start(4, SND_UFOHIT, 0);
	if (bitsGoneHi & 0x08) sample_start(0, SND_UFO, 1);

	if (bitsGoneHi & 0x10) sample_start(5, SND_FLEET1, 0);
	if (bitsGoneHi & 0x20) sample_start(5, SND_FLEET2, 0);
	if (bitsGoneHi & 0x40) sample_start(5, SND_FLEET3, 0);
	if (bitsGoneHi & 0x80) sample_start(5, SND_FLEET4, 0);

	spaceint_sound1_state = data;
}

WRITE8_HANDLER(spaceint_sound2_w)
{
	int bitsGoneHi = data & ~spaceint_sound2_state;

	sound_global_enable(data & 0x02);

	if (bitsGoneHi & 0x04) sample_start(3, SND_INVADERHIT, 0);

	flip_screen_set(readinputport(3) & data & 0x80);

	spaceint_sound2_state = data;
}

/**
 * Register the state of the sound hardware
 */
void astinvad_sound_state_save_register(void)
{
	state_save_register_global(astinvad_sound1_state);
	state_save_register_global(astinvad_sound2_state);
	state_save_register_global(spaceint_sound1_state);
	state_save_register_global(spaceint_sound2_state);
}

