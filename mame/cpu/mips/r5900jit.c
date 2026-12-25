// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * R5900 recompiler built on sljit (included by r5900.c).
 *
 * Runs of up to 64 instructions are translated into native code. A conditional
 * branch, with its delay slot, stays in the block, that continues after it. A jump
 * or an instruction not supported ends it.
 *
 * The timing is the same of the interpreter, one cycle for instruction. A block is
 * executed only if the time slice has room for all its instructions, and the
 * interpreter completes the slice.
 *
 * The memory is accessed with the direct access table. If an address isn't there, the
 * block is left before the instruction, and the interpreter executes it. In this way
 * the hooks of the machine are called only by the interpreter, with the state of the
 * CPU always updated.
 *
 * The CPU has an instruction cache not coherent with the memory, and the programs have
 * to flush it after loading code. The translated code is then checked only at such
 * flush, and not at the writes in memory. At the flush the blocks are only disabled. If
 * executed again, the source is compared with the translated one, and usually it's the
 * same.
 *
 * All the blocks have the same stack frame, created by a common function, that also
 * contains the common exits. The blocks jump directly from one to the other using a table
 * with the native address of each instruction.
 *
 * Only for the 64-bit hosts.
 */

/*
 * Differences from MAME:
 *
 * MAME uses the recompiler of the generic MIPS III core.
 */

#include "sljit_mame.h"

#if SLJIT_MAME_SUPPORTED && defined(SLJIT_64BIT_ARCHITECTURE) && SLJIT_64BIT_ARCHITECTURE

#define JIT_SUPPORTED 1

#define JIT_CODE_LIMIT 0x04000000 /* only the code in the main memory is translated */
#define JIT_BLOCK_MAX 64 /* instructions in a block */
#define JIT_SPACE_MAX 0x06000000 /* native code after which everything is discarded */

/**
 * How the native code returned.
 */
enum {
	JIT_EXIT_MISS, /* the next block is not translated */
	JIT_EXIT_INTERPRET, /* the next instruction has to be interpreted */
	JIT_EXIT_SHORT /* the time slice is too short */
};

struct jit_block {
	struct jit_block* next; /* list of all the blocks */
	void* code; /* 0 if the first instruction can't be translated */
	void* entry;
	UINT32 pc;
	UINT32 count;
	int active; /* if it's in the table */
	UINT32 source[1];
};

static int jit_enabled;
static void** jit_entry; /* native code for each instruction, or 0 */
static struct jit_block** jit_index; /* block starting at each instruction, or 0 */
static struct jit_block* jit_list;
static struct jit_block** jit_active; /* blocks in the table */
static UINT32 jit_active_count;
static UINT32 jit_active_max;
static size_t jit_space;

/* the common code */
static void* jit_common;
static UINT32(SLJIT_FUNC * jit_enter)(void* entry);
static sljit_uw jit_exit_chain; /* continue at the address in R0 */
static sljit_uw jit_exit_interpret; /* the same, but with the interpreter */
static sljit_uw jit_exit_short;

#define JSTATE SLJIT_S0
#define JTEMP SLJIT_S1 /* saved during the delay slot */
#define JTEMP2 SLJIT_S2
#define JPAGE SLJIT_S3
#define JENTRY SLJIT_S4
#define JCOUNT SLJIT_S5

#define JMEM(field) SLJIT_MEM1(JSTATE), (sljit_sw)offsetof(struct r5900_state, field)
#define JGPR(n) SLJIT_MEM1(JSTATE), (sljit_sw)(offsetof(struct r5900_state, r) + (n) * 16)
#define JGPR_HIGH(n) SLJIT_MEM1(JSTATE), (sljit_sw)(offsetof(struct r5900_state, r) + (n) * 16 + 8)
#define JFPR(n) SLJIT_MEM1(JSTATE), (sljit_sw)(offsetof(struct r5900_state, fpr) + (n) * 4)
#define JACC JMEM(acc)

#define JQUAD (SLJIT_SIMD_REG_128 | SLJIT_SIMD_ELEM_32)

#define JIT_CONTEXT_REG (4 | SLJIT_ENTER_FLOAT(4) | SLJIT_ENTER_VECTOR(4)), 6, 0

/**
 * Code executed out of the main path, to handle the rare cases with the interpreter.
 */
struct jit_slow {
	struct sljit_jump* jump[4];
	int count;
	UINT32 op;
	struct sljit_label* back;
};

/**
 * Exits in the middle of the block.
 */
struct jit_side {
	struct sljit_jump* jump;
	UINT32 pc;
	int cycles;
};

static struct jit_context {
	struct sljit_compiler* C;
	UINT32 pc; /* address of the block */
	int cycles; /* cycles of the instructions already executed */
	struct sljit_label* start;
	struct jit_slow slow[JIT_BLOCK_MAX];
	int slow_count;
	struct jit_side side[JIT_BLOCK_MAX * 2];
	int side_count;
	UINT32 known; /* registers with a known value */
	INT64 value[32];
	UINT32 clean; /* floating point registers with a value representable in the host */
	int clean_acc;
	int idle; /* if the block does nothing when repeated */
} J;

#define JC (J.C)

enum {
	JIT_NONE, /* not supported */
	JIT_SIMPLE,
	JIT_MEMORY,
	JIT_BRANCH
};

static int jit_classify(UINT32 op)
{
	switch (op >> 26) {
	case 0x00 :
		switch (op & 0x3f) {
		case 0x08 : case 0x09 :
			return JIT_BRANCH;
		case 0x0c : case 0x0d : /* SYSCALL, BREAK */
		case 0x01 : case 0x05 : case 0x0e : case 0x15 :
		case 0x1c : case 0x1d : case 0x1e : case 0x1f :
		case 0x35 : case 0x37 : case 0x39 : case 0x3d :
			return JIT_NONE;
		}
		return JIT_SIMPLE;
	case 0x01 :
		switch (RT) {
		case 0x00 : case 0x01 : case 0x02 : case 0x03 :
		case 0x10 : case 0x11 : case 0x12 : case 0x13 :
			return JIT_BRANCH;
		case 0x18 : case 0x19 :
			return JIT_SIMPLE;
		}
		return JIT_NONE;
	case 0x02 : case 0x03 : case 0x04 : case 0x05 : case 0x06 : case 0x07 :
	case 0x14 : case 0x15 : case 0x16 : case 0x17 :
		return JIT_BRANCH;
	case 0x10 :
		return JIT_NONE;
	case 0x11 :
		switch (RS) {
		case 0x00 : case 0x02 : case 0x04 : case 0x06 : case 0x10 : case 0x14 :
			return JIT_SIMPLE;
		case 0x08 :
			return JIT_BRANCH;
		}
		return JIT_NONE;
	case 0x12 :
		/* the branches, the control registers and the calls need an updated state */
		if (op & 0x02000000)
			return (op & 0x3f) == 0x38 || (op & 0x3f) == 0x39 ? JIT_NONE : JIT_SIMPLE;
		return RS == 1 || RS == 5 ? JIT_SIMPLE : JIT_NONE;
	case 0x13 : case 0x1d : case 0x2f : case 0x30 : case 0x32 : case 0x34 :
	case 0x35 : case 0x38 : case 0x3a : case 0x3b : case 0x3c : case 0x3d :
		return JIT_NONE;
	case 0x1a : case 0x1b : case 0x1e : case 0x1f :
	case 0x20 : case 0x21 : case 0x22 : case 0x23 :
	case 0x24 : case 0x25 : case 0x26 : case 0x27 :
	case 0x28 : case 0x29 : case 0x2a : case 0x2b :
	case 0x2c : case 0x2d : case 0x2e :
	case 0x31 : case 0x36 : case 0x37 : case 0x39 : case 0x3e : case 0x3f :
		return JIT_MEMORY;
	}

	return JIT_SIMPLE;
}

/**
 * General register changed by an instruction that isn't a branch, or 0.
 */
