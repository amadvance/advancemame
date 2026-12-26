// license:BSD-3-Clause
// copyright-holders:R. Belmont, Olivier Galibert, ElSemi, Angelo Salese, Matthew Daniels, Andrea Mazzoleni
/*
 * Sega Model 2 polygons and OpenGL renderer
 */

/*
 * Differences from MAME:
 *
 * The polygons are the ones of model2_v.cpp, shared by the software and by the
 * OpenGL renderers. The latter does not exist in MAME, see model2gl.c.
 */

#ifndef MODEL2GL_H
#define MODEL2GL_H

typedef struct {
	float x, y;
	float p[ 4 ];
} poly_vertex;

#define pz p[0]
#define pu p[1]
#define pv p[2]

typedef struct polygon {
	struct polygon* next;
	poly_vertex v[ 8 ];
	UINT8 num_vertices;
	UINT16 z;
	UINT16 texheader[ 4 ];
	UINT8 luma;
	INT32 texlod;
	INT16 viewport[ 4 ];
	INT16 center[ 2 ];
	UINT8 window;
	int minx, maxx, miny, maxy; /* viewport on the screen, limits included */
	int ystart, ystop; /* rows covered on the screen, the last one excluded */
} polygon;

#define MAX_POLYGONS 32768

#define M2_WIDTH 496
#define M2_HEIGHT 384

/* tile layers, behind and over the polygons */
#define M2_GL_LAYER_LOW 0
#define M2_GL_LAYER_HIGH 1
#define M2_GL_LAYER_MAX 2

int m2_gl_start(void);
void m2_gl_stop(void);

/*
 * The other functions are called by the asynchronous thread, to prepare what
 * the graphic thread draws when the frame is completed.
 */

/* set the colors of a layer, the pixels equal to empty are transparent */
void m2_gl_layer(int layer, mame_bitmap* bitmap, int empty);

/* copy the texture and the color memories, only the parts changed */
void m2_gl_memory(const UINT16* palram, const UINT16* colorxlat, const UINT8* lumaram);

/* set the polygons, projected and in front to back order */
void m2_gl_polygon(polygon* const* list, int count);

/* if the polygons are visible */
void m2_gl_visible(int visible);

#endif

