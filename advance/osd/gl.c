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

/** \file
 * OpenGL output.
 *
 * Composes the image drawn by the renderer of an emulated 3D hardware with
 * the bitmap of the emulator and with the user interface. Everything runs
 * in the thread that draws the frames, the only one that uses OpenGL.
 */

#include "portable.h"

#include "emu.h"
#include "glue.h"

#include "advance.h"

#include "gles2.h"

/** Biggest scale of the images, to limit the work of the GPU with the 4K screens. */
#define GL_SCALE_MAX 4

/** Bitmap drawn over the image. */
struct gl_layer {
	GLuint texture;
	unsigned size_x; /**< Size of the texture. */
	unsigned size_y;
};

/** Transformation from the coordinates of a bitmap to the ones of the target. */
struct gl_view {
	unsigned orientation;
	double pos_x; /**< Origin of the visible area, in the final orientation. */
	double pos_y;
	double flip_x; /**< Position of the mirrored origin, used only when flipped. */
	double flip_y;
	double scale_x; /**< From pixels to normalized device coordinates. */
	double scale_y;
	double offset_x;
	double offset_y;
};

static struct {
	adv_bool supported; /**< The emulated graphics hardware has a renderer. */
	adv_bool es2_supported; /**< The renderer can be used also with OpenGL ES 2.0. */
	const struct osd_gl_renderer* renderer; /**< Renderer of the emulator, 0 before the start of the game. */
	adv_bool renderer_started; /**< The renderer has its objects in the context. */
	const adv_video_gl* output; /**< OpenGL output in use, 0 if not active. */
	struct osd_gl_api api;
	GLuint image_program;
	GLuint layer_program;
	GLuint vertex_array;
	GLuint vertex_buffer;
	/*
	 * Rows of the bitmap of the game written by the emulation for the next
	 * frame. Only the emulation thread uses them, and advance_gl_layer_take()
	 * moves them in the frame, because the emulation can write the bitmap
	 * while the previous frame is drawn.
	 */
	unsigned write_first;
	unsigned write_last;
	unsigned game_first; /**< Rows of the bitmap of the game not transparent in the frame drawn. */
	unsigned game_last;
	struct gl_layer game;
	struct gl_layer ui;
	uint32* ui_ptr; /**< Bitmap of the user interface. */
	unsigned ui_size_x;
	unsigned ui_size_y;
	struct osd_gl_image image; /**< Image of the last frame. */
	float scale_x; /**< Scale of the images, for each pixel of the bitmap of the game. */
	float scale_y;
	GLuint capture_framebuffer;
	GLuint capture_texture;
	unsigned capture_size_x;
	unsigned capture_size_y;
	uint32* capture_ptr;
	struct osd_bitmap capture;
	adv_bool frame_flag; /**< The frame was started and it can be captured. */
} GL;

static const char* const GL_ATTRIBUTES[] = { "position", "coord", 0 };

static const char GL_VERTEX[] =
	"in vec2 position;\n"
	"in vec2 coord;\n"
	"out vec2 uv;\n"
	"void main() { uv = coord; gl_Position = vec4(position, 0.0, 1.0); }\n";

static const char GL_FRAGMENT_IMAGE[] =
	"in vec2 uv;\n"
	"out vec4 pixel;\n"
	"uniform sampler2D tex;\n"
	"void main() { pixel = vec4(texture(tex, uv).rgb, 1.0); }\n";

/* the bitmaps are BGR, multiplied by the alpha, and the high byte is the transparency, 255 if not visible */
static const char GL_FRAGMENT_LAYER[] =
	"in vec2 uv;\n"
	"out vec4 pixel;\n"
	"uniform sampler2D tex;\n"
	"void main() { vec4 c = texture(tex, uv); pixel = vec4(c.bgr, 1.0 - c.a); }\n";

