// license:BSD-3-Clause
// copyright-holders:Aaron Giles
void ppc603_exception(int exception)
{
	switch (exception) {
	case EXCEPTION_IRQ : /* External Interrupt */
		if (ppc_get_msr() & MSR_EE) {
			UINT32 msr = ppc_get_msr();

			SRR0 = ppc.npc;
			SRR1 = msr & 0xff73;

			msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE | MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI);
			if (msr & MSR_ILE)
				msr |= MSR_LE;
			else
				msr &= ~MSR_LE;
			ppc_set_msr(msr);

			if (msr & MSR_IP)
				ppc.npc = 0xfff00000 | 0x0500;
			else
				ppc.npc = 0x00000000 | 0x0500;

			ppc.interrupt_pending &= ~0x1;
			change_pc(ppc.npc);
		}
		break;

	case EXCEPTION_DECREMENTER : /* Decrementer overflow exception */
		if (ppc_get_msr() & MSR_EE) {
			UINT32 msr = ppc_get_msr();

			SRR0 = ppc.npc;
			SRR1 = msr & 0xff73;

			msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE | MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI);
			if (msr & MSR_ILE)
				msr |= MSR_LE;
			else
				msr &= ~MSR_LE;
			ppc_set_msr(msr);

			if (msr & MSR_IP)
				ppc.npc = 0xfff00000 | 0x0900;
			else
				ppc.npc = 0x00000000 | 0x0900;

			ppc.interrupt_pending &= ~0x2;
			change_pc(ppc.npc);
		}
		break;

	case EXCEPTION_TRAP : /* Program exception / Trap */
	{
		UINT32 msr = ppc_get_msr();

		SRR0 = ppc.pc;
		SRR1 = (msr & 0xff73) | 0x20000; /* 0x20000 = TRAP bit */

		msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE | MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI);
		if (msr & MSR_ILE)
			msr |= MSR_LE;
		else
			msr &= ~MSR_LE;
		ppc_set_msr(msr);

		if (msr & MSR_IP)
			ppc.npc = 0xfff00000 | 0x0700;
		else
			ppc.npc = 0x00000000 | 0x0700;
		change_pc(ppc.npc);
	}
	break;

	case EXCEPTION_SYSTEM_CALL : /* System call */
	{
		UINT32 msr = ppc_get_msr();

		SRR0 = ppc.npc;
		SRR1 = (msr & 0xff73);

		msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE | MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI);
		if (msr & MSR_ILE)
			msr |= MSR_LE;
		else
			msr &= ~MSR_LE;
		ppc_set_msr(msr);

		if (msr & MSR_IP)
			ppc.npc = 0xfff00000 | 0x0c00;
		else
			ppc.npc = 0x00000000 | 0x0c00;
		change_pc(ppc.npc);
	}
	break;

	case EXCEPTION_SMI :
		if (ppc_get_msr() & MSR_EE) {
			UINT32 msr = ppc_get_msr();

			SRR0 = ppc.npc;
			SRR1 = msr & 0xff73;

			msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE | MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI);
			if (msr & MSR_ILE)
				msr |= MSR_LE;
			else
				msr &= ~MSR_LE;
			ppc_set_msr(msr);

			if (msr & MSR_IP)
				ppc.npc = 0xfff00000 | 0x1400;
			else
				ppc.npc = 0x00000000 | 0x1400;

			ppc.interrupt_pending &= ~0x4;
			change_pc(ppc.npc);
		}
		break;

	case EXCEPTION_DSI :
	{
		UINT32 msr = ppc_get_msr();

		SRR0 = ppc.npc;
		SRR1 = msr & 0xff73;

		msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE | MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI);
		if (msr & MSR_ILE)
			msr |= MSR_LE;
		else
			msr &= ~MSR_LE;
		ppc_set_msr(msr);

		if (msr & MSR_IP)
			ppc.npc = 0xfff00000 | 0x0300;
		else
			ppc.npc = 0x00000000 | 0x0300;

		ppc.interrupt_pending &= ~0x4;
		change_pc(ppc.npc);
	}
	break;

	case EXCEPTION_ISI :
	{
		UINT32 msr = ppc_get_msr();

		SRR0 = ppc.npc;
		SRR1 = msr & 0xff73;

		msr &= ~(MSR_POW | MSR_EE | MSR_PR | MSR_FP | MSR_FE0 | MSR_SE | MSR_BE | MSR_FE1 | MSR_IR | MSR_DR | MSR_RI);
		if (msr & MSR_ILE)
			msr |= MSR_LE;
		else
			msr &= ~MSR_LE;
		ppc_set_msr(msr);

		if (msr & MSR_IP)
			ppc.npc = 0xfff00000 | 0x0400;
		else
			ppc.npc = 0x00000000 | 0x0400;

		ppc.interrupt_pending &= ~0x4;
		change_pc(ppc.npc);
	}
	break;

	default :
		fatalerror("ppc: Unhandled exception %d", exception);
		break;
	}
}

