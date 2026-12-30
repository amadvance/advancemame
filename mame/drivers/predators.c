// license:BSD-3-Clause
// copyright-holders:Angelo Salese, David Haywood, Philip Bennett, Peter Wilhelmsen
/**
 * Williams The Predators (prototype)
 *
 * The main board uses an Am2910 and four 512-byte control PROMs to service
 * four raster/vector slave boards. The 68000 supplies a microprogram entry
 * address, coordinates, vector count and source address for each station.
 * The slave-board rasterizer is modelled with six-bit binary rate multipliers
 * fed by sine/cosine PROMs, drawing ROM vectors into packed 4bpp framebuffers.
 *
 * Known program bugs:
 * - The program attempts to store bonus-time adjustments at ROM addresses
 *   $0c9c/$0ca0/$0cac from $ca2a/$ca08/$ca4c. Settings persist in NVRAM but
 *   awards use fixed ROM values: minor 1:00, major 2:00 and time capsule 0:30.
 * - The time-addition helper at $8fbc adds BCD $40 with X still set after a
 *   seconds sum of 100 or more, adding an extra second (e.g. 0:59 + 0:55 = 1:55).
 */

/**
 * Differences from MAME:
 *
 * - The four screens are drawn side by side in a single bitmap.
 * - The microprogram runs at once when a station receives a command or swaps
 *   its page, instead of a timer for every microinstruction. The time of every
 *   microinstruction and drawing is accounted, the waits for the end of a
 *   drawing in the idle loop skip to its end time, and only the end of command
 *   interrupts reach the 68000 at the accounted time.
 * - Only the Am2910 instructions used by the microprogram (CONT, CJP and JMAP)
 *   are emulated.
 * - The MC6840 emulation is limited to the continuous mode with the internal
 *   clock, the only one programmed by the game.
 * - The page swap happens at the end of the frame.
 * - The CVSD gain is 0.35 instead of 0.8, because the older HC55516
 *   emulation is louder: the resulting levels match MAME.
 * - The right coin slots are not mapped, because only eight coin inputs are
 *   available.
 */

#include "driver.h"
#include "cpu/m6800/m6800.h"
#include "cpu/i8039/i8039.h"
#include "machine/6821pia.h"
#include "sound/dac.h"
#include "sound/hc55516.h"

#define PRED_MAIN_CLOCK 8000000
#define PRED_PTM_CLOCK (PRED_MAIN_CLOCK / 10)
#define PRED_TICK (1.0 / 4000000) /* estimated sequencer and slave clock */

#define PRED_VIS_X 48
#define PRED_VIS_Y 20
#define PRED_VIS_W 388
#define PRED_VIS_H 232

static UINT8 pred_reg0_trigger[4];
static UINT16 pred_reg1_xmax[4];
static UINT16 pred_reg2_xmin[4];
static UINT8 pred_reg3_blit_size[4];
static UINT16 pred_reg4_blit_src[4];
static UINT16 pred_xmin[4];
static UINT16 pred_xmax[4];
static UINT8 pred_vram_page[4];
static UINT8 pred_busy[4]; /* command pending for the sequencer */
static UINT8 pred_irq_busy[4]; /* command pending for the 68000 */
static UINT8 pred_swap[4];
static double pred_ready_time[4]; /* end time of the drawing in progress */
static UINT8 pred_screen_irq_mask;
static UINT16 pred_upc;
static mame_timer* pred_done_timer[4];
static UINT8* pred_vram;

static UINT8 pred_ptm_cr[3];
static UINT8 pred_ptm_msb;
static UINT16 pred_ptm_latch[3];
static UINT8 pred_ptm_flags;
static mame_timer* pred_ptm_timer[3];

static UINT8 pred_input_latch[9];
static UINT8 pred_input_pending[9];
static UINT8 pred_input_request;
static UINT8 pred_remote_packet[3][7];
static UINT8 pred_remote_pos[3];
static UINT8 pred_remote_idle[3];
static UINT8 pred_serial_mode;
static UINT8 pred_serial_command;
static UINT8 pred_serial_expect_mode;

static UINT8 pred_snd_irq[8];

static void pred_update_main_irqs(void)
{
	int s;

	for (s = 0; s < 4; ++s)
		cpunum_set_input_line(0, 2 + s, ((pred_screen_irq_mask >> s) & 1) && !pred_irq_busy[s] ? ASSERT_LINE : CLEAR_LINE);
}

static void pred_done(int s)
{
	pred_irq_busy[s] = 0;
	pred_update_main_irqs();
}

static void pred_write_pixel(int s, int x, int y, UINT8 pix)
{
	x -= 256;
	y -= 256;

	if (x < 0 || y < 0 || x >= 512 || y >= 256)
		return;

	/* both nibbles of the last byte are inside the clipping window */
	if ((x >> 1) >= pred_xmin[s] && (x >> 1) <= pred_xmax[s]) {
		UINT8* vram = pred_vram + s * 0x20000 + (pred_vram_page[s] ? 0x10000 : 0);
		int offs = (y * 512 + x) / 2;

		if (x & 1)
			vram[offs] = (vram[offs] & 0xf0) | pix;
		else
			vram[offs] = (vram[offs] & 0x0f) | (pix << 4);
	}
}

