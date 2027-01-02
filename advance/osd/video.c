/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 1999, 2000, 2001, 2002, 2003, 2004, 2008 Andrea Mazzoleni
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
#include "osdepend.h"

#include "emu.h"
#include "hscript.h"
#include "script.h"

#include "advance.h"
#include "osdgl.h"
#include "sljit_mame.h"

#ifdef USE_SMP
#include <pthread.h>
#endif

#ifndef __MSDOS__
#include "dvg.h"
#endif

#ifdef _OPENMP
#include <omp.h>
#endif

/***************************************************************************/
/* Commands */

static adv_bool video_is_normal_speed(struct advance_video_context* context)
{
	adv_bool normal_speed;

	normal_speed = !context->state.turbo_flag
		&& !context->state.fastest_flag
		&& !context->state.measure_flag
		&& CONTEXT.record.config.debug_exit == 0
		&& !advance_remote_is_free()
		&& context->state.sync_throttle_flag;

	return normal_speed;
}

static void event_check(unsigned ordinal, adv_bool condition, int id, unsigned previous, unsigned* current)
{
	unsigned mask = 1 << ordinal;

	if (condition)
		*current |= mask;

	if ((previous & mask) != (*current & mask)) {
		if (condition) {
			hardware_script_start(id);
		} else {
			hardware_script_stop(id);
		}
	}
}

static void video_command_event(struct advance_video_context* context, struct advance_safequit_context* safequit_context, int leds_status, adv_bool turbo_status, unsigned input, int knocker_status)
{
	unsigned event_mask = 0;

	event_check(0, (leds_status & 0x1) != 0, HARDWARE_SCRIPT_LED1, context->state.event_mask_old, &event_mask);
	event_check(1, (leds_status & 0x2) != 0, HARDWARE_SCRIPT_LED2, context->state.event_mask_old, &event_mask);
	event_check(2, (leds_status & 0x4) != 0, HARDWARE_SCRIPT_LED3, context->state.event_mask_old, &event_mask);
	event_check(3, (input & OSD_INPUT_COIN1) != 0, HARDWARE_SCRIPT_COIN1, context->state.event_mask_old, &event_mask);
	event_check(4, (input & OSD_INPUT_COIN2) != 0, HARDWARE_SCRIPT_COIN2, context->state.event_mask_old, &event_mask);
	event_check(5, (input & OSD_INPUT_COIN3) != 0, HARDWARE_SCRIPT_COIN3, context->state.event_mask_old, &event_mask);
	event_check(6, (input & OSD_INPUT_COIN4) != 0, HARDWARE_SCRIPT_COIN4, context->state.event_mask_old, &event_mask);
	event_check(7, (input & OSD_INPUT_START1) != 0, HARDWARE_SCRIPT_START1, context->state.event_mask_old, &event_mask);
	event_check(8, (input & OSD_INPUT_START2) != 0, HARDWARE_SCRIPT_START2, context->state.event_mask_old, &event_mask);
	event_check(9, (input & OSD_INPUT_START3) != 0, HARDWARE_SCRIPT_START3, context->state.event_mask_old, &event_mask);
	event_check(10, (input & OSD_INPUT_START4) != 0, HARDWARE_SCRIPT_START4, context->state.event_mask_old, &event_mask);
	event_check(11, turbo_status, HARDWARE_SCRIPT_TURBO, context->state.event_mask_old, &event_mask);
	event_check(12, advance_safequit_can_exit(safequit_context), HARDWARE_SCRIPT_SAFEQUIT, context->state.event_mask_old, &event_mask);
	event_check(13, advance_safequit_event_mask(safequit_context) & 0x4, HARDWARE_SCRIPT_EVENT1, context->state.event_mask_old, &event_mask);
	event_check(14, advance_safequit_event_mask(safequit_context) & 0x8, HARDWARE_SCRIPT_EVENT2, context->state.event_mask_old, &event_mask);
	event_check(15, advance_safequit_event_mask(safequit_context) & 0x10, HARDWARE_SCRIPT_EVENT3, context->state.event_mask_old, &event_mask);
	event_check(16, advance_safequit_event_mask(safequit_context) & 0x20, HARDWARE_SCRIPT_EVENT4, context->state.event_mask_old, &event_mask);
	event_check(17, advance_safequit_event_mask(safequit_context) & 0x40, HARDWARE_SCRIPT_EVENT5, context->state.event_mask_old, &event_mask);
	event_check(18, advance_safequit_event_mask(safequit_context) & 0x80, HARDWARE_SCRIPT_EVENT6, context->state.event_mask_old, &event_mask);
	event_check(19, advance_safequit_event_mask(safequit_context) & 0x100, HARDWARE_SCRIPT_EVENT7, context->state.event_mask_old, &event_mask);
	event_check(20, advance_safequit_event_mask(safequit_context) & 0x200, HARDWARE_SCRIPT_EVENT8, context->state.event_mask_old, &event_mask);
	event_check(21, advance_safequit_event_mask(safequit_context) & 0x400, HARDWARE_SCRIPT_EVENT9, context->state.event_mask_old, &event_mask);
	event_check(22, advance_safequit_event_mask(safequit_context) & 0x800, HARDWARE_SCRIPT_EVENT10, context->state.event_mask_old, &event_mask);
	event_check(23, advance_safequit_event_mask(safequit_context) & 0x1000, HARDWARE_SCRIPT_EVENT11, context->state.event_mask_old, &event_mask);
	event_check(24, advance_safequit_event_mask(safequit_context) & 0x2000, HARDWARE_SCRIPT_EVENT12, context->state.event_mask_old, &event_mask);
	event_check(25, advance_safequit_event_mask(safequit_context) & 0x4000, HARDWARE_SCRIPT_EVENT13, context->state.event_mask_old, &event_mask);
	event_check(26, advance_safequit_event_mask(safequit_context) & 0x8000, HARDWARE_SCRIPT_EVENT14, context->state.event_mask_old, &event_mask);
	event_check(27, knocker_status != 0, HARDWARE_SCRIPT_KNOCKER, context->state.event_mask_old, &event_mask);

	/* save the new status */
	context->state.event_mask_old = event_mask;
}

static void video_command_resolution(struct advance_video_context* context, unsigned input)
{
	adv_bool modify = 0;
	adv_bool show = 0;
	char new_resolution[MODE_NAME_MAX];

	sncpy(new_resolution, MODE_NAME_MAX, context->config.resolution_buffer);

	if ((input & OSD_INPUT_MODE_NEXT) != 0) {
		show = 1;
		if (strcmp(new_resolution, "auto") == 0) {
			if (context->state.crtc_mac > 1) {
				sncpy(new_resolution, MODE_NAME_MAX, crtc_name_get(context->state.crtc_map[1]));
				modify = 1;
			}
		} else {
			unsigned i;
			for (i = 0; i < context->state.crtc_mac; ++i)
				if (context->state.crtc_map[i] == context->state.crtc_selected)
					break;
			if (i < context->state.crtc_mac && i + 1 < context->state.crtc_mac) {
				sncpy(new_resolution, MODE_NAME_MAX, crtc_name_get(context->state.crtc_map[i + 1]));
				modify = 1;
			}
		}
	} else if ((input & OSD_INPUT_MODE_PRED) != 0) {
		show = 1;
		if (strcmp(new_resolution, "auto") != 0) {
			unsigned i;
			for (i = 0; i < context->state.crtc_mac; ++i)
				if (context->state.crtc_map[i] == context->state.crtc_selected)
					break;
			if (i < context->state.crtc_mac && i > 0) {
				sncpy(new_resolution, MODE_NAME_MAX, crtc_name_get(context->state.crtc_map[i - 1]));
				modify = 1;
			}
		}
	}

	if (modify) {
		struct advance_video_config_context config = context->config;
		sncpy(config.resolution_buffer, sizeof(config.resolution_buffer), new_resolution);
		advance_video_reconfigure(context, &config);
	}

	if (show) {
		advance_global_message(&CONTEXT.global, "%s", context->config.resolution_buffer);
	}
}

static void video_command_pan(struct advance_video_context* context, unsigned input)
{
	adv_bool modify = 0;

	if ((input & OSD_INPUT_PAN_RIGHT) != 0) {
		if (context->state.game_visible_pos_x + context->state.game_visible_size_x + context->state.game_visible_pos_x_increment <= context->state.game_used_size_x) {
			context->state.game_visible_pos_x += context->state.game_visible_pos_x_increment;
			modify = 1;
		}
	}

	if ((input & OSD_INPUT_PAN_LEFT) != 0) {
		if (context->state.game_visible_pos_x >= context->state.game_visible_pos_x_increment) {
			context->state.game_visible_pos_x -= context->state.game_visible_pos_x_increment;
			modify = 1;
		}
	}

	if ((input & OSD_INPUT_PAN_UP) != 0) {
		if (context->state.game_visible_pos_y + context->state.game_visible_size_y < context->state.game_used_pos_y + context->state.game_used_size_y) {
			context->state.game_visible_pos_y++;
			modify = 1;
		}
	}

	if ((input & OSD_INPUT_PAN_DOWN) != 0) {
		if (context->state.game_visible_pos_y > context->state.game_used_pos_y) {
			context->state.game_visible_pos_y--;
			modify = 1;
		}
	}

	if (modify) {
		context->config.skipcolumns = context->state.game_visible_pos_x;
		context->config.skiplines = context->state.game_visible_pos_y;
		advance_video_update_pan(context);
	}
}

static void video_command_combine(struct advance_video_context* context, struct advance_ui_context* ui_context, adv_bool skip_flag)
{
	adv_bool decrease = 0;

	if (advance_ui_buffer_active(ui_context) /* if no ui with buffer is active */
		|| !video_is_normal_speed(context) /* if we are in normal runtime condition */
	) {
		/* reset the counter */
		context->state.skip_level_combine_counter = 0;
		context->state.skip_level_combine_total = 0;

		/* don't adjust */
		return;
	}

	/* increment the total counter */
	++context->state.skip_level_combine_total;

	/* periodically restart measuring */
	if (context->state.skip_level_combine_total > 10000) {
		/* restart counting */
		context->state.skip_level_combine_counter = 0;
		context->state.skip_level_combine_total = 0;
	}

	if (context->config.smp_flag /* we have a dedicated CPU for rendering */
		&& context->state.skip_level_combine_total > 100 /* some frames have been rendered */
	) {
		double frame;
		double update;
		double pipeline;

		if (context->state.vsync_flag) {
			frame = 1.0 / context->state.mode_vclock;
		} else {
			frame = 1.0 / context->state.game_fps;
		}

		pipeline = adv_measure_mean(0.00001, 0.5, context->state.pipeline_timing_map, PIPELINE_MEASURE_MAX);
		update = context->state.update_timing_min / TARGET_CLOCKS_PER_SEC;

		if (pipeline + update > frame) {
			log_std(("advance:skip: combine_time pipeline:%g + update:%g > %g\n", pipeline, update, frame));
			decrease = 1;
		}
	}

	if (!context->config.smp_flag /* we share the CPU with the game */
		&& context->state.skip_level_skip != 0 /* if we are not 100% full speed */
	) {
		/* one more frame too slow */
		++context->state.skip_level_combine_counter;

		/* if we reached 3% of slow frames in 1000 frames */
		if (
			(context->state.skip_level_combine_total > 1000
			&& context->state.skip_level_combine_counter > context->state.skip_level_combine_total / 33)
			|| (context->state.skip_level_combine_total <= 1000
			&& context->state.skip_level_combine_counter >= 30)
		) {
			log_std(("advance:skip: combine_skip_level %u %u\n", context->state.skip_level_combine_counter, context->state.skip_level_combine_total));
			decrease = 1;
		}
	}

	if (decrease) {
		unsigned combine_max = context->config.combine_max;

		/* use a simpler video video effect */
		if (context->config.combine == COMBINE_AUTO) {
			switch (combine_max) {
			case COMBINE_SCALEX :
				combine_max = COMBINE_NONE;
				log_std(("advance:skip: decrease combine from scalex to none\n"));
				break;
			case COMBINE_SCALEK :
				combine_max = COMBINE_SCALEX;
				log_std(("advance:skip: decrease combine from scalek to scalex\n"));
				break;
			case COMBINE_XBR :
				combine_max = COMBINE_SCALEK;
				log_std(("advance:skip: decrease combine from xbr to scalek\n"));
				break;
			case COMBINE_XBRZ :
				combine_max = COMBINE_XBR;
				log_std(("advance:skip: decrease combine from xbrz to xbr\n"));
				break;
			}
		}

		/* if something changed */
		if (context->config.combine_max != combine_max) {
			struct advance_video_config_context config = context->config;

			config.combine_max = combine_max;

			/* reconfigure */
			advance_video_reconfigure(context, &config);

			/* restart counting */
			context->state.skip_level_combine_counter = 0;
			context->state.skip_level_combine_total = 0;
		}
	}
}

/**
 * Append a line to the information text.
 * Tabs separate the label, the value and the unit, to align them in columns.
 */
static void video_info_line(char* buffer, unsigned size, const char* label, const char* unit, const char* text, ...)
{
	unsigned l = strlen(buffer);
	va_list arg;

	snprintf(buffer + l, size - l, "%s %s\t", l ? "\n" : "", label);
	l = strlen(buffer);

	va_start(arg, text);
	vsnprintf(buffer + l, size - l, text, arg);
	va_end(arg);
	l = strlen(buffer);

	snprintf(buffer + l, size - l, "\t%s", unit);
}

