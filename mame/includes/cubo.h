// license:BSD-3-Clause
// copyright-holders:Mariusz Wojcieszek
/*
 * Cubo CD32 interfaces
 */

#ifndef CUBO_H
#define CUBO_H

void amiga_akiko_init(void);
READ32_HANDLER(amiga_akiko32_r);
WRITE32_HANDLER(amiga_akiko32_w);
NVRAM_HANDLER(cd32);
#endif

