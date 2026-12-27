/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 1999, 2000, 2001, 2002, 2003, 2004, 2005 Andrea Mazzoleni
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

#include "text.h"
#include "common.h"
#include "play.h"
#include "clip.h"
#include "mconfig.h"

#include "advance.h"

#include <list>
#include <iostream>
#include <iomanip>
#include <sstream>
#include <set>
#include <deque>
#include <cmath>

using namespace std;

// -------------------------------------------------------------------------
// Orientation/Size

#define FONT_MAX 3

static unsigned int_orientation = 0; // orientation flags
static unsigned int_font_dx[FONT_MAX]; // font width
static unsigned int_font_dy[FONT_MAX]; // font height
static adv_font* int_font[FONT_MAX]; // font (already orientation corrected)

static inline void swap(unsigned& a, unsigned& b)
{
	unsigned t = a;
	a = b;
	b = t;
}

static inline void swap(int& a, int& b)
{
	int t = a;
	a = b;
	b = t;
}

void int_invrotate(int& x, int& y, int& dx, int& dy)
{
	if (int_orientation & ADV_ORIENTATION_FLIP_X) {
		x = video_size_x() - x - dx;
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_Y) {
		y = video_size_y() - y - dy;
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_XY) {
		swap(x, y);
		swap(dx, dy);
	}
}

void int_rotate(int& x, int& y, int& dx, int& dy)
{
	if (int_orientation & ADV_ORIENTATION_FLIP_XY) {
		swap(x, y);
		swap(dx, dy);
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_X) {
		x = video_size_x() - x - dx;
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_Y) {
		y = video_size_y() - y - dy;
	}
}

int int_dx_get()
{
	if (int_orientation & ADV_ORIENTATION_FLIP_XY)
		return video_size_y();
	else
		return video_size_x();
}

int int_dy_get()
{
	if (int_orientation & ADV_ORIENTATION_FLIP_XY)
		return video_size_x();
	else
		return video_size_y();
}

int int_font_dx_get(font_t font)
{
	if (int_orientation & ADV_ORIENTATION_FLIP_XY)
		return int_font_dy[font];
	else
		return int_font_dx[font];
}

int int_font_dx_get(font_t font, const string& s)
{
	if (int_orientation & ADV_ORIENTATION_FLIP_XY)
		return adv_font_sizey_string(int_font[font], s.c_str(), s.c_str() + s.length());
	else
		return adv_font_sizex_string(int_font[font], s.c_str(), s.c_str() + s.length());
}

int int_font_dy_get(font_t font)
{
	if (int_orientation & ADV_ORIENTATION_FLIP_XY)
		return int_font_dx[font];
	else
		return int_font_dy[font];
}

// -----------------------------------------------------------------------
// Joystick

static void int_joystick_reg(adv_conf* config_context)
{
	joystickb_reg(config_context, 1);
	joystickb_reg_driver_all(config_context);
}

static void int_joystick_unreg()
{
}

static bool int_joystick_load(adv_conf* config_context)
{
	if (joystickb_load(config_context) != 0)
		return false;
	return true;
}

static bool int_joystick_init()
{
	if (joystickb_init() != 0)
		return false;
	return true;
}

static void int_joystick_done()
{
	joystickb_done();
}

static void int_joystick_move_raw_poll()
{
	for (int i = 0; i < joystickb_count_get(); ++i) {
		for (int j = 0; j < joystickb_stick_count_get(i); ++j) {
			// use only sticks with at least two axes
			// this avoids "brake" and "gas" pedals
			// that doesn't have a stable center position
			if (joystickb_stick_axe_count_get(i, j) >= 2) {
				if (joystickb_stick_axe_digital_get(i, j, 0, 0))
					event_push(EVENT_RIGHT);
				if (joystickb_stick_axe_digital_get(i, j, 0, 1))
					event_push(EVENT_LEFT);
				if (joystickb_stick_axe_digital_get(i, j, 1, 0))
					event_push(EVENT_DOWN);
				if (joystickb_stick_axe_digital_get(i, j, 1, 1))
					event_push(EVENT_UP);
			}
		}
	}
}

// -----------------------------------------------------------------------
// Key

static void int_key_reg(adv_conf* config_context)
{
	keyb_reg(config_context, 1);
	keyb_reg_driver_all(config_context);
}

static void int_key_unreg()
{
}

static bool int_key_load(adv_conf* config_context)
{
	if (keyb_load(config_context) != 0)
		return false;

	return true;
}

static bool int_key_init(bool disable_special)
{
	if (keyb_init(disable_special) != 0)
		return false;

	return true;
}

static void int_key_done()
{
	keyb_done();
}

static bool int_key_enable()
{
	if (keyb_enable(1) != 0) {
		return false;
	}

	if (mouseb_enable() != 0) {
		keyb_disable();
		return false;
	}

	if (joystickb_enable() != 0) {
		mouseb_disable();
		keyb_disable();
		return false;
	}

	return true;
}

static void int_key_disable()
{
	joystickb_disable();
	mouseb_disable();
	keyb_disable();
}

// -----------------------------------------------------------------------
// Mouse

static int int_mouse_delta; // mouse delta for a movement
static int int_mouse_pos_x; // mouse x position
static int int_mouse_pos_y; // mouse y position

static void int_mouse_reg(adv_conf* config_context)
{
	mouseb_reg(config_context, 0);
	mouseb_reg_driver_all(config_context);
	conf_int_register_limit_default(config_context, "mouse_delta", 1, 1000, 100);
}

static void int_mouse_unreg()
{
}

static bool int_mouse_load(adv_conf* config_context)
{
	int_mouse_pos_x = 0;
	int_mouse_pos_y = 0;
	int_mouse_delta = conf_int_get_default(config_context, "mouse_delta");

	if (mouseb_load(config_context) != 0)
		return false;

	return true;
}

static bool int_mouse_init()
{
	if (mouseb_init() != 0)
		return false;

	return true;
}

static void int_mouse_done()
{
	mouseb_done();
}

static void int_mouse_move_raw_poll()
{
	for (int i = 0; i < mouseb_count_get(); ++i) {
		int x, y;

		x = 0;
		y = 0;

		if (mouseb_axe_count_get(i) > 0)
			int_mouse_pos_x += mouseb_axe_get(i, 0);
		if (mouseb_axe_count_get(i) > 1)
			int_mouse_pos_y += mouseb_axe_get(i, 1);
	}

	if (int_mouse_pos_x >= int_mouse_delta) {
		int_mouse_pos_x -= int_mouse_delta;
		event_push_repeat(EVENT_RIGHT);
	}

	if (int_mouse_pos_x <= -int_mouse_delta) {
		int_mouse_pos_x += int_mouse_delta;
		event_push_repeat(EVENT_LEFT);
	}

	if (int_mouse_pos_y >= int_mouse_delta) {
		int_mouse_pos_y -= int_mouse_delta;
		event_push_repeat(EVENT_DOWN);
	}

	if (int_mouse_pos_y <= -int_mouse_delta) {
		int_mouse_pos_y += int_mouse_delta;
		event_push_repeat(EVENT_UP);
	}
}

// -------------------------------------------------------------------------
// Video mode choice

#define DEFAULT_GRAPH_MODE "default_graph" // default video mode

static unsigned int_mode_sizex; // requested mode size
static unsigned int_mode_sizey; // requested mode size
static adv_mode int_current_mode; // selected video mode
static adv_monitor int_monitor; // monitor info
static adv_generate_interpolate_set int_interpolate;
static adv_crtc_container int_modelines;
static bool int_has_clock = false;
static bool int_has_generate = false;

// comparing for graphics mode
bool int_mode_graphics_less(const adv_mode* A, const adv_mode* B)
{
	int areaA = A->size_x * A->size_y;
	int areaB = B->size_x * B->size_y;

	int difA = abs(areaA - static_cast<int>(int_mode_sizex * int_mode_sizey));
	int difB = abs(areaB - static_cast<int>(int_mode_sizex * int_mode_sizey));

	return difA < difB;
}

static bool int_mode_find(bool& mode_found, unsigned index, adv_crtc_container& modelines)
{
	adv_crtc_container_iterator i;
	adv_error err;

	log_std(("text: searching for mode %dx%d, index %u.\n", int_mode_sizex, int_mode_sizey, index));

	// search the default name
	for (crtc_container_iterator_begin(&i, &modelines); !crtc_container_iterator_is_end(&i); crtc_container_iterator_next(&i)) {
		const adv_crtc* crtc = crtc_container_iterator_get(&i);
		if (strcmp(crtc->name, DEFAULT_GRAPH_MODE) == 0) {

			// check the clocks only if the driver is programmable
			if ((video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, 0) & VIDEO_DRIVER_FLAGS_PROGRAMMABLE_CLOCK) != 0) {
				if (!crtc_clock_check(&int_monitor, crtc)) {
					target_err("The selected mode '%s' is out of your monitor capabilities.\n", DEFAULT_GRAPH_MODE);
					return false;
				}
			}

			if (video_mode_generate(&int_current_mode, crtc, index) != 0) {
				target_err("The selected mode '%s' is out of your video board capabilities.\n", DEFAULT_GRAPH_MODE);
				return false;
			}

			mode_found = true;
			return true;
		}
	}

	// generate an exact mode with clock
	if (int_has_generate) {
		adv_crtc crtc;
		err = generate_find_interpolate(&crtc, int_mode_sizex, int_mode_sizey, 70, &int_monitor, &int_interpolate, video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, 0), GENERATE_ADJUST_EXACT | GENERATE_ADJUST_VCLOCK);
		if (err == 0) {
			if (crtc_clock_check(&int_monitor, &crtc)) {
				adv_mode mode;
				mode_reset(&mode);
				if (video_mode_generate(&mode, &crtc, index) == 0) {
					int_current_mode = mode;
					mode_found = true;
					log_std(("text: generating a perfect mode from the format option.\n"));
					return true;
				}
			}
		}
	}

	// generate any resolution for a window manager or with an overlay
	if (video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, VIDEO_DRIVER_FLAGS_OUTPUT_WINDOW) != 0
		|| video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, VIDEO_DRIVER_FLAGS_OUTPUT_OVERLAY) != 0
	) {
		adv_crtc crtc;
		crtc_fake_set(&crtc, int_mode_sizex, int_mode_sizey);

		adv_mode mode;
		mode_reset(&mode);
		if (video_mode_generate(&mode, &crtc, index) == 0) {
			int_current_mode = mode;
			mode_found = true;
			log_std(("text: generating a perfect mode for the window manager.\n"));
			return true;
		}
	}

	// search the best on the list
	for (crtc_container_iterator_begin(&i, &modelines); !crtc_container_iterator_is_end(&i); crtc_container_iterator_next(&i)) {
		const adv_crtc* crtc = crtc_container_iterator_get(&i);

		// check the clocks only if the driver is programmable
		if ((video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, 0) & VIDEO_DRIVER_FLAGS_PROGRAMMABLE_CLOCK) != 0) {
			if (!crtc_clock_check(&int_monitor, crtc)) {
				continue;
			}
		}

		adv_mode mode;
		mode_reset(&mode);
		if (video_mode_generate(&mode, crtc, index) == 0) {
			if (!mode_found || int_mode_graphics_less(&mode, &int_current_mode)) {
				int_current_mode = mode;
				mode_found = true;
			}
		}
	}

	return true;
}

// -------------------------------------------------------------------------
// Visual Interface

static bool int_updating_active; ///< If updating at the video is possible, or we are in a drawing stage.

static double int_gamma; ///< Video gamma.
static double int_brightness; ///< Video brightness.

