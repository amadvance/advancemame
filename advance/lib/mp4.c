/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 1999, 2000, 2001, 2002, 2003, 2004 Andrea Mazzoleni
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

#include "mp4.h"
#include "endianrw.h"
#include "error.h"

#include "h264.h"

#ifdef USE_AAC
#include "aac.h"
#endif

/** \name MP4_BOX */
/*@{*/
#define MP4_BOX_MOOV 0x6d6f6f76
#define MP4_BOX_TRAK 0x7472616b
#define MP4_BOX_MDIA 0x6d646961
#define MP4_BOX_MDHD 0x6d646864
#define MP4_BOX_MINF 0x6d696e66
#define MP4_BOX_STBL 0x7374626c
#define MP4_BOX_STSD 0x73747364
#define MP4_BOX_STTS 0x73747473
#define MP4_BOX_STSC 0x73747363
#define MP4_BOX_STSZ 0x7374737a
#define MP4_BOX_STCO 0x7374636f
#define MP4_BOX_CO64 0x636f3634
#define MP4_BOX_CTTS 0x63747473
#define MP4_BOX_AVC1 0x61766331
#define MP4_BOX_AVCC 0x61766343
#define MP4_BOX_MP4A 0x6d703461
#define MP4_BOX_ESDS 0x65736473
/*@}*/

#define MP4_MOOV_MAX (64 * 1024 * 1024) /**< Max size of the index of the file. */
#define MP4_PIXEL_MAX (4096 * 4096) /**< Max number of pixels of a frame. */
#define MP4_REORDER_MAX 32 /**< Max distance in the file of two frames shown one after the other. H.264 allows to move a frame up to 16 positions. */

/**
 * Block of data in memory.
 */
struct mp4_box {
	const unsigned char* data; /**< Data, without the header. */
	unsigned size; /**< Size of the data. */
};

/**
 * Sample of a track. It's a video frame, or a sound frame.
 */
struct mp4_sample {
	off_t offset; /**< Position in the file. */
	unsigned size; /**< Size in bytes. */
	unsigned tick; /**< Duration. */
	int64 time; /**< When it's shown, in ticks. */
};

/**
 * Track of the file.
 */
struct mp4_track {
	unsigned frequency; /**< Number of ticks for second. */
	unsigned count; /**< Number of samples. */
	struct mp4_sample* map; /**< Samples. */
	struct mp4_box entry; /**< Description of the data, valid only until the index of the file is in memory. */
};

/**
 * Decoded picture. The data is owned by the decoder.
 */
struct mp4_picture {
	const uint8* plane[3]; /**< Y, U and V planes at 8 bits. */
	ptrdiff_t stride_y; /**< Size of the rows of the Y plane. */
	ptrdiff_t stride_uv; /**< Size of the rows of the U and V planes. */
	unsigned width; /**< Width in pixels. */
	unsigned height; /**< Height in pixels. */
	unsigned shift_x; /**< 1 if the U and V planes have half of the width. */
	unsigned shift_y; /**< 1 if the U and V planes have half of the height. */
	adv_bool is_gray; /**< Without the U and V planes. */
	adv_bool is_bt709; /**< If it uses the BT.709 matrix, otherwise it's the BT.601 one. */
	adv_bool is_full; /**< If it uses the full range of the values. */
};

struct adv_mp4_struct {
	struct mp4_track video; /**< Video track. */
	unsigned index; /**< Next sample to read. */
	off_t pos; /**< Current position in the file. */

	adv_h264* h264; /**< H.264 decoder. */
	struct mp4_sample* sample; /**< Sample in decoding. */
	unsigned char* sample_ptr; /**< Data of the sample. */
	unsigned sample_max; /**< Allocated size of the data of the sample. */
	const unsigned char* data; /**< Data of the sample not yet decoded. */
	unsigned size; /**< Size of the data not yet decoded. */
	adv_bool flush; /**< If all the samples were decoded. */

	uint32* rgb_ptr; /**< Current image buffer. */
	unsigned rgb_width; /**< Width of the image buffer. */
	unsigned rgb_height; /**< Height of the image buffer. */
};

/***************************************************************************/
/* Boxes */

/**
 * Extract the next box.
 * \param parent Where to search. It's updated to skip the extracted box.
 * \param type Where to put the type of the box.
 * \param box Where to put the content of the box.
 * \return
 *   - == 0 ok
 *   - == 1 end of the data
 *   - < 0 error
 */
