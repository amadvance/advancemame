// license:BSD-3-Clause
// copyright-holders:Lee Taylor

/**
 * Differences from MAME:
 * - The Tomahawk 777 sound uses the SN76477 implementation of the MAME 0.106
 *   core, which selects the VCO mixer, VCO envelope and SLF control of the VCO
 *   at machine reset instead of in the machine configuration. With the same
 *   component values its VCO sweeps about 100-1400 Hz instead of the 650-2600
 *   Hz of the current MAME SN76477, with a similar sweep rate.
 * - The other Tomahawk 777 effects (sonar, UFO explosion, morse, missile, UFO
 *   and explosion), not emulated in MAME, are synthesized by ear in a custom
 *   stream, as no schematics or recordings of their circuits are available.
 */

#include "driver.h"
#include "sound/samples.h"
#include "sound/sn76477.h"
#include "sound/custom.h"
#include "streams.h"
#include <math.h>

/* Make sure that the sample name definitions in drivers/astrof.c matches these */

#define SAMPLE_FIRE 0
#define SAMPLE_EKILLED 1
#define SAMPLE_WAVE 2
#define SAMPLE_BOSSFIRE 6
#define SAMPLE_FUEL 7
#define SAMPLE_DEATH 8
#define SAMPLE_BOSSHIT 9
#define SAMPLE_BOSSKILL 10

#define CHANNEL_FIRE 0
#define CHANNEL_EXPLOSION 1
#define CHANNEL_WAVE 2 /* Background humm */
#define CHANNEL_BOSSFIRE 2 /* There is no background humm on the boss level */
#define CHANNEL_FUEL 3

/* Make sure that the #define's in sndhrdw/astrof.c matches these */
static const char* astrof_sample_names[] =
{
	"*astrof",
	"fire.wav",
	"ekilled.wav",
	"wave1.wav",
	"wave2.wav",
	"wave3.wav",
	"wave4.wav",
	"bossfire.wav",
	"fuel.wav",
	"death.wav",
	"bosshit.wav",
	"bosskill.wav",
	0 /* end of array */
};

struct Samplesinterface astrof_samples_interface =
{
	4, /* 4 channels */
	astrof_sample_names
};

struct SN76477interface tomahawk_sn76477_interface =
{
	0, /* 4 noise_res (N/C) */
	0, /* 5 filter_res (N/C) */
	0, /* 6 filter_cap (N/C) */
	0, /* 7 decay_res (N/C) */
	0, /* 8 attack_decay_cap (N/C) */
	0, /* 10 attack_res (N/C) */
	RES_K(47), /* 11 amplitude_res */
	RES_K(47), /* 12 feedback_res */
	0, /* 16 vco_voltage (N/C) */
	CAP_U(0.033), /* 17 vco_cap */
	RES_K(33), /* 18 vco_res */
	5.0, /* 19 pitch_voltage */
	RES_K(47), /* 20 slf_res */
	CAP_U(2.2), /* 21 slf_cap */
	0, /* 23 oneshot_cap (N/C) */
	0 /* 24 oneshot_res (N/C) */
};

static int start_explosion = 0;
static int death_playing = 0;
static int bosskill_playing = 0;

/* state of the functions */
static int astrof_sample1_last = 0;
static int astrof_sample2_last = 0;

WRITE8_HANDLER(astrof_sample1_w)
{
	if (death_playing) {
		death_playing = sample_playing(CHANNEL_EXPLOSION);
	}

	if (bosskill_playing) {
		bosskill_playing = sample_playing(CHANNEL_EXPLOSION);
	}

	/* Bit 2 - Explosion trigger */
	if ((data & 0x04) && !(astrof_sample1_last & 0x04)) {
		/*
		 * I *know* that the effect select port will be written shortly
		 * after this one, so this works
		 */
		start_explosion = 1;
	}

	/* Bit 0/1/3 - Background noise */
	if ((data & 0x08) != (astrof_sample1_last & 0x08)) {
		if (data & 0x08) {
			int sample = SAMPLE_WAVE + (data & 3);
			sample_start(CHANNEL_WAVE, sample, 1);
		} else {
			sample_stop(CHANNEL_WAVE);
		}
	}

	/* Bit 4 - Boss Laser */
	if ((data & 0x10) && !(astrof_sample1_last & 0x10)) {
		if (!bosskill_playing) {
			sample_start(CHANNEL_BOSSFIRE, SAMPLE_BOSSFIRE, 0);
		}
	}

	/* Bit 5 - Fire */
	if ((data & 0x20) && !(astrof_sample1_last & 0x20)) {
		if (!bosskill_playing) {
			sample_start(CHANNEL_FIRE, SAMPLE_FIRE, 0);
		}
	}

	/* Bit 6 - Don't know. Probably something to do with the explosion sounds */

	/* Bit 7 - Don't know. Maybe a global sound enable bit? */

	astrof_sample1_last = data;
}

