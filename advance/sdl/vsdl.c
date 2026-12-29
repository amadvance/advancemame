/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2002, 2003, 2008 Andrea Mazzoleni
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

#if HAVE_CONFIG_H
#include <config.h>
#endif

#include "portable.h"

#include "vsdl.h"
#include "extra.h"
#include "video.h"
#include "log.h"
#include "ossdl.h"
#include "error.h"
#include "target.h"

#ifdef USE_KEYBOARD_SDL
#include "ksdl.h"
#endif

#if defined(USE_VIDEO_SVGALIB) || defined(USE_VIDEO_FB) || defined(USE_VIDEO_DRM)
#include "oslinux.h"
#endif

#include "SDL.h"

#ifdef USE_SMP
#include <pthread.h>
#endif

/* If defined it ensures to close any screen reference/handle when calling */
/* the sdl_done() function. It's required to allow to start subprocess */
/* which need exclusive access at the screen */
/* #define USE_VIDEO_RESTORE */

/***************************************************************************/
/* Options */

typedef struct sdl_internal_struct {
	adv_bool active; /**< !=0 if present. */
	adv_bool mode_active; /**< !=0 if mode set. */
	adv_bool lock_active; /**< !=0 if lock active. */
	unsigned flags; /**< Precomputed driver flags. */
	/* use a streaming texture for both output modes */
	SDL_Window* window; /**< Window. */
	unsigned window_size_x; /**< Window size. */
	unsigned window_size_y;
	SDL_Renderer* renderer; /**< Render. */
	SDL_Texture* texture; /**< Texture */
#ifdef USE_SMP
	pthread_t thread; /**< Main thread for renderer and texture */
#endif
	void* overlay_ptr; /**< Overlay data pointer. */
	void* overlay_alloc; /**< Overlay allocated data. */
	unsigned overlay_pitch; /**< Pitch of the overlay. */
	adv_bool overlay_vsync; /**< Update happens in the vsync. */
	adv_output output; /**< Output mode. */
	adv_cursor cursor; /**< Cursor mode. */
	unsigned overlay_size_x;
	unsigned overlay_size_y;
	unsigned index; /**< Screen index. */
	adv_bool gl_enable; /**< OpenGL output requested for the next modes. */
	adv_bool gl_es2; /**< OpenGL ES 2.0 can be used, when the newer versions are not available. */
	adv_bool (*gl_accept)(const char* renderer); /**< Check if a renderer can be used. */
	adv_bool gl_window; /**< The window was created requesting OpenGL. */
	adv_bool gl_es; /**< The context is OpenGL ES. */
	adv_bool gl_fresh; /**< No frame drawn yet with the context. */
	adv_bool gl_frame; /**< Frame started by the thread that keeps the context current. */
	SDL_GLContext gl_context; /**< Context, 0 without the OpenGL output. */
} sdl_internal;

static sdl_internal sdl_state;

static struct {
	adv_video_filter filter; /**< Filter of the stretched image. */
} sdl_option = { adv_video_filter_auto };

unsigned char* (*sdl_write_line)(unsigned y);

static adv_device DEVICE[] = {
	{ "auto", -1, "SDL video" },
	{ 0, 0, 0 }
};

/***************************************************************************/
/* Functions */

static adv_bool sdl_is_active(void)
{
	return sdl_state.active != 0;
}

static adv_bool sdl_mode_is_active(void)
{
	return sdl_state.mode_active != 0;
}

static unsigned sdl_flags(void)
{
	return sdl_state.flags;
}

#include "icondef.dat"

static void sdl_icon(SDL_Window* window)
{
	SDL_Surface* surface;
	unsigned x, y;
	uint32* data;

	data = malloc(ICON_SIZE * ICON_SIZE * 4);
	if (!data) {
		log_std(("video:sdl: Failed sdl_icon() in malloc()\n"));
		return;
	}

	for (y = 0; y < ICON_SIZE; ++y) {
		for (x = 0; x < ICON_SIZE; ++x) {
			unsigned mask = icon_mask[y * 4 + 3] | (icon_mask[y * 4 + 2] << 8) | (icon_mask[y * 4 + 1] << 16) | (icon_mask[y * 4 + 0] << 24);
			if (mask & (1 << (31 - x))) {
				unsigned pal = icon_pixel[y * ICON_SIZE + x] * 3;
				data[y * ICON_SIZE + x] = icon_palette[pal + 0]
					| (icon_palette[pal + 1] << 8)
					| (icon_palette[pal + 2] << 16)
					| 0xff000000;
			} else {
				data[y * ICON_SIZE + x] = 0;
			}
		}
	}

#if SDL_MAJOR_VERSION == 3
	surface = SDL_CreateSurfaceFrom(ICON_SIZE, ICON_SIZE, SDL_PIXELFORMAT_ABGR8888, data, ICON_SIZE * 4);
#else
	surface = SDL_CreateRGBSurfaceFrom(data, ICON_SIZE, ICON_SIZE, 32, ICON_SIZE * 4, 0xff, 0xff00, 0xff0000, 0xff000000);
#endif
	if (!surface) {
		log_std(("video:sdl: Failed sdl_icon() creating surface, %s\n", SDL_GetError()));
		free(data);
		return;
	}

	SDL_SetWindowIcon(window, surface);

#if SDL_MAJOR_VERSION == 3
	SDL_DestroySurface(surface);
#else
	SDL_FreeSurface(surface);
#endif

	free(data);
}

