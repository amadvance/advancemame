// license:BSD-3-Clause
// copyright-holders:R. Belmont, Andrea Mazzoleni
/*
 * Portable Hitachi SH-4 (SH7750 family) emulator
 *
 * By R. Belmont, based on sh2.c by Juergen Buchmueller, Mariusz Wojcieszek,
 *    Olivier Galibert, Sylvain Glaize, and James Forshaw.
 *
 * TODO: FPU
 *       DMA
 *       on-board peripherals
 *
 * DONE: boot/reset setup
 *       64-bit data bus
 *       banked registers
 *       additional registers for supervisor mode
 *       FPU status and data registers
 *       state save for the new registers
 *       interrupts
 *       store queues
 */

/*
 * Differences from MAME:
 * The SH7091 interpreter is adapted from MAME 0.162 to the 0.106 C CPU,
 * memory, timer and debugger interfaces. Internal register handlers use
 * the legacy active-low mem_mask convention. The SH-3, big-endian SH-4
 * and device configuration code are omitted.
 * The SLJIT recompiler in sh4jit.c is not in MAME. It does not check the
 * code it runs against RAM. It flushes its translations when the software
 * invalidates the instruction cache writing CCR with ICI, as the NAOMI and
 * Atomiswave BIOS do before they jump to the game they loaded. Code written
 * without that invalidation, legal when the instruction cache is off, runs
 * stale. With SH4_JIT_IGNORE_GAME_ICI the invalidations of the code in the
 * game RAM are ignored, for the games that invalidate without new code.
 * The SCI transmit-ready status is modeled without a serial line connection.
 * LDTLB and store queue remapping support the audio transfers of Smashing
 * Drive. The operand cache RAM mapping follows CCR.OIX.
 * Each SH-4 CPU has its own recompiler cache so the two processors on the
 * Gaelco boards can run different code at the same virtual address.
 * The internal registers and the operand cache RAM are kept outside the
 * CPU context, so switching between two SH-4 CPUs copies only a few KB.
 * The corner cases of the FPU are the ones of the current MAME: divisions
 * by zero and roots of negatives give infinities and NaN, FTRC saturates,
 * and FSTS, FLDS, FLDI0 and FLDI1 pick the right half of a double. The
 * rounding mode is always the nearest, and FSRRA, FSCA, FIPR and FTRV use
 * the arithmetic of the host instead of the bit exact one.
 * Toukon Retsuden 4 depends on the last bit of the rotations, and with
 * SH4_JIT_TOUKON4_EXACT_FPU the rounding mode is the one of FPSCR, and FSCA
 * and FTRV are bit exact, except in the loops that project the vertices. It
 * is not for all the games because the exact FTRV is slow.
 * FTRC and FLOAT in double precision ignore the low bit of the register,
 * instead of stopping the emulation. The interrupt handlers of Planet
 * Harriers use them in single precision, but without clearing the bit PR
 * if the interrupted code was dividing two integers.
 * The drivers can skip the loops that wait for a change of a shared memory,
 * with sh4_skip_poll().
 * The save states discard the recompiled code when they are loaded.
 */

#include <math.h>
#include <fenv.h>
#include "driver.h"
#include "debugger.h"
#include "state.h"
#include "sljit_mame.h"
#include "sh4.h"
#include "../sh3/sh4regs.h"
#include "../sh3/sh4dmac.h"

#define SH4_INTERNAL_SIZE 16384
#define SH4_OCRAM_SIZE 0x2000

static struct sh4_state {
	UINT32 ppc;
	UINT32 pc;
	UINT32 spc;
	UINT32 pr;
	UINT32 sr;
	UINT32 ssr;
	UINT32 gbr;
	UINT32 vbr;
	UINT32 mach;
	UINT32 macl;
	UINT32 r[16];
	UINT32 rbnk[2][8];
	UINT32 sgr;
	UINT32 fr[16];
	UINT32 xf[16];
	UINT32 ea;
	UINT32 delay;
	UINT32 cpu_off;
	UINT32 pending_irq;
	UINT32 test_irq;
	UINT32 fpscr;
	UINT32 fpul;
	UINT32 dbr;

	UINT32 exception_priority[128];
	int exception_requesting[128];

	INT8 irq_line_state[17];

	/*
	 * The internal registers and the operand cache RAM are allocated per CPU
	 * outside the state: the legacy interface copies the whole state on each
	 * switch between two SH-4 CPUs, and these 72 KB dominated that copy.
	 */
	UINT32* m;

	/* timer regs handled manually for reuse */
	UINT32 SH4_TSTR;
	UINT32 SH4_TCNT0;
	UINT32 SH4_TCNT1;
	UINT32 SH4_TCNT2;
	UINT32 SH4_TCR0;
	UINT32 SH4_TCR1;
	UINT32 SH4_TCR2;
	UINT32 SH4_TCOR0;
	UINT32 SH4_TCOR1;
	UINT32 SH4_TCOR2;
	UINT32 SH4_TOCR;
	UINT32 SH4_TCPR2;

	/* INTC regs */
	UINT32 SH4_IPRA;

	UINT32 SH4_IPRC;

	/* DMAC regs */
	UINT32 SH4_SAR0;
	UINT32 SH4_SAR1;
	UINT32 SH4_SAR2;
	UINT32 SH4_SAR3;

	UINT32 SH4_DAR0;
	UINT32 SH4_DAR1;
	UINT32 SH4_DAR2;
	UINT32 SH4_DAR3;

	UINT32 SH4_CHCR0;
	UINT32 SH4_CHCR1;
	UINT32 SH4_CHCR2;
	UINT32 SH4_CHCR3;

	UINT32 SH4_DMATCR0;
	UINT32 SH4_DMATCR1;
	UINT32 SH4_DMATCR2;
	UINT32 SH4_DMATCR3;

	UINT32 SH4_DMAOR;

	INT8 nmi_line_state;

	UINT8 sleep_mode;

	int irln;
	int internal_irq_level;
	int internal_irq_vector;

	mame_timer* dma_timer[4];
	mame_timer* rtc_timer;
	mame_timer* timer[3];
	mame_timer* scif_timer;
	mame_timer* scif_break_timer;
	const struct sh4_scif_pipe* scif_pipe;
	UINT8 scif_tx[16];
	UINT8 scif_rx[16];
	UINT8 scif_tx_count;
	UINT8 scif_rx_count;
	UINT8 scif_transmitting;
	UINT8 scif_break;
	UINT32 scif_status_last_read;
	double refresh_anchor; /* when RTCNT had its value, plus the counts already applied */
	int dma_timer_active[4];
	UINT32 dma_source[4];
	UINT32 dma_destination[4];
	UINT32 dma_count[4];
	int dma_wordsize[4];
	int dma_source_increment[4];
	int dma_destination_increment[4];
	int dma_mode[4];

	int sh4_icount;
	UINT8* fastram;
	UINT32 fastram_start;
	UINT32 fastram_end;
	UINT32 fastram_mirror;
	unsigned jit_flags;
	int is_slave;
	int cpu_clock;
	int bus_clock;
	int pm_clock;
	int fpu_sz;
	int fpu_pr;
	int ioport16_pullup;
	int ioport16_direction;
	int ioport4_pullup;
	int ioport4_direction;

	UINT64* ocram;

	/* Only the store queue address translation is emulated. */
	UINT32 sh4_tlb_address[64];
	UINT32 sh4_tlb_data[64];
	UINT8 sh4_mmu_enabled;

	int cpu_type;
	int cpunum;
	int (*irq_callback)(int line);
} sh4;

#define LOG(x) do { if (0) logerror x; } while (0)

#define EXPPRI(pl, po, p, n) (((4 - (pl)) << 24) | ((15 - (po)) << 16) | ((p) << 8) | (255 - (n)))
#define NMIPRI() EXPPRI(3, 0, 16, SH4_INTC_NMI)
#define INTPRI(p, n) EXPPRI(4, 2, p, n)

#define FP_RS(r) sh4.fr[(r)] /* binary representation of single precision floating point register r */
#define FP_RFS(r) *((float*)(sh4.fr + (r))) /* single precision floating point register r */
#define FP_RFD(r) *((double*)(sh4.fr + (r))) /* double precision floating point register r */
#define FP_XS(r) sh4.xf[(r)] /* binary representation of extended single precision floating point register r */
#define FP_XFS(r) *((float*)(sh4.xf + (r))) /* single precision extended floating point register r */
#define FP_XFD(r) *((double*)(sh4.xf + (r))) /* double precision extended floating point register r */
#ifdef LSB_FIRST
#define FP_RS2(r) sh4.fr[(r) ^ sh4.fpu_pr]
#define FP_RFS2(r) *((float*)(sh4.fr + ((r) ^ sh4.fpu_pr)))
#define FP_XS2(r) sh4.xf[(r) ^ sh4.fpu_pr]
#define FP_XFS2(r) *((float*)(sh4.xf + ((r) ^ sh4.fpu_pr)))
#endif

enum {
	ICF  = 0x00800000,
	OCFA = 0x00080000,
	OCFB = 0x00040000,
	OVF  = 0x00020000
};

/* Bits in SR */
#define T 0x00000001
#define S 0x00000002
#define I 0x000000f0
#define Q 0x00000100
#define M 0x00000200
#define FD 0x00008000
#define BL 0x10000000
#define sRB 0x20000000
#define MD 0x40000000

/* 29 bits */
#define AM 0x1fffffff

#define FLAGS (MD | sRB | BL | FD | M | Q | I | S | T)

/* Bits in FPSCR */
#define RM 0x00000003
#define DN 0x00040000
#define PR 0x00080000
#define SZ 0x00100000
#define FR 0x00200000

#define Rn ((opcode >> 8) & 15)
#define Rm ((opcode >> 4) & 15)

static void sh4_change_register_bank(int to);
static void sh4_swap_fp_registers();
static void sh4_swap_fp_couples();
static void sh4_syncronize_register_bank(int to);
static void sh4_default_exception_priorities();
static void sh4_exception_recompute();
static void sh4_exception_request(int exception);
static void sh4_exception_unrequest(int exception);
static void sh4_exception_checkunrequest(int exception);
static void sh4_exception(const char* message, int exception);
static void sh4_rtc_timer_callback(int param);
static void sh4_dmac_nmi();
static void sh4_handler_ipra_w(UINT32 data, UINT32 mem_mask);
static void sh4_internal_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static UINT32 sh4_internal_r(offs_t offset, UINT32 mem_mask);
static void sh4_set_irln(int value);
static void sh4_jit_invalidate_all(void);
static void execute_set_input(int irqline, int state);
static UINT32 sh4_getsqremap(UINT32 address);
static UINT64 sh4_tlb_r(offs_t offset, UINT64 mem_mask);
static void sh4_tlb_w(offs_t offset, UINT64 data, UINT64 mem_mask);
static void sh4_timer_recompute(int which);
static void sh4_timer_callback(int param);
static UINT32 sh4_handle_tcnt0_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcnt1_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcnt2_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcor0_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcor1_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcor2_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcr0_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcr1_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcr2_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tstr_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tocr_addr_r(UINT32 mem_mask);
static UINT32 sh4_handle_tcpr2_addr_r(UINT32 mem_mask);
static void sh4_handle_tstr_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcr0_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcr1_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcr2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcor0_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcor1_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcor2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcnt0_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcnt1_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcnt2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tocr_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_tcpr2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_dmac_callback(int param);
static int sh4_dma_transfer(int channel, int timermode, UINT32 chcr, UINT32* sar, UINT32* dar, UINT32* dmatcr);
static int sh4_dma_transfer_device(int channel, UINT32 chcr, UINT32* sar, UINT32* dar, UINT32* dmatcr);
static void sh4_dmac_check(int channel);
static int sh4_do_dma_data(struct sh4_device_dma* s);
static void sh4_do_dma_ddt(struct sh4_ddt_dma* s);
static void sh4_handle_sar0_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_sar1_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_sar2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_sar3_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dar0_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dar1_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dar2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dar3_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dmatcr0_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dmatcr1_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dmatcr2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dmatcr3_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_chcr0_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_chcr1_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_chcr2_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_chcr3_addr_w(UINT32 data, UINT32 mem_mask);
static void sh4_handle_dmaor_addr_w(UINT32 data, UINT32 mem_mask);

static inline void sh4_check_pending_irq(const char* message) /* look for highest priority active exception and handle it */
{
	int a, irq, z;

	irq = 0;
	z = -1;
	for (a = 0; a <= SH4_INTC_ROVI; a++) {
		if (sh4.exception_requesting[a]) {
			if ((int)sh4.exception_priority[a] > z) {
				z = sh4.exception_priority[a];
				irq = a;
			}
		}
	}
	if (z >= 0) {
		sh4_exception(message, irq);
	}
}
static UINT32 sh4_handle_sar0_addr_r(UINT32 mem_mask) { return sh4.SH4_SAR0; }
static UINT32 sh4_handle_sar1_addr_r(UINT32 mem_mask) { return sh4.SH4_SAR1; }
static UINT32 sh4_handle_sar2_addr_r(UINT32 mem_mask) { return sh4.SH4_SAR2; }
static UINT32 sh4_handle_sar3_addr_r(UINT32 mem_mask) { return sh4.SH4_SAR3; }
static UINT32 sh4_handle_dar0_addr_r(UINT32 mem_mask) { return sh4.SH4_DAR0; }
static UINT32 sh4_handle_dar1_addr_r(UINT32 mem_mask) { return sh4.SH4_DAR1; }
static UINT32 sh4_handle_dar2_addr_r(UINT32 mem_mask) { return sh4.SH4_DAR2; }
static UINT32 sh4_handle_dar3_addr_r(UINT32 mem_mask) { return sh4.SH4_DAR3; }
static UINT32 sh4_handle_dmatcr0_addr_r(UINT32 mem_mask) { return sh4.SH4_DMATCR0; }
static UINT32 sh4_handle_dmatcr1_addr_r(UINT32 mem_mask) { return sh4.SH4_DMATCR1; }
static UINT32 sh4_handle_dmatcr2_addr_r(UINT32 mem_mask) { return sh4.SH4_DMATCR2; }
static UINT32 sh4_handle_dmatcr3_addr_r(UINT32 mem_mask) { return sh4.SH4_DMATCR3; }
static UINT32 sh4_handle_chcr0_addr_r(UINT32 mem_mask) { return sh4.SH4_CHCR0; }
static UINT32 sh4_handle_chcr1_addr_r(UINT32 mem_mask) { return sh4.SH4_CHCR1; }
static UINT32 sh4_handle_chcr2_addr_r(UINT32 mem_mask) { return sh4.SH4_CHCR2; }
static UINT32 sh4_handle_chcr3_addr_r(UINT32 mem_mask) { return sh4.SH4_CHCR3; }
static UINT32 sh4_handle_dmaor_addr_r(UINT32 mem_mask) { return sh4.SH4_DMAOR; }

/**
 * Timer callbacks can run while the scheduler has another CPU selected.
 */
static void sh4_adjust_timer(mame_timer* timer, double duration, unsigned channel)
{
	timer_adjust(timer, duration, (sh4.cpunum << 2) | channel, TIME_NEVER);
}

static void sh4_dispatch_timer(int param, void (*callback)(int))
{
	cpuintrf_push_context(param >> 2);
	callback(param & 3);
	cpuintrf_pop_context();
}

static void sh4_tmu_timer(int param)
{
	sh4_dispatch_timer(param, sh4_timer_callback);
}

static void sh4_dma_timer(int param)
{
	sh4_dispatch_timer(param, sh4_dmac_callback);
}

static void sh4_rtc_timer(int param)
{
	sh4_dispatch_timer(param, sh4_rtc_timer_callback);
}

static void sh4_scif_timer_callback(int param);

static void sh4_scif_timer(int param)
{
	sh4_dispatch_timer(param, sh4_scif_timer_callback);
}

#include "sh4tmu.c"
#include "sh4dmac.c"
#include "sh4fpu.c"
#include "sh4scif.c"
#include "sh4comn.c"

static inline offs_t sh4_bus_address(offs_t address)
{
	return address < 0xe0000000 ? address & AM : address;
}

static inline UINT8* sh4_ram_address(offs_t address)
{
	address &= ~sh4.fastram_mirror;
	if (sh4.fastram && address >= sh4.fastram_start && address <= sh4.fastram_end)
		return sh4.fastram + (address - sh4.fastram_start);
	return NULL;
}

static inline UINT8 RB(offs_t address)
{
	address = sh4_bus_address(address);
	UINT8* ram = sh4_ram_address(BYTE8_XOR_LE(address));
	if (ram)
		return *ram;
	return program_read_byte_64le(address);
}

static inline UINT16 RW(offs_t address)
{
	address = sh4_bus_address(address);
	UINT8* ram = sh4_ram_address(WORD2_XOR_LE(address & ~1));
	if (ram)
		return *(UINT16*)ram;
	return program_read_word_64le(address);
}

static inline UINT32 RL(offs_t address)
{
	address = sh4_bus_address(address);
	UINT8* ram = sh4_ram_address(DWORD_XOR_LE(address & ~3));
	if (ram)
		return *(UINT32*)ram;
	return program_read_dword_64le(address);
}

static inline void WB(offs_t address, UINT8 data)
{
	address = sh4_bus_address(address);
	UINT8* ram = sh4_ram_address(BYTE8_XOR_LE(address));
	if (ram)
		*ram = data;
	else
		program_write_byte_64le(address, data);
}

static inline void WW(offs_t address, UINT16 data)
{
	address = sh4_bus_address(address);
	UINT8* ram = sh4_ram_address(WORD2_XOR_LE(address & ~1));
	if (ram)
		*(UINT16*)ram = data;
	else
		program_write_word_64le(address, data);
}

static inline void WL(offs_t address, UINT32 data)
{
	address = sh4_bus_address(address);
	UINT8* ram = sh4_ram_address(DWORD_XOR_LE(address & ~3));
	if (ram)
		*(UINT32*)ram = data;
	else
		program_write_dword_64le(address, data);
}

static void TODO(UINT16 opcode)
{
	LOG(("SH4: unimplemented opcode %04X at %08X\n", opcode, sh4.ppc));
}

