// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Hikaru software renderer
 *
 * It draws the same list of the OpenGL renderer, with the same rules, in the
 * asynchronous thread. The screen is divided in bands of lines, drawn in
 * parallel, each one with all the polygons that touch it.
 *
 * The pixels of a line are processed in groups, with a loop for each
 * operation, to let the compiler vectorize them. The pixels hidden are removed
 * from the group before computing the others.
 *
 * The depth buffer contains the inverse of the distance, that is linear on the
 * screen, with 0 as the farthest one.
 *
 * With options.render_accurate the textures are filtered, and the lights are
 * computed for each pixel. Otherwise a texel is read for each pixel, and the
 * lights are computed only at some pixels of each line, and interpolated, or
 * at the vertices of the small triangles. The vertices are not enough for the
 * big ones, that can have the cone of a light just in the middle.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 */

#include <math.h>
#ifdef _OPENMP
#include <omp.h>
#endif
#include "driver.h"
#include "osdepend.h"
#include "vidhrdw/hikaru3d.h"

/* let the compiler vectorize the square roots */
#ifndef __clang__
#pragma GCC optimize ("no-math-errno")
#endif

#define GROUP 32 /* pixels processed together */
#define BAND_MAX 48
#define LIGHT_STEP 8 /* pixels between the lights computed, in the fast rendering */

/*
 * Relative difference of depth ignored, to draw over a polygon another one on
 * the same plane also with the rounding errors.
 */
#define DEPTH_TOLERANCE (1 - 1.0f / (1 << 20))

#define CORNER_MAX 4 /* corners of a triangle after the clip */

struct sw_texture {
	UINT32* texel; /* all the levels, as ABGR */
	UINT8 width, height; /* log2 */
	UINT8 levels;
};

/* values of a draw, the same for all its pixels */
struct sw_draw {
	const struct sw_texture* texture;
	const struct hikaru_viewport* viewport;
	int min_x, min_y, max_x, max_y; /* the maximum is excluded */
	float near;
	float depth_scale;
	float lod_bias;
	float ambient[3];
	float fog[2];
	float fog_color[3];
	UINT8 pattern[4]; /* pixels drawn of each line */
	struct hikaru_lighting lighting;
};

/* a function linear on the screen */
struct plane {
	float dx, dy, value; /* value at the reference point */
};

struct edge {
	double x, y, slope; /* from the highest corner */
	int first, last; /* lines crossed, the last one is excluded */
};

struct triangle {
	const struct hikaru_vertex* vertex[3];
	struct edge edge[CORNER_MAX];
	unsigned edges;
	int first, last;
	int reference_x, reference_y;
	struct plane inverse; /* 1 / distance */
	struct plane weight[2]; /* of the second and third vertex, divided by the distance */
	struct plane coord[2]; /* texture coordinates in texels, divided by the distance */
	float diffuse[3][3], highlight[3][3]; /* lights at the vertices, for each component */
	int specular;
	int small; /* with the lights at the vertices, in the fast rendering */
};

/* the pixels in process */
struct group {
	unsigned count;
	UINT8 position[GROUP]; /* from the first one */
	float inverse[GROUP], distance[GROUP];
	float weight[2][GROUP];
	float color[3][GROUP], alpha[GROUP];
	float texel[4][GROUP];
};

static struct {
	struct sw_texture texture[HIKARU_TEXTURE_MAX];
	HIKARU_VECTOR(struct sw_draw, draw);
	HIKARU_VECTOR(INT16, range); /* first and last line of each triangle */
	UINT32 picture[3][HIKARU_HEIGHT][HIKARU_WIDTH]; /* ARGB */
	float depth[HIKARU_HEIGHT][HIKARU_WIDTH];
	unsigned buffer[3]; /* where each picture is, the last one is the free one */
	unsigned shown; /* picture of the last scene */
	int accurate;
} sw;

/*
 * Textures
 */

