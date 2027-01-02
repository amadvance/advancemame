// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 graphics synthesizer.
 *
 * The local memory is kept in the native layout, with the pixels swizzled, because
 * the games use the same memory with different formats. In all the formats the address
 * of a pixel in a page is the exclusive or of a function of the horizontal coordinate
 * and of one of the vertical coordinate, and then the access is as fast as in a linear
 * memory. The textures are read directly from there, without any cache.
 *
 * The registers used for the drawing, and the data of the transfers, are only queued by the
 * emulation. They are executed by the asynchronous thread, while the emulation continues.
 * The emulation has to wait only to read the local memory, that happens rarely.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator.
 */

#include "driver.h"
#include "osdepend.h"
#include "osdgl.h"
#include "ps2gs.h"

#include <math.h>

enum {
	GS_PMODE = 0x00,
	GS_SMODE1 = 0x01,
	GS_SMODE2 = 0x02,
	GS_DISPFB1 = 0x07,
	GS_DISPLAY1 = 0x08,
	GS_DISPFB2 = 0x09,
	GS_DISPLAY2 = 0x0a,
	GS_BGCOLOR = 0x0e,
	GS_CSR = 0x10,
	GS_IMR = 0x11,
	GS_BUSDIR = 0x14,
	GS_SIGLBLID = 0x18
};

#define CSR_SIGNAL 0x0001
#define CSR_FINISH 0x0002
#define CSR_HSINT 0x0004
#define CSR_VSINT 0x0008
#define CSR_STATE 0x001f /* events, cleared writing 1 */
#define CSR_RESET 0x0200
#define CSR_FIELD 0x2000
#define CSR_FIXED 0x551b4000 /* identification, and empty FIFO */

/* modes of SetGsCrt, the others are progressive */
#define GS_MODE_NTSC 0x02
#define GS_MODE_PAL 0x03

#define SMODE1_CMOD 0x6000 /* color system, 0 in the progressive modes */
#define SMODE1_CMOD_NTSC 0x4000
#define SMODE1_CMOD_PAL 0x6000
#define SMODE1_PROGRESSIVE 0x0504 /* divider of the clock, as programmed by the games */

#define FINISH_TIME 20 /* in us */

#define IMR_RESET 0x7f00

enum {
	LAYOUT_CT32,
	LAYOUT_Z32,
	LAYOUT_CT16,
	LAYOUT_CT16S,
	LAYOUT_Z16,
	LAYOUT_Z16S,
	LAYOUT_T8,
	LAYOUT_T4,
	LAYOUT_MAX
};

static struct gs_layout gs_layout[LAYOUT_MAX];

/* order of the blocks in the page */
static const UINT8 block_table_32[4][8] = {
	{ 0, 1, 4, 5, 16, 17, 20, 21 },
	{ 2, 3, 6, 7, 18, 19, 22, 23 },
	{ 8, 9, 12, 13, 24, 25, 28, 29 },
	{ 10, 11, 14, 15, 26, 27, 30, 31 }
};

static const UINT8 block_table_16[8][4] = {
	{ 0, 2, 8, 10 },
	{ 1, 3, 9, 11 },
	{ 4, 6, 12, 14 },
	{ 5, 7, 13, 15 },
	{ 16, 18, 24, 26 },
	{ 17, 19, 25, 27 },
	{ 20, 22, 28, 30 },
	{ 21, 23, 29, 31 }
};

static const UINT8 block_table_16s[8][4] = {
	{ 0, 2, 16, 18 },
	{ 1, 3, 17, 19 },
	{ 8, 10, 24, 26 },
	{ 9, 11, 25, 27 },
	{ 4, 6, 20, 22 },
	{ 5, 7, 21, 23 },
	{ 12, 14, 28, 30 },
	{ 13, 15, 29, 31 }
};

/* order of the pixels in the first column of the block */
static const UINT8 column_table_32[8] = { 0, 1, 4, 5, 8, 9, 12, 13 };
static const UINT8 column_table_16[16] = { 0, 2, 8, 10, 16, 18, 24, 26, 1, 3, 9, 11, 17, 19, 25, 27 };
static const UINT8 column_table_8[16] = { 0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54 };
static const UINT8 column_table_4[32] = {
	0, 8, 32, 40, 64, 72, 96, 104, 2, 10, 34, 42, 66, 74, 98, 106,
	4, 12, 36, 44, 68, 76, 100, 108, 6, 14, 38, 46, 70, 78, 102, 110
};

static void layout_init(void)
{
	int i, x, y;

	for (i = 0; i < LAYOUT_MAX; ++i) {
		struct gs_layout* l = &gs_layout[i];
		UINT32 invert = 0;

		l->page_width = i >= LAYOUT_T8 ? 7 : 6;
		l->page_height = i <= LAYOUT_Z32 ? 5 : i == LAYOUT_T4 ? 7 : 6;
		l->page_size = l->page_width + l->page_height;
		l->unit = l->page_size - 5;

		/* the blocks of the depth buffers are in the opposite order */
		if (i == LAYOUT_Z32 || i == LAYOUT_Z16 || i == LAYOUT_Z16S)
			invert = 24;

		for (x = 0; x < 2048; ++x) {
			UINT32 page = x >> l->page_width;
			UINT32 local = x & ((1 << l->page_width) - 1);
			UINT32 offset;

			switch (i) {
			case LAYOUT_CT32 :
			case LAYOUT_Z32 :
				offset = (block_table_32[0][local / 8] << 6) | column_table_32[local % 8];
				break;
			case LAYOUT_T8 :
				offset = (block_table_32[0][local / 16] << 8) | column_table_8[local % 16];
				break;
			case LAYOUT_T4 :
				offset = (block_table_16[0][local / 32] << 9) | column_table_4[local % 32];
				break;
			case LAYOUT_CT16S :
			case LAYOUT_Z16S :
				offset = (block_table_16s[0][local / 16] << 7) | column_table_16[local % 16];
				break;
			default :
				offset = (block_table_16[0][local / 16] << 7) | column_table_16[local % 16];
				break;
			}
			l->x[x] = (offset ^ (invert << l->unit)) | (page << l->page_size);
		}

		for (y = 0; y < (1 << l->page_height); ++y) {
			UINT32 offset;

			switch (i) {
			case LAYOUT_CT32 :
			case LAYOUT_Z32 :
				offset = (block_table_32[y / 8][0] << 6) | ((y % 8 / 2) << 4) | ((y % 2) << 1);
				break;
			case LAYOUT_T8 :
				/* in the indexed formats the columns alternate the order of the words */
				offset = (block_table_32[y / 16][0] << 8) | ((y % 16 / 4) << 6) | ((y % 2) << 3)
					| (((y >> 1) ^ (y >> 2)) & 1 ? 0x20 : 0) | ((y >> 1) & 1);
				break;
			case LAYOUT_T4 :
				offset = (block_table_16[y / 16][0] << 9) | ((y % 16 / 4) << 7) | ((y % 2) << 4)
					| (((y >> 1) ^ (y >> 2)) & 1 ? 0x40 : 0) | ((y >> 1) & 1);
				break;
			case LAYOUT_CT16S :
			case LAYOUT_Z16S :
				offset = (block_table_16s[y / 8][0] << 7) | ((y % 8 / 2) << 5) | ((y % 2) << 2);
				break;
			default :
				offset = (block_table_16[y / 8][0] << 7) | ((y % 8 / 2) << 5) | ((y % 2) << 2);
				break;
			}
			l->y[y] = offset;
		}
	}
}

static UINT64 gs_priv[0x20];
static mame_timer* gs_finish_timer;

static UINT64* gs_register(UINT32 address)
{
	return &gs_priv[((address >> 4) & 0xf) | ((address >> 8) & 0x10)];
}

static void gs_event(UINT32 event)
{
	gs_priv[GS_CSR] |= event;
	if (event & ~(gs_priv[GS_IMR] >> 8))
		ps2_intc_assert(PS2_INTC_GS);
}

static void event_callback(int event)
{
	gs_event(event);
}

void ps2_gs_vblank_start(void)
{
	gs_priv[GS_CSR] ^= CSR_FIELD;
	gs_event(CSR_VSINT);
}

UINT32 ps2_gs_read(UINT32 address)
{
	UINT64 data = *gs_register(address);

	/* the horizontal blank is so frequent that it's always reported */
	if (gs_register(address) == &gs_priv[GS_CSR])
		data |= CSR_FIXED | CSR_HSINT;

	return data >> ((address & 4) * 8);
}

void ps2_gs_write(UINT32 address, UINT32 data)
{
	UINT64* r = gs_register(address);
	int shift = (address & 4) * 8;

	if (r == &gs_priv[GS_CSR]) {
		if (!shift)
			ps2_gs_write64(address, data);
		return;
	}

	ps2_gs_write64(address & ~7, (*r & ~(0xffffffffULL << shift)) | ((UINT64)data << shift));
}

