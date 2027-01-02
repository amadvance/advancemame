// license:MIT
// copyright-holders:Stefanos Kornilios Mitsis Poiitidis, R. Belmont
/*
 *   SH-4 vector and approximation FPU instructions: FTRV, FSCA
 *
 *   Derived from https://gist.github.com/skmp/4bd7b38149fc455978b5104201573236
 *
 *   None of these is an IEEE-754 operation.  They run on one hardware
 *   block (Hitachi, US patent 6,038,582): four truncated Booth radix-4
 *   multipliers, an aligner per product, a four-input adder and a single
 *   normalise and round stage.  FIPR uses the block once and FTRV is four
 *   FIPRs.  FSCA is a microprogram of four steps that evaluates a cubic
 *   around a table node through the same multipliers, feeding product
 *   registers back in as operands.
 *
 *   The multipliers
 *     Each forms a 28-bit product from a Booth recoded operand and a
 *     multiplicand.  Partial product rows are cut below column 16 of the
 *     product, a negative row is a one's complement whose hot one is only
 *     there from column 18 up, rows 0-2 add a majority carry from column
 *     15 and rows 6-8 lose the parity of their column 16 bits.  2^19 is
 *     added and the low 20 bits are dropped.  FTRV recodes the matrix
 *     element.
 *
 *   FTRV
 *     The four products are aligned to the largest product exponent by
 *     truncation, without guard bits, added exactly, and the sum is
 *     rounded once.  A product with a zero operand, or whose biased
 *     exponents add up to 75 or less, is discarded.  An exact zero sum
 *     is +0.
 *
 *   FSCA
 *     The turn is cut into 64 nodes and a cubic around the node centre is
 *     evaluated on a 2^-26 grid.  The coefficients come from a ROM of 17
 *     words holding values derived from sin(m * pi / 32).  An instruction
 *     reads word m and word 16 - m: in an odd quadrant the two swap roles
 *     and the odd terms change sign, in the second half turn the result
 *     is negated.  The upper half of FPUL is ignored.
 */

/*
 * Differences from MAME:
 * Converted to C, and included by sh4.c, that uses it only with the flag
 * SH4_JIT_TOUKON4_EXACT_FPU, as the exact FTRV is much slower than the host
 * one. Only FTRV and FSCA are present, because FIPR and FSRRA make no
 * difference in that game. The FPSCR cause and flag fields are not updated.
 * Denormals are always zeroes, as with FPSCR.DN set. FTRV leaves infinities
 * and NaN to the host arithmetic of the caller.
 * The results are rounded by the host, that must be already in the rounding
 * mode of FPSCR. FTRV makes the Booth rows of each vector component only
 * once for the four matrix elements it multiplies, for speed.
 */

/* every product register adds this before it drops its low 20 bits */
#define SH4FPU_ROUND ((INT64)1 << 19)

/*
 * A product register p is worth p * 2^(ea + eb - SH4FPU_PRODUCT_SCALE), ea and eb being biased
 * exponents: two biases and two 23-bit fractions, less the 20 bits the register drops.
 */
#define SH4FPU_PRODUCT_SCALE ((2 * (127 + 23)) - 20)

/* the FSCA even term's constant, about 4 * pi */
#define SH4FPU_FSCA_KC 0x648340

struct sh4fpu_fsca_word {
	UINT32 c0; /* sine at the node centre */
	UINT32 l; /* sin * pi / 2: 23-bit normalised field... */
	UINT8 e; /* ...and its exponent */
	UINT16 q; /* sin * 2646 */
};