static int jit_target(UINT32 op)
{
	switch (op >> 26) {
	case 0x00 :
	case 0x1c :
		return RD;
	case 0x01 :
		return 0;
	case 0x11 :
	case 0x12 :
		return (op >> 26 == 0x11 && (RS == 0 || RS == 2)) || (op >> 26 == 0x12 && RS == 1) ? RT : 0;
	case 0x1f :
	case 0x28 : case 0x29 : case 0x2a : case 0x2b : case 0x2c : case 0x2d : case 0x2e :
	case 0x31 : case 0x33 : case 0x36 : case 0x39 : case 0x3e : case 0x3f :
		return 0;
	}

	return RT;
}

/*
 * Values of the general registers.
 */

static int jit_known(int n)
{
	return (J.known >> n) & 1;
}

static void jit_forget(int n)
{
	if (n)
		J.known &= ~(1U << n);
}

static sljit_s32 jit_s(int n)
{
	return jit_known(n) ? SLJIT_IMM : SLJIT_MEM1(JSTATE);
}

static sljit_sw jit_w(int n)
{
	return jit_known(n) ? (sljit_sw)J.value[n] : (sljit_sw)(offsetof(struct r5900_state, r) + n * 16);
}

static sljit_sw jit_w32(int n)
{
	return jit_known(n) ? (sljit_sw)(INT32)J.value[n] : (sljit_sw)(offsetof(struct r5900_state, r) + n * 16);
}

/* operands of 64 and 32 bits with the value of a register */
#define JSRC(n) jit_s(n), jit_w(n)
#define JSRC32(n) jit_s(n), jit_w32(n)

static void jit_set_constant(int n, INT64 value)
{
	if (!n)
		return;
	sljit_emit_op1(JC, SLJIT_MOV, JGPR(n), SLJIT_IMM, (sljit_sw)value);
	J.known |= 1U << n;
	J.value[n] = value;
}

/**
 * Store R0 as result.
 */
static void jit_set(int n)
{
	sljit_emit_op1(JC, SLJIT_MOV, JGPR(n), SLJIT_R0, 0);
	jit_forget(n);
}

static void jit_set32(int n)
{
	sljit_emit_op1(JC, SLJIT_MOV_S32, SLJIT_R0, 0, SLJIT_R0, 0);
	jit_set(n);
}

/**
 * Call the function of the interpreter.
 */
static void jit_call(void (*function)(UINT32 op), UINT32 op)
{
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, (INT32)op);
	sljit_emit_icall(JC, SLJIT_CALL, SLJIT_ARGS1V(32), SLJIT_IMM, SLJIT_FUNC_ADDR(function));
}

static void jit_mmi_call(UINT32 op)
{
	mmi(op);
}

static void jit_special_call(UINT32 op)
{
	special(op);
}

static void jit_cop1_call(UINT32 op)
{
	cop1(op);
}

static void jit_cop2_call(UINT32 op)
{
	config.cop2(&r5900, op);
}

static void jit_load_quad(int v, sljit_s32 src, sljit_sw srcw)
{
	sljit_emit_simd_mov(JC, SLJIT_SIMD_LOAD | JQUAD | SLJIT_SIMD_MEM_ALIGNED_128, v, src, srcw);
}

static void jit_store_quad(int v, sljit_s32 dst, sljit_sw dstw)
{
	sljit_emit_simd_mov(JC, SLJIT_SIMD_STORE | JQUAD | SLJIT_SIMD_MEM_ALIGNED_128, v, dst, dstw);
}

/*
 * Integer instructions.
 */

static void jit_op64(sljit_s32 kind, int d, sljit_s32 a, sljit_sw aw, sljit_s32 b, sljit_sw bw)
{
	sljit_emit_op2(JC, kind, SLJIT_R0, 0, a, aw, b, bw);
	jit_set(d);
}

static void jit_op32(sljit_s32 kind, int d, sljit_s32 a, sljit_sw aw, sljit_s32 b, sljit_sw bw)
{
	sljit_emit_op2(JC, kind, SLJIT_R0, 0, a, aw, b, bw);
	jit_set32(d);
}

static void jit_compare(int d, int is_signed, int s, sljit_s32 b, sljit_sw bw)
{
	sljit_emit_op2u(JC, SLJIT_SUB | (is_signed ? SLJIT_SET_SIG_LESS : SLJIT_SET_LESS), JSRC(s), b, bw);
	sljit_emit_op_flags(JC, SLJIT_MOV, SLJIT_R0, 0, is_signed ? SLJIT_SIG_LESS : SLJIT_LESS);
	jit_set(d);
}

static void jit_mult(int pipe, int d, int is_signed, int s, int t)
{
	sljit_sw offset = pipe * 8;

	sljit_emit_op1(JC, is_signed ? SLJIT_MOV_S32 : SLJIT_MOV_U32, SLJIT_R0, 0, JSRC32(s));
	sljit_emit_op1(JC, is_signed ? SLJIT_MOV_S32 : SLJIT_MOV_U32, SLJIT_R1, 0, JSRC32(t));
	sljit_emit_op2(JC, SLJIT_MUL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);
	sljit_emit_op1(JC, SLJIT_MOV_S32, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op2(JC, SLJIT_ASHR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 32);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_MEM1(JSTATE), offsetof(struct r5900_state, lo) + offset, SLJIT_R0, 0);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_MEM1(JSTATE), offsetof(struct r5900_state, hi) + offset, SLJIT_R1, 0);
	if (d)
		jit_set(d);
}

static void jit_move_state(int d, sljit_sw offset)
{
	if (!d)
		return;
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, SLJIT_MEM1(JSTATE), offset);
	jit_set(d);
}

