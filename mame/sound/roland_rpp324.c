// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/*
 * Roland RPP-324 RDAC phrase player, as used on System Board Y2.
 */

/*
 * Differences from MAME:
 *
 * State uses C structures and the CUSTOM sound interface. Four 44.1 kHz
 * output streams use the existing mixer and stream synchronization.
 */
#include "driver.h"
#include "streams.h"
#include "sound/roland_rpp324.h"
#include "roland_rpp324_codec.h"
#define VOICES 32
#define SEQUENCES 8
#define QUEUE 8
static sound_stream* rpp_stream;
static const UINT8* rpp_rom;
static UINT32 rpp_rom_size;
typedef struct rpp_ramp {
	double value, target, delta;
	UINT32 remaining;
} rpp_ramp;
typedef struct rpp_voice {
	rdac_decoder decoder;
	UINT16 phrase;
	UINT16 queued[QUEUE];
	UINT8 queued_loops[QUEUE];
	UINT8 queued_late[QUEUE];
	UINT8 queue_count;
	UINT8 loops;
	UINT8 channels;
	UINT8 step;
	UINT8 phase;
	UINT8 late;
	INT8 owner;
	INT8 sequence;
	int playing;
	int paused;
	int release;
	int next_valid;
	INT16 current[2];
	INT16 next[2];
} rpp_voice;
typedef struct rpp_sequence {
	UINT32 start;
	UINT32 cursor;
	UINT32 end;
	UINT32 delay;
	UINT8 loops;
	int playing;
	int paused;
	int ended;
	int release;
} rpp_sequence;
typedef struct rpp_port {
	UINT8 source;
	UINT8 config;
	UINT8 time;
	UINT32 pulse;
} rpp_port;
static rpp_voice rpp_voices[VOICES];
static rpp_sequence rpp_sequences[SEQUENCES];
static rpp_port rpp_ports[8];
static rpp_ramp rpp_gain[VOICES];
static rpp_ramp rpp_pan[VOICES];
static rpp_ramp rpp_route[VOICES][4];
static rpp_ramp rpp_master[2];
static rpp_ramp rpp_output[4];
static UINT16 rpp_lowcut[4];
static UINT16 rpp_highcut[4];
static UINT8 rpp_lowgain[4];
static UINT8 rpp_effect[VOICES];
static UINT8 rpp_total_effect;
static int rpp_mix_c;
static int rpp_mono_c;
static UINT16 rpp_control;
static UINT8 rpp_handshake;
static UINT8 rpp_packet[6];
static UINT8 rpp_packet_pos;
static UINT32 rpp_sequence_table;
static UINT32 rpp_sequence_count;
static rpp_ramp rpp_ramp_default(void)
{
	rpp_ramp r = {
		0
	}; r.value = r.target = 127; return r;
}
static rpp_voice rpp_voice_default(void)
{
	rpp_voice r = {
		0
	}; r.loops = r.channels = 1; r.step = 8; r.owner = r.sequence = -1; r.decoder.index = 16; return r;
}
static rpp_sequence rpp_sequence_default(void)
{
	rpp_sequence r = {
		0
	}; r.loops = 1; return r;
}
static rpp_port rpp_port_default(void)
{
	rpp_port r = {
		0
	}; r.config = 0x40; r.time = 1; return r;
}

static void ramp_set(rpp_ramp* r, UINT8 level, UINT8 fade);
static double ramp_tick(rpp_ramp* r);
static void device_reset(void);
static void soft_reset(void);
static void reset_players(void);
static unsigned command_size(UINT8 op);
static UINT16 host_r(offs_t offset);
static void host_w(offs_t offset, UINT16 data, UINT16 mem_mask);
static void control_w(offs_t offset, UINT16 data, UINT16 mem_mask);
static void command_byte(UINT8 data);
static void event(unsigned source, int start);
static int playing(unsigned source);
static UINT16 status_r(void);
static void stop_voice(unsigned ch);
static int start_voice(unsigned ch, unsigned phrase, UINT8 loops, UINT8 late, int seq);
static void play(unsigned ch, unsigned phrase, UINT8 loops, UINT8 late, int immediate, int seq);
static void finish_voice(unsigned ch);
static void stop_sequence(unsigned id);
static void play_sequence(unsigned id, unsigned number, UINT8 loops);
static void step_sequence(unsigned id);
static void execute(const UINT8* p, int seq);
static void rpp_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int samples);

