// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Andrea Mazzoleni
/*
 * Optional MIPS3 recompiler built on sljit (included by mips3.c).
 *
 * Runs of up to 64 supported instructions (integer ALU, multiply and
 * divide, loads and stores, COP1) are translated into native code. A
 * conditional branch (with its delay slot) stays in the block, which
 * goes on after it; a jump, or the first unsupported instruction, ends
 * it. Everything else stays with the interpreter, which also runs
 * whenever fewer cycles are left in the timeslice than a block needs, so
 * the instruction timing is exactly the interpreter's, including the
 * extra cycles of the idle loop hotspots (mips3_add_hotspot). A branch
 * to an instruction of the same block jumps there in native code if the
 * timeslice has room for the rest of the block from there, as the
 * dispatcher would enter a block there.
 *
 * Loads and stores go straight to fast RAM, found through a page table
 * (4 KB pages; the store table leaves out pages near translated code).
 * A plain load anywhere else calls the memory handler the interpreter
 * would, in the same CPU state, and so do the reads of regions with
 * wait states, which the handlers count. Any other access, or a store
 * over translated code, leaves the block just before that instruction
 * ("side exit") and the interpreter runs it, with its memory handlers,
 * PC and timing exactly as without the recompiler. The unaligned loads
 * and stores (little-endian CPUs only) call helpers on the host pointer;
 * on 64-bit hosts LDL and LDR are native, and an LDL/LDR pair reading
 * one doubleword is a single 8-byte load.
 *
 * COP1 instructions call the interpreter's code, after checking SR_COP1
 * when they run (see jit_emit_cop1_guard). A BEQ with the opposite BNE
 * on the same registers and target in its delay slot, a common idiom,
 * is an unconditional jump.
 *
 * A block that leaves for an address whose block is translated and fits
 * in the timeslice jumps straight into it ("chaining"), through one
 * lookup shared by all the exits; otherwise it returns to the
 * dispatcher. The cycle counter stays in a host register across chained
 * blocks, and on 64-bit hosts the most used registers of a block stay in
 * host registers while it runs.
 *
 * The register cache uses only the scratch host registers after R0-R3, 3
 * on x86-64 and up to 10 on ARM64, which the prologue does not save.
 * Measured on x86-64 over the whole input recordings, it gains little:
 * +1.2% on carnevil and +0.6% on sf2049, close to the noise. The same
 * cache in the SH-4 JIT, with more registers that the prologue saves and
 * the two-operand SH-4 instructions, cost 3% and was dropped.
 *
 * Only code in fast RAM (mips3_add_fastram) is translated; writes to
 * fast RAM that touch translated code flush the translation cache.
 * KSEG0/KSEG1 code and data are found in the regions registered at
 * those virtual addresses; code and data in the TLB mapped segments
 * (kuseg, KSEG2, KSEG3) through the TLB, in the regions registered at
 * the physical addresses the interpreter's memory handlers see. On the
 * VR5500 a block with memory instructions leaves before the first one
 * while a data cache line allocated by Create Dirty Exclusive exists,
 * checked where the block is entered (see jit_compile).
 *
 * On 32-bit hosts each 64-bit MIPS register is handled as two 32-bit
 * halves (low word first, as the little-endian host stores it); the few
 * 64-bit instructions without a simple pair translation (variable
 * doubleword shifts) are left to the interpreter.
 *
 * Off unless a driver enables it with mips3_set_jit().
 */

/*
 * Differences from MAME:
 *
 * Not in MAME, which translates the MIPS III code with its UML recompiler
 * (mips3drc.cpp). This recompiler is built on sljit, translates only the
 * instructions listed above and leaves everything else to the interpreter,
 * with the same timing.
 */

#if MIPS3_JIT_SUPPORTED

#define JIT_MAX_BLOCK 64 /* instructions */
#define JIT_CODEMAP_BITS 22
/*
 * host address words, one byte each (data words next to
 * code, like KI's text buffers, must not flush the code)
 */
#define JIT_CODEMAP_SIZE (1 << JIT_CODEMAP_BITS)
#define JIT_MAX_EXITS (JIT_MAX_BLOCK * 4)

struct jit_block {
	void* code;
	void* entry; /* where a block leaving for this one jumps in (after the prologue) */
	UINT32 pc; /* MIPS address of the first instruction */
	UINT32 len; /* instructions (cycles) in the block, 0 = not translatable */
	UINT32 lastpc; /* MIPS address of the last instruction executed */
	UINT8 valid;
	UINT8 pad[3];
};
#define JIT_TABLE_BITS 16
#define JIT_TABLE_SIZE (1 << JIT_TABLE_BITS)
#define JIT_CACHE_POLICY JIT_CACHE_POLICY_ROUND_ROBIN
#define JIT_CACHE_WAYS 4
#define JIT_CACHE_STATS 0
#define JIT_CACHE_NAME "mips3"
#define JIT_CACHE_PC_SHIFT 2
#define JIT_CACHE_XOR_SHIFT 0
#define JIT_CACHE_CHAIN 1
#include "../jitcache.h"

static struct jit_cache jit_blocks;

typedef sljit_u32 (SLJIT_FUNC* jit_func)(void);

/* the interpreter's COP1 (FPU) instruction, for translated code (mips3.c) */
static void jit_cop1_helper(UINT32 op);

static int jit_enabled;
static UINT8* jit_codemap;
static int jit_code_present;

/*
 * Page tables for the loads and stores of translated code: for each
 * 4 KB page of the address space, host address minus MIPS address when
 * that page and the next one lie in one fast RAM region (so any access
 * of up to 8 bytes that starts in the page stays in that region), else
 * 0. The store table also has 0 for read-only regions and for pages
 * whose bytes (or the next 8) may hold translated code, so a store
 * through it never needs the code map check. A 0 sends the access down
 * the general path (region by region, code map check, side exit). The
 * tables are mostly untouched zero pages: only the pages of the fast RAM
 * regions are ever written.
 */
#define JIT_PAGE_BITS 12
#define JIT_PAGE_SIZE (1 << JIT_PAGE_BITS)
#define JIT_PAGES (1 << (32 - JIT_PAGE_BITS))
static sljit_sw* jit_rtable, * jit_wtable;
static int jit_tables_for = -1; /* fast RAM region count the tables were built for */
static UINT32 jit_tpage0[MIPS3_MAX_FASTRAM], jit_tpage1[MIPS3_MAX_FASTRAM]; /* pages set, per region */
static int jit_tregions;

/*
 * TLB mapped segments (System Board Y2 runs from KSEG2, mapped once at
 * boot). Blocks are keyed by virtual PC and the tables by virtual page,
 * so once a mapped PC is found in fast RAM (jit_mapped), every TLB
 * change flushes the translations and the tables; until then TLB writes
 * cost nothing, as programs running from KSEG0/KSEG1 need. The tables
 * map runs of virtual pages lying contiguously in one fast RAM region;
 * jit_tables_code needs them to find each virtual alias of translated
 * code. Pages beyond JIT_MAX_RUNS runs stay out of the tables and their
 * accesses go to the interpreter.
 */
#define JIT_MAX_RUNS 64
static int jit_mapped;
static struct {
	UINT32 vp0, vp1; /* virtual pages [vp0, vp1) */
	UINT8* host; /* host address of page vp0 */
} jit_runs[JIT_MAX_RUNS];
static int jit_nruns;

INLINE UINT32 jit_codemap_index(const void* host)
{
	return (UINT32)(((size_t)host >> 2) & (JIT_CODEMAP_SIZE - 1));
}

static void jit_flush(void)
{
	if (!jit_blocks.table)
		return;
	jit_cache_clear(&jit_blocks);
	memset(jit_codemap, 0, JIT_CODEMAP_SIZE);
	jit_code_present = 0;
	jit_tables_for = -1; /* no translated code now: rebuilt by the next compile */
}

/**
 * Host address of the TLB mapped virtual page vp, with its region, or 0 if not in fast RAM
 */
static UINT8* jit_tlb_host(UINT32 vp, struct mips3_fastram** region)
{
	UINT32 tlb = mips3.tlb_table[vp], phys;
	int i;
	if (tlb == 0xffffffff)
		return 0;
	phys = tlb & ~(JIT_PAGE_SIZE - 1);
	for (i = 0; i < fastram_count; i++)
		if (phys - fastram[i].start <= fastram[i].end - fastram[i].start && fastram[i].end - phys >= JIT_PAGE_SIZE - 1) {
			*region = &fastram[i];
			return fastram[i].base + (phys - fastram[i].start);
		}
	return 0;
}

/**
 * The TLB mapped pages, through the TLB table as it is now (see jit_mapped)
 */
static void jit_build_mapped(void)
{
	UINT32 vp = 0, v, p;

	while (vp < JIT_PAGES && jit_nruns < JIT_MAX_RUNS) {
		struct mips3_fastram* r, * rn;
		UINT32 end;
		UINT8* host;
		sljit_sw diff;

		/* KSEG0/KSEG1 are unmapped, see their own regions */
		if (vp == 0x80000)
			vp = 0xc0000;
		host = jit_tlb_host(vp, &r);
		if (!host) {
			++vp;
			continue;
		}

		/* the following pages contiguous in the same region, inside the segment */
		end = (vp < 0x80000) ? 0x80000 : JIT_PAGES;
		for (v = vp + 1; v < end; ++v)
			if (jit_tlb_host(v, &rn) != host + ((size_t)(v - vp) << JIT_PAGE_BITS) || rn != r)
				break;

		/* page p and the next one inside the run, as for the unmapped regions; */
		/* stores also need both pages writable (TLB dirty bit), or the */
		/* interpreter raises the TLB modification exception */
		diff = (sljit_sw)host - (sljit_sw)((size_t)vp << JIT_PAGE_BITS);
		for (p = vp; p + 1 < v; ++p) {
			if (!r->wait)
				jit_rtable[p] = diff;
			if (!r->readonly && !(mips3.tlb_table[p] & 1) && !(mips3.tlb_table[p + 1] & 1))
				jit_wtable[p] = diff;
		}
		jit_runs[jit_nruns].vp0 = vp;
		jit_runs[jit_nruns].vp1 = v;
		jit_runs[jit_nruns].host = host;
		++jit_nruns;
		vp = v;
	}
}

static void jit_build_tables(void)
{
	UINT32 p;
	int i;

	/* clear what the last build set */
	for (i = 0; i < jit_tregions; i++)
		for (p = jit_tpage0[i]; p < jit_tpage1[i]; p++)
			jit_rtable[p] = jit_wtable[p] = 0;
	jit_tregions = 0;
	for (i = 0; i < jit_nruns; i++)
		for (p = jit_runs[i].vp0; p < jit_runs[i].vp1; p++)
			jit_rtable[p] = jit_wtable[p] = 0;
	jit_nruns = 0;

	for (i = 0; i < fastram_count; i++) {
		sljit_sw diff = (sljit_sw)fastram[i].base - (sljit_sw)fastram[i].start;
		UINT32 p0 = (fastram[i].start + JIT_PAGE_SIZE - 1) >> JIT_PAGE_BITS;
		UINT32 p1 = p0;
		/* regions below KSEG0 are physical (for the memory handlers): the */
		/* recompiler sees virtual addresses, TLB mapped there */
		if (fastram[i].start < 0x80000000)
			continue;
		if (fastram[i].start > 0xffffffff - (JIT_PAGE_SIZE - 1))
			p0 = p1 = JIT_PAGES;
		/* page p and the next one inside the region */
		while (p1 < JIT_PAGES - 1 && ((p1 + 2) << JIT_PAGE_BITS) - 1 <= fastram[i].end && ((p1 + 2) << JIT_PAGE_BITS) - 1 > (p1 << JIT_PAGE_BITS)) {
			/* reads with wait states go through the fast RAM handlers, which count them */
			if (!fastram[i].wait)
				jit_rtable[p1] = diff;
			if (!fastram[i].readonly)
				jit_wtable[p1] = diff;
			p1++;
		}
		jit_tpage0[jit_tregions] = p0;
		jit_tpage1[jit_tregions] = p1;
		jit_tregions++;
	}
	if (jit_mapped)
		jit_build_mapped();
	jit_tables_for = fastram_count;
}

/**
 * No store fast path for MIPS addresses [m0, m1)
 */
static void jit_tables_unstore(UINT32 m0, UINT32 m1)
{
	UINT32 p, plo;
	/* a page's accesses reach up to 8 bytes into the next one */
	plo = (m0 >= JIT_PAGE_SIZE + 8) ? (m0 - JIT_PAGE_SIZE - 7) >> JIT_PAGE_BITS : 0;
	for (p = plo; p <= ((m1 - 1) >> JIT_PAGE_BITS); p++)
		jit_wtable[p] = 0;
}

/**
 * Translated code at host bytes [h0, h1): no store fast path that could touch it
 */
static void jit_tables_code(const UINT8* h0, const UINT8* h1)
{
	int i;
	for (i = 0; i < fastram_count; i++) {
		const UINT8* b0 = fastram[i].base, * b1 = fastram[i].base + (fastram[i].end - fastram[i].start) + 1;
		if (h1 <= b0 || h0 >= b1)
			continue;
		/* the MIPS addresses of those bytes in this region (any alias) */
		jit_tables_unstore(fastram[i].start + (UINT32)(((h0 > b0) ? h0 : b0) - b0),
			fastram[i].start + (UINT32)(((h1 < b1) ? h1 : b1) - b0));
	}
	/* and their TLB mapped aliases */
	for (i = 0; i < jit_nruns; i++) {
		const UINT8* b0 = jit_runs[i].host, * b1 = b0 + ((size_t)(jit_runs[i].vp1 - jit_runs[i].vp0) << JIT_PAGE_BITS);
		UINT32 m = jit_runs[i].vp0 << JIT_PAGE_BITS;
		if (h1 <= b0 || h0 >= b1)
			continue;
		jit_tables_unstore(m + (UINT32)(((h0 > b0) ? h0 : b0) - b0), m + (UINT32)(((h1 < b1) ? h1 : b1) - b0));
	}
}

