// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * 3dfx Voodoo 1/2/3 and Banshee OpenGL renderer
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME. See voodoogl.c.
 */

#ifndef __VOODOOGL_H
#define __VOODOOGL_H

/* pages of the texture memory, tracked to copy only the changes */
#define VOODOO_GL_PAGE_SHIFT 12
#define VOODOO_GL_PAGES (16 << (20 - VOODOO_GL_PAGE_SHIFT))

/* pages written by the CPU, and not sent yet to the graphic thread */
extern UINT8 voodoo_gl_dirty[MAX_TMU][VOODOO_GL_PAGES];

/* images drawn by OpenGL in each page of the shared memory of the Banshee */
extern UINT32 voodoo_gl_drawn[VOODOO_GL_PAGES];

/*
 * The functions are called only by the emulation thread, and only the ones
 * with v->gl_present are valid with the software rendering. The others need
 * v->gl_active, that means that the triangles are drawn by OpenGL.
 */

/* with v->gl_present */
int voodoo_gl_is_ready(voodoo_state* v); /* once for each frame, with the software rendering */
void voodoo_gl_resume(voodoo_state* v);
void voodoo_gl_suspend(voodoo_state* v);

/* defined in voodoo.c, the limits are in the format of clipLowYHighY */
UINT32 voodoo_get_clip_rows(const voodoo_state* v);

/* with v->gl_active */
void voodoo_gl_triangle(voodoo_state* v, int target, UINT32 texmode0, UINT32 texmode1);
void voodoo_gl_fastfill(voodoo_state* v, int target);
void voodoo_gl_pixel(voodoo_state* v, int target, int x, int y, int present, rgb_t color, UINT16 depth);
void voodoo_gl_swap(voodoo_state* v);
void voodoo_gl_publish(voodoo_state* v); /* once for each frame, also if not displayed */
void voodoo_gl_display(voodoo_state* v, const rectangle* area, const rectangle* position, int monitor, int flip); /* publish and display */
void voodoo_gl_overwrite(UINT32 address, UINT32 length);
int voodoo_gl_copy(voodoo_state* v, UINT32 source_address, UINT32 source_stride, int source_x, int source_y,
	UINT32 address, UINT32 stride, int x, int y, int width, int height);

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

/**
 * Register a write in the shared memory of the Banshee.
 */
INLINE void voodoo_gl_memory_write(voodoo_state* v, UINT32 address, UINT32 length)
{
	UINT32 page;

	for (page = address >> VOODOO_GL_PAGE_SHIFT; page <= (address + length - 1) >> VOODOO_GL_PAGE_SHIFT && page < VOODOO_GL_PAGES; ++page) {
		voodoo_gl_dirty[0][page] = 1;
		if (voodoo_gl_drawn[page])
			voodoo_gl_overwrite(address, length);
	}
	v->gl_texture_dirty = 1;
}

#endif