#if SDL_MAJOR_VERSION == 3
static adv_error sdl_display_info(SDL_DisplayMode* info_dm)
{
	SDL_DisplayID* displays;
	const SDL_DisplayMode* desktop;
	int display_mac;
	int display;
	int driver;

	displays = SDL_GetDisplays(&display_mac);
	if (!displays) {
		error_set("No displays available, %s.\n", SDL_GetError());
		return -1;
	}

	for (display = 0; display < display_mac; ++display) {
		SDL_DisplayMode** modes;
		int mode_mac;
		int mode;

		desktop = SDL_GetDesktopDisplayMode(displays[display]);
		if (desktop)
			log_std(("video:sdl: Display %u : %dx%d %g Hz\n", displays[display], desktop->w, desktop->h, desktop->refresh_rate));

		modes = SDL_GetFullscreenDisplayModes(displays[display], &mode_mac);
		if (!modes)
			continue;
		for (mode = 0; mode < mode_mac; ++mode)
			log_std(("video:sdl: Mode %d.%d : %dx%d %g Hz\n", display, mode, modes[mode]->w, modes[mode]->h, modes[mode]->refresh_rate));
		SDL_free(modes);
	}
	SDL_free(displays);

	for (driver = 0; driver < SDL_GetNumRenderDrivers(); ++driver)
		log_std(("video:sdl: Render name: %s\n", SDL_GetRenderDriver(driver)));

	desktop = SDL_GetDesktopDisplayMode(SDL_GetPrimaryDisplay());
	if (!desktop) {
		error_set("No current display mode, %s.\n", SDL_GetError());
		return -1;
	}
	*info_dm = *desktop;
	return 0;
}
#else
static adv_error sdl_display_info(SDL_DisplayMode* info_dm)
{
	int display, display_mac;
	int driver, driver_mac;

	display_mac = SDL_GetNumVideoDisplays();
	log_std(("video:sdl: SDL_GetNumVideoDisplays() -> %d\n", display_mac));
	for (display = 0; display < display_mac; ++display) {
		int mode;
		int mode_mac;
		SDL_DisplayMode dm;

		if (SDL_GetDesktopDisplayMode(display, &dm) != 0) {
			log_std(("video:sdl: Failed SDL_GetDesktopDisplayMode(%d, ...)\n", display));
			continue;
		}

		log_std(("video:sdl: SDL_GetDesktopDisplayMode(%d) -> %dx%d %d Hz\n", display, dm.w, dm.h, dm.refresh_rate));

		mode_mac = SDL_GetNumDisplayModes(display);
		if (mode_mac <= 0) {
			log_std(("video:sdl: Failed SDL_GetNumDisplayModes(%d)\n", display));
			continue;
		}

		log_std(("video:sdl: SDL_GetNumDisplayModes(%d) -> %d\n", display, mode_mac));

		for (mode = 0; mode < mode_mac; ++mode) {
			if (SDL_GetDisplayMode(display, mode, &dm) != 0) {
				log_std(("video:sdl: Failed SDL_GetDisplayMode(%d, %d, ...)\n", display, mode));
				continue;
			}

			log_std(("video:sdl: Mode %d.%d : %dx%d %d Hz\n", display, mode, dm.w, dm.h, dm.refresh_rate));
		}
	}

	driver_mac = SDL_GetNumRenderDrivers();
	log_std(("video:sdl: SDL_GetNumRenderDrivers -> %d\n", driver_mac));
	for (driver = 0; driver < driver_mac; ++driver) {
		SDL_RendererInfo ri;
		unsigned texture;

		if (SDL_GetRenderDriverInfo(driver, &ri) != 0) {
			log_std(("video:sdl: Failed SDL_GetRenderDriverInfo(%d, ...)\n", driver));
			continue;
		}

		log_std(("video:sdl: Render name: %s\n", ri.name));
		log_std(("video:sdl: flags:%s%s%s%s\n",
			ri.flags & SDL_RENDERER_SOFTWARE ? " SDL_RENDERER_SOFTWARE" : "",
			ri.flags & SDL_RENDERER_ACCELERATED ? " SDL_RENDERER_ACCELERATED" : "",
			ri.flags & SDL_RENDERER_PRESENTVSYNC ? " SDL_RENDERER_PRESENTVSYNC" : "",
			ri.flags & SDL_RENDERER_TARGETTEXTURE ? " SDL_RENDERER_TARGETTEXTURE" : ""
		));
		log_std(("video:sdl: max texture size: %ux%u\n", ri.max_texture_width, ri.max_texture_height));
		log_std(("video:sdl: num formats: %u\n", ri.num_texture_formats));
		for (texture = 0; texture < ri.num_texture_formats; ++texture)
			log_std(("video:sdl: pixel format: %s, %u\n", SDL_GetPixelFormatName(ri.texture_formats[texture]), SDL_BYTESPERPIXEL(ri.texture_formats[texture])));
	}

	log_std(("video:sdl: You can select the render with SDL_RENDER_DRIVER=\n"));

	if (SDL_GetDesktopDisplayMode(0, info_dm) != 0) {
		log_std(("ERROR: video:sdl: Failed SDL_GetDesktopDisplayMode(0, ...)\n"));
		error_set("No current display mode.\n");
		return -1;
	}

	return 0;
}
#endif