static adv_error mp4_box_next(struct mp4_box* parent, unsigned* type, struct mp4_box* box)
{
	unsigned size;

	if (parent->size < 8)
		return 1;

	size = be_uint32_read(parent->data);
	*type = be_uint32_read(parent->data + 4);

	/* the boxes in memory are too small to use the 64 bit size */
	if (size < 8 || size > parent->size)
		return -1;

	box->data = parent->data + 8;
	box->size = size - 8;
	parent->data += size;
	parent->size -= size;

	return 0;
}

/**
 * Search a box.
 */
static adv_error mp4_box_find(struct mp4_box parent, unsigned type, struct mp4_box* box)
{
	unsigned t;

	while (mp4_box_next(&parent, &t, box) == 0) {
		if (t == type)
			return 0;
	}

	return -1;
}

/**
 * Search a box containing a table.
 * \param entry Size of each entry of the table.
 * \param head Size of the data before the entries, ending with the number of entries.
 * \param table Where to put the entries.
 * \param count Where to put the number of entries.
 */
static adv_error mp4_table_find(struct mp4_box parent, unsigned type, unsigned entry, unsigned head, struct mp4_box* table, unsigned* count)
{
	if (mp4_box_find(parent, type, table) != 0)
		return -1;

	if (table->size < head)
		return -1;

	*count = be_uint32_read(table->data + head - 4);
	table->data += head;
	table->size -= head;

	if (*count > table->size / entry)
		return -1;

	return 0;
}

/**
 * Read the index of the file.
 * \param data Where to put the allocated data.
 */
static adv_error mp4_moov_read(adv_fz* f, struct mp4_box* moov, unsigned char** data, const char** error)
{
	off_t end = fzsize(f);
	off_t pos = 0;

	while (end - pos >= 8) {
		unsigned char head[16];
		unsigned type;
		unsigned head_size;
		uint64 size;

		if (fzseek(f, pos, SEEK_SET) != 0 || fzread(head, 8, 1, f) != 1) {
			error_set_r(error, "Error reading the MP4 file");
			return -1;
		}

		size = be_uint32_read(head);
		type = be_uint32_read(head + 4);
		head_size = 8;

		if (size == 0) {
			/* up to the end of the file */
			size = end - pos;
		} else if (size == 1) {
			if (fzread(head + 8, 8, 1, f) != 1) {
				error_set_r(error, "Error reading the MP4 file");
				return -1;
			}
			size = ((uint64)be_uint32_read(head + 8) << 32) | be_uint32_read(head + 12);
			head_size = 16;
		}

		if (size < head_size || size > end - pos) {
			error_set_r(error, "Invalid MP4 box size");
			return -1;
		}

		if (type == MP4_BOX_MOOV) {
			size -= head_size;
			if (size == 0 || size > MP4_MOOV_MAX) {
				error_set_r(error, "Invalid MP4 index size");
				return -1;
			}

			*data = malloc(size);
			if (!*data) {
				error_set_r(error, "Low memory");
				return -1;
			}

			if (fzread(*data, size, 1, f) != 1) {
				error_set_r(error, "Error reading the MP4 file");
				free(*data);
				return -1;
			}

			moov->data = *data;
			moov->size = size;
			return 0;
		}

		pos += size;
	}

	error_set_r(error, "Missing MP4 index");
	return -1;
}

/***************************************************************************/
/* Tracks */

/** \name MP4_STREAM Types of the sound streams. */
/*@{*/
#define MP4_STREAM_AAC 0x40 /**< MPEG-4 audio, that includes other formats. */
#define MP4_STREAM_AAC_LC 0x67 /**< MPEG-2 AAC. */
#define MP4_STREAM_MP3_LOW 0x69 /**< MPEG-2 audio. */
#define MP4_STREAM_MP3 0x6B /**< MPEG-1 audio. */
/*@}*/

/**
 * Get the type of the stream from a sound description.
 * \param config Where to put the configuration of the stream. Empty if missing.
 * \return Type of the stream, or 0 on error.
 */
