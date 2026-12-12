// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/* SLJIT recompiler for the SH7091. */

#if SLJIT_MAME_SUPPORTED

#define JIT_MAX_BLOCK 32
#define JIT_RECENT_SIZE (1 << 10)
#define JIT_CODE_BUDGET (32 * 1024 * 1024)
#define JIT_DIV_WORDS (1 + 32 * 2)

enum {
	JIT_IDLE_BRA = 1,
	JIT_IDLE_POLL,
	JIT_IDLE_RETRY,
	JIT_DIVISION
};

struct jit_block {
	void* code;
	UINT32 pc;
	UINT32 code_bytes;
	UINT16 len;
	UINT8 valid;
	UINT8 words;
	UINT8 idle;
	UINT16 op[JIT_MAX_BLOCK];
};

static size_t jit_code_bytes;

#define JIT_TABLE_SIZE (1 << 16)
#define JIT_CACHE_WAYS 4
#define JIT_CACHE_NAME "sh4"
#define JIT_CACHE_PC_SHIFT 1
#define JIT_CACHE_XOR_SHIFT 17
#define JIT_CACHE_INVALIDATE 1
#define JIT_CACHE_ON_CODE_FREE(block) (jit_code_bytes -= (block)->code_bytes)
#include "../jitcache.h"

typedef void (SLJIT_FUNC* jit_func)(void);

static struct jit_cache jit_blocks;
static struct jit_block* jit_recent[JIT_RECENT_SIZE];
static UINT32 jit_ram_start, jit_ram_end, jit_ram_mirror;
static const struct jit_block* jit_active;
static int jit_retry_attempted;

#define JMEM(field) SLJIT_MEM1(SLJIT_S0), (sljit_sw)offsetof(struct sh4_state, field)
#define JREG_OFFSET(n) ((sljit_sw)(offsetof(struct sh4_state, r) + (n) * sizeof(UINT32)))
#define JR(n) SLJIT_MEM1(SLJIT_S0), JREG_OFFSET(n)
#define JSRREG JMEM(sr)
#define JPR JMEM(pr)
#define JGBR JMEM(gbr)
#define JVBR JMEM(vbr)
#define JMACH JMEM(mach)
#define JMACL JMEM(macl)
#define JICOUNT SLJIT_S1, 0
#define SR_T T
#define SR_M M
#define SR_Q Q
#include "../sh_jit_alu.h"

static void sh4_jit_init(void)
{
	if (options.jit && !jit_blocks.table)
		jit_cache_init(&jit_blocks);
}

static void sh4_jit_prepare(void)
{
	jit_retry_attempted = 0;
	/* A cached block refers to offsets in the current fast RAM layout. */
	if (jit_ram_start != sh4.fastram_start || jit_ram_end != sh4.fastram_end || jit_ram_mirror != sh4.fastram_mirror) {
		jit_ram_start = sh4.fastram_start;
		jit_ram_end = sh4.fastram_end;
		jit_ram_mirror = sh4.fastram_mirror;
		jit_cache_clear(&jit_blocks);
	}
}

static void sh4_jit_exit(void)
{
	memset(jit_recent, 0, sizeof(jit_recent));
	jit_cache_clear(&jit_blocks);
	jit_cache_exit(&jit_blocks);
}

/* Control transfers terminate a block, with their delay slot when supported. */
static int jit_ends_block(UINT16 op)
{
	switch (op >> 12) {
	case 0 :
		switch (op & 0xff) {
		case 0x03 : case 0x23 : case 0x0b : case 0x1b : case 0x2b :
			return 1;
		}
		return 0;
	case 4 :
		return (op & 0xff) == 0x0b || (op & 0xff) == 0x2b;
	case 8 :
		return (op & 0x0900) == 0x0900;
	case 10 :
	case 11 :
		return 1;
	case 12 :
		return (op & 0xf00) == 0x300;
	}
	return 0;
}

static int jit_is_alu(UINT16 op)
{
	switch (op >> 12) {
	case 0 :
		switch (op & 0xff) {
		case 0x02 : case 0x08 : case 0x09 : case 0x0a : case 0x12 : case 0x18 :
		case 0x19 : case 0x1a : case 0x22 : case 0x28 : case 0x29 : case 0x2a :
			return 1;
		}
		return 0;
	case 2 :
		return (op & 15) >= 8 && (op & 15) != 12;
	case 3 :
		switch (op & 15) {
		case 0 : case 2 : case 3 : case 6 : case 7 : case 8 : case 12 :
			return 1;
		case 4 :
			/* The interpreter reads the shifted dividend as divisor when Rm is Rn. */
			return ((op >> 4) & 15) != ((op >> 8) & 15);
		}
		return 0;
	case 4 :
		if ((op & 15) == 12 || (op & 15) == 13)
			return 1;
		switch (op & 0xff) {
		case 0x00 : case 0x01 : case 0x04 : case 0x05 : case 0x08 : case 0x09 :
		case 0x0a : case 0x10 : case 0x11 : case 0x15 : case 0x18 : case 0x19 :
		case 0x1a : case 0x1e : case 0x20 : case 0x21 : case 0x24 : case 0x25 :
		case 0x28 : case 0x29 : case 0x2a : case 0x2e :
			return 1;
		}
		return 0;
	case 6 :
		return (op & 15) == 3 || ((op & 15) >= 7 && (op & 15) != 10);
	case 7 :
	case 14 :
		return 1;
	case 8 :
		return (op & 0xf00) == 0x800;
	case 12 :
		return (op & 0xc00) == 0x800;
	}
	return 0;
}