/**
 * Called after every change of the TLB table (mips3.c). The translations
 * of mapped code and the mapped pages of the tables are only valid for
 * the TLB they were made with; this happens in the interpreter (no TLB
 * instruction is translated), never while a native block runs.
 */
static void jit_tlb_changed(void)
{
	if (jit_mapped)
		jit_flush();
}

/**
 * Called by the fast RAM write handlers
 */
INLINE void jit_check_write(const void* host)
{
	if (jit_code_present) {
		if (jit_codemap[jit_codemap_index(host)])
			jit_flush();
	}
}

static void jit_exit(void)
{
	jit_flush();
	jit_cache_exit(&jit_blocks);
	free(jit_codemap);
	free(jit_rtable);
	free(jit_wtable);
	jit_blocks.table = NULL;
	jit_codemap = NULL;
	jit_rtable = jit_wtable = NULL;
	jit_enabled = 0;
}

static void jit_build_chain(void);

static void jit_init(void)
{
	jit_cache_init(&jit_blocks);
	jit_codemap = calloc(JIT_CODEMAP_SIZE, 1);
	jit_rtable = calloc(JIT_PAGES, sizeof(jit_rtable[0]));
	jit_wtable = calloc(JIT_PAGES, sizeof(jit_wtable[0]));
	jit_tables_for = -1;
	jit_tregions = 0;
	jit_nruns = 0;
	jit_mapped = 0;
	if (!jit_blocks.table || !jit_codemap || !jit_rtable || !jit_wtable) {
		free(jit_blocks.table);
		free(jit_codemap);
		free(jit_rtable);
		free(jit_wtable);
		jit_blocks.table = NULL;
		jit_codemap = NULL;
		jit_rtable = jit_wtable = NULL;
		jit_enabled = 0;
		return;
	}
	jit_build_chain();
	jit_code_present = 0;
}

#if (defined SLJIT_64BIT_ARCHITECTURE && SLJIT_64BIT_ARCHITECTURE)
#define JIT_HOST64 1
#else
#define JIT_HOST64 0
#endif

/* register, HI and LO in mips3_regs (on 32-bit hosts: their low word; */
/* the high word is at +4, as the host is little-endian) */
#define JOFF_R(n) ((sljit_sw)(offsetof(mips3_regs, r) + (n) * sizeof(UINT64)))
#define JOFF_HI ((sljit_sw)offsetof(mips3_regs, hi))
#define JOFF_LO ((sljit_sw)offsetof(mips3_regs, lo))
#define JMEM(off) SLJIT_MEM1(SLJIT_S0), (off)
/*
 * Register cache (64-bit hosts): inside a block the most used MIPS
 * registers live in host scratch registers, loaded where the block is
 * entered and written back to mips3.r wherever it is left (return,
 * side exit, chained jump) and around helper calls. jit_cache[n] is the
 * sljit register holding MIPS register n, or 0 (then it is in memory).
 */
static sljit_s32 jit_cache[32];
#define JREG(n) (jit_cache[n] ? jit_cache[n] : SLJIT_MEM1(SLJIT_S0)), (jit_cache[n] ? 0 : JOFF_R(n))
#define JREGH(n) JMEM(JOFF_R(n) + 4)
#define JOFF_FPR(n) ((sljit_sw)(offsetof(mips3_regs, cpr) + (32 + (n)) * sizeof(UINT64))) /* cpr[1][n] */
#define JOFF_FCSR ((sljit_sw)(offsetof(mips3_regs, ccr) + (32 + 31) * sizeof(UINT64))) /* ccr[1][31] */
#define JOFF_SR ((sljit_sw)(offsetof(mips3_regs, cpr) + COP0_Status * sizeof(UINT64))) /* cpr[0][COP0_Status] */
/* mips3_icount, kept in S5 across chained blocks */
#define JICOUNT SLJIT_S5, 0
#define JHI JMEM(JOFF_HI)
#define JLO JMEM(JOFF_LO)

#define OPC_RS(o) (((o) >> 21) & 31)
#define OPC_RT(o) (((o) >> 16) & 31)
#define OPC_RD(o) (((o) >> 11) & 31)
#define OPC_SA(o) (((o) >> 6) & 31)
#define OPC_SIMM(o) ((sljit_sw)(INT16)(o))
#define OPC_UIMM(o) ((sljit_sw)(UINT16)(o))

/*
 * Register helpers. Scratch registers R0-R3 only: S1 and S2 hold a
 * branch condition and a delay slot's host address around these.
 */

#if JIT_HOST64

/**
 * Result of a 32-bit operation in R0, sign extended into a register
 */
static void jit_store32(struct sljit_compiler* C, int reg)
{
	if (jit_cache[reg]) {
		sljit_emit_op1(C, SLJIT_MOV_S32, jit_cache[reg], 0, SLJIT_R0, 0);
		return;
	}
	sljit_emit_op1(C, SLJIT_MOV_S32, SLJIT_R0, 0, SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREG(reg), SLJIT_R0, 0);
}

/**
 * Unsigned 32-bit value in R0 (or an immediate), zero extended into a register
 */
static void jit_store_u32(struct sljit_compiler* C, int reg, sljit_s32 src, sljit_sw srcw)
{
	if (jit_cache[reg]) {
		sljit_emit_op1(C, SLJIT_MOV_U32, jit_cache[reg], 0, src, srcw);
		return;
	}
	sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R0, 0, src, srcw);
	sljit_emit_op1(C, SLJIT_MOV, JREG(reg), SLJIT_R0, 0);
}

/**
 * 0/1 from a 64-bit comparison of two operands into a register
 */
static void jit_setcc(struct sljit_compiler* C, int reg, sljit_s32 cond,
	int rs, sljit_s32 src2, sljit_sw src2w, sljit_sw src2hw)
{
	(void)src2hw;
	sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET(cond & ~1), JREG(rs), src2, src2w);
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R0, 0, cond);
	sljit_emit_op1(C, SLJIT_MOV, JREG(reg), SLJIT_R0, 0);
}

/**
 * 64-bit AND/OR/XOR (NOR with 'invert') rd = rs op rt
 */
static void jit_logic64(struct sljit_compiler* C, sljit_s32 op, int rd, int rs, int rt, int invert)
{
	sljit_emit_op2(C, op, SLJIT_R0, 0, JREG(rs), JREG(rt));
	if (invert)
		sljit_emit_op2(C, SLJIT_XOR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, -1);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
}

/**
 * ORI/XORI: rt = rs op zero-extended immediate
 */
static void jit_logic_imm(struct sljit_compiler* C, sljit_s32 op, int rt, int rs, sljit_sw imm)
{
	sljit_emit_op2(C, op, SLJIT_R0, 0, JREG(rs), SLJIT_IMM, imm);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rt), SLJIT_R0, 0);
}

/**
 * DADDU/DSUBU rd = rs +/- rt
 */
static void jit_add64(struct sljit_compiler* C, int sub, int rd, int rs, int rt)
{
	sljit_emit_op2(C, sub ? SLJIT_SUB : SLJIT_ADD, SLJIT_R0, 0, JREG(rs), JREG(rt));
	sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
}

/**
 * DADDIU rt = rs + sign-extended immediate
 */
static void jit_addi64(struct sljit_compiler* C, int rt, int rs, sljit_sw imm)
{
	sljit_emit_op2(C, SLJIT_ADD, SLJIT_R0, 0, JREG(rs), SLJIT_IMM, imm);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rt), SLJIT_R0, 0);
}

/**
 * DSLL/DSRL/DSRA by 0-63
 */
static void jit_shift64(struct sljit_compiler* C, sljit_s32 op, int rd, int rt, int amount)
{
	sljit_emit_op2(C, op, SLJIT_R0, 0, JREG(rt), SLJIT_IMM, amount);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
}

/**
 * 64-bit value at 'host' into a register (LD). Fast RAM holds host order
 * 32-bit words, so on a big-endian CPU the high word comes first, as in
 * the interpreter's fastram_readdouble(): the two halves are swapped.
 */
static void jit_load64(struct sljit_compiler* C, int rt, sljit_s32 host)
{
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_MEM1(host), 0);
	if (mips3.bigendian)
		sljit_emit_op2(C, SLJIT_ROTL, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 32);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rt), SLJIT_R0, 0);
}

/**
 * A register to 'host' (SD)
 */
static void jit_store64(struct sljit_compiler* C, int rt, sljit_s32 host)
{
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rt));
	if (mips3.bigendian)
		sljit_emit_op2(C, SLJIT_ROTL, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 32);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_MEM1(host), 0, SLJIT_R0, 0);
}

#else   /* 32-bit host: low and high words */

static void jit_store32(struct sljit_compiler* C, int reg)
{
	sljit_emit_op1(C, SLJIT_MOV, JREG(reg), SLJIT_R0, 0);
	sljit_emit_op2(C, SLJIT_ASHR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 31);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(reg), SLJIT_R0, 0);
}

static void jit_store_u32(struct sljit_compiler* C, int reg, sljit_s32 src, sljit_sw srcw)
{
	if (src != SLJIT_R0 && src != SLJIT_IMM) {
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, src, srcw);
		src = SLJIT_R0;
		srcw = 0;
	}
	sljit_emit_op1(C, SLJIT_MOV, JREG(reg), src, srcw);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(reg), SLJIT_IMM, 0);
}

static void jit_move64(struct sljit_compiler* C, sljit_sw dst, sljit_sw src)
{
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JMEM(src));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JMEM(src + 4));
	sljit_emit_op1(C, SLJIT_MOV, JMEM(dst), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JMEM(dst + 4), SLJIT_R1, 0);
}

/**
 * 64-bit comparison: the high words decide (signed for SLT, unsigned
 * for SLTU) unless they are equal, then the low words (unsigned).
 * src2 is a register (src2w its low word offset, src2hw its high word
 * offset) or an immediate (src2w low word, src2hw high word).
 */
static void jit_setcc(struct sljit_compiler* C, int reg, sljit_s32 cond,
	int rs, sljit_s32 src2, sljit_sw src2w, sljit_sw src2hw)
{
	struct sljit_jump* differ, * done;

	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREGH(rs));
	if (src2 == SLJIT_IMM)
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, src2hw);
	else
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, src2, src2hw);
	differ = sljit_emit_cmp(C, SLJIT_NOT_EQUAL, SLJIT_R0, 0, SLJIT_R1, 0);

	/* equal high words: the low words, unsigned */
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs));
	if (src2 == SLJIT_IMM)
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, src2w);
	else
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, src2, src2w);
	sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_LESS, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R2, 0, SLJIT_LESS);
	done = sljit_emit_jump(C, SLJIT_JUMP);

	sljit_set_label(differ, sljit_emit_label(C));
	sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET(cond & ~1), SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R2, 0, cond);

	sljit_set_label(done, sljit_emit_label(C));
	jit_store_u32(C, reg, SLJIT_R2, 0);
}

static void jit_logic64(struct sljit_compiler* C, sljit_s32 op, int rd, int rs, int rt, int invert)
{
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREGH(rs));
	sljit_emit_op2(C, op, SLJIT_R0, 0, SLJIT_R0, 0, JREG(rt));
	sljit_emit_op2(C, op, SLJIT_R1, 0, SLJIT_R1, 0, JREGH(rt));
	if (invert) {
		sljit_emit_op2(C, SLJIT_XOR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, -1);
		sljit_emit_op2(C, SLJIT_XOR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, -1);
	}
	sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(rd), SLJIT_R1, 0);
}

static void jit_logic_imm(struct sljit_compiler* C, sljit_s32 op, int rt, int rs, sljit_sw imm)
{
	sljit_emit_op2(C, op, SLJIT_R0, 0, JREG(rs), SLJIT_IMM, imm);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREGH(rs));
	sljit_emit_op1(C, SLJIT_MOV, JREG(rt), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(rt), SLJIT_R1, 0);
}

/**
 * The carry pair works on registers only, so nothing between can touch the flags
 */
static void jit_add64(struct sljit_compiler* C, int sub, int rd, int rs, int rt)
{
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREGH(rs));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R2, 0, JREG(rt));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R3, 0, JREGH(rt));
	sljit_emit_op2(C, (sub ? SLJIT_SUB : SLJIT_ADD) | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R2, 0);
	sljit_emit_op2(C, sub ? SLJIT_SUBC : SLJIT_ADDC, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R3, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(rd), SLJIT_R1, 0);
}

static void jit_addi64(struct sljit_compiler* C, int rt, int rs, sljit_sw imm)
{
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREGH(rs));
	sljit_emit_op2(C, SLJIT_ADD | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, imm);
	sljit_emit_op2(C, SLJIT_ADDC, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, (imm < 0) ? -1 : 0);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rt), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(rt), SLJIT_R1, 0);
}

/**
 * R0 = low word, R1 = high word, shifted by a constant 0-63
 */
