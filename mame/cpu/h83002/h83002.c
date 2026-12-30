// license:BSD-3-Clause
// copyright-holders:R. Belmont
/*
 * Hitachi H8/3002 microcontroller emulator
 *
 * Original by The_Author & DynaChicken for the ZiNc emulator.
 *
 * Rewrite for MAME by R. Belmont, including...
 *   - Changed types to MAME standards
 *   - Added MAME cpuintrf glue
 *   - Put all per-CPU state in a struct
 *   - Fixed ADD flag calcs
 *   - Added support for all 8 flag bits
 *   - Added cycle timing (probably not right yet)
 *   - Fixed and optimized interrupt handling
 *   - Optimized main execution loop
 *   - Added new opcodes for ND-1 and System 23 BIOS programs
 *   - Improved I/O and timer support
 *   - Fixed major error in 7Cxx/7Dxx series bit opcodes where the wrong
 *     instructions were being picked.
 *
 * TS 20060412 Added exts.l, sub.l, divxs.w (buggy), jsr @reg, rotxl.l reg, mov.l @(adr, reg), reg
 *
 * Note: The H8/3000 series is normally back-compatible to the 8-bit H8/300,
 * but the 3002 does not include "emulation mode" - it always runs in full
 * 16/32-bit ("advanced") mode.  So this core is not suitable for general
 * H8/300 emulation.
 */

/**
 * Differences from MAME:
 *
 * - This is the old H8/3002 core, not the current MAME H8 core. It also
 *   provides a reduced H8/3007 used by the Amuzy games: the 16-bit timer
 *   with compare match, the I/O ports, the interrupt controller and SCI
 *   transmitters that complete at once. The other H8/3007 peripherals
 *   only hold their register values.
 * - The H8/300H instructions missing in the original decoders are
 *   executed by a second decoder (h8_ext_opcode), which is tried only
 *   when the original one rejects an opcode, so the games already
 *   running on this core keep the same execution.
 */

#include "debugger.h"
#include "h83002.h"
#include "h8priv.h"

#define H8_SP (7)

#define h8_mem_read8(x) program_read_byte_16be(x)
#define h8_mem_read16(x) program_read_word_16be(x)
#define h8_mem_write8(x, y) program_write_byte_16be(x, y)
#define h8_mem_write16(x, y) program_write_word_16be(x, y)

/*
 * timing macros
 * note: we assume a system 12 - type setup where external access is 3+1 states
 * timing will be off somewhat for other configurations.
 */
#define H8_IFETCH_TIMING(x) h8_cyccnt -= (x) * 4;
#define H8_BRANCH_TIMING(x) h8_cyccnt -= (x) * 4;
#define H8_STACK_TIMING(x) h8_cyccnt -= (x) * 4;
#define H8_BYTE_TIMING(x, adr) if (address24 >= 0xffff10) h8_cyccnt -= (x) *3; else h8_cyccnt -= (x) *4;
#define H8_WORD_TIMING(x, adr) if (address24 >= 0xffff10) h8_cyccnt -= (x) *3; else h8_cyccnt -= (x) *4;
#define H8_IOP_TIMING(x) h8_cyccnt -= (x);

extern UINT8 h8_register_read8(UINT32 address);
extern void h8_register_write8(UINT32 address, UINT8 val);

INLINE UINT32 h8_mem_read32(offs_t address)
{
	UINT32 result = program_read_word_16be(address) << 16;
	return result | program_read_word_16be(address + 2);
}

INLINE void h8_mem_write32(offs_t address, UINT32 data)
{
	program_write_word_16be(address, data >> 16);
	program_write_word_16be(address + 2, data);
}

h83002_state h8;

static INT32 h8_cyccnt;

static UINT32 udata32, address24;
static INT32 sdata32;
static UINT16 udata16, ext16;
static INT16 sdata16;
static UINT8 udata8;
static INT8 sdata8;
static UINT8 srcreg, dstreg;

/* internal functions */

static void h8_check_irqs(void);
static int h8_ext_opcode(UINT16 opcode);

static void h8_group0(UINT16 opcode);
static void h8_group1(UINT16 opcode);
static void h8_group5(UINT16 opcode);
static void h8_group6(UINT16 opcode);
static void h8_group7(UINT16 opcode);

static int h8_branch(UINT8 condition);

static UINT8 h8_mov8(UINT8 src);
static UINT16 h8_mov16(UINT16 src);
static UINT32 h8_mov32(UINT32 src);

static UINT8 h8_add8(UINT8 src, UINT8 dst);
static UINT16 h8_add16(UINT16 src, UINT16 dst);
static UINT32 h8_add32(UINT32 src, UINT32 dst);

static UINT8 h8_sub8(UINT8 src, UINT8 dst);
static UINT16 h8_sub16(UINT16 src, UINT16 dst);
static UINT32 h8_sub32(UINT32 src, UINT32 dst);

static UINT8 h8_addx8(UINT8 src, UINT8 dst);

static void h8_cmp8(UINT8 src, UINT8 dst);
static void h8_cmp16(UINT16 src, UINT16 dst);
static void h8_cmp32(UINT32 src, UINT32 dst);
static UINT8 h8_subx8(UINT8 src, UINT8 dst);

static UINT8 h8_or8(UINT8 src, UINT8 dst);
static UINT16 h8_or16(UINT16 src, UINT16 dst);

static UINT8 h8_xor8(UINT8 src, UINT8 dst);
static UINT16 h8_xor16(UINT16 src, UINT16 dst);
static UINT32 h8_xor32(UINT32 src, UINT32 dst);

static UINT8 h8_and8(UINT8 src, UINT8 dst);
static UINT16 h8_and16(UINT16 src, UINT16 dst);
static UINT32 h8_and32(UINT32 src, UINT32 dst);

static INT8 h8_neg8(INT8 src);
static INT16 h8_neg16(INT16 src);

static UINT32 h8_divxu16(UINT32 dst, UINT16 src);

static UINT8 h8_not8(UINT8 src);
static UINT16 h8_not16(UINT16 src);

static UINT8 h8_rotl8(UINT8 src);
static UINT16 h8_rotl16(UINT16 src);

static UINT8 h8_rotxl8(UINT8 src);
static UINT16 h8_rotxl16(UINT16 src);
static UINT32 h8_rotxl32(UINT32 src);

static UINT8 h8_rotxr8(UINT8 src);
static UINT16 h8_rotxr16(UINT16 src);

static UINT8 h8_shll8(UINT8 src);
static UINT16 h8_shll16(UINT16 src);
static UINT8 h8_shlr8(UINT8 src);
static UINT16 h8_shlr16(UINT16 src);
static UINT32 h8_shlr32(UINT32 src);

static INT8 h8_shal8(INT8 src);
static INT16 h8_shal16(INT16 src);

static INT8 h8_shar8(INT8 src);
static INT16 h8_shar16(INT16 src);
static INT32 h8_shar32(INT32 src);

static UINT8 h8_dec8(UINT8 src);
static UINT16 h8_dec16(UINT16 src);
static UINT32 h8_dec32(UINT32 src);

static UINT8 h8_inc8(UINT8 src);
static UINT16 h8_inc16(UINT16 src);
static UINT32 h8_inc32(UINT32 src);

static UINT8 h8_bnot8(UINT8 src, UINT8 dst);
static UINT8 h8_bst8(UINT8 src, UINT8 dst);
static UINT8 h8_bist8(UINT8 src, UINT8 dst);
static UINT8 h8_bset8(UINT8 src, UINT8 dst);
static UINT8 h8_bclr8(UINT8 src, UINT8 dst);
static void h8_btst8(UINT8 src, UINT8 dst);
static void h8_bld8(UINT8 src, UINT8 dst); /* loads to carry */
static void h8_bor8(UINT8 src, UINT8 dst); /* result in carry */
static void h8_bxor8(UINT8 src, UINT8 dst);

static INT32 h8_mulxs16(INT16 src, INT16 dst);
static UINT32 h8_divxs16(INT16 src, INT32 dst);

/* implementation */

extern UINT8 h8disasm(UINT32 address, char* output);

static offs_t h8_disasm(char* buffer, offs_t pc)
{
#ifdef MAME_DEBUG
	return h8disasm((offs_t)pc, buffer);
#else
	return 0;
#endif
}

void h8_3002_InterruptRequest(UINT8 source)
{
	if (source > 31) {
		h8.h8_IRQrequestH |= (1 << (source - 32));
	} else {
		h8.h8_IRQrequestL |= (1 << source);
	}
}

static UINT8 h8_get_ccr(void)
{
	h8.ccr = 0;
	if (h8.h8nflag) h8.ccr |= NFLAG;
	if (h8.h8zflag) h8.ccr |= ZFLAG;
	if (h8.h8vflag) h8.ccr |= VFLAG;
	if (h8.h8cflag) h8.ccr |= CFLAG;
	if (h8.h8uflag) h8.ccr |= UFLAG;
	if (h8.h8hflag) h8.ccr |= HFLAG;
	if (h8.h8uiflag) h8.ccr |= UIFLAG;
	if (h8.h8iflag) h8.ccr |= IFLAG;
	return h8.ccr;
}

static char* h8_get_ccr_str(void)
{
	static char res[8];

	memset(res, 0, 8);
	if (h8.h8iflag) strcat(res, "I"); else strcat(res, "i");
	if (h8.h8uiflag) strcat(res, "U"); else strcat(res, "u");
	if (h8.h8hflag) strcat(res, "H"); else strcat(res, "h");
	if (h8.h8uflag) strcat(res, "U"); else strcat(res, "u");
	if (h8.h8nflag) strcat(res, "N"); else strcat(res, "n");
	if (h8.h8zflag) strcat(res, "Z"); else strcat(res, "z");
	if (h8.h8vflag) strcat(res, "V"); else strcat(res, "v");
	if (h8.h8cflag) strcat(res, "C"); else strcat(res, "c");

	return res;
}

/* set the flags without checking the interrupts */
static void h8_restore_ccr(UINT8 data)
{
	h8.ccr = data;

	h8.h8nflag = 0;
	h8.h8zflag = 0;
	h8.h8vflag = 0;
	h8.h8cflag = 0;
	h8.h8hflag = 0;
	h8.h8iflag = 0;
	h8.h8uflag = 0;
	h8.h8uiflag = 0;

	if (h8.ccr & NFLAG) h8.h8nflag = 1;
	if (h8.ccr & ZFLAG) h8.h8zflag = 1;
	if (h8.ccr & VFLAG) h8.h8vflag = 1;
	if (h8.ccr & CFLAG) h8.h8cflag = 1;
	if (h8.ccr & HFLAG) h8.h8hflag = 1;
	if (h8.ccr & UFLAG) h8.h8uflag = 1;
	if (h8.ccr & UIFLAG) h8.h8uiflag = 1;
	if (h8.ccr & IFLAG) h8.h8iflag = 1;
}

static void h8_set_ccr(UINT8 data)
{
	h8_restore_ccr(data);
	h8_check_irqs();
}

static INT16 h8_getreg16(UINT8 reg)
{
	if (reg > 7) {
		return h8.regs[reg - 8] >> 16;
	} else {
		return h8.regs[reg];
	}
}

static void h8_setreg16(UINT8 reg, UINT16 data)
{
	if (reg > 7) {
		h8.regs[reg - 8] &= 0xffff;
		h8.regs[reg - 8] |= data << 16;
	} else {
		h8.regs[reg] &= 0xffff0000;
		h8.regs[reg] |= data;
	}
}

static UINT8 h8_getreg8(UINT8 reg)
{
	if (reg > 7) {
		return h8.regs[reg - 8];
	} else {
		return h8.regs[reg] >> 8;
	}
}

static void h8_setreg8(UINT8 reg, UINT8 data)
{
	if (reg > 7) {
		h8.regs[reg - 8] &= 0xffffff00;
		h8.regs[reg - 8] |= data;
	} else {
		h8.regs[reg] &= 0xffff00ff;
		h8.regs[reg] |= data << 8;
	}
}

static UINT32 h8_getreg32(UINT8 reg)
{
	return h8.regs[reg];
}

static void h8_setreg32(UINT8 reg, UINT32 data)
{
	h8.regs[reg] = data;
}

static int h8_default_irq_callback(int irqline)
{
	return 0;
}

static void h8_onstatesave(void)
{
	/* the flags are kept in separate variables */
	h8_get_ccr();
}

static void h8_onstateload(void)
{
	/*
	 * Don't check the interrupts, because serving a pending one here loses its
	 * cycles, and the emulation doesn't continue as it did after the save.
	 */
	h8_restore_ccr(h8.ccr);
}

static void h8_init(int index, int clock, const void* config, int (*irqcallback)(int))
{
	memset(&h8, 0, sizeof(h8));
	h8.h8iflag = 1;

	h8.irq_cb = irqcallback;

	state_save_register_item("H8/3002", index, h8.h8err);
	state_save_register_item_array("H8/3002", index, h8.regs);
	state_save_register_item("H8/3002", index, h8.pc);
	state_save_register_item("H8/3002", index, h8.ppc);
	state_save_register_item("H8/3002", index, h8.h8_IRQrequestH);
	state_save_register_item("H8/3002", index, h8.h8_IRQrequestL);
	state_save_register_item("H8/3002", index, h8.ccr);
	state_save_register_item("H8/3002", index, address24);

	state_save_register_item_array("H8/3002", index, h8.per_regs);
	state_save_register_item("H8/3002", index, h8.h8TSTR);
	state_save_register_item("H8/3002", index, h8.h8TCNT0);
	state_save_register_item("H8/3002", index, h8.h8TCNT1);
	state_save_register_item("H8/3002", index, h8.h8TCNT2);
	state_save_register_item("H8/3002", index, h8.h8TCNT3);
	state_save_register_item("H8/3002", index, h8.h8TCNT4);

	state_save_register_func_presave(h8_onstatesave);
	state_save_register_func_postload(h8_onstateload);

	h8_itu_init();
}

static void h8_reset(void)
{
	h8.h8err = 0;
	h8.pc = h8_mem_read32(0) & 0xffffff;
	change_pc(h8.pc);

	/* disable timers */
	h8.h8TSTR = 0;

	h8_itu_reset();
}

static void h8_GenException(UINT8 vectornr)
{
	/*
	 * push PC on stack
	 * extended mode stack push!
	 */
	h8_setreg32(H8_SP, h8_getreg32(H8_SP) - 4);
	h8_mem_write32(h8_getreg32(H8_SP), h8.pc);
	/* push ccr */
	h8_setreg32(H8_SP, h8_getreg32(H8_SP) - 2);
	h8_mem_write16(h8_getreg32(H8_SP), h8_get_ccr());

	/* generate address from vector */
	h8_set_ccr(h8_get_ccr() | ((h8.per_regs[0xf2] & 8) ? 0x80 : 0xc0));
	h8.pc = h8_mem_read32(vectornr * 4) & 0xffffff;
	change_pc(h8.pc);

	/* I couldn't find timing info for exceptions, so this is a guess (based on JSR/BSR) */
	H8_IFETCH_TIMING(2);
	H8_STACK_TIMING(2);
}

static int h8_get_priority(UINT8 bit)
{
	int slot, shift;
	if (bit < 12 || bit >= 64)
		return 0;
	if (bit < 14)
		slot = bit - 12;
	else if (bit < 16)
		slot = 2;
	else if (bit < 20)
		slot = 3;
	else
		slot = 4 + (bit - 20) / 4;
	shift = slot ^ 7;
	return (h8.per_regs[0xf8 + shift / 8] >> (shift & 7)) & 1;
}

static void h8_check_irqs(void)
{
	int lv = -1;
	if (h8.h8iflag == 0) {
		lv = 0;
	} else {
		if ((h8.per_regs[0xF2] & 0x08) /*SYSCR*/ == 0) {
			if (h8.h8uiflag == 0)
				lv = 1;
		}
	}

	/* any interrupts wanted and can accept ? */
	if (((h8.h8_IRQrequestH != 0) || (h8.h8_IRQrequestL != 0)) && (lv >= 0)) {
		UINT8 bit, source;
		/* which one ? */
		for (bit = 0, source = 0xff; source == 0xff && bit < 32; bit++) {
			if (h8.h8_IRQrequestL & (1 << bit)) {
				if (h8_get_priority(bit) >= lv) {
					/* mask off */
					h8.h8_IRQrequestL &= ~(1 << bit);
					source = bit;
				}
			}
		}
		/* which one ? */
		for (bit = 0; source == 0xff && bit < 32; bit++) {
			if (h8.h8_IRQrequestH & (1 << bit)) {
				if (h8_get_priority(bit + 32) >= lv) {
					/* mask off */
					h8.h8_IRQrequestH &= ~(1 << bit);
					source = bit + 32;
				}
			}
		}

		/*
		 * call the MAME callback if it's one of the 6
		 * external IRQs
		 */
		if (source >= 12 && source <= 17) {
			(*h8.irq_cb)(source - 12 + H8_IRQ0);
		}

		if (source != 0xff)
			h8_GenException(source);
	}
}

static UINT32 h8_ext_mask(int size)
{
	return size == 4 ? 0xffffffff : (1U << (size * 8)) - 1;
}