static GLuint gl_shader(const struct osd_gl_api* gl, GLenum type, const char* source)
{
	const char* sources[3];
	GLuint shader;
	GLint ok;

	/* the programs must not use more than the minimum versions, also with better drivers */
	sources[0] = gl->is_es
		? "#version 300 es\nprecision highp float;\nprecision highp int;\nprecision mediump sampler2D;\n"
		: "#version 330 core\n";
	sources[1] = source;
	sources[2] = "";
	if (gl->is_es2) {
		sources[0] = type == GL_VERTEX_SHADER ? GLES2_VERTEX_BEGIN : GLES2_FRAGMENT_BEGIN;
		if (type == GL_FRAGMENT_SHADER)
			sources[2] = GLES2_FRAGMENT_END;
	}

	shader = gl->CreateShader(type);
	gl->ShaderSource(shader, 3, sources, 0);
	gl->CompileShader(shader);
	gl->GetShaderiv(shader, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char text[1024] = { 0 };
		gl->GetShaderInfoLog(shader, sizeof(text), 0, text);
		log_std(("ERROR:emu:gl: shader error %s\n%s\n", text, source));
	}
	return shader;
}

GLuint osd_gl_program(const struct osd_gl_api* gl, const char* vertex, const char* fragment, const char* const* attributes)
{
	GLuint program = gl->CreateProgram();
	GLuint vs = gl_shader(gl, GL_VERTEX_SHADER, vertex);
	GLuint fs = gl_shader(gl, GL_FRAGMENT_SHADER, fragment);
	GLint ok;
	unsigned i;

	gl->AttachShader(program, vs);
	gl->AttachShader(program, fs);
	for (i = 0; attributes[i]; ++i)
		gl->BindAttribLocation(program, i, attributes[i]);
	gl->LinkProgram(program);
	gl->DeleteShader(vs);
	gl->DeleteShader(fs);
	gl->GetProgramiv(program, GL_LINK_STATUS, &ok);
	if (!ok) {
		char text[1024] = { 0 };
		gl->GetProgramInfoLog(program, sizeof(text), 0, text);
		log_std(("ERROR:emu:gl: program error %s\n", text));
		return 0;
	}
	return program;
}

void osd_gl_clear_depth(const struct osd_gl_api* gl, GLfloat depth)
{
	if (gl->is_es)
		gl->ClearDepthf(depth);
	else
		gl->ClearDepth(depth);
}

void osd_gl_output_scale(float* scale_x, float* scale_y)
{
	*scale_x = MAX(1, MIN(GL.scale_x, GL_SCALE_MAX));
	*scale_y = MAX(1, MIN(GL.scale_y, GL_SCALE_MAX));
}

GLuint osd_gl_target_resize(const struct osd_gl_api* gl, GLuint framebuffer, GLuint texture, int texture_width, int texture_height, int width, int height)
{
	GLuint target;

	gl->GenTextures(1, &target);
	gl->BindTexture(GL_TEXTURE_2D, target);
	gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	if (texture) {
		GLuint source;

		/* the screens not drawn again must stay visible */
		gl->GenFramebuffers(1, &source);
		gl->BindFramebuffer(GL_FRAMEBUFFER, source);
		gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
		gl->BindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer);
		gl->FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
		gl->Disable(GL_SCISSOR_TEST);
		gl->ColorMask(1, 1, 1, 1);
		gl->BlitFramebuffer(0, 0, texture_width, texture_height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_LINEAR);
		gl->BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
		gl->DeleteFramebuffers(1, &source);
		gl->DeleteTextures(1, &texture);
	} else {
		gl->BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
		gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);
	}

	return target;
}

void osd_gl_renderer_set(const struct osd_gl_renderer* renderer)
{
	GL.renderer = renderer;
	GL.renderer_started = 0;
}

int osd_gl_run(void (*function)(void* arg), void* arg)
{
	/* the graphic thread changes the state of the renderer */
	osd2_game_bitmap_wait();
	if (!GL.renderer || !GL.renderer_started)
		return -1;
	osd2_video_thread_run(function, arg);
	return 0;
}

int osd_gl_is_active(void)
{
	return GL.output != 0;
}