static unsigned mp4_sound_type(struct mp4_box entry, struct mp4_box* config)
{
	struct mp4_box esds;
	unsigned pos;
	unsigned type;
	unsigned size;
	unsigned i;

	config->data = 0;
	config->size = 0;

	/* skip the fixed part of the description */
	if (entry.size < 28)
		return 0;
	entry.data += 28;
	entry.size -= 28;

	if (mp4_box_find(entry, MP4_BOX_ESDS, &esds) != 0)
		return 0;

	/*
	 * After the version there is a descriptor of type 3, that contains one of
	 * type 4 starting with the type of the stream, that contains the one of
	 * type 5 with the configuration. The size of a descriptor uses up to
	 * 4 bytes, all with the high bit set but the last one.
	 */
	type = 0;
	pos = 4;
	for (i = 3; i <= 5; ++i) {
		if (pos >= esds.size || esds.data[pos] != i)
			return type;
		++pos;
		size = 0;
		while (pos < esds.size && (esds.data[pos] & 0x80) != 0) {
			size = size << 7 | (esds.data[pos] & 0x7F);
			++pos;
		}
		if (pos >= esds.size)
			return type;
		size = size << 7 | esds.data[pos];
		++pos;

		switch (i) {
		case 3 :
			/* skip the identifier, and refuse the optional fields */
			if (pos + 3 > esds.size)
				return 0;
			if ((esds.data[pos + 2] & 0xE0) != 0)
				return 0;
			pos += 3;
			break;
		case 4 :
			if (pos >= esds.size)
				return 0;
			type = esds.data[pos];
			/* skip also the size of the buffer and the bitrate */
			pos += 13;
			break;
		case 5 :
			if (size <= esds.size - pos) {
				config->data = esds.data + pos;
				config->size = size;
			}
			break;
		}
	}

	return type;
}

/**
 * Check if a sound description contains a MP3 stream.
 */
static adv_bool mp4_is_mp3(struct mp4_box entry)
{
	struct mp4_box config;
	unsigned type = mp4_sound_type(entry, &config);

	return type == MP4_STREAM_MP3 || type == MP4_STREAM_MP3_LOW;
}

#ifdef USE_AAC
/**
 * Check if a sound description contains a supported AAC stream.
 * \param rate_index Where to put the index of the frequency.
 * \param channel Where to put the channels configuration.
 */
static adv_bool mp4_is_aac(struct mp4_box entry, unsigned* rate_index, unsigned* channel)
{
	struct mp4_box config;
	unsigned type = mp4_sound_type(entry, &config);

	return (type == MP4_STREAM_AAC || type == MP4_STREAM_AAC_LC)
		&& adv_aac_config_check(config.data, config.size, rate_index, channel) == 0;
}
#endif

/**
 * Check if a sound description contains a supported stream.
 */
static adv_bool mp4_is_sound(struct mp4_box entry)
{
#ifdef USE_AAC
	unsigned rate_index;
	unsigned channel;

	if (mp4_is_aac(entry, &rate_index, &channel))
		return 1;
#endif

	return mp4_is_mp3(entry);
}

/**
 * Compute the position, the size and the duration of all the samples.
 */
