// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andrea Mazzoleni
/*
 * PowerVR2 geometry shared by the software and the OpenGL renderers
 */

/*
 * Differences from MAME:
 * The structures come from the PowerVR2 emulation of MAME 0.162. The OpenGL
 * renderer does not exist in MAME.
 */

#ifndef __POWERVR2GL_H__
#define __POWERVR2GL_H__

#define PVR_TEXTURE_PAGE_SHIFT 12
#define PVR_VRAM_MAX_MASK 0xffffff
#define PVR_TEXTURE_PAGES ((PVR_VRAM_MAX_MASK + 1) >> PVR_TEXTURE_PAGE_SHIFT)
#define PVR_PALETTE_SIZE 0x400

#define PVR_DEPTH_NEVER 256

typedef struct texinfo {
	UINT32 address, vqbase;
	UINT32 nontextured_pal_int;
	int textured, sizex, sizey, stride, sizes, pf, palette, mode, mipmapped, blend_mode, filter_mode, flip_u, flip_v, clamp_u, clamp_v;
	/* base color of the first vertex, modulating the texture when it is the same on all the vertices */
	int color_uniform, offset_used, flat, shading, modulate, shade;
	int cull; /* 2 to cull the negative triangles, 3 the positive ones, 0 for none */
	UINT32 color;
	UINT16 mod[8]; /* b, g, r, a factors of two pixels, 256 is one */
	int min_x, max_x; /* columns allowed by the user tile clip */

	int depth_alpha; /* minimum alpha of the pixels that write the depth, 0 for all, PVR_DEPTH_NEVER for none */
	int cd;

	/* used only by the OpenGL renderer */
	int blend_enabled; /* 0 to replace the pixels, ignoring blend_mode */
	int ignore_alpha; /* the alpha of the texture is one */
	int list; /* list type, 0 opaque, 2 translucent, 4 punch through */
	int palette_format; /* as PAL_RAM_CTRL */
	int palette_base; /* first color */

	/* set from the other fields, that must come before, as the save states store only them */
	UINT32 (*r)(struct texinfo* t, float x, float y);
	UINT32 (*blend)(UINT32 s, UINT32 d);
	const UINT32* palette_colors;
	const UINT32* vq_colors;
} texinfo;

/* size of the fields before the pointers, the same on all the hosts */
#define PVR_TEXINFO_PLAIN_SIZE (offsetof(texinfo, palette_base) + sizeof(int))

typedef struct {
	float x, y, w, u, v;
	UINT32 base, offset; /* ARGB base color and RGB offset color */
} vert;

typedef struct strip {
	int svert, evert;
	texinfo ti;
	int clip_mode;
	rectangle clip; /* user tile clip in pixels, with exclusive maximums */
} strip;

/* limits of a scene, a NAOMI 2 one can be larger than what the tile accelerator receives in a NAOMI */
#define PVR_VERTEX_MAX 0x40000
#define PVR_STRIP_MAX 0x20000

typedef struct receiveddata {
	vert verts[PVR_VERTEX_MAX];
	strip strips[PVR_STRIP_MAX];

	int verts_size, strips_size;
	UINT32 ispbase;
	UINT32 fbwsof1;
	UINT32 fbwsof2;
	int busy; /* with OpenGL, number of queued renders */
	int valid;
} receiveddata;

/*
 * Parameters written by the ELAN of the NAOMI 2. The strips are added with
 * their vertices, using the last global parameter written.
 */
int pvr_ta_list(void); /* list being received, negative if none */
unsigned pvr_ta_parameter_words(UINT32 pcw, unsigned* vertex_words); /* words of the parameter */
void pvr_ta_parameter(const UINT32* data); /* write a block of 8 words */
vert* pvr_strip_begin(int count); /* vertices to fill, 0 if there is no room */
void pvr_strip_end(int count);

/* parameters of a render */
struct pvr_gl_target {
	UINT32 base; /* address of the first pixel */
	UINT32 pitch; /* bytes of a line */
	int texture; /* render to the texture RAM, otherwise to the framebuffer RAM */
	int left, top, right, bottom; /* tiles to render in pixels, with exclusive maximums */
	UINT32 background;
	int alpha_ref; /* minimum alpha of the punch through list */
};

/* area of the framebuffer RAM to display */
struct pvr_gl_view {
	UINT32 base;
	UINT32 pitch;
	int bytes_per_pixel;
	int x, y; /* position in the bitmap */
	int width, height; /* displayed size, pixels and lines can be doubled */
	int columns, lines; /* pixels and lines of the framebuffer */
	UINT32 border;
};

/* pages of the texture RAM written after the last render */
extern UINT8 pvr_gl_dirty[PVR_TEXTURE_PAGES];

/* twiddled offsets of the rows and of the columns, for each size of the square part */
extern UINT32 dilated0[15][1024];
extern UINT32 dilated1[15][1024];

/*
 * Functions of the emulation thread. They never wait for the graphic thread,
 * except pvr_gl_flush().
 */
void pvr_gl_start(const UINT8* texture_ram, UINT32 mask, const UINT32* palette_ram);
void pvr_gl_stop(void);

/* wait the graphic thread, and forget all the renders and images, reloading everything */
void pvr_gl_reset(void);

/* release the geometry already drawn, decrementing the busy counters */
void pvr_gl_reclaim(void);

/* release all the geometry, waiting the graphic thread and dropping the renders not displayed yet */
void pvr_gl_flush(void);

void pvr_gl_palette_write(void);
void pvr_gl_render(receiveddata* data, const struct pvr_gl_target* target);
void pvr_gl_framebuffer_write(UINT32 address, unsigned bytes);

/* check if the screen rendered at the address is the one to display */
int pvr_gl_screen_valid(UINT32 base);

/* display an area, returns 0 if it was not rendered, and it must be read from the framebuffer RAM */
int pvr_gl_display(const struct pvr_gl_view* view);

#endif

