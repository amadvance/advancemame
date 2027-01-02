// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 hardware around the EE: memory map, interrupt controller,
 * timers and DMA controller.
 */

/*
 * Differences from MAME:
 *
 * MAME only has the skeleton of the Namco System 246, without these devices.
 * The DMA controller is derived from the Play! emulator, converted to C.
 *
 * The DMA transfers are completed immediately when the device accepts the
 * data. The timers are computed from the cycles of the CPU when they are read,
 * and a timer of the emulator is used only if they can raise an interrupt.
 */

#include "driver.h"
#include "ps2vu.h"

UINT8* ps2_ram;
UINT32 ps2_ram_size;
UINT8* ps2_spr;
UINT8* ps2_iop_ram;
UINT32 ps2_iop_ram_size;

UINT64 ps2_ee_cycles(void)
{
	return cpunum_gettotalcycles64(PS2_CPU_EE);
}

void* ps2_ee_ptr(UINT32 address)
{
	if (address >= 0x70000000 && address < 0x80000000)
		return ps2_spr + (address & (PS2_SPR_SIZE - 1));
	if ((address & 0x1fe00000) == 0x1c000000)
		return ps2_iop_ram + (address & (ps2_iop_ram_size - 1));
	return ps2_ram + (address & (ps2_ram_size - 1));
}

/*
 * Interrupt controller
 */

/* maximum duration of the interrupt handlers */
#define INTC_LATCH_CYCLES 100000

static struct {
	UINT32 stat;
	UINT32 mask;
	UINT32 poll_pc;
	UINT32 poll_count;
	UINT32 poll_value;
	UINT32 latch; /* interrupts to show at the program waiting for them */
	UINT32 latch_pc;
	UINT64 latch_time;
} intc;

static struct {
	UINT32 ctrl;
	UINT32 stat;
	UINT32 pcr;
	UINT32 sqwc;
	UINT32 rbsr;
	UINT32 rbor;
	UINT32 stadr;
	UINT32 enable;
} dmac;

static void interrupt_update(void)
{
	int intc_pending = (intc.stat & intc.mask) != 0;
	int dmac_pending = ((dmac.stat >> 16) & dmac.stat & 0x63ff) != 0;

	r5900_set_irq(intc_pending || dmac_pending);
}

void ps2_intc_assert(int line)
{
	/*
	 * If the program is waiting for the change of the status, it has to see it, also
	 * if the interrupt handler clears it. In the hardware the read is always in progress
	 * when the interrupt arrives, because it's a lot slower than the rest of the loop.
	 */
	if (intc.poll_count >= 4 && r5900_get_state()->pc - intc.poll_pc + 32 < 64) {
		intc.latch |= 1 << line;
		intc.latch_pc = intc.poll_pc;
		intc.latch_time = ps2_ee_cycles();
	}

	intc.stat |= 1 << line;
	interrupt_update();
}

void ps2_intc_clear(int line)
{
	intc.stat &= ~(1U << line);
	interrupt_update();
}

UINT32 ps2_intc_stat(void)
{
	return intc.stat;
}

/**
 * Skip the rest of the time slice if the program is waiting in a loop for
 * a change of a status register. All the events that can change it are at the
 * start of a time slice.
 */
static void poll_idle(UINT32 value)
{
	UINT32 pc = r5900_get_state()->ppc;

	if (pc != intc.poll_pc || value != intc.poll_value) {
		intc.poll_pc = pc;
		intc.poll_value = value;
		intc.poll_count = 0;
	} else if (++intc.poll_count >= 64) {
		r5900_end_slice(1);
	}
}

/*
 * Timers
 */

#define TIMER_MODE_CLOCK 0x003
#define TIMER_MODE_GATE_ENABLE 0x004
#define TIMER_MODE_GATE_VBLANK 0x008
#define TIMER_MODE_GATE_HIGH 0x010
#define TIMER_MODE_GATE_LOW 0x020
#define TIMER_MODE_ZERO_RETURN 0x040
#define TIMER_MODE_ENABLE 0x080
#define TIMER_MODE_EQUAL_INT 0x100
#define TIMER_MODE_OVERFLOW_INT 0x200
#define TIMER_MODE_EQUAL 0x400
#define TIMER_MODE_OVERFLOW 0x800

static struct ee_timer {
	UINT64 base; /* cycle of the last update */
	UINT32 count;
	UINT32 mode;
	UINT32 comp;
	UINT32 hold;
} timers[4];

static mame_timer* timer_event[4];

static UINT32 timer_divider(const struct ee_timer* t)
{
	/* the bus clock is half of the clock of the EE */
	UINT32 divider[4] = { 2, 32, 512, Machine->drv->cpu[PS2_CPU_EE].cpu_clock / ps2_gs_line_rate() };

	return divider[t->mode & TIMER_MODE_CLOCK];
}

