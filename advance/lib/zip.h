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

/** \file
 * ZIP file writer.
 */

#ifndef __ZIP_H
#define __ZIP_H

/* *INDENT-OFF* */
#ifdef __cplusplus
extern "C" {
#endif
/* *INDENT-ON* */

#include <stddef.h>

/** \addtogroup ZIPFile */
/*@{*/

/** The write callback failed. */
#define ZIPW_ERROR_WRITE -1

/** Out of memory. */
#define ZIPW_ERROR_MEMORY -2

/** The archive exceeds the limits of the ZIP format without the Zip64 extension. */
#define ZIPW_ERROR_LIMIT -3

/** Compression level to store the data without compressing it. */
#define ZIPW_LEVEL_STORE 0

/**
 * ZIP writer context.
 */
typedef struct adv_zipw_struct adv_zipw;

/**
 * Function called to write the archive.
 * The archive is always written sequentially, without seeking back.
 * \param arg Argument specified in zipw_open().
 * \param data Data to write.
 * \param size Size in bytes of the data.
 * \return
 *  - ==0 success
 *  - !=0 error
 */
typedef int zipw_write_func(void* arg, const void* data, size_t size);

/**
 * Start a new archive.
 * \param write Function called to write the archive.
 * \param arg Argument passed to the function.
 * \return
 *  - !=0 success, archive
 *  - ==0 error, out of memory
 */
adv_zipw* zipw_open(zipw_write_func* write, void* arg);

/**
 * Add a file to the archive.
 * The date of the file is always the same, to obtain identical archives from
 * identical data. The caller has to ensure that the names are unique.
 *
 * After an error, all the next calls do nothing and return the same error.
 * \param zip Opened archive.
 * \param name Name of the file, with '/' as directory separator.
 * \param data Data of the file.
 * \param size Size in bytes of the data.
 * \param level Compression level, from 1 to 9, or ::ZIPW_LEVEL_STORE.
 * The data that doesn't get smaller is always stored.
 * \return
 *  - ==0 success
 *  - !=0 error, one of ZIPW_ERROR_*
 */
int zipw_add(adv_zipw* zip, const char* name, const void* data, size_t size, int level);

/**
 * Complete the archive writing the directory, and free the context.
 * After an error in zipw_add() it only frees the context.
 * \param zip Opened archive.
 * \return
 *  - ==0 success
 *  - !=0 first error happened in the archive, one of ZIPW_ERROR_*
 */
int zipw_close(adv_zipw* zip);

/*@}*/

/* *INDENT-OFF* */
#ifdef __cplusplus
}
#endif
/* *INDENT-ON* */

#endif