static void ramp_set(rpp_ramp* r, UINT8 level, UINT8 fade)
{
	r->target = level;
	r->remaining = (fade && fade != 127) ? ((UINT32)(fade)) * 441 : 0;
	r->delta = r->remaining ? (r->target - r->value) / r->remaining : 0;
	if (!r->remaining) {
		r->value = r->target;
	}
}

static double ramp_tick(rpp_ramp* r)
{
	if (r->remaining && !--r->remaining) {
		r->value = r->target;
	} else if (r->remaining) {
		r->value += r->delta;
	}
	return r->value;
}

static void device_reset(void)
{
	soft_reset();
	rpp_control = 0;
}

static void soft_reset(void)
{
	reset_players();
	for (unsigned ch = 0; ch < VOICES; ++ch) {
		rpp_voices[ch] = rpp_voice_default();
		rpp_gain[ch] = rpp_ramp_default();
		rpp_pan[ch] = rpp_ramp_default();
		ramp_set(&rpp_pan[ch], 64, 0);
		for (unsigned range_r = 0; range_r < sizeof(rpp_route[ch]) / sizeof((rpp_route[ch])[0]); ++range_r) {
			rpp_ramp* r = &(rpp_route[ch])[range_r];
			*r = rpp_ramp_default();
		}
	}
	for (unsigned range_r = 0; range_r < sizeof(rpp_master) / sizeof((rpp_master)[0]); ++range_r) {
		rpp_ramp* r = &(rpp_master)[range_r];
		*r = rpp_ramp_default();
	}
	for (unsigned range_r = 0; range_r < sizeof(rpp_output) / sizeof((rpp_output)[0]); ++range_r) {
		rpp_ramp* r = &(rpp_output)[range_r];
		*r = rpp_ramp_default();
	}
	for (unsigned i = 0; i < 8; ++i) {
		rpp_ports[i] = rpp_port_default();
		rpp_ports[i].source = i;
	}

	for (unsigned fill_i = 0; fill_i < sizeof(rpp_lowcut) / sizeof((rpp_lowcut)[0]); ++fill_i)
		(rpp_lowcut)[fill_i] = 0;
	for (unsigned fill_i = 0; fill_i < sizeof(rpp_highcut) / sizeof((rpp_highcut)[0]); ++fill_i)
		(rpp_highcut)[fill_i] = 4096;
	for (unsigned fill_i = 0; fill_i < sizeof(rpp_lowgain) / sizeof((rpp_lowgain)[0]); ++fill_i)
		(rpp_lowgain)[fill_i] = 127;
	for (unsigned fill_i = 0; fill_i < sizeof(rpp_effect) / sizeof((rpp_effect)[0]); ++fill_i)
		(rpp_effect)[fill_i] = 0;
	rpp_total_effect = 0;
	rpp_mix_c = 0;
	rpp_mono_c = 0;
	rpp_packet_pos = 0;
	rpp_handshake = 0;
}

static void reset_players(void)
{
	for (unsigned ch = 0; ch < VOICES; ++ch) {
		stop_voice(ch);
	}
	for (unsigned id = 0; id < SEQUENCES; ++id) {
		stop_sequence(id);
	}
}

static unsigned command_size(UINT8 op)
{
	if ((op >= 0xc0 && op <= 0xc5) || (op >= 0xc8 && op <= 0xcd)) {
		return 5;
	}
	switch (op) {
	case 0x80 : case 0x81 : case 0xfe :
		return 1;

	case 0x82 : case 0x8c : case 0x8d : case 0x98 : case 0x99 : case 0x9c : case 0x9d :
	case 0xd0 : case 0xd1 : case 0xe0 : case 0xe1 : case 0xf1 :
		return 2;

	case 0x83 : case 0x84 :
		return 3;

	case 0x85 : case 0x87 : case 0x89 : case 0x90 : case 0x91 : case 0x94 : case 0x95 :
	case 0xa0 : case 0xb0 : case 0xfc :
		return 4;

	case 0x86 : case 0x88 : case 0xf0 :
		return 5;

	default :
		return 0;
	}
}