static void jit_shift64(struct sljit_compiler* C, sljit_s32 op, int rd, int rt, int amount)
{
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rt));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREGH(rt));

	if (amount >= 32) {
		amount -= 32;
		if (op == SLJIT_SHL) {
			sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, amount);
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, 0);
		} else {
			sljit_emit_op2(C, op, SLJIT_R0, 0, SLJIT_R1, 0, SLJIT_IMM, amount);
			if (op == SLJIT_ASHR)
				sljit_emit_op2(C, SLJIT_ASHR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 31);
			else
				sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, 0);
		}
	} else if (amount > 0) {
		if (op == SLJIT_SHL) {
			sljit_emit_op2(C, SLJIT_LSHR, SLJIT_R2, 0, SLJIT_R0, 0, SLJIT_IMM, 32 - amount);
			sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, amount);
			sljit_emit_op2(C, SLJIT_OR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R2, 0);
			sljit_emit_op2(C, SLJIT_SHL, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, amount);
		} else {
			sljit_emit_op2(C, SLJIT_SHL, SLJIT_R2, 0, SLJIT_R1, 0, SLJIT_IMM, 32 - amount);
			sljit_emit_op2(C, SLJIT_LSHR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, amount);
			sljit_emit_op2(C, SLJIT_OR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R2, 0);
			sljit_emit_op2(C, op, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, amount);
		}
	}

	sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(rd), SLJIT_R1, 0);
}

/* 'host' is R1 or S2, so the words go through R0 and R2 */
/**
 * (on a big-endian CPU the high word comes first, see the 64-bit host jit_load64)
 */
static void jit_load64(struct sljit_compiler* C, int rt, sljit_s32 host)
{
	sljit_sw lo = mips3.bigendian ? 4 : 0;
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_MEM1(host), lo);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R2, 0, SLJIT_MEM1(host), 4 - lo);
	sljit_emit_op1(C, SLJIT_MOV, JREG(rt), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(rt), SLJIT_R2, 0);
}

static void jit_store64(struct sljit_compiler* C, int rt, sljit_s32 host)
{
	sljit_sw lo = mips3.bigendian ? 4 : 0;
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rt));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_MEM1(host), lo, SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREGH(rt));
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_MEM1(host), 4 - lo, SLJIT_R0, 0);
}

/**
 * MULT/DIV results: LO from R0, HI from R1, both sign extended
 */
static void jit_store_hilo(struct sljit_compiler* C)
{
	sljit_emit_op1(C, SLJIT_MOV, JLO, SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JHI, SLJIT_R1, 0);
	sljit_emit_op2(C, SLJIT_ASHR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 31);
	sljit_emit_op2(C, SLJIT_ASHR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 31);
	sljit_emit_op1(C, SLJIT_MOV, JMEM(JOFF_LO + 4), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, JMEM(JOFF_HI + 4), SLJIT_R1, 0);
}

#endif  /* JIT_HOST64 */

/**
 * JAL/JALR link: the return address, sign extended
 */
static void jit_store_link(struct sljit_compiler* C, int reg, UINT32 value)
{
	if (reg == 0)
		return;
#ifdef JIT_HOST64
	sljit_emit_op1(C, SLJIT_MOV, JREG(reg), SLJIT_IMM, (sljit_sw)(INT32)value);
#else
	sljit_emit_op1(C, SLJIT_MOV, JREG(reg), SLJIT_IMM, (sljit_sw)value);
	sljit_emit_op1(C, SLJIT_MOV, JREGH(reg), SLJIT_IMM, ((INT32)value < 0) ? -1 : 0);
#endif
}

/*
 * Instruction translation
 *
 * Each case mirrors the interpreter in mips3.c exactly, including
 * which instructions skip a write to r0 and which do not.
 */

enum {
	JIT_NONE = 0, /* not translatable */
	JIT_SIMPLE, /* translatable, falls through */
	JIT_MEM, /* load or store, falls through (may side exit) */
	JIT_BRANCH /* translatable branch or jump (needs a delay slot) */
};

/* translation context of one block */
struct jit_ctx {
	struct sljit_compiler* C;
	UINT32 pc; /* address of the first instruction */
	UINT32 count; /* instructions on the straight path */
	UINT32 cost[JIT_MAX_BLOCK + 1]; /* cycles before instruction n (prefix sums) */
	UINT32 acct; /* instruction up to which cycles are already taken */
	UINT8 target[JIT_MAX_BLOCK]; /* instruction n is a jump target in the block */
	struct sljit_label* label[JIT_MAX_BLOCK];
	int npending;
	struct {
		struct sljit_jump* jump;
		UINT32 index;
	} pending[JIT_MAX_BLOCK * 2]; /* jumps to labels not emitted yet */
	int nexits;
	struct {
		struct sljit_jump* jump;
		UINT32 index; /* instruction to resume at */
		UINT32 cycles; /* cycles still to take */
	} exits[JIT_MAX_EXITS];
};

static int jit_classify(UINT32 op)
{
	if (vr5500_extra_opcode(op)) return JIT_NONE;
	/* the VR5500 data cache lines (see jit_compile) */
	if (mips3.cpr[0][COP0_PRId] == 0x5500 && (op >> 26) == 0x2f)
		return JIT_NONE;
	switch (op >> 26) {
	case 0x00 : /* SPECIAL */
		switch (op & 63) {
		case 0x00 : case 0x02 : case 0x03 : case 0x04 : case 0x06 : case 0x07 :
		case 0x0f :
		case 0x10 : case 0x11 : case 0x12 : case 0x13 :
		case 0x18 : case 0x19 : case 0x1a : case 0x1b : /* MULT MULTU DIV DIVU */
		case 0x20 : case 0x21 : case 0x22 : case 0x23 :
		case 0x24 : case 0x25 : case 0x26 : case 0x27 :
		case 0x2a : case 0x2b :
		case 0x2c : case 0x2d : case 0x2e : case 0x2f :
		case 0x38 : case 0x3a : case 0x3b : case 0x3c : case 0x3e : case 0x3f :
			return JIT_SIMPLE;
		case 0x14 : case 0x16 : case 0x17 : /* DSLLV DSRLV DSRAV */
			return JIT_HOST64 ? JIT_SIMPLE : JIT_NONE;
		case 0x08 : case 0x09 : /* JR, JALR */
			return JIT_BRANCH;
		}
		return JIT_NONE;

	case 0x01 : /* REGIMM */
		if (OPC_RT(op) <= 0x03) /* BLTZ, BGEZ, BLTZL, BGEZL */
			return JIT_BRANCH;
		if (OPC_RT(op) == 0x10 || OPC_RT(op) == 0x11) /* BLTZAL, BGEZAL */
			return JIT_BRANCH;
		return JIT_NONE;

	case 0x02 : case 0x03 : /* J, JAL */
	case 0x04 : case 0x05 : case 0x06 : case 0x07 : /* BEQ, BNE, BLEZ, BGTZ */
	case 0x14 : case 0x15 : case 0x16 : case 0x17 : /* BEQL, BNEL, BLEZL, BGTZL */
		return JIT_BRANCH;

	case 0x11 : /* COP1 */
		if (OPC_RS(op) == 0x08) /* BC1F, BC1T, BC1FL, BC1TL */
			return JIT_BRANCH;
		/*
		 * * An enabled division exception must leave the destination
		 * * intact and enter the guest exception handler at the fault.
		 */
		if (cop1_division(op))
			return JIT_NONE;
		/* the rest through the interpreter's code, with a run time */
		/* check of SR_COP1 (see jit_emit_cop1_guard) */
		return JIT_SIMPLE;

	case 0x31 : case 0x39 : /* LWC1, SWC1 */
		/* the FPU register is selected by the FR mode at run time */
		return JIT_MEM;

	case 0x08 : case 0x09 : case 0x0a : case 0x0b :
	case 0x0c : case 0x0d : case 0x0e : case 0x0f :
	case 0x19 :
	case 0x2f : /* CACHE */
	case 0x33 : /* PREF */
		return JIT_SIMPLE;

	/* LB LH LW LBU LHU LWU SB SH SW LD SD (see jit_emit_mem_address for big-endian CPUs) */
	case 0x20 : case 0x21 : case 0x23 : case 0x24 : case 0x25 : case 0x27 :
	case 0x28 : case 0x29 : case 0x2b : case 0x37 : case 0x3f :
		return JIT_MEM;

	/* LWL LWR SWL SWR LDL LDR SDL SDR (helpers on the host pointer; LDL/LDR native on 64-bit hosts), little-endian CPUs only */
	case 0x22 : case 0x26 : case 0x2a : case 0x2e :
	case 0x1a : case 0x1b : case 0x2c : case 0x2d :
		return mips3.bigendian ? JIT_NONE : JIT_MEM;
	}
	return JIT_NONE;
}

static void jit_cache_writeback(struct sljit_compiler* C);
static void jit_cache_load(struct sljit_compiler* C);

/**
 * The FR mode is not a translation constant: games switch it around short
 * routines (NFL Blitz 2000 in nbanfl for every object it draws), and
 * dropping the translations at each switch makes the recompiler slower
 * than the interpreter. The single precision register n is the low word
 * of cpr[1][n] in FR1 mode and the (n & 1) word of cpr[1][n & ~1] in FR0
 * mode, the same word for an even n. Code touching an odd register, or
 * clearing the high word as FR1 MTC1 and LWC1 do, is emitted for both
 * modes and selected by SR_FR when it runs.
 */
INLINE sljit_sw jit_fpr32(int n, int fr1)
{
	return fr1 ? JOFF_FPR(n) : JOFF_FPR(n & 0x1e) + 4 * (n & 1);
}

/**
 * A jump taken in FR0 mode
 */
static struct sljit_jump* jit_emit_jump_fr0(struct sljit_compiler* C)
{
	sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, JMEM(JOFF_SR), SLJIT_IMM, SR_FR);
	return sljit_emit_jump(C, SLJIT_ZERO);
}

/**
 * The word in R0 into the single precision register n, as the interpreter's set_cop1_reg32()
 */
static void jit_emit_fpr32_store(struct sljit_compiler* C, int n)
{
	struct sljit_jump* fr0, * done;

	fr0 = jit_emit_jump_fr0(C);
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(JOFF_FPR(n)), SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(JOFF_FPR(n) + 4), SLJIT_IMM, 0);
	done = sljit_emit_jump(C, SLJIT_JUMP);
	sljit_set_label(fr0, sljit_emit_label(C));
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(jit_fpr32(n, 0)), SLJIT_R0, 0);
	sljit_set_label(done, sljit_emit_label(C));
}

/**
 * The single precision register n into R0, as the interpreter's get_cop1_reg32()
 */
static void jit_emit_fpr32_load(struct sljit_compiler* C, int n)
{
	struct sljit_jump* fr0, * done;

	if (!(n & 1)) {
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JMEM(JOFF_FPR(n)));
		return;
	}
	fr0 = jit_emit_jump_fr0(C);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JMEM(jit_fpr32(n, 1)));
	done = sljit_emit_jump(C, SLJIT_JUMP);
	sljit_set_label(fr0, sljit_emit_label(C));
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JMEM(jit_fpr32(n, 0)));
	sljit_set_label(done, sljit_emit_label(C));
}

#if JIT_HOST64
/**
 * The most used single precision FPU instructions in native code, on the
 * 64-bit hosts (x86-64 SSE, AArch64), where the host's float operations
 * are the ones the interpreter's C compiles to: same IEEE results.
 * MTC1; ADD.S SUB.S MUL.S (fd = fs op ft, the low word of fd, as
 * the interpreter writes it); NEG.S (sign bit); C.EQ/UEQ/OLT/ULT/OLE/ULE.S
 * (the interpreter computes them as fs == ft, fs < ft, fs <= ft).
 * Returns 0 for the others, which go through the interpreter's code.
 */
static int jit_cop1_native_kind(UINT32 op)
{
	if (OPC_RS(op) == 0x04) /* MTC1 */
		return 1;
	if (OPC_RS(op) != 0x10)
		return 0;
	switch (op & 63) {
	case 0x00 : case 0x01 : case 0x02 : /* ADD.S SUB.S MUL.S */
	case 0x07 : /* NEG.S */
		return 2;
	case 0x32 : case 0x3a : case 0x33 : case 0x3b :
	case 0x34 : case 0x3c : case 0x35 : case 0x3d :
	case 0x36 : case 0x3e :
		/* SET_FCC: the top condition bit (cc 7, bit 31) also clears */
		/* the high word in the interpreter: left to it */
		return fcc_shift[(op >> 8) & 7] >= 31 ? 0 : 2;
	}
	return 0;
}

/**
 * An arithmetic or compare instruction, with the FPU registers of one FR mode
 */
