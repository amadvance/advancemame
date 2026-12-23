// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Model 3 software renderer.
 *
 * The screen is drawn in bands of rows, each one by a different thread. The
 * polygons are drawn in this order: opaque, layered, and translucent from the
 * farthest one. The color buffer is multiplied by its alpha, and what is not
 * covered shows the tilemaps.
 *
 * The rows are drawn in segments of 16 pixels, with the perspective, the fog,
 * the light and the mipmap computed at their ends.
 *
 * The textures are decoded in copies of the texture sheets, one for each
 * format, divided in tiles of 32x32 texels. Each tile is contiguous in memory,
 * for the cache of the processor, and it's decoded when it's used.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME. It replaces model3_render.cpp, with these
 * differences:
 *
 * - The mipmaps, the fog, the spotlight, the microtextures, the layered and the
 *   high priority polygons are emulated.
 * - The translucent polygons are mixed with what is behind them, and sorted,
 *   when the hardware draws only half of the pixels and mixes them later.
 * - With options.render_accurate the textures are filtered, otherwise the
 *   nearest texel is used. The microtextures are used only when it's set.
 */

#include <math.h>
#include <float.h>
#include "driver.h"
#include "vidhrdw/m3video.h"
#include "vidhrdw/m3simd.h"

#define SEGMENT 16

#define TILE_SHIFT 5
#define TILE_SIZE (1 << TILE_SHIFT)
#define TILE_ROWS (M3_SHEET_HEIGHT / TILE_SIZE)

#define PLANE_MAX 12

/* the layered polygons win against the ones that they are over, but not against the other layered ones */
#define LAYERED_BIAS (1.0f + 1.0f / 1024.0f)

/* variants of the row functions */
#define ROW_TEXTURE 0x01
#define ROW_FILTER 0x02
#define ROW_CONTOUR 0x04
#define ROW_BLEND 0x08
#define ROW_SHADE 0x10 /* the light or the fog change in the row */
#define ROW_SPECIAL 0x20 /* inverted colors, or microtexture */
#define ROW_MAX 0x40

/* each variant of the rows must be a different function, without tests for the pixels */
#define ALWAYS_INLINE inline __attribute__((always_inline))

/* value that changes linearly in the screen */
struct plane {
	float value; /* in the first vertex */
	float dx, dy;
};

struct setup {
	const struct m3_material* material;
	const struct m3_view* view;
	UINT32* color;
	float* depth;
	unsigned stride;
	int min_x, min_y, max_x, max_y;
	int row; /* ROW_ */
	int affine; /* the distance is considered constant */
	int layered;
	float bias, bias_write;
	float lod; /* mipmap of the polygon for the unitary distance */
	const UINT32* texel;
	UINT32 texel_or; /* to ignore the alpha of the texels */
	const UINT32* micro_texel;
	float micro_u, micro_v;
	m3_vecf base; /* color and alpha */
	/* triangle */
	float x, y;
	struct plane w, u, v, light, specular;
	float distance; /* if affine */
};

static struct {
	const struct m3_memory* memory;
	int accurate;
	UINT32* plane[PLANE_MAX]; /* two pages, allocated when used */
	UINT64 valid[PLANE_MAX][2][TILE_ROWS]; /* decoded tiles, one bit for each column */
	unsigned generation; /* incremented with the change of the textures */
	UINT32 seen[4096]; /* textures already checked, with the generation */
	unsigned seen_generation[4096];
	float inverse[SEGMENT + 1];
} raster;

/*
 * Texture cache
 */

INLINE UINT32 color_gray(UINT32 alpha, UINT32 gray)
{
	return (alpha << 24) | (gray * 0x010101);
}

/**
 * Decode a texel in a 32 bit color.
 * The planes up to 7 are the formats of the hardware, the others are the
 * formats from 1 to 4 with a contour, that are 4 bit images.
 */
