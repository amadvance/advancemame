// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/**
 * VideoLogic PMX1 primary core.
 */

/*
 * Differences from MAME:
 * Use the legacy CPU scheduler and direct PowerVR 250 VRAM and register
 * accessors. The four hardware threads share a single interpreter.
 * The polling loop of thread zero named by the driver is fast forwarded
 * when an iteration finds no work, because it takes most of the emulation
 * time and can only see new work at the next timeslice.
 */

#include "driver.h"
#include "vidhrdw/powervr250.h"
#include <stdbool.h>

typedef UINT8 u8;
typedef UINT16 u16;
typedef UINT32 u32;
typedef UINT64 u64;
typedef INT32 s32;

#define BITS2(x, n) BIT(x, n)
#define BITS3(x, n, len) (((x) >> (n)) & ((1U << (len)) - 1))
#define SELECT_BITS(_1, _2, _3, NAME, ...) NAME
#define BITS(...) SELECT_BITS(__VA_ARGS__, BITS3, BITS2)(__VA_ARGS__)

#define THREADS 4
#define REGISTERS 96
#define READ_QUEUE_SIZE 16
#define FLAG_V 1
#define FLAG_C 2
#define FLAG_Z 4
#define FLAG_N 8

enum { HOLD_NONE, HOLD_KICK, HOLD_FEED, HOLD_STOPPED };
typedef enum { DONE, REPEAT, WAIT_KICK, WAIT_FEED, UNKNOWN } outcome;

typedef struct {
	u32 pc;
	u32 jump_target;
	u8 jump_delay;
	u32 repeat;
	u64 reads[READ_QUEUE_SIZE];
	u8 read_first;
	u8 read_count;
	u16 kick_count;
	bool kick_async;
	u32 answer;
	u8 flags;
	u8 hold;
} thread_state;

static const u8 unit_first[5] = { 0, 0, 32, 64, 80 };
static const u8 unit_size[5] = { 0, 32, 32, 16, 16 };
static struct pmx_state {
	u32 reset_vector;
	u8 fb_offset;
	bool in_reset;
	bool thread_enable[THREADS];
	u32 reg[REGISTERS];
	thread_state thread[THREADS];
	u32 latch;
	u32 cycles;
	u8 current;
	int icount;
} pmx;

#define reg(unit, number) pmx.reg[unit_first[unit] + (number)]

/*
 * Polling loop of thread zero, set by the driver: it starts at poll_pc by
 * incrementing the unit 2 register poll_counter, and leaves when it reaches
 * the unit 2 register poll_limit to run its periodic work.
 */
static u32 poll_pc;
static u32 poll_counter;
static u32 poll_limit;
static bool poll_seen; /* thread zero reached poll_pc in this timeslice */
static bool poll_effect; /* something outside the registers changed since */
static u32 poll_cycles; /* pmx.cycles when thread zero reached poll_pc */

static bool has_register(u32 unit, u32 number)
{
	return unit >= 1 && unit <= 4 && number < unit_size[unit];
}

static u32 fetch_address(u32 pc)
{
	return pc & ~3U;
}

static u32 jump_origin(u32 thread, u32 pc)
{
	return thread ? pc : pc + 16;
}

static bool in_memory(u32 address)
{
	return (address >> 26) == pmx.fb_offset;
}

static u32 sign_extend(u32 data, int bits)
{
	u32 sign = 1U << (bits - 1);
	return ((data & ((sign << 1) - 1)) ^ sign) - sign;
}

static u32 pmx_read(u32 address)
{
	return in_memory(address) ? pvr250_fb_read(address & 0x3ffffff) : 0;
}

static void pmx_write(u32 address, u32 value)
{
	if (in_memory(address)) {
		/* the polling loop rewrites the same values at each iteration */
		if (pvr250_fb_read(address & 0x3ffffff) != value)
			poll_effect = true;
		pvr250_fb_write(address & 0x3ffffff, value, 0xffffffff);
	}
}