static UINT32 h8_ext_sign(int size)
{
	return 1U << (size * 8 - 1);
}

static UINT32 h8_ext_getreg(int size, int reg)
{
	if (size == 1)
		return h8_getreg8(reg) & 0xff;
	if (size == 2)
		return h8_getreg16(reg) & 0xffff;
	return h8_getreg32(reg & 7);
}

static void h8_ext_setreg(int size, int reg, UINT32 value)
{
	if (size == 1)
		h8_setreg8(reg, value);
	else if (size == 2)
		h8_setreg16(reg, value);
	else
		h8_setreg32(reg & 7, value);
}

static void h8_ext_nz(int size, UINT32 value)
{
	value &= h8_ext_mask(size);
	h8.h8nflag = (value & h8_ext_sign(size)) ? 1 : 0;
	h8.h8zflag = value ? 0 : 1;
}

/* size from the bits 5..4 of the opcode: 0 byte, 1 word, 3 long */
static int h8_ext_size(UINT16 opcode)
{
	switch ((opcode >> 4) & 3) {
	case 0 : return 1;
	case 1 : return 2;
	case 3 : return 4;
	}
	return 0;
}

/* one bit shifts and rotates: 10 shll/shal, 11 shlr/shar, 12 rotxl/rotl, 13 rotxr/rotr */
static int h8_ext_shift(UINT16 opcode)
{
	int size = h8_ext_size(opcode);
	int reg = opcode & 0xf;
	int alt = (opcode >> 7) & 1;
	UINT32 mask, sign, v, r;

	if (!size || (opcode & 0x40))
		return 0;

	mask = h8_ext_mask(size);
	sign = h8_ext_sign(size);
	v = h8_ext_getreg(size, reg);

	switch ((opcode >> 8) & 0xf) {
	case 0 : /* shll, shal */
		r = (v << 1) & mask;
		h8.h8cflag = (v & sign) ? 1 : 0;
		h8.h8vflag = alt ? (((v ^ r) & sign) ? 1 : 0) : 0;
		break;
	case 1 : /* shlr, shar */
		r = alt ? ((v >> 1) | (v & sign)) : (v >> 1);
		h8.h8cflag = v & 1;
		h8.h8vflag = 0;
		break;
	case 2 : /* rotxl, rotl */
		r = ((v << 1) & mask) | (alt ? ((v & sign) ? 1 : 0) : h8.h8cflag);
		h8.h8cflag = (v & sign) ? 1 : 0;
		h8.h8vflag = 0;
		break;
	default : /* rotxr, rotr */
		r = (v >> 1) | ((alt ? (v & 1) : h8.h8cflag) ? sign : 0);
		h8.h8cflag = v & 1;
		h8.h8vflag = 0;
		break;
	}

	h8_ext_nz(size, r);
	h8_ext_setreg(size, reg, r);
	H8_IFETCH_TIMING(1);
	return 1;
}

/* 17: not, extu, neg, exts */
static int h8_ext_unary(UINT16 opcode)
{
	int reg = opcode & 0xf;
	int size;
	UINT32 v, r;

	switch ((opcode >> 4) & 0xf) {
	case 0x0 : case 0x1 : case 0x3 : /* not */
		size = h8_ext_size(opcode);
		r = ~h8_ext_getreg(size, reg) & h8_ext_mask(size);
		h8.h8vflag = 0;
		break;
	case 0x5 : /* extu.w */
		size = 2;
		r = h8_ext_getreg(2, reg) & 0xff;
		h8.h8vflag = 0;
		break;
	case 0x7 : /* extu.l */
		size = 4;
		r = h8_ext_getreg(4, reg) & 0xffff;
		h8.h8vflag = 0;
		break;
	case 0x8 : case 0x9 : case 0xb : /* neg */
		size = h8_ext_size(opcode);
		v = h8_ext_getreg(size, reg);
		r = (0 - v) & h8_ext_mask(size);
		h8.h8vflag = (v == h8_ext_sign(size)) ? 1 : 0;
		h8.h8cflag = v ? 1 : 0;
		h8.h8hflag = (v & (size == 1 ? 0x0f : size == 2 ? 0x0fff : 0x0fffffff)) ? 1 : 0;
		break;
	case 0xd : /* exts.w */
		size = 2;
		r = h8_ext_getreg(2, reg) & 0xff;
		if (r & 0x80)
			r |= 0xff00;
		h8.h8vflag = 0;
		break;
	case 0xf : /* exts.l */
		size = 4;
		r = h8_ext_getreg(4, reg) & 0xffff;
		if (r & 0x8000)
			r |= 0xffff0000;
		h8.h8vflag = 0;
		break;
	default :
		return 0;
	}

	h8_ext_nz(size, r);
	h8_ext_setreg(size, reg, r);
	H8_IFETCH_TIMING(1);
	return 1;
}

static UINT32 h8_ext_add(int size, UINT32 src, UINT32 dst, UINT32 carry)
{
	UINT32 mask = h8_ext_mask(size);
	UINT32 sign = h8_ext_sign(size);
	UINT32 hmask = (sign >> 3) - 1;
	UINT64 full = (UINT64)(src & mask) + (dst & mask) + carry;
	UINT32 r = (UINT32)full & mask;

	h8.h8cflag = (full >> (size * 8)) & 1;
	h8.h8vflag = ((~(src ^ dst) & (dst ^ r)) & sign) ? 1 : 0;
	h8.h8hflag = (((src & hmask) + (dst & hmask) + carry) > hmask) ? 1 : 0;
	h8_ext_nz(size, r);

	return r;
}

static UINT32 h8_ext_sub(int size, UINT32 src, UINT32 dst, UINT32 borrow)
{
	UINT32 mask = h8_ext_mask(size);
	UINT32 sign = h8_ext_sign(size);
	UINT32 hmask = (sign >> 3) - 1;
	UINT32 r;

	src &= mask;
	dst &= mask;
	r = (dst - src - borrow) & mask;

	h8.h8cflag = ((UINT64)src + borrow > dst) ? 1 : 0;
	h8.h8vflag = (((src ^ dst) & (dst ^ r)) & sign) ? 1 : 0;
	h8.h8hflag = ((src & hmask) + borrow > (dst & hmask)) ? 1 : 0;
	h8_ext_nz(size, r);

	return r;
}

static UINT32 h8_ext_logic(int size, int op, UINT32 src, UINT32 dst)
{
	UINT32 r;

	switch (op) {
	case 0 : r = src | dst; break;
	case 1 : r = src ^ dst; break;
	default : r = src & dst; break;
	}

	r &= h8_ext_mask(size);
	h8.h8vflag = 0;
	h8_ext_nz(size, r);

	return r;
}

static UINT32 h8_ext_read(int size, UINT32 address)
{
	address &= 0xffffff;
	if (size == 1)
		return h8_mem_read8(address);
	if (size == 2)
		return h8_mem_read16(address & ~1);
	return h8_mem_read32(address & ~1);
}

static void h8_ext_write(int size, UINT32 address, UINT32 value)
{
	address &= 0xffffff;
	if (size == 1)
		h8_mem_write8(address, value);
	else if (size == 2)
		h8_mem_write16(address & ~1, value);
	else
		h8_mem_write32(address & ~1, value);
}

static UINT16 h8_ext_fetch16(void)
{
	UINT16 v = h8_mem_read16(h8.pc);
	h8.pc += 2;
	return v;
}

static UINT32 h8_ext_fetch32(void)
{
	UINT32 v = h8_mem_read32(h8.pc);
	h8.pc += 4;
	return v;
}

/* mov to or from memory: ea is the effective address mode of the 6x opcodes */
static int h8_ext_mov_mem(int size, UINT16 op)
{
	int store = (op >> 7) & 1;
	int areg = (op >> 4) & 7;
	int dreg = op & 0xf;
	UINT32 step = size;
	UINT32 address;
	UINT32 v;

	switch ((op >> 8) & 0xf) {
	case 0x8 : case 0x9 : /* @ERs */
		address = h8_getreg32(areg);
		break;
	case 0xa : case 0xb : /* @aa:16, @aa:24 */
		switch ((op >> 4) & 0xf) {
		case 0x0 : case 0x8 :
			address = (INT16)h8_ext_fetch16();
			break;
		case 0x2 : case 0xa :
			address = h8_ext_fetch32();
			break;
		default :
			return 0;
		}
		break;
	case 0xc : case 0xd : /* @ERs+, @-ERd */
		if (store) {
			address = h8_getreg32(areg) - step;
			h8_setreg32(areg, address);
		} else {
			address = h8_getreg32(areg);
			h8_setreg32(areg, address + step);
		}
		break;
	case 0xe : case 0xf : /* @(d:16,ERs) */
		address = h8_getreg32(areg) + (INT16)h8_ext_fetch16();
		break;
	default :
		return 0;
	}

	if (size == 4)
		dreg &= 7;

	if (store) {
		v = h8_ext_getreg(size, dreg);
		h8_ext_write(size, address, v);
	} else {
		v = h8_ext_read(size, address);
		h8_ext_setreg(size, dreg, v);
	}

	h8.h8vflag = 0;
	h8_ext_nz(size, v);
	H8_IFETCH_TIMING(2);
	return 1;
}

/* @(d:24,ERs) moves, the 78 prefix */
static int h8_ext_mov_d24(int size)
{
	UINT16 op1 = h8_ext_fetch16();
	UINT16 op2 = h8_ext_fetch16();
	UINT32 disp = h8_ext_fetch32();
	UINT32 address = h8_getreg32((op1 >> 4) & 7) + disp;
	int dreg = op2 & 0xf;
	UINT32 v;

	if (size == 4)
		dreg &= 7;

	if (op2 & 0x80) {
		v = h8_ext_getreg(size, dreg);
		h8_ext_write(size, address, v);
	} else {
		v = h8_ext_read(size, address);
		h8_ext_setreg(size, dreg, v);
	}

	h8.h8vflag = 0;
	h8_ext_nz(size, v);
	H8_IFETCH_TIMING(4);
	return 1;
}

/* bit manipulation, op is the 6x/7x opcode applied to the byte value, returns 0 if unknown */
static int h8_ext_bitop(UINT16 op, UINT8* value, int* modified)
{
	int bit;
	int b;

	*modified = 0;

	if ((op >> 12) == 6) {
		/* register bit number */
		bit = h8_getreg8((op >> 4) & 0xf) & 7;
	} else {
		bit = (op >> 4) & 7;
	}

	b = (*value >> bit) & 1;

	switch ((op >> 8) & 0xff) {
	case 0x60 : case 0x70 : /* bset */
		*value |= 1 << bit;
		*modified = 1;
		break;
	case 0x61 : case 0x71 : /* bnot */
		*value ^= 1 << bit;
		*modified = 1;
		break;
	case 0x62 : case 0x72 : /* bclr */
		*value &= ~(1 << bit);
		*modified = 1;
		break;
	case 0x63 : case 0x73 : /* btst */
		h8.h8zflag = !b;
		break;
	case 0x67 : /* bst, bist */
		if ((op & 0x80) ? !h8.h8cflag : h8.h8cflag)
			*value |= 1 << bit;
		else
			*value &= ~(1 << bit);
		*modified = 1;
		break;
	case 0x74 : /* bor, bior */
		h8.h8cflag |= (op & 0x80) ? !b : b;
		break;
	case 0x75 : /* bxor, bixor */
		h8.h8cflag ^= (op & 0x80) ? !b : b;
		break;
	case 0x76 : /* band, biand */
		h8.h8cflag &= (op & 0x80) ? !b : b;
		break;
	case 0x77 : /* bld, bild */
		h8.h8cflag = (op & 0x80) ? !b : b;
		break;
	default :
		return 0;
	}

	return 1;
}

/* bit manipulation on memory: 7c/7d @ERd, 7e/7f @aa:8 */
static int h8_ext_bitmem(UINT16 opcode)
{
	UINT16 op = h8_ext_fetch16();
	UINT32 address;
	UINT8 v;
	int modified;

	if (opcode & 0x0200)
		address = 0xffff00 | (opcode & 0xff);
	else
		address = h8_getreg32((opcode >> 4) & 7);

	v = h8_mem_read8(address);
	if (!h8_ext_bitop(op, &v, &modified))
		return 0;
	if (modified)
		h8_mem_write8(address, v);

	H8_IFETCH_TIMING(3);
	return 1;
}

/* the 01 prefixed instructions */
static int h8_ext_prefix01(UINT16 opcode)
{
	UINT16 op;
	UINT32 address, v;
	INT32 a, b, q, r;

	switch (opcode) {
	case 0x0100 : /* mov.l */
		op = h8_ext_fetch16();
		if ((op >> 8) == 0x78) {
			h8.pc -= 2;
			return h8_ext_mov_d24(4);
		}
		return h8_ext_mov_mem(4, op);
	case 0x0140 : /* ldc.w, stc.w */
		op = h8_ext_fetch16();
		if ((op >> 8) == 0x78) {
			UINT16 op2 = h8_ext_fetch16();
			address = h8_getreg32((op >> 4) & 7) + h8_ext_fetch32();
			if (op2 & 0x80)
				h8_mem_write16(address & 0xfffffe, h8_get_ccr() << 8);
			else
				h8_set_ccr(h8_mem_read16(address & 0xfffffe) >> 8);
			return 1;
		}
		switch ((op >> 8) & 0xf) {
		case 0x9 : address = h8_getreg32((op >> 4) & 7); break;
		case 0xb : address = ((op >> 4) & 2) ? h8_ext_fetch32() : (UINT32)(INT16)h8_ext_fetch16(); break;
		case 0xd :
			if (op & 0x80) {
				address = h8_getreg32((op >> 4) & 7) - 2;
				h8_setreg32((op >> 4) & 7, address);
			} else {
				address = h8_getreg32((op >> 4) & 7);
				h8_setreg32((op >> 4) & 7, address + 2);
			}
			break;
		case 0xf : address = h8_getreg32((op >> 4) & 7) + (INT16)h8_ext_fetch16(); break;
		default : return 0;
		}
		if (op & 0x80)
			h8_mem_write16(address & 0xfffffe, h8_get_ccr() << 8);
		else
			h8_set_ccr(h8_mem_read16(address & 0xfffffe) >> 8);
		H8_IFETCH_TIMING(3);
		return 1;
	case 0x01c0 : /* mulxs */
		op = h8_ext_fetch16();
		if ((op >> 8) == 0x50) {
			r = (INT8)h8_getreg8((op >> 4) & 0xf) * (INT8)h8_getreg8(op & 0xf);
			h8_setreg16(op & 0xf, r);
			h8_ext_nz(2, r);
		} else if ((op >> 8) == 0x52) {
			r = (INT16)h8_getreg16((op >> 4) & 0xf) * (INT16)h8_getreg16(op & 7);
			h8_setreg32(op & 7, r);
			h8_ext_nz(4, r);
		} else {
			return 0;
		}
		H8_IFETCH_TIMING(12);
		return 1;
	case 0x01d0 : /* divxs */
		op = h8_ext_fetch16();
		if ((op >> 8) == 0x51) {
			b = (INT8)h8_getreg8((op >> 4) & 0xf);
			a = (INT16)h8_getreg16(op & 0xf);
			if (b) {
				q = a / b;
				r = a % b;
				h8_setreg16(op & 0xf, ((r & 0xff) << 8) | (q & 0xff));
			}
			h8.h8nflag = ((b < 0) != (a < 0) && b) ? 1 : 0;
		} else if ((op >> 8) == 0x53) {
			b = (INT16)h8_getreg16((op >> 4) & 0xf);
			a = h8_getreg32(op & 7);
			if (b && !(a == (INT32)0x80000000 && b == -1)) {
				q = a / b;
				r = a % b;
				h8_setreg32(op & 7, ((r & 0xffff) << 16) | (q & 0xffff));
			}
			h8.h8nflag = ((b < 0) != (a < 0) && b) ? 1 : 0;
		} else {
			return 0;
		}
		h8.h8zflag = b ? 0 : 1;
		H8_IFETCH_TIMING(20);
		return 1;
	case 0x01f0 : /* or.l, xor.l, and.l */
		op = h8_ext_fetch16();
		if ((op >> 8) < 0x64 || (op >> 8) > 0x66 || (op & 0x88))
			return 0;
		v = h8_ext_logic(4, (op >> 8) - 0x64, h8_getreg32((op >> 4) & 7), h8_getreg32(op & 7));
		h8_setreg32(op & 7, v);
		H8_IFETCH_TIMING(2);
		return 1;
	}

	return 0;
}

static void h8_ext_push32(UINT32 v)
{
	h8_setreg32(H8_SP, h8_getreg32(H8_SP) - 4);
	h8_mem_write32(h8_getreg32(H8_SP), v);
}

