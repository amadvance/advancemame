// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
#ifndef __ELANSIMD_H__
#define __ELANSIMD_H__

/*
 * Vectors of four floats for the lighting of the ELAN, one lane for each vertex.
 * The arithmetic and the comparisons use the vector extension of GCC, that
 * works with any CPU, only the other operations need the intrinsics.
 */

#include <math.h>
#ifdef CONFIG_SSE2
#include <emmintrin.h>
#endif
#if defined(CONFIG_NEON) && defined(__aarch64__)
#include <arm_neon.h>
#define ELAN_NEON
#endif

typedef float v4f __attribute__((vector_size(16)));
typedef INT32 v4i __attribute__((vector_size(16)));

INLINE v4f v4_set(float value)
{
	v4f r = { value, value, value, value };
	return r;
}

/* a where the mask is set, otherwise b */
INLINE v4f v4_select(v4i mask, v4f a, v4f b)
{
	return (v4f)(((v4i)a & mask) | ((v4i)b & ~mask));
}

/* the second operand is returned when the first one is invalid */
INLINE v4f v4_max(v4f a, v4f b)
{
#if defined(CONFIG_SSE2)
	return _mm_max_ps(a, b);
#elif defined(ELAN_NEON)
	return vmaxnmq_f32(a, b);
#else
	return v4_select(a > b, a, b);
#endif
}

INLINE v4f v4_min(v4f a, v4f b)
{
#if defined(CONFIG_SSE2)
	return _mm_min_ps(a, b);
#elif defined(ELAN_NEON)
	return vminnmq_f32(a, b);
#else
	return v4_select(a < b, a, b);
#endif
}

INLINE v4f v4_clamp(v4f a)
{
	return v4_min(v4_max(a, v4_set(0.0f)), v4_set(1.0f));
}

INLINE v4f v4_abs(v4f a)
{
	const v4i mask = { 0x7fffffff, 0x7fffffff, 0x7fffffff, 0x7fffffff };
	return (v4f)((v4i)a & mask);
}

INLINE v4f v4_sqrt(v4f a)
{
#if defined(CONFIG_SSE2)
	return _mm_sqrt_ps(a);
#elif defined(ELAN_NEON)
	return vsqrtq_f32(a);
#else
	int i;
	for (i = 0; i < 4; ++i)
		a[i] = sqrtf(a[i]);
	return a;
#endif
}

/* truncates */
INLINE v4i v4_to_int(v4f a)
{
#if defined(CONFIG_SSE2)
	return (v4i)_mm_cvttps_epi32(a);
#elif defined(ELAN_NEON)
	return vcvtq_s32_f32(a);
#else
	v4i r;
	int i;
	for (i = 0; i < 4; ++i)
		r[i] = (INT32)a[i];
	return r;
#endif
}

INLINE v4f v4_from_int(v4i a)
{
#if defined(CONFIG_SSE2)
	return _mm_cvtepi32_ps((__m128i)a);
#elif defined(ELAN_NEON)
	return vcvtq_f32_s32(a);
#else
	v4f r;
	int i;
	for (i = 0; i < 4; ++i)
		r[i] = (float)a[i];
	return r;
#endif
}

/**
 * Compute the power of a base from 0 to 1, excluded 0, with an error well below a step of a color
 */
INLINE v4f v4_pow(v4f base, v4f exponent)
{
	const v4i half_root = { 0x3f3504f3, 0x3f3504f3, 0x3f3504f3, 0x3f3504f3 };
	const v4i mantissa = { 0x007fffff, 0x007fffff, 0x007fffff, 0x007fffff };
	const v4i bias = { 127, 127, 127, 127 };
	v4i bits, power;
	v4f t, t2, x;

	/* logarithm of the exponent, and of the mantissa between the inverse of the square root of 2 and the square root of 2 */
	bits = (v4i)base - half_root;
	t = (v4f)((bits & mantissa) + half_root);
	t = (t - 1.0f) / (t + 1.0f);
	t2 = t * t;
	x = v4_from_int(bits >> 23) + t * (2.88539f + t2 * (0.961797f + t2 * (0.577078f + t2 * 0.412199f)));

	/* power of 2 of the integer part, and of the fraction between -0.5 and 0.5 */
	x = v4_max(x * exponent, v4_set(-126.0f));
	power = v4_to_int(x - 0.5f);
	x -= v4_from_int(power);
	x = 1.0f + x * (0.693147f + x * (0.240227f + x * (0.0555041f + x * (0.00961813f + x * 0.00133336f))));
	return x * (v4f)((power + bias) << 23);
}

#endif

