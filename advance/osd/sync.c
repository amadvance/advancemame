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

#include "emu.h"

#include "advance.h"

/** Max frameskip factor */
#define SYNC_MAX 4
#define SYNC_DIAGNOSTIC_INTERVAL 60
#define SYNC_VSYNC_WINDOW 60

/**
 * Update the skip state.
 * Recompute the skip counters from the config.frameskip_factor variable.
 */
void advance_video_update_skip(struct advance_video_context* context)
{
	context->state.skip_warming_up_flag = 1;
	context->state.skip_slow_flag = 0;

	if (context->config.frameskip_factor >= 1.0) {
		context->state.skip_level_full = SYNC_MAX;
		context->state.skip_level_skip = 0;
	} else if (context->config.frameskip_factor >= 1.0 - 1.0 / SYNC_MAX) {
		context->state.skip_level_full = SYNC_MAX - 1;
		context->state.skip_level_skip = 1;
	} else if (context->config.frameskip_factor <= 1.0 / SYNC_MAX) {
		context->state.skip_level_full = 1;
		context->state.skip_level_skip = SYNC_MAX - 1;
	} else if (context->config.frameskip_factor >= 0.5) {
		context->state.skip_level_full = context->config.frameskip_factor / (1 - context->config.frameskip_factor);
		if (context->state.skip_level_full < 1)
			context->state.skip_level_full = 1;
		if (context->state.skip_level_full >= SYNC_MAX)
			context->state.skip_level_full = SYNC_MAX;
		context->state.skip_level_skip = 1;
	} else {
		context->state.skip_level_full = 1;
		context->state.skip_level_skip = (1 - context->config.frameskip_factor) / context->config.frameskip_factor;
		if (context->state.skip_level_skip < 1)
			context->state.skip_level_skip = 1;
		if (context->state.skip_level_skip >= SYNC_MAX)
			context->state.skip_level_skip = SYNC_MAX;
	}
}

/**
 * Decrement by one the frame skip state.
 */
adv_bool advance_video_skip_dec(struct advance_video_context* context)
{
	if (context->state.skip_level_full >= SYNC_MAX) {
		context->state.skip_level_full = SYNC_MAX - 1;
		context->state.skip_level_skip = 1;
	} else if (context->state.skip_level_full > 1) {
		--context->state.skip_level_full;
		context->state.skip_level_skip = 1;
	} else if (context->state.skip_level_skip < SYNC_MAX - 1) {
		context->state.skip_level_full = 1;
		++context->state.skip_level_skip;
	} else {
		return 1;
	}

	context->state.skip_level_counter = 0;

	return 0;
}

/**
 * Increment by one the frame skip state.
 */
adv_bool advance_video_skip_inc(struct advance_video_context* context)
{
	if (context->state.skip_level_skip > 1) {
		context->state.skip_level_full = 1;
		--context->state.skip_level_skip;
	} else if (context->state.skip_level_full < SYNC_MAX - 1) {
		++context->state.skip_level_full;
		context->state.skip_level_skip = 1;
	} else if (context->state.skip_level_full == SYNC_MAX - 1) {
		context->state.skip_level_full = SYNC_MAX;
		context->state.skip_level_skip = 0;
	} else {
		return 1;
	}

	context->state.skip_level_counter = 0;

	return 0;
}

/**
 * Update the sync state.
 * Enables or disables the video vertical sync from the game framerate
 * and the current speed state.
 */
