// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Optional ADSP-2106x SHARC recompiler built on sljit (included by
 * sharc.c, after the opcodes). Blocks of up to SHARC_JIT_MAX_BLOCK
 * instructions of the internal program memory, decoded once:
 *
 * - the instructions that only work on registers and memory (compute,
 *   data moves, immediate loads and the DAG modifies) run back to back:
 *   they never see the pipeline addresses, the stacks or the system
 *   registers, so the block keeps PC, DADDR, FADDR and NFADDR and the
 *   cycle count up to date only where it leaves. Before an instruction
 *   that can reach a driver handler the PC is set, as the handlers may
 *   look at it;
 * - the most frequent of them are native code: the R and I registers,
 *   the accesses to the internal data memory, the DAG updates, the
 *   conditions, the immediate shifts and the common ALU and multiplier
 *   operations inline; the other operations and uregs as direct calls of
 *   their C functions. An access outside the internal memory, or a write
 *   over translated code, decided before any side effect, runs the
 *   instruction's C handler instead. In the same way an operation with an
 *   uncommon result (NaN, infinity, denormal, integer overflow) runs its C
 *   function;
 * - a delayed branch does not end the block, that goes on with its two
 *   delay slots. The address after them is in NFADDR, as the interpreter
 *   keeps it, so the block can leave also between them, with the branch
 *   pending. The jumps without a compute operation are native code;
 * - any other instruction (jumps, calls, loops, stack and system register
 *   writes, IDLE) ends the block: it runs with the whole state up to date
 *   and the interpreter's steps after it;
 * - a block never contains the end of the current loop (LADDR), so the
 *   interpreter runs the loop step: the dispatcher checks it, and compiles
 *   again a shorter block when it finds one;
 * - an access stalled by a driver handler (sharc_stall) leaves the block
 *   with the state of the interpreter's rewind; a write over translated
 *   code, a stalled external write or a handler ending the timeslice
 *   (the cycle count changed) leaves after the instruction.
 *
 * A block only starts with no delayed branch pending, no system register
 * write latency and no DMA running, so every instruction runs with the same
 * cycles as in the interpreter. It always runs to its end, also over the
 * timeslice: the timeslices are often shorter than a few blocks, and the
 * instructions left at their end are too many for the interpreter. The
 * cycles in excess, less than SHARC_JIT_MAX_BLOCK, are in the returned
 * count, and the scheduler takes them from the next timeslice.
 *
 * The ASTAT history (astat_old ...) is only read by the loop step, so it
 * is written only where the block leaves.
 *
 * Writes over translated code (by any instruction, the DMA or the host)
 * drop every translation at the next dispatch; reset and a loaded state
 * too. Each SHARC instance has its own translations.
 */

#if SHARC_JIT_SUPPORTED

#define SHARC_JIT_MAX_BLOCK 32
#define SHARC_JIT_PM_BASE 0x20000
#define SHARC_JIT_PM_SIZE 0x20000

static int sharc_jit_enabled;

typedef void (SLJIT_FUNC* sharc_jit_func)(sharc_regs* regs, int* icount, UINT32* block);

/**
 * Internal program memory addresses with a translation (pm_internal)
 */
static int sharc_jit_pm_valid(UINT32 a)
{
	return a >= SHARC_JIT_PM_BASE && a < SHARC_JIT_PM_BASE + SHARC_JIT_PM_SIZE && (a & 0x7fff) < 0x5000;
}

static void sharc_jit_free(sharc_instance* inst)
{
	UINT32 i;

	if (!inst->jit_code)
		return;
	for (i = 0; i < SHARC_JIT_PM_SIZE; ++i)
		if (inst->jit_code[i]) {
			sljit_free_code(inst->jit_code[i], NULL);
			inst->jit_code[i] = NULL;
		}
	memset(inst->jit_codemap, 0, 2 * 0x8000);
	inst->jit_dirty = 0;
}

/**
 * A write over translated code: everything is dropped at the next dispatch
 */
static void sharc_jit_code_written(void)
{
	sharc_cur->jit_dirty = 1;
}

/**
 * The words of the internal memory holding the instruction at 'a'
 */
static void sharc_jit_mark(UINT32 a)
{
	UINT32 base = 0;
	int odd = 0;
	UINT32* blk = pm_internal(a, &base, &odd);
	UINT8* map = sharc_cur->jit_codemap + ((blk == sharc_block[1]) ? 0x8000 : 0);

	map[base + 0x1000] = 1;
	map[odd ? base + 0x2000 : base] = 1;
}

/**
 * The uregs written inside a block: data and DAG registers and PX
 */
static int sharc_jit_ureg_ok(int ureg)
{
	int g = (ureg >> 4) & 0xf;
	return g <= 4 || g == 0xd;
}

enum {
	SJ_FULL, /* ends the block, with the whole state up to date */
	SJ_PURE, /* registers only */
	SJ_PURE_MEM, /* registers and memory: it may reach a driver handler, stall or write code */
	SJ_BRANCH /* delayed branch, with at least one of its delay slots in the block */
};

static int sharc_jit_kind(UINT64 op)
{
	void (*h)(void) = sharc_op[(op >> 39) & 0x1ff];

	if (h == sharcop_nop || h == sharcop_compute || h == sharcop_imm_shift || h == sharcop_compute_modify || h == sharcop_modify)
		return SJ_PURE;
	if (h == sharcop_compute_ureg_to_ureg)
		return sharc_jit_ureg_ok(op_get_ureg_dst(op)) ? SJ_PURE : SJ_FULL;
	if (h == sharcop_imm_to_ureg)
		return sharc_jit_ureg_ok((int)((op >> 32) & 0xff)) ? SJ_PURE : SJ_FULL;
	if (h == sharcop_compute_dreg_dm_dreg_pm || h == sharcop_compute_dm_to_dreg_immmod || h == sharcop_compute_dreg_to_dm_immmod ||
		h == sharcop_compute_pm_to_dreg_immmod || h == sharcop_compute_dreg_to_pm_immmod || h == sharcop_imm_shift_dreg_dmpm ||
		h == sharcop_ureg_to_dm_direct || h == sharcop_ureg_to_pm_direct || h == sharcop_ureg_to_dm_indirect ||
		h == sharcop_ureg_to_pm_indirect || h == sharcop_imm_to_dmpm)
		return SJ_PURE_MEM;
	if (h == sharcop_compute_ureg_dmpm_premod || h == sharcop_compute_ureg_dmpm_postmod)
		return (((op >> 31) & 1) || sharc_jit_ureg_ok((int)((op >> 23) & 0xff))) ? SJ_PURE_MEM : SJ_FULL;
	if (h == sharcop_dm_to_ureg_direct || h == sharcop_pm_to_ureg_direct || h == sharcop_dm_to_ureg_indirect || h == sharcop_pm_to_ureg_indirect)
		return sharc_jit_ureg_ok((int)((op >> 32) & 0xff)) ? SJ_PURE_MEM : SJ_FULL;
	return SJ_FULL;
}

/**
 * Whether an instruction is a delayed branch that only changes the fetch
 * address, the PC stack, and the registers of its compute operation. The
 * loop abort and the clear interrupt also change the state that a block
 * supposes constant.
 */
static int sharc_jit_delayed(UINT64 op)
{
	void (*h)(void) = sharc_op[(op >> 39) & 0x1ff];

	if (!op_get_jump_j(op))
		return 0;
	if (h == sharcop_direct_jump || h == sharcop_relative_jump || h == sharcop_indirect_jump || h == sharcop_relative_jump_compute)
		return !op_get_jump_la(op) && !op_get_jump_ci(op);
	return h == sharcop_direct_call || h == sharcop_relative_call || h == sharcop_indirect_call || h == sharcop_relative_call_compute || h == sharcop_rts;
}

/**
 * An instruction that ends the block, as the interpreter runs it: the
 * pipeline addresses and the opcode are already set. Returns nonzero
 * when a driver handler stalled it (nothing was committed).
 */
static sljit_sw sharc_jit_full(void)
{
	int dma_stalled = 0;
	int flag_wait;

	m_core->stalled = 0;
	sharc_flag_spin = 0;

	(*sharc_op[(m_core->opcode >> 39) & 0x1ff])();

	flag_wait = sharc_flag_spin;

	m_core->pf_rvalid = 0;
	m_core->pf_wvalid = 0;

	if (m_core->stalled) {
		m_core->stalled = 0;
		return 1;
	}

	if (m_core->systemreg_latency_cycles > 0) {
		--m_core->systemreg_latency_cycles;
		if (m_core->systemreg_latency_cycles <= 0)
			systemreg_write_latency_effect();
	}

	if (!m_core->write_stalled && (m_core->dma_status & ((1 << 6) | (1 << 7)))) {
		dma_stalled = dma_run_cycle(6);
		dma_stalled |= dma_run_cycle(7);
	}

	--sharc_icount;

	if (dma_stalled)
		sharc_icount = 0;

	if (flag_wait && sharc_icount > 0) {
		while (sharc_icount > 0 && (m_core->dma_status & ((1 << 6) | (1 << 7))) && !m_core->write_stalled) {
			dma_stalled = dma_run_cycle(6);
			dma_stalled |= dma_run_cycle(7);
			if (dma_stalled)
				break;
			--sharc_icount;
		}
		sharc_icount = 0;
	}

	return 0;
}

#define SJ_REG(field) SLJIT_MEM1(SLJIT_S0), offsetof(sharc_regs, field)
#define SJ_R(x) SLJIT_MEM1(SLJIT_S0), (sljit_sw)(offsetof(sharc_regs, r) + (x) * sizeof(SHARC_REG))
#define SJ_DAG(pm, f, x) SLJIT_MEM1(SLJIT_S0), (sljit_sw)((pm ? offsetof(sharc_regs, dag2) : offsetof(sharc_regs, dag1)) + offsetof(SHARC_DAG, f) + (x) * sizeof(UINT32))