static unsigned int_idle_0; ///< Seconds before the first 0 event.
static unsigned int_idle_0_rep; ///< Seconds before the second 0 event.
static unsigned int_idle_1; ///< Seconds before the first 1 event.
static unsigned int_idle_1_rep; ///< Seconds before the second 1 event.
static unsigned int_idle_2; ///< Seconds before the first 2 event.
static target_clock_t int_idle_time_current; ///< Last time check in idle.
static bool int_idle_0_state; ///< Idle event 0 enabler.
static bool int_idle_1_state; ///< Idle event 1 enabler.
static bool int_idle_2_state; ///< Idle event 2 enabler.
static int int_last; ///< Last event.
static bool int_auto_calib; ///< Auto calibration
static bool int_keyboard_detected; ///< If an active and *USED* keyboard was detected
static int int_joystick_removal; ///< If a joystick was removed

static bool int_wait_for_backdrop; ///< Wait for the backdrop draw completion before accepting events.

static unsigned video_buffer_size; ///< Video buffer size in bytes.
static unsigned video_buffer_line_size; ///< Bideo buffer scanline size in bytes.
static unsigned video_buffer_pixel_size; ///< Video buffer pixel size in bytes.
static void* video_foreground_alloc; ///< Video foreground_buffer in memory.
static void* video_background_alloc; ///< Video background buffer in memory.
static unsigned char* video_foreground_buffer; ///< Video foreground_buffer in memory.
static unsigned char* video_background_buffer; ///< Video background buffer in memory.
static adv_bitmap* video_foreground_bitmap; ///< Video buffer bitmap in memory.
static adv_bitmap* video_background_bitmap; ///< Video buffer bitmap in memory.
adv_bool video_alpha_flag; ///< Color translucency enabled.
adv_color_def video_alpha_color_def; ///< Color definition for the alpha buffers.
unsigned video_alpha_bytes_per_pixel; ///< Pixel size of the alpha buffers.

static void int_copy_partial(unsigned y0, unsigned y1)
{
	video_write_lock();

	unsigned char* buffer = video_foreground_buffer + y0 * video_buffer_line_size;
	for (unsigned y = y0; y < y1; ++y) {
		memcpy(video_write_line(y), buffer, video_buffer_line_size);
		buffer += video_buffer_line_size;
	}

	video_write_unlock(0, y0, video_size_x(), y1 - y0, 0);
}

void int_reg(adv_conf* config_context)
{
	int_mouse_reg(config_context);
	int_joystick_reg(config_context);
	int_key_reg(config_context);
	generate_interpolate_register(config_context);
	monitor_register(config_context);

	video_reg(config_context, 1);
	video_reg_driver_all(config_context);

	crtc_container_register(config_context);

	crtc_container_init(&int_modelines);
}

bool int_load(adv_conf* config_context)
{
	adv_error err;

	if (!int_joystick_load(config_context))
		return false;
	if (!int_mouse_load(config_context))
		return false;
	if (!int_key_load(config_context))
		return false;

	err = generate_interpolate_load(config_context, &int_interpolate);
	if (err < 0) {
		target_err("%s\n", error_get());
		return false;
	}
	if (err == 0) {
		int_has_generate = true;
	} else {
		int_has_generate = false;
		log_std(("text: format option not found.\n"));
	}

	err = monitor_load(config_context, &int_monitor);
	if (err < 0) {
		target_err("%s\n", error_get());
		return false;
	}
	if (err == 0) {
		int_has_clock = true;
	} else {
		int_has_clock = false;
		monitor_parse(&int_monitor, "10 - 150 / 30.5 - 60 / 55 - 90");
		log_std(("text: clock options not found. Use default SVGA monitor clocks.\n"));
	}

	err = video_load(config_context, "");
	if (err != 0) {
		target_err("%s\n", error_get());
		return false;
	}

	err = crtc_container_load(config_context, &int_modelines);
	if (err != 0) {
		target_err("%s\n", error_get());
		return false;
	}

	return true;
}

void int_unreg(void)
{
	crtc_container_done(&int_modelines);
	int_mouse_unreg();
	int_joystick_unreg();
	int_key_unreg();
}

bool int_init(unsigned sizex, unsigned sizey)
{
	unsigned index;
	bool mode_found = false;
	bool crtc_default = false;
	unsigned driver_flags;

	int_mode_sizex = sizex;
	int_mode_sizey = sizey;
	mode_reset(&int_current_mode);

	log_std(("text: init request size %ux%u\n", sizex, sizey));

	if (adv_video_init() != 0) {
		target_err("%s\n", error_get());
		goto out;
	}

	if (video_blit_init() != 0) {
		adv_video_done();
		target_err("%s\n", error_get());
		goto int_video;
	}

	/* The SDL overlay doesn't allow the video mode restore when starting the emulators */
	driver_flags = video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, 0);
	if ((driver_flags & VIDEO_DRIVER_FLAGS_OUTPUT_OVERLAY) != 0
		&& (driver_flags & VIDEO_DRIVER_FLAGS_INTERNAL_STATIC) != 0
	) {
		target_err("'overlay' output mode not supported in this configuration. Use 'fullscreen' instead.\n");
		goto int_blit;
	}

	// disable generate if the clocks are not available
	if (!int_has_clock)
		int_has_generate = false;

	// disable generate if the driver is not programmable
	if ((video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, 0) & VIDEO_DRIVER_FLAGS_PROGRAMMABLE_CLOCK) == 0)
		int_has_generate = false;

	// add modes if the list is empty
	if (crtc_container_is_empty(&int_modelines)) {
		int is_prog = (video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, 0) & VIDEO_DRIVER_FLAGS_PROGRAMMABLE_CLOCK) != 0;
		if (!is_prog) {
			/* if it is NOT programmable */
			crtc_container_insert_default_active(&int_modelines);
			crtc_default = true;
		}
		if (is_prog && int_has_clock && !int_has_generate) {
			/* if it's programmable, with VCLOCK to check modeline, but no generation */
			crtc_container_insert_default_active(&int_modelines);
			crtc_default = true;
		}
	}

	// set auto resolution
	if (int_mode_sizex == 0 || int_mode_sizey == 0) {
		int_mode_sizex = target_size_x();
		int_mode_sizey = target_size_y();
	}
	// otherwise ask fo a generic big one to select the biggest available mode
	if (int_mode_sizex == 0 || int_mode_sizey == 0) {
#ifdef __MSDOS__
		int_mode_sizex = 640;
		int_mode_sizey = 480;
#else
		int_mode_sizex = 1920;
		int_mode_sizey = 1080;
#endif
	}

	// check if the video driver has a default bit depth
	index = 0;
	switch (video_mode_generate_driver_flags(VIDEO_DRIVER_FLAGS_MODE_GRAPH_MASK, 0) & VIDEO_DRIVER_FLAGS_DEFAULT_MASK) {
	case VIDEO_DRIVER_FLAGS_DEFAULT_BGR15:
		index = MODE_FLAGS_INDEX_BGR15;
		break;
	case VIDEO_DRIVER_FLAGS_DEFAULT_BGR16:
		index = MODE_FLAGS_INDEX_BGR16;
		break;
	case VIDEO_DRIVER_FLAGS_DEFAULT_BGR32:
		index = MODE_FLAGS_INDEX_BGR32;
		break;
	}

	if (index) {
		if (!int_mode_find(mode_found, index, int_modelines))
			goto int_blit;
	}

	// if no mode found retry with a different bit depth
	if (!mode_found) {
		unsigned select[] = { MODE_FLAGS_INDEX_BGR32, MODE_FLAGS_INDEX_BGR16, MODE_FLAGS_INDEX_BGR15, MODE_FLAGS_INDEX_BGR8, 0 };
		unsigned* i;

		i = select;
		while (*i && !mode_found) {
			if (!int_mode_find(mode_found, *i, int_modelines))
				goto int_blit;
			++i;
		}
	}

	if (!mode_found) {
		if (!int_has_generate && !crtc_default)
			target_err("No video mode available for your configuration.\nTry removing any explicit modeline in the configuration file.\n");
		else
			target_err("No video mode available for your configuration.\nTry selecting a specific resolution like with -display_size 1280x1024\n");
		goto int_blit;
	}

	return true;

int_blit:
	video_blit_done();
int_video:
	adv_video_done();
out:
	return false;
}

void int_done()
{
	video_blit_done();
	adv_video_done();
}

bool int_set(double gamma, double brightness, unsigned idle_0, unsigned idle_0_rep, unsigned idle_1, unsigned idle_1_rep, bool backdrop_fast, unsigned translucency, bool disable_special, bool auto_calib)
{
	int_idle_time_current = target_clock() / 1000000;
	int_idle_0 = idle_0;
	int_idle_1 = idle_1;
	int_idle_0_rep = idle_0_rep;
	int_idle_1_rep = idle_1_rep;
	int_idle_0_state = true;
	int_idle_1_state = true;
	int_wait_for_backdrop = !backdrop_fast;
	if (gamma < 0.1) gamma = 0.1;
	if (gamma > 10) gamma = 10;
	int_gamma = 1.0 / gamma;
	int_brightness = brightness;
	int_auto_calib = auto_calib;

	if (!int_key_init(disable_special)) {
		target_err("%s\n", error_get());
		goto err;
	}

	if (!int_joystick_init()) {
		target_err("%s\n", error_get());
		goto err_key;
	}

	if (!int_mouse_init()) {
		target_err("%s\n", error_get());
		goto err_joy;
	}

	if (video_mode_set(&int_current_mode) != 0) {
		video_mode_restore();
		target_err("%s\n", error_get());
		goto err_mouse;
	}

	video_alpha_flag = translucency != 255;

	log_std(("menu: color translucency %u %s\n", translucency, video_alpha_flag ? "(alpha)" : "(opaque)"));

	video_alpha_color_def = color_def_make_rgb_from_sizelenpos(4, 8, 16, 8, 8, 8, 0); /* BGRA */
	video_alpha_bytes_per_pixel = color_def_bytes_per_pixel_get(video_alpha_color_def);

	color_setup(video_color_def(), video_alpha_color_def, translucency);

	if (!int_key_enable()) {
		video_mode_restore();
		target_err("%s\n", error_get());
		goto err_mouse;
	}

	return true;
err_mouse:
	int_mouse_done();
err_joy:
	int_joystick_done();
err_key:
	int_key_done();
err:
	return false;
}

void int_unplug()
{
	joystickb_disable();
	mouseb_disable();
	keyb_disable();
	mouseb_done();
	joystickb_done();
}

void int_plug()
{
	if (joystickb_init() != 0)
		joystickb_init_null();

	if (mouseb_init() != 0)
		mouseb_init_null();

	if (keyb_enable(1) != 0) {
		keyb_done();
		keyb_init_null();
		keyb_enable(1);
	}

	if (mouseb_enable() != 0) {
		mouseb_done();
		mouseb_init_null();
		mouseb_enable();
	}

	if (joystickb_enable() != 0) {
		joystickb_done();
		joystickb_init_null();
		joystickb_enable();
	}
}

void int_joystick_replug()
{
	int_joystick_removal = 0;

	joystickb_disable();
	joystickb_done();

	if (joystickb_init() != 0)
		joystickb_init_null();

	if (joystickb_enable() != 0) {
		joystickb_done();
		joystickb_init_null();
		joystickb_enable();
	}
}

void int_unset(bool reset_video_mode)
{
	int_key_disable();

	if (reset_video_mode) {
		if ((video_driver_flags() & VIDEO_DRIVER_FLAGS_OUTPUT_WINDOW) == 0) {
			video_write_lock();
			video_clear(0, 0, video_size_x(), video_size_y(), 0);
			video_write_unlock(0, 0, video_size_x(), video_size_y(), 0);
			video_display_set(0, 0);
		}
		video_mode_restore();
	} else {
		video_mode_done(0);
	}

	int_mouse_done();
	int_joystick_done();
	int_key_done();
}

