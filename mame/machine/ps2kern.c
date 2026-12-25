// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 kernel of the EE, implemented in C.
 *
 * The BIOS is never executed. All the state is in the memory of the EE, in the
 * area reserved to the original kernel, as some games access the context of
 * the threads.
 */

/*
 * Differences from MAME:
 *
 * MAME executes the original BIOS. This kernel is derived from the Play!
 * emulator, converted to C. The handlers of the interrupts are called by a
 * state machine in C, and not by a program for the EE, with only a small
 * trampoline executed by the EE when an handler returns.
 */

#include "driver.h"
#include "ps2.h"

/* layout of the memory reserved to the kernel */
#define STATE_BASE 0x4000
#define INTERRUPT_CONTEXT 0x4400
#define DECI2_BASE 0x8000
#define INTC_HANDLER_BASE 0xa000
#define DMAC_HANDLER_BASE 0xc000
#define SEMA_BASE 0xe000
#define SYSCALL_BASE 0x10000
#define ALARM_BASE 0x10800
#define THREAD_BASE 0x11000
#define KERNEL_STACK_TOP 0x30000

/* trampolines, in the memory of the BIOS */
#define TRAMPOLINE_BASE 0x1fc00000
#define TRAMPOLINE_THREAD_EXIT (TRAMPOLINE_BASE + 0x00)
#define TRAMPOLINE_IDLE (TRAMPOLINE_BASE + 0x10)
#define TRAMPOLINE_INTERRUPT (TRAMPOLINE_BASE + 0x20)
#define TRAMPOLINE_SYSCALL (TRAMPOLINE_BASE + 0x30)

#define SYSCALL_IDLE 0x666
#define SYSCALL_INTERRUPT_RETURN 0x667
#define SYSCALL_CUSTOM_RETURN 0x668

#define CONTEXT_SIZE 0x2a0
#define FRAME_RESERVE 0x20

#define MAX_THREAD 256
#define MAX_SEMA 256
#define MAX_HANDLER 128
#define MAX_DECI2 32
#define MAX_ALARM 4
#define MAX_SIF_DMA 32

#define LOG_SYSCALL 0 /* trace of the system calls */

#define SR_ENABLED (R5900_SR_IE | R5900_SR_EIE)

enum {
	GPR_V0 = 2, GPR_V1, GPR_A0, GPR_A1, GPR_A2, GPR_A3, GPR_T0,
	GPR_K0 = 26, GPR_K1, GPR_GP, GPR_SP, GPR_FP, GPR_RA
};

enum {
	THREAD_RUNNING = 1, THREAD_SLEEPING, THREAD_WAITING, THREAD_SUSPENDED,
	THREAD_SUSPENDED_WAITING, THREAD_SUSPENDED_SLEEPING, THREAD_ZOMBIE
};

struct kernel_state {
	UINT32 idle_thread;
	UINT32 current_thread;
	UINT32 vsync_flag[2];
	UINT32 thread_head;
	UINT32 handler_head[2]; /* for INTC and DMAC */
	UINT32 next_thread;
	UINT32 sif_dma_index;
	UINT32 sif_dma_time[MAX_SIF_DMA];

	/* dispatch of the current interrupt */
	UINT32 int_dmac; /* if it's of the DMAC, or of the INTC */
	UINT32 int_pending; /* mask of the lines to process */
	UINT32 int_line; /* line in process, or -1 */
	UINT32 int_next; /* next handler to check */
	UINT32 int_alarm; /* next alarm to check, or -1 */
	UINT32 int_alarm_active; /* the alarm callback is in execution */
};

struct kernel_thread {
	UINT32 valid;
	UINT32 next;
	UINT32 status;
	UINT32 context;
	UINT32 stack_base;
	UINT32 heap_base;
	UINT32 proc;
	UINT32 epc;
	UINT32 gp;
	UINT32 init_priority;
	UINT32 priority;
	UINT32 sema_wait;
	UINT32 wakeup_count;
	UINT32 stack_size;
};

struct kernel_sema {
	UINT32 valid;
	UINT32 count;
	UINT32 max_count;
	UINT32 wait_count;
	UINT32 wait_head;
	UINT32 option;
};

struct kernel_handler {
	UINT32 valid;
	UINT32 next;
	UINT32 line;
	UINT32 address;
	UINT32 arg;
	UINT32 gp;
};

struct kernel_deci2 {
	UINT32 valid;
	UINT32 device;
	UINT32 buffer;
};

struct kernel_alarm {
	UINT32 valid;
	UINT32 delay;
	UINT32 compare;
	UINT32 callback;
	UINT32 arg;
	UINT32 gp;
};

/**
 * Context of a thread. The registers are in order, because some games access
 * them. The slot of R0 has SA, the ones of K0 and K1 have HI and LO.
 */
struct kernel_context {
	r5900_quad r[32];
	r5900_quad fpr[8];
	UINT32 fcr31;
	UINT32 acc;
	UINT32 reserved[6];
};

static struct r5900_state* ee;

/* arguments of the executable, separated by a zero, and terminated by two */
static char boot_arguments[256];

/*
 * Detection of the idle loops made with system calls. It's only an heuristic to skip
 * cycles.
 */
static struct {
	UINT32 sema;
	UINT32 sema_count;
	UINT32 rotate[2];
	UINT32 rotate_count;
} idle;

#define K ((struct kernel_state*)(ps2_ram + STATE_BASE))
#define PTR(address) ps2_ee_ptr(address)
#define PTR32(address) ((UINT32*)PTR(address))

#define ARG(n) (ee->r[GPR_A0 + (n)].w[0])
#define RETURN(value) (ee->r[GPR_V0].sd[0] = (INT32)(value))

/*
 * Tables of structures. The identifiers of the threads, of the handlers and of
 * the alarms start from 1, the ones of the semaphores from 0. Some games wait
 * for the semaphore 0 without creating it.
 */

static struct kernel_thread* thread_get(UINT32 id)
{
	struct kernel_thread* t = (struct kernel_thread*)(ps2_ram + THREAD_BASE) + id - 1;

	return id - 1 < MAX_THREAD && t->valid ? t : 0;
}

static struct kernel_sema* sema_get(UINT32 id)
{
	struct kernel_sema* s = (struct kernel_sema*)(ps2_ram + SEMA_BASE) + id;

	return id < MAX_SEMA && s->valid ? s : 0;
}

static struct kernel_handler* handler_table(int dmac)
{
	return (struct kernel_handler*)(ps2_ram + (dmac ? DMAC_HANDLER_BASE : INTC_HANDLER_BASE));
}