WRITE8_HANDLER(astrof_sample2_w)
{
	/* Bit 0-2 Explosion select (triggered by Bit 2 of the other port */
	if (start_explosion) {
		if (data & 0x04) {
			/*
			 * This is really a compound effect, made up of I believe 3 sound
			 * effects, but since our sample contains them all, disable playing
			 * the other effects while the explosion is playing
			 */
			if (!bosskill_playing) {
				sample_start(CHANNEL_EXPLOSION, SAMPLE_BOSSKILL, 0);
				bosskill_playing = 1;
			}
		} else if (data & 0x02) {
			sample_start(CHANNEL_EXPLOSION, SAMPLE_BOSSHIT, 0);
		} else if (data & 0x01) {
			sample_start(CHANNEL_EXPLOSION, SAMPLE_EKILLED, 0);
		} else {
			if (!death_playing) {
				sample_start(CHANNEL_EXPLOSION, SAMPLE_DEATH, 0);
				death_playing = 1;
			}
		}

		start_explosion = 0;
	}

	/* Bit 3 - Low Fuel Warning */
	if ((data & 0x08) && !(astrof_sample2_last & 0x08)) {
		sample_start(CHANNEL_FUEL, SAMPLE_FUEL, 0);
	}

	astrof_sample2_last = data;
}

/**
 * Tomahawk 777 synthesized sounds
 *
 * No schematics or recordings of the Tomahawk 777 sound board are available,
 * so all the effects except the UFO under water SN76477 are synthesized by ear,
 * taking the character of the analog effects of the related Astro Fighter
 * board, and the behavior of each line from how the game drives it:
 *
 * D0 sonar           level, on for the whole life of the player
 * D1 UFO explosion   pulse of ~13 frames
 * D2 morse           pulses of 2 and 7 frames (dots and dashes)
 * D3 missile         pulse of 1-2 frames
 * D4 UFO             level of ~0.5 s, used only by rev 1
 * D6 explosion       level of ~44 frames, at the player death
 */

#define TOMAHAWK_RATE 32000
#define TOMAHAWK_SINE_BITS 10
#define TOMAHAWK_SINE_SIZE (1 << TOMAHAWK_SINE_BITS)

/* below this level an envelope is considered ended and its effect skipped */
#define TOMAHAWK_ENV_MIN 0.0005f

static sound_stream* tomahawk_stream;
static float tomahawk_sine[TOMAHAWK_SINE_SIZE];
static int tomahawk_last;
static UINT32 tomahawk_noise;

/* decay multipliers per sample, computed from the time constants */
static float tomahawk_sonar_decay;
static float tomahawk_ufoexp_decay;
static float tomahawk_missile_decay;
static float tomahawk_missile_sweep;
static float tomahawk_exp_decay;
static float tomahawk_exp_sweep;
static float tomahawk_gate_step;

static int tomahawk_sonar_timer;
static float tomahawk_sonar_env;
static float tomahawk_sonar_phase;

static float tomahawk_ufoexp_env;
static float tomahawk_ufoexp_lp;

static float tomahawk_morse_env;
static float tomahawk_morse_phase;
static float tomahawk_morse_lp;

static float tomahawk_missile_env;
static float tomahawk_missile_freq;
static float tomahawk_missile_phase;
static float tomahawk_missile_lp;

static float tomahawk_ufo_env;
static float tomahawk_ufo_phase;
static float tomahawk_ufo_lfo;

static float tomahawk_exp_env;
static float tomahawk_exp_cut;
static float tomahawk_exp_lp1;
static float tomahawk_exp_lp2;
static float tomahawk_exp_rumble;

#define TOMAHAWK_SONAR_FREQ 1200.0f
#define TOMAHAWK_SONAR_PERIOD (TOMAHAWK_RATE * 3 / 2)
#define TOMAHAWK_MORSE_FREQ 1000.0f
#define TOMAHAWK_MISSILE_FREQ_START 2400.0f
#define TOMAHAWK_MISSILE_FREQ_END 300.0f
#define TOMAHAWK_UFO_FREQ 900.0f
#define TOMAHAWK_UFO_DEPTH 300.0f
#define TOMAHAWK_UFO_LFO 10.0f
#define TOMAHAWK_EXP_CUT_START 4000.0f
#define TOMAHAWK_EXP_CUT_END 300.0f

