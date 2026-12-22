// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * 3dfx Voodoo 1/2 OpenGL renderer
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME. See voodoogl.c.
 */

#ifndef __VOODOOGL_H
#define __VOODOOGL_H

/* pages of the texture memory, tracked to copy only the changes */
#define VOODOO_GL_PAGE_SHIFT 12
#define VOODOO_GL_PAGES (4 << (20 - VOODOO_GL_PAGE_SHIFT))

/* pages written by the CPU, and not sent yet to the graphic thread */
extern UINT8 voodoo_gl_dirty[MAX_TMU][VOODOO_GL_PAGES];

/*
 * The functions are called only by the emulation thread, and only the ones
 * with v->gl_present are valid with the software rendering. The others need
 * v->gl_active, that means that the triangles are drawn by OpenGL.
 */

/* with v->gl_present */
int voodoo_gl_is_ready(voodoo_state* v); /* once for each frame, with the software rendering */
void voodoo_gl_resume(voodoo_state* v);
void voodoo_gl_suspend(voodoo_state* v);

/* with v->gl_active */
void voodoo_gl_triangle(voodoo_state* v, int target, UINT32 texmode0, UINT32 texmode1);
void voodoo_gl_fastfill(voodoo_state* v, int target);
void voodoo_gl_pixel(voodoo_state* v, int target, int x, int y, int present, rgb_t color, UINT16 depth);
void voodoo_gl_swap(voodoo_state* v);
void voodoo_gl_display(voodoo_state* v, const rectangle* cliprect);

/* start the renderer, setting v->gl_present if it can be used */
void voodoo_gl_start(voodoo_state* v, UINT32 tmem0, UINT32 tmem1);

/**
 * Register a write in the texture memory.
 */
INLINE void voodoo_gl_texture_write(voodoo_state* v, int tmu, UINT32 address)
{
	voodoo_gl_dirty[tmu][address >> VOODOO_GL_PAGE_SHIFT] = 1;
	v->gl_texture_dirty = 1;
}

#endif