static READ64_HANDLER(sh4_p4_r)
{
	UINT64 result = 0;

	if ((UINT32)mem_mask != 0xffffffff)
		result = sh4_internal_r(offset * 2, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		result |= (UINT64)sh4_internal_r(offset * 2 + 1, mem_mask >> 32) << 32;
	return result;
}

static WRITE64_HANDLER(sh4_p4_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		sh4_internal_w(offset * 2, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		sh4_internal_w(offset * 2 + 1, data >> 32, mem_mask >> 32);
}

static unsigned sh4_ocram_index(offs_t offset)
{
	/* CCR.OIX selects the address bit used to distinguish the two 4 KB banks. */
	unsigned bank = BIT(sh4.m[CCR], 7) ? BIT(offset, 22) : BIT(offset, 10);
	return (bank << 9) | (offset & 0x1ff);
}

static READ64_HANDLER(sh4_ocram_r)
{
	return sh4.ocram[sh4_ocram_index(offset)];
}

static WRITE64_HANDLER(sh4_ocram_w)
{
	COMBINE_DATA(&sh4.ocram[sh4_ocram_index(offset)]);
}

static ADDRESS_MAP_START(sh4_internal_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x1c000000, 0x1fffffff) AM_READWRITE(sh4_ocram_r, sh4_ocram_w)
	AM_RANGE(0xe0000000, 0xe000003f) AM_RAM AM_MIRROR(0x03ffffc0)
	AM_RANGE(0xf6000000, 0xf7ffffff) AM_READWRITE(sh4_tlb_r, sh4_tlb_w)
	AM_RANGE(0xfe000000, 0xffffffff) AM_READWRITE(sh4_p4_r, sh4_p4_w)
ADDRESS_MAP_END

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 1100  1       -
 * ADD     Rm,Rn
 */
static inline void ADD(const UINT16 opcode)
{
	sh4.r[Rn] += sh4.r[Rm];
}

/**
 * Code                 cycles  t-bit
 * 0111 nnnn iiii iiii  1       -
 * ADD     #imm,Rn
 */
static inline void ADDI(const UINT16 opcode)
{
	sh4.r[Rn] += (INT32)(INT16)(INT8)(opcode & 0xff);
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 1110  1       carry
 * ADDC    Rm,Rn
 */
static inline void ADDC(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;
	UINT32 tmp0, tmp1;

	tmp1 = sh4.r[n] + sh4.r[m];
	tmp0 = sh4.r[n];
	sh4.r[n] = tmp1 + (sh4.sr & T);
	if (tmp0 > tmp1)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
	if (tmp1 > sh4.r[n])
		sh4.sr |= T;
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 1111  1       overflow
 * ADDV    Rm,Rn
 */
static inline void ADDV(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;
	INT32 dest, src, ans;

	if ((INT32)sh4.r[n] >= 0)
		dest = 0;
	else
		dest = 1;
	if ((INT32)sh4.r[m] >= 0)
		src = 0;
	else
		src = 1;
	src += dest;
	sh4.r[n] += sh4.r[m];
	if ((INT32)sh4.r[n] >= 0)
		ans = 0;
	else
		ans = 1;
	ans += dest;
	if (src == 0 || src == 2) {
		if (ans == 1)
			sh4.sr |= T;
		else
			sh4.sr &= ~T;
	} else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0010 nnnn mmmm 1001  1       -
 * AND     Rm,Rn
 */
static inline void AND(const UINT16 opcode)
{
	sh4.r[Rn] &= sh4.r[Rm];
}

/**
 * Code                 cycles  t-bit
 * 1100 1001 iiii iiii  1       -
 * AND     #imm,R0
 */
static inline void ANDI(const UINT16 opcode)
{
	sh4.r[0] &= (opcode & 0xff);
}

/**
 * Code                 cycles  t-bit
 * 1100 1101 iiii iiii  1       -
 * AND.B   #imm,@(R0,GBR)
 */
static inline void ANDM(const UINT16 opcode)
{
	UINT32 temp;

	sh4.ea = sh4.gbr + sh4.r[0];
	temp = (opcode & 0xff) & RB(sh4.ea);
	WB(sh4.ea, temp);
	sh4.sh4_icount -= 2;
}

/**
 * Code                 cycles  t-bit
 * 1000 1011 dddd dddd  3/1     -
 * BF      disp8
 */
static inline void BF(const UINT16 opcode)
{
	if ((sh4.sr & T) == 0) {
		INT32 disp = ((INT32)(opcode & 0xff) << 24) >> 24;
		sh4.pc = sh4.ea = sh4.pc + disp * 2 + 2;
		sh4.sh4_icount -= 2;
	}
}

/**
 * Code                 cycles  t-bit
 * 1000 1111 dddd dddd  3/1     -
 * BFS     disp8
 */
static inline void BFS(const UINT16 opcode)
{
	if ((sh4.sr & T) == 0) {
		INT32 disp = ((INT32)(opcode & 0xff) << 24) >> 24;
		sh4.delay = sh4.pc;
		sh4.pc = sh4.ea = sh4.pc + disp * 2 + 2;
		sh4.sh4_icount--;
	}
}

/**
 * Code                 cycles  t-bit
 * 1010 dddd dddd dddd  2       -
 * BRA     disp12
 */
static inline void BRA(const UINT16 opcode)
{
	INT32 disp = ((INT32)(opcode & 0xfff) << 20) >> 20;

	sh4.delay = sh4.pc;
	sh4.pc = sh4.ea = sh4.pc + disp * 2 + 2;
	sh4.sh4_icount--;
}

/**
 * Code                 cycles  t-bit
 * 0000 mmmm 0010 0011  2       -
 * BRAF    Rm
 */
static inline void BRAF(const UINT16 opcode)
{
	sh4.delay = sh4.pc;
	sh4.pc += sh4.r[Rn] + 2;
	sh4.sh4_icount--;
}

/**
 * Code                 cycles  t-bit
 * 1011 dddd dddd dddd  2       -
 * BSR     disp12
 */
static inline void BSR(const UINT16 opcode)
{
	INT32 disp = ((INT32)(opcode & 0xfff) << 20) >> 20;

	sh4.pr = sh4.pc + 2;
	sh4.delay = sh4.pc;
	sh4.pc = sh4.ea = sh4.pc + disp * 2 + 2;
	sh4.sh4_icount--;
}

/**
 * Code                 cycles  t-bit
 * 0000 mmmm 0000 0011  2       -
 * BSRF    Rm
 */
static inline void BSRF(const UINT16 opcode)
{
	sh4.pr = sh4.pc + 2;
	sh4.delay = sh4.pc;
	sh4.pc += sh4.r[Rn] + 2;
	sh4.sh4_icount--;
}

/**
 * Code                 cycles  t-bit
 * 1000 1001 dddd dddd  3/1     -
 * BT      disp8
 */
static inline void BT(const UINT16 opcode)
{
	if ((sh4.sr & T) != 0) {
		INT32 disp = ((INT32)(opcode & 0xff) << 24) >> 24;
		sh4.pc = sh4.ea = sh4.pc + disp * 2 + 2;
		sh4.sh4_icount -= 2;
	}
}

/**
 * Code                 cycles  t-bit
 * 1000 1101 dddd dddd  2/1     -
 * BTS     disp8
 */
static inline void BTS(const UINT16 opcode)
{
	if ((sh4.sr & T) != 0) {
		INT32 disp = ((INT32)(opcode & 0xff) << 24) >> 24;
		sh4.delay = sh4.pc;
		sh4.pc = sh4.ea = sh4.pc + disp * 2 + 2;
		sh4.sh4_icount--;
	}
}

/**
 * Code                 cycles  t-bit
 * 0000 0000 0010 1000  1       -
 * CLRMAC
 */
static inline void CLRMAC(const UINT16 opcode)
{
	sh4.mach = 0;
	sh4.macl = 0;
}

/**
 * Code                 cycles  t-bit
 * 0000 0000 0000 1000  1       -
 * CLRT
 */
static inline void CLRT(const UINT16 opcode)
{
	sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 0000  1       comparison result
 * CMP_EQ  Rm,Rn
 */
static inline void CMPEQ(const UINT16 opcode)
{
	if (sh4.r[Rn] == sh4.r[Rm])
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 0011  1       comparison result
 * CMP_GE  Rm,Rn
 */
static inline void CMPGE(const UINT16 opcode)
{
	if ((INT32)sh4.r[Rn] >= (INT32)sh4.r[Rm])
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 0111  1       comparison result
 * CMP_GT  Rm,Rn
 */
static inline void CMPGT(const UINT16 opcode)
{
	if ((INT32)sh4.r[Rn] > (INT32)sh4.r[Rm])
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 0110  1       comparison result
 * CMP_HI  Rm,Rn
 */
static inline void CMPHI(const UINT16 opcode)
{
	if ((UINT32)sh4.r[Rn] > (UINT32)sh4.r[Rm])
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 0010  1       comparison result
 * CMP_HS  Rm,Rn
 */
static inline void CMPHS(const UINT16 opcode)
{
	if ((UINT32)sh4.r[Rn] >= (UINT32)sh4.r[Rm])
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0100 nnnn 0001 0101  1       comparison result
 * CMP_PL  Rn
 */
static inline void CMPPL(const UINT16 opcode)
{
	if ((INT32)sh4.r[Rn] > 0)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0100 nnnn 0001 0001  1       comparison result
 * CMP_PZ  Rn
 */
static inline void CMPPZ(const UINT16 opcode)
{
	if ((INT32)sh4.r[Rn] >= 0)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 *  0010 nnnn mmmm 1100  1       comparison result
 * CMP_STR  Rm,Rn
 */
static inline void CMPSTR(const UINT16 opcode)
{
	UINT32 temp;
	INT32 HH, HL, LH, LL;
	temp = sh4.r[Rn] ^ sh4.r[Rm];
	HH = (temp >> 24) & 0xff;
	HL = (temp >> 16) & 0xff;
	LH = (temp >> 8) & 0xff;
	LL = temp & 0xff;
	if (HH && HL && LH && LL)
		sh4.sr &= ~T;
	else
		sh4.sr |= T;
}

/**
 * Code                 cycles  t-bit
 * 1000 1000 iiii iiii  1       comparison result
 * CMP/EQ #imm,R0
 */
static inline void CMPIM(const UINT16 opcode)
{
	UINT32 imm = (UINT32)(INT32)(INT16)(INT8)(opcode & 0xff);

	if (sh4.r[0] == imm)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0010 nnnn mmmm 0111  1       calculation result
 * DIV0S   Rm,Rn
 */
static inline void DIV0S(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if ((sh4.r[n] & 0x80000000) == 0)
		sh4.sr &= ~Q;
	else
		sh4.sr |= Q;
	if ((sh4.r[m] & 0x80000000) == 0)
		sh4.sr &= ~M;
	else
		sh4.sr |= M;
	if ((sh4.r[m] ^ sh4.r[n]) & 0x80000000)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * Code                 cycles  t-bit
 * 0000 0000 0001 1001  1       0
 * DIV0U
 */
static inline void DIV0U(const UINT16 opcode)
{
	sh4.sr &= ~(M | Q | T);
}

/**
 * Code                 cycles  t-bit
 * 0011 nnnn mmmm 0100  1       calculation result
 * DIV1 Rm,Rn
 */
static inline void DIV1(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 tmp0;
	UINT32 old_q;

	old_q = sh4.sr & Q;
	if (0x80000000 & sh4.r[n])
		sh4.sr |= Q;
	else
		sh4.sr &= ~Q;

	sh4.r[n] = (sh4.r[n] << 1) | (sh4.sr & T);

	if (!old_q) {
		if (!(sh4.sr & M)) {
			tmp0 = sh4.r[n];
			sh4.r[n] -= sh4.r[m];
			if (!(sh4.sr & Q))
				if (sh4.r[n] > tmp0)
					sh4.sr |= Q;
				else
					sh4.sr &= ~Q;
			else if (sh4.r[n] > tmp0)
				sh4.sr &= ~Q;
			else
				sh4.sr |= Q;
		} else {
			tmp0 = sh4.r[n];
			sh4.r[n] += sh4.r[m];
			if (!(sh4.sr & Q)) {
				if (sh4.r[n] < tmp0)
					sh4.sr &= ~Q;
				else
					sh4.sr |= Q;
			} else {
				if (sh4.r[n] < tmp0)
					sh4.sr |= Q;
				else
					sh4.sr &= ~Q;
			}
		}
	} else {
		if (!(sh4.sr & M)) {
			tmp0 = sh4.r[n];
			sh4.r[n] += sh4.r[m];
			if (!(sh4.sr & Q))
				if (sh4.r[n] < tmp0)
					sh4.sr |= Q;
				else
					sh4.sr &= ~Q;
			else if (sh4.r[n] < tmp0)
				sh4.sr &= ~Q;
			else
				sh4.sr |= Q;
		} else {
			tmp0 = sh4.r[n];
			sh4.r[n] -= sh4.r[m];
			if (!(sh4.sr & Q))
				if (sh4.r[n] > tmp0)
					sh4.sr &= ~Q;
				else
					sh4.sr |= Q;
			else if (sh4.r[n] > tmp0)
				sh4.sr |= Q;
			else
				sh4.sr &= ~Q;
		}
	}

	tmp0 = (sh4.sr & (Q | M));
	if ((!tmp0) || (tmp0 == 0x300)) /* if Q == M set T else clear T */
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * DMULS.L Rm,Rn
 */
static inline void DMULS(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 RnL, RnH, RmL, RmH, Res0, Res1, Res2;
	UINT32 temp0, temp1, temp2, temp3;
	INT32 tempm, tempn, fnLmL;

	tempn = (INT32)sh4.r[n];
	tempm = (INT32)sh4.r[m];
	if (tempn < 0)
		tempn = 0 - tempn;
	if (tempm < 0)
		tempm = 0 - tempm;
	if ((INT32)(sh4.r[n] ^ sh4.r[m]) < 0)
		fnLmL = -1;
	else
		fnLmL = 0;
	temp1 = (UINT32)tempn;
	temp2 = (UINT32)tempm;
	RnL = temp1 & 0x0000ffff;
	RnH = (temp1 >> 16) & 0x0000ffff;
	RmL = temp2 & 0x0000ffff;
	RmH = (temp2 >> 16) & 0x0000ffff;
	temp0 = RmL * RnL;
	temp1 = RmH * RnL;
	temp2 = RmL * RnH;
	temp3 = RmH * RnH;
	Res2 = 0;
	Res1 = temp1 + temp2;
	if (Res1 < temp1)
		Res2 += 0x00010000;
	temp1 = (Res1 << 16) & 0xffff0000;
	Res0 = temp0 + temp1;
	if (Res0 < temp0)
		Res2++;
	Res2 = Res2 + ((Res1 >> 16) & 0x0000ffff) + temp3;
	if (fnLmL < 0) {
		Res2 = ~Res2;
		if (Res0 == 0)
			Res2++;
		else
			Res0 = (~Res0) + 1;
	}
	sh4.mach = Res2;
	sh4.macl = Res0;
	sh4.sh4_icount--;
}

/**
 * DMULU.L Rm,Rn
 */
static inline void DMULU(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 RnL, RnH, RmL, RmH, Res0, Res1, Res2;
	UINT32 temp0, temp1, temp2, temp3;

	RnL = sh4.r[n] & 0x0000ffff;
	RnH = (sh4.r[n] >> 16) & 0x0000ffff;
	RmL = sh4.r[m] & 0x0000ffff;
	RmH = (sh4.r[m] >> 16) & 0x0000ffff;
	temp0 = RmL * RnL;
	temp1 = RmH * RnL;
	temp2 = RmL * RnH;
	temp3 = RmH * RnH;
	Res2 = 0;
	Res1 = temp1 + temp2;
	if (Res1 < temp1)
		Res2 += 0x00010000;
	temp1 = (Res1 << 16) & 0xffff0000;
	Res0 = temp0 + temp1;
	if (Res0 < temp0)
		Res2++;
	Res2 = Res2 + ((Res1 >> 16) & 0x0000ffff) + temp3;
	sh4.mach = Res2;
	sh4.macl = Res0;
	sh4.sh4_icount--;
}

/**
 * DT      Rn
 */
static inline void DT(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n]--;
	if (sh4.r[n] == 0)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * EXTS.B  Rm,Rn
 */
static inline void EXTSB(const UINT16 opcode)
{
	sh4.r[Rn] = ((INT32)sh4.r[Rm] << 24) >> 24;
}

/**
 * EXTS.W  Rm,Rn
 */
static inline void EXTSW(const UINT16 opcode)
{
	sh4.r[Rn] = ((INT32)sh4.r[Rm] << 16) >> 16;
}

/**
 * EXTU.B  Rm,Rn
 */
static inline void EXTUB(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.r[Rm] & 0x000000ff;
}

/**
 * EXTU.W  Rm,Rn
 */
static inline void EXTUW(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.r[Rm] & 0x0000ffff;
}

/**
 * JMP     @Rm
 */
static inline void JMP(const UINT16 opcode)
{
	sh4.delay = sh4.pc;
	sh4.pc = sh4.ea = sh4.r[Rn];
}

/**
 * JSR     @Rm
 */
static inline void JSR(const UINT16 opcode)
{
	sh4.delay = sh4.pc;
	sh4.pr = sh4.pc + 2;
	sh4.pc = sh4.ea = sh4.r[Rn];
	sh4.sh4_icount--;
}

/**
 * LDC     Rm,SR
 */
static inline void LDCSR(const UINT16 opcode)
{
	UINT32 reg;

	reg = sh4.r[Rn];
	if (Machine->debug_mode)
		sh4_syncronize_register_bank((sh4.sr & sRB) >> 29);
	if ((sh4.r[Rn] & sRB) != (sh4.sr & sRB))
		sh4_change_register_bank(sh4.r[Rn] & sRB ? 1 : 0);
	sh4.sr = reg & FLAGS;
	sh4_exception_recompute();
}

/**
 * LDC     Rm,GBR
 */
static inline void LDCGBR(const UINT16 opcode)
{
	sh4.gbr = sh4.r[Rn];
}

/**
 * LDC     Rm,VBR
 */
static inline void LDCVBR(const UINT16 opcode)
{
	sh4.vbr = sh4.r[Rn];
}

/**
 * LDC.L   @Rm+,SR
 */
static inline void LDCMSR(const UINT16 opcode)
{
	UINT32 old;

	old = sh4.sr;
	sh4.ea = sh4.r[Rn];
	sh4.sr = RL(sh4.ea) & FLAGS;
	if (Machine->debug_mode)
		sh4_syncronize_register_bank((old & sRB) >> 29);
	if ((old & sRB) != (sh4.sr & sRB))
		sh4_change_register_bank(sh4.sr & sRB ? 1 : 0);
	sh4.r[Rn] += 4;
	sh4.sh4_icount -= 2;
	sh4_exception_recompute();
}

/**
 * LDC.L   @Rm+,GBR
 */
static inline void LDCMGBR(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.gbr = RL(sh4.ea);
	sh4.r[Rn] += 4;
	sh4.sh4_icount -= 2;
}

/**
 * LDC.L   @Rm+,VBR
 */
static inline void LDCMVBR(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.vbr = RL(sh4.ea);
	sh4.r[Rn] += 4;
	sh4.sh4_icount -= 2;
}

/**
 * LDS     Rm,MACH
 */
static inline void LDSMACH(const UINT16 opcode)
{
	sh4.mach = sh4.r[Rn];
}

/**
 * LDS     Rm,MACL
 */
static inline void LDSMACL(const UINT16 opcode)
{
	sh4.macl = sh4.r[Rn];
}

/**
 * LDS     Rm,PR
 */
static inline void LDSPR(const UINT16 opcode)
{
	sh4.pr = sh4.r[Rn];
}

/**
 * LDS.L   @Rm+,MACH
 */
static inline void LDSMMACH(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.mach = RL(sh4.ea);
	sh4.r[Rn] += 4;
}

/**
 * LDS.L   @Rm+,MACL
 */
static inline void LDSMMACL(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.macl = RL(sh4.ea);
	sh4.r[Rn] += 4;
}

/**
 * LDS.L   @Rm+,PR
 */
static inline void LDSMPR(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.pr = RL(sh4.ea);
	sh4.r[Rn] += 4;
}

/**
 * MAC.L   @Rm+,@Rn+
 */
static inline void MAC_L(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 RnL, RnH, RmL, RmH, Res0, Res1, Res2;
	UINT32 temp0, temp1, temp2, temp3;
	INT32 tempm, tempn, fnLmL;

	tempn = (INT32)RL(sh4.r[n]);
	sh4.r[n] += 4;
	tempm = (INT32)RL(sh4.r[m]);
	sh4.r[m] += 4;
	if ((INT32)(tempn ^ tempm) < 0)
		fnLmL = -1;
	else
		fnLmL = 0;
	if (tempn < 0)
		tempn = 0 - tempn;
	if (tempm < 0)
		tempm = 0 - tempm;
	temp1 = (UINT32)tempn;
	temp2 = (UINT32)tempm;
	RnL = temp1 & 0x0000ffff;
	RnH = (temp1 >> 16) & 0x0000ffff;
	RmL = temp2 & 0x0000ffff;
	RmH = (temp2 >> 16) & 0x0000ffff;
	temp0 = RmL * RnL;
	temp1 = RmH * RnL;
	temp2 = RmL * RnH;
	temp3 = RmH * RnH;
	Res2 = 0;
	Res1 = temp1 + temp2;
	if (Res1 < temp1)
		Res2 += 0x00010000;
	temp1 = (Res1 << 16) & 0xffff0000;
	Res0 = temp0 + temp1;
	if (Res0 < temp0)
		Res2++;
	Res2 = Res2 + ((Res1 >> 16) & 0x0000ffff) + temp3;
	if (fnLmL < 0) {
		Res2 = ~Res2;
		if (Res0 == 0)
			Res2++;
		else
			Res0 = (~Res0) + 1;
	}
	if (sh4.sr & S) {
		Res0 = sh4.macl + Res0;
		if (sh4.macl > Res0)
			Res2++;
		Res2 += (sh4.mach & 0x0000ffff);
		if (((INT32)Res2 < 0) && (Res2 < 0xffff8000)) {
			Res2 = 0x00008000;
			Res0 = 0x00000000;
		} else if (((INT32)Res2 > 0) && (Res2 > 0x00007fff)) {
			Res2 = 0x00007fff;
			Res0 = 0xffffffff;
		}
		sh4.mach = Res2;
		sh4.macl = Res0;
	} else {
		Res0 = sh4.macl + Res0;
		if (sh4.macl > Res0)
			Res2++;
		Res2 += sh4.mach;
		sh4.mach = Res2;
		sh4.macl = Res0;
	}
	sh4.sh4_icount -= 2;
}

/**
 * MAC.W   @Rm+,@Rn+
 */
static inline void MAC_W(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	INT32 tempm, tempn, dest, src, ans;
	UINT32 templ;

	tempn = (INT32)RW(sh4.r[n]);
	sh4.r[n] += 2;
	tempm = (INT32)RW(sh4.r[m]);
	sh4.r[m] += 2;
	templ = sh4.macl;
	tempm = ((INT32)(short)tempn * (INT32)(short)tempm);
	if ((INT32)sh4.macl >= 0)
		dest = 0;
	else
		dest = 1;
	if ((INT32)tempm >= 0) {
		src = 0;
		tempn = 0;
	} else {
		src = 1;
		tempn = 0xffffffff;
	}
	src += dest;
	sh4.macl += tempm;
	if ((INT32)sh4.macl >= 0)
		ans = 0;
	else
		ans = 1;
	ans += dest;
	if (sh4.sr & S) {
		if (ans == 1) {
			if (src == 0)
				sh4.macl = 0x7fffffff;
			if (src == 2)
				sh4.macl = 0x80000000;
		}
	} else {
		sh4.mach += tempn;
		if (templ > sh4.macl)
			sh4.mach += 1;
	}
	sh4.sh4_icount -= 2;
}

/**
 * MOV     Rm,Rn
 */
static inline void MOV(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.r[Rm];
}

/**
 * MOV.B   Rm,@Rn
 */
static inline void MOVBS(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	WB(sh4.ea, sh4.r[Rm] & 0x000000ff);
}

/**
 * MOV.W   Rm,@Rn
 */
static inline void MOVWS(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	WW(sh4.ea, sh4.r[Rm] & 0x0000ffff);
}

/**
 * MOV.L   Rm,@Rn
 */
static inline void MOVLS(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	WL(sh4.ea, sh4.r[Rm]);
}

/**
 * MOV.B   @Rm,Rn
 */
static inline void MOVBL(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rm];
	sh4.r[Rn] = (UINT32)(INT32)(INT16)(INT8)RB(sh4.ea);
}

/**
 * MOV.W   @Rm,Rn
 */
static inline void MOVWL(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rm];
	sh4.r[Rn] = (UINT32)(INT32)(INT16)RW(sh4.ea);
}

/**
 * MOV.L   @Rm,Rn
 */
static inline void MOVLL(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rm];
	sh4.r[Rn] = RL(sh4.ea);
}

/**
 * MOV.B   Rm,@-Rn
 */
static inline void MOVBM(const UINT16 opcode)
{
	UINT32 data = sh4.r[Rm] & 0x000000ff;

	sh4.r[Rn] -= 1;
	WB(sh4.r[Rn], data);
}

/**
 * MOV.W   Rm,@-Rn
 */
static inline void MOVWM(const UINT16 opcode)
{
	UINT32 data = sh4.r[Rm] & 0x0000ffff;

	sh4.r[Rn] -= 2;
	WW(sh4.r[Rn], data);
}

/**
 * MOV.L   Rm,@-Rn
 */
static inline void MOVLM(const UINT16 opcode)
{
	UINT32 data = sh4.r[Rm];

	sh4.r[Rn] -= 4;
	WL(sh4.r[Rn], data);
}

/**
 * MOV.B   @Rm+,Rn
 */
static inline void MOVBP(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	sh4.r[n] = (UINT32)(INT32)(INT16)(INT8)RB(sh4.r[m]);
	if (n != m)
		sh4.r[m] += 1;
}

/**
 * MOV.W   @Rm+,Rn
 */
static inline void MOVWP(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	sh4.r[n] = (UINT32)(INT32)(INT16)RW(sh4.r[m]);
	if (n != m)
		sh4.r[m] += 2;
}

/**
 * MOV.L   @Rm+,Rn
 */
static inline void MOVLP(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	sh4.r[n] = RL(sh4.r[m]);
	if (n != m)
		sh4.r[m] += 4;
}

/**
 * MOV.B   Rm,@(R0,Rn)
 */
static inline void MOVBS0(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn] + sh4.r[0];
	WB(sh4.ea, sh4.r[Rm] & 0x000000ff);
}

/**
 * MOV.W   Rm,@(R0,Rn)
 */
static inline void MOVWS0(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn] + sh4.r[0];
	WW(sh4.ea, sh4.r[Rm] & 0x0000ffff);
}

/**
 * MOV.L   Rm,@(R0,Rn)
 */
static inline void MOVLS0(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn] + sh4.r[0];
	WL(sh4.ea, sh4.r[Rm]);
}

/**
 * MOV.B   @(R0,Rm),Rn
 */
static inline void MOVBL0(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rm] + sh4.r[0];
	sh4.r[Rn] = (UINT32)(INT32)(INT16)(INT8)RB(sh4.ea);
}

/**
 * MOV.W   @(R0,Rm),Rn
 */
static inline void MOVWL0(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rm] + sh4.r[0];
	sh4.r[Rn] = (UINT32)(INT32)(INT16)RW(sh4.ea);
}

/**
 * MOV.L   @(R0,Rm),Rn
 */
static inline void MOVLL0(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rm] + sh4.r[0];
	sh4.r[Rn] = RL(sh4.ea);
}

/**
 * MOV     #imm,Rn
 */
static inline void MOVI(const UINT16 opcode)
{
	sh4.r[Rn] = (UINT32)(INT32)(INT16)(INT8)(opcode & 0xff);
}

/**
 * MOV.W   @(disp8,PC),Rn
 */
static inline void MOVWI(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = sh4.pc + disp * 2 + 2;
	sh4.r[Rn] = (UINT32)(INT32)(INT16)RW(sh4.ea);
}

/**
 * MOV.L   @(disp8,PC),Rn
 */
static inline void MOVLI(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = ((sh4.pc + 2) & ~3) + disp * 4;
	sh4.r[Rn] = RL(sh4.ea);
}

/**
 * MOV.B   @(disp8,GBR),R0
 */
static inline void MOVBLG(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = sh4.gbr + disp;
	sh4.r[0] = (UINT32)(INT32)(INT16)(INT8)RB(sh4.ea);
}

/**
 * MOV.W   @(disp8,GBR),R0
 */
static inline void MOVWLG(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = sh4.gbr + disp * 2;
	sh4.r[0] = (INT32)(INT16)RW(sh4.ea);
}

/**
 * MOV.L   @(disp8,GBR),R0
 */
static inline void MOVLLG(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = sh4.gbr + disp * 4;
	sh4.r[0] = RL(sh4.ea);
}

/**
 * MOV.B   R0,@(disp8,GBR)
 */
static inline void MOVBSG(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = sh4.gbr + disp;
	WB(sh4.ea, sh4.r[0] & 0x000000ff);
}

/**
 * MOV.W   R0,@(disp8,GBR)
 */
static inline void MOVWSG(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = sh4.gbr + disp * 2;
	WW(sh4.ea, sh4.r[0] & 0x0000ffff);
}

/**
 * MOV.L   R0,@(disp8,GBR)
 */
static inline void MOVLSG(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = sh4.gbr + disp * 4;
	WL(sh4.ea, sh4.r[0]);
}

/**
 * MOV.B   R0,@(disp4,Rm)
 */
static inline void MOVBS4(const UINT16 opcode)
{
	UINT32 disp = opcode & 0x0f;
	sh4.ea = sh4.r[Rm] + disp;
	WB(sh4.ea, sh4.r[0] & 0x000000ff);
}

/**
 * MOV.W   R0,@(disp4,Rm)
 */
static inline void MOVWS4(const UINT16 opcode)
{
	UINT32 disp = opcode & 0x0f;
	sh4.ea = sh4.r[Rm] + disp * 2;
	WW(sh4.ea, sh4.r[0] & 0x0000ffff);
}

/**
 * MOV.L Rm,@(disp4,Rn)
 */
static inline void MOVLS4(const UINT16 opcode)
{
	UINT32 disp = opcode & 0x0f;
	sh4.ea = sh4.r[Rn] + disp * 4;
	WL(sh4.ea, sh4.r[Rm]);
}

/**
 * MOV.B   @(disp4,Rm),R0
 */
static inline void MOVBL4(const UINT16 opcode)
{
	UINT32 disp = opcode & 0x0f;
	sh4.ea = sh4.r[Rm] + disp;
	sh4.r[0] = (UINT32)(INT32)(INT16)(INT8)RB(sh4.ea);
}

/**
 * MOV.W   @(disp4,Rm),R0
 */
static inline void MOVWL4(const UINT16 opcode)
{
	UINT32 disp = opcode & 0x0f;
	sh4.ea = sh4.r[Rm] + disp * 2;
	sh4.r[0] = (UINT32)(INT32)(INT16)RW(sh4.ea);
}

/**
 * MOV.L   @(disp4,Rm),Rn
 */
static inline void MOVLL4(const UINT16 opcode)
{
	UINT32 disp = opcode & 0x0f;
	sh4.ea = sh4.r[Rm] + disp * 4;
	sh4.r[Rn] = RL(sh4.ea);
}

/**
 * MOVA    @(disp8,PC),R0
 */
static inline void MOVA(const UINT16 opcode)
{
	UINT32 disp = opcode & 0xff;
	sh4.ea = ((sh4.pc + 2) & ~3) + disp * 4;
	sh4.r[0] = sh4.ea;
}

/**
 * MOVT    Rn
 */
static void MOVT(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.sr & T;
}

/**
 * MUL.L   Rm,Rn
 */
static inline void MULL(const UINT16 opcode)
{
	sh4.macl = sh4.r[Rn] * sh4.r[Rm];
	sh4.sh4_icount--;
}

/**
 * MULS    Rm,Rn
 */
static inline void MULS(const UINT16 opcode)
{
	sh4.macl = (INT16)sh4.r[Rn] * (INT16)sh4.r[Rm];
}

/**
 * MULU    Rm,Rn
 */
static inline void MULU(const UINT16 opcode)
{
	sh4.macl = (UINT16)sh4.r[Rn] * (UINT16)sh4.r[Rm];
}

/**
 * NEG     Rm,Rn
 */
static inline void NEG(const UINT16 opcode)
{
	sh4.r[Rn] = 0 - sh4.r[Rm];
}

/**
 * NEGC    Rm,Rn
 */
static inline void NEGC(const UINT16 opcode)
{
	UINT32 temp;

	temp = sh4.r[Rm];
	sh4.r[Rn] = -temp - (sh4.sr & T);
	if (temp || (sh4.sr & T))
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * NOP
 */
static inline void NOP(const UINT16 opcode)
{
}

/**
 * NOT     Rm,Rn
 */
static inline void NOT(const UINT16 opcode)
{
	sh4.r[Rn] = ~sh4.r[Rm];
}

/**
 * OR      Rm,Rn
 */
static inline void OR(const UINT16 opcode)
{
	sh4.r[Rn] |= sh4.r[Rm];
}

/**
 * OR      #imm,R0
 */
static inline void ORI(const UINT16 opcode)
{
	sh4.r[0] |= (opcode & 0xff);
	sh4.sh4_icount -= 2;
}

/**
 * OR.B    #imm,@(R0,GBR)
 */
static inline void ORM(const UINT16 opcode)
{
	UINT32 temp;

	sh4.ea = sh4.gbr + sh4.r[0];
	temp = RB(sh4.ea);
	temp |= (opcode & 0xff);
	WB(sh4.ea, temp);
}

/**
 * ROTCL   Rn
 */
static inline void ROTCL(const UINT16 opcode)
{
	UINT32 n = Rn;

	UINT32 temp;

	temp = (sh4.r[n] >> 31) & T;
	sh4.r[n] = (sh4.r[n] << 1) | (sh4.sr & T);
	sh4.sr = (sh4.sr & ~T) | temp;
}

/**
 * ROTCR   Rn
 */
static inline void ROTCR(const UINT16 opcode)
{
	UINT32 n = Rn;

	UINT32 temp;
	temp = (sh4.sr & T) << 31;
	if (sh4.r[n] & T)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
	sh4.r[n] = (sh4.r[n] >> 1) | temp;
}

/**
 * ROTL    Rn
 */
static inline void ROTL(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.sr = (sh4.sr & ~T) | ((sh4.r[n] >> 31) & T);
	sh4.r[n] = (sh4.r[n] << 1) | (sh4.r[n] >> 31);
}

/**
 * ROTR    Rn
 */
static inline void ROTR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.sr = (sh4.sr & ~T) | (sh4.r[n] & T);
	sh4.r[n] = (sh4.r[n] >> 1) | (sh4.r[n] << 31);
}

/**
 * RTE
 */
static inline void RTE(const UINT16 opcode)
{
	sh4.delay = sh4.pc;
	sh4.pc = sh4.ea = sh4.spc;
	if (Machine->debug_mode)
		sh4_syncronize_register_bank((sh4.sr & sRB) >> 29);
	if ((sh4.ssr & sRB) != (sh4.sr & sRB))
		sh4_change_register_bank(sh4.ssr & sRB ? 1 : 0);
	sh4.sr = sh4.ssr;
	sh4.sh4_icount--;
	sh4_exception_recompute();
}

/**
 * RTS
 */
static inline void RTS(const UINT16 opcode)
{
	sh4.delay = sh4.pc;
	sh4.pc = sh4.ea = sh4.pr;
	sh4.sh4_icount--;
}

/**
 * SETT
 */
static inline void SETT(const UINT16 opcode)
{
	sh4.sr |= T;
}

/**
 * SHAL    Rn      (same as SHLL)
 */
static inline void SHAL(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.sr = (sh4.sr & ~T) | ((sh4.r[n] >> 31) & T);
	sh4.r[n] <<= 1;
}

/**
 * SHAR    Rn
 */
static inline void SHAR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.sr = (sh4.sr & ~T) | (sh4.r[n] & T);
	sh4.r[n] = (UINT32)((INT32)sh4.r[n] >> 1);
}

/**
 * SHLL    Rn      (same as SHAL)
 */
static inline void SHLL(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.sr = (sh4.sr & ~T) | ((sh4.r[n] >> 31) & T);
	sh4.r[n] <<= 1;
}

/**
 * SHLL2   Rn
 */
static inline void SHLL2(const UINT16 opcode)
{
	sh4.r[Rn] <<= 2;
}

/**
 * SHLL8   Rn
 */
static inline void SHLL8(const UINT16 opcode)
{
	sh4.r[Rn] <<= 8;
}

/**
 * SHLL16  Rn
 */
static inline void SHLL16(const UINT16 opcode)
{
	sh4.r[Rn] <<= 16;
}

/**
 * SHLR    Rn
 */
static inline void SHLR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.sr = (sh4.sr & ~T) | (sh4.r[n] & T);
	sh4.r[n] >>= 1;
}

/**
 * SHLR2   Rn
 */
static inline void SHLR2(const UINT16 opcode)
{
	sh4.r[Rn] >>= 2;
}

/**
 * SHLR8   Rn
 */
static inline void SHLR8(const UINT16 opcode)
{
	sh4.r[Rn] >>= 8;
}

/**
 * SHLR16  Rn
 */
static inline void SHLR16(const UINT16 opcode)
{
	sh4.r[Rn] >>= 16;
}

/**
 * SLEEP
 */
static inline void SLEEP(const UINT16 opcode)
{
	/* 0 = normal mode */
	/* 1 = enters into power-down mode */
	/* 2 = go out the power-down mode after an exception */
	if (sh4.sleep_mode != 2)
		sh4.pc -= 2;
	sh4.sh4_icount -= 2;
	/* Wait_for_exception; */
	if (sh4.sleep_mode == 0)
		sh4.sleep_mode = 1;
	else if (sh4.sleep_mode == 2)
		sh4.sleep_mode = 0;
}

/**
 * STC     SR,Rn
 */
static inline void STCSR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.sr;
}

/**
 * STC     GBR,Rn
 */
static inline void STCGBR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.gbr;
}

/**
 * STC     VBR,Rn
 */
static inline void STCVBR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.vbr;
}

/**
 * STC.L   SR,@-Rn
 */
static inline void STCMSR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.sr);
	sh4.sh4_icount--;
}