bool int_enable(
	int font_text_x, int font_text_y, const string& font_text,
	int font_bar_x, int font_bar_y, const string& font_bar,
	int font_menu_x, int font_menu_y, const string& font_menu,
	unsigned orientation)
{
	int_orientation = orientation;
	unsigned font_size_x;
	unsigned font_size_y;

	// text
	if (font_text_y >= 5 && font_text_y <= 100)
		font_size_y = video_size_y() / font_text_y;
	else
		font_size_y = video_size_y() / 45;
	if (font_text_x >= 5 && font_text_x <= 200)
		font_size_x = video_size_x() / font_text_x;
	else
		font_size_x = font_size_y * video_size_x() * 3 / video_size_y() / 4;

	// load the font
	int_font[text] = 0;
	if (font_text != "none" && font_text != "auto") {
		adv_fz* f = fzopen(font_text.c_str(), "rb");
		if (f) {
			int_font[text] = adv_font_load(f, font_size_x, font_size_y);
			fzclose(f);
		}
	}
	if (!int_font[text])
		int_font[text] = adv_font_default(font_size_x, font_size_y, 0);

	// set the orientation
	adv_font_orientation(int_font[text], int_orientation);

	// compute font size
	int_font_dx[text] = adv_font_sizex(int_font[text]);
	int_font_dy[text] = adv_font_sizey(int_font[text]);

	// bar
	if (font_bar_y >= 5 && font_bar_y <= 100)
		font_size_y = video_size_y() / font_bar_y;
	else
		font_size_y = video_size_y() / 25;
	if (font_bar_x >= 5 && font_bar_x <= 200)
		font_size_x = video_size_x() / font_bar_x;
	else
		font_size_x = font_size_y * video_size_x() * 3 / video_size_y() / 4;

	// load the font
	int_font[bar] = 0;
	if (font_bar != "none" && font_bar != "auto") {
		adv_fz* f = fzopen(font_bar.c_str(), "rb");
		if (f) {
			int_font[bar] = adv_font_load(f, font_size_x, font_size_y);
			fzclose(f);
		}
	}
	if (!int_font[bar])
		int_font[bar] = adv_font_default(font_size_x, font_size_y, 0);

	// set the orientation
	adv_font_orientation(int_font[bar], int_orientation);

	// compute font size
	int_font_dx[bar] = adv_font_sizex(int_font[bar]);
	int_font_dy[bar] = adv_font_sizey(int_font[bar]);

	// menu
	if (font_menu_y >= 5 && font_menu_y <= 100)
		font_size_y = video_size_y() / font_menu_y;
	else
		font_size_y = video_size_y() / 35;
	if (font_menu_x >= 5 && font_menu_x <= 200)
		font_size_x = video_size_x() / font_menu_x;
	else
		font_size_x = font_size_y * video_size_x() * 3 / video_size_y() / 4;

	// load the font
	int_font[menu] = 0;
	if (font_menu != "none" && font_menu != "auto") {
		adv_fz* f = fzopen(font_menu.c_str(), "rb");
		if (f) {
			int_font[menu] = adv_font_load(f, font_size_x, font_size_y);
			fzclose(f);
		}
	}
	if (!int_font[menu])
		int_font[menu] = adv_font_default(font_size_x, font_size_y, 0);

	// set the orientation
	adv_font_orientation(int_font[menu], int_orientation);

	// compute font size
	int_font_dx[menu] = adv_font_sizex(int_font[menu]);
	int_font_dy[menu] = adv_font_sizey(int_font[menu]);

	video_buffer_pixel_size = video_bytes_per_pixel();
	video_buffer_line_size = ALIGN_UNSIGNED(video_size_x() * video_bytes_per_pixel(), ALIGN);
	video_buffer_size = video_size_y() * video_buffer_line_size;
	video_foreground_alloc = operator new(video_buffer_size + ALIGN);
	video_background_alloc = operator new(video_buffer_size + ALIGN);
	video_foreground_buffer = (unsigned char*)ALIGN_PTR(video_foreground_alloc, ALIGN);
	video_background_buffer = (unsigned char*)ALIGN_PTR(video_background_alloc, ALIGN);
	video_foreground_bitmap = adv_bitmap_import_rgb(video_size_x(), video_size_y(), video_buffer_pixel_size, 0, 0, video_foreground_buffer, video_buffer_line_size);
	video_background_bitmap = adv_bitmap_import_rgb(video_size_x(), video_size_y(), video_buffer_pixel_size, 0, 0, video_background_buffer, video_buffer_line_size);

	memset(video_background_buffer, 0, video_buffer_size);
	memset(video_foreground_buffer, 0, video_buffer_size);

	int_updating_active = false;

	return true;
}

void int_disable()
{
	adv_font_free(int_font[text]);
	adv_font_free(int_font[bar]);
	adv_font_free(int_font[menu]);
	operator delete(video_foreground_alloc);
	adv_bitmap_free(video_foreground_bitmap);
	operator delete(video_background_alloc);
	adv_bitmap_free(video_background_bitmap);
}

/**
 * Save the current video buffer and return a pointer at the copy.
 */
void* int_save()
{
	void* buffer = operator new(video_buffer_size);

	memcpy(buffer, video_foreground_buffer, video_buffer_size);

	return buffer;
}

/**
 * Restore a previously saved video buffer.
 */
void int_restore(void* buffer)
{
	memcpy(video_foreground_buffer, buffer, video_buffer_size);

	operator delete(buffer);
}

static int fast_exit_handler(void)
{
	if (int_wait_for_backdrop)
		return 0;

	// update
	int_event_waiting();

	int key = event_peek();

	return key == EVENT_PGUP
	       || key == EVENT_PGDN
	       || key == EVENT_INS
	       || key == EVENT_DEL
	       || key == EVENT_HOME
	       || key == EVENT_END
	       || key == EVENT_UP
	       || key == EVENT_DOWN
	       || key == EVENT_LEFT
	       || key == EVENT_RIGHT
	       || key == EVENT_MODE;
}

//---------------------------------------------------------------------------
// Text overlay

static string overlay_text;
static unsigned overlay_counter;

static void int_overlay(void)
{
	font_t font = bar;

	if (overlay_text.length() == 0)
		return;

	int border = int_font_dx_get(font) / 2;

	int dx = int_put_width(font, overlay_text);
	int x = (int_dx_get() - dx) / 2;

	int dy = int_font_dy_get(font);
	int y;

	int wdy = dy + border * 2;

	if (overlay_counter % 2 == 0)
		y = int_dy_get() - 3 * wdy;
	else
		y = int_dy_get() - 2 * wdy;

	int_box(x - border, y - border, dx + 2 * border, wdy, 1, COLOR_CHOICE_NORMAL.foreground);
	int_clear(x - border + 1, y - border + 1, dx + 2 * border - 2, wdy - 2, COLOR_CHOICE_NORMAL.background);

	int_put(font, x, y, dx, overlay_text, COLOR_CHOICE_TITLE);

	int_copy_partial(y - border, y + wdy);
}

void int_set_overlay(const std::string& desc, unsigned counter)
{
	overlay_text = desc;
	overlay_counter = counter;
}

void int_clear_overlay(void)
{
	overlay_text = "";
}

// -------------------------------------------------------------------------
// Cell Position

class cell_pos_t {
public:
	// Position of the cell in the screen
	int x;
	int y;
	int dx;
	int dy;

	// Position of the cell in the screen, already rotated
	int real_x;
	int real_y;
	int real_dx;
	int real_dy;

	void compute_size(unsigned* rx, unsigned* ry, unsigned aspectx, unsigned aspecty, double aspect_expand);
	resize_format compute_format(unsigned aspectx, unsigned aspecty, double aspect_expand, int resizeeffect);
	void draw_backdrop(const adv_bitmap* map, const adv_color_rgb& background, bool clear = true);
	void clear(const adv_color_rgb& background);
	void redraw();
	void border(int width, const adv_color_rgb& color);
};

void cell_pos_t::redraw()
{
	video_write_lock();

	video_stretch_direct(real_x, real_y, real_dx, real_dy, video_foreground_buffer + real_y * video_buffer_line_size + real_x * video_bytes_per_pixel(), real_dx, real_dy, video_buffer_line_size, video_bytes_per_pixel(), video_color_def(), 0);

	video_write_unlock(real_x, real_y, real_dx, real_dy, 0);
}

void cell_pos_t::compute_size(unsigned* rx, unsigned* ry, unsigned aspectx, unsigned aspecty, double aspect_expand)
{
	if (int_orientation & ADV_ORIENTATION_FLIP_XY) {
		unsigned t = aspectx;
		aspectx = aspecty;
		aspecty = t;
	}

	if (!aspectx || !aspecty) {
		*rx = real_dx;
		*ry = real_dy;
		return;
	}

	aspectx *= 3 * video_size_x();
	aspecty *= 4 * video_size_y();

	if (aspectx * real_dy > aspecty * real_dx) {
		*rx = real_dx;
		*ry = static_cast<unsigned>(real_dx * aspecty * aspect_expand / aspectx);
	} else {
		*rx = static_cast<unsigned>(real_dy * aspectx * aspect_expand / aspecty);
		*ry = real_dy;
	}
	if (*rx > real_dx)
		*rx = real_dx;
	if (*ry > real_dy)
		*ry = real_dy;
}

// Compute the format of the images shown in the cell
resize_format cell_pos_t::compute_format(unsigned aspectx, unsigned aspecty, double aspect_expand, int resizeeffect)
{
	resize_format format;

	compute_size(&format.dx, &format.dy, aspectx, aspecty, aspect_expand);
	format.orientation = int_orientation;
	format.def = video_color_def();
	format.effect = resizeeffect;

	return format;
}

static void gen_clear_raw(int x, int y, int dx, int dy, const adv_color_rgb& color)
{
	adv_pixel pixel = video_pixel_get(color.red, color.green, color.blue);

	adv_bitmap_clear(video_foreground_bitmap, x, y, dx, dy, pixel);
}

static void gen_clear_alpha(int x, int y, int dx, int dy, const adv_color_rgb& color)
{
	if (video_alpha_flag)
		adv_bitmap_clear_alphaback(video_foreground_bitmap, x, y, video_color_def(), video_background_bitmap, x, y, color, dx, dy);
	else
		gen_clear_raw(x, y, dx, dy, color);
}

// Draw an image already in the format of the cell, clearing also the space around it if required
void cell_pos_t::draw_backdrop(const adv_bitmap* map, const adv_color_rgb& background, bool clear)
{
	unsigned x0 = (real_dx - map->size_x) / 2;
	unsigned x1 = real_dx - map->size_x - x0;
	unsigned y0 = (real_dy - map->size_y) / 2;
	unsigned y1 = real_dy - map->size_y - y0;
	if (clear && x0)
		gen_clear_alpha(real_x, real_y, x0, real_dy, background);
	if (clear && x1)
		gen_clear_alpha(real_x + real_dx - x1, real_y, x1, real_dy, background);
	if (clear && y0)
		gen_clear_alpha(real_x, real_y, real_dx, y0, background);
	if (clear && y1)
		gen_clear_alpha(real_x, real_y + real_dy - y1, real_dx, y1, background);

	adv_bitmap_put(video_foreground_bitmap, real_x + x0, real_y + y0, map, 0, 0, map->size_x, map->size_y);
}

void cell_pos_t::clear(const adv_color_rgb& background)
{
	gen_clear_alpha(real_x, real_y, real_dx, real_dy, background);
}

void cell_pos_t::border(int width, const adv_color_rgb& color)
{
	int x = real_x - width;
	int y = real_y - width;
	int dx = real_dx + width * 2;
	int dy = real_dy + width * 2;

	gen_clear_raw(x, y, dx, width, color);
	gen_clear_raw(x, y + dy - width, dx, width, color);
	gen_clear_raw(x, y + width, width, dy - 2 * width, color);
	gen_clear_raw(x + dx - width, y + width, width, dy - 2 * width, color);
}

// -------------------------------------------------------------------------
// Backdrop

// Backdrop (already orientation corrected)
class backdrop_data {
	adv_bitmap* map;
	resource res;
	unsigned target_dx;
	unsigned target_dy;
	unsigned aspectx;
	unsigned aspecty;

