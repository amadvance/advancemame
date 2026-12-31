// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 graphics synthesizer, definitions shared by the registers and by the
 * renderers.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator.
 */

#ifndef _PS2GS_H
#define _PS2GS_H

#include "ps2.h"

#define GS_MEMORY_SIZE 0x400000
#define GS_PAGE_COUNT (GS_MEMORY_SIZE / 0x2000)

/*
 * Formats of the pixels.
 */

enum {
	PSMCT32 = 0x00,
	PSMCT24 = 0x01,
	PSMCT16 = 0x02,
	PSMCT16S = 0x0a,
	PSMT8 = 0x13,
	PSMT4 = 0x14,
	PSMT8H = 0x1b,
	PSMT4HL = 0x24,
	PSMT4HH = 0x2c,
	PSMZ32 = 0x30,
	PSMZ24 = 0x31,
	PSMZ16 = 0x32,
	PSMZ16S = 0x3a
};

/**
 * Position of the pixels in the memory. The offsets are in units of the size of the
 * pixels, that are nibbles for the smallest one.
 */
struct gs_layout {
	UINT32 x[2048]; /* also with the offset of the page */
	UINT32 y[128]; /* inside the page */
	UINT8 page_width; /* in bits */
	UINT8 page_height;
	UINT8 page_size; /* bits of the offset */
	UINT8 unit; /* size of the units in a block, in bits */
};

/**
 * Buffer in the local memory.
 */
struct gs_surface {
	const struct gs_layout* layout;
	UINT32 psm;
	UINT32 base; /* in units */
	UINT32 width; /* in units of 64 pixels */
	UINT32 mask; /* size of the memory in units, minus 1 */
};

/**
 * Start of the page of a line.
 */
static inline UINT32 surface_line(const struct gs_surface* s, UINT32 y)
{
	const struct gs_layout* l = s->layout;
	UINT32 page = ((y >> l->page_height) * s->width) >> (l->page_width - 6);

	return s->base + (page << l->page_size);
}

static inline UINT32 surface_y(const struct gs_surface* s, UINT32 y)
{
	return s->layout->y[y & ((1 << s->layout->page_height) - 1)];
}

static inline UINT32 surface_offset(const struct gs_surface* s, UINT32 x, UINT32 y)
{
	return (surface_line(s, y) + (s->layout->x[x & 2047] ^ surface_y(s, y))) & s->mask;
}

/*
 * In the interlaced modes the games draw only half of the lines of the screen, moving the
 * image of half a line in one of the two fields. The software renderer ignores this
 * movement, and it always draws the full image, with two rows for each line of the
 * buffers. The formats of the memory don't allow longer buffers, and the additional rows
 * are at the same addresses, but in a second bank. Everything not drawn is the same
 * in the two banks.
 */
extern UINT32* gs_memory;
extern int gs_double; /* the second bank is in use */

/**
 * Value of TEX0 of the last palette loaded, or 0 if the memory was changed after it.
 */
extern UINT64 gs_clut_tex0;

#define GS_BANK(bank) (gs_memory + (bank) * (GS_MEMORY_SIZE / 4))

#define MEM32(memory) (memory)
#define MEM16(memory) ((UINT16*)(memory))
#define MEM8(memory) ((UINT8*)(memory))

/**
 * Set of pages of the local memory.
 */
struct gs_pages {
	UINT64 bit[GS_PAGE_COUNT / 64];
};

static inline int pages_overlap(const struct gs_pages* a, const struct gs_pages* b)
{
	UINT64 any = 0;
	int i;

	for (i = 0; i < GS_PAGE_COUNT / 64; ++i)
		any |= a->bit[i] & b->bit[i];

	return any != 0;
}

static inline void pages_merge(struct gs_pages* a, const struct gs_pages* b)
{
	int i;

	for (i = 0; i < GS_PAGE_COUNT / 64; ++i)
		a->bit[i] |= b->bit[i];
}

/**
 * Add the pages of a rectangle. The limits are included.
 */
void gs_pages_add(struct gs_pages* pages, const struct gs_surface* s, UINT32 x0, UINT32 y0, UINT32 x1, UINT32 y1);

/*
 * Drawing state.
 */

struct gs_vertex {
	INT32 x; /* 12.4 */
	INT32 y;
	UINT32 z;
	UINT32 color;
	UINT32 s; /* float */
	UINT32 t;
	UINT32 q;
	UINT32 uv;
	UINT32 fog;
};

enum {
	TEX_NONE,
	TEX_UV,
	TEX_ST
};

#define MIP_MAX 7

/**
 * Limit of the texture coordinates, in texels. The one of the hardware is not known, and
 * it's higher than the values used by the games to really repeat a texture.
 */
#define GS_TEXEL_MAX 32768

/**
 * Wrapping of a texture coordinate. It's limited to the range, and then masked.
 */
struct gs_wrap {
	INT32 low;
	INT32 high;
	INT32 and_mask;
	INT32 or_mask;
};

struct gs_texture {
	struct gs_surface level[MIP_MAX];
	struct gs_wrap wrap_u[MIP_MAX];
	struct gs_wrap wrap_v[MIP_MAX];
	UINT32 width_log;
	UINT32 height_log;
	UINT32 wrap_s;
	UINT32 wrap_t;
	UINT32 function;
	UINT32 alpha; /* TCC */
	UINT32 ta0;
	UINT32 ta1;
	UINT32 aem;
	UINT32 mag_linear;
	UINT32 min_linear; /* filter in a level */
	UINT32 mip; /* if the levels are used */
	UINT32 mip_linear; /* filter between the levels */
	UINT32 lod_used; /* if the level of detail has to be computed */
	UINT32 lod_fixed;
	UINT32 lod_l;
	INT32 lod_k; /* 4 bits of fraction */
	UINT32 level_max;
	const UINT32* clut;
};

