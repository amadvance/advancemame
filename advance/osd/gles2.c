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
 * OpenGL ES 2.0 compatibility layer.
 *
 * The renderers use the functions shared by OpenGL 3.3 and OpenGL ES 3.0.
 * Here the ones that OpenGL ES 2.0 doesn't have are replaced in the table of
 * the functions, so the renderers don't change, and the other versions have
 * no additional cost.
 *
 * It supports only what is used by advance/osd/gl.c and by the renderers of the
 * machines with VIDEO_SUPPORTS_OPENGL_ES2, and it's made for the VideoCore IV
 * of the Raspberry Pi 3.
 */

#include "portable.h"

#include "emu.h"

#include "advance.h"

#include "gles2.h"

#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_STENCIL_ATTACHMENT 0x8D20
#define GL_EXTENSIONS 0x1F03
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034

/** Biggest distance between the vertices of a segment. */
#define SEGMENT_RANGE 0xffff

/**
 * Consecutive triangles that can be drawn with 16 bits indices.
 */
struct gles2_segment {
	unsigned first; /**< Position of the first index. */
	unsigned base; /**< Vertex of the index 0. */
};

static struct {
	/* functions of the context with a different name or use */
	void(OSD_GLAPI * BufferData)(GLenum, GLsizeiptr, const void*, GLenum);
	void(OSD_GLAPI * DrawElements)(GLenum, GLsizei, GLenum, const void*);
	void(OSD_GLAPI * DrawElementsBaseVertexEXT)(GLenum, GLsizei, GLenum, const void*, GLint);
	void(OSD_GLAPI * DiscardFramebufferEXT)(GLenum, GLsizei, const GLenum*);
	void(OSD_GLAPI * FramebufferRenderbuffer)(GLenum, GLenum, GLenum, GLuint);
	void(OSD_GLAPI * TexImage2D)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void*);

	/*
	 * Segments of the last indices loaded. There is only one buffer of
	 * indices, as each renderer has one and only one renderer is in use.
	 */
	struct gles2_segment* segment;
	unsigned segment_count;
	unsigned segment_max;
	unsigned short* index;
	unsigned index_count;
	unsigned index_max;

	UINT32* texel; /**< Texture converted to 32 bits. */
	unsigned texel_max;
} GLES2;

const char GLES2_VERTEX_BEGIN[] =
	"#version 100\n"
	"precision highp float;\nprecision highp int;\nprecision mediump sampler2D;\n"
	"#define in attribute\n"
	"#define out varying\n";

/*
 * The output of the fragment programs is always named pixel. It becomes a
 * normal variable, and GLES2_FRAGMENT_END copies it.
 *
 * The explicit selection of the mipmap is not available in the fragment
 * programs of the VideoCore IV, and the GPU selects it. Alone it chooses
 * smaller mipmaps than the Model 3, that looks blurry, and the bias halves the
 * difference. For the textures without mipmaps the result doesn't change.
 */
const char GLES2_FRAGMENT_BEGIN[] =
	"#version 100\n"
	"precision highp float;\nprecision highp int;\nprecision mediump sampler2D;\n"
	"#define in varying\n"
	"#define out\n"
	"#define texture texture2D\n"
	"#define textureLod(sampler, coord, lod) texture2D(sampler, coord, -1.0)\n"
	"#define main pixel_main\n";

const char GLES2_FRAGMENT_END[] =
	"#undef main\n"
	"void main() { pixel_main(); gl_FragColor = pixel; }\n";

static void gles2_segment_add(unsigned first, unsigned base)
{
	if (GLES2.segment_count == GLES2.segment_max) {
		GLES2.segment_max = GLES2.segment_max ? GLES2.segment_max * 2 : 16;
		GLES2.segment = realloc(GLES2.segment, GLES2.segment_max * sizeof(*GLES2.segment));
	}
	GLES2.segment[GLES2.segment_count].first = first;
	GLES2.segment[GLES2.segment_count].base = base;
	++GLES2.segment_count;
}

/**
 * Convert the indices of a list of triangles to 16 bits.
 *
 * The driver of the VideoCore IV declares GL_OES_element_index_uint, but it
 * keeps only the low 16 bits of the indices, so the conversion is always
 * needed. When the vertices are too many, the list is split in segments, each
 * one with its base vertex. The order of the triangles doesn't change.
 */