UINT32 m3_texel_decode(int plane, UINT16 texel)
{
	UINT32 r, g, b, t;

	switch (plane) {
	case 0 :
		r = (texel >> 10) & 0x1f;
		g = (texel >> 5) & 0x1f;
		b = texel & 0x1f;
		return (texel & 0x8000 ? 0 : 0xff000000)
			| (((r << 3) | (r >> 2)) << 16) | (((g << 3) | (g >> 2)) << 8) | ((b << 3) | (b >> 2));
	case 1 : return color_gray(((texel >> 4) & 0xf) * 17, (texel & 0xf) * 17);
	case 2 : return color_gray((texel & 0xf) * 17, ((texel >> 4) & 0xf) * 17);
	case 3 : return color_gray((texel >> 12) * 17, ((texel >> 8) & 0xf) * 17);
	case 4 : return color_gray(((texel >> 8) & 0xf) * 17, (texel >> 12) * 17);
	case 5 :
		t = texel & 0xff;
		return color_gray(t == 0xff ? 0 : 0xff, t);
	case 6 :
		t = texel >> 8;
		return color_gray(t == 0xff ? 0 : 0xff, t);
	case 7 :
		return ((texel & 0xf) * 17 << 24) | ((texel >> 12) * 17 << 16)
			| (((texel >> 8) & 0xf) * 17 << 8) | ((texel >> 4) & 0xf) * 17;
	default :
		/* 8, 9, 10, 11: low nibble first */
		t = (texel >> ((plane - 8) * 4)) & 0xf;
		return color_gray(t == 0xf ? 0 : 0xff, t * 17);
	}
}

#define TILE_DECODE(plane) \
	case plane : \
		for (i = 0; i < TILE_SIZE; ++i, in += M3_SHEET_WIDTH) \
		for (j = 0; j < TILE_SIZE; ++j) \
		*out++ = m3_texel_decode(plane, in[j]); \
		break;

static void tile_decode(int plane, int page, int column, int row)
{
	const UINT16* in = raster.memory->sheet[page] + (row * M3_SHEET_WIDTH + column) * TILE_SIZE;
	UINT32* out = raster.plane[plane] + page * M3_SHEET_WIDTH * M3_SHEET_HEIGHT + ((row * (M3_SHEET_WIDTH / TILE_SIZE) + column) << (TILE_SHIFT * 2));
	int i, j;

	switch (plane) {
	TILE_DECODE(0)
	TILE_DECODE(1)
	TILE_DECODE(2)
	TILE_DECODE(3)
	TILE_DECODE(4)
	TILE_DECODE(5)
	TILE_DECODE(6)
	TILE_DECODE(7)
	TILE_DECODE(8)
	TILE_DECODE(9)
	TILE_DECODE(10)
	TILE_DECODE(11)
	}
}

/**
 * Get the mask of the tiles used by some columns.
 */
INLINE UINT64 tile_mask(int x, int width)
{
	int first = x >> TILE_SHIFT;
	int count = ((x + width - 1) >> TILE_SHIFT) - first + 1;

	return (count >= 64 ? ~(UINT64)0 : (((UINT64)1 << count) - 1)) << first;
}

static void area_decode(int plane, int page, int x, int y, int width, int height)
{
	UINT64* valid = raster.valid[plane][page];
	UINT64 mask;
	int row, column;

	/* the textures over the end of the sheet wrap */
	if (x + width > M3_SHEET_WIDTH)
		mask = ~(UINT64)0;
	else
		mask = tile_mask(x, width);
	for (row = y >> TILE_SHIFT; row <= (y + height - 1) >> TILE_SHIFT; ++row) {
		UINT64 missing = mask & ~valid[row % TILE_ROWS];
		valid[row % TILE_ROWS] |= mask;
		for (column = 0; missing; ++column, missing >>= 1)
			if (missing & 1)
				tile_decode(plane, page, column, row % TILE_ROWS);
	}
}

/**
 * Decode the missing tiles of a texture, with its mipmaps.
 */
static void texture_decode(int plane, int page, int x, int y, int width, int height, int levels)
{
	UINT32 key = plane | (page << 4) | ((x / 32) << 5) | ((y / 32) << 11) | (width << 16) | (height << 20) | (1U << 31);
	unsigned hash = (key ^ (key >> 7) ^ (key >> 16)) & 4095;
	int level;

	if (raster.seen[hash] == key && raster.seen_generation[hash] == raster.generation)
		return;
	raster.seen[hash] = key;
	raster.seen_generation[hash] = raster.generation;

	if (!raster.plane[plane]) {
		/* the system assigns the memory only when it's written */
		raster.plane[plane] = malloc(2 * M3_SHEET_WIDTH * M3_SHEET_HEIGHT * sizeof(UINT32));
		if (!raster.plane[plane])
			fatalerror("Out of memory for the Model 3 textures\n");
	}

	area_decode(plane, page, x, y, 1 << width, 1 << height);
	for (level = 1; level <= levels; ++level)
		area_decode(plane, page, m3_mipmap_x(x, level), m3_mipmap_y(y, level), (1 << width) >> level, (1 << height) >> level);
}