/* the saved registers set for the whole block; S3 and S4 are used inside an instruction */
#define SJ_BLOCK SLJIT_S2 /* the internal memory */
#define SJ_ASTAT SLJIT_S5 /* ASTAT, always equal to the one in the state between two instructions */

/* the locals: the PC before the first instruction (for its rewind), the cycle count before an instruction reaching a handler, the old values of ASTAT */
#define SJ_LOCAL_PC SLJIT_MEM1(SLJIT_SP), 0
#define SJ_LOCAL_ICOUNT SLJIT_MEM1(SLJIT_SP), sizeof(sljit_sw)
#define SJ_LOCAL_ASTAT(n) SLJIT_MEM1(SLJIT_SP), (sljit_sw)(2 * sizeof(sljit_sw) + (n) * sizeof(UINT32))
#define SJ_LOCAL_SIZE (sljit_s32)(2 * sizeof(sljit_sw) + SHARC_JIT_MAX_BLOCK * sizeof(UINT32))

typedef struct {
	struct sljit_compiler* C;
	struct sljit_jump* slow[5]; /* to the operation in C */
	int nslow;
	struct {
		struct sljit_jump* from;
		struct sljit_label* back;
		UINT32 flag;
	} zero[3]; /* to the check of a result that is not a normal number */
	int nzero;
	UINT32 compute;
	struct sljit_label* back; /* after the operation */
} sharc_jit_op;

/*
 * A block being compiled. The uncommon paths are emitted after its end,
 * to keep the common one short: the time lost in the instruction cache of
 * the host is comparable with the one spent running the code.
 */
typedef struct {
	struct sljit_compiler* C;
	sharc_instance* inst;
	UINT32 pc; /* the first instruction */
	int n; /* number of instructions */
	int branch; /* the delayed branch, over the last instruction if there is none */
	UINT64 ops[SHARC_JIT_MAX_BLOCK];
	UINT8 kind[SHARC_JIT_MAX_BLOCK];

	/* number of instructions changing ASTAT before each one, that identifies the value of ASTAT at that point */
	int version[SHARC_JIT_MAX_BLOCK + 1];

	/* the instruction being emitted */
	struct sljit_jump* skip; /* condition false */
	struct sljit_jump* slow[2]; /* to the instruction in C */
	int nslow;

	/* the operations with uncommon results */
	sharc_jit_op op[SHARC_JIT_MAX_BLOCK];
	int nop;

	/* the native instructions that may have to run in C */
	struct {
		struct sljit_jump* slow[2];
		int nslow;
		int i;
		int synced;
		struct sljit_label* back;
	} mem[SHARC_JIT_MAX_BLOCK];
	int nmem;

	/* the exits of the instructions run in C */
	struct {
		struct sljit_jump* stall;
		struct sljit_jump* after[3];
	} exit[SHARC_JIT_MAX_BLOCK];
} sharc_jit_ctx;

/**
 * The cycles of 'count' instructions
 */
static void sharc_jit_emit_cycles(struct sljit_compiler* C, int count)
{
	if (count)
		sljit_emit_op2(C, SLJIT_SUB32, SLJIT_MEM1(SLJIT_S1), 0, SLJIT_MEM1(SLJIT_S1), 0, SLJIT_IMM, count);
}

/**
 * PC = pc and the linear fetch addresses after it
 */
static void sharc_jit_emit_linear(struct sljit_compiler* C, UINT32 pc)
{
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, pc);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(pc), SLJIT_R0, 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(daddr), SLJIT_R0, 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(faddr), SLJIT_R0, 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(nfaddr), SLJIT_R0, 0);
}

/**
 * The pipeline addresses after the instruction 'i' of the block. From the
 * delayed branch on, NFADDR holds the address after the delay slots.
 */
static void sharc_jit_emit_pipeline(sharc_jit_ctx* x, int i)
{
	struct sljit_compiler* C = x->C;
	UINT32 pc = x->pc + i;
	int slot = i - x->branch;

	if (slot < 0) {
		sharc_jit_emit_linear(C, pc);
		return;
	}

	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(pc), SLJIT_IMM, pc);
	if (slot < 2)
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(daddr), SLJIT_IMM, pc + 1);
	if (slot == 0) {
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(faddr), SLJIT_IMM, pc + 2);
		return;
	}
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_REG(nfaddr));
	if (slot == 2) {
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(daddr), SLJIT_R0, 0);
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	}
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(faddr), SLJIT_R0, 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(nfaddr), SLJIT_R0, 0);
}

/**
 * ASTAT before the instruction 'i' in R0, when the current ASTAT is the one before 'now'
 */
static void sharc_jit_emit_old_astat(sharc_jit_ctx* x, int i, int now)
{
	if (x->version[i] == x->version[now])
		sljit_emit_op1(x->C, SLJIT_MOV32, SLJIT_R0, 0, SJ_ASTAT, 0);
	else
		sljit_emit_op1(x->C, SLJIT_MOV32, SLJIT_R0, 0, SJ_LOCAL_ASTAT(x->version[i]));
}

/**
 * The ASTAT history when the block leaves after 'done' instructions: the
 * values before the last three. 'now' is the instruction before which
 * ASTAT had the value that it has in its register.
 */
static void sharc_jit_emit_history(sharc_jit_ctx* x, int done, int now)
{
	struct sljit_compiler* C = x->C;

	if (done == 0)
		return;

	/* the oldest first, as they are moved */
	if (done >= 3)
		sharc_jit_emit_old_astat(x, done - 3, now);
	else if (done == 2)
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_REG(astat_old));
	else
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_REG(astat_old_old));
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(astat_old_old_old), SLJIT_R0, 0);

	if (done >= 2)
		sharc_jit_emit_old_astat(x, done - 2, now);
	else
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_REG(astat_old));
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(astat_old_old), SLJIT_R0, 0);

	sharc_jit_emit_old_astat(x, done - 1, now);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(astat_old), SLJIT_R0, 0);
}

/**
 * ASTAT again in its register, after a C function that may change it
 */
static void sharc_jit_emit_load_astat(struct sljit_compiler* C)
{
	sljit_emit_op1(C, SLJIT_MOV32, SJ_ASTAT, 0, SJ_REG(astat));
}

static void sharc_jit_emit_opcode(struct sljit_compiler* C, UINT64 op)
{
	/* the hosts with a recompiler are little-endian */
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), offsetof(sharc_regs, opcode), SLJIT_IMM, (sljit_s32)(UINT32)op);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), offsetof(sharc_regs, opcode) + 4, SLJIT_IMM, (sljit_s32)(UINT32)(op >> 32));
}

/*
 * Native code. S0 holds the state, S1 the address of the cycle count, S3
 * the word of the internal memory of the access, S4 a value kept across
 * the calls. The system uregs and the less common operations go through
 * their C functions, called directly. The code jumps to 'slow' before any
 * side effect when the instruction has to run in C (an access outside the
 * internal memory, or a write over translated code), and to 'skip' when
 * its condition is false.
 */
/**
 * The value of LT, or of LE, for each index made of AZ, AV, AN, AF and ALUSAT
 */
static UINT32 sharc_jit_cond_table(int le)
{
	UINT32 table = 0;
	int i;

	for (i = 0; i < 32; ++i) {
		int az = i & 1;
		int av = (i >> 1) & 1;
		int an = (i >> 2) & 1;
		int af = (i >> 3) & 1;
		int alusat = (i >> 4) & 1;
		int less = af ? an : (an != (av && !alusat));

		if (le ? (az || less) : (less && !(af && az)))
			table |= 1U << i;
	}
	return table;
}

/**
 * Jumps to 'skip' if the condition is false
 */
static void sharc_jit_emit_cond(sharc_jit_ctx* x, int cond)
{
	struct sljit_compiler* C = x->C;
	int negated = cond & 0x10;
	UINT32 flag = 0;

	if (cond == 0x1f) /* TRUE */
		return;

	switch (cond & 0xf) {
	case 0x00 : flag = AZ; break;
	case 0x03 : flag = AC; break;
	case 0x04 : flag = AV; break;
	case 0x05 : flag = MV; break;
	case 0x06 : flag = MN; break;
	case 0x07 : flag = SV; break;
	case 0x08 : flag = SZ; break;
	case 0x0d : flag = BTF; break;
	}
	if (flag) {
		sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SJ_ASTAT, 0, SLJIT_IMM, (sljit_s32)flag);
		x->skip = sljit_emit_jump(C, negated ? SLJIT_NOT_ZERO : SLJIT_ZERO);
		return;
	}

	if ((cond & 0xf) == 0x01 || (cond & 0xf) == 0x02) { /* LT, LE, GE and GT */
		UINT32 table = sharc_jit_cond_table((cond & 0xf) == 0x02);

		/* the index in the table: AZ, AV, AN, AF and ALUSAT */
		sljit_emit_op2(C, SLJIT_AND32, SLJIT_R0, 0, SJ_ASTAT, 0, SLJIT_IMM, AZ | AV | AN);
		sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, SJ_ASTAT, 0, SLJIT_IMM, 7);
		sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, AF >> 7);
		sljit_emit_op2(C, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, SJ_REG(mode1), SLJIT_IMM, 9);
		sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, MODE1_ALUSAT >> 9);
		sljit_emit_op2(C, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, (sljit_s32)table);
		sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);
		sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R1, 0, SLJIT_IMM, 1);
		x->skip = sljit_emit_jump(C, negated ? SLJIT_NOT_ZERO : SLJIT_ZERO);
		return;
	}

	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, cond);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS1(32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(IF_CONDITION_CODE));
	x->skip = sljit_emit_cmp(C, SLJIT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0);
}

/*
 * Native operations. They build ASTAT and the results in registers, and
 * write them in the state only at the end, so at any point before they can
 * give up and run the whole operation in C. This leaves to C the uncommon
 * cases: the NaN, infinity and denormal results, the integer overflows, and
 * with them all the sticky flags.
 */