static sljit_u32 SLJIT_FUNC sh4_jit_step(sljit_u32 op, sljit_u32 pc)
{
	jit_check_code = 0;
	sh4.ppc = pc;
	sh4.pc = pc + 2;
	sh4_execute_opcode((UINT16)op);

	/* MMIO and DMA can change the next instruction while the block runs. */
	return sh4.sh4_icount <= 0 || sh4.pc != pc + 2 || sh4.delay
		|| (jit_check_code && memcmp(jit_source, jit_active->op, jit_source_bytes));
}

static int jit_emit_literal(struct sljit_compiler* C, UINT16 op, UINT32 pc)
{
	int size = (op >> 12) == 9 ? 2 : 4;
	UINT32 ea = ((pc + 4) & ~(UINT32)(size - 1)) + (op & 0xff) * size;
	UINT8* ram = sh4_ram_address(sh4_bus_address(ea));
	int rn = (op >> 8) & 15;

	if (!ram)
		return 0;

	sljit_emit_op1(C, SLJIT_MOV32, JMEM(ea), SLJIT_IMM, (sljit_s32)ea);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R0, 0, JMEM(fastram));
	sljit_emit_op1(C, size == 2 ? SLJIT_MOV32_S16 : SLJIT_MOV32,
		SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R0), ram - sh4.fastram);
	sljit_emit_op1(C, SLJIT_MOV32, JR(rn), SLJIT_R0, 0);
	return 1;
}

static void jit_emit_position(struct sljit_compiler* C, UINT32 pc)
{
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(pc), SLJIT_IMM, (sljit_s32)pc);
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(ppc), SLJIT_IMM, (sljit_s32)(pc - 2));
}

static void jit_emit_return(struct sljit_compiler* C)
{
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(sh4_icount), JICOUNT);
	sljit_emit_return_void(C);
}

static struct sljit_jump* jit_emit_helper(struct sljit_compiler* C, UINT16 op, UINT32 addr)
{
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, op);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, (sljit_s32)addr);
	/* C memory handlers can inspect or shorten the CPU timeslice. */
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(sh4_icount), JICOUNT);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(32, 32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(sh4_jit_step));
	sljit_emit_op1(C, SLJIT_MOV32, JICOUNT, JMEM(sh4_icount));
	return sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0);
}

static int jit_move_size(UINT16 op)
{
	unsigned low = op & 15, sub = (op >> 8) & 15;
	switch (op >> 12) {
	case 1 :
	case 5 :
		return 4;
	case 0 :
		if ((op & 0xff) == 0xc3)
			return 4;
		if ((low & 7) >= 4 && (low & 7) <= 6)
			return 1 << ((low & 7) - 4);
		break;
	case 4 :
		if ((op & 0xff) == 0x22 || (op & 0xff) == 0x26)
			return 4;
		break;
	case 2 :
	case 6 :
		if ((low & 3) < 3 && low < 8)
			return 1 << (low & 3);
		break;
	case 8 :
		if ((sub & 0xa) == 0)
			return 1 << (sub & 1);
		break;
	case 12 :
		if (sub < 8 && (sub & 3) < 3)
			return 1 << (sub & 3);
		break;
	case 15 :
		if (low >= 6 && low <= 11)
			return 4;
		break;
	}
	return 0;
}

struct jit_ram_move {
	sljit_sw reg;
	sljit_sw base;
	int disp;
	int size;
	int indexed;
	int store;
	int update;
	int update_ea;
};