static adv_error sdl_init(int device_id, adv_output output, unsigned overlay_size, adv_cursor cursor)
{
	const adv_device* i;
	adv_bool has_window_manager;
	int driver, driver_mac;
	SDL_DisplayMode info_dm;

	adv_bool initialized_now;

	assert(!sdl_is_active());

	log_std(("video:sdl: sdl_init(id:%d,output:%d,overlay_size:%d)\n", device_id, (unsigned)output, overlay_size));

	memset(&sdl_state, 0, sizeof(sdl_state));
	initialized_now = 0;

	if (sizeof(sdl_video_mode) > MODE_DRIVER_MODE_SIZE_MAX) {
		error_set("Invalid structure size.\n");
		goto err;
	}

	if (!os_internal_sdl_get()) {
		error_set("Unsupported without the SDL library.\n");
		goto err;
	}

#if defined(USE_VIDEO_SVGALIB)
	if (os_internal_svgalib_is_video_active()) {
		error_set("Not compatible with SVGALIB video.\n");
		goto err;
	}
#endif

#if defined(USE_VIDEO_FB)
	if (os_internal_fb_is_video_active()) {
		error_set("Not compatible with FrameBuffer video.\n");
		goto err;
	}
#endif

#ifdef USE_VIDEO_DRM
	if (os_internal_drm_is_video_active()) {
		error_set("Not compatible with DRM/KMS video.\n");
		goto err;
	}
#endif

#ifdef USE_VC
	if (!target_wm()) {
		error_set("With VideoCore you can use SDL only from a Window Manager.\n");
		goto err;
	}
#endif

	sdl_state.cursor = cursor;

	i = DEVICE;
	while (i->name && i->id != device_id)
		++i;
	if (!i->name)
		goto err;

	if (SDL_WasInit(SDL_INIT_VIDEO) == 0) {
		log_std(("video:sdl: call SDL_InitSubSystem(SDL_INIT_VIDEO)\n"));

#if SDL_MAJOR_VERSION == 3
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
#else
		if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
#endif
			error_set("Unable to intialize the SDL library, %s.\n", SDL_GetError());
			goto err;
		}

		initialized_now = 1;
	}

	has_window_manager = target_wm();

	/* print info */
	driver_mac = SDL_GetNumVideoDrivers();
	log_std(("video:sdl: SDL_GetNumVideoDrivers() -> %d\n", driver_mac));
	for (driver = 0; driver < driver_mac; ++driver) {
		log_std(("video:sdl: Driver name: %s\n", SDL_GetVideoDriver(driver)));
	}

	log_std(("video:sdl: You can select the video driver with SDL_VIDEODRIVER=\n"));

	if (sdl_display_info(&info_dm) != 0)
		goto err_quit;

	if (output == adv_output_auto) {
		if (has_window_manager) {
#ifdef USE_VIDEO_RESTORE
			sdl_state.output = adv_output_window;
#else
			sdl_state.output = adv_output_overlay;
#endif
		} else {
			sdl_state.output = adv_output_overlay;
		}
	} else {
		sdl_state.output = output;
	}

	if (sdl_state.output == adv_output_window) {
		/* reduce a little to allow space for decorations */
		target_size_set(info_dm.w - info_dm.w / 8, info_dm.h - info_dm.h / 8);
	} else {
		target_size_set(info_dm.w, info_dm.h);
	}

	if (sdl_state.output == adv_output_window) {
		log_std(("video:sdl: use window output\n"));
		sdl_state.flags |= VIDEO_DRIVER_FLAGS_OUTPUT_WINDOW;
		sdl_state.flags |= VIDEO_DRIVER_FLAGS_MODE_BGR32 | VIDEO_DRIVER_FLAGS_DEFAULT_BGR32;
		sdl_state.flags |= VIDEO_DRIVER_FLAGS_MODE_YUY2;
	} else if (sdl_state.output == adv_output_overlay) {
		log_std(("video:sdl: use overlay output\n"));

		sdl_state.flags |= VIDEO_DRIVER_FLAGS_OUTPUT_OVERLAY;
		sdl_state.flags |= VIDEO_DRIVER_FLAGS_MODE_BGR32 | VIDEO_DRIVER_FLAGS_DEFAULT_BGR32;
		sdl_state.flags |= VIDEO_DRIVER_FLAGS_MODE_YUY2;
	} else if (sdl_state.output == adv_output_fullscreen) {
		error_set("The 'fullscreen' output mode is not available with SDL. Use the better 'overlay' mode.\n");
		goto err_quit;
	} else {
		error_set("Invalid output mode.\n");
		goto err_quit;
	}

#ifdef USE_VC /* only for Raspberry */
	if (has_window_manager) {
		/*
		 * In X the opengl/opengles/opengles2 renderers are slower than the software one.
		 *
		 * This applies to both the "-output overlay" and "-output window" modes.
		 *
		 * Verified with SDL2 2.0.5 and Raspbian "jessie" 6/1/2017 on Raspberry 3B+.
		 * Verified with SDL2 2.0.9 and Raspbian "buster" 26/9/2019 on Raspberry 4.
		 *
		 * You can override with the environment variable SDL_RENDER_DRIVER=...
		 */
		SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "software", SDL_HINT_DEFAULT);
	}
#endif

	/* avoid hot keys */
#if SDL_MAJOR_VERSION == 2
	SDL_SetHintWithPriority(SDL_HINT_GRAB_KEYBOARD, "1", SDL_HINT_DEFAULT);
#endif

#ifdef USE_VIDEO_RESTORE /* only for AdvanceMENU */
	/* avoid minimization of the menu when it starts a game */
	SDL_SetHintWithPriority(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0", SDL_HINT_DEFAULT);
#endif

	log_std(("video:sdl: current %ux%u\n", target_size_x(), target_size_y()));

	sdl_state.active = 1;

	return 0;

err_quit:
	if (initialized_now) {
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
	}
err:
	return -1;
}

void sdl_done(void)
{
	assert(sdl_is_active());
	assert(!sdl_mode_is_active());

	log_std(("video:sdl: sdl_done()\n"));

	if (SDL_WasInit(SDL_INIT_VIDEO) != 0) {
		log_std(("video:sdl: call SDL_QuitSubSystem(SDL_INIT_VIDEO)\n"));
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
	}

	sdl_state.active = 0;
}

static unsigned char* sdl_linear_write_line(unsigned y)
{
	assert(sdl_state.lock_active);

	return (unsigned char*)sdl_state.overlay_ptr + (unsigned)sdl_state.overlay_pitch * y;
}

