// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * SLJIT recompiler for the SH7091.
 *
 * Optimizations, in the order they were made (speeds from the mslug6 and
 * fotns playbacks):
 * - Native integer ALU (shared with the SH-3 in sh_jit_alu.h), memory moves
 *   with a direct path to the fast RAM, PC-relative loads and branches. The
 *   other instructions run in the interpreter through a step helper.
 * - Signatures run in C: BRA to itself, the Atomiswave poll and retry loops,
 *   and the 32 step DIV1 division.
 * - A small table of recent blocks ahead of the 4 way block cache.
 * - No check of the block code against RAM: the whole cache is flushed when
 *   the software invalidates the instruction cache with CCR.ICI, as the
 *   NAOMI and Atomiswave BIOS do after loading the game.
 * - Block chaining without returning to the dispatcher, then one lookup
 *   shared by all exits: the lookup repeated at each exit made about 170
 *   bytes of code per SH-4 instruction.
 * - Single precision FPU operations, the store queue writes, MOVA, MUL.L,
 *   DIV0S and SUBC, and the memory moves in the delay slots.
 * - ADDC, that was four fifths of the instructions run by the interpreter
 *   in the Sega Hikaru games.
 * - The wait loop of the slave CPU of the Sega Hikaru, run in C.
 * - No opcode copy in the block table, read again from RAM by the native
 *   division: 96 to 32 bytes per block, about +2%.
 * - Blocks continuing after the conditional branches, up to 128
 *   instructions, with the branches inside the block staying there:
 *   mslug6 147% to 156%.
 * - No limit to the code memory, also in the SH-2, SH-3 and PSX JITs.
 * - Exits linked straight to the compiled target. The last block compiled
 *   with targets missing is compiled again when one of them arrives. An
 *   evicted block keeps its code, so the links into it stay valid: half the
 *   lookups, +2% to +4.5%.
 * - Fast RAM base in a register, no EA store and one range check for each
 *   access: +4% to +6%.
 * - Cycles charged once for each sequence instead of after each
 *   instruction, letting the timeslice overshoot: +5% to +6%.
 * - Compares and tests fused with the BT or BF that follows: the branch
 *   jumps on the host flags and each path sets T as a constant: +1% to +2%.
 *
 * Tried and dropped:
 * - Checking the block code against RAM before running it, removed for the
 *   flush on CCR.ICI.
 * - PC-relative loads compiled as immediates: the games write their
 *   constant pools without CCR.ICI (variables of the Atomiswave library,
 *   NAOMI boot code), and sprtshot crashed.
 * - Links with back references, lists or fixed arrays of sources, undone
 *   by evicting the sources in cascade: the recompilations revived stale
 *   links, with hundreds of thousands of evictions, slower than no links.
 * - One preallocated code area of 32 or 64 MB: the retired code wastes it,
 *   forcing a limit and full flushes. The code is allocated for each block,
 *   with SLJIT_SINGLE_THREADED.
 * - The code size limit of 32 MB, which flushed the whole cache during the
 *   fotns gameplay.
 * - The SH-4 registers most used in each block kept in host registers (7 on
 *   x86-64, 6 on ARM32, 16 on ARM64): loaded at the entry, written back if
 *   changed before an exit or a helper. It removed about half the accesses
 *   to sh4.r, but the loads and writebacks at each block entry and exit cost
 *   as much: -3% on x86-64, +0.5% to +1% on the Raspberry Pi 4 (ARM32).
 */

/*
 * Differences from MAME:
 * AdvanceMAME supplies the SLJIT recompiler, with a separate cache for
 * each SH-4 CPU to keep different RAM and store-queue mappings independent.
 */

#if SLJIT_MAME_SUPPORTED

#define JIT_MAX_BLOCK 128
#define JIT_RECENT_SIZE (1 << 10)
#define JIT_DIV_WORDS (1 + 32 * 2)

enum {
	JIT_IDLE_BRA = 1,
	JIT_IDLE_POLL,
	JIT_IDLE_RETRY,
	JIT_IDLE_WAIT,
	JIT_DIVISION
};

struct jit_block {
	void* code;
	void* entry; /* where a block leaving for this one jumps in, after the prologue; 0 if none */
	UINT32 pc;
	UINT16 len; /* 1 for a compiled block, which runs with any cycle left, as the lookup compares them */
	UINT8 valid;
	UINT8 idle;
};

#define JIT_TABLE_SIZE (1 << 16)
#define JIT_CACHE_WAYS 4
#define JIT_CACHE_NAME "sh4"
#define JIT_CACHE_PC_SHIFT 1
#define JIT_CACHE_XOR_SHIFT 17
/*
 * An evicted block keeps its code: the blocks that jump straight into it
 * stay valid, as the SH-4 discards a block only for a new one. New code
 * comes with the instruction cache invalidation, after which no block
 * reaches the old code. The memory is never released.
 */
#define JIT_CACHE_FREE_CODE(code)
#define JIT_CACHE_CHAIN 1
#include "../jitcache.h"

typedef void (SLJIT_FUNC* jit_func)(void);

/**
 * A translated block embeds the RAM and store-queue offsets of one CPU.
 * Keep the caches separate because both processors on Gaelco boards execute
 * at the same addresses in different RAM.
 */
struct sh4_jit_context {
	struct jit_cache blocks;
	struct jit_block* recent[JIT_RECENT_SIZE];
	struct jit_block* pending;
	UINT32 pending_pc;
	UINT32 wanted[JIT_MAX_BLOCK + 2], pending_wanted[JIT_MAX_BLOCK + 2];
	unsigned wanted_count, pending_count;
	UINT32 ram_start, ram_end, ram_mirror;
	int retry_attempted;
	int flush_pending;
	UINT8* sq_ram;
};

static struct sh4_jit_context jit_contexts[MAX_CPU];
static struct sh4_jit_context* jit_context;

#define jit_blocks (jit_context->blocks)
#define jit_recent (jit_context->recent)
#define jit_pending (jit_context->pending)
#define jit_pending_pc (jit_context->pending_pc)
#define jit_wanted (jit_context->wanted)
#define jit_pending_wanted (jit_context->pending_wanted)
#define jit_wanted_count (jit_context->wanted_count)
#define jit_pending_count (jit_context->pending_count)
#define jit_ram_start (jit_context->ram_start)
#define jit_ram_end (jit_context->ram_end)
#define jit_ram_mirror (jit_context->ram_mirror)
#define jit_retry_attempted (jit_context->retry_attempted)
#define jit_flush_pending (jit_context->flush_pending)
#define jit_sq_ram (jit_context->sq_ram)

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
#define JRAM SLJIT_S2 /* sh4.fastram, set once with the fast RAM range */
#define SR_T T
#define SR_M M
#define SR_Q Q
#include "../sh_jit_alu.h"