/**
 * Information text, one item for line.
 * The frame costs are relative to the frame time and explain the frameskip
 * decisions: emulation and blit are the two parts of a full frame.
 * The audio line shows the duration of the buffered sound,
 * followed by the VSync, or the timer with the frames until a
 * suspended VSync resumes. The last line is the number of frames.
 */
static void video_info(struct advance_video_context* context, struct advance_estimate_context* estimate_context, const char* mode, unsigned skip, unsigned rate, char* buffer, unsigned size)
{
	double step = context->state.skip_step;
	double full;
	double full_skip;

	buffer[0] = 0;

	video_info_line(buffer, size, "mode", "", "%s", mode);

	video_info_line(buffer, size, "draw", "%", "%u", skip);
	video_info_line(buffer, size, "speed", "%", "%u", rate);

	/* rendering of the emulated graphics hardware, it changes with misc_render software */
	if (advance_gl_is_active())
		video_info_line(buffer, size, "render", "", "opengl");
	else if (mame_ui_render_supported() || mame_ui_render_opengl_supported())
		video_info_line(buffer, size, "render", "", "%s", mame_ui_render_accurate_get() ? "acc" : "fast");

	/* resolution of the emulated graphics hardware, not rotated, like the bitmap of the game */
	if (advance_gl_is_active() || mame_ui_render_supported() || mame_ui_render_opengl_supported()) {
		unsigned size_x = context->state.game_used_size_x;
		unsigned size_y = context->state.game_used_size_y;
		if (context->config.blit_orientation & OSD_ORIENTATION_SWAP_XY)
			SWAP(unsigned, size_x, size_y);
		if (advance_gl_is_active()) {
			float scale_x, scale_y;
			osd_gl_output_scale(&scale_x, &scale_y);
			size_x = size_x * scale_x + 0.5;
			size_y = size_y * scale_y + 0.5;
		}
		video_info_line(buffer, size, "gpu", "", "%ux%u", size_x, size_y);
	}

	/* slowdown of the emulated CPU, it changes with misc_slowdown auto */
	if (mame_ui_slowdown_supported())
		video_info_line(buffer, size, "slowdown", "", "%s", mame_ui_slowdown_get() ? "acc" : "fast");

#if SLJIT_MAME_SUPPORTED
	/* only once a recompiler has generated code */
	if (sljit_mame_code_size())
		video_info_line(buffer, size, "jit", "MB", "%.0f", sljit_mame_code_size() / (1024.0 * 1024.0));
#endif

#if defined(USE_SMP) && defined(_OPENMP)
	video_info_line(buffer, size, "omp", "", "%d/%d/%d", context->state.thread_emu_omp_threads,
		advance_async_is_used() ? context->state.thread_async_omp_threads : 0, context->state.thread_video_omp_threads);
#endif
	if (advance_async_is_used())
		video_info_line(buffer, size, "async", "", "on");

	advance_video_time(estimate_context, &full, &full_skip);
	video_info_line(buffer, size, "full", "%", "%.0f", 100 * full / step);
	video_info_line(buffer, size, "skip", "%", "%.0f", 100 * full_skip / step);
	video_info_line(buffer, size, "emu", "%", "%.0f", 100 * estimate_context->estimate_mame_full / step);
	video_info_line(buffer, size, "blit", "%", "%.0f", 100 * estimate_context->estimate_osd_full / step);

	/* only for the games that wait */
	if (advance_async_wait_is_used())
		video_info_line(buffer, size, "wait", "%", "%.0f", 100 * estimate_context->estimate_async_wait / step);
	if (context->state.game_bitmap_wait_flag)
		video_info_line(buffer, size, "share", "%", "%.0f", 100 * estimate_context->estimate_bitmap_wait / step);

	if (CONTEXT.sound.state.active_flag && CONTEXT.sound.state.rate) {
		unsigned buffered = __atomic_load_n(&context->state.latency_buffered, __ATOMIC_SEQ_CST);
		video_info_line(buffer, size, "audio", "ms", "%u", buffered * 1000 / CONTEXT.sound.state.rate);
	}

	if (context->state.sync_vsync_available) {
		if (context->state.vsync_flag)
			video_info_line(buffer, size, "vsync", "", "%s", "");
		else
			video_info_line(buffer, size, "timer", "", "%u", context->state.sync_vsync_late_frames);
	}

	video_info_line(buffer, size, "frame", "", "%u", context->state.frame_counter);
}

/**
 * Print the speed of the interval ending at the specified label.
 */
static void video_bench_step(struct advance_video_context* context, double emulated, unsigned label)
{
	target_clock_t now = target_clock();
	double elapsed = (double)(now - context->state.measure_step_clock) / TARGET_CLOCKS_PER_SEC;

	target_out("%u: %.2f%%\n", label, (emulated - context->state.measure_step_emu) / elapsed * 100.0);
	/* flush now, a run stopped by a timeout must keep the intervals already completed */
	fflush(stdout);

	context->state.measure_step_label = label;
	context->state.measure_step_emu = emulated;
	context->state.measure_step_clock = now;
}

/**
 * Save the current time as the startup time of the game, that is skipped at high speed.
 * \return The saved time in seconds, 0 if it's too short and then cleared, -1 if it's too long.
 */
int advance_video_startup_save(struct advance_video_context* context, adv_conf* cfg_context)
{
	int time = context->state.frame_counter / context->state.game_fps;
	char buffer[32];

	if (time > 180)
		return -1;

	if (time < 2) {
		context->config.fastest_time = 0;
		conf_remove(cfg_context, context->config.section_name_buffer, "sync_startuptime");
		return 0;
	}

	context->config.fastest_time = time;
	snprintf(buffer, sizeof(buffer), "%d", time);
	conf_string_set(cfg_context, context->config.section_name_buffer, "sync_startuptime", buffer);

	return time;
}

static void video_command(struct advance_video_context* context, struct advance_estimate_context* estimate_context, struct advance_safequit_context* safequit_context, struct advance_ui_context* ui_context, adv_conf* cfg_context, int leds_status, unsigned input, adv_bool skip_flag, int knocker_status)
{
	/* increment the number of frames */
	++context->state.frame_counter;

	/* events */
	video_command_event(context, safequit_context, leds_status, context->state.turbo_flag, input, knocker_status);

	/* scripts */
	hardware_script_idle(SCRIPT_TIME_UNIT / context->state.game_fps);
	hardware_simulate_input_idle(SIMULATE_EVENT, SCRIPT_TIME_UNIT / context->state.game_fps);
	hardware_simulate_input_idle(SIMULATE_KEY, SCRIPT_TIME_UNIT / context->state.game_fps);

	if (context->state.measure_flag || context->config.bench_emu_flag) {
		if (context->state.measure_flag && context->state.measure_stop == 0) {
			double emulated = mame_emulated_time() - context->state.measure_emu_start;

			/* Report the speed of the interval just completed */
			if (context->config.measure_step != 0
				&& emulated >= context->state.measure_step_label + context->config.measure_step)
				video_bench_step(context, emulated, context->state.measure_step_label + context->config.measure_step);

			/* Pause can still update the display while the emulated clock is stopped. */
			if (emulated >= context->config.measure_time) {
				/* Report the last interval if shorter than the step */
				if (context->config.measure_step != 0
					&& context->state.measure_step_label < context->config.measure_time)
					video_bench_step(context, emulated, context->config.measure_time);
				context->state.measure_emu_elapsed = emulated;
				context->state.measure_stop = target_clock();
				CONTEXT.input.state.input_forced_exit_flag = 1;
			}
		}

		/* don't change anything */
		return;
	}

	if ((input & OSD_INPUT_THROTTLE) != 0) {
		context->state.sync_throttle_flag = !context->state.sync_throttle_flag;

		advance_video_update_skip(context);
		advance_video_update_sync(context);

		if (!context->state.info_flag) {
			context->state.info_flag = 1;
			context->state.info_counter = 2 * context->state.game_fps;
		}
	}

	if ((input & OSD_INPUT_FRAMESKIP_INC) != 0) {
		if (context->config.frameskip_auto_flag) {
			context->config.frameskip_auto_flag = 0;
			advance_video_update_skip(context);
		} else {
			if (advance_video_skip_inc(context))
				context->config.frameskip_auto_flag = 1;
		}

		if (!context->state.info_flag) {
			context->state.info_flag = 1;
			context->state.info_counter = 2 * context->state.game_fps;
		}
	}

	if ((input & OSD_INPUT_FRAMESKIP_DEC) != 0) {
		if (context->config.frameskip_auto_flag) {
			context->config.frameskip_auto_flag = 0;
			advance_video_update_skip(context);
		} else {
			if (advance_video_skip_dec(context))
				context->config.frameskip_auto_flag = 1;
		}

		if (!context->state.info_flag) {
			context->state.info_flag = 1;
			context->state.info_counter = 2 * context->state.game_fps;
		}
	}

	if ((input & OSD_INPUT_SHOW_FPS) != 0) {
		context->state.info_flag = !context->state.info_flag;
		context->state.info_counter = 0;

		if (!context->state.info_flag)
			mame_ui_refresh();
	}

	if (context->state.turbo_flag) {
		if ((input & OSD_INPUT_TURBO) == 0) {
			context->state.turbo_flag = 0;
			advance_video_update_skip(context);
			advance_video_update_sync(context);
		}
	} else {
		if ((input & OSD_INPUT_TURBO) != 0) {
			context->state.turbo_flag = 1;
			advance_video_update_skip(context);
			advance_video_update_sync(context);
		}
	}

	if (context->state.fastest_flag) {
		if (context->state.frame_counter > context->state.fastest_limit) {
			context->state.fastest_flag = 0;

			advance_video_update_skip(context);
			advance_video_update_sync(context);

			hardware_script_start(HARDWARE_SCRIPT_PLAY);
		}
	}

	if ((input & OSD_INPUT_TOGGLE_DEBUG) != 0)
		osd2_debugger_focus(!context->state.debugger_flag);

	if ((input & OSD_INPUT_COCKTAIL) != 0) {
		/* the video thread may still be drawing with the pipeline that is going to be destroyed */
		advance_video_thread_wait(context);

		context->config.blit_orientation ^= OSD_ORIENTATION_FLIP_Y | OSD_ORIENTATION_FLIP_X;
		context->config.user_orientation ^= OSD_ORIENTATION_FLIP_Y | OSD_ORIENTATION_FLIP_X;

		advance_video_invalidate_pipeline(context);
	}

	if ((input & OSD_INPUT_HELP) != 0) {
		advance_ui_help(ui_context);
	}

	if ((input & OSD_INPUT_STARTUP_END) != 0) {
		int time = advance_video_startup_save(context, cfg_context);

		if (time > 0)
			advance_global_message(&CONTEXT.global, "Startup time of %d seconds saved", time);
		else if (time < 0)
			advance_global_message(&CONTEXT.global, "Startup time TOO LONG");
		else
			advance_global_message(&CONTEXT.global, "Startup time cleared");
	}

	if (context->state.fastest_flag || context->state.turbo_flag) {
		advance_ui_direct_slow(ui_context, 0);
		advance_ui_direct_frameskip(ui_context, 0);
		advance_ui_direct_fast(ui_context, 1);
	} else if (context->state.skip_slow_flag) {
		advance_ui_direct_slow(ui_context, 1);
		advance_ui_direct_frameskip(ui_context, 0);
		advance_ui_direct_fast(ui_context, 0);
	} else {
		advance_ui_direct_slow(ui_context, 0);
		advance_ui_direct_frameskip(ui_context, context->state.skip_level_skip != 0);
		advance_ui_direct_fast(ui_context, 0);
	}

	if (context->state.info_flag) {
		char buffer[512];
		const char* mode;
		unsigned skip;
		unsigned rate;
		unsigned l;

		if (context->state.info_counter) {
			--context->state.info_counter;
			if (!context->state.info_counter) {
				context->state.info_flag = 0;
				mame_ui_refresh();
			}
		}

		rate = floor(100.0 / (estimate_context->estimate_frame * context->state.game_fps / context->config.fps_speed_factor) + 0.5);
		skip = 100 * context->state.skip_level_full / (context->state.skip_level_full + context->state.skip_level_skip);

		if (context->state.fastest_flag) {
			mode = "startup";
		} else if (!context->state.sync_throttle_flag) {
			mode = "free";
			skip = 100;
		} else if (context->state.turbo_flag) {
			mode = "turbo";
		} else if (context->state.skip_slow_flag) {
			mode = "slow";
		} else if (context->config.frameskip_auto_flag) {
			mode = "auto";
		} else {
			mode = "fix";
		}

		/* the scripts keep the single line format */
		snprintf(buffer, sizeof(buffer), " %s %3d%% - %3d%%", mode, skip, rate);

		/* use the fixed space char */
		/* 100% - 100% */
		/* 10987654321 */
		l = strlen(buffer);
		if (l >= 4 && isspace(buffer[l - 4]))
			buffer[l - 4] = ADV_FONT_FIXSPACE;
		if (l >= 11 && isspace(buffer[l - 11]))
			buffer[l - 11] = ADV_FONT_FIXSPACE;

		hardware_script_info(0, 0, 0, buffer);

		video_info(context, estimate_context, mode, skip, rate, buffer, sizeof(buffer));
		advance_ui_direct_text(ui_context, buffer);
	} else {
		char buffer[256];
		unsigned rate;

		rate = floor(100.0 / (estimate_context->estimate_frame * context->state.game_fps / context->config.fps_speed_factor) + 0.5);

		snprintf(buffer, sizeof(buffer), "%3d%%", rate);

		hardware_script_info(0, 0, 0, buffer);
	}

	video_command_resolution(context, input);

	video_command_pan(context, input);

	video_command_combine(context, ui_context, skip_flag);
}

