// license:BSD-3-Clause
// copyright-holders:Ville Linde, Angelo Salese
/*
 * Konami Viper System
 *
 * Driver by Ville Linde
 *
 * Main board GM941-PWB:
 * - Motorola XPC8240 (603e core with PCI bridge, interrupt controller, timers
 *   and I2C) at 33.8688 MHz x 6
 * - 3dfx Voodoo 3 3500 with 8 MB
 * - CompactFlash card in a PCMCIA slot, with all the software of the game
 * - ST M48T58Y timekeeper RAM
 * - Dallas DS2430 1-Wire EEPROM, with an optional second one in a dongle
 * - ADC0838 for the analog controls
 * - PC16552 dual UART
 * - Konami 056879 and 056230 LANC for the network
 *
 * IRQs:
 * - IRQ0: vertical blank
 * - IRQ1: network
 * - IRQ2: UART
 * - IRQ3: sound
 * - IRQ4: Voodoo 3 user interrupt
 *
 * The timekeeper RAM contains the identification of the game and of the board,
 * with the serial number of the DS2430. Without the right content the games
 * stop with RTC BAD.
 */

/*
 * Differences from MAME:
 * - the PowerPC core, the Voodoo 3, the IDE and the sound use the AdvanceMAME
 *   implementations.
 * - the devices connected to the UART are emulated: the position sensor of
 *   Police 911, the punch pads of Mocap Boxing, the gloves of Boxing Mania, the
 *   sword sensor of Tsurugi, and the club sensor of Mocap Golf. They are controlled
 *   with standard sticks and buttons.
 * - the steering motor and the converter of the rifle answer to the self tests.
 * - the games that need it have a default content of the battery backed memory, with
 *   the calibration of the guns and the settings already done.
 * - the guns are always calibrated, and shooting at the border of the screen reloads.
 * - the two monitors of Mocap Golf are shown side by side, instead of alternating
 *   them in the same screen.
 * - the frames for the display inside the rifle of Silent Scope are shown in place of the
 *   main ones while a button, not existing in the real machine, is pressed.
 * - the loops of the games that only wait for an interrupt are skipped, for speed.
 * - ParaParaParadise 2nd Mix and Mahjong Fight Club are not included.
 */

#include "driver.h"
#include "cpu/powerpc/ppc.h"
#include "machine/ds2430a.h"
#include "machine/idectrl.h"
#include "machine/timekpr.h"
#include "memconv.h"
#include "osdgl.h"
#include "sound/custom.h"
#include "streams.h"
#include "vidhrdw/voodoo.h"

#include <math.h>

#define PCI_CLOCK 33868800
#define SDRAM_CLOCK (PCI_CLOCK * 3)
#define TIMER_CLOCK (SDRAM_CLOCK / 8)

/* 32.005 MHz pixel clock, 1288x428 total */
#define VIPER_LINE_TIME (1288 / 32005000.0)
#define VIPER_REFRESH_RATE (1 / (VIPER_LINE_TIME * 428))
#define VIPER_VBLANK_TIME (VIPER_LINE_TIME * (428 - 384))

#define SAMPLE_RATE 44100
#define SOUND_BLOCK 256
#define SOUND_RING 4096

enum {
	PORT_IN0, PORT_IN1, PORT_IN2, PORT_IN3, PORT_IN4, PORT_IN5, PORT_IN6, PORT_IN7,
	PORT_GUN0, PORT_GUN1, PORT_GUN2, PORT_GUN3,
	PORT_AN0, PORT_AN1, PORT_AN2, PORT_AN3,
	PORT_POSX, PORT_POSY,
	PORT_PUNCH,
	PORT_SWORDX, PORT_SWORDY, PORT_SWORDZ,
	PORT_SCOPE
};

/* interrupts of the MPC8240 */
enum {
	IRQ_VBLANK = 0,
	IRQ_LANC = 1,
	IRQ_UART = 2,
	IRQ_SOUND = 3,
	IRQ_VOODOO = 4,
	IRQ_I2C = 16,
	IRQ_GTIMER0 = 20,
	IRQ_COUNT = 24
};

struct epic_irq {
	UINT32 vector;
	int priority;
	int mask;
	int active;
	int pending;
};

static struct {
	struct epic_irq irq[IRQ_COUNT];
	int active_irq;
	UINT32 iack;
	UINT32 svr;
	UINT32 eicr;
	UINT32 pctpr;
	UINT32 timer_base[4];
	mame_timer* timer[4];
} epic;

enum {
	I2C_ADDRESS,
	I2C_DATA
};

static struct {
	UINT8 adr;
	UINT8 fdr;
	UINT8 dffsr;
	UINT8 cr;
	UINT8 sr;
	UINT8 addr_latch;
	int rw;
	int state;
	mame_timer* timer;
} i2c;

/* steering wheel moved by the force feedback motor */
enum {
	MOTOR_CHECK_NONE,
	MOTOR_CHECK_WAIT, /* the motor test of the boot is not yet started */
	MOTOR_CHECK_RUN,
	MOTOR_CHECK_ALWAYS
};

static struct {
	int check;
	UINT8 control;
	double position; /* from the center, in ADC units */
	double time;
} motor;

static struct uart_channel {
	UINT16 divisor;
	UINT8 ier;
	UINT8 fcr;
	UINT8 lcr;
	UINT8 mcr;
	UINT8 scr;
	UINT8 shift;
	UINT8 busy; /* the shift register is transmitting */
	UINT8 tx_empty; /* interrupt condition of the empty transmitter */
	UINT8 overrun;
	UINT8 tx_count;
	UINT8 rx_count;
	UINT8 tx[16];
	UINT8 rx[16];
	mame_timer* timer;
} uart[2];

static struct {
	UINT8 clock;
	UINT8 command;
	UINT8 value;
	int count;
	UINT8 motor; /* 2 bits for each punch pad, 0 to move and 1 for the direction */
	double position[4]; /* left top, left bottom, right top, right bottom */
	double time;
} pad;

static struct {
	int clock;
	int select;
	int data;
	int count;
	UINT8 command;
	UINT16 shift;
	UINT16 result;
} scope_adc;

/* stride of the frames for the display in the rifle of Silent Scope */
#define SCOPE_STRIDE 5

/* size of them */
#define SCOPE_WIDTH 320
#define SCOPE_HEIGHT 256

/* part drawn by the games, always with the same position */
static const rectangle scope_area = { 15, 270, 26, 249 };

/*
 * Position in the screen. It's a square, as the same scene is also drawn in a square of
 * the main monitor, in both cases with a circle around it.
 */
static const rectangle scope_position = { 64, 447, 0, 383 };

#define GLOVE_TIME 0.1
#define GLOVE_ACCELERATION 200

static struct {
	int last[2];
	int punch[2];
	double time[2];
} glove;

static UINT64* workram;

static UINT32 pci_addr;
static UINT32 pci_host_regs[64];
static UINT32 pci_voodoo_regs[64];

static int has_cf_card;
static int cf_card_ide;

static int unk_serial_bit_w;
static UINT16 unk_serial_cmd;
static UINT16 unk_serial_data;
static UINT16 unk_serial_data_r;
static UINT8 unk_serial_regs[0x80];

static UINT8 lanc_ram[0x2000];
static UINT8 lanc_status;
static UINT8 lanc_unk[2];
static int lanc_irq_enable;
static int lanc_irq_state;

static UINT32 sound_buffer_offset;
static int sound_irq_enabled;
static sound_stream* stream;
static INT16 sound_ring[SOUND_RING][2];
static UINT32 sound_in;
static UINT32 sound_out;
static INT16 sound_last[2];

static int has_dongle;
static int has_sensor; /* position sensor of the player */
static int has_pads; /* motorized punch pads */
static int has_gloves; /* accelerometers in the gloves */
static int has_scope; /* converter for the rifle of Silent Scope */
static int has_scope_clock; /* clock of the converter in the same register of the data */
static int has_sword; /* sensor of the sword */
static int has_golf; /* accelerometers in the grip */

/**
 * Number of updates for which the acceleration of the club of Mocap Golf is still
 * reported after it's back in the center.
 */
#define GOLF_HOLD 16

/* period of the accelerometers of the club of Mocap Golf */
#define GOLF_PERIOD 4000

/* active time of the accelerometers, 50% at rest, and with a change of 4% for each g */
#define GOLF_ACCELERATION(g) (GOLF_PERIOD / 2 + GOLF_PERIOD * (g) / 25)

static int golf_hold;

/**
 * Optical guns.
 *
 * The games compute the position in the screen as (x + offset_x) * scale / 256 and
 * y + offset_y, with the offsets of the calibration saved in the battery backed memory.
 */
static struct {
	int count;
	int scale;
	int offset_x[2];
	int offset_y[2];
} gun;
static int motor_check; /* initial state of the motor check */

/* Interrupt controller (EPIC) */

static void epic_update_interrupts(void)
{
	int best = -1;
	int priority = -1;
	int i;

	/* wait for the end of the current interrupt */
	if (epic.active_irq >= 0)
		return;

	for (i = IRQ_COUNT - 1; i >= 0; --i) {
		const struct epic_irq* irq = &epic.irq[i];
		if (irq->pending && !irq->mask && irq->priority > (int)epic.pctpr && irq->priority > priority) {
			best = i;
			priority = irq->priority;
		}
	}

	if (best >= 0) {
		epic.active_irq = best;
		epic.irq[best].pending = 0;
		epic.irq[best].active = 1;
		epic.iack = epic.irq[best].vector;
		cpunum_set_input_line(0, INPUT_LINE_IRQ0, ASSERT_LINE);
	} else
		cpunum_set_input_line(0, INPUT_LINE_IRQ0, CLEAR_LINE);
}

static void epic_interrupt(int irq)
{
	epic.irq[irq].pending = 1;
	epic_update_interrupts();
}

static void epic_timer_callback(int which)
{
	epic_interrupt(IRQ_GTIMER0 + which);
}

static UINT32 epic_vector_r(int which)
{
	const struct epic_irq* irq = &epic.irq[which];

	return (irq->mask ? 0x80000000 : 0) | (irq->active ? 0x40000000 : 0) | (irq->priority << 16) | irq->vector;
}

static void epic_vector_w(int which, UINT32 data)
{
	struct epic_irq* irq = &epic.irq[which];

	irq->mask = data >> 31;
	irq->priority = (data >> 16) & 0xf;
	irq->vector = data & 0xff;
	epic_update_interrupts();
}

static UINT32 epic_r(UINT32 reg)
{
	if (reg >= 0x41100 && reg < 0x41200) {
		int which = (reg >> 6) & 3;
		switch (reg & 0x3f) {
		case 0x10 : return epic.timer_base[which];
		case 0x20 : return epic_vector_r(IRQ_GTIMER0 + which);
		}
		return 0;
	}

	if (reg >= 0x50200 && reg < 0x50400)
		return (reg & 0x1f) == 0 ? epic_vector_r((reg - 0x50200) >> 5) : 0;

	switch (reg) {
	case 0x41030 : return epic.eicr;
	case 0x41080 : return 0x00010000; /* vendor identification */
	case 0x410e0 : return epic.svr;
	case 0x51020 : return epic_vector_r(IRQ_I2C);
	case 0x60080 : return epic.pctpr;
	case 0x600a0 : /* interrupt acknowledge */
		epic_update_interrupts();
		return epic.active_irq >= 0 ? epic.iack : epic.svr;
	}

	return 0;
}

static void epic_w(UINT32 reg, UINT32 data)
{
	if (reg >= 0x41100 && reg < 0x41200) {
		int which = (reg >> 6) & 3;
		switch (reg & 0x3f) {
		case 0x10 :
			epic.timer_base[which] = data;
			if ((data & 0x80000000) == 0 && data != 0) {
				double period = data / (double)TIMER_CLOCK;
				timer_adjust(epic.timer[which], period, which, period);
			} else
				timer_adjust(epic.timer[which], TIME_NEVER, which, 0);
			break;
		case 0x20 :
			epic_vector_w(IRQ_GTIMER0 + which, data);
			break;
		}
		return;
	}

	if (reg >= 0x50200 && reg < 0x50400) {
		if ((reg & 0x1f) == 0)
			epic_vector_w((reg - 0x50200) >> 5, data);
		return;
	}

	switch (reg) {
	case 0x41030 :
		epic.eicr = data;
		break;
	case 0x410e0 :
		epic.svr = data & 0xff;
		break;
	case 0x51020 :
		epic_vector_w(IRQ_I2C, data);
		break;
	case 0x60080 :
		epic.pctpr = data & 0xf;
		epic_update_interrupts();
		break;
	case 0x600b0 : /* end of interrupt */
		if (epic.active_irq >= 0)
			epic.irq[epic.active_irq].active = 0;
		epic.active_irq = -1;
		epic_update_interrupts();
		break;
	}
}

static void epic_reset(void)
{
	int i;

	memset(epic.irq, 0, sizeof(epic.irq));
	for (i = 0; i < IRQ_COUNT; ++i)
		epic.irq[i].mask = 1;
	for (i = 0; i < 4; ++i) {
		epic.timer_base[i] = 0x80000000;
		timer_adjust(epic.timer[i], TIME_NEVER, i, 0);
	}
	epic.active_irq = -1;
	epic.iack = 0;
	epic.svr = 0;
	epic.eicr = 0;
	epic.pctpr = 0xf;
	cpunum_set_input_line(0, INPUT_LINE_IRQ0, CLEAR_LINE);
}

/* Pads of Boxing Mania */

#define PAD_OPEN 0x20 /* positions of the two end stops */
#define PAD_FOLDED 0xe0
#define PAD_MOTOR_SPEED 384.0 /* units per second */
#define PAD_PUNCH_SPEED 3000.0

/**
 * Move the four punch pads, with their motors or with the punches of the player.
 *
 * The game opens and folds them, and it detects the punches from the speed of the
 * position when they are pushed back.
 */
static void pad_update(void)
{
	double now = timer_get_time();
	double elapsed = now - pad.time;
	int punch = readinputport(PORT_PUNCH);
	int i;

	for (i = 0; i < 4; ++i) {
		int control = (pad.motor >> (i * 2)) & 3;
		double move = 0;
		if ((punch >> i) & 1)
			move = PAD_PUNCH_SPEED;
		else if (control & 1)
			move = ((control >> 1) ^ (i < 2)) ? PAD_MOTOR_SPEED : -PAD_MOTOR_SPEED; /* the left ones are reversed */
		pad.position[i] += move * elapsed;
		pad.position[i] = MAX(PAD_OPEN, MIN(pad.position[i], PAD_FOLDED));
	}
	pad.time = now;
}

/**
 * ADC0838 of the pads, driven directly by the CPU.
 *
 * The bits are 7 for the clock, 6 for the chip select, and 5 for the data. After
 * the start there are 4 bits of command, one of delay, and 8 of result.
 */