static void texture_convert(UINT32* restrict out, const UINT8* in, unsigned format, unsigned count)
{
	const UINT16* restrict in16 = (const UINT16*)in;
	unsigned i;

	switch (format) {
	case HIKARU_TEXEL_5551 :
		for (i = 0; i < count; ++i) {
			UINT32 r = in16[i] >> 11;
			UINT32 g = in16[i] >> 6 & 0x1f;
			UINT32 b = in16[i] >> 1 & 0x1f;
			out[i] = (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | (in16[i] & 1) * 0xff000000;
		}
		break;
	case HIKARU_TEXEL_4444 :
		for (i = 0; i < count; ++i) {
			UINT32 v = in16[i];
			out[i] = (v >> 12 | (v & 0xf00) | (v & 0xf0) << 12 | (v & 0xf) << 24) * 0x11;
		}
		break;
	default :
		memcpy(out, in, count * sizeof(UINT32));
		break;
	}
}

static void texture_run(void)
{
	unsigned i;

	for (i = 0; i < hikaru_work.upload_count; ++i) {
		const struct hikaru_upload* u = &hikaru_work.upload[i];
		struct sw_texture* t = &sw.texture[u->texture];
		unsigned count = 0;
		unsigned level;

		if (u->remove) {
			free(t->texel);
			t->texel = 0;
			continue;
		}
		for (level = 0; level < u->levels; ++level)
			count += (u->width >> level) * (u->height >> level);
		/* the size of a texture never changes */
		if (!t->texel) {
			t->texel = malloc(count * sizeof(UINT32));
			if (!t->texel)
				fatalerror("Out of memory for the Hikaru video\n");
			for (t->width = 0; 1 << t->width < u->width; ++t->width)
				;
			for (t->height = 0; 1 << t->height < u->height; ++t->height)
				;
			t->levels = u->levels;
		}
		texture_convert(t->texel, hikaru_work.texel + u->offset, u->format, count);
	}
	hikaru_work.upload_count = hikaru_work.texel_count = 0;
}

/**
 * Apply the repetition of a texture to a coordinate, 0 to repeat, 1 to mirror
 * and 2 to clamp.
 */
static inline int texture_wrap(int x, int size, unsigned mode)
{
	if (mode == 0)
		return x & (size - 1);
	if (mode == 1) {
		x &= size * 2 - 1;
		return x < size ? x : size * 2 - 1 - x;
	}
	return x < 0 ? 0 : x < size ? x : size - 1;
}

/**
 * Put the components of a color in 4 groups of 16 bits, to compute them
 * together.
 */
static inline UINT64 texel_expand(UINT32 c)
{
	return ((UINT64)(c & 0xff00ff00) << 24) | (c & 0x00ff00ff);
}

static inline UINT64 texel_mix(UINT64 a, UINT64 b, unsigned factor)
{
	return ((a * (256 - factor) + b * factor) >> 8) & 0x00ff00ff00ff00ffULL;
}

static inline UINT64 texel_bilinear(const UINT32* texel, int width, int height, int u, int v, unsigned mode_u, unsigned mode_v)
{
	/* the centers of the texels are at their half */
	int x = (u - 128) >> 8;
	int y = (v - 128) >> 8;
	unsigned factor_x = (u - 128) & 0xff;
	unsigned factor_y = (v - 128) & 0xff;
	int x0 = texture_wrap(x, width, mode_u);
	int x1 = texture_wrap(x + 1, width, mode_u);
	const UINT32* line0 = texel + texture_wrap(y, height, mode_v) * width;
	const UINT32* line1 = texel + texture_wrap(y + 1, height, mode_v) * width;

	return texel_mix(texel_mix(texel_expand(line0[x0]), texel_expand(line0[x1]), factor_x),
			texel_mix(texel_expand(line1[x0]), texel_expand(line1[x1]), factor_x), factor_y);
}

/*
 * Approximated functions, that can be vectorized
 */

union float_bits {
	float value;
	INT32 bits;
};

static inline float log2_fast(float x)
{
	union float_bits u;
	float m, exponent;

	u.value = x;
	exponent = (u.bits >> 23) - 127;
	u.bits = (u.bits & 0x7fffff) | 0x3f800000;
	m = u.value;
	return ((((-3.4436006e-2f * m + 3.1821337e-1f) * m - 1.2315303f) * m + 2.5988452f) * m - 3.3241990f) * m * (m - 1) + 3.1157899f * (m - 1) + exponent;
}

static inline float exp2_fast(float x)
{
	union float_bits u;
	int integer;
	float f;

	x = x < -126 ? -126 : x > 126 ? 126 : x;
	/* always positive before the truncation */
	integer = (int)(x + 127.5f) - 127;
	f = x - integer;
	u.bits = (integer + 127) << 23;
	return u.value * (((((1.8775767e-3f * f + 8.9893397e-3f) * f + 5.5826318e-2f) * f + 2.4015361e-1f) * f + 6.9315308e-1f) * f + 9.9999994e-1f);
}

/*
 * Triangles
 */

/**
 * Get the corners on the screen, with the coordinates multiplied by the
 * distance.
 */
static void triangle_project(const struct sw_draw* d, const UINT32* index, double (*corner)[3])
{
	const struct hikaru_viewport* v = d->viewport;
	int i;

	for (i = 0; i < 3; ++i) {
		const float* p = hikaru_work.scene->vertex[index[i]].position;
		double w = -p[2];
		corner[i][0] = v->center_x * w + (double)v->focal_x * p[0];
		corner[i][1] = v->center_y * w - (double)v->focal_y * p[1];
		corner[i][2] = w;
	}
}

/**
 * Remove the part nearer than the screen, and make the perspective division.
 * It returns the number of corners.
 */
static unsigned triangle_clip(const struct sw_draw* d, double (*corner)[3], double (*out)[2])
{
	double near = MAX(d->near, 1e-6);
	unsigned count = 0;
	int i, j;

	for (i = 0; i < 3; ++i) {
		const double* a = corner[i];
		const double* b = corner[(i + 1) % 3];
		if (a[2] >= near) {
			out[count][0] = a[0] / a[2];
			out[count][1] = a[1] / a[2];
			++count;
		}
		if ((a[2] >= near) != (b[2] >= near)) {
			double f;
			/* always from the same side, to have no holes between two triangles */
			if (a[2] < near) {
				const double* c = a;
				a = b;
				b = c;
			}
			f = (a[2] - near) / (a[2] - b[2]);
			for (j = 0; j < 2; ++j)
				out[count][j] = (a[j] + (b[j] - a[j]) * f) / near;
			++count;
		}
	}
	/* the usual precision of the graphics chips */
	for (i = 0; i < (int)count; ++i)
		for (j = 0; j < 2; ++j)
			out[i][j] = rint(out[i][j] * 256) * (1.0 / 256);
	return count;
}

static inline int limit(double value, int min, int max)
{
	return value < min ? min : value > max ? max : (int)value;
}

/**
 * Get the lines of a triangle, returns 0 if it's not visible.
 */
static int triangle_range(const struct sw_draw* d, const UINT32* index, INT16* range)
{
	double corner[3][3], point[CORNER_MAX][2];
	double min_x, max_x, min_y, max_y;
	unsigned count, i;
	int first, last;

	range[0] = 1;
	range[1] = 0;
	triangle_project(d, index, corner);
	count = triangle_clip(d, corner, point);
	if (count < 3)
		return 0;
	min_x = max_x = point[0][0];
	min_y = max_y = point[0][1];
	for (i = 1; i < count; ++i) {
		min_x = MIN(min_x, point[i][0]);
		max_x = MAX(max_x, point[i][0]);
		min_y = MIN(min_y, point[i][1]);
		max_y = MAX(max_y, point[i][1]);
	}
	/* the pixels with the center inside */
	if (limit(ceil(min_x - 0.5), d->min_x, d->max_x) >= limit(ceil(max_x - 0.5), d->min_x, d->max_x))
		return 0;
	first = limit(ceil(min_y - 0.5), d->min_y, d->max_y);
	last = limit(ceil(max_y - 0.5), d->min_y, d->max_y);
	if (first >= last)
		return 0;
	range[0] = first;
	range[1] = last - 1;
	return 1;
}

static void plane_set(struct plane* p, const double* a, double x, double y)
{
	p->dx = a[0];
	p->dy = a[1];
	p->value = a[0] * x + a[1] * y + a[2];
}

static int triangle_setup(const struct sw_draw* d, unsigned program, const UINT32* index, struct triangle* t)
{
	double corner[3][3], point[CORNER_MAX][2];
	double weight[3][3], sum[3];
	double det;
	unsigned count, i, j;

	triangle_project(d, index, corner);
	count = triangle_clip(d, corner, point);

	t->edges = 0;
	t->first = HIKARU_HEIGHT;
	t->last = 0;
	t->small = 1;
	for (i = 0; i < count; ++i) {
		const double* a = point[i];
		const double* b = point[(i + 1) % count];
		struct edge* e = &t->edge[t->edges];
		if (fabs(a[0] - b[0]) > LIGHT_STEP || fabs(a[1] - b[1]) > LIGHT_STEP)
			t->small = 0;
		if (a[1] == b[1])
			continue;
		if (a[1] > b[1]) {
			const double* c = a;
			a = b;
			b = c;
		}
		e->first = limit(ceil(a[1] - 0.5), d->min_y, d->max_y);
		e->last = limit(ceil(b[1] - 0.5), d->min_y, d->max_y);
		if (e->first >= e->last)
			continue;
		e->x = a[0];
		e->y = a[1];
		e->slope = (b[0] - a[0]) / (b[1] - a[1]);
		t->first = MIN(t->first, e->first);
		t->last = MAX(t->last, e->last);
		++t->edges;
	}
	if (t->edges < 2)
		return 0;

	/*
	 * The weights of the vertices, divided by the distance, are linear on the
	 * screen. They are 1 on their vertex and 0 on the others, so they come from
	 * the inverse of the matrix of the corners, that is right also with the
	 * ones behind the eye.
	 */
	for (i = 0; i < 3; ++i) {
		const double* a = corner[(i + 1) % 3];
		const double* b = corner[(i + 2) % 3];
		weight[i][0] = a[1] * b[2] - a[2] * b[1];
		weight[i][1] = a[2] * b[0] - a[0] * b[2];
		weight[i][2] = a[0] * b[1] - a[1] * b[0];
	}
	det = corner[0][0] * weight[0][0] + corner[0][1] * weight[0][1] + corner[0][2] * weight[0][2];
	if (det == 0)
		return 0;
	det = 1 / det;
	for (i = 0; i < 3; ++i)
		for (j = 0; j < 3; ++j)
			weight[i][j] *= det;

	for (i = 0; i < 3; ++i)
		t->vertex[i] = &hikaru_work.scene->vertex[index[i]];
	t->reference_x = limit(point[0][0], d->min_x, d->max_x);
	t->reference_y = t->first;
	for (j = 0; j < 3; ++j)
		sum[j] = weight[0][j] + weight[1][j] + weight[2][j];
	plane_set(&t->inverse, sum, t->reference_x + 0.5, t->reference_y + 0.5);
	for (i = 0; i < 2; ++i)
		plane_set(&t->weight[i], weight[i + 1], t->reference_x + 0.5, t->reference_y + 0.5);
	memset(t->coord, 0, sizeof(t->coord));
	if (program & HIKARU_DRAW_TEXTURE)
		for (i = 0; i < 2; ++i) {
			unsigned size = 1 << (i ? d->texture->height : d->texture->width);
			for (j = 0; j < 3; ++j)
				sum[j] = (weight[0][j] * t->vertex[0]->uv[i] + weight[1][j] * t->vertex[1]->uv[i] + weight[2][j] * t->vertex[2]->uv[i]) * size;
			plane_set(&t->coord[i], sum, t->reference_x + 0.5, t->reference_y + 0.5);
		}
	return 1;
}

/*
 * Pixels
 */

/**
 * Interpolate a value of the vertices.
 */
static inline void group_value(const struct group* g, float* restrict out, float a, float b, float c)
{
	const float* restrict w1 = g->weight[0];
	const float* restrict w2 = g->weight[1];
	unsigned count = g->count;
	unsigned i;

	b -= a;
	c -= a;
	if (b == 0 && c == 0) {
		for (i = 0; i < count; ++i)
			out[i] = a;
		return;
	}
	for (i = 0; i < count; ++i)
		out[i] = a + w1[i] * b + w2[i] * c;
}

/**
 * Keep only some of the pixels.
 */
static void group_filter(struct group* g, const UINT8* keep)
{
	unsigned count = 0;
	unsigned i, j;

	for (i = 0; i < g->count; ++i) {
		if (!keep[i])
			continue;
		if (i != count) {
			g->position[count] = g->position[i];
			g->inverse[count] = g->inverse[i];
			g->distance[count] = g->distance[i];
			g->weight[0][count] = g->weight[0][i];
			g->weight[1][count] = g->weight[1][i];
			g->alpha[count] = g->alpha[i];
			for (j = 0; j < 3; ++j)
				g->color[j][count] = g->color[j][i];
		}
		++count;
	}
	g->count = count;
}

/**
 * Read the texture.
 */
static void group_texture(struct group* g, const struct sw_draw* d, const struct hikaru_state* state, const struct triangle* t, const float* x, float y)
{
	const struct sw_texture* texture = d->texture;
	const unsigned mode_u = state->sampler % 3;
	const unsigned mode_v = state->sampler / 3 % 3;
	const unsigned filter = state->sampler / 9;
	const unsigned count = g->count;
	const struct plane* pu = &t->coord[0];
	const struct plane* pv = &t->coord[1];
	const struct plane* pi = &t->inverse;
	const float* restrict distance = g->distance;
	const float start_u = pu->value + pu->dy * y;
	const float start_v = pv->value + pv->dy * y;
	float u[GROUP], v[GROUP], level[GROUP];
	UINT32 texel[GROUP];
	unsigned i;

	for (i = 0; i < count; ++i) {
		u[i] = (start_u + pu->dx * x[i]) * distance[i];
		v[i] = (start_v + pv->dx * x[i]) * distance[i];
	}
	if (filter == 0) {
		/* the texts have the pixels just on the start of the texels, and must not depend on the rounding errors */
		const float shift = 1.0f / 256;
		for (i = 0; i < count; ++i) {
			int tu = texture_wrap((int)floorf(u[i] + shift), 1 << texture->width, mode_u);
			int tv = texture_wrap((int)floorf(v[i] + shift), 1 << texture->height, mode_v);
			texel[i] = texture->texel[(tv << texture->width) + tu];
		}
	} else if (!sw.accurate) {
		int column[GROUP], line[GROUP], near[GROUP];
		const float last = texture->levels - 1;
		for (i = 0; i < count; ++i) {
			/* always positive before the truncation */
			column[i] = (int)(u[i] + 0x10000) - 0x10000;
			line[i] = (int)(v[i] + 0x10000) - 0x10000;
			near[i] = 0;
		}
		if (filter == 2)
			for (i = 0; i < count; ++i) {
				float dudx = (pu->dx - u[i] * pi->dx) * distance[i];
				float dvdx = (pv->dx - v[i] * pi->dx) * distance[i];
				float dudy = (pu->dy - u[i] * pi->dy) * distance[i];
				float dvdy = (pv->dy - v[i] * pi->dy) * distance[i];
				float square_x = dudx * dudx + dvdx * dvdx;
				float square_y = dudy * dudy + dvdy * dvdy;
				float square = square_x > square_y ? square_x : square_y;
				float value = log2_fast(square + 1e-20f) * 0.5f + d->lod_bias + 0.5f;
				value = value < 0 ? 0 : value;
				near[i] = value > last ? last : value;
			}
		for (i = 0; i < count; ++i) {
			unsigned l = near[i];
			unsigned width = texture->width - l;
			unsigned height = texture->height - l;
			/* the sum of the levels before, each one of a quarter */
			const UINT32* base = texture->texel + ((1u << (texture->width + texture->height + 2)) - (1u << (width + height + 2))) / 3;
			texel[i] = base[(texture_wrap(line[i] >> l, 1 << height, mode_v) << width) + texture_wrap(column[i] >> l, 1 << width, mode_u)];
		}
	} else {
		if (filter == 2) {
			for (i = 0; i < count; ++i) {
				/* texels for each pixel in the two directions */
				float dudx = (pu->dx - u[i] * pi->dx) * distance[i];
				float dvdx = (pv->dx - v[i] * pi->dx) * distance[i];
				float dudy = (pu->dy - u[i] * pi->dy) * distance[i];
				float dvdy = (pv->dy - v[i] * pi->dy) * distance[i];
				float square_x = dudx * dudx + dvdx * dvdx;
				float square_y = dudy * dudy + dvdy * dvdy;
				float square = square_x > square_y ? square_x : square_y;
				level[i] = (log2_fast(square + 1e-20f) * 0.5f + d->lod_bias) * 256;
			}
		} else {
			for (i = 0; i < count; ++i)
				level[i] = 0;
		}
		for (i = 0; i < count; ++i) {
			const UINT32* base = texture->texel;
			unsigned width = texture->width;
			unsigned height = texture->height;
			unsigned last = texture->levels - 1;
			int fraction = level[i] > 0 ? (int)MIN(level[i], last * 256) : 0;
			unsigned l = fraction >> 8;
			int tu = (int)floorf(u[i] * 256);
			int tv = (int)floorf(v[i] * 256);
			UINT64 c;

			if (l) {
				/* the sum of the levels before, each one of a quarter */
				base += ((1u << (width + height + 2)) - (1u << (width + height + 2 - l * 2))) / 3;
				width -= l;
				height -= l;
				tu >>= l;
				tv >>= l;
			}
			fraction &= 0xff;
			c = texel_bilinear(base, 1 << width, 1 << height, tu, tv, mode_u, mode_v);
			if (fraction) {
				base += 1u << (width + height);
				c = texel_mix(c, texel_bilinear(base, 1 << (width - 1), 1 << (height - 1), tu >> 1, tv >> 1, mode_u, mode_v), fraction);
			}
			texel[i] = (UINT32)c | (UINT32)(c >> 24);
		}
	}
	for (i = 0; i < count; ++i) {
		g->texel[0][i] = (texel[i] & 0xff) * (1.0f / 255);
		g->texel[1][i] = (texel[i] >> 8 & 0xff) * (1.0f / 255);
		g->texel[2][i] = (texel[i] >> 16 & 0xff) * (1.0f / 255);
		g->texel[3][i] = (texel[i] >> 24) * (1.0f / 255);
	}
}

/**
 * Mix the two colors of the material and the one of the texture.
 */
static void group_color(struct group* g, const struct sw_draw* d, const struct hikaru_state* state, const struct triangle* t, const float* x, float y)
{
	const struct hikaru_vertex* const* v = t->vertex;
	const unsigned program = state->program;
	const unsigned count = g->count;
	const float unit = 1.0f / 255;
	const int textured = program & HIKARU_DRAW_TEXTURE;
	const int two_colors = program & HIKARU_DRAW_TWO_COLORS;
	const unsigned combine = (program & HIKARU_DRAW_COMBINE) >> HIKARU_DRAW_COMBINE_SHIFT;
	const float* restrict ta = g->texel[3];
	float* restrict alpha = g->alpha;
	unsigned i, j;

	group_value(g, alpha, v[0]->color[3] * unit, v[1]->color[3] * unit, v[2]->color[3] * unit);
	if (textured)
		group_texture(g, d, state, t, x, y);

	for (j = 0; j < 3; ++j) {
		const float* restrict texel = g->texel[j];
		float* restrict c = g->color[j];
		float other[GROUP];

		if (!textured || two_colors || combine == 1 || combine == 4 || combine == 5)
			group_value(g, c, v[0]->color[j] * unit, v[1]->color[j] * unit, v[2]->color[j] * unit);
		if (textured ? !two_colors && (combine == 2 || combine == 5) : two_colors)
			group_value(g, other, v[0]->color2[j] * unit, v[1]->color2[j] * unit, v[2]->color2[j] * unit);

		if (!textured) {
			if (two_colors)
				for (i = 0; i < count; ++i)
					c[i] += (other[i] - c[i]) * alpha[i];
		} else if (two_colors) {
			for (i = 0; i < count; ++i)
				c[i] += (texel[i] - c[i]) * alpha[i];
		} else {
			switch (combine) {
			case 1 :
				for (i = 0; i < count; ++i)
					c[i] += (texel[i] - c[i]) * ta[i];
				break;
			case 2 :
				for (i = 0; i < count; ++i)
					c[i] = texel[i] * other[i];
				break;
			case 4 :
				break;
			case 5 :
				for (i = 0; i < count; ++i)
					c[i] += (other[i] - c[i]) * texel[i];
				break;
			default :
				for (i = 0; i < count; ++i)
					c[i] = texel[i];
				break;
			}
		}
	}

	if (textured) {
		if (two_colors)
			for (i = 0; i < count; ++i)
				alpha[i] = ta[i];
		else if (combine != 1)
			for (i = 0; i < count; ++i)
				alpha[i] *= ta[i];
	} else if (two_colors) {
		for (i = 0; i < count; ++i)
			alpha[i] = 1;
	}
}

/**
 * Compute the lights. Returns 0 if there is no highlight.
 */
static int light_compute(const struct group* g, const struct sw_draw* d, unsigned program, const struct hikaru_vertex* const* v, float (*diffuse)[GROUP], float (*highlight)[GROUP])
{
	const struct hikaru_lighting* lighting = &d->lighting;
	const unsigned count = g->count;
	float eye[3][GROUP], normal[3][GROUP], view[3][GROUP], exponent[GROUP];
	int specular;
	unsigned i, j, k;

	for (j = 0; j < 3; ++j)
		group_value(g, diffuse[j], v[0]->ambient[j] * d->ambient[j] + lighting->flat[j],
			v[1]->ambient[j] * d->ambient[j] + lighting->flat[j], v[2]->ambient[j] * d->ambient[j] + lighting->flat[j]);

	/* many materials don't shine */
	specular = lighting->count && (program & HIKARU_DRAW_SPECULAR)
		&& (v[0]->specular[0] | v[0]->specular[1] | v[0]->specular[2] | v[1]->specular[0] | v[1]->specular[1] | v[1]->specular[2]
		| v[2]->specular[0] | v[2]->specular[1] | v[2]->specular[2]);

	if (lighting->count) {
		for (j = 0; j < 3; ++j) {
			group_value(g, eye[j], v[0]->position[j], v[1]->position[j], v[2]->position[j]);
			group_value(g, normal[j], v[0]->normal[j], v[1]->normal[j], v[2]->normal[j]);
		}
		for (i = 0; i < count; ++i) {
			float scale = 1 / sqrtf(normal[0][i] * normal[0][i] + normal[1][i] * normal[1][i] + normal[2][i] * normal[2][i] + 1e-30f);
			normal[0][i] *= scale;
			normal[1][i] *= scale;
			normal[2][i] *= scale;
		}
	}
	if (specular) {
		for (i = 0; i < count; ++i) {
			float scale = -1 / sqrtf(eye[0][i] * eye[0][i] + eye[1][i] * eye[1][i] + eye[2][i] * eye[2][i] + 1e-30f);
			view[0][i] = eye[0][i] * scale;
			view[1][i] = eye[1][i] * scale;
			view[2][i] = eye[2][i] * scale;
		}
		memset(highlight, 0, 3 * sizeof(*highlight));
		group_value(g, exponent, v[0]->specular[3], v[1]->specular[3], v[2]->specular[3]);
	}

	for (k = 0; k < lighting->count; ++k) {
		const float (*light)[4] = &lighting->light[k * 4];
		const float* fade = light[2];
		const float* axis = light[3];
		const float* ramp = lighting->ramp[k];
		float direction[3][GROUP], power[GROUP], facing[GROUP];

		for (i = 0; i < count; ++i) {
			float x = light[0][0] - eye[0][i] * light[0][3];
			float y = light[0][1] - eye[1][i] * light[0][3];
			float z = light[0][2] - eye[2][i] * light[0][3];
			float r = sqrtf(x * x + y * y + z * z + 1e-30f);
			float scale = 1 / r;
			direction[0][i] = x * scale;
			direction[1][i] = y * scale;
			direction[2][i] = z * scale;
			power[i] = r;
		}
		if (fade[2] != HIKARU_ATTENUATION_LINEAR)
			for (i = 0; i < count; ++i) {
				float r = power[i];
				power[i] = fade[2] == HIKARU_ATTENUATION_SQUARE ? r * r : fade[2] == HIKARU_ATTENUATION_INVERSE ? 1 / r : 1 / (r * r);
			}
		for (i = 0; i < count; ++i) {
			float p = fade[0] * (power[i] + fade[1]);
			p = p < 0 ? 0 : p;
			power[i] = p > 1 ? 1 : p;
			facing[i] = normal[0][i] * direction[0][i] + normal[1][i] * direction[1][i] + normal[2][i] * direction[2][i];
		}
		if (axis[3] > 0)
			for (i = 0; i < count; ++i) {
				float s = (direction[0][i] * axis[0] + direction[1][i] * axis[1] + direction[2][i] * axis[2] - fade[3]) * axis[3];
				int step;
				s = (s < 0 ? 0 : s > 1 ? 1 : s) * 15;
				step = MIN((int)s, 14);
				power[i] *= s > 0 ? ramp[step] + (ramp[step + 1] - ramp[step]) * (s - step) : 0;
			}
		for (j = 0; j < 3; ++j) {
			const float color = light[1][j];
			const float ambient = light[1][3];
			for (i = 0; i < count; ++i)
				diffuse[j][i] += color * power[i] * ((facing[i] > 0 ? facing[i] : 0) + ambient);
		}
		if (specular) {
			float shine[GROUP];
			for (i = 0; i < count; ++i) {
				/* the direction of the light mirrored by the surface, with the one of the eye */
				float h = 2 * facing[i] * (normal[0][i] * view[0][i] + normal[1][i] * view[1][i] + normal[2][i] * view[2][i])
					- (direction[0][i] * view[0][i] + direction[1][i] * view[1][i] + direction[2][i] * view[2][i]);
				float s = exp2_fast(log2_fast(h > 1e-20f ? h : 1e-20f) * exponent[i]) * power[i];
				shine[i] = h > 0 && facing[i] > 0 ? s : 0;
			}
			for (j = 0; j < 3; ++j) {
				const float color = light[1][j];
				for (i = 0; i < count; ++i)
					highlight[j][i] += color * shine[i];
			}
		}
	}

	if (specular)
		for (j = 0; j < 3; ++j) {
			float shine[GROUP];
			const float unit = 1.0f / 64;
			group_value(g, shine, v[0]->specular[j] * unit, v[1]->specular[j] * unit, v[2]->specular[j] * unit);
			for (i = 0; i < count; ++i)
				highlight[j][i] *= shine[i];
		}
	return specular;
}

/**
 * Compute the lights at the vertices, as if they were three pixels.
 */
static void triangle_light(const struct sw_draw* d, unsigned program, struct triangle* t)
{
	static const struct group vertices = { .count = 3, .weight = { { 0, 1, 0 }, { 0, 0, 1 } } };
	float diffuse[3][GROUP], highlight[3][GROUP];
	unsigned i, j;

	t->specular = light_compute(&vertices, d, program, t->vertex, diffuse, highlight);
	for (j = 0; j < 3; ++j)
		for (i = 0; i < 3; ++i) {
			t->diffuse[j][i] = diffuse[j][i];
			t->highlight[j][i] = t->specular ? highlight[j][i] : 0;
		}
}

/**
 * Compute the lights only in some points of the line, and interpolate them.
 * The points are from the first to the last pixel, always in the triangle.
 */
static int light_sample(const struct group* g, const struct sw_draw* d, unsigned program, const struct triangle* t, float x, float y, float (*diffuse)[GROUP], float (*highlight)[GROUP])
{
	const unsigned count = g->count;
	const int first = g->position[0];
	const int length = g->position[count - 1] - first;
	const int steps = MAX((length + LIGHT_STEP - 1) / LIGHT_STEP, 1);
	const float scale = length ? steps / (float)length : 0;
	float sample_diffuse[3][GROUP], sample_highlight[3][GROUP];
	float fraction[GROUP];
	UINT8 step[GROUP];
	struct group s;
	int specular;
	unsigned i, j;

	s.count = steps + 1;
	for (i = 0; i < s.count; ++i) {
		float position = x + first + (float)length * i / steps;
		float distance = 1 / (t->inverse.value + t->inverse.dy * y + t->inverse.dx * position);
		for (j = 0; j < 2; ++j)
			s.weight[j][i] = (t->weight[j].value + t->weight[j].dy * y + t->weight[j].dx * position) * distance;
	}
	specular = light_compute(&s, d, program, t->vertex, sample_diffuse, sample_highlight);
	for (i = 0; i < count; ++i) {
		float position = (g->position[i] - first) * scale;
		step[i] = MIN((int)position, steps - 1);
		fraction[i] = position - step[i];
	}
	for (j = 0; j < 3; ++j) {
		for (i = 0; i < count; ++i)
			diffuse[j][i] = sample_diffuse[j][step[i]] + (sample_diffuse[j][step[i] + 1] - sample_diffuse[j][step[i]]) * fraction[i];
		if (specular)
			for (i = 0; i < count; ++i)
				highlight[j][i] = sample_highlight[j][step[i]] + (sample_highlight[j][step[i] + 1] - sample_highlight[j][step[i]]) * fraction[i];
	}
	return specular;
}

static void group_light(struct group* g, const struct sw_draw* d, unsigned program, const struct triangle* t, float x, float y)
{
	const unsigned count = g->count;
	float diffuse[3][GROUP], highlight[3][GROUP];
	int specular;
	unsigned i, j;

	if (sw.accurate)
		specular = light_compute(g, d, program, t->vertex, diffuse, highlight);
	else if (!t->small)
		specular = light_sample(g, d, program, t, x, y, diffuse, highlight);
	else {
		specular = t->specular;
		for (j = 0; j < 3; ++j) {
			group_value(g, diffuse[j], t->diffuse[j][0], t->diffuse[j][1], t->diffuse[j][2]);
			if (specular)
				group_value(g, highlight[j], t->highlight[j][0], t->highlight[j][1], t->highlight[j][2]);
		}
	}

	for (j = 0; j < 3; ++j) {
		float* restrict c = g->color[j];
		for (i = 0; i < count; ++i)
			c[i] *= diffuse[j][i];
		if (specular)
			for (i = 0; i < count; ++i)
				c[i] += highlight[j][i];
	}
}

static inline UINT32 component(float value)
{
	value = value < 0 ? 0 : value;
	return (int)((value > 1 ? 1 : value) * 255 + 0.5f);
}

/**
 * Write the pixels.
 */
static void group_write(const struct group* g, const struct hikaru_state* state, UINT32* line)
{
	const unsigned program = state->program;
	const unsigned count = g->count;
	UINT32 out[GROUP], last[GROUP];
	unsigned i;

	if (!(program & (HIKARU_DRAW_BLEND | HIKARU_DRAW_FADE))) {
		for (i = 0; i < count; ++i)
			out[i] = 0xff000000 | component(g->color[0][i]) << 16 | component(g->color[1][i]) << 8 | component(g->color[2][i]);
	} else {
		/* the added colors cover nothing, and the mode 3 has them already multiplied */
		const float add = state->blend == 2 ? 0 : 1;
		const float whole = state->blend == 3;
		for (i = 0; i < count; ++i)
			last[i] = line[g->position[i]];
		for (i = 0; i < count; ++i) {
			/* the values are limited before the blend */
			float a = g->alpha[i];
			float scale = (a > whole ? a : whole) * 255;
			float r = g->color[0][i] * scale;
			float green = g->color[1][i] * scale;
			float b = g->color[2][i] * scale;
			float cover = a * add;
			float under;
			r = r < 0 ? 0 : r > 255 ? 255 : r;
			green = green < 0 ? 0 : green > 255 ? 255 : green;
			b = b < 0 ? 0 : b > 255 ? 255 : b;
			cover = cover > 1 ? 1 : cover;
			under = 1 - cover;
			r += (last[i] >> 16 & 0xff) * under + 0.5f;
			green += (last[i] >> 8 & 0xff) * under + 0.5f;
			b += (last[i] & 0xff) * under + 0.5f;
			cover = cover * 255 + (last[i] >> 24) * under + 0.5f;
			out[i] = (UINT32)(int)(cover > 255 ? 255 : cover) << 24 | (int)(r > 255 ? 255 : r) << 16
				| (int)(green > 255 ? 255 : green) << 8 | (int)(b > 255 ? 255 : b);
		}
	}
	for (i = 0; i < count; ++i)
		line[g->position[i]] = out[i];
}

/**
 * Draw some consecutive pixels of a line, not more than a group.
 */
static void group_draw(const struct sw_draw* d, const struct hikaru_state* state, const struct triangle* t, int first, int y, unsigned pixels)
{
	const unsigned program = state->program;
	const float relative_y = y - t->reference_y;
	const float start_x = first - t->reference_x;
	const float start = t->inverse.value + t->inverse.dy * relative_y;
	const float scale = 1 / d->depth_scale;
	float* depth = sw.depth[y] + first;
	float inverse[GROUP], x[GROUP];
	UINT8 keep[GROUP];
	struct group g;
	unsigned count = 0;
	unsigned i, j;

	for (i = 0; i < pixels; ++i) {
		inverse[i] = start + t->inverse.dx * (start_x + i);
		keep[i] = inverse[i] * scale >= depth[i] * DEPTH_TOLERANCE && inverse[i] > 0;
	}
	if (program & HIKARU_DRAW_PATTERN) {
		unsigned pattern = d->pattern[y & 3];
		for (i = 0; i < pixels; ++i)
			keep[i] &= pattern >> ((first + i) & 3) & 1;
	}
	for (i = 0; i < pixels; ++i) {
		g.position[count] = i;
		count += keep[i];
	}
	if (!count)
		return;
	g.count = count;
	for (i = 0; i < count; ++i) {
		x[i] = start_x + g.position[i];
		g.inverse[i] = inverse[g.position[i]];
	}
	for (i = 0; i < count; ++i)
		g.distance[i] = 1 / g.inverse[i];
	for (j = 0; j < 2; ++j) {
		const struct plane* p = &t->weight[j];
		const float value = p->value + p->dy * relative_y;
		for (i = 0; i < count; ++i)
			g.weight[j][i] = (value + p->dx * x[i]) * g.distance[i];
	}

	group_color(&g, d, state, t, x, relative_y);
	if (program & (HIKARU_DRAW_HOLES | HIKARU_DRAW_BLEND)) {
		const float reference = program & HIKARU_DRAW_HOLES ? 0.5f : 1.0f / 255;
		for (i = 0; i < count; ++i)
			keep[i] = g.alpha[i] > reference;
		group_filter(&g, keep);
		if (!g.count)
			return;
	}
	if (program & HIKARU_DRAW_LIT)
		group_light(&g, d, program, t, start_x, relative_y);
	if (program & (HIKARU_DRAW_FOG | HIKARU_DRAW_FADE)) {
		float fog[GROUP];
		for (i = 0; i < g.count; ++i) {
			float f = (g.distance[i] - d->fog[0]) * d->fog[1];
			f = f < 0 ? 0 : f;
			fog[i] = f > 1 ? 1 : f;
		}
		if (program & HIKARU_DRAW_FOG) {
			for (j = 0; j < 3; ++j)
				for (i = 0; i < g.count; ++i)
					g.color[j][i] += (d->fog_color[j] - g.color[j][i]) * fog[i];
		} else {
			for (i = 0; i < g.count; ++i) {
				keep[i] = fog[i] < 1;
				g.alpha[i] = 1 - fog[i];
			}
			group_filter(&g, keep);
		}
	}
	group_write(&g, state, sw.picture[sw.buffer[2]][y] + first);
	if (state->pass == HIKARU_PASS_SOLID)
		for (i = 0; i < g.count; ++i)
			depth[g.position[i]] = g.inverse[i] * scale;
}

/**
 * Draw the lines of a triangle in a band.
 */
static void triangle_draw(const struct sw_draw* d, const struct hikaru_state* state, const struct triangle* t, int min_y, int max_y)
{
	int y;

	for (y = MAX(t->first, min_y); y < MIN(t->last, max_y + 1); ++y) {
		double left = 1e30, right = -1e30;
		int first, last;
		unsigned i;
		for (i = 0; i < t->edges; ++i) {
			const struct edge* e = &t->edge[i];
			double x;
			if (y < e->first || y >= e->last)
				continue;
			x = e->x + (y + 0.5 - e->y) * e->slope;
			left = MIN(left, x);
			right = MAX(right, x);
		}
		first = limit(ceil(left - 0.5), d->min_x, d->max_x);
		last = limit(ceil(right - 0.5), d->min_x, d->max_x);
		for (; first < last; first += GROUP)
			group_draw(d, state, t, first, y, MIN(last - first, GROUP));
	}
}

/*
 * Pictures
 */

/**
 * Prepare the values of the draws.
 */
static void draw_setup(void)
{
	/* the usual ordered dithering */
	static const UINT8 rank[16] = { 0, 4, 1, 5, 6, 2, 7, 3, 1, 5, 0, 4, 7, 3, 6, 2 };
	unsigned i, x, y;

	sw.draw_count = 0;
	HIKARU_RESERVE(&sw, draw, hikaru_work.draw_count);
	sw.draw_count = hikaru_work.draw_count;
	for (i = 0; i < hikaru_work.draw_count; ++i) {
		const struct hikaru_state* state = &hikaru_work.draw[i].state;
		const struct hikaru_viewport* v = &hikaru_work.scene->viewport[state->viewport];
		struct sw_draw* d = &sw.draw[i];

		d->texture = &sw.texture[state->texture];
		d->viewport = v;
		d->min_x = MAX(v->min_x, 0);
		d->min_y = MAX(v->min_y, 0);
		d->max_x = MAX(MIN(v->max_x, HIKARU_WIDTH), d->min_x);
		d->max_y = MAX(MIN(v->max_y, HIKARU_HEIGHT), d->min_y);
		d->near = v->near;
		d->depth_scale = 1 - state->depth_bias * HIKARU_BIAS_SOLID;
		d->lod_bias = state->lod_bias * 0.125f - 0.5f;
		if (state->program & HIKARU_DRAW_LIT) {
			hikaru_draw_ambient(state, d->ambient);
			hikaru_draw_lighting(state, &d->lighting);
		}
		if (state->program & (HIKARU_DRAW_FOG | HIKARU_DRAW_FADE)) {
			hikaru_draw_fog(state, d->fog);
			for (x = 0; x < 3; ++x)
				d->fog_color[x] = v->fog_color[x] * (1.0f / 255);
		}
		if (state->program & HIKARU_DRAW_PATTERN) {
			memset(d->pattern, 0, sizeof(d->pattern));
			for (y = 0; y < 4; ++y)
				for (x = 0; x < 4; ++x) {
					/* the 16 patterns more are mirrored */
					unsigned r = rank[y * 4 + (state->pattern & 16 ? 3 - x : x)];
					if ((r >= (state->pattern & 7)) != ((state->pattern & 8) != 0))
						d->pattern[y] |= 1 << x;
				}
		}
	}
}

/**
 * If a draw can't be done, because its texture is not available.
 */
static int draw_skip(const struct hikaru_state* state)
{
	return (state->program & HIKARU_DRAW_TEXTURE) && !sw.texture[state->texture].texel;
}

/**
 * Draw the scene in some lines of the free picture.
 */
static void scene_band(int min_y, int max_y)
{
	int y;
	unsigned i, j;

	for (y = min_y; y <= max_y; ++y)
		memset(sw.picture[sw.buffer[2]][y], 0, sizeof(sw.picture[0][0]));
	for (i = 0; i < hikaru_work.draw_count; ++i) {
		const struct hikaru_draw* draw = &hikaru_work.draw[i];
		const struct sw_draw* d = &sw.draw[i];

		if (draw->clear)
			for (y = min_y; y <= max_y; ++y)
				memset(sw.depth[y], 0, sizeof(sw.depth[0]));
		for (j = draw->first; j < draw->first + draw->count; j += 3) {
			const INT16* range = &sw.range[j / 3 * 2];
			struct triangle t;
			if (range[0] > max_y || range[1] < min_y)
				continue;
			if (!triangle_setup(d, draw->state.program, hikaru_work.index + j, &t))
				continue;
			if (!sw.accurate && t.small && (draw->state.program & HIKARU_DRAW_LIT))
				triangle_light(d, draw->state.program, &t);
			triangle_draw(d, &draw->state, &t, min_y, max_y);
		}
	}
}

/**
 * Mix some lines of the picture with the one of another scene.
 */
static void blend_band(const UINT32 (*kept)[HIKARU_WIDTH], unsigned factor, int min_y, int max_y)
{
	int x, y;

	for (y = min_y; y <= max_y; ++y) {
		UINT32* restrict out = sw.picture[sw.buffer[2]][y];
		const UINT32* restrict in = kept[y];
		for (x = 0; x < HIKARU_WIDTH; ++x) {
			UINT32 rb = ((out[x] & 0xff00ff) * (256 - factor) + (in[x] & 0xff00ff) * factor + 0x800080) >> 8;
			UINT32 ag = (out[x] >> 8 & 0xff00ff) * (256 - factor) + (in[x] >> 8 & 0xff00ff) * factor + 0x800080;
			out[x] = (rb & 0xff00ff) | (ag & 0xff00ff00);
		}
	}
}

/**
 * Mix a line of the picture with the layers.
 */
static void mix_line(UINT32* restrict out, int y)
{
	const struct hikaru_mix* mix = hikaru_work.mix;
	const UINT32* restrict picture = sw.picture[sw.shown][y];
	const UINT32* restrict input = mix->input >= 0 ? mix->layer[mix->input].pixel + y * HIKARU_WIDTH : 0;
	const unsigned factor = input ? (int)(mix->factor * 256 + 0.5f) : 0;
	const UINT32 clear[4] = { mix->clear[2], mix->clear[1], mix->clear[0], mix->clear[3] };
	int x, above, i, j;

	memset(out, 0, HIKARU_WIDTH * sizeof(UINT32));
	for (above = 0; above < 2; ++above) {
		/* the first layer is over the second one */
		for (i = 1; i >= 0; --i) {
			const UINT32* restrict layer = mix->layer[i].pixel + y * HIKARU_WIDTH;
			if (!mix->layer[i].shown || mix->layer[i].above != above)
				continue;
			for (x = 0; x < HIKARU_WIDTH; ++x)
				out[x] = layer[x] ? layer[x] & 0xffffff : out[x];
		}
		if (above)
			continue;
		for (x = 0; x < HIKARU_WIDTH; ++x) {
			UINT32 p = picture[x];
			UINT32 under, cover, result;
			if (factor) {
				UINT32 l = input[x] | 0xff000000;
				p = (((p & 0xff00ff) * (256 - factor) + (l & 0xff00ff) * factor + 0x800080) >> 8 & 0xff00ff)
					| (((p >> 8 & 0xff00ff) * (256 - factor) + (l >> 8 & 0xff00ff) * factor + 0x800080) & 0xff00ff00);
			}
			under = 255 - (p >> 24);
			cover = (p >> 24) + under * clear[3] / 255;
			result = 0;
			for (j = 0; j < 3; ++j) {
				UINT32 c = (p >> j * 8 & 0xff) + (under * clear[j] + 127) / 255;
				if (!mix->solid && !cover)
					c += out[x] >> j * 8 & 0xff;
				result |= MIN(c, 255) << j * 8;
			}
			out[x] = result;
		}
	}
}

void hikaru_sw_draw(mame_bitmap* bitmap, int accurate)
{
	int scene_changed = hikaru_work.scene_changed;
	unsigned buffer = 0;
	unsigned kept = 0;
	unsigned factor = 0;
	int count = 1;
	int i;

	texture_run();
	sw.accurate = accurate;
	if (scene_changed) {
		int triangles = hikaru_work.index_count / 3;
		draw_setup();
		factor = hikaru_scene_blend(hikaru_work.scene, &buffer, &kept);
		sw.range_count = 0;
		HIKARU_RESERVE(&sw, range, triangles * 2);
		sw.range_count = triangles * 2;
#ifdef _OPENMP
#pragma omp parallel for schedule(dynamic, 16)
#endif
		for (i = 0; i < (int)hikaru_work.draw_count; ++i) {
			const struct hikaru_draw* draw = &hikaru_work.draw[i];
			int skip = draw_skip(&draw->state);
			unsigned j;
			for (j = draw->first; j < draw->first + draw->count; j += 3) {
				INT16* range = &sw.range[j / 3 * 2];
				if (skip) {
					range[0] = 1;
					range[1] = 0;
				} else
					triangle_range(&sw.draw[i], hikaru_work.index + j, range);
			}
		}
		sw.shown = sw.buffer[2];
	}

#ifdef _OPENMP
	/* more bands than threads, as the polygons aren't distributed uniformly */
	if (omp_get_max_threads() > 1)
		count = MIN(omp_get_max_threads() * 6, BAND_MAX);
#pragma omp parallel for schedule(dynamic)
#endif
	for (i = 0; i < count; ++i) {
		int min_y = HIKARU_HEIGHT * i / count;
		int max_y = HIKARU_HEIGHT * (i + 1) / count - 1;
		int y;
		if (scene_changed) {
			scene_band(min_y, max_y);
			if (factor)
				blend_band(sw.picture[sw.buffer[kept]], factor, min_y, max_y);
		}
		for (y = min_y; y <= max_y; ++y)
			mix_line((UINT32*)bitmap->line[y], y);
	}

	if (scene_changed) {
		sw.buffer[2] = sw.buffer[buffer];
		sw.buffer[buffer] = sw.shown;
	}
	hikaru_work.scene_changed = hikaru_work.mix_changed = 0;
}

void hikaru_sw_start(void)
{
	unsigned i;

	hikaru_sw_stop();
	hikaru_draw_start();
	memset(sw.picture, 0, sizeof(sw.picture));
	for (i = 0; i < 3; ++i)
		sw.buffer[i] = i;
	sw.shown = 0;
}

void hikaru_sw_stop(void)
{
	unsigned i;

	osd_async_drain();
	for (i = 0; i < HIKARU_TEXTURE_MAX; ++i) {
		free(sw.texture[i].texel);
		sw.texture[i].texel = 0;
	}
}

