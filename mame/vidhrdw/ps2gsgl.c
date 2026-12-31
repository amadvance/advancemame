// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * OpenGL renderer of the PlayStation 2 graphics synthesizer.
 *
 * The asynchronous thread, that executes the registers, collects in a job the primitives
 * and the changes of the local memory. The graphic thread draws the job with its own copy
 * of the memory. The two threads never use the same job.
 *
 * In the frames not displayed the primitives are lost if their buffer is drawn in all the
 * frames, assuming that the next one draws it again from the start. The other buffers, like
 * the textures drawn only once, and the changes of the memory are always updated.
 *
 * The buffers drawn are kept in the GPU, with the resolution of the output. The local
 * memory is divided in pages, and for each page it's known where the last content is, in
 * the memory or in a buffer of the GPU. The content is moved only when it's needed
 * somewhere else. The colors and the alpha of a page are tracked separately, because the
 * games keep textures in the alpha of the buffers of 24 bits.
 *
 * The alpha of the buffers is stored doubled, as the hardware uses 128 for one. Then the
 * alpha of the buffer is also the factor of the blending, and almost all the operations
 * are supported by the fixed blending of OpenGL. The values over 128 are lost, but not
 * the result of the test of the destination alpha.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device.
 *
 * It favors the speed over the accuracy. The colors are never dithered, because the
 * buffers have always 8 bits for color. The sums of colors that wrap, the masks with only
 * some of the bits of a color, and the blending selected by the alpha of the pixel (PABE)
 * are not emulated.
 */

#include <math.h>
#include "driver.h"
#include "osdepend.h"
#include "osdgl.h"
#include "ps2gs.h"

#define GL_FUNC_ADD 0x8006
#define GL_FUNC_SUBTRACT 0x800A
#define GL_FUNC_REVERSE_SUBTRACT 0x800B
#define GL_REPLACE 0x1E01
#define GL_UNSIGNED_INT_24_8 0x84FA
#define GL_DEPTH_STENCIL 0x84F9
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_NONE 0

#define PAGE_SIZE 0x2000

/* parts of the pixels, tracked separately */
#define PLANE_COLOR 1
#define PLANE_ALPHA 2
#define PLANE_ALL 3
#define PLANE_MAX 2

/* limits of a job, bigger only if the frames are not displayed */
#define JOB_VERTEX_MAX 0x200000
#define JOB_DATA_MAX 0x4000000

/*
 * Buffers in the GPU. The content of the ones removed is lost, so they must be enough for a
 * whole frame. A post processing of motogp uses each page of the screen as a different buffer.
 */
#define TARGET_MAX 192
#define TEXTURE_HASH 1024
#define TEXTURE_BYTES_MAX (96 * 1024 * 1024)
#define TEXTURE_COUNT_MAX 8192
#define TEXTURE_AGE_MIN 4 /* jobs before evicting a texture */

int gs_gl_active;

/*
 * Jobs.
 */

struct gl_vertex {
	float x, y, z;
	UINT32 color;
	float s, t, q; /* in texels with q equal to 1, if they are not divided */
	float fog;
};

enum {
	COMMAND_DRAW,
	COMMAND_PAGE, /* part of a page of the memory */
	COMMAND_COPY
};

struct gl_command {
	UINT8 type;
	UINT8 planes; /* of the page */
	UINT8 sprites; /* if there are only sprites */
	UINT8 alpha_min; /* of the vertices */
	UINT8 alpha_max;
	UINT32 state; /* index of the state, of the page, or of the copy */
	UINT32 clut; /* index of the palette */
	UINT32 first; /* vertex, or offset of the data */
	UINT32 count;
	INT32 x0, y0, x1, y1; /* pixels written, the limits are included */
	double area; /* of all the primitives */
};

struct gl_copy {
	struct gs_surface source;
	struct gs_surface target;
	INT32 sx, sy, dx, dy, width, height, direction;
};

struct gl_clut {
	UINT64 hash;
	UINT32 color[256];
};

struct gl_array {
	void* data;
	UINT32 count;
	UINT32 max;
};

struct gl_job {
	struct gl_array command, state, clut, vertex, copy, data;
	int display; /* if there is an image to show */
	struct gs_screen screen;
	struct gs_pages redrawn; /* first page of the buffers drawn in all the last frames */
};

/* the first is of the asynchronous thread, and the other one of the graphic thread */
static struct gl_job jobs[2];
static struct gl_job* job_write;
static struct gl_job* job_read;
static int job_ready; /* the read job was not drawn yet */
static int job_lost; /* the last job was not displayed, and some primitives were lost */

/**
 * State of the asynchronous thread.
 */
static struct {
	struct gs_state state;
	int state_new; /* not in the job */
	UINT32 clut[256];
	int clut_new;
	UINT32 clut_count;
	int open; /* the last command can be extended */
	struct gs_pages dirty[PLANE_MAX]; /* pages not sent yet */
	struct gs_pages drawn; /* pages with the last content in the GPU */
	int planes; /* parts of the pixels written by the state */
	int opaque; /* the state replaces all the pixels */
	struct gs_pages written; /* by the state */
	struct gs_pages buffer; /* first page of the buffers drawn after the last display */
	struct gs_pages source; /* first page of the textures used */
	struct gs_pages sent; /* pages sent */
	struct gs_pages history[2]; /* buffers drawn from the start in the previous displays */
	struct gs_screen screen; /* last display */
} emu;

static void* array_add(struct gl_array* array, UINT32 size, UINT32 count)
{
	void* data;

	if (array->count + count > array->max) {
		array->max = MAX(array->count + count, 2 * array->max);
		array->max = MAX(array->max, 256);
		array->data = realloc(array->data, (size_t)array->max * size);
		if (!array->data)
			fatalerror("Out of memory for the GS OpenGL queue\n");
	}
	data = (UINT8*)array->data + (size_t)array->count * size;
	array->count += count;

	return data;
}

static void job_clear(struct gl_job* job)
{
	job->command.count = job->state.count = job->clut.count = 0;
	job->vertex.count = job->copy.count = job->data.count = 0;
	job->display = 0;
	if (job == job_write) {
		emu.open = 0;
		emu.state_new = emu.clut_new = 1;
	}
}

static struct gl_command* command_add(int type)
{
	struct gl_command* c = array_add(&job_write->command, sizeof(struct gl_command), 1);

	memset(c, 0, sizeof(*c));
	c->type = type;
	emu.open = 0;

	return c;
}

/**
 * Parts of the memory used by a format.
 */
static int psm_planes(UINT32 psm)
{
	switch (psm) {
	case PSMCT24 :
	case PSMZ24 : return PLANE_COLOR;
	case PSMT8H :
	case PSMT4HL :
	case PSMT4HH : return PLANE_ALPHA;
	default : return PLANE_ALL;
	}
}

/**
 * First page of a buffer.
 */
static UINT32 surface_page(const struct gs_surface* s)
{
	return (s->base >> s->layout->page_size) % GS_PAGE_COUNT;
}

static inline void page_add(struct gs_pages* pages, UINT32 page)
{
	pages->bit[page / 64] |= 1ULL << (page % 64);
}

/**
 * Send the changes of the memory in the specified pages.
 */
static void pages_send(const struct gs_pages* pages, int planes)
{
	int i;

	for (i = 0; i < GS_PAGE_COUNT / 64; ++i) {
		UINT64 color = planes & PLANE_COLOR ? emu.dirty[0].bit[i] & pages->bit[i] : 0;
		UINT64 alpha = planes & PLANE_ALPHA ? emu.dirty[1].bit[i] & pages->bit[i] : 0;
		UINT64 bits = color | alpha;

		if (!bits)
			continue;
		emu.dirty[0].bit[i] &= ~color;
		emu.dirty[1].bit[i] &= ~alpha;
		emu.sent.bit[i] |= bits;
		while (bits) {
			int n = __builtin_ctzll(bits);
			UINT64 mask = 1ULL << n;
			struct gl_command* c = command_add(COMMAND_PAGE);
			c->state = i * 64 + n;
			c->planes = (color & mask ? PLANE_COLOR : 0) | (alpha & mask ? PLANE_ALPHA : 0);
			c->first = job_write->data.count;
			memcpy(array_add(&job_write->data, 1, PAGE_SIZE), (const UINT8*)gs_memory + c->state * PAGE_SIZE, PAGE_SIZE);
			bits &= ~mask;
		}
	}
}

struct gs_state* gs_gl_state(void)
{
	emu.state_new = 1;
	emu.open = 0;

	return &emu.state;
}

UINT32* gs_gl_clut(void)
{
	emu.clut_new = 1;
	emu.open = 0;

	return emu.clut;
}

void gs_gl_write(const struct gs_pages* pages, UINT32 psm)
{
	int planes = psm_planes(psm);
	int i;

	emu.open = 0;
	if (planes & PLANE_COLOR)
		pages_merge(&emu.dirty[0], pages);
	if (planes & PLANE_ALPHA)
		pages_merge(&emu.dirty[1], pages);
	/* the parts not written of these pages are rarely still used */
	if (planes == PLANE_ALL)
		for (i = 0; i < GS_PAGE_COUNT / 64; ++i)
			emu.drawn.bit[i] &= ~pages->bit[i];
}

int gs_gl_copy(const struct gs_surface* source, const struct gs_pages* read, const struct gs_surface* target, const struct gs_pages* written, int sx, int sy, int dx, int dy, int width, int height, int direction)
{
	struct gl_command* c;
	struct gl_copy* copy;

	if (!pages_overlap(read, &emu.drawn))
		return 0;

	pages_send(read, psm_planes(source->psm));
	pages_send(written, PLANE_ALL);
	c = command_add(COMMAND_COPY);
	c->state = job_write->copy.count;
	copy = array_add(&job_write->copy, sizeof(*copy), 1);
	copy->source = *source;
	copy->target = *target;
	copy->sx = sx;
	copy->sy = sy;
	copy->dx = dx;
	copy->dy = dy;
	copy->width = width;
	copy->height = height;
	copy->direction = direction;
	pages_merge(&emu.drawn, written);

	return 1;
}

void gs_gl_reset(void)
{
	int i;

	/* the content of the memory replaces the one of the GPU */
	for (i = 0; i < PLANE_MAX; ++i)
		memset(&emu.dirty[i], 0xff, sizeof(emu.dirty[i]));
	memset(&emu.drawn, 0, sizeof(emu.drawn));
	emu.state_new = emu.clut_new = 1;
	emu.open = 0;
}

/**
 * Register the state of the next primitives.
 */
static void state_open(void)
{
	const struct gs_state* d = &emu.state;
	int depth_used = d->depth_test >= 2 || d->depth_write;

	if (!d->frame_mask)
		emu.planes = 0;
	else if (d->frame_bits == 16)
		emu.planes = PLANE_ALL;
	else
		emu.planes = (d->frame_mask & 0xffffff ? PLANE_COLOR : 0) | (d->frame_mask >> 24 ? PLANE_ALPHA : 0);
	emu.opaque = d->depth_test == 1 && d->alpha_test == 1 && !d->date
		&& (!d->blend || (d->blend_a == d->blend_b && d->blend_d == 0));

	if (d->frame_mask)
		page_add(&emu.buffer, surface_page(&d->frame));
	if (d->texture_mode != TEX_NONE)
		page_add(&emu.source, surface_page(&d->texture.level[0]));

	memset(&emu.written, 0, sizeof(emu.written));
	if (d->scissor_x1 > d->scissor_x0 && d->scissor_y1 > d->scissor_y0) {
		gs_pages_add(&emu.written, &d->frame, d->scissor_x0, d->scissor_y0, d->scissor_x1 - 1, d->scissor_y1 - 1);
		if (depth_used)
			gs_pages_add(&emu.written, &d->depth, d->scissor_x0, d->scissor_y0, d->scissor_x1 - 1, d->scissor_y1 - 1);
	}

	memcpy(array_add(&job_write->state, sizeof(*d), 1), d, sizeof(*d));
	emu.state_new = 0;
}

static struct gl_command* draw_open(void)
{
	const struct gs_state* d = &emu.state;
	struct gl_command* c;

	if (job_write->vertex.count > JOB_VERTEX_MAX || job_write->data.count > JOB_DATA_MAX) {
		/* nobody is going to draw it, but the memory has to be sent again */
		job_clear(job_write);
		gs_gl_reset();
	}

	if (emu.state_new)
		state_open();
	if (d->texture_mode != TEX_NONE) {
		pages_send(&d->texture_pages, psm_planes(d->texture.level[0].psm));
		if (d->texture.clut && emu.clut_new) {
			struct gl_clut* clut = array_add(&job_write->clut, sizeof(*clut), 1);
			UINT32 psm = d->texture.level[0].psm;
			int count = psm == PSMT8 || psm == PSMT8H ? 256 : 16;
			int i;
			clut->hash = 0xcbf29ce484222325ULL;
			for (i = 0; i < count; ++i) {
				clut->color[i] = emu.clut[i];
				clut->hash = (clut->hash ^ emu.clut[i]) * 0x9e3779b97f4a7c15ULL + (clut->hash >> 29);
			}
			emu.clut_new = 0;
		}
	}
	pages_send(&emu.written, PLANE_ALL);
	pages_merge(&emu.drawn, &emu.written);

	c = command_add(COMMAND_DRAW);
	c->state = job_write->state.count - 1;
	c->clut = job_write->clut.count - 1;
	c->first = job_write->vertex.count;
	c->sprites = 1;
	c->alpha_min = 255;
	c->x0 = c->y0 = 0x7fffffff;
	c->x1 = c->y1 = -1;
	emu.open = 1;

	return c;
}

/**
 * The hardware has neither infinite nor invalid numbers.
 */
static inline float vertex_float(UINT32 value)
{
	union {
		UINT32 u;
		float f;
	} v;

	v.u = value;
	if (((value >> 23) & 0xff) == 0xff)
		v.u = (value & 0x80000000) | 0x7f7fffff;

	return v.f;
}

static inline void vertex_set(const struct gs_state* d, struct gl_vertex* o, const struct gs_vertex* v, const struct gs_vertex* last)
{
	const struct gs_vertex* flat = d->gouraud ? v : last;

	o->x = v->x * (1.0f / 16);
	o->y = v->y * (1.0f / 16);
	o->z = MIN(v->z, d->depth_max);
	o->color = flat->color;
	o->fog = v->fog * (1.0f / 255);
	if (d->texture_mode == TEX_ST) {
		o->s = vertex_float(v->s);
		o->t = vertex_float(v->t);
		o->q = vertex_float(v->q);
		if (fabsf(o->q) < 1e-30f)
			o->q = 1e-30f;
	} else {
		o->s = (v->uv & 0x3fff) * (1.0f / 16);
		o->t = ((v->uv >> 16) & 0x3fff) * (1.0f / 16);
		o->q = 1;
	}
}

/**
 * Four vertices in two triangles.
 */
static void quad_put(struct gl_vertex* o, const struct gl_vertex* a, const struct gl_vertex* b, const struct gl_vertex* c, const struct gl_vertex* d)
{
	o[0] = *a;
	o[1] = *b;
	o[2] = *c;
	o[3] = *c;
	o[4] = *b;
	o[5] = *d;
}

/**
 * Round up the limits of a sprite, moving also the texture.
 */
static void sprite_align(float* x0, float* x1, float* s0, float* s1)
{
	float slope = (*s1 - *s0) / (*x1 - *x0);
	float a = ceilf(*x0);
	float b = ceilf(*x1);

	*s0 += (a - *x0) * slope;
	*s1 += (b - *x1) * slope;
	*x0 = a;
	*x1 = b;
}