/**
 * Extend a range of rows, empty if the limits are equal.
 */
static void gl_row_add(unsigned* first, unsigned* last, unsigned add_first, unsigned add_last)
{
	if (add_first >= add_last)
		return;
	if (*first == *last) {
		*first = add_first;
		*last = add_last;
	} else {
		if (*first > add_first)
			*first = add_first;
		if (*last < add_last)
			*last = add_last;
	}
}

void osd_gl_layer_write(int min_y, int max_y)
{
	/* the limits are inverted if everything is clipped */
	if (min_y <= max_y)
		gl_row_add(&GL.write_first, &GL.write_last, min_y, max_y + 1);
}

/**
 * Move in the bitmap of a frame the rows written by the emulation.
 * All the frames must reach advance_gl_layer_clear(), also if skipped, else
 * the rows remain dirty.
 */
void advance_gl_layer_take(struct osd_bitmap* bitmap)
{
	bitmap->layer_first = GL.write_first;
	bitmap->layer_last = GL.write_last;
	GL.write_first = GL.write_last = 0;
}

/**
 * Load the functions and create the objects in a new context.
 */
static adv_error gl_start(void)
{
	static const struct {
		const char* name;
		size_t offset;
	} functions[] = {
#define F(ret, name, args) { "gl" #name, offsetof(struct osd_gl_api, name) \
},
		OSD_GL_FUNCTIONS(F)
#undef F
	};
	struct osd_gl_api* gl = &GL.api;
	const char* unused;
	const char* version;
	unsigned i;

	gl->is_es = GL.output->is_es();
	unused = gl->is_es ? "glClearDepth" : "glClearDepthf";

	/*
	 * The version of the context ensures the functions. The check is only to
	 * report a broken driver instead of crashing, and it's not complete as GLX
	 * returns an address also for the functions that do not exist.
	 */
	for (i = 0; i < sizeof(functions) / sizeof(functions[0]); ++i) {
		void* proc = GL.output->proc_get(functions[i].name);
		if (!proc && strcmp(functions[i].name, unused) != 0) {
			/* not in OpenGL 3.3, the users check it */
			if (strcmp(functions[i].name, "glInvalidateFramebuffer") != 0) {
				log_std(("ERROR:emu:gl: function %s not available\n", functions[i].name));
				return -1;
			}
			log_std(("emu:gl: function %s not available\n", functions[i].name));
		}
		memcpy((char*)gl + functions[i].offset, &proc, sizeof(proc));
	}
	version = (const char*)gl->GetString(GL_VERSION);
	log_std(("emu:gl: %s, %s, %s\n", gl->GetString(GL_VENDOR), gl->GetString(GL_RENDERER), version));

	gl->is_es2 = strncmp(version, "OpenGL ES 2.", 12) == 0;
	if (gl->is_es2 && advance_gles2_init(gl, GL.output->proc_get) != 0)
		return -1;

	memset(&GL.game, 0, sizeof(GL.game));
	memset(&GL.ui, 0, sizeof(GL.ui));
	GL.capture_framebuffer = 0;
	GL.capture_size_x = GL.capture_size_y = 0;

	GL.image_program = osd_gl_program(gl, GL_VERTEX, GL_FRAGMENT_IMAGE, GL_ATTRIBUTES);
	GL.layer_program = osd_gl_program(gl, GL_VERTEX, GL_FRAGMENT_LAYER, GL_ATTRIBUTES);
	if (!GL.image_program || !GL.layer_program)
		return -1;
	gl->GenVertexArrays(1, &GL.vertex_array);
	gl->BindVertexArray(GL.vertex_array);
	gl->GenBuffers(1, &GL.vertex_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, GL.vertex_buffer);
	gl->EnableVertexAttribArray(0);
	gl->EnableVertexAttribArray(1);
	gl->VertexAttribPointer(0, 2, GL_FLOAT, 0, 4 * sizeof(GLfloat), 0);
	gl->VertexAttribPointer(1, 2, GL_FLOAT, 0, 4 * sizeof(GLfloat), (const void*)(2 * sizeof(GLfloat)));

	GL.renderer_started = 0;
	return 0;
}

