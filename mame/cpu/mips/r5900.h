// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sony/Toshiba R5900 "Emotion Engine" core.
 *
 * Only one R5900 can exist in a machine.
 */

/*
 * Differences from MAME:
 *
 * The core is an independent implementation, see r5900.c.
 */

#ifndef _R5900_H
#define _R5900_H

#include "cpuintrf.h"

enum {
	R5900_PC = 1, R5900_SR, R5900_SA,
	R5900_HI, R5900_LO, R5900_HI1, R5900_LO1,
	R5900_R0,
	R5900_R31 = R5900_R0 + 31
};

/**
 * 128-bit register. All the supported hosts are little endian.
 */
typedef union r5900_quad {
	UINT64 d[2];
	INT64 sd[2];
	UINT32 w[4];
	INT32 sw[4];
	UINT16 h[8];
	INT16 sh[8];
	UINT8 b[16];
	INT8 sb[16];
	float f[4];
} __attribute__((aligned(16))) r5900_quad;

/**
 * State of the CPU, also accessed by the kernel implemented in C.
 */
struct r5900_state {
	r5900_quad r[32];
	r5900_quad hi; /* the upper half is HI1 */
	r5900_quad lo; /* the upper half is LO1 */
	r5900_quad fpr[8]; /* 32 single registers */
	UINT32 acc;
	UINT32 fcr31;
	UINT32 sa; /* shift amount in bytes */
	UINT32 pc;
	UINT32 ppc;
	UINT32 npc;
	UINT32 cop0[32];
	UINT32 perf[2]; /* performance counters, less the time if they are running */
	UINT32 irq_state; /* line set by the interrupt controllers */
};

#define R5900_FPR(s, n) ((s)->fpr[(n) >> 2].w[(n) & 3])
#define R5900_FPRF(s, n) ((s)->fpr[(n) >> 2].f[(n) & 3])

enum {
	R5900_COP0_COUNT = 9,
	R5900_COP0_STATUS = 12,
	R5900_COP0_CAUSE = 13,
	R5900_COP0_EPC = 14,
	R5900_COP0_PERF = 25,
	R5900_COP0_ERROREPC = 30
};

#define R5900_PERF_ENABLE 0x80000000

#define R5900_SR_IE 0x00000001
#define R5900_SR_EXL 0x00000002
#define R5900_SR_ERL 0x00000004
#define R5900_SR_EIE 0x00010000

#define R5900_FCR31_C 0x00800000

/**
 * Hooks of the machine.
 *
 * The addresses are physical. The size is in bytes. All the hooks can change
 * the state of the CPU, including the program counter, only where noted.
 */
struct r5900_config {
	UINT64 (*read)(UINT32 address, int size);
	void (*write)(UINT32 address, UINT64 data, int size);
	void (*read_quad)(UINT32 address, r5900_quad* data);
	void (*write_quad)(UINT32 address, const r5900_quad* data);
	void (*syscall)(struct r5900_state* state); /* can change the state */
	void (*interrupt)(struct r5900_state* state); /* can change the state */
	void (*eret)(struct r5900_state* state); /* can change the state */
	void (*cop2)(struct r5900_state* state, UINT32 op); /* coprocessor 2 except the branches */
	int (*cop2_condition)(void);
	r5900_quad* cop2_vf; /* registers accessed by LQC2 and SQC2 */
};

struct r5900_state* r5900_get_state(void);

/**
 * Map a memory in the direct access table.
 * The size must be a multiple of 1 MB, and the base must have such size.
 */
void r5900_map(UINT32 address, UINT32 size, void* base);

/**
 * Set the coprocessor 0 condition, tested by BC0T and BC0F.
 */
void r5900_set_cop0_condition(int condition);

/**
 * Set the state of the interrupt line. The interrupt is taken at the end of
 * the current instruction.
 */
void r5900_set_irq(int state);

/**
 * End the current time slice. If idle is set, the remaining cycles are
 * considered as executed.
 */
void r5900_end_slice(int idle);

/**
 * Cycles executed in the current time slice.
 */
int r5900_elapsed(void);

/**
 * The code in memory changed.
 */
void r5900_flush_code(void);

/**
 * Host floating point mode used by the EE and by the VUs: round to zero,
 * and denormals as zero. Return the previous mode.
 */
UINT32 r5900_fp_enter(void);
UINT32 r5900_fp_host(void); /* default mode of the host */
void r5900_fp_leave(UINT32 mode);

#if (HAS_R5900)
void r5900le_get_info(UINT32 state, union cpuinfo* info);
#endif

#ifdef MAME_DEBUG
unsigned dasmr5900(char* buffer, unsigned pc, UINT32 op);
#endif

#endif /* _R5900_H */

