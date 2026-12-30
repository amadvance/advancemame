// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, Olivier Galibert
/*
 * Silicon Systems SSI-263A Phoneme Speech Synthesizer
 * Temporary implementation using the Votrax SC-01A
 */

#include "driver.h"
#include "hash.h"
#include "streams.h"
#include <math.h>
#include "sound/custom.h"
#include "sound/ssi263.h"

static sound_stream* speech_stream;
static mame_timer* phone_timer, * request_timer;
static void (*request_callback)(int state);
static UINT8 phone_rom[512];
static UINT8 fifo[1024];
static unsigned fifo_read, fifo_write, fifo_count;
static UINT8 duration, rate, control, mode, data_request;
static int committing;

static UINT32 m_mainclock;
static double m_sclock;
static double m_cclock;
static UINT32 m_sample_count;
static UINT8 m_inflection;
static UINT8 m_phone;
static UINT8 m_rom_duration;
static UINT8 m_rom_vd, m_rom_cld;
static UINT8 m_rom_fa, m_rom_fc, m_rom_va;
static UINT8 m_rom_f1, m_rom_f2, m_rom_f2q, m_rom_f3;
static int m_rom_closure;
static int m_rom_pause;
static UINT8 m_cur_fa, m_cur_fc, m_cur_va;
static UINT8 m_cur_f1, m_cur_f2, m_cur_f2q, m_cur_f3;
static UINT8 m_filt_fa, m_filt_fc, m_filt_va;
static UINT8 m_filt_f1, m_filt_f2, m_filt_f2q, m_filt_f3;
static UINT16 m_phonetick;
static UINT8 m_ticks;
static UINT8 m_pitch;
static UINT8 m_closure;
static UINT8 m_update_counter;
static int m_cur_closure;
static UINT16 m_noise;
static int m_cur_noise;
static double m_voice_1[4];
static double m_voice_2[4];
static double m_voice_3[4];
static double m_noise_1[3];
static double m_noise_2[3];
static double m_noise_3[2];
static double m_noise_4[2];
static double m_vn_1[4];
static double m_vn_2[4];
static double m_vn_3[4];
static double m_vn_4[4];
static double m_vn_5[2];
static double m_vn_6[2];
static double m_f1_a[4], m_f1_b[4];
static double m_f2v_a[4], m_f2v_b[4];
static double m_f2n_a[2], m_f2n_b[2];
static double m_f3_a[4], m_f3_b[4];
static double m_f4_a[4], m_f4_b[4];
static double m_fx_a[1], m_fx_b[2];
static double m_fn_a[3], m_fn_b[3];

static const double s_glottal_wave[9] =
{
	0,
	-4 / 7.0,
	7 / 7.0,
	6 / 7.0,
	5 / 7.0,
	4 / 7.0,
	3 / 7.0,
	2 / 7.0,
	1 / 7.0
};

static double bits_to_caps(UINT32 value, const double* caps, int count)
{
	double total = 0;
	for (int i = 0; i < count; ++i, value >>= 1)
		if (value & 1) total += caps[i];
	return total;
}

static void shift_hist(double value, double* history, int count)
{
	for (int i = count - 1; i > 0; --i) history[i] = history[i - 1];
	history[0] = value;
}
#define SHIFT_HIST(v, h) shift_hist(v, h, ARRAY_LENGTH(h))

static double apply_filter(const double* x, const double* y, const double* a, const double* b, int na, int nb)
{
	double total = 0;
	for (int i = 0; i < na; ++i) total += x[i] * a[i];
	for (int i = 1; i < nb; ++i) total -= y[i - 1] * b[i];
	return total / b[0];
}
#define APPLY_FILTER(x, y, a, b) apply_filter(x, y, a, b, ARRAY_LENGTH(a), ARRAY_LENGTH(b))

