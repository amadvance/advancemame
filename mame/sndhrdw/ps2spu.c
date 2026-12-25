// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 sound processor, SPU2.
 *
 * It has two cores with 24 voices each, like the one of the PlayStation, and with 2 MB
 * of memory. The output of the first core is an input of the second one.
 *
 * The voices are mixed in blocks of one millisecond, and the registers written in the
 * same block have effect from the start of the next one.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator, with the mix
 * controls, the envelopes, the noise and the pitch modulation of the hardware.
 */

#include "ps2.h"
#include "ps2iop.h"
#include "sndintrf.h"
#include "streams.h"
#include "sound/custom.h"

#define SPU_RATE 48000
#define SPU_BLOCK 48 /* samples mixed together */
#define SPU_VOICES 24
#define SPU_RAM_SIZE 0x200000
#define SPU_RAM_MASK (SPU_RAM_SIZE - 1)
#define ADPCM_SAMPLES 28
#define INPUT_SAMPLES 256 /* samples in a block of the memory input */
#define INPUT_SIZE (INPUT_SAMPLES * 4)

/* registers of a core */
#define SPU_PMON 0x180
#define SPU_NON 0x184
#define SPU_VMIXL 0x188
#define SPU_VMIXEL 0x18c
#define SPU_VMIXR 0x190
#define SPU_VMIXER 0x194
#define SPU_MMIX 0x198
#define SPU_ATTR 0x19a
#define SPU_IRQA 0x19c
#define SPU_KON 0x1a0
#define SPU_KOFF 0x1a4
#define SPU_TSA 0x1a8
#define SPU_DATA 0x1ac
#define SPU_ADMAS 0x1b0
#define SPU_VOICE_ADDRESS 0x1c0
#define SPU_ESA 0x2e0
#define SPU_REVERB_ADDRESS 0x2e4
#define SPU_EEA 0x33c
#define SPU_ENDX 0x340
#define SPU_STATX 0x344

/* registers with a different position of the second core */
#define SPU_MVOLL 0x760
#define SPU_MVOLR 0x762
#define SPU_EVOLL 0x764
#define SPU_EVOLR 0x766
#define SPU_AVOLL 0x768
#define SPU_AVOLR 0x76a
#define SPU_BVOLL 0x76c
#define SPU_BVOLR 0x76e
#define SPU_REVERB_COEFFICIENT 0x774
#define SPU_CORE_VOLUME 0x28

#define SPU_SPDIF_OUT 0x7c0
#define SPU_IRQINFO 0x7c2

/* registers of a voice */
#define VOICE_VOLL 0x0
#define VOICE_VOLR 0x2
#define VOICE_PITCH 0x4
#define VOICE_ADSR1 0x6
#define VOICE_ADSR2 0x8
#define VOICE_ENVX 0xa
#define VOICE_VOLXL 0xc
#define VOICE_VOLXR 0xe

#define ATTR_REVERB 0x0080
#define ATTR_IRQ 0x0040
#define ATTR_DMA 0x0030

/* sources selected in the mixer */
#define MMIX_SINER 0x001
#define MMIX_SINEL 0x002
#define MMIX_SINR 0x004
#define MMIX_SINL 0x008
#define MMIX_MINER 0x010
#define MMIX_MINEL 0x020
#define MMIX_MINR 0x040
#define MMIX_MINL 0x080
#define MMIX_MSNDER 0x100
#define MMIX_MSNDEL 0x200
#define MMIX_MSNDR 0x400
#define MMIX_MSNDL 0x800

enum {
	PHASE_STOP,
	PHASE_ATTACK,
	PHASE_DECAY,
	PHASE_SUSTAIN,
	PHASE_RELEASE
};

/* addresses of the reverb, in the order of the registers */
enum {
	FB_SRC_A,
	FB_SRC_B,
	IIR_DEST_A0,
	IIR_DEST_A1,
	ACC_SRC_A0,
	ACC_SRC_A1,
	ACC_SRC_B0,
	ACC_SRC_B1,
	IIR_SRC_A0,
	IIR_SRC_A1,
	IIR_DEST_B0,
	IIR_DEST_B1,
	ACC_SRC_C0,
	ACC_SRC_C1,
	ACC_SRC_D0,
	ACC_SRC_D1,
	IIR_SRC_B0,
	IIR_SRC_B1,
	MIX_DEST_A0,
	MIX_DEST_A1,
	MIX_DEST_B0,
	MIX_DEST_B1,
	REVERB_ADDRESS_MAX
};

