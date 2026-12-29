// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * NVRAM archives.
 *
 * The NVRAM of a system is a standard ZIP archive, with the .nv extension, containing a
 * file for each persistent device, with only the raw data of the device:
 *
 *   nv1/<tag>
 *   nv1/<tag>/<offset>
 *
 * nv1   Version of the format. It changes only if the names or the contents of the
 *       existing files change, not when a driver adds or resizes a device.
 * <tag> Tag of the device in MAME, with ':' replaced by '_', like the name of the file that
 *       MAME writes in the nvram/<system> directory. The devices not existing in MAME have
 *       a name of the same style.
 * <offset> Only for the big memories already filled by the ROMs, where only the ranges
 *       changed by the game are saved. It's the position of the data in the device, in bytes,
 *       with 8 hexadecimal digits.
 */

/*
 * Differences from MAME:
 * - The files of the devices are in a single ZIP archive for each system, instead of in a
 *   directory. The contents are the same, if the device is emulated in the same way.
 * - Some big flash memories already filled by the ROMs are saved only if they are changed,
 *   or only for the changed ranges, to not store again most of the ROMs.
 */

#include "driver.h"
#include "unzip.h"
/* explicit path to avoid the system header of libzip with the same name */
#include "../advance/lib/zip.h"
#include <zlib.h>

/* root directory in the archive, it identifies the version of the format */
#define NVRAM_ROOT "nv1/"

/* the fastest level, the best ones save little space and are a lot slower with the big flash memories */
#define NVRAM_LEVEL 1

enum {
	NVRAM_MODE_LOAD,
	NVRAM_MODE_COMPARE,
	NVRAM_MODE_SAVE
};

/* file of the archive */
typedef struct _nvram_record nvram_record;
struct _nvram_record {
	nvram_record* next;
	char* name; /* without the root directory */
	size_t size;
	UINT32 crc;
	UINT8* data; /* only when loading */
};

struct _nvram_file {
	int mode;
	nvram_record* record_list; /* files of the existing archive */
	int record_count;
	int write_count; /* number of the files written by the handler */
	int is_changed; /* if a written file is not the one in the existing archive */
	adv_zipw* zip;
};

static void nvram_warning(const char* text, ...) ATTR_PRINTF(1, 2);

/**
 * Report a problem to the user.
 * They are never fatal, because the game can always start with the defaults.
 */
static void nvram_warning(const char* text, ...)
{
	char buffer[180]; /* limited by the size of the popup */
	va_list arg;

	va_start(arg, text);
	vsnprintf(buffer, sizeof(buffer), text, arg);
	va_end(arg);

	logerror("%s\n", buffer);
	fprintf(stderr, "%s\n", buffer);
	ui_popup("%s", buffer);
}

static void nvram_path(char* path, size_t size, const char* suffix)
{
	snprintf(path, size, "%s.nv%s", Machine->gamedrv->name, suffix);
}

static int nvram_exists(const char* path)
{
	osd_file_error error;
	osd_file* file = osd_fopen(FILETYPE_NVRAM, 0, path, "rb", &error);

	if (!file)
		return FALSE;

	osd_fclose(file);
	return TRUE;
}

static void nvram_free(nvram_file* file)
{
	while (file->record_list) {
		nvram_record* record = file->record_list;
		file->record_list = record->next;
		free(record->name);
		free(record->data);
		free(record);
	}
}

/**
 * Read the list of the files in the archive, and also their data if requested.
 * Everything is checked here, so a damaged archive never loads only some devices.
 * \return FALSE if the archive is not valid.
 */
static int nvram_open(nvram_file* file, const char* path, int read_data)
{
	zip_file* zip;
	zip_entry* ent;
	int result = TRUE;

	zip = openzip(FILETYPE_NVRAM, 0, path);
	if (!zip)
		return FALSE;

	while (result && (ent = readzip(zip)) != 0) {
		size_t length = strlen(ent->name);
		nvram_record* record;

		/* ignore the directories, added when the archive is recreated by other tools */
		if (length != 0 && ent->name[length - 1] == '/')
			continue;

		if (strncmp(ent->name, NVRAM_ROOT, strlen(NVRAM_ROOT)) != 0) {
			result = FALSE;
			break;
		}

		record = malloc_or_die(sizeof(nvram_record));
		record->name = mame_strdup(ent->name + strlen(NVRAM_ROOT));
		record->size = ent->uncompressed_size;
		record->crc = ent->crc32;
		record->data = 0;
		record->next = file->record_list;
		file->record_list = record;
		++file->record_count;

		if (read_data) {
			/* a damaged archive can have any size, then it's not a fatal error */
			record->data = malloc(record->size + 1);
			result = record->data != 0
				&& readuncompresszip(zip, ent, (char*)record->data) == 0
				&& crc32(0, record->data, record->size) == record->crc;
		}
	}

	closezip(zip);

	/* an archive without files is never written */
	return result && file->record_count != 0;
}