static void pred_draw_line(int s, int x, int y, int valctab, int valstab, int length, int color)
{
	/**
	 * The six magnitude bits drive binary rate multipliers. A 7497 emits
	 * pulses at counter values 0,2,4,... for B5, 1,5,9,... for B4, through
	 * to 31 for B0. All outputs are inactive at count 63.
	 * The counters start at zero for each vector; plot before stepping.
	 */
	int dx = (valctab & 0x80) ? -1 : 1;
	int dy = (valstab & 0x80) ? -1 : 1;
	int j, bit;

	for (j = 0; j < length; ++j) {
		pred_write_pixel(s, x, y, color);

		for (bit = 0; bit < 6; ++bit) {
			if ((j & ((2 << bit) - 1)) == (1 << bit) - 1) {
				if ((valctab >> (5 - bit)) & 1)
					x += dx;
				if ((valstab >> (5 - bit)) & 1)
					y += dy;
				break;
			}
		}
	}
}

static void pred_clear_vram(int s, double t)
{
	/**
	 * The 68000 routine at $1426e derives the clear origin from the clip
	 * minimum: X = $100 + 2*xmin. Clear from X to the clip maximum over all
	 * rows; the game always selects source zero (black).
	 */
	int first = pred_reg1_xmax[s] - 0x100;
	int last = pred_xmax[s] * 2 + 1;
	int bytes = 0;

	if (first < pred_xmin[s] * 2)
		first = pred_xmin[s] * 2;

	if (first <= last) {
		UINT8* vram = pred_vram + s * 0x20000 + (pred_vram_page[s] ? 0x10000 : 0);
		int y;

		bytes = (last / 2 - first / 2 + 1) * 256;
		for (y = 0; y < 256; ++y) {
			UINT8* dst = vram + y * 256;
			/* preserve the first pixel if the clear starts on an odd column */
			if (first & 1)
				dst[first / 2] &= 0xf0;
			memset(dst + (first + 1) / 2, 0, (last + 1) / 2 - (first + 1) / 2);
		}
	}

	pred_ready_time[s] = t + (bytes ? bytes : 1) * PRED_TICK;
}

static void pred_do_blit(int s, double t)
{
	const UINT8* blit = memory_region(REGION_USER1);
	const UINT8* sincos = memory_region(REGION_USER3) + s * 0x400;
	UINT16 source = pred_reg4_blit_src[s]++;
	UINT8 length = blit[source];
	int y = pred_reg2_xmin[s] + (INT8)blit[0x10000 + source];
	UINT8 angle = blit[0x20000 + source];
	int x = pred_reg1_xmax[s] + (INT8)blit[0x30000 + source];
	UINT8 color = (blit[0x40000 + (source >> 1)] >> ((source & 1) * 4)) & 0x0f;

	/**
	 * Each vector has signed offsets, an 8-bit angle, a clock count and a
	 * packed colour nibble. The length counts input clocks to the rate
	 * multipliers, rather than distinct pixels written to video RAM.
	 */
	pred_draw_line(s, x, y, sincos[angle], sincos[angle + 0x100], length, color);

	pred_ready_time[s] = t + (length + 1) * PRED_TICK;
}

static void pred_microcode_step(double now, double t)
{
	const UINT8* mc = memory_region(REGION_USER2) + pred_upc;
	UINT8 branch = mc[0x000];
	UINT8 control = mc[0x200];
	UINT8 select = mc[0x400];
	UINT8 sequence = mc[0x600];
	int s = select & 3;
	int condition = 1;

	/* U283[2:1] selects unconditional, vector count zero, or station unavailable */
	switch ((sequence >> 1) & 3) {
	case 1 :
		condition = !pred_reg3_blit_size[s];
		break;
	case 2 :
		condition = !pred_busy[s] || pred_ready_time[s] > t || pred_swap[s];
		break;
	}

	if (!(control & 0x01)) {
		/* the page swaps at the next vertical blank */
		pred_swap[s] = 1;
		pred_busy[s] = 1;
	}
	if (!(control & 0x02) && (sequence & 0x01)) {
		pred_xmax[s] = pred_reg1_xmax[s] & 0xff;
		pred_xmin[s] = pred_reg2_xmin[s] & 0xff;
	}
	if ((control & 0x40) && (select & 0x04) && (sequence & 0x01)) {
		if (control & 0x10)
			pred_do_blit(s, t);
		else
			pred_clear_vram(s, t);
	}
	if ((control & 0x80) && !(select & 0x08)) {
		pred_busy[s] = 0;
		timer_adjust(pred_done_timer[s], t - now, s, 0);
	}
	if ((select & 0x60) == 0x60 && pred_reg3_blit_size[s])
		--pred_reg3_blit_size[s];

	/* the microprogram uses only the CONT, JMAP and CJP instructions */
	switch (sequence >> 4) {
	case 2 :
		pred_upc = pred_reg0_trigger[s];
		break;
	case 3 :
		pred_upc = condition ? branch : pred_upc + 1;
		break;
	default :
		pred_upc = (pred_upc + 1) & 0x1ff;
		break;
	}
}

static void pred_sequencer_run(int param)
{
	double now = timer_get_time();
	double t = now;

	for (;;) {
		/**
		 * The idle loop at 5 polls the stations. When none has a command
		 * ready to service, continue at the end of the earliest drawing,
		 * or stop until the next command or page swap.
		 */
		if (pred_upc == 5) {
			double next = 0;
			int wait = 0;
			int s;

			for (s = 0; s < 4; ++s) {
				if (pred_busy[s] && !pred_swap[s]) {
					if (pred_ready_time[s] <= t)
						break;
					if (!wait || pred_ready_time[s] < next)
						next = pred_ready_time[s];
					wait = 1;
				}
			}

			if (s == 4) {
				if (!wait)
					break;
				t = next;
			}
		}

		pred_microcode_step(now, t);
		t += PRED_TICK;
	}
}