static unsigned jit_emit_ram_move(struct sljit_compiler* C, const struct jit_ram_move* move,
	UINT32 code_start, unsigned code_bytes, struct sljit_jump** fallback)
{
	int size = move->size;
	int alignment = MIN(size, 4);
	unsigned count = 0;

	if (move->indexed)
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->base, JR(0));
	else
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->base, SLJIT_IMM, move->disp);

	fallback[count++] = sljit_emit_cmp(C, SLJIT_GREATER_EQUAL | SLJIT_32,
			SLJIT_R0, 0, SLJIT_IMM, (sljit_s32)0xe0000000U);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R0, 0,
		SLJIT_IMM, AM & ~sh4.fastram_mirror & ~(alignment - 1));
	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, sh4.fastram_start);
	fallback[count++] = sljit_emit_cmp(C, SLJIT_GREATER | SLJIT_32, SLJIT_R1, 0,
			SLJIT_IMM, sh4.fastram_end - sh4.fastram_start - (size - alignment));

	if (move->store) {
		/* Cover both words of an FMOV pair when checking the executing block. */
		UINT32 start = (code_start & ~3U) - (size - alignment);
		sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R2, 0, SLJIT_R1, 0, SLJIT_IMM, start);
		fallback[count++] = sljit_emit_cmp(C, SLJIT_LESS | SLJIT_32, SLJIT_R2, 0,
				SLJIT_IMM, code_bytes + code_start - start);
	}
	if (move->update_ea)
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(ea), SLJIT_R0, 0);

	sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R1, 0, SLJIT_R1, 0);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R2, 0, JMEM(fastram));
	if (size == 8)
		sljit_emit_op2(C, SLJIT_ADD, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_R1, 0);
	if (move->store) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->reg);
		if (size == 8) {
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R2), 0, SLJIT_R0, 0);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->reg + 4);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R2), 4, SLJIT_R0, 0);
		} else
			sljit_emit_op1(C, size == 1 ? SLJIT_MOV_U8 : size == 2 ? SLJIT_MOV_U16 : SLJIT_MOV32,
				SLJIT_MEM2(SLJIT_R2, SLJIT_R1), 0, SLJIT_R0, 0);
	} else if (size == 8) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R2), 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), move->reg, SLJIT_R0, 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R2), 4);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), move->reg + 4, SLJIT_R0, 0);
	} else {
		sljit_emit_op1(C, size == 1 ? SLJIT_MOV32_S8 : size == 2 ? SLJIT_MOV32_S16 : SLJIT_MOV32,
			SLJIT_R0, 0, SLJIT_MEM2(SLJIT_R2, SLJIT_R1), 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), move->reg, SLJIT_R0, 0);
	}
	if (move->update)
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_MEM1(SLJIT_S0), move->base, SLJIT_MEM1(SLJIT_S0), move->base, SLJIT_IMM, move->update);
	return count;
}

static void jit_emit_move(struct sljit_compiler* C, UINT16 op, UINT32 addr, int size,
	UINT32 code_start, unsigned code_bytes, struct sljit_jump** exhausted, struct sljit_jump** stopped)
{
	unsigned group = op >> 12, low = op & 15;
	int n = (op >> 8) & 15, m = (op >> 4) & 15;
	struct jit_ram_move move;
	struct sljit_jump* fallback[7], * done;
	struct sljit_label* slow;
	unsigned count = 0;

	if (group == 15) {
		int fr;
		struct sljit_jump* pairs, * scalar_done;

		move.store = low == 7 || low == 10 || low == 11;
		move.indexed = low == 6 || low == 7;
		move.base = JREG_OFFSET(move.store ? n : m);
		move.update_ea = 1;
		fr = move.store ? m : n;

		/* PR changes bank and word order in the interpreter. Keep that mode in C. */
		fallback[count++] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, JMEM(fpu_pr), SLJIT_IMM, 0);
		pairs = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, JMEM(fpu_sz), SLJIT_IMM, 0);

		move.size = 4;
		move.disp = low == 11 ? -4 : 0;
		move.update = low == 9 ? 4 : move.disp;
		move.reg = offsetof(struct sh4_state, fr) + fr * sizeof(UINT32);
		count += jit_emit_ram_move(C, &move, code_start, code_bytes, fallback + count);
		scalar_done = sljit_emit_jump(C, SLJIT_JUMP);

		sljit_set_label(pairs, sljit_emit_label(C));
		move.size = 8;
		move.disp *= 2;
		move.update *= 2;
		move.reg = ((fr & 1) ? offsetof(struct sh4_state, xf) : offsetof(struct sh4_state, fr))
			+ (fr & 14) * sizeof(UINT32);
		count += jit_emit_ram_move(C, &move, code_start, code_bytes, fallback + count);
		sljit_set_label(scalar_done, sljit_emit_label(C));
	} else {
		unsigned sub = (op >> 8) & 15;
		int update = (group == 2 || group == 6) && (op & 4);

		move.size = size;
		move.indexed = 0;
		move.disp = 0;
		move.update = 0;
		move.update_ea = 1;
		move.reg = JREG_OFFSET(0);
		switch (group) {
		case 4 : /* STS.L PR,@-Rn / LDS.L @Rn+,PR */
			move.store = (op & 4) == 0;
			move.base = JREG_OFFSET(n);
			move.reg = offsetof(struct sh4_state, pr);
			move.disp = move.store ? -4 : 0;
			move.update = move.store ? -4 : 4;
			break;
		case 8 : /* MOV.B/W with a four-bit displacement */
			move.store = (sub & 4) == 0;
			move.base = JREG_OFFSET(m);
			move.disp = low * size;
			break;
		case 12 : /* MOV.B/W/L with GBR displacement */
			move.store = (sub & 4) == 0;
			move.base = offsetof(struct sh4_state, gbr);
			move.disp = (op & 0xff) * size;
			break;
		default :
		{
			int movca = group == 0 && (op & 0xff) == 0xc3;
			move.store = group == 1 || group == 2 || (group == 0 && !(op & 8));
			move.base = JREG_OFFSET(move.store ? n : m);
			move.indexed = group == 0 && !movca;
			move.disp = group == 1 || group == 5 ? low * 4 : (move.store && update ? -size : 0);
			move.update = update ? (move.store ? -size : (n != m ? size : 0)) : 0;
			move.update_ea = !update;
			move.reg = JREG_OFFSET(movca ? 0 : (move.store ? m : n));
			break;
		}
		}
		count = jit_emit_ram_move(C, &move, code_start, code_bytes, fallback);
	}

	sljit_emit_op2(C, SLJIT_SUB32 | SLJIT_SET_Z, JICOUNT, JICOUNT, SLJIT_IMM, 1);
	*exhausted = sljit_emit_jump(C, SLJIT_ZERO);
	done = sljit_emit_jump(C, SLJIT_JUMP);
	slow = sljit_emit_label(C);
	for (unsigned i = 0; i < count; i++)
		sljit_set_label(fallback[i], slow);
	*stopped = jit_emit_helper(C, op, addr);
	sljit_set_label(done, sljit_emit_label(C));
}