#if SDL_MAJOR_VERSION == 3
static adv_error sdl_renderer_set(void)
{
	SDL_PropertiesID properties;
	const SDL_PixelFormat* formats;
	unsigned texture;

	sdl_state.renderer = SDL_CreateRenderer(sdl_state.window, 0);
	if (!sdl_state.renderer) {
		log_std(("ERROR:video:sdl: Failed SDL_CreateRenderer(), %s\n", SDL_GetError()));
		return -1;
	}

	/* some renderers cannot synchronize; keep rendering so vsync detection can reject them */
	if (!SDL_SetRenderVSync(sdl_state.renderer, sdl_state.overlay_vsync))
		log_std(("video:sdl: Failed SDL_SetRenderVSync(), %s\n", SDL_GetError()));

	log_std(("video:sdl: Renderer name: %s\n", SDL_GetRendererName(sdl_state.renderer)));
	properties = SDL_GetRendererProperties(sdl_state.renderer);
	log_std(("video:sdl: max texture size: %" SDL_PRIs64 "\n", SDL_GetNumberProperty(properties, SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0)));
	formats = SDL_GetPointerProperty(properties, SDL_PROP_RENDERER_TEXTURE_FORMATS_POINTER, 0);
	if (formats) {
		for (texture = 0; formats[texture] != SDL_PIXELFORMAT_UNKNOWN; ++texture)
			log_std(("video:sdl: pixel format: %s, %u\n", SDL_GetPixelFormatName(formats[texture]), SDL_BYTESPERPIXEL(formats[texture])));
	}
	return 0;
}
#else
static adv_error sdl_renderer_set(void)
{
	SDL_RendererInfo ri;
	unsigned texture;
	Uint32 flags;

	flags = SDL_RENDERER_ACCELERATED;
	if (sdl_state.overlay_vsync)
		flags |= SDL_RENDERER_PRESENTVSYNC;
	sdl_state.renderer = SDL_CreateRenderer(sdl_state.window, -1, flags);
	if (sdl_state.renderer == 0) {
		log_std(("ERROR:video:sdl: Failed SDL_CreateRenderer(), %s\n", SDL_GetError()));
		return -1;
	}

	if (SDL_GetRendererInfo(sdl_state.renderer, &ri) != 0) {
		log_std(("ERROR:video:sdl: Failed SDL_GetRendererInfo(), %s\n", SDL_GetError()));
		return -1;
	}

	log_std(("video:sdl: Renderer name: %s\n", ri.name));
	log_std(("video:sdl: flags:%s%s%s%s\n",
		ri.flags & SDL_RENDERER_SOFTWARE ? " SDL_RENDERER_SOFTWARE" : "",
		ri.flags & SDL_RENDERER_ACCELERATED ? " SDL_RENDERER_ACCELERATED" : "",
		ri.flags & SDL_RENDERER_PRESENTVSYNC ? " SDL_RENDERER_PRESENTVSYNC" : "",
		ri.flags & SDL_RENDERER_TARGETTEXTURE ? " SDL_RENDERER_TARGETTEXTURE" : ""
	));
	log_std(("video:sdl: max texture size: %ux%u\n", ri.max_texture_width, ri.max_texture_height));
	log_std(("video:sdl: num formats: %u\n", ri.num_texture_formats));
	for (texture = 0; texture < ri.num_texture_formats; ++texture)
		log_std(("video:sdl: pixel format: %s, %u\n", SDL_GetPixelFormatName(ri.texture_formats[texture]), SDL_BYTESPERPIXEL(ri.texture_formats[texture])));

	return 0;
}
#endif

/**
 * Make the context current in the calling thread, or release it.
 */
static adv_error sdl_gl_current(adv_bool current)
{
#if SDL_MAJOR_VERSION == 3
	if (!SDL_GL_MakeCurrent(sdl_state.window, current ? sdl_state.gl_context : 0)) {
#else
	if (SDL_GL_MakeCurrent(sdl_state.window, current ? sdl_state.gl_context : 0) != 0) {
#endif
		log_std(("ERROR:video:sdl: Failed SDL_GL_MakeCurrent(), %s\n", SDL_GetError()));
		return -1;
	}
	return 0;
}

/**
 * Set the attributes of the context, before creating the window.
 */
static void sdl_gl_attributes(adv_bool es, int major, int minor)
{
	SDL_GL_ResetAttributes();
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, es ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, major);
	SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, minor);
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
	/* the frame is composed with flat layers, depth and stencil are only in the framebuffer of the game */
	SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
	SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
}

static void sdl_gl_done(void)
{
	if (sdl_state.gl_context) {
#if SDL_MAJOR_VERSION == 3
		SDL_GL_DestroyContext(sdl_state.gl_context);
#else
		SDL_GL_DeleteContext(sdl_state.gl_context);
#endif
		sdl_state.gl_context = 0;
	}
}

/**
 * Create the context, desktop first and then ES, with ES 2.0 only if the
 * renderer supports it.
 * It is released before returning, as the frames can be drawn by another
 * thread.
 */
static adv_error sdl_gl_set(void)
{
	const unsigned char* (*get_string)(unsigned name);
	const unsigned char* renderer;
	static const struct {
		adv_bool es;
		int major;
		int minor;
	} versions[] = { { 0, 3, 3 }, { 1, 3, 0 }, { 1, 2, 0 } };
	int count = sdl_state.gl_es2 ? 3 : 2;
	adv_bool es = 0;
	int i;

	for (i = 0; i < count; ++i) {
		es = versions[i].es;
		sdl_gl_attributes(es, versions[i].major, versions[i].minor);
		sdl_state.gl_context = SDL_GL_CreateContext(sdl_state.window);
		if (sdl_state.gl_context)
			break;
		log_std(("video:sdl: no OpenGL%s %d.%d context, %s\n", es ? " ES" : "", versions[i].major, versions[i].minor, SDL_GetError()));
	}
	if (!sdl_state.gl_context)
		return -1;

	get_string = (void*)SDL_GL_GetProcAddress("glGetString");
	renderer = get_string ? get_string(0x1F01 /* GL_RENDERER */) : 0;
	if (!renderer || !sdl_state.gl_accept((const char*)renderer)) {
		sdl_gl_done();
		return -1;
	}

	sdl_state.gl_es = es;
	sdl_state.gl_fresh = 1;
	sdl_state.gl_frame = 0;
	SDL_GL_SetSwapInterval(sdl_state.overlay_vsync);
	log_std(("video:sdl: OpenGL%s output\n", es ? " ES" : ""));

	return sdl_gl_current(0);
}

