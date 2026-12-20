// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Wilbert Pol, Philip Bennett
#ifndef MAME_3DO_H
#define MAME_3DO_H

#include "driver.h"
#include <stdbool.h>
#include <stdint.h>

typedef UINT8 u8;
typedef UINT16 u16;
typedef UINT32 u32;
typedef UINT64 u64;
typedef INT8 s8;
typedef INT16 s16;
typedef INT32 s32;
typedef INT64 s64;

#define THREE_DO_CLOCK 12500000
#define THREE_DO_LINES 263
#define THREE_DO_FPS (49090000.0 / 2 / 1560 / THREE_DO_LINES)

u32 three_do_dma_read32(u32 addr);
u8 three_do_dma_read8(u32 addr);
void three_do_dma_write32(u32 addr, u32 data);
void three_do_dma_write8(u32 addr, u8 data);
void three_do_memory_config(u8 data);
u32 three_do_playerbus_read(unsigned offset);
void three_do_soft_reset(int state);
void three_do_bios_bank(int state);

void madam_start(void);
void madam_reset(void);
READ32_HANDLER(madam_r);
WRITE32_HANDLER(madam_w);
void madam_vdlp_start(int state);
void madam_vdlp_continue(int state);
void madam_exp_dma_req(int state);
void madam_abort(u32 bits);

void clio_start(void);
void clio_reset(void);
READ32_HANDLER(clio_r);
WRITE32_HANDLER(clio_w);
void clio_dply(int state);
void clio_xbus_int(int state);
void clio_xbus_wr(int state);
void clio_xbus_media(int state);
void clio_dexp(int state);
void clio_arm_ctl(int state);
void clio_dspp_interrupt(int state);
void clio_dspp_rollover(unsigned channel, u32 data);

void amy_start(void);
void amy_reset(void);
void amy_clut_write(u32 data);
void amy_dac_enable(bool enabled);
void amy_pixel_xfer(int x, int y, u16 dot);
void amy_blank_line(int y);
VIDEO_UPDATE(three_do);

void cr560b_start(void);
void cr560b_reset(void);
u8 cr560b_read(void);
void cr560b_write(u8 data);
void cr560b_cmd_w(int state);
void cr560b_enable_w(int state);
u8 cr560b_dma_read(void);

void dspp_reset(void);
void dspp_run(int cycles);
void dspp_frame_sync(void);
void dspp_host_dma_w(int channel, int reg, u32 data);
u32 dspp_host_dma_r(int channel, int reg);
void dspp_host_channel_enable_w(u32 set_mask, u32 clr_mask);
void dspp_host_fifo_init_w(u32 mask);
u16 dspp_host_fifo_status_r(int channel);
void dspp_host_tick_reset(bool default_period);
void dspp_host_semaphore_w(u32 data);
void dspp_host_semaphore_ack_w(u16 data);
u16 dspp_read_output_fifo(void);
void dspp_host_n_write(offs_t offset, u16 data);
u16 dspp_host_eo_read(offs_t offset);
void dspp_host_ei_write(offs_t offset, u16 data);
void dspp_host_gw_control_write(offs_t offset, u16 data);
u16 dspp_semaphore_status_r(void);
u16 dspp_semaphore_data_r(void);
u16 dspp_pc_r(void);
u16 dspp_clock_r(void);

#endif