/**
 * Draw a rectangle of a bitmap with the bound texture.
 */
static void gl_quad(const struct gl_view* view, double x0, double y0, double x1, double y1, double u0, double v0, double u1, double v1)
{
	const struct osd_gl_api* gl = &GL.api;
	GLfloat vertex[4][4];
	unsigned i;

	for (i = 0; i < 4; ++i) {
		double x = i & 1 ? x1 : x0;
		double y = i & 2 ? y1 : y0;

		if (view->orientation & OSD_ORIENTATION_SWAP_XY)
			SWAP(double, x, y);
		if (view->orientation & OSD_ORIENTATION_FLIP_X)
			x = view->flip_x - x;
		if (view->orientation & OSD_ORIENTATION_FLIP_Y)
			y = view->flip_y - y;
		vertex[i][0] = (x - view->pos_x) * view->scale_x + view->offset_x;
		vertex[i][1] = (y - view->pos_y) * view->scale_y + view->offset_y;
		vertex[i][2] = i & 1 ? u1 : u0;
		vertex[i][3] = i & 2 ? v1 : v0;
	}
	gl->BufferData(GL_ARRAY_BUFFER, sizeof(vertex), vertex, GL_STREAM_DRAW);
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void gl_filter(GLenum filter)
{
	GL.api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	GL.api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	GL.api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	GL.api.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static adv_bool gl_row_is_transparent(const uint32* row, unsigned count)
{
	uint32 diff = 0;
	unsigned i;

	for (i = 0; i < count; ++i)
		diff |= row[i] ^ OSD_GL_TRANSPARENT;
	return diff == 0;
}

/**
 * Reduce a range of rows to the ones with something visible.
 */
static void gl_row_reduce(const uint32* ptr, unsigned pitch, unsigned size_x, unsigned* first, unsigned* last)
{
	while (*first < *last && gl_row_is_transparent(ptr + *first * pitch, size_x))
		++*first;
	while (*first < *last && gl_row_is_transparent(ptr + (*last - 1) * pitch, size_x))
		--*last;
}

static void gl_row_clear(uint32* ptr, unsigned pitch, unsigned size_x, unsigned first, unsigned last)
{
	unsigned x, y;

	for (y = first; y < last; ++y)
		for (x = 0; x < size_x; ++x)
			ptr[y * pitch + x] = OSD_GL_TRANSPARENT;
}

/**
 * Draw some rows of a bitmap over the image.
 */
static void gl_layer_draw(struct gl_layer* layer, const struct gl_view* view, const uint32* ptr, unsigned pitch, unsigned size_x, unsigned size_y, unsigned first, unsigned last, GLenum filter)
{
	const struct osd_gl_api* gl = &GL.api;

	if (first == last)
		return;

	if (layer->size_x != size_x || layer->size_y != size_y) {
		if (layer->texture)
			gl->DeleteTextures(1, &layer->texture);
		gl->GenTextures(1, &layer->texture);
		gl->BindTexture(GL_TEXTURE_2D, layer->texture);
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size_x, size_y, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
		layer->size_x = size_x;
		layer->size_y = size_y;
	} else {
		gl->BindTexture(GL_TEXTURE_2D, layer->texture);
	}
	gl_filter(filter);
	gl->PixelStorei(GL_UNPACK_ROW_LENGTH, pitch);
	gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, first, size_x, last - first, GL_RGBA, GL_UNSIGNED_BYTE, ptr + first * pitch);
	gl->PixelStorei(GL_UNPACK_ROW_LENGTH, 0);

	gl->UseProgram(GL.layer_program);
	gl->Enable(GL_BLEND);
	/* the colors are already multiplied by the alpha, also after the filter */
	gl->BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	gl_quad(view, 0, first, size_x, last, 0, (double)first / size_y, 1, (double)last / size_y);
	gl->Disable(GL_BLEND);
}

/**
 * Find the visible rows of the bitmap of the game, and prepare them to be drawn.
 */
static void gl_game_prepare(const struct osd_bitmap* bitmap)
{
	uint32* ptr = bitmap->ptr;
	unsigned pitch = bitmap->bytes_per_scanline / 4;
	unsigned x, y;

	gl_row_reduce(ptr, pitch, bitmap->size_x, &GL.game_first, &GL.game_last);

	/* the emulation gives no meaning at the high byte, all the other pixels are opaque */
	for (y = GL.game_first; y < GL.game_last; ++y) {
		uint32* row = ptr + y * pitch;
		for (x = 0; x < bitmap->size_x; ++x)
			row[x] = row[x] == OSD_GL_TRANSPARENT ? OSD_GL_TRANSPARENT : row[x] & 0xffffff;
	}
}

static void gl_state(unsigned framebuffer, unsigned size_x, unsigned size_y)
{
	const struct osd_gl_api* gl = &GL.api;

	gl->BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_STENCIL_TEST);
	gl->Disable(GL_CULL_FACE);
	gl->Disable(GL_BLEND);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Disable(GL_DITHER);
	gl->Viewport(0, 0, size_x, size_y);
	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindVertexArray(GL.vertex_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, GL.vertex_buffer);
}

