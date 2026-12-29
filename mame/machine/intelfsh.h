// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Intel Flash ROM emulation
 */

/*
 * Differences from MAME:
 * Expose AMD 29F032 and AMD 29LV160DT through the legacy flash interface,
 * with the accessors of a byte-wide flash on a 64-bit big-endian bus, and
 * the initialization of a flash left out of the save states.
 */

#ifndef _INTELFLASH_H_
#define _INTELFLASH_H_

#define FLASH_CHIPS_MAX (56)

#define FLASH_INTEL_28F016S5 (0)
#define FLASH_SHARP_LH28F400 (1)
#define FLASH_FUJITSU_29F016A (2)
#define FLASH_INTEL_E28F008SA (3)
#define FLASH_INTEL_TE28F160 (4)

#define FLASH_INTEL_28F640J5 (5)
#define FLASH_MACRONIX_29L001MC (6)
#define FLASH_AMD_29F032 (7)
#define FLASH_AMD_29LV160DT (8)

extern void intelflash_reset(int chip);
extern void intelflash_init(int chip, int type, void* data);
extern void intelflash_init_rom(int chip, int type, void* data);
extern UINT32 intelflash_read(int chip, UINT32 address);
extern UINT64 intelflash_read8_64le(int chip, UINT32 address, UINT64 mem_mask);
extern void intelflash_init_64be(int chip, int type, void* data);
extern UINT64 intelflash_read8_64be(int chip, UINT32 address, UINT64 mem_mask);
extern void intelflash_write8_64be(int chip, UINT32 address, UINT64 data, UINT64 mem_mask);
extern void intelflash_write(int chip, UINT32 address, UINT32 value);
extern void nvram_handler_intelflash(int chip, nvram_file* file, const char* tag, int read_or_write);
extern void* intelflash_getmemptr(int chip);

#endif

