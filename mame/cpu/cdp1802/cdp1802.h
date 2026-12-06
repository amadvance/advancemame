// license:BSD-3-Clause
// copyright-holders:Peter Trauner, Curt Coder
/*
 * RCA CDP1802 COSMAC
 */

#ifndef _CDP1802_H
#define _CDP1802_H

#include "cpuintrf.h"

#define CDP1802_CYCLES_RESET     8
#define CDP1802_CYCLES_INIT      8
#define CDP1802_CYCLES_FETCH     8
#define CDP1802_CYCLES_EXECUTE   8
#define CDP1802_CYCLES_DMA       8
#define CDP1802_CYCLES_INTERRUPT 8

enum {
	CDP1802_INPUT_LINE_INT,
	CDP1802_INPUT_LINE_DMAIN,
	CDP1802_INPUT_LINE_DMAOUT
};

enum {
	EF1 = 0x01,
	EF2 = 0x02,
	EF3 = 0x04,
	EF4 = 0x08
};

enum {
	CDP1802_STATE_0_FETCH,
	CDP1802_STATE_1_RESET,
	CDP1802_STATE_1_INIT,
	CDP1802_STATE_1_EXECUTE,
	CDP1802_STATE_2_DMA_IN,
	CDP1802_STATE_2_DMA_OUT,
	CDP1802_STATE_3_INT
};

enum {
	CDP1802_STATE_CODE_S0_FETCH,
	CDP1802_STATE_CODE_S1_EXECUTE,
	CDP1802_STATE_CODE_S2_DMA,
	CDP1802_STATE_CODE_S3_INTERRUPT
};

enum {
	CDP1802_MODE_LOAD,
	CDP1802_MODE_RESET,
	CDP1802_MODE_PAUSE,
	CDP1802_MODE_RUN
};

enum {
	CDP1802_PC = 1,
	CDP1802_P,
	CDP1802_X,
	CDP1802_D,
	CDP1802_B,
	CDP1802_T,

	CDP1802_R0,
	CDP1802_R1,
	CDP1802_R2,
	CDP1802_R3,
	CDP1802_R4,
	CDP1802_R5,
	CDP1802_R6,
	CDP1802_R7,
	CDP1802_R8,
	CDP1802_R9,
	CDP1802_Ra,
	CDP1802_Rb,
	CDP1802_Rc,
	CDP1802_Rd,
	CDP1802_Re,
	CDP1802_Rf,

	CDP1802_DF,
	CDP1802_IE,
	CDP1802_Q,
	CDP1802_N,
	CDP1802_I,
};

void cdp1802_get_info(UINT32 state, union cpuinfo* info);

#ifdef MAME_DEBUG
offs_t cdp1802_dasm(char* buffer, offs_t pc, UINT8* oprom, UINT8* opram, int bytes_available);
#endif

typedef struct {
	UINT8 (*mode_r)(void);
	UINT8 (*ef_r)(void);
	void (*sc_w)(int state);
	void (*q_w)(int level);
	UINT8 (*dma_r)(void);
	void (*dma_w)(UINT8 data);
} CDP1802_CONFIG;

#endif

