// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Model 3 OpenGL renderer
 *
 * The asynchronous thread converts the polygons of a frame in buffers of
 * vertices and indices, and it decodes the textures changed. The graphic
 * thread uploads and draws them, when the asynchronous one has completed the
 * frame. The two threads never use the same data at the same time, because
 * the emulation starts a new frame only after the graphic thread is idle.
 *
 * Each texture used is a different object, with the mipmaps found in the
 * texture sheets.
 *
 * The image has the resolution of the output, with the tilemaps enlarged.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * Compared to the software renderer, the mipmaps are also mixed.
 */

#include <math.h>
#include "driver.h"
#include "osdgl.h"
#include "vidhrdw/m3video.h"

#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_RGBA4 0x8056
#define GL_RGB5_A1 0x8057

#define TILE 32 /* granularity of the changes in the texture sheets */

#define TEXTURE_MAX 8192
#define TEXTURE_HASH 1024
#define TEXTURE_BYTES_MAX (96 * 1024 * 1024)
#define TEXTURE_AGE_MIN 4 /* frames before evicting a texture */

/* biggest size of the image, relative to the original one */
#define SCALE_MAX 4

/* like the one of the software renderer */
#define LAYERED_BIAS (1.0f + 1.0f / 1024.0f)

/* variants of the fragment program */
#define PROGRAM_TEXTURE 0x01
#define PROGRAM_CONTOUR 0x02 /* discard the transparent texels */
#define PROGRAM_ALPHA 0x04 /* use the alpha of the texels */
#define PROGRAM_TEST 0x08 /* discard the pixels fully transparent */
#define PROGRAM_INVERTED 0x10
#define PROGRAM_MICRO 0x20
#define PROGRAM_FOG 0x40
#define PROGRAM_SPOT 0x80
#define PROGRAM_MAX 0x100

/* the ranges of the integer attributes, the same of the vertex program */
#define COLOR_SCALE (65535.0f / 16.0f)
#define LIGHT_SCALE (65535.0f / 4.0f)
#define FOG_SCALE (65535.0f / 2.0f)

struct gl_vertex {
	float x, y, w;
	float lod; /* log2 of the one of the polygon */
	float u, v;
	UINT16 color[4];
	UINT16 shade[4]; /* light, specular, fog, and if the spotlight is used */
};

/* drawing state, compared as memory */
struct gl_state {
	UINT16 texture, micro; /* index of the textures, 0 for none */
	UINT8 program;
	UINT8 sampler;
	UINT8 view;
	UINT8 blend : 1, micro_lod : 2;
};

struct gl_draw {
	struct gl_state state;
	UINT8 kind; /* M3_KIND */
	UINT8 clear; /* start of a pass */
	float depth; /* range of the pass, see VERTEX */
	float micro[3]; /* scale of the coordinates and of the mipmap of the microtexture */
	unsigned first, count; /* indices */
};

/* format of the textures */
enum {
	FORMAT_5551, FORMAT_4444, FORMAT_8888
};

struct gl_upload {
	UINT16 texture;
	UINT8 width, height; /* log2 */
	UINT8 levels;
	UINT8 format;
	UINT8 remove; /* delete the texture */
	unsigned offset; /* in the texels */
};

struct gl_texture {
	UINT32 key; /* 0 if not used */
	UINT16 next;
	unsigned version; /* of the texture sheets when it was decoded */
	unsigned checked; /* last version compared */
	unsigned used; /* last frame */
	unsigned bytes;
};

#define VECTOR(type, name) \
	type* name; \
	unsigned name ## _count, name ## _max

/* state of the asynchronous thread */
static struct {
	unsigned version; /* incremented at each change of the texture sheets */
	unsigned tile[2][M3_SHEET_HEIGHT / TILE][M3_SHEET_WIDTH / TILE]; /* version of the tiles */
	unsigned frame;
	struct gl_texture texture[TEXTURE_MAX];
	UINT16 hash[TEXTURE_HASH];
	UINT16 unused[TEXTURE_MAX];
	unsigned unused_count;
	unsigned bytes;
	const struct m3_memory* memory;
	/* opaque polygons with the same state, that can be drawn in any order */
	VECTOR(struct gl_state, batch);
	UINT16 batch_hash[4096];
	struct opaque {
		UINT32 batch, vertex, count;
	}* opaque;
	unsigned opaque_max;
} build;

/* passed from the asynchronous thread to the graphic one */
static struct {
	const struct m3_frame* frame;
	VECTOR(struct gl_vertex, vertex);
	VECTOR(UINT32, index);
	VECTOR(struct gl_draw, draw);
	VECTOR(struct gl_upload, upload);
	VECTOR(UINT8, texel);
	int frame_changed;
	int layer_changed;
	int layer_visible[2];
	UINT32 layer[2][M3_WIDTH * M3_HEIGHT];
	int lost; /* the graphic thread has a new context without the textures */
} work;

struct gl_program {
	GLuint name;
	GLint depth, pixel, lod_bias, micro, fog, fog_color, spot, spot_range, spot_color, spot_fog;
	unsigned frame; /* last values set */
	float depth_value;
	int view;
};

/* state of the graphic thread */
static struct {
	struct osd_gl_api api;
	unsigned frame;
	struct gl_program program[PROGRAM_MAX];
	GLuint layer_program;
	GLuint texture[TEXTURE_MAX];
	GLuint sampler[16];
	GLuint layer[2];
	GLuint vertex_array, vertex_buffer, index_buffer;
	GLuint layer_array, layer_buffer;
	GLuint target, framebuffer, depth;
	int width, height; /* size of the target */
	int valid; /* if the target has an image */
	unsigned drawn, draws, uploads; /* statistics */
} gpu;

static void* vector_grow(void* data, unsigned* max, unsigned count, unsigned size)
{
	*max = MAX(count, *max * 2);
	*max = MAX(*max, 1024);
	data = realloc(data, *max * (size_t)size);
	if (!data)
		fatalerror("Out of memory for the Model 3 video\n");
	return data;
}