static void jit_special(UINT32 op)
{
	int s = RS, t = RT, d = RD;
	struct sljit_jump* skip;

	switch (op & 0x3f) {
	case 0x0f : /* SYNC */
	case 0x30 : case 0x31 : case 0x32 : case 0x33 : case 0x34 : case 0x36 : /* traps */
		return;
	case 0x11 : /* MTHI */
		sljit_emit_op1(JC, SLJIT_MOV, JMEM(hi), JSRC(s));
		return;
	case 0x13 : /* MTLO */
		sljit_emit_op1(JC, SLJIT_MOV, JMEM(lo), JSRC(s));
		return;
	case 0x18 : jit_mult(0, d, 1, s, t); return; /* MULT */
	case 0x19 : jit_mult(0, d, 0, s, t); return; /* MULTU */
	case 0x1a : /* DIV */
	case 0x1b : /* DIVU */
		jit_call(jit_special_call, op);
		return;
	case 0x29 : /* MTSA */
		sljit_emit_op2(JC, SLJIT_AND32, JMEM(sa), JSRC32(s), SLJIT_IMM, 15);
		return;
	}

	if (!d)
		return;

	switch (op & 0x3f) {
	case 0x00 : /* SLL */
		if (jit_known(t))
			jit_set_constant(d, (INT32)((UINT32)J.value[t] << SHAMT));
		else
			jit_op32(SLJIT_SHL32, d, JSRC32(t), SLJIT_IMM, SHAMT);
		break;
	case 0x02 : jit_op32(SLJIT_LSHR32, d, JSRC32(t), SLJIT_IMM, SHAMT); break; /* SRL */
	case 0x03 : jit_op32(SLJIT_ASHR32, d, JSRC32(t), SLJIT_IMM, SHAMT); break; /* SRA */
	case 0x04 : jit_op32(SLJIT_MSHL32, d, JSRC32(t), JSRC32(s)); break; /* SLLV */
	case 0x06 : jit_op32(SLJIT_MLSHR32, d, JSRC32(t), JSRC32(s)); break; /* SRLV */
	case 0x07 : jit_op32(SLJIT_MASHR32, d, JSRC32(t), JSRC32(s)); break; /* SRAV */
	case 0x0a : /* MOVZ */
	case 0x0b : /* MOVN */
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, JSRC(t));
		skip = sljit_emit_cmp(JC, (op & 1) ? SLJIT_EQUAL : SLJIT_NOT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0);
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, JSRC(s));
		jit_set(d);
		sljit_set_label(skip, sljit_emit_label(JC));
		break;
	case 0x10 : jit_move_state(d, offsetof(struct r5900_state, hi)); break; /* MFHI */
	case 0x12 : jit_move_state(d, offsetof(struct r5900_state, lo)); break; /* MFLO */
	case 0x14 : jit_op64(SLJIT_MSHL, d, JSRC(t), JSRC(s)); break; /* DSLLV */
	case 0x16 : jit_op64(SLJIT_MLSHR, d, JSRC(t), JSRC(s)); break; /* DSRLV */
	case 0x17 : jit_op64(SLJIT_MASHR, d, JSRC(t), JSRC(s)); break; /* DSRAV */
	case 0x20 : /* ADD */
	case 0x21 : /* ADDU */
		if (jit_known(s) && jit_known(t))
			jit_set_constant(d, (INT32)((UINT32)J.value[s] + (UINT32)J.value[t]));
		else
			jit_op32(SLJIT_ADD32, d, JSRC32(s), JSRC32(t));
		break;
	case 0x22 : /* SUB */
	case 0x23 : jit_op32(SLJIT_SUB32, d, JSRC32(s), JSRC32(t)); break; /* SUBU */
	case 0x24 : jit_op64(SLJIT_AND, d, JSRC(s), JSRC(t)); break; /* AND */
	case 0x25 : /* OR */
		if (jit_known(s) && jit_known(t))
			jit_set_constant(d, J.value[s] | J.value[t]);
		else
			jit_op64(SLJIT_OR, d, JSRC(s), JSRC(t));
		break;
	case 0x26 : jit_op64(SLJIT_XOR, d, JSRC(s), JSRC(t)); break; /* XOR */
	case 0x27 : /* NOR */
		sljit_emit_op2(JC, SLJIT_OR, SLJIT_R0, 0, JSRC(s), JSRC(t));
		jit_op64(SLJIT_XOR, d, SLJIT_R0, 0, SLJIT_IMM, -1);
		break;
	case 0x28 : /* MFSA */
		sljit_emit_op1(JC, SLJIT_MOV_U32, SLJIT_R0, 0, JMEM(sa));
		jit_set(d);
		break;
	case 0x2a : jit_compare(d, 1, s, JSRC(t)); break; /* SLT */
	case 0x2b : jit_compare(d, 0, s, JSRC(t)); break; /* SLTU */
	case 0x2c : /* DADD */
	case 0x2d : /* DADDU */
		if (jit_known(s) && jit_known(t)) {
			jit_set_constant(d, J.value[s] + J.value[t]);
		} else if (!s || !t) {
			/* it's the usual move */
			sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, JSRC(s ? s : t));
			jit_set(d);
		} else {
			jit_op64(SLJIT_ADD, d, JSRC(s), JSRC(t));
		}
		break;
	case 0x2e : /* DSUB */
	case 0x2f : jit_op64(SLJIT_SUB, d, JSRC(s), JSRC(t)); break; /* DSUBU */
	case 0x38 : jit_op64(SLJIT_SHL, d, JSRC(t), SLJIT_IMM, SHAMT); break; /* DSLL */
	case 0x3a : jit_op64(SLJIT_LSHR, d, JSRC(t), SLJIT_IMM, SHAMT); break; /* DSRL */
	case 0x3b : jit_op64(SLJIT_ASHR, d, JSRC(t), SLJIT_IMM, SHAMT); break; /* DSRA */
	case 0x3c : jit_op64(SLJIT_SHL, d, JSRC(t), SLJIT_IMM, SHAMT + 32); break; /* DSLL32 */
	case 0x3e : jit_op64(SLJIT_LSHR, d, JSRC(t), SLJIT_IMM, SHAMT + 32); break; /* DSRL32 */
	case 0x3f : jit_op64(SLJIT_ASHR, d, JSRC(t), SLJIT_IMM, SHAMT + 32); break; /* DSRA32 */
	}
}

static void jit_immediate(UINT32 op)
{
	int s = RS, t = RT;

	if (!t)
		return;

	switch (op >> 26) {
	case 0x08 : /* ADDI */
	case 0x09 : /* ADDIU */
		if (jit_known(s))
			jit_set_constant(t, (INT32)((UINT32)J.value[s] + SIMM));
		else
			jit_op32(SLJIT_ADD32, t, JSRC32(s), SLJIT_IMM, SIMM);
		break;
	case 0x0a : jit_compare(t, 1, s, SLJIT_IMM, SIMM); break; /* SLTI */
	case 0x0b : jit_compare(t, 0, s, SLJIT_IMM, SIMM); break; /* SLTIU */
	case 0x0c : jit_op64(SLJIT_AND, t, JSRC(s), SLJIT_IMM, UIMM); break; /* ANDI */
	case 0x0d : /* ORI */
		if (jit_known(s))
			jit_set_constant(t, J.value[s] | UIMM);
		else
			jit_op64(SLJIT_OR, t, JSRC(s), SLJIT_IMM, UIMM);
		break;
	case 0x0e : jit_op64(SLJIT_XOR, t, JSRC(s), SLJIT_IMM, UIMM); break; /* XORI */
	case 0x0f : jit_set_constant(t, (INT32)(op << 16)); break; /* LUI */
	case 0x18 : /* DADDI */
	case 0x19 : /* DADDIU */
		if (jit_known(s))
			jit_set_constant(t, J.value[s] + SIMM);
		else
			jit_op64(SLJIT_ADD, t, JSRC(s), SLJIT_IMM, SIMM);
		break;
	}
}

/*
 * Multimedia instructions.
 */

static void jit_mmi(UINT32 op)
{
	int s = RS, t = RT, d = RD;

	switch (op & 0x3f) {
	case 0x10 : jit_move_state(d, offsetof(struct r5900_state, hi) + 8); return; /* MFHI1 */
	case 0x12 : jit_move_state(d, offsetof(struct r5900_state, lo) + 8); return; /* MFLO1 */
	case 0x11 : /* MTHI1 */
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_MEM1(JSTATE), offsetof(struct r5900_state, hi) + 8, JSRC(s));
		return;
	case 0x13 : /* MTLO1 */
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_MEM1(JSTATE), offsetof(struct r5900_state, lo) + 8, JSRC(s));
		return;
	case 0x18 : jit_mult(1, d, 1, s, t); return; /* MULT1 */
	case 0x19 : jit_mult(1, d, 0, s, t); return; /* MULTU1 */
	}

	jit_call(jit_mmi_call, op);
	jit_forget(d);
}

/*
 * Floating point.
 */

static struct jit_slow* jit_slow_start(UINT32 op)
{
	struct jit_slow* slow = &J.slow[J.slow_count++];

	slow->op = op;
	slow->count = 0;

	return slow;
}

static void jit_slow_jump(struct jit_slow* slow, struct sljit_jump* jump)
{
	slow->jump[slow->count++] = jump;
}

/**
 * Load an operand, or jump to the slow path if it's not representable.
 */
static void jit_fp_load(struct jit_slow* slow, int f, int n)
{
	if (!((J.clean >> n) & 1)) {
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, JFPR(n), SLJIT_IMM, 0x7f800000);
		jit_slow_jump(slow, sljit_emit_cmp(JC, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0x7f800000));
	}
	sljit_emit_fop1(JC, SLJIT_MOV_F32, f, 0, JFPR(n));
}