static WRITE16_HANDLER(pred_blit_param_w)
{
	int s = offset & 7;

	if (s > 3)
		return;

	switch ((offset & 0xf8) << 1) {
	case 0x40 :
		if (!(mem_mask & 0x00ff)) {
			pred_reg0_trigger[s] = data;
			pred_busy[s] = 1;
			pred_irq_busy[s] = 1;
			pred_update_main_irqs();
			/* run after the current timeslice, as the 68000 may still write the parameters */
			timer_set(TIME_NOW, 0, pred_sequencer_run);
		}
		break;
	case 0x50 :
		COMBINE_DATA(&pred_reg1_xmax[s]);
		break;
	case 0x60 :
		COMBINE_DATA(&pred_reg2_xmin[s]);
		break;
	case 0x70 :
		if (!(mem_mask & 0x00ff))
			pred_reg3_blit_size[s] = data;
		break;
	case 0x80 :
		COMBINE_DATA(&pred_reg4_blit_src[s]);
		break;
	}
}

static WRITE16_HANDLER(pred_blit_ctrl_w)
{
	if (!(mem_mask & 0xff00)) {
		pred_screen_irq_mask = (data >> 8) & 0xf;
		pred_update_main_irqs();
	}
}

static int pred_ptm_irq(void)
{
	int n;

	for (n = 0; n < 3; ++n)
		if (((pred_ptm_flags >> n) & 1) && (pred_ptm_cr[n] & 0x40))
			return 1;

	return 0;
}

static void pred_ptm_update_irq(void)
{
	cpunum_set_input_line(0, 1, pred_ptm_irq() ? ASSERT_LINE : CLEAR_LINE);
}

static double pred_ptm_period(int n)
{
	/* the timer 3 prescaler divides by 8 */
	int prescale = (n == 2 && (pred_ptm_cr[2] & 0x01)) ? 8 : 1;

	return TIME_IN_HZ(PRED_PTM_CLOCK) * (pred_ptm_latch[n] + 1) * prescale;
}

static void pred_ptm_start(int n)
{
	/* the internal reset of control register 1 holds all the timers */
	if (!(pred_ptm_cr[0] & 0x01) && (pred_ptm_cr[n] & 0x02)) {
		double period = pred_ptm_period(n);
		timer_adjust(pred_ptm_timer[n], period, n, period);
	} else {
		timer_adjust(pred_ptm_timer[n], TIME_NEVER, 0, 0);
	}
}

static void pred_ptm_timeout(int n)
{
	pred_ptm_flags |= 1 << n;
	pred_ptm_update_irq();
}

static READ16_HANDLER(pred_ptm_r)
{
	if (offset == 1)
		return pred_ptm_flags | (pred_ptm_irq() ? 0x80 : 0);

	if (offset >= 2) {
		/* the game reads the counter only to acknowledge the interrupt, and discards the value */
		pred_ptm_flags &= ~(1 << ((offset - 2) / 2));
		pred_ptm_update_irq();
	}

	return 0;
}

static WRITE16_HANDLER(pred_ptm_w)
{
	int n;

	if (mem_mask & 0x00ff)
		return;

	data &= 0xff;

	switch (offset) {
	case 0 :
		if (pred_ptm_cr[1] & 0x01) {
			pred_ptm_cr[0] = data;
			for (n = 0; n < 3; ++n)
				pred_ptm_start(n);
		} else {
			pred_ptm_cr[2] = data;
			pred_ptm_start(2);
		}
		break;
	case 1 :
		pred_ptm_cr[1] = data;
		pred_ptm_start(1);
		break;
	case 2 : case 4 : case 6 :
		pred_ptm_msb = data;
		break;
	case 3 : case 5 : case 7 :
		n = (offset - 3) / 2;
		pred_ptm_latch[n] = (pred_ptm_msb << 8) | data;
		pred_ptm_flags &= ~(1 << n);
		pred_ptm_update_irq();
		if (!(pred_ptm_cr[n] & 0x10))
			pred_ptm_start(n);
		break;
	}
}

/**
 * The SC ROM samples one local panel and receives three remote panels through
 * 8251-style registers. Seven bytes carry the low nibbles of joystick/buttons/
 * status, then their high nibbles, then a checksum. Each byte's high nibble is
 * its sequence number (0..6). The checksum makes the sum of all data nibbles zero.
 * No remote transmitter firmware is supplied, so only this packet interface is
 * modelled. The 8035 still executes the actual packet validation, local switch
 * debounce and event accumulation routines.
 */
static UINT8 pred_joystick_r(int player)
{
	/* the 68000 table at $354c decodes these to 6, 5, 4, 3, 2, 1, 0 */
	static const UINT8 translate49[7] = { 0x0, 0x1, 0x2, 0x7, 0xd, 0x9, 0x8 };

	return (translate49[readinputport(2 + player * 3) >> 4] << 4) | translate49[readinputport(1 + player * 3) >> 4];
}

static void pred_make_input_packet(int remote, UINT8* packet)
{
	UINT8 values[3];
	int sum = 0;
	int i;

	values[0] = pred_joystick_r(remote + 1);
	values[1] = readinputport(3 + (remote + 1) * 3);
	values[2] = 0;

	for (i = 0; i < 6; ++i) {
		UINT8 nibble = (values[i % 3] >> (i < 3 ? 0 : 4)) & 0x0f;
		packet[i] = (i << 4) | nibble;
		sum += nibble;
	}
	packet[6] = 0x60 | (-sum & 0x0f);
}

