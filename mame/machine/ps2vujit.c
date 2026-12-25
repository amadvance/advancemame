// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Recompiler of the PlayStation 2 vector units, built on sljit (included by ps2vu.c).
 *
 * The timing of the instructions depends only on the registers used, and then it's
 * computed when translating. A block is a sequence of instructions up to a branch, with
 * its delay slot, and it's valid only for a specific state of the pipelines at its start.
 * If the same code is reached with another state, a different block is generated. In this
 * way the native code contains only the operations, without any test of the pipelines.
 *
 * The MAC and the status flags are computed only if they can be read, looking at the next
 * instructions.
 *
 * The microprograms are often replaced by the games, and some of them are loaded many
 * times in each frame. The blocks belong to a program, that has a copy of the instructions
 * used, and the program is searched again comparing them after each change.
 *
 * The state of the unit is the same of the interpreter, except for the pipelines, that are
 * converted when passing from one to the other. The interpreter executes the rare cases
 * not supported.
 *
 * Only for the 64-bit hosts with the SIMD instructions of sljit_mame_simd.c.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device.
 */

#include <stddef.h>
#include "sljit_mame.h"

#if SLJIT_MAME_SUPPORTED && defined(SLJIT_64BIT_ARCHITECTURE) && SLJIT_64BIT_ARCHITECTURE

#define JIT_PAIR_MAX 256 /* instructions in a block */
#define SITE_MAX 32 /* calls of a subroutine */
#define JIT_SPACE_MAX 0x04000000 /* native code after which everything is discarded */

#define NEED_MAC 1
#define NEED_STATUS 2

/**
 * Pipelines at the start of a block. All the times are the remaining ones.
 */
struct jit_state {
	UINT8 vf[32]; /* two bits for each component, with x in the lowest ones */
	UINT8 vi[16];
	UINT8 q; /* time of the divider, 0 if nothing is pending */
	UINT8 p;
	UINT8 delay; /* register with a delayed value for the branches, 0 if none */
	UINT8 kick; /* if there is a pending kick */
	UINT8 end; /* if the next instruction is the last one */
	UINT8 pad[3];
};

/**
 * End of a block. The entry is the native code of the next block. Until it's not known,
 * it returns to the caller.
 */
struct jit_link {
	void* entry;
	struct jit_link* next; /* all the ones of the same block */
	UINT32 pc;
	UINT32 kind;
	struct jit_state state;
};

enum {
	LINK_DIRECT,
	LINK_INDIRECT, /* the address is in the state of the unit */
	LINK_INTERPRET, /* the next instruction has to be interpreted */
	LINK_END
};

struct jit_block {
	struct jit_block* next; /* starting at the same address, with other pipelines */
	struct jit_state state;
	void* code;
	void* entry;
	struct jit_link* link;
};

struct jit_program {
	struct jit_program* next;
	int status; /* if the status flags are read */
	int divider; /* if also the ones of the divider are read */
	UINT32 low; /* range of the instructions used */
	UINT32 high;
	struct jit_block* block[2048];
	UINT64 used[2048]; /* all the bits set if the instruction is used */
	UINT64 source[1]; /* copy of the instructions */
};

/**
 * Programs starting from each address.
 */
struct jit_start {
	struct jit_program* list; /* the last used is the first one */
	UINT32 generation; /* if equal at the one of the unit, the first program is valid */
};

static struct jit_unit {
	struct jit_start start[2048];
	UINT32 generation; /* changed when the instructions are changed */
} jit_unit[2];

static int jit_enabled;
static size_t jit_space;

static void* jit_common;
static struct jit_link* (SLJIT_FUNC*jit_enter)(void* vu, void* entry, sljit_sw budget);
static sljit_uw jit_exit_return; /* return the link in R0 */

/* constants, in the order of the enum */
enum {
	CONST_SIGN,
	CONST_ABS,
	CONST_MAX, /* biggest value, positive */
	CONST_MIN, /* biggest value, negative */
	CONST_ZERO,
	CONST_ITOF4,
	CONST_ITOF12,
	CONST_ITOF15,
	CONST_FTOI4,
	CONST_FTOI12,
	CONST_FTOI15
};

static const r5900_quad jit_const[] __attribute__((aligned(16))) = {
#define SPLAT(x) { .w = { x, x, x, x } }
	SPLAT(0x80000000),
	SPLAT(0x7fffffff),
	SPLAT(0x7f7fffff),
	SPLAT(0xff7fffff),
	SPLAT(0),
	SPLAT(0x3d800000),
	SPLAT(0x39800000),
	SPLAT(0x38000000),
	SPLAT(0x41800000),
	SPLAT(0x45800000),
	SPLAT(0x47000000)
#undef SPLAT
};

/**
 * MAC flags, with the status flags in the high half, from the signs in the high four bits
 * and from the zeros in the low ones, with x in the bit 0.
 */
static UINT32 jit_mac_table[256];

/**
 * Clip flags from the three signs in the bits 3-5 and the three comparisons in the bits 0-2.
 */
static UINT32 jit_clip_table[64];

#define JVU SLJIT_S0
#define JMEMORY SLJIT_S1
#define JTEMP SLJIT_S2 /* condition or target of the branch */
#define JBUDGET SLJIT_S3
#define JCONST SLJIT_S4

#define T0 SLJIT_VR0
#define T1 SLJIT_VR1
#define T2 SLJIT_VR2
#define T3 SLJIT_VR3
#define HOST_FIRST 4
#if SLJIT_NUMBER_OF_VECTOR_REGISTERS >= 28
#define HOST_MAX 24
#else
#define HOST_MAX (SLJIT_NUMBER_OF_VECTOR_REGISTERS - HOST_FIRST)
#endif
#define HOST_USED SLJIT_NUMBER_OF_VECTOR_REGISTERS

#define JIT_CONTEXT (4 | SLJIT_ENTER_FLOAT(HOST_USED) | SLJIT_ENTER_VECTOR(HOST_USED)), 5, 0

#define SMEM(field) SLJIT_MEM1(JVU), (sljit_sw)offsetof(struct ps2_vu, s.field)
#define SVI(n) SLJIT_MEM1(JVU), (sljit_sw)(offsetof(struct ps2_vu, s.vi) + (n) * 4)
#define SCONST(n) SLJIT_MEM1(JCONST), (sljit_sw)((n) * 16)

#define ACC 32 /* index of the accumulator */

#if SLJIT_NUMBER_OF_VECTOR_REGISTERS >= 30
/* the constants used more often are always in registers */
#define REG_MAX SLJIT_VR(28)
#define REG_MIN SLJIT_VR(29)
#endif

/**
 * Copy of a vector register in the host.
 *
 * All the masks have x in the bit 3, as in the instructions.
 */
struct jit_vector {
	int host; /* register, or 0 */
	int dirty; /* if the memory isn't updated */
	UINT32 raw; /* components with the original value, the others are clamped */
	UINT32 clean; /* components with a value representable in the host */
	UINT32 stamp; /* last use */
};

/**
 * Values put in a queue of flags by the block. The position of the one visible by an
 * instruction is then known when translating.
 */
struct jit_ring {
	int count;
	int time[VU_FLAG_RING]; /* the last one is the first */
	int all; /* if the ones before are all equal */
};

static struct {
	struct sljit_compiler* C;
	struct ps2_vu* vu;
	struct jit_program* program;
	struct jit_block* block;
	struct jit_vector vf[33];
	int host[HOST_MAX]; /* register in each host one, or -1 */
	UINT32 stamp;
	UINT32 lock; /* host registers in use by the current instruction */

	/* pipelines, with the time from the start of the block */
	int time;
	int vf_ready[32][4];
	int vi_ready[16];
	int q_time; /* 0 if nothing is pending */
	int p_time;
	int q_clean; /* if the value was computed in this block */
	int delay_register;
	int delay_time;
	int kick;
	int end;

	/* branch of the previous instruction */
	int slot; /* if in the delay slot */
	int slot_target;
	int slot_link; /* register with the target, or -1 */
	int slot_always;

	struct jit_ring ring_flags;
	struct jit_ring ring_clip;

	/* visits of the instructions looking for the readers of the flags */
	UINT32 visit;
	UINT32 visited[2048];

	/* return addresses of the calls using each link register, -1 if not searched */
	int site_count[16];
	UINT16 site[16][SITE_MAX];
} J;

#define JC (J.C)

/**
 * Convert from the order of the instructions to the one of the host.
 */
static UINT32 lanes(UINT32 mask)
{
	return ((mask & 1) << 3) | ((mask & 2) << 1) | ((mask & 4) >> 1) | ((mask & 8) >> 3);
}

static sljit_sw vector_offset(int n)
{
	return n == ACC ? (sljit_sw)offsetof(struct ps2_vu, s.acc) : (sljit_sw)(offsetof(struct ps2_vu, s.vf) + n * 16);
}

#define SVECTOR(n) SLJIT_MEM1(JVU), vector_offset(n)

static void op2(int op, int dst, int src1, int src2)
{
	sljit_mame_emit_simd_op2(JC, op, dst, src1, src2, 0);
}

static void op2_const(int op, int dst, int src1, int constant)
{
	sljit_mame_emit_simd_op2(JC, op, dst, src1, SCONST(constant));
}

static void move(int dst, int src)
{
	if (dst != src)
		sljit_mame_emit_simd_op1(JC, SLJIT_MAME_SIMD_MOV, dst, src);
}

/**
 * Limit to the values representable in the host.
 */
static void emit_clamp(int reg)
{
#ifdef REG_MAX
	op2(SLJIT_MAME_SIMD_MIN, reg, reg, REG_MAX);
	op2(SLJIT_MAME_SIMD_MINU, reg, reg, REG_MIN);
#else
	op2_const(SLJIT_MAME_SIMD_MIN, reg, reg, CONST_MAX);
	op2_const(SLJIT_MAME_SIMD_MINU, reg, reg, CONST_MIN);
#endif
}

/**
 * Set the registers with the constants.
 */