static nvram_record* nvram_find(nvram_file* file, const char* tag)
{
	nvram_record* record;

	for (record = file->record_list; record; record = record->next)
		if (strcmp(record->name, tag) == 0)
			return record;

	return 0;
}

int nvram_read(nvram_file* file, const char* tag, void* data, size_t size)
{
	nvram_record* record;

	if (!file)
		return FALSE;

	record = nvram_find(file, tag);
	if (!record) {
		nvram_warning("Warning: The NVRAM has no %.60s, using its default", tag);
		return FALSE;
	}
	if (record->size != size) {
		nvram_warning("Warning: The NVRAM has a wrong size of %.60s, using its default", tag);
		return FALSE;
	}

	memcpy(data, record->data, size);
	return TRUE;
}

void nvram_write(nvram_file* file, const char* tag, const void* data, size_t size)
{
	++file->write_count;

	if (file->mode == NVRAM_MODE_COMPARE) {
		if (!file->is_changed) {
			const nvram_record* record = nvram_find(file, tag);

			file->is_changed = !record || record->size != size || record->crc != crc32(0, data, size);
		}
	} else {
		char name[128];

		snprintf(name, sizeof(name), NVRAM_ROOT "%s", tag);

		/* the errors are not returned, they are kept by the archive until it's closed */
		zipw_add(file->zip, name, data, size, NVRAM_LEVEL);
	}
}

void nvram_read_pages(nvram_file* file, const char* tag, UINT8* data, size_t page_size, UINT32 page_count, UINT8* changed)
{
	size_t length = strlen(tag);
	size_t total = page_size * page_count;
	nvram_record* record;

	/* without files nothing is changed, and it isn't an error */
	for (record = file ? file->record_list : 0; record; record = record->next) {
		unsigned offset;
		char end;

		if (strncmp(record->name, tag, length) != 0 || record->name[length] != '/')
			continue;

		if (sscanf(record->name + length + 1, "%8x%c", &offset, &end) != 1
			|| offset % page_size != 0 || record->size % page_size != 0
			|| offset > total || record->size > total - offset) {
			nvram_warning("Warning: The NVRAM has a wrong range %.60s, ignoring it", record->name);
			continue;
		}

		memcpy(data + offset, record->data, record->size);
		memset(changed + offset / page_size, 1, record->size / page_size);
	}
}

void nvram_write_pages(nvram_file* file, const char* tag, const UINT8* data, size_t page_size, UINT32 page_count, const UINT8* changed)
{
	UINT32 page = 0;

	while (page < page_count) {
		UINT32 start = page;
		char name[64];

		while (page < page_count && changed[page])
			++page;

		if (page == start) {
			++page;
			continue;
		}

		snprintf(name, sizeof(name), "%s/%08x", tag, (unsigned)(start * page_size));
		nvram_write(file, name, data + start * page_size, (page - start) * page_size);
	}
}

size_t nvram_get_size(nvram_file* file, const char* tag)
{
	nvram_record* record = file ? nvram_find(file, tag) : 0;

	return record ? record->size : 0;
}

const char* nvram_tag(const char* default_tag)
{
	return Machine->drv->nvram_tag ? Machine->drv->nvram_tag : default_tag;
}

static int nvram_read_word(nvram_file* file, const char* tag, UINT16* data, size_t size, int swap)
{
	size_t i;

	if (!nvram_read(file, tag, data, size))
		return FALSE;

	if (swap)
		for (i = 0; i < size / 2; ++i)
			data[i] = FLIPENDIAN_INT16(data[i]);

	return TRUE;
}

static void nvram_write_word(nvram_file* file, const char* tag, const UINT16* data, size_t size, int swap)
{
	UINT16* buffer;
	size_t i;

	if (!swap) {
		nvram_write(file, tag, data, size);
		return;
	}

	buffer = malloc_or_die(size);
	for (i = 0; i < size / 2; ++i)
		buffer[i] = FLIPENDIAN_INT16(data[i]);
	nvram_write(file, tag, buffer, size);
	free(buffer);
}

