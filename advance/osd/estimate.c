/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2001, 2002, 2003 Andrea Mazzoleni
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

#include "emu.h"

static inline double estimate_merge(double estimator, double v)
{
	return 0.95 * estimator + 0.05 * v;
}

void advance_estimate_init(struct advance_estimate_context* context, double step)
{
	context->estimate_mame_flag = 0;
	context->estimate_frame_flag = 0;
	context->estimate_skip_age = ESTIMATE_SKIP_MAX_AGE;
	context->estimate_skip_weight = 0;

	context->estimate_frame = step;
	context->estimate_mame_skip = 0;
	context->estimate_mame_full = 0.7 * step;
	context->estimate_osd_skip = 0;
	context->estimate_osd_full = 0.1 * step;
	context->estimate_common_skip = 0;
	context->estimate_common_full = 0.001 * step;
	context->estimate_common_sample = 0;
	context->estimate_async_wait = 0;
	context->estimate_bitmap_wait = 0;
}

/**
 * Merge the time the emulation waited in the last frame, for the information screen.
 */
void advance_estimate_wait(struct advance_estimate_context* context, double async_wait, double bitmap_wait)
{
	context->estimate_async_wait = estimate_merge(context->estimate_async_wait, async_wait);
	context->estimate_bitmap_wait = estimate_merge(context->estimate_bitmap_wait, bitmap_wait);
}

static inline double estimate_skip_merge(struct advance_estimate_context* context, double estimator, double value)
{
	return (1 - context->estimate_skip_weight) * estimator + context->estimate_skip_weight * value;
}

void advance_estimate_mame_end(struct advance_estimate_context* context, adv_bool skip_flag, adv_bool diagnostic_flag)
{
	double previous;

	/* discard a frame straddling a timing reset, including its OSD and common skip samples */
	if (!context->estimate_mame_flag) {
		context->estimate_mame_sample = 0;
		return;
	}

	/* the frame timestamp precedes the wait for the previous video update */
	previous = context->estimate_frame_last - context->estimate_mame_last;
	context->estimate_mame_sample = previous;
	if (skip_flag) {
		/*
		 * Seed all components from the first real skip. Sparse diagnostic samples
		 * need more weight because a regular average would take many seconds.
		 * The video thread uses the same weight until its update completes.
		 */
		if (context->estimate_skip_age == ESTIMATE_SKIP_MAX_AGE)
			context->estimate_skip_weight = 1;
		else if (diagnostic_flag)
			context->estimate_skip_weight = 0.25;
		else
			context->estimate_skip_weight = 0.05;

		context->estimate_mame_skip = estimate_skip_merge(context, context->estimate_mame_skip, previous);
		context->estimate_skip_age = 0;
	} else {
		context->estimate_mame_full = estimate_merge(context->estimate_mame_full, previous);
		if (context->estimate_skip_age < ESTIMATE_SKIP_MAX_AGE)
			++context->estimate_skip_age;
	}
}

void advance_estimate_osd_begin(struct advance_estimate_context* context)
{
	context->estimate_osd_last = advance_timer();
}

void advance_estimate_osd_end(struct advance_estimate_context* context, adv_bool skip_flag)
{
	double previous = advance_timer() - context->estimate_osd_last;

	context->estimate_osd_sample = previous;
	if (skip_flag)
		context->estimate_osd_skip = estimate_skip_merge(context, context->estimate_osd_skip, previous);
	else
		context->estimate_osd_full = estimate_merge(context->estimate_osd_full, previous);
}

void advance_estimate_common_begin(struct advance_estimate_context* context)
{
	context->estimate_common_last = advance_timer();
}

void advance_estimate_common_end(struct advance_estimate_context* context, adv_bool skip_flag)
{
	double previous = advance_timer() - context->estimate_common_last;

	context->estimate_common_sample = previous;
	if (skip_flag)
		context->estimate_common_skip = estimate_skip_merge(context, context->estimate_common_skip, previous);
	else
		context->estimate_common_full = estimate_merge(context->estimate_common_full, previous);
}

void advance_estimate_mame_begin(struct advance_estimate_context* context)
{
	double current = advance_timer();

	context->estimate_mame_flag = 1;
	context->estimate_mame_last = current;
}

/**
 * Exclude from the emulation time a wait inside it.
 * The emulation started before the wait, so its start moves after it.
 */
void advance_estimate_mame_exclude(struct advance_estimate_context* context, double time)
{
	context->estimate_mame_last += time;
}

void advance_estimate_frame(struct advance_estimate_context* context)
{
	double current = advance_timer();

	if (context->estimate_frame_flag) {
		double previous;
		previous = current - context->estimate_frame_last;
		context->estimate_frame = estimate_merge(context->estimate_frame, previous);
	}

	context->estimate_frame_flag = 1;
	context->estimate_frame_last = current;
}

