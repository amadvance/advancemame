/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 1999, 2000, 2001, 2002, 2003 Andrea Mazzoleni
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
 * OS services.
 */

/** \addtogroup System */
/*@{*/

#ifndef __OS_H
#define __OS_H

#include "conf.h"

/* *INDENT-OFF* */
#ifdef __cplusplus
extern "C" {
#endif
/* *INDENT-ON* */

/***************************************************************************/
/* Init/Done */

/**
 * Initialize the OS.
 */
int os_init(adv_conf* context);

/**
 * Deinitialize the OS.
 */
void os_done(void);

/**
 * Initialize the inner OS.
 */
int os_inner_init(const char* title);

/**
 * Deinitialize the inner OS.
 */
void os_inner_done(void);

/**
 * Poll the OS event queue.
 */
void os_poll(void);

/**
 * Signaling tha the program is starting.
 */
void os_fire(void);

/**
 * Main program function.
 * The user must implement this function instead of main().
 */
int os_main(int argc, char* argv[]);

/***************************************************************************/
/* Signal */

/**
 * Check if program termination was requested.
 */
int os_is_quit(void);

/**
 * Request an orderly program termination after a signal.
 * It only sets a flag, then it can be called from a signal handler. The
 * program must poll os_is_quit(), and it terminates with the exit code
 * OS_EXIT_SIGNAL + signum. Only on Linux and Windows.
 */
void os_quit(int signum);

/**
 * Manage a signal.
 * The user must implement this function.
 * Eventually call simply os_default_signal().
 */
void os_signal(int signum, void* info, void* context);

/**
 * Default behaviour for a signal.
 */
void os_default_signal(int signum, void* info, void* context);

/**
 * Terminate the program with the specified exit code if it's still running
 * after a few seconds. Used to not hang in a deadlock while restoring the
 * devices. Only the first call has effect. Only on Linux.
 */
void os_watchdog(int exit_code);

/**
 * Exit codes of the program.
 * They are documented in doc/advmame.d, and frontends may depend on them.
 */
#define OS_EXIT_SUCCESS 0
#define OS_EXIT_ERROR 1 /* generic error */
#define OS_EXIT_COMMAND_LINE 2 /* invalid command line */
#define OS_EXIT_CONFIG 3 /* invalid configuration */
#define OS_EXIT_GAME 4 /* game not available */
#define OS_EXIT_MISSING_FILES 5 /* missing roms or disk images */
#define OS_EXIT_DEVICE 6 /* device initialization */
#define OS_EXIT_FILE 7 /* log, record, playback and debug files */
#define OS_EXIT_EMULATION 8 /* emulation fatal error */
#define OS_EXIT_OUT_OF_MEMORY 9 /* only with USE_WRAP_MALLOC */
#define OS_EXIT_SIGNAL 128 /* base value, the signal number is added */

/* *INDENT-OFF* */
#ifdef __cplusplus
}
#endif
/* *INDENT-ON* */

#endif

/*@}*/

