// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * 93C46 serial EEPROM of 1024 bits
 *
 * Each instance has its own state, unlike machine/eeprom.c. The ORG pin
 * selects 128 cells of 8 bits or 64 cells of 16 bits, with the most
 * significant byte first. The writes complete at once.
 */

#include "driver.h"
#include "machine/s93c46.h"

enum { EE_START, EE_COMMAND, EE_READ, EE_WRITE, EE_WRITE_ALL, EE_DONE };

void s93c46_init(struct s93c46* chip, const char* name, const UINT8* data)
{
	memset(chip, 0, sizeof(*chip));
	if (data)
		memcpy(chip->data, data, sizeof(chip->data));
	else
		memset(chip->data, 0xff, sizeof(chip->data));
	s93c46_reset(chip);

	state_save_register_item_array(name, 0, chip->data);
	state_save_register_item(name, 0, chip->cs);
	state_save_register_item(name, 0, chip->clk);
	state_save_register_item(name, 0, chip->di);
	state_save_register_item(name, 0, chip->org);
	state_save_register_item(name, 0, chip->dout);
	state_save_register_item(name, 0, chip->writable);
	state_save_register_item(name, 0, chip->state);
	state_save_register_item(name, 0, chip->shift);
	state_save_register_item(name, 0, chip->count);
	state_save_register_item(name, 0, chip->address);
}

void s93c46_reset(struct s93c46* chip)
{
	chip->cs = chip->clk = chip->di = chip->org = 0;
	chip->dout = 1;
	chip->writable = 0;
	chip->state = EE_START;
	chip->shift = 0;
	chip->count = 0;
	chip->address = 0;
}

static unsigned cell_load(const struct s93c46* chip, unsigned address)
{
	if (chip->org)
		return (chip->data[(address & 63) * 2] << 8) | chip->data[(address & 63) * 2 + 1];
	return chip->data[address & 127];
}

static void cell_store(struct s93c46* chip, unsigned address, unsigned value)
{
	if (!chip->writable)
		return;
	if (chip->org) {
		chip->data[(address & 63) * 2] = value >> 8;
		chip->data[(address & 63) * 2 + 1] = value;
	} else
		chip->data[address & 127] = value;
}

static void command(struct s93c46* chip)
{
	int address_bits = chip->org ? 6 : 7;
	unsigned i;

	chip->address = chip->shift & ((1 << address_bits) - 1);
	chip->count = 0;
	chip->state = EE_DONE;
	switch (chip->shift >> address_bits) {
	case 1 :
		chip->state = EE_WRITE;
		break;
	case 2 :
		/* a dummy 0 comes before the first bit */
		chip->state = EE_READ;
		chip->dout = 0;
		break;
	case 3 :
		cell_store(chip, chip->address, 0xffff);
		break;
	default :
		switch (chip->address >> (address_bits - 2)) {
		case 0 :
			chip->writable = 0;
			break;
		case 1 :
			chip->state = EE_WRITE_ALL;
			break;
		case 2 :
			for (i = 0; i < 128; ++i)
				cell_store(chip, i, 0xffff);
			break;
		default :
			chip->writable = 1;
			break;
		}
		break;
	}
	chip->shift = 0;
}

static void clock_bit(struct s93c46* chip)
{
	int data_bits = chip->org ? 16 : 8;
	unsigned i;

	switch (chip->state) {
	case EE_START :
		if (chip->di) {
			chip->state = EE_COMMAND;
			chip->shift = 0;
			chip->count = 0;
		}
		break;
	case EE_COMMAND :
		chip->shift = (chip->shift << 1) | chip->di;
		if (++chip->count == (chip->org ? 8 : 9))
			command(chip);
		break;
	case EE_READ :
		if (!chip->count) {
			chip->shift = cell_load(chip, chip->address);
			chip->count = data_bits;
			++chip->address;
		}
		--chip->count;
		chip->dout = (chip->shift >> chip->count) & 1;
		break;
	case EE_WRITE :
	case EE_WRITE_ALL :
		chip->shift = (chip->shift << 1) | chip->di;
		if (++chip->count == data_bits) {
			if (chip->state == EE_WRITE)
				cell_store(chip, chip->address, chip->shift);
			else
				for (i = 0; i < 128; ++i)
					cell_store(chip, i, chip->shift);
			chip->state = EE_DONE;
		}
		break;
	}
}

void s93c46_write(struct s93c46* chip, int cs, int clk, int di, int org)
{
	int rising = clk && !chip->clk;

	chip->clk = clk;
	chip->di = di;
	chip->org = org;
	if (!cs || !chip->cs) {
		/* the ready status follows the chip select */
		chip->state = EE_START;
		chip->dout = 1;
	}
	chip->cs = cs;
	if (cs && rising)
		clock_bit(chip);
}

int s93c46_read(const struct s93c46* chip)
{
	return chip->dout;
}