static struct kernel_handler* handler_get(int dmac, UINT32 id)
{
	struct kernel_handler* h = handler_table(dmac) + id - 1;

	return id - 1 < MAX_HANDLER && h->valid ? h : 0;
}

static struct kernel_alarm* alarm_get(UINT32 id)
{
	struct kernel_alarm* a = (struct kernel_alarm*)(ps2_ram + ALARM_BASE) + id - 1;

	return id - 1 < MAX_ALARM && a->valid ? a : 0;
}

static UINT32 thread_alloc(void)
{
	struct kernel_thread* table = (struct kernel_thread*)(ps2_ram + THREAD_BASE);
	UINT32 i;

	/* start from the last one allocated, to not reuse the identifiers soon */
	for (i = 0; i < MAX_THREAD; ++i) {
		UINT32 index = (K->next_thread + i) % MAX_THREAD;
		if (!table[index].valid) {
			memset(&table[index], 0, sizeof(table[index]));
			table[index].valid = 1;
			K->next_thread = (index + 1) % MAX_THREAD;
			return index + 1;
		}
	}

	return -1;
}

/*
 * Scheduler
 */

static struct kernel_context* context_get(const struct kernel_thread* t)
{
	return PTR(t->context);
}

static void context_save(struct kernel_context* c)
{
	int i;

	for (i = 1; i < 32; ++i) {
		if (i != GPR_K0 && i != GPR_K1)
			c->r[i] = ee->r[i];
	}
	memcpy(c->fpr, ee->fpr, sizeof(c->fpr));
	c->r[0].w[0] = ee->sa;
	c->r[GPR_K0] = ee->hi;
	c->r[GPR_K1] = ee->lo;
	c->acc = ee->acc;
	c->fcr31 = ee->fcr31;
}

static void context_load(const struct kernel_context* c)
{
	int i;

	for (i = 1; i < 32; ++i) {
		if (i != GPR_K0 && i != GPR_K1)
			ee->r[i] = c->r[i];
	}
	memcpy(ee->fpr, c->fpr, sizeof(c->fpr));
	ee->sa = c->r[0].w[0] & 0xf;
	ee->hi = c->r[GPR_K0];
	ee->lo = c->r[GPR_K1];
	ee->acc = c->acc;
	ee->fcr31 = c->fcr31;
}

/**
 * Insert in the ready list, after the threads with the same priority.
 */
static void thread_link(UINT32 id)
{
	struct kernel_thread* t = thread_get(id);
	UINT32* next = &K->thread_head;

	while (*next && thread_get(*next)->priority <= t->priority)
		next = &thread_get(*next)->next;

	t->next = *next;
	*next = id;
}

/**
 * Remove from the list. Nothing is done if the thread isn't present.
 */
static void list_unlink(UINT32* head, UINT32 id)
{
	while (*head) {
		struct kernel_thread* t = thread_get(*head);
		if (*head == id) {
			*head = t->next;
			t->next = 0;
			return;
		}
		head = &t->next;
	}
}

static void thread_unlink(UINT32 id)
{
	list_unlink(&K->thread_head, id);
}

static void reschedule(void)
{
	UINT32 id;
	struct kernel_thread* t;

	if ((ee->cop0[R5900_COP0_STATUS] & (SR_ENABLED | R5900_SR_EXL)) != SR_ENABLED)
		return;

	/* the program didn't call yet SetupThread */
	if (K->current_thread == 0)
		return;

	id = K->thread_head ? K->thread_head : K->idle_thread;
	if (id == K->current_thread)
		return;

	/*
	 * The idle thread doesn't have a context, and it always restarts from the
	 * first instruction, because the registers are the ones of another thread.
	 */
	t = thread_get(K->current_thread);
	if (K->current_thread != K->idle_thread) {
		t->epc = ee->pc;
		t->context = ee->r[GPR_SP].w[0] - CONTEXT_SIZE;
		context_save(context_get(t));
	}

	K->current_thread = id;
	idle.sema_count = 0;
	if (id != idle.rotate[0] && id != idle.rotate[1])
		idle.rotate_count = 0;

	t = thread_get(id);
	ee->pc = t->epc;
	if (id != K->idle_thread)
		context_load(context_get(t));
}

/**
 * Prepare the context of a thread to start it from the begin.
 */
static void thread_reset(UINT32 id)
{
	struct kernel_thread* t = thread_get(id);
	UINT32 top = t->stack_base + t->stack_size;
	struct kernel_context* c;

	t->context = top - CONTEXT_SIZE;
	t->priority = t->init_priority;

	c = context_get(t);
	c->r[GPR_SP].d[0] = top - FRAME_RESERVE;
	c->r[GPR_FP].d[0] = top - FRAME_RESERVE;
	c->r[GPR_GP].d[0] = t->gp;
	c->r[GPR_RA].d[0] = TRAMPOLINE_THREAD_EXIT;
}

static void sema_release(UINT32 id, int cancelled)
{
	struct kernel_sema* s = sema_get(id);
	UINT32 thread_id = s->wait_head;
	struct kernel_thread* t = thread_get(thread_id);

	s->wait_head = t->next;
	--s->wait_count;
	t->next = 0;
	t->sema_wait = 0;

	context_get(t)->r[GPR_V0].sd[0] = cancelled ? -1 : (INT32)id;

	if (t->status == THREAD_SUSPENDED_WAITING) {
		t->status = THREAD_SUSPENDED;
	} else {
		t->status = THREAD_RUNNING;
		thread_link(thread_id);
	}
}

static void sema_cancel(struct kernel_thread* t, UINT32 id)
{
	struct kernel_sema* s = sema_get(t->sema_wait);

	if (s) {
		list_unlink(&s->wait_head, id);
		--s->wait_count;
	}
	t->sema_wait = 0;
}

/*
 * Interrupts
 */

static void alarm_update(void)
{
	UINT32 compare = ~0;
	int i;

	for (i = 1; i <= MAX_ALARM; ++i) {
		const struct kernel_alarm* a = alarm_get(i);
		if (a && a->compare < compare)
			compare = a->compare;
	}

	if (compare == ~0)
		return;

	ps2_ee_write32(PS2_T3_MODE, 0x583); /* enable, horizontal blank, compare interrupt */
	ps2_ee_write32(PS2_T3_COMP, compare & 0xffff);
	if (!(ps2_ee_read32(PS2_INTC_MASK) & (1 << PS2_INTC_TIMER3)))
		ps2_ee_write32(PS2_INTC_MASK, 1 << PS2_INTC_TIMER3);
}