static adv_error sdl_gl_scroll(adv_bool waitvsync)
{
	adv_bool frame = sdl_state.gl_frame;

	/* the vsync measure presents without drawing, possibly from another thread */
	if (!frame && sdl_gl_current(1) != 0)
		return -1;

	if (waitvsync != sdl_state.overlay_vsync) {
		SDL_GL_SetSwapInterval(waitvsync);
		sdl_state.overlay_vsync = waitvsync;
	}

	SDL_GL_SwapWindow(sdl_state.window);

	/*
	 * Outside Linux the main thread changes the video mode, and it cannot
	 * destroy a context that is current in the thread that draws.
	 */
#ifdef __linux__
	if (!frame)
#endif
	{
		sdl_state.gl_frame = 0;
		return sdl_gl_current(0);
	}

	return 0;
}

static void sdl_gl_enable(adv_bool enable, adv_bool es2, adv_bool (*accept)(const char* renderer))
{
	sdl_state.gl_enable = enable;
	sdl_state.gl_es2 = es2;
	sdl_state.gl_accept = accept;
}

static adv_bool sdl_gl_is_active(void)
{
	return sdl_state.gl_context != 0;
}

static adv_bool sdl_gl_is_es(void)
{
	return sdl_state.gl_es;
}

static void* sdl_gl_proc_get(const char* name)
{
	return (void*)SDL_GL_GetProcAddress(name);
}

static int sdl_gl_begin(unsigned* framebuffer, unsigned* size_x, unsigned* size_y)
{
	int fresh = sdl_state.gl_fresh;
	int width = 0;
	int height = 0;

	if (!sdl_state.gl_frame) {
		if (sdl_gl_current(1) != 0)
			return -1;
		sdl_state.gl_frame = 1;
	}
	sdl_state.gl_fresh = 0;
	*framebuffer = 0;

	/* the full screen window is bigger than the mode, and it can get its size some time after the creation */
#if SDL_MAJOR_VERSION == 3
	SDL_GetWindowSizeInPixels(sdl_state.window, &width, &height);
#else
	SDL_GL_GetDrawableSize(sdl_state.window, &width, &height);
#endif
	*size_x = width > 0 ? width : sdl_state.overlay_size_x;
	*size_y = height > 0 ? height : sdl_state.overlay_size_y;
	return fresh;
}

static const adv_video_gl sdl_gl = {
	.enable = sdl_gl_enable,
	.is_active = sdl_gl_is_active,
	.is_es = sdl_gl_is_es,
	.proc_get = sdl_gl_proc_get,
	.begin = sdl_gl_begin
};

static void sdl_overlay_done(void)
{
	sdl_gl_done();
	if (sdl_state.texture) {
		SDL_DestroyTexture(sdl_state.texture);
		sdl_state.texture = 0;
	}
	if (sdl_state.renderer) {
		SDL_DestroyRenderer(sdl_state.renderer);
		sdl_state.renderer = 0;
	}
}

