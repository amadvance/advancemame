// license:BSD-3-Clause
// copyright-holders:David Haywood, Ville Linde
#ifndef _K001005_H
#define _K001005_H

#include "driver.h"

#define K001006_MAX_CHIPS 2

/* K001006 texel unit */
int k001006_start(void);
READ32_HANDLER(k001006_0_r);
WRITE32_HANDLER(k001006_0_w);
READ32_HANDLER(k001006_1_r);
WRITE32_HANDLER(k001006_1_w);

/* K001005 polygon renderer, dsp_cpunum is the SHARC driving the FIFO */
int k001005_start(int dsp_cpunum, int width, int height);
READ32_HANDLER(k001005_r);
WRITE32_HANDLER(k001005_w);

/*
 * Draw the frame in the async thread, for the VIDEO_UPDATE of a screen with the
 * size of the 3D image and VIDEO_UPDATE_AT_FRAME_END_ONLY. The overlay, if not
 * 0, is called in the async thread at the end.
 */

/* 3D image between the two layers of the K001604 chip 0 */
void k001005_frame_k001604(mame_bitmap* bitmap, const rectangle* cliprect, int enable_3d, void (*overlay)(mame_bitmap*));
/* 3D image between what is already in the screen and the front bitmap */
void k001005_frame_front(mame_bitmap* bitmap, const rectangle* cliprect, int enable_3d, void (*overlay)(mame_bitmap*));
/* clear the front bitmap and return it, to draw what is over the 3D image */
mame_bitmap* k001005_get_front_bitmap(const rectangle* cliprect);

#endif