static bool can_take(u32 unit, u32 number);
static bool condition_known(u32 code);
static bool condition(u32 code, u8 flags);
static u32 operand16(u32 op);
static u32 compute(u32 operation, u32 a, u32 b);
static u8 flags_after(u32 operation, u32 a, u32 b, u32 result, u8 flags);
static bool jump(u32 thread, u32 target);
static bool send(u32 thread, u32 unit, u32 number, u32 value);
static bool queue_read(thread_state* ts, u32 address);
static u64 take_read(thread_state* ts);
static int runnable_thread(void);
static int pmx_execute(int cycles);
static void step(u32 thread);
static void poll_reached(void);
static outcome arithmetic(u32 thread, u32 op);
static outcome compare(thread_state* ts, u32 op);
static outcome branch(u32 thread, u32 pc, u32 op);
static outcome move(u32 thread, u32 pc, u32 op);
static outcome implicit(thread_state* ts, u32 op);
static outcome move64(thread_state* ts, u32 op);
static outcome memory(thread_state* ts, u32 op);
static outcome repeated_store(thread_state* ts, u32 pc, u32 op);
static outcome port(thread_state* ts, u32 op);

void pmx1_core_reset_w(int state)
{
	if (state && pmx.in_reset) {
		/* Releasing reset starts thread zero at the next instruction. */

		thread_state* ts = &pmx.thread[0];
		ts->pc = pmx.reset_vector + 4;
		ts->jump_delay = 0;
		ts->repeat = 0;
		ts->read_first = 0;
		ts->read_count = 0;
		ts->hold = HOLD_NONE;
	}
	pmx.in_reset = !state;
}

void pmx1_set_reset_vector(u32 vector)
{
	pmx.reset_vector = vector;
}

void pmx1_set_thread_enable(u32 thread, bool enable)
{
	if (thread < THREADS)
		pmx.thread_enable[thread] = enable;
}

void pmx1_set_fb_offset(u8 offset)
{
	pmx.fb_offset = offset & 0x3f;
}

void pmx1_kick(u32 thread, u16 data)
{
	if (thread >= THREADS)
		return;

	thread_state* kicked = &pmx.thread[thread];
	kicked->kick_count = (kicked->kick_count + data) & 0x7fff;
	if (BITS(data, 15))
		kicked->kick_async = true;

	for (int i = 0; i < THREADS; ++i) {
		thread_state* ts = &pmx.thread[i];
		if (ts->hold == HOLD_KICK)
			ts->hold = HOLD_NONE;
	}
}

void pmx1_set_poll_loop(u32 pc, u32 counter, u32 limit)
{
	poll_pc = pc;
	poll_counter = counter;
	poll_limit = limit;
}

void pmx1_dac_ready(void)
{
	for (int i = 0; i < THREADS; ++i) {
		thread_state* ts = &pmx.thread[i];
		if (ts->hold == HOLD_FEED)
			ts->hold = HOLD_NONE;
	}
}

static bool can_take(u32 unit, u32 number)
{

	switch (unit) {
	case 5 :
		return number < THREADS;
	case 6 :
		return number == 0;
	default :
		return has_register(unit, number);
	}
}

static bool condition_known(u32 code)
{

	return BITS(0x3a07, code);
}

static bool condition(u32 code, u8 flags)
{
	const bool zero = flags & FLAG_Z;
	const bool less = !!(flags & FLAG_N) != !!(flags & FLAG_V);
	switch (code) {
	case 1 :
		return zero;
	case 2 :
		return !zero;
	case 9 :
		return (flags & FLAG_C) && !zero;
	case 11 :
		return !less;
	case 12 :
		return less;
	case 13 :
		return !zero && !less;
	default :
		return true;
	}
}

static u32 operand16(u32 op)
{

	const u32 value = BITS(op, 1) ? (UINT32)(sign_extend(BITS(op, 3, 16), 16)) : BITS(op, 3, 16);
	return BITS(op, 0) ? (value << 16) : value;
}

static u32 compute(u32 operation, u32 a, u32 b)
{
	switch (operation) {
	case 0 :
		return a + b;
	case 1 :
		return a - b;
	case 2 :
		return a & b;
	case 3 :
		return a | b;
	case 4 :
		return a ^ b;
	case 5 :
		return a << (b & 31);
	default :
		return a >> (b & 31);
	}
}