static int jit_native_branch(UINT16 op)
{
	switch (op >> 12) {
	case 0 :
		return (op & 0xff) == 0x03 || (op & 0xff) == 0x23 || (op & 0xff) == 0x0b;
	case 4 :
		return (op & 0xff) == 0x0b || (op & 0xff) == 0x2b;
	case 8 :
		return (op & 0x0900) == 0x0900;
	case 10 :
	case 11 :
		return 1;
	}
	return 0;
}

static int jit_branch_delayed(UINT16 op)
{
	return (op >> 12) != 8 || (op & 0x0400);
}

static void jit_emit_branch(struct sljit_compiler* C, UINT16 op, UINT32 addr, int slot,
	UINT32 start, struct sljit_label** instruction)
{
	unsigned group = op >> 12, low = op & 0xff;
	int conditional = group == 8;
	int delayed = jit_branch_delayed(op);
	int direct = group >= 8;
	int relative = group == 0 && low != 0x0b;
	int cycles = !delayed ? 3 : group == 4 && low == 0x2b ? 1 : 2;
	int disp = conditional ? (INT8)op : (INT32)((UINT32)(op & 0xfff) << 20) >> 20;
	UINT32 target = addr + 4 + disp * 2;
	struct sljit_jump* fall_through = NULL;

	if (conditional) {
		sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, JSRREG, SLJIT_IMM, T);
		fall_through = sljit_emit_jump(C, (op & 0x0200) ? SLJIT_NOT_ZERO : SLJIT_ZERO);
	}

	jit_emit_position(C, addr + 2);
	if (direct) {
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(pc), SLJIT_IMM, (sljit_s32)target);
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(ea), SLJIT_IMM, (sljit_s32)target);
	} else {
		int rn = (op >> 8) & 15;
		if (relative)
			sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, JR(rn), SLJIT_IMM, (sljit_s32)(addr + 4));
		else if (group == 0)
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JPR);
		else
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JR(rn));
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(pc), SLJIT_R0, 0);
		if (!relative)
			sljit_emit_op1(C, SLJIT_MOV32, JMEM(ea), SLJIT_R0, 0);
	}
	if (group == 11 || (group == 4 && low == 0x0b) || (group == 0 && low == 0x03))
		sljit_emit_op1(C, SLJIT_MOV32, JPR, SLJIT_IMM, (sljit_s32)(addr + 4));
	if (delayed)
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(delay), SLJIT_IMM, (sljit_s32)(addr + 2));
	sljit_emit_op2(C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, cycles);
	if (slot >= 0) {
		struct sljit_jump* leave = sljit_emit_cmp(C, SLJIT_SIG_LESS_EQUAL | SLJIT_32,
				JICOUNT, SLJIT_IMM, 0);
		jit_emit_alu(C, slot, addr + 2);
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(delay), SLJIT_IMM, 0);
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(ppc), SLJIT_IMM, (sljit_s32)(addr + 2));
		sljit_emit_op2(C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, 1);
		sljit_set_label(leave, sljit_emit_label(C));
	}
	if (direct && (!delayed || slot >= 0) && target >= start && target < addr) {
		/* A backward branch can stay in the block after the timeslice check. */
		struct sljit_jump* loop = sljit_emit_cmp(C, SLJIT_SIG_GREATER | SLJIT_32,
				JICOUNT, SLJIT_IMM, 0);
		sljit_set_label(loop, instruction[(target - start) / 2]);
	}
	jit_emit_return(C);

	if (conditional) {
		sljit_set_label(fall_through, sljit_emit_label(C));
		jit_emit_position(C, addr + 2);
		sljit_emit_op2(C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, 1);
		jit_emit_return(C);
	}
}

