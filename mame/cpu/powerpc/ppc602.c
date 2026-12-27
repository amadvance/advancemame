// license:BSD-3-Clause
// copyright-holders:Aaron Giles

struct ppc602_direct_region {
	UINT32 start, size;
	const UINT8* base;
	UINT32 mirror; /* address bits ignored by the data accesses */
	int readonly;
};

static struct ppc602_direct_map {
	struct ppc602_direct_region regions[3];
	unsigned count;
	UINT32 interpreted_pc[4];
	unsigned interpreted_count;
	struct {
		UINT32 start, size;
	} calls[4];
	unsigned call_count;
	const UINT32* idle_code[2]; /* opcodes ending with the branch, with 0 for any opcode */
	unsigned idle_length[2];
	unsigned idle_count;
} ppc602_direct_maps[MAX_CPU];

void ppc602_add_direct_memory(int cpu, UINT32 start, UINT32 size, const void* base, int readonly)
{
	struct ppc602_direct_map* map = &ppc602_direct_maps[cpu];
	struct ppc602_direct_region* region;

	assert_always(map->count < ARRAY_LENGTH(map->regions), "PPC602 direct map is full");
	assert_always(base && !(start & 7) && size && !(size & 7), "Invalid PPC602 direct region");
	region = &map->regions[map->count++];
	region->start = start;
	region->size = size;
	region->base = base;
	region->mirror = 0;
	region->readonly = readonly;
}

/**
 * Set the address bits ignored by the RAM, for the data accesses of the recompiler
 */
void ppc602_set_direct_mirror(int cpu, UINT32 mirror)
{
	struct ppc602_direct_map* map = &ppc602_direct_maps[cpu];

	assert_always(map->count && !map->regions[0].readonly && !map->regions[0].start, "Invalid PPC602 mirror");
	map->regions[0].mirror = mirror;
}

void ppc603_add_call_memory(int cpu, UINT32 start, UINT32 size)
{
	struct ppc602_direct_map* map = &ppc602_direct_maps[cpu];

	assert_always(map->call_count < ARRAY_LENGTH(map->calls), "PPC603 call map is full");
	map->calls[map->call_count].start = start;
	map->calls[map->call_count].size = size;
	++map->call_count;
}

void ppc603_add_idle_code(int cpu, const UINT32* opcodes, unsigned length)
{
	struct ppc602_direct_map* map = &ppc602_direct_maps[cpu];

	assert_always(map->idle_count < ARRAY_LENGTH(map->idle_code), "PPC603 idle code list is full");
	map->idle_code[map->idle_count] = opcodes;
	map->idle_length[map->idle_count] = length;
	++map->idle_count;
}

void ppc602_add_interpreted_pc(int cpu, UINT32 pc)
{
	struct ppc602_direct_map* map = &ppc602_direct_maps[cpu];

	assert_always(map->interpreted_count < ARRAY_LENGTH(map->interpreted_pc), "PPC602 interpreted PC list is full");
	map->interpreted_pc[map->interpreted_count++] = pc;
}

INLINE int ppc602_interpreted_pc(const struct ppc602_direct_map* map, UINT32 pc)
{
	unsigned i;

	for (i = 0; i < map->interpreted_count; ++i)
		if (map->interpreted_pc[i] == pc)
			return 1;
	return 0;
}

INLINE const struct ppc602_direct_map* ppc602_direct_map_for_cpu(int cpu)
{
#if defined(MESS) || defined(MAME_DEBUG)
	return NULL;
#else
	const struct ppc602_direct_map* map = &ppc602_direct_maps[cpu];
	return map->count ? map : NULL;
#endif
}

INLINE const struct ppc602_direct_region* ppc602_opcode_region(const struct ppc602_direct_map* map, UINT32 pc)
{
	unsigned i;

#ifndef LSB_FIRST
	/* With relocation off, retain the core's 64-bit opcode accessor on big-endian hosts. */
	if (!(MSR & MSR_IR))
		return NULL;
#endif
	if (!map || (pc & 3))
		return NULL;
	for (i = 0; i < map->count; ++i)
		if (pc - map->regions[i].start < map->regions[i].size)
			return &map->regions[i];
	return NULL;
}

INLINE UINT32 ppc602_region_opcode(const struct ppc602_direct_region* region, UINT32 pc)
{
	UINT32 opcode;

	memcpy(&opcode, region->base + DWORD_XOR_BE(pc - region->start), sizeof(opcode));
	return opcode;
}

INLINE UINT32 ppc602_fetch(const struct ppc602_direct_map* map, UINT32 pc)
{
	const struct ppc602_direct_region* region = ppc602_opcode_region(map, pc);

	if (region)
		return ppc602_region_opcode(region, pc);
	if (MSR & MSR_IR)
		return ppc_readop_translated(pc);
	return ROPCODE64(pc);
}

#if PPC602_JIT_SUPPORTED
#include "ppc602jit.c"
#endif

void ppc602_exception(int exception)
{
	UINT32 msr = ppc_get_msr();
	UINT32 saved_pc = ppc.npc;
	UINT32 reason = 0;
	UINT32 vector;

	switch (exception) {
	case EXCEPTION_IRQ :
		vector = 0x500;
		break;
	case EXCEPTION_DECREMENTER :
		vector = 0x900;
		ppc.interrupt_pending &= ~2;
		break;
	case EXCEPTION_TRAP :
		vector = 0x700;
		saved_pc = ppc.pc;
		reason = 0x20000;
		break;
	case EXCEPTION_SYSTEM_CALL :
		vector = 0xc00;
		break;
	default :
		fatalerror("ppc602: Unhandled exception %d", exception);
		return;
	}

	SRR0 = saved_pc;
	SRR1 = (msr & 0x87c0ffff) | reason;
	msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE |
		MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI | MSR_LE);
	if (msr & MSR_ILE)
		msr |= MSR_LE;
	ppc_set_msr(msr);

	ppc.npc = ((msr & MSR_IP) ? 0xfff00000 : ppc.ibr) | vector;
	if (exception == EXCEPTION_IRQ && ppc.irq_callback)
		ppc.irq_callback(INPUT_LINE_IRQ0);
	change_pc(ppc.npc);
}