/**
 * Check if a sprite only fills a part of a texture. The games do it in a buffer with the
 * width of a page, and then they write the other parts from the memory.
 */
static inline int is_fill(const struct gs_state* d)
{
	return d->frame.width == 1 && d->frame.psm == PSMCT32 && d->frame_mask == 0xffffffff
		&& d->texture_mode == TEX_NONE && !d->blend && !d->fog && !d->date
		&& d->alpha_test == 1 && d->depth_test == 1 && !d->depth_write;
}

/**
 * Fill directly the memory. If done by the GPU, the pages would have to be read back,
 * because the following writes change only a part of them.
 */
static void memory_fill(const struct gs_state* d, UINT32 color, INT32 x0, INT32 y0, INT32 x1, INT32 y1)
{
	const struct gs_surface* s = &d->frame;
	struct gs_pages pages;
	INT32 x, y;

	gs_clut_tex0 = 0;
	color |= (UINT32)d->fba << 24;
	for (y = y0; y <= y1; ++y)
		for (x = x0; x <= x1; ++x)
			gs_memory[surface_offset(s, x, y)] = color;
	memset(&pages, 0, sizeof(pages));
	gs_pages_add(&pages, s, x0, y0, x1, y1);
	gs_gl_write(&pages, s->psm);
}

void gs_gl_draw(struct gs_state* d, UINT32 type, const struct gs_vertex* v)
{
	static const UINT8 vertices[8] = { 1, 2, 2, 3, 3, 3, 2, 0 };
	struct gl_command* c;
	struct gl_vertex* o;
	int count = vertices[type];
	const struct gs_vertex* last = v + count - 1;
	INT32 x0, y0, x1, y1;
	int i;

	x0 = x1 = v[0].x;
	y0 = y1 = v[0].y;
	for (i = 1; i < count; ++i) {
		x0 = MIN(x0, v[i].x);
		x1 = MAX(x1, v[i].x);
		y0 = MIN(y0, v[i].y);
		y1 = MAX(y1, v[i].y);
	}
	if (type >= 3) {
		if (x0 == x1 || y0 == y1)
			return;
		if (type == 6) {
			/* the last pixel is not drawn */
			x0 = (x0 + 15) >> 4;
			y0 = (y0 + 15) >> 4;
			x1 = (x1 + 15) / 16 - 1;
			y1 = (y1 + 15) / 16 - 1;
		} else {
			/*
			 * A triangle between two lines of the hardware is not visible there, but it's
			 * when the output is enlarged, and without it there is a hole in the surfaces
			 * almost parallel to the view, like a road at the horizon.
			 */
			x0 >>= 4;
			y0 >>= 4;
			x1 = (x1 - 1) >> 4;
			y1 = (y1 - 1) >> 4;
		}
	} else {
		x0 = (x0 >> 4) - 1;
		y0 = (y0 >> 4) - 1;
		x1 = (x1 >> 4) + 1;
		y1 = (y1 >> 4) + 1;
	}
	x0 = MAX(x0, d->scissor_x0);
	y0 = MAX(y0, d->scissor_y0);
	x1 = MIN(x1, d->scissor_x1 - 1);
	y1 = MIN(y1, d->scissor_y1 - 1);
	if (x0 > x1 || y0 > y1)
		return;

	if (type == 6 && is_fill(d)) {
		memory_fill(d, last->color, x0, y0, x1, y1);
		return;
	}

	if (emu.open)
		c = (struct gl_command*)job_write->command.data + job_write->command.count - 1;
	else
		c = draw_open();

	c->x0 = MIN(c->x0, x0);
	c->y0 = MIN(c->y0, y0);
	c->x1 = MAX(c->x1, x1);
	c->y1 = MAX(c->y1, y1);
	c->area += (double)(x1 - x0 + 1) * (y1 - y0 + 1);
	c->sprites &= type == 6;
	for (i = d->gouraud && type != 6 ? 0 : count - 1; i < count; ++i) {
		UINT8 alpha = v[i].color >> 24;
		c->alpha_min = MIN(c->alpha_min, alpha);
		c->alpha_max = MAX(c->alpha_max, alpha);
	}

	if (type >= 3 && type < 6) {
		o = array_add(&job_write->vertex, sizeof(*o), 3);
		c->count += 3;
		for (i = 0; i < 3; ++i)
			vertex_set(d, &o[i], &v[i], last);
		return;
	}

	o = array_add(&job_write->vertex, sizeof(*o), 6);
	c->count += 6;
	if (type == 6) {
		struct gl_vertex p[4];
		vertex_set(d, &p[0], &v[0], last);
		vertex_set(d, &p[3], &v[1], last);
		p[0].z = p[3].z;
		p[0].color = p[3].color = last->color;
		p[0].fog = p[3].fog;
		if (d->texture_mode == TEX_ST) {
			/* there is no perspective */
			p[0].s /= p[3].q;
			p[0].t /= p[3].q;
			p[3].s /= p[3].q;
			p[3].t /= p[3].q;
			p[0].q = p[3].q = 1;
		}
		/*
		 * The strips drawn side by side can have a gap smaller than a pixel, visible only
		 * when the output is enlarged. Use the limits of the pixels really drawn.
		 */
		sprite_align(&p[0].x, &p[3].x, &p[0].s, &p[3].s);
		sprite_align(&p[0].y, &p[3].y, &p[0].t, &p[3].t);
		p[1] = p[2] = p[0];
		p[1].x = p[3].x;
		p[1].s = p[3].s;
		p[2].y = p[3].y;
		p[2].t = p[3].t;
		quad_put(o, &p[0], &p[1], &p[2], &p[3]);
	} else {
		struct gl_vertex p[4];
		float dx = 0, dy = 0;
		vertex_set(d, &p[0], &v[0], last);
		vertex_set(d, &p[2], last, last);
		p[1] = p[0];
		p[3] = p[2];
		if (type == 0) {
			p[0].x -= 0.5f;
			p[1].x -= 0.5f;
			p[2].x += 0.5f;
			p[3].x += 0.5f;
			dy = 0.5f;
		} else if (fabsf(p[2].x - p[0].x) >= fabsf(p[2].y - p[0].y)) {
			dy = 0.5f;
		} else {
			dx = 0.5f;
		}
		for (i = 0; i < 4; ++i) {
			p[i].x += i & 1 ? dx : -dx;
			p[i].y += i & 1 ? dy : -dy;
		}
		quad_put(o, &p[0], &p[1], &p[2], &p[3]);
	}
}

/*
 * Graphic thread.
 */

/**
 * Buffer in the GPU. The depth buffers have also the stencil.
 */
struct gl_target {
	GLuint name;
	struct gs_surface surface;
	int depth;
	int family; /* layout of the pixels */
	int height; /* in pixels of the hardware */
	int gl_width;
	int gl_height;
	unsigned used;
	UINT32 have[PLANE_MAX][GS_PAGE_COUNT]; /* content of the pages */
};

struct gl_framebuffer {
	GLuint name;
	GLuint color;
	GLuint depth;
};

/* key of a program, that is also its index */
#define PROGRAM_TEXTURE 0x0001
#define PROGRAM_BUFFER 0x0002 /* the texture is a buffer */
#define PROGRAM_PERSPECTIVE 0x0004
#define PROGRAM_FUNCTION_SHIFT 3
#define PROGRAM_ALPHA 0x0020 /* the alpha of the texture is used */
#define PROGRAM_FOG 0x0040
#define PROGRAM_TEST_SHIFT 7 /* alpha test */
#define PROGRAM_LOD 0x0400
#define PROGRAM_ALPHA_SHIFT 11 /* alpha of the buffer read, 0 in the buffer, 1 constant, 2 selected by a bit */
#define PROGRAM_MULTIPLY 0x2000 /* the color of the buffer is multiplied for the alpha */
#define PROGRAM_BIT 0x4000 /* the alpha written is a single bit */
#define PROGRAM_FBA 0x8000 /* the alpha written is always at least 128 */
#define PROGRAM_RANGE_SHIFT 16 /* RANGE_* */
#define PROGRAM_MAX 0x50000 /* sparse, only the ones used take memory */

/* bit of the stencil for the pixels to double, always zero outside the draw */
#define STENCIL_DOUBLE 0x80

/* pixels to draw */
enum {
	RANGE_ALL,
	RANGE_LOW, /* only with the alpha up to one */
	RANGE_HIGH, /* only with the alpha over one, subtracting the buffer */
	RANGE_HALF, /* as before, but with half of the result */
	RANGE_DOUBLE /* complete the previous one */
};

struct gl_program {
	GLuint name;
	GLint scale, depth, region, transform, wrap, repeat, lod, ref, factor, fog, texa;
};

struct gl_texture_key {
	UINT32 psm, base, width, levels;
	INT32 x, y, size_x, size_y;
	UINT32 texa;
	UINT32 pad;
	UINT64 memory; /* hash of the content */
	UINT64 clut;
	UINT64 mip; /* hash of the addresses of the other levels */
};

struct gl_texture {
	struct gl_texture_key key;
	struct gl_texture* next;
	GLuint name;
	UINT32 bytes;
	unsigned used;
	UINT8 alpha_min;
	UINT8 alpha_max;
	int page_count;
	struct {
		int number;
		UINT64 hash;
	} page[]; /* content of the pages converted */
};

/**
 * Texture ready to be used by a draw.
 */
struct gl_source {
	GLuint name;
	const struct gl_target* target; /* or 0 */
	int alpha; /* PROGRAM_ALPHA_SHIFT */
	int alpha_min; /* 0-255 for any value */
	int alpha_max;
	int offset_x; /* from the texture to the buffer */
	int offset_y;
	INT32 lo_x, lo_y, size_x, size_y; /* region of the texels */
	int repeat_x, repeat_y;
};

static struct {
	struct osd_gl_api api;
	int started;
	UINT32 memory[GS_MEMORY_SIZE / 4];
	unsigned job;
	const struct gl_job* current;
	float scale_x, scale_y;
	int lines; /* lines of the screen for each line of the buffers */

	/* identifier of the last content of each page, and where it is */
	UINT32 serial;
	UINT32 content[PLANE_MAX][GS_PAGE_COUNT];
	UINT32 have[PLANE_MAX][GS_PAGE_COUNT]; /* content of the memory */
	INT16 owner[PLANE_MAX][GS_PAGE_COUNT]; /* target, or -1 for the memory */
	UINT64 hash[GS_PAGE_COUNT];
	UINT8 hash_valid[GS_PAGE_COUNT];

	struct gl_target target[TARGET_MAX];
	int target_count;
	struct gl_target temporary; /* copy of a buffer read while drawing in it */
	struct gl_target screen;
	GLuint native, native_framebuffer; /* image with the size of the hardware, to read it */
	GLuint staging; /* pixels coming from the memory */
	struct gl_framebuffer framebuffer[256];
	int framebuffer_count;

	struct gl_program program[PROGRAM_MAX];
	GLuint copy_program, depth_program, bits_program;
	GLint copy_source, copy_target, copy_swap;
	GLint depth_source, depth_target, depth_weight, depth_pack;
	GLint bits_source, bits_target, bits_mode;
	GLuint stencil_program;
	GLint stencil_source, stencil_target;
	GLuint vertex_array, vertex_buffer;
	GLuint quad_array, quad_buffer;
	GLuint sampler[2 * 4 * 2 * 2];
	struct gl_texture* texture[TEXTURE_HASH];
	UINT32 texture_bytes, texture_count;

	/* current state of OpenGL */
	GLuint bound_framebuffer;
	GLuint bound_program;
	GLuint bound_texture;
	GLuint bound_sampler;
	int bound_width, bound_height;

	UINT32 pixel[2048 * 2048];

	struct osd_gl_image image;

	/* statistics */
	unsigned draws, passes, decodes, updates, loads, reads, converts, copies, programs, targets, selfs;
} gpu;

static const char* const ATTRIBUTES[] = { "position", "color", "coord", "fog", 0 };

/*
 * The first line of the buffers is at the bottom, like in the textures. The pixels of the
 * hardware are sampled in the integer coordinates, and then they are moved of half a pixel
 * of the output.
 */
static const char VERTEX[] =
	"in vec3 position;\n"
	"in vec4 color;\n"
	"in vec3 coord;\n"
	"in float fog;\n"
	"out vec4 base;\n"
	"out highp vec3 stq;\n"
	"invariant gl_Position;\n"
	"out float haze;\n"
	"uniform vec4 scale;\n"
	"uniform float depth;\n"
	"void main() {\n"
	"	base = color * (255.0 / 128.0);\n"
	"	stq = coord;\n"
	"	haze = fog;\n"
	"	gl_Position = vec4(position.xy * scale.xy + scale.zw, position.z * depth - 1.0, 1.0);\n"
	"}\n";

/*
 * In the shader the alpha is 1 for 128, and the colors are 1 for 255.
 */
static const char FRAGMENT[] =
	"in vec4 base;\n"
	"in highp vec3 stq;\n"
	"in float haze;\n"
	"out vec4 pixel;\n"
	"uniform sampler2D tex;\n"
	"uniform highp vec2 region;\n" /* size in texels */
	"uniform highp vec4 transform;\n" /* from texels to the texture */
	"uniform highp vec4 wrap;\n"
	"uniform highp vec4 repeat_size;\n"
	"uniform highp vec2 lod;\n"
	"uniform float ref;\n"
	"uniform vec2 factor;\n"
	"uniform vec3 fog_color;\n"
	"uniform vec3 texa;\n"
	"void main() {\n"
	"	vec4 c = vec4(base.rgb * (128.0 / 255.0), base.a);\n"
	"#if TEXTURE\n"
	"#if PERSPECTIVE\n"
	"	highp vec2 uv = clamp(stq.xy / stq.z * region, -32767.5, 32767.5);\n"/* GS_TEXEL_MAX */
	"#else\n"
	"	highp vec2 uv = stq.xy;\n"
	"#endif\n"
	"#if BUFFER\n"
	"	uv = mix(clamp(uv, wrap.xy, wrap.zw), wrap.xy - 0.5 + mod(uv - wrap.xy + 0.5, abs(repeat_size.xy)), step(0.0, repeat_size.zw));\n"
	"#endif\n"
	"	uv = uv * transform.xy + transform.zw;\n"
	"#if LOD\n"
	"	vec4 t = textureLod(tex, uv, log2(1.0 / max(abs(stq.z), 1e-30)) * lod.x + lod.y);\n"
	"#else\n"
	"	vec4 t = texture(tex, uv);\n"
	"#endif\n"
	"#if BUFFER && SOURCE_ALPHA == 0\n"
	"#elif BUFFER && SOURCE_ALPHA == 1\n"
	"	t.a = texa.x;\n"
	"	if (texa.z != 0.0 && t.rgb == vec3(0.0)) t.a = 0.0;\n"
	"#elif BUFFER\n"
	"	t.a = t.a > 0.99 ? texa.y : texa.z != 0.0 && t.rgb == vec3(0.0) ? 0.0 : texa.x;\n"
	"#else\n"
	"	t.a *= 255.0 / 128.0;\n"
	"#endif\n"
	"#if FUNCTION == 0\n"
	"	c.rgb = t.rgb * base.rgb;\n"
	"#if ALPHA\n"
	"	c.a = t.a * base.a;\n"
	"#endif\n"
	"#elif FUNCTION == 1\n"
	"	c.rgb = t.rgb;\n"
	"#if ALPHA\n"
	"	c.a = t.a;\n"
	"#endif\n"
	"#else\n"
	"	c.rgb = t.rgb * base.rgb + base.a * (128.0 / 255.0);\n"
	"#if ALPHA && FUNCTION == 2\n"
	"	c.a = t.a + base.a;\n"
	"#elif ALPHA\n"
	"	c.a = t.a;\n"
	"#endif\n"
	"#endif\n"
	"	c = min(c, vec4(1.0, 1.0, 1.0, 255.0 / 128.0));\n"
	"#endif\n"
	"#if TEST != 1\n"
	"	float a = floor(c.a * 128.0 + 0.05);\n"
	"	if (!(a TEST_OP ref)) discard;\n"
	"#endif\n"
	"#if RANGE == 1\n"
	"	if (c.a > 1.004) discard;\n"
	"#elif RANGE != 0\n"
	"	if (c.a <= 1.004) discard;\n"
	"#endif\n"
	"#if FOG\n"
	"	c.rgb = mix(fog_color, c.rgb, haze);\n"
	"#endif\n"
	"#if MULTIPLY\n"
	"	pixel.rgb = vec3(clamp(c.a * factor.x + factor.y, 0.0, 2.0) * 0.5);\n"
	"#else\n"
	"	pixel.rgb = c.rgb * max(c.a * factor.x + factor.y, 0.0);\n"
	"#endif\n"
	"#if RANGE == 2\n"
	"	pixel.a = c.a - 1.0;\n"
	"#elif RANGE == 3\n"
	"	pixel = vec4(pixel.rgb * 0.5, (c.a - 1.0) * 0.5);\n"
	"#elif RANGE == 4\n"
	"	pixel = vec4(1.0);\n"
	"#elif FBA\n"
	"	pixel.a = 1.0;\n"
	"#elif BIT\n"
	"	pixel.a = c.a > 0.999 ? 1.0 : 0.0;\n"
	"#else\n"
	"	pixel.a = c.a;\n"
	"#endif\n"
	"}\n";

