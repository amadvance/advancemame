// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sony/Toshiba R5900 "Emotion Engine" core.
 *
 * MIPS III CPU with 128-bit general registers, the multimedia instructions
 * working on them, a second multiply/divide pipeline, and a single precision
 * floating point unit without infinities, not-a-numbers and denormals.
 *
 * The exception vectors are not emulated. The system calls, the interrupts
 * and the returns from exception call a hook of the machine, that implements
 * the kernel in C.
 *
 * There is an interpreter, and a recompiler in r5900jit.c.
 */

/*
 * Differences from MAME:
 *
 * MAME emulates the R5900 as a variant of the MIPS III core, without a large
 * part of the multimedia instructions. This is an independent implementation,
 * because the 128-bit registers, the direct access to the memory and the
 * kernel in C have nothing in common with the other MIPS CPUs.
 */

#include <math.h>
#include <stddef.h>
#include "driver.h"
#include "debugger.h"
#include "r5900.h"

#if defined(__SSE2__)
#include <emmintrin.h>
#endif

#define RS ((op >> 21) & 31)
#define RT ((op >> 16) & 31)
#define RD ((op >> 11) & 31)
#define SHAMT ((op >> 6) & 31)
#define SIMM ((INT16)op)
#define UIMM ((UINT16)op)

#define FS RD
#define FT RT
#define FD SHAMT

static struct r5900_state r5900;
static struct r5900_config config;
static int r5900_icount;
static int slice_cycles;
static int cop0_condition;
static int executing;

/*
 * Direct access table with a granularity of 1 MB. The entries are biased to
 * be added to the full virtual address. An entry of 0 calls the hooks.
 */
static FPTR page_table[4096];

struct r5900_state* r5900_get_state(void)
{
	return &r5900;
}

void r5900_map(UINT32 address, UINT32 size, void* base)
{
	UINT32 i;

	for (i = 0; i < size >> 20; ++i)
		page_table[(address >> 20) + i] = base ? (FPTR)base - address : 0;
}

void r5900_set_cop0_condition(int condition)
{
	cop0_condition = condition;
}

void r5900_end_slice(int idle)
{
	if (!executing)
		return;

	if (!idle)
		slice_cycles -= r5900_icount;
	r5900_icount = 0;
}

int r5900_elapsed(void)
{
	return executing ? slice_cycles - r5900_icount : 0;
}

static void jit_invalidate(void);

void r5900_flush_code(void)
{
	jit_invalidate();
}

UINT32 r5900_fp_enter(void)
{
#if defined(__SSE2__)
	UINT32 mode = _mm_getcsr();
	_mm_setcsr(0xffc0); /* all masked, round to zero, flush to zero, denormals are zero */
	return mode;
#elif defined(__aarch64__)
	UINT64 mode;
	__asm__ __volatile__ ("mrs %0, fpcr" : "=r" (mode));
	__asm__ __volatile__ ("msr fpcr, %0" : : "r" ((UINT64)0x01c00000));
	return mode;
#else
	return 0;
#endif
}

UINT32 r5900_fp_host(void)
{
#if defined(__SSE2__)
	UINT32 mode = _mm_getcsr();
	_mm_setcsr(0x1f80);
	return mode;
#elif defined(__aarch64__)
	UINT64 mode;
	__asm__ __volatile__ ("mrs %0, fpcr" : "=r" (mode));
	__asm__ __volatile__ ("msr fpcr, %0" : : "r" ((UINT64)0));
	return mode;
#else
	return 0;
#endif
}

void r5900_fp_leave(UINT32 mode)
{
#if defined(__SSE2__)
	_mm_setcsr(mode & ~0x3f);
#elif defined(__aarch64__)
	__asm__ __volatile__ ("msr fpcr, %0" : : "r" ((UINT64)mode));
#endif
}

static UINT32 physical(UINT32 address)
{
	/* uncached and accelerated window, with the hardware registers in place */
	if (address >= 0x30100000 && address < 0x32000000)
		return address - 0x30000000;
	return address & 0x1fffffff;
}

#define DIRECT(address) (page_table[(address) >> 20])

#define READ_FUNC(name, type, size) \
	static inline type name(UINT32 address) \
	{ \
		FPTR base = DIRECT(address); \
		if (base) \
		return *(type*)(base + address); \
		return config.read(physical(address), size); \
	}

#define WRITE_FUNC(name, type, size) \
	static inline void name(UINT32 address, type data) \
	{ \
		FPTR base = DIRECT(address); \
		if (base) \
		*(type*)(base + address) = data; \
		else \
		config.write(physical(address), data, size); \
	}

READ_FUNC(read8, UINT8, 1)
READ_FUNC(read16, UINT16, 2)
READ_FUNC(read32, UINT32, 4)
READ_FUNC(read64, UINT64, 8)
WRITE_FUNC(write8, UINT8, 1)
WRITE_FUNC(write16, UINT16, 2)
WRITE_FUNC(write32, UINT32, 4)
WRITE_FUNC(write64, UINT64, 8)

static inline void read_quad(UINT32 address, r5900_quad* data)
{
	FPTR base;

	address &= ~0xf;
	base = DIRECT(address);
	if (base)
		*data = *(r5900_quad*)(base + address);
	else
		config.read_quad(physical(address), data);
}

static inline void write_quad(UINT32 address, const r5900_quad* data)
{
	FPTR base;

	address &= ~0xf;
	base = DIRECT(address);
	if (base)
		*(r5900_quad*)(base + address) = *data;
	else
		config.write_quad(physical(address), data);
}

static inline int interrupt_enabled(void)
{
	return (r5900.cop0[R5900_COP0_STATUS] & (R5900_SR_IE | R5900_SR_EIE | R5900_SR_EXL | R5900_SR_ERL)) == (R5900_SR_IE | R5900_SR_EIE);
}

/**
 * Must be called only out of a delay slot.
 */
static void check_interrupt(void)
{
	if (r5900.irq_state && interrupt_enabled()) {
		config.interrupt(&r5900);
		r5900.npc = r5900.pc + 4;
	}
}

/*
 * Set to check for the interrupt at the next instruction boundary. It avoids
 * to test the line at every instruction.
 */
static int irq_check;

void r5900_set_irq(int state)
{
	r5900.irq_state = state;
	if (state)
		irq_check = 1;
}

#define FP_MAX 0x7f7fffff

/**
 * Convert the values not representable in IEEE 754 to the nearest one.
 */
static inline float fp_clamp(UINT32 v)
{
	union {
		UINT32 u;
		float f;
	} c;

	c.u = v;
	if ((v & 0x7f800000) == 0x7f800000)
		c.u = (v & 0x80000000) | FP_MAX;
	else if ((v & 0x7f800000) == 0)
		c.u = v & 0x80000000;
	return c.f;
}

static inline UINT32 fp_bits(float f)
{
	union {
		UINT32 u;
		float f;
	} c;

	c.f = f;
	return c.u;
}

static UINT32 fp_to_int(UINT32 v)
{
	UINT32 exponent = (v >> 23) & 0xff;

	if (exponent >= 0x9e)
		return (v & 0x80000000) ? 0x80000000 : 0x7fffffff;
	return (INT32)fp_clamp(v);
}