/* word m is derived from sin(m * pi / 32) */
static const struct sh4fpu_fsca_word sh4fpu_fsca_rom[17] = {
	{ 0, 0x000000, 0, 0x000 },
	{ 6577819, 0x4ed47f, 3, 0x103 },
	{ 13092290, 0x4e7352, 2, 0x204 },
	{ 19480674, 0x74bafb, 2, 0x300 },
	{ 25681450, 0x4cf16d, 1, 0x3f5 },
	{ 31634899, 0x5ec7aa, 1, 0x4df },
	{ 37283686, 0x6fb43b, 1, 0x5be },
	{ 42573411, 0x7f8d66, 1, 0x68f },
	{ 47453131, 0x47160c, 0, 0x74f },
	{ 51875851, 0x4db624, 0, 0x7fd },
	{ 55798982, 0x5396a4, 0, 0x898 },
	{ 59184735, 0x58a910, 0, 0x91d },
	{ 62000504, 0x5ce0e5, 0, 0x98c },
	{ 64219180, 0x6033bf, 0, 0x9e4 },
	{ 65819382, 0x62996b, 0, 0xa23 },
	{ 66785715, 0x640c00, 0, 0xa49 },
	{ 67108863, 0x6487ed, 0, 0xa56 }
};

/**
 * What each combination of three bits of the recoded operand puts in a row.
 */
static inline void sh4fpu_rows(INT64* rows, INT64 mul)
{
	rows[0] = 0;
	rows[1] = mul;
	rows[2] = mul;
	rows[3] = mul * 2;
	rows[4] = ~(mul * 2);
	rows[5] = ~mul;
	rows[6] = ~mul;
	rows[7] = 0;
}

/**
 * The multiplier array: rec is recoded (28 bits signed), mul is the multiplicand (25 bits signed).
 */
static inline INT64 sh4fpu_multiply(INT64 rec, INT64 mul, const INT64* rows)
{
	/* rows 0-8, the ones that get cut, are made from the low 18 bits of the recoded operand */
	UINT32 low = rec & 0x3ffff;
	INT64 r0 = rows[(low << 1) & 7];
	INT64 r1 = rows[(low >> 1) & 7] * 4;
	INT64 r2 = rows[(low >> 3) & 7] * 16;
	INT64 r3 = rows[(low >> 5) & 7] * 64;
	INT64 r4 = rows[(low >> 7) & 7] * 256;
	INT64 r5 = rows[(low >> 9) & 7] * 1024;
	INT64 r6 = rows[(low >> 11) & 7] * 4096;
	INT64 r7 = rows[(low >> 13) & 7] * 16384;
	INT64 r8 = rows[(low >> 15) & 7] * 65536;
	INT64 sum;

	sum = (r0 & ~(INT64)0xffff) + (r1 & ~(INT64)0xffff) + (r2 & ~(INT64)0xffff)
		+ (r3 & ~(INT64)0xffff) + (r4 & ~(INT64)0xffff) + (r5 & ~(INT64)0xffff)
		+ (r6 & ~(INT64)0xffff) + (r7 & ~(INT64)0xffff) + (r8 & ~(INT64)0xffff);

	/* the majority of the bits 15 of the rows 0-2 is a carry */
	sum += (((r0 & r1) | (r0 & r2) | (r1 & r2)) & 0x8000) * 2;
	/* the parity of the bits 16 of the rows 6-8 is lost */
	sum -= (r6 ^ r7 ^ r8) & 0x10000;

	/* rows 9 and up have nothing cut off, so they're taken as one ordinary product */
	return sum + (rec - ((INT32)(low << 14) >> 14)) * mul;
}

static inline INT64 sh4fpu_product(INT64 rec, INT64 mul)
{
	INT64 rows[8];

	sh4fpu_rows(rows, mul);
	return sh4fpu_multiply(rec, mul, rows) + SH4FPU_ROUND;
}

/**
 * A product register feeding a multiplier.
 */
static inline INT64 sh4fpu_latch(INT64 rec, INT64 mul)
{
	return sh4fpu_product(rec, mul) >> 23;
}

/**
 * A product going through its aligner: it's cut off, and every negative adder input gets a hot one.
 */
static inline INT64 sh4fpu_align(INT64 rec, INT64 mul, int shift)
{
	INT64 product = sh4fpu_product(rec, mul);

	return (product >> shift) + (product < 0);
}

