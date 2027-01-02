// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 hardware around the IOP: interrupt controller, counters and DMA
 * controller.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this hardware. The interrupts of the DMA channels are
 * additional lines of the interrupt controller, as in the Play! emulator,
 * because the kernel is in C and the programs see only its line numbers.
 */

#include "driver.h"
#include "ps2iop.h"

static UINT8* iop_spr;

void* ps2_iop_ptr(UINT32 address)
{
	if ((address & 0x1ffff800) == 0x1f800000)
		return iop_spr + (address & (PS2_IOP_SPR_SIZE - 1));
	return ps2_iop_ram + (address & (ps2_iop_ram_size - 1));
}

UINT64 ps2_iop_cycles(void)
{
	return cpunum_gettotalcycles64(PS2_CPU_IOP) * PS2_IOP_CPI;
}

/*
 * Interrupt controller
 */

static struct {
	UINT64 stat;
	UINT64 mask;
	UINT32 ctrl;
	UINT32 line; /* last state of the line */
} intc;

static void interrupt_apply(int param)
{
	cpuintrf_push_context(PS2_CPU_IOP);
	activecpu_set_info_int(CPUINFO_INT_INPUT_STATE + 0, intc.line ? ASSERT_LINE : CLEAR_LINE);
	cpuintrf_pop_context();
}

static void interrupt_update(void)
{
	UINT32 line = (intc.stat & intc.mask) != 0;

	if (line == intc.line)
		return;

	intc.line = line;
	/* an instruction of the IOP cannot be interrupted, if it isn't a call of the kernel */
	if (cpu_getactivecpu() == PS2_CPU_IOP && !ps2_iop_in_kernel)
		timer_set(TIME_NOW, 0, interrupt_apply);
	else
		interrupt_apply(0);
}

void ps2_iop_intc_assert(int line)
{
	intc.stat |= (UINT64)1 << line;
	interrupt_update();
}

UINT64 ps2_iop_intc_pending(void)
{
	return intc.stat & intc.mask;
}

void ps2_iop_intc_ack(int line)
{
	intc.stat &= ~((UINT64)1 << line);
	interrupt_update();
}

int ps2_iop_intc_enable(int line, int enable)
{
	UINT64 bit = (UINT64)1 << line;
	int previous = (intc.mask & bit) != 0;

	if (enable)
		intc.mask |= bit;
	else
		intc.mask &= ~bit;
	interrupt_update();

	return previous;
}

/*
 * Counters
 */

#define COUNTER_MAX 6

#define COUNTER_MODE_TARGET 0x008 /* return to zero at the target */
#define COUNTER_MODE_TARGET_INT 0x010
#define COUNTER_MODE_OVERFLOW_INT 0x020
#define COUNTER_MODE_REPEAT 0x040
#define COUNTER_MODE_SOURCE 0x100
#define COUNTER_MODE_TARGET_FLAG 0x800
#define COUNTER_MODE_OVERFLOW_FLAG 0x1000

static struct iop_counter {
	UINT64 base; /* cycle of the last update */
	UINT32 count;
	UINT32 mode;
	UINT32 target;
	UINT32 fired; /* the interrupt is only for the first match if not in repeat mode */
} counters[COUNTER_MAX];

static mame_timer* counter_event[COUNTER_MAX];

static const int counter_line[COUNTER_MAX] = { 4, 5, 6, 14, 15, 16 };

static UINT32 counter_divider(unsigned n)
{
	UINT32 mode = counters[n].mode;

	if (mode & COUNTER_MODE_SOURCE) {
		if (n == 0)
			return PS2_IOP_CLOCK / 13500000;
		if (n == 1 || n == 3)
			return PS2_IOP_CLOCK / ps2_gs_line_rate();
	}
	if (n == 2 && (mode & 0x200))
		return 8;
	if (n >= 4) {
		static const UINT32 divider[4] = { 1, 8, 16, 256 };
		return divider[(mode >> 13) & 3];
	}
	return 1;
}

static UINT64 counter_limit(unsigned n)
{
	return n >= 3 ? (UINT64)1 << 32 : 0x10000;
}

static UINT64 counter_target(unsigned n)
{
	return counters[n].target ? counters[n].target : counter_limit(n);
}

static void counter_fire(unsigned n, UINT32 flag)
{
	struct iop_counter* c = &counters[n];

	c->mode |= flag;
	if (c->fired && !(c->mode & COUNTER_MODE_REPEAT))
		return;
	c->fired = 1;
	ps2_iop_intc_assert(counter_line[n]);
}

