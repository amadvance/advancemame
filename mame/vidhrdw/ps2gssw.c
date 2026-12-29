// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * Software renderer of the PlayStation 2 graphics synthesizer.
 *
 * The primitives are collected in a batch, that is drawn by many threads, each one
 * working in different bands of lines. In a band the primitives are drawn in the
 * original order, and then the result is always the same of a sequential drawing.
 *
 * The games use the same memory for the frame buffers, for the depth buffers and for the
 * textures. The pages used by the batch are tracked, and a primitive that reads something
 * written by the batch, or that writes something read by it, closes the batch.
 *
 * The pixels are processed in groups of four, aligned in the frame buffer. In the formats
 * with 32 bits such group is always made by two couples of adjacent pixels.
 *
 * The primitives are drawn in rows. Usually they are the lines of the buffers, but in the
 * interlaced modes there are two rows for each line, the second one in the other bank of
 * the memory.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator.
 */

#include "driver.h"
#include "ps2gs.h"
#include "ps2simd.h"

#include <math.h>
#ifdef _OPENMP
#include <omp.h>
#endif

#define ALWAYS_INLINE static inline __attribute__((always_inline))

#define ATTRIBUTES 9 /* z, rgba, fog, s, t, q */

/**
 * Primitive ready to be drawn.
 */
struct gs_prim {
	struct gs_state* d;
	struct gs_vertex v[3]; /* the ones of the triangles are sorted from the top */
	UINT32 type;
	UINT32 color; /* index of the vertex with the color of the flat primitives */
	int middle_left;
	INT32 x0; /* only for the sprites */
	INT32 x1;
	double base[ATTRIBUTES]; /* at the first vertex */
	double gx[ATTRIBUTES]; /* for pixel */
	double gy[ATTRIBUTES];
	int drawn; /* the texture was drawn, and it has also the rows of the second bank */
	double bias; /* correction of the texture lines, to always have the same rows */
	int same; /* the texture has the same lines of the primitive, 1 if it's in the same order, -1 if in the opposite one */
};

#define PRIM_MAX 4096
#define STATE_MAX 512
#define CLUT_MAX 256
#define TARGET_MAX 8

/* primitives with fewer pixels don't need the other threads */
#define PARALLEL_MIN 3000

/**
 * Frame and depth buffers written by the batch.
 */
struct gs_target {
	struct gs_surface frame;
	struct gs_surface depth;
	int depth_used;
	struct gs_pages pages;
};

static struct {
	struct gs_prim* prim;
	INT16(*range)[2]; /* rows of each primitive, the last one is not included */
	UINT32 count;
	UINT32 id;
	UINT32 states; /* used by the batch */
	UINT32 cluts;
	INT32 min_y; /* in rows */
	INT32 max_y;
	UINT32 pixels;
	UINT32 target_count;
	struct gs_target target[TARGET_MAX];
	struct gs_pages written;
	struct gs_pages read; /* by the textures */
} batch;

int gs_double;

/**
 * Pages with something drawn, in the colors and in the alpha. The others are the same in
 * the two banks.
 */
static struct gs_pages drawn_color;
static struct gs_pages drawn_alpha;

static struct {
	struct gs_state* state;
	UINT32 state_index;
	UINT32(*clut)[256];
	UINT32 clut_index;
} pool;

/*
 * Pixels.
 */

/**
 * Attributes interpolated in a line. The start values are at the first pixel.
 */
struct gs_span {
	const UINT32* source; /* bank of the texture, or 0 to use the rows of both */
	INT64 z, dz; /* 16 bits of fraction */
	INT32 color[4], dcolor[4]; /* 16 bits of fraction */
	INT32 fog, dfog;
	float s, ds; /* in 1/16 of texel, before the division */
	float t, dt;
	float q, dq;
};

ALWAYS_INLINE v4u expand16(v4u c)
{
	return ((c & 0x1f) << 3) | ((c & 0x3e0) << 6) | ((c & 0x7c00) << 9) | ((c & 0x8000) << 16);
}

ALWAYS_INLINE v4u reduce16(v4u c)
{
	return ((c >> 3) & 0x1f) | ((c >> 6) & 0x3e0) | ((c >> 9) & 0x7c00) | ((c >> 16) & 0x8000);
}

/**
 * Convert the texels read from the memory in 32 bits.
 */
ALWAYS_INLINE v4u texel_convert(const struct gs_texture* t, UINT32 psm, v4u c)
{
	if (psm == PSMCT24) {
		c &= 0xffffff;
		if (t->aem)
			return c | ((v4u)(c != 0) & (t->ta0 << 24));
		return c | (t->ta0 << 24);
	}
	if (psm == PSMCT16) {
		v4u rgb = expand16(c) & 0xffffff;
		v4u opaque = (v4u)((c & 0x8000) != 0);
		v4u alpha = (v4u)v4i_set(t->ta0 << 24);
		if (t->aem)
			alpha &= (v4u)(rgb != 0);
		return rgb | (opaque & (t->ta1 << 24)) | (~opaque & alpha);
	}

	return c;
}

ALWAYS_INLINE UINT32 texel_read(const UINT32* memory, const struct gs_texture* t, UINT32 psm, UINT32 offset)
{
	switch (psm) {
	case PSMCT16 : return MEM16(memory)[offset];
	case PSMT8 : return t->clut[MEM8(memory)[offset]];
	case PSMT4 : return t->clut[(MEM8(memory)[offset >> 1] >> ((offset & 1) * 4)) & 0xf];
	case PSMT8H : return t->clut[MEM32(memory)[offset] >> 24];
	case PSMT4HL : return t->clut[(MEM32(memory)[offset] >> 24) & 0xf];
	case PSMT4HH : return t->clut[MEM32(memory)[offset] >> 28];
	default : return MEM32(memory)[offset];
	}
}

ALWAYS_INLINE v4i wrap(const struct gs_wrap* w, v4i value)
{
	value = v4i_max(v4i_min(value, v4i_set(w->high)), v4i_set(w->low));
	return (value & w->and_mask) | w->or_mask;
}

/**
 * Get the line and the bank of a row of a texture drawn.
 */
ALWAYS_INLINE v4i wrap_row(const struct gs_wrap* w, v4i row, v4i* bank)
{
	v4i line = row >> 1;

	/* the limits are the first row and the last row */
	*bank = ((row & 1) | ((v4i)(line > w->high) & 1)) & ~(v4i)(line < w->low);

	return wrap(w, line);
}

/**
 * Sample a level of the texture. The coordinates are in 1/16 of texel.
 *
 * \param source Bank of the texture, or 0 to use the rows of both.
 */