/**
 * Forget the decoded texels of an area written.
 */
void m3_texture_changed(int page, int x, int y, int width, int height)
{
	UINT64 mask = tile_mask(x, width);
	int row, plane;

	for (plane = 0; plane < PLANE_MAX; ++plane)
		for (row = y >> TILE_SHIFT; row <= (y + height - 1) >> TILE_SHIFT; ++row)
			raster.valid[plane][page][row] &= ~mask;
	++raster.generation;
}

INLINE UINT32 texel_get(const UINT32* texel, unsigned x, unsigned y)
{
	return texel[((y & (M3_SHEET_HEIGHT - TILE_SIZE)) << (11)) | ((x & (M3_SHEET_WIDTH - TILE_SIZE)) << TILE_SHIFT)
			| ((y & (TILE_SIZE - 1)) << TILE_SHIFT) | (x & (TILE_SIZE - 1))];
}

/*
 * Rows
 */

/* area of the sheet with the mipmap selected */
struct area {
	const UINT32* texel;
	unsigned x, y;
	int width, height; /* log2 */
	int mask_u, mask_v;
	int mirror_u, mirror_v; /* 1 if mirrored */
	int clamp_u, clamp_v; /* if the filter doesn't pass the edge */
};

INLINE int texel_fold(int i, int shift, int mask, int mirror)
{
	return (i ^ -((i >> shift) & mirror)) & mask;
}

INLINE UINT32 texel_nearest(const struct area* a, INT32 u, INT32 v)
{
	if (!(a->mirror_u | a->mirror_v))
		return texel_get(a->texel, a->x + ((u >> 16) & a->mask_u), a->y + ((v >> 16) & a->mask_v));
	return texel_get(a->texel, a->x + texel_fold(u >> 16, a->width, a->mask_u, a->mirror_u),
			a->y + texel_fold(v >> 16, a->height, a->mask_v, a->mirror_v));
}

/**
 * Filter a texture with a contour, where some texels are transparent, and
 * their color must not be used.
 */
static UINT32 contour_mix(const UINT32* t, int fu, int fv)
{
	int w[4];
	int total = 0;
	int c[3] = { 0, 0, 0 };
	int i, j;

	w[0] = (128 - fu) * (128 - fv);
	w[1] = fu * (128 - fv);
	w[2] = (128 - fu) * fv;
	w[3] = fu * fv;
	for (i = 0; i < 4; ++i)
		if (t[i] >> 31) {
			total += w[i];
			for (j = 0; j < 3; ++j)
				c[j] += ((t[i] >> (j * 8)) & 0xff) * w[i];
		}
	if (total < 128 * 128 / 8)
		return 0;
	return 0xff000000 | (c[2] / total << 16) | (c[1] / total << 8) | c[0] / total;
}

INLINE void texel_pair(INT32 u, int shift, int mask, int mirror, int clamp, int* i0, int* i1, int* f)
{
	int a, b;

	u -= 0x8000;
	*f = (u >> 9) & 0x7f;
	a = u >> 16;
	b = a + 1;
	if (clamp && (b & mask) == 0) {
		if (*f < 64)
			b = a;
		else
			a = b;
	}
	*i0 = texel_fold(a, shift, mask, mirror);
	*i1 = texel_fold(b, shift, mask, mirror);
}

/**
 * Get a filtered texel, returns 0 if it's transparent.
 */
static ALWAYS_INLINE int texel_filter(m3_color* out, const struct area* a, INT32 u, INT32 v, const int contour, UINT32 texel_or)
{
	int u0, u1, v0, v1, fu, fv;
	UINT32 t[4];

	texel_pair(u, a->width, a->mask_u, a->mirror_u, a->clamp_u, &u0, &u1, &fu);
	texel_pair(v, a->height, a->mask_v, a->mirror_v, a->clamp_v, &v0, &v1, &fv);
	t[0] = texel_get(a->texel, a->x + u0, a->y + v0);
	t[1] = texel_get(a->texel, a->x + u1, a->y + v0);
	t[2] = texel_get(a->texel, a->x + u0, a->y + v1);
	t[3] = texel_get(a->texel, a->x + u1, a->y + v1);
	if (contour && !((t[0] & t[1] & t[2] & t[3]) >> 31)) {
		UINT32 c = contour_mix(t, fu, fv);
		if (!c)
			return 0;
		*out = m3_color_texel(c);
		return 1;
	}
	*out = m3_color_bilinear(t[0] | texel_or, t[1] | texel_or, t[2] | texel_or, t[3] | texel_or, fu, fv);
	return 1;
}

