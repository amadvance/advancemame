// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 hardware used by the Namco System 246 and 256.
 *
 * The interfaces between the devices of the machine.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate the PlayStation 2 hardware of the Namco System 246.
 */

#ifndef _PS2_H
#define _PS2_H

#include "driver.h"
#include "cpu/mips/r5900.h"

#define PS2_EE_CLOCK 294912000
#define PS2_SPR_SIZE 0x4000

/* the IOP is a CPU of the machine after the EE */
#define PS2_CPU_EE 0
#define PS2_CPU_IOP 1

#ifndef MIN
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef MAX
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#endif

/* machine/ps2ee.c */

extern UINT8* ps2_ram; /* main memory */
extern UINT32 ps2_ram_size;
extern UINT8* ps2_spr; /* scratchpad */
extern UINT8* ps2_iop_ram;
extern UINT32 ps2_iop_ram_size;

extern struct r5900_config ps2_ee_config;

enum {
	PS2_INTC_GS,
	PS2_INTC_SBUS,
	PS2_INTC_VBLANK_START,
	PS2_INTC_VBLANK_END,
	PS2_INTC_VIF0,
	PS2_INTC_VIF1,
	PS2_INTC_VU0,
	PS2_INTC_VU1,
	PS2_INTC_IPU,
	PS2_INTC_TIMER0,
	PS2_INTC_TIMER1,
	PS2_INTC_TIMER2,
	PS2_INTC_TIMER3
};

enum {
	PS2_DMA_VIF0,
	PS2_DMA_VIF1,
	PS2_DMA_GIF,
	PS2_DMA_IPU_FROM,
	PS2_DMA_IPU_TO,
	PS2_DMA_SIF0,
	PS2_DMA_SIF1,
	PS2_DMA_SIF2,
	PS2_DMA_SPR_FROM,
	PS2_DMA_SPR_TO,
	PS2_DMA_MAX
};

#define PS2_T2_MODE 0x10001010
#define PS2_T3_COUNT 0x10001800
#define PS2_T3_MODE 0x10001810
#define PS2_T3_COMP 0x10001820
#define PS2_D_STAT 0x1000e010
#define PS2_INTC_STAT 0x1000f000
#define PS2_INTC_MASK 0x1000f010
#define PS2_GS_CSR 0x12001000
#define PS2_GS_IMR 0x12001010

/**
 * Device side of a DMA channel.
 *
 * \param data Memory to read or to write.
 * \param qwc Number of quadwords.
 * \param from_memory Direction.
 * \param tag If the quadword is a DMA tag, with only the upper half to transfer.
 * \return Number of quadwords accepted. If lower than the requested ones, the
 * device must call ps2_dma_resume() when it is ready.
 */
typedef UINT32 (*ps2_dma_receive)(r5900_quad* data, UINT32 qwc, int from_memory, int tag);

void ps2_ee_init(UINT32 ram_size, void* iop_ram, UINT32 iop_ram_size);
void ps2_ee_reset(void);
void ps2_dma_set_receive(int channel, ps2_dma_receive receive);
void ps2_dma_resume(int channel);
int ps2_dma_active(int channel);
void ps2_dma_interrupt(int channel);

/**
 * Data from the IPU to the memory. Return the number of quadwords written.
 */
UINT32 ps2_dma_ipu_write(const r5900_quad* data, UINT32 qwc);

void ps2_intc_assert(int line);
void ps2_intc_clear(int line);
UINT32 ps2_intc_stat(void);
UINT32 ps2_ee_read32(UINT32 address);
void ps2_ee_write32(UINT32 address, UINT32 data);

/**
 * Get the host pointer of an address of the EE, in the main memory or in the
 * scratchpad.
 */
void* ps2_ee_ptr(UINT32 address);

/**
 * Cycles executed by the EE from the start of the emulation.
 */
UINT64 ps2_ee_cycles(void);

void ps2_ee_vblank_start(void);
void ps2_ee_vblank_end(void);

/* machine/ps2sif.c */

void ps2_sif_init(void);
void ps2_sif_reset(void);
UINT32 ps2_sif_register_read(int index);
void ps2_sif_register_write(int index, UINT32 data);

/**
 * Registers of the kernel, accessed by SifGetReg and SifSetReg.
 */
UINT32 ps2_sif_get(UINT32 index);
void ps2_sif_set(UINT32 index, UINT32 data);

/**
 * DMA from the EE to the IOP.
 */