static void jit_emit_cop1_arith(struct sljit_compiler* C, UINT32 op, int fr1)
{
	int ft = (op >> 16) & 31, fs = (op >> 11) & 31, fd = (op >> 6) & 31;
	sljit_s32 fop = 0, set = 0, flag = 0;
	int sh;

	switch (op & 63) {
	case 0x00 :      fop = SLJIT_ADD_F32; break;
	case 0x01 :      fop = SLJIT_SUB_F32; break;
	case 0x02 :      fop = SLJIT_MUL_F32; break;
	case 0x07 : /* NEG.S */
		sljit_emit_op2(C, SLJIT_XOR32, SLJIT_R0, 0, JMEM(jit_fpr32(fs, fr1)), SLJIT_IMM, (sljit_sw)(sljit_s32)0x80000000);
		sljit_emit_op1(C, SLJIT_MOV32, JMEM(jit_fpr32(fd, fr1)), SLJIT_R0, 0);
		return;
	case 0x32 : case 0x3a : case 0x33 : case 0x3b :     set = SLJIT_SET_ORDERED_EQUAL; flag = SLJIT_ORDERED_EQUAL; break;
	case 0x34 : case 0x3c : case 0x35 : case 0x3d :     set = SLJIT_SET_ORDERED_LESS; flag = SLJIT_ORDERED_LESS; break;
	default :                                                                        set = SLJIT_SET_ORDERED_LESS_EQUAL; flag = SLJIT_ORDERED_LESS_EQUAL; break;
	}
	sljit_emit_fop1(C, SLJIT_MOV_F32, SLJIT_FR0, 0, JMEM(jit_fpr32(fs, fr1)));
	if (fop) {
		sljit_emit_fop2(C, fop, SLJIT_FR0, 0, SLJIT_FR0, 0, JMEM(jit_fpr32(ft, fr1)));
		sljit_emit_fop1(C, SLJIT_MOV_F32, JMEM(jit_fpr32(fd, fr1)), SLJIT_FR0, 0);
		return;
	}
	/* SET_FCC: condition bit cc of the FCSR */
	sh = fcc_shift[(op >> 8) & 7];
	sljit_emit_fop1(C, SLJIT_CMP_F32 | set, SLJIT_FR0, 0, JMEM(jit_fpr32(ft, fr1)));
	sljit_emit_op_flags(C, SLJIT_MOV32, SLJIT_R0, 0, flag);
	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, sh);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, JMEM(JOFF_FCSR), SLJIT_IMM, (sljit_sw)(sljit_s32) ~(1u << sh));
	sljit_emit_op2(C, SLJIT_OR32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(JOFF_FCSR), SLJIT_R1, 0);
}

static int jit_emit_cop1_native(struct sljit_compiler* C, UINT32 op)
{
	int ft = (op >> 16) & 31, fs = (op >> 11) & 31, fd = (op >> 6) & 31;
	struct sljit_jump* fr0, * done;

	switch (jit_cop1_native_kind(op)) {
	case 1 : /* MTC1: the low word of rt */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JREG(OPC_RT(op)));
		jit_emit_fpr32_store(C, fs);
		return 1;
	case 2 :
		/* even registers only: the same words in both modes (the */
		/* compares have the condition code, a multiple of 4, in fd) */
		if (!((ft | fs | fd) & 1)) {
			jit_emit_cop1_arith(C, op, 1);
			return 1;
		}
		fr0 = jit_emit_jump_fr0(C);
		jit_emit_cop1_arith(C, op, 1);
		done = sljit_emit_jump(C, SLJIT_JUMP);
		sljit_set_label(fr0, sljit_emit_label(C));
		jit_emit_cop1_arith(C, op, 0);
		sljit_set_label(done, sljit_emit_label(C));
		return 1;
	}
	return 0;
}
#endif

static void jit_emit_simple(struct sljit_compiler* C, UINT32 op)
{
	int rs = OPC_RS(op), rt = OPC_RT(op), rd = OPC_RD(op), sa = OPC_SA(op);

	/* COP1: the interpreter's code (FPU registers live in mips3, and the */
	/* moves to and from the CPU registers go through mips3.r) */
	if ((op >> 26) == 0x11) {
#if JIT_HOST64
		if (jit_emit_cop1_native(C, op))
			return;
#endif
		jit_cache_writeback(C);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)op);
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS1V(32), SLJIT_IMM, SLJIT_FUNC_ADDR(jit_cop1_helper));
		jit_cache_load(C);
		return;
	}

	switch (op >> 26) {
	case 0x00 : /* SPECIAL */
		switch (op & 63) {
		case 0x00 : /* SLL */
			if (rd) {
				sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, JREG(rt), SLJIT_IMM, sa); jit_store32(C, rd);
			}
			break;
		case 0x02 : /* SRL */
			if (rd) {
				sljit_emit_op2(C, SLJIT_LSHR32, SLJIT_R0, 0, JREG(rt), SLJIT_IMM, sa); jit_store32(C, rd);
			}
			break;
		case 0x03 : /* SRA */
			if (rd) {
				sljit_emit_op2(C, SLJIT_ASHR32, SLJIT_R0, 0, JREG(rt), SLJIT_IMM, sa); jit_store32(C, rd);
			}
			break;
		case 0x04 : /* SLLV */
			if (rd) {
				sljit_emit_op2(C, SLJIT_MSHL32, SLJIT_R0, 0, JREG(rt), JREG(rs)); jit_store32(C, rd);
			}
			break;
		case 0x06 : /* SRLV */
			if (rd) {
				sljit_emit_op2(C, SLJIT_MLSHR32, SLJIT_R0, 0, JREG(rt), JREG(rs)); jit_store32(C, rd);
			}
			break;
		case 0x07 : /* SRAV */
			if (rd) {
				sljit_emit_op2(C, SLJIT_MASHR32, SLJIT_R0, 0, JREG(rt), JREG(rs)); jit_store32(C, rd);
			}
			break;
		case 0x0f : /* SYNC */
			break;
#if JIT_HOST64
		case 0x10 : /* MFHI */
			if (rd) {
				sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JHI); sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
			}
			break;
		case 0x11 : /* MTHI */
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs)); sljit_emit_op1(C, SLJIT_MOV, JHI, SLJIT_R0, 0);
			break;
		case 0x12 : /* MFLO */
			if (rd) {
				sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JLO); sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
			}
			break;
		case 0x13 : /* MTLO */
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs)); sljit_emit_op1(C, SLJIT_MOV, JLO, SLJIT_R0, 0);
			break;
#else
		case 0x10 : /* MFHI */
			if (rd) jit_move64(C, JOFF_R(rd), JOFF_HI);
			break;
		case 0x11 : /* MTHI */
			jit_move64(C, JOFF_HI, JOFF_R(rs));
			break;
		case 0x12 : /* MFLO */
			if (rd) jit_move64(C, JOFF_R(rd), JOFF_LO);
			break;
		case 0x13 : /* MTLO */
			jit_move64(C, JOFF_LO, JOFF_R(rs));
			break;
#endif
#if JIT_HOST64
		case 0x14 : /* DSLLV */
		case 0x16 : /* DSRLV */
		case 0x17 : /* DSRAV */
			if (rd) {
				sljit_s32 shift = ((op & 63) == 0x14) ? SLJIT_MSHL : ((op & 63) == 0x16) ? SLJIT_MLSHR : SLJIT_MASHR;
				sljit_emit_op2(C, shift, SLJIT_R0, 0, JREG(rt), JREG(rs));
				sljit_emit_op1(C, SLJIT_MOV, JREG(rd), SLJIT_R0, 0);
			}
			break;
#endif
		case 0x18 : /* MULT */
		case 0x19 : /* MULTU */
#if JIT_HOST64
			sljit_emit_op1(C, ((op & 63) == 0x18) ? SLJIT_MOV_S32 : SLJIT_MOV_U32, SLJIT_R0, 0, JREG(rs));
			sljit_emit_op1(C, ((op & 63) == 0x18) ? SLJIT_MOV_S32 : SLJIT_MOV_U32, SLJIT_R1, 0, JREG(rt));
			sljit_emit_op2(C, SLJIT_MUL, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
			sljit_emit_op2(C, SLJIT_ASHR, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, 32);
			sljit_emit_op1(C, SLJIT_MOV_S32, SLJIT_R0, 0, SLJIT_R0, 0);
			sljit_emit_op1(C, SLJIT_MOV_S32, SLJIT_R1, 0, SLJIT_R1, 0);
			sljit_emit_op1(C, SLJIT_MOV, JLO, SLJIT_R0, 0);
			sljit_emit_op1(C, SLJIT_MOV, JHI, SLJIT_R1, 0);
#else
			/* 32x32 -> 64 into R1:R0, then both halves sign extended */
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs));
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREG(rt));
			sljit_emit_op0(C, ((op & 63) == 0x18) ? SLJIT_LMUL_SW : SLJIT_LMUL_UW);
			jit_store_hilo(C);
#endif
			break;
		case 0x1a : /* DIV */
		case 0x1b : /* DIVU: nothing happens on a zero divisor */
		{
			struct sljit_jump* zero;
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, JREG(rt));
			zero = sljit_emit_cmp(C, SLJIT_EQUAL | SLJIT_32, SLJIT_R1, 0, SLJIT_IMM, 0);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, JREG(rs));
			sljit_emit_op0(C, ((op & 63) == 0x1a) ? SLJIT_DIVMOD_S32 : SLJIT_DIVMOD_U32);
#if JIT_HOST64
			sljit_emit_op1(C, SLJIT_MOV_S32, SLJIT_R0, 0, SLJIT_R0, 0);
			sljit_emit_op1(C, SLJIT_MOV_S32, SLJIT_R1, 0, SLJIT_R1, 0);
			sljit_emit_op1(C, SLJIT_MOV, JLO, SLJIT_R0, 0);
			sljit_emit_op1(C, SLJIT_MOV, JHI, SLJIT_R1, 0);
#else
			jit_store_hilo(C);
#endif
			sljit_set_label(zero, sljit_emit_label(C));
			break;
		}
		case 0x20 : /* ADD (no overflow trap; writes even r0, like the interpreter) */
			sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, JREG(rs), JREG(rt)); jit_store32(C, rd);
			break;
		case 0x21 : /* ADDU */
			if (rd) {
				sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, JREG(rs), JREG(rt)); jit_store32(C, rd);
			}
			break;
		case 0x22 : /* SUB (as ADD) */
			sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R0, 0, JREG(rs), JREG(rt)); jit_store32(C, rd);
			break;
		case 0x23 : /* SUBU */
			if (rd) {
				sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R0, 0, JREG(rs), JREG(rt)); jit_store32(C, rd);
			}
			break;
		case 0x24 : /* AND */
			if (rd) jit_logic64(C, SLJIT_AND, rd, rs, rt, 0);
			break;
		case 0x25 : /* OR */
			if (rd) jit_logic64(C, SLJIT_OR, rd, rs, rt, 0);
			break;
		case 0x26 : /* XOR */
			if (rd) jit_logic64(C, SLJIT_XOR, rd, rs, rt, 0);
			break;
		case 0x27 : /* NOR */
			if (rd) jit_logic64(C, SLJIT_OR, rd, rs, rt, 1);
			break;
		case 0x2a : /* SLT */
			if (rd) jit_setcc(C, rd, SLJIT_SIG_LESS, rs, JREG(rt), JOFF_R(rt) + 4);
			break;
		case 0x2b : /* SLTU */
			if (rd) jit_setcc(C, rd, SLJIT_LESS, rs, JREG(rt), JOFF_R(rt) + 4);
			break;
		case 0x2c : /* DADD (as DADDU, but writes even r0) */
			jit_add64(C, 0, rd, rs, rt);
			break;
		case 0x2d : /* DADDU */
			if (rd) jit_add64(C, 0, rd, rs, rt);
			break;
		case 0x2e : /* DSUB (as DSUBU, but writes even r0) */
			jit_add64(C, 1, rd, rs, rt);
			break;
		case 0x2f : /* DSUBU */
			if (rd) jit_add64(C, 1, rd, rs, rt);
			break;
		case 0x38 : /* DSLL */
		case 0x3c : /* DSLL32 */
			if (rd) jit_shift64(C, SLJIT_SHL, rd, rt, sa + ((op & 4) ? 32 : 0));
			break;
		case 0x3a : /* DSRL */
		case 0x3e : /* DSRL32 */
			if (rd) jit_shift64(C, SLJIT_LSHR, rd, rt, sa + ((op & 4) ? 32 : 0));
			break;
		case 0x3b : /* DSRA */
		case 0x3f : /* DSRA32 */
			if (rd) jit_shift64(C, SLJIT_ASHR, rd, rt, sa + ((op & 4) ? 32 : 0));
			break;
		}
		break;

	case 0x08 : /* ADDI (no overflow trap) */
	case 0x09 : /* ADDIU */
		if (rt) {
			sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, JREG(rs), SLJIT_IMM, OPC_SIMM(op)); jit_store32(C, rt);
		}
		break;
	case 0x0a : /* SLTI */
		if (rt) jit_setcc(C, rt, SLJIT_SIG_LESS, rs, SLJIT_IMM, OPC_SIMM(op), (OPC_SIMM(op) < 0) ? -1 : 0);
		break;
	case 0x0b : /* SLTIU (against the sign-extended immediate) */
		if (rt) jit_setcc(C, rt, SLJIT_LESS, rs, SLJIT_IMM, OPC_SIMM(op), (OPC_SIMM(op) < 0) ? -1 : 0);
		break;
	case 0x0c : /* ANDI */
		if (rt) {
			sljit_emit_op2(C, SLJIT_AND, SLJIT_R0, 0, JREG(rs), SLJIT_IMM, OPC_UIMM(op)); jit_store_u32(C, rt, SLJIT_R0, 0);
		}
		break;
	case 0x0d : /* ORI */
		if (rt) jit_logic_imm(C, SLJIT_OR, rt, rs, OPC_UIMM(op));
		break;
	case 0x0e : /* XORI */
		if (rt) jit_logic_imm(C, SLJIT_XOR, rt, rs, OPC_UIMM(op));
		break;
	case 0x0f : /* LUI */
		if (rt) {
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)(INT32)(OPC_UIMM(op) << 16)); jit_store32(C, rt);
		}
		break;
	case 0x19 : /* DADDIU */
		if (rt) jit_addi64(C, rt, rs, OPC_SIMM(op));
		break;
	case 0x2f : /* CACHE */
	case 0x33 : /* PREF */
		break;
	}
}

/**
 * Cycles the interpreter takes for an instruction
 */