static void interrupt_call(UINT32 address, UINT32 gp)
{
	ee->r[GPR_GP].sd[0] = (INT32)gp;
	ee->r[GPR_SP].d[0] = KERNEL_STACK_TOP - 0x100;
	ee->r[GPR_RA].d[0] = TRAMPOLINE_INTERRUPT;
	ee->pc = address;
}

/**
 * Call the next handler of the current interrupt, or return from it.
 */
static void interrupt_dispatch(void)
{
	while (1) {
		/* handlers of the line in process */
		while (K->int_next) {
			const struct kernel_handler* h = handler_get(K->int_dmac, K->int_next);

			if (!h) {
				K->int_next = 0;
				break;
			}

			K->int_next = h->next;
			if (h->line == K->int_line) {
				ee->r[GPR_A0].d[0] = h->line;
				ee->r[GPR_A1].sd[0] = (INT32)h->arg;
				interrupt_call(h->address, h->gp);
				return;
			}
		}

		/* alarms, after the handlers of the timer 3 */
		while (K->int_alarm != ~0U && K->int_alarm <= MAX_ALARM) {
			UINT32 id = K->int_alarm;
			struct kernel_alarm* a = alarm_get(id);

			++K->int_alarm;
			if (a && (a->compare & 0xffff) == ps2_ee_read32(PS2_T3_COMP)) {
				ee->r[GPR_A0].d[0] = id;
				ee->r[GPR_A1].d[0] = a->delay;
				ee->r[GPR_A2].sd[0] = (INT32)a->arg;
				K->int_alarm_active = id;
				interrupt_call(a->callback, a->gp);
				return;
			}
		}
		if (K->int_alarm != ~0U) {
			K->int_alarm = ~0;
			alarm_update();
		}

		if (!K->int_pending)
			break;

		/* next line, the DMA channels are processed from the last one */
		if (K->int_dmac) {
			K->int_line = 31 - __builtin_clz(K->int_pending);
			ps2_ee_write32(PS2_D_STAT, 1 << K->int_line);
		} else {
			K->int_line = __builtin_ctz(K->int_pending);
			ps2_intc_clear(K->int_line);
			if (K->int_line == PS2_INTC_TIMER3)
				K->int_alarm = 1;
		}
		K->int_pending &= ~(1 << K->int_line);
		K->int_next = K->handler_head[K->int_dmac];
	}

	/* return to the thread, or to a higher priority one */
	if (K->current_thread != K->idle_thread) {
		context_load((const struct kernel_context*)(ps2_ram + INTERRUPT_CONTEXT));
		ee->pc = ee->cop0[R5900_COP0_EPC];
	} else {
		ee->pc = TRAMPOLINE_IDLE;
	}
	ee->cop0[R5900_COP0_STATUS] &= ~R5900_SR_EXL;
	/* some handlers change the status register, and expect it to be restored */
	ee->cop0[R5900_COP0_STATUS] |= R5900_SR_IE;
	reschedule();
}

void ps2_kernel_interrupt(struct r5900_state* state)
{
	UINT32 pending = ps2_ee_read32(PS2_INTC_MASK) & ps2_intc_stat();

	idle.sema_count = 0;
	idle.rotate_count = 0;

	K->int_dmac = pending == 0;
	if (K->int_dmac) {
		UINT32 stat = ps2_ee_read32(PS2_D_STAT);
		pending = (stat >> 16) & stat & 0x63ff;
	}
	K->int_pending = pending;
	K->int_next = 0;
	K->int_alarm = ~0;
	K->int_alarm_active = 0;

	if (K->current_thread != K->idle_thread)
		context_save((struct kernel_context*)(ps2_ram + INTERRUPT_CONTEXT));

	ee->cop0[R5900_COP0_CAUSE] = K->int_dmac ? 0x800 : 0x400;
	ee->cop0[R5900_COP0_EPC] = ee->pc;
	ee->cop0[R5900_COP0_STATUS] |= R5900_SR_EXL;
	/* used by some games to check if they are in an interrupt */
	ee->cop0[R5900_COP0_STATUS] &= ~R5900_SR_IE;

	interrupt_dispatch();
}

static void interrupt_return(void)
{
	if (K->int_alarm_active) {
		/* the alarms are called only once */
		struct kernel_alarm* a = alarm_get(K->int_alarm_active);
		if (a)
			a->valid = 0;
		K->int_alarm_active = 0;
	} else if (ee->r[GPR_V0].sd[0] < 0) {
		/* the handler asked to not call the next ones */
		K->int_next = 0;
	}

	interrupt_dispatch();
}

void ps2_kernel_eret(struct r5900_state* state)
{
	if (ee->cop0[R5900_COP0_STATUS] & R5900_SR_ERL) {
		ee->pc = ee->cop0[R5900_COP0_ERROREPC];
		ee->cop0[R5900_COP0_STATUS] &= ~R5900_SR_ERL;
	} else {
		ee->pc = ee->cop0[R5900_COP0_EPC];
		ee->cop0[R5900_COP0_STATUS] &= ~R5900_SR_EXL;
	}
	reschedule();
}

/**
 * Set the flags requested by SetVSyncFlag.
 */
void ps2_kernel_vblank_flag(void)
{
	if (K->vsync_flag[0])
		*PTR32(K->vsync_flag[0]) = 1;
	if (K->vsync_flag[1]) {
		PTR32(K->vsync_flag[1])[0] = ps2_gs_read(PS2_GS_CSR);
		PTR32(K->vsync_flag[1])[1] = 0;
	}
	K->vsync_flag[0] = 0;
	K->vsync_flag[1] = 0;
}

/*
 * System calls
 */

static void sc_add_handler(int dmac)
{
	struct kernel_handler* table = handler_table(dmac);
	UINT32 next = ARG(2);
	UINT32* link = &K->handler_head[dmac];
	UINT32 id;

	for (id = 1; id <= MAX_HANDLER && table[id - 1].valid; ++id)
		;
	if (id > MAX_HANDLER) {
		RETURN(-1);
		return;
	}

	table[id - 1].valid = 1;
	table[id - 1].line = ARG(0);
	table[id - 1].address = ARG(1);
	table[id - 1].arg = ARG(3);
	table[id - 1].gp = ee->r[GPR_GP].w[0];

	/* at the start, at the end, or before the specified one */
	if (next) {
		while (*link && *link != next)
			link = &table[*link - 1].next;
	}
	table[id - 1].next = *link;
	*link = id;

	RETURN(id);
}