static void phone_commit(void);
static void interpolate(UINT8* reg, UINT8 target);
static void chip_update(void);
static void filters_commit(int force);
static double analog_calc(void);
static void build_standard_filter(double* a, double* b,
	double c1t,
	double c1b,
	double c2t,
	double c2b,
	double c3,
	double c4);
static void build_lowpass_filter(double* a, double* b,
	double c1t,
	double c1b);
static void build_noise_shaper_filter(double* a, double* b,
	double c1,
	double c2t,
	double c2b,
	double c3,
	double c4);
static void build_injection_filter(double* a, double* b,
	double c1b,
	double c2t,
	double c2b,
	double c3,
	double c4);

static UINT8 rom_bits(UINT64 value, int bit, int step, int count)
{
	UINT8 result = 0;
	for (int i = 0; i < count; ++i, bit += step)
		result = (result << 1) | ((value >> bit) & 1);
	return result;
}

static void phone_commit(void)
{
	m_phonetick = 0;
	m_ticks = 0;

	for (int i = 0; i < 64; i++) {
		UINT64 val = 0;
		for (int byte = 0; byte < 8; ++byte)
			val |= (UINT64)phone_rom[i * 8 + byte] << (byte * 8);
		if (m_phone == ((val >> 56) & 0x3f)) {
			m_rom_f1 = rom_bits(val, 0, 7, 4);
			m_rom_va = rom_bits(val, 1, 7, 4);
			m_rom_f2 = rom_bits(val, 2, 7, 4);
			m_rom_fc = rom_bits(val, 3, 7, 4);
			m_rom_f2q = rom_bits(val, 4, 7, 4);
			m_rom_f3 = rom_bits(val, 5, 7, 4);
			m_rom_fa = rom_bits(val, 6, 7, 4);

			m_rom_cld = rom_bits(val, 34, -2, 4);
			m_rom_vd = rom_bits(val, 35, -2, 4);

			m_rom_closure = BIT(val, 36);
			m_rom_duration = rom_bits(~val, 37, 1, 7);

			m_rom_pause = (m_phone == 0x03) || (m_phone == 0x3e);

			if (m_rom_vd == 0)
				m_cur_closure = m_rom_closure;

			return;
		}
	}
}

static void interpolate(UINT8* reg, UINT8 target)
{
	*reg = *reg - (*reg >> 3) + (target << 1);
}

static void chip_update(void)
{
	if (m_ticks != 0x10) {
		m_phonetick++;

		if (m_phonetick == ((m_rom_duration << 2) | 1)) {
			m_phonetick = 0;
			m_ticks++;

			if (m_ticks == m_rom_vd)
				m_cur_closure = m_rom_closure;
		}
	}

	m_update_counter++;
	if (m_update_counter == 0x30)
		m_update_counter = 0;

	int tick_625 = !(m_update_counter & 0xf);
	int tick_208 = m_update_counter == 0x28;

	if (tick_208 && (!m_rom_pause || !(m_filt_fa || m_filt_va))) {
		interpolate(&m_cur_f1, m_rom_f1);
		interpolate(&m_cur_f2, m_rom_f2);
		interpolate(&m_cur_f2q, m_rom_f2q);
		interpolate(&m_cur_f3, m_rom_f3);

	}

	if (tick_625) {
		if (m_ticks >= m_rom_vd) {
			interpolate(&m_cur_fa, m_rom_fa);

			interpolate(&m_cur_fc, m_rom_fc);
		}
		if (m_ticks >= m_rom_cld) {
			interpolate(&m_cur_va, m_rom_va);

		}
	}

	if (!m_cur_closure && (m_filt_fa || m_filt_va))
		m_closure = 0;
	else if (m_closure != 7 << 2)
		m_closure++;

	m_pitch = (m_pitch + 1) & 0xff;
	if (m_pitch == (0xe0 ^ (m_inflection << 5) ^ (m_filt_f1 << 1)) + 2)
		m_pitch = 0;

	if ((m_pitch & 0xf9) == 0x08)
		filters_commit(0);

	int inp = m_cur_noise && (m_noise != 0x7fff);
	m_noise = ((m_noise << 1) & 0x7ffe) | inp;
	m_cur_noise = !(((m_noise >> 14) ^ (m_noise >> 13)) & 1);
}