static WRITE64_HANDLER(viper_pad_w)
{
	UINT8 value = data >> 56;

	if (mem_mask & U64(0xff00000000000000))
		return;

	if (value & 0x40)
		pad.count = 0;
	else if ((value & 0x80) && !(pad.clock & 0x80)) {
		if (pad.count < 5)
			pad.command = (pad.command << 1) | ((value >> 5) & 1);
		++pad.count;
		if (pad.count == 6) {
			/* in single ended mode, with the lower bit of the channel sent first */
			int channel = ((pad.command & 3) << 1) | ((pad.command >> 2) & 1);
			if (channel >= 4) {
				pad_update();
				pad.value = pad.position[(channel - 4) ^ 1];
			} else
				pad.value = 0x80; /* pads of the head */
		}
	}
	pad.clock = value;
}

static READ64_HANDLER(viper_pad_r)
{
	int bit = 14 - pad.count;

	return bit >= 0 && bit < 8 ? (UINT64)((pad.value >> bit) & 1) << 63 : 0;
}

/* Force feedback motor of the steering wheel */

#define MOTOR_BREAKAWAY 3 /* lowest torque that turns the wheel */
#define MOTOR_SPEED 60.0 /* ADC units per second for each torque step */
#define MOTOR_END 200 /* end stops of the wheel */

/**
 * Turn the wheel with the motor.
 *
 * Code One Dispatch checks it at every boot, turning the wheel to the two end
 * stops, and it doesn't start if the wheel doesn't move. After the check the
 * wheel is only the one of the player.
 */
static void motor_update(void)
{
	double now = timer_get_time();
	int torque = motor.control & 0xf;

	if ((motor.control & 0x80) && torque >= MOTOR_BREAKAWAY) {
		double move = (torque - MOTOR_BREAKAWAY + 1) * MOTOR_SPEED * (now - motor.time);
		motor.position += (motor.control & 0x10) ? move : -move;
		motor.position = MAX(-MOTOR_END, MIN(motor.position, MOTOR_END));
	}
	motor.time = now;
}

/**
 * ADC12138 with the position of the rifle of Silent Scope.
 *
 * The clock is the DTR output of the second channel of the UART, the data input
 * and the chip select are inverted. In Fortune Hunter also the clock is in the register
 * of the data, inverted, in place of the chip select, that is moved to the bit 6.
 */
static void scope_adc_clock(int clock)
{
	if (clock == scope_adc.clock)
		return;
	scope_adc.clock = clock;
	if (scope_adc.select)
		return;

	if (!clock) {
		scope_adc.shift <<= 1;
		return;
	}

	if (scope_adc.count < 8)
		scope_adc.command = (scope_adc.command << 1) | scope_adc.data;
	++scope_adc.count;
	/* single ended conversion, the other commands are for the calibration */
	if (scope_adc.count == 8 && (scope_adc.command & 0x8f) == 0x80) {
		int channel = ((scope_adc.command >> 3) & 6) | ((scope_adc.command >> 6) & 1);
		scope_adc.result = channel < 2 ? readinputport(PORT_GUN0 + channel) & 0xfff : 0;
	}
}

static void scope_adc_w(UINT8 value)
{
	int select = (value & (has_scope_clock ? 0x40 : 0x10)) == 0;

	scope_adc.data = (value & 0x20) == 0;
	if (scope_adc.select && !select) {
		/* the result of the previous conversion, 12 bits plus sign */
		scope_adc.shift = scope_adc.result;
		scope_adc.count = 0;
	}
	scope_adc.select = select;
	if (has_scope_clock)
		scope_adc_clock((value & 0x10) == 0);
}

static READ64_HANDLER(viper_scope_r)
{
	if (!has_scope)
		return 0;
	/* the bit 0 is the end of the conversion, that is always complete */
	return (UINT64)(0x01 | ((scope_adc.shift >> 10) & 0x04)) << 56;
}

static WRITE64_HANDLER(viper_motor_w)
{
	UINT8 value = data >> 56;

	if (mem_mask & U64(0xff00000000000000))
		return;

	if (has_scope) {
		scope_adc_w(value);
		return;
	}

	if (has_pads) {
		pad_update();
		pad.motor = value;
		return;
	}

	if (motor.check == MOTOR_CHECK_NONE)
		return;

	motor_update();
	motor.control = value;
	if (motor.check == MOTOR_CHECK_ALWAYS)
		return;
	if (value & 0x80)
		motor.check = MOTOR_CHECK_RUN;
	else if (motor.check == MOTOR_CHECK_RUN)
		motor.check = MOTOR_CHECK_NONE;
}

/* I2C controller, with the ADC0838 of the analog controls */

static void i2c_callback(int param)
{
	i2c.sr |= 0x80;
	if (i2c.cr & 0x40) {
		epic_interrupt(IRQ_I2C);
		i2c.sr |= 0x02;
	}
}

static void i2c_start(void)
{
	timer_adjust(i2c.timer, 10 / (SDRAM_CLOCK / 512.0), 0, 0);
}

/**
 * Acceleration of the gloves of Mocap Boxing.
 *
 * The game detects a punch from an acceleration to the front followed by the
 * deceleration, and an hook also from the one on the side. The channels are 0-1
 * for the left glove, and 2-3 for the right one, with the front and the side.
 */
static int glove_r(int channel)
{
	double now = timer_get_time();
	int input = readinputport(PORT_PUNCH);
	int which = channel >> 1;
	int punch = (input >> which) & 5; /* bit 0 for a straight, 2 for a hook */
	double elapsed;
	int value;

	/* start a new punch only when the button is pressed again */
	if (punch && !glove.last[which]) {
		glove.punch[which] = punch;
		glove.time[which] = now;
	}
	glove.last[which] = punch;

	elapsed = now - glove.time[which];
	if (!glove.punch[which] || elapsed >= 2 * GLOVE_TIME)
		return 0;

	value = elapsed < GLOVE_TIME ? GLOVE_ACCELERATION : -GLOVE_ACCELERATION;
	if (channel & 1) {
		if (!(glove.punch[which] & 4))
			return 0;
		/* the hooks go to the center */
		return which ? -value : value;
	}
	return value;
}

static UINT8 adc_r(UINT8 mux)
{
	int value;

	/* supply voltage, in single ended mode */
	if (mux == 0x1c)
		return 0x80;

	if ((mux & 3) == 0 && motor.check != MOTOR_CHECK_NONE) {
		motor_update();
		value = motor.position;
	} else if (has_gloves)
		value = glove_r(mux & 3);
	else
		value = (INT32)readinputport(PORT_AN0 + (mux & 3)) - 0x100;

	/*
	 * In differential mode the negative results are 0, and the games read every
	 * input with the two polarities.
	 */
	if (mux & 4)
		value = -value;
	return MAX(0, MIN(value, 0xff));
}

static UINT8 i2c_r(int reg)
{
	switch (reg) {
	case 0x00 : return i2c.adr;
	case 0x04 : return i2c.fdr;
	case 0x05 : return i2c.dffsr;
	case 0x08 : return i2c.cr;
	case 0x0c : return i2c.sr;
	case 0x10 :
		if (!(i2c.cr & 0x80))
			return 0;
		if (i2c.state == I2C_ADDRESS) {
			i2c.state = I2C_DATA;
			i2c_start();
			return 0;
		}
		i2c.state = I2C_ADDRESS;
		i2c.sr |= 0x80;
		if (i2c.rw && (i2c.addr_latch & 0xf0) == 0x10)
			return adc_r(i2c.addr_latch);
		return 0;
	}
	return 0;
}

static void i2c_w(int reg, UINT8 data)
{
	switch (reg) {
	case 0x00 :
		i2c.adr = data;
		break;
	case 0x04 :
		i2c.fdr = data & 0x3f;
		break;
	case 0x05 :
		i2c.dffsr = data & 0x3f;
		break;
	case 0x08 :
		if ((!(i2c.cr & 0x80) && (data & 0x80)) || ((i2c.cr ^ data) & 0x10))
			i2c.state = I2C_ADDRESS;
		i2c.cr = data;
		break;
	case 0x0c :
		i2c.sr = data;
		break;
	case 0x10 :
		if (!(i2c.cr & 0x80))
			break;
		if (i2c.state == I2C_ADDRESS) {
			i2c.rw = data & 1;
			i2c.addr_latch = data >> 1;
			i2c.state = I2C_DATA;
		} else
			i2c.state = I2C_ADDRESS;
		i2c_start();
		break;
	}
}

/* Embedded utilities, little endian registers */

static READ32_HANDLER(eumb_r)
{
	offset *= 4;

	if (offset >= 0x3000 && offset < 0x3020) {
		UINT32 data = 0;
		int i;

		for (i = 0; i < 4; ++i)
			if (((mem_mask >> (i * 8)) & 0xff) == 0)
				data |= i2c_r(offset - 0x3000 + i) << (i * 8);
		return data;
	}

	return epic_r(offset);
}

static WRITE32_HANDLER(eumb_w)
{
	offset *= 4;

	if (offset >= 0x3000 && offset < 0x3020) {
		int i;

		for (i = 0; i < 4; ++i)
			if (((mem_mask >> (i * 8)) & 0xff) == 0)
				i2c_w(offset - 0x3000 + i, data >> (i * 8));
		return;
	}

	epic_w(offset, data);
}