/* reserve some elements at the end of a vector */
#define VECTOR_RESERVE(v, name, n) \
	do { \
		if ((v).name ## _count + (n) > (v).name ## _max) \
		(v).name = vector_grow((v).name, &(v).name ## _max, (v).name ## _count + (n), sizeof(*(v).name)); \
	} while (0)

/*
 * Textures, in the asynchronous thread
 */

void m3_gl_texture_changed(int page, int x, int y, int width, int height)
{
	int row, column;

	++build.version;
	for (row = y / TILE; row <= (y + height - 1) / TILE; ++row)
		for (column = x / TILE; column <= (x + width - 1) / TILE; ++column)
			build.tile[page][row][column] = build.version;
}

static int area_changed(int page, int x, int y, int width, int height, unsigned version)
{
	int row, column;

	for (row = y / TILE; row <= (y + height - 1) / TILE; ++row)
		for (column = x / TILE; column <= (x + width - 1) / TILE; ++column)
			/* the textures over the end of the sheet wrap */
			if (build.tile[page][row % (M3_SHEET_HEIGHT / TILE)][column % (M3_SHEET_WIDTH / TILE)] > version)
				return 1;
	return 0;
}

static int texture_changed(int page, int x, int y, int width, int height, int levels, unsigned version)
{
	int level;

	if (area_changed(page, x, y, width, height, version))
		return 1;
	for (level = 1; level <= levels; ++level)
		if (area_changed(page, m3_mipmap_x(x, level), m3_mipmap_y(y, level), width >> level, height >> level, version))
			return 1;
	return 0;
}

/**
 * Decode a row of texels, with a separate loop for each format to let the
 * compiler vectorize them, because some games load textures at every frame.
 */
static void texture_decode_row(void* out, const UINT16* in, int plane, int contour, int width)
{
	UINT16* restrict out16 = out;
	UINT32* restrict out32 = out;
	int i;

	switch (plane) {
	case 0 :
		if (contour)
			for (i = 0; i < width; ++i)
				out16[i] = in[i] & 0x8000 ? 0 : (in[i] << 1) | 1;
		else
			for (i = 0; i < width; ++i)
				out16[i] = (in[i] << 1) | (~in[i] >> 15 & 1);
		break;
	case 1 :
		for (i = 0; i < width; ++i)
			out16[i] = (in[i] & 0xf) * 0x1110 | (in[i] >> 4 & 0xf);
		break;
	case 2 :
		for (i = 0; i < width; ++i)
			out16[i] = (in[i] >> 4 & 0xf) * 0x1110 | (in[i] & 0xf);
		break;
	case 3 :
		for (i = 0; i < width; ++i)
			out16[i] = (in[i] >> 8 & 0xf) * 0x1110 | in[i] >> 12;
		break;
	case 4 :
		for (i = 0; i < width; ++i)
			out16[i] = (in[i] >> 12) * 0x1110 | (in[i] >> 8 & 0xf);
		break;
	case 5 :
	case 6 : {
		int shift = plane == 5 ? 0 : 8;
		UINT32 transparent = contour ? 0 : 0xffffff;
		for (i = 0; i < width; ++i) {
			UINT32 t = in[i] >> shift & 0xff;
			out32[i] = t == 0xff ? transparent : t * 0x010101 | 0xff000000;
		}
		break;
	}
	case 7 :
		memcpy(out16, in, width * 2);
		break;
	default : {
		int shift = (plane - 8) * 4;
		for (i = 0; i < width; ++i) {
			UINT32 t = in[i] >> shift & 0xf;
			out16[i] = t == 0xf ? 0 : t * 0x1110 | 0xf;
		}
		break;
	}
	}
}

/**
 * Decode an area of the texture sheets.
 * With the contour the transparent texels are black, because the filter uses
 * the colors multiplied by the alpha.
 */
static void texture_decode(UINT8* out, int plane, int contour, int page, int x, int y, int width, int height)
{
	int bytes = plane == 5 || plane == 6 ? 4 : 2;
	/* the textures over the end of the sheet wrap, their size is never bigger than the sheet */
	int start = x % M3_SHEET_WIDTH;
	int first = MIN(width, M3_SHEET_WIDTH - start);
	int i;

	for (i = 0; i < height; ++i) {
		const UINT16* row = build.memory->sheet[page] + ((y + i) % M3_SHEET_HEIGHT) * M3_SHEET_WIDTH;
		texture_decode_row(out, row + start, plane, contour, first);
		if (first < width)
			texture_decode_row(out + first * bytes, row, plane, contour, width - first);
		out += width * bytes;
	}
}

static void texture_upload(unsigned index, const struct m3_material* m, int page, int x, int y, int width, int height, int levels)
{
	struct gl_upload* upload;
	unsigned bytes = m->plane == 5 || m->plane == 6 ? 4 : 2;
	unsigned size = 0;
	int contour = (m->flags & M3_FLAG_CONTOUR) != 0;
	int level;

	for (level = 0; level <= levels; ++level)
		size += bytes << (width + height - level * 2);
	VECTOR_RESERVE(work, upload, 1);
	/* the alignment of the biggest texel */
	size = (size + 3) & ~3;
	VECTOR_RESERVE(work, texel, size);
	upload = &work.upload[work.upload_count++];
	memset(upload, 0, sizeof(*upload));
	upload->texture = index;
	upload->width = width;
	upload->height = height;
	upload->levels = levels;
	upload->format = m->plane == 0 ? FORMAT_5551 : bytes == 4 ? FORMAT_8888 : FORMAT_4444;
	upload->offset = work.texel_count;

	build.bytes += size - build.texture[index].bytes;
	build.texture[index].bytes = size;

	size = work.texel_count;
	for (level = 0; level <= levels; ++level) {
		texture_decode(work.texel + size, m->plane, contour, page, level ? m3_mipmap_x(x, level) : x, level ? m3_mipmap_y(y, level) : y,
			(1 << width) >> level, (1 << height) >> level);
		size += bytes << (width + height - level * 2);
	}
	work.texel_count = (size + 3) & ~3;
}

/**
 * Get the index of a texture, queuing its upload if it's new or changed.
 */
static unsigned texture_get(const struct m3_material* m, int page, int x, int y, int width, int height, int levels)
{
	UINT32 key = 1 | (m->plane << 1) | (page << 5) | ((x / 32) << 6) | ((y / 32) << 12) | ((width - 5) << 17) | ((height - 5) << 20)
		| ((m->flags & M3_FLAG_CONTOUR ? 1 : 0) << 23) | ((levels == 0) << 24);
	unsigned hash = (key * 0x9e3779b1U) >> 22;
	struct gl_texture* t;
	unsigned index;

	for (index = build.hash[hash]; index; index = build.texture[index].next)
		if (build.texture[index].key == key)
			break;
	t = &build.texture[index];
	if (!index) {
		if (!build.unused_count)
			return 0;
		index = build.unused[--build.unused_count];
		t = &build.texture[index];
		t->key = key;
		t->next = build.hash[hash];
		t->bytes = 0;
		build.hash[hash] = index;
	} else {
		if (t->checked == build.version || !texture_changed(page, x, y, 1 << width, 1 << height, levels, t->version)) {
			t->checked = build.version;
			t->used = build.frame;
			return index;
		}
	}
	texture_upload(index, m, page, x, y, width, height, levels);
	t->version = t->checked = build.version;
	t->used = build.frame;
	return index;
}

/**
 * Forget all the textures.
 */
static void texture_clear(void)
{
	unsigned i;

	memset(build.texture, 0, sizeof(build.texture));
	memset(build.hash, 0, sizeof(build.hash));
	build.unused_count = 0;
	/* the index 0 is not used */
	for (i = TEXTURE_MAX - 1; i > 0; --i)
		build.unused[build.unused_count++] = i;
	build.bytes = 0;
	work.upload_count = work.texel_count = 0;
}

/**
 * Delete the textures not used recently, when they are too many.
 */
static void texture_evict(void)
{
	unsigned age, i;

	for (age = 256; (build.bytes > TEXTURE_BYTES_MAX || build.unused_count < TEXTURE_MAX / 4) && age >= TEXTURE_AGE_MIN; age /= 4)
		for (i = 0; i < TEXTURE_HASH; ++i) {
			UINT16* link = &build.hash[i];
			while (*link) {
				unsigned index = *link;
				struct gl_texture* t = &build.texture[index];
				struct gl_upload* upload;
				if (build.frame - t->used < age) {
					link = &t->next;
					continue;
				}
				*link = t->next;
				t->key = 0;
				build.bytes -= t->bytes;
				build.unused[build.unused_count++] = index;
				VECTOR_RESERVE(work, upload, 1);
				upload = &work.upload[work.upload_count++];
				memset(upload, 0, sizeof(*upload));
				upload->texture = index;
				upload->remove = 1;
			}
		}
}

/*
 * Polygons, in the asynchronous thread
 */

/**
 * Get how a texture repeats in a polygon. The filter must not mix the
 * opposite edges of the textures not declared as smooth, that are usually
 * drawn only one time, and then they don't need to repeat.
 */
static int wrap_get(float* offset, float* scale, float low, float high, int size, int mirror, int smooth)
{
	*offset = 0;
	*scale = 1;
	if (!smooth) {
		int period = (int)floorf((low + 0.01f) / size);
		if (high <= (period + 1) * size + 0.01f) {
			if (mirror && (period & 1)) {
				*offset = (period + 1) * size;
				*scale = -1;
			} else
				*offset = -(period * size);
			return 2;
		}
	}
	return mirror;
}

INLINE UINT16 range_get(float value, float scale)
{
	value *= scale;
	return value <= 0 ? 0 : value >= 65535 ? 65535 : (UINT16)value;
}

/**
 * Add the vertices of a polygon.
 */
static void polygon_vertex(struct gl_state* state, const struct m3_material* m, const struct m3_vertex* v, const struct m3_polygon* p, float bias)
{
	struct gl_vertex* out;
	float offset_u = 0, offset_v = 0, scale_u = 1, scale_v = 1;
	UINT16 color[4];
	UINT16 fog = range_get(m->fog, FOG_SCALE);
	UINT16 lighted = m->flags & M3_FLAG_LIGHTED ? 65535 : 0;
	float lod = log2f(p->lod);
	unsigned count = p->count;
	unsigned i;

	v += p->vertex;

	state->sampler = 0;
	if (m->flags & M3_FLAG_TEXTURE) {
		float min_u = v[0].u, max_u = v[0].u, min_v = v[0].v, max_v = v[0].v;
		int smooth = m->flags & M3_FLAG_MICRO;
		int wrap_u, wrap_v;
		for (i = 1; i < count; ++i) {
			min_u = MIN(min_u, v[i].u);
			max_u = MAX(max_u, v[i].u);
			min_v = MIN(min_v, v[i].v);
			max_v = MAX(max_v, v[i].v);
		}
		wrap_u = wrap_get(&offset_u, &scale_u, min_u, max_u, 1 << m->width, (m->flags & M3_FLAG_MIRROR_U) != 0, smooth | (m->flags & M3_FLAG_SMOOTH_U));
		wrap_v = wrap_get(&offset_v, &scale_v, min_v, max_v, 1 << m->height, (m->flags & M3_FLAG_MIRROR_V) != 0, smooth | (m->flags & M3_FLAG_SMOOTH_V));
		state->sampler = wrap_u | (wrap_v << 2);
		offset_u /= 1 << m->width;
		offset_v /= 1 << m->height;
		scale_u /= 1 << m->width;
		scale_v /= 1 << m->height;
	}
	for (i = 0; i < 3; ++i)
		color[i] = range_get(m->color[i], COLOR_SCALE);
	color[3] = range_get(m->alpha, COLOR_SCALE);

	VECTOR_RESERVE(work, vertex, count);
	out = &work.vertex[work.vertex_count];
	work.vertex_count += count;
	for (i = 0; i < count; ++i, ++out) {
		out->x = v[i].x;
		out->y = v[i].y;
		out->w = v[i].w * bias;
		out->lod = lod;
		out->u = v[i].u * scale_u + offset_u;
		out->v = v[i].v * scale_v + offset_v;
		memcpy(out->color, color, sizeof(color));
		out->shade[0] = range_get(v[i].light, LIGHT_SCALE);
		out->shade[1] = range_get(v[i].specular, LIGHT_SCALE);
		out->shade[2] = fog;
		out->shade[3] = lighted;
	}
}

/**
 * Get the drawing state of a material, without what depends on the polygons.
 */
static void material_state(struct gl_state* state, const struct m3_frame* frame, const struct m3_material* m, int kind)
{
	static const int micro_x[4] = { 0, 0, 128, 128 };
	const struct m3_view* view = &frame->view[m->view];

	memset(state, 0, sizeof(*state));
	state->view = m->view;
	if (view->fog_enabled && m->fog > 0)
		state->program |= PROGRAM_FOG;
	if (view->spot_enabled)
		state->program |= PROGRAM_SPOT;
	state->blend = kind != M3_KIND_OPAQUE && m->alpha < 1;
	if (m->flags & M3_FLAG_TEXTURE) {
		state->texture = texture_get(m, m->page, m->x, m->y, m->width, m->height, m->levels);
		state->program |= PROGRAM_TEXTURE;
		if (m->flags & M3_FLAG_CONTOUR)
			state->program |= PROGRAM_CONTOUR;
		else if (m->flags & M3_FLAG_ALPHA) {
			state->program |= PROGRAM_ALPHA;
			state->blend = 1;
			if (kind == M3_KIND_LAYERED)
				state->program |= PROGRAM_TEST;
		}
		if (m->flags & M3_FLAG_INVERTED)
			state->program |= PROGRAM_INVERTED;
		if (m->flags & M3_FLAG_MICRO) {
			state->micro = texture_get(m, m->page ^ 1, micro_x[m->micro_id & 3], (m->micro_id & 1) * 128 + (m->micro_id & 4) * 64, 7, 7, 0);
			state->micro_lod = m->micro_lod;
			state->program |= PROGRAM_MICRO;
		}
	}
}

static struct gl_draw* draw_add(const struct gl_state* state, int kind, float depth, int* clear)
{
	struct gl_draw* draw;

	VECTOR_RESERVE(work, draw, 1);
	draw = &work.draw[work.draw_count++];
	draw->state = *state;
	draw->kind = kind;
	draw->clear = *clear;
	draw->depth = depth;
	draw->first = work.index_count;
	draw->count = 0;
	if (state->program & PROGRAM_MICRO) {
		static const float repeat[4] = { 2, 4, 16, 256 };
		/* in the shader the coordinates are relative to the size of the texture */
		const UINT32 key = build.texture[state->texture].key;
		float scale = repeat[state->micro_lod] / 128;
		draw->micro[0] = scale * (32 << (key >> 17 & 7));
		draw->micro[1] = scale * (32 << (key >> 20 & 7));
		draw->micro[2] = 0.5f / (1 << state->micro_lod);
	}
	*clear = 0;
	return draw;
}

INLINE void polygon_index(UINT32* out, unsigned vertex, unsigned count)
{
	unsigned i;

	for (i = 2; i < count; ++i, out += 3) {
		out[0] = vertex;
		out[1] = vertex + i - 1;
		out[2] = vertex + i;
	}
}

/**
 * Draw the queued opaque polygons, grouped by state.
 */
static void opaque_flush(unsigned count, float depth, int* clear)
{
	unsigned first, i;
	unsigned total = 0;
	unsigned* position;

	if (!count)
		return;
	/* the first index of each group */
	first = work.draw_count;
	for (i = 0; i < build.batch_count; ++i)
		draw_add(&build.batch[i], M3_KIND_OPAQUE, depth, clear);
	for (i = 0; i < count; ++i)
		work.draw[first + build.opaque[i].batch].count += (build.opaque[i].count - 2) * 3;
	for (i = first; i < work.draw_count; ++i) {
		work.draw[i].first = work.index_count + total;
		total += work.draw[i].count;
		work.draw[i].count = 0;
	}
	VECTOR_RESERVE(work, index, total);
	for (i = 0; i < count; ++i) {
		position = &work.draw[first + build.opaque[i].batch].count;
		polygon_index(&work.index[work.draw[first + build.opaque[i].batch].first + *position], build.opaque[i].vertex, build.opaque[i].count);
		*position += (build.opaque[i].count - 2) * 3;
	}
	work.index_count += total;
	build.batch_count = 0;
	memset(build.batch_hash, 0, sizeof(build.batch_hash));
}

static unsigned opaque_batch(const struct gl_state* state)
{
	UINT64 bits;
	unsigned hash;

	memcpy(&bits, state, sizeof(bits));
	hash = (bits * U64(0x9e3779b97f4a7c15)) >> 52;
	while (build.batch_hash[hash]) {
		if (memcmp(&build.batch[build.batch_hash[hash] - 1], state, sizeof(*state)) == 0)
			return build.batch_hash[hash] - 1;
		hash = (hash + 1) % 4096;
	}
	VECTOR_RESERVE(build, batch, 1);
	build.batch[build.batch_count++] = *state;
	build.batch_hash[hash] = build.batch_count;
	return build.batch_count - 1;
}

/**
 * Get the biggest inverse distance that must be linear in the depth buffer.
 * The vertices next to the camera are excluded if they are too far from the
 * others for the precision.
 */
static float depth_range(const struct m3_frame* frame, unsigned pass)
{
	unsigned count[256] = { 0 };
	unsigned total = 0, sum = 0;
	unsigned l, kind, i, j;
	int low, high;

	for (l = 0; l < frame->list_count; ++l)
		for (kind = 0; kind < M3_KIND_MAX; ++kind) {
			const struct m3_list* list = &frame->list[l];
			for (i = 0; i < list->polygon_count[pass * M3_KIND_MAX + kind]; ++i) {
				const struct m3_polygon* p = &list->polygon[pass * M3_KIND_MAX + kind][i];
				for (j = 0; j < p->count; ++j) {
					UINT32 bits;
					memcpy(&bits, &list->vertex[p->vertex + j].w, sizeof(bits));
					++count[bits >> 23 & 0xff];
				}
				total += p->count;
			}
		}
	for (low = 0; low < 255; ++low) {
		sum += count[low];
		if (sum > total / 50)
			break;
	}
	for (high = 255; high > low; --high)
		if (count[high])
			break;
	high = MIN(high, low + 14);
	return ldexpf(1, MAX(-30, MIN(30, high - 126)));
}

/**
 * Convert the polygons of a pass.
 */
static void pass_build(const struct m3_frame* frame, unsigned pass)
{
	unsigned total = 0;
	unsigned opaque = 0;
	unsigned kind, l, i;
	struct gl_draw* draw;
	struct gl_state state;
	float depth;
	int clear = 1;

	for (l = 0; l < frame->list_count; ++l) {
		opaque += frame->list[l].polygon_count[pass * M3_KIND_MAX];
		for (kind = 0; kind < M3_KIND_MAX; ++kind)
			total += frame->list[l].polygon_count[pass * M3_KIND_MAX + kind];
	}
	if (!total)
		return;
	if (opaque > build.opaque_max)
		build.opaque = vector_grow(build.opaque, &build.opaque_max, opaque, sizeof(*build.opaque));
	depth = depth_range(frame, pass);

	opaque = 0;
	for (l = 0; l < frame->list_count; ++l) {
		const struct m3_list* list = &frame->list[l];
		UINT32 material = ~0;
		for (i = 0; i < list->polygon_count[pass * M3_KIND_MAX]; ++i) {
			const struct m3_polygon* p = &list->polygon[pass * M3_KIND_MAX][i];
			struct opaque* o = &build.opaque[opaque++];
			if (p->material != material) {
				material = p->material;
				material_state(&state, frame, &list->material[material], M3_KIND_OPAQUE);
			}
			o->vertex = work.vertex_count;
			o->count = p->count;
			polygon_vertex(&state, &list->material[material], list->vertex, p, 1);
			o->batch = opaque_batch(&state);
			if (build.batch_count == 2048) {
				opaque_flush(opaque, depth, &clear);
				opaque = 0;
			}
		}
	}
	opaque_flush(opaque, depth, &clear);

	/* the order of the others must be kept */
	draw = 0;
	for (l = 0; l < frame->list_count; ++l) {
		const struct m3_list* list = &frame->list[l];
		UINT32 material = ~0;
		for (i = 0; i < list->polygon_count[pass * M3_KIND_MAX + M3_KIND_LAYERED]; ++i) {
			const struct m3_polygon* p = &list->polygon[pass * M3_KIND_MAX + M3_KIND_LAYERED][i];
			unsigned vertex = work.vertex_count;
			if (p->material != material) {
				material = p->material;
				material_state(&state, frame, &list->material[material], M3_KIND_LAYERED);
			}
			polygon_vertex(&state, &list->material[material], list->vertex, p, LAYERED_BIAS);
			if (!draw || memcmp(&draw->state, &state, sizeof(state)) != 0)
				draw = draw_add(&state, M3_KIND_LAYERED, depth, &clear);
			VECTOR_RESERVE(work, index, (p->count - 2) * 3);
			polygon_index(&work.index[work.index_count], vertex, p->count);
			work.index_count += (p->count - 2) * 3;
			draw->count += (p->count - 2) * 3;
		}
	}
	draw = 0;
	for (i = frame->translucent_first[pass]; i < frame->translucent_first[pass + 1]; ++i) {
		const struct m3_list* list = &frame->list[frame->translucent[i].list];
		const struct m3_polygon* p = &list->polygon[pass * M3_KIND_MAX + M3_KIND_TRANSLUCENT][frame->translucent[i].polygon];
		unsigned vertex = work.vertex_count;
		material_state(&state, frame, &list->material[p->material], M3_KIND_TRANSLUCENT);
		polygon_vertex(&state, &list->material[p->material], list->vertex, p, 1);
		if (!draw || memcmp(&draw->state, &state, sizeof(state)) != 0)
			draw = draw_add(&state, M3_KIND_TRANSLUCENT, depth, &clear);
		VECTOR_RESERVE(work, index, (p->count - 2) * 3);
		polygon_index(&work.index[work.index_count], vertex, p->count);
		work.index_count += (p->count - 2) * 3;
		draw->count += (p->count - 2) * 3;
	}
}

UINT32* m3_gl_layer(int layer)
{
	return work.layer[layer];
}

/**
 * Prepare a frame for the graphic thread.
 */
void m3_gl_prepare(const struct m3_frame* frame, const struct m3_memory* memory, int frame_changed, int layer_changed)
{
	unsigned pass, i;

	if (work.lost) {
		work.lost = 0;
		frame_changed = layer_changed = 1;
		texture_clear();
	}
	if (layer_changed) {
		const UINT32* layer = work.layer[1];
		work.layer_changed = 1;
		for (i = 0; i < M3_WIDTH * M3_HEIGHT; ++i)
			if (layer[i])
				break;
		work.layer_visible[1] = i < M3_WIDTH * M3_HEIGHT;
	}
	if (!frame_changed)
		return;

	++build.frame;
	build.memory = memory;
	work.frame = frame;
	work.frame_changed = 1;
	work.vertex_count = work.index_count = work.draw_count = 0;
	for (pass = 0; pass < M3_PASS_MAX; ++pass)
		pass_build(frame, pass);
	texture_evict();
}

/*
 * Drawing, in the graphic thread
 */

static const char* const ATTRIBUTES[] = { "position", "coord", "color", "shade", 0 };

/*
 * The coordinates are already projected, and w is the inverse of the
 * distance. It's linear on the screen, and so any linear function of it is an
 * exact depth. The values up to the uniform depth are linear, and the bigger
 * ones use the remaining range.
 */
static const char VERTEX[] =
	"in vec4 position;\n"
	"in vec2 coord;\n"
	"in vec4 color;\n"
	"in vec4 shade;\n"
	"out vec3 uv;\n"
	"out vec4 base;\n"
	"out vec4 light;\n"
	"uniform float depth;\n"
	"void main() {\n"
	"	float w = position.z;\n"
	"	float z = w <= depth ? 1.0 - 0.9 * (w / depth) : 0.1 * (depth / w);\n"
	"	uv = vec3(coord, position.w);\n"
	"	base = color * 16.0;\n"
	"	light = shade * vec4(4.0, 4.0, 2.0, 1.0);\n"
	"	gl_Position = vec4(vec3(position.xy * vec2(1.0 / 248.0, 1.0 / 192.0), z * 2.0) - 1.0, 1.0) / w;\n"
	"}\n";

static struct gl_program* program_get(int variant)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct gl_program* program = &gpu.program[variant];
	char source[4096];

	if (program->name)
		return program;

	snprintf(source, sizeof(source),
		"in vec3 uv;\n"
		"in vec4 base;\n"
		"in vec4 light;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"uniform sampler2D micro_tex;\n"
		"uniform float lod_bias;\n"
		"uniform vec3 micro;\n"
		"uniform vec2 fog;\n"
		"uniform vec3 fog_color;\n"
		"uniform vec2 scale;\n"
		"uniform vec4 spot;\n"
		"uniform vec2 spot_range;\n"
		"uniform vec3 spot_color;\n"
		"uniform vec3 spot_fog;\n"
		"void main() {\n"
		"	vec4 t = vec4(1.0);\n"
		"	vec3 l = vec3(light.x);\n"
		"	vec3 c;\n"
		"	float a = base.a;\n"
		"	float lobe = 0.0;\n"
		"%s%s%s%s%s%s"
		"	c = t.rgb * base.rgb * l + vec3(light.y);\n"
		"%s"
		"	pixel = vec4(c, a);\n"
		"}\n",
	        /* the mipmap is selected by the distance and by the direction of the polygon, like in the hardware */
		variant & PROGRAM_TEXTURE ?
		"	float lod = uv.z - 2.0 * log2(gl_FragCoord.w);\n"
		"	t = textureLod(tex, uv.xy, lod - lod_bias);\n": "",
	        /* the colors are multiplied by the alpha */
		variant & PROGRAM_CONTOUR ?
		"	if (t.a < 0.125) discard;\n"
		"	t.rgb /= t.a;\n": "",
		variant & PROGRAM_MICRO ?
		"	t = mix(t, textureLod(micro_tex, uv.xy * micro.xy, 0.0), clamp(-lod * micro.z, 0.0, 0.5));\n": "",
		variant & PROGRAM_INVERTED ? "	t.rgb = vec3(1.0) - t.rgb;\n": "",
		variant & PROGRAM_ALPHA ? variant & PROGRAM_TEST ?
		"	a *= t.a;\n"
		"	if (a < 0.03) discard;\n": "	a *= t.a;\n": "",
		variant & PROGRAM_SPOT ?
		"	{\n"
		"		float z = 1.0 / gl_FragCoord.w;\n"
		"		vec2 e = (gl_FragCoord.xy * scale - spot.xy) * spot.zw;\n"
		"		float beam = 1.0 - dot(e, e);\n"
		"		if (beam > 0.0 && z >= spot_range.x) {\n"
		"			lobe = beam;\n"
		"			if (spot_range.y > 0.0) {\n"
		"				float over = 1.0 + max(z - spot_range.x - spot_range.y, 0.0) / (1.0 + spot_range.y);\n"
		"				l += spot_color * (light.w * beam / (over * over));\n"
		"			}\n"
		"		}\n"
		"	}\n": "",
		variant & PROGRAM_FOG ?
		"	c = mix(c, fog_color + spot_fog * lobe, min(clamp(fog.x + fog.y / gl_FragCoord.w, 0.0, 1.0) * light.z, 1.0));\n": "");
	program->name = osd_gl_program(gl, VERTEX, source, ATTRIBUTES);
	program->depth = gl->GetUniformLocation(program->name, "depth");
	program->pixel = gl->GetUniformLocation(program->name, "scale");
	program->lod_bias = gl->GetUniformLocation(program->name, "lod_bias");
	program->micro = gl->GetUniformLocation(program->name, "micro");
	program->fog = gl->GetUniformLocation(program->name, "fog");
	program->fog_color = gl->GetUniformLocation(program->name, "fog_color");
	program->spot = gl->GetUniformLocation(program->name, "spot");
	program->spot_range = gl->GetUniformLocation(program->name, "spot_range");
	program->spot_color = gl->GetUniformLocation(program->name, "spot_color");
	program->spot_fog = gl->GetUniformLocation(program->name, "spot_fog");
	program->frame = 0;
	gl->UseProgram(program->name);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "tex"), 0);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "micro_tex"), 1);
	return program;
}