/*
 * Programs to move the pixels. The rectangles are in the range 0-1.
 */
static const char QUAD_VERTEX[] =
	"in vec2 position;\n"
	"out highp vec2 uv;\n"
	"uniform vec4 source;\n"
	"uniform vec4 target;\n"
	"void main() {\n"
	"	uv = mix(source.xy, source.zw, position);\n"
	"	gl_Position = vec4(mix(target.xy, target.zw, position) * 2.0 - 1.0, 0.0, 1.0);\n"
	"}\n";

static const char COPY_FRAGMENT[] =
	"in highp vec2 uv;\n"
	"out vec4 pixel;\n"
	"uniform highp sampler2D tex;\n"
	"uniform int swap;\n"
	"void main() {\n"
	"	pixel = texture(tex, uv);\n"
	"	if (swap == 1) pixel.a *= 255.0 / 128.0;\n"/* from the memory */
	"	if (swap == 2) pixel.a = 1.0;\n"
	"}\n";

/*
 * From colors to depth. The colors are the bytes of the value, or a color of 16 bits.
 */
static const char DEPTH_FRAGMENT[] =
	"in highp vec2 uv;\n"
	"uniform highp sampler2D tex;\n"
	"uniform highp vec4 weight;\n"
	"uniform int pack;\n"
	"out vec4 pixel;\n"
	"void main() {\n"
	"	highp vec4 c = texture(tex, uv);\n"
	"	if (pack == 1)\n"
	"		gl_FragDepth = dot(floor(c * vec4(255.0, 255.0, 255.0, 1.0) / vec4(8.0, 8.0, 8.0, 1.0) + 0.001), vec4(1.0, 32.0, 1024.0, 32768.0)) / 65536.0;\n"
	"	else\n"
	"		gl_FragDepth = dot(floor(c * 255.0 + 0.5), weight);\n"
	"	pixel = vec4(0.0);\n"
	"}\n";

/*
 * From depth to the bytes of the value, or to a color of 16 bits.
 */
static const char BITS_FRAGMENT[] =
	"in highp vec2 uv;\n"
	"out highp vec4 pixel;\n"
	"uniform highp sampler2D tex;\n"
	"uniform int mode;\n"
	"void main() {\n"
	"	highp float d = texture(tex, uv).r;\n"
	"	if (mode <= 1) {\n"
	"		highp float v = floor(d * 65536.0 + 0.25);\n"
	"		if (mode == 0) {\n"/* color */
	"			highp vec4 c = mod(floor(v / vec4(1.0, 32.0, 1024.0, 32768.0)), vec4(32.0, 32.0, 32.0, 2.0));\n"
	"			pixel = c * vec4(8.0 / 255.0, 8.0 / 255.0, 8.0 / 255.0, 1.0);\n"
	"		} else {\n"
	"			pixel = vec4(mod(v, 256.0), floor(v / 256.0), 0.0, 0.0) / 255.0;\n"
	"		}\n"
	"	} else {\n"
	"		highp float v = floor(d * 16777215.0 + 0.5);\n"
	"		pixel = vec4(mod(v, 256.0), mod(floor(v / 256.0), 256.0), floor(v / 65536.0), 255.0) / 255.0;\n"
	"		if (mode == 3) pixel = pixel.argb;\n"/* the low byte of 32 bits is lost */
	"	}\n"
	"}\n";

static const char STENCIL_FRAGMENT[] =
	"in highp vec2 uv;\n"
	"out vec4 pixel;\n"
	"uniform sampler2D tex;\n"
	"void main() {\n"
	"	if (texture(tex, uv).a < 0.999) discard;\n"
	"	pixel = vec4(0.0);\n"
	"}\n";

/*
 * Helpers to skip the changes without effect.
 */

static void framebuffer_bind(const struct gl_target* color, const struct gl_target* depth)
{
	const struct osd_gl_api* gl = &gpu.api;
	GLuint color_name = color ? color->name : 0;
	GLuint depth_name = depth ? depth->name : 0;
	struct gl_framebuffer* f;
	int i;

	for (i = 0; i < gpu.framebuffer_count; ++i)
		if (gpu.framebuffer[i].color == color_name && gpu.framebuffer[i].depth == depth_name)
			break;
	f = &gpu.framebuffer[i % 256];
	if (i == gpu.framebuffer_count) {
		if (i < 256)
			++gpu.framebuffer_count;
		if (!f->name)
			gl->GenFramebuffers(1, &f->name);
		f->color = color_name;
		f->depth = depth_name;
		gl->BindFramebuffer(GL_FRAMEBUFFER, f->name);
		gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_name, 0);
		gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_TEXTURE_2D, depth_name, 0);
		gpu.bound_framebuffer = f->name;
	}
	if (gpu.bound_framebuffer != f->name) {
		gpu.bound_framebuffer = f->name;
		gl->BindFramebuffer(GL_FRAMEBUFFER, f->name);
	}
	if (!color)
		color = depth;
	if (gpu.bound_width != color->gl_width || gpu.bound_height != color->gl_height) {
		gpu.bound_width = color->gl_width;
		gpu.bound_height = color->gl_height;
		gl->Viewport(0, 0, color->gl_width, color->gl_height);
	}
}

static void program_bind(GLuint name)
{
	if (gpu.bound_program != name) {
		gpu.bound_program = name;
		gpu.api.UseProgram(name);
	}
}

static void texture_bind(GLuint name)
{
	if (gpu.bound_texture != name) {
		gpu.bound_texture = name;
		gpu.api.BindTexture(GL_TEXTURE_2D, name);
	}
}

/**
 * Bind a sampler, creating it if needed.
 *
 * \param min 0 for the nearest texel, 1 linear, 2 the nearest in a level, 3 linear in a level.
 */
static void sampler_bind(int mag, int min, int repeat_x, int repeat_y)
{
	static const GLint filter[4] = { GL_NEAREST, GL_LINEAR, GL_NEAREST_MIPMAP_NEAREST, GL_LINEAR_MIPMAP_NEAREST };
	const struct osd_gl_api* gl = &gpu.api;
	GLuint* s = &gpu.sampler[mag + min * 2 + repeat_x * 8 + repeat_y * 16];

	if (!*s) {
		gl->GenSamplers(1, s);
		gl->SamplerParameteri(*s, GL_TEXTURE_MAG_FILTER, mag ? GL_LINEAR : GL_NEAREST);
		gl->SamplerParameteri(*s, GL_TEXTURE_MIN_FILTER, filter[min]);
		gl->SamplerParameteri(*s, GL_TEXTURE_WRAP_S, repeat_x ? GL_REPEAT : GL_CLAMP_TO_EDGE);
		gl->SamplerParameteri(*s, GL_TEXTURE_WRAP_T, repeat_y ? GL_REPEAT : GL_CLAMP_TO_EDGE);
	}
	if (gpu.bound_sampler != *s) {
		gpu.bound_sampler = *s;
		gl->BindSampler(0, *s);
	}
}

/**
 * Set the state used to move the pixels.
 */
static void quad_begin(GLuint program)
{
	const struct osd_gl_api* gl = &gpu.api;

	program_bind(program);
	gl->BindVertexArray(gpu.quad_array);
	gl->Disable(GL_BLEND);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_STENCIL_TEST);
	gl->ColorMask(1, 1, 1, 1);
	sampler_bind(0, 0, 0, 0);
}

static void quad_end(void)
{
	const struct osd_gl_api* gl = &gpu.api;

	gl->BindVertexArray(gpu.vertex_array);
	gl->Enable(GL_SCISSOR_TEST);
}

/*
 * Targets.
 */

static int psm_family(UINT32 psm)
{
	switch (psm) {
	case PSMCT32 :
	case PSMCT24 :
	case PSMZ32 :
	case PSMZ24 : return 0;
	case PSMCT16 :
	case PSMZ16 : return 1;
	case PSMCT16S :
	case PSMZ16S : return 2;
	}
	return -1;
}

static int family_page_height(int family)
{
	return family ? 64 : 32;
}

static void texture_setup(GLuint name)
{
	const struct osd_gl_api* gl = &gpu.api;

	texture_bind(name);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

/**
 * Create the texture of a buffer, empty.
 */
static void target_create(struct gl_target* t, int width, int height, int depth)
{
	const struct osd_gl_api* gl = &gpu.api;

	if (!t->name)
		gl->GenTextures(1, &t->name);
	t->depth = depth;
	t->height = height;
	t->gl_width = (int)(width * gpu.scale_x + 0.5f);
	t->gl_height = (int)(height * gpu.scale_y + 0.5f);
	texture_setup(t->name);
	if (depth)
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH24_STENCIL8, t->gl_width, t->gl_height, 0, GL_DEPTH_STENCIL, GL_UNSIGNED_INT_24_8, 0);
	else
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, t->gl_width, t->gl_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
	gl->Disable(GL_SCISSOR_TEST);
	if (depth) {
		framebuffer_bind(0, t);
		gl->DepthMask(1);
		gl->Clear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	} else {
		framebuffer_bind(t, 0);
		gl->ColorMask(1, 1, 1, 1);
		gl->Clear(GL_COLOR_BUFFER_BIT);
	}
	gl->Enable(GL_SCISSOR_TEST);
}

static void target_free(struct gl_target* t)
{
	int i;

	if (gpu.bound_texture == t->name)
		texture_bind(0);
	for (i = 0; i < gpu.framebuffer_count; ++i) {
		if (gpu.framebuffer[i].color == t->name || gpu.framebuffer[i].depth == t->name) {
			/* the entry is used again by another target */
			gpu.framebuffer[i].color = gpu.framebuffer[i].depth = ~0;
		}
	}
	gpu.api.DeleteTextures(1, &t->name);
	t->name = 0;
}

/**
 * Get the buffer at an address. The height is at least the specified one.
 */
static struct gl_target* target_get(const struct gs_surface* s, int depth, int height)
{
	int family = psm_family(s->psm);
	UINT32 page = surface_page(s);
	UINT32 width = MAX(s->width, 1);
	struct gl_target* t = 0;
	int plane;
	int i, p;

	height = (height + 63) & ~63;
	height = height <= 512 ? 512 : height <= 1024 ? 1024 : 2048;
	height = MIN(height, (int)((GS_PAGE_COUNT + width - 1) / width * family_page_height(family)));

	for (i = 0; i < gpu.target_count; ++i) {
		t = &gpu.target[i];
		if (t->name && t->depth == depth && t->family == family && t->surface.width == width && surface_page(&t->surface) == page) {
			t->used = gpu.job;
			t->surface.psm = s->psm;
			t->surface.layout = s->layout;
			if (t->height >= height)
				return t;
			/* bigger, the content is not needed as it's an error of the size */
			break;
		}
	}
	if (i == gpu.target_count) {
		if (i < TARGET_MAX) {
			++gpu.target_count;
		} else {
			/* the oldest one */
			i = 0;
			for (p = 1; p < TARGET_MAX; ++p)
				if (gpu.target[p].used < gpu.target[i].used)
					i = p;
		}
		t = &gpu.target[i];
		if (t->name)
			target_free(t);
	}
	/* what it had is lost */
	for (plane = 0; plane < PLANE_MAX; ++plane) {
		for (p = 0; p < GS_PAGE_COUNT; ++p) {
			if (gpu.owner[plane][p] == i) {
				gpu.owner[plane][p] = -1;
				gpu.have[plane][p] = gpu.content[plane][p];
			}
		}
	}
	memset(t->have, 0, sizeof(t->have));
	t->surface = *s;
	t->surface.width = width;
	t->family = family;
	t->used = gpu.job;
	target_create(t, width * 64, height, depth);
	++gpu.targets;

	return t;
}

/**
 * Coordinates of a rectangle of a target, in pixels of the hardware, in the range 0-1.
 */
static void target_rect(const struct gl_target* t, GLint uniform, float x0, float y0, float x1, float y1)
{
	float sx = gpu.scale_x / t->gl_width;
	float sy = gpu.scale_y / t->gl_height;

	gpu.api.Uniform4f(uniform, x0 * sx, y0 * sy, x1 * sx, y1 * sy);
}

/**
 * Read a pixel of the copy of the memory.
 */
static inline UINT32 memory_get(const struct gs_surface* s, UINT32 offset)
{
	switch (s->psm) {
	case PSMCT16 :
	case PSMCT16S :
	case PSMZ16 :
	case PSMZ16S : return ((const UINT16*)gpu.memory)[offset];
	case PSMT8 : return ((const UINT8*)gpu.memory)[offset];
	case PSMT4 : return (((const UINT8*)gpu.memory)[offset >> 1] >> ((offset & 1) * 4)) & 0xf;
	case PSMT8H : return gpu.memory[offset] >> 24;
	case PSMT4HL : return (gpu.memory[offset] >> 24) & 0xf;
	case PSMT4HH : return gpu.memory[offset] >> 28;
	default : return gpu.memory[offset];
	}
}

static inline UINT32 expand16(UINT32 c)
{
	return ((c & 0x1f) << 3) | ((c & 0x3e0) << 6) | ((c & 0x7c00) << 9) | (c & 0x8000 ? 0x80000000 : 0);
}

/**
 * List of pages of a target to move, joined in rectangles.
 */
struct page_list {
	int count;
	struct {
		UINT8 column, columns, planes;
		UINT16 row, rows;
		INT16 owner;
	} rect[GS_PAGE_COUNT];
};

static struct page_list page_list;

static void page_list_add(int column, int row, int planes, int owner)
{
	struct page_list* l = &page_list;
	int i;

	if (l->count) {
		i = l->count - 1;
		if (l->rect[i].planes == planes && l->rect[i].owner == owner && l->rect[i].row == row && l->rect[i].rows == 1 && l->rect[i].column + l->rect[i].columns == column) {
			++l->rect[i].columns;
			return;
		}
	}
	i = l->count++;
	l->rect[i].column = column;
	l->rect[i].columns = 1;
	l->rect[i].row = row;
	l->rect[i].rows = 1;
	l->rect[i].planes = planes;
	l->rect[i].owner = owner;
}