void advance_video_update_sync(struct advance_video_context* context)
{
	double rate = video_measured_vclock();
	double reference = context->state.game_fps;

	context->state.sync_warming_up_flag = 1;

	if (rate > 10 && rate < 300) {
		context->state.mode_vclock = rate;
		context->state.vsync_flag = context->config.vsync_flag;
	} else {
		/* out of range, surely NOT supported */
		context->state.mode_vclock = reference;
		context->state.vsync_flag = 0;
	}

	if (context->state.vsync_flag) {
		/* disable if no throttling */
		if (!context->state.sync_throttle_flag) {
			log_std(("emu:video: vsync disabled because throttle disactive\n"));
			context->state.vsync_flag = 0;
		}

		/* disable if turbo active */
		if (context->state.turbo_flag) {
			log_std(("emu:video: vsync disabled because turbo active\n"));
			context->state.vsync_flag = 0;
		}

		/* disable if fastest active */
		if (context->state.fastest_flag) {
			log_std(("emu:video: vsync disabled because fastest active\n"));
			context->state.vsync_flag = 0;
		}

		/* disable if measure active */
		if (context->state.measure_flag || CONTEXT.record.config.debug_exit != 0 || advance_remote_is_active()) {
			log_std(("emu:video: vsync disabled because performance measurement active\n"));
			context->state.vsync_flag = 0;
		}

		/* disable the vsync flag if the frame rate is wrong */
		if (context->state.mode_vclock < reference * 0.97
			|| context->state.mode_vclock > reference * 1.03) {
			log_std(("emu:video: vsync disabled because the vclock is too different %g %g\n", reference, context->state.mode_vclock));
			context->state.vsync_flag = 0;
		}
	}

	context->state.sync_vsync_available = context->state.vsync_flag;
	context->state.sync_vsync_realign = 0;
	context->state.sync_vsync_late_frames = 0;
}

/**
 * Emulation and output can overlap on the video thread.
 * Preparation of the thread data is serialized with both.
 */
static double video_work(const struct advance_estimate_context* estimate_context, double mame, double osd, double common)
{
	double work;

	if (estimate_context->estimate_overlap)
		work = mame > osd ? mame : osd;
	else
		work = mame + osd;

	return work + common;
}

/**
 * Use the timer if any of the last 60 frames reached 94% of the retrace
 * period. Measure the deadline directly while synchronized. With the
 * timer, measure the work before waiting so a throttled frame can still
 * qualify for VSync.
 *
 * A countdown from the newest late frame represents the sliding window:
 * every earlier miss leaves the window before it does.
 */
void advance_video_vsync_update(struct advance_video_context* context, const struct advance_estimate_context* estimate_context)
{
	adv_bool vsync;
	int late;

	if (!context->state.sync_vsync_available || context->state.skip_warming_up_flag
		|| context->state.pause_flag || context->state.debugger_flag
		|| estimate_context->estimate_mame_sample <= 0)
		return;

	late = context->state.sync_vsync_late;
	if (late < 0) {
		double work = video_work(estimate_context, estimate_context->estimate_mame_sample, estimate_context->estimate_osd_sample, estimate_context->estimate_common_sample);
		late = work >= VIDEO_VSYNC_DEADLINE / context->state.mode_vclock;
	}

	if (late)
		context->state.sync_vsync_late_frames = SYNC_VSYNC_WINDOW;
	else if (context->state.sync_vsync_late_frames)
		--context->state.sync_vsync_late_frames;

	vsync = context->state.sync_vsync_late_frames == 0;
	if (context->state.vsync_flag != vsync) {
		double step = 1.0 / (vsync ? context->state.mode_vclock : context->state.game_fps);

		/*
		 * The timer will count all skipped intervals at the new rate.
		 * Preserve their original duration and the error on the last frame
		 * without restarting the clock or triggering an audio refill.
		 */
		context->state.sync_pivot += context->state.sync_skip_counter * (context->state.skip_step - step);
		context->state.skip_step = step;

		/*
		 * On resumption an explicit wait must first find the retrace phase.
		 * Other backends establish it when the first synchronized present ends.
		 */
		context->state.vsync_flag = vsync;
		context->state.sync_vsync_realign = vsync && (video_flags() & MODE_FLAGS_RETRACE_WAIT_SYNC) != 0;
		log_std(("advance:sync: vsync %s after frame timing check\n", vsync ? "resumed" : "suspended"));
	}
}

/**
 * Estimate the cost of a full and of a skipped frame.
 */
void advance_video_time(const struct advance_estimate_context* estimate_context, double* full, double* skip)
{
	*full = video_work(estimate_context, estimate_context->estimate_mame_full, estimate_context->estimate_osd_full, estimate_context->estimate_common_full);
	*skip = video_work(estimate_context, estimate_context->estimate_mame_skip, estimate_context->estimate_osd_skip, estimate_context->estimate_common_skip);

	/* correct errors, it may happen that skip is not measured and it contains an old value */
	if (*full < *skip)
		*skip = *full;
}

