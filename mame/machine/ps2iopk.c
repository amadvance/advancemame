// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 IOP kernel in C.
 *
 * The modules loaded by the games are executed by the emulated CPU, but the
 * libraries of the system are in C. The stubs of the imports of a module call
 * these libraries with the SYSCALL instruction, or jump directly to the
 * libraries exported by the other loaded modules.
 *
 * All the switches of thread happen inside a SYSCALL, or inside the interrupt
 * exception, that is also implemented by a SYSCALL in its vector.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this system. It's derived from the Play! emulator, with
 * the state of the kernel out of the memory of the IOP, with the imports linked
 * when the module is loaded, and with the interrupts dispatched by the kernel.
 */

#include "driver.h"
#include "ps2iop.h"

#include <ctype.h>

/* set to 1 to log the calls of the libraries */
#define LOG_LIBRARY 0

UINT32* ps2_iop_r;

/*
 * Memory below the start of the allocator
 */

#define EXCEPTION_BASE 0x80
#define EXCEPTION_VECTOR 0x80000080
#define TRAP_BASE 0x100
#define TRAP_MAX 0x40
#define INTERRUPT_STACK_TOP 0x2000
#define MEMORY_BASE 0x10000
#define MEMORY_UNIT 0x100

#define STACK_RESERVE 0x10
#define STACK_DEFAULT 0x4000
#define STACK_CLEAR 0xb8

#define SR_IEC 0x01
#define SR_DEFAULT 0x401 /* interrupt line 0 enabled */

/* code of the SYSCALL instruction */
#define CODE(library, function) (((library) << 10) | (function))
#define OP_CODE(code) (((code) << 6) | 0x0c)
#define CODE_TRAP 0x3ff
#define CODE_UNLINKED 0x3fe

#define IMPORT_MAGIC 0x41e00000
#define EXPORT_MAGIC 0x41c00000
#define OP_JR_RA 0x03e00008
#define OP_ADDIU_ZERO 0x2400
#define OP_J_IOP 0x08000000

enum {
	TRAP_EXCEPTION,
	TRAP_THREAD_EXIT,
	TRAP_INTERRUPT_END,
	TRAP_IDLE,
	TRAP_CALL_END,
	TRAP_MODULE_END,
	TRAP_MODULE_REPLY,
	TRAP_ALARM_END,
	TRAP_RETURN
	/* from IOP_TRAP_RPC_LOOP used by the SIF */
};

#define THREAD_MAX 96
#define SEMA_MAX 128
#define EVENT_MAX 128
#define BOX_MAX 32
#define POOL_MAX 32
#define HANDLER_VBLANK_MAX 8
#define BLOCK_MAX 1024
#define MODULE_MAX 64
#define EXPORT_MAX 48

enum {
	THREAD_FREE,
	THREAD_DORMANT,
	THREAD_READY, /* or running */
	THREAD_SLEEP,
	THREAD_DELAY,
	THREAD_SEMA,
	THREAD_EVENT,
	THREAD_BOX,
	THREAD_POOL,
	THREAD_VBLANK_START,
	THREAD_VBLANK_END,
	THREAD_BLOCK
};

enum {
	KIND_NORMAL,
	KIND_CALL,
	KIND_MODULE,
	KIND_ALARM
};

struct iop_thread {
	UINT32 status;
	UINT32 kind;
	UINT32 priority;
	UINT32 priority_init;
	UINT32 entry;
	UINT32 stack;
	UINT32 stack_size;
	UINT32 option;
	UINT32 attribute;
	UINT32 wakeup;
	UINT32 wait_id;
	UINT32 wait_mask;
	UINT32 wait_mode;
	UINT32 wait_result; /* pointer */
	UINT32 order; /* position in the threads with the same priority */
	UINT32 data[4]; /* used by the not normal threads */
	UINT32 wake_low; /* cycle of the end of the delay */
	UINT32 wake_high;
	struct psxcpu_state state;
};

struct iop_sema {
	UINT32 used;
	UINT32 count;
	UINT32 max;
	UINT32 init;
	UINT32 attribute;
	UINT32 option;
};

struct iop_event {
	UINT32 used;
	UINT32 value;
	UINT32 init;
	UINT32 attribute;
	UINT32 option;
};

struct iop_box {
	UINT32 used;
	UINT32 head;
	UINT32 count;
	UINT32 attribute;
	UINT32 option;
};

/* pool of blocks, of fixed or of variable size */
struct iop_pool {
	UINT32 used; /* 1 fixed, 2 variable */
	UINT32 attribute;
	UINT32 option;
	UINT32 base;
	UINT32 size; /* of all, or of a block */
	UINT32 count; /* number of blocks */
};

struct iop_handler {
	UINT32 address;
	UINT32 param;
	UINT32 extra; /* line or priority */
};

/* allocated memory, ordered by address */
struct iop_block {
	UINT32 address;
	UINT32 size;
};

struct iop_module {
	UINT32 used;
	UINT32 native; /* replaced by the libraries in C */
	UINT32 started;
	UINT32 removable;
	UINT32 version;
	UINT32 base;
	UINT32 size;
	UINT32 text;
	UINT32 data;
	UINT32 bss;
	UINT32 entry;
	UINT32 gp;
	UINT32 allocated;
	UINT32 name[8];
};

struct iop_export {
	UINT32 name[2];
	UINT32 table; /* address of the first function */
};

static struct {
	UINT32 version;
	UINT32 current; /* thread, 0 if idle */
	UINT32 order;
	UINT32 reschedule;
	UINT32 in_interrupt;
	UINT32 vblank_call; /* next vertical blank handler to call */
	UINT32 vblank_line;
	UINT32 timers; /* allocated hardware timers */
	UINT32 strtok;
	UINT32 blocks; /* number of allocated blocks */
	struct psxcpu_state interrupted;
	struct iop_thread thread[THREAD_MAX];
	struct iop_sema sema[SEMA_MAX];
	struct iop_event event[EVENT_MAX];
	struct iop_box box[BOX_MAX];
	struct iop_pool pool[POOL_MAX];
	struct iop_handler interrupt[PS2_IOP_INT_MAX];
	struct iop_handler vblank[2][HANDLER_VBLANK_MAX];
	struct iop_block block[BLOCK_MAX];
	struct iop_module module[MODULE_MAX];
	struct iop_export export[EXPORT_MAX];
} k;

static mame_timer* delay_event;

/* the kernel is running, and it checks the threads at the end */
int ps2_iop_in_kernel;

UINT32 ps2_iop_trap(int trap)
{
	return TRAP_BASE + trap * 8;
}

UINT32 ps2_iop_version(void)
{
	return k.version;
}

/*
 * Memory
 */

UINT32 ps2_iop_memory_size(void)
{
	return ps2_iop_ram_size;
}

UINT32 ps2_iop_memory_free(int total)
{
	UINT32 begin = MEMORY_BASE;
	UINT32 max = 0;
	UINT32 sum = 0;
	UINT32 i;

	for (i = 0; i <= k.blocks; ++i) {
		UINT32 end = i < k.blocks ? k.block[i].address : ps2_iop_ram_size;
		max = MAX(max, end - begin);
		sum += end - begin;
		if (i < k.blocks)
			begin = end + k.block[i].size;
	}

	return total ? sum : max;
}

UINT32 ps2_iop_alloc_flags(UINT32 size, UINT32 flags, UINT32 address)
{
	UINT32 begin = MEMORY_BASE;
	UINT32 i;

	if (size > ps2_iop_ram_size || k.blocks == BLOCK_MAX)
		return 0;
	size = (MAX(size, 1) + MEMORY_UNIT - 1) & ~(MEMORY_UNIT - 1);

	for (i = 0; i <= k.blocks; ++i) {
		UINT32 end = i < k.blocks ? k.block[i].address : ps2_iop_ram_size;
		UINT32 start = begin;

		if (flags == 2 && start < address)
			start = address & ~(MEMORY_UNIT - 1);

		if (start < end && end - start >= size) {
			if (flags == 2 && start > address)
				return 0;
			memmove(k.block + i + 1, k.block + i, (k.blocks - i) * sizeof(k.block[0]));
			k.block[i].address = start;
			k.block[i].size = size;
			++k.blocks;
			return start;
		}

		if (i < k.blocks)
			begin = end + k.block[i].size;
	}

	logerror("ps2iop: Out of memory allocating %x\n", size);
	return 0;
}

UINT32 ps2_iop_alloc(UINT32 size)
{
	return ps2_iop_alloc_flags(size, 0, 0);
}

int ps2_iop_free(UINT32 address)
{
	UINT32 i;

	for (i = 0; i < k.blocks; ++i) {
		if (k.block[i].address == address) {
			--k.blocks;
			memmove(k.block + i, k.block + i + 1, (k.blocks - i) * sizeof(k.block[0]));
			return 0;
		}
	}

	return IOP_ERROR;
}

/*
 * Threads
 */

static struct iop_thread* thread_get(UINT32 id)
{
	if (id >= THREAD_MAX || k.thread[id].status == THREAD_FREE)
		return 0;
	return &k.thread[id];
}

UINT32 ps2_iop_thread(void)
{
	return k.current;
}

static UINT64 thread_wake(const struct iop_thread* t)
{
	return ((UINT64)t->wake_high << 32) | t->wake_low;
}

static void thread_ready(struct iop_thread* t)
{
	t->status = THREAD_READY;
	t->order = ++k.order;
	k.reschedule = 1;
}

/**
 * Set the return value of a thread that isn't running.
 */
static void thread_result(struct iop_thread* t, UINT32 result)
{
	if (t == &k.thread[k.current] && !k.in_interrupt)
		IOP_V0 = result;
	else if (t == &k.thread[k.current])
		k.interrupted.r[2] = result;
	else
		t->state.r[2] = result;
}

static void thread_wait(UINT32 status, UINT32 id)
{
	struct iop_thread* t = &k.thread[k.current];

	if (!k.current || k.in_interrupt) {
		logerror("ps2iop: Wait in an interrupt\n");
		return;
	}

	t->status = status;
	t->wait_id = id;
	k.reschedule = 1;
}

/**
 * Enter in the kernel to select another thread, if not already inside.
 */
static void kernel_enter(void)
{
	if (!ps2_iop_in_kernel)
		ps2_iop_intc_assert(PS2_IOP_INT_KERNEL);
}

static void delay_schedule(void)
{
	UINT64 now = ps2_iop_cycles();
	UINT64 next = ~(UINT64)0;
	int i;

	for (i = 1; i < THREAD_MAX; ++i) {
		if (k.thread[i].status == THREAD_DELAY)
			next = MIN(next, thread_wake(&k.thread[i]));
	}

	if (next == ~(UINT64)0)
		timer_adjust(delay_event, TIME_NEVER, 0, 0);
	else
		timer_adjust(delay_event, PS2_IOP_TIME(next > now ? next - now + 1 : 1), 0, 0);
}

static void delay_callback(int param)
{
	UINT64 now = ps2_iop_cycles();
	int i;

	for (i = 1; i < THREAD_MAX; ++i) {
		if (k.thread[i].status == THREAD_DELAY && thread_wake(&k.thread[i]) <= now)
			thread_ready(&k.thread[i]);
	}

	delay_schedule();
	kernel_enter();
}

static void thread_delay(struct iop_thread* t, UINT32 cycles)
{
	UINT64 wake = ps2_iop_cycles() + cycles;

	t->status = THREAD_DELAY;
	t->wake_low = wake;
	t->wake_high = wake >> 32;
	k.reschedule = 1;
	delay_schedule();
}