#ifdef LSB_FIRST
#define NVRAM_SWAP_LE FALSE
#define NVRAM_SWAP_BE TRUE
#else
#define NVRAM_SWAP_LE TRUE
#define NVRAM_SWAP_BE FALSE
#endif

int nvram_read16(nvram_file* file, const char* tag, UINT16* data, size_t size)
{
	return nvram_read_word(file, tag, data, size, NVRAM_SWAP_LE);
}

void nvram_write16(nvram_file* file, const char* tag, const UINT16* data, size_t size)
{
	nvram_write_word(file, tag, data, size, NVRAM_SWAP_LE);
}

int nvram_read16be(nvram_file* file, const char* tag, UINT16* data, size_t size)
{
	return nvram_read_word(file, tag, data, size, NVRAM_SWAP_BE);
}

void nvram_write16be(nvram_file* file, const char* tag, const UINT16* data, size_t size)
{
	nvram_write_word(file, tag, data, size, NVRAM_SWAP_BE);
}

void nvram_load(void)
{
	char path[128];
	nvram_file file;

	if (!Machine->drv->nvram_handler)
		return;

	memset(&file, 0, sizeof(file));
	file.mode = NVRAM_MODE_LOAD;
	nvram_path(path, sizeof(path), "");

	if (!nvram_exists(path)) {
		(*Machine->drv->nvram_handler)(0, 0);
	} else if (nvram_open(&file, path, TRUE)) {
		(*Machine->drv->nvram_handler)(&file, 0);
	} else {
		char old_path[128];

		/*
		 * Keep the file, that otherwise is lost with the save at the exit. It can also be one
		 * in the format of the previous versions.
		 */
		nvram_path(old_path, sizeof(old_path), ".old");
		if (osd_rename_file(FILETYPE_NVRAM, 0, path, old_path) == 0)
			nvram_warning("Warning: The NVRAM is not valid, renamed to %.60s and using the defaults", old_path);
		else
			nvram_warning("Warning: The NVRAM is not valid, using the defaults");

		(*Machine->drv->nvram_handler)(0, 0);
	}

	nvram_free(&file);
}

static int nvram_zip_write(void* arg, const void* data, size_t size)
{
	return osd_fwrite(arg, data, size) == size ? 0 : -1;
}

void nvram_save(void)
{
	char path[128];
	char temp_path[128];
	nvram_file file;
	osd_file* output;
	osd_file_error open_error;
	int error;

	if (!Machine->drv->nvram_handler)
		return;

	nvram_path(path, sizeof(path), "");
	nvram_path(temp_path, sizeof(temp_path), ".tmp");

	/*
	 * Call the handler a first time only to compare the data with the existing archive, and
	 * do not write if nothing is changed. The flash memories can be of a hundred of megabytes,
	 * and usually they change only with the installation of the game.
	 */
	memset(&file, 0, sizeof(file));
	file.mode = NVRAM_MODE_COMPARE;
	if (!nvram_exists(path) || !nvram_open(&file, path, FALSE))
		file.is_changed = TRUE;
	(*Machine->drv->nvram_handler)(&file, 1);
	if (file.write_count != file.record_count)
		file.is_changed = TRUE;
	nvram_free(&file);

	if (!file.is_changed || file.write_count == 0)
		return;

	/*
	 * Write in a temporary file, to keep the previous NVRAM if something fails or if the
	 * emulator is interrupted.
	 */
	output = osd_fopen(FILETYPE_NVRAM, 0, temp_path, "wb", &open_error);
	if (!output) {
		nvram_warning("Error: Failed to save the NVRAM, unable to create the file");
		return;
	}

	memset(&file, 0, sizeof(file));
	file.mode = NVRAM_MODE_SAVE;
	file.zip = zipw_open(nvram_zip_write, output);
	if (file.zip) {
		(*Machine->drv->nvram_handler)(&file, 1);
		error = zipw_close(file.zip);
	} else
		error = ZIPW_ERROR_MEMORY;

	/* the close writes the last buffered data and it can also fail */
	if (osd_fclose(output) != 0 && error == 0)
		error = ZIPW_ERROR_WRITE;

	if (error == 0 && osd_rename_file(FILETYPE_NVRAM, 0, temp_path, path) != 0)
		error = ZIPW_ERROR_WRITE;

	if (error != 0) {
		osd_remove_file(FILETYPE_NVRAM, 0, temp_path);
		nvram_warning("Error: Failed to save the NVRAM");
	}
}

