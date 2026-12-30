// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Namco System 22 / Super System 22 OpenGL renderer
 *
 * The asynchronous thread converts the primitives of a frame in buffers of
 * vertices and indices, and it prepares the text layer and the palette. The
 * graphic thread uploads and draws them, when the asynchronous one has
 * completed the frame. The two threads never use the same data at the same
 * time, because the emulation starts a new frame only after the graphic thread
 * is idle.
 *
 * The hardware has no depth buffer, and draws the scene from the back to the
 * front. Here the position in the scene is the depth: the opaque polygons are
 * drawn first, from the front to skip the hidden pixels, and then the sprites
 * and the translucent polygons in the original order.
 *
 * The textures are tilemaps of tiles of 16x16 in ROM, uploaded only once. The
 * fragment program finds the tile, the pen and the color as the hardware,
 * without a filter.
 *
 * The image has the resolution of the output, with the text layer enlarged.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * Compared to the software renderer, the shading isn't rounded to 64 levels.
 */

#include "driver.h"
#include "osdepend.h"
#include "osdgl.h"
#include "vidhrdw/namcos22gl.h"

#define GL_RED 0x1903
#define GL_R8 0x8229
#define GL_REPLACE 0x1E01

/* the ROMs of the textures and of the sprites */
#define ROM_WIDTH 4096
#define ROM_HEIGHT 4096
#define ROM_SIZE (ROM_WIDTH * ROM_HEIGHT)

#define TILEMAP_WIDTH 256
#define TILEMAP_HEIGHT 4096

#define PALETTE_WIDTH 256
#define PALETTE_HEIGHT 128

/* steps of the depth, exact also in the floating point values */
#define DEPTH_MAX (1 << 20)

/* variants of the fragment program */
#define PROGRAM_TEXTURE 0x01
#define PROGRAM_SPRITE 0x02
#define PROGRAM_ALPHA 0x04
#define PROGRAM_MAX 0x08

struct gl_vertex {
	float x, y, w;
	float depth;
	float u, v, i;
	UINT16 pen[4]; /* first color, mask and shift of the texel, texture bank or sprite */
	UINT8 fog[4]; /* color and factor */
	UINT8 effect[4]; /* fade factor, alpha factor, if the alpha is for all the pens, if over the text */
};

struct gl_primitive {
	int program;
	int over; /* if over the text layer */
	int min_x, max_x, min_y, max_y;
	unsigned vertex, count;
};

struct gl_draw {
	int program;
	int over;
	int blend;
	int min_x, max_x, min_y, max_y;
	unsigned first, count; /* indices */
};

struct gl_program {
	GLuint name;
	GLint poly_fade;
	GLint screen_fade;
	GLint alpha_pen;
};

/* prepared for the graphic thread */
static struct {
	struct ns22_gl_rom rom;
	int is_ss22;
	struct ns22_gl_frame frame;
	struct gl_vertex* vertex;
	unsigned vertex_count, vertex_max;
	struct gl_primitive* primitive;
	unsigned primitive_count, primitive_max;
	UINT32* index;
	unsigned index_count, index_max;
	struct gl_draw* draw;
	unsigned draw_count, draw_max;
	UINT32 palette[PALETTE_HEIGHT][PALETTE_WIDTH];
	UINT8 palette_dirty[PALETTE_HEIGHT];
	UINT32 text[NS22_GL_TEXT_MAX][SCREEN_H][SCREEN_W];
	UINT8 text_used[NS22_GL_TEXT_MAX][SCREEN_H]; /* rows with something visible */
	UINT8 text_dirty[NS22_GL_TEXT_MAX][SCREEN_H];
	UINT32 gamma[256];
	int changed; /* there is a new frame */
} work;

/* used only by the graphic thread */
static struct {
	struct osd_gl_api api;
	GLuint vertex_array;
	GLuint vertex_buffer;
	GLuint index_buffer;
	GLuint quad_array;
	GLuint quad_buffer;
	GLuint tilemap;
	GLuint tile;
	GLuint sprite;
	GLuint palette;
	GLuint gamma;
	GLuint text[NS22_GL_TEXT_MAX];
	struct gl_program program[PROGRAM_MAX];
	GLuint text_program;
	GLuint mix_program;
	GLint mix_fade;
	GLint mix_white;
	GLuint framebuffer[2]; /* scene, and final image */
	GLuint target[2];
	GLuint depth;
	int width, height; /* size of the target */
	int image; /* target to display */
	unsigned drawn, draws; /* statistics */
} gpu;

/*
 * Preparation, in the asynchronous thread
 */