#define SJ_MUL SLJIT_R4 /* result of the multiplier */
#define SJ_ALU SLJIT_R3 /* result of the ALU or of the shifter */
#define SJ_ALU2 SLJIT_R2 /* second result of the ALU */

#define SJ_ALU_FLAGS (AZ | AN | AV | AC | AS | AI | AF)
#define SJ_MUL_FLAGS (MN | MV | MU | MI)

#define SJ_IMM32(v) SLJIT_IMM, (sljit_s32)(v)

/*
 * The lowest exponents of the results accepted by the native operations.
 * For a multiplication it is the one of the lowest normal number. For an
 * addition it is the one of 2^-100: the SHARC flushes the denormal operands
 * to zero, and over this limit they are too small to change the result.
 */
#define SJ_EXPONENT_MIN_MUL 1
#define SJ_EXPONENT_MIN_ADD 27

enum {
	SJ_ALU_NONE,
	SJ_ALU_FADD, SJ_ALU_FSUB, SJ_ALU_FADD_FSUB, SJ_ALU_FLOAT, SJ_ALU_FLOAT_SCALED, SJ_ALU_FPASS, SJ_ALU_FNEG, SJ_ALU_FABS, SJ_ALU_FCOMP,
	SJ_ALU_FIXED, /* the following operations are fixed point */
	SJ_ALU_ADD, SJ_ALU_SUB, SJ_ALU_INC, SJ_ALU_DEC, SJ_ALU_NEG, SJ_ALU_COMP, SJ_ALU_PASS, SJ_ALU_AND, SJ_ALU_OR, SJ_ALU_XOR, SJ_ALU_NOT
};

static void sharc_jit_emit_slow_if(sharc_jit_op* o, sljit_s32 type, sljit_s32 src, UINT32 imm)
{
	o->slow[o->nslow++] = sljit_emit_cmp(o->C, type | SLJIT_32, src, 0, SJ_IMM32(imm));
}

/**
 * Accepts the float in 'reg' if its exponent is from 'min' up to the one of
 * the highest finite number, or if it is zero, that also sets 'zero_flag'.
 * Any other value goes to C.
 */
static void sharc_jit_emit_float_check(sharc_jit_op* o, sljit_s32 reg, int min, UINT32 zero_flag)
{
	struct sljit_compiler* C = o->C;

	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, reg, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, 24);
	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, min);
	o->zero[o->nzero].from = sljit_emit_cmp(C, SLJIT_GREATER_EQUAL | SLJIT_32, SLJIT_R1, 0, SLJIT_IMM, 255 - min);
	o->zero[o->nzero].back = sljit_emit_label(C);
	o->zero[o->nzero].flag = zero_flag;
	++o->nzero;
}

/**
 * ASTAT |= flag if the bit 31 of 'reg' is set; flag is a lower bit
 */
static void sharc_jit_emit_sign_flag(struct sljit_compiler* C, sljit_s32 reg, UINT32 flag)
{
	int bit = 0;

	while ((flag >> bit) != 1)
		++bit;
	sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R0, 0, reg, 0, SLJIT_IMM, 31 - bit);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SJ_IMM32(flag));
	sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SLJIT_R0, 0);
}

/**
 * ASTAT |= flag if the comparison 'type' of the last flags is true
 */
static void sharc_jit_emit_type_flag(struct sljit_compiler* C, sljit_s32 type, UINT32 flag)
{
	int bit = 0;

	while ((flag >> bit) != 1)
		++bit;
	sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R0, 0, type);
	if (bit)
		sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, bit);
	sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SLJIT_R0, 0);
}

/**
 * ASTAT without some flags
 */
static void sharc_jit_emit_clear_flags(struct sljit_compiler* C, UINT32 flags)
{
	sljit_emit_op2(C, SLJIT_AND32, SJ_ASTAT, 0, SJ_ASTAT, 0, SJ_IMM32(~flags));
}

static void sharc_jit_emit_float_to_bits(struct sljit_compiler* C, sljit_s32 dst, sljit_s32 src)
{
	sljit_emit_fcopy(C, SLJIT_COPY32_FROM_F32, src, dst);
}

/**
 * COMP(Rx, Ry) and COMP(Fx, Fy): they write only ASTAT, with its history of the comparisons in the bits 24-31
 */
static void sharc_jit_emit_comp(sharc_jit_op* o, int is_float, int x, int y)
{
	struct sljit_compiler* C = o->C;

	if (is_float) {
		/* a NaN goes to C */
		sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SJ_R(x), SLJIT_IMM, 1);
		sharc_jit_emit_slow_if(o, SLJIT_GREATER, SLJIT_R0, 0xff000000U);
		sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SJ_R(y), SLJIT_IMM, 1);
		sharc_jit_emit_slow_if(o, SLJIT_GREATER, SLJIT_R0, 0xff000000U);

		sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR0, 0, SJ_R(x));
		sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR1, 0, SJ_R(y));
		sljit_emit_fop1(C, SLJIT_CMP_F32 | SLJIT_SET(SLJIT_F_EQUAL), SLJIT_FR0, 0, SLJIT_FR1, 0);
		sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R2, 0, SLJIT_F_EQUAL);
		sljit_emit_fop1(C, SLJIT_CMP_F32 | SLJIT_SET(SLJIT_F_LESS), SLJIT_FR0, 0, SLJIT_FR1, 0);
		sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R3, 0, SLJIT_F_LESS);
	} else {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_R(x));
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SJ_R(y));
		sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z | SLJIT_SET_SIG_LESS, SLJIT_R0, 0, SLJIT_R1, 0);
		sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R2, 0, SLJIT_EQUAL);
		sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R3, 0, SLJIT_SIG_LESS);
	}

	sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R0, 0, SJ_ASTAT, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SJ_IMM32(0x7f000000));
	sharc_jit_emit_clear_flags(C, 0xff000000U | SJ_ALU_FLAGS);
	if (is_float)
		sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SJ_IMM32(AF));
	sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SLJIT_R0, 0);

	/* greater: neither equal nor less */
	sljit_emit_op2(C, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R2, 0, SLJIT_R3, 0);
	sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 31);
	sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SLJIT_R0, 0);

	/* AZ is the bit 0 */
	sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SLJIT_R2, 0);
	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R3, 0, SLJIT_R3, 0, SLJIT_IMM, 2);
	sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SLJIT_R3, 0);
}

/**
 * A fixed point operation: SJ_ALU = result, with its flags
 */
static void sharc_jit_emit_alu_fixed(sharc_jit_op* o, int alu, int x, int y)
{
	struct sljit_compiler* C = o->C;
	int arith = 0;

	if (alu == SJ_ALU_XOR && x == y) {
		/* the usual way to clear a register */
		sljit_emit_op1(C, SLJIT_MOV32, SJ_ALU, 0, SLJIT_IMM, 0);
		sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SJ_IMM32(AZ));
		return;
	}

	if (alu == SJ_ALU_NEG) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SJ_R(x));
	} else {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_R(x));
		if (alu == SJ_ALU_INC || alu == SJ_ALU_DEC)
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, 1);
		else if (alu != SJ_ALU_PASS && alu != SJ_ALU_NOT)
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SJ_R(y));
	}

	switch (alu) {
	case SJ_ALU_ADD :
	case SJ_ALU_INC :
		arith = SLJIT_ADD32;
		break;
	case SJ_ALU_SUB :
	case SJ_ALU_DEC :
	case SJ_ALU_NEG :
		arith = SLJIT_SUB32;
		break;
	case SJ_ALU_PASS :
		sljit_emit_op1(C, SLJIT_MOV32, SJ_ALU, 0, SLJIT_R0, 0);
		break;
	case SJ_ALU_AND :
		sljit_emit_op2(C, SLJIT_AND32, SJ_ALU, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		break;
	case SJ_ALU_OR :
		sljit_emit_op2(C, SLJIT_OR32, SJ_ALU, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		break;
	case SJ_ALU_XOR :
		sljit_emit_op2(C, SLJIT_XOR32, SJ_ALU, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		break;
	case SJ_ALU_NOT :
		sljit_emit_op2(C, SLJIT_XOR32, SJ_ALU, 0, SLJIT_R0, 0, SLJIT_IMM, -1);
		break;
	}

	if (arith) {
		/* an overflow also sets a sticky flag, and it may saturate */
		sljit_emit_op2(C, arith | SLJIT_SET_OVERFLOW, SJ_ALU, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		o->slow[o->nslow++] = sljit_emit_jump(C, SLJIT_OVERFLOW);

		if (arith == SLJIT_ADD32) {
			sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_LESS, SJ_ALU, 0, SLJIT_R0, 0);
			sharc_jit_emit_type_flag(C, SLJIT_LESS, AC);
		} else {
			sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_GREATER_EQUAL, SLJIT_R0, 0, SLJIT_R1, 0);
			sharc_jit_emit_type_flag(C, SLJIT_GREATER_EQUAL, AC);
		}
	}

	sharc_jit_emit_sign_flag(C, SJ_ALU, AN);
	sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z, SJ_ALU, 0, SLJIT_IMM, 0);
	sharc_jit_emit_type_flag(C, SLJIT_EQUAL, AZ);
}

/**
 * A floating point operation: SJ_ALU = result, and SJ_ALU2 the second one, with their flags
 */