static void emit_constants(void)
{
#ifdef REG_MAX
	sljit_mame_emit_simd_mem(JC, 0, REG_MAX, SCONST(CONST_MAX));
	sljit_mame_emit_simd_mem(JC, 0, REG_MIN, SCONST(CONST_MIN));
#endif
}

/*
 * Vector registers.
 */

/**
 * Update the memory.
 */
static void vector_store(int n)
{
	struct jit_vector* v = &J.vf[n];

	if (!v->host || !v->dirty)
		return;
	if (v->raw == 15) {
		sljit_mame_emit_simd_mem(JC, 1, v->host, SVECTOR(n));
	} else {
		/* the other components are already in memory */
		sljit_mame_emit_simd_mem(JC, 0, T3, SVECTOR(n));
		sljit_mame_emit_simd_blend(JC, T3, T3, v->host, lanes(v->raw));
		sljit_mame_emit_simd_mem(JC, 1, T3, SVECTOR(n));
	}
	v->dirty = 0;
}

static void vector_store_all(void)
{
	int n;

	for (n = 0; n <= ACC; ++n)
		vector_store(n);
}

static void vector_drop_all(void)
{
	int n;

	for (n = 0; n <= ACC; ++n) {
		J.vf[n].host = 0;
		J.vf[n].dirty = 0;
	}
	for (n = 0; n < HOST_MAX; ++n)
		J.host[n] = -1;
}

/**
 * Get a host register. It can use T3.
 */
static int vector_allocate(int n)
{
	struct jit_vector* v = &J.vf[n];
	int i, best = -1;

	if (v->host)
		return v->host;

	for (i = 0; i < HOST_MAX; ++i) {
		if (J.host[i] < 0) {
			best = i;
			break;
		}
		if (J.lock & (1U << i))
			continue;
		if (best < 0 || J.vf[J.host[i]].stamp < J.vf[J.host[best]].stamp)
			best = i;
	}
	if (J.host[best] >= 0) {
		vector_store(J.host[best]);
		J.vf[J.host[best]].host = 0;
	}
	J.host[best] = n;
	v->host = SLJIT_VR(HOST_FIRST + best);
	v->dirty = 0;
	v->raw = 0;
	v->clean = 0;

	return v->host;
}

static void vector_use(int n)
{
	J.vf[n].stamp = ++J.stamp;
	J.lock |= 1U << (J.vf[n].host - SLJIT_VR(HOST_FIRST));
}

/**
 * Read a register with the original values in the specified components.
 */
static int vector_raw(int n, UINT32 mask)
{
	struct jit_vector* v = &J.vf[n];

	if (!v->host) {
		vector_allocate(n);
		sljit_mame_emit_simd_mem(JC, 0, v->host, SVECTOR(n));
		v->raw = 15;
		v->clean = n == 0 ? 15 : 0;
	} else if (mask & ~v->raw) {
		sljit_mame_emit_simd_mem(JC, 0, T3, SVECTOR(n));
		sljit_mame_emit_simd_blend(JC, v->host, T3, v->host, lanes(v->raw));
		v->clean &= v->raw;
		v->raw = 15;
	}
	vector_use(n);

	return v->host;
}

/**
 * Read a register with values usable for the arithmetic in the specified components.
 */
static int vector_float(int n, UINT32 mask)
{
	struct jit_vector* v = &J.vf[n];

	if (!v->host)
		vector_raw(n, 0);
	if (mask & ~v->clean) {
		vector_store(n);
		emit_clamp(v->host);
		/* the original value stays only in memory */
		v->raw &= v->clean;
		v->clean = 15;
	}
	vector_use(n);

	return v->host;
}

/**
 * Write some components of a register.
 */
static void vector_write(int n, UINT32 mask, int src, UINT32 clean)
{
	struct jit_vector* v = &J.vf[n];

	if (!mask)
		return;

	if (mask == 15) {
		vector_allocate(n);
		move(v->host, src);
		v->raw = 15;
		v->clean = clean;
	} else {
		if (!v->host)
			vector_raw(n, 0);
		sljit_mame_emit_simd_blend(JC, v->host, v->host, src, lanes(mask));
		v->raw |= mask;
		v->clean = (v->clean & ~mask) | (clean & mask);
	}
	v->dirty = 1;
	vector_use(n);
}

/**
 * Call a function of the interpreter. All the vector registers are lost.
 */
static void call_handler(ps2_vu_handler handler, UINT32 op)
{
	vector_store_all();
	vector_drop_all();
	if (J.time)
		sljit_emit_op2(JC, SLJIT_ADD32, SMEM(time), SMEM(time), SLJIT_IMM, J.time);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, JVU, 0);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, (INT32)op);
	sljit_emit_icall(JC, SLJIT_CALL, SLJIT_ARGS2V(P, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(handler));
	emit_constants();
	if (J.time)
		sljit_emit_op2(JC, SLJIT_SUB32, SMEM(time), SMEM(time), SLJIT_IMM, J.time);
}

DEF(jit_kick)
{
	kick(vu);
}

DEF(jit_q_commit)
{
	q_commit(vu);
}

/**
 * Update the result of the divider.
 */
static void emit_q_commit(void)
{
	if (J.program->divider) {
		/* also the flags are changed */
		call_handler(jit_q_commit, 0);
	} else {
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SMEM(q_next));
		sljit_emit_op1(JC, SLJIT_MOV32, SMEM(q), SLJIT_R0, 0);
	}
	J.q_time = 0;
	J.q_clean = 1;
}

static void emit_p_commit(void)
{
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SMEM(p_next));
	sljit_emit_op1(JC, SLJIT_MOV32, SMEM(p), SLJIT_R0, 0);
	J.p_time = 0;
}

/*
 * Flags.
 */

/**
 * Signs of the lanes in the host order.
 */
static void sign_mask(int src, sljit_s32 dst)
{
	sljit_emit_simd_sign(JC, SLJIT_SIMD_STORE | SLJIT_SIMD_REG_128 | SLJIT_SIMD_ELEM_32 | SLJIT_SIMD_FLOAT | SLJIT_32, src, dst, 0);
}

/**
 * Put the value in R0 in a ring of flags.
 */
static void emit_queue(struct jit_ring* ring, sljit_sw value, sljit_sw time, sljit_sw head)
{
	int i;

	sljit_emit_op1(JC, SLJIT_MOV_U32, SLJIT_R1, 0, SLJIT_MEM1(JVU), head);
	sljit_emit_op2(JC, SLJIT_SHL, SLJIT_R2, 0, SLJIT_R1, 0, SLJIT_IMM, 2);
	sljit_emit_op2(JC, SLJIT_ADD, SLJIT_R2, 0, SLJIT_R2, 0, JVU, 0);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R2), value, SLJIT_R0, 0);
	sljit_emit_op2(JC, SLJIT_ADD32, SLJIT_R0, 0, SMEM(time), SLJIT_IMM, J.time);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R2), time, SLJIT_R0, 0);
	sljit_emit_op2(JC, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_op2(JC, SLJIT_AND, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, VU_FLAG_RING - 1);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(JVU), head, SLJIT_R1, 0);

	if (ring->count < VU_FLAG_RING)
		++ring->count;
	for (i = ring->count - 1; i > 0; --i)
		ring->time[i] = ring->time[i - 1];
	ring->time[0] = J.time;
}

/**
 * Get in the specified register a value of a ring. It uses R3.
 *
 * \param position 1 for the last one.
 */
static void emit_ring(sljit_s32 dst, sljit_sw value, sljit_sw head, int position)
{
	sljit_emit_op1(JC, SLJIT_MOV_U32, SLJIT_R3, 0, SLJIT_MEM1(JVU), head);
	sljit_emit_op2(JC, SLJIT_SUB, SLJIT_R3, 0, SLJIT_R3, 0, SLJIT_IMM, position);
	sljit_emit_op2(JC, SLJIT_AND, SLJIT_R3, 0, SLJIT_R3, 0, SLJIT_IMM, VU_FLAG_RING - 1);
	sljit_emit_op2(JC, SLJIT_SHL, SLJIT_R3, 0, SLJIT_R3, 0, SLJIT_IMM, 2);
	sljit_emit_op2(JC, SLJIT_ADD, SLJIT_R3, 0, SLJIT_R3, 0, JVU, 0);
	sljit_emit_op1(JC, SLJIT_MOV32, dst, 0, SLJIT_MEM1(SLJIT_R3), value);
}

#define OFFSET(field) (sljit_sw)offsetof(struct ps2_vu, s.field)
#define RING_FLAGS OFFSET(flags), OFFSET(flags_time), OFFSET(flags_head)
#define RING_CLIP OFFSET(clip), OFFSET(clip_time), OFFSET(clip_head)

/**
 * Position in a ring of the value visible by the current instruction. Return 0 if it
 * depends on what was executed before the block.
 */
static int ring_position(const struct jit_ring* ring)
{
	int i;

	for (i = 0; i < ring->count; ++i) {
		if (J.time - ring->time[i] >= VU_LATENCY)
			return i + 1;
	}
	if (ring->all && ring->count < VU_FLAG_RING)
		return ring->count + 1;

	return 0;
}

static void ring_set(struct jit_ring* ring)
{
	ring->count = 0;
	ring->all = 1;
}

/**
 * Compute the MAC flags of a result. It uses T3.
 *
 * \param flags If they have to include the status flags accumulated.
 */
static void emit_mac(int src, UINT32 mask, int flags)
{
	/* the signs, and the zeros of any sign */
	sign_mask(src, SLJIT_R0);
	sljit_mame_emit_simd_shift(JC, SLJIT_MAME_SIMD_SHL, T3, src, 1);
	op2_const(SLJIT_MAME_SIMD_CMPEQ, T3, T3, CONST_ZERO);
	sign_mask(T3, SLJIT_R1);
	sljit_emit_op2(JC, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 4);
	sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	if (mask != 15)
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, lanes(mask) * 0x11);
	sljit_emit_op1(JC, SLJIT_MOV_U8, SLJIT_R0, 0, SLJIT_R0, 0);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)jit_mac_table);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM2(SLJIT_R1, SLJIT_R0), 2);
	if (flags & NEED_STATUS) {
		emit_ring(SLJIT_R2, OFFSET(flags), OFFSET(flags_head), 1);
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, (STATUS_STICKY | STATUS_I | STATUS_D) << 16);
		sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R2, 0);
	}
	emit_queue(&J.ring_flags, RING_FLAGS);
}