static void filters_commit(int force)
{
	m_filt_fa = m_cur_fa >> 4;
	m_filt_fc = m_cur_fc >> 4;
	m_filt_va = m_cur_va >> 4;

	if (force || m_filt_f1 != m_cur_f1 >> 4) {
		m_filt_f1 = m_cur_f1 >> 4;

		build_standard_filter(m_f1_a, m_f1_b,
			11247,
			11797,
			949,
			52067,
			2280 + bits_to_caps(m_filt_f1, (const double[]){ 2546, 4973, 9861, 19724 }, 4),
			166272);
	}

	if (force || m_filt_f2 != m_cur_f2 >> 3 || m_filt_f2q != m_cur_f2q >> 4) {
		m_filt_f2 = m_cur_f2 >> 3;
		m_filt_f2q = m_cur_f2q >> 4;

		build_standard_filter(m_f2v_a, m_f2v_b,
			24840,
			29154,
			829 + bits_to_caps(m_filt_f2q, (const double[]){ 1390, 2965, 5875, 11297 }, 4),
			38180,
			2352 + bits_to_caps(m_filt_f2, (const double[]){ 833, 1663, 3164, 6327, 12654 }, 5),
			34270);

		build_injection_filter(m_f2n_a, m_f2n_b,
			29154,
			829 + bits_to_caps(m_filt_f2q, (const double[]){ 1390, 2965, 5875, 11297 }, 4),
			38180,
			2352 + bits_to_caps(m_filt_f2, (const double[]){ 833, 1663, 3164, 6327, 12654 }, 5),
			34270);
	}

	if (force || m_filt_f3 != m_cur_f3 >> 4) {
		m_filt_f3 = m_cur_f3 >> 4;
		build_standard_filter(m_f3_a, m_f3_b,
			0,
			17594,
			868,
			18828,
			8480 + bits_to_caps(m_filt_f3, (const double[]){ 2226, 4485, 9056, 18111 }, 4),
			50019);
	}

	if (force) {
		build_standard_filter(m_f4_a, m_f4_b,
			0,
			28810,
			1165,
			21457,
			8558,
			7289);

		build_lowpass_filter(m_fx_a, m_fx_b,
			1122,
			23131);

		build_noise_shaper_filter(m_fn_a, m_fn_b,
			15500,
			14854,
			8450,
			9523,
			14083);
	}
}

static double analog_calc(void)
{
	double v = m_pitch >= (9 << 3) ? 0 : s_glottal_wave[m_pitch >> 3];

	v = v * m_filt_va / 15.0;
	SHIFT_HIST(v, m_voice_1);

	v = APPLY_FILTER(m_voice_1, m_voice_2, m_f1_a, m_f1_b);
	SHIFT_HIST(v, m_voice_2);

	v = APPLY_FILTER(m_voice_2, m_voice_3, m_f2v_a, m_f2v_b);
	SHIFT_HIST(v, m_voice_3);

	double n = 5e3 * ((m_pitch & 0x40 ? m_cur_noise : 0) ? 1 : -1);
	n = n * m_filt_fa / 15.0;
	SHIFT_HIST(n, m_noise_1);

	n = APPLY_FILTER(m_noise_1, m_noise_2, m_fn_a, m_fn_b);
	SHIFT_HIST(n, m_noise_2);

	double n2 = n * m_filt_fc / 15.0;
	SHIFT_HIST(n2, m_noise_3);

	n2 = APPLY_FILTER(m_noise_3, m_noise_4, m_f2n_a, m_f2n_b);
	SHIFT_HIST(n2, m_noise_4);

	double vn = v + n2;
	SHIFT_HIST(vn, m_vn_1);

	vn = APPLY_FILTER(m_vn_1, m_vn_2, m_f3_a, m_f3_b);
	SHIFT_HIST(vn, m_vn_2);

	vn += n * (15 ^ m_filt_fc) / 15.0;
	SHIFT_HIST(vn, m_vn_3);

	vn = APPLY_FILTER(m_vn_3, m_vn_4, m_f4_a, m_f4_b);
	SHIFT_HIST(vn, m_vn_4);

	vn = vn * (7 ^ (m_closure >> 2)) / 7.0;
	SHIFT_HIST(vn, m_vn_5);

	vn = APPLY_FILTER(m_vn_5, m_vn_6, m_fx_a, m_fx_b);
	SHIFT_HIST(vn, m_vn_6);

	return vn * 0.35;
}

