// license:BSD-3-Clause
// copyright-holders:Phil Stroffolino, hap, R. Belmont, Andrea Mazzoleni
/*
 * Namco System 22 primitives and OpenGL renderer
 */

/*
 * Differences from MAME:
 * The primitives are the ones of namcos22_v.cpp, shared by the software and by
 * the OpenGL renderers. The latter does not exist in MAME, see namcos22gl.c.
 */

#ifndef __NAMCOS22GL_H
#define __NAMCOS22GL_H

typedef double poly3d_t;

#define SCREEN_W 640
#define SCREEN_H 480

typedef struct {
	poly3d_t x, y;
	poly3d_t p[4];
} vertex_t;

typedef struct {
	/* poly / sprites */
	int fog_r, fog_g, fog_b;
	const UINT32* pens;
	int bn;
	int prioverchar;
	int cmode;
	int shade_enabled;
	int texture_enabled;
	int fogfactor;
	/* ss22 */
	int polycolor_r, polycolor_g, polycolor_b;
	int fade_r, fade_g, fade_b;
	int fadefactor;
	int pfade_enabled;
	int alpha_enabled;
	int alpha;
	/* sprites */
	const UINT8* source;
	int line_modulo;
	int flipx;
	int flipy;
} object_data;

/*
 * where a primitive may draw: its clip rectangle, and the band of the thread
 * drawing it (the scanlines y with (y / BAND_STRIP) % nbands == band)
 */
typedef struct {
	int minx, maxx, miny, maxy;
	int band, nbands;
} raster_clip;

/* text layers, behind and over the scene */
#define NS22_GL_TEXT_LOW 0
#define NS22_GL_TEXT_HIGH 1
#define NS22_GL_TEXT_MAX 2

/* what is common to all the frame */
struct ns22_gl_frame {
	UINT32 bg; /* background color */
	int poly_fade[3]; /* color of the polygons, 256 for no change */
	int screen_fade[3]; /* color of the fade, or with System 22 its factors */
	int alpha_pen;
	const UINT32* pens; /* palette of 0x8000 colors */
	const UINT32* gamma[3]; /* one table for each component, already in position */
	int gamma_identity;
};

/* the memories are only read at the start of the context of OpenGL */
struct ns22_gl_rom {
	const UINT32* tilemap; /* 0x100000 entries, (tile << 12) | attr */
	const UINT8* tile; /* tiles of 16x16 */
	unsigned tile_size;
	const UINT8* sprite; /* tiles of 32x32 */
	unsigned sprite_size;
};

int ns22_gl_start(const struct ns22_gl_rom* rom, int is_ss22);
void ns22_gl_stop(void);

/*
 * The other functions are called by the asynchronous thread, to prepare what
 * the graphic thread draws when the frame is completed.
 */
void ns22_gl_begin(const struct ns22_gl_frame* frame);

/* add a primitive over the previous ones, already projected */
void ns22_gl_polygon(const raster_clip* rc, const object_data* extra, int count, const vertex_t* v);
void ns22_gl_sprite(const raster_clip* rc, const object_data* extra, const vertex_t* v);

/*
 * Set a row of a text layer, or 0 if it's empty. The pixels are RGBA, red in
 * the lower bits, and they are mixed with their alpha. With System 22 an alpha
 * of 128 is a shadow, that multiplies the scene.
 */
void ns22_gl_text(int layer, int y, const UINT32* row);

void ns22_gl_end(void);

#endif

