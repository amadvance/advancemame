// license:BSD-3-Clause
// copyright-holders:R. Belmont
/*
 * Implementation of Hitachi H8/3002 on-board MCU functions.
 *
 * Original by The_Author & DynaChicken for the ZiNc emulator.
 *
 * Rewritten for MAME to use MAME timers and other facilities by R. Belmont
 */

/**
 * Differences from MAME:
 *
 * - This is the old H8/3002 core, not the current MAME H8 core. It also
 *   provides a reduced H8/3007 used by the Amuzy games: the 16-bit timer
 *   with compare match, the I/O ports, the interrupt controller and SCI
 *   transmitters that complete at once. The other H8/3007 peripherals
 *   only hold their register values.
 */

#include "debugger.h"
#include "h83002.h"
#include "h8priv.h"

#define H8_REG_START (0x00ffff10)

/* timer registers */
#define TSTR (0x60)
#define TIER0 (0x66)
#define TIER1 (0x70)
#define TIER2 (0x7a)
#define TIER3 (0x84)
#define TIER4 (0x94)
#define TSR0 (0x67)
#define TSR1 (0x71)
#define TSR2 (0x7b)
#define TSR3 (0x85)
#define TSR4 (0x95)
#define TCR0 (0x64)
#define TCR1 (0x6e)
#define TCR2 (0x78)
#define TCR3 (0x82)
#define TCR4 (0x92)

static void h8itu_timer_0_cb(int num)
{
	cpuintrf_push_context(num);
	timer_adjust(h8.timer[0], TIME_NEVER, 0, 0);
	h8.h8TCNT0 = 0;
	h8.per_regs[TSR0] |= 4;
	/* interrupt on overflow ? */
	if (h8.per_regs[TIER0] & 4) {
		h8_3002_InterruptRequest(26);
	}
	cpuintrf_pop_context();
}

static void h8itu_timer_1_cb(int num)
{
	cpuintrf_push_context(num);
	timer_adjust(h8.timer[1], TIME_NEVER, 0, 0);
	h8.h8TCNT1 = 0;
	h8.per_regs[TSR1] |= 4;
	/* interrupt on overflow ? */
	if (h8.per_regs[TIER1] & 4) {
		h8_3002_InterruptRequest(30);
	}
	cpuintrf_pop_context();
}

static void h8itu_timer_2_cb(int num)
{
	cpuintrf_push_context(num);
	timer_adjust(h8.timer[2], TIME_NEVER, 0, 0);
	h8.h8TCNT2 = 0;
	h8.per_regs[TSR2] |= 4;
	/* interrupt on overflow ? */
	if (h8.per_regs[TIER2] & 4) {
		h8_3002_InterruptRequest(34);
	}
	cpuintrf_pop_context();
}

static void h8itu_timer_3_cb(int num)
{
	cpuintrf_push_context(num);
	timer_adjust(h8.timer[3], TIME_NEVER, 0, 0);
	h8.h8TCNT3 = 0;
	h8.per_regs[TSR3] |= 4;
	/* interrupt on overflow ? */
	if (h8.per_regs[TIER3] & 4) {
		h8_3002_InterruptRequest(38);
	}
	cpuintrf_pop_context();
}

static void h8itu_timer_4_cb(int num)
{
	cpuintrf_push_context(num);
	timer_adjust(h8.timer[4], TIME_NEVER, 0, 0);
	h8.h8TCNT4 = 0;
	h8.per_regs[TSR4] |= 4;
	/* interrupt on overflow ? */
	if (h8.per_regs[TIER4] & 4) {
		h8_3002_InterruptRequest(42);
	}
	cpuintrf_pop_context();
}