static void build_standard_filter(double* a, double* b,
	double c1t,
	double c1b,
	double c2t,
	double c2b,
	double c3,
	double c4)
{
	double k0 = c1t / (m_cclock * c1b);
	double k1 = c4 * c2t / (m_cclock * c1b * c3);
	double k2 = c4 * c2b / (m_cclock * m_cclock * c1b * c3);

	double fpeak = sqrt(fabs(k0 * k1 - k2)) / (2 * PI * k2);

	double zc = 2 * PI * fpeak / tan(PI * fpeak / m_sclock);

	double m0 = zc * k0;
	double m1 = zc * k1;
	double m2 = zc * zc * k2;

	a[0] = 1 + m0;
	a[1] = 3 + m0;
	a[2] = 3 - m0;
	a[3] = 1 - m0;
	b[0] = 1 + m1 + m2;
	b[1] = 3 + m1 - m2;
	b[2] = 3 - m1 - m2;
	b[3] = 1 - m1 + m2;
}

static void build_lowpass_filter(double* a, double* b,
	double c1t,
	double c1b)
{
	double k = c1b / (m_cclock * c1t) * (150.0 / 4000.0);

	double fpeak = 1 / (2 * PI * k);

	double zc = 2 * PI * fpeak / tan(PI * fpeak / m_sclock);

	double m = zc * k;

	a[0] = 1;
	b[0] = 1 + m;
	b[1] = 1 - m;
}

static void build_noise_shaper_filter(double* a, double* b,
	double c1,
	double c2t,
	double c2b,
	double c3,
	double c4)
{
	double k0 = c2t * c3 * c2b / c4;
	double k1 = c2t * (m_cclock * c2b);
	double k2 = c1 * c2t * c3 / (m_cclock * c4);

	double fpeak = sqrt(1 / k2) / (2 * PI);

	double zc = 2 * PI * fpeak / tan(PI * fpeak / m_sclock);

	double m0 = zc * k0;
	double m1 = zc * k1;
	double m2 = zc * zc * k2;

	a[0] = m0;
	a[1] = 0;
	a[2] = -m0;
	b[0] = 1 + m1 + m2;
	b[1] = 2 - 2 * m2;
	b[2] = 1 - m1 + m2;
}

static void build_injection_filter(double* a, double* b,
	double c1b,
	double c2t,
	double c2b,
	double c3,
	double c4)
{
	double k0 = m_cclock * c2t;
	double k1 = m_cclock * (c1b * c3 / c2t + c2t);
	double k2 = c2b;

	double zc = 2 * m_sclock;

	double m = zc * k2;

	a[0] = k0 + m;
	a[1] = k0 - m;
	b[0] = k1 + m;
	b[1] = k1 - m;
}

