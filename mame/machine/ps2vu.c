// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 vector units.
 *
 * The microprograms are executed up to the end when they are started, and the
 * main CPU never sees them running. The internal timing is anyway emulated, because
 * the programs depend on the latency of the flags, of the divider and of the integer
 * registers.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator.
 */

#include "ps2vu.h"

#include <math.h>

struct ps2_vu ps2_vu[2];

/* cycles before to give up, and to retry later */
#define CYCLES_MAX 500000

#define STATUS_Z 0x001
#define STATUS_S 0x002
#define STATUS_I 0x010
#define STATUS_D 0x020
#define STATUS_STICKY 0xfc0

#define FT ((op >> 16) & 31)
#define FS ((op >> 11) & 31)
#define FD ((op >> 6) & 31)
#define IT ((op >> 16) & 15)
#define IS ((op >> 11) & 15)
#define ID ((op >> 6) & 15)
#define DEST ((op >> 21) & 15)
#define FSF ((op >> 21) & 3)
#define FTF ((op >> 23) & 3)
#define BC (op & 3)
#define IMM11 ((INT32)(op << 21) >> 21)
#define IMM15 ((op & 0x7ff) | ((op >> 10) & 0x7800))
#define IMM12 ((op & 0x7ff) | ((op >> 10) & 0x800))
#define IMM24 (op & 0xffffff)

#define VF(n) (vu->s.vf[n])
#define VI(n) (vu->s.vi[n])

/* if the component is selected, with x in the bit 3 */
#define HAS(mask, n) ((mask) & (8 >> (n)))

#define DEF(name) static void name(struct ps2_vu* vu, UINT32 op)

union vu_float {
	UINT32 w;
	float f;
};

/*
 * Floating point.
 *
 * The infinities and the NaN don't exist, and they are normal values bigger than
 * the ones of the host. They are clamped to the biggest ones of the host. The results
 * never need it, because the rounding is toward zero.
 */

static inline float vu_get(UINT32 value)
{
	union vu_float v;

	if ((value & 0x7f800000) == 0x7f800000)
		value = (value & 0x80000000) | 0x7f7fffff;
	v.w = value;
	return v.f;
}

static inline UINT32 vu_put(float value)
{
	union vu_float v;

	v.f = value;
	return v.w;
}

static inline UINT32 vu_add(UINT32 a, UINT32 b)
{
	return vu_put(vu_get(a) + vu_get(b));
}

static inline UINT32 vu_sub(UINT32 a, UINT32 b)
{
	return vu_put(vu_get(a) - vu_get(b));
}

static inline UINT32 vu_mul(UINT32 a, UINT32 b)
{
	return vu_put(vu_get(a) * vu_get(b));
}

/**
 * Value with the same order of the float one.
 */
static inline INT32 vu_order(UINT32 value)
{
	return (value & 0x80000000) ? -(INT32)(value & 0x7fffffff) : (INT32)value;
}

static inline UINT32 vu_max(UINT32 a, UINT32 b)
{
	return vu_order(a) > vu_order(b) ? a : b;
}

static inline UINT32 vu_min(UINT32 a, UINT32 b)
{
	return vu_order(a) < vu_order(b) ? a : b;
}

static inline void write_vector(r5900_quad* target, UINT32 mask, const r5900_quad* value)
{
	if (mask == 15) {
		*target = *value;
	} else {
		int n;
		for (n = 0; n < 4; ++n) {
			if (HAS(mask, n))
				target->w[n] = value->w[n];
		}
	}
}

/*
 * Pipelines.
 */

static UINT32 ring_read(const UINT32* value, const UINT32* time, UINT32 head, UINT32 now)
{
	UINT32 n;

	/* the signed difference allows values older than the start */
	for (n = 1; n < VU_FLAG_RING; ++n) {
		UINT32 slot = (head - n) & (VU_FLAG_RING - 1);
		if ((INT32)(now - time[slot]) >= VU_LATENCY)
			return value[slot];
	}

	return value[(head - VU_FLAG_RING) & (VU_FLAG_RING - 1)];
}

static UINT32 flags_read(struct ps2_vu* vu)
{
	return ring_read(vu->s.flags, vu->s.flags_time, vu->s.flags_head, vu->s.time);
}

static UINT32 clip_read(struct ps2_vu* vu)
{
	return ring_read(vu->s.clip, vu->s.clip_time, vu->s.clip_head, vu->s.time);
}

static UINT32 flags_last(struct ps2_vu* vu)
{
	return vu->s.flags[(vu->s.flags_head - 1) & (VU_FLAG_RING - 1)];
}

static UINT32 clip_last(struct ps2_vu* vu)
{
	return vu->s.clip[(vu->s.clip_head - 1) & (VU_FLAG_RING - 1)];
}

static void flags_queue(struct ps2_vu* vu, UINT32 value)
{
	UINT32 slot = vu->s.flags_head;

	vu->s.flags[slot] = value;
	vu->s.flags_time[slot] = vu->s.time;
	vu->s.flags_head = (slot + 1) & (VU_FLAG_RING - 1);
}

static void clip_queue(struct ps2_vu* vu, UINT32 value)
{
	UINT32 slot = vu->s.clip_head;

	vu->s.clip[slot] = value;
	vu->s.clip_time[slot] = vu->s.time;
	vu->s.clip_head = (slot + 1) & (VU_FLAG_RING - 1);
}

/**
 * Set the flags with immediate effect.
 */
static void flags_set(struct ps2_vu* vu, UINT32 value)
{
	int n;

	for (n = 0; n < VU_FLAG_RING; ++n) {
		vu->s.flags[n] = value;
		vu->s.flags_time[n] = -VU_LATENCY;
	}
}

static void clip_set(struct ps2_vu* vu, UINT32 value)
{
	int n;

	for (n = 0; n < VU_FLAG_RING; ++n) {
		vu->s.clip[n] = value;
		vu->s.clip_time[n] = -VU_LATENCY;
	}
}

static void q_commit(struct ps2_vu* vu)
{
	int n;

	vu->s.q = vu->s.q_next;
	vu->s.q_time = 0;
	/*
	 * The flags of the divider replace the previous ones. They are changed in all the
	 * pending results, because they don't depend on the vector operations.
	 */
	for (n = 0; n < VU_FLAG_RING; ++n) {
		vu->s.flags[n] &= ~((STATUS_I | STATUS_D) << 16);
		vu->s.flags[n] |= (vu->s.q_flags | (vu->s.q_flags << 6)) << 16;
	}
}

static void p_commit(struct ps2_vu* vu)
{
	vu->s.p = vu->s.p_next;
	vu->s.p_time = 0;
}

static void q_queue(struct ps2_vu* vu, UINT32 value, UINT32 flags, UINT32 latency)
{
	vu->s.q_next = value;
	vu->s.q_flags = flags;
	vu->s.q_time = vu->s.time + latency;
}

static void p_queue(struct ps2_vu* vu, UINT32 value, UINT32 latency)
{
	vu->s.p_next = value;
	vu->s.p_time = vu->s.time + latency;
}