void ps2_gs_write64(UINT32 address, UINT64 data)
{
	UINT64* r = gs_register(address);

	if (r == &gs_priv[GS_CSR]) {
		int signal = data & *r & CSR_SIGNAL;

		*r &= ~(data & CSR_STATE);
		if (data & CSR_RESET) {
			*r &= ~CSR_STATE;
			gs_priv[GS_IMR] = IMR_RESET;
		}
		/* a second signal stops the transfers */
		if (signal)
			ps2_gif_signal();
		return;
	}

	if (r == &gs_priv[GS_IMR]) {
		/* the events already present interrupt when enabled */
		UINT32 enabled = (*r & ~data) >> 8;
		*r = data;
		if (enabled & gs_priv[GS_CSR] & CSR_STATE)
			ps2_intc_assert(PS2_INTC_GS);
		return;
	}

	*r = data;
}

void ps2_gs_set_crt(int interlace, int mode, int frame)
{
	/* some games overwrite the registers with the same configuration */
	if (mode == GS_MODE_NTSC)
		gs_priv[GS_SMODE1] = SMODE1_CMOD_NTSC;
	else if (mode == GS_MODE_PAL)
		gs_priv[GS_SMODE1] = SMODE1_CMOD_PAL;
	else
		gs_priv[GS_SMODE1] = SMODE1_PROGRESSIVE;
	gs_priv[GS_SMODE2] = (interlace & 1) | ((frame & 1) << 1);

	logerror("gs: SetCrt interlace %d mode %02x frame %d\n", interlace, mode, frame);
}

/**
 * Horizontal frequency of the video mode. The games in progressive mode count the
 * lines to wait for the end of the frame, and with the frequency of the interlaced
 * mode they wait two frames.
 */
UINT32 ps2_gs_line_rate(void)
{
	UINT32 smode1 = gs_priv[GS_SMODE1];

	/* it's 0 before the configuration */
	return smode1 && !(smode1 & SMODE1_CMOD) ? 31469 : 15734;
}

static inline const struct gs_layout* psm_layout(UINT32 psm)
{
	switch (psm) {
	case PSMCT16 : return &gs_layout[LAYOUT_CT16];
	case PSMCT16S : return &gs_layout[LAYOUT_CT16S];
	case PSMT8 : return &gs_layout[LAYOUT_T8];
	case PSMT4 : return &gs_layout[LAYOUT_T4];
	case PSMZ32 :
	case PSMZ24 : return &gs_layout[LAYOUT_Z32];
	case PSMZ16 : return &gs_layout[LAYOUT_Z16];
	case PSMZ16S : return &gs_layout[LAYOUT_Z16S];
	default : return &gs_layout[LAYOUT_CT32];
	}
}

static inline int psm_indexed(UINT32 psm)
{
	return psm == PSMT8 || psm == PSMT4 || psm == PSMT8H || psm == PSMT4HL || psm == PSMT4HH;
}

static void surface_set(struct gs_surface* s, UINT32 psm, UINT32 block, UINT32 width)
{
	s->layout = psm_layout(psm);
	s->psm = psm;
	s->base = block << s->layout->unit;
	s->width = width;
	s->mask = (512 << s->layout->page_size) - 1;
}

void gs_pages_add(struct gs_pages* pages, const struct gs_surface* s, UINT32 x0, UINT32 y0, UINT32 x1, UINT32 y1)
{
	const struct gs_layout* l = s->layout;
	UINT32 start = s->base & ((1 << l->page_size) - 1);
	/* a buffer not aligned uses also a part of the next page */
	int extra = start != 0;
	UINT32 row;

	/*
	 * A small rectangle, like a palette, often doesn't reach the next page. Adding it anyway
	 * isn't only slower, as the one after the last page is the first one, usually in the
	 * frame buffer, and writing it would lose what the GPU has drawn there.
	 */
	if (extra && x0 >> l->page_width == x1 >> l->page_width && y0 >> l->page_height == y1 >> l->page_height) {
		UINT32 page_mask = (1 << l->page_size) - 1;
		UINT32 last = 0;
		UINT32 x, y;

		/* the blocks are at least of 8x8 pixels */
		for (y = y0 & ~7; y <= y1; y += 8)
			for (x = x0 & ~7; x <= x1; x += 8)
				last = MAX(last, ((l->x[x & 2047] ^ surface_y(s, y)) & page_mask) >> l->unit);
		extra = (start >> l->unit) + last >= 32;
	}

	for (row = y0 >> l->page_height; row <= y1 >> l->page_height; ++row) {
		UINT32 page = surface_line(s, row << l->page_height) >> l->page_size;
		UINT32 i;

		for (i = x0 >> l->page_width; i <= (x1 >> l->page_width) + extra; ++i) {
			UINT32 n = (page + i) % GS_PAGE_COUNT;
			pages->bit[n / 64] |= 1ULL << (n % 64);
		}
	}
}

/*
 * State of the renderer, used only by the asynchronous thread.
 */

UINT32* gs_memory;

static UINT64 gs_reg[0x80];

static struct {
	UINT32 w[512 / 2]; /* 512 entries of 16 bits */
	UINT32 cbp[2];
} gs_clut;

#define CLUT16 ((UINT16*)gs_clut.w)

UINT64 gs_clut_tex0;

static struct {
	struct gs_vertex v[3];
	UINT32 count;
} gs_queue;

static struct {
	UINT32 direction;
	UINT32 x; /* pixels already transferred in the line */
	UINT32 y;
	UINT32 carry; /* incomplete pixel */
	UINT32 carry_bits;
} gs_transfer;

int ps2_gs_field_align;

static int gs_dirty; /* the drawing state has to be rebuilt */
static int gs_accurate; /* rendering mode of the state */
static int gs_interlaced; /* the buffers have half of the lines of the screen */

static struct gs_state* gs_current;

/**
 * Palette of the current state, and what it was generated from.
 */
static struct {
	const UINT32* color; /* 0 if it has to be generated */
	UINT64 tex0;
	UINT64 texa;
} gs_palette;

/**
 * Pages of the current transfer.
 */
static struct gs_pages gs_transfer_pages;

/* field of a register */
#define BITS(value, shift, size) ((UINT32)((value) >> (shift)) & ((1U << (size)) - 1))

static inline UINT32 expand16(UINT32 c)
{
	return ((c & 0x1f) << 3) | ((c & 0x3e0) << 6) | ((c & 0x7c00) << 9) | ((c & 0x8000) << 16);
}

static inline UINT32 texel16(const struct gs_texture* t, UINT32 c)
{
	UINT32 rgb = expand16(c) & 0xffffff;

	if (c & 0x8000)
		return rgb | (t->ta1 << 24);
	if (t->aem && !rgb)
		return 0;
	return rgb | (t->ta0 << 24);
}

static inline UINT32 texel24(const struct gs_texture* t, UINT32 c)
{
	c &= 0xffffff;
	if (t->aem && !c)
		return 0;
	return c | (t->ta0 << 24);
}

/**
 * Generate the palette of the texture, if it changed.
 */
static void state_clut(struct gs_texture* t, UINT64 tex0, UINT64 texa)
{
	UINT32 psm = BITS(tex0, 20, 6);
	UINT32 cpsm = BITS(tex0, 51, 4);
	UINT32 csa = BITS(tex0, 56, 5) * 16;
	int count = psm == PSMT8 || psm == PSMT8H ? 256 : 16;
	UINT32* clut;
	int i;

	/* only the fields used here */
	tex0 &= 0x1f78000003f00000ULL;
	if (!gs_palette.color || gs_palette.tex0 != tex0 || gs_palette.texa != texa) {
		clut = gs_gl_active ? gs_gl_clut() : gs_sw_clut();
		if (cpsm == PSMCT32 || cpsm == PSMCT24) {
			for (i = 0; i < count; ++i) {
				UINT32 n = (csa + i) & 0xff;
				UINT32 color = CLUT16[n] | (CLUT16[n + 0x100] << 16);
				clut[i] = cpsm == PSMCT32 ? color : texel24(t, color);
			}
		} else {
			for (i = 0; i < count; ++i)
				clut[i] = texel16(t, CLUT16[(csa + i) & 0x1ff]);
		}
		gs_palette.color = clut;
		gs_palette.tex0 = tex0;
		gs_palette.texa = texa;
	}
	t->clut = gs_palette.color;
}

/**
 * Set the wrapping of a coordinate for all the levels.
 */
