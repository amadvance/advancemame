// license:BSD-3-Clause
// copyright-holders:AJR
/*
 * Dallas Semiconductor DS2430A 256-Bit 1-Wire EEPROM
 *
 * The EEPROM is organized as 32 bytes of storage, backed by a
 * volatile scratchpad of identical size. The EEPROM itself is not
 * addressible, but may be copied to the scratchpad quickly in its
 * entirety by the "read memory" command. Copying the scratchpad to
 * EEPROM is also a bulk operation but of course takes longer.
 *
 * Each DS2430A also contains a factory-lasered ROM whose contents
 * are an 8-bit device code (14h for this type), a unique 48-bit
 * serial number and an 8-bit CRC of the preceding 56 bits.
 *
 * The memory commands use an 8-bit address for the EEPROM
 * scratchpad and the application register. The addresses wrap
 * continuously from 1Fh or 07h to 00h for both read and write
 * operations.
 */

#include "driver.h"
#include "ds2430a.h"

/* timing constants (in seconds) */
#define T_RSTL (480e-6)
#define T_PDL (120e-6)
#define T_PDH (16e-6)
#define T_SLOT (60e-6)
#define T_REC (1e-6)
#define T_LOW0 (60e-6)
#define T_RELEASE (30e-6)
#define T_COPY (10e-3)
#define T_RDV (15e-6)
#define T_SLOT_READ (T_RDV + T_RELEASE + T_REC)

enum {
	STATE_PRESENCE,
	STATE_ROM_COMMAND,
	STATE_ROM_READ,
	STATE_ROM_MATCH,
	STATE_ROM_SEARCH,
	STATE_ROM_SEARCH_COMPLEMENT,
	STATE_ROM_SEARCH_WRITE,
	STATE_MEMORY_COMMAND,
	STATE_MEMORY_READ,
	STATE_MEMORY_WRITE,
	STATE_MEMORY_COPY,
	STATE_DONE
};

#define MAX_DS2430A 2

struct ds2430a_state {
	double timing_scale;
	mame_timer* slot_timer;

	int data_in;
	int data_out;
	UINT8 shift_data;
	UINT8 command;
	UINT32 bit_count;
	double pulse_start_time;
	int current_state;

	UINT8 rom[8];
	UINT8 eeprom[0x20];
	UINT8 scratchpad[0x20];
	UINT8 app_scratchpad[8];
	UINT8 start_address;
};

static struct ds2430a_state chips[MAX_DS2430A];

static double scaled_time(struct ds2430a_state* ds, double t)
{
	return t * ds->timing_scale;
}

static int set_state(struct ds2430a_state* ds, int new_state)
{
	if (ds->current_state != new_state) {
		ds->current_state = new_state;
		ds->bit_count = 0;
		return 1;
	}

	return 0;
}

static int next_state(struct ds2430a_state* ds, int prev_state, UINT8 cmd, UINT16 index, UINT8 data)
{
	if (prev_state == STATE_ROM_COMMAND) {
		switch (cmd) {
		case 0x33 : /* read ROM */
			return STATE_ROM_READ;

		case 0x55 : /* match ROM */
			return STATE_ROM_MATCH;

		case 0xcc : /* skip ROM */
			return STATE_MEMORY_COMMAND;

		case 0xf0 : /* search ROM */
			return STATE_ROM_SEARCH;

		default :
			return STATE_DONE;
		}
	} else if (prev_state == STATE_ROM_READ && index == 7)
		return STATE_DONE;
	else if ((prev_state == STATE_ROM_MATCH || prev_state == STATE_ROM_SEARCH_WRITE) && index == 7)
		return STATE_MEMORY_COMMAND;
	else if (prev_state == STATE_MEMORY_COMMAND) {
		switch (cmd) {
		case 0x0f : /* write scratchpad */
		case 0x99 : /* write application register */
			if (index == 1) {
				ds->start_address = data;
				return STATE_MEMORY_WRITE;
			}
			return STATE_MEMORY_COMMAND;

		case 0x55 : /* copy scratchpad */
		case 0x5a : /* copy and lock application register */
			if (index == 1) {
				/* validation key is A5h */
				if (data == 0xa5)
					return STATE_MEMORY_COPY;
				return STATE_DONE;
			}
			return STATE_MEMORY_COMMAND;

		case 0x66 : /* read status register */
			if (index == 1) {
				/* validation key is 00h */
				if (data == 0x00)
					return STATE_MEMORY_READ;
				return STATE_DONE;
			}
			return STATE_MEMORY_COMMAND;

		case 0xf0 : /* read memory */
			if (index == 0)
				memcpy(ds->scratchpad, ds->eeprom, sizeof(ds->scratchpad));
		/* fall through */

		case 0xaa : /* read scratchpad */
		case 0xc3 : /* read application register */
			if (index == 1) {
				ds->start_address = data;
				return STATE_MEMORY_READ;
			}
			return STATE_MEMORY_COMMAND;

		default :
			return STATE_DONE;
		}
	} else if (prev_state == STATE_MEMORY_READ && cmd == 0x66) {
		/* the status register does not wrap around */
		return STATE_DONE;
	} else {
		if (prev_state == STATE_MEMORY_WRITE) {
			if (cmd == 0x0f)
				ds->scratchpad[(ds->start_address + index) & 0x1f] = data;
			else if (cmd == 0x99)
				ds->app_scratchpad[(ds->start_address + index) & 0x07] = data;
		}
		return prev_state;
	}
}