static UINT16 host_r(offs_t offset)
{
	return offset ? rpp_handshake : 0;
}

static void host_w(offs_t offset, UINT16 data, UINT16 mem_mask)
{
	if (!(mem_mask & 0xff)) {
		return;
	}
	if (offset) {
		rpp_handshake = data;
		if (BIT(data, 7)) {
			rpp_packet_pos = 0;
		}
	} else {
		command_byte(data);
	}
}

static void control_w(offs_t offset, UINT16 data, UINT16 mem_mask)
{
	COMBINE_DATA(&rpp_control);
}

static void command_byte(UINT8 data)
{
	if (BIT(data, 7)) {
		rpp_packet_pos = 0;
		if (!command_size(data)) {
			rpp_handshake |= 0x80;
			return;
		}
	} else if (!rpp_packet_pos) {
		return;
	}
	rpp_packet[rpp_packet_pos++] = data;
	const unsigned length = command_size(rpp_packet[0]);
	if (rpp_packet_pos != length + 1) {
		return;
	}

	UINT8 sum = 0;
	for (unsigned i = 0; i < length; ++i) {
		sum += rpp_packet[i];
	}
	rpp_packet_pos = 0;
	if ((sum & 0x7f) != data) {
		rpp_handshake |= 0x80;
		logerror("rejected checksum for command %02x\n", rpp_packet[0]);
		return;
	}
	stream_update(rpp_stream, 0);
	execute(rpp_packet, -1);
	rpp_handshake &= ~0x80;
}

static void event(unsigned source, int start)
{
	for (unsigned range_p = 0; range_p < sizeof(rpp_ports) / sizeof((rpp_ports)[0]); ++range_p) {
		rpp_port* p = &(rpp_ports)[range_p];
		const unsigned mode = (p->config >> 4) & 3;
		if (p->source == source && (mode == 3 || mode == (start ? 1 : 2))) {
			p->pulse = MAX(1U, ((unsigned)(p->time))) * 441;
		}
	}
}

static int playing(unsigned source)
{
	if (BIT(source, 6)) {
		return rpp_sequences[source & 7].playing;
	}
	const rpp_voice* v = &(rpp_voices[source & 31]);
	return v->owner >= 0 && rpp_voices[v->owner].playing;
}

static UINT16 status_r(void)
{
	stream_update(rpp_stream, 0);
	UINT16 result = 0;
	for (unsigned i = 0; i < 8; ++i) {
		const rpp_port* p = &(rpp_ports[i]);
		const int active = (p->config & 0x30) ? (p->pulse != 0) : playing(p->source);
		if (active == ((int)(BIT(p->config, 6)))) {
			result |= 1U << i;
		}
	}
	return result;
}

static void stop_voice(unsigned ch)
{
	if (ch >= VOICES || rpp_voices[ch].owner < 0) {
		return;
	}
	const unsigned owner = rpp_voices[ch].owner;
	rpp_voice* v = &(rpp_voices[owner]);
	for (unsigned n = 0; n < v->channels; ++n) {
		event(owner + n, 0);
		rpp_voices[owner + n].owner = -1;
	}
	v->playing = 0;
	v->queue_count = 0;
	v->sequence = -1;
}