	void icon_apply(adv_bitmap* bitmap, adv_bitmap* bitmap_mask, adv_color_rgb* rgb, unsigned* rgb_max, const adv_color_rgb& background);
	adv_bitmap* image_load(const resource& res, adv_color_rgb* rgb, unsigned* rgb_max, const adv_color_rgb& background);

public:
	backdrop_data(const resource& Ares, unsigned Atarget_dx, unsigned Atarget_dy, unsigned Aaspectx, unsigned Aaspecty);
	~backdrop_data();

	bool is_active() const { return map != 0; }
	const resource& res_get() const { return res; }
	const adv_bitmap* bitmap_get() const { return map; }
	size_t size_get() const { return map ? (size_t)map->bytes_per_scanline * map->size_y : 0; }

	unsigned target_dx_get() const { return target_dx; }
	unsigned target_dy_get() const { return target_dy; }
	unsigned aspectx_get() const { return aspectx; }
	unsigned aspecty_get() const { return aspecty; }

	void load(cell_pos_t* cell, clip_data* clip, const adv_color_rgb& background, double aspect_expand, int resizeeffect);
};

backdrop_data::backdrop_data(const resource& Ares, unsigned Atarget_dx, unsigned Atarget_dy, unsigned Aaspectx, unsigned Aaspecty)
	: res(Ares), target_dx(Atarget_dx), target_dy(Atarget_dy), aspectx(Aaspectx), aspecty(Aaspecty)
{
	map = 0;
}

backdrop_data::~backdrop_data()
{
	if (map)
		adv_bitmap_free(map);
}

void backdrop_data::icon_apply(adv_bitmap* bitmap, adv_bitmap* bitmap_mask, adv_color_rgb* rgb, unsigned* rgb_max, const adv_color_rgb& background)
{
	unsigned index;
	if (*rgb_max == 256) {
		unsigned count[256];
		for (unsigned i = 0; i < 256; ++i)
			count[i] = 0;

		for (unsigned y = 0; y < bitmap->size_y; ++y) {
			uint8* line = adv_bitmap_line(bitmap, y);
			for (unsigned x = 0; x < bitmap->size_x; ++x)
				++count[line[x]];
		}

		index = 0;
		for (unsigned i = 0; i < 256; ++i)
			if (count[i] < count[index])
				index = i;

		if (count[index] != 0) {
			unsigned substitute = 0;
			for (unsigned y = 0; y < bitmap->size_y; ++y) {
				uint8* line = adv_bitmap_line(bitmap, y);
				for (unsigned x = 0; x < bitmap->size_x; ++x)
					if (line[x] == index)
						line[x] = substitute;
			}
		}
	} else {
		index = *rgb_max;
		++*rgb_max;
	}

	rgb[index].red = background.red;
	rgb[index].green = background.green;
	rgb[index].blue = background.blue;
	rgb[index].alpha = 0;

	for (unsigned y = 0; y < bitmap->size_y; ++y) {
		uint8* line = adv_bitmap_line(bitmap, y);
		uint8* line_mask = adv_bitmap_line(bitmap_mask, y);
		for (unsigned x = 0; x < bitmap->size_x; ++x) {
			if (!line_mask[x])
				line[x] = index;
		}
	}
}

#ifdef USE_MP4
// Load the first frame of a MP4 clip
static adv_bitmap* mp4_image_load(adv_fz* f, unsigned* rgb_max)
{
	unsigned pix_width;
	unsigned pix_height;
	unsigned pix_pixel;
	unsigned char* dat_ptr;
	unsigned dat_size;
	unsigned char* pix_ptr;
	unsigned pix_scanline;
	unsigned tick;

	adv_mp4* mp4 = adv_mp4_init(f);
	if (!mp4)
		return 0;

	if (adv_mp4_read_done(mp4, &pix_width, &pix_height, &pix_pixel, &dat_ptr, &dat_size, &pix_ptr, &pix_scanline, &tick, f) != 0)
		return 0;

	*rgb_max = 0;

	return adv_bitmap_import_rgb(pix_width, pix_height, pix_pixel, dat_ptr, dat_size, pix_ptr, pix_scanline);
}
#endif

adv_bitmap* backdrop_data::image_load(const resource& res, adv_color_rgb* rgb, unsigned* rgb_max, const adv_color_rgb& background)
{
	string ext = file_ext(res.path_get());

	if (ext == ".png") {
		adv_fz* f = res.open();
		if (!f)
			return 0;

		adv_bitmap* bitmap = adv_bitmap_load_png(rgb, rgb_max, f);
		if (!bitmap) {
			fzclose(f);
			return 0;
		}

		fzclose(f);
		return bitmap;
	}

	if (ext == ".pcx") {
		adv_fz* f = res.open();
		if (!f)
			return 0;

		adv_bitmap* bitmap = adv_bitmap_load_pcx(rgb, rgb_max, f);

		fzclose(f);
		return bitmap;
	}

	if (ext == ".ico") {
		adv_fz* f = res.open();
		if (!f)
			return 0;

		adv_bitmap* bitmap_mask;
		adv_bitmap* bitmap = adv_bitmap_load_icon(rgb, rgb_max, &bitmap_mask, f);
		if (!bitmap) {
			fzclose(f);
			return 0;
		}

		icon_apply(bitmap, bitmap_mask, rgb, rgb_max, background);

		adv_bitmap_free(bitmap_mask);
		fzclose(f);
		return bitmap;
	}

#ifdef USE_MP4
	if (ext == ".mp4") {
		adv_fz* f = res.open();
		if (!f)
			return 0;

		adv_bitmap* bitmap = mp4_image_load(f, rgb_max);

		fzclose(f);
		return bitmap;
	}
#endif

	if (ext == ".mng") {
		adv_mng* mng;

		adv_fz* f = res.open();
		if (!f)
			return 0;

		mng = adv_mng_init(f);
		if (mng == 0) {
			fzclose(f);
			return 0;
		}

		unsigned pix_width;
		unsigned pix_height;
		unsigned pix_pixel;
		unsigned char* dat_ptr;
		unsigned dat_size;
		unsigned char* pix_ptr;
		unsigned pix_scanline;
		unsigned char* pal_ptr;
		unsigned pal_size;
		unsigned tick;

		int r = adv_mng_read_done(mng, &pix_width, &pix_height, &pix_pixel, &dat_ptr, &dat_size, &pix_ptr, &pix_scanline, &pal_ptr, &pal_size, &tick, f);
		if (r != 0) {
			fzclose(f);
			return 0;
		}

		adv_bitmap* bitmap = adv_bitmap_import_palette(rgb, rgb_max, pix_width, pix_height, pix_pixel, dat_ptr, dat_size, pix_ptr, pix_scanline, pal_ptr, pal_size);
		if (!bitmap) {
			free(dat_ptr);
			free(pal_ptr);
			fzclose(f);
			return 0;
		}

		free(pal_ptr);
		fzclose(f);

		return bitmap;
	}

	return 0;
}

// Load the image. If it's the first frame of the clip of the cell, it's taken from it, to decode it only one time.
void backdrop_data::load(cell_pos_t* cell, clip_data* clip, const adv_color_rgb& background, double aspect_expand, int resizeeffect)
{
	if (map)
		return; // already loaded

	if (clip && clip->res_get() == res_get()) {
		map = clip->first_load();
		if (map)
			return;
	}

	adv_color_rgb rgb[256];
	unsigned rgb_max;

	adv_bitmap* bitmap = image_load(res_get(), rgb, &rgb_max, background);
	if (!bitmap)
		return;

	resize_format format = cell->compute_format(aspectx, aspecty, aspect_expand, resizeeffect);

	map = resize_alloc(format);
	if (map)
		resize_run(map, bitmap, rgb, rgb_max, format, 0);

	adv_bitmap_free(bitmap);
}

// -------------------------------------------------------------------------
// Backdrop Cache

// Memory used by the images in the cache. If they are bigger, the ones of about two pages are kept anyway.
#define BACKDROP_CACHE_SIZE (64 * 1024 * 1024)

class backdrop_cache {
	unsigned max; // number of images always kept
	size_t size; // memory used by the images
	list<backdrop_data*> bag; // the first ones are the last to be removed
public:
	backdrop_cache(unsigned Amax);
	~backdrop_cache();

	void reduce();
	void free(backdrop_data* data);
	bool touch(const resource& res, unsigned dx, unsigned dy);
	backdrop_data* alloc(const resource& res, unsigned dx, unsigned dy, unsigned aspectx, unsigned aspecty);
};

backdrop_cache::backdrop_cache(unsigned Amax)
{
	max = Amax;
	size = 0;
}

backdrop_cache::~backdrop_cache()
{
	for (list<backdrop_data*>::iterator i = bag.begin(); i != bag.end(); ++i)
		delete *i;
}

// Reduce the size of the cache
void backdrop_cache::reduce()
{
	// limit the cache size
	while (bag.size() > max && size > BACKDROP_CACHE_SIZE) {
		list<backdrop_data*>::iterator i = bag.end();
		--i;
		backdrop_data* data = *i;
		bag.erase(i);
		size -= data->size_get();
		delete data;
	}
}

// Delete or insert in the cache the backdrop image
void backdrop_cache::free(backdrop_data* data)
{
	if (data) {
		if (data->is_active()) {
			// insert the image in the cache
			bag.insert(bag.begin(), data);
			size += data->size_get();
		} else {
			delete data;
		}
	}
}

// Check if the image is in the cache, and make it the last to be removed
bool backdrop_cache::touch(const resource& res, unsigned dx, unsigned dy)
{
	for (list<backdrop_data*>::iterator i = bag.begin(); i != bag.end(); ++i) {
		if ((*i)->res_get() == res
			&& dx == (*i)->target_dx_get()
			&& dy == (*i)->target_dy_get()) {
			bag.splice(bag.begin(), bag, i);
			return true;
		}
	}

	return false;
}

backdrop_data* backdrop_cache::alloc(const resource& res, unsigned dx, unsigned dy, unsigned aspectx, unsigned aspecty)
{
	// search in the cache
	for (list<backdrop_data*>::iterator i = bag.begin(); i != bag.end(); ++i) {
		if ((*i)->res_get() == res
			&& dx == (*i)->target_dx_get()
			&& dy == (*i)->target_dy_get()) {

			// extract from the cache
			backdrop_data* data = *i;

			// remove from the cache
			bag.erase(i);
			size -= data->size_get();

			return data;
		}
	}

	return new backdrop_data(res, dx, dy, aspectx, aspecty);
}

// -------------------------------------------------------------------------
// Clip Cache

class clip_cache {
	clip_pool& pool;
	unsigned max;
	list<clip_data*> bag;
public:
	clip_cache(clip_pool& Apool, unsigned Amax);
	~clip_cache();

	void reduce();
	void free(clip_data* data);
	clip_data* alloc(const resource& res, const resize_format& format);
};

clip_cache::clip_cache(clip_pool& Apool, unsigned Amax) : pool(Apool)
{
	max = Amax;
}

clip_cache::~clip_cache()
{
	for (list<clip_data*>::iterator i = bag.begin(); i != bag.end(); ++i) {
		clip_data* data = *i;
		delete data;
	}
}

// Reduce the size of the cache
void clip_cache::reduce()
{
	// limit the cache size
	while (bag.size() > 0) {
		list<clip_data*>::iterator i = bag.end();
		--i;
		clip_data* data = *i;
		bag.erase(i);
		delete data;
	}
}

// Delete or insert in the cache the backdrop image
void clip_cache::free(clip_data* data)
{
	if (data) {
		if (max)
			bag.insert(bag.begin(), data);
		else
			delete data;
	}
}

clip_data* clip_cache::alloc(const resource& res, const resize_format& format)
{
	// search in the cache
	for (list<clip_data*>::iterator i = bag.begin(); i != bag.end(); ++i) {
		if ((*i)->res_get() == res && (*i)->format_get() == format) {

			// extract from the cache
			clip_data* data = *i;

			// remove from the cache
			bag.erase(i);

			return data;
		}
	}

	return new clip_data(pool, res, format);
}