ALWAYS_INLINE v4u texture_sample(const UINT32* source, const struct gs_texture* t, UINT32 level, v4i u, v4i v, UINT32 psm, int linear)
{
	const struct gs_surface* s = &t->level[level];
	const UINT32* column = s->layout->x;
	const UINT32 mask = s->mask;
	union {
		v4i v;
		UINT32 w[4];
	} x0, y0, x1, y1, b0, b1;
	const UINT32* m0[4];
	const UINT32* m1[4];
	v4u c00, c01, c10, c11;
	v4i fu, fv;
	v8u a, b, wu, wv;
	v8i low, high;
	int n;

#define TEXEL(m, x, y) texel_read(m, t, psm, (surface_line(s, y) + (column[(x) & 2047] ^ surface_y(s, y))) & mask)
#define TEXELS(x, y) texel_convert(t, psm, (v4u) { TEXEL(m0[0], x.w[0], y.w[0]), TEXEL(m0[1], x.w[1], y.w[1]), TEXEL(m0[2], x.w[2], y.w[2]), TEXEL(m0[3], x.w[3], y.w[3]) })

	if (linear)
		u -= 8;
	x0.v = wrap(&t->wrap_u[level], u >> 4);
	if (source) {
		if (linear)
			v -= 8;
		y0.v = wrap(&t->wrap_v[level], v >> 4);
		for (n = 0; n < 4; ++n)
			m0[n] = source;
	} else {
		/* the center of the first row is the center of the line */
		v = v * 2 - (linear ? 16 : 8);
		y0.v = wrap_row(&t->wrap_v[level], v >> 4, &b0.v);
		for (n = 0; n < 4; ++n)
			m0[n] = GS_BANK(b0.w[n]);
	}
	if (!linear)
		return TEXELS(x0, y0);

	fu = u & 0xf;
	fv = v & 0xf;
	/* without a fraction there is nothing to filter */
	if (!v4i_any(fu | fv))
		return TEXELS(x0, y0);

	x1.v = wrap(&t->wrap_u[level], (u >> 4) + 1);
	if (source) {
		y1.v = wrap(&t->wrap_v[level], (v >> 4) + 1);
		for (n = 0; n < 4; ++n)
			m1[n] = source;
	} else {
		y1.v = wrap_row(&t->wrap_v[level], (v >> 4) + 1, &b1.v);
		for (n = 0; n < 4; ++n)
			m1[n] = GS_BANK(b1.w[n]);
	}
	{
		/* start of each line, and position inside the page */
		UINT32 l0[4], l1[4], p0[4], p1[4];
		UINT32 t00[4], t01[4], t10[4], t11[4];
		for (n = 0; n < 4; ++n) {
			l0[n] = surface_line(s, y0.w[n]);
			p0[n] = surface_y(s, y0.w[n]);
			l1[n] = surface_line(s, y1.w[n]);
			p1[n] = surface_y(s, y1.w[n]);
		}
		for (n = 0; n < 4; ++n) {
			UINT32 left = column[x0.w[n] & 2047];
			UINT32 right = column[x1.w[n] & 2047];
			t00[n] = texel_read(m0[n], t, psm, (l0[n] + (left ^ p0[n])) & mask);
			t01[n] = texel_read(m0[n], t, psm, (l0[n] + (right ^ p0[n])) & mask);
			t10[n] = texel_read(m1[n], t, psm, (l1[n] + (left ^ p1[n])) & mask);
			t11[n] = texel_read(m1[n], t, psm, (l1[n] + (right ^ p1[n])) & mask);
		}
		c00 = texel_convert(t, psm, (v4u) { t00[0], t00[1], t00[2], t00[3] });
		c01 = texel_convert(t, psm, (v4u) { t01[0], t01[1], t01[2], t01[3] });
		c10 = texel_convert(t, psm, (v4u) { t10[0], t10[1], t10[2], t10[3] });
		c11 = texel_convert(t, psm, (v4u) { t11[0], t11[1], t11[2], t11[3] });
	}
#undef TEXEL
#undef TEXELS

	/* the sum of the weights is 256, and the products need 16 bits */
#define FILTER(result, expand, spread) \
	wu = (v8u)spread(fu); \
	wv = (v8u)spread(fv); \
	a = (v8u)expand(c00) * (16 - wu) + (v8u)expand(c01) * wu; \
	b = (v8u)expand(c10) * (16 - wu) + (v8u)expand(c11) * wu; \
	result = (v8i)((a * (16 - wv) + b * wv) >> 8)

	FILTER(low, pixel_low, color_low);
	FILTER(high, pixel_high, color_high);
#undef FILTER

	return pixel_pack(low, high);
}

/**
 * Sample a level with any format.
 */
static v4u texture_level(const UINT32* source, const struct gs_texture* t, UINT32 level, int linear, v4i u, v4i v)
{
	u >>= level;
	v >>= level;

#define SAMPLE_LEVEL(source, psm) (linear ? texture_sample(source, t, level, u, v, psm, 1) : texture_sample(source, t, level, u, v, psm, 0))
#define SAMPLE(psm) (source ? SAMPLE_LEVEL(source, psm) : SAMPLE_LEVEL(0, psm))
	switch (t->level[0].psm) {
	case PSMCT24 :
	case PSMZ24 : return SAMPLE(PSMCT24);
	case PSMCT16 :
	case PSMCT16S :
	case PSMZ16 :
	case PSMZ16S : return SAMPLE(PSMCT16);
	case PSMT8 : return SAMPLE(PSMT8);
	case PSMT4 : return SAMPLE(PSMT4);
	case PSMT8H : return SAMPLE(PSMT8H);
	case PSMT4HL : return SAMPLE(PSMT4HL);
	case PSMT4HH : return SAMPLE(PSMT4HH);
	default : return SAMPLE(PSMCT32);
	}
#undef SAMPLE
#undef SAMPLE_LEVEL
}

/**
 * Sample the texture with the level of detail of each pixel.
 */
static v4u texture_mip(const UINT32* source, const struct gs_texture* t, v4i u, v4i v, v4f q, v4i mask)
{
	union {
		v4i v;
		INT32 w[4];
	} lod, left;
	v4u result = { 0, 0, 0, 0 };
	int n;

	if (t->lod_fixed)
		lod.v = v4i_set(t->lod_k);
	else
		/* logarithm of the inverse, with a linear approximation of the fraction */
		lod.v = (((127 << 4) - (((v4i)q & 0x7fffffff) >> 19)) << (INT32)t->lod_l) + t->lod_k;

	if (t->mip) {
		v4i value = v4i_min(lod.v, v4i_set(t->level_max << 4));
		/* only the linear filter uses the fraction */
		if (!t->mip_linear)
			value = (value + 8) & ~0xf;
		lod.v = v4i_select(lod.v <= 0, v4i_set(-1), value);
	} else {
		lod.v = lod.v <= 0;
	}

	left.v = mask;
	for (n = 0; n < 4; ++n) {
		INT32 value = lod.w[n];
		v4i same;
		v4u texel;

		if (!left.w[n])
			continue;
		same = (lod.v == value) & left.v;
		left.v &= ~same;

		if (value < 0) {
			texel = texture_level(source, t, 0, t->mag_linear, u, v);
		} else {
			INT32 fraction = value & 0xf;
			texel = texture_level(source, t, value >> 4, t->min_linear, u, v);
			if (fraction) {
				v4u next = texture_level(source, t, (value >> 4) + 1, t->min_linear, u, v);
				v8i low = pixel_low(texel) * v8i_set(16 - fraction) + pixel_low(next) * v8i_set(fraction);
				v8i high = pixel_high(texel) * v8i_set(16 - fraction) + pixel_high(next) * v8i_set(fraction);
				texel = pixel_pack(low >> 4, high >> 4);
			}
		}
		result |= texel & (v4u)same;
	}

	return result;
}

