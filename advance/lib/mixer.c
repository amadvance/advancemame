/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 1999, 2000, 2001, 2002, 2003 Andrea Mazzoleni
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 * In addition, as a special exception, Andrea Mazzoleni
 * gives permission to link the code of this program with
 * the MAME library (or with modified versions of MAME that use the
 * same license as MAME), and distribute linked combinations including
 * the two.  You must obey the GNU General Public License in all
 * respects for all of the code used other than MAME.  If you modify
 * this file, you may extend this exception to your version of the
 * file, but you are not obligated to do so.  If you do not wish to
 * do so, delete this exception statement from your version.
 */

#include "portable.h"

#include "mixer.h"
#include "minimp3.h"
#include "wave.h"
#include "endianrw.h"
#include "soundall.h"
#include "log.h"

#ifdef USE_AAC
#include "aac.h"
#endif

#define MIXER_BUFFER_MAX 131072 /**< Max samples in the buffer */
#define MIXER_PAGE_SIZE 4096 /**< Size of the buffer read from disk */

/**
 * Size of the buffer for the MP3 data still to decode.
 * To synchronize, the decoder checks the headers of the next 10 frames, and
 * with less data it may drop some of them.
 */
#define MIXER_MP3_SIZE (5 * MIXER_PAGE_SIZE)

/**
 * Mixer stream.
 */
enum mixer_enum {
	mixer_none,
	mixer_raw_memory,
	mixer_raw_file,
	mixer_mp3_file,
	mixer_aac_file
};

/**
 * Mixer channel.
 */
struct mixer_channel_struct {
	enum mixer_enum type; /**< Type of the stream. */

	unsigned rate; /**< Sample rate. */
	unsigned nchannel; /**< Number of channel. */
	unsigned bit; /**< Number of bits. */
	adv_bool loop; /**< Looping flag. */

	adv_fz* file; /**< File buffer. */
	const unsigned char* data; /**< Memory buffer. */

	off_t start; /**< Start position in the file buffer. */
	off_t end; /**< End position in the file buffer. */
	off_t pos; /**< Current position in the file buffer. */

	/**
	 * Set when the input stream is empty.
	 * Note that pos==end doesn't necessary imply empty. For example the
	 * MP3 stream may have some cached data not already used.
	 */
	adv_bool empty;

	unsigned count; /**< Current samples in the mixer buffer. */
	unsigned silence_count; /**< Current silence samples in the mixer buffer. */

	int pivot; /**< Pivot for resampling. */
	int up; /**< Resampling pivot increment step. */
	int down; /**< Resampling pivot decrement step. */

	mp3dec_t mp3; /**< MP3 state. */
	unsigned char mp3_data[MIXER_MP3_SIZE]; /**< MP3 data read and not yet decoded. */
	unsigned mp3_pos; /**< Position of the data to decode in the buffer. */
	unsigned mp3_size; /**< Size of the data in the buffer, starting from 0. */
	off_t mp3_skipped; /**< Bytes skipped after the last decoded frame. */

#ifdef USE_AAC
	adv_aac* aac; /**< AAC decoder. */
	off_t aac_skipped; /**< Bytes skipped after the last decoded frame. */
#endif
};

struct mixer_channel_struct mixer_map[MIXER_CHANNEL_MAX];

static short mixer_raw_buffer[MIXER_BUFFER_MAX * 2]; /**< Buffer used to call sound_play() (*2 for stereo). */
static int mixer_buffer[MIXER_CHANNEL_MAX][MIXER_BUFFER_MAX * 2]; /**< Buffer for the mixed samples (*2 for stereo). */
static unsigned mixer_buffer_pos; /**< Position to play in the buffer in samples. */
static unsigned mixer_latency_size; /**< Required latency in samples. */
static unsigned mixer_buffer_size; /**< Required buffer in samples. */
static unsigned mixer_rate; /**< Current sample rate. */
static unsigned mixer_nchannel; /**< Number of active channels. */
static int mixer_ndivider; /**< Divider of the channel value. */

/****************************************************************************/
/* Mixing */

static void mixer_channel_alloc(unsigned channel, enum mixer_enum type, adv_bool loop)
{
	memset(&mixer_map[channel], 0, sizeof(mixer_map[channel]));

	mixer_map[channel].type = type;
	mixer_map[channel].loop = loop;

	mixer_map[channel].start = 0;
	mixer_map[channel].end = 0;
	mixer_map[channel].pos = 0;
	mixer_map[channel].empty = 0;

	mixer_map[channel].count = 0;
	mixer_map[channel].silence_count = 0;
}