/**
 * STC.L   GBR,@-Rn
 */
static inline void STCMGBR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.gbr);
	sh4.sh4_icount--;
}

/**
 * STC.L   VBR,@-Rn
 */
static inline void STCMVBR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.vbr);
	sh4.sh4_icount--;
}

/**
 * STS     MACH,Rn
 */
static inline void STSMACH(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.mach;
}

/**
 * STS     MACL,Rn
 */
static inline void STSMACL(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.macl;
}

/**
 * STS     PR,Rn
 */
static inline void STSPR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.pr;
}

/**
 * STS.L   MACH,@-Rn
 */
static inline void STSMMACH(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.mach);
}

/**
 * STS.L   MACL,@-Rn
 */
static inline void STSMMACL(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.macl);
}

/**
 * STS.L   PR,@-Rn
 */
static inline void STSMPR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.pr);
}

/**
 * SUB     Rm,Rn
 */
static inline void SUB(const UINT16 opcode)
{
	sh4.r[Rn] -= sh4.r[Rm];
}

/**
 * SUBC    Rm,Rn
 */
static inline void SUBC(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 tmp0, tmp1;

	tmp1 = sh4.r[n] - sh4.r[m];
	tmp0 = sh4.r[n];
	sh4.r[n] = tmp1 - (sh4.sr & T);
	if (tmp0 < tmp1)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
	if (tmp1 < sh4.r[n])
		sh4.sr |= T;
}