static u8 flags_after(u32 operation, u32 a, u32 b, u32 result, u8 flags)
{

	bool carry = flags & FLAG_C, overflow = flags & FLAG_V;
	switch (operation) {
	case 0 :
		carry = result < a;
		overflow = BITS(~(a ^ b) & (a ^ result), 31);
		break;
	case 1 :
		carry = a >= b;
		overflow = BITS((a ^ b) & (a ^ result), 31);
		break;
	case 5 :
	case 6 :
		carry = false;
		overflow = false;
		break;
	default :
		break;
	}
	return (BITS(result, 31) ? FLAG_N : 0) | (result ? 0 : FLAG_Z) | (carry ? FLAG_C : 0) | (overflow ? FLAG_V : 0);
}

static bool jump(u32 thread, u32 target)
{
	/* Thread zero has four delay slots, unlike the other threads. */

	thread_state* ts = &pmx.thread[thread];
	if (ts->jump_delay)
		return false;
	ts->jump_target = target;
	ts->jump_delay = thread ? 1 : 5;
	return true;
}

static bool send(u32 thread, u32 unit, u32 number, u32 value)
{

	switch (unit) {
	case 5 :

		if (number == thread)
			return jump(thread, value + 4);
		pmx.thread[number].pc = value + 4;
		poll_effect = true;
		pmx.thread[number].repeat = 0;
		if (!in_memory(value + 4))
			logerror("thread %u is sent to %08x, outside the chips memory: it does not run from there\n", number, value + 4);
		return true;
	case 6 :
		return queue_read(&pmx.thread[thread], value);
	default :
		reg(unit, number) = value;
		return true;
	}
}

static bool queue_read(thread_state* ts, u32 address)
{
	/* Capture the data now because the instruction may consume it later. */

	if (ts->read_count >= READ_QUEUE_SIZE)
		return false;
	const u32 low = pmx_read(address);
	const u32 high = pmx_read(address + 4);
	ts->reads[(ts->read_first + ts->read_count) % READ_QUEUE_SIZE] = ((UINT64)(high) << 32) | low;
	ts->read_count++;
	return true;
}

static u64 take_read(thread_state* ts)
{
	const u64 data = ts->reads[ts->read_first];
	ts->read_first = (ts->read_first + 1) % READ_QUEUE_SIZE;
	ts->read_count--;
	return data;
}

static int runnable_thread(void)
{
	if (!pmx.in_reset) {

		for (int thread = THREADS - 1; thread >= 0; thread--) {
			if (pmx.thread_enable[thread] && (pmx.thread[thread].hold == HOLD_NONE) && in_memory(pmx.thread[thread].pc))
				return thread;
		}
	}
	return -1;
}

static int pmx_execute(int cycles)
{
	pmx.icount = cycles;
	/* other CPUs and timers run only between timeslices */
	poll_seen = false;
	do{
		const int thread = runnable_thread();
		if (thread < 0) {
			/* No ready thread: the clock continues while waiting for the GPU. */

			pmx.cycles += pmx.icount;
			pmx.icount = 0;
			break;
		}
		pmx.current = thread;
		step(thread);
		pmx.cycles++;
		pmx.icount--;
	} while (pmx.icount > 0);
	return cycles - pmx.icount;
}

static void step(u32 thread)
{
	thread_state* ts = &pmx.thread[thread];

	const u32 pc = ts->pc;
	const u32 op = pmx_read(fetch_address(pc));

	outcome result = UNKNOWN;
	switch (BITS(op, 28, 4)) {
	case 0 : case 1 : case 2 : case 3 : case 4 : case 5 : case 6 : case 9 :
		result = arithmetic(thread, op);
		break;

	case 8 :
		result = compare(ts, op);
		break;

	case 10 :
		switch (BITS(op, 24, 4)) {
		case 4 :
			result = move(thread, pc, op);
			break;
		case 5 :
			result = implicit(ts, op);
			break;
		case 14 :
			result = move64(ts, op);
			break;
		}
		break;

	case 11 : case 12 :
		if (BITS(op, 24, 8) == 0xbc)
			result = repeated_store(ts, pc, op);
		else
			result = memory(ts, op);
		break;

	case 14 :
		result = port(ts, op);
		break;

	case 15 :

		if ((op == 0xf1000000) || ((op & 0xff07ffff) == 0xf1000002))
			result = DONE;
		else if (!BITS(op, 24, 4))
			result = branch(thread, pc, op);
		break;
	}

	switch (result) {
	case DONE :

		if (ts->jump_delay == 1) {
			ts->pc = ts->jump_target;
			if (!thread && ts->pc == poll_pc)
				poll_reached();
			if (!in_memory(ts->pc))
				logerror("thread %u jumps from %08x to %08x, outside the chips memory: it does not run from there\n", thread, pc, ts->pc);
		} else {
			ts->pc += 4;
		}
		if (ts->jump_delay)
			ts->jump_delay--;
		break;

	case REPEAT :
		break;

	case WAIT_KICK :
		ts->hold = HOLD_KICK;
		break;

	case WAIT_FEED :
		ts->hold = HOLD_FEED;
		break;

	case UNKNOWN :
		ts->hold = HOLD_STOPPED;
		logerror("thread %u stopped at %08x: instruction %08x is not known\n", thread, pc, op);
		break;
	}
}