static UINT8 read_memory(struct ds2430a_state* ds, UINT8 cmd, UINT16 index)
{
	switch (cmd) {
	case 0xaa : /* read scratchpad */
	case 0xf0 : /* read memory */
		return ds->scratchpad[(ds->start_address + index) & 0x1f];

	case 0xc3 : /* read application register */
		return ds->app_scratchpad[(ds->start_address + index) & 0x07];

	default :
		return 0xff;
	}
}

static void pulse_start(struct ds2430a_state* ds, double time)
{
	if (ds->pulse_start_time > time)
		return;

	ds->pulse_start_time = time;

	switch (ds->current_state) {
	case STATE_MEMORY_READ :
	case STATE_ROM_READ :
	case STATE_ROM_SEARCH :
		if ((ds->bit_count & 7) == 0) {
			if (ds->current_state == STATE_MEMORY_READ)
				ds->shift_data = read_memory(ds, ds->command, ds->bit_count >> 3);
			else
				ds->shift_data = ds->rom[ds->bit_count >> 3];
		}
		if (!(ds->shift_data & 1)) {
			ds->data_out = 0;
			timer_adjust(ds->slot_timer, scaled_time(ds, T_RELEASE), ds - chips, 0);
		}
		break;

	case STATE_ROM_MATCH :
		if ((ds->bit_count & 7) == 0)
			ds->shift_data = ds->rom[ds->bit_count >> 3];
		break;

	case STATE_ROM_SEARCH_COMPLEMENT :
		if (ds->shift_data & 1) {
			ds->data_out = 0;
			timer_adjust(ds->slot_timer, scaled_time(ds, T_RELEASE), ds - chips, 0);
		}
		break;

	case STATE_MEMORY_COPY :
		/* the copy is interrupted by the bus activity */
		set_state(ds, STATE_DONE);
		break;
	}
}

static void pulse_end(struct ds2430a_state* ds, double time)
{
	double pulse_width;

	if (ds->pulse_start_time >= time)
		return;

	/* measure the pulse width */
	pulse_width = (time - ds->pulse_start_time) / ds->timing_scale;

	if (pulse_width >= T_RSTL) {
		set_state(ds, STATE_PRESENCE);
		timer_adjust(ds->slot_timer, scaled_time(ds, T_PDH), ds - chips, 0);
		ds->pulse_start_time = time + scaled_time(ds, T_RSTL);
	} else if (pulse_width >= T_REC) {
		switch (ds->current_state) {
		case STATE_ROM_COMMAND :
		case STATE_MEMORY_COMMAND :
		case STATE_MEMORY_WRITE :
			ds->shift_data >>= 1;
			if (pulse_width < T_LOW0)
				ds->shift_data |= 0x80;
			if ((ds->bit_count & 7) == 7) {
				int next;

				if ((ds->bit_count >> 3) == 0 && (ds->current_state == STATE_ROM_COMMAND || ds->current_state == STATE_MEMORY_COMMAND))
					ds->command = ds->shift_data;

				next = next_state(ds, ds->current_state, ds->command, ds->bit_count >> 3, ds->shift_data);
				if (set_state(ds, next)) {
					if (next == STATE_MEMORY_COPY) {
						timer_adjust(ds->slot_timer, scaled_time(ds, T_COPY), ds - chips, 0);
						break;
					}
				} else
					++ds->bit_count;
			} else
				++ds->bit_count;
			ds->pulse_start_time += scaled_time(ds, T_SLOT);
			break;

		case STATE_MEMORY_READ :
		case STATE_ROM_READ :
			ds->shift_data >>= 1;
			if ((ds->bit_count & 7) != 7 || !set_state(ds, next_state(ds, ds->current_state, ds->command, ds->bit_count >> 3, 0)))
				++ds->bit_count;
			ds->pulse_start_time += scaled_time(ds, T_SLOT_READ);
			break;

		case STATE_ROM_SEARCH :
			ds->current_state = STATE_ROM_SEARCH_COMPLEMENT;
			ds->pulse_start_time += scaled_time(ds, T_SLOT_READ);
			break;

		case STATE_ROM_SEARCH_COMPLEMENT :
			ds->current_state = STATE_ROM_SEARCH_WRITE;
			ds->pulse_start_time += scaled_time(ds, T_SLOT_READ);
			break;

		case STATE_ROM_MATCH :
		case STATE_ROM_SEARCH_WRITE :
			if ((pulse_width >= T_LOW0) == (ds->shift_data & 1)) {
				/* bit not matched, the device is deselected */
				set_state(ds, STATE_DONE);
			} else {
				ds->shift_data >>= 1;
				if ((ds->bit_count & 7) != 7 || !set_state(ds, next_state(ds, ds->current_state, ds->command, ds->bit_count >> 3, 0))) {
					++ds->bit_count;
					if (ds->current_state == STATE_ROM_SEARCH_WRITE)
						ds->current_state = STATE_ROM_SEARCH;
				}
			}
			ds->pulse_start_time += scaled_time(ds, T_SLOT);
			break;
		}
	}
}