static int jit_division_pairs(const UINT8* source)
{
	/* Comparing each pair with its successor checks all 32 without
	   storing more than the first pair in the cache slot. */
	return memcmp(source + sizeof(UINT16), source + 3 * sizeof(UINT16),
			(JIT_DIV_WORDS - 3) * sizeof(UINT16)) == 0;
}

static int jit_match_division(UINT16 setup, const UINT8* source)
{
	UINT16 rotate, divide;
	unsigned low, high, divisor;

	memcpy(&rotate, source + sizeof(UINT16), sizeof(rotate));
	memcpy(&divide, source + 2 * sizeof(UINT16), sizeof(divide));
	if ((rotate & 0xf0ff) != 0x4024 || (divide & 0xf00f) != 0x3004)
		return 0;
	if (setup != 0x0019 && ((setup ^ divide) & 0x0ff0))
		return 0;
	low = (rotate >> 8) & 15;
	high = (divide >> 8) & 15;
	divisor = (divide >> 4) & 15;
	return low != high && low != divisor && high != divisor && jit_division_pairs(source);
}

static void sh4_jit_compile(struct jit_block* block, UINT32 pc, const UINT8* source, unsigned available)
{
	/* Call a test and retry until it returns one, or while it returns -1. */
	static const UINT16 retry_until_one[] = { 0xd21e, 0x420b, 0x0009, 0x8801, 0x8b01, 0xa002, 0x0009, 0xaff7, 0x0009 };
	static const UINT16 retry_minus_one[] = { 0x4a0b, 0xe407, 0xbd53, 0x0009, 0x88ff, 0x8df9, 0x6d03 };
	struct sljit_compiler* C;
	struct sljit_jump* exhausted[JIT_MAX_BLOCK], * stopped[JIT_MAX_BLOCK];
	struct sljit_label* instruction[JIT_MAX_BLOCK];
	unsigned limit = MIN(available, JIT_MAX_BLOCK);
	unsigned i, len, native_count = 0;
	int branch = 0, slot = -1;

	block->pc = pc;
	block->valid = 1;
	memset(exhausted, 0, sizeof(exhausted));
	memset(stopped, 0, sizeof(stopped));

	for (len = 0; len < limit; len++) {
		UINT16 op;
		memcpy(&op, source + len * sizeof(op), sizeof(op));
		block->op[len] = op;
		if ((op == 0x0019 || (op & 0xf00f) == 0x2007) &&
			(sh4.jit_flags & SH4_JIT_NATIVE_DIVISION) && available - len >= JIT_DIV_WORDS &&
			jit_match_division(op, source + len * sizeof(op))) {
			/* Dispatch the division at its own PC, even when it follows
			   other instructions in the same straight-line sequence. */
			if (len)
				break;
			memcpy(block->op, source, 3 * sizeof(UINT16));
			block->words = JIT_DIV_WORDS;
			block->idle = JIT_DIVISION;
			return;
		}
		if (jit_ends_block(op)) {
			branch = jit_native_branch(op);
			if (branch && jit_branch_delayed(op) && len + 1 < limit) {
				UINT16 word;
				memcpy(&word, source + (len + 1) * sizeof(word), sizeof(word));
				if (jit_is_alu(word)) {
					slot = word;
					block->op[len + 1] = word;
				}
			}
			break;
		}
		native_count += jit_is_alu(op) || jit_move_size(op) || (op >> 12) == 9 || (op >> 12) == 13;
	}
	/* Keep the terminating opcode in the signature even when no code was emitted. */
	block->words = len + (len < limit) + (slot >= 0);
	if (!len && block->op[0] == 0xaffe && slot == 0x0009) {
		block->idle = JIT_IDLE_BRA;
		return;
	}
	/* MOV.L literal,R3; MOV.B @R3,R1; MOV #19,R0; MOV.B @(R0,R15),R2;
	   CMP/HS R2,R1; BF to the second test. */
	if (len == 5 && block->op[0] == 0xd309
		&& block->op[1] == 0x6130 && block->op[2] == 0xe013
		&& block->op[3] == 0x02fc && block->op[4] == 0x3122 && block->op[5] == 0x8b0f)
		block->idle = JIT_IDLE_POLL;
	if ((block->op[0] == retry_until_one[0] && limit * sizeof(UINT16) >= sizeof(retry_until_one)
		&& !memcmp(source, retry_until_one, sizeof(retry_until_one)))
		|| (block->op[0] == retry_minus_one[0] && limit * sizeof(UINT16) >= sizeof(retry_minus_one)
		&& !memcmp(source, retry_minus_one, sizeof(retry_minus_one))))
		block->idle = JIT_IDLE_RETRY;
	if ((len + branch < 2 && slot < 0) || (!native_count && !branch))
		return;

	C = sljit_create_compiler(NULL);
	if (!C)
		return;
	sljit_emit_enter(C, 0, SLJIT_ARGS0V(), 3, 2, 0);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_S0, 0, SLJIT_IMM, (sljit_sw) & sh4);
	sljit_emit_op1(C, SLJIT_MOV32, JICOUNT, JMEM(sh4_icount));
	for (i = 0; i < len; i++) {
		UINT16 op = block->op[i];
		UINT32 addr = pc + i * 2;
		int native = jit_is_alu(op);
		int move_size = jit_move_size(op);

		instruction[i] = sljit_emit_label(C);
		if (move_size) {
			jit_emit_move(C, op, addr, move_size, source - sh4.fastram,
				(len + branch + (slot >= 0)) * sizeof(UINT16), &exhausted[i], &stopped[i]);
			continue;
		}
		if (native)
			jit_emit_alu(C, op, addr);
		else if ((op >> 12) == 9 || (op >> 12) == 13)
			native = jit_emit_literal(C, op, addr);
		if (native) {
			sljit_emit_op2(C, SLJIT_SUB32 | SLJIT_SET_Z, JICOUNT, JICOUNT, SLJIT_IMM, 1);
			if (i + 1 < len || branch)
				exhausted[i] = sljit_emit_jump(C, SLJIT_ZERO);
		} else {
			stopped[i] = jit_emit_helper(C, op, addr);
		}
	}
	if (branch)
		jit_emit_branch(C, block->op[len], pc + len * 2, slot, pc, instruction);
	else {
		jit_emit_position(C, pc + len * 2);
		jit_emit_return(C);
	}
	for (i = 0; i < len; i++) {
		if (exhausted[i]) {
			sljit_set_label(exhausted[i], sljit_emit_label(C));
			jit_emit_position(C, pc + (i + 1) * 2);
			jit_emit_return(C);
		}
	}
	{
		struct sljit_label* exit = sljit_emit_label(C);
		jit_emit_return(C);
		for (i = 0; i < len; i++)
			if (stopped[i])
				sljit_set_label(stopped[i], exit);
	}
	block->code = sljit_generate_code(C, 0, NULL);
	if (block->code) {
		block->len = len + branch + (slot >= 0);
		block->code_bytes = sljit_get_generated_code_size(C);
		jit_code_bytes += block->code_bytes;
	}
	sljit_free_compiler(C);
}