static int start_voice(unsigned ch, unsigned phrase, UINT8 loops, UINT8 late, int seq)
{
	rdac_phrase p;
	if (!describe(rpp_rom, rpp_rom_size, phrase, &p) || ch + p.channels > VOICES) {
		logerror("invalid phrase %u on channel %u\n", phrase, ch);
		return 0;
	}
	stop_voice(ch);
	if (p.channels == 2) {
		stop_voice(ch + 1);
	}

	rpp_voice* v = &(rpp_voices[ch]);
	*v = rpp_voice_default();
	v->phrase = phrase;
	v->loops = loops;
	v->late = late;
	v->channels = p.channels;
	v->step = p.step;
	v->sequence = seq;
	rdac_start(&v->decoder, &p);
	if (!rdac_frame(&v->decoder, rpp_rom, v->current)) {
		return 0;
	}
	v->next_valid = rdac_frame(&v->decoder, rpp_rom, v->next);
	v->playing = 1;
	for (unsigned n = 0; n < p.channels; ++n) {
		rpp_voices[ch + n].owner = ch;
		event(ch + n, 1);
	}
	if (late) {
		logerror("unmeasured Late mode %u\n", late);
	}

	return 1;
}

static void play(unsigned ch, unsigned phrase, UINT8 loops, UINT8 late, int immediate, int seq)
{
	if (ch >= VOICES) {
		return;
	}
	rdac_phrase p;
	if (!describe(rpp_rom, rpp_rom_size, phrase, &p)) {
		return;
	}

	if (p.channels == 2) {
		ch &= ~1U;
	}
	if (!immediate && rpp_voices[ch].owner >= 0) {
		rpp_voice* v = &(rpp_voices[rpp_voices[ch].owner]);
		if (v->queue_count == QUEUE) {
			logerror("phrase queue full\n");
			return;
		}
		const unsigned q = v->queue_count++;
		v->queued[q] = phrase;
		v->queued_loops[q] = loops;
		v->queued_late[q] = late;
		return;
	}
	start_voice(ch, phrase, loops, late, seq);
}

static void finish_voice(unsigned ch)
{
	rpp_voice* v = &(rpp_voices[ch]);
	const UINT8 phase = v->phase;
	if (v->decoder.failed) {
		logerror("malformed RDAC phrase %u at %08x\n", v->phrase, v->decoder.cursor);
		stop_voice(ch);
	} else if (v->release) {
		stop_voice(ch);
	} else if (v->queue_count) {
		const rpp_voice old = *v;
		start_voice(ch, old.queued[0], old.queued_loops[0], old.queued_late[0], old.sequence);
		v->queue_count = old.queue_count - 1;
		for (unsigned i = 0; i < v->queue_count; ++i) {
			v->queued[i] = old.queued[i + 1];
			v->queued_loops[i] = old.queued_loops[i + 1];
			v->queued_late[i] = old.queued_late[i + 1];
		}
	} else if (!v->loops || v->loops > 1) {
		start_voice(ch, v->phrase, v->loops ? v->loops - 1 : 0, v->late, v->sequence);
	} else {
		stop_voice(ch);
	}

	if (v->playing) {
		v->phase = phase;
	}
}

static void stop_sequence(unsigned id)
{
	for (unsigned ch = 0; ch < VOICES; ++ch) {
		if (rpp_voices[ch].owner == ch && rpp_voices[ch].sequence == id) {
			stop_voice(ch);
		}
	}
	if (rpp_sequences[id].playing) {
		event(0x40 | id, 0);
	}
	rpp_sequences[id] = rpp_sequence_default();
}

static void play_sequence(unsigned id, unsigned number, UINT8 loops)
{
	stop_sequence(id);
	if (number >= rpp_sequence_count) {
		logerror("invalid rpp_sequence %u\n", number);
		return;
	}
	rdac_phrase first;
	if (!describe(rpp_rom, rpp_rom_size, 0, &first)) {
		return;
	}
	const UINT32 start = read32(rpp_rom + rpp_sequence_table + number * 4) >> 3;
	const UINT32 end = (number + 1 < rpp_sequence_count) ? (read32(rpp_rom + rpp_sequence_table + (number + 1) * 4) >> 3) : first.start;
	if (start < rpp_sequence_table + rpp_sequence_count * 4 || start >= end || end > first.start || (start & 1)) {
		return;
	}

	rpp_sequence* s = &(rpp_sequences[id]);
	s->start = start;
	s->cursor = start;
	s->end = end;
	s->loops = loops;
	s->playing = 1;
	event(0x40 | id, 1);
}