static void* vector_reserve(void* ptr, unsigned* max, unsigned count, unsigned size)
{
	if (count <= *max)
		return ptr;
	*max = MAX(count, *max * 2);
	ptr = realloc(ptr, (size_t)*max * size);
	if (!ptr)
		fatalerror("Out of memory for the System 22 video\n");
	return ptr;
}

#define VECTOR_RESERVE(name, count) \
	work.name = vector_reserve(work.name, &work.name ## _max, work.name ## _count + (count), sizeof(*work.name))

void ns22_gl_begin(const struct ns22_gl_frame* frame)
{
	int i;

	work.frame = *frame;
	work.vertex_count = work.primitive_count = work.index_count = work.draw_count = 0;

	for (i = 0; i < PALETTE_HEIGHT; ++i) {
		const UINT32* src = frame->pens + i * PALETTE_WIDTH;
		UINT32* dst = work.palette[i];
		UINT32 diff = 0;
		int j;
		for (j = 0; j < PALETTE_WIDTH; ++j) {
			UINT32 c = (src[j] >> 16 & 0xff) | (src[j] & 0xff00) | (src[j] & 0xff) << 16;
			diff |= dst[j] ^ c;
			dst[j] = c;
		}
		if (diff)
			work.palette_dirty[i] = 1;
	}
	for (i = 0; i < 256; ++i)
		work.gamma[i] = frame->gamma[0][i] >> 16 | frame->gamma[1][i] | frame->gamma[2][i] << 16;
}

/**
 * Find the vertex where to start the fan of triangles.
 * The hardware also draws concave quads, and starting from the wrong vertex
 * the triangles would go out of their outline.
 * Return -1 if there isn't one, as when the outline crosses itself.
 */
static int fan_start(int count, const vertex_t* v)
{
	int start, i;

	for (start = 0; start < count; ++start) {
		const vertex_t* a = &v[start];
		int positive = 0, negative = 0;
		for (i = 1; i + 1 < count; ++i) {
			const vertex_t* b = &v[(start + i) % count];
			const vertex_t* c = &v[(start + i + 1) % count];
			double area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
			positive |= area > 0;
			negative |= area < 0;
		}
		if (!positive || !negative)
			return start;
	}
	return -1;
}

/**
 * Compute the point where two edges cross. Return 0 if they don't.
 */
static int edge_cross(const vertex_t* a, const vertex_t* b, const vertex_t* c, const vertex_t* d, vertex_t* cross)
{
	double abx = b->x - a->x, aby = b->y - a->y;
	double cdx = d->x - c->x, cdy = d->y - c->y;
	double area = abx * cdy - aby * cdx;
	double s, t;
	int i;

	if (area == 0)
		return 0;
	s = ((c->x - a->x) * cdy - (c->y - a->y) * cdx) / area;
	t = ((c->x - a->x) * aby - (c->y - a->y) * abx) / area;
	if (s <= 0 || s >= 1 || t <= 0 || t >= 1)
		return 0;
	cross->x = a->x + abx * s;
	cross->y = a->y + aby * s;
	/* the two edges can have different values */
	for (i = 0; i < 4; ++i)
		cross->p[i] = (a->p[i] + (b->p[i] - a->p[i]) * s + c->p[i] + (d->p[i] - c->p[i]) * t) / 2;
	return 1;
}

static void primitive_add(const raster_clip* rc, const object_data* extra, int program, int count, const vertex_t* v, struct gl_vertex* attribute)
{
	struct gl_primitive* p;
	struct gl_vertex* vertex;
	int start = MAX(fan_start(count, v), 0);
	int i;

	attribute->fog[0] = extra->fog_r;
	attribute->fog[1] = extra->fog_g;
	attribute->fog[2] = extra->fog_b;
	attribute->fog[3] = extra->fogfactor;
	attribute->effect[0] = extra->fadefactor;
	attribute->effect[2] = extra->alpha_enabled;
	attribute->effect[3] = extra->prioverchar & 1;
	if (attribute->effect[1] != 0xff)
		program |= PROGRAM_ALPHA;

	VECTOR_RESERVE(primitive, 1);
	VECTOR_RESERVE(vertex, count);
	p = &work.primitive[work.primitive_count++];
	p->program = program;
	p->over = extra->prioverchar & 1;
	p->min_x = rc->minx;
	p->max_x = rc->maxx;
	p->min_y = rc->miny;
	p->max_y = rc->maxy;
	p->vertex = work.vertex_count;
	p->count = count;

	attribute->depth = 1 - MIN(work.primitive_count, DEPTH_MAX - 1) / (float)DEPTH_MAX;
	vertex = work.vertex + work.vertex_count;
	for (i = 0; i < count; ++i) {
		const vertex_t* s = &v[(start + i) % count];
		attribute->x = s->x;
		attribute->y = s->y;
		if (program & PROGRAM_SPRITE) {
			attribute->w = 1;
			attribute->u = s->p[0] - extra->flipx;
			attribute->v = s->p[1] - extra->flipy;
		} else {
			/* the coordinates are divided by the distance */
			attribute->w = s->p[0];
			attribute->u = s->p[1] / s->p[0];
			attribute->v = s->p[2] / s->p[0];
			/* without the shading, the value that doesn't change the color */
			attribute->i = extra->shade_enabled ? s->p[3] / s->p[0] - 0.5 : 64;
		}
		vertex[i] = *attribute;
	}
	work.vertex_count += count;
}

void ns22_gl_polygon(const raster_clip* rc, const object_data* extra, int count, const vertex_t* v)
{
	struct gl_vertex attribute;
	int program = extra->texture_enabled ? PROGRAM_TEXTURE : 0;
	int base = extra->pens - work.frame.pens;

	memset(&attribute, 0, sizeof(attribute));
	attribute.pen[1] = 0xff;
	attribute.pen[3] = extra->bn;
	if (extra->cmode & 4) {
		base += 0xec + ((extra->cmode & 8) << 1);
		attribute.pen[1] = 0x03;
		attribute.pen[2] = 2 * (~extra->cmode & 3);
	} else if (extra->cmode & 2) {
		base += 0xe0 + ((extra->cmode & 8) << 1);
		attribute.pen[1] = 0x0f;
		attribute.pen[2] = 4 * (~extra->cmode & 1);
	}
	attribute.pen[0] = base;
	attribute.effect[1] = 0xff - extra->alpha;

	/* a quad with the outline that crosses itself is formed by two triangles */
	if (count == 4 && fan_start(count, v) < 0) {
		vertex_t part[3];
		int i;
		for (i = 0; i < 2; ++i)
			if (edge_cross(&v[i], &v[i + 1], &v[i + 2], &v[(i + 3) & 3], &part[0])) {
				part[1] = v[i + 1];
				part[2] = v[i + 2];
				primitive_add(rc, extra, program, 3, part, &attribute);
				part[1] = v[(i + 3) & 3];
				part[2] = v[i];
				primitive_add(rc, extra, program, 3, part, &attribute);
				return;
			}
	}
	primitive_add(rc, extra, program, count, v, &attribute);
}

void ns22_gl_sprite(const raster_clip* rc, const object_data* extra, const vertex_t* v)
{
	struct gl_vertex attribute;

	memset(&attribute, 0, sizeof(attribute));
	attribute.pen[0] = extra->pens - work.frame.pens;
	attribute.pen[1] = 0xff;
	attribute.pen[3] = (extra->source - work.rom.sprite) / (32 * 32);
	attribute.effect[1] = extra->alpha;
	primitive_add(rc, extra, PROGRAM_SPRITE, 4, v, &attribute);
}

void ns22_gl_text(int layer, int y, const UINT32* row)
{
	work.text_used[layer][y] = row != 0;
	if (row && memcmp(work.text[layer][y], row, sizeof(work.text[layer][y])) != 0) {
		memcpy(work.text[layer][y], row, sizeof(work.text[layer][y]));
		work.text_dirty[layer][y] = 1;
	}
}

static void draw_add(const struct gl_primitive* p, int blend)
{
	struct gl_draw* draw = work.draw_count ? &work.draw[work.draw_count - 1] : 0;
	UINT32* index;
	unsigned i;

	if (!draw || draw->program != p->program || draw->over != p->over || draw->blend != blend
		|| draw->min_x != p->min_x || draw->max_x != p->max_x || draw->min_y != p->min_y || draw->max_y != p->max_y) {
		VECTOR_RESERVE(draw, 1);
		draw = &work.draw[work.draw_count++];
		draw->program = p->program;
		draw->over = p->over;
		draw->blend = blend;
		draw->min_x = p->min_x;
		draw->max_x = p->max_x;
		draw->min_y = p->min_y;
		draw->max_y = p->max_y;
		draw->first = work.index_count;
		draw->count = 0;
	}
	VECTOR_RESERVE(index, (p->count - 2) * 3);
	index = work.index + work.index_count;
	for (i = 2; i < p->count; ++i) {
		*index++ = p->vertex;
		*index++ = p->vertex + i - 1;
		*index++ = p->vertex + i;
	}
	draw->count += (p->count - 2) * 3;
	work.index_count += (p->count - 2) * 3;
}

void ns22_gl_end(void)
{
	unsigned i;

	for (i = work.primitive_count; i-- > 0; )
		if (!(work.primitive[i].program & (PROGRAM_SPRITE | PROGRAM_ALPHA)))
			draw_add(&work.primitive[i], 0);
	for (i = 0; i < work.primitive_count; ++i)
		if (work.primitive[i].program & (PROGRAM_SPRITE | PROGRAM_ALPHA))
			draw_add(&work.primitive[i], (work.primitive[i].program & PROGRAM_ALPHA) != 0);
	work.changed = 1;
}

/*
 * Drawing, in the graphic thread
 */

static const char* const ATTRIBUTES[] = { "position", "coord", "pen", "fog", "effect", 0 };

/*
 * The coordinates are already projected, and the inverse of the distance is
 * the last one.
 */
static const char VERTEX[] =
	"in vec4 position;\n"
	"in vec3 coord;\n"
	"in vec4 pen;\n"
	"in vec4 fog;\n"
	"in vec4 effect;\n"
	"out vec3 uv;\n"
	"flat out vec4 obj_pen;\n"
	"flat out vec4 obj_fog;\n"
	"flat out vec4 obj_effect;\n"
	"void main() {\n"
	"	uv = coord;\n"
	"	obj_pen = pen;\n"
	"	obj_fog = vec4(fog.rgb * (1.0 / 255.0), fog.a > 0.0 ? (fog.a + 1.0) * (1.0 / 256.0) : 0.0);\n"
	"	obj_effect = effect;\n"
	"	if (effect.x > 0.0) obj_effect.x = (effect.x + 1.0) * (1.0 / 256.0);\n"
	"	gl_Position = vec4(vec3(position.xy * vec2(1.0 / 320.0, 1.0 / 240.0), position.w * 2.0) - 1.0, 1.0) / position.z;\n"
	"}\n";

static struct gl_program* program_get(int variant)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct gl_program* program = &gpu.program[variant];
	const char* fog = "	c = mix(c, obj_fog.rgb, obj_fog.a);\n";
	const char* shade = "	c = min(c * max(uv.z * (4.0 / 256.0), 0.0), 1.0);\n";
	char source[4096];

	if (program->name)
		return program;

	snprintf(source, sizeof(source),
		"in vec3 uv;\n"
		"flat in vec4 obj_pen;\n"
		"flat in vec4 obj_fog;\n"
		"flat in vec4 obj_effect;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tilemap;\n"
		"uniform sampler2D tile;\n"
		"uniform sampler2D sprite;\n"
		"uniform sampler2D palette;\n"
		"uniform vec3 poly_fade;\n"
		"uniform vec3 screen_fade;\n"
		"uniform int alpha_pen;\n"
		"void main() {\n"
		"	ivec4 obj = ivec4(obj_pen);\n"
		"	int pen = 0;\n"
		"%s"
		"	int index = obj.x + ((pen >> obj.z) & obj.y);\n"
		"	vec3 c = texelFetch(palette, ivec2(index & 255, (index >> 8) & 127), 0).rgb;\n"
		"%s%s%s"
		"	pixel = vec4(c, %s);\n"
		"}\n",
		variant & PROGRAM_SPRITE ?
		"	ivec2 t = clamp(ivec2(uv.xy), 0, 31);\n"
		"	pen = int(texelFetch(sprite, ivec2(obj.w & 127, obj.w >> 7) * 32 + t, 0).r * 255.0 + 0.5);\n"
		"	if (pen == 255) discard;\n":
		variant & PROGRAM_TEXTURE ?
	        /* the attribute of a tile mirrors and rotates it */
		"	ivec2 t = ivec2(uv.xy) & 4095;\n"
		"	ivec3 e = ivec3(texelFetch(tilemap, ivec2(t.x >> 4, obj.w * 256 + (t.y >> 4)), 0).rgb * 255.0 + 0.5);\n"
		"	t &= 15;\n"
		"	if ((e.z & 4) != 0) t.x = 15 - t.x;\n"
		"	if ((e.z & 2) != 0) t.y = 15 - t.y;\n"
		"	if ((e.z & 8) != 0) t = t.yx;\n"
		"	pen = int(texelFetch(tile, e.xy * 16 + t, 0).r * 255.0 + 0.5);\n": "",
		variant & PROGRAM_SPRITE ? fog : work.is_ss22 ? shade : fog,
		variant & PROGRAM_SPRITE ? "" : work.is_ss22 ? fog : shade,
		!work.is_ss22 ? "" : variant & PROGRAM_SPRITE ?
		"	c = mix(c, screen_fade, obj_effect.x);\n":
		"	c = mix(c * poly_fade, screen_fade, obj_effect.x);\n",
		variant & PROGRAM_ALPHA ?
		"obj_effect.z > 0.0 || pen == alpha_pen ? obj_effect.y * (1.0 / 256.0) : 1.0" :
		"obj_effect.w");
	program->name = osd_gl_program(gl, VERTEX, source, ATTRIBUTES);
	program->poly_fade = gl->GetUniformLocation(program->name, "poly_fade");
	program->screen_fade = gl->GetUniformLocation(program->name, "screen_fade");
	program->alpha_pen = gl->GetUniformLocation(program->name, "alpha_pen");
	gl->UseProgram(program->name);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "palette"), 0);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "tilemap"), 1);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "tile"), 2);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "sprite"), 3);
	return program;
}