static void state_wrap(struct gs_wrap* w, UINT32 mode, UINT32 size_log, INT32 min, INT32 max, int levels)
{
	int i;

	for (i = 0; i < levels; ++i) {
		INT32 size = MAX((1 << size_log) >> i, 1);

		/*
		 * The coordinates have a limited range also when the texture is repeated. Ridge
		 * Racer V needs it to get the border of the reflections with huge coordinates.
		 */
		w[i].low = -GS_TEXEL_MAX;
		w[i].high = GS_TEXEL_MAX - 1;
		w[i].and_mask = ~0;
		w[i].or_mask = 0;
		switch (mode) {
		case 0 :
			w[i].and_mask = size - 1;
			break;
		case 1 :
			w[i].low = 0;
			w[i].high = size - 1;
			break;
		case 2 :
			w[i].low = min >> i;
			w[i].high = max >> i;
			break;
		default :
			w[i].and_mask = min >> i;
			w[i].or_mask = max >> i;
			break;
		}
	}
}

/**
 * Range of the texels that can be read.
 */
static void wrap_range(const struct gs_wrap* w, INT32* min, INT32* max)
{
	*min = w->low < 0 ? w->or_mask : w->low;
	*max = w->low < 0 ? w->and_mask | w->or_mask : w->high;
}

static void state_texture(struct gs_state* d, int context)
{
	struct gs_texture* t = &d->texture;
	UINT64 tex0 = gs_reg[GS_REG_TEX0_1 + context];
	UINT64 tex1 = gs_reg[GS_REG_TEX1_1 + context];
	UINT64 clamp = gs_reg[GS_REG_CLAMP_1 + context];
	UINT64 texa = gs_reg[GS_REG_TEXA];
	UINT64 mip1 = gs_reg[GS_REG_MIPTBP1_1 + context];
	UINT64 mip2 = gs_reg[GS_REG_MIPTBP2_1 + context];
	UINT32 psm = BITS(tex0, 20, 6);
	UINT32 filter;
	int levels;
	int i;

	surface_set(&t->level[0], psm, BITS(tex0, 0, 14), BITS(tex0, 14, 6));
	t->width_log = MIN(BITS(tex0, 26, 4), 10);
	t->height_log = MIN(BITS(tex0, 30, 4), 10);
	t->alpha = BITS(tex0, 34, 1);
	t->function = BITS(tex0, 35, 2);

	t->lod_fixed = BITS(tex1, 0, 1) || d->texture_mode == TEX_UV;
	t->level_max = MIN(BITS(tex1, 2, 3), 6);
	filter = BITS(tex1, 6, 3);
	t->mip = filter >= 2 && t->level_max;
	/* 0 and 1 without mipmaps, 2 and 3 with the nearest texel, 4 and 5 linear */
	t->mag_linear = gs_accurate && BITS(tex1, 5, 1);
	t->min_linear = gs_accurate && (filter == 1 || filter >= 4);
	t->mip_linear = gs_accurate && (filter & 1);
	t->lod_used = t->mip || t->mag_linear != t->min_linear;
	t->lod_l = BITS(tex1, 19, 2);
	t->lod_k = (INT32)(BITS(tex1, 32, 12) << 20) >> 20;

	levels = t->mip ? t->level_max + 1 : 1;
	if (t->mip) {
		UINT32 block = BITS(tex0, 0, 14);
		UINT32 width = BITS(tex0, 14, 6);

		for (i = 1; i < levels; ++i) {
			UINT64 mip = i <= 3 ? mip1 : mip2;
			int shift = (i - 1) % 3 * 20;

			if (BITS(tex1, 9, 1) && i <= 3) {
				/* the levels are contiguous */
				static const UINT8 size[LAYOUT_MAX] = { 2, 2, 1, 1, 1, 1, 0, 0 };
				UINT32 texels = (1 << t->width_log >> (i - 1)) * (1 << t->height_log >> (i - 1));
				UINT32 bytes = texels << size[t->level[0].layout - gs_layout];
				if (psm == PSMT4)
					bytes /= 2;
				block += bytes / 256;
				width = MAX(width >> 1, 1);
			} else {
				block = BITS(mip, shift, 14);
				width = BITS(mip, shift + 14, 6);
			}
			surface_set(&t->level[i], psm, block & 0x3fff, width);
		}
	}

	t->wrap_s = BITS(clamp, 0, 2);
	t->wrap_t = BITS(clamp, 2, 2);
	state_wrap(t->wrap_u, t->wrap_s, t->width_log, BITS(clamp, 4, 10), BITS(clamp, 14, 10), levels);
	state_wrap(t->wrap_v, t->wrap_t, t->height_log, BITS(clamp, 24, 10), BITS(clamp, 34, 10), levels);

	t->ta0 = BITS(texa, 0, 8);
	t->aem = BITS(texa, 15, 1);
	t->ta1 = BITS(texa, 32, 8);

	if (psm_indexed(psm))
		state_clut(t, tex0, texa);

	memset(&d->texture_pages, 0, sizeof(d->texture_pages));
	for (i = 0; i < levels; ++i) {
		INT32 min_x, max_x, min_y, max_y;
		wrap_range(&t->wrap_u[i], &min_x, &max_x);
		wrap_range(&t->wrap_v[i], &min_y, &max_y);
		gs_pages_add(&d->texture_pages, &t->level[i], min_x, min_y, max_x, max_y);
	}
}

/**
 * Compute the drawing state from the registers.
 */
static void state_update(void)
{
	struct gs_state* d = gs_gl_active ? gs_gl_state() : gs_sw_state();
	UINT64 prim = gs_reg[GS_REG_PRIM];
	UINT64 frame, zbuf, test, alpha, scissor, offset, dimx;
	int context;
	int x, y;

	if (!(gs_reg[GS_REG_PRMODECONT] & 1))
		prim = (prim & 7) | (gs_reg[GS_REG_PRMODE] & ~7);
	context = BITS(prim, 9, 1);

	frame = gs_reg[GS_REG_FRAME_1 + context];
	zbuf = gs_reg[GS_REG_ZBUF_1 + context];
	test = gs_reg[GS_REG_TEST_1 + context];
	alpha = gs_reg[GS_REG_ALPHA_1 + context];
	scissor = gs_reg[GS_REG_SCISSOR_1 + context];
	offset = gs_reg[GS_REG_XYOFFSET_1 + context];
	dimx = gs_reg[GS_REG_DIMX];

	surface_set(&d->frame, BITS(frame, 24, 6), BITS(frame, 0, 9) * 32, BITS(frame, 16, 6));
	d->frame_mask = ~(UINT32)(frame >> 32);
	switch (d->frame.psm) {
	case PSMCT16 :
	case PSMCT16S :
	case PSMZ16 :
	case PSMZ16S :
		d->frame_bits = 16;
		break;
	case PSMCT24 :
	case PSMZ24 :
		d->frame_bits = 24;
		d->frame_mask &= 0xffffff;
		break;
	default :
		d->frame_bits = 32;
		break;
	}

	surface_set(&d->depth, BITS(zbuf, 24, 4) | 0x30, BITS(zbuf, 0, 9) * 32, BITS(frame, 16, 6));
	switch (d->depth.psm) {
	case PSMZ16 :
	case PSMZ16S :
		d->depth_bits = 16;
		d->depth_max = 0xffff;
		break;
	case PSMZ24 :
		d->depth_bits = 24;
		d->depth_max = 0xffffff;
		break;
	default :
		d->depth_bits = 32;
		d->depth_max = 0xffffffff;
		break;
	}

	d->depth_test = BITS(test, 16, 1) ? BITS(test, 17, 2) : 1;
	/* without the test, the depth buffer is not updated */
	d->depth_write = !BITS(zbuf, 32, 1) && BITS(test, 16, 1);
	d->alpha_test = BITS(test, 0, 1) ? BITS(test, 1, 3) : 1;
	d->alpha_ref = BITS(test, 4, 8);
	d->alpha_fail = BITS(test, 12, 2);
	/*
	 * If all the pixels fail, the depth is written only if requested. Without this check
	 * a depth buffer never used would be moved from and to the GPU.
	 */
	if (d->alpha_test == 0 && d->alpha_fail != 2)
		d->depth_write = 0;
	d->date = BITS(test, 14, 1);
	d->datm = BITS(test, 15, 1);

	d->blend = BITS(prim, 6, 1);
	d->blend_a = BITS(alpha, 0, 2);
	d->blend_b = BITS(alpha, 2, 2);
	d->blend_c = BITS(alpha, 4, 2);
	d->blend_d = BITS(alpha, 6, 2);
	d->blend_fix = BITS(alpha, 32, 8);
	d->pabe = gs_reg[GS_REG_PABE] & 1;
	/* the clamping has no effect without operations */
	d->clamp = gs_reg[GS_REG_COLCLAMP] & 1;
	d->fba = (gs_reg[GS_REG_FBA_1 + context] & 1) << 7;

	d->dither = gs_accurate && (gs_reg[GS_REG_DTHE] & 1) && d->frame_bits == 16;
	for (y = 0; y < 4; ++y)
		for (x = 0; x < 4; ++x)
			d->dither_matrix[y][x] = (INT32)(BITS(dimx, y * 16 + x * 4, 3) << 29) >> 29;

	d->scissor_x0 = BITS(scissor, 0, 11);
	d->scissor_x1 = BITS(scissor, 16, 11) + 1;
	d->scissor_y0 = BITS(scissor, 32, 11);
	d->scissor_y1 = BITS(scissor, 48, 11) + 1;
	d->offset_x = BITS(offset, 0, 16);
	/*
	 * In the interlaced modes the games move the image of half a line in one of the two
	 * fields, and the screen shows that field between the lines of the other one. Here the
	 * fields are shown in the same place, and the image would go up and down at each frame.
	 */
	d->offset_y = BITS(offset, 32, 16) & ~15;

	d->gouraud = BITS(prim, 3, 1);
	d->fog = BITS(prim, 5, 1);
	d->fog_color = gs_reg[GS_REG_FOGCOL] & 0xffffff;

	d->texture_mode = !BITS(prim, 4, 1) ? TEX_NONE : BITS(prim, 8, 1) ? TEX_UV : TEX_ST;
	if (d->texture_mode != TEX_NONE)
		state_texture(d, context);

	gs_current = d;
	gs_dirty = 0;
}