ALWAYS_INLINE v4i alpha_pass(UINT32 test, v4i a, INT32 ref)
{
	switch (test) {
	case 0 : return v4i_set(0);
	case 2 : return a < ref;
	case 3 : return a <= ref;
	case 4 : return a == ref;
	case 5 : return a >= ref;
	case 6 : return a > ref;
	case 7 : return a != ref;
	default : return v4i_set(-1);
	}
}

ALWAYS_INLINE v4u load_pairs(const UINT32* memory, UINT32 offset)
{
	return (v4u)(v2u) { *(const gs_pair*)&MEM32(memory)[offset], *(const gs_pair*)&MEM32(memory)[offset + 4] };
}

ALWAYS_INLINE void store_pairs(UINT32* memory, UINT32 offset, v4u value)
{
	v2u pair = (v2u)value;

	*(gs_pair*)&MEM32(memory)[offset] = pair[0];
	*(gs_pair*)&MEM32(memory)[offset + 4] = pair[1];
}

/* the even pixels of 16 bits have these distances */
ALWAYS_INLINE v4u load_words(const UINT32* memory, UINT32 offset)
{
	const UINT16* m = &((const UINT16*)memory)[offset];

	return (v4u) { m[0], m[2], m[8], m[10] };
}

ALWAYS_INLINE void store_words(UINT32* memory, UINT32 offset, v4u value)
{
	UINT16* m = &MEM16(memory)[offset];

	m[0] = value[0];
	m[2] = value[1];
	m[8] = value[2];
	m[10] = value[3];
}

/**
 * Draw the pixels of a row in the range [x0, x1). The range is already clipped.
 */