static void gl_image_draw(const struct gl_view* view, GLenum filter)
{
	const struct osd_gl_api* gl = &GL.api;
	const struct osd_gl_image* image = &GL.image;

	if (!image->texture)
		return;
	gl->BindTexture(GL_TEXTURE_2D, image->texture);
	gl_filter(filter);
	gl->UseProgram(GL.image_program);
	gl_quad(view, image->x, image->y, image->x + image->width, image->y + image->height,
		image->u0, image->v0, image->u1, image->v1);
}

static void gl_border_clear(void)
{
	UINT32 c = GL.image.border;

	GL.api.ClearColor(((c >> 16) & 0xff) / 255.0f, ((c >> 8) & 0xff) / 255.0f, (c & 0xff) / 255.0f, 1);
	GL.api.Clear(GL_COLOR_BUFFER_BIT);
}

/**
 * Draw a frame.
 * \return 0 on success, otherwise the game can't continue as the emulation
 * relies on this renderer.
 */
adv_error advance_gl_frame(struct advance_video_context* context, struct advance_ui_context* ui_context, const struct osd_bitmap* bitmap)
{
	const struct osd_gl_api* gl = &GL.api;
	struct gl_view view = { 0 };
	unsigned framebuffer;
	unsigned output_x, output_y; /* size of the framebuffer */
	unsigned size_x = video_size_x();
	unsigned size_y = video_size_y();
	unsigned visible_x = context->state.mode_visible_size_x;
	unsigned visible_y = context->state.mode_visible_size_y;
	unsigned dst_x = (size_x - visible_x) / 2;
	unsigned dst_y = (size_y - visible_y) / 2;
	int clip_x0, clip_y0, clip_x1, clip_y1;
	GLenum filter;
	float scale_x, scale_y;
	int ret;

	GL.game_first = bitmap->layer_first;
	GL.game_last = bitmap->layer_last;
	GL.frame_flag = 0;
	ret = GL.output->begin(&framebuffer, &output_x, &output_y);
	if (ret < 0)
		return -1;
	if (ret > 0 && gl_start() != 0)
		return -1;

	/*
	 * The video mode selects the resolution of the images, with all the video
	 * drivers. The full screen window of SDL can be bigger than the mode, and
	 * it must not increase the resolution. If it's smaller, the additional
	 * pixels would be lost.
	 */
	scale_x = (float)visible_x * MIN(output_x, size_x) / size_x / context->state.game_visible_size_x;
	scale_y = (float)visible_y * MIN(output_y, size_y) / size_y / context->state.game_visible_size_y;
	if (context->config.blit_orientation & OSD_ORIENTATION_SWAP_XY)
		SWAP(float, scale_x, scale_y);
	if (GL.scale_x != scale_x || GL.scale_y != scale_y) {
		GL.scale_x = scale_x;
		GL.scale_y = scale_y;
		log_std(("emu:gl: image scale %gx%g\n", scale_x, scale_y));
	}

	/* the first frames can be drawn before the start of the game */
	if (GL.renderer) {
		if (!GL.renderer_started) {
			if (GL.renderer->start(gl) != 0)
				return -1;
			GL.renderer_started = 1;
		}
		GL.renderer->render(&GL.image);
	} else {
		memset(&GL.image, 0, sizeof(GL.image));
	}

	view.orientation = context->config.blit_orientation;
	view.pos_x = context->state.game_used_pos_x + context->state.game_visible_pos_x;
	view.pos_y = context->state.game_used_pos_y + context->state.game_visible_pos_y;
	view.flip_x = 2 * context->state.game_used_pos_x + context->state.game_used_size_x;
	view.flip_y = 2 * context->state.game_used_pos_y + context->state.game_used_size_y;
	view.scale_x = 2.0 * visible_x / context->state.game_visible_size_x / size_x;
	view.scale_y = -2.0 * visible_y / context->state.game_visible_size_y / size_y;
	view.offset_x = 2.0 * dst_x / size_x - 1;
	view.offset_y = 1 - 2.0 * dst_y / size_y;

	/* for default nearest, to look like the software rendering */
	filter = video_filter() == adv_video_filter_linear ? GL_LINEAR : GL_NEAREST;

	/* the normalized coordinates are relative to the video mode, and the viewport stretches it to the output */
	gl_state(framebuffer, output_x, output_y);
	gl->ClearColor(0, 0, 0, 1);
	gl->Clear(GL_COLOR_BUFFER_BIT);

	/* nothing of the game goes outside its visible area */
	gl->Enable(GL_SCISSOR_TEST);
	clip_x0 = dst_x * output_x / size_x;
	clip_y0 = (size_y - dst_y - visible_y) * output_y / size_y;
	clip_x1 = ((dst_x + visible_x) * output_x + size_x - 1) / size_x;
	clip_y1 = ((size_y - dst_y) * output_y + size_y - 1) / size_y;
	gl->Scissor(clip_x0, clip_y0, clip_x1 - clip_x0, clip_y1 - clip_y0);
	if (GL.image.border)
		gl_border_clear();
	gl_image_draw(&view, filter);

	if (advance_ui_direct_active(ui_context)) {
		unsigned pos_x = view.pos_x;
		unsigned pos_y = view.pos_y;
		unsigned area_x = context->state.game_visible_size_x;
		unsigned area_y = context->state.game_visible_size_y;

		if (view.orientation & OSD_ORIENTATION_SWAP_XY) {
			SWAP(unsigned, pos_x, pos_y);
			SWAP(unsigned, area_x, area_y);
		}
		advance_ui_direct_update(ui_context, (unsigned char*)bitmap->ptr + pos_y * bitmap->bytes_per_scanline + pos_x * 4,
			area_x, area_y, bitmap->bytes_per_scanline, context->state.game_color_def, context->state.palette_map, context->state.palette_total);
		gl_row_add(&GL.game_first, &GL.game_last, pos_y, pos_y + area_y);
	}
	/* a snapshot still needs the bitmap, clear it later */
	gl_game_prepare(bitmap);
	gl_layer_draw(&GL.game, &view, bitmap->ptr, bitmap->bytes_per_scanline / 4, bitmap->size_x, bitmap->size_y, GL.game_first, GL.game_last, filter);
	gl->Disable(GL_SCISSOR_TEST);

	if (advance_ui_buffer_active(ui_context)) {
		struct gl_view ui_view = { 0 };
		unsigned first, last;

		ui_view.orientation = context->config.user_orientation;
		ui_view.flip_x = size_x;
		ui_view.flip_y = size_y;
		ui_view.scale_x = 2.0 / size_x;
		ui_view.scale_y = -2.0 / size_y;
		ui_view.offset_x = -1;
		ui_view.offset_y = 1;
		if (ui_view.orientation & OSD_ORIENTATION_SWAP_XY)
			SWAP(unsigned, size_x, size_y);

		if (GL.ui_size_x != size_x || GL.ui_size_y != size_y) {
			free(GL.ui_ptr);
			GL.ui_ptr = malloc(size_x * size_y * 4);
			GL.ui_size_x = size_x;
			GL.ui_size_y = size_y;
			gl_row_clear(GL.ui_ptr, size_x, size_x, 0, size_y);
		}
		advance_ui_buffer_update(ui_context, GL.ui_ptr, size_x, size_y, size_x * 4,
			color_def_make_rgb_from_sizelenpos(4, 8, 16, 8, 8, 8, 0), context->state.palette_map, context->state.palette_total);
		first = 0;
		last = size_y;
		gl_row_reduce(GL.ui_ptr, size_x, size_x, &first, &last);
		gl_layer_draw(&GL.ui, &ui_view, GL.ui_ptr, size_x, size_x, size_y, first, last, filter);
		gl_row_clear(GL.ui_ptr, size_x, size_x, first, last);
	}

	GL.frame_flag = 1;
	return 0;
}