static adv_error mp4_track_map(struct mp4_track* track, struct mp4_box stbl, off_t end)
{
	struct mp4_box stsz;
	struct mp4_box stts;
	struct mp4_box stsc;
	struct mp4_box stco;
	struct mp4_box ctts;
	unsigned stts_count;
	unsigned stsc_count;
	unsigned stco_count;
	unsigned ctts_count;
	unsigned stco_size;
	unsigned fixed_size;
	unsigned chunk;
	unsigned i;
	unsigned j;
	unsigned k;
	int64 time;

	/* if all the samples have the same size, there is no table */
	if (mp4_box_find(stbl, MP4_BOX_STSZ, &stsz) != 0 || stsz.size < 12)
		return -1;
	fixed_size = be_uint32_read(stsz.data + 4);
	track->count = be_uint32_read(stsz.data + 8);
	stsz.data += 12;
	stsz.size -= 12;
	if (track->count == 0)
		return -1;
	if (fixed_size == 0) {
		if (track->count > stsz.size / 4)
			return -1;
	} else {
		if (track->count > end / fixed_size)
			return -1;
	}

	if (mp4_table_find(stbl, MP4_BOX_STTS, 8, 8, &stts, &stts_count) != 0)
		return -1;
	if (mp4_table_find(stbl, MP4_BOX_STSC, 12, 8, &stsc, &stsc_count) != 0)
		return -1;
	stco_size = 4;
	if (mp4_table_find(stbl, MP4_BOX_STCO, 4, 8, &stco, &stco_count) != 0) {
		stco_size = 8;
		if (mp4_table_find(stbl, MP4_BOX_CO64, 8, 8, &stco, &stco_count) != 0)
			return -1;
	}

	track->map = malloc(track->count * sizeof(struct mp4_sample));
	if (!track->map)
		return -1;

	/* only if the frames are stored in a different order than the one used to show them */
	if (mp4_table_find(stbl, MP4_BOX_CTTS, 8, 8, &ctts, &ctts_count) != 0)
		ctts_count = 0;

	/* duration */
	i = 0;
	time = 0;
	for (j = 0; j < stts_count; ++j) {
		unsigned run = be_uint32_read(stts.data + j * 8);
		unsigned tick = be_uint32_read(stts.data + j * 8 + 4);
		while (run > 0 && i < track->count) {
			track->map[i].tick = tick;
			track->map[i].time = time;
			time += tick;
			++i;
			--run;
		}
	}
	if (i != track->count)
		goto err;

	/* delay of the time, it may be negative */
	i = 0;
	for (j = 0; j < ctts_count; ++j) {
		unsigned run = be_uint32_read(ctts.data + j * 8);
		int32 delay = be_uint32_read(ctts.data + j * 8 + 4);
		while (run > 0 && i < track->count) {
			track->map[i].time += delay;
			++i;
			--run;
		}
	}

	/* position and size, each entry is for all the chunks up to the one of the next entry */
	i = 0;
	j = 0;
	for (chunk = 0; chunk < stco_count && i < track->count; ++chunk) {
		uint64 offset;
		unsigned run;

		while (j < stsc_count && be_uint32_read(stsc.data + j * 12) <= chunk + 1)
			++j;
		if (j == 0)
			goto err;
		run = be_uint32_read(stsc.data + (j - 1) * 12 + 4);

		if (stco_size == 4)
			offset = be_uint32_read(stco.data + chunk * 4);
		else
			offset = ((uint64)be_uint32_read(stco.data + chunk * 8) << 32) | be_uint32_read(stco.data + chunk * 8 + 4);

		for (k = 0; k < run && i < track->count; ++k) {
			unsigned size = fixed_size ? fixed_size : be_uint32_read(stsz.data + i * 4);

			/* all the data must be inside the file, this also limits the memory used */
			if (size == 0 || offset > end || size > end - offset)
				goto err;

			track->map[i].offset = offset;
			track->map[i].size = size;
			offset += size;
			++i;
		}
	}
	if (i != track->count)
		goto err;

	return 0;

err:
	free(track->map);
	track->map = 0;
	return -1;
}

/**
 * Read a track.
 * \param type Type of the track. MP4_BOX_AVC1 or MP4_BOX_MP4A.
 * \return == 0 if ok, and the track must be freed.
 */
static adv_error mp4_track_find(struct mp4_track* track, struct mp4_box moov, unsigned type, off_t end)
{
	struct mp4_box trak;
	unsigned t;

	while (mp4_box_next(&moov, &t, &trak) == 0) {
		struct mp4_box mdia;
		struct mp4_box mdhd;
		struct mp4_box stbl;
		struct mp4_box stsd;
		struct mp4_box entry;
		unsigned count;
		unsigned pos;

		if (t != MP4_BOX_TRAK)
			continue;

		if (mp4_box_find(trak, MP4_BOX_MDIA, &mdia) != 0
			|| mp4_box_find(mdia, MP4_BOX_MDHD, &mdhd) != 0
			|| mp4_box_find(mdia, MP4_BOX_MINF, &stbl) != 0
			|| mp4_box_find(stbl, MP4_BOX_STBL, &stbl) != 0
			|| mp4_table_find(stbl, MP4_BOX_STSD, 8, 8, &stsd, &count) != 0)
			continue;

		/* a track with more descriptions changes format in the middle */
		if (count != 1 || mp4_box_find(stsd, type, &entry) != 0)
			continue;

		if (type == MP4_BOX_MP4A && !mp4_is_sound(entry))
			continue;

		/* the version 1 has 64 bit times */
		pos = mdhd.size > 0 && mdhd.data[0] == 1 ? 20 : 12;
		if (mdhd.size < pos + 4)
			continue;
		track->frequency = be_uint32_read(mdhd.data + pos);
		if (track->frequency == 0)
			continue;

		if (mp4_track_map(track, stbl, end) != 0)
			continue;

		track->entry = entry;

		return 0;
	}

	return -1;
}

/**
 * Read a sample, seeking only if required.
 * \param pos Current position in the file.
 */