static READ64_HANDLER(viper_eumb_r)
{
	return read64be_with_32le_handler(eumb_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_eumb_w)
{
	write64be_with_32le_handler(eumb_w, offset, data, mem_mask);
}

/* PCI configuration space */

static UINT32* pci_device(void)
{
	if (!(pci_addr & 0x80000000) || (pci_addr & 0x00ff0000))
		return 0;

	switch ((pci_addr >> 11) & 0x1f) {
	case 0x00 : return pci_host_regs;
	case 0x0c : return pci_voodoo_regs;
	}
	return 0;
}

static READ32_HANDLER(pci_config_addr_r)
{
	return pci_addr;
}

static WRITE32_HANDLER(pci_config_addr_w)
{
	COMBINE_DATA(&pci_addr);
}

static READ32_HANDLER(pci_config_data_r)
{
	const UINT32* regs = pci_device();

	return regs ? regs[(pci_addr >> 2) & 0x3f] : 0xffffffff;
}

static WRITE32_HANDLER(pci_config_data_w)
{
	UINT32* regs = pci_device();
	int reg = (pci_addr >> 2) & 0x3f;

	if (!regs)
		return;

	if (regs == pci_voodoo_regs) {
		switch (reg) {
		case 0x00 / 4 : /* read only */
		case 0x08 / 4 :
			return;
		case 0x10 / 4 : /* registers, 32 MB */
			COMBINE_DATA(&regs[reg]);
			regs[reg] &= 0xfe000000;
			return;
		case 0x14 / 4 : /* frame buffer, 32 MB */
			COMBINE_DATA(&regs[reg]);
			regs[reg] = (regs[reg] & 0xfe000000) | 0x00000008;
			return;
		case 0x18 / 4 : /* I/O registers, 256 bytes */
			COMBINE_DATA(&regs[reg]);
			regs[reg] = (regs[reg] & 0xffffff00) | 0x00000001;
			return;
		}
	}

	COMBINE_DATA(&regs[reg]);
}

static READ64_HANDLER(viper_pci_config_addr_r)
{
	return read64be_with_32le_handler(pci_config_addr_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_pci_config_addr_w)
{
	write64be_with_32le_handler(pci_config_addr_w, offset, data, mem_mask);
}

static READ64_HANDLER(viper_pci_config_data_r)
{
	return read64be_with_32le_handler(pci_config_data_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_pci_config_data_w)
{
	write64be_with_32le_handler(pci_config_data_w, offset, data, mem_mask);
}

/* Voodoo 3 */

static READ64_HANDLER(viper_voodoo_r)
{
	return read64be_with_32le_handler(banshee_0_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_voodoo_w)
{
	write64be_with_32le_handler(banshee_0_w, offset, data, mem_mask);
}

static READ64_HANDLER(viper_voodoo_fb_r)
{
	return read64be_with_32le_handler(banshee_fb_0_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_voodoo_fb_w)
{
	write64be_with_32le_handler(banshee_fb_0_w, offset, data, mem_mask);
}

static READ64_HANDLER(viper_voodoo_io_r)
{
	return read64be_with_32le_handler(banshee_io_0_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_voodoo_io_w)
{
	write64be_with_32le_handler(banshee_io_0_w, offset, data, mem_mask);
}

static void sword_send(void);

static void viper_voodoo_vblank(int state)
{
	if (state) {
		if (has_sword)
			sword_send();
		epic_interrupt(IRQ_VBLANK);
	}
}

static void viper_voodoo_pciint(int state)
{
	if (state)
		epic_interrupt(IRQ_VOODOO);
}

/* CompactFlash card, on the bits 16-31 of the bus */

static void cf_card_reset(void)
{
	int i;

	ide_controller_reset(0);

	/* signature of the reset, checked by the BIOS */
	ide_bus_0_w(0, 2, 1);
	ide_bus_0_w(0, 3, 1);
	for (i = 4; i < 7; ++i)
		ide_bus_0_w(0, i, 0);
}

#define ACCESSING_CF ((mem_mask & U64(0x00000000ffff0000)) != U64(0x00000000ffff0000))

static READ64_HANDLER(cf_card_data_r)
{
	if (ACCESSING_CF && (offset & 0xf) == 8)
		return (UINT64)(ide_bus_0_r(0, 0) & 0xffff) << 16;
	return 0;
}

static WRITE64_HANDLER(cf_card_data_w)
{
	if (ACCESSING_CF && (offset & 0xf) == 8)
		ide_bus_0_w(0, 0, (data >> 16) & 0xffff);
}

static READ64_HANDLER(cf_card_r)
{
	/* card information structure */
	static const UINT8 cf_card_tuples[] = {
		0x01, 0x01, 0xd0, 0x1a, 0xff, 0x03, 0x00, 0x00, 0x01, 0x00, 0x00
	};
	UINT64 data = 0;

	if (!ACCESSING_CF)
		return 0;

	if (cf_card_ide) {
		switch (offset & 0xf) {
		case 0x0 : case 0x1 : case 0x2 : case 0x3 :
		case 0x4 : case 0x5 : case 0x6 : case 0x7 :
			data = ide_bus_0_r(0, offset & 7) & 0xffff;
			break;
		case 0xd : /* duplicate of the error register */
			data = ide_bus_0_r(0, 1) & 0xffff;
			break;
		case 0xe : /* alternate status register */
		case 0xf : /* drive address register */
			data = ide_bus_0_r(1, offset & 7) & 0xffff;
			break;
		}
	} else if (offset / 2 < ARRAY_LENGTH(cf_card_tuples))
		data = cf_card_tuples[offset / 2];

	return data << 16;
}

static WRITE64_HANDLER(cf_card_w)
{
	UINT16 value = data >> 16;

	if (!ACCESSING_CF)
		return;

	if (offset < 0x10) {
		switch (offset) {
		case 0x0 : case 0x1 : case 0x2 : case 0x3 :
		case 0x4 : case 0x5 : case 0x6 : case 0x7 :
			ide_bus_0_w(0, offset & 7, value);
			break;
		case 0xd : /* duplicate of the feature register */
			ide_bus_0_w(0, 1, value);
			break;
		case 0xe : /* device control register */
		case 0xf :
			ide_bus_0_w(1, offset & 7, value);
			break;
		}
	} else if (offset == 0x100) {
		/* configuration option register, the bit 7 resets the card */
		if (value & 0x80) {
			cf_card_ide = 1;
			cf_card_reset();
		}
	}
}

static WRITE64_HANDLER(cf_card_state_w)
{
	if (!(mem_mask & U64(0xff00000000000000)))
		cf_card_ide = 0;
}

/* Unknown serial device of the CompactFlash games, 8 bits of command and 8 of data */

static READ64_HANDLER(unk_serial_r)
{
	UINT64 bit = 0;

	if (ACCESSING_CF) {
		bit = unk_serial_data_r & 1;
		unk_serial_data_r >>= 1;
	}
	return bit << 17;
}

static WRITE64_HANDLER(unk_serial_w)
{
	int bit;

	if (!ACCESSING_CF || !(data & 0x10000))
		return;

	bit = (data >> 17) & 1;
	if (unk_serial_bit_w < 8)
		unk_serial_cmd = (unk_serial_cmd << 1) | bit;
	else
		unk_serial_data = (unk_serial_data << 1) | bit;
	++unk_serial_bit_w;

	if (unk_serial_bit_w == 8 && !(unk_serial_cmd & 0x80)) {
		UINT8 value = unk_serial_regs[unk_serial_cmd & 0x7f];
		unk_serial_data_r = BITSWAP8(value, 0, 1, 2, 3, 4, 5, 6, 7);
	}
	if (unk_serial_bit_w == 16) {
		if (unk_serial_cmd & 0x80)
			unk_serial_regs[unk_serial_cmd & 0x7f] = unk_serial_data;
		unk_serial_bit_w = 0;
		unk_serial_cmd = 0;
		unk_serial_data = 0;
	}
}

/* Inputs and outputs */

static UINT8 input_r(offs_t offset)
{
	UINT8 data = readinputport(PORT_IN0 + offset);

	if (offset == 2) {
		/* data line of the DS2430, the dongle is on the same line */
		data &= ~0x20;
		if (ds2430a_data_r(0) || (has_dongle && ds2430a_data_r(1)))
			data |= 0x20;
	}
	return data;
}

static READ64_HANDLER(viper_input_r)
{
	UINT64 data = 0;
	int i;

	for (i = 0; i < 8; ++i) {
		int shift = 56 - i * 8;
		if (((mem_mask >> shift) & 0xff) == 0)
			data |= (UINT64)input_r(i) << shift;
	}
	return data;
}

static WRITE64_HANDLER(viper_output_w)
{
	if (!(mem_mask & U64(0xff00000000000000))) {
		UINT8 value = data >> 56;
		coin_counter_w(0, value & 1);
		coin_counter_w(1, value & 2);
		sound_irq_enabled = (value >> 5) & 1;
	}
}

static READ64_HANDLER(viper_gun_r)
{
	int value[4];
	int i;

	for (i = 0; i < 4; ++i)
		value[i] = readinputport(PORT_GUN0 + i);

	/*
	 * Mocap Golf has here the two accelerometers of the grip, with the period and
	 * the active time of each one. The upper two bits mark the measure as valid.
	 *
	 * The game discards the shots if the acceleration in the last 12 updates is too
	 * low for the speed of the club, so always report the maximum one.
	 */
	if (has_golf) {
		value[0] = 0xc000 | GOLF_PERIOD;
		value[1] = 0xc000 | (golf_hold ? GOLF_ACCELERATION(-10) : GOLF_ACCELERATION(0));
		value[2] = 0xc000 | GOLF_PERIOD;
		value[3] = 0xc000 | (golf_hold ? GOLF_ACCELERATION(1) : GOLF_ACCELERATION(0));
	}

	for (i = 0; i < gun.count; ++i) {
		int x = value[i * 2];
		int y = value[i * 2 + 1];

		/* the border of the screen is the shot out of it, that reloads */
		if (x == 0 || x == 511 || y == 0 || y == 383) {
			value[i * 2] = 0;
			value[i * 2 + 1] = 0;
		} else {
			value[i * 2] = (x * 256 + gun.scale - 1) / gun.scale - gun.offset_x[i];
			value[i * 2 + 1] = y - gun.offset_y[i];
		}
	}

	return ((UINT64)value[0] << 48) | ((UINT64)value[1] << 32) | ((UINT64)value[2] << 16) | value[3];
}

static READ64_HANDLER(ds2430_r)
{
	ds2430a_data_w(0, 0);
	return 0;
}

static WRITE64_HANDLER(ds2430_w)
{
	ds2430a_data_w(0, 1);
}

static READ64_HANDLER(ds2430_ext_r)
{
	if (has_dongle)
		ds2430a_data_w(1, 0);
	return 0;
}

static WRITE64_HANDLER(ds2430_ext_w)
{
	if (has_dongle)
		ds2430a_data_w(1, 1);
}

static WRITE64_HANDLER(ds2430_reset_w)
{
	if (!(mem_mask & U64(0xff00000000000000))) {
		ds2430a_data_w(0, 0);
		if (has_dongle)
			ds2430a_data_w(1, 0);
	}
}

static READ64_HANDLER(viper_timekeeper_r)
{
	UINT64 data = 0;
	int i;

	for (i = 0; i < 2; ++i) {
		int shift = 32 - i * 32;
		UINT32 mask = mem_mask >> shift;
		if (mask != 0xffffffff)
			data |= (UINT64)timekeeper_0_32be_r(offset * 2 + i, mask) << shift;
	}
	return data;
}

static WRITE64_HANDLER(viper_timekeeper_w)
{
	int i;

	for (i = 0; i < 2; ++i) {
		int shift = 32 - i * 32;
		UINT32 mask = mem_mask >> shift;
		if (mask != 0xffffffff)
			timekeeper_0_32be_w(offset * 2 + i, data >> shift, mask);
	}
}

/* Dual UART (PC16552D), tested by the games in loopback */

#define UART_CLOCK (PCI_CLOCK / 2) /* from the divisors used for the known rates */

static UINT32 uart_lsr(const struct uart_channel* u)
{
	UINT32 lsr = 0;

	if (u->rx_count)
		lsr |= 0x01;
	if (u->overrun)
		lsr |= 0x02;
	if (!u->tx_count) {
		lsr |= 0x20;
		if (!u->busy)
			lsr |= 0x40;
	}
	return lsr;
}

static UINT8 uart_iir(const struct uart_channel* u)
{
	static const int level[4] = { 1, 4, 8, 14 };
	UINT8 fifo = (u->fcr & 1) ? 0xc0 : 0x00;

	if ((u->ier & 4) && u->overrun)
		return fifo | 0x06;
	if ((u->ier & 1) && u->rx_count) {
		if (!(u->fcr & 1) || u->rx_count >= level[u->fcr >> 6])
			return fifo | 0x04;
		/* character timeout, when nothing else is arriving */
		if (!u->busy)
			return fifo | 0x0c;
	}
	if ((u->ier & 2) && u->tx_empty)
		return fifo | 0x02;
	return fifo | 0x01;
}

static void uart_update(int which)
{
	/* only the second channel has the interrupt */
	if (which == 1 && !(uart_iir(&uart[which]) & 1))
		epic_interrupt(IRQ_UART);
}

static void uart_receive(int which, UINT8 data)
{
	struct uart_channel* u = &uart[which];

	if (u->rx_count < ((u->fcr & 1) ? 16 : 1))
		u->rx[u->rx_count++] = data;
	else
		u->overrun = 1;
}

/**
 * Position sensor of the player, on the second channel of the UART.
 *
 * It measures the distances of the player from its left and right sides. At the
 * boot it sends back all the bytes of the message used to check it, and after it
 * replies with the measures when it receives a zero.
 *
 * The games compute the position from the distances with:
 *   x = left - right
 *   depth = (left + right + 96) / 50 - |x| / 60
 *   lateral = x * depth / 50
 * and this is the inverse. They use the lateral range -8.4..8.4, and the depth
 * range 3..13. The distances are limited to the range 0x20-0xfc.
 */
static void sensor_receive(UINT8 data)
{
	double lateral, depth, x, sum;
	int left, right;

	if (data != 0) {
		uart_receive(1, data);
		return;
	}

	lateral = ((INT32)readinputport(PORT_POSX) - 0x80) * 8.4 / 0x7f;
	depth = 8 + ((INT32)readinputport(PORT_POSY) - 0x80) * 5.0 / 0x7f;
	x = lateral * 50 / depth;
	sum = (depth + fabs(x) / 60) * 50 - 96;
	left = (sum + x) / 2;
	right = (sum - x) / 2;

	/* the first two bytes have the upper two bits at 0, to mark the start */
	uart_receive(1, 0);
	uart_receive(1, 0);
	uart_receive(1, MAX(0x20, MIN(left, 0xfc)));
	uart_receive(1, MAX(0x20, MIN(right, 0xfc)));
}

/**
 * Queue a packet of the motion sensors used by Tsurugi and Mocap Golf.
 *
 * It has six measures, two status bytes, a marker, and the checksum. It's received
 * all together, because the games reset the UART when it's partial.
 */
static void motion_send(UINT8* packet, UINT8 status)
{
	UINT8 sum = 0;
	int i;

	packet[6] = 0;
	packet[7] = status;
	packet[8] = 0x75;
	for (i = 0; i < 9; ++i)
		sum += packet[i];
	packet[9] = ~sum;

	for (i = 0; i < 10; ++i)
		uart_receive(1, packet[i]);
}

/**
 * Sensor of the sword of Tsurugi, on the second channel of the UART.
 *
 * It sends a packet for each frame, without any request, with the three axes of
 * the two receivers.
 */
static void sword_send(void)
{
	UINT8 packet[10];
	int i;

	/* the sensor is enabled by DTR */
	if ((uart[1].mcr & 0x11) != 0x01)
		return;

	for (i = 0; i < 6; ++i)
		packet[i] = readinputport(PORT_SWORDX + i % 3);
	motion_send(packet, 0);
	uart_update(1);
}

/**
 * Position sensors of the hands in Mocap Golf, on the second channel of the UART.
 *
 * They reply with a packet to the command 6. The game requires the two lower bits
 * of the second status byte.
 *
 * The first axis is the direction of the shot, with the lower values toward the
 * target, the second is the distance from the player, and the third is the height.
 * The game computes from them the position of the club, that in the middle of the
 * range is just behind the ball.
 */
static void golf_receive(UINT8 data)
{
	UINT8 packet[10];
	int swing, side;

	if (data != 6)
		return;

	swing = readinputport(PORT_POSY);
	side = readinputport(PORT_POSX);

	/* the club is out of the center from the start of the backswing */
	if (abs(swing - 0x80) > 0x08)
		golf_hold = GOLF_HOLD;
	else if (golf_hold)
		--golf_hold;

	/* the hands go up at the two ends of the swing */
	packet[0] = swing;
	packet[1] = 0x62 + (0x80 - side) / 4;
	packet[2] = 0x80 + (swing - 0x80) * (swing - 0x80) / 0x100;
	packet[3] = packet[0];
	packet[4] = packet[1];
	packet[5] = packet[2];
	motion_send(packet, 0x03);
}

/**
 * Move the next byte from the FIFO to the shift register
 */
static void uart_send(int which)
{
	struct uart_channel* u = &uart[which];
	int divisor = u->divisor ? u->divisor : 1;
	int i;

	if (u->busy || !u->tx_count)
		return;

	u->shift = u->tx[0];
	--u->tx_count;
	for (i = 0; i < u->tx_count; ++i)
		u->tx[i] = u->tx[i + 1];
	if (!u->tx_count)
		u->tx_empty = 1;
	u->busy = 1;
	timer_adjust(u->timer, TIME_IN_HZ(UART_CLOCK) * 16 * 10 * divisor, which, 0);
}

static void uart_callback(int which)
{
	struct uart_channel* u = &uart[which];

	u->busy = 0;
	if (u->mcr & 0x10)
		uart_receive(which, u->shift);
	else if (which == 1 && has_sensor)
		sensor_receive(u->shift);
	else if (which == 1 && has_golf)
		golf_receive(u->shift);
	uart_send(which);
	uart_update(which);
}

static READ8_HANDLER(uart_r)
{
	int which = offset >> 3;
	struct uart_channel* u = &uart[which];
	UINT8 data = 0;
	int i;

	switch (offset & 7) {
	case 0 :
		if (u->lcr & 0x80)
			return u->divisor & 0xff;
		data = u->rx[0];
		if (u->rx_count) {
			--u->rx_count;
			for (i = 0; i < u->rx_count; ++i)
				u->rx[i] = u->rx[i + 1];
		}
		break;
	case 1 :
		return (u->lcr & 0x80) ? u->divisor >> 8 : u->ier;
	case 2 :
		data = uart_iir(u);
		if ((data & 0xf) == 0x02)
			u->tx_empty = 0;
		break;
	case 3 : return u->lcr;
	case 4 : return u->mcr;
	case 5 :
		data = uart_lsr(u);
		u->overrun = 0;
		break;
	case 6 :
		/* in loopback the modem inputs are the outputs */
		if (u->mcr & 0x10)
			data = ((u->mcr & 0x0c) << 4) | ((u->mcr & 0x01) << 5) | ((u->mcr & 0x02) << 3);
		else if (which == 1 && (has_sensor || has_golf))
			data = 0x30; /* DSR and CTS, without them the games don't transmit */
		break;
	case 7 : return u->scr;
	}
	return data;
}

static WRITE8_HANDLER(uart_w)
{
	int which = offset >> 3;
	struct uart_channel* u = &uart[which];

	switch (offset & 7) {
	case 0 :
		if (u->lcr & 0x80) {
			u->divisor = (u->divisor & 0xff00) | data;
			break;
		}
		u->tx_empty = 0;
		if (u->tx_count < ((u->fcr & 1) ? 16 : 1))
			u->tx[u->tx_count++] = data;
		uart_send(which);
		break;
	case 1 :
		if (u->lcr & 0x80) {
			u->divisor = (u->divisor & 0x00ff) | (data << 8);
			break;
		}
		if ((data & 2) && !u->tx_count)
			u->tx_empty = 1;
		u->ier = data & 0xf;
		break;
	case 2 :
		if ((data & 2) || ((data ^ u->fcr) & 1))
			u->rx_count = 0;
		if ((data & 4) || ((data ^ u->fcr) & 1)) {
			u->tx_count = 0;
			u->tx_empty = 1;
		}
		u->fcr = data & 0xc9;
		break;
	case 3 :
		u->lcr = data;
		break;
	case 4 :
		u->mcr = data & 0x1f;
		if (which == 1 && has_scope && !has_scope_clock)
			scope_adc_clock(data & 1);
		break;
	case 7 :
		u->scr = data;
		break;
	}
	uart_update(which);
}

static READ64_HANDLER(viper_uart_r)
{
	return read64be_with_read8_handler(uart_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_uart_w)
{
	write64be_with_write8_handler(uart_w, offset, data, mem_mask);
}

/* Network, always alone */

static READ8_HANDLER(lanc_reg_r)
{
	switch (offset) {
	case 2 : return lanc_status;
	case 3 :
	case 4 : return lanc_unk[offset - 3];
	}
	return 0;
}

static WRITE8_HANDLER(lanc_reg_w)
{
	switch (offset) {
	case 1 :
		if (!(data & 1)) {
			lanc_status = 0;
			lanc_irq_state = 0;
		} else if (lanc_irq_enable)
			lanc_irq_state = 1;
		if (data & 8)
			lanc_status = 0x10;
		if (lanc_irq_state)
			epic_interrupt(IRQ_LANC);
		break;
	case 3 :
	case 4 :
		lanc_unk[offset - 3] = data;
		break;
	case 5 :
		lanc_irq_enable = data & 1;
		break;
	}
}

static READ8_HANDLER(lanc_ram_r)
{
	return lanc_ram[offset];
}

static WRITE8_HANDLER(lanc_ram_w)
{
	lanc_ram[offset] = data;
}

static READ64_HANDLER(viper_lanc_reg_r)
{
	return read64be_with_read8_handler(lanc_reg_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_lanc_reg_w)
{
	write64be_with_write8_handler(lanc_reg_w, offset, data, mem_mask);
}

static READ64_HANDLER(viper_lanc_ram_r)
{
	return read64be_with_read8_handler(lanc_ram_r, offset, mem_mask);
}

static WRITE64_HANDLER(viper_lanc_ram_w)
{
	write64be_with_write8_handler(lanc_ram_w, offset, data, mem_mask);
}

/* Sound, stereo samples of 32 bits mixed in RAM by the CPU */

static void sound_push(INT16 left, INT16 right)
{
	/* never full, the stream is updated before every block */
	if (sound_in - sound_out < SOUND_RING) {
		sound_ring[sound_in % SOUND_RING][0] = left;
		sound_ring[sound_in % SOUND_RING][1] = right;
		++sound_in;
	}
}

static void sound_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int samples)
{
	int i;

	for (i = 0; i < samples; ++i) {
		if (sound_out != sound_in) {
			sound_last[0] = sound_ring[sound_out % SOUND_RING][0];
			sound_last[1] = sound_ring[sound_out % SOUND_RING][1];
			++sound_out;
		}
		outputs[0][i] = sound_last[0];
		outputs[1][i] = sound_last[1];
	}
}

static void sound_callback(int param)
{
	int i;

	stream_update(stream, 0);

	if (!sound_irq_enabled) {
		sound_last[0] = sound_last[1] = 0;
		return;
	}

	epic_interrupt(IRQ_SOUND);

	/*
	 * The blocks arrive at the exact rate of the output, and a short delay is
	 * needed to not end the samples for the rounding of the time.
	 */
	if (sound_in == sound_out)
		for (i = 0; i < 32; ++i)
			sound_push(sound_last[0], sound_last[1]);

	for (i = 0; i < SOUND_BLOCK; ++i) {
		UINT64 frame = workram[sound_buffer_offset / 8 + i];
		sound_push(frame >> 16, frame >> 48);
	}
	sound_buffer_offset ^= 0x800;
}

static void* sound_start(int clock, const struct CustomSound_interface* config)
{
	stream = stream_create(0, 2, SAMPLE_RATE, 0, sound_update);
	timer_pulse(TIME_IN_HZ(SAMPLE_RATE / (double)SOUND_BLOCK), 0, sound_callback);
	return stream;
}

static struct CustomSound_interface viper_sound_interface =
{
	sound_start
};

/* Memory map */

static WRITE64_HANDLER(workram_w)
{
	COMBINE_DATA(&workram[offset]);
	/* only for the interpreter, that writes also over the recompiled code */
	ppc602_ram_written_masked(&workram[offset], mem_mask);
}

/**
 * Register the state of the driver
 */
static void viper_state_save_register(void)
{
	int i;

	for (i = 0; i < 24; ++i) {
		state_save_register_item("epic", i, epic.irq[i].vector);
		state_save_register_item("epic", i, epic.irq[i].priority);
		state_save_register_item("epic", i, epic.irq[i].mask);
		state_save_register_item("epic", i, epic.irq[i].active);
		state_save_register_item("epic", i, epic.irq[i].pending);
	}
	state_save_register_item("epic", 0, epic.active_irq);
	state_save_register_item("epic", 0, epic.iack);
	state_save_register_item("epic", 0, epic.svr);
	state_save_register_item("epic", 0, epic.eicr);
	state_save_register_item("epic", 0, epic.pctpr);
	state_save_register_item_array("epic", 0, epic.timer_base);
	state_save_register_item("i2c", 0, i2c.adr);
	state_save_register_item("i2c", 0, i2c.fdr);
	state_save_register_item("i2c", 0, i2c.dffsr);
	state_save_register_item("i2c", 0, i2c.cr);
	state_save_register_item("i2c", 0, i2c.sr);
	state_save_register_item("i2c", 0, i2c.addr_latch);
	state_save_register_item("i2c", 0, i2c.rw);
	state_save_register_item("i2c", 0, i2c.state);
	state_save_register_item("motor", 0, motor.check);
	state_save_register_item("motor", 0, motor.control);
	state_save_register_item("motor", 0, motor.position);
	state_save_register_item("motor", 0, motor.time);
	for (i = 0; i < 2; ++i) {
		state_save_register_item("uart", i, uart[i].divisor);
		state_save_register_item("uart", i, uart[i].ier);
		state_save_register_item("uart", i, uart[i].fcr);
		state_save_register_item("uart", i, uart[i].lcr);
		state_save_register_item("uart", i, uart[i].mcr);
		state_save_register_item("uart", i, uart[i].scr);
		state_save_register_item("uart", i, uart[i].shift);
		state_save_register_item("uart", i, uart[i].busy);
		state_save_register_item("uart", i, uart[i].tx_empty);
		state_save_register_item("uart", i, uart[i].overrun);
		state_save_register_item("uart", i, uart[i].tx_count);
		state_save_register_item("uart", i, uart[i].rx_count);
		state_save_register_item_array("uart", i, uart[i].tx);
		state_save_register_item_array("uart", i, uart[i].rx);
	}
	state_save_register_item("pad", 0, pad.clock);
	state_save_register_item("pad", 0, pad.command);
	state_save_register_item("pad", 0, pad.value);
	state_save_register_item("pad", 0, pad.count);
	state_save_register_item("pad", 0, pad.motor);
	state_save_register_item_array("pad", 0, pad.position);
	state_save_register_item("pad", 0, pad.time);
	state_save_register_item("scope_adc", 0, scope_adc.clock);
	state_save_register_item("scope_adc", 0, scope_adc.select);
	state_save_register_item("scope_adc", 0, scope_adc.data);
	state_save_register_item("scope_adc", 0, scope_adc.count);
	state_save_register_item("scope_adc", 0, scope_adc.command);
	state_save_register_item("scope_adc", 0, scope_adc.shift);
	state_save_register_item("scope_adc", 0, scope_adc.result);
	state_save_register_item_array("glove", 0, glove.last);
	state_save_register_item_array("glove", 0, glove.punch);
	state_save_register_item_array("glove", 0, glove.time);
	state_save_register_global(pci_addr);
	state_save_register_global(cf_card_ide);
	state_save_register_global(unk_serial_bit_w);
	state_save_register_global(unk_serial_cmd);
	state_save_register_global(unk_serial_data);
	state_save_register_global(unk_serial_data_r);
	state_save_register_global_array(unk_serial_regs);
	state_save_register_global_array(lanc_ram);
	state_save_register_global(lanc_status);
	state_save_register_global_array(lanc_unk);
	state_save_register_global(lanc_irq_enable);
	state_save_register_global(lanc_irq_state);
	state_save_register_global(sound_buffer_offset);
	state_save_register_global(sound_irq_enabled);
	state_save_register_global_2d_array(sound_ring);
	state_save_register_global(sound_in);
	state_save_register_global(sound_out);
	state_save_register_global_array(sound_last);
	state_save_register_global(golf_hold);
	state_save_register_item("gun", 0, gun.count);
	state_save_register_item("gun", 0, gun.scale);
	state_save_register_item_array("gun", 0, gun.offset_x);
	state_save_register_item_array("gun", 0, gun.offset_y);
	state_save_register_global_array(pci_host_regs);
	state_save_register_global_array(pci_voodoo_regs);
}

static ADDRESS_MAP_START(viper_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x00000000, 0x00ffffff) AM_MIRROR(0x01000000) AM_READWRITE(MRA64_RAM, workram_w) AM_BASE(&workram)
	AM_RANGE(0x80000000, 0x800fffff) AM_READWRITE(viper_eumb_r, viper_eumb_w)
	AM_RANGE(0x82000000, 0x83ffffff) AM_READWRITE(viper_voodoo_r, viper_voodoo_w)
	AM_RANGE(0x84000000, 0x85ffffff) AM_READWRITE(viper_voodoo_fb_r, viper_voodoo_fb_w)
	AM_RANGE(0xfe800000, 0xfe8000ff) AM_READWRITE(viper_voodoo_io_r, viper_voodoo_io_w)
	AM_RANGE(0xfec00000, 0xfedfffff) AM_READWRITE(viper_pci_config_addr_r, viper_pci_config_addr_w)
	AM_RANGE(0xfee00000, 0xfeefffff) AM_READWRITE(viper_pci_config_data_r, viper_pci_config_data_w)
	AM_RANGE(0xff000000, 0xff000fff) AM_READWRITE(cf_card_data_r, cf_card_data_w)
	AM_RANGE(0xff200000, 0xff200fff) AM_READWRITE(cf_card_r, cf_card_w)
	AM_RANGE(0xff300000, 0xff300fff) AM_READWRITE(unk_serial_r, unk_serial_w)
	AM_RANGE(0xffe00000, 0xffe0000f) AM_READWRITE(viper_uart_r, viper_uart_w)
	AM_RANGE(0xffe08000, 0xffe08007) AM_NOP /* watchdog */
	AM_RANGE(0xffe10000, 0xffe10007) AM_READWRITE(viper_input_r, viper_output_w)
	AM_RANGE(0xffe20000, 0xffe20007) AM_WRITE(viper_motor_w)
	AM_RANGE(0xffe28000, 0xffe28007) AM_READWRITE(viper_scope_r, MWA64_NOP) /* the write is for the lamps */
	AM_RANGE(0xffe28010, 0xffe28017) AM_WRITE(viper_pad_w)
	AM_RANGE(0xffe28018, 0xffe2801f) AM_READ(viper_pad_r)
	AM_RANGE(0xffe30000, 0xffe31fff) AM_READWRITE(viper_timekeeper_r, viper_timekeeper_w)
	AM_RANGE(0xffe40000, 0xffe4000f) AM_READWRITE(MRA64_NOP, MWA64_NOP)
	AM_RANGE(0xffe50000, 0xffe50007) AM_WRITE(cf_card_state_w)
	AM_RANGE(0xffe60000, 0xffe60007) AM_READWRITE(MRA64_NOP, MWA64_NOP)
	AM_RANGE(0xffe70000, 0xffe70007) AM_READWRITE(ds2430_r, ds2430_w)
	AM_RANGE(0xffe78000, 0xffe78007) AM_READWRITE(ds2430_ext_r, ds2430_ext_w)
	AM_RANGE(0xffe80000, 0xffe80007) AM_WRITENOP
	AM_RANGE(0xffe88000, 0xffe88007) AM_WRITE(ds2430_reset_w)
	AM_RANGE(0xffe98000, 0xffe98007) AM_READWRITE(viper_lanc_reg_r, viper_lanc_reg_w)
	AM_RANGE(0xffe9a000, 0xffe9bfff) AM_READWRITE(viper_lanc_ram_r, viper_lanc_ram_w)
	AM_RANGE(0xffea0000, 0xffea0007) AM_READWRITE(viper_gun_r, MWA64_NOP)
	AM_RANGE(0xffea8000, 0xffea8007) AM_READWRITE(MRA64_NOP, MWA64_NOP)
	AM_RANGE(0xfff00000, 0xfff3ffff) AM_ROM AM_REGION(REGION_USER1, 0) /* boot ROM */
ADDRESS_MAP_END

/* Machine */

/**
 * Wait of the vblank interrupt in Mocap Golf and Silent Scope Fortune Hunter,
 * with a function that checks the frames still queued.
 */
static const UINT32 viper_wait_code[] =
{
	0, /* bl function */
	0x2c030000, /* cmpwi r3, 0 */
	0x4182fff8 /* beq to the bl */
};

/**
 * Task of Thrill Drive 2 and GTI Club 2 with the lowest priority, that checks
 * without a pause the state of the six audio streams.
 */
static const UINT32 viper_stream_code[] =
{
	0x4184ff54, /* blt to the next stream */
	0x3b5d0000, /* addi r26, r29, 0 */
	0x3b000000, /* li r24, 0 */
	0x32fafffd, /* addic r23, r26, -3 */
	0x4bffff44 /* b to the first stream */
};

static MACHINE_START(viper)
{
	int i;

	for (i = 0; i < 4; ++i)
		epic.timer[i] = timer_alloc(epic_timer_callback);
	i2c.timer = timer_alloc(i2c_callback);
	for (i = 0; i < 2; ++i)
		uart[i].timer = timer_alloc(uart_callback);

	pci_host_regs[0x00 / 4] = 0x00031057; /* MPC8240 */
	pci_host_regs[0x08 / 4] = 0x06000000;
	pci_voodoo_regs[0x00 / 4] = 0x0005121a; /* Voodoo 3 */
	pci_voodoo_regs[0x08 / 4] = 0x03000000;

	/* the first writable region is the only one with the fast access */
	ppc602_add_direct_memory(0, 0x00000000, 0x01000000, workram, 0);
	ppc602_set_direct_mirror(0, 0x01000000);
	/* the code can run also from the mirror */
	ppc602_add_direct_memory(0, 0x01000000, 0x01000000, workram, 0);
	ppc603_add_call_memory(0, 0x82000000, 0x04000000); /* Voodoo */
	ppc603_add_call_memory(0, 0xff000000, 0x00001000); /* CompactFlash data */
	ppc603_add_call_memory(0, 0xffe00000, 0x00100000); /* I/O */
	ppc603_add_idle_code(0, viper_wait_code, ARRAY_LENGTH(viper_wait_code));
	ppc603_add_idle_code(0, viper_stream_code, ARRAY_LENGTH(viper_stream_code));
	ppc602_add_direct_memory(0, 0xfff00000, 0x00040000, memory_region(REGION_USER1), 1);

	viper_state_save_register();

	return 0;
}

static MACHINE_RESET(viper)
{
	int i;

	epic_reset();

	timer_adjust(i2c.timer, TIME_NEVER, 0, 0);
	i2c.adr = i2c.fdr = i2c.dffsr = i2c.cr = i2c.sr = 0;
	i2c.addr_latch = 0;
	i2c.rw = 0;
	i2c.state = I2C_ADDRESS;

	for (i = 0; i < 2; ++i) {
		mame_timer* timer = uart[i].timer;
		timer_adjust(timer, TIME_NEVER, i, 0);
		memset(&uart[i], 0, sizeof(uart[i]));
		uart[i].timer = timer;
	}

	memset(&pad, 0, sizeof(pad));
	for (i = 0; i < 4; ++i)
		pad.position[i] = PAD_FOLDED;

	memset(&glove, 0, sizeof(glove));
	memset(&scope_adc, 0, sizeof(scope_adc));
	golf_hold = 0;

	motor.check = motor_check;
	motor.control = 0;
	motor.position = 0;
	motor.time = 0;

	pci_addr = 0;

	cf_card_ide = 0;
	if (has_cf_card) {
		UINT8* features;

		ide_controller_reset(0);

		/* the BIOS checks the PIO timings, words 51 and 67 */
		features = ide_get_features(0);
		features[51 * 2 + 0] = 0x00;
		features[51 * 2 + 1] = 0x02;
		features[67 * 2 + 0] = 0xf0;
		features[67 * 2 + 1] = 0x00;
	}

	unk_serial_bit_w = 0;
	unk_serial_cmd = 0;
	unk_serial_data = 0;
	unk_serial_data_r = 0;

	lanc_status = 0x08;
	lanc_irq_enable = 0;
	lanc_irq_state = 0;

	sound_buffer_offset = 0xfff800;
	sound_irq_enabled = 0;

	ds2430a_data_w(0, 1);
	if (has_dongle)
		ds2430a_data_w(1, 1);
}

static VIDEO_START(viper)
{
	if (voodoo_start(0, VOODOO_3, 8, 8, 8))
		return 1;
	/* the image is always 512x384, doubled horizontally by the overlay */
	voodoo_set_fixed_screen(0, 1);
	voodoo_set_vblank_callback(0, viper_voodoo_vblank);
	voodoo_set_pciint_callback(0, viper_voodoo_pciint);
	return 0;
}

static mame_bitmap* last_bitmap; /* last image shown, either the main one or the one of the rifle */
static mame_bitmap* scope_bitmap; /* image of the rifle with its size */

static VIDEO_START(sscope)
{
	last_bitmap = auto_bitmap_alloc_depth(512, 384, 32);
	scope_bitmap = auto_bitmap_alloc_depth(SCOPE_WIDTH, SCOPE_HEIGHT, 32);

	return video_start_viper();
}

/**
 * Draw the image of the display in the rifle enlarged to its position in the screen.
 */
static void scope_draw(mame_bitmap* bitmap, const rectangle* cliprect)
{
	int width = scope_position.max_x - scope_position.min_x;
	int height = scope_position.max_y - scope_position.min_y;
	int x, y;

	fillbitmap(bitmap, get_black_pen(), cliprect);
	for (y = 0; y <= height; ++y) {
		int sy = y * ((scope_area.max_y - scope_area.min_y) * 256) / height;
		int fy = sy & 0xff;
		const UINT32* line0 = (const UINT32*)scope_bitmap->line[scope_area.min_y + (sy >> 8)];
		const UINT32* line1 = (const UINT32*)scope_bitmap->line[scope_area.min_y + (sy >> 8) + (fy != 0)];
		UINT32* dst = (UINT32*)bitmap->line[scope_position.min_y + y] + scope_position.min_x;

		for (x = 0; x <= width; ++x) {
			int sx = x * ((scope_area.max_x - scope_area.min_x) * 256) / width;
			int fx = sx & 0xff;
			int x0 = scope_area.min_x + (sx >> 8);
			int x1 = x0 + (fx != 0);
			UINT32 w11 = fx * fy >> 8;
			UINT32 w01 = fx - w11;
			UINT32 w10 = fy - w11;
			UINT32 w00 = 256 - fx - w10;
			UINT32 rb = (line0[x0] & 0xff00ff) * w00 + (line0[x1] & 0xff00ff) * w01
				+ (line1[x0] & 0xff00ff) * w10 + (line1[x1] & 0xff00ff) * w11;
			UINT32 g = (line0[x0] & 0x00ff00) * w00 + (line0[x1] & 0x00ff00) * w01
				+ (line1[x0] & 0x00ff00) * w10 + (line1[x1] & 0x00ff00) * w11;

			dst[x] = ((rb >> 8) & 0xff00ff) | ((g >> 8) & 0x00ff00);
		}
	}
}

/**
 * Silent Scope alternates the frames of the main monitor with the ones of the display
 * in the rifle, that are smaller. Only one of the two is shown, the other frames keep
 * the previous image.
 */
static VIDEO_UPDATE(sscope)
{
	int is_scope = voodoo_get_overlay_stride(0) == SCOPE_STRIDE;
	int is_drawn;

	if (is_scope != (readinputport(PORT_SCOPE) & 1)) {
		/* with OpenGL available the bitmap doesn't keep the previous image */
		if (voodoo_update_skip(0) || !osd_gl_is_active())
			return;
		copybitmap(bitmap, last_bitmap, 0, 0, 0, 0, cliprect, TRANSPARENCY_NONE, 0);
		osd_gl_layer_write(cliprect->min_y, cliprect->max_y);
		return;
	}

	if (is_scope) {
		is_drawn = !voodoo_update_zoom(0, scope_bitmap, &scope_area, &scope_position);
		if (is_drawn) {
			scope_draw(bitmap, cliprect);
			osd_gl_layer_write(cliprect->min_y, cliprect->max_y);
		}
	} else
		is_drawn = !voodoo_update_monitor(0, bitmap, cliprect, 0, cliprect->min_y, 0);
	if (is_drawn && osd_gl_is_active())
		copybitmap(last_bitmap, bitmap, 0, 0, 0, 0, cliprect, TRANSPARENCY_NONE, 0);
}

static VIDEO_UPDATE(viper)
{
	int player;

	voodoo_update(0, bitmap, cliprect);

	for (player = 0; player < gun.count; ++player) {
		int x = readinputport(PORT_GUN0 + player * 2);
		int y = readinputport(PORT_GUN1 + player * 2);

		draw_crosshair(bitmap, x, y, cliprect, player);
	}
}

/**
 * Mocap Golf has two monitors, the main one, and one on the floor with the club and
 * the ball. The frames are alternated between them, each one with its own buffers.
 *
 * They are shown side by side, with the one on the floor turned to have the
 * direction of the shot upward like in the main one.
 */
static mame_bitmap* golf_bitmap[2];

static VIDEO_START(mocapglf)
{
	golf_bitmap[0] = auto_bitmap_alloc_depth(512, 384, 32);
	golf_bitmap[1] = auto_bitmap_alloc_depth(512, 384, 32);

	state_save_register_bitmap("golf_bitmap", 0, "bitmap", golf_bitmap[0]);
	state_save_register_bitmap("golf_bitmap", 1, "bitmap", golf_bitmap[1]);

	return video_start_viper();
}

static VIDEO_UPDATE(mocapglf)
{
	static const rectangle area = { 0, 511, 0, 383 };
	int floor = voodoo_get_overlay_address(0) < 0x740000;
	int i;

	if (voodoo_update_monitor(0, golf_bitmap[floor], &area, floor, floor ? 0 : 384, floor))
		return;

	/* with OpenGL available the bitmap doesn't keep the previous image */
	for (i = 0; i < 2; ++i)
		if (i == floor || osd_gl_is_active())
			copybitmap(bitmap, golf_bitmap[i], i, i, 0, i ? 0 : 384, cliprect, TRANSPARENCY_NONE, 0);
	osd_gl_layer_write(cliprect->min_y, cliprect->max_y);
}

static ppc_config viper_ppc_config =
{
	PPC_MODEL_MPC8240,
	0x20, /* multiplier 2.0, the BIOS counts the time with a bus at 100 MHz */
	SDRAM_CLOCK
};

static MACHINE_DRIVER_START(viper)
	MDRV_CPU_ADD_TAG("main", PPC603, PCI_CLOCK * 6)
	MDRV_CPU_CONFIG(viper_ppc_config)
	MDRV_CPU_PROGRAM_MAP(viper_map, 0)

	MDRV_FRAMES_PER_SECOND(VIPER_REFRESH_RATE)
	MDRV_VBLANK_DURATION(VIPER_VBLANK_TIME)

	MDRV_MACHINE_START(viper)
	MDRV_MACHINE_RESET(viper)
	MDRV_NVRAM_HANDLER(timekeeper_0)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_RGB_DIRECT | VIDEO_SUPPORTS_OPENGL)
	MDRV_SCREEN_SIZE(640, 480)
	MDRV_VISIBLE_AREA(0, 511, 0, 383)
	MDRV_PALETTE_LENGTH(65536)
	MDRV_VIDEO_START(viper)
	MDRV_VIDEO_UPDATE(viper)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(viper_sound_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(sscope)
	MDRV_IMPORT_FROM(viper)

	MDRV_VIDEO_START(sscope)
	MDRV_VIDEO_UPDATE(sscope)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(mocapglf)
	MDRV_IMPORT_FROM(viper)

	MDRV_SCREEN_SIZE(512, 768)
	MDRV_VISIBLE_AREA(0, 511, 0, 767)
	MDRV_VIDEO_START(mocapglf)
	MDRV_VIDEO_UPDATE(mocapglf)
MACHINE_DRIVER_END

/* Inputs */

#define VIPER_DIP(BIT_, DEFAULT_, NAME_) \
	PORT_DIPNAME(BIT_, DEFAULT_, NAME_) \
	PORT_DIPSETTING(BIT_, DEF_STR(Off)) \
	PORT_DIPSETTING(0x00, DEF_STR(On))

static INPUT_PORTS_START(viper)
	PORT_START_TAG("IN0")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN2")
	VIPER_DIP(0x01, 0x01, "DIP4")
	VIPER_DIP(0x02, 0x02, "DIP3")
	VIPER_DIP(0x04, 0x04, "DIP2")
	VIPER_DIP(0x08, 0x08, "DIP1")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_SPECIAL) /* DS2430 */
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN) /* the screen is garbage if active */
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_UNKNOWN)

	/*
	 * The unknown bits of IN3, IN4 and IN5 are separate, as a PORT_MODIFY drops
	 * all the bits of the definition that it changes. Some enable the board tests.
	 */
	PORT_START_TAG("IN3")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_SERVICE_NO_TOGGLE(0x02, IP_ACTIVE_LOW)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN4")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN5")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("IN6")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN7")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("GUN0")
	PORT_BIT(0xffff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("GUN1")
	PORT_BIT(0xffff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("GUN2")
	PORT_BIT(0xffff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("GUN3")
	PORT_BIT(0xffff, IP_ACTIVE_LOW, IPT_UNUSED)

	/* the analog controls are signed values, with the center at 0x100 */
	PORT_START_TAG("AN0")
	PORT_BIT(0x1ff, 0x100, IPT_SPECIAL)

	PORT_START_TAG("AN1")
	PORT_BIT(0x1ff, 0x100, IPT_SPECIAL)

	PORT_START_TAG("AN2")
	PORT_BIT(0x1ff, 0x100, IPT_SPECIAL)

	PORT_START_TAG("AN3")
	PORT_BIT(0x1ff, 0x100, IPT_SPECIAL)

	/* position sensor of the player */
	PORT_START_TAG("POSX")
	PORT_BIT(0xff, 0x80, IPT_SPECIAL)

	PORT_START_TAG("POSY")
	PORT_BIT(0xff, 0x80, IPT_SPECIAL)

	/* punches on the pads */
	PORT_START_TAG("PUNCH")
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)

	/* sensor of the sword, only the center area is used, with Y for the depth */
	PORT_START_TAG("SWORDX")
	PORT_BIT(0xff, 0x80, IPT_SPECIAL)

	PORT_START_TAG("SWORDY")
	PORT_BIT(0xff, 0x80, IPT_SPECIAL)

	PORT_START_TAG("SWORDZ")
	PORT_BIT(0xff, 0x80, IPT_SPECIAL)

	PORT_START_TAG("SCOPE")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

static INPUT_PORTS_START(thrild2)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	PORT_DIPNAME(0x04, 0x00, "Calibrate Controls On Boot") /* the game crashes in the boot when this is on */
	PORT_DIPSETTING(0x04, DEF_STR(Yes))
	PORT_DIPSETTING(0x00, DEF_STR(No))
	PORT_DIPNAME(0x08, 0x00, "Memory Card Check On Boot")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))

	PORT_MODIFY("IN3")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Shift Down")

	PORT_MODIFY("IN4")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Shift Up")

	PORT_MODIFY("AN0")
	PORT_BIT(0x1ff, 0x100, IPT_PADDLE) PORT_MINMAX(0x038, 0x1c8) PORT_SENSITIVITY(50) PORT_KEYDELTA(20) PORT_NAME("Steering Wheel")

	PORT_MODIFY("AN1")
	PORT_BIT(0x1ff, 0x038, IPT_PEDAL) PORT_MINMAX(0x038, 0x1c8) PORT_SENSITIVITY(50) PORT_KEYDELTA(50) PORT_NAME("Gas Pedal")

	PORT_MODIFY("AN2")
	PORT_BIT(0x1ff, 0x038, IPT_PEDAL2) PORT_MINMAX(0x038, 0x1c8) PORT_SENSITIVITY(50) PORT_KEYDELTA(50) PORT_NAME("Brake Pedal")
INPUT_PORTS_END

static INPUT_PORTS_START(gticlub2)
	PORT_INCLUDE(thrild2)

	PORT_MODIFY("AN3")
	PORT_BIT(0x1ff, 0x038, IPT_PEDAL3) PORT_MINMAX(0x038, 0x1c8) PORT_SENSITIVITY(100) PORT_KEYDELTA(50) PORT_NAME("Handbrake Lever")
INPUT_PORTS_END

static INPUT_PORTS_START(gticlub2ea)
	PORT_INCLUDE(gticlub2)

	PORT_MODIFY("IN2")
	VIPER_DIP(0x02, 0x00, "DIP3") /* when it's off the game asks for a password */
INPUT_PORTS_END

static INPUT_PORTS_START(code1d)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	VIPER_DIP(0x01, 0x00, "DIP4") /* when it's off the game has only a blue screen */
	PORT_DIPNAME(0x04, 0x04, "Calibrate Controls On Boot") /* when it's off the analog controls don't work */
	PORT_DIPSETTING(0x04, DEF_STR(Yes))
	PORT_DIPSETTING(0x00, DEF_STR(No))
	PORT_DIPNAME(0x08, 0x00, "Memory Card Check On Boot")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))

	PORT_MODIFY("IN4")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Action")

	PORT_MODIFY("AN0")
	PORT_BIT(0x1ff, 0x100, IPT_PADDLE) PORT_MINMAX(0x038, 0x1c8) PORT_SENSITIVITY(50) PORT_KEYDELTA(20) PORT_NAME("Steering Wheel")

	PORT_MODIFY("AN1")
	PORT_BIT(0x1ff, 0x038, IPT_PEDAL) PORT_MINMAX(0x038, 0x1c8) PORT_SENSITIVITY(50) PORT_KEYDELTA(50) PORT_NAME("Gas Pedal")

	PORT_MODIFY("AN2")
	PORT_BIT(0x1ff, 0x038, IPT_PEDAL2) PORT_MINMAX(0x038, 0x1c8) PORT_SENSITIVITY(50) PORT_KEYDELTA(50) PORT_NAME("Brake Pedal")
INPUT_PORTS_END

static INPUT_PORTS_START(boxingm)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	PORT_DIPNAME(0x04, 0x04, "Calibrate Pads On Boot")
	PORT_DIPSETTING(0x04, DEF_STR(Yes))
	PORT_DIPSETTING(0x00, DEF_STR(No))

	PORT_MODIFY("IN4")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON7) PORT_NAME("Select Left")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON8) PORT_NAME("Select Right")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_NAME("Body Pad Left")

	PORT_MODIFY("IN5")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_NAME("Body Pad Right")

	PORT_MODIFY("POSX")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Body Left-Right")

	PORT_MODIFY("POSY")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Body Front-Rear")

	PORT_MODIFY("PUNCH")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Punch Pad Left Top")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Punch Pad Left Bottom")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("Punch Pad Right Top")
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("Punch Pad Right Bottom")
INPUT_PORTS_END