static void counter_update(unsigned n)
{
	struct iop_counter* c = &counters[n];
	UINT64 now = ps2_iop_cycles();
	UINT32 divider = counter_divider(n);
	UINT64 target = counter_target(n);
	UINT64 limit = counter_limit(n);
	UINT64 ticks, count;

	if (now < c->base) {
		c->base = now;
		return;
	}

	ticks = (now - c->base) / divider;
	c->base += ticks * divider;
	count = c->count + ticks;

	if (c->count < target && count >= target) {
		if (c->mode & COUNTER_MODE_TARGET_INT)
			counter_fire(n, COUNTER_MODE_TARGET_FLAG);
		else
			c->mode |= COUNTER_MODE_TARGET_FLAG;
		if (c->mode & COUNTER_MODE_TARGET)
			count = (count - target) % target;
	}
	if (count >= limit) {
		if (c->mode & COUNTER_MODE_OVERFLOW_INT)
			counter_fire(n, COUNTER_MODE_OVERFLOW_FLAG);
		else
			c->mode |= COUNTER_MODE_OVERFLOW_FLAG;
		count %= limit;
	}
	c->count = count;
}

static void counter_schedule(unsigned n)
{
	struct iop_counter* c = &counters[n];
	UINT64 target = counter_target(n);
	UINT64 next;

	if (!(c->mode & (COUNTER_MODE_TARGET_INT | COUNTER_MODE_OVERFLOW_INT))
		|| (c->fired && !(c->mode & COUNTER_MODE_REPEAT))) {
		timer_adjust(counter_event[n], TIME_NEVER, n, 0);
		return;
	}

	next = (c->mode & COUNTER_MODE_TARGET_INT) && c->count < target ? target : counter_limit(n);
	timer_adjust(counter_event[n], PS2_IOP_TIME((double)(next - c->count) * counter_divider(n) + 1), n, 0);
}

static void counter_callback(int n)
{
	counter_update(n);
	counter_schedule(n);
}

static UINT32 counter_read(unsigned n, UINT32 reg)
{
	struct iop_counter* c = &counters[n];
	UINT32 result;

	counter_update(n);
	switch (reg) {
	case 0 :
		return c->count;
	case 4 :
		result = c->mode;
		/* the flags are cleared by the read */
		c->mode &= ~(COUNTER_MODE_TARGET_FLAG | COUNTER_MODE_OVERFLOW_FLAG);
		return result;
	case 8 :
		return c->target;
	}

	return 0;
}

static void counter_write(unsigned n, UINT32 reg, UINT32 data)
{
	struct iop_counter* c = &counters[n];

	counter_update(n);
	switch (reg) {
	case 0 :
		c->count = n >= 3 ? data : data & 0xffff;
		c->base = ps2_iop_cycles();
		break;
	case 4 :
		c->mode = data & ~(COUNTER_MODE_TARGET_FLAG | COUNTER_MODE_OVERFLOW_FLAG);
		c->count = 0;
		c->fired = 0;
		c->base = ps2_iop_cycles();
		break;
	case 8 :
		c->target = n >= 3 ? data : data & 0xffff;
		break;
	}
	counter_schedule(n);
}

/*
 * DMA controller, only the channels of the sound
 */

#define DMA_CHCR_START 0x01000000
#define DMA_CHCR_FROM_MEMORY 0x00000001

static struct iop_dma {
	UINT32 madr;
	UINT32 bcr;
	UINT32 chcr;
} dma[2];

static mame_timer* dma_event[2];
static UINT32 dma_control[6]; /* DPCR, DICR, DPCR2, DICR2, ... */

static void dma_complete(int n)
{
	dma[n].chcr &= ~DMA_CHCR_START;
	ps2_iop_intc_assert(PS2_IOP_INT_DMA + (n ? PS2_IOP_DMA_SPU1 + 1 : PS2_IOP_DMA_SPU0));
}

static UINT32 dma_size(int n)
{
	return (dma[n].bcr & 0xffff) * (dma[n].bcr >> 16) * 4;
}

/**
 * Start a transfer. The one of the memory input of the sound is instead controlled by
 * the sound processor.
 */