static void sc_remove_handler(int dmac)
{
	struct kernel_handler* table = handler_table(dmac);
	struct kernel_handler* h = handler_get(dmac, ARG(1));
	UINT32* link = &K->handler_head[dmac];
	int count = 0;
	int i;

	if (!h) {
		RETURN(-1);
		return;
	}

	while (*link && *link != ARG(1))
		link = &table[*link - 1].next;
	if (*link)
		*link = h->next;
	/* the interrupt in process can refer to it */
	if (K->int_dmac == dmac && K->int_next == ARG(1))
		K->int_next = h->next;
	h->valid = 0;

	for (i = 0; i < MAX_HANDLER; ++i) {
		if (table[i].valid && table[i].line == ARG(0))
			++count;
	}

	RETURN(count);
}

/**
 * Change a bit of a mask register, that are inverted by a write.
 */
static void sc_mask(UINT32 address, UINT32 bit, int enable)
{
	int enabled = (ps2_ee_read32(address) & bit) != 0;

	if (enabled != enable)
		ps2_ee_write32(address, bit);
	RETURN(enabled != enable);
}

static void sc_set_alarm(void)
{
	struct kernel_alarm* table = (struct kernel_alarm*)(ps2_ram + ALARM_BASE);
	int i;

	for (i = 0; i < MAX_ALARM; ++i) {
		if (!table[i].valid) {
			table[i].valid = 1;
			table[i].delay = ARG(0);
			table[i].compare = ps2_ee_read32(PS2_T3_COUNT) + ARG(0);
			table[i].callback = ARG(1);
			table[i].arg = ARG(2);
			table[i].gp = ee->r[GPR_GP].w[0];
			alarm_update();
			RETURN(i + 1);
			return;
		}
	}

	RETURN(-1);
}

static void sc_create_thread(void)
{
	const UINT32* param = PTR32(ARG(0));
	const struct kernel_thread* parent = thread_get(K->current_thread);
	UINT32 id = thread_alloc();
	struct kernel_thread* t;

	if (id == ~0U) {
		RETURN(-1);
		return;
	}

	t = thread_get(id);
	t->status = THREAD_ZOMBIE;
	t->proc = param[1];
	t->epc = param[1];
	t->stack_base = param[2];
	t->stack_size = param[3];
	t->gp = param[4];
	t->init_priority = param[5];
	t->heap_base = parent ? parent->heap_base : 0;
	thread_reset(id);

	RETURN(id);
}

static void sc_delete_thread(void)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id);

	if (!t || id == K->current_thread || id == K->idle_thread || t->status != THREAD_ZOMBIE) {
		RETURN(-1);
		return;
	}

	t->valid = 0;
	RETURN(id);
}

static void sc_start_thread(void)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id);

	if (!t || t->status != THREAD_ZOMBIE) {
		RETURN(-1);
		return;
	}

	t->status = THREAD_RUNNING;
	t->epc = t->proc;
	context_get(t)->r[GPR_A0].sd[0] = (INT32)ARG(1);
	RETURN(id);
	thread_link(id);
	reschedule();
}

static void sc_exit_thread(int delete)
{
	UINT32 id = K->current_thread;
	struct kernel_thread* t = thread_get(id);

	t->status = THREAD_ZOMBIE;
	thread_unlink(id);
	reschedule();
	if (delete)
		t->valid = 0;
	else
		thread_reset(id);
}

static void sc_terminate_thread(void)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id);

	if (!t || id == K->current_thread || t->status == THREAD_ZOMBIE) {
		RETURN(-1);
		return;
	}

	if (t->status == THREAD_RUNNING)
		thread_unlink(id);
	else if (t->status == THREAD_WAITING || t->status == THREAD_SUSPENDED_WAITING)
		sema_cancel(t, id);
	t->status = THREAD_ZOMBIE;
	thread_reset(id);
	RETURN(id);
}

static void sc_change_priority(int interrupt)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id ? id : K->current_thread);
	UINT32 previous;

	if (!t) {
		RETURN(-1);
		return;
	}
	if (!id)
		id = K->current_thread;

	previous = t->priority;
	t->priority = ARG(1);
	RETURN(previous);

	if (t->status == THREAD_RUNNING) {
		thread_unlink(id);
		thread_link(id);
	}
	if (!interrupt)
		reschedule();
}

static void sc_rotate(void)
{
	UINT32 priority = ARG(0);
	UINT32 before = K->current_thread;
	UINT32 id = K->thread_head;

	while (id && thread_get(id)->priority != priority)
		id = thread_get(id)->next;
	if (id) {
		thread_unlink(id);
		thread_link(id);
	}
	RETURN(priority);
	reschedule();

	/* threads that only pass the control to each other are waiting for an interrupt */
	if ((before == idle.rotate[0] || before == idle.rotate[1])
		&& (K->current_thread == idle.rotate[0] || K->current_thread == idle.rotate[1])) {
		if (++idle.rotate_count > 1000)
			r5900_end_slice(1);
	} else {
		idle.rotate_count = 0;
	}
	idle.rotate[0] = before;
	idle.rotate[1] = K->current_thread;
}

static void sc_release_wait(int interrupt)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id);

	if (!t || id == K->current_thread) {
		RETURN(-1);
		return;
	}

	switch (t->status) {
	case THREAD_WAITING :
		sema_cancel(t, id);
		context_get(t)->r[GPR_V0].sd[0] = -1;
		break;
	case THREAD_SLEEPING :
		t->wakeup_count = 0;
		break;
	default :
		RETURN(-1);
		return;
	}

	t->status = THREAD_RUNNING;
	thread_link(id);
	RETURN(id);
	if (!interrupt)
		reschedule();
}

static void sc_refer_thread(void)
{
	UINT32 id = ARG(0) ? ARG(0) : K->current_thread;
	const struct kernel_thread* t = thread_get(id);
	UINT32 status = 0;
	UINT32 wait = 0;

	if (id >= MAX_THREAD) {
		RETURN(-1);
		return;
	}
	if (!t) {
		/* deleted thread */
		RETURN(0);
		return;
	}

	switch (t->status) {
	case THREAD_RUNNING : status = id == K->current_thread ? 0x01 : 0x02; break;
	case THREAD_SLEEPING : status = 0x04; wait = 1; break;
	case THREAD_WAITING : status = 0x04; wait = 2; break;
	case THREAD_SUSPENDED : status = 0x08; break;
	case THREAD_SUSPENDED_SLEEPING : status = 0x0c; wait = 1; break;
	case THREAD_SUSPENDED_WAITING : status = 0x0c; wait = 2; break;
	case THREAD_ZOMBIE : status = 0x10; break;
	}

	if (ARG(1)) {
		UINT32* info = PTR32(ARG(1));
		info[0] = status;
		info[1] = t->proc;
		info[2] = t->stack_base;
		info[3] = t->stack_size;
		info[4] = t->gp;
		info[5] = t->init_priority;
		info[6] = t->priority;
		info[9] = wait;
		info[10] = t->sema_wait;
		info[11] = t->wakeup_count;
	}

	RETURN(status);
}