static UINT8 pred_serial_r(int n, int status)
{
	int enabled = (pred_serial_mode & 3) && (pred_serial_command & 0x04);
	UINT8 result;

	if (status) {
		int ready = enabled && !pred_remote_idle[n];
		pred_remote_idle[n] = 0;
		return 0x05 | (ready ? 0x02 : 0x00); /* TxRDY, TxEMPTY, RxRDY */
	}

	if (!enabled)
		return 0xff;

	if (!pred_remote_pos[n])
		pred_make_input_packet(n, pred_remote_packet[n]);

	result = pred_remote_packet[n][pred_remote_pos[n]];
	pred_remote_pos[n] = (pred_remote_pos[n] + 1) % 7;
	pred_remote_idle[n] = !pred_remote_pos[n];
	return result;
}

static READ8_HANDLER(pred_slave_io_r)
{
	switch (offset) {
	case 0x00 : case 0x01 :
		return pred_serial_r(2, offset & 1); /* Condor */
	case 0x04 : case 0x05 :
		return pred_serial_r(1, offset & 1); /* Eagle */
	case 0x08 : case 0x09 :
		return pred_serial_r(0, offset & 1); /* Falcon */
	case 0x0c :
		return readinputport(3) & 0x0f;
	}

	return 0xff;
}

static void pred_publish_input(int param)
{
	pred_input_pending[param & 0x0f] = param >> 4;

	/* commit all nine bytes together to avoid torn joystick/button pairs */
	if ((param & 0x0f) == 8) {
		memcpy(pred_input_latch, pred_input_pending, sizeof(pred_input_latch));
		pred_input_request = 0;
	}
}

static WRITE8_HANDLER(pred_slave_io_w)
{
	int i;

	if (offset <= 8) {
		timer_set(TIME_NOW, (data << 4) | offset, pred_publish_input);
	} else if (offset == 0x0c) {
		/* the receive error path sends the failing channel's RAM address */
		if (data >= 0x22 && data <= 0x2a && (data & 3) == 2)
			pred_remote_pos[(data - 0x22) / 4] = 0;
	} else if (offset == 0x0d) {
		/* broadcast USART control: reset, asynchronous 8N1 /16 mode, then enable receive/transmit */
		if (pred_serial_expect_mode) {
			pred_serial_mode = data;
			pred_serial_expect_mode = 0;
		} else if (data & 0x40) {
			pred_serial_expect_mode = 1;
			pred_serial_command = 0;
			for (i = 0; i < 3; ++i) {
				pred_remote_pos[i] = 0;
				pred_remote_idle[i] = 0;
			}
		} else {
			pred_serial_command = data;
		}
	}
}

static READ8_HANDLER(pred_slave_p1_r)
{
	return pred_joystick_r(0);
}

static READ8_HANDLER(pred_slave_p2_r)
{
	return readinputport(3) | 0x0f;
}

static READ8_HANDLER(pred_slave_t1_r)
{
	return pred_input_request;
}

static void pred_request_input(int param)
{
	pred_input_request = 1;
}

static READ16_HANDLER(pred_player_input_r)
{
	/* T1 allows the firmware to publish the next snapshot, the host reads the current one */
	timer_set(TIME_NOW, 0, pred_request_input);
	return pred_input_latch[offset];
}

static WRITE16_HANDLER(pred_sound_w)
{
	if (!(mem_mask & 0x00ff)) {
		pia_set_input_a(offset, data & 0xff);
		pia_set_input_ca1(offset, 0);
		pia_set_input_ca1(offset, 1);
	}
}

static void pred_snd_irq_update(int n, int line, int state)
{
	if (state)
		pred_snd_irq[n] |= 1 << line;
	else
		pred_snd_irq[n] &= ~(1 << line);

	cpunum_set_input_line(2 + n, M6808_IRQ_LINE, pred_snd_irq[n] ? ASSERT_LINE : CLEAR_LINE);
}