static UINT32 timer_compare(const struct ee_timer* t)
{
	return t->comp ? t->comp : 0x10000;
}

/**
 * Bring the counter to the current time, and set the flags.
 */
static void timer_update(int n)
{
	struct ee_timer* t = &timers[n];
	UINT64 now = ps2_ee_cycles();
	UINT32 divider = timer_divider(t);
	UINT32 compare = timer_compare(t);
	UINT64 ticks;
	UINT32 flags = 0;

	if (!(t->mode & TIMER_MODE_ENABLE) || now < t->base) {
		t->base = now;
		return;
	}

	ticks = (now - t->base) / divider;
	t->base += ticks * divider;

	while (ticks) {
		UINT32 limit = t->count < compare ? compare : 0x10000;
		UINT32 step = limit - t->count;

		if (ticks < step) {
			t->count += ticks;
			break;
		}

		ticks -= step;
		t->count = limit;
		if (limit == compare) {
			flags |= TIMER_MODE_EQUAL;
			if (t->mode & TIMER_MODE_ZERO_RETURN)
				t->count = 0;
		}
		if (t->count >= 0x10000) {
			flags |= TIMER_MODE_OVERFLOW;
			t->count = 0;
		}
	}

	t->mode |= flags;
	if (flags & (t->mode << 2) & (TIMER_MODE_EQUAL | TIMER_MODE_OVERFLOW))
		ps2_intc_assert(PS2_INTC_TIMER0 + n);
}

static void timer_schedule(int n)
{
	struct ee_timer* t = &timers[n];
	UINT32 compare = timer_compare(t);
	UINT32 limit;
	double cycles;

	if (!(t->mode & TIMER_MODE_ENABLE) || !(t->mode & (TIMER_MODE_EQUAL_INT | TIMER_MODE_OVERFLOW_INT))) {
		timer_adjust(timer_event[n], TIME_NEVER, n, 0);
		return;
	}

	limit = (t->mode & TIMER_MODE_EQUAL_INT) && t->count < compare ? compare : 0x10000;
	cycles = (double)(limit - t->count) * timer_divider(t) - (ps2_ee_cycles() - t->base) + 1;
	timer_adjust(timer_event[n], TIME_IN_CYCLES(cycles, PS2_CPU_EE), n, 0);
}

static void timer_callback(int n)
{
	timer_update(n);
	timer_schedule(n);
}

static UINT32 timer_read(UINT32 address)
{
	int n = (address >> 11) & 3;
	struct ee_timer* t = &timers[n];

	timer_update(n);

	switch (address & 0x7f0) {
	case 0x00 : return t->count;
	case 0x10 : return t->mode;
	case 0x20 : return t->comp;
	case 0x30 : return t->hold;
	}

	return 0;
}

static void timer_write(UINT32 address, UINT32 data)
{
	int n = (address >> 11) & 3;
	struct ee_timer* t = &timers[n];

	timer_update(n);

	switch (address & 0x7f0) {
	case 0x00 :
		t->count = data & 0xffff;
		t->base = ps2_ee_cycles();
		break;
	case 0x10 :
		/* the flags are cleared writing 1 */
		t->mode = (data & 0x3ff) | (t->mode & ~data & 0xc00);
		t->base = ps2_ee_cycles();
		break;
	case 0x20 :
		t->comp = data & 0xffff;
		break;
	case 0x30 :
		t->hold = data & 0xffff;
		break;
	}

	timer_schedule(n);
}

/**
 * Restart the timers gated by the vertical blank.
 */
static void timer_gate(UINT32 edge)
{
	int n;

	for (n = 0; n < 4; ++n) {
		UINT32 mode = timers[n].mode;
		if ((mode & (TIMER_MODE_ENABLE | TIMER_MODE_GATE_ENABLE | TIMER_MODE_GATE_VBLANK)) == (TIMER_MODE_ENABLE | TIMER_MODE_GATE_ENABLE | TIMER_MODE_GATE_VBLANK)
			&& (mode & edge)) {
			timer_update(n);
			timers[n].count = 0;
			timers[n].base = ps2_ee_cycles();
			timer_schedule(n);
		}
	}
}

/*
 * DMA controller
 */

#define CHCR_FROM_MEMORY 0x001
#define CHCR_TAG_PENDING 0x002 /* tag not yet accepted by the device */
#define CHCR_MODE 0x00c
#define CHCR_ASP 0x030
#define CHCR_TTE 0x040
#define CHCR_TIE 0x080
#define CHCR_STR 0x100