static void step_sequence(unsigned id)
{
	rpp_sequence* s = &(rpp_sequences[id]);
	if (!s->playing || s->paused) {
		return;
	}
	if (s->delay) {
		--s->delay;
		return;
	}
	if (s->ended) {
		for (unsigned ch = 0; ch < VOICES; ++ch) {
			if (rpp_voices[ch].playing && rpp_voices[ch].owner == ch && rpp_voices[ch].sequence == id) {
				return;
			}
		}
		if (!s->release && (!s->loops || s->loops > 1)) {
			if (s->loops) {
				--s->loops;
			}
			s->cursor = s->start;
			s->ended = 0;
		} else {
			stop_sequence(id);
			return;
		}
	}

	for (unsigned count = 0; count < 32 && !s->ended && !s->delay; ++count) {
		if (s->cursor >= s->end) {
			stop_sequence(id);
			return;
		}
		UINT8 packet[6] = {
			0
		};
		packet[0] = rpp_rom[s->cursor ^ 1];
		const unsigned size = command_size(packet[0]);
		if (!size || s->cursor + size + 1 > s->end) {
			logerror("invalid rpp_sequence packet\n");
			stop_sequence(id);
			return;
		}
		UINT8 sum = packet[0];
		for (unsigned i = 1; i <= size; ++i) {
			packet[i] = rpp_rom[(s->cursor + i) ^ 1];
			if (i < size) {
				sum += packet[i];
			}
		}
		if ((sum & 0x7f) != packet[size]) {
			logerror("bad rpp_sequence checksum\n");
			stop_sequence(id);
			return;
		}
		s->cursor += (size + 2) & ~1U;
		if (packet[0] == 0xfe) {
			s->ended = 1;
		} else if (packet[0] == 0xfc) {
			s->delay = (((UINT32)(packet[1])) << 14) | (packet[2] << 7) | packet[3];
		} else if (packet[0] == 0xf0 || packet[0] == 0xf1 || packet[0] == 0x80 || packet[0] == 0x81) {
			logerror("unsupported rpp_sequence control %02x\n", packet[0]);
			stop_sequence(id);
			return;
		} else {
			execute(packet, id);
		}
	}
}