/**
 * Join the rows with the same columns.
 */
static void page_list_join(void)
{
	struct page_list* l = &page_list;
	int i, j, n = 0;

	for (i = 0; i < l->count; ++i) {
		for (j = n - 1; j >= 0; --j) {
			if (l->rect[j].column == l->rect[i].column && l->rect[j].columns == l->rect[i].columns && l->rect[j].planes == l->rect[i].planes
				&& l->rect[j].owner == l->rect[i].owner && l->rect[j].row + l->rect[j].rows == l->rect[i].row)
				break;
		}
		if (j >= 0)
			++l->rect[j].rows;
		else
			l->rect[n++] = l->rect[i];
	}
	l->count = n;
}

/**
 * Convert the pixels of a target in another one of the same address.
 */
static void quad_convert(const struct gl_target* source, const struct gl_target* target, float x0, float y0, float x1, float y1)
{
	const struct osd_gl_api* gl = &gpu.api;

	texture_bind(source->name);
	if (target->depth) {
		quad_begin(gpu.depth_program);
		gl->Uniform1i(gpu.depth_pack, target->family != 0);
		if (target->surface.psm == PSMZ32)
			gl->Uniform4f(gpu.depth_weight, 0x1p-32f, 0x1p-24f, 0x1p-16f, 0x1p-9f);
		else
			gl->Uniform4f(gpu.depth_weight, 0x1p-24f, 0x1p-16f, 0x1p-8f, 0);
		framebuffer_bind(0, target);
		gl->Enable(GL_DEPTH_TEST);
		gl->DepthFunc(GL_ALWAYS);
		gl->DepthMask(1);
		target_rect(source, gpu.depth_source, x0, y0, x1, y1);
		target_rect(target, gpu.depth_target, x0, y0, x1, y1);
	} else {
		quad_begin(gpu.bits_program);
		gl->Uniform1i(gpu.bits_mode, target->family ? 0 : source->surface.psm == PSMZ32 ? 3 : 2);
		framebuffer_bind(target, 0);
		target_rect(source, gpu.bits_source, x0, y0, x1, y1);
		target_rect(target, gpu.bits_target, x0, y0, x1, y1);
	}
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	quad_end();
}

static void quad_copy(const struct gl_target* source, const struct gl_target* target, float x0, float y0, float x1, float y1, float dx, float dy)
{
	const struct osd_gl_api* gl = &gpu.api;

	texture_bind(source->name);
	quad_begin(gpu.copy_program);
	gl->Uniform1i(gpu.copy_swap, 0);
	framebuffer_bind(target, 0);
	target_rect(source, gpu.copy_source, x0, y0, x1, y1);
	target_rect(target, gpu.copy_target, x0 + dx, y0 + dy, x1 + dx, y1 + dy);
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	quad_end();
}

/**
 * Load a rectangle of pages from the memory.
 */
static void target_load(struct gl_target* t, int column, int row, int columns, int rows, int planes)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct gs_surface* s = &t->surface;
	int page_height = family_page_height(t->family);
	int x0 = column * 64;
	int y0 = row * page_height;
	int width = columns * 64;
	int height = MIN(rows * page_height, t->height - y0);
	UINT32* o = gpu.pixel;
	int x, y;

	for (y = y0; y < y0 + height; ++y) {
		const UINT32* cx = s->layout->x + x0;
		UINT32 line = surface_line(s, y);
		UINT32 position = surface_y(s, y);
		if (t->family) {
			for (x = 0; x < width; ++x) {
				UINT32 c = ((const UINT16*)gpu.memory)[(line + (cx[x] ^ position)) & s->mask];
				*o++ = t->depth ? c : expand16(c);
			}
		} else {
			for (x = 0; x < width; ++x)
				*o++ = gpu.memory[(line + (cx[x] ^ position)) & s->mask];
		}
	}
	texture_bind(gpu.staging);
	gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, gpu.pixel);

	if (t->depth) {
		quad_begin(gpu.depth_program);
		gl->Uniform1i(gpu.depth_pack, 0);
		if (t->family)
			gl->Uniform4f(gpu.depth_weight, 0x1p-16f, 0x1p-8f, 0, 0);
		else if (s->psm == PSMZ32)
			gl->Uniform4f(gpu.depth_weight, 0x1p-32f, 0x1p-24f, 0x1p-16f, 0x1p-8f);
		else
			gl->Uniform4f(gpu.depth_weight, 0x1p-24f, 0x1p-16f, 0x1p-8f, 0);
		framebuffer_bind(0, t);
		gl->Enable(GL_DEPTH_TEST);
		gl->DepthFunc(GL_ALWAYS);
		gl->DepthMask(1);
		gl->Uniform4f(gpu.depth_source, 0, 0, width / 2048.0f, height / 2048.0f);
		target_rect(t, gpu.depth_target, x0, y0, x0 + width, y0 + height);
	} else {
		quad_begin(gpu.copy_program);
		gl->Uniform1i(gpu.copy_swap, 1);
		framebuffer_bind(t, 0);
		gl->ColorMask((planes & PLANE_COLOR) != 0, (planes & PLANE_COLOR) != 0, (planes & PLANE_COLOR) != 0, (planes & PLANE_ALPHA) != 0);
		gl->Uniform4f(gpu.copy_source, 0, 0, width / 2048.0f, height / 2048.0f);
		target_rect(t, gpu.copy_target, x0, y0, x0 + width, y0 + height);
	}
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
	quad_end();
	++gpu.loads;
}

/**
 * Move in the memory the pages that have the last content in the GPU. It's slow.
 */
static void memory_fetch(const struct gs_pages* pages, int planes)
{
	const struct osd_gl_api* gl = &gpu.api;
	int plane, page, i;

	for (i = 0; i < gpu.target_count; ++i) {
		struct gl_target* t = &gpu.target[i];
		const struct gs_surface* s = &t->surface;
		int page_height = family_page_height(t->family);
		int first = GS_PAGE_COUNT, last = -1;
		int row, x, y;

		for (plane = 0; plane < PLANE_MAX; ++plane) {
			if (!(planes & (1 << plane)))
				continue;
			for (page = 0; page < GS_PAGE_COUNT; ++page) {
				if (gpu.owner[plane][page] == i && (pages->bit[page / 64] >> (page % 64)) & 1) {
					row = (page - surface_page(s) + GS_PAGE_COUNT) % GS_PAGE_COUNT / s->width;
					first = MIN(first, row);
					last = MAX(last, row);
				}
			}
		}
		if (last < 0)
			continue;

		/* reduce it to the size of the hardware */
		if (!gpu.native) {
			gl->GenTextures(1, &gpu.native);
			texture_setup(gpu.native);
			gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2048, 1024, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
			gl->GenFramebuffers(1, &gpu.native_framebuffer);
			gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.native_framebuffer);
			gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu.native, 0);
		}
		for (row = first; row <= last; ++row) {
			GLint source, target;
			int y0 = row * page_height;
			int width = s->width * 64;

			if (y0 >= t->height)
				break;
			texture_bind(t->name);
			if (t->depth) {
				quad_begin(gpu.bits_program);
				gl->Uniform1i(gpu.bits_mode, t->family ? 1 : s->psm == PSMZ32 ? 3 : 2);
				source = gpu.bits_source;
				target = gpu.bits_target;
			} else {
				quad_begin(gpu.copy_program);
				gl->Uniform1i(gpu.copy_swap, 0);
				source = gpu.copy_source;
				target = gpu.copy_target;
			}
			gpu.bound_framebuffer = gpu.native_framebuffer;
			gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.native_framebuffer);
			gpu.bound_width = 2048;
			gpu.bound_height = 1024;
			gl->Viewport(0, 0, 2048, 1024);
			target_rect(t, source, 0, y0, width, y0 + page_height);
			gl->Uniform4f(target, 0, 0, width / 2048.0f, page_height / 1024.0f);
			gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
			gl->ReadPixels(0, 0, width, page_height, GL_RGBA, GL_UNSIGNED_BYTE, gpu.pixel);
			quad_end();

			for (x = 0; x < (int)s->width; ++x) {
				int valid = 0;
				int px;
				page = (surface_page(s) + row * s->width + x) % GS_PAGE_COUNT;
				if (!((pages->bit[page / 64] >> (page % 64)) & 1))
					continue;
				for (plane = 0; plane < PLANE_MAX; ++plane) {
					if ((planes & (1 << plane)) && gpu.owner[plane][page] == i) {
						valid |= 1 << plane;
						gpu.owner[plane][page] = -1;
						gpu.have[plane][page] = gpu.content[plane][page];
					}
				}
				if (!valid)
					continue;
				gpu.hash_valid[page] = 0;
				for (y = 0; y < page_height; ++y) {
					const UINT32* p = gpu.pixel + y * width + x * 64;
					UINT32 line = surface_line(s, y0 + y);
					UINT32 position = surface_y(s, y0 + y);
					for (px = 0; px < 64; ++px) {
						UINT32 offset = (line + (s->layout->x[x * 64 + px] ^ position)) & s->mask;
						UINT32 c = p[px];
						if (t->family) {
							if (!t->depth)
								c = ((c >> 3) & 0x1f) | ((c >> 6) & 0x3e0) | ((c >> 9) & 0x7c00) | (c >= 0xfe000000 ? 0x8000 : 0);
							((UINT16*)gpu.memory)[offset] = c;
						} else {
							UINT32 mask = (valid & PLANE_COLOR ? 0xffffff : 0) | (valid & PLANE_ALPHA ? 0xff000000 : 0);
							if (!t->depth)
								c = (c & 0xffffff) | (((c >> 24) + 1) >> 1 << 24);
							gpu.memory[offset] = (gpu.memory[offset] & ~mask) | (c & mask);
						}
					}
				}
			}
			++gpu.reads;
		}
	}
}

/**
 * Ensure that the pages of a rectangle of a target have the last content.
 */
static void target_acquire(struct gl_target* t, int x0, int y0, int x1, int y1, int planes)
{
	int page_height = family_page_height(t->family);
	int base = surface_page(&t->surface);
	int columns = t->surface.width;
	struct gs_pages read;
	int row, column, i, reads = 0;

	x1 = MIN(x1, columns * 64 - 1);
	y1 = MIN(y1, t->height - 1);

	page_list.count = 0;
	for (row = y0 / page_height; row <= y1 / page_height; ++row) {
		for (column = x0 / 64; column <= x1 / 64; ++column) {
			int page = (base + row * columns + column) % GS_PAGE_COUNT;
			int needed = 0;
			int owner = -1;
			int plane;
			for (plane = 0; plane < PLANE_MAX; ++plane) {
				if (!(planes & (1 << plane)) || t->have[plane][page] == gpu.content[plane][page])
					continue;
				needed |= 1 << plane;
				if (gpu.owner[plane][page] >= 0)
					owner = gpu.owner[plane][page];
				t->have[plane][page] = gpu.content[plane][page];
			}
			if (!needed)
				continue;
			if (owner >= 0) {
				const struct gl_target* u = &gpu.target[owner];
				if (u->depth == t->depth || u->family != t->family || u->surface.width != t->surface.width || surface_page(&u->surface) != (UINT32)base || row * page_height >= u->height) {
					if (!reads++)
						memset(&read, 0, sizeof(read));
					read.bit[page / 64] |= 1ULL << (page % 64);
					owner = -1;
				}
			}
			page_list_add(column, row, needed, owner);
		}
	}
	if (!page_list.count)
		return;
	if (reads)
		memory_fetch(&read, planes);
	page_list_join();

	for (i = 0; i < page_list.count; ++i) {
		if (page_list.rect[i].owner >= 0) {
			quad_convert(&gpu.target[page_list.rect[i].owner], t, page_list.rect[i].column * 64, page_list.rect[i].row * page_height,
				(page_list.rect[i].column + page_list.rect[i].columns) * 64, (page_list.rect[i].row + page_list.rect[i].rows) * page_height);
			++gpu.converts;
		} else {
			target_load(t, page_list.rect[i].column, page_list.rect[i].row, page_list.rect[i].columns, page_list.rect[i].rows, page_list.rect[i].planes);
		}
	}
}

/**
 * Register that the pages of a rectangle of a target have a new content.
 */
static void target_written(struct gl_target* t, int x0, int y0, int x1, int y1, int planes)
{
	int page_height = family_page_height(t->family);
	int base = surface_page(&t->surface);
	int columns = t->surface.width;
	int row, column, plane;

	x1 = MIN(x1, columns * 64 - 1);
	y1 = MIN(y1, t->height - 1);
	++gpu.serial;
	for (plane = 0; plane < PLANE_MAX; ++plane) {
		if (!(planes & (1 << plane)))
			continue;
		for (row = y0 / page_height; row <= y1 / page_height; ++row) {
			for (column = x0 / 64; column <= x1 / 64; ++column) {
				int page = (base + row * columns + column) % GS_PAGE_COUNT;
				gpu.content[plane][page] = gpu.serial;
				gpu.owner[plane][page] = t - gpu.target;
				t->have[plane][page] = gpu.serial;
			}
		}
	}
}

/*
 * Textures.
 */

static UINT64 page_hash(int page)
{
	if (!gpu.hash_valid[page]) {
		const UINT64* p = (const UINT64*)gpu.memory + page * (PAGE_SIZE / 8);
		UINT64 a = 0xcbf29ce484222325ULL, b = 0x9e3779b97f4a7c15ULL;
		int i;
		for (i = 0; i < PAGE_SIZE / 8; i += 2) {
			a = (a ^ p[i]) * 0x9e3779b97f4a7c15ULL;
			b = (b ^ p[i + 1]) * 0xc2b2ae3d27d4eb4fULL;
			a ^= a >> 32;
			b ^= b >> 29;
		}
		gpu.hash[page] = a ^ (b << 1);
		gpu.hash_valid[page] = 1;
	}

	return gpu.hash[page];
}

static inline UINT32 texel16(const struct gs_texture* t, UINT32 c)
{
	UINT32 rgb = expand16(c) & 0xffffff;

	if (c & 0x8000)
		return rgb | (t->ta1 << 24);
	if (t->aem && !rgb)
		return 0;
	return rgb | (t->ta0 << 24);
}

/**
 * Convert a region of a texture.
 */
static void texture_decode(const struct gs_texture* t, const UINT32* clut, int level, int x0, int y0, int width, int height, UINT32* o)
{
	const struct gs_surface* s = &t->level[level];
	int x, y;

	for (y = y0; y < y0 + height; ++y, o += width) {
		const UINT32* cx = s->layout->x + x0;
		UINT32 line = surface_line(s, y);
		UINT32 position = surface_y(s, y);
		UINT32 mask = s->mask;

#define OFFSET(x) ((line + (cx[x] ^ position)) & mask)
		switch (s->psm) {
		case PSMT8 :
			for (x = 0; x < width; ++x)
				o[x] = clut[((const UINT8*)gpu.memory)[OFFSET(x)]];
			break;
		case PSMT4 :
			for (x = 0; x < width; ++x) {
				UINT32 offset = OFFSET(x);
				o[x] = clut[(((const UINT8*)gpu.memory)[offset >> 1] >> ((offset & 1) * 4)) & 0xf];
			}
			break;
		case PSMT8H :
		case PSMT4HL :
		case PSMT4HH :
			for (x = 0; x < width; ++x)
				o[x] = clut[memory_get(s, OFFSET(x))];
			break;
		case PSMCT16 :
		case PSMCT16S :
		case PSMZ16 :
		case PSMZ16S :
			for (x = 0; x < width; ++x)
				o[x] = texel16(t, ((const UINT16*)gpu.memory)[OFFSET(x)]);
			break;
		case PSMCT24 :
		case PSMZ24 :
			for (x = 0; x < width; ++x) {
				UINT32 c = gpu.memory[OFFSET(x)] & 0xffffff;
				o[x] = t->aem && !c ? 0 : c | (t->ta0 << 24);
			}
			break;
		default :
			for (x = 0; x < width; ++x)
				o[x] = gpu.memory[OFFSET(x)];
			break;
		}
#undef OFFSET
	}
}

