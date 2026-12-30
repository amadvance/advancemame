// license:BSD-3-Clause
// copyright-holders:Steve Ellenoff, R. Belmont, Ryan Holtz, Bryan McPhail, Phil Stroffolino
/**
 * ARM60 (ARMv3), big endian.
 */

/*
 * Differences from MAME:
 * Use the legacy CPU interface and interpreter for ARMv3 with PROG32 and
 * DATA32 asserted, as wired on the 3DO. Keep the PC address separate from
 * the CPSR, merging the PSR into R15 only for 26-bit register operands.
 */

#include "driver.h"
#include "debugger.h"
#include "cpu/arm7/arm7core.h"
#include <stdbool.h>

#define N 0x80000000U
#define Z 0x40000000U
#define C 0x20000000U
#define V 0x10000000U
#define I 0x80
#define F 0x40
#define MODE32 0x10

static struct {
	UINT32 r[16];
	UINT32 fiq[7];
	UINT32 bank[4][2];
	UINT32 spsr[16];
	UINT32 cpsr, ppc;
	bool irq, fiq_line, abort;
	int (*irq_callback)(int);
} cpu;
static int icount;

static UINT32* reg_ptr(unsigned reg, unsigned mode)
{
	if (mode == 1 && reg >= 8 && reg <= 14)
		return &cpu.fiq[reg - 8];
	if (reg >= 13 && reg <= 14) {
		switch (mode) {
		case 2 : return &cpu.bank[0][reg - 13];
		case 3 : return &cpu.bank[1][reg - 13];
		case 7 : return &cpu.bank[2][reg - 13];
		case 11 : return &cpu.bank[3][reg - 13];
		}
	}
	return &cpu.r[reg];
}

static UINT32 pc_mask(void)
{
	return cpu.cpsr & MODE32 ? 0xfffffffc : 0x03fffffc;
}

static UINT32 pc_psr(UINT32 pc)
{
	return cpu.cpsr & MODE32 ? pc : (pc & 0x03fffffc) | (cpu.cpsr & 0xf0000003) | ((cpu.cpsr & (I | F)) << 20);
}

static UINT32 read_reg(unsigned reg, unsigned ahead)
{
	return reg == 15 ? pc_psr(cpu.ppc + ahead) : *reg_ptr(reg, cpu.cpsr & 15);
}

static void write_reg(unsigned reg, UINT32 data)
{
	*reg_ptr(reg, cpu.cpsr & 15) = reg == 15 ? data & pc_mask() : data;
}

static void set_cpsr(UINT32 val)
{
	unsigned mode = val & 31;
	if (mode > 3 && mode != 0x10 && mode != 0x11 && mode != 0x12 && mode != 0x13 && mode != 0x17 && mode != 0x1b && mode != 0x1f)
		val = (val & ~31U) | (cpu.cpsr & 31);
	cpu.cpsr = val & 0xf00000df;
	cpu.r[15] &= pc_mask();
}

static void pc_restore(UINT32 value, bool write_pc)
{
	unsigned mode = cpu.cpsr & 15;
	if (cpu.cpsr & MODE32) {
		if (mode != 0 && mode != 15)
			set_cpsr(cpu.spsr[mode]);
	} else {
		UINT32 mask = mode ? 0xf00000c3 : 0xf0000000;
		UINT32 psr = (value & 0xf0000003) | ((value >> 20) & (I | F));
		set_cpsr((cpu.cpsr & ~mask) | (psr & mask));
	}
	if (write_pc)
		cpu.r[15] = value & pc_mask();
}

static void exception(unsigned mode, UINT32 link, UINT32 vector, bool mask_fiq)
{
	cpu.spsr[mode] = cpu.cpsr;
	*reg_ptr(14, mode) = link;
	set_cpsr((cpu.cpsr & ~31U) | MODE32 | mode | I | (mask_fiq ? F : 0));
	cpu.r[15] = vector;
	icount -= 3;
}

static UINT32 ror(UINT32 v, unsigned n)
{
	n &= 31;
	return n ? (v >> n) | (v << (32 - n)) : v;
}

static UINT32 read32(UINT32 addr)
{
	/* ARM rotates an unaligned word read even on a big-endian bus. */
	return ror(program_read_dword_32be(addr & ~3U), (addr & 3) * 8);
}