/***************************************************************************/
/* Frame */

static void video_frame_stop(struct advance_video_context* context, struct advance_estimate_context* estimate_context, adv_bool vsync, target_clock_t last)
{
	double period = 0;
	target_clock_t start;
	target_clock_t end;
	target_clock_t stop;

	start = target_clock();

	/* if we already have synced on the wait */
	if (vsync && (video_flags() & MODE_FLAGS_RETRACE_WAIT_SYNC) != 0)
		vsync = 0;

	if (vsync && last) {
		/* Backends that wait inside the present use the previous
		   completion as their retrace reference. Bypass the wait
		   on this frame when it is already too close to the retrace. */
		period = TARGET_CLOCKS_PER_SEC / context->state.mode_vclock;
		context->state.sync_vsync_late = start - last >= VIDEO_VSYNC_DEADLINE * period;
		if (context->state.sync_vsync_late)
			vsync = 0;
	}

	update_stop(update_x_get(), update_y_get(), video_size_x(), video_size_y(), vsync);

	end = target_clock();
	stop = end - start;

	if (vsync) {
		/* Uploading inside update_stop can still miss a retrace
		   after starting the update in time. */
		if (period && end - last >= (1 + VIDEO_VSYNC_DEADLINE) * period)
			context->state.sync_vsync_late = 1;
		context->state.sync_present_last = end;
	}

	/*
	 * On a missed retrace the timer needs the intended presentation time,
	 * not the time before drawing. The previous synchronized present gives
	 * us that deadline even if we bypassed the wait or missed it during upload.
	 */
	if (period && context->state.sync_vsync_late) {
		context->state.sync_last = end / (double)TARGET_CLOCKS_PER_SEC;
		context->state.sync_pivot = (period - (end - last)) / TARGET_CLOCKS_PER_SEC;
	}

	if (!vsync)
		estimate_context->estimate_osd_sample += (double)stop / TARGET_CLOCKS_PER_SEC;

	context->state.update_timing_map[context->state.update_timing_i] = stop;
	++context->state.update_timing_i;
	if (context->state.update_timing_i == PIPELINE_MEASURE_MAX)
		context->state.update_timing_i = 0;

	/* keep track of the min time */
	if (context->state.update_timing_min > stop)
		context->state.update_timing_min = stop;
}

static void video_frame_update_now(struct advance_video_context* context, struct advance_sound_context* sound_context, struct advance_estimate_context* estimate_context, struct advance_record_context* record_context, struct advance_ui_context* ui_context, struct advance_safequit_context* safequit_context, const struct osd_bitmap* game, const struct osd_bitmap* debug, const osd_rgb_t* debug_palette, unsigned debug_palette_size, unsigned led, unsigned input, const short* sample_buffer, unsigned sample_count, unsigned sample_recount, adv_bool skip_flag)
{
	/*
	 * The timer already paces frameskip cycles and the first frame after
	 * an isolated skip. Decide before advance_video_sync consumes the skip
	 * count so SDL doesn't wait for a second refresh on the same frame.
	 */
	adv_bool vsync = context->state.vsync_flag && !context->state.skip_level_skip
		&& !context->state.sync_skip_counter;
	/*
	 * Only a synchronized present of the previous frame gives the retrace
	 * phase. Skips, presents without vsync, vsync changes and the restart
	 * after a mode change all leave it cleared.
	 */
	target_clock_t last = context->state.sync_warming_up_flag ? 0 : context->state.sync_present_last;

	context->state.sync_vsync_late = -1;
	context->state.sync_present_last = 0;

	if (!context->config.measure_time) {
		/* Yield before waiting for the frame synchronization point. */
		target_yield();
		/* the frame syncronization is out of the time estimation */
		advance_video_sync(context, sound_context, estimate_context, skip_flag);
	}

	/*
	 * Keep audio and frame accounting running on skips, but leave the
	 * display untouched. Even an empty update would upload the previous
	 * image and call SDL_RenderPresent, which can block until retrace.
	 */
	if (!skip_flag) {
		/* clear stale pages on the thread that owns the SDL renderer */
		if (!context->state.debugger_flag && !context->state.blit_pipeline_flag)
			advance_video_invalidate_screen(context);
		update_start();
	}

	/* estimate the time */
	advance_estimate_osd_begin(estimate_context);

#ifdef USE_SMP
	/*
	 * The emulation can have queued the completion of the bitmap to the async
	 * thread. The wait is part of the time to produce a frame, and the
	 * skipped frames save it, so it's inside the estimation. With OpenGL
	 * it can queue also the work of a skipped frame.
	 */
	if (!skip_flag || advance_gl_is_active())
		advance_async_join(context->state.thread_state_game_async);
#endif

	/* update the video for the new frame */
	advance_video_frame(context, record_context, ui_context, game, debug, debug_palette, debug_palette_size, skip_flag);

	/* update the audio buffer for the new frame */
	advance_sound_frame(sound_context, record_context, context, safequit_context, sample_buffer, sample_count, sample_recount, context->config.rawsound_flag || video_is_normal_speed(context));

	/* estimate the time */
	advance_estimate_osd_end(estimate_context, skip_flag);

	/* stop updating, this may include a vsync and it's out of the time estimation */
	if (!skip_flag)
		video_frame_stop(context, estimate_context, vsync, last);
}

/**
 * Wait the completion of the video thread.
 */
void advance_video_thread_wait(struct advance_video_context* context)
{
#ifdef USE_SMP
	log_debug(("advance:thread: wait stop\n"));

	/* wait until the thread is ready */
	pthread_mutex_lock(&context->state.thread_video_mutex);

	/* wait for the stop notification  */
	while (context->state.thread_state_ready_flag) {
		pthread_cond_wait(&context->state.thread_video_cond, &context->state.thread_video_mutex);
	}

	pthread_mutex_unlock(&context->state.thread_video_mutex);
#else
	/* nothing */
#endif
}

/**
 * Trigger the start of the video thread.
 */
void advance_video_thread_signal(struct advance_video_context* context, int ready)
{
#ifdef USE_SMP
	pthread_mutex_lock(&context->state.thread_video_mutex);

	log_debug(("advance:thread: signal start\n"));

	/* notify that the data is ready */
	context->state.thread_state_ready_flag = ready;

	/* signal at the thread to start */
	pthread_cond_signal(&context->state.thread_video_cond);

	pthread_mutex_unlock(&context->state.thread_video_mutex);
#else
	/* nothing */
#endif
}

#ifdef USE_SMP
/**
 * Duplicate a bitmap.
 * The old buffer is reused if possible.
 * Only the used area is copied, the only one read by the video thread, as
 * the bitmap of the game can be much larger (CV1000 copies 320x240 of
 * 512x512). The position and size are in the bitmap orientation.
 */
static struct osd_bitmap* video_thread_bitmap_duplicate(struct osd_bitmap* old, const struct osd_bitmap* current, unsigned bytes_per_pixel, unsigned pos_x, unsigned pos_y, unsigned size_x, unsigned size_y)
{
	if (current) {
		if (old) {
			if (old->size_y != current->size_y
				|| old->bytes_per_scanline != current->bytes_per_scanline) {
				free(old->ptr);
				old->ptr = 0;
			}
		}

		if (!old) {
			old = malloc(sizeof(struct osd_bitmap));
			old->ptr = 0;
		}

		if (!old->ptr) {
			old->ptr = malloc(current->size_y * current->bytes_per_scanline);

			/* the whole bitmap in a new buffer, so the area outside the used one is not left uninitialized */
			memcpy(old->ptr, current->ptr, current->size_y * current->bytes_per_scanline);
		} else {
			unsigned offset = pos_y * current->bytes_per_scanline + pos_x * bytes_per_pixel;
			unsigned size = size_x * bytes_per_pixel;
			unsigned y;

			for (y = 0; y < size_y; ++y) {
				memcpy((unsigned char*)old->ptr + offset, (const unsigned char*)current->ptr + offset, size);
				offset += current->bytes_per_scanline;
			}
		}

		old->size_x = current->size_x;
		old->size_y = current->size_y;
		old->bytes_per_scanline = current->bytes_per_scanline;
	} else {
		if (old) {
			free(old->ptr);
			free(old);
			old = 0;
		}
	}

	return old;
}

/**
 * Free a bitmap.
 */
static void video_thread_bitmap_free(struct osd_bitmap* bitmap)
{
	if (bitmap) {
		free(bitmap->ptr);
		free(bitmap);
	}
}

#endif

/**
 * Precomputation of the frame before updating.
 * Mainly used to duplicate the data for the video thread.
 */
static void video_frame_prepare(struct advance_video_context* context, struct advance_sound_context* sound_context, struct advance_estimate_context* estimate_context, const struct osd_bitmap* game, adv_bool game_shared, unsigned game_async, const struct osd_bitmap* debug, const osd_rgb_t* debug_palette, unsigned debug_palette_size, unsigned led, unsigned input, const short* sample_buffer, unsigned sample_count, unsigned sample_recount, adv_bool skip_flag)
{
#ifdef USE_SMP
	/* the previous update has finished and the worker stays idle until THREAD_FRAME */
	advance_estimate_common_begin(estimate_context);

	if (advance_gl_is_active() && game) {
		/* the thread clears the bitmap after the use, so it needs the original also for the skipped frames */
		context->state.thread_state_game_shared = *game;
		context->state.thread_state_game = &context->state.thread_state_game_shared;
		context->state.thread_state_game_wait = !game_shared;
	} else if (!skip_flag && !context->state.debugger_flag) {
		unsigned pos_x = context->state.game_used_pos_x;
		unsigned pos_y = context->state.game_used_pos_y;
		unsigned size_x = context->state.game_used_size_x;
		unsigned size_y = context->state.game_used_size_y;

		/* restore the original orientation */
		if ((context->config.blit_orientation & OSD_ORIENTATION_SWAP_XY) != 0) {
			SWAP(unsigned, pos_x, pos_y);
			SWAP(unsigned, size_x, size_y);
		}

		if (game_shared && game) {
			/*
			 * The emulation writes the bitmap only after osd2_game_bitmap_wait(),
			 * so the thread can read it in place while the next frame is emulated.
			 */
			context->state.thread_state_game_shared = *game;
			context->state.thread_state_game = &context->state.thread_state_game_shared;
		} else {
			context->state.thread_state_game_copy = video_thread_bitmap_duplicate(context->state.thread_state_game_copy, game, context->state.game_bytes_per_pixel, pos_x, pos_y, size_x, size_y);
			context->state.thread_state_game = context->state.thread_state_game_copy;
		}
	}

	context->state.thread_state_game_async = game_async;
	context->state.thread_state_led = led;
	context->state.thread_state_input = input;
	context->state.thread_state_skip_flag = skip_flag;

	if (context->config.measure_time && !advance_record_sound_is_active(&CONTEXT.record))
		sample_count = 0;

	if (sample_count > context->state.thread_state_sample_max) {
		log_std(("advance:thread: realloc sample buffer %d samples -> %d samples, %d bytes\n", context->state.thread_state_sample_max, 2 * sample_count, sound_context->state.input_bytes_per_sample * 2 * sample_count));
		context->state.thread_state_sample_max = 2 * sample_count;
		context->state.thread_state_sample_buffer = realloc(context->state.thread_state_sample_buffer, sound_context->state.input_bytes_per_sample * context->state.thread_state_sample_max);
		assert(context->state.thread_state_sample_buffer);
	}

	if (sample_count)
		memcpy(context->state.thread_state_sample_buffer, sample_buffer, sample_count * sound_context->state.input_bytes_per_sample);
	context->state.thread_state_sample_count = sample_count;
	context->state.thread_state_sample_recount = sample_recount;

	advance_estimate_common_end(estimate_context, skip_flag);
#endif
}

/**
 * Update the frame.
 * If SMP is active only signals at the thread to start the
 * update and returns immeditely. Otherwise it returns only then the
 * frame is complete.
 */
static void video_frame_update(struct advance_video_context* context, struct advance_sound_context* sound_context, struct advance_estimate_context* estimate_context, struct advance_record_context* record_context, struct advance_ui_context* ui_context, struct advance_safequit_context* safequit_context, const struct osd_bitmap* game, const struct osd_bitmap* debug, const osd_rgb_t* debug_palette, unsigned debug_palette_size, unsigned led, unsigned input, const short* sample_buffer, unsigned sample_count, unsigned sample_recount, adv_bool skip_flag)
{
#ifdef USE_SMP
	/*
	 * The debugger bitmap and palette belong to the caller. As with the
	 * shared UI buffer, finish drawing before the caller can reuse them.
	 */
	context->state.thread_state_debug = context->state.debugger_flag ? debug : 0;
	context->state.thread_state_debug_palette = context->state.debugger_flag ? debug_palette : 0;
	context->state.thread_state_debug_palette_size = context->state.debugger_flag ? debug_palette_size : 0;
	estimate_context->estimate_overlap = context->config.smp_flag && !context->state.debugger_flag
		&& !advance_ui_buffer_active(ui_context)
		&& !(advance_gl_is_active() && context->state.thread_state_game_wait);

	advance_video_thread_signal(context, THREAD_FRAME);
	if (!estimate_context->estimate_overlap) {
		advance_video_thread_wait(context);
	}
#else
	estimate_context->estimate_overlap = 0;
	video_frame_update_now(context, sound_context, estimate_context, record_context, ui_context, safequit_context, game, debug, debug_palette, debug_palette_size, led, input, sample_buffer, sample_count, sample_recount, skip_flag);
#endif
}