/**
 * Extend the range of the alpha of a texture with other texels.
 */
static void alpha_range(struct gl_texture* e, const UINT32* pixel, int count)
{
	UINT32 min = e->alpha_min, max = e->alpha_max;
	int i;

	for (i = 0; i < count; ++i) {
		UINT32 a = pixel[i] >> 24;
		min = MIN(min, a);
		max = MAX(max, a);
	}
	e->alpha_min = min;
	e->alpha_max = max;
}

/**
 * Release the textures not used from more time.
 */
static void texture_evict(void)
{
	unsigned age;

	for (age = 256; age >= TEXTURE_AGE_MIN && (gpu.texture_bytes > TEXTURE_BYTES_MAX || gpu.texture_count > TEXTURE_COUNT_MAX); age /= 2) {
		int i;
		for (i = 0; i < TEXTURE_HASH; ++i) {
			struct gl_texture** p = &gpu.texture[i];
			while (*p) {
				struct gl_texture* e = *p;
				if (gpu.job - e->used >= age) {
					*p = e->next;
					if (gpu.bound_texture == e->name)
						texture_bind(0);
					gpu.api.DeleteTextures(1, &e->name);
					gpu.texture_bytes -= e->bytes;
					--gpu.texture_count;
					free(e);
				} else {
					p = &e->next;
				}
			}
		}
	}
}

/**
 * Update the pages of a texture that are changed. The games animate a small part of a big
 * texture, used with many palettes, and converting it again for all of them is slow.
 */
static void texture_update(struct gl_texture* e, const struct gs_texture* t, const UINT32* clut)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct gs_surface* s = &t->level[0];
	int page_width = 1 << s->layout->page_width;
	int page_height = 1 << s->layout->page_height;
	INT32 right = e->key.x + e->key.size_x;
	INT32 bottom = e->key.y + e->key.size_y;
	INT32 x, y;
	int i;

	texture_bind(e->name);
	for (y = e->key.y & ~(page_height - 1); y < bottom; y += page_height) {
		for (x = e->key.x & ~(page_width - 1); x < right; x += page_width) {
			int page = surface_offset(s, x, y) >> s->layout->page_size;
			INT32 x0 = MAX(x, e->key.x);
			INT32 y0 = MAX(y, e->key.y);
			INT32 width = MIN(x + page_width, right) - x0;
			INT32 height = MIN(y + page_height, bottom) - y0;

			for (i = 0; i < e->page_count && e->page[i].number != page; ++i)
				;
			if (i == e->page_count || e->page[i].hash == page_hash(page))
				continue;
			texture_decode(t, clut, 0, x0, y0, width, height, gpu.pixel);
			alpha_range(e, gpu.pixel, width * height);
			gl->TexSubImage2D(GL_TEXTURE_2D, 0, x0 - e->key.x, y0 - e->key.y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, gpu.pixel);
		}
	}
	for (i = 0; i < e->page_count; ++i)
		e->page[i].hash = page_hash(e->page[i].number);
	++gpu.updates;
}

/**
 * Count the pages changed after the conversion.
 */
static int page_changes(const struct gl_texture* e)
{
	int i, n = 0;

	for (i = 0; i < e->page_count; ++i)
		n += e->page[i].hash != page_hash(e->page[i].number);

	return n;
}

static struct gl_texture* texture_get(const struct gs_state* d, const struct gl_clut* clut, INT32 x, INT32 y, INT32 width, INT32 height, int levels, const struct gs_pages* pages)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct gs_texture* t = &d->texture;
	struct gl_texture_key key;
	struct gl_texture* e;
	UINT64 hash = 0xcbf29ce484222325ULL;
	struct gl_texture* old = 0;
	UINT32 n;
	int count = 0;
	int level, i;

	memset(&key, 0, sizeof(key));
	key.psm = t->level[0].psm;
	key.base = t->level[0].base;
	key.width = t->level[0].width;
	key.levels = levels;
	key.x = x;
	key.y = y;
	key.size_x = width;
	key.size_y = height;
	for (i = 0; i < GS_PAGE_COUNT / 64; ++i) {
		UINT64 bits = pages->bit[i];
		while (bits) {
			int page = i * 64 + __builtin_ctzll(bits);
			hash = (hash ^ page_hash(page)) * 0x9e3779b97f4a7c15ULL + (hash >> 29);
			++count;
			bits &= bits - 1;
		}
	}
	key.memory = hash;
	if (clut)
		key.clut = clut->hash;
	else if (key.psm != PSMCT32 && key.psm != PSMZ32)
		key.texa = 0x80000000 | t->ta0 | (t->ta1 << 8) | (t->aem << 16);
	for (level = 1; level < levels; ++level)
		key.mip = (key.mip ^ t->level[level].base ^ ((UINT64)t->level[level].width << 32)) * 0x9e3779b97f4a7c15ULL;

	/* the versions of the same texture are together */
	n = ((key.clut >> 7) ^ key.base ^ (key.base >> 10) ^ (key.clut >> 32) ^ key.x ^ (key.y << 3)) % TEXTURE_HASH;
	for (e = gpu.texture[n]; e; e = e->next) {
		UINT64 memory = e->key.memory;
		int same;
		e->key.memory = key.memory;
		same = memcmp(&e->key, &key, sizeof(key)) == 0;
		e->key.memory = memory;
		if (!same)
			continue;
		if (memory == key.memory) {
			e->used = gpu.job;
			return e;
		}
		/* one used in this job can be needed again with the old content */
		if (e->used != gpu.job && (!old || e->used > old->used))
			old = e;
	}
	/* the ones very different are kept, because the old content can be used again */
	if (old && levels == 1 && page_changes(old) * 4 <= old->page_count && !(t->level[0].base & ((1 << t->level[0].layout->page_size) - 1))) {
		texture_update(old, t, clut ? clut->color : 0);
		old->key.memory = key.memory;
		old->used = gpu.job;
		return old;
	}

	e = malloc(sizeof(*e) + count * sizeof(e->page[0]));
	if (!e)
		fatalerror("Out of memory for the GS OpenGL textures\n");
	e->key = key;
	e->next = gpu.texture[n];
	gpu.texture[n] = e;
	e->used = gpu.job;
	e->bytes = 0;
	e->alpha_min = 255;
	e->alpha_max = 0;
	e->page_count = 0;
	for (i = 0; i < GS_PAGE_COUNT / 64; ++i) {
		UINT64 bits = pages->bit[i];
		while (bits) {
			int page = i * 64 + __builtin_ctzll(bits);
			e->page[e->page_count].number = page;
			e->page[e->page_count].hash = page_hash(page);
			++e->page_count;
			bits &= bits - 1;
		}
	}
	gl->GenTextures(1, &e->name);
	texture_bind(e->name);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, key.levels - 1);
	for (level = 0; level < levels; ++level) {
		int w = MAX(width >> level, 1);
		int h = MAX(height >> level, 1);
		texture_decode(t, clut ? clut->color : 0, level, x >> level, y >> level, w, h, gpu.pixel);
		alpha_range(e, gpu.pixel, w * h);
		gl->TexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, gpu.pixel);
		e->bytes += w * h * 4;
	}
	gpu.texture_bytes += e->bytes;
	++gpu.texture_count;
	++gpu.decodes;

	return e;
}

/**
 * Region of the texels of a coordinate.
 */
static void region_get(const struct gs_wrap* w, UINT32 mode, UINT32 size_log, INT32* lo, INT32* size, int* repeat)
{
	*repeat = 0;
	switch (mode) {
	case 0 :
		*repeat = 1;
	/* fallthrough */
	case 1 :
		*lo = 0;
		*size = 1 << size_log;
		break;
	case 2 :
		*lo = MIN(w->low, 2047);
		*size = MAX(MIN(w->high, 2047) - *lo + 1, 1);
		break;
	default :
		*repeat = 1;
		*size = 1;
		while (*size <= w->and_mask)
			*size *= 2;
		*lo = w->or_mask & ~(*size - 1);
		break;
	}
}

/**
 * Parts of a set of pages with the last content in the GPU. Return the target with more
 * pages, or -1.
 */
static int pages_owner(const struct gs_pages* pages, int planes)
{
	int count[TARGET_MAX];
	int best = -1;
	int plane, i;

	memset(count, 0, sizeof(count));
	for (i = 0; i < GS_PAGE_COUNT / 64; ++i) {
		UINT64 bits = pages->bit[i];
		while (bits) {
			int page = i * 64 + __builtin_ctzll(bits);
			for (plane = 0; plane < PLANE_MAX; ++plane) {
				int owner = gpu.owner[plane][page];
				if ((planes & (1 << plane)) && owner >= 0 && gpu.have[plane][page] != gpu.content[plane][page]) {
					++count[owner];
					if (best < 0 || count[owner] > count[best])
						best = owner;
				}
			}
			bits &= bits - 1;
		}
	}

	return best;
}

/**
 * Limit a region to the texels used by a draw.
 *
 * \param align Alignment minus 1.
 */
static void region_limit(const struct gs_state* d, const struct gl_command* c, struct gl_source* o, int align)
{
	const struct gl_vertex* v = (const struct gl_vertex*)gpu.current->vertex.data + c->first;
	float scale_s = d->texture_mode == TEX_ST ? 1 << d->texture.width_log : 1;
	float scale_t = d->texture_mode == TEX_ST ? 1 << d->texture.height_log : 1;
	float s0 = 1e30f, s1 = -1e30f, t0 = 1e30f, t1 = -1e30f;
	INT32 lo, hi;
	UINT32 i;

	for (i = 0; i < c->count; ++i) {
		float s = v[i].s / v[i].q * scale_s;
		float t = v[i].t / v[i].q * scale_t;
		s0 = MIN(s0, s);
		s1 = MAX(s1, s);
		t0 = MIN(t0, t);
		t1 = MAX(t1, t);
	}
	s0 = MAX(MIN(s0, 4096), -4096);
	s1 = MAX(MIN(s1, 4096), -4096);
	t0 = MAX(MIN(t0, 4096), -4096);
	t1 = MAX(MIN(t1, 4096), -4096);

	/* the last pixel is about a texel before the limit */
	lo = MAX((INT32)floorf(s0 - 0.5f) & ~align, o->lo_x);
	hi = MIN((INT32)floorf(s1 - 0.51f) | align, o->lo_x + o->size_x - 1);
	if (lo <= hi && (!o->repeat_x || (s0 >= o->lo_x && s1 <= o->lo_x + o->size_x))) {
		o->lo_x = lo;
		o->size_x = hi - lo + 1;
		o->repeat_x = 0;
	}
	lo = MAX((INT32)floorf(t0 - 0.5f) & ~align, o->lo_y);
	hi = MIN((INT32)floorf(t1 - 0.51f) | align, o->lo_y + o->size_y - 1);
	if (lo <= hi && (!o->repeat_y || (t0 >= o->lo_y && t1 <= o->lo_y + o->size_y))) {
		o->lo_y = lo;
		o->size_y = hi - lo + 1;
		o->repeat_y = 0;
	}
}

/**
 * Get the texture of a draw from a buffer. Return 0 if it isn't possible.
 */
static int source_target(const struct gs_state* d, const struct gl_command* c, int owner, struct gl_source* o)
{
	const struct gs_surface* s = &d->texture.level[0];
	struct gl_target* t = &gpu.target[owner];
	int planes = psm_planes(s->psm);
	int height = family_page_height(t->family);
	int distance;
	int x0, y0, x1, y1;

	if (psm_family(s->psm) != t->family || MAX(s->width, 1) != t->surface.width || (s->base & ((1 << s->layout->page_size) - 1)))
		return 0;
	distance = (int)surface_page(s) - (int)surface_page(&t->surface);
	if (distance < 0)
		distance += GS_PAGE_COUNT;
	o->offset_x = distance % t->surface.width * 64;
	o->offset_y = distance / t->surface.width * height;
	if (o->offset_x + o->lo_x + o->size_x > (int)t->surface.width * 64 && o->offset_x)
		return 0;

	x0 = MIN(o->offset_x + o->lo_x, (int)t->surface.width * 64 - 1);
	y0 = o->offset_y + o->lo_y;
	x1 = o->offset_x + o->lo_x + o->size_x - 1;
	y1 = o->offset_y + o->lo_y + o->size_y - 1;
	if (y0 >= t->height)
		return 0;

	if (t->depth) {
		/* a copy of the depth like if it was a color */
		struct gs_surface color = t->surface;
		struct gl_target* u = target_get(&color, 0, t->height);
		t = u;
	}
	t->used = gpu.job;
	target_acquire(t, x0, y0, x1, y1, planes);

	if (t->surface.base == d->frame.base && t->family == psm_family(d->frame.psm) && t->surface.width == MAX(d->frame.width, 1)) {
		/* a buffer can't be read while it's written */
		struct gl_target* u = &gpu.temporary;
		if (!u->name || u->gl_width != t->gl_width || u->gl_height != t->gl_height) {
			if (u->name)
				target_free(u);
			target_create(u, t->surface.width * 64, t->height, 0);
		}
		quad_copy(t, u, x0, y0, MIN(x1 + 1, (int)t->surface.width * 64), MIN(y1 + 1, t->height), 0, 0);
		++gpu.selfs;
		o->target = u;
	} else {
		o->target = t;
	}
	o->name = o->target->name;
	o->alpha = t->family ? 2 : planes == PLANE_COLOR ? 1 : 0;
	o->alpha_min = 0;
	o->alpha_max = 255;

	return 1;
}

static void source_get(const struct gs_state* d, const struct gl_command* c, struct gl_source* o)
{
	const struct gs_texture* t = &d->texture;
	const struct gs_surface* s = &t->level[0];
	const struct gl_clut* clut = 0;
	const struct gl_texture* e;
	struct gs_pages pages;
	int planes = psm_planes(s->psm);
	int levels = t->mip ? t->level_max + 1 : 1;
	int owner;

	memset(o, 0, sizeof(*o));
	region_get(&t->wrap_u[0], t->wrap_s, t->width_log, &o->lo_x, &o->size_x, &o->repeat_x);
	region_get(&t->wrap_v[0], t->wrap_t, t->height_log, &o->lo_y, &o->size_y, &o->repeat_y);

	owner = pages_owner(&d->texture_pages, planes);
	pages = d->texture_pages;
	if (owner >= 0 && levels == 1) {
		struct gl_source full = *o;
		int align;
		/* aligned, if possible, to not have too many different regions of the same texture */
		for (align = 15; align >= 0; align -= 15) {
			*o = full;
			region_limit(d, c, o, align);
			memset(&pages, 0, sizeof(pages));
			gs_pages_add(&pages, s, o->lo_x, o->lo_y, o->lo_x + o->size_x - 1, o->lo_y + o->size_y - 1);
			owner = pages_owner(&pages, planes);
			if (owner < 0)
				break;
		}
	}
	if (owner >= 0) {
		if (source_target(d, c, owner, o))
			return;
		memory_fetch(&pages, planes);
	}

	if (t->clut)
		clut = (const struct gl_clut*)gpu.current->clut.data + c->clut;
	if (s->psm == PSMCT32 || s->psm == PSMCT24 || s->psm == PSMCT16 || s->psm == PSMCT16S || s->psm >= PSMZ32)
		clut = 0;

	/* the region must be the same also in the other levels */
	while (levels > 1 && ((o->lo_x | o->lo_y) & ((1 << (levels - 1)) - 1)) != 0)
		--levels;
	e = texture_get(d, clut, o->lo_x, o->lo_y, o->size_x, o->size_y, levels, &pages);
	o->name = e->name;
	o->alpha_min = e->alpha_min;
	o->alpha_max = e->alpha_max;
}

