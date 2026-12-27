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

/** \file
 * H.264 video decoder.
 * It hides the library used, to allow to replace it.
 */

#ifndef __H264_H
#define __H264_H

#include "extra.h"

/* *INDENT-OFF* */
#ifdef __cplusplus
extern "C" {
#endif
/* *INDENT-ON* */

/**
 * Bytes that must be available after the data to decode.
 */
#define ADV_H264_PADDING 16

/**
 * H.264 context.
 */
typedef struct adv_h264_struct adv_h264;

/**
 * H.264 decoded picture.
 */
typedef struct adv_h264_picture_struct {
	const uint8* plane[3]; /**< Y, U and V planes at 8 bits. */
	unsigned stride_y; /**< Size of the rows of the Y plane. */
	unsigned stride_uv; /**< Size of the rows of the U and V planes. */
	unsigned width; /**< Width in pixels. */
	unsigned height; /**< Height in pixels. */
	unsigned shift_uv; /**< 1 for 4:2:0, with the U and V planes of half size, 0 for 4:4:4. */
	unsigned matrix; /**< Matrix of the colors, with the values of the H.264 standard. 0 for RGB, 1 for BT.709, 2 if not specified. */
	adv_bool is_full; /**< If it uses the full range of the values. */
	void* ref; /**< Reference specified with the data of the picture. */
} adv_h264_picture;

/** \addtogroup VideoFile */
/*@{*/

adv_h264* adv_h264_init_r(const unsigned char* config_ptr, unsigned config_size, const char** error);
void adv_h264_done(adv_h264* h264);
adv_error adv_h264_read_r(
	adv_h264* h264,
	const unsigned char** data_ptr, unsigned* data_size,
	void* ref,
	adv_h264_picture* pic,
	const char** error
);
void adv_h264_flush(adv_h264* h264);

/*@}*/

/* *INDENT-OFF* */
#ifdef __cplusplus
}
#endif
/* *INDENT-ON* */

#endif