/**
 * ESA and DSA save and restore the machine state surrounding supervisor access.
 */
static void ppc602_esa(UINT32 op)
{
	if (MSR & MSR602_SA)
		longjmp(ppc.exception_jmpbuf, EXCEPTION_TRAP);

	ppc.esasrr = ((MSR & MSR_EE) >> 15) | ((MSR & (MSR602_SA | MSR602_AP)) >> 21) |
		((MSR & MSR_PR) >> 11);
	ppc_set_msr((MSR & ~(MSR602_AP | MSR_EE | MSR_PR)) | MSR602_SA);
}

static void ppc602_dsa(UINT32 op)
{
	if (!(MSR & MSR602_SA))
		longjmp(ppc.exception_jmpbuf, EXCEPTION_TRAP);

	ppc_set_msr((MSR & ~(MSR602_SA | MSR602_AP | MSR_EE | MSR_PR)) |
		((ppc.esasrr & 1) << 15) | ((ppc.esasrr & 6) << 21) | ((ppc.esasrr & 8) << 11));
}

static void ppc602_set_irq_line(int irqline, int state)
{
	if (state)
		ppc.interrupt_pending |= 0x1;
	else
		ppc.interrupt_pending &= ~0x1;
}

INLINE void ppc602_check_interrupts(void)
{
	if (MSR & MSR_EE) {
		if (ppc.interrupt_pending != 0) {
			if (ppc.interrupt_pending & 0x1) {
				ppc602_exception(EXCEPTION_IRQ);
			} else if (ppc.interrupt_pending & 0x2) {
				ppc602_exception(EXCEPTION_DECREMENTER);
			}
		}
	}
}

static void ppc602_reset(void)
{
#if PPC602_JIT_SUPPORTED
	ppc602_jit_clear(cpu_getactivecpu());
#endif
	ppc.pc = ppc.npc = 0xfff00100;

	ppc_set_msr(0x40);
	change_pc(ppc.pc);

	ppc.hid0 = 1;
	ppc.esasrr = ppc.sebr = ppc.ser = 0;
	ppc.tb = ppc.tb_frac602 = ppc.dec_frac = 0;
	DEC = 0xffffffff;

	ppc.interrupt_pending = 0;
}

static int ppc602_execute(int cycles)
{
	int cpu = cpu_getactivecpu();
	const struct ppc602_direct_map* map = ppc602_direct_map_for_cpu(cpu);
#if PPC602_JIT_SUPPORTED
	struct jit_cache* cache = map && options.jit ? ppc602_jit_cache_for_cpu(cpu) : NULL;
	int try_jit;
#endif
	int exception_type;
	ppc_icount = cycles;
	ppc_tb_base_icount = cycles;
	ppc_dec_base_icount = cycles + ppc.dec_frac;
	ppc602_schedule_decrementer();

	change_pc(ppc.npc);

	exception_type = setjmp(ppc.exception_jmpbuf);
	if (exception_type) {
		ppc.npc = ppc.pc;
		ppc602_exception(exception_type);
	}

#if PPC602_JIT_SUPPORTED
	try_jit = cache != NULL;
#endif
	while (ppc_icount > 0) {
		/* Native blocks leave the same instruction boundary as the interpreter. */
#if PPC602_JIT_SUPPORTED
		enum ppc602_jit_result native = try_jit ? ppc602_jit_run(cache, map) : PPC602_JIT_FALLBACK;
		if (native == PPC602_JIT_FALLBACK)
#endif
		{
			UINT32 opcode;

			ppc.pc = ppc.npc;
			CALL_MAME_DEBUG;

			opcode = ppc602_fetch(map, ppc.pc);
#if PPC602_JIT_SUPPORTED && JIT_CACHE_STATS
			if (cache)
				ppc602_jit_record_interpreted(cpu, opcode);
#endif

			ppc.npc = ppc.pc + 4;
			switch (opcode >> 26) {
			case 19 :        optable19[(opcode >> 1) & 0x3ff](opcode); break;
			case 31 :        optable31[(opcode >> 1) & 0x3ff](opcode); break;
			case 59 :        optable59[(opcode >> 1) & 0x3ff](opcode); break;
			case 63 :        optable63[(opcode >> 1) & 0x3ff](opcode); break;
			default :        optable[opcode >> 26](opcode); break;
			}

			ppc_icount--;
		}

		if (ppc_icount == ppc_dec_trigger_cycle) {
			ppc.interrupt_pending |= 0x2;
		}

		ppc602_check_interrupts();
#if PPC602_JIT_SUPPORTED
		/* A native side exit already rejected the next instruction. Let the interpreter run it. */
		try_jit = cache && (native == PPC602_JIT_COMPLETE ||
			(native == PPC602_JIT_FALLBACK && ppc.npc != ppc.pc + 4));
#endif
	}

	ppc.tb_frac602 += ppc_tb_base_icount - ppc_icount;
	ppc.tb += ppc.tb_frac602 / (bus_freq_multiplier * 2);
	ppc.tb_frac602 %= bus_freq_multiplier * 2;

	DEC -= (ppc_dec_base_icount - ppc_icount) / (bus_freq_multiplier * 2);
	ppc.dec_frac = (ppc_dec_base_icount - ppc_icount) % (bus_freq_multiplier * 2);

	return cycles - ppc_icount;
}