/* coefficients of the reverb, in the order of the registers */
enum {
	IIR_ALPHA,
	ACC_COEF_A,
	ACC_COEF_B,
	ACC_COEF_C,
	ACC_COEF_D,
	IIR_COEF,
	FB_ALPHA,
	FB_X,
	IN_COEF_L,
	IN_COEF_R,
	REVERB_COEFFICIENT_MAX
};

/**
 * Value changing with a programmable rate.
 */
struct spu_envelope {
	INT32 level; /* from 0 to 0x7fff */
	INT32 counter;
};

struct spu_voice {
	UINT32 phase;
	UINT32 start; /* addresses in bytes */
	UINT32 loop;
	UINT32 current;
	UINT32 loop_set; /* the loop address was written by the CPU */
	UINT32 position; /* in the block, with 12 bits of fraction */
	INT32 history[2];
	INT32 sample[ADPCM_SAMPLES + 1]; /* the first one is the last of the previous block */
	struct spu_envelope adsr;
	struct spu_envelope volume[2];
};

struct spu_core {
	struct spu_voice voice[SPU_VOICES];
	UINT32 endx;
	UINT32 irq_address;
	UINT32 irq_pending;
	UINT32 transfer; /* address in bytes */
	UINT32 reverb_start;
	UINT32 reverb_end; /* not included */
	UINT32 reverb_current;
	UINT32 reverb_address[REVERB_ADDRESS_MAX];
	INT32 reverb_out[2];
	UINT32 reverb_tick;
	UINT32 noise;
	UINT32 noise_counter;
	UINT32 input_ready;
	UINT32 input_position;
	struct spu_envelope master[2];
};

static struct spu_core spu_core[2];
static UINT16 spu_reg[0x400];
static UINT8* spu_ram;
static UINT32 spu_output; /* position in the memory of the output of the cores */
static UINT16 spu_input[2][INPUT_SAMPLES * 2];
static sound_stream* spu_stream;

static inline INT32 clamp16(INT32 value)
{
	return value < -32768 ? -32768 : value > 32767 ? 32767 : value;
}

static inline UINT16 core_reg(int n, UINT32 address)
{
	return spu_reg[(address + n * 0x400) / 2];
}

static inline UINT16 volume_reg(int n, UINT32 address)
{
	return spu_reg[(address + n * SPU_CORE_VOLUME) / 2];
}

/**
 * Register with a bit for each voice.
 */
static inline UINT32 core_mask(int n, UINT32 address)
{
	return core_reg(n, address) | ((core_reg(n, address + 2) & 0xff) << 16);
}

/*
 * Interrupt.
 */

static void irq_assert(int n)
{
	if ((core_reg(n, SPU_ATTR) & ATTR_IRQ) && !spu_core[n].irq_pending) {
		spu_core[n].irq_pending = 1;
		ps2_iop_intc_assert(PS2_IOP_INT_SPU);
	}
}

/**
 * The hardware accesses some bytes of the memory.
 */
static inline void irq_check(UINT32 address, UINT32 size)
{
	int n;

	for (n = 0; n < 2; ++n)
		if (spu_core[n].irq_address - address < size)
			irq_assert(n);
}

/*
 * Voices.
 */

/**
 * Move the envelope of one sample.
 */
static inline void envelope_step(struct spu_envelope* e, UINT32 rate, int exponential, int decrease)
{
	INT32 shift = rate >> 2;
	INT32 step = decrease ? (INT32)(rate & 3) - 8 : 7 - (INT32)(rate & 3);
	INT32 cycles = 1;

	if (rate == 0x7f)
		return;

	if (shift < 11)
		step *= 1 << (11 - shift);
	else
		cycles <<= shift - 11;
	if (exponential && !decrease && e->level > 0x6000)
		cycles *= 4;

	if (++e->counter < cycles)
		return;
	e->counter = 0;

	if (exponential && decrease)
		step = (step * e->level) >> 15;
	e->level += step;
	if (e->level < 0)
		e->level = 0;
	else if (e->level > 0x7fff)
		e->level = 0x7fff;
}