/**
 * Select the mipmap for a distance, returns how much the texture is enlarged
 * over the biggest one, from 0 to 256.
 */
static int area_set(struct area* a, const struct setup* s, float distance)
{
	const struct m3_material* material = s->material;
	union {
		float f;
		INT32 i;
	} lod;
	int level;

	/* log2 of the value from the exponent, rounded at the nearest */
	lod.f = distance * distance * s->lod * 1.4142f;
	level = (lod.i >> 23) - 127;
	if (level < 0) {
		a->x = material->x;
		a->y = material->y;
		a->width = material->width;
		a->height = material->height;
		a->mask_u = (1 << a->width) - 1;
		a->mask_v = (1 << a->height) - 1;
		if (s->micro_texel) {
			float enlarge = -log2f(MAX(distance * distance * s->lod, 1e-10f)) * 128.0f / (1 << material->micro_lod);
			return enlarge < 0 ? 0 : enlarge > 128 ? 128 : (int)enlarge;
		}
		return 0;
	}
	if (level > material->levels)
		level = material->levels;
	a->x = m3_mipmap_x(material->x, level);
	a->y = m3_mipmap_y(material->y, level);
	a->width = material->width - level;
	a->height = material->height - level;
	a->mask_u = (1 << a->width) - 1;
	a->mask_v = (1 << a->height) - 1;
	return 0;
}

INLINE float fog_get(const struct setup* s, float distance)
{
	float fog = s->view->fog_start + distance * s->view->fog_density;

	fog = fog < 0 ? 0 : fog > 1 ? 1 : fog;
	fog *= s->material->fog;
	return fog > 1 ? 1 : fog;
}

/**
 * Compute the light and the fog of a pixel, as a multiplier and an addend.
 */
static void shade_get(const struct setup* s, float x, float y, float distance, float light, float specular, m3_vecf* mul, m3_vecf* add)
{
	const struct m3_view* view = s->view;
	const struct m3_material* material = s->material;
	float r = light;
	float g = light;
	float b = light;
	float fog_lobe = 0;
	float fog = 0;

	if (view->spot_enabled) {
		float ex = (x - view->spot_x) * view->spot_kx;
		float ey = (y - view->spot_y) * view->spot_ky;
		float ellipse = 1 - ex * ex - ey * ey;
		if (ellipse > 0 && distance >= view->spot_start) {
			fog_lobe = ellipse;
			if ((material->flags & M3_FLAG_LIGHTED) && view->spot_extent > 0) {
				/* over the range it's reduced by the square of the distance */
				float over = distance - view->spot_start - view->spot_extent;
				if (over > 0) {
					over = 1 + over / (1 + view->spot_extent);
					ellipse /= over * over;
				}
				r += view->spot_color[0] * ellipse;
				g += view->spot_color[1] * ellipse;
				b += view->spot_color[2] * ellipse;
			}
		}
	}
	if (view->fog_enabled)
		fog = fog_get(s, distance);
	specular *= 255 * (1 - fog);
	*mul = m3_vecf_mul(s->base, m3_vecf_set(r * (1 - fog), g * (1 - fog), b * (1 - fog), 1));
	*add = m3_vecf_set(specular + (view->fog_color[0] + view->spot_fog_color[0] * fog_lobe) * fog,
			specular + (view->fog_color[1] + view->spot_fog_color[1] * fog_lobe) * fog,
			specular + (view->fog_color[2] + view->spot_fog_color[2] * fog_lobe) * fog, 0);
}

INLINE float plane_get(const struct plane* p, float x, float y)
{
	return p->value + p->dx * x + p->dy * y;
}