void ps2_iop_delay(UINT32 cycles)
{
	if (k.current && !k.in_interrupt)
		thread_delay(&k.thread[k.current], cycles);
}

static UINT32 usec_to_cycles(UINT32 usec)
{
	return (UINT64)usec * PS2_IOP_CLOCK / 1000000;
}

static void thread_switch(UINT32 id)
{
	k.current = id;
	if (id) {
		psxcpu_load_state(&k.thread[id].state);
	} else {
		psxcpu_set_pc(ps2_iop_trap(TRAP_IDLE));
		psxcpu_set_sr(SR_DEFAULT);
	}
}

static UINT32 thread_select(void)
{
	UINT32 best = 0;
	int i;

	for (i = 1; i < THREAD_MAX; ++i) {
		const struct iop_thread* t = &k.thread[i];
		if (t->status != THREAD_READY)
			continue;
		if (!best || t->priority < k.thread[best].priority
			|| (t->priority == k.thread[best].priority && t->order < k.thread[best].order))
			best = i;
	}

	return best;
}

/**
 * Select the thread to run, at the end of a SYSCALL.
 */
static void reschedule(void)
{
	struct iop_thread* t = &k.thread[k.current];
	int running = k.current && t->status == THREAD_READY;
	UINT32 next;

	if (!k.reschedule || k.in_interrupt)
		return;
	/* an interrupt already started, its end selects the thread */
	if (psxcpu_get_pc() == EXCEPTION_VECTOR)
		return;
	/* with the interrupts disabled only a thread that has to wait is stopped */
	if (running && !(psxcpu_get_sr() & SR_IEC))
		return;

	k.reschedule = 0;
	next = thread_select();
	if (next == k.current && next)
		return;
	if (k.current && t->status != THREAD_FREE)
		psxcpu_save_state(&t->state);
	thread_switch(next);
}

static int thread_create(UINT32 entry, UINT32 priority, UINT32 stack_size, UINT32 option, UINT32 attribute)
{
	struct iop_thread* t;
	int id;

	if (entry & 3)
		return IOP_ERROR_ILLEGAL_ENTRY;
	if (priority < 1 || priority > 126)
		return IOP_ERROR_ILLEGAL_PRIORITY;

	for (id = 1; id < THREAD_MAX; ++id) {
		if (k.thread[id].status == THREAD_FREE)
			break;
	}
	if (id == THREAD_MAX)
		return IOP_ERROR_NO_MEMORY;

	t = &k.thread[id];
	memset(t, 0, sizeof(*t));
	t->stack_size = stack_size ? (stack_size + 3) & ~3 : STACK_DEFAULT;
	t->stack = ps2_iop_alloc(t->stack_size);
	if (!t->stack)
		return IOP_ERROR_NO_MEMORY;
	memset(ps2_iop_ptr(t->stack), 0xff, t->stack_size);

	t->status = THREAD_DORMANT;
	t->entry = entry;
	t->priority_init = priority;
	t->option = option;
	t->attribute = attribute;
	t->state.r[28] = IOP_GP;

	return id;
}

static void thread_start(struct iop_thread* t)
{
	UINT32 clear = MIN(t->stack_size, STACK_CLEAR);
	UINT32 top = t->stack + t->stack_size;

	t->priority = t->priority_init;
	t->wakeup = 0;
	t->state.pc = t->entry;
	t->state.sr = SR_DEFAULT;
	t->state.r[29] = top - STACK_RESERVE;
	t->state.r[31] = ps2_iop_trap(TRAP_THREAD_EXIT);
	/* the BIOS clears the top of the stack, and some games need it */
	memset(ps2_iop_ptr(top - clear), 0, clear);
	thread_ready(t);
}

static void thread_stop(struct iop_thread* t)
{
	t->status = THREAD_DORMANT;
	t->wakeup = 0;
	k.reschedule = 1;
}

static int thread_delete(UINT32 id)
{
	struct iop_thread* t = thread_get(id);

	if (id == 0)
		return IOP_ERROR_ILLEGAL_THID;
	if (!t)
		return IOP_ERROR_UNKNOWN_THID;
	if (t->status != THREAD_DORMANT)
		return IOP_ERROR_NOT_DORMANT;
	ps2_iop_free(t->stack);
	t->status = THREAD_FREE;
	return 0;
}

/**
 * Get a stopped thread of the kernel, reusing the previous ones.
 */
static struct iop_thread* thread_service(UINT32 kind, UINT32 priority)
{
	int id;

	for (id = 1; id < THREAD_MAX; ++id) {
		if (k.thread[id].status == THREAD_DORMANT && k.thread[id].kind == kind)
			break;
	}
	if (id == THREAD_MAX) {
		id = thread_create(ps2_iop_trap(TRAP_THREAD_EXIT), priority, 0, 0, 0);
		if (id < 0) {
			logerror("ps2iop: Too many threads\n");
			return 0;
		}
	}

	k.thread[id].kind = kind;
	k.thread[id].priority_init = priority;
	return &k.thread[id];
}

void ps2_iop_call_delay(UINT32 address, UINT32 a0, UINT32 a1, UINT32 a2, UINT32 a3, UINT32 delay, int done)
{
	struct iop_thread* t = thread_service(KIND_CALL, 1);

	if (!t)
		return;

	thread_start(t);
	t->state.pc = address;
	t->state.r[4] = a0;
	t->state.r[5] = a1;
	t->state.r[6] = a2;
	t->state.r[7] = a3;
	t->state.r[31] = ps2_iop_trap(TRAP_CALL_END);
	t->data[0] = done;
	if (delay)
		thread_delay(t, delay);
	kernel_enter();
}

void ps2_iop_call(UINT32 address, UINT32 a0, UINT32 a1, UINT32 a2, UINT32 a3)
{
	ps2_iop_call_delay(address, a0, a1, a2, a3, 0, IOP_DONE_NONE);
}

void ps2_iop_jump(UINT32 address)
{
	psxcpu_set_pc(address);
}

void ps2_iop_sleep(void)
{
	struct iop_thread* t = &k.thread[k.current];

	if (t->wakeup)
		--t->wakeup;
	else
		thread_wait(THREAD_SLEEP, 0);
}

void ps2_iop_wakeup(UINT32 id)
{
	struct iop_thread* t = thread_get(id);

	if (!t)
		return;
	if (t->status == THREAD_SLEEP) {
		thread_ready(t);
		kernel_enter();
	} else {
		++t->wakeup;
	}
}

void ps2_iop_block(UINT32 object)
{
	thread_wait(THREAD_BLOCK, object);
}

void ps2_iop_block_end(UINT32 object, UINT32 result)
{
	int i;

	for (i = 1; i < THREAD_MAX; ++i) {
		struct iop_thread* t = &k.thread[i];
		if (t->status == THREAD_BLOCK && t->wait_id == object) {
			thread_result(t, result);
			thread_ready(t);
			kernel_enter();
		}
	}
}

/*
 * Interrupts
 */

/**
 * Run the next handler, or return to the interrupted program.
 */
static void interrupt_dispatch(void)
{
	for (;;) {
		const struct iop_handler* h = 0;
		UINT64 pending;
		int line;

		/* list of the handlers of the vertical blank */
		while (!h && k.vblank_call < HANDLER_VBLANK_MAX) {
			h = &k.vblank[k.vblank_line][k.vblank_call++];
			if (!h->address)
				h = 0;
		}

		if (!h) {
			pending = ps2_iop_intc_pending();
			if (!pending)
				break;
			for (line = 0; !(pending & 1); pending >>= 1)
				++line;
			ps2_iop_intc_ack(line);

			if (line == PS2_IOP_INT_VBLANK || line == PS2_IOP_INT_VBLANK_END) {
				UINT32 status = line == PS2_IOP_INT_VBLANK ? THREAD_VBLANK_START : THREAD_VBLANK_END;
				int i;
				for (i = 1; i < THREAD_MAX; ++i) {
					if (k.thread[i].status == status)
						thread_ready(&k.thread[i]);
				}
				k.vblank_line = line == PS2_IOP_INT_VBLANK_END;
				k.vblank_call = 0;
			}

			h = &k.interrupt[line];
			if (!h->address)
				continue;
		}

		ps2_iop_r[4] = h->param;
		ps2_iop_r[29] = INTERRUPT_STACK_TOP - STACK_RESERVE;
		ps2_iop_r[31] = ps2_iop_trap(TRAP_INTERRUPT_END);
		psxcpu_set_pc(h->address);
		return;
	}

	k.in_interrupt = 0;
	if (k.current && k.thread[k.current].status == THREAD_READY) {
		if (k.reschedule && (k.interrupted.sr & SR_IEC)) {
			UINT32 next = thread_select();
			k.reschedule = 0;
			if (next != k.current) {
				k.thread[k.current].state = k.interrupted;
				thread_switch(next);
				return;
			}
		}
		psxcpu_load_state(&k.interrupted);
	} else {
		if (k.current && k.thread[k.current].status != THREAD_FREE)
			k.thread[k.current].state = k.interrupted;
		k.reschedule = 0;
		thread_switch(thread_select());
	}
}

static void exception_enter(void)
{
	UINT32 cause;

	psxcpu_save_state(&k.interrupted);
	k.interrupted.pc = k.interrupted.epc;
	/* the exception pushed the interrupt state */
	k.interrupted.sr = (k.interrupted.sr & ~0x0f) | ((k.interrupted.sr >> 2) & 0x0f);

	cause = (k.interrupted.cause >> 2) & 31;
	if (cause != 0) {
		logerror("ps2iop: Exception %d at %08x ra %08x thread %d\n", cause, k.interrupted.epc, ps2_iop_r[31], k.current);
		if (k.current)
			k.thread[k.current].status = THREAD_DORMANT;
	}

	k.in_interrupt = 1;
	k.vblank_call = HANDLER_VBLANK_MAX;
	interrupt_dispatch();
}

/*
 * Libraries
 */

static UINT32 vararg(int n)
{
	return n < 4 ? ps2_iop_r[4 + n] : IOP32(IOP_SP + n * 4);
}

/**
 * Format a string with the arguments in the registers, or in a list.
 */
static int format(char* target, UINT32 size, const char* s, int first, UINT32 list)
{
	UINT32 length = 0;
	int arg = 0;

	while (*s && length + 1 < size) {
		char spec[32];
		char item[512];
		UINT32 n = 0;
		UINT32 run;

		if (*s != '%') {
			target[length++] = *s++;
			continue;
		}

		do {
			if (*s != 'l' && *s != 'h' && n < sizeof(spec) - 2)
				spec[n++] = *s;
			++s;
		} while (*s && !isalpha((unsigned char)*s) && *s != '%');
		while (*s == 'l' || *s == 'h')
			++s;

		item[0] = 0;
		if (*s == '%') {
			strcpy(item, "%");
		} else if (*s) {
			UINT32 value;
			if (memchr(spec, '*', n)) {
				/* the width is an argument */
				char* star;
				spec[n] = 0;
				star = strchr(spec, '*');
				value = list ? IOP32(list + arg * 4) : vararg(first + arg);
				++arg;
				n = star - spec;
				n += sprintf(star, "%d", MIN(value, 99));
			}
			value = list ? IOP32(list + arg * 4) : vararg(first + arg);
			++arg;
			spec[n] = *s == 'p' ? 'x' : *s;
			spec[n + 1] = 0;
			if (*s == 's')
				snprintf(item, sizeof(item), spec, value ? IOPSTR(value) : "(null)");
			else if (strchr("cdiuxXop", *s))
				snprintf(item, sizeof(item), spec, value);
		}
		if (*s)
			++s;

		run = MIN(strlen(item), size - 1 - length);
		memcpy(target + length, item, run);
		length += run;
	}
	target[length] = 0;

	return length;
}