/**
 * Read back the frame just drawn, in the format of the bitmap of the game.
 * It waits the GPU, use it only for the snapshots.
 */
const struct osd_bitmap* advance_gl_capture(const struct osd_bitmap* bitmap)
{
	const struct osd_gl_api* gl = &GL.api;
	unsigned size_x = bitmap->size_x;
	unsigned size_y = bitmap->size_y;
	struct gl_view view = { 0 };
	unsigned i;

	if (!GL.frame_flag)
		return bitmap;

	if (GL.capture_size_x != size_x || GL.capture_size_y != size_y) {
		if (!GL.capture_framebuffer)
			gl->GenFramebuffers(1, &GL.capture_framebuffer);
		else
			gl->DeleteTextures(1, &GL.capture_texture);
		gl->GenTextures(1, &GL.capture_texture);
		gl->BindTexture(GL_TEXTURE_2D, GL.capture_texture);
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, size_x, size_y, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
		gl_filter(GL_NEAREST);
		gl->BindFramebuffer(GL_FRAMEBUFFER, GL.capture_framebuffer);
		gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, GL.capture_texture, 0);
		free(GL.capture_ptr);
		GL.capture_ptr = malloc(size_x * size_y * 4);
		GL.capture_size_x = size_x;
		GL.capture_size_y = size_y;
	}

	/* the first row read is the bottom one, so draw the bitmap without the usual vertical flip */
	view.scale_x = 2.0 / size_x;
	view.scale_y = 2.0 / size_y;
	view.offset_x = view.offset_y = -1;

	gl_state(GL.capture_framebuffer, size_x, size_y);
	gl_border_clear();
	gl_image_draw(&view, GL_NEAREST);
	gl_layer_draw(&GL.game, &view, bitmap->ptr, bitmap->bytes_per_scanline / 4, size_x, size_y, GL.game_first, GL.game_last, GL_NEAREST);
	gl->ReadPixels(0, 0, size_x, size_y, GL_RGBA, GL_UNSIGNED_BYTE, GL.capture_ptr);
	for (i = 0; i < size_x * size_y; ++i) {
		uint32 c = GL.capture_ptr[i];
		GL.capture_ptr[i] = ((c & 0xff) << 16) | (c & 0xff00) | ((c >> 16) & 0xff);
	}

	GL.capture.ptr = GL.capture_ptr;
	GL.capture.size_x = size_x;
	GL.capture.size_y = size_y;
	GL.capture.bytes_per_scanline = size_x * 4;
	return &GL.capture;
}