static void jit_build_chain(void);

static void sh4_jit_init(int cpunum)
{
	jit_context = &jit_contexts[cpunum];
	if (options.jit && !jit_blocks.table) {
		jit_cache_init(&jit_blocks);
		jit_build_chain();
	}
}

static void sh4_jit_prepare(void)
{
	jit_context = &jit_contexts[sh4.cpunum];
	jit_retry_attempted = 0;
	if (!jit_sq_ram)
		jit_sq_ram = memory_get_write_ptr(cpu_getactivecpu(), ADDRESS_SPACE_PROGRAM, 0xe0000000);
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
	jit_context = &jit_contexts[sh4.cpunum];
	memset(jit_recent, 0, sizeof(jit_recent));
	jit_cache_clear(&jit_blocks);
	jit_cache_exit(&jit_blocks);
	memset(jit_context, 0, sizeof(*jit_context));
}

/**
 * Control transfers terminate a block, with their delay slot when supported.
 */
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
		return (op & 15) == 7; /* MUL.L */
	case 2 :
		return (op & 15) >= 7 && (op & 15) != 12; /* from DIV0S */
	case 3 :
		switch (op & 15) {
		case 0 : case 2 : case 3 : case 6 : case 7 : case 8 : case 10 : case 12 : case 14 :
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
		return (op & 0xc00) == 0x800 || (op & 0xf00) == 0x700; /* MOVA */
	}
	return 0;
}

/**
 * The interpreter takes one more cycle for MUL.L.
 */
static int jit_alu_cycles(UINT16 op)
{
	return (op >> 12) == 0 && (op & 15) == 7 ? 2 : 1;
}

/**
 * A delay slot runs with PC at the branch target in the interpreter, which MOVA reads.
 */
static int jit_is_slot_alu(UINT16 op)
{
	return jit_is_alu(op) && (op & 0xff00) != 0xc700;
}

static sljit_u32 SLJIT_FUNC sh4_jit_step(sljit_u32 op, sljit_u32 pc)
{
	sh4.ppc = pc;
	sh4.pc = pc + 2;
	sh4_execute_opcode((UINT16)op);

	/* stop after the instruction cache invalidation, the next blocks can be stale */
	return sh4.sh4_icount <= 0 || sh4.pc != pc + 2 || sh4.delay || jit_flush_pending;
}

/**
 * Run a delay slot as the interpreter does after its branch: PC stays at the
 * branch target. An interrupt taken after the slot moves PC and stops the block.
 */
static sljit_u32 SLJIT_FUNC sh4_jit_slot_step(sljit_u32 op, sljit_u32 pc)
{
	UINT32 target = sh4.pc;

	sh4.ppc = pc;
	sh4.delay = 0;
	sh4_execute_opcode((UINT16)op);

	return sh4.sh4_icount <= 0 || sh4.pc != target || sh4.delay || jit_flush_pending;
}

static UINT8* jit_literal_ram(UINT16 op, UINT32 pc)
{
	int size = (op >> 12) == 9 ? 2 : 4;
	UINT32 ea = ((pc + 4) & ~(UINT32)(size - 1)) + (op & 0xff) * size;
	return sh4_ram_address(sh4_bus_address(ea));
}

static void jit_emit_literal(struct sljit_compiler* C, UINT16 op, UINT32 pc)
{
	sljit_emit_op1(C, (op >> 12) == 9 ? SLJIT_MOV32_S16 : SLJIT_MOV32,
		SLJIT_R0, 0, SLJIT_MEM1(JRAM), jit_literal_ram(op, pc) - sh4.fastram);
	sljit_emit_op1(C, SLJIT_MOV32, JR((op >> 8) & 15), SLJIT_R0, 0);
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

/**
 * All blocks and the shared lookup have this frame: a chained jump enters after it.
 */
static void jit_emit_enter(struct sljit_compiler* C)
{
	sljit_emit_enter(C, 0, SLJIT_ARGS0V(), 3 | SLJIT_ENTER_FLOAT(1), 3, 0);
}

static void jit_build_chain(void)
{
	struct sljit_compiler* C = sljit_create_compiler(NULL);

	jit_emit_enter(C);
	jit_cache_build_chain(&jit_blocks, C, JICOUNT, jit_emit_return);
	sljit_free_compiler(C);
}

/**
 * Jump into the block compiled at the new PC, with the cycles still in
 * JICOUNT, when some are left; otherwise return. The block ends here.
 * Use it only with no delay slot pending. An interrupt cannot be waiting:
 * native code does not change the SR mask, and the helper stops the block
 * when an instruction it runs raises one.
 */
static void jit_emit_chain(struct sljit_compiler* C, sljit_s32 src, sljit_sw srcw)
{
	jit_cache_emit_chain_jump(&jit_blocks, C, src, srcw);
}

/**
 * Leave for the fixed target, with the CPU state already stored: straight
 * into its block when it is compiled and cycles are left, as the lookup
 * checks, otherwise through the lookup.
 */
static void jit_emit_exit(struct sljit_compiler* C, UINT32 target)
{
	struct jit_block* to = jit_cache_find(&jit_blocks, target);

	if (to && to->entry)
		sljit_set_target(sljit_emit_cmp(C, SLJIT_SIG_GREATER | SLJIT_32, JICOUNT, SLJIT_IMM, 0),
			(sljit_uw)to->entry);
	else if (!to)
		jit_wanted[jit_wanted_count++] = target;
	jit_emit_chain(C, SLJIT_IMM, (sljit_s32)target);
}

/**
 * A block charges the cycles of a sequence before running it. The step gives
 * back 'charged', the cycles of this instruction and of the ones after it in
 * the sequence, and takes 'rest' again, for those after it, when it goes on.
 * C memory handlers can inspect or shorten the CPU timeslice.
 */
static struct sljit_jump* jit_emit_step(struct sljit_compiler* C, UINT16 op, UINT32 addr, sljit_sw func,
	int charged, int rest)
{
	struct sljit_jump* stopped;

	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, op);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, (sljit_s32)addr);
	if (charged)
		sljit_emit_op2(C, SLJIT_ADD32, JMEM(sh4_icount), JICOUNT, SLJIT_IMM, charged);
	else
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(sh4_icount), JICOUNT);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(32, 32, 32), SLJIT_IMM, func);
	sljit_emit_op1(C, SLJIT_MOV32, JICOUNT, JMEM(sh4_icount));
	stopped = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_R0, 0, SLJIT_IMM, 0);
	if (rest)
		sljit_emit_op2(C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, rest);
	return stopped;
}