static inline int jit_matches(const struct jit_block* block, const UINT8* source)
{
	const UINT8* expected = (const UINT8*)block->op;
	unsigned bytes = block->words * sizeof(UINT16);

	/* Compare fixed widths so the compiler can inline opcode validation.
	   The tail may overlap the head, but stays inside the compiled span. */
	if (bytes <= 8) {
		switch (bytes) {
		case 0 : return 1;
		case 2 : return memcmp(source, expected, 2) == 0;
		case 4 : return memcmp(source, expected, 4) == 0;
		case 6 : return memcmp(source, expected, 6) == 0;
		default : return memcmp(source, expected, 8) == 0;
		}
	}
	if (bytes <= 16)
		return memcmp(source, expected, 8) == 0
			&& memcmp(source + bytes - 8, expected + bytes - 8, 8) == 0;
	if (bytes <= 32)
		return memcmp(source, expected, 16) == 0
			&& memcmp(source + bytes - 16, expected + bytes - 16, 16) == 0;
	if (bytes <= JIT_MAX_BLOCK * sizeof(UINT16))
		return memcmp(source, expected, 32) == 0
			&& memcmp(source + bytes - 32, expected + bytes - 32, 32) == 0;
	return memcmp(source, expected, 3 * sizeof(UINT16)) == 0 && jit_division_pairs(source);
}

static int jit_native_division(const struct jit_block* block)
{
	unsigned low = (block->op[1] >> 8) & 15;
	unsigned high = (block->op[2] >> 8) & 15;
	UINT32 divisor = sh4.r[(block->op[2] >> 4) & 15];
	UINT32 upper = sh4.r[high];
	UINT32 sign = block->op[0] == 0x0019 ? 0 : upper & 0x80000000U;
	UINT64 dividend;
	UINT32 quotient, remainder;

	/* Keep the original division steps at a timeslice boundary, for
	   exceptional operands, and when DIV0S would set M. */
	if (sh4.sh4_icount < JIT_DIV_WORDS || !divisor || divisor > 0x7fffffffU)
		return 0;
	if (sign)
		upper += divisor;
	if (upper >= divisor)
		return 0;

	/* Normalize the non-restoring remainder into [0, divisor). DIV1
	   keeps it biased by -divisor when the last quotient bit is zero.
	   The first ROTCL inserts the initial T, left in bit 31 after 32 steps. */
	dividend = ((UINT64)upper << 32) | sh4.r[low];
	quotient = dividend / divisor;
	remainder = (UINT32)dividend - quotient * divisor;
	sh4.r[low] = (quotient >> 1) | sign;
	sh4.r[high] = (quotient & 1) ? remainder : remainder - divisor;
	sh4.sr = (sh4.sr & ~(M | Q | T)) | ((quotient & 1) ? T : Q);
	sh4.pc += JIT_DIV_WORDS * sizeof(UINT16);
	sh4.ppc = sh4.pc - sizeof(UINT16);
	sh4.sh4_icount -= JIT_DIV_WORDS;
	return 1;
}

