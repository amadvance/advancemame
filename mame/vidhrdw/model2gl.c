// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Model 2 OpenGL renderer
 *
 * The asynchronous thread converts the polygons of a frame in buffers of
 * vertices and indices, and it copies the memories changed. The graphic thread
 * uploads and draws them, when the asynchronous one has completed the frame.
 * The two threads never use the same data at the same time, because the
 * emulation starts a new frame only after the graphic thread is idle. The
 * copies are complete, to send all again to a new context.
 *
 * The hardware has no depth buffer: the polygons are sorted front to back, and
 * the first one that reaches a pixel keeps it. Here the position in the list
 * is the depth, so they can be drawn in any order, grouped by program. The
 * parameters of a polygon are attributes of its vertices, and all the textures
 * are in the same object, so a frame needs only a few draw calls.
 *
 * The image has the resolution of the output, with the tile layers enlarged.
 * The checkerboard used by the hardware as a fake transparency keeps the size
 * of the original pixels.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * Compared to the software renderer, the colors have 8 bits instead of 5, and
 * the transparent texels are excluded from the filter with their weight.
 */

#include <math.h>
#include "driver.h"
#include "osdepend.h"
#include "osdgl.h"
#include "includes/model2.h"
#include "vidhrdw/model2gl.h"

#define GL_RED 0x1903
#define GL_RG 0x8227
#define GL_R8 0x8229
#define GL_RG8 0x822B
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_RGB5_A1 0x8057

/* the two texture sheets, one under the other */
#define SHEET_WIDTH 2048
#define SHEET_HEIGHT 1024
#define SHEET_MAX 2

#define LUMA_SIZE 0x8000
#define COLOR_MAX 1024
#define COLOR_LUMA 64

/* the bias to have unsigned attributes */
#define LOD_BIAS 0x4000

/* variants of the fragment program */
#define PROGRAM_TEXTURE 0x01
#define PROGRAM_MICRO 0x02 /* add the microtexture near the viewer */
#define PROGRAM_CUTOUT 0x04 /* discard the transparent texels */
#define PROGRAM_CHECKER 0x08 /* draw half of the pixels */
#define PROGRAM_MAX 0x10

struct gl_vertex {
	float x, y, w;
	float depth;
	float u, v;
	UINT16 area[4]; /* position and size of the texture */
	UINT8 mode[4]; /* sheet, last mipmap level, scale and position of the microtexture */
	UINT8 wrap[4]; /* horizontal and vertical, if smooth and if mirrored */
	UINT16 color[4]; /* base of the luma, color, luma of the polygon, level of detail */
};

struct gl_draw {
	int program;
	int min_x, max_x, min_y, max_y;
	unsigned first, count; /* indices */
};

struct gl_program {
	GLuint name;
	GLint scale;
	GLint lod_scale;
};

/* prepared for the graphic thread */
static struct {
	struct gl_vertex* vertex;
	unsigned vertex_count;
	UINT32* index;
	unsigned index_count;
	struct gl_draw* draw;
	unsigned draw_count;
	UINT8* program; /* one for each polygon */
	UINT8* sheet; /* two bytes for texel */
	UINT8 sheet_dirty[SHEET_MAX][M2_TEX_DIRTY];
	UINT8 luma[LUMA_SIZE];
	UINT32 color[COLOR_MAX][COLOR_LUMA];
	UINT16 palram[COLOR_MAX];
	UINT16 colorxlat[0xc000 / 2];
	UINT16 layer[M2_GL_LAYER_MAX][M2_WIDTH * M2_HEIGHT];
	int layer_visible[M2_GL_LAYER_MAX];
	int visible; /* if the polygons are drawn */
	int vertex_changed;
	int luma_changed;
	int color_changed;
	int layer_changed[M2_GL_LAYER_MAX];
	int changed; /* the image must be drawn again */
} work;

/* used only by the graphic thread */
static struct {
	struct osd_gl_api api;
	GLuint vertex_array;
	GLuint vertex_buffer;
	GLuint index_buffer;
	GLuint layer_array;
	GLuint layer_buffer;
	GLuint sheet;
	GLuint luma;
	GLuint color;
	GLuint layer[M2_GL_LAYER_MAX];
	GLuint layer_program;
	struct gl_program program[PROGRAM_MAX];
	GLuint framebuffer;
	GLuint target;
	GLuint depth;
	int width, height; /* size of the target */
	unsigned drawn, draws, uploads; /* statistics */
} gpu;