/**
 * Thread zero is back at the start of its polling loop. When the iteration
 * since the previous arrival in this timeslice changed nothing outside the
 * registers, the next ones read the same data and find no work, since the
 * host and the timers act only between timeslices: skip whole iterations,
 * advancing the cycles and the loop counter as if they had run. Stop before
 * the iteration that reaches the limit, because its periodic work, a
 * timestamp and a soft interrupt to the host, must happen at the same cycle.
 */
static void poll_reached(void)
{
	if (poll_seen && !poll_effect) {
		const u32 period = pmx.cycles - poll_cycles;
		/* keep one cycle for the instruction being executed */
		INT32 iterations = (pmx.icount - 1) / period;
		const INT32 before_limit = (INT32)(reg(2, poll_limit) - reg(2, poll_counter)) - 1;
		if (iterations > before_limit)
			iterations = before_limit;
		if (iterations > 0) {
			reg(2, poll_counter) += iterations;
			pmx.cycles += iterations * period;
			pmx.icount -= iterations * period;
		}
	}
	poll_seen = true;
	poll_effect = false;
	poll_cycles = pmx.cycles;
}

static outcome arithmetic(u32 thread, u32 op)
{

	thread_state* ts = &pmx.thread[thread];
	const u32 major = BITS(op, 28, 4);
	const u32 operation = (major == 9) ? 0 : major;
	const u32 unit = ((major == 9) ? 3 : 1) + BITS(op, 24);
	const bool flags = BITS(op, 27), conditional = BITS(op, 26), immediate = BITS(op, 25);
	const bool shift = operation >= 5;
	const u32 d = BITS(op, 19, 5), s1 = BITS(op, 14, 5), s2 = BITS(op, 9, 5);
	if (flags && ((major == 9) || conditional))
		return UNKNOWN;

	if (!conditional) {

		if (!has_register(unit, d))
			return UNKNOWN;
		u32 a, b;
		if (!immediate) {

			if ((op & 0x1fb) || !has_register(unit, s2))
				return UNKNOWN;
			if (BITS(op, 2)) {
				if (flags || shift)
					return UNKNOWN;
				reg(unit, d) = reg(unit, s2);
				return DONE;
			}
			if (!has_register(unit, s1) || (shift && (reg(unit, s2) > 31)))
				return UNKNOWN;
			a = reg(unit, s1);
			b = reg(unit, s2);
		} else if (shift) {

			if (BITS(op, 0, 9))
				return UNKNOWN;
			a = reg(unit, s1);
			b = s2;
		} else if (BITS(op, 2)) {

			if ((operation > 1) || flags)
				return UNKNOWN;
			reg(unit, d) = compute(operation, 0, operand16(op));
			return DONE;
		} else {
			a = reg(unit, d);
			b = operand16(op);
		}
		const u32 result = compute(operation, a, b);
		reg(unit, d) = result;
		if (flags)
			ts->flags = flags_after(operation, a, b, result, ts->flags);
		return DONE;
	}

	if (!has_register(unit, s1))
		return UNKNOWN;
	if (immediate && !shift && BITS(op, 5)) {

		const u32 to = BITS(op, 1, 4);
		if ((operation > 2) || !can_take(to, d))
			return UNKNOWN;
		return send(thread, to, d, compute(operation, reg(unit, s1), BITS(op, 6, 8))) ? DONE : UNKNOWN;
	}

	const u32 code = BITS(op, 1, 4);
	if (!condition_known(code))
		return UNKNOWN;
	const bool met = condition(code, ts->flags);
	if (immediate && shift) {

		const u32 to = BITS(op, 5, 4);
		if (!has_register(to, d))
			return UNKNOWN;
		if (met)
			reg(to, d) = compute(operation, reg(unit, s1), s2);
	} else if (immediate) {
		if (BITS(op, 0) || !has_register(unit, d))
			return UNKNOWN;
		if (met)
			reg(unit, d) = compute(operation, reg(unit, s1), BITS(op, 6, 8));
	} else {

		const u32 to = BITS(op, 5, 4);
		if (shift || BITS(op, 0) || !has_register(unit, s2) || !can_take(to, d))
			return UNKNOWN;
		if (met && !send(thread, to, d, compute(operation, reg(unit, s1), reg(unit, s2))))
			return UNKNOWN;
	}
	return DONE;
}