/**
 * SUBV    Rm,Rn
 */
static inline void SUBV(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	INT32 dest, src, ans;

	if ((INT32)sh4.r[n] >= 0)
		dest = 0;
	else
		dest = 1;
	if ((INT32)sh4.r[m] >= 0)
		src = 0;
	else
		src = 1;
	src += dest;
	sh4.r[n] -= sh4.r[m];
	if ((INT32)sh4.r[n] >= 0)
		ans = 0;
	else
		ans = 1;
	ans += dest;
	if (src == 1) {
		if (ans == 1)
			sh4.sr |= T;
		else
			sh4.sr &= ~T;
	} else
		sh4.sr &= ~T;
}

/**
 * SWAP.B  Rm,Rn
 */
static inline void SWAPB(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 temp0, temp1;

	temp0 = sh4.r[m] & 0xffff0000;
	temp1 = (sh4.r[m] & 0x000000ff) << 8;
	sh4.r[n] = (sh4.r[m] >> 8) & 0x000000ff;
	sh4.r[n] = sh4.r[n] | temp1 | temp0;
}

/**
 * SWAP.W  Rm,Rn
 */
static inline void SWAPW(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 temp;

	temp = (sh4.r[m] >> 16) & 0x0000ffff;
	sh4.r[n] = (sh4.r[m] << 16) | temp;
}

/**
 * TAS.B   @Rn
 */
static inline void TAS(const UINT16 opcode)
{
	UINT32 n = Rn;

	UINT32 temp;
	sh4.ea = sh4.r[n];
	/* Bus Lock enable */
	temp = RB(sh4.ea);
	if (temp == 0)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
	temp |= 0x80;
	/* Bus Lock disable */
	WB(sh4.ea, temp);
	sh4.sh4_icount -= 3;
}

/**
 * TRAPA   #imm
 */
static inline void TRAPA(const UINT16 opcode)
{
	UINT32 imm = opcode & 0xff;

	sh4.m[TRA] = imm << 2;
	sh4.ssr = sh4.sr;
	sh4.spc = sh4.pc;
	sh4.sgr = sh4.r[15];

	sh4.sr |= MD;
	if (Machine->debug_mode)
		sh4_syncronize_register_bank((sh4.sr & sRB) >> 29);
	if (!(sh4.sr & sRB))
		sh4_change_register_bank(1);
	sh4.sr |= sRB;
	sh4.sr |= BL;
	sh4_exception_recompute();

	sh4.m[EXPEVT] = 0x00000160;
	sh4.pc = sh4.vbr + 0x00000100;

	sh4.sh4_icount -= 7;
}

/**
 * TST     Rm,Rn
 */
static inline void TST(const UINT16 opcode)
{
	if ((sh4.r[Rn] & sh4.r[Rm]) == 0)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * TST     #imm,R0
 */
static inline void TSTI(const UINT16 opcode)
{
	UINT32 imm = opcode & 0xff;

	if ((imm & sh4.r[0]) == 0)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
}

/**
 * TST.B   #imm,@(R0,GBR)
 */
static inline void TSTM(const UINT16 opcode)
{
	UINT32 imm = opcode & 0xff;

	sh4.ea = sh4.gbr + sh4.r[0];
	if ((imm & RB(sh4.ea)) == 0)
		sh4.sr |= T;
	else
		sh4.sr &= ~T;
	sh4.sh4_icount -= 2;
}

/**
 * XOR     Rm,Rn
 */
static inline void XOR(const UINT16 opcode)
{
	sh4.r[Rn] ^= sh4.r[Rm];
}

/**
 * XOR     #imm,R0
 */
static inline void XORI(const UINT16 opcode)
{
	UINT32 imm = opcode & 0xff;
	sh4.r[0] ^= imm;
}

/**
 * XOR.B   #imm,@(R0,GBR)
 */
static inline void XORM(const UINT16 opcode)
{
	UINT32 imm = opcode & 0xff;
	UINT32 temp;

	sh4.ea = sh4.gbr + sh4.r[0];
	temp = RB(sh4.ea);
	temp ^= imm;
	WB(sh4.ea, temp);
	sh4.sh4_icount -= 2;
}

/**
 * XTRCT   Rm,Rn
 */
static inline void XTRCT(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	UINT32 temp;

	temp = (sh4.r[m] << 16) & 0xffff0000;
	sh4.r[n] = (sh4.r[n] >> 16) & 0x0000ffff;
	sh4.r[n] |= temp;
}

/**
 * STC     SSR,Rn
 */
static inline void STCSSR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.ssr;
}

/**
 * STC     SPC,Rn
 */
static inline void STCSPC(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.spc;
}

/**
 * STC     SGR,Rn
 */
static inline void STCSGR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.sgr;
}

/**
 * STS     FPUL,Rn
 */
static inline void STSFPUL(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.fpul;
}

/**
 * STS     FPSCR,Rn
 */
static inline void STSFPSCR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.fpscr & 0x003FFFFF;
}

/**
 * STC     DBR,Rn
 */
static inline void STCDBR(const UINT16 opcode)
{
	sh4.r[Rn] = sh4.dbr;
}

/**
 * STCRBANK   Rm_BANK,Rn
 */
static inline void STCRBANK(const UINT16 opcode)
{
	UINT32 m = Rm;

	sh4.r[Rn] = sh4.rbnk[sh4.sr & sRB ? 0 : 1][m & 7];
}

/**
 * STCMRBANK   Rm_BANK,@-Rn
 */
static inline void STCMRBANK(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.rbnk[sh4.sr & sRB ? 0 : 1][m & 7]);
	sh4.sh4_icount--;
}

/**
 * MOVCA.L     R0,@Rn
 */
static inline void MOVCAL(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	WL(sh4.ea, sh4.r[0]);
}

static inline void CLRS(const UINT16 opcode)
{
	sh4.sr &= ~S;
}

static inline void SETS(const UINT16 opcode)
{
	sh4.sr |= S;
}

/**
 * STS.L   SGR,@-Rn
 */
static inline void STCMSGR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.sgr);
}

/**
 * STS.L   FPUL,@-Rn
 */
static inline void STSMFPUL(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.fpul);
}

/**
 * STS.L   FPSCR,@-Rn
 */
static inline void STSMFPSCR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.fpscr & 0x003FFFFF);
}

/**
 * STC.L   DBR,@-Rn
 */
static inline void STCMDBR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.dbr);
}

/**
 * STC.L   SSR,@-Rn
 */
static inline void STCMSSR(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.ssr);
}

/**
 * STC.L   SPC,@-Rn
 */
static inline void STCMSPC(const UINT16 opcode)
{
	UINT32 n = Rn;

	sh4.r[n] -= 4;
	sh4.ea = sh4.r[n];
	WL(sh4.ea, sh4.spc);
}

/**
 * LDS.L   @Rm+,FPUL
 */
static inline void LDSMFPUL(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.fpul = RL(sh4.ea);
	sh4.r[Rn] += 4;
}

/**
 * Set the rounding mode of the host as the one of FPSCR, for the games that need it. The JIT
 * code follows it too.
 */
static inline void sh4_update_rounding(void)
{
	if (sh4.jit_flags & SH4_JIT_TOUKON4_EXACT_FPU)
		fesetround((sh4.fpscr & RM) == 1 ? FE_TOWARDZERO : FE_TONEAREST);
}

/**
 * LDS.L   @Rm+,FPSCR
 */
static inline void LDSMFPSCR(const UINT16 opcode)
{
	UINT32 s;

	s = sh4.fpscr;
	sh4.ea = sh4.r[Rn];
	sh4.fpscr = RL(sh4.ea);
	sh4.fpscr &= 0x003FFFFF;
	sh4.r[Rn] += 4;
	if ((s & FR) != (sh4.fpscr & FR))
		sh4_swap_fp_registers();
#ifdef LSB_FIRST
	if ((s & PR) != (sh4.fpscr & PR))
		sh4_swap_fp_couples();
#endif
	sh4.fpu_sz = (sh4.fpscr & SZ) ? 1 : 0;
	sh4.fpu_pr = (sh4.fpscr & PR) ? 1 : 0;
	sh4_update_rounding();
}

/**
 * LDC.L   @Rm+,DBR
 */
static inline void LDCMDBR(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.dbr = RL(sh4.ea);
	sh4.r[Rn] += 4;
}

/**
 * LDC.L   @Rn+,Rm_BANK
 */
static inline void LDCMRBANK(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	sh4.ea = sh4.r[n];
	sh4.rbnk[sh4.sr & sRB ? 0 : 1][m & 7] = RL(sh4.ea);
	sh4.r[n] += 4;
}

/**
 * LDC.L   @Rm+,SSR
 */
static inline void LDCMSSR(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.ssr = RL(sh4.ea);
	sh4.r[Rn] += 4;
}

/**
 * LDC.L   @Rm+,SPC
 */
static inline void LDCMSPC(const UINT16 opcode)
{
	sh4.ea = sh4.r[Rn];
	sh4.spc = RL(sh4.ea);
	sh4.r[Rn] += 4;
}

/**
 * LDS     Rm,FPUL
 */
static inline void LDSFPUL(const UINT16 opcode)
{
	sh4.fpul = sh4.r[Rn];
}

/**
 * LDS     Rm,FPSCR
 */
static inline void LDSFPSCR(const UINT16 opcode)
{
	UINT32 s;

	s = sh4.fpscr;
	sh4.fpscr = sh4.r[Rn] & 0x003FFFFF;
	if ((s & FR) != (sh4.fpscr & FR))
		sh4_swap_fp_registers();
#ifdef LSB_FIRST
	if ((s & PR) != (sh4.fpscr & PR))
		sh4_swap_fp_couples();
#endif
	sh4.fpu_sz = (sh4.fpscr & SZ) ? 1 : 0;
	sh4.fpu_pr = (sh4.fpscr & PR) ? 1 : 0;
	sh4_update_rounding();
}

/**
 * LDC     Rm,DBR
 */
static inline void LDCDBR(const UINT16 opcode)
{
	sh4.dbr = sh4.r[Rn];
}

/**
 * SHAD    Rm,Rn
 */
static inline void SHAD(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if ((sh4.r[m] & 0x80000000) == 0)
		sh4.r[n] = sh4.r[n] << (sh4.r[m] & 0x1F);
	else if ((sh4.r[m] & 0x1F) == 0) {
		if ((sh4.r[n] & 0x80000000) == 0)
			sh4.r[n] = 0;
		else
			sh4.r[n] = 0xFFFFFFFF;
	} else
		sh4.r[n] = (INT32)sh4.r[n] >> ((~sh4.r[m] & 0x1F) + 1);
}

/**
 * SHLD    Rm,Rn
 */
static inline void SHLD(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if ((sh4.r[m] & 0x80000000) == 0)
		sh4.r[n] = sh4.r[n] << (sh4.r[m] & 0x1F);
	else if ((sh4.r[m] & 0x1F) == 0)
		sh4.r[n] = 0;
	else
		sh4.r[n] = sh4.r[n] >> ((~sh4.r[m] & 0x1F) + 1);
}

/**
 * LDCRBANK   Rn,Rm_BANK
 */
static inline void LDCRBANK(const UINT16 opcode)
{
	UINT32 m = Rm;

	sh4.rbnk[sh4.sr & sRB ? 0 : 1][m & 7] = sh4.r[Rn];
}

/**
 * LDC     Rm,SSR
 */
static inline void LDCSSR(const UINT16 opcode)
{
	sh4.ssr = sh4.r[Rn];
}

/**
 * LDC     Rm,SPC
 */
static inline void LDCSPC(const UINT16 opcode)
{
	sh4.spc = sh4.r[Rn];
}

/**
 * LDTLB
 */
static inline void LDTLB(const UINT16 opcode)
{
	unsigned index = (sh4.m[MMUCR] & MMUCR_URC) >> 10;

	/* The program loads the UTLB before using PREF to send data through
	 * the store queues. Preserve the virtual and physical page addresses. */
	sh4.sh4_tlb_address[index] = (sh4.m[PTEH] & 0xfffffcff) | (sh4.m[PTEL] & 0x100);
	sh4.sh4_tlb_data[index] = sh4.m[PTEL];
}

/**
 * PREF     @Rn
 */
static inline void PREFM(const UINT16 opcode)
{
	int a;
	UINT32 addr, dest, sq;

	addr = sh4.r[Rn]; /* address */
	if ((addr >= 0xE0000000) && (addr <= 0xE3FFFFFF)) {
		if (sh4.sh4_mmu_enabled) {
			addr = addr & 0xFFFFFFE0;
			dest = sh4_getsqremap(addr); /* good enough for naomi-gd rom, probably not much else */

		} else {
			sq = (addr & 0x20) >> 5;
			dest = addr & 0x03FFFFE0;
			if (sq == 0) {
				dest |= (sh4.m[QACR0] & 0x1C) << 24;
			} else {
				dest |= (sh4.m[QACR1] & 0x1C) << 24;
			}
			addr = addr & 0xFFFFFFE0;
		}

		for (a = 0; a < 4; a++) {
			/* shouldn't be causing a memory read, should store sq writes in registers. */
			program_write_qword_64le(dest, program_read_qword_64le(addr));
			addr += 8;
			dest += 8;
		}
	}
}

/*
 * The size of the FMOV transfers depends only on SZ. With PR=1 each couple of
 * registers is stored swapped, so a single register is accessed with FP_RS2().
 */

/* FMOV.S  @Rm+,FRn PR=0 SZ=0 1111nnnnmmmm1001 */
/* FMOV    @Rm+,DRn PR=0 SZ=1 1111nnn0mmmm1001 */
/* FMOV    @Rm+,XDn PR=0 SZ=1 1111nnn1mmmm1001 */
/**
 * FMOV    @Rm+,XDn PR=1      1111nnn1mmmm1001
 */
static inline void FMOVMRIFR(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr && sh4.fpu_sz) { /* PR = 1 SZ = 1 */
		n = n & 14;
		sh4.ea = sh4.r[m];
		sh4.r[m] += 8;
		sh4.xf[n + (BYTE_XOR_LE(0) == 0)] = RL(sh4.ea);
		sh4.xf[n + (BYTE_XOR_LE(0) != 0)] = RL(sh4.ea + 4);
	} else { /* PR = 0 or SZ = 0 */
		if (sh4.fpu_sz) { /* SZ = 1 */
			if (n & 1) {
				n = n & 14;
				sh4.ea = sh4.r[m];
				sh4.xf[n] = RL(sh4.ea);
				sh4.r[m] += 4;
				sh4.xf[n + 1] = RL(sh4.ea + 4);
				sh4.r[m] += 4;
			} else {
				sh4.ea = sh4.r[m];
				sh4.fr[n] = RL(sh4.ea);
				sh4.r[m] += 4;
				sh4.fr[n + 1] = RL(sh4.ea + 4);
				sh4.r[m] += 4;
			}
		} else { /* SZ = 0 */
			sh4.ea = sh4.r[m];
			FP_RS2(n) = RL(sh4.ea);
			sh4.r[m] += 4;
		}
	}
}

/* FMOV.S  FRm,@Rn PR=0 SZ=0 1111nnnnmmmm1010 */
/* FMOV    DRm,@Rn PR=0 SZ=1 1111nnnnmmm01010 */
/* FMOV    XDm,@Rn PR=0 SZ=1 1111nnnnmmm11010 */
/**
 * FMOV    XDm,@Rn PR=1      1111nnnnmmm11010
 */
static inline void FMOVFRMR(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr && sh4.fpu_sz) { /* PR = 1 SZ = 1 */
		m = m & 14;
		sh4.ea = sh4.r[n];
		WL(sh4.ea, sh4.xf[m + (BYTE_XOR_LE(0) == 0)]);
		WL(sh4.ea + 4, sh4.xf[m + (BYTE_XOR_LE(0) != 0)]);
	} else { /* PR = 0 or SZ = 0 */
		if (sh4.fpu_sz) { /* SZ = 1 */
			if (m & 1) {
				m = m & 14;
				sh4.ea = sh4.r[n];
				WL(sh4.ea, sh4.xf[m]);
				WL(sh4.ea + 4, sh4.xf[m + 1]);
			} else {
				sh4.ea = sh4.r[n];
				WL(sh4.ea, sh4.fr[m]);
				WL(sh4.ea + 4, sh4.fr[m + 1]);
			}
		} else { /* SZ = 0 */
			sh4.ea = sh4.r[n];
			WL(sh4.ea, FP_RS2(m));
		}
	}
}

/* FMOV.S  FRm,@-Rn PR=0 SZ=0 1111nnnnmmmm1011 */
/* FMOV    DRm,@-Rn PR=0 SZ=1 1111nnnnmmm01011 */
/* FMOV    XDm,@-Rn PR=0 SZ=1 1111nnnnmmm11011 */
/**
 * FMOV    XDm,@-Rn PR=1      1111nnnnmmm11011
 */
static inline void FMOVFRMDR(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr && sh4.fpu_sz) { /* PR = 1 SZ = 1 */
		m = m & 14;
		sh4.r[n] -= 8;
		sh4.ea = sh4.r[n];
		WL(sh4.ea, sh4.xf[m + (BYTE_XOR_LE(0) == 0)]);
		WL(sh4.ea + 4, sh4.xf[m + (BYTE_XOR_LE(0) != 0)]);
	} else { /* PR = 0 or SZ = 0 */
		if (sh4.fpu_sz) { /* SZ = 1 */
			if (m & 1) {
				m = m & 14;
				sh4.r[n] -= 8;
				sh4.ea = sh4.r[n];
				WL(sh4.ea, sh4.xf[m]);
				WL(sh4.ea + 4, sh4.xf[m + 1]);
			} else {
				sh4.r[n] -= 8;
				sh4.ea = sh4.r[n];
				WL(sh4.ea, sh4.fr[m]);
				WL(sh4.ea + 4, sh4.fr[m + 1]);
			}
		} else { /* SZ = 0 */
			sh4.r[n] -= 4;
			sh4.ea = sh4.r[n];
			WL(sh4.ea, FP_RS2(m));
		}
	}
}

/* FMOV.S  FRm,@(R0,Rn) PR=0 SZ=0 1111nnnnmmmm0111 */
/* FMOV    DRm,@(R0,Rn) PR=0 SZ=1 1111nnnnmmm00111 */
/* FMOV    XDm,@(R0,Rn) PR=0 SZ=1 1111nnnnmmm10111 */
/**
 * FMOV    XDm,@(R0,Rn) PR=1      1111nnnnmmm10111
 */