static int jit_skip_poll(const struct jit_block* block, const UINT8* source, unsigned available)
{
	enum { TEST_OFFSET = 0x2c, BACK_OFFSET = 0x2ea, LOOP_CYCLES = 17 };
	/* MOV.L @(12,R15),R3; TST R3,R3; BT exit; BRA to the back edge; NOP. */
	static const UINT16 test[] = { 0x53f3, 0x2338, 0x8901, 0xa15a, 0x0009 };
	static const UINT16 back[] = { 0xae89, 0x0009 };
	int cycles = (sh4.sh4_icount - 1) / LOOP_CYCLES * LOOP_CYCLES;
	UINT32 literal, flag, value, limit;
	UINT32 stack = sh4.r[15];
	const UINT8* value_ram, * limit_ram, * flag_ram;

	/* The cache validates the first block. Check the two other ranges
	   before skipping the instructions reached by the taken branches. */
	if (!cycles || available < BACK_OFFSET + sizeof(back)
		|| memcmp(source + TEST_OFFSET, test, sizeof(test))
		|| memcmp(source + BACK_OFFSET, back, sizeof(back)))
		return 0;

	memcpy(&literal, source + 0x28 - (block->pc & 2), sizeof(literal));
	value_ram = sh4_ram_address(sh4_bus_address(literal));
	limit_ram = sh4_ram_address(sh4_bus_address(stack + 19));
	flag_ram = sh4_ram_address(sh4_bus_address((stack + 12) & ~3U));
	if (!value_ram || !limit_ram || !flag_ram
		|| flag_ram - sh4.fastram + sizeof(flag) - 1 > sh4.fastram_end - sh4.fastram_start)
		return 0;
	value = (INT8)*value_ram;
	limit = (INT8)*limit_ram;
	memcpy(&flag, flag_ram, sizeof(flag));
	if (value >= limit || !flag)
		return 0;

	/* The RAM operands are stable while this CPU runs within the current
	   timeslice. Run the final cycles normally to preserve the instruction
	   state at the scheduler boundary. */
	sh4.r[0] = 19;
	sh4.r[1] = value;
	sh4.r[2] = limit;
	sh4.r[3] = flag;
	sh4.sr &= ~T;
	sh4.ea = block->pc;
	sh4.ppc = block->pc + BACK_OFFSET + 2;
	sh4.sh4_icount -= cycles;
	return 1;
}

enum { JIT_RETRY_STACK = 32, JIT_RETRY_OPS = 96 };

static const UINT8* jit_retry_ram(UINT32 address, unsigned size)
{
	const UINT8* ram = sh4_ram_address(sh4_bus_address(address & ~(size - 1)));
	if (ram && ram - sh4.fastram + size - 1 <= sh4.fastram_end - sh4.fastram_start)
		return ram;
	return NULL;
}

/* Restrict the probe to register operations and RAM. Only stack writes
   are allowed, so a small snapshot covers every possible memory change. */
static int jit_retry_safe(UINT16 op, UINT32 pc, const UINT8* stack)
{
	unsigned group = op >> 12, n = (op >> 8) & 15, m = (op >> 4) & 15;
	UINT32 address;
	int store = 0;
	const UINT8* ram;

	if (jit_is_alu(op) || jit_native_branch(op))
		return 1;
	if ((op & 0xf0ff) == 0x400e)
		/* Keep the register bank and privilege mode fixed during the probe. */
		return !(((sh4.r[n] & FLAGS) ^ sh4.sr) & ~I);
	if (group == 9 || group == 13) {
		unsigned size = group == 9 ? 2 : 4;
		return !sh4.delay && jit_retry_ram(((pc + 4) & ~(size - 1)) + (op & 0xff) * size, size);
	}
	if (group == 5)
		address = sh4.r[m] + (op & 15) * 4;
	else if ((op & 0xf00f) == 0x6002)
		address = sh4.r[m];
	else if ((op & 0xf0ff) == 0x4026)
		address = sh4.r[n];
	else if (group == 1 || (op & 0xf00f) == 0x2002 || (op & 0xf0ff) == 0x4022) {
		address = sh4.r[n];
		if (group == 1)
			address += (op & 15) * 4;
		else if ((op & 0xf0ff) == 0x4022)
			address -= 4;
		store = 1;
	} else
		return 0;
	ram = jit_retry_ram(address, 4);
	return ram && (!store || (FPTR)ram - (FPTR)stack <= JIT_RETRY_STACK - 4);
}