static outcome compare(thread_state* ts, u32 op)
{

	const u32 operation = BITS(op, 27) ? 2 : 1;
	const u32 unit = 1 + BITS(op, 24);
	const u32 d = BITS(op, 19, 5), s1 = BITS(op, 14, 5), s2 = BITS(op, 9, 5);
	u32 a, b;
	switch (BITS(op, 25, 2)) {
	case 0 :
		if (d || BITS(op, 0, 9))
			return UNKNOWN;
		a = reg(unit, s1);
		b = reg(unit, s2);
		break;

	case 1 :
		if (BITS(op, 2))
			return UNKNOWN;
		a = reg(unit, d);
		b = operand16(op);
		break;

	case 3 :
		if (d || BITS(op, 5) || BITS(op, 0) || !condition_known(BITS(op, 1, 4)))
			return UNKNOWN;
		if (!condition(BITS(op, 1, 4), ts->flags))
			return DONE;
		a = reg(unit, s1);
		b = BITS(op, 6, 8);
		break;

	default :
		return UNKNOWN;
	}
	ts->flags = flags_after(operation, a, b, compute(operation, a, b), ts->flags);
	return DONE;
}

static outcome branch(u32 thread, u32 pc, u32 op)
{
	const u32 code = BITS(op, 1, 4);
	if (BITS(op, 19, 5) || BITS(op, 0) || !condition_known(code))
		return UNKNOWN;

	if (condition(code, pmx.thread[thread].flags) && !jump(thread, jump_origin(thread, pc) + ((UINT32)(sign_extend(BITS(op, 5, 14), 14)) << 2)))
		return UNKNOWN;
	return DONE;
}

static outcome move(u32 thread, u32 pc, u32 op)
{
	thread_state* ts = &pmx.thread[thread];
	const u32 code = BITS(op, 1, 4);
	const u32 from = BITS(op, 5, 4), to = BITS(op, 10, 4);
	const u32 d = BITS(op, 19, 5), s1 = BITS(op, 14, 5);
	if (!condition_known(code))
		return UNKNOWN;

	if (BITS(op, 9)) {

		if (!has_register(from, s1))
			return UNKNOWN;
		if (to == 5) {
			if (d != thread)
				return UNKNOWN;
			if (condition(code, ts->flags)) {

				if (!jump(thread, reg(from, s1) + 4))
					return UNKNOWN;
				reg(from, s1) = jump_origin(thread, pc);
			}
		} else if (has_register(to, d)) {
			if (condition(code, ts->flags)) {
				u32 temp = reg(from, s1);
				reg(from, s1) = reg(to, d);
				reg(to, d) = temp;
			}
		} else {
			return UNKNOWN;
		}
		return DONE;
	}

	switch (from) {
	case 1 : case 2 : case 3 : case 4 :
		if (!has_register(from, s1))
			return UNKNOWN;
		break;
	case 6 :
		break;
	case 8 :
		if (s1 != 2)
			return UNKNOWN;
		break;
	case 10 :
		if ((s1 >= THREADS) && (s1 != 7))
			return UNKNOWN;
		break;
	case 11 :
		if (s1)
			return UNKNOWN;
		break;
	default :
		return UNKNOWN;
	}
	if (to && !can_take(to, d))
		return UNKNOWN;

	u32 value = 0;
	if (from == 6) {
		if (!ts->read_count)
			return UNKNOWN;
		value = (UINT32)(take_read(ts));
	}
	if (!condition(code, ts->flags))
		return DONE;

	switch (from) {
	case 6 :
		break;

	case 8 :
		value = ts->answer;
		break;

	case 10 :
	{

		thread_state* kicked = (s1 == 7) ? ts : &pmx.thread[s1];
		value = (kicked->kick_async ? 0x8000 : 0) | kicked->kick_count;
		if (s1 != 7) {
			if (!value)
				return WAIT_KICK;
			if (kicked->kick_count)
				kicked->kick_count--;
			kicked->kick_async = false;
		}
	}
	break;

	case 11 :
		value = pmx.cycles;
		break;

	default :
		value = reg(from, s1);
		break;
	}

	if (!to)
		pmx_write(reg(3 + BITS(d, 4), d & 15), value);
	else if (!send(thread, to, d, value))
		return UNKNOWN;
	return DONE;
}