//---------------------------------------------------------------------------
// Cell Manager

struct cell_t {
	cell_pos_t pos; ///< Position on the screen.
	backdrop_data* data; ///< Backdrop (already orientation corrected and resized).
	clip_data* cdata; ///< Clip.
	resource last; ///< Previous backdrop resource.
	bool highlight; ///< The backdrop has the highlight.
	bool redraw; ///< The backdrop need to be redrawn.
};

// Image expected to be shown in one of the next pages.
struct ahead_t {
	resource res;
	unsigned index; ///< Cell where it's expected.
	unsigned aspectx;
	unsigned aspecty;
	clip_data* cdata; ///< Clip in decoding, 0 if not started, or if not a clip.
	bool done; ///< Nothing more to do. It's in the cache, or it's not readable.
};

#define CELL_MAX 512

// Max number of clips decoded ahead at the same time.
// It must keep all the threads busy when the main one is drawing a page.
#define AHEAD_MAX 16

class cell_manager {
	class backdrop_cache* int_backdrop_cache;
	class clip_cache* int_clip_cache;
	clip_pool int_clip_pool; ///< Threads decoding the clips.

	unsigned backdrop_mac;

	struct cell_t backdrop_map[CELL_MAX];

	// Color used for missing backdrop
	int_color backdrop_missing_color;

	// Color used for the lighting box backdrop
	int_color backdrop_box_color;

	unsigned backdrop_outline; // size of the backdrop outline
	unsigned backdrop_cursor; // size of the backdrop cursor

	double backdrop_expand_factor; // stretch factor

	bool multiclip;
	int resizeeffect;

	target_clock_t backdrop_box_last;

	bool idle_update(int index);

	unsigned idle_iterator;

	list<ahead_t> ahead_bag; ///< Expected images, from the nearest to the farthest.
	list<ahead_t> ahead_old_bag; ///< Previous ones, when changing them.
	size_t ahead_size; ///< Memory required by the expected images, and by the ones in the screen.

	list<ahead_t>::iterator ahead_find(int index);
	void ahead_erase(list<ahead_t>& bag);
	void ahead_idle(bool late);

	clip_data* backdrop_clip(int index);
	bool backdrop_is_clip(int index);
	void backdrop_prepare();
	void backdrop_load(int index);
	void backdrop_draw(int index);

public:
	cell_manager(const int_color& Abackdrop_missing_color, const int_color& Abackdrop_box_color, unsigned Amac, unsigned Ainc, unsigned outline, unsigned cursor, double expand_factor, bool Amulticlip, int Aresizeeffect);
	~cell_manager();

	unsigned size() const { return backdrop_mac; }

	void pos_set(int index, int x, int y, int dx, int dy);

	void backdrop_set(int index, const resource& res, bool highlight, unsigned aspectx, unsigned aspecty);
	void backdrop_clear(int index, bool highlight);
	void backdrop_update(int index);
	void backdrop_update_all();
	void backdrop_box();
	bool is_box_flashing();
	void backdrop_redraw_all();

	void ahead_begin();
	void ahead_add(int index, const resource& res, unsigned aspectx, unsigned aspecty);
	void ahead_end();

	void clip_set(int index, const resource& res, unsigned aspectx, unsigned aspecty, bool restart);
	void clip_clear(int index);
	void clip_start(int index);
	bool clip_is_active(int index);

	void reduce();
	bool idle();
};

cell_manager::cell_manager(const int_color& Abackdrop_missing_color, const int_color& Abackdrop_box_color, unsigned Amac, unsigned Ainc, unsigned outline, unsigned cursor, double expand_factor, bool Amulticlip, int Aresizeeffect)
{
	backdrop_box_last = 0;
	backdrop_missing_color = Abackdrop_missing_color;
	backdrop_box_color = Abackdrop_box_color;
	backdrop_outline = outline;
	backdrop_cursor = cursor;
	backdrop_expand_factor = expand_factor;
	backdrop_mac = Amac;

	int_backdrop_cache = new backdrop_cache(backdrop_mac * 2 + Ainc + 1);

	multiclip = Amulticlip;
	if (multiclip)
		int_clip_cache = new clip_cache(int_clip_pool, backdrop_mac);
	else
		int_clip_cache = new clip_cache(int_clip_pool, 0);

	resizeeffect = Aresizeeffect;

	for (int i = 0; i < backdrop_mac; ++i) {
		backdrop_map[i].data = 0;
		backdrop_map[i].cdata = 0;
		backdrop_map[i].last = resource();
		backdrop_map[i].highlight = false;
		backdrop_map[i].redraw = true;
	}

	idle_iterator = 0;
	ahead_size = 0;

	// before starting the threads
	video_blit_color_set(video_color_def());
}

cell_manager::~cell_manager()
{
	// don't decode other frames when deleting the clips
	int_clip_pool.stop();

	ahead_erase(ahead_bag);

	for (int i = 0; i < backdrop_mac; ++i) {
		if (backdrop_map[i].data)
			delete backdrop_map[i].data;
		backdrop_map[i].data = 0;
		if (backdrop_map[i].cdata)
			delete backdrop_map[i].cdata;
		backdrop_map[i].cdata = 0;
	}

	delete int_backdrop_cache;
	int_backdrop_cache = 0;

	delete int_clip_cache;
	int_clip_cache = 0;
}

void cell_manager::backdrop_redraw_all()
{
	for (int i = 0; i < backdrop_mac; ++i) {
		backdrop_map[i].redraw = true;
	}
}

// Set the backdrop position and size
void cell_manager::pos_set(int index, int x, int y, int dx, int dy)
{
	assert(index >= 0 && index < backdrop_mac);

	int_backdrop_cache->free(backdrop_map[index].data);
	backdrop_map[index].data = 0;

	int_clip_cache->free(backdrop_map[index].cdata);
	backdrop_map[index].cdata = 0;

	backdrop_map[index].last = resource();
	backdrop_map[index].highlight = false;
	backdrop_map[index].redraw = true;

	backdrop_map[index].pos.x = backdrop_map[index].pos.real_x = x + backdrop_outline;
	backdrop_map[index].pos.y = backdrop_map[index].pos.real_y = y + backdrop_outline;
	backdrop_map[index].pos.dx = backdrop_map[index].pos.real_dx = dx - 2 * backdrop_outline;
	backdrop_map[index].pos.dy = backdrop_map[index].pos.real_dy = dy - 2 * backdrop_outline;

	if (int_orientation & ADV_ORIENTATION_FLIP_XY) {
		swap(backdrop_map[index].pos.real_x, backdrop_map[index].pos.real_y);
		swap(backdrop_map[index].pos.real_dx, backdrop_map[index].pos.real_dy);
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_X) {
		backdrop_map[index].pos.real_x = video_size_x() - backdrop_map[index].pos.real_x - backdrop_map[index].pos.real_dx;
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_Y) {
		backdrop_map[index].pos.real_y = video_size_y() - backdrop_map[index].pos.real_y - backdrop_map[index].pos.real_dy;
	}
}

// Select the backdrop
void cell_manager::backdrop_set(int index, const resource& res, bool highlight, unsigned aspectx, unsigned aspecty)
{
	assert(index >= 0 && index < backdrop_mac);

	int_backdrop_cache->free(backdrop_map[index].data);

	backdrop_map[index].data = int_backdrop_cache->alloc(res, backdrop_map[index].pos.dx, backdrop_map[index].pos.dy, aspectx, aspecty);

	if (backdrop_map[index].last == res) {
		if (backdrop_map[index].highlight != highlight) {
			backdrop_map[index].highlight = highlight;
			backdrop_map[index].redraw = true;
		}
	} else {
		backdrop_map[index].last = res;
		backdrop_map[index].highlight = highlight;
		backdrop_map[index].redraw = true;
	}
}

// Clear the backdrop
void cell_manager::backdrop_clear(int index, bool highlight)
{
	assert(index >= 0 && index < backdrop_mac);

	int_backdrop_cache->free(backdrop_map[index].data);

	backdrop_map[index].data = 0;

	if (!backdrop_map[index].last.is_valid()) {
		if (backdrop_map[index].highlight != highlight) {
			backdrop_map[index].highlight = highlight;
			backdrop_map[index].redraw = true;
		}
	} else {
		backdrop_map[index].last = resource();
		backdrop_map[index].highlight = highlight;
		backdrop_map[index].redraw = true;
	}
}

static void box(int x, int y, int dx, int dy, int width, const adv_color_rgb& color)
{
	adv_pixel pixel = video_pixel_get(color.red, color.green, color.blue);
	video_clear(x, y, dx, width, pixel);
	video_clear(x, y + dy - width, dx, width, pixel);
	video_clear(x, y + width, width, dy - 2 * width, pixel);
	video_clear(x + dx - width, y + width, width, dy - 2 * width, pixel);
}

bool cell_manager::is_box_flashing()
{
	return backdrop_box_color.foreground.red != backdrop_box_color.background.red
	       || backdrop_box_color.foreground.green != backdrop_box_color.background.green
	       || backdrop_box_color.foreground.blue != backdrop_box_color.background.blue;
}

void cell_manager::backdrop_box()
{
	if (!backdrop_cursor)
		return;

	for (int i = 0; i < backdrop_mac; ++i) {
		struct cell_t* back = backdrop_map + i;
		if (back->highlight) {
			unsigned x = back->pos.real_x - backdrop_outline;
			unsigned y = back->pos.real_y - backdrop_outline;
			unsigned dx = back->pos.real_dx + 2 * backdrop_outline;
			unsigned dy = back->pos.real_dy + 2 * backdrop_outline;

			video_write_lock();
			box(x, y, dx, dy, backdrop_cursor, backdrop_box_color.foreground);
			video_write_unlock(x, y, dx, dy, 0);

			adv_color_rgb c = backdrop_box_color.foreground;
			backdrop_box_color.foreground = backdrop_box_color.background;
			backdrop_box_color.background = c;
		}
	}
}

// Check if the image is the first frame of the clip of the cell
bool cell_manager::backdrop_is_clip(int index)
{
	struct cell_t* back = backdrop_map + index;

	return back->data && back->cdata && back->cdata->res_get() == back->data->res_get();
}

// Get the clip with the first frame used as image of the cell, or 0 if none.
// It's the clip of the cell, or the one decoded ahead when the cell doesn't have it.
clip_data* cell_manager::backdrop_clip(int index)
{
	if (backdrop_is_clip(index))
		return backdrop_map[index].cdata;

	list<ahead_t>::iterator i = ahead_find(index);
	if (i != ahead_bag.end() && i->cdata)
		return i->cdata;

	return 0;
}

// Start to decode in parallel all the clips with the first frame used as image.
void cell_manager::backdrop_prepare()
{
	// continue the decoding already started ahead, also if a key is pressed, to show the ones ready
	for (int i = 0; i < backdrop_mac; ++i) {
		cell_t* cell = backdrop_map + i;
		if (backdrop_is_clip(i) && !cell->data->is_active()) {
			list<ahead_t>::iterator j = ahead_find(i);
			if (j != ahead_bag.end() && j->cdata) {
				cell->cdata->take(j->cdata);
				delete j->cdata;
				ahead_bag.erase(j);
			}
		}
	}

	if (fast_exit_handler())
		return;

	for (int i = 0; i < backdrop_mac; ++i) {
		cell_t* cell = backdrop_map + i;
		if (backdrop_is_clip(i) && !cell->data->is_active()) {
			cell->cdata->prepare();
			if (cell->highlight)
				cell->cdata->select();
		}
	}
}

// Load the image
void cell_manager::backdrop_load(int index)
{
	struct cell_t* back = backdrop_map + index;

	back->data->load(&back->pos, backdrop_clip(index), backdrop_missing_color.background, backdrop_expand_factor, resizeeffect);
}