/**
 * Invalidate all the color information.
 * At the next frame all the color information are recomputed.
 */
static void video_invalidate_color(struct advance_video_context* context)
{
	/* set all dirty */
	if (!context->state.game_rgb_flag) {
		unsigned i;
		context->state.palette_dirty_flag = 1;
		for (i = 0; i < context->state.palette_dirty_total; ++i)
			context->state.palette_dirty_map[i] = osd_mask_full;
	}
}

/**
 * Set the video mode.
 * The mode is copied in the context if it is set with success.
 * \return 0 on success
 */
static adv_error vidmode_init(struct advance_video_context* context, adv_mode* mode)
{
	union adv_color_def_union def;

	assert(!context->state.mode_flag);

	advance_gl_mode_prepare(mode);

	if (video_mode_set(mode) != 0) {
		log_std(("ERROR:emu:video: calling video_mode_set() '%s'\n", error_get()));
		return -1;
	}

	def.ordinal = video_color_def();

	log_std(("emu:video: color %s, bytes_per_pixel %d\n", color_def_name_get(def.ordinal), color_def_bytes_per_pixel_get(def.ordinal)));

	/* save the video mode */
	context->state.mode_flag = 1;
	context->state.mode = *mode;

	/* initialize the blit pipeline */
	context->state.blit_pipeline_flag = 0;
	context->state.buffer_ptr_alloc = 0;

	/* initialize the update system */
	update_init(context->config.triplebuf_flag != 0 ? 3 : 1);
	log_std(("emu:video: using %d hardware video buffers\n", update_page_max_get()));

	/* set the buffer color mode */
	if (color_def_type_get(video_color_def()) == adv_color_type_yuy2) {
		/* the buffer is always an RGB mode */
		context->state.buffer_def = color_def_make_rgb_from_sizelenpos(4, 8, 16, 8, 8, 8, 0);
	} else {
		context->state.buffer_def = video_color_def();
	}

	advance_video_invalidate_screen(context);
	video_invalidate_color(context);

	log_std(("emu:video: mode %s, size %dx%d, bits_per_pixel %d, bytes_per_scanline %d, pages %d\n", video_name(), video_size_x(), video_size_y(), video_bits_per_pixel(), video_bytes_per_scanline(), update_page_max_get()));

	return 0;
}

static void video_done_pipeline(struct advance_video_context* context)
{
	/* destroy the pipeline */
	if (context->state.blit_pipeline_flag) {
		video_pipeline_done(&context->state.buffer_pipeline_video);
		video_pipeline_done(&context->state.blit_pipeline);
		context->state.blit_pipeline_flag = 0;
	}

	if (context->state.buffer_ptr_alloc) {
		free(context->state.buffer_ptr_alloc);
		context->state.buffer_ptr_alloc = 0;
	}
}

/**
 * Invalidate the blit pipeline.
 * Forget the current pipeline and for a recomputation on the next use.
 */
void advance_video_invalidate_pipeline(struct advance_video_context* context)
{
	/* destroy the pipeline, this force the pipeline update at the next frame */
	video_done_pipeline(context);
}

static void vidmode_done(struct advance_video_context* context, adv_bool restore)
{
	assert(context->state.mode_flag);

	/* clear all the video memory used */
	if (restore)
		advance_video_invalidate_screen(context);

	video_done_pipeline(context);

	update_done();

	context->state.mode_flag = 0;
}

static adv_error vidmode_update(struct advance_video_context* context, adv_mode* mode, adv_bool ignore_input)
{
	advance_video_invalidate_pipeline(context);

	if (!context->state.mode_flag
		|| video_mode_compare(mode, video_current_mode()) != 0
	) {
		if (context->state.mode_flag)
			vidmode_done(context, 0);

		if (!ignore_input) {
			joystickb_disable();
			mouseb_disable();
			keyb_disable();
		}

		if (vidmode_init(context, mode) != 0) {
			return -1;
		}

		if (!ignore_input) {
			if (keyb_enable(1) != 0) {
				log_std(("ERROR:emu:video: calling keyb_enable() '%s'\n", error_get()));
				return -1;
			}
			if (mouseb_enable() != 0) {
				keyb_disable();
				log_std(("ERROR:emu:video: calling mouseb_enable() '%s'\n", error_get()));
				return -1;
			}
			if (joystickb_enable() != 0) {
				mouseb_disable();
				keyb_disable();
				log_std(("ERROR:emu:video: calling joystickb_enable() '%s'\n", error_get()));
				return -1;
			}
		}
	}

	advance_video_invalidate_screen(context);

	return 0;
}

void advance_thread_vidmode_done(struct advance_video_context* context, adv_bool restore)
{
	/* in Windows using the thread makes the keyboard not working */
#if defined(USE_SMP) && defined(__linux__)
	context->state.thread_arg_bool = restore;

	advance_video_thread_signal(context, THREAD_DONE);

	advance_video_thread_wait(context);
#else
	vidmode_done(context, restore);
#endif
}

adv_error advance_thread_vidmode_update(struct advance_video_context* context, adv_mode* mode, adv_bool ignore_input)
{
	/* in Windows using the thread makes the keyboard not working */
#if defined(USE_SMP) && defined(__linux__)
	context->state.thread_arg_mode = mode;
	context->state.thread_arg_bool = ignore_input;

	advance_video_thread_signal(context, THREAD_UPDATE);

	advance_video_thread_wait(context);

	return context->state.thread_arg_result;
#else
	return vidmode_update(context, mode, ignore_input);
#endif
}

#ifdef USE_SMP
#ifdef _OPENMP
/**
 * Set the OpenMP limits after starting the video thread or draining its work.
 */
static void video_thread_configure_openmp(struct advance_video_context* context)
{
	int budget = context->state.thread_omp_budget;
	int emu_threads = budget;
	int async_threads = budget;
	int video_threads = budget;

	/* With SMP disabled the video thread finishes each frame before emulation resumes. */
	if (context->config.smp_flag) {
		/*
		 * Reserve one calling thread for the emulation and one for the video.
		 * Parallel 3D rendering takes longer than the blit, so give its drivers
		 * all spare workers, in the thread that renders. Apple II hi-res also
		 * uses emulation workers. Give other drivers' spare workers to the
		 * blitter.
		 */
		int workers = budget > 1 ? budget - 2 : 0;
		adv_bool emu_flag = context->state.thread_emu_omp_preferred;
		adv_bool async_flag = context->state.thread_async_omp_preferred;
		emu_threads = emu_flag ? 1 + workers : 1;
		async_threads = async_flag ? 1 + workers : 1;
		video_threads = emu_flag || async_flag ? 1 : 1 + workers;
	}

	pthread_mutex_lock(&context->state.thread_video_mutex);
	context->state.thread_emu_omp_threads = emu_threads;
	context->state.thread_async_omp_threads = async_threads;
	context->state.thread_video_omp_threads = video_threads;
	pthread_mutex_unlock(&context->state.thread_video_mutex);

	omp_set_num_threads(emu_threads);
	log_std(("osd: OpenMP threads emulation %d, async %d, video %d\n", emu_threads, async_threads, video_threads));
}
#endif

/**
 * Enable the async thread in SMP mode.
 * The async thread renders the polygons queued by the emulation thread, with
 * its own OpenMP team, while the emulation thread continues.
 */
static void video_thread_configure_async(struct advance_video_context* context)
{
	int threads = 1;

#ifdef _OPENMP
	threads = context->state.thread_async_omp_threads;
#endif

	advance_async_configure(context->config.smp_flag, threads);
}

/**
 * Main video thread function.
 */
static void* video_thread(void* void_context)
{
	struct advance_video_context* context = &CONTEXT.video;
	struct advance_sound_context* sound_context = &CONTEXT.sound;
	struct advance_estimate_context* estimate_context = &CONTEXT.estimate;
	struct advance_record_context* record_context = &CONTEXT.record;
	struct advance_ui_context* ui_context = &CONTEXT.ui;
	struct advance_safequit_context* safequit_context = &CONTEXT.safequit;
#ifdef _OPENMP
	int omp_threads = 0;
#endif

	log_std(("advance:thread: thread start\n"));

	pthread_mutex_lock(&context->state.thread_video_mutex);

	while (1) {
		adv_bool exit;
		int ready;

		log_debug(("advance:thread: wait start\n"));

		/* wait for the start notification */
		while (!context->state.thread_state_ready_flag && !context->state.thread_exit_flag) {
			pthread_cond_wait(&context->state.thread_video_cond, &context->state.thread_video_mutex);
		}

		log_debug(("advance:thread: wakeup\n"));

		exit = context->state.thread_exit_flag;
		ready = context->state.thread_state_ready_flag;

#ifdef _OPENMP
		if (omp_threads != context->state.thread_video_omp_threads) {
			omp_threads = context->state.thread_video_omp_threads;
			omp_set_num_threads(omp_threads);
		}
#endif

		/* now we can start to draw outside the lock */
		pthread_mutex_unlock(&context->state.thread_video_mutex);

		/* check for exit */
		if (exit) {
			break;
		}

		if (ready == THREAD_FRAME) {
			log_debug(("advance:thread: frame\n"));
			/* update the frame */
			video_frame_update_now(
				context,
				sound_context,
				estimate_context,
				record_context,
				ui_context,
				safequit_context,
				context->state.thread_state_game,
				context->state.thread_state_debug,
				context->state.thread_state_debug_palette,
				context->state.thread_state_debug_palette_size,
				context->state.thread_state_led,
				context->state.thread_state_input,
				context->state.thread_state_sample_buffer,
				context->state.thread_state_sample_count,
				context->state.thread_state_sample_recount,
				context->state.thread_state_skip_flag
			);
		} else if (ready == THREAD_DONE) {
			log_debug(("advance:thread: done\n"));
			vidmode_done(context, context->state.thread_arg_bool);
		} else if (ready == THREAD_UPDATE) {
			log_debug(("advance:thread: update\n"));
			context->state.thread_arg_result = vidmode_update(context, context->state.thread_arg_mode, context->state.thread_arg_bool);
		} else if (ready == THREAD_FUNCTION) {
			log_debug(("advance:thread: function\n"));
			context->state.thread_arg_function(context->state.thread_arg_data);
		}

		log_debug(("advance:thread: signal stop\n"));

		pthread_mutex_lock(&context->state.thread_video_mutex);

		/* notify that the data was used, and a new one can be setup */
		context->state.thread_state_ready_flag = 0;

		/* wakeup the main thread, signalign that the draw finished */
		pthread_cond_signal(&context->state.thread_video_cond);
	}

	pthread_exit(0);
	return 0;
}
#endif

/**
 * Set a new video configuration.
 * If the configuration is invalid the previous one is restored.
 */
void advance_video_reconfigure(struct advance_video_context* context, struct advance_video_config_context* config)
{
	struct advance_video_config_context old_config;

	/* save the old configuration */
	old_config = context->config;

	/* wait for the video thread before changing the config */
	advance_video_thread_wait(context);
	context->config = *config;

	log_std(("emu:video: select mode %s\n", context->config.resolution_buffer));

	/* update all the complete state, the configuration is choosen by the name */
	if (advance_video_mode_update(context) != 0) {
		/* it fails in some strange conditions, generally when a not supported feature is used */
		/* for example if a interlaced mode is requested and the lower driver refuses to use it */

		/* restore the config */
		context->config = old_config;

		log_std(("emu:video: retrying old config\n"));

		if (advance_video_mode_update(context) != 0) {
			/* if something go wrong abort */
			log_std(("emu:video: video_reconfigure() failed\n"));
			target_err("Unexpected error changing video options.\n");
			abort();
		}
	}

#ifdef USE_SMP
	if (old_config.smp_flag != context->config.smp_flag) {
#ifdef _OPENMP
		video_thread_configure_openmp(context);
#endif
		video_thread_configure_async(context);
	}
#endif
}

/***************************************************************************/
/* OSD */