static outcome implicit(thread_state* ts, u32 op)
{
	const u32 unit = BITS(op, 5, 4);
	const u32 s1 = BITS(op, 14, 5);
	const u32 code = BITS(op, 1, 4);
	if (BITS(op, 19, 5) || BITS(op, 9, 5) || BITS(op, 0) || !has_register(unit, s1) || !condition_known(code))
		return UNKNOWN;

	if (condition(code, ts->flags)) {

		const u32 command = reg(unit, s1);
		const offs_t number = BITS(command, 16, 10);
		if (BITS(command, 30, 2) == 1) {
			pvr250_core_implicit_w(number, (UINT16)(command));
			poll_effect = true;
		} else if (!BITS(command, 26, 6))
			ts->answer = (command & 0xffff0000) | pvr250_core_implicit_r(number);
		else
			return UNKNOWN;
	}
	return DONE;
}

static outcome move64(thread_state* ts, u32 op)
{

	const u32 d = BITS(op, 19, 5);
	u64 data;
	switch (BITS(op, 5, 4)) {
	case 6 :
		if (d || !ts->read_count)
			return UNKNOWN;
		data = take_read(ts);
		break;

	case 8 :
		if (d != 4)
			return UNKNOWN;
		data = pvr250_ta_status_r();
		break;

	default :
		return UNKNOWN;
	}
	reg(1, BITS(op, 14, 5)) = (UINT32)(data);
	reg(2, BITS(op, 9, 5)) = (UINT32)(data >> 32);
	return DONE;
}

static outcome memory(thread_state* ts, u32 op)
{

	const bool load = BITS(op, 28, 4) == 12;
	const u32 minor = BITS(op, 24, 4);
	const u32 bank = 3 + BITS(op, 18);
	const u32 unit = BITS(op, 1, 4);
	const u32 d = BITS(op, 19, 5);
	u32* pointer_ref = &reg(bank, BITS(op, 14, 4));

	if (!load && !(minor & 0xb)) {

		if (BITS(op, 13) || BITS(op, 6, 3) || !BITS(op, 5) || BITS(op, 0) || !has_register(unit, d))
			return UNKNOWN;
		const u32 address = (*pointer_ref) + reg(bank, BITS(op, 9, 4));
		pmx_write(address, reg(unit, d));
		if (BITS(op, 26))
			(*pointer_ref) = address;
		return DONE;
	}

	if (BITS(op, 6, 2) || !BITS(op, 5) || BITS(op, 0))
		return UNKNOWN;
	const u32 address = (*pointer_ref) + (BITS(op, 8, 6) << 2);
	if (load) {

		if (((minor & 0xb) != 2) || !has_register(unit, d) || !queue_read(ts, address))
			return UNKNOWN;
		if (BITS(op, 26))
			(*pointer_ref) = address;
		reg(unit, d) = (UINT32)(take_read(ts));
	} else if ((minor & 0xb) == 2) {

		if (unit == 6) {
			if (!ts->read_count)
				return UNKNOWN;
			pmx_write(address, (UINT32)(take_read(ts)));
		} else if (has_register(unit, d)) {
			pmx_write(address, reg(unit, d));
		} else {
			return UNKNOWN;
		}
		if (BITS(op, 26))
			(*pointer_ref) = address;
	} else if (minor == 7) {

		if ((unit != 6) || !ts->read_count)
			return UNKNOWN;
		const u64 data = take_read(ts);
		pmx_write(address, (UINT32)(data));
		pmx_write(address + 4, (UINT32)(data >> 32));
		(*pointer_ref) = address;
	} else {
		return UNKNOWN;
	}
	return DONE;
}