static void sharc_jit_emit_alu_float(sharc_jit_op* o, int alu, int x, int y)
{
	struct sljit_compiler* C = o->C;

	sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SJ_IMM32(AF));

	switch (alu) {
	case SJ_ALU_FADD :
	case SJ_ALU_FSUB :
		sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR0, 0, SJ_R(x));
		sljit_emit_fop2(C, (alu == SJ_ALU_FADD) ? SLJIT_ADD_F32 : SLJIT_SUB_F32, SLJIT_FR0, 0, SLJIT_FR0, 0, SJ_R(y));
		sharc_jit_emit_float_to_bits(C, SJ_ALU, SLJIT_FR0);
		sharc_jit_emit_float_check(o, SJ_ALU, SJ_EXPONENT_MIN_ADD, AZ);
		sharc_jit_emit_sign_flag(C, SJ_ALU, AN);
		break;

	case SJ_ALU_FADD_FSUB :
		sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR0, 0, SJ_R(x));
		sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR1, 0, SJ_R(y));
		sljit_emit_fop2(C, SLJIT_ADD_F32, SLJIT_FR2, 0, SLJIT_FR0, 0, SLJIT_FR1, 0);
		sljit_emit_fop2(C, SLJIT_SUB_F32, SLJIT_FR0, 0, SLJIT_FR0, 0, SLJIT_FR1, 0);
		sharc_jit_emit_float_to_bits(C, SJ_ALU, SLJIT_FR2);
		sharc_jit_emit_float_to_bits(C, SJ_ALU2, SLJIT_FR0);
		sharc_jit_emit_float_check(o, SJ_ALU, SJ_EXPONENT_MIN_ADD, AZ);
		sharc_jit_emit_float_check(o, SJ_ALU2, SJ_EXPONENT_MIN_ADD, AZ);
		sharc_jit_emit_sign_flag(C, SJ_ALU, AN);
		sharc_jit_emit_sign_flag(C, SJ_ALU2, AN);
		break;

	case SJ_ALU_FLOAT :
		sljit_emit_fop1(C, SLJIT_CONV_F32_FROM_S32, SLJIT_FR0, 0, SJ_R(x));
		sharc_jit_emit_float_to_bits(C, SJ_ALU, SLJIT_FR0);
		sharc_jit_emit_sign_flag(C, SJ_ALU, AN);
		sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z, SJ_ALU, 0, SLJIT_IMM, 0);
		sharc_jit_emit_type_flag(C, SLJIT_EQUAL, AZ);
		break;

	case SJ_ALU_FLOAT_SCALED :
		/* the exponent is changed on the bits, also the one of zero, as SCALB() does */
		sljit_emit_fop1(C, SLJIT_CONV_F32_FROM_S32, SLJIT_FR0, 0, SJ_R(x));
		sharc_jit_emit_float_to_bits(C, SJ_ALU, SLJIT_FR0);
		sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R0, 0, SJ_ALU, 0, SLJIT_IMM, FLOAT_EXPONENT_SHIFT);
		sljit_emit_op2(C, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 0xff);
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SJ_R(y));
		sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
		sharc_jit_emit_slow_if(o, SLJIT_GREATER_EQUAL, SLJIT_R1, 254);
		sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, FLOAT_EXPONENT_SHIFT);
		sljit_emit_op2(C, SLJIT_AND32, SJ_ALU, 0, SJ_ALU, 0, SJ_IMM32(FLOAT_SIGN_MASK | FLOAT_MANTISSA_MASK));
		sljit_emit_op2(C, SLJIT_OR32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_R0, 0);
		sharc_jit_emit_sign_flag(C, SJ_ALU, AN);
		break;

	case SJ_ALU_FPASS :
	case SJ_ALU_FNEG :
		sljit_emit_op1(C, SLJIT_MOV32, SJ_ALU, 0, SJ_R(x));
		if (alu == SJ_ALU_FNEG)
			sljit_emit_op2(C, SLJIT_XOR32, SJ_ALU, 0, SJ_ALU, 0, SJ_IMM32(FLOAT_SIGN_MASK));
		sharc_jit_emit_float_check(o, SJ_ALU, SJ_EXPONENT_MIN_MUL, AZ);
		sharc_jit_emit_sign_flag(C, SJ_ALU, AN);
		break;

	case SJ_ALU_FABS :
		sljit_emit_op1(C, SLJIT_MOV32, SJ_ALU, 0, SJ_R(x));
		sharc_jit_emit_float_check(o, SJ_ALU, SJ_EXPONENT_MIN_MUL, AZ);
		sharc_jit_emit_sign_flag(C, SJ_ALU, AS);
		sljit_emit_op2(C, SLJIT_AND32, SJ_ALU, 0, SJ_ALU, 0, SJ_IMM32(~FLOAT_SIGN_MASK));
		break;
	}
}

#if (defined SLJIT_64BIT_ARCHITECTURE && SLJIT_64BIT_ARCHITECTURE)
/**
 * The fixed point multiplications with an integer result, and the clear of
 * the accumulators. Returns 0 when there is no native form.
 */
static int sharc_jit_emit_mul_fixed(struct sljit_compiler* C, int op, int rn, int x, int y)
{
	sljit_s32 mov = (op == 0x40) ? SLJIT_MOV_U32 : SLJIT_MOV_S32;

	switch (op) {
	case 0x14 : /* MRF = 0 */
		sljit_emit_op1(C, SLJIT_MOV, SJ_REG(mrf), SLJIT_IMM, 0);
		return 1;
	case 0x16 : /* MRB = 0 */
		sljit_emit_op1(C, SLJIT_MOV, SJ_REG(mrb), SLJIT_IMM, 0);
		return 1;
	case 0x40 : /* Rn = Rx * Ry, unsigned */
	case 0x70 : /* Rn = Rx * Ry, signed */
	case 0xb0 : /* Rn = MRF + Rx * Ry */
	case 0xb2 : /* Rn = MRB + Rx * Ry */
		break;
	default :
		return 0;
	}

	sljit_emit_op1(C, mov, SLJIT_R0, 0, SJ_R(x));
	sljit_emit_op1(C, mov, SLJIT_R1, 0, SJ_R(y));
	sljit_emit_op2(C, SLJIT_MUL, SJ_MUL, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	if (op == 0xb0)
		sljit_emit_op2(C, SLJIT_ADD, SJ_MUL, 0, SJ_MUL, 0, SJ_REG(mrf));
	else if (op == 0xb2)
		sljit_emit_op2(C, SLJIT_ADD, SJ_MUL, 0, SJ_MUL, 0, SJ_REG(mrb));

	sharc_jit_emit_clear_flags(C, SJ_MUL_FLAGS);
	sharc_jit_emit_sign_flag(C, SJ_MUL, MN);
	/* MV: the high word is neither 0 nor 0xffffffff */
	sljit_emit_op2(C, SLJIT_LSHR, SLJIT_R0, 0, SJ_MUL, 0, SLJIT_IMM, 32);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_GREATER, SLJIT_R0, 0, SLJIT_IMM, 1);
	sharc_jit_emit_type_flag(C, SLJIT_GREATER, MV);
	/* MU: the high word is 0 and the low one is not */
	sljit_emit_op2(C, SLJIT_SUB, SLJIT_R0, 0, SJ_MUL, 0, SLJIT_IMM, 1);
	sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_LESS, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)0xffffffffU);
	sharc_jit_emit_type_flag(C, SLJIT_LESS, MU);

	sljit_emit_op1(C, SLJIT_MOV32, SJ_R(rn), SJ_MUL, 0);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(astat), SJ_ASTAT, 0);
	return 1;
}
#endif

/**
 * The native form of COMPUTE(); 0 when it has none
 */
static int sharc_jit_emit_compute_native(sharc_jit_ctx* x, UINT32 compute)
{
	struct sljit_compiler* C = x->C;
	int op = (int)((compute >> 12) & 0xff);
	int alu = SJ_ALU_NONE;
	int mul = 0;
	int rm = 0, xm = 0, ym = 0; /* the multiplier */
	int ra = (int)((compute >> 8) & 0xf), xa = (int)((compute >> 4) & 0xf), ya = (int)(compute & 0xf); /* the ALU */
	int rs = op_get_rs(compute); /* the second result of the ALU */
	sharc_jit_op* o;

	if (!sljit_has_cpu_feature(SLJIT_HAS_FPU))
		return 0;

	if (compute & 0x400000) {
		int multiop = (int)((compute >> 16) & 0x3f);

		mul = 1;
		rm = (int)((compute >> 12) & 0xf);
		xm = (int)((compute >> 6) & 0x3);
		ym = (int)((compute >> 4) & 0x3) + 4;
		xa = (int)((compute >> 2) & 0x3) + 8;
		ya = (int)(compute & 0x3) + 12;
		rs = multiop & 0xf;
		if (multiop == 0x18)
			alu = SJ_ALU_FADD;
		else if (multiop == 0x19)
			alu = SJ_ALU_FSUB;
		else if (multiop == 0x1a)
			alu = SJ_ALU_FLOAT_SCALED;
		else if (multiop == 0x1d)
			alu = SJ_ALU_FABS;
		else if (multiop >= 0x30)
			alu = SJ_ALU_FADD_FSUB;
		else
			return 0;
	} else if (((compute >> 20) & 0x3) == 1) {
		if (op != 0x30) {
#if (defined SLJIT_64BIT_ARCHITECTURE && SLJIT_64BIT_ARCHITECTURE)
			return sharc_jit_emit_mul_fixed(C, op, ra, xa, ya);
#else
			return 0;
#endif
		}
		mul = 1;
		rm = ra;
		xm = xa;
		ym = ya;
	} else if (((compute >> 20) & 0x3) == 0) {
		switch (op) {
		case 0x01 : alu = SJ_ALU_ADD; break;
		case 0x02 : alu = SJ_ALU_SUB; break;
		case 0x0a : alu = SJ_ALU_COMP; break;
		case 0x21 : alu = SJ_ALU_PASS; break;
		case 0x22 : alu = SJ_ALU_NEG; break;
		case 0x29 : alu = SJ_ALU_INC; break;
		case 0x2a : alu = SJ_ALU_DEC; break;
		case 0x40 : alu = SJ_ALU_AND; break;
		case 0x41 : alu = SJ_ALU_OR; break;
		case 0x42 : alu = SJ_ALU_XOR; break;
		case 0x43 : alu = SJ_ALU_NOT; break;
		case 0x81 : alu = SJ_ALU_FADD; break;
		case 0x82 : alu = SJ_ALU_FSUB; break;
		case 0x8a : alu = SJ_ALU_FCOMP; break;
		case 0xa1 : alu = SJ_ALU_FPASS; break;
		case 0xa2 : alu = SJ_ALU_FNEG; break;
		case 0xb0 : alu = SJ_ALU_FABS; break;
		case 0xca : alu = SJ_ALU_FLOAT; break;
		case 0xda : alu = SJ_ALU_FLOAT_SCALED; break;
		default :
			if (op < 0xf0)
				return 0;
			alu = SJ_ALU_FADD_FSUB;
			break;
		}
	} else
		return 0;

	o = &x->op[x->nop];
	o->C = C;
	o->nslow = 0;
	o->nzero = 0;
	o->compute = compute;

	if (alu == SJ_ALU_COMP || alu == SJ_ALU_FCOMP)
		sharc_jit_emit_comp(o, alu == SJ_ALU_FCOMP, xa, ya);
	else {
		sharc_jit_emit_clear_flags(C, (mul ? SJ_MUL_FLAGS : 0) | ((alu != SJ_ALU_NONE) ? SJ_ALU_FLAGS : 0));
		if (mul) {
			/* a NaN or an infinity in the operands is always also in the result */
			sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR0, 0, SJ_R(xm));
			sljit_emit_fop2(C, SLJIT_MUL_F32, SLJIT_FR0, 0, SLJIT_FR0, 0, SJ_R(ym));
			sharc_jit_emit_float_to_bits(C, SJ_MUL, SLJIT_FR0);
			sharc_jit_emit_float_check(o, SJ_MUL, SJ_EXPONENT_MIN_MUL, 0);
			sharc_jit_emit_sign_flag(C, SJ_MUL, MN);
		}
		if (alu > SJ_ALU_FIXED)
			sharc_jit_emit_alu_fixed(o, alu, xa, ya);
		else if (alu != SJ_ALU_NONE)
			sharc_jit_emit_alu_float(o, alu, xa, ya);

		/* in the order of the C functions, if the destinations are the same */
		if (mul)
			sljit_emit_op1(C, SLJIT_MOV32, SJ_R(rm), SJ_MUL, 0);
		if (alu != SJ_ALU_NONE)
			sljit_emit_op1(C, SLJIT_MOV32, SJ_R(ra), SJ_ALU, 0);
		if (alu == SJ_ALU_FADD_FSUB)
			sljit_emit_op1(C, SLJIT_MOV32, SJ_R(rs), SJ_ALU2, 0);
	}
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(astat), SJ_ASTAT, 0);

	if (o->nslow || o->nzero) {
		o->back = sljit_emit_label(C);
		++x->nop;
	}
	return 1;
}