void osd_stretch_palett16to32(void* dst, unsigned dst_dx, unsigned dst_dy, unsigned dst_dw, const void* src, unsigned src_dx, unsigned src_dy, int src_dw, const UINT32* palette)
{
	struct video_pipeline_struct pipeline;
	struct advance_video_context* context = &CONTEXT.video;
	adv_color_def def = adv_png_color_def(4);
	unsigned combine = context->config.combine;

	if (combine == COMBINE_AUTO)
		combine = context->config.combine_max;

	switch (combine) {
	case COMBINE_MEAN :
		combine = VIDEO_COMBINE_Y_MEAN | VIDEO_COMBINE_X_MEAN;
		break;
	case COMBINE_FILTER :
		combine = VIDEO_COMBINE_Y_FILTER | VIDEO_COMBINE_X_FILTER;
		break;
	case COMBINE_SCALEX :
		combine = VIDEO_COMBINE_Y_SCALEX;
		break;
	case COMBINE_SCALEK :
		combine = VIDEO_COMBINE_Y_SCALEK;
		break;
	case COMBINE_XBR :
		combine = VIDEO_COMBINE_Y_XBR;
		break;
	case COMBINE_XBRZ :
		combine = VIDEO_COMBINE_Y_XBRZ;
		break;
	default :
		combine = VIDEO_COMBINE_Y_NONE;
		break;
	}

	video_pipeline_init(&pipeline);

	video_pipeline_target(&pipeline, dst, dst_dw, video_color_def());

	video_pipeline_palette16(&pipeline, dst_dx, dst_dy, src_dx, src_dy, src_dw, 2, 0, 0, palette, combine);

	video_pipeline_blit(&pipeline, 0, 0, src);

	video_pipeline_done(&pipeline);
}

void osd_stretch_32to32(void* dst, unsigned dst_dx, unsigned dst_dy, unsigned dst_dw, const void* src, unsigned src_dx, unsigned src_dy, int src_dw)
{
	struct video_pipeline_struct pipeline;
	struct advance_video_context* context = &CONTEXT.video;
	adv_color_def def = adv_png_color_def(4);
	unsigned combine = context->config.combine;

	if (combine == COMBINE_AUTO)
		combine = context->config.combine_max;

	switch (combine) {
	case COMBINE_MEAN :
		combine = VIDEO_COMBINE_Y_MEAN | VIDEO_COMBINE_X_MEAN;
		break;
	case COMBINE_FILTER :
		combine = VIDEO_COMBINE_Y_FILTER | VIDEO_COMBINE_X_FILTER;
		break;
	case COMBINE_SCALEX :
		combine = VIDEO_COMBINE_Y_SCALEX;
		break;
	case COMBINE_SCALEK :
		combine = VIDEO_COMBINE_Y_SCALEK;
		break;
	case COMBINE_XBR :
		combine = VIDEO_COMBINE_Y_XBR;
		break;
	case COMBINE_XBRZ :
		combine = VIDEO_COMBINE_Y_XBRZ;
		break;
	default :
		combine = VIDEO_COMBINE_Y_NONE;
		break;
	}

	video_pipeline_init(&pipeline);

	video_pipeline_target(&pipeline, dst, dst_dw, video_color_def());

	video_pipeline_direct(&pipeline, dst_dx, dst_dy, src_dx, src_dy, src_dw, 4, def, combine);

	video_pipeline_blit(&pipeline, 0, 0, src);

	video_pipeline_done(&pipeline);
}

#if defined(USE_SMP) && defined(_OPENMP)
/**
 * Drivers that parallelize the rendering with OpenMP, and in which thread.
 * The ones not listed have only the blit to parallelize.
 */
static const struct {
	const char* name;
	adv_bool emu_flag; /**< In the emulation thread, that waits for the completion. */
	adv_bool async_flag; /**< In the async thread, with osd_async_run(). */
} VIDEO_OPENMP_DRIVER[] = {
	{ "apple2.c", 1, 0 },
	{ "apple2gs.c", 1, 0 },
	{ "dc_atomiswave.c", 0, 1 },
	{ "dc_naomi.c", 0, 1 },
	{ "dc_segasp.c", 0, 1 },
	{ "gaelco3d.c", 0, 1 },
	{ "gticlub.c", 1, 1 }, /* K001005 in the emulation, Voodoo in the async thread */
	{ "hikaru.c", 0, 1 },
	{ "hng64.c", 0, 1 },
	{ "hornet.c", 0, 1 },
	{ "iteagle.c", 0, 1 },
	{ "konamim2.c", 1, 0 },
	{ "midzeus.c", 1, 0 },
	{ "model2.c", 0, 1 },
	{ "model3.c", 0, 1 },
	{ "namcops2.c", 0, 1 },
	{ "namcos22.c", 0, 1 },
	{ "nwk-tr.c", 0, 1 },
	{ "seattle.c", 0, 1 },
	{ "vegas.c", 0, 1 },
	{ "viper.c", 0, 1 },
	{ "y2.c", 0, 1 },
	{ "zr107.c", 1, 0 },
	{ 0, 0, 0 }
};

/**
 * Select the threads that get the spare OpenMP workers.
 */
static void video_thread_openmp_select(struct advance_video_context* context, const char* driver_source)
{
	unsigned i;
	const char* driver = strrchr(driver_source, '/');
	if (!driver)
		driver = strrchr(driver_source, '\\');
	if (!driver)
		driver = strrchr(driver_source, ':');
	driver = driver ? driver + 1 : driver_source;

	for (i = 0; VIDEO_OPENMP_DRIVER[i].name; ++i)
		if (strcmp(driver, VIDEO_OPENMP_DRIVER[i].name) == 0)
			break;

	context->state.thread_emu_omp_preferred = VIDEO_OPENMP_DRIVER[i].emu_flag;
	context->state.thread_async_omp_preferred = VIDEO_OPENMP_DRIVER[i].async_flag;
}
#endif

/**
 * Initialize and start the video thread.
 */
int osd2_thread_init(const char* driver_source)
{
#ifdef USE_SMP
	struct advance_video_context* context = &CONTEXT.video;
#ifdef _OPENMP
	context->state.thread_omp_budget = omp_get_max_threads();
	video_thread_openmp_select(context, driver_source);
#endif

	log_std(("osd: osd2_thread_init\n"));

	context->state.thread_exit_flag = 0;
	context->state.thread_state_ready_flag = 0;
	context->state.thread_state_game = 0;
	context->state.thread_state_game_copy = 0;
	context->state.game_bitmap_wait = 0;
	context->state.game_bitmap_wait_flag = 0;
	context->state.thread_state_led = 0;
	context->state.thread_state_input = 0;
	context->state.thread_state_sample_count = 0;
	context->state.thread_state_sample_max = 0;
	context->state.thread_state_sample_buffer = 0;
	context->state.thread_state_skip_flag = 0;
	if (pthread_mutex_init(&context->state.thread_video_mutex, NULL) != 0) {
		log_std(("ERROR:advance: error calling pthread_mutex_init()\n"));
		target_err("Error initializing the thread system.\n");
		return -1;
	}
	if (pthread_cond_init(&context->state.thread_video_cond, NULL) != 0) {
		log_std(("ERROR:advance: error calling pthread_cond_init()\n"));
		target_err("Error initializing the thread system.\n");
		return -1;
	}
	log_std(("advance:thread: create\n"));
	if (pthread_create(&context->state.thread_id, NULL, video_thread, NULL) != 0) {
		log_std(("ERROR:advance: error calling pthread_create()\n"));
		target_err("Error initializing the thread system.\n");
		return -1;
	}
#ifdef _OPENMP
	video_thread_configure_openmp(context);
#endif

	if (advance_async_init() != 0) {
		target_err("Error initializing the thread system.\n");
		return -1;
	}
	video_thread_configure_async(context);
#endif

#if !defined(USE_SMP) || !defined(_OPENMP)
	(void)driver_source;
#endif

	return 0;
}

/**
 * Terminate and deallocate the video thread.
 */
void osd2_thread_done(void)
{
#ifdef USE_SMP
	struct advance_video_context* context = &CONTEXT.video;

	log_std(("osd: osd2_thread_done\n"));

	/* complete the queued rendering, the next runs immediately */
	advance_async_done();

	advance_video_thread_wait(context);

	log_std(("advance:thread: exit signal\n"));
	pthread_mutex_lock(&context->state.thread_video_mutex);
	context->state.thread_exit_flag = 1;
	pthread_cond_signal(&context->state.thread_video_cond);
	pthread_mutex_unlock(&context->state.thread_video_mutex);

	log_std(("advance:thread: join\n"));
	pthread_join(context->state.thread_id, NULL);

	log_std(("advance:thread: exit\n"));
	video_thread_bitmap_free(context->state.thread_state_game_copy);
	free(context->state.thread_state_sample_buffer);
	pthread_cond_destroy(&context->state.thread_video_cond);
	pthread_mutex_destroy(&context->state.thread_video_mutex);

#ifdef _OPENMP
	omp_set_num_threads(context->state.thread_omp_budget);
#endif

	log_std(("advance:thread: done\n"));
#endif
}

int osd2_video_init(struct osd_video_option* req)
{
	struct advance_video_context* context = &CONTEXT.video;
	struct advance_input_context* input_context = &CONTEXT.input;

	log_std(("osd: osd2_video_init\n"));

	log_std(("osd: area_size_x %d, area_size_y %d\n", req->area_size_x, req->area_size_y));
	log_std(("osd: used_size_x %d, used_size_y %d, used_pos_x %d, used_pos_y %d\n", req->used_size_x, req->used_size_y, req->used_pos_x, req->used_pos_y));
	log_std(("osd: aspect_x %d, aspect_y %d\n", req->aspect_x, req->aspect_y));
	log_std(("osd: bits_per_pixel %d, rgb_flag %d, colors %d\n", req->bits_per_pixel, req->rgb_flag, req->colors));
	log_std(("osd: vector_flag %d\n", req->vector_flag));
	log_std(("osd: fps %g\n", req->fps));

	if (advance_video_mode_init(context, req) != 0) {
		target_err("%s\n", error_get());
		return -1;
	}

	hardware_script_start(HARDWARE_SCRIPT_VIDEO);

	/* enable the keyboard input. It must be done after the video mode set. */
	if (keyb_enable(1) != 0) {
		goto err;
	}

	if (mouseb_enable() != 0) {
		keyb_disable();
		goto err;
	}

	if (joystickb_enable() != 0) {
		mouseb_disable();
		keyb_disable();
		goto err;
	}

	return 0;

err:
	context->config.restore_flag = 1; /* force a video mode restore */

	advance_video_mode_done(context);
	target_err("%s\n", error_get());
	return -1;
}

void osd2_video_done(void)
{
	struct advance_video_context* context = &CONTEXT.video;
	struct advance_input_context* input_context = &CONTEXT.input;

	log_std(("osd: osd2_video_done\n"));

	hardware_script_terminate(HARDWARE_SCRIPT_PLAY);
	hardware_script_terminate(HARDWARE_SCRIPT_EMULATION);
	hardware_script_terminate(HARDWARE_SCRIPT_VIDEO);

	joystickb_disable();
	mouseb_disable();
	keyb_disable();

	/* wait for thread end, before resetting the video mode */
	advance_video_thread_wait(context);

	advance_video_mode_done(context);

	/* print the speed measure, if not already reported by interval */
	if (context->state.measure_flag
		&& context->config.measure_step == 0
		&& context->state.measure_stop > context->state.measure_start) {
		double elapsed = (double)(context->state.measure_stop - context->state.measure_start) / TARGET_CLOCKS_PER_SEC;
		target_out("Average speed: %.2f%%\n", context->state.measure_emu_elapsed / elapsed * 100.0);
		target_out("Elapsed seconds: %.2f\n", elapsed);
	}
	if (CONTEXT.record.config.debug_exit != 0
		&& CONTEXT.record.state.debug_time_start != 0
		&& CONTEXT.record.state.debug_time_stop > CONTEXT.record.state.debug_time_start) {
		double elapsed = (double)(CONTEXT.record.state.debug_time_stop - CONTEXT.record.state.debug_time_start) / TARGET_CLOCKS_PER_SEC;
		target_out("Emulation time: %.6f s (%u frames, %.2f FPS)\n", elapsed,
			CONTEXT.record.state.debug_frame_counter, CONTEXT.record.state.debug_frame_counter / elapsed);
	}
}

void osd2_area(unsigned x1, unsigned y1, unsigned x2, unsigned y2)
{
	struct advance_video_context* context = &CONTEXT.video;
	unsigned pos_x;
	unsigned pos_y;
	unsigned size_x;
	unsigned size_y;

	log_std(("osd: osd2_area(%d, %d, %d, %d)\n", x1, y1, x2, y2));

	/*
	 * This is called from the emulation thread before the next frame is
	 * signaled, while the video thread may still be drawing the previous
	 * frame with the current blit pipeline. Changing the visible area
	 * destroys that pipeline, so wait for the video thread first, otherwise
	 * it calls freed stage functions (crash seen with System 32 jpark,
	 * which changes the visible area while running).
	 */
	advance_video_thread_wait(context);

	pos_x = x1;
	pos_y = y1;
	size_x = x2 - x1 + 1;
	size_y = y2 - y1 + 1;

	/* set the correct blit orientation */
	if (context->config.blit_orientation & OSD_ORIENTATION_SWAP_XY) {
		SWAP(unsigned, pos_x, pos_y);
		SWAP(unsigned, size_x, size_y);
	}

	if (size_x != context->state.game_used_size_x
		|| size_y != context->state.game_used_size_y) {
		log_std(("ERROR:emu:video: change in the game area size. From %dx%d to %dx%d\n", context->state.game_used_size_x, context->state.game_used_size_y, size_x, size_y));
	}

	context->state.game_used_pos_x = pos_x;
	context->state.game_used_pos_y = pos_y;
	context->state.game_used_size_x = size_x;
	context->state.game_used_size_y = size_y;

	/* recompute the scale factor on game size change (you can test it with the game ehrgeiz) */
	advance_video_update_visible(context, &context->state.crtc_effective);
	advance_video_update_effect(context);

	/* recenter */
	advance_video_update_pan(context);

	/* on size change the pipeline must be recomputed */
	advance_video_invalidate_pipeline(context);
}