/* every sound board has its own PIA, DAC, CVSD and banks */
#define PRED_SOUND_BOARD(n, lo, hi) \
	static WRITE8_HANDLER(pred_dac_ ## n ## _w) \
	{ \
		DAC_data_w(n, data); \
	} \
	static WRITE8_HANDLER(pred_cvsd_clock_ ## n ## _w) \
	{ \
		hc55516_clock_w(n, data); \
	} \
	static WRITE8_HANDLER(pred_cvsd_digit_ ## n ## _w) \
	{ \
		hc55516_digit_w(n, data); \
	} \
	static void pred_irq_a_ ## n(int state) \
	{ \
		pred_snd_irq_update(n, 0, state); \
	} \
	static void pred_irq_b_ ## n(int state) \
	{ \
		pred_snd_irq_update(n, 1, state); \
	} \
	static WRITE8_HANDLER(pred_bank_ ## n ## _w) \
	{ \
		memory_set_bank(hi, data & 1); \
		memory_set_bank(lo, (data >> 1) & 1); \
	} \
	static ADDRESS_MAP_START(pred_sound_map_ ## n, ADDRESS_SPACE_PROGRAM, 8) \
		AM_RANGE(0x0000, 0x07ff) AM_RAM \
		AM_RANGE(0x1000, 0x1000) AM_WRITE(pred_bank_ ## n ## _w) \
		AM_RANGE(0x2000, 0x2003) AM_READWRITE(pia_ ## n ## _r, pia_ ## n ## _w) \
		AM_RANGE(0x8000, 0xbfff) AM_READ(MRA8_BANK ## lo) \
		AM_RANGE(0xc000, 0xffff) AM_READ(MRA8_BANK ## hi) \
	ADDRESS_MAP_END

PRED_SOUND_BOARD(0, 1, 2)
PRED_SOUND_BOARD(1, 3, 4)
PRED_SOUND_BOARD(2, 5, 6)
PRED_SOUND_BOARD(3, 7, 8)
PRED_SOUND_BOARD(4, 9, 10)
PRED_SOUND_BOARD(5, 11, 12)
PRED_SOUND_BOARD(6, 13, 14)
PRED_SOUND_BOARD(7, 15, 16)

#define PRED_PIA(n) { 0, 0, 0, 0, 0, 0, 0, pred_dac_ ## n ## _w, pred_cvsd_clock_ ## n ## _w, pred_cvsd_digit_ ## n ## _w, pred_irq_a_ ## n, pred_irq_b_ ## n }

static const pia6821_interface pred_pia_intf[8] = {
	PRED_PIA(0), PRED_PIA(1), PRED_PIA(2), PRED_PIA(3),
	PRED_PIA(4), PRED_PIA(5), PRED_PIA(6), PRED_PIA(7)
};

static ADDRESS_MAP_START(pred_main_map, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x01ffff) AM_ROM
	AM_RANGE(0x400000, 0x40000f) AM_READWRITE(pred_ptm_r, pred_ptm_w)
	AM_RANGE(0x600000, 0x6000ff) AM_WRITE(pred_blit_param_w)
	AM_RANGE(0x800000, 0x800001) AM_READ(input_port_0_word_r)
	AM_RANGE(0x800008, 0x800017) AM_READ(pred_player_input_r)
	AM_RANGE(0x800020, 0x80002f) AM_WRITE(pred_sound_w)
	AM_RANGE(0xa00000, 0xa00001) AM_WRITE(pred_blit_ctrl_w)
	AM_RANGE(0xc00000, 0xc003ff) AM_RAM AM_BASE(&generic_nvram16) AM_SIZE(&generic_nvram_size)
	AM_RANGE(0xfe0000, 0xffffff) AM_RAM
ADDRESS_MAP_END

static ADDRESS_MAP_START(pred_slave_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x0fff) AM_ROM
ADDRESS_MAP_END

static ADDRESS_MAP_START(pred_slave_io_map, ADDRESS_SPACE_IO, 8)
	AM_RANGE(0x00, 0xff) AM_READWRITE(pred_slave_io_r, pred_slave_io_w)
	AM_RANGE(I8039_p1, I8039_p1) AM_READWRITE(pred_slave_p1_r, MWA8_NOP)
	AM_RANGE(I8039_p2, I8039_p2) AM_READWRITE(pred_slave_p2_r, MWA8_NOP)
	AM_RANGE(I8039_t1, I8039_t1) AM_READ(pred_slave_t1_r)
ADDRESS_MAP_END

#define PRED_PLAYER(p, name, coin_left, coin_center) \
	PORT_START \
	PORT_BIT(0xff, 0x38, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0x6f) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_PLAYER(p) \
	PORT_START \
	PORT_BIT(0xff, 0x38, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0x6f) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_REVERSE PORT_PLAYER(p) \
	PORT_START \
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(p) PORT_NAME(name " Fire") \
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(p) PORT_NAME(name " Pod") \
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(p) PORT_NAME(name " Thrust") \
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNKNOWN) \
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_UNKNOWN) \
	PORT_BIT(0x20, IP_ACTIVE_HIGH, coin_center) PORT_NAME(name " Center Coin") \
	PORT_BIT(0x40, IP_ACTIVE_HIGH, coin_left) PORT_NAME(name " Left Coin") \
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_TILT) PORT_NAME(name " Slam")

INPUT_PORTS_START(predators)
	PORT_START
	PORT_DIPNAME(0x01, 0x00, "Audit 4 (Condor)")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x01, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x00, "Audit 3 (Eagle)")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x02, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x00, "Audit 2 (Falcon)")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x04, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x00, "Audit 1 (Hawk)")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x00, "MemLock")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x10, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x00, "HighScore")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x20, DEF_STR(On))
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SERVICE) PORT_NAME("Advance") PORT_CODE(KEYCODE_F2)
	PORT_DIPNAME(0x80, 0x80, "Auto Manual")
	PORT_DIPSETTING(0x00, DEF_STR(Off))
	PORT_DIPSETTING(0x80, DEF_STR(On))

	PRED_PLAYER(1, "Hawk", IPT_COIN1, IPT_COIN5)
	PRED_PLAYER(2, "Falcon", IPT_COIN2, IPT_COIN6)
	PRED_PLAYER(3, "Eagle", IPT_COIN3, IPT_COIN7)
	PRED_PLAYER(4, "Condor", IPT_COIN4, IPT_COIN8)
INPUT_PORTS_END