/**
 * The uncommon paths of an operation, after the end of the block
 */
static void sharc_jit_emit_compute_slow(sharc_jit_op* o)
{
	struct sljit_compiler* C = o->C;
	struct sljit_label* slow;
	int i;

	for (i = 0; i < o->nzero; ++i) {
		sljit_set_label(o->zero[i].from, sljit_emit_label(C));
		sharc_jit_emit_slow_if(o, SLJIT_NOT_EQUAL, SLJIT_R0, 0);
		if (o->zero[i].flag)
			sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SJ_IMM32(o->zero[i].flag));
		sljit_set_label(sljit_emit_jump(C, SLJIT_JUMP), o->zero[i].back);
	}

	/* nothing was written in the state */
	slow = sljit_emit_label(C);
	for (i = 0; i < o->nslow; ++i)
		sljit_set_label(o->slow[i], slow);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, o->compute);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS1V(32), SLJIT_IMM, SLJIT_FUNC_ADDR(COMPUTE));
	sharc_jit_emit_load_astat(C);
	sljit_set_label(sljit_emit_jump(C, SLJIT_JUMP), o->back);
}

static void sharc_jit_emit_compute(sharc_jit_ctx* x, UINT32 compute)
{
	if (!compute)
		return;
	if (sharc_jit_emit_compute_native(x, compute))
		return;
	sljit_emit_op1(x->C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, compute);
	sljit_emit_icall(x->C, SLJIT_CALL, SLJIT_ARGS1V(32), SLJIT_IMM, SLJIT_FUNC_ADDR(COMPUTE));
	sharc_jit_emit_load_astat(x->C);
}

/**
 * The native form of SHIFT_OPERATION_IMM(); 0 when it has none. The
 * amounts are known, so only the value and SZ depend on the registers.
 */
static int sharc_jit_emit_shift_native(struct sljit_compiler* C, int shiftop, int data, int rn, int rx)
{
	int shift = (INT8)(data & 0xff);
	int bit = data & 0x3f;
	int len = (data >> 6) & 0x3f;
	int clear = 0; /* the value is zero */
	int write = 1;
	int merge = 0; /* the value is merged in Rn: 1 after the test for SZ, 2 before */
	UINT32 sv = 0;

	sljit_emit_op1(C, SLJIT_MOV32, SJ_ALU, 0, SJ_R(rx));

	switch (shiftop) {
	case 0x00 : /* LSHIFT */
	case 0x01 : /* ASHIFT */
	case 0x08 : /* OR LSHIFT */
		if (shift < 0) {
			if (shiftop == 0x01)
				sljit_emit_op2(C, SLJIT_ASHR32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, (shift > -32) ? -shift : 31);
			else if (shift > -32)
				sljit_emit_op2(C, SLJIT_LSHR32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, -shift);
			else
				clear = 1;
		} else if (shift >= 32)
			clear = 1;
		else if (shift > 0)
			sljit_emit_op2(C, SLJIT_SHL32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, shift);
		if (shift > 0)
			sv = SV;
		if (shiftop == 0x08)
			merge = 1;
		break;

	case 0x02 : /* ROT */
		if (shift & 31)
			sljit_emit_op2(C, SLJIT_ROTL32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, shift & 31);
		break;

	case 0x10 : /* FEXT */
	case 0x12 : /* FEXT, sign extended */
		if (bit + len > 32)
			sv = SV;
		if (len == 0 || bit >= 32)
			clear = 1;
		else if (bit + len >= 32 && (shiftop == 0x10 || sv)) {
			if (bit)
				sljit_emit_op2(C, SLJIT_LSHR32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, bit);
		} else {
			if (32 - len - bit)
				sljit_emit_op2(C, SLJIT_SHL32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, 32 - len - bit);
			if (32 - len)
				sljit_emit_op2(C, (shiftop == 0x12) ? SLJIT_ASHR32 : SLJIT_LSHR32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, 32 - len);
		}
		break;

	case 0x11 : /* FDEP */
	case 0x13 : /* FDEP, sign extended */
	case 0x19 : /* OR FDEP */
		if (bit + len > 32)
			sv = SV;
		if (len == 0 || bit >= 32)
			clear = 1;
		else {
			if (len < 32) {
				sljit_emit_op2(C, SLJIT_SHL32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, 32 - len);
				sljit_emit_op2(C, (shiftop == 0x13) ? SLJIT_ASHR32 : SLJIT_LSHR32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, 32 - len);
			}
			if (bit)
				sljit_emit_op2(C, SLJIT_SHL32, SJ_ALU, 0, SJ_ALU, 0, SLJIT_IMM, bit);
		}
		if (shiftop == 0x19)
			merge = 2;
		break;

	case 0x30 : /* BSET */
	case 0x31 : /* BCLR */
	case 0x32 : /* BTGL */
		if (data >= 32)
			sv = SV;
		else if (shiftop == 0x30)
			sljit_emit_op2(C, SLJIT_OR32, SJ_ALU, 0, SJ_ALU, 0, SJ_IMM32(1U << data));
		else if (shiftop == 0x31)
			sljit_emit_op2(C, SLJIT_AND32, SJ_ALU, 0, SJ_ALU, 0, SJ_IMM32(~(1U << data)));
		else
			sljit_emit_op2(C, SLJIT_XOR32, SJ_ALU, 0, SJ_ALU, 0, SJ_IMM32(1U << data));
		break;

	case 0x33 : /* BTST */
		write = 0;
		if (data >= 32) {
			clear = 1;
			sv = SV;
		} else
			sljit_emit_op2(C, SLJIT_AND32, SJ_ALU, 0, SJ_ALU, 0, SJ_IMM32(1U << data));
		break;

	default :
		return 0;
	}

	if (clear)
		sljit_emit_op1(C, SLJIT_MOV32, SJ_ALU, 0, SLJIT_IMM, 0);
	if (merge == 2)
		sljit_emit_op2(C, SLJIT_OR32, SJ_ALU, 0, SJ_ALU, 0, SJ_R(rn));

	sharc_jit_emit_clear_flags(C, SZ | SV | SS);
	if (sv)
		sljit_emit_op2(C, SLJIT_OR32, SJ_ASTAT, 0, SJ_ASTAT, 0, SJ_IMM32(sv));
	sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_Z, SJ_ALU, 0, SLJIT_IMM, 0);
	sharc_jit_emit_type_flag(C, SLJIT_EQUAL, SZ);

	if (merge == 1)
		sljit_emit_op2(C, SLJIT_OR32, SJ_ALU, 0, SJ_ALU, 0, SJ_R(rn));
	if (write)
		sljit_emit_op1(C, SLJIT_MOV32, SJ_R(rn), SJ_ALU, 0);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(astat), SJ_ASTAT, 0);
	return 1;
}

/**
 * The immediate shift of sharcop_imm_shift and sharcop_imm_shift_dreg_dmpm
 */
static void sharc_jit_emit_shift(sharc_jit_ctx* x, UINT64 op)
{
	struct sljit_compiler* C = x->C;
	int shiftop = (int)((op >> 16) & 0x3f);
	int data = (int)(((op >> 8) & 0xff) | ((op >> 19) & 0xf00));
	int rn = (int)((op >> 4) & 0xf);
	int rx = (int)(op & 0xf);

	if (sharc_jit_emit_shift_native(C, shiftop, data, rn, rx))
		return;
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, shiftop);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, data);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R2, 0, SLJIT_IMM, rn);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R3, 0, SLJIT_IMM, rx);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS4V(32, 32, 32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(SHIFT_OPERATION_IMM));
	sharc_jit_emit_load_astat(C);
}