static struct sljit_jump* jit_emit_helper(struct sljit_compiler* C, UINT16 op, UINT32 addr, int charged, int rest)
{
	return jit_emit_step(C, op, addr, SLJIT_FUNC_ADDR(sh4_jit_step), charged, rest);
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
	struct sljit_jump* outside; /* taken for an address out of the fast RAM, in R0 */
	struct sljit_label* access; /* where the store queue path joins the RAM access */
};

/**
 * A single range check after the mask: the reserved P4 addresses that alias
 * the RAM through it, 0xec000000 and up, access the RAM too.
 */
static unsigned jit_emit_ram_move(struct sljit_compiler* C, struct jit_ram_move* move,
	struct sljit_jump** fallback)
{
	int size = move->size;
	int alignment = MIN(size, 4);
	unsigned count = 0;

	if (move->indexed)
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->base, JR(0));
	else if (move->disp)
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->base, SLJIT_IMM, move->disp);
	else
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->base);

	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R0, 0,
		SLJIT_IMM, AM & ~sh4.fastram_mirror & ~(alignment - 1));
	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, sh4.fastram_start);
	move->outside = sljit_emit_cmp(C, SLJIT_GREATER | SLJIT_32, SLJIT_R1, 0,
			SLJIT_IMM, sh4.fastram_end - sh4.fastram_start - (size - alignment));
	/* a load has no other fast path */
	if (!move->store)
		fallback[count++] = move->outside;

	sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R1, 0, SLJIT_R1, 0);
	move->access = sljit_emit_label(C);
	if (size == 8)
		sljit_emit_op2(C, SLJIT_ADD, SLJIT_R2, 0, JRAM, 0, SLJIT_R1, 0);
	if (move->store) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->reg);
		if (size == 8) {
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R2), 0, SLJIT_R0, 0);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_S0), move->reg + 4);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R2), 4, SLJIT_R0, 0);
		} else
			sljit_emit_op1(C, size == 1 ? SLJIT_MOV_U8 : size == 2 ? SLJIT_MOV_U16 : SLJIT_MOV32,
				SLJIT_MEM2(JRAM, SLJIT_R1), 0, SLJIT_R0, 0);
	} else if (size == 8) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R2), 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), move->reg, SLJIT_R0, 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R2), 4);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), move->reg + 4, SLJIT_R0, 0);
	} else {
		sljit_emit_op1(C, size == 1 ? SLJIT_MOV32_S8 : size == 2 ? SLJIT_MOV32_S16 : SLJIT_MOV32,
			SLJIT_R0, 0, SLJIT_MEM2(JRAM, SLJIT_R1), 0);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), move->reg, SLJIT_R0, 0);
	}
	if (move->update)
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_MEM1(SLJIT_S0), move->base, SLJIT_MEM1(SLJIT_S0), move->base, SLJIT_IMM, move->update);
	return count;
}

/**
 * Out of the RAM path, as a store out of the fast RAM jumps here with the
 * address in R0. The store queues are RAM in the internal map: a store there
 * writes them directly, as the vertex lists sent to the tile accelerator do.
 * Their offset is from the fast RAM base, for the same access.
 */
static unsigned jit_emit_queue_move(struct sljit_compiler* C, const struct jit_ram_move* move,
	struct sljit_jump** fallback)
{
	unsigned count = 0;

	if (!move->store)
		return 0;
	sljit_set_label(move->outside, sljit_emit_label(C));
	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, (sljit_s32)0xe0000000U);
	fallback[count++] = sljit_emit_cmp(C, SLJIT_GREATER_EQUAL | SLJIT_32,
			SLJIT_R1, 0, SLJIT_IMM, 0x04000000);
	/* a full width AND clears the bits above 32 left undefined by the 32 bit ADD */
	sljit_emit_op2(C, SLJIT_AND, SLJIT_R1, 0, SLJIT_R0, 0,
		SLJIT_IMM, 0x3f & ~(move->size == 8 ? 7 : MIN(move->size, 4) - 1));
	sljit_emit_op2(C, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)jit_sq_ram - (sljit_sw)sh4.fastram);
	sljit_set_label(sljit_emit_jump(C, SLJIT_JUMP), move->access);
	return count;
}

/**
 * With slot set, the move is the delay slot at addr of the branch just emitted,
 * and it completes the branch. 'rest' is the cycles charged for the
 * instructions after it.
 */