static float tomahawk_decay(float tau)
{
	return expf(-1.0f / (tau * TOMAHAWK_RATE));
}

/* one pole low pass coefficient, the approximation is good for fc much lower than the rate */
static float tomahawk_lp(float fc)
{
	float a = 2.0f * M_PI * fc / TOMAHAWK_RATE;

	return a < 1.0f ? a : 1.0f;
}

static float tomahawk_sin(float phase)
{
	return tomahawk_sine[(int)(phase * TOMAHAWK_SINE_SIZE) & (TOMAHAWK_SINE_SIZE - 1)];
}

static void tomahawk_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int len)
{
	stream_sample_t* buffer = outputs[0];
	int sonar_on = tomahawk_last & 0x01;
	int morse_on = tomahawk_last & 0x04;
	int ufo_on = tomahawk_last & 0x10;

	/* skip all the computation when silent, which is most of the time */
	if (!sonar_on && !morse_on && !ufo_on
		&& tomahawk_sonar_env < TOMAHAWK_ENV_MIN
		&& tomahawk_ufoexp_env < TOMAHAWK_ENV_MIN
		&& tomahawk_morse_env < TOMAHAWK_ENV_MIN
		&& tomahawk_missile_env < TOMAHAWK_ENV_MIN
		&& tomahawk_ufo_env < TOMAHAWK_ENV_MIN
		&& tomahawk_exp_env < TOMAHAWK_ENV_MIN) {
		memset(buffer, 0, len * sizeof(*buffer));
		return;
	}

	while (len-- > 0) {
		float out = 0;
		float noise;
		int v;

		/* 17 bit LFSR white noise */
		tomahawk_noise = (tomahawk_noise >> 1) | ((((tomahawk_noise >> 0) ^ (tomahawk_noise >> 3)) & 1) << 16);
		noise = (tomahawk_noise & 1) ? 1.0f : -1.0f;

		/* sonar: a sine ping repeated while the line is on, with a small downward chirp */
		if (sonar_on && --tomahawk_sonar_timer <= 0) {
			tomahawk_sonar_timer = TOMAHAWK_SONAR_PERIOD;
			tomahawk_sonar_env = 1.0f;
		}
		if (tomahawk_sonar_env >= TOMAHAWK_ENV_MIN) {
			tomahawk_sonar_phase += TOMAHAWK_SONAR_FREQ * (0.92f + 0.08f * tomahawk_sonar_env) / TOMAHAWK_RATE;
			out += 0.30f * tomahawk_sonar_env * tomahawk_sin(tomahawk_sonar_phase);
			tomahawk_sonar_env *= tomahawk_sonar_decay;
		}

		/* UFO explosion: short low passed noise burst getting darker */
		if (tomahawk_ufoexp_env >= TOMAHAWK_ENV_MIN) {
			tomahawk_ufoexp_lp += tomahawk_lp(400.0f + 2600.0f * tomahawk_ufoexp_env) * (noise - tomahawk_ufoexp_lp);
			out += 0.58f * tomahawk_ufoexp_env * tomahawk_ufoexp_lp;
			tomahawk_ufoexp_env *= tomahawk_ufoexp_decay;
		}

		/* morse: softened square wave beep gated by the line */
		if (morse_on) {
			tomahawk_morse_env += tomahawk_gate_step;
			if (tomahawk_morse_env > 1.0f)
				tomahawk_morse_env = 1.0f;
		} else {
			tomahawk_morse_env -= tomahawk_gate_step;
			if (tomahawk_morse_env < 0.0f)
				tomahawk_morse_env = 0.0f;
		}
		if (tomahawk_morse_env >= TOMAHAWK_ENV_MIN) {
			tomahawk_morse_phase += TOMAHAWK_MORSE_FREQ / TOMAHAWK_RATE;
			tomahawk_morse_lp += tomahawk_lp(3000.0f) * ((tomahawk_morse_phase - (int)tomahawk_morse_phase < 0.5f ? 1.0f : -1.0f) - tomahawk_morse_lp);
			out += 0.18f * tomahawk_morse_env * tomahawk_morse_lp;
		}

		/* missile: square wave falling in pitch mixed with noise */
		if (tomahawk_missile_env >= TOMAHAWK_ENV_MIN) {
			tomahawk_missile_freq = TOMAHAWK_MISSILE_FREQ_END + (tomahawk_missile_freq - TOMAHAWK_MISSILE_FREQ_END) * tomahawk_missile_sweep;
			tomahawk_missile_phase += tomahawk_missile_freq / TOMAHAWK_RATE;
			tomahawk_missile_lp += tomahawk_lp(tomahawk_missile_freq) * (noise - tomahawk_missile_lp);
			out += tomahawk_missile_env * (0.16f * (tomahawk_missile_phase - (int)tomahawk_missile_phase < 0.5f ? 1.0f : -1.0f) + 0.35f * tomahawk_missile_lp);
			tomahawk_missile_env *= tomahawk_missile_decay;
		}

		/* UFO: warbling triangle wave gated by the line */
		if (ufo_on) {
			tomahawk_ufo_env += tomahawk_gate_step;
			if (tomahawk_ufo_env > 1.0f)
				tomahawk_ufo_env = 1.0f;
		} else {
			tomahawk_ufo_env -= tomahawk_gate_step;
			if (tomahawk_ufo_env < 0.0f)
				tomahawk_ufo_env = 0.0f;
		}
		if (tomahawk_ufo_env >= TOMAHAWK_ENV_MIN) {
			float t;

			tomahawk_ufo_lfo += TOMAHAWK_UFO_LFO / TOMAHAWK_RATE;
			tomahawk_ufo_phase += (TOMAHAWK_UFO_FREQ + TOMAHAWK_UFO_DEPTH * tomahawk_sin(tomahawk_ufo_lfo)) / TOMAHAWK_RATE;
			t = tomahawk_ufo_phase - (int)tomahawk_ufo_phase;
			out += 0.30f * tomahawk_ufo_env * (t < 0.5f ? 4.0f * t - 1.0f : 3.0f - 4.0f * t);
		}

		/* explosion: two pole low passed noise with a falling cutoff over a low rumble */
		if (tomahawk_exp_env >= TOMAHAWK_ENV_MIN) {
			float a;

			tomahawk_exp_cut = TOMAHAWK_EXP_CUT_END + (tomahawk_exp_cut - TOMAHAWK_EXP_CUT_END) * tomahawk_exp_sweep;
			a = tomahawk_lp(tomahawk_exp_cut);
			tomahawk_exp_lp1 += a * (noise - tomahawk_exp_lp1);
			tomahawk_exp_lp2 += a * (tomahawk_exp_lp1 - tomahawk_exp_lp2);
			tomahawk_exp_rumble += tomahawk_lp(120.0f) * (noise - tomahawk_exp_rumble);
			out += tomahawk_exp_env * (0.42f * tomahawk_exp_lp2 + 0.70f * tomahawk_exp_rumble);
			tomahawk_exp_env *= tomahawk_exp_decay;
		}

		v = (int)(out * 32767.0f);
		if (v > 32767)
			v = 32767;
		else if (v < -32768)
			v = -32768;
		*buffer++ = v;
	}

	/* keep the phases small to preserve the float precision */
	tomahawk_sonar_phase -= (int)tomahawk_sonar_phase;
	tomahawk_morse_phase -= (int)tomahawk_morse_phase;
	tomahawk_missile_phase -= (int)tomahawk_missile_phase;
	tomahawk_ufo_phase -= (int)tomahawk_ufo_phase;
	tomahawk_ufo_lfo -= (int)tomahawk_ufo_lfo;
}