static ALWAYS_INLINE void row_draw(const struct setup* s, int x, int y, int count, const int row)
{
	UINT32* color = s->color + y * s->stride + x;
	float* depth = s->depth + y * s->stride + x;
	const float px = x + 0.5f - s->x;
	const float py = y + 0.5f - s->y;
	const float dw = s->w.dx * s->bias;
	float w = plane_get(&s->w, px, py) * s->bias;
	float position = 0;
	float distance = s->distance;
	float u = 0, v = 0;
	INT32 iu = 0, iv = 0, du = 0, dv = 0, mu = 0, mv = 0, dmu = 0, dmv = 0;
	int started = 0; /* if the values of the first pixel are already computed */
	int micro = 0;
	struct area area;
	struct area micro_area = { 0 };
	m3_vecf mulf, addf;
	m3_veci mul, add, dmul, dadd;
	m3_color cmul, cadd;

	if (row & ROW_TEXTURE) {
		area.texel = s->texel;
		area.mirror_u = (s->material->flags & M3_FLAG_MIRROR_U) != 0;
		area.mirror_v = (s->material->flags & M3_FLAG_MIRROR_V) != 0;
		area.clamp_u = !(s->material->flags & (M3_FLAG_MIRROR_U | M3_FLAG_SMOOTH_U));
		area.clamp_v = !(s->material->flags & (M3_FLAG_MIRROR_V | M3_FLAG_SMOOTH_V));
		if (s->affine)
			micro = area_set(&area, s, distance);
	}
	if (!(row & ROW_SHADE)) {
		shade_get(s, x, y, distance, plane_get(&s->light, px, py), plane_get(&s->specular, px, py), &mulf, &addf);
		cmul = m3_color_get(m3_veci_get(mulf));
		cadd = m3_color_get(m3_veci_get(addf));
	}

	for (;;) {
		int size = count > SEGMENT ? SEGMENT : count;
		unsigned mask = m3_depth_test(depth, w, dw, size);
		if (mask) {
			/* the last segment ends in the last pixel, because the values outside the polygon can be not valid */
			int end = count > SEGMENT ? SEGMENT : size - 1;
			float inverse = raster.inverse[end];
			float next = position + end;
			float distance_end;
			int i;

			if (!s->affine) {
				if (!started)
					distance = 1.0f / (plane_get(&s->w, px + position, py));
				distance_end = 1.0f / (plane_get(&s->w, px + next, py));
			} else
				distance_end = distance;

			if (row & ROW_TEXTURE) {
				float u_end, v_end;
				float k = s->affine ? 1.0f : distance;
				float k_end = s->affine ? 1.0f : distance_end;
				if (!started) {
					u = plane_get(&s->u, px + position, py) * k;
					v = plane_get(&s->v, px + position, py) * k;
				}
				u_end = plane_get(&s->u, px + next, py) * k_end;
				v_end = plane_get(&s->v, px + next, py) * k_end;
				if (!s->affine)
					micro = area_set(&area, s, (distance + distance_end) * 0.5f);
				{
					float scale = 65536.0f / (1 << (s->material->width - area.width));
					iu = (INT32)(INT64)(u * scale);
					iv = (INT32)(INT64)(v * scale);
					du = (INT32)(INT64)((u_end - u) * scale * inverse);
					dv = (INT32)(INT64)((v_end - v) * scale * inverse);
				}
				if ((row & ROW_SPECIAL) && s->micro_texel) {
					mu = (INT32)(INT64)(u * s->micro_u);
					mv = (INT32)(INT64)(v * s->micro_v);
					dmu = (INT32)(INT64)((u_end - u) * s->micro_u * inverse);
					dmv = (INT32)(INT64)((v_end - v) * s->micro_v * inverse);
					micro_area.texel = s->micro_texel;
					micro_area.x = s->material->micro_id & 2 ? 128 : 0;
					micro_area.y = (s->material->micro_id & 1 ? 128 : 0) + (s->material->micro_id & 4 ? 256 : 0);
					micro_area.width = micro_area.height = 7;
					micro_area.mask_u = micro_area.mask_v = 127;
					micro_area.mirror_u = micro_area.mirror_v = 0;
					micro_area.clamp_u = micro_area.clamp_v = 0;
				}
				u = u_end;
				v = v_end;
			}

			if (row & ROW_SHADE) {
				m3_vecf mul_end, add_end;
				if (!started)
					shade_get(s, x + position, y, distance, plane_get(&s->light, px + position, py), plane_get(&s->specular, px + position, py), &mulf, &addf);
				shade_get(s, x + next, y, distance_end, plane_get(&s->light, px + next, py), plane_get(&s->specular, px + next, py), &mul_end, &add_end);
				mul = m3_veci_get(mulf);
				add = m3_veci_get(addf);
				dmul = m3_veci_step(mulf, mul_end, inverse);
				dadd = m3_veci_step(addf, add_end, inverse);
				mulf = mul_end;
				addf = add_end;
			}
			distance = distance_end;
			started = 1;

			if (!(row & (ROW_CONTOUR | ROW_BLEND)))
				m3_depth_write(depth, w * s->bias_write, dw * s->bias_write, mask, size);

			for (i = 0; i < size; ++i) {
				if (mask & (1U << i)) {
					m3_color t;
					UINT32 c;

					if (row & ROW_TEXTURE) {
						if (row & ROW_FILTER) {
							if (!texel_filter(&t, &area, iu, iv, row & ROW_CONTOUR, row & ROW_BLEND ? s->texel_or : 0))
								goto skip;
						} else {
							UINT32 n = texel_nearest(&area, iu, iv);
							if ((row & ROW_CONTOUR) && !(n >> 31))
								goto skip;
							if (row & ROW_BLEND)
								n |= s->texel_or;
							t = m3_color_texel(n);
						}
						if (row & ROW_SPECIAL) {
							if (micro && s->micro_texel) {
								m3_color m;
								texel_filter(&m, &micro_area, mu, mv, 0, 0);
								t = m3_color_mix(t, m, micro);
							}
							if (s->material->flags & M3_FLAG_INVERTED)
								t = m3_color_invert(t);
						}
					} else
						t = m3_color_texel(0xffffffff);

					if (row & ROW_SHADE)
						c = m3_color_shade(t, m3_color_get(mul), m3_color_get(add));
					else
						c = m3_color_shade(t, cmul, cadd);
					if (row & ROW_BLEND) {
						if (c < 0x08000000)
							goto skip;
						/* the layered polygons are visible only one time */
						if (s->layered)
							depth[i] = (w + dw * i) * s->bias_write;
						color[i] = m3_color_blend(color[i], c);
					} else {
						if (row & ROW_CONTOUR)
							depth[i] = (w + dw * i) * s->bias_write;
						color[i] = c | 0xff000000;
					}
				}
skip:
				if (row & ROW_TEXTURE) {
					iu += du;
					iv += dv;
					if (row & ROW_SPECIAL) {
						mu += dmu;
						mv += dmv;
					}
				}
				if (row & ROW_SHADE) {
					mul = m3_veci_add(mul, dmul);
					add = m3_veci_add(add, dadd);
				}
			}
		} else
			started = 0;

		count -= size;
		if (count == 0)
			break;
		color += size;
		depth += size;
		w += dw * size;
		position += size;
	}
}