static adv_error sdl_overlay_set(void)
{
	unsigned format;
	unsigned width;
	Uint32 query_format;
	int query_width;
	int query_height;

	sdl_overlay_done();

	if (sdl_renderer_set() != 0)
		goto err;

	switch (sdl_state.index) {
	case MODE_FLAGS_INDEX_BGR32 :
		/* BGR32 leaves the high byte unused, so the texture must not interpret it as alpha */
#if SDL_MAJOR_VERSION == 3
		format = SDL_PIXELFORMAT_XRGB8888;
#else
		format = SDL_PIXELFORMAT_RGB888;
#endif
		width = sdl_state.overlay_size_x;
		break;
	case MODE_FLAGS_INDEX_YUY2 :
		format = SDL_PIXELFORMAT_YUY2;
		/*
		 * The SDL YUY2 format uses 16 bits pixel with alternate U and V,
		 * To represent a full color we need two of them.
		 */
		width = sdl_state.overlay_size_x * 2;
		break;
	default :
		log_std(("ERROR:video:sdl: Invalid index\n"));
		goto err;
	}

	sdl_state.texture = SDL_CreateTexture(sdl_state.renderer,
			format,
			SDL_TEXTUREACCESS_STREAMING,
			width, sdl_state.overlay_size_y
	);
	if (sdl_state.texture == 0) {
		log_std(("ERROR:video:sdl: Failed SDL_CreateTexture(), %s\n", SDL_GetError()));
		goto err;
	}

	/* for default nearest, to preserve the software scaler output */
#if SDL_MAJOR_VERSION == 3
	SDL_SetTextureScaleMode(sdl_state.texture, sdl_option.filter == adv_video_filter_linear ? SDL_SCALEMODE_LINEAR : SDL_SCALEMODE_NEAREST);
#elif SDL_VERSION_ATLEAST(2, 0, 12)
	SDL_SetTextureScaleMode(sdl_state.texture, sdl_option.filter == adv_video_filter_linear ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
#endif
#if SDL_MAJOR_VERSION == 3
	SDL_PropertiesID properties = SDL_GetTextureProperties(sdl_state.texture);
	query_format = SDL_GetNumberProperty(properties, SDL_PROP_TEXTURE_FORMAT_NUMBER, 0);
	query_width = SDL_GetNumberProperty(properties, SDL_PROP_TEXTURE_WIDTH_NUMBER, 0);
	query_height = SDL_GetNumberProperty(properties, SDL_PROP_TEXTURE_HEIGHT_NUMBER, 0);
#else
	if (SDL_QueryTexture(sdl_state.texture, &query_format, 0, &query_width, &query_height) != 0) {
		log_std(("ERROR:video:sdl: Failed SDL_QueryTexture, %s\n", SDL_GetError()));
		goto err;
	}
#endif

	log_std(("video:sdl: using texture %dx%d %s %u\n", query_width, query_height, SDL_GetPixelFormatName(query_format), SDL_BYTESPERPIXEL(query_format)));

#ifdef USE_SMP
	/*
	 * Keep track of the main thread.
	 * The "renderer" and "texture" are specific of the thread.
	 */
	sdl_state.thread = pthread_self();
#endif
	return 0;

err:
	/* release partial resources here, including when recreation fails during rendering */
	sdl_overlay_done();
	return -1;
}

void sdl_write_lock(void)
{
	assert(!sdl_state.lock_active);

	sdl_state.lock_active = 1;
}

void sdl_write_unlock(unsigned x, unsigned y, unsigned size_x, unsigned size_y, adv_bool waitvsync)
{
	assert(sdl_state.lock_active);

	sdl_state.lock_active = 0;
}

static SDL_Window* sdl_window_create(Uint32 flags)
{
#if SDL_MAJOR_VERSION == 3
	if (sdl_state.output == adv_output_overlay)
		flags |= SDL_WINDOW_FULLSCREEN;
	return SDL_CreateWindow(os_internal_sdl_title_get(),
			sdl_state.overlay_size_x, sdl_state.overlay_size_y, flags);
#else
	if (sdl_state.output == adv_output_overlay)
		flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
	return SDL_CreateWindow(os_internal_sdl_title_get(),
			SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED,
			sdl_state.overlay_size_x, sdl_state.overlay_size_y, flags);
#endif
}

adv_error sdl_mode_set(const sdl_video_mode* mode)
{
	adv_bool initialized_now = 0;
	adv_bool window_created = 0;

	assert(sdl_is_active());
	assert(!sdl_mode_is_active());

	log_std(("video:sdl: sdl_mode_set()\n"));

	/* reopen the screen if needed */
	if (SDL_WasInit(SDL_INIT_VIDEO) == 0) {
		log_std(("video:sdl: call SDL_InitSubSystem(SDL_INIT_VIDEO)\n"));
#if SDL_MAJOR_VERSION == 3
		if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
#else
		if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) {
#endif
			log_std(("video:sdl: SDL_InitSubSystem(SDL_INIT_VIDEO) failed, %s\n", SDL_GetError()));
			error_set("Unable to initialize the SDL video, %s", SDL_GetError());
			goto err;
		}
		initialized_now = 1;
	}

#ifdef USE_KEYBOARD_SDL
	/* clear all the keyboard state, it depends on the video and */
	/* you can miss some key releases on a mode change */
	keyb_sdl_event_release_all();
#endif

	switch (mode->index) {
	case MODE_FLAGS_INDEX_BGR32 :
	case MODE_FLAGS_INDEX_YUY2 :
		sdl_state.index = mode->index;
		break;
	default :
		error_set("Color mode not supported.");
		goto err_quit;
	}

	sdl_state.overlay_size_x = mode->size_x;
	sdl_state.overlay_size_y = mode->size_y;

	sdl_state.overlay_pitch = ALIGN_UNSIGNED(sdl_state.overlay_size_x * 4, ALIGN);

	sdl_state.overlay_alloc = malloc(sdl_state.overlay_size_y * sdl_state.overlay_pitch + ALIGN);
	if (!sdl_state.overlay_alloc) {
		error_set("Low memory.");
		goto err_quit;
	}

	sdl_state.overlay_ptr = ALIGN_PTR(sdl_state.overlay_alloc, ALIGN);

	/* always initialize with vsync to allow to measure it */
	sdl_state.overlay_vsync = 1;

	/* on fast video mode change, we don't destroy the window */
	if (sdl_state.window != 0
		&& sdl_state.output == adv_output_window
		&& (sdl_state.window_size_x != sdl_state.overlay_size_x || sdl_state.window_size_y != sdl_state.overlay_size_y)
	) {
		/* destroy the window if the size change */
		SDL_DestroyWindow(sdl_state.window);
		sdl_state.window = 0;
	}
	/* the OpenGL support is a property of the window */
	if (sdl_state.window != 0 && sdl_state.gl_window != sdl_state.gl_enable) {
		SDL_DestroyWindow(sdl_state.window);
		sdl_state.window = 0;
	}
	if (sdl_state.window == 0) {
		Uint32 gl_flags = 0;
		if (sdl_state.gl_enable) {
			sdl_gl_attributes(0, 3, 3);
			gl_flags = SDL_WINDOW_OPENGL;
		}
		sdl_state.gl_window = sdl_state.gl_enable;
		sdl_state.window_size_x = sdl_state.overlay_size_x;
		sdl_state.window_size_y = sdl_state.overlay_size_y;
		sdl_state.window = sdl_window_create(gl_flags);
		/* without any OpenGL driver the window is not created, continue with the normal output */
		if (sdl_state.window == 0 && gl_flags != 0) {
			log_std(("video:sdl: no OpenGL window, %s\n", SDL_GetError()));
			sdl_state.window = sdl_window_create(0);
		}
		window_created = sdl_state.window != 0;
	}
	if (sdl_state.window == 0) {
		log_std(("ERROR:video:sdl: Failed SDL_CreateWindow(), %s\n", SDL_GetError()));
		error_set("Unable to set the SDL video mode.");
		goto err_buffer;
	}

	sdl_icon(sdl_state.window);

	/* without a context continue with the normal output, the caller checks is_active() */
	if ((!sdl_state.gl_enable || sdl_gl_set() != 0) && sdl_overlay_set() != 0) {
		error_set("Unable to set the SDL video mode.");
		goto err_window;
	}

	/*
	 * Grab mouse and keyboard, but not in window mode.
	 *
	 * This must be done after creating the renderer, because SDL can recreate
	 * the window to get the graphics context it needs, and the new window
	 * loses the relative mouse mode. Without it the pointer stops at the
	 * screen border and no more movement is reported.
	 */
	if (sdl_state.output != adv_output_window) {
#if SDL_MAJOR_VERSION == 3
		SDL_SetWindowMouseGrab(sdl_state.window, true);
		SDL_SetWindowKeyboardGrab(sdl_state.window, true);
		SDL_SetWindowRelativeMouseMode(sdl_state.window, true);
#else
		SDL_SetWindowGrab(sdl_state.window, SDL_TRUE);

		/* set the mouse movements as relative */
		SDL_SetRelativeMouseMode(SDL_TRUE);
#endif
	}

	/* disable the mouse cursor on fullscreen mode */
	adv_bool show_cursor = sdl_state.cursor == adv_cursor_on
		|| (sdl_state.cursor == adv_cursor_auto && sdl_state.output == adv_output_window);
#if SDL_MAJOR_VERSION == 3
	if (show_cursor)
		SDL_ShowCursor();
	else
		SDL_HideCursor();
#else
	SDL_ShowCursor(show_cursor ? SDL_ENABLE : SDL_DISABLE);

	/* enable window manager events */
	SDL_EventState(SDL_SYSWMEVENT, SDL_ENABLE);
#endif

	/* write handler */
	sdl_write_line = sdl_linear_write_line;

	sdl_state.mode_active = 1;
	return 0;

err_window:
	/* keep a cached window from the previous mode available for a retry */
	if (window_created) {
		SDL_DestroyWindow(sdl_state.window);
		sdl_state.window = 0;
	}
err_buffer:
	free(sdl_state.overlay_alloc);
	sdl_state.overlay_alloc = 0;
	sdl_state.overlay_ptr = 0;
err_quit:
	/* release only the video subsystem reference acquired by this attempt */
	if (initialized_now)
		SDL_QuitSubSystem(SDL_INIT_VIDEO);
err:
	return -1;
}