static void sc_sleep_thread(void)
{
	struct kernel_thread* t = thread_get(K->current_thread);

	RETURN(K->current_thread);
	if (t->wakeup_count) {
		--t->wakeup_count;
	} else {
		t->status = THREAD_SLEEPING;
		thread_unlink(K->current_thread);
		reschedule();
	}
}

static void sc_wakeup_thread(int interrupt)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id);

	if (!t || id == K->current_thread || t->status == THREAD_ZOMBIE) {
		/* an interrupt can wake up the thread that it's interrupting */
		if (t && interrupt && t->status == THREAD_RUNNING) {
			++t->wakeup_count;
			RETURN(id);
			return;
		}
		RETURN(-1);
		return;
	}

	RETURN(id);
	switch (t->status) {
	case THREAD_SLEEPING :
		t->status = THREAD_RUNNING;
		thread_link(id);
		break;
	case THREAD_SUSPENDED_SLEEPING :
		t->status = THREAD_SUSPENDED;
		break;
	default :
		++t->wakeup_count;
		return;
	}
	if (!interrupt)
		reschedule();
}

static void sc_cancel_wakeup(void)
{
	struct kernel_thread* t = thread_get(ARG(0) ? ARG(0) : K->current_thread);

	if (!t) {
		RETURN(-1);
		return;
	}

	RETURN(t->wakeup_count);
	t->wakeup_count = 0;
}

static void sc_suspend_thread(int interrupt)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id);

	if (!t || (id == K->current_thread && !interrupt)) {
		RETURN(-1);
		return;
	}

	switch (t->status) {
	case THREAD_RUNNING :
		t->status = THREAD_SUSPENDED;
		thread_unlink(id);
		break;
	case THREAD_WAITING : t->status = THREAD_SUSPENDED_WAITING; break;
	case THREAD_SLEEPING : t->status = THREAD_SUSPENDED_SLEEPING; break;
	default :
		RETURN(-1);
		return;
	}

	RETURN(id);
	if (!interrupt)
		reschedule();
}

static void sc_resume_thread(int interrupt)
{
	UINT32 id = ARG(0);
	struct kernel_thread* t = thread_get(id);

	if (!t) {
		RETURN(-1);
		return;
	}

	switch (t->status) {
	case THREAD_SUSPENDED :
		t->status = THREAD_RUNNING;
		thread_link(id);
		break;
	case THREAD_SUSPENDED_WAITING : t->status = THREAD_WAITING; break;
	case THREAD_SUSPENDED_SLEEPING : t->status = THREAD_SLEEPING; break;
	default :
		RETURN(-1);
		return;
	}

	RETURN(id);
	if (!interrupt)
		reschedule();
}

static void sc_setup_thread(void)
{
	UINT32 stack_size = ARG(2);
	/* the kernel reserves the last page, some games expect an exact size */
	UINT32 top = ARG(1) == ~0U ? ps2_ram_size - 0x1000 : ARG(1) + stack_size;
	UINT32 args = ARG(3);
	UINT32 count = 0;
	UINT32 payload;
	const char* s;
	UINT32 id;
	struct kernel_thread* t;

	for (s = boot_arguments; *s; s += strlen(s) + 1)
		++count;
	*PTR32(args) = count;
	payload = args + 4 + (count + 1) * 4;
	count = 0;
	for (s = boot_arguments; *s; s += strlen(s) + 1) {
		*PTR32(args + 4 + count * 4) = payload;
		strcpy(PTR(payload), s);
		payload += strlen(s) + 1;
		++count;
	}
	*PTR32(args + 4 + count * 4) = 0;

	if (K->current_thread == 0 || K->current_thread == K->idle_thread) {
		id = thread_alloc();
	} else {
		/* called again by a new executable */
		id = K->current_thread;
		thread_unlink(id);
	}

	/* the priority must be 0, some games call RotateThreadReadyQueue(0) */
	t = thread_get(id);
	t->status = THREAD_RUNNING;
	t->stack_base = top - stack_size;
	t->stack_size = stack_size;
	t->init_priority = 0;
	t->priority = 0;
	t->context = 0;
	thread_link(id);
	K->current_thread = id;

	RETURN(top - CONTEXT_SIZE);
}

static void sc_setup_heap(void)
{
	struct kernel_thread* t = thread_get(K->current_thread);

	t->heap_base = ARG(1) == ~0U ? t->stack_base : ARG(0) + ARG(1);
	RETURN(t->heap_base);
}

static void sc_create_sema(void)
{
	const UINT32* param = PTR32(ARG(0));
	struct kernel_sema* table = (struct kernel_sema*)(ps2_ram + SEMA_BASE);
	int i;

	for (i = 0; i < MAX_SEMA; ++i) {
		if (!table[i].valid) {
			table[i].valid = 1;
			table[i].max_count = param[1];
			table[i].count = param[2];
			table[i].option = param[5];
			table[i].wait_count = 0;
			table[i].wait_head = 0;
			RETURN(i);
			return;
		}
	}

	RETURN(-1);
}

static void sc_delete_sema(void)
{
	UINT32 id = ARG(0);
	struct kernel_sema* s = sema_get(id);

	if (!s) {
		RETURN(-1);
		return;
	}

	/* set it now, because the current thread can change */
	RETURN(id);
	while (s->wait_count)
		sema_release(id, 1);
	s->valid = 0;
	reschedule();
}

/**
 * A thread using always the same semaphore, without any other event, is
 * waiting for an interrupt.
 */
static void sema_idle(UINT32 id)
{
	if (idle.sema != id) {
		idle.sema = id;
		idle.sema_count = 0;
	} else if (++idle.sema_count > 200) {
		r5900_end_slice(1);
	}
}

static void sc_signal_sema(int interrupt)
{
	UINT32 id = ARG(0);
	struct kernel_sema* s = sema_get(id);

	/*
	 * The original kernel saves the context in the stack at every call, and
	 * some games depend on the content of the stack below the pointer.
	 */
	memset(PTR(ee->r[GPR_SP].w[0] - CONTEXT_SIZE), 0, CONTEXT_SIZE);

	if (!s) {
		RETURN(-1);
		return;
	}

	sema_idle(id);
	RETURN(id);
	if (s->wait_count) {
		sema_release(id, 0);
		if (!interrupt)
			reschedule();
	} else {
		++s->count;
	}
}