/**
 * Bits of the status flags read by an instruction, or -1 if it sets them.
 */
static int status_read(UINT32 lower)
{
	UINT32 op = lower;

	switch (op >> 25) {
	case 0x15 : return -1;
	case 0x16 : return IMM12;
	case 0x14 :
	case 0x17 : return 0xfff;
	}

	return 0;
}

static void program_use(UINT32 pc)
{
	struct jit_program* program = J.program;
	UINT32 n = pc >> 3;

	if (program->used[n])
		return;
	program->used[n] = ~0ULL;
	program->source[n] = ((const UINT64*)J.vu->micro)[n];
	if (n < program->low)
		program->low = n;
	if (n >= program->high)
		program->high = n + 1;
}

static const struct ps2_vu_pair* get_pair(UINT32 pc)
{
	struct ps2_vu_pair* pair = &J.vu->pair[pc >> 3];

	if (!pair->upper)
		decode_pair(J.vu, pc);
	program_use(pc);

	return pair;
}

/**
 * Check if a branch is always taken, or if the target isn't known.
 */
static int is_branch(const struct ps2_vu_pair* pair, int* always, int* indirect)
{
	UINT32 function = pair->lower_op >> 25;

	if (!pair->lower || function < 0x20 || function > 0x2f)
		return 0;
	*indirect = function == 0x24 || function == 0x25;
	*always = function <= 0x25;

	return 1;
}

static UINT32 branch_target(const struct ps2_vu_pair* pair, UINT32 pc)
{
	return (pc + 8 + ((INT32)(pair->lower_op << 21) >> 21) * 8) & J.vu->micro_mask;
}

/**
 * Search the calls that write a link register.
 */
static void site_search(UINT32 link)
{
	const UINT32* code = (const UINT32*)J.vu->micro;
	UINT32 n;

	J.site_count[link] = 0;
	for (n = 0; n <= J.vu->micro_mask >> 3; ++n) {
		UINT32 op = code[n * 2];
		if (((op >> 25) == 0x21 || (op >> 25) == 0x25) && IT == link && !(code[n * 2 + 1] & VU_BIT_I)) {
			if (J.site_count[link] == SITE_MAX) {
				J.site_count[link] = 0;
				return;
			}
			J.site[link][J.site_count[link]] = (n + 2) & (J.vu->micro_mask >> 3);
			++J.site_count[link];
		}
	}
}

/**
 * Check if the flags generated before the specified address can be read.
 *
 * The MAC flags stay visible until four cycles after the next ones. The accumulated
 * status flags until they are set.
 *
 * \param kind NEED_MAC or NEED_STATUS.
 * \param left Instructions still seeing the MAC flags after the next ones, or -1 before it.
 * \param target Target of a branch in the previous instruction, or -1.
 * \param link Register of an indirect branch in the previous instruction, or -1.
 * \param always If the branch is always taken.
 * \param ending If it's the last instruction.
 */
static int flags_needed(UINT32 pc, int kind, int left, int target, int link, int always, int ending, int* budget)
{
	while (1) {
		const struct ps2_vu_pair* pair;
		int branch_always = 0, indirect = 0, branch;

		if (--*budget < 0)
			return 1;

		if (kind == NEED_STATUS && target < 0 && link < 0 && !ending) {
			/* a loop already checked */
			if (J.visited[pc >> 3] == J.visit)
				return 0;
			J.visited[pc >> 3] = J.visit;
		}

		pair = get_pair(pc);
		if (pair->lower) {
			int status = status_read(pair->lower_op);
			if (kind == NEED_STATUS) {
				if (status < 0)
					return 0;
				if (status & (STATUS_Z | STATUS_S) << 6)
					return 1;
			} else {
				if (status < 0) {
					/* the last ones become immediately visible, replacing the others */
					if (left >= 0)
						return 0;
				} else if (status & (STATUS_Z | STATUS_S)) {
					return 1;
				}
				switch (pair->lower_op >> 25) {
				case 0x18 :
				case 0x1a :
				case 0x1b :
					return 1;
				}
			}
		}
		if (kind == NEED_MAC) {
			if ((pair->upper_info.flags & VU_INFO_MAC) && left < 0)
				left = VU_LATENCY;
			if (left > 0) {
				--left;
				if (left == 0)
					return 0;
			}
		}
		if (ending)
			/* only the main CPU can read them after the end */
			return J.vu->unit == 0 && left < 0;
		ending = (pair->upper_op & VU_BIT_E) != 0;

		branch = is_branch(pair, &branch_always, &indirect);

		if (link >= 0) {
			int i;
			if (branch)
				return 1;
			if (J.site_count[link] < 0)
				site_search(link);
			for (i = 0; i < J.site_count[link]; ++i) {
				if (flags_needed(J.site[link][i] << 3, kind, left, -1, -1, 0, ending, budget))
					return 1;
			}
			/* without any call the address is unknown */
			return J.site_count[link] == 0;
		}
		if (target >= 0) {
			if (branch)
				return 1;
			if (!always && flags_needed((pc + 8) & J.vu->micro_mask, kind, left, -1, -1, 0, ending, budget))
				return 1;
			pc = target;
			target = -1;
			continue;
		}
		if (branch) {
			UINT32 op = pair->lower_op;
			if (indirect)
				link = IS;
			else
				target = branch_target(pair, pc);
			always = branch_always;
		}
		pc = (pc + 8) & J.vu->micro_mask;
	}
}

/*
 * Upper instructions.
 */

enum {
	KIND_NONE, /* call the interpreter */
	KIND_NOP,
	KIND_ADD, KIND_SUB, KIND_MUL, KIND_MADD, KIND_MSUB, KIND_MAX, KIND_MINI,
	KIND_OPMULA, KIND_OPMSUB, KIND_ABS, KIND_ITOF, KIND_FTOI, KIND_CLIP,
	KIND_ADD_ZERO, KIND_SUB_SELF
};

enum {
	SOURCE_VECTOR, SOURCE_BROADCAST, SOURCE_I, SOURCE_Q
};

struct jit_upper {
	ps2_vu_handler handler;
	UINT8 kind;
	UINT8 source;
	UINT8 acc; /* if the result is in the accumulator */
	UINT8 scale;
};

#define UPPER_SET(name, kind, acc) \
	{ op_ ## name, kind, SOURCE_VECTOR, acc, 0 }, \
	{ op_ ## name ## _bc, kind, SOURCE_BROADCAST, acc, 0 }, \
	{ op_ ## name ## _i, kind, SOURCE_I, acc, 0 }, \
	{ op_ ## name ## _q, kind, SOURCE_Q, acc, 0 }

static const struct jit_upper jit_upper_table[] = {
	UPPER_SET(add, KIND_ADD, 0),
	UPPER_SET(sub, KIND_SUB, 0),
	UPPER_SET(mul, KIND_MUL, 0),
	UPPER_SET(madd, KIND_MADD, 0),
	UPPER_SET(msub, KIND_MSUB, 0),
	UPPER_SET(adda, KIND_ADD, 1),
	UPPER_SET(suba, KIND_SUB, 1),
	UPPER_SET(mula, KIND_MUL, 1),
	UPPER_SET(madda, KIND_MADD, 1),
	UPPER_SET(msuba, KIND_MSUB, 1),
	UPPER_SET(max, KIND_MAX, 0),
	UPPER_SET(mini, KIND_MINI, 0),
	{ op_nop, KIND_NOP, 0, 0, 0 },
	{ op_add_zero, KIND_ADD_ZERO, 0, 0, 0 },
	{ op_sub_self, KIND_SUB_SELF, 0, 0, 0 },
	{ op_opmula, KIND_OPMULA, 0, 1, 0 },
	{ op_opmsub, KIND_OPMSUB, 0, 0, 0 },
	{ op_abs, KIND_ABS, 0, 0, 0 },
	{ op_clip, KIND_CLIP, 0, 0, 0 },
	{ op_itof0, KIND_ITOF, 0, 0, 0 },
	{ op_itof4, KIND_ITOF, 0, 0, 1 },
	{ op_itof12, KIND_ITOF, 0, 0, 2 },
	{ op_itof15, KIND_ITOF, 0, 0, 3 },
	{ op_ftoi0, KIND_FTOI, 0, 0, 0 },
	{ op_ftoi4, KIND_FTOI, 0, 0, 1 },
	{ op_ftoi12, KIND_FTOI, 0, 0, 2 },
	{ op_ftoi15, KIND_FTOI, 0, 0, 3 }
};

static const struct jit_upper* find_upper(ps2_vu_handler handler)
{
	UINT32 i;

	for (i = 0; i < sizeof(jit_upper_table) / sizeof(jit_upper_table[0]); ++i) {
		if (jit_upper_table[i].handler == handler)
			return &jit_upper_table[i];
	}

	return 0;
}

/**
 * Replicate a value of the state in all the components.
 */
static void emit_splat(int dst, sljit_sw offset)
{
	sljit_emit_simd_replicate(JC, SLJIT_SIMD_REG_128 | SLJIT_SIMD_ELEM_32 | SLJIT_SIMD_FLOAT, dst, SLJIT_MEM1(JVU), offset);
}

/**
 * Get the second operand, eventually in T1.
 *
 * \param clean If the value has to be usable for the arithmetic. If 0, it's cleared if the
 * value is not usable.
 */
static int second_operand(const struct jit_upper* u, UINT32 op, int* clean)
{
	int src;

	switch (u->source) {
	case SOURCE_VECTOR :
		if (*clean)
			return vector_float(FT, DEST);
		src = vector_raw(FT, DEST);
		*clean = (DEST & ~J.vf[FT].clean) == 0;
		return src;
	case SOURCE_BROADCAST :
		if (*clean) {
			src = vector_float(FT, 8 >> BC);
		} else {
			src = vector_raw(FT, 8 >> BC);
			*clean = ((8 >> BC) & ~J.vf[FT].clean) == 0;
		}
		/* the multiplications select directly the component */
		if (u->kind == KIND_MUL || u->kind == KIND_MADD || u->kind == KIND_MSUB)
			return src;
		sljit_mame_emit_simd_shuffle(JC, T1, src, BC * 0x55);
		return T1;
	case SOURCE_I :
		emit_splat(T1, offsetof(struct ps2_vu, s.i));
		if (*clean)
			emit_clamp(T1);
		return T1;
	default :
		emit_splat(T1, offsetof(struct ps2_vu, s.q));
		if (*clean && !J.q_clean)
			emit_clamp(T1);
		else
			*clean = J.q_clean;
		return T1;
	}
}

/**
 * Multiply for the second operand.
 */
static void emit_multiply(const struct jit_upper* u, UINT32 op, int dst, int src1, int src2)
{
	if (u->source == SOURCE_BROADCAST)
		sljit_mame_emit_simd_fmul_lane(JC, dst, src1, src2, BC, T1);
	else
		op2(SLJIT_MAME_SIMD_FMUL, dst, src1, src2);
}

/**
 * Integer with the same order of the value. It uses T3.
 */
static void emit_order(int dst, int src)
{
	sljit_mame_emit_simd_shift(JC, SLJIT_MAME_SIMD_SAR, T3, src, 31);
	op2_const(SLJIT_MAME_SIMD_AND, dst, src, CONST_ABS);
	op2(SLJIT_MAME_SIMD_XOR, dst, dst, T3);
	op2(SLJIT_MAME_SIMD_SUB, dst, dst, T3);
}

static void emit_clip(UINT32 op)
{
	int s = vector_raw(FS, 14);
	int t = vector_raw(FT, 1);

	/* the absolute value bigger than the limit */
	sljit_mame_emit_simd_shuffle(JC, T1, t, 0xff);
	op2_const(SLJIT_MAME_SIMD_AND, T1, T1, CONST_ABS);
	op2_const(SLJIT_MAME_SIMD_AND, T0, s, CONST_ABS);
	op2(SLJIT_MAME_SIMD_CMPGT, T0, T0, T1);
	sign_mask(T0, SLJIT_R0);
	sign_mask(s, SLJIT_R1);
	sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 7);
	sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 7);
	sljit_emit_op2(JC, SLJIT_SHL32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 3);
	sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op1(JC, SLJIT_MOV_U32, SLJIT_R0, 0, SLJIT_R0, 0);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)jit_clip_table);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM2(SLJIT_R1, SLJIT_R0), 2);
	emit_ring(SLJIT_R2, OFFSET(clip), OFFSET(clip_head), 1);
	sljit_emit_op2(JC, SLJIT_SHL32, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, 6);
	sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R2, 0);
	sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 0xffffff);
	emit_queue(&J.ring_clip, RING_CLIP);
}