static bool condition(unsigned cond)
{
	bool n = (cpu.cpsr & N) != 0, z = (cpu.cpsr & Z) != 0;
	bool c = (cpu.cpsr & C) != 0, v = (cpu.cpsr & V) != 0;
	switch (cond) {
	case 0 : return z;
	case 1 : return !z;
	case 2 : return c;
	case 3 : return !c;
	case 4 : return n;
	case 5 : return !n;
	case 6 : return v;
	case 7 : return !v;
	case 8 : return c && !z;
	case 9 : return !c || z;
	case 10 : return n == v;
	case 11 : return n != v;
	case 12 : return !z && n == v;
	case 13 : return z || n != v;
	case 14 : return true;
	default : return false;
	}
}

static UINT32 shift_operand(UINT32 op, bool* carry)
{
	unsigned amount, rm = op & 15, type = (op >> 5) & 3;
	bool by_reg = BIT(op, 4);
	UINT32 value = read_reg(rm, by_reg ? 12 : 8);
	if (by_reg) {
		amount = read_reg((op >> 8) & 15, 8) & 255;
		--icount;
		if (!amount)
			return value;
	} else {
		amount = (op >> 7) & 31;
		if (!amount && type == 0)
			return value;
		if (!amount && type == 3) {
			bool old = *carry;
			*carry = BIT(value, 0);
			return (value >> 1) | (old ? N : 0);
		}
		if (!amount)
			amount = 32;
	}
	switch (type) {
	case 0 :
		*carry = amount <= 32 && BIT(value, 32 - amount);
		return amount < 32 ? value << amount : 0;
	case 1 :
		*carry = amount <= 32 && BIT(value, amount - 1);
		return amount < 32 ? value >> amount : 0;
	case 2 :
		if (amount >= 32) {
			*carry = BIT(value, 31);
			return *carry ? ~0U : 0;
		}
		*carry = BIT(value, amount - 1);
		return (INT32)value >> amount;
	default :
		value = ror(value, amount);
		*carry = BIT(value, 31);
		return value;
	}
}

static void data_processing(UINT32 op)
{
	unsigned code = (op >> 21) & 15, rn = (op >> 16) & 15, rd = (op >> 12) & 15;
	bool s = BIT(op, 20), carry = BIT(cpu.cpsr, 29), overflow = BIT(cpu.cpsr, 28);
	bool compare = code >= 8 && code <= 11;
	UINT32 a = rn == 15 ? cpu.ppc + ((!BIT(op, 25) && BIT(op, 4)) ? 12 : 8) : read_reg(rn, 8);
	UINT32 b, result;
	UINT64 wide;
	INT64 signed_wide;
	unsigned rotation = ((op >> 8) & 15) * 2;
	if (BIT(op, 25)) {
		b = ror(op & 255, rotation);
		if (rotation)
			carry = BIT(b, 31);
	} else
		b = shift_operand(op, &carry);

	if ((code >= 2 && code <= 7) || code == 10 || code == 11) {
		bool subtract = code == 2 || code == 3 || code == 6 || code == 7 || code == 10;
		unsigned extra = code == 5 ? BIT(cpu.cpsr, 29) : (code == 6 || code == 7) ? !BIT(cpu.cpsr, 29) : 0;
		if (code == 3 || code == 7) {
			UINT32 temp = a;
			a = b;
			b = temp;
		}
		if (subtract) {
			result = a - b - extra;
			carry = (UINT64)a >= (UINT64)b + extra;
			signed_wide = (INT64)(INT32)a - (INT32)b - extra;
		} else {
			wide = (UINT64)a + b + extra;
			result = wide;
			carry = wide >> 32;
			signed_wide = (INT64)(INT32)a + (INT32)b + extra;
		}
		overflow = signed_wide > 2147483647LL || signed_wide < -2147483648LL;
	} else {
		switch (code) {
		case 0 : case 8 : result = a & b; break;
		case 1 : case 9 : result = a ^ b; break;
		case 12 : result = a | b; break;
		case 13 : result = b; break;
		case 14 : result = a & ~b; break;
		default : result = ~b; break;
		}
	}
	if (rd == 15 && s && (!compare || !(cpu.cpsr & MODE32))) {
		pc_restore(result, !compare);
		if (!compare)
			icount -= 2;
		return;
	}
	if (s || compare)
		cpu.cpsr = (cpu.cpsr & 0x0fffffff) | (result & N) | (!result ? Z : 0) | (carry ? C : 0) | (overflow ? V : 0);
	if (!compare) {
		write_reg(rd, result);
		if (rd == 15)
			icount -= 2;
	}
}