union gs_float {
	UINT32 w;
	float f;
};

static inline float word_float(UINT32 w)
{
	union gs_float value;

	value.w = w;

	return value.f;
}

static inline UINT32 float_word(float f)
{
	union gs_float value;

	value.f = f;

	return value.w;
}

/**
 * Copy of a full image in the frame buffer.
 */
static struct {
	int valid;
	UINT32 frame;
	UINT32 texture;
	int odd; /* if it copies the odd lines */
} gs_copy;

/**
 * Some games draw the full image in another buffer, and in each field they copy in the
 * frame buffer only its even or odd lines. Here all the lines are always copied, and the
 * copy of the odd ones has to be moved of a line to have the same image of the other
 * field. The copy is often repeated to mix each line with the near ones, and then only the
 * first one tells which are the lines.
 */
static void field_align(const struct gs_state* d, struct gs_vertex* vertex, int count)
{
	struct gs_vertex v[3];
	const struct gs_vertex* top = v;
	const struct gs_vertex* bottom = v;
	double first, last, step, start;
	INT32 move, skip;
	int i;

	for (i = 0; i < count; ++i) {
		v[i] = vertex[i];
		/* a line over the screen, as the coordinates of the registers can't be negative */
		if (v[i].y >= 4095 * 16)
			v[i].y -= 4096 * 16;
	}
	for (i = 1; i < count; ++i) {
		if (v[i].y < top->y)
			top = &v[i];
		if (v[i].y > bottom->y)
			bottom = &v[i];
	}
	if (abs(top->y) > 16 || bottom->y < 200 * 16)
		return;

	/* lines of the texture */
	if (d->texture_mode == TEX_UV) {
		first = ((top->uv >> 16) & 0x3fff) / 16.0;
		last = ((bottom->uv >> 16) & 0x3fff) / 16.0;
	} else {
		float q = word_float(top->q);
		if (top->q != bottom->q || !(q > 0))
			return;
		first = word_float(top->t) / q * (1 << d->texture.height_log);
		last = word_float(bottom->t) / q * (1 << d->texture.height_log);
	}
	step = (last - first) * 16 / (bottom->y - top->y);

	/* here only for the games that need it, the other ones can use the same copy to filter the image */
	if (!gs_interlaced) {
		if (d->texture_mode == TEX_UV && !d->blend && top->y == 0 && bottom->y >= 400 * 16
			&& first >= 1 && first < 2 && step > 0.99 && step < 1.01) {
			for (i = 0; i < count; ++i)
				vertex[i].uv -= 16 << 16;
		}
		return;
	}

	if (!(step > 1.98 && step < 2.03))
		return;

	start = first - step * top->y / 16;
	if (!gs_copy.valid || gs_copy.frame != d->frame.base || gs_copy.texture != d->texture.level[0].base) {
		gs_copy.valid = 1;
		gs_copy.frame = d->frame.base;
		gs_copy.texture = d->texture.level[0].base;
		gs_copy.odd = start >= 1 && start < 2;
	}
	if (!gs_copy.odd)
		return;

	if (d->texture_mode != TEX_UV) {
		for (i = 0; i < count; ++i)
			vertex[i].t = float_word(word_float(v[i].t) - word_float(v[i].q) / (1 << d->texture.height_log));
		return;
	}

	/*
	 * The games using these coordinates mix the near lines in the opposite order in the
	 * two fields. The coordinates can't be negative, and the first lines are skipped.
	 */
	move = 1 - 2 * (INT32)floor(start);
	for (skip = 0; first + move + 2 * skip < 0; ++skip)
		;
	for (i = 0; i < count; ++i) {
		vertex[i].y = v[i].y + skip * 16;
		vertex[i].uv += (move + 2 * skip) * (16 << 16);
	}
}

/* vertices of each primitive */
static const UINT8 prim_vertices[8] = { 1, 2, 2, 3, 3, 3, 2, 0 };

/**
 * Add a vertex, and draw the primitive if complete.
 */
static void vertex_kick(UINT64 position, UINT32 z, UINT32 fog, int draw)
{
	UINT32 type = gs_reg[GS_REG_PRIM] & 7;
	UINT32 count = prim_vertices[type];
	struct gs_vertex* v = &gs_queue.v[gs_queue.count];

	if (!count)
		return;

	v->x = position & 0xffff;
	v->y = (position >> 16) & 0xffff;
	v->z = z;
	v->color = gs_reg[GS_REG_RGBAQ];
	v->q = gs_reg[GS_REG_RGBAQ] >> 32;
	v->s = gs_reg[GS_REG_ST];
	v->t = gs_reg[GS_REG_ST] >> 32;
	v->uv = gs_reg[GS_REG_UV];
	v->fog = fog;
	if (++gs_queue.count < count)
		return;

	if (draw) {
		struct gs_vertex primitive[3];
		UINT32 i;

		if (gs_dirty)
			state_update();
		for (i = 0; i < count; ++i) {
			primitive[i] = gs_queue.v[i];
			primitive[i].x -= gs_current->offset_x;
			primitive[i].y -= gs_current->offset_y;
		}
		if ((gs_interlaced || ps2_gs_field_align) && type >= 3 && gs_current->texture_mode != TEX_NONE)
			field_align(gs_current, primitive, count);
		if (gs_gl_active)
			gs_gl_draw(gs_current, type, primitive);
		else
			gs_sw_draw(gs_current, type, primitive);
	}

	switch (type) {
	case 2 :
		gs_queue.v[0] = gs_queue.v[1];
		gs_queue.count = 1;
		break;
	case 4 :
		gs_queue.v[0] = gs_queue.v[1];
		gs_queue.v[1] = gs_queue.v[2];
		gs_queue.count = 2;
		break;
	case 5 :
		gs_queue.v[1] = gs_queue.v[2];
		gs_queue.count = 2;
		break;
	default :
		gs_queue.count = 0;
		break;
	}
}

static UINT32 pixel_read(const UINT32* memory, const struct gs_surface* s, UINT32 x, UINT32 y)
{
	UINT32 offset = surface_offset(s, x, y);

	switch (s->psm) {
	case PSMCT24 :
	case PSMZ24 : return MEM32(memory)[offset] & 0xffffff;
	case PSMCT16 :
	case PSMCT16S :
	case PSMZ16 :
	case PSMZ16S : return MEM16(memory)[offset];
	case PSMT8 : return MEM8(memory)[offset];
	case PSMT4 : return (MEM8(memory)[offset >> 1] >> ((offset & 1) * 4)) & 0xf;
	case PSMT8H : return MEM32(memory)[offset] >> 24;
	case PSMT4HL : return (MEM32(memory)[offset] >> 24) & 0xf;
	case PSMT4HH : return MEM32(memory)[offset] >> 28;
	default : return MEM32(memory)[offset];
	}
}