static void sc01_reset(void)
{
	m_phone = 0x3f;
	m_inflection = 0;

	m_sample_count = 0;

	phone_commit();

	m_cur_fa = m_cur_fc = m_cur_va = 0;
	m_cur_f1 = m_cur_f2 = m_cur_f2q = m_cur_f3 = 0;

	filters_commit(1);

	m_pitch = 0;
	m_closure = 0;
	m_update_counter = 0;
	m_cur_closure = 1;
	m_noise = 0;
	m_cur_noise = 0;

	memset(m_voice_1, 0, sizeof(m_voice_1));
	memset(m_voice_2, 0, sizeof(m_voice_2));
	memset(m_voice_3, 0, sizeof(m_voice_3));

	memset(m_noise_1, 0, sizeof(m_noise_1));
	memset(m_noise_2, 0, sizeof(m_noise_2));
	memset(m_noise_3, 0, sizeof(m_noise_3));
	memset(m_noise_4, 0, sizeof(m_noise_4));

	memset(m_vn_1, 0, sizeof(m_vn_1));
	memset(m_vn_2, 0, sizeof(m_vn_2));
	memset(m_vn_3, 0, sizeof(m_vn_3));
	memset(m_vn_4, 0, sizeof(m_vn_4));
	memset(m_vn_5, 0, sizeof(m_vn_5));
	memset(m_vn_6, 0, sizeof(m_vn_6));
}
static const UINT8 PHONEMES_TO_SC01[0x40] =
{
	0x03, 0x2c, 0x3b, 0x3c, 0x22, 0x21, 0x29, 0x27, 0x20, 0x05, 0x01, 0x00, 0x2e, 0x2f, 0x15, 0x15,
	0x13, 0x26, 0x35, 0x17, 0x36, 0x16, 0x28, 0x37, 0x32, 0x32, 0x31, 0x23, 0x3a, 0x2b, 0x2b, 0x2b,
	0x18, 0x18, 0x18, 0x2d, 0x0e, 0x1e, 0x1c, 0x25, 0x2a, 0x19, 0x03, 0x03, 0x1b, 0x03, 0x03, 0x12,
	0x1f, 0x07, 0x11, 0x0f, 0x1d, 0x38, 0x39, 0x0c, 0x0d, 0x14, 0x08, 0x34, 0x28, 0x37, 0x02, 0x18
};

static void sc01_write(UINT8 phone)
{
	stream_update(speech_stream, 0);
	m_phone = phone;

	/* A new phoneme replaces a pending completion, but not a pending ROM latch. */
	if (!committing) {
		committing = 1;
		timer_adjust(phone_timer, TIME_IN_SEC(72.0 / m_mainclock), 0, 0);
	}
}

static void phone_tick(int param)
{
	stream_update(speech_stream, 0);
	if (param == 0) {
		committing = 0;
		phone_commit();
		timer_adjust(phone_timer, TIME_IN_SEC((16.0 * (m_rom_duration * 4 + 1) * 36 + 2) / m_mainclock), 1, 0);
		return;
	}

	if (!fifo_count) return;
	UINT8 previous = fifo[fifo_read];
	fifo_read = (fifo_read + 1) % ARRAY_LENGTH(fifo);
	--fifo_count;
	if (!fifo_count && previous != 0x3f) {
		fifo[fifo_write] = 0x3f;
		fifo_write = (fifo_write + 1) % ARRAY_LENGTH(fifo);
		++fifo_count;
	}
	if (fifo_count) sc01_write(fifo[fifo_read]);
}

static void request_tick(int param)
{
	data_request = 0;
	request_callback(data_request);
}

static void speech_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int samples)
{
	for (int i = 0; i < samples; ++i) {
		if (++m_sample_count & 1) chip_update();
		outputs[0][i] = analog_calc() * 32768;
	}
}

READ8_HANDLER(ssi263_r)
{
	return !data_request << 7;
}