static void mixer_channel_set(unsigned channel, unsigned rate, unsigned nchannel, unsigned bit)
{
	mixer_map[channel].rate = rate;
	mixer_map[channel].nchannel = nchannel;
	mixer_map[channel].bit = bit;

	mixer_map[channel].pivot = 0;
	mixer_map[channel].up = mixer_rate;
	mixer_map[channel].down = rate;
}

static void mixer_channel_free(unsigned channel)
{
	switch (mixer_map[channel].type) {
	case mixer_raw_file :
		fzclose(mixer_map[channel].file);
		break;
	case mixer_mp3_file :
		fzclose(mixer_map[channel].file);
		break;
#ifdef USE_AAC
	case mixer_aac_file :
		adv_aac_done(mixer_map[channel].aac);
		fzclose(mixer_map[channel].file);
		break;
#endif
	default :
		break;
	}

	mixer_map[channel].type = mixer_none;

	/* clear any stored data */
	memset(mixer_buffer[channel], 0, sizeof(mixer_buffer[channel]));
}

static inline void mixer_channel_abort(unsigned channel)
{
	if (mixer_map[channel].type != mixer_none)
		mixer_channel_free(channel);
}

/**
 * Check if the channel input stream is empty.
 */
static adv_bool mixer_channel_input_is_empty(unsigned channel)
{
	return mixer_map[channel].type == mixer_none
		|| mixer_map[channel].empty != 0;
}

/**
 * Check if the channel output is empty.
 * This function ensure that also the latency time is expired and which the sound
 * was effectively played.
 */
static adv_bool mixer_channel_output_is_empty(unsigned channel)
{
	return mixer_map[channel].type == mixer_none
		|| (mixer_map[channel].count == 0 && mixer_map[channel].silence_count > mixer_latency_size);
}

/**
 * Check if the channel buffered data is empty.
 */
static adv_bool mixer_channel_data_is_empty(unsigned channel)
{
	return mixer_map[channel].type == mixer_none
		|| (mixer_map[channel].count == 0);
}

/**
 * Check if the channel is active in some way.
 */
static adv_bool mixer_channel_is_active(unsigned channel)
{
	return mixer_map[channel].type != mixer_none
		&& (!mixer_channel_input_is_empty(channel) || !mixer_channel_output_is_empty(channel));
}

static void mixer_pump(unsigned buffered)
{
	int count;
	unsigned i;

	log_debug(("mixer:alsa: latency_size = %d, buffered = %d, count = %d\n", (int)mixer_latency_size, (int)buffered, (int)(mixer_latency_size - buffered)));

	count = mixer_latency_size - buffered;
	if (count < 0)
		count = 0;

	for (i = 0; i < mixer_nchannel; ++i) {
		if (mixer_channel_is_active(i)) {
			if (mixer_map[i].count && count > mixer_map[i].count) {
				count = mixer_map[i].count;
			}
		} else {
			/* close any file left open */
			mixer_channel_abort(i);
		}
	}

	for (i = 0; i < mixer_nchannel; ++i) {
		if (mixer_channel_is_active(i)) {
			if (mixer_map[i].count) {
				assert(mixer_map[i].count >= count);
				mixer_map[i].count -= count;
			} else {
				mixer_map[i].silence_count += count;
			}
		}
	}

	if (!count)
		soundb_play(0, 0);

	while (count) {
		unsigned run = count;
		if (mixer_buffer_pos + run > MIXER_BUFFER_MAX)
			run = MIXER_BUFFER_MAX - mixer_buffer_pos;

		for (i = 0; i < run; ++i) {
			unsigned pos;
			unsigned k;

			int c0 = 0;
			int c1 = 0;

			pos = (mixer_buffer_pos + i) * 2;

			for (k = 0; k < MIXER_CHANNEL_MAX; ++k) {
				c0 += mixer_buffer[k][pos];
				c1 += mixer_buffer[k][pos + 1];

				mixer_buffer[k][pos] = 0;
				mixer_buffer[k][pos + 1] = 0;
			}

			c0 /= mixer_ndivider; /* divider must be a signed int */
			c1 /= mixer_ndivider;

			if (c0 > 32767)
				c0 = 32767;
			if (c0 < -32768)
				c0 = -32768;
			if (c1 > 32767)
				c1 = 32767;
			if (c1 < -32768)
				c1 = -32768;

			mixer_raw_buffer[i * 2] = (short)c0;
			mixer_raw_buffer[i * 2 + 1] = (short)c1;
		}

		soundb_play(mixer_raw_buffer, run);

		mixer_buffer_pos += run;
		if (mixer_buffer_pos == MIXER_BUFFER_MAX)
			mixer_buffer_pos = 0;
		count -= run;
	}
}