/*
 * Preparation, in the asynchronous thread
 */

void m2_gl_layer(int layer, mame_bitmap* bitmap, int empty)
{
	int x, y;
	UINT16 diff = 0;
	UINT16 visible = 0;

	for (y = 0; y < M2_HEIGHT; ++y) {
		const UINT16* src = bitmap->line[y];
		UINT16* dst = work.layer[layer] + y * M2_WIDTH;
		for (x = 0; x < M2_WIDTH; ++x) {
			UINT16 c = src[x] == empty ? 0 : src[x] << 1 | 1;
			diff |= dst[x] ^ c;
			visible |= c;
			dst[x] = c;
		}
	}
	if (diff) {
		work.layer_changed[layer] = work.changed = 1;
		work.layer_visible[layer] = visible != 0;
	}
}

/**
 * Copy the parts of a texture sheet written by the emulation.
 * The first byte of a texel is the luma, and the second one is zero if it's
 * transparent. With a linear filter their difference gives the opacity, and
 * the second one gives the luma of only the opaque texels.
 */
static void sheet_copy(int sheet, const UINT8* texel)
{
	unsigned i;
	int x, y;

	for (i = 0; i < M2_TEX_DIRTY; ++i) {
		unsigned offset = (i / M2_TEX_DIRTY_X) * M2_TEX_DIRTY_HEIGHT * SHEET_WIDTH + (i % M2_TEX_DIRTY_X) * M2_TEX_DIRTY_WIDTH;
		if (!model2_texdirty[sheet][i])
			continue;
		model2_texdirty[sheet][i] = 0;
		work.sheet_dirty[sheet][i] = 1;
		for (y = 0; y < M2_TEX_DIRTY_HEIGHT; ++y) {
			const UINT8* src = texel + offset + y * SHEET_WIDTH;
			UINT8* dst = work.sheet + (sheet * SHEET_HEIGHT * SHEET_WIDTH + offset + y * SHEET_WIDTH) * 2;
			for (x = 0; x < M2_TEX_DIRTY_WIDTH; ++x) {
				UINT8 c = src[x] << 4;
				dst[x * 2] = c;
				dst[x * 2 + 1] = c == 0xf0 ? 0 : c;
			}
		}
	}
}

/**
 * Compute the final colors for each luma. The color translation has a table
 * for each value of a component.
 */
static void color_copy(const UINT16* palram, const UINT16* colorxlat)
{
	int all = memcmp(work.colorxlat, colorxlat, sizeof(work.colorxlat)) != 0;
	int i, j;

	if (!all && memcmp(work.palram, palram, sizeof(work.palram)) == 0)
		return;
	for (i = 0; i < COLOR_MAX; ++i) {
		const UINT16* r = colorxlat + ((palram[i] & 0x1f) << 8);
		const UINT16* g = colorxlat + 0x4000 / 2 + ((palram[i] >> 5 & 0x1f) << 8);
		const UINT16* b = colorxlat + 0x8000 / 2 + ((palram[i] >> 10 & 0x1f) << 8);
		if (!all && work.palram[i] == palram[i])
			continue;
		for (j = 0; j < COLOR_LUMA; ++j)
			work.color[i][j] = model2_gamma_table[r[j] & 0xff]
				| model2_gamma_table[g[j] & 0xff] << 8
				| model2_gamma_table[b[j] & 0xff] << 16;
	}
	memcpy(work.colorxlat, colorxlat, sizeof(work.colorxlat));
	memcpy(work.palram, palram, sizeof(work.palram));
	work.color_changed = 1;
}

void m2_gl_memory(const UINT16* palram, const UINT16* colorxlat, const UINT8* lumaram)
{
	sheet_copy(0, model2_texdec0);
	sheet_copy(1, model2_texdec1);
	color_copy(palram, colorxlat);
	if (memcmp(work.luma, lumaram, sizeof(work.luma)) != 0) {
		memcpy(work.luma, lumaram, sizeof(work.luma));
		work.luma_changed = 1;
	}
}