static void sc_wait_sema(void)
{
	UINT32 id = ARG(0);
	struct kernel_sema* s = sema_get(id);

	if (!s) {
		RETURN(-1);
		return;
	}

	sema_idle(id);
	RETURN(id);
	if (s->count) {
		--s->count;
	} else {
		UINT32 thread_id = K->current_thread;
		struct kernel_thread* t = thread_get(thread_id);
		UINT32* link = &s->wait_head;

		t->status = THREAD_WAITING;
		thread_unlink(thread_id);
		while (*link)
			link = &thread_get(*link)->next;
		*link = thread_id;
		t->sema_wait = id;
		++s->wait_count;
		reschedule();
	}
}

static void sc_poll_sema(void)
{
	struct kernel_sema* s = sema_get(ARG(0));

	if (!s || s->count == 0) {
		RETURN(-1);
		return;
	}

	--s->count;
	RETURN(ARG(0));
}

static void sc_refer_sema(void)
{
	const struct kernel_sema* s = sema_get(ARG(0));
	UINT32* info = PTR32(ARG(1));

	if (!s) {
		RETURN(-1);
		return;
	}

	info[0] = s->count;
	info[1] = s->max_count;
	info[3] = s->wait_count;
	info[5] = s->option;
	RETURN(ARG(0));
}

static void sc_set_syscall(void)
{
	UINT32 number = ARG(0);

	if (number < 0x100) {
		PTR32(SYSCALL_BASE)[number] = ARG(1);
	} else if (number == 0x12c) {
		/*
		 * The original kernel doesn't check the limits, and a version of
		 * the CD/DVD library uses it to set the handler of the timer 3.
		 */
		UINT32 address = ARG(1) & 0x1fffffff;
		ee->r[GPR_A0].d[0] = PS2_INTC_TIMER3;
		ee->r[GPR_A1].d[0] = address;
		ee->r[GPR_A2].d[0] = 0;
		ee->r[GPR_A3].d[0] = 0;
		sc_add_handler(0);
		sc_mask(PS2_INTC_MASK, 1 << PS2_INTC_TIMER3, 1);
	}
	RETURN(0);
}

static void sc_sif_dma_stat(void)
{
	UINT32 index = ARG(0) - 1;

	/*
	 * The transfers are immediate, but some games expect to see them queued
	 * for some time.
	 */
	if (index < MAX_SIF_DMA && (UINT32)ps2_ee_cycles() - K->sif_dma_time[index] <= 1000)
		RETURN(1);
	else
		RETURN(-1);
}

static void sc_sif_set_dma(void)
{
	UINT32 list = ARG(0);
	UINT32 count = ARG(1) ? ARG(1) : 1;
	UINT32 index = K->sif_dma_index;
	UINT32 i;

	K->sif_dma_time[index] = ps2_ee_cycles();
	K->sif_dma_index = (index + 1) % MAX_SIF_DMA;

	/* set it now, because the transfer can start a new executable */
	RETURN(index + 1);
	for (i = 0; i < count; ++i) {
		const UINT32* x = PTR32(list + i * 16);
		ps2_sif_to_iop(x[0], x[1], (x[2] + 15) & ~15);
	}
}

static void sc_deci2(void)
{
	struct kernel_deci2* table = (struct kernel_deci2*)(ps2_ram + DECI2_BASE);
	UINT32 id = 0;
	UINT32* buffer = 0;

	if (ARG(0) == 0x03 || ARG(0) == 0x04) {
		id = *PTR32(ARG(1));
		if (id - 1 >= MAX_DECI2 || !table[id - 1].valid) {
			RETURN(1);
			return;
		}
		buffer = PTR32(table[id - 1].buffer);
	}

	switch (ARG(0)) {
	case 0x01 : /* open */
		for (id = 1; id <= MAX_DECI2 && table[id - 1].valid; ++id)
			;
		if (id > MAX_DECI2) {
			RETURN(-1);
			return;
		}
		table[id - 1].valid = 1;
		table[id - 1].device = PTR32(ARG(1))[0];
		table[id - 1].buffer = PTR32(ARG(1))[1];
		RETURN(id);
		break;
	case 0x03 : /* send */
		if (buffer[4]) {
			const UINT32* send = PTR32(buffer[4]);
			if (send[0] >= 12)
				logerror("%.*s", (int)send[0] - 12, (const char*)(send + 3));
			buffer[1] = 0;
		} else {
			buffer[1] = -1;
		}
		RETURN(1);
		break;
	case 0x04 : /* poll */
		buffer[3] = 0;
		RETURN(1);
		break;
	case 0x10 : /* print */
		logerror("%s", (const char*)PTR(*PTR32(ARG(1))));
		break;
	}
}

const struct ps2_patch* ps2_kernel_patch;

/**
 * Patch and invalidate the code. It's called also when a game invalidates the
 * cache, because the loader of some of them decompresses the executable by itself.
 */
static void apply_patch(void)
{
	const struct ps2_patch* patch;

	for (patch = ps2_kernel_patch; patch && patch->address; ++patch) {
		UINT32* code = (UINT32*)(ps2_ram + patch->address);
		if (*code == patch->old_data)
			*code = patch->new_data;
	}

	r5900_flush_code();
}

/**
 * Start the program already loaded in memory.
 */
static void sc_exec(void)
{
	UINT32 pc = ARG(0);
	UINT32 gp = ARG(1);
	UINT32 count = ARG(2);
	UINT32 args = ARG(3);
	UINT32 used = 0;
	UINT32 i;

	memset(boot_arguments, 0, sizeof(boot_arguments));
	for (i = 0; i < count; ++i) {
		const char* s = PTR(PTR32(args)[i]);
		UINT32 size = strlen(s) + 1;
		if (used + size + 1 > sizeof(boot_arguments))
			break;
		memcpy(boot_arguments + used, s, size);
		used += size;
	}

	/* remove the current thread and all the interrupt handlers */
	sc_exit_thread(1);
	memset(handler_table(0), 0, MAX_HANDLER * sizeof(struct kernel_handler));
	K->handler_head[0] = 0;
	ps2_ee_write32(PS2_INTC_MASK, ps2_ee_read32(PS2_INTC_MASK));

	ee->pc = pc;
	ee->r[GPR_GP].sd[0] = (INT32)gp;
	r5900_flush_code();
}