/**
 * Execute the upper instruction.
 *
 * \param mac Flags needed.
 * \param pending If the result has to be left in T2, and not written.
 * \return Components pending in T2 with a usable value in the low bits, and all the ones
 * pending in the bits 4-7.
 */
static UINT32 emit_upper(const struct jit_upper* u, UINT32 op, int mac, int pending)
{
	UINT32 mask = DEST;
	int target = u->acc ? ACC : FD;
	int clean = 1;
	int result = T0;
	int s, t, a;

	switch (u->kind) {
	case KIND_NOP :
		return 0;
	case KIND_CLIP :
		emit_clip(op);
		return 0;
	case KIND_ABS :
		s = vector_raw(FS, mask);
		op2_const(SLJIT_MAME_SIMD_AND, T0, s, CONST_ABS);
		target = FT;
		clean = J.vf[FS].clean;
		goto plain;
	case KIND_ITOF :
		s = vector_raw(FS, mask);
		sljit_mame_emit_simd_op1(JC, SLJIT_MAME_SIMD_FROM_S32, T0, s);
		if (u->scale)
			op2_const(SLJIT_MAME_SIMD_FMUL, T0, T0, CONST_ITOF4 + u->scale - 1);
		target = FT;
		clean = 15;
		goto plain;
	case KIND_FTOI :
		s = vector_float(FS, mask);
		if (u->scale) {
			op2_const(SLJIT_MAME_SIMD_FMUL, T1, s, CONST_FTOI4 + u->scale - 1);
			s = T1;
		}
		sljit_mame_emit_simd_op1(JC, SLJIT_MAME_SIMD_TO_S32, T0, s);
		/* a positive value becoming negative is an overflow */
		op2(SLJIT_MAME_SIMD_ANDN, T3, s, T0);
		sljit_mame_emit_simd_shift(JC, SLJIT_MAME_SIMD_SAR, T3, T3, 31);
		op2(SLJIT_MAME_SIMD_XOR, T0, T0, T3);
		target = FT;
		clean = 0;
		goto plain;
	case KIND_MAX :
	case KIND_MINI :
		s = vector_raw(FS, mask);
		clean = 0;
		t = second_operand(u, op, &clean);
		if (clean && !(mask & ~J.vf[FS].clean)) {
			op2(u->kind == KIND_MAX ? SLJIT_MAME_SIMD_FMAX : SLJIT_MAME_SIMD_FMIN, T0, s, t);
			clean = 15;
		} else {
			/* compare the integers, because they can be values not representable */
			emit_order(T0, s);
			emit_order(T2, t);
			if (u->kind == KIND_MAX)
				op2(SLJIT_MAME_SIMD_CMPGT, T0, T0, T2);
			else
				op2(SLJIT_MAME_SIMD_CMPGT, T0, T2, T0);
			op2(SLJIT_MAME_SIMD_AND, T2, T0, s);
			op2(SLJIT_MAME_SIMD_ANDN, T0, T0, t);
			op2(SLJIT_MAME_SIMD_OR, T0, T0, T2);
			clean = 0;
		}
plain:
		if (!target)
			return 0;
		if (pending) {
			move(T2, T0);
			return (mask << 4) | (clean & mask);
		}
		vector_write(target, mask, T0, clean);
		return 0;
	case KIND_ADD_ZERO :
		/* move the original value, that could be not a float */
		result = vector_raw(FS, mask);
		clean = J.vf[FS].clean;
		break;
	case KIND_SUB_SELF :
		op2(SLJIT_MAME_SIMD_XOR, T0, T0, T0);
		clean = 15;
		break;
	case KIND_OPMULA :
	case KIND_OPMSUB :
		mask = 14;
		s = vector_float(FS, mask);
		t = vector_float(FT, mask);
		sljit_mame_emit_simd_shuffle(JC, T0, s, 0xc9); /* y z x w */
		sljit_mame_emit_simd_shuffle(JC, T1, t, 0xd2); /* z x y w */
		op2(SLJIT_MAME_SIMD_FMUL, T0, T0, T1);
		if (u->kind == KIND_OPMSUB) {
			a = vector_float(ACC, mask);
			op2(SLJIT_MAME_SIMD_FSUB, T0, a, T0);
		}
		clean = 15;
		break;
	default :
		s = vector_float(FS, mask);
		t = second_operand(u, op, &clean);
		if (u->kind == KIND_MADD || u->kind == KIND_MSUB) {
			a = vector_float(ACC, mask);
			emit_multiply(u, op, T0, s, t);
			s = a;
			t = T0;
		}
		/* write directly the register if nothing else is needed */
		if (mask == 15 && target && !pending) {
			result = vector_allocate(target);
			J.vf[target].dirty = 1;
			J.vf[target].raw = 15;
			J.vf[target].clean = 15;
			vector_use(target);
		}
		switch (u->kind) {
		case KIND_ADD :
		case KIND_MADD :
			op2(SLJIT_MAME_SIMD_FADD, result, s, t);
			break;
		case KIND_SUB :
		case KIND_MSUB :
			op2(SLJIT_MAME_SIMD_FSUB, result, s, t);
			break;
		default :
			emit_multiply(u, op, result, s, t);
			break;
		}
		clean = 15;
		if (result != T0) {
			if (mac)
				emit_mac(result, mask, mac);
			return 0;
		}
		break;
	}

	if (mac)
		emit_mac(result, mask, mac);
	if (!target)
		return 0;
	if (pending) {
		move(T2, result);
		return (mask << 4) | (clean & mask);
	}
	vector_write(target, mask, result, clean);

	return 0;
}

/*
 * Lower instructions.
 */

/**
 * Write the integer register with R0.
 */
static void write_integer(int n, int extend)
{
	if (!n)
		return;
	if (extend)
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 0xffff);
	sljit_emit_op1(JC, SLJIT_MOV32, SVI(n), SLJIT_R0, 0);
}

static void read_integer(sljit_s32 dst, int n)
{
	if (n)
		sljit_emit_op1(JC, SLJIT_MOV32, dst, 0, SVI(n));
	else
		sljit_emit_op1(JC, SLJIT_MOV32, dst, 0, SLJIT_IMM, 0);
}

/**
 * Host address of the memory in R1.
 */
static void emit_address(int n, INT32 offset)
{
	if (!n) {
		sljit_emit_op2(JC, SLJIT_ADD, SLJIT_R1, 0, JMEMORY, 0, SLJIT_IMM, (offset & J.vu->memory_mask) * 16);
		return;
	}
	sljit_emit_op1(JC, SLJIT_MOV_U32, SLJIT_R1, 0, SVI(n));
	if (offset)
		sljit_emit_op2(JC, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, offset);
	sljit_emit_op2(JC, SLJIT_AND, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, J.vu->memory_mask);
	sljit_emit_op2(JC, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 4);
	sljit_emit_op2(JC, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, JMEMORY, 0);
}

/**
 * Load a quadword from the address in R1.
 */
