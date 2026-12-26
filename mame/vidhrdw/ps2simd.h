// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * SIMD helpers for the PlayStation 2 graphics synthesizer.
 *
 * The arithmetic and the comparisons use the vector extension of GCC, that works with
 * any CPU. Only the other operations need the intrinsics.
 */

/*
 * Differences from MAME:
 *
 * This file does not exist in MAME.
 */

#ifndef _PS2SIMD_H
#define _PS2SIMD_H

#include <math.h>

#ifdef CONFIG_SSE2
#include <emmintrin.h>
#ifdef __SSE4_1__
#include <smmintrin.h>
#endif
#endif
#if defined(CONFIG_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#define GS_NEON
#endif

typedef INT32 v4i __attribute__((vector_size(16)));
typedef UINT32 v4u __attribute__((vector_size(16)));
typedef float v4f __attribute__((vector_size(16)));
typedef INT16 v8i __attribute__((vector_size(16)));
typedef UINT16 v8u __attribute__((vector_size(16)));
typedef UINT64 v2u __attribute__((vector_size(16)));
typedef UINT64 gs_pair __attribute__((may_alias, aligned(8)));

/* lanes of two vectors selected with constant indexes, clang doesn't have __builtin_shuffle */
#ifdef __clang__
#define V4I_SHUFFLE(a, b, i0, i1, i2, i3) __builtin_shufflevector((v4i)(a), (v4i)(b), i0, i1, i2, i3)
#else
#define V4I_SHUFFLE(a, b, i0, i1, i2, i3) __builtin_shuffle((v4i)(a), (v4i)(b), (v4i) { i0, i1, i2, i3 })
#endif

static inline v4i v4i_set(INT32 a)
{
	return (v4i) { a, a, a, a };
}

static inline v4f v4f_set(float a)
{
	return (v4f) { a, a, a, a };
}

static inline v8i v8i_set(INT16 a)
{
	return (v8i) { a, a, a, a, a, a, a, a };
}

/* a where the mask is set, otherwise b */
static inline v4i v4i_select(v4i mask, v4i a, v4i b)
{
	return (a & mask) | (b & ~mask);
}

static inline v8i v8i_select(v8i mask, v8i a, v8i b)
{
	return (a & mask) | (b & ~mask);
}

static inline v4i v4i_min(v4i a, v4i b)
{
#if defined(CONFIG_SSE2) && defined(__SSE4_1__)
	return (v4i)_mm_min_epi32((__m128i)a, (__m128i)b);
#elif defined(GS_NEON)
	return vminq_s32(a, b);
#else
	return v4i_select(a < b, a, b);
#endif
}

static inline v4i v4i_max(v4i a, v4i b)
{
#if defined(CONFIG_SSE2) && defined(__SSE4_1__)
	return (v4i)_mm_max_epi32((__m128i)a, (__m128i)b);
#elif defined(GS_NEON)
	return vmaxq_s32(a, b);
#else
	return v4i_select(a > b, a, b);
#endif
}

static inline v8i v8i_min(v8i a, v8i b)
{
#if defined(CONFIG_SSE2)
	return (v8i)_mm_min_epi16((__m128i)a, (__m128i)b);
#elif defined(GS_NEON)
	return vminq_s16(a, b);
#else
	return v8i_select(a < b, a, b);
#endif
}

static inline v8i v8i_max(v8i a, v8i b)
{
#if defined(CONFIG_SSE2)
	return (v8i)_mm_max_epi16((__m128i)a, (__m128i)b);
#elif defined(GS_NEON)
	return vmaxq_s16(a, b);
#else
	return v8i_select(a > b, a, b);
#endif
}

/* limit to a range, that is also the result of the invalid values */
static inline v4f v4f_limit(v4f a, float limit)
{
#if defined(CONFIG_SSE2)
	return (v4f)_mm_min_ps(_mm_max_ps((__m128)a, _mm_set1_ps(-limit)), _mm_set1_ps(limit));
#elif defined(GS_NEON)
	return vminnmq_f32(vmaxnmq_f32(a, vdupq_n_f32(-limit)), vdupq_n_f32(limit));
#else
	int i;
	for (i = 0; i < 4; ++i)
		a[i] = !(a[i] > -limit) ? -limit : a[i] > limit ? limit : a[i];
	return a;
#endif
}

static inline v4i v4f_floor(v4f a)
{
#if defined(CONFIG_SSE2)
	v4i i = (v4i)_mm_cvttps_epi32((__m128)a);
	return i + (a < (v4f)_mm_cvtepi32_ps((__m128i)i));
#elif defined(GS_NEON)
	return vcvtmq_s32_f32(a);
#else
	v4i r;
	int i;
	for (i = 0; i < 4; ++i)
		r[i] = (INT32)floorf(a[i]);
	return r;
#endif
}