static void transfer(UINT32 op)
{
	unsigned rn = (op >> 16) & 15, rd = (op >> 12) & 15;
	bool carry = BIT(cpu.cpsr, 29), pre = BIT(op, 24), load = BIT(op, 20), byte = BIT(op, 22);
	UINT32 base = rn == 15 ? cpu.ppc + 8 : read_reg(rn, 8);
	UINT32 delta = BIT(op, 25) ? shift_operand(op, &carry) : op & 4095;
	UINT32 next = BIT(op, 23) ? base + delta : base - delta;
	UINT32 addr = pre ? next : base;
	if ((!pre || BIT(op, 21)) && (!load || rn != rd))
		write_reg(rn, next);
	if (load) {
		UINT32 data = byte ? program_read_byte_32be(addr) : read32(addr);
		if (!cpu.abort)
			write_reg(rd, data);
		icount -= rd == 15 ? 4 : 2;
	} else {
		UINT32 data = read_reg(rd, 12);
		if (byte)
			program_write_byte_32be(addr, data);
		else
			program_write_dword_32be(addr & ~3U, data);
		--icount;
	}
}

static void block_transfer(UINT32 op)
{
	unsigned rn = (op >> 16) & 15, mode = cpu.cpsr & 15;
	bool pre = BIT(op, 24), up = BIT(op, 23), s = BIT(op, 22), load = BIT(op, 20), wb = BIT(op, 21);
	UINT32 list = op & 0xffff, base = rn == 15 ? cpu.ppc + 8 : read_reg(rn, 8);
	unsigned count = __builtin_popcount(list);
	if (!list) {
		list = 0x8000;
		count = 16;
	}
	bool user = s && !BIT(list, 15) && mode != 0 && mode != 15;
	unsigned bank = user ? 0 : mode;
	UINT32 addr = (up ? base + (pre ? 4 : 0) : base - count * 4 + (pre ? 0 : 4)) & ~3U;
	UINT32 next = up ? base + count * 4 : base - count * 4;
	UINT32 pc_value = 0;
	for (unsigned r = 0; r < 16; ++r) {
		if (!BIT(list, r))
			continue;
		if (load) {
			UINT32 value = program_read_dword_32be(addr);
			if (cpu.abort)
				break;
			if (r == 15)
				pc_value = value;
			else
				*reg_ptr(r, bank) = value;
		} else {
			UINT32 value = r == 15 ? pc_psr(cpu.ppc + 12) : *reg_ptr(r, bank);
			if (wb && r == rn && (list & ((1U << r) - 1)))
				value = next;
			program_write_dword_32be(addr, value);
		}
		addr += 4;
	}
	if (wb && (!load || !BIT(list, rn) || reg_ptr(rn, bank) != reg_ptr(rn, mode)))
		*reg_ptr(rn, mode) = next;
	if (load && BIT(list, 15) && !cpu.abort) {
		if (s)
			pc_restore(pc_value, true);
		else
			write_reg(15, pc_value);
		icount -= 2;
	}
	icount -= count + (load ? 1 : 0);
}

static void execute_op(UINT32 op)
{
	if ((op & 0x0fc000f0) == 0x00000090) {
		unsigned rd = (op >> 16) & 15, rn = (op >> 12) & 15;
		UINT32 result = read_reg(op & 15, 8) * read_reg((op >> 8) & 15, 8);
		if (BIT(op, 21))
			result += read_reg(rn, 8);
		write_reg(rd, result);
		if (BIT(op, 20))
			cpu.cpsr = (cpu.cpsr & ~(N | Z)) | (result & N) | (!result ? Z : 0);
		icount -= 2;
		return;
	}
	if ((op & 0x0fb00ff0) == 0x01000090) {
		UINT32 addr = read_reg((op >> 16) & 15, 8), value = read_reg(op & 15, 8), result;
		if (BIT(op, 22)) {
			result = program_read_byte_32be(addr);
			program_write_byte_32be(addr, value);
		} else {
			result = read32(addr);
			program_write_dword_32be(addr & ~3U, value);
		}
		write_reg((op >> 12) & 15, result);
		icount -= 3;
		return;
	}
	if ((op & 0x0fbf0fff) == 0x010f0000) {
		unsigned mode = cpu.cpsr & 15;
		write_reg((op >> 12) & 15, BIT(op, 22) && mode && mode != 15 ? cpu.spsr[mode] : cpu.cpsr);
		return;
	}
	if ((op & 0x0db0f000) == 0x0120f000) {
		unsigned mode = cpu.cpsr & 15;
		bool saved = BIT(op, 22);
		UINT32 data = BIT(op, 25) ? ror(op & 255, ((op >> 8) & 15) * 2) : read_reg(op & 15, 8);
		UINT32 mask = 0;
		for (unsigned i = 0; i < 4; ++i)
			if (BIT(op, 16 + i))
				mask |= 0xffU << (8 * i);
		if (saved && mode && mode != 15)
			cpu.spsr[mode] = (cpu.spsr[mode] & ~mask) | (data & mask);
		else if (!saved) {
			if (!mode)
				mask &= 0xf0000000;
			set_cpsr((cpu.cpsr & ~mask) | (data & mask));
		}
		return;
	}
	switch ((op >> 25) & 7) {
	case 0 : case 1 : data_processing(op); break;
	case 2 : case 3 : transfer(op); break;
	case 4 : block_transfer(op); break;
	case 5 :
		if (BIT(op, 24))
			write_reg(14, pc_psr(cpu.ppc + 4));
		cpu.r[15] = (cpu.ppc + 8 + ((INT32)(op << 8) >> 6)) & pc_mask();
		icount -= 2;
		break;
	case 7 :
		if (BIT(op, 24)) {
			exception(3, cpu.ppc + 4, 8, false);
			break;
		}
	/* ARM60 has no internal CP15. */
	/* fall through */
	default : exception(11, cpu.ppc + 4, 4, false); break;
	}
}

