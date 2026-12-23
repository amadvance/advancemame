// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * SIMD helpers for the Sega Model 3 rasterizer.
 *
 * Three types of vectors with the four color components:
 *   m3_vecf - floating point
 *   m3_veci - fixed point with M3_VEC_SHIFT bits of fraction
 *   m3_color - 16 bit, a component in the upper 8 bits, or a multiplier with
 *              256 for the unity
 *
 * Three implementations are selected at compile time, SSE2, NEON, and plain C.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 */

#ifndef M3SIMD_H
#define M3SIMD_H

#define M3_VEC_SHIFT 12

#if defined(CONFIG_SSE2)

#include <emmintrin.h>

typedef __m128 m3_vecf;
typedef __m128i m3_veci;
typedef __m128i m3_color;

INLINE m3_vecf m3_vecf_set(float r, float g, float b, float a)
{
	return _mm_set_ps(a, r, g, b);
}

INLINE m3_vecf m3_vecf_add(m3_vecf a, m3_vecf b)
{
	return _mm_add_ps(a, b);
}

INLINE m3_vecf m3_vecf_mul(m3_vecf a, m3_vecf b)
{
	return _mm_mul_ps(a, b);
}

/* (b - a) * k as fixed point */
INLINE m3_veci m3_veci_step(m3_vecf a, m3_vecf b, float k)
{
	return _mm_cvttps_epi32(_mm_mul_ps(_mm_sub_ps(b, a), _mm_set1_ps(k * (1 << M3_VEC_SHIFT))));
}

INLINE m3_veci m3_veci_get(m3_vecf a)
{
	return _mm_cvttps_epi32(_mm_mul_ps(a, _mm_set1_ps(1 << M3_VEC_SHIFT)));
}

INLINE m3_veci m3_veci_add(m3_veci a, m3_veci b)
{
	return _mm_add_epi32(a, b);
}

INLINE m3_color m3_color_get(m3_veci a)
{
	a = _mm_srai_epi32(a, M3_VEC_SHIFT);
	return _mm_packs_epi32(a, a);
}

INLINE m3_color m3_color_texel(UINT32 texel)
{
	return _mm_unpacklo_epi8(_mm_setzero_si128(), _mm_cvtsi32_si128(texel));
}

INLINE m3_color m3_color_invert(m3_color a)
{
	return _mm_xor_si128(a, _mm_set_epi16(0, 0xff00, 0xff00, 0xff00, 0, 0xff00, 0xff00, 0xff00));
}

/* mix with the weight from 0 to 256 of b */
INLINE m3_color m3_color_mix(m3_color a, m3_color b, int k)
{
	a = _mm_mullo_epi16(_mm_srli_epi16(a, 8), _mm_set1_epi16(256 - k));
	b = _mm_mullo_epi16(_mm_srli_epi16(b, 8), _mm_set1_epi16(k));
	return _mm_add_epi16(a, b);
}

/* a * mul + add */
INLINE UINT32 m3_color_shade(m3_color a, m3_color mul, m3_color add)
{
	a = _mm_adds_epu16(_mm_mulhi_epu16(a, mul), add);
	return _mm_cvtsi128_si32(_mm_packus_epi16(a, a));
}

/* draw a color with its alpha over another one that is already multiplied by its alpha */
INLINE UINT32 m3_color_blend(UINT32 dst, UINT32 src)
{
	const __m128i zero = _mm_setzero_si128();
	int k = src >> 24;
	__m128i d = _mm_unpacklo_epi8(_mm_cvtsi32_si128(dst), zero);
	__m128i s = _mm_unpacklo_epi8(_mm_cvtsi32_si128(src | 0xff000000), zero);

	k += k >> 7;
	d = _mm_add_epi16(_mm_mullo_epi16(s, _mm_set1_epi16(k)), _mm_mullo_epi16(d, _mm_set1_epi16(256 - k)));
	d = _mm_srli_epi16(d, 8);
	return _mm_cvtsi128_si32(_mm_packus_epi16(d, d));
}

