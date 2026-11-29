// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/***************************************************************************

    voodsimd.h

    SIMD helpers for the Voodoo texture pipeline.

    Three implementations are selected at compile time, with the same
    detection of advance/lib/portable.h:
      VOODOO_SSE2   - x86-64, or x86-32 compiled with SSE2, 128-bit vectors
      VOODOO_NEON   - AArch64 NEON, 128-bit vectors
      VOODOO_NEON32 - ARM 32-bit NEON, 64-bit vectors to keep more registers
                      available, as the 32-bit NEON has half of them; a
                      128-bit version measured the same on a Raspberry Pi 4
    Otherwise the plain C version is used.

    All the implementations return exactly the same values of the original
    bilinear filter of TEXTURE_PIPELINE(), with the same weights and
    truncations.

    Decoding the 16-bit texels with SIMD instead of the 64K-entry lookup
    tables was measured slower on x86-64 and not faster on ARM 32-bit, so
    the texels are still decoded with the tables.

***************************************************************************/

#ifndef __VOODSIMD_H__
#define __VOODSIMD_H__

#if defined(__x86_64__) || (defined(__i386__) && defined(__SSE2__))
#define VOODOO_SSE2 1
#include <emmintrin.h>
#elif defined(__aarch64__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
#define VOODOO_NEON 1
#include <arm_neon.h>
#elif defined(__arm__) && (defined(__ARM_NEON) || defined(__ARM_NEON__))
#define VOODOO_NEON32 1
#include <arm_neon.h>
#endif


/***************************************************************************
    BILINEAR WEIGHTS
***************************************************************************/

/*
    The weights of the four texels, as computed by the original code. The
    last one makes the sum exactly 0x100, so every weighted channel sum fits
    in 16 bits (at most 0xff * 0x100), and so does every partial sum.
*/
#define VOODOO_BILINEAR_WEIGHTS(sfrac, tfrac, f0, f1, f2, f3)	\
	do {														\
		(f0) = ((0x100 - (sfrac)) * (0x100 - (tfrac))) >> 8;	\
		(f1) = ((sfrac) * (0x100 - (tfrac))) >> 8;				\
		(f2) = ((0x100 - (sfrac)) * (tfrac)) >> 8;				\
		(f3) = 0x100 - (f0) - (f1) - (f2);						\
	} while (0)


/***************************************************************************
    SSE2
***************************************************************************/

#if defined(VOODOO_SSE2)

INLINE UINT32 voodoo_bilinear(UINT32 t0, UINT32 t1, UINT32 t2, UINT32 t3, UINT32 sfrac, UINT32 tfrac)
{
	const __m128i zero = _mm_setzero_si128();
	UINT32 f0, f1, f2, f3;
	__m128i w01, w23, t01, t23, sum;

	VOODOO_BILINEAR_WEIGHTS(sfrac, tfrac, f0, f1, f2, f3);

	/* broadcast the weights: f0 x4, f1 x4 and f2 x4, f3 x4 */
	w01 = _mm_cvtsi32_si128(f0 | (f1 << 16));
	w23 = _mm_cvtsi32_si128(f2 | (f3 << 16));
	w01 = _mm_unpacklo_epi16(w01, w01);
	w23 = _mm_unpacklo_epi16(w23, w23);
	w01 = _mm_unpacklo_epi32(w01, w01);
	w23 = _mm_unpacklo_epi32(w23, w23);

	/* expand the channels to 16 bits: t0 t1 and t2 t3 */
	t01 = _mm_unpacklo_epi8(_mm_unpacklo_epi32(_mm_cvtsi32_si128(t0), _mm_cvtsi32_si128(t1)), zero);
	t23 = _mm_unpacklo_epi8(_mm_unpacklo_epi32(_mm_cvtsi32_si128(t2), _mm_cvtsi32_si128(t3)), zero);

	/* weighted sum; no overflow as explained above */
	sum = _mm_add_epi16(_mm_mullo_epi16(t01, w01), _mm_mullo_epi16(t23, w23));
	sum = _mm_add_epi16(sum, _mm_srli_si128(sum, 8));
	sum = _mm_srli_epi16(sum, 8);

	return _mm_cvtsi128_si32(_mm_packus_epi16(sum, sum));
}