static void emit_load(UINT32 op, int skip)
{
	UINT32 mask = DEST;

	if (!FT || skip || !mask)
		return;
	if (mask == 15) {
		int host = vector_allocate(FT);
		sljit_mame_emit_simd_mem(JC, 0, host, SLJIT_MEM1(SLJIT_R1), 0);
		J.vf[FT].raw = 15;
		J.vf[FT].clean = 0;
		J.vf[FT].dirty = 1;
		vector_use(FT);
	} else {
		sljit_mame_emit_simd_mem(JC, 0, T0, SLJIT_MEM1(SLJIT_R1), 0);
		vector_write(FT, mask, T0, 0);
	}
}

static void emit_store(UINT32 op)
{
	UINT32 mask = DEST;
	int s;

	if (!mask)
		return;
	s = vector_raw(FS, mask);
	if (mask == 15) {
		sljit_mame_emit_simd_mem(JC, 1, s, SLJIT_MEM1(SLJIT_R1), 0);
	} else {
		sljit_mame_emit_simd_mem(JC, 0, T0, SLJIT_MEM1(SLJIT_R1), 0);
		sljit_mame_emit_simd_blend(JC, T0, T0, s, lanes(mask));
		sljit_mame_emit_simd_mem(JC, 1, T0, SLJIT_MEM1(SLJIT_R1), 0);
	}
}

static void emit_load_integer(UINT32 op)
{
	int n;

	for (n = 3; n > 0; --n) {
		if (HAS(DEST, n))
			break;
	}
	if (!IT || !DEST)
		return;
	sljit_emit_op1(JC, SLJIT_MOV_U16, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R1), n * 4);
	write_integer(IT, 0);
}

static void emit_store_integer(UINT32 op)
{
	int n;

	read_integer(SLJIT_R0, IT);
	for (n = 0; n < 4; ++n) {
		if (HAS(DEST, n))
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R1), n * 4, SLJIT_R0, 0);
	}
}

/**
 * Division, with the result in the pending value of the divider.
 */
static void emit_divide(ps2_vu_handler handler, UINT32 op)
{
	int t = vector_float(FT, 8 >> FTF);

	sljit_mame_emit_simd_shuffle(JC, T1, t, FTF * 0x55);
	if (handler == op_sqrt) {
		op2_const(SLJIT_MAME_SIMD_AND, T1, T1, CONST_ABS);
		sljit_mame_emit_simd_op1(JC, SLJIT_MAME_SIMD_FSQRT, T0, T1);
	} else {
		int s = vector_float(FS, 8 >> FSF);
		sljit_mame_emit_simd_shuffle(JC, T0, s, FSF * 0x55);
		/* with a zero the result is the biggest value with the resulting sign */
		op2(SLJIT_MAME_SIMD_XOR, T3, T0, T1);
		op2_const(SLJIT_MAME_SIMD_AND, T3, T3, CONST_SIGN);
		op2_const(SLJIT_MAME_SIMD_OR, T3, T3, CONST_MAX);
		if (handler == op_rsqrt) {
			op2_const(SLJIT_MAME_SIMD_AND, T1, T1, CONST_ABS);
			sljit_mame_emit_simd_op1(JC, SLJIT_MAME_SIMD_FSQRT, T1, T1);
		}
		op2(SLJIT_MAME_SIMD_FDIV, T0, T0, T1);
		op2_const(SLJIT_MAME_SIMD_FCMPEQ, T1, T1, CONST_ZERO);
		op2(SLJIT_MAME_SIMD_AND, T3, T3, T1);
		op2(SLJIT_MAME_SIMD_ANDN, T0, T1, T0);
		op2(SLJIT_MAME_SIMD_OR, T0, T0, T3);
	}
	sljit_emit_fop1(JC, SLJIT_MOV_F32, SMEM(q_next), T0, 0);
}

/**
 * Replicate R0 in a vector register.
 */
static void emit_broadcast(UINT32 op, int skip)
{
	if (!FT || skip || !DEST)
		return;
	sljit_emit_simd_replicate(JC, SLJIT_SIMD_REG_128 | SLJIT_SIMD_ELEM_32, T0, SLJIT_R0, 0);
	vector_write(FT, DEST, T0, 0);
}

/**
 * Value of an integer register for a conditional branch.
 */
static void read_branch(sljit_s32 dst, int n)
{
	if (n && J.delay_time == J.time && J.delay_register == n)
		sljit_emit_op1(JC, SLJIT_MOV32, dst, 0, SMEM(vi_delay_value));
	else
		read_integer(dst, n);
}

/**
 * Evaluate a branch, with the condition or the target in JTEMP.
 */
static void emit_branch(UINT32 op, UINT32 pc)
{
	UINT32 function = op >> 25;
	sljit_s32 condition;

	switch (function) {
	case 0x20 : /* B */
		return;
	case 0x21 : /* BAL */
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, (((pc + 8) & J.vu->micro_mask) + 8) >> 3);
		write_integer(IT, 0);
		return;
	case 0x24 : /* JR */
	case 0x25 : /* JALR */
		read_integer(JTEMP, IS);
		sljit_emit_op2(JC, SLJIT_SHL32, JTEMP, 0, JTEMP, 0, SLJIT_IMM, 3);
		sljit_emit_op2(JC, SLJIT_AND32, JTEMP, 0, JTEMP, 0, SLJIT_IMM, J.vu->micro_mask & ~7);
		if (function == 0x25) {
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, (((pc + 8) & J.vu->micro_mask) + 8) >> 3);
			write_integer(IT, 0);
		}
		return;
	case 0x28 : /* IBEQ */
	case 0x29 : /* IBNE */
		read_branch(SLJIT_R0, IS);
		read_branch(SLJIT_R1, IT);
		condition = function == 0x28 ? SLJIT_EQUAL : SLJIT_NOT_EQUAL;
		sljit_emit_op2u(JC, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_R1, 0);
		break;
	default :
	{
		static const sljit_s32 table[4] = { SLJIT_SIG_LESS, SLJIT_SIG_GREATER, SLJIT_SIG_LESS_EQUAL, SLJIT_SIG_GREATER_EQUAL };
		read_branch(SLJIT_R0, IS);
		sljit_emit_op1(JC, SLJIT_MOV32_S16, SLJIT_R0, 0, SLJIT_R0, 0);
		condition = table[function & 3];
		sljit_emit_op2u(JC, SLJIT_SUB32 | SLJIT_SET(condition & ~1), SLJIT_R0, 0, SLJIT_IMM, 0);
		break;
	}
	}
	sljit_emit_op_flags(JC, SLJIT_MOV32, JTEMP, 0, condition);
}

/**
 * Get in R0 the flags visible by the current instruction. Return 0 if they aren't known.
 */
static int emit_flags(void)
{
	int position = ring_position(&J.ring_flags);

	if (position)
		emit_ring(SLJIT_R0, OFFSET(flags), OFFSET(flags_head), position);

	return position;
}

/**
 * Translate an instruction using the flags. Return 0 if it isn't supported.
 */
static int emit_flags_op(ps2_vu_handler h, UINT32 op)
{
	int i;

	if (h == op_fcset) {
		ring_set(&J.ring_clip);
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, IMM24);
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, -VU_LATENCY);
		for (i = 0; i < VU_FLAG_RING; ++i) {
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(JVU), OFFSET(clip) + i * 4, SLJIT_R0, 0);
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(JVU), OFFSET(clip_time) + i * 4, SLJIT_R1, 0);
		}
		return 1;
	}
	if (h == op_fsset) {
		/* only the sticky ones are writable */
		ring_set(&J.ring_flags);
		emit_ring(SLJIT_R0, OFFSET(flags), OFFSET(flags_head), 1);
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, ~(STATUS_STICKY << 16));
		if (IMM12 & STATUS_STICKY)
			sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, (IMM12 & STATUS_STICKY) << 16);
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, -VU_LATENCY);
		for (i = 0; i < VU_FLAG_RING; ++i) {
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(JVU), OFFSET(flags) + i * 4, SLJIT_R0, 0);
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(JVU), OFFSET(flags_time) + i * 4, SLJIT_R1, 0);
		}
		return 1;
	}

	if (h == op_fcand || h == op_fceq || h == op_fcor || h == op_fcget) {
		int position = ring_position(&J.ring_clip);
		if (!position)
			return 0;
		emit_ring(SLJIT_R0, OFFSET(clip), OFFSET(clip_head), position);
		if (h == op_fcget) {
			sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 0xfff);
			write_integer(IT, 0);
			return 1;
		}
		if (h == op_fcand) {
			sljit_emit_op2u(JC, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, IMM24);
			sljit_emit_op_flags(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_NOT_ZERO);
		} else {
			if (h == op_fcor)
				sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, IMM24);
			sljit_emit_op2u(JC, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, h == op_fcor ? 0xffffff : IMM24);
			sljit_emit_op_flags(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_EQUAL);
		}
		write_integer(1, 0);
		return 1;
	}

	if (h == op_fseq || h == op_fsand || h == op_fsor) {
		if (!emit_flags())
			return 0;
		sljit_emit_op2(JC, SLJIT_LSHR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 16);
		if (h == op_fsand) {
			sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, IMM12);
		} else if (h == op_fsor) {
			sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, IMM12);
		} else {
			sljit_emit_op2u(JC, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, IMM12);
			sljit_emit_op_flags(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_EQUAL);
		}
		write_integer(IT, 0);
		return 1;
	}
	if (h == op_fmeq || h == op_fmand || h == op_fmor) {
		if (!emit_flags())
			return 0;
		read_integer(SLJIT_R1, IS);
		if (h == op_fmand) {
			sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		} else if (h == op_fmor) {
			sljit_emit_op2(JC, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		} else {
			sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 0xffff);
			sljit_emit_op2u(JC, SLJIT_SUB32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_R1, 0);
			sljit_emit_op_flags(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_EQUAL);
		}
		write_integer(IT, h == op_fmor);
		return 1;
	}

	return 0;
}

/**
 * Check for the instructions translated.
 */