/**
 * Make the bitmap of the game transparent, after the last use in a frame.
 * \param skip_flag The frame was not drawn, so only the emulation wrote the bitmap.
 */
void advance_gl_layer_clear(const struct osd_bitmap* bitmap, adv_bool skip_flag)
{
	gl_row_clear(bitmap->ptr, bitmap->bytes_per_scanline / 4, bitmap->size_x,
		skip_flag ? bitmap->layer_first : GL.game_first, skip_flag ? bitmap->layer_last : GL.game_last);
}

/**
 * Declare if the emulated graphics hardware can be rendered with OpenGL, and
 * if OpenGL ES 2.0 is enough. Call it before setting the first video mode.
 */
void advance_gl_support(adv_bool supported, adv_bool es2_supported)
{
	memset(&GL, 0, sizeof(GL));
	GL.supported = supported;
	GL.es2_supported = es2_supported;
}

/**
 * If the OpenGL rendering is in use for the running game.
 */
adv_bool advance_gl_is_active(void)
{
	return GL.output != 0;
}

/**
 * If the current video mode has the OpenGL output, and it can't be written
 * in the usual way.
 */
adv_bool advance_gl_mode_is_active(void)
{
	const adv_video_gl* output = video_current_driver()->gl;

	return output != 0 && output->is_active();
}