static void library_printf(int first)
{
	char buffer[1024];

	format(buffer, sizeof(buffer), IOPSTR(vararg(first)), first + 1, 0);
	logerror("iop: %s", buffer);
}

static void lib_sysmem(UINT32 function)
{
	switch (function) {
	case 4 : IOP_V0 = ps2_iop_alloc_flags(IOP_A1, IOP_A0, IOP_A2); break;
	case 5 : IOP_V0 = ps2_iop_free(IOP_A0); break;
	case 6 : IOP_V0 = ps2_iop_memory_size(); break;
	case 7 : IOP_V0 = ps2_iop_memory_free(0); break;
	case 8 : IOP_V0 = ps2_iop_memory_free(1); break;
	case 14 : library_printf(0); break;
	}
}

static void lib_heaplib(UINT32 function)
{
	switch (function) {
	case 4 : IOP_V0 = 1; break;
	case 5 : IOP_V0 = 0; break;
	case 6 : IOP_V0 = ps2_iop_alloc(IOP_A1); break;
	case 7 : IOP_V0 = ps2_iop_free(IOP_A1); break;
	}
}

static void lib_stdio(UINT32 function)
{
	switch (function) {
	case 4 : library_printf(0); IOP_V0 = 0; break;
	case 7 : logerror("iop: %s\n", IOPSTR(IOP_A0)); IOP_V0 = 0; break;
	}
}

static UINT32 ctype_table(UINT32 c)
{
	UINT32 r = 0;

	c &= 0x7f;
	if (isupper(c))
		r |= 0x01;
	if (islower(c))
		r |= 0x02;
	if (isdigit(c))
		r |= 0x04;
	if (isspace(c))
		r |= 0x08;
	if (ispunct(c))
		r |= 0x10;
	if (iscntrl(c) && !isspace(c))
		r |= 0x20;
	if (isxdigit(c) && !isdigit(c))
		r |= 0x40;
	return r;
}

/**
 * Convert a pointer inside a string to the address of the IOP.
 */
static UINT32 string_address(UINT32 base, const char* found)
{
	return found ? base + (found - IOPSTR(base)) : 0;
}

static void lib_sysclib(UINT32 function)
{
	void* a0 = ps2_iop_ptr(IOP_A0);
	void* a1 = ps2_iop_ptr(IOP_A1);
	UINT32* env;
	char* s;
	char* end;
	int i;

	switch (function) {
	case 4 : /* setjmp */
		env = a0;
		env[0] = IOP_RA;
		env[1] = IOP_SP;
		env[2] = IOP_FP;
		for (i = 0; i < 8; ++i)
			env[3 + i] = ps2_iop_r[16 + i];
		env[11] = IOP_GP;
		IOP_V0 = 0;
		break;
	case 5 : /* longjmp */
		env = a0;
		IOP_V0 = IOP_A1;
		IOP_RA = env[0];
		IOP_SP = env[1];
		IOP_FP = env[2];
		for (i = 0; i < 8; ++i)
			ps2_iop_r[16 + i] = env[3 + i];
		IOP_GP = env[11];
		ps2_iop_jump(IOP_RA);
		break;
	case 6 : IOP_V0 = toupper(IOP_A0 & 0xff); break;
	case 7 : IOP_V0 = tolower(IOP_A0 & 0xff); break;
	case 8 : IOP_V0 = ctype_table(IOP_A0); break;
	case 11 : /* memcmp */
	case 15 : /* bcmp */
		IOP_V0 = memcmp(a0, a1, IOP_A2);
		break;
	case 12 : /* memcpy */
	case 13 : /* memmove */
	case 40 : /* wmemcopy */
		memmove(a0, a1, IOP_A2);
		IOP_V0 = IOP_A0;
		break;
	case 14 : /* memset */
		memset(a0, IOP_A1, IOP_A2);
		IOP_V0 = IOP_A0;
		break;
	case 16 : /* bcopy */
		memmove(a1, a0, IOP_A2);
		break;
	case 17 : /* bzero */
		memset(a0, 0, IOP_A1);
		break;
	case 19 : /* sprintf */
		IOP_V0 = format(a0, 1024, a1, 2, 0);
		break;
	case 20 : /* strcat */
		s = (char*)a0 + strlen(a0);
		memmove(s, a1, strlen(a1) + 1);
		IOP_V0 = IOP_A0;
		break;
	case 21 : /* strchr */
	case 25 : /* index */
		IOP_V0 = string_address(IOP_A0, strchr(a0, (char)IOP_A1));
		break;
	case 22 : IOP_V0 = strcmp(a0, a1); break;
	case 23 : /* strcpy, also with overlapping strings */
		memmove(a0, a1, strlen(a1) + 1);
		IOP_V0 = IOP_A0;
		break;
	case 24 : IOP_V0 = strcspn(a0, a1); break;
	case 26 : /* rindex */
	case 32 : /* strrchr */
		IOP_V0 = string_address(IOP_A0, strrchr(a0, (char)IOP_A1));
		break;
	case 27 : IOP_V0 = strlen(a0); break;
	case 28 : /* strncat */
		s = (char*)a0 + strlen(a0);
		for (i = 0; i < IOP_A2 && ((char*)a1)[i]; ++i)
			s[i] = ((char*)a1)[i];
		s[i] = 0;
		IOP_V0 = IOP_A0;
		break;
	case 29 : IOP_V0 = strncmp(a0, a1, IOP_A2); break;
	case 30 : /* strncpy */
		s = a1;
		end = a0;
		for (i = 0; i < IOP_A2; ++i) {
			end[i] = *s;
			if (*s)
				++s;
		}
		IOP_V0 = IOP_A0;
		break;
	case 31 : /* strpbrk */
		IOP_V0 = string_address(IOP_A0, strpbrk(a0, a1));
		break;
	case 33 : IOP_V0 = strspn(a0, a1); break;
	case 34 : /* strstr */
		IOP_V0 = string_address(IOP_A0, strstr(a0, a1));
		break;
	case 35 : /* strtok */
		if (IOP_A0)
			k.strtok = IOP_A0;
		IOP_V0 = 0;
		if (!k.strtok)
			break;
		s = IOPSTR(k.strtok);
		k.strtok += strspn(s, a1);
		s = IOPSTR(k.strtok);
		i = strcspn(s, a1);
		if (i == 0) {
			k.strtok = 0;
			break;
		}
		IOP_V0 = k.strtok;
		if (s[i]) {
			s[i] = 0;
			k.strtok += i + 1;
		} else {
			k.strtok = 0;
		}
		break;
	case 36 : /* strtol */
	case 38 : /* strtoul */
		IOP_V0 = strtoul(a0, &end, IOP_A2);
		if (IOP_A1)
			IOP32(IOP_A1) = string_address(IOP_A0, end);
		break;
	case 41 : /* wmemset */
		env = a0;
		for (i = 0; i < IOP_A2 / 4; ++i)
			env[i] = IOP_A1;
		IOP_V0 = IOP_A0;
		break;
	case 42 : /* vsprintf */
		IOP_V0 = format(a0, 1024, a1, 0, IOP_A2);
		break;
	default :
		logerror("ps2iop: sysclib %d not supported\n", function);
		break;
	}
}

/**
 * Put data in the stack of a thread to start.
 */
static UINT32 stack_push(struct iop_thread* t, const void* data, UINT32 size)
{
	t->state.r[29] -= (size + 3) & ~3;
	memcpy(ps2_iop_ptr(t->state.r[29]), data, size);
	return t->state.r[29];
}

static void thread_release_wait(void)
{
	struct iop_thread* t = thread_get(IOP_A0);

	if (!t) {
		IOP_V0 = IOP_ERROR_UNKNOWN_THID;
	} else if (IOP_A0 == 0 || IOP_A0 == k.current) {
		IOP_V0 = IOP_ERROR_ILLEGAL_THID;
	} else if (t->status == THREAD_READY || t->status == THREAD_DORMANT) {
		IOP_V0 = IOP_ERROR_NOT_WAIT;
	} else {
		thread_result(t, IOP_ERROR_RELEASE_WAIT);
		thread_ready(t);
		IOP_V0 = 0;
	}
}

static void thread_refer(void)
{
	UINT32 id = IOP_A0 ? IOP_A0 : k.current;
	const struct iop_thread* t = thread_get(id);
	UINT32* info = ps2_iop_ptr(IOP_A1);

	if (!t) {
		IOP_V0 = IOP_ERROR_UNKNOWN_THID;
		return;
	}

	memset(info, 0, 13 * 4);
	info[0] = t->attribute;
	info[1] = t->option;
	info[2] = t->status == THREAD_DORMANT ? 0x10 : t->status != THREAD_READY ? 0x04 : id == k.current ? 0x01 : 0x02;
	info[3] = t->entry;
	info[4] = t->stack;
	info[5] = t->stack_size;
	info[6] = t->state.r[28];
	info[7] = t->priority_init;
	info[8] = t->priority;
	switch (t->status) {
	case THREAD_SLEEP : info[9] = 1; break;
	case THREAD_DELAY : info[9] = 2; break;
	case THREAD_SEMA : info[9] = 3; break;
	case THREAD_EVENT : info[9] = 4; break;
	case THREAD_BOX : info[9] = 5; break;
	case THREAD_POOL : info[9] = 7; break;
	}
	info[10] = t->wait_id;
	info[11] = t->wakeup;
	IOP_V0 = 0;
}

static void alarm_set(void)
{
	struct iop_thread* t = thread_service(KIND_ALARM, 1);

	if (!t) {
		IOP_V0 = IOP_ERROR_NO_MEMORY;
		return;
	}

	thread_start(t);
	t->data[0] = IOP_A1;
	t->data[1] = IOP_A2;
	t->state.pc = IOP_A1;
	t->state.r[4] = IOP_A2;
	t->state.r[31] = ps2_iop_trap(TRAP_ALARM_END);
	thread_delay(t, IOP32(IOP_A0));
	IOP_V0 = 0;
}

static void alarm_cancel(void)
{
	int i;

	for (i = 1; i < THREAD_MAX; ++i) {
		struct iop_thread* t = &k.thread[i];
		if (t->kind == KIND_ALARM && t->status > THREAD_DORMANT && t->data[0] == IOP_A0 && t->data[1] == IOP_A1) {
			thread_stop(t);
			IOP_V0 = 0;
			return;
		}
	}

	IOP_V0 = IOP_ERROR_NOTFOUND_HANDLER;
}