static int polygon_program(const polygon* poly)
{
	UINT16 header = poly->texheader[0];
	int program = header & 0x8000 ? PROGRAM_CHECKER : 0;

	if (header & 0x4000) {
		program |= PROGRAM_TEXTURE;
		if (header & 0x2000)
			program |= PROGRAM_CUTOUT;
		if (header & 0x1000)
			program |= PROGRAM_MICRO;
	}
	return program;
}

/**
 * Find the vertex where to start the fan of triangles.
 * The polygons can be concave after the projection, and starting from the
 * wrong vertex the triangles would go out of their outline.
 */
static int fan_start(const polygon* poly)
{
	const poly_vertex* v = poly->v;
	int count = poly->num_vertices;
	int start, i;

	for (start = 0; start < count; ++start) {
		const poly_vertex* a = &v[start];
		int positive = 0, negative = 0;
		for (i = 1; i + 1 < count; ++i) {
			const poly_vertex* b = &v[(start + i) % count];
			const poly_vertex* c = &v[(start + i + 1) % count];
			float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
			positive |= area > 0;
			negative |= area < 0;
		}
		if (!positive || !negative)
			return start;
	}
	return 0;
}

static void polygon_vertex(const polygon* poly, float depth)
{
	struct gl_vertex* vertex = work.vertex + work.vertex_count;
	const UINT16* header = poly->texheader;
	struct gl_vertex v;
	int start = fan_start(poly);
	int i;

	memset(&v, 0, sizeof(v));
	v.w = 1;
	v.depth = depth;
	v.color[1] = header[3] >> 6 & 0x3ff;
	if (header[0] & 0x4000) {
		int width = header[0] & 7;
		int height = header[0] >> 3 & 7;
		v.area[0] = (header[2] & 0x3f) * 32;
		v.area[1] = (header[2] >> 6 & 0x1f) * 32;
		v.area[2] = 32 << width;
		v.area[3] = 32 << height;
		v.mode[0] = header[2] >> 12 & 1;
		v.mode[1] = 4 + MIN(width, height); /* down to 2x2 */
		v.mode[2] = 2 << (header[0] >> 10 & 3);
		v.mode[3] = header[2] >> 13 & 7;
		/* the mirroring disables the smooth wrapping */
		v.wrap[2] = header[0] >> 8 & 1;
		v.wrap[3] = header[0] >> 9 & 1;
		v.wrap[0] = header[0] >> 6 & 1 & ~v.wrap[2];
		v.wrap[1] = header[0] >> 7 & 1 & ~v.wrap[3];
		v.color[0] = (header[1] & 0xff) << 7;
		v.color[2] = poly->luma;
		v.color[3] = poly->texlod + LOD_BIAS;
	} else
		v.color[2] = poly->luma >> 2;

	for (i = 0; i < poly->num_vertices; ++i) {
		const poly_vertex* p = &poly->v[(start + i) % poly->num_vertices];
		v.x = p->x;
		v.y = p->y;
		if (header[0] & 0x4000) {
			/* the coordinates are already divided by the distance */
			v.w = p->pz;
			v.u = p->pu / p->pz;
			v.v = p->pv / p->pz;
		}
		vertex[i] = v;
	}
	work.vertex_count += poly->num_vertices;
}

