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
 */

#ifndef __RESIZE_H
#define __RESIZE_H

#include "advance.h"

/**
 * Format of the images shown in a cell.
 * With it the images are resized without using any global state.
 */
struct resize_format {
	unsigned dx; ///< Size in the screen, already rotated.
	unsigned dy;
	unsigned orientation; ///< Orientation of the screen.
	adv_color_def def; ///< Color definition of the screen.
	int effect; ///< Effect used if the image is at least doubled. One of COMBINE_*.

	bool operator==(const resize_format& A) const
	{
		return dx == A.dx && dy == A.dy && orientation == A.orientation && def == A.def && effect == A.effect;
	}
};

adv_bitmap* resize_alloc(const resize_format& format);
void resize_run(adv_bitmap* dst, const adv_bitmap* src, const adv_color_rgb* rgb_map, unsigned rgb_max, const resize_format& format, struct video_heap_struct* heap);

#endif