/*
 * Drawing.
 */

static struct gl_program* program_get(UINT32 key)
{
	static const char* const operators[8] = { "!=", "==", "<", "<=", "==", ">=", ">", "!=" };
	const struct osd_gl_api* gl = &gpu.api;
	struct gl_program* p = &gpu.program[key];
	char source[sizeof(FRAGMENT) + 1024];
	int test = (key >> PROGRAM_TEST_SHIFT) & 7;

	if (p->name)
		return p;

	snprintf(source, sizeof(source),
		"#define TEXTURE %d\n#define BUFFER %d\n#define PERSPECTIVE %d\n#define FUNCTION %d\n#define ALPHA %d\n#define FOG %d\n"
		"#define TEST %d\n#define TEST_OP %s\n#define LOD %d\n#define SOURCE_ALPHA %d\n#define MULTIPLY %d\n#define BIT %d\n#define FBA %d\n#define RANGE %d\n%s",
		(key & PROGRAM_TEXTURE) != 0, (key & PROGRAM_BUFFER) != 0, (key & PROGRAM_PERSPECTIVE) != 0, (key >> PROGRAM_FUNCTION_SHIFT) & 3, (key & PROGRAM_ALPHA) != 0, (key & PROGRAM_FOG) != 0,
		test, operators[test], (key & PROGRAM_LOD) != 0, (key >> PROGRAM_ALPHA_SHIFT) & 3, (key & PROGRAM_MULTIPLY) != 0, (key & PROGRAM_BIT) != 0, (key & PROGRAM_FBA) != 0, key >> PROGRAM_RANGE_SHIFT, FRAGMENT);
	p->name = osd_gl_program(gl, VERTEX, source, ATTRIBUTES);
	p->scale = gl->GetUniformLocation(p->name, "scale");
	p->depth = gl->GetUniformLocation(p->name, "depth");
	p->region = gl->GetUniformLocation(p->name, "region");
	p->transform = gl->GetUniformLocation(p->name, "transform");
	p->wrap = gl->GetUniformLocation(p->name, "wrap");
	p->repeat = gl->GetUniformLocation(p->name, "repeat_size");
	p->lod = gl->GetUniformLocation(p->name, "lod");
	p->ref = gl->GetUniformLocation(p->name, "ref");
	p->factor = gl->GetUniformLocation(p->name, "factor");
	p->fog = gl->GetUniformLocation(p->name, "fog_color");
	p->texa = gl->GetUniformLocation(p->name, "texa");
	++gpu.programs;

	return p;
}

/**
 * Blending of a draw, (A - B) * C + D.
 */
struct gl_blend {
	int enable;
	int multiply; /* PROGRAM_MULTIPLY */
	float factor_x; /* multiplier of the color, with the alpha and constant */
	float factor_y;
	GLenum source;
	GLenum target;
	GLenum equation;
	float constant;
	int split; /* if the pixels with the alpha over one need the opposite operation */
};

static void blend_get(const struct gs_state* d, struct gl_blend* b)
{
	/* coefficients of the colors, with C and constant */
	int sc = (d->blend_a == 0) - (d->blend_b == 0);
	int s1 = d->blend_d == 0;
	int tc = (d->blend_a == 1) - (d->blend_b == 1);
	int t1 = d->blend_d == 1;
	UINT32 c = d->blend_c;
	float fix = d->blend_fix / 128.0f;
	int source_negative, target_negative;

	memset(b, 0, sizeof(*b));
	b->factor_y = 1;
	b->source = GL_ONE;
	b->target = GL_ZERO;
	b->equation = GL_FUNC_ADD;
	if (!d->blend || (!sc && s1 && !tc && !t1))
		return;

	b->enable = 1;
	if (c == 1 && d->frame_bits == 24) {
		/* the missing alpha is one */
		c = 2;
		fix = 1;
	}
	source_negative = sc < 0 && !s1;
	target_negative = tc < 0 && !t1;
	if (source_negative)
		sc = -sc;
	if (target_negative)
		tc = -tc;

	if (!sc && !s1 && tc > 0) {
		/* only the color of the buffer, that can increase */
		b->multiply = 1;
		b->source = GL_DST_COLOR;
		b->target = GL_SRC_COLOR;
		if (c == 0) {
			b->factor_x = 1;
			b->factor_y = t1;
		} else if (c == 2) {
			b->factor_x = 0;
			b->factor_y = fix + t1;
		} else {
			/* the alpha of the buffer is never over one */
			b->multiply = 0;
			b->source = GL_ZERO;
			b->target = t1 ? GL_ONE : GL_DST_ALPHA;
		}
		return;
	}

	if (c == 1) {
		b->source = sc > 0 ? s1 ? GL_ONE : GL_DST_ALPHA : sc < 0 ? GL_ONE_MINUS_DST_ALPHA : s1 ? GL_ONE : GL_ZERO;
		b->target = tc > 0 ? t1 ? GL_ONE : GL_DST_ALPHA : tc < 0 ? GL_ONE_MINUS_DST_ALPHA : t1 ? GL_ONE : GL_ZERO;
	} else if (c == 2) {
		b->factor_x = 0;
		b->factor_y = MAX(sc * fix + s1, 0);
		b->constant = MIN(fabsf(tc * fix + t1), 1);
		b->target = GL_CONSTANT_ALPHA;
		if (tc < 0 && t1 && fix > 1)
			target_negative = 1;
	} else {
		b->factor_x = sc;
		b->factor_y = s1;
		b->target = tc > 0 ? t1 ? GL_ONE : GL_SRC_ALPHA : tc < 0 ? GL_ONE_MINUS_SRC_ALPHA : t1 ? GL_ONE : GL_ZERO;
		b->split = tc < 0 && t1;
	}
	if (source_negative)
		b->equation = GL_FUNC_REVERSE_SUBTRACT;
	else if (target_negative)
		b->equation = GL_FUNC_SUBTRACT;
}

/**
 * Check the result of an alpha test for all the values of a range. Return -1 if not constant.
 */
static int alpha_result(UINT32 test, int ref, int min, int max)
{
	switch (test) {
	case 0 : return 0;
	case 1 : return 1;
	case 2 : return max < ref ? 1 : min >= ref ? 0 : -1;
	case 3 : return max <= ref ? 1 : min > ref ? 0 : -1;
	case 4 : return min == ref && max == ref ? 1 : min > ref || max < ref ? 0 : -1;
	case 5 : return min >= ref ? 1 : max < ref ? 0 : -1;
	case 6 : return min > ref ? 1 : max <= ref ? 0 : -1;
	default : return min == ref && max == ref ? 0 : min > ref || max < ref ? 1 : -1;
	}
}

static void draw_run(const struct gl_command* c)
{
	/* the opposite tests, for the pixels that fail */
	static const UINT8 inverse[8] = { 1, 0, 5, 6, 7, 2, 3, 4 };
	static const GLenum depth_function[4] = { GL_NEVER, GL_ALWAYS, GL_GEQUAL, GL_GREATER };
	const struct osd_gl_api* gl = &gpu.api;
	const struct gs_state* d = (const struct gs_state*)gpu.current->state.data + c->state;
	const struct gs_texture* t = &d->texture;
	int depth_used = d->depth_test >= 2 || d->depth_write;
	int color_planes, depth_planes;
	int covered;
	struct gl_target* color;
	struct gl_target* depth = 0;
	struct gl_source source;
	struct gl_blend blend;
	int alpha_min = c->alpha_min, alpha_max = c->alpha_max;
	int result;
	int height;
	int pass;
	int mark;
	int range, range_last;
	UINT32 key = 0;

	if (d->depth_test == 0)
		return;

	if (!d->frame_mask)
		color_planes = 0;
	else if (d->frame_bits == 16)
		color_planes = PLANE_ALL;
	else
		color_planes = (d->frame_mask & 0xffffff ? PLANE_COLOR : 0) | (d->frame_mask >> 24 ? PLANE_ALPHA : 0);
	depth_planes = d->depth_bits == 24 ? PLANE_COLOR : PLANE_ALL;
	if (!color_planes && !d->depth_write)
		return;

	/* the texture is prepared before, as it can change the current target */
	if (d->texture_mode != TEX_NONE)
		source_get(d, c, &source);

	height = d->scissor_y1;
	color = target_get(&d->frame, 0, height);
	if (depth_used || d->date)
		depth = target_get(&d->depth, 1, height);

	covered = d->depth_test == 1 && d->alpha_test == 1 && !d->date
		&& (!d->blend || (d->blend_a == d->blend_b && d->blend_d == 0))
		&& c->sprites && c->area >= (double)(c->x1 - c->x0 + 1) * (c->y1 - c->y0 + 1);
	if (!covered || (d->frame_bits == 16 && d->frame_mask != 0xffffffff) || (color_planes & PLANE_COLOR && (d->frame_mask & 0xffffff) != 0xffffff)) {
		int planes = color_planes;
		if (d->date || (d->blend && d->blend_c == 1 && d->frame_bits == 32))
			planes |= PLANE_ALPHA;
		target_acquire(color, c->x0, c->y0, c->x1, c->y1, planes);
	}
	if (depth_used && (!covered || !d->depth_write))
		target_acquire(depth, c->x0, c->y0, c->x1, c->y1, depth_planes);

	/* stencil with the pixels with the highest bit of the alpha */
	if (d->date) {
		framebuffer_bind(0, depth);
		gl->Scissor((int)(c->x0 * gpu.scale_x), (int)(c->y0 * gpu.scale_y), (int)((c->x1 - c->x0 + 1) * gpu.scale_x) + 2, (int)((c->y1 - c->y0 + 1) * gpu.scale_y) + 2);
		texture_bind(color->name);
		quad_begin(gpu.stencil_program);
		gl->Enable(GL_SCISSOR_TEST);
		gl->Clear(GL_STENCIL_BUFFER_BIT);
		gl->Enable(GL_STENCIL_TEST);
		gl->StencilFunc(GL_ALWAYS, 1, 0xff);
		gl->StencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
		target_rect(color, gpu.stencil_source, 0, 0, color->surface.width * 64, color->height);
		target_rect(depth, gpu.stencil_target, 0, 0, color->surface.width * 64, color->height);
		gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		quad_end();
	}

	framebuffer_bind(color, depth);
	{
		int x0 = (int)(d->scissor_x0 * gpu.scale_x + 0.5f);
		int y0 = (int)(d->scissor_y0 * gpu.scale_y + 0.5f);
		int x1 = (int)(d->scissor_x1 * gpu.scale_x + 0.5f);
		int y1 = (int)(d->scissor_y1 * gpu.scale_y + 0.5f);
		gl->Scissor(x0, y0, MAX(x1 - x0, 0), MAX(y1 - y0, 0));
	}

	/* program */
	if (d->fog)
		key |= PROGRAM_FOG;
	if (d->frame_bits == 16)
		key |= PROGRAM_BIT;
	if (d->fba)
		key |= PROGRAM_FBA;
	if (d->texture_mode != TEX_NONE) {
		key |= PROGRAM_TEXTURE | (t->function << PROGRAM_FUNCTION_SHIFT);
		if (d->texture_mode == TEX_ST)
			key |= PROGRAM_PERSPECTIVE;
		if (t->alpha)
			key |= PROGRAM_ALPHA;
		if (source.target)
			key |= PROGRAM_BUFFER | (source.alpha << PROGRAM_ALPHA_SHIFT);
		else if (t->lod_used)
			key |= PROGRAM_LOD;
		if (t->alpha) {
			switch (t->function) {
			case 0 :
				alpha_min = alpha_min * source.alpha_min >> 7;
				alpha_max = MIN(alpha_max * source.alpha_max >> 7, 255);
				break;
			case 2 :
				alpha_min = MIN(alpha_min + source.alpha_min, 255);
				alpha_max = MIN(alpha_max + source.alpha_max, 255);
				break;
			default :
				alpha_min = source.alpha_min;
				alpha_max = source.alpha_max;
				break;
			}
		}
	}
	result = alpha_result(d->alpha_test, d->alpha_ref, alpha_min, alpha_max);
	/*
	 * A transparent color with the bit forced only marks the pixels, usually for the shadows.
	 * The alpha can't be used both as factor and with the bit, but here the color is not needed.
	 */
	mark = d->fba && alpha_max == 0 && d->blend && d->blend_c == 0 && d->blend_d == 1;
	/* the test doesn't see the bit forced when writing */
	if (d->fba)
		alpha_min = alpha_max = 255;

	blend_get(d, &blend);
	if (blend.multiply)
		key |= PROGRAM_MULTIPLY;
	if (mark)
		blend.enable = 0;
	if (blend.enable) {
		/* the alpha is also the factor */
		if (d->blend_c == 0)
			key &= ~(PROGRAM_BIT | PROGRAM_FBA);
		gl->Enable(GL_BLEND);
		gl->BlendFuncSeparate(blend.source, blend.target, GL_ONE, GL_ZERO);
		gl->BlendEquationSeparate(blend.equation, GL_FUNC_ADD);
		if (blend.target == GL_CONSTANT_ALPHA)
			gl->BlendColor(0, 0, 0, blend.constant);
	} else {
		gl->Disable(GL_BLEND);
	}

	if (depth_used) {
		gl->Enable(GL_DEPTH_TEST);
		gl->DepthFunc(depth_function[d->depth_test]);
	} else {
		gl->Disable(GL_DEPTH_TEST);
	}

	if (d->date) {
		gl->Enable(GL_STENCIL_TEST);
		gl->StencilFunc(GL_EQUAL, d->datm, 0xff);
		/* the alpha written is visible by the next primitives */
		if (!(color_planes & PLANE_ALPHA) || (alpha_min < 128 && alpha_max >= 128 && !d->datm))
			gl->StencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
		else
			gl->StencilOp(GL_KEEP, GL_KEEP, alpha_max >= 128 ? d->datm ? GL_KEEP : GL_INCR : d->datm ? GL_ZERO : GL_KEEP);
	} else {
		gl->Disable(GL_STENCIL_TEST);
	}

	if (d->texture_mode != TEX_NONE) {
		texture_bind(source.name);
		if (source.target)
			sampler_bind(t->mag_linear, t->mag_linear, 0, 0);
		else
			sampler_bind(t->mag_linear, t->lod_used ? (t->mip ? 2 : 0) + t->min_linear : t->mag_linear, source.repeat_x, source.repeat_y);
	}

	++gpu.draws;
	for (pass = 0; pass < 2; ++pass) {
		int write_color = color_planes != 0, write_alpha = 1, write_depth = d->depth_write;
		struct gl_program* p;
		int test;

		if (pass == 0) {
			if (result == 0)
				continue;
			test = result < 0 ? d->alpha_test : 1;
			/* without differences the pixels are drawn together */
			if (result < 0 && d->alpha_fail == 1 && !d->depth_write) {
				test = 1;
				result = 1;
			}
		} else {
			if (result == 1 || d->alpha_fail == 0)
				continue;
			test = result < 0 ? inverse[d->alpha_test] : 1;
			switch (d->alpha_fail) {
			case 1 :
				write_depth = 0;
				break;
			case 2 :
				write_color = 0;
				break;
			case 3 :
				write_depth = 0;
				write_alpha = 0;
				break;
			}
			if (!write_color && !write_depth)
				continue;
		}

		range = range_last = 0;
		if (blend.enable && blend.split && alpha_max > 128) {
			range = RANGE_LOW;
			/* the doubling needs the stencil to not repeat it in the primitives overlapped */
			range_last = depth && !d->date ? RANGE_DOUBLE : RANGE_HIGH;
		}
		/*
		 * With an alpha over one the buffer is subtracted, as it can't have a negative
		 * factor. Its alpha is not updated, because the one of the pixel is the factor.
		 */
		for (; range <= range_last; ++range) {
			if (range == RANGE_HIGH && range_last == RANGE_DOUBLE)
				continue;
			p = program_get(key | (test << PROGRAM_TEST_SHIFT) | (range << PROGRAM_RANGE_SHIFT));
			program_bind(p->name);
			gl->Uniform4f(p->scale, 2 * gpu.scale_x / color->gl_width, 2 * gpu.scale_y / color->gl_height, 1.0f / color->gl_width - 1, 1.0f / color->gl_height - 1);
			gl->Uniform1f(p->depth, d->depth_bits == 32 ? 0x1p-31f : d->depth_bits == 24 ? 0x1p-23f : 0x1p-15f);
			gl->Uniform2f(p->factor, blend.factor_x, blend.factor_y);
			if (test != 1)
				gl->Uniform1f(p->ref, d->alpha_ref);
			if (d->fog)
				gl->Uniform3f(p->fog, (d->fog_color & 0xff) / 255.0f, ((d->fog_color >> 8) & 0xff) / 255.0f, ((d->fog_color >> 16) & 0xff) / 255.0f);
			if (d->texture_mode != TEX_NONE) {
				/*
				 * The coordinates on the border of a texel can be rounded down. The value must
				 * be less than 1/512, because fghtjam subtracts it from the coordinates of the
				 * mirrored tiles, to not read the first column of the next one.
				 */
				float epsilon = t->mag_linear ? 0 : 1.0f / 1024;
				if (d->texture_mode == TEX_ST)
					gl->Uniform2f(p->region, 1 << t->width_log, 1 << t->height_log);
				if (source.target) {
					float sx = gpu.scale_x / source.target->gl_width;
					float sy = gpu.scale_y / source.target->gl_height;
					gl->Uniform4f(p->transform, sx, sy,
						(source.offset_x - 0.5f + epsilon) * sx + 0.5f / source.target->gl_width,
						(source.offset_y - 0.5f + epsilon) * sy + 0.5f / source.target->gl_height);
					gl->Uniform4f(p->wrap, source.lo_x + 0.5f, source.lo_y + 0.5f, source.lo_x + source.size_x - 0.5f, source.lo_y + source.size_y - 0.5f);
					gl->Uniform4f(p->repeat, source.size_x, source.size_y, source.repeat_x ? 1 : -1, source.repeat_y ? 1 : -1);
					gl->Uniform3f(p->texa, t->ta0 / 128.0f, t->ta1 / 128.0f, t->aem);
				} else {
					gl->Uniform4f(p->transform, 1.0f / source.size_x, 1.0f / source.size_y, (epsilon - source.lo_x) / source.size_x, (epsilon - source.lo_y) / source.size_y);
					if (t->lod_used) {
						/* the nearest level */
						if (t->lod_fixed)
							gl->Uniform2f(p->lod, 0, t->lod_k / 16.0f);
						else
							gl->Uniform2f(p->lod, 1 << t->lod_l, t->lod_k / 16.0f);
					}
				}
			}

			gl->ColorMask(write_color && !mark && (d->frame_mask & 0xff), write_color && !mark && (d->frame_mask & 0xff00), write_color && !mark && (d->frame_mask & 0xff0000),
				range <= RANGE_LOW && write_color && write_alpha && d->frame_bits != 24 && (d->frame_mask >> 24));
			gl->DepthMask(write_depth);
			switch (range) {
			case RANGE_LOW :
				gl->BlendEquationSeparate(blend.equation, GL_FUNC_ADD);
				gl->BlendFuncSeparate(blend.source, blend.target, GL_ONE, GL_ZERO);
				break;
			case RANGE_HALF :
				gl->Enable(GL_STENCIL_TEST);
				gl->StencilFunc(GL_ALWAYS, STENCIL_DOUBLE, STENCIL_DOUBLE);
				gl->StencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
			/* fallthrough */
			case RANGE_HIGH :
				gl->BlendEquationSeparate(GL_FUNC_SUBTRACT, GL_FUNC_ADD);
				gl->BlendFuncSeparate(GL_ONE, GL_SRC_ALPHA, GL_ONE, GL_ZERO);
				break;
			case RANGE_DOUBLE :
				gl->BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
				gl->BlendFuncSeparate(GL_DST_COLOR, GL_ONE, GL_ONE, GL_ZERO);
				gl->StencilFunc(GL_EQUAL, STENCIL_DOUBLE, STENCIL_DOUBLE);
				gl->StencilOp(GL_KEEP, GL_KEEP, GL_ZERO);
				if (write_depth)
					gl->DepthFunc(GL_EQUAL);
				break;
			}
			gl->DrawArrays(GL_TRIANGLES, c->first, c->count);
			++gpu.passes;
			if (range == RANGE_DOUBLE) {
				gl->DepthFunc(depth_function[d->depth_test]);
				gl->Disable(GL_STENCIL_TEST);
			}
		}
	}

	if (color_planes)
		target_written(color, c->x0, c->y0, c->x1, c->y1, color_planes);
	if (d->depth_write)
		target_written(depth, c->x0, c->y0, c->x1, c->y1, depth_planes);
}