static void adsr_step(struct spu_voice* v, UINT32 adsr1, UINT32 adsr2)
{
	switch (v->phase) {
	case PHASE_ATTACK :
		envelope_step(&v->adsr, (adsr1 >> 8) & 0x7f, adsr1 & 0x8000, 0);
		if (v->adsr.level == 0x7fff)
			v->phase = PHASE_DECAY;
		break;
	case PHASE_DECAY :
		envelope_step(&v->adsr, ((adsr1 >> 4) & 0xf) << 2, 1, 1);
		if (v->adsr.level <= (INT32)((adsr1 & 0xf) + 1) * 0x800)
			v->phase = PHASE_SUSTAIN;
		break;
	case PHASE_SUSTAIN :
		envelope_step(&v->adsr, (adsr2 >> 6) & 0x7f, adsr2 & 0x8000, adsr2 & 0x4000);
		break;
	case PHASE_RELEASE :
		envelope_step(&v->adsr, (adsr2 & 0x1f) << 2, adsr2 & 0x20, 1);
		if (v->adsr.level == 0)
			v->phase = PHASE_STOP;
		break;
	}
}

/**
 * Volume at the next sample, that can be fixed or changing.
 */
static inline INT32 volume_step(struct spu_envelope* e, UINT32 volume)
{
	if (!(volume & 0x8000))
		e->level = (INT16)(volume << 1);
	else
		envelope_step(e, volume & 0x7f, volume & 0x4000, volume & 0x2000);

	return e->level;
}

/**
 * Decode the next block of a voice.
 */
static void voice_decode(int n, int voice)
{
	static const INT32 filter[16][2] = {
		{ 0, 0 }, { 60, 0 }, { 115, -52 }, { 98, -55 }, { 122, -60 }
	};
	struct spu_core* c = &spu_core[n];
	struct spu_voice* v = &c->voice[voice];
	const UINT8* data = spu_ram + v->current;
	UINT32 shift = data[0] & 0xf;
	const INT32* f = filter[data[0] >> 4];
	INT32 s1 = v->history[0];
	INT32 s2 = v->history[1];
	int i;

	irq_check(v->current, 16);

	if (shift > 12)
		shift = 9;
	v->sample[0] = v->sample[ADPCM_SAMPLES];
	for (i = 0; i < ADPCM_SAMPLES; ++i) {
		INT32 nibble = (data[2 + i / 2] >> ((i & 1) * 4)) & 0xf;
		INT32 value = (INT16)(nibble << 12) >> shift;
		value = clamp16(value + ((s1 * f[0] + s2 * f[1] + 32) >> 6));
		v->sample[1 + i] = value;
		s2 = s1;
		s1 = value;
	}
	v->history[0] = s1;
	v->history[1] = s2;

	/* start of the loop */
	if ((data[1] & 4) && !v->loop_set)
		v->loop = v->current;

	if (data[1] & 1) {
		c->endx |= 1 << voice;
		v->current = v->loop;
		if (!(data[1] & 2)) {
			/* the end is immediate */
			v->phase = PHASE_RELEASE;
			v->adsr.level = 0;
		}
	} else {
		v->current = (v->current + 16) & SPU_RAM_MASK;
	}
}

static void key_on(int n, UINT32 mask)
{
	struct spu_core* c = &spu_core[n];
	int i;

	for (i = 0; i < SPU_VOICES; ++i) {
		if (mask & (1 << i)) {
			struct spu_voice* v = &c->voice[i];

			v->phase = PHASE_ATTACK;
			v->current = v->start & ~0xf;
			v->loop_set = 0;
			v->position = ADPCM_SAMPLES << 12; /* decode the first block */
			v->history[0] = 0;
			v->history[1] = 0;
			v->sample[ADPCM_SAMPLES] = 0;
			v->adsr.level = 0;
			v->adsr.counter = 0;
			c->endx &= ~(1 << i);
		}
	}
}