/* in pixels */
#define VIPER_GUN(X_, Y_, PLAYER_) \
	PORT_MODIFY(X_) \
	PORT_BIT(0x1ff, 255, IPT_LIGHTGUN_X) PORT_MINMAX(0, 511) PORT_SENSITIVITY(50) PORT_KEYDELTA(15) PORT_PLAYER(PLAYER_) \
	PORT_MODIFY(Y_) \
	PORT_BIT(0x1ff, 191, IPT_LIGHTGUN_Y) PORT_MINMAX(0, 383) PORT_SENSITIVITY(50) PORT_KEYDELTA(15) PORT_PLAYER(PLAYER_)

static INPUT_PORTS_START(jpark3)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN3")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_START2)

	PORT_MODIFY("IN4")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) PORT_NAME("P1 Trigger")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Trigger")

	PORT_MODIFY("IN5")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_SERVICE2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Escape Right")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Escape Left")

	VIPER_GUN("GUN0", "GUN1", 1)
	VIPER_GUN("GUN2", "GUN3", 2)
INPUT_PORTS_END

static INPUT_PORTS_START(p911)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	PORT_DIPNAME(0x04, 0x00, DEF_STR(Flip_Screen))
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
	PORT_DIPSETTING(0x04, DEF_STR(No))
	PORT_DIPNAME(0x08, 0x00, "Memory Card Check On Boot")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))

	PORT_MODIFY("IN4")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Trigger")

	/* the monitor is vertical */
	PORT_MODIFY("GUN0")
	PORT_BIT(0x1ff, 255, IPT_LIGHTGUN_Y) PORT_MINMAX(0, 511) PORT_SENSITIVITY(50) PORT_KEYDELTA(15)

	PORT_MODIFY("GUN1")
	PORT_BIT(0x1ff, 191, IPT_LIGHTGUN_X) PORT_MINMAX(0, 383) PORT_SENSITIVITY(50) PORT_KEYDELTA(15) PORT_REVERSE

	/* the second stick, because the first one and the mouse already move the gun */
	PORT_MODIFY("POSX")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK2_X) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Body Left-Right")

	PORT_MODIFY("POSY")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK2_Y) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Body Front-Rear")