/**
 * Return the number of samples to insert.
 * The samples are relative at the channel sample rate.
 */
static void mixer_channel_need(unsigned channel, unsigned* min, unsigned* max)
{
	int c;

	c = (int)mixer_buffer_size - mixer_map[channel].count;
	if (c < 0)
		*min = 0;
	else
		*min = c * mixer_map[channel].rate / mixer_rate;

	c = MIXER_BUFFER_MAX - mixer_map[channel].count;

	*max = c * mixer_map[channel].rate / mixer_rate;

	assert(*min <= *max);
}

static inline int s16le2int(const unsigned char* data)
{
	return ((int)(signed char)data[1] << 8) | (unsigned char)data[0];
}

static inline int u8le2int(const unsigned char* data)
{
	return ((int)(signed char)(data[0] - 128)) << 8;
}

static void mixer_channel_mix_stereo16(unsigned channel, const unsigned char* data, unsigned count)
{
	unsigned i;
	unsigned pos = mixer_buffer_pos + mixer_map[channel].count;
	if (pos >= MIXER_BUFFER_MAX)
		pos -= MIXER_BUFFER_MAX;

	for (i = 0; i < count; ++i) {
		int c0, c1;
		mixer_map[channel].pivot += mixer_map[channel].up;
		c0 = s16le2int(data);
		c1 = s16le2int(data + 2);
		while (mixer_map[channel].pivot > 0) {
			mixer_buffer[channel][pos * 2] += c0;
			mixer_buffer[channel][pos * 2 + 1] += c1;
			++pos;
			if (pos == MIXER_BUFFER_MAX)
				pos = 0;
			++mixer_map[channel].count;
			mixer_map[channel].pivot -= mixer_map[channel].down;
		}
		data += 4;
	}
}

static void mixer_channel_mix_mono16(unsigned channel, const unsigned char* data, unsigned count)
{
	unsigned i;
	unsigned pos = mixer_buffer_pos + mixer_map[channel].count;
	if (pos >= MIXER_BUFFER_MAX)
		pos -= MIXER_BUFFER_MAX;

	for (i = 0; i < count; ++i) {
		int c;
		mixer_map[channel].pivot += mixer_map[channel].up;
		c = s16le2int(data);
		while (mixer_map[channel].pivot > 0) {
			mixer_buffer[channel][pos * 2] += c;
			mixer_buffer[channel][pos * 2 + 1] += c;
			++pos;
			if (pos == MIXER_BUFFER_MAX)
				pos = 0;
			++mixer_map[channel].count;
			mixer_map[channel].pivot -= mixer_map[channel].down;
		}
		data += 2;
	}
}

static void mixer_channel_mix_stereo8(unsigned channel, const unsigned char* data, unsigned count)
{
	unsigned i;
	unsigned pos = mixer_buffer_pos + mixer_map[channel].count;
	if (pos >= MIXER_BUFFER_MAX)
		pos -= MIXER_BUFFER_MAX;

	for (i = 0; i < count; ++i) {
		int c0, c1;
		mixer_map[channel].pivot += mixer_map[channel].up;
		c0 = u8le2int(data);
		c1 = u8le2int(data + 1);
		while (mixer_map[channel].pivot > 0) {
			mixer_buffer[channel][pos * 2] += c0;
			mixer_buffer[channel][pos * 2 + 1] += c1;
			++pos;
			if (pos == MIXER_BUFFER_MAX)
				pos = 0;
			++mixer_map[channel].count;
			mixer_map[channel].pivot -= mixer_map[channel].down;
		}
		data += 2;
	}
}

static void mixer_channel_mix_mono8(unsigned channel, const unsigned char* data, unsigned count)
{
	unsigned i;
	unsigned pos = mixer_buffer_pos + mixer_map[channel].count;
	if (pos >= MIXER_BUFFER_MAX)
		pos -= MIXER_BUFFER_MAX;

	for (i = 0; i < count; ++i) {
		int c;
		mixer_map[channel].pivot += mixer_map[channel].up;
		c = u8le2int(data);
		while (mixer_map[channel].pivot > 0) {
			mixer_buffer[channel][pos * 2] += c;
			mixer_buffer[channel][pos * 2 + 1] += c;
			++pos;
			if (pos == MIXER_BUFFER_MAX)
				pos = 0;
			++mixer_map[channel].count;
			mixer_map[channel].pivot -= mixer_map[channel].down;
		}
		data += 1;
	}
}