static UINT32 jit_cycles(UINT32 op)
{
	if ((op >> 26) == 0x00)
		switch (op & 63) {
		case 0x18 : case 0x19 :   return 1 + 3; /* MULT MULTU */
		case 0x1a : case 0x1b :   return 1 + 35; /* DIV DIVU */
		}
	return 1;
}

static int jit_mem_size(UINT32 op)
{
	switch (op >> 26) {
	case 0x20 : case 0x24 : case 0x28 :                        return 1;
	case 0x21 : case 0x25 : case 0x29 :                        return 2;
	case 0x23 : case 0x27 : case 0x2b :                        return 4;
	case 0x22 : case 0x26 : case 0x2a : case 0x2e :     return 4; /* aligned word */
	case 0x31 : case 0x39 :                                           return 4; /* LWC1 SWC1 */
	}
	return 8;
}

/**
 * LWL/LWR/SWL/SWR/LDL/LDR/SDL/SDR once the aligned word (or doubleword)
 * is known to be in fast RAM: the same arithmetic as lwl_le and the
 * others in mips3.c, on the host pointer instead of a lookup through
 * the memory handlers. 'host' points at the aligned access; words are
 * in host order there, as in the fastram_* handlers.
 */
static UINT64 jit_host_read64(const UINT8* host)
{
	UINT64 first = *(const data32_t*)host;
	UINT64 second = *(const data32_t*)(host + 4);
	return first | (second << 32);
}

static void jit_host_write64(UINT8* host, UINT64 data)
{
	*(data32_t*)host = (data32_t)data;
	*(data32_t*)(host + 4) = (data32_t)(data >> 32);
}

static void jit_lwl(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	data32_t temp = *(data32_t*)host;
	if (RTREG) {
		if ((offs & 3) == 3) RTVAL64 = (INT32)temp;
		else {
			int shift = 8 * (offs & 3);
			RTVAL64 = (INT32)((RTVAL32 & (0x00ffffff >> shift)) | (temp << (24 - shift)));
		}
	}
}

static void jit_lwr(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	data32_t temp = *(data32_t*)host;
	if (RTREG) {
		if (!(offs & 3)) RTVAL64 = (INT32)temp;
		else {
			int shift = 8 * (offs & 3);
			RTVAL64 = (INT32)((RTVAL32 & (0xffffff00 << (24 - shift))) | (temp >> shift));
		}
	}
}

static void jit_ldl(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	UINT64 temp = jit_host_read64(host);
	if (RTREG) {
		if ((offs & 7) == 7) RTVAL64 = temp;
		else {
			UINT64 mask = ~((UINT64)0xff << 56);
			int shift = 8 * (offs & 7);
			RTVAL64 = (RTVAL64 & (mask >> shift)) | (temp << (56 - shift));
		}
	}
}

static void jit_ldr(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	UINT64 temp = jit_host_read64(host);
	if (RTREG) {
		if (!(offs & 7)) RTVAL64 = temp;
		else {
			UINT64 mask = ~((UINT64)0xff);
			int shift = 8 * (offs & 7);
			RTVAL64 = (RTVAL64 & (mask << (56 - shift))) | (temp >> shift);
		}
	}
}

static void jit_swl(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	if ((offs & 3) == 3) *(data32_t*)host = RTVAL32;
	else {
		data32_t temp = *(data32_t*)host;
		int shift = 8 * (offs & 3);
		*(data32_t*)host = (temp & (0xffffff00 << shift)) | (RTVAL32 >> (24 - shift));
	}
}

static void jit_swr(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	if (!(offs & 3)) *(data32_t*)host = RTVAL32;
	else {
		data32_t temp = *(data32_t*)host;
		int shift = 8 * (offs & 3);
		*(data32_t*)host = (temp & (0x00ffffff >> (24 - shift))) | (RTVAL32 << shift);
	}
}

static void jit_sdl(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	if ((offs & 7) == 7) jit_host_write64(host, RTVAL64);
	else {
		UINT64 temp = jit_host_read64(host);
		UINT64 mask = ~((UINT64)0xff);
		int shift = 8 * (offs & 7);
		jit_host_write64(host, (temp & (mask << shift)) | (RTVAL64 >> (56 - shift)));
	}
}

static void jit_sdr(UINT32 op, UINT8* host)
{
	offs_t offs = SIMMVAL + RSVAL32;
	if (!(offs & 7)) jit_host_write64(host, RTVAL64);
	else {
		UINT64 temp = jit_host_read64(host);
		UINT64 mask = ~((UINT64)0xff << 56);
		int shift = 8 * (offs & 7);
		jit_host_write64(host, (temp & (mask >> (56 - shift))) | (RTVAL64 << shift));
	}
}

/**
 * LWL/LWR/SWL/SWR/LDL/LDR/SDL/SDR: the helper above, or NULL
 */
static void (*jit_mem_helper(UINT32 op))(UINT32, UINT8*)
{
	switch (op >> 26) {
	case 0x22 :      return jit_lwl;
	case 0x26 :      return jit_lwr;
	case 0x2a :      return jit_swl;
	case 0x2e :      return jit_swr;
	case 0x1a :      return jit_ldl;
	case 0x1b :      return jit_ldr;
	case 0x2c :      return jit_sdl;
	case 0x2d :      return jit_sdr;
	}
	return NULL;
}

static int jit_mem_is_store(UINT32 op)
{
	return (op >> 26) >= 0x28 && (op >> 26) != 0x37 && (op >> 26) != 0x31;
}

/* leave before instruction 'index' and let the interpreter run it */
/* cached registers the block writes: back to mips3.r (before leaving or a helper call) */
static UINT8 jit_cache_dirty[32];
static void jit_cache_writeback(struct sljit_compiler* C)
{
	int n;
	for (n = 1; n < 32; n++)
		if (jit_cache[n] && jit_cache_dirty[n])
			sljit_emit_op1(C, SLJIT_MOV, JMEM(JOFF_R(n)), jit_cache[n], 0);
}

/**
 * All cached registers from mips3.r (entering, and after a helper call)
 */
static void jit_cache_load(struct sljit_compiler* C)
{
	int n;
	for (n = 1; n < 32; n++)
		if (jit_cache[n])
			sljit_emit_op1(C, SLJIT_MOV, jit_cache[n], 0, JMEM(JOFF_R(n)));
}

static void jit_add_exit(struct jit_ctx* ctx, struct sljit_jump* jump, UINT32 index)
{
	if (ctx->nexits < JIT_MAX_EXITS) {
		ctx->exits[ctx->nexits].jump = jump;
		ctx->exits[ctx->nexits].index = index;
		ctx->exits[ctx->nexits].cycles = ctx->cost[index] - ctx->cost[ctx->acct];
		ctx->nexits++;
	}
}

/*
 * Host address of a load/store into R1, or a side exit with 'index'
 * instructions completed. The same conditions as the interpreter's fast
 * RAM handlers: the whole access inside one region; stores also leave
 * if they would touch translated code.
 */
static struct sljit_jump* jit_slowload; /* see jit_emit_load */

static int jit_emit_mem_address(struct jit_ctx* ctx, UINT32 op, UINT32 index, int call)
{
	struct sljit_compiler* C = ctx->C;
	struct sljit_jump* found[MIPS3_MAX_FASTRAM];
	struct sljit_jump* fast, * general;
	struct sljit_label* ready;
	int size = jit_mem_size(op);
	int i, k, first, n = 0;
	UINT32 guess;

	/* R0 = (UINT32)(rs + simm), aligned for the unaligned access helpers */
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, JREG(OPC_RS(op)), SLJIT_IMM, OPC_SIMM(op));
#if !(defined SLJIT_UPPER_BITS_ZERO_EXTENDED && SLJIT_UPPER_BITS_ZERO_EXTENDED)
	sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R0, 0, SLJIT_R0, 0);
#endif
	if (jit_mem_helper(op))
		sljit_emit_op2(C, SLJIT_AND, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, ~(sljit_sw)(size - 1) & 0xffffffff);

	/* the page tables (S3 loads, S4 stores): one lookup for most accesses */
	sljit_emit_op2(C, SLJIT_LSHR, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, JIT_PAGE_BITS);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_MEM2(jit_mem_is_store(op) ? SLJIT_S4 : SLJIT_S3, SLJIT_R1), SLJIT_WORD_SHIFT);
	general = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_R1, 0, SLJIT_IMM, 0);
	sljit_emit_op2(C, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R0, 0);
	fast = sljit_emit_jump(C, SLJIT_JUMP);
	sljit_set_label(general, sljit_emit_label(C));

	/* R1 = host pointer, from the region that holds the whole access; the */
	/* regions do not overlap, so their order only matters for speed: the */
	/* one holding the address the registers give now (the block is compiled */
	/* just before it runs) is tried first, the others after it in order */
	guess = (UINT32)mips3.r[OPC_RS(op)] + (UINT32)OPC_SIMM(op);
	first = -1;
	for (i = 0; i < fastram_count; i++)
		if (fastram[i].start >= 0x80000000 && guess >= fastram[i].start && guess <= fastram[i].end)
			first = i;
	for (k = -1; k < fastram_count; k++) {
		struct sljit_jump* miss;
		if (k < 0 && first < 0)
			continue;
		i = (k < 0) ? first : k;
		if (k >= 0 && k == first)
			continue;
		if (fastram[i].start < 0x80000000)
			continue;
		if (fastram[i].end - fastram[i].start + 1 < (UINT32)size)
			continue;
		if (fastram[i].readonly && jit_mem_is_store(op))
			continue;
		/* reads with wait states: through the fast RAM handlers, which count them */
		if (fastram[i].wait && !jit_mem_is_store(op))
			continue;
		sljit_emit_op2(C, SLJIT_SUB, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)fastram[i].start);
		miss = sljit_emit_cmp(C, SLJIT_GREATER, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)(fastram[i].end - fastram[i].start - (size - 1)));
		sljit_emit_op2(C, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)fastram[i].base);
		found[n++] = sljit_emit_jump(C, SLJIT_JUMP);
		sljit_set_label(miss, sljit_emit_label(C));
	}

	/* not fast RAM: let the interpreter do it (or the caller calls the handler) */
	if (call)
		jit_slowload = sljit_emit_jump(C, SLJIT_JUMP);
	else
		jit_add_exit(ctx, sljit_emit_jump(C, SLJIT_JUMP), index);

	ready = sljit_emit_label(C);
	for (i = 0; i < n; i++)
		sljit_set_label(found[i], ready);

	/* a store over translated code: let the interpreter do it (and flush) */
	if (jit_mem_is_store(op)) {
		int g;
		for (g = 0; g < ((size == 8) ? 2 : 1); g++) {
			if (g)
				sljit_emit_op2(C, SLJIT_ADD, SLJIT_R2, 0, SLJIT_R1, 0, SLJIT_IMM, 7);
			else
				sljit_emit_op1(C, SLJIT_MOV, SLJIT_R2, 0, SLJIT_R1, 0);
			sljit_emit_op2(C, SLJIT_LSHR, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, 2);
			sljit_emit_op2(C, SLJIT_AND, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, JIT_CODEMAP_SIZE - 1);
			sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)jit_codemap);
			sljit_emit_op1(C, SLJIT_MOV_U8, SLJIT_R2, 0, SLJIT_MEM2(SLJIT_R0, SLJIT_R2), 0);
			jit_add_exit(ctx, sljit_emit_cmp(C, SLJIT_NOT_EQUAL, SLJIT_R2, 0, SLJIT_IMM, 0), index);
		}
	}
	sljit_set_label(fast, sljit_emit_label(C));

	/* fast RAM holds host order 32-bit words: on a big-endian CPU the */
	/* bytes and halfwords are found as the interpreter's fast RAM */
	/* handlers do (doublewords swap their two words, see jit_load64) */
	if (size == 1 && fastram_byte_xor)
		sljit_emit_op2(C, SLJIT_XOR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)fastram_byte_xor);
	else if (size == 2 && fastram_word_xor)
		sljit_emit_op2(C, SLJIT_XOR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)fastram_word_xor);
	return 1;
}

/**
 * The access itself, through the host pointer in 'host'
 */
static void jit_emit_mem_access(struct sljit_compiler* C, UINT32 op, sljit_s32 host)
{
	int rt = OPC_RT(op);
	sljit_s32 load = 0;

	/* the unaligned ones: the interpreter's helper, now that the access is */
	/* known to be in fast RAM (and, for stores, away from translated code) */
#if JIT_HOST64
	/* LDL/LDR in native code (the hot ones: the game copies with them); */
	/* with s = 8 * (address & 7), exactly the interpreter's results: */
	/* LDL: rt = (rt & (0x00ffffffffffffff >> s)) | (temp << (56 - s)) */
	/* LDR: rt = (rt & (0xffffffffffffff00 << (56 - s))) | (temp >> s) */
	/* (s = 56 for LDL and s = 0 for LDR give the whole doubleword) */
	if ((op >> 26) == 0x1a || (op >> 26) == 0x1b) {
		if (!rt)
			return;
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_MEM1(host), 0);
		sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R2, 0, JREG(OPC_RS(op)), SLJIT_IMM, OPC_SIMM(op));
		sljit_emit_op2(C, SLJIT_AND, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, 7);
		sljit_emit_op2(C, SLJIT_SHL, SLJIT_R2, 0, SLJIT_R2, 0, SLJIT_IMM, 3);
		sljit_emit_op2(C, SLJIT_SUB, SLJIT_R3, 0, SLJIT_IMM, 56, SLJIT_R2, 0);
		if ((op >> 26) == 0x1a) {
			sljit_emit_op2(C, SLJIT_SHL, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R3, 0);
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)(~(sljit_uw)0 >> 8));
			sljit_emit_op2(C, SLJIT_LSHR, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R2, 0);
		} else {
			sljit_emit_op2(C, SLJIT_LSHR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R2, 0);
			sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)(~(sljit_uw)0xff));
			sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R3, 0);
		}
		sljit_emit_op2(C, SLJIT_AND, SLJIT_R1, 0, SLJIT_R1, 0, JREG(rt));
		sljit_emit_op2(C, SLJIT_OR, JREG(rt), SLJIT_R0, 0, SLJIT_R1, 0);
		return;
	}