static inline void FMOVFRS0(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr && sh4.fpu_sz) { /* PR = 1 SZ = 1 */
		m = m & 14;
		sh4.ea = sh4.r[0] + sh4.r[n];
		WL(sh4.ea, sh4.xf[m + (BYTE_XOR_LE(0) == 0)]);
		WL(sh4.ea + 4, sh4.xf[m + (BYTE_XOR_LE(0) != 0)]);
	} else { /* PR = 0 or SZ = 0 */
		if (sh4.fpu_sz) { /* SZ = 1 */
			if (m & 1) {
				m = m & 14;
				sh4.ea = sh4.r[0] + sh4.r[n];
				WL(sh4.ea, sh4.xf[m]);
				WL(sh4.ea + 4, sh4.xf[m + 1]);
			} else {
				sh4.ea = sh4.r[0] + sh4.r[n];
				WL(sh4.ea, sh4.fr[m]);
				WL(sh4.ea + 4, sh4.fr[m + 1]);
			}
		} else { /* SZ = 0 */
			sh4.ea = sh4.r[0] + sh4.r[n];
			WL(sh4.ea, FP_RS2(m));
		}
	}
}

/* FMOV.S  @(R0,Rm),FRn PR=0 SZ=0 1111nnnnmmmm0110 */
/* FMOV    @(R0,Rm),DRn PR=0 SZ=1 1111nnn0mmmm0110 */
/* FMOV    @(R0,Rm),XDn PR=0 SZ=1 1111nnn1mmmm0110 */
/**
 * FMOV    @(R0,Rm),XDn PR=1      1111nnn1mmmm0110
 */
static inline void FMOVS0FR(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr && sh4.fpu_sz) { /* PR = 1 SZ = 1 */
		n = n & 14;
		sh4.ea = sh4.r[0] + sh4.r[m];
		sh4.xf[n + (BYTE_XOR_LE(0) == 0)] = RL(sh4.ea);
		sh4.xf[n + (BYTE_XOR_LE(0) != 0)] = RL(sh4.ea + 4);
	} else { /* PR = 0 or SZ = 0 */
		if (sh4.fpu_sz) { /* SZ = 1 */
			if (n & 1) {
				n = n & 14;
				sh4.ea = sh4.r[0] + sh4.r[m];
				sh4.xf[n] = RL(sh4.ea);
				sh4.xf[n + 1] = RL(sh4.ea + 4);
			} else {
				sh4.ea = sh4.r[0] + sh4.r[m];
				sh4.fr[n] = RL(sh4.ea);
				sh4.fr[n + 1] = RL(sh4.ea + 4);
			}
		} else { /* SZ = 0 */
			sh4.ea = sh4.r[0] + sh4.r[m];
			FP_RS2(n) = RL(sh4.ea);
		}
	}
}

/* FMOV.S  @Rm,FRn PR=0 SZ=0 1111nnnnmmmm1000 */
/* FMOV    @Rm,DRn PR=0 SZ=1 1111nnn0mmmm1000 */
/* FMOV    @Rm,XDn PR=0 SZ=1 1111nnn1mmmm1000 */
/* FMOV    @Rm,XDn PR=1      1111nnn1mmmm1000 */
/**
 * FMOV    @Rm,DRn PR=1      1111nnn0mmmm1000
 */
static inline void FMOVMRFR(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr && sh4.fpu_sz) { /* PR = 1 SZ = 1 */
		if (n & 1) {
			n = n & 14;
			sh4.ea = sh4.r[m];
			sh4.xf[n + (BYTE_XOR_LE(0) == 0)] = RL(sh4.ea);
			sh4.xf[n + (BYTE_XOR_LE(0) != 0)] = RL(sh4.ea + 4);
		} else {
			n = n & 14;
			sh4.ea = sh4.r[m];
			sh4.fr[n + (BYTE_XOR_LE(0) == 0)] = RL(sh4.ea);
			sh4.fr[n + (BYTE_XOR_LE(0) != 0)] = RL(sh4.ea + 4);
		}
	} else { /* PR = 0 or SZ = 0 */
		if (sh4.fpu_sz) { /* SZ = 1 */
			if (n & 1) {
				n = n & 14;
				sh4.ea = sh4.r[m];
				sh4.xf[n] = RL(sh4.ea);
				sh4.xf[n + 1] = RL(sh4.ea + 4);
			} else {
				n = n & 14;
				sh4.ea = sh4.r[m];
				sh4.fr[n] = RL(sh4.ea);
				sh4.fr[n + 1] = RL(sh4.ea + 4);
			}
		} else { /* SZ = 0 */
			sh4.ea = sh4.r[m];
			FP_RS2(n) = RL(sh4.ea);
		}
	}
}

/* FMOV    FRm,FRn PR=0 SZ=0 FRm -> FRn 1111nnnnmmmm1100 */
/* FMOV    DRm,DRn PR=0 SZ=1 DRm -> DRn 1111nnn0mmm01100 */
/* FMOV    XDm,DRn PR=1      XDm -> DRn 1111nnn0mmm11100 */
/* FMOV    DRm,XDn PR=1      DRm -> XDn 1111nnn1mmm01100 */
/**
 * FMOV    XDm,XDn PR=1      XDm -> XDn 1111nnn1mmm11100
 */
static inline void FMOVFR(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_sz == 0) /* SZ = 0 */
		FP_RS2(n) = FP_RS2(m);
	else { /* SZ = 1 */
		if (m & 1) {
			if (n & 1) {
				sh4.xf[n & 14] = sh4.xf[m & 14];
				sh4.xf[n | 1] = sh4.xf[m | 1];
			} else {
				sh4.fr[n] = sh4.xf[m & 14];
				sh4.fr[n | 1] = sh4.xf[m | 1];
			}
		} else {
			if (n & 1) {
				sh4.xf[n & 14] = sh4.fr[m];
				sh4.xf[n | 1] = sh4.fr[m | 1]; /* (a&14)+1 -> a|1 */
			} else {
				sh4.fr[n] = sh4.fr[m];
				sh4.fr[n | 1] = sh4.fr[m | 1];
			}
		}
	}
}

/**
 * FLDI1  FRn 1111nnnn10011101
 */
static inline void FLDI1(const UINT16 opcode)
{
	FP_RS2(Rn) = 0x3F800000;
}

/**
 * FLDI0  FRn 1111nnnn10001101
 */
static inline void FLDI0(const UINT16 opcode)
{
	FP_RS2(Rn) = 0;
}

/**
 * FLDS FRm,FPUL 1111mmmm00011101
 */
static inline void FLDS(const UINT16 opcode)
{
	sh4.fpul = FP_RS2(Rn);
}

/**
 * FSTS FPUL,FRn 1111nnnn00001101
 */
static inline void FSTS(const UINT16 opcode)
{
	FP_RS2(Rn) = sh4.fpul;
}

/**
 * FRCHG 1111101111111101
 */
static void FRCHG()
{
	sh4.fpscr ^= FR;
	sh4_swap_fp_registers();
}

/**
 * FSCHG 1111001111111101
 */
static void FSCHG()
{
	sh4.fpscr ^= SZ;
	sh4.fpu_sz = (sh4.fpscr & SZ) ? 1 : 0;
}

/**
 * Convert to integer, saturating what is out of range, with NaN giving the
 * negative limit. The C cast is undefined for them.
 */
static inline UINT32 sh4_truncate(double value)
{
	if (value >= 2147483648.0)
		return 0x7fffffff;
	if (!(value > -2147483649.0))
		return 0x80000000;
	return (INT32)value;
}

/* FTRC FRm,FPUL PR=0 1111mmmm00111101 */
/**
 * FTRC DRm,FPUL PR=1 1111mmm000111101
 */
static inline void FTRC(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		sh4.fpul = sh4_truncate(FP_RFD(n));
	} else { /* PR = 0 */
		/* read sh4.fr[n] as float -> truncate -> fpul(32) */
		sh4.fpul = sh4_truncate(FP_RFS(n));
	}
}

/* FLOAT FPUL,FRn PR=0 1111nnnn00101101 */
/**
 * FLOAT FPUL,DRn PR=1 1111nnn000101101
 */
static inline void FLOAT(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		FP_RFD(n) = (double)*((INT32*)&sh4.fpul);
	} else { /* PR = 0 */
		FP_RFS(n) = (float)*((INT32*)&sh4.fpul);
	}
}

/* FNEG FRn PR=0 1111nnnn01001101 */
/**
 * FNEG DRn PR=1 1111nnn001001101
 */
static inline void FNEG(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		FP_RFD(n) = -FP_RFD(n);
	} else { /* PR = 0 */
		FP_RFS(n) = -FP_RFS(n);
	}
}

/* FABS FRn PR=0 1111nnnn01011101 */
/**
 * FABS DRn PR=1 1111nnn001011101
 */
static inline void FABS(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
#ifdef LSB_FIRST
		n = n | 1; /* n & 14 + 1 */
		sh4.fr[n] = sh4.fr[n] & 0x7fffffff;
#else
		n = n & 14;
		sh4.fr[n] = sh4.fr[n] & 0x7fffffff;
#endif
	} else { /* PR = 0 */
		sh4.fr[n] = sh4.fr[n] & 0x7fffffff;
	}
}

/* FCMP/EQ FRm,FRn PR=0 1111nnnnmmmm0100 */
/**
 * FCMP/EQ DRm,DRn PR=1 1111nnn0mmm00100
 */
static inline void FCMP_EQ(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		m = m & 14;
		if (FP_RFD(n) == FP_RFD(m))
			sh4.sr |= T;
		else
			sh4.sr &= ~T;
	} else { /* PR = 0 */
		if (FP_RFS(n) == FP_RFS(m))
			sh4.sr |= T;
		else
			sh4.sr &= ~T;
	}
}

/* FCMP/GT FRm,FRn PR=0 1111nnnnmmmm0101 */
/**
 * FCMP/GT DRm,DRn PR=1 1111nnn0mmm00101
 */
static inline void FCMP_GT(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		m = m & 14;
		if (FP_RFD(n) > FP_RFD(m))
			sh4.sr |= T;
		else
			sh4.sr &= ~T;
	} else { /* PR = 0 */
		if (FP_RFS(n) > FP_RFS(m))
			sh4.sr |= T;
		else
			sh4.sr &= ~T;
	}
}

/**
 * FCNVDS DRm,FPUL PR=1 1111mmm010111101
 */
static inline void FCNVDS(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		if (sh4.fpscr & RM)
			sh4.fr[n | (BYTE_XOR_LE(0) != 0)] &= 0xe0000000; /* round toward zero*/
		*((float*)&sh4.fpul) = (float)FP_RFD(n);
	}
}

/**
 * FCNVSD FPUL, DRn PR=1 1111nnn010101101
 */
static inline void FCNVSD(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		FP_RFD(n) = (double)*((float*)&sh4.fpul);
	}
}

/* FADD FRm,FRn PR=0 1111nnnnmmmm0000 */
/**
 * FADD DRm,DRn PR=1 1111nnn0mmm00000
 */
static inline void FADD(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		m = m & 14;
		FP_RFD(n) = FP_RFD(n) + FP_RFD(m);
	} else { /* PR = 0 */
		FP_RFS(n) = FP_RFS(n) + FP_RFS(m);
	}
}

/* FSUB FRm,FRn PR=0 1111nnnnmmmm0001 */
/**
 * FSUB DRm,DRn PR=1 1111nnn0mmm00001
 */
static inline void FSUB(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		m = m & 14;
		FP_RFD(n) = FP_RFD(n) - FP_RFD(m);
	} else { /* PR = 0 */
		FP_RFS(n) = FP_RFS(n) - FP_RFS(m);
	}
}

/* FMUL FRm,FRn PR=0 1111nnnnmmmm0010 */
/**
 * FMUL DRm,DRn PR=1 1111nnn0mmm00010
 */
static inline void FMUL(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		m = m & 14;
		FP_RFD(n) = FP_RFD(n) * FP_RFD(m);
	} else { /* PR = 0 */
		FP_RFS(n) = FP_RFS(n) * FP_RFS(m);
	}
}

/* FDIV FRm,FRn PR=0 1111nnnnmmmm0011 */
/**
 * FDIV DRm,DRn PR=1 1111nnn0mmm00011
 */
static inline void FDIV(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		m = m & 14;
		FP_RFD(n) = FP_RFD(n) / FP_RFD(m);
	} else { /* PR = 0 */
		FP_RFS(n) = FP_RFS(n) / FP_RFS(m);
	}
}

/**
 * FMAC FR0,FRm,FRn PR=0 1111nnnnmmmm1110
 */
static inline void FMAC(const UINT16 opcode)
{
	UINT32 m = Rm; UINT32 n = Rn;

	if (sh4.fpu_pr == 0) { /* PR = 0 */
		FP_RFS(n) = (FP_RFS(0) * FP_RFS(m)) + FP_RFS(n);
	}
}

/* FSQRT FRn PR=0 1111nnnn01101101 */
/**
 * FSQRT DRn PR=1 1111nnnn01101101
 */
static inline void FSQRT(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (sh4.fpu_pr) { /* PR = 1 */
		n = n & 14;
		FP_RFD(n) = sqrt(FP_RFD(n));
	} else { /* PR = 0 */
		FP_RFS(n) = sqrtf(FP_RFS(n));
	}
}

/**
 * FSRRA FRn PR=0 1111nnnn01111101
 */
static inline void FSRRA(const UINT16 opcode)
{
	UINT32 n = Rn;

	if (FP_RFS(n) < 0)
		return;
	FP_RFS(n) = 1.0f / sqrtf(FP_RFS(n));
}

/**
 * FSSCA FPUL,FRn PR=0 1111nnn011111101
 */
static void FSSCA(const UINT16 opcode)
{
	UINT32 n = Rn;

	float angle;

	if (sh4.jit_flags & SH4_JIT_TOUKON4_EXACT_FPU) {
		FP_RFS(n) = sh4fpu_fsca(sh4.fpul);
		FP_RFS(n + 1) = sh4fpu_fsca(sh4.fpul + 0x4000);
		return;
	}

	angle = (((float)(sh4.fpul & 0xFFFF)) / 65536.0f) * 2.0f * (float)M_PI;
	FP_RFS(n) = sinf(angle);
	FP_RFS(n + 1) = cosf(angle);
}

/**
 * FIPR FVm,FVn PR=0 1111nnmm11101101
 */
static inline void FIPR(const UINT16 opcode)
{
	UINT32 n = Rn;

	UINT32 m;
	float ml[4];
	int a;

	m = (n & 3) << 2;
	n = n & 12;
	for (a = 0; a < 4; a++)
		ml[a] = FP_RFS(n + a) * FP_RFS(m + a);
	FP_RFS(n + 3) = ml[0] + ml[1] + ml[2] + ml[3];
}

/** The FTRV instructions of the projection loops of Toukon Retsuden 4, with and without normals. */
#define TOUKON4_PROJECTION_LIT 0x8c0df166
#define TOUKON4_PROJECTION_UNLIT 0x8c0df1f6

/**
 * FTRV XMTRX,FVn PR=0 1111nn0111111101
 */
static void FTRV(const UINT16 opcode)
{
	UINT32 n = Rn;

	int i, j;
	float sum[4];

	n = n & 12;

	/*
	 * Half of the vectors are vertices projected on the screen by two loops, where the last bit
	 * doesn't matter, and they stay fast. Also infinities and NaN are left to the host.
	 */
	if ((sh4.jit_flags & SH4_JIT_TOUKON4_EXACT_FPU)
		&& sh4.ppc != TOUKON4_PROJECTION_LIT && sh4.ppc != TOUKON4_PROJECTION_UNLIT
		&& sh4fpu_ftrv(sh4.xf, &sh4.fr[n]))
		return;

	for (i = 0; i < 4; i++) {
		sum[i] = 0;
		for (j = 0; j < 4; j++)
			sum[i] += FP_XFS((j << 2) + i) * FP_RFS(n + j);
	}
	for (i = 0; i < 4; i++)
		FP_RFS(n + i) = sum[i];
}

static inline void op1111_0xf13(const UINT16 opcode)
{
	if (opcode & 0x100) {
		if (opcode & 0x200) {
			switch (opcode & 0xC00) {
			case 0x000 :
				FSCHG();
				break;
			case 0x800 :
				FRCHG();
				break;
			default :
				DEBUGGER_BREAK
				break;
			}
		} else {
			FTRV(opcode);
		}
	} else {
		FSSCA(opcode);
	}
}

static void dbreak(const UINT16 opcode)
{
	DEBUGGER_BREAK
}

static inline void op1111_0x13(UINT16 opcode)
{
	switch ((opcode >> 4) & 0x0f) {
	case 0x00 :  FSTS(opcode); break;
	case 0x01 :  FLDS(opcode); break;
	case 0x02 :  FLOAT(opcode); break;
	case 0x03 :  FTRC(opcode); break;
	case 0x04 :  FNEG(opcode); break;
	case 0x05 :  FABS(opcode); break;
	case 0x06 :  FSQRT(opcode); break;
	case 0x07 :  FSRRA(opcode); break;
	case 0x08 :  FLDI0(opcode); break;
	case 0x09 :  FLDI1(opcode); break;
	case 0x0a :  FCNVSD(opcode); break;
	case 0x0b :  FCNVDS(opcode); break;
	case 0x0c :  dbreak(opcode); break;
	case 0x0d :  dbreak(opcode); break;
	case 0x0e :  FIPR(opcode); break;
	case 0x0f :  op1111_0xf13(opcode); break;
	}
}