/**
 * Sine of an angle with 65536 steps for each turn. The cosine is the sine a quarter of a turn on.
 */
static float sh4fpu_fsca(UINT32 angle)
{
	UINT32 node = ((angle + 512) >> 10) & 63;
	int swap = (node >> 4) & 1;
	int m = swap ? 16 - (node & 15) : node & 15;
	const struct sh4fpu_fsca_word* own = &sh4fpu_fsca_rom[m];
	const struct sh4fpu_fsca_word* other = &sh4fpu_fsca_rom[16 - m];

	/* the offset is from the centre of the node */
	INT64 dx = ((INT64)((angle + 512) & 1023) - 512) * 8192;
	INT64 t1 = sh4fpu_align(other->l, dx, 23 + other->e);
	INT64 t2 = sh4fpu_align(own->l, sh4fpu_latch(dx, sh4fpu_latch(SH4FPU_FSCA_KC, dx)), 27 + own->e);
	INT64 t3 = sh4fpu_align((INT64)other->q << 5, sh4fpu_latch(sh4fpu_latch(dx, dx), dx), 26);
	INT32 value = (INT64)own->c0 + (swap ? t3 - t1 : t1 - t3) - t2;

	if (node & 32)
		value = -value;

	/* the conversion is the only rounding, the scale is a power of two */
	return (float)value * (1.0f / 67108864.0f);
}

/**
 * Multiply a vector by the matrix. Return 0 without changing the vector if there are infinities or NaN.
 */
static int sh4fpu_ftrv(const UINT32* xmtrx, UINT32* fv)
{
	INT64 product[4][4];
	INT64 negative[4][4];
	int exponent[4][4];
	int greatest[4] = { 0, 0, 0, 0 };
	int i, j;

	for (j = 0; j < 4; ++j) {
		INT64 rows[8];
		UINT32 a = fv[j];
		int ea = (a >> 23) & 0xff;
		INT64 fa = (a & 0x7fffff) | 0x800000;

		if (ea == 0xff)
			return 0;
		sh4fpu_rows(rows, fa);
		for (i = 0; i < 4; ++i) {
			UINT32 b = xmtrx[j * 4 + i];
			int eb = (b >> 23) & 0xff;

			if (eb == 0xff)
				return 0;
			product[i][j] = 0;
			negative[i][j] = 0;
			exponent[i][j] = 0;
			if (!ea || !eb || ea + eb <= 75)
				continue;
			product[i][j] = (sh4fpu_multiply((b & 0x7fffff) | 0x800000, fa, rows) + SH4FPU_ROUND) >> 20;
			negative[i][j] = -(INT64)((a ^ b) >> 31);
			exponent[i][j] = ea + eb;
			if (greatest[i] < ea + eb)
				greatest[i] = ea + eb;
		}
	}

	for (i = 0; i < 4; ++i) {
		INT64 sum = 0;
		union {
			float f;
			UINT32 u;
		} result;
		int e;

		for (j = 0; j < 4; ++j) {
			int shift = greatest[i] - exponent[i][j];
			/* it's the magnitude that gets cut off, and nothing is left of its 28 bits after 31 */
			INT64 p = product[i][j] >> (shift < 32 ? shift : 31);

			/* negate if negative is -1 */
			sum += (p ^ negative[i][j]) - negative[i][j];
		}

		/* this is the only rounding, the exponent is adjusted apart */
		result.f = (float)sum;
		if (sum) {
			e = ((result.u >> 23) & 0xff) + greatest[i] - SH4FPU_PRODUCT_SCALE;
			if (e < 1)
				result.u &= 0x80000000;
			else if (e >= 255)
				result.u = (result.u & 0x80000000) | (fegetround() == FE_TOWARDZERO ? 0x7f7fffff : 0x7f800000);
			else
				result.u = (result.u & 0x807fffff) | ((UINT32)e << 23);
		}
		fv[i] = result.u;
	}
	return 1;
}

