// license:BSD-3-Clause
// copyright-holders:smf
/*
 * ATMEL AT28C16
 *
 * 16K ( 2K x 8 ) Parallel EEPROM
 *
 * Todo:
 *  Emulate write timing.
 */

#include "driver.h"
#include "machine/at28c16.h"

#define DATA_SIZE (0x800)
#define ID_SIZE (0x020)
#define ID_OFFSET (DATA_SIZE - ID_SIZE)

struct at28c16_chip {
	UINT8 data[ DATA_SIZE ];
	UINT8 id[ ID_SIZE ];
	UINT8 a9_12v;
};

static struct at28c16_chip at28c16[ MAX_AT28C16_CHIPS ];

void at28c16_a9_12v(int chip, int a9_12v)
{
	struct at28c16_chip* c;
	if (chip >= MAX_AT28C16_CHIPS) {
		logerror("at28c16_a9_12v: invalid chip %d\n", chip);
		return;
	}
	c = &at28c16[ chip ];

	c->a9_12v = a9_12v;
}

/**
 * Nvram handlers
 */
static void at28c16_init(int chip)
{
	struct at28c16_chip* c;
	if (chip >= MAX_AT28C16_CHIPS) {
		logerror("at28c16_init: invalid chip %d\n", chip);
		return;
	}
	c = &at28c16[ chip ];

	c->a9_12v = 0;
	memset(c->data, 0, DATA_SIZE);
	memset(c->id, 0, ID_SIZE);

	state_save_register_item_array("at28c16", chip, c->data);
	state_save_register_item_array("at28c16", chip, c->id);
	state_save_register_item("at28c16", chip, c->a9_12v);
}

int at28c16_load(int chip, nvram_file* file, const char* tag)
{
	struct at28c16_chip* c = &at28c16[ chip ];
	UINT8 buffer[ DATA_SIZE + ID_SIZE ];

	at28c16_init(chip);

	if (!nvram_read(file, tag, buffer, sizeof(buffer)))
		return FALSE;

	memcpy(c->data, buffer, DATA_SIZE);
	memcpy(c->id, buffer + DATA_SIZE, ID_SIZE);
	return TRUE;
}

void at28c16_save(int chip, nvram_file* file, const char* tag)
{
	struct at28c16_chip* c = &at28c16[ chip ];
	UINT8 buffer[ DATA_SIZE + ID_SIZE ];

	memcpy(buffer, c->data, DATA_SIZE);
	memcpy(buffer + DATA_SIZE, c->id, ID_SIZE);
	nvram_write(file, tag, buffer, sizeof(buffer));
}

NVRAM_HANDLER(at28c16_0)
{
	if (read_or_write)
		at28c16_save(0, file, "at28c16");
	else
		at28c16_load(0, file, "at28c16");
}
/**
 * Read / write
 */
static UINT8 at28c16_read(UINT32 chip, offs_t offset)
{
	struct at28c16_chip* c;
	if (chip >= MAX_AT28C16_CHIPS) {
		logerror("at28c16_read( %d, %04x ) chip out of range\n", chip, offset);
		return 0;
	}
	c = &at28c16[ chip ];

	if (offset >= ID_OFFSET && c->a9_12v) {
		logerror("at28c16_read( %04x ) id\n", offset);
		return c->id[ offset - ID_OFFSET ];
	} else {
		return c->data[ offset ];
	}
}

static void at28c16_write(UINT32 chip, offs_t offset, UINT8 data)
{
	struct at28c16_chip* c;
	if (chip >= MAX_AT28C16_CHIPS) {
		logerror("at28c16_write( %d, %04x, %02x ) chip out of range\n", chip, offset, data);
		return;
	}
	c = &at28c16[ chip ];

	if (offset >= ID_OFFSET && c->a9_12v) {
		logerror("at28c16_write( %d, %04x, %02x ) id\n", chip, offset, data);
		c->id[ offset - ID_OFFSET ] = data;
	} else {
		c->data[ offset ] = data;
	}
}

/**
 * 16bit memory handlers
 */
static UINT16 at28c16_16msb_read(UINT32 chip, offs_t offset, UINT32 mem_mask)
{
	UINT32 data = 0;
	if (ACCESSING_MSB16) {
		data |= at28c16_read(chip, offset) << 8;
	}
	return data;
}

static void at28c16_16msb_write(UINT32 chip, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (ACCESSING_MSB16) {
		at28c16_write(chip, offset, data >> 8);
	}
}