static void sc_load_exec(void)
{
	char path[128];
	char arguments[256];
	UINT32 used = 0;
	UINT32 i;

	memset(path, 0, sizeof(path));
	strncpy(path, PTR(ARG(0)), sizeof(path) - 1);

	memset(arguments, 0, sizeof(arguments));
	for (i = 0; i < ARG(1); ++i) {
		const char* s = PTR(PTR32(ARG(2))[i]);
		UINT32 size = strlen(s) + 1;
		if (used + size + 1 > sizeof(arguments))
			break;
		memcpy(arguments + used, s, size);
		used += size;
	}

	logerror("ps2: LoadExecPS2 %s\n", path);
	if (!ps2_kernel_boot(path, arguments))
		logerror("ps2: Failed to load %s\n", path);
}

void ps2_kernel_syscall(struct r5900_state* state)
{
	INT32 number = ee->r[GPR_V1].w[0];

	switch (number) {
	case SYSCALL_IDLE :
		reschedule();
		if (K->current_thread == K->idle_thread)
			r5900_end_slice(1);
		return;
	case SYSCALL_INTERRUPT_RETURN :
		interrupt_return();
		return;
	case SYSCALL_CUSTOM_RETURN :
	{
		const r5900_quad* frame = PTR(ee->r[GPR_SP].w[0]);
		ee->r[GPR_RA].d[0] = frame->d[0];
		ee->pc = frame->w[2];
		ee->cop0[R5900_COP0_STATUS] = (ee->cop0[R5900_COP0_STATUS] & ~R5900_SR_EXL) | frame->w[3];
		ee->r[GPR_SP].d[0] += 16;
		reschedule();
		return;
	}
	}

	/* the calls usable from an interrupt can have a negative number */
	if (number < 0)
		number = -number;
	number &= 0xff;

	if (LOG_SYSCALL)
		logerror("ps2: %d %08x syscall %02x %08x %08x %08x %08x\n", K->current_thread, ee->ppc, number, ARG(0), ARG(1), ARG(2), ARG(3));

	if (PTR32(SYSCALL_BASE)[number]) {
		/* system call of the game */
		r5900_quad* frame;
		ee->r[GPR_SP].d[0] -= 16;
		frame = PTR(ee->r[GPR_SP].w[0]);
		frame->d[0] = ee->r[GPR_RA].d[0];
		frame->w[2] = ee->pc;
		frame->w[3] = ee->cop0[R5900_COP0_STATUS] & R5900_SR_EXL;
		ee->r[GPR_RA].d[0] = TRAMPOLINE_SYSCALL;
		ee->pc = PTR32(SYSCALL_BASE)[number] & 0x1fffffff;
		ee->cop0[R5900_COP0_STATUS] |= R5900_SR_EXL;
		return;
	}

	switch (number) {
	case 0x02 : ps2_gs_set_crt(ARG(0) != 0, ARG(1), ARG(2) != 0); break;
	case 0x04 : logerror("ps2: Exit\n"); break;
	case 0x06 : sc_load_exec(); break;
	case 0x07 : sc_exec(); break;
	case 0x0d :
	case 0x0e :
		logerror("ps2: Exception handler %d at %08x\n", ARG(0), ARG(1));
		RETURN(ARG(1));
		break;
	case 0x10 : sc_add_handler(0); break;
	case 0x11 : sc_remove_handler(0); break;
	case 0x12 : sc_add_handler(1); break;
	case 0x13 : sc_remove_handler(1); break;
	case 0x14 :
	case 0x1a : sc_mask(PS2_INTC_MASK, 1 << ARG(0), 1); break;
	case 0x15 :
	case 0x1b : sc_mask(PS2_INTC_MASK, 1 << ARG(0), 0); break;
	case 0x16 :
	case 0x1c : sc_mask(PS2_D_STAT, 0x10000 << ARG(0), 1); break;
	case 0x17 :
	case 0x1d : sc_mask(PS2_D_STAT, 0x10000 << ARG(0), 0); break;
	case 0x18 :
	case 0x1e : sc_set_alarm(); break;
	case 0x1f :
	{
		struct kernel_alarm* a = alarm_get(ARG(0));
		RETURN(a ? 0 : -1);
		if (a)
			a->valid = 0;
		alarm_update();
		break;
	}
	case 0x20 : sc_create_thread(); break;
	case 0x21 : sc_delete_thread(); break;
	case 0x22 : sc_start_thread(); break;
	case 0x23 : sc_exit_thread(0); break;
	case 0x24 : sc_exit_thread(1); break;
	case 0x25 : sc_terminate_thread(); break;
	case 0x29 : sc_change_priority(0); break;
	case 0x2a : sc_change_priority(1); break;
	case 0x2b : sc_rotate(); break;
	case 0x2d : sc_release_wait(0); break;
	case 0x2e : sc_release_wait(1); break;
	case 0x2f : RETURN(K->current_thread); break;
	case 0x30 :
	case 0x31 : sc_refer_thread(); break;
	case 0x32 : sc_sleep_thread(); break;
	case 0x33 : sc_wakeup_thread(0); break;
	case 0x34 : sc_wakeup_thread(1); break;
	case 0x35 :
	case 0x36 : sc_cancel_wakeup(); break;
	case 0x37 : sc_suspend_thread(0); break;
	case 0x38 : sc_suspend_thread(1); break;
	case 0x39 : sc_resume_thread(0); break;
	case 0x3a : sc_resume_thread(1); break;
	case 0x3c : sc_setup_thread(); break;
	case 0x3d : sc_setup_heap(); break;
	case 0x3e : RETURN(thread_get(K->current_thread)->heap_base); break;
	case 0x40 : sc_create_sema(); break;
	case 0x41 : sc_delete_sema(); break;
	case 0x42 : sc_signal_sema(0); break;
	case 0x43 : sc_signal_sema(1); break;
	case 0x44 : sc_wait_sema(); break;
	case 0x45 :
	case 0x46 : sc_poll_sema(); break;
	case 0x47 :
	case 0x48 : sc_refer_sema(); break;
	case 0x4b : *PTR32(ARG(0)) = 2 << 13; break; /* japanese, 4:3 */
	case 0x63 : RETURN(ee->cop0[ARG(0) & 31]); break;
	case 0x64 :
	case 0x68 :
		/* FlushCache, only the invalidation of the instruction cache has effect */
		if (ARG(0) & 2)
			apply_patch();
		break;
	case 0x70 : RETURN(ps2_gs_read(PS2_GS_IMR)); break;
	case 0x71 : ps2_gs_write(PS2_GS_IMR, ARG(0)); break;
	case 0x73 :
		K->vsync_flag[0] = ARG(0);
		K->vsync_flag[1] = ARG(1);
		RETURN(0);
		break;
	case 0x74 : sc_set_syscall(); break;
	case 0x76 : sc_sif_dma_stat(); break;
	case 0x4a : break; /* SetOsdConfigParam */
	case 0x6b : break; /* SifStopDma, the transfers are immediate */
	case 0x77 : sc_sif_set_dma(); break;
	case 0x78 :
		/* called by the handler of the SIF interrupt, after processing a packet */
		if ((INT32)ee->r[GPR_V1].w[0] < 0)
			ps2_sif_packet_processed();
		break;
	case 0x79 :
		ps2_sif_set(ARG(0), ARG(1));
		RETURN(0);
		break;
	case 0x7a : RETURN(ps2_sif_get(ARG(0))); break;
	case 0x7c : sc_deci2(); break;
	case 0x7e : RETURN(0x100); break;
	case 0x7f : RETURN(ps2_ram_size); break;
	default :
		logerror("ps2: Unknown system call %02x at %08x\n", number, ee->ppc);
		break;
	}
}

