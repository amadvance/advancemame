// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 IOP, the CPU for the peripherals, and its system in C.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate the PlayStation 2 hardware of the Namco System 246.
 */

#ifndef _PS2IOP_H
#define _PS2IOP_H

#include "ps2.h"
#include "cpu/mips/psx.h"

#define PS2_IOP_CLOCK 36864000
#define PS2_IOP_CPI 2 /* average cycles for each instruction */
#define PS2_IOP_TIME(cycles) (TIME_IN_SEC(1) * (cycles) / PS2_IOP_CLOCK)
#define PS2_IOP_SPR_SIZE 0x400

enum {
	PS2_IOP_INT_VBLANK = 0x00,
	PS2_IOP_INT_TIMER0 = 0x04,
	PS2_IOP_INT_SPU = 0x09,
	PS2_IOP_INT_VBLANK_END = 0x0b,
	PS2_IOP_INT_TIMER3 = 0x0e,
	PS2_IOP_INT_ILINK = 0x18,
	PS2_IOP_INT_DMA = 0x20, /* first channel */
	PS2_IOP_INT_KERNEL = 0x3f, /* not existing, used to enter in the kernel */
	PS2_IOP_INT_MAX = 0x40
};

#define PS2_IOP_DMA_SPU0 4
#define PS2_IOP_DMA_SPU1 7

/* error codes of the kernel */
#define IOP_ERROR (-1)
#define IOP_ERROR_ILLEGAL_INTRCODE (-101)
#define IOP_ERROR_CPUDI (-102)
#define IOP_ERROR_INTRDISABLE (-103)
#define IOP_ERROR_FOUND_HANDLER (-104)
#define IOP_ERROR_NOTFOUND_HANDLER (-105)
#define IOP_ERROR_NO_TIMER (-150)
#define IOP_ERROR_ILLEGAL_TIMERID (-151)
#define IOP_ERROR_UNKNOWN_MODULE (-202)
#define IOP_ERROR_NO_MEMORY (-400)
#define IOP_ERROR_ILLEGAL_ENTRY (-402)
#define IOP_ERROR_ILLEGAL_PRIORITY (-403)
#define IOP_ERROR_ILLEGAL_THID (-406)
#define IOP_ERROR_UNKNOWN_THID (-407)
#define IOP_ERROR_UNKNOWN_SEMAID (-408)
#define IOP_ERROR_UNKNOWN_EVFID (-409)
#define IOP_ERROR_UNKNOWN_MBXID (-410)
#define IOP_ERROR_UNKNOWN_VPLID (-411)
#define IOP_ERROR_UNKNOWN_FPLID (-412)
#define IOP_ERROR_NOT_DORMANT (-414)
#define IOP_ERROR_NOT_WAIT (-416)
#define IOP_ERROR_RELEASE_WAIT (-418)
#define IOP_ERROR_SEMA_ZERO (-419)
#define IOP_ERROR_SEMA_OVF (-420)
#define IOP_ERROR_EVF_CONDITION (-421)
#define IOP_ERROR_EVF_ILLEGAL_PAT (-423)
#define IOP_ERROR_MBX_NOMSG (-424)
#define IOP_ERROR_WAIT_DELETE (-425)
#define IOP_ERROR_ILLEGAL_MEMBLOCK (-426)

/* registers of the running program, for the libraries in C */
extern UINT32* ps2_iop_r;

#define IOP_V0 ps2_iop_r[2]
#define IOP_A0 ps2_iop_r[4]
#define IOP_A1 ps2_iop_r[5]
#define IOP_A2 ps2_iop_r[6]
#define IOP_A3 ps2_iop_r[7]
#define IOP_S0 ps2_iop_r[16]
#define IOP_S1 ps2_iop_r[17]
#define IOP_S2 ps2_iop_r[18]
#define IOP_GP ps2_iop_r[28]
#define IOP_SP ps2_iop_r[29]
#define IOP_FP ps2_iop_r[30]
#define IOP_RA ps2_iop_r[31]

/* machine/ps2iop.c */

/**
 * Get the host pointer of an address of the IOP, in the main memory or in the
 * scratchpad.
 */
void* ps2_iop_ptr(UINT32 address);
#define IOP32(address) (*(UINT32*)ps2_iop_ptr(address))
#define IOPSTR(address) ((char*)ps2_iop_ptr(address))

READ32_HANDLER(ps2_iop_io_r);
WRITE32_HANDLER(ps2_iop_io_w);
READ32_HANDLER(ps2_iop_ilink_r);
WRITE32_HANDLER(ps2_iop_ilink_w);
UINT32 ps2_iop_read32(UINT32 address);
void ps2_iop_write32(UINT32 address, UINT32 data);

UINT64 ps2_iop_cycles(void);
void ps2_iop_intc_assert(int line);
UINT64 ps2_iop_intc_pending(void);
void ps2_iop_intc_ack(int line);
int ps2_iop_intc_enable(int line, int enable);

void ps2_iop_init(void* spr);
void ps2_iop_reset(void);
void ps2_iop_vblank_start(void);
void ps2_iop_vblank_end(void);

/* machine/ps2iopk.c */

typedef void (*ps2_iop_library)(UINT32 function);

/**
 * If the libraries in C are running.
 */