#define ROW(n) \
	static void row_draw_ ## n(const struct setup* s, int x, int y, int count) \
	{ \
		row_draw(s, x, y, count, n); \
	}
#define ROW_8(p) ROW(p ## 0) ROW(p ## 1) ROW(p ## 3) ROW(p ## 5) ROW(p ## 7) ROW(p ## 8) ROW(p ## 9) ROW(p ## b) ROW(p ## d) ROW(p ## f)
ROW_8(0x0)
ROW_8(0x1)
ROW_8(0x2)
ROW_8(0x3)

#define ROW_REF(n) [n] = row_draw_ ## n,
#define ROW_REF_8(p) ROW_REF(p ## 0) ROW_REF(p ## 1) ROW_REF(p ## 3) ROW_REF(p ## 5) ROW_REF(p ## 7) ROW_REF(p ## 8) ROW_REF(p ## 9) ROW_REF(p ## b) ROW_REF(p ## d) ROW_REF(p ## f)

/* the variants of the textures exist only with ROW_TEXTURE */
static void(*const ROW_DRAW[ROW_MAX])(const struct setup*, int, int, int) = {
	ROW_REF_8(0x0)
	ROW_REF_8(0x1)
	ROW_REF_8(0x2)
	ROW_REF_8(0x3)
};

/*
 * Triangles
 */

INLINE int ceil_int(float v)
{
	int i = (int)v;

	return i + (v > i);
}

INLINE void plane_set(struct plane* p, float a, float b, float c, float bx, float by, float cx, float cy, float inverse)
{
	b -= a;
	c -= a;
	p->value = a;
	p->dx = (b * cy - c * by) * inverse;
	p->dy = (c * bx - b * cx) * inverse;
}