static void set_mac(struct ps2_vu* vu, UINT32 mask, const r5900_quad* value)
{
	UINT32 mac = 0;
	UINT32 status;
	int n;

	for (n = 0; n < 4; ++n) {
		UINT32 w = value->w[n];
		if ((w & 0x7fffffff) == 0)
			mac |= 0x08 >> n;
		if (w & 0x80000000)
			mac |= 0x80 >> n;
	}
	mac &= mask | (mask << 4);

	status = (flags_last(vu) >> 16) & (STATUS_STICKY | STATUS_I | STATUS_D);
	if (mac & 0x0f)
		status |= STATUS_Z | (STATUS_Z << 6);
	if (mac & 0xf0)
		status |= STATUS_S | (STATUS_S << 6);

	flags_queue(vu, mac | (status << 16));
}

/*
 * Upper instructions.
 */

/**
 * End of a vector operation. The register 0 is constant, but the flags are set.
 */
static inline void result(struct ps2_vu* vu, UINT32 op, const r5900_quad* value)
{
	if (FD)
		write_vector(&VF(FD), DEST, value);
	set_mac(vu, DEST, value);
}

static inline void result_acc(struct ps2_vu* vu, UINT32 op, const r5900_quad* value)
{
	write_vector(&vu->s.acc, DEST, value);
	set_mac(vu, DEST, value);
}

/* the operation is always done in all the components, to be vectorized */
#define VECTOR(expression) \
	do { \
		const r5900_quad s = VF(FS); \
		const r5900_quad t = VF(FT); \
		const r5900_quad a = vu->s.acc; \
		UINT32 n; \
		(void)t; \
		(void)a; \
		for (n = 0; n < 4; ++n) \
		d.w[n] = expression; \
	} while (0)