static void jit_cop1_single(UINT32 op)
{
	struct jit_slow* slow;
	int s = FS, t = FT, d = FD;
	int function = op & 0x3f;
	int is_clean;
	sljit_s32 kind;

	switch (function) {
	case 0x05 : /* ABS.S */
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, JFPR(s), SLJIT_IMM, 0x7fffffff);
		break;
	case 0x06 : /* MOV.S */
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, JFPR(s));
		break;
	case 0x07 : /* NEG.S */
		sljit_emit_op2(JC, SLJIT_XOR32, SLJIT_R0, 0, JFPR(s), SLJIT_IMM, (INT32)0x80000000);
		break;
	default :
		s = -1;
		break;
	}
	if (s >= 0) {
		sljit_emit_op1(JC, SLJIT_MOV32, JFPR(d), SLJIT_R0, 0);
		J.clean = (J.clean & ~(1U << d)) | (((J.clean >> s) & 1) << d);
		return;
	}
	s = FS;

	switch (function) {
	case 0x04 : /* SQRT.S */
	case 0x16 : /* RSQRT.S */
		jit_call(jit_cop1_call, op);
		J.clean |= 1U << d;
		return;
	case 0x0d : /* TRUNC.W.S */
	case 0x24 : /* CVT.W.S */
		slow = jit_slow_start(op);
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, JFPR(s), SLJIT_IMM, 0x7f800000);
		jit_slow_jump(slow, sljit_emit_cmp(JC, SLJIT_SIG_GREATER_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0x4f000000));
		sljit_emit_fop1(JC, SLJIT_CONV_S32_FROM_F32, JFPR(d), JFPR(s));
		slow->back = sljit_emit_label(JC);
		J.clean &= ~(1U << d);
		return;
	case 0x30 : /* C.F.S */
		sljit_emit_op2(JC, SLJIT_AND32, JMEM(fcr31), JMEM(fcr31), SLJIT_IMM, (INT32) ~R5900_FCR31_C);
		return;
	}

	/* MAX.S and MIN.S copy the original value */
	is_clean = (function != 0x28 && function != 0x29) || ((J.clean >> s) & (J.clean >> t) & 1);

	slow = jit_slow_start(op);
	jit_fp_load(slow, SLJIT_FR0, s);
	if (t != s)
		jit_fp_load(slow, SLJIT_FR1, t);
	t = t != s ? SLJIT_FR1 : SLJIT_FR0;

	switch (function) {
	case 0x03 : /* DIV.S */
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, JFPR(FT), SLJIT_IMM, 0x7f800000);
		jit_slow_jump(slow, sljit_emit_cmp(JC, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0));
		sljit_emit_fop2(JC, SLJIT_DIV_F32, JFPR(d), SLJIT_FR0, 0, t, 0);
		break;
	case 0x28 : /* MAX.S */
	case 0x29 : /* MIN.S */
		kind = function == 0x28 ? SLJIT_ORDERED_GREATER : SLJIT_ORDERED_LESS;
		sljit_emit_fop1(JC, SLJIT_CMP_F32 | SLJIT_SET(kind), SLJIT_FR0, 0, t, 0);
		sljit_emit_fselect(JC, kind | SLJIT_32, SLJIT_FR0, SLJIT_FR0, 0, t);
		sljit_emit_fop1(JC, SLJIT_MOV_F32, JFPR(d), SLJIT_FR0, 0);
		break;
	case 0x32 : /* C.EQ.S */
	case 0x34 : /* C.LT.S */
	case 0x3c :
	case 0x36 : /* C.LE.S */
	case 0x3e :
		kind = function == 0x32 ? SLJIT_ORDERED_EQUAL : (function & 2) ? SLJIT_ORDERED_LESS_EQUAL : SLJIT_ORDERED_LESS;
		sljit_emit_fop1(JC, SLJIT_CMP_F32 | SLJIT_SET(kind & ~1), SLJIT_FR0, 0, t, 0);
		sljit_emit_op_flags(JC, SLJIT_MOV32, SLJIT_R0, 0, kind);
		sljit_emit_op2(JC, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 23);
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R1, 0, JMEM(fcr31), SLJIT_IMM, (INT32) ~R5900_FCR31_C);
		sljit_emit_op2(JC, SLJIT_OR32, JMEM(fcr31), SLJIT_R1, 0, SLJIT_R0, 0);
		slow->back = sljit_emit_label(JC);
		return;
	case 0x00 : /* ADD.S */
	case 0x18 : /* ADDA.S */
		sljit_emit_fop2(JC, SLJIT_ADD_F32, SLJIT_FR0, 0, SLJIT_FR0, 0, t, 0);
		goto store;
	case 0x01 : /* SUB.S */
	case 0x19 : /* SUBA.S */
		sljit_emit_fop2(JC, SLJIT_SUB_F32, SLJIT_FR0, 0, SLJIT_FR0, 0, t, 0);
		goto store;
	case 0x02 : /* MUL.S */
	case 0x1a : /* MULA.S */
		sljit_emit_fop2(JC, SLJIT_MUL_F32, SLJIT_FR0, 0, SLJIT_FR0, 0, t, 0);
		goto store;
	default : /* MADD.S, MSUB.S, MADDA.S, MSUBA.S */
		if (!J.clean_acc) {
			sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, JACC, SLJIT_IMM, 0x7f800000);
			jit_slow_jump(slow, sljit_emit_cmp(JC, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0x7f800000));
		}
		/* the product is rounded before the sum */
		sljit_emit_fop2(JC, SLJIT_MUL_F32, SLJIT_FR0, 0, SLJIT_FR0, 0, t, 0);
		sljit_emit_fop1(JC, SLJIT_MOV_F32, SLJIT_FR1, 0, JACC);
		sljit_emit_fop2(JC, (function & 1) ? SLJIT_SUB_F32 : SLJIT_ADD_F32, SLJIT_FR0, 0, SLJIT_FR1, 0, SLJIT_FR0, 0);
store:
		if ((function & 0x18) == 0x18 && (function & 6) != 4) {
			sljit_emit_fop1(JC, SLJIT_MOV_F32, JACC, SLJIT_FR0, 0);
			slow->back = sljit_emit_label(JC);
			J.clean_acc = 1;
			return;
		}
		sljit_emit_fop1(JC, SLJIT_MOV_F32, JFPR(d), SLJIT_FR0, 0);
		break;
	}

	slow->back = sljit_emit_label(JC);

	/* the round to zero never generates an infinite */
	if (is_clean)
		J.clean |= 1U << d;
	else
		J.clean &= ~(1U << d);
}

static int jit_cop1_single_supported(UINT32 op)
{
	switch (op & 0x3f) {
	case 0x00 : case 0x01 : case 0x02 : case 0x03 : case 0x04 : case 0x05 : case 0x06 : case 0x07 :
	case 0x0d : case 0x16 : case 0x18 : case 0x19 : case 0x1a : case 0x1c : case 0x1d : case 0x1e : case 0x1f :
	case 0x24 : case 0x28 : case 0x29 : case 0x30 : case 0x32 : case 0x34 : case 0x36 : case 0x3c : case 0x3e :
		return 1;
	}

	return 0;
}

static void jit_cop1(UINT32 op)
{
	switch (RS) {
	case 0x00 : /* MFC1 */
		if (RT) {
			sljit_emit_op1(JC, SLJIT_MOV_S32, SLJIT_R0, 0, JFPR(FS));
			jit_set(RT);
		}
		return;
	case 0x04 : /* MTC1 */
		if (jit_known(RT) && (J.value[RT] & 0x7f800000) != 0x7f800000)
			J.clean |= 1U << FS;
		else
			J.clean &= ~(1U << FS);
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, JSRC32(RT));
		sljit_emit_op1(JC, SLJIT_MOV32, JFPR(FS), SLJIT_R0, 0);
		return;
	case 0x10 :
		if (jit_cop1_single_supported(op))
			jit_cop1_single(op);
		else
			jit_call(jit_cop1_call, op);
		return;
	case 0x14 :
		if ((op & 0x3f) == 0x20) { /* CVT.S.W */
			sljit_emit_fop1(JC, SLJIT_CONV_F32_FROM_S32, SLJIT_FR0, 0, JFPR(FS));
			sljit_emit_fop1(JC, SLJIT_MOV_F32, JFPR(FD), SLJIT_FR0, 0);
			J.clean |= 1U << FD;
			return;
		}
		break;
	}

	jit_call(jit_cop1_call, op);
	if (RS == 0x02)
		jit_forget(RT);
}