/**
 * A fraction r of skipped frames costs full - r * (full - skip) on average.
 * Solve for the fraction that fits the frame budget. Even if a skipped
 * frame alone exceeds the budget, drawing less can still recover speed.
 *
 * When emulation dominates, giving up most of the picture buys very little.
 * Fade in the saving between 5% and 15% of a full frame. Cap the ideal
 * fraction first so even an arbitrarily large overload respects this ramp.
 */
static double video_skip_ratio(double step, double full, double skip)
{
	double gain;
	double ideal;
	double weight;

	if (full <= step)
		return 0;

	gain = (full - skip) / full;
	if (gain <= 0.05)
		return 0;

	ideal = (full - step) / (full - skip);
	if (ideal > 0.75)
		ideal = 0.75;

	weight = (gain - 0.05) / 0.10;
	if (weight > 1)
		weight = 1;

	return ideal * weight;
}

/**
 * Keep each pattern regular and change it only between complete cycles.
 * The upper limits are the midpoints between consecutive skipped fractions.
 * Including the midpoint in the lower level favors drawing more frames,
 * accepting some slowdown instead of always rounding up to full speed.
 */
static void video_skip_recompute(struct advance_video_context* context, struct advance_estimate_context* estimate_context)
{
	static const struct {
		unsigned full;
		unsigned skip;
		double limit;
	} pattern[] = {
		{ SYNC_MAX, 0, 1.0 / 8 }, /* FFFF */
		{ 3, 1, 7.0 / 24 }, /* FFF- */
		{ 2, 1, 5.0 / 12 }, /* FF- */
		{ 1, 1, 7.0 / 12 }, /* F- */
		{ 1, 2, 17.0 / 24 }, /* F-- */
		{ 1, 3, 0.75 } /* F--- */
	};
	double step = context->state.skip_step;
	double full;
	double skip;
	double ratio = 0;
	unsigned i;
	adv_bool slow;

	advance_video_time(estimate_context, &full, &skip);

	if (!context->state.turbo_flag && estimate_context->estimate_skip_age < ESTIMATE_SKIP_MAX_AGE)
		ratio = video_skip_ratio(step, full, skip);

	for (i = 0; ; ++i) {
		slow = pattern[i].full * (full - step) + pattern[i].skip * (skip - step) > 0;

		/* turbo still takes the first pattern that meets its faster target */
		if (context->state.turbo_flag ? !slow : ratio <= pattern[i].limit)
			break;
		if (i + 1 == sizeof(pattern) / sizeof(pattern[0]))
			break;
	}

	context->state.skip_level_full = pattern[i].full;
	context->state.skip_level_skip = pattern[i].skip;
	context->state.skip_slow_flag = !context->state.turbo_flag && slow;

	/*
	 * Probe immediately without a recent sample, then once per 60 frames
	 * while overloaded at FFFF. Replace only the last F of the cycle so
	 * the probe cannot alter the pattern, the indicators or effect selection.
	 * The latest complete measurement precedes the current frame and we
	 * are scheduling the following one, hence the two frames of lookahead.
	 */
	if (context->state.skip_slow_flag && !pattern[i].skip && !context->state.skip_flag
		&& estimate_context->estimate_skip_age + 2 >= SYNC_DIAGNOSTIC_INTERVAL) {
		context->state.skip_flag = 1;
		context->state.skip_diagnostic_flag = 1;
	}

	log_debug(("advance:skip: step %g, full %g, skip %g, age %u, ratio %g, cycle %u/%u, diagnostic %d\n", step, full, skip, estimate_context->estimate_skip_age, ratio, pattern[i].full, pattern[i].skip, context->state.skip_diagnostic_flag));
}

/**
 * If misc_slowdown auto can change the slowdown. It changes the gameplay,
 * so the recording and the playback of the input keep the one of the start.
 */
static adv_bool video_slowdown_auto(void)
{
	return CONTEXT.global.config.slowdown == SLOWDOWN_AUTO && mame_ui_slowdown_supported() && !mame_ui_inputlog_active();
}

/**
 * If misc_render software or misc_slowdown auto can change the emulation of
 * the game. The games emulate one or the other, not both.
 */