/* H8/300H instructions not decoded by the main groups, returns 0 if the opcode is unknown */
static int h8_ext_opcode(UINT16 opcode)
{
	int rs = (opcode >> 4) & 0xf;
	int rd = opcode & 0xf;
	UINT32 v, address;
	UINT16 op;
	INT16 disp;
	int modified;

	switch (opcode >> 8) {
	case 0x01 :
		return h8_ext_prefix01(opcode);
	case 0x08 : /* add.b */
		h8_setreg8(rd, h8_ext_add(1, h8_getreg8(rs), h8_getreg8(rd), 0));
		break;
	case 0x09 : /* add.w */
		h8_setreg16(rd, h8_ext_add(2, h8_getreg16(rs), h8_getreg16(rd), 0));
		break;
	case 0x0a :
		if (rs == 0) { /* inc.b */
			v = (h8_getreg8(rd) + 1) & 0xff;
			h8.h8vflag = v == 0x80;
			h8_ext_nz(1, v);
			h8_setreg8(rd, v);
		} else if (rs & 8) { /* add.l */
			if (rd & 8)
				return 0;
			h8_setreg32(rd, h8_ext_add(4, h8_getreg32(rs & 7), h8_getreg32(rd), 0));
		} else {
			return 0;
		}
		break;
	case 0x0b : /* adds, inc */
		switch (rs) {
		case 0x0 : h8_setreg32(rd & 7, h8_getreg32(rd & 7) + 1); break;
		case 0x8 : h8_setreg32(rd & 7, h8_getreg32(rd & 7) + 2); break;
		case 0x9 : h8_setreg32(rd & 7, h8_getreg32(rd & 7) + 4); break;
		case 0x5 : case 0xd : /* inc.w */
			v = (h8_getreg16(rd) + (rs == 5 ? 1 : 2)) & 0xffff;
			h8.h8vflag = (v ^ 0x8000) < (rs == 5 ? 1u : 2u);
			h8_ext_nz(2, v);
			h8_setreg16(rd, v);
			break;
		case 0x7 : case 0xf : /* inc.l */
			v = h8_getreg32(rd & 7) + (rs == 7 ? 1 : 2);
			h8.h8vflag = (v ^ 0x80000000) < (rs == 7 ? 1u : 2u);
			h8_ext_nz(4, v);
			h8_setreg32(rd & 7, v);
			break;
		default :
			return 0;
		}
		break;
	case 0x0c : /* mov.b */
		v = h8_getreg8(rs);
		h8.h8vflag = 0;
		h8_ext_nz(1, v);
		h8_setreg8(rd, v);
		break;
	case 0x0d : /* mov.w */
		v = h8_getreg16(rs) & 0xffff;
		h8.h8vflag = 0;
		h8_ext_nz(2, v);
		h8_setreg16(rd, v);
		break;
	case 0x0e : /* addx */
		v = h8.h8zflag;
		h8_setreg8(rd, h8_ext_add(1, h8_getreg8(rs), h8_getreg8(rd), h8.h8cflag));
		h8.h8zflag &= v;
		break;
	case 0x0f :
		if (!(rs & 8) || (rd & 8))
			return 0;
		/* mov.l */
		v = h8_getreg32(rs & 7);
		h8.h8vflag = 0;
		h8_ext_nz(4, v);
		h8_setreg32(rd, v);
		break;
	case 0x10 : case 0x11 : case 0x12 : case 0x13 :
		return h8_ext_shift(opcode);
	case 0x14 : case 0x15 : case 0x16 : /* or.b, xor.b, and.b */
		h8_setreg8(rd, h8_ext_logic(1, (opcode >> 8) - 0x14, h8_getreg8(rs), h8_getreg8(rd)));
		break;
	case 0x17 :
		return h8_ext_unary(opcode);
	case 0x18 : /* sub.b */
		h8_setreg8(rd, h8_ext_sub(1, h8_getreg8(rs), h8_getreg8(rd), 0));
		break;
	case 0x19 : /* sub.w */
		h8_setreg16(rd, h8_ext_sub(2, h8_getreg16(rs), h8_getreg16(rd), 0));
		break;
	case 0x1a :
		if (rs == 0) { /* dec.b */
			v = (h8_getreg8(rd) - 1) & 0xff;
			h8.h8vflag = v == 0x7f;
			h8_ext_nz(1, v);
			h8_setreg8(rd, v);
		} else if (rs & 8) { /* sub.l */
			if (rd & 8)
				return 0;
			h8_setreg32(rd, h8_ext_sub(4, h8_getreg32(rs & 7), h8_getreg32(rd), 0));
		} else {
			return 0;
		}
		break;
	case 0x1b : /* subs, dec */
		switch (rs) {
		case 0x0 : h8_setreg32(rd & 7, h8_getreg32(rd & 7) - 1); break;
		case 0x8 : h8_setreg32(rd & 7, h8_getreg32(rd & 7) - 2); break;
		case 0x9 : h8_setreg32(rd & 7, h8_getreg32(rd & 7) - 4); break;
		case 0x5 : case 0xd : /* dec.w */
			v = (h8_getreg16(rd) - (rs == 5 ? 1 : 2)) & 0xffff;
			h8.h8vflag = ((v ^ 0x7fff) & 0xffff) < (rs == 5 ? 1u : 2u);
			h8_ext_nz(2, v);
			h8_setreg16(rd, v);
			break;
		case 0x7 : case 0xf : /* dec.l */
			v = h8_getreg32(rd & 7) - (rs == 7 ? 1 : 2);
			h8.h8vflag = (v ^ 0x7fffffff) < (rs == 7 ? 1u : 2u);
			h8_ext_nz(4, v);
			h8_setreg32(rd & 7, v);
			break;
		default :
			return 0;
		}
		break;
	case 0x1c : /* cmp.b */
		h8_ext_sub(1, h8_getreg8(rs), h8_getreg8(rd), 0);
		break;
	case 0x1d : /* cmp.w */
		h8_ext_sub(2, h8_getreg16(rs), h8_getreg16(rd), 0);
		break;
	case 0x1e : /* subx */
		v = h8.h8zflag;
		h8_setreg8(rd, h8_ext_sub(1, h8_getreg8(rs), h8_getreg8(rd), h8.h8cflag));
		h8.h8zflag &= v;
		break;
	case 0x1f :
		if (!(rs & 8) || (rd & 8))
			return 0;
		/* cmp.l */
		h8_ext_sub(4, h8_getreg32(rs & 7), h8_getreg32(rd), 0);
		break;
	case 0x50 : /* mulxu.b */
		h8_setreg16(rd, (h8_getreg8(rs) & 0xff) * (h8_getreg16(rd) & 0xff));
		H8_IFETCH_TIMING(12);
		break;
	case 0x51 : /* divxu.b */
	{
		UINT32 b = h8_getreg8(rs) & 0xff;
		UINT32 a = h8_getreg16(rd) & 0xffff;
		if (b)
			h8_setreg16(rd, ((a % b) << 8) | ((a / b) & 0xff));
		h8.h8nflag = (b & 0x80) ? 1 : 0;
		h8.h8zflag = b ? 0 : 1;
	}
		H8_IFETCH_TIMING(12);
		break;
	case 0x52 : /* mulxu.w */
		if (rd & 8)
			return 0;
		h8_setreg32(rd, (h8_getreg16(rs) & 0xffff) * (h8_getreg32(rd) & 0xffff));
		H8_IFETCH_TIMING(20);
		break;
	case 0x53 : /* divxu.w */
		if (rd & 8)
			return 0;
		{
			UINT32 b = h8_getreg16(rs) & 0xffff;
			UINT32 a = h8_getreg32(rd);
			if (b)
				h8_setreg32(rd, ((a % b) << 16) | ((a / b) & 0xffff));
			h8.h8nflag = (b & 0x8000) ? 1 : 0;
			h8.h8zflag = b ? 0 : 1;
		}
		H8_IFETCH_TIMING(20);
		break;
	case 0x55 : /* bsr d:8 */
		h8_ext_push32(h8.pc);
		h8.pc = (h8.pc + (INT8)(opcode & 0xff)) & 0xffffff;
		change_pc(h8.pc);
		break;
	case 0x57 : /* trapa */
		if (opcode & 0xcf)
			return 0;
		h8_GenException(8 + ((opcode >> 4) & 3));
		break;
	case 0x58 : /* bcc d:16 */
		if (opcode & 0xf)
			return 0;
		disp = h8_ext_fetch16();
		if (h8_branch(rs)) {
			h8.pc = (h8.pc + disp) & 0xffffff;
			change_pc(h8.pc);
		}
		break;
	case 0x59 : case 0x5d : /* jmp @ERn, jsr @ERn */
		if (opcode & 0x8f)
			return 0;
		if (opcode & 0x0400)
			h8_ext_push32(h8.pc);
		h8.pc = h8_getreg32(rs & 7) & 0xffffff;
		change_pc(h8.pc);
		break;
	case 0x5a : case 0x5e : /* jmp @aa:24, jsr @aa:24 */
		address = ((opcode & 0xff) << 16) | h8_ext_fetch16();
		if (opcode & 0x0400)
			h8_ext_push32(h8.pc);
		h8.pc = address;
		change_pc(h8.pc);
		break;
	case 0x5b : case 0x5f : /* jmp @@aa:8, jsr @@aa:8 */
		address = h8_mem_read32(opcode & 0xff) & 0xffffff;
		if (opcode & 0x0400)
			h8_ext_push32(h8.pc);
		h8.pc = address;
		change_pc(h8.pc);
		break;
	case 0x5c : /* bsr d:16 */
		if (opcode & 0xff)
			return 0;
		disp = h8_ext_fetch16();
		h8_ext_push32(h8.pc);
		h8.pc = (h8.pc + disp) & 0xffffff;
		change_pc(h8.pc);
		break;
	case 0x60 : case 0x61 : case 0x62 : case 0x63 : case 0x67 :
	case 0x70 : case 0x71 : case 0x72 : case 0x73 : case 0x74 : case 0x75 : case 0x76 : case 0x77 :
	{
		UINT8 b = h8_getreg8(rd);
		if (!h8_ext_bitop(opcode & 0xfff0, &b, &modified))
			return 0;
		if (modified)
			h8_setreg8(rd, b);
	}
	break;
	case 0x64 : case 0x65 : case 0x66 : /* or.w, xor.w, and.w */
		h8_setreg16(rd, h8_ext_logic(2, (opcode >> 8) - 0x64, h8_getreg16(rs), h8_getreg16(rd)));
		break;
	case 0x68 : case 0x6a : case 0x6c : case 0x6e :
		return h8_ext_mov_mem(1, opcode);
	case 0x69 : case 0x6b : case 0x6d : case 0x6f :
		return h8_ext_mov_mem(2, opcode);
	case 0x78 :
		h8.pc -= 2;
		op = h8_mem_read16(h8.pc + 2);
		if ((op >> 8) == 0x6a)
			return h8_ext_mov_d24(1);
		if ((op >> 8) == 0x6b)
			return h8_ext_mov_d24(2);
		h8.pc += 2;
		return 0;
	case 0x79 : /* imm16 */
		op = h8_ext_fetch16();
		switch (rs) {
		case 0x0 : v = op; h8.h8vflag = 0; h8_ext_nz(2, v); h8_setreg16(rd, v); break;
		case 0x1 : h8_setreg16(rd, h8_ext_add(2, op, h8_getreg16(rd), 0)); break;
		case 0x2 : h8_ext_sub(2, op, h8_getreg16(rd), 0); break;
		case 0x3 : h8_setreg16(rd, h8_ext_sub(2, op, h8_getreg16(rd), 0)); break;
		case 0x4 : case 0x5 : case 0x6 : h8_setreg16(rd, h8_ext_logic(2, rs - 4, op, h8_getreg16(rd))); break;
		default : return 0;
		}
		H8_IFETCH_TIMING(1);
		break;
	case 0x7a : /* imm32 */
		if (rd & 8)
			return 0;
		v = h8_ext_fetch32();
		switch (rs) {
		case 0x0 : h8.h8vflag = 0; h8_ext_nz(4, v); h8_setreg32(rd, v); break;
		case 0x1 : h8_setreg32(rd, h8_ext_add(4, v, h8_getreg32(rd), 0)); break;
		case 0x2 : h8_ext_sub(4, v, h8_getreg32(rd), 0); break;
		case 0x3 : h8_setreg32(rd, h8_ext_sub(4, v, h8_getreg32(rd), 0)); break;
		case 0x4 : case 0x5 : case 0x6 : h8_setreg32(rd, h8_ext_logic(4, rs - 4, v, h8_getreg32(rd))); break;
		default : return 0;
		}
		H8_IFETCH_TIMING(2);
		break;
	case 0x7b : /* eepmov */
		op = h8_ext_fetch16();
		if (op != 0x598f || (opcode != 0x7b5c && opcode != 0x7bd4))
			return 0;
		for (;;) {
			UINT32 count = (opcode == 0x7b5c) ? (h8_getreg8(12) & 0xff) : (h8_getreg16(4) & 0xffff);
			if (!count)
				break;
			h8_mem_write8(h8_getreg32(6) & 0xffffff, h8_mem_read8(h8_getreg32(5) & 0xffffff));
			h8_setreg32(5, h8_getreg32(5) + 1);
			h8_setreg32(6, h8_getreg32(6) + 1);
			if (opcode == 0x7b5c)
				h8_setreg8(12, count - 1);
			else
				h8_setreg16(4, count - 1);
			H8_IFETCH_TIMING(1);
		}
		break;
	case 0x7c : case 0x7d : case 0x7e : case 0x7f :
		return h8_ext_bitmem(opcode);
	default :
		if ((opcode >> 12) >= 0x8) {
			/* imm8 forms */
			v = opcode & 0xff;
			rd = (opcode >> 8) & 0xf;
			switch (opcode >> 12) {
			case 0x8 : h8_setreg8(rd, h8_ext_add(1, v, h8_getreg8(rd), 0)); break;
			case 0x9 : modified = h8.h8zflag; h8_setreg8(rd, h8_ext_add(1, v, h8_getreg8(rd), h8.h8cflag)); h8.h8zflag &= modified; break;
			case 0xa : h8_ext_sub(1, v, h8_getreg8(rd), 0); break;
			case 0xb : modified = h8.h8zflag; h8_setreg8(rd, h8_ext_sub(1, v, h8_getreg8(rd), h8.h8cflag)); h8.h8zflag &= modified; break;
			case 0xc : case 0xd : case 0xe : h8_setreg8(rd, h8_ext_logic(1, (opcode >> 12) - 0xc, v, h8_getreg8(rd))); break;
			default : h8.h8vflag = 0; h8_ext_nz(1, v); h8_setreg8(rd, v); break;
			}
			break;
		}
		return 0;
	}

	H8_IFETCH_TIMING(1);
	return 1;
}

static int h8_execute(int cycles)
{
	UINT16 opcode = 0;

	h8_cyccnt = cycles;

	h8_check_irqs();

	while ((h8_cyccnt > 0) && (!h8.h8err)) {
		h8.ppc = h8.pc;

#ifdef MAME_DEBUG
		CALL_MAME_DEBUG;
#endif
		opcode = cpu_readop16(h8.pc);
		h8.pc += 2;

		switch ((opcode >> 12) & 0xf) {
		case 0x0 :
			h8_group0(opcode);
			break;
		case 0x1 :
			h8_group1(opcode);
			break;
		case 0x2 :
			/* mov.b @xx:8, Rd (abs) */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_mem_read8(0xffff00 + (opcode & 0xff));
			h8_mov8(udata8); /* flags calculation, dont care about others */
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x3 : /* pass */
			/* mov.b Rs, @xx:8 (abs) */
			srcreg = (opcode >> 8) & 0xf;
			udata8 = h8_getreg8(srcreg);
			h8_mov8(udata8); /* flags calculation, dont care about others */
			h8_mem_write8(0xffff00 + (opcode & 0xff), udata8);
			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING(1, 0xffff00 + (opcode & 0xff));
			break;
		case 0x4 :
			/* bcc @xx:8 */
			sdata8 = (opcode & 0xff);
			if (h8_branch((opcode >> 8) & 0xf) == 1) h8.pc += sdata8;
			change_pc(h8.pc);
			break;
		case 0x5 :
			h8_group5(opcode);
			break;
		case 0x6 :
			h8_group6(opcode);
			break;
		case 0x7 :
			h8_group7(opcode);
			break;
		case 0x8 :
			/* add.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_add8(opcode & 0xff, h8_getreg8(dstreg));
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1)
			break;
		case 0x9 :
			/* addx.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_addx8(opcode & 0xff, h8_getreg8(dstreg));
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1)
			break;
		case 0xa :
			/* cmp.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			h8_cmp8(opcode & 0xff, h8_getreg8(dstreg));
			H8_IFETCH_TIMING(1);
			break;
		case 0xb :
			/* subx.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_subx8(opcode & 0xff, h8_getreg8(dstreg));
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0xc :
			/* or.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_or8(opcode & 0xff, h8_getreg8(dstreg));
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0xd :
			/* xor.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_xor8(opcode & 0xff, h8_getreg8(dstreg));
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0xe : /* pass */
			/* and.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_and8(opcode & 0xff, h8_getreg8(dstreg));
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1)
			break;
		case 0xf : /* pass */
			/* mov.b #xx:8, Rd */
			dstreg = (opcode >> 8) & 0xf;
			udata8 = h8_mov8(opcode & 0xff);
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1);
			break;
		}

		/* the H8/300H instructions missing in the decoders above are retried here */
		if (h8.h8err) {
			h8.h8err = 0;
			h8.pc = h8.ppc + 2;
			if (!h8_ext_opcode(opcode))
				h8.h8err = 1;
		}
	}

	if (h8.h8err) {
		fatalerror("H8/3002: Unknown opcode (PC=%x)  %x", h8.ppc, opcode);

	}

	return cycles - h8_cyccnt;
}