static void draw_span(const struct gs_state* d, const struct gs_span* p, INT32 row, INT32 x0, INT32 x1)
{
	UINT32* memory = GS_BANK(row & gs_double);
	const INT32 y = row >> gs_double;
	const v8i alpha_lane = { 0, 0, 0, -1, 0, 0, 0, -1 };
	const v4f lane = { 0, 1, 2, 3 };
	const struct gs_texture* t = &d->texture;
	const UINT32 frame_line = surface_line(&d->frame, y);
	const UINT32 frame_y = surface_y(&d->frame, y);
	const UINT32 depth_line = surface_line(&d->depth, y);
	const UINT32 depth_y = surface_y(&d->depth, y);
	const int need_depth = d->depth_test >= 2 || d->depth_write;
	const int frame16 = d->frame_bits == 16;
	const int depth16 = d->depth_bits == 16;
	const int start = (x0 & ~3) - x0; /* from the first pixel */
	const int affine = d->texture_mode == TEX_UV || (p->dq == 0 && p->q == 1);
	v4i color[4], color_step[4];
	v4i fog = v4i_set(0), fog_step = v4i_set(0);
	v8i fog_low = v8i_set(0);
	v2u z_low = { 0, 0 }, z_high = { 0, 0 }, z_step = { 0, 0 };
	int z_clamp = 0;
	INT32 x;
	int n;

	/* the colors of each pixel are together */
	for (n = 0; n < 4; ++n) {
		color[0][n] = p->color[n] + start * p->dcolor[n];
		color_step[0][n] = p->dcolor[n] * 4;
	}
	for (n = 1; n < 4; ++n) {
		color[n] = color[n - 1] + (v4i) { p->dcolor[0], p->dcolor[1], p->dcolor[2], p->dcolor[3] };
		color_step[n] = color_step[0];
	}

	if (d->fog) {
		for (n = 0; n < 4; ++n)
			fog[n] = p->fog + (start + n) * p->dfog;
		fog_step = v4i_set(p->dfog * 4);
		for (n = 0; n < 3; ++n)
			fog_low[n] = fog_low[n + 4] = (d->fog_color >> (n * 8)) & 0xff;
	}

	if (need_depth) {
		INT64 first = p->z >> 16;
		INT64 last = (p->z + (x1 - x0 - 1) * p->dz) >> 16;
		INT64 limit = d->depth_max;
		INT64 z = p->z + start * p->dz;
		/* the value is linear, and it's enough to check the ends */
		z_clamp = first < 0 || last < 0 || first > limit || last > limit;
		z_low = (v2u) { z, z + p->dz };
		z_high = (v2u) { z + 2 * p->dz, z + 3 * p->dz };
		z_step = (v2u) { 4 * p->dz, 4 * p->dz };
	}

	for (x = x0 & ~3; x < x1; x += 4) {
		v4i mask, z_mask;
		v4u z = { 0, 0, 0, 0 }, z_old = { 0, 0, 0, 0 };
		v4u old, dest, pixel;
		v8i low, high;
		UINT32 frame_offset, depth_offset = 0;

		mask = (v4i) { x, x + 1, x + 2, x + 3 };
		mask = (mask >= x0) & (mask < x1);

		if (need_depth) {
			if (!z_clamp) {
				z = (v4u)V4I_SHUFFLE(z_low >> 16, z_high >> 16, 0, 2, 4, 6);
			} else {
				for (n = 0; n < 4; ++n) {
					INT64 value = (p->z + (x - x0 + n) * p->dz) >> 16;
					z[n] = value < 0 ? 0 : value > d->depth_max ? d->depth_max : value;
				}
			}
			z_low += z_step;
			z_high += z_step;

			depth_offset = (depth_line + (d->depth.layout->x[x] ^ depth_y)) & d->depth.mask;
			z_old = depth16 ? load_words(memory, depth_offset) : load_pairs(memory, depth_offset);
			if (d->depth_test == 2)
				mask &= (v4i)(z >= (z_old & d->depth_max));
			else if (d->depth_test == 3)
				mask &= (v4i)(z > (z_old & d->depth_max));
		}

		frame_offset = (frame_line + (d->frame.layout->x[x] ^ frame_y)) & d->frame.mask;
		if (frame16) {
			old = load_words(memory, frame_offset);
			dest = expand16(old);
		} else {
			old = load_pairs(memory, frame_offset);
			dest = d->frame_bits == 24 ? (old & 0xffffff) | 0x80000000 : old;
		}
		if (d->date && d->frame_bits != 24)
			mask &= ((v4i)dest >> 31) == -(INT32)d->datm;

		if (!v4i_any(mask))
			goto next;

		low = color_pack(color[0] >> 16, color[1] >> 16);
		high = color_pack(color[2] >> 16, color[3] >> 16);
		low = v8i_min(v8i_max(low, v8i_set(0)), v8i_set(255));
		high = v8i_min(v8i_max(high, v8i_set(0)), v8i_set(255));

		if (d->texture_mode != TEX_NONE) {
			v4f k = lane + (float)(x - x0);
			v4f s = p->s + k * p->ds;
			v4f r = p->t + k * p->dt;
			v4f q = v4f_set(1);
			v4i u, v;
			v4u texel;
			v8i texel_low, texel_high, color_l, color_h;

			if (!affine) {
				v4f w;
				q = p->q + k * p->dq;
				w = 1.0f / q;
				s *= w;
				r *= w;
			}
			/* limits to avoid an overflow in the conversion, also for the NaN */
			u = v4f_floor(v4f_limit(s, 100000000.0f));
			v = v4f_floor(v4f_limit(r, 100000000.0f));

			if (!t->lod_used)
				texel = texture_level(p->source, t, 0, t->mag_linear, u, v);
			else
				texel = texture_mip(p->source, t, u, v, q, mask);
			texel_low = pixel_low(texel);
			texel_high = pixel_high(texel);

			switch (t->function) {
			case 0 : /* modulate */
				color_l = v8i_min(color_modulate(low, texel_low), v8i_set(255));
				color_h = v8i_min(color_modulate(high, texel_high), v8i_set(255));
				break;
			case 1 : /* decal */
				color_l = texel_low;
				color_h = texel_high;
				break;
			default : /* highlight */
				color_l = v8i_min(color_modulate(low, texel_low) + color_alpha(low), v8i_set(255));
				color_h = v8i_min(color_modulate(high, texel_high) + color_alpha(high), v8i_set(255));
				if (t->function == 2) {
					texel_low = v8i_min(texel_low + low, v8i_set(255));
					texel_high = v8i_min(texel_high + high, v8i_set(255));
				}
				color_l = v8i_select(alpha_lane, texel_low, color_l);
				color_h = v8i_select(alpha_lane, texel_high, color_h);
				break;
			}
			if (t->alpha) {
				low = color_l;
				high = color_h;
			} else {
				low = v8i_select(alpha_lane, low, color_l);
				high = v8i_select(alpha_lane, high, color_h);
			}
		}

		if (d->fog) {
			v4i f = v4i_max(v4i_min(fog >> 16, v4i_set(255)), v4i_set(0));
			v8i fl = color_low(f);
			v8i fh = color_high(f);
			fl = (v8i)(((v8u)fl * (v8u)low + (v8u)(255 - fl) * (v8u)fog_low) >> 8);
			fh = (v8i)(((v8u)fh * (v8u)high + (v8u)(255 - fh) * (v8u)fog_low) >> 8);
			low = v8i_select(alpha_lane, low, fl);
			high = v8i_select(alpha_lane, high, fh);
		}

		z_mask = mask;
		if (d->alpha_test != 1) {
			v4i a = V4I_SHUFFLE(low, high, 1, 3, 5, 7) >> 16;
			v4i pass = alpha_pass(d->alpha_test, a, d->alpha_ref);

			switch (d->alpha_fail) {
			case 0 :
				mask &= pass;
				z_mask &= pass;
				if (!v4i_any(mask))
					goto next;
				break;
			case 1 : /* only the frame buffer */
				z_mask &= pass;
				break;
			case 2 : /* only the depth buffer */
				mask &= pass;
				break;
			default : /* only the color */
				z_mask &= pass;
				if (d->frame_bits == 32)
					mask &= pass | 0x00ffffff;
				break;
			}
		}

		if (d->blend) {
			v8i source_low[4], source_high[4]; /* source, destination and zero */
			v8i factor_low, factor_high, result_low, result_high;

			source_low[0] = low;
			source_high[0] = high;
			source_low[1] = pixel_low(dest);
			source_high[1] = pixel_high(dest);
			source_low[2] = source_low[3] = v8i_set(0);
			source_high[2] = source_high[3] = v8i_set(0);
			switch (d->blend_c) {
			case 0 :
			case 1 :
				factor_low = color_alpha(source_low[d->blend_c]);
				factor_high = color_alpha(source_high[d->blend_c]);
				break;
			default :
				factor_low = factor_high = v8i_set(d->blend_fix);
				break;
			}
			result_low = color_scale(source_low[d->blend_a] - source_low[d->blend_b], factor_low) + source_low[d->blend_d];
			result_high = color_scale(source_high[d->blend_a] - source_high[d->blend_b], factor_high) + source_high[d->blend_d];
			if (d->pabe) {
				result_low = v8i_select(color_alpha(low) >= 0x80, result_low, low);
				result_high = v8i_select(color_alpha(high) >= 0x80, result_high, high);
			}
			low = v8i_select(alpha_lane, low, result_low);
			high = v8i_select(alpha_lane, high, result_high);
		}
		if (d->dither) {
			const INT8* m = d->dither_matrix[y & 3];
			low += (v8i) { m[0], m[0], m[0], 0, m[1], m[1], m[1], 0 };
			high += (v8i) { m[2], m[2], m[2], 0, m[3], m[3], m[3], 0 };
		}
		if (!d->clamp) {
			low &= 0xff;
			high &= 0xff;
		}

		pixel = pixel_pack(low, high) | (d->fba << 24);
		mask &= v4i_set(d->frame_mask);
		if (frame16) {
			v4u m = reduce16((v4u)mask);
			store_words(memory, frame_offset, (old & ~m) | (reduce16(pixel) & m));
		} else {
			store_pairs(memory, frame_offset, (old & ~(v4u)mask) | (pixel & (v4u)mask));
		}

		if (d->depth_write) {
			z_mask &= v4i_set(d->depth_max);
			z = (z_old & ~(v4u)z_mask) | (z & (v4u)z_mask);
			if (depth16)
				store_words(memory, depth_offset, z);
			else
				store_pairs(memory, depth_offset, z);
		}

next:
		for (n = 0; n < 4; ++n)
			color[n] += color_step[n];
		fog += fog_step;
	}
}

/*
 * Primitives.
 */

static inline float to_float(UINT32 w)
{
	union {
		UINT32 w;
		float f;
	} value;

	/* the infinities and the NaN don't exist */
	if ((w & 0x7f800000) == 0x7f800000)
		w = (w & 0x80000000) | 0x7f7fffff;
	value.w = w;

	return value.f;
}

/**
 * Get the texture coordinates of a vertex, in 1/16 of texel.
 */
static void vertex_texture(const struct gs_state* d, const struct gs_vertex* v, double* s, double* t, double* q)
{
	if (d->texture_mode == TEX_UV) {
		*s = v->uv & 0x3fff;
		*t = (v->uv >> 16) & 0x3fff;
		*q = 1;
	} else {
		*s = (double)to_float(v->s) * (16 << d->texture.width_log);
		*t = (double)to_float(v->t) * (16 << d->texture.height_log);
		*q = to_float(v->q);
	}
}