#define DEF_SET(name, end, expression) \
	DEF(op_ ## name) \
	{ \
		r5900_quad d; \
		VECTOR(expression(t.w[n])); \
		end(vu, op, &d); \
	} \
	DEF(op_ ## name ## _bc) \
	{ \
		r5900_quad d; \
		UINT32 scalar = VF(FT).w[BC]; \
		VECTOR(expression(scalar)); \
		end(vu, op, &d); \
	} \
	DEF(op_ ## name ## _i) \
	{ \
		r5900_quad d; \
		UINT32 scalar = vu->s.i; \
		VECTOR(expression(scalar)); \
		end(vu, op, &d); \
	} \
	DEF(op_ ## name ## _q) \
	{ \
		r5900_quad d; \
		UINT32 scalar = vu->s.q; \
		VECTOR(expression(scalar)); \
		end(vu, op, &d); \
	}

#define EXPR_ADD(x) vu_add(s.w[n], x)
#define EXPR_SUB(x) vu_sub(s.w[n], x)
#define EXPR_MUL(x) vu_mul(s.w[n], x)
#define EXPR_MADD(x) vu_add(a.w[n], vu_mul(s.w[n], x))
#define EXPR_MSUB(x) vu_sub(a.w[n], vu_mul(s.w[n], x))
#define EXPR_MAX(x) vu_max(s.w[n], x)
#define EXPR_MINI(x) vu_min(s.w[n], x)

/* these don't set the flags */
#define END_PLAIN(vu, op, d) \
	do { \
		if (FD) \
		write_vector(&VF(FD), DEST, d); \
	} while (0)

DEF_SET(add, result, EXPR_ADD)
DEF_SET(sub, result, EXPR_SUB)
DEF_SET(mul, result, EXPR_MUL)
DEF_SET(madd, result, EXPR_MADD)
DEF_SET(msub, result, EXPR_MSUB)
DEF_SET(adda, result_acc, EXPR_ADD)
DEF_SET(suba, result_acc, EXPR_SUB)
DEF_SET(mula, result_acc, EXPR_MUL)
DEF_SET(madda, result_acc, EXPR_MADD)
DEF_SET(msuba, result_acc, EXPR_MSUB)
DEF_SET(max, END_PLAIN, EXPR_MAX)
DEF_SET(mini, END_PLAIN, EXPR_MINI)

/**
 * Sum with zero, used to move integer values not valid as floats.
 */
DEF(op_add_zero)
{
	r5900_quad d = VF(FS);

	result(vu, op, &d);
}

/**
 * Subtraction of a register with itself, used to clear it.
 */
DEF(op_sub_self)
{
	r5900_quad d;

	memset(&d, 0, sizeof(d));
	result(vu, op, &d);
}

DEF(op_opmula)
{
	const r5900_quad s = VF(FS);
	const r5900_quad t = VF(FT);
	r5900_quad d;

	d.w[0] = vu_mul(s.w[1], t.w[2]);
	d.w[1] = vu_mul(s.w[2], t.w[0]);
	d.w[2] = vu_mul(s.w[0], t.w[1]);
	d.w[3] = 0;
	write_vector(&vu->s.acc, 14, &d);
	set_mac(vu, 14, &d);
}

DEF(op_opmsub)
{
	const r5900_quad s = VF(FS);
	const r5900_quad t = VF(FT);
	const r5900_quad a = vu->s.acc;
	r5900_quad d;

	d.w[0] = vu_sub(a.w[0], vu_mul(s.w[1], t.w[2]));
	d.w[1] = vu_sub(a.w[1], vu_mul(s.w[2], t.w[0]));
	d.w[2] = vu_sub(a.w[2], vu_mul(s.w[0], t.w[1]));
	d.w[3] = 0;
	if (FD)
		write_vector(&VF(FD), 14, &d);
	set_mac(vu, 14, &d);
}

DEF(op_abs)
{
	r5900_quad d;
	int n;

	for (n = 0; n < 4; ++n)
		d.w[n] = VF(FS).w[n] & 0x7fffffff;
	if (FT)
		write_vector(&VF(FT), DEST, &d);
}

static inline UINT32 float_to_int(UINT32 value, float scale)
{
	float f = vu_get(value) * scale;

	if (f >= 2147483648.0f)
		return 0x7fffffff;
	if (f <= -2147483648.0f)
		return 0x80000000;
	return (INT32)f;
}

#define DEF_CONVERT(bits, multiplier, divisor) \
	DEF(op_itof ## bits) \
	{ \
		r5900_quad d; \
		int n; \
		for (n = 0; n < 4; ++n) \
		d.w[n] = vu_put((float)(INT32)VF(FS).w[n] * divisor); \
		if (FT) \
		write_vector(&VF(FT), DEST, &d); \
	} \
	DEF(op_ftoi ## bits) \
	{ \
		r5900_quad d; \
		int n; \
		for (n = 0; n < 4; ++n) \
		d.w[n] = float_to_int(VF(FS).w[n], multiplier); \
		if (FT) \
		write_vector(&VF(FT), DEST, &d); \
	}

DEF_CONVERT(0, 1.0f, 1.0f)
DEF_CONVERT(4, 16.0f, 0.0625f)
DEF_CONVERT(12, 4096.0f, 0.000244140625f)
DEF_CONVERT(15, 32768.0f, 0.000030517578125f)

DEF(op_clip)
{
	const r5900_quad* s = &VF(FS);
	INT32 limit = VF(FT).w[3] & 0x7fffffff;
	UINT32 value = clip_last(vu) << 6;
	int n;

	for (n = 0; n < 3; ++n) {
		INT32 v = vu_order(s->w[n]);
		if (v > limit)
			value |= 1 << (n * 2);
		if (v < -limit)
			value |= 2 << (n * 2);
	}

	clip_queue(vu, value & 0xffffff);
}

DEF(op_nop)
{
}

/*
 * Lower instructions.
 */

static inline void write_vi(struct ps2_vu* vu, UINT32 n, UINT32 value)
{
	if (n)
		VI(n) = value & 0xffff;
}

/**
 * Memory in the specified quadword.
 */
static inline r5900_quad* vu_ptr(struct ps2_vu* vu, UINT32 address)
{
	return (r5900_quad*)vu->memory + (address & vu->memory_mask);
}

/**
 * Registers of the VU1, mapped in the memory of the VU0.
 */
static int vu1_mapped(struct ps2_vu* vu, UINT32 address)
{
	return vu->unit == 0 && (address & 0x400);
}

static void vu1_mapped_access(UINT32 address, r5900_quad* data, UINT32 mask)
{
	struct ps2_vu* vu = &ps2_vu[1];
	UINT32 n = address & 31;

	if (!(address & 0x20)) {
		if (!mask)
			*data = VF(n);
		else if (n)
			write_vector(&VF(n), mask, data);
	} else {
		UINT32* r;

		switch (n) {
		case 20 : r = &vu->s.r; break;
		case 21 : r = &vu->s.i; break;
		case 22 : r = &vu->s.q; break;
		case 23 : r = &vu->s.p; break;
		case 26 : r = &vu->s.pc; break;
		default : r = n < 16 ? &VI(n) : 0; break;
		}
		if (!mask) {
			memset(data, 0, sizeof(*data));
			if (r)
				data->w[0] = *r;
		} else if (r && n && HAS(mask, 0)) {
			*r = n < 16 ? data->w[0] & 0xffff : data->w[0];
		}
	}
}

static inline void load(struct ps2_vu* vu, UINT32 op, UINT32 address)
{
	r5900_quad data;

	if (!FT)
		return;
	if (vu1_mapped(vu, address))
		vu1_mapped_access(address, &data, 0);
	else
		data = *vu_ptr(vu, address);
	write_vector(&VF(FT), DEST, &data);
}

static inline void store(struct ps2_vu* vu, UINT32 op, UINT32 address)
{
	r5900_quad data = VF(FS);

	if (vu1_mapped(vu, address)) {
		if (DEST)
			vu1_mapped_access(address, &data, DEST);
	} else {
		write_vector(vu_ptr(vu, address), DEST, &data);
	}
}

DEF(op_lq)
{
	load(vu, op, VI(IS) + IMM11);
}

DEF(op_sq)
{
	store(vu, op, VI(IT) + IMM11);
}

DEF(op_lqi)
{
	load(vu, op, VI(IS));
	write_vi(vu, IS, VI(IS) + 1);
}

DEF(op_lqd)
{
	write_vi(vu, IS, VI(IS) - 1);
	load(vu, op, VI(IS));
}

DEF(op_sqi)
{
	store(vu, op, VI(IT));
	write_vi(vu, IT, VI(IT) + 1);
}

DEF(op_sqd)
{
	write_vi(vu, IT, VI(IT) - 1);
	store(vu, op, VI(IT));
}

static void load_integer(struct ps2_vu* vu, UINT32 op, UINT32 address)
{
	r5900_quad data;
	int n;

	if (vu1_mapped(vu, address))
		vu1_mapped_access(address, &data, 0);
	else
		data = *vu_ptr(vu, address);
	for (n = 0; n < 4; ++n) {
		if (HAS(DEST, n))
			write_vi(vu, IT, data.w[n]);
	}
}

static void store_integer(struct ps2_vu* vu, UINT32 op, UINT32 address)
{
	r5900_quad data;
	int n;

	for (n = 0; n < 4; ++n)
		data.w[n] = VI(IT);
	if (vu1_mapped(vu, address)) {
		if (DEST)
			vu1_mapped_access(address, &data, DEST);
	} else {
		write_vector(vu_ptr(vu, address), DEST, &data);
	}
}

DEF(op_ilw)
{
	load_integer(vu, op, VI(IS) + IMM11);
}

DEF(op_isw)
{
	store_integer(vu, op, VI(IS) + IMM11);
}

DEF(op_ilwr)
{
	load_integer(vu, op, VI(IS));
}

DEF(op_iswr)
{
	store_integer(vu, op, VI(IS));
}

DEF(op_iaddiu)
{
	write_vi(vu, IT, VI(IS) + IMM15);
}

DEF(op_isubiu)
{
	write_vi(vu, IT, VI(IS) - IMM15);
}

DEF(op_iadd)
{
	write_vi(vu, ID, VI(IS) + VI(IT));
}

DEF(op_isub)
{
	write_vi(vu, ID, VI(IS) - VI(IT));
}

DEF(op_iaddi)
{
	write_vi(vu, IT, VI(IS) + ((INT32)(op << 21) >> 27));
}

DEF(op_iand)
{
	write_vi(vu, ID, VI(IS) & VI(IT));
}

DEF(op_ior)
{
	write_vi(vu, ID, VI(IS) | VI(IT));
}

DEF(op_fceq)
{
	VI(1) = clip_read(vu) == IMM24;
}

DEF(op_fcset)
{
	clip_set(vu, IMM24);
}

DEF(op_fcand)
{
	VI(1) = (clip_read(vu) & IMM24) != 0;
}

DEF(op_fcor)
{
	VI(1) = (clip_read(vu) | IMM24) == 0xffffff;
}

DEF(op_fcget)
{
	write_vi(vu, IT, clip_read(vu) & 0xfff);
}

DEF(op_fseq)
{
	write_vi(vu, IT, (flags_read(vu) >> 16) == IMM12);
}

DEF(op_fsset)
{
	/* only the sticky ones are writable */
	UINT32 value = flags_last(vu);

	flags_set(vu, (value & ~(STATUS_STICKY << 16)) | ((IMM12 & STATUS_STICKY) << 16));
}

DEF(op_fsand)
{
	write_vi(vu, IT, (flags_read(vu) >> 16) & IMM12);
}

DEF(op_fsor)
{
	write_vi(vu, IT, (flags_read(vu) >> 16) | IMM12);
}

DEF(op_fmeq)
{
	write_vi(vu, IT, (flags_read(vu) & 0xffff) == VI(IS));
}

DEF(op_fmand)
{
	write_vi(vu, IT, flags_read(vu) & VI(IS));
}

DEF(op_fmor)
{
	write_vi(vu, IT, flags_read(vu) | VI(IS));
}

static void branch(struct ps2_vu* vu, UINT32 target)
{
	vu->s.branch = 1;
	vu->s.branch_target = target & vu->micro_mask & ~7;
}

/* the PC is already at the next instruction */
#define BRANCH() branch(vu, vu->s.pc + IMM11 * 8)

DEF(op_b)
{
	BRANCH();
}

DEF(op_bal)
{
	write_vi(vu, IT, (vu->s.pc + 8) >> 3);
	BRANCH();
}

DEF(op_jr)
{
	branch(vu, VI(IS) << 3);
}

DEF(op_jalr)
{
	UINT32 target = VI(IS) << 3;

	write_vi(vu, IT, (vu->s.pc + 8) >> 3);
	branch(vu, target);
}

DEF(op_ibeq)
{
	if (VI(IS) == VI(IT))
		BRANCH();
}

DEF(op_ibne)
{
	if (VI(IS) != VI(IT))
		BRANCH();
}

DEF(op_ibltz)
{
	if ((INT16)VI(IS) < 0)
		BRANCH();
}

DEF(op_ibgtz)
{
	if ((INT16)VI(IS) > 0)
		BRANCH();
}

DEF(op_iblez)
{
	if ((INT16)VI(IS) <= 0)
		BRANCH();
}

DEF(op_ibgez)
{
	if ((INT16)VI(IS) >= 0)
		BRANCH();
}

DEF(op_move)
{
	r5900_quad d = VF(FS);

	if (FT)
		write_vector(&VF(FT), DEST, &d);
}

DEF(op_mr32)
{
	r5900_quad d;

	d.w[0] = VF(FS).w[1];
	d.w[1] = VF(FS).w[2];
	d.w[2] = VF(FS).w[3];
	d.w[3] = VF(FS).w[0];
	if (FT)
		write_vector(&VF(FT), DEST, &d);
}

static void broadcast(struct ps2_vu* vu, UINT32 op, UINT32 value)
{
	r5900_quad d;
	int n;

	for (n = 0; n < 4; ++n)
		d.w[n] = value;
	if (FT)
		write_vector(&VF(FT), DEST, &d);
}

DEF(op_mfir)
{
	broadcast(vu, op, (INT16)VI(IS));
}

DEF(op_mtir)
{
	write_vi(vu, IT, VF(FS).w[FSF]);
}

DEF(op_mfp)
{
	broadcast(vu, op, vu->s.p);
}

DEF(op_xtop)
{
	write_vi(vu, IT, vu->s.top);
}

DEF(op_xitop)
{
	write_vi(vu, IT, vu->s.itop);
}

DEF(op_xgkick)
{
	vu->s.kick = VI(IS) + 1;
}

/**
 * Division by zero, with the biggest value as result.
 */
static UINT32 div_zero(UINT32 s, UINT32 t, UINT32* flags)
{
	*flags = (s & 0x7f800000) ? STATUS_D : STATUS_I;
	return ((s ^ t) & 0x80000000) | 0x7f7fffff;
}

DEF(op_div)
{
	UINT32 s = VF(FS).w[FSF];
	UINT32 t = VF(FT).w[FTF];
	UINT32 flags = 0;
	UINT32 value;

	if (t & 0x7f800000)
		value = vu_put(vu_get(s) / vu_get(t));
	else
		value = div_zero(s, t, &flags);
	q_queue(vu, value, flags, VU_LATENCY_DIV);
}

DEF(op_sqrt)
{
	UINT32 t = VF(FT).w[FTF];

	q_queue(vu, vu_put(sqrtf(vu_get(t & 0x7fffffff))),
		(t & 0x80000000) && (t & 0x7f800000) ? STATUS_I : 0, VU_LATENCY_DIV);
}

DEF(op_rsqrt)
{
	UINT32 s = VF(FS).w[FSF];
	UINT32 t = VF(FT).w[FTF];
	UINT32 flags = 0;
	UINT32 value;

	if (t & 0x7f800000) {
		value = vu_put(vu_get(s) / sqrtf(vu_get(t & 0x7fffffff)));
		if (t & 0x80000000)
			flags = STATUS_I;
	} else {
		value = div_zero(s, t, &flags);
	}
	q_queue(vu, value, flags, VU_LATENCY_RSQRT);
}

static void random_next(struct ps2_vu* vu)
{
	UINT32 r = vu->s.r;

	vu->s.r = ((r << 1) ^ ((r >> 4) & 1) ^ ((r >> 22) & 1)) & 0x7fffff;
}

DEF(op_rget)
{
	broadcast(vu, op, vu->s.r | 0x3f800000);
}

DEF(op_rnext)
{
	random_next(vu);
	broadcast(vu, op, vu->s.r | 0x3f800000);
}

DEF(op_rinit)
{
	vu->s.r = VF(FS).w[FSF] & 0x7fffff;
}

DEF(op_rxor)
{
	vu->s.r = (vu->s.r ^ VF(FS).w[FSF]) & 0x7fffff;
}

/*
 * Elementary function unit, existing only in the VU1.
 */

static UINT32 sum_squares(const r5900_quad* s)
{
	return vu_add(vu_mul(s->w[0], s->w[0]),
			vu_add(vu_mul(s->w[1], s->w[1]), vu_mul(s->w[2], s->w[2])));
}

static UINT32 reciprocal(UINT32 value)
{
	if (!(value & 0x7f800000))
		return (value & 0x80000000) | 0x7f7fffff;
	return vu_put(1.0f / vu_get(value));
}

static UINT32 square_root(UINT32 value)
{
	return vu_put(sqrtf(vu_get(value & 0x7fffffff)));
}

/**
 * Sum of powers, with the exponents starting from 1.
 */
static UINT32 series(UINT32 value, const UINT32* constant, int count, int step)
{
	UINT32 power = value;
	UINT32 sum = 0;
	int i, j;

	for (i = 0; i < count; ++i) {
		sum = vu_add(sum, vu_mul(power, constant[i]));
		for (j = 0; j < step; ++j)
			power = vu_mul(power, value);
	}

	return sum;
}

static UINT32 arctangent(UINT32 y, UINT32 x)
{
	static const UINT32 constant[8] = {
		0x3f7ffff5, 0xbeaaa61c, 0x3e4c40a6, 0xbe0e6c63,
		0x3dc577df, 0xbd6501c4, 0x3cb31652, 0xbb84d7e7
	};
	UINT32 sum = vu_add(y, x);
	UINT32 value = vu_sub(y, x);

	if (sum & 0x7f800000)
		value = vu_put(vu_get(value) / vu_get(sum));

	return vu_add(series(value, constant, 8, 2), 0x3f490fdb);
}

DEF(op_esadd)
{
	p_queue(vu, sum_squares(&VF(FS)), 11);
}

DEF(op_ersadd)
{
	p_queue(vu, reciprocal(sum_squares(&VF(FS))), 18);
}

DEF(op_eleng)
{
	p_queue(vu, square_root(sum_squares(&VF(FS))), 18);
}

DEF(op_erleng)
{
	p_queue(vu, reciprocal(square_root(sum_squares(&VF(FS)))), 24);
}

DEF(op_eatanxy)
{
	p_queue(vu, arctangent(VF(FS).w[1], VF(FS).w[0]), 54);
}

DEF(op_eatanxz)
{
	p_queue(vu, arctangent(VF(FS).w[2], VF(FS).w[0]), 54);
}

DEF(op_esum)
{
	const r5900_quad* s = &VF(FS);

	p_queue(vu, vu_add(s->w[0], vu_add(s->w[1], vu_add(s->w[2], s->w[3]))), 12);
}

DEF(op_ercpr)
{
	p_queue(vu, reciprocal(VF(FS).w[FSF]), 12);
}

DEF(op_esqrt)
{
	p_queue(vu, square_root(VF(FS).w[FSF]), 12);
}

DEF(op_ersqrt)
{
	p_queue(vu, reciprocal(square_root(VF(FS).w[FSF])), 18);
}

DEF(op_esin)
{
	static const UINT32 constant[5] = {
		0x3f800000, 0xbe2aaaa4, 0x3c08873e, 0xb94fb21f, 0x362e9c14
	};

	p_queue(vu, series(VF(FS).w[FSF], constant, 5, 2), 29);
}

DEF(op_eatan)
{
	static const UINT32 one = 0x3f800000;

	p_queue(vu, arctangent(VF(FS).w[FSF], one), 54);
}

DEF(op_eexp)
{
	static const UINT32 constant[6] = {
		0x3e7fffa8, 0x3d0007f4, 0x3b29d3ff, 0x3933e553, 0x36b63510, 0x353961ac
	};
	UINT32 value = vu_add(series(VF(FS).w[FSF], constant, 6, 1), 0x3f800000);

	value = vu_mul(value, value);
	value = vu_mul(value, value);
	p_queue(vu, reciprocal(value), 44);
}

/*
 * Decoder.
 */

/**
 * Fill the information of an instruction reading two vectors.
 */
static void info_read(struct ps2_vu_info* info, UINT32 s, UINT32 s_mask, UINT32 t, UINT32 t_mask)
{
	info->read_vf[0] = s;
	info->read_mask[0] = s_mask;
	info->read_vf[1] = t;
	info->read_mask[1] = t_mask;
}

static void info_write(struct ps2_vu_info* info, UINT32 d, UINT32 mask)
{
	info->write_vf = d;
	info->write_mask = mask;
}

/**
 * Operations in the last four positions of the function field, common to the upper
 * and lower instructions.
 */
static ps2_vu_handler decode_special(UINT32 op, struct ps2_vu_info* info)
{
	static const ps2_vu_handler upper_table[12][4] = {
		{ op_adda_bc, op_adda_bc, op_adda_bc, op_adda_bc },
		{ op_suba_bc, op_suba_bc, op_suba_bc, op_suba_bc },
		{ op_madda_bc, op_madda_bc, op_madda_bc, op_madda_bc },
		{ op_msuba_bc, op_msuba_bc, op_msuba_bc, op_msuba_bc },
		{ op_itof0, op_itof4, op_itof12, op_itof15 },
		{ op_ftoi0, op_ftoi4, op_ftoi12, op_ftoi15 },
		{ op_mula_bc, op_mula_bc, op_mula_bc, op_mula_bc },
		{ op_mula_q, op_abs, op_mula_i, op_clip },
		{ op_adda_q, op_madda_q, op_adda_i, op_madda_i },
		{ op_suba_q, op_msuba_q, op_suba_i, op_msuba_i },
		{ op_adda, op_madda, op_mula, 0 },
		{ op_suba, op_msuba, op_opmula, op_nop }
	};
	UINT32 group = (op >> 6) & 31;
	UINT32 dest = DEST;

	if (group < 12) {
		ps2_vu_handler handler = upper_table[group][op & 3];

		info->flags = VU_INFO_MAC;
		switch (group) {
		case 0 :
		case 1 :
		case 2 :
		case 3 :
		case 6 :
			info_read(info, FS, dest, FT, 8 >> BC);
			break;
		case 4 :
		case 5 :
			info_read(info, FS, dest, 0, 0);
			info_write(info, FT, dest);
			info->flags = 0;
			break;
		case 7 :
			info_read(info, FS, dest, 0, 0);
			if ((op & 3) == 1) {
				info_write(info, FT, dest);
				info->flags = 0;
			} else if ((op & 3) == 3) {
				info_read(info, FS, 14, FT, 1);
				info->flags = 0;
			}
			break;
		case 8 :
		case 9 :
			info_read(info, FS, dest, 0, 0);
			break;
		default :
			if (handler == op_nop)
				info->flags = 0;
			else if (handler == op_opmula)
				info_read(info, FS, 14, FT, 14);
			else
				info_read(info, FS, dest, FT, dest);
			break;
		}
		return handler;
	}

	switch ((group << 2) | (op & 3)) {
	case 0x30 :
		info_read(info, FS, dest, 0, 0);
		info_write(info, FT, dest);
		return op_move;
	case 0x31 :
		info_read(info, FS, (dest >> 1) | ((dest & 1) << 3), 0, 0);
		info_write(info, FT, dest);
		return op_mr32;
	case 0x34 :
	case 0x36 :
		info->read_vi[0] = IS;
		info->write_vi = IS;
		info->flags = VU_INFO_DELAY;
		info_write(info, FT, dest);
		return (op & 2) ? op_lqd : op_lqi;
	case 0x35 :
	case 0x37 :
		info->read_vi[0] = IT;
		info->write_vi = IT;
		info->flags = VU_INFO_DELAY;
		info_read(info, FS, dest, 0, 0);
		return (op & 2) ? op_sqd : op_sqi;
	case 0x38 :
	case 0x3a :
		info_read(info, FS, 8 >> FSF, FT, 8 >> FTF);
		info->flags = VU_INFO_Q;
		return (op & 2) ? op_rsqrt : op_div;
	case 0x39 :
		info_read(info, FT, 8 >> FTF, 0, 0);
		info->flags = VU_INFO_Q;
		return op_sqrt;
	case 0x3b :
		info->flags = VU_INFO_Q;
		return op_nop;
	case 0x3c :
		info_read(info, FS, 8 >> FSF, 0, 0);
		info->write_vi = IT;
		info->flags = VU_INFO_DELAY;
		return op_mtir;
	case 0x3d :
		info->read_vi[0] = IS;
		info_write(info, FT, dest);
		return op_mfir;
	case 0x3e :
		info->read_vi[0] = IS;
		info->write_vi = IT;
		info->flags = VU_INFO_LOAD;
		return op_ilwr;
	case 0x3f :
		info->read_vi[0] = IS;
		info->read_vi[1] = IT;
		return op_iswr;
	case 0x40 :
		info_write(info, FT, dest);
		return op_rnext;
	case 0x41 :
		info_write(info, FT, dest);
		return op_rget;
	case 0x42 :
		info_read(info, FS, 8 >> FSF, 0, 0);
		return op_rinit;
	case 0x43 :
		info_read(info, FS, 8 >> FSF, 0, 0);
		return op_rxor;
	case 0x64 :
		info_write(info, FT, dest);
		return op_mfp;
	case 0x68 :
		info->write_vi = IT;
		info->flags = VU_INFO_DELAY;
		return op_xtop;
	case 0x69 :
		info->write_vi = IT;
		info->flags = VU_INFO_DELAY;
		return op_xitop;
	case 0x6c :
		info->read_vi[0] = IS;
		info->flags = VU_INFO_KICK;
		return op_xgkick;
	case 0x7b :
		info->flags = VU_INFO_P;
		return op_nop;
	}

	if (group >= 28) {
		static const ps2_vu_handler table[4][4] = {
			{ op_esadd, op_ersadd, op_eleng, op_erleng },
			{ op_eatanxy, op_eatanxz, op_esum, 0 },
			{ op_esqrt, op_ersqrt, op_ercpr, op_nop },
			{ op_esin, op_eatan, op_eexp, 0 }
		};
		static const UINT8 mask[4][4] = {
			{ 14, 14, 14, 14 },
			{ 12, 10, 15, 0 },
			{ 0, 0, 0, 0 },
			{ 0, 0, 0, 0 }
		};

		info_read(info, FS, mask[group - 28][op & 3], 0, 0);
		if (group >= 30)
			info->read_mask[0] = 8 >> FSF;
		info->flags = VU_INFO_P;
		return table[group - 28][op & 3];
	}

	return 0;
}

ps2_vu_handler ps2_vu_decode_upper(UINT32 op, struct ps2_vu_info* info)
{
	static const ps2_vu_handler broadcast_table[7] = {
		op_add_bc, op_sub_bc, op_madd_bc, op_msub_bc, op_max_bc, op_mini_bc, op_mul_bc
	};
	static const ps2_vu_handler table[20] = {
		op_mul_q, op_max_i, op_mul_i, op_mini_i,
		op_add_q, op_madd_q, op_add_i, op_madd_i, op_sub_q, op_msub_q, op_sub_i, op_msub_i,
		op_add, op_madd, op_mul, op_max, op_sub, op_msub, op_opmsub, op_mini
	};
	UINT32 function = op & 0x3f;
	ps2_vu_handler handler;

	memset(info, 0, sizeof(*info));

	if (function >= 0x3c) {
		if (((op >> 6) & 31) >= 12)
			return 0;
		return decode_special(op, info);
	}
	if (function >= 0x30)
		return 0;

	info->flags = VU_INFO_MAC;
	info_write(info, FD, DEST);
	if (function < 0x1c) {
		handler = broadcast_table[function >> 2];
		info_read(info, FS, DEST, FT, 8 >> BC);
		if (handler == op_max_bc || handler == op_mini_bc)
			info->flags = 0;
		if (handler == op_add_bc && FT == 0 && BC != 3)
			handler = op_add_zero;
		return handler;
	}

	handler = table[function - 0x1c];
	if (function < 0x28)
		info_read(info, FS, DEST, 0, 0);
	else
		info_read(info, FS, DEST, FT, DEST);
	if (handler == op_max || handler == op_mini || handler == op_max_i || handler == op_mini_i) {
		info->flags = 0;
	} else if (handler == op_opmsub) {
		info_read(info, FS, 14, FT, 14);
		info_write(info, FD, 14);
	} else if (handler == op_sub && FS == FT) {
		handler = op_sub_self;
	}

	return handler;
}

/**
 * Integer operations of three registers, common to the main CPU.
 */
static ps2_vu_handler decode_integer(UINT32 op, struct ps2_vu_info* info)
{
	info->read_vi[0] = IS;
	info->read_vi[1] = IT;
	info->write_vi = ID;
	info->flags = VU_INFO_DELAY;

	switch (op & 0x3f) {
	case 0x30 : return op_iadd;
	case 0x31 : return op_isub;
	case 0x32 :
		info->read_vi[1] = 0;
		info->write_vi = IT;
		return op_iaddi;
	case 0x34 : return op_iand;
	case 0x35 : return op_ior;
	}

	return 0;
}

ps2_vu_handler ps2_vu_decode_lower(UINT32 op, struct ps2_vu_info* info)
{
	memset(info, 0, sizeof(*info));

	switch (op >> 25) {
	case 0x00 :
		info->read_vi[0] = IS;
		info_write(info, FT, DEST);
		return op_lq;
	case 0x01 :
		info->read_vi[0] = IT;
		info_read(info, FS, DEST, 0, 0);
		return op_sq;
	case 0x04 :
		info->read_vi[0] = IS;
		info->write_vi = IT;
		info->flags = VU_INFO_LOAD;
		return op_ilw;
	case 0x05 :
		info->read_vi[0] = IS;
		info->read_vi[1] = IT;
		return op_isw;
	case 0x08 :
	case 0x09 :
		info->read_vi[0] = IS;
		info->write_vi = IT;
		info->flags = VU_INFO_DELAY;
		return (op & 0x02000000) ? op_isubiu : op_iaddiu;
	case 0x10 : info->write_vi = 1; return op_fceq;
	case 0x11 : return op_fcset;
	case 0x12 : info->write_vi = 1; return op_fcand;
	case 0x13 : info->write_vi = 1; return op_fcor;
	case 0x14 : info->write_vi = IT; return op_fseq;
	case 0x15 : return op_fsset;
	case 0x16 : info->write_vi = IT; return op_fsand;
	case 0x17 : info->write_vi = IT; return op_fsor;
	case 0x18 :
	case 0x1a :
	case 0x1b :
		info->read_vi[0] = IS;
		info->write_vi = IT;
		return (op >> 25) == 0x18 ? op_fmeq : (op >> 25) == 0x1a ? op_fmand : op_fmor;
	case 0x1c : info->write_vi = IT; return op_fcget;
	case 0x20 : return op_b;
	case 0x21 : info->write_vi = IT; return op_bal;
	case 0x24 : info->read_vi[0] = IS; return op_jr;
	case 0x25 : info->read_vi[0] = IS; info->write_vi = IT; return op_jalr;
	case 0x28 :
	case 0x29 :
		info->read_vi[0] = IS;
		info->read_vi[1] = IT;
		info->flags = VU_INFO_BRANCH;
		return (op & 0x02000000) ? op_ibne : op_ibeq;
	case 0x2c :
	case 0x2d :
	case 0x2e :
	case 0x2f :
	{
		static const ps2_vu_handler table[4] = { op_ibltz, op_ibgtz, op_iblez, op_ibgez };
		info->read_vi[0] = IS;
		info->flags = VU_INFO_BRANCH;
		return table[(op >> 25) & 3];
	}
	case 0x40 :
		if ((op & 0x3f) >= 0x3c) {
			if (((op >> 6) & 31) < 12)
				return 0;
			return decode_special(op, info);
		}
		return decode_integer(op, info);
	}

	return 0;
}

/*
 * Execution.
 */

static void decode_pair(struct ps2_vu* vu, UINT32 pc)
{
	struct ps2_vu_pair* pair = &vu->pair[pc >> 3];
	const UINT32* code = (const UINT32*)(vu->micro + pc);

	pair->lower_op = code[0];
	pair->upper_op = code[1];
	pair->upper = ps2_vu_decode_upper(pair->upper_op, &pair->upper_info);
	if (!pair->upper) {
		logerror("ps2vu: Unknown upper instruction %08x in the VU%d at %04x\n", pair->upper_op, vu->unit, pc);
		memset(&pair->upper_info, 0, sizeof(pair->upper_info));
		pair->upper = op_nop;
	}

	if (pair->upper_op & VU_BIT_I) {
		/* the lower one is an immediate value */
		pair->lower = 0;
		memset(&pair->lower_info, 0, sizeof(pair->lower_info));
	} else {
		pair->lower = ps2_vu_decode_lower(pair->lower_op, &pair->lower_info);
		if (!pair->lower) {
			if (pair->lower_op)
				logerror("ps2vu: Unknown lower instruction %08x in the VU%d at %04x\n", pair->lower_op, vu->unit, pc);
			memset(&pair->lower_info, 0, sizeof(pair->lower_info));
		} else if (pair->lower == op_nop) {
			/* only the wait is needed */
			pair->lower = 0;
		}
	}

	pair->conflict = pair->upper_info.write_vf
		&& (pair->upper_info.write_vf == pair->lower_info.read_vf[0]
		|| pair->upper_info.write_vf == pair->lower_info.read_vf[1]
		|| pair->upper_info.write_vf == pair->lower_info.write_vf);
}

static inline UINT32 wait_info(struct ps2_vu* vu, const struct ps2_vu_info* info, UINT32 time)
{
	int i, n;

	for (i = 0; i < 2; ++i) {
		if (info->read_vf[i]) {
			const UINT32* ready = vu->s.vf_ready[info->read_vf[i]];
			for (n = 0; n < 4; ++n) {
				if (HAS(info->read_mask[i], n) && time < ready[n])
					time = ready[n];
			}
		}
	}

	return time;
}

static inline void write_info(struct ps2_vu* vu, const struct ps2_vu_info* info)
{
	if (info->write_vf) {
		UINT32* ready = vu->s.vf_ready[info->write_vf];
		int n;

		for (n = 0; n < 4; ++n) {
			if (HAS(info->write_mask, n))
				ready[n] = vu->s.time + VU_LATENCY;
		}
	}
}

/**
 * Conditional branch just after an instruction changing its register. The value
 * used is the one before the instruction.
 */
static void delayed_branch(struct ps2_vu* vu, const struct ps2_vu_pair* pair)
{
	UINT32 n = vu->s.vi_delay_register;
	UINT32 value = VI(n);

	VI(n) = vu->s.vi_delay_value;
	pair->lower(vu, pair->lower_op);
	VI(n) = value;
}

static inline void execute_lower(struct ps2_vu* vu, const struct ps2_vu_pair* pair)
{
	const struct ps2_vu_info* info = &pair->lower_info;

	if ((info->flags & VU_INFO_BRANCH) && vu->s.vi_delay_time == vu->s.time) {
		delayed_branch(vu, pair);
		return;
	}

	if ((info->flags & VU_INFO_DELAY) && info->write_vi) {
		/* a sequence of changes keeps the value before the first one */
		if (vu->s.vi_delay_time != vu->s.time || vu->s.vi_delay_register != info->write_vi) {
			vu->s.vi_delay_register = info->write_vi;
			vu->s.vi_delay_value = VI(info->write_vi);
		}
		vu->s.vi_delay_time = vu->s.time + 1;
	}

	pair->lower(vu, pair->lower_op);
}

static void kick(struct ps2_vu* vu)
{
	UINT32 address = vu->s.kick - 1;

	vu->s.kick = 0;
	if (vu->unit == 1)
		ps2_gif_path1((const r5900_quad*)vu->memory, address & vu->memory_mask);
}

static void vu_step(struct ps2_vu* vu)
{
	UINT32 pc = vu->s.pc;
	struct ps2_vu_pair* pair = &vu->pair[pc >> 3];
	const struct ps2_vu_info* lower_info;
	UINT32 pending_kick = vu->s.kick;
	UINT32 jump = vu->s.branch;
	UINT32 jump_target = vu->s.branch_target;
	UINT32 time;

	if (!pair->upper)
		decode_pair(vu, pc);

	/* wait for the registers */
	lower_info = &pair->lower_info;
	time = wait_info(vu, &pair->upper_info, vu->s.time);
	time = wait_info(vu, lower_info, time);
	if (time < vu->s.vi_ready[lower_info->read_vi[0]])
		time = vu->s.vi_ready[lower_info->read_vi[0]];
	if (time < vu->s.vi_ready[lower_info->read_vi[1]])
		time = vu->s.vi_ready[lower_info->read_vi[1]];

	if (vu->s.q_time) {
		if ((lower_info->flags & VU_INFO_Q) && time < vu->s.q_time)
			time = vu->s.q_time;
		if (time >= vu->s.q_time)
			q_commit(vu);
	}
	if (vu->s.p_time) {
		if ((lower_info->flags & VU_INFO_P) && time < vu->s.p_time)
			time = vu->s.p_time;
		if (time >= vu->s.p_time)
			p_commit(vu);
	}
	vu->s.time = time;

	/* a second kick waits for the first one */
	if (pending_kick && (lower_info->flags & VU_INFO_KICK)) {
		kick(vu);
		pending_kick = 0;
	}

	/*
	 * A branch in the delay slot of another one jumps after a single instruction at the
	 * target of the first one.
	 */
	vu->s.pc = (pc + 8) & vu->micro_mask;
	vu->s.branch = 0;

	if (pair->conflict) {
		/* the two instructions see the same registers, and the upper one wins */
		UINT32 n = pair->upper_info.write_vf;
		r5900_quad before = VF(n);
		r5900_quad after;

		pair->upper(vu, pair->upper_op);
		after = VF(n);
		VF(n) = before;
		if (pair->lower)
			execute_lower(vu, pair);
		VF(n) = after;
	} else {
		pair->upper(vu, pair->upper_op);
		if (pair->lower)
			execute_lower(vu, pair);
	}

	write_info(vu, lower_info);
	write_info(vu, &pair->upper_info);
	if (lower_info->flags & VU_INFO_LOAD)
		vu->s.vi_ready[lower_info->write_vi] = lower_info->write_vi ? time + VU_LATENCY : 0;

	/* the data stored just after the kick is still sent */
	if (pending_kick)
		kick(vu);

	if (jump)
		vu->s.pc = jump_target;
	if (vu->s.end && --vu->s.end == 0)
		vu->s.running = 0;

	if (pair->upper_op & (VU_BIT_I | VU_BIT_E | VU_BIT_D | VU_BIT_T)) {
		if (pair->upper_op & VU_BIT_I)
			vu->s.i = pair->lower_op;
		if ((pair->upper_op & VU_BIT_E) && vu->s.running)
			vu->s.end = 1;
		if ((pair->upper_op & (VU_BIT_D | VU_BIT_T)) && vu->s.running) {
			UINT32 enable = ps2_vu_fbrst >> (vu->unit * 8);
			if (((pair->upper_op & VU_BIT_D) && (enable & 4))
				|| ((pair->upper_op & VU_BIT_T) && (enable & 8))) {
				vu->s.stopped = 1;
				vu->s.running = 0;
				ps2_intc_assert(PS2_INTC_VU0 + vu->unit);
			}
		}
	}

	vu->s.time = time + 1;
}

#include "ps2vujit.c"

static void vu_execute(struct ps2_vu* vu)
{
	UINT32 mode = r5900_fp_enter();
	UINT32 start = vu->s.time;

	if (jit_enabled) {
		jit_execute(vu);
	} else {
		while (vu->s.running && vu->s.time - start < CYCLES_MAX)
			vu_step(vu);
	}

	if (vu->s.running) {
		logerror("ps2vu: Microprogram not terminated in the VU%d at %04x\n", vu->unit, vu->s.pc);
	} else {
		if (vu->s.kick)
			kick(vu);
		if (vu->s.q_time)
			q_commit(vu);
		if (vu->s.p_time)
			p_commit(vu);
	}

	r5900_fp_leave(mode);
}

void ps2_vu_start(int unit, UINT32 address)
{
	struct ps2_vu* vu = &ps2_vu[unit];

	/* the time restarts from zero, with nothing pending */
	flags_set(vu, flags_last(vu));
	clip_set(vu, clip_last(vu));
	memset(vu->s.vf_ready, 0, sizeof(vu->s.vf_ready));
	memset(vu->s.vi_ready, 0, sizeof(vu->s.vi_ready));
	vu->s.vi_delay_time = 0xffffffff;
	vu->s.time = 0;
	vu->s.branch = 0;
	vu->s.end = 0;
	vu->s.kick = 0;
	vu->s.pc = address & vu->micro_mask & ~7;
	vu->s.stopped = 0;
	vu->s.running = 1;

	vu_execute(vu);
}

void ps2_vu_continue(int unit)
{
	if (ps2_vu[unit].s.running)
		vu_execute(&ps2_vu[unit]);
}

void ps2_vu_invalidate(int unit, UINT32 address, UINT32 size)
{
	struct ps2_vu* vu = &ps2_vu[unit];
	UINT32 pc;

	for (pc = address & ~7; pc < address + size; pc += 8)
		vu->pair[(pc & vu->micro_mask) >> 3].upper = 0;
	jit_invalidate(unit);
}

/*
 * Access from the main CPU.
 */

UINT32 ps2_vu_fbrst;
static UINT32 cmsar0;

int ps2_vu0_condition(void)
{
	return ps2_vu[1].s.running;
}

static UINT32 vpu_stat(void)
{
	UINT32 stat = 0;
	int unit;

	for (unit = 0; unit < 2; ++unit) {
		if (ps2_vu[unit].s.running)
			stat |= 0x01 << (unit * 8);
		if (ps2_vu[unit].s.stopped)
			stat |= 0x04 << (unit * 8);
	}

	return stat;
}

static UINT32 control_read(UINT32 n)
{
	struct ps2_vu* vu = &ps2_vu[0];

	if (n < 16)
		return VI(n);

	switch (n) {
	case 16 : return flags_last(vu) >> 16;
	case 17 : return flags_last(vu) & 0xffff;
	case 18 : return clip_last(vu);
	case 20 : return vu->s.r | 0x3f800000;
	case 21 : return vu->s.i;
	case 22 : return vu->s.q;
	case 26 : return vu->s.pc >> 3;
	case 27 : return cmsar0;
	case 28 : return ps2_vu_fbrst;
	case 29 : return vpu_stat();
	}

	return 0;
}

static void control_write(UINT32 n, UINT32 data)
{
	struct ps2_vu* vu = &ps2_vu[0];
	int unit;

	if (n < 16) {
		write_vi(vu, n, data);
		return;
	}

	switch (n) {
	case 16 :
		flags_set(vu, (flags_last(vu) & ~(STATUS_STICKY << 16)) | ((data & STATUS_STICKY) << 16));
		break;
	case 18 : clip_set(vu, data & 0xffffff); break;
	case 20 : vu->s.r = data & 0x7fffff; break;
	case 21 : vu->s.i = data; break;
	case 22 : vu->s.q = data; break;
	case 27 : cmsar0 = data & 0xffff; break;
	case 28 :
		for (unit = 0; unit < 2; ++unit) {
			UINT32 command = data >> (unit * 8);
			if (command & 3) {
				/* break and reset */
				ps2_vu[unit].s.running = 0;
				ps2_vu[unit].s.stopped = 0;
			}
		}
		ps2_vu_fbrst = data & 0x0c0c;
		break;
	case 31 :
		ps2_vu_continue(1);
		ps2_vu_start(1, (data & 0xffff) << 3);
		break;
	}
}

void ps2_vu0_macro(struct r5900_state* state, UINT32 op)
{
	struct ps2_vu* vu = &ps2_vu[0];
	struct ps2_vu_info info;
	ps2_vu_handler handler;

	if (!(op & 0x02000000)) {
		switch ((op >> 21) & 31) {
		case 1 : /* QMFC2 */
			if (FT)
				state->r[FT] = VF(FS);
			break;
		case 2 : /* CFC2 */
			if (FT)
				state->r[FT].sd[0] = (INT32)control_read(FS);
			break;
		case 5 : /* QMTC2 */
			if (FS)
				VF(FS) = state->r[FT];
			break;
		case 6 : /* CTC2 */
			control_write(FS, state->r[FT].w[0]);
			break;
		}
		return;
	}

	switch (op & 0x3f) {
	case 0x38 : /* VCALLMS */
		ps2_vu_continue(0);
		ps2_vu_start(0, ((op >> 6) & 0x7fff) << 3);
		return;
	case 0x39 : /* VCALLMSR */
		ps2_vu_continue(0);
		ps2_vu_start(0, cmsar0 << 3);
		return;
	}

	if ((op & 0x3f) < 0x30)
		handler = ps2_vu_decode_upper(op, &info);
	else if ((op & 0x3f) < 0x3c)
		handler = decode_integer(op, &info);
	else
		handler = decode_special(op, &info);

	if (!handler) {
		logerror("ps2vu: Unknown instruction %08x at %08x\n", op, state->ppc);
		return;
	}

	handler(vu, op);

	/* the main CPU waits for the divider */
	if (vu->s.q_time)
		q_commit(vu);
}

/*
 * Memory mapped in the main CPU: micro and data memory of the VU0, repeated in 16 KB
 * each, and of the VU1.
 */

UINT8* ps2_vu_memory(UINT32 address)
{
	struct ps2_vu* vu = &ps2_vu[(address >> 15) & 1];

	if (address & 0x4000)
		return vu->memory + (address & ((vu->memory_mask << 4) | 0xf));
	return vu->micro + (address & vu->micro_mask);
}

UINT32 ps2_vu_read(UINT32 address)
{
	return *(UINT32*)ps2_vu_memory(address & ~3);
}

void ps2_vu_write(UINT32 address, UINT32 data)
{
	*(UINT32*)ps2_vu_memory(address & ~3) = data;
	ps2_vu_written(address, 4);
}

void ps2_vu_written(UINT32 address, UINT32 size)
{
	if (!(address & 0x4000))
		ps2_vu_invalidate((address >> 15) & 1, address & 0x3fff, size);
}

void ps2_vu_reset(void)
{
	int unit;

	for (unit = 0; unit < 2; ++unit) {
		struct ps2_vu* vu = &ps2_vu[unit];
		memset(&vu->s, 0, sizeof(vu->s));
		vu->s.vf[0].w[3] = 0x3f800000;
		memset(vu->memory, 0, (vu->memory_mask + 1) * 16);
		memset(vu->micro, 0, vu->micro_mask + 1);
		ps2_vu_invalidate(unit, 0, vu->micro_mask + 1);
	}
	ps2_vu_fbrst = 0;
	cmsar0 = 0;
}

static void vu_postload(void)
{
	ps2_vu_invalidate(0, 0, ps2_vu[0].micro_mask + 1);
	ps2_vu_invalidate(1, 0, ps2_vu[1].micro_mask + 1);
}

void ps2_vu_init(void)
{
	int unit;

	for (unit = 0; unit < 2; ++unit) {
		struct ps2_vu* vu = &ps2_vu[unit];
		UINT32 size = unit ? 0x4000 : 0x1000;
		UINT32* state = (UINT32*)&vu->s;

		vu->unit = unit;
		vu->memory_mask = size / 16 - 1;
		vu->micro_mask = size - 1;
		vu->memory = auto_malloc(size);
		vu->micro = auto_malloc(size);
		vu->pair = auto_malloc(size / 8 * sizeof(struct ps2_vu_pair));
		state_save_register_item_pointer("ps2vu", unit, state, sizeof(vu->s) / 4);
		state_save_register_item_pointer("ps2vu", unit, vu->memory, size);
		state_save_register_item_pointer("ps2vu", unit, vu->micro, size);
	}
	state_save_register_item("ps2vu", 0, ps2_vu_fbrst);
	state_save_register_item("ps2vu", 0, cmsar0);
	state_save_register_func_postload(vu_postload);

	jit_init();
}