static inline void execute_one_0000(const UINT16 opcode)
{
	switch (opcode & 0xff) {
	/* 0x00 */
	case 0x00 :  NOP(opcode); break;
	case 0x10 :  NOP(opcode); break;
	case 0x20 :  NOP(opcode); break;
	case 0x30 :  NOP(opcode); break;
	case 0x40 :  NOP(opcode); break;
	case 0x50 :  NOP(opcode); break;
	case 0x60 :  NOP(opcode); break;
	case 0x70 :  NOP(opcode); break;
	case 0x80 :  NOP(opcode); break;
	case 0x90 :  NOP(opcode); break;
	case 0xa0 :  NOP(opcode); break;
	case 0xb0 :  NOP(opcode); break;
	case 0xc0 :  NOP(opcode); break;
	case 0xd0 :  NOP(opcode); break;
	case 0xe0 :  NOP(opcode); break;
	case 0xf0 :  NOP(opcode); break;
	/* 0x10 */
	case 0x01 :  NOP(opcode); break;
	case 0x11 :  NOP(opcode); break;
	case 0x21 :  NOP(opcode); break;
	case 0x31 :  NOP(opcode); break;
	case 0x41 :  NOP(opcode); break;
	case 0x51 :  NOP(opcode); break;
	case 0x61 :  NOP(opcode); break;
	case 0x71 :  NOP(opcode); break;
	case 0x81 :  NOP(opcode); break;
	case 0x91 :  NOP(opcode); break;
	case 0xa1 :  NOP(opcode); break;
	case 0xb1 :  NOP(opcode); break;
	case 0xc1 :  NOP(opcode); break;
	case 0xd1 :  NOP(opcode); break;
	case 0xe1 :  NOP(opcode); break;
	case 0xf1 :  NOP(opcode); break;
	/* 0x20 */
	case 0x02 :  STCSR(opcode); break;
	case 0x12 :  STCGBR(opcode); break;
	case 0x22 :  STCVBR(opcode); break;
	case 0x32 :  STCSSR(opcode); break;
	case 0x42 :  STCSPC(opcode); break;
	case 0x52 :  NOP(opcode); break;
	case 0x62 :  NOP(opcode); break;
	case 0x72 :  NOP(opcode); break;
	case 0x82 :  STCRBANK(opcode); break;
	case 0x92 :  STCRBANK(opcode); break;
	case 0xa2 :  STCRBANK(opcode); break;
	case 0xb2 :  STCRBANK(opcode); break;
	case 0xc2 :  STCRBANK(opcode); break;
	case 0xd2 :  STCRBANK(opcode); break;
	case 0xe2 :  STCRBANK(opcode); break;
	case 0xf2 :  STCRBANK(opcode); break;
	/* 0x30 */
	case 0x03 :  BSRF(opcode); break;
	case 0x13 :  NOP(opcode); break;
	case 0x23 :  BRAF(opcode); break;
	case 0x33 :  NOP(opcode); break;
	case 0x43 :  NOP(opcode); break;
	case 0x53 :  NOP(opcode); break;
	case 0x63 :  NOP(opcode); break;
	case 0x73 :  NOP(opcode); break;
	case 0x83 :  PREFM(opcode); break;
	case 0x93 :  TODO(opcode); break;
	case 0xa3 :  TODO(opcode); break;
	case 0xb3 :  TODO(opcode); break;
	case 0xc3 :  MOVCAL(opcode); break;
	case 0xd3 :  NOP(opcode); break;
	case 0xe3 :  NOP(opcode); break;
	case 0xf3 :  NOP(opcode); break;
	/* 0x40 */
	case 0x04 :  MOVBS0(opcode); break;
	case 0x14 :  MOVBS0(opcode); break;
	case 0x24 :  MOVBS0(opcode); break;
	case 0x34 :  MOVBS0(opcode); break;
	case 0x44 :  MOVBS0(opcode); break;
	case 0x54 :  MOVBS0(opcode); break;
	case 0x64 :  MOVBS0(opcode); break;
	case 0x74 :  MOVBS0(opcode); break;
	case 0x84 :  MOVBS0(opcode); break;
	case 0x94 :  MOVBS0(opcode); break;
	case 0xa4 :  MOVBS0(opcode); break;
	case 0xb4 :  MOVBS0(opcode); break;
	case 0xc4 :  MOVBS0(opcode); break;
	case 0xd4 :  MOVBS0(opcode); break;
	case 0xe4 :  MOVBS0(opcode); break;
	case 0xf4 :  MOVBS0(opcode); break;
	/* 0x50 */
	case 0x05 :  MOVWS0(opcode); break;
	case 0x15 :  MOVWS0(opcode); break;
	case 0x25 :  MOVWS0(opcode); break;
	case 0x35 :  MOVWS0(opcode); break;
	case 0x45 :  MOVWS0(opcode); break;
	case 0x55 :  MOVWS0(opcode); break;
	case 0x65 :  MOVWS0(opcode); break;
	case 0x75 :  MOVWS0(opcode); break;
	case 0x85 :  MOVWS0(opcode); break;
	case 0x95 :  MOVWS0(opcode); break;
	case 0xa5 :  MOVWS0(opcode); break;
	case 0xb5 :  MOVWS0(opcode); break;
	case 0xc5 :  MOVWS0(opcode); break;
	case 0xd5 :  MOVWS0(opcode); break;
	case 0xe5 :  MOVWS0(opcode); break;
	case 0xf5 :  MOVWS0(opcode); break;
	/* 0x60 */
	case 0x06 :  MOVLS0(opcode); break;
	case 0x16 :  MOVLS0(opcode); break;
	case 0x26 :  MOVLS0(opcode); break;
	case 0x36 :  MOVLS0(opcode); break;
	case 0x46 :  MOVLS0(opcode); break;
	case 0x56 :  MOVLS0(opcode); break;
	case 0x66 :  MOVLS0(opcode); break;
	case 0x76 :  MOVLS0(opcode); break;
	case 0x86 :  MOVLS0(opcode); break;
	case 0x96 :  MOVLS0(opcode); break;
	case 0xa6 :  MOVLS0(opcode); break;
	case 0xb6 :  MOVLS0(opcode); break;
	case 0xc6 :  MOVLS0(opcode); break;
	case 0xd6 :  MOVLS0(opcode); break;
	case 0xe6 :  MOVLS0(opcode); break;
	case 0xf6 :  MOVLS0(opcode); break;
	/* 0x70 */
	case 0x07 :  MULL(opcode); break;
	case 0x17 :  MULL(opcode); break;
	case 0x27 :  MULL(opcode); break;
	case 0x37 :  MULL(opcode); break;
	case 0x47 :  MULL(opcode); break;
	case 0x57 :  MULL(opcode); break;
	case 0x67 :  MULL(opcode); break;
	case 0x77 :  MULL(opcode); break;
	case 0x87 :  MULL(opcode); break;
	case 0x97 :  MULL(opcode); break;
	case 0xa7 :  MULL(opcode); break;
	case 0xb7 :  MULL(opcode); break;
	case 0xc7 :  MULL(opcode); break;
	case 0xd7 :  MULL(opcode); break;
	case 0xe7 :  MULL(opcode); break;
	case 0xf7 :  MULL(opcode); break;
	/* 0x80 */
	case 0x08 :  CLRT(opcode); break;
	case 0x18 :  SETT(opcode); break;
	case 0x28 :  CLRMAC(opcode); break;
	case 0x38 :  LDTLB(opcode); break;
	case 0x48 :  CLRS(opcode); break;
	case 0x58 :  SETS(opcode); break;
	case 0x68 :  NOP(opcode); break;
	case 0x78 :  NOP(opcode); break;
	case 0x88 :  CLRT(opcode); break;
	case 0x98 :  SETT(opcode); break;
	case 0xa8 :  CLRMAC(opcode); break;
	case 0xb8 :  LDTLB(opcode); break;
	case 0xc8 :  CLRS(opcode); break;
	case 0xd8 :  SETS(opcode); break;
	case 0xe8 :  NOP(opcode); break;
	case 0xf8 :  NOP(opcode); break;
	/* 0x90 */
	case 0x09 :  NOP(opcode); break;
	case 0x19 :  DIV0U(opcode); break;
	case 0x29 :  MOVT(opcode); break;
	case 0x39 :  NOP(opcode); break;
	case 0x49 :  NOP(opcode); break;
	case 0x59 :  DIV0U(opcode); break;
	case 0x69 :  MOVT(opcode); break;
	case 0x79 :  NOP(opcode); break;
	case 0x89 :  NOP(opcode); break;
	case 0x99 :  DIV0U(opcode); break;
	case 0xa9 :  MOVT(opcode); break;
	case 0xb9 :  NOP(opcode); break;
	case 0xc9 :  NOP(opcode); break;
	case 0xd9 :  DIV0U(opcode); break;
	case 0xe9 :  MOVT(opcode); break;
	case 0xf9 :  NOP(opcode); break;
	/* 0xa0 */
	case 0x0a :  STSMACH(opcode); break;
	case 0x1a :  STSMACL(opcode); break;
	case 0x2a :  STSPR(opcode); break;
	case 0x3a :  STCSGR(opcode); break;
	case 0x4a :  NOP(opcode); break;
	case 0x5a :  STSFPUL(opcode); break;
	case 0x6a :  STSFPSCR(opcode); break;
	case 0x7a :  STCDBR(opcode); break;
	case 0x8a :  STSMACH(opcode); break;
	case 0x9a :  STSMACL(opcode); break;
	case 0xaa :  STSPR(opcode); break;
	case 0xba :  STCSGR(opcode); break;
	case 0xca :  NOP(opcode); break;
	case 0xda :  STSFPUL(opcode); break;
	case 0xea :  STSFPSCR(opcode); break;
	case 0xfa :  STCDBR(opcode); break;
	/* 0xb0 */
	case 0x0b :  RTS(opcode); break;
	case 0x1b :  SLEEP(opcode); break;
	case 0x2b :  RTE(opcode); break;
	case 0x3b :  NOP(opcode); break;
	case 0x4b :  RTS(opcode); break;
	case 0x5b :  SLEEP(opcode); break;
	case 0x6b :  RTE(opcode); break;
	case 0x7b :  NOP(opcode); break;
	case 0x8b :  RTS(opcode); break;
	case 0x9b :  SLEEP(opcode); break;
	case 0xab :  RTE(opcode); break;
	case 0xbb :  NOP(opcode); break;
	case 0xcb :  RTS(opcode); break;
	case 0xdb :  SLEEP(opcode); break;
	case 0xeb :  RTE(opcode); break;
	case 0xfb :  NOP(opcode); break;
	/* 0xc0 */
	case 0x0c :  MOVBL0(opcode); break;
	case 0x1c :  MOVBL0(opcode); break;
	case 0x2c :  MOVBL0(opcode); break;
	case 0x3c :  MOVBL0(opcode); break;
	case 0x4c :  MOVBL0(opcode); break;
	case 0x5c :  MOVBL0(opcode); break;
	case 0x6c :  MOVBL0(opcode); break;
	case 0x7c :  MOVBL0(opcode); break;
	case 0x8c :  MOVBL0(opcode); break;
	case 0x9c :  MOVBL0(opcode); break;
	case 0xac :  MOVBL0(opcode); break;
	case 0xbc :  MOVBL0(opcode); break;
	case 0xcc :  MOVBL0(opcode); break;
	case 0xdc :  MOVBL0(opcode); break;
	case 0xec :  MOVBL0(opcode); break;
	case 0xfc :  MOVBL0(opcode); break;
	/* 0xd0 */
	case 0x0d :  MOVWL0(opcode); break;
	case 0x1d :  MOVWL0(opcode); break;
	case 0x2d :  MOVWL0(opcode); break;
	case 0x3d :  MOVWL0(opcode); break;
	case 0x4d :  MOVWL0(opcode); break;
	case 0x5d :  MOVWL0(opcode); break;
	case 0x6d :  MOVWL0(opcode); break;
	case 0x7d :  MOVWL0(opcode); break;
	case 0x8d :  MOVWL0(opcode); break;
	case 0x9d :  MOVWL0(opcode); break;
	case 0xad :  MOVWL0(opcode); break;
	case 0xbd :  MOVWL0(opcode); break;
	case 0xcd :  MOVWL0(opcode); break;
	case 0xdd :  MOVWL0(opcode); break;
	case 0xed :  MOVWL0(opcode); break;
	case 0xfd :  MOVWL0(opcode); break;
	/* 0xe0 */
	case 0x0e :  MOVLL0(opcode); break;
	case 0x1e :  MOVLL0(opcode); break;
	case 0x2e :  MOVLL0(opcode); break;
	case 0x3e :  MOVLL0(opcode); break;
	case 0x4e :  MOVLL0(opcode); break;
	case 0x5e :  MOVLL0(opcode); break;
	case 0x6e :  MOVLL0(opcode); break;
	case 0x7e :  MOVLL0(opcode); break;
	case 0x8e :  MOVLL0(opcode); break;
	case 0x9e :  MOVLL0(opcode); break;
	case 0xae :  MOVLL0(opcode); break;
	case 0xbe :  MOVLL0(opcode); break;
	case 0xce :  MOVLL0(opcode); break;
	case 0xde :  MOVLL0(opcode); break;
	case 0xee :  MOVLL0(opcode); break;
	case 0xfe :  MOVLL0(opcode); break;
	/* 0xf0 */
	case 0x0f :  MAC_L(opcode); break;
	case 0x1f :  MAC_L(opcode); break;
	case 0x2f :  MAC_L(opcode); break;
	case 0x3f :  MAC_L(opcode); break;
	case 0x4f :  MAC_L(opcode); break;
	case 0x5f :  MAC_L(opcode); break;
	case 0x6f :  MAC_L(opcode); break;
	case 0x7f :  MAC_L(opcode); break;
	case 0x8f :  MAC_L(opcode); break;
	case 0x9f :  MAC_L(opcode); break;
	case 0xaf :  MAC_L(opcode); break;
	case 0xbf :  MAC_L(opcode); break;
	case 0xcf :  MAC_L(opcode); break;
	case 0xdf :  MAC_L(opcode); break;
	case 0xef :  MAC_L(opcode); break;
	case 0xff :  MAC_L(opcode); break;
	}
};

