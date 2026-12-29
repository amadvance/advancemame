/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2026 Andrea Mazzoleni
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 * In addition, as a special exception, Andrea Mazzoleni
 * gives permission to link the code of this program with
 * the MAME library (or with modified versions of MAME that use the
 * same license as MAME), and distribute linked combinations including
 * the two.  You must obey the GNU General Public License in all
 * respects for all of the code used other than MAME.  If you modify
 * this file, you may extend this exception to your version of the
 * file, but you are not obligated to do so.  If you do not wish to
 * do so, delete this exception statement from your version.
 */

#include "portable.h"

#include "zip.h"
#include "unzip.h"
#include "endianrw.h"

#include <zlib.h>

/** Signatures of the ZIP structures. */
#define ZIPW_LO_SIGNATURE 0x04034b50
#define ZIPW_CO_SIGNATURE 0x02014b50
#define ZIPW_EO_SIGNATURE 0x06054b50

/** Version 2.0, the first one supporting deflate and directories. */
#define ZIPW_VERSION 20

/** Fixed date, 1980-01-01, the first one that can be represented. */
#define ZIPW_DATE 0x0021

/**
 * Limits of the format.
 * The maximum values of the fields are reserved to signal the use of Zip64.
 */
#define ZIPW_COUNT_MAX 0xFFFE
#define ZIPW_SIZE_MAX 0xFFFFFFFEU
#define ZIPW_NAME_MAX 0xFFFF

struct adv_zipw_struct {
	zipw_write_func* write; /**< Function to write the archive. */
	void* arg; /**< Argument of the function. */
	int error; /**< First error happened, 0 if none. */

	uint64_t offset; /**< Number of bytes written. */
	unsigned count; /**< Number of files written. */

	unsigned char* cd; /**< Central directory. */
	size_t cd_size; /**< Used size of the central directory. */
	size_t cd_max; /**< Allocated size of the central directory. */

	unsigned char* buffer; /**< Buffer for the compressed data. */
	size_t buffer_max; /**< Allocated size of the buffer. */

	z_stream z; /**< Compression stream, reused by all the files. */
	int z_level; /**< Compression level of the stream, or 0 if not initialized. */
};

adv_zipw* zipw_open(zipw_write_func* write, void* arg)
{
	adv_zipw* zip;

	zip = calloc(1, sizeof(adv_zipw));
	if (!zip)
		return 0;

	zip->write = write;
	zip->arg = arg;

	return zip;
}

/**
 * Write in the archive.
 */
static int zipw_write(adv_zipw* zip, const void* data, size_t size)
{
	if (size == 0)
		return 0;

	if (zip->write(zip->arg, data, size) != 0)
		return ZIPW_ERROR_WRITE;

	zip->offset += size;

	return 0;
}

/**
 * Compress the data in the buffer.
 * \param compressed_size Where to put the compressed size, or the original size if the data doesn't get smaller.
 */
static int zipw_compress(adv_zipw* zip, const void* data, size_t size, int level, size_t* compressed_size)
{
	int r;

	*compressed_size = size;

	/* the smallest deflate stream needs two bytes */
	if (level == ZIPW_LEVEL_STORE || size <= 2)
		return 0;

	if (zip->buffer_max < size) {
		free(zip->buffer);
		zip->buffer_max = 0;
		zip->buffer = malloc(size);
		if (!zip->buffer)
			return ZIPW_ERROR_MEMORY;
		zip->buffer_max = size;
	}

	if (zip->z_level != level) {
		if (zip->z_level != 0)
			deflateEnd(&zip->z);
		zip->z_level = 0;

		zip->z.zalloc = 0;
		zip->z.zfree = 0;
		zip->z.opaque = 0;

		/* the negative windowBits selects a stream without the zlib header */
		if (deflateInit2(&zip->z, level, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) != Z_OK)
			return ZIPW_ERROR_MEMORY;
		zip->z_level = level;
	} else {
		deflateReset(&zip->z);
	}

	/*
	 * The output space is one byte less than the input, so deflate completes
	 * the stream only if the data gets smaller.
	 */
	zip->z.next_in = (Bytef*)data;
	zip->z.avail_in = size;
	zip->z.next_out = zip->buffer;
	zip->z.avail_out = size - 1;

	r = deflate(&zip->z, Z_FINISH);
	if (r == Z_STREAM_END)
		*compressed_size = size - 1 - zip->z.avail_out;

	return 0;
}

/**
 * Reserve space at the end of the central directory.
 */
static unsigned char* zipw_directory(adv_zipw* zip, size_t size)
{
	unsigned char* ptr;

	if (zip->cd_size + size > zip->cd_max) {
		size_t cd_max = 2 * (zip->cd_size + size);
		unsigned char* cd = realloc(zip->cd, cd_max);
		if (!cd)
			return 0;
		zip->cd = cd;
		zip->cd_max = cd_max;
	}

	ptr = zip->cd + zip->cd_size;
	zip->cd_size += size;

	return ptr;
}