static void key_off(int n, UINT32 mask)
{
	int i;

	for (i = 0; i < SPU_VOICES; ++i) {
		struct spu_voice* v = &spu_core[n].voice[i];
		if ((mask & (1 << i)) && v->phase != PHASE_STOP) {
			v->phase = PHASE_RELEASE;
			v->adsr.counter = 0;
		}
	}
}

/**
 * Noise generator, common to all the voices of a core.
 */
static void noise_update(int n, INT32* noise, int count)
{
	struct spu_core* c = &spu_core[n];
	UINT32 clock = (core_reg(n, SPU_ATTR) >> 8) & 0x3f;
	UINT32 period = 0x8000 >> (clock >> 2);
	int i;

	for (i = 0; i < count; ++i) {
		c->noise_counter += 4 + (clock & 3);
		while (c->noise_counter >= period * 4) {
			UINT32 bit = ((c->noise >> 15) ^ (c->noise >> 12) ^ (c->noise >> 11) ^ (c->noise >> 10) ^ 1) & 1;
			c->noise_counter -= period * 4;
			c->noise = ((c->noise << 1) | bit) & 0xffff;
		}
		noise[i] = (INT16)c->noise;
	}
}

/**
 * Mix a block of samples of the voices.
 */
static void voice_mix(int n, INT32 dry[2][SPU_BLOCK], INT32 wet[2][SPU_BLOCK], int count)
{
	struct spu_core* c = &spu_core[n];
	UINT32 modulation = core_mask(n, SPU_PMON) & ~1;
	UINT32 noise_mask = core_mask(n, SPU_NON);
	UINT32 dry_mask[2], wet_mask[2];
	INT32 noise[SPU_BLOCK];
	INT32 previous[SPU_BLOCK]; /* output of the previous voice */
	int previous_valid = 0;
	int voice, i;

	dry_mask[0] = core_mask(n, SPU_VMIXL);
	dry_mask[1] = core_mask(n, SPU_VMIXR);
	wet_mask[0] = core_mask(n, SPU_VMIXEL);
	wet_mask[1] = core_mask(n, SPU_VMIXER);

	if (noise_mask)
		noise_update(n, noise, count);

	for (voice = 0; voice < SPU_VOICES; ++voice) {
		struct spu_voice* v = &c->voice[voice];
		const UINT16* r = &spu_reg[(n * 0x400 + voice * 0x10) / 2];
		UINT32 bit = 1 << voice;
		INT32 out[2][SPU_BLOCK];
		int side;

		if (v->phase == PHASE_STOP) {
			previous_valid = 0;
			continue;
		}

		for (i = 0; i < count; ++i) {
			INT32 step = r[VOICE_PITCH / 2];
			INT32 sample;

			while (v->position >= ADPCM_SAMPLES << 12) {
				v->position -= ADPCM_SAMPLES << 12;
				voice_decode(n, voice);
			}

			if (noise_mask & bit) {
				sample = noise[i];
			} else {
				const INT32* s = &v->sample[v->position >> 12];
				INT32 fraction = v->position & 0xfff;
				sample = s[0] + (((s[1] - s[0]) * fraction) >> 12);
			}

			adsr_step(v, r[VOICE_ADSR1 / 2], r[VOICE_ADSR2 / 2]);
			sample = (sample * v->adsr.level) >> 15;
			out[0][i] = (sample * volume_step(&v->volume[0], r[VOICE_VOLL / 2])) >> 15;
			out[1][i] = (sample * volume_step(&v->volume[1], r[VOICE_VOLR / 2])) >> 15;

			if ((modulation & bit) && previous_valid)
				step = (step * (previous[i] + 0x8000)) >> 15;
			previous[i] = sample;
			v->position += MIN(step, 0x3fff);
		}
		previous_valid = 1;

		for (side = 0; side < 2; ++side) {
			if (dry_mask[side] & bit)
				for (i = 0; i < count; ++i)
					dry[side][i] += out[side][i];
			if (wet_mask[side] & bit)
				for (i = 0; i < count; ++i)
					wet[side][i] += out[side][i];
		}
	}
}