INPUT_PORTS_END

static INPUT_PORTS_START(p9112)
	PORT_INCLUDE(p911)

	/* without the sensor the position comes from the inputs used as DIP switches, and the check at the boot fails */
	PORT_MODIFY("IN2")
	PORT_DIPNAME(0x08, 0x08, "Position Sensor")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))
INPUT_PORTS_END

static INPUT_PORTS_START(mocapglf)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN3")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Select Up")

	PORT_MODIFY("IN4")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_NAME("Select Down")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Select Left")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Select Right")
	PORT_DIPNAME(0x40, 0x40, "Show Diagnostics On Boot")
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
	PORT_DIPSETTING(0x40, DEF_STR(No))

	PORT_MODIFY("POSX")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Club Left-Right")

	PORT_MODIFY("POSY")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(60) PORT_NAME("Club Swing")
INPUT_PORTS_END

static INPUT_PORTS_START(mocapb)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	PORT_DIPNAME(0x08, 0x00, "Memory Card Check On Boot")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))

	PORT_MODIFY("IN4")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_NAME("Select Left")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_NAME("Select Right")

	PORT_MODIFY("PUNCH")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Left Straight")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Right Straight")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("Left Hook")
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("Right Hook")

	PORT_MODIFY("POSX")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Body Left-Right")

	PORT_MODIFY("POSY")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x01, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Body Front-Rear")