static adv_error mp4_sample_read(adv_fz* f, off_t* pos, const struct mp4_sample* sample, unsigned char* data, const char** error)
{
	if (*pos != sample->offset && fzseek(f, sample->offset, SEEK_SET) != 0)
		goto err;
	if (fzread(data, sample->size, 1, f) != 1)
		goto err;

	*pos = sample->offset + sample->size;

	return 0;

err:
	error_set_r(error, "Error reading the MP4 file");
	*pos = -1;
	return -1;
}

/***************************************************************************/
/* Conversion */

/**
 * Coefficients for the conversion to RGB, with 16 bits of fraction.
 */
struct mp4_matrix {
	int y_base; /**< Value of the black. */
	int y; /**< Luminance for all the components. */
	int rv; /**< V for the red. */
	int gu; /**< U for the green. */
	int gv; /**< V for the green. */
	int bu; /**< U for the blue. */
};

/* BT.601 and BT.709, each one with limited and full range */
static const struct mp4_matrix MP4_MATRIX[2][2] = {
	{
		{ 16, 76309, 104597, -25675, -53279, 132201 },
		{ 0, 65536, 91881, -22553, -46802, 116130 }
	},
	{
		{ 16, 76309, 117489, -13975, -34925, 138438 },
		{ 0, 65536, 103206, -12276, -30679, 121609 }
	}
};

static inline int mp4_clamp(int v)
{
	v = v < 0 ? 0 : v;
	return v > 255 ? 255 : v;
}

/**
 * Convert a row to RGB in the format of adv_png_color_def(4).
 * It's a simple loop to allow the compiler to vectorize it.
 */
static void mp4_row_convert(uint32* restrict dst, const uint8* restrict y, const uint8* restrict u, const uint8* restrict v, unsigned width, const struct mp4_matrix* m)
{
	const int cy = m->y;
	const int crv = m->rv;
	const int cgu = m->gu;
	const int cgv = m->gv;
	const int cbu = m->bu;
	const int base = 32768 - m->y_base * cy;
	unsigned i;

	for (i = 0; i < width; ++i) {
		int l = y[i] * cy + base;
		int cu = u[i] - 128;
		int cv = v[i] - 128;
		uint32 r = mp4_clamp((l + cv * crv) >> 16);
		uint32 g = mp4_clamp((l + cu * cgu + cv * cgv) >> 16);
		uint32 b = mp4_clamp((l + cu * cbu) >> 16);

#ifdef USE_LSB
		dst[i] = r | (g << 8) | (b << 16);
#else
		dst[i] = (r << 24) | (g << 16) | (b << 8);
#endif
	}
}

/**
 * Convert a decoded picture to RGB in the image buffer.
 */
static adv_error mp4_picture_convert(adv_mp4* mp4, const struct mp4_picture* pic, const char** error)
{
	const struct mp4_matrix* m = &MP4_MATRIX[pic->is_bt709][pic->is_full];
	unsigned width = pic->width;
	unsigned height = pic->height;
	uint8* chroma;
	unsigned x;
	unsigned y;

	if (!mp4->rgb_ptr || mp4->rgb_width != width || mp4->rgb_height != height) {
		free(mp4->rgb_ptr);
		mp4->rgb_ptr = malloc(width * height * sizeof(uint32));
		if (!mp4->rgb_ptr) {
			error_set_r(error, "Low memory");
			return -1;
		}
		mp4->rgb_width = width;
		mp4->rgb_height = height;
	}

	/* two rows for the chroma expanded to the full width */
	chroma = malloc(width * 2);
	if (!chroma) {
		error_set_r(error, "Low memory");
		return -1;
	}

	/* gray value, for the pictures without chroma */
	memset(chroma, 128, width * 2);

	for (y = 0; y < height; ++y) {
		const uint8* row_u = chroma;
		const uint8* row_v = chroma + width;

		if (!pic->is_gray) {
			const uint8* src_u = pic->plane[1] + (y >> pic->shift_y) * pic->stride_uv;
			const uint8* src_v = pic->plane[2] + (y >> pic->shift_y) * pic->stride_uv;

			if (!pic->shift_x) {
				row_u = src_u;
				row_v = src_v;
			} else if ((y & pic->shift_y) == 0) {
				for (x = 0; x < width; ++x) {
					chroma[x] = src_u[x >> 1];
					chroma[width + x] = src_v[x >> 1];
				}
			}
		}

		mp4_row_convert(mp4->rgb_ptr + y * width, pic->plane[0] + y * pic->stride_y, row_u, row_v, width, m);
	}

	free(chroma);

	return 0;
}