void ps2_sif_to_iop(UINT32 source, UINT32 target, UINT32 size);

/**
 * The EE completed the processing of the last packet received.
 */
void ps2_sif_packet_processed(void);

/* machine/ps2jvs.c */

enum {
	PS2_JVS_NORMAL,
	PS2_JVS_DRIVE,
	PS2_JVS_GUN,
	PS2_JVS_TOUCH
};

/**
 * Controls connected to the arcade board.
 */
struct ps2_jvs_config {
	int mode;
	const char* board; /* identification, 0 for the default */
	INT32 gun_x_scale;
	INT32 gun_x_offset;
	INT32 gun_y_scale;
	INT32 gun_y_offset;
	UINT32 gun_sensor; /* switch of the sensor of the screen */
	int gun_sensor_out; /* the switch is active out of the screen */
	UINT16 analog[3][2]; /* limits of the wheel, gas and brake, 0 for the full range */
};

extern struct ps2_jvs_config ps2_jvs_config;
NVRAM_HANDLER(ps2);

/* machine/ps2ipu.c */

UINT32 ps2_ipu_read(UINT32 address);
void ps2_ipu_write(UINT32 address, UINT32 data);
void ps2_ipu_dma_ready(void);
UINT32 ps2_ipu_receive(r5900_quad* data, UINT32 qwc, int from_memory, int tag);
void ps2_ipu_fifo_read(r5900_quad* data);
void ps2_ipu_init(void);
void ps2_ipu_reset(void);

/* machine/ps2vif.c */

UINT32 ps2_vif_read(UINT32 address);
void ps2_vif_write(UINT32 address, UINT32 data);
UINT32 ps2_vif_receive(int unit, r5900_quad* data, UINT32 qwc, int tag);
void ps2_vif_fifo_read(r5900_quad* data);
UINT32 ps2_gif_read(UINT32 address);
void ps2_gif_write(UINT32 address, UINT32 data);
UINT32 ps2_gif_path3(r5900_quad* data, UINT32 qwc, int from_memory, int tag);
void ps2_vif_init(void);
void ps2_vif_reset(void);

/**
 * Packet from the memory of the VU1. The address is in quadwords.
 */
void ps2_gif_path1(const r5900_quad* memory, UINT32 address);

/**
 * Complete the pending transfers of the path 3, if allowed. It's called also at the end
 * of the DMA of the VIF1, because after it nothing else can unmask the path.
 */
void ps2_gif_flush(void);

/**
 * Process the data of the path 3 when the VIF1 starts a microprogram. The VIF1 executes
 * all its chain in a single step, but some games start the two channels together, and
 * expect to have the data of the path 3 drawn before the ones of the VU1.
 */
extern int ps2_gif_parallel;

/**
 * The main CPU acknowledged the signal of the GS.
 */
void ps2_gif_signal(void);

/* machine/ps2vu.c, access from the EE in the 0x11000000 area */

UINT32 ps2_vu_read(UINT32 address);
void ps2_vu_write(UINT32 address, UINT32 data);
UINT8* ps2_vu_memory(UINT32 address);
void ps2_vu0_macro(struct r5900_state* state, UINT32 op);
int ps2_vu0_condition(void);

/**
 * The memory was directly changed.
 */
void ps2_vu_written(UINT32 address, UINT32 size);

extern UINT32 ps2_vu_fbrst;

/* vidhrdw/ps2gs.c */

void ps2_gs_init(void);
void ps2_gs_reset(void);
void ps2_gs_vblank_start(void);
UINT32 ps2_gs_read(UINT32 address);
void ps2_gs_write(UINT32 address, UINT32 data);
void ps2_gs_write64(UINT32 address, UINT64 data);
void ps2_gs_set_crt(int interlace, int mode, int frame);
UINT32 ps2_gs_line_rate(void);