/**
 * Round up to the next pixel, from a 12.4 coordinate.
 */
static inline INT32 pixel_ceil(INT32 value)
{
	return (value + 15) >> 4;
}

/**
 * Position of a row, in a 12.4 coordinate.
 */
static inline INT32 row_position(INT32 row)
{
	return row * (16 >> gs_double);
}

/**
 * Round up to the next row, from a 12.4 coordinate.
 */
static inline INT32 row_ceil(INT32 value)
{
	return pixel_ceil(value << gs_double);
}

static inline INT32 ceil_divide(INT64 a, INT64 b)
{
	/* the divisor is always positive */
	return a > 0 ? (a + b - 1) / b : -(-a / b);
}

static void vertex_attributes(const struct gs_state* d, const struct gs_vertex* v, double* a)
{
	int n;

	a[0] = MIN(v->z, d->depth_max);
	for (n = 0; n < 4; ++n)
		a[1 + n] = (v->color >> (n * 8)) & 0xff;
	a[5] = v->fog;
	if (d->texture_mode != TEX_NONE)
		vertex_texture(d, v, &a[6], &a[7], &a[8]);
	else
		a[6] = a[7] = a[8] = 0;
}

/**
 * Prepare the interpolation, from the value and the horizontal gradient.
 */
static void span_set(struct gs_span* p, const double* a, const double* dx)
{
	int n;

	p->z = (INT64)(a[0] * 65536.0);
	p->dz = (INT64)(dx[0] * 65536.0);
	for (n = 0; n < 4; ++n) {
		p->color[n] = (INT32)(a[1 + n] * 65536.0);
		p->dcolor[n] = (INT32)(dx[1 + n] * 65536.0);
	}
	p->fog = (INT32)(a[5] * 65536.0);
	p->dfog = (INT32)(dx[5] * 65536.0);
	p->s = a[6];
	p->ds = dx[6];
	p->t = a[7];
	p->dt = dx[7];
	p->q = a[8];
	p->dq = dx[8];
}

/**
 * Check if the lines of the texture are the ones of the primitive. Its two rows are
 * then copied from the ones of the texture, or from its only line, without depending on which
 * point of the texels is used by the game.
 */
static void prim_same(struct gs_prim* p)
{
	double step, line;

	p->same = 0;
	p->bias = 0;
	if (p->type < 3 || p->d->texture_mode == TEX_NONE)
		return;
	if (p->gx[7] || p->gx[8] || p->gy[8] || !p->base[8])
		return;

	/* lines of the texture for each line of the primitive */
	step = p->gy[7] / (16 * p->base[8]);
	if (fabs(step) > 0.99 && fabs(step) < 1.01)
		p->same = step > 0 ? 1 : -1;

	/* the games use either the border or the center of the texels, and the rows need the center */
	line = p->base[7] / (16 * p->base[8]);
	if (line - floor(line) < 0.25)
		p->bias = 4 * p->base[8];
}

/**
 * Compute the gradients.
 */
static void prim_setup(struct gs_prim* p)
{
	const struct gs_state* d = p->d;
	const struct gs_vertex* v = p->v;
	double a[3][ATTRIBUTES];
	int n;

	if (p->type >= 3 && p->type <= 5) {
		double x1 = v[1].x - v[0].x;
		double y1 = v[1].y - v[0].y;
		double x2 = v[2].x - v[0].x;
		double y2 = v[2].y - v[0].y;
		double scale = 16 / (x1 * y2 - x2 * y1);

		for (n = 0; n < 3; ++n)
			vertex_attributes(d, &v[n], a[n]);
		if (!d->gouraud) {
			for (n = 1; n < 5; ++n)
				a[0][n] = a[1][n] = a[2][n] = a[p->color][n];
		}
		for (n = 0; n < ATTRIBUTES; ++n) {
			double d1 = a[1][n] - a[0][n];
			double d2 = a[2][n] - a[0][n];
			p->base[n] = a[0][n];
			p->gx[n] = (d1 * y2 - d2 * y1) * scale;
			p->gy[n] = (d2 * x1 - d1 * x2) * scale;
		}
	} else if (p->type == 6) {
		vertex_attributes(d, &v[0], a[0]);
		vertex_attributes(d, &v[1], a[1]);
		/* all the other attributes are the ones of the last vertex */
		for (n = 0; n < ATTRIBUTES; ++n) {
			p->base[n] = a[1][n];
			p->gx[n] = 0;
			p->gy[n] = 0;
		}
		if (d->texture_mode != TEX_NONE) {
			for (n = 0; n < 2; ++n) {
				/* the perspective is not supported */
				double q = a[n][8] ? a[n][8] : 1;
				a[n][6] /= q;
				a[n][7] /= q;
			}
			p->base[6] = a[0][6];
			p->base[7] = a[0][7];
			p->base[8] = 1;
			p->gx[6] = (a[1][6] - a[0][6]) * 16 / (v[1].x - v[0].x);
			p->gy[7] = (a[1][7] - a[0][7]) * 16 / (v[1].y - v[0].y);
		}
	} else {
		/* the gradient is along the line */
		vertex_attributes(d, &v[0], a[0]);
		vertex_attributes(d, &v[p->type ? 1 : 0], a[1]);
		if (!d->gouraud)
			for (n = 1; n < 5; ++n)
				a[0][n] = a[1][n];
		for (n = 0; n < ATTRIBUTES; ++n) {
			p->base[n] = a[0][n];
			p->gx[n] = 0;
			p->gy[n] = a[1][n] - a[0][n];
		}
	}
	if (gs_double)
		prim_same(p);
}

/**
 * Select the rows of the texture for a row of the primitive.
 *
 * \param value Attributes in the row.
 */
static const UINT32* prim_source(const struct gs_prim* p, INT32 row, double* value)
{
	if (!gs_double)
		return gs_memory;
	if (p->same) {
		if (row & 1)
			value[7] -= p->gy[7] / 2;
		return p->drawn ? GS_BANK((row & 1) ^ (p->same < 0)) : gs_memory;
	}

	if (!p->drawn)
		return gs_memory;
	value[7] += p->bias;

	return 0;
}

/**
 * Row drawn from an edge to the other one.
 */
static void draw_edges(const struct gs_prim* p, INT32 row, INT32 left, INT32 right)
{
	struct gs_span span;
	double value[ATTRIBUTES];
	double px, py;
	int n;

	left = MAX(left, p->d->scissor_x0);
	right = MIN(right, p->d->scissor_x1);
	if (left >= right)
		return;

	px = left - p->v[0].x / 16.0;
	py = (row_position(row) - p->v[0].y) / 16.0;
	for (n = 0; n < ATTRIBUTES; ++n)
		value[n] = p->base[n] + px * p->gx[n] + py * p->gy[n];
	span.source = prim_source(p, row, value);
	span_set(&span, value, p->gx);
	draw_span(p->d, &span, row, left, right);
}