#define DMAC_ENABLE_CPND 0x10000
#define DMAC_STAT_MEIS 0x4000

enum { TAG_REFE, TAG_CNT, TAG_NEXT, TAG_REF, TAG_REFS, TAG_CALL, TAG_RET, TAG_END };

static struct dma_channel {
	UINT32 chcr;
	UINT32 madr;
	UINT32 qwc;
	UINT32 tadr;
	UINT32 asr[2];
	UINT32 sadr;
	UINT32 initial; /* the first tag has to be read */
	UINT32 ret_top; /* returned without a call, the chain ends after the data */
} dma[PS2_DMA_MAX];

static ps2_dma_receive dma_receive[PS2_DMA_MAX];

static r5900_quad* dma_ptr(UINT32 address)
{
	if (address & 0x80000000)
		return (r5900_quad*)(ps2_spr + (address & (PS2_SPR_SIZE - 0x10)));
	return ps2_ee_ptr(address & ~0xf);
}

static void dma_update_condition(void)
{
	r5900_set_cop0_condition(((~dmac.pcr | dmac.stat) & 0x3ff) == 0x3ff);
}

void ps2_dma_interrupt(int channel)
{
	dmac.stat |= 1 << channel;
	dma_update_condition();
	interrupt_update();
}

static void dma_stop(int n)
{
	dma[n].chcr &= ~CHCR_STR;
	ps2_dma_interrupt(n);
	if (n == PS2_DMA_VIF1)
		ps2_gif_flush();
}

int ps2_dma_active(int n)
{
	return (dma[n].chcr & CHCR_STR) && !(dmac.enable & DMAC_ENABLE_CPND);
}

/**
 * Transfer data between the memory and the scratchpad.
 */
static UINT32 dma_spr(int n, UINT32 qwc)
{
	struct dma_channel* c = &dma[n];
	int vu = (c->madr & 0x1fff0000) == 0x11000000;
	UINT8* memory;
	UINT32 remaining = qwc;

	if (vu)
		memory = ps2_vu_memory(c->madr);
	else
		memory = ps2_ee_ptr(c->madr);

	while (remaining) {
		UINT32 run = MIN(remaining, (PS2_SPR_SIZE - c->sadr) / 16);
		if (n == PS2_DMA_SPR_FROM)
			memcpy(memory, ps2_spr + c->sadr, run * 16);
		else
			memcpy(ps2_spr + c->sadr, memory, run * 16);
		memory += run * 16;
		remaining -= run;
		c->sadr = (c->sadr + run * 16) & (PS2_SPR_SIZE - 1);
	}
	if (vu && n == PS2_DMA_SPR_FROM)
		ps2_vu_written(c->madr, qwc * 16);

	return qwc;
}

static UINT32 dma_transfer(int n, UINT32 qwc, int from_memory)
{
	if (n == PS2_DMA_SPR_FROM || n == PS2_DMA_SPR_TO)
		return dma_spr(n, qwc);
	if (dma_receive[n])
		return dma_receive[n](dma_ptr(dma[n].madr), qwc, from_memory, 0);
	return qwc;
}

static void dma_normal(int n)
{
	struct dma_channel* c = &dma[n];
	/* the scratchpad fills the ring buffer of the memory FIFO */
	int mfifo = (dmac.ctrl & 0x8) && n == PS2_DMA_SPR_FROM;
	UINT32 ring_size = dmac.rbsr + 0x10;
	UINT32 qwc = c->qwc ? c->qwc : 1; /* at least one quadword is always sent */
	UINT32 received;

	if (mfifo) {
		c->madr = (c->madr & dmac.rbsr) | dmac.rbor;
		qwc = MIN(qwc, (ring_size - (c->madr - dmac.rbor)) / 16);
	}

	received = dma_transfer(n, qwc, c->chcr & CHCR_FROM_MEMORY);
	c->madr += received * 16;
	c->qwc = (c->qwc - received) & 0xffff;

	if (mfifo && c->madr == dmac.rbor + ring_size)
		c->madr = dmac.rbor;

	if (c->qwc == 0) {
		dma_stop(n);
	} else if (mfifo) {
		/* wrapped at the end of the ring buffer */
		dma_normal(n);
	}
}

static void dma_interleave(int n)
{
	struct dma_channel* c = &dma[n];
	UINT32 skip = dmac.sqwc & 0xff;
	UINT32 run = (dmac.sqwc >> 16) & 0xff;

	while (c->qwc) {
		UINT32 qwc = MIN(run, c->qwc);
		dma_spr(n, qwc);
		c->madr += (qwc + skip) * 16;
		c->qwc -= qwc;
	}

	dma_stop(n);
}