INPUT_PORTS_END

static INPUT_PORTS_START(sscopefh)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	VIPER_DIP(0x04, 0x00, "DIP2") /* when it's off the screen is static */
	PORT_DIPNAME(0x08, 0x00, "Memory Card Check On Boot")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))

	PORT_MODIFY("IN3")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_SERVICE2) PORT_NAME("Refill Key")
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_SPECIAL) /* hopper */

	PORT_MODIFY("IN4")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_COIN2) PORT_NAME("Credit 2 Pounds")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_COIN1) PORT_NAME("Credit 1 Pound")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN3) PORT_NAME("Credit 0.50 Pounds")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Trigger")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_COIN4) PORT_NAME("Credit 0.20 Pounds")

	/* the games ignore a position of 0, keeping the previous one */
	PORT_MODIFY("GUN0")
	PORT_BIT(0xfff, 0x800, IPT_LIGHTGUN_X) PORT_MINMAX(0x001, 0xfff) PORT_SENSITIVITY(200) PORT_KEYDELTA(30)

	PORT_MODIFY("GUN1")
	PORT_BIT(0xfff, 0x800, IPT_LIGHTGUN_Y) PORT_MINMAX(0x001, 0xfff) PORT_SENSITIVITY(200) PORT_KEYDELTA(30) PORT_REVERSE

	PORT_MODIFY("SCOPE")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Look in the Scope")
INPUT_PORTS_END

static INPUT_PORTS_START(sogeki)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	PORT_DIPNAME(0x08, 0x00, "Memory Card Check On Boot")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))

	PORT_MODIFY("IN3")
	PORT_DIPNAME(0x20, 0x00, "Cabinet Type") /* only E-Amusement boots */
	PORT_DIPSETTING(0x20, DEF_STR(Normal))
	PORT_DIPSETTING(0x00, "E-Amusement")

	PORT_MODIFY("IN4")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Trigger")

	/* the games ignore a position of 0, keeping the previous one */
	PORT_MODIFY("GUN0")
	PORT_BIT(0xfff, 0x800, IPT_LIGHTGUN_X) PORT_MINMAX(0x001, 0xfff) PORT_SENSITIVITY(200) PORT_KEYDELTA(30)

	PORT_MODIFY("GUN1")
	PORT_BIT(0xfff, 0x800, IPT_LIGHTGUN_Y) PORT_MINMAX(0x001, 0xfff) PORT_SENSITIVITY(200) PORT_KEYDELTA(30) PORT_REVERSE

	PORT_MODIFY("SCOPE")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Look in the Scope")
INPUT_PORTS_END

static INPUT_PORTS_START(sscopex)
	PORT_INCLUDE(sogeki)

	PORT_MODIFY("IN3")
	PORT_DIPNAME(0x20, 0x20, "Cabinet Type") /* only Normal boots */
	PORT_DIPSETTING(0x20, DEF_STR(Normal))
	PORT_DIPSETTING(0x00, "E-Amusement")
INPUT_PORTS_END

static INPUT_PORTS_START(tsurugi)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN4")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Shot")

	PORT_MODIFY("IN5")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Foot Pedal")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Sensor Grip")

	PORT_MODIFY("SWORDX")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x66, 0x9a) PORT_SENSITIVITY(100) PORT_KEYDELTA(4) PORT_NAME("Sword Left-Right")

	PORT_MODIFY("SWORDZ")
	PORT_BIT(0xff, 0x7c, IPT_AD_STICK_Y) PORT_MINMAX(0x48, 0xb0) PORT_SENSITIVITY(100) PORT_KEYDELTA(8) PORT_REVERSE PORT_NAME("Sword Up-Down")
INPUT_PORTS_END

static INPUT_PORTS_START(wcombat)
	PORT_INCLUDE(viper)

	PORT_MODIFY("IN2")
	VIPER_DIP(0x01, 0x00, "DIP4")
	PORT_DIPNAME(0x02, 0x02, "Mirror Screen X")
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
	PORT_DIPSETTING(0x02, DEF_STR(No))
	PORT_DIPNAME(0x04, 0x04, "Mirror Screen Y")
	PORT_DIPSETTING(0x00, DEF_STR(Yes))
	PORT_DIPSETTING(0x04, DEF_STR(No))
	PORT_DIPNAME(0x08, 0x00, "Memory Card Check On Boot")
	PORT_DIPSETTING(0x08, DEF_STR(On))
	PORT_DIPSETTING(0x00, DEF_STR(Off))

	PORT_MODIFY("IN3")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_START2)

	PORT_MODIFY("IN4")
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_UNKNOWN) /* flips the screen */
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) PORT_NAME("P1 Trigger")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Trigger")

	VIPER_GUN("GUN0", "GUN1", 1)
	VIPER_GUN("GUN2", "GUN3", 2)
INPUT_PORTS_END

/* two linked boards, for four players */
static INPUT_PORTS_START(wcombat4p)
	PORT_INCLUDE(wcombat)

	PORT_MODIFY("IN5")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_START4)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_START3)
INPUT_PORTS_END

/* ROMs */

SYSTEM_BIOS_START(kviper)
	SYSTEM_BIOS_ADD(0, "bios0", "GM941B01 (01/15/01)")
	SYSTEM_BIOS_ADD(1, "bios1", "GM941A01 (03/10/00)")
SYSTEM_BIOS_END

#define VIPER_BIOS \
	ROM_REGION64_BE(0x40000, REGION_USER1, 0) \
	ROMX_LOAD("941b01.u25", 0x00000, 0x40000, CRC(233e5159) SHA1(66ff268d5bf78fbfa48cdc3e1b08f8956cfd6cfb), ROM_BIOS(1)) \
	ROMX_LOAD("941a01.u25", 0x00000, 0x40000, CRC(df6f88d6) SHA1(2bc10e4fbec36573aa8b6878492d37665f074d87), ROM_BIOS(2))

ROM_START(kviper)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	/* presumably doesn't belong here */
	ROM_LOAD("ds2430.u3", 0x00, 0x28, CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
ROM_END

ROM_START(boxingm)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a45jaa_nvram.u39", 0x00000, 0x2000, CRC(c24e29fc) SHA1(efb6ecaf25cbdf9d8dfcafa85e38a195fa5ff6c4))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a45a02", 0, SHA1(9af2481f53de705ae48fad08d8dd26553667c2d0))
ROM_END

ROM_START(code1d)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430_code1d2.u3", 0x00, 0x28, BAD_DUMP CRC(817e725f) SHA1(0c36ddf1e0c4dc6f6b46ec73d3e86eb58247fa42))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("m48t58_uad.u39", 0x00000, 0x2000, CRC(22ef677d) SHA1(10b1e68d409edeca5af70aff1146b7373eeb3864))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("922d02", 0, SHA1(01f35e324c9e8567da0f51b3e68fff1562c32116))
ROM_END

ROM_START(code1db)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430_code1d.u3", 0x00, 0x28, BAD_DUMP CRC(fada04dd) SHA1(49bd4e87d48f0404a091a79354bbc09cde739f5c))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("m48t58_uab.u39", 0x00000, 0x2000, CRC(6059cdad) SHA1(67f9d9239c3e3ef8c967f26c45fa9201981ad848))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("922b02", 0, SHA1(4d288b5dcfab3678af662783e7083a358eee99ce))
ROM_END

ROM_START(gticlub2)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	/* both with non-default settings (check sound options for instance) */
	ROM_LOAD("nvram.u39", 0x00000, 0x2000, BAD_DUMP CRC(d0604e84) SHA1(18d1183f1331af3e655a56692eb7ab877b4bc239))
	ROM_LOAD("941jab_nvram.u39", 0x00000, 0x2000, BAD_DUMP CRC(6c4a852f) SHA1(2753dda42cdd81af22dc6780678f1ddeb3c62013))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("941b02", 0, SHA1(943bc9b1ea7273a8382b94c8a75010dfe296df14))
ROM_END

ROM_START(gticlub2ea)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, NO_DUMP)

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("941eaa_nvram.u39", 0x00000, 0x2000, BAD_DUMP CRC(5ee7004d) SHA1(92e0ce01049308f459985d466fbfcfac82f34a47))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("941a02", 0, SHA1(dd180ad92dd344b38f160e31833077e342cee38d)) /* with ATA id included */
ROM_END

ROM_START(jpark3)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("b41ebc_nvram.u39", 0x00000, 0x2000, CRC(55d1681d) SHA1(26868cf0d14f23f06b81f2df0b4186924439bb43))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("b41c02", 0, SHA1(fb6b0b43a6f818041d644bcd711f6a727348d3aa))
ROM_END

ROM_START(jpark3u)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("b41 ua rtc.u39", 0x00000, 0x1ff8, CRC(75fdda39) SHA1(6292ce0d32afdf6bde33ac7f1f07655fa17282f6))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("b41c02", 0, SHA1(fb6b0b43a6f818041d644bcd711f6a727348d3aa))
ROM_END