#endif

	if (jit_mem_helper(op)) {
		void (*helper)(UINT32, UINT8*) = jit_mem_helper(op);
		if (host != SLJIT_R1)
			sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R1, 0, host, 0);
		jit_cache_writeback(C);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)op);
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2V(32, P), SLJIT_IMM, SLJIT_FUNC_ADDR(helper));
		jit_cache_load(C); /* the helper may write rt, and the call clobbers scratch registers */
		return;
	}

	switch (op >> 26) {
	case 0x37 : /* LD */
		if (rt)
			jit_load64(C, rt, host);
		return;
	case 0x20 :      load = SLJIT_MOV_S8; break; /* LB */
	case 0x21 :      load = SLJIT_MOV_S16; break; /* LH */
	case 0x23 :      load = SLJIT_MOV_S32; break; /* LW */
	case 0x24 :      load = SLJIT_MOV_U8; break; /* LBU */
	case 0x25 :      load = SLJIT_MOV_U16; break; /* LHU */
	case 0x27 :      load = SLJIT_MOV_U32; break; /* LWU */

	case 0x28 : /* SB */
		sljit_emit_op1(C, SLJIT_MOV_U8, SLJIT_MEM1(host), 0, JREG(rt));
		return;
	case 0x29 : /* SH */
		sljit_emit_op1(C, SLJIT_MOV_U16, SLJIT_MEM1(host), 0, JREG(rt));
		return;
	case 0x2b : /* SW */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(host), 0, JREG(rt));
		return;
	case 0x3f : /* SD */
		jit_store64(C, rt, host);
		return;
	case 0x31 : /* LWC1 */
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(host), 0);
		jit_emit_fpr32_store(C, rt);
		return;
	case 0x39 : /* SWC1 */
		jit_emit_fpr32_load(C, rt);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(host), 0, SLJIT_R0, 0);
		return;
	}

	/* loads into r0 are dropped, as in the interpreter */
	if (rt) {
		sljit_emit_op1(C, load, SLJIT_R0, 0, SLJIT_MEM1(host), 0);
		if (load == SLJIT_MOV_U8 || load == SLJIT_MOV_U16 || load == SLJIT_MOV_U32)
			jit_store_u32(C, rt, SLJIT_R0, 0);
		else
			jit_store32(C, rt);
	}
}

/**
 * Branch kinds
 */
static int jit_branch_is_conditional(UINT32 op)
{
	switch (op >> 26) {
	case 0x01 : case 0x04 : case 0x05 : case 0x06 : case 0x07 :
	case 0x14 : case 0x15 : case 0x16 : case 0x17 :
	case 0x11 : /* BC1x */
		return 1;
	}
	return 0;
}

/**
 * Branch likely: the delay slot runs only when the branch is taken
 */
static int jit_branch_is_likely(UINT32 op)
{
	switch (op >> 26) {
	case 0x01 :      return (OPC_RT(op) & 0x02) != 0; /* BLTZL, BGEZL */
	case 0x14 : case 0x15 : case 0x16 : case 0x17 :     return 1;
	case 0x11 :      return (OPC_RT(op) & 0x02) != 0; /* BC1FL, BC1TL */
	}
	return 0;
}

/**
 * The register a branch links into, or -1
 */
static int jit_branch_link(UINT32 op)
{
	if ((op >> 26) == 0x03)
		return 31;
	if ((op >> 26) == 0x00 && (op & 63) == 0x09)
		return OPC_RD(op);
	if ((op >> 26) == 0x01 && (OPC_RT(op) & 0x10)) /* BLTZAL, BGEZAL (when taken) */
		return 31;
	return -1;
}

/**
 * Can 'slot' be translated as the delay slot of 'op'?
 */
static int jit_slot_ok(UINT32 op, UINT32 slot)
{
	int kind = jit_classify(slot);
	if (kind == JIT_SIMPLE)
		return 1;
	/* a load/store is checked before the branch, so it must not use the link register */
	return kind == JIT_MEM && (int)OPC_RS(slot) != jit_branch_link(op);
}

/**
 * Take the cycles of the instructions up to 'index' from the timeslice
 */
static void jit_emit_cycles_to(struct jit_ctx* ctx, UINT32 index)
{
	UINT32 cycles = ctx->cost[index] - ctx->cost[ctx->acct];
	if (cycles)
		sljit_emit_op2(ctx->C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, cycles);
}

/**
 * Target address -> instruction index inside the block, or -1
 */
static int jit_target_index(struct jit_ctx* ctx, UINT32 target)
{
	if (target >= ctx->pc && target < ctx->pc + ctx->count * 4 && !(target & 3))
		return (target - ctx->pc) / 4;
	return -1;
}

/**
 * Block chaining. Leaving for an address whose block is translated and
 * fits in what is left of the timeslice, jump straight into it instead of
 * returning to the dispatcher, which would do the same: look the block
 * up, check that its cycles fit, and run it. All blocks and the shared
 * lookup have one stack frame (jit_emit_enter), so the jump lands after
 * the prologue. The lookup reads the block table when it runs, so blocks
 * compiled, replaced or flushed later are seen; a block that is not there
 * (or does not fit) is a return to the dispatcher from the lookup. Target
 * in a register or an immediate. The block ends here.
 */
static void jit_emit_chain(struct sljit_compiler* C, sljit_s32 src, sljit_sw srcw)
{
	jit_cache_emit_chain_jump(&jit_blocks, C, src, srcw);
}

/**
 * Leave for 'target' after the instructions up to 'index'. A target
 * inside the block is reached in native code while the timeslice has
 * room for the rest of the block from there, exactly as the dispatcher
 * would enter a block there; otherwise we return to the dispatcher.
 */
static void jit_emit_leave(struct jit_ctx* ctx, UINT32 index, sljit_s32 src, sljit_sw srcw)
{
	struct sljit_compiler* C = ctx->C;

	jit_emit_cycles_to(ctx, index);
	if (src == SLJIT_IMM) {
		int t = jit_target_index(ctx, (UINT32)srcw);
		if (t >= 0 && ctx->target[t] && ctx->npending < JIT_MAX_BLOCK * 2) {
			struct sljit_jump* jump = sljit_emit_cmp(C, SLJIT_SIG_GREATER_EQUAL | SLJIT_32,
					JICOUNT, SLJIT_IMM, ctx->cost[ctx->count] - ctx->cost[t]);
			if (ctx->label[t])
				sljit_set_label(jump, ctx->label[t]);
			else {
				ctx->pending[ctx->npending].jump = jump;
				ctx->pending[ctx->npending].index = t;
				ctx->npending++;
			}
		}
	}
	jit_cache_writeback(C);
	jit_emit_chain(C, src, srcw);
}

/**
 * Condition of a conditional branch into 'dst' (0/1)
 */
static void jit_emit_condition(struct sljit_compiler* C, UINT32 op, sljit_s32 dst)
{
	int rs = OPC_RS(op), rt = OPC_RT(op);

	/* BC1F / BC1T (and the likely ones): FPU condition bit cc of the FCSR */
	if ((op >> 26) == 0x11) {
		sljit_emit_op1(C, SLJIT_MOV32, dst, 0, JMEM(JOFF_FCSR));
		sljit_emit_op2(C, SLJIT_LSHR32, dst, 0, dst, 0, SLJIT_IMM, fcc_shift[(op >> 18) & 7]);
		sljit_emit_op2(C, SLJIT_AND32, dst, 0, dst, 0, SLJIT_IMM, 1);
		if (!(rt & 1)) /* BC1F */
			sljit_emit_op2(C, SLJIT_XOR32, dst, 0, dst, 0, SLJIT_IMM, 1);
		return;
	}

	/* BEQL BNEL BLEZL BGTZL: the conditions of BEQ BNE BLEZ BGTZ */
	if ((op >> 26) >= 0x14 && (op >> 26) <= 0x17)
		op ^= 0x10 << 26;

#if !JIT_HOST64
	/* 32-bit host: the sign is in the high word, zero needs both */
	switch (op >> 26) {
	case 0x01 : /* BLTZ / BGEZ (and BLTZAL / BGEZAL) */
		sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_SIG_LESS, JREGH(rs), SLJIT_IMM, 0);
		sljit_emit_op_flags(C, SLJIT_MOV, dst, 0, ((rt & 1) == 0) ? SLJIT_SIG_LESS : SLJIT_SIG_GREATER_EQUAL);
		break;
	case 0x04 : /* BEQ */
	case 0x05 : /* BNE */
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, JREG(rs));
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREGH(rs));
		sljit_emit_op2(C, SLJIT_XOR, SLJIT_R0, 0, SLJIT_R0, 0, JREG(rt));
		sljit_emit_op2(C, SLJIT_XOR, SLJIT_R1, 0, SLJIT_R1, 0, JREGH(rt));
		sljit_emit_op2(C, SLJIT_OR | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
		sljit_emit_op_flags(C, SLJIT_MOV, dst, 0, ((op >> 26) == 0x04) ? SLJIT_EQUAL : SLJIT_NOT_EQUAL);
		break;
	case 0x06 : /* BLEZ: negative, or zero */
	case 0x07 : /* BGTZ: the opposite */
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREGH(rs));
		sljit_emit_op2(C, SLJIT_OR | SLJIT_SET_Z, SLJIT_R0, 0, SLJIT_R1, 0, JREG(rs));
		sljit_emit_op_flags(C, SLJIT_MOV, dst, 0, SLJIT_EQUAL);
		sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_SIG_LESS, SLJIT_R1, 0, SLJIT_IMM, 0);
		sljit_emit_op_flags(C, SLJIT_OR, dst, 0, SLJIT_SIG_LESS);
		if ((op >> 26) == 0x07)
			sljit_emit_op2(C, SLJIT_XOR, dst, 0, dst, 0, SLJIT_IMM, 1);
		break;
	}
	return;
#endif

	switch (op >> 26) {
	case 0x01 : /* BLTZ / BGEZ (and BLTZAL / BGEZAL) */
		sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_SIG_LESS, JREG(rs), SLJIT_IMM, 0);
		sljit_emit_op_flags(C, SLJIT_MOV, dst, 0, ((rt & 1) == 0) ? SLJIT_SIG_LESS : SLJIT_SIG_GREATER_EQUAL);
		break;
	case 0x04 : /* BEQ */
	case 0x05 : /* BNE */
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, JREG(rs));
		sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_Z, SLJIT_R1, 0, JREG(rt));
		sljit_emit_op_flags(C, SLJIT_MOV, dst, 0, ((op >> 26) == 0x04) ? SLJIT_EQUAL : SLJIT_NOT_EQUAL);
		break;
	case 0x06 : /* BLEZ */
		sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_SIG_LESS_EQUAL, JREG(rs), SLJIT_IMM, 0);
		sljit_emit_op_flags(C, SLJIT_MOV, dst, 0, SLJIT_SIG_LESS_EQUAL);
		break;
	case 0x07 : /* BGTZ */
		sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_SIG_GREATER, JREG(rs), SLJIT_IMM, 0);
		sljit_emit_op_flags(C, SLJIT_MOV, dst, 0, SLJIT_SIG_GREATER);
		break;
	}
}

static UINT32 jit_branch_target(UINT32 op, UINT32 pc)
{
	if ((op >> 26) == 0x02 || (op >> 26) == 0x03)
		return ((pc + 4) & 0xf0000000) | ((op & 0x03ffffff) << 2);
	return pc + 4 + ((INT32)(INT16)op << 2);
}

/* a plain instruction or a load/store, at instruction 'index' */
/**
 * A plain load (not in a delay slot) outside fast RAM: instead of leaving
 * the block for the interpreter, call the same memory handler it would,
 * in the same state: cached registers written back, pc and ppc as the
 * interpreter has them while it runs the instruction, and mips3_icount
 * as it is before the instruction's own cycle. A handler that changes
 * mips3_icount (a speedup that eats cycles, a timer) ends the block right
 * after the load, where the interpreter would see the new count too;
 * interrupt lines only set Cause bits, which nothing checks before then.
 */
static int jit_load_call_ok(UINT32 op)
{
	switch (op >> 26) {
	case 0x20 : case 0x21 : case 0x23 : case 0x24 : case 0x25 : case 0x27 :
		return 1;
	}
	return 0;
}