static void frame_upload(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	int i, y;

	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindTexture(GL_TEXTURE_2D, gpu.palette);
	for (y = 0; y < PALETTE_HEIGHT; ++y) {
		int first = y;
		while (y < PALETTE_HEIGHT && work.palette_dirty[y])
			work.palette_dirty[y++] = 0;
		if (first != y)
			gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, first, PALETTE_WIDTH, y - first, GL_RGBA, GL_UNSIGNED_BYTE, work.palette[first]);
	}
	gl->BindTexture(GL_TEXTURE_2D, gpu.gamma);
	gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, work.gamma);
	for (i = 0; i < NS22_GL_TEXT_MAX; ++i) {
		gl->BindTexture(GL_TEXTURE_2D, gpu.text[i]);
		for (y = 0; y < SCREEN_H; ++y) {
			int first = y;
			while (y < SCREEN_H && work.text_dirty[i][y])
				work.text_dirty[i][y++] = 0;
			if (first != y)
				gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, first, SCREEN_W, y - first, GL_RGBA, GL_UNSIGNED_BYTE, work.text[i][first]);
		}
	}
	if (work.index_count) {
		gl->BindVertexArray(gpu.vertex_array);
		gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
		gl->BufferData(GL_ARRAY_BUFFER, work.vertex_count * sizeof(work.vertex[0]), work.vertex, GL_STREAM_DRAW);
		gl->BufferData(GL_ELEMENT_ARRAY_BUFFER, work.index_count * sizeof(work.index[0]), work.index, GL_STREAM_DRAW);
	}
}

