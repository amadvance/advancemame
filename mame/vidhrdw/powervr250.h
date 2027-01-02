// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen

/*
 * Differences from MAME:
 * The driver accesses the GPU and PMX1 through C functions.
 */

#ifndef POWERVR250_H
#define POWERVR250_H
#include <stdbool.h>

void pvr250_init(void (*irq)(int));
void pvr250_reset(void);
UINT32 pvr250_reg_r(UINT32 address);
void pvr250_reg_w(UINT32 address, UINT32 data, UINT32 mask);
UINT32 pvr250_config_r(offs_t offset);
void pvr250_config_w(offs_t offset, UINT32 data, UINT32 mask);
UINT32 pvr250_fb_read(UINT32 address);
void pvr250_fb_write(UINT32 address, UINT32 data, UINT32 mask);
UINT16 pvr250_implicit_r(offs_t offset);
void pvr250_implicit_w(offs_t offset, UINT16 data, UINT16 mask);
UINT16 pvr250_core_implicit_r(offs_t offset);
void pvr250_core_implicit_w(offs_t offset, UINT16 data);
void pvr250_ta_instruction_w(UINT64 data);
UINT64 pvr250_ta_status_r(void);
void pvr250_dac_feed_w(UINT64 data);
int pvr250_dac_busy_r(void);
VIDEO_UPDATE(pvr250);

void pmx1_core_reset_w(int state);
void pmx1_set_reset_vector(UINT32 vector);
void pmx1_set_thread_enable(UINT32 thread, bool enable);
void pmx1_set_fb_offset(UINT8 offset);
void pmx1_kick(UINT32 thread, UINT16 data);
void pmx1_dac_ready(void);
void pmx1_set_poll_loop(UINT32 pc, UINT32 counter, UINT32 limit);

#endif