/**
 * Receive a page of the memory.
 */
static void page_run(const struct gl_command* c)
{
	const UINT32* source = (const UINT32*)((const UINT8*)gpu.current->data.data + c->first);
	UINT32* target = gpu.memory + c->state * (PAGE_SIZE / 4);
	int plane, i;

	if (c->planes == PLANE_ALL) {
		memcpy(target, source, PAGE_SIZE);
	} else {
		UINT32 mask = c->planes == PLANE_COLOR ? 0x00ffffff : 0xff000000;
		for (i = 0; i < PAGE_SIZE / 4; ++i)
			target[i] = (target[i] & ~mask) | (source[i] & mask);
	}
	gpu.hash_valid[c->state] = 0;
	++gpu.serial;
	for (plane = 0; plane < PLANE_MAX; ++plane) {
		if (c->planes & (1 << plane)) {
			gpu.content[plane][c->state] = gpu.serial;
			gpu.have[plane][c->state] = gpu.serial;
			gpu.owner[plane][c->state] = -1;
		}
	}
}

/**
 * Copy between two buffers.
 */
static void copy_run(const struct gl_command* c)
{
	const struct gl_copy* k = (const struct gl_copy*)gpu.current->copy.data + c->state;
	const struct gs_surface* a = &k->source;
	const struct gs_surface* b = &k->target;
	struct gs_pages read, written;
	int planes = psm_planes(b->psm);
	int page, x, y, plane;

	memset(&read, 0, sizeof(read));
	memset(&written, 0, sizeof(written));
	gs_pages_add(&read, a, k->sx, k->sy, k->sx + k->width - 1, k->sy + k->height - 1);
	gs_pages_add(&written, b, k->dx, k->dy, k->dx + k->width - 1, k->dy + k->height - 1);
	++gpu.copies;

	/* the common case is a copy of a part of a frame */
	if (!k->direction && a->psm == b->psm && psm_family(a->psm) >= 0
		&& !(a->base & ((1 << a->layout->page_size) - 1)) && !(b->base & ((1 << b->layout->page_size) - 1))) {
		int owner = pages_owner(&read, planes);
		if (owner >= 0 && !gpu.target[owner].depth && gpu.target[owner].family == psm_family(a->psm)
			&& gpu.target[owner].surface.width == MAX(a->width, 1) && surface_page(&gpu.target[owner].surface) == surface_page(a)
			&& k->sy + k->height <= gpu.target[owner].height) {
			struct gl_target* s = &gpu.target[owner];
			struct gl_target* t;
			s->used = gpu.job;
			t = target_get(b, 0, k->dy + k->height);
			if (s != t && s->name) {
				target_acquire(s, k->sx, k->sy, k->sx + k->width - 1, k->sy + k->height - 1, planes);
				target_acquire(t, k->dx, k->dy, k->dx + k->width - 1, k->dy + k->height - 1, planes);
				quad_copy(s, t, k->sx, k->sy, k->sx + k->width, k->sy + k->height, k->dx - k->sx, k->dy - k->sy);
				target_written(t, k->dx, k->dy, k->dx + k->width - 1, k->dy + k->height - 1, planes);
				return;
			}
		}
	}

	memory_fetch(&read, psm_planes(a->psm));
	memory_fetch(&written, PLANE_ALL);
	for (y = 0; y < k->height; ++y) {
		int py = (k->direction & 1) ? k->height - 1 - y : y;
		for (x = 0; x < k->width; ++x) {
			int px = (k->direction & 2) ? k->width - 1 - x : x;
			UINT32 value = memory_get(a, surface_offset(a, k->sx + px, (k->sy + py) & 2047));
			UINT32 offset = surface_offset(b, k->dx + px, (k->dy + py) & 2047);
			switch (b->psm) {
			case PSMCT16 :
			case PSMCT16S :
			case PSMZ16 :
			case PSMZ16S :
				((UINT16*)gpu.memory)[offset] = value;
				break;
			case PSMT8 :
				((UINT8*)gpu.memory)[offset] = value;
				break;
			case PSMT4 :
			{
				int shift = (offset & 1) * 4;
				UINT8* m = (UINT8*)gpu.memory + (offset >> 1);
				*m = (*m & ~(0xf << shift)) | ((value & 0xf) << shift);
				break;
			}
			case PSMT8H :
				gpu.memory[offset] = (gpu.memory[offset] & 0x00ffffff) | (value << 24);
				break;
			case PSMT4HL :
				gpu.memory[offset] = (gpu.memory[offset] & 0xf0ffffff) | ((value & 0xf) << 24);
				break;
			case PSMT4HH :
				gpu.memory[offset] = (gpu.memory[offset] & 0x0fffffff) | (value << 28);
				break;
			case PSMCT24 :
			case PSMZ24 :
				gpu.memory[offset] = (gpu.memory[offset] & 0xff000000) | (value & 0xffffff);
				break;
			default :
				gpu.memory[offset] = value;
				break;
			}
		}
	}
	++gpu.serial;
	for (page = 0; page < GS_PAGE_COUNT; ++page) {
		if (!((written.bit[page / 64] >> (page % 64)) & 1))
			continue;
		gpu.hash_valid[page] = 0;
		for (plane = 0; plane < PLANE_MAX; ++plane) {
			if (planes & (1 << plane)) {
				gpu.content[plane][page] = gpu.serial;
				gpu.have[plane][page] = gpu.serial;
				gpu.owner[plane][page] = -1;
			}
		}
	}
}

/*
 * Display.
 */

static struct gl_target* circuit_target(const struct gs_screen* s, int n, int* height)
{
	const struct gs_circuit* c = &s->circuit[n];
	struct gl_target* t;

	*height = (c->bottom - c->top) / c->zoom_y;
	if (s->frame_mode)
		*height = (*height + 1) / 2;
	t = target_get(&c->surface, 0, MIN(c->y + *height, 2048));
	target_acquire(t, c->x, c->y, c->x + (c->right - c->left) / c->zoom_x - 1, c->y + *height - 1, PLANE_ALL);

	return t;
}

static void display_run(const struct gs_screen* s)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct osd_gl_image* image = &gpu.image;
	struct gl_target* t;
	const struct gs_circuit* c;
	int width = Machine->drv->screen_width;
	int height, n;

	memset(image, 0, sizeof(*image));
	if (!s->enable)
		return;
	image->border = ((s->background & 0xff) << 16) | (s->background & 0xff00) | ((s->background >> 16) & 0xff);

	if (s->enable != 3) {
		n = s->enable - 1;
		c = &s->circuit[n];
		if (n == 1 && s->hide)
			return;
		t = circuit_target(s, n, &height);
		image->texture = t->name;
		image->width = width;
		image->height = s->bottom - s->top;
		image->u0 = c->x * gpu.scale_x / t->gl_width;
		image->v0 = c->y * gpu.scale_y / t->gl_height;
		image->u1 = (c->x + (float)(c->right - c->left) / c->zoom_x) * gpu.scale_x / t->gl_width;
		image->v1 = (c->y + height) * gpu.scale_y / t->gl_height;
		return;
	}

	/* the first circuit is mixed over the second one */
	if (!gpu.screen.name)
		target_create(&gpu.screen, 640, 512 / gpu.lines, 0);
	for (n = 1; n >= 0; --n) {
		float sx = 640.0f / (s->right - s->left);
		float x, y, x1, y1;
		c = &s->circuit[n];
		if (n == 1 && s->hide)
			t = 0;
		else
			t = circuit_target(s, n, &height);
		if (n == 1) {
			framebuffer_bind(&gpu.screen, 0);
			gl->Disable(GL_SCISSOR_TEST);
			gl->ColorMask(1, 1, 1, 1);
			gl->ClearColor((s->background & 0xff) / 255.0f, ((s->background >> 8) & 0xff) / 255.0f, ((s->background >> 16) & 0xff) / 255.0f, 1);
			gl->Clear(GL_COLOR_BUFFER_BIT);
			gl->ClearColor(0, 0, 0, 0);
			gl->Enable(GL_SCISSOR_TEST);
		}
		if (!t)
			continue;
		texture_bind(t->name);
		quad_begin(gpu.copy_program);
		framebuffer_bind(&gpu.screen, 0);
		gl->Uniform1i(gpu.copy_swap, n == 1 || psm_planes(c->surface.psm) == PLANE_COLOR ? 2 : 0);
		if (n == 0) {
			gl->Enable(GL_BLEND);
			gl->BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
			if (s->fixed) {
				gl->BlendColor(0, 0, 0, s->fixed_alpha / 255.0f);
				gl->BlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
			} else {
				gl->BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
			}
		}
		target_rect(t, gpu.copy_source, c->x, c->y, c->x + (float)(c->right - c->left) / c->zoom_x, c->y + height);
		x = (c->left - s->left) * sx;
		x1 = (c->right - s->left) * sx;
		y = c->top - s->top;
		y1 = c->bottom - s->top;
		target_rect(&gpu.screen, gpu.copy_target, x, y / gpu.lines, x1, y1 / gpu.lines);
		gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
		quad_end();
	}
	image->texture = gpu.screen.name;
	image->width = width;
	image->height = MIN(s->bottom - s->top, 512);
	image->u1 = 1;
	image->v1 = image->height / 512.0f;
}

/**
 * Forget all the buffers, using only the content of the memory.
 */
static void target_reset(void)
{
	int plane, i;

	for (i = 0; i < gpu.target_count; ++i)
		if (gpu.target[i].name)
			target_free(&gpu.target[i]);
	if (gpu.temporary.name)
		target_free(&gpu.temporary);
	if (gpu.screen.name)
		target_free(&gpu.screen);
	gpu.target_count = 0;
	++gpu.serial;
	for (plane = 0; plane < PLANE_MAX; ++plane) {
		for (i = 0; i < GS_PAGE_COUNT; ++i) {
			gpu.content[plane][i] = gpu.have[plane][i] = gpu.serial;
			gpu.owner[plane][i] = -1;
		}
	}
}