static void dma_source_data(int n, int mfifo)
{
	struct dma_channel* c = &dma[n];
	int id = (c->chcr >> 28) & 7;
	int ring = mfifo && (id == TAG_CNT || id == TAG_END);
	UINT32 ring_size = dmac.rbsr + 0x10;
	UINT32 qwc = c->qwc;

	if (ring)
		qwc = MIN(qwc, (ring_size - (c->madr - dmac.rbor)) / 16);

	if (qwc) {
		UINT32 received = dma_transfer(n, qwc, 1);
		c->madr += received * 16;
		c->qwc -= received;
	}

	if (mfifo) {
		if (ring && c->madr == dmac.rbor + ring_size)
			c->madr = dmac.rbor;
		c->tadr = ((c->tadr - dmac.rbor) & dmac.rbsr) + dmac.rbor;
		if (c->tadr == dma[PS2_DMA_SPR_FROM].madr) {
			dmac.stat |= DMAC_STAT_MEIS;
			interrupt_update();
		}
	}
}

static void dma_source_chain(int n)
{
	struct dma_channel* c = &dma[n];
	int mfd = (dmac.ctrl >> 2) & 3;
	int std = (dmac.ctrl >> 6) & 3;
	int mfifo = (mfd == 2 && n == PS2_DMA_VIF1) || (mfd == 3 && n == PS2_DMA_GIF);
	int drain = (std == 1 && n == PS2_DMA_VIF1) || (std == 2 && n == PS2_DMA_GIF);

	if (drain && ((c->chcr >> 28) & 7) == TAG_REFS && c->madr >= dmac.stadr)
		return;

	if (c->qwc) {
		UINT32 before;
		/* two passes if the data wraps at the end of the ring buffer */
		do {
			before = c->qwc;
			dma_source_data(n, mfifo);
		} while (mfifo && c->qwc && c->qwc != before);
		if (c->qwc)
			return;
	}

	while (c->chcr & CHCR_STR) {
		const r5900_quad* tag;
		UINT32 id, address;

		if (mfifo && c->tadr == dma[PS2_DMA_SPR_FROM].madr)
			break;

		if (!(c->chcr & CHCR_TAG_PENDING)) {
			if (c->qwc)
				break;

			/* check the end of the chain */
			if (c->initial) {
				c->initial = 0;
			} else {
				id = (c->chcr >> 28) & 7;
				if (id == TAG_REFE || id == TAG_END
					|| ((c->chcr & CHCR_TIE) && (c->chcr & 0x80000000))
					|| c->ret_top) {
					c->ret_top = 0;
					dma_stop(n);
					break;
				}
			}
		}

		if (c->tadr == 0) {
			/* chain not terminated */
			dma_stop(n);
			break;
		}

		tag = dma_ptr(c->tadr);

		if (c->chcr & CHCR_TTE) {
			c->chcr &= ~CHCR_TAG_PENDING;
			if (n == PS2_DMA_SPR_TO) {
				memcpy(ps2_spr + c->sadr, tag, 16);
				c->sadr = (c->sadr + 16) & (PS2_SPR_SIZE - 1);
			}
			if (dma_receive[n] && dma_receive[n]((r5900_quad*)tag, 1, 1, 1) != 1) {
				c->chcr |= CHCR_TAG_PENDING;
				break;
			}
		}

		c->chcr = (c->chcr & 0xffff) | (tag->w[0] & 0xffff0000);
		c->qwc = tag->w[0] & 0xffff;
		id = (tag->w[0] >> 28) & 7;
		address = tag->w[1] & ~0xf;

		switch (id) {
		case TAG_REFE :
		case TAG_REF :
		case TAG_REFS :
			c->madr = address;
			c->tadr += 16;
			break;
		case TAG_CNT :
			c->madr = c->tadr + 16;
			c->tadr = c->madr + c->qwc * 16;
			break;
		case TAG_NEXT :
			c->madr = c->tadr + 16;
			c->tadr = address;
			break;
		case TAG_CALL :
		{
			UINT32 asp = (c->chcr >> 4) & 3;
			c->madr = c->tadr + 16;
			if (asp < 2)
				c->asr[asp] = c->madr + c->qwc * 16;
			c->tadr = address;
			c->chcr = (c->chcr & ~CHCR_ASP) | (((asp + 1) & 3) << 4);
			break;
		}
		case TAG_RET :
		{
			UINT32 asp = (c->chcr >> 4) & 3;
			c->madr = c->tadr + 16;
			if (asp > 0) {
				--asp;
				c->tadr = c->asr[asp & 1];
				c->chcr = (c->chcr & ~CHCR_ASP) | (asp << 4);
			} else {
				c->ret_top = 1;
			}
			break;
		}
		case TAG_END :
			c->madr = c->tadr + 16;
			break;
		}

		if (drain && id == TAG_REFS && c->madr >= dmac.stadr)
			break;

		if (c->qwc) {
			UINT32 before;
			do {
				before = c->qwc;
				dma_source_data(n, mfifo);
			} while (mfifo && c->qwc && c->qwc != before);
		} else if (mfifo) {
			dma_source_data(n, mfifo);
		}
	}
}