static void ppc603_set_irq_line(int irqline, int state)
{
	if (state) {
		ppc.interrupt_pending |= 0x1;
		if (ppc.irq_callback) {
			ppc.irq_callback(irqline);
		}
	}
}

static void ppc603_set_smi_line(int state)
{
	if (state) {
		ppc.interrupt_pending |= 0x4;
	}
}

INLINE void ppc603_check_interrupts(void)
{
	if (MSR & MSR_EE) {
		if (ppc.interrupt_pending != 0) {
			if (ppc.interrupt_pending & 0x1) {
				ppc603_exception(EXCEPTION_IRQ);
			} else if (ppc.interrupt_pending & 0x2) {
				ppc603_exception(EXCEPTION_DECREMENTER);
			} else if (ppc.interrupt_pending & 0x4) {
				ppc603_exception(EXCEPTION_SMI);
			}
		}
	}
}

static void ppc603_reset(void)
{
#if PPC603_JIT_SUPPORTED
	ppc602_jit_clear(cpu_getactivecpu());
#endif
	ppc.pc = ppc.npc = 0xfff00100;

	ppc_set_msr(0x40);
	change_pc(ppc.pc);

	ppc.hid0 = 1;

	ppc.interrupt_pending = 0;
}

static int ppc603_execute(int cycles)
{
#if PPC603_JIT_SUPPORTED
	int cpu = cpu_getactivecpu();
	const struct ppc602_direct_map* map = ppc602_direct_map_for_cpu(cpu);
	struct jit_cache* cache = map && options.jit ? ppc602_jit_cache_for_cpu(cpu) : NULL;
	int try_jit;
#endif
	int exception_type;
	UINT32 opcode;
	ppc_icount = cycles;
	ppc_tb_base_icount = cycles;
	ppc_dec_base_icount = cycles + ppc.dec_frac;

	/* check if decrementer exception occurs during execution */
	if ((UINT32)(DEC - ppc_icount) > (UINT32)(DEC)) {
		ppc_dec_trigger_cycle = ppc_icount - DEC;
	} else {
		ppc_dec_trigger_cycle = 0x7fffffff;
	}

	change_pc(ppc.npc);

	exception_type = setjmp(ppc.exception_jmpbuf);
	if (exception_type) {
		ppc.npc = ppc.pc;
		ppc603_exception(exception_type);
	}

#if PPC603_JIT_SUPPORTED
	try_jit = cache != NULL;
#endif
	while (ppc_icount > 0) {
		/* native blocks leave at the same instruction boundary as the interpreter */
#if PPC603_JIT_SUPPORTED
		enum ppc602_jit_result native = try_jit ? ppc602_jit_run(cache, map) : PPC602_JIT_FALLBACK;
		if (native == PPC602_JIT_FALLBACK)
#endif
		{
			ppc.pc = ppc.npc;
			CALL_MAME_DEBUG;

#ifdef MESS
			if (MSR & MSR_IR)
				opcode = ppc_readop_translated(ppc.pc);
			else
				opcode = ROPCODE64(ppc.pc);
#else
			/* without the MMU the translation is the identity, and ROPCODE64 follows the opcode region */
			opcode = ROPCODE64(ppc.pc);
#endif
#if PPC603_JIT_SUPPORTED && JIT_CACHE_STATS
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

		ppc603_check_interrupts();
#if PPC603_JIT_SUPPORTED
		/*
		 * A native side exit already rejected the next instruction, let the
		 * interpreter run it. After an interpreted instruction the next one can
		 * start a block: the unsupported instructions are frequent in the 603
		 * code, and the blocks that cannot start there are cached as empty.
		 */
		try_jit = cache && native != PPC602_JIT_PARTIAL;
#endif
	}

	/* update decrementer */
	ppc.dec_frac = ((ppc_dec_base_icount - ppc_icount) % (bus_freq_multiplier * 2));
	DEC -= ((ppc_dec_base_icount - ppc_icount) / (bus_freq_multiplier * 2));

	return cycles - ppc_icount;
}