/* fractions from 0 to 127 */
INLINE m3_color m3_color_bilinear(UINT32 t00, UINT32 t01, UINT32 t10, UINT32 t11, int fu, int fv)
{
	const __m128i zero = _mm_setzero_si128();
	int w11 = fu * fv;
	int w10 = fv * 128 - w11;
	int w01 = fu * 128 - w11;
	int w00 = 128 * 128 - w01 - w10 - w11;
	__m128i a = _mm_unpacklo_epi8(_mm_unpacklo_epi8(_mm_cvtsi32_si128(t00), _mm_cvtsi32_si128(t01)), zero);
	__m128i b = _mm_unpacklo_epi8(_mm_unpacklo_epi8(_mm_cvtsi32_si128(t10), _mm_cvtsi32_si128(t11)), zero);

	a = _mm_madd_epi16(a, _mm_set1_epi32(w00 | (w01 << 16)));
	b = _mm_madd_epi16(b, _mm_set1_epi32(w10 | (w11 << 16)));
	a = _mm_srli_epi32(_mm_add_epi32(a, b), 14);
	a = _mm_packs_epi32(a, a);
	return _mm_slli_epi16(a, 8);
}

/**
 * Compare the depth of a row of pixels, at most 16, and return the mask of the
 * visible ones. The pixels are nearer with a greater value.
 * The row must be readable up to the next multiple of 4.
 */
INLINE unsigned m3_depth_test(const float* depth, float w, float dw, int count)
{
	__m128 v = _mm_add_ps(_mm_set1_ps(w), _mm_mul_ps(_mm_set1_ps(dw), _mm_set_ps(3, 2, 1, 0)));
	const __m128 dv = _mm_set1_ps(dw * 4);
	unsigned mask = 0;
	int i;

	for (i = 0; i < count; i += 4) {
		mask |= (unsigned)_mm_movemask_ps(_mm_cmpge_ps(v, _mm_loadu_ps(depth + i))) << i;
		v = _mm_add_ps(v, dv);
	}
	return mask & ((1U << count) - 1);
}

/**
 * Write the depth of a row of pixels where the mask is set. If they are not a
 * multiple of 4 the depth after the last one is not changed.
 */
INLINE void m3_depth_write(float* depth, float w, float dw, unsigned mask, int count)
{
	const __m128i bit = _mm_set_epi32(8, 4, 2, 1);
	const __m128 dv = _mm_set1_ps(dw * 4);
	__m128 v = _mm_add_ps(_mm_set1_ps(w), _mm_mul_ps(_mm_set1_ps(dw), _mm_set_ps(3, 2, 1, 0)));
	int i;

	for (i = 0; i < count; i += 4, mask >>= 4) {
		if ((mask & 15) == 15)
			_mm_storeu_ps(depth + i, v);
		else {
			__m128 m = _mm_castsi128_ps(_mm_cmpeq_epi32(_mm_and_si128(_mm_set1_epi32(mask), bit), bit));
			_mm_storeu_ps(depth + i, _mm_or_ps(_mm_and_ps(m, v), _mm_andnot_ps(m, _mm_loadu_ps(depth + i))));
		}
		v = _mm_add_ps(v, dv);
	}
}

#elif defined(CONFIG_NEON)

#include <arm_neon.h>

typedef float32x4_t m3_vecf;
typedef int32x4_t m3_veci;
typedef uint16x4_t m3_color;

INLINE m3_vecf m3_vecf_set(float r, float g, float b, float a)
{
	const float v[4] = { b, g, r, a };
	return vld1q_f32(v);
}

INLINE m3_vecf m3_vecf_add(m3_vecf a, m3_vecf b)
{
	return vaddq_f32(a, b);
}

INLINE m3_vecf m3_vecf_mul(m3_vecf a, m3_vecf b)
{
	return vmulq_f32(a, b);
}

INLINE m3_veci m3_veci_step(m3_vecf a, m3_vecf b, float k)
{
	return vcvtq_s32_f32(vmulq_n_f32(vsubq_f32(b, a), k * (1 << M3_VEC_SHIFT)));
}

INLINE m3_veci m3_veci_get(m3_vecf a)
{
	return vcvtq_s32_f32(vmulq_n_f32(a, 1 << M3_VEC_SHIFT));
}

INLINE m3_veci m3_veci_add(m3_veci a, m3_veci b)
{
	return vaddq_s32(a, b);
}

INLINE m3_color m3_color_get(m3_veci a)
{
	return vqshrun_n_s32(a, M3_VEC_SHIFT);
}