static void dma_destination_chain(int n)
{
	struct dma_channel* c = &dma[n];

	while (c->chcr & CHCR_STR) {
		/*
		 * With data already pending the tag is not read. Some games restart
		 * the channel with the tag of the previous end still in the register.
		 */
		if (c->qwc == 0) {
			const r5900_quad* tag = (const r5900_quad*)(ps2_spr + c->sadr);
			c->sadr = (c->sadr + 16) & (PS2_SPR_SIZE - 1);
			c->madr = tag->w[1];
			c->qwc = tag->w[0] & 0xffff;
			c->chcr = (c->chcr & 0xffff) | (tag->w[0] & 0xffff0000);
		}

		dma_spr(n, c->qwc);
		c->madr += c->qwc * 16;
		c->qwc = 0;

		if (((c->chcr >> 28) & 7) == TAG_END)
			dma_stop(n);
	}
}

static void dma_execute(int n)
{
	if (!ps2_dma_active(n))
		return;

	/* the IPU sends the data when it has it */
	if (n == PS2_DMA_IPU_FROM) {
		ps2_ipu_dma_ready();
		return;
	}

	switch ((dma[n].chcr & CHCR_MODE) >> 2) {
	case 0 :
		dma_normal(n);
		break;
	case 2 :
		if ((dmac.sqwc & 0xff) && (dmac.sqwc & 0xff0000))
			dma_interleave(n);
		else
			dma_normal(n);
		break;
	default :
		if (n == PS2_DMA_SPR_FROM)
			dma_destination_chain(n);
		else
			dma_source_chain(n);
		break;
	}

	/* the scratchpad filled the memory FIFO, or moved the stall address */
	if (n == PS2_DMA_SPR_FROM && (dmac.ctrl & 0x8))
		ps2_dma_resume((dmac.ctrl & 0x4) ? PS2_DMA_GIF : PS2_DMA_VIF1);
}

void ps2_dma_resume(int n)
{
	dma_execute(n);
}

void ps2_dma_set_receive(int channel, ps2_dma_receive receive)
{
	dma_receive[channel] = receive;
}

UINT32 ps2_dma_ipu_write(const r5900_quad* data, UINT32 qwc)
{
	struct dma_channel* c = &dma[PS2_DMA_IPU_FROM];

	if (!ps2_dma_active(PS2_DMA_IPU_FROM))
		return 0;

	qwc = MIN(qwc, c->qwc);
	memcpy(dma_ptr(c->madr), data, qwc * 16);
	c->madr += qwc * 16;
	c->qwc -= qwc;
	/* the IPU can be the source of the stall control */
	if (((dmac.ctrl >> 4) & 3) == 3)
		dmac.stadr = c->madr;
	if (c->qwc == 0)
		dma_stop(PS2_DMA_IPU_FROM);

	return qwc;
}

static void dma_start(int n, UINT32 data)
{
	struct dma_channel* c = &dma[n];

	if (c->chcr & CHCR_STR) {
		/* only the start bit can be changed in an active channel */
		c->chcr = (c->chcr & ~CHCR_STR) | (data & CHCR_STR);
	} else {
		c->chcr = data & ~CHCR_TAG_PENDING;
	}

	if (!(c->chcr & CHCR_STR)) {
		/* a stop with the DMA suspended is only a pause */
		if (n == PS2_DMA_VIF1 && !(dmac.enable & DMAC_ENABLE_CPND))
			ps2_gif_flush();
		return;
	}

	switch (n) {
	case PS2_DMA_SIF0 :
		/* the data is already in memory */
		dma_stop(n);
		return;
	case PS2_DMA_SIF1 :
		ps2_sif_to_iop(c->madr, c->tadr, c->qwc * 16);
		c->chcr &= ~CHCR_STR;
		return;
	}

	c->initial = c->qwc == 0;
	c->ret_top = 0;
	dma_execute(n);
}