static PALETTE_INIT(predators)
{
	int s, i;

	for (s = 0; s < 4; ++s) {
		const UINT8* proms = color_prom + s * 0x40;

		for (i = 0; i < 32; ++i) {
			int g = 0x0e * ((proms[i] >> 0) & 1) + 0x1f * ((proms[i] >> 1) & 1) + 0x43 * ((proms[i] >> 2) & 1) + 0x8f * ((proms[i] >> 3) & 1);
			int r = 0x0e * ((proms[i] >> 4) & 1) + 0x1f * ((proms[i] >> 5) & 1) + 0x43 * ((proms[i] >> 6) & 1) + 0x8f * ((proms[i] >> 7) & 1);
			int b = 0x0e * ((proms[i + 0x20] >> 0) & 1) + 0x1f * ((proms[i + 0x20] >> 1) & 1) + 0x43 * ((proms[i + 0x20] >> 2) & 1) + 0x8f * ((proms[i + 0x20] >> 3) & 1);
			palette_set_color(s * 32 + i, r, g, b);
		}
	}
}

static VIDEO_START(predators)
{
	pred_vram = auto_malloc(4 * 0x20000);
	state_save_register_global_pointer(pred_vram, 4 * 0x20000);
	return 0;
}

static VIDEO_EOF(predators)
{
	int wake = 0;
	int s;

	for (s = 0; s < 4; ++s) {
		if (pred_swap[s]) {
			pred_vram_page[s] ^= 1;
			pred_swap[s] = 0;
			wake = 1;
		}
	}

	if (wake)
		pred_sequencer_run(0);
}

static VIDEO_UPDATE(predators)
{
	int s, x, y;

	for (s = 0; s < 4; ++s) {
		const UINT8* vram = pred_vram + s * 0x20000 + (pred_vram_page[s] ? 0 : 0x10000);
		/* the lower half of the colour PROMs is black, the visible pixels use the upper half */
		const pen_t* pens = Machine->pens + s * 32 + 16;
		/* ROT270 turns the vertical stack into a row, Hawk at the left */
		int ox = -PRED_VIS_X;
		int oy = s * PRED_VIS_H - PRED_VIS_Y;

		for (y = PRED_VIS_Y; y < PRED_VIS_Y + PRED_VIS_H; ++y) {
			const UINT8* src = vram + y * 256;
			UINT16* dst = (UINT16*)bitmap->line[y + oy] + ox;

			for (x = PRED_VIS_X; x < PRED_VIS_X + PRED_VIS_W; x += 2) {
				dst[x] = pens[src[x >> 1] >> 4];
				dst[x + 1] = pens[src[x >> 1] & 0x0f];
			}
		}
	}
}

static MACHINE_START(predators)
{
	UINT8* snd = memory_region(REGION_SOUND1);
	int n;

	for (n = 0; n < 8; ++n) {
		memory_configure_bank(1 + n * 2, 0, 2, snd + n * 0x10000, 0x4000);
		memory_configure_bank(2 + n * 2, 0, 2, snd + n * 0x10000 + 0x8000, 0x4000);
		pia_config(n, PIA_STANDARD_ORDERING, &pred_pia_intf[n]);
	}

	for (n = 0; n < 4; ++n)
		pred_done_timer[n] = timer_alloc(pred_done);
	for (n = 0; n < 3; ++n)
		pred_ptm_timer[n] = timer_alloc(pred_ptm_timeout);

	state_save_register_global_array(pred_reg0_trigger);
	state_save_register_global_array(pred_reg1_xmax);
	state_save_register_global_array(pred_reg2_xmin);
	state_save_register_global_array(pred_reg3_blit_size);
	state_save_register_global_array(pred_reg4_blit_src);
	state_save_register_global_array(pred_xmin);
	state_save_register_global_array(pred_xmax);
	state_save_register_global_array(pred_vram_page);
	state_save_register_global_array(pred_busy);
	state_save_register_global_array(pred_irq_busy);
	state_save_register_global_array(pred_swap);
	state_save_register_global_array(pred_ready_time);
	state_save_register_global(pred_screen_irq_mask);
	state_save_register_global(pred_upc);
	state_save_register_global_array(pred_ptm_cr);
	state_save_register_global(pred_ptm_msb);
	state_save_register_global_array(pred_ptm_latch);
	state_save_register_global(pred_ptm_flags);
	state_save_register_global_array(pred_input_latch);
	state_save_register_global_array(pred_input_pending);
	state_save_register_global(pred_input_request);
	state_save_register_global_2d_array(pred_remote_packet);
	state_save_register_global_array(pred_remote_pos);
	state_save_register_global_array(pred_remote_idle);
	state_save_register_global(pred_serial_mode);
	state_save_register_global(pred_serial_command);
	state_save_register_global(pred_serial_expect_mode);
	state_save_register_global_array(pred_snd_irq);

	timer_register_callback(pred_sequencer_run);
	timer_register_callback(pred_publish_input);
	timer_register_callback(pred_request_input);

	return 0;
}