static void mixer_channel_mix(unsigned channel, const unsigned char* data, unsigned count)
{
	if (mixer_map[channel].bit == 8) {
		if (mixer_map[channel].nchannel == 1) {
			mixer_channel_mix_mono8(channel, data, count);
		} else {
			mixer_channel_mix_stereo8(channel, data, count);
		}
	} else {
		if (mixer_map[channel].nchannel == 1) {
			mixer_channel_mix_mono16(channel, data, count);
		} else {
			mixer_channel_mix_stereo16(channel, data, count);
		}
	}
}

static void mixer_channel_loop_check(unsigned channel)
{
	if (mixer_map[channel].pos == mixer_map[channel].end
		&& mixer_map[channel].loop) {

		if (mixer_map[channel].file) {
			if (fzseek(mixer_map[channel].file, mixer_map[channel].start, SEEK_SET) != 0) {
				mixer_channel_abort(channel);
				return;
			}
		}

		mixer_map[channel].pos = mixer_map[channel].start;
	}
}

/***************************************************************************/
/* WAV */

/**
 * Play a WAV file.
 * If the channel is playing, it's stopped before.
 * The file is automatically closed if no error is reported.
 * \param channel Channel to use.
 * \param file File to play.
 * \param loop If loop the playing.
 */
adv_error mixer_play_file_wav(unsigned channel, adv_fz* file, adv_bool loop)
{
	unsigned rate;
	unsigned bit;
	unsigned nchannel;
	unsigned size;

	mixer_channel_abort(channel);

	if (wave_read(file, &nchannel, &bit, &size, &rate) != 0) {
		return -1;
	}

	mixer_channel_alloc(channel, mixer_raw_file, loop);
	mixer_channel_set(channel, rate, nchannel, bit);

	mixer_map[channel].file = file;
	mixer_map[channel].start = fztell(file);
	mixer_map[channel].end = mixer_map[channel].start + size;
	mixer_map[channel].pos = mixer_map[channel].start;

	return 0;
}

/**
 * Play a WAV memory file.
 * If the channel is playing, it's before stopped.
 * \param channel Channel to use.
 * \param begin, end Memory range to use.
 * \param loop If loop the playing.
 */
adv_error mixer_play_memory_wav(unsigned channel, const unsigned char* begin, const unsigned char* end, adv_bool loop)
{
	adv_fz* f;

	f = fzopenmemory(begin, end - begin);
	if (!f)
		return -1;

	if (mixer_play_file_wav(channel, f, loop) != 0) {
		fzclose(f);
		return -1;
	}

	return 0;
}

static adv_error mixer_raw_pump(unsigned channel)
{
	unsigned nmin;
	unsigned nmax;
	off_t run;
	unsigned sample_size;
	unsigned char data[MIXER_PAGE_SIZE];

	if (mixer_channel_input_is_empty(channel))
		return -1;

	mixer_channel_need(channel, &nmin, &nmax);

	/* no need */
	if (nmin == 0)
		return -1;

	sample_size = 4;
	if (mixer_map[channel].nchannel == 1)
		sample_size /= 2;
	if (mixer_map[channel].bit == 8)
		sample_size /= 2;

	nmin *= sample_size;
	nmax *= sample_size;

	run = nmin;

	if (mixer_map[channel].pos + run > mixer_map[channel].end)
		run = mixer_map[channel].end - mixer_map[channel].pos;
	if (run > MIXER_PAGE_SIZE)
		run = MIXER_PAGE_SIZE;

	assert(run % sample_size == 0);

	if (run) {
		if (mixer_map[channel].file) {
			if (fzread(data, run, 1, mixer_map[channel].file) != 1) {
				mixer_channel_abort(channel);
				return -1;
			}
			mixer_channel_mix(channel, data, run / sample_size);
		} else {
			mixer_channel_mix(channel, mixer_map[channel].data + mixer_map[channel].pos, run / sample_size);
		}
	}

	mixer_map[channel].pos += run;

	mixer_channel_loop_check(channel);

	/* check for the end of the stream */
	if (mixer_map[channel].pos == mixer_map[channel].end
		&& !mixer_map[channel].loop) {
		mixer_map[channel].empty = 1;
	}

	if (!run)
		return -1;

	return 0;
}