/**
 * Create the targets with the resolution of the output.
 */
static void target_create(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	float scale_x, scale_y;
	int width, height;
	int i;

	osd_gl_output_scale(&scale_x, &scale_y);
	width = (int)(SCREEN_W * scale_x + 0.5f);
	height = (int)(SCREEN_H * scale_y + 0.5f);
	if (gpu.width == width && gpu.height == height)
		return;
	gpu.width = width;
	gpu.height = height;
	work.changed = 1;

	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindRenderbuffer(GL_RENDERBUFFER, gpu.depth);
	gl->RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	for (i = 0; i < 2; ++i) {
		gl->BindTexture(GL_TEXTURE_2D, gpu.target[i]);
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
		gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer[i]);
		gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu.target[i], 0);
		if (i == 0)
			gl->FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gpu.depth);
	}
}

static void scissor_set(int min_x, int min_y, int max_x, int max_y)
{
	const float scale_x = gpu.width / (float)SCREEN_W;
	const float scale_y = gpu.height / (float)SCREEN_H;
	int x0 = (int)(min_x * scale_x + 0.5f);
	int y0 = (int)(min_y * scale_y + 0.5f);
	int x1 = (int)((max_x + 1) * scale_x + 0.5f);
	int y1 = (int)((max_y + 1) * scale_y + 0.5f);

	gpu.api.Scissor(x0, y0, x1 - x0, y1 - y0);
}

