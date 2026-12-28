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

#include "aac.h"
#include "log.h"

#include <faad3.h>

/** \name AAC_TYPE Types of the streams. */
/*@{*/
#define AAC_TYPE_LC 2 /**< Low complexity. */
#define AAC_TYPE_SBR 5 /**< With the high frequencies replicated. Named also HE-AAC. */
#define AAC_TYPE_PS 29 /**< Also with the parametric stereo. Named also HE-AACv2. */
/*@}*/

struct adv_aac_struct {
	faad_decoder* faad; /**< Decoder. */
};

/**
 * Initialize an AAC decoder.
 * It decodes the frames in the ADTS format, always at 16 bits, converting the
 * ones with more than two channels to stereo.
 * \return Return the AAC context. It must be destroied calling adv_aac_done(). On error return 0.
 */
adv_aac* adv_aac_init(void)
{
	adv_aac* aac;
	faad_config config;
	faad_stream_info info;

	aac = malloc(sizeof(adv_aac));
	if (!aac)
		goto err;

	if (faad_config_init(&config, sizeof(config)) != FAAD_OK)
		goto err_aac;

	config.stream_format = FAAD_STREAM_ADTS;
	config.output_format = FAAD_OUTPUT_16BIT;
	config.downmix_mode = FAAD_DOWNMIX_STEREO;

	if (faad_decoder_open(&config, 0, 0, &aac->faad) != FAAD_OK) {
		log_std(("ERROR:aac: error initializing the decoder\n"));
		goto err_aac;
	}

	/* the buffers of the caller have a fixed size */
	info.struct_size = sizeof(info);
	if (faad_decoder_get_info(aac->faad, &info) != FAAD_OK
		|| info.max_output_bytes > ADV_AAC_SAMPLE_MAX * ADV_AAC_CHANNEL_MAX * sizeof(short)) {
		log_std(("ERROR:aac: unexpected size of the frames\n"));
		goto err_faad;
	}

	return aac;

err_faad:
	faad_decoder_close(&aac->faad);
err_aac:
	free(aac);
err:
	return 0;
}

/**
 * Destroy an AAC context.
 */
void adv_aac_done(adv_aac* aac)
{
	faad_decoder_close(&aac->faad);
	free(aac);
}

/**
 * Decode a frame.
 * \param aac AAC context.
 * \param data Frame, with the header.
 * \param size Size of the frame, as returned by adv_aac_header_size_get().
 * \param sample Where to put the interleaved samples. It must have space for ADV_AAC_SAMPLE_MAX * ADV_AAC_CHANNEL_MAX values.
 * \param count Where to put the number of samples for each channel.
 * \param channel Where to put the number of channels. 1 or 2.
 * \param rate Where to put the frequency. It may be the double of the one in the header.
 * \return
 *   - == 0 ok
 *   - < 0 error, but it's possible to continue with the next frame
 */
adv_error adv_aac_read(adv_aac* aac, const unsigned char* data, unsigned size, short* sample, unsigned* count, unsigned* channel, unsigned* rate)
{
	faad_stream_info info;
	uint32_t used;
	uint32_t written;

	if (faad_decode_frame(aac->faad, data, size, &used, sample, ADV_AAC_SAMPLE_MAX * ADV_AAC_CHANNEL_MAX * sizeof(short), &written, 0) != FAAD_OK)
		return -1;

	info.struct_size = sizeof(info);
	if (faad_decoder_get_info(aac->faad, &info) != FAAD_OK)
		return -1;

	/* without a downmix rule the decoder may keep the original channels */
	if (info.channels == 0 || info.channels > ADV_AAC_CHANNEL_MAX || info.sample_rate == 0)
		return -1;

	*count = written / (info.channels * sizeof(short));
	*channel = info.channels;
	*rate = info.sample_rate;

	return 0;
}

/**
 * Check if a stream described by a MPEG-4 configuration can be played.
 * \param config_ptr Configuration, named AudioSpecificConfig in the standard.
 * \param config_size Size of the configuration.
 * \param rate_index Where to put the index of the frequency.
 * \param channel Where to put the channels configuration.
 * \return == 0 if supported
 */
adv_error adv_aac_config_check(const unsigned char* config_ptr, unsigned config_size, unsigned* rate_index, unsigned* channel)
{
	uint32 bits = 0;
	unsigned type;
	unsigned i;

	if (config_size < 2)
		return -1;

	for (i = 0; i < 4; ++i)
		bits = bits << 8 | (i < config_size ? config_ptr[i] : 0);

	type = bits >> 27;
	bits <<= 5;
	*rate_index = bits >> 28;
	bits <<= 4;
	*channel = bits >> 28;
	bits <<= 4;

	/* the type and the frequency of the extension are before the base type */
	if (type == AAC_TYPE_SBR || type == AAC_TYPE_PS) {
		if (bits >> 28 == 15)
			return -1;
		bits <<= 4;
		type = bits >> 27;
		bits <<= 5;
	}

	if (type != AAC_TYPE_LC)
		return -1;

	/* the header of the frames has only the predefined frequencies and channels */
	if (*rate_index > 12 || *channel == 0 || *channel > 7)
		return -1;

	/* frames of 960 samples, used only in the radio transmissions */
	if (bits >> 31 != 0)
		return -1;

	return 0;
}

/**
 * Set the header of a frame.
 * \param header Where to put the header of size ADV_AAC_HEADER_SIZE.
 * \param rate_index Index of the frequency.
 * \param channel Channels configuration.
 * \param size Size of the frame, with the header. Up to ADV_AAC_FRAME_MAX.
 */
void adv_aac_header_set(unsigned char* header, unsigned rate_index, unsigned channel, unsigned size)
{
	/* ADTS format, low complexity, without checksum */
	header[0] = 0xFF;
	header[1] = 0xF1;
	header[2] = (AAC_TYPE_LC - 1) << 6 | rate_index << 2 | channel >> 2;
	header[3] = (channel & 3) << 6 | size >> 11;
	header[4] = size >> 3;
	header[5] = (size & 7) << 5 | 0x1F;
	header[6] = 0xFC;
}

/**
 * Get the size of a frame from its header.
 * \param header Header of size ADV_AAC_HEADER_SIZE.
 * \return Size with the header, or 0 if it's not valid.
 */
unsigned adv_aac_header_size_get(const unsigned char* header)
{
	unsigned size;

	if (header[0] != 0xFF || (header[1] & 0xF6) != 0xF0)
		return 0;

	size = (header[3] & 3) << 11 | header[4] << 3 | header[5] >> 5;
	if (size <= ADV_AAC_HEADER_SIZE)
		return 0;

	return size;
}