static void triangle_draw(struct setup* s, const struct m3_vertex* a, const struct m3_vertex* b, const struct m3_vertex* c)
{
	const struct m3_vertex* top = a;
	const struct m3_vertex* middle = b;
	const struct m3_vertex* bottom = c;
	const struct m3_vertex* t;
	void (*draw)(const struct setup*, int, int, int);
	float bx = b->x - a->x;
	float by = b->y - a->y;
	float cx = c->x - a->x;
	float cy = c->y - a->y;
	float area = bx * cy - cx * by;
	float w_min, w_max;
	float slope, slope_top, slope_bottom;
	int row, y, y_end;

	if (middle->y < top->y) {
		t = top;
		top = middle;
		middle = t;
	}
	if (bottom->y < top->y) {
		t = top;
		top = bottom;
		bottom = t;
	}
	if (bottom->y < middle->y) {
		t = middle;
		middle = bottom;
		bottom = t;
	}
	y = MAX(ceil_int(top->y - 0.5f), s->min_y);
	y_end = MIN(ceil_int(bottom->y - 0.5f) - 1, s->max_y);
	if (y > y_end || area == 0)
		return;

	s->x = a->x;
	s->y = a->y;
	area = 1.0f / area;
	plane_set(&s->w, a->w, b->w, c->w, bx, by, cx, cy, area);
	w_min = MIN(MIN(a->w, b->w), c->w);
	w_max = MAX(MAX(a->w, b->w), c->w);
	s->affine = w_max - w_min < w_max * (1.0f / 128.0f);
	s->distance = 2.0f / (w_max + w_min);
	row = s->row;
	if (row & ROW_TEXTURE) {
		if (s->affine) {
			plane_set(&s->u, a->u, b->u, c->u, bx, by, cx, cy, area);
			plane_set(&s->v, a->v, b->v, c->v, bx, by, cx, cy, area);
		} else {
			plane_set(&s->u, a->u * a->w, b->u * b->w, c->u * c->w, bx, by, cx, cy, area);
			plane_set(&s->v, a->v * a->w, b->v * b->w, c->v * c->w, bx, by, cx, cy, area);
		}
	}
	plane_set(&s->light, a->light, b->light, c->light, bx, by, cx, cy, area);
	plane_set(&s->specular, a->specular, b->specular, c->specular, bx, by, cx, cy, area);
	if (s->view->spot_enabled
		|| (s->view->fog_enabled && !s->affine && fabsf(fog_get(s, 1.0f / w_min) - fog_get(s, 1.0f / w_max)) > 1.0f / 128.0f)
		|| a->light != b->light || a->light != c->light
		|| a->specular != b->specular || a->specular != c->specular)
		row |= ROW_SHADE;
	draw = ROW_DRAW[row];

	slope = (bottom->x - top->x) / (bottom->y - top->y);
	slope_top = middle->y > top->y ? (middle->x - top->x) / (middle->y - top->y) : 0;
	slope_bottom = bottom->y > middle->y ? (bottom->x - middle->x) / (bottom->y - middle->y) : 0;
	for (; y <= y_end; ++y) {
		float center = y + 0.5f;
		float x0 = top->x + (center - top->y) * slope;
		float x1 = center < middle->y ? top->x + (center - top->y) * slope_top : middle->x + (center - middle->y) * slope_bottom;
		int first, last;
		if (x0 < x1) {
			first = ceil_int(x0 - 0.5f);
			last = ceil_int(x1 - 0.5f);
		} else {
			first = ceil_int(x1 - 0.5f);
			last = ceil_int(x0 - 0.5f);
		}
		if (first < s->min_x)
			first = s->min_x;
		if (last > s->max_x + 1)
			last = s->max_x + 1;
		if (first < last)
			draw(s, first, y, last - first);
	}
}

static void polygon_draw(struct setup* s, const struct m3_frame* frame, const struct m3_list* list, const struct m3_polygon* polygon, int layered, int min_y, int max_y)
{
	const struct m3_material* material = &list->material[polygon->material];
	const struct m3_vertex* v = &list->vertex[polygon->vertex];
	unsigned i;

	if (s->material != material) {
		const struct m3_view* view = &frame->view[material->view];
		s->material = material;
		s->view = view;
		s->min_x = view->min_x;
		s->max_x = view->max_x;
		s->min_y = MAX(view->min_y, min_y);
		s->max_y = MIN(view->max_y, max_y);
		s->layered = layered;
		s->bias = layered ? LAYERED_BIAS : 1.0f;
		s->bias_write = s->bias;
		s->base = m3_vecf_set(material->color[0] * 256, material->color[1] * 256, material->color[2] * 256, material->alpha * 256);
		s->row = 0;
		s->micro_texel = 0;
		if (material->alpha < 1)
			s->row |= ROW_BLEND;
		if (material->flags & M3_FLAG_TEXTURE) {
			s->row |= ROW_TEXTURE;
			if (raster.accurate)
				s->row |= ROW_FILTER;
			if (material->flags & M3_FLAG_CONTOUR)
				s->row |= ROW_CONTOUR;
			else if (material->flags & M3_FLAG_ALPHA)
				s->row |= ROW_BLEND;
			if (material->flags & M3_FLAG_INVERTED)
				s->row |= ROW_SPECIAL;
			s->texel_or = material->flags & (M3_FLAG_CONTOUR | M3_FLAG_ALPHA) ? 0 : 0xff000000;
			s->texel = raster.plane[material->plane] + material->page * M3_SHEET_WIDTH * M3_SHEET_HEIGHT;
			if ((material->flags & M3_FLAG_MICRO) && raster.accurate) {
				/* always of 128x128 in the other page, repeated */
				static const float repeat[4] = { 2, 4, 16, 256 };
				float scale = repeat[material->micro_lod] * 65536.0f;
				s->row |= ROW_SPECIAL;
				s->micro_texel = raster.plane[material->plane] + (material->page ^ 1) * M3_SHEET_WIDTH * M3_SHEET_HEIGHT;
				/* modulo 128 texels */
				s->micro_u = scale;
				s->micro_v = scale;
			}
		}
	}
	s->lod = polygon->lod;
	for (i = 2; i < polygon->count; ++i)
		triangle_draw(s, &v[0], &v[i - 1], &v[i]);
}