static void h8_group0(UINT16 opcode)
{
	switch ((opcode >> 8) & 0xf) {
	case 0 :
		/* nop */
		H8_IFETCH_TIMING(1);
		break;
	case 0x1 :
		/* 010x  where x should always be 0! */
		if ((opcode & 0xf) != 0) {
			h8.h8err = 1;
			break;
		}
		switch ((opcode >> 4) & 0xf) {
		/* 0100 mov.l prefix */
		case 0xf : /* and.l Rn, Rn */
			ext16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			if (ext16 & 0x88) {
				h8.h8err = 1;
			} else {
				switch ((ext16 >> 8) & 0xff) {
				case 0x65 :
					dstreg = ext16 & 0x7;
					udata32 = h8_xor32(h8_getreg32((ext16 >> 4) & 0x7), h8_getreg32(dstreg));
					h8_setreg32(dstreg, udata32);
					H8_IFETCH_TIMING(2);
					break;
				case 0x66 :
					dstreg = ext16 & 0x7;
					udata32 = h8_and32(h8_getreg32((ext16 >> 4) & 0x7), h8_getreg32(dstreg));
					h8_setreg32(dstreg, udata32);
					H8_IFETCH_TIMING(2);
					break;
				default :
					h8.h8err = 1;
					break;
				}
			}
			break;

		case 0 :
			ext16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			switch ((ext16 >> 8) & 0xff) {
			case 0x69 :
				if ((ext16 & 0x80) == 0x80) {
					/* mov.l rx, @rx */
					udata32 = h8_mov32(h8_getreg32(ext16 & 7));
					h8_mem_write32(h8_getreg32((ext16 >> 4) & 7), udata32);
					H8_IFETCH_TIMING(2);
					H8_WORD_TIMING(2, h8_getreg32((ext16 >> 4) & 7));
				} else {
					/* mov.l @rx, rx */
					udata32 = h8_mem_read32(h8_getreg32((ext16 >> 4) & 7));
					h8_mov32(udata32);
					h8_setreg32(ext16 & 7, udata32);
					H8_IFETCH_TIMING(2);
					H8_WORD_TIMING(2, h8_getreg32((ext16 >> 4) & 7));
				}
				break;
			case 0x6b :
				/* mov.l rx, @xx / mov.l @xx, rx */
				switch ((ext16 >> 4) & 0xf) {
				case 0x2 :
					/* mov.l @aa:24, erx */
					address24 = h8_mem_read32(h8.pc);
					h8.pc += 4;
					udata32 = h8_mem_read32(address24);
					h8_mov32(udata32); /* flags only */
					h8_setreg32(ext16 & 0x7, udata32);
					H8_IFETCH_TIMING(4);
					H8_WORD_TIMING(2, address24);
					break;
				case 0xa :
					/* mov.l erx, @aa:24 */
					address24 = h8_mem_read32(h8.pc);
					h8.pc += 4;
					udata32 = h8_getreg32(ext16 & 0x7);
					h8_mov32(udata32); /* flags only */
					h8_mem_write32(address24, udata32);
					H8_IFETCH_TIMING(4);
					H8_WORD_TIMING(2, address24);
					break;
				default :
					h8.h8err = 1;
					break;
				}
				break;
			case 0x6d :
				if (ext16 & 0x80) {
					/* mov.l rs, @-erd */
					srcreg = (ext16 >> 4) & 7;
					h8_setreg32(srcreg, h8_getreg32(srcreg) - 4);
					address24 = h8_getreg32(srcreg) & 0xffffff;
					udata32 = h8_getreg32(ext16 & 0x7);
					h8_mem_write32(address24, udata32);
					H8_IFETCH_TIMING(2);
					H8_WORD_TIMING(2, address24);
					H8_IOP_TIMING(2);
				} else {
					/* mov.l @ers+, rd */
					srcreg = (ext16 >> 4) & 7;
					address24 = h8_getreg32(srcreg) & 0xffffff;
					h8_setreg32(srcreg, h8_getreg32(srcreg) + 4);
					udata32 = h8_mem_read32(address24);
					h8_setreg32(ext16 & 0x7, udata32);
					H8_IFETCH_TIMING(2);
					H8_WORD_TIMING(2, address24);
					H8_IOP_TIMING(2);
				}
				h8_mov32(udata32);
				break;
			case 0x6f :
				/* mov.l @(displ16 + Rs), rd */
				sdata16 = h8_mem_read16(h8.pc); /* sign extend displacements ! */
				h8.pc += 2;
				address24 = (h8_getreg32((ext16 >> 4) & 7)) & 0xffffff;
				address24 += sdata16;
				H8_IFETCH_TIMING(3);
				H8_WORD_TIMING(2, address24);
				if (ext16 & 0x80) {
					udata32 = h8_getreg32(ext16 & 0x7);
					h8_mem_write32(address24, udata32);
				} else {
					udata32 = h8_mem_read32(address24);
					h8_setreg32(ext16 & 0x7, udata32);
				}
				h8_mov32(udata32);
				break;
			case 0x78 :
				/*
				 * prefix for
				 * mov.l (@aa:x, rx), Rx
				 */

				/* 00000A10 010078606B2600201AC2 MOV.L   @($00201AC2,ER6),ER6 */
				if ((ext16 & 0xf) == 0) {
					address24 = h8_getreg32((ext16 >> 4) & 0x7);
					ext16 = h8_mem_read16(h8.pc);
					h8.pc += 2;
					if ((ext16 & 0xfff0) == 0x6b20) {
						udata32 = h8_mem_read32(h8.pc);
						h8.pc += 4;
						udata32 += address24;
						udata32 = h8_mem_read32(udata32);

						h8.h8zflag = (udata32 == 0) ? 1 : 0;
						h8.h8nflag = (udata32 & 0x80000000) ? 1 : 0;
						h8.h8vflag = 0;
						h8_setreg32(ext16 & 0x7, udata32);
						H8_IOP_TIMING(14);
						break;
					}
				}

				h8.h8err = 1;

				break;
			default :
				h8.h8err = 1;
				break;
			}
			break;
		case 0xc :
			/* mulxs */
			ext16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			if (((ext16 >> 8) & 0xf) == 0) {
				h8.h8err = 1;
			} else if (((ext16 >> 8) & 0xf) == 2) {
				sdata32 = h8_getreg32(ext16 & 0x7);
				sdata16 = h8_getreg16((ext16 >> 4) & 0xf);
				sdata32 = h8_mulxs16(sdata16, sdata32);
				h8_setreg32(ext16 & 0x7, sdata32);
				H8_IFETCH_TIMING(2);
				H8_IOP_TIMING(20);
			} else {
				logerror("H8/3002: Unk. group 0 mulxs %x\n", opcode);
				h8.h8err = 1;
			}
			break;

		case 0xd :
			/* divxs - probbaly buggy (flags?) */
			ext16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			if (((ext16 >> 8) & 0xf) == 0) {
				h8.h8err = 1;
			} else if (((ext16 >> 8) & 0xf) == 3) {
				sdata32 = h8_getreg32(ext16 & 0x7);
				sdata16 = h8_getreg16((ext16 >> 4) & 0xf);
				sdata32 = h8_divxs16(sdata16, sdata32);
				h8_setreg32(ext16 & 0x7, sdata32);
				H8_IFETCH_TIMING(2);
				H8_IOP_TIMING(20);
			} else {
				h8.h8err = 1;
			}

			break;

		default :
			h8.h8err = 1;
			break;
		}
		break;
	case 0x2 :
		/* stc ccr, rd */
		if (((opcode >> 4) & 0xf) == 0) {
			h8_setreg8(opcode & 0xf, h8_get_ccr());
			H8_IFETCH_TIMING(1);
		} else {
			logerror("H8/3002: Unk. group 0 2 %x\n", opcode);
			h8.h8err = 1;
		}
		break;
	case 0x3 :
		/* ldc rd, ccr */
		if (((opcode >> 4) & 0xf) == 0) {
			udata8 = h8_getreg8(opcode & 0xf);
			h8_set_ccr(udata8);
			H8_IFETCH_TIMING(1);
		} else {
			logerror("H8/3002: Unk. group 0 3 %x\n", opcode);
			h8.h8err = 1;
		}
		break;
	case 0x4 : /* pass */
		/* orc */
		udata8 = h8_or8(opcode & 0xff, h8_get_ccr());
		h8_set_ccr(udata8);
		H8_IFETCH_TIMING(1);
		break;
	case 0x5 :
		/* xorc */
		h8_set_ccr((opcode & 0xff) ^ h8_get_ccr());
		H8_IFETCH_TIMING(1);
		break;
	case 0x6 :
		/* andc */
		udata8 = h8_and8(opcode & 0xff, h8_get_ccr());
		h8_set_ccr(udata8);
		H8_IFETCH_TIMING(1)
		break;
	case 0x7 :
		/* ldc #xx:8, ccr */
		h8_set_ccr(opcode & 0xff);
		H8_IFETCH_TIMING(1);
		break;
	case 0x8 :
		/* add.b rx, ry */
		dstreg = opcode & 0xf;
		udata8 = h8_add8(h8_getreg8((opcode >> 4) & 0xf), h8_getreg8(dstreg));
		h8_setreg8(dstreg, udata8);
		H8_IFETCH_TIMING(1)
		break;
	/* add.w rx, ry */
	case 0x9 :
		dstreg = opcode & 0xf;
		udata16 = h8_add16(h8_getreg16((opcode >> 4) & 0xf), h8_getreg16(dstreg));
		h8_setreg16(dstreg, udata16);
		H8_IFETCH_TIMING(1)
		break;
	/* inc.b rx */
	case 0xA :
		if (opcode & 0x80) {
			if (opcode & 0x8) {
				logerror("H8/3002: Unk. group 0 a %x\n", opcode);
				h8.h8err = 1;
			} else {
				dstreg = opcode & 0x7;
				udata32 = h8_add32(h8_getreg32((opcode >> 4) & 0x7), h8_getreg32(dstreg));
				h8_setreg32(dstreg, udata32);
				H8_IFETCH_TIMING(1)
			}
		} else {
			if (opcode & 0xf0) {
				logerror("H8/3002: Unk. group 0 a2 %x\n", opcode);
				h8.h8err = 1;
			} else {
				dstreg = opcode & 0xf;
				udata8 = h8_inc8(h8_getreg8(dstreg));
				h8_setreg8(dstreg, udata8);
				H8_IFETCH_TIMING(1);
			}
		}
		break;
	case 0xb :
		switch ((opcode >> 4) & 0xf) {
		case 0 :
			if (opcode & 8) {
				h8.h8err = 1;
			} else {
				dstreg = opcode & 7;
				udata32 = h8_getreg32(dstreg) + 1;
				h8_setreg32(dstreg, udata32);
				H8_IFETCH_TIMING(1)
			}
			break;
		case 5 :
			dstreg = opcode & 0xf;
			udata16 = h8_inc16(h8_getreg16(dstreg));
			h8_setreg16(dstreg, udata16);
			H8_IFETCH_TIMING(1);
			break;
		case 7 :
			dstreg = opcode & 0x7;
			udata32 = h8_inc32(h8_getreg32(dstreg));
			h8_setreg32(dstreg, udata32);
			H8_IFETCH_TIMING(1);
			break;
		case 8 :
			if (opcode & 8) {
				h8.h8err = 1;
			} else {
				dstreg = opcode & 7;
				udata32 = h8_getreg32(dstreg) + 2;
				h8_setreg32(dstreg, udata32);
				H8_IFETCH_TIMING(1)
			}
			break;
		case 9 :
			if (opcode & 8) {
				h8.h8err = 1;
			} else {
				dstreg = opcode & 7;
				udata32 = h8_getreg32(dstreg) + 4;
				h8_setreg32(dstreg, udata32);
				H8_IFETCH_TIMING(1)
			}
			break;
		case 0xd :
			dstreg = opcode & 0xf;
			udata16 = h8_inc16(h8_getreg16(dstreg));
			if (h8.h8vflag) {
				udata16 = h8_inc16(udata16); /* slow and easy */
				h8.h8vflag = 1;
			} else
				udata16 = h8_inc16(udata16); /* slow and easy */
			h8_setreg16(dstreg, udata16);
			H8_IFETCH_TIMING(1);
			break;
		case 0xf :
			dstreg = opcode & 0x7;
			udata32 = h8_inc32(h8_getreg32(dstreg));
			if (h8.h8vflag) {
				udata32 = h8_inc32(udata32); /* slow and easy */
				h8.h8vflag = 1;
			} else
				udata32 = h8_inc32(udata32); /* slow and easy */
			h8_setreg32(dstreg, udata32);
			H8_IFETCH_TIMING(1);
			break;
		default :
			logerror("H8/3002: Unk. group 0 b %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	/* mov.b rx, ry */
	case 0xc : /* pass */
		dstreg = opcode & 0xf;
		udata8 = h8_mov8(h8_getreg8((opcode >> 4) & 0xf));
		h8_setreg8(dstreg, udata8);
		H8_IFETCH_TIMING(1);
		break;
	case 0xd :
		/* mov.w rx, ry */
		dstreg = opcode & 0xf;
		udata16 = h8_mov16(h8_getreg16((opcode >> 4) & 0xf));
		h8_setreg16(dstreg, udata16);
		H8_IFETCH_TIMING(1);
		break;
	case 0xf :
		if (opcode & 0x80) {
			if (opcode & 8) {
				logerror("H8/3002: Unk. group 0 f %x\n", opcode);
				h8.h8err = 1;
			} else {
				dstreg = opcode & 0x7;
				udata32 = h8_mov32(h8_getreg32((opcode >> 4) & 0x7));
				h8_setreg32(dstreg, udata32);
				H8_IFETCH_TIMING(1);
			}
		} else {
			h8.h8err = 1;
			logerror("H8/3002: Unk. group 0 f2 %x\n", opcode);
			if ((opcode & 0xf0) != 0) {
				h8.h8err = 1;
			} else {
				h8.h8err = 1;
			}
		}
		break;
	default :
		logerror("H8/3002: Unk. group 0 tdef %x\n", opcode);
		h8.h8err = 1;
		break;
	}
}

static void h8_group1(UINT16 opcode)
{
	switch ((opcode >> 8) & 0xf) {
	case 0x0 :
		switch ((opcode >> 4) & 0xf) {
		case 0x0 :
			/* shll.b Rx */
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_shll8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x1 :
			/* shll.w Rx */
			udata16 = h8_getreg16(opcode & 0xf);
			udata16 = h8_shll16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			break;
		case 0x8 :
			/* shal.b Rx */
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_shal8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			break;
		/* shal.w Rx */
		case 0x9 :
			udata16 = h8_getreg16(opcode & 0xf);
			udata16 = h8_shal16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			break;
		/* shal.l Rx */
		default :
			logerror("H8/3002: Unk. group 1 0 %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0x1 :
		switch ((opcode >> 4) & 0xf) {
		case 0x0 :
			/* shlr.b rx */
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_shlr8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x1 :
			/* shlr.w rx */
			udata16 = h8_getreg16(opcode & 0xf);
			udata16 = h8_shlr16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			break;
		/* shlr.l rx */
		case 0x3 :
			udata32 = h8_getreg32(opcode & 0x7);
			udata32 = h8_shlr32(udata32);
			h8_setreg32(opcode & 0x7, udata32);
			H8_IFETCH_TIMING(1);
			break;
		case 0x8 :
			/* shar.b rx */
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_shar8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x9 :
			/* shar.w rx */
			udata16 = h8_getreg16(opcode & 0xf);
			udata16 = h8_shar16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			break;
		case 0xb :
			/* shar.l rx */
			udata32 = h8_getreg32(opcode & 0x7);
			udata32 = h8_shar32(udata32);
			h8_setreg32(opcode & 0x7, udata32);
			H8_IFETCH_TIMING(1);
			break;
		default :
			logerror("H8/3002: Unk. group 1 1 %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0x2 :
		switch ((opcode >> 4) & 0xf) {
		case 0x0 :
			/* rotxl.b Rx */
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_rotxl8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x1 :
			/* rotxl.w Rx */
			udata16 = h8_getreg16(opcode & 0xf);
			udata16 = h8_rotxl16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			break;

		case 0x3 :
			/* rotxl.l Rx */
			udata32 = h8_getreg32(opcode & 0x7);
			udata32 = h8_rotxl32(udata32);
			h8_setreg32(opcode & 0xf, udata32);
			H8_IFETCH_TIMING(1);
			break;

		case 0x8 :
			/* rotl.b Rx */
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_rotl8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x9 :
			/* rotl.w Rx */
			udata16 = h8_getreg16(opcode & 0xf);
			udata16 = h8_rotl16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			break;
		/* rotl.l Rx */
		default :
			logerror("H8/3002: Unk. group 1 2 %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0x3 :
		switch ((opcode >> 4) & 0xf) {
		case 0x0 :
			/* rotxr.b Rx */
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_rotxr8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x1 :
			/* rotxr.w Rx */
			udata16 = h8_getreg16(opcode & 0xf);
			udata16 = h8_rotxr16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			break;
		default :
			logerror("H8/3002: Unk. group 1 3 %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0x4 :
		/* or.b rs, rd */
		dstreg = opcode & 0xf;
		udata8 = h8_or8(h8_getreg8((opcode >> 4) & 0xf), h8_getreg8(dstreg));
		h8_setreg8(dstreg, udata8);
		H8_IFETCH_TIMING(1);
		break;
	case 0x5 :
		/* xor.b rs, rd */
		dstreg = opcode & 0xf;
		udata8 = h8_xor8(h8_getreg8((opcode >> 4) & 0xf), h8_getreg8(dstreg));
		h8_setreg8(dstreg, udata8);
		H8_IFETCH_TIMING(1);
		break;
	case 0x6 :
		/* and.b rs, rd */
		dstreg = opcode & 0xf;
		udata8 = h8_and8(h8_getreg8((opcode >> 4) & 0xf), h8_getreg8(dstreg));
		h8_setreg8(dstreg, udata8);
		H8_IFETCH_TIMING(1)
		break;
	/* not */
	case 0x7 :
		switch ((opcode >> 4) & 0xf) {
		case 0x0 :
			/* not.b Rx */
			dstreg = opcode & 0xf;
			udata8 = h8_not8(h8_getreg8(dstreg));
			h8_setreg8(dstreg, udata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x1 :
			/* not.w Rx */
			dstreg = opcode & 0xf;
			udata16 = h8_not16(h8_getreg16(dstreg));
			h8_setreg16(dstreg, udata16);
			H8_IFETCH_TIMING(1);
			break;
		case 0x7 :
			/* extu.l Rx */
			dstreg = opcode & 0xf;
			h8_setreg32(dstreg, h8_getreg32(dstreg) & 0xffff);
			H8_IFETCH_TIMING(1);
			break;
		case 0x8 :
			/*
			 *  neg.b Rx
			 * sprintf(output, "%4.4x neg.b %s", opcode, reg_names8[opcode & 0xf]);
			 */
			dstreg = opcode & 0xf;
			sdata8 = h8_neg8(h8_getreg8(dstreg));
			h8_setreg8(dstreg, sdata8);
			H8_IFETCH_TIMING(1);
			break;
		case 0x9 :
			/*
			 *  neg.w Rx
			 * sprintf(output, "%4.4x neg.w %s", opcode, reg_names16[opcode & 0xf]);
			 */
			dstreg = opcode & 0xf;
			sdata16 = h8_neg16(h8_getreg16(dstreg));
			h8_setreg16(dstreg, sdata16);
			H8_IFETCH_TIMING(1);
			break;
		case 0xf :
			/* exts.l Rx */
			dstreg = opcode & 0xf;
			udata32 = h8_getreg32(dstreg) & 0xffff;
			if (udata32 & 0x8000) {
				udata32 |= 0xffff0000;
			}
			h8_setreg32(dstreg, udata32);

			h8.h8vflag = 0;
			h8.h8nflag = (udata32 & 0xffff0000) ? 1 : 0;
			h8.h8zflag = (udata32) ? 0 : 1;

			H8_IFETCH_TIMING(1);
			break;

		default :
			logerror("H8/3002: Unk. group 1 7-9 %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0x8 :
		/* sub.b rs, rd */
		dstreg = opcode & 0xf;
		udata8 = h8_sub8(h8_getreg8((opcode >> 4) & 0xf), h8_getreg8(dstreg));
		h8_setreg8(dstreg, udata8);
		H8_IFETCH_TIMING(1);
		break;
	case 0x9 :
		/* sub.w rs, rd */
		dstreg = opcode & 0xf;
		udata16 = h8_sub16(h8_getreg16((opcode >> 4) & 0xf), h8_getreg16(dstreg));
		h8_setreg16(dstreg, udata16);
		H8_IFETCH_TIMING(1);
		break;
	/* sub.b rx */
	case 0xA :
		if (opcode & 0x80) {

			/* sub.l rs,rd */
			dstreg = opcode & 0x7;
			udata32 = h8_sub32(h8_getreg32((opcode >> 4) & 0x7), h8_getreg32(dstreg));
			h8_setreg32(dstreg, udata32);
			H8_IFETCH_TIMING(2);
			break;

		} else {
			if (opcode & 0xf0) {
				logerror("H8/3002: Unk. group A2 0 %x\n", opcode);
				h8.h8err = 1;
			} else {
				udata8 = h8_getreg8(opcode & 0xf);
				udata8 = h8_dec8(udata8);
				h8_setreg8(opcode & 0xf, udata8);
				H8_IFETCH_TIMING(1);
			}
		}
		break;
	case 0xb :
		switch ((opcode >> 4) & 0xf) {
		case 0 : /* subs.l #1, rN (decrement without touching flags) */
			dstreg = opcode & 0x7;
			udata32 = h8_getreg32(dstreg);
			udata32--;
			h8_setreg32(dstreg, udata32);
			H8_IFETCH_TIMING(1);
			break;
		case 5 : /* dec.w #1, rN */
			dstreg = opcode & 0xf;
			udata16 = h8_dec16(h8_getreg16(dstreg));
			h8_setreg16(dstreg, udata16);
			H8_IFETCH_TIMING(1);
			break;
		case 7 : /* dec.l #1, rN */
			dstreg = opcode & 0x7;
			udata32 = h8_dec32(h8_getreg32(dstreg));
			h8_setreg32(dstreg, udata32);
			H8_IFETCH_TIMING(1);
			break;
		case 8 : /* subs.l #2, rN (decrement without touching flags) */
			dstreg = opcode & 0x7;
			udata32 = h8_getreg32(dstreg);
			udata32 -= 2;
			h8_setreg32(dstreg, udata32);
			H8_IFETCH_TIMING(1);
			break;
		case 9 : /* subs.l #4, rN (decrement without touching flags) */
			dstreg = opcode & 0x7;
			udata32 = h8_getreg32(dstreg);
			udata32 -= 4;
			h8_setreg32(dstreg, udata32);
			H8_IFETCH_TIMING(1);
			break;
		case 0xd : /* dec.w #2, rN */
			dstreg = opcode & 0xf;
			udata16 = h8_dec16(h8_getreg16(dstreg));
			if (h8.h8vflag) {
				udata16 = h8_dec16(udata16);
				h8.h8vflag = 1;
			} else
				udata16 = h8_dec16(udata16);
			h8_setreg16(dstreg, udata16);
			H8_IFETCH_TIMING(1);
			break;
		default :
			logerror("H8/3002: Unk. group 1 B %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0xc :
		/* cmp.b rs, rd */
		h8_cmp8(h8_getreg8((opcode >> 4) & 0xf), h8_getreg8(opcode & 0xf));
		H8_IFETCH_TIMING(1);
		break;
	case 0xd :
		/* cmp.w rx, ry */
		h8_cmp16(h8_getreg16((opcode >> 4) & 0xf), h8_getreg16(opcode & 0xf));
		H8_IFETCH_TIMING(1);
		break;
	case 0xf :
		if (opcode & 0x80) {
			if (opcode & 8) {
				logerror("H8/3002: Unk. group 1 f %x\n", opcode);
				h8.h8err = 1;
			} else {
				h8_cmp32(h8_getreg32((opcode >> 4) & 0x7), h8_getreg32(opcode & 0x7));
				H8_IFETCH_TIMING(1);
			}
		} else {
			logerror("H8/3002: Unk. group 1 f2 %x\n", opcode);
			h8.h8err = 1;
		}
		break;
	default :
		logerror("H8/3002: Unk. group 1 def %x\n", opcode);
		h8.h8err = 1;
		break;
	}
}

static void h8_group5(UINT16 opcode)
{
	switch ((opcode >> 8) & 0xf) {
	case 0x0 :
		/* mulxu.b */
		udata8 = h8_getreg8((opcode >> 4) & 0xf);
		udata16 = h8_getreg16(opcode & 0xf);
		udata16 &= 0xff;
		udata16 = udata16 * udata8;
		/* no flags modified! */
		h8_setreg16(opcode & 0xf, udata16);
		H8_IFETCH_TIMING(1);
		H8_IOP_TIMING(12);
		break;
	/* divxu.b */
	case 0x2 :
		/* mulxu.w */
		udata16 = h8_getreg16((opcode >> 4) & 0xf);
		udata32 = h8_getreg32(opcode & 7);
		udata32 &= 0xffff;
		udata32 = udata32 * udata16;
		/* no flags modified! */
		h8_setreg32(opcode & 7, udata32);
		H8_IFETCH_TIMING(1);
		H8_IOP_TIMING(20);
		break;
	case 0x3 :
		/* divxu.w */
		udata16 = h8_getreg16((opcode >> 4) & 0xf);
		udata32 = h8_getreg32(opcode & 7);
		udata32 = h8_divxu16(udata32, udata16);
		h8_setreg32(opcode & 7, udata32);
		H8_IFETCH_TIMING(1);
		H8_IOP_TIMING(20);
		break;
	case 0x4 :
		if (opcode == 0x5470) {
			/* rts */
			udata32 = h8_mem_read32(h8_getreg32(H8_SP));
			h8_setreg32(H8_SP, h8_getreg32(H8_SP) + 4);
			/* extended mode */
			h8.pc = udata32;
			change_pc(h8.pc);
			H8_IFETCH_TIMING(2);
			H8_STACK_TIMING(2);
			H8_IOP_TIMING(2);
		} else {
			logerror("H8/3002: Unk. group 5 1 %x\n", opcode);
			h8.h8err = 1;
		}
		break;
	case 0x5 :
		/* bsr 8 */
		sdata8 = opcode & 0xff;
		/* extended mode stack push! */
		h8_setreg32(H8_SP, h8_getreg32(H8_SP) - 4);
		h8_mem_write32(h8_getreg32(H8_SP), h8.pc);
		h8.pc = h8.pc + sdata8;
		change_pc(h8.pc);
		H8_IFETCH_TIMING(2); H8_STACK_TIMING(2);
		break;
	case 0x6 :
		/* rte */
		if (opcode == 0x5670) {
			/* restore CCR */
			udata16 = h8_mem_read16(h8_getreg32(H8_SP));
			h8_setreg32(H8_SP, h8_getreg32(H8_SP) + 2);
			/* extended mode restore PC */
			udata32 = h8_mem_read32(h8_getreg32(H8_SP));
			h8_setreg32(H8_SP, h8_getreg32(H8_SP) + 4);
			/* extended mode */
			h8.pc = udata32;
			change_pc(h8.pc);
			/* must do this last, because set_ccr() does a check_irq() */
			h8_set_ccr((UINT8)udata16);
			H8_IFETCH_TIMING(2);
			H8_STACK_TIMING(2);
			H8_IOP_TIMING(2);
		} else {
			logerror("H8/3002: Unk. group 5 6 %x\n", opcode);
			h8.h8err = 1;
		}
		break;
	/* trapa */
	case 0x7 :
		logerror("H8/3002: Unk. group 5 7 %x\n", opcode);
		h8.h8err = 1;
		break;
	case 0x8 :
		/* bcc @xx:16 */
		if (opcode & 0xf) {
			logerror("H8/3002: Unk. group 5 8 %x\n", opcode);
			h8.h8err = 1;
		} else {
			sdata16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			if (h8_branch((opcode >> 4) & 0xf) == 1) h8.pc += sdata16;
			change_pc(h8.pc);
			H8_IOP_TIMING(2)
		}
		break;
	case 0x9 :
		/* jmp @erd */
		address24 = h8_getreg32((opcode >> 4) & 7);
		address24 &= 0xffffff;
		h8.pc = address24;
		change_pc(h8.pc);
		H8_IFETCH_TIMING(2);
		break;
	/* jmp @aa:24 */
	case 0xa :
		address24 = h8_mem_read32(h8.pc - 2);
		address24 &= 0xffffff;
		h8.pc = address24;
		change_pc(h8.pc);
		H8_IFETCH_TIMING(2);
		H8_IOP_TIMING(2);
		break;
	/* jmp @aa:8 */
	case 0xc :
		if (opcode & 0xff) {
			logerror("H8/3002: Unk. group 5 c %x\n", opcode);
			h8.h8err = 1;
		} else {
			/* bsr d:16 */
			sdata16 = h8_mem_read16(h8.pc);
			h8_setreg32(H8_SP, h8_getreg32(H8_SP) - 4);
			h8_mem_write32(h8_getreg32(H8_SP), h8.pc + 2);
			h8.pc += sdata16 + 2;
			change_pc(h8.pc);
			H8_IFETCH_TIMING(2); H8_STACK_TIMING(2); H8_IOP_TIMING(2);
		}
		break;
	case 0xd :
		/* jsr @reg */
		address24 = h8_getreg32((opcode >> 4) & 7);
		address24 &= 0xffffff;
		/* extended mode stack push! */
		h8_setreg32(H8_SP, h8_getreg32(H8_SP) - 4);
		h8_mem_write32(h8_getreg32(H8_SP), h8.pc);
		h8.pc = address24;
		change_pc(h8.pc);
		H8_IFETCH_TIMING(1);
		H8_STACK_TIMING(2);
		H8_IOP_TIMING(2);
		break;
	case 0xe :
		/* jsr @aa:24 */
		address24 = h8_mem_read32(h8.pc - 2);
		address24 &= 0xffffff;
		/* extended mode stack push! */
		h8_setreg32(H8_SP, h8_getreg32(H8_SP) - 4);
		h8_mem_write32(h8_getreg32(H8_SP), h8.pc + 2);
		h8.pc = address24;
		change_pc(h8.pc);
		H8_IFETCH_TIMING(2);
		H8_STACK_TIMING(2);
		H8_IOP_TIMING(2);
		break;
	/* jsr @aa:8 */
	default :
		logerror("H8/3002: Unk. group 5 def %x\n", opcode);
		h8.h8err = 1;
		break;
	}
}

static void h8_group6(UINT16 opcode)
{
	switch ((opcode >> 8) & 0xf) {
	case 0 : case 1 : case 2 : case 3 :
	{
		UINT8 bitnr;

		dstreg = opcode & 0xf;
		udata8 = h8_getreg8(dstreg);
		bitnr = h8_getreg8((opcode >> 4) & 0xf) & 7;

		switch ((opcode >> 8) & 0xf) {
		case 0 : udata8 = h8_bset8(bitnr, udata8); h8_setreg8(dstreg, udata8); H8_IFETCH_TIMING(1); break;
		case 2 : udata8 = h8_bclr8(bitnr, udata8); h8_setreg8(dstreg, udata8); H8_IFETCH_TIMING(1); break;
		case 3 : h8_btst8(bitnr, udata8); H8_IFETCH_TIMING(1); break;
		default :
			logerror("H8/3002: Unk. group 6 def 0-3-0 %x\n", opcode);
			h8.h8err = 1;
			break;
		}
	}
	break;
	case 0x4 :
		/* or.w rs, rd */
		dstreg = opcode & 0xf;
		udata16 = h8_getreg16(dstreg);
		udata16 = h8_or16(h8_getreg16((opcode >> 4) & 0xf), udata16);
		h8_setreg16(dstreg, udata16);
		H8_IFETCH_TIMING(1);
		break;
	case 0x5 :
		/* xor.w rs, rd */
		dstreg = opcode & 0xf;
		udata16 = h8_getreg16(dstreg);
		udata16 = h8_xor16(h8_getreg16((opcode >> 4) & 0xf), udata16);
		h8_setreg16(dstreg, udata16);
		H8_IFETCH_TIMING(1);
		break;
	case 0x6 :
		/* and.w rs, rd */
		dstreg = opcode & 0xf;
		udata16 = h8_getreg16(dstreg);
		udata16 = h8_and16(h8_getreg16((opcode >> 4) & 0xf), udata16);
		h8_setreg16(dstreg, udata16);
		H8_IFETCH_TIMING(1)
		break;
	case 0x7 :
		/* bst/bist #imm, rd */
		if (opcode & 0x80) {
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_bist8((opcode >> 4) & 7, udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
		} else {
			udata8 = h8_getreg8(opcode & 0xf);
			udata8 = h8_bst8((opcode >> 4) & 7, udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
		}
		break;
	case 0x8 :
		if (opcode & 0x80) {
			/* mov.b rx, @rx */
			udata8 = h8_getreg8(opcode & 0xf);
			address24 = h8_getreg32((opcode >> 4) & 7) & 0xffffff;
			h8_mov8(udata8);
			h8_mem_write8(address24, udata8);
			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING(1, address24);
		} else {
			/* mov.b @rx, rx */
			address24 = h8_getreg32((opcode >> 4) & 7) & 0xffffff;
			udata8 = h8_mem_read8(address24);
			h8_mov8(udata8);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING(1, address24);
		}
		break;
	case 0x9 :
		if (opcode & 0x80) {
			/* mov.w rx, @rx */
			address24 = h8_getreg32((opcode >> 4) & 7) & 0xffffff;
			udata16 = h8_getreg16(opcode & 0xf);
			h8_mov16(udata16);
			h8_mem_write16(address24, udata16);
			H8_IFETCH_TIMING(1);
			H8_WORD_TIMING(1, address24);
		} else {
			/* mov.w @rx, rx */
			address24 = h8_getreg32((opcode >> 4) & 7) & 0xffffff;
			udata16 = h8_mem_read16(address24);
			h8_mov16(udata16);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			H8_WORD_TIMING(1, address24);
		}
		break;
	case 0xa :
		/* mov.b rx, @xx */
		switch ((opcode >> 4) & 0xf) {
		case 0x0 :
			sdata16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			address24 = sdata16 & 0xffffff;
			udata8 = h8_mem_read8(address24);
			h8_mov8(udata8); /* flags only */
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING(1, address24);
			break;
		case 0x2 :
			address24 = h8_mem_read32(h8.pc);
			h8.pc += 4;
			udata8 = h8_mem_read8(address24);
			h8_mov8(udata8); /* flags only */
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(2);
			H8_BYTE_TIMING(1, address24);
			break;
		case 0x8 :
			sdata16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			address24 = sdata16 & 0xffffff;
			udata8 = h8_getreg8(opcode & 0xf);
			h8_mov8(udata8); /* flags only */
			h8_mem_write8(address24, udata8);
			H8_IFETCH_TIMING(3);
			H8_BYTE_TIMING(1, address24);
			break;
		case 0xa : /* pass */
			address24 = h8_mem_read32(h8.pc);
			h8.pc += 4;
			udata8 = h8_getreg8(opcode & 0xf);
			h8_mov8(udata8); /* flags only */
			h8_mem_write8(address24, udata8);
			H8_IFETCH_TIMING(3);
			H8_BYTE_TIMING(1, address24);
			break;
		default :
			logerror("H8/3002: Unk. group 6 a %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0xb :
		/* mov.w rx, @xx / mov.w @xx, rx */
		switch ((opcode >> 4) & 0xf) {
		case 0x0 :
			sdata16 = h8_mem_read16(h8.pc);
			address24 = sdata16;
			address24 &= 0xffffff;
			h8.pc += 2;
			udata16 = h8_mem_read16(address24);
			h8_mov16(udata16); /* flags only */
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(2);
			H8_WORD_TIMING(1, address24);
			break;
		case 0x2 :
			address24 = h8_mem_read32(h8.pc);
			h8.pc += 4;
			udata16 = h8_mem_read16(address24);
			h8_mov16(udata16); /* flags only */
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(4);
			H8_WORD_TIMING(1, address24);
			break;
		case 0x8 :
			sdata16 = h8_mem_read16(h8.pc);
			address24 = sdata16;
			address24 &= 0xffffff;
			h8.pc += 2;
			udata16 = h8_getreg16(opcode & 0xf);
			h8_mov16(udata16); /* flags only */
			h8_mem_write16(address24, udata16);
			H8_IFETCH_TIMING(2);
			H8_WORD_TIMING(1, address24);
			break;
		case 0xa : /* pass */
			address24 = h8_mem_read32(h8.pc);
			h8.pc += 4;
			udata16 = h8_getreg16(opcode & 0xf);
			h8_mov16(udata16); /* flags only */
			h8_mem_write16(address24, udata16);
			H8_IFETCH_TIMING(4);
			H8_WORD_TIMING(1, address24);
			break;
		default :
			logerror("H8/3002: Unk. group 6b %x\n", opcode);
			h8.h8err = 1;
			break;
		}
		break;
	case 0xc :
		if (opcode & 0x80) {
			/* mov.b rx, @-erx */
			srcreg = (opcode >> 4) & 7;
			h8_setreg32(srcreg, h8_getreg32(srcreg) - 1);
			address24 = h8_getreg32(srcreg) & 0xffffff;
			udata8 = h8_getreg8(opcode & 0xf);
			h8_mem_write8(address24, udata8);
			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING(1, address24);
			H8_IOP_TIMING(2);
		} else {
			/* mov.b @erx+,rx */
			srcreg = (opcode >> 4) & 7;
			address24 = h8_getreg32(srcreg) & 0xffffff;
			h8_setreg32(srcreg, h8_getreg32(srcreg) + 1);
			udata8 = h8_mem_read8(address24);
			h8_setreg8(opcode & 0xf, udata8);
			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING(1, address24);
			H8_IOP_TIMING(2);
		}
		h8_mov8(udata8);
		break;
	case 0xd :
		if (opcode & 0x80) {
			/* mov.w rs, @-erd */
			srcreg = (opcode >> 4) & 7;
			h8_setreg32(srcreg, h8_getreg32(srcreg) - 2);
			address24 = h8_getreg32(srcreg) & 0xffffff;
			udata16 = h8_getreg16(opcode & 0xf);
			h8_mem_write16(address24, udata16);
			H8_IFETCH_TIMING(1);
			H8_WORD_TIMING(1, address24);
			H8_IOP_TIMING(2);
		} else {
			/* mov.w @ers+, rd */
			srcreg = (opcode >> 4) & 7;
			address24 = h8_getreg32(srcreg) & 0xffffff;
			h8_setreg32(srcreg, h8_getreg32(srcreg) + 2);
			udata16 = h8_mem_read16(address24);
			h8_setreg16(opcode & 0xf, udata16);
			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING(1, address24);
			H8_IOP_TIMING(2);
		}
		h8_mov16(udata16);
		break;
	case 0xe : /* pass */
		/* mov.b @(displ16 + Rs), rd */
		sdata16 = h8_mem_read16(h8.pc); /* sign extend displacements ! */
		h8.pc += 2;
		address24 = (h8_getreg32((opcode >> 4) & 7)) & 0xffffff;
		address24 += sdata16;
		if (opcode & 0x80) {
			udata8 = h8_getreg8(opcode & 0xf);
			h8_mem_write8(address24, udata8);
		} else {
			udata8 = h8_mem_read8(address24);
			h8_setreg8(opcode & 0xf, udata8);
		}
		h8_mov8(udata8);
		H8_IFETCH_TIMING(2);
		H8_BYTE_TIMING(1, address24);
		break;
	case 0xf :
		/* mov.w @(displ16 + Rs), rd */
		sdata16 = h8_mem_read16(h8.pc); /* sign extend displacements ! */
		h8.pc += 2;
		address24 = (h8_getreg32((opcode >> 4) & 7)) & 0xffffff;
		address24 += sdata16;
		if (opcode & 0x80) {
			udata16 = h8_getreg16(opcode & 0xf);
			h8_mem_write16(address24, udata16);
		} else {
			udata16 = h8_mem_read16(address24);
			h8_setreg16(opcode & 0xf, udata16);
		}
		h8_mov16(udata16);
		H8_IFETCH_TIMING(2);
		H8_WORD_TIMING(1, address24);
		break;
	default :
		logerror("H8/3002: Unk. group 6 def %x\n", opcode);
		h8.h8err = 1;
		break;
	}
}

static void h8_group7(UINT16 opcode)
{
	switch ((opcode >> 8) & 0xf) {
	case 0 : case 1 : case 2 : case 3 : case 4 : case 5 : case 6 : case 7 :
	{
		UINT8 bitnr;

		dstreg = opcode & 0xf;
		udata8 = h8_getreg8(dstreg);
		bitnr = (opcode >> 4) & 7;

		if (((opcode >> 4) & 0x8) == 0) {
			switch ((opcode >> 8) & 7) {
			case 0 : udata8 = h8_bset8(bitnr, udata8); h8_setreg8(dstreg, udata8); H8_IFETCH_TIMING(1); break;
			case 2 : udata8 = h8_bclr8(bitnr, udata8); h8_setreg8(dstreg, udata8); H8_IFETCH_TIMING(1); break;
			case 3 : h8_btst8(bitnr, udata8); H8_IFETCH_TIMING(1); break;
			case 7 : h8_bld8(bitnr, udata8); H8_IFETCH_TIMING(1); break;
			default :
				logerror("H8/3002: Unk. group 7 0-7 def %x\n", opcode);
				h8.h8err = 1;
				break;
			}
		} else {
			switch ((opcode >> 8) & 7) {
			default :
				logerror("H8/3002: Unk. group 7 0-7-1 def %x\n", opcode);
				h8.h8err = 1;
				break;
			}
		}
	}
	break;
	case 0x8 :
		ext16 = h8_mem_read16(h8.pc);
		h8.pc += 2;
		udata32 = h8_mem_read32(h8.pc);
		h8.pc += 4;

		if (((ext16 >> 8) & 0xf) == 0xa) {
			if (((ext16 >> 4) & 0xf) == 0xa) {
				udata8 = h8_getreg8(ext16 & 0xf);
				h8_mov8(udata8);
				udata32 += h8_getreg32((opcode >> 4) & 7);
				h8_mem_write8(udata32, udata8);
			} else {
				udata32 += h8_getreg32((opcode >> 4) & 7);
				udata8 = h8_mem_read8(udata32);
				h8_mov8(udata8);
				h8_setreg8(ext16 & 0xf, udata8);
			}
			H8_BYTE_TIMING(1, udata32);
			H8_IFETCH_TIMING(4);
		} else if ((ext16 & 0xfff0) == 0x6b20) {
			udata32 += h8_getreg32((opcode >> 4) & 7);
			udata16 = h8_mem_read16(udata32);
			h8_setreg16(ext16 & 0xf, udata16);
			h8_mov16(udata16);
			H8_WORD_TIMING(1, udata32);
			H8_IFETCH_TIMING(4);
		} else if ((ext16 & 0xfff0) == 0x6ba0) {
			udata32 += h8_getreg32((opcode >> 4) & 7);
			udata16 = h8_getreg16(ext16 & 0xf);
			h8_mem_write16(udata32, udata16);
			h8_mov16(udata16);
			H8_WORD_TIMING(1, udata32);
			H8_IFETCH_TIMING(4);
		} else {
			logerror("H8/3002: Unk. group 7 8 %x\n", opcode);
			h8.h8err = 1;
		}
		break;
	case 0x9 :
		if (((opcode >> 4) & 0xf) > 0x6) {
			logerror("H8/3002: Unk. group 7 9 %x\n", opcode);
			h8.h8err = 1;
		} else {
			UINT16 dst16;
			udata16 = h8_mem_read16(h8.pc);
			h8.pc += 2;
			dstreg = opcode & 0xf;
			dst16 = h8_getreg16(dstreg);

			switch ((opcode >> 4) & 7) {
			case 0 : dst16 = h8_mov16(udata16); h8_setreg16(dstreg, dst16); H8_IFETCH_TIMING(2); break;
			case 1 : dst16 = h8_add16(udata16, dst16); h8_setreg16(dstreg, dst16); H8_IFETCH_TIMING(2); break;
			case 2 : h8_cmp16(udata16, dst16); H8_IFETCH_TIMING(2); break;
			case 3 : dst16 = h8_sub16(udata16, dst16); h8_setreg16(dstreg, dst16); H8_IFETCH_TIMING(2); break;
			case 4 : dst16 = h8_or16(udata16, dst16); h8_setreg16(dstreg, dst16); H8_IFETCH_TIMING(2); break;
			case 5 : dst16 = h8_xor16(udata16, dst16); h8_setreg16(dstreg, dst16); H8_IFETCH_TIMING(2); break;
			case 6 : dst16 = h8_and16(udata16, dst16); h8_setreg16(dstreg, dst16); H8_IFETCH_TIMING(2); break;
			default :
				logerror("H8/3002: Unk. group 7 9 %x\n", opcode);
				h8.h8err = 1;
				break;
			}
		}
		break;
	/* xxx.l #aa:32, erd */
	case 0xa :
		if ((((opcode >> 4) & 0xf) > 0x6) || (opcode & 0x8)) {
			logerror("H8/3002: Unk. group 7 a %x\n", opcode);
			h8.h8err = 1;
		} else {
			UINT32 dst32;
			udata32 = h8_mem_read32(h8.pc);
			dstreg = opcode & 0x7;
			h8.pc += 4;
			dst32 = h8_getreg32(dstreg);

			switch ((opcode >> 4) & 7) {
			case 0 : dst32 = h8_mov32(udata32); h8_setreg32(dstreg, dst32); H8_IFETCH_TIMING(3); break;
			case 1 : dst32 = h8_add32(udata32, dst32); h8_setreg32(dstreg, dst32); H8_IFETCH_TIMING(3); break;
			case 2 : h8_cmp32(udata32, dst32); H8_IFETCH_TIMING(3); break;
			case 3 : dst32 = h8_sub32(udata32, dst32); h8_setreg32(dstreg, dst32); H8_IFETCH_TIMING(3); break;
			case 4 : dst32 = h8_mov32(dst32 | udata32); h8_setreg32(dstreg, dst32); H8_IFETCH_TIMING(3); break;
			case 5 : dst32 = h8_xor32(udata32, dst32); h8_setreg32(dstreg, dst32); H8_IFETCH_TIMING(3); break;
			case 6 : dst32 = h8_and32(udata32, dst32); h8_setreg32(dstreg, dst32); H8_IFETCH_TIMING(3); break;
			default :
				logerror("H8/3002: Unk. group 7 a2 %x\n", opcode);
				h8.h8err = 1;
				break;
			}
		}
		break;
	/* eepmov */
	case 0xb :
		if ((opcode & 0xff) == 0xd4) {
			UINT16 cnt = h8_getreg16(4);

			H8_IFETCH_TIMING(1);
			H8_BYTE_TIMING((2 * cnt) + 2, h8.regs[5]);

			/* eepmov.w */
			while (cnt > 0) {
				h8_mem_write8(h8.regs[6], h8_mem_read8(h8.regs[5]));
				h8.regs[5]++;
				h8.regs[6]++;
				cnt--;
			}
			h8_setreg16(4, 0);
			h8.pc += 2;
		} else {
			logerror("H8/3002: Unk. eepmov form\n");
			h8.h8err = 1;
		}
		break;
	/* bxx.b #xx:3, @rd */
	case 0xc :
	case 0xd :
	{
		UINT8 bitnr;
		sdata16 = h8_mem_read16(h8.pc);
		h8.pc += 2;
		address24 = h8_getreg32((opcode >> 4) & 0x7);
		udata8 = h8_mem_read8(address24);
		bitnr = (sdata16 >> 4) & 7;

		if (((sdata16 >> 4) & 0x8) == 0) {
			switch ((sdata16 >> 8) & 0xff) {
			/* bset.b #imm, @Rn */
			case 0x70 : udata8 = h8_bset8(bitnr, udata8); h8_mem_write8(address24, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24); break;
			/* bnot.b #imm, @Rn */
			case 0x71 : udata8 = h8_bnot8(bitnr, udata8); h8_mem_write8(address24, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24); break;
			/* bclr.b #imm, @Rn */
			case 0x72 : udata8 = h8_bclr8(bitnr, udata8); h8_mem_write8(address24, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24); break;
			/* btst.b #imm, @Rn */
			case 0x73 : h8_btst8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(1, address24); break;
			/* bxor.b #imm, @Rn */
			case 0x75 : h8_bxor8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(1, address24); break;
			/* bld.b #imm, @Rn */
			case 0x77 : h8_bld8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(1, address24); break;
			default :
				h8.h8err = 1;
				logerror("H8/3002: Unk. group 7 cd-1 %x (%x)\n", opcode, (sdata16 >> 4) & 7);
				break;
			}
		} else {
			switch ((sdata16 >> 8) & 7) {
			default :
				h8.h8err = 1;
				logerror("H8/3002: Unk. group 7 cd-2 %x %x\n", opcode, sdata16);
				break;
			}
		}
	}
	break;
	/* bxxx.b #imm, @aa:8 */
	case 0xe :
	case 0xf :
	{
		UINT8 bitnr = 0;
		ext16 = h8_mem_read16(h8.pc);
		h8.pc += 2;
		address24 = 0xffff00 + (opcode & 0xff);
		udata8 = h8_mem_read8(address24);

		switch ((ext16 >> 8) & 0xff) {
		case 0x30 :
		case 0x60 :
			bitnr = (ext16 >> 4) & 7;
			udata8 = h8_bset8(bitnr, udata8); h8_mem_write8(address24, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24);
			break;
		case 0x70 :
			bitnr = (ext16 >> 4) & 7;
			if (ext16 & 0x80) h8.h8err = 1;
			udata8 = h8_bset8(bitnr, udata8); h8_mem_write8(address24, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24);
			break;
		case 0x32 :
		case 0x62 :
			bitnr = h8_getreg8((ext16 >> 4) & 0xf) & 7;
			udata8 = h8_bclr8(bitnr, udata8); h8_mem_write8(address24, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24);
			break;
		case 0x72 :
			bitnr = (ext16 >> 4) & 7;
			if (ext16 & 0x80) h8.h8err = 1;
			udata8 = h8_bclr8(bitnr, udata8); h8_mem_write8(address24, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24);
			break;
		case 0x63 :
			bitnr = h8_getreg8((ext16 >> 4) & 0xf) & 7;
			h8_btst8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(1, address24);
			break;
		case 0x73 :
			bitnr = (ext16 >> 4) & 7;
			if (ext16 & 0x80) h8.h8err = 1;
			h8_btst8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(1, address24);
			break;
		case 0x74 :
			bitnr = (ext16 >> 4) & 7;
			if (ext16 & 0x80) {
				/* bior */
				h8.h8err = 1;
			} else {
				h8_bor8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(1, address24);
			}
			break;
		case 0x67 :
			bitnr = (ext16 >> 4) & 7;
			if (ext16 & 0x80) {
				/* bist */
				h8.h8err = 1;
			} else {
				h8_bst8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24);
			}
			break;
		case 0x77 :
			bitnr = (ext16 >> 4) & 7;
			if (ext16 & 0x80) {
				/* bild */
				h8.h8err = 1;
			} else {
				h8_bld8(bitnr, udata8); H8_IFETCH_TIMING(2); H8_BYTE_TIMING(2, address24);
			}
			break;
		default :
			h8.h8err = 1;
			break;
		}
		if (h8.h8err)
			logerror("H8/3002: Unk. group 7 e %x\n", opcode);
	}
	break;
	default :
		logerror("H8/3002: Unk. group 7 def %x\n", opcode);
		h8.h8err = 1;
		break;
	}
}

static UINT8 h8_mov8(UINT8 src)
{
	/* N and Z modified */
	h8.h8nflag = (src >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (src == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return src;
}

static UINT16 h8_mov16(UINT16 src)
{
	/* N and Z modified */
	h8.h8nflag = (src >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (src == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}
	return src;
}

static UINT32 h8_mov32(UINT32 src)
{
	/* N and Z modified */
	h8.h8nflag = (src >> 31) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (src == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return src;
}

static UINT8 h8_sub8(UINT8 src, UINT8 dst)
{
	UINT16 res;

	res = (UINT16)dst - src;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = (((src ^ dst) & (res ^ dst)) >> 7) & 1;
	h8.h8cflag = (res >> 8) & 1;

	/* zflag */
	if ((res & 0xff) == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	h8.h8hflag = ((src ^ dst ^ res) & 0x10) ? 1 : 0;

	return res;
}

static UINT16 h8_sub16(UINT16 src, UINT16 dst)
{
	UINT32 res;

	res = (UINT32)dst - src;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = (((src ^ dst) & (res ^ dst)) >> 15) & 1;
	h8.h8cflag = (res >> 16) & 1;

	/* zflag */
	if ((res & 0xffff) == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	h8.h8hflag = ((src ^ dst ^ res) & 0x1000) ? 1 : 0;

	return res;
}

static UINT32 h8_sub32(UINT32 src, UINT32 dst)
{
	UINT64 res;

	res = (UINT64)dst - src;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res >> 31) & 1;
	h8.h8vflag = (((src ^ dst) & (res ^ dst)) >> 31) & 1;
	h8.h8cflag = (res >> 32) & 1;

	/* zflag */
	if ((res & 0xffffffff) == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	h8.h8hflag = ((src ^ dst ^ res) & 0x10000000) ? 1 : 0;

	return res;
}

static UINT8 h8_add8(UINT8 src, UINT8 dst)
{
	UINT16 res;

	res = (UINT16)src + dst;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res & 0x80) ? 1 : 0;
	h8.h8vflag = ((src ^ res) & (dst ^ res) & 0x80) ? 1 : 0;
	h8.h8cflag = (res & 0x100) ? 1 : 0;
	h8.h8zflag = (res & 0xff) ? 0 : 1;
	h8.h8hflag = ((src ^ dst ^ res) & 0x10) ? 1 : 0;

	return (UINT8)res;
}

static UINT16 h8_add16(UINT16 src, UINT16 dst)
{
	UINT32 res;

	res = (UINT32)src + dst;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res & 0x8000) ? 1 : 0;
	h8.h8vflag = ((src ^ res) & (dst ^ res) & 0x8000) ? 1 : 0;
	h8.h8cflag = (res & 0x10000) ? 1 : 0;
	h8.h8zflag = (res & 0xffff) ? 0 : 1;
	h8.h8hflag = ((src ^ dst ^ res) & 0x1000) ? 1 : 0;

	return res;
}

static UINT32 h8_add32(UINT32 src, UINT32 dst)
{
	UINT64 res;

	res = (UINT64)src + dst;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res & 0x80000000) ? 1 : 0;
	h8.h8vflag = (((src ^ res) & (dst ^ res)) & 0x80000000) ? 1 : 0;
	h8.h8cflag = ((res) & (((UINT64)1) << 32)) ? 1 : 0;
	h8.h8zflag = (res & 0xffffffff) ? 0 : 1;
	h8.h8hflag = ((src ^ dst ^ res) & 0x10000000) ? 1 : 0;

	return res;
}

static UINT8 h8_addx8(UINT8 src, UINT8 dst)
{
	UINT16 res;

	res = (UINT16)src + dst + h8.h8cflag;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res & 0x80) ? 1 : 0;
	h8.h8vflag = ((src ^ res) & (dst ^ res) & 0x80) ? 1 : 0;
	h8.h8cflag = (res >> 8) & 1;
	h8.h8hflag = ((src ^ dst ^ res) & 0x10) ? 1 : 0;
	h8.h8zflag = (res & 0xff) ? 0 : h8.h8zflag;

	return (UINT8)res;
}

static void h8_cmp8(UINT8 src, UINT8 dst)
{
	UINT16 res = (UINT16)dst - src;

	h8.h8cflag = (res & 0x100) ? 1 : 0;
	h8.h8vflag = (((dst) ^ (src)) & ((dst) ^ (res)) & 0x80) ? 1 : 0;
	h8.h8zflag = ((res & 0xff) == 0) ? 1 : 0;
	h8.h8nflag = (res & 0x80) ? 1 : 0;
	h8.h8hflag = ((src ^ dst ^ res) & 0x10) ? 1 : 0;
}

static void h8_cmp16(UINT16 src, UINT16 dst)
{
	UINT32 res = (UINT32)dst - src;

	h8.h8cflag = (res & 0x10000) ? 1 : 0;
	h8.h8vflag = (((dst) ^ (src)) & ((dst) ^ (res)) & 0x8000) ? 1 : 0;
	h8.h8zflag = ((res & 0xffff) == 0) ? 1 : 0;
	h8.h8nflag = (res & 0x8000) ? 1 : 0;
	h8.h8hflag = ((src ^ dst ^ res) & 0x1000) ? 1 : 0;
}

static void h8_cmp32(UINT32 src, UINT32 dst)
{
	UINT64 res = (UINT64)dst - src;

	h8.h8cflag = (res & (UINT64)U64(0x100000000)) ? 1 : 0;
	h8.h8vflag = (((dst) ^ (src)) & ((dst) ^ (res)) & 0x80000000) ? 1 : 0;
	h8.h8zflag = ((res & 0xffffffff) == 0) ? 1 : 0;
	h8.h8nflag = (res & 0x80000000) ? 1 : 0;
	h8.h8hflag = ((src ^ dst ^ res) & 0x10000000) ? 1 : 0;
}

static UINT8 h8_subx8(UINT8 src, UINT8 dst)
{
	UINT16 res;

	res = (UINT16)dst - src - (h8.h8cflag) ? 1 : 0;
	/* H,N,Z,V,C modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = (((src ^ dst) & (res ^ dst)) >> 7) & 1;
	h8.h8cflag = (res >> 8) & 1;

	/* zflag */
	if ((res & 0xff) == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	h8.h8hflag = ((src ^ dst ^ res) & 0x10) ? 1 : 0;

	return res;
}

static UINT8 h8_or8(UINT8 src, UINT8 dst)
{
	UINT8 res;
	res = src | dst;

	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_or16(UINT16 src, UINT16 dst)
{
	UINT16 res;
	res = src | dst;

	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_xor8(UINT8 src, UINT8 dst)
{
	UINT8 res;
	res = src ^ dst;

	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_xor16(UINT16 src, UINT16 dst)
{
	UINT16 res;
	res = src ^ dst;

	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT32 h8_xor32(UINT32 src, UINT32 dst)
{
	UINT32 res;
	res = src ^ dst;

	h8.h8nflag = (res >> 31) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_and8(UINT8 src, UINT8 dst)
{
	UINT8 res;

	res = src & dst;
	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_and16(UINT16 src, UINT16 dst)
{
	UINT16 res;

	res = src & dst;
	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT32 h8_and32(UINT32 src, UINT32 dst)
{
	UINT32 res;

	res = src & dst;
	/* N and Z modified */
	h8.h8nflag = (res >> 31) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static void h8_btst8(UINT8 bit, UINT8 dst)
{
	/* test single bit and update Z flag */
	if ((dst & (1 << bit)) == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}
}

static void h8_bld8(UINT8 bit, UINT8 dst)
{
	/* load bit to carry */
	h8.h8cflag = (dst >> bit) & 1;
}

static UINT8 h8_bnot8(UINT8 src, UINT8 dst)
{
	UINT8 res;

	/* invert single bit, no effect on C flag */
	res = dst ^ (1 << src);

	return res;
}

static UINT8 h8_bst8(UINT8 src, UINT8 dst)
{
	UINT8 res;

	/* store carry flag in bit position */
	if (h8.h8cflag == 1) {
		res = dst | (1 << src);
	} else {
		res = dst & ~(1 << src); /* mask off */
	}
	return res;
}

static UINT8 h8_bist8(UINT8 src, UINT8 dst)
{
	UINT8 res;

	/* store inverse of carry flag in bit position */
	if (h8.h8cflag == 0) {
		res = dst | (1 << src);
	} else {
		res = dst & ~(1 << src); /* mask off */
	}
	return res;
}

static UINT8 h8_bset8(UINT8 src, UINT8 dst)
{
	/* pass */
	UINT8 res;
	res = dst | (1 << src);
	return res;
}

/**
 * Does not affect result, res in C flag only
 */
static void h8_bor8(UINT8 src, UINT8 dst)
{
	/* pass */
	UINT8 res;

	res = dst & (1 << src);
	h8.h8cflag |= res ? 1 : 0;
}

static void h8_bxor8(UINT8 src, UINT8 dst)
{
	dst >>= src;
	dst &= 0x1;
	h8.h8cflag ^= dst;
}

static UINT8 h8_bclr8(UINT8 src, UINT8 dst)
{
	/* pass */
	UINT8 res;
	res = dst & ~(1 << src);
	return res;
}

static INT8 h8_neg8(INT8 src)
{
	INT8 res;

	if ((UINT8)src == 0x80) {
		/* overflow ! */
		h8.h8vflag = 1;
		res = 0x80;
	} else {
		h8.h8vflag = 0;
		res = 0 - src;
	}

	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	h8.h8hflag = ((src | res) & 0x08) ? 1 : 0;
	h8.h8cflag = ((src | res) & 0x80) ? 1 : 0;

	return res;
}

static INT16 h8_neg16(INT16 src)
{
	INT16 res;

	if ((UINT16)src == 0x8000) {
		/* overflow ! */
		h8.h8vflag = 1;
		res = 0x8000;
	} else {
		h8.h8vflag = 0;
		res = 0 - src;
	}

	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	h8.h8hflag = ((src | res) & 0x0800) ? 1 : 0;
	h8.h8cflag = ((src | res) & 0x8000) ? 1 : 0;

	return res;
}

static UINT8 h8_not8(UINT8 src)
{
	UINT8 res;

	res = ~src;

	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_not16(UINT16 src)
{
	UINT16 res;

	res = ~src;

	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_rotxr8(UINT8 src)
{
	UINT8 res;

	/* rotate through carry right */
	res = src >> 1;
	if (h8.h8cflag) res |= 0x80; /* put cflag in upper bit */
	h8.h8cflag = src & 1;

	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_rotxr16(UINT16 src)
{
	UINT16 res;

	/* rotate through carry right */
	res = src >> 1;
	if (h8.h8cflag) res |= 0x8000; /* put cflag in upper bit */
	h8.h8cflag = src & 1;

	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_rotxl8(UINT8 src)
{
	UINT8 res;

	/* rotate through carry */
	res = src << 1;
	res |= (h8.h8cflag & 1);
	h8.h8cflag = (src >> 7) & 1;

	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_rotxl16(UINT16 src)
{
	UINT16 res;

	/* rotate through carry */
	res = src << 1;
	res |= (h8.h8cflag & 1);
	h8.h8cflag = (src >> 15) & 1;

	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT32 h8_rotxl32(UINT32 src)
{
	UINT32 res;

	/* rotate through carry */
	res = src << 1;
	res |= (h8.h8cflag & 1);
	h8.h8cflag = (src >> 31) & 1;

	/* N and Z modified */
	h8.h8nflag = (res >> 31) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_rotl8(UINT8 src)
{
	UINT8 res;

	/* rotate */
	res = src << 1;
	h8.h8cflag = (src >> 7) & 1;
	res |= (h8.h8cflag & 1);

	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_rotl16(UINT16 src)
{
	UINT16 res;

	/* rotate */
	res = src << 1;
	h8.h8cflag = (src >> 15) & 1;
	res |= (h8.h8cflag & 1);

	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_shll8(UINT8 src)
{
	UINT8 res;
	h8.h8cflag = (src >> 7) & 1;
	res = src << 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_shll16(UINT16 src)
{
	UINT16 res;
	h8.h8cflag = (src >> 15) & 1;
	res = src << 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_shlr8(UINT8 src)
{
	UINT8 res;
	h8.h8cflag = src & 1;
	res = src >> 1;
	/* N and Z modified */
	h8.h8nflag = 0;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_shlr16(UINT16 src)
{
	UINT16 res;
	h8.h8cflag = src & 1;
	res = src >> 1;
	/* N and Z modified */
	h8.h8nflag = 0;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT32 h8_shlr32(UINT32 src)
{
	UINT32 res;
	h8.h8cflag = src & 1;
	res = src >> 1;

	/* N and Z modified, V always cleared */
	h8.h8nflag = 0;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static INT8 h8_shar8(INT8 src)
{
	INT8 res;
	h8.h8cflag = src & 1;
	res = (src >> 1) | (src & 0x80);
	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static INT16 h8_shar16(INT16 src)
{
	INT16 res;
	h8.h8cflag = src & 1;
	res = (src >> 1) | (src & 0x8000);
	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static INT32 h8_shar32(INT32 src)
{
	INT32 res;

	h8.h8cflag = src & 1;
	res = (src >> 1) | (src & 0x80000000);
	/* N and Z modified */
	h8.h8nflag = (res >> 31) & 1;
	h8.h8vflag = 0;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static INT8 h8_shal8(INT8 src)
{
	INT8 res;

	h8.h8cflag = (src >> 7) & 1;
	res = src << 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	h8.h8vflag = (((src >> 7) & (~src >> 6)) | ((~src >> 7) & (~src >> 6))) & 1;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static INT16 h8_shal16(INT16 src)
{
	INT16 res;

	h8.h8cflag = (src >> 15) & 1;
	res = src << 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	h8.h8vflag = (((src >> 15) & (~src >> 14)) | ((~src >> 15) & (~src >> 14))) & 1;

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_dec8(UINT8 src)
{
	UINT8 res;

	res = src - 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	if (src == 0x80) {
		h8.h8vflag = 1;
	} else {
		h8.h8vflag = 0;
	}

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_dec16(UINT16 src)
{
	UINT16 res;

	res = src - 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	if (src == 0x8000) {
		h8.h8vflag = 1;
	} else {
		h8.h8vflag = 0;
	}

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT32 h8_dec32(UINT32 src)
{
	UINT32 res;

	res = src - 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 31) & 1;
	if (src == 0x80000000) {
		h8.h8vflag = 1;
	} else {
		h8.h8vflag = 0;
	}

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT8 h8_inc8(UINT8 src)
{
	UINT8 res;

	res = src + 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 7) & 1;
	if (src == 0x7f) {
		h8.h8vflag = 1;
	} else {
		h8.h8vflag = 0;
	}

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT16 h8_inc16(UINT16 src)
{
	UINT16 res;

	res = src + 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 15) & 1;
	if (src == 0x7fff) {
		h8.h8vflag = 1;
	} else {
		h8.h8vflag = 0;
	}

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static UINT32 h8_inc32(UINT32 src)
{
	UINT32 res;

	res = src + 1;
	/* N and Z modified */
	h8.h8nflag = (res >> 31) & 1;
	if (src == 0x7fffffff) {
		h8.h8vflag = 1;
	} else {
		h8.h8vflag = 0;
	}

	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}

	return res;
}

static INT32 h8_mulxs16(INT16 src, INT16 dst)
{
	INT32 res;

	res = (INT32)src * dst;

	/* N and Z modified */
	h8.h8nflag = (res >> 31) & 1;
	/* zflag */
	if (res == 0) {
		h8.h8zflag = 1;
	} else {
		h8.h8zflag = 0;
	}
	return res;
}

static UINT32 h8_divxs16(INT16 src, INT32 dst)
{
	/* NOT tested ! */
	UINT32 res, r1, r2;
	INT16 remainder, quotient;

	if (src != 0) {
		quotient = dst / src;
		h8.h8zflag = 0;
	} else {
		quotient = 0;
		h8.h8zflag = 1;
	}
	remainder = dst % src;

	r1 = *(&quotient);
	r2 = *(&remainder);
	res = (r2 << 16) | r1;

	h8.h8nflag = (quotient < 0) ? 1 : 0;

	return res;

}

static UINT32 h8_divxu16(UINT32 dst, UINT16 src)
{
	UINT16 remainder, quotient;
	UINT32 res = 0;
	/* N and Z modified */
	h8.h8nflag = (src >> 15) & 1;
	/* zflag */
	if (src == 0) {
		h8.h8zflag = 1;
		/* dont do anything on division by zero ! */
	} else {
		h8.h8zflag = 0;
		quotient = dst / src;
		remainder = dst % src;
		res = (remainder << 16) | quotient;
	}
	return res;
}

/**
 * Input: branch condition
 * output: 1 if condition met, 0 if not condition met
 */
static int h8_branch(UINT8 condition)
{
	int taken = 0;

	/* a branch always eats 2 ifetch states, regardless of if it's taken */
	H8_IFETCH_TIMING(2)

	switch (condition) {
	case 0 : /* bt */
		taken = 1;
		break;
	case 1 : /* bf */
		break;
	case 2 : /* bhi (C | Z) == 0) */
		if ((h8.h8cflag | h8.h8zflag) == 0) taken = 1;
		break;
	case 3 : /* bls */
		if ((h8.h8cflag | h8.h8zflag) == 1) taken = 1;
		break;
	case 4 : /* bcc C = 0 */
		if (h8.h8cflag == 0) taken = 1;
		break;
	case 5 : /* bcs C = 1 */
		if (h8.h8cflag == 1) taken = 1;
		break;
	case 6 : /* bne Z = 0 */
		if (h8.h8zflag == 0) taken = 1;
		break;
	case 7 : /* beq Z = 1 */
		if (h8.h8zflag == 1) taken = 1;
		break;
	case 8 : /* bvc V = 0 */
		h8.h8err = 1;
		if (h8.h8vflag == 0) taken = 1;
		break;
	case 9 : /* bvs V = 1 */
		h8.h8err = 1;
		if (h8.h8vflag == 1) taken = 1;
		break;
	case 0xa : /* bpl N = 0 */
		if (h8.h8nflag == 0) taken = 1;
		break;
	case 0xb : /* bmi N = 1 */
		if (h8.h8nflag == 1) taken = 1;
		break;
	case 0xc : /* bge (N ^ V) = 0 */
		if ((h8.h8nflag ^ h8.h8vflag) == 0) taken = 1;
		break;
	case 0xd : /* blt (N ^ V) = 1 */
		if ((h8.h8nflag ^ h8.h8vflag) == 1) taken = 1;
		break;
	case 0xe : /* bgt (Z | (N ^ V)) = 0 */
		if ((h8.h8zflag | (h8.h8nflag ^ h8.h8vflag)) == 0) taken = 1;
		break;
	case 0xf : /* ble (Z | (N ^ V)) = 1 */
		if ((h8.h8zflag | (h8.h8nflag ^ h8.h8vflag)) == 1) taken = 1;
		break;
	}
	return taken;
}

/**
 * MAME interface stuff
 */
static void h8_get_context(void* context)
{
	*(h83002_state*)context = h8;
}

static void h8_set_context(void* context)
{
	h8 = *(h83002_state*)context;
}

static void h8_set_info(UINT32 state, union cpuinfo* info)
{
	switch (state) {
	case CPUINFO_INT_PC :                 h8.pc = info->i; change_pc(h8.pc); break;
	case CPUINFO_INT_REGISTER + H8_PC :   h8.pc = info->i; change_pc(h8.pc); break;
	case CPUINFO_INT_REGISTER + H8_CCR :  h8_set_ccr(info->i); break;

	case CPUINFO_INT_REGISTER + H8_E0 :   h8.regs[0] = info->i; break;
	case CPUINFO_INT_REGISTER + H8_E1 :   h8.regs[1] = info->i; break;
	case CPUINFO_INT_REGISTER + H8_E2 :   h8.regs[2] = info->i; break;
	case CPUINFO_INT_REGISTER + H8_E3 :   h8.regs[3] = info->i; break;
	case CPUINFO_INT_REGISTER + H8_E4 :   h8.regs[4] = info->i; break;
	case CPUINFO_INT_REGISTER + H8_E5 :   h8.regs[5] = info->i; break;
	case CPUINFO_INT_REGISTER + H8_E6 :   h8.regs[6] = info->i; break;
	case CPUINFO_INT_REGISTER + H8_E7 :   h8.regs[7] = info->i; break;

	case CPUINFO_INT_INPUT_STATE + H8_IRQ0 : if (info->i) h8_3002_InterruptRequest(12); break;
	case CPUINFO_INT_INPUT_STATE + H8_IRQ1 : if (info->i) h8_3002_InterruptRequest(13); break;
	case CPUINFO_INT_INPUT_STATE + H8_IRQ2 : if (info->i) h8_3002_InterruptRequest(14); break;
	case CPUINFO_INT_INPUT_STATE + H8_IRQ3 : if (info->i) h8_3002_InterruptRequest(15); break;
	case CPUINFO_INT_INPUT_STATE + H8_IRQ4 : if (info->i) h8_3002_InterruptRequest(16); break;
	case CPUINFO_INT_INPUT_STATE + H8_IRQ5 : if (info->i) h8_3002_InterruptRequest(17); break;

	default :
		fatalerror("h8_set_info unknown request %x", state);
	}
}

static UINT8 h8_reg_layout[] =
{
	H8_PC, H8_CCR, -1,
	H8_E0, H8_E1, -1,
	H8_E2, H8_E3, -1,
	H8_E4, H8_E5, -1,
	H8_E6, H8_E7, -1,
	0
};

static UINT8 h8_win_layout[] =
{
	45, 0, 35, 19, /* register window (top right) */
	0, 0, 44, 13, /* disassembler window (left, upper) */
	0, 14, 44, 8, /* memory #1 window (left, middle) */
	45, 20, 35, 8, /* memory #2 window (lower) */
	0, 23, 80, 1 /* command line window (bottom rows) */
};

static READ16_HANDLER(h8_itu_r)
{
	if (mem_mask == 0) {
		/* 16-bit read */
		return h8_register_read8(offset * 2 + 0xffff10) << 8 | h8_register_read8((offset * 2) + 1 + 0xffff10);
	} else if (mem_mask == 0xff) {
		return h8_register_read8(offset * 2 + 0xffff10) << 8;
	} else if (mem_mask == 0xff00) {
		return h8_register_read8((offset * 2) + 1 + 0xffff10);
	}

	return 0;
}

static WRITE16_HANDLER(h8_itu_w)
{
	if (mem_mask == 0) {
		/* 16-bit write */
		h8_register_write8(offset * 2 + 0xffff10, data >> 8);
		h8_register_write8((offset * 2) + 1 + 0xffff10, data & 0xff);
	} else if (mem_mask == 0xff) {
		h8_register_write8(offset * 2 + 0xffff10, data >> 8);
	} else if (mem_mask == 0xff00) {
		h8_register_write8((offset * 2) + 1 + 0xffff10, data & 0xff);
	}
}

/* On-board RAM and peripherals */
static ADDRESS_MAP_START(h8_internal_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0xfffd10, 0xffff0f) AM_RAM
	AM_RANGE(0xffff10, 0xffffff) AM_READWRITE(h8_itu_r, h8_itu_w)
ADDRESS_MAP_END

static READ16_HANDLER(h8_3007_reg_r)
{
	UINT32 address = (offset * 2) + 0xffff20;
	return (h8_3007_register_read8(address) << 8) | h8_3007_register_read8(address + 1);
}

static WRITE16_HANDLER(h8_3007_reg_w)
{
	UINT32 address = (offset * 2) + 0xffff20;
	if (!(mem_mask & 0xff00))
		h8_3007_register_write8(address, data >> 8);
	if (!(mem_mask & 0x00ff))
		h8_3007_register_write8(address + 1, data & 0xff);
}

static READ16_HANDLER(h8_3007_ee_r)
{
	UINT32 address = (offset * 2) + 0xfee000;
	return (h8_3007_register_read8(address) << 8) | h8_3007_register_read8(address + 1);
}

static WRITE16_HANDLER(h8_3007_ee_w)
{
	UINT32 address = (offset * 2) + 0xfee000;
	if (!(mem_mask & 0xff00))
		h8_3007_register_write8(address, data >> 8);
	if (!(mem_mask & 0x00ff))
		h8_3007_register_write8(address + 1, data & 0xff);
}

static ADDRESS_MAP_START(h8_3007_internal_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0xfee000, 0xfee0ff) AM_READWRITE(h8_3007_ee_r, h8_3007_ee_w)
	AM_RANGE(0xffef20, 0xffff1f) AM_RAM
	AM_RANGE(0xffff20, 0xffffff) AM_READWRITE(h8_3007_reg_r, h8_3007_reg_w)
ADDRESS_MAP_END

static void h8_3007_init(int index, int clock, const void* config, int (*irqcallback)(int))
{
	h8_init(index, clock, config, irqcallback);

	h8.is_3007 = 1;

	state_save_register_item_array("H8/3007", index, h8.per_regs_ee);
	state_save_register_item_array("H8/3007", index, h8.t16_tcnt);
	state_save_register_item_array("H8/3007", index, h8.t16_start);
	state_save_register_item_2d_array("H8/3007", index, h8.t16_gr);

	h8_3007_itu_init();
}

static void h8_3007_reset(void)
{
	h8_reset();

	/* the interrupts are masked only by the I bit after reset (SYSCR UE set) */
	h8.per_regs_ee[0x12] = 0x09;
	h8.per_regs[0xf2] = 0x09;

	h8_3007_itu_reset();
}

void h8_3007_get_info(UINT32 state, union cpuinfo* info)
{
	switch (state) {
	case CPUINFO_PTR_INIT :               info->init = h8_3007_init; break;
	case CPUINFO_PTR_RESET :              info->reset = h8_3007_reset; break;
	case CPUINFO_PTR_INTERNAL_MEMORY_MAP + ADDRESS_SPACE_PROGRAM : info->internal_map = &construct_map_h8_3007_internal_map; break;
	case CPUINFO_STR_NAME :               strcpy(info->s = cpuintrf_temp_str(), "H8/3007"); break;
	default :                             h8_3002_get_info(state, info); break;
	}
}

void h8_3002_get_info(UINT32 state, union cpuinfo* info)
{
	switch (state) {
	/* Interface functions and variables */
	case CPUINFO_PTR_SET_INFO :            info->setinfo = h8_set_info; break;
	case CPUINFO_PTR_GET_CONTEXT :         info->getcontext = h8_get_context; break;
	case CPUINFO_PTR_SET_CONTEXT :         info->setcontext = h8_set_context; break;
	case CPUINFO_PTR_INIT :                info->init = h8_init; break;
	case CPUINFO_PTR_RESET :               info->reset = h8_reset; break;
	case CPUINFO_PTR_EXIT :                info->exit = 0; break;
	case CPUINFO_PTR_EXECUTE :             info->execute = h8_execute; break;
	case CPUINFO_PTR_BURN :                info->burn = 0; break;
	case CPUINFO_PTR_DISASSEMBLE :         info->disassemble = h8_disasm; break;
	case CPUINFO_PTR_INSTRUCTION_COUNTER : info->icount = &h8_cyccnt; break;
	case CPUINFO_INT_CONTEXT_SIZE :        info->i = sizeof(h83002_state); break;
	case CPUINFO_PTR_REGISTER_LAYOUT :     info->p = h8_reg_layout; break;
	case CPUINFO_PTR_WINDOW_LAYOUT :       info->p = h8_win_layout; break;
	case CPUINFO_INT_MIN_INSTRUCTION_BYTES : info->i = 2; break;
	case CPUINFO_INT_MAX_INSTRUCTION_BYTES : info->i = 4; break;

	/* Bus sizes */
	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 16; break;
	case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 24; break;
	case CPUINFO_INT_ADDRBUS_SHIFT + ADDRESS_SPACE_PROGRAM : info->i = 0; break;
	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_DATA :    info->i = 0; break;
	case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_DATA :    info->i = 0; break;
	case CPUINFO_INT_ADDRBUS_SHIFT + ADDRESS_SPACE_DATA :    info->i = 0; break;
	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_IO :      info->i = 8; break;
	case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_IO :      info->i = 16; break;
	case CPUINFO_INT_ADDRBUS_SHIFT + ADDRESS_SPACE_IO :      info->i = 0; break;

	/* Internal maps */
	case CPUINFO_PTR_INTERNAL_MEMORY_MAP + ADDRESS_SPACE_PROGRAM : info->internal_map = &construct_map_h8_internal_map; break;
	case CPUINFO_PTR_INTERNAL_MEMORY_MAP + ADDRESS_SPACE_DATA :    info->internal_map = 0; break;
	case CPUINFO_PTR_INTERNAL_MEMORY_MAP + ADDRESS_SPACE_IO :      info->internal_map = 0; break;

	/* CPU misc parameters */
	case CPUINFO_STR_NAME :               strcpy(info->s = cpuintrf_temp_str(), "H8/3002"); break;
	case CPUINFO_STR_CORE_FILE :          strcpy(info->s = cpuintrf_temp_str(), __FILE__); break;
	case CPUINFO_STR_FLAGS :              strcpy(info->s = cpuintrf_temp_str(), h8_get_ccr_str()); break;
	case CPUINFO_INT_ENDIANNESS :         info->i = CPU_IS_BE; break;
	case CPUINFO_INT_INPUT_LINES :        info->i = 16; break;
	case CPUINFO_INT_DEFAULT_IRQ_VECTOR : info->i = -1; break;

	/* CPU main state */
	case CPUINFO_INT_PC :                 info->i = h8.pc; break;
	case CPUINFO_INT_PREVIOUSPC :         info->i = h8.ppc; break;

	case CPUINFO_INT_REGISTER + H8_PC :   info->i = h8.pc; break;
	case CPUINFO_INT_REGISTER + H8_CCR :  info->i = h8_get_ccr(); break;

	case CPUINFO_INT_REGISTER + H8_E0 :   info->i = h8.regs[0]; break;
	case CPUINFO_INT_REGISTER + H8_E1 :   info->i = h8.regs[1]; break;
	case CPUINFO_INT_REGISTER + H8_E2 :   info->i = h8.regs[2]; break;
	case CPUINFO_INT_REGISTER + H8_E3 :   info->i = h8.regs[3]; break;
	case CPUINFO_INT_REGISTER + H8_E4 :   info->i = h8.regs[4]; break;
	case CPUINFO_INT_REGISTER + H8_E5 :   info->i = h8.regs[5]; break;
	case CPUINFO_INT_REGISTER + H8_E6 :   info->i = h8.regs[6]; break;
	case CPUINFO_INT_REGISTER + H8_E7 :   info->i = h8.regs[7]; break;

	/* CPU debug stuff */
	case CPUINFO_STR_REGISTER + H8_PC :     sprintf(info->s = cpuintrf_temp_str(), "PC   :%08x", h8.pc); break;
	case CPUINFO_STR_REGISTER + H8_CCR :    sprintf(info->s = cpuintrf_temp_str(), "CCR  :%08x", h8_get_ccr()); break;

	case CPUINFO_STR_REGISTER + H8_E0 :     sprintf(info->s = cpuintrf_temp_str(), "E0   :%08x", h8.regs[0]); break;
	case CPUINFO_STR_REGISTER + H8_E1 :     sprintf(info->s = cpuintrf_temp_str(), "E1   :%08x", h8.regs[1]); break;
	case CPUINFO_STR_REGISTER + H8_E2 :     sprintf(info->s = cpuintrf_temp_str(), "E2   :%08x", h8.regs[2]); break;
	case CPUINFO_STR_REGISTER + H8_E3 :     sprintf(info->s = cpuintrf_temp_str(), "E3   :%08x", h8.regs[3]); break;
	case CPUINFO_STR_REGISTER + H8_E4 :     sprintf(info->s = cpuintrf_temp_str(), "E4   :%08x", h8.regs[4]); break;
	case CPUINFO_STR_REGISTER + H8_E5 :     sprintf(info->s = cpuintrf_temp_str(), "E5   :%08x", h8.regs[5]); break;
	case CPUINFO_STR_REGISTER + H8_E6 :     sprintf(info->s = cpuintrf_temp_str(), "E6   :%08x", h8.regs[6]); break;
	case CPUINFO_STR_REGISTER + H8_E7 :     sprintf(info->s = cpuintrf_temp_str(), "SP   :%08x", h8.regs[7]); break;
	}
}