static void jit_emit_load_call(struct jit_ctx* ctx, UINT32 op, UINT32 index)
{
	struct sljit_compiler* C = ctx->C;
	UINT32 pending = ctx->cost[index] - ctx->cost[ctx->acct];
	UINT32 addr = ctx->pc + index * 4;
	int rt = OPC_RT(op);
	sljit_sw fn;
	sljit_s32 ext;
	int sign = 0;
	struct sljit_jump* same;

	/* the memory handlers take physical addresses (the interpreter translates */
	/* through the TLB first): only the unmapped KSEG0/KSEG1 can be done here, */
	/* the mapped segments go to the interpreter */
	sljit_emit_op2(C, SLJIT_SUB, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)0x80000000);
	jit_add_exit(ctx, sljit_emit_cmp(C, SLJIT_GREATER_EQUAL, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)0x40000000), index);
	sljit_emit_op2(C, SLJIT_AND, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)0x1fffffff);

	switch (op >> 26) {
	case 0x20 :      fn = offsetof(memory_handlers, readbyte); ext = SLJIT_MOV_S8; sign = 1; break;
	case 0x24 :      fn = offsetof(memory_handlers, readbyte); ext = SLJIT_MOV_U8; break;
	case 0x21 :      fn = offsetof(memory_handlers, readword); ext = SLJIT_MOV_S16; sign = 1; break;
	case 0x25 :      fn = offsetof(memory_handlers, readword); ext = SLJIT_MOV_U16; break;
	case 0x23 :      fn = offsetof(memory_handlers, readlong); ext = SLJIT_MOV_S32; sign = 1; break;
	default :        fn = offsetof(memory_handlers, readlong); ext = SLJIT_MOV_U32; break;
	}
	fn += offsetof(mips3_regs, memory);

	jit_cache_writeback(C);
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(offsetof(mips3_regs, pc)), SLJIT_IMM, (sljit_sw)(addr + 4));
	sljit_emit_op1(C, SLJIT_MOV32, JMEM(offsetof(mips3_regs, ppc)), SLJIT_IMM, (sljit_sw)addr);
	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R1, 0, JICOUNT, SLJIT_IMM, pending);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM0(), (sljit_sw) & mips3_icount, SLJIT_R1, 0);
	/* through the fast RAM handlers the address would only miss fast RAM again */
	/* (unless it is in a region with wait states, which those handlers count) */
	if (mips3.memory.readlong == fastram_readlong && !fastram_has_wait)
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS1(32, 32), SLJIT_MEM0(), (sljit_sw) & fastram_slow + fn - offsetof(mips3_regs, memory));
	else
		sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS1(32, 32), SLJIT_MEM1(SLJIT_S0), fn);
	jit_cache_load(C);

	/* the value, as the interpreter casts it */
	sljit_emit_op1(C, ext, SLJIT_R0, 0, SLJIT_R0, 0);
	if (rt) {
		if (sign)
			jit_store32(C, rt);
		else
			jit_store_u32(C, rt, SLJIT_R0, 0);
	}

	/* the cycle count as the handler left it */
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_MEM0(), (sljit_sw) & mips3_icount);
	sljit_emit_op2(C, SLJIT_SUB32, SLJIT_R2, 0, JICOUNT, SLJIT_IMM, pending);
	same = sljit_emit_cmp(C, SLJIT_EQUAL | SLJIT_32, SLJIT_R1, 0, SLJIT_R2, 0);
	sljit_emit_op2(C, SLJIT_ADD32, JICOUNT, SLJIT_R1, 0, SLJIT_IMM, pending);
	jit_add_exit(ctx, sljit_emit_jump(C, SLJIT_JUMP), index + 1);
	sljit_set_label(same, sljit_emit_label(C));
}

/**
 * SR_COP1 is not a translation constant: the N64 OS (Aleck64) sets and
 * clears it at every thread switch and interrupt, and dropping the
 * translations each time made the recompiler spend most of its time
 * compiling. A COP1 instruction (or a branch with one in its delay slot)
 * instead checks it when it runs, and with the FPU unusable leaves the
 * block before that instruction, so the interpreter raises the
 * coprocessor unusable exception exactly as without the recompiler.
 */
INLINE int jit_is_cop1(UINT32 op)
{
	return (op >> 26) == 0x11;
}

static void jit_emit_cop1_guard(struct jit_ctx* ctx, UINT32 index)
{
	sljit_emit_op2u(ctx->C, SLJIT_AND32 | SLJIT_SET_Z, JMEM(JOFF_SR), SLJIT_IMM, SR_COP1);
	jit_add_exit(ctx, sljit_emit_jump(ctx->C, SLJIT_ZERO), index);
}

static void jit_emit_one(struct jit_ctx* ctx, UINT32 op, UINT32 index, int call)
{
	if (jit_is_cop1(op))
		jit_emit_cop1_guard(ctx, index);

	if (jit_classify(op) == JIT_MEM) {
		call = call && jit_load_call_ok(op);
		jit_emit_mem_address(ctx, op, index, call);
		jit_emit_mem_access(ctx->C, op, SLJIT_R1);
		if (call) {
			struct sljit_jump* done = sljit_emit_jump(ctx->C, SLJIT_JUMP);
			sljit_set_label(jit_slowload, sljit_emit_label(ctx->C));
			jit_emit_load_call(ctx, op, index);
			sljit_set_label(done, sljit_emit_label(ctx->C));
		}
	} else
		jit_emit_simple(ctx->C, op);
}

/**
 * Branch at instruction 'index' with its delay slot.
 * The condition (or jump target) goes into S1 before the delay slot
 * runs, and links are written before it too, as in the interpreter.
 * Unconditional jumps leave the block; conditional branches leave it
 * (or jump inside it) when taken and fall through otherwise.
 */
static void jit_emit_branch(struct jit_ctx* ctx, UINT32 op, UINT32 slot, UINT32 index)
{
	struct sljit_compiler* C = ctx->C;
	UINT32 pc = ctx->pc + index * 4;
	int slot_mem = (jit_classify(slot) == JIT_MEM);
	UINT32 next = pc + 8;
	UINT32 target = jit_branch_target(op, pc);

	/* a BC1x branch or a COP1 delay slot with the FPU unusable: */
	/* the interpreter runs the whole branch */
	if (jit_is_cop1(op) || jit_is_cop1(slot))
		jit_emit_cop1_guard(ctx, index);

	/* a load/store in the delay slot is checked first: a side exit then */
	/* hands the whole branch to the interpreter */
	if (slot_mem) {
		jit_emit_mem_address(ctx, slot, index, 0);
		sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_S2, 0, SLJIT_R1, 0);
	}

	switch (op >> 26) {
	case 0x00 : /* JR / JALR: target is the low 32 bits of rs */
		sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_S1, 0, JREG(OPC_RS(op)));
		if ((op & 63) == 0x09) /* JALR links into rd, even r0 */
			jit_store_link(C, OPC_RD(op), next);
		break;
	case 0x02 : /* J */
		break;
	case 0x03 : /* JAL */
		jit_store_link(C, 31, next);
		break;
	default :
		jit_emit_condition(C, op, SLJIT_S1);
		if ((op >> 26) == 0x01 && (OPC_RT(op) & 0x10)) {
			/* BLTZAL / BGEZAL link only when taken, as in the interpreter */
			struct sljit_jump* nolink = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_S1, 0, SLJIT_IMM, 0);
			jit_store_link(C, 31, next);
			sljit_set_label(nolink, sljit_emit_label(C));
		}
		break;
	}

	/* branch likely: not taken skips the delay slot (its cycle given back, */
	/* since the cycle count after the branch assumes the slot ran), and */
	/* carries on with the instruction after it; taken runs it and leaves */
	if (jit_branch_is_likely(op)) {
		struct sljit_jump* nottaken = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_S1, 0, SLJIT_IMM, 0);
		if (slot_mem)
			jit_emit_mem_access(C, slot, SLJIT_S2);
		else
			jit_emit_simple(C, slot);
		jit_emit_leave(ctx, index + 2, SLJIT_IMM, (sljit_sw)target);
		sljit_set_label(nottaken, sljit_emit_label(C));
		{
			UINT32 slotcost = ctx->cost[index + 2] - ctx->cost[index + 1];
			if (slotcost)
				sljit_emit_op2(C, SLJIT_ADD32, JICOUNT, JICOUNT, SLJIT_IMM, slotcost);
		}
		return;
	}

	/* the delay slot */
	if (slot_mem && jit_mem_helper(slot))
		jit_emit_mem_access(C, slot, SLJIT_S2);
	else if (slot_mem)
		jit_emit_mem_access(C, slot, SLJIT_S2);
	else
		jit_emit_simple(C, slot);

	/* where to go */
	if ((op >> 26) == 0x00)
		jit_emit_leave(ctx, index + 2, SLJIT_S1, 0);
	else if (!jit_branch_is_conditional(op))
		jit_emit_leave(ctx, index + 2, SLJIT_IMM, (sljit_sw)target);
	else {
		/* not taken: carry on with the next instruction in this block */
		struct sljit_jump* fallthrough = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_S1, 0, SLJIT_IMM, 0);
		jit_emit_leave(ctx, index + 2, SLJIT_IMM, (sljit_sw)target);
		sljit_set_label(fallthrough, sljit_emit_label(C));
	}
}

/**
 * The compiler idiom "bnez r, X / beqz r, X / d" (or beqz then bnez),
 * a branch in a delay slot. Exactly one of the two is taken: the first
 * one goes to X with the second as a no-op delay slot (2 instructions),
 * otherwise the second goes to X after its delay slot d (3 instructions).
 */
static int jit_is_branch_pair(UINT32 op, UINT32 slot, UINT32 slot2)
{
	UINT32 a = op >> 26, b = slot >> 26;
	if (!((a == 0x04 && b == 0x05) || (a == 0x05 && b == 0x04)))
		return 0;
	if (OPC_RS(op) != OPC_RS(slot) || OPC_RT(op) != OPC_RT(slot))
		return 0;
	/* same target: offsets differ by one instruction */
	if ((INT16)slot != (INT16)op - 1)
		return 0;
	return jit_classify(slot2) == JIT_SIMPLE;
}

static void jit_emit_branch_pair(struct jit_ctx* ctx, UINT32 op, UINT32 slot2, UINT32 index)
{
	struct sljit_compiler* C = ctx->C;
	UINT32 target = jit_branch_target(op, ctx->pc + index * 4);
	struct sljit_jump* second;

	if (jit_is_cop1(slot2))
		jit_emit_cop1_guard(ctx, index);

	jit_emit_condition(C, op, SLJIT_S1);
	second = sljit_emit_cmp(C, SLJIT_EQUAL, SLJIT_S1, 0, SLJIT_IMM, 0);
	jit_emit_leave(ctx, index + 2, SLJIT_IMM, (sljit_sw)target);
	sljit_set_label(second, sljit_emit_label(C));
	jit_emit_simple(C, slot2);
	jit_emit_leave(ctx, index + 3, SLJIT_IMM, (sljit_sw)target);
}

/**
 * The usual unaligned doubleword load, LDR rt,X(rs) and LDL rt,X+7(rs)
 * in either order: together they replace all of rt with the eight bytes
 * at rs+X, whatever rt held, so the pair is one 8-byte load from there
 * (a side exit when those bytes are not in one fast RAM region lets the
 * interpreter run the two as usual). The instructions between them may
 * only be other LDL/LDR that leave rt and rs alone (the interleaved form
 * compilers emit); no jump may land after the first one, so the second
 * never runs without it. If the block leaves in between, the interpreter
 * runs the second one again on the full value, which changes nothing.
 */
static UINT32 jit_pair_low(UINT32 a, UINT32 b)
{
	return ((a >> 26) == 0x1b) ? a : b; /* the LDR has the low offset */
}

static int jit_fuse_unaligned(struct jit_ctx* ctx, const UINT8* kind, const UINT8* host, UINT32 i, UINT32* partner)
{
	UINT32 op = *(const UINT32*)(host + i * 4);
	UINT32 want, j;
	int rt = OPC_RT(op), rs = OPC_RS(op);

	/* 64-bit hosts only: the load is unaligned, which 32-bit ARM may not take */
	if (!JIT_HOST64)
		return 0;
	if ((op >> 26) != 0x1a && (op >> 26) != 0x1b)
		return 0;
	if (rt == 0 || rt == rs)
		return 0;
	want = ((op >> 26) == 0x1a) ? 0x1b : 0x1a;
	for (j = i + 1; j < ctx->count && j <= i + 32; j++) {
		UINT32 o = *(const UINT32*)(host + j * 4);
		if (kind[j] || ctx->target[j])
			return 0;
		if ((o >> 26) != 0x1a && (o >> 26) != 0x1b)
			return 0;
		if ((int)OPC_RS(o) == rs && (int)OPC_RT(o) == rt && (o >> 26) == want) {
			INT32 lo = (INT16)jit_pair_low(op, o), hi = (INT16)((want == 0x1a) ? o : op);
			if (hi != lo + 7)
				return 0;
			*partner = j;
			return 1;
		}
		if ((int)OPC_RT(o) == rt || (int)OPC_RT(o) == rs || (int)OPC_RS(o) == rt)
			return 0;
	}
	return 0;
}

/* host scratch registers for the register cache (R4 up, caller-saved) */
#if JIT_HOST64
#define JIT_CACHE_MAX_ (SLJIT_NUMBER_OF_REGISTERS - SLJIT_NUMBER_OF_SAVED_REGISTERS - 4)
#define JIT_CACHE_MAX ((JIT_CACHE_MAX_ > 10) ? 10 : JIT_CACHE_MAX_)
#else
#define JIT_CACHE_MAX 0
#endif

/**
 * All blocks and the shared chain lookup have this frame: a chained jump enters after it
 */
static void jit_emit_enter(struct sljit_compiler* C)
{
#if JIT_HOST64
	sljit_emit_enter(C, 0, SLJIT_ARGS0(32), (4 + JIT_CACHE_MAX) | SLJIT_ENTER_FLOAT(1), 6, 0);
#else
	sljit_emit_enter(C, 0, SLJIT_ARGS0(32), 4 + JIT_CACHE_MAX, 6, 0);
#endif
}