// Draw the image if changed, or an empty cell if it's not loaded
void cell_manager::backdrop_draw(int index)
{
	struct cell_t* back = backdrop_map + index;

	if (back->redraw) {
		if (back->data) {
			if (back->data->bitmap_get()) {
				back->redraw = false;
				back->pos.draw_backdrop(back->data->bitmap_get(), backdrop_missing_color.background);
			} else {
				// the image need to be update when loaded
				back->pos.clear(backdrop_missing_color.background);
			}
		} else {
			back->redraw = false;
			back->pos.clear(backdrop_missing_color.background);
		}

		if (backdrop_outline)
			back->pos.border(backdrop_outline, backdrop_missing_color.foreground);
	}
}

// Update the backdrop image
void cell_manager::backdrop_update(int index)
{
	assert(index >= 0 && index < backdrop_mac);

	if (backdrop_map[index].data && !fast_exit_handler())
		backdrop_load(index);

	backdrop_draw(index);
}

// Update all the backdrop images, each one as soon as it's available, in any order.
// The screen is not updated here, then it changes only when all the images are ready.
// If a key is pressed it stops, using only the images already available.
void cell_manager::backdrop_update_all()
{
	list<int> missing;

	// remove the clips of the previous page, otherwise the threads decode them before the new ones
	int_clip_cache->reduce();

	backdrop_prepare();

	for (int i = 0; i < backdrop_mac; ++i) {
		if (backdrop_map[i].data && !backdrop_map[i].data->is_active())
			missing.push_back(i);
		else
			backdrop_draw(i);
	}

	while (!missing.empty() && !fast_exit_handler()) {
		// get it before checking the clips, to not lose the ones completed in the meantime
		unsigned long long mark = int_clip_pool.completed();

		list<int>::iterator i = missing.begin();
		while (i != missing.end()) {
			clip_data* clip = backdrop_clip(*i);
			if (!clip || clip->is_first_ready())
				break;
			++i;
		}

		if (i != missing.end()) {
			backdrop_load(*i);
			backdrop_draw(*i);
			missing.erase(i);
		} else {
			// while holding a key this is the only time to free the clips removed
			int_clip_pool.reap();
			int_clip_pool.wait_completed(mark);
		}

		play_poll();
	}

	// if interrupted, don't waste the images already decoded
	for (list<int>::iterator i = missing.begin(); i != missing.end(); ++i) {
		clip_data* clip = backdrop_clip(*i);
		if (clip && clip->is_prepared() && clip->is_first_ready())
			backdrop_load(*i);
		backdrop_draw(*i);
	}
}

void cell_manager::reduce()
{
	int_backdrop_cache->reduce();
}

// Search the image of the cell in the expected ones
list<ahead_t>::iterator cell_manager::ahead_find(int index)
{
	list<ahead_t>::iterator i = ahead_bag.begin();

	if (!backdrop_map[index].data)
		return ahead_bag.end();

	while (i != ahead_bag.end() && !(i->res == backdrop_map[index].data->res_get()))
		++i;

	return i;
}

void cell_manager::ahead_erase(list<ahead_t>& bag)
{
	for (list<ahead_t>::iterator i = bag.begin(); i != bag.end(); ++i)
		delete i->cdata;
	bag.clear();
}

// Start to define the images expected in the next pages.
// They must be added from the nearest to the farthest.
void cell_manager::ahead_begin()
{
	ahead_old_bag.swap(ahead_bag);

	ahead_size = 0;
	for (int i = 0; i < backdrop_mac; ++i)
		ahead_size += (size_t)backdrop_map[i].pos.dx * backdrop_map[i].pos.dy * video_bytes_per_pixel();
}

void cell_manager::ahead_add(int index, const resource& res, unsigned aspectx, unsigned aspecty)
{
	assert(index >= 0 && index < backdrop_mac);

	const cell_pos_t& pos = backdrop_map[index].pos;

	// already in the screen
	for (int i = 0; i < backdrop_mac; ++i)
		if (backdrop_map[i].data && backdrop_map[i].data->res_get() == res)
			return;

	// already expected, like the default images
	for (list<ahead_t>::iterator i = ahead_bag.begin(); i != ahead_bag.end(); ++i)
		if (i->res == res)
			return;

	// don't expect more images than the ones that the cache can store, otherwise they remove each other
	size_t size = (size_t)pos.dx * pos.dy * video_bytes_per_pixel();
	if (ahead_size + size > BACKDROP_CACHE_SIZE)
		return;
	ahead_size += size;

	// if already in progress continue it
	for (list<ahead_t>::iterator i = ahead_old_bag.begin(); i != ahead_old_bag.end(); ++i) {
		if (i->res == res) {
			i->index = index;
			ahead_bag.splice(ahead_bag.end(), ahead_old_bag, i);
			return;
		}
	}

	ahead_t ahead;
	ahead.res = res;
	ahead.index = index;
	ahead.aspectx = aspectx;
	ahead.aspecty = aspecty;
	ahead.cdata = 0;
	ahead.done = false;
	ahead_bag.push_back(ahead);
}

void cell_manager::ahead_end()
{
	// cancel the ones not expected anymore
	ahead_erase(ahead_old_bag);

	// from the farthest, to have the nearest as the last to be removed from the cache
	for (list<ahead_t>::reverse_iterator i = ahead_bag.rbegin(); i != ahead_bag.rend(); ++i)
		i->done = int_backdrop_cache->touch(i->res, backdrop_map[i->index].pos.dx, backdrop_map[i->index].pos.dy);
}

// Prepare the expected images. The clips are decoded and resized by the threads,
// and here they are only moved in the cache. The other images are completely
// loaded here, one for each call because it may be slow.
// If late, the clips in the screen are using all the time available.
void cell_manager::ahead_idle(bool late)
{
	unsigned progress = 0;
	bool blocked = late; // don't load images without the threads

	// without threads the decoding stops the clips in the screen
	if (!int_clip_pool.is_threaded()) {
		for (unsigned i = 0; i < backdrop_mac; ++i)
			if (backdrop_map[i].cdata && backdrop_map[i].cdata->is_active())
				blocked = true;
	}

	for (list<ahead_t>::iterator i = ahead_bag.begin(); i != ahead_bag.end(); ++i) {
		if (i->done)
			continue;

		cell_pos_t* pos = &backdrop_map[i->index].pos;

		if (int_clip_pool.is_threaded() && file_is_clip(i->res.path_get())) {
			if (!i->cdata) {
				if (progress < AHEAD_MAX) {
					i->cdata = new clip_data(int_clip_pool, i->res, pos->compute_format(i->aspectx, i->aspecty, backdrop_expand_factor, resizeeffect));
					i->cdata->prepare(true);
					++progress;
				}
				continue;
			}

			if (!i->cdata->is_first_ready()) {
				++progress;
				continue;
			}
		} else {
			if (blocked)
				continue;
			blocked = true;
		}

		backdrop_data* data = new backdrop_data(i->res, pos->dx, pos->dy, i->aspectx, i->aspecty);
		data->load(pos, i->cdata, backdrop_missing_color.background, backdrop_expand_factor, resizeeffect);
		int_backdrop_cache->free(data);
		int_backdrop_cache->reduce();

		delete i->cdata;
		i->cdata = 0;
		i->done = true;

		// ensure to fill the audio buffer
		play_poll();
	}
}

bool cell_manager::idle_update(int index)
{
	cell_t* cell = backdrop_map + index;

	clip_data* clip = cell->cdata;
	if (!clip)
		return false;

	if (!clip->is_old())
		return false;

	const adv_bitmap* bitmap = clip->load();

	if (!bitmap) {
		cell->redraw = true; // force the redraw

		backdrop_update(index);

		cell->pos.redraw();

		return false;
	}

	// the space around it is cleared only by the first frame
	cell->pos.draw_backdrop(bitmap, backdrop_missing_color.background, clip->is_first());

	cell->pos.redraw();

	clip->unload();

	// ensure to fill the audio buffer
	play_poll();

	return true;
}

bool cell_manager::idle()
{
	bool late = false;

	// free the clips removed when in use
	int_clip_pool.reap();

	if (multiclip) {
		int highlight_index = -1;

		target_clock_t start = target_clock();
		target_clock_t stop = start + TARGET_CLOCKS_PER_SEC / 100; // limit update for 10 ms

		// search the highlight clip
		for (unsigned i = 0; i < backdrop_mac; ++i) {
			if (backdrop_map[i].highlight) {
				highlight_index = i;
			}
		}

		// always display the highlight clip
		if (highlight_index >= 0) {
			if (backdrop_map[highlight_index].cdata)
				backdrop_map[highlight_index].cdata->select();
			idle_update(highlight_index);
		}

		// update all the clip
		for (unsigned i = 0; i < backdrop_mac; ++i) {
			target_clock_t backdrop_box_new = target_clock();
			if (!is_box_flashing() || backdrop_box_new >= backdrop_box_last + TARGET_CLOCKS_PER_SEC / 20) {
				backdrop_box_last = backdrop_box_new;
				backdrop_box();
			}

			// increment the iterator
			++idle_iterator;
			if (idle_iterator >= backdrop_mac)
				idle_iterator = 0;

			if (idle_iterator != highlight_index) {
				idle_update(idle_iterator);

				// don't wait too much
				if (target_clock() > stop) {
					late = true;
					break;
				}
			}
		}
	} else {
		for (unsigned i = 0; i < backdrop_mac; ++i) {
			idle_update(i);
		}

		target_clock_t backdrop_box_new = target_clock();
		if (!is_box_flashing() || backdrop_box_new >= backdrop_box_last + TARGET_CLOCKS_PER_SEC / 20) {
			backdrop_box_last = backdrop_box_new;
			backdrop_box();
		}
	}

	ahead_idle(late);

	int_overlay();

	// render the screen
	if (late)
		video_display_set(0, 0); // do NOT wait for vsync
	else
		video_display_set(0, 1); // wait for vsync to not use 100% CPU

	// recheck if some clip is already old
	for (unsigned i = 0; i < backdrop_mac; ++i) {
		cell_t* cell = backdrop_map + i;
		clip_data* clip = cell->cdata;
		if (clip && clip->is_old())
			return false;
	}

	return true;
}

void cell_manager::clip_set(int index, const resource& res, unsigned aspectx, unsigned aspecty, bool restart)
{
	assert(index >= 0 && index < backdrop_mac);

	int_clip_cache->free(backdrop_map[index].cdata);

	backdrop_map[index].cdata = int_clip_cache->alloc(res, backdrop_map[index].pos.compute_format(aspectx, aspecty, backdrop_expand_factor, resizeeffect));

	if (backdrop_map[index].cdata) {
		if (restart)
			backdrop_map[index].cdata->rewind();
	}
}

void cell_manager::clip_clear(int index)
{
	assert(index >= 0 && index < backdrop_mac);

	int_clip_cache->free(backdrop_map[index].cdata);

	backdrop_map[index].cdata = 0;
}

void cell_manager::clip_start(int index)
{
	assert(index >= 0);

	for (unsigned i = 0; i < backdrop_mac; ++i) {
		if (backdrop_map[i].cdata
			&& (i == index || backdrop_map[i].cdata->is_waiting())) {
			backdrop_map[i].cdata->start();
		}
	}
}

bool cell_manager::clip_is_active(int index)
{
	assert(index >= 0);

	if (index >= backdrop_mac) {
		return false;
	}

	if (backdrop_map[index].cdata) {
		return backdrop_map[index].cdata->is_active();
	} else {
		return false;
	}
}

static class cell_manager* int_cell; // global cell manager

//---------------------------------------------------------------------------
// Backgrop/Clip Interface

void int_backdrop_init(const int_color& back_color, const int_color& back_box_color, unsigned Amac, unsigned Ainc, unsigned Aoutline, unsigned Acursor, double expand_factor, bool multiclip, int resizeeffect)
{
	int_cell = new cell_manager(back_color, back_box_color, Amac, Ainc, Aoutline, Acursor, expand_factor, multiclip, resizeeffect);
}

void int_backdrop_done()
{
	delete int_cell;
	int_cell = 0;
}