static MACHINE_RESET(predators)
{
	int n;

	for (n = 0; n < 8; ++n) {
		memory_set_bank(1 + n * 2, 0);
		memory_set_bank(2 + n * 2, 1);
		pred_snd_irq[n] = 0;
	}
	pia_reset();

	for (n = 0; n < 4; ++n) {
		pred_reg0_trigger[n] = 0;
		pred_reg1_xmax[n] = 0;
		pred_reg2_xmin[n] = 0;
		pred_reg3_blit_size[n] = 0;
		pred_reg4_blit_src[n] = 0;
		pred_xmin[n] = 0;
		pred_xmax[n] = 0;
		pred_vram_page[n] = 0;
		pred_busy[n] = 0;
		pred_irq_busy[n] = 0;
		pred_swap[n] = 0;
		pred_ready_time[n] = 0;
		timer_adjust(pred_done_timer[n], TIME_NEVER, 0, 0);
	}
	memset(pred_vram, 0, 4 * 0x20000);

	pred_ptm_cr[0] = 0x01;
	pred_ptm_cr[1] = 0;
	pred_ptm_cr[2] = 0;
	pred_ptm_msb = 0;
	for (n = 0; n < 3; ++n) {
		pred_ptm_latch[n] = 0xffff;
		timer_adjust(pred_ptm_timer[n], TIME_NEVER, 0, 0);
	}
	pred_ptm_flags = 0;

	memset(pred_input_latch, 0, sizeof(pred_input_latch));
	memset(pred_input_pending, 0, sizeof(pred_input_pending));
	memset(pred_remote_packet, 0, sizeof(pred_remote_packet));
	memset(pred_remote_pos, 0, sizeof(pred_remote_pos));
	memset(pred_remote_idle, 0, sizeof(pred_remote_idle));
	pred_input_request = 1;
	pred_serial_mode = 0;
	pred_serial_command = 0;
	pred_serial_expect_mode = 1;

	pred_screen_irq_mask = 0;
	pred_upc = 0;
	timer_set(TIME_NOW, 0, pred_sequencer_run);
	pred_update_main_irqs();
	pred_ptm_update_irq();
}

#define PRED_SOUND_CPU(n) \
	MDRV_CPU_ADD(M6808, 4000000 / 4) \
	MDRV_CPU_PROGRAM_MAP(pred_sound_map_ ## n, 0)

#define PRED_SOUND_CHIPS \
	MDRV_SOUND_ADD(DAC, 0) \
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.1) \
	MDRV_SOUND_ADD(HC55516, 0) \
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.35)

static MACHINE_DRIVER_START(predators)
	MDRV_CPU_ADD(M68000, PRED_MAIN_CLOCK)
	MDRV_CPU_PROGRAM_MAP(pred_main_map, 0)

	MDRV_CPU_ADD(I8035, 2000000 / 15) /* estimated */
	MDRV_CPU_PROGRAM_MAP(pred_slave_map, 0)
	MDRV_CPU_IO_MAP(pred_slave_io_map, 0)

	PRED_SOUND_CPU(0)
	PRED_SOUND_CPU(1)
	PRED_SOUND_CPU(2)
	PRED_SOUND_CPU(3)
	PRED_SOUND_CPU(4)
	PRED_SOUND_CPU(5)
	PRED_SOUND_CPU(6)
	PRED_SOUND_CPU(7)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)

	MDRV_MACHINE_START(predators)
	MDRV_MACHINE_RESET(predators)
	MDRV_NVRAM_HANDLER(generic_0fill)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(PRED_VIS_W, PRED_VIS_H * 4)
	MDRV_VISIBLE_AREA(0, PRED_VIS_W - 1, 0, PRED_VIS_H * 4 - 1)
	MDRV_PALETTE_LENGTH(4 * 32)

	MDRV_PALETTE_INIT(predators)
	MDRV_VIDEO_START(predators)
	MDRV_VIDEO_EOF(predators)
	MDRV_VIDEO_UPDATE(predators)

	MDRV_SPEAKER_STANDARD_MONO("mono")
	PRED_SOUND_CHIPS
	PRED_SOUND_CHIPS
	PRED_SOUND_CHIPS
	PRED_SOUND_CHIPS
	PRED_SOUND_CHIPS
	PRED_SOUND_CHIPS
	PRED_SOUND_CHIPS
	PRED_SOUND_CHIPS
MACHINE_DRIVER_END