static void dma_start(int n)
{
	UINT32 size = dma_size(n);

	if (ps2_spu_dma_input(n))
		return;

	dma[n].madr &= ps2_iop_ram_size - 1;
	size = MIN(size, ps2_iop_ram_size - dma[n].madr);
	ps2_spu_dma(n, ps2_iop_ram + dma[n].madr, size, dma[n].chcr & DMA_CHCR_FROM_MEMORY);
	dma[n].madr += size;
	timer_adjust(dma_event[n], PS2_IOP_TIME(size + 100), n, 0);
}

int ps2_iop_dma_spu_read(int n, void* data, UINT32 size)
{
	UINT32 available = dma_size(n);
	UINT32 address = dma[n].madr & (ps2_iop_ram_size - 1);

	if (!(dma[n].chcr & DMA_CHCR_START) || !available)
		return 0;

	size = MIN(size, available);
	size = MIN(size, ps2_iop_ram_size - address);
	memcpy(data, ps2_iop_ram + address, size);
	dma[n].madr = address + size;

	/* the block count is always a divisor of the size */
	available = (available - size) / ((dma[n].bcr & 0xffff) * 4);
	dma[n].bcr = (dma[n].bcr & 0xffff) | (available << 16);
	if (!available)
		timer_adjust(dma_event[n], TIME_NOW, n, 0);

	return 1;
}

static void dma_write(int n, UINT32 reg, UINT32 data)
{
	switch (reg) {
	case 0 :
		dma[n].madr = data & 0xffffff;
		break;
	case 4 :
		dma[n].bcr = data;
		break;
	case 8 :
		dma[n].chcr = data;
		if (data & DMA_CHCR_START)
			dma_start(n);
		break;
	}
}

static UINT32 dma_read(int n, UINT32 reg)
{
	switch (reg) {
	case 0 : return dma[n].madr;
	case 4 : return dma[n].bcr;
	case 8 : return dma[n].chcr;
	}

	return 0;
}

/*
 * Memory map
 */

UINT32 ps2_iop_read32(UINT32 address)
{
	address &= 0x1ffffffc;

	switch (address) {
	case 0x1f801070 : return intc.stat;
	case 0x1f801074 : return intc.mask;
	case 0x1f801078 : return intc.ctrl;
	case 0x1f8010f0 : return dma_control[0];
	case 0x1f8010f4 : return dma_control[1];
	case 0x1f801570 : return dma_control[2];
	case 0x1f801574 : return dma_control[3];
	case 0x1f8015f0 : return dma_control[4];
	case 0x1f8015f4 : return dma_control[5];
	}

	if (address >= 0x1f801100 && address < 0x1f801130)
		return counter_read((address >> 4) & 3, address & 0xc);
	if (address >= 0x1f801480 && address < 0x1f8014b0)
		return counter_read(3 + ((address >> 4) & 3), address & 0xc);
	if ((address & ~0xf) == 0x1f8010c0)
		return dma_read(0, address & 0xc);
	if ((address & ~0xf) == 0x1f801500)
		return dma_read(1, address & 0xc);

	return 0;
}

void ps2_iop_write32(UINT32 address, UINT32 data)
{
	address &= 0x1ffffffc;

	switch (address) {
	case 0x1f801070 :
		intc.stat &= ~(UINT64)0xffffffff | data; /* acknowledge writing 0 */
		interrupt_update();
		return;
	case 0x1f801074 :
		intc.mask = (intc.mask & ~(UINT64)0xffffffff) | data;
		interrupt_update();
		return;
	case 0x1f801078 : intc.ctrl = data; return;
	case 0x1f8010f0 : dma_control[0] = data; return;
	case 0x1f8010f4 : dma_control[1] = data; return;
	case 0x1f801570 : dma_control[2] = data; return;
	case 0x1f801574 : dma_control[3] = data; return;
	case 0x1f8015f0 : dma_control[4] = data; return;
	case 0x1f8015f4 : dma_control[5] = data; return;
	}

	if (address >= 0x1f801100 && address < 0x1f801130)
		counter_write((address >> 4) & 3, address & 0xc, data);
	else if (address >= 0x1f801480 && address < 0x1f8014b0)
		counter_write(3 + ((address >> 4) & 3), address & 0xc, data);
	else if ((address & ~0xf) == 0x1f8010c0)
		dma_write(0, address & 0xc, data);
	else if ((address & ~0xf) == 0x1f801500)
		dma_write(1, address & 0xc, data);
}

READ32_HANDLER(ps2_iop_io_r)
{
	return ps2_iop_read32(0x1f801000 + offset * 4);
}