static int dma_channel_index(UINT32 address)
{
	switch ((address >> 8) & 0xff) {
	case 0x80 : return PS2_DMA_VIF0;
	case 0x90 : return PS2_DMA_VIF1;
	case 0xa0 : return PS2_DMA_GIF;
	case 0xb0 : return PS2_DMA_IPU_FROM;
	case 0xb4 : return PS2_DMA_IPU_TO;
	case 0xc0 : return PS2_DMA_SIF0;
	case 0xc4 : return PS2_DMA_SIF1;
	case 0xc8 : return PS2_DMA_SIF2;
	case 0xd0 : return PS2_DMA_SPR_FROM;
	case 0xd4 : return PS2_DMA_SPR_TO;
	}

	return -1;
}

static UINT32* dma_register(UINT32 address)
{
	int n = dma_channel_index(address);

	if (n >= 0) {
		switch (address & 0xf0) {
		case 0x00 : return &dma[n].chcr;
		case 0x10 : return &dma[n].madr;
		case 0x20 : return &dma[n].qwc;
		case 0x30 : return &dma[n].tadr;
		case 0x40 : return &dma[n].asr[0];
		case 0x50 : return &dma[n].asr[1];
		case 0x80 : return &dma[n].sadr;
		}
		return 0;
	}

	switch (address) {
	case 0x1000e000 : return &dmac.ctrl;
	case PS2_D_STAT : return &dmac.stat;
	case 0x1000e020 : return &dmac.pcr;
	case 0x1000e030 : return &dmac.sqwc;
	case 0x1000e040 : return &dmac.rbsr;
	case 0x1000e050 : return &dmac.rbor;
	case 0x1000e060 : return &dmac.stadr;
	case 0x1000f520 : return &dmac.enable;
	}

	return 0;
}

static UINT32 dma_read(UINT32 address)
{
	const UINT32* r = dma_register(address);

	return r ? *r : 0;
}

static void dma_write(UINT32 address, UINT32 data)
{
	int n = dma_channel_index(address);
	UINT32* r = dma_register(address);

	if (address == 0x1000f590) {
		int i;
		dmac.enable = data;
		if (!(data & DMAC_ENABLE_CPND)) {
			for (i = 0; i < PS2_DMA_MAX; ++i)
				dma_execute(i);
		}
		return;
	}

	if (!r)
		return;

	if (address == PS2_D_STAT) {
		dmac.stat ^= data & 0xffff0000;
		dmac.stat &= ~(data & 0xffff);
		dma_update_condition();
		interrupt_update();
		return;
	}

	if (n < 0) {
		*r = data;
		if (r == &dmac.pcr)
			dma_update_condition();
		return;
	}

	switch (address & 0xf0) {
	case 0x00 :
		dma_start(n, data);
		break;
	case 0x20 :
		*r = data & 0xffff;
		break;
	case 0x80 :
		*r = data & (PS2_SPR_SIZE - 0x10);
		break;
	default :
		*r = data & ~0xf;
		break;
	}
}

/*
 * Memory map
 */

UINT32 ps2_ee_read32(UINT32 address)
{
	UINT32 value;

	switch (address >> 12) {
	case 0x10000 :
	case 0x10001 :
		value = timer_read(address);
		if ((address & 0x7f0) == 0)
			intc.poll_count = 0;
		return value;
	case 0x10002 :
		return ps2_ipu_read(address);
	case 0x10003 :
		if (address < 0x10003800)
			return ps2_gif_read(address);
		return ps2_vif_read(address);
	case 0x10008 :
	case 0x10009 :
	case 0x1000a :
	case 0x1000b :
	case 0x1000c :
	case 0x1000d :
	case 0x1000e :
		return dma_read(address);
	case 0x1000f :
		switch (address) {
		case PS2_INTC_STAT :
			poll_idle(intc.stat);
			if (intc.latch && r5900_get_state()->ppc == intc.latch_pc) {
				UINT32 value = intc.stat;
				if (ps2_ee_cycles() - intc.latch_time < INTC_LATCH_CYCLES)
					value |= intc.latch;
				intc.latch = 0;
				return value;
			}
			return intc.stat;
		case PS2_INTC_MASK :
			return intc.mask;
		case 0x1000f200 :
		case 0x1000f210 :
		case 0x1000f220 :
		case 0x1000f230 :
		case 0x1000f240 :
		case 0x1000f260 :
			return ps2_sif_register_read((address >> 4) & 0xf);
		case 0x1000f520 :
			return dmac.enable;
		}
		return 0;
	case 0x12000 :
	case 0x12001 :
		value = ps2_gs_read(address);
		if (address == PS2_GS_CSR)
			poll_idle(value);
		return value;
	}

	if ((address & 0xffff0000) == 0x11000000)
		return ps2_vu_read(address);

	logerror("ps2: Unknown EE read %08x at %08x\n", address, r5900_get_state()->ppc);
	return 0;
}

