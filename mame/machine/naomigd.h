// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, flyinghead, Andrea Mazzoleni
#ifndef NAOMIGD_H
#define NAOMIGD_H

/* Sega NAOMI GD-ROM DIMM board */

/**
 * Finds the program of the GD-ROM of the first disk with the 0x4000 bytes of the
 * security PIC, serial is the 16 bytes of the DIMM serial ID
 */
void naomi_gdrom_init(const UINT8* pic, const UINT8* serial);
void naomi_gdrom_reset(void);
/* size of the DIMM memory, a power of 2 */
UINT32 naomi_gdrom_size(void);
/* the decrypted program at the address, below the size, with the bytes available in limit */
const UINT8* naomi_gdrom_data(UINT32 address, UINT32* limit);
/* the DIMM registers from 0x5f703c, one each 4 bytes */
UINT16 naomi_dimm_r(unsigned reg);
void naomi_dimm_w(unsigned reg, UINT16 data);

#endif