void osd2_palette(const osd_mask_t* mask, const osd_rgb_t* palette, unsigned size)
{
	struct advance_video_context* context = &CONTEXT.video;
	unsigned dirty_size;
	unsigned i;

	log_debug(("osd: osd2_palette(size:%d)\n", size));

	if (context->state.game_rgb_flag) {
		log_debug(("WARNING:emu:video: no palette because the game is in RGB mode\n"));
		return;
	}

	dirty_size = (size + osd_mask_size - 1) / osd_mask_size;

	if (size > context->state.palette_total || dirty_size > context->state.palette_dirty_total) {
		log_std(("ERROR:emu:video: invalid palette access, size:%d, total:%d, dirty_size:%d, total:%d\n", size, context->state.palette_total, dirty_size, context->state.palette_dirty_total));
		if (size > context->state.palette_total) {
			size = context->state.palette_total;
			dirty_size = (size + osd_mask_size - 1) / osd_mask_size;
			log_std(("WARNING:emu:video: invalid palette access, adjusting to size:%d, dirty_size:%d\n", size, dirty_size));
		} else {
			return;
		}
	}

	if (size > context->state.palette_total || dirty_size > context->state.palette_dirty_total) {
		log_std(("ERROR:emu:video: invalid palette access, second try, size:%d, total:%d, dirty_size:%d, total:%d\n", size, context->state.palette_total, dirty_size, context->state.palette_dirty_total));
		return;
	}

	context->state.palette_dirty_flag = 1;
	for (i = 0; i < size; ++i) {
		context->state.palette_map[i].red = osd_rgb_red(palette[i]);
		context->state.palette_map[i].green = osd_rgb_green(palette[i]);
		context->state.palette_map[i].blue = osd_rgb_blue(palette[i]);
	}

	if (dirty_size > 0 && dirty_size == context->state.palette_dirty_total) {
		/* the last element must be masked */
		for (i = 0; i < dirty_size - 1; ++i) {
			context->state.palette_dirty_map[i] |= mask[i];
		}
		context->state.palette_dirty_map[i] |= mask[i] & context->state.palette_dirty_mask;
	} else {
		for (i = 0; i < dirty_size; ++i) {
			context->state.palette_dirty_map[i] |= mask[i];
		}
	}
}

void osd2_video_pause(int pause)
{
	struct advance_video_context* context = &CONTEXT.video;

	log_std(("osd: osd2_video_pause(paused:%d)\n", pause));

	context->state.pause_flag = pause != 0;
}

void osd_reset(void)
{
	struct advance_video_context* context = &CONTEXT.video;

	log_std(("osd: osd_reset()\n"));

	hardware_script_terminate(HARDWARE_SCRIPT_PLAY);
	hardware_script_terminate(HARDWARE_SCRIPT_EMULATION);

	context->state.frame_counter = 0;

	/* initialize the fastest state */
	context->state.fastest_limit = context->config.fastest_time * context->state.game_fps;
	/* with the remote control the speed depends only on its commands */
	context->state.fastest_flag = context->state.fastest_limit != 0 && !advance_remote_is_active();

	/* initialize the measure state */
	context->state.measure_flag = context->config.measure_time != 0;
	if (context->state.measure_flag)
		context->state.measure_emu_start = mame_emulated_time();
	context->state.measure_stop = 0;
	context->state.measure_start = target_clock();
	context->state.measure_step_label = 0;
	context->state.measure_step_emu = 0;
	context->state.measure_step_clock = context->state.measure_start;
	/* Keep frame-limited timing continuous across resets, like its frame counter. */
	if (CONTEXT.record.config.debug_exit != 0 && CONTEXT.record.state.debug_time_start == 0)
		CONTEXT.record.state.debug_time_start = context->state.measure_start;

	advance_video_update_skip(context);
	advance_video_update_sync(context);

	hardware_script_start(HARDWARE_SCRIPT_EMULATION);

	/* if not in "fastest" mode, the playing is already started */
	if (!context->state.fastest_flag || context->state.measure_flag)
		hardware_script_start(HARDWARE_SCRIPT_PLAY);
}

void osd2_debugger_focus(int debugger_has_focus)
{
	struct advance_video_context* context = &CONTEXT.video;

	log_std(("osd: osd_debugger_focus(debugger_has_focus:%d)\n", debugger_has_focus));

	/* finish the previous frame before changing which bitmap the worker draws */
	advance_video_thread_wait(context);
	context->state.debugger_flag = debugger_has_focus;

	if (!context->config.bench_emu_flag)
		advance_video_invalidate_screen(context);
}

int osd_skip_this_frame(void)
{
	struct advance_video_context* context = &CONTEXT.video;
	/* a breakpoint needs a complete bitmap, including the copy for the video thread */
	if (context->state.debugger_flag || CONTEXT.record.state.debug_break_pending)
		return 0;
	else
		return context->state.skip_flag;
}

static int int_compare(const void* void_a, const void* void_b)
{
	int* a = (int*)void_a;
	int* b = (int*)void_b;
	if (*a < *b)
		return -1;
	if (*a > *b)
		return 1;
	return 0;
}

/** Number of steps, and maximum correction allowed, for small latency errors. */
#define AUDIOVIDEO_NEAR_STEP_COUNT 16

/** Number of frames on which distribute the latency error. */
#define AUDIOVIDEO_DISTRIBUTE_COUNT 4

/**
 * Number of frames on which distribute the big latency errors at normal speed.
 * The correction accumulates frame after frame on the buffer level, and it's
 * computed from the median of the last AUDIOVIDEO_MEASURE_MAX errors, that follows
 * a change with a delay of about AUDIOVIDEO_MEASURE_MAX / 2 + 1 frames.
 * Such loop with delay D is stable only with a gain lower than about 1.5 / D,
 * and a higher gain results in a permanent oscillation of the audio speed.
 */
#define AUDIOVIDEO_MEDIAN_DISTRIBUTE_COUNT 16

static int video_audio_adjust(struct advance_video_context* context, unsigned sample_count, int* sample_recount_out)
{
	/* current error of video/sound syncronization */
	int latency_diff;

	/* effective number of sound samples to output */
	int sample_recount;

	unsigned i;
	int sample_limit;
	int latency_limit;

	adv_bool normal_speed = video_is_normal_speed(context);

	/* store the current audio video syncronization error measured in sound samples */
	context->state.av_sync_map[context->state.av_sync_mac] = __atomic_load_n(&context->state.latency_diff, __ATOMIC_SEQ_CST);

	/* move the position on the circular buffer */
	if (context->state.av_sync_mac == AUDIOVIDEO_MEASURE_MAX - 1)
		context->state.av_sync_mac = 0;
	else
		++context->state.av_sync_mac;

	/* get the latency limit, the computation is different if the error */
	/* is bigger or lower than the limit */
	latency_limit = advance_sound_latency(&CONTEXT.sound, 0) / 2;

	/* with a small sound_latency the limit becomes smaller than the measure */
	/* noise, given by the period granularity of the sound buffer and by the timer */
	/* jitter, and the error would always be handled as a big one. */
	/* It also must not be lower than AUDIOVIDEO_NEAR_STEP_COUNT to avoid */
	/* a division by zero in the small error correction. */
	/* The same limit is used by advance_sound_latency_fill() */
	sample_limit = sample_count;
	if (sample_limit < AUDIOVIDEO_NEAR_STEP_COUNT)
		sample_limit = AUDIOVIDEO_NEAR_STEP_COUNT;
	if (latency_limit < sample_limit)
		latency_limit = sample_limit;

	if (normal_speed) {
		int latency_median;

		/* latency errors sorted */
		int median_map[AUDIOVIDEO_MEASURE_MAX];

		/* sort the last errors values */
		for (i = 0; i < AUDIOVIDEO_MEASURE_MAX; ++i) {
			median_map[i] = context->state.av_sync_map[i];
		}
		qsort(median_map, AUDIOVIDEO_MEASURE_MAX, sizeof(median_map[0]), int_compare);

		/* get the median value from the most recent errors */
		latency_median = median_map[AUDIOVIDEO_MEASURE_MAX / 2];

		/* if playing at normal speed */
		if (latency_median >= -latency_limit && latency_median <= latency_limit) {
			/* if the error is small (in the latency_limit), use a small correction */
			latency_diff = latency_median / (latency_limit / AUDIOVIDEO_NEAR_STEP_COUNT);
		} else if (latency_median > latency_limit) {
			/* if the error is big, use a stronger correction */
			latency_diff = AUDIOVIDEO_NEAR_STEP_COUNT + (latency_median - latency_limit) / AUDIOVIDEO_MEDIAN_DISTRIBUTE_COUNT;
		} else {
			latency_diff = -AUDIOVIDEO_NEAR_STEP_COUNT + (latency_median + latency_limit) / AUDIOVIDEO_MEDIAN_DISTRIBUTE_COUNT;
		}

		if (latency_diff <= -AUDIOVIDEO_NEAR_STEP_COUNT || latency_diff >= AUDIOVIDEO_NEAR_STEP_COUNT) {
			/* report the big error */
			log_std(("ERROR:emu:video: audio/video syncronization correction of %d samples. Try increasing the 'sound_latency' option.\n", latency_diff));
		} else if (latency_diff <= -3 || latency_diff >= 3) {
			/* report the error, an error of 1,2 samples is the normal condition */
			log_std(("emu:video: audio/video syncronization correction of %d samples\n", latency_diff));
		}
	} else {
		/* adjust without any check on sound distortion */
		latency_diff = context->state.latency_diff / AUDIOVIDEO_DISTRIBUTE_COUNT;
	}

	if (context->config.record_speed_flag) {
		sample_recount = (unsigned)((double)sample_count / context->config.fps_speed_factor + 0.5);
		latency_diff = 0;
	} else if (context->config.internalresample_flag) {
		sample_recount = sample_count - latency_diff;

		/* lower limit of number of samples */
		sample_limit = sample_count / 32;
		if (sample_limit < 16)
			sample_limit = 16;

		/* correction for a generic sound buffer underflow. */
		/* generally happen that the DMA buffer underflow, */
		/* reporting a fill state instead of an empty one. */
		if (sample_recount < sample_limit) {
			log_std(("WARNING:emu:video: too few sound samples %d adjusted to %d\n", sample_recount, sample_limit));
			sample_recount = sample_limit;
		}

		/* ask always at the core to use the nominal sample rate */
		latency_diff = 0;
	} else {
		/* ask the MAME core to adjust the number of generated samples */
		if (advance_record_sound_is_active(&CONTEXT.record)) {
			/* if recording is active doesn't skip any samples */
			latency_diff = 0;
		}

		sample_recount = sample_count;
	}

	if (context->config.rawsound_flag) {
		sample_recount = sample_count;
		latency_diff = 0;
	}

	*sample_recount_out = sample_recount;
	return latency_diff;
}

/**
 * Wait until the video thread stops reading a game bitmap shared with the emulation.
 * The emulation is going to write into it. The wait is not emulation time.
 */
void osd2_game_bitmap_wait(void)
{
#ifdef USE_SMP
	double start = advance_timer();
	double wait;

	advance_video_thread_wait(&CONTEXT.video);
	wait = advance_timer() - start;
	advance_estimate_mame_exclude(&CONTEXT.estimate, wait);
	CONTEXT.video.state.game_bitmap_wait += wait;
	CONTEXT.video.state.game_bitmap_wait_flag = 1;
#endif
}

/**
 * Run a function in the video thread, and wait for its completion.
 * The video thread must be idle.
 */
void osd2_video_thread_run(void (*function)(void* arg), void* arg)
{
#ifdef USE_SMP
	CONTEXT.video.state.thread_arg_function = function;
	CONTEXT.video.state.thread_arg_data = arg;

	advance_video_thread_signal(&CONTEXT.video, THREAD_FUNCTION);

	osd2_game_bitmap_wait();
#else
	function(arg);
#endif
}