/***************************************************************************/
/* MP3 */

/* Read some data from the mp3 file stream */
static unsigned mp3_read_data(unsigned channel, unsigned char* data, unsigned max)
{
	off_t run;

	if (mixer_map[channel].pos == mixer_map[channel].end)
		return 0;

	run = max;
	if (mixer_map[channel].pos + run > mixer_map[channel].end)
		run = mixer_map[channel].end - mixer_map[channel].pos;

	if (!run)
		return 0;

	if (mixer_map[channel].file) {
		if (fzread(data, run, 1, mixer_map[channel].file) != 1) {
			mixer_channel_abort(channel);
			return 0;
		}
	} else {
		memcpy(data, mixer_map[channel].data + mixer_map[channel].pos, run);
	}

	mixer_map[channel].pos += run;

	mixer_channel_loop_check(channel);

	return run;
}

static adv_error mp3_skip(unsigned channel, unsigned size_to_skip, unsigned char* data, unsigned* pos, unsigned* run)
{
	/* skip data */
	while (size_to_skip) {
		if (*run >= size_to_skip) {
			*pos += size_to_skip;
			*run -= size_to_skip;
			size_to_skip = 0;
		} else {
			size_to_skip -= *run;
			*pos = 0;
			*run = mp3_read_data(channel, data, MIXER_PAGE_SIZE);
			if (!*run)
				return -1;
		}
	}

	return 0;
}

static adv_error mp3_read(unsigned char* c, unsigned channel, unsigned char* data, unsigned* pos, unsigned* run)
{
	if (!*run) {
		*pos = 0;
		*run = mp3_read_data(channel, data, MIXER_PAGE_SIZE);
		if (!*run)
			return -1;
	}

	*c = data[*pos];

	++*pos;
	--*run;

	return 0;
}

static adv_error mp3_read_id(unsigned char* id, unsigned channel, unsigned char* data, unsigned* pos, unsigned* run)
{
	if (mp3_read(id + 0, channel, data, pos, run) != 0)
		return -1;
	if (mp3_read(id + 1, channel, data, pos, run) != 0)
		return -1;
	if (mp3_read(id + 2, channel, data, pos, run) != 0)
		return -1;
	if (mp3_read(id + 3, channel, data, pos, run) != 0)
		return -1;
	return 0;
}

static adv_error mp3_read_le32(unsigned* v, unsigned channel, unsigned char* data, unsigned* pos, unsigned* run)
{
	unsigned char id[4];
	if (mp3_read_id(id, channel, data, pos, run) != 0)
		return -1;
	*v = id[0] | (id[1] << 8) | (id[2] << 16) | (id[3] << 24);
	return 0;
}

/* Append some data to the buffer to decode, that must have enough space */
static void mp3_insert(unsigned channel, const unsigned char* data, unsigned size)
{
	assert(mixer_map[channel].mp3_size + size <= MIXER_MP3_SIZE);

	memcpy(mixer_map[channel].mp3_data + mixer_map[channel].mp3_size, data, size);

	mixer_map[channel].mp3_size += size;
}

static adv_error mp3_first_read_stream(unsigned channel)
{
	unsigned char data[MIXER_PAGE_SIZE];
	unsigned pos = 0;
	unsigned run = mp3_read_data(channel, data, MIXER_PAGE_SIZE);
	if (!run) {
		return -1;
	}

	if (run >= 12
		&& data[0] == 'R' && data[1] == 'I' && data[2] == 'F' && data[3] == 'F'
		&& data[8] == 'W' && data[9] == 'A' && data[10] == 'V' && data[11] == 'E') {
		/* RIFF header */
		unsigned char id[4];

		log_std(("mixer: skip RIFF header\n"));

		if (mp3_skip(channel, 12, data, &pos, &run) != 0)
			return -1;

		if (mp3_read_id(id, channel, data, &pos, &run) != 0)
			return -1;

		while (memcmp(id, "data", 4) != 0) {
			unsigned size;
			if (mp3_read_le32(&size, channel, data, &pos, &run) != 0)
				return -1;
			if (size % 2)
				size += 1;

			if (mp3_skip(channel, size, data, &pos, &run) != 0)
				return -1;

			if (mp3_read_id(id, channel, data, &pos, &run) != 0)
				return -1;
		}

		if (mp3_skip(channel, 4, data, &pos, &run) != 0)
			return -1;

	} else if (run >= 10 && data[0] == 'I' && data[1] == 'D' && data[2] == '3'
		&& data[3] != 0xFF && data[4] != 0xFF
		&& (data[6] & 0x80) == 0 && (data[7] & 0x80) == 0
		&& (data[8] & 0x80) == 0 && (data[9] & 0x80) == 0) {

		/* ID3 tag header */
		unsigned size = (unsigned)data[9] | (((unsigned)data[8]) << 7) | (((unsigned)data[7]) << 14) | (((unsigned)data[6]) << 21);
		size += 10;

		log_std(("mixer: skip ID3 header %d\n", size));

		if (mp3_skip(channel, size, data, &pos, &run) != 0)
			return -1;
	}

	/*
	 * If the file is already restarted, there is nothing after the header.
	 * Without this check a looping channel would read it forever.
	 */
	if (!run && mixer_map[channel].pos == mixer_map[channel].start)
		return -1;

	mp3_insert(channel, data + pos, run);

	return 0;
}