void m2_gl_polygon(polygon* const* list, int count)
{
	unsigned used[PROGRAM_MAX] = { 0 };
	int program, i, j;

	work.vertex_count = work.index_count = work.draw_count = 0;
	work.vertex_changed = work.changed = 1;

	for (i = 0; i < count; ++i) {
		/* the ones transparent without a texture have nothing to draw */
		work.program[i] = (list[i]->texheader[0] & 0x6000) == 0x2000 ? PROGRAM_MAX : polygon_program(list[i]);
		if (work.program[i] != PROGRAM_MAX)
			++used[work.program[i]];
	}

	/* the programs that never discard pixels are the first, to exclude the hidden pixels of the others */
	for (program = 0; program < PROGRAM_MAX; ++program) {
		struct gl_draw* draw = 0;
		if (!used[program])
			continue;
		for (i = 0; i < count; ++i) {
			const polygon* poly = list[i];
			UINT32* index = work.index + work.index_count;
			unsigned vertex = work.vertex_count;
			if (work.program[i] != program)
				continue;
			if (!draw || draw->min_x != poly->minx || draw->max_x != poly->maxx || draw->min_y != poly->miny || draw->max_y != poly->maxy) {
				draw = &work.draw[work.draw_count++];
				draw->program = program;
				draw->min_x = poly->minx;
				draw->max_x = poly->maxx;
				draw->min_y = poly->miny;
				draw->max_y = poly->maxy;
				draw->first = work.index_count;
				draw->count = 0;
			}
			polygon_vertex(poly, (i + 1) / (float)(MAX_POLYGONS + 1));
			for (j = 2; j < poly->num_vertices; ++j) {
				*index++ = vertex;
				*index++ = vertex + j - 1;
				*index++ = vertex + j;
			}
			draw->count += (poly->num_vertices - 2) * 3;
			work.index_count += (poly->num_vertices - 2) * 3;
		}
	}
}

void m2_gl_visible(int visible)
{
	if (work.visible != visible) {
		work.visible = visible;
		work.changed = 1;
	}
}

/*
 * Drawing, in the graphic thread
 */

static const char* const ATTRIBUTES[] = { "position", "coord", "area", "mode", "wrap", "color", 0 };

/*
 * The coordinates are already projected, and the inverse of the distance is
 * the last one.
 */
static const char VERTEX[] =
	"in vec4 position;\n"
	"in vec2 coord;\n"
	"in vec4 area;\n"
	"in vec4 mode;\n"
	"in vec4 wrap;\n"
	"in vec4 color;\n"
	"out vec2 uv;\n"
	"flat out vec4 tex_area;\n"
	"flat out vec4 tex_mode;\n"
	"flat out vec4 tex_wrap;\n"
	"flat out vec4 tex_color;\n"
	"void main() {\n"
	"	uv = coord;\n"
	"	tex_area = area;\n"
	"	tex_mode = mode;\n"
	"	tex_wrap = wrap;\n"
	"	tex_color = vec4(color.xyz, color.w - 16384.0);\n"
	"	gl_Position = vec4(vec3(position.xy * vec2(1.0 / 248.0, 1.0 / 192.0), position.w * 2.0) - 1.0, 1.0) / position.z;\n"
	"}\n";