static adv_bool video_render_auto(void)
{
	return (CONTEXT.global.config.render == RENDER_SOFTWARE && mame_ui_render_supported())
		|| video_slowdown_auto();
}

/**
 * Set the fast or accurate emulation of misc_render software and misc_slowdown
 * auto: the fast one simplifies the rendering of the emulated graphics
 * hardware, and doesn't simulate the slowdown of the emulated CPU.
 */
static void video_render_set(struct advance_video_context* context, adv_bool fast_flag, double load)
{
	if (context->state.render_fast_flag == fast_flag)
		return;

	context->state.render_fast_flag = fast_flag;

	if (CONTEXT.global.config.render == RENDER_SOFTWARE)
		mame_ui_render_accurate_set(!fast_flag);
	if (video_slowdown_auto())
		mame_ui_slowdown_set(!fast_flag);

	log_std(("advance:render: %s at frame %u, load %g\n", fast_flag ? "fast" : "accurate", context->state.frame_counter, load));
}

/**
 * Select the emulation for misc_render software and misc_slowdown auto.
 * The emulation is simplified before skipping frames: the accurate
 * emulation is dropped when the frame doesn't fit in the frame time, and
 * it's restored when the fast emulation leaves a margin of 10%. The margin
 * and the delay of the time estimation are the hysteresis that avoids
 * frequent switches.
 * \return If the fast emulation was just selected, and the frameskip must not be
 * recomputed with the time estimation that still measures the accurate emulation.
 */
static adv_bool video_render_recompute(struct advance_video_context* context, struct advance_estimate_context* estimate_context)
{
	double step = context->state.skip_step;
	double full;
	double skip;

	/* without an emulated hardware that uses them, switching has no effect, */
	/* and would only delay the frameskip */
	if (!video_render_auto())
		return 0;

	/* the startup and the turbo don't need quality */
	if (context->state.fastest_flag || context->state.turbo_flag) {
		video_render_set(context, 1, 0);
		return 0;
	}

	/* the performance measure uses a fixed rendering */
	if (context->state.measure_flag) {
		video_render_set(context, 0, 0);
		return 0;
	}

	advance_video_time(estimate_context, &full, &skip);

	if (!context->state.render_fast_flag) {
		if (full >= step) {
			/* the cheaper emulation can change the cost of skipped frames too */
			estimate_context->estimate_skip_age = ESTIMATE_SKIP_MAX_AGE;
			video_render_set(context, 1, full / step);
			return 1;
		}
	} else {
		if (full < 0.90 * step) {
			estimate_context->estimate_skip_age = ESTIMATE_SKIP_MAX_AGE;
			video_render_set(context, 0, full / step);
		}
	}

	return 0;
}

static double video_frame_wait(double current, double expected)
{
	while (current < expected) {
		double diff = expected - current;

		target_usleep(diff * 1E6);

		current = advance_timer();
	}

	return current;
}