static void jit_cop2(UINT32 op)
{
	if (op & 0x02000000) {
		jit_call(jit_cop2_call, op);
		return;
	}

	if (RS == 1) { /* QMFC2 */
		if (!RT)
			return;
		jit_load_quad(SLJIT_VR0, SLJIT_MEM0(), (sljit_sw) & config.cop2_vf[FS]);
		jit_store_quad(SLJIT_VR0, JGPR(RT));
		jit_forget(RT);
	} else if (FS) { /* QMTC2 */
		jit_load_quad(SLJIT_VR0, JGPR(RT));
		jit_store_quad(SLJIT_VR0, SLJIT_MEM0(), (sljit_sw) & config.cop2_vf[FS]);
	}
}

static void jit_simple(UINT32 op)
{
	switch (op >> 26) {
	case 0x00 :
		jit_special(op);
		break;
	case 0x01 : /* MTSAB, MTSAH */
		sljit_emit_op2(JC, SLJIT_XOR32, SLJIT_R0, 0, JSRC32(RS), SLJIT_IMM, UIMM);
		if (RT == 0x18) {
			sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 15);
		} else {
			sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 7);
			sljit_emit_op2(JC, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
		}
		sljit_emit_op1(JC, SLJIT_MOV32, JMEM(sa), SLJIT_R0, 0);
		break;
	case 0x11 :
		jit_cop1(op);
		break;
	case 0x12 :
		jit_cop2(op);
		break;
	case 0x1c :
		jit_mmi(op);
		break;
	case 0x33 : /* PREF */
		break;
	default :
		jit_immediate(op);
		break;
	}
}

/*
 * Memory.
 */

/**
 * Leave the block before the instruction at the address.
 */
static void jit_side_exit(struct sljit_jump* jump, UINT32 pc)
{
	struct jit_side* side = &J.side[J.side_count++];

	side->jump = jump;
	side->pc = pc;
	side->cycles = J.cycles;
}

static int jit_is_quad(UINT32 op)
{
	op >>= 26;

	return op == 0x1e || op == 0x1f || op == 0x36 || op == 0x3e;
}

/**
 * Compute the host address in R1. If the memory isn't directly accessible, leave the block
 * at the specified address. Return 0 if it always leaves.
 */
static int jit_address(UINT32 op, UINT32 pc)
{
	if (jit_known(RS)) {
		UINT32 address = (UINT32)J.value[RS] + SIMM;
		FPTR base = DIRECT(address);

		if (!base) {
			jit_side_exit(sljit_emit_jump(JC, SLJIT_JUMP), pc);
			return 0;
		}
		if (jit_is_quad(op))
			address &= ~0xf;
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)(base + address));
		return 1;
	}

	if (SIMM)
		sljit_emit_op2(JC, SLJIT_ADD32, SLJIT_R0, 0, JGPR(RS), SLJIT_IMM, SIMM);
	else
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, JGPR(RS));
	if (jit_is_quad(op))
		sljit_emit_op2(JC, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, ~0xf);
	sljit_emit_op1(JC, SLJIT_MOV_U32, SLJIT_R0, 0, SLJIT_R0, 0);
	sljit_emit_op2(JC, SLJIT_LSHR, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, 20);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R1, 0, SLJIT_MEM2(JPAGE, SLJIT_R1), 3);
	jit_side_exit(sljit_emit_cmp(JC, SLJIT_EQUAL, SLJIT_R1, 0, SLJIT_IMM, 0), pc);
	sljit_emit_op2(JC, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);

	return 1;
}

static void jit_load(int t, sljit_s32 kind, sljit_s32 host)
{
	/* the result isn't used, but the address was checked */
	if (!t)
		return;
	sljit_emit_op1(JC, kind, SLJIT_R0, 0, SLJIT_MEM1(host), 0);
	jit_set(t);
}

static void jit_store(int t, sljit_s32 kind, sljit_s32 host)
{
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, JSRC(t));
	sljit_emit_op1(JC, kind, SLJIT_MEM1(host), 0, SLJIT_R0, 0);
}

/**
 * Access the memory at the host address.
 */
static void jit_access(UINT32 op, sljit_s32 host)
{
	int t = RT;

	switch (op >> 26) {
	case 0x1a : jit_call(ldl, op); jit_forget(t); break;
	case 0x1b : jit_call(ldr, op); jit_forget(t); break;
	case 0x22 : jit_call(lwl, op); jit_forget(t); break;
	case 0x26 : jit_call(lwr, op); jit_forget(t); break;
	case 0x2a : jit_call(swl, op); break;
	case 0x2c : jit_call(sdl, op); break;
	case 0x2d : jit_call(sdr, op); break;
	case 0x2e : jit_call(swr, op); break;
	case 0x1e : /* LQ */
		if (!t)
			break;
		jit_load_quad(SLJIT_VR0, SLJIT_MEM1(host), 0);
		jit_store_quad(SLJIT_VR0, JGPR(t));
		jit_forget(t);
		break;
	case 0x1f : /* SQ */
		jit_load_quad(SLJIT_VR0, JGPR(t));
		jit_store_quad(SLJIT_VR0, SLJIT_MEM1(host), 0);
		break;
	case 0x20 : jit_load(t, SLJIT_MOV_S8, host); break; /* LB */
	case 0x21 : jit_load(t, SLJIT_MOV_S16, host); break; /* LH */
	case 0x23 : jit_load(t, SLJIT_MOV_S32, host); break; /* LW */
	case 0x24 : jit_load(t, SLJIT_MOV_U8, host); break; /* LBU */
	case 0x25 : jit_load(t, SLJIT_MOV_U16, host); break; /* LHU */
	case 0x27 : jit_load(t, SLJIT_MOV_U32, host); break; /* LWU */
	case 0x37 : jit_load(t, SLJIT_MOV, host); break; /* LD */
	case 0x28 : jit_store(t, SLJIT_MOV_U8, host); break; /* SB */
	case 0x29 : jit_store(t, SLJIT_MOV_U16, host); break; /* SH */
	case 0x2b : jit_store(t, SLJIT_MOV_U32, host); break; /* SW */
	case 0x3f : jit_store(t, SLJIT_MOV, host); break; /* SD */
	case 0x31 : /* LWC1 */
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(host), 0);
		sljit_emit_op1(JC, SLJIT_MOV32, JFPR(t), SLJIT_R0, 0);
		J.clean &= ~(1U << t);
		break;
	case 0x39 : /* SWC1 */
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R0, 0, JFPR(t));
		sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM1(host), 0, SLJIT_R0, 0);
		break;
	case 0x36 : /* LQC2 */
		if (!t)
			break;
		jit_load_quad(SLJIT_VR0, SLJIT_MEM1(host), 0);
		jit_store_quad(SLJIT_VR0, SLJIT_MEM0(), (sljit_sw) & config.cop2_vf[t]);
		break;
	case 0x3e : /* SQC2 */
		jit_load_quad(SLJIT_VR0, SLJIT_MEM0(), (sljit_sw) & config.cop2_vf[t]);
		jit_store_quad(SLJIT_VR0, SLJIT_MEM1(host), 0);
		break;
	}
}

/**
 * Two instructions accessing the two parts of an unaligned doubleword. Return the
 * aligned instruction equivalent to both, or 0.
 */
static UINT32 jit_fuse(UINT32 op, UINT32 next)
{
	UINT32 low, high;

	/* same registers, and opposite sides */
	if ((op ^ next) & 0x03ff0000)
		return 0;
	if (op >> 26 == 0x1b || op >> 26 == 0x2d) {
		low = op;
		high = next;
	} else {
		low = next;
		high = op;
	}
	if ((INT16)high != (INT16)low + 7)
		return 0;
	if (low >> 26 == 0x1b && high >> 26 == 0x1a && RT != RS && RT)
		return (0x37U << 26) | (low & 0x03ffffff);
	if (low >> 26 == 0x2d && high >> 26 == 0x2c)
		return (0x3fU << 26) | (low & 0x03ffffff);

	return 0;
}