static inline void execute_one_4000(const UINT16 opcode)
{
	switch (opcode & 0xff) {
	/* 0x00 */
	case 0x00 :  SHLL(opcode); break;
	case 0x10 :  DT(opcode); break;
	case 0x20 :  SHAL(opcode); break;
	case 0x30 :  NOP(opcode); break;
	case 0x40 :  SHLL(opcode); break;
	case 0x50 :  DT(opcode); break;
	case 0x60 :  SHAL(opcode); break;
	case 0x70 :  NOP(opcode); break;
	case 0x80 :  SHLL(opcode); break;
	case 0x90 :  DT(opcode); break;
	case 0xa0 :  SHAL(opcode); break;
	case 0xb0 :  NOP(opcode); break;
	case 0xc0 :  SHLL(opcode); break;
	case 0xd0 :  DT(opcode); break;
	case 0xe0 :  SHAL(opcode); break;
	case 0xf0 :  NOP(opcode); break;
	/* 0x10 */
	case 0x01 :  SHLR(opcode); break;
	case 0x11 :  CMPPZ(opcode); break;
	case 0x21 :  SHAR(opcode); break;
	case 0x31 :  NOP(opcode); break;
	case 0x41 :  SHLR(opcode); break;
	case 0x51 :  CMPPZ(opcode); break;
	case 0x61 :  SHAR(opcode); break;
	case 0x71 :  NOP(opcode); break;
	case 0x81 :  SHLR(opcode); break;
	case 0x91 :  CMPPZ(opcode); break;
	case 0xa1 :  SHAR(opcode); break;
	case 0xb1 :  NOP(opcode); break;
	case 0xc1 :  SHLR(opcode); break;
	case 0xd1 :  CMPPZ(opcode); break;
	case 0xe1 :  SHAR(opcode); break;
	case 0xf1 :  NOP(opcode); break;
	/* 0x20 */
	case 0x02 :  STSMMACH(opcode); break;
	case 0x12 :  STSMMACL(opcode); break;
	case 0x22 :  STSMPR(opcode); break;
	case 0x32 :  STCMSGR(opcode); break;
	case 0x42 :  NOP(opcode); break;
	case 0x52 :  STSMFPUL(opcode); break;
	case 0x62 :  STSMFPSCR(opcode); break;
	case 0x72 :  NOP(opcode); break;
	case 0x82 :  NOP(opcode); break;
	case 0x92 :  NOP(opcode); break;
	case 0xa2 :  NOP(opcode); break;
	case 0xb2 :  NOP(opcode); break;
	case 0xc2 :  NOP(opcode); break;
	case 0xd2 :  NOP(opcode); break;
	case 0xe2 :  NOP(opcode); break;
	case 0xf2 :  STCMDBR(opcode); break;
	/* 0x30 */
	case 0x03 :  STCMSR(opcode); break;
	case 0x13 :  STCMGBR(opcode); break;
	case 0x23 :  STCMVBR(opcode); break;
	case 0x33 :  STCMSSR(opcode); break;
	case 0x43 :  STCMSPC(opcode); break;
	case 0x53 :  NOP(opcode); break;
	case 0x63 :  NOP(opcode); break;
	case 0x73 :  NOP(opcode); break;
	case 0x83 :  STCMRBANK(opcode); break;
	case 0x93 :  STCMRBANK(opcode); break;
	case 0xa3 :  STCMRBANK(opcode); break;
	case 0xb3 :  STCMRBANK(opcode); break;
	case 0xc3 :  STCMRBANK(opcode); break;
	case 0xd3 :  STCMRBANK(opcode); break;
	case 0xe3 :  STCMRBANK(opcode); break;
	case 0xf3 :  STCMRBANK(opcode); break;
	/* 0x40 */
	case 0x04 :  ROTL(opcode); break;
	case 0x14 :  NOP(opcode); break;
	case 0x24 :  ROTCL(opcode); break;
	case 0x34 :  NOP(opcode); break;
	case 0x44 :  ROTL(opcode); break;
	case 0x54 :  NOP(opcode); break;
	case 0x64 :  ROTCL(opcode); break;
	case 0x74 :  NOP(opcode); break;
	case 0x84 :  ROTL(opcode); break;
	case 0x94 :  NOP(opcode); break;
	case 0xa4 :  ROTCL(opcode); break;
	case 0xb4 :  NOP(opcode); break;
	case 0xc4 :  ROTL(opcode); break;
	case 0xd4 :  NOP(opcode); break;
	case 0xe4 :  ROTCL(opcode); break;
	case 0xf4 :  NOP(opcode); break;
	/* 0x50 */
	case 0x05 :  ROTR(opcode); break;
	case 0x15 :  CMPPL(opcode); break;
	case 0x25 :  ROTCR(opcode); break;
	case 0x35 :  NOP(opcode); break;
	case 0x45 :  ROTR(opcode); break;
	case 0x55 :  CMPPL(opcode); break;
	case 0x65 :  ROTCR(opcode); break;
	case 0x75 :  NOP(opcode); break;
	case 0x85 :  ROTR(opcode); break;
	case 0x95 :  CMPPL(opcode); break;
	case 0xa5 :  ROTCR(opcode); break;
	case 0xb5 :  NOP(opcode); break;
	case 0xc5 :  ROTR(opcode); break;
	case 0xd5 :  CMPPL(opcode); break;
	case 0xe5 :  ROTCR(opcode); break;
	case 0xf5 :  NOP(opcode); break;
	/* 0x60 */
	case 0x06 :  LDSMMACH(opcode); break;
	case 0x16 :  LDSMMACL(opcode); break;
	case 0x26 :  LDSMPR(opcode); break;
	case 0x36 :  NOP(opcode); break;
	case 0x46 :  NOP(opcode); break;
	case 0x56 :  LDSMFPUL(opcode); break;
	case 0x66 :  LDSMFPSCR(opcode); break;
	case 0x76 :  NOP(opcode); break;
	case 0x86 :  NOP(opcode); break;
	case 0x96 :  NOP(opcode); break;
	case 0xa6 :  NOP(opcode); break;
	case 0xb6 :  NOP(opcode); break;
	case 0xc6 :  NOP(opcode); break;
	case 0xd6 :  NOP(opcode); break;
	case 0xe6 :  NOP(opcode); break;
	case 0xf6 :  LDCMDBR(opcode); break;
	/* 0x70 */
	case 0x07 :  LDCMSR(opcode); break;
	case 0x17 :  LDCMGBR(opcode); break;
	case 0x27 :  LDCMVBR(opcode); break;
	case 0x37 :  LDCMSSR(opcode); break;
	case 0x47 :  LDCMSPC(opcode); break;
	case 0x57 :  NOP(opcode); break;
	case 0x67 :  NOP(opcode); break;
	case 0x77 :  NOP(opcode); break;
	case 0x87 :  LDCMRBANK(opcode); break;
	case 0x97 :  LDCMRBANK(opcode); break;
	case 0xa7 :  LDCMRBANK(opcode); break;
	case 0xb7 :  LDCMRBANK(opcode); break;
	case 0xc7 :  LDCMRBANK(opcode); break;
	case 0xd7 :  LDCMRBANK(opcode); break;
	case 0xe7 :  LDCMRBANK(opcode); break;
	case 0xf7 :  LDCMRBANK(opcode); break;
	/* 0x80 */
	case 0x08 :  SHLL2(opcode); break;
	case 0x18 :  SHLL8(opcode); break;
	case 0x28 :  SHLL16(opcode); break;
	case 0x38 :  NOP(opcode); break;
	case 0x48 :  SHLL2(opcode); break;
	case 0x58 :  SHLL8(opcode); break;
	case 0x68 :  SHLL16(opcode); break;
	case 0x78 :  NOP(opcode); break;
	case 0x88 :  SHLL2(opcode); break;
	case 0x98 :  SHLL8(opcode); break;
	case 0xa8 :  SHLL16(opcode); break;
	case 0xb8 :  NOP(opcode); break;
	case 0xc8 :  SHLL2(opcode); break;
	case 0xd8 :  SHLL8(opcode); break;
	case 0xe8 :  SHLL16(opcode); break;
	case 0xf8 :  NOP(opcode); break;
	/* 0x90 */
	case 0x09 :  SHLR2(opcode); break;
	case 0x19 :  SHLR8(opcode); break;
	case 0x29 :  SHLR16(opcode); break;
	case 0x39 :  NOP(opcode); break;
	case 0x49 :  SHLR2(opcode); break;
	case 0x59 :  SHLR8(opcode); break;
	case 0x69 :  SHLR16(opcode); break;
	case 0x79 :  NOP(opcode); break;
	case 0x89 :  SHLR2(opcode); break;
	case 0x99 :  SHLR8(opcode); break;
	case 0xa9 :  SHLR16(opcode); break;
	case 0xb9 :  NOP(opcode); break;
	case 0xc9 :  SHLR2(opcode); break;
	case 0xd9 :  SHLR8(opcode); break;
	case 0xe9 :  SHLR16(opcode); break;
	case 0xf9 :  NOP(opcode); break;
	/* 0xa0 */
	case 0x0a :  LDSMACH(opcode); break;
	case 0x1a :  LDSMACL(opcode); break;
	case 0x2a :  LDSPR(opcode); break;
	case 0x3a :  NOP(opcode); break;
	case 0x4a :  NOP(opcode); break;
	case 0x5a :  LDSFPUL(opcode); break;
	case 0x6a :  LDSFPSCR(opcode); break;
	case 0x7a :  NOP(opcode); break;
	case 0x8a :  NOP(opcode); break;
	case 0x9a :  NOP(opcode); break;
	case 0xaa :  NOP(opcode); break;
	case 0xba :  NOP(opcode); break;
	case 0xca :  NOP(opcode); break;
	case 0xda :  NOP(opcode); break;
	case 0xea :  NOP(opcode); break;
	case 0xfa :  LDCDBR(opcode); break;
	/* 0xb0 */
	case 0x0b :  JSR(opcode); break;
	case 0x1b :  TAS(opcode); break;
	case 0x2b :  JMP(opcode); break;
	case 0x3b :  NOP(opcode); break;
	case 0x4b :  JSR(opcode); break;
	case 0x5b :  TAS(opcode); break;
	case 0x6b :  JMP(opcode); break;
	case 0x7b :  NOP(opcode); break;
	case 0x8b :  JSR(opcode); break;
	case 0x9b :  TAS(opcode); break;
	case 0xab :  JMP(opcode); break;
	case 0xbb :  NOP(opcode); break;
	case 0xcb :  JSR(opcode); break;
	case 0xdb :  TAS(opcode); break;
	case 0xeb :  JMP(opcode); break;
	case 0xfb :  NOP(opcode); break;
	/* 0xc0 */
	case 0x0c :  SHAD(opcode); break;
	case 0x1c :  SHAD(opcode); break;
	case 0x2c :  SHAD(opcode); break;
	case 0x3c :  SHAD(opcode); break;
	case 0x4c :  SHAD(opcode); break;
	case 0x5c :  SHAD(opcode); break;
	case 0x6c :  SHAD(opcode); break;
	case 0x7c :  SHAD(opcode); break;
	case 0x8c :  SHAD(opcode); break;
	case 0x9c :  SHAD(opcode); break;
	case 0xac :  SHAD(opcode); break;
	case 0xbc :  SHAD(opcode); break;
	case 0xcc :  SHAD(opcode); break;
	case 0xdc :  SHAD(opcode); break;
	case 0xec :  SHAD(opcode); break;
	case 0xfc :  SHAD(opcode); break;
	/* 0xd0 */
	case 0x0d :  SHLD(opcode); break;
	case 0x1d :  SHLD(opcode); break;
	case 0x2d :  SHLD(opcode); break;
	case 0x3d :  SHLD(opcode); break;
	case 0x4d :  SHLD(opcode); break;
	case 0x5d :  SHLD(opcode); break;
	case 0x6d :  SHLD(opcode); break;
	case 0x7d :  SHLD(opcode); break;
	case 0x8d :  SHLD(opcode); break;
	case 0x9d :  SHLD(opcode); break;
	case 0xad :  SHLD(opcode); break;
	case 0xbd :  SHLD(opcode); break;
	case 0xcd :  SHLD(opcode); break;
	case 0xdd :  SHLD(opcode); break;
	case 0xed :  SHLD(opcode); break;
	case 0xfd :  SHLD(opcode); break;
	/* 0xe0 */
	case 0x0e :  LDCSR(opcode); break;
	case 0x1e :  LDCGBR(opcode); break;
	case 0x2e :  LDCVBR(opcode); break;
	case 0x3e :  LDCSSR(opcode); break;
	case 0x4e :  LDCSPC(opcode); break;
	case 0x5e :  NOP(opcode); break;
	case 0x6e :  NOP(opcode); break;
	case 0x7e :  NOP(opcode); break;
	case 0x8e :  LDCRBANK(opcode); break;
	case 0x9e :  LDCRBANK(opcode); break;
	case 0xae :  LDCRBANK(opcode); break;
	case 0xbe :  LDCRBANK(opcode); break;
	case 0xce :  LDCRBANK(opcode); break;
	case 0xde :  LDCRBANK(opcode); break;
	case 0xee :  LDCRBANK(opcode); break;
	case 0xfe :  LDCRBANK(opcode); break;
	/* 0xf0 */
	case 0x0f :  MAC_W(opcode); break;
	case 0x1f :  MAC_W(opcode); break;
	case 0x2f :  MAC_W(opcode); break;
	case 0x3f :  MAC_W(opcode); break;
	case 0x4f :  MAC_W(opcode); break;
	case 0x5f :  MAC_W(opcode); break;
	case 0x6f :  MAC_W(opcode); break;
	case 0x7f :  MAC_W(opcode); break;
	case 0x8f :  MAC_W(opcode); break;
	case 0x9f :  MAC_W(opcode); break;
	case 0xaf :  MAC_W(opcode); break;
	case 0xbf :  MAC_W(opcode); break;
	case 0xcf :  MAC_W(opcode); break;
	case 0xdf :  MAC_W(opcode); break;
	case 0xef :  MAC_W(opcode); break;
	case 0xff :  MAC_W(opcode); break;
	}
}

static inline void execute_one(const UINT16 opcode)
{
	switch (opcode & 0xf000) {
	case 0x0000 :
		execute_one_0000(opcode);
		break;

	case 0x1000 :
		MOVLS4(opcode);
		break;

	case 0x2000 :
		switch (opcode & 0x0f) {
		case 0x00 :  MOVBS(opcode); break;
		case 0x01 :  MOVWS(opcode); break;
		case 0x02 :  MOVLS(opcode); break;
		case 0x03 :  NOP(opcode); break;
		case 0x04 :  MOVBM(opcode); break;
		case 0x05 :  MOVWM(opcode); break;
		case 0x06 :  MOVLM(opcode); break;
		case 0x07 :  DIV0S(opcode); break;
		case 0x08 :  TST(opcode); break;
		case 0x09 :  AND(opcode); break;
		case 0x0a :  XOR(opcode); break;
		case 0x0b :  OR(opcode); break;
		case 0x0c :  CMPSTR(opcode); break;
		case 0x0d :  XTRCT(opcode); break;
		case 0x0e :  MULU(opcode); break;
		case 0x0f :  MULS(opcode); break;
		}
		break;

	case 0x3000 :
		switch (opcode & 0x0f) {
		case 0x00 :  CMPEQ(opcode); break;
		case 0x01 :  NOP(opcode); break;
		case 0x02 :  CMPHS(opcode); break;
		case 0x03 :  CMPGE(opcode); break;
		case 0x04 :  DIV1(opcode); break;
		case 0x05 :  DMULU(opcode); break;
		case 0x06 :  CMPHI(opcode); break;
		case 0x07 :  CMPGT(opcode); break;
		case 0x08 :  SUB(opcode); break;
		case 0x09 :  NOP(opcode); break;
		case 0x0a :  SUBC(opcode); break;
		case 0x0b :  SUBV(opcode); break;
		case 0x0c :  ADD(opcode); break;
		case 0x0d :  DMULS(opcode); break;
		case 0x0e :  ADDC(opcode); break;
		case 0x0f :  ADDV(opcode); break;
		}
		break;

	case 0x4000 :
		execute_one_4000(opcode);
		break;

	case 0x5000 :
		MOVLL4(opcode);
		break;

	case 0x6000 :
		switch (opcode & 0x0f) {
		case 0x00 :  MOVBL(opcode); break;
		case 0x01 :  MOVWL(opcode); break;
		case 0x02 :  MOVLL(opcode); break;
		case 0x03 :  MOV(opcode); break;
		case 0x04 :  MOVBP(opcode); break;
		case 0x05 :  MOVWP(opcode); break;
		case 0x06 :  MOVLP(opcode); break;
		case 0x07 :  NOT(opcode); break;
		case 0x08 :  SWAPB(opcode); break;
		case 0x09 :  SWAPW(opcode); break;
		case 0x0a :  NEGC(opcode); break;
		case 0x0b :  NEG(opcode); break;
		case 0x0c :  EXTUB(opcode); break;
		case 0x0d :  EXTUW(opcode); break;
		case 0x0e :  EXTSB(opcode); break;
		case 0x0f :  EXTSW(opcode); break;
		}
		break;

	case 0x7000 :
		ADDI(opcode);
		break;

	case 0x8000 :
		switch ((opcode >> 8) & 0x0f) {
		case 0x00 :  MOVBS4(opcode); break;
		case 0x01 :  MOVWS4(opcode); break;
		case 0x02 :  NOP(opcode); break;
		case 0x03 :  NOP(opcode); break;
		case 0x04 :  MOVBL4(opcode); break;
		case 0x05 :  MOVWL4(opcode); break;
		case 0x06 :  NOP(opcode); break;
		case 0x07 :  NOP(opcode); break;
		case 0x08 :  CMPIM(opcode); break;
		case 0x09 :  BT(opcode); break;
		case 0x0a :  NOP(opcode); break;
		case 0x0b :  BF(opcode); break;
		case 0x0c :  NOP(opcode); break;
		case 0x0d :  BTS(opcode); break;
		case 0x0e :  NOP(opcode); break;
		case 0x0f :  BFS(opcode); break;
		}
		break;

	case 0x9000 :
		MOVWI(opcode);
		break;

	case 0xa000 :
		BRA(opcode);
		break;

	case 0xb000 :
		BSR(opcode);
		break;

	case 0xc000 :
		switch ((opcode >> 8) & 0x0f) {
		case 0x00 :  MOVBSG(opcode); break;
		case 0x01 :  MOVWSG(opcode); break;
		case 0x02 :  MOVLSG(opcode); break;
		case 0x03 :  TRAPA(opcode); break;
		case 0x04 :  MOVBLG(opcode); break;
		case 0x05 :  MOVWLG(opcode); break;
		case 0x06 :  MOVLLG(opcode); break;
		case 0x07 :  MOVA(opcode); break;
		case 0x08 :  TSTI(opcode); break;
		case 0x09 :  ANDI(opcode); break;
		case 0x0a :  XORI(opcode); break;
		case 0x0b :  ORI(opcode); break;
		case 0x0c :  TSTM(opcode); break;
		case 0x0d :  ANDM(opcode); break;
		case 0x0e :  XORM(opcode); break;
		case 0x0f :  ORM(opcode); break;
		}
		break;

	case 0xd000 :
		MOVLI(opcode);
		break;

	case 0xe000 :
		MOVI(opcode);
		break;

	case 0xf000 :
		switch (opcode & 0x0f) {
		case 0x00 :  FADD(opcode); break;
		case 0x01 :  FSUB(opcode); break;
		case 0x02 :  FMUL(opcode); break;
		case 0x03 :  FDIV(opcode); break;
		case 0x04 :  FCMP_EQ(opcode); break;
		case 0x05 :  FCMP_GT(opcode); break;
		case 0x06 :  FMOVS0FR(opcode); break;
		case 0x07 :  FMOVFRS0(opcode); break;
		case 0x08 :  FMOVMRFR(opcode); break;
		case 0x09 :  FMOVMRIFR(opcode); break;
		case 0x0a :  FMOVFRMR(opcode); break;
		case 0x0b :  FMOVFRMDR(opcode); break;
		case 0x0c :  FMOVFR(opcode); break;
		case 0x0d :  op1111_0x13(opcode); break;
		case 0x0e :  FMAC(opcode); break;
		case 0x0f :  dbreak(opcode); break;
		}
		break;
	}
}

static inline int sh4_execute_opcode(UINT16 opcode)
{
	int irq;

	execute_one(opcode);
	/* Remember the request before the interrupt handler can clear it. */
	irq = sh4.test_irq;
	if (irq && !sh4.delay)
		sh4_check_pending_irq("sh4_execute");
	sh4.sh4_icount--;
	return irq;
}

#include "sh4jit.c"

/** Integer registers and cycles at the last poll, see sh4_skip_poll(). */
static struct {
	int valid;
	int icount;
	UINT8 regs[offsetof(struct sh4_state, fr)];
} sh4_poll;

/**
 * Skip the turns of a loop that waits for a change of a shared memory. It must
 * be called at every read of that memory, with the address of the instruction
 * that reads it in the loop, and the return address, or 0 to accept any.
 *
 * Nothing outside the running CPU acts before the end of the timeslice. If two
 * reads in a row of the same timeslice come from the loop and find the same
 * registers, all the next turns are equal. They are skipped whole, to keep the
 * same cycles and the same point of the loop at the end of the timeslice.
 *
 * A loop that counts its turns in memory must not be given, because the count
 * is not seen here. The FPU registers are not compared: a loop can use them for
 * a timeout on a hardware timer, noticed at most one timeslice later.
 */
void sh4_skip_poll(UINT32 pc, UINT32 pr)
{
	if (sh4.ppc != pc || (pr && sh4.pr != pr)) {
		sh4_poll.valid = 0;
		return;
	}
	if (sh4_poll.valid && !memcmp(sh4_poll.regs, &sh4, sizeof(sh4_poll.regs))) {
		int cycles = sh4_poll.icount - sh4.sh4_icount;
		if (cycles > 0 && sh4.sh4_icount > cycles)
			sh4.sh4_icount -= (sh4.sh4_icount - 1) / cycles * cycles;
	} else
		memcpy(sh4_poll.regs, &sh4, sizeof(sh4_poll.regs));
	sh4_poll.icount = sh4.sh4_icount;
	sh4_poll.valid = 1;
}

/**
 * Execute cycles - returns number of cycles actually run
 */
static int sh4_execute(int cycles)
{
	sh4_poll.valid = 0;
	sh4.sh4_icount = cycles;
	if (sh4.cpu_off) {
		sh4.sh4_icount = 0;
		return cycles;
	}

	sh4_jit_prepare();
	sh4_update_rounding();
	while (sh4.sh4_icount > 0) {
		UINT16 opcode;
		if (sh4_jit_run())
			continue;
		sh4.ppc = sh4.delay ? sh4.delay : sh4.pc;
		CALL_MAME_DEBUG;
		opcode = RW(sh4.ppc & AM);
		if (sh4.delay)
			sh4.delay = 0;
		else
			sh4.pc += 2;

		sh4_execute_opcode(opcode);
	}

	/* the rest of the emulator expects the default mode */
	if (sh4.jit_flags & SH4_JIT_TOUKON4_EXACT_FPU)
		fesetround(FE_TONEAREST);
	return cycles - sh4.sh4_icount;
}

/**
 * The clocks and the fast RAM are the configuration of the driver, and the
 * timers are saved by the core. The translated blocks are discarded at the
 * load, as they are of the replaced code.
 */
