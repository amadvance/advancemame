// license:BSD-3-Clause
// copyright-holders:Juergen Buchmueller
/*
 * Copyright (c) 2000 Peter Trauner, all rights reserved.
 * documentation by michael steil mist@c64.org
 * available at ftp://ftp.funet.fi/pub/cbm/c65
 */

#define m6502        m6509
#define m6502_ICount m6509_ICount

#define ZPWH m6509.zp.w.h

#define EAWH m6509.ea.w.h

#define PBWH m6509.pc_bank.w.h
#define PB   m6509.pc_bank.d

#define IBWH m6509.ind_bank.w.h
#define IB   m6509.ind_bank.d

#undef CHANGE_PC
#define CHANGE_PC change_pc(PCD | PB)

#undef RDOP
#define RDOP() cpu_readop((PCW++) | PB)

#undef RDOPARG
#define RDOPARG() cpu_readop_arg((PCW++) | PB)

#undef RDMEM
#define RDMEM(addr) program_read_byte_8(addr)

#undef WRMEM
#define WRMEM(addr, data) program_write_byte_8(addr, data)

#undef PUSH
#define PUSH(Rg) WRMEM(SPD | PB, Rg); S--

#undef PULL
#define PULL(Rg) S++; Rg = RDMEM(SPD | PB)

#undef EA_ZPG
#define EA_ZPG                                                                                                  \
	ZPL = RDOPARG();                                                                                        \
	ZPWH = PBWH;                                                                                            \
	EAD = ZPD

#undef EA_ZPX
#define EA_ZPX                                                                                                  \
	ZPL = RDOPARG() + X;                                                                            \
	ZPWH = PBWH;                                                                                            \
	EAD = ZPD

#undef EA_ZPY
#define EA_ZPY                                                                                                  \
	ZPL = RDOPARG() + Y;                                                                            \
	ZPWH = PBWH;                                                                                            \
	EAD = ZPD

#undef EA_ABS
#define EA_ABS                                                                                                  \
	EAL = RDOPARG();                                                                                        \
	EAH = RDOPARG();                                                                                        \
	EAWH = PBWH

/* EA = zero page + X indirect (pre indexed) */
#undef EA_IDX
#define EA_IDX                                                                                                  \
	ZPL = RDOPARG() + X;                                                                            \
	ZPWH = PBWH;                                                                                                      \
	EAL = RDMEM(ZPD);                                                                                       \
	ZPL++;                                                                                                          \
	EAH = RDMEM(ZPD);                                                                                       \
	EAWH = PBWH

/*
 * EA = zero page indirect + Y (post indexed)
 * subtract 1 cycle if page boundary is crossed
 */
#undef EA_IDY
#define EA_IDY                                                                                                  \
	ZPL = RDOPARG();                                                                                        \
	ZPWH = PBWH;                                                                                            \
	EAL = RDMEM(ZPD);                                                                                       \
	ZPL++;                                                                                                          \
	EAH = RDMEM(ZPD);                                                                                       \
	EAWH = PBWH;                                                                                            \
	if (EAL + Y > 0xff)                                         \
	m6509_ICount--;                                                                                 \
	EAW += Y

/*
 * EA = zero page indirect + Y (post indexed)
 * subtract 1 cycle if page boundary is crossed
 */
#define EA_IDY_6509                                                                                     \
	ZPL = RDOPARG();                                                                                        \
	ZPWH = PBWH;                                                                                            \
	EAL = RDMEM(ZPD);                                                                                       \
	ZPL++;                                                                                                          \
	EAH = RDMEM(ZPD);                                                                                       \
	EAWH = IBWH;                                                                                            \
	if (EAL + Y > 0xff)                                         \
	m6509_ICount--;                                                                                 \
	EAW += Y

#undef EA_IND
#define EA_IND                                                                                                  \
	EA_ABS;                                                                                                         \
	tmp = RDMEM(EAD);                                                                                       \
	EAL++; /* booby trap: stay in same page! ;-) */                        \
	EAH = RDMEM(EAD);                                                                                       \
	EAL = tmp;
/* EAWH = PBWH */

#define RD_IDY_6509 EA_IDY_6509; tmp = RDMEM(EAD)
#define WR_IDY_6509 EA_IDY_6509; WRMEM(EAD, tmp)

/*
 * BRA  branch relative
 * extra cycle if page boundary is crossed
 */
#undef BRA
#define BRA(cond)                                               \
	if (cond)                                                                                                       \
	{                                                                                                                       \
		tmp = RDOPARG();                                                                                \
		EAW = PCW + (signed char)tmp;                                                   \
		m6509_ICount -= (PCH == EAH) ? 3 : 4;                                   \
		PCD = EAD | PB;                                                                                   \
		CHANGE_PC;                                                                                              \
	}                                                                                                                       \
	else                                                                                                            \
	{                                                                                                                       \
		PCW++;                                                                                                  \
		m6509_ICount -= 2;                                                                              \
	}

/*
 * 6502
 *  JSR Jump to subroutine
 *  decrement PC (sic!) push PC hi, push PC lo and set
 *  PC to the effective address
 */
#undef JSR
#define JSR                                                                                                     \
	EAL = RDOPARG();                                                                                        \
	PUSH(PCH);                                                                                                      \
	PUSH(PCL);                                                                                                      \
	EAH = RDOPARG();                                                                                        \
	EAWH = PBWH;                                                                                            \
	PCD = EAD;                                                                                                      \
	CHANGE_PC

/*
 * 6510
 *  KIL Illegal opcode
 * processor haltet, no hardware interrupt will help
 * only reset
 */
#undef KIL
#define KIL                                                                                                     \
	PCW--;                                                                                                          \
	logerror("M6509 KILL opcode %05x: %02x\n", PCD, cpu_readop(PCD))