static void execute(const UINT8* p, int seq)
{
	const unsigned op = p[0];
	const unsigned ch = p[1] & 31;
	if ((op >= 0xc0 && op <= 0xc5) || (op >= 0xc8 && op <= 0xcd)) {
		play(ch, (p[3] << 7) | p[4], p[2], op & 7, BIT(op, 3), seq);
		return;
	}
	switch (op) {
	case 0x80 :
		soft_reset();
		break;

	case 0x81 :
		reset_players();
		ramp_set(&rpp_master[1], 127, 0);
		break;

	case 0x82 :
		rpp_mono_c = ((int)(p[1]));
		break;

	case 0x83 : case 0x84 :
		ramp_set(&rpp_master[op - 0x83], p[2], p[1]);
		break;

	case 0x85 :
		if ((p[1] & ~5) == 0) {
			ramp_set(&rpp_output[BIT(p[1], 0) | (BIT(p[1], 2) << 1)], p[3], p[2]);
		}
		break;

	case 0x86 : case 0x87 : case 0x88 :
		if ((p[1] & ~5) == 0) {
			const unsigned output = BIT(p[1], 0) | (BIT(p[1], 2) << 1);
			if (op == 0x86) {
				rpp_lowcut[output] = (p[3] << 7) | p[4];
			} else if (op == 0x87) {
				rpp_lowgain[output] = p[3];
			} else {
				rpp_highcut[output] = (p[3] << 7) | p[4];
			}
			logerror("filter command %02x stored, filter response unmeasured\n", op);
		}
		break;

	case 0x89 :
	{
		rpp_port* target = &(rpp_ports[p[2] & 7]);
		if (target->source != p[1] || target->config != p[2]) {
			target->pulse = 0;
		}
		target->source = p[1];
		target->config = p[2];
		target->time = p[3];
		break;
	}

	case 0x8c :
		rpp_total_effect = p[1];
		break;

	case 0x8d :
		rpp_mix_c = ((int)(p[1]));
		break;

	case 0x90 : case 0x91 : case 0x94 : case 0x95 :
		ramp_set(&rpp_route[ch][BIT(op, 0) | (BIT(op, 2) << 1)], p[3], p[2]);
		break;

	case 0x98 : case 0x99 : case 0x9c : case 0x9d :
	{
		const unsigned bit = BIT(op, 2);
		rpp_effect[ch] = (rpp_effect[ch] & ~(1U << bit)) | (BIT(op, 0) << bit);
		break;
	}

	case 0xa0 :
		ramp_set(&rpp_pan[ch], p[3], p[2]);
		break;

	case 0xb0 :
		ramp_set(&rpp_gain[ch], p[3], p[2]);
		break;

	case 0xd0 : case 0xd1 :
		if (rpp_voices[ch].owner >= 0) {
			rpp_voices[rpp_voices[ch].owner].paused = BIT(op, 0);
		}
		break;

	case 0xe0 :
		stop_voice(ch);
		break;

	case 0xe1 :
		if (rpp_voices[ch].owner >= 0) {
			rpp_voices[rpp_voices[ch].owner].release = 1;
		}
		break;

	case 0xf0 :
		play_sequence(p[1] & 7, (p[3] << 7) | p[4], p[2]);
		break;

	case 0xf1 :
	{
		const unsigned id = p[1] & 7;
		const unsigned mode = (p[1] >> 5) & 3;
		if (!mode) {
			stop_sequence(id);
		} else if (mode == 1) {
			rpp_sequences[id].release = 1;
			rpp_sequences[id].ended = 1;
			for (unsigned range_v = 0; range_v < sizeof(rpp_voices) / sizeof((rpp_voices)[0]); ++range_v) {
				rpp_voice* v = &(rpp_voices)[range_v];
				if (v->sequence == id) {
					v->release = 1;
				}
			}
		} else {
			rpp_sequences[id].paused = (mode == 2);
			for (unsigned range_v = 0; range_v < sizeof(rpp_voices) / sizeof((rpp_voices)[0]); ++range_v) {
				rpp_voice* v = &(rpp_voices)[range_v];
				if (v->sequence == id) {
					v->paused = (mode == 2);
				}
			}
		}
		break;
	}

	default :
		logerror("unsupported host command %02x\n", op);
		break;
	}
}

static void rpp_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int samples)
{
	for (int i = 0; i < samples; ++i) {
		for (unsigned id = 0; id < SEQUENCES; ++id) {
			step_sequence(id);
		}

		double gain[VOICES];
		double pan[VOICES];
		double route[VOICES][4];
		for (unsigned ch = 0; ch < VOICES; ++ch) {
			gain[ch] = ramp_tick(&rpp_gain[ch]) / 127.0;
			pan[ch] = ramp_tick(&rpp_pan[ch]);
			for (unsigned n = 0; n < 4; ++n) {
				route[ch][n] = ramp_tick(&rpp_route[ch][n]) / 127.0;
			}
		}

		double mix[4] = {
			0
		};
		for (unsigned ch = 0; ch < VOICES; ++ch) {
			rpp_voice* v = &(rpp_voices[ch]);
			if (!v->playing || v->owner != ch || v->paused) {
				continue;
			}
			for (unsigned n = 0; n < v->channels; ++n) {
				const unsigned physical = ch + n;
				double sample = v->current[n];
				if (v->next_valid) {
					sample += (v->next[n] - sample) * (v->phase / 8.0);
				}
				sample *= gain[physical];
				const double left = MIN(1.0, (127.0 - pan[physical]) / 63.0);
				const double right = MIN(1.0, pan[physical] / 64.0);
				for (unsigned out = 0; out < 4; ++out) {
					mix[out] += sample * route[physical][out] * ((out & 1) ? right : left);
				}
			}
			v->phase += v->step;
			if (v->phase >= 8) {
				v->phase -= 8;
				if (v->next_valid) {
					memcpy(v->current, v->next, sizeof(v->next));
					v->next_valid = rdac_frame(&v->decoder, rpp_rom, v->next);
				} else {
					finish_voice(ch);
				}
			}
		}

		const double master = ramp_tick(&rpp_master[0]) * ramp_tick(&rpp_master[1]) / (127.0 * 127.0);
		for (unsigned out = 0; out < 4; ++out) {
			mix[out] *= ramp_tick(&rpp_output[out]) * master / 127.0;
		}
		if (rpp_mono_c) {
			mix[2] = mix[3] = (mix[2] + mix[3]) * 0.5;
		}
		if (rpp_mix_c) {
			mix[0] += mix[2];
			mix[1] += mix[3];
		}
		for (unsigned out = 0; out < 4; ++out) {
			outputs[out][i] = ((INT32)(CLAMP(mix[out], -32768.0, 32767.0)));
		}
		for (unsigned range_p = 0; range_p < sizeof(rpp_ports) / sizeof((rpp_ports)[0]); ++range_p) {
			rpp_port* p = &(rpp_ports)[range_p];
			if (p->pulse) {
				--p->pulse;
			}
		}
	}
}