static void h8_itu_refresh_timer(int tnum)
{
	int ourTCR = 0;
	UINT16 ourTVAL = 0;
	double time;
	static double tscales[4] = { 1.0, 2.0, 4.0, 8.0 };

	switch (tnum) {
	case 0 :
		ourTCR = h8.per_regs[TCR0];
		ourTVAL = h8.h8TCNT0;
		break;
	case 1 :
		ourTCR = h8.per_regs[TCR1];
		ourTVAL = h8.h8TCNT1;
		break;
	case 2 :
		ourTCR = h8.per_regs[TCR2];
		ourTVAL = h8.h8TCNT2;
		break;
	case 3 :
		ourTCR = h8.per_regs[TCR3];
		ourTVAL = h8.h8TCNT3;
		break;
	case 4 :
		ourTCR = h8.per_regs[TCR4];
		ourTVAL = h8.h8TCNT4;
		break;
	}

	time = (double)TIME_TO_CYCLES(h8.cpu_number, 1) / tscales[ourTCR & 3];
	time /= ((double)65536.0 - (double)ourTVAL);

	if (ourTCR & 4) {
		logerror("H8/3002: Timer %d is using an external clock.  Unsupported!\n", tnum);
	}

	timer_adjust(h8.timer[tnum], TIME_IN_HZ(time), h8.cpu_number, 0);
}

static void h8_itu_sync_timers(int tnum)
{
	int ourTCR = 0;
	double time, cur;
	static double tscales[4] = { 1.0, 2.0, 4.0, 8.0 };

	switch (tnum) {
	case 0 :
		ourTCR = h8.per_regs[TCR0];
		break;
	case 1 :
		ourTCR = h8.per_regs[TCR1];
		break;
	case 2 :
		ourTCR = h8.per_regs[TCR2];
		break;
	case 3 :
		ourTCR = h8.per_regs[TCR3];
		break;
	case 4 :
		ourTCR = h8.per_regs[TCR4];
		break;
	}

	/* get the time per unit */
	time = (double)TIME_TO_CYCLES(h8.cpu_number, 1) / tscales[ourTCR & 3];
	time = 1.0 / time;

	cur = timer_timeelapsed(h8.timer[tnum]);

	cur /= time;

	switch (tnum) {
	case 0 :
		h8.h8TCNT0 = (UINT16)cur;
		break;
	case 1 :
		h8.h8TCNT1 = (UINT16)cur;
		break;
	case 2 :
		h8.h8TCNT2 = (UINT16)cur;
		break;
	case 3 :
		h8.h8TCNT3 = (UINT16)cur;
		break;
	case 4 :
		h8.h8TCNT4 = (UINT16)cur;
		break;
	}
}

UINT8 h8_itu_read8(UINT8 reg)
{
	UINT8 val;

	switch (reg) {
	case 0x60 :
		val = h8.h8TSTR;
		break;
	case 0x68 :
		h8_itu_sync_timers(0);
		val = h8.h8TCNT0 >> 8;
		break;
	case 0x69 :
		h8_itu_sync_timers(0);
		val = h8.h8TCNT0 & 0xff;
		break;
	case 0x72 :
		h8_itu_sync_timers(1);
		val = h8.h8TCNT1 >> 8;
		break;
	case 0x73 :
		h8_itu_sync_timers(1);
		val = h8.h8TCNT1 & 0xff;
		break;
	case 0x7c :
		h8_itu_sync_timers(2);
		val = h8.h8TCNT2 >> 8;
		break;
	case 0x7d :
		h8_itu_sync_timers(2);
		val = h8.h8TCNT2 & 0xff;
		break;
	case 0x86 :
		h8_itu_sync_timers(3);
		val = h8.h8TCNT3 >> 8;
		break;
	case 0x87 :
		h8_itu_sync_timers(3);
		val = h8.h8TCNT3 & 0xff;
		break;
	default :
		val = h8.per_regs[reg];
		break;
	}

	return val;
}