static int arm60_execute(int cycles)
{
	icount = cycles;
	while (icount > 0) {
		if (cpu.abort) {
			cpu.abort = false;
			exception(7, cpu.ppc + 8, 0x10, false);
		} else if (cpu.fiq_line && !(cpu.cpsr & F)) {
			if (cpu.irq_callback)
				cpu.irq_callback(1);
			exception(1, cpu.r[15] + 4, 0x1c, true);
		} else if (cpu.irq && !(cpu.cpsr & I)) {
			if (cpu.irq_callback)
				cpu.irq_callback(0);
			exception(2, cpu.r[15] + 4, 0x18, false);
		}
		cpu.ppc = cpu.r[15];
		CALL_MAME_DEBUG;
		UINT32 op = program_read_dword_32be(cpu.ppc);
		cpu.r[15] = (cpu.ppc + 4) & pc_mask();
		if (condition(op >> 28))
			execute_op(op);
		--icount;
	}
	return cycles - icount;
}

/**
 * Register the state
 */
static void arm60_state_save_register(int index)
{
	state_save_register_item_array("arm60", index, cpu.r);
	state_save_register_item_array("arm60", index, cpu.fiq);
	state_save_register_item_2d_array("arm60", index, cpu.bank);
	state_save_register_item_array("arm60", index, cpu.spsr);
	state_save_register_item("arm60", index, cpu.cpsr);
	state_save_register_item("arm60", index, cpu.ppc);
	state_save_register_memory("arm60", index, "cpu.irq", &cpu.irq, sizeof(cpu.irq), 1);
	state_save_register_memory("arm60", index, "cpu.fiq_line", &cpu.fiq_line, sizeof(cpu.fiq_line), 1);
	state_save_register_memory("arm60", index, "cpu.abort", &cpu.abort, sizeof(cpu.abort), 1);
}

static void arm60_init(int index, int clock, const void* config, int (*callback)(int))
{
	cpu.irq_callback = callback;

	arm60_state_save_register(index);
}

static void arm60_reset(void)
{
	int (*cb)(int) = cpu.irq_callback;
	memset(&cpu, 0, sizeof(cpu));
	cpu.irq_callback = cb;
	cpu.cpsr = 0xd3;
}

static void arm60_get_context(void* dst) { if (dst) memcpy(dst, &cpu, sizeof(cpu)); }
static void arm60_set_context(void* src) { if (src) memcpy(&cpu, src, sizeof(cpu)); }

static void arm60_set_info(UINT32 state, union cpuinfo* info)
{
	if (state >= CPUINFO_INT_REGISTER + ARM7_R0 && state <= CPUINFO_INT_REGISTER + ARM7_R15) {
		write_reg(state - CPUINFO_INT_REGISTER - ARM7_R0, info->i);
		return;
	}
	switch (state) {
	case CPUINFO_INT_PC : case CPUINFO_INT_REGISTER + ARM7_PC : write_reg(15, info->i); break;
	case CPUINFO_INT_SP : write_reg(13, info->i); break;
	case CPUINFO_INT_REGISTER + ARM7_CPSR : set_cpsr(info->i); break;
	case CPUINFO_INT_INPUT_STATE : cpu.irq = info->i != 0; break;
	case CPUINFO_INT_INPUT_STATE + 1 : cpu.fiq_line = info->i != 0; break;
	case CPUINFO_INT_INPUT_STATE + 2 : if (info->i) cpu.abort = true; break;
	}
}