/***************************************************************************
    NEON (AArch64, 128-bit)
***************************************************************************/

#elif defined(VOODOO_NEON)

INLINE UINT32 voodoo_bilinear(UINT32 t0, UINT32 t1, UINT32 t2, UINT32 t3, UINT32 sfrac, UINT32 tfrac)
{
	UINT32 f0, f1, f2, f3;
	uint8x16_t t;
	uint16x8_t w01, w23, sum;
	uint16x4_t half;

	VOODOO_BILINEAR_WEIGHTS(sfrac, tfrac, f0, f1, f2, f3);
	w01 = vcombine_u16(vdup_n_u16(f0), vdup_n_u16(f1));
	w23 = vcombine_u16(vdup_n_u16(f2), vdup_n_u16(f3));

	/* t0 t1 t2 t3 in the 32-bit lanes */
	t = vreinterpretq_u8_u32(vcombine_u32(vset_lane_u32(t1, vdup_n_u32(t0), 1), vset_lane_u32(t3, vdup_n_u32(t2), 1)));

	/* weighted sum of t0 t1 and t2 t3; no overflow as explained above */
	sum = vmulq_u16(vmovl_u8(vget_low_u8(t)), w01);
	sum = vmlaq_u16(sum, vmovl_high_u8(t), w23);
	half = vadd_u16(vget_low_u16(sum), vget_high_u16(sum));

	return vget_lane_u32(vreinterpret_u32_u8(vshrn_n_u16(vcombine_u16(half, half), 8)), 0);
}


/***************************************************************************
    NEON32 (ARM 32-bit, 64-bit vectors)
***************************************************************************/

#elif defined(VOODOO_NEON32)

INLINE UINT32 voodoo_bilinear(UINT32 t0, UINT32 t1, UINT32 t2, UINT32 t3, UINT32 sfrac, UINT32 tfrac)
{
	UINT32 f0, f1, f2, f3;
	uint16x8_t t01 = vmovl_u8(vreinterpret_u8_u32(vset_lane_u32(t1, vdup_n_u32(t0), 1)));
	uint16x8_t t23 = vmovl_u8(vreinterpret_u8_u32(vset_lane_u32(t3, vdup_n_u32(t2), 1)));
	uint16x4_t sum;

	VOODOO_BILINEAR_WEIGHTS(sfrac, tfrac, f0, f1, f2, f3);

	/* weighted sum with the scalar multiply-accumulate on the 64-bit halves; */
	/* no overflow as explained above */
	sum = vmul_n_u16(vget_low_u16(t01), f0);
	sum = vmla_n_u16(sum, vget_high_u16(t01), f1);
	sum = vmla_n_u16(sum, vget_low_u16(t23), f2);
	sum = vmla_n_u16(sum, vget_high_u16(t23), f3);

	return vget_lane_u32(vreinterpret_u32_u8(vshrn_n_u16(vcombine_u16(sum, sum), 8)), 0);
}


/***************************************************************************
    PLAIN C
***************************************************************************/

#else

/* two channels at a time in the 16-bit halves of a 32-bit value, as the original code */
INLINE UINT32 voodoo_bilinear(UINT32 t0, UINT32 t1, UINT32 t2, UINT32 t3, UINT32 sfrac, UINT32 tfrac)
{
	UINT32 f0, f1, f2, f3;
	UINT32 ag, rb;

	VOODOO_BILINEAR_WEIGHTS(sfrac, tfrac, f0, f1, f2, f3);

	ag = ((t0 >> 8) & 0x00ff00ff) * f0;
	rb = (t0 & 0x00ff00ff) * f0;
	ag += ((t1 >> 8) & 0x00ff00ff) * f1;
	rb += (t1 & 0x00ff00ff) * f1;
	ag += ((t2 >> 8) & 0x00ff00ff) * f2;
	rb += (t2 & 0x00ff00ff) * f2;
	ag += ((t3 >> 8) & 0x00ff00ff) * f3;
	rb += (t3 & 0x00ff00ff) * f3;

	return (ag & 0xff00ff00) | ((rb >> 8) & 0x00ff00ff);
}

#endif

#endif