void h8_itu_write8(UINT8 reg, UINT8 val)
{
	h8.per_regs[reg] = val;
	switch (reg) {
	case 0x60 :
		if ((val & 1) && !(h8.h8TSTR & 1)) {
			h8_itu_refresh_timer(0);
		}
		if ((val & 2) && !(h8.h8TSTR & 2)) {
			h8_itu_refresh_timer(1);
		}
		if ((val & 4) && !(h8.h8TSTR & 4)) {
			h8_itu_refresh_timer(2);
		}
		if ((val & 8) && !(h8.h8TSTR & 8)) {
			h8_itu_refresh_timer(3);
		}
		if ((val & 0x10) && !(h8.h8TSTR & 0x10)) {
			h8_itu_refresh_timer(4);
		}
		h8.h8TSTR = val;
		break;
	case 0x68 :
		h8.h8TCNT0 = (val << 8) | (h8.h8TCNT0 & 0xff);
		if (h8.h8TSTR & 1) {
			h8_itu_refresh_timer(0);
		}
		break;
	case 0x69 :
		h8.h8TCNT0 = (val) | (h8.h8TCNT0 & 0xff00);
		if (h8.h8TSTR & 1) {
			h8_itu_refresh_timer(0);
		}
		break;
	case 0x72 :
		h8.h8TCNT1 = (val << 8) | (h8.h8TCNT1 & 0xff);
		if (h8.h8TSTR & 2) {
			h8_itu_refresh_timer(1);
		}
		break;
	case 0x73 :
		h8.h8TCNT1 = (val) | (h8.h8TCNT1 & 0xff00);
		if (h8.h8TSTR & 2) {
			h8_itu_refresh_timer(1);
		}
		break;
	case 0x7c :
		h8.h8TCNT2 = (val << 8) | (h8.h8TCNT2 & 0xff);
		if (h8.h8TSTR & 4) {
			h8_itu_refresh_timer(2);
		}
		break;
	case 0x7d :
		h8.h8TCNT2 = (val) | (h8.h8TCNT2 & 0xff00);
		if (h8.h8TSTR & 4) {
			h8_itu_refresh_timer(2);
		}
		break;
	case 0x86 :
		h8.h8TCNT3 = (val << 8) | (h8.h8TCNT3 & 0xff);
		if (h8.h8TSTR & 8) {
			h8_itu_refresh_timer(3);
		}
		break;
	case 0x87 :
		h8.h8TCNT3 = (val) | (h8.h8TCNT3 & 0xff00);
		if (h8.h8TSTR & 8) {
			h8_itu_refresh_timer(3);
		}
		break;
	case 0x96 :
		h8.h8TCNT4 = (val << 8) | (h8.h8TCNT4 & 0xff);
		if (h8.h8TSTR & 0x10) {
			h8_itu_refresh_timer(4);
		}
		break;
	case 0x97 :
		h8.h8TCNT4 = (val) | (h8.h8TCNT4 & 0xff00);
		if (h8.h8TSTR & 0x10) {
			h8_itu_refresh_timer(4);
		}
		break;
	default :
		val = 0;
		break;
	}
}

UINT8 h8_debugger_itu_read8(UINT8 reg)
{
	UINT8 val;
	val = 0;
	return val;
}

static void h8_adc_start(void)
{
	int channels = (h8.per_regs[0xe8] & 0x10) ? (h8.per_regs[0xe8] & 3) + 1 : 1;
	int cycles = (h8.per_regs[0xe8] & 8) ? 134 + 128 * (channels - 1) : 266 + 256 * (channels - 1);
	h8.per_regs[0xe8] |= 0x20;
	timer_adjust(h8.adc_timer, TIME_IN_CYCLES(cycles, h8.cpu_number), h8.cpu_number, 0);
}

void h8_3002_adc_trigger(void)
{
	if ((h8.per_regs[0xe9] & 0x80) && !(h8.per_regs[0xe8] & 0x20))
		h8_adc_start();
}