static void video_frame_sync(struct advance_video_context* context)
{
	double current;
	double begin;

	begin = current = advance_timer();

	/* let the timer account for skipped frames before locking to retrace */
	if (context->state.sync_warming_up_flag
		|| (context->state.sync_vsync_realign && context->state.skip_level_full == SYNC_MAX
		&& !context->state.sync_skip_counter)) {
		if (context->state.vsync_flag) {
			video_wait_vsync();
			current = advance_timer();
		}

		context->state.sync_pivot = 0;
		context->state.sync_last = current;
		context->state.sync_skip_counter = 0;

		context->state.sync_warming_up_flag = 0;
		context->state.sync_vsync_realign = 0;

		log_debug(("advance:sync: throttle synchronized\n"));
	} else {
		/*
		 * A diagnostic skip leaves the pattern at FFFF. Account for the
		 * missing interval with the timer before resuming normal vsync.
		 */
		if ((video_flags() & MODE_FLAGS_RETRACE_WAIT_SYNC) != 0
			&& context->state.vsync_flag
			&& context->state.skip_level_full == SYNC_MAX
			&& !context->state.sync_skip_counter
		) {
			double limit;
			double error;
			double expected;

			expected = context->state.sync_last + 1.0 / context->state.mode_vclock;

			/*
			 * Do not wait if we are too near at the vsync to not have false negative,
			 * and to risk to wait for two of them.
			 *
			 * We don't wait the vsync if over the 94% of the frame.
			 */
			limit = (1.0 - VIDEO_VSYNC_DEADLINE) / context->state.mode_vclock;

			context->state.sync_vsync_late = current >= expected - limit;
			if (!context->state.sync_vsync_late) {
				video_wait_vsync();
				current = advance_timer();
			} else {
				current = video_frame_wait(current, expected);
			}

			error = expected - current;

			if (error <= -VIDEO_VSYNC_DEADLINE / context->state.mode_vclock)
				context->state.sync_vsync_late = 1;

			if (error < -limit) {
				log_std(("ERROR:advance:sync: wait %g too long. frame %g, reference %g (error %g)\n", current - begin, current - context->state.sync_last, 1.0 / context->state.mode_vclock, -error));
			} else if (error > limit) {
				log_std(("WARNING:advance:sync: wait %g too short. frame %g, reference %g (error %g)\n", current - begin, current - context->state.sync_last, 1.0 / context->state.mode_vclock, error));
			}

			/* save the time of the latest sync */
			context->state.sync_last = current;

			/* carry a missed retrace into the timer so the next fast frame can catch up */
			context->state.sync_pivot = context->state.sync_vsync_late ? error : 0;
		} else if ((video_flags() & (MODE_FLAGS_RETRACE_SCROLL_SYNC | MODE_FLAGS_RETRACE_WRITE_SYNC)) != 0
			&& context->state.vsync_flag
			&& context->state.skip_level_full == SYNC_MAX
			&& !context->state.sync_skip_counter
		) {
			/* the update itself waits for vsync */
			context->state.sync_last = current;

			/* after a sync always reset the error to 0 */
			context->state.sync_pivot = 0;
		} else {
			double expected;

			expected = context->state.sync_last + context->state.skip_step * (1 + context->state.sync_skip_counter);
			context->state.sync_skip_counter = 0;

			/*
			 * A single long stall can drain the audio buffer. Restart the
			 * clock and refill it only for a gap in this interval, before
			 * accounting for any accumulated delay from earlier frames.
			 */
			if (context->config.frameskip_auto_flag && !context->state.skip_slow_flag
				&& current - expected > context->state.skip_step * 16)
				context->state.sync_warming_up_flag = 1;

			/* adjust with the previous error to try to recover it */
			expected += context->state.sync_pivot;

			current = video_frame_wait(current, expected);

			/* save the time of the latest sync */
			context->state.sync_last = current;

			/* update the error state */
			context->state.sync_pivot = expected - current;

			/*
			 * A small timing error can be recovered on the next frames.
			 * Sustained overload, even at FFFF, can accumulate the same debt
			 * as a long stall. Rebase the clock without losing the samples
			 * needed to decide whether skipping is worthwhile.
			 */
			if (context->config.frameskip_auto_flag
				&& context->state.sync_pivot < -context->state.skip_step * 16)
				context->state.sync_pivot = 0;
		}
	}
}

static void video_frame_sync_free(struct advance_video_context* context)
{
	double current;

	current = advance_timer();

	if (context->state.sync_warming_up_flag) {
		context->state.sync_pivot = 0;
		context->state.sync_last = current;
		context->state.sync_skip_counter = 0;

		context->state.sync_warming_up_flag = 0;

		log_debug(("advance:sync: free warming up\n"));
	} else {
		context->state.sync_last = current;

		log_debug(("advance:sync: free\n"));
	}
}

void advance_video_sync(struct advance_video_context* context, struct advance_sound_context* sound_context, struct advance_estimate_context* estimate_context, adv_bool skip_flag)
{
	if (!skip_flag) {
		double delay;

		/* the sync restarts after a stop of the frames, like a video mode change, */
		/* that may have drained the sound buffer */
		adv_bool restart_flag = context->state.sync_warming_up_flag;

		if (!context->state.fastest_flag
			&& !context->state.measure_flag
			&& CONTEXT.record.config.debug_exit == 0
			&& !advance_remote_is_free()
			&& context->state.sync_throttle_flag)
			video_frame_sync(context);
		else
			video_frame_sync_free(context);

		/* this is the time of a single frame, the frame time measure */
		/* is not used because it is not constant */

		delay = context->state.skip_step;

		advance_sound_latency_fill(sound_context, delay, restart_flag);

		__atomic_store_n(&context->state.latency_diff, advance_sound_latency_diff(sound_context, delay), __ATOMIC_SEQ_CST);
		__atomic_store_n(&context->state.latency_buffered, advance_sound_buffered(sound_context), __ATOMIC_SEQ_CST);
	} else {
		++context->state.sync_skip_counter;
	}
}

