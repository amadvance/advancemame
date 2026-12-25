// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 vector units.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator.
 */

#ifndef _PS2VU_H
#define _PS2VU_H

#include "ps2.h"

#define VU_FLAG_RING 8 /* more than the latency of the flags */
#define VU_LATENCY 4 /* of the vector and of the load operations */
#define VU_LATENCY_DIV 7
#define VU_LATENCY_RSQRT 13

/* bits of the upper instruction */
#define VU_BIT_I 0x80000000
#define VU_BIT_E 0x40000000
#define VU_BIT_D 0x10000000
#define VU_BIT_T 0x08000000

/**
 * Registers of a vector unit. All the fields are 32 bits, to save the state.
 *
 * The times are in cycles from the start of the microprogram.
 */
struct ps2_vu_state {
	r5900_quad vf[32];
	r5900_quad acc;
	UINT32 vi[16]; /* always zero extended */

	UINT32 i;
	UINT32 r;
	UINT32 q;
	UINT32 q_next; /* value after q_time */
	UINT32 q_time; /* 0 if not pending */
	UINT32 q_flags; /* bits I and D of the status, after q_time */
	UINT32 p;
	UINT32 p_next;
	UINT32 p_time;

	/* the MAC flags in the low half, and the status flags in the high one */
	UINT32 flags[VU_FLAG_RING];
	UINT32 flags_time[VU_FLAG_RING];
	UINT32 flags_head;
	UINT32 clip[VU_FLAG_RING];
	UINT32 clip_time[VU_FLAG_RING];
	UINT32 clip_head;

	UINT32 time;
	UINT32 vf_ready[32][4]; /* time when the component is available */
	UINT32 vi_ready[16];

	/* the branches don't see the integer value of the previous instruction */
	UINT32 vi_delay_register;
	UINT32 vi_delay_value;
	UINT32 vi_delay_time;

	UINT32 pc; /* in bytes */
	UINT32 branch; /* jump after the next instruction */
	UINT32 branch_target;
	UINT32 end; /* instructions before the end, 0 if none */
	UINT32 kick; /* pending XGKICK, address + 1 */
	UINT32 running;
	UINT32 stopped; /* by the D or T bit */

	/* set by the VIF */
	UINT32 top;
	UINT32 itop;
};

struct ps2_vu;

typedef void (*ps2_vu_handler)(struct ps2_vu* vu, UINT32 op);

/**
 * Registers used by an instruction. The masks have a bit for each component, with
 * x in the bit 3, as in the instructions. The register 0 is the constant one, and
 * then it means no register.
 */
struct ps2_vu_info {
	UINT8 read_vf[2];
	UINT8 read_mask[2];
	UINT8 read_vi[2];
	UINT8 write_vf;
	UINT8 write_mask;
	UINT8 write_vi;
	UINT8 flags;
};

#define VU_INFO_MAC 0x01 /* writes the MAC flags */
#define VU_INFO_LOAD 0x02 /* the integer register has the latency of the memory */
#define VU_INFO_DELAY 0x04 /* a branch doesn't see the integer register */
#define VU_INFO_Q 0x08 /* waits for the divider */
#define VU_INFO_P 0x10 /* waits for the elementary function unit */
#define VU_INFO_BRANCH 0x20 /* conditional branch */
#define VU_INFO_KICK 0x40

/**
 * Decoded couple of instructions.
 */
struct ps2_vu_pair {
	ps2_vu_handler upper; /* 0 if not decoded */
	ps2_vu_handler lower; /* 0 if none */
	UINT32 upper_op;
	UINT32 lower_op;
	struct ps2_vu_info upper_info;
	struct ps2_vu_info lower_info;
	UINT8 conflict; /* the lower one needs the register before the upper one */
};

struct ps2_vu {
	struct ps2_vu_state s; /* the first one, to access it from the EE */
	int unit;
	UINT8* memory;
	UINT8* micro;
	UINT32 memory_mask; /* in quadwords */
	UINT32 micro_mask; /* in bytes */
	struct ps2_vu_pair* pair;
	r5900_quad spill; /* temporary of the recompiler */
} __attribute__((aligned(16)));

extern struct ps2_vu ps2_vu[2];

void ps2_vu_init(void);
void ps2_vu_reset(void);

/**
 * Start a microprogram, and execute it up to the end.
 * If it doesn't end in a reasonable time, it's kept running.
 */
void ps2_vu_start(int unit, UINT32 address);
void ps2_vu_continue(int unit);

/**
 * The microprogram changed. The address and the size are in bytes.
 */
void ps2_vu_invalidate(int unit, UINT32 address, UINT32 size);

/**
 * Decode an instruction.
 */
ps2_vu_handler ps2_vu_decode_upper(UINT32 op, struct ps2_vu_info* info);
ps2_vu_handler ps2_vu_decode_lower(UINT32 op, struct ps2_vu_info* info);

#endif /* _PS2VU_H */

