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
 * AAC audio decoder.
 * It hides the library used, to allow to replace it.
 */

#ifndef __AAC_H
#define __AAC_H

#include "extra.h"

/* *INDENT-OFF* */
#ifdef __cplusplus
extern "C" {
#endif
/* *INDENT-ON* */

#define ADV_AAC_HEADER_SIZE 7 /**< Size of the header of a frame. */
#define ADV_AAC_FRAME_MAX 8191 /**< Max size of a frame, with the header. */
#define ADV_AAC_SAMPLE_MAX 2048 /**< Max number of samples of a frame for each channel. */
#define ADV_AAC_CHANNEL_MAX 2 /**< Max number of channels. */

/**
 * AAC context.
 */
typedef struct adv_aac_struct adv_aac;

/** \addtogroup Mixer */
/*@{*/

adv_aac* adv_aac_init(void);
void adv_aac_done(adv_aac* aac);
adv_error adv_aac_read(adv_aac* aac, const unsigned char* data, unsigned size, short* sample, unsigned* count, unsigned* channel, unsigned* rate);
adv_error adv_aac_config_check(const unsigned char* config_ptr, unsigned config_size, unsigned* rate_index, unsigned* channel);
void adv_aac_header_set(unsigned char* header, unsigned rate_index, unsigned channel, unsigned size);
unsigned adv_aac_header_size_get(const unsigned char* header);

/*@}*/

/* *INDENT-OFF* */
#ifdef __cplusplus
}
#endif
/* *INDENT-ON* */

#endif