/* Read some data from the mp3 file stream */
static adv_error mp3_read_stream(unsigned channel)
{
	if (mixer_map[channel].pos == mixer_map[channel].start) {
		return mp3_first_read_stream(channel);
	} else {
		unsigned char data[MIXER_PAGE_SIZE];
		unsigned run = mp3_read_data(channel, data, MIXER_PAGE_SIZE);

		if (!run) {
			return -1;
		}

		mp3_insert(channel, data, run);

		return 0;
	}
}

/* Fill the buffer of the data to decode */
static void mp3_fill(unsigned channel)
{
	struct mixer_channel_struct* mixer = &mixer_map[channel];

	/* there is space for another page, moving the data at the begin of the buffer */
	while (mixer->mp3_size - mixer->mp3_pos <= MIXER_MP3_SIZE - MIXER_PAGE_SIZE) {
		if (mixer->mp3_pos) {
			mixer->mp3_size -= mixer->mp3_pos;
			memmove(mixer->mp3_data, mixer->mp3_data + mixer->mp3_pos, mixer->mp3_size);
			mixer->mp3_pos = 0;
		}

		if (mp3_read_stream(channel) != 0)
			break;
	}
}

static adv_error mixer_mp3_pump(unsigned channel)
{
	struct mixer_channel_struct* mixer = &mixer_map[channel];
	mp3d_sample_t sample[MINIMP3_MAX_SAMPLES_PER_FRAME];
	unsigned char buffer[MINIMP3_MAX_SAMPLES_PER_FRAME * 2];
	mp3dec_frame_info_t info;
	unsigned nmin;
	unsigned nmax;
	unsigned i;
	int count;

	if (mixer_channel_input_is_empty(channel))
		return -1;

	if (mixer->rate) {
		/* check for avaiable space */
		mixer_channel_need(channel, &nmin, &nmax);

		/* no space */
		if (nmax < MINIMP3_MAX_SAMPLES_PER_FRAME)
			return -1;

		/* no need */
		if (nmin == 0)
			return -1;
	}

	mp3_fill(channel);

	/* the channel is closed if there is a read error */
	if (mixer->type == mixer_none)
		return -1;

	count = mp3dec_decode_frame(&mixer->mp3, mixer->mp3_data + mixer->mp3_pos, mixer->mp3_size - mixer->mp3_pos, sample, &info);

	if (!info.frame_bytes) {
		/* end of the stream */
		mixer->empty = 1;
		return -1;
	}

	mixer->mp3_pos += info.frame_bytes;

	if (!count) {
		/*
		 * Nothing decoded, but some data was skipped. Stop if there isn't
		 * any valid frame in the whole file, otherwise with a looping
		 * channel this function would be called forever.
		 */
		mixer->mp3_skipped += info.frame_bytes;
		if (mixer->mp3_skipped > mixer->end - mixer->start) {
			mixer->empty = 1;
			return -1;
		}
		return 0;
	}

	mixer->mp3_skipped = 0;

	/* delayed set of the channel */
	if (!mixer->rate)
		mixer_channel_set(channel, info.hz, info.channels, 16);

	/* the mixer expects the samples in little endian format */
	for (i = 0; i < count * info.channels; ++i)
		le_uint16_write(buffer + i * 2, sample[i]);

	/* override the nchannel value */
	if (info.channels == 1) {
		mixer_channel_mix_mono16(channel, buffer, count);
	} else {
		mixer_channel_mix_stereo16(channel, buffer, count);
	}

	return 0;
}

/**
 * Play a MP3 file.
 * If the channel is playing, it's stopped before.
 * The file is automatically closed if no error is reported.
 * \param channel Channel to use.
 * \param file File to play.
 * \param loop If loop the playing.
 */