static void texture_run(void)
{
	static const struct {
		GLint internal;
		GLenum type;
		unsigned bytes;
	} formats[3] = {
		{ GL_RGB5_A1, GL_UNSIGNED_SHORT_5_5_5_1, 2 },
		{ GL_RGBA4, GL_UNSIGNED_SHORT_4_4_4_4, 2 },
		{ GL_RGBA8, GL_UNSIGNED_BYTE, 4 }
	};
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;

	gl->ActiveTexture(GL_TEXTURE0);
	for (i = 0; i < work.upload_count; ++i) {
		const struct gl_upload* u = &work.upload[i];
		GLuint* name = &gpu.texture[u->texture];
		const UINT8* texel = work.texel + u->offset;
		int level;

		if (u->remove) {
			gl->DeleteTextures(1, name);
			*name = 0;
			continue;
		}
		if (!*name)
			gl->GenTextures(1, name);
		gl->BindTexture(GL_TEXTURE_2D, *name);
		for (level = 0; level <= u->levels; ++level) {
			gl->TexImage2D(GL_TEXTURE_2D, level, formats[u->format].internal, (1 << u->width) >> level, (1 << u->height) >> level, 0,
				GL_RGBA, formats[u->format].type, texel);
			texel += formats[u->format].bytes << (u->width + u->height - level * 2);
		}
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, u->levels);
	}
	gpu.uploads += work.upload_count;
	work.upload_count = work.texel_count = 0;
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
	width = (int)(M3_WIDTH * MAX(1, MIN(scale_x, SCALE_MAX)) + 0.5f);
	height = (int)(M3_HEIGHT * MAX(1, MIN(scale_y, SCALE_MAX)) + 0.5f);
	if (gpu.width == width && gpu.height == height)
		return;
	gpu.width = width;
	gpu.height = height;
	gpu.valid = 0;

	if (!gpu.target) {
		gl->GenTextures(1, &gpu.target);
		gl->GenRenderbuffers(1, &gpu.depth);
		gl->GenFramebuffers(1, &gpu.framebuffer);
	}
	gl->BindTexture(GL_TEXTURE_2D, gpu.target);
	gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gl->BindRenderbuffer(GL_RENDERBUFFER, gpu.depth);
	gl->RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer);
	gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu.target, 0);
	gl->FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gpu.depth);
}