static void sh4_register_state(int index)
{
	state_save_register_item("sh4", index, sh4.ppc);
	state_save_register_item("sh4", index, sh4.pc);
	state_save_register_item("sh4", index, sh4.spc);
	state_save_register_item("sh4", index, sh4.pr);
	state_save_register_item("sh4", index, sh4.sr);
	state_save_register_item("sh4", index, sh4.ssr);
	state_save_register_item("sh4", index, sh4.gbr);
	state_save_register_item("sh4", index, sh4.vbr);
	state_save_register_item("sh4", index, sh4.mach);
	state_save_register_item("sh4", index, sh4.macl);
	state_save_register_item("sh4", index, sh4.sgr);
	state_save_register_item("sh4", index, sh4.ea);
	state_save_register_item("sh4", index, sh4.delay);
	state_save_register_item("sh4", index, sh4.cpu_off);
	state_save_register_item("sh4", index, sh4.pending_irq);
	state_save_register_item("sh4", index, sh4.test_irq);
	state_save_register_item("sh4", index, sh4.fpscr);
	state_save_register_item("sh4", index, sh4.fpul);
	state_save_register_item("sh4", index, sh4.dbr);
	state_save_register_item_array("sh4", index, sh4.r);
	state_save_register_item_array("sh4", index, sh4.fr);
	state_save_register_item_array("sh4", index, sh4.xf);
	state_save_register_item_array("sh4", index, sh4.exception_priority);
	state_save_register_item_array("sh4", index, sh4.exception_requesting);
	state_save_register_item_array("sh4", index, sh4.irq_line_state);
	state_save_register_item_2d_array("sh4", index, sh4.rbnk);
	state_save_register_item_pointer("sh4", index, sh4.m, SH4_INTERNAL_SIZE);
	state_save_register_item_pointer("sh4", index, sh4.ocram, SH4_OCRAM_SIZE / sizeof(sh4.ocram[0]));
	state_save_register_item("sh4", index, sh4.SH4_TSTR);
	state_save_register_item("sh4", index, sh4.SH4_TCNT0);
	state_save_register_item("sh4", index, sh4.SH4_TCNT1);
	state_save_register_item("sh4", index, sh4.SH4_TCNT2);
	state_save_register_item("sh4", index, sh4.SH4_TCR0);
	state_save_register_item("sh4", index, sh4.SH4_TCR1);
	state_save_register_item("sh4", index, sh4.SH4_TCR2);
	state_save_register_item("sh4", index, sh4.SH4_TCOR0);
	state_save_register_item("sh4", index, sh4.SH4_TCOR1);
	state_save_register_item("sh4", index, sh4.SH4_TCOR2);
	state_save_register_item("sh4", index, sh4.SH4_TOCR);
	state_save_register_item("sh4", index, sh4.SH4_TCPR2);
	state_save_register_item("sh4", index, sh4.SH4_IPRA);
	state_save_register_item("sh4", index, sh4.SH4_IPRC);
	state_save_register_item("sh4", index, sh4.SH4_SAR0);
	state_save_register_item("sh4", index, sh4.SH4_SAR1);
	state_save_register_item("sh4", index, sh4.SH4_SAR2);
	state_save_register_item("sh4", index, sh4.SH4_SAR3);
	state_save_register_item("sh4", index, sh4.SH4_DAR0);
	state_save_register_item("sh4", index, sh4.SH4_DAR1);
	state_save_register_item("sh4", index, sh4.SH4_DAR2);
	state_save_register_item("sh4", index, sh4.SH4_DAR3);
	state_save_register_item("sh4", index, sh4.SH4_CHCR0);
	state_save_register_item("sh4", index, sh4.SH4_CHCR1);
	state_save_register_item("sh4", index, sh4.SH4_CHCR2);
	state_save_register_item("sh4", index, sh4.SH4_CHCR3);
	state_save_register_item("sh4", index, sh4.SH4_DMATCR0);
	state_save_register_item("sh4", index, sh4.SH4_DMATCR1);
	state_save_register_item("sh4", index, sh4.SH4_DMATCR2);
	state_save_register_item("sh4", index, sh4.SH4_DMATCR3);
	state_save_register_item("sh4", index, sh4.SH4_DMAOR);
	state_save_register_item("sh4", index, sh4.nmi_line_state);
	state_save_register_item("sh4", index, sh4.sleep_mode);
	state_save_register_item("sh4", index, sh4.irln);
	state_save_register_item("sh4", index, sh4.internal_irq_level);
	state_save_register_item("sh4", index, sh4.internal_irq_vector);
	state_save_register_item_array("sh4", index, sh4.scif_tx);
	state_save_register_item_array("sh4", index, sh4.scif_rx);
	state_save_register_item("sh4", index, sh4.scif_tx_count);
	state_save_register_item("sh4", index, sh4.scif_rx_count);
	state_save_register_item("sh4", index, sh4.scif_transmitting);
	state_save_register_item("sh4", index, sh4.scif_break);
	state_save_register_item("sh4", index, sh4.scif_status_last_read);
	state_save_register_item("sh4", index, sh4.refresh_anchor);
	state_save_register_item_array("sh4", index, sh4.dma_timer_active);
	state_save_register_item_array("sh4", index, sh4.dma_source);
	state_save_register_item_array("sh4", index, sh4.dma_destination);
	state_save_register_item_array("sh4", index, sh4.dma_count);
	state_save_register_item_array("sh4", index, sh4.dma_wordsize);
	state_save_register_item_array("sh4", index, sh4.dma_source_increment);
	state_save_register_item_array("sh4", index, sh4.dma_destination_increment);
	state_save_register_item_array("sh4", index, sh4.dma_mode);
	state_save_register_item("sh4", index, sh4.fpu_sz);
	state_save_register_item("sh4", index, sh4.fpu_pr);
	state_save_register_item("sh4", index, sh4.ioport16_pullup);
	state_save_register_item("sh4", index, sh4.ioport16_direction);
	state_save_register_item("sh4", index, sh4.ioport4_pullup);
	state_save_register_item("sh4", index, sh4.ioport4_direction);
	state_save_register_item("sh4", index, sh4.sh4_mmu_enabled);
	state_save_register_item_array("sh4", index, sh4.sh4_tlb_address);
	state_save_register_item_array("sh4", index, sh4.sh4_tlb_data);
	state_save_register_func_postload(sh4_jit_invalidate_all);
}

static void sh4_init(int index, int clock, const void* config, int (*irqcallback)(int))
{
	static const int bus_div[8] = { 4, 6, 3, 3, 2, 2, 4, 4 };
	static const int peripheral_div[8] = { 4, 6, 6, 6, 4, 4, 4, 4 };
	const struct sh4_config* pins = config;
	unsigned mode = pins ? pins->mode_pins : 0x85;
	int i;

	memset(&sh4, 0, sizeof(sh4));
	sh4.cpu_clock = clock;
	sh4.bus_clock = clock / bus_div[mode & 7];
	sh4.pm_clock = clock / peripheral_div[mode & 7];
	sh4.is_slave = !(mode & 0x80);
	sh4.cpunum = index;
	sh4.irq_callback = irqcallback;
	sh4.m = auto_malloc(SH4_INTERNAL_SIZE * sizeof(UINT32));
	sh4.ocram = auto_malloc(SH4_OCRAM_SIZE);
	memset(sh4.ocram, 0, SH4_OCRAM_SIZE);
	for (i = 0; i < 3; i++)
		sh4.timer[i] = timer_alloc(sh4_tmu_timer);
	for (i = 0; i < 4; i++)
		sh4.dma_timer[i] = timer_alloc(sh4_dma_timer);
	sh4.rtc_timer = timer_alloc(sh4_rtc_timer);
	sh4.scif_timer = timer_alloc(sh4_scif_timer);
	sh4.scif_break_timer = timer_alloc(sh4_scif_timer);
	sh4_register_state(index);
}

static void sh4_reset(void)
{
	int i;

	/*
	 * Another CPU may have replaced the program while this one was held in
	 * reset, like the Hikaru boot does, and the caches are lost anyway.
	 */
	sh4_jit_invalidate_all();

	/* Preserve configuration and timer handles across reset. */
	sh4.pc = 0xa0000000;
	sh4.ppc = sh4.pc;
	sh4.spc = sh4.pr = sh4.ssr = sh4.sgr = sh4.gbr = sh4.vbr = 0;
	sh4.mach = sh4.macl = sh4.fpul = sh4.dbr = sh4.ea = sh4.delay = 0;
	sh4.sr = 0x700000f0;
	sh4.fpscr = 0x00040001;
	sh4.fpu_sz = sh4.fpu_pr = sh4.sleep_mode = sh4.cpu_off = 0;
	memset(sh4.r, 0, sizeof(sh4.r));
	memset(sh4.rbnk, 0, sizeof(sh4.rbnk));
	memset(sh4.fr, 0, sizeof(sh4.fr));
	memset(sh4.xf, 0, sizeof(sh4.xf));
	sh4.r[15] = RL(4);
	memset(sh4.m, 0, SH4_INTERNAL_SIZE * sizeof(UINT32));
	sh4.m[RCR2] = 9;
	sh4.m[SCSSR1] = 0x84;
	sh4.SH4_IPRA = sh4.SH4_IPRC = 0;
	sh4.SH4_TSTR = sh4.SH4_TOCR = sh4.SH4_TCPR2 = 0;
	sh4.SH4_TCR0 = sh4.SH4_TCR1 = sh4.SH4_TCR2 = 0;
	sh4.SH4_TCNT0 = sh4.SH4_TCNT1 = sh4.SH4_TCNT2 = 0xffffffff;
	sh4.SH4_TCOR0 = sh4.SH4_TCOR1 = sh4.SH4_TCOR2 = 0xffffffff;
	sh4.SH4_SAR0 = sh4.SH4_SAR1 = sh4.SH4_SAR2 = sh4.SH4_SAR3 = 0;
	sh4.SH4_DAR0 = sh4.SH4_DAR1 = sh4.SH4_DAR2 = sh4.SH4_DAR3 = 0;
	sh4.SH4_DMATCR0 = sh4.SH4_DMATCR1 = sh4.SH4_DMATCR2 = sh4.SH4_DMATCR3 = 0;
	sh4.SH4_CHCR0 = sh4.SH4_CHCR1 = sh4.SH4_CHCR2 = sh4.SH4_CHCR3 = sh4.SH4_DMAOR = 0;
	memset(sh4.dma_timer_active, 0, sizeof(sh4.dma_timer_active));
	memset(sh4.exception_requesting, 0, sizeof(sh4.exception_requesting));
	memset(sh4.irq_line_state, 0, sizeof(sh4.irq_line_state));
	sh4_default_exception_priorities();
	sh4.nmi_line_state = sh4.pending_irq = sh4.test_irq = 0;
	sh4.internal_irq_level = -1;
	sh4.internal_irq_vector = 0;
	sh4.ioport16_pullup = sh4.ioport16_direction = sh4.ioport4_pullup = sh4.ioport4_direction = 0;
	sh4.irln = 15;
	sh4.sh4_mmu_enabled = 0;
	memset(sh4.sh4_tlb_address, 0, sizeof(sh4.sh4_tlb_address));
	memset(sh4.sh4_tlb_data, 0, sizeof(sh4.sh4_tlb_data));
	for (i = 0; i < 3; i++)
		sh4_adjust_timer(sh4.timer[i], TIME_NEVER, i);
	for (i = 0; i < 4; i++)
		sh4_adjust_timer(sh4.dma_timer[i], TIME_NEVER, i);
	sh4_adjust_timer(sh4.rtc_timer, TIME_IN_HZ(128), 0);
	sh4_scif_reset();
}

static void sh4_get_context(void* dst)
{
	if (dst)
		memcpy(dst, &sh4, sizeof(sh4));
}

static void sh4_set_context(void* src)
{
	if (src)
		memcpy(&sh4, src, sizeof(sh4));
}

void sh4_set_irln_input(int cpunum, int value)
{
	cpuintrf_push_context(cpunum);
	sh4_set_irln(value);
	cpuintrf_pop_context();
}

void sh4_set_fastram(int cpunum, UINT32 start, UINT32 end, UINT32 mirror, UINT64* base)
{
	/* Keep accesses on the memory bus when the debugger can watch them. */
#ifdef MAME_DEBUG
	if (debug_watch_active)
		return;
#endif
	if (Machine->debug_mode)
		return;

	cpuintrf_push_context(cpunum);
	sh4.fastram = (UINT8*)base;
	sh4.fastram_start = start;
	sh4.fastram_end = end;
	sh4.fastram_mirror = mirror;
	cpuintrf_pop_context();
	sh4_jit_init(cpunum);
}

void sh4_set_jit_flags(int cpunum, unsigned flags)
{
	cpuintrf_push_context(cpunum);
	sh4.jit_flags = flags;
	cpuintrf_pop_context();
}

int sh4_dma_data(int cpunum, struct sh4_device_dma* dma)
{
	int result;
	cpuintrf_push_context(cpunum);
	result = sh4_do_dma_data(dma);
	cpuintrf_pop_context();
	return result;
}

void sh4_dma_ddt(int cpunum, struct sh4_ddt_dma* dma)
{
	cpuintrf_push_context(cpunum);
	sh4_do_dma_ddt(dma);
	cpuintrf_pop_context();
}

static offs_t sh4_dasm(char* buffer, offs_t pc)
{
#ifdef MAME_DEBUG
	extern unsigned sh4_dasm_opcode(char* buffer, unsigned pc, UINT16 opcode);
	return sh4_dasm_opcode(buffer, pc, program_read_word_64le(pc & AM));
#else
	sprintf(buffer, "$%04X", program_read_word_64le(pc & AM));
	return 2;
#endif
}

static void sh4_set_info(UINT32 state, union cpuinfo* info)
{
	if (state >= CPUINFO_INT_INPUT_STATE && state <= CPUINFO_INT_INPUT_STATE + SH4_IRLn)
		execute_set_input(state - CPUINFO_INT_INPUT_STATE, info->i);
	else if (state >= CPUINFO_INT_REGISTER + SH4_R0 && state <= CPUINFO_INT_REGISTER + SH4_R15)
		sh4.r[state - CPUINFO_INT_REGISTER - SH4_R0] = info->i;
	else {
		switch (state) {
		case CPUINFO_INT_INPUT_STATE + INPUT_LINE_NMI : execute_set_input(INPUT_LINE_NMI, info->i); break;
		case CPUINFO_INT_REGISTER + SH4_PC :
		case CPUINFO_INT_PC : sh4.pc = info->i; sh4.delay = 0; break;
		case CPUINFO_INT_SP : sh4.r[15] = info->i; break;
		case CPUINFO_INT_REGISTER + SH4_PR : sh4.pr = info->i; break;
		case CPUINFO_INT_REGISTER + SH4_SR : sh4.sr = info->i; sh4_exception_recompute(); break;
		case CPUINFO_INT_REGISTER + SH4_GBR : sh4.gbr = info->i; break;
		case CPUINFO_INT_REGISTER + SH4_VBR : sh4.vbr = info->i; break;
		case CPUINFO_INT_REGISTER + SH4_MACH : sh4.mach = info->i; break;
		case CPUINFO_INT_REGISTER + SH4_MACL : sh4.macl = info->i; break;
		case CPUINFO_INT_REGISTER + SH4_SPC : sh4.spc = info->i; break;
		case CPUINFO_INT_REGISTER + SH4_SSR : sh4.ssr = info->i; break;
		}
	}
}

void sh4le_get_info(UINT32 state, union cpuinfo* info)
{
	if (state >= CPUINFO_INT_REGISTER + SH4_R0 && state <= CPUINFO_INT_REGISTER + SH4_R15) {
		info->i = sh4.r[state - CPUINFO_INT_REGISTER - SH4_R0];
		return;
	}
	if (state >= CPUINFO_STR_REGISTER + SH4_R0 && state <= CPUINFO_STR_REGISTER + SH4_R15) {
		int reg = state - CPUINFO_STR_REGISTER - SH4_R0;
		sprintf(info->s = cpuintrf_temp_str(), "R%-2d:%08X", reg, sh4.r[reg]);
		return;
	}
	if (state >= CPUINFO_INT_INPUT_STATE && state <= CPUINFO_INT_INPUT_STATE + SH4_IRLn) {
		info->i = sh4.irq_line_state[state - CPUINFO_INT_INPUT_STATE];
		return;
	}

	switch (state) {
	case CPUINFO_INT_CONTEXT_SIZE :                                  info->i = sizeof(sh4); break;
	case CPUINFO_INT_INPUT_LINES :                                   info->i = SH4_IRLn + 1; break;
	case CPUINFO_INT_DEFAULT_IRQ_VECTOR :                            info->i = 0; break;
	case CPUINFO_INT_ENDIANNESS :                                    info->i = CPU_IS_LE; break;
	case CPUINFO_INT_CLOCK_DIVIDER :                                 info->i = 1; break;
	case CPUINFO_INT_MIN_INSTRUCTION_BYTES :                         info->i = 2; break;
	case CPUINFO_INT_MAX_INSTRUCTION_BYTES :                         info->i = 2; break;
	case CPUINFO_INT_MIN_CYCLES :                                    info->i = 1; break;
	case CPUINFO_INT_MAX_CYCLES :                                    info->i = 8; break;
	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_PROGRAM :          info->i = 64; break;
	case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_PROGRAM :          info->i = 32; break;
	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_IO :               info->i = 64; break;
	case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_IO :               info->i = 8; break;
	case CPUINFO_INT_PREVIOUSPC :                                    info->i = sh4.ppc; break;
	case CPUINFO_INT_PC :                                            info->i = sh4.delay ? sh4.delay : sh4.pc; break;
	case CPUINFO_INT_SP :                                            info->i = sh4.r[15]; break;
	case CPUINFO_INT_INPUT_STATE + INPUT_LINE_NMI :                   info->i = sh4.nmi_line_state; break;
	case CPUINFO_INT_REGISTER + SH4_PC :                              info->i = sh4.pc; break;
	case CPUINFO_INT_REGISTER + SH4_PR :                              info->i = sh4.pr; break;
	case CPUINFO_INT_REGISTER + SH4_SR :                              info->i = sh4.sr; break;
	case CPUINFO_INT_REGISTER + SH4_GBR :                             info->i = sh4.gbr; break;
	case CPUINFO_INT_REGISTER + SH4_VBR :                             info->i = sh4.vbr; break;
	case CPUINFO_INT_REGISTER + SH4_MACH :                            info->i = sh4.mach; break;
	case CPUINFO_INT_REGISTER + SH4_MACL :                            info->i = sh4.macl; break;
	case CPUINFO_INT_REGISTER + SH4_SPC :                             info->i = sh4.spc; break;
	case CPUINFO_INT_REGISTER + SH4_SSR :                             info->i = sh4.ssr; break;
	case CPUINFO_INT_REGISTER + SH4_EA :                              info->i = sh4.ea; break;
	case CPUINFO_INT_REGISTER + SH4_FPSCR :                           info->i = sh4.fpscr; break;
	case CPUINFO_INT_REGISTER + SH4_FPUL :                            info->i = sh4.fpul; break;
	case CPUINFO_PTR_INIT :                                          info->init = sh4_init; break;
	case CPUINFO_PTR_EXIT :                                          info->exit = sh4_jit_exit; break;
	case CPUINFO_PTR_RESET :                                         info->reset = sh4_reset; break;
	case CPUINFO_PTR_EXECUTE :                                       info->execute = sh4_execute; break;
	case CPUINFO_PTR_SET_INFO :                                      info->setinfo = sh4_set_info; break;
	case CPUINFO_PTR_GET_CONTEXT :                                   info->getcontext = sh4_get_context; break;
	case CPUINFO_PTR_SET_CONTEXT :                                   info->setcontext = sh4_set_context; break;
	case CPUINFO_PTR_DISASSEMBLE :                                   info->disassemble = sh4_dasm; break;
	case CPUINFO_PTR_INSTRUCTION_COUNTER :                           info->icount = &sh4.sh4_icount; break;
	case CPUINFO_PTR_INTERNAL_MEMORY_MAP + ADDRESS_SPACE_PROGRAM :   info->internal_map = construct_map_sh4_internal_map; break;
	case CPUINFO_STR_NAME :                                          strcpy(info->s = cpuintrf_temp_str(), "Hitachi SH7091"); break;
	case CPUINFO_STR_CORE_FAMILY :                                   strcpy(info->s = cpuintrf_temp_str(), "Hitachi SH-4"); break;
	case CPUINFO_STR_CORE_VERSION :                                  strcpy(info->s = cpuintrf_temp_str(), "1.0"); break;
	case CPUINFO_STR_CORE_FILE :                                     strcpy(info->s = cpuintrf_temp_str(), __FILE__); break;
	case CPUINFO_STR_CORE_CREDITS :                                  strcpy(info->s = cpuintrf_temp_str(), "R. Belmont"); break;
	case CPUINFO_STR_FLAGS :                                         sprintf(info->s = cpuintrf_temp_str(), "%08X", sh4.sr); break;
	case CPUINFO_STR_REGISTER + SH4_PC :                              sprintf(info->s = cpuintrf_temp_str(), "PC :%08X", sh4.pc); break;
	case CPUINFO_STR_REGISTER + SH4_SR :                              sprintf(info->s = cpuintrf_temp_str(), "SR :%08X", sh4.sr); break;
	case CPUINFO_STR_REGISTER + SH4_PR :                              sprintf(info->s = cpuintrf_temp_str(), "PR :%08X", sh4.pr); break;
	case CPUINFO_STR_REGISTER + SH4_SPC :                             sprintf(info->s = cpuintrf_temp_str(), "SPC:%08X", sh4.spc); break;
	case CPUINFO_STR_REGISTER + SH4_FPSCR :                           sprintf(info->s = cpuintrf_temp_str(), "FPSCR:%08X", sh4.fpscr); break;
	}
}