void ps2_ee_write32(UINT32 address, UINT32 data)
{
	switch (address >> 12) {
	case 0x10000 :
	case 0x10001 :
		timer_write(address, data);
		return;
	case 0x10002 :
		ps2_ipu_write(address, data);
		return;
	case 0x10003 :
		if (address < 0x10003800)
			ps2_gif_write(address, data);
		else
			ps2_vif_write(address, data);
		return;
	case 0x10008 :
	case 0x10009 :
	case 0x1000a :
	case 0x1000b :
	case 0x1000c :
	case 0x1000d :
	case 0x1000e :
		dma_write(address, data);
		return;
	case 0x1000f :
		switch (address) {
		case PS2_INTC_STAT :
			/* a new wait of the program must not see the old interrupts */
			intc.latch &= ~data;
			intc.stat &= ~data;
			interrupt_update();
			return;
		case PS2_INTC_MASK :
			intc.mask ^= data & 0x7fff;
			interrupt_update();
			return;
		case 0x1000f180 :
			logerror("%c", data & 0xff);
			return;
		case 0x1000f200 :
		case 0x1000f210 :
		case 0x1000f220 :
		case 0x1000f230 :
		case 0x1000f240 :
		case 0x1000f260 :
			ps2_sif_register_write((address >> 4) & 0xf, data);
			return;
		case 0x1000f590 :
			dma_write(address, data);
			return;
		}
		return;
	case 0x12000 :
	case 0x12001 :
		ps2_gs_write(address, data);
		return;
	}

	if ((address & 0xffff0000) == 0x11000000) {
		ps2_vu_write(address, data);
		return;
	}

	logerror("ps2: Unknown EE write %08x = %08x at %08x\n", address, data, r5900_get_state()->ppc);
}

static UINT64 ee_read(UINT32 address, int size)
{
	UINT32 shift = (address & 3) * 8;

	switch (size) {
	case 1 : return (ps2_ee_read32(address & ~3) >> shift) & 0xff;
	case 2 : return (ps2_ee_read32(address & ~3) >> shift) & 0xffff;
	case 4 : return ps2_ee_read32(address);
	}

	return ps2_ee_read32(address) | ((UINT64)ps2_ee_read32(address + 4) << 32);
}

static void ee_write(UINT32 address, UINT64 data, int size)
{
	UINT32 shift = (address & 3) * 8;
	UINT32 mask;

	switch (size) {
	case 1 :
	case 2 :
		/*
		 * The registers are changed only in the written part. The status
		 * registers, where writing a 1 has an effect, receive zeros.
		 */
		mask = (size == 1 ? 0xffU : 0xffffU) << shift;
		data = (data << shift) & mask;
		address &= ~3;
		if ((address >> 12) >= 0x10008 && (address >> 12) <= 0x1000d)
			data |= dma_read(address) & ~mask;
		else if ((address & 0xffff0000) == 0x11000000)
			data |= ps2_vu_read(address) & ~mask;
		ps2_ee_write32(address, data);
		break;
	case 4 :
		ps2_ee_write32(address, data);
		break;
	case 8 :
		if ((address >> 16) == 0x1200) {
			ps2_gs_write64(address, data);
			break;
		}
		ps2_ee_write32(address, data);
		if ((address & 0xffff0000) == 0x11000000)
			ps2_ee_write32(address + 4, data >> 32);
		break;
	}
}

static void ee_read_quad(UINT32 address, r5900_quad* data)
{
	switch (address >> 12) {
	case 0x10005 :
		ps2_vif_fifo_read(data);
		return;
	case 0x10007 :
		ps2_ipu_fifo_read(data);
		return;
	}

	data->w[0] = ps2_ee_read32(address);
	data->w[1] = 0;
	data->w[2] = 0;
	data->w[3] = 0;
	if ((address & 0xffff0000) == 0x11000000) {
		data->w[1] = ps2_ee_read32(address + 4);
		data->w[2] = ps2_ee_read32(address + 8);
		data->w[3] = ps2_ee_read32(address + 12);
	}
}

static void ee_write_quad(UINT32 address, const r5900_quad* data)
{
	r5900_quad copy = *data;

	switch (address >> 12) {
	case 0x10004 :
		ps2_vif_receive(0, &copy, 1, 0);
		return;
	case 0x10005 :
		ps2_vif_receive(1, &copy, 1, 0);
		return;
	case 0x10006 :
		ps2_gif_path3(&copy, 1, 1, 0);
		return;
	case 0x10007 :
		ps2_ipu_receive(&copy, 1, 1, 0);
		return;
	}

	if ((address >> 16) == 0x1200) {
		ps2_gs_write64(address, data->d[0]);
		return;
	}

	ps2_ee_write32(address, data->w[0]);
	if ((address & 0xffff0000) == 0x11000000) {
		ps2_ee_write32(address + 4, data->w[1]);
		ps2_ee_write32(address + 8, data->w[2]);
		ps2_ee_write32(address + 12, data->w[3]);
	}
}