/**
 * Draw one of the images of the tilemaps.
 */
static void layer_draw(int layer)
{
	const struct osd_gl_api* gl = &gpu.api;

	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_STENCIL_TEST);
	gl->Disable(GL_SCISSOR_TEST);
	if (layer) {
		gl->Enable(GL_BLEND);
		gl->BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	} else
		gl->Disable(GL_BLEND);
	gl->UseProgram(gpu.layer_program);
	gl->BindVertexArray(gpu.layer_array);
	gl->BindSampler(0, 0);
	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindTexture(GL_TEXTURE_2D, gpu.layer[layer]);
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

static void program_set(const struct gl_draw* draw)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct gl_program* program = program_get(draw->state.program);

	gl->UseProgram(program->name);
	if (program->frame != gpu.frame) {
		program->frame = gpu.frame;
		program->depth_value = 0;
		program->view = -1;
		/* a bigger image shows more details */
		if (draw->state.program & PROGRAM_TEXTURE)
			gl->Uniform1f(program->lod_bias, log2f(MAX(gpu.width / (float)M3_WIDTH, gpu.height / (float)M3_HEIGHT)));
		if (draw->state.program & PROGRAM_SPOT)
			gl->Uniform2f(program->pixel, M3_WIDTH / (float)gpu.width, M3_HEIGHT / (float)gpu.height);
	}
	if (program->depth_value != draw->depth) {
		program->depth_value = draw->depth;
		gl->Uniform1f(program->depth, draw->depth);
	}
	if (program->view != draw->state.view) {
		const struct m3_view* view = &work.frame->view[draw->state.view];
		program->view = draw->state.view;
		if (draw->state.program & PROGRAM_FOG) {
			gl->Uniform2f(program->fog, view->fog_start, view->fog_density);
			gl->Uniform3f(program->fog_color, view->fog_color[0] / 255, view->fog_color[1] / 255, view->fog_color[2] / 255);
		}
		if (draw->state.program & PROGRAM_SPOT) {
			gl->Uniform4f(program->spot, view->spot_x, view->spot_y, view->spot_kx, view->spot_ky);
			gl->Uniform2f(program->spot_range, view->spot_start, view->spot_extent);
			gl->Uniform3f(program->spot_color, view->spot_color[0], view->spot_color[1], view->spot_color[2]);
			if (draw->state.program & PROGRAM_FOG)
				gl->Uniform3f(program->spot_fog, view->spot_fog_color[0] / 255, view->spot_fog_color[1] / 255, view->spot_fog_color[2] / 255);
		}
	}
	if (draw->state.program & PROGRAM_MICRO)
		gl->Uniform3f(program->micro, draw->micro[0], draw->micro[1], draw->micro[2]);
}