WRITE8_HANDLER(ssi263_w)
{
	switch (offset) {
	case 0 :
	{
		int frame_time = 2048 * (16 - rate);
		int phoneme_time = frame_time * (4 - duration);
		UINT8 phoneme = data & 0x3f;
		duration = (data >> 5) & 3;
		/* SSI requests pace the CPU independently of the queued SC-01 speech. */
		data_request = 1;
		request_callback(data_request);
		if (mode < 3)
			timer_adjust(request_timer, TIME_IN_USEC(mode == 2 ? frame_time : phoneme_time), 0, 0);
		if (phoneme && fifo_count < ARRAY_LENGTH(fifo)) {
			fifo[fifo_write] = PHONEMES_TO_SC01[phoneme];
			fifo_write = (fifo_write + 1) % ARRAY_LENGTH(fifo);
			if (!fifo_count) sc01_write(PHONEMES_TO_SC01[phoneme]);
			++fifo_count;
		}
		break;
	}
	case 2 :
		stream_update(speech_stream, 0);
		rate = data >> 4;
		m_inflection = 1;
		break;
	case 3 :
		if (control && !(data & 0x80)) mode = duration;
		control = data & 0x80;
		break;
	}
}

void ssi263_reset(void)
{
	timer_adjust(phone_timer, TIME_NEVER, 0, 0);
	timer_adjust(request_timer, TIME_NEVER, 0, 0);
	fifo_read = fifo_write = fifo_count = committing = 0;
	duration = rate = control = mode = 0;
	data_request = 1;
	sc01_reset();
	request_callback(data_request);
}

/**
 * Register the state of the chip
 */
static void ssi263_state_save_register(void)
{
	state_save_register_item_array("ssi263", 0, fifo);
	state_save_register_item("ssi263", 0, fifo_read);
	state_save_register_item("ssi263", 0, fifo_write);
	state_save_register_item("ssi263", 0, fifo_count);
	state_save_register_item("ssi263", 0, duration);
	state_save_register_item("ssi263", 0, rate);
	state_save_register_item("ssi263", 0, control);
	state_save_register_item("ssi263", 0, mode);
	state_save_register_item("ssi263", 0, data_request);
	state_save_register_item("ssi263", 0, committing);
	state_save_register_item("ssi263", 0, m_mainclock);
	state_save_register_item("ssi263", 0, m_sclock);
	state_save_register_item("ssi263", 0, m_cclock);
	state_save_register_item("ssi263", 0, m_sample_count);
	state_save_register_item("ssi263", 0, m_inflection);
	state_save_register_item("ssi263", 0, m_phone);
	state_save_register_item("ssi263", 0, m_rom_duration);
	state_save_register_item("ssi263", 0, m_rom_vd);
	state_save_register_item("ssi263", 0, m_rom_cld);
	state_save_register_item("ssi263", 0, m_rom_fa);
	state_save_register_item("ssi263", 0, m_rom_fc);
	state_save_register_item("ssi263", 0, m_rom_va);
	state_save_register_item("ssi263", 0, m_rom_f1);
	state_save_register_item("ssi263", 0, m_rom_f2);
	state_save_register_item("ssi263", 0, m_rom_f2q);
	state_save_register_item("ssi263", 0, m_rom_f3);
	state_save_register_item("ssi263", 0, m_rom_closure);
	state_save_register_item("ssi263", 0, m_rom_pause);
	state_save_register_item("ssi263", 0, m_cur_fa);
	state_save_register_item("ssi263", 0, m_cur_fc);
	state_save_register_item("ssi263", 0, m_cur_va);
	state_save_register_item("ssi263", 0, m_cur_f1);
	state_save_register_item("ssi263", 0, m_cur_f2);
	state_save_register_item("ssi263", 0, m_cur_f2q);
	state_save_register_item("ssi263", 0, m_cur_f3);
	state_save_register_item("ssi263", 0, m_filt_fa);
	state_save_register_item("ssi263", 0, m_filt_fc);
	state_save_register_item("ssi263", 0, m_filt_va);
	state_save_register_item("ssi263", 0, m_filt_f1);
	state_save_register_item("ssi263", 0, m_filt_f2);
	state_save_register_item("ssi263", 0, m_filt_f2q);
	state_save_register_item("ssi263", 0, m_filt_f3);
	state_save_register_item("ssi263", 0, m_phonetick);
	state_save_register_item("ssi263", 0, m_ticks);
	state_save_register_item("ssi263", 0, m_pitch);
	state_save_register_item("ssi263", 0, m_closure);
	state_save_register_item("ssi263", 0, m_update_counter);
	state_save_register_item("ssi263", 0, m_cur_closure);
	state_save_register_item("ssi263", 0, m_noise);
	state_save_register_item("ssi263", 0, m_cur_noise);
	state_save_register_item_array("ssi263", 0, m_voice_1);
	state_save_register_item_array("ssi263", 0, m_voice_2);
	state_save_register_item_array("ssi263", 0, m_voice_3);
	state_save_register_item_array("ssi263", 0, m_noise_1);
	state_save_register_item_array("ssi263", 0, m_noise_2);
	state_save_register_item_array("ssi263", 0, m_noise_3);
	state_save_register_item_array("ssi263", 0, m_noise_4);
	state_save_register_item_array("ssi263", 0, m_vn_1);
	state_save_register_item_array("ssi263", 0, m_vn_2);
	state_save_register_item_array("ssi263", 0, m_vn_3);
	state_save_register_item_array("ssi263", 0, m_vn_4);
	state_save_register_item_array("ssi263", 0, m_vn_5);
	state_save_register_item_array("ssi263", 0, m_vn_6);
	state_save_register_item_array("ssi263", 0, m_f1_a);
	state_save_register_item_array("ssi263", 0, m_f1_b);
	state_save_register_item_array("ssi263", 0, m_f2v_a);
	state_save_register_item_array("ssi263", 0, m_f2v_b);
	state_save_register_item_array("ssi263", 0, m_f2n_a);
	state_save_register_item_array("ssi263", 0, m_f2n_b);
	state_save_register_item_array("ssi263", 0, m_f3_a);
	state_save_register_item_array("ssi263", 0, m_f3_b);
	state_save_register_item_array("ssi263", 0, m_f4_a);
	state_save_register_item_array("ssi263", 0, m_f4_b);
	state_save_register_item_array("ssi263", 0, m_fx_a);
	state_save_register_item_array("ssi263", 0, m_fx_b);
	state_save_register_item_array("ssi263", 0, m_fn_a);
	state_save_register_item_array("ssi263", 0, m_fn_b);
}

