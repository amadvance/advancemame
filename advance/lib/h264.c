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

#include "h264.h"
#include "endianrw.h"
#include "error.h"

#include <edge264.h>

/** \name H264_NAL Types of the data blocks. */
/*@{*/
#define H264_NAL_DELIMITER 9
#define H264_NAL_FILLER 12
/*@}*/

#define H264_LEVEL_MAX 52 /**< Max level supported, to limit the memory used. It's enough for 4096x2304. */

struct adv_h264_struct {
	Edge264Decoder* edge264; /**< Decoder. */
	unsigned length; /**< Number of bytes used for the size of the blocks. */
};

/**
 * Extract the next decoded picture.
 * \return == 0 if ok, == 1 if there isn't one.
 */
static adv_error h264_picture_get(adv_h264* h264, adv_h264_picture* pic)
{
	Edge264Frame frame;

	if (edge264_get_frame(h264->edge264, &frame) != 0)
		return 1;

	pic->plane[0] = frame.samples[0];
	pic->plane[1] = frame.samples[1];
	pic->plane[2] = frame.samples[2];
	pic->stride_y = frame.fmt.stride_luma;
	pic->stride_uv = frame.fmt.stride_chroma;
	pic->width = frame.fmt.width;
	pic->height = frame.fmt.height;
	pic->shift_uv = frame.fmt.chroma_format_idc == 1;
	pic->matrix = frame.fmt.matrix_coefficients;
	pic->is_full = frame.fmt.full_range;
	pic->ref = frame.frame_ref;

	return 0;
}

/**
 * Report an error of the decoder.
 */
static void h264_error_set(const char** error, int r)
{
	switch (r) {
	case EDGE264_NOTSUP :
		/* like the lossless, the interlaced, and the ones with more than 8 bits */
		error_unsupported_set_r(error, "Unsupported H.264 format");
		break;
	case EDGE264_NOMEM :
		error_set_r(error, "Low memory");
		break;
	default :
		error_set_r(error, "Error decoding the H.264 video");
		break;
	}
}

/**
 * Decode the parameters stored in the configuration.
 * \param map Where to read. It's updated to skip the parameters read.
 * \param end End of the configuration.
 * \param count Number of parameters.
 */
static adv_error h264_config_read(adv_h264* h264, const unsigned char** map, const unsigned char* end, unsigned count, const char** error)
{
	while (count > 0) {
		unsigned char* data;
		unsigned size;
		int r;

		if (end - *map < 2)
			goto err;
		size = be_uint16_read(*map);
		*map += 2;
		if (size == 0 || size > end - *map)
			goto err;

		/* copy to have the padding after the end */
		data = calloc(1, size + ADV_H264_PADDING);
		if (!data) {
			error_set_r(error, "Low memory");
			return -1;
		}
		memcpy(data, *map, size);
		r = edge264_decode_nal(h264->edge264, data, size, 0, 0);
		free(data);
		if (r != 0) {
			h264_error_set(error, r);
			return -1;
		}

		*map += size;
		--count;
	}

	return 0;

err:
	error_set_r(error, "Invalid H.264 configuration");
	return -1;
}

/**
 * Initialize a H.264 decoder.
 * Only the progressive videos in 4:2:0 and 4:4:4 at 8 bits are supported.
 * It can be used from any thread, but only from one at time.
 * \param config_ptr Configuration in the format of the avcC box of the MP4 files.
 * \param config_size Size of the configuration.
 * \param error Where to put the error description. If 0 the error is reported with error_set().
 * \return Return the H.264 context. It must be destroied calling adv_h264_done(). On error return 0.
 */
