// license:BSD-3-Clause
// copyright-holders:Curt Coder
/*
 * Written by Kenneth Lin (kenneth_lin@ai.vancouver.bc.ca)
 *
 * Functions to emulate general aspects of the machine (RAM, ROM, interrupts,
 * I/O ports)
 */

#include "driver.h"
#include "cpu/m6809/m6809.h"

extern UINT8 jackal_interrupt_enable;
extern void jackal_mark_tile_dirty(int offset);

UINT8* jackal_rambank = 0;
UINT8* jackal_spritebank = 0;

MACHINE_RESET(jackal)
{
	memory_set_bankptr(1, &((memory_region(REGION_CPU1))[0x4000]));
	jackal_rambank = &((memory_region(REGION_CPU1))[0]);
	jackal_spritebank = &((memory_region(REGION_CPU1))[0]);
}

READ8_HANDLER(jackal_zram_r)
{
	return jackal_rambank[0x0020 + offset];
}

READ8_HANDLER(jackal_voram_r)
{
	return jackal_rambank[0x2000 + offset];
}

READ8_HANDLER(jackal_spriteram_r)
{
	return jackal_spritebank[0x3000 + offset];
}

WRITE8_HANDLER(jackal_rambank_w)
{
	if (data & 0xc4) ui_popup("jackal_rambank_w %02x", data);
	coin_counter_w(0, data & 0x01);
	coin_counter_w(1, data & 0x02);
	jackal_rambank = &((memory_region(REGION_CPU1))[((data & 0x10) << 12)]);
	jackal_spritebank = &((memory_region(REGION_CPU1))[((data & 0x08) << 13)]);
	memory_set_bankptr(1, &((memory_region(REGION_CPU1))[((data & 0x20) << 11) + 0x4000]));
}

WRITE8_HANDLER(jackal_zram_w)
{
	jackal_rambank[0x0020 + offset] = data;
}

WRITE8_HANDLER(jackal_voram_w)
{
	if ((offset & 0xF800) == 0) {
		jackal_mark_tile_dirty(offset & 0x3ff);
	}
	jackal_rambank[0x2000 + offset] = data;
}

WRITE8_HANDLER(jackal_spriteram_w)
{
	jackal_spritebank[0x3000 + offset] = data;
}

/**
 * Register the state of the machine
 */
void jackal_machine_state_save_register(void)
{
	state_save_register_global_ptr(jackal_rambank);
	state_save_register_global_ptr(jackal_spritebank);
	state_save_register_item_pointer("region_ram", 0, (memory_region(REGION_CPU1) + 0), 0x4000);
	state_save_register_item_pointer("region_ram", 1, (memory_region(REGION_CPU1) + 0x10000), 0x4000);
}