static int lower_supported(ps2_vu_handler h)
{
	if (h == op_lq || h == op_lqi || h == op_lqd || h == op_sq || h == op_sqi || h == op_sqd
		|| h == op_ilw || h == op_ilwr || h == op_isw || h == op_iswr)
		return J.vu->unit == 1; /* the VU0 can access the registers of the VU1 */

	if (h == op_div || h == op_sqrt || h == op_rsqrt)
		return !J.program->divider; /* the flags are not generated */

	return h == op_iaddiu || h == op_isubiu || h == op_iadd || h == op_isub || h == op_iaddi || h == op_iand || h == op_ior
		|| h == op_move || h == op_mr32 || h == op_mfir || h == op_mtir || h == op_mfp || h == op_xtop || h == op_xitop
		|| h == op_xgkick;
}

/**
 * Execute the lower instruction.
 *
 * \param skip If the vector result is replaced by the one of the upper instruction.
 */
static void emit_lower(ps2_vu_handler h, UINT32 op, int skip)
{
	int s;

	if (h == op_lq) {
		emit_address(IS, IMM11);
		emit_load(op, skip);
	} else if (h == op_lqi) {
		emit_address(IS, 0);
		emit_load(op, skip);
		sljit_emit_op2(JC, SLJIT_ADD32, SLJIT_R0, 0, SVI(IS), SLJIT_IMM, 1);
		write_integer(IS, 1);
	} else if (h == op_lqd) {
		sljit_emit_op2(JC, SLJIT_SUB32, SLJIT_R0, 0, SVI(IS), SLJIT_IMM, 1);
		write_integer(IS, 1);
		emit_address(IS, 0);
		emit_load(op, skip);
	} else if (h == op_sq) {
		emit_address(IT, IMM11);
		emit_store(op);
	} else if (h == op_sqi) {
		emit_address(IT, 0);
		emit_store(op);
		sljit_emit_op2(JC, SLJIT_ADD32, SLJIT_R0, 0, SVI(IT), SLJIT_IMM, 1);
		write_integer(IT, 1);
	} else if (h == op_sqd) {
		sljit_emit_op2(JC, SLJIT_SUB32, SLJIT_R0, 0, SVI(IT), SLJIT_IMM, 1);
		write_integer(IT, 1);
		emit_address(IT, 0);
		emit_store(op);
	} else if (h == op_ilw || h == op_ilwr) {
		emit_address(IS, h == op_ilw ? IMM11 : 0);
		emit_load_integer(op);
	} else if (h == op_isw || h == op_iswr) {
		emit_address(IS, h == op_isw ? IMM11 : 0);
		emit_store_integer(op);
	} else if (h == op_iaddiu || h == op_isubiu || h == op_iaddi) {
		INT32 value = h == op_iaddiu ? (INT32)IMM15 : h == op_isubiu ? -(INT32)IMM15 : ((INT32)(op << 21) >> 27);
		if (IS)
			sljit_emit_op2(JC, SLJIT_ADD32, SLJIT_R0, 0, SVI(IS), SLJIT_IMM, value);
		else
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, value & 0xffff);
		write_integer(IT, IS != 0);
	} else if (h == op_iadd || h == op_isub || h == op_iand || h == op_ior) {
		sljit_s32 kind = h == op_iadd ? SLJIT_ADD32 : h == op_isub ? SLJIT_SUB32 : h == op_iand ? SLJIT_AND32 : SLJIT_OR32;
		read_integer(SLJIT_R0, IS);
		read_integer(SLJIT_R1, IT);
		sljit_emit_op2(JC, kind, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		write_integer(ID, h == op_iadd || h == op_isub);
	} else if (h == op_move) {
		if (!FT || skip)
			return;
		s = vector_raw(FS, DEST);
		vector_write(FT, DEST, s, J.vf[FS].clean);
	} else if (h == op_mr32) {
		UINT32 clean;
		if (!FT || skip)
			return;
		s = vector_raw(FS, 15);
		clean = J.vf[FS].clean;
		sljit_mame_emit_simd_shuffle(JC, T0, s, 0x39);
		vector_write(FT, DEST, T0, ((clean << 1) & 15) | (clean >> 3));
	} else if (h == op_mfir) {
		read_integer(SLJIT_R0, IS);
		sljit_emit_op1(JC, SLJIT_MOV32_S16, SLJIT_R0, 0, SLJIT_R0, 0);
		emit_broadcast(op, skip);
	} else if (h == op_mfp) {
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SMEM(p));
		emit_broadcast(op, skip);
	} else if (h == op_mtir) {
		s = vector_raw(FS, 8 >> FSF);
		sljit_emit_simd_lane_mov(JC, SLJIT_SIMD_STORE | SLJIT_SIMD_REG_128 | SLJIT_SIMD_ELEM_32 | SLJIT_32, s, FSF, SLJIT_R0, 0);
		write_integer(IT, 1);
	} else if (h == op_xtop || h == op_xitop) {
		if (h == op_xtop)
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SMEM(top));
		else
			sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SMEM(itop));
		write_integer(IT, 1);
	} else if (h == op_xgkick) {
		read_integer(SLJIT_R0, IS);
		sljit_emit_op2(JC, SLJIT_ADD32, SMEM(kick), SLJIT_R0, 0, SLJIT_IMM, 1);
	} else {
		emit_divide(h, op);
	}
}

/*
 * Pipelines.
 */

static int max_time(int a, int b)
{
	return a > b ? a : b;
}

static int wait_registers(const struct ps2_vu_info* info, int time)
{
	int i, n;

	for (i = 0; i < 2; ++i) {
		if (info->read_vf[i]) {
			for (n = 0; n < 4; ++n) {
				if (HAS(info->read_mask[i], n))
					time = max_time(time, J.vf_ready[info->read_vf[i]][n]);
			}
		}
		time = max_time(time, J.vi_ready[info->read_vi[i]]);
	}

	return time;
}

static void write_registers(const struct ps2_vu_info* info)
{
	int n;

	if (info->write_vf) {
		for (n = 0; n < 4; ++n) {
			if (HAS(info->write_mask, n))
				J.vf_ready[info->write_vf][n] = J.time + VU_LATENCY;
		}
	}
}

static void state_load(const struct jit_state* state)
{
	int i, n;

	for (i = 0; i < 32; ++i) {
		for (n = 0; n < 4; ++n)
			J.vf_ready[i][n] = (state->vf[i] >> (n * 2)) & 3;
	}
	for (i = 0; i < 16; ++i)
		J.vi_ready[i] = state->vi[i];
	J.time = 0;
	J.q_time = state->q;
	J.p_time = state->p;
	J.q_clean = 0;
	J.delay_register = state->delay;
	J.delay_time = state->delay ? 0 : -1;
	J.kick = state->kick;
	J.end = state->end;
}

/**
 * Pipelines after the current instruction.
 */
static void state_save(struct jit_state* state)
{
	int i, n;

	memset(state, 0, sizeof(*state));
	for (i = 0; i < 32; ++i) {
		for (n = 0; n < 4; ++n)
			state->vf[i] |= max_time(J.vf_ready[i][n] - J.time, 0) << (n * 2);
	}
	for (i = 0; i < 16; ++i)
		state->vi[i] = max_time(J.vi_ready[i] - J.time, 0);
	/* the results already available were updated by emit_flush() */
	if (J.q_time)
		state->q = J.q_time - J.time;
	if (J.p_time)
		state->p = J.p_time - J.time;
	if (J.delay_time == J.time)
		state->delay = J.delay_register;
	state->kick = J.kick;
	state->end = J.end;
}

/**
 * Get the pipelines from the state of the interpreter.
 */
static void state_import(struct ps2_vu* vu, struct jit_state* state)
{
	UINT32 now = vu->s.time;
	int i, n;

	memset(state, 0, sizeof(*state));
	for (i = 0; i < 32; ++i) {
		for (n = 0; n < 4; ++n) {
			if (vu->s.vf_ready[i][n] > now)
				state->vf[i] |= (vu->s.vf_ready[i][n] - now) << (n * 2);
		}
	}
	for (i = 0; i < 16; ++i) {
		if (vu->s.vi_ready[i] > now)
			state->vi[i] = vu->s.vi_ready[i] - now;
	}
	/* a pending result can't be already available */
	if (vu->s.q_time && vu->s.q_time <= now)
		q_commit(vu);
	if (vu->s.p_time && vu->s.p_time <= now)
		p_commit(vu);
	if (vu->s.q_time)
		state->q = vu->s.q_time - now;
	if (vu->s.p_time)
		state->p = vu->s.p_time - now;
	if (vu->s.vi_delay_time == now)
		state->delay = vu->s.vi_delay_register;
	state->kick = vu->s.kick != 0;
	state->end = vu->s.end;
}

/**
 * Set the state of the interpreter.
 */
static void state_export(struct ps2_vu* vu, const struct jit_state* state)
{
	UINT32 now = vu->s.time;
	int i, n;

	for (i = 0; i < 32; ++i) {
		for (n = 0; n < 4; ++n)
			vu->s.vf_ready[i][n] = now + ((state->vf[i] >> (n * 2)) & 3);
	}
	for (i = 0; i < 16; ++i)
		vu->s.vi_ready[i] = now + state->vi[i];
	vu->s.q_time = state->q ? now + state->q : 0;
	vu->s.p_time = state->p ? now + state->p : 0;
	vu->s.vi_delay_time = state->delay ? now : now - 1;
	vu->s.vi_delay_register = state->delay;
	vu->s.end = state->end;
	vu->s.branch = 0;
}

/*
 * Blocks.
 */

/**
 * Update the time and the registers at the end of the block.
 */
static void emit_flush(void)
{
	/*
	 * A result available for the first instruction of the next block has to be updated
	 * now, because a zero time in the state means that nothing is pending.
	 */
	if (J.q_time && J.q_time <= J.time)
		emit_q_commit();
	if (J.p_time && J.p_time <= J.time)
		emit_p_commit();
	vector_store_all();
	if (J.time)
		sljit_emit_op2(JC, SLJIT_ADD32, SMEM(time), SMEM(time), SLJIT_IMM, J.time);
}