enum {
	GS_REG_PRIM = 0x00,
	GS_REG_RGBAQ = 0x01,
	GS_REG_ST = 0x02,
	GS_REG_UV = 0x03,
	GS_REG_XYZF2 = 0x04,
	GS_REG_XYZ2 = 0x05,
	GS_REG_TEX0_1 = 0x06,
	GS_REG_CLAMP_1 = 0x08,
	GS_REG_FOG = 0x0a,
	GS_REG_XYZF3 = 0x0c,
	GS_REG_XYZ3 = 0x0d,
	GS_REG_TEX1_1 = 0x14,
	GS_REG_TEX2_1 = 0x16,
	GS_REG_XYOFFSET_1 = 0x18,
	GS_REG_PRMODECONT = 0x1a,
	GS_REG_PRMODE = 0x1b,
	GS_REG_TEXCLUT = 0x1c,
	GS_REG_SCANMSK = 0x22,
	GS_REG_MIPTBP1_1 = 0x34,
	GS_REG_MIPTBP2_1 = 0x36,
	GS_REG_TEXA = 0x3b,
	GS_REG_FOGCOL = 0x3d,
	GS_REG_TEXFLUSH = 0x3f,
	GS_REG_SCISSOR_1 = 0x40,
	GS_REG_ALPHA_1 = 0x42,
	GS_REG_DIMX = 0x44,
	GS_REG_DTHE = 0x45,
	GS_REG_COLCLAMP = 0x46,
	GS_REG_TEST_1 = 0x47,
	GS_REG_PABE = 0x49,
	GS_REG_FBA_1 = 0x4a,
	GS_REG_FRAME_1 = 0x4c,
	GS_REG_ZBUF_1 = 0x4e,
	GS_REG_BITBLTBUF = 0x50,
	GS_REG_TRXPOS = 0x51,
	GS_REG_TRXREG = 0x52,
	GS_REG_TRXDIR = 0x53,
	GS_REG_HWREG = 0x54,
	GS_REG_SIGNAL = 0x60,
	GS_REG_FINISH = 0x61,
	GS_REG_LABEL = 0x62
};

/**
 * Write a drawing register.
 */
void ps2_gs_register(UINT32 index, UINT64 data);

/**
 * Data of the transfers started with the TRXDIR register.
 */
void ps2_gs_image_write(const r5900_quad* data, UINT32 qwc);
void ps2_gs_image_read(r5900_quad* data, UINT32 qwc);

/**
 * If the last SIGNAL event was not acknowledged by the main CPU.
 */
int ps2_gs_signal_pending(void);

#define PS2_GS_CROSSHAIR_MAX 0x400 /* size of the screen */

struct ps2_gs_crosshair {
	int enable[2];
	int x[2];
	int y[2];
};

/*
 * Some games move the image of a line in one of the two fields, also in the modes that
 * already have all the lines. If set, this movement is ignored.
 */
extern int ps2_gs_field_align;

void ps2_gs_start(void);
void ps2_gs_update(mame_bitmap* bitmap, const rectangle* cliprect, const struct ps2_gs_crosshair* crosshair);

/* machine/ps2kern.c */

void ps2_kernel_init(void);
void ps2_kernel_reset(void);
void ps2_kernel_syscall(struct r5900_state* state);
void ps2_kernel_interrupt(struct r5900_state* state);
void ps2_kernel_eret(struct r5900_state* state);
void ps2_kernel_vblank_flag(void);

/**
 * Log the state of the threads, for debugging.
 */
void ps2_kernel_log(void);

/* change of the code of an executable, done only if the old word matches */
struct ps2_patch {
	UINT32 address;
	UINT32 old_data;
	UINT32 new_data;
};

extern const struct ps2_patch* ps2_kernel_patch; /* terminated by a null address, or 0 */

/**
 * Load the segments of an executable. Return the entry point, or 0 on error.
 */
UINT32 ps2_kernel_load(const UINT8* data, UINT32 size);

/**
 * Load an executable and start it.
 * The arguments are separated by a zero, and terminated by two.
 */
int ps2_kernel_boot(const char* path, const char* arguments);

/* machine/ps2mc.c */

/**
 * File of a memory card. The files of the dongles are read only.
 */
struct ps2_mc_file {
	char name[33];
	UINT32 mode;
	UINT32 size;
	UINT32 cluster;
	UINT8 created[8];
	UINT8 modified[8];
};

#define PS2_MC_MODE_FILE 0x0010
#define PS2_MC_MODE_DIR 0x0020
#define PS2_MC_MODE_EXISTS 0x8000

int ps2_mc_init(const UINT8* image, UINT32 size);
int ps2_mc_find(const char* path, struct ps2_mc_file* file);

/**
 * Get the entry of the root directory in the specified position.
 */
int ps2_mc_entry(UINT32 index, struct ps2_mc_file* file);
UINT32 ps2_mc_read(const struct ps2_mc_file* file, UINT32 offset, void* data, UINT32 size);

#endif /* _PS2_H */