static void lib_thbase(UINT32 function)
{
	struct iop_thread* t;
	UINT32* p;
	UINT64 value;
	int i;

	switch (function) {
	case 4 : /* CreateThread */
		p = ps2_iop_ptr(IOP_A0);
		IOP_V0 = thread_create(p[2], p[4], p[3], p[1], p[0]);
		break;
	case 5 : /* DeleteThread */
		IOP_V0 = thread_delete(IOP_A0);
		break;
	case 6 : /* StartThread */
	case 7 : /* StartThreadArgs */
		t = thread_get(IOP_A0);
		if (!t) {
			IOP_V0 = IOP_ERROR_UNKNOWN_THID;
		} else if (t->status != THREAD_DORMANT) {
			IOP_V0 = IOP_ERROR_NOT_DORMANT;
		} else {
			thread_start(t);
			t->state.r[4] = IOP_A1;
			if (function == 7) {
				t->state.r[29] += STACK_RESERVE;
				t->state.r[5] = stack_push(t, ps2_iop_ptr(IOP_A2), IOP_A1);
				t->state.r[29] = (t->state.r[29] & ~7) - STACK_RESERVE;
			}
			IOP_V0 = 0;
		}
		break;
	case 8 : /* ExitThread */
		thread_stop(&k.thread[k.current]);
		break;
	case 9 : /* ExitDeleteThread */
		thread_stop(&k.thread[k.current]);
		thread_delete(k.current);
		break;
	case 10 : /* TerminateThread */
	case 11 : /* iTerminateThread */
	case 12 : /* TerminateDeleteThread */
		t = thread_get(IOP_A0);
		if (IOP_A0 == 0 || IOP_A0 == k.current) {
			IOP_V0 = IOP_ERROR_ILLEGAL_THID;
		} else if (!t) {
			IOP_V0 = IOP_ERROR_UNKNOWN_THID;
		} else {
			thread_stop(t);
			if (function == 12)
				thread_delete(IOP_A0);
			IOP_V0 = 0;
		}
		break;
	case 14 : /* ChangeThreadPriority */
	case 15 : /* iChangeThreadPriority */
		t = thread_get(IOP_A0 ? IOP_A0 : k.current);
		if (IOP_A1 < 1 || IOP_A1 > 126) {
			IOP_V0 = IOP_ERROR_ILLEGAL_PRIORITY;
		} else if (!t) {
			IOP_V0 = IOP_ERROR_UNKNOWN_THID;
		} else {
			t->priority = IOP_A1;
			t->order = ++k.order;
			k.reschedule = 1;
			IOP_V0 = 0;
		}
		break;
	case 16 : /* RotateThreadReadyQueue */
	case 17 : /* iRotateThreadReadyQueue */
		value = IOP_A0 ? IOP_A0 : k.thread[k.current].priority;
		p = 0;
		for (i = 1; i < THREAD_MAX; ++i) {
			t = &k.thread[i];
			if (t->status == THREAD_READY && t->priority == value && (!p || t->order < *p))
				p = &t->order;
		}
		if (p)
			*p = ++k.order;
		k.reschedule = 1;
		IOP_V0 = 0;
		break;
	case 18 : /* ReleaseWaitThread */
	case 19 : /* iReleaseWaitThread */
		thread_release_wait();
		break;
	case 20 : IOP_V0 = k.current; break; /* GetThreadId */
	case 21 : IOP_V0 = 0; break; /* CheckThreadStack */
	case 22 : /* ReferThreadStatus */
	case 23 : /* iReferThreadStatus */
		thread_refer();
		break;
	case 24 : /* SleepThread */
		IOP_V0 = 0;
		ps2_iop_sleep();
		break;
	case 25 : /* WakeupThread */
	case 26 : /* iWakeupThread */
		if (!thread_get(IOP_A0) || IOP_A0 == 0) {
			IOP_V0 = IOP_ERROR_UNKNOWN_THID;
		} else {
			ps2_iop_wakeup(IOP_A0);
			IOP_V0 = 0;
		}
		break;
	case 27 : /* CancelWakeupThread */
	case 28 : /* iCancelWakeupThread */
		t = thread_get(IOP_A0 ? IOP_A0 : k.current);
		if (!t) {
			IOP_V0 = IOP_ERROR_UNKNOWN_THID;
		} else {
			IOP_V0 = t->wakeup;
			t->wakeup = 0;
		}
		break;
	case 33 : /* DelayThread */
		IOP_V0 = 0;
		ps2_iop_delay(usec_to_cycles(IOP_A0));
		break;
	case 34 : /* GetSystemTime */
		value = ps2_iop_cycles();
		p = ps2_iop_ptr(IOP_A0);
		p[0] = value;
		p[1] = value >> 32;
		IOP_V0 = 0;
		break;
	case 35 : /* SetAlarm */
	case 36 : /* iSetAlarm */
		alarm_set();
		break;
	case 37 : /* CancelAlarm */
	case 38 : /* iCancelAlarm */
		alarm_cancel();
		break;
	case 39 : /* USec2SysClock */
		value = (UINT64)IOP_A0 * PS2_IOP_CLOCK / 1000000;
		p = ps2_iop_ptr(IOP_A1);
		p[0] = value;
		p[1] = value >> 32;
		break;
	case 40 : /* SysClock2USec */
		p = ps2_iop_ptr(IOP_A0);
		value = (((UINT64)p[1] << 32) | p[0]) * 125 / (PS2_IOP_CLOCK / 8000);
		IOP32(IOP_A1) = value / 1000000;
		IOP32(IOP_A2) = value % 1000000;
		break;
	case 42 : IOP_V0 = k.thread[k.current].priority; break;
	case 43 : IOP_V0 = ps2_iop_cycles(); break;
	default :
		logerror("ps2iop: thbase %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

/**
 * Get the first thread waiting for an object.
 */
static struct iop_thread* wait_first(UINT32 status, UINT32 id)
{
	struct iop_thread* best = 0;
	int i;

	for (i = 1; i < THREAD_MAX; ++i) {
		struct iop_thread* t = &k.thread[i];
		if (t->status == status && t->wait_id == id && (!best || t->order < best->order))
			best = t;
	}

	return best;
}

static void wait_cancel(UINT32 status, UINT32 id)
{
	struct iop_thread* t;

	while ((t = wait_first(status, id)) != 0) {
		thread_result(t, IOP_ERROR_WAIT_DELETE);
		thread_ready(t);
	}
}

static void lib_thsemap(UINT32 function)
{
	UINT32 id = IOP_A0;
	struct iop_sema* s = id < SEMA_MAX && k.sema[id].used ? &k.sema[id] : 0;
	struct iop_thread* t;
	UINT32* p;

	if (function == 4) { /* CreateSema */
		p = ps2_iop_ptr(IOP_A0);
		for (id = 1; id < SEMA_MAX && k.sema[id].used; ++id);
		if (id == SEMA_MAX) {
			IOP_V0 = IOP_ERROR_NO_MEMORY;
			return;
		}
		s = &k.sema[id];
		s->used = 1;
		s->attribute = p[0];
		s->option = p[1];
		s->init = p[2];
		s->count = p[2];
		s->max = p[3];
		IOP_V0 = id;
		return;
	}

	if (!s) {
		IOP_V0 = IOP_ERROR_UNKNOWN_SEMAID;
		return;
	}

	switch (function) {
	case 5 : /* DeleteSema */
		s->used = 0;
		wait_cancel(THREAD_SEMA, id);
		IOP_V0 = 0;
		break;
	case 6 : /* SignalSema */
	case 7 : /* iSignalSema */
		IOP_V0 = 0;
		t = wait_first(THREAD_SEMA, id);
		if (t)
			thread_ready(t);
		else if (s->count >= s->max)
			IOP_V0 = IOP_ERROR_SEMA_OVF;
		else
			++s->count;
		break;
	case 8 : /* WaitSema */
		IOP_V0 = 0;
		if (s->count) {
			--s->count;
		} else {
			k.thread[k.current].order = ++k.order;
			thread_wait(THREAD_SEMA, id);
		}
		break;
	case 9 : /* PollSema */
		if (s->count) {
			--s->count;
			IOP_V0 = 0;
		} else {
			IOP_V0 = IOP_ERROR_SEMA_ZERO;
		}
		break;
	case 11 : /* ReferSemaStatus */
	case 12 : /* iReferSemaStatus */
		p = ps2_iop_ptr(IOP_A1);
		p[0] = s->attribute;
		p[1] = s->option;
		p[2] = s->init;
		p[3] = s->max;
		p[4] = s->count;
		p[5] = wait_first(THREAD_SEMA, id) != 0;
		IOP_V0 = 0;
		break;
	}
}

#define EVENT_MODE_OR 0x01
#define EVENT_MODE_CLEAR 0x10

static int event_check(struct iop_event* e, UINT32 mask, UINT32 mode, UINT32 result)
{
	UINT32 value = e->value & mask;

	if ((mode & EVENT_MODE_OR) ? value == 0 : value != mask)
		return 0;
	if (result)
		IOP32(result) = e->value;
	if (mode & EVENT_MODE_CLEAR)
		e->value = 0;
	return 1;
}

static void lib_thevent(UINT32 function)
{
	UINT32 id = IOP_A0;
	struct iop_event* e = id < EVENT_MAX && k.event[id].used ? &k.event[id] : 0;
	struct iop_thread* t;
	UINT32* p;
	int i;

	if (function == 4) { /* CreateEventFlag */
		p = ps2_iop_ptr(IOP_A0);
		for (id = 1; id < EVENT_MAX && k.event[id].used; ++id);
		if (id == EVENT_MAX) {
			IOP_V0 = IOP_ERROR_NO_MEMORY;
			return;
		}
		e = &k.event[id];
		e->used = 1;
		e->attribute = p[0];
		e->option = p[1];
		e->init = p[2];
		e->value = p[2];
		IOP_V0 = id;
		return;
	}

	if (!e) {
		IOP_V0 = IOP_ERROR_UNKNOWN_EVFID;
		return;
	}

	IOP_V0 = 0;
	switch (function) {
	case 5 : /* DeleteEventFlag */
		e->used = 0;
		wait_cancel(THREAD_EVENT, id);
		break;
	case 6 : /* SetEventFlag */
	case 7 : /* iSetEventFlag */
		e->value |= IOP_A1;
		for (i = 1; i < THREAD_MAX; ++i) {
			t = &k.thread[i];
			if (t->status == THREAD_EVENT && t->wait_id == id
				&& event_check(e, t->wait_mask, t->wait_mode, t->wait_result))
				thread_ready(t);
		}
		break;
	case 8 : /* ClearEventFlag */
	case 9 : /* iClearEventFlag */
		e->value &= IOP_A1;
		break;
	case 10 : /* WaitEventFlag */
		if (IOP_A1 == 0) {
			IOP_V0 = IOP_ERROR_EVF_ILLEGAL_PAT;
		} else if (!event_check(e, IOP_A1, IOP_A2, IOP_A3)) {
			t = &k.thread[k.current];
			t->wait_mask = IOP_A1;
			t->wait_mode = IOP_A2;
			t->wait_result = IOP_A3;
			thread_wait(THREAD_EVENT, id);
		}
		break;
	case 11 : /* PollEventFlag */
		if (IOP_A1 == 0)
			IOP_V0 = IOP_ERROR_EVF_ILLEGAL_PAT;
		else if (!event_check(e, IOP_A1, IOP_A2, IOP_A3))
			IOP_V0 = IOP_ERROR_EVF_CONDITION;
		break;
	case 13 : /* ReferEventFlagStatus */
	case 14 : /* iReferEventFlagStatus */
		p = ps2_iop_ptr(IOP_A1);
		p[0] = e->attribute;
		p[1] = e->option;
		p[2] = e->init;
		p[3] = e->value;
		p[4] = wait_first(THREAD_EVENT, id) != 0;
		break;
	}
}

/**
 * Remove the first message of a box. The messages are linked by their first word.
 */
static UINT32 box_remove(struct iop_box* b)
{
	UINT32 message = b->head;

	b->head = IOP32(message);
	--b->count;
	return message;
}

static void lib_thmsgbx(UINT32 function)
{
	UINT32 id = function == 8 || function == 9 ? IOP_A1 : IOP_A0;
	struct iop_box* b = id < BOX_MAX && k.box[id].used ? &k.box[id] : 0;
	struct iop_thread* t;
	UINT32* p;

	if (function == 4) { /* CreateMbx */
		p = ps2_iop_ptr(IOP_A0);
		for (id = 1; id < BOX_MAX && k.box[id].used; ++id);
		if (id == BOX_MAX) {
			IOP_V0 = IOP_ERROR_NO_MEMORY;
			return;
		}
		b = &k.box[id];
		memset(b, 0, sizeof(*b));
		b->used = 1;
		b->attribute = p[0];
		b->option = p[1];
		IOP_V0 = id;
		return;
	}

	if (!b) {
		IOP_V0 = IOP_ERROR_UNKNOWN_MBXID;
		return;
	}

	IOP_V0 = 0;
	switch (function) {
	case 5 : /* DeleteMbx */
		b->used = 0;
		wait_cancel(THREAD_BOX, id);
		break;
	case 6 : /* SendMbx */
	case 7 : /* iSendMbx */
		t = wait_first(THREAD_BOX, id);
		if (t) {
			IOP32(t->wait_result) = IOP_A1;
			thread_ready(t);
		} else {
			UINT32* link = &b->head;
			UINT32 i;
			for (i = 0; i < b->count; ++i) {
				if (*link == IOP_A1) {
					/* already in the list */
					IOP_V0 = IOP_ERROR;
					return;
				}
				link = &IOP32(*link);
			}
			*link = IOP_A1;
			IOP32(IOP_A1) = 0;
			++b->count;
		}
		break;
	case 8 : /* ReceiveMbx */
		if (b->count) {
			IOP32(IOP_A0) = box_remove(b);
		} else {
			t = &k.thread[k.current];
			t->wait_result = IOP_A0;
			t->order = ++k.order;
			thread_wait(THREAD_BOX, id);
		}
		break;
	case 9 : /* PollMbx */
		if (b->count)
			IOP32(IOP_A0) = box_remove(b);
		else
			IOP_V0 = IOP_ERROR_MBX_NOMSG;
		break;
	case 11 : /* ReferMbxStatus */
	case 12 : /* iReferMbxStatus */
		p = ps2_iop_ptr(IOP_A1);
		p[0] = b->attribute;
		p[1] = b->option;
		p[2] = wait_first(THREAD_BOX, id) != 0;
		p[3] = b->count;
		p[4] = b->head;
		break;
	}
}

/**
 * Allocate a pool. The used blocks of the fixed ones have a bit map after the
 * blocks. The variable ones start with the number of allocations, followed by the
 * offset and the size of each one.
 */
static int pool_create(UINT32 used, UINT32 attribute, UINT32 option, UINT32 size, UINT32 count)
{
	UINT32 total = used == 1 ? size * count + (count + 7) / 8 : size + 0x800;
	struct iop_pool* p;
	int id;

	for (id = 1; id < POOL_MAX && k.pool[id].used; ++id);
	if (id == POOL_MAX)
		return IOP_ERROR_NO_MEMORY;

	p = &k.pool[id];
	p->base = ps2_iop_alloc(total);
	if (!p->base)
		return IOP_ERROR_NO_MEMORY;
	p->used = used;
	p->attribute = attribute;
	p->option = option;
	p->size = size;
	p->count = count;
	memset(ps2_iop_ptr(p->base), 0, total);
	return id;
}

static UINT32 pool_alloc_fixed(const struct iop_pool* p)
{
	UINT8* map = ps2_iop_ptr(p->base + p->size * p->count);
	UINT32 i;

	for (i = 0; i < p->count; ++i) {
		if (!(map[i / 8] & (1 << (i & 7)))) {
			map[i / 8] |= 1 << (i & 7);
			return p->base + i * p->size;
		}
	}

	return IOP_ERROR_NO_MEMORY;
}

static void lib_thfpool(UINT32 function)
{
	UINT32 id = IOP_A0;
	struct iop_pool* pool = id < POOL_MAX && k.pool[id].used == 1 ? &k.pool[id] : 0;
	struct iop_thread* t;
	UINT32* p;
	UINT32 i;

	if (function == 4) { /* CreateFpl */
		p = ps2_iop_ptr(IOP_A0);
		IOP_V0 = pool_create(1, p[0], p[1], p[2], p[3]);
		return;
	}

	if (!pool) {
		IOP_V0 = IOP_ERROR_UNKNOWN_FPLID;
		return;
	}

	switch (function) {
	case 5 : /* DeleteFpl */
		ps2_iop_free(pool->base);
		pool->used = 0;
		wait_cancel(THREAD_POOL, id);
		IOP_V0 = 0;
		break;
	case 6 : /* AllocateFpl */
	case 7 : /* pAllocateFpl */
	case 8 : /* ipAllocateFpl */
		IOP_V0 = pool_alloc_fixed(pool);
		if (IOP_V0 == (UINT32)IOP_ERROR_NO_MEMORY && function == 6) {
			k.thread[k.current].order = ++k.order;
			thread_wait(THREAD_POOL, id);
		}
		break;
	case 9 : /* FreeFpl */
		i = (IOP_A1 - pool->base) / pool->size;
		if (IOP_A1 < pool->base || i >= pool->count) {
			IOP_V0 = IOP_ERROR_ILLEGAL_MEMBLOCK;
			break;
		}
		*(UINT8*)ps2_iop_ptr(pool->base + pool->size * pool->count + i / 8) &= ~(1 << (i & 7));
		IOP_V0 = 0;
		t = wait_first(THREAD_POOL, id);
		if (t) {
			thread_result(t, pool_alloc_fixed(pool));
			thread_ready(t);
		}
		break;
	}
}

#define VPL_BLOCK_MAX 255

/**
 * Get the free memory of a variable pool.
 */
static UINT32 pool_free_size(const struct iop_pool* pool)
{
	const UINT32* list = ps2_iop_ptr(pool->base + pool->size);
	UINT32 size = pool->size;
	UINT32 i;

	for (i = 0; i < list[0]; ++i)
		size -= list[2 + i * 2];

	return size;
}

static UINT32 pool_alloc_variable(const struct iop_pool* pool, UINT32 size)
{
	UINT32* list = ps2_iop_ptr(pool->base + pool->size);
	UINT32 begin = 0;
	UINT32 i;

	size = (size + 7) & ~7;
	for (i = 0; i <= list[0] && list[0] < VPL_BLOCK_MAX; ++i) {
		UINT32* block = list + 1 + i * 2;
		UINT32 end = i < list[0] ? block[0] : pool->size;
		if (end - begin >= size) {
			memmove(block + 2, block, (list[0] - i) * 8);
			block[0] = begin;
			block[1] = size;
			++list[0];
			return pool->base + begin;
		}
		begin = block[0] + block[1];
	}

	return IOP_ERROR_NO_MEMORY;
}

static void lib_thvpool(UINT32 function)
{
	UINT32 id = IOP_A0;
	struct iop_pool* pool = id < POOL_MAX && k.pool[id].used == 2 ? &k.pool[id] : 0;
	UINT32* p;
	UINT32 i;

	if (function == 4) { /* CreateVpl */
		p = ps2_iop_ptr(IOP_A0);
		IOP_V0 = pool_create(2, p[0], p[1], (p[2] + 7) & ~7, 0);
		return;
	}

	if (!pool) {
		IOP_V0 = IOP_ERROR_UNKNOWN_VPLID;
		return;
	}

	switch (function) {
	case 5 : /* DeleteVpl */
		ps2_iop_free(pool->base);
		pool->used = 0;
		IOP_V0 = 0;
		break;
	case 6 : /* AllocateVpl */
	case 7 : /* pAllocateVpl */
	case 8 : /* ipAllocateVpl */
		IOP_V0 = pool_alloc_variable(pool, IOP_A1);
		break;
	case 9 : /* FreeVpl */
		p = ps2_iop_ptr(pool->base + pool->size);
		IOP_V0 = IOP_ERROR_ILLEGAL_MEMBLOCK;
		for (i = 0; i < p[0]; ++i) {
			UINT32* block = p + 1 + i * 2;
			if (pool->base + block[0] == IOP_A1) {
				--p[0];
				memmove(block, block + 2, (p[0] - i) * 8);
				IOP_V0 = 0;
				break;
			}
		}
		break;
	case 11 : /* ReferVplStatus */
		p = ps2_iop_ptr(IOP_A1);
		memset(p, 0, 8 * 4);
		p[0] = pool->attribute;
		p[1] = pool->option;
		p[2] = pool->size - 40;
		p[3] = pool_free_size(pool);
		IOP_V0 = 0;
		break;
	}
}

static void lib_intrman(UINT32 function)
{
	UINT32 line = IOP_A0;
	UINT32 sr;

	switch (function) {
	case 4 : /* RegisterIntrHandler */
		if (line >= PS2_IOP_INT_KERNEL) {
			IOP_V0 = IOP_ERROR_ILLEGAL_INTRCODE;
		} else if (k.interrupt[line].address) {
			IOP_V0 = IOP_ERROR_FOUND_HANDLER;
		} else {
			k.interrupt[line].address = IOP_A2;
			k.interrupt[line].param = IOP_A3;
			IOP_V0 = 0;
		}
		break;
	case 5 : /* ReleaseIntrHandler */
		if (line >= PS2_IOP_INT_KERNEL) {
			IOP_V0 = IOP_ERROR_ILLEGAL_INTRCODE;
		} else if (!k.interrupt[line].address) {
			IOP_V0 = IOP_ERROR_NOTFOUND_HANDLER;
		} else {
			k.interrupt[line].address = 0;
			IOP_V0 = 0;
		}
		break;
	case 6 : /* EnableIntr, with flags in the high bits */
		line &= 0xff;
		if (line >= PS2_IOP_INT_KERNEL) {
			IOP_V0 = IOP_ERROR_ILLEGAL_INTRCODE;
		} else {
			ps2_iop_intc_enable(line, 1);
			IOP_V0 = 0;
		}
		break;
	case 7 : /* DisableIntr */
		line &= 0xff;
		IOP_V0 = 0;
		if (line >= PS2_IOP_INT_KERNEL) {
			IOP_V0 = IOP_ERROR_ILLEGAL_INTRCODE;
		} else if (line == PS2_IOP_INT_VBLANK || line == PS2_IOP_INT_VBLANK_END) {
			/* always enabled, the kernel uses them */
		} else if (!ps2_iop_intc_enable(line, 0)) {
			IOP_V0 = IOP_ERROR_INTRDISABLE;
		}
		if (IOP_A1)
			IOP32(IOP_A1) = IOP_V0 ? IOP_V0 : line;
		break;
	case 8 : /* CpuDisableIntr */
	case 17 : /* CpuSuspendIntr */
		sr = psxcpu_get_sr();
		if (function == 17 && IOP_A0)
			IOP32(IOP_A0) = sr & SR_IEC;
		IOP_V0 = (sr & SR_IEC) ? 0 : IOP_ERROR_CPUDI;
		psxcpu_set_sr(sr & ~SR_IEC);
		break;
	case 9 : /* CpuEnableIntr */
		IOP_V0 = 0;
		if (!k.in_interrupt)
			psxcpu_set_sr(psxcpu_get_sr() | SR_IEC);
		break;
	case 18 : /* CpuResumeIntr */
		IOP_V0 = 0;
		if (!k.in_interrupt && IOP_A0)
			psxcpu_set_sr(psxcpu_get_sr() | SR_IEC);
		break;
	case 23 : /* QueryIntrContext */
	case 24 : /* QueryIntrStack */
		IOP_V0 = k.in_interrupt;
		break;
	default :
		logerror("ps2iop: intrman %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

static void lib_vblank(UINT32 function)
{
	struct iop_handler* list = k.vblank[IOP_A0 & 1];
	int i;

	switch (function) {
	case 4 : /* WaitVblankStart */
	case 6 : /* WaitVblank */
		IOP_V0 = 0;
		thread_wait(THREAD_VBLANK_START, 0);
		break;
	case 5 : /* WaitVblankEnd */
	case 7 : /* WaitNonVblank */
		IOP_V0 = 0;
		thread_wait(THREAD_VBLANK_END, 0);
		break;
	case 8 : /* RegisterVblankHandler, ordered by priority */
		for (i = 0; i < HANDLER_VBLANK_MAX && list[i].address; ++i) {
			if (list[i].address == IOP_A2) {
				IOP_V0 = IOP_ERROR_FOUND_HANDLER;
				return;
			}
		}
		if (i == HANDLER_VBLANK_MAX) {
			IOP_V0 = IOP_ERROR_NO_MEMORY;
			return;
		}
		while (i > 0 && list[i - 1].extra > IOP_A1) {
			list[i] = list[i - 1];
			--i;
		}
		list[i].address = IOP_A2;
		list[i].param = IOP_A3;
		list[i].extra = IOP_A1;
		IOP_V0 = 0;
		break;
	case 9 : /* ReleaseVblankHandler */
		IOP_V0 = IOP_ERROR_NOTFOUND_HANDLER;
		for (i = 0; i < HANDLER_VBLANK_MAX; ++i) {
			if (list[i].address && list[i].address == IOP_A1) {
				memmove(list + i, list + i + 1, (HANDLER_VBLANK_MAX - 1 - i) * sizeof(*list));
				memset(list + HANDLER_VBLANK_MAX - 1, 0, sizeof(*list));
				IOP_V0 = 0;
				break;
			}
		}
		break;
	}
}

#define TIMER_MAX 6
#define TIMER_SOURCE_SYSCLOCK 1
#define TIMER_SOURCE_PIXEL 2
#define TIMER_SOURCE_HLINE 4

static UINT32 timer_register(int n, int reg)
{
	return (n < 3 ? 0x1f801100 + n * 0x10 : 0x1f801480 + (n - 3) * 0x10) + reg * 4;
}

static void lib_timrman(UINT32 function)
{
	static const UINT8 source[TIMER_MAX] = { 0xb, 0xd, 1, 5, 1, 1 };
	static const UINT16 scale[TIMER_MAX] = { 1, 1, 8, 1, 256, 256 };
	static const UINT8 line[TIMER_MAX] = { 4, 5, 6, 14, 15, 16 };
	int n = IOP_A0 - 1;
	UINT32 mode;

	if (function == 4) { /* AllocHardTimer */
		for (n = TIMER_MAX - 1; n >= 0; --n) {
			if (!(k.timers & (1 << n)) && (n < 3 ? 16 : 32) == IOP_A1 && (source[n] & IOP_A0) && scale[n] >= IOP_A2)
				break;
		}
		if (n >= 0) {
			k.timers |= 1 << n;
			IOP_V0 = n + 1;
		} else {
			IOP_V0 = IOP_ERROR_NO_TIMER;
		}
		return;
	}

	if (function == 16) { /* GetHardTimerIntrCode */
		IOP_V0 = n >= 0 && n < TIMER_MAX ? line[n] : 0;
		return;
	}

	if (function == 5) { /* ReferHardTimer */
		IOP_V0 = 0;
		return;
	}

	if (n < 0 || n >= TIMER_MAX || !(k.timers & (1 << n))) {
		IOP_V0 = IOP_ERROR_ILLEGAL_TIMERID;
		return;
	}

	switch (function) {
	case 6 : /* FreeHardTimer */
		k.timers &= ~(1 << n);
		IOP_V0 = 0;
		break;
	case 7 : /* SetTimerMode */
		ps2_iop_write32(timer_register(n, 1), IOP_A1);
		break;
	case 8 : /* GetTimerStatus */
		IOP_V0 = ps2_iop_read32(timer_register(n, 1));
		break;
	case 9 : /* SetTimerCounter */
		ps2_iop_write32(timer_register(n, 0), IOP_A1);
		break;
	case 10 : /* GetTimerCounter */
		IOP_V0 = ps2_iop_read32(timer_register(n, 0));
		break;
	case 11 : /* SetTimerCompare */
		ps2_iop_write32(timer_register(n, 2), IOP_A1);
		break;
	case 12 : /* GetTimerCompare */
		IOP_V0 = ps2_iop_read32(timer_register(n, 2));
		break;
	case 20 : /* SetTimerHandler */
	case 21 : /* SetOverflowHandler */
		if (function == 20) {
			ps2_iop_write32(timer_register(n, 2), IOP_A1);
			k.interrupt[line[n]].address = IOP_A2;
			k.interrupt[line[n]].param = IOP_A3;
		} else {
			/* the target and the overflow have the same interrupt */
			ps2_iop_write32(timer_register(n, 2), n < 3 ? 0xffff : 0xffffffff);
			k.interrupt[line[n]].address = IOP_A1;
			k.interrupt[line[n]].param = IOP_A2;
		}
		IOP_V0 = 0;
		break;
	case 22 : /* SetupHardTimer */
		mode = IOP_A1 != TIMER_SOURCE_SYSCLOCK ? 0x100 : 0;
		if (n == 2 && IOP_A3 == 8)
			mode |= 0x200;
		if (n >= 4)
			mode |= IOP_A3 == 256 ? 0x6000 : IOP_A3 == 16 ? 0x4000 : IOP_A3 == 8 ? 0x2000 : 0;
		ps2_iop_write32(timer_register(n, 1), mode);
		IOP_V0 = 0;
		break;
	case 23 : /* StartHardTimer */
		mode = ps2_iop_read32(timer_register(n, 1)) & ~0x1800;
		ps2_iop_write32(timer_register(n, 1), mode | 0x58);
		if (k.interrupt[line[n]].address)
			ps2_iop_intc_enable(line[n], 1);
		IOP_V0 = 0;
		break;
	case 24 : /* StopHardTimer */
		mode = ps2_iop_read32(timer_register(n, 1)) & ~0x1800;
		ps2_iop_write32(timer_register(n, 1), mode & ~0x58);
		ps2_iop_intc_enable(line[n], 0);
		IOP_V0 = 0;
		break;
	default :
		logerror("ps2iop: timrman %d not supported\n", function);
		break;
	}
}

static UINT32 dma_register(UINT32 channel, int reg)
{
	return (channel < 7 ? 0x1f801080 + channel * 0x10 : 0x1f801500 + (channel - 7) * 0x10) + reg * 4;
}

static UINT32 dma_control_register(UINT32 channel)
{
	return channel < 7 ? 0x1f8010f0 : channel < 13 ? 0x1f801570 : 0x1f8015f0;
}

static void lib_dmacman(UINT32 function)
{
	UINT32 address = dma_control_register(IOP_A0);
	UINT32 shift = IOP_A0 % 7 * 4;

	switch (function) {
	case 14 : ps2_iop_write32(0x1f8010f0, IOP_A0); break;
	case 15 : IOP_V0 = ps2_iop_read32(0x1f8010f0); break;
	case 16 : ps2_iop_write32(0x1f801570, IOP_A0); break;
	case 17 : IOP_V0 = ps2_iop_read32(0x1f801570); break;
	case 18 : ps2_iop_write32(0x1f8015f0, IOP_A0); break;
	case 19 : IOP_V0 = ps2_iop_read32(0x1f8015f0); break;
	case 28 : /* DmacRequest */
		ps2_iop_write32(dma_register(IOP_A0, 0), IOP_A1);
		ps2_iop_write32(dma_register(IOP_A0, 1), IOP_A2 | (IOP_A3 << 16));
		/* the start uses the direction of the request */
		ps2_iop_write32(dma_register(IOP_A0, 2), 0x200 | (vararg(4) & 1));
		IOP_V0 = 1;
		break;
	case 32 : /* DmacTransfer */
		ps2_iop_write32(dma_register(IOP_A0, 2), ps2_iop_read32(dma_register(IOP_A0, 2)) | 0x01000000);
		break;
	case 33 : /* DmacChSetDpcr */
		ps2_iop_write32(address, (ps2_iop_read32(address) & ~(7 << shift)) | ((IOP_A1 & 7) << shift));
		break;
	case 34 : /* DmacEnable */
		ps2_iop_write32(address, ps2_iop_read32(address) | (8 << shift));
		break;
	case 35 : /* DmacDisable */
		ps2_iop_write32(address, ps2_iop_read32(address) & ~(8 << shift));
		break;
	default :
		logerror("ps2iop: dmacman %d not supported\n", function);
		break;
	}
}

static void export_register(UINT32 table)
{
	const UINT32* p = ps2_iop_ptr(table);
	int i;
	int found = -1;

	for (i = 0; i < EXPORT_MAX; ++i) {
		if (!k.export[i].table) {
			if (found < 0)
				found = i;
		} else if (memcmp(k.export[i].name, p + 3, 8) == 0) {
			found = i;
			break;
		}
	}
	if (found < 0) {
		logerror("ps2iop: Too many libraries\n");
		return;
	}

	memcpy(k.export[found].name, p + 3, 8);
	k.export[found].table = table + 5 * 4;
}

static void lib_loadcore(UINT32 function)
{
	int i;

	IOP_V0 = 0;
	switch (function) {
	case 6 : /* RegisterLibraryEntries */
		export_register(IOP_A0);
		break;
	case 7 : /* ReleaseLibraryEntries */
		for (i = 0; i < EXPORT_MAX; ++i) {
			if (k.export[i].table == IOP_A0 + 5 * 4)
				k.export[i].table = 0;
		}
		break;
	}
}

static void lib_modload(UINT32 function)
{
	UINT32* p;
	int id;

	switch (function) {
	case 7 : /* LoadStartModule */
		id = ps2_iop_module_load(IOPSTR(IOP_A0));
		IOP_V0 = id;
		if (id > 0)
			ps2_iop_module_start(id, IOPSTR(IOP_A0), IOPSTR(IOP_A2), IOP_A1, 1, IOP_A3);
		break;
	case 8 : /* StartModule */
		id = IOP_A0;
		IOP_V0 = id;
		if (!ps2_iop_module_start(id, IOPSTR(IOP_A1), IOPSTR(IOP_A3), IOP_A2, 1, vararg(4)) && id >= MODULE_MAX)
			IOP_V0 = IOP_ERROR_UNKNOWN_MODULE;
		break;
	case 9 : /* LoadModuleBufferAddress */
		IOP_V0 = ps2_iop_module_load_memory(IOP_A0, IOP_A1 ? IOP_A1 + IOP_A2 : 0);
		break;
	case 10 : /* LoadModuleBuffer */
		IOP_V0 = ps2_iop_module_load_memory(IOP_A0, 0);
		break;
	case 16 : /* GetModuleIdList */
	case 18 : /* GetModuleIdListByName */
	{
		UINT32 total = 0;
		UINT32 count = 0;
		p = ps2_iop_ptr(function == 16 ? IOP_A0 : IOP_A1);
		for (id = 1; id < MODULE_MAX; ++id) {
			if (!k.module[id].used || (function == 18 && strcmp((char*)k.module[id].name, IOPSTR(IOP_A0)) != 0))
				continue;
			if (count < (function == 16 ? IOP_A1 : IOP_A2))
				p[count++] = id;
			++total;
		}
		p = ps2_iop_ptr(function == 16 ? IOP_A2 : IOP_A3);
		if (function == 16 ? IOP_A2 : IOP_A3)
			*p = total;
		IOP_V0 = count;
		break;
	}
	case 17 : /* ReferModuleStatus */
		id = IOP_A0;
		if (id <= 0 || id >= MODULE_MAX || !k.module[id].used) {
			IOP_V0 = IOP_ERROR_UNKNOWN_MODULE;
			break;
		}
		p = ps2_iop_ptr(IOP_A1);
		memset(p, 0, 0x60);
		memcpy(p, k.module[id].name, sizeof(k.module[id].name));
		p[14] = k.module[id].version;
		p[15] = id;
		p[17] = k.module[id].entry;
		p[18] = k.module[id].gp;
		p[19] = k.module[id].base;
		p[20] = k.module[id].text;
		p[21] = k.module[id].data;
		p[22] = k.module[id].bss;
		IOP_V0 = 0;
		break;
	case 19 : /* LoadModuleWithOption */
		IOP_V0 = ps2_iop_module_load(IOPSTR(IOP_A0));
		break;
	case 20 : /* StopModule */
		id = IOP_A0;
		IOP_V0 = id;
		id = ps2_iop_module_stop(id, 1);
		if (id < 0)
			IOP_V0 = id;
		break;
	case 21 : /* UnloadModule */
		IOP_V0 = ps2_iop_module_unload(IOP_A0);
		break;
	case 22 : /* SearchModuleByName */
		IOP_V0 = ps2_iop_module_find(IOPSTR(IOP_A0));
		break;
	case 28 : /* AllocLoadMemory */
		IOP_V0 = ps2_iop_alloc(IOP_A1);
		break;
	default :
		logerror("ps2iop: modload %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

/**
 * Libraries for devices not emulated. All the functions return no error.
 */
static void lib_null(UINT32 function)
{
	IOP_V0 = 0;
}

static void lib_usbd(UINT32 function)
{
	/* no device */
	IOP_V0 = function == 5 || function == 4 ? 0 : IOP_ERROR;
}

static const struct {
	const char* name;
	ps2_iop_library call;
} library[] = {
	{ "", lib_null },
	{ "sysmem", lib_sysmem },
	{ "loadcore", lib_loadcore },
	{ "intrman", lib_intrman },
	{ "dmacman", lib_dmacman },
	{ "timrman", lib_timrman },
	{ "sysclib", lib_sysclib },
	{ "heaplib", lib_heaplib },
	{ "thbase", lib_thbase },
	{ "thevent", lib_thevent },
	{ "thsemap", lib_thsemap },
	{ "thmsgbx", lib_thmsgbx },
	{ "thfpool", lib_thfpool },
	{ "thvpool", lib_thvpool },
	{ "vblank", lib_vblank },
	{ "ioman", ps2_iop_lib_ioman },
	{ "iomanx", ps2_iop_lib_ioman },
	{ "modload", lib_modload },
	{ "stdio", lib_stdio },
	{ "sifman", ps2_iop_lib_sifman },
	{ "sifcmd", ps2_iop_lib_sifcmd },
	{ "cdvdman", ps2_iop_lib_cdvdman },
	{ "secrman", lib_null },
	{ "excepman", lib_null },
	{ "ssbusc", lib_null },
	{ "usbd", lib_usbd },
	{ "sio2man", lib_null },
	{ "mcman", lib_null },
	{ "padman", lib_null },
	{ "accdvd", ps2_iop_lib_accdvd },
	{ "acata", ps2_iop_lib_acata },
	{ "acram", ps2_iop_lib_acram },
	{ "acuart", ps2_iop_lib_acuart },
	{ 0, 0 }
};

/*
 * Modules
 */

/* modules with a replacement in C, by path or by name */
static const char* const module_native[] = {
	"rom0:SIO2MAN", "rom0:PADMAN", "rom0:XSIO2MAN", "rom0:XPADMAN", "rom0:XMTAPMAN",
	"rom0:MCMAN", "rom0:MCMANO", "rom0:MCSERV", "rom0:XMCMAN", "rom0:XMCSERV",
	"rom0:CDVDMAN", "rom0:CDVDFSV", "rom0:DAEMON", "rom0:ADDDRV",
	"Arcade_Ext._Memory", "Arcade_Ex_Memory", "ATA/ATAPI_driver", "CD/DVD_Compatible",
	0
};

static int module_alloc(const char* name)
{
	int id;

	for (id = 1; id < MODULE_MAX && k.module[id].used; ++id);
	if (id == MODULE_MAX)
		return IOP_ERROR_NO_MEMORY;

	memset(&k.module[id], 0, sizeof(k.module[id]));
	k.module[id].used = 1;
	snprintf((char*)k.module[id].name, sizeof(k.module[id].name), "%s", name);
	return id;
}

static int module_load_native(const char* name)
{
	int id, i;

	for (i = 0; module_native[i] && strcmp(module_native[i], name) != 0; ++i);
	if (!module_native[i])
		return 0;

	id = ps2_iop_module_find(name);
	if (id > 0)
		return id;
	id = module_alloc(name);
	if (id > 0) {
		k.module[id].native = 1;
		k.module[id].started = 1;
	}
	return id;
}

int ps2_iop_module_find(const char* name)
{
	int id;

	for (id = 1; id < MODULE_MAX; ++id) {
		if (k.module[id].used && strcmp((char*)k.module[id].name, name) == 0)
			return id;
	}

	return IOP_ERROR_UNKNOWN_MODULE;
}

/**
 * Link the stub of a function to its library.
 */
static int import_link(const UINT32* name, UINT32 stub, UINT32 function)
{
	UINT32* p = ps2_iop_ptr(stub);
	UINT32 op = 0;
	int i;

	/* the libraries in C replace the ones of the modules, if they do something */
	for (i = 1; library[i].name; ++i) {
		/* without the steering wheel nothing is connected to the serial port */
		if (library[i].call == ps2_iop_lib_acuart && ps2_jvs_config.mode != PS2_JVS_DRIVE)
			continue;
		if (strncmp(library[i].name, (const char*)name, 8) == 0) {
			op = OP_CODE(CODE(i, function));
			break;
		}
	}
	if (!op || library[i].call == lib_null) {
		for (i = 0; i < EXPORT_MAX; ++i) {
			if (k.export[i].table && memcmp(k.export[i].name, name, 8) == 0)
				op = OP_J_IOP | ((IOP32(k.export[i].table + function * 4) & 0x0fffffff) >> 2);
		}
	}
	if (!op)
		return 0;

	p[0] = op;
	psxcpu_ram_written(p, 4);
	return 1;
}

/**
 * Link the imports of a module, or set them to be linked at the first call, if the
 * library is not yet loaded.
 */
static void module_link(UINT32 base, UINT32 size)
{
	UINT32 address;

	for (address = base; address + 28 <= base + size; address += 4) {
		const UINT32* p = ps2_iop_ptr(address);
		UINT32 stub;

		if (p[0] != IMPORT_MAGIC || p[1] != 0)
			continue;
		for (stub = address + 5 * 4; stub + 8 <= base + size; stub += 8) {
			UINT32* s = ps2_iop_ptr(stub);
			if (s[0] != OP_JR_RA || s[1] >> 16 != OP_ADDIU_ZERO)
				break;
			if (!import_link(p + 3, stub, s[1] & 0xffff))
				s[0] = OP_CODE(CODE(0, CODE_UNLINKED));
		}
	}
}

static void import_unlinked(UINT32 pc)
{
	UINT32 function = IOP32(pc + 4) & 0xffff;
	UINT32 table = pc;
	int i;

	for (i = 0; i < 512 && IOP32(table) != IMPORT_MAGIC; ++i)
		table -= 4;

	if (IOP32(table) == IMPORT_MAGIC && import_link(ps2_iop_ptr(table + 3 * 4), pc, function)) {
		/* execute again the same instruction */
		psxcpu_set_pc(pc);
	} else {
		logerror("ps2iop: Library %.8s %d not found\n", IOPSTR(table + 3 * 4), function);
		IOP_V0 = 0;
	}
}

#define SECTION_IOPMOD 0x70000080
#define ELF_VERSION_2 0xff81

static UINT16 get16(const UINT8* p)
{
	return p[0] | (p[1] << 8);
}

static UINT32 get32(const UINT8* p)
{
	return get16(p) | ((UINT32)get16(p + 2) << 16);
}

static void module_relocate(const UINT8* data, UINT32 size, UINT32 base, UINT32 limit)
{
	UINT32 section = get32(data + 0x20);
	UINT32 section_size = get16(data + 0x2e);
	UINT32 count = get16(data + 0x30);
	UINT32 i, j;

	for (i = 0; i < count; ++i) {
		const UINT8* s = data + section + i * section_size;
		UINT32 offset = get32(s + 0x10);
		UINT32 length = get32(s + 0x14);
		UINT32 hi[256];
		UINT32 hi_count = 0;

		if (get32(s + 4) != 9 || offset > size || length > size - offset) /* SHT_REL */
			continue;

		for (j = 0; j + 8 <= length; j += 8) {
			UINT32 address = get32(data + offset + j);
			UINT32 type = data[offset + j + 4];
			UINT32* p;
			UINT32 value;

			if (address >= limit)
				continue;
			p = ps2_iop_ptr(base + address);

			switch (type) {
			case 0 :
				break;
			case 2 : /* R_MIPS_32 */
				*p += base;
				break;
			case 4 : /* R_MIPS_26 */
				*p = (*p & 0xfc000000) | ((*p + (base >> 2)) & 0x03ffffff);
				break;
			case 5 : /* R_MIPS_HI16, completed by the next low part */
				if (hi_count < 256)
					hi[hi_count++] = base + address;
				break;
			case 6 : /* R_MIPS_LO16 */
				value = (INT16)*p;
				if (hi_count) {
					value += *(UINT32*)ps2_iop_ptr(hi[0]) << 16;
					value += base;
					while (hi_count) {
						UINT32* h = ps2_iop_ptr(hi[--hi_count]);
						*h = (*h & 0xffff0000) | (((value + 0x8000) >> 16) & 0xffff);
					}
				} else {
					value += base;
				}
				*p = (*p & 0xffff0000) | (value & 0xffff);
				break;
			case 0xfa : /* R_MIPSSCE_MHI16, a chain of high parts with the value in the next record */
				j += 8;
				if (j + 8 > length)
					break;
				value = get32(data + offset + j) + base;
				for (;;) {
					INT32 next = (INT16)*p * 4;
					*p = (*p & 0xffff0000) | (((value + 0x8000) >> 16) & 0xffff);
					if (next == 0)
						break;
					p += next / 4;
				}
				break;
			default :
				logerror("ps2iop: Relocation %02x not supported\n", type);
				break;
			}
		}
	}
}

/**
 * Load a module from an executable in the memory of the host.
 */
static int module_load(const UINT8* data, UINT32 size, const char* path, UINT32 target)
{
	const UINT8* program = 0;
	const UINT8* info = 0;
	struct iop_module* m;
	char name[32];
	UINT32 offset, count, i;
	UINT32 file_size, memory_size, base;
	int id;

	if (size < 0x34 || memcmp(data, "\177ELF", 4) != 0) {
		logerror("ps2iop: Module %s not valid\n", path);
		return IOP_ERROR;
	}

	offset = get32(data + 0x20);
	count = get16(data + 0x30);
	for (i = 0; i < count && offset + (i + 1) * 0x28 <= size; ++i) {
		const UINT8* s = data + offset + i * 0x28;
		if (get32(s + 4) == SECTION_IOPMOD && get32(s + 0x10) + 27 <= size)
			info = data + get32(s + 0x10);
	}
	offset = get32(data + 0x1c);
	count = get16(data + 0x2c);
	for (i = 0; i < count && offset + (i + 1) * 0x20 <= size; ++i) {
		const UINT8* p = data + offset + i * 0x20;
		if (get32(p) == 1)
			program = p;
	}
	if (!program || !info) {
		logerror("ps2iop: Module %s without program\n", path);
		return IOP_ERROR;
	}

	name[0] = 0;
	strncat(name, (const char*)info + 26, sizeof(name) - 1);
	if (!name[0])
		strncat(name, path, sizeof(name) - 1);

	id = module_load_native(name);
	if (id)
		return id;

	offset = get32(program + 4);
	file_size = get32(program + 0x10);
	memory_size = MAX(get32(program + 0x14), file_size);
	if (offset > size || file_size > size - offset)
		return IOP_ERROR;

	base = target ? target : ps2_iop_alloc(memory_size);
	if (!base)
		return IOP_ERROR_NO_MEMORY;
	id = module_alloc(name);
	if (id < 0)
		return id;

	memset(ps2_iop_ptr(base), 0, memory_size);
	memcpy(ps2_iop_ptr(base), data + offset, file_size);
	module_relocate(data, size, base, memory_size);

	m = &k.module[id];
	m->version = get16(info + 24);
	m->base = base;
	m->size = memory_size;
	m->text = get32(info + 12);
	m->data = get32(info + 16);
	m->bss = get32(info + 20);
	m->entry = base + get32(data + 0x18);
	m->gp = base + get32(info + 8);
	m->allocated = !target;

	module_link(base, file_size);
	psxcpu_ram_written(ps2_iop_ptr(base), memory_size);

	logerror("ps2iop: Module %s \"%s\" at %08x size %x entry %08x\n", path, name, base, memory_size, m->entry);
	return id;
}

int ps2_iop_module_load(const char* path)
{
	UINT8* data;
	UINT32 size;
	int fd, id;

	id = module_load_native(path);
	if (id)
		return id;

	fd = ps2_io_open(path, 1);
	if (fd < 0) {
		logerror("ps2iop: Module %s not found\n", path);
		return IOP_ERROR;
	}

	size = ps2_io_size(fd);
	data = malloc(size + 1);
	if (!data) {
		ps2_io_close(fd);
		return IOP_ERROR;
	}
	ps2_io_read(fd, data, size);
	ps2_io_close(fd);
	id = module_load(data, size, path, 0);
	free(data);

	return id;
}

int ps2_iop_module_load_memory(UINT32 address, UINT32 target)
{
	UINT32 offset = address & (ps2_iop_ram_size - 1);

	return module_load(ps2_iop_ram + offset, ps2_iop_ram_size - offset, "", target);
}

/**
 * Run the entry point of a module in a new thread.
 */
static void module_run(int id, const char* path, const char* arguments, UINT32 size, int local, UINT32 result, int stop)
{
	struct iop_module* m = &k.module[id];
	struct iop_thread* t = thread_service(KIND_MODULE, 8);
	UINT32 argv[64];
	UINT32 argc = 0;
	UINT32 i;

	if (!t)
		return;

	thread_start(t);
	if (stop) {
		t->state.r[4] = -1;
	} else {
		argv[argc++] = stack_push(t, path, strlen(path) + 1);
		if (size) {
			UINT32 base = stack_push(t, arguments, size);
			for (i = 0; i < size && argc < 63; i += strlen(IOPSTR(base + i)) + 1)
				argv[argc++] = base + i;
		}
		/* some modules read also the zero after the last argument */
		argv[argc] = 0;
		t->state.r[29] &= ~7;
		t->state.r[4] = argc;
		t->state.r[5] = stack_push(t, argv, (argc + 2) / 2 * 8);
	}
	t->state.r[29] -= STACK_RESERVE;
	t->state.r[28] = m->gp;
	t->state.r[31] = ps2_iop_trap(TRAP_MODULE_END);
	t->state.pc = m->entry;
	t->data[0] = id;
	t->data[1] = stop;
	t->data[2] = local ? k.current : 0;
	t->data[3] = result;

	if (local)
		thread_wait(THREAD_BLOCK, m->entry);
	kernel_enter();
}

int ps2_iop_module_start(int id, const char* path, const char* arguments, UINT32 size, int local, UINT32 result)
{
	if (id <= 0 || id >= MODULE_MAX || !k.module[id].used)
		return 1;
	if (k.module[id].native || k.module[id].started) {
		if (result)
			IOP32(result) = 0;
		return 1;
	}

	module_run(id, path, arguments, size, local, result, 0);
	return 0;
}

int ps2_iop_module_stop(int id, int local)
{
	if (id <= 0 || id >= MODULE_MAX || !k.module[id].used || !k.module[id].started || !k.module[id].removable)
		return IOP_ERROR;

	module_run(id, "", "", 0, local, 0, 1);
	return 0;
}

int ps2_iop_module_unload(int id)
{
	struct iop_module* m = &k.module[id];

	if (id <= 0 || id >= MODULE_MAX || !m->used || m->native || m->started)
		return IOP_ERROR;

	if (m->allocated)
		ps2_iop_free(m->base);
	m->used = 0;
	return id;
}

/**
 * End of the entry point of a module.
 */
static void module_end(void)
{
	struct iop_thread* t = &k.thread[k.current];
	int id = t->data[0];
	struct iop_module* m = &k.module[id];
	UINT32 result = IOP_V0;

	logerror("ps2iop: Module \"%s\" result %d\n", (char*)m->name, result);

	if (t->data[3])
		IOP32(t->data[3]) = result;
	t->data[1] = t->data[1] ? 0 : result;

	if (t->data[2]) {
		struct iop_thread* requester = &k.thread[t->data[2]];
		if (requester->status == THREAD_BLOCK && requester->wait_id == m->entry)
			thread_ready(requester);
	}

	m->started = 0;
	switch (t->data[1] & 3) {
	case 0 :
		if (result == 0 || t->data[1])
			m->started = 1;
		break;
	case 2 :
		m->started = 1;
		m->removable = 1;
		break;
	default :
		/* not resident */
		ps2_iop_module_unload(id);
		break;
	}

	/* some games expect that the answer is not immediate */
	psxcpu_set_pc(ps2_iop_trap(TRAP_MODULE_REPLY));
	/* some modules leave the interrupts disabled */
	psxcpu_set_sr(SR_DEFAULT);
	ps2_iop_delay(0x4000);
}

/*
 * Traps
 */

static void alarm_end(void)
{
	struct iop_thread* t = &k.thread[k.current];

	if (IOP_V0 == 0) {
		thread_stop(t);
		return;
	}

	/* repeated with a new delay */
	IOP_A0 = t->data[1];
	IOP_RA = ps2_iop_trap(TRAP_ALARM_END);
	psxcpu_set_pc(t->data[0]);
	ps2_iop_delay(IOP_V0);
}

static void trap(UINT32 pc)
{
	UINT32 n = (pc & (ps2_iop_ram_size - 1)) < TRAP_BASE ? TRAP_EXCEPTION : ((pc & 0xfff) - TRAP_BASE) / 8;

	if (n >= IOP_TRAP_RPC_LOOP) {
		ps2_sif_trap(n);
		return;
	}

	switch (n) {
	case TRAP_EXCEPTION :
		exception_enter();
		break;
	case TRAP_THREAD_EXIT :
		thread_stop(&k.thread[k.current]);
		break;
	case TRAP_INTERRUPT_END :
		interrupt_dispatch();
		break;
	case TRAP_IDLE :
		psxcpu_set_pc(ps2_iop_trap(TRAP_IDLE));
		psxcpu_end_slice();
		break;
	case TRAP_CALL_END :
		n = k.thread[k.current].data[0];
		thread_stop(&k.thread[k.current]);
		if (n == IOP_DONE_SIF_COMMAND)
			ps2_sif_command_done();
		break;
	case TRAP_MODULE_END :
		module_end();
		break;
	case TRAP_MODULE_REPLY :
		if (!k.thread[k.current].data[2])
			ps2_sif_reply(0x80000006, 0);
		thread_stop(&k.thread[k.current]);
		break;
	case TRAP_ALARM_END :
		alarm_end();
		break;
	}
}

static void syscall_hook(UINT32 code)
{
	UINT32 pc = psxcpu_get_pc();
	UINT32 function = code & 0x3ff;
	UINT32 index = code >> 10;

	ps2_iop_in_kernel = 1;
	if (index) {
#if LOG_LIBRARY
		logerror("ps2iop: %d %s %d (%08x %08x %08x %08x) ra %08x\n", k.current, library[index].name, function, IOP_A0, IOP_A1, IOP_A2, IOP_A3, IOP_RA);
#endif
		/* the function can change the address */
		psxcpu_set_pc(IOP_RA);
		library[index].call(function);
	} else if (function == CODE_TRAP) {
		trap(pc);
	} else {
		psxcpu_set_pc(IOP_RA);
		import_unlinked(pc);
	}

	reschedule();
	ps2_iop_in_kernel = 0;
}

static void kernel_start(UINT32 version)
{
	UINT32* ram = (UINT32*)ps2_iop_ram;
	int i;

	memset(&k, 0, sizeof(k));
	k.version = version;
	k.vblank_call = HANDLER_VBLANK_MAX;
	memset(ps2_iop_ram, 0, MEMORY_BASE);
	ram[EXCEPTION_BASE / 4] = OP_CODE(CODE(0, CODE_TRAP));
	for (i = 0; i < TRAP_MAX; ++i)
		ram[(TRAP_BASE + i * 8) / 4] = OP_CODE(CODE(0, CODE_TRAP));
	psxcpu_ram_written(ps2_iop_ram, ps2_iop_ram_size);

	timer_adjust(delay_event, TIME_NEVER, 0, 0);
	ps2_iop_reset();
	ps2_iop_intc_enable(PS2_IOP_INT_KERNEL, 1);
	ps2_iop_intc_enable(PS2_IOP_INT_VBLANK, 1);
	ps2_iop_intc_enable(PS2_IOP_INT_VBLANK_END, 1);
}

void ps2_iop_kernel_reboot(UINT32 version)
{
	logerror("ps2iop: Reboot version %d\n", version);
	cpuintrf_push_context(PS2_CPU_IOP);
	kernel_start(version);
	thread_switch(0);
	cpuintrf_pop_context();
}

void ps2_iop_kernel_reset(void)
{
	psxcpu_set_syscall_hook(syscall_hook);
	ps2_iop_r = psxcpu_get_gpr();
	ps2_iop_kernel_reboot(2050);
}

void ps2_iop_kernel_init(void)
{
	UINT32* state = (UINT32*)&k;

	delay_event = timer_alloc(delay_callback);
	state_save_register_item_pointer("ps2iopk", 0, state, sizeof(k) / 4);
}

void ps2_iop_kernel_log(void)
{
	int i;

	logerror("ps2iop: current %d pc %08x ra %08x\n", k.current, psxcpu_get_pc(), ps2_iop_r[31]);
	for (i = 1; i < THREAD_MAX; ++i) {
		const struct iop_thread* t = &k.thread[i];
		if (t->status != THREAD_FREE)
			logerror("ps2iop: thread %d status %d kind %d priority %d entry %08x pc %08x ra %08x wait %x\n",
				i, t->status, t->kind, t->priority, t->entry, t->state.pc, t->state.r[31], t->wait_id);
	}
}