/**
 * Check if an OpenGL renderer can be used.
 * The ones running in the CPU are slower than the software rendering, so
 * they are used only if explicitly requested.
 */
static adv_bool gl_renderer_accept(const char* renderer)
{
	static const char* const software[] = {
		"llvmpipe", "softpipe", "Software Rasterizer", "SWR", "SwiftShader", "GDI Generic", "Microsoft Basic Render", 0
	};
	unsigned i;

	if (CONTEXT.global.config.render == RENDER_OPENGL)
		return 1;
	for (i = 0; software[i]; ++i) {
		if (strstr(renderer, software[i])) {
			log_std(("emu:gl: ignoring the software OpenGL renderer %s\n", renderer));
			return 0;
		}
	}
	return 1;
}

/**
 * If the game can use the OpenGL rendering, when the video driver has it.
 * After setting the first video mode, it's false if OpenGL isn't in use.
 */
adv_bool advance_gl_is_usable(void)
{
	int render = CONTEXT.global.config.render;

	return GL.supported && (render == RENDER_OPENGL || render == RENDER_AUTO);
}

/**
 * Select the output before setting a video mode.
 */
void advance_gl_mode_prepare(const adv_mode* mode)
{
	const adv_video_gl* output = mode_driver(mode)->gl;

	if (output)
		output->enable(advance_gl_is_usable(), GL.es2_supported, gl_renderer_accept);
}

/**
 * Select the renderer for the whole run, after setting the first video mode.
 * The automatic rendering uses OpenGL if available, and if it isn't, it
 * continues with the software one, also when OpenGL was explicitly requested.
 */
void advance_gl_mode_check(const adv_mode* mode)
{
	const adv_video_gl* output = mode_driver(mode)->gl;

	GL.output = 0;
	if (CONTEXT.global.config.render != RENDER_OPENGL && CONTEXT.global.config.render != RENDER_AUTO)
		return;
	if (!GL.supported) {
		log_std(("emu:gl: the graphics hardware of the game has no OpenGL renderer, using the software rendering\n"));
	} else if (!output) {
		log_std(("emu:gl: the video driver %s has no OpenGL output, using the software rendering\n", mode_driver(mode)->name));
	} else if (!output->is_active()) {
		log_std(("emu:gl: OpenGL is not available, using the software rendering\n"));
	} else {
		log_std(("emu:gl: using the OpenGL rendering\n"));
		GL.output = output;
		/* the next modes must keep OpenGL, and the software rendering must not be adjusted */
		CONTEXT.global.config.render = RENDER_OPENGL;
		return;
	}
	/* the game starts with the software rendering, the next modes can't use OpenGL */
	GL.supported = 0;
	CONTEXT.global.config.render = RENDER_SOFTWARE;
}

/**
 * Release the memory when the video is closed. The OpenGL objects are
 * released with the context.
 */
void advance_gl_done(void)
{
	free(GL.ui_ptr);
	free(GL.capture_ptr);
	memset(&GL, 0, sizeof(GL));
	advance_gles2_done();
}