static struct gl_program* program_get(int variant)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct gl_program* program = &gpu.program[variant];
	char source[4096];

	if (program->name)
		return program;

	snprintf(source, sizeof(source),
		"in vec2 uv;\n"
		"flat in vec4 tex_area;\n"
		"flat in vec4 tex_mode;\n"
		"flat in vec4 tex_wrap;\n"
		"flat in vec4 tex_color;\n"
		"out vec4 pixel;\n"
		"uniform highp sampler2D sheet;\n"
		"uniform highp sampler2D luma;\n"
		"uniform sampler2D color;\n"
		"uniform vec2 scale;\n"
		"uniform float lod_scale;\n"
		"vec2 texel(vec2 p) {\n"
		"	return textureLod(sheet, p * (1.0 / 2048.0), 0.0).rg;\n"
		"}\n"
	        /*
	         * The texture is repeated from its edges, and the filter doesn't mix
	         * the opposite ones without the smooth wrapping. As the textures are
	         * adjacent in the sheet, the texels over the edges are read apart.
	         */
		"vec2 fetch(vec2 base, vec2 size, vec2 p) {\n"
		"	vec2 m = floor(p / size);\n"
		"	p -= m * size;\n"
		"	p = mix(p, size - p, tex_wrap.zw * mod(m, 2.0));\n"
		"	vec2 c = clamp(p, vec2(0.5), size - 0.5);\n"
		"	vec2 w = abs(p - c) * tex_wrap.xy;\n"
		"	vec2 r = texel(base + c);\n"
		"	if (w.x + w.y > 0.0) {\n"
		"		vec2 o = size - c;\n"
		"		r = mix(r, texel(base + vec2(o.x, c.y)), w.x);\n"
		"		r = mix(r, mix(texel(base + vec2(c.x, o.y)), texel(base + o), w.x), w.y);\n"
		"	}\n"
		"	return r;\n"
		"}\n"
	        /* the mipmaps are alternately in the two sheets, towards the bottom right corner */
		"vec2 mipmap(float level) {\n"
		"	float l = float(1 << int(level));\n"
		"	vec2 base = mod(floor((tex_area.xy - vec2(2048.0, 1024.0)) / l), vec2(2048.0, 1024.0));\n"
		"	base.y += 1024.0 * abs(tex_mode.x - mod(level, 2.0));\n"
		"	return fetch(base, tex_area.zw / l, uv / l);\n"
		"}\n"
		"void main() {\n"
		"%s%s%s%s%s"
		"	pixel = vec4(texelFetch(color, ivec2(int(l), int(tex_color.y)), 0).rgb, 1.0);\n"
		"}\n",
		variant & PROGRAM_CHECKER ?
		"	ivec2 p = ivec2(gl_FragCoord.xy * scale);\n"
		"	if (((p.x ^ p.y) & 1) == 0) discard;\n": "",
		variant & PROGRAM_TEXTURE ?
		"	float lod = floor(log2(gl_FragCoord.w) * -256.0) - tex_color.w;\n"
		"	float level = max((lod - lod_scale) * (1.0 / 128.0), 0.0);\n"
		"	vec2 t;\n"
		"	if (level < tex_mode.y) {\n"
		"		t = mipmap(floor(level));\n"
		"		if (level > 0.0)\n"
		"			t = mix(t, mipmap(floor(level) + 1.0), fract(level));\n"
		"	} else\n"
		"		t = mipmap(tex_mode.y);\n": "",
		variant & PROGRAM_MICRO ?
		"	if (lod < 0.0) {\n"
		"		vec2 base = vec2(mod(tex_mode.w, 2.0), floor(tex_mode.w * 0.5)) * 128.0;\n"
		"		base.y += 1024.0 * (1.0 - tex_mode.x);\n"
		"		t = mix(t, fetch(base, vec2(128.0), uv * tex_mode.z), min(floor(lod * -2.0 / tex_mode.z), 127.0) * (1.0 / 256.0));\n"
		"	}\n": "",
		variant & PROGRAM_CUTOUT ?
		"	float a = 1.0 - (t.r - t.g) * (255.0 / 240.0);\n"
		"	if (a < 0.5) discard;\n"
		"	float i = t.g / a;\n":
		variant & PROGRAM_TEXTURE ?
		"	float i = t.r;\n": "",
		variant & PROGRAM_TEXTURE ?
	        /* a small bias for the texels exact but with a lower precision */
		"	int n = (int(tex_color.x) + int(i * 127.5 + 0.1)) & 32767;\n"
		"	float l = min(floor(floor(texelFetch(luma, ivec2(n & 255, n >> 8), 0).r * 255.0 + 0.5) * tex_color.z * (1.0 / 256.0)), 63.0);\n":
		"	float l = tex_color.z;\n");
	program->name = osd_gl_program(gl, VERTEX, source, ATTRIBUTES);
	program->scale = gl->GetUniformLocation(program->name, "scale");
	program->lod_scale = gl->GetUniformLocation(program->name, "lod_scale");
	gl->UseProgram(program->name);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "sheet"), 0);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "luma"), 1);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "color"), 2);
	return program;
}

