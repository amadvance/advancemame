// license:BSD-3-Clause
// copyright-holders:smf

/*
    Differences from MAME:

    One ATA flash PC card behind a Ricoh RF5C296 controller, as plain C
    functions instead of the pccard slot, the rf5c296 device and the ATA
    device classes (see ataflash.c).
*/

#ifndef ATAFLASH_H
#define ATAFLASH_H

enum
{
	ATAFLASH_GENERIC = 0,		/* ATA flash PC card */
	ATAFLASH_TAITO_PCCARD1,		/* Taito, unlocked by the key in attribute memory */
	ATAFLASH_TAITO_PCCARD2,		/* Taito, unlocked by two ATA commands */
	ATAFLASH_TAITO_CF			/* Taito Compact Flash, unlocked by an ATA command */
};

/* driver init; chd can be 0 (no card) */
void ataflash_init( int type, chd_file *chd );
void ataflash_reset( void );	/* machine reset */

/* the RF5C296 on a 16-bit bus: offsets in words, masks with the bits */
/* that are accessed set (as current MAME, not as the 0.106 handlers) */
UINT16 rf5c296_io_r( offs_t offset, UINT16 mem_mask );	/* I/O space: the ATA registers */
void rf5c296_io_w( offs_t offset, UINT16 data, UINT16 mem_mask );
UINT16 rf5c296_mem_r( offs_t offset, UINT16 mem_mask );	/* attribute memory: CIS, card registers */
void rf5c296_mem_w( offs_t offset, UINT16 data, UINT16 mem_mask );

#endif