static void gles2_index_convert(const UINT32* index, unsigned count)
{
	unsigned first = 0; /* first index of the segment */
	unsigned low = ~0U, high = 0; /* range of the vertices of the segment */
	unsigned i, j;

	if (count > GLES2.index_max) {
		GLES2.index_max = count + count / 2;
		free(GLES2.index);
		GLES2.index = malloc(GLES2.index_max * sizeof(*GLES2.index));
	}
	GLES2.index_count = count;
	GLES2.segment_count = 0;

	/* the common case, all the vertices can be addressed */
	for (i = 0; i < count; ++i) {
		high |= index[i];
		GLES2.index[i] = index[i];
	}
	if (high <= SEGMENT_RANGE) {
		gles2_segment_add(0, 0);
		return;
	}

	high = 0;
	for (i = 0; i < count; i += 3) {
		unsigned triangle_low = MIN(index[i], MIN(index[i + 1], index[i + 2]));
		unsigned triangle_high = MAX(index[i], MAX(index[i + 1], index[i + 2]));

		if (i != first && MAX(high, triangle_high) - MIN(low, triangle_low) > SEGMENT_RANGE) {
			gles2_segment_add(first, low);
			for (j = first; j < i; ++j)
				GLES2.index[j] = index[j] - low;
			first = i;
			low = triangle_low;
			high = triangle_high;
		} else {
			low = MIN(low, triangle_low);
			high = MAX(high, triangle_high);
		}
	}
	gles2_segment_add(first, low);
	for (j = first; j < count; ++j)
		GLES2.index[j] = index[j] - low;
}

static void OSD_GLAPI gles2_BufferData(GLenum target, GLsizeiptr size, const void* data, GLenum usage)
{
	if (target == GL_ELEMENT_ARRAY_BUFFER) {
		gles2_index_convert(data, size / sizeof(UINT32));
		data = GLES2.index;
		size = GLES2.index_count * sizeof(*GLES2.index);
	}
	GLES2.BufferData(target, size, data, usage);
}

static void OSD_GLAPI gles2_DrawElements(GLenum mode, GLsizei count, GLenum type, const void* offset)
{
	unsigned first = (size_t)offset / sizeof(UINT32);
	unsigned last = first + count;
	unsigned low = 0, high = GLES2.segment_count;

	/* find the last segment that starts before the triangles, or with them */
	while (high - low > 1) {
		unsigned middle = (low + high) / 2;
		if (GLES2.segment[middle].first <= first)
			low = middle;
		else
			high = middle;
	}

	for (; first < last; ++low) {
		unsigned end = low + 1 < GLES2.segment_count ? MIN(GLES2.segment[low + 1].first, last) : last;
		unsigned base = GLES2.segment[low].base;
		const void* position = (const void*)(first * sizeof(*GLES2.index));

		if (base)
			GLES2.DrawElementsBaseVertexEXT(mode, end - first, GL_UNSIGNED_SHORT, position, base);
		else
			GLES2.DrawElements(mode, end - first, GL_UNSIGNED_SHORT, position);
		first = end;
	}
}

static void OSD_GLAPI gles2_FramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffer_target, GLuint renderbuffer)
{
	if (attachment == GL_DEPTH_STENCIL_ATTACHMENT) {
		GLES2.FramebufferRenderbuffer(target, GL_DEPTH_ATTACHMENT, renderbuffer_target, renderbuffer);
		attachment = GL_STENCIL_ATTACHMENT;
	}
	GLES2.FramebufferRenderbuffer(target, attachment, renderbuffer_target, renderbuffer);
}

static void OSD_GLAPI gles2_InvalidateFramebuffer(GLenum target, GLsizei count, const GLenum* attachments)
{
	GLenum list[3];
	int i, n = 0;

	for (i = 0; i < count; ++i) {
		if (attachments[i] == GL_DEPTH_STENCIL_ATTACHMENT) {
			list[n++] = GL_DEPTH_ATTACHMENT;
			list[n++] = GL_STENCIL_ATTACHMENT;
		} else {
			list[n++] = attachments[i];
		}
	}
	GLES2.DiscardFramebufferEXT(target, n, list);
}