static offs_t arm60_dasm(char* buffer, offs_t pc)
{
#ifdef MAME_DEBUG
	arm7_disasm(buffer, pc, program_read_dword_32be(pc));
#else
	sprintf(buffer, "$%08x", program_read_dword_32be(pc));
#endif
	return 4;
}

void arm60be_get_info(UINT32 state, union cpuinfo* info)
{
	if (state >= CPUINFO_INT_REGISTER + ARM7_R0 && state <= CPUINFO_INT_REGISTER + ARM7_R15) {
		info->i = *reg_ptr(state - CPUINFO_INT_REGISTER - ARM7_R0, cpu.cpsr & 15);
		return;
	}
	if (state >= CPUINFO_STR_REGISTER + ARM7_R0 && state <= CPUINFO_STR_REGISTER + ARM7_R15) {
		unsigned r = state - CPUINFO_STR_REGISTER - ARM7_R0;
		sprintf(info->s = cpuintrf_temp_str(), "R%-2u:%08x", r, *reg_ptr(r, cpu.cpsr & 15));
		return;
	}
	switch (state) {
	case CPUINFO_INT_CONTEXT_SIZE : info->i = sizeof(cpu); break;
	case CPUINFO_INT_INPUT_LINES : info->i = 3; break;
	case CPUINFO_INT_ENDIANNESS : info->i = CPU_IS_BE; break;
	case CPUINFO_INT_CLOCK_DIVIDER : info->i = 1; break;
	case CPUINFO_INT_MIN_INSTRUCTION_BYTES : case CPUINFO_INT_MAX_INSTRUCTION_BYTES : info->i = 4; break;
	case CPUINFO_INT_MIN_CYCLES : info->i = 1; break;
	case CPUINFO_INT_MAX_CYCLES : info->i = 20; break;
	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_PROGRAM : case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 32; break;
	case CPUINFO_INT_PC : case CPUINFO_INT_REGISTER + ARM7_PC : info->i = cpu.r[15]; break;
	case CPUINFO_INT_PREVIOUSPC : info->i = cpu.ppc; break;
	case CPUINFO_INT_SP : info->i = *reg_ptr(13, cpu.cpsr & 15); break;
	case CPUINFO_INT_REGISTER + ARM7_CPSR : info->i = cpu.cpsr; break;
	case CPUINFO_PTR_INIT : info->init = arm60_init; break;
	case CPUINFO_PTR_RESET : info->reset = arm60_reset; break;
	case CPUINFO_PTR_EXECUTE : info->execute = arm60_execute; break;
	case CPUINFO_PTR_GET_CONTEXT : info->getcontext = arm60_get_context; break;
	case CPUINFO_PTR_SET_CONTEXT : info->setcontext = arm60_set_context; break;
	case CPUINFO_PTR_SET_INFO : info->setinfo = arm60_set_info; break;
	case CPUINFO_PTR_DISASSEMBLE : info->disassemble = arm60_dasm; break;
	case CPUINFO_PTR_INSTRUCTION_COUNTER : info->icount = &icount; break;
	case CPUINFO_STR_NAME : strcpy(info->s = cpuintrf_temp_str(), "ARM60BE"); break;
	case CPUINFO_STR_CORE_FAMILY : strcpy(info->s = cpuintrf_temp_str(), "ARM"); break;
	case CPUINFO_STR_CORE_VERSION : strcpy(info->s = cpuintrf_temp_str(), "1.0"); break;
	case CPUINFO_STR_CORE_FILE : strcpy(info->s = cpuintrf_temp_str(), __FILE__); break;
	case CPUINFO_STR_CORE_CREDITS : strcpy(info->s = cpuintrf_temp_str(), "Steve Ellenoff, R. Belmont, Ryan Holtz"); break;
	case CPUINFO_STR_FLAGS : sprintf(info->s = cpuintrf_temp_str(), "%08x", cpu.cpsr); break;
	case CPUINFO_STR_REGISTER + ARM7_PC : sprintf(info->s = cpuintrf_temp_str(), "PC:%08x", cpu.r[15]); break;
	case CPUINFO_STR_REGISTER + ARM7_CPSR : sprintf(info->s = cpuintrf_temp_str(), "CPSR:%08x", cpu.cpsr); break;
	}
}