static void draw_triangle(const struct gs_prim* p, INT32 row, INT32 row_end)
{
	const struct gs_vertex* v = p->v;
	INT64 long_height = v[2].y - v[0].y;

	for (; row < row_end; ++row) {
		INT32 y = row_position(row);
		const struct gs_vertex* top = y < v[1].y ? &v[0] : &v[1];
		const struct gs_vertex* bottom = top + 1;
		INT64 short_height = bottom->y - top->y;
		INT32 long_x, short_x;

		long_x = ceil_divide(v[0].x * long_height + (INT64)(v[2].x - v[0].x) * (y - v[0].y), long_height * 16);
		if (short_height)
			short_x = ceil_divide(top->x * short_height + (INT64)(bottom->x - top->x) * (y - top->y), short_height * 16);
		else
			short_x = pixel_ceil(top->x);

		if (p->middle_left)
			draw_edges(p, row, short_x, long_x);
		else
			draw_edges(p, row, long_x, short_x);
	}
}

/**
 * Draw the pixels of a line, or a point. The last pixel of the lines is not included.
 */
static void draw_line(const struct gs_prim* p, INT32 row_start, INT32 row_end)
{
	const struct gs_state* d = p->d;
	const struct gs_vertex* v = p->v;
	INT32 dx = v[1].x - v[0].x;
	INT32 dy = v[1].y - v[0].y;
	int steep = abs(dy) > abs(dx);
	INT32 length = steep ? dy : dx;
	INT32 origin = steep ? v[0].y : v[0].x;
	INT32 low = MIN(origin, origin + length);
	INT32 high = MAX(origin, origin + length);
	INT32 first = steep ? row_ceil(low) : pixel_ceil(low);
	INT32 last = steep ? row_ceil(high) : pixel_ceil(high);
	INT32 i;
	int n;

	if (p->type == 0) {
		first = 0;
		last = 1;
	} else {
		first = MAX(first, steep ? row_start : d->scissor_x0);
		last = MIN(last, steep ? row_end : d->scissor_x1);
	}

	for (i = first; i < last; ++i) {
		double position = 0;
		double value[ATTRIBUTES];
		struct gs_span span;
		INT32 x, row, row_last;

		if (p->type)
			position = (double)((steep ? row_position(i) : i * 16) - origin) / length;
		if (p->type && steep) {
			x = (INT32)floor((v[0].x + position * dx + 8) / 16);
			row = row_last = i;
		} else {
			/* it's always high as a line */
			x = p->type ? i : (v[0].x + 8) >> 4;
			row = (INT32)floor((v[0].y + position * dy) / (16 >> gs_double) + 0.5);
			row_last = row + gs_double;
		}
		if (x < d->scissor_x0 || x >= d->scissor_x1)
			continue;
		for (n = 0; n < ATTRIBUTES; ++n)
			value[n] = p->base[n] + position * p->gy[n];
		span_set(&span, value, p->gx);
		span.source = gs_double && p->drawn ? 0 : gs_memory;
		for (; row <= row_last; ++row)
			if (row >= row_start && row < row_end)
				draw_span(d, &span, row, x, x + 1);
	}
}

/**
 * Draw the rows of a primitive in the range [row, row_end). The range is already clipped.
 */
static void draw_prim(const struct gs_prim* p, INT32 row, INT32 row_end)
{
	if (p->type >= 3 && p->type <= 5) {
		draw_triangle(p, row, row_end);
	} else if (p->type == 6) {
		for (; row < row_end; ++row)
			draw_edges(p, row, p->x0, p->x1);
	} else {
		draw_line(p, row, row_end);
	}
}

/*
 * Batch.
 */

/**
 * Draw all the primitives in the range of rows [y0, y1).
 */
static void draw_band(INT32 y0, INT32 y1)
{
	UINT32 i;

	for (i = 0; i < batch.count; ++i) {
		INT32 start = MAX(batch.range[i][0], y0);
		INT32 end = MIN(batch.range[i][1], y1);
		if (start < end)
			draw_prim(&batch.prim[i], start, end);
	}
}

static void batch_reset(void)
{
	batch.count = 0;
	++batch.id;
	batch.states = 0;
	batch.cluts = 0;
	batch.min_y = 0x7fffffff;
	batch.max_y = 0;
	batch.pixels = 0;
	batch.target_count = 0;
	memset(&batch.written, 0, sizeof(batch.written));
	memset(&batch.read, 0, sizeof(batch.read));
}

static void batch_draw(int parallel)
{
	INT32 i;

#ifdef _OPENMP
	if (parallel && batch.pixels >= PARALLEL_MIN && omp_get_max_threads() > 1) {
		/* bands small enough to share the work, but not too much to repeat the setup of the rows */
		INT32 lines = MAX((batch.max_y - batch.min_y) / (omp_get_max_threads() * 4), 8);
		INT32 count = (batch.max_y - batch.min_y + lines - 1) / lines;

#pragma omp parallel
		{
#pragma omp for schedule(static)
			for (i = 0; i < (INT32)batch.count; ++i)
				prim_setup(&batch.prim[i]);
#pragma omp for schedule(dynamic)
			for (i = 0; i < count; ++i)
				draw_band(batch.min_y + i * lines, batch.min_y + (i + 1) * lines);
		}
		batch_reset();
		return;
	}
#endif

	for (i = 0; i < (INT32)batch.count; ++i) {
		prim_setup(&batch.prim[i]);
		draw_prim(&batch.prim[i], batch.range[i][0], batch.range[i][1]);
	}
	batch_reset();
}

void gs_sw_flush(void)
{
	if (batch.count)
		batch_draw(1);
}

void gs_sw_discard(void)
{
	batch_reset();
}

void gs_sw_access(const struct gs_pages* read, const struct gs_pages* written)
{
	if (!batch.count)
		return;
	if ((read && pages_overlap(read, &batch.written))
		|| (written && (pages_overlap(written, &batch.written) || pages_overlap(written, &batch.read))))
		batch_draw(1);
}

/**
 * Set or clear the pages in a set.
 */
static void pages_update(struct gs_pages* set, const struct gs_pages* pages, int add)
{
	int i;

	for (i = 0; i < GS_PAGE_COUNT / 64; ++i) {
		if (add)
			set->bit[i] |= pages->bit[i];
		else
			set->bit[i] &= ~pages->bit[i];
	}
}

/**
 * Check if some pages were drawn, looking at the part of the pixels used by the format.
 */
static int pages_drawn(const struct gs_pages* pages, UINT32 psm)
{
	switch (psm) {
	case PSMT8H :
	case PSMT4HL :
	case PSMT4HH : return pages_overlap(pages, &drawn_alpha);
	case PSMCT24 :
	case PSMZ24 : return pages_overlap(pages, &drawn_color);
	default : return pages_overlap(pages, &drawn_color) || pages_overlap(pages, &drawn_alpha);
	}
}