extern int ps2_iop_in_kernel;

void ps2_iop_kernel_init(void);
void ps2_iop_kernel_reset(void);
void ps2_iop_kernel_log(void);

/**
 * Reset the system after a request of the EE. The version is the one of the
 * image with the system modules.
 */
void ps2_iop_kernel_reboot(UINT32 version);
UINT32 ps2_iop_version(void);

UINT32 ps2_iop_alloc(UINT32 size);
UINT32 ps2_iop_alloc_flags(UINT32 size, UINT32 flags, UINT32 address);
int ps2_iop_free(UINT32 address);
UINT32 ps2_iop_memory_size(void);
UINT32 ps2_iop_memory_free(int total);

/**
 * Call a function of the IOP from a thread with high priority.
 */
void ps2_iop_call(UINT32 address, UINT32 a0, UINT32 a1, UINT32 a2, UINT32 a3);

/**
 * Same as ps2_iop_call(), with a delay in cycles, and with a function in C
 * called at the end, with the return value.
 */
enum { IOP_DONE_NONE, IOP_DONE_SIF_COMMAND, IOP_DONE_MAX };
void ps2_iop_call_delay(UINT32 address, UINT32 a0, UINT32 a1, UINT32 a2, UINT32 a3, UINT32 delay, int done);

void ps2_iop_wakeup(UINT32 thread);
void ps2_iop_sleep(void);
void ps2_iop_delay(UINT32 cycles);

/**
 * Suspend the current thread, until the call of ps2_iop_block_end() with the
 * same object.
 */
void ps2_iop_block(UINT32 object);
void ps2_iop_block_end(UINT32 object, UINT32 result);
UINT32 ps2_iop_thread(void);

/**
 * Jump to a function, that returns to the caller of the library.
 */
void ps2_iop_jump(UINT32 address);

/**
 * Jump to a function, and call a trap when it returns.
 */
enum { IOP_TRAP_RPC_LOOP = 0x20, IOP_TRAP_RPC_LOOP_END, IOP_TRAP_RPC_EXEC_END, IOP_TRAP_SIF_LAST = 0x2f };
UINT32 ps2_iop_trap(int trap);

int ps2_iop_module_load(const char* path);
int ps2_iop_module_load_memory(UINT32 address, UINT32 target);

/**
 * Start a module. If local, the current thread waits for its end, otherwise
 * the answer is sent to the EE. Return 1 if it's already completed.
 */
int ps2_iop_module_start(int id, const char* path, const char* arguments, UINT32 size, int local, UINT32 result);
int ps2_iop_module_stop(int id, int local);
int ps2_iop_module_unload(int id);
int ps2_iop_module_find(const char* name);

/* machine/ps2sif.c */

void ps2_iop_lib_sifman(UINT32 function);
void ps2_iop_lib_sifcmd(UINT32 function);
void ps2_sif_trap(int trap);
void ps2_sif_command_done(void);
void ps2_sif_reboot(void);

/**
 * Remote procedure in C.
 *
 * \return 1 if completed, 0 if the answer is sent later with ps2_sif_reply().
 */
typedef int (*ps2_sif_server)(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size);

void ps2_sif_register(UINT32 id, ps2_sif_server server);
void ps2_sif_reply(UINT32 id, const void* data);

/**
 * Send a packet to the EE, starting with the header of the command.
 */
void ps2_sif_send(const void* packet, UINT32 size);

/* machine/ps2io.c */

void ps2_io_init(void);
void ps2_io_reset(void);
void ps2_io_reboot(void);
void ps2_io_vblank(void);
void ps2_iop_lib_ioman(UINT32 function);
void ps2_iop_lib_cdvdman(UINT32 function);
void ps2_iop_lib_accdvd(UINT32 function);
void ps2_iop_lib_acata(UINT32 function);
void ps2_iop_lib_acram(UINT32 function);
void ps2_iop_lib_acuart(UINT32 function);

int ps2_io_open(const char* path, UINT32 flags);
int ps2_io_close(int fd);
int ps2_io_read(int fd, void* data, UINT32 size);
INT64 ps2_io_seek(int fd, INT64 offset, int whence);
UINT32 ps2_io_size(int fd);

/* machine/ps2jvs.c */

void ps2_jvs_init(void);
void ps2_jvs_reset(void);
void ps2_jvs_vblank(void);

/**
 * Process the commands of the EE for the arcade board. Return 0 if unknown.
 */
int ps2_jvs_command(const UINT32* packet);

/**
 * Read or write the additional memory of the arcade board.
 */
void ps2_ext_ram(UINT32 address, void* data, UINT32 size, int write);

/* sndhrdw/ps2spu.c */

extern struct CustomSound_interface ps2_spu_interface;

READ32_HANDLER(ps2_spu_r);
WRITE32_HANDLER(ps2_spu_w);
void ps2_spu_reset(void);

/**
 * If the DMA has to feed the memory input of a core.
 */
int ps2_spu_dma_input(int n);

/**
 * Transfer with the memory of the sound.
 */
void ps2_spu_dma(int n, UINT8* data, UINT32 size, int write);

/**
 * Get the next block of the memory input of a core. Return 0 if not available.
 */
int ps2_iop_dma_spu_read(int n, void* data, UINT32 size);

#endif /* _PS2IOP_H */