static void jit_emit_move(struct sljit_compiler* C, UINT16 op, UINT32 addr, int size, int slot,
	int rest, struct sljit_jump** stopped)
{
	unsigned group = op >> 12, low = op & 15;
	int n = (op >> 8) & 15, m = (op >> 4) & 15;
	struct jit_ram_move move, pair;
	struct sljit_jump* fallback[5], * done;
	struct sljit_label* slow;
	unsigned count = 0;
	int pairs_used = 0;

	if (group == 15) {
		int fr;
		struct sljit_jump* pairs, * scalar_done;

		move.store = low == 7 || low == 10 || low == 11;
		move.indexed = low == 6 || low == 7;
		move.base = JREG_OFFSET(move.store ? n : m);
		fr = move.store ? m : n;

		/* PR changes bank and word order in the interpreter. Keep that mode in C. */
		fallback[count++] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, JMEM(fpu_pr), SLJIT_IMM, 0);
		pairs = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, JMEM(fpu_sz), SLJIT_IMM, 0);

		move.size = 4;
		move.disp = low == 11 ? -4 : 0;
		move.update = low == 9 ? 4 : move.disp;
		move.reg = offsetof(struct sh4_state, fr) + fr * sizeof(UINT32);
		count += jit_emit_ram_move(C, &move, fallback + count);
		scalar_done = sljit_emit_jump(C, SLJIT_JUMP);

		sljit_set_label(pairs, sljit_emit_label(C));
		pair = move;
		pair.size = 8;
		pair.disp *= 2;
		pair.update *= 2;
		pair.reg = ((fr & 1) ? offsetof(struct sh4_state, xf) : offsetof(struct sh4_state, fr))
			+ (fr & 14) * sizeof(UINT32);
		count += jit_emit_ram_move(C, &pair, fallback + count);
		pairs_used = 1;
		sljit_set_label(scalar_done, sljit_emit_label(C));
	} else {
		unsigned sub = (op >> 8) & 15;
		int update = (group == 2 || group == 6) && (op & 4);

		move.size = size;
		move.indexed = 0;
		move.disp = 0;
		move.update = 0;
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
			move.reg = JREG_OFFSET(movca ? 0 : (move.store ? m : n));
			break;
		}
		}
		count = jit_emit_ram_move(C, &move, fallback);
	}

	if (slot) {
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(delay), SLJIT_IMM, 0);
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(ppc), SLJIT_IMM, (sljit_s32)addr);
	}
	done = sljit_emit_jump(C, SLJIT_JUMP);
	count += jit_emit_queue_move(C, &move, fallback + count);
	if (pairs_used)
		count += jit_emit_queue_move(C, &pair, fallback + count);
	slow = sljit_emit_label(C);
	for (unsigned i = 0; i < count; i++)
		sljit_set_label(fallback[i], slow);
	*stopped = jit_emit_step(C, op, addr, slot ? SLJIT_FUNC_ADDR(sh4_jit_slot_step) : SLJIT_FUNC_ADDR(sh4_jit_step),
			rest + 1, rest);
	sljit_set_label(done, sljit_emit_label(C));
}

#define JFR(n) SLJIT_MEM1(SLJIT_S0), (sljit_sw)(offsetof(struct sh4_state, fr) + (n) * sizeof(UINT32))

static const float jit_float_limit = 2147483648.0f;

enum {
	JIT_FPU_ANY = 1, /* the same in every FPSCR mode */
	JIT_FPU_SINGLE, /* native only with PR = 0, the interpreter runs the double precision */
	JIT_FPU_MOVE /* FMOV FRm,FRn: native with PR = 0, a register pair with SZ = 1 */
};

/**
 * FPU operations without memory access, as the interpreter runs them in single precision.
 */
static int jit_fpu_kind(UINT16 op)
{
	if ((op & 0xf0ff) == 0x405a || (op & 0xf0ff) == 0x005a)
		return JIT_FPU_ANY; /* LDS Rm,FPUL; STS FPUL,Rn */
	if ((op >> 12) != 15)
		return 0;
	switch (op & 15) {
	case 0 : case 1 : case 2 : case 3 : case 4 : case 5 : case 14 :
		return JIT_FPU_SINGLE;
	case 12 :
		return JIT_FPU_MOVE;
	case 13 :
		switch (op & 0xff) {
		/* PR selects which word of a double FSTS, FLDS, FLDI0 and FLDI1 access */
		case 0x0d : case 0x1d : case 0x8d : case 0x9d :
		case 0x2d : case 0x3d : case 0x4d : case 0x5d :
			return JIT_FPU_SINGLE; /* also FLOAT, FTRC, FNEG, FABS */
		}
		break;
	}
	return 0;
}

static void jit_emit_fpu_single(struct sljit_compiler* C, UINT16 op)
{
	int n = (op >> 8) & 15, m = (op >> 4) & 15;
	struct sljit_jump* skip;
	struct sljit_jump* nan;

	switch (op & 15) {
	case 0 :
	case 1 :
	case 2 :
		sljit_emit_fop2(C, (op & 15) == 0 ? SLJIT_ADD_F32 : (op & 15) == 1 ? SLJIT_SUB_F32 : SLJIT_MUL_F32,
			JFR(n), JFR(n), JFR(m));
		break;
	case 3 :
		sljit_emit_fop2(C, SLJIT_DIV_F32, JFR(n), JFR(n), JFR(m));
		break;
	case 4 :
	case 5 :
		/* NaN compares false, as in C */
		sljit_emit_op2(C, SLJIT_AND32, JSRREG, JSRREG, SLJIT_IMM, ~T);
		sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR0, 0, JFR(n));
		skip = sljit_emit_fcmp(C, ((op & 15) == 4 ? SLJIT_UNORDERED_OR_NOT_EQUAL : SLJIT_UNORDERED_OR_LESS_EQUAL) | SLJIT_32,
				SLJIT_FR0, 0, JFR(m));
		sljit_emit_op2(C, SLJIT_OR32, JSRREG, JSRREG, SLJIT_IMM, T);
		sljit_set_label(skip, sljit_emit_label(C));
		break;
	case 14 :
		/* FMAC rounds the product, as the interpreter does without contraction */
		sljit_emit_fop2(C, SLJIT_MUL_F32, SLJIT_FR0, 0, JFR(0), JFR(m));
		sljit_emit_fop2(C, SLJIT_ADD_F32, JFR(n), SLJIT_FR0, 0, JFR(n));
		break;
	case 13 :
		switch (op & 0xff) {
		case 0x0d :
			sljit_emit_op1(C, SLJIT_MOV32, JFR(n), JMEM(fpul));
			break;
		case 0x1d :
			sljit_emit_op1(C, SLJIT_MOV32, JMEM(fpul), JFR(n));
			break;
		case 0x8d :
		case 0x9d :
			sljit_emit_op1(C, SLJIT_MOV32, JFR(n), SLJIT_IMM, (op & 0x10) ? 0x3f800000 : 0);
			break;
		case 0x2d :
			sljit_emit_fop1(C, SLJIT_CONV_F32_FROM_S32, JFR(n), JMEM(fpul));
			break;
		case 0x3d :
			/*
			 * The hosts convert differently what is out of range: the
			 * SH-4 saturates it, with NaN giving the negative limit.
			 */
			sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR0, 0, JFR(n));
			sljit_emit_fop1(C, SLJIT_CONV_S32_FROM_F32, JMEM(fpul), SLJIT_FR0, 0);
			skip = sljit_emit_fcmp(C, SLJIT_ORDERED_LESS | SLJIT_32, SLJIT_FR0, 0,
					SLJIT_MEM0(), (sljit_sw) & jit_float_limit);
			sljit_emit_op1(C, SLJIT_MOV32, JMEM(fpul), SLJIT_IMM, 0x7fffffff);
			nan = sljit_emit_fcmp(C, SLJIT_ORDERED | SLJIT_32, SLJIT_FR0, 0, SLJIT_FR0, 0);
			sljit_emit_op1(C, SLJIT_MOV32, JMEM(fpul), SLJIT_IMM, (sljit_s32)0x80000000U);
			sljit_set_label(nan, sljit_emit_label(C));
			sljit_set_label(skip, sljit_emit_label(C));
			break;
		case 0x4d :
			sljit_emit_op2(C, SLJIT_XOR32, JFR(n), JFR(n), SLJIT_IMM, (sljit_s32)0x80000000U);
			break;
		case 0x5d :
			sljit_emit_op2(C, SLJIT_AND32, JFR(n), JFR(n), SLJIT_IMM, 0x7fffffff);
			break;
		}
		break;
	}
}