int osd2_frame(const struct osd_bitmap* game, adv_bool game_shared, unsigned game_async, const struct osd_bitmap* debug, const osd_rgb_t* debug_palette, unsigned debug_palette_size, unsigned led, unsigned input, const short* sample_buffer, unsigned sample_count, unsigned knocker)
{
	struct advance_video_context* context = &CONTEXT.video;
	adv_bool skip_flag = osd_skip_this_frame();
	adv_bool diagnostic_flag = context->state.skip_diagnostic_flag;
	int latency_diff = 0;
	int sample_recount = sample_count;

	if (advance_remote_is_active()) {
		advance_video_thread_wait(context);
		advance_remote_frame();
	}

	/*
	 * Keep emulation and input running while bypassing output and its synchronization.
	 * The check of the save states reads the bitmap of the game before the output.
	 */
	if (context->config.bench_emu_flag
		|| advance_remote_is_hidden()
		|| (CONTEXT.record.config.debug_state != 0 && CONTEXT.record.config.debug_snap_step == 0)) {
		video_command(context, &CONTEXT.estimate, &CONTEXT.safequit, &CONTEXT.ui, CONTEXT.cfg, led, input, skip_flag, knocker);
		advance_input_update(&CONTEXT.input, &CONTEXT.safequit, context->state.pause_flag);
		advance_async_join(game_async);
		advance_video_frame(context, &CONTEXT.record, &CONTEXT.ui, game, debug, debug_palette, debug_palette_size, skip_flag);
		return 0;
	}

	/* the audio error is atomic, read it without waiting as before */
	if (!context->config.measure_time)
		latency_diff = video_audio_adjust(context, sample_count, &sample_recount);

	/*
	 * Timestamp emulation before waiting so a slow renderer isn't charged to MAME.
	 * Wait before any command because the sync and skip state that
	 * video_command can reset is still in use by the video thread.
	 * The wait also lets the VSync window and the frameskip decision see the
	 * complete previous sample, especially after an isolated diagnostic skip.
	 * Keep the current frame's flags as the decision schedules the next frame.
	 */
	advance_estimate_frame(&CONTEXT.estimate);
	advance_estimate_wait(&CONTEXT.estimate, advance_async_wait_take(), context->state.game_bitmap_wait);
	context->state.game_bitmap_wait = 0;
	advance_video_thread_wait(context);

	/* update the global info */
	video_command(&CONTEXT.video, &CONTEXT.estimate, &CONTEXT.safequit, &CONTEXT.ui, CONTEXT.cfg, led, input, skip_flag, knocker);
	/* the debugger can take focus on a frame already scheduled for skipping */
	if (context->state.debugger_flag)
		skip_flag = 0;
	advance_input_update(&CONTEXT.input, &CONTEXT.safequit, CONTEXT.video.state.pause_flag);

	advance_video_vsync_update(context, &CONTEXT.estimate);
	advance_video_skip(context, &CONTEXT.estimate, &CONTEXT.record);
	advance_estimate_mame_end(&CONTEXT.estimate, skip_flag, diagnostic_flag);

	/* prepare the frame */
	video_frame_prepare(&CONTEXT.video, &CONTEXT.sound, &CONTEXT.estimate, game, game_shared, game_async, debug, debug_palette, debug_palette_size, led, input, sample_buffer, sample_count, sample_recount, skip_flag);

	/* update the local info */
	video_frame_update(&CONTEXT.video, &CONTEXT.sound, &CONTEXT.estimate, &CONTEXT.record, &CONTEXT.ui, &CONTEXT.safequit, game, debug, debug_palette, debug_palette_size, led, input, sample_buffer, sample_count, sample_recount, skip_flag);

	/* estimate the time */
	advance_estimate_mame_begin(&CONTEXT.estimate);

	return latency_diff;
}

/***************************************************************************/
/* Init/Done/Load */

/* Adjust the orientation with the requested rol/ror/flipx/flipy operations */
static unsigned video_orientation_compute(unsigned orientation, adv_bool rol, adv_bool ror, adv_bool flipx, adv_bool flipy)
{
	if (ror) {
		/* if only one of the components is inverted, switch them */
		if ((orientation & OSD_ORIENTATION_ROT180) == OSD_ORIENTATION_FLIP_X || (orientation & OSD_ORIENTATION_ROT180) == OSD_ORIENTATION_FLIP_Y)
			orientation ^= OSD_ORIENTATION_ROT180;
		orientation ^= OSD_ORIENTATION_ROT90;
	}

	if (rol) {
		/* if only one of the components is inverted, switch them */
		if ((orientation & OSD_ORIENTATION_ROT180) == OSD_ORIENTATION_FLIP_X || (orientation & OSD_ORIENTATION_ROT180) == OSD_ORIENTATION_FLIP_Y)
			orientation ^= OSD_ORIENTATION_ROT180;
		orientation ^= OSD_ORIENTATION_ROT270;
	}

	if (flipx) {
		orientation ^= OSD_ORIENTATION_FLIP_X;
	}

	if (flipy) {
		orientation ^= OSD_ORIENTATION_FLIP_Y;
	}

	return orientation;
}

/***************************************************************************/
/* Config */

static adv_conf_enum_int OPTION_RESIZE[] = {
	{ "none", STRETCH_NONE },
	{ "integer", STRETCH_INTEGER_XY },
	{ "fractional", STRETCH_FRACTIONAL_XY },
	{ "mixed", STRETCH_INTEGER_X_FRACTIONAL_Y }
};

static adv_conf_enum_int OPTION_RESIZEEFFECT[] = {
	{ "auto", COMBINE_AUTO },
	{ "none", COMBINE_NONE },
	{ "max", COMBINE_MAXMIN },
	{ "mean", COMBINE_MEAN },
	{ "filter", COMBINE_FILTER },
	{ "scalex", COMBINE_SCALEX },
	{ "scalek", COMBINE_SCALEK },
	{ "hq", COMBINE_XBR }, /* deprecated hq effect */
	{ "xbr", COMBINE_XBR },
	{ "xbrz", COMBINE_XBRZ }
};

static adv_conf_enum_int OPTION_ADJUST[] = {
	{ "none", ADJUST_NONE },
	{ "x", ADJUST_ADJUST_X },
	{ "clock", ADJUST_ADJUST_CLOCK },
	{ "xclock", ADJUST_ADJUST_X | ADJUST_ADJUST_CLOCK },
	{ "generate_exact", ADJUST_GENERATE | ADJUST_ADJUST_X },
	{ "generate_y", ADJUST_GENERATE | ADJUST_ADJUST_X | ADJUST_ADJUST_Y },
	{ "generate_clock", ADJUST_GENERATE | ADJUST_ADJUST_X | ADJUST_ADJUST_CLOCK },
	{ "generate_yclock", ADJUST_GENERATE | ADJUST_ADJUST_X | ADJUST_ADJUST_Y | ADJUST_ADJUST_CLOCK | ADJUST_FAVORITE_SIZE_OVER_CLOCK },
	{ "generate_clocky", ADJUST_GENERATE | ADJUST_ADJUST_X | ADJUST_ADJUST_Y | ADJUST_ADJUST_CLOCK }
};

static adv_conf_enum_int OPTION_MAGNIFY[] = {
	{ "auto", 0 },
	{ "1", 1 },
	{ "2", 2 },
	{ "3", 3 },
	{ "4", 4 },
	{ "screen", MAGNIFY_SCREEN }
};

static adv_conf_enum_int OPTION_RESAMPLE[] = {
	{ "auto", -1 },
	{ "emulation", 0 },
	{ "internal", 1 }
};

static adv_conf_enum_int OPTION_RGBEFFECT[] = {
	{ "none", EFFECT_NONE },
	{ "triad3dot", EFFECT_RGB_TRIAD3PIX },
	{ "triad6dot", EFFECT_RGB_TRIAD6PIX },
	{ "triad16dot", EFFECT_RGB_TRIAD16PIX },
	{ "triadstrong3dot", EFFECT_RGB_TRIADSTRONG3PIX },
	{ "triadstrong6dot", EFFECT_RGB_TRIADSTRONG6PIX },
	{ "triadstrong16dot", EFFECT_RGB_TRIADSTRONG16PIX },
	{ "scan2horz", EFFECT_RGB_SCANDOUBLEHORZ },
	{ "scan2vert", EFFECT_RGB_SCANDOUBLEVERT },
	{ "scan3horz", EFFECT_RGB_SCANTRIPLEHORZ },
	{ "scan3vert", EFFECT_RGB_SCANTRIPLEVERT }
};

static adv_conf_enum_int OPTION_INTERLACEEFFECT[] = {
	{ "none", EFFECT_NONE },
	{ "odd", EFFECT_INTERLACE_ODD },
	{ "even", EFFECT_INTERLACE_EVEN },
	{ "filter", EFFECT_INTERLACE_FILTER }
};

static adv_conf_enum_int OPTION_WRITEEFFECT[] = {
	{ "direct", 0 },
	{ "buffer", VIDEO_COMBINE_BUFFER },
};

static adv_conf_enum_int OPTION_INDEX[] = {
	{ "auto", MODE_FLAGS_INDEX_NONE },
	{ "palette8", MODE_FLAGS_INDEX_PALETTE8 },
	{ "bgr8", MODE_FLAGS_INDEX_BGR8 },
	{ "bgr15", MODE_FLAGS_INDEX_BGR15 },
	{ "bgr16", MODE_FLAGS_INDEX_BGR16 },
	{ "bgr32", MODE_FLAGS_INDEX_BGR32 },
	{ "yuy2", MODE_FLAGS_INDEX_YUY2 }
};

adv_error advance_video_init(struct advance_video_context* context, adv_conf* cfg_context)
{
	unsigned i;

	/* other initialization */
	context->state.av_sync_mac = 0;
	for (i = 0; i < AUDIOVIDEO_MEASURE_MAX; ++i)
		context->state.av_sync_map[i] = 0;
	context->state.latency_diff = 0;
	context->state.latency_buffered = 0;

	conf_bool_register_default(cfg_context, "display_scanlines", 0);
	conf_bool_register_default(cfg_context, "display_vsync", 1);
	conf_bool_register_default(cfg_context, "display_buffer", 0);
	conf_int_register_enum_default(cfg_context, "display_resize", conf_enum(OPTION_RESIZE), STRETCH_FRACTIONAL_XY);
	conf_int_register_enum_default(cfg_context, "display_magnify", conf_enum(OPTION_MAGNIFY), 0);
	conf_int_register_default(cfg_context, "display_magnifysize", 640);
	conf_int_register_enum_default(cfg_context, "display_adjust", conf_enum(OPTION_ADJUST), ADJUST_NONE);
	conf_string_register_default(cfg_context, "display_skiplines", "auto");
	conf_string_register_default(cfg_context, "display_skipcolumns", "auto");
	conf_string_register_default(cfg_context, "display_frameskip", "auto");
	conf_bool_register_default(cfg_context, "display_ror", 0);
	conf_bool_register_default(cfg_context, "display_rol", 0);
	conf_bool_register_default(cfg_context, "display_flipx", 0);
	conf_bool_register_default(cfg_context, "display_flipy", 0);
	conf_int_register_enum_default(cfg_context, "display_resizeeffect", conf_enum(OPTION_RESIZEEFFECT), COMBINE_AUTO);
	conf_int_register_enum_default(cfg_context, "display_rgbeffect", conf_enum(OPTION_RGBEFFECT), EFFECT_NONE);
	conf_int_register_enum_default(cfg_context, "display_interlaceeffect", conf_enum(OPTION_INTERLACEEFFECT), EFFECT_NONE);
	conf_int_register_enum_default(cfg_context, "display_writeeffect", conf_enum(OPTION_WRITEEFFECT), COMBINE_NONE);
	conf_string_register_default(cfg_context, "sync_fps", "auto");
	conf_float_register_limit_default(cfg_context, "sync_speed", 0.1, 10.0, 1.0);
	conf_float_register_limit_default(cfg_context, "sync_recordspeed", 0.1, 10.0, 1.0);
	conf_float_register_limit_default(cfg_context, "sync_turbospeed", 0.1, 30.0, 3.0);
	conf_bool_register_default(cfg_context, "debug_crash", 0);
	conf_bool_register_default(cfg_context, "debug_rawsound", 0);
	conf_string_register_default(cfg_context, "sync_startuptime", "auto");
	conf_int_register_limit_default(cfg_context, "misc_bench_emu", 0, 3600, 0);
	conf_int_register_limit_default(cfg_context, "misc_bench_video", 0, 3600, 0);
	conf_int_register_limit_default(cfg_context, "misc_bench_step", 0, 3600, 0);
	conf_string_register_default(cfg_context, "display_mode", "auto");
	conf_int_register_enum_default(cfg_context, "display_color", conf_enum(OPTION_INDEX), 0);
	conf_bool_register_default(cfg_context, "display_restore", 1);
	conf_float_register_limit_default(cfg_context, "display_expand", 1.0, 10.0, 1.25);
	conf_string_register_default(cfg_context, "display_aspect", "auto");

	conf_string_register_default(cfg_context, "vector_aux_renderer", "none");
	conf_bool_register_default(cfg_context, "vector_aux_renderer_dual_display", 1);
	conf_string_register_default(cfg_context, "vector_aux_renderer_port", "/dev/ttyACM0");

#ifdef USE_SMP
	/* SMP always enabled by default */
	conf_bool_register_default(cfg_context, "misc_smp", 1);
#endif

	conf_int_register_enum_default(cfg_context, "sync_resample", conf_enum(OPTION_RESAMPLE), -1);

	monitor_register(cfg_context);
	crtc_container_register(cfg_context);
	generate_interpolate_register(cfg_context);

	video_reg(cfg_context, 1);
	video_reg_driver_all(cfg_context);

	/* load graphics modes */
	crtc_container_init(&context->config.crtc_bag);

	return 0;
}

static const char* GAME_BLIT_COMBINE_MAX[] = {
#include "blitmax.dat"
	0
};

static struct game_startup_struct {
	const char* name;
	int time;
} GAME_STARTUP[] = {
#include "startup.dat"
	{ 0 }
};

