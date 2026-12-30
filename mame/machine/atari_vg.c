// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Jonathan Gevaryahu
/*
 * Atari vector hardware
 */

#include "driver.h"
#include "atari_vg.h"

#define EAROM_SIZE 0x40

static int earom_offset;
static int earom_data;
static INT8 earom[EAROM_SIZE];

READ8_HANDLER(atari_vg_earom_r)
{
	logerror("read earom: %02x(%02x):%02x\n", earom_offset, offset, earom_data);
	return earom_data;
}

WRITE8_HANDLER(atari_vg_earom_w)
{
	logerror("write earom: %02x:%02x\n", offset, data);
	earom_offset = offset;
	earom_data = data;
}

/**
 * 0,8 and 14 get written to this location, too.
 * Don't know what they do exactly
 */
WRITE8_HANDLER(atari_vg_earom_ctrl_w)
{
	logerror("earom ctrl: %02x:%02x\n", offset, data);
	/*
	 * 0x01 = clock
	 * 0x02 = set data latch? - writes only (not always)
	 * 0x04 = write mode? - writes only
	 * 0x08 = set addr latch?
	 */
	if (data & 0x01)
		earom_data = earom[earom_offset];
	if ((data & 0x0c) == 0x0c) {
		earom[earom_offset] = earom_data;
		logerror("    written %02x:%02x\n", earom_offset, earom_data);
	}
}

NVRAM_HANDLER(atari_vg)
{
	if (read_or_write)
		nvram_write(file, "earom", earom, EAROM_SIZE);
	else if (!nvram_read(file, "earom", earom, EAROM_SIZE))
		memset(earom, 0, EAROM_SIZE);
}

/**
 * Register the state
 */
void atari_vg_state_save_register(void)
{
	state_save_register_item("atari_vg", 0, earom_offset);
	state_save_register_item("atari_vg", 0, earom_data);
	state_save_register_item_array("atari_vg", 0, earom);
}