/**
 * GET_UREG(ureg) into dst
 */
static void sharc_jit_emit_get_ureg(sharc_jit_ctx* x, int ureg, sljit_s32 dst)
{
	struct sljit_compiler* C = x->C;
	int g = (ureg >> 4) & 0xf, reg = ureg & 0xf;

	if (g == 0)
		sljit_emit_op1(C, SLJIT_MOV32, dst, 0, SJ_R(reg));
	else if (g == 1)
		sljit_emit_op1(C, SLJIT_MOV32, dst, 0, SJ_DAG(reg & 8, i, reg & 7));
	else if (g == 2 && reg < 8) /* M8-M15 are extended from 24 bits */
		sljit_emit_op1(C, SLJIT_MOV32, dst, 0, SJ_DAG(0, m, reg));
	else if (g == 3)
		sljit_emit_op1(C, SLJIT_MOV32, dst, 0, SJ_DAG(reg & 8, l, reg & 7));
	else if (g == 4)
		sljit_emit_op1(C, SLJIT_MOV32, dst, 0, SJ_DAG(reg & 8, b, reg & 7));
	else {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, ureg);
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS1(32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(GET_UREG));
		if (dst != SLJIT_R0)
			sljit_emit_op1(C, SLJIT_MOV32, dst, 0, SLJIT_R0, 0);
	}
}

/**
 * SET_UREG(ureg, src): src a saved register, R0 or an immediate
 */
static void sharc_jit_emit_set_ureg(sharc_jit_ctx* x, int ureg, sljit_s32 src, sljit_sw srcw)
{
	struct sljit_compiler* C = x->C;
	int g = (ureg >> 4) & 0xf, reg = ureg & 0xf;

	if (g == 0)
		sljit_emit_op1(C, SLJIT_MOV32, SJ_R(reg), src, srcw);
	else if (g == 1)
		sljit_emit_op1(C, SLJIT_MOV32, SJ_DAG(reg & 8, i, reg & 7), src, srcw);
	else if (g == 2)
		sljit_emit_op1(C, SLJIT_MOV32, SJ_DAG(reg & 8, m, reg & 7), src, srcw);
	else if (g == 3)
		sljit_emit_op1(C, SLJIT_MOV32, SJ_DAG(reg & 8, l, reg & 7), src, srcw);
	else if (g == 4) {
		/* loading B also loads I */
		sljit_emit_op1(C, SLJIT_MOV32, SJ_DAG(reg & 8, b, reg & 7), src, srcw);
		sljit_emit_op1(C, SLJIT_MOV32, SJ_DAG(reg & 8, i, reg & 7), src, srcw);
	} else {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, src, srcw);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, ureg);
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2V(32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(SET_UREG));
	}
}

/**
 * R0 holds a DM address: S3 = its word in the internal memory (the
 * block in bit 15, as data_2m maps it), or a jump to the slow path when
 * it is outside 0x20000-0x3ffff, or, for a write, over translated code.
 */
static void sharc_jit_emit_dm_word(sharc_jit_ctx* x, int write)
{
	struct sljit_compiler* C = x->C;

	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, 0x20000);
	x->slow[x->nslow++] = sljit_emit_cmp(C, SLJIT_GREATER_EQUAL | SLJIT_32, SLJIT_R1, 0, SLJIT_IMM, 0x20000);
	sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_IMM, 0x18000);
	sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_NOT_ZERO);
	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 15);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 0x7fff);
	sljit_emit_op2(C, SLJIT_OR32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_S3, 0, SLJIT_R0, 0);
	if (write) {
		sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)x->inst->jit_codemap);
		sljit_emit_op1(C, SLJIT_MOV_U8, SLJIT_R1, 0, SLJIT_MEM2(SLJIT_R1, SLJIT_S3), 0);
		x->slow[x->nslow++] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R1, 0, SLJIT_IMM, 0);
	}
}

#define SJ_MEM_WORD SLJIT_MEM2(SJ_BLOCK, SLJIT_S3), 2

/**
 * I += modifier (the M register 'mreg', or 'imm' when mreg < 0), kept in its circular buffer
 */
static void sharc_jit_emit_modify(sharc_jit_ctx* x, int pm, int i, int mreg, INT32 imm)
{
	struct sljit_compiler* C = x->C;
	struct sljit_jump* linear, * above, * inside, * wrap;

	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_DAG(pm, i, i));
	if (mreg >= 0)
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SJ_DAG(pm, m, mreg));
	else
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, imm);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_DAG(pm, i, i), SLJIT_R0, 0);

	/* the buffer is [B, B+L): an index at or after its end wraps down, one before its start wraps up */
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SJ_DAG(pm, l, i));
	linear = sljit_emit_cmp(C, SLJIT_EQUAL | SLJIT_32, SLJIT_R1, 0, SLJIT_IMM, 0);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R2, 0, SJ_DAG(pm, b, i));
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R3, 0, SLJIT_R2, 0, SLJIT_R1, 0);
	above = sljit_emit_cmp(C, SLJIT_LESS | SLJIT_32, SLJIT_R0, 0, SLJIT_R3, 0);
	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	wrap = sljit_emit_jump(C, SLJIT_JUMP);
	sljit_set_label(above, sljit_emit_label(C));
	inside = sljit_emit_cmp(C, SLJIT_GREATER_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_R2, 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_set_label(wrap, sljit_emit_label(C));
	sljit_emit_op1(C, SLJIT_MOV32, SJ_DAG(pm, i, i), SLJIT_R0, 0);
	{
		struct sljit_label* done = sljit_emit_label(C);
		sljit_set_label(linear, done);
		sljit_set_label(inside, done);
	}
}

/**
 * The native form of an instruction; 0 when it has none (it then runs in C)
 */
static int sharc_jit_emit_native(sharc_jit_ctx* x, UINT64 op)
{
	struct sljit_compiler* C = x->C;
	void (*h)(void) = sharc_op[(op >> 39) & 0x1ff];

	if (h == sharcop_nop)
		return 1;

	if (h == sharcop_compute) {
		UINT32 compute = op_get_compute(op);
		/* with no operation the condition has no effect */
		if (compute) {
			sharc_jit_emit_cond(x, op_get_cond(op));
			sharc_jit_emit_compute(x, compute);
		}
		return 1;
	}

	if (h == sharcop_compute_dm_to_dreg_immmod || h == sharcop_compute_dreg_to_dm_immmod) {
		int write = (h == sharcop_compute_dreg_to_dm_immmod);
		int u = (int)((op >> 38) & 0x1);
		int dreg = (int)((op >> 23) & 0xf);
		int i = (int)((op >> 41) & 0x7);
		INT32 mod = op_get_reladdr(op);

		/* the source register before the operation changes it */
		if (write)
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_S4, 0, SJ_R(dreg));
		sharc_jit_emit_cond(x, op_get_cond(op));
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_DAG(0, i, i));
		if (!u)
			sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, mod);
		sharc_jit_emit_dm_word(x, write);
		sharc_jit_emit_compute(x, op_get_compute(op));
		if (write)
			sljit_emit_op1(C, SLJIT_MOV32, SJ_MEM_WORD, SLJIT_S4, 0);
		else {
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_MEM_WORD);
			sljit_emit_op1(C, SLJIT_MOV32, SJ_R(dreg), SLJIT_R0, 0);
		}
		if (u)
			sharc_jit_emit_modify(x, 0, i, -1, mod);
		return 1;
	}

	if (h == sharcop_compute_ureg_dmpm_postmod || h == sharcop_compute_ureg_dmpm_premod) {
		int post = (h == sharcop_compute_ureg_dmpm_postmod);
		int i = (int)((op >> 41) & 0x7);
		int m = (int)((op >> 38) & 0x7);
		int g = (int)((op >> 32) & 0x1);
		int d = (int)((op >> 31) & 0x1);
		int ureg = (int)((op >> 23) & 0xff);

		/* program memory goes through C */
		if (g)
			return 0;
		sharc_jit_emit_cond(x, op_get_cond(op));
		if (d)
			sharc_jit_emit_get_ureg(x, ureg, SLJIT_S4);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_DAG(0, i, i));
		if (!post)
			sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SJ_DAG(0, m, m));
		sharc_jit_emit_dm_word(x, d);
		sharc_jit_emit_compute(x, op_get_compute(op));
		if (d)
			sljit_emit_op1(C, SLJIT_MOV32, SJ_MEM_WORD, SLJIT_S4, 0);
		else {
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_S4, 0, SJ_MEM_WORD);
			sharc_jit_emit_set_ureg(x, ureg, SLJIT_S4, 0);
		}
		if (post)
			sharc_jit_emit_modify(x, 0, i, m, 0);
		return 1;
	}

	if (h == sharcop_imm_shift_dreg_dmpm) {
		int i = (int)((op >> 41) & 0x7);
		int m = (int)((op >> 38) & 0x7);
		int g = (int)((op >> 32) & 0x1);
		int d = (int)((op >> 31) & 0x1);
		int dreg = (int)((op >> 23) & 0xf);

		/* program memory goes through C */
		if (g)
			return 0;
		sharc_jit_emit_cond(x, op_get_cond(op));
		/* the source register before the shift changes it */
		if (d)
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_S4, 0, SJ_R(dreg));
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_DAG(0, i, i));
		sharc_jit_emit_dm_word(x, d);
		sharc_jit_emit_shift(x, op);
		if (d)
			sljit_emit_op1(C, SLJIT_MOV32, SJ_MEM_WORD, SLJIT_S4, 0);
		else {
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_MEM_WORD);
			sljit_emit_op1(C, SLJIT_MOV32, SJ_R(dreg), SLJIT_R0, 0);
		}
		sharc_jit_emit_modify(x, 0, i, m, 0);
		return 1;
	}

	if (h == sharcop_compute_ureg_to_ureg) {
		sharc_jit_emit_cond(x, op_get_cond_ureg(op));
		sharc_jit_emit_get_ureg(x, op_get_ureg_src(op), SLJIT_S4);
		sharc_jit_emit_compute(x, op_get_compute(op));
		sharc_jit_emit_set_ureg(x, op_get_ureg_dst(op), SLJIT_S4, 0);
		return 1;
	}

	if (h == sharcop_imm_to_ureg) {
		sharc_jit_emit_set_ureg(x, (int)((op >> 32) & 0xff), SLJIT_IMM, (sljit_s32)(UINT32)op);
		return 1;
	}

	if (h == sharcop_dm_to_ureg_direct || h == sharcop_ureg_to_dm_direct) {
		int write = (h == sharcop_ureg_to_dm_direct);
		int ureg = (int)((op >> 32) & 0xff);
		UINT32 address = (UINT32)op;
		UINT32 word;

		/* elsewhere through C */
		if (address < 0x20000 || address >= 0x40000)
			return 0;
		word = ((address & 0x18000) ? 0x8000 : 0) | (address & 0x7fff);
		if (write) {
			sljit_emit_op1(C, SLJIT_MOV_U8, SLJIT_R0, 0, SLJIT_MEM0(), (sljit_sw) & x->inst->jit_codemap[word]);
			x->slow[x->nslow++] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0);
			sharc_jit_emit_get_ureg(x, ureg, SLJIT_R0);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SJ_BLOCK), word * 4, SLJIT_R0, 0);
		} else {
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_S4, 0, SLJIT_MEM1(SJ_BLOCK), word * 4);
			sharc_jit_emit_set_ureg(x, ureg, SLJIT_S4, 0);
		}
		return 1;
	}

	if (h == sharcop_dm_to_ureg_indirect || h == sharcop_ureg_to_dm_indirect) {
		int write = (h == sharcop_ureg_to_dm_indirect);
		int ureg = (int)((op >> 32) & 0xff);
		int i = (int)((op >> 41) & 0x7);

		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_DAG(0, i, i));
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, (sljit_s32)(UINT32)op);
		sharc_jit_emit_dm_word(x, write);
		if (write) {
			sharc_jit_emit_get_ureg(x, ureg, SLJIT_R0);
			sljit_emit_op1(C, SLJIT_MOV32, SJ_MEM_WORD, SLJIT_R0, 0);
		} else {
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_S4, 0, SJ_MEM_WORD);
			sharc_jit_emit_set_ureg(x, ureg, SLJIT_S4, 0);
		}
		return 1;
	}

	if (h == sharcop_compute_modify) {
		sharc_jit_emit_cond(x, op_get_cond(op));
		sharc_jit_emit_compute(x, op_get_compute(op));
		sharc_jit_emit_modify(x, (int)((op >> 38) & 0x1), (int)((op >> 30) & 0x7), (int)((op >> 27) & 0x7), 0);
		return 1;
	}

	if (h == sharcop_modify) {
		sharc_jit_emit_modify(x, (int)((op >> 38) & 0x1), (int)((op >> 32) & 0x7), -1, (INT32)(UINT32)op);
		return 1;
	}

	if (h == sharcop_imm_shift) {
		sharc_jit_emit_cond(x, op_get_cond(op));
		sharc_jit_emit_shift(x, op);
		return 1;
	}

	return 0;
}