static void h8_adc_complete(int param)
{
	cpuintrf_push_context(param);
	h8.per_regs[0xe8] |= 0x80;
	if (!(h8.per_regs[0xe8] & 0x10)) h8.per_regs[0xe8] &= ~0x20;
	if (h8.per_regs[0xe8] & 0x40) h8_3002_InterruptRequest(60);
	if (h8.per_regs[0xe8] & 0x20) h8_adc_start();
	cpuintrf_pop_context();
}

UINT8 h8_register_read8(UINT32 address)
{
	UINT8 val;
	UINT8 reg;

	address &= 0xffffff;

	reg = address & 0xff;

	if (reg >= 0x60 && reg <= 0x9f) {
		return h8_itu_read8(reg);
	} else {
		switch (reg) {
		case 0xb4 : /* serial port A status */
			val = h8.per_regs[reg];
			val |= 0xc4; /* transmit finished, receive ready, no errors */
			break;
		case 0xb5 : /* serial port A receive */
			val = io_read_byte(H8_SERIAL_A);
			break;
		case 0xbc : /* serial port B status */
			val = h8.per_regs[reg];
			val |= 0xc4; /* transmit finished, receive ready, no errors */
			break;
		case 0xbd : /* serial port B receive */
			val = io_read_byte(H8_SERIAL_B);
			break;
		case 0xe0 :
			val = io_read_byte_8(H8_ADC_0_H);
			break;
		case 0xe1 :
			val = io_read_byte_8(H8_ADC_0_L);
			break;
		case 0xe2 :
			val = io_read_byte_8(H8_ADC_1_H);
			break;
		case 0xe3 :
			val = io_read_byte_8(H8_ADC_1_L);
			break;
		case 0xe4 :
			val = io_read_byte_8(H8_ADC_2_H);
			break;
		case 0xe5 :
			val = io_read_byte_8(H8_ADC_2_L);
			break;
		case 0xe6 :
			val = io_read_byte_8(H8_ADC_3_H);
			break;
		case 0xe7 :
			val = io_read_byte_8(H8_ADC_3_L);
			break;
		case 0xe8 : /* adc status */
			val = h8.per_regs[reg];
			break;
		case 0xc7 : /* port 4 data */
			val = io_read_byte_8(H8_PORT4);
			break;
		case 0xcb : /* port 6 data */
			val = io_read_byte_8(H8_PORT6);
			break;
		case 0xce : /* port 7 data */
			val = io_read_byte_8(H8_PORT7);
			break;
		case 0xcf : /* port 8 data */
			val = io_read_byte_8(H8_PORT8);
			break;
		case 0xd2 : /* port 9 data */
			val = io_read_byte_8(H8_PORT9);
			break;
		case 0xd3 : /* port a data */
			val = io_read_byte_8(H8_PORTA);
			break;
		case 0xd6 : /* port b data */
			val = io_read_byte_8(H8_PORTB);
			break;
		default :
			val = h8.per_regs[reg];
			break;
		}
	}

	return val;
}

void h8_register_write8(UINT32 address, UINT8 val)
{
	UINT8 reg;

	address &= 0xffffff;

	reg = address & 0xff;

	if (reg >= 0x60 && reg <= 0x9f) {
		h8_itu_write8(reg, val);
	}

	switch (reg) {
	case 0xb3 :
		io_write_byte(H8_SERIAL_A, val);
		break;
	case 0xbb :
		io_write_byte(H8_SERIAL_B, val);
		break;
	case 0xc7 :
		io_write_byte_8(H8_PORT4, val);
		break;
	case 0xcb : /* port 6 data */
		io_write_byte_8(H8_PORT6, val);
		break;
	case 0xce : /* port 7 data */
		io_write_byte_8(H8_PORT7, val);
		break;
	case 0xcf : /* port 8 data */
		io_write_byte_8(H8_PORT8, val);
		break;
	case 0xd2 : /* port 9 data */
		io_write_byte_8(H8_PORT9, val);
		break;
	case 0xd3 : /* port a data */
		io_write_byte_8(H8_PORTA, val);
		break;
	case 0xd6 : /* port b data */
		io_write_byte_8(H8_PORTB, val);
		break;
	}

	if (reg == 0xe8) {
		h8.per_regs[reg] = (h8.per_regs[reg] & val & 0x80) | (val & 0x7f);
		if (val & 0x20) h8_adc_start();
		else timer_adjust(h8.adc_timer, TIME_NEVER, 0, 0);
		return;
	}

	h8.per_regs[reg] = val;
}