INLINE m3_color m3_color_texel(UINT32 texel)
{
	return vget_low_u16(vshll_n_u8(vcreate_u8(texel), 8));
}

INLINE m3_color m3_color_invert(m3_color a)
{
	return veor_u16(a, vcreate_u16(U64(0x0000ff00ff00ff00)));
}

INLINE m3_color m3_color_mix(m3_color a, m3_color b, int k)
{
	return vmla_n_u16(vmul_n_u16(vshr_n_u16(a, 8), 256 - k), vshr_n_u16(b, 8), k);
}

INLINE UINT32 m3_color_shade(m3_color a, m3_color mul, m3_color add)
{
	a = vqadd_u16(vshrn_n_u32(vmull_u16(a, mul), 16), add);
	return vget_lane_u32(vreinterpret_u32_u8(vqmovn_u16(vcombine_u16(a, a))), 0);
}

INLINE UINT32 m3_color_blend(UINT32 dst, UINT32 src)
{
	int k = src >> 24;
	uint16x4_t d = vget_low_u16(vmovl_u8(vcreate_u8(dst)));
	uint16x4_t s = vget_low_u16(vmovl_u8(vcreate_u8(src | 0xff000000)));

	k += k >> 7;
	d = vmla_n_u16(vmul_n_u16(d, 256 - k), s, k);
	return vget_lane_u32(vreinterpret_u32_u8(vshrn_n_u16(vcombine_u16(d, d), 8)), 0);
}

INLINE m3_color m3_color_bilinear(UINT32 t00, UINT32 t01, UINT32 t10, UINT32 t11, int fu, int fv)
{
	uint8x8_t left = vcreate_u8(t00 | ((UINT64)t10 << 32));
	uint8x8_t right = vcreate_u8(t01 | ((UINT64)t11 << 32));
	uint16x8_t row = vmlal_u8(vmull_u8(left, vdup_n_u8(128 - fu)), right, vdup_n_u8(fu));
	uint32x4_t sum = vmlal_n_u16(vmull_n_u16(vget_low_u16(row), 128 - fv), vget_high_u16(row), fv);

	return vshrn_n_u32(sum, 6);
}

INLINE unsigned m3_depth_test(const float* depth, float w, float dw, int count)
{
	static const float index[4] = { 0, 1, 2, 3 };
	static const UINT32 bit[4] = { 1, 2, 4, 8 };
	const uint32x4_t bits = vld1q_u32(bit);
	const float32x4_t dv = vdupq_n_f32(dw * 4);
	float32x4_t v = vmlaq_n_f32(vdupq_n_f32(w), vld1q_f32(index), dw);
	unsigned mask = 0;
	int i;

	for (i = 0; i < count; i += 4) {
		uint32x4_t m = vandq_u32(vcgeq_f32(v, vld1q_f32(depth + i)), bits);
		uint32x2_t n = vorr_u32(vget_low_u32(m), vget_high_u32(m));
		mask |= vget_lane_u32(vpadd_u32(n, n), 0) << i;
		v = vaddq_f32(v, dv);
	}
	return mask & ((1U << count) - 1);
}

INLINE void m3_depth_write(float* depth, float w, float dw, unsigned mask, int count)
{
	static const float index[4] = { 0, 1, 2, 3 };
	static const UINT32 bit[4] = { 1, 2, 4, 8 };
	const uint32x4_t bits = vld1q_u32(bit);
	const float32x4_t dv = vdupq_n_f32(dw * 4);
	float32x4_t v = vmlaq_n_f32(vdupq_n_f32(w), vld1q_f32(index), dw);
	int i;

	for (i = 0; i < count; i += 4, mask >>= 4) {
		if ((mask & 15) == 15)
			vst1q_f32(depth + i, v);
		else
			vst1q_f32(depth + i, vbslq_f32(vtstq_u32(vdupq_n_u32(mask), bits), v, vld1q_f32(depth + i)));
		v = vaddq_f32(v, dv);
	}
}

#else

typedef struct { float v[4]; } m3_vecf;
typedef struct { INT32 v[4]; } m3_veci;
typedef struct { UINT32 v[4]; } m3_color;

INLINE m3_vecf m3_vecf_set(float r, float g, float b, float a)
{
	m3_vecf v = { { b, g, r, a } };
	return v;
}