void* ssi263_start(int clock, const struct CustomSound_interface* config)
{
	char actual[HASH_BUF_SIZE];
	mame_file* file = mame_fopen("votrsc01", "sc01.bin", FILETYPE_ROM, 0);
	/* The synthesis ROM belongs to the speech device, outside the game's clone tree. */
	if (!file) fatalerror("Missing speech ROM: votrsc01/sc01.bin");
	if (mame_fsize(file) != sizeof(phone_rom) || mame_fread(file, phone_rom, sizeof(phone_rom)) != sizeof(phone_rom))
		fatalerror("Invalid SC-01 speech ROM length");
	mame_fclose(file);
	hash_compute(actual, phone_rom, sizeof(phone_rom), HASH_CRC | HASH_SHA1);
	if (!hash_data_is_equal(actual, CRC(528d1c57) SHA1(268b5884dce04e49e2376df3e2dc82e852b708c1), 0))
		fatalerror("Incorrect SC-01 speech ROM");
	request_callback = ((const struct ssi263_interface*)config->extra_data)->request;
	m_mainclock = clock;
	m_sclock = clock / 18.0;
	m_cclock = clock / 36.0;
	speech_stream = stream_create(0, 1, m_sclock, 0, speech_update);
	phone_timer = timer_alloc(phone_tick);
	request_timer = timer_alloc(request_tick);

	ssi263_state_save_register();

	return phone_rom;
}