/**
 * The instruction through its C, as the interpreter runs it. The cycle
 * count is up to date, as a driver handler may look at the time. A stall
 * (nothing committed), and the cases in which the rest of the block is the
 * dispatcher's, jump to the exits of the instruction.
 */
static void sharc_jit_emit_c(sharc_jit_ctx* x, int i)
{
	struct sljit_compiler* C = x->C;
	UINT64 op = x->ops[i];

	if (x->kind[i] == SJ_PURE_MEM) {
		/* a handler may also end the timeslice: the count is kept to see a change */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S1), 0);
		sljit_emit_op1(C, SLJIT_MOV32, SJ_LOCAL_ICOUNT, SLJIT_R0, 0);
		/* and look at the PC */
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(pc), SLJIT_IMM, x->pc + i);
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(stalled), SLJIT_IMM, 0);
	}

	sharc_jit_emit_opcode(C, op);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS0V(), SLJIT_IMM, SLJIT_FUNC_ADDR(sharc_op[(op >> 39) & 0x1ff]));

	if (x->kind[i] == SJ_PURE_MEM) {
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(pf_rvalid), SLJIT_IMM, 0);
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(pf_wvalid), SLJIT_IMM, 0);
		/* with ASTAT in its register still the one before the instruction */
		x->exit[i].stall = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SJ_REG(stalled), SLJIT_IMM, 0);
		/* code written, an external write stalled the bus or a handler ended the timeslice */
		if (i < x->n - 1) {
			x->exit[i].after[0] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_MEM0(), (sljit_sw) & x->inst->jit_dirty, SLJIT_IMM, 0);
			x->exit[i].after[1] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SJ_REG(write_stalled), SLJIT_IMM, 0);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_LOCAL_ICOUNT);
			x->exit[i].after[2] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_MEM1(SLJIT_S1), 0, SLJIT_R0, 0);
		}
	}

	if (x->version[i + 1] != x->version[i])
		sharc_jit_emit_load_astat(C);
}

/**
 * Whether an instruction that does not end the block may change ASTAT
 */
static int sharc_jit_sets_astat(UINT64 op)
{
	void (*h)(void) = sharc_op[(op >> 39) & 0x1ff];

	if (h == sharcop_nop || h == sharcop_modify || h == sharcop_imm_to_ureg || h == sharcop_imm_to_dmpm ||
		h == sharcop_direct_jump || h == sharcop_relative_jump || h == sharcop_direct_call || h == sharcop_relative_call ||
		h == sharcop_dm_to_ureg_direct || h == sharcop_pm_to_ureg_direct || h == sharcop_dm_to_ureg_indirect || h == sharcop_pm_to_ureg_indirect ||
		h == sharcop_ureg_to_dm_direct || h == sharcop_ureg_to_pm_direct || h == sharcop_ureg_to_dm_indirect || h == sharcop_ureg_to_pm_indirect)
		return 0;
	if (h == sharcop_imm_shift || h == sharcop_imm_shift_dreg_dmpm)
		return 1;
	return op_get_compute(op) != 0;
}

/**
 * The delayed branch: NFADDR is the address after the two delay slots
 */
static void sharc_jit_emit_branch(sharc_jit_ctx* x, int i)
{
	struct sljit_compiler* C = x->C;
	UINT64 op = x->ops[i];
	UINT32 pc = x->pc + i;
	void (*h)(void) = sharc_op[(op >> 39) & 0x1ff];
	int direct = (h == sharcop_direct_jump || h == sharcop_relative_jump);

	if (!direct && ((h != sharcop_indirect_jump && h != sharcop_relative_jump_compute) || op_get_compute(op))) {
		sharc_jit_emit_opcode(C, op);
		sharc_jit_emit_linear(C, pc);
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS0V(), SLJIT_IMM, SLJIT_FUNC_ADDR(h));
		if (x->version[i + 1] != x->version[i])
			sharc_jit_emit_load_astat(C);
		return;
	}

	x->skip = 0;
	if (op_get_cond(op) != 0x1f) {
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(nfaddr), SLJIT_IMM, pc + 3);
		sharc_jit_emit_cond(x, op_get_cond(op));
	}
	if (h == sharcop_indirect_jump) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_DAG(1, i, op_get_pmi(op)));
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SJ_DAG(1, m, op_get_pmm(op)));
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(nfaddr), SLJIT_R0, 0);
	} else {
		UINT32 address = (UINT32)(op & 0xffffff);

		if (h == sharcop_relative_jump)
			address = pc + sext32(address, 24);
		else if (h == sharcop_relative_jump_compute)
			address = pc + op_get_reladdr(op);
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(nfaddr), SLJIT_IMM, (sljit_s32)address);
	}
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(delay_slot1), SLJIT_IMM, pc);
	sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(delay_slot2), SLJIT_IMM, pc + 1);
	if (x->skip)
		sljit_set_label(x->skip, sljit_emit_label(C));
}

/**
 * The exit of a stalled instruction: the interpreter's rewind, and the timeslice is over
 */
static void sharc_jit_emit_stalled(sharc_jit_ctx* x, int i)
{
	struct sljit_compiler* C = x->C;

	sharc_jit_emit_pipeline(x, i - 1);
	if (i == 0) {
		/* the PC is not always the previous address */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_LOCAL_PC);
		sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(pc), SLJIT_R0, 0);
	}
	sharc_jit_emit_history(x, i, i);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S1), 0, SLJIT_IMM, 0);
	sljit_emit_return_void(C);
}

/**
 * Compiles the block at 'pc', that ends before 'lend'
 */