static void quad_draw(GLuint program, GLuint texture)
{
	const struct osd_gl_api* gl = &gpu.api;

	gl->UseProgram(program);
	gl->BindVertexArray(gpu.quad_array);
	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindTexture(GL_TEXTURE_2D, texture);
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/**
 * Draw a text layer of the Super System 22, only over the pixels with the
 * given stencil value.
 */
static void text_draw(int layer, int stencil)
{
	const struct osd_gl_api* gl = &gpu.api;
	int y;

	gl->Disable(GL_DEPTH_TEST);
	gl->Enable(GL_SCISSOR_TEST);
	gl->Enable(GL_BLEND);
	gl->BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	gl->Enable(GL_STENCIL_TEST);
	gl->StencilFunc(GL_EQUAL, stencil, 255);
	gl->StencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
	/* the content of the other rows is an old one */
	for (y = 0; y < SCREEN_H; ++y) {
		int first = y;
		while (y < SCREEN_H && work.text_used[layer][y])
			++y;
		if (first != y) {
			scissor_set(0, first, SCREEN_W - 1, y - 1);
			quad_draw(gpu.text_program, gpu.text[layer]);
		}
	}
}

static void scene_draw(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct ns22_gl_frame* frame = &work.frame;
	const struct gl_draw* last = 0;
	unsigned i;

	gl->BindVertexArray(gpu.vertex_array);
	gl->ActiveTexture(GL_TEXTURE0 + 1);
	gl->BindTexture(GL_TEXTURE_2D, gpu.tilemap);
	gl->ActiveTexture(GL_TEXTURE0 + 2);
	gl->BindTexture(GL_TEXTURE_2D, gpu.tile);
	gl->ActiveTexture(GL_TEXTURE0 + 3);
	gl->BindTexture(GL_TEXTURE_2D, gpu.sprite);
	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindTexture(GL_TEXTURE_2D, gpu.palette);
	gl->Enable(GL_DEPTH_TEST);
	gl->DepthFunc(GL_LESS);
	gl->Enable(GL_SCISSOR_TEST);
	gl->BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	/* the stencil keeps if the last primitive is over the text layer */
	if (work.is_ss22)
		gl->Enable(GL_STENCIL_TEST);
	gl->StencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
	for (i = 0; i < work.draw_count; ++i) {
		const struct gl_draw* draw = &work.draw[i];
		if (!last || last->program != draw->program) {
			struct gl_program* program = program_get(draw->program);
			gl->UseProgram(program->name);
			gl->Uniform3f(program->poly_fade, frame->poly_fade[0] / 256.0f, frame->poly_fade[1] / 256.0f, frame->poly_fade[2] / 256.0f);
			gl->Uniform3f(program->screen_fade, frame->screen_fade[0] / 255.0f, frame->screen_fade[1] / 255.0f, frame->screen_fade[2] / 255.0f);
			gl->Uniform1i(program->alpha_pen, frame->alpha_pen);
		}
		if (!last || last->blend != draw->blend) {
			if (draw->blend)
				gl->Enable(GL_BLEND);
			else
				gl->Disable(GL_BLEND);
		}
		if (!last || last->over != draw->over)
			gl->StencilFunc(GL_ALWAYS, 1 + draw->over, 255);
		scissor_set(draw->min_x, draw->min_y, draw->max_x, draw->max_y);
		gl->DrawElements(GL_TRIANGLES, draw->count, GL_UNSIGNED_INT, (const void*)(size_t)(draw->first * sizeof(UINT32)));
		last = draw;
	}
	gpu.draws += work.draw_count;
}

/**
 * Draw the final image, with the gamma, and with System 22 also with the text
 * layer and the fade.
 */
static void mix_draw(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	const int* fade = work.frame.screen_fade;
	int white = fade[0] > 0x100 || fade[1] > 0x100 || fade[2] > 0x100;

	gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer[1]);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_STENCIL_TEST);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Disable(GL_BLEND);
	gl->ActiveTexture(GL_TEXTURE0 + 1);
	gl->BindTexture(GL_TEXTURE_2D, gpu.gamma);
	gl->ActiveTexture(GL_TEXTURE0 + 2);
	gl->BindTexture(GL_TEXTURE_2D, gpu.text[NS22_GL_TEXT_HIGH]);
	gl->UseProgram(gpu.mix_program);
	if (!work.is_ss22) {
		gl->Uniform3f(gpu.mix_fade, fade[0], fade[1], fade[2]);
		/* the black components must be able to scale up */
		gl->Uniform3f(gpu.mix_white, white && fade[0] > 0x100, white && fade[1] > 0x100, white && fade[2] > 0x100);
	}
	quad_draw(gpu.mix_program, gpu.target[0]);
}