adv_h264* adv_h264_init_r(const unsigned char* config_ptr, unsigned config_size, const char** error)
{
	adv_h264* h264;
	Edge264Settings settings;
	const unsigned char* map = config_ptr;
	const unsigned char* end = config_ptr + config_size;
	unsigned count;

	if (config_size < 7 || config_ptr[0] != 1) {
		error_set_r(error, "Invalid H.264 configuration");
		goto err;
	}

	h264 = malloc(sizeof(adv_h264));
	if (!h264) {
		error_set_r(error, "Low memory");
		goto err;
	}

	h264->length = (config_ptr[4] & 3) + 1;

	/*
	 * The threads are not used, because the menu shows a lot of clips together,
	 * and more threads for each one would only compete for the same cores.
	 */
	memset(&settings, 0, sizeof(settings));
	settings.n_threads = 1;
	settings.max_level = H264_LEVEL_MAX;

	if (edge264_open(&h264->edge264, &settings) != 0) {
		error_set_r(error, "Error initializing the H.264 decoder");
		goto err_h264;
	}

	/* sequence parameters */
	count = config_ptr[5] & 0x1F;
	map += 6;
	if (h264_config_read(h264, &map, end, count, error) != 0)
		goto err_edge264;

	/* picture parameters */
	if (map == end) {
		error_set_r(error, "Invalid H.264 configuration");
		goto err_edge264;
	}
	count = *map;
	++map;
	if (h264_config_read(h264, &map, end, count, error) != 0)
		goto err_edge264;

	return h264;

err_edge264:
	edge264_close(&h264->edge264);
err_h264:
	free(h264);
err:
	return 0;
}

/**
 * Destroy a H.264 context.
 */
void adv_h264_done(adv_h264* h264)
{
	edge264_close(&h264->edge264);
	free(h264);
}

/**
 * Read the next picture, in the order used to show them.
 * \param h264 H.264 context.
 * \param data_ptr Data of a whole picture, in the format of the MP4 files. It's updated to skip the data used.
 * The decoder may read up to ADV_H264_PADDING bytes after the end.
 * \param data_size Size of the data. It's updated like the pointer.
 * \param ref Reference returned with the picture, when it's shown.
 * \param pic Where to put the picture. It's valid only until the next call.
 * \param error Where to put the error description. If 0 the error is reported with error_set().
 * \return
 *   - == 0 ok
 *   - == 1 all the data was used, and more is needed
 *   - < 0 error
 */
adv_error adv_h264_read_r(
	adv_h264* h264,
	const unsigned char** data_ptr, unsigned* data_size,
	void* ref,
	adv_h264_picture* pic,
	const char** error)
{
	/* pictures of the previous data */
	if (h264_picture_get(h264, pic) == 0)
		return 0;

	while (*data_size != 0) {
		const unsigned char* data = *data_ptr;
		unsigned size = 0;
		unsigned type;
		unsigned i;

		if (*data_size < h264->length)
			goto err;
		for (i = 0; i < h264->length; ++i)
			size = size << 8 | data[i];
		data += h264->length;
		if (size > *data_size - h264->length)
			goto err;

		/*
		 * Ignore the delimiters, as the data contains only one picture, and the
		 * extensions, like the alpha channel and the stereoscopic view.
		 */
		type = size != 0 ? data[0] & 0x1F : 0;
		if (type != 0 && type != H264_NAL_DELIMITER && type < H264_NAL_FILLER) {
			int r = edge264_decode_nal(h264->edge264, data, size, 0, ref);

			/* get a picture to make space, and later retry with the same data */
			if ((r == EDGE264_FULL || r == EDGE264_DRAINFORMAT) && h264_picture_get(h264, pic) == 0)
				return 0;

			if (r != 0) {
				h264_error_set(error, r);
				return -1;
			}
		}

		*data_ptr = data + size;
		*data_size -= h264->length + size;

		/* complete the picture without waiting for the next one */
		if (*data_size == 0)
			edge264_end_access_unit(h264->edge264);

		if (h264_picture_get(h264, pic) == 0)
			return 0;
	}

	return 1;

err:
	error_set_r(error, "Invalid H.264 data");
	return -1;
}

/**
 * Signal the end of the data.
 * The next calls of adv_h264_read_r() return the pictures that were waiting to
 * be reordered.
 */
void adv_h264_flush(adv_h264* h264)
{
	edge264_end_stream(h264->edge264);
}