/**
 * End of the block, going to another address.
 */
static void emit_link(UINT32 pc, int kind)
{
	struct jit_link* link = calloc(1, sizeof(struct jit_link));

	link->pc = pc;
	link->kind = kind;
	link->entry = (void*)jit_exit_return;
	link->next = J.block->link;
	J.block->link = link;
	state_save(&link->state);

	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)link);
	if (kind == LINK_DIRECT) {
		sljit_emit_op2(JC, SLJIT_SUB | SLJIT_SET_SIG_LESS, JBUDGET, 0, JBUDGET, 0, SLJIT_IMM, J.time + 1);
		sljit_set_target(sljit_emit_jump(JC, SLJIT_SIG_LESS), jit_exit_return);
		sljit_emit_ijump(JC, SLJIT_JUMP, SLJIT_MEM1(SLJIT_R0), offsetof(struct jit_link, entry));
	} else {
		sljit_set_target(sljit_emit_jump(JC, SLJIT_JUMP), jit_exit_return);
	}
}

/**
 * Check if the previous value of an integer register has to be kept for a branch.
 */
static int delay_needed(UINT32 pc, int n)
{
	int i;

	for (i = 0; i < 4; ++i) {
		const struct ps2_vu_pair* pair = get_pair(pc);
		if (pair->lower_info.flags & VU_INFO_BRANCH)
			return pair->lower_info.read_vi[0] == n || pair->lower_info.read_vi[1] == n;
		if (!(pair->lower_info.flags & VU_INFO_DELAY) || pair->lower_info.write_vi != n)
			return 0;
		pc = (pc + 8) & J.vu->micro_mask;
	}

	return 1;
}

/**
 * Get which flags generated by an instruction can be read.
 */
static int pair_needed(const struct ps2_vu_pair* pair, UINT32 pc, int kind)
{
	UINT32 next = (pc + 8) & J.vu->micro_mask;
	int ending = (pair->upper_op & VU_BIT_E) != 0;
	int budget = 1024;
	int always = 0, indirect = 0;

	++J.visit;
	if (J.end)
		return J.vu->unit == 0;
	if (J.slot) {
		if (J.slot_link >= 0) {
			int i;
			if (J.site_count[J.slot_link] < 0)
				site_search(J.slot_link);
			for (i = 0; i < J.site_count[J.slot_link]; ++i) {
				if (flags_needed(J.site[J.slot_link][i] << 3, kind, -1, -1, -1, 0, ending, &budget))
					return 1;
			}
			return J.site_count[J.slot_link] == 0;
		}
		if (flags_needed(J.slot_target, kind, -1, -1, -1, 0, ending, &budget))
			return 1;
		return !J.slot_always && flags_needed(next, kind, -1, -1, -1, 0, ending, &budget);
	}
	if (is_branch(pair, &always, &indirect)) {
		UINT32 op = pair->lower_op;
		if (indirect)
			return flags_needed(next, kind, -1, -1, IS, 1, ending, &budget);
		return flags_needed(next, kind, -1, branch_target(pair, pc), -1, always, ending, &budget);
	}

	return flags_needed(next, kind, -1, -1, -1, 0, ending, &budget);
}

/**
 * Latency of the elementary function unit.
 */
static int function_latency(ps2_vu_handler h)
{
	if (h == op_esadd)
		return 11;
	if (h == op_esum || h == op_ercpr || h == op_esqrt)
		return 12;
	if (h == op_ersadd || h == op_eleng || h == op_ersqrt)
		return 18;
	if (h == op_erleng)
		return 24;
	if (h == op_esin)
		return 29;
	if (h == op_eexp)
		return 44;

	return 54;
}

/**
 * Translate a couple of instructions.
 */
static void emit_pair(const struct ps2_vu_pair* pair, UINT32 pc)
{
	const struct ps2_vu_info* upper_info = &pair->upper_info;
	const struct ps2_vu_info* lower_info = &pair->lower_info;
	const struct jit_upper* upper = find_upper(pair->upper);
	int pending_kick = J.kick;
	int time, mac;
	UINT32 result = 0;

	J.lock = 0;

	/* wait for the registers */
	time = wait_registers(upper_info, J.time);
	time = wait_registers(lower_info, time);
	if (J.q_time) {
		if (lower_info->flags & VU_INFO_Q)
			time = max_time(time, J.q_time);
		if (time >= J.q_time)
			emit_q_commit();
	}
	if (J.p_time) {
		if (lower_info->flags & VU_INFO_P)
			time = max_time(time, J.p_time);
		if (time >= J.p_time)
			emit_p_commit();
	}
	J.time = time;

	/* a second kick waits for the first one */
	if (pending_kick && (lower_info->flags & VU_INFO_KICK)) {
		call_handler(jit_kick, 0);
		pending_kick = 0;
	}
	J.kick = 0;

	mac = 0;
	if (upper_info->flags & VU_INFO_MAC) {
		if (pair_needed(pair, pc, NEED_MAC))
			mac |= NEED_MAC;
		if (J.program->status && pair_needed(pair, pc, NEED_STATUS))
			mac |= NEED_STATUS;
	}

	if (!pair->lower) {
		result = emit_upper(upper, pair->upper_op, mac, 0);
	} else {
		ps2_vu_handler h = pair->lower;
		int skip = pair->conflict && upper_info->write_vf == lower_info->write_vf;
		int always, indirect;
		int branch = is_branch(pair, &always, &indirect);
		int native = branch || lower_supported(h);
		int target = upper_info->write_vf;

		result = emit_upper(upper, pair->upper_op, mac, pair->conflict);
		if (result && !native) {
			/* the temporary registers are lost in the call */
			sljit_mame_emit_simd_mem(JC, 1, T2, SLJIT_MEM1(JVU), offsetof(struct ps2_vu, spill));
		}

		if ((lower_info->flags & VU_INFO_DELAY) && lower_info->write_vi) {
			if (J.delay_time != J.time || J.delay_register != lower_info->write_vi) {
				J.delay_register = lower_info->write_vi;
				if (J.slot || delay_needed((pc + 8) & J.vu->micro_mask, J.delay_register)) {
					read_integer(SLJIT_R0, J.delay_register);
					sljit_emit_op1(JC, SLJIT_MOV32, SMEM(vi_delay_value), SLJIT_R0, 0);
				}
			}
			J.delay_time = J.time + 1;
		}

		if (branch)
			emit_branch(pair->lower_op, pc);
		else if (native)
			emit_lower(h, pair->lower_op, skip);
		else if (!emit_flags_op(h, pair->lower_op))
			call_handler(h, pair->lower_op);

		if (result) {
			if (!native)
				sljit_mame_emit_simd_mem(JC, 0, T2, SLJIT_MEM1(JVU), offsetof(struct ps2_vu, spill));
			J.lock = 0;
			vector_write(target, result >> 4, T2, result & 15);
		}

		if (lower_info->flags & VU_INFO_LOAD)
			J.vi_ready[lower_info->write_vi] = lower_info->write_vi ? J.time + VU_LATENCY : 0;
		if (lower_info->flags & VU_INFO_KICK)
			J.kick = h == op_xgkick;

		/* the new values of the slow units */
		if (h == op_div || h == op_sqrt)
			J.q_time = J.time + VU_LATENCY_DIV;
		else if (h == op_rsqrt)
			J.q_time = J.time + VU_LATENCY_RSQRT;
		else if (lower_info->flags & VU_INFO_P)
			J.p_time = J.time + function_latency(h);
	}

	write_registers(lower_info);
	write_registers(upper_info);

	/* the data stored just after the kick is still sent */
	if (pending_kick)
		call_handler(jit_kick, 0);

	if (pair->upper_op & VU_BIT_I)
		sljit_emit_op1(JC, SLJIT_MOV32, SMEM(i), SLJIT_IMM, (INT32)pair->lower_op);

	J.time += 1;
}

/**
 * Check if an instruction can be translated.
 */
static int pair_supported(const struct ps2_vu_pair* pair)
{
	const struct jit_upper* upper = find_upper(pair->upper);

	if (!upper || (pair->upper_op & (VU_BIT_D | VU_BIT_T)))
		return 0;

	/* a lower instruction with a call in conflict on its result, too rare */
	if (pair->lower && pair->conflict && pair->upper_info.write_vf == pair->lower_info.write_vf) {
		int always, indirect;
		if (!is_branch(pair, &always, &indirect) && !lower_supported(pair->lower))
			return 0;
	}

	return 1;
}

static struct jit_block* generate(struct ps2_vu* vu, struct jit_program* program, UINT32 pc, const struct jit_state* state)
{
	struct jit_block* block = calloc(1, sizeof(struct jit_block));
	struct sljit_label* entry;
	int count = 0;
	UINT32 start = pc;

	block->state = *state;

	memset(&J, 0, sizeof(J));
	J.vu = vu;
	J.program = program;
	J.block = block;
	memset(J.site_count, -1, sizeof(J.site_count));
	vector_drop_all();
	state_load(state);

	J.C = sljit_create_compiler(0);
	sljit_set_context(JC, 0, SLJIT_ARGS3(P, P, P_R, W), JIT_CONTEXT);
	entry = sljit_emit_label(JC);