void h8_itu_init(void)
{
	h8.timer[0] = timer_alloc(h8itu_timer_0_cb);
	h8.timer[1] = timer_alloc(h8itu_timer_1_cb);
	h8.timer[2] = timer_alloc(h8itu_timer_2_cb);
	h8.timer[3] = timer_alloc(h8itu_timer_3_cb);
	h8.timer[4] = timer_alloc(h8itu_timer_4_cb);
	h8.adc_timer = timer_alloc(h8_adc_complete);

	h8_itu_reset();

	h8.cpu_number = cpu_getactivecpu();
}

void h8_itu_reset(void)
{
	timer_adjust(h8.adc_timer, TIME_NEVER, 0, 0);
	h8.per_regs[0xe8] = 0;
	h8.per_regs[0xe9] = 0;
	/* stop all the timers */
	timer_adjust(h8.timer[0], TIME_NEVER, 0, 0);
	timer_adjust(h8.timer[1], TIME_NEVER, 0, 0);
	timer_adjust(h8.timer[2], TIME_NEVER, 0, 0);
	timer_adjust(h8.timer[3], TIME_NEVER, 0, 0);
	timer_adjust(h8.timer[4], TIME_NEVER, 0, 0);
}

/*
 * H8/3007 on-board peripherals: the 16-bit timer with compare match and
 * clear, the I/O ports, the interrupt controller registers and the SCI
 * transmitters, which complete every transfer at once since nothing is
 * connected to them. The 8-bit timers, the DMA controller and the A/D
 * converter only hold their register values.
 */

#define T16_TSTR (0x60)
#define T16_TISRA (0x64)
#define T16_TISRC (0x66)
#define T16_TCR(ch) (0x68 + (ch) * 8)

static void* h8_3007_t16_timer[3];
static UINT32 h8_3007_t16_target[3];

static double h8_3007_t16_rate(int ch)
{
	return (double)TIME_TO_CYCLES(h8.cpu_number, 1) / (1 << (h8.per_regs[T16_TCR(ch)] & 3));
}

static UINT16 h8_3007_t16_count(int ch)
{
	double elapsed;

	if (!(h8.per_regs[T16_TSTR] & (1 << ch)))
		return h8.t16_tcnt[ch];

	elapsed = timer_get_time() - h8.t16_start[ch];
	if (elapsed < 0)
		elapsed = 0;

	return h8.t16_tcnt[ch] + (UINT32)(elapsed * h8_3007_t16_rate(ch));
}

/* the counter value is saved before changing the clock, the counter or the start bit */
static void h8_3007_t16_sync(int ch)
{
	h8.t16_tcnt[ch] = h8_3007_t16_count(ch);
	h8.t16_start[ch] = timer_get_time();
}

/* schedule the next compare match or overflow, they are the only events that raise interrupts */
static void h8_3007_t16_schedule(int ch)
{
	UINT32 cnt;
	UINT32 dist;
	UINT32 d;
	int i;

	if (!(h8.per_regs[T16_TSTR] & (1 << ch))) {
		timer_adjust(h8_3007_t16_timer[ch], TIME_NEVER, ch, 0);
		return;
	}

	cnt = h8.t16_tcnt[ch];
	dist = 0x10000 - cnt;
	for (i = 0; i < 2; ++i) {
		d = (h8.t16_gr[ch][i] - cnt) & 0xffff;
		if (d != 0 && d < dist)
			dist = d;
	}

	h8_3007_t16_target[ch] = cnt + dist;
	timer_adjust(h8_3007_t16_timer[ch], dist / h8_3007_t16_rate(ch), ch, 0);
}