static void renderer_render(struct osd_gl_image* image)
{
	static const GLenum attachments[] = { GL_COLOR_ATTACHMENT0, GL_DEPTH_STENCIL_ATTACHMENT };
	const struct osd_gl_api* gl = &gpu.api;
	UINT32 bg = work.frame.bg;

	target_create();
	if (work.changed) {
		frame_upload();

		gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer[0]);
		gl->Viewport(0, 0, gpu.width, gpu.height);
		gl->Disable(GL_DITHER);
		gl->Disable(GL_CULL_FACE);
		gl->Disable(GL_SCISSOR_TEST);
		gl->DepthMask(1);
		osd_gl_clear_depth(gl, 1);
		/* the alpha is if the pixel is over the text layer, used with System 22 */
		gl->ClearColor((bg >> 16 & 0xff) / 255.0f, (bg >> 8 & 0xff) / 255.0f, (bg & 0xff) / 255.0f, 0);
		gl->Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
		if (work.is_ss22)
			text_draw(NS22_GL_TEXT_LOW, 0);
		scene_draw();
		if (work.is_ss22)
			text_draw(NS22_GL_TEXT_HIGH, 1);
		if (gl->InvalidateFramebuffer)
			gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 1, attachments + 1);
		gpu.image = !work.is_ss22 || !work.frame.gamma_identity;
		if (gpu.image)
			mix_draw();
		gl->Disable(GL_DEPTH_TEST);
		gl->Disable(GL_STENCIL_TEST);
		gl->Disable(GL_SCISSOR_TEST);
		gl->Disable(GL_BLEND);
		gl->ActiveTexture(GL_TEXTURE0);
		work.changed = 0;
		++gpu.drawn;
	}

	memset(image, 0, sizeof(*image));
	image->texture = gpu.target[gpu.image];
	image->width = SCREEN_W;
	image->height = SCREEN_H;
	image->u1 = image->v1 = 1;
}