static void pixel_write(UINT32* memory, const struct gs_surface* s, UINT32 x, UINT32 y, UINT32 data)
{
	UINT32 offset = surface_offset(s, x, y);
	UINT32* m = &MEM32(memory)[offset & (GS_MEMORY_SIZE / 4 - 1)];

	switch (s->psm) {
	case PSMCT24 :
	case PSMZ24 :
		*m = (*m & 0xff000000) | (data & 0xffffff);
		break;
	case PSMCT16 :
	case PSMCT16S :
	case PSMZ16 :
	case PSMZ16S :
		MEM16(memory)[offset] = data;
		break;
	case PSMT8 :
		MEM8(memory)[offset] = data;
		break;
	case PSMT4 :
	{
		int shift = (offset & 1) * 4;
		MEM8(memory)[offset >> 1] = (MEM8(memory)[offset >> 1] & ~(0xf << shift)) | ((data & 0xf) << shift);
		break;
	}
	case PSMT8H :
		*m = (*m & 0x00ffffff) | (data << 24);
		break;
	case PSMT4HL :
		*m = (*m & 0xf0ffffff) | ((data & 0xf) << 24);
		break;
	case PSMT4HH :
		*m = (*m & 0x0fffffff) | (data << 28);
		break;
	default :
		*m = data;
		break;
	}
}

/**
 * Prepare to read the palette from the memory.
 */
static void clut_access(const struct gs_surface* s, UINT32 x0, UINT32 y0, UINT32 x1, UINT32 y1)
{
	struct gs_pages pages;

	memset(&pages, 0, sizeof(pages));
	gs_pages_add(&pages, s, x0, y0, x1, y1);
	if (!gs_gl_active)
		gs_sw_access(&pages, 0);
	gs_palette.color = 0;
}

/**
 * Load the palette. It's a memory separated from the one of the textures.
 */
static void clut_load(UINT64 tex0)
{
	UINT32 psm = BITS(tex0, 20, 6);
	UINT32 cbp = BITS(tex0, 37, 14);
	UINT32 cpsm = BITS(tex0, 51, 4);
	UINT32 csa = BITS(tex0, 56, 5) * 16;
	int wide = cpsm == PSMCT32 || cpsm == PSMCT24;
	int count = psm == PSMT8 || psm == PSMT8H ? 256 : 16;
	struct gs_surface s;
	int i;

	switch (BITS(tex0, 61, 3)) {
	case 0 :
		return;
	case 2 :
		gs_clut.cbp[0] = cbp;
		break;
	case 3 :
		gs_clut.cbp[1] = cbp;
		break;
	case 4 :
		if (gs_clut.cbp[0] == cbp)
			return;
		gs_clut.cbp[0] = cbp;
		break;
	case 5 :
		if (gs_clut.cbp[1] == cbp)
			return;
		gs_clut.cbp[1] = cbp;
		break;
	}

	if (!psm_indexed(psm))
		return;

	if (BITS(tex0, 55, 1)) {
		/* linear palette */
		UINT64 texclut = gs_reg[GS_REG_TEXCLUT];
		UINT32 x = BITS(texclut, 6, 6) * 16;
		UINT32 y = BITS(texclut, 12, 10);

		surface_set(&s, cpsm, cbp, BITS(texclut, 0, 6));
		clut_access(&s, x, y, x + count - 1, y);
		for (i = 0; i < count; ++i)
			CLUT16[(csa + i) & 0x1ff] = pixel_read(gs_memory, &s, x + i, y);
		return;
	}

	surface_set(&s, cpsm, cbp, 1);
	clut_access(&s, 0, 0, 15, 15);
	for (i = 0; i < count; ++i) {
		UINT32 color, n;

		if (count == 16) {
			color = pixel_read(gs_memory, &s, i & 7, i >> 3);
			n = i;
		} else {
			color = pixel_read(gs_memory, &s, i & 15, i >> 4);
			/* the bits 3 and 4 are swapped */
			n = (i & 0xe7) | ((i & 0x08) << 1) | ((i & 0x10) >> 1);
		}
		if (wide) {
			n = (csa + n) & 0xff;
			CLUT16[n] = color;
			CLUT16[n + 0x100] = color >> 16;
		} else {
			CLUT16[(csa + n) & 0x1ff] = color;
		}
	}
}

/*
 * Transfers.
 */

static UINT32 psm_bits(UINT32 psm)
{
	switch (psm) {
	case PSMCT24 :
	case PSMZ24 : return 24;
	case PSMCT16 :
	case PSMCT16S :
	case PSMZ16 :
	case PSMZ16S : return 16;
	case PSMT8 :
	case PSMT8H : return 8;
	case PSMT4 :
	case PSMT4HL :
	case PSMT4HH : return 4;
	default : return 32;
	}
}

static void transfer_local(void)
{
	UINT64 bitbltbuf = gs_reg[GS_REG_BITBLTBUF];
	UINT64 trxpos = gs_reg[GS_REG_TRXPOS];
	UINT64 trxreg = gs_reg[GS_REG_TRXREG];
	UINT32 sx = BITS(trxpos, 0, 11);
	UINT32 sy = BITS(trxpos, 16, 11);
	UINT32 dx = BITS(trxpos, 32, 11);
	UINT32 dy = BITS(trxpos, 48, 11);
	UINT32 direction = BITS(trxpos, 59, 2);
	UINT32 width = BITS(trxreg, 0, 12);
	UINT32 height = BITS(trxreg, 32, 12);
	struct gs_surface source, target;
	struct gs_pages read, written;
	UINT32 x, y;
	int bank;

	if (!width || !height)
		return;

	surface_set(&source, BITS(bitbltbuf, 24, 6), BITS(bitbltbuf, 0, 14), BITS(bitbltbuf, 16, 6));
	surface_set(&target, BITS(bitbltbuf, 56, 6), BITS(bitbltbuf, 32, 14), BITS(bitbltbuf, 48, 6));

	memset(&read, 0, sizeof(read));
	memset(&written, 0, sizeof(written));
	gs_pages_add(&read, &source, sx, sy, sx + width - 1, sy + height - 1);
	gs_pages_add(&written, &target, dx, dy, dx + width - 1, dy + height - 1);
	if (!gs_gl_active) {
		gs_sw_access(&read, &written);
		gs_sw_write(&written, target.psm, &read);
	} else if (!gs_gl_copy(&source, &read, &target, &written, sx, sy, dx, dy, width, height, direction)) {
		gs_gl_write(&written, target.psm);
	}

	for (bank = 0; bank <= gs_double; ++bank) {
		UINT32* memory = GS_BANK(bank);
		for (y = 0; y < height; ++y) {
			UINT32 py = (direction & 1) ? height - 1 - y : y;
			for (x = 0; x < width; ++x) {
				UINT32 px = (direction & 2) ? width - 1 - x : x;
				pixel_write(memory, &target, dx + px, (dy + py) & 2047, pixel_read(memory, &source, sx + px, (sy + py) & 2047));
			}
		}
	}
}

static inline int transfer_next(UINT32 width, UINT32 height, UINT32 count)
{
	gs_transfer.x += count;
	if (gs_transfer.x >= width) {
		gs_transfer.x = 0;
		if (++gs_transfer.y >= height) {
			gs_transfer.direction = 3;
			return 0;
		}
	}

	return 1;
}

/**
 * Write some pixels of a line. In the formats with 4 bits the data starts from the low
 * half of the byte.
 */
static void row_write(UINT32* memory, const struct gs_surface* s, UINT32 x, UINT32 y, const UINT8* data, UINT32 count)
{
	const UINT32* column = s->layout->x;
	UINT32 line = surface_line(s, y);
	UINT32 position = surface_y(s, y);
	UINT32 i;

#define OFFSET(i) ((line + (column[(x + (i)) & 2047] ^ position)) & s->mask)
	switch (s->psm) {
	case PSMCT24 :
	case PSMZ24 :
		for (i = 0; i < count; ++i) {
			UINT32* m = &MEM32(memory)[OFFSET(i)];
			*m = (*m & 0xff000000) | data[i * 3] | (data[i * 3 + 1] << 8) | (data[i * 3 + 2] << 16);
		}
		break;
	case PSMCT16 :
	case PSMCT16S :
	case PSMZ16 :
	case PSMZ16S :
		for (i = 0; i < count; ++i)
			MEM16(memory)[OFFSET(i)] = ((const UINT16*)data)[i];
		break;
	case PSMT8 :
		for (i = 0; i < count; ++i)
			MEM8(memory)[OFFSET(i)] = data[i];
		break;
	case PSMT4 :
		for (i = 0; i < count; ++i) {
			UINT32 offset = OFFSET(i);
			int shift = (offset & 1) * 4;
			UINT32 value = (data[i / 2] >> ((i & 1) * 4)) & 0xf;
			MEM8(memory)[offset >> 1] = (MEM8(memory)[offset >> 1] & ~(0xf << shift)) | (value << shift);
		}
		break;
	case PSMT8H :
		for (i = 0; i < count; ++i)
			((UINT8*)&MEM32(memory)[OFFSET(i)])[3] = data[i];
		break;
	case PSMT4HL :
	case PSMT4HH :
	{
		int shift = s->psm == PSMT4HL ? 0 : 4;
		for (i = 0; i < count; ++i) {
			UINT8* m = &((UINT8*)&MEM32(memory)[OFFSET(i)])[3];
			UINT32 value = (data[i / 2] >> ((i & 1) * 4)) & 0xf;
			*m = (*m & ~(0xf << shift)) | (value << shift);
		}
		break;
	}
	default :
		for (i = 0; i < count; ++i)
			MEM32(memory)[OFFSET(i)] = ((const UINT32*)data)[i];
		break;
	}
#undef OFFSET
}

