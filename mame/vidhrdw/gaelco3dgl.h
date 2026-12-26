// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Andrea Mazzoleni
/*
 * Gaelco 3D polygons and OpenGL renderer
 */

/*
 * Differences from MAME:
 *
 * The parameters of the polygons are the ones of gaelco3d.c, shared by the
 * software and by the OpenGL renderers. The latter does not exist in MAME, see
 * gaelco3dgl.c.
 */

#ifndef GAELCO3DGL_H
#define GAELCO3DGL_H

/* the values are linear in the bitmap, the texture coordinates are in 1/256 of texel */
struct gaelco3d_polydata {
	UINT32 tex, color;
	float ooz_dx, ooz_dy, ooz_base;
	float uoz_dx, uoz_dy, uoz_base;
	float voz_dx, voz_dy, voz_base;
	float z0;
};

int gaelco3d_gl_start(void);

/* queue a polygon, as a fan of triangles in bitmap coordinates */
void gaelco3d_gl_polygon(const struct gaelco3d_polydata* extra, int count, const poly_vertex* v);

/* set a color, in 15 bits, for the next polygons */
void gaelco3d_gl_palette(offs_t offset, UINT16 color);

/* pass the queued polygons to the graphic thread, that must be idle */
void gaelco3d_gl_update(void);

#endif