/*
 * Branches.
 */

static int jit_is_likely(UINT32 op)
{
	switch (op >> 26) {
	case 0x01 :
	case 0x11 :
		return (RT & 2) != 0;
	case 0x14 : case 0x15 : case 0x16 : case 0x17 :
		return 1;
	}

	return 0;
}

static int jit_is_conditional(UINT32 op)
{
	switch (op >> 26) {
	case 0x00 : case 0x02 : case 0x03 :
		return 0;
	case 0x04 : case 0x14 :
		return RS != RT;
	}

	return 1;
}

static int jit_link(UINT32 op)
{
	switch (op >> 26) {
	case 0x00 : return (op & 1) ? RD : 0;
	case 0x01 : return (RT & 0x10) ? 31 : 0;
	case 0x03 : return 31;
	}

	return 0;
}

/**
 * Check if the delay slot can be executed before evaluating the condition.
 */
static int jit_slot_first(UINT32 op, UINT32 slot)
{
	int target = jit_target(slot);

	switch (op >> 26) {
	case 0x00 :
		return !target || target != RS;
	case 0x02 :
	case 0x03 :
		return 1;
	case 0x11 :
		/* without comparisons */
		return slot >> 26 != 0x11;
	case 0x04 : case 0x05 : case 0x14 : case 0x15 :
		return !target || (target != RS && target != RT);
	}

	return !target || target != RS;
}

/**
 * Jump if the branch is not taken.
 */
static struct sljit_jump* jit_not_taken(UINT32 op)
{
	switch (op >> 26) {
	case 0x01 :
		return sljit_emit_cmp(JC, (RT & 1) ? SLJIT_SIG_LESS : SLJIT_SIG_GREATER_EQUAL, JSRC(RS), SLJIT_IMM, 0);
	case 0x04 : case 0x05 : case 0x14 : case 0x15 :
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, JSRC(RS));
		return sljit_emit_cmp(JC, ((op >> 26) & 1) ? SLJIT_EQUAL : SLJIT_NOT_EQUAL, SLJIT_R0, 0, JSRC(RT));
	case 0x06 : case 0x16 :
		return sljit_emit_cmp(JC, SLJIT_SIG_GREATER, JSRC(RS), SLJIT_IMM, 0);
	case 0x07 : case 0x17 :
		return sljit_emit_cmp(JC, SLJIT_SIG_LESS_EQUAL, JSRC(RS), SLJIT_IMM, 0);
	default : /* BC1 */
		sljit_emit_op2u(JC, SLJIT_AND32 | SLJIT_SET_Z, JMEM(fcr31), SLJIT_IMM, R5900_FCR31_C);
		return sljit_emit_jump(JC, (RT & 1) ? SLJIT_ZERO : SLJIT_NOT_ZERO);
	}
}

/**
 * Continue at another address. If src is SLJIT_IMM the target is known.
 */
static void jit_leave(sljit_s32 src, sljit_sw srcw, int cycles)
{
	struct sljit_jump* miss;

	if (src != SLJIT_IMM) {
		sljit_emit_op2(JC, SLJIT_SUB32, JCOUNT, 0, JCOUNT, 0, SLJIT_IMM, cycles);
		if (src != SLJIT_R0)
			sljit_emit_op1(JC, SLJIT_MOV_U32, SLJIT_R0, 0, src, srcw);
		sljit_set_target(sljit_emit_jump(JC, SLJIT_JUMP), jit_exit_chain);
		return;
	}

	if ((UINT32)srcw == J.pc && J.idle) {
		/* it changes nothing until the next interrupt */
		sljit_emit_op1(JC, SLJIT_MOV32, JCOUNT, 0, SLJIT_IMM, 0);
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, srcw);
		sljit_set_target(sljit_emit_jump(JC, SLJIT_JUMP), jit_exit_short);
		return;
	}

	sljit_emit_op2(JC, SLJIT_SUB32, JCOUNT, 0, JCOUNT, 0, SLJIT_IMM, cycles);
	if ((UINT32)srcw == J.pc) {
		sljit_set_label(sljit_emit_jump(JC, SLJIT_JUMP), J.start);
		return;
	}

	if ((UINT32)srcw < JIT_CODE_LIMIT) {
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R1, 0, SLJIT_MEM1(JENTRY), ((UINT32)srcw >> 2) * sizeof(void*));
		miss = sljit_emit_cmp(JC, SLJIT_EQUAL, SLJIT_R1, 0, SLJIT_IMM, 0);
		sljit_emit_ijump(JC, SLJIT_JUMP, SLJIT_R1, 0);
		sljit_set_label(miss, sljit_emit_label(JC));
	}
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, srcw);
	sljit_set_target(sljit_emit_jump(JC, SLJIT_JUMP), jit_exit_chain);
}

static UINT32 jit_branch_target(UINT32 op, UINT32 pc)
{
	if (op >> 26 == 0x02 || op >> 26 == 0x03)
		return ((pc + 4) & 0xf0000000) | ((op & 0x03ffffff) << 2);

	return pc + 4 + ((INT32)SIMM << 2);
}

static int jit_slot_supported(UINT32 op, UINT32 slot)
{
	int kind = jit_classify(slot);
	int link = jit_link(op);

	if (kind != JIT_SIMPLE && kind != JIT_MEMORY)
		return 0;
	/* the address of the delay slot is checked before the link */
	if (kind == JIT_MEMORY && link && (int)((slot >> 21) & 31) == link)
		return 0;

	return 1;
}

static void jit_slot(UINT32 slot, sljit_s32 host)
{
	if (jit_classify(slot) == JIT_MEMORY)
		jit_access(slot, host);
	else
		jit_simple(slot);
}

/**
 * Branch with the delay slot. Return 0 if the block ends here.
 */