static void jit_emit_fpu_any(struct sljit_compiler* C, UINT16 op)
{
	int n = (op >> 8) & 15;

	/* LDS Rm,FPUL or STS FPUL,Rn */
	if (op & 0x4000)
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(fpul), JR(n));
	else
		sljit_emit_op1(C, SLJIT_MOV32, JR(n), JMEM(fpul));
}

static void jit_emit_fpu(struct sljit_compiler* C, UINT16 op, UINT32 addr, int kind,
	int rest, struct sljit_jump** stopped)
{
	struct sljit_jump* mode, * done;

	if (kind == JIT_FPU_ANY) {
		jit_emit_fpu_any(C, op);
		return;
	}

	if (kind == JIT_FPU_MOVE) {
		int n = (op >> 8) & 15, m = (op >> 4) & 15;
		sljit_sw dst = ((n & 1) ? offsetof(struct sh4_state, xf) : offsetof(struct sh4_state, fr)) + (n & 14) * sizeof(UINT32);
		sljit_sw src = ((m & 1) ? offsetof(struct sh4_state, xf) : offsetof(struct sh4_state, fr)) + (m & 14) * sizeof(UINT32);
		struct sljit_jump* pairs, * scalar_done;

		/* PR swaps the words of a single register move in the interpreter. Keep that mode in C. */
		pairs = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, JMEM(fpu_sz), SLJIT_IMM, 0);
		mode = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, JMEM(fpu_pr), SLJIT_IMM, 0);
		sljit_emit_op1(C, SLJIT_MOV32, JFR(n), JFR(m));
		scalar_done = sljit_emit_jump(C, SLJIT_JUMP);
		/* SZ moves a register pair, the same in both PR modes */
		sljit_set_label(pairs, sljit_emit_label(C));
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), dst, SLJIT_MEM1(SLJIT_S0), src);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_S0), dst + 4, SLJIT_MEM1(SLJIT_S0), src + 4);
		sljit_set_label(scalar_done, sljit_emit_label(C));
	} else {
		mode = sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, JMEM(fpu_pr), SLJIT_IMM, 0);
		jit_emit_fpu_single(C, op);
	}

	done = sljit_emit_jump(C, SLJIT_JUMP);
	sljit_set_label(mode, sljit_emit_label(C));
	*stopped = jit_emit_helper(C, op, addr, rest + 1, rest);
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

static UINT32 jit_branch_target(UINT16 op, UINT32 addr)
{
	int disp = (op >> 12) == 8 ? (INT8)op : (INT32)((UINT32)(op & 0xfff) << 20) >> 20;
	return addr + 4 + disp * 2;
}

/**
 * The cycles of the branch taken, with the delay slot when it runs in the block
 */
static int jit_branch_cycles(UINT16 op, int slot)
{
	int cycles = !jit_branch_delayed(op) ? 3 : (op & 0xf0ff) == 0x402b ? 1 : 2;

	if (slot >= 0)
		cycles += jit_move_size(slot) ? 1 : jit_alu_cycles(slot);
	return cycles;
}

/**
 * T of a compare fused with its branch, known on each path of the branch
 */
static void jit_emit_t(struct sljit_compiler* C, int set)
{
	if (set)
		sljit_emit_op2(C, SLJIT_OR32, JSRREG, JSRREG, SLJIT_IMM, T);
	else
		sljit_emit_op2(C, SLJIT_AND32, JSRREG, JSRREG, SLJIT_IMM, ~T);
}

/**
 * A direct branch to one of the first 'count' instructions of the block,
 * which start at 'start', stays in it through '*inner', for the caller to
 * link to a start of a sequence, which checks the cycles left. A conditional
 * branch with 'not_taken' continues in the block there, otherwise it chains
 * to the next instruction. The block charged the cycles of a conditional
 * branch not taken, or of the whole branch. With 'fused' set, the
 * conditional branch follows a compare that left T in that condition of the
 * flags: it jumps on them, and the caller sets T where the branch is not
 * taken.
 */