/**
 * Draw some rows of a frame, limits included.
 */
void m3_raster_band(const struct m3_frame* frame, int min_y, int max_y, UINT32* color, float* depth, unsigned stride)
{
	struct setup s;
	unsigned pass, kind, l, i;

	memset(color + min_y * stride, 0, (max_y - min_y + 1) * stride * sizeof(*color));
	s.color = color;
	s.depth = depth;
	s.stride = stride;

	for (pass = 0; pass < M3_PASS_MAX; ++pass) {
		int cleared = 0;
		for (kind = 0; kind < M3_KIND_TRANSLUCENT; ++kind) {
			unsigned type = pass * M3_KIND_MAX + kind;
			for (l = 0; l < frame->list_count; ++l) {
				const struct m3_list* list = &frame->list[l];
				const struct m3_polygon* polygon = list->polygon[type];
				s.material = 0;
				for (i = list->polygon_count[type]; i; --i, ++polygon) {
					if (polygon->min_y > max_y || polygon->max_y < min_y)
						continue;
					if (!cleared) {
						memset(depth + min_y * stride, 0, (max_y - min_y + 1) * stride * sizeof(*depth));
						cleared = 1;
					}
					polygon_draw(&s, frame, list, polygon, kind == M3_KIND_LAYERED, min_y, max_y);
				}
			}
		}
		s.material = 0;
		for (i = frame->translucent_first[pass]; i < frame->translucent_first[pass + 1]; ++i) {
			const struct m3_list* list = &frame->list[frame->translucent[i].list];
			const struct m3_polygon* polygon = &list->polygon[pass * M3_KIND_MAX + M3_KIND_TRANSLUCENT][frame->translucent[i].polygon];
			if (polygon->min_y > max_y || polygon->max_y < min_y)
				continue;
			if (!cleared) {
				memset(depth + min_y * stride, 0, (max_y - min_y + 1) * stride * sizeof(*depth));
				cleared = 1;
			}
			polygon_draw(&s, frame, list, polygon, 0, min_y, max_y);
		}
	}
}

/**
 * Prepare a frame before drawing it.
 */
void m3_raster_prepare(const struct m3_frame* frame, const struct m3_memory* memory, int accurate)
{
	unsigned l, i;

	raster.memory = memory;
	raster.accurate = accurate;

	for (l = 0; l < frame->list_count; ++l) {
		const struct m3_list* list = &frame->list[l];
		for (i = 0; i < list->material_count; ++i) {
			const struct m3_material* m = &list->material[i];
			if (m->flags & M3_FLAG_TEXTURE) {
				texture_decode(m->plane, m->page, m->x, m->y, m->width, m->height, m->levels);
				if ((m->flags & M3_FLAG_MICRO) && accurate)
					texture_decode(m->plane, m->page ^ 1, m->micro_id & 2 ? 128 : 0,
						(m->micro_id & 1 ? 128 : 0) + (m->micro_id & 4 ? 256 : 0), 7, 7, 0);
			}
		}
	}
}

int m3_raster_start(void)
{
	int i;

	raster.inverse[0] = 0;
	for (i = 1; i <= SEGMENT; ++i)
		raster.inverse[i] = 1.0f / i;
	raster.generation = 1;
	return 0;
}