static int jit_branch(UINT32 op, UINT32 slot, UINT32 pc)
{
	int memory = jit_classify(slot) == JIT_MEMORY;
	int link = jit_link(op);
	int conditional = jit_is_conditional(op);
	UINT32 target = jit_branch_target(op, pc);
	struct sljit_jump* skip;
	sljit_s32 host = SLJIT_R1;

	/* if the memory isn't accessible the whole branch is interpreted */
	if (memory) {
		if (!jit_address(slot, pc))
			return 0;
		if (!jit_slot_first(op, slot) || jit_is_likely(op) || link) {
			sljit_emit_op1(JC, SLJIT_MOV, JTEMP2, 0, SLJIT_R1, 0);
			host = JTEMP2;
		}
	}

	if (op >> 26 == 0) {
		/* the target is read before writing the link */
		int first = jit_slot_first(op, slot) && link != (int)RS;
		if (!first)
			sljit_emit_op1(JC, SLJIT_MOV_U32, JTEMP, 0, JSRC32(RS));
		if (link)
			jit_set_constant(link, (INT64)(UINT64)(pc + 8));
		jit_slot(slot, host);
		if (first)
			jit_leave(JSRC32(RS), J.cycles + 2);
		else
			jit_leave(JTEMP, 0, J.cycles + 2);
		return 0;
	}

	if (!conditional) {
		if (link)
			jit_set_constant(link, (INT64)(UINT64)(pc + 8));
		jit_slot(slot, host);
		jit_leave(SLJIT_IMM, target, J.cycles + 2);
		return 0;
	}

	if (jit_is_likely(op)) {
		UINT32 known, clean;
		int clean_acc;

		if (link) {
			sljit_emit_op1(JC, SLJIT_MOV, JTEMP, 0, JSRC(RS));
			jit_set_constant(link, (INT64)(UINT64)(pc + 8));
			skip = sljit_emit_cmp(JC, (RT & 1) ? SLJIT_SIG_LESS : SLJIT_SIG_GREATER_EQUAL, JTEMP, 0, SLJIT_IMM, 0);
		} else {
			skip = jit_not_taken(op);
		}
		/* the delay slot is not executed in the other path */
		known = J.known;
		clean = J.clean;
		clean_acc = J.clean_acc;
		jit_slot(slot, host);
		jit_leave(SLJIT_IMM, target, J.cycles + 2);
		sljit_set_label(skip, sljit_emit_label(JC));
		if (jit_target(slot) && ((known >> jit_target(slot)) & 1) && ((J.known >> jit_target(slot)) & 1))
			known &= ~(1U << jit_target(slot)); /* the value was replaced */
		J.known = known;
		J.clean = clean;
		J.clean_acc = clean_acc;
		J.cycles += 1;
		return 1;
	}

	if (link || !jit_slot_first(op, slot)) {
		skip = jit_not_taken(op);
		sljit_emit_op1(JC, SLJIT_MOV, JTEMP, 0, SLJIT_IMM, 1);
		{
			struct sljit_jump* taken = sljit_emit_jump(JC, SLJIT_JUMP);
			sljit_set_label(skip, sljit_emit_label(JC));
			sljit_emit_op1(JC, SLJIT_MOV, JTEMP, 0, SLJIT_IMM, 0);
			sljit_set_label(taken, sljit_emit_label(JC));
		}
		if (link)
			jit_set_constant(link, (INT64)(UINT64)(pc + 8));
		jit_slot(slot, host);
		skip = sljit_emit_cmp(JC, SLJIT_EQUAL, JTEMP, 0, SLJIT_IMM, 0);
	} else {
		jit_slot(slot, host);
		skip = jit_not_taken(op);
	}
	jit_leave(SLJIT_IMM, target, J.cycles + 2);
	sljit_set_label(skip, sljit_emit_label(JC));
	J.cycles += 2;

	return 1;
}

/**
 * Check if the block is a loop waiting for a change in the memory. The memory read is
 * changed only by the interrupts and by the other devices, that run at the end of the
 * slice. It must be without writes, and without values passed from a repetition to the
 * next one.
 */
static int jit_is_idle(const UINT32* source, UINT32 pc, UINT32 count)
{
	UINT32 written = 0, read = 1, i;
	int branch = 0;

	if (count > 16)
		return 0;

	for (i = 0; i < count; ++i) {
		UINT32 op = source[i];
		UINT32 use, target;

		switch (op >> 26) {
		case 0x00 :
			switch (op & 0x3f) {
			case 0x00 : case 0x02 : case 0x03 : case 0x38 : case 0x3a : case 0x3b : case 0x3c : case 0x3e : case 0x3f :
				use = 1U << RT;
				break;
			case 0x20 : case 0x21 : case 0x22 : case 0x23 : case 0x24 : case 0x25 : case 0x26 : case 0x27 :
			case 0x2a : case 0x2b : case 0x2c : case 0x2d : case 0x2e : case 0x2f :
				use = (1U << RS) | (1U << RT);
				break;
			case 0x0f :
				use = 0;
				break;
			default :
				return 0;
			}
			target = RD;
			break;
		case 0x04 : case 0x05 : case 0x06 : case 0x07 :
			use = (1U << RS) | (1U << RT);
			target = 0;
			if (jit_branch_target(op, pc + i * 4) == pc)
				branch = 1;
			break;
		case 0x02 :
			use = 0;
			target = 0;
			if (jit_branch_target(op, pc + i * 4) == pc)
				branch = 1;
			break;
		case 0x08 : case 0x09 : case 0x0a : case 0x0b : case 0x0c : case 0x0d : case 0x0e : case 0x0f :
		case 0x18 : case 0x19 :
		case 0x20 : case 0x21 : case 0x23 : case 0x24 : case 0x25 : case 0x27 : case 0x37 :
			use = 1U << RS;
			target = RT;
			break;
		default :
			return 0;
		}
		read |= use & ~written;
		if (target)
			written |= 1U << target;
	}

	return branch && (read & written) == 0;
}

/**
 * Find the length of the block.
 */
static UINT32 jit_scan(const UINT32* source, UINT32 max)
{
	UINT32 count = 0;

	while (count < max) {
		UINT32 op = source[count];
		int kind = jit_classify(op);

		if (kind == JIT_NONE)
			break;
		if (kind == JIT_BRANCH) {
			if (count + 2 > max || !jit_slot_supported(op, source[count + 1]))
				break;
			count += 2;
			if (!jit_is_conditional(op))
				break;
		} else {
			++count;
		}
	}

	return count;
}

static void jit_flush(void)
{
	while (jit_list) {
		struct jit_block* block = jit_list;
		jit_list = block->next;
		jit_entry[block->pc >> 2] = 0;
		jit_index[block->pc >> 2] = 0;
		if (block->code)
			sljit_free_code(block->code, 0);
		free(block);
	}
	jit_active_count = 0;
	jit_space = 0;
}

/**
 * Put a block in the table.
 */
static void jit_activate(struct jit_block* block)
{
	if (jit_active_count == jit_active_max) {
		jit_active_max = jit_active_max ? jit_active_max * 2 : 4096;
		jit_active = realloc(jit_active, jit_active_max * sizeof(jit_active[0]));
	}
	jit_active[jit_active_count++] = block;
	block->active = 1;
	jit_entry[block->pc >> 2] = block->entry;
}

static void jit_generate(struct jit_block* block)
{
	struct sljit_label* entry;
	struct sljit_jump* jump;
	UINT32 i;
	int open = 1;

	J.C = sljit_create_compiler(0);
	J.pc = block->pc;
	J.cycles = 0;
	J.slow_count = 0;
	J.side_count = 0;
	J.known = 1; /* the register 0 */
	J.value[0] = 0;
	J.clean = 0;
	J.clean_acc = 0;
	J.idle = jit_is_idle(block->source, block->pc, block->count);

	sljit_set_context(JC, 0, SLJIT_ARGS1(32, P_R), JIT_CONTEXT_REG);
	entry = sljit_emit_label(JC);
	J.start = entry;
	jump = sljit_emit_cmp(JC, SLJIT_SIG_GREATER_EQUAL | SLJIT_32, JCOUNT, 0, SLJIT_IMM, block->count);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, block->pc);
	sljit_set_target(sljit_emit_jump(JC, SLJIT_JUMP), jit_exit_short);
	sljit_set_label(jump, sljit_emit_label(JC));

	for (i = 0; i < block->count && open; ++i) {
		UINT32 op = block->source[i];
		UINT32 pc = block->pc + i * 4;

		switch (jit_classify(op)) {
		case JIT_BRANCH :
			open = jit_branch(op, block->source[i + 1], pc);
			++i;
			break;
		case JIT_MEMORY :
		{
			UINT32 fused = i + 1 < block->count ? jit_fuse(op, block->source[i + 1]) : 0;
			if (fused)
				op = fused;
			open = jit_address(op, pc);
			if (!open)
				break;
			jit_access(op, SLJIT_R1);
			++J.cycles;
			if (fused) {
				++J.cycles;
				++i;
			}
			break;
		}
		default :
			jit_simple(op);
			++J.cycles;
			break;
		}
	}

	if (open)
		jit_leave(SLJIT_IMM, block->pc + block->count * 4, J.cycles);

	for (i = 0; i < (UINT32)J.slow_count; ++i) {
		struct jit_slow* slow = &J.slow[i];
		struct sljit_label* label;
		int j;
		if (!slow->count)
			continue;
		label = sljit_emit_label(JC);
		for (j = 0; j < slow->count; ++j)
			sljit_set_label(slow->jump[j], label);
		jit_call(jit_cop1_call, slow->op);
		sljit_set_label(sljit_emit_jump(JC, SLJIT_JUMP), slow->back);
	}

	for (i = 0; i < (UINT32)J.side_count; ++i) {
		struct jit_side* side = &J.side[i];
		sljit_set_label(side->jump, sljit_emit_label(JC));
		if (side->cycles)
			sljit_emit_op2(JC, SLJIT_SUB32, JCOUNT, 0, JCOUNT, 0, SLJIT_IMM, side->cycles);
		sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, side->pc);
		sljit_set_target(sljit_emit_jump(JC, SLJIT_JUMP), jit_exit_interpret);
	}

	block->code = sljit_generate_code(JC, 0, 0);
	if (block->code) {
		block->entry = (void*)sljit_get_label_addr(entry);
		jit_space += sljit_get_generated_code_size(JC);
	} else {
		logerror("r5900: Failed to translate %08x, error %d\n", block->pc, sljit_get_compiler_error(JC));
	}
	sljit_free_compiler(JC);
}

