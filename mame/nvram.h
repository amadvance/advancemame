// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * NVRAM archives.
 */

#ifndef __NVRAM_H__
#define __NVRAM_H__

#include "mamecore.h"

typedef struct _nvram_file nvram_file;

/* load the NVRAM of the running system, or set the defaults if it's missing */
void nvram_load(void);

/* save the NVRAM of the running system */
void nvram_save(void);

/**
 * Read the data of a device.
 * The data is not changed if the function fails, and the caller has to set the defaults.
 * \param file Archive received by the NVRAM handler, or 0 if there is no archive.
 * \param tag Tag of the device in MAME, with ':' replaced by '_'.
 * \return TRUE if the data is loaded, FALSE if it's missing or with a different size.
 */
int nvram_read(nvram_file* file, const char* tag, void* data, size_t size);

/**
 * Write the data of a device.
 * A handler can be called more than once for each save, and it must always write the
 * same data. The tags must be unique in the archive.
 */
void nvram_write(nvram_file* file, const char* tag, const void* data, size_t size);

/*
 * Load and save only the pages changed by the game, for the big flash memories already
 * filled by the ROMs. Each range of contiguous pages is saved in its own file, named
 * <tag>/<offset>, with the offset in bytes from the start of the memory, in hexadecimal.
 * The changed array has a flag for each page, set also by the load.
 */
void nvram_read_pages(nvram_file* file, const char* tag, UINT8* data, size_t page_size, UINT32 page_count, UINT8* changed);
void nvram_write_pages(nvram_file* file, const char* tag, const UINT8* data, size_t page_size, UINT32 page_count, const UINT8* changed);

/* size of the data of a device in the archive, 0 if it's missing */
size_t nvram_get_size(nvram_file* file, const char* tag);

/* tag specified by the running system with MDRV_NVRAM_TAG(), or the default one */
const char* nvram_tag(const char* default_tag);

/* like nvram_read() and nvram_write(), for an array of UINT16 saved in little-endian format */
int nvram_read16(nvram_file* file, const char* tag, UINT16* data, size_t size);
void nvram_write16(nvram_file* file, const char* tag, const UINT16* data, size_t size);

/* the same in big-endian format, like the 16 bits flash memories in MAME */
int nvram_read16be(nvram_file* file, const char* tag, UINT16* data, size_t size);
void nvram_write16be(nvram_file* file, const char* tag, const UINT16* data, size_t size);

#endif

