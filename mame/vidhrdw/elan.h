// license:BSD-3-Clause
// copyright-holders:R. Belmont, Andrea Mazzoleni
#ifndef ELAN_H
#define ELAN_H

/* Sega/VideoLogic 315-6289 "ELAN" transform and lighting processor of the NAOMI 2 */

#define ELAN_RAM_SIZE 0x2000000

/* ram is the 32 MB RAM of the chip */
void elan_start(UINT32* ram);
void elan_reset(void);
READ64_HANDLER(elan_r);
WRITE64_HANDLER(elan_w);
WRITE64_HANDLER(elan_command_w);

#endif