static void jit_emit_branch(struct sljit_compiler* C, UINT16 op, UINT32 addr, int slot,
	UINT32 start, unsigned count, struct sljit_jump** inner, struct sljit_jump** not_taken, sljit_s32 fused)
{
	unsigned group = op >> 12, low = op & 0xff;
	int conditional = group == 8;
	int delayed = jit_branch_delayed(op);
	int direct = group >= 8;
	int relative = group == 0 && low != 0x0b;
	UINT32 target = jit_branch_target(op, addr);
	struct sljit_jump* fall_through = NULL, * slot_stopped = NULL;
	int jumped = 0;

	if (conditional && fused >= 0) {
		/* BT is taken with T set, BF with T clear */
		fall_through = sljit_emit_jump(C, (op & 0x0200) ? fused : fused ^ 1);
		jit_emit_t(C, !(op & 0x0200));
	} else if (conditional) {
		sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, JSRREG, SLJIT_IMM, T);
		fall_through = sljit_emit_jump(C, (op & 0x0200) ? SLJIT_NOT_ZERO : SLJIT_ZERO);
	}

	jit_emit_position(C, addr + 2);
	if (direct) {
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(pc), SLJIT_IMM, (sljit_s32)target);
	} else {
		int rn = (op >> 8) & 15;
		if (relative)
			sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, JR(rn), SLJIT_IMM, (sljit_s32)(addr + 4));
		else if (group == 0)
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JPR);
		else
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JR(rn));
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(pc), SLJIT_R0, 0);
	}
	if (group == 11 || (group == 4 && low == 0x0b) || (group == 0 && low == 0x03))
		sljit_emit_op1(C, SLJIT_MOV32, JPR, SLJIT_IMM, (sljit_s32)(addr + 4));
	if (delayed)
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(delay), SLJIT_IMM, (sljit_s32)(addr + 2));
	if (conditional)
		sljit_emit_op2(C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, jit_branch_cycles(op, slot) - 1);
	if (slot >= 0) {
		if (jit_move_size(slot))
			jit_emit_move(C, slot, addr + 2, jit_move_size(slot), 1, 0, &slot_stopped);
		else {
			jit_emit_alu(C, slot, addr + 2);
			sljit_emit_op1(C, SLJIT_MOV32, JMEM(delay), SLJIT_IMM, 0);
			sljit_emit_op1(C, SLJIT_MOV32, JMEM(ppc), SLJIT_IMM, (sljit_s32)(addr + 2));
		}
	}
	if (direct && (!delayed || slot >= 0) && target - start < count * 2) {
		*inner = sljit_emit_jump(C, SLJIT_JUMP);
		jumped = 1;
	} else if (direct && (!delayed || slot >= 0)) {
		jit_emit_exit(C, target);
		jumped = 1;
	} else if (!delayed || slot >= 0) {
		/* the slot can have used R0, which held the target */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JMEM(pc));
		jit_emit_chain(C, SLJIT_R0, 0);
		jumped = 1;
	}
	if (slot_stopped)
		sljit_set_label(slot_stopped, sljit_emit_label(C));
	if (!jumped || slot_stopped)
		jit_emit_return(C);

	if (not_taken)
		*not_taken = fall_through;
	else if (conditional) {
		sljit_set_label(fall_through, sljit_emit_label(C));
		if (fused >= 0)
			jit_emit_t(C, (op & 0x0200) != 0);
		jit_emit_position(C, addr + 2);
		jit_emit_exit(C, addr + 2);
	}
}