static void cop1_single(UINT32 op)
{
	UINT32 s = R5900_FPR(&r5900, FS);
	UINT32 t = R5900_FPR(&r5900, FT);
	UINT32 r;
	int condition;

	switch (op & 0x3f) {
	case 0x00 : /* ADD.S */
		r = fp_bits(fp_clamp(s) + fp_clamp(t));
		break;
	case 0x01 : /* SUB.S */
		r = fp_bits(fp_clamp(s) - fp_clamp(t));
		break;
	case 0x02 : /* MUL.S */
		r = fp_bits(fp_clamp(s) * fp_clamp(t));
		break;
	case 0x03 : /* DIV.S */
		if ((t & 0x7f800000) == 0)
			r = ((s ^ t) & 0x80000000) | FP_MAX;
		else
			r = fp_bits(fp_clamp(s) / fp_clamp(t));
		break;
	case 0x04 : /* SQRT.S */
		r = fp_bits(sqrtf(fp_clamp(t & 0x7fffffff)));
		break;
	case 0x05 : /* ABS.S */
		r = s & 0x7fffffff;
		break;
	case 0x06 : /* MOV.S */
		r = s;
		break;
	case 0x07 : /* NEG.S */
		r = s ^ 0x80000000;
		break;
	case 0x16 : /* RSQRT.S */
		if ((t & 0x7f800000) == 0)
			r = ((s ^ t) & 0x80000000) | FP_MAX;
		else
			r = fp_bits(fp_clamp(s) / sqrtf(fp_clamp(t & 0x7fffffff)));
		break;
	case 0x18 : /* ADDA.S */
		r5900.acc = fp_bits(fp_clamp(s) + fp_clamp(t));
		return;
	case 0x19 : /* SUBA.S */
		r5900.acc = fp_bits(fp_clamp(s) - fp_clamp(t));
		return;
	case 0x1a : /* MULA.S */
		r5900.acc = fp_bits(fp_clamp(s) * fp_clamp(t));
		return;
	case 0x1c : /* MADD.S */
		r = fp_bits(fp_clamp(r5900.acc) + fp_clamp(s) * fp_clamp(t));
		break;
	case 0x1d : /* MSUB.S */
		r = fp_bits(fp_clamp(r5900.acc) - fp_clamp(s) * fp_clamp(t));
		break;
	case 0x1e : /* MADDA.S */
		r5900.acc = fp_bits(fp_clamp(r5900.acc) + fp_clamp(s) * fp_clamp(t));
		return;
	case 0x1f : /* MSUBA.S */
		r5900.acc = fp_bits(fp_clamp(r5900.acc) - fp_clamp(s) * fp_clamp(t));
		return;
	case 0x0d : /* TRUNC.W.S */
	case 0x24 : /* CVT.W.S */
		r = fp_to_int(s);
		break;
	case 0x28 : /* MAX.S */
		r = fp_clamp(s) > fp_clamp(t) ? s : t;
		break;
	case 0x29 : /* MIN.S */
		r = fp_clamp(s) < fp_clamp(t) ? s : t;
		break;
	case 0x30 : /* C.F.S */
		condition = 0;
		goto compare;
	case 0x32 : /* C.EQ.S */
		condition = fp_clamp(s) == fp_clamp(t);
		goto compare;
	case 0x34 : /* C.LT.S */
	case 0x3c :
		condition = fp_clamp(s) < fp_clamp(t);
		goto compare;
	case 0x36 : /* C.LE.S */
	case 0x3e :
		condition = fp_clamp(s) <= fp_clamp(t);
compare:
		if (condition)
			r5900.fcr31 |= R5900_FCR31_C;
		else
			r5900.fcr31 &= ~R5900_FCR31_C;
		return;
	default :
		logerror("r5900: Unknown COP1.S %08x at %08x\n", op, r5900.ppc);
		return;
	}

	R5900_FPR(&r5900, FD) = r;
}

/**
 * Coprocessor 1 without the branches.
 */