void sdl_mode_done(adv_bool restore)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	log_std(("video:sdl: sdl_mode_done()\n"));

	free(sdl_state.overlay_alloc);
	sdl_state.overlay_alloc = 0;
	sdl_state.overlay_ptr = 0;
	sdl_overlay_done();

	/* destroy the window only if "restore" is selected */
	if (restore) {
		if (sdl_state.window) {
			SDL_DestroyWindow(sdl_state.window);
			sdl_state.window = 0;
		}
	}

	sdl_state.mode_active = 0;
}

adv_error sdl_mode_change(const sdl_video_mode* mode)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	log_std(("video:sdl: sdlb_mode_change()\n"));

	sdl_mode_done(0);
	return sdl_mode_set(mode);
}

unsigned sdl_virtual_x(void)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	return sdl_state.overlay_size_x;
}

unsigned sdl_virtual_y(void)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	return sdl_state.overlay_size_y;
}

unsigned sdl_adjust_bytes_per_page(unsigned bytes_per_page)
{
	bytes_per_page = (bytes_per_page + 0xFFFF) & ~0xFFFF;
	return bytes_per_page;
}

unsigned sdl_bytes_per_scanline(void)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	return sdl_state.overlay_pitch;
}

adv_color_def sdl_color_def(void)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	return color_def_make_from_index(sdl_state.index);
}

void sdl_wait_vsync(void)
{
	assert(sdl_is_active() && sdl_mode_is_active());
}

adv_error sdl_scroll(unsigned offset, adv_bool waitvsync)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	if (offset != 0)
		return -1;

	/* normalize to 0 1 */
	waitvsync = waitvsync != 0;

	if (sdl_state.gl_context)
		return sdl_gl_scroll(waitvsync);

/* SDL_RenderSetVSync is available only from 2.0.18 */
#if SDL_VERSION_ATLEAST(2, 0, 18)
	/* update vsync only in the owning thread; otherwise the renderer must be recreated */
	if (
		sdl_state.texture != 0
		&& waitvsync != sdl_state.overlay_vsync
#ifdef USE_SMP
		&& sdl_state.thread == pthread_self()
#endif
	) {
		log_std(("video:sdl: change renderer vsync. New vsync=%d\n", waitvsync));
#if SDL_MAJOR_VERSION == 3
		/* a new SDL3 renderer sets vsync with the same call, so recreating it cannot help; */
		/* keep rendering and let the vsync measure reject an unsynchronized output */
		if (!SDL_SetRenderVSync(sdl_state.renderer, waitvsync))
			log_std(("video:sdl: Failed SDL_SetRenderVSync(), %s\n", SDL_GetError()));
		sdl_state.overlay_vsync = waitvsync;
#else
		/* keep the previous state on failure, so the renderer is recreated with the vsync flag */
		if (SDL_RenderSetVSync(sdl_state.renderer, waitvsync) == 0)
			sdl_state.overlay_vsync = waitvsync;
#endif
	}
#endif

	/* reset the renderer if the thread or vsync change, */
	/* or retry if a previous recreation failed leaving no texture */
	if (
		sdl_state.texture == 0
		|| waitvsync != sdl_state.overlay_vsync
#ifdef USE_SMP
		|| sdl_state.thread != pthread_self()
#endif
	) {
		log_std(("video:sdl: recompute renderer for thread/vsync change\n"));
		sdl_state.overlay_vsync = waitvsync;
		if (sdl_overlay_set() != 0)
			return -1;
	}

