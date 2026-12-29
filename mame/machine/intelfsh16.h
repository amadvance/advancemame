// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Flash ROM emulation
 *
 * Explicitly supports:
 * Intel 28F016S5 (byte-wide)
 * AMD/Fujitsu 29F016 (byte-wide)
 * Sharp LH28F400 (word-wide)
 *
 * Flash ROMs use a standardized command set across manufacturers,
 * so this emulation should work even for non-Intel and non-Sharp chips
 * as long as the game doesn't query the maker ID.
 */

/*
 * Differences from MAME:
 *
 * Only the 16-bit Intel command set chips of the Taito G-NET (intelfsh16
 * devices of MAME): read array, read ID, read / clear status, word
 * program, block erase with its time and master lock. The contents are
 * host order words, so a driver can point a CPU straight at them.
 * Separate from intelfsh.c, which keeps the behavior of the other drivers.
 */

#ifndef INTELFSH16_H
#define INTELFSH16_H

#define INTELFSH16_CHIPS_MAX (8)

enum {
	INTELFSH16_INTEL_E28F400B = 0, /* 512KB, Intel 0x89 / 0x4471, bottom boot blocks */
	INTELFSH16_INTEL_TE28F160 /* 2MB, Sharp 0xb0 / 0xd0, 64KB blocks */
};

/* data: the contents (host order words), 0 to allocate them; they start erased */
void intelfsh16_init(int chip, int type, UINT16* data);
UINT16* intelfsh16_data(int chip);
UINT32 intelfsh16_size(int chip); /* in bytes */

UINT16 intelfsh16_read(int chip, UINT32 offset); /* word offset */
void intelfsh16_write(int chip, UINT32 offset, UINT16 data);
void intelfsh16_reset(int chip); /* the reset pin: back to read array mode */

/* the contents in the NVRAM file, as little endian words */
void intelfsh16_nvram_load(int chip, nvram_file* file, const char* tag);
void intelfsh16_nvram_save(int chip, nvram_file* file, const char* tag);

#endif