/***************************************************************************/
/* H.264 */

static adv_error mp4_h264_init(adv_mp4* mp4, const char** error)
{
	struct mp4_box entry = mp4->video.entry;
	struct mp4_box avcc;

	/* skip the fixed part of the description */
	if (entry.size < 78) {
		error_set_r(error, "Invalid H.264 description");
		return -1;
	}
	entry.data += 78;
	entry.size -= 78;

	if (mp4_box_find(entry, MP4_BOX_AVCC, &avcc) != 0) {
		error_set_r(error, "Missing H.264 configuration");
		return -1;
	}

	mp4->h264 = adv_h264_init_r(avcc.data, avcc.size, error);
	if (!mp4->h264)
		return -1;

	return 0;
}

/**
 * Compute how long a frame is shown.
 * The frames are not stored in the order used to show them, and the one that
 * follows must be searched near.
 */
static unsigned mp4_sample_tick(const struct mp4_track* track, const struct mp4_sample* sample)
{
	unsigned index = sample - track->map;
	unsigned i = index > MP4_REORDER_MAX ? index - MP4_REORDER_MAX : 0;
	unsigned end = track->count - index > MP4_REORDER_MAX ? index + MP4_REORDER_MAX : track->count;
	int64 next = 0;
	adv_bool has_next = 0;

	for (; i < end; ++i) {
		int64 time = track->map[i].time;
		if (time > sample->time && (!has_next || time < next)) {
			next = time;
			has_next = 1;
		}
	}

	/* the last one has its own duration, also used if the times are damaged */
	if (!has_next || next - sample->time > 0x7FFFFFFF)
		return sample->tick;

	return next - sample->time;
}

/**
 * Read the data of the next sample in memory.
 */
static adv_error mp4_h264_sample(adv_mp4* mp4, adv_fz* f, const char** error)
{
	struct mp4_sample* sample = &mp4->video.map[mp4->index];

	++mp4->index;

	if (sample->size > mp4->sample_max) {
		free(mp4->sample_ptr);
		mp4->sample_max = 0;
		mp4->sample_ptr = malloc((size_t)sample->size + ADV_H264_PADDING);
		if (!mp4->sample_ptr) {
			error_set_r(error, "Low memory");
			return -1;
		}
		mp4->sample_max = sample->size;
	}

	if (mp4_sample_read(f, &mp4->pos, sample, mp4->sample_ptr, error) != 0)
		return -1;
	memset(mp4->sample_ptr + sample->size, 0, ADV_H264_PADDING);

	mp4->sample = sample;
	mp4->data = mp4->sample_ptr;
	mp4->size = sample->size;

	return 0;
}

/**
 * Decode the next H.264 frame in the image buffer.
 */
static adv_error mp4_h264_read(adv_mp4* mp4, unsigned* tick, adv_fz* f, const char** error)
{
	while (1) {
		adv_h264_picture src;
		struct mp4_picture pic;
		int r;

		r = adv_h264_read_r(mp4->h264, &mp4->data, &mp4->size, mp4->sample, &src, error);
		if (r < 0)
			return -1;

		if (r > 0) {
			/* it needs more data */
			if (mp4->index < mp4->video.count) {
				if (mp4_h264_sample(mp4, f, error) != 0)
					return -1;
			} else if (!mp4->flush) {
				/* get also the frames still waiting to be reordered */
				adv_h264_flush(mp4->h264);
				mp4->flush = 1;
			} else {
				return 1;
			}
			continue;
		}

		/* 0 is the RGB format */
		if (src.matrix == 0) {
			error_unsupported_set_r(error, "Unsupported H.264 RGB format");
			return -1;
		}

		pic.plane[0] = src.plane[0];
		pic.plane[1] = src.plane[1];
		pic.plane[2] = src.plane[2];
		pic.stride_y = src.stride_y;
		pic.stride_uv = src.stride_uv;
		pic.width = src.width;
		pic.height = src.height;
		pic.shift_x = src.shift_uv;
		pic.shift_y = src.shift_uv;
		pic.is_gray = 0;
		/* the clips without a specified matrix are assumed BT.601 */
		pic.is_bt709 = src.matrix == 1;
		pic.is_full = src.is_full;

		*tick = mp4_sample_tick(&mp4->video, src.ref);

		return mp4_picture_convert(mp4, &pic, error);
	}
}