static int jit_division_pairs(const UINT8* source)
{
	/* Comparing each pair with its successor checks that all 32 are equal. */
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

/**
 * The cycles that the block charges for an instruction before the last, 0 when the interpreter runs it
 */
static int jit_cycles(UINT16 op, UINT32 addr)
{
	if ((op >> 12) == 8 && jit_ends_block(op))
		return 1;
	if (jit_move_size(op) || jit_fpu_kind(op))
		return 1;
	if (jit_is_alu(op))
		return jit_alu_cycles(op);
	if ((op >> 12) == 9 || (op >> 12) == 13)
		return jit_literal_ram(op, addr) != 0;
	return 0;
}

/**
 * The slave CPU of the Sega Hikaru waits its interrupt testing a byte. It also
 * counts the turns in R7, to blink a LED when the sum overflows.
 */
static int jit_match_wait(const UINT8* source)
{
	/*
	 * MOV.B @(0,GBR),R0; MOV #2,R2; SHLL8 R2; ADDC R2,R7; MOV #-128,R1;
	 * BF/S test; SHLL16 R1; the change of the LED; test: TST R0,R0;
	 * MOV #0,R0; BT to the start.
	 */
	static const UINT16 loop[] = { 0xc400, 0xe202, 0x4218, 0x372e, 0xe180, 0x8f06, 0x4128, 0x7130, 0x6211, 0xe702, 0x227a, 0x2121, 0xe700, 0x2008, 0xe000, 0x89ef };
	static const UINT16 loop_pharrier[] = { 0xc400, 0xe202, 0x4218, 0x372e, 0xe180, 0x8f04, 0x4128, 0x7130, 0xe701, 0x2171, 0xe700, 0x2008, 0xe000, 0x89f1 };

	return !memcmp(source, loop, sizeof(loop)) || !memcmp(source, loop_pharrier, sizeof(loop_pharrier));
}

static int jit_slot(UINT16 op, UINT16 next)
{
	return jit_branch_delayed(op) && (jit_is_slot_alu(next) || jit_move_size(next)) ? next : -1;
}

static void sh4_jit_compile(struct jit_block* block, UINT32 pc, const UINT8* source, unsigned available)
{
	/* Call a test and retry until it returns one, or while it returns -1. */
	static const UINT16 retry_until_one[] = { 0xd21e, 0x420b, 0x0009, 0x8801, 0x8b01, 0xa002, 0x0009, 0xaff7, 0x0009 };
	static const UINT16 retry_minus_one[] = { 0x4a0b, 0xe407, 0xbd53, 0x0009, 0x88ff, 0x8df9, 0x6d03 };
	struct sljit_compiler* C;
	struct sljit_jump* exhausted[JIT_MAX_BLOCK], * stopped[JIT_MAX_BLOCK], * inner[JIT_MAX_BLOCK];
	struct sljit_label* instruction[JIT_MAX_BLOCK], * entry = NULL;
	UINT16 ops[JIT_MAX_BLOCK];
	int cycles[JIT_MAX_BLOCK];
	UINT8 start[JIT_MAX_BLOCK];
	unsigned limit = MIN(available, JIT_MAX_BLOCK);
	unsigned i, j, len, native_count = 0;
	int branch = 0, slot = -1, rest = 0;
	sljit_s32 fused = -1;

	block->pc = pc;
	block->valid = 1;
	memset(exhausted, 0, sizeof(exhausted));
	memset(stopped, 0, sizeof(stopped));
	memset(inner, 0, sizeof(inner));
	memset(start, 0, sizeof(start));

	for (len = 0; len < limit; len++) {
		UINT16 op;
		memcpy(&op, source + len * sizeof(op), sizeof(op));
		ops[len] = op;
		if ((op == 0x0019 || (op & 0xf00f) == 0x2007) &&
			(sh4.jit_flags & SH4_JIT_NATIVE_DIVISION) && available - len >= JIT_DIV_WORDS &&
			jit_match_division(op, source + len * sizeof(op))) {
			/*
			 * Dispatch the division at its own PC, even when it follows
			 * other instructions in the same straight-line sequence.
			 */
			if (len)
				break;
			block->idle = JIT_DIVISION;
			return;
		}
		/* BT and BF continue in the block when they are not taken */
		if ((op >> 12) == 8 && jit_ends_block(op) && len + 1 < limit) {
			++native_count;
			continue;
		}
		if (jit_ends_block(op)) {
			branch = jit_native_branch(op);
			if (branch && jit_branch_delayed(op) && len + 1 < limit) {
				UINT16 word;
				memcpy(&word, source + (len + 1) * sizeof(word), sizeof(word));
				/* the moves do not read PC, which the interpreter sets to the target */
				if (jit_is_slot_alu(word) || jit_move_size(word)) {
					slot = word;
					ops[len + 1] = word;
				}
			}
			break;
		}
		native_count += jit_is_alu(op) || jit_move_size(op) || jit_fpu_kind(op) || (op >> 12) == 9 || (op >> 12) == 13;
	}
	if (!len && ops[0] == 0xaffe && slot == 0x0009) {
		block->idle = JIT_IDLE_BRA;
		return;
	}
	/*
	 * MOV.L literal,R3; MOV.B @R3,R1; MOV #19,R0; MOV.B @(R0,R15),R2;
	 * CMP/HS R2,R1; BF to the second test.
	 */
	if (len >= 5 && ops[0] == 0xd309
		&& ops[1] == 0x6130 && ops[2] == 0xe013
		&& ops[3] == 0x02fc && ops[4] == 0x3122 && ops[5] == 0x8b0f)
		block->idle = JIT_IDLE_POLL;
	if ((limit * sizeof(UINT16) >= sizeof(retry_until_one)
		&& !memcmp(source, retry_until_one, sizeof(retry_until_one)))
		|| (limit * sizeof(UINT16) >= sizeof(retry_minus_one)
		&& !memcmp(source, retry_minus_one, sizeof(retry_minus_one))))
		block->idle = JIT_IDLE_RETRY;
	if (limit >= 16 && jit_match_wait(source))
		block->idle = JIT_IDLE_WAIT;
	if ((len + branch < 2 && slot < 0) || (!native_count && !branch))
		return;

	/*
	 * The cycles are charged once for each sequence without other entry:
	 * at the block entry, after a conditional branch not taken, and at a
	 * branch target in the block. A sequence runs whole once it starts,
	 * leaving the overshoot to the next timeslice.
	 */
	for (i = 0; i < len + branch; i++) {
		UINT16 op = ops[i];
		UINT32 addr = pc + i * 2;
		UINT32 target = jit_branch_target(op, addr);
		int conditional = (op >> 12) == 8 && jit_ends_block(op);

		cycles[i] = i < len ? jit_cycles(op, addr) : conditional ? 1 : jit_branch_cycles(op, slot);
		if (i < len && conditional)
			start[i + 1] = 1;
		if ((conditional || (i == len && (op >> 12) >= 10)) && target - pc < (len + branch) * 2)
			start[(target - pc) / 2] = 1;
	}

	C = sljit_create_compiler(NULL);
	if (!C)
		return;
	jit_emit_enter(C);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_S0, 0, SLJIT_IMM, (sljit_sw) & sh4);
	sljit_emit_op1(C, SLJIT_MOV32, JICOUNT, JMEM(sh4_icount));
	sljit_emit_op1(C, SLJIT_MOV_P, JRAM, 0, JMEM(fastram));
	for (i = 0; i < len + branch; i++) {
		UINT16 op = ops[i];
		UINT32 addr = pc + i * 2;
		int move_size = jit_move_size(op);
		int fpu = jit_fpu_kind(op);

		/* only a branch target needs a label, which would drop the flags of a fused compare */
		if (!i || start[i]) {
			instruction[i] = sljit_emit_label(C);
			/* the block is entered with cycles left */
			if (i || start[i])
				exhausted[i] = sljit_emit_cmp(C, SLJIT_SIG_LESS_EQUAL | SLJIT_32, JICOUNT, SLJIT_IMM, 0);
			if (!i)
				entry = sljit_emit_label(C);
			rest = 0;
			for (j = i; j < len + branch && (j == i || !start[j]); j++)
				rest += cycles[j];
			if (rest)
				sljit_emit_op2(C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, rest);
		}
		rest -= cycles[i];
		if (i == len) {
			jit_emit_branch(C, op, addr, slot, pc, len + 1, &inner[i], NULL, fused);
			break;
		}
		if ((op >> 12) == 8 && jit_ends_block(op)) {
			struct sljit_jump* not_taken;
			jit_emit_branch(C, op, addr, jit_slot(op, ops[i + 1]), pc, len + branch, &inner[i], &not_taken, fused);
			sljit_set_label(not_taken, sljit_emit_label(C));
			if (fused >= 0)
				jit_emit_t(C, (op & 0x0200) != 0);
			fused = -1;
		} else if (move_size)
			jit_emit_move(C, op, addr, move_size, 0, rest, &stopped[i]);
		else if (fpu)
			jit_emit_fpu(C, op, addr, fpu, rest, &stopped[i]);
		else if (jit_is_alu(op)) {
			/* a compare followed by a conditional branch leaves T in the flags for it */
			if (i + 1 < len + branch && !start[i + 1] && (ops[i + 1] >> 12) == 8 && jit_ends_block(ops[i + 1]))
				fused = jit_emit_compare(C, op);
			if (fused < 0)
				jit_emit_alu(C, op, addr);
		} else if (cycles[i])
			jit_emit_literal(C, op, addr);
		else
			stopped[i] = jit_emit_helper(C, op, addr, rest, rest);
	}
	if (!branch) {
		jit_emit_position(C, pc + len * 2);
		jit_emit_exit(C, pc + len * 2);
	}
	for (i = 0; i < len + branch; i++)
		if (inner[i])
			sljit_set_label(inner[i], instruction[(jit_branch_target(ops[i], pc + i * 2) - pc) / 2]);
	for (i = 0; i < len + branch; i++) {
		if (exhausted[i]) {
			sljit_set_label(exhausted[i], sljit_emit_label(C));
			jit_emit_position(C, pc + i * 2);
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
		/* The idle signatures go through the dispatcher, which skips them. */
		if (!block->idle)
			block->entry = (void*)sljit_get_label_addr(entry);
		block->len = 1;
	}
	sljit_free_compiler(C);
}

/**
 * The operands come from the instructions in RAM: had they changed, the
 * instruction cache invalidation would have flushed the block.
 */
static int jit_native_division(const UINT8* source)
{
	UINT16 op[3];
	unsigned low, high;
	UINT32 divisor, upper, sign;
	UINT64 dividend;
	UINT32 quotient, remainder;

	memcpy(op, source, sizeof(op));
	low = (op[1] >> 8) & 15;
	high = (op[2] >> 8) & 15;
	divisor = sh4.r[(op[2] >> 4) & 15];
	upper = sh4.r[high];
	sign = op[0] == 0x0019 ? 0 : upper & 0x80000000U;

	/*
	 * Keep the original division steps at a timeslice boundary, for
	 * exceptional operands, and when DIV0S would set M.
	 */
	if (sh4.sh4_icount < JIT_DIV_WORDS || !divisor || divisor > 0x7fffffffU)
		return 0;
	if (sign)
		upper += divisor;
	if (upper >= divisor)
		return 0;

	/*
	 * Normalize the non-restoring remainder into [0, divisor). DIV1
	 * keeps it biased by -divisor when the last quotient bit is zero.
	 * The first ROTCL inserts the initial T, left in bit 31 after 32 steps.
	 */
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

	/*
	 * The first block was matched when compiled. Check the two other ranges
	 * before skipping the instructions reached by the taken branches.
	 */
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

	/*
	 * The RAM operands are stable while this CPU runs within the current
	 * timeslice. Run the final cycles normally to preserve the instruction
	 * state at the scheduler boundary.
	 */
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

/**
 * Skip the turns that do not change the LED, giving the same registers and
 * cycles. The byte is written only by the interrupts of the CPU.
 */
static int jit_skip_wait(void)
{
	enum { LOOP_CYCLES = 13, LOOP_SUM = 0x201 };
	const UINT8* flag = sh4_ram_address(sh4_bus_address(sh4.gbr));
	int count = MIN((UINT32)(sh4.sh4_icount - 1) / LOOP_CYCLES, (0xffffffffU - sh4.r[7]) / LOOP_SUM);

	/* T is set by the test of the previous turn, and it's part of the sum */
	if (!count || !flag || *flag || !(sh4.sr & T))
		return 0;
	sh4.r[0] = 0;
	sh4.r[1] = 0xff800000;
	sh4.r[2] = 0x200;
	sh4.r[7] += count * LOOP_SUM;
	sh4.sh4_icount -= count * LOOP_CYCLES;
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

/**
 * Restrict the probe to register operations and RAM. Only stack writes
 * are allowed, so a small snapshot covers every possible memory change.
 */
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

		/*
		 * A full turn reached the same CPU and RAM state. No outside
		 * event can change a RAM operand before this timeslice ends.
		 */
		if (sh4.sh4_icount > 0 && !memcmp(regs, &sh4, sizeof(regs))
			&& !memcmp(saved_stack, stack, sizeof(saved_stack))) {
			int cycles = before - sh4.sh4_icount;
			sh4.sh4_icount -= (sh4.sh4_icount - 1) / cycles * cycles;
			return 1;
		}
	}
	return progressed;
}

/**
 * Compile at a PC in the fast RAM.
 */
static void jit_compile_at(struct jit_block* block, UINT32 pc)
{
	UINT32 offset = (pc & AM & ~sh4.fastram_mirror) - sh4.fastram_start;

	jit_wanted_count = 0;
	sh4_jit_compile(block, pc, sh4.fastram + offset, (sh4.fastram_end - sh4.fastram_start - offset + 1) / sizeof(UINT16));
}

/**
 * Compile a reserved slot. When the last compiled block wanted to leave for
 * this PC, recompile it to link this block. Its old code stays for the
 * blocks that already jump into it.
 */
static void jit_compile(struct jit_block* block, UINT32 pc)
{
	struct jit_block* pending = 0;
	UINT32 pending_pc = jit_pending_pc;
	unsigned i;

	for (i = 0; i < jit_pending_count; ++i)
		if (jit_pending_wanted[i] == pc)
			pending = jit_pending;
	jit_compile_at(block, pc);

	jit_pending = jit_wanted_count ? block : 0;
	jit_pending_pc = pc;
	jit_pending_count = jit_wanted_count;
	memcpy(jit_pending_wanted, jit_wanted, jit_wanted_count * sizeof(jit_wanted[0]));

	/* the reservation or a flush can have taken its slot */
	if (pending && pending->valid && pending->pc == pending_pc) {
		jit_cache_drop(pending);
		jit_compile_at(pending, pending_pc);
	}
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
	if (jit_flush_pending) {
		jit_flush_pending = 0;
		jit_cache_clear(&jit_blocks);
	}

	source = sh4.fastram + offset;
	recent = ((pc >> 1) ^ (pc >> 16)) & (JIT_RECENT_SIZE - 1);
	block = jit_recent[recent];
	/* A slot can be reused by an eviction, so check the real cache tag. */
	if (!block || block->pc != pc || !block->valid)
		block = jit_cache_find(&jit_blocks, pc);
	if (!block) {
		block = jit_cache_reserve(&jit_blocks, pc);
		jit_compile(block, pc);
	}
	jit_recent[recent] = block;
	if (block->idle) {
		if (block->idle == JIT_DIVISION)
			return (sh4.jit_flags & SH4_JIT_NATIVE_DIVISION) && jit_native_division(source);
		if (block->idle == JIT_IDLE_BRA) {
			/*
			 * BRA to itself plus NOP costs three cycles. Preserve the final
			 * slot and cycle overshoot when the scheduler cuts a loop in half.
			 */
			int phase = sh4.sh4_icount % 3;
			sh4.ea = pc;
			sh4.ppc = phase ? pc : pc + 2;
			sh4.delay = phase ? pc + 2 : 0;
			sh4.sh4_icount = phase == 1 ? -1 : 0;
			return 1;
		}
		if (block->idle == JIT_IDLE_WAIT && (sh4.jit_flags & SH4_JIT_SKIP_HIKARU_WAIT_LOOP) && jit_skip_wait())
			return 1;
		/*
		 * Poll and retry signatures are enabled by the driver. Compile them
		 * normally so the same cached block can run with skipping disabled.
		 */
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

	((jit_func)block->code)();
	return 1;
}

/**
 * The software invalidates the instruction cache after it writes new code,
 * as the NAOMI and Atomiswave BIOS do before they jump to the loaded game.
 * The write comes from a store of the running block, so the flush waits:
 * the step helper that ran it stops the block.
 */
static void sh4_jit_invalidate_all(void)
{
	jit_contexts[sh4.cpunum].flush_pending = 1;
}

#else

static void sh4_jit_init(int cpunum) { }
static void sh4_jit_prepare(void) { }
static void sh4_jit_exit(void) { }
static inline int sh4_jit_run(void) { return 0; }
static void sh4_jit_invalidate_all(void) { }

#endif