/*
 * Reverb.
 */

static inline INT16* reverb_ptr(const struct spu_core* c, UINT32 offset)
{
	UINT32 size = c->reverb_end - c->reverb_start;
	UINT32 address = (c->reverb_current - c->reverb_start + offset) % size;

	return (INT16*)(spu_ram + c->reverb_start + address);
}

/**
 * Process a sample. It's called at half of the sample rate.
 */
static void reverb_step(int n, INT32 left, INT32 right)
{
	struct spu_core* c = &spu_core[n];
	const UINT32* a = c->reverb_address;
	const INT16* k = (const INT16*)&spu_reg[(SPU_REVERB_COEFFICIENT + n * SPU_CORE_VOLUME) / 2];
	UINT32 size = c->reverb_end - c->reverb_start;
	INT32 input[2];
	int side;

#define MULTIPLY(x, coefficient) (((x) * (coefficient)) >> 15)
#define READ(offset) ((INT32)*reverb_ptr(c, offset))
#define WRITE(offset, value) (*reverb_ptr(c, offset) = clamp16(value))

	input[0] = MULTIPLY(left, k[IN_COEF_L]);
	input[1] = MULTIPLY(right, k[IN_COEF_R]);

	/* the addresses of the two sides are always consecutive */
	for (side = 0; side < 2; ++side) {
		INT32 previous_a = READ(a[IIR_DEST_A0 + side]);
		INT32 previous_b = READ(a[IIR_DEST_B0 + side]);
		INT32 in_a = clamp16(input[side] + MULTIPLY(READ(a[IIR_SRC_A0 + side]), k[IIR_COEF]));
		INT32 in_b = clamp16(input[side] + MULTIPLY(READ(a[IIR_SRC_B1 - side]), k[IIR_COEF]));
		INT32 acc, fb_a, fb_b;

		WRITE(a[IIR_DEST_A0 + side] + 2, previous_a + MULTIPLY(in_a - previous_a, k[IIR_ALPHA]));
		WRITE(a[IIR_DEST_B0 + side] + 2, previous_b + MULTIPLY(in_b - previous_b, k[IIR_ALPHA]));

		acc = MULTIPLY(READ(a[ACC_SRC_A0 + side]), k[ACC_COEF_A])
			+ MULTIPLY(READ(a[ACC_SRC_B0 + side]), k[ACC_COEF_B])
			+ MULTIPLY(READ(a[ACC_SRC_C0 + side]), k[ACC_COEF_C])
			+ MULTIPLY(READ(a[ACC_SRC_D0 + side]), k[ACC_COEF_D]);
		acc = clamp16(acc);

		fb_a = READ(size + a[MIX_DEST_A0 + side] - a[FB_SRC_A]);
		fb_b = READ(size + a[MIX_DEST_B0 + side] - a[FB_SRC_B]);

		acc = clamp16(acc - MULTIPLY(fb_a, k[FB_ALPHA]));
		WRITE(a[MIX_DEST_A0 + side], acc);
		acc = clamp16(fb_a + MULTIPLY(acc, k[FB_ALPHA]));
		acc = clamp16(acc - MULTIPLY(fb_b, k[FB_X]));
		WRITE(a[MIX_DEST_B0 + side], acc);
		c->reverb_out[side] = clamp16(fb_b + MULTIPLY(acc, k[FB_X]));
	}

	c->reverb_current += 2;
	if (c->reverb_current >= c->reverb_end)
		c->reverb_current = c->reverb_start;
}

static void reverb_mix(int n, INT32 wet[2][SPU_BLOCK], int count)
{
	struct spu_core* c = &spu_core[n];
	int i;

	if (c->reverb_start >= c->reverb_end) {
		memset(wet[0], 0, count * sizeof(INT32));
		memset(wet[1], 0, count * sizeof(INT32));
		return;
	}

	for (i = 0; i < count; ++i) {
		/* the output is present also if the input is disabled */
		if (++c->reverb_tick & 1)
			reverb_step(n, clamp16(wet[0][i]), clamp16(wet[1][i]));
		wet[0][i] = c->reverb_out[0];
		wet[1][i] = c->reverb_out[1];
	}
}