static void draw_run(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	const float scale_x = gpu.width / (float)M3_WIDTH;
	const float scale_y = gpu.height / (float)M3_HEIGHT;
	struct gl_state last;
	int kind = -1;
	int started = 0;
	unsigned i;

	if (!work.draw_count)
		return;
	gl->BindVertexArray(gpu.vertex_array);
	gl->BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
	gl->StencilFunc(GL_EQUAL, 0, 255);
	gl->StencilOp(GL_KEEP, GL_KEEP, GL_INCR);
	gl->DepthFunc(GL_LEQUAL);
	gl->Disable(GL_STENCIL_TEST);
	memset(&last, 0, sizeof(last));
	for (i = 0; i < work.draw_count; ++i) {
		const struct gl_draw* draw = &work.draw[i];
		const struct gl_state* state = &draw->state;

		if (draw->clear) {
			gl->Disable(GL_SCISSOR_TEST);
			gl->DepthMask(1);
			gl->Clear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
			gl->Enable(GL_SCISSOR_TEST);
			gl->Enable(GL_DEPTH_TEST);
			started = 0;
		}
		/* without the texture after a change of the context */
		if ((state->texture && !gpu.texture[state->texture]) || (state->micro && !gpu.texture[state->micro]))
			continue;

		if (!started || kind != draw->kind || last.blend != state->blend) {
			kind = draw->kind;
			if (kind == M3_KIND_LAYERED)
				gl->Enable(GL_STENCIL_TEST);
			else
				gl->Disable(GL_STENCIL_TEST);
			if (state->blend)
				gl->Enable(GL_BLEND);
			else
				gl->Disable(GL_BLEND);
			gl->DepthMask(!state->blend);
		}
		if (!started || last.view != state->view) {
			const struct m3_view* view = &work.frame->view[state->view];
			int x0 = (int)(view->min_x * scale_x + 0.5f);
			int y0 = (int)(view->min_y * scale_y + 0.5f);
			int x1 = (int)((view->max_x + 1) * scale_x + 0.5f);
			int y1 = (int)((view->max_y + 1) * scale_y + 0.5f);
			gl->Scissor(x0, y0, MAX(x1 - x0, 0), MAX(y1 - y0, 0));
		}
		if (!started || last.micro != state->micro) {
			gl->ActiveTexture(GL_TEXTURE0 + 1);
			gl->BindTexture(GL_TEXTURE_2D, gpu.texture[state->micro]);
			gl->ActiveTexture(GL_TEXTURE0);
		}
		if (!started || last.texture != state->texture)
			gl->BindTexture(GL_TEXTURE_2D, gpu.texture[state->texture]);
		if (!started || last.sampler != state->sampler)
			gl->BindSampler(0, gpu.sampler[state->sampler]);
		program_set(draw);
		gl->DrawElements(GL_TRIANGLES, draw->count, GL_UNSIGNED_INT, (const void*)(size_t)(draw->first * sizeof(UINT32)));
		last = *state;
		started = 1;
	}
	gpu.draws += work.draw_count;
	gl->DepthMask(1);
}