/* if some lanes are not zero */
static inline int v4i_any(v4i a)
{
#if defined(CONFIG_SSE2)
	return _mm_movemask_epi8(_mm_cmpeq_epi8((__m128i)a, _mm_setzero_si128())) != 0xffff;
#elif defined(GS_NEON)
	return vmaxvq_u32((uint32x4_t)a) != 0;
#else
	return (a[0] | a[1] | a[2] | a[3]) != 0;
#endif
}

/*
 * Four pixels of 8 bits for component are expanded in two vectors of 16 bits, with
 * two pixels in each one.
 */

static inline v8i pixel_low(v4u a)
{
#if defined(CONFIG_SSE2)
	return (v8i)_mm_unpacklo_epi8((__m128i)a, _mm_setzero_si128());
#elif defined(GS_NEON)
	return (v8i)vmovl_u8(vget_low_u8((uint8x16_t)a));
#else
	v8i r;
	int i;
	for (i = 0; i < 8; ++i)
		r[i] = (a[i / 4] >> (i % 4 * 8)) & 0xff;
	return r;
#endif
}

static inline v8i pixel_high(v4u a)
{
#if defined(CONFIG_SSE2)
	return (v8i)_mm_unpackhi_epi8((__m128i)a, _mm_setzero_si128());
#elif defined(GS_NEON)
	return (v8i)vmovl_high_u8((uint8x16_t)a);
#else
	v8i r;
	int i;
	for (i = 0; i < 8; ++i)
		r[i] = (a[2 + i / 4] >> (i % 4 * 8)) & 0xff;
	return r;
#endif
}

/* limiting the components from 0 to 255 */
static inline v4u pixel_pack(v8i low, v8i high)
{
#if defined(CONFIG_SSE2)
	return (v4u)_mm_packus_epi16((__m128i)low, (__m128i)high);
#elif defined(GS_NEON)
	return (v4u)vqmovun_high_s16(vqmovun_s16(low), high);
#else
	v4u r = { 0, 0, 0, 0 };
	int i;
	for (i = 0; i < 8; ++i) {
		r[i / 4] |= (low[i] < 0 ? 0 : low[i] > 255 ? 255 : low[i]) << (i % 4 * 8);
		r[2 + i / 4] |= (UINT32)(high[i] < 0 ? 0 : high[i] > 255 ? 255 : high[i]) << (i % 4 * 8);
	}
	return r;
#endif
}

/* two pixels with 32 bits for component, limited to 16 bits */
static inline v8i color_pack(v4i a, v4i b)
{
#if defined(CONFIG_SSE2)
	return (v8i)_mm_packs_epi32((__m128i)a, (__m128i)b);
#elif defined(GS_NEON)
	return vqmovn_high_s32(vqmovn_s32(a), b);
#else
	v8i r;
	int i;
	for (i = 0; i < 4; ++i) {
		r[i] = a[i];
		r[i + 4] = b[i];
	}
	return r;
#endif
}

/* (a * b) >> 7, with a from -255 to 255 and b from 0 to 255 */
static inline v8i color_scale(v8i a, v8i b)
{
#if defined(CONFIG_SSE2)
	return (v8i)_mm_mulhi_epi16(_mm_slli_epi16((__m128i)a, 7), _mm_slli_epi16((__m128i)b, 2));
#elif defined(GS_NEON)
	return vqdmulhq_s16(vshlq_n_s16(a, 6), vshlq_n_s16(b, 2));
#else
	int i;
	for (i = 0; i < 8; ++i)
		a[i] = (a[i] * b[i]) >> 7;
	return a;
#endif
}

/* (a * b) >> 7, with both from 0 to 255 */
static inline v8i color_modulate(v8i a, v8i b)
{
	return (v8i)(((v8u)a * (v8u)b) >> 7);
}

/* alpha of the two pixels in all the components */
static inline v8i color_alpha(v8i a)
{
#ifdef __clang__
	return __builtin_shufflevector(a, a, 3, 3, 3, 3, 7, 7, 7, 7);
#else
	return __builtin_shuffle(a, (v8i) { 3, 3, 3, 3, 7, 7, 7, 7 });
#endif
}

/* value of the two low lanes, or of the two high ones, for all the components */
static inline v8i color_low(v4i a)
{
	a |= a << 16;
	return (v8i)V4I_SHUFFLE(a, a, 0, 0, 1, 1);
}

static inline v8i color_high(v4i a)
{
	a |= a << 16;
	return (v8i)V4I_SHUFFLE(a, a, 2, 2, 3, 3);
}

#endif /* _PS2SIMD_H */

