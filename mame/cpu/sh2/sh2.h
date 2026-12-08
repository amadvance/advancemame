// license:BSD-3-Clause
// copyright-holders:Juergen Buchmueller, zanac
/*
 *  sh2.h
 *  Portable Hitachi SH-2 (SH7600 family) emulator interface
 *
 *  Copyright (c) 2000 Juergen Buchmueller <pullmoll@t-online.de>,
 *  all rights reserved.
 *
 * This work is based on <tiraniddo@hotmail.com> C/C++ implementation of
 * the SH-2 CPU core and was heavily changed to the MAME CPU requirements.
 * Thanks also go to Chuck Mason <chukjr@sundail.net> and Olivier Galibert
 * <galibert@pobox.com> for letting me peek into their SEMU code :-)
 */

#ifndef _SH2_H
#define _SH2_H

#include "cpuintrf.h"

#define SH2_INT_NONE   -1
#define SH2_INT_VBLIN  0
#define SH2_INT_VBLOUT 1
#define SH2_INT_HBLIN  2
#define SH2_INT_TIMER0 3
#define SH2_INT_TIMER1 4
#define SH2_INT_DSP    5
#define SH2_INT_SOUND  6
#define SH2_INT_SMPC   7
#define SH2_INT_PAD    8
#define SH2_INT_DMA2   9
#define SH2_INT_DMA1   10
#define SH2_INT_DMA0   11
#define SH2_INT_DMAILL 12
#define SH2_INT_SPRITE 13
#define SH2_INT_14     14
#define SH2_INT_15     15
#define SH2_INT_ABUS   16

enum {
	SH2_PC=1, SH2_SR, SH2_PR, SH2_GBR, SH2_VBR, SH2_MACH, SH2_MACL,
	SH2_R0, SH2_R1, SH2_R2, SH2_R3, SH2_R4, SH2_R5, SH2_R6, SH2_R7,
	SH2_R8, SH2_R9, SH2_R10, SH2_R11, SH2_R12, SH2_R13, SH2_R14, SH2_R15, SH2_EA
};

enum {
	CPUINFO_INT_SH2_FRT_INPUT = CPUINFO_INT_CPU_SPECIFIC
};

enum {
	CPUINFO_PTR_SH2_FTCSR_READ_CALLBACK = CPUINFO_PTR_CPU_SPECIFIC,
};

#define SH2_CONFIG_SLAVE               1
#define SH2_CONFIG_PROGRAM_PERIPHERALS 2
#define SH2_CONFIG_FRT_DIV128_AS_DIV8  4

struct sh2_config {
	int flags;
	/*
	 * optional, called for each unit read by the DMA controller with the
	 * value read: returns the value to write (CPS-3, where the DMA bypasses
	 * the decryption applied to the reads of the CPU)
	 */
	UINT32 (*dma_kludge)(UINT32 src, UINT32 dst, UINT32 data, int size);
};

extern void sh2_get_info(UINT32 state, union cpuinfo* info);

WRITE32_HANDLER(sh2_internal_w);
READ32_HANDLER(sh2_internal_r);

/*
 * optional recompiler (sh2jit.c): a driver declares the RAM the CPUs run
 * from and read directly ('base': host memory of 'start', as the memory
 * system keeps it), then enables it; anything else stays with the
 * interpreter. Writes the driver makes there by other means than the
 * CPUs (DMA) must be reported with sh2_jit_ram_written.
 */
int sh2_jit_available(void);
void sh2_jit_add_fastram(offs_t start, offs_t end, int readonly, void* base);
void sh2_jit_set(int enable);
void sh2_jit_ram_written(UINT32 address, UINT32 bytes);
extern int sh2_jit_code_present;

#ifdef MAME_DEBUG
extern unsigned DasmSH2(char* dst, unsigned pc);
#endif

#endif /* _SH2_H */