INLINE m3_vecf m3_vecf_add(m3_vecf a, m3_vecf b)
{
	int i;
	for (i = 0; i < 4; ++i)
		a.v[i] += b.v[i];
	return a;
}

INLINE m3_vecf m3_vecf_mul(m3_vecf a, m3_vecf b)
{
	int i;
	for (i = 0; i < 4; ++i)
		a.v[i] *= b.v[i];
	return a;
}

INLINE m3_veci m3_veci_step(m3_vecf a, m3_vecf b, float k)
{
	m3_veci v;
	int i;
	for (i = 0; i < 4; ++i)
		v.v[i] = (INT32)((b.v[i] - a.v[i]) * k * (1 << M3_VEC_SHIFT));
	return v;
}

INLINE m3_veci m3_veci_get(m3_vecf a)
{
	m3_veci v;
	int i;
	for (i = 0; i < 4; ++i)
		v.v[i] = (INT32)(a.v[i] * (1 << M3_VEC_SHIFT));
	return v;
}

INLINE m3_veci m3_veci_add(m3_veci a, m3_veci b)
{
	int i;
	for (i = 0; i < 4; ++i)
		a.v[i] += b.v[i];
	return a;
}

INLINE m3_color m3_color_get(m3_veci a)
{
	m3_color v;
	int i;
	for (i = 0; i < 4; ++i)
		v.v[i] = a.v[i] < 0 ? 0 : a.v[i] >> M3_VEC_SHIFT;
	return v;
}

INLINE m3_color m3_color_texel(UINT32 texel)
{
	m3_color v;
	int i;
	for (i = 0; i < 4; ++i)
		v.v[i] = ((texel >> (i * 8)) & 0xff) << 8;
	return v;
}

INLINE m3_color m3_color_invert(m3_color a)
{
	int i;
	for (i = 0; i < 3; ++i)
		a.v[i] ^= 0xff00;
	return a;
}

INLINE m3_color m3_color_mix(m3_color a, m3_color b, int k)
{
	int i;
	for (i = 0; i < 4; ++i)
		a.v[i] = (a.v[i] >> 8) * (256 - k) + (b.v[i] >> 8) * k;
	return a;
}

INLINE UINT32 m3_color_shade(m3_color a, m3_color mul, m3_color add)
{
	UINT32 out = 0;
	int i;
	for (i = 0; i < 4; ++i) {
		UINT32 c = ((a.v[i] * mul.v[i]) >> 16) + add.v[i];
		out |= (c > 255 ? 255 : c) << (i * 8);
	}
	return out;
}

INLINE UINT32 m3_color_blend(UINT32 dst, UINT32 src)
{
	UINT32 k = src >> 24;
	UINT32 rb, ag;

	k += k >> 7;
	src |= 0xff000000;
	rb = (src & 0xff00ff) * k + (dst & 0xff00ff) * (256 - k);
	ag = ((src >> 8) & 0xff00ff) * k + ((dst >> 8) & 0xff00ff) * (256 - k);
	return ((rb >> 8) & 0xff00ff) | (ag & 0xff00ff00);
}

INLINE m3_color m3_color_bilinear(UINT32 t00, UINT32 t01, UINT32 t10, UINT32 t11, int fu, int fv)
{
	int w11 = fu * fv;
	int w10 = fv * 128 - w11;
	int w01 = fu * 128 - w11;
	int w00 = 128 * 128 - w01 - w10 - w11;
	m3_color v;
	int i;
	for (i = 0; i < 4; ++i) {
		int s = i * 8;
		v.v[i] = (((t00 >> s) & 0xff) * w00 + ((t01 >> s) & 0xff) * w01 + ((t10 >> s) & 0xff) * w10 + ((t11 >> s) & 0xff) * w11) >> 14 << 8;
	}
	return v;
}

INLINE unsigned m3_depth_test(const float* depth, float w, float dw, int count)
{
	unsigned mask = 0;
	int i;
	for (i = 0; i < count; ++i)
		mask |= (unsigned)(w + dw * i >= depth[i]) << i;
	return mask;
}

INLINE void m3_depth_write(float* depth, float w, float dw, unsigned mask, int count)
{
	int i;
	for (i = 0; i < count; ++i)
		if (mask & (1U << i))
			depth[i] = w + dw * i;
}

#endif

#endif