/**
 * Set if the pages are drawn, only for the part of the pixels used by the format.
 */
static void pages_drawn_set(const struct gs_pages* pages, UINT32 psm, int drawn)
{
	int alpha_only = psm == PSMT8H || psm == PSMT4HL || psm == PSMT4HH;

	if (!alpha_only)
		pages_update(&drawn_color, pages, drawn);
	if (psm != PSMCT24 && psm != PSMZ24)
		pages_update(&drawn_alpha, pages, drawn);
}

void gs_sw_write(const struct gs_pages* pages, UINT32 psm, const struct gs_pages* source)
{
	if (gs_double)
		pages_drawn_set(pages, psm, source && pages_drawn(source, psm));
}

void gs_sw_double(int enable)
{
	gs_double = enable;
	if (enable) {
		memcpy(GS_BANK(1), GS_BANK(0), GS_MEMORY_SIZE);
		memset(&drawn_color, 0, sizeof(drawn_color));
		memset(&drawn_alpha, 0, sizeof(drawn_alpha));
	}
}

/**
 * Clear what is not used, to not save the values of the previous images
 */
void gs_sw_presave(void)
{
	if (!gs_double) {
		memset(GS_BANK(1), 0, GS_MEMORY_SIZE);
		memset(&drawn_color, 0, sizeof(drawn_color));
		memset(&drawn_alpha, 0, sizeof(drawn_alpha));
	}
}

void gs_sw_register_state(void)
{
	UINT32* bank = GS_BANK(1);
	UINT32* color = (UINT32*)&drawn_color;
	UINT32* alpha = (UINT32*)&drawn_alpha;

	state_save_register_item("ps2gs", 0, gs_double);
	state_save_register_item_pointer("ps2gs", 0, bank, GS_MEMORY_SIZE / 4);
	state_save_register_item_pointer("ps2gs", 0, color, sizeof(drawn_color) / 4);
	state_save_register_item_pointer("ps2gs", 0, alpha, sizeof(drawn_alpha) / 4);
}

struct gs_state* gs_sw_state(void)
{
	struct gs_state* d = &pool.state[pool.state_index];

	/* if it wasn't used, it's possible to replace it */
	if (d->used) {
		if (++batch.states >= STATE_MAX - 1)
			gs_sw_flush();
		pool.state_index = (pool.state_index + 1) % STATE_MAX;
		d = &pool.state[pool.state_index];
	}
	d->used = 0;
	d->batch = 0;

	return d;
}

UINT32* gs_sw_clut(void)
{
	if (++batch.cluts >= CLUT_MAX - 1)
		gs_sw_flush();
	pool.clut_index = (pool.clut_index + 1) % CLUT_MAX;

	return pool.clut[pool.clut_index];
}

static inline int surface_equal(const struct gs_surface* a, const struct gs_surface* b)
{
	return a->base == b->base && a->width == b->width && a->psm == b->psm;
}

/**
 * Get the buffers of the batch used by the state. Return 0 if there are too many ones.
 */
static struct gs_target* target_get(struct gs_state* d, int depth_used)
{
	struct gs_target* target;
	UINT32 i;

	for (i = 0; i < batch.target_count; ++i) {
		target = &batch.target[i];
		if (surface_equal(&target->frame, &d->frame)
			&& (!depth_used || !target->depth_used || surface_equal(&target->depth, &d->depth))) {
			if (depth_used) {
				target->depth = d->depth;
				target->depth_used = 1;
			}
			d->target = i;
			return target;
		}
	}

	if (batch.target_count == TARGET_MAX)
		return 0;
	target = &batch.target[batch.target_count];
	target->frame = d->frame;
	target->depth = d->depth;
	target->depth_used = depth_used;
	memset(&target->pages, 0, sizeof(target->pages));
	d->target = batch.target_count;
	++batch.target_count;

	return target;
}

/**
 * Add the pages of the buffers in a rectangle in units of 64 x 32 pixels.
 */
static void frame_pages(struct gs_pages* pages, const struct gs_surface* s, INT32 x0, INT32 y0, INT32 x1, INT32 y1)
{
	gs_pages_add(pages, s, x0 * 64, y0 * 32, x1 * 64 + 63, y1 * 32 + 31);
}

/**
 * Pages of the texture really used by a primitive. If they aren't known, all the ones
 * of the texture.
 */
static void texture_pages(struct gs_pages* pages, const struct gs_state* d, const struct gs_vertex* v, int count)
{
	const struct gs_texture* t = &d->texture;
	double min_u = 1e30, max_u = -1e30, min_v = 1e30, max_v = -1e30;
	int n;

	*pages = d->texture_pages;
	if (t->mip || t->wrap_s >= 2 || t->wrap_t >= 2)
		return;

	for (n = 0; n < count; ++n) {
		double s, r, q;
		vertex_texture(d, &v[n], &s, &r, &q);
		if (q <= 0)
			return;
		s /= q * 16;
		r /= q * 16;
		min_u = MIN(min_u, s);
		max_u = MAX(max_u, s);
		min_v = MIN(min_v, r);
		max_v = MAX(max_v, r);
	}
	/* also the texels used by the filter */
	min_u -= 1;
	min_v -= 1;
	max_u += 1;
	max_v += 1;
	if (t->wrap_s == 1) {
		min_u = MAX(min_u, 0);
		max_u = MIN(max_u, (1 << t->width_log) - 1);
	}
	if (t->wrap_t == 1) {
		min_v = MAX(min_v, 0);
		max_v = MIN(max_v, (1 << t->height_log) - 1);
	}
	if (min_u < 0 || min_v < 0 || max_u >= (1 << t->width_log) || max_v >= (1 << t->height_log) || min_u > max_u || min_v > max_v)
		return;

	memset(pages, 0, sizeof(*pages));
	gs_pages_add(pages, &t->level[0], min_u, min_v, max_u, max_v);
}

/**
 * Update the pages used by the batch. Return 0 if the batch has to be drawn before.
 *
 * \param alone Set if the primitive reads the same pages that it writes.
 */
