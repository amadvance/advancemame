// license:BSD-3-Clause
// copyright-holders:Bryan McPhail, Nicola Salmoria
/*
 *    cchip.c
 *
 * Mega Blast
 *
 * C-Chip simply used as RAM, the game doesn't even bother to change banks.
 * It does read the chip id though. The dump is confirmed to be from an
 * original board.
 */

/*
 * Differences from MAME:
 *
 * The C-Chip of Mega Blast is emulated as RAM with the chip id, instead of
 * the uPD78C11 with its EPROM of machine/taitocchip.c, as the game uses it
 * only as RAM and running the MCU would only cost time.
 */

#include "driver.h"
#include "includes/taito_f2.h"

UINT16* cchip_ram;

WRITE16_HANDLER(cchip2_word_w)
{
	logerror("cchip2_w pc: %06x offset %04x: %02x\n", activecpu_get_pc(), offset, data);

	COMBINE_DATA(&cchip_ram[offset]);
}

READ16_HANDLER(cchip2_word_r)
{
	/* C-Chip ID */

	if (offset == 0x401) {
		return 0x01;
	}

	logerror("cchip2_r offset: %04x\n", offset);

	return cchip_ram[offset];
}

