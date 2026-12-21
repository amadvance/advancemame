/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2026 Andrea Mazzoleni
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

/**
 * \file
 * Video driver "drm".
 */

#ifndef __VDRM_H
#define __VDRM_H

#include "videodrv.h"

/* *INDENT-OFF* */
#ifdef __cplusplus
extern "C" {
#endif
/* *INDENT-ON* */

typedef struct drm_video_mode_struct {
	unsigned index; /**< Mode index. */
	adv_crtc crtc; /**< CRTC values. */
} drm_video_mode;

/**
 * Video driver "drm".
 * \ingroup Video
 */
extern adv_video_driver video_drm_driver;

/**
 * Get the real DPI pixel clock of the current video mode.
 * The clock is read from debugfs when the mode is set. It's available only
 * with the Raspberry Pi clock driver, and readable only by root or by the
 * sudo group.
 * \param requested Pixel clock requested in Hz.
 * \param rate Pixel clock set by the kernel in Hz.
 * \param divider Divider of the clock source.
 * \param fractional If the divider is fractional, and the pixels have uneven widths.
 * \return 0 on success, -1 if the display isn't DPI or the information isn't available.
 */
adv_error drm_dpi_clock_get(unsigned* requested, unsigned* rate, double* divider, adv_bool* fractional);

/* *INDENT-OFF* */
#ifdef __cplusplus
}
#endif
/* *INDENT-ON* */

#endif