/**
 * Check if a command of a frame not displayed can be lost.
 */
static int command_is_lost(const struct gl_job* job, const struct gl_command* c)
{
	const struct gs_surface* s;
	UINT32 page;

	if (c->type == COMMAND_PAGE)
		return 0;

	if (c->type == COMMAND_DRAW) {
		const struct gs_state* d = (const struct gs_state*)job->state.data + c->state;
		s = d->frame_mask ? &d->frame : &d->depth;
	} else {
		s = &((const struct gl_copy*)job->copy.data + c->state)->target;
	}
	page = surface_page(s);

	return (job->redrawn.bit[page / 64] >> (page % 64)) & 1;
}

/**
 * Draw a job, and empty it.
 *
 * \param skip The frame is not displayed.
 * \return The number of commands lost.
 */
static UINT32 job_run(struct gl_job* job, int skip)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct gl_command* c = job->command.data;
	float scale_x, scale_y;
	UINT32 lost = 0;
	UINT32 pages = 0;
	UINT32 i;

	if (skip) {
		for (i = 0; i < job->command.count; ++i) {
			lost += command_is_lost(job, &c[i]);
			pages += c[i].type == COMMAND_PAGE;
		}
		/* usually there is nothing to draw */
		if (lost + pages == job->command.count) {
			gpu.current = job;
			for (i = 0; i < job->command.count; ++i)
				if (c[i].type == COMMAND_PAGE)
					page_run(&c[i]);
			job_clear(job);
			return lost;
		}
	}

	/*
	 * In the interlaced modes the games draw only half of the lines of the screen, but here
	 * they are always all drawn.
	 */
	if (job->display)
		gpu.lines = job->screen.frame_mode ? 2 : 1;
	osd_gl_output_scale(&scale_x, &scale_y);
	scale_y *= MAX(gpu.lines, 1);

	++gpu.job;
	gpu.current = job;
	/* the other users of the context change the state */
	gpu.bound_framebuffer = gpu.bound_program = gpu.bound_texture = gpu.bound_sampler = ~0;
	gpu.bound_width = gpu.bound_height = 0;
	gl->ActiveTexture(GL_TEXTURE0);
	gl->Disable(GL_DITHER);
	gl->Disable(GL_CULL_FACE);
	gl->ClearColor(0, 0, 0, 0);
	osd_gl_clear_depth(gl, 0);
	if (scale_x != gpu.scale_x || scale_y != gpu.scale_y) {
		gpu.scale_x = scale_x;
		gpu.scale_y = scale_y;
		target_reset();
	}

	gl->BindVertexArray(gpu.vertex_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	if (job->vertex.count)
		gl->BufferData(GL_ARRAY_BUFFER, job->vertex.count * sizeof(struct gl_vertex), job->vertex.data, GL_STREAM_DRAW);

	gl->Enable(GL_SCISSOR_TEST);
	for (i = 0; i < job->command.count; ++i, ++c) {
		if (skip && command_is_lost(job, c))
			continue;
		switch (c->type) {
		case COMMAND_DRAW :
			draw_run(c);
			break;
		case COMMAND_PAGE :
			page_run(c);
			break;
		case COMMAND_COPY :
			copy_run(c);
			break;
		}
	}
	if (job->display && !skip)
		display_run(&job->screen);
	texture_evict();

	gl->ColorMask(1, 1, 1, 1);
	gl->DepthMask(1);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_STENCIL_TEST);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Disable(GL_BLEND);
	gl->BlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
	gl->BindSampler(0, 0);
	job_clear(job);

	return lost;
}

static void renderer_render(struct osd_gl_image* image)
{
	if (job_ready) {
		job_run(job_read, 0);
		job_ready = 0;
		job_lost = 0;
	}

	*image = gpu.image;
}

/**
 * Complete a frame not displayed. Leaving the job to the next frame displayed would give to
 * it the cost of all of them, and the frameskip would increase for nothing.
 */
static void renderer_skip(void)
{
	if (job_ready) {
		job_lost = job_run(job_read, 1) != 0;
		job_ready = 0;
	}
}

/**
 * Copy in the memory of the emulation the pages drawn.
 */
static void read_run(void* arg)
{
	const struct gs_pages* pages = arg;
	int page;

	if (job_ready) {
		job_run(job_read, 0);
		job_ready = 0;
	}
	job_run(job_write, 0);
	memory_fetch(pages, PLANE_ALL);
	for (page = 0; page < GS_PAGE_COUNT; ++page)
		if ((pages->bit[page / 64] >> (page % 64)) & 1)
			memcpy((UINT8*)gs_memory + page * PAGE_SIZE, (const UINT8*)gpu.memory + page * PAGE_SIZE, PAGE_SIZE);
}

void gs_gl_read(const struct gs_pages* pages)
{
	struct gs_pages read = *pages;
	int i;

	if (!pages_overlap(pages, &emu.drawn))
		return;

	gs_clut_tex0 = 0;
	pages_send(pages, PLANE_ALL);
	if (osd_gl_run(read_run, &read) == 0)
		for (i = 0; i < GS_PAGE_COUNT / 64; ++i)
			emu.drawn.bit[i] &= ~pages->bit[i];
}

/**
 * Create the objects in a new context.
 */
static int renderer_start(const struct osd_gl_api* api)
{
	static const float quad[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	const struct osd_gl_api* gl = &gpu.api;
	UINT32* memory = malloc(GS_MEMORY_SIZE);
	int i;

	for (i = 0; i < TEXTURE_HASH; ++i) {
		while (gpu.texture[i]) {
			struct gl_texture* e = gpu.texture[i];
			gpu.texture[i] = e->next;
			free(e);
		}
	}
	/* only the memory is kept */
	if (memory)
		memcpy(memory, gpu.memory, GS_MEMORY_SIZE);
	memset(&gpu, 0, sizeof(gpu));
	if (memory)
		memcpy(gpu.memory, memory, GS_MEMORY_SIZE);
	free(memory);
	gpu.api = *api;
	gpu.bound_framebuffer = gpu.bound_program = gpu.bound_texture = gpu.bound_sampler = ~0;

	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->BindVertexArray(gpu.vertex_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	for (i = 0; i < 4; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, x));
	gl->VertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, 1, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, color));
	gl->VertexAttribPointer(2, 3, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, s));
	gl->VertexAttribPointer(3, 1, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, fog));

	gl->GenVertexArrays(1, &gpu.quad_array);
	gl->BindVertexArray(gpu.quad_array);
	gl->GenBuffers(1, &gpu.quad_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.quad_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
	gl->EnableVertexAttribArray(0);
	gl->VertexAttribPointer(0, 2, GL_FLOAT, 0, 2 * sizeof(float), 0);

	gl->GenTextures(1, &gpu.staging);
	texture_setup(gpu.staging);
	gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 2048, 2048, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);

	gpu.copy_program = osd_gl_program(gl, QUAD_VERTEX, COPY_FRAGMENT, ATTRIBUTES);
	gpu.depth_program = osd_gl_program(gl, QUAD_VERTEX, DEPTH_FRAGMENT, ATTRIBUTES);
	gpu.bits_program = osd_gl_program(gl, QUAD_VERTEX, BITS_FRAGMENT, ATTRIBUTES);
	gpu.stencil_program = osd_gl_program(gl, QUAD_VERTEX, STENCIL_FRAGMENT, ATTRIBUTES);
	if (!gpu.copy_program || !gpu.depth_program || !gpu.bits_program || !gpu.stencil_program)
		return -1;
	gpu.copy_source = gl->GetUniformLocation(gpu.copy_program, "source");
	gpu.copy_target = gl->GetUniformLocation(gpu.copy_program, "target");
	gpu.copy_swap = gl->GetUniformLocation(gpu.copy_program, "swap");
	gpu.depth_source = gl->GetUniformLocation(gpu.depth_program, "source");
	gpu.depth_target = gl->GetUniformLocation(gpu.depth_program, "target");
	gpu.depth_weight = gl->GetUniformLocation(gpu.depth_program, "weight");
	gpu.depth_pack = gl->GetUniformLocation(gpu.depth_program, "pack");
	gpu.bits_source = gl->GetUniformLocation(gpu.bits_program, "source");
	gpu.bits_target = gl->GetUniformLocation(gpu.bits_program, "target");
	gpu.bits_mode = gl->GetUniformLocation(gpu.bits_program, "mode");
	gpu.stencil_source = gl->GetUniformLocation(gpu.stencil_program, "source");
	gpu.stencil_target = gl->GetUniformLocation(gpu.stencil_program, "target");

	/* also a common variant, to detect the errors at the start */
	return program_get(PROGRAM_TEXTURE | PROGRAM_PERSPECTIVE | PROGRAM_ALPHA | (1 << PROGRAM_TEST_SHIFT))->name ? 0 : -1;
}

static const struct osd_gl_renderer renderer = {
	renderer_start,
	renderer_render,
	gs_display_skip,
	renderer_skip
};

/**
 * Add the first page of the buffers displayed.
 */
static void screen_add(struct gs_pages* pages, const struct gs_screen* screen)
{
	int n;

	for (n = 0; n < 2; ++n) {
		if (screen->enable & (1 << n))
			page_add(pages, surface_page(&screen->circuit[n].surface));
	}
}

/**
 * Add the pages displayed. In the interlaced modes the buffers have half of the lines, and
 * counting all of them the next buffer would be included.
 */
static void screen_pages_add(struct gs_pages* pages, const struct gs_screen* screen)
{
	int n;

	for (n = 0; n < 2; ++n) {
		const struct gs_circuit* c = &screen->circuit[n];
		if (screen->enable & (1 << n)) {
			int height = (c->bottom - c->top) / c->zoom_y;
			if (screen->frame_mode)
				height = (height + 1) / 2;
			gs_pages_add(pages, &c->surface, c->x, c->y, c->x + (c->right - c->left) / c->zoom_x - 1, c->y + height - 1);
		}
	}
}

/**
 * Check if the last frame was drawn where the previous display was. The two images can be
 * also in the same buffer, at different lines.
 */
static int screen_is_drawn(const struct gs_screen* screen)
{
	const struct gl_command* c = job_write->command.data;
	struct gs_pages pages, shown;
	UINT32 i;

	memset(&pages, 0, sizeof(pages));
	memset(&shown, 0, sizeof(shown));
	screen_pages_add(&pages, &emu.screen);
	screen_pages_add(&shown, screen);
	for (i = 0; i < GS_PAGE_COUNT / 64; ++i)
		pages.bit[i] &= ~shown.bit[i];

	for (i = 0; i < job_write->command.count; ++i, ++c) {
		if (c->type == COMMAND_DRAW) {
			const struct gs_state* d = (const struct gs_state*)job_write->state.data + c->state;
			struct gs_pages written;
			memset(&written, 0, sizeof(written));
			if (d->frame_mask)
				gs_pages_add(&written, &d->frame, c->x0, c->y0, c->x1, c->y1);
			if (pages_overlap(&pages, &written))
				return 1;
		}
	}

	return 0;
}

/**
 * Get the buffers that the last frame has drawn from the start.
 *
 * \param shown Buffers displayed. They count as only one, because the games draw them in turn.
 */
static void redrawn_get(struct gs_pages* redrawn, const struct gs_pages* shown)
{
	struct gs_pages previous; /* buffers with the previous image, used by this one */
	int i;

	for (i = 0; i < GS_PAGE_COUNT / 64; ++i) {
		previous.bit[i] = emu.source.bit[i] & shown->bit[i] & ~emu.buffer.bit[i];
		/* over an image written by the CPU, like a movie, the primitives can't be lost alone */
		redrawn->bit[i] = emu.buffer.bit[i] & ~emu.sent.bit[i];
	}
	if (pages_overlap(shown, &previous) || pages_overlap(shown, &emu.sent)) {
		for (i = 0; i < GS_PAGE_COUNT / 64; ++i)
			redrawn->bit[i] &= ~shown->bit[i];
	} else if (pages_overlap(shown, &emu.buffer)) {
		pages_merge(redrawn, shown);
	}
}

/**
 * Give the job to the graphic thread, that is waiting for it.
 */
void gs_gl_display(const struct gs_screen* screen)
{
	struct gs_pages shown, redrawn;
	int n;

	/* the memory shown can be written by the CPU */
	for (n = 0; n < 2; ++n) {
		const struct gs_circuit* c = &screen->circuit[n];
		if (screen->enable & (1 << n)) {
			struct gs_pages pages;
			memset(&pages, 0, sizeof(pages));
			gs_pages_add(&pages, &c->surface, c->x, c->y, c->x + (c->right - c->left) / c->zoom_x - 1, c->y + (c->bottom - c->top) / c->zoom_y - 1);
			pages_send(&pages, PLANE_ALL);
		}
	}
	job_write->display = 1;
	/*
	 * With two buffers, the one displayed was drawn in the previous frame, and if this was
	 * lost the image is old. Displaying one frame every two it would never change, because
	 * the game always draws in the other one. Then show the buffer just drawn, that is the
	 * one of the previous display.
	 */
	job_write->screen = job_lost && screen_is_drawn(screen) ? emu.screen : *screen;

	memset(&shown, 0, sizeof(shown));
	screen_add(&shown, &emu.screen);
	screen_add(&shown, screen);
	redrawn_get(&redrawn, &shown);
	for (n = 0; n < GS_PAGE_COUNT / 64; ++n)
		job_write->redrawn.bit[n] = redrawn.bit[n] & emu.history[0].bit[n] & emu.history[1].bit[n];
	emu.history[1] = emu.history[0];
	emu.history[0] = redrawn;
	memset(&emu.buffer, 0, sizeof(emu.buffer));
	memset(&emu.source, 0, sizeof(emu.source));
	memset(&emu.sent, 0, sizeof(emu.sent));
	emu.screen = *screen;

	/* if the previous one was not drawn, this one continues to grow */
	if (!job_ready) {
		struct gl_job* job = job_write;
		job_write = job_read;
		job_read = job;
		job_clear(job_write);
		job_ready = 1;
	}
}

void gs_gl_start(void)
{
	job_write = &jobs[0];
	job_read = &jobs[1];
	job_ready = 0;
	job_lost = 0;
	memset(&emu, 0, sizeof(emu));
	job_clear(job_write);
	job_clear(job_read);
	gs_gl_reset();
	gs_gl_active = 1;
	osd_gl_renderer_set(&renderer);
}

void gs_gl_stop(void)
{
	int i;

	osd_async_drain();
	osd_game_bitmap_wait();
	osd_gl_renderer_set(0);
	logerror("ps2gsgl: jobs %u, draws %u, passes %u, textures %u, updates %u, loads %u, reads %u, converts %u, copies %u, self %u, targets %u, programs %u\n",
		gpu.job, gpu.draws, gpu.passes, gpu.decodes, gpu.updates, gpu.loads, gpu.reads, gpu.converts, gpu.copies, gpu.selfs, gpu.targets, gpu.programs);
	for (i = 0; i < 2; ++i) {
		free(jobs[i].command.data);
		free(jobs[i].state.data);
		free(jobs[i].clut.data);
		free(jobs[i].vertex.data);
		free(jobs[i].copy.data);
		free(jobs[i].data.data);
	}
	memset(jobs, 0, sizeof(jobs));
	gs_gl_active = 0;
}