struct r5900_config ps2_ee_config = {
	ee_read,
	ee_write,
	ee_read_quad,
	ee_write_quad,
	ps2_kernel_syscall,
	ps2_kernel_interrupt,
	ps2_kernel_eret,
	ps2_vu0_macro,
	ps2_vu0_condition,
	ps2_vu[0].s.vf
};

void ps2_ee_vblank_start(void)
{
	timer_gate(TIMER_MODE_GATE_HIGH);
	ps2_intc_assert(PS2_INTC_VBLANK_START);
	ps2_kernel_vblank_flag();
}

void ps2_ee_vblank_end(void)
{
	timer_gate(TIMER_MODE_GATE_LOW);
	ps2_intc_assert(PS2_INTC_VBLANK_END);
}

/**
 * Allocate a memory for the direct access table, that has a granularity of 1 MB.
 */
static UINT8* map_alloc(UINT32 size)
{
	UINT8* memory = auto_malloc(size + 0xfff);

	memory = (UINT8*)(((FPTR)memory + 0xfff) & ~(FPTR)0xfff);
	memset(memory, 0, size);
	return memory;
}

void ps2_ee_init(UINT32 ram_size, void* iop_ram, UINT32 iop_ram_size)
{
	int i;

	ps2_ram_size = ram_size;
	ps2_ram = map_alloc(ram_size);
	ps2_iop_ram_size = iop_ram_size;
	ps2_iop_ram = iop_ram;
	ps2_spr = map_alloc(0x100000);

	r5900_map(0x00000000, ram_size, ps2_ram);
	r5900_map(0x20000000, ram_size, ps2_ram); /* uncached */
	r5900_map(0x30000000, ram_size, ps2_ram); /* uncached and accelerated */
	r5900_map(0x80000000, ram_size, ps2_ram);
	r5900_map(0xa0000000, ram_size, ps2_ram);
	r5900_map(0x1c000000, iop_ram_size, ps2_iop_ram);
	r5900_map(0xbc000000, iop_ram_size, ps2_iop_ram);
	r5900_map(0x70000000, 0x100000, ps2_spr);
	memory_set_bankptr(1, ps2_ram);

	for (i = 0; i < 4; ++i) {
		timer_event[i] = timer_alloc(timer_callback);
		state_save_register_item("ps2_timer", i, timers[i].base);
		state_save_register_item("ps2_timer", i, timers[i].count);
		state_save_register_item("ps2_timer", i, timers[i].mode);
		state_save_register_item("ps2_timer", i, timers[i].comp);
		state_save_register_item("ps2_timer", i, timers[i].hold);
	}
	for (i = 0; i < PS2_DMA_MAX; ++i) {
		state_save_register_item("ps2_dma", i, dma[i].chcr);
		state_save_register_item("ps2_dma", i, dma[i].madr);
		state_save_register_item("ps2_dma", i, dma[i].qwc);
		state_save_register_item("ps2_dma", i, dma[i].tadr);
		state_save_register_item_array("ps2_dma", i, dma[i].asr);
		state_save_register_item("ps2_dma", i, dma[i].sadr);
		state_save_register_item("ps2_dma", i, dma[i].initial);
		state_save_register_item("ps2_dma", i, dma[i].ret_top);
	}
	state_save_register_global(intc.stat);
	state_save_register_global(intc.mask);
	state_save_register_global(intc.poll_pc);
	state_save_register_global(intc.poll_count);
	state_save_register_global(intc.poll_value);
	state_save_register_global(intc.latch);
	state_save_register_global(intc.latch_pc);
	state_save_register_global(intc.latch_time);
	state_save_register_global(dmac.ctrl);
	state_save_register_global(dmac.stat);
	state_save_register_global(dmac.pcr);
	state_save_register_global(dmac.sqwc);
	state_save_register_global(dmac.rbsr);
	state_save_register_global(dmac.rbor);
	state_save_register_global(dmac.stadr);
	state_save_register_global(dmac.enable);
	state_save_register_global_pointer(ps2_ram, ram_size);
	state_save_register_global_pointer(ps2_spr, PS2_SPR_SIZE);
}

void ps2_ee_reset(void)
{
	int i;

	memset(&intc, 0, sizeof(intc));
	memset(&dmac, 0, sizeof(dmac));
	memset(timers, 0, sizeof(timers));
	memset(dma, 0, sizeof(dma));

	for (i = 0; i < 4; ++i)
		timer_adjust(timer_event[i], TIME_NEVER, i, 0);
}