static int zipw_add_file(adv_zipw* zip, const char* name, const void* data, size_t size, int level)
{
	unsigned char lo[ZIP_LO_FIXED];
	unsigned char* co;
	size_t name_size = strlen(name);
	size_t compressed_size;
	unsigned method;
	unsigned crc;
	uint64_t offset = zip->offset;
	int r;

	if (zip->count >= ZIPW_COUNT_MAX || size > ZIPW_SIZE_MAX || name_size > ZIPW_NAME_MAX)
		return ZIPW_ERROR_LIMIT;

	r = zipw_compress(zip, data, size, level, &compressed_size);
	if (r != 0)
		return r;

	if (offset + ZIP_LO_FIXED + name_size + compressed_size > ZIPW_SIZE_MAX)
		return ZIPW_ERROR_LIMIT;

	method = compressed_size < size ? ZIP_METHOD_DEFLATE : ZIP_METHOD_STORED;
	crc = crc32(0, data, size);

	/* local header, all the values are already known and there is no need of a data descriptor */
	memset(lo, 0, sizeof(lo));
	le_uint32_write(lo + ZIP_LO_local_file_header_signature, ZIPW_LO_SIGNATURE);
	le_uint16_write(lo + ZIP_LO_version_needed_to_extract, ZIPW_VERSION);
	le_uint16_write(lo + ZIP_LO_compression_method, method);
	le_uint16_write(lo + ZIP_LO_last_mod_file_date, ZIPW_DATE);
	le_uint32_write(lo + ZIP_LO_crc, crc);
	le_uint32_write(lo + ZIP_LO_compressed_size, compressed_size);
	le_uint32_write(lo + ZIP_LO_uncompressed_size, size);
	le_uint16_write(lo + ZIP_LO_filename_length, name_size);

	if (zipw_write(zip, lo, sizeof(lo)) != 0
		|| zipw_write(zip, name, name_size) != 0
		|| zipw_write(zip, method == ZIP_METHOD_STORED ? data : zip->buffer, compressed_size) != 0)
		return ZIPW_ERROR_WRITE;

	/* entry in the central directory */
	co = zipw_directory(zip, ZIP_CO_FIXED + name_size);
	if (!co)
		return ZIPW_ERROR_MEMORY;

	memset(co, 0, ZIP_CO_FIXED);
	le_uint32_write(co + ZIP_CO_central_file_header_signature, ZIPW_CO_SIGNATURE);
	le_uint16_write(co + ZIP_CO_version_made_by, ZIPW_VERSION);
	le_uint16_write(co + ZIP_CO_version_needed_to_extract, ZIPW_VERSION);
	le_uint16_write(co + ZIP_CO_compression_method, method);
	le_uint16_write(co + ZIP_CO_last_mod_file_date, ZIPW_DATE);
	le_uint32_write(co + ZIP_CO_crc32, crc);
	le_uint32_write(co + ZIP_CO_compressed_size, compressed_size);
	le_uint32_write(co + ZIP_CO_uncompressed_size, size);
	le_uint16_write(co + ZIP_CO_filename_length, name_size);
	le_uint32_write(co + ZIP_CO_relative_offset_of_local_header, offset);
	memcpy(co + ZIP_CO_FIXED, name, name_size);

	++zip->count;

	return 0;
}

int zipw_add(adv_zipw* zip, const char* name, const void* data, size_t size, int level)
{
	if (zip->error == 0)
		zip->error = zipw_add_file(zip, name, data, size, level);

	return zip->error;
}

/**
 * Write the central directory.
 */
static int zipw_finish(adv_zipw* zip)
{
	unsigned char eo[ZIP_EO_FIXED];
	uint64_t offset = zip->offset;

	if (offset + zip->cd_size > ZIPW_SIZE_MAX)
		return ZIPW_ERROR_LIMIT;

	memset(eo, 0, sizeof(eo));
	le_uint32_write(eo + ZIP_EO_end_of_central_dir_signature, ZIPW_EO_SIGNATURE);
	le_uint16_write(eo + ZIP_EO_total_entries_cent_dir_this_disk, zip->count);
	le_uint16_write(eo + ZIP_EO_total_entries_cent_dir, zip->count);
	le_uint32_write(eo + ZIP_EO_size_of_cent_dir, zip->cd_size);
	le_uint32_write(eo + ZIP_EO_offset_to_start_of_cent_dir, offset);

	if (zipw_write(zip, zip->cd, zip->cd_size) != 0
		|| zipw_write(zip, eo, sizeof(eo)) != 0)
		return ZIPW_ERROR_WRITE;

	return 0;
}

int zipw_close(adv_zipw* zip)
{
	int error;

	if (zip->error == 0)
		zip->error = zipw_finish(zip);

	error = zip->error;

	if (zip->z_level != 0)
		deflateEnd(&zip->z);
	free(zip->buffer);
	free(zip->cd);
	free(zip);

	return error;
}