static void tomahawk_sh_reset(void* token)
{
	tomahawk_last = 0;
	tomahawk_noise = 1;
	tomahawk_sonar_timer = 0;
	tomahawk_sonar_env = 0;
	tomahawk_ufoexp_env = 0;
	tomahawk_morse_env = 0;
	tomahawk_missile_env = 0;
	tomahawk_ufo_env = 0;
	tomahawk_exp_env = 0;
}

static void* tomahawk_sh_start(int clock, const struct CustomSound_interface* config)
{
	int i;

	for (i = 0; i < TOMAHAWK_SINE_SIZE; ++i)
		tomahawk_sine[i] = sin(2 * M_PI * i / TOMAHAWK_SINE_SIZE);

	tomahawk_sonar_decay = tomahawk_decay(0.22f);
	tomahawk_ufoexp_decay = tomahawk_decay(0.18f);
	tomahawk_missile_decay = tomahawk_decay(0.20f);
	tomahawk_missile_sweep = tomahawk_decay(0.12f);
	tomahawk_exp_decay = tomahawk_decay(0.80f);
	tomahawk_exp_sweep = tomahawk_decay(0.70f);

	/* 3 ms attack and release of the gated tones to avoid clicks */
	tomahawk_gate_step = 1.0f / (0.003f * TOMAHAWK_RATE);

	tomahawk_stream = stream_create(0, 1, TOMAHAWK_RATE, 0, tomahawk_update);

	tomahawk_sh_reset(0);

	return auto_malloc(1);
}