static GLuint texture_create(GLint format, int width, int height)
{
	const struct osd_gl_api* gl = &gpu.api;
	GLuint name;

	gl->GenTextures(1, &name);
	gl->BindTexture(GL_TEXTURE_2D, name);
	if (width)
		gl->TexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, format == GL_R8 ? GL_RED : GL_RGBA, GL_UNSIGNED_BYTE, 0);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return name;
}

/**
 * Upload a ROM with square tiles, each one with contiguous texels, placing
 * them side by side.
 */
static int rom_upload(const UINT8* data, unsigned size, int tile)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned strip = ROM_WIDTH * tile;
	UINT8* buffer = malloc(strip);
	unsigned i;
	int x, y;

	if (!buffer)
		return -1;
	for (i = 0; i < ROM_SIZE / strip && (i + 1) * strip <= size; ++i) {
		const UINT8* src = data + i * strip;
		for (x = 0; x < ROM_WIDTH; x += tile)
			for (y = 0; y < tile; ++y) {
				memcpy(buffer + y * ROM_WIDTH + x, src, tile);
				src += tile;
			}
		gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, i * tile, ROM_WIDTH, tile, GL_RED, GL_UNSIGNED_BYTE, buffer);
	}
	free(buffer);
	return 0;
}

static int tilemap_upload(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	UINT32* buffer = malloc(TILEMAP_WIDTH * TILEMAP_HEIGHT * sizeof(UINT32));
	int i;

	if (!buffer)
		return -1;
	for (i = 0; i < TILEMAP_WIDTH * TILEMAP_HEIGHT; ++i)
		buffer[i] = work.rom.tilemap[i] >> 12 | (work.rom.tilemap[i] & 0xf) << 16;
	gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, TILEMAP_WIDTH, TILEMAP_HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, buffer);
	free(buffer);
	return 0;
}

/**
 * Create the objects in a new context.
 */