WRITE32_HANDLER(ps2_iop_io_w)
{
	UINT32 address = 0x1f801000 + offset * 4;

	/* the partial writes are only for the counters and for the block size of the DMA */
	if (mem_mask)
		data = (data & ~mem_mask) | (ps2_iop_read32(address) & mem_mask);
	ps2_iop_write32(address, data);
}

void ps2_iop_vblank_start(void)
{
	ps2_iop_intc_assert(PS2_IOP_INT_VBLANK);
}

void ps2_iop_vblank_end(void)
{
	ps2_iop_intc_assert(PS2_IOP_INT_VBLANK_END);
}

/**
 * iLink port. The link cable between the machines isn't emulated, but the drivers
 * check that the chip works.
 */
enum {
	ILINK_NODE = 0x00,
	ILINK_CTRL2 = 0x04,
	ILINK_PHY = 0x05,
	ILINK_EVENT0 = 0x08, /* followed by the mask, and by two other pairs */
	ILINK_MASK0 = 0x09,
	ILINK_EVENT2 = 0x0c,
	ILINK_MASK2 = 0x0d,
	ILINK_MAX = 0x10
};

#define ILINK_CTRL2_POWER 0x02
#define ILINK_CTRL2_READY 0x08
#define ILINK_EVENT0_PHY 0x40000000

static UINT32 ilink[ILINK_MAX];

READ32_HANDLER(ps2_iop_ilink_r)
{
	UINT32 data;

	if (offset >= ILINK_MAX)
		return 0;

	data = ilink[offset];
	switch (offset) {
	case ILINK_NODE :
		data = 1;
		break;
	case ILINK_CTRL2 :
		if (data & ILINK_CTRL2_POWER)
			data |= ILINK_CTRL2_READY;
		break;
	case ILINK_EVENT0 :
	case ILINK_EVENT0 + 2 :
	case ILINK_EVENT2 :
		ilink[offset] = 0;
		break;
	}

	return data;
}

WRITE32_HANDLER(ps2_iop_ilink_w)
{
	if (offset >= ILINK_MAX)
		return;

	switch (offset) {
	case ILINK_PHY :
		/* the register read is always zero */
		ilink[ILINK_PHY] = ((data >> 24) & 0x3f) << 8;
		ilink[ILINK_EVENT0] |= ILINK_EVENT0_PHY;
		if (ilink[ILINK_EVENT0] & ilink[ILINK_MASK0])
			ps2_iop_intc_assert(PS2_IOP_INT_ILINK);
		break;
	case ILINK_EVENT0 :
	case ILINK_EVENT0 + 2 :
	case ILINK_EVENT2 :
		ilink[offset] &= ~data;
		break;
	default :
		ilink[offset] = data;
		break;
	}
}

void ps2_iop_reset(void)
{
	memset(ilink, 0, sizeof(ilink));
	int i;

	memset(&intc, 0, sizeof(intc));
	memset(counters, 0, sizeof(counters));
	memset(dma, 0, sizeof(dma));
	memset(dma_control, 0, sizeof(dma_control));
	for (i = 0; i < COUNTER_MAX; ++i)
		timer_adjust(counter_event[i], TIME_NEVER, i, 0);
	for (i = 0; i < 2; ++i)
		timer_adjust(dma_event[i], TIME_NEVER, i, 0);
}

void ps2_iop_init(void* spr)
{
	int i;

	iop_spr = spr;

	for (i = 0; i < COUNTER_MAX; ++i) {
		counter_event[i] = timer_alloc(counter_callback);
		state_save_register_item("ps2iop", i, counters[i].base);
		state_save_register_item("ps2iop", i, counters[i].count);
		state_save_register_item("ps2iop", i, counters[i].mode);
		state_save_register_item("ps2iop", i, counters[i].target);
		state_save_register_item("ps2iop", i, counters[i].fired);
	}
	for (i = 0; i < 2; ++i) {
		dma_event[i] = timer_alloc(dma_complete);
		state_save_register_item("ps2iop", i, dma[i].madr);
		state_save_register_item("ps2iop", i, dma[i].bcr);
		state_save_register_item("ps2iop", i, dma[i].chcr);
	}
	state_save_register_item("ps2iop", 0, intc.stat);
	state_save_register_item("ps2iop", 0, intc.mask);
	state_save_register_item("ps2iop", 0, intc.ctrl);
	state_save_register_item("ps2iop", 0, intc.line);
	state_save_register_item_array("ps2iop", 0, dma_control);
	state_save_register_item_array("ps2iop", 0, ilink);
}