/**
 * Drawing state, computed when the registers change.
 */
struct gs_state {
	struct gs_surface frame;
	struct gs_surface depth;
	UINT32 frame_bits; /* 32, 24 or 16 */
	UINT32 depth_bits;
	UINT32 frame_mask; /* bits to write */
	UINT32 depth_test;
	UINT32 depth_write;
	UINT32 depth_max;
	UINT32 alpha_test;
	UINT32 alpha_ref;
	UINT32 alpha_fail;
	UINT32 date;
	UINT32 datm;
	UINT32 blend;
	UINT32 blend_a;
	UINT32 blend_b;
	UINT32 blend_c;
	UINT32 blend_d;
	UINT32 blend_fix;
	UINT32 pabe;
	UINT32 clamp;
	UINT32 fba;
	UINT32 dither;
	INT8 dither_matrix[4][4];
	INT32 scissor_x0;
	INT32 scissor_x1; /* not included */
	INT32 scissor_y0;
	INT32 scissor_y1;
	INT32 offset_x;
	INT32 offset_y;
	UINT32 gouraud;
	UINT32 fog;
	UINT32 fog_color;
	UINT32 texture_mode;
	struct gs_texture texture;

	/* used by the software renderer */
	UINT32 used; /* if some primitives need it */
	UINT32 batch; /* the next fields are valid only for this batch */
	UINT32 target;
	UINT32 texture_added;
	INT32 cover_x0; /* pages where the primitives write */
	INT32 cover_y0;
	INT32 cover_x1;
	INT32 cover_y1;
	struct gs_pages texture_pages;
};

/*
 * Software renderer.
 *
 * The primitives are collected in a batch, and they are drawn only when their result
 * is needed.
 */

void gs_sw_init(void);

/**
 * Get a new state to be filled. The previous one isn't used by the next primitives.
 */
struct gs_state* gs_sw_state(void);

/**
 * Get a new palette to be filled.
 */
UINT32* gs_sw_clut(void);

/**
 * Add a primitive of the type of the PRIM register. The coordinates are relative to the
 * offset of the state.
 */
void gs_sw_draw(struct gs_state* d, UINT32 type, const struct gs_vertex* vertex);

/**
 * Complete the drawing.
 */
void gs_sw_flush(void);

/**
 * Forget the primitives not yet drawn.
 */
void gs_sw_discard(void);

/**
 * Complete the drawing if it uses these pages. The pages read and written can be 0.
 */
void gs_sw_access(const struct gs_pages* read, const struct gs_pages* written);

/**
 * Register a change of the memory not done by a primitive. With a source, the content
 * is a copy of it.
 */
void gs_sw_write(const struct gs_pages* pages, UINT32 psm, const struct gs_pages* source);

/**
 * Enable the drawing of all the lines of the interlaced images. The drawing must be
 * complete.
 */
void gs_sw_double(int enable);
void gs_sw_presave(void);
void gs_sw_register_state(void);

/*
 * Display.
 */

/**
 * One of the two circuits reading the frame buffer.
 */
struct gs_circuit {
	struct gs_surface surface;
	INT32 left; /* position on the screen, in the units of the display registers */
	INT32 top;
	INT32 right;
	INT32 bottom;
	UINT32 zoom_x;
	UINT32 zoom_y;
	UINT32 x; /* first pixel in the buffer */
	UINT32 y;
};

/**
 * Image to show.
 */
struct gs_screen {
	UINT32 enable; /* circuits enabled */
	int frame_mode; /* each field has all the lines of the buffer */
	struct gs_circuit circuit[2];
	INT32 left; /* area covered by the circuits */
	INT32 right;
	INT32 top;
	INT32 bottom;
	UINT32 background; /* color under the circuits */
	int hide; /* the second circuit is replaced by the background */
	int fixed; /* the first circuit uses the fixed alpha */
	UINT32 fixed_alpha;
};

/*
 * OpenGL renderer.
 *
 * It has the same interface of the software one, but the drawing is completed by the
 * graphic thread. The memory has only what is written by the CPU.
 */

extern int gs_gl_active;

void gs_gl_start(void);
void gs_gl_stop(void);
struct gs_state* gs_gl_state(void);
UINT32* gs_gl_clut(void);
void gs_gl_draw(struct gs_state* d, UINT32 type, const struct gs_vertex* vertex);

/**
 * Register a change of the memory, before any other primitive.
 */
void gs_gl_write(const struct gs_pages* pages, UINT32 psm);

/**
 * Copy a rectangle of the memory. Return 0 if it isn't in the GPU, and the change of the
 * memory has to be registered.
 */
int gs_gl_copy(const struct gs_surface* source, const struct gs_pages* read, const struct gs_surface* target, const struct gs_pages* written, int sx, int sy, int dx, int dy, int width, int height, int direction);

/**
 * Update the memory with what was drawn in some pages. It's called by the emulation, when
 * the asynchronous thread has nothing to do.
 */
void gs_gl_read(const struct gs_pages* pages);

/**
 * All the memory is changed.
 */
void gs_gl_reset(void);

/**
 * Show an image. It must be called at every vertical blank, also if the image is not
 * displayed. The graphic thread must be idle.
 */
void gs_gl_display(const struct gs_screen* screen);

/**
 * Replace ps2_gs_update() when the image is not displayed.
 */
void gs_display_skip(void);

#endif /* _PS2GS_H */