static void transfer_write(const UINT8* data, UINT32 size)
{
	UINT64 bitbltbuf = gs_reg[GS_REG_BITBLTBUF];
	UINT64 trxpos = gs_reg[GS_REG_TRXPOS];
	UINT64 trxreg = gs_reg[GS_REG_TRXREG];
	UINT32 dx = BITS(trxpos, 32, 11);
	UINT32 dy = BITS(trxpos, 48, 11);
	UINT32 width = BITS(trxreg, 0, 12);
	UINT32 height = BITS(trxreg, 32, 12);
	UINT32 bits = psm_bits(BITS(bitbltbuf, 56, 6));
	struct gs_surface s;
	int bank;

	if (gs_transfer.direction != 0 || !width || !height)
		return;

	gs_clut_tex0 = 0;
	surface_set(&s, BITS(bitbltbuf, 56, 6), BITS(bitbltbuf, 32, 14), BITS(bitbltbuf, 48, 6));
	if (gs_gl_active) {
		gs_gl_write(&gs_transfer_pages, s.psm);
	} else {
		gs_sw_access(0, &gs_transfer_pages);
		gs_sw_write(&gs_transfer_pages, s.psm, 0);
	}

	while (size) {
		UINT32 y = (dy + gs_transfer.y) & 2047;
		UINT32 count = width - gs_transfer.x;

		if (gs_transfer.carry_bits) {
			/* complete the pixel of 24 bits divided in two parts */
			gs_transfer.carry |= *data << gs_transfer.carry_bits;
			gs_transfer.carry_bits += 8;
			++data;
			--size;
			if (gs_transfer.carry_bits < 24)
				continue;
			for (bank = 0; bank <= gs_double; ++bank)
				pixel_write(GS_BANK(bank), &s, dx + gs_transfer.x, y, gs_transfer.carry);
			gs_transfer.carry = 0;
			gs_transfer.carry_bits = 0;
			count = 1;
		} else {
			count = MIN(count, size * 8 / bits);
			if (!count) {
				gs_transfer.carry = *data;
				gs_transfer.carry_bits = 8;
				++data;
				--size;
				continue;
			}
			for (bank = 0; bank <= gs_double; ++bank)
				row_write(GS_BANK(bank), &s, dx + gs_transfer.x, y, data, count);
			/* the lines with an odd number of pixels of 4 bits aren't supported by the hardware */
			data += (count * bits + 7) / 8;
			size -= (count * bits + 7) / 8;
		}
		if (!transfer_next(width, height, count))
			return;
	}
}

static void transfer_start(UINT32 direction)
{
	UINT64 bitbltbuf = gs_reg[GS_REG_BITBLTBUF];
	UINT64 trxpos = gs_reg[GS_REG_TRXPOS];
	UINT64 trxreg = gs_reg[GS_REG_TRXREG];
	UINT32 width = BITS(trxreg, 0, 12);
	UINT32 height = BITS(trxreg, 32, 12);

	gs_transfer.direction = direction;
	gs_transfer.x = 0;
	gs_transfer.y = 0;
	gs_transfer.carry = 0;
	gs_transfer.carry_bits = 0;

	memset(&gs_transfer_pages, 0, sizeof(gs_transfer_pages));
	if (direction == 0 && width && height) {
		UINT32 dx = BITS(trxpos, 32, 11);
		UINT32 dy = BITS(trxpos, 48, 11);
		struct gs_surface s;
		surface_set(&s, BITS(bitbltbuf, 56, 6), BITS(bitbltbuf, 32, 14), BITS(bitbltbuf, 48, 6));
		gs_pages_add(&gs_transfer_pages, &s, dx, dy, dx + width - 1, dy + height - 1);
	} else if (direction == 1 && width && height) {
		UINT32 sx = BITS(trxpos, 0, 11);
		UINT32 sy = BITS(trxpos, 16, 11);
		struct gs_surface s;
		surface_set(&s, BITS(bitbltbuf, 24, 6), BITS(bitbltbuf, 0, 14), BITS(bitbltbuf, 16, 6));
		gs_pages_add(&gs_transfer_pages, &s, sx, sy, sx + width - 1, sy + height - 1);
	} else if (direction == 2) {
		transfer_local();
		gs_transfer.direction = 3;
	}
}

static void transfer_read(r5900_quad* data, UINT32 qwc)
{
	UINT64 bitbltbuf = gs_reg[GS_REG_BITBLTBUF];
	UINT64 trxpos = gs_reg[GS_REG_TRXPOS];
	UINT64 trxreg = gs_reg[GS_REG_TRXREG];
	UINT32 sx = BITS(trxpos, 0, 11);
	UINT32 sy = BITS(trxpos, 16, 11);
	UINT32 width = BITS(trxreg, 0, 12);
	UINT32 height = BITS(trxreg, 32, 12);
	UINT32 bits = psm_bits(BITS(bitbltbuf, 24, 6));
	struct gs_surface s;
	UINT8* target = data->b;
	UINT32 size = qwc * 16;

	memset(target, 0, size);
	if (gs_transfer.direction != 1 || !width || !height)
		return;

	surface_set(&s, BITS(bitbltbuf, 24, 6), BITS(bitbltbuf, 0, 14), BITS(bitbltbuf, 16, 6));

	while (size) {
		if (gs_transfer.carry_bits < 8) {
			if (gs_transfer.direction == 1) {
				UINT32 pixel = pixel_read(gs_memory, &s, sx + gs_transfer.x, (sy + gs_transfer.y) & 2047);
				if (bits == 32) {
					*(UINT32*)target = pixel;
					target += 4;
					size -= 4;
					transfer_next(width, height, 1);
					continue;
				}
				gs_transfer.carry |= pixel << gs_transfer.carry_bits;
				transfer_next(width, height, 1);
			}
			gs_transfer.carry_bits += bits;
			continue;
		}
		*target = gs_transfer.carry;
		gs_transfer.carry >>= 8;
		gs_transfer.carry_bits -= 8;
		++target;
		--size;
	}
}

/**
 * Execute the write of a register.
 */
static void register_write(UINT32 index, UINT64 data)
{
	switch (index) {
	case GS_REG_PRIM :
		gs_queue.count = 0;
		break;
	case GS_REG_RGBAQ + 0x10 :
		/* another address of the same register, used by Ridge Racer V for the shadows */
		gs_reg[GS_REG_RGBAQ] = data;
		return;
	case GS_REG_RGBAQ :
	case GS_REG_ST :
	case GS_REG_UV :
	case GS_REG_FOG :
		/* no effect in the drawing state */
		gs_reg[index] = data;
		return;
	case GS_REG_XYZF2 :
	case GS_REG_XYZF3 :
		vertex_kick(data, (data >> 32) & 0xffffff, data >> 56, index == GS_REG_XYZF2);
		return;
	case GS_REG_XYZ2 :
	case GS_REG_XYZ3 :
		vertex_kick(data, data >> 32, gs_reg[GS_REG_FOG] >> 56, index == GS_REG_XYZ2);
		return;
	case GS_REG_TEX0_1 :
	case GS_REG_TEX0_1 + 1 :
		/*
		 * Some games write again the same value before each strip. Ignoring it, the strips
		 * are drawn together. With the software renderer the palette can be also drawn.
		 */
		if (gs_gl_active && data == gs_reg[index] && data == gs_clut_tex0)
			return;
		clut_load(data);
		gs_clut_tex0 = data;
		break;
	case GS_REG_TEXFLUSH :
		return;
	case GS_REG_TEX2_1 :
	case GS_REG_TEX2_1 + 1 :
	{
		/* only the format and the palette */
		const UINT64 mask = 0xffffffe003f00000ULL;
		index = index - GS_REG_TEX2_1 + GS_REG_TEX0_1;
		data = (gs_reg[index] & ~mask) | (data & mask);
		clut_load(data);
		gs_clut_tex0 = 0;
		break;
	}
	case GS_REG_TEXCLUT :
		gs_clut_tex0 = 0;
		break;
	case GS_REG_TRXDIR :
		gs_clut_tex0 = 0;
		transfer_start(data & 3);
		break;
	case GS_REG_HWREG :
		transfer_write((const UINT8*)&data, 8);
		return;
	}

	if (gs_reg[index] != data || !gs_palette.color) {
		gs_reg[index] = data;
		gs_dirty = 1;
	}
}

/*
 * Queue.
 */