/*
 * Executables
 */

UINT32 ps2_kernel_load(const UINT8* data, UINT32 size)
{
	UINT32 entry, offset;
	int count, i;

	if (size < 52 || memcmp(data, "\177ELF\1\1", 6) != 0 || *(const UINT16*)(data + 18) != 8)
		return 0;

	entry = *(const UINT32*)(data + 24);
	offset = *(const UINT32*)(data + 28);
	count = *(const UINT16*)(data + 44);

	for (i = 0; i < count; ++i) {
		const UINT32* p = (const UINT32*)(data + offset + i * 32);
		UINT32 file_offset, address, file_size, memory_size, limit;
		UINT8* target;

		if (offset + (i + 1) * 32 > size)
			return 0;

		file_offset = p[1];
		if (p[2] >> 28 == 7) {
			/* scratchpad */
			address = p[2] & 0x0fffffff;
			target = ps2_spr;
			limit = PS2_SPR_SIZE;
		} else {
			address = p[2] & 0x1fffffff;
			target = ps2_ram;
			limit = ps2_ram_size;
		}
		file_size = p[4];
		memory_size = p[5];
		if (p[0] != 1 || memory_size == 0)
			continue;
		if (file_offset + file_size > size || address + memory_size > limit)
			return 0;

		memset(target + address, 0, memory_size);
		memcpy(target + address, data + file_offset, file_size);
	}

	apply_patch();

	return entry;
}

int ps2_kernel_boot(const char* path, const char* arguments)
{
	struct ps2_mc_file file;
	UINT8* data;
	UINT32 entry;
	UINT32 used;

	if (!ps2_mc_find(path, &file))
		return 0;

	data = malloc(file.size);
	if (!data)
		return 0;
	ps2_mc_read(&file, 0, data, file.size);

	ps2_kernel_reset();
	entry = ps2_kernel_load(data, file.size);
	free(data);
	if (!entry)
		return 0;

	memset(boot_arguments, 0, sizeof(boot_arguments));
	strcpy(boot_arguments, path);
	used = strlen(path) + 1;
	while (*arguments && used + strlen(arguments) + 2 < sizeof(boot_arguments)) {
		strcpy(boot_arguments + used, arguments);
		used += strlen(arguments) + 1;
		arguments += strlen(arguments) + 1;
	}

	ee->pc = entry;
	ee->npc = entry + 4;
	ee->r[GPR_A0].d[0] = entry;

	return 1;
}

static void trampoline(UINT8* bios, UINT32 address, UINT32 number)
{
	UINT32* code = (UINT32*)(bios + address - TRAMPOLINE_BASE);

	code[0] = 0x24030000 | number; /* li v1,number */
	code[1] = 0x0000000c; /* syscall */
	code[2] = 0x1000fffd; /* b start */
	code[3] = 0;
}

void ps2_kernel_reset(void)
{
	memset(ps2_ram, 0, KERNEL_STACK_TOP);
	memset(&idle, 0, sizeof(idle));

	/* the idle thread is the last one, the main thread must be the 1 */
	K->next_thread = MAX_THREAD - 1;
	K->idle_thread = thread_alloc();
	thread_get(K->idle_thread)->epc = TRAMPOLINE_IDLE;
	thread_get(K->idle_thread)->status = THREAD_ZOMBIE;

	ee->pc = TRAMPOLINE_IDLE;
	ee->npc = TRAMPOLINE_IDLE + 4;
	ee->cop0[R5900_COP0_STATUS] = SR_ENABLED | 0x70000000;

	/* some games expect to find these timers already started by the BIOS */
	ps2_ee_write32(PS2_T2_MODE, 0xc80);
	ps2_ee_write32(PS2_T3_MODE, 0xc83);
}

void ps2_kernel_init(void)
{
	UINT8* bios = auto_malloc(0x100000);
	UINT8* arguments = (UINT8*)boot_arguments; /* the state accepts only integer types */
	UINT32* state = (UINT32*)&idle;

	memset(bios, 0, 0x100000);
	trampoline(bios, TRAMPOLINE_THREAD_EXIT, 0x23);
	trampoline(bios, TRAMPOLINE_IDLE, SYSCALL_IDLE);
	trampoline(bios, TRAMPOLINE_INTERRUPT, SYSCALL_INTERRUPT_RETURN);
	trampoline(bios, TRAMPOLINE_SYSCALL, SYSCALL_CUSTOM_RETURN);
	r5900_map(TRAMPOLINE_BASE, 0x100000, bios);
	memory_set_bankptr(2, bios);

	ee = r5900_get_state();

	state_save_register_global_pointer(arguments, sizeof(boot_arguments));
	state_save_register_item_pointer("ps2kern", 0, state, sizeof(idle) / 4);
}

void ps2_kernel_log(void)
{
	UINT32 i;

	logerror("ps2kern: current %d pc %08x ra %08x sp %08x sr %08x\n", K->current_thread, ee->pc, ee->r[GPR_RA].w[0], ee->r[GPR_SP].w[0], ee->cop0[R5900_COP0_STATUS]);
	for (i = 1; i <= MAX_THREAD; ++i) {
		const struct kernel_thread* t = thread_get(i);
		if (t) {
			const struct kernel_context* c = context_get(t);
			logerror("ps2kern: thread %d status %d priority %d epc %08x ra %08x sp %08x sema %d\n",
				i, t->status, t->priority, t->epc, c->r[GPR_RA].w[0], c->r[GPR_SP].w[0], t->sema_wait);
		}
	}
}