static void update_state(int which)
{
	struct ds2430a_state* ds = &chips[which];

	switch (ds->current_state) {
	case STATE_PRESENCE :
		ds->data_out = !ds->data_out;
		if (ds->data_out)
			set_state(ds, STATE_ROM_COMMAND);
		else
			timer_adjust(ds->slot_timer, scaled_time(ds, T_PDL), which, 0);
		break;

	case STATE_MEMORY_READ :
	case STATE_ROM_READ :
	case STATE_ROM_SEARCH :
	case STATE_ROM_SEARCH_COMPLEMENT :
	case STATE_DONE : /* pull up the data line after reading the last bit */
		ds->data_out = 1;
		break;

	case STATE_MEMORY_COPY :
		if (ds->command == 0x55)
			memcpy(ds->eeprom, ds->scratchpad, sizeof(ds->eeprom));
		ds->current_state = STATE_DONE;
		break;
	}
}

void ds2430a_init(int which, double scale, const UINT8* default_data)
{
	struct ds2430a_state* ds = &chips[which];

	ds->timing_scale = scale;
	ds->slot_timer = timer_alloc(update_state);

	ds->data_in = 1;
	ds->data_out = 1;
	ds->shift_data = 0;
	ds->command = 0;
	ds->bit_count = 0;
	ds->pulse_start_time = 0;
	ds->current_state = STATE_DONE;
	ds->start_address = 0;
	memset(ds->scratchpad, 0, sizeof(ds->scratchpad));
	memset(ds->app_scratchpad, 0, sizeof(ds->app_scratchpad));

	/* the first 32 bytes are the EEPROM, the last 8 bytes the ROM */
	memcpy(ds->eeprom, default_data, 0x20);
	memcpy(ds->rom, default_data + 0x20, 8);

	state_save_register_item("ds2430a", which, ds->data_in);
	state_save_register_item("ds2430a", which, ds->data_out);
	state_save_register_item("ds2430a", which, ds->shift_data);
	state_save_register_item("ds2430a", which, ds->command);
	state_save_register_item("ds2430a", which, ds->bit_count);
	state_save_register_item("ds2430a", which, ds->pulse_start_time);
	state_save_register_item("ds2430a", which, ds->current_state);
	state_save_register_item_array("ds2430a", which, ds->rom);
	state_save_register_item_array("ds2430a", which, ds->eeprom);
	state_save_register_item_array("ds2430a", which, ds->scratchpad);
	state_save_register_item_array("ds2430a", which, ds->app_scratchpad);
	state_save_register_item("ds2430a", which, ds->start_address);
}

int ds2430a_data_r(int which)
{
	struct ds2430a_state* ds = &chips[which];

	/* open drain output produces a wired-AND signal */
	return ds->data_in && ds->data_out;
}

void ds2430a_data_w(int which, int state)
{
	struct ds2430a_state* ds = &chips[which];

	/* look for transitions */
	if (ds->data_in && !state) {
		ds->data_in = 0;
		pulse_start(ds, timer_get_time());
	} else if (!ds->data_in && state) {
		ds->data_in = 1;
		pulse_end(ds, timer_get_time());
	}
}

