// license:BSD-3-Clause
// copyright-holders:R. Belmont, Ville Linde
/*
 * Functions emulating various aspects of the Model 3 hardware
 */

/*
 * Differences from MAME:
 *
 * Written in C, with the RTC-72421 as a read only clock with the time of the
 * emulation, and with the ASIC IDs available again after a reset of the TAP.
 */

#include "driver.h"
#include "includes/model3.h"
#include <time.h>

static int m3_step;

/*
 * TAP Finite State Machine
 *
 * Y are states and X are outgoing paths. Constructed from information on page
 * 167 of the 3D-RAM manual.
 */

#define NEXT(new_state) fsm[state][new_state]

static INT32 state; /* current state */
static INT32 fsm[][2] = {
	{ 1, 0 }, /* 0  Test-Logic/Reset */
	{ 1, 2 }, /* 1  Run-Test/Idle */
	{ 3, 9 }, /* 2  Select-DR-Scan */
	{ 4, 5 }, /* 3  Capture-DR */
	{ 4, 5 }, /* 4  Shift-DR */
	{ 6, 8 }, /* 5  Exit1-DR */
	{ 6, 7 }, /* 6  Pause-DR */
	{ 4, 8 }, /* 7  Exit2-DR */
	{ 1, 2 }, /* 8  Update-DR */
	{ 10, 0 }, /* 9  Select-IR-Scan */
	{ 11, 12 }, /* 10 Capture-IR */
	{ 11, 12 }, /* 11 Shift-IR */
	{ 13, 15 }, /* 12 Exit1-IR */
	{ 13, 14 }, /* 13 Pause-IR */
	{ 11, 15 }, /* 14 Exit2-IR */
	{ 1, 2 } /* 15 Update-IR */
};

/* TAP Registers */

static UINT64 ir; /* instruction register (46 bits) */

static UINT8 id_data[32]; /* ASIC ID code data buffer */
static INT32 id_size; /* size of ID data in bits */
/* static INT32      ptr;                    // current bit ptr for data */

static int tdo; /* bit shifted out to TDO */

/**
 * Inserts a bit into an arbitrarily long bit field. Bit 0 is assumed to be
 * the MSB of the first byte in the buffer.
 */
static void insert_bit(UINT8* buf, INT32 bit_num, INT32 bit)
{
	INT32 bit_in_byte;

	bit_in_byte = 7 - (bit_num & 7);

	buf[bit_num / 8] &= ~(1 << bit_in_byte);
	buf[bit_num / 8] |= (bit << bit_in_byte);
}

/**
 * Inserts a 32-bit ID code into the ID bit field.
 */
static void insert_id(UINT32 id, INT32 start_bit)
{
	INT32 i;

	for (i = 31; i >= 0; i--)
		insert_bit(id_data, start_bit++, (id >> i) & 1);
}

/**
 * Shifts the data buffer right (towards LSB at byte 0) by 1 bit. The size of
 * the number of bits must be specified. The bit shifted out of the LSB is
 * returned.
 */
static int shift(UINT8* data, INT32 num_bits)
{
	INT32 i;
	int shift_out, shift_in;

	/* This loop takes care of all the fully-filled bytes */

	shift_in = 0;
	shift_out = 0;
	for (i = 0; i < num_bits / 8; i++) {
		shift_out = data[i] & 1;
		data[i] >>= 1;
		data[i] |= (shift_in << 7);
		shift_in = shift_out; /* carry over to next element's MSB */
	}

	/* Take care of the last partial byte (if there is one) */

	if ((num_bits & 7) != 0) {
		shift_out = (data[i] >> (8 - (num_bits & 7))) & 1;
		data[i] >>= 1;
		data[i] |= (shift_in << 7);
	}

	return shift_out;
}

/**
 * Int tap_read(void);
 *
 * Reads TDO.
 *
 * Returns:
 *      TDO.
 */
int model3_tap_read(void)
{
	return tdo;
}

/**
 * Loads the ASIC IDs in the data register.
 *
 * The ID sequence is Jupiter, Mercury, Venus, Earth, Mars, and Mars again. The
 * steps have different chip revisions, hence the different IDs.
 *
 * On Step 1.5 and 1.0, the instruction 0x0C631F8C7FFE is used to retrieve the
 * ID codes. The Step 2.0 uses also the state of the TAP after a reset. Because
 * of this the IDs are loaded in both the cases.
 */