static void sheet_upload(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	int sheet, x, y;

	gl->BindTexture(GL_TEXTURE_2D, gpu.sheet);
	gl->PixelStorei(GL_UNPACK_ROW_LENGTH, SHEET_WIDTH);
	for (sheet = 0; sheet < SHEET_MAX; ++sheet)
		for (y = 0; y < SHEET_HEIGHT / M2_TEX_DIRTY_HEIGHT; ++y)
			for (x = 0; x < M2_TEX_DIRTY_X; ++x) {
				UINT8* dirty = work.sheet_dirty[sheet] + y * M2_TEX_DIRTY_X;
				int row = sheet * SHEET_HEIGHT + y * M2_TEX_DIRTY_HEIGHT;
				int count = 0;
				while (x + count < M2_TEX_DIRTY_X && dirty[x + count]) {
					dirty[x + count] = 0;
					++count;
				}
				if (!count)
					continue;
				gl->TexSubImage2D(GL_TEXTURE_2D, 0, x * M2_TEX_DIRTY_WIDTH, row, count * M2_TEX_DIRTY_WIDTH, M2_TEX_DIRTY_HEIGHT,
					GL_RG, GL_UNSIGNED_BYTE, work.sheet + (row * SHEET_WIDTH + x * M2_TEX_DIRTY_WIDTH) * 2);
				++gpu.uploads;
				x += count;
			}
	gl->PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
}

static void memory_upload(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	int i;

	gl->ActiveTexture(GL_TEXTURE0);
	sheet_upload();
	if (work.luma_changed) {
		gl->BindTexture(GL_TEXTURE_2D, gpu.luma);
		gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, LUMA_SIZE / 256, GL_RED, GL_UNSIGNED_BYTE, work.luma);
	}
	if (work.color_changed) {
		gl->BindTexture(GL_TEXTURE_2D, gpu.color);
		gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, COLOR_LUMA, COLOR_MAX, GL_RGBA, GL_UNSIGNED_BYTE, work.color);
	}
	for (i = 0; i < M2_GL_LAYER_MAX; ++i)
		if (work.layer_changed[i]) {
			gl->BindTexture(GL_TEXTURE_2D, gpu.layer[i]);
			gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, M2_WIDTH, M2_HEIGHT, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, work.layer[i]);
			work.layer_changed[i] = 0;
		}
	if (work.vertex_changed) {
		gl->BindVertexArray(gpu.vertex_array);
		gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
		gl->BufferData(GL_ARRAY_BUFFER, work.vertex_count * sizeof(work.vertex[0]), work.vertex, GL_STREAM_DRAW);
		gl->BufferData(GL_ELEMENT_ARRAY_BUFFER, work.index_count * sizeof(work.index[0]), work.index, GL_STREAM_DRAW);
	}
	work.luma_changed = work.color_changed = work.vertex_changed = 0;
}

/**
 * Create the target with the resolution of the output.
 */
static void target_create(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	float scale_x, scale_y;
	int width, height;

	osd_gl_output_scale(&scale_x, &scale_y);
	width = (int)(M2_WIDTH * scale_x + 0.5f);
	height = (int)(M2_HEIGHT * scale_y + 0.5f);
	if (gpu.width == width && gpu.height == height)
		return;
	gpu.width = width;
	gpu.height = height;
	work.changed = 1;

	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindTexture(GL_TEXTURE_2D, gpu.target);
	gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
	gl->BindRenderbuffer(GL_RENDERBUFFER, gpu.depth);
	gl->RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer);
	gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu.target, 0);
	gl->FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gpu.depth);
}

/**
 * Draw one of the images of the tile layers.
 */