void int_backdrop_pos(int index, int x, int y, int dx, int dy)
{
	int_cell->pos_set(index, x, y, dx, dy);
}

void int_backdrop_set(int index, const resource& res, bool highlight, unsigned aspectx, unsigned aspecty)
{
	int_cell->backdrop_set(index, res, highlight, aspectx, aspecty);
}

void int_backdrop_redraw_all()
{
	if (int_cell)
		int_cell->backdrop_redraw_all();
}

void int_backdrop_ahead_begin()
{
	int_cell->ahead_begin();
}

void int_backdrop_ahead_add(int index, const resource& res, unsigned aspectx, unsigned aspecty)
{
	int_cell->ahead_add(index, res, aspectx, aspecty);
}

void int_backdrop_ahead_end()
{
	int_cell->ahead_end();
}

void int_backdrop_clear(int index, bool highlight)
{
	int_cell->backdrop_clear(index, highlight);
}

void int_clip_set(int index, const resource& res, unsigned aspectx, unsigned aspecty, bool restart)
{
	int_cell->clip_set(index, res, aspectx, aspecty, restart);
}

void int_clip_clear(int index)
{
	int_cell->clip_clear(index);
}

void int_clip_start(int index)
{
	if (int_cell)
		int_cell->clip_start(index);
}

bool int_clip_is_active(int index)
{
	if (int_cell)
		return int_cell->clip_is_active(index);
	else
		return true;
}

//---------------------------------------------------------------------------
// Put Interface

unsigned int_put_width(font_t font, char c)
{
	adv_bitmap* src = int_font[font]->data[(unsigned char)c];
	if (int_orientation & ADV_ORIENTATION_FLIP_XY)
		return src->size_y;
	else
		return src->size_x;
}

unsigned int_put_width(font_t font, const string& s)
{
	unsigned size = 0;
	for (unsigned i = 0; i < s.length(); ++i)
		size += int_put_width(font, s[i]);
	return size;
}

void int_put(font_t font, int x, int y, char c, const int_color& color)
{
	if (x >= 0 && y >= 0 && x + int_put_width(font, c) <= int_dx_get() && y + int_font_dy_get(font) <= int_dy_get()) {
		adv_bitmap* src = int_font[font]->data[(unsigned char)c];

		if (int_orientation & ADV_ORIENTATION_FLIP_XY)
			swap(x, y);
		if (int_orientation & ADV_ORIENTATION_FLIP_X)
			x = video_size_x() - src->size_x - x;
		if (int_orientation & ADV_ORIENTATION_FLIP_Y)
			y = video_size_y() - src->size_y - y;

		assert(x >= 0 && y >= 0 && x + src->size_x <= video_size_x() && y + src->size_y <= video_size_y());

		adv_font_put_char_map(int_font[font], video_foreground_bitmap, x, y, c, color.opaque);
	}
}

void int_put_alpha(font_t font, int x, int y, char c, const int_color& color)
{
	if (x >= 0 && y >= 0 && x + int_put_width(font, c) <= int_dx_get() && y + int_font_dy_get(font) <= int_dy_get()) {
		adv_bitmap* src = int_font[font]->data[(unsigned char)c];

		if (int_orientation & ADV_ORIENTATION_FLIP_XY)
			swap(x, y);
		if (int_orientation & ADV_ORIENTATION_FLIP_X)
			x = video_size_x() - src->size_x - x;
		if (int_orientation & ADV_ORIENTATION_FLIP_Y)
			y = video_size_y() - src->size_y - y;

		assert(x >= 0 && y >= 0 && x + src->size_x <= video_size_x() && y + src->size_y <= video_size_y());

		if (video_alpha_flag) {
			adv_bitmap* flat = adv_bitmap_alloc(src->size_x, src->size_y, video_alpha_bytes_per_pixel);

			adv_font_put_char_map(int_font[font], flat, 0, 0, c, color.alpha);

			adv_bitmap_put_alphaback(video_foreground_bitmap, x, y, video_color_def(), video_background_bitmap, x, y, flat, 0, 0, flat->size_x, flat->size_y, video_alpha_color_def);

			adv_bitmap_free(flat);
		} else {
			adv_font_put_char_map(int_font[font], video_foreground_bitmap, x, y, c, color.opaque);
		}
	}
}

void int_put_filled(font_t font, int x, int y, int dx, const string& s, const int_color& color)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		if (int_put_width(font, s[i]) <= dx) {
			int_put(font, x, y, s[i], color);
			x += int_put_width(font, s[i]);
			dx -= int_put_width(font, s[i]);
		} else
			break;
	}
	if (dx)
		int_clear(x, y, dx, int_font_dy_get(font), color.background);
}

void int_put_filled_center(font_t font, int x, int y, int dx, const string& s, const int_color& color)
{
	int width = int_put_width(font, s);
	if (width + 1 < dx) {
		int prefix_dx = (dx - width) / 2;
		int_clear(x, y, prefix_dx, int_font_dy_get(font), color.background);
		x += prefix_dx;
		dx -= prefix_dx;
	}

	int_put_filled(font, x, y, dx, s, color);
}

void int_put_filled_alpha(font_t font, int x, int y, int dx, const string& s, const int_color& color)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		if (int_put_width(font, s[i]) <= dx) {
			int_put_alpha(font, x, y, s[i], color);
			x += int_put_width(font, s[i]);
			dx -= int_put_width(font, s[i]);
		} else
			break;
	}
	if (dx)
		int_clear_alpha(x, y, dx, int_font_dy_get(font), color.background);
}

void int_put_special(font_t font, bool& in, int x, int y, int dx, const string& s, const int_color& c0, const int_color& c1, const int_color& c2)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		if (int_put_width(font, s[i]) <= dx) {
			if (s[i] == '(' || s[i] == '[')
				in = true;
			if (!in && isupper(s[i])) {
				int_put(font, x, y, s[i], c0);
			} else {
				int_put(font, x, y, s[i], in ? c1 : c2);
			}
			x += int_put_width(font, s[i]);
			dx -= int_put_width(font, s[i]);
			if (s[i] == ')' || s[i] == ']')
				in = false;
		} else
			break;
	}
	if (dx)
		int_clear(x, y, dx, int_font_dy_get(font), c0.background);
}

void int_put_special_center(font_t font, bool& in, int x, int y, int dx, const string& s, const int_color& c0, const int_color& c1, const int_color& c2)
{
	int width = int_put_width(font, s);
	if (width + 1 < dx) {
		int prefix_dx = (dx - width) / 2;
		int_clear(x, y, prefix_dx, int_font_dy_get(font), c0.background);
		x += prefix_dx;
		dx -= prefix_dx;
	}

	int_put_special(font, in, x, y, dx, s, c0, c1, c2);
}


void int_put_special_alpha(font_t font, bool& in, int x, int y, int dx, const string& s, const int_color& c0, const int_color& c1, const int_color& c2)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		if (int_put_width(font, s[i]) <= dx) {
			if (s[i] == '(' || s[i] == '[')
				in = true;
			if (!in && isupper(s[i])) {
				int_put_alpha(font, x, y, s[i], c0);
			} else {
				int_put_alpha(font, x, y, s[i], in ? c1 : c2);
			}
			x += int_put_width(font, s[i]);
			dx -= int_put_width(font, s[i]);
			if (s[i] == ')' || s[i] == ']')
				in = false;
		} else
			break;
	}

	if (dx)
		int_clear_alpha(x, y, dx, int_font_dy_get(font), c0.background);
}

void int_put(font_t font, int x, int y, const string& s, const int_color& color)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		int_put(font, x, y, s[i], color);
		x += int_put_width(font, s[i]);
	}
}

void int_put_alpha(font_t font, int x, int y, const string& s, const int_color& color)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		int_put_alpha(font, x, y, s[i], color);
		x += int_put_width(font, s[i]);
	}
}

unsigned int_put(font_t font, int x, int y, int dx, const string& s, const int_color& color)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		int width = int_put_width(font, s[i]);
		if (width > dx)
			return i;
		int_put(font, x, y, s[i], color);
		x += width;
		dx -= width;
	}
	return s.length();
}

unsigned int_put_alpha(font_t font, int x, int y, int dx, const string& s, const int_color& color)
{
	for (unsigned i = 0; i < s.length(); ++i) {
		int width = int_put_width(font, s[i]);
		if (width > dx)
			return i;
		int_put(font, x, y, s[i], color);
		x += width;
		dx -= width;
	}
	return s.length();
}

unsigned int_put_right(font_t font, int x, int y, int dx, const string& s, const int_color& color)
{
	unsigned size = int_put_width(font, s);
	return int_put(font, x + dx - size, y, dx, s, color);
}

unsigned int_put_right_alpha(font_t font, int x, int y, int dx, const string& s, const int_color& color)
{
	unsigned size = int_put_width(font, s);
	return int_put_alpha(font, x + dx - size, y, dx, s, color);
}

void int_clear(const adv_color_rgb& cbackground, const adv_color_rgb& coverscan)
{
	adv_pixel background = video_pixel_get(cbackground.red, cbackground.green, cbackground.blue);
	adv_pixel overscan = video_pixel_get(coverscan.red, coverscan.green, coverscan.blue);

	adv_bitmap_clear(video_foreground_bitmap, 0, 0, video_size_x(), video_size_y(), overscan);
	adv_bitmap_clear(video_background_bitmap, 0, 0, video_size_x(), video_size_y(), background);
}

void int_box(int x, int y, int dx, int dy, int width, const adv_color_rgb& color)
{
	int_clear(x, y, dx, width, color);
	int_clear(x, y + dy - width, dx, width, color);
	int_clear(x, y + width, width, dy - 2 * width, color);
	int_clear(x + dx - width, y + width, width, dy - 2 * width, color);
}

void int_clear(int x, int y, int dx, int dy, const adv_color_rgb& color)
{
	// clip
	if (x < 0) {
		dx += x;
		x = 0;
	}
	if (y < 0) {
		dy += y;
		y = 0;
	}
	if (x + dx > int_dx_get()) {
		dx = int_dx_get() - x;
	}
	if (y + dy > int_dy_get()) {
		dy = int_dy_get() - y;
	}
	if (dx <= 0 || dy <= 0)
		return;

	// rotate
	if (int_orientation & ADV_ORIENTATION_FLIP_XY) {
		swap(x, y);
		swap(dx, dy);
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_X)
		x = video_size_x() - dx - x;
	if (int_orientation & ADV_ORIENTATION_FLIP_Y)
		y = video_size_y() - dy - y;

	gen_clear_raw(x, y, dx, dy, color);
}

void int_clear_alpha(int x, int y, int dx, int dy, const adv_color_rgb& color)
{
	// clip
	if (x < 0) {
		dx += x;
		x = 0;
	}
	if (y < 0) {
		dy += y;
		y = 0;
	}
	if (x + dx > int_dx_get()) {
		dx = int_dx_get() - x;
	}
	if (y + dy > int_dy_get()) {
		dy = int_dy_get() - y;
	}
	if (dx <= 0 || dy <= 0)
		return;

	// rotate
	if (int_orientation & ADV_ORIENTATION_FLIP_XY) {
		swap(x, y);
		swap(dx, dy);
	}
	if (int_orientation & ADV_ORIENTATION_FLIP_X)
		x = video_size_x() - dx - x;
	if (int_orientation & ADV_ORIENTATION_FLIP_Y)
		y = video_size_y() - dy - y;

	gen_clear_alpha(x, y, dx, dy, color);
}