static void cop1(UINT32 op)
{
	switch (RS) {
	case 0x00 : /* MFC1 */
		if (RT)
			r5900.r[RT].sd[0] = (INT32)R5900_FPR(&r5900, FS);
		break;
	case 0x02 : /* CFC1 */
		if (RT)
			r5900.r[RT].sd[0] = FS < 16 ? 0x2e30 : (INT32)(r5900.fcr31 | 0x01000001);
		break;
	case 0x04 : /* MTC1 */
		R5900_FPR(&r5900, FS) = r5900.r[RT].w[0];
		break;
	case 0x06 : /* CTC1 */
		if (FS == 31)
			r5900.fcr31 = r5900.r[RT].w[0] & 0x0083c078;
		break;
	case 0x10 :
		cop1_single(op);
		break;
	case 0x14 : /* CVT.S.W */
		if ((op & 0x3f) == 0x20)
			R5900_FPRF(&r5900, FD) = (INT32)R5900_FPR(&r5900, FS);
		break;
	default :
		logerror("r5900: Unknown COP1 %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

/**
 * Performance counters. They are able to count different events, but the games use only the
 * one of the clocks.
 */
static UINT32 perf_time(void)
{
	return (r5900.cop0[R5900_COP0_PERF] & R5900_PERF_ENABLE) ? (UINT32)activecpu_gettotalcycles64() : 0;
}

static UINT32 perf_read(UINT32 op)
{
	if (op & 1)
		return r5900.perf[(op >> 1) & 1] + perf_time();

	return r5900.cop0[R5900_COP0_PERF];
}

static void perf_write(UINT32 op, UINT32 data)
{
	if (op & 1) {
		r5900.perf[(op >> 1) & 1] = data - perf_time();
	} else {
		UINT32 time = perf_time();
		r5900.cop0[R5900_COP0_PERF] = data;
		time -= perf_time();
		r5900.perf[0] += time;
		r5900.perf[1] += time;
	}
}

static void cop0(UINT32 op)
{
	switch (RS) {
	case 0x00 : /* MFC0 */
		if (RD == R5900_COP0_PERF) {
			if (RT)
				r5900.r[RT].sd[0] = (INT32)perf_read(op);
			break;
		}
		if (RD == R5900_COP0_COUNT)
			r5900.cop0[R5900_COP0_COUNT] = activecpu_gettotalcycles64();
		if (RT)
			r5900.r[RT].sd[0] = (INT32)r5900.cop0[RD];
		break;
	case 0x04 : /* MTC0 */
		if (RD == R5900_COP0_PERF) {
			perf_write(op, r5900.r[RT].w[0]);
			break;
		}
		r5900.cop0[RD] = r5900.r[RT].w[0];
		if (RD == R5900_COP0_STATUS)
			irq_check = 1;
		break;
	case 0x10 :
		switch (op & 0x3f) {
		case 0x18 : /* ERET */
			config.eret(&r5900);
			r5900.npc = r5900.pc + 4;
			irq_check = 1;
			break;
		case 0x38 : /* EI */
			r5900.cop0[R5900_COP0_STATUS] |= R5900_SR_EIE;
			irq_check = 1;
			break;
		case 0x39 : /* DI */
			r5900.cop0[R5900_COP0_STATUS] &= ~R5900_SR_EIE;
			break;
		}
		break;
	default :
		logerror("r5900: Unknown COP0 %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

static void mult(int pipe, UINT32 rd, INT64 r)
{
	r5900.lo.sd[pipe] = (INT32)r;
	r5900.hi.sd[pipe] = (INT32)(r >> 32);
	if (rd)
		r5900.r[rd].d[0] = r5900.lo.d[pipe];
}

static INT64 accumulator(int pipe)
{
	return (INT64)(((UINT64)r5900.hi.w[pipe * 2] << 32) | r5900.lo.w[pipe * 2]);
}

static void divide(int pipe, INT32 a, INT32 b)
{
	if (b == 0) {
		r5900.lo.sd[pipe] = a < 0 ? 1 : -1;
		r5900.hi.sd[pipe] = a;
	} else if (b == -1) {
		/* avoid the overflow trap of the host */
		r5900.lo.sd[pipe] = (INT32)(0 - (UINT32)a);
		r5900.hi.sd[pipe] = 0;
	} else {
		r5900.lo.sd[pipe] = a / b;
		r5900.hi.sd[pipe] = a % b;
	}
}

static void divide_unsigned(int pipe, UINT32 a, UINT32 b)
{
	if (b == 0) {
		r5900.lo.sd[pipe] = -1;
		r5900.hi.sd[pipe] = (INT32)a;
	} else {
		r5900.lo.sd[pipe] = (INT32)(a / b);
		r5900.hi.sd[pipe] = (INT32)(a % b);
	}
}

static inline INT32 sat8(INT32 v)
{
	return v > 127 ? 127 : v < -128 ? -128 : v;
}

static inline INT32 sat16(INT32 v)
{
	return v > 32767 ? 32767 : v < -32768 ? -32768 : v;
}

static inline INT64 sat32(INT64 v)
{
	return v > 0x7fffffffLL ? 0x7fffffffLL : v < -0x80000000LL ? -0x80000000LL : v;
}

#define EACH(n, expression) \
	do { \
		int i; \
		for (i = 0; i < n; ++i) \
		expression; \
	} while (0)

/**
 * Copy the 32-bit results of the multiplications to the destination.
 */
static void product_result(r5900_quad* d)
{
	d->w[0] = r5900.lo.w[0];
	d->w[1] = r5900.hi.w[0];
	d->w[2] = r5900.lo.w[2];
	d->w[3] = r5900.hi.w[2];
}

/**
 * Get the word of LO and HI receiving the product of the specified half-word.
 */
static inline UINT32* product_word(int i)
{
	return (i & 2) ? &r5900.hi.w[(i & 1) | ((i >> 1) & 2)] : &r5900.lo.w[(i & 1) | ((i >> 1) & 2)];
}

static void mmi0(UINT32 op, const r5900_quad* s, const r5900_quad* t, r5900_quad* d)
{
	switch (SHAMT) {
	case 0x00 : EACH(4, d->w[i] = s->w[i] + t->w[i]); break; /* PADDW */
	case 0x01 : EACH(4, d->w[i] = s->w[i] - t->w[i]); break; /* PSUBW */
	case 0x02 : EACH(4, d->w[i] = s->sw[i] > t->sw[i] ? ~0 : 0); break; /* PCGTW */
	case 0x03 : EACH(4, d->sw[i] = s->sw[i] > t->sw[i] ? s->sw[i] : t->sw[i]); break; /* PMAXW */
	case 0x04 : EACH(8, d->h[i] = s->h[i] + t->h[i]); break; /* PADDH */
	case 0x05 : EACH(8, d->h[i] = s->h[i] - t->h[i]); break; /* PSUBH */
	case 0x06 : EACH(8, d->h[i] = s->sh[i] > t->sh[i] ? ~0 : 0); break; /* PCGTH */
	case 0x07 : EACH(8, d->sh[i] = s->sh[i] > t->sh[i] ? s->sh[i] : t->sh[i]); break; /* PMAXH */
	case 0x08 : EACH(16, d->b[i] = s->b[i] + t->b[i]); break; /* PADDB */
	case 0x09 : EACH(16, d->b[i] = s->b[i] - t->b[i]); break; /* PSUBB */
	case 0x0a : EACH(16, d->b[i] = s->sb[i] > t->sb[i] ? ~0 : 0); break; /* PCGTB */
	case 0x10 : EACH(4, d->sw[i] = sat32((INT64)s->sw[i] + t->sw[i])); break; /* PADDSW */
	case 0x11 : EACH(4, d->sw[i] = sat32((INT64)s->sw[i] - t->sw[i])); break; /* PSUBSW */
	case 0x12 : EACH(2, (d->w[i * 2] = t->w[i], d->w[i * 2 + 1] = s->w[i])); break; /* PEXTLW */
	case 0x13 : EACH(2, (d->w[i] = t->w[i * 2], d->w[i + 2] = s->w[i * 2])); break; /* PPACW */
	case 0x14 : EACH(8, d->sh[i] = sat16(s->sh[i] + t->sh[i])); break; /* PADDSH */
	case 0x15 : EACH(8, d->sh[i] = sat16(s->sh[i] - t->sh[i])); break; /* PSUBSH */
	case 0x16 : EACH(4, (d->h[i * 2] = t->h[i], d->h[i * 2 + 1] = s->h[i])); break; /* PEXTLH */
	case 0x17 : EACH(4, (d->h[i] = t->h[i * 2], d->h[i + 4] = s->h[i * 2])); break; /* PPACH */
	case 0x18 : EACH(16, d->sb[i] = sat8(s->sb[i] + t->sb[i])); break; /* PADDSB */
	case 0x19 : EACH(16, d->sb[i] = sat8(s->sb[i] - t->sb[i])); break; /* PSUBSB */
	case 0x1a : EACH(8, (d->b[i * 2] = t->b[i], d->b[i * 2 + 1] = s->b[i])); break; /* PEXTLB */
	case 0x1b : EACH(8, (d->b[i] = t->b[i * 2], d->b[i + 8] = s->b[i * 2])); break; /* PPACB */
	case 0x1e : /* PEXT5 */
		EACH(4, d->w[i] = ((t->w[i] & 0x1f) << 3) | ((t->w[i] & 0x3e0) << 6) | ((t->w[i] & 0x7c00) << 9) | ((t->w[i] & 0x8000) << 16));
		break;
	case 0x1f : /* PPAC5 */
		EACH(4, d->w[i] = ((t->w[i] >> 3) & 0x1f) | ((t->w[i] >> 6) & 0x3e0) | ((t->w[i] >> 9) & 0x7c00) | ((t->w[i] >> 16) & 0x8000));
		break;
	default :
		logerror("r5900: Unknown MMI0 %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

static void mmi1(UINT32 op, const r5900_quad* s, const r5900_quad* t, r5900_quad* d)
{
	switch (SHAMT) {
	case 0x01 : EACH(4, d->w[i] = t->w[i] == 0x80000000 ? 0x7fffffff : t->sw[i] < 0 ? -t->sw[i] : t->sw[i]); break; /* PABSW */
	case 0x02 : EACH(4, d->w[i] = s->w[i] == t->w[i] ? ~0 : 0); break; /* PCEQW */
	case 0x03 : EACH(4, d->sw[i] = s->sw[i] < t->sw[i] ? s->sw[i] : t->sw[i]); break; /* PMINW */
	case 0x04 : EACH(4, (d->h[i] = s->h[i] - t->h[i], d->h[i + 4] = s->h[i + 4] + t->h[i + 4])); break; /* PADSBH */
	case 0x05 : EACH(8, d->sh[i] = sat16(t->sh[i] < 0 ? -t->sh[i] : t->sh[i])); break; /* PABSH */
	case 0x06 : EACH(8, d->h[i] = s->h[i] == t->h[i] ? ~0 : 0); break; /* PCEQH */
	case 0x07 : EACH(8, d->sh[i] = s->sh[i] < t->sh[i] ? s->sh[i] : t->sh[i]); break; /* PMINH */
	case 0x0a : EACH(16, d->b[i] = s->b[i] == t->b[i] ? ~0 : 0); break; /* PCEQB */
	case 0x10 : EACH(4, d->w[i] = s->w[i] + t->w[i] < s->w[i] ? ~0 : s->w[i] + t->w[i]); break; /* PADDUW */
	case 0x11 : EACH(4, d->w[i] = s->w[i] < t->w[i] ? 0 : s->w[i] - t->w[i]); break; /* PSUBUW */
	case 0x12 : EACH(2, (d->w[i * 2] = t->w[i + 2], d->w[i * 2 + 1] = s->w[i + 2])); break; /* PEXTUW */
	case 0x14 : EACH(8, d->h[i] = s->h[i] + t->h[i] > 0xffff ? 0xffff : s->h[i] + t->h[i]); break; /* PADDUH */
	case 0x15 : EACH(8, d->h[i] = s->h[i] < t->h[i] ? 0 : s->h[i] - t->h[i]); break; /* PSUBUH */
	case 0x16 : EACH(4, (d->h[i * 2] = t->h[i + 4], d->h[i * 2 + 1] = s->h[i + 4])); break; /* PEXTUH */
	case 0x18 : EACH(16, d->b[i] = s->b[i] + t->b[i] > 0xff ? 0xff : s->b[i] + t->b[i]); break; /* PADDUB */
	case 0x19 : EACH(16, d->b[i] = s->b[i] < t->b[i] ? 0 : s->b[i] - t->b[i]); break; /* PSUBUB */
	case 0x1a : EACH(8, (d->b[i * 2] = t->b[i + 8], d->b[i * 2 + 1] = s->b[i + 8])); break; /* PEXTUB */
	case 0x1b : /* QFSRV */
		EACH(16, d->b[i] = i + r5900.sa < 16 ? t->b[i + r5900.sa] : s->b[i + r5900.sa - 16]);
		break;
	default :
		logerror("r5900: Unknown MMI1 %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

static void mmi2(UINT32 op, const r5900_quad* s, const r5900_quad* t, r5900_quad* d)
{
	int k;

	switch (SHAMT) {
	case 0x00 : /* PMADDW */
	case 0x04 : /* PMSUBW */
	case 0x0c : /* PMULTW */
		for (k = 0; k < 2; ++k) {
			INT64 r = (INT64)s->sw[k * 2] * t->sw[k * 2];
			if (SHAMT == 0x00)
				r = accumulator(k) + r;
			else if (SHAMT == 0x04)
				r = accumulator(k) - r;
			r5900.lo.sd[k] = (INT32)r;
			r5900.hi.sd[k] = (INT32)(r >> 32);
			d->sd[k] = r;
		}
		break;
	case 0x02 : EACH(2, d->sd[i] = (INT32)(t->w[i * 2] << (s->w[i * 2] & 31))); break; /* PSLLVW */
	case 0x03 : EACH(2, d->sd[i] = (INT32)(t->w[i * 2] >> (s->w[i * 2] & 31))); break; /* PSRLVW */
	case 0x08 : *d = r5900.hi; break; /* PMFHI */
	case 0x09 : *d = r5900.lo; break; /* PMFLO */
	case 0x0a : EACH(4, (d->h[i * 2] = t->h[i], d->h[i * 2 + 1] = s->h[i + 4])); break; /* PINTH */
	case 0x0d : /* PDIVW */
		divide(0, s->sw[0], t->sw[0]);
		divide(1, s->sw[2], t->sw[2]);
		break;
	case 0x0e : d->d[0] = t->d[0]; d->d[1] = s->d[0]; break; /* PCPYLD */
	case 0x10 : /* PMADDH */
		EACH(8, *product_word(i) += s->sh[i] * t->sh[i]);
		product_result(d);
		break;
	case 0x14 : /* PMSUBH */
		EACH(8, *product_word(i) -= s->sh[i] * t->sh[i]);
		product_result(d);
		break;
	case 0x1c : /* PMULTH */
		EACH(8, *product_word(i) = s->sh[i] * t->sh[i]);
		product_result(d);
		break;
	case 0x11 : /* PHMADH */
	case 0x15 : /* PHMSBH */
		for (k = 0; k < 8; k += 2) {
			UINT32 a = s->sh[k + 1] * t->sh[k + 1];
			UINT32 b = s->sh[k] * t->sh[k];
			*product_word(k) = SHAMT == 0x11 ? a + b : a - b;
			*product_word(k + 1) = SHAMT == 0x11 ? a : ~a;
		}
		product_result(d);
		break;
	case 0x12 : EACH(2, d->d[i] = s->d[i] & t->d[i]); break; /* PAND */
	case 0x13 : EACH(2, d->d[i] = s->d[i] ^ t->d[i]); break; /* PXOR */
	case 0x1a : EACH(8, d->h[i] = t->h[(i & 1) ? i : i ^ 2]); break; /* PEXEH */
	case 0x1b : EACH(8, d->h[i] = t->h[i ^ 3]); break; /* PREVH */
	case 0x1d : /* PDIVBW */
		for (k = 0; k < 4; ++k) {
			INT32 a = s->sw[k];
			INT32 b = t->sh[0];
			if (b == 0) {
				r5900.lo.w[k] = a < 0 ? 1 : -1;
				r5900.hi.w[k] = a;
			} else if (b == -1) {
				r5900.lo.w[k] = 0 - (UINT32)a;
				r5900.hi.w[k] = 0;
			} else {
				r5900.lo.w[k] = a / b;
				r5900.hi.w[k] = a % b;
			}
		}
		break;
	case 0x1e : d->w[0] = t->w[2]; d->w[1] = t->w[1]; d->w[2] = t->w[0]; d->w[3] = t->w[3]; break; /* PEXEW */
	case 0x1f : d->w[0] = t->w[1]; d->w[1] = t->w[2]; d->w[2] = t->w[0]; d->w[3] = t->w[3]; break; /* PROT3W */
	default :
		logerror("r5900: Unknown MMI2 %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

static void mmi3(UINT32 op, const r5900_quad* s, const r5900_quad* t, r5900_quad* d)
{
	int k;

	switch (SHAMT) {
	case 0x00 : /* PMADDUW */
	case 0x0c : /* PMULTUW */
		for (k = 0; k < 2; ++k) {
			UINT64 r = (UINT64)s->w[k * 2] * t->w[k * 2];
			if (SHAMT == 0x00)
				r += accumulator(k);
			r5900.lo.sd[k] = (INT32)r;
			r5900.hi.sd[k] = (INT32)(r >> 32);
			d->d[k] = r;
		}
		break;
	case 0x03 : EACH(2, d->sd[i] = t->sw[i * 2] >> (s->w[i * 2] & 31)); break; /* PSRAVW */
	case 0x08 : r5900.hi = *s; break; /* PMTHI */
	case 0x09 : r5900.lo = *s; break; /* PMTLO */
	case 0x0a : EACH(4, (d->h[i * 2] = t->h[i * 2], d->h[i * 2 + 1] = s->h[i * 2])); break; /* PINTEH */
	case 0x0d : /* PDIVUW */
		divide_unsigned(0, s->w[0], t->w[0]);
		divide_unsigned(1, s->w[2], t->w[2]);
		break;
	case 0x0e : d->d[0] = s->d[1]; d->d[1] = t->d[1]; break; /* PCPYUD */
	case 0x12 : EACH(2, d->d[i] = s->d[i] | t->d[i]); break; /* POR */
	case 0x13 : EACH(2, d->d[i] = ~(s->d[i] | t->d[i])); break; /* PNOR */
	case 0x1a : /* PEXCH */
		EACH(2, (d->h[i * 4] = t->h[i * 4], d->h[i * 4 + 1] = t->h[i * 4 + 2], d->h[i * 4 + 2] = t->h[i * 4 + 1], d->h[i * 4 + 3] = t->h[i * 4 + 3]));
		break;
	case 0x1b : EACH(8, d->h[i] = t->h[i & 4]); break; /* PCPYH */
	case 0x1e : d->w[0] = t->w[0]; d->w[1] = t->w[2]; d->w[2] = t->w[1]; d->w[3] = t->w[3]; break; /* PEXCW */
	default :
		logerror("r5900: Unknown MMI3 %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

static void pmfhl(UINT32 op, r5900_quad* d)
{
	const r5900_quad* lo = &r5900.lo;
	const r5900_quad* hi = &r5900.hi;

	switch (SHAMT) {
	case 0x00 : /* LW */
		EACH(2, (d->w[i * 2] = lo->w[i * 2], d->w[i * 2 + 1] = hi->w[i * 2]));
		break;
	case 0x01 : /* UW */
		EACH(2, (d->w[i * 2] = lo->w[i * 2 + 1], d->w[i * 2 + 1] = hi->w[i * 2 + 1]));
		break;
	case 0x02 : /* SLW */
		EACH(2, d->sd[i] = sat32(accumulator(i)));
		break;
	case 0x03 : /* LH */
		EACH(2, (d->h[i * 4] = lo->h[i * 4], d->h[i * 4 + 1] = lo->h[i * 4 + 2], d->h[i * 4 + 2] = hi->h[i * 4], d->h[i * 4 + 3] = hi->h[i * 4 + 2]));
		break;
	case 0x04 : /* SH */
		EACH(2, (d->sh[i * 4] = sat16(lo->sw[i * 2]), d->sh[i * 4 + 1] = sat16(lo->sw[i * 2 + 1]), d->sh[i * 4 + 2] = sat16(hi->sw[i * 2]), d->sh[i * 4 + 3] = sat16(hi->sw[i * 2 + 1])));
		break;
	}
}

static UINT32 leading_signs(UINT32 v)
{
	if (v & 0x80000000)
		v = ~v;
	return v ? __builtin_clz(v) - 1 : 31;
}

static void mmi(UINT32 op)
{
	const r5900_quad s = r5900.r[RS];
	const r5900_quad t = r5900.r[RT];
	r5900_quad d = r5900.r[RD];

	switch (op & 0x3f) {
	case 0x00 : /* MADD */
		mult(0, RD, accumulator(0) + (INT64)s.sw[0] * t.sw[0]);
		return;
	case 0x01 : /* MADDU */
		mult(0, RD, accumulator(0) + (UINT64)s.w[0] * t.w[0]);
		return;
	case 0x20 : /* MADD1 */
		mult(1, RD, accumulator(1) + (INT64)s.sw[0] * t.sw[0]);
		return;
	case 0x21 : /* MADDU1 */
		mult(1, RD, accumulator(1) + (UINT64)s.w[0] * t.w[0]);
		return;
	case 0x18 : /* MULT1 */
		mult(1, RD, (INT64)s.sw[0] * t.sw[0]);
		return;
	case 0x19 : /* MULTU1 */
		mult(1, RD, (UINT64)s.w[0] * t.w[0]);
		return;
	case 0x1a : /* DIV1 */
		divide(1, s.sw[0], t.sw[0]);
		return;
	case 0x1b : /* DIVU1 */
		divide_unsigned(1, s.w[0], t.w[0]);
		return;
	case 0x11 : /* MTHI1 */
		r5900.hi.d[1] = s.d[0];
		return;
	case 0x13 : /* MTLO1 */
		r5900.lo.d[1] = s.d[0];
		return;
	case 0x31 : /* PMTHL.LW */
		r5900.lo.w[0] = s.w[0];
		r5900.hi.w[0] = s.w[1];
		r5900.lo.w[2] = s.w[2];
		r5900.hi.w[2] = s.w[3];
		return;
	case 0x10 : /* MFHI1 */
		d.d[0] = r5900.hi.d[1];
		break;
	case 0x12 : /* MFLO1 */
		d.d[0] = r5900.lo.d[1];
		break;
	case 0x04 : /* PLZCW */
		d.w[0] = leading_signs(s.w[0]);
		d.w[1] = leading_signs(s.w[1]);
		break;
	case 0x08 : mmi0(op, &s, &t, &d); break;
	case 0x28 : mmi1(op, &s, &t, &d); break;
	case 0x09 : mmi2(op, &s, &t, &d); break;
	case 0x29 : mmi3(op, &s, &t, &d); break;
	case 0x30 : pmfhl(op, &d); break;
	case 0x34 : EACH(8, d.h[i] = t.h[i] << (SHAMT & 15)); break; /* PSLLH */
	case 0x36 : EACH(8, d.h[i] = t.h[i] >> (SHAMT & 15)); break; /* PSRLH */
	case 0x37 : EACH(8, d.h[i] = t.sh[i] >> (SHAMT & 15)); break; /* PSRAH */
	case 0x3c : EACH(4, d.w[i] = t.w[i] << SHAMT); break; /* PSLLW */
	case 0x3e : EACH(4, d.w[i] = t.w[i] >> SHAMT); break; /* PSRLW */
	case 0x3f : EACH(4, d.w[i] = t.sw[i] >> SHAMT); break; /* PSRAW */
	default :
		logerror("r5900: Unknown MMI %08x at %08x\n", op, r5900.ppc);
		return;
	}

	if (RD)
		r5900.r[RD] = d;
}

#define RS64 (r5900.r[RS].sd[0])
#define RU64 (r5900.r[RS].d[0])
#define S32 (r5900.r[RS].sw[0])
#define U32 (r5900.r[RS].w[0])
#define TS64 (r5900.r[RT].sd[0])
#define TU64 (r5900.r[RT].d[0])
#define TS32 (r5900.r[RT].sw[0])
#define TU32 (r5900.r[RT].w[0])

#define SET_RD(value) \
	do { \
		UINT64 result = (value); \
		if (RD) \
		r5900.r[RD].d[0] = result; \
	} while (0)
#define SET_RD32(value) SET_RD((INT64)(INT32)(value))
#define SET_RT(value) \
	do { \
		UINT64 result = (value); \
		if (RT) \
		r5900.r[RT].d[0] = result; \
	} while (0)
#define SET_RT32(value) SET_RT((INT64)(INT32)(value))

#define EA (U32 + SIMM)

/* the program counter already refers to the delay slot */
#define BRANCH(condition) \
	do { \
		if (condition) \
		r5900.npc = r5900.pc + ((INT32)SIMM << 2); \
	} while (0)
#define BRANCH_LIKELY(condition) \
	do { \
		if (condition) \
		r5900.npc = r5900.pc + ((INT32)SIMM << 2); \
		else { \
			r5900.pc += 4; \
			r5900.npc = r5900.pc + 4; \
		} \
	} while (0)
#define LINK(n) r5900.r[n].d[0] = r5900.pc + 4

static void special(UINT32 op)
{
	UINT32 temp;

	switch (op & 0x3f) {
	case 0x00 : SET_RD32(TU32 << SHAMT); break; /* SLL */
	case 0x02 : SET_RD32(TU32 >> SHAMT); break; /* SRL */
	case 0x03 : SET_RD32(TS32 >> SHAMT); break; /* SRA */
	case 0x04 : SET_RD32(TU32 << (U32 & 31)); break; /* SLLV */
	case 0x06 : SET_RD32(TU32 >> (U32 & 31)); break; /* SRLV */
	case 0x07 : SET_RD32(TS32 >> (U32 & 31)); break; /* SRAV */
	case 0x08 : r5900.npc = U32; break; /* JR */
	case 0x09 : /* JALR */
		temp = U32;
		SET_RD(r5900.pc + 4);
		r5900.npc = temp;
		break;
	case 0x0a : if (TU64 == 0) SET_RD(RU64); break; /* MOVZ */
	case 0x0b : if (TU64 != 0) SET_RD(RU64); break; /* MOVN */
	case 0x0c : /* SYSCALL */
		config.syscall(&r5900);
		r5900.npc = r5900.pc + 4;
		irq_check = 1;
		break;
	case 0x0d : /* BREAK */
		logerror("r5900: BREAK at %08x\n", r5900.ppc);
		break;
	case 0x0f : break; /* SYNC */
	case 0x10 : SET_RD(r5900.hi.d[0]); break; /* MFHI */
	case 0x11 : r5900.hi.d[0] = RU64; break; /* MTHI */
	case 0x12 : SET_RD(r5900.lo.d[0]); break; /* MFLO */
	case 0x13 : r5900.lo.d[0] = RU64; break; /* MTLO */
	case 0x14 : SET_RD(TU64 << (U32 & 63)); break; /* DSLLV */
	case 0x16 : SET_RD(TU64 >> (U32 & 63)); break; /* DSRLV */
	case 0x17 : SET_RD(TS64 >> (U32 & 63)); break; /* DSRAV */
	case 0x18 : mult(0, RD, (INT64)S32 * TS32); break; /* MULT */
	case 0x19 : mult(0, RD, (UINT64)U32 * TU32); break; /* MULTU */
	case 0x1a : divide(0, S32, TS32); break; /* DIV */
	case 0x1b : divide_unsigned(0, U32, TU32); break; /* DIVU */
	case 0x20 : /* ADD */
	case 0x21 : SET_RD32(U32 + TU32); break; /* ADDU */
	case 0x22 : /* SUB */
	case 0x23 : SET_RD32(U32 - TU32); break; /* SUBU */
	case 0x24 : SET_RD(RU64 & TU64); break; /* AND */
	case 0x25 : SET_RD(RU64 | TU64); break; /* OR */
	case 0x26 : SET_RD(RU64 ^ TU64); break; /* XOR */
	case 0x27 : SET_RD(~(RU64 | TU64)); break; /* NOR */
	case 0x28 : SET_RD(r5900.sa); break; /* MFSA */
	case 0x29 : r5900.sa = U32 & 15; break; /* MTSA */
	case 0x2a : SET_RD(RS64 < TS64); break; /* SLT */
	case 0x2b : SET_RD(RU64 < TU64); break; /* SLTU */
	case 0x2c : /* DADD */
	case 0x2d : SET_RD(RU64 + TU64); break; /* DADDU */
	case 0x2e : /* DSUB */
	case 0x2f : SET_RD(RU64 - TU64); break; /* DSUBU */
	case 0x30 : /* TGE */
	case 0x31 : /* TGEU */
	case 0x32 : /* TLT */
	case 0x33 : /* TLTU */
	case 0x34 : /* TEQ */
	case 0x36 : break; /* TNE */
	case 0x38 : SET_RD(TU64 << SHAMT); break; /* DSLL */
	case 0x3a : SET_RD(TU64 >> SHAMT); break; /* DSRL */
	case 0x3b : SET_RD(TS64 >> SHAMT); break; /* DSRA */
	case 0x3c : SET_RD(TU64 << (SHAMT + 32)); break; /* DSLL32 */
	case 0x3e : SET_RD(TU64 >> (SHAMT + 32)); break; /* DSRL32 */
	case 0x3f : SET_RD(TS64 >> (SHAMT + 32)); break; /* DSRA32 */
	default :
		logerror("r5900: Unknown SPECIAL %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

static void regimm(UINT32 op)
{
	INT64 s = RS64;

	switch (RT) {
	case 0x00 : BRANCH(s < 0); break; /* BLTZ */
	case 0x01 : BRANCH(s >= 0); break; /* BGEZ */
	case 0x02 : BRANCH_LIKELY(s < 0); break; /* BLTZL */
	case 0x03 : BRANCH_LIKELY(s >= 0); break; /* BGEZL */
	case 0x10 : LINK(31); BRANCH(s < 0); break; /* BLTZAL */
	case 0x11 : LINK(31); BRANCH(s >= 0); break; /* BGEZAL */
	case 0x12 : LINK(31); BRANCH_LIKELY(s < 0); break; /* BLTZALL */
	case 0x13 : LINK(31); BRANCH_LIKELY(s >= 0); break; /* BGEZALL */
	case 0x18 : r5900.sa = (s ^ op) & 15; break; /* MTSAB */
	case 0x19 : r5900.sa = ((s ^ op) & 7) << 1; break; /* MTSAH */
	default :
		logerror("r5900: Unknown REGIMM %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

static void branch_coprocessor(UINT32 op, int condition)
{
	if (!(RT & 1))
		condition = !condition;
	if (RT & 2)
		BRANCH_LIKELY(condition);
	else
		BRANCH(condition);
}

/*
 * Unaligned accesses. The memory is little endian.
 */
static void lwl(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (~address & 3) * 8;

	SET_RT32((read32(address & ~3) << shift) | (TU32 & ((1U << shift) - 1)));
}

static void lwr(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (address & 3) * 8;
	UINT32 data = read32(address & ~3);

	/* the upper word is changed only if the sign bit is loaded */
	if (shift == 0)
		SET_RT32(data);
	else if (RT)
		r5900.r[RT].w[0] = (data >> shift) | (TU32 & ~(~0U >> shift));
}

static void ldl(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (~address & 7) * 8;

	SET_RT((read64(address & ~7) << shift) | (TU64 & ((1ULL << shift) - 1)));
}

static void ldr(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (address & 7) * 8;
	UINT64 data = read64(address & ~7);

	SET_RT((data >> shift) | (shift ? TU64 & ~(~0ULL >> shift) : 0));
}

static void swl(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (~address & 3) * 8;
	UINT32 data = read32(address & ~3);

	write32(address & ~3, (TU32 >> shift) | (shift ? data & ~(~0U >> shift) : 0));
}

static void swr(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (address & 3) * 8;
	UINT32 data = read32(address & ~3);

	write32(address & ~3, (TU32 << shift) | (data & ((1U << shift) - 1)));
}

static void sdl(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (~address & 7) * 8;
	UINT64 data = read64(address & ~7);

	write64(address & ~7, (TU64 >> shift) | (shift ? data & ~(~0ULL >> shift) : 0));
}

static void sdr(UINT32 op)
{
	UINT32 address = EA;
	UINT32 shift = (address & 7) * 8;
	UINT64 data = read64(address & ~7);

	write64(address & ~7, (TU64 << shift) | (data & ((1ULL << shift) - 1)));
}

static inline void execute_op(UINT32 op)
{
	switch (op >> 26) {
	case 0x00 : special(op); break;
	case 0x01 : regimm(op); break;
	case 0x03 : /* JAL */
		LINK(31);
	/* fallthrough */
	case 0x02 : /* J */
		r5900.npc = (r5900.pc & 0xf0000000) | ((op & 0x03ffffff) << 2);
		break;
	case 0x04 : BRANCH(RU64 == TU64); break; /* BEQ */
	case 0x05 : BRANCH(RU64 != TU64); break; /* BNE */
	case 0x06 : BRANCH(RS64 <= 0); break; /* BLEZ */
	case 0x07 : BRANCH(RS64 > 0); break; /* BGTZ */
	case 0x08 : /* ADDI */
	case 0x09 : SET_RT32(U32 + SIMM); break; /* ADDIU */
	case 0x0a : SET_RT(RS64 < SIMM); break; /* SLTI */
	case 0x0b : SET_RT(RU64 < (UINT64)(INT64)SIMM); break; /* SLTIU */
	case 0x0c : SET_RT(RU64 & UIMM); break; /* ANDI */
	case 0x0d : SET_RT(RU64 | UIMM); break; /* ORI */
	case 0x0e : SET_RT(RU64 ^ UIMM); break; /* XORI */
	case 0x0f : SET_RT32(op << 16); break; /* LUI */
	case 0x10 :
		if (RS == 8)
			branch_coprocessor(op, cop0_condition);
		else
			cop0(op);
		break;
	case 0x11 :
		if (RS == 8)
			branch_coprocessor(op, (r5900.fcr31 & R5900_FCR31_C) != 0);
		else
			cop1(op);
		break;
	case 0x12 :
		if (RS == 8)
			branch_coprocessor(op, config.cop2_condition());
		else
			config.cop2(&r5900, op);
		break;
	case 0x14 : BRANCH_LIKELY(RU64 == TU64); break; /* BEQL */
	case 0x15 : BRANCH_LIKELY(RU64 != TU64); break; /* BNEL */
	case 0x16 : BRANCH_LIKELY(RS64 <= 0); break; /* BLEZL */
	case 0x17 : BRANCH_LIKELY(RS64 > 0); break; /* BGTZL */
	case 0x18 : /* DADDI */
	case 0x19 : SET_RT(RU64 + SIMM); break; /* DADDIU */
	case 0x1a : ldl(op); break;
	case 0x1b : ldr(op); break;
	case 0x1c : mmi(op); break;
	case 0x1e : /* LQ */
	{
		r5900_quad q;
		read_quad(EA, &q);
		if (RT)
			r5900.r[RT] = q;
		break;
	}
	case 0x1f : write_quad(EA, &r5900.r[RT]); break; /* SQ */
	case 0x20 : SET_RT((INT64)(INT8)read8(EA)); break; /* LB */
	case 0x21 : SET_RT((INT64)(INT16)read16(EA)); break; /* LH */
	case 0x22 : lwl(op); break;
	case 0x23 : SET_RT32(read32(EA)); break; /* LW */
	case 0x24 : SET_RT(read8(EA)); break; /* LBU */
	case 0x25 : SET_RT(read16(EA)); break; /* LHU */
	case 0x26 : lwr(op); break;
	case 0x27 : SET_RT(read32(EA)); break; /* LWU */
	case 0x28 : write8(EA, TU32); break; /* SB */
	case 0x29 : write16(EA, TU32); break; /* SH */
	case 0x2a : swl(op); break;
	case 0x2b : write32(EA, TU32); break; /* SW */
	case 0x2c : sdl(op); break;
	case 0x2d : sdr(op); break;
	case 0x2e : swr(op); break;
	case 0x2f : /* CACHE */
		/* only the invalidations of the instruction cache, by index and by address */
		if (RT == 0x07 || RT == 0x0b)
			r5900_flush_code();
		break;
	case 0x31 : R5900_FPR(&r5900, FT) = read32(EA); break; /* LWC1 */
	case 0x33 : break; /* PREF */
	case 0x36 : /* LQC2 */
		read_quad(EA, &config.cop2_vf[RT]);
		if (RT == 0) {
			/* VF0 is constant */
			config.cop2_vf[0].d[0] = 0;
			config.cop2_vf[0].d[1] = 0x3f80000000000000ULL;
		}
		break;
	case 0x37 : SET_RT(read64(EA)); break; /* LD */
	case 0x39 : write32(EA, R5900_FPR(&r5900, FT)); break; /* SWC1 */
	case 0x3e : write_quad(EA, &config.cop2_vf[RT]); break; /* SQC2 */
	case 0x3f : write64(EA, TU64); break; /* SD */
	default :
		logerror("r5900: Unknown opcode %08x at %08x\n", op, r5900.ppc);
		break;
	}
}

#include "r5900jit.c"

static int r5900_execute(int cycles)
{
	UINT32 fp;
#if JIT_SUPPORTED
	int jit = jit_enabled;
#ifdef MAME_DEBUG
	if (Machine->debug_mode || debug_cpu_active >= -1 || debug_break_active || debug_watch_active)
		jit = 0;
#endif
#endif

	r5900_icount = cycles;
	slice_cycles = cycles;
	executing = 1;
	irq_check = 1;

	fp = r5900_fp_enter();

	do {
		UINT32 op;
		FPTR base;

		if (irq_check && r5900.npc == r5900.pc + 4) {
			irq_check = 0;
			check_interrupt();
			/* the kernel can end the slice */
			if (r5900_icount <= 0)
				break;
		}

#if JIT_SUPPORTED
		if (jit && r5900.npc == r5900.pc + 4) {
			int end = jit_execute();
			if (end == JIT_EXIT_MISS)
				continue;
			if (end == JIT_EXIT_SHORT) {
				/* interpret the last instructions of the slice */
				jit = 0;
				continue;
			}
			if (r5900_icount <= 0)
				break;
		}
#endif

		CALL_MAME_DEBUG;

		base = DIRECT(r5900.pc);
		if (!base) {
			logerror("r5900: Execution out of the memory at %08x from %08x\n", r5900.pc, r5900.ppc);
			r5900_icount = 0;
			break;
		}

		op = *(UINT32*)(base + r5900.pc);
		r5900.ppc = r5900.pc;
		r5900.pc = r5900.npc;
		r5900.npc += 4;

		execute_op(op);

		--r5900_icount;
	} while (r5900_icount > 0 || r5900.npc != r5900.pc + 4);

	r5900_fp_leave(fp);

	executing = 0;

	return slice_cycles - r5900_icount;
}

static void r5900_init(int index, int clock, const void* _config, int (*irqcallback)(int))
{
	config = *(const struct r5900_config*)_config;

	jit_init();

	state_save_register_item_array("r5900", index, r5900.cop0);
	state_save_register_item_array("r5900", index, r5900.perf);
	state_save_register_item("r5900", index, r5900.acc);
	state_save_register_item("r5900", index, r5900.fcr31);
	state_save_register_item("r5900", index, r5900.sa);
	state_save_register_item("r5900", index, r5900.pc);
	state_save_register_item("r5900", index, r5900.npc);
	state_save_register_item("r5900", index, r5900.irq_state);
	state_save_register_item("r5900", index, cop0_condition);
	state_save_register_item_pointer("r5900", index, r5900.r[0].w, 32 * 4);
	state_save_register_item_pointer("r5900", index, r5900.fpr[0].w, 8 * 4);
	state_save_register_item_array("r5900", index, r5900.hi.w);
	state_save_register_item_array("r5900", index, r5900.lo.w);
}

static void r5900_reset(void)
{
	memset(&r5900, 0, sizeof(r5900));
	r5900.cop0[15] = 0x2e20; /* processor identifier */
	r5900.pc = 0xbfc00000;
	r5900.npc = r5900.pc + 4;
	cop0_condition = 0;
}

static void r5900_exit(void)
{
	jit_exit();
}

static void r5900_get_context(void* dst)
{
	if (dst)
		*(struct r5900_state*)dst = r5900;
}

static void r5900_set_context(void* src)
{
	if (src)
		r5900 = *(struct r5900_state*)src;
}

static offs_t r5900_dasm(char* buffer, offs_t pc, UINT8* oprom, UINT8* opram, int bytes)
{
#ifdef MAME_DEBUG
	return dasmr5900(buffer, pc, *(UINT32*)opram);
#else
	sprintf(buffer, "$%08X", *(UINT32*)opram);
	return 4;
#endif
}

static UINT8 r5900_reg_layout[] =
{
	R5900_PC, R5900_SR, -1,
	R5900_HI, R5900_LO, -1,
	R5900_HI1, R5900_LO1, -1,
	R5900_R0 + 0, R5900_R0 + 16, -1,
	R5900_R0 + 1, R5900_R0 + 17, -1,
	R5900_R0 + 2, R5900_R0 + 18, -1,
	R5900_R0 + 3, R5900_R0 + 19, -1,
	R5900_R0 + 4, R5900_R0 + 20, -1,
	R5900_R0 + 5, R5900_R0 + 21, -1,
	R5900_R0 + 6, R5900_R0 + 22, -1,
	R5900_R0 + 7, R5900_R0 + 23, -1,
	R5900_R0 + 8, R5900_R0 + 24, -1,
	R5900_R0 + 9, R5900_R0 + 25, -1,
	R5900_R0 + 10, R5900_R0 + 26, -1,
	R5900_R0 + 11, R5900_R0 + 27, -1,
	R5900_R0 + 12, R5900_R0 + 28, -1,
	R5900_R0 + 13, R5900_R0 + 29, -1,
	R5900_R0 + 14, R5900_R0 + 30, -1,
	R5900_R0 + 15, R5900_R0 + 31, 0
};

static UINT8 r5900_win_layout[] =
{
	0, 0, 45, 20, /* register window (top rows) */
	46, 0, 33, 14, /* disassembler window (left colums) */
	0, 21, 45, 1, /* memory #1 window (right, upper middle) */
	46, 15, 33, 7, /* memory #2 window (right, lower middle) */
	0, 23, 80, 1, /* command line window (bottom rows) */
};

static void r5900_set_info(UINT32 state, union cpuinfo* info)
{
	switch (state) {
	case CPUINFO_INT_INPUT_STATE + 0 :
		r5900_set_irq(info->i != CLEAR_LINE);
		return;
	case CPUINFO_INT_PC :
	case CPUINFO_INT_REGISTER + R5900_PC :
		r5900.pc = info->i;
		r5900.npc = r5900.pc + 4;
		return;
	case CPUINFO_INT_REGISTER + R5900_SR : r5900.cop0[R5900_COP0_STATUS] = info->i; return;
	case CPUINFO_INT_REGISTER + R5900_SA : r5900.sa = info->i & 15; return;
	case CPUINFO_INT_REGISTER + R5900_HI : r5900.hi.d[0] = info->i; return;
	case CPUINFO_INT_REGISTER + R5900_LO : r5900.lo.d[0] = info->i; return;
	case CPUINFO_INT_REGISTER + R5900_HI1 : r5900.hi.d[1] = info->i; return;
	case CPUINFO_INT_REGISTER + R5900_LO1 : r5900.lo.d[1] = info->i; return;
	case CPUINFO_INT_SP : r5900.r[29].d[0] = info->i; return;
	}

	if (state > CPUINFO_INT_REGISTER + R5900_R0 && state <= CPUINFO_INT_REGISTER + R5900_R31)
		r5900.r[state - (CPUINFO_INT_REGISTER + R5900_R0)].d[0] = info->i;
}

void r5900le_get_info(UINT32 state, union cpuinfo* info)
{
	switch (state) {
	case CPUINFO_INT_CONTEXT_SIZE : info->i = sizeof(r5900); return;
	case CPUINFO_INT_INPUT_LINES : info->i = 1; return;
	case CPUINFO_INT_DEFAULT_IRQ_VECTOR : info->i = 0; return;
	case CPUINFO_INT_ENDIANNESS : info->i = CPU_IS_LE; return;
	case CPUINFO_INT_CLOCK_DIVIDER : info->i = 1; return;
	case CPUINFO_INT_MIN_INSTRUCTION_BYTES : info->i = 4; return;
	case CPUINFO_INT_MAX_INSTRUCTION_BYTES : info->i = 4; return;
	case CPUINFO_INT_MIN_CYCLES : info->i = 1; return;
	case CPUINFO_INT_MAX_CYCLES : info->i = 40; return;

	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 32; return;
	case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 32; return;
	case CPUINFO_INT_ADDRBUS_SHIFT + ADDRESS_SPACE_PROGRAM : info->i = 0; return;
	case CPUINFO_INT_LOGADDR_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 32; return;
	case CPUINFO_INT_PAGE_SHIFT + ADDRESS_SPACE_PROGRAM : info->i = 12; return;

	case CPUINFO_INT_INPUT_STATE + 0 : info->i = r5900.irq_state ? ASSERT_LINE : CLEAR_LINE; return;
	case CPUINFO_INT_PREVIOUSPC : info->i = r5900.ppc; return;
	case CPUINFO_INT_PC :
	case CPUINFO_INT_REGISTER + R5900_PC : info->i = r5900.pc; return;
	case CPUINFO_INT_REGISTER + R5900_SR : info->i = r5900.cop0[R5900_COP0_STATUS]; return;
	case CPUINFO_INT_REGISTER + R5900_SA : info->i = r5900.sa; return;
	case CPUINFO_INT_REGISTER + R5900_HI : info->i = r5900.hi.d[0]; return;
	case CPUINFO_INT_REGISTER + R5900_LO : info->i = r5900.lo.d[0]; return;
	case CPUINFO_INT_REGISTER + R5900_HI1 : info->i = r5900.hi.d[1]; return;
	case CPUINFO_INT_REGISTER + R5900_LO1 : info->i = r5900.lo.d[1]; return;
	case CPUINFO_INT_SP : info->i = r5900.r[29].d[0]; return;

	case CPUINFO_PTR_SET_INFO : info->setinfo = r5900_set_info; return;
	case CPUINFO_PTR_GET_CONTEXT : info->getcontext = r5900_get_context; return;
	case CPUINFO_PTR_SET_CONTEXT : info->setcontext = r5900_set_context; return;
	case CPUINFO_PTR_INIT : info->init = r5900_init; return;
	case CPUINFO_PTR_RESET : info->reset = r5900_reset; return;
	case CPUINFO_PTR_EXIT : info->exit = r5900_exit; return;
	case CPUINFO_PTR_EXECUTE : info->execute = r5900_execute; return;
	case CPUINFO_PTR_BURN : info->burn = 0; return;
	case CPUINFO_PTR_DISASSEMBLE_NEW : info->disassemble_new = r5900_dasm; return;
	case CPUINFO_PTR_INSTRUCTION_COUNTER : info->icount = &r5900_icount; return;
	case CPUINFO_PTR_REGISTER_LAYOUT : info->p = r5900_reg_layout; return;
	case CPUINFO_PTR_WINDOW_LAYOUT : info->p = r5900_win_layout; return;

	case CPUINFO_STR_NAME : strcpy(info->s = cpuintrf_temp_str(), "R5900"); return;
	case CPUINFO_STR_CORE_FAMILY : strcpy(info->s = cpuintrf_temp_str(), "MIPS III"); return;
	case CPUINFO_STR_CORE_VERSION : strcpy(info->s = cpuintrf_temp_str(), "1.0"); return;
	case CPUINFO_STR_CORE_FILE : strcpy(info->s = cpuintrf_temp_str(), __FILE__); return;
	case CPUINFO_STR_CORE_CREDITS : strcpy(info->s = cpuintrf_temp_str(), "Copyright (C) Andrea Mazzoleni"); return;
	case CPUINFO_STR_FLAGS : strcpy(info->s = cpuintrf_temp_str(), " "); return;

	case CPUINFO_STR_REGISTER + R5900_PC : sprintf(info->s = cpuintrf_temp_str(), "PC: %08X", r5900.pc); return;
	case CPUINFO_STR_REGISTER + R5900_SR : sprintf(info->s = cpuintrf_temp_str(), "SR: %08X", r5900.cop0[R5900_COP0_STATUS]); return;
	case CPUINFO_STR_REGISTER + R5900_SA : sprintf(info->s = cpuintrf_temp_str(), "SA: %02X", r5900.sa); return;
	case CPUINFO_STR_REGISTER + R5900_HI : sprintf(info->s = cpuintrf_temp_str(), "HI: %08X%08X", r5900.hi.w[1], r5900.hi.w[0]); return;
	case CPUINFO_STR_REGISTER + R5900_LO : sprintf(info->s = cpuintrf_temp_str(), "LO: %08X%08X", r5900.lo.w[1], r5900.lo.w[0]); return;
	case CPUINFO_STR_REGISTER + R5900_HI1 : sprintf(info->s = cpuintrf_temp_str(), "HI1:%08X%08X", r5900.hi.w[3], r5900.hi.w[2]); return;
	case CPUINFO_STR_REGISTER + R5900_LO1 : sprintf(info->s = cpuintrf_temp_str(), "LO1:%08X%08X", r5900.lo.w[3], r5900.lo.w[2]); return;
	}

	if (state >= CPUINFO_INT_REGISTER + R5900_R0 && state <= CPUINFO_INT_REGISTER + R5900_R31) {
		info->i = r5900.r[state - (CPUINFO_INT_REGISTER + R5900_R0)].d[0];
	} else if (state >= CPUINFO_STR_REGISTER + R5900_R0 && state <= CPUINFO_STR_REGISTER + R5900_R31) {
		int i = state - (CPUINFO_STR_REGISTER + R5900_R0);
		sprintf(info->s = cpuintrf_temp_str(), "R%d:%s%08X%08X", i, i < 10 ? " " : "", r5900.r[i].w[1], r5900.r[i].w[0]);
	}
}