/*
 * Output.
 */

/**
 * Samples coming from the memory, refilled by the DMA.
 */
static void input_mix(int n, INT32 input[2][SPU_BLOCK], int count)
{
	struct spu_core* c = &spu_core[n];
	/* in this mode the samples of the two sides are interleaved */
	int bypass = n == 0 && (spu_reg[SPU_SPDIF_OUT / 2] & 0x100);
	int i;

	for (i = 0; i < count; ++i) {
		if (!c->input_ready || c->input_position >= INPUT_SAMPLES) {
			c->input_position = 0;
			c->input_ready = (core_reg(n, SPU_ADMAS) & (1 << n)) && ps2_iop_dma_spu_read(n, spu_input[n], INPUT_SIZE);
		}
		if (c->input_ready) {
			if (bypass) {
				input[0][i] = (INT16)spu_input[n][c->input_position * 2];
				input[1][i] = (INT16)spu_input[n][c->input_position * 2 + 1];
			} else {
				input[0][i] = ((INT16)spu_input[n][c->input_position] * (INT16)volume_reg(n, SPU_BVOLL)) >> 15;
				input[1][i] = ((INT16)spu_input[n][c->input_position + INPUT_SAMPLES] * (INT16)volume_reg(n, SPU_BVOLR)) >> 15;
			}
			++c->input_position;
		} else {
			input[0][i] = 0;
			input[1][i] = 0;
		}
	}
}

/**
 * Compute a block of a core. The output of the previous core is replaced.
 */
static void core_mix(int n, INT32 chain[2][SPU_BLOCK], int count)
{
	struct spu_core* c = &spu_core[n];
	INT32 dry[2][SPU_BLOCK], wet[2][SPU_BLOCK], input[2][SPU_BLOCK];
	INT32 voice_dry[2][SPU_BLOCK], voice_wet[2][SPU_BLOCK];
	UINT32 mix = core_reg(n, SPU_MMIX);
	int side, i;

	memset(voice_dry, 0, sizeof(voice_dry));
	memset(voice_wet, 0, sizeof(voice_wet));
	voice_mix(n, voice_dry, voice_wet, count);
	input_mix(n, input, count);

	for (side = 0; side < 2; ++side) {
		/* the bits of the right side precede the ones of the left side */
		INT32 external_volume = (INT16)volume_reg(n, side ? SPU_AVOLR : SPU_AVOLL);
		INT32 use_voice_dry = (mix & (MMIX_MSNDL >> side)) != 0;
		INT32 use_voice_wet = (mix & (MMIX_MSNDEL >> side)) != 0;
		INT32 use_input_dry = (mix & (MMIX_MINL >> side)) != 0;
		INT32 use_input_wet = (mix & (MMIX_MINEL >> side)) != 0;
		INT32 use_external_dry = (mix & (MMIX_SINL >> side)) != 0;
		INT32 use_external_wet = (mix & (MMIX_SINEL >> side)) != 0;

		for (i = 0; i < count; ++i) {
			INT32 external = (chain[side][i] * external_volume) >> 15;
			dry[side][i] = clamp16(voice_dry[side][i] * use_voice_dry + input[side][i] * use_input_dry + external * use_external_dry);
			wet[side][i] = voice_wet[side][i] * use_voice_wet + input[side][i] * use_input_wet + external * use_external_wet;
		}
	}

	if (core_reg(n, SPU_ATTR) & ATTR_REVERB)
		reverb_mix(n, wet, count);
	else
		memset(wet, 0, sizeof(wet));

	for (side = 0; side < 2; ++side) {
		UINT32 master = volume_reg(n, side ? SPU_MVOLR : SPU_MVOLL);
		INT32 effect = (INT16)volume_reg(n, side ? SPU_EVOLR : SPU_EVOLL);

		for (i = 0; i < count; ++i) {
			INT32 value = clamp16(dry[side][i] + ((wet[side][i] * effect) >> 15));
			chain[side][i] = (value * volume_step(&c->master[side], master)) >> 15;
		}
	}
}