struct CustomSound_interface tomahawk_custom_interface =
{
	tomahawk_sh_start,
	0,
	tomahawk_sh_reset
};

MACHINE_RESET(tomahawk)
{
	/* only the VCO is mixed, it is also the envelope and the SLF modulates it */
	SN76477_mixer_w(0, 0);
	SN76477_envelope_w(0, 0);
	SN76477_vco_w(0, 1);
	SN76477_enable_w(0, 1);

	/* the global enable is shared by all the drivers and survives a reset */
	sound_global_enable(1);
}

WRITE8_HANDLER(tomahawk_audio_w)
{
	int rising = data & ~tomahawk_last;

	/* bring the stream up to date before changing the effects state */
	stream_update(tomahawk_stream, 0);

	/* D0 - sonar, the first ping starts immediately */
	if (rising & 0x01)
		tomahawk_sonar_timer = 0;

	/* D1 - UFO explosion */
	if (rising & 0x02)
		tomahawk_ufoexp_env = 1.0f;

	/* D2 - morse, gated in the stream */

	/* D3 - missile */
	if (rising & 0x08) {
		tomahawk_missile_env = 1.0f;
		tomahawk_missile_freq = TOMAHAWK_MISSILE_FREQ_START;
	}

	/* D4 - UFO, gated in the stream */

	/* D5 - UFO under water */
	SN76477_enable_w(0, (~data >> 5) & 0x01);

	/* D6 - explosion, it always lasts ~44 frames, so only the start is used */
	if (rising & 0x40) {
		tomahawk_exp_env = 1.0f;
		tomahawk_exp_cut = TOMAHAWK_EXP_CUT_START;
	}

	/* D7 - sound enable bit */
	sound_global_enable(data & 0x80);

	tomahawk_last = data;
}

/**
 * Register the state of the sound hardware
 */
void astrof_sound_state_save_register(void)
{
	state_save_register_global(start_explosion);
	state_save_register_global(death_playing);
	state_save_register_global(bosskill_playing);
	state_save_register_global(astrof_sample1_last);
	state_save_register_global(astrof_sample2_last);
	state_save_register_global_array(tomahawk_sine);
	state_save_register_global(tomahawk_last);
	state_save_register_global(tomahawk_noise);
	state_save_register_global(tomahawk_sonar_decay);
	state_save_register_global(tomahawk_ufoexp_decay);
	state_save_register_global(tomahawk_missile_decay);
	state_save_register_global(tomahawk_missile_sweep);
	state_save_register_global(tomahawk_exp_decay);
	state_save_register_global(tomahawk_exp_sweep);
	state_save_register_global(tomahawk_gate_step);
	state_save_register_global(tomahawk_sonar_timer);
	state_save_register_global(tomahawk_sonar_env);
	state_save_register_global(tomahawk_sonar_phase);
	state_save_register_global(tomahawk_ufoexp_env);
	state_save_register_global(tomahawk_ufoexp_lp);
	state_save_register_global(tomahawk_morse_env);
	state_save_register_global(tomahawk_morse_phase);
	state_save_register_global(tomahawk_morse_lp);
	state_save_register_global(tomahawk_missile_env);
	state_save_register_global(tomahawk_missile_freq);
	state_save_register_global(tomahawk_missile_phase);
	state_save_register_global(tomahawk_missile_lp);
	state_save_register_global(tomahawk_ufo_env);
	state_save_register_global(tomahawk_ufo_phase);
	state_save_register_global(tomahawk_ufo_lfo);
	state_save_register_global(tomahawk_exp_env);
	state_save_register_global(tomahawk_exp_cut);
	state_save_register_global(tomahawk_exp_lp1);
	state_save_register_global(tomahawk_exp_lp2);
	state_save_register_global(tomahawk_exp_rumble);
}