void advance_video_config_save(struct advance_video_context* context, const char* section)
{
	adv_conf* cfg_context = CONTEXT.cfg;

	conf_string_set_if_different(cfg_context, section, "display_mode", context->config.resolution_buffer);
	if (!context->state.game_vector_flag) {
		conf_int_set_if_different(cfg_context, section, "display_resizeeffect", context->config.combine);
		conf_int_set_if_different(cfg_context, section, "display_rgbeffect", context->config.rgb_effect);
		conf_int_set_if_different(cfg_context, section, "display_resize", context->config.stretch);
		conf_int_set_if_different(cfg_context, section, "display_magnify", context->config.magnify_factor);
		conf_int_set_if_different(cfg_context, section, "display_color", context->config.index);
		if (context->state.game_visible_size_x < context->state.game_used_size_x
			|| context->state.game_visible_size_y < context->state.game_used_size_y) {
			if (context->config.skipcolumns >= 0) {
				char buffer[32];
				snprintf(buffer, sizeof(buffer), "%d", context->config.skipcolumns);
				conf_string_set_if_different(cfg_context, section, "display_skipcolumns", buffer);
			} else
				conf_string_set_if_different(cfg_context, section, "display_skipcolumns", "auto");
			if (context->config.skiplines >= 0) {
				char buffer[32];
				snprintf(buffer, sizeof(buffer), "%d", context->config.skiplines);
				conf_string_set_if_different(cfg_context, section, "display_skiplines", buffer);
			} else
				conf_string_set_if_different(cfg_context, section, "display_skiplines", "auto");
		} else {
			conf_remove(cfg_context, section, "display_skipcolumns");
			conf_remove(cfg_context, section, "display_skiplines");
		}
		conf_bool_set_if_different(cfg_context, section, "display_vsync", context->config.vsync_flag);
	}

	advance_global_message(&CONTEXT.global, "Video options saved in %s/", section);
}

adv_error advance_video_config_load(struct advance_video_context* context, adv_conf* cfg_context, struct mame_option* option)
{
	const char* s;
	adv_error err;
	int i;
	adv_bool ror, rol, flipx, flipy, vector_dual_display;
	double d;

	context->config.debug_flag = option->debug_flag;

	context->config.game_orientation = mame_game_orientation(option->game);

	for (i = 0; GAME_BLIT_COMBINE_MAX[i] != 0; ++i)
		if (mame_is_game_relative(GAME_BLIT_COMBINE_MAX[i], option->game))
			break;
	context->config.inlist_combinemax_flag = GAME_BLIT_COMBINE_MAX[i] != 0;
	sncpy(context->config.section_name_buffer, sizeof(context->config.section_name_buffer), mame_section_name(option->game, cfg_context));
	sncpy(context->config.section_resolution_buffer, sizeof(context->config.section_resolution_buffer), mame_game_resolution(option->game));
	sncpy(context->config.section_resolutionclock_buffer, sizeof(context->config.section_resolutionclock_buffer), mame_game_resolutionclock(option->game));
	if ((context->config.game_orientation & OSD_ORIENTATION_SWAP_XY) != 0)
		sncpy(context->config.section_orientation_buffer, sizeof(context->config.section_orientation_buffer), "vertical");
	else
		sncpy(context->config.section_orientation_buffer, sizeof(context->config.section_orientation_buffer), "horizontal");

	context->config.scanlines_flag = conf_bool_get_default(cfg_context, "display_scanlines");
	context->config.vsync_flag = conf_bool_get_default(cfg_context, "display_vsync");
	context->config.triplebuf_flag = conf_bool_get_default(cfg_context, "display_buffer");
	context->config.stretch = conf_int_get_default(cfg_context, "display_resize");
	context->config.magnify_factor = conf_int_get_default(cfg_context, "display_magnify");
	context->config.magnify_size = conf_int_get_default(cfg_context, "display_magnifysize");
	context->config.adjust = conf_int_get_default(cfg_context, "display_adjust");

	context->config.measure_time = conf_int_get_default(cfg_context, "misc_bench_emu");
	context->config.bench_emu_flag = context->config.measure_time != 0;
	if (!context->config.bench_emu_flag)
		context->config.measure_time = conf_int_get_default(cfg_context, "misc_bench_video");
	context->config.measure_step = conf_int_get_default(cfg_context, "misc_bench_step");

#ifndef __MSDOS__
	s = conf_string_get_default(cfg_context, "vector_aux_renderer");
	if (!context->config.bench_emu_flag && strcmp(s, "dvg") == 0) {
		vector_dual_display = conf_bool_get_default(cfg_context, "vector_aux_renderer_dual_display");
		s = conf_string_get_default(cfg_context, "vector_aux_renderer_port");
		dvg_init(s, vector_dual_display);
	}
#endif

	context->config.monitor_aspect_x = 0;
	context->config.monitor_aspect_y = 0;
	s = conf_string_get_default(cfg_context, "display_aspect");
	if (strcmp(s, "auto") != 0) {
		char* e;
		long x;
		long y;

		x = strtol(s, &e, 10);
		while (e && isspace(*e))
			++e;
		if (*e == '/') {
			++e;
			y = strtol(e, &e, 10);
			while (e && isspace(*e))
				++e;
			if (x > 0 && y > 0 && *e == 0) {
				context->config.monitor_aspect_x = x;
				context->config.monitor_aspect_y = y;
			} else {
				target_err("Invalid argument '%s' for option 'display_aspect'.\n", s);
				return -1;
			}
		} else {
			target_err("Invalid argument '%s' for option 'display_aspect'.\n", s);
			return -1;
		}
	}

	s = conf_string_get_default(cfg_context, "display_skiplines");
	if (strcmp(s, "auto") == 0) {
		context->config.skiplines = -1;
	} else {
		context->config.skiplines = atoi(s);
	}

	s = conf_string_get_default(cfg_context, "display_skipcolumns");
	if (strcmp(s, "auto") == 0) {
		context->config.skipcolumns = -1;
	} else {
		context->config.skipcolumns = atoi(s);
	}

	ror = conf_bool_get_default(cfg_context, "display_ror");
	rol = conf_bool_get_default(cfg_context, "display_rol");
	flipx = conf_bool_get_default(cfg_context, "display_flipx");
	flipy = conf_bool_get_default(cfg_context, "display_flipy");

	/* orientation */
	context->config.blit_orientation = video_orientation_compute(context->config.game_orientation, rol, ror, flipx, flipy);
	context->config.user_orientation = video_orientation_compute(0, rol, ror, flipx, flipy);
	option->ui_orientation = adv_orientation_rev(context->config.game_orientation);
	option->direct_orientation = adv_orientation_rev(context->config.game_orientation);

	log_std(("emu:video: orientation game %04x\n", context->config.game_orientation));
	log_std(("emu:video: orientation user %04x\n", context->config.user_orientation));
	log_std(("emu:video: orientation blit %04x\n", context->config.blit_orientation));
	log_std(("emu:video: orientation ui   %04x\n", option->ui_orientation));

	context->config.combine = conf_int_get_default(cfg_context, "display_resizeeffect");
	context->config.combine_write = conf_int_get_default(cfg_context, "display_writeeffect");
	context->config.combine_max = COMBINE_XBRZ;
	context->config.rgb_effect = conf_int_get_default(cfg_context, "display_rgbeffect");
	context->config.interlace_effect = conf_int_get_default(cfg_context, "display_interlaceeffect");
	context->config.turbo_speed_factor = conf_float_get_default(cfg_context, "sync_turbospeed");
	s = conf_string_get_default(cfg_context, "sync_fps");
	if (strcmp(s, "auto") == 0) {
		context->config.fps_fixed = 0;
	} else {
		char* e;
		context->config.fps_fixed = strtod(s, &e);
		if (context->config.fps_fixed < 10 || context->config.fps_fixed > 300 || *e) {
			target_err("Invalid argument '%s' for option 'sync_fps'.\n", s);
			return -1;
		}
	}
	context->config.fps_speed_factor = conf_float_get_default(cfg_context, "sync_speed");
	context->config.fps_record_speed_factor = conf_float_get_default(cfg_context, "sync_recordspeed");
	if (context->config.fps_record_speed_factor != 1.0) {
		context->config.fps_speed_factor = context->config.fps_record_speed_factor;
		context->config.record_speed_flag = 1;
	} else {
		context->config.record_speed_flag = 0;
	}

	s = conf_string_get_default(cfg_context, "sync_startuptime");
	if (strcmp(s, "none") == 0) {
		d = 0;
	} else if (strcmp(s, "auto") == 0) {
		for (i = 0; GAME_STARTUP[i].name != 0; ++i)
			if (mame_is_game_relative(GAME_STARTUP[i].name, option->game))
				break;
		if (GAME_STARTUP[i].name != 0)
			d = GAME_STARTUP[i].time;
		else
			d = 0;
	} else {
		char* e;
		d = strtod(s, &e);
		if (*e != 0 || d < 0 || d > 180) {
			target_err("Invalid argument '%s' for option 'sync_startuptime'.\n", s);
			return -1;
		}
	}
	/* the benchmark already runs unthrottled */
	context->config.fastest_time = context->config.measure_time ? 0 : d;
	context->config.crash_flag = conf_bool_get_default(cfg_context, "debug_crash");
	context->config.rawsound_flag = conf_bool_get_default(cfg_context, "debug_rawsound");

	s = conf_string_get_default(cfg_context, "display_mode");
	sncpy(context->config.resolution_buffer, sizeof(context->config.resolution_buffer), s);

	context->config.index = conf_int_get_default(cfg_context, "display_color");

	context->config.restore_flag = conf_bool_get_default(cfg_context, "display_restore");
	context->config.aspect_expansion_factor = conf_float_get_default(cfg_context, "display_expand");

	s = conf_string_get_default(cfg_context, "display_frameskip");
	if (strcmp(s, "auto") == 0) {
		context->config.frameskip_auto_flag = 1;
		context->config.frameskip_factor = 1.0;
	} else {
		char* e;
		context->config.frameskip_auto_flag = 0;
		context->config.frameskip_factor = strtod(s, &e);
		if (context->config.frameskip_factor < 0.0 || context->config.frameskip_factor > 1.0 || *e) {
			target_err("Invalid argument '%s' for option 'display_frameskip'.\n", s);
			return -1;
		}
	}

#ifdef USE_SMP
	context->config.smp_flag = conf_bool_get_default(cfg_context, "misc_smp");
#else
	context->config.smp_flag = 0;
#endif

	i = conf_int_get_default(cfg_context, "sync_resample");
	/* the debug recording forces the internal resampling, otherwise the emulation */
	/* resampling keeps the sound, and then the whole emulation, locked to real time */
	if (i == 1 || conf_bool_get_default(cfg_context, "debug_sound") || conf_int_get_default(cfg_context, "debug_state") != 0
		|| *conf_string_get_default(cfg_context, "debug_remote")) {
		context->config.internalresample_flag = 1; /* internal resampling */
	} else {
		context->config.internalresample_flag = 0; /* emulation resampling */
	}

	/* load context->config.monitor config */
	err = monitor_load(cfg_context, &context->config.monitor);
	if (err < 0) {
		target_err("%s\n", error_get());
		target_err("Please read the file `install.txt' and `device.txt'.\n");
		return -1;
	}
	if (err == 0) {
		char buffer[1024];
		monitor_print(buffer, sizeof(buffer), &context->config.monitor);
		log_std(("emu:video: clock %s\n", buffer));
	}
	if (err > 0) {
		monitor_reset(&context->config.monitor);
	}

	/* load generate_linear config */
	err = generate_interpolate_load(cfg_context, &context->config.interpolate);
	if (err < 0) {
		target_err("%s\n", error_get());
		target_err("Please read the file `install.txt' and `device.txt'.\n");
		return -1;
	} else if (err > 0) {
		if (monitor_clock_check(&context->config.monitor, 7.16E6, 15720, 60)) {
			/* Arcade Standard Resolution */
			log_std(("emu:video: default format standard resolution\n"));
			generate_default_atari_standard(&context->config.interpolate.map[0].gen);
			context->config.interpolate.map[0].hclock = 15720;
			context->config.interpolate.mac = 1;
		} else if (monitor_clock_check(&context->config.monitor, 16E6, 25000, 60)) {
			/* Arcade Medium Resolution */
			log_std(("emu:video: default format medium resolution\n"));
			generate_default_atari_medium(&context->config.interpolate.map[0].gen);
			context->config.interpolate.map[0].hclock = 25000;
			context->config.interpolate.mac = 1;
		} else {
			/* VGA Resolution */
			log_std(("emu:video: default format vga resolution\n"));
			generate_default_vga(&context->config.interpolate.map[0].gen);
			context->config.interpolate.map[0].hclock = 31500;
			context->config.interpolate.mac = 1;
		}
	}

	/* Ignore the unused driver. These are generally the driver needed */
	/* for the text mode, not used by the emulator. */
	if (video_load(cfg_context, "slang") != 0) {
		target_err("Error loading the video configuration.\n");
		return -1;
	}

	if (crtc_container_load(cfg_context, &context->config.crtc_bag) != 0) {
		target_err("%s\n", error_get());
		target_err("Invalid modeline.\n");
		return -1;
	}

	return 0;
}

void advance_video_done(struct advance_video_context* context)
{
	crtc_container_done(&context->config.crtc_bag);
}

adv_error advance_video_inner_init(struct advance_video_context* context, struct mame_option* option)
{
	if (adv_video_init() != 0) {
		target_err("%s\n", error_get());
		return -1;
	}

	if (video_blit_init() != 0) {
		adv_video_done();
		target_err("%s\n", error_get());
		return -1;
	}

	advance_video_mode_preinit(context, option);

	return 0;
}

void advance_video_inner_done(struct advance_video_context* context)
{
	video_blit_done();
	adv_video_done();
}