static void layer_draw(int layer)
{
	const struct osd_gl_api* gl = &gpu.api;

	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_SCISSOR_TEST);
	if (layer != M2_GL_LAYER_LOW) {
		gl->Enable(GL_BLEND);
		gl->BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	} else
		gl->Disable(GL_BLEND);
	gl->UseProgram(gpu.layer_program);
	gl->BindVertexArray(gpu.layer_array);
	gl->BindTexture(GL_TEXTURE_2D, gpu.layer[layer]);
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void polygon_draw(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	const float scale_x = gpu.width / (float)M2_WIDTH;
	const float scale_y = gpu.height / (float)M2_HEIGHT;
	unsigned i;

	gl->BindVertexArray(gpu.vertex_array);
	gl->BindTexture(GL_TEXTURE_2D, gpu.sheet);
	gl->ActiveTexture(GL_TEXTURE0 + 1);
	gl->BindTexture(GL_TEXTURE_2D, gpu.luma);
	gl->ActiveTexture(GL_TEXTURE0 + 2);
	gl->BindTexture(GL_TEXTURE_2D, gpu.color);
	gl->ActiveTexture(GL_TEXTURE0);
	gl->Enable(GL_DEPTH_TEST);
	gl->DepthFunc(GL_LESS);
	gl->Enable(GL_SCISSOR_TEST);
	gl->Disable(GL_BLEND);
	for (i = 0; i < work.draw_count; ++i) {
		const struct gl_draw* draw = &work.draw[i];
		int x0 = (int)(draw->min_x * scale_x + 0.5f);
		int y0 = (int)(draw->min_y * scale_y + 0.5f);
		int x1 = (int)((draw->max_x + 1) * scale_x + 0.5f);
		int y1 = (int)((draw->max_y + 1) * scale_y + 0.5f);
		if (i == 0 || work.draw[i - 1].program != draw->program) {
			struct gl_program* program = program_get(draw->program);
			gl->UseProgram(program->name);
			gl->Uniform2f(program->scale, 1 / scale_x, 1 / scale_y);
			/* a bigger image shows more details */
			gl->Uniform1f(program->lod_scale, 128 * log2f(MAX(scale_x, scale_y)));
		}
		gl->Scissor(x0, y0, x1 - x0, y1 - y0);
		gl->DrawElements(GL_TRIANGLES, draw->count, GL_UNSIGNED_INT, (const void*)(size_t)(draw->first * sizeof(UINT32)));
	}
	gpu.draws += work.draw_count;
}

static void renderer_render(struct osd_gl_image* image)
{
	static const GLenum attachments[] = { GL_COLOR_ATTACHMENT0, GL_DEPTH_STENCIL_ATTACHMENT };
	const struct osd_gl_api* gl = &gpu.api;

	target_create();
	if (work.changed) {
		memory_upload();

		gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer);
		gl->Viewport(0, 0, gpu.width, gpu.height);
		gl->Disable(GL_DITHER);
		gl->Disable(GL_CULL_FACE);
		gl->Disable(GL_STENCIL_TEST);
		gl->Disable(GL_SCISSOR_TEST);
		gl->DepthMask(1);
		/* the previous image is not needed */
		if (gl->InvalidateFramebuffer)
			gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 2, attachments);
		osd_gl_clear_depth(gl, 1);
		gl->Clear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		layer_draw(M2_GL_LAYER_LOW);
		if (work.visible && work.draw_count)
			polygon_draw();
		if (work.layer_visible[M2_GL_LAYER_HIGH])
			layer_draw(M2_GL_LAYER_HIGH);
		if (gl->InvalidateFramebuffer)
			gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 1, attachments + 1);
		gl->Disable(GL_DEPTH_TEST);
		gl->Disable(GL_SCISSOR_TEST);
		gl->Disable(GL_BLEND);
		work.changed = 0;
		++gpu.drawn;
	}

	memset(image, 0, sizeof(*image));
	image->texture = gpu.target;
	image->width = M2_WIDTH;
	image->height = M2_HEIGHT;
	image->u1 = image->v1 = 1;
}

static GLuint texture_create(GLint format, int width, int height, GLenum type, GLenum filter)
{
	const struct osd_gl_api* gl = &gpu.api;
	GLuint name;

	gl->GenTextures(1, &name);
	gl->BindTexture(GL_TEXTURE_2D, name);
	if (width)
		gl->TexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, format == GL_RG8 ? GL_RG : format == GL_R8 ? GL_RED : GL_RGBA, type, 0);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return name;
}

/**
 * Create the objects in a new context.
 */