/***************************************************************************/
/* Public */

static adv_error mp4_read(
	adv_mp4* mp4,
	unsigned* pix_width, unsigned* pix_height, unsigned* pix_pixel,
	unsigned char** dat_ptr, unsigned* dat_size,
	unsigned char** pix_ptr, unsigned* pix_scanline,
	unsigned* tick,
	adv_fz* f,
	adv_bool own,
	const char** error)
{
	adv_error r;

	r = mp4_h264_read(mp4, tick, f, error);
	if (r != 0)
		return r;

	*pix_width = mp4->rgb_width;
	*pix_height = mp4->rgb_height;
	*pix_pixel = 4;
	*pix_ptr = (unsigned char*)mp4->rgb_ptr;
	*pix_scanline = mp4->rgb_width * 4;

	if (own) {
		*dat_ptr = *pix_ptr;
		*dat_size = mp4->rgb_width * mp4->rgb_height * 4;
		mp4->rgb_ptr = 0;
	} else {
		*dat_ptr = 0;
		*dat_size = 0;
	}

	return 0;
}

/**
 * Read a MP4 frame.
 * This function returns always a null dat_ptr pointer because the
 * referenced image is stored in the MP4 context, and it's valid only until
 * the next call.
 * The image is always RGB, in the format of adv_png_color_def().
 * \param mp4 MP4 context previously returned by adv_mp4_init().
 * \param pix_width Where to put the image width.
 * \param pix_height Where to put the image height.
 * \param pix_pixel Where to put the image bytes per pixel.
 * \param dat_ptr Where to put the allocated data pointer.
 * \param dat_size Where to put the allocated data size.
 * \param pix_ptr Where to put pointer at the start of the image data.
 * \param pix_scanline Where to put the length of a scanline in bytes.
 * \param tick Where to put the number of tick of the frame. The effective time can be computed dividing by adv_mp4_frequency_get().
 * \param f File to read. It must be the same of adv_mp4_init().
 * \param error Where to put the error description. If 0 the error is reported with error_set().
 * \return
 *   - == 0 ok
 *   - == 1 end of the MP4 stream
 *   - < 0 error
 */
adv_error adv_mp4_read_r(
	adv_mp4* mp4,
	unsigned* pix_width, unsigned* pix_height, unsigned* pix_pixel,
	unsigned char** dat_ptr, unsigned* dat_size,
	unsigned char** pix_ptr, unsigned* pix_scanline,
	unsigned* tick,
	adv_fz* f,
	const char** error)
{
	return mp4_read(mp4, pix_width, pix_height, pix_pixel, dat_ptr, dat_size, pix_ptr, pix_scanline, tick, f, 0, error);
}

/**
 * Like adv_mp4_read_r(), reporting the errors with error_set().
 */
adv_error adv_mp4_read(
	adv_mp4* mp4,
	unsigned* pix_width, unsigned* pix_height, unsigned* pix_pixel,
	unsigned char** dat_ptr, unsigned* dat_size,
	unsigned char** pix_ptr, unsigned* pix_scanline,
	unsigned* tick,
	adv_fz* f)
{
	return adv_mp4_read_r(mp4, pix_width, pix_height, pix_pixel, dat_ptr, dat_size, pix_ptr, pix_scanline, tick, f, 0);
}

/**
 * Read a MP4 frame and implicitely call adv_mp4_done().
 * This function returns always a not null dat_ptr pointer.
 * The MP4 context is always destroyed. Also if an error
 * is returned.
 */
adv_error adv_mp4_read_done(
	adv_mp4* mp4,
	unsigned* pix_width, unsigned* pix_height, unsigned* pix_pixel,
	unsigned char** dat_ptr, unsigned* dat_size,
	unsigned char** pix_ptr, unsigned* pix_scanline,
	unsigned* tick,
	adv_fz* f)
{
	adv_error r;

	r = mp4_read(mp4, pix_width, pix_height, pix_pixel, dat_ptr, dat_size, pix_ptr, pix_scanline, tick, f, 1, 0);

	adv_mp4_done(mp4);

	return r;
}

/**
 * Initialize a MP4 reading stream.
 * Only the files with an H.264 video track at 8 bit are supported.
 * \param f File to read.
 * \param error Where to put the error description. If 0 the error is reported with error_set().
 * \return Return the MP4 context. It must be destroied calling adv_mp4_done(). On error return 0.
 */