adv_error mixer_play_file_mp3(unsigned channel, adv_fz* file, adv_bool loop)
{
	mixer_channel_abort(channel);

	mixer_channel_alloc(channel, mixer_mp3_file, loop);

	mixer_map[channel].file = file;
	mixer_map[channel].start = fztell(file);
	mixer_map[channel].end = fzsize(file);
	mixer_map[channel].pos = mixer_map[channel].start;

	mp3dec_init(&mixer_map[channel].mp3);

	return 0;
}

#ifdef USE_AAC
/***************************************************************************/
/* AAC */

/**
 * Read the next frame.
 * \return Size of the frame, or 0 at the end of the stream or on error.
 */
static unsigned aac_frame_read(unsigned channel, unsigned char* data)
{
	struct mixer_channel_struct* mixer = &mixer_map[channel];
	unsigned size;

	if (mixer->end - mixer->pos < ADV_AAC_HEADER_SIZE)
		return 0;

	if (fzread(data, ADV_AAC_HEADER_SIZE, 1, mixer->file) != 1)
		return 0;

	size = adv_aac_header_size_get(data);
	if (size == 0 || size > mixer->end - mixer->pos)
		return 0;

	if (fzread(data + ADV_AAC_HEADER_SIZE, size - ADV_AAC_HEADER_SIZE, 1, mixer->file) != 1)
		return 0;

	mixer->pos += size;

	return size;
}

static adv_error mixer_aac_pump(unsigned channel)
{
	struct mixer_channel_struct* mixer = &mixer_map[channel];
	unsigned char data[ADV_AAC_FRAME_MAX];
	short sample[ADV_AAC_SAMPLE_MAX * ADV_AAC_CHANNEL_MAX];
	unsigned char buffer[ADV_AAC_SAMPLE_MAX * ADV_AAC_CHANNEL_MAX * 2];
	unsigned size;
	unsigned count;
	unsigned nchannel;
	unsigned rate;
	unsigned nmin;
	unsigned nmax;
	unsigned i;

	if (mixer_channel_input_is_empty(channel))
		return -1;

	if (mixer->rate) {
		/* check for avaiable space */
		mixer_channel_need(channel, &nmin, &nmax);

		/* no space */
		if (nmax < ADV_AAC_SAMPLE_MAX)
			return -1;

		/* no need */
		if (nmin == 0)
			return -1;
	}

	size = aac_frame_read(channel, data);
	if (!size) {
		/* end of the stream */
		mixer->empty = 1;
		return -1;
	}

	mixer_channel_loop_check(channel);

	/* the channel is closed if there is a seek error */
	if (mixer->type == mixer_none)
		return -1;

	if (adv_aac_read(mixer->aac, data, size, sample, &count, &nchannel, &rate) != 0 || count == 0) {
		/*
		 * Ignore the damaged frames. Stop if there isn't any valid one in the
		 * whole file, otherwise with a looping channel this function would be
		 * called forever.
		 */
		mixer->aac_skipped += size;
		if (mixer->aac_skipped > mixer->end - mixer->start) {
			mixer->empty = 1;
			return -1;
		}
		return 0;
	}

	mixer->aac_skipped = 0;

	/* the frequency is known only after decoding, and it may change if the high frequencies start later */
	if (mixer->rate != rate)
		mixer_channel_set(channel, rate, nchannel, 16);

	/* the mixer expects the samples in little endian format */
	for (i = 0; i < count * nchannel; ++i)
		le_uint16_write(buffer + i * 2, sample[i]);

	if (nchannel == 1) {
		mixer_channel_mix_mono16(channel, buffer, count);
	} else {
		mixer_channel_mix_stereo16(channel, buffer, count);
	}

	return 0;
}

/**
 * Play an AAC file.
 * If the channel is playing, it's stopped before.
 * The file is automatically closed if no error is reported.
 * \param channel Channel to use.
 * \param file File to play. It must be in the ADTS format, without other data between the frames.
 * \param loop If loop the playing.
 */
adv_error mixer_play_file_aac(unsigned channel, adv_fz* file, adv_bool loop)
{
	adv_aac* aac;

	mixer_channel_abort(channel);

	aac = adv_aac_init();
	if (!aac)
		return -1;

	mixer_channel_alloc(channel, mixer_aac_file, loop);

	mixer_map[channel].file = file;
	mixer_map[channel].start = fztell(file);
	mixer_map[channel].end = fzsize(file);
	mixer_map[channel].pos = mixer_map[channel].start;
	mixer_map[channel].aac = aac;

	return 0;
}
#endif