/**
 * Convert a texture to 32 bits, with the red in the first byte.
 */
static void gles2_texel_convert(UINT32* out, const unsigned short* in, unsigned count, GLenum type)
{
	unsigned i;

	if (type == GL_UNSIGNED_SHORT_4_4_4_4) {
		for (i = 0; i < count; ++i) {
			UINT32 c = in[i];
			out[i] = (c >> 12 | (c & 0xf00) | (c & 0xf0) << 12 | (c & 0xf) << 24) * 0x11;
		}
	} else {
		for (i = 0; i < count; ++i) {
			UINT32 c = in[i];
			UINT32 color = (c >> 8 & 0xf8) | (c << 5 & 0xf800) | (c << 18 & 0xf80000);
			out[i] = color | (color >> 5 & 0x070707) | (c & 1) * 0xff000000U;
		}
	}
}

static void OSD_GLAPI gles2_TexImage2D(GLenum target, GLint level, GLint internal, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void* data)
{
	/*
	 * The driver of the VideoCore IV loads the 16 bits textures with a generic
	 * conversion, nine times slower than a copy. Some games load many textures
	 * at each frame, and converting them here more than halves the time.
	 */
	if (type == GL_UNSIGNED_SHORT_4_4_4_4 || type == GL_UNSIGNED_SHORT_5_5_5_1) {
		unsigned count = width * height;
		if (count > GLES2.texel_max) {
			GLES2.texel_max = count;
			free(GLES2.texel);
			GLES2.texel = malloc(count * sizeof(*GLES2.texel));
		}
		gles2_texel_convert(GLES2.texel, data, count, type);
		data = GLES2.texel;
		type = GL_UNSIGNED_BYTE;
	}

	/* the size of the components is selected by the type of the data */
	GLES2.TexImage2D(target, level, format, width, height, border, format, type, data);
}

adv_error advance_gles2_init(struct osd_gl_api* gl, void* (*proc_get)(const char* name))
{
	/*
	 * Check always the extensions, because Mesa returns an address also for
	 * the functions that can't be used.
	 */
	static const char* const extensions[] = {
		"GL_APPLE_texture_max_level",
		"GL_EXT_discard_framebuffer",
		"GL_EXT_draw_elements_base_vertex",
		"GL_EXT_unpack_subimage",
		"GL_MESA_sampler_objects",
		"GL_OES_packed_depth_stencil",
		"GL_OES_rgb8_rgba8",
		"GL_OES_vertex_array_object",
		0
	};
	const char* available = (const char*)gl->GetString(GL_EXTENSIONS);
	unsigned i;

	for (i = 0; extensions[i]; ++i) {
		const char* s = available;
		size_t length = strlen(extensions[i]);
		while (s && (s = strstr(s, extensions[i])) != 0 && s[length] != 0 && s[length] != ' ')
			s += length;
		if (!s) {
			log_std(("ERROR:emu:gl: extension %s not available\n", extensions[i]));
			return -1;
		}
	}

	advance_gles2_done();

	GLES2.BufferData = gl->BufferData;
	GLES2.DrawElements = gl->DrawElements;
	GLES2.FramebufferRenderbuffer = gl->FramebufferRenderbuffer;
	GLES2.TexImage2D = gl->TexImage2D;
	GLES2.DrawElementsBaseVertexEXT = proc_get("glDrawElementsBaseVertexEXT");
	GLES2.DiscardFramebufferEXT = proc_get("glDiscardFramebufferEXT");

	gl->BindVertexArray = proc_get("glBindVertexArrayOES");
	gl->GenVertexArrays = proc_get("glGenVertexArraysOES");
	gl->BufferData = gles2_BufferData;
	gl->DrawElements = gles2_DrawElements;
	gl->FramebufferRenderbuffer = gles2_FramebufferRenderbuffer;
	gl->InvalidateFramebuffer = gles2_InvalidateFramebuffer;
	gl->TexImage2D = gles2_TexImage2D;

	return 0;
}

void advance_gles2_done(void)
{
	free(GLES2.segment);
	free(GLES2.index);
	free(GLES2.texel);
	memset(&GLES2, 0, sizeof(GLES2));
}