static void tap_set_asic_ids(void)
{
	memset(id_data, 0, sizeof(id_data));

	if (m3_step == 0x10) {
		insert_id(0x116C7057, 1 + 0 * 32);
		insert_id(0x216C3057, 1 + 1 * 32);
		insert_id(0x116C4057, 1 + 2 * 32);
		insert_id(0x216C5057, 1 + 3 * 32);
		insert_id(0x116C6057, 1 + 4 * 32 + 1);
		insert_id(0x116C6057, 1 + 5 * 32 + 1);
	} else if (m3_step == 0x15) {
		insert_id(0x316C7057, 1 + 0 * 32);
		insert_id(0x316C3057, 1 + 1 * 32);
		insert_id(0x216C4057, 1 + 2 * 32); /* Lost World may to use 0x016C4057 */
		insert_id(0x316C5057, 1 + 3 * 32);
		insert_id(0x216C6057, 1 + 4 * 32 + 1);
		insert_id(0x216C6057, 1 + 5 * 32 + 1);
	} else {
		insert_id(0x416C7057, 1 + 0 * 32);
		insert_id(0x416C3057, 1 + 1 * 32);
		insert_id(0x316C4057, 1 + 2 * 32);
		insert_id(0x416C5057, 1 + 3 * 32);
		insert_id(0x316C6057, 1 + 4 * 32 + 1);
		insert_id(0x316C6057, 1 + 5 * 32 + 1);
	}

	id_size = 197;
}

/**
 * Writes to the TAP. State changes only occur on the rising edge of the clock
 * (tck = 1.)
 *
 * Parameters:
 *      tck  = Clock.
 *      tms  = Test mode select.
 *      tdi  = Serial data input. Must be 0 or 1 only!
 *      trst = Reset.
 */
void model3_tap_write(int tck, int tms, int tdi, int trst)
{
	int i;

	if (!tck)
		return;

	state = NEXT(tms);

	switch (state) {
	case 0 : /* Test-Logic-Reset */
		/* the reset selects the IDs, and Daytona 2 reads them multiple times in this way */
		ir = 0;
		tap_set_asic_ids();
		break;

	case 3 : /* Capture-DR */
		if (ir == U64(0x000023fffffffffe)) {
			UINT64 res = U64(0x0040000000);

			memset(id_data, 0, sizeof(id_data));
			id_size = 41;
			for (i = 0; i < 42; ++i)
				insert_bit(id_data, i, (res >> (41 - i)) & 1);
		} else if (ir == U64(0x00000c631f8c7ffe))
			tap_set_asic_ids();
		break;

	case 4 : /* Shift-DR */
		tdo = shift(id_data, id_size);
		break;

	case 10 : /* Capture-IR */
		/* load lower 2 bits with 01 as per IEEE 1149.1-1990 */
		ir = 1;
		break;

	case 11 : /* Shift-IR */
		/* shift IR towards output and load in new data from TDI */
		tdo = ir & 1; /* shift LSB to output */
		ir >>= 1;
		ir |= (UINT64)tdi << 45;
		break;

	case 15 : /* Update-IR */
		/* technically, this should occur on the falling edge of TCK */
		ir &= U64(0x3fffffffffff);
		break;

	default :
		break;
	}
}

/**
 * Resets the TAP (simulating a power up or SCAN_RST signal.)
 *
 * step = BCD hardware rev.  0x10 for 1.0, 0x15 for 1.5, 0x20 for 2.0, etc.
 */
void model3_tap_reset(int step)
{
	m3_step = step;
	state = 0; /* test-logic/reset */
	ir = 0;
	tdo = 0;
	tap_set_asic_ids();
}

/**
 * Epson RTC-72421, read only.
 */
UINT8 model3_rtc72421_r(int reg)
{
	time_t current_time;
	struct tm* tms;
	int value;

	mame_get_time(&current_time);
	tms = mame_get_localtime(&current_time);

	switch (reg / 2) {
	case 0 : value = tms->tm_sec; break;
	case 1 : value = tms->tm_min; break;
	case 2 : value = tms->tm_hour; break;
	case 3 : value = tms->tm_mday; break;
	case 4 : value = tms->tm_mon + 1; break;
	case 5 : value = tms->tm_year % 100; break;
	default : return reg == 12 ? tms->tm_wday : 0;
	}
	return (reg & 1) ? value / 10 : value % 10;
}

/**
 * Register the state of the machine
 */
void model3_machine_state_save_register(void)
{
	state_save_register_global(m3_step);
	state_save_register_global(state);
	state_save_register_global(ir);
	state_save_register_global_array(id_data);
	state_save_register_global(id_size);
	state_save_register_global(tdo);
}