#if SDL_MAJOR_VERSION == 3
	if (!SDL_UpdateTexture(sdl_state.texture, 0, sdl_state.overlay_ptr, sdl_state.overlay_pitch)) {
#else
	if (SDL_UpdateTexture(sdl_state.texture, 0, sdl_state.overlay_ptr, sdl_state.overlay_pitch) != 0) {
#endif
		log_std(("ERROR:video:sdl: Failed SDL_UpdateTexture(), %s\n", SDL_GetError()));
	}

#if SDL_MAJOR_VERSION == 3
	if (!SDL_RenderTexture(sdl_state.renderer, sdl_state.texture, 0, 0)) {
#else
	if (SDL_RenderCopy(sdl_state.renderer, sdl_state.texture, 0, 0) != 0) {
#endif
		log_std(("ERROR:video:sdl: Failed SDL_RenderCopy(), %s\n", SDL_GetError()));
	}

	SDL_RenderPresent(sdl_state.renderer);

	return 0;
}

adv_error sdl_scanline_set(unsigned byte_length)
{
	assert(sdl_is_active() && sdl_mode_is_active());

	if (byte_length != sdl_bytes_per_scanline())
		return -1;

	return 0;
}

adv_error sdl_palette8_set(const adv_color_rgb* palette, unsigned start, unsigned count, adv_bool waitvsync)
{
	/* streaming textures do not support palette modes */
	return -1;
}

#define DRIVER(mode) ((sdl_video_mode*)(&mode->driver_mode))

/**
 * Import information for one video mode.
 * \return 0 if successful
 */
adv_error sdl_mode_import(adv_mode* mode, const sdl_video_mode* sdl_mode)
{
	log_debug(("video:sdl: sdl_mode_import()\n"));

	snprintf(mode->name, MODE_NAME_MAX, "sdl_%dx%dx%d", sdl_mode->size_x, sdl_mode->size_y, index_bits_per_pixel(sdl_mode->index));

	*DRIVER(mode) = *sdl_mode;

	mode->driver = &video_sdl_driver;
	mode->flags = (mode->flags & MODE_FLAGS_USER_MASK) | sdl_mode->index;
	/*
	 * Always assume that vsync is supported.
	 * If it's not the measure will be wrong and the vsync rejected at higher level.
	 */
	mode->flags |= MODE_FLAGS_RETRACE_SCROLL_SYNC;
	mode->size_x = sdl_mode->size_x;
	mode->size_y = sdl_mode->size_y;
	mode->vclock = 0;
	mode->hclock = 0;
	if (sdl_mode->size_y <= 300)
		mode->scan = 1; /* assume doublescan */
	else
		mode->scan = 0; /* assume singlescan */

	return 0;
}

adv_error sdl_mode_generate(sdl_video_mode* mode, const adv_crtc* crtc, unsigned flags)
{
	log_debug(("video:sdl: sdl_mode_generate(x:%d, y:%d)\n", crtc->hde, crtc->vde));

	if (!crtc_is_fake(crtc)) {
		error_nolog_set("Programmable modes not supported.\n");
		return -1;
	}

	switch (flags & MODE_FLAGS_INDEX_MASK) {
	case MODE_FLAGS_INDEX_BGR32 :
	case MODE_FLAGS_INDEX_YUY2 :
		break;
	default :
		error_nolog_set("Index mode not supported.\n");
		return -1;
	}

	mode->size_x = crtc->hde;
	mode->size_y = crtc->vde;
	mode->index = flags & MODE_FLAGS_INDEX_MASK;

	return 0;
}

int sdl_mode_compare(const sdl_video_mode* a, const sdl_video_mode* b)
{
	COMPARE_RETURN(a->index, b->index);
	COMPARE_RETURN(a->size_y, b->size_y);
	COMPARE_RETURN(a->size_x, b->size_x);
	return 0;
}

void sdl_crtc_container_insert_default(adv_crtc_container* cc)
{
	log_std(("video:sdl: sdl_crtc_container_insert_default()\n"));
}

void sdl_reg(adv_conf* context)
{
}

adv_error sdl_load(adv_conf* context)
{
	sdl_option.filter = conf_int_get_default(context, "device_video_filter");
	return 0;
}

/***************************************************************************/
/* Driver */

static adv_error sdl_mode_set_void(const void* mode)
{
	return sdl_mode_set((const sdl_video_mode*)mode);
}

static adv_error sdl_mode_change_void(const void* mode)
{
	return sdl_mode_change((const sdl_video_mode*)mode);
}

static adv_error sdl_mode_import_void(adv_mode* mode, const void* sdl_mode)
{
	return sdl_mode_import(mode, (const sdl_video_mode*)sdl_mode);
}

static adv_error sdl_mode_generate_void(void* mode, const adv_crtc* crtc, unsigned flags)
{
	return sdl_mode_generate((sdl_video_mode*)mode, crtc, flags);
}

static int sdl_mode_compare_void(const void* a, const void* b)
{
	return sdl_mode_compare((const sdl_video_mode*)a, (const sdl_video_mode*)b);
}

static unsigned sdl_mode_size(void)
{
	return sizeof(sdl_video_mode);
}

adv_video_driver video_sdl_driver = {
	"sdl",
	DEVICE,
	sdl_load,
	sdl_reg,
	sdl_init,
	sdl_done,
	sdl_flags,
	sdl_mode_set_void,
	sdl_mode_change_void,
	sdl_mode_done,
	sdl_virtual_x,
	sdl_virtual_y,
	0,
	0,
	sdl_bytes_per_scanline,
	sdl_adjust_bytes_per_page,
	sdl_color_def,
	sdl_write_lock,
	sdl_write_unlock,
	&sdl_write_line,
	sdl_wait_vsync,
	sdl_scroll,
	sdl_scanline_set,
	sdl_palette8_set,
	sdl_mode_size,
	0,
	sdl_mode_generate_void,
	sdl_mode_import_void,
	sdl_mode_compare_void,
	sdl_crtc_container_insert_default,
	0, /* no abort, SDL is not async-signal-safe and the window system or the kernel releases the display at exit */
	&sdl_gl
};

/***************************************************************************/
/* Internal interface */

int os_internal_sdl_is_video_active(void)
{
	return sdl_is_active();
}

int os_internal_sdl_is_video_mode_active(void)
{
	return sdl_is_active() && sdl_mode_is_active();
}

void* os_internal_sdl_window_get(void)
{
	return sdl_state.window;
}