static outcome repeated_store(thread_state* ts, u32 pc, u32 op)
{
	if (BITS(op, 13) || (BITS(op, 0, 9) != 0x059))
		return UNKNOWN;

	if (!ts->repeat) {

		const u32 number = BITS(pmx_read(fetch_address(pc - 4)), 19, 5);
		for (u32 n = 0; n < 3; n++) {
			const u32 before = pmx_read(fetch_address(pc - 12 + (4 * n)));
			if (((before & 0xfff80004) != (0x82000000 | (number << 19))) || (operand16(before) != (n - 2)))
				return UNKNOWN;
		}
		const u32 count = reg(1, number) + 3;
		if (ts->jump_delay || ((INT32)(count) < 1))
			return UNKNOWN;
		ts->repeat = count;
	}

	const u32 bank = 3 + BITS(op, 18);
	u32* pointer_ref = &reg(bank, BITS(op, 14, 4));
	(*pointer_ref) += reg(bank, BITS(op, 9, 4));
	pmx_write((*pointer_ref), reg(2, BITS(op, 19, 5)));
	ts->repeat--;
	return ts->repeat ? REPEAT : DONE;
}

static outcome port(thread_state* ts, u32 op)
{
	const u32 d = BITS(op, 19, 5), s1 = BITS(op, 14, 5);
	switch (BITS(op, 24, 4)) {
	case 2 :
		if (BITS(op, 0, 14) == 0x0004) {

			pvr250_ta_instruction_w(((UINT64)(reg(4, s1 & 15)) << 32) | reg(3, d & 15));
			poll_effect = true;
		} else {

			if (BITS(op, 0, 3) || !BITS(op, 5) || !BITS(op, 4))
				return UNKNOWN;
			const u32 value = BITS(op, 3) ? reg(1, d) : reg(3, d & 15);
			switch (BITS(op, 6, 8)) {
			case 0x64 :
				pmx_write(value, pmx.latch);
				break;
			case 0x65 :
				pmx.latch = value;
				break;
			default :
				return UNKNOWN;
			}
		}
		return DONE;

	case 4 :

		if (BITS(op, 0, 14) != 0x000b)
			return UNKNOWN;
		if (pvr250_dac_busy_r())
			return WAIT_FEED;
		if (!ts->read_count)
			return UNKNOWN;
		pvr250_dac_feed_w(take_read(ts));
		poll_effect = true;
		return queue_read(ts, reg(3 + BITS(d, 4), d & 15)) ? DONE : UNKNOWN;

	default :
		return UNKNOWN;
	}
}

static void pmx1_reset(void)
{
	memset(pmx.reg, 0, sizeof(pmx.reg));
	memset(pmx.thread, 0, sizeof(pmx.thread));
	memset(pmx.thread_enable, 0, sizeof(pmx.thread_enable));
	pmx.current = 0;
	pmx.cycles = 0;
	pmx.latch = 0;
	pmx.reset_vector = 0x0403fff8;
	pmx.fb_offset = 0;
	pmx.in_reset = true;
}

/**
 * Register the state
 */
static void pmx1_state_save_register(int index)
{
	int i;

	state_save_register_item("pmx1", index, pmx.reset_vector);
	state_save_register_item("pmx1", index, pmx.fb_offset);
	state_save_register_item_array("pmx1", index, pmx.reg);
	for (i = 0; i < 4; ++i) {
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].pc);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].jump_target);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].jump_delay);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].repeat);
		state_save_register_item_array("pmx1", index * 4 + i, pmx.thread[i].reads);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].read_first);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].read_count);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].kick_count);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].answer);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].flags);
		state_save_register_item("pmx1", index * 4 + i, pmx.thread[i].hold);
	}
	state_save_register_item("pmx1", index, pmx.latch);
	state_save_register_item("pmx1", index, pmx.cycles);
	state_save_register_item("pmx1", index, pmx.current);
	state_save_register_memory("pmx1", index, "pmx.in_reset", &pmx.in_reset, sizeof(pmx.in_reset), 1);
	state_save_register_memory("pmx1", index, "pmx.thread_enable", pmx.thread_enable, 1, sizeof(pmx.thread_enable));
	for (i = 0; i < THREADS; ++i)
		state_save_register_item_pointer("pmx1", index * THREADS + i, ((UINT8*)&pmx.thread[i].kick_async), 1);
}