READ16_HANDLER(roland_rpp324_host_r)
{
	return host_r(offset);
}
WRITE16_HANDLER(roland_rpp324_host_w)
{
	host_w(offset, data, ~mem_mask);
}
READ16_HANDLER(roland_rpp324_status_r)
{
	return status_r();
}
READ16_HANDLER(roland_rpp324_control_r)
{
	return rpp_control;
}
WRITE16_HANDLER(roland_rpp324_control_w)
{
	control_w(offset, data, mem_mask);
}
static void rpp_reset(void* token)
{
	device_reset();
}
/**
 * Register the state of the chip
 */
static void rpp324_state_save_register(void)
{
	int i, j;

	for (i = 0; i < 32; ++i) {
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].decoder.cursor);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].decoder.end);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].decoder.limit);
		state_save_register_item_array("rpp324_rpp_voices", i, rpp_voices[i].decoder.silence);
		state_save_register_item_array("rpp324_rpp_voices", i, rpp_voices[i].decoder.previous);
		state_save_register_item_2d_array("rpp324_rpp_voices", i, rpp_voices[i].decoder.pcm);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].decoder.table);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].decoder.channels);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].decoder.index);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].decoder.failed);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].phrase);
		state_save_register_item_array("rpp324_rpp_voices", i, rpp_voices[i].queued);
		state_save_register_item_array("rpp324_rpp_voices", i, rpp_voices[i].queued_loops);
		state_save_register_item_array("rpp324_rpp_voices", i, rpp_voices[i].queued_late);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].queue_count);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].loops);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].channels);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].step);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].phase);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].late);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].owner);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].sequence);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].playing);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].paused);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].release);
		state_save_register_item("rpp324_rpp_voices", i, rpp_voices[i].next_valid);
		state_save_register_item_array("rpp324_rpp_voices", i, rpp_voices[i].current);
		state_save_register_item_array("rpp324_rpp_voices", i, rpp_voices[i].next);
	}
	for (i = 0; i < 8; ++i) {
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].start);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].cursor);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].end);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].delay);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].loops);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].playing);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].paused);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].ended);
		state_save_register_item("rpp324_rpp_sequences", i, rpp_sequences[i].release);
	}
	for (i = 0; i < 8; ++i) {
		state_save_register_item("rpp324_rpp_ports", i, rpp_ports[i].source);
		state_save_register_item("rpp324_rpp_ports", i, rpp_ports[i].config);
		state_save_register_item("rpp324_rpp_ports", i, rpp_ports[i].time);
		state_save_register_item("rpp324_rpp_ports", i, rpp_ports[i].pulse);
	}
	for (i = 0; i < 32; ++i) {
		state_save_register_item("rpp324_rpp_gain", i, rpp_gain[i].value);
		state_save_register_item("rpp324_rpp_gain", i, rpp_gain[i].target);
		state_save_register_item("rpp324_rpp_gain", i, rpp_gain[i].delta);
		state_save_register_item("rpp324_rpp_gain", i, rpp_gain[i].remaining);
	}
	for (i = 0; i < 32; ++i) {
		state_save_register_item("rpp324_rpp_pan", i, rpp_pan[i].value);
		state_save_register_item("rpp324_rpp_pan", i, rpp_pan[i].target);
		state_save_register_item("rpp324_rpp_pan", i, rpp_pan[i].delta);
		state_save_register_item("rpp324_rpp_pan", i, rpp_pan[i].remaining);
	}
	for (i = 0; i < 32; ++i)
		for (j = 0; j < 4; ++j) {
			state_save_register_item("rpp324_rpp_route", i * 4 + j, rpp_route[i][j].value);
			state_save_register_item("rpp324_rpp_route", i * 4 + j, rpp_route[i][j].target);
			state_save_register_item("rpp324_rpp_route", i * 4 + j, rpp_route[i][j].delta);
			state_save_register_item("rpp324_rpp_route", i * 4 + j, rpp_route[i][j].remaining);
		}
	for (i = 0; i < 2; ++i) {
		state_save_register_item("rpp324_rpp_master", i, rpp_master[i].value);
		state_save_register_item("rpp324_rpp_master", i, rpp_master[i].target);
		state_save_register_item("rpp324_rpp_master", i, rpp_master[i].delta);
		state_save_register_item("rpp324_rpp_master", i, rpp_master[i].remaining);
	}
	for (i = 0; i < 4; ++i) {
		state_save_register_item("rpp324_rpp_output", i, rpp_output[i].value);
		state_save_register_item("rpp324_rpp_output", i, rpp_output[i].target);
		state_save_register_item("rpp324_rpp_output", i, rpp_output[i].delta);
		state_save_register_item("rpp324_rpp_output", i, rpp_output[i].remaining);
	}
	state_save_register_item_array("rpp324", 0, rpp_lowcut);
	state_save_register_item_array("rpp324", 0, rpp_highcut);
	state_save_register_item_array("rpp324", 0, rpp_lowgain);
	state_save_register_item_array("rpp324", 0, rpp_effect);
	state_save_register_item("rpp324", 0, rpp_total_effect);
	state_save_register_item("rpp324", 0, rpp_mix_c);
	state_save_register_item("rpp324", 0, rpp_mono_c);
	state_save_register_item("rpp324", 0, rpp_control);
	state_save_register_item("rpp324", 0, rpp_handshake);
	state_save_register_item_array("rpp324", 0, rpp_packet);
	state_save_register_item("rpp324", 0, rpp_packet_pos);
	state_save_register_item("rpp324", 0, rpp_sequence_table);
	state_save_register_item("rpp324", 0, rpp_sequence_count);
}

static void* rpp_start(int clock, const struct CustomSound_interface* config)
{
	rdac_phrase first;
	rpp_rom = memory_region(REGION_SOUND1);
	rpp_rom_size = memory_region_length(REGION_SOUND1);
	rpp_stream = stream_create(0, 4, 44100, 0, rpp_update);
	rpp_sequence_table = phrase_count(rpp_rom, rpp_rom_size) * 10 + 4;
	rpp_sequence_count = 0;
	if (describe(rpp_rom, rpp_rom_size, 0, &first) && rpp_sequence_table + 4 <= first.start) {
		UINT32 start = read32(rpp_rom + rpp_sequence_table) >> 3;
		if (start > rpp_sequence_table && start < first.start && !((start - rpp_sequence_table) & 3))
			rpp_sequence_count = MIN((start - rpp_sequence_table) / 4, 4096U);
	}
	device_reset();

	rpp324_state_save_register();

	return rpp_stream;
}
struct CustomSound_interface roland_rpp324_interface = {
	rpp_start, 0, rpp_reset, 0
};