/**
 * Leave the shared chain lookup when it misses: a successful chain carries
 * JICOUNT to the next block, a miss returns the address in R0
 */
static void jit_emit_chain_return(struct sljit_compiler* C)
{
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM0(), (sljit_sw) & mips3_icount, JICOUNT);
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
}

static void jit_build_chain(void)
{
	struct sljit_compiler* C = sljit_create_compiler(NULL);

	jit_emit_enter(C);
	jit_cache_build_chain(&jit_blocks, C, JICOUNT, jit_emit_chain_return);
	sljit_free_compiler(C);
}

/**
 * The register an instruction writes (link included), or 0
 */
static int jit_op_writes(UINT32 op)
{
	switch (op >> 26) {
	case 0x00 :
		switch (op & 63) {
		case 0x08 : case 0x0c : case 0x0d : case 0x0f :
		case 0x11 : case 0x13 : case 0x18 : case 0x19 : case 0x1a : case 0x1b :
			return 0;
		}
		return OPC_RD(op);
	case 0x01 :
		return (OPC_RT(op) & 0x10) ? 31 : 0;
	case 0x03 :
		return 31;
	case 0x02 : case 0x04 : case 0x05 : case 0x06 : case 0x07 :
	case 0x28 : case 0x29 : case 0x2a : case 0x2b : case 0x2c : case 0x2d : case 0x2e : case 0x3f :
	case 0x2f : case 0x33 :
		return 0;
	}
	return OPC_RT(op);
}

/**
 * Pick the registers to cache for the 'count' instructions at 'host'
 */
static void jit_cache_choose(const UINT8* host, UINT32 count)
{
	UINT32 uses[32];
	UINT32 i;
	int k, n;

	memset(jit_cache, 0, sizeof(jit_cache));
	memset(jit_cache_dirty, 0, sizeof(jit_cache_dirty));
	if (!JIT_CACHE_MAX)
		return;
	memset(uses, 0, sizeof(uses));
	for (i = 0; i < count; i++) {
		UINT32 op = *(const UINT32*)(host + i * 4);
		int w = jit_op_writes(op);
		uses[OPC_RS(op)]++;
		uses[OPC_RT(op)]++;
		if ((op >> 26) == 0x00)
			uses[OPC_RD(op)]++;
		if (w) {
			uses[w]++;
			jit_cache_dirty[w] = 1;
		}
	}
	for (k = 0; k < JIT_CACHE_MAX; k++) {
		int best = 0;
		for (n = 1; n < 32; n++)
			if (!jit_cache[n] && uses[n] >= 2 && (!best || uses[n] > uses[best]))
				best = n;
		if (!best)
			break;
		jit_cache[best] = SLJIT_R(4 + k);
	}
}

static void jit_compile(struct jit_block* block, UINT32 pc)
{
	static struct jit_ctx ctx;
	static UINT8 kind[JIT_MAX_BLOCK]; /* 0 one, 1 branch, 2 branch pair */
	static UINT8 fused[JIT_MAX_BLOCK]; /* the second half of a fused LDL/LDR pair */
	UINT32 partner;
	struct mips3_fastram* region;
	struct sljit_compiler* C;
	struct sljit_label* entry;
	const UINT8* host;
	UINT32 count = 0, maxcount, op, i;
	int ends = 0, mapped, mem = 0;

	/* the first mapped PC in fast RAM: from now on the tables also hold */
	/* the TLB mapped pages, and TLB changes flush (see jit_mapped) */
	mapped = pc < 0x80000000 || pc >= 0xc0000000;
	if (mapped && !jit_mapped && jit_tlb_host(pc >> JIT_PAGE_BITS, &region)) {
		jit_mapped = 1;
		jit_tables_for = -1;
	}

	/* the page tables, for the regions there are now */
	if (jit_tables_for != fastram_count) {
		if (jit_code_present)
			jit_flush();
		jit_build_tables();
	}

	block->pc = pc;
	block->len = 0;
	block->valid = 1;
	block->code = NULL;
	block->entry = NULL;

	/* code must sit in one fast RAM region (mapped code: in one run of pages) */
	if (pc & 3)
		return;
	host = NULL;
	maxcount = 0;
	if (!mapped) {
		region = find_fastram(pc);
		if (region) {
			host = region->base + (pc - region->start);
			maxcount = (region->end - pc + 1) / 4;
		}
	} else {
		for (i = 0; i < (UINT32)jit_nruns; i++)
			if ((pc >> JIT_PAGE_BITS) - jit_runs[i].vp0 < jit_runs[i].vp1 - jit_runs[i].vp0) {
				UINT32 pages = jit_runs[i].vp1 - (pc >> JIT_PAGE_BITS);
				host = jit_runs[i].host + (pc - (jit_runs[i].vp0 << JIT_PAGE_BITS));
				maxcount = (pages > 1) ? JIT_MAX_BLOCK : (JIT_PAGE_SIZE - (pc & (JIT_PAGE_SIZE - 1))) / 4;
				break;
			}
	}
	if (!host)
		return;
	if (maxcount > JIT_MAX_BLOCK)
		maxcount = JIT_MAX_BLOCK;

#define JIT_OP(n) (*(const UINT32*)(host + (n) * 4))

	memset(kind, 0, sizeof(kind));

	/* walk the straight path: conditional branches fall through, */
	/* unconditional jumps (and branch pairs) end the block */
	while (count < maxcount && !ends) {
		op = JIT_OP(count);
		switch (jit_classify(op)) {
		case JIT_SIMPLE :
		case JIT_MEM :
			kind[count] = 0;
			count++;
			continue;

		case JIT_BRANCH :
			if (count + 3 <= maxcount && jit_is_branch_pair(op, JIT_OP(count + 1), JIT_OP(count + 2))) {
				kind[count] = 2;
				count += 3;
				ends = 1;
				continue;
			}
			if (count + 2 <= maxcount && jit_slot_ok(op, JIT_OP(count + 1))) {
				kind[count] = 1;
				count += 2;
				if (!jit_branch_is_conditional(op))
					ends = 1;
				continue;
			}
			break;
		}
		break;
	}
	if (count == 0)
		return;

	/* cycles and jump targets */
	memset(&ctx.target, 0, sizeof(ctx.target));
	memset(&ctx.label, 0, sizeof(ctx.label));
	ctx.pc = pc;
	ctx.count = count;
	ctx.cost[0] = 0;
	for (i = 0; i < count; i++)
		ctx.cost[i + 1] = ctx.cost[i] + jit_cycles(JIT_OP(i)) + hotspot_cycles(pc + i * 4, JIT_OP(i));
	ctx.target[0] = 1;
	for (i = 0; i < count; i++)
		if (kind[i]) {
			op = JIT_OP(i);
			if ((op >> 26) != 0x00) {
				int t = jit_target_index(&ctx, jit_branch_target(op, pc + i * 4));
				/* only real instruction starts, never a delay slot */
				if (t >= 0) {
					UINT32 k;
					int inslot = 0;
					for (k = 0; k < count; k++)
						if (kind[k] && (UINT32)t > k && (UINT32)t <= k + (kind[k] == 2 ? 2 : 1))
							inslot = 1;
					if (!inslot)
						ctx.target[t] = 1;
				}
			}
			i += (kind[i] == 2) ? 2 : 1;
		}

	C = sljit_create_compiler(NULL);
	if (!C)
		return;
	ctx.C = C;
	ctx.acct = 0;
	ctx.nexits = 0;
	ctx.npending = 0;
	jit_emit_enter(C);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_S0, 0, SLJIT_IMM, (sljit_sw) & mips3);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_S3, 0, SLJIT_IMM, (sljit_sw)jit_rtable);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_S4, 0, SLJIT_IMM, (sljit_sw)jit_wtable);
	sljit_emit_op1(C, SLJIT_MOV32, JICOUNT, SLJIT_MEM0(), (sljit_sw) & mips3_icount);
	entry = sljit_emit_label(C);
	jit_cache_choose(host, count);
	jit_cache_load(C);

	/*
	 * VR5500 cache lines allocated by Create Dirty Exclusive hold data the
	 * fast RAM does not have, and only the interpreter's memory functions
	 * look in them: while any exists, a block with memory instructions
	 * leaves before its first one. Only CACHE, never translated, changes
	 * them, so the check where the block is entered (also from a chained
	 * block) is enough. Dropping the translations instead at each change,
	 * several times a frame in the Y2 games, would recompile all the code.
	 */
	if (mips3.cpr[0][COP0_PRId] == 0x5500) {
		for (i = 0; i < count; i++)
			if (jit_classify(JIT_OP(i)) == JIT_MEM)
				mem = 1;
		if (mem)
			jit_add_exit(&ctx, sljit_emit_cmp(C, SLJIT_NOT_EQUAL | SLJIT_32, SLJIT_MEM0(), (sljit_sw) & mips3.cache_valid, SLJIT_IMM, 0), 0);
	}

	memset(fused, 0, sizeof(fused));
	for (i = 0; i < count; i++) {
		/* a jump target: take the cycles so far, then the label */
		if (ctx.target[i]) {
			jit_emit_cycles_to(&ctx, i);
			ctx.acct = i;
			ctx.label[i] = sljit_emit_label(C);
		}

		op = JIT_OP(i);
		switch (kind[i]) {
		case 0 :
			if (fused[i])
				break; /* done with its pair */
			if (jit_fuse_unaligned(&ctx, kind, host, i, &partner)) {
				/* LDL + LDR of one doubleword: a single 8-byte load */
				UINT32 ld = (0x37 << 26) | (op & 0x03ff0000) | (jit_pair_low(op, JIT_OP(partner)) & 0xffff);
				fused[partner] = 1;
				jit_emit_one(&ctx, ld, i, 0);
			} else
				jit_emit_one(&ctx, op, i, 1);
			break;
		case 1 :
			jit_emit_branch(&ctx, op, JIT_OP(i + 1), i);
			i++;
			break;
		case 2 :
			jit_emit_branch_pair(&ctx, op, JIT_OP(i + 2), i);
			i += 2;
			break;
		}
	}

	/* straight off the end */
	if (!ends)
		jit_emit_leave(&ctx, count, SLJIT_IMM, (sljit_sw)(pc + count * 4));

	/* forward jumps inside the block */
	for (i = 0; i < (UINT32)ctx.npending; i++)
		sljit_set_label(ctx.pending[i].jump, ctx.label[ctx.pending[i].index]);

	/* side exits: resume at that instruction with the interpreter */
	for (i = 0; i < (UINT32)ctx.nexits; i++) {
		sljit_set_label(ctx.exits[i].jump, sljit_emit_label(C));
		jit_cache_writeback(C);
		if (ctx.exits[i].cycles)
			sljit_emit_op2(C, SLJIT_SUB32, JICOUNT, JICOUNT, SLJIT_IMM, ctx.exits[i].cycles);
		sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM0(), (sljit_sw) & mips3_icount, JICOUNT);
		sljit_emit_return(C, SLJIT_MOV32, SLJIT_IMM, (sljit_sw)(pc + ctx.exits[i].index * 4));
	}

#undef JIT_OP

	block->len = ctx.cost[count];
	block->lastpc = pc + count * 4 - 4;
	memset(jit_cache, 0, sizeof(jit_cache));
	block->code = sljit_generate_code(C, 0, NULL);
	if (block->code) {
		sljit_uw entry_addr = sljit_get_label_addr(entry);
		block->entry = (void*)entry_addr;
	}
	sljit_free_compiler(C);
	if (!block->code) {
		block->len = 0;
		return;
	}

	/* remember where translated code lives */
	for (i = 0; i < count; i++)
		jit_codemap[jit_codemap_index(host + i * 4)] = 1;
	jit_tables_code(host, host + count * 4);
	jit_code_present = 1;
}

/**
 * Returns the block at pc, or NULL if it cannot be translated
 */
INLINE struct jit_block* jit_lookup(UINT32 pc)
{
	struct jit_block* block = jit_cache_find(&jit_blocks, pc);
	if (!block) {
		block = jit_cache_reserve(&jit_blocks, pc);
		jit_compile(block, pc);
	}
	return block->len ? block : NULL;
}

#else   /* !MIPS3_JIT_SUPPORTED */

static const int jit_enabled = 0;
INLINE void jit_check_write(const void* host) { }
static void jit_flush(void) { }
static void jit_init(void) { }
static void jit_exit(void) { }
static void jit_tlb_changed(void) { }

#endif  /* MIPS3_JIT_SUPPORTED */

int mips3_jit_available(void)
{
	return MIPS3_JIT_SUPPORTED;
}

void mips3_set_jit(int enable)
{
#if MIPS3_JIT_SUPPORTED
	if (enable && !jit_blocks.table) {
		jit_enabled = 1;
		jit_init();
		/* a loaded state rewrites RAM behind our back */
		if (jit_enabled)
			state_save_register_func_postload(jit_flush);
	} else if (!enable && jit_blocks.table)
		jit_exit();
#endif
}

/**
 * For drivers whose DMA (or another device) writes the fast RAM through
 * the memory handlers instead of the CPU: a write over translated code
 * flushes the translation cache, as a CPU store does. address is a MIPS
 * address in a fast RAM region; other addresses are ignored.
 */
void mips3_ram_written(offs_t address, UINT32 bytes)
{
	struct mips3_fastram* r = find_fastram(address);
	UINT32 i;

	if (!r || r->readonly)
		return;
	for (i = 0; i < bytes && address + i <= r->end; i += 4)
		jit_check_write(&r->base[(address + i - r->start) & ~3]);
}