/**
 * Translate the code at the address, if possible. Return if there is a block.
 */
static int jit_translate(UINT32 pc)
{
	struct jit_block* block;
	const UINT32* source;
	UINT32 count, max;
	FPTR base;

	if (pc >= JIT_CODE_LIMIT || (pc & 3))
		return 0;
	base = DIRECT(pc);
	if (!base)
		return 0;
	source = (const UINT32*)(base + pc);

	block = jit_index[pc >> 2];
	if (block) {
		if (block->active)
			return block->code != 0;
		/* disabled by a flush of the instruction cache */
		if (memcmp(block->source, source, (block->count ? block->count : 1) * 4) == 0) {
			jit_activate(block);
			return block->code != 0;
		}
		/* the old one stays in the list, to be released later */
	}

	if (jit_space >= JIT_SPACE_MAX)
		jit_flush();

	/* the block has to be in a single entry of the direct access table */
	max = (0x100000 - (pc & 0xfffff)) / 4;
	if (max > JIT_BLOCK_MAX)
		max = JIT_BLOCK_MAX;

	count = jit_scan(source, max);
	block = calloc(1, sizeof(struct jit_block) + count * 4);
	block->pc = pc;
	block->count = count;
	memcpy(block->source, source, (count ? count : 1) * 4);
	block->next = jit_list;
	jit_list = block;
	jit_index[pc >> 2] = block;

	if (count)
		jit_generate(block);
	jit_activate(block);

	return block->code != 0;
}

/**
 * Disable all the blocks.
 */
static void jit_invalidate(void)
{
	UINT32 i;

	for (i = 0; i < jit_active_count; ++i) {
		jit_active[i]->active = 0;
		jit_entry[jit_active[i]->pc >> 2] = 0;
	}
	jit_active_count = 0;
}

/**
 * Create the function that starts the blocks, and their common exits.
 */
static int jit_build_common(void)
{
	struct sljit_label* chain, * interpret, * tiny;
	struct sljit_jump* miss[2], * done[2];
	int i;

	J.C = sljit_create_compiler(0);

	sljit_emit_enter(JC, 0, SLJIT_ARGS1(32, P_R), JIT_CONTEXT_REG);
	sljit_emit_op1(JC, SLJIT_MOV, JSTATE, 0, SLJIT_IMM, (sljit_sw) & r5900);
	sljit_emit_op1(JC, SLJIT_MOV, JPAGE, 0, SLJIT_IMM, (sljit_sw)page_table);
	sljit_emit_op1(JC, SLJIT_MOV, JENTRY, 0, SLJIT_IMM, (sljit_sw)jit_entry);
	sljit_emit_op1(JC, SLJIT_MOV32, JCOUNT, 0, SLJIT_MEM0(), (sljit_sw) & r5900_icount);
	sljit_emit_ijump(JC, SLJIT_JUMP, SLJIT_R0, 0);

	chain = sljit_emit_label(JC);
	miss[0] = sljit_emit_cmp(JC, SLJIT_GREATER_EQUAL, SLJIT_R0, 0, SLJIT_IMM, JIT_CODE_LIMIT);
	sljit_emit_op2(JC, SLJIT_LSHR, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, 2);
	sljit_emit_op1(JC, SLJIT_MOV, SLJIT_R1, 0, SLJIT_MEM2(JENTRY, SLJIT_R1), 3);
	miss[1] = sljit_emit_cmp(JC, SLJIT_EQUAL, SLJIT_R1, 0, SLJIT_IMM, 0);
	sljit_emit_ijump(JC, SLJIT_JUMP, SLJIT_R1, 0);
	for (i = 0; i < 2; ++i)
		sljit_set_label(miss[i], sljit_emit_label(JC));
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, JIT_EXIT_MISS);
	done[0] = sljit_emit_jump(JC, SLJIT_JUMP);

	interpret = sljit_emit_label(JC);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, JIT_EXIT_INTERPRET);
	done[1] = sljit_emit_jump(JC, SLJIT_JUMP);

	tiny = sljit_emit_label(JC);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, JIT_EXIT_SHORT);

	for (i = 0; i < 2; ++i)
		sljit_set_label(done[i], sljit_emit_label(JC));
	sljit_emit_op1(JC, SLJIT_MOV32, JMEM(pc), SLJIT_R0, 0);
	sljit_emit_op2(JC, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 4);
	sljit_emit_op1(JC, SLJIT_MOV32, JMEM(npc), SLJIT_R0, 0);
	sljit_emit_op1(JC, SLJIT_MOV32, SLJIT_MEM0(), (sljit_sw) & r5900_icount, JCOUNT, 0);
	sljit_emit_return(JC, SLJIT_MOV32, SLJIT_R1, 0);

	jit_common = sljit_generate_code(JC, 0, 0);
	if (jit_common) {
		jit_enter = (UINT32(SLJIT_FUNC*)(void*)) jit_common;
		jit_exit_chain = sljit_get_label_addr(chain);
		jit_exit_interpret = sljit_get_label_addr(interpret);
		jit_exit_short = sljit_get_label_addr(tiny);
	}
	sljit_free_compiler(JC);

	return jit_common != 0;
}

/**
 * Check if the host has all the instructions needed.
 */
static int jit_available(void)
{
	return sljit_has_cpu_feature(SLJIT_HAS_FPU) && sljit_has_cpu_feature(SLJIT_HAS_SIMD);
}

static void jit_exit(void)
{
	if (!jit_enabled)
		return;
	jit_flush();
	sljit_free_code(jit_common, 0);
	free(jit_entry);
	free(jit_index);
	free(jit_active);
	jit_common = 0;
	jit_entry = 0;
	jit_index = 0;
	jit_active = 0;
	jit_active_max = 0;
	jit_enabled = 0;
}

static void jit_init(void)
{
	jit_enabled = 0;
	if (!options.jit || !jit_available())
		return;

	/* the tables are large, but only the pages really used are allocated */
	jit_entry = calloc(JIT_CODE_LIMIT / 4, sizeof(jit_entry[0]));
	jit_index = calloc(JIT_CODE_LIMIT / 4, sizeof(jit_index[0]));
	if (!jit_entry || !jit_index || !jit_build_common()) {
		free(jit_entry);
		free(jit_index);
		jit_entry = 0;
		jit_index = 0;
		return;
	}
	jit_enabled = 1;

	/* a loaded state replaces the code */
	state_save_register_func_postload(jit_invalidate);
}

/**
 * Execute the translated code. Return how it ended.
 */
static inline int jit_execute(void)
{
	void* entry;

	if (r5900.pc >= JIT_CODE_LIMIT)
		return JIT_EXIT_INTERPRET;

	entry = jit_entry[r5900.pc >> 2];
	if (!entry) {
		if (!jit_translate(r5900.pc))
			return JIT_EXIT_INTERPRET;
		entry = jit_entry[r5900.pc >> 2];
	}

	return jit_enter(entry);
}

#else

#define JIT_SUPPORTED 0

static void jit_invalidate(void)
{
}

static void jit_init(void)
{
}

static void jit_exit(void)
{
}

#endif