static int batch_use(struct gs_state* d, const struct gs_vertex* v, int count, INT32 x0, INT32 y0, INT32 x1, INT32 y1, int* alone)
{
	int depth_used = d->depth_test >= 2 || d->depth_write;
	struct gs_pages own, frame, depth;
	UINT32 i;

	if (d->batch != batch.id) {
		if (!target_get(d, depth_used))
			return 0;
		d->batch = batch.id;
		d->cover_x0 = d->cover_y0 = 0x7fffffff;
		d->cover_x1 = d->cover_y1 = -1;
		d->texture_added = 0;
	}

	x0 >>= 6;
	y0 >>= 5;
	x1 = (x1 - 1) >> 6;
	y1 = (y1 - 1) >> 5;
	if (x0 < d->cover_x0 || y0 < d->cover_y0 || x1 > d->cover_x1 || y1 > d->cover_y1) {
		INT32 cover_x0 = MIN(x0, d->cover_x0);
		INT32 cover_y0 = MIN(y0, d->cover_y0);
		INT32 cover_x1 = MAX(x1, d->cover_x1);
		INT32 cover_y1 = MAX(y1, d->cover_y1);

		memset(&own, 0, sizeof(own));
		memset(&depth, 0, sizeof(depth));
		frame_pages(&own, &d->frame, cover_x0, cover_y0, cover_x1, cover_y1);
		frame = own;
		if (depth_used) {
			frame_pages(&depth, &d->depth, cover_x0, cover_y0, cover_x1, cover_y1);
			if (pages_overlap(&own, &depth))
				*alone = 1;
			pages_merge(&own, &depth);
		}
		if (pages_overlap(&own, &batch.read))
			return 0;
		for (i = 0; i < batch.target_count; ++i)
			if (i != d->target && pages_overlap(&own, &batch.target[i].pages))
				return 0;
		if (!*alone) {
			/* otherwise it has to be checked again at the next primitive */
			d->cover_x0 = cover_x0;
			d->cover_y0 = cover_y0;
			d->cover_x1 = cover_x1;
			d->cover_y1 = cover_y1;
		}
		pages_merge(&batch.target[d->target].pages, &own);
		pages_merge(&batch.written, &own);
		if (gs_double) {
			if (d->frame_mask & 0xffffff)
				pages_update(&drawn_color, &frame, 1);
			if (d->frame_bits != 24 && d->frame_mask >> 24)
				pages_update(&drawn_alpha, &frame, 1);
			if (d->depth_write)
				pages_drawn_set(&depth, d->depth.psm, 1);
		}
	}

	if (d->texture_mode != TEX_NONE && !d->texture_added) {
		if (!pages_overlap(&d->texture_pages, &batch.written)) {
			pages_merge(&batch.read, &d->texture_pages);
			d->texture_added = 1;
		} else {
			struct gs_pages used;

			texture_pages(&used, d, v, count);
			if (pages_overlap(&used, &batch.written)) {
				if (batch.count)
					return 0;
				*alone = 1;
			}
			pages_merge(&batch.read, &used);
		}
	}

	return 1;
}

void gs_sw_draw(struct gs_state* d, UINT32 type, const struct gs_vertex* vertex)
{
	/* vertices of each primitive */
	static const UINT8 table[8] = { 1, 2, 2, 3, 3, 3, 2, 0 };
	int count = table[type];
	INT32 min_x = vertex[0].x, max_x = vertex[0].x;
	INT32 min_y = vertex[0].y, max_y = vertex[0].y;
	INT32 x0, y0, x1, y1;
	INT32 row0, row1;
	INT64 area = 0;
	struct gs_prim* p;
	int alone = 0;
	int drawn = 0;
	int n;

	if (d->depth_test == 0 || (!d->frame_mask && !d->depth_write))
		return;

	for (n = 1; n < count; ++n) {
		min_x = MIN(min_x, vertex[n].x);
		max_x = MAX(max_x, vertex[n].x);
		min_y = MIN(min_y, vertex[n].y);
		max_y = MAX(max_y, vertex[n].y);
	}
	if (type < 3) {
		/* they are rounded to the nearest pixel */
		x0 = min_x >> 4;
		row0 = (min_y << gs_double) >> 4;
		x1 = pixel_ceil(max_x) + 1;
		row1 = row_ceil(max_y) + 1 + gs_double;
	} else {
		x0 = pixel_ceil(min_x);
		row0 = row_ceil(min_y);
		x1 = pixel_ceil(max_x);
		row1 = row_ceil(max_y);
	}
	x0 = MAX(x0, d->scissor_x0);
	row0 = MAX(row0, d->scissor_y0 << gs_double);
	x1 = MIN(x1, d->scissor_x1);
	row1 = MIN(row1, d->scissor_y1 << gs_double);
	if (x0 >= x1 || row0 >= row1)
		return;
	y0 = row0 >> gs_double;
	y1 = ((row1 - 1) >> gs_double) + 1;

	if (count == 3) {
		area = (INT64)(vertex[1].x - vertex[0].x) * (vertex[2].y - vertex[0].y)
			- (INT64)(vertex[2].x - vertex[0].x) * (vertex[1].y - vertex[0].y);
		if (area == 0)
			return;
	}

	/* before adding the pages written by this primitive */
	if (gs_double && d->texture_mode != TEX_NONE && pages_drawn(&d->texture_pages, d->texture.level[0].psm)) {
		struct gs_pages used;
		texture_pages(&used, d, vertex, count);
		drawn = pages_drawn(&used, d->texture.level[0].psm);
	}

	if (batch.count == PRIM_MAX)
		batch_draw(1);
	if (!batch_use(d, vertex, count, x0, y0, x1, y1, &alone)) {
		batch_draw(1);
		alone = 0;
		batch_use(d, vertex, count, x0, y0, x1, y1, &alone);
	}
	if (alone && batch.count) {
		batch_draw(1);
		alone = 0;
		batch_use(d, vertex, count, x0, y0, x1, y1, &alone);
	}

	p = &batch.prim[batch.count];
	p->d = d;
	p->type = type;
	p->x0 = x0;
	p->x1 = x1;
	for (n = 0; n < count; ++n)
		p->v[n] = vertex[n];
	if (count == 3) {
		int order[3] = { 0, 1, 2 };
		int swap;
#define SORT(i, j) \
	if (vertex[order[i]].y > vertex[order[j]].y) { \
		swap = order[i]; \
		order[i] = order[j]; \
		order[j] = swap; \
		area = -area; \
	}
		SORT(0, 1)
		SORT(1, 2)
		SORT(0, 1)
#undef SORT
		for (n = 0; n < 3; ++n) {
			p->v[n] = vertex[order[n]];
			if (order[n] == 2)
				p->color = n;
		}
		p->middle_left = area < 0;
	}
	p->drawn = drawn;
	batch.range[batch.count][0] = row0;
	batch.range[batch.count][1] = row1;
	batch.min_y = MIN(batch.min_y, row0);
	batch.max_y = MAX(batch.max_y, row1);
	batch.pixels += (UINT32)(x1 - x0) * (row1 - row0) / (count == 3 ? 2 : 1);
	++batch.count;
	d->used = 1;

	if (alone)
		batch_draw(0);
}

void gs_sw_init(void)
{
	batch.prim = auto_malloc(PRIM_MAX * sizeof(batch.prim[0]));
	batch.range = auto_malloc(PRIM_MAX * sizeof(batch.range[0]));
	pool.state = auto_malloc(STATE_MAX * sizeof(pool.state[0]));
	pool.clut = auto_malloc(CLUT_MAX * sizeof(pool.clut[0]));
	memset(pool.state, 0, STATE_MAX * sizeof(pool.state[0]));
	pool.state_index = 0;
	pool.clut_index = 0;
	batch_reset();
}