static int jit_skip_retry(UINT32 entry)
{
	const UINT8* stack;
	int progressed = 0;
	unsigned pass;

	if (jit_retry_attempted || sh4.sh4_icount < 256)
		return 0;
	jit_retry_attempted = 1;
	stack = jit_retry_ram(sh4.r[15] - JIT_RETRY_STACK, 1);
	if (!stack || stack - sh4.fastram + JIT_RETRY_STACK - 1 > sh4.fastram_end - sh4.fastram_start)
		return 0;

	for (pass = 0; pass < 2; pass++) {
		UINT8 regs[offsetof(struct sh4_state, cpu_off)];
		UINT8 saved_stack[JIT_RETRY_STACK];
		int before = sh4.sh4_icount;
		unsigned steps = 0;

		memcpy(regs, &sh4, sizeof(regs));
		memcpy(saved_stack, stack, sizeof(saved_stack));
		do{
			UINT32 pc = sh4.delay ? sh4.delay : sh4.pc;
			const UINT8* source = jit_retry_ram(pc & AM, 2);
			UINT16 op;

			if (sh4.sh4_icount <= 0 || steps++ == JIT_RETRY_OPS || !source || (pc & 1))
				return progressed;
			memcpy(&op, source, sizeof(op));
			if (!jit_retry_safe(op, pc, stack))
				return progressed;

			sh4.ppc = pc;
			if (sh4.delay)
				sh4.delay = 0;
			else
				sh4.pc += 2;
			progressed = 1;
			if (sh4_execute_opcode(op))
				return progressed;
		} while (sh4.delay || sh4.pc != entry);

		/* A full turn reached the same CPU and RAM state. No outside
		   event can change a RAM operand before this timeslice ends. */
		if (sh4.sh4_icount > 0 && !memcmp(regs, &sh4, sizeof(regs))
			&& !memcmp(saved_stack, stack, sizeof(saved_stack))) {
			int cycles = before - sh4.sh4_icount;
			sh4.sh4_icount -= (sh4.sh4_icount - 1) / cycles * cycles;
			return 1;
		}
	}
	return progressed;
}

static inline int sh4_jit_run(void)
{
	struct jit_block* block;
	UINT32 pc = sh4.pc;
	UINT32 offset = (pc & AM & ~sh4.fastram_mirror) - sh4.fastram_start;
	UINT32 span = sh4.fastram_end - sh4.fastram_start;
	const UINT8* source;
	unsigned recent;

	if (!jit_blocks.table || !sh4.fastram || sh4.delay || sh4.test_irq || sh4.sleep_mode
		|| (pc & 1) || offset > span)
		return 0;

	source = sh4.fastram + offset;
	recent = ((pc >> 1) ^ (pc >> 16)) & (JIT_RECENT_SIZE - 1);
	block = jit_recent[recent];
	/* A slot can be reused by an eviction, so check the real cache tag. */
	if (!block || block->pc != pc || !block->valid)
		block = jit_cache_find(&jit_blocks, pc);
	if (block && !jit_matches(block, source)) {
		jit_cache_invalidate(&jit_blocks, pc);
		block = NULL;
	}
	if (!block) {
		if (jit_code_bytes > JIT_CODE_BUDGET)
			jit_cache_clear(&jit_blocks);
		block = jit_cache_reserve(&jit_blocks, pc);
		sh4_jit_compile(block, pc, source, (span - offset + 1) / sizeof(UINT16));
	}
	jit_recent[recent] = block;
	if (block->idle) {
		if (block->idle == JIT_DIVISION)
			return (sh4.jit_flags & SH4_JIT_NATIVE_DIVISION) && jit_native_division(block);
		if (block->idle == JIT_IDLE_BRA) {
			/* BRA to itself plus NOP costs three cycles. Preserve the final
			   slot and cycle overshoot when the scheduler cuts a loop in half. */
			int phase = sh4.sh4_icount % 3;
			sh4.ea = pc;
			sh4.ppc = phase ? pc : pc + 2;
			sh4.delay = phase ? pc + 2 : 0;
			sh4.sh4_icount = phase == 1 ? -1 : 0;
			return 1;
		}
		/* Poll and retry signatures are enabled by the driver. Compile them
		   normally so the same cached block can run with skipping disabled. */
		if (sh4.jit_flags & SH4_JIT_SKIP_ATOMISWAVE_POLL_LOOPS) {
			if (block->idle == JIT_IDLE_POLL) {
				if (jit_skip_poll(block, source, span - offset + 1))
					return 1;
			} else if (jit_skip_retry(pc))
				return 1;
		}
	}
	if (!block->code)
		return 0;

	jit_active = block;
	jit_source = source;
	jit_source_bytes = block->len * sizeof(UINT16);
	((jit_func)block->code)();
	jit_source_bytes = 0;
	return 1;
}

#else

static void sh4_jit_init(void) { }
static void sh4_jit_prepare(void) { }
static void sh4_jit_exit(void) { }
static inline int sh4_jit_run(void) { return 0; }

#endif