#define STREAM_MAX 8
#define STREAM_SIZE 0x20000 /* in words, enough for a command with the biggest data */

/* commands after the registers, followed by the size of the data in quadwords */
#define COMMAND_IMAGE 0x80

#define IMAGE_MAX 0x1000 /* quadwords in a single command */

/**
 * Commands queued by the emulation. Each buffer is executed as a whole.
 */
static struct gs_stream {
	UINT32 count;
	int accurate;
	unsigned id;
	UINT32 data[STREAM_SIZE];
} gs_stream[STREAM_MAX];

static int stream_index;

static void stream_execute(void* arg)
{
	struct gs_stream* stream = arg;
	const UINT32* p = stream->data;
	const UINT32* end = p + stream->count;
	UINT32 mode;

	/*
	 * Without the async thread it's called by the EE, with its rounding mode, but the
	 * other threads that draw always have the default one.
	 */
	mode = r5900_fp_host();

	if (gs_accurate != stream->accurate) {
		gs_accurate = stream->accurate;
		gs_dirty = 1;
	}

	while (p < end) {
		if (p[0] == COMMAND_IMAGE) {
			transfer_write((const UINT8*)(p + 2), p[1] * 16);
			p += 2 + p[1] * 4;
		} else {
			register_write(p[0], p[1] | ((UINT64)p[2] << 32));
			p += 3;
		}
	}

	r5900_fp_leave(mode);
}

/**
 * Start the execution of the commands queued, and get another buffer.
 */
static void stream_submit(void)
{
	struct gs_stream* stream = &gs_stream[stream_index];

	if (!stream->count)
		return;
	stream->accurate = options.render_accurate;
	stream->id = osd_async_run(stream_execute, stream);
	stream_index = (stream_index + 1) % STREAM_MAX;
	stream = &gs_stream[stream_index];
	osd_async_wait(stream->id);
	stream->count = 0;
}

static inline UINT32* stream_reserve(UINT32 words)
{
	struct gs_stream* stream = &gs_stream[stream_index];
	UINT32* p;

	if (stream->count + words > STREAM_SIZE) {
		stream_submit();
		stream = &gs_stream[stream_index];
	}
	p = stream->data + stream->count;
	stream->count += words;

	return p;
}

static void flush_execute(void* arg)
{
	UINT32 mode = r5900_fp_host();

	if (!gs_gl_active)
		gs_sw_flush();

	r5900_fp_leave(mode);
}

/**
 * Wait until all the commands are executed. After it, the emulation can use the state
 * of the renderer.
 */
static void stream_sync(void)
{
	stream_submit();
	osd_async_wait(osd_async_run(flush_execute, 0));
}

void ps2_gs_image_write(const r5900_quad* data, UINT32 qwc)
{
	while (qwc) {
		UINT32 run = MIN(qwc, IMAGE_MAX);
		UINT32* p = stream_reserve(2 + run * 4);

		p[0] = COMMAND_IMAGE;
		p[1] = run;
		memcpy(p + 2, data, run * 16);
		data += run;
		qwc -= run;
	}
}

void ps2_gs_image_read(r5900_quad* data, UINT32 qwc)
{
	stream_sync();
	if (gs_gl_active && gs_transfer.direction == 1)
		gs_gl_read(&gs_transfer_pages);
	transfer_read(data, qwc);
}

int ps2_gs_signal_pending(void)
{
	return gs_priv[GS_CSR] & CSR_SIGNAL;
}

/**
 * Set some bits of the identifiers readable by the main CPU.
 */
static void label_set(int shift, UINT64 data)
{
	UINT64 mask = data >> 32;

	data &= mask;
	gs_priv[GS_SIGLBLID] = (gs_priv[GS_SIGLBLID] & ~(mask << shift)) | (data << shift);
}

void ps2_gs_register(UINT32 index, UINT64 data)
{
	UINT32* p;

	/* these are visible by the main CPU */
	switch (index) {
	case GS_REG_SIGNAL :
		label_set(0, data);
		gs_event(CSR_SIGNAL);
		return;
	case GS_REG_FINISH :
		/*
		 * The event comes at the end of the drawing. Some games clear it after
		 * the start of the transfer.
		 */
		timer_adjust(gs_finish_timer, TIME_IN_USEC(FINISH_TIME), CSR_FINISH, 0);
		return;
	case GS_REG_LABEL :
		label_set(32, data);
		return;
	}

	p = stream_reserve(3);
	p[0] = index;
	p[1] = data;
	p[2] = data >> 32;
}

/*
 * Display.
 */

/**
 * Image to show. The registers are copied, because the emulation changes them.
 */
static struct {
	unsigned id;
	UINT64 priv[GS_BGCOLOR + 1];
	mame_bitmap* bitmap;
	rectangle clip;
	struct ps2_gs_crosshair crosshair;
} gs_display;

static void crosshair_draw(void)
{
	const struct ps2_gs_crosshair* c = &gs_display.crosshair;
	const rectangle* clip = &gs_display.clip;
	int player;

	for (player = 0; player < 2; ++player) {
		if (c->enable[player]) {
			int x = clip->min_x + c->x[player] * (clip->max_x - clip->min_x + 1) / PS2_GS_CROSSHAIR_MAX;
			int y = clip->min_y + c->y[player] * (clip->max_y - clip->min_y + 1) / PS2_GS_CROSSHAIR_MAX;
			draw_crosshair(gs_display.bitmap, x, y, clip, player);
		}
	}
}

static void circuit_get(struct gs_circuit* c, int which)
{
	UINT64 display = gs_display.priv[which ? GS_DISPLAY2 : GS_DISPLAY1];
	UINT64 fb = gs_display.priv[which ? GS_DISPFB2 : GS_DISPFB1];

	surface_set(&c->surface, BITS(fb, 15, 5), BITS(fb, 0, 9) * 32, BITS(fb, 9, 6));
	c->x = BITS(fb, 32, 11);
	c->y = BITS(fb, 43, 11);
	c->left = BITS(display, 0, 12);
	c->top = BITS(display, 12, 11);
	c->zoom_x = BITS(display, 23, 4) + 1;
	c->zoom_y = BITS(display, 27, 2) + 1;
	c->right = c->left + BITS(display, 32, 12) + 1;
	c->bottom = c->top + BITS(display, 44, 11) + 1;
}

/**
 * Read a line of a circuit, for all the pixels of the screen. Outside the area of the
 * circuit nothing is written.
 *
 * \param left Position of the first pixel of the screen.
 * \param width Width of the screen, in the units of the display registers.
 */
static void circuit_line(const struct gs_circuit* c, INT32 screen_y, int frame_mode, INT32 left, INT32 width, UINT32* line, int min_x, int max_x)
{
	const UINT32* column = c->surface.layout->x;
	const UINT32* memory = gs_memory;
	UINT32 y = (screen_y - c->top) / c->zoom_y;
	UINT32 offset[2048];
	UINT32 row, position;
	int x;

	/* the odd rows are in the second bank */
	if (frame_mode) {
		memory = GS_BANK(y & 1);
		y /= 2;
	}
	y = (c->y + y) & 2047;
	row = surface_line(&c->surface, y);
	position = surface_y(&c->surface, y);

	/* limit to the pixels inside the area */
	while (min_x <= max_x && left + width * min_x / Machine->drv->screen_width < c->left)
		++min_x;
	while (min_x <= max_x && left + width * max_x / Machine->drv->screen_width >= c->right)
		--max_x;

	/* usually the pixels are copied without any scaling */
	if (width == Machine->drv->screen_width * c->zoom_x) {
		UINT32 start = c->x + (left - c->left) / (INT32)c->zoom_x;
		for (x = min_x; x <= max_x; ++x)
			offset[x] = start + x;
	} else {
		for (x = min_x; x <= max_x; ++x)
			offset[x] = c->x + (left + width * x / Machine->drv->screen_width - c->left) / c->zoom_x;
	}
	for (x = min_x; x <= max_x; ++x)
		offset[x] = (row + (column[offset[x] & 2047] ^ position)) & c->surface.mask;

	switch (c->surface.psm) {
	case PSMCT16 :
	case PSMCT16S :
		for (x = min_x; x <= max_x; ++x)
			line[x] = expand16(MEM16(memory)[offset[x]]);
		break;
	case PSMCT24 :
		for (x = min_x; x <= max_x; ++x)
			line[x] = (MEM32(memory)[offset[x]] & 0xffffff) | 0x80000000;
		break;
	default :
		for (x = min_x; x <= max_x; ++x)
			line[x] = MEM32(memory)[offset[x]];
		break;
	}
}

/**
 * Get what the circuits show from the registers.
 */