static int renderer_start(const struct osd_gl_api* api)
{
	static const char layer_vertex[] =
		"in vec2 position;\n"
		"out vec2 uv;\n"
		"void main() {\n"
		"	uv = position;\n"
		"	gl_Position = vec4(position * 2.0 - 1.0, 0.0, 1.0);\n"
		"}\n";
	/* extend the 5 bits like the software renderer */
	static const char layer_fragment[] =
		"in vec2 uv;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"void main() {\n"
		"	vec4 c = texture(tex, uv);\n"
		"	vec3 v = floor(c.rgb * 31.0 + 0.5);\n"
		"	pixel = vec4((v * 8.0 + floor(v * 0.25)) * (1.0 / 255.0), c.a);\n"
		"}\n";
	static const float quad[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	const struct osd_gl_api* gl = &gpu.api;
	int i;

	memset(&gpu, 0, sizeof(gpu));
	gpu.api = *api;
	/* send all again */
	memset(work.sheet_dirty, 1, sizeof(work.sheet_dirty));
	work.vertex_changed = work.luma_changed = work.color_changed = work.changed = 1;
	for (i = 0; i < M2_GL_LAYER_MAX; ++i)
		work.layer_changed[i] = 1;

	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->BindVertexArray(gpu.vertex_array);
	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->GenBuffers(1, &gpu.index_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.index_buffer);
	for (i = 0; ATTRIBUTES[i]; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, x));
	gl->VertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, u));
	gl->VertexAttribPointer(2, 4, GL_UNSIGNED_SHORT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, area));
	gl->VertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, mode));
	gl->VertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, wrap));
	gl->VertexAttribPointer(5, 4, GL_UNSIGNED_SHORT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, color));

	gl->GenVertexArrays(1, &gpu.layer_array);
	gl->BindVertexArray(gpu.layer_array);
	gl->GenBuffers(1, &gpu.layer_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.layer_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
	gl->EnableVertexAttribArray(0);
	gl->VertexAttribPointer(0, 2, GL_FLOAT, 0, 2 * sizeof(float), 0);

	gl->ActiveTexture(GL_TEXTURE0);
	gpu.sheet = texture_create(GL_RG8, SHEET_WIDTH, SHEET_HEIGHT * SHEET_MAX, GL_UNSIGNED_BYTE, GL_LINEAR);
	gpu.luma = texture_create(GL_R8, 256, LUMA_SIZE / 256, GL_UNSIGNED_BYTE, GL_NEAREST);
	gpu.color = texture_create(GL_RGBA8, COLOR_LUMA, COLOR_MAX, GL_UNSIGNED_BYTE, GL_NEAREST);
	for (i = 0; i < M2_GL_LAYER_MAX; ++i)
		gpu.layer[i] = texture_create(GL_RGB5_A1, M2_WIDTH, M2_HEIGHT, GL_UNSIGNED_SHORT_5_5_5_1, GL_NEAREST);
	gpu.target = texture_create(GL_RGBA8, 0, 0, GL_UNSIGNED_BYTE, GL_NEAREST);
	gl->GenRenderbuffers(1, &gpu.depth);
	gl->GenFramebuffers(1, &gpu.framebuffer);

	gpu.layer_program = osd_gl_program(gl, layer_vertex, layer_fragment, ATTRIBUTES);
	/* also the most complex variant, to detect the errors at the start */
	return gpu.layer_program && program_get(PROGRAM_MAX - 1)->name ? 0 : -1;
}

static const struct osd_gl_renderer renderer = {
	renderer_start,
	renderer_render
};

int m2_gl_start(void)
{
	memset(&work, 0, sizeof(work));
	/* a polygon has at most 8 vertices */
	work.vertex = auto_malloc(MAX_POLYGONS * 8 * sizeof(work.vertex[0]));
	work.index = auto_malloc(MAX_POLYGONS * 6 * 3 * sizeof(work.index[0]));
	work.draw = auto_malloc(MAX_POLYGONS * sizeof(work.draw[0]));
	work.program = auto_malloc(MAX_POLYGONS);
	work.sheet = auto_malloc(SHEET_WIDTH * SHEET_HEIGHT * SHEET_MAX * 2);
	if (!work.vertex || !work.index || !work.draw || !work.program || !work.sheet)
		return 1;
	memset(work.sheet, 0, SHEET_WIDTH * SHEET_HEIGHT * SHEET_MAX * 2);
	memset(model2_texdirty, 1, sizeof(model2_texdirty));
	osd_gl_renderer_set(&renderer);
	add_exit_callback(m2_gl_stop);
	return 0;
}

void m2_gl_stop(void)
{
	osd_async_drain();
	osd_game_bitmap_wait();
	osd_gl_renderer_set(0);
	logerror("m2gl: image %dx%d, frames %u, draws %u, uploads %u\n", gpu.width, gpu.height, gpu.drawn, gpu.draws, gpu.uploads);
}

