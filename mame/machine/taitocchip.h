// license:BSD-3-Clause
// copyright-holders:Jonathan Gevaryahu, David Haywood
#ifndef TAITOCCHIP_H
#define TAITOCCHIP_H

/**
 * Internal mask ROM of the uPD78C11, at 0x0000 of the region of the C-Chip
 * CPU. The EPROM of the game goes at 0x2000 of the same region.
 */
#define TAITOCCHIP_BIOS_LOAD() \
	BIOS_LOAD("cchip", "cchip_upd78c11.bin", 0x0000, 0x1000, CRC(43021521) SHA1(73bc4b46cd2d6805ec926f39f22af00e38a3f822))

/**
 * Program map of the C-Chip CPU, a UPD7810 clocked at a third of the C-Chip
 * clock: the uPD7810 core counts states, one every 3 clocks.
 */
ADDRESS_MAP_EXTERN(taitocchip_map);

/**
 * 68000 side, on the low byte of each word: the 1K SRAM window at +0x000
 * and the ASIC at +0x800.
 */
READ16_HANDLER(taitocchip_mem68_r);
WRITE16_HANDLER(taitocchip_mem68_w);
READ16_HANDLER(taitocchip_asic68_r);
WRITE16_HANDLER(taitocchip_asic68_w);

/**
 * AN0-AN7 inputs for the an_callback of UPD7810_CONFIG: 0xff or 0 from the
 * bits of the input port given to taitocchip_init.
 */
UINT8 taitocchip_an_r(int channel);

/**
 * External interrupt (INT1) of the MCU, raised once per frame by the games.
 */
void taitocchip_ext_interrupt(void);

/**
 * Initialize the C-Chip, called from the DRIVER_INIT of the games.
 * cpunum is the C-Chip CPU, ad_port the input port read by AN0-AN7, or -1
 * when they are not connected.
 */
void taitocchip_init(int cpunum, int ad_port);

#endif