static void mixer_channel_pump(unsigned channel)
{
	adv_error r;

	switch (mixer_map[channel].type) {
	case mixer_none :
		break;
	case mixer_raw_file :
	case mixer_raw_memory :
		do {
			r = mixer_raw_pump(channel);
		} while (r == 0);
		break;
	case mixer_mp3_file :
		do {
			r = mixer_mp3_pump(channel);
		} while (r == 0);
		break;
	case mixer_aac_file :
#ifdef USE_AAC
		do {
			r = mixer_aac_pump(channel);
		} while (r == 0);
#endif
		break;
	}
}

/***************************************************************************/
/* Main */

/**
 * Check if a channel is playing.
 */
adv_bool mixer_is_playing(unsigned channel)
{
	return mixer_channel_is_active(channel);
}

/**
 * Check if a channel is pushing data.
 * Pushing mean that it's still reading data from stream or if it has some data buffered.
 * A channel needs at least the latency time before to became inactive after it stop pushing.
 */
adv_bool mixer_is_pushing(unsigned channel)
{
	return mixer_map[channel].type != mixer_none
		&& (!mixer_channel_input_is_empty(channel) || !mixer_channel_data_is_empty(channel));
}

/**
 * Stop playing a channel.
 */
void mixer_stop(unsigned channel)
{
	mixer_channel_abort(channel);
}

/***************************************************************************/
/* Main */

/**
 * Poll the mixer.
 * This function must be called frequently. At least more frequently than the
 * buffer_time specified in the mixer_init() function.
 */
void mixer_poll(void)
{
	unsigned i;

	for (i = 0; i < mixer_nchannel; ++i)
		mixer_channel_pump(i);

	mixer_pump(soundb_buffered());
}

/**
 * Register the mixer configuration options.
 */
void mixer_reg(adv_conf* context)
{
	soundb_reg(context, 1);
	soundb_reg_driver_all(context);
}

/**
 * Load the mixer configuration options.
 */
adv_error mixer_load(adv_conf* context)
{
	if (soundb_load(context) != 0) {
		return -1;
	}

	return 0;
}

/**
 * Initialize the mixer.
 * \param rate Output rate.
 * \param nchannel Number of channels.
 * \param ndivider Integer divider of the to apply to all the channels. Generally it's the channel number.
 * \param buffer_time Size of the buffer in seconds.
 * Any stopped sound become not audible only after the specified buffer time.
 * \param latency_time Size of the latency in seconds.
 * Any played sound is audible only after the specified latency time.
 * The latency time must be less than the buffer time.
 */
adv_error mixer_init(unsigned rate, unsigned nchannel, unsigned ndivider, double buffer_time, double latency_time)
{
	unsigned i;

	assert(nchannel <= MIXER_CHANNEL_MAX);
	assert(ndivider > 0);

	log_std(("mixer: mixer_init(rate:%d, nchannel:%d, ndivider:%d, buffer:%g, latency:%g)\n", rate, nchannel, ndivider, buffer_time, latency_time));

	/* clear the buffers */
	memset(mixer_buffer, 0, sizeof(mixer_buffer));

	for (i = 0; i < MIXER_CHANNEL_MAX; ++i)
		mixer_map[i].type = mixer_none;

	mixer_nchannel = nchannel;
	mixer_ndivider = ndivider;
	mixer_rate = rate;

	if (buffer_time < latency_time)
		goto err;

	if (soundb_init(&mixer_rate, 1, latency_time) != 0)
		goto err;

	mixer_buffer_size = buffer_time * mixer_rate;
	if (mixer_buffer_size > MIXER_BUFFER_MAX)
		goto err_done;

	mixer_latency_size = latency_time * mixer_rate;
	if (mixer_latency_size > mixer_buffer_size)
		goto err_done;

	if (soundb_start(latency_time) != 0)
		goto err_done;

	return 0;

err_done:
	soundb_done();
err:
	return -1;
}

/**
 * Deinitialize the mixer.
 */
void mixer_done(void)
{
	unsigned i;

	log_std(("mixer: mixer_done()\n"));

	for (i = 0; i < MIXER_CHANNEL_MAX; ++i)
		mixer_channel_abort(i);

	soundb_stop();
	soundb_done();
}

/**
 * Set the mixer volume.
 */
void mixer_volume(double volume)
{
	soundb_volume(volume);
}