static void h8_3007_t16_cb(int ch)
{
	UINT32 target;
	UINT16 cnt;
	int clear;
	int i;

	cpuintrf_push_context(h8.cpu_number);

	target = h8_3007_t16_target[ch];
	cnt = target & 0xffff;
	clear = (h8.per_regs[T16_TCR(ch)] >> 5) & 3;

	if (target >= 0x10000) {
		h8.per_regs[T16_TISRC] |= 1 << ch;
		if (h8.per_regs[T16_TISRC] & (0x10 << ch))
			h8_3002_InterruptRequest(26 + ch * 4);
	}

	for (i = 0; i < 2; ++i) {
		if ((target & 0xffff) == h8.t16_gr[ch][i]) {
			h8.per_regs[T16_TISRA + i] |= 1 << ch;
			if (h8.per_regs[T16_TISRA + i] & (0x10 << ch))
				h8_3002_InterruptRequest(24 + ch * 4 + i);
			if (clear == i + 1)
				cnt = 0;
		}
	}

	h8.t16_tcnt[ch] = cnt;
	h8.t16_start[ch] = timer_get_time();
	h8_3007_t16_schedule(ch);

	cpuintrf_pop_context();
}

void h8_3007_itu_init(void)
{
	h8_3007_t16_timer[0] = timer_alloc(h8_3007_t16_cb);
	h8_3007_t16_timer[1] = timer_alloc(h8_3007_t16_cb);
	h8_3007_t16_timer[2] = timer_alloc(h8_3007_t16_cb);
}

void h8_3007_itu_reset(void)
{
	int ch;

	for (ch = 0; ch < 3; ++ch) {
		timer_adjust(h8_3007_t16_timer[ch], TIME_NEVER, ch, 0);
		h8.t16_tcnt[ch] = 0;
		h8.t16_gr[ch][0] = 0xffff;
		h8.t16_gr[ch][1] = 0xffff;
		h8.per_regs[T16_TCR(ch)] = 0;
	}
	h8.per_regs[T16_TSTR] = 0;
	h8.per_regs[T16_TISRA] = 0;
	h8.per_regs[T16_TISRA + 1] = 0;
	h8.per_regs[T16_TISRC] = 0;
}

UINT8 h8_3007_register_read8(UINT32 address)
{
	UINT8 reg;
	int ch;

	/* interrupt controller, bus controller and port direction registers */
	if ((address & 0xffff00) == 0xfee000)
		return h8.per_regs_ee[address & 0xff];

	reg = address & 0xff;

	if (reg >= 0x64 && reg <= 0x66)
		return h8.per_regs[reg] | 0x88;

	if (reg >= 0x68 && reg <= 0x7f) {
		ch = (reg - 0x68) >> 3;
		switch (reg & 7) {
		case 2 : return h8_3007_t16_count(ch) >> 8;
		case 3 : return h8_3007_t16_count(ch) & 0xff;
		case 4 : return h8.t16_gr[ch][0] >> 8;
		case 5 : return h8.t16_gr[ch][0] & 0xff;
		case 6 : return h8.t16_gr[ch][1] >> 8;
		case 7 : return h8.t16_gr[ch][1] & 0xff;
		}
	}

	switch (reg) {
	case 0xb4 : /* SCI status: transmit finished */
	case 0xbc :
	case 0xc4 :
		return h8.per_regs[reg] | 0x84;
	case 0xb5 : /* SCI receive */
	case 0xbd :
	case 0xc5 :
		return 0;
	case 0xd3 : return io_read_byte_8(H8_PORT4);
	case 0xd5 : return io_read_byte_8(H8_PORT6);
	case 0xd6 : return io_read_byte_8(H8_PORT7);
	case 0xd7 : return io_read_byte_8(H8_PORT8);
	case 0xd8 : return io_read_byte_8(H8_PORT9);
	case 0xd9 : return io_read_byte_8(H8_PORTA);
	case 0xda : return io_read_byte_8(H8_PORTB);
	}

	return h8.per_regs[reg];
}