static void screen_get(struct gs_screen* s)
{
	UINT64 pmode = gs_display.priv[GS_PMODE];
	int n;

	memset(s, 0, sizeof(*s));
	s->enable = pmode & 3;
	s->frame_mode = (gs_display.priv[GS_SMODE2] & 3) == 3;
	s->background = gs_display.priv[GS_BGCOLOR] & 0xffffff;
	s->hide = BITS(pmode, 7, 1);
	s->fixed = BITS(pmode, 5, 1);
	s->fixed_alpha = BITS(pmode, 8, 8);

	/* a circuit without a frame buffer is often enabled, but not used */
	if (s->enable == 3) {
		if (!gs_display.priv[GS_DISPFB1] && gs_display.priv[GS_DISPFB2])
			s->enable = 2;
		if (gs_display.priv[GS_DISPFB1] && !gs_display.priv[GS_DISPFB2])
			s->enable = 1;
	}

	s->left = s->top = 0x7fffffff;
	for (n = 0; n < 2; ++n) {
		if (s->enable & (1 << n)) {
			circuit_get(&s->circuit[n], n);
			s->left = MIN(s->left, s->circuit[n].left);
			s->right = MAX(s->right, s->circuit[n].right);
			s->top = MIN(s->top, s->circuit[n].top);
			s->bottom = MAX(s->bottom, s->circuit[n].bottom);
		}
	}
}

static void display_execute(void* arg)
{
	const rectangle* clip = &gs_display.clip;
	struct gs_screen screen;
	const struct gs_circuit* circuit = screen.circuit;
	INT32 left, right, top;
	UINT32 enable;
	INT32 y;
	int n;

	screen_get(&screen);
	gs_interlaced = screen.frame_mode;
	gs_copy.valid = 0;
	if (gs_gl_active) {
		gs_gl_display(&screen);
		return;
	}

	gs_sw_flush();
	if (gs_double != screen.frame_mode)
		gs_sw_double(screen.frame_mode);
	enable = screen.enable;
	left = screen.left;
	right = screen.right;
	top = screen.top;
	if (!enable) {
		fillbitmap(gs_display.bitmap, 0, clip);
		crosshair_draw();
		return;
	}

#ifdef _OPENMP
#pragma omp parallel for schedule(static) private(n)
#endif
	for (y = clip->min_y; y <= clip->max_y; ++y) {
		UINT32* line = (UINT32*)gs_display.bitmap->line[y];
		UINT32 color[2][2048];
		INT32 screen_y = top + y;
		INT32 x;

		/* the second circuit, or the background, is under the first one */
		for (x = clip->min_x; x <= clip->max_x; ++x)
			color[1][x] = screen.background;
		n = 1;
		if ((enable & 2) && !screen.hide && screen_y >= circuit[n].top && screen_y < circuit[n].bottom)
			circuit_line(&circuit[n], screen_y, screen.frame_mode, left, right - left, color[1], clip->min_x, clip->max_x);
		if (enable & 1) {
			for (x = clip->min_x; x <= clip->max_x; ++x)
				color[0][x] = color[1][x] | 0x80000000;
			n = 0;
			if (screen_y >= circuit[n].top && screen_y < circuit[n].bottom)
				circuit_line(&circuit[n], screen_y, screen.frame_mode, left, right - left, color[0], clip->min_x, clip->max_x);
		}

		if (enable == 2) {
			for (x = clip->min_x; x <= clip->max_x; ++x) {
				UINT32 a = color[1][x];
				line[x] = MAKE_RGB(a & 0xff, (a >> 8) & 0xff, (a >> 16) & 0xff);
			}
		} else if (enable == 1) {
			for (x = clip->min_x; x <= clip->max_x; ++x) {
				UINT32 a = color[0][x];
				line[x] = MAKE_RGB(a & 0xff, (a >> 8) & 0xff, (a >> 16) & 0xff);
			}
		} else {
			for (x = clip->min_x; x <= clip->max_x; ++x) {
				UINT32 a = color[0][x];
				UINT32 b = color[1][x];
				UINT32 alpha = screen.fixed ? screen.fixed_alpha : MIN((a >> 24) * 2, 255);
				UINT32 even, odd;
				alpha += alpha >> 7;
				even = (((a & 0xff00ff) * alpha + (b & 0xff00ff) * (256 - alpha)) >> 8) & 0xff00ff;
				odd = (((a >> 8) & 0xff) * alpha + ((b >> 8) & 0xff) * (256 - alpha)) >> 8;
				line[x] = MAKE_RGB(even & 0xff, odd & 0xff, even >> 16);
			}
		}
	}

	crosshair_draw();
}

static void display_wait(void)
{
	stream_submit();

	/* the registers are in use until the previous image is complete */
	osd_async_wait(gs_display.id);
}

static void display_submit(void)
{
	memcpy(gs_display.priv, gs_priv, sizeof(gs_display.priv));
	gs_display.id = osd_async_run(display_execute, 0);
	video_update_async(gs_display.id);
}

void gs_display_skip(void)
{
	display_wait();
	display_submit();
}

void ps2_gs_update(mame_bitmap* bitmap, const rectangle* cliprect, const struct ps2_gs_crosshair* crosshair)
{
	display_wait();
	gs_display.bitmap = bitmap;
	gs_display.clip = *cliprect;
	gs_display.crosshair = *crosshair;
	display_submit();

	/* with OpenGL the bitmap is a layer over the image, not used by the display */
	if (gs_gl_active)
		crosshair_draw();
}

void ps2_gs_reset(void)
{
	stream_sync();
	memset(gs_priv, 0, sizeof(gs_priv));
	gs_priv[GS_IMR] = IMR_RESET;
	memset(gs_reg, 0, sizeof(gs_reg));
	gs_reg[GS_REG_PRMODECONT] = 1;
	memset(&gs_clut, 0, sizeof(gs_clut));
	gs_clut_tex0 = 0;
	memset(&gs_queue, 0, sizeof(gs_queue));
	memset(&gs_transfer, 0, sizeof(gs_transfer));
	gs_transfer.direction = 3;
	memset(gs_memory, 0, GS_MEMORY_SIZE);
	gs_sw_double(0);
	gs_palette.color = 0;
	gs_dirty = 1;
	if (gs_gl_active)
		gs_gl_reset();
}

static void gs_presave(void)
{
	struct gs_pages all;

	stream_sync();
	if (gs_gl_active) {
		memset(&all, 0xff, sizeof(all));
		gs_gl_read(&all);
	}
	gs_sw_presave();
}

static void gs_postload(void)
{
	/* the commands of the previous state must not be executed */
	gs_stream[stream_index].count = 0;
	gs_sw_discard();
	gs_clut_tex0 = 0;
	/* a state saved without OpenGL can have the second bank */
	if (gs_gl_active)
		gs_sw_double(0);
	gs_palette.color = 0;
	gs_dirty = 1;
	if (gs_gl_active)
		gs_gl_reset();
}

static void gs_exit(void)
{
	if (gs_gl_active)
		gs_gl_stop();
	osd_async_drain();
}

void ps2_gs_start(void)
{
	if (osd_gl_is_active()) {
		gs_gl_start();
	} else {
		/* the filters and the dithering change with options.render_accurate */
		options.render_supported = 1;
	}
}

void ps2_gs_init(void)
{
	UINT32* priv = (UINT32*)gs_priv;
	UINT32* reg = (UINT32*)gs_reg;
	UINT32* clut = (UINT32*)&gs_clut;
	UINT32* queue = (UINT32*)&gs_queue;
	UINT32* transfer = (UINT32*)&gs_transfer;
	UINT32* pages = (UINT32*)&gs_transfer_pages;

	layout_init();
	gs_memory = auto_malloc(2 * GS_MEMORY_SIZE);
	gs_sw_init();
	memset(gs_stream, 0, sizeof(gs_stream));
	stream_index = 0;
	gs_display.id = 0;

	gs_finish_timer = timer_alloc(event_callback);

	state_save_register_item_pointer("ps2gs", 0, priv, sizeof(gs_priv) / 4);
	state_save_register_item_pointer("ps2gs", 0, reg, sizeof(gs_reg) / 4);
	state_save_register_item_pointer("ps2gs", 0, clut, sizeof(gs_clut) / 4);
	state_save_register_item_pointer("ps2gs", 0, queue, sizeof(gs_queue) / 4);
	state_save_register_item_pointer("ps2gs", 0, transfer, sizeof(gs_transfer) / 4);
	state_save_register_item_pointer("ps2gs", 0, pages, sizeof(gs_transfer_pages) / 4);
	state_save_register_item_pointer("ps2gs", 0, gs_memory, GS_MEMORY_SIZE / 4);
	state_save_register_item("ps2gs", 0, gs_interlaced);
	gs_sw_register_state();
	state_save_register_func_presave(gs_presave);
	state_save_register_func_postload(gs_postload);

	/* before the memory is released */
	add_exit_callback(gs_exit);
}