static int renderer_start(const struct osd_gl_api* api)
{
	static const char quad_vertex[] =
		"in vec2 position;\n"
		"out vec2 uv;\n"
		"void main() {\n"
		"	uv = position;\n"
		"	gl_Position = vec4(position * 2.0 - 1.0, 0.0, 1.0);\n"
		"}\n";
	static const char text_fragment[] =
		"in vec2 uv;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"void main() {\n"
		"	pixel = texture(tex, uv);\n"
		"}\n";
	static const char mix_ss22[] = "";
	static const char mix_s22[] =
		"	if (s.a < 0.5) {\n"
		"		vec4 t = floor(texture(text, uv) * 255.0 + 0.5);\n"
		"		if (t.a > 192.0)\n"
		"			c = t.rgb;\n"
		"		else if (t.a > 0.0)\n"
		"			c = floor(c * t.rgb * (1.0 / 256.0));\n"
		"	}\n"
		"	c += white * vec3(lessThan(c, vec3(0.5)));\n"
		"	c = min(floor(c * fade * (1.0 / 256.0)), 255.0);\n";
	static const float quad[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	const struct osd_gl_api* gl = &gpu.api;
	char source[2048];
	int i;

	memset(&gpu, 0, sizeof(gpu));
	gpu.api = *api;
	/* send all again */
	memset(work.palette_dirty, 1, sizeof(work.palette_dirty));
	memset(work.text_dirty, 1, sizeof(work.text_dirty));
	work.changed = 1;

	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->BindVertexArray(gpu.vertex_array);
	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->GenBuffers(1, &gpu.index_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.index_buffer);
	for (i = 0; ATTRIBUTES[i]; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, x));
	gl->VertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, u));
	gl->VertexAttribPointer(2, 4, GL_UNSIGNED_SHORT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, pen));
	gl->VertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, fog));
	gl->VertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, effect));

	gl->GenVertexArrays(1, &gpu.quad_array);
	gl->BindVertexArray(gpu.quad_array);
	gl->GenBuffers(1, &gpu.quad_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.quad_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
	gl->EnableVertexAttribArray(0);
	gl->VertexAttribPointer(0, 2, GL_FLOAT, 0, 2 * sizeof(float), 0);

	gl->ActiveTexture(GL_TEXTURE0);
	gl->PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	gpu.tilemap = texture_create(GL_RGBA8, TILEMAP_WIDTH, TILEMAP_HEIGHT);
	if (tilemap_upload() != 0)
		return -1;
	gpu.tile = texture_create(GL_R8, ROM_WIDTH, ROM_HEIGHT);
	if (rom_upload(work.rom.tile, work.rom.tile_size, 16) != 0)
		return -1;
	if (work.rom.sprite_size) {
		gpu.sprite = texture_create(GL_R8, ROM_WIDTH, ROM_HEIGHT);
		if (rom_upload(work.rom.sprite, work.rom.sprite_size, 32) != 0)
			return -1;
	}
	gpu.palette = texture_create(GL_RGBA8, PALETTE_WIDTH, PALETTE_HEIGHT);
	gpu.gamma = texture_create(GL_RGBA8, 256, 1);
	for (i = 0; i < NS22_GL_TEXT_MAX; ++i)
		gpu.text[i] = texture_create(GL_RGBA8, SCREEN_W, SCREEN_H);
	for (i = 0; i < 2; ++i)
		gpu.target[i] = texture_create(GL_RGBA8, 0, 0);
	gl->GenRenderbuffers(1, &gpu.depth);
	gl->GenFramebuffers(2, gpu.framebuffer);

	gpu.text_program = osd_gl_program(gl, quad_vertex, text_fragment, ATTRIBUTES);

	snprintf(source, sizeof(source),
		"in vec2 uv;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D scene;\n"
		"uniform sampler2D gamma;\n"
		"uniform sampler2D text;\n"
		"uniform vec3 fade;\n"
		"uniform vec3 white;\n"
		"void main() {\n"
		"	vec4 s = texelFetch(scene, ivec2(gl_FragCoord.xy), 0);\n"
		"	vec3 c = floor(s.rgb * 255.0 + 0.5);\n"
		"%s"
		"	ivec3 i = ivec3(c + 0.5);\n"
		"	pixel = vec4(texelFetch(gamma, ivec2(i.r, 0), 0).r, texelFetch(gamma, ivec2(i.g, 0), 0).g, texelFetch(gamma, ivec2(i.b, 0), 0).b, 1.0);\n"
		"}\n", work.is_ss22 ? mix_ss22 : mix_s22);
	gpu.mix_program = osd_gl_program(gl, quad_vertex, source, ATTRIBUTES);
	gpu.mix_fade = gl->GetUniformLocation(gpu.mix_program, "fade");
	gpu.mix_white = gl->GetUniformLocation(gpu.mix_program, "white");
	gl->UseProgram(gpu.mix_program);
	gl->Uniform1i(gl->GetUniformLocation(gpu.mix_program, "scene"), 0);
	gl->Uniform1i(gl->GetUniformLocation(gpu.mix_program, "gamma"), 1);
	gl->Uniform1i(gl->GetUniformLocation(gpu.mix_program, "text"), 2);

	/* also the most used variant, to detect the errors at the start */
	return gpu.text_program && gpu.mix_program && program_get(PROGRAM_TEXTURE)->name ? 0 : -1;
}

static const struct osd_gl_renderer renderer = {
	renderer_start,
	renderer_render
};

int ns22_gl_start(const struct ns22_gl_rom* rom, int is_ss22)
{
	memset(&work, 0, sizeof(work));
	work.rom = *rom;
	work.is_ss22 = is_ss22;
	osd_gl_renderer_set(&renderer);
	return 0;
}

void ns22_gl_stop(void)
{
	osd_async_drain();
	osd_game_bitmap_wait();
	osd_gl_renderer_set(0);
	logerror("s22gl: image %dx%d, frames %u, draws %u\n", gpu.width, gpu.height, gpu.drawn, gpu.draws);
	free(work.vertex);
	free(work.primitive);
	free(work.index);
	free(work.draw);
	work.vertex = 0;
	work.primitive = 0;
	work.index = 0;
	work.draw = 0;
}