static void video_frame_skip(struct advance_video_context* context, struct advance_estimate_context* estimate_context)
{
	if (context->state.skip_warming_up_flag) {
		double skip_step;

		context->state.skip_flag = 0;
		context->state.skip_level_counter = 0;
		context->state.skip_slow_flag = 0;

		if (context->config.frameskip_auto_flag && !context->state.turbo_flag) {
			context->state.skip_level_full = SYNC_MAX;
			context->state.skip_level_skip = 0;
		}

		if (context->state.measure_flag) {
			skip_step = 1.0 / context->state.game_fps;
			context->state.skip_level_full = 1;
			context->state.skip_level_skip = 0;
		} else if (context->state.fastest_flag) {
			skip_step = 1.0 / context->state.game_fps;
			context->state.skip_level_full = 1;
			context->state.skip_level_skip = SYNC_MAX;
		} else if (context->state.turbo_flag) {
			skip_step = 1.0 / (context->state.game_fps * context->config.turbo_speed_factor);
		} else if (context->state.vsync_flag) {
			skip_step = 1.0 / context->state.mode_vclock;
		} else {
			skip_step = 1.0 / context->state.game_fps;
		}

		context->state.skip_step = skip_step;

		advance_estimate_init(estimate_context, skip_step);

		context->state.skip_warming_up_flag = 0;

		log_debug(("advance:skip: throttle warming up\n"));
	} else {
		/* compute if the next (not the current one) frame must be skipped */
		context->state.skip_flag = context->state.skip_level_counter >= context->state.skip_level_full;

		++context->state.skip_level_counter;
		if (context->state.skip_level_counter >= context->state.skip_level_full + context->state.skip_level_skip) {
			/* restart the full/skip sequence */
			context->state.skip_level_counter = 0;

			/* recompute the rendering and the frameskip */
			if (!video_render_recompute(context, estimate_context)
				&& !context->state.fastest_flag
				&& !context->state.measure_flag
				&& (context->state.turbo_flag || context->config.frameskip_auto_flag)) {
				video_skip_recompute(context, estimate_context);
			}
		}

		log_debug(("advance:skip: skip %d, frame %d/%d/%d\n", context->state.skip_flag, context->state.skip_level_counter, context->state.skip_level_full, context->state.skip_level_skip));
	}
}

static void video_frame_skip_none(struct advance_video_context* context, struct advance_estimate_context* estimate_context)
{
	/* without throttle the time estimation is meaningless, the snapshots and the */
	/* speed measures of debug_snap_step and debug_exit need a fixed emulation, */
	/* and the video recording needs the best quality */
	video_render_set(context, 0, 0);

	context->state.skip_step = 1.0 / context->state.game_fps;
	context->state.skip_flag = 0;
	context->state.skip_level_counter = 0;
	context->state.skip_slow_flag = 0;
	if (context->config.frameskip_auto_flag) {
		context->state.skip_level_full = SYNC_MAX;
		context->state.skip_level_skip = 0;
	}

	/* force a recomputation when needed */
	context->state.skip_warming_up_flag = 1;
}

void advance_video_skip(struct advance_video_context* context, struct advance_estimate_context* estimate_context, struct advance_record_context* record_context)
{
	context->state.skip_diagnostic_flag = 0;

	if (!context->state.sync_throttle_flag
		|| context->state.debugger_flag
		|| advance_record_video_is_active(record_context)
		|| advance_record_snapshot_is_active(record_context)
		|| record_context->config.debug_snap_step != 0
		|| record_context->config.debug_exit != 0
		|| advance_remote_is_active()
	) {
		video_frame_skip_none(context, estimate_context);
	} else {
		video_frame_skip(context, estimate_context);
	}
}