	while (1) {
		const struct ps2_vu_pair* pair = get_pair(pc);
		int always = 0, indirect = 0;
		int branch, ending;

		if (!pair_supported(pair)) {
			emit_flush();
			emit_link(pc, LINK_INTERPRET);
			break;
		}

		branch = is_branch(pair, &always, &indirect);
		if (branch) {
			/* a branch in the delay slot, or with the end of the program, is not supported */
			const struct ps2_vu_pair* slot = get_pair((pc + 8) & vu->micro_mask);
			int dummy;
			if (is_branch(slot, &dummy, &dummy) || J.end || ((pair->upper_op | slot->upper_op) & VU_BIT_E) || !pair_supported(slot)) {
				emit_flush();
				emit_link(pc, LINK_INTERPRET);
				break;
			}
		}

		ending = J.end;
		emit_pair(pair, pc);
		++count;

		if (ending) {
			/* complete the pending results */
			if (J.q_time)
				emit_q_commit();
			if (J.p_time)
				emit_p_commit();
			emit_flush();
			emit_link((pc + 8) & vu->micro_mask, LINK_END);
			break;
		}
		if (pair->upper_op & VU_BIT_E)
			J.end = 1;

		if (branch) {
			UINT32 target = branch_target(pair, pc);
			struct sljit_jump* skip;

			J.slot = 1;
			J.slot_target = target;
			J.slot_link = indirect ? (int)((pair->lower_op >> 11) & 15) : -1;
			J.slot_always = always;
			pc = (pc + 8) & vu->micro_mask;
			emit_pair(get_pair(pc), pc);
			emit_flush();
			if (indirect) {
				sljit_emit_op1(JC, SLJIT_MOV32, SMEM(pc), JTEMP, 0);
				emit_link(0, LINK_INDIRECT);
			} else if (always) {
				emit_link(target, LINK_DIRECT);
			} else {
				skip = sljit_emit_cmp(JC, SLJIT_EQUAL | SLJIT_32, JTEMP, 0, SLJIT_IMM, 0);
				emit_link(target, LINK_DIRECT);
				sljit_set_label(skip, sljit_emit_label(JC));
				emit_link((pc + 8) & vu->micro_mask, LINK_DIRECT);
			}
			break;
		}

		pc = (pc + 8) & vu->micro_mask;

		if (count == JIT_PAIR_MAX) {
			emit_flush();
			emit_link(pc, LINK_DIRECT);
			break;
		}
	}

	block->code = sljit_generate_code(JC, 0, 0);
	if (block->code) {
		block->entry = (void*)sljit_get_label_addr(entry);
		jit_space += sljit_get_generated_code_size(JC);
	} else {
		logerror("ps2vu: Failed to translate %04x, error %d\n", start, sljit_get_compiler_error(JC));
	}
	sljit_free_compiler(JC);

	block->next = program->block[start >> 3];
	program->block[start >> 3] = block;

	return block;
}

static struct jit_block* find_block(struct ps2_vu* vu, struct jit_program* program, UINT32 pc, const struct jit_state* state)
{
	struct jit_block* block;

	for (block = program->block[pc >> 3]; block; block = block->next) {
		if (memcmp(&block->state, state, sizeof(*state)) == 0)
			return block;
	}

	return generate(vu, program, pc, state);
}

static void program_free(struct jit_program* program)
{
	int i;

	for (i = 0; i < 2048; ++i) {
		while (program->block[i]) {
			struct jit_block* block = program->block[i];
			program->block[i] = block->next;
			while (block->link) {
				struct jit_link* link = block->link;
				block->link = link->next;
				free(link);
			}
			if (block->code)
				sljit_free_code(block->code, 0);
			free(block);
		}
	}
	free(program);
}

static void jit_flush(void)
{
	int unit, i;

	for (unit = 0; unit < 2; ++unit) {
		for (i = 0; i < 2048; ++i) {
			struct jit_start* start = &jit_unit[unit].start[i];
			while (start->list) {
				struct jit_program* program = start->list;
				start->list = program->next;
				program_free(program);
			}
			start->generation = 0;
		}
		jit_unit[unit].generation = 1;
	}
	jit_space = 0;
}

/**
 * Check if the instructions used by the program are still in memory.
 */
static int program_match(const struct ps2_vu* vu, const struct jit_program* program)
{
	const UINT64* a = (const UINT64*)vu->micro;
	const UINT64* b = program->source;
	const UINT64* used = program->used;
	UINT32 i, n;

	/* in groups, to allow the compiler to use the vectors */
	for (i = program->low & ~15; i < program->high; i += 16) {
		UINT64 different = 0;
		for (n = 0; n < 16; ++n)
			different |= (a[i + n] ^ b[i + n]) & used[i + n];
		if (different)
			return 0;
	}

	return 1;
}

static struct jit_program* find_program(struct ps2_vu* vu, UINT32 pc)
{
	struct jit_unit* unit = &jit_unit[vu->unit];
	struct jit_start* start = &unit->start[pc >> 3];
	struct jit_program** link;
	struct jit_program* program;
	UINT32 i;

	if (start->generation == unit->generation && start->list)
		return start->list;
	start->generation = unit->generation;

	for (link = &start->list; *link; link = &(*link)->next) {
		program = *link;
		if (program_match(vu, program)) {
			/* move it first */
			*link = program->next;
			program->next = start->list;
			start->list = program;
			return program;
		}
	}

	program = calloc(1, sizeof(struct jit_program) + vu->micro_mask + 1);
	program->low = 2048;
	/* they are readable by the main CPU */
	program->status = program->divider = vu->unit == 0;
	for (i = 0; i <= vu->micro_mask >> 3; ++i) {
		const UINT32* code = (const UINT32*)vu->micro + i * 2;
		int status = (code[1] & VU_BIT_I) ? 0 : status_read(code[0]);
		if (status > 0)
			program->status = 1;
		if (status > 0 && (status & ((STATUS_I | STATUS_D) | ((STATUS_I | STATUS_D) << 6))))
			program->divider = 1;
	}
	program->next = start->list;
	start->list = program;

	return program;
}

static int jit_build_common(void)
{
	struct sljit_label* label;

	J.C = sljit_create_compiler(0);
	sljit_emit_enter(JC, 0, SLJIT_ARGS3(P, P, P_R, W), JIT_CONTEXT);
	/* the third argument is in the second saved register */
	sljit_emit_op1(JC, SLJIT_MOV, JBUDGET, 0, SLJIT_S1, 0);
	sljit_emit_op1(JC, SLJIT_MOV, JMEMORY, 0, SLJIT_MEM1(JVU), offsetof(struct ps2_vu, memory));
	sljit_emit_op1(JC, SLJIT_MOV, JCONST, 0, SLJIT_IMM, (sljit_sw)jit_const);
	emit_constants();
	sljit_emit_ijump(JC, SLJIT_JUMP, SLJIT_R1, 0);

	label = sljit_emit_label(JC);
	sljit_emit_return(JC, SLJIT_MOV_P, SLJIT_R0, 0);

	jit_common = sljit_generate_code(JC, 0, 0);
	if (jit_common) {
		jit_enter = (struct jit_link* (SLJIT_FUNC*)(void*, void*, sljit_sw)) jit_common;
		jit_exit_return = sljit_get_label_addr(label);
	}
	sljit_free_compiler(JC);

	return jit_common != 0;
}

static void jit_exit(void)
{
	if (!jit_enabled)
		return;
	jit_flush();
	sljit_free_code(jit_common, 0);
	jit_common = 0;
	jit_enabled = 0;
}

static void jit_init(void)
{
	int i, n;

	jit_enabled = 0;
	jit_unit[0].generation = 1;
	jit_unit[1].generation = 1;
	if (!options.jit || !sljit_mame_has_simd() || !jit_build_common())
		return;

	for (i = 0; i < 256; ++i) {
		UINT32 mac = 0, status = 0;
		for (n = 0; n < 4; ++n) {
			if (i & (1 << n))
				mac |= 0x08 >> n;
			if (i & (0x10 << n))
				mac |= 0x80 >> n;
		}
		if (mac & 0x0f)
			status |= STATUS_Z | (STATUS_Z << 6);
		if (mac & 0xf0)
			status |= STATUS_S | (STATUS_S << 6);
		jit_mac_table[i] = mac | (status << 16);
	}
	for (i = 0; i < 64; ++i) {
		jit_clip_table[i] = 0;
		for (n = 0; n < 3; ++n) {
			if (i & (1 << n))
				jit_clip_table[i] |= ((i & (8 << n)) ? 2 : 1) << (n * 2);
		}
	}

	jit_enabled = 1;
	add_exit_callback(jit_exit);
}

/**
 * The instructions changed.
 */
static void jit_invalidate(int unit)
{
	++jit_unit[unit].generation;
}

/**
 * Execute the program up to the end, or for the maximum number of cycles.
 */
static void jit_execute(struct ps2_vu* vu)
{
	struct jit_program* program;
	struct jit_block* block;
	struct jit_state state;
	UINT32 start = vu->s.time;
	UINT32 pc = vu->s.pc;

	if (jit_space >= JIT_SPACE_MAX)
		jit_flush();

	program = find_program(vu, pc);
	if (start == 0)
		memset(&state, 0, sizeof(state)); /* nothing is pending at the start */
	else
		state_import(vu, &state);
	block = find_block(vu, program, pc, &state);

	while (block->code) {
		struct jit_link* link = jit_enter(vu, block->entry, CYCLES_MAX - (sljit_sw)(vu->s.time - start));

		if (link->kind == LINK_END) {
			vu->s.pc = link->pc;
			vu->s.running = 0;
			vu->s.end = 0;
			vu->s.q_time = 0;
			vu->s.p_time = 0;
			if (!link->state.kick)
				vu->s.kick = 0;
			return;
		}

		if (link->kind != LINK_INDIRECT)
			vu->s.pc = link->pc;
		if (vu->s.time - start >= CYCLES_MAX) {
			state_export(vu, &link->state);
			return;
		}

		if (link->kind == LINK_INTERPRET) {
			state_export(vu, &link->state);
			/* also the delay slots */
			do {
				vu_step(vu);
				if (!vu->s.running)
					return;
			} while (vu->s.branch);
			state_import(vu, &state);
			block = find_block(vu, program, vu->s.pc, &state);
			continue;
		}

		block = find_block(vu, program, vu->s.pc, &link->state);
		if (!block->code)
			state_export(vu, &link->state);
		if (link->kind == LINK_DIRECT && block->entry)
			link->entry = block->entry;
	}

	/* it isn't possible to translate it */
	while (vu->s.running && vu->s.time - start < CYCLES_MAX)
		vu_step(vu);
}

#else

static const int jit_enabled = 0;

static void jit_init(void)
{
}

static void jit_invalidate(int unit)
{
}

static void jit_execute(struct ps2_vu* vu)
{
}

#endif