ROM_START(predtors)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD16_BYTE("u218.bin", 0x000000, 0x8000, CRC(5ed16dc8) SHA1(d50550d7d6e51c0c81972829f4d0a7e4cc20878d))
	ROM_LOAD16_BYTE("u219.bin", 0x000001, 0x8000, CRC(752c326b) SHA1(99afbc96c0984e0964937c753efcacf2ff2ade32))
	ROM_LOAD16_BYTE("u220.bin", 0x010000, 0x8000, CRC(e1371d17) SHA1(f7c3e9aeb35192d00d83c886a9bf8dc1ec2a5c15))
	ROM_LOAD16_BYTE("u237.bin", 0x010001, 0x8000, CRC(8714876b) SHA1(239ad5f28c45c2a2a995e5ed1712fd4da90bb9dc))

	ROM_REGION(0x1000, REGION_CPU2, 0)
	ROM_LOAD("io_slave", 0x0000, 0x1000, CRC(ccd186b0) SHA1(822602f5141e326df8ed18e0436a0ec585b5cb9e))

	/* vector length, y offset, angle, x offset and colour */
	ROM_REGION(0x48000, REGION_USER1, 0)
	ROM_LOAD("u201.bin", 0x00000, 0x8000, CRC(2ea40e11) SHA1(73512af40c6739c4061409ee12cf47b7b03b683f))
	ROM_LOAD("u203.bin", 0x08000, 0x8000, CRC(9982e4bd) SHA1(a2bbd9883e21bbf8e6d614d4e1ef60d66892236d))
	ROM_LOAD("u202.bin", 0x10000, 0x8000, CRC(8deefb05) SHA1(0c1fbf9e1e846dc9bc68a0f8ad505bdec9c08df5))
	ROM_LOAD("u204.bin", 0x18000, 0x8000, CRC(0a24750a) SHA1(b40237c0b5165ed7fa30c40bfd42711441c1b8c7))
	ROM_LOAD("u221.bin", 0x20000, 0x8000, CRC(ce8d42ed) SHA1(7bc014fdfe64c7648ce550e969b23c46aaabace0))
	ROM_LOAD("u223.bin", 0x28000, 0x8000, CRC(9b66c1ca) SHA1(d70464fc457671682711eb47523c595ece5cf488))
	ROM_LOAD("u222.bin", 0x30000, 0x8000, CRC(b795c4c2) SHA1(7a6528516f6e28670f25068a293a12f360dc78a1))
	ROM_LOAD("u224.bin", 0x38000, 0x8000, CRC(bdba0ed9) SHA1(066f3ee60c1922b6b5f75a9d6083eddf7b673c9b))
	ROM_LOAD("u240.bin", 0x40000, 0x8000, CRC(3828b6bc) SHA1(db985977f5d17b45f61c67e8f190581ddf8fee70))

	/* four byte-wide slices of the Am2910 microprogram */
	ROM_REGION(0x800, REGION_USER2, 0)
	ROM_LOAD("u280.bin", 0x0000, 0x200, CRC(835d733a) SHA1(2ea0fe5698a34206e8fc0166e2af4e066d864866))
	ROM_LOAD("u281.bin", 0x0200, 0x200, CRC(700b24c1) SHA1(790aa04717e86828974afaa2ac743f37afa11021))
	ROM_LOAD("u282.bin", 0x0400, 0x200, CRC(a5005f9a) SHA1(b33ccdc433d299fe3495f5fb2a5e604d8712881f))
	ROM_LOAD("u283.bin", 0x0600, 0x200, CRC(8368a869) SHA1(86b2562106d894b63a529ae11c6d7a27347d3654))

	/* eight sound boards, two for each player, all running the same program */
	ROM_REGION(0x80000, REGION_SOUND1, 0)
	ROM_LOAD("hawk_u84.bin", 0x00000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("hawk_u83.bin", 0x08000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))
	ROM_LOAD("hawk_u95.bin", 0x40000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("hawk_u96.bin", 0x48000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))
	ROM_LOAD("falcon_u84.bin", 0x10000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("falcon_u83.bin", 0x18000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))
	ROM_LOAD("falcon_u95.bin", 0x50000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("falcon_u96.bin", 0x58000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))
	ROM_LOAD("eagle_u84.bin", 0x20000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("eagle_u83.bin", 0x28000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))
	ROM_LOAD("eagle_u95.bin", 0x60000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("eagle_u96.bin", 0x68000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))
	ROM_LOAD("condor_u84.bin", 0x30000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("condor_u83.bin", 0x38000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))
	ROM_LOAD("condor_u95.bin", 0x70000, 0x8000, CRC(49bf0180) SHA1(40ea3049dd35dc9b306fc516c7b814be025cd39f))
	ROM_LOAD("condor_u96.bin", 0x78000, 0x8000, CRC(c34704ce) SHA1(853434087df664ed17e7043804fa9e961c5fe97f))

	/* colour PROMs of the four slave boards */
	ROM_REGION(0x100, REGION_PROMS, 0)
	ROM_LOAD("hawk_u77.bin", 0x0000, 0x020, CRC(c9bc35f1) SHA1(78e76cbe72157b775cd24f36e1814e312d56af30))
	ROM_LOAD("hawk_u78.bin", 0x0020, 0x020, CRC(3fb02480) SHA1(ace4eeb3a9b81d0890d2eb5c4e3cc2e874cfa88c))
	ROM_LOAD("falcon_u77.bin", 0x0040, 0x020, CRC(c9bc35f1) SHA1(78e76cbe72157b775cd24f36e1814e312d56af30))
	ROM_LOAD("falcon_u78.bin", 0x0060, 0x020, CRC(3fb02480) SHA1(ace4eeb3a9b81d0890d2eb5c4e3cc2e874cfa88c))
	ROM_LOAD("eagle_u77.bin", 0x0080, 0x020, CRC(c9bc35f1) SHA1(78e76cbe72157b775cd24f36e1814e312d56af30))
	ROM_LOAD("eagle_u78.bin", 0x00a0, 0x020, CRC(3fb02480) SHA1(ace4eeb3a9b81d0890d2eb5c4e3cc2e874cfa88c))
	ROM_LOAD("condor_u77.bin", 0x00c0, 0x020, CRC(c9bc35f1) SHA1(78e76cbe72157b775cd24f36e1814e312d56af30))
	ROM_LOAD("condor_u78.bin", 0x00e0, 0x020, CRC(3fb02480) SHA1(ace4eeb3a9b81d0890d2eb5c4e3cc2e874cfa88c))

	/* sine and cosine PROMs of the four slave boards */
	ROM_REGION(0x1000, REGION_USER3, 0)
	ROM_LOAD("hawk_u4.bin", 0x0000, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
	ROM_LOAD("hawk_u5.bin", 0x0200, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
	ROM_LOAD("falcon_u4.bin", 0x0400, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
	ROM_LOAD("falcon_u5.bin", 0x0600, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
	ROM_LOAD("eagle_u4.bin", 0x0800, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
	ROM_LOAD("eagle_u5.bin", 0x0a00, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
	ROM_LOAD("condor_u4.bin", 0x0c00, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
	ROM_LOAD("condor_u5.bin", 0x0e00, 0x200, CRC(f8aeaa23) SHA1(f1245705a65795be1c15423fda99b3cf2c09200a))
ROM_END

GAME(1986, predtors, 0, predators, predators, 0, ROT270, "Williams / Q Video System", "The Predators (prototype)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)