ROM_START(mocapglf)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, CRC(4d9d7178) SHA1(97215aa13136c1393363a0ebd1e5b885ca602293))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("b33uaa_nvram.u39", 0x00000, 0x2000, CRC(5eece882) SHA1(945e5e9882bd16513a2947f6823b985d51501fad))

	ROM_REGION(0x10000, REGION_USER5, 0)
	ROM_LOAD("kzkn1.bin", 0x00000, 0x10000, CRC(b87780d8) SHA1(bae84785d218daa9666143f08e2632ca1b7a4f72))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("b33a02", 0, SHA1(819d8fac5d2411542c1b989105cffe38a5545fc2))
ROM_END

ROM_START(mocapb)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a29aaa_nvram.u39", 0x000000, 0x2000, CRC(14b9fe68) SHA1(3c59e6df1bb46bc1835c13fd182b1bb092c08759)) /* supposed to be aab version? */

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a29b02", 0, SHA1(f0c04310caf2cca804fde20805eb30a44c5a6796)) /* missing bootloader */
ROM_END

ROM_START(mocapbj)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a29jaa_nvram.u39", 0x000000, 0x2000, CRC(2f7cdf27) SHA1(0b69d8728be12909e235268268a312982f81d46a))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a29a02", 0, SHA1(00afad399737652b3e17257c70a19f62e37f3c97))
ROM_END

ROM_START(p911)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a00aae_nvram.u39", 0x000000, 0x2000, BAD_DUMP CRC(9ecd75a3) SHA1(f9db35b91d4ef7fd61f21382fc62a6428d0b0c52))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a00uad02", 0, SHA1(6acb8dc41920e7025b87034a3a62b185ef0109d9)) /* Actually is AAE/KAE */
ROM_END

ROM_START(p911k)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a00kae_nvram.u39", 0x000000, 0x2000, BAD_DUMP CRC(157e0361) SHA1(a4e301f1c73d148b3c18c9c02b67692ffdd6a664))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a00uad02", 0, SHA1(6acb8dc41920e7025b87034a3a62b185ef0109d9)) /* Actually is AAE/KAE */
ROM_END

ROM_START(p911ac)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a00aac_nvram.u39", 0x000000, 0x2000, BAD_DUMP CRC(d65742ce) SHA1(20055c0b701c62b0f01cfe619d07bd9532cc3b45))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a00uac02", 0, SHA1(b268789416dbf8886118a634b911f0ee254970de)) /* a00uac02 and a00kac02 are the same image */
ROM_END

ROM_START(p911kc)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a00kac_nvram.u39", 0x000000, 0x2000, CRC(8ddc921c) SHA1(901538da237679fc74966a301278b36d1335671f))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a00kac02", 0, SHA1(b268789416dbf8886118a634b911f0ee254970de))
ROM_END

ROM_START(p911ud)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a00uad_nvram.u39", 0x000000, 0x2000, BAD_DUMP CRC(c4f44a70) SHA1(d7946606bf72ca7a6f391c4832205ae6fb1ebd95))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a00eaa02", 0, SHA1(81565a2dce2e2b0a7927078a784354948af1f87c)) /* Is actually UAD/EAD */
ROM_END

ROM_START(p911ed)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a00ead_nvram.u39", 0x000000, 0x2000, BAD_DUMP CRC(0314fc96) SHA1(cbf421bb37f0a122944fbccf8f4c80380c89e094))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a00eaa02", 0, SHA1(81565a2dce2e2b0a7927078a784354948af1f87c)) /* Is actually UAD/EAD */
ROM_END

ROM_START(p911j)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a00jaa_nvram.u39", 0x000000, 0x2000, CRC(9ecf70dc) SHA1(4769a99b0cc28563e219860b8d480f32d1e21f60))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a00jac02", 0, SHA1(d962d3a8ea84c380767d0fe336296911c289c224))
ROM_END

ROM_START(p9112)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER4, ROMREGION_ERASE00) /* dongle */
	ROM_LOAD("ds2430_p9112.u3", 0x00, 0x28, CRC(d745c6ee) SHA1(065c9d0df1703b3bbb53a07f4923fdee3b16f80e))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("b11uad_nvram.u39", 0x000000, 0x2000, CRC(cda37033) SHA1(a94524824f21a0106928b4fe01d86f967bd5aa82))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("b11a02", 0, SHA1(57665664321b78c1913d01f0d2c0b8d3efd42e04))
ROM_END

ROM_START(sscopex)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, CRC(e4f44830) SHA1(97a43ae1605b59ffc57b59608f46e6258dcee5ba))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a13eaa_nvram.u39", 0x000000, 0x2000, CRC(7b0e1ac8) SHA1(1ea549964539e27f87370e9986bfa44eeed037cd))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a13c02", 0, SHA1(d740784fa51a3f43695ea95e23f92ef05f43284a))
ROM_END

ROM_START(sscopexu)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, CRC(427a65ef) SHA1(745e951715ece9f60898b7ed4809e69558145d2d))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a13uaa_nvram.u39", 0x000000, 0x2000, CRC(7b0e1ac8) SHA1(1ea549964539e27f87370e9986bfa44eeed037cd))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a13c02", 0, SHA1(d740784fa51a3f43695ea95e23f92ef05f43284a))
ROM_END

ROM_START(sogeki)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, CRC(771d8256) SHA1(afd89ae2d196fe40174bba46581d1eb5c2302932))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("nvram.u39", 0x000000, 0x2000, CRC(2f325c55) SHA1(0bc44f40f981a815c8ce64eae95ae55db510c565))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a13b02", 0, SHA1(c25a61b76d365794c2da4a9e7de88a5519e944ec))
ROM_END

ROM_START(sscopefh)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, CRC(9271c24f) SHA1(f194fea15969b322c96cce8f0335dccd3475a3e6))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("nvram.u39", 0x000000, 0x2000, CRC(2dd07bdf) SHA1(dadc189625e11c98f68afd988700a842c78b0ca7))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("ccca02", 0, SHA1(ec0d9a1520f17c73750de71dba8b31bc8c9d0409))
ROM_END

ROM_START(thrild2)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a41ebb_nvram.u39", 0x00000, 0x2000, CRC(22f59ac0) SHA1(e14ea2ba95b72edf0a3331ab82c192760bfdbce3))
	/* a41eba_nvram == a41ebb_nvram */

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a41b02", 0, SHA1(0426f4bb9001cf457f44e2c22e3d7575b8049aa3))
ROM_END

ROM_START(thrild2j)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a41jaa_nvram.u39", 0x00000, 0x2000, CRC(d56226d5) SHA1(085f40816befde993069f56fdd5f8bd6ccfcf301))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a41a02", 0, SHA1(bbb71e23bddfa07dfa30b6565a35befd82b055b8)) /* same as Asian version */
ROM_END

ROM_START(thrild2a)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a41aaa_nvram.u39", 0x00000, 0x2000, CRC(d5de9b8e) SHA1(768bcd46a6ad20948f60f5e0ecd2f7b9c2901061))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a41a02", 0, SHA1(bbb71e23bddfa07dfa30b6565a35befd82b055b8))
ROM_END

ROM_START(thrild2c)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("941eaa_nvram.u39", 0x00000, 0x2000, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a41c02", 0, BAD_DUMP SHA1(ab3020e8709768c0fd2467573e92b679a05944e5))
ROM_END

ROM_START(tsurugi)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a30eab_nvram.u39", 0x00000, 0x2000, CRC(c123342c) SHA1(55416767608fe0311a362854a16b214b04435a31))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a30b02", 0, SHA1(d2be83b7323c365ba445de7697c3fb8eb83d0212))
ROM_END

ROM_START(tsurugij)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("a30jac_nvram.u39", 0x00000, 0x2000, BAD_DUMP CRC(0e2c0e61) SHA1(d77670e214f618652e67fa91e644750894a0c5c7))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("a30c02", 0, SHA1(533b5669b00884a800df9ba29651777a76559862))
ROM_END

ROM_START(wcombat)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("wcombat_nvram.u39", 0x00000, 0x2000, CRC(4f8b5858) SHA1(68066241c6f9db7f45e55b3c5da101987f4ce53c))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("c22d02", 0, SHA1(69a24c9e36b073021d55bec27d89fcc0254a60cc)) /* chs 978,8,32 */
ROM_END

ROM_START(wcombatk)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, NO_DUMP)

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("wcombatk_nvram.u39", 0x00000, 0x2000, CRC(ebd4d645) SHA1(2fa7e2c6b113214f3eb1900c8ceef4d5fcf0bb76))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("c22c02", 0, BAD_DUMP SHA1(8bd1dfbf926ad5b28fa7dafd7e31c475325ec569))
ROM_END

ROM_START(wcombatu)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, NO_DUMP)

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("warzaid u39 c22d02", 0x00000, 0x2000, CRC(71744990) SHA1(19ed07572f183e7b3a712704ebddf7a848c48a78))

	DISK_REGION(REGION_DISKS)
	/* CHD image provided had evidence of being altered by Windows, probably was put in a Windows machine without write protection hardware (bad idea) */
	/* label was the same as this, so this should be a clean and correct version. */
	DISK_IMAGE("c22d02", 0, SHA1(69a24c9e36b073021d55bec27d89fcc0254a60cc)) /* chs 978,8,32 */
ROM_END

ROM_START(wcombatj)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("wcombatj_nvram.u39", 0x00000, 0x2000, CRC(bd8a6640) SHA1(2d409197ef3fb07d984d27fa943f29c7a711d715))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("c22a02", 0, SHA1(7200c7c436491fd8027d6d7139a80ee3b984697b)) /* chs 978,8,32 */
ROM_END