void h8_3007_register_write8(UINT32 address, UINT8 val)
{
	UINT8 reg;
	UINT8 old;
	int ch;
	int sci;

	if ((address & 0xffff00) == 0xfee000) {
		reg = address & 0xff;
		h8.per_regs_ee[reg] = val;
		/* SYSCR and IPRA/IPRB are read by the core at the H8/3002 locations */
		if (reg == 0x12)
			h8.per_regs[0xf2] = val;
		else if (reg == 0x18 || reg == 0x19)
			h8.per_regs[0xf8 + reg - 0x18] = val;
		return;
	}

	reg = address & 0xff;

	if (reg == T16_TSTR) {
		for (ch = 0; ch < 3; ++ch)
			h8_3007_t16_sync(ch);
		h8.per_regs[reg] = val;
		for (ch = 0; ch < 3; ++ch)
			h8_3007_t16_schedule(ch);
		return;
	}

	if (reg >= 0x64 && reg <= 0x66) {
		/* the flags are only cleared by writing 0 */
		h8.per_regs[reg] = (val & 0x70) | (h8.per_regs[reg] & val & 0x07);
		return;
	}

	if (reg >= 0x68 && reg <= 0x7f) {
		ch = (reg - 0x68) >> 3;
		h8_3007_t16_sync(ch);
		switch (reg & 7) {
		case 2 : h8.t16_tcnt[ch] = (h8.t16_tcnt[ch] & 0x00ff) | (val << 8); break;
		case 3 : h8.t16_tcnt[ch] = (h8.t16_tcnt[ch] & 0xff00) | val; break;
		case 4 : h8.t16_gr[ch][0] = (h8.t16_gr[ch][0] & 0x00ff) | (val << 8); break;
		case 5 : h8.t16_gr[ch][0] = (h8.t16_gr[ch][0] & 0xff00) | val; break;
		case 6 : h8.t16_gr[ch][1] = (h8.t16_gr[ch][1] & 0x00ff) | (val << 8); break;
		case 7 : h8.t16_gr[ch][1] = (h8.t16_gr[ch][1] & 0xff00) | val; break;
		default : h8.per_regs[reg] = val; break;
		}
		h8_3007_t16_schedule(ch);
		return;
	}

	switch (reg) {
	case 0xb2 : /* SCI control */
	case 0xba :
	case 0xc2 :
		sci = (reg - 0xb2) >> 3;
		old = h8.per_regs[reg];
		h8.per_regs[reg] = val;
		/* the transmit data register is always empty */
		if ((val & 0x80) && !(old & 0x80))
			h8_3002_InterruptRequest(54 + sci * 4);
		if ((val & 0x04) && !(old & 0x04))
			h8_3002_InterruptRequest(55 + sci * 4);
		return;
	case 0xb3 : /* SCI transmit */
	case 0xbb :
	case 0xc3 :
		sci = (reg - 0xb3) >> 3;
		h8.per_regs[reg] = val;
		if (h8.per_regs[reg - 1] & 0x80)
			h8_3002_InterruptRequest(54 + sci * 4);
		if (h8.per_regs[reg - 1] & 0x04)
			h8_3002_InterruptRequest(55 + sci * 4);
		return;
	case 0xd3 : io_write_byte_8(H8_PORT4, val); break;
	case 0xd5 : io_write_byte_8(H8_PORT6, val); break;
	case 0xd6 : io_write_byte_8(H8_PORT7, val); break;
	case 0xd7 : io_write_byte_8(H8_PORT8, val); break;
	case 0xd8 : io_write_byte_8(H8_PORT9, val); break;
	case 0xd9 : io_write_byte_8(H8_PORTA, val); break;
	case 0xda : io_write_byte_8(H8_PORTB, val); break;
	}

	h8.per_regs[reg] = val;
}

