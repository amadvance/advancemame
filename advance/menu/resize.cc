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


#include "portable.h"

#include "resize.h"
#include "mconfig.h"

// -------------------------------------------------------------------------
// Resize

static void resize_blit(adv_bitmap* dst, const unsigned char* ptr, int dx, int dy, int dw, int dp, unsigned bytes_per_pixel, const adv_color_rgb* rgb_map, unsigned rgb_max, const resize_format& format, unsigned combine, struct video_heap_struct* heap)
{
	struct video_pipeline_struct pipeline;
	uint32 palette32[256];
	uint16 palette16[256];
	uint8 palette8[256];

	video_pipeline_init_memory(&pipeline, heap, dst->ptr, dst->bytes_per_scanline, format.def);

	if (bytes_per_pixel == 1) {
		for (unsigned i = 0; i < rgb_max; ++i) {
			adv_pixel p = pixel_make_from_def(rgb_map[i].red, rgb_map[i].green, rgb_map[i].blue, format.def);
			palette32[i] = p;
			palette16[i] = p;
			palette8[i] = p;
		}
		video_pipeline_palette8(&pipeline, dst->size_x, dst->size_y, dx, dy, dw, dp, palette8, palette16, palette32, combine);
	} else {
		video_pipeline_direct(&pipeline, dst->size_x, dst->size_y, dx, dy, dw, dp, adv_png_color_def(bytes_per_pixel), combine);
	}

	video_pipeline_blit(&pipeline, 0, 0, ptr);

	video_pipeline_done(&pipeline);
}

// Allocate the bitmap where to resize the images
adv_bitmap* resize_alloc(const resize_format& format)
{
	return adv_bitmap_alloc(format.dx, format.dy, color_def_bytes_per_pixel_get(format.def));
}

// Resize an image to the size, the orientation and the color of the format.
// It's called also from the threads, with a private heap for each one. The
// main thread uses the shared one, with heap at 0.
void resize_run(adv_bitmap* dst, const adv_bitmap* src, const adv_color_rgb* rgb_map, unsigned rgb_max, const resize_format& format, struct video_heap_struct* heap)
{
	// source range and steps
	const unsigned char* ptr = src->ptr;
	int dw = src->bytes_per_scanline;
	int dp = src->bytes_per_pixel;
	int dx = src->size_x;
	int dy = src->size_y;
	int dst_dx = format.dx;
	int dst_dy = format.dy;

	// set the correct orientation
	if (format.orientation & ADV_ORIENTATION_FLIP_XY) {
		int t;
		t = dp;
		dp = dw;
		dw = t;
		t = dx;
		dx = dy;
		dy = t;
	}
	if (format.orientation & ADV_ORIENTATION_FLIP_X) {
		ptr = ptr + (dx - 1) * dp;
		dp = -dp;
	}
	if (format.orientation & ADV_ORIENTATION_FLIP_Y) {
		ptr = ptr + (dy - 1) * dw;
		dw = -dw;
	}

	if (format.effect != COMBINE_NONE && dst_dx >= 2 * dx && dst_dy >= 2 * dy) {
		int factor;
		if (dst_dx >= 4 * dx && dst_dy >= 4 * dy)
			factor = 4;
		else if (dst_dx >= 3 * dx && dst_dy >= 3 * dy)
			factor = 3;
		else
			factor = 2;

		unsigned combine;
		switch (format.effect) {
		case COMBINE_SCALEX: combine = VIDEO_COMBINE_Y_SCALEX; break;
		case COMBINE_SCALEK: combine = VIDEO_COMBINE_Y_SCALEK; break;
		case COMBINE_XBR: combine = VIDEO_COMBINE_Y_XBR; break;
		case COMBINE_XBRZ: combine = VIDEO_COMBINE_Y_XBRZ; break;
		default: combine = VIDEO_COMBINE_Y_NONE; break;
		}

		// blit the bitmap on a scaled one with effect
		adv_bitmap* scaled = adv_bitmap_alloc(factor * dx, factor * dy, color_def_bytes_per_pixel_get(format.def));

		resize_blit(scaled, ptr, dx, dy, dw, dp, src->bytes_per_pixel, rgb_map, rgb_max, format, combine, heap);

		// now blit the scaled bitmap. It's never a palette, also if it has a single byte
		struct video_pipeline_struct pipeline;

		video_pipeline_init_memory(&pipeline, heap, dst->ptr, dst->bytes_per_scanline, format.def);
		video_pipeline_direct(&pipeline, dst_dx, dst_dy, scaled->size_x, scaled->size_y, scaled->bytes_per_scanline, scaled->bytes_per_pixel, format.def, VIDEO_COMBINE_Y_NONE);
		video_pipeline_blit(&pipeline, 0, 0, scaled->ptr);
		video_pipeline_done(&pipeline);

		adv_bitmap_free(scaled);
	} else {
		unsigned combine = VIDEO_COMBINE_Y_NONE;
		if (dst_dx < dx)
			combine |= VIDEO_COMBINE_X_MEAN;
		if (dst_dy < dy)
			combine |= VIDEO_COMBINE_Y_MEAN;

		resize_blit(dst, ptr, dx, dy, dw, dp, src->bytes_per_pixel, rgb_map, rgb_max, format, combine, heap);
	}
}