ROM_START(xtrial)
	VIPER_BIOS

	ROM_REGION(0x28, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD("ds2430.u3", 0x00, 0x28, BAD_DUMP CRC(f1511505) SHA1(ed7cd9b2763b3e377df9663943160f9871f65105))

	ROM_REGION(0x2000, REGION_USER3, ROMREGION_ERASE00)
	ROM_LOAD("b4xjab_nvram.u39", 0x00000, 0x2000, CRC(33708a93) SHA1(715968e3c9c15edf628fa6ac655dc0864e336c6c))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("b4xb02", 0, SHA1(d8d54f3f16b762bf0187fe29b2f8696015c0a940))
ROM_END

static struct ide_interface viper_ide_interface = { 0 };

/* erased DS2430 with a fake serial number, for the sets without the dump of the one on the board */
static const UINT8 ds2430_blank[0x28] = {
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0x14, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x47
};

static DRIVER_INIT(kviper)
{
	const UINT8* ds2430 = memory_region(REGION_USER2);

	has_cf_card = 0;
	has_dongle = 0;
	has_sensor = 0;
	has_pads = 0;
	has_gloves = 0;
	has_scope = 0;
	has_scope_clock = 0;
	memset(&gun, 0, sizeof(gun));
	has_sword = 0;
	has_golf = 0;
	motor_check = MOTOR_CHECK_NONE;
	timekeeper_init(0, TIMEKEEPER_M48T58, memory_region(REGION_USER3));
	ds2430a_init(0, 1, ds2430 ? ds2430 : ds2430_blank);
}

/*
 * Contents of the battery backed memory.
 *
 * The dumped memories don't contain the calibration of the rifle and the setup of
 * the clock, and some of them are of another version of the game. Without these data
 * the games stop at the boot, asking to enter in the test mode. Each table is a list
 * of offset, size and data, ended by 0xff. The blocks end with a checksum, that for
 * the empty ones of Silent Scope is 0x79ac.
 */
/* first copy, the second one is at 0x7e8 */
static const UINT8 sscope_nvram[] = {
	0x00, 0x40, 14,
	0xff, 0xff, 0xf0, 0x01, 0x07, 0xff, 0x00, 0x00, 0x00, 0x00, 0x0f, 0xff, 0x07, 0xff,
	0x00, 0x66, 2, 0x6d, 0xad,
	0x03, 0x98, 36,
	0xfa, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x33, 0x00, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0x0c,
	0x00, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0x0b, 0x00, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x00, 0x06,
	0x00, 0x00, 0x01, 0x67,
	0x06, 0x72, 2, 0x7e, 0x41,
	0xff
};

static const UINT8 sscopex_nvram[] = {
	0x00, 0x0a, 5, 0x45, 0x41, 0x41, 0x00, 0xdf,
	0x1f, 0x4a, 5, 0x45, 0x41, 0x41, 0x00, 0xdf,
	0xff
};

/* only the second copy, with the ranking empty */
static const UINT8 sogeki_nvram[] = {
	0x1f, 0x40, 16,
	0x47, 0x45, 0x41, 0x31, 0x33, 0x00, 0x00, 0x00, 0x20, 0x01, 0x4a, 0x52, 0x41, 0x00, 0xda, 0x35,
	0x08, 0x28, 14,
	0xff, 0xff, 0xf0, 0x01, 0x07, 0xff, 0x00, 0x00, 0x00, 0x00, 0x0f, 0xff, 0x07, 0xff,
	0x08, 0x4a, 6, 0x53, 0x53, 0x33, 0x00, 0x6d, 0xad,
	0x08, 0x54, 6, 0x53, 0x53, 0x33, 0x00, 0x79, 0xac,
	0x0b, 0x80, 36,
	0x09, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x3b, 0x00, 0x00, 0x00, 0x12, 0x00, 0x00, 0x00, 0x03,
	0x00, 0x00, 0x00, 0x1b, 0x00, 0x00, 0x00, 0x0b, 0x00, 0x00, 0x00, 0x7e, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x01, 0x68,
	0x0e, 0x56, 6, 0x53, 0x53, 0x33, 0x00, 0x6f, 0x4f,
	0x0e, 0x84, 28,
	0x02, 0x01, 0x00, 0x00, 0x00, 0x01, 0x14, 0x03, 0x00, 0x02, 0x01, 0x00, 0x08, 0x01, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x32, 0x32, 0x00, 0x53, 0x53, 0x33, 0x00, 0x28, 0x72,
	0x0e, 0xb0, 6, 0x53, 0x53, 0x33, 0x00, 0x79, 0xac,
	0x0e, 0xb8, 6, 0x33, 0x33, 0x33, 0x33, 0x33, 0x33,
	0x0e, 0xc2, 6, 0x53, 0x53, 0x33, 0x00, 0xe0, 0x12,
	0x12, 0x32, 6, 0x53, 0x53, 0x33, 0x00, 0x79, 0xac,
	0x14, 0xea, 6, 0x53, 0x53, 0x33, 0x00, 0x79, 0xac,
	0xff
};

static const UINT8 sscopefh_nvram[] = {
	0x00, 0x40, 14,
	0xff, 0xff, 0xf0, 0x01, 0x07, 0xff, 0x00, 0x00, 0x00, 0x00, 0x0f, 0xff, 0x07, 0xff,
	0x00, 0x62, 6, 0x53, 0x53, 0x33, 0x00, 0x6d, 0xad,
	0x00, 0x6c, 6, 0x53, 0x53, 0x33, 0x00, 0x79, 0xac,
	0x00, 0x7b, 7, 0x01, 0x53, 0x53, 0x33, 0x00, 0x79, 0xab,
	0x08, 0x98, 14,
	0xff, 0xff, 0xf0, 0x01, 0x07, 0xff, 0x00, 0x00, 0x00, 0x00, 0x0f, 0xff, 0x07, 0xff,
	0x08, 0xba, 6, 0x53, 0x53, 0x33, 0x00, 0x6d, 0xad,
	0x08, 0xc4, 6, 0x53, 0x53, 0x33, 0x00, 0x79, 0xac,
	0x08, 0xd3, 7, 0x01, 0x53, 0x53, 0x33, 0x00, 0x79, 0xab,
	0xff
};

static const UINT8 p911j_nvram[] = {
	0x00, 0x84, 32,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01,
	0x00, 0xf3, 9, 0x01, 0xff, 0xff, 0xff, 0x2b, 0xff, 0xff, 0xff, 0xd9,
	0x01, 0x44, 4, 0x2d, 0xe0, 0x00, 0x00,
	0x02, 0x88, 6, 0xdd, 0x07, 0x97, 0x2c, 0x01, 0x01,
	0x02, 0x98, 2, 0xb5, 0x2c,
	0x08, 0xd4, 2, 0xff, 0xff,
	0x09, 0x44, 2, 0x49, 0xd3,
	0xff
};

/* pattern of the ranking */
static const UINT8 p911j_ranking[40] = {
	0x34, 0xe0, 0x6a, 0x30, 0x38, 0x70, 0x2b, 0x5c, 0x28, 0xe3, 0x6c, 0x88, 0x30, 0x04, 0xed, 0xb4,
	0x38, 0xa5, 0x2e, 0xe0, 0x01, 0x20, 0x30, 0x0c, 0x48, 0x02, 0xb1, 0x38, 0x20, 0xa0, 0x32, 0x64,
	0x48, 0xe5, 0x33, 0x90, 0x58, 0x40, 0xb4, 0xbc
};

static const UINT8 code1db_nvram[] = {
	0x03, 0x70, 1, 0x01,
	0x03, 0x9b, 29,
	0x30, 0x00, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x0c, 0x00, 0x00, 0x00, 0x1b, 0x00, 0x00, 0x00,
	0x0c, 0x00, 0x00, 0x00, 0x1a, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00, 0x01, 0x67,
	0x05, 0x42, 2, 0x08, 0x47,
	0xff
};

static const UINT8 wcombatu_nvram[] = {
	0x00, 0xe8, 4, 0xff, 0x3c, 0xff, 0xdd,
	0x01, 0x64, 2, 0xe2, 0x14,
	0xff
};

static void nvram_patch(const UINT8* patch, int delta)
{
	UINT8* nvram = memory_region(REGION_USER3);

	while (*patch != 0xff) {
		int offset = (patch[0] << 8) | patch[1];
		memcpy(nvram + offset + delta, patch + 3, patch[2]);
		patch += 3 + patch[2];
	}
}

static int viper_nvram_word(int offset)
{
	const UINT8* nvram = memory_region(REGION_USER3);

	return (nvram[offset] << 8) | nvram[offset + 1];
}

/**
 * Set the clock as configured in a copy of the memory of Police 911
 */
static void p911_nvram_clock(UINT8* nvram)
{
	int sum = ((nvram[0x944] << 8) | nvram[0x945]) + 0x49d3;

	nvram[0x28c] = nvram[0x28d] = 1;
	nvram[0x298] = 0xb5;
	nvram[0x299] = 0x2c;
	nvram[0x944] = sum >> 8;
	nvram[0x945] = sum;
}

static DRIVER_INIT(viper)
{
	init_kviper();
	has_cf_card = 1;
	ide_controller_init(0, &viper_ide_interface);
}

static DRIVER_INIT(code1d)
{
	init_viper();
	motor_check = MOTOR_CHECK_WAIT;
}

static DRIVER_INIT(code1db)
{
	UINT8* nvram = memory_region(REGION_USER3);

	/* the clock isn't set, and the income data is of a long use, around the header at 0x534 */
	memset(nvram + 0x39b, 0, 0x534 - 0x39b);
	memset(nvram + 0x542, 0, 0x82c - 0x542);
	memset(nvram + 0x139b, 0, 0x534 - 0x39b);
	memset(nvram + 0x1542, 0, 0x82c - 0x542);
	nvram_patch(code1db_nvram, 0);
	nvram_patch(code1db_nvram, 0x1000);
	init_code1d();
}

static DRIVER_INIT(sensor)
{
	init_viper();
	has_sensor = 1;
	gun.count = 1;
	gun.scale = 120;
	gun.offset_x[0] = (INT16)viper_nvram_word(0xf6);
	gun.offset_y[0] = (INT16)viper_nvram_word(0xfa);
}

static DRIVER_INIT(jpark3)
{
	init_viper();
	gun.count = 2;
	gun.scale = 121;
	/* the default calibration, as the dumped memory doesn't have one */
	gun.offset_x[0] = -220;
	gun.offset_y[0] = -38;
	gun.offset_x[1] = -251;
	gun.offset_y[1] = -45;
}

static DRIVER_INIT(wcombat)
{
	int i;

	init_viper();
	gun.count = 2;
	gun.scale = 124;
	for (i = 0; i < 2; ++i) {
		gun.offset_x[i] = (INT16)viper_nvram_word(0xd8 + i * 0x10);
		gun.offset_y[i] = (INT16)viper_nvram_word(0xda + i * 0x10);
	}
}

static DRIVER_INIT(wcombatu)
{
	/* set the calibration of the player 2 as the player 1 */
	nvram_patch(wcombatu_nvram, 0);
	nvram_patch(wcombatu_nvram, 0xffc);
	init_wcombat();
}

static DRIVER_INIT(p911)
{
	UINT8* nvram = memory_region(REGION_USER3);

	p911_nvram_clock(nvram);
	p911_nvram_clock(nvram + 0xffc);
	init_sensor();
}

static DRIVER_INIT(p911j)
{
	UINT8* nvram = memory_region(REGION_USER3);
	int i;

	/* the dump is of the version JAA */
	for (i = 0x148; i < 0x288; ++i)
		nvram[i] = p911j_ranking[(i - 0x148) % 40];
	memset(nvram + 0x288, 0, 0x1ff0 - 0x288);
	nvram_patch(p911j_nvram, 0);
	init_sensor();
}

static DRIVER_INIT(boxingm)
{
	init_sensor();
	has_pads = 1;
}

static DRIVER_INIT(mocapb)
{
	init_sensor();
	has_gloves = 1;
}

static DRIVER_INIT(sscope)
{
	nvram_patch(sscope_nvram, 0);
	nvram_patch(sscope_nvram, 0x7e8);
	init_viper();
	has_scope = 1;
}

static DRIVER_INIT(sscopex)
{
	/* the dump is of the USA version */
	nvram_patch(sscopex_nvram, 0);
	init_sscope();
}

static DRIVER_INIT(sogeki)
{
	/* the dump is of the version JAA */
	memset(memory_region(REGION_USER3), 0, 0x2000);
	nvram_patch(sogeki_nvram, 0);
	init_viper();
	has_scope = 1;
}

static DRIVER_INIT(sscopefh)
{
	nvram_patch(sscopefh_nvram, 0);
	init_viper();
	has_scope = 1;
	has_scope_clock = 1;
}

static DRIVER_INIT(tsurugi)
{
	init_viper();
	has_sword = 1;
}

static DRIVER_INIT(mocapglf)
{
	init_viper();
	has_golf = 1;
}

static DRIVER_INIT(p9112)
{
	init_sensor();
	has_dongle = 1;
	ds2430a_init(1, 1, memory_region(REGION_USER4));
}

GAMEB(1999, kviper, 0, kviper, viper, viper, kviper, ROT0, "Konami", "Konami Viper BIOS", NOT_A_DRIVER | GAME_IS_BIOS)
GAMEB(2001, boxingm, kviper, kviper, viper, boxingm, boxingm, ROT0, "Konami", "Boxing Mania: Ashita no Joe (ver JAA)", GAME_SUPPORTS_SAVE)
GAMEB(2000, code1d, kviper, kviper, viper, code1d, code1d, ROT0, "Konami", "Code One Dispatch Ver 1.21 (ver UAD)", GAME_SUPPORTS_SAVE)
GAMEB(2000, code1db, code1d, kviper, viper, code1d, code1db, ROT0, "Konami", "Code One Dispatch Ver 1.16 (ver UAB)", GAME_SUPPORTS_SAVE)
GAMEB(2000, gticlub2, kviper, kviper, viper, gticlub2, viper, ROT0, "Konami", "GTI Club: Corso Italiano (ver JAB)", GAME_SUPPORTS_SAVE)
GAMEB(2000, gticlub2ea, gticlub2, kviper, viper, gticlub2ea, viper, ROT0, "Konami", "Driving Party: Racing in Italy (ver EAA)", GAME_SUPPORTS_SAVE)
GAMEB(2001, jpark3, kviper, kviper, viper, jpark3, jpark3, ROT0, "Konami", "Jurassic Park III (ver EBC)", GAME_SUPPORTS_SAVE)
GAMEB(2001, jpark3u, jpark3, kviper, viper, jpark3, jpark3, ROT0, "Konami", "Jurassic Park III (ver UBC)", GAME_SUPPORTS_SAVE)
GAMEB(2001, mocapglf, kviper, kviper, mocapglf, mocapglf, mocapglf, ROT90, "Konami", "Mocap Golf (ver EAA:B)", GAME_SUPPORTS_SAVE)
GAMEB(2001, mocapb, kviper, kviper, viper, mocapb, mocapb, ROT90, "Konami", "Mocap Boxing (ver AAB)", GAME_SUPPORTS_SAVE)
GAMEB(2001, mocapbj, mocapb, kviper, viper, mocapb, mocapb, ROT90, "Konami", "Mocap Boxing (ver JAA)", GAME_SUPPORTS_SAVE)
GAMEB(2000, p911, kviper, kviper, viper, p911, p911, ROT90, "Konami", "The Keisatsukan: Shinjuku 24-ji (ver AAE)", GAME_SUPPORTS_SAVE)
GAMEB(2000, p911k, p911, kviper, viper, p911, p911, ROT90, "Konami", "The Keisatsukan: Shinjuku 24-ji (ver KAE)", GAME_SUPPORTS_SAVE)
GAMEB(2000, p911ac, p911, kviper, viper, p911, p911, ROT90, "Konami", "The Keisatsukan: Shinjuku 24-ji (ver AAC)", GAME_SUPPORTS_SAVE)
GAMEB(2000, p911kc, p911, kviper, viper, p911, p911, ROT90, "Konami", "The Keisatsukan: Shinjuku 24-ji (ver KAC)", GAME_SUPPORTS_SAVE)
GAMEB(2000, p911ud, p911, kviper, viper, p911, p911, ROT90, "Konami", "Police 911 (ver UAD)", GAME_SUPPORTS_SAVE)
GAMEB(2000, p911ed, p911, kviper, viper, p911, p911, ROT90, "Konami", "Police 24/7 (ver EAD)", GAME_SUPPORTS_SAVE)
GAMEB(2000, p911j, p911, kviper, viper, p911, p911j, ROT90, "Konami", "The Keisatsukan: Shinjuku 24-ji (ver JAE)", GAME_SUPPORTS_SAVE)
GAMEB(2001, p9112, kviper, kviper, viper, p9112, p9112, ROT90, "Konami", "Police 911 2 (VER. UAA:B)", GAME_SUPPORTS_SAVE)
GAMEB(2001, sscopex, kviper, kviper, sscope, sscopex, sscopex, ROT0, "Konami", "Silent Scope EX (ver EAC 1.20)", GAME_SUPPORTS_SAVE)
GAMEB(2001, sscopexu, sscopex, kviper, sscope, sscopex, sscope, ROT0, "Konami", "Silent Scope EX (ver UAC 1.20)", GAME_SUPPORTS_SAVE)
GAMEB(2001, sogeki, sscopex, kviper, sscope, sogeki, sogeki, ROT0, "Konami", "Sogeki (ver JRB 1.01)", GAME_SUPPORTS_SAVE)
GAMEB(2002, sscopefh, kviper, kviper, sscope, sscopefh, sscopefh, ROT0, "Konami", "Silent Scope Fortune Hunter (ver EAA)", GAME_SUPPORTS_SAVE)
GAMEB(2001, thrild2, kviper, kviper, viper, thrild2, viper, ROT0, "Konami", "Thrill Drive 2 (ver EBB)", GAME_SUPPORTS_SAVE)
GAMEB(2001, thrild2j, thrild2, kviper, viper, gticlub2, viper, ROT0, "Konami", "Thrill Drive 2 (ver JAA)", GAME_SUPPORTS_SAVE)
GAMEB(2001, thrild2a, thrild2, kviper, viper, gticlub2, viper, ROT0, "Konami", "Thrill Drive 2 (ver AAA)", GAME_SUPPORTS_SAVE)
GAMEB(2001, thrild2c, thrild2, kviper, viper, thrild2, viper, ROT0, "Konami", "Thrill Drive 2 (ver EAA)", GAME_NOT_WORKING)
GAMEB(2002, tsurugi, kviper, kviper, viper, tsurugi, tsurugi, ROT0, "Konami", "Tsurugi (ver EAB)", GAME_SUPPORTS_SAVE)
GAMEB(2002, tsurugij, tsurugi, kviper, viper, tsurugi, tsurugi, ROT0, "Konami", "Tsurugi (ver JAC)", GAME_SUPPORTS_SAVE)
GAMEB(2002, wcombat, kviper, kviper, viper, wcombat4p, wcombat, ROT0, "Konami", "World Combat (ver AAD:B)", GAME_SUPPORTS_SAVE)
GAMEB(2002, wcombatk, wcombat, kviper, viper, wcombat4p, wcombat, ROT0, "Konami", "World Combat (ver KBC:B)", GAME_SUPPORTS_SAVE)
GAMEB(2002, wcombatu, wcombat, kviper, viper, wcombat, wcombatu, ROT0, "Konami", "World Combat / Warzaid (ver UCD:B)", GAME_SUPPORTS_SAVE)
GAMEB(2002, wcombatj, wcombat, kviper, viper, wcombat4p, wcombat, ROT0, "Konami", "World Combat (ver JAA)", GAME_NOT_WORKING)
GAMEB(2002, xtrial, kviper, kviper, viper, gticlub2, viper, ROT0, "Konami", "Xtrial Racing (ver JAB)", GAME_SUPPORTS_SAVE)

