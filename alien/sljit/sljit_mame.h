/***************************************************************************

    sljit_mame.h

    Configuration of the bundled sljit for the recompilers in this core
    (MIPS III in mips3jit.c, PSX CPU in psxjit.c). sljit itself is built
    once, in sljit_mame.c.

    SLJIT_MAME_SUPPORTED is 1 on the hosts the recompilers support:
    little-endian x86 and ARM, 64-bit (x86-64, AArch64) and 32-bit (x86,
    ARMv6/ARMv7/Thumb-2), except on systems that forbid or restrict
    run-time code generation or have no mmap (3DS, PS Vita). Elsewhere it
    is 0 and sljit is not built.

***************************************************************************/

#ifndef SLJIT_MAME_H
#define SLJIT_MAME_H

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(IOS) || defined(__IOS__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE) || \
	defined(__SWITCH__) || defined(HAVE_LIBNX) || defined(_XBOX) || defined(__WINRT__)
#define SLJIT_MAME_NO_JIT
#endif
/* consoles and DOS whose C library has no mmap/pthreads (sljit's executable memory
   allocator needs them): 3DS (devkitARM), PS Vita (VitaSDK), DJGPP/MSDOS */
#if defined(_3DS) || defined(ARM11) || defined(VITA) || defined(__vita__) || defined(__psp2__) || \
	defined(__DJGPP__) || defined(MSDOS)
#define SLJIT_MAME_NO_JIT
#endif
/* ARM before v6 (Miyoo, ARMv5TE): sljit's ARM back end emits ARMv6 code */
#if defined(__arm__) && ((defined(__ARM_ARCH) && __ARM_ARCH < 6) || \
	defined(__ARM_ARCH_4__) || defined(__ARM_ARCH_4T__) || defined(__ARM_ARCH_5__) || \
	defined(__ARM_ARCH_5T__) || defined(__ARM_ARCH_5E__) || defined(__ARM_ARCH_5TE__) || \
	defined(__ARM_ARCH_5TEJ__))
#define SLJIT_MAME_NO_JIT
#endif
/* MSVC before 2013 (the 2003-2010 lanes): no recompiler, the interpreter is used */
#if defined(_MSC_VER) && _MSC_VER < 1800
#define SLJIT_MAME_NO_JIT
#endif

#if !defined(SLJIT_MAME_NO_JIT) && \
	(defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) || defined(_M_ARM64) || \
	defined(__i386__) || defined(_M_IX86) || defined(__arm__) || defined(_M_ARM)) && \
	!defined(__ARMEB__) && \
	!(defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__) && \
	!defined(MSB_FIRST)
#define SLJIT_MAME_SUPPORTED 1
#else
#define SLJIT_MAME_SUPPORTED 0
#endif

#if SLJIT_MAME_SUPPORTED
#define SLJIT_CONFIG_AUTO 1
#ifndef SLJIT_DEBUG
#define SLJIT_DEBUG 0
#endif
#define SLJIT_VERBOSE 0
/* no locks in the executable memory allocator: every recompiler generates
   and frees its code on the emulation thread, and the OpenMP and Voodoo
   threads never call sljit. Set it back to 0 before calling sljit from
   another thread, or concurrent allocations corrupt the allocator. */
#define SLJIT_SINGLE_THREADED 1
#include "sljitLir.h"

/* bytes of executable memory allocated by all the recompilers */
sljit_uw sljit_mame_code_size(void);

/* Arithmetic on vectors of four 32-bit integers or floats (sljit_mame_simd.c).
   dst, src1, src2 and src are vector registers. Only src2 of the operations
   with two operands, where src2w is present, can also be in memory. All the
   memory accesses must be aligned to 16 bytes. The lane 0 is the first one in
   memory. No operation changes the flags, or uses registers of the caller.
   To be used only if sljit_mame_has_simd() is true. */
enum {
	SLJIT_MAME_SIMD_FADD,
	SLJIT_MAME_SIMD_FSUB,
	SLJIT_MAME_SIMD_FMUL,
	SLJIT_MAME_SIMD_FDIV,
	SLJIT_MAME_SIMD_FMAX, /* src1 > src2 ? src1 : src2 */
	SLJIT_MAME_SIMD_FMIN, /* src1 < src2 ? src1 : src2 */
	SLJIT_MAME_SIMD_FCMPEQ, /* all the bits set if true, not defined for the NaN */
	SLJIT_MAME_SIMD_FCMPGT,
	SLJIT_MAME_SIMD_ADD,
	SLJIT_MAME_SIMD_SUB,
	SLJIT_MAME_SIMD_AND,
	SLJIT_MAME_SIMD_OR,
	SLJIT_MAME_SIMD_XOR,
	SLJIT_MAME_SIMD_ANDN, /* ~src1 & src2 */
	SLJIT_MAME_SIMD_CMPEQ,
	SLJIT_MAME_SIMD_CMPGT, /* signed */
	SLJIT_MAME_SIMD_MIN, /* signed */
	SLJIT_MAME_SIMD_MAX, /* signed */
	SLJIT_MAME_SIMD_MINU /* unsigned */
};
enum {
	SLJIT_MAME_SIMD_FSQRT,
	SLJIT_MAME_SIMD_FROM_S32, /* with the current rounding */
	/* truncated. If it doesn't fit, x86 gives always 0x80000000, and ARM the nearest value */
	SLJIT_MAME_SIMD_TO_S32,
	SLJIT_MAME_SIMD_MOV
};
enum {
	SLJIT_MAME_SIMD_SHL,
	SLJIT_MAME_SIMD_SHR,
	SLJIT_MAME_SIMD_SAR
};
int sljit_mame_has_simd(void);
sljit_s32 sljit_mame_emit_simd_op2(struct sljit_compiler* compiler, sljit_s32 op,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_sw src2w);
/* src1 * src2[lane]. The register tmp can be changed */
sljit_s32 sljit_mame_emit_simd_fmul_lane(struct sljit_compiler* compiler,
	sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 lane, sljit_s32 tmp);
sljit_s32 sljit_mame_emit_simd_op1(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src);
sljit_s32 sljit_mame_emit_simd_shift(struct sljit_compiler* compiler, sljit_s32 op, sljit_s32 dst, sljit_s32 src, sljit_s32 count);
/* lanes has two bits for each lane, starting from the lane 0 in the lowest ones */
sljit_s32 sljit_mame_emit_simd_shuffle(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src, sljit_s32 lanes);
/* the lanes with the bit set in the mask are from src2, the others from src1 */
sljit_s32 sljit_mame_emit_simd_blend(struct sljit_compiler* compiler, sljit_s32 dst, sljit_s32 src1, sljit_s32 src2, sljit_s32 mask);
sljit_s32 sljit_mame_emit_simd_mem(struct sljit_compiler* compiler, sljit_s32 store, sljit_s32 vreg, sljit_s32 mem, sljit_sw memw);
#endif

#endif /* SLJIT_MAME_H */