static void* sharc_jit_compile(UINT32 pc, UINT32 lend)
{
	sharc_instance* inst = sharc_cur;
	static sharc_jit_ctx ctx;
	sharc_jit_ctx* x = &ctx;
	struct sljit_compiler* C;
	struct sljit_jump* full_stall = 0;
	UINT8 saved[SHARC_JIT_MAX_BLOCK + 1]; /* the values of ASTAT read by the history of an exit */
	int n, i, k, synced = 0;
	void* code;

	memset(x, 0, sizeof(*x));
	memset(saved, 0, sizeof(saved));

	/*
	 * The instructions of the block: the registers and memory ones, up to the
	 * delay slots of a branch, and at most one other at the end.
	 */
	x->branch = SHARC_JIT_MAX_BLOCK;
	for (n = 0; n < SHARC_JIT_MAX_BLOCK && n <= x->branch + 2 && pc + n != lend && sharc_jit_pm_valid(pc + n); ++n) {
		x->ops[n] = pm_read48(pc + n);
		x->kind[n] = sharc_jit_kind(x->ops[n]);
		if (x->kind[n] == SJ_FULL) {
			if (n > x->branch || !sharc_jit_delayed(x->ops[n])) {
				++n;
				break;
			}
			x->branch = n;
			x->kind[n] = SJ_BRANCH;
		}
		x->version[n + 1] = x->version[n] + sharc_jit_sets_astat(x->ops[n]);
	}
	if (n == 0)
		return NULL;
	if (x->branch == n - 1) {
		/* no delay slot in the block */
		x->kind[n - 1] = SJ_FULL;
		x->branch = SHARC_JIT_MAX_BLOCK;
	}

	/* the block may leave at its end, and before or after an instruction reaching a handler */
	for (i = 0; i < n; ++i) {
		if ((x->kind[i] == SJ_PURE || x->kind[i] == SJ_BRANCH) && i != n - 1)
			continue;
		/* the last three before, and one more after it */
		for (k = i - 3; k <= i; ++k)
			if (k >= 0)
				saved[x->version[k]] = 1;
	}

	C = sljit_create_compiler(NULL);
	if (!C)
		return NULL;

	x->C = C;
	x->inst = inst;
	x->pc = pc;
	x->n = n;

	sljit_emit_enter(C, 0, SLJIT_ARGS3V(P, P, P), 5 | SLJIT_ENTER_FLOAT(3), 6, SJ_LOCAL_SIZE);
	if (x->kind[0] != SJ_PURE) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SJ_REG(pc));
		sljit_emit_op1(C, SLJIT_MOV32, SJ_LOCAL_PC, SLJIT_R0, 0);
	}
	sharc_jit_emit_load_astat(C);

	for (i = 0; i < n; ++i) {
		struct sljit_label* join;

		if (x->kind[i] == SJ_FULL) {
			sharc_jit_emit_opcode(C, x->ops[i]);
			sharc_jit_emit_cycles(C, i - synced);
			sharc_jit_emit_pipeline(x, i);
			sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS0(W), SLJIT_IMM, SLJIT_FUNC_ADDR(sharc_jit_full));
			full_stall = sljit_emit_cmp(C, SLJIT_NOT_EQUAL, SLJIT_R0, 0, SLJIT_IMM, 0);
			/* the register still has the value before the instruction */
			sharc_jit_emit_history(x, n, i);
			sljit_emit_return_void(C);
			break;
		}

		if (x->version[i + 1] != x->version[i] && saved[x->version[i]])
			sljit_emit_op1(C, SLJIT_MOV32, SJ_LOCAL_ASTAT(x->version[i]), SJ_ASTAT, 0);

		if (x->kind[i] == SJ_BRANCH) {
			sharc_jit_emit_branch(x, i);
			continue;
		}

		x->nslow = 0;
		x->skip = 0;
		if (!sharc_jit_emit_native(x, x->ops[i])) {
			if (x->kind[i] == SJ_PURE_MEM) {
				sharc_jit_emit_cycles(C, i - synced);
				synced = i;
			}
			sharc_jit_emit_c(x, i);
			continue;
		}

		join = sljit_emit_label(C);
		if (x->skip)
			sljit_set_label(x->skip, join);
		if (x->nslow) {
			x->mem[x->nmem].slow[0] = x->slow[0];
			x->mem[x->nmem].slow[1] = x->slow[1];
			x->mem[x->nmem].nslow = x->nslow;
			x->mem[x->nmem].i = i;
			x->mem[x->nmem].synced = synced;
			x->mem[x->nmem].back = join;
			++x->nmem;
		}
	}

	/* the end of a block of registers and memory instructions */
	if (x->kind[n - 1] != SJ_FULL) {
		sharc_jit_emit_cycles(C, n - synced);
		sharc_jit_emit_pipeline(x, n - 1);
		sharc_jit_emit_history(x, n, n);
		sljit_emit_return_void(C);
	}

	/* the uncommon paths */
	for (k = 0; k < x->nop; ++k)
		sharc_jit_emit_compute_slow(&x->op[k]);

	for (k = 0; k < x->nmem; ++k) {
		struct sljit_label* slow = sljit_emit_label(C);

		for (i = 0; i < x->mem[k].nslow; ++i)
			sljit_set_label(x->mem[k].slow[i], slow);
		/* the count is up to date only during the instruction: the common path does not change it */
		i = x->mem[k].i;
		sharc_jit_emit_cycles(C, i - x->mem[k].synced);
		sharc_jit_emit_c(x, i);
		sharc_jit_emit_cycles(C, x->mem[k].synced - i);
		sljit_set_label(sljit_emit_jump(C, SLJIT_JUMP), x->mem[k].back);
	}

	for (i = 0; i < n; ++i) {
		if (x->exit[i].after[0]) {
			struct sljit_label* l = sljit_emit_label(C);

			sljit_set_label(x->exit[i].after[0], l);
			sljit_set_label(x->exit[i].after[1], l);
			sljit_set_label(x->exit[i].after[2], l);
			/* the count was brought up to date before the instruction */
			sharc_jit_emit_cycles(C, 1);
			sharc_jit_emit_pipeline(x, i);
			/* ASTAT was not loaded again */
			sharc_jit_emit_history(x, i + 1, i);
			sljit_emit_return_void(C);
		}
		if (x->exit[i].stall) {
			sljit_set_label(x->exit[i].stall, sljit_emit_label(C));
			sljit_emit_op1(C, SLJIT_MOV32, SJ_REG(stalled), SLJIT_IMM, 0);
			sharc_jit_emit_stalled(x, i);
		}
	}
	if (full_stall) {
		sljit_set_label(full_stall, sljit_emit_label(C));
		/* NFADDR had already moved over the instruction in a delay slot */
		if (n - 1 > x->branch)
			sljit_emit_op2(C, SLJIT_SUB32, SJ_REG(nfaddr), SJ_REG(nfaddr), SLJIT_IMM, n - 1 - x->branch);
		sharc_jit_emit_stalled(x, n - 1);
	}

	code = sljit_generate_code(C, 0, NULL);
	sljit_free_compiler(C);

	if (code) {
		inst->jit_len[pc - SHARC_JIT_PM_BASE] = n;
		for (i = 0; i < n; ++i)
			sharc_jit_mark(pc + i);
	}
	return code;
}

/**
 * Runs the block at DADDR, the next instruction, when the state allows
 * it. Returns 0 when the interpreter has to run the next instruction.
 */
static int sharc_jit_run(void)
{
	sharc_instance* inst = sharc_cur;
	UINT32 a = m_core->daddr;
	UINT32 lend;
	void* code;

	if (inst->jit_dirty)
		sharc_jit_free(inst);

	/* no delayed branch pending, no write latency or DMA to step at each instruction */
	if (m_core->faddr != a + 1 || m_core->nfaddr != a + 2)
		return 0;
	if (m_core->systemreg_latency_cycles > 0 || (m_core->dma_status & ((1 << 6) | (1 << 7))))
		return 0;
	if (!sharc_jit_pm_valid(a))
		return 0;

	lend = (m_core->stky & LSEM) ? 0xffffffff : m_core->laddr.addr;
	if (lend == a)
		return 0;

	code = inst->jit_code[a - SHARC_JIT_PM_BASE];
	if (code && lend - a < inst->jit_len[a - SHARC_JIT_PM_BASE]) {
		/*
		 * The current loop ends inside the block, and the interpreter has to run
		 * the loop step there: from now on the block is shorter.
		 */
		sljit_free_code(code, NULL);
		inst->jit_code[a - SHARC_JIT_PM_BASE] = NULL;
		code = NULL;
	}
	if (!code) {
		code = sharc_jit_compile(a, lend);
		if (!code)
			return 0;
		inst->jit_code[a - SHARC_JIT_PM_BASE] = code;
	}

	((sharc_jit_func)code)(&inst->regs, &sharc_icount, &inst->block[0][0]);
	return 1;
}

/**
 * A loaded state: the internal memory changed
 */
static void sharc_jit_postload(void)
{
	int i;
	for (i = 0; i < SHARC_MAX_INSTANCES; ++i)
		if (sharc_instances[i] && sharc_instances[i]->jit_code)
			sharc_instances[i]->jit_dirty = 1;
}

static void sharc_jit_init(sharc_instance* inst)
{
	static int postload_registered;

	if (!options.jit)
		return;

	inst->jit_code = calloc(SHARC_JIT_PM_SIZE, sizeof(inst->jit_code[0]));
	inst->jit_len = calloc(SHARC_JIT_PM_SIZE, sizeof(inst->jit_len[0]));
	inst->jit_codemap = calloc(2 * 0x8000, sizeof(inst->jit_codemap[0]));
	if (!inst->jit_code || !inst->jit_len || !inst->jit_codemap) {
		free(inst->jit_code);
		free(inst->jit_len);
		free(inst->jit_codemap);
		inst->jit_code = NULL;
		inst->jit_len = NULL;
		inst->jit_codemap = NULL;
		return;
	}

	sharc_jit_enabled = 1;
	if (!postload_registered) {
		postload_registered = 1;
		state_save_register_func_postload(sharc_jit_postload);
	}
}

static void sharc_jit_exit(void)
{
	int i;
	for (i = 0; i < SHARC_MAX_INSTANCES; ++i) {
		sharc_instance* inst = sharc_instances[i];
		if (inst && inst->jit_code) {
			sharc_jit_free(inst);
			free(inst->jit_code);
			free(inst->jit_len);
			free(inst->jit_codemap);
			inst->jit_code = NULL;
			inst->jit_len = NULL;
			inst->jit_codemap = NULL;
		}
	}
	sharc_jit_enabled = 0;
}

#else   /* !SHARC_JIT_SUPPORTED */

static void sharc_jit_code_written(void) { }

#endif  /* SHARC_JIT_SUPPORTED */