static void spu_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int length)
{
	int position = 0;

	while (position < length) {
		INT32 chain[2][SPU_BLOCK];
		int count = MIN(length - position, SPU_BLOCK);
		int i;

		memset(chain, 0, sizeof(chain));
		core_mix(0, chain, count);
		core_mix(1, chain, count);

		for (i = 0; i < count; ++i) {
			outputs[0][position + i] = chain[0][i];
			outputs[1][position + i] = chain[1][i];
		}

		/* the hardware also writes the output of the cores in the first part of the memory */
		irq_check(spu_output, count * 2);
		irq_check(spu_output + 0x800, count * 2);
		irq_check(spu_output + 0xa00, count * 2);
		spu_output = (spu_output + count * 2) & 0x1ff;

		position += count;
	}
}

/**
 * Keep the voices running, for the interrupts and for the registers read by the CPU.
 */
static void spu_tick(int param)
{
	stream_update(spu_stream, 0);
}

/*
 * Transfers.
 */

int ps2_spu_dma_input(int n)
{
	return (core_reg(n, SPU_ADMAS) & 3) != 0;
}

void ps2_spu_dma(int n, UINT8* data, UINT32 size, int write)
{
	struct spu_core* c = &spu_core[n];

	while (size) {
		UINT32 run = MIN(size, SPU_RAM_SIZE - c->transfer);
		if (write)
			memcpy(spu_ram + c->transfer, data, run);
		else
			memcpy(data, spu_ram + c->transfer, run);
		c->transfer = (c->transfer + run) & SPU_RAM_MASK;
		data += run;
		size -= run;
	}
}

/*
 * Registers.
 */

static UINT16 voice_read(int n, UINT32 address)
{
	const struct spu_voice* v = &spu_core[n].voice[(address >> 4) & 0x1f];

	switch (address & 0xe) {
	case VOICE_ENVX : return v->adsr.level;
	case VOICE_VOLXL : return v->volume[0].level;
	case VOICE_VOLXR : return v->volume[1].level;
	}

	return core_reg(n, address);
}

/**
 * Get the address changed by a register. It has the high half before the low one.
 */
static UINT32* address_register(int n, UINT32 address)
{
	struct spu_core* c = &spu_core[n];

	if (address >= SPU_VOICE_ADDRESS && address < SPU_ESA) {
		struct spu_voice* v = &c->voice[(address - SPU_VOICE_ADDRESS) / 12];
		switch ((address - SPU_VOICE_ADDRESS) % 12 / 4) {
		case 0 : return &v->start;
		case 1 : return &v->loop;
		default : return &v->current;
		}
	}
	if (address >= SPU_REVERB_ADDRESS && address < SPU_EEA)
		return &c->reverb_address[(address - SPU_REVERB_ADDRESS) / 4];

	switch (address & ~2) {
	case SPU_IRQA : return &c->irq_address;
	case SPU_TSA : return &c->transfer;
	case SPU_ESA : return &c->reverb_start;
	}

	return 0;
}

static UINT16 spu_read(UINT32 address)
{
	int n = (address >> 10) & 1;
	UINT32 local = address & 0x3ff;
	const UINT32* value;

	if (address >= SPU_MVOLL) {
		if (address == SPU_IRQINFO) {
			UINT16 data = (spu_core[0].irq_pending << 2) | (spu_core[1].irq_pending << 3);
			spu_core[0].irq_pending = 0;
			spu_core[1].irq_pending = 0;
			return data;
		}
		return spu_reg[address / 2];
	}

	if (local < SPU_PMON)
		return voice_read(n, local);

	value = address_register(n, local);
	if (value)
		return (local & 2) ? *value >> 1 : *value >> 17;

	switch (local) {
	case SPU_ENDX : return spu_core[n].endx;
	case SPU_ENDX + 2 : return spu_core[n].endx >> 16;
	case SPU_STATX : return (core_reg(n, SPU_ATTR) & ATTR_DMA) ? 0x80 : 0;
	}

	return core_reg(n, local);
}