static void renderer_render(struct osd_gl_image* image)
{
	static const GLenum attachments[] = { GL_COLOR_ATTACHMENT0, GL_DEPTH_STENCIL_ATTACHMENT };
	const struct osd_gl_api* gl = &gpu.api;
	int i;

	target_create();
	if (work.frame_changed || work.layer_changed || !gpu.valid) {
		++gpu.frame;
		texture_run();
		if (work.layer_changed) {
			for (i = 0; i < 2; ++i) {
				if (i && !work.layer_visible[i])
					continue;
				gl->BindTexture(GL_TEXTURE_2D, gpu.layer[i]);
				gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, M3_WIDTH, M3_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, work.layer[i]);
			}
		}
		if (work.frame_changed && work.draw_count) {
			gl->BindVertexArray(gpu.vertex_array);
			gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
			gl->BufferData(GL_ARRAY_BUFFER, work.vertex_count * sizeof(work.vertex[0]), work.vertex, GL_STREAM_DRAW);
			gl->BufferData(GL_ELEMENT_ARRAY_BUFFER, work.index_count * sizeof(work.index[0]), work.index, GL_STREAM_DRAW);
		}

		gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer);
		gl->Viewport(0, 0, gpu.width, gpu.height);
		gl->Disable(GL_DITHER);
		gl->Disable(GL_CULL_FACE);
		/* the previous image is not needed */
		if (gl->InvalidateFramebuffer)
			gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 2, attachments);
		osd_gl_clear_depth(gl, 1);
		layer_draw(0);
		draw_run();
		if (work.layer_visible[1])
			layer_draw(1);
		if (gl->InvalidateFramebuffer)
			gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 1, attachments + 1);
		gl->Disable(GL_DEPTH_TEST);
		gl->Disable(GL_STENCIL_TEST);
		gl->Disable(GL_SCISSOR_TEST);
		gl->Disable(GL_BLEND);
		gl->BindSampler(0, 0);
		work.frame_changed = work.layer_changed = 0;
		gpu.valid = 1;
		++gpu.drawn;
	}

	memset(image, 0, sizeof(*image));
	image->texture = gpu.target;
	image->width = M3_WIDTH;
	image->height = M3_HEIGHT;
	image->u1 = image->v1 = 1;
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
	static const char layer_fragment[] =
		"in vec2 uv;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"void main() {\n"
		"	pixel = texture(tex, uv).bgra;\n"
		"}\n";
	static const float quad[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	static const GLint wrap[4] = { GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE, GL_CLAMP_TO_EDGE };
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;

	memset(&gpu, 0, sizeof(gpu));
	gpu.api = *api;
	/* the asynchronous thread sends all again with the next frame */
	work.lost = 1;
	work.frame_changed = work.layer_changed = 1;

	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->BindVertexArray(gpu.vertex_array);
	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->GenBuffers(1, &gpu.index_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.index_buffer);
	for (i = 0; i < 4; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, x));
	gl->VertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, u));
	gl->VertexAttribPointer(2, 4, GL_UNSIGNED_SHORT, 1, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, color));
	gl->VertexAttribPointer(3, 4, GL_UNSIGNED_SHORT, 1, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, shade));

	gl->GenVertexArrays(1, &gpu.layer_array);
	gl->BindVertexArray(gpu.layer_array);
	gl->GenBuffers(1, &gpu.layer_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.layer_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
	gl->EnableVertexAttribArray(0);
	gl->VertexAttribPointer(0, 2, GL_FLOAT, 0, 2 * sizeof(float), 0);

	gl->GenTextures(2, gpu.layer);
	for (i = 0; i < 2; ++i) {
		gl->BindTexture(GL_TEXTURE_2D, gpu.layer[i]);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}

	gl->GenSamplers(16, gpu.sampler);
	for (i = 0; i < 16; ++i) {
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR);
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_WRAP_S, wrap[i & 3]);
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_WRAP_T, wrap[i >> 2]);
	}
	/* always the same for the microtextures */
	gl->BindSampler(1, gpu.sampler[0]);

	gpu.layer_program = osd_gl_program(gl, layer_vertex, layer_fragment, ATTRIBUTES);
	/* also a common variant, to detect the errors at the start */
	return gpu.layer_program && program_get(PROGRAM_TEXTURE | PROGRAM_FOG)->name ? 0 : -1;
}

static const struct osd_gl_renderer renderer = {
	renderer_start,
	renderer_render
};

void m3_gl_start(void)
{
	texture_clear();
	osd_gl_renderer_set(&renderer);
}

void m3_gl_stop(void)
{
	osd_async_drain();
	osd_game_bitmap_wait();
	osd_gl_renderer_set(0);
	logerror("m3gl: image %dx%d, frames %u, draws %u, uploads %u\n", gpu.width, gpu.height, gpu.drawn, gpu.draws, gpu.uploads);
}