bool int_clip(const string& file, bool loop)
{
	unsigned aspectx = 0; // 0 stretch the bitmap to fill all the screen
	unsigned aspecty = 0;
	resource res = path_import(file);

	bool wait = true;

	int_backdrop_init(COLOR_MENU_BACKDROP, COLOR_MENU_BACKDROP, 1, 0, 0, 0, 1.0, false, COMBINE_NONE);

	int_backdrop_pos(0, 0, 0, int_dx_get(), int_dy_get());

	if (file_is_clip(file)) {
		int_clip_set(0, res, aspectx, aspecty, false);

		int_clip_start(0);

		// use the sound of the clip in place of the effect in progress
		bool sound = play_foreground_clip(res);

		int_update();

		while (!int_event_waiting() && int_clip_is_active(0)) {
		}

		// if the clip is interrupted, interrupt also its sound
		if (sound && int_clip_is_active(0))
			play_foreground_stop();

		int_clip_clear(0);

		if (loop)
			wait = false;
	} else {
		int_backdrop_set(0, res, false, aspectx, aspecty);

		int_update();
	}

	while (int_event_waiting()) {
		wait = false;
		int_event_get(false);
	}

	int_backdrop_done();

	return wait;
}

adv_bitmap* int_image_load(const string& file, adv_color_rgb* rgb_map, unsigned& rgb_max)
{
	adv_fz* f;
	f = fzopen(file.c_str(), "rb");
	if (!f) {
		log_std(("ERROR:text: error opening file %s\n", file.c_str()));
		return 0;
	}

	adv_bitmap* bitmap;

#ifdef USE_MP4
	if (file_is_clip_mp4(file)) {
		bitmap = mp4_image_load(f, &rgb_max);
	} else
#endif
	if (file.find(".mng") != string::npos) {
		adv_mng* mng;

		mng = adv_mng_init(f);
		if (mng == 0) {
			fzclose(f);
			return 0;
		}

		unsigned pix_width;
		unsigned pix_height;
		unsigned pix_pixel;
		unsigned char* dat_ptr;
		unsigned dat_size;
		unsigned char* pix_ptr;
		unsigned pix_scanline;
		unsigned char* pal_ptr;
		unsigned pal_size;
		unsigned tick;

		int r = adv_mng_read_done(mng, &pix_width, &pix_height, &pix_pixel, &dat_ptr, &dat_size, &pix_ptr, &pix_scanline, &pal_ptr, &pal_size, &tick, f);
		if (r != 0) {
			fzclose(f);
			return 0;
		}

		bitmap = adv_bitmap_import_palette(rgb_map, &rgb_max, pix_width, pix_height, pix_pixel, dat_ptr, dat_size, pix_ptr, pix_scanline, pal_ptr, pal_size);
		if (!bitmap) {
			free(dat_ptr);
			free(pal_ptr);
			fzclose(f);
			return 0;
		}

		free(pal_ptr);
	} else {
		bitmap = adv_bitmap_load_png(rgb_map, &rgb_max, f);
	}

	fzclose(f);
	return bitmap;
}

void int_image_buffer(adv_bitmap* bitmap, adv_color_rgb* rgb_map, unsigned rgb_max)
{
	struct video_pipeline_struct pipeline;
	unsigned combine = VIDEO_COMBINE_X_MEAN | VIDEO_COMBINE_Y_MEAN;

	video_pipeline_init(&pipeline);

	video_pipeline_target(&pipeline, video_background_buffer, video_buffer_line_size, video_color_def());

	uint32 palette32[256];
	uint16 palette16[256];
	uint8 palette8[256];
	if (bitmap->bytes_per_pixel == 1) {
		for (unsigned i = 0; i < rgb_max; ++i) {
			adv_pixel p = video_pixel_get(rgb_map[i].red, rgb_map[i].green, rgb_map[i].blue);
			palette32[i] = p;
			palette16[i] = p;
			palette8[i] = p;
		}
		video_pipeline_palette8(&pipeline, video_size_x(), video_size_y(), bitmap->size_x, bitmap->size_y, bitmap->bytes_per_scanline, bitmap->bytes_per_pixel, palette8, palette16, palette32, combine);
	} else {
		adv_color_def def = adv_png_color_def(bitmap->bytes_per_pixel);
		video_pipeline_direct(&pipeline, video_size_x(), video_size_y(), bitmap->size_x, bitmap->size_y, bitmap->bytes_per_scanline, bitmap->bytes_per_pixel, def, combine);
	}

	video_pipeline_blit(&pipeline, 0, 0, bitmap->ptr);

	video_pipeline_done(&pipeline);

	// copy also into the foreground
	memcpy(video_foreground_buffer, video_background_buffer, video_buffer_size);

	// invalidate all the backdrop if any
	int_backdrop_redraw_all();
}

void int_image_direct(adv_bitmap* bitmap, adv_color_rgb* rgb_map, unsigned rgb_max)
{
	struct video_pipeline_struct pipeline;
	unsigned combine = VIDEO_COMBINE_X_MEAN | VIDEO_COMBINE_Y_MEAN;

	video_pipeline_init(&pipeline);

	uint32 palette32[256];
	uint16 palette16[256];
	uint8 palette8[256];
	if (bitmap->bytes_per_pixel == 1) {
		for (unsigned i = 0; i < rgb_max; ++i) {
			adv_pixel p = video_pixel_get(rgb_map[i].red, rgb_map[i].green, rgb_map[i].blue);
			palette32[i] = p;
			palette16[i] = p;
			palette8[i] = p;
		}
		video_pipeline_palette8(&pipeline, video_size_x(), video_size_y(), bitmap->size_x, bitmap->size_y, bitmap->bytes_per_scanline, bitmap->bytes_per_pixel, palette8, palette16, palette32, combine);
	} else {
		adv_color_def def = adv_png_color_def(bitmap->bytes_per_pixel);
		video_pipeline_direct(&pipeline, video_size_x(), video_size_y(), bitmap->size_x, bitmap->size_y, bitmap->bytes_per_scanline, bitmap->bytes_per_pixel, def, combine);
	}

	video_write_lock();

	video_pipeline_blit(&pipeline, 0, 0, bitmap->ptr);

	video_write_unlock(0, 0, video_size_x(), video_size_y(), 0);

	video_display_set(0, 0);

	video_pipeline_done(&pipeline);
}

bool int_image(const string& file, unsigned& scale_x, unsigned& scale_y)
{
	adv_color_rgb rgb_map[256];
	unsigned rgb_max;

	adv_bitmap* bitmap = int_image_load(file, rgb_map, rgb_max);
	if (!bitmap) {
		log_std(("ERROR:text: error reading file %s\n", file.c_str()));
		return false;
	}

	scale_x = bitmap->size_x;
	scale_y = bitmap->size_y;

	int_image_buffer(bitmap, rgb_map, rgb_max);

	adv_bitmap_free(bitmap);

	return true;
}

//---------------------------------------------------------------------------
// Update Interface

void int_update_pre()
{
	int_updating_active = false;

	play_poll();

	if (int_cell) {
		int_cell->backdrop_update_all();

		int_cell->reduce();
	}
}

void int_update_post()
{
	play_poll();

	int_copy_partial(0, video_size_y());

	if (int_cell) {
		int_cell->backdrop_box();
	}

	// render the screen
	video_display_set(0, 0);

	play_poll();

	int_updating_active = true;
}

void int_update()
{
	int_update_pre();
	int_update_post();
}

static void input_poll()
{
	if (os_is_quit()) {
		event_push(EVENT_ESC);
	}

	int_joystick_move_raw_poll();
	int_mouse_move_raw_poll();
	event_poll();

	// detect if any key is pressed, and enable auto keyboard
	if (!int_keyboard_detected) {
		unsigned char code_map[KEYB_MAX];
		keyb_all_get(0, code_map);
		for (unsigned i = 0; i < KEYB_MAX; ++i)
			if (code_map[i])
				int_keyboard_detected = true;
	}
}

void int_idle_time_reset()
{
	int_idle_time_current = target_clock() / 1000000;
	int_last = EVENT_NONE;
}

void int_idle_0_enable(bool state)
{
	int_idle_0_state = state;
}

void int_idle_1_enable(bool state)
{
	int_idle_1_state = state;
}

void int_idle_2_enable(bool state, unsigned delay)
{
	int_idle_2_state = state;
	int_idle_2 = delay;
}

static void int_idle()
{
	target_clock_t now = target_clock() / 1000000;
	target_clock_t elapsed = now - int_idle_time_current;

	if (int_idle_0_state) {
		if (int_idle_0_rep != 0
			&& int_last == EVENT_IDLE_0
			&& elapsed >= int_idle_0_rep
		) {
			log_std(("text: push IDLE_0 repeat\n"));
			event_push_repeat(EVENT_IDLE_0);
		} else if (int_idle_0 != 0
			&& elapsed >= int_idle_0
		) {
			log_std(("text: push IDLE_0\n"));
			event_push_repeat(EVENT_IDLE_0);
		}
	}

	if (int_idle_1_state) {
		if (int_idle_1_rep != 0
			&& int_last == EVENT_IDLE_1
			&& elapsed >= int_idle_1_rep
		) {
			log_std(("text: push IDLE_1 repeat\n"));
			event_push_repeat(EVENT_IDLE_1);
		} else if (int_idle_1 != 0
			&& elapsed >= int_idle_1
		) {
			log_std(("text: push IDLE_1\n"));
			event_push_repeat(EVENT_IDLE_1);
		}
	}

	if (int_idle_2_state) {
		if (int_idle_2 != 0
			&& elapsed >= int_idle_2
		) {
			log_std(("text: push IDLE_2\n"));
			event_push_repeat(EVENT_IDLE_2);
		}
	}

	if (event_peek() == EVENT_NONE) {
		if (int_updating_active) {
			if (int_cell) {
				// idle only if there is time
				if (int_cell->idle()) {
					target_idle();
				} else {
					// we are late, allow to allocate 100% CPU
					target_yield();
				}
			} else {
				target_idle();
			}
		}
	}

	play_poll();
}

bool int_event_waiting()
{
	static target_clock_t input_poll_time = 0;
	static target_clock_t joy_idle_time = 0;

	// low level mute/unmute management
	while (event_peek() == EVENT_MUTE) {
		event_pop();
		play_mute_set(!play_mute_get());
	}

	target_clock_t now = target_clock();

	// if you ask for keypress, assume a not CPU intensive state
	int_idle();

	// poll low level state
	keyb_poll();
	mouseb_poll();
	if (joystickb_poll() < 0)
		int_joystick_removal = 1;

	// check if an input is detected and generate events at the polling frequency
	if (now - input_poll_time >= TARGET_CLOCKS_PER_SEC / 25) {
		input_poll_time = now;

		input_poll();
	}

	// check if a joystick needs auto calibration
	if (int_auto_calib && !int_keyboard_detected) {
		// check only if a joystick was removed, or no joystick is present
		if (int_joystick_removal || joystickb_count_get() == 0) {
			if (now - joy_idle_time >= TARGET_CLOCKS_PER_SEC) {
				joy_idle_time = now;

				// replug all joysticks
				int_joystick_replug();

				// if nothing found,
				if (joystickb_count_get() == 0) {
					log_std(("text: push CALIB"));
					event_push_repeat(EVENT_CALIBRATION);
				}
			}
		}
	}

	// low level mute/unmute management
	while (event_peek() == EVENT_MUTE) {
		event_pop();
		play_mute_set(!play_mute_get());
	}

	if (event_peek() != EVENT_NONE) {
		// something happened, restart the timers
		int_idle_time_current = target_clock() / 1000000;
		joy_idle_time = now;
		return 1;
	}

	return 0;
}

unsigned int_event_get(bool update_background)
{
	if (update_background)
		int_update();

	// wait for a keypress, internally a idle call is already done
	while (!int_event_waiting()) {
	}

#if 0 /* OSDEF: Save interface image, only for debugging. */
	if (event_peek() == EVENT_INS) {
		char name[256];
		static int ssn = 0;
		++ssn;

		snprintf(name, sizeof(name), "im%d.png", ssn);
		adv_fz* f = fzopen(name, "wb");
		if (f) {
			adv_png_write_def(video_size_x(), video_size_y(), video_color_def(), video_foreground_buffer, video_buffer_pixel_size, video_buffer_line_size, 0, 0, 0, f, 0);
			fzclose(f);
		}
	}
#endif

	return int_last = event_pop();
}