static void spu_write(UINT32 address, UINT16 data)
{
	int n = (address >> 10) & 1;
	UINT32 local = address & 0x3ff;
	struct spu_core* c = &spu_core[n];
	UINT32* value;

	spu_reg[address / 2] = data;
	if (address >= SPU_MVOLL)
		return;

	if (local < SPU_PMON) {
		if ((local & 0xe) == VOICE_ENVX)
			c->voice[(local >> 4) & 0x1f].adsr.level = data & 0x7fff;
		return;
	}

	value = address_register(n, local);
	if (value) {
		if (local & 2)
			*value = (*value & 0xfffe0000) | (data << 1);
		else
			*value = (*value & 0x1fffe) | ((data & 0xf) << 17);
		if (value == &c->reverb_start)
			c->reverb_current = c->reverb_start;
		if (local >= SPU_VOICE_ADDRESS && local < SPU_ESA && (local - SPU_VOICE_ADDRESS) % 12 / 4 == 1)
			c->voice[(local - SPU_VOICE_ADDRESS) / 12].loop_set = 1;
		return;
	}

	switch (local) {
	case SPU_ATTR :
		if (!(data & ATTR_IRQ))
			c->irq_pending = 0;
		break;
	case SPU_KON : key_on(n, data); break;
	case SPU_KON + 2 : key_on(n, (data & 0xff) << 16); break;
	case SPU_KOFF : key_off(n, data); break;
	case SPU_KOFF + 2 : key_off(n, (data & 0xff) << 16); break;
	case SPU_DATA :
		*(UINT16*)(spu_ram + c->transfer) = data;
		c->transfer = (c->transfer + 2) & SPU_RAM_MASK;
		break;
	case SPU_ADMAS :
		if (!(data & 3))
			c->input_ready = 0;
		break;
	case SPU_EEA :
		/* only the upper part is programmable */
		c->reverb_end = ((data & 0xf) + 1) << 17;
		break;
	case SPU_ENDX :
	case SPU_ENDX + 2 :
		c->endx = 0;
		break;
	}
}

READ32_HANDLER(ps2_spu_r)
{
	UINT32 address = (offset * 4) & 0x7ff;
	UINT32 data = 0;

	if (!(mem_mask & 0x0000ffff))
		data |= spu_read(address);
	if (!(mem_mask & 0xffff0000))
		data |= spu_read(address + 2) << 16;

	return data;
}

WRITE32_HANDLER(ps2_spu_w)
{
	UINT32 address = (offset * 4) & 0x7ff;

	if (!(mem_mask & 0x0000ffff))
		spu_write(address, data);
	if (!(mem_mask & 0xffff0000))
		spu_write(address + 2, data >> 16);
}

void ps2_spu_reset(void)
{
	int n;

	memset(spu_core, 0, sizeof(spu_core));
	memset(spu_reg, 0, sizeof(spu_reg));
	memset(spu_input, 0, sizeof(spu_input));
	memset(spu_ram, 0, SPU_RAM_SIZE);
	spu_output = 0;
	for (n = 0; n < 2; ++n) {
		spu_core[n].noise = 1;
		/* never reached */
		spu_core[n].irq_address = 0xffffffff;
	}
}

static void* spu_start(int clock, const struct CustomSound_interface* config)
{
	UINT32* core = (UINT32*)spu_core;
	UINT16* input = spu_input[0];

	spu_ram = auto_malloc(SPU_RAM_SIZE);
	spu_stream = stream_create(0, 2, SPU_RATE, 0, spu_update);
	timer_pulse(TIME_IN_HZ(SPU_RATE / SPU_BLOCK), 0, spu_tick);

	state_save_register_item_pointer("ps2spu", 0, core, sizeof(spu_core) / 4);
	state_save_register_item_array("ps2spu", 0, spu_reg);
	state_save_register_item_pointer("ps2spu", 0, input, sizeof(spu_input) / 2);
	state_save_register_item_pointer("ps2spu", 0, spu_ram, SPU_RAM_SIZE);
	state_save_register_item("ps2spu", 0, spu_output);

	return spu_stream;
}

struct CustomSound_interface ps2_spu_interface = {
	spu_start
};

