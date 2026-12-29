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
 * OpenGL ES 2.0 compatibility layer.
 */

#ifndef __GLES2_H
#define __GLES2_H

#include "osdgl.h"

/** Sources to add before and after the ones of the programs. */
extern const char GLES2_VERTEX_BEGIN[];
extern const char GLES2_FRAGMENT_BEGIN[];
extern const char GLES2_FRAGMENT_END[];

/**
 * Replace the functions missing in OpenGL ES 2.0.
 * \param gl Functions loaded from the context, that must be current.
 */
adv_error advance_gles2_init(struct osd_gl_api* gl, void* (*proc_get)(const char* name));
void advance_gles2_done(void);

#endif