adv_mp4* adv_mp4_init_r(adv_fz* f, const char** error)
{
	adv_mp4* mp4;
	struct mp4_box moov;
	unsigned char* data;
	adv_error r;

	mp4 = malloc(sizeof(adv_mp4));
	if (!mp4) {
		error_set_r(error, "Low memory");
		goto err;
	}

	memset(mp4, 0, sizeof(adv_mp4));
	mp4->pos = -1;

	if (mp4_moov_read(f, &moov, &data, error) != 0)
		goto err_mp4;

	if (mp4_track_find(&mp4->video, moov, MP4_BOX_AVC1, fzsize(f)) != 0) {
		error_unsupported_set_r(error, "Missing, invalid or unsupported video track in the MP4 file");
		free(data);
		goto err_mp4;
	}

	r = mp4_h264_init(mp4, error);

	free(data);

	if (r != 0)
		goto err_video;

	return mp4;

err_video:
	free(mp4->video.map);
err_mp4:
	free(mp4);
err:
	return 0;
}

/**
 * Like adv_mp4_init_r(), reporting the errors with error_set().
 */
adv_mp4* adv_mp4_init(adv_fz* f)
{
	return adv_mp4_init_r(f, 0);
}

/**
 * Destory a MP4 context.
 * \param mp4 MP4 context previously returned by adv_mp4_init().
 */
void adv_mp4_done(adv_mp4* mp4)
{
	adv_h264_done(mp4->h264);
	free(mp4->sample_ptr);
	free(mp4->video.map);
	free(mp4->rgb_ptr);
	free(mp4);
}

/**
 * Get the base frequency of the MP4 video.
 * This value can be used to convert the number of tick per frame in a time.
 * \param mp4 MP4 context.
 * \return Frequency in Hz.
 */
unsigned adv_mp4_frequency_get(adv_mp4* mp4)
{
	return mp4->video.frequency;
}

/**
 * Open the sound track of a MP4 file.
 * The sound is available only if the video track is also supported.
 * \param f File to read. It can be closed after this call.
 * \param is_aac Set to 1 if the sound is AAC in the ADTS format, and to 0 if it's MP3.
 * \return Sound file in memory. It must be closed with fzclose(). On error, or without a supported track, return 0.
 */
adv_fz* adv_mp4_sound_open(adv_fz* f, adv_bool* is_aac)
{
	struct mp4_box moov;
	struct mp4_track video;
	struct mp4_track sound;
	unsigned char* index;
	unsigned char* data;
	adv_fz* r = 0;
	off_t end = fzsize(f);
	off_t pos = -1;
	uint64 size = 0;
	unsigned head = 0;
	unsigned i;
#ifdef USE_AAC
	unsigned rate_index;
	unsigned channel;
#endif

	*is_aac = 0;

	if (mp4_moov_read(f, &moov, &index, 0) != 0)
		return 0;

	if (mp4_track_find(&video, moov, MP4_BOX_AVC1, end) != 0)
		goto err_index;
	if (mp4_track_find(&sound, moov, MP4_BOX_MP4A, end) != 0)
		goto err_video;

#ifdef USE_AAC
	/* the AAC frames need a header, because they don't contain their size and format */
	if (mp4_is_aac(sound.entry, &rate_index, &channel)) {
		*is_aac = 1;
		head = ADV_AAC_HEADER_SIZE;
	}
#endif

	/* it can be bigger than the file only if damaged, with the samples overlapped */
	for (i = 0; i < sound.count; ++i)
		size += sound.map[i].size;
	if (size > end)
		goto err_sound;

	data = malloc(size + (uint64)head * sound.count);
	if (!data)
		goto err_sound;

	size = 0;
	for (i = 0; i < sound.count; ++i) {
#ifdef USE_AAC
		if (*is_aac) {
			if (sound.map[i].size + head > ADV_AAC_FRAME_MAX)
				goto err_data;
			adv_aac_header_set(data + size, rate_index, channel, sound.map[i].size + head);
			size += head;
		}
#endif
		if (mp4_sample_read(f, &pos, &sound.map[i], data + size, 0) != 0)
			goto err_data;
		size += sound.map[i].size;
	}

	r = fzopenmemoryown(data, size);
	if (!r)
		goto err_data;

	goto err_sound;

err_data:
	free(data);
err_sound:
	free(sound.map);
err_video:
	free(video.map);
err_index:
	free(index);
	return r;
}