READ16_HANDLER(at28c16_16msb_0_r)
{
	return at28c16_16msb_read(0, offset, mem_mask);
}
READ16_HANDLER(at28c16_16msb_1_r)
{
	return at28c16_16msb_read(1, offset, mem_mask);
}
READ16_HANDLER(at28c16_16msb_2_r)
{
	return at28c16_16msb_read(2, offset, mem_mask);
}
READ16_HANDLER(at28c16_16msb_3_r)
{
	return at28c16_16msb_read(3, offset, mem_mask);
}
WRITE16_HANDLER(at28c16_16msb_0_w)
{
	at28c16_16msb_write(0, offset, data, mem_mask);
}
WRITE16_HANDLER(at28c16_16msb_1_w)
{
	at28c16_16msb_write(1, offset, data, mem_mask);
}
WRITE16_HANDLER(at28c16_16msb_2_w)
{
	at28c16_16msb_write(2, offset, data, mem_mask);
}
WRITE16_HANDLER(at28c16_16msb_3_w)
{
	at28c16_16msb_write(3, offset, data, mem_mask);
}

/**
 * 32bit memory handlers
 */
static UINT32 at28c16_32le_read(UINT32 chip, offs_t offset, UINT32 mem_mask)
{
	UINT32 data = 0;
	if (ACCESSING_LSB32) {
		data |= at28c16_read(chip, (offset * 4) + 0) << 0;
	}
	if ((mem_mask & 0x0000ff00) == 0) {
		data |= at28c16_read(chip, (offset * 4) + 1) << 8;
	}
	if ((mem_mask & 0x00ff0000) == 0) {
		data |= at28c16_read(chip, (offset * 4) + 2) << 16;
	}
	if (ACCESSING_MSB32) {
		data |= at28c16_read(chip, (offset * 4) + 3) << 24;
	}
	return data;
}

static void at28c16_32le_write(UINT32 chip, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (ACCESSING_LSB32) {
		at28c16_write(chip, (offset * 4) + 0, data >> 0);
	}
	if ((mem_mask & 0x0000ff00) == 0) {
		at28c16_write(chip, (offset * 4) + 1, data >> 8);
	}
	if ((mem_mask & 0x00ff0000) == 0) {
		at28c16_write(chip, (offset * 4) + 2, data >> 16);
	}
	if (ACCESSING_MSB32) {
		at28c16_write(chip, (offset * 4) + 3, data >> 24);
	}
}

READ32_HANDLER(at28c16_32le_0_r)
{
	return at28c16_32le_read(0, offset, mem_mask);
}
READ32_HANDLER(at28c16_32le_1_r)
{
	return at28c16_32le_read(1, offset, mem_mask);
}
READ32_HANDLER(at28c16_32le_2_r)
{
	return at28c16_32le_read(2, offset, mem_mask);
}
READ32_HANDLER(at28c16_32le_3_r)
{
	return at28c16_32le_read(3, offset, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_0_w)
{
	at28c16_32le_write(0, offset, data, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_1_w)
{
	at28c16_32le_write(1, offset, data, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_2_w)
{
	at28c16_32le_write(2, offset, data, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_3_w)
{
	at28c16_32le_write(3, offset, data, mem_mask);
}

static UINT32 at28c16_32le_16lsb_read(UINT32 chip, offs_t offset, UINT32 mem_mask)
{
	UINT32 data = 0;
	if (ACCESSING_LSB32) {
		data |= at28c16_read(chip, (offset * 2) + 0) << 0;
	}
	if ((mem_mask & 0x00ff0000) == 0) {
		data |= at28c16_read(chip, (offset * 2) + 1) << 16;
	}
	return data;
}

static void at28c16_32le_16lsb_write(UINT32 chip, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (ACCESSING_LSB32) {
		at28c16_write(chip, (offset * 2) + 0, data >> 0);
	}
	if ((mem_mask & 0x00ff0000) == 0) {
		at28c16_write(chip, (offset * 2) + 1, data >> 16);
	}
}

READ32_HANDLER(at28c16_32le_16lsb_0_r)
{
	return at28c16_32le_16lsb_read(0, offset, mem_mask);
}
READ32_HANDLER(at28c16_32le_16lsb_1_r)
{
	return at28c16_32le_16lsb_read(1, offset, mem_mask);
}
READ32_HANDLER(at28c16_32le_16lsb_2_r)
{
	return at28c16_32le_16lsb_read(2, offset, mem_mask);
}
READ32_HANDLER(at28c16_32le_16lsb_3_r)
{
	return at28c16_32le_16lsb_read(3, offset, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_16lsb_0_w)
{
	at28c16_32le_16lsb_write(0, offset, data, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_16lsb_1_w)
{
	at28c16_32le_16lsb_write(1, offset, data, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_16lsb_2_w)
{
	at28c16_32le_16lsb_write(2, offset, data, mem_mask);
}
WRITE32_HANDLER(at28c16_32le_16lsb_3_w)
{
	at28c16_32le_16lsb_write(3, offset, data, mem_mask);
}