static void pmx_init(int index, int clock, const void* config, int (*irqcallback)(int))
{
	pmx1_reset();

	pmx1_state_save_register(index);
}

static void pmx_reset(void)
{
	pmx1_reset();
}

static void pmx_get_context(void* dst)
{
	if (dst)
		memcpy(dst, &pmx, sizeof(pmx));
}

static void pmx_set_context(void* src)
{
	if (src)
		memcpy(&pmx, src, sizeof(pmx));
}

static void pmx_set_info(UINT32 state, union cpuinfo* info)
{
	if (state == CPUINFO_INT_PC)
		pmx.thread[pmx.current].pc = info->i;
}

static unsigned pmx_disassemble(char* buffer, offs_t pc)
{
	sprintf(buffer, "%08X", pmx_read(pc));
	return 4;
}

void pmx1_get_info(UINT32 state, union cpuinfo* info)
{
	switch (state) {
	case CPUINFO_INT_CONTEXT_SIZE : info->i = sizeof(pmx); break;
	case CPUINFO_INT_INPUT_LINES : info->i = 0; break;
	case CPUINFO_INT_DEFAULT_IRQ_VECTOR : info->i = 0; break;
	case CPUINFO_INT_ENDIANNESS : info->i = CPU_IS_LE; break;
	case CPUINFO_INT_CLOCK_DIVIDER : info->i = 1; break;
	case CPUINFO_INT_MIN_INSTRUCTION_BYTES :
	case CPUINFO_INT_MAX_INSTRUCTION_BYTES : info->i = 4; break;
	case CPUINFO_INT_MIN_CYCLES :
	case CPUINFO_INT_MAX_CYCLES : info->i = 1; break;
	case CPUINFO_INT_DATABUS_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 32; break;
	case CPUINFO_INT_ADDRBUS_WIDTH + ADDRESS_SPACE_PROGRAM : info->i = 32; break;
	case CPUINFO_INT_ADDRBUS_SHIFT + ADDRESS_SPACE_PROGRAM : info->i = 0; break;
	case CPUINFO_INT_PC :
	case CPUINFO_INT_PREVIOUSPC : info->i = fetch_address(pmx.thread[pmx.current].pc); break;
	case CPUINFO_PTR_SET_INFO : info->setinfo = pmx_set_info; break;
	case CPUINFO_PTR_GET_CONTEXT : info->getcontext = pmx_get_context; break;
	case CPUINFO_PTR_SET_CONTEXT : info->setcontext = pmx_set_context; break;
	case CPUINFO_PTR_INIT : info->init = pmx_init; break;
	case CPUINFO_PTR_RESET : info->reset = pmx_reset; break;
	case CPUINFO_PTR_EXECUTE : info->execute = pmx_execute; break;
	case CPUINFO_PTR_DISASSEMBLE : info->disassemble = pmx_disassemble; break;
	case CPUINFO_PTR_INSTRUCTION_COUNTER : info->icount = &pmx.icount; break;
	case CPUINFO_STR_NAME : strcpy(info->s = cpuintrf_temp_str(), "PMX1"); break;
	case CPUINFO_STR_CORE_FAMILY : strcpy(info->s = cpuintrf_temp_str(), "VideoLogic PMX1"); break;
	case CPUINFO_STR_CORE_VERSION : strcpy(info->s = cpuintrf_temp_str(), "1.0"); break;
	case CPUINFO_STR_CORE_FILE : strcpy(info->s = cpuintrf_temp_str(), __FILE__); break;
	case CPUINFO_STR_CORE_CREDITS : strcpy(info->s = cpuintrf_temp_str(), "Peter Wilhelmsen"); break;
	case CPUINFO_STR_FLAGS : strcpy(info->s = cpuintrf_temp_str(), ""); break;
	default : break;
	}
}

