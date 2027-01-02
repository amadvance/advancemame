// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Andrea Mazzoleni

/*
 *     3dfx Voodoo Graphics SST-1/2 emulator
 *
 *     emulator by Aaron Giles
 *
 *     Specs:
 *
 *     Voodoo 1 (SST1):
 *         2,4MB frame buffer RAM
 *         1,2,4MB texture RAM
 *         50MHz clock frequency
 *         clears @ 2 pixels/clock (RGB and depth simultaneously)
 *         renders @ 1 pixel/clock
 *         64 entry PCI FIFO
 *         memory FIFO up to 65536 entries
 *
 *     Voodoo 2:
 *         2,4MB frame buffer RAM
 *         2,4,8,16MB texture RAM
 *         90MHz clock frquency
 *         clears @ 2 pixels/clock (RGB and depth simultaneously)
 *         renders @ 1 pixel/clock
 *         ultrafast clears @ 16 pixels/clock
 *         128 entry PCI FIFO
 *         memory FIFO up to 65536 entries
 *
 *     Voodoo Banshee (h3):
 *         Integrated VGA support
 *         2,4,8MB frame buffer RAM
 *         90MHz clock frquency
 *         clears @ 2 pixels/clock (RGB and depth simultaneously)
 *         renders @ 1 pixel/clock
 *         ultrafast clears @ 32 pixels/clock
 *
 *     Voodoo 3 ("Avenger"/h4):
 *         Integrated VGA support
 *         4,8,16MB frame buffer RAM
 *         143MHz clock frquency
 *         clears @ 2 pixels/clock (RGB and depth simultaneously)
 *         renders @ 1 pixel/clock
 *         ultrafast clears @ 32 pixels/clock
 *
 *     things to verify:
 *         * floating Z buffer
 *
 * iterated RGBA = 12.12 [24 bits]
 * iterated Z    = 20.12 [32 bits]
 * iterated W    = 18.32 [48 bits]
 *
 * >mamepm blitz
 * Stall PCI for HWM: 1
 * PCI FIFO Empty Entries LWM: D
 * LFB -> FIFO: 1
 * Texture -> FIFO: 1
 * Memory FIFO: 1
 * Memory FIFO HWM: 2000
 * Memory FIFO Write Burst HWM: 36
 * Memory FIFO LWM for PCI: 5
 * Memory FIFO row start: 120
 * Memory FIFO row rollover: 3FF
 * Video dither subtract: 0
 * DRAM banking: 1
 * Triple buffer: 0
 * Video buffer offset: 60
 * DRAM banking: 1
 *
 * >mamepm wg3dh
 * Stall PCI for HWM: 1
 * PCI FIFO Empty Entries LWM: D
 * LFB -> FIFO: 1
 * Texture -> FIFO: 1
 * Memory FIFO: 1
 * Memory FIFO HWM: 2000
 * Memory FIFO Write Burst HWM: 36
 * Memory FIFO LWM for PCI: 5
 * Memory FIFO row start: C0
 * Memory FIFO row rollover: 3FF
 * Video dither subtract: 0
 * DRAM banking: 1
 * Triple buffer: 0
 * Video buffer offset: 40
 * DRAM banking: 1
 *
 * As a point of reference, the 3D engine uses the following algorithm to calculate the linear memory address as a
 * function of the video buffer offset (fbiInit2 bits(19:11)), the number of 32x32 tiles in the X dimension (fbiInit1
 * bits(7:4) and bit(24)), X, and Y:
 *
 *     tilesInX[4:0] = {fbiInit1[24], fbiInit1[7:4], fbiInit6[30]}
 *     rowBase = fbiInit2[19:11]
 *     rowStart = ((Y>>5) * tilesInX) >> 1
 *
 *     if (!(tilesInX & 1))
 *     {
 *         rowOffset = (X>>6);
 *         row[9:0] = rowStart + rowOffset (for color buffer 0)
 *         row[9:0] = rowBase + rowStart + rowOffset (for color buffer 1)
 *         row[9:0] = (rowBase<<1) + rowStart + rowOffset (for depth/alpha buffer when double color buffering[fbiInit5[10:9]=0])
 *         row[9:0] = (rowBase<<1) + rowStart + rowOffset (for color buffer 2 when triple color buffering[fbiInit5[10:9]=1 or 2])
 *         row[9:0] = (rowBase<<1) + rowBase + rowStart + rowOffset (for depth/alpha buffer when triple color buffering[fbiInit5[10:9]=2])
 *         column[8:0] = ((Y % 32) <<4) + ((X % 32)>>1)
 *         ramSelect[1] = ((X&0x20) ? 1 : 0) (for color buffers)
 *         ramSelect[1] = ((X&0x20) ? 0 : 1) (for depth/alpha buffers)
 *     }
 *     else
 *     {
 *         rowOffset = (!(Y&0x20)) ? (X>>6) : ((X>31) ? (((X-32)>>6)+1) : 0)
 *         row[9:0] = rowStart + rowOffset (for color buffer 0)
 *         row[9:0] = rowBase + rowStart + rowOffset (for color buffer 1)
 *         row[9:0] = (rowBase<<1) + rowStart + rowOffset (for depth/alpha buffer when double color buffering[fbiInit5[10:9]=0])
 *         row[9:0] = (rowBase<<1) + rowStart + rowOffset (for color buffer 2 when triple color buffering[fbiInit5[10:9]=1 or 2])
 *         row[9:0] = (rowBase<<1) + rowBase + rowStart + rowOffset (for depth/alpha buffer when triple color buffering[fbiInit5[10:9]=2])
 *         column[8:0] = ((Y % 32) <<4) + ((X % 32)>>1)
 *         ramSelect[1] = (((X&0x20)^(Y&0x20)) ? 1 : 0) (for color buffers)
 *         ramSelect[1] = (((X&0x20)^(Y&0x20)) ? 0 : 1) (for depth/alpha buffers)
 *     }
 *     ramSelect[0] = X % 2
 *     pixelMemoryAddress[21:0] = (row[9:0]<<12) + (column[8:0]<<3) + (ramSelect[1:0]<<1)
 *     bankSelect = pixelMemoryAddress[21]
 */

/*
 * Differences from MAME:
 *
 * Triangles and fast fills are queued with the polylgcy.c manager instead
 * of being rendered immediately, like the MAME versions from 0.121 to the
 * 2021 rewrite, and the queued scanlines are rendered in parallel with
 * OpenMP, in the OSD async thread while the emulation continues. Unlike
 * those MAME versions, every register read by the rasterizers is sampled
 * in the poly_extra_data of the triangle, so the register writes don't
 * need to wait for the queued rendering. The queue is rendered
 * (voodoo_wait) only before the accesses that need the rendered frame
 * buffer or that change data referenced by the queued triangles: LFB
 * accesses, texture writes to the memory regions read by the queued
 * triangles, fog table writes and frame buffer layout changes. The swaps
 * don't wait, and the screen updates wait only for the rendering queued
 * before the last swap, so the rendering of a frame continues while the
 * next one is emulated. The NCC and palette lookup tables changed while
 * referenced by the queued triangles are moved to a new storage from a
 * pool, so the games that change them between the triangles don't break
 * the queue in small batches.
 * The scanline extents are computed with the original integer edge
 * walking, so the output is the same of the serial rendering. The stipple
 * register is rotated only when the rotating stipple is enabled, and these
 * triangles are rendered serially to keep the rotation order.
 * The rasterizers leave out the TMUs that don't change the texel, like
 * the 2021 rewrite: TMU1 when TMU0 returns its own texel, TMU0 when it
 * returns the TMU1 texel unchanged, and both when the color path doesn't
 * read the texel. The decision is taken for each triangle, with the TMUs
 * disabled by LOD min, and it's part of the rasterizer key, together
 * with a single form of the identity texture equations.
 * The pixel counters are estimated when the triangles are queued and the
 * LFB pixels written, with all the pixels passing every test, so the pixel
 * pipeline doesn't count them and the counter reads don't wait for the
 * rendering. The games read them for frame statistics (gauntleg, gauntdl,
 * mace, sfrush, sfrushrk, hangplt, nbapbp) and in a boot test of the
 * chroma key failures, which still read 0.
 * With the fast rendering (misc_render fast), the textures are always
 * point sampled, ignoring the bilinear filter of the texture mode, for
 * the speed. With misc_render software, the OSD switches between
 * the fast and the accurate rendering with the emulation load, and the
 * new mode is taken at the buffer swap, so every displayed frame is
 * rendered with a single mode. The mode is sampled in the triangles when
 * they are queued, so the switch doesn't wait for the rendering.
 * The table of the specialized rasterizers is the MAME one before the 2021
 * rewrite, merged with the AdvanceMAME entries and with the ones profiled
 * on nbashowt, cartfury, sf2049, sfrush, hangplt, sscope and sscope2. The modes left out are
 * drawn, when possible, by the family rasterizers: they have only the most
 * used texture, color and blending equations as constants, and read the
 * other modes from the registers, so a few of them cover all the Konami
 * Viper games, that use hundreds of combinations.
 * The rasterizers clip the scanlines before the pixel loop, skip the
 * blending of the opaque pixels and the texture combination of the
 * identity equations, reuse the perspective lookup across the scanlines
 * where its input is constant, and filter the textures and interpolate the
 * colors with SSE2 and NEON (voodsimd.h).
 * The pipelined LFB writes store the depth as written, without the W/Z
 * conversion and the depth bias, else the Golden Tee Fore! golfer fails
 * the depth test and disappears.
 * On the Banshee and the Voodoo 3 the vertical clip window is applied before the
 * inversion of the Y origin, else most of the display in the rifle of Silent Scope EX
 * is missing.
 * On the Banshee and the Voodoo 3 the LOD of the textures with perspective
 * is computed from the texel footprint of each pixel, as the formula with a
 * LOD base for each triangle gives LODs too coarse far from the origin of
 * the texture, like in the cage of Jurassic Park III. With the trilinear
 * filter and the LODs split between the two TMUs, the blending with the LOD
 * fraction is reversed when the integer LOD is odd, as the TMU has the
 * coarser LOD. The LOD is computed without divisions, from derivatives that
 * are linear along the scanline, and it's constant when the texture has a
 * single LOD enabled. A triangle that uses only TMU1 is drawn as one of
 * TMU0, to share its rasterizers. The memory of the Banshee and the Voodoo 3
 * is shared, so the queue is waited before sampling as texture a buffer still
 * to draw, and before drawing in a memory still to sample, or used by a buffer
 * with another layout, like the depth of the screen and the one of the
 * off-screen images of Silent Scope EX. The stride of the displayed buffer is
 * the one at the swap, and not the current one, that can be of an off-screen
 * target, like in Xtrial Racing.
 * The odd widths written in the video dimensions register of the Voodoo 1 and 2
 * are incremented, as the register holds the width minus 1, else the last column
 * of the Midway and Atari games is lost, with a screen of 511, 399 or 639
 * columns. The even ones are used as they are, as the Konami games write the full
 * width. In Virtual Pool the added column is black, like the last row, because the
 * game limits its drawing to 511x383.
 * With the OpenGL rendering, the triangles, the fills, the LFB writes and the
 * copies of the 2D engine of the first board are drawn by the graphics card
 * (voodoogl.c), with the same registers and timing of the software rendering,
 * that is still used when the game reads the frame buffer.
 */

#ifndef EXPAND_RASTERIZERS
#define EXPAND_RASTERIZERS

#include "driver.h"
#include "osdepend.h"
#include "profiler.h"
#include "voodoo.h"
#include "polylgcy.h"
#include "voodsimd.h"
#include "vooddefs.h"
#include "osdgl.h"
#include "voodoogl.h"
#include <math.h>

#define DEBUG_DEPTH (0)
#define DEBUG_LOD (0)

#define LOG_VBLANK_SWAP (0)
#define LOG_FIFO (0)
#define LOG_FIFO_VERBOSE (0)
#define LOG_REGISTERS (0)
#define LOG_LFB (0)
#define LOG_TEXTURE_RAM (0)
#define LOG_RASTERIZERS (0)
#define LOG_CMDFIFO (0)
#define LOG_CMDFIFO_VERBOSE (0)

#define MODIFY_PIXEL(VV)

static voodoo_state* voodoo[MAX_VOODOO];

/* the driver composes the screen, so the video dimensions don't change the visible area */
static int voodoo_fixed_screen[MAX_VOODOO];

/* fast reciprocal+log2 lookup */
UINT32 reciplog[(2 << RECIPLOG_LOOKUP_BITS) + 2];

static void init_fbi(voodoo_state* v, fbi_state* f, void* memory, int fbmem);
static void init_tmu_shared(tmu_shared_state* s);
static void init_tmu(voodoo_state* v, tmu_state* t, int type, voodoo_reg* reg, void* memory, int tmem);
static void soft_reset(voodoo_state* v);
static void check_stalled_cpu(voodoo_state* v, mame_time current_time);
static void flush_fifos(voodoo_state* v, mame_time current_time);
static void stall_cpu_callback(void* param);
static void stall_cpu(voodoo_state* v, int state, mame_time current_time);
static void vblank_callback(void* param);
static INT32 register_w(voodoo_state* v, offs_t offset, UINT32 data);
static INT32 lfb_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask, int forcefront);
static INT32 texture_w(voodoo_state* v, offs_t offset, UINT32 data);
static void voodoo_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask);
static UINT32 voodoo_r(voodoo_state* v, offs_t offset);
static void banshee_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask);
static UINT32 banshee_r(voodoo_state* v, offs_t offset, UINT32 mem_mask);
static void banshee_fb_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask);
static UINT32 banshee_fb_r(voodoo_state* v, offs_t offset, UINT32 mem_mask);
static void banshee_io_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask);
static UINT32 banshee_io_r(voodoo_state* v, offs_t offset, UINT32 mem_mask);
static UINT32 banshee_rom_r(voodoo_state* v, offs_t offset, UINT32 mem_mask);
static INT32 banshee_2d_w(voodoo_state* v, offs_t offset, UINT32 data);
static INT32 fastfill(voodoo_state* v);
static INT32 swapbuffer(voodoo_state* v, UINT32 data);
static INT32 begin_triangle(voodoo_state* v);
static INT32 draw_triangle(voodoo_state* v);
static INT32 triangle(voodoo_state* v);
static INT32 setup_and_draw_triangle(voodoo_state* v);
static raster_info* add_rasterizer(voodoo_state* v, const raster_info* cinfo);
static raster_info* find_rasterizer(voodoo_state* v, int texcount);
static void dump_rasterizer_stats(voodoo_state* v);

static void raster_generic_0tmu(void* destbase, INT32 y, const poly_extent* extent, const void* extradata, int threadid);
static void raster_generic_1tmu(void* destbase, INT32 y, const poly_extent* extent, const void* extradata, int threadid);
static void raster_generic_2tmu(void* destbase, INT32 y, const poly_extent* extent, const void* extradata, int threadid);
static poly_draw_scanline_func find_family_rasterizer(const raster_info* info);
static void raster_fastfill(void* destbase, INT32 y, const poly_extent* extent, const void* extradata, int threadid);
static void voodoo_wait(voodoo_state* v);
static void lookup_restore(voodoo_state* v);
static void voodoo_state_save_register(voodoo_state* v);

#define RASTERIZER_ENTRY(fbzcp, alpha, fog, fbz, tex0, tex1) \
	RASTERIZER(fbzcp ## _ ## alpha ## _ ## fog ## _ ## fbz ## _ ## tex0 ## _ ## tex1, (((tex1) != TEXMODE_NONE) ? 2 : ((tex0) != TEXMODE_NONE) ? 1 : 0), fbzcp, fbz, alpha, fog, tex0, tex1)

#include "voodoo.c"

#undef RASTERIZER_ENTRY

#define RASTERIZER_ENTRY(fbzcp, alpha, fog, fbz, tex0, tex1) \
	{ NULL, raster_ ## fbzcp ## _ ## alpha ## _ ## fog ## _ ## fbz ## _ ## tex0 ## _ ## tex1, FALSE, FALSE, 0, 0, fbzcp, alpha, fog, fbz, tex0, tex1 },

static const raster_info predef_raster_table[] =
{
#include "voodoo.c"
	{ 0 }
};

#undef RASTERIZER_ENTRY

int voodoo_start(int which, int type, int fbmem_in_mb, int tmem0_in_mb, int tmem1_in_mb)
{
	void* fbmem, * tmumem[2];
	voodoo_state* v;
	int val;

	/* allocate memory */
	v = auto_malloc(sizeof(*v));
	memset(v, 0, sizeof(*v));
	voodoo[which] = v;

	/* the texture filter changes with options.render_accurate */
	options.render_supported = 1;

	/* create a table of precomputed 1/n and log2(n) values */
	/* n ranges from 1.0000 to 2.0000 */
	for (val = 0; val <= (1 << RECIPLOG_LOOKUP_BITS); val++) {
		UINT32 value = (1 << RECIPLOG_LOOKUP_BITS) + val;
		reciplog[val * 2 + 0] = (1 << (RECIPLOG_LOOKUP_PREC + RECIPLOG_LOOKUP_BITS)) / value;
		reciplog[val * 2 + 1] = (UINT32)(LOGB2((double)value / (double)(1 << RECIPLOG_LOOKUP_BITS)) * (double)(1 << RECIPLOG_LOOKUP_PREC));
	}

	/* configure type-specific values */
	switch (type) {
	case VOODOO_1 :
		v->freq = 50000000;
		v->regaccess = voodoo_register_access;
		v->regnames = voodoo_reg_name;
		v->alt_regmap = 0;
		v->fbi.lfb_stride = 10;
		break;

	case VOODOO_2 :
		v->freq = 90000000;
		v->regaccess = voodoo2_register_access;
		v->regnames = voodoo_reg_name;
		v->alt_regmap = 0;
		v->fbi.lfb_stride = 10;
		break;

	case VOODOO_BANSHEE :
		v->freq = 90000000;
		v->regaccess = banshee_register_access;
		v->regnames = banshee_reg_name;
		v->alt_regmap = 1;
		v->fbi.lfb_stride = 11;
		break;

	case VOODOO_3 :
		v->freq = 132000000;
		v->regaccess = banshee_register_access;
		v->regnames = banshee_reg_name;
		v->alt_regmap = 1;
		v->fbi.lfb_stride = 11;
		break;

	default :
		fatalerror("Unsupported voodoo card in voodoo_start!");
		break;
	}

	/* set the type, and initialize the chip mask */
	v->index = which;
	voodoo_fixed_screen[which] = 0;
	v->type = type;
	v->chipmask = 0x01;
	v->subseconds_per_cycle = MAX_SUBSECONDS / v->freq;
	v->trigger = 51324 + which;

	/* allocate the triangle queue and a statistics block for each rendering thread */
	v->poly = poly_alloc(4096, sizeof(poly_extra_data), POLYFLAG_ASYNC);
	v->lookup_pool = auto_malloc(sizeof(*v->lookup_pool) * LOOKUP_POOL_SIZE);

	/* build the rasterizer table */
#ifndef VOODOO_DRC
	{
		const raster_info* info;
		for (info = predef_raster_table; info->callback; info++)
			add_rasterizer(v, info);
	}
#endif

	/* set up the PCI FIFO */
	v->pci.fifo.base = v->pci.fifo_mem;
	v->pci.fifo.size = 64 * 2;
	v->pci.fifo.in = v->pci.fifo.out = 0;
	v->pci.stall_state = NOT_STALLED;
	v->pci.continue_timer = timer_alloc_ptr(stall_cpu_callback, v);

	/* allocate memory */
	if (type <= VOODOO_2) {
		/* separate FB/TMU memory */
		fbmem = auto_malloc(fbmem_in_mb << 20);
		tmumem[0] = auto_malloc(tmem0_in_mb << 20);
		tmumem[1] = tmem1_in_mb ? auto_malloc(tmem1_in_mb << 20) : NULL;
	} else {
		/* shared memory */
		tmumem[0] = tmumem[1] = fbmem = auto_malloc(fbmem_in_mb << 20);
	}

	/* set up frame buffer */
	init_fbi(v, &v->fbi, fbmem, fbmem_in_mb << 20);

	/* build shared TMU tables */
	init_tmu_shared(&v->tmushare);

	/* set up the TMUs */
	init_tmu(v, &v->tmu[0], type, &v->reg[0x100], tmumem[0], tmem0_in_mb << 20);
	v->chipmask |= 0x02;
	if (tmem1_in_mb) {
		init_tmu(v, &v->tmu[1], type, &v->reg[0x200], tmumem[1], tmem1_in_mb << 20);
		v->chipmask |= 0x04;
	}

	/* initialize some registers */
	memset(v->reg, 0, sizeof(v->reg));
	v->pci.init_enable = 0;
	v->reg[fbiInit0].u = (1 << 4) | (0x10 << 6);
	v->reg[fbiInit1].u = (1 << 1) | (1 << 8) | (1 << 12) | (2 << 20);
	v->reg[fbiInit2].u = (1 << 6) | (0x100 << 23);
	v->reg[fbiInit3].u = (2 << 13) | (0xf << 17);
	v->reg[fbiInit4].u = (1 << 0);

	/* initialize banshee registers */
	memset(v->banshee.io, 0, sizeof(v->banshee.io));
	v->banshee.io[io_pciInit0] = 0x01800040;
	v->banshee.io[io_sipMonitor] = 0x40000000;
	v->banshee.io[io_lfbMemoryConfig] = 0x000a2200;
	if (type >= VOODOO_BANSHEE) {
		v->fbi.lfb_base = (0x000a2200 & 0x1fff) << 10;
		v->fbi.lfb_stride = ((0x000a2200 >> 13) & 7) + 9;
	}
	v->banshee.io[io_dramInit0] = 0x00579d29;
	if (fbmem_in_mb == 16)
		v->banshee.io[io_dramInit0] |= 0x0c000000;
	else
		v->banshee.io[io_dramInit0] |= 0x08000000;
	v->banshee.io[io_dramInit1] = 0x00f02200;
	v->banshee.io[io_tmuGbeInit] = 0x00000bfb;

	/* do a soft reset to reset everything else */
	soft_reset(v);

	voodoo_state_save_register(v);

	if (which == 0 && osd_gl_is_active())
		voodoo_gl_start(v, tmem0_in_mb << 20, tmem1_in_mb << 20);
	return 0;
}

void voodoo_update(int which, mame_bitmap* bitmap, const rectangle* cliprect)
{
	voodoo_update_monitor(which, bitmap, cliprect, 0, cliprect->min_y, 0);
}

/**
 * Update the image without showing the front buffer
 *
 * It's for the games with more monitors, when the one shown on the screen doesn't
 * change. Return 1 if OpenGL keeps showing the previous image.
 */
int voodoo_update_skip(int which)
{
	voodoo_state* v = voodoo[which];

	if (!v->gl_active)
		return 0;
	voodoo_gl_publish(v);
	return 1;
}

/**
 * Update an area of the front buffer
 *
 * With OpenGL it's shown in the specified position of the screen, and the return value
 * is 1. In software it's drawn in the bitmap at the same coordinates, ignoring the
 * position.
 */
static int voodoo_update_area(int which, mame_bitmap* bitmap, const rectangle* cliprect, const rectangle* position, int monitor, int flip)
{
	voodoo_state* v = voodoo[which];
	int drawbuf;
	int statskey;
	int rowpixels;
	int x, y;

	if (v->gl_present) {
		if (!v->gl_active && voodoo_gl_is_ready(v)) {
			/* continue from the images drawn in software */
			voodoo_wait(v);
			voodoo_gl_resume(v);
		}
		if (v->gl_active) {
			voodoo_gl_display(v, cliprect, position, monitor, flip);
			return 1;
		}
		osd_gl_layer_write(cliprect->min_y, cliprect->max_y);
	}

	/*
	 * The front buffer was drawn before the last swap, so only that rendering
	 * is waited, and the rendering of the next frame continues. A drawing to
	 * the front buffer after the swap needs all the queued rendering.
	 */
	if (v->front_drawn)
		voodoo_wait(v);
	else
		poly_wait_fence(v->poly, v->swap_fence);
	drawbuf = v->fbi.frontbuf;

	/* if we are blank, just fill with black */
	if (v->type <= VOODOO_2 && FBIINIT1_SOFTWARE_BLANK(v->reg[fbiInit1].u)) {
		fillbitmap(bitmap, 0, cliprect);
		return 0;
	}

	/* if the CLUT is dirty, recompute the pens array */
	if (v->fbi.clut_dirty) {
		UINT8 rtable[32], gtable[64], btable[32];

		/* Voodoo/Voodoo-2 have an internal 33-entry CLUT */
		if (v->type <= VOODOO_2) {
			/* kludge: some of the Midway games write 0 to the last entry when they obviously mean FF */
			if ((v->fbi.clut[32] & 0xffffff) == 0 && (v->fbi.clut[31] & 0xffffff) != 0)
				v->fbi.clut[32] = 0x20ffffff;

			/* compute the R/G/B pens first */
			for (x = 0; x < 32; x++) {
				/* treat X as a 5-bit value, scale up to 8 bits, and linear interpolate for red/blue */
				y = (x << 3) | (x >> 2);
				rtable[x] = (RGB_RED(v->fbi.clut[y >> 3]) * (8 - (y & 7)) + RGB_RED(v->fbi.clut[(y >> 3) + 1]) * (y & 7)) >> 3;
				btable[x] = (RGB_BLUE(v->fbi.clut[y >> 3]) * (8 - (y & 7)) + RGB_BLUE(v->fbi.clut[(y >> 3) + 1]) * (y & 7)) >> 3;

				/* treat X as a 6-bit value with LSB=0, scale up to 8 bits, and linear interpolate */
				y = (x * 2) + 0;
				y = (y << 2) | (y >> 4);
				gtable[x * 2 + 0] = (RGB_GREEN(v->fbi.clut[y >> 3]) * (8 - (y & 7)) + RGB_GREEN(v->fbi.clut[(y >> 3) + 1]) * (y & 7)) >> 3;

				/* treat X as a 6-bit value with LSB=1, scale up to 8 bits, and linear interpolate */
				y = (x * 2) + 1;
				y = (y << 2) | (y >> 4);
				gtable[x * 2 + 1] = (RGB_GREEN(v->fbi.clut[y >> 3]) * (8 - (y & 7)) + RGB_GREEN(v->fbi.clut[(y >> 3) + 1]) * (y & 7)) >> 3;
			}
		}
		/* Banshee and later have a 512-entry CLUT that can be bypassed */
		else {
			int which = (v->banshee.io[io_vidProcCfg] >> 13) & 1;
			int bypass = (v->banshee.io[io_vidProcCfg] >> 11) & 1;

			/* compute R/G/B pens first */
			for (x = 0; x < 32; x++) {
				/* treat X as a 5-bit value, scale up to 8 bits */
				y = (x << 3) | (x >> 2);
				rtable[x] = bypass ? y : RGB_RED(v->fbi.clut[which * 256 + y]);
				btable[x] = bypass ? y : RGB_BLUE(v->fbi.clut[which * 256 + y]);

				/* treat X as a 6-bit value with LSB=0, scale up to 8 bits */
				y = (x * 2) + 0;
				y = (y << 2) | (y >> 4);
				gtable[x * 2 + 0] = bypass ? y : RGB_GREEN(v->fbi.clut[which * 256 + y]);

				/* treat X as a 6-bit value with LSB=1, scale up to 8 bits, and linear interpolate */
				y = (x * 2) + 1;
				y = (y << 2) | (y >> 4);
				gtable[x * 2 + 1] = bypass ? y : RGB_GREEN(v->fbi.clut[which * 256 + y]);
			}
		}

		/* now compute the actual pens array */
		for (x = 0; x < 65536; x++) {
			int r = rtable[(x >> 11) & 0x1f];
			int g = gtable[(x >> 5) & 0x3f];
			int b = btable[x & 0x1f];
			v->fbi.pen[x] = MAKE_RGB(r, g, b);
		}

		/* no longer dirty */
		v->fbi.clut_dirty = FALSE;
	}

	/* debugging! */
	if (code_pressed(KEYCODE_L))
		drawbuf = v->fbi.backbuf;

	/*
	 * The Banshee has the stride of the displayed image separate from the one
	 * of the render target, that may be a texture while the image is updated.
	 */
	rowpixels = v->fbi.rowpixels;
	if (v->type >= VOODOO_BANSHEE && v->overlay_stride)
		rowpixels = (v->banshee.io[io_vidProcCfg] & (1 << 25)) ? (v->overlay_stride & 0x7f) << 6 : v->overlay_stride >> 1;

	/* copy from the current front buffer */
	for (y = cliprect->min_y; y <= cliprect->max_y; y++) {
		UINT16* src = v->fbi.rgb[drawbuf] + y * rowpixels;
		UINT32* dst = (UINT32*)bitmap->line[y];
		for (x = cliprect->min_x; x <= cliprect->max_x; x++)
			dst[x] = v->fbi.pen[src[x]];
	}

	/* update stats display */
	statskey = (code_pressed(KEYCODE_BACKSLASH) != 0);
	if (statskey && statskey != v->stats.lastkey)
		v->stats.display = !v->stats.display;
	v->stats.lastkey = statskey;

	/* display stats */
	if (v->stats.display)
		ui_draw_text(v->stats.buffer, 0, 0);

	/* update render override */
	v->stats.render_override = code_pressed(KEYCODE_ENTER);
	if (DEBUG_DEPTH && v->stats.render_override) {
		for (y = cliprect->min_y; y <= cliprect->max_y; y++) {
			UINT16* src = v->fbi.aux + y * v->fbi.rowpixels;
			UINT32* dst = (UINT32*)bitmap->line[y];
			for (x = cliprect->min_x; x <= cliprect->max_x; x++)
				dst[x] = ((src[x] << 8) & 0xff0000) | ((src[x] >> 0) & 0xff00) | ((src[x] >> 8) & 0xff);
		}
	}
	return 0;
}

/**
 * Update the image of one of the monitors of a game that alternates them
 *
 * With OpenGL it's shown at the row y of the screen, optionally rotated by 180 degrees,
 * and the return value is 1. In software it's drawn in the bitmap like voodoo_update().
 */
int voodoo_update_monitor(int which, mame_bitmap* bitmap, const rectangle* cliprect, int monitor, int row, int flip)
{
	rectangle position = *cliprect;

	position.min_y = row;
	position.max_y = row + cliprect->max_y - cliprect->min_y;
	return voodoo_update_area(which, bitmap, cliprect, &position, monitor, flip);
}

/**
 * Update the image with an area of the front buffer, enlarged to fill the position
 *
 * It returns 1 if it's shown by OpenGL. In software the area is drawn in the bitmap
 * with its size, and the caller must enlarge it.
 */
int voodoo_update_zoom(int which, mame_bitmap* bitmap, const rectangle* area, const rectangle* position)
{
	return voodoo_update_area(which, bitmap, area, position, 0, 0);
}

void voodoo_reset(int which)
{
	soft_reset(voodoo[which]);
}

int voodoo_get_type(int which)
{
	return voodoo[which]->type;
}

/**
 * Get the stride of the overlay of the Banshee, that is the image shown on the screen
 *
 * It's in units of 128 bytes if the overlay is tiled. It's the one of the front
 * buffer, because the register is written before the swap.
 */
UINT32 voodoo_get_overlay_stride(int which)
{
	return voodoo[which]->overlay_stride;
}

/**
 * Get the address in the frame buffer memory of the image shown on the screen
 */
UINT32 voodoo_get_overlay_address(int which)
{
	const voodoo_state* v = voodoo[which];

	return (UINT8*)v->fbi.rgb[v->fbi.frontbuf] - (UINT8*)v->fbi.ram;
}

int voodoo_is_stalled(int which)
{
	return voodoo[which]->pci.stall_state != NOT_STALLED;
}

void voodoo_set_init_enable(int which, UINT32 newval)
{
	voodoo[which]->pci.init_enable = newval;
	if (LOG_REGISTERS)
		logerror("VOODOO.%d.REG:initEnable write = %08X\n", which, newval);
}

void voodoo_set_vblank_callback(int which, void (*vblank)(int))
{
	voodoo[which]->fbi.vblank_client = vblank;
}

void voodoo_set_pciint_callback(int which, void (*pciint)(int))
{
	voodoo[which]->fbi.pciint_client = pciint;
}

void voodoo_set_stall_callback(int which, void (*stall)(int))
{
	voodoo[which]->pci.stall_callback = stall;
}

void voodoo_set_fixed_screen(int which, int fixed)
{
	voodoo_fixed_screen[which] = fixed;
}

WRITE32_HANDLER(voodoo_0_w)
{
	voodoo_w(voodoo[0], offset, data, mem_mask);
}

WRITE32_HANDLER(voodoo_1_w)
{
	voodoo_w(voodoo[1], offset, data, mem_mask);
}

READ32_HANDLER(voodoo_0_r)
{
	return voodoo_r(voodoo[0], offset);
}

READ32_HANDLER(voodoo_1_r)
{
	return voodoo_r(voodoo[1], offset);
}

WRITE32_HANDLER(banshee_0_w)
{
	banshee_w(voodoo[0], offset, data, mem_mask);
}

WRITE32_HANDLER(banshee_fb_0_w)
{
	banshee_fb_w(voodoo[0], offset, data, mem_mask);
}

WRITE32_HANDLER(banshee_io_0_w)
{
	banshee_io_w(voodoo[0], offset, data, mem_mask);
}

WRITE32_HANDLER(banshee_1_w)
{
	banshee_w(voodoo[1], offset, data, mem_mask);
}

WRITE32_HANDLER(banshee_fb_1_w)
{
	banshee_fb_w(voodoo[1], offset, data, mem_mask);
}

WRITE32_HANDLER(banshee_io_1_w)
{
	banshee_io_w(voodoo[1], offset, data, mem_mask);
}

READ32_HANDLER(banshee_0_r)
{
	return banshee_r(voodoo[0], offset, mem_mask);
}

READ32_HANDLER(banshee_fb_0_r)
{
	return banshee_fb_r(voodoo[0], offset, mem_mask);
}

READ32_HANDLER(banshee_io_0_r)
{
	return banshee_io_r(voodoo[0], offset, mem_mask);
}

READ32_HANDLER(banshee_rom_0_r)
{
	return banshee_rom_r(voodoo[0], offset, mem_mask);
}

READ32_HANDLER(banshee_1_r)
{
	return banshee_r(voodoo[1], offset, mem_mask);
}

READ32_HANDLER(banshee_fb_1_r)
{
	return banshee_fb_r(voodoo[1], offset, mem_mask);
}

READ32_HANDLER(banshee_io_1_r)
{
	return banshee_io_r(voodoo[1], offset, mem_mask);
}

READ32_HANDLER(banshee_rom_1_r)
{
	return banshee_rom_r(voodoo[1], offset, mem_mask);
}

static void init_fbi(voodoo_state* v, fbi_state* f, void* memory, int fbmem)
{
	int pen;

	/* allocate frame buffer RAM and set pointers */
	f->ram = memory;
	f->mask = fbmem - 1;
	f->rgb[0] = f->rgb[1] = f->rgb[2] = f->ram;
	f->aux = f->ram;

	/* default to 0x0 */
	f->frontbuf = 0;
	f->backbuf = 1;
	f->width = 512;
	f->height = 384;

	/* init the pens */
	for (pen = 0; pen < 65536; pen++) {
		int r = (pen >> 11) & 0x1f;
		int g = (pen >> 5) & 0x3f;
		int b = pen & 0x1f;
		r = (r << 3) | (r >> 2);
		g = (g << 2) | (g >> 4);
		b = (b << 3) | (b >> 2);
		f->pen[pen] = MAKE_RGB(r, g, b);
	}

	/* allocate a VBLANK timer */
	f->vblank_timer = timer_alloc_ptr(vblank_callback, v);
	f->vblank = FALSE;

	/* initialize the memory FIFO */
	f->fifo.base = f->ram;
	f->fifo.size = f->fifo.in = f->fifo.out = 0;

	/* set the fog delta mask */
	f->fogdelta_mask = (v->type < VOODOO_2) ? 0xff : 0xfc;
}

static void init_tmu_shared(tmu_shared_state* s)
{
	int val;

	/* build static 8-bit texel tables */
	for (val = 0; val < 256; val++) {
		int r, g, b, a;

		/* 8-bit RGB (3-3-2) */
		EXTRACT_332_TO_888(val, r, g, b);
		s->rgb332[val] = MAKE_ARGB(0xff, r, g, b);

		/* 8-bit alpha */
		s->alpha8[val] = MAKE_ARGB(val, val, val, val);

		/* 8-bit intensity */
		s->int8[val] = MAKE_ARGB(0xff, val, val, val);

		/* 8-bit alpha, intensity */
		a = ((val >> 0) & 0xf0) | ((val >> 4) & 0x0f);
		r = ((val << 4) & 0xf0) | ((val << 0) & 0x0f);
		s->ai44[val] = MAKE_ARGB(a, r, r, r);
	}

	/* build static 16-bit texel tables */
	for (val = 0; val < 65536; val++) {
		int r, g, b, a;

		/* table 10 = 16-bit RGB (5-6-5) */
		EXTRACT_565_TO_888(val, r, g, b);
		s->rgb565[val] = MAKE_ARGB(0xff, r, g, b);

		/* table 11 = 16 ARGB (1-5-5-5) */
		EXTRACT_1555_TO_8888(val, a, r, g, b);
		s->argb1555[val] = MAKE_ARGB(a, r, g, b);

		/* table 12 = 16-bit ARGB (4-4-4-4) */
		EXTRACT_4444_TO_8888(val, a, r, g, b);
		s->argb4444[val] = MAKE_ARGB(a, r, g, b);
	}
}

static void init_tmu(voodoo_state* v, tmu_state* t, int type, voodoo_reg* reg, void* memory, int tmem)
{
	/* allocate texture RAM */
	t->ram = memory;
	t->mask = tmem - 1;
	for (t->region_shift = 0; ((UINT32)tmem >> t->region_shift) > 64; t->region_shift++)
		;

	/* the lookup tables start in their own storage */
	t->ncc[0].texel = t->ncc[0].texel_own;
	t->ncc[1].texel = t->ncc[1].texel_own;
	t->palette = t->palette_own;
	t->palettea = t->palettea_own;
	t->reg = reg;
	t->regdirty = TRUE;
	t->bilinear_mask = (type >= VOODOO_2) ? 0xff : 0xf0;
	t->point_sampling = !options.render_accurate;
	t->footprint = type >= VOODOO_BANSHEE;

	/* mark the NCC tables dirty and configure their registers */
	t->ncc[0].dirty = t->ncc[1].dirty = TRUE;
	t->ncc[0].reg = &t->reg[nccTable + 0];
	t->ncc[1].reg = &t->reg[nccTable + 12];

	/* create pointers to all the tables */
	t->texel[0] = v->tmushare.rgb332;
	t->texel[1] = t->ncc[0].texel;
	t->texel[2] = v->tmushare.alpha8;
	t->texel[3] = v->tmushare.int8;
	t->texel[4] = v->tmushare.ai44;
	t->texel[5] = t->palette;
	t->texel[6] = (type >= VOODOO_2) ? t->palettea : NULL;
	t->texel[7] = NULL;
	t->texel[8] = v->tmushare.rgb332;
	t->texel[9] = t->ncc[0].texel;
	t->texel[10] = v->tmushare.rgb565;
	t->texel[11] = v->tmushare.argb1555;
	t->texel[12] = v->tmushare.argb4444;
	t->texel[13] = v->tmushare.int8;
	t->texel[14] = t->palette;
	t->texel[15] = NULL;
	t->lookup = t->texel[0];

	/* attach the palette to NCC table 0 */
	t->ncc[0].palette = t->palette;
	if (type >= VOODOO_2)
		t->ncc[0].palettea = t->palettea;

	/* set up texture address calculations */
	if (type <= VOODOO_2) {
		t->texaddr_mask = 0x0fffff;
		t->texaddr_shift = 3;
	} else {
		t->texaddr_mask = 0xfffff0;
		t->texaddr_shift = 0;
	}
}

/**
 * Render all the queued triangles and fast fills, and add the per-thread
 * statistics to the registers. Must be called before any access that reads
 * the rendered pixels or the statistics, and before any change of data that
 * the queued triangles reference instead of copying (see poly_extra_data).
 */
static void voodoo_wait(voodoo_state* v)
{
	int i;

	/* fast path for the frequent accesses with nothing queued */
	if (!v->pending)
		return;
	v->pending = FALSE;

	poly_wait(v->poly, "voodoo");

	/* the lookup tables and the texture memory are no longer referenced */
	for (i = 0; i < MAX_TMU; ++i)
		if (v->chipmask & (2 << i)) {
			tmu_state* t = &v->tmu[i];
			t->ncc[0].shared = t->ncc[1].shared = FALSE;
			t->palette_shared = t->palettea_shared = FALSE;
			t->texpending = 0;
		}
	if (v->lookup_pool_next != 0)
		lookup_restore(v);
	for (i = 0; i < MAX_TARGET; ++i)
		v->target[i].pending = v->target[i].sampled = FALSE;
}

/**
 * Get the clip window as rows of the frame buffer
 *
 * The Banshee and the Voodoo 3 compare the window with the Y of the vertices, before
 * moving the origin at the bottom. It matters when the window isn't in the center of
 * the screen, like for the display in the rifle of Silent Scope EX.
 */
UINT32 voodoo_get_clip_rows(const voodoo_state* v)
{
	UINT32 clip = v->reg[clipLowYHighY].u;
	int top, bottom;

	if (v->type < VOODOO_BANSHEE || !FBZMODE_Y_ORIGIN(v->reg[fbzMode].u))
		return clip;
	top = (int)v->fbi.yorigin + 1 - (int)(clip & 0x3ff);
	bottom = (int)v->fbi.yorigin + 1 - (int)((clip >> 16) & 0x3ff);
	top = MAX(top, 0);
	bottom = MIN(MAX(bottom, 0), 0x3ff);
	return (top << 16) | bottom;
}

/**
 * Sample the registers read by the pixel pipeline
 */
INLINE void setup_extra_regs(voodoo_state* v, poly_extra_data* extra)
{
	extra->state = v;
	extra->fbzcp = v->reg[fbzColorPath].u;
	extra->fbzmode = v->reg[fbzMode].u;
	extra->alphamode = v->reg[alphaMode].u;
	extra->fogmode = v->reg[fogMode].u;
	extra->reg_color0 = v->reg[color0].u;
	extra->reg_color1 = v->reg[color1].u;
	extra->chromakey = v->reg[chromaKey].u;
	extra->chromarange = v->reg[chromaRange].u;
	extra->fogcolor = v->reg[fogColor].u;
	extra->zacolor = v->reg[zaColor].u;
	extra->clipleftright = v->reg[clipLeftRight].u;
	extra->cliplowyhighy = voodoo_get_clip_rows(v);
	extra->reg_stipple = v->reg[stipple].u;
	extra->aux = v->fbi.aux;
	extra->rowpixels = v->fbi.rowpixels;
	extra->yorigin = v->fbi.yorigin;
}

/**
 * Sample the parameters read by the texture pipeline
 */
INLINE void setup_extra_tmu(tmu_raster* r, const tmu_state* t, UINT32 eff_tex_mode)
{
	r->ram = t->ram;
	r->mask = t->mask;
	r->lodmin = t->lodmin;
	r->lodmax = t->lodmax;
	r->lodbias = t->lodbias;
	r->lodmask = t->lodmask;
	/*
	 * With the limits in the same level, and the same filter for the magnification
	 * and the minification, the LOD changes only the blending of the trilinear
	 * filter, that the identity equation doesn't have.
	 */
	if ((t->lodmin >> 8) == (t->lodmax >> 8)
		&& (t->point_sampling || TEXMODE_MAGNIFICATION_FILTER(eff_tex_mode) == TEXMODE_MINIFICATION_FILTER(eff_tex_mode))
		&& (eff_tex_mode & TEXMODE_EQUATION_MASK) == TEXMODE_EQUATION_IDENTITY)
		r->lodmax = r->lodmin;
	r->footprint = t->footprint && r->lodmin != r->lodmax;
	memcpy(r->lodoffset, t->lodoffset, sizeof(r->lodoffset));
	r->lodbase = t->lodbase;
	r->detailmax = t->detailmax;
	r->detailbias = t->detailbias;
	r->detailscale = t->detailscale;
	r->wmask = t->wmask;
	r->hmask = t->hmask;
	r->bilinear_mask = t->bilinear_mask;
	r->point_sampling = t->point_sampling;
	r->texmode = eff_tex_mode;
	r->lookup = t->lookup;
	r->starts = t->starts;
	r->startt = t->startt;
	r->startw = t->startw;
	r->dsdx = t->dsdx;
	r->dtdx = t->dtdx;
	r->dwdx = t->dwdx;
	r->dsdy = t->dsdy;
	r->dtdy = t->dtdy;
	r->dwdy = t->dwdy;
}

/**
 * Record what the triangle just queued reads from the TMU: the lookup
 * table, that is moved before changing it, and the texture memory
 * regions, that are waited before writing them. Both are released by
 * voodoo_wait().
 */
INLINE void capture_tmu(tmu_state* t)
{
	if (t->lookup == t->ncc[0].texel)
		t->ncc[0].shared = TRUE;
	else if (t->lookup == t->ncc[1].texel)
		t->ncc[1].shared = TRUE;
	else if (t->lookup == t->palette)
		t->palette_shared = TRUE;
	else if (t->lookup == t->palettea)
		t->palettea_shared = TRUE;

	t->texpending |= t->texfoot_bits;
}

INLINE int texture_pending(const tmu_state* t, UINT32 addr)
{
	return (t->texpending >> ((addr & t->mask) >> t->region_shift)) & 1;
}

/**
 * Check if one of the LODs of the current texture is inside a memory range
 */
static int texture_overlaps(const tmu_state* t, UINT32 start, UINT32 end)
{
	int lod;

	for (lod = t->lodfirst; lod <= t->lodlast; ++lod)
		if (((t->lodmask >> lod) & 1) && t->lodoffset[lod] < end && t->lodoffset[lod] + t->lodsize[lod] > start)
			return TRUE;

	return FALSE;
}

/**
 * Wait for the queued rendering of the memory read by a texture.
 *
 * The scanlines of the queue are rendered in parallel, so a triangle can't
 * read as texture what another one in the same queue draws. It's needed only
 * for the Banshee and later, where all the memory is shared.
 */
static void texture_wait(voodoo_state* v, const tmu_state* t)
{
	int i;

	for (i = 0; i < MAX_TARGET; ++i)
		if (v->target[i].pending && texture_overlaps(t, v->target[i].start, v->target[i].end)) {
			voodoo_wait(v);
			break;
		}
}

/**
 * Record the buffers read by a texture. Must be called after all the waits,
 * as they clear the flags. Return if the texture is also the buffer to draw.
 */
static int texture_sample(voodoo_state* v, const tmu_state* t)
{
	int feedback = FALSE;
	int i;

	for (i = 0; i < MAX_TARGET; ++i)
		if (v->target[i].end != 0 && texture_overlaps(t, v->target[i].start, v->target[i].end)) {
			v->target[i].sampled = TRUE;
			/* the others were waited by texture_wait() */
			if (v->target[i].pending)
				feedback = TRUE;
		}

	return feedback;
}

/**
 * Check if the queued triangles read as texture a memory range, also when it
 * wasn't yet known as a buffer
 */
static int range_pending(const voodoo_state* v, UINT32 start, UINT32 end)
{
	UINT64 bits = v->tmu[0].texpending | v->tmu[1].texpending;
	UINT32 region;

	for (region = start >> v->tmu[0].region_shift; region <= (end - 1) >> v->tmu[0].region_shift; ++region)
		if ((bits >> (region & 63)) & 1)
			return TRUE;

	return FALSE;
}

/**
 * Record a buffer to draw, and wait for the queued triangles that read it as
 * texture, or that draw in the same memory with another layout. Return its
 * slot, that is never the one to keep.
 */
static int target_wait(voodoo_state* v, const UINT16* buffer, UINT32 rows, int keep)
{
	UINT32 start = (UINT8*)buffer - (UINT8*)v->fbi.ram;
	UINT32 end = start + rows * v->fbi.rowpixels * 2;
	int i;

	for (i = 0; i < MAX_TARGET; ++i)
		if (v->target[i].start == start && v->target[i].end != 0)
			break;

	if (i == MAX_TARGET) {
		/* replace the oldest one */
		if (v->target_next == keep)
			v->target_next = (v->target_next + 1) % MAX_TARGET;
		i = v->target_next;
		v->target_next = (v->target_next + 1) % MAX_TARGET;
		if (v->target[i].pending || v->target[i].sampled)
			voodoo_wait(v);
		v->target[i].start = start;
		v->target[i].end = 0;
	} else if (v->target[i].sampled || (v->target[i].pending && (v->target[i].end < end || v->target[i].rowpixels != v->fbi.rowpixels)))
		voodoo_wait(v);

	if (v->target[i].end < end) {
		if (range_pending(v, MAX(start, v->target[i].end), end))
			voodoo_wait(v);
		v->target[i].end = end;
	}
	v->target[i].rowpixels = v->fbi.rowpixels;

	/*
	 * The games put buffers of different size in the same memory, mainly for the
	 * depth, as they clear it before each use. The parallel rendering keeps the
	 * order only for the same row, so a row of a buffer can overwrite a different
	 * row of the other one still to draw. A pending buffer was already checked.
	 */
	if (!v->target[i].pending) {
		int j;
		for (j = 0; j < MAX_TARGET; ++j)
			if (v->target[j].pending && v->target[j].start < v->target[i].end && v->target[j].end > start) {
				voodoo_wait(v);
				break;
			}
	}

	return i;
}

/**
 * Order the next queued rendering with the use of its buffers as textures.
 * Must be called just before queuing it.
 */
static void banshee_target_wait(voodoo_state* v, const UINT16* drawbuf)
{
	UINT32 rows = voodoo_get_clip_rows(v) & 0x3ff;
	int color = -1;
	int aux = -1;

	if (drawbuf)
		color = target_wait(v, drawbuf, rows, -1);
	/* also the depth only read must not change before the rendering */
	if (v->fbi.aux && (FBZMODE_AUX_BUFFER_MASK(v->reg[fbzMode].u) || FBZMODE_ENABLE_DEPTHBUF(v->reg[fbzMode].u)))
		aux = target_wait(v, v->fbi.aux, rows, color);

	/* set the flags at the end, as any wait clears all of them */
	if (color >= 0)
		v->target[color].pending = TRUE;
	if (aux >= 0)
		v->target[aux].pending = TRUE;
}

/**
 * Point the lookups of the TMU to the current tables
 */
static void update_tmu_lookup(tmu_state* t)
{
	t->texel[1] = t->texel[9] = t->ncc[TEXMODE_NCC_TABLE_SELECT(t->reg[textureMode].u)].texel;
	t->texel[5] = t->texel[14] = t->palette;
	if (t->texel[6])
		t->texel[6] = t->palettea;
	t->ncc[0].palette = t->palette;
	if (t->ncc[0].palettea)
		t->ncc[0].palettea = t->palettea;
	t->lookup = t->texel[TEXMODE_FORMAT(t->reg[textureMode].u)];
}

/**
 * Move a lookup table referenced by the queued triangles to a new storage
 * before changing it, so the queued triangles keep reading the previous
 * content. When the pool is exhausted, wait for the queue instead.
 */
static void unshare_lookup(voodoo_state* v, rgb_t** table, UINT8* shared, int copy)
{
	rgb_t* fresh;

	if (v->lookup_pool_next == LOOKUP_POOL_SIZE) {
		/* the wait also returns the tables to their own storage */
		voodoo_wait(v);
		return;
	}

	fresh = v->lookup_pool[v->lookup_pool_next++];
	if (copy)
		memcpy(fresh, *table, sizeof(v->lookup_pool[0]));
	*table = fresh;
	*shared = FALSE;
}

/**
 * Return the lookup tables to their own storage, with the queue empty
 */
static void lookup_restore(voodoo_state* v)
{
	int i, n;

	for (i = 0; i < MAX_TMU; ++i)
		if (v->chipmask & (2 << i)) {
			tmu_state* t = &v->tmu[i];

			for (n = 0; n < 2; ++n)
				if (t->ncc[n].texel != t->ncc[n].texel_own) {
					memcpy(t->ncc[n].texel_own, t->ncc[n].texel, sizeof(t->ncc[n].texel_own));
					t->ncc[n].texel = t->ncc[n].texel_own;
				}
			if (t->palette != t->palette_own) {
				memcpy(t->palette_own, t->palette, sizeof(t->palette_own));
				t->palette = t->palette_own;
			}
			if (t->palettea != t->palettea_own) {
				memcpy(t->palettea_own, t->palettea, sizeof(t->palettea_own));
				t->palettea = t->palettea_own;
			}
			update_tmu_lookup(t);
		}

	v->lookup_pool_next = 0;
}

/**
 * The palette entries are written in place by ncc_table_write()
 */
static void unshare_palette(voodoo_state* v, tmu_state* t, offs_t regnum, UINT32 data)
{
	if (regnum < 4 || !(data & 0x80000000) || !t->ncc[0].palette)
		return;

	if (t->palette_shared)
		unshare_lookup(v, &t->palette, &t->palette_shared, TRUE);
	if (t->palettea_shared)
		unshare_lookup(v, &t->palettea, &t->palettea_shared, TRUE);
	update_tmu_lookup(t);
}

static void swap_buffers(voodoo_state* v)
{
	int count;

	if (LOG_VBLANK_SWAP) logerror("--- swap_buffers @ %d\n", cpu_getscanline());

	/* force a partial update */
	if (!v->gl_active) {
		/*
		 * With OpenGL the video thread uses directly the bitmap of the previous
		 * frame, clearing it at the end, and the published rendering state. Only
		 * updatescreen() waits for it, and this update is outside of it.
		 */
		if (v->gl_present)
			osd_game_bitmap_wait();
		force_partial_update(cpu_getscanline());
	}

	/* keep a history of swap intervals */
	count = v->fbi.vblank_count;
	if (count > 15)
		count = 15;
	v->reg[fbiSwapHistory].u = (v->reg[fbiSwapHistory].u << 4) | count;

	/* rotate the buffers */
	if (v->type <= VOODOO_2) {
		if (v->type < VOODOO_2 || !v->fbi.vblank_dont_swap) {
			if (v->fbi.rgb[2] == NULL) {
				v->fbi.frontbuf = 1 - v->fbi.frontbuf;
				v->fbi.backbuf = 1 - v->fbi.frontbuf;
			} else {
				v->fbi.frontbuf = (v->fbi.frontbuf + 1) % 3;
				v->fbi.backbuf = (v->fbi.frontbuf + 1) % 3;
			}
		}
	} else {
		v->fbi.rgb[0] = (UINT16*)((UINT8*)v->fbi.ram + (v->reg[leftOverlayBuf].u & v->fbi.mask & ~0x0f));
		v->fbi.rgbmax[0] = (UINT16*)((UINT8*)v->fbi.ram + v->fbi.mask + 1) - v->fbi.rgb[0];
		v->overlay_stride = (v->banshee.io[io_vidDesktopOverlayStride] >> 16) & 0x7fff;
	}

	if (v->gl_active)
		voodoo_gl_swap(v);

	/* decrement the pending count and reset our state */
	if (v->fbi.swaps_pending)
		v->fbi.swaps_pending--;
	v->fbi.vblank_count = 0;
	v->fbi.vblank_swap_pending = FALSE;

	/*
	 * Take the rendering mode selected by misc_render software for the next
	 * frame. The queued triangles keep the mode sampled by setup_extra_tmu(),
	 * so changing it here doesn't need to wait for the rendering.
	 */
	v->tmu[0].point_sampling = v->tmu[1].point_sampling = !options.render_accurate;

	/*
	 * The swapped buffer is going to be displayed, start its rendering. The
	 * partial update above displayed the previous front buffer, so it waited
	 * only for the previous fence.
	 */
	v->swap_fence = poly_fence(v->poly);
	v->front_drawn = FALSE;

	/* reset the last_op_time to now and start processing the next command */
	if (v->pci.op_pending) {
		v->pci.op_end_time = mame_timer_get_time();
		flush_fifos(v, v->pci.op_end_time);
	}

	/* we may be able to unstall now */
	if (v->pci.stall_state != NOT_STALLED)
		check_stalled_cpu(v, mame_timer_get_time());

	/* periodically log rasterizer info */
	v->stats.swaps++;
	if (LOG_RASTERIZERS && v->stats.swaps % 100 == 0)
		dump_rasterizer_stats(v);

	/* update the statistics (debug) */
	if (v->stats.display) {
		int screen_area = (Machine->visible_area.max_x - Machine->visible_area.min_x + 1) * (Machine->visible_area.max_y - Machine->visible_area.min_y + 1);
		int pixelcount = v->stats.total_pixels_out;
		char* statsptr = v->stats.buffer;
		int i;

		statsptr += sprintf(statsptr, "Swap:%6d\n", v->stats.swaps);
		statsptr += sprintf(statsptr, "Hist:%08X\n", v->reg[fbiSwapHistory].u);
		statsptr += sprintf(statsptr, "Stal:%6d\n", v->stats.stalls);
		statsptr += sprintf(statsptr, "Rend:%6d%%\n", pixelcount * 100 / screen_area);
		statsptr += sprintf(statsptr, "Poly:%6d\n", v->stats.total_triangles);
		statsptr += sprintf(statsptr, "PxIn:%6d\n", v->stats.total_pixels_in);
		statsptr += sprintf(statsptr, "POut:%6d\n", v->stats.total_pixels_out);
		statsptr += sprintf(statsptr, "Clip:%6d\n", v->stats.total_clipped);
		statsptr += sprintf(statsptr, "Stip:%6d\n", v->stats.total_stippled);
		statsptr += sprintf(statsptr, "Chro:%6d\n", v->stats.total_chroma_fail);
		statsptr += sprintf(statsptr, "ZFun:%6d\n", v->stats.total_zfunc_fail);
		statsptr += sprintf(statsptr, "AFun:%6d\n", v->stats.total_afunc_fail);
		statsptr += sprintf(statsptr, "RegW:%6d\n", v->stats.reg_writes);
		statsptr += sprintf(statsptr, "RegR:%6d\n", v->stats.reg_reads);
		statsptr += sprintf(statsptr, "LFBW:%6d\n", v->stats.lfb_writes);
		statsptr += sprintf(statsptr, "LFBR:%6d\n", v->stats.lfb_reads);
		statsptr += sprintf(statsptr, "TexW:%6d\n", v->stats.tex_writes);
		statsptr += sprintf(statsptr, "TexM:");
		for (i = 0; i < 16; i++)
			if (v->stats.texture_mode[i])
				*statsptr++ = "0123456789ABCDEF"[i];
		*statsptr = 0;
	}

	/* update statistics */
	v->stats.stalls = 0;
	v->stats.total_triangles = 0;
	v->stats.total_pixels_in = 0;
	v->stats.total_pixels_out = 0;
	v->stats.total_chroma_fail = 0;
	v->stats.total_zfunc_fail = 0;
	v->stats.total_afunc_fail = 0;
	v->stats.total_clipped = 0;
	v->stats.total_stippled = 0;
	v->stats.reg_writes = 0;
	v->stats.reg_reads = 0;
	v->stats.lfb_writes = 0;
	v->stats.lfb_reads = 0;
	v->stats.tex_writes = 0;
	memset(v->stats.texture_mode, 0, sizeof(v->stats.texture_mode));
}

static void vblank_off_callback(void* param)
{
	voodoo_state* v = param;

	if (LOG_VBLANK_SWAP) logerror("--- vblank end\n");

	/* set internal state and call the client */
	v->fbi.vblank = FALSE;
	if (v->fbi.vblank_client)
		(*v->fbi.vblank_client)(FALSE);
	if (v->type >= VOODOO_2 && (v->reg[intrCtrl].u & INTRCTRL_VSYNC_FALLING_ENABLE)) {
		v->reg[intrCtrl].u &= ~INTRCTRL_EXTERNAL_PIN_ACTIVE;
		v->reg[intrCtrl].u |= INTRCTRL_VSYNC_FALLING_GENERATED;
		if (v->fbi.pciint_client)
			(*v->fbi.pciint_client)(TRUE);
	}

	/* go to the end of the next frame */
	timer_adjust_ptr(v->fbi.vblank_timer, cpu_getscanlinetime(Machine->visible_area.max_y + 1), TIME_NEVER);
}

static void vblank_callback(void* param)
{
	voodoo_state* v = param;

	if (LOG_VBLANK_SWAP) logerror("--- vblank start\n");

	/* flush the pipes */
	if (v->pci.op_pending) {
		if (LOG_VBLANK_SWAP) logerror("---- vblank flush begin\n");
		flush_fifos(v, mame_timer_get_time());
		if (LOG_VBLANK_SWAP) logerror("---- vblank flush end\n");
	}

	/* increment the count */
	v->fbi.vblank_count++;
	if (v->fbi.vblank_count > 250)
		v->fbi.vblank_count = 250;
	if (LOG_VBLANK_SWAP) logerror("---- vblank count = %d", v->fbi.vblank_count);
	if (v->fbi.vblank_swap_pending)
		if (LOG_VBLANK_SWAP) logerror(" (target=%d)", v->fbi.vblank_swap);
	if (LOG_VBLANK_SWAP) logerror("\n");

	/* if we're past the swap count, do the swap */
	if (v->fbi.vblank_swap_pending && v->fbi.vblank_count >= v->fbi.vblank_swap)
		swap_buffers(v);

	/* set a timer for the next off state */
	timer_set_ptr(cpu_getscanlinetime(0), v, vblank_off_callback);

	/* set internal state and call the client */
	v->fbi.vblank = TRUE;
	if (v->fbi.vblank_client)
		(*v->fbi.vblank_client)(TRUE);
	if (v->type >= VOODOO_2 && (v->reg[intrCtrl].u & INTRCTRL_VSYNC_RISING_ENABLE)) {
		v->reg[intrCtrl].u &= ~INTRCTRL_EXTERNAL_PIN_ACTIVE;
		v->reg[intrCtrl].u |= INTRCTRL_VSYNC_RISING_GENERATED;
		if (v->fbi.pciint_client)
			(*v->fbi.pciint_client)(TRUE);
	}
}

static void reset_counters(voodoo_state* v)
{
	v->reg[fbiPixelsIn].u = 0;
	v->reg[fbiChromaFail].u = 0;
	v->reg[fbiZfuncFail].u = 0;
	v->reg[fbiAfuncFail].u = 0;
	v->reg[fbiPixelsOut].u = 0;
}

static void soft_reset(voodoo_state* v)
{
	reset_counters(v);
	v->reg[fbiTrianglesOut].u = 0;
	fifo_reset(&v->fbi.fifo);
	fifo_reset(&v->pci.fifo);
	if (v->type >= VOODOO_BANSHEE)
		v->fbi.cmdfifo[1].enable = FALSE;
}

static void recompute_video_memory(voodoo_state* v)
{
	UINT32 buffer_pages = FBIINIT2_VIDEO_BUFFER_OFFSET(v->reg[fbiInit2].u);
	UINT32 fifo_start_page = FBIINIT4_MEMORY_FIFO_START_ROW(v->reg[fbiInit4].u);
	UINT32 fifo_last_page = FBIINIT4_MEMORY_FIFO_STOP_ROW(v->reg[fbiInit4].u);
	UINT32 memory_config;
	int buf;

	/* the queued triangles draw to the current layout */
	voodoo_wait(v);
	if (v->gl_present)
		voodoo_gl_suspend(v);

	/* memory config is determined differently between V1 and V2 */
	memory_config = FBIINIT2_ENABLE_TRIPLE_BUF(v->reg[fbiInit2].u);
	if (v->type == VOODOO_2 && memory_config == 0)
		memory_config = FBIINIT5_BUFFER_ALLOCATION(v->reg[fbiInit5].u);

	/* tiles are 64x16/32; x_tiles specifies how many half-tiles */
	v->fbi.tile_width = (v->type == VOODOO_1) ? 64 : 32;
	v->fbi.tile_height = (v->type == VOODOO_1) ? 16 : 32;
	v->fbi.x_tiles = FBIINIT1_X_VIDEO_TILES(v->reg[fbiInit1].u);
	if (v->type == VOODOO_2) {
		v->fbi.x_tiles = (v->fbi.x_tiles << 1) |
			(FBIINIT1_X_VIDEO_TILES_BIT5(v->reg[fbiInit1].u) << 5) |
			(FBIINIT6_X_VIDEO_TILES_BIT0(v->reg[fbiInit6].u));
	}
	v->fbi.rowpixels = v->fbi.tile_width * v->fbi.x_tiles;

	/* first RGB buffer always starts at 0 */
	v->fbi.rgb[0] = v->fbi.ram;

	/* second RGB buffer starts immediately afterwards */
	v->fbi.rgb[1] = (UINT16*)((UINT8*)v->fbi.ram + buffer_pages * 0x1000);

	/* remaining buffers are based on the config */
	switch (memory_config) {
	case 3 : /* reserved */
		logerror("VOODOO.%d.ERROR:Unexpected memory configuration in recompute_video_memory!\n", v->index);

	case 0 : /* 2 color buffers, 1 aux buffer */
		v->fbi.rgb[2] = NULL;
		v->fbi.aux = (UINT16*)((UINT8*)v->fbi.ram + 2 * buffer_pages * 0x1000);
		break;

	case 1 : /* 3 color buffers, 0 aux buffers */
		v->fbi.rgb[2] = (UINT16*)((UINT8*)v->fbi.ram + 2 * buffer_pages * 0x1000);
		v->fbi.aux = NULL;
		break;

	case 2 : /* 3 color buffers, 1 aux buffers */
		v->fbi.rgb[2] = (UINT16*)((UINT8*)v->fbi.ram + 2 * buffer_pages * 0x1000);
		v->fbi.aux = (UINT16*)((UINT8*)v->fbi.ram + 3 * buffer_pages * 0x1000);
		break;
	}

	/* clamp the RGB buffers to video memory */
	for (buf = 0; buf < 3; buf++) {
		v->fbi.rgbmax[buf] = 0;
		if (v->fbi.rgb[buf]) {
			if ((UINT8*)v->fbi.rgb[buf] > (UINT8*)v->fbi.ram + v->fbi.mask)
				v->fbi.rgb[buf] = (UINT16*)((UINT8*)v->fbi.ram + v->fbi.mask);
			v->fbi.rgbmax[buf] = (UINT16*)((UINT8*)v->fbi.ram + v->fbi.mask + 1) - v->fbi.rgb[buf];
		}
	}

	/* clamp the aux buffer to video memory */
	v->fbi.auxmax = 0;
	if (v->fbi.aux) {
		if ((UINT8*)v->fbi.aux > (UINT8*)v->fbi.ram + v->fbi.mask)
			v->fbi.aux = (UINT16*)((UINT8*)v->fbi.ram + v->fbi.mask);
		v->fbi.auxmax = (UINT16*)((UINT8*)v->fbi.ram + v->fbi.mask + 1) - v->fbi.aux;
	}

/*
 * printf("rgb[0] = %08X   rgb[1] = %08X   rgb[2] = %08X   aux = %08X\n",
 *         (UINT8 *)v->fbi.rgb[0] - (UINT8 *)v->fbi.ram,
 *         (UINT8 *)v->fbi.rgb[1] - (UINT8 *)v->fbi.ram,
 *         v->fbi.rgb[2] ? ((UINT8 *)v->fbi.rgb[2] - (UINT8 *)v->fbi.ram) : 0,
 *         (UINT8 *)v->fbi.aux - (UINT8 *)v->fbi.ram);
 */

	/* compute the memory FIFO location and size */
	if (fifo_last_page > v->fbi.mask / 0x1000)
		fifo_last_page = v->fbi.mask / 0x1000;

	/* is it valid and enabled? */
	if (fifo_start_page <= fifo_last_page && FBIINIT0_ENABLE_MEMORY_FIFO(v->reg[fbiInit0].u)) {
		v->fbi.fifo.base = (UINT32*)((UINT8*)v->fbi.ram + fifo_start_page * 0x1000);
		v->fbi.fifo.size = (fifo_last_page + 1 - fifo_start_page) * 0x1000 / 4;
		if (v->fbi.fifo.size > 65536 * 2)
			v->fbi.fifo.size = 65536 * 2;
	}
	/* if not, disable the FIFO */
	else {
		v->fbi.fifo.base = NULL;
		v->fbi.fifo.size = 0;
	}

	/* reset the FIFO */
	fifo_reset(&v->fbi.fifo);

	/* reset our front/back buffers if they are out of range */
	if (!v->fbi.rgb[2]) {
		if (v->fbi.frontbuf == 2)
			v->fbi.frontbuf = 0;
		if (v->fbi.backbuf == 2)
			v->fbi.backbuf = 0;
	}
}

static void ncc_table_write(ncc_table* n, offs_t regnum, UINT32 data)
{
	/* I/Q entries reference the plaette if the high bit is set */
	if (regnum >= 4 && (data & 0x80000000) && n->palette) {
		int index = ((data >> 23) & 0xfe) | (regnum & 1);

		/* set the ARGB for this palette index */
		n->palette[index] = 0xff000000 | data;

		/* if we have an ARGB palette as well, compute its value */
		if (n->palettea) {
			int a = ((data >> 16) & 0xfc) | ((data >> 22) & 0x03);
			int r = ((data >> 10) & 0xfc) | ((data >> 16) & 0x03);
			int g = ((data >> 4) & 0xfc) | ((data >> 10) & 0x03);
			int b = ((data << 2) & 0xfc) | ((data >> 4) & 0x03);
			n->palettea[index] = MAKE_ARGB(a, r, g, b);
		}

		/* this doesn't dirty the table or go to the registers, so bail */
		return;
	}

	/* if the register matches, don't update */
	if (data == n->reg[regnum].u)
		return;
	n->reg[regnum].u = data;

	/* first four entries are packed Y values */
	if (regnum < 4) {
		regnum *= 4;
		n->y[regnum + 0] = (data >> 0) & 0xff;
		n->y[regnum + 1] = (data >> 8) & 0xff;
		n->y[regnum + 2] = (data >> 16) & 0xff;
		n->y[regnum + 3] = (data >> 24) & 0xff;
	}
	/* the second four entries are the I RGB values */
	else if (regnum < 8) {
		regnum &= 3;
		n->ir[regnum] = (INT32)(data << 5) >> 23;
		n->ig[regnum] = (INT32)(data << 14) >> 23;
		n->ib[regnum] = (INT32)(data << 23) >> 23;
	}
	/* the final four entries are the Q RGB values */
	else {
		regnum &= 3;
		n->qr[regnum] = (INT32)(data << 5) >> 23;
		n->qg[regnum] = (INT32)(data << 14) >> 23;
		n->qb[regnum] = (INT32)(data << 23) >> 23;
	}

	/* mark the table dirty */
	n->dirty = TRUE;
}

static void ncc_table_update(ncc_table* n)
{
	int r, g, b, i;

	/* generte all 256 possibilities */
	for (i = 0; i < 256; i++) {
		int vi = (i >> 2) & 0x03;
		int vq = (i >> 0) & 0x03;

		/* start with the intensity */
		r = g = b = n->y[(i >> 4) & 0x0f];

		/* add the coloring */
		r += n->ir[vi] + n->qr[vq];
		g += n->ig[vi] + n->qg[vq];
		b += n->ib[vi] + n->qb[vq];

		/* clamp */
		CLAMP(r, 0, 255);
		CLAMP(g, 0, 255);
		CLAMP(b, 0, 255);

		/* fill in the table */
		n->texel[i] = MAKE_ARGB(0xff, r, g, b);
	}

	/* no longer dirty */
	n->dirty = FALSE;
}

static void dacdata_w(dac_state* d, UINT8 regnum, UINT8 data)
{
	d->reg[regnum] = data;
}

static void dacdata_r(dac_state* d, UINT8 regnum)
{
	UINT8 result = 0xff;

	/* switch off the DAC register requested */
	switch (regnum) {
	case 5 :
		/* this is just to make startup happy */
		switch (d->reg[7]) {
		case 0x01 :      result = 0x55; break;
		case 0x07 :      result = 0x71; break;
		case 0x0b :      result = 0x79; break;
		}
		break;

	default :
		result = d->reg[regnum];
		break;
	}

	/* remember the read result; it is fetched elsewhere */
	d->read_result = result;
}

static void recompute_texture_params(tmu_state* t)
{
	int bppscale;
	UINT32 base, offset, start, end;
	UINT32 lodstart[9];
	int lod, multibase;

	/* extract LOD parameters */
	t->lodmin = TEXLOD_LODMIN(t->reg[tLOD].u) << 6;
	t->lodmax = MIN(TEXLOD_LODMAX(t->reg[tLOD].u), 32) << 6;
	t->lodbias = (INT8)(TEXLOD_LODBIAS(t->reg[tLOD].u) << 2) << 4;

	/* determine which LODs are present */
	t->lodmask = 0x1ff;
	if (TEXLOD_LOD_TSPLIT(t->reg[tLOD].u)) {
		if (!TEXLOD_LOD_ODD(t->reg[tLOD].u))
			t->lodmask = 0x155;
		else
			t->lodmask = 0x0aa;
	}

	/* determine base texture width/height */
	t->wmask = t->hmask = 0xff;
	if (TEXLOD_LOD_S_IS_WIDER(t->reg[tLOD].u))
		t->hmask >>= TEXLOD_LOD_ASPECT(t->reg[tLOD].u);
	else
		t->wmask >>= TEXLOD_LOD_ASPECT(t->reg[tLOD].u);

	/* determine the bpp of the texture */
	bppscale = TEXMODE_FORMAT(t->reg[textureMode].u) >> 3;

	if (t->texaddr_shift == 0 && (t->reg[texBaseAddr].u & 1))
		printf("Tiled texture\n");

	/*
	 * Offset of each LOD from the start of the chain, that is the sum of the
	 * sizes of the LODs present before it. The small LODs take at least 4
	 * texels.
	 */
	offset = 0;
	for (lod = 0; lod <= 8; lod++) {
		UINT32 size = ((t->wmask >> lod) + 1) * ((t->hmask >> lod) + 1);
		if (lod >= 3 && size < 4)
			size = 4;
		lodstart[lod] = offset;
		t->lodsize[lod] = size << bppscale;
		if (t->lodmask & (1 << lod))
			offset += t->lodsize[lod];
	}

	/*
	 * In the multiple base mode the LODs 1, 2 and 3-8 have their own base, but
	 * the offset in the chain is still added, so the games set apparently
	 * negative addresses. Several Voodoo 2 games leave all the upper bits of
	 * tLOD at 1 without meaning it.
	 */
	multibase = TEXLOD_TMULTIBASEADDR(t->reg[tLOD].u) && TEXLOD_MAGIC(t->reg[tLOD].u) == 0;
	for (lod = 0; lod <= 8; lod++) {
		base = t->reg[texBaseAddr].u;
		if (multibase && lod != 0)
			base = t->reg[lod == 1 ? texBaseAddr_1 : lod == 2 ? texBaseAddr_2 : texBaseAddr_3_8].u;
		t->lodoffset[lod] = (((base & t->texaddr_mask) << t->texaddr_shift) + lodstart[lod]) & t->mask;
	}

	/*
	 * The LODs that can be selected. If the first or the last one is missing, it's
	 * replaced by the next one, or by the last present one, see TEXTURE_PIPELINE.
	 */
	t->lodfirst = MIN(t->lodmin, t->lodmax) >> 8;
	if (!((t->lodmask >> t->lodfirst) & 1))
		t->lodfirst = t->lodfirst == 8 ? 7 : t->lodfirst + 1;
	t->lodlast = t->lodmax >> 8;
	if (!((t->lodmask >> t->lodlast) & 1))
		t->lodlast = t->lodlast == 8 ? 7 : t->lodlast + 1;

	/* the memory read by the texture */
	start = ~0;
	end = 0;
	t->texfoot_bits = 0;
	for (lod = t->lodfirst; lod <= t->lodlast; ++lod)
		if ((t->lodmask >> lod) & 1) {
			UINT32 first = t->lodoffset[lod];
			UINT32 last = first + t->lodsize[lod] - 1;
			UINT32 region;

			/* the texture can wrap at the end of the memory */
			for (region = first >> t->region_shift; region <= last >> t->region_shift; ++region)
				t->texfoot_bits |= (UINT64)1 << (region & 63);
			start = MIN(start, first);
			end = MAX(end, last + 1);
		}
	t->texfoot_start = start;
	t->texfoot_len = end - start;

	/* set the NCC lookup appropriately */
	t->texel[1] = t->texel[9] = t->ncc[TEXMODE_NCC_TABLE_SELECT(t->reg[textureMode].u)].texel;

	/* pick the lookup table */
	t->lookup = t->texel[TEXMODE_FORMAT(t->reg[textureMode].u)];

	/* compute the detail parameters */
	t->detailmax = TEXDETAIL_DETAIL_MAX(t->reg[tDetail].u);
	t->detailbias = (INT8)(TEXDETAIL_DETAIL_BIAS(t->reg[tDetail].u) << 2) << 6;
	t->detailscale = TEXDETAIL_DETAIL_SCALE(t->reg[tDetail].u);

	/* no longer dirty */
	t->regdirty = FALSE;

	/* check for separate RGBA filtering */
	if (TEXDETAIL_SEPARATE_RGBA_FILTER(t->reg[tDetail].u))
		fatalerror("Separate RGBA filters!");
}

INLINE void prepare_tmu(voodoo_state* v, tmu_state* t)
{
	INT64 texdx, texdy;

	/* if the texture parameters are dirty, update them */
	if (t->regdirty)
		recompute_texture_params(t);

	/* ensure that the NCC tables are up to date */
	if ((TEXMODE_FORMAT(t->reg[textureMode].u) & 7) == 1) {
		ncc_table* n = &t->ncc[TEXMODE_NCC_TABLE_SELECT(t->reg[textureMode].u)];
		if (n->dirty) {
			/* the queued triangles keep the previous lookup */
			if (n->shared)
				unshare_lookup(v, &n->texel, &n->shared, FALSE);
			ncc_table_update(n);
		}
		t->texel[1] = t->texel[9] = n->texel;
		t->lookup = n->texel;
	}

	/* compute (ds^2 + dt^2) in both X and Y as 28.36 numbers */
	texdx = (INT64)(t->dsdx >> 14) * (INT64)(t->dsdx >> 14) + (INT64)(t->dtdx >> 14) * (INT64)(t->dtdx >> 14);
	texdy = (INT64)(t->dsdy >> 14) * (INT64)(t->dsdy >> 14) + (INT64)(t->dtdy >> 14) * (INT64)(t->dtdy >> 14);

	/* pick whichever is larger and shift off some high bits -> 28.20 */
	if (texdx < texdy)
		texdx = texdy;
	texdx >>= 16;

	/* use our fast reciprocal/log on this value; it expects input as a */
	/* 16.32 number, and returns the log of the reciprocal, so we have to */
	/* adjust the result: negative to get the log of the original value */
	/* plus 12 to account for the extra exponent, and divided by 2 to */
	/* get the log of the square root of texdx */
	(void)fast_reciplog(texdx, &t->lodbase);
	t->lodbase = (-t->lodbase + (12 << 8)) / 2;
}

static int cmdfifo_compute_expected_depth(voodoo_state* v, cmdfifo_info* f)
{
	UINT32* fifobase = v->fbi.ram;
	UINT32 readptr = f->rdptr;
	UINT32 command = fifobase[readptr / 4];
	int i, count = 0;

	/* low 3 bits specify the packet type */
	switch (command & 7) {
	/*
	 * * Packet type 0: 1 or 2 words
	 *
	 * *   Word  Bits
	 * *     0  31:29 = reserved
	 * *     0  28:6  = Address [24:2]
	 * *     0   5:3  = Function (0 = NOP, 1 = JSR, 2 = RET, 3 = JMP LOCAL, 4 = JMP AGP)
	 * *     0   2:0  = Packet type (0)
	 * *     1  31:11 = reserved (JMP AGP only)
	 * *     1  10:0  = Address [35:25]
	 */
	case 0 :
		if (((command >> 3) & 7) == 4)
			return 2;
		return 1;

	/*
	 * * Packet type 1: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:16 = Number of words
	 * *     0    15  = Increment?
	 * *     0  14:3  = Register base
	 * *     0   2:0  = Packet type (1)
	 * *     1  31:0  = Data word
	 */
	case 1 :
		return 1 + (command >> 16);

	/*
	 * * Packet type 2: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:3  = 2D Register mask
	 * *     0   2:0  = Packet type (2)
	 * *     1  31:0  = Data word
	 */
	case 2 :
		for (i = 3; i <= 31; i++)
			if (command & (1 << i)) count++;
		return 1 + count;

	/*
	 * * Packet type 3: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:29 = Number of dummy entries following the data
	 * *     0   28   = Packed color data?
	 * *     0   25   = Disable ping pong sign correction (0=normal, 1=disable)
	 * *     0   24   = Culling sign (0=positive, 1=negative)
	 * *     0   23   = Enable culling (0=disable, 1=enable)
	 * *     0   22   = Strip mode (0=strip, 1=fan)
	 * *     0   17   = Setup S1 and T1
	 * *     0   16   = Setup W1
	 * *     0   15   = Setup S0 and T0
	 * *     0   14   = Setup W0
	 * *     0   13   = Setup Wb
	 * *     0   12   = Setup Z
	 * *     0   11   = Setup Alpha
	 * *     0   10   = Setup RGB
	 * *     0   9:6  = Number of vertices
	 * *     0   5:3  = Command (0=Independent tris, 1=Start new strip, 2=Continue strip)
	 * *     0   2:0  = Packet type (3)
	 * *     1  31:0  = Data word
	 */
	case 3 :
		count = 2; /* X/Y */
		if (command & (1 << 28)) {
			if (command & (3 << 10)) count++; /* ARGB */
		} else {
			if (command & (1 << 10)) count += 3; /* RGB */
			if (command & (1 << 11)) count++; /* A */
		}
		if (command & (1 << 12)) count++; /* Z */
		if (command & (1 << 13)) count++; /* Wb */
		if (command & (1 << 14)) count++; /* W0 */
		if (command & (1 << 15)) count += 2; /* S0/T0 */
		if (command & (1 << 16)) count++; /* W1 */
		if (command & (1 << 17)) count += 2; /* S1/T1 */
		count *= (command >> 6) & 15; /* numverts */
		return 1 + count + (command >> 29);

	/*
	 * * Packet type 4: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:29 = Number of dummy entries following the data
	 * *     0  28:15 = General register mask
	 * *     0  14:3  = Register base
	 * *     0   2:0  = Packet type (4)
	 * *     1  31:0  = Data word
	 */
	case 4 :
		for (i = 15; i <= 28; i++)
			if (command & (1 << i)) count++;
		return 1 + count + (command >> 29);

	/*
	 * * Packet type 5: 2 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:30 = Space (0,1=reserved, 2=LFB, 3=texture)
	 * *     0  29:26 = Byte disable W2
	 * *     0  25:22 = Byte disable WN
	 * *     0  21:3  = Num words
	 * *     0   2:0  = Packet type (5)
	 * *     1  31:30 = Reserved
	 * *     1  29:0  = Base address [24:0]
	 * *     2  31:0  = Data word
	 */
	case 5 :
		return 2 + ((command >> 3) & 0x7ffff);

	default :
		printf("UNKNOWN PACKET TYPE %d\n", command & 7);
		return 1;
	}
	return 1;
}

static UINT32 cmdfifo_execute(voodoo_state* v, cmdfifo_info* f)
{
	UINT32* fifobase = v->fbi.ram;
	UINT32 readptr = f->rdptr;
	UINT32* src = &fifobase[readptr / 4];
	UINT32 command = *src++;
	int count, inc, code, i;
	setup_vertex svert = { 0 }; /* the fields not in the packet are saved in the states */
	offs_t target;
	int cycles = 0;

	switch (command & 7) {
	/*
	 * * Packet type 0: 1 or 2 words
	 *
	 * *   Word  Bits
	 * *     0  31:29 = reserved
	 * *     0  28:6  = Address [24:2]
	 * *     0   5:3  = Function (0 = NOP, 1 = JSR, 2 = RET, 3 = JMP LOCAL, 4 = JMP AGP)
	 * *     0   2:0  = Packet type (0)
	 * *     1  31:11 = reserved (JMP AGP only)
	 * *     1  10:0  = Address [35:25]
	 */
	case 0 :

		/* extract parameters */
		target = (command >> 4) & 0x1fffffc;

		/* switch off of the specific command */
		switch ((command >> 3) & 7) {
		case 0 : /* NOP */
			if (LOG_CMDFIFO) logerror("  NOP\n");
			break;

		case 1 : /* JSR */
			if (LOG_CMDFIFO) logerror("  JSR $%06X\n", target);
			printf("JSR in CMDFIFO!\n");
			src = &fifobase[target / 4];
			break;

		case 2 : /* RET */
			if (LOG_CMDFIFO) logerror("  RET $%06X\n", target);
			fatalerror("RET in CMDFIFO!");
			break;

		case 3 : /* JMP LOCAL FRAME BUFFER */
			if (LOG_CMDFIFO) logerror("  JMP LOCAL FRAMEBUF $%06X\n", target);
			src = &fifobase[target / 4];
			break;

		case 4 : /* JMP AGP */
			if (LOG_CMDFIFO) logerror("  JMP AGP $%06X\n", target);
			fatalerror("JMP AGP in CMDFIFO!");
			src = &fifobase[target / 4];
			break;

		default :
			printf("INVALID JUMP COMMAND!\n");
			fatalerror("  INVALID JUMP COMMAND");
			break;
		}
		break;

	/*
	 * * Packet type 1: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:16 = Number of words
	 * *     0    15  = Increment?
	 * *     0  14:3  = Register base
	 * *     0   2:0  = Packet type (1)
	 * *     1  31:0  = Data word
	 */
	case 1 :

		/* extract parameters */
		count = command >> 16;
		inc = (command >> 15) & 1;
		target = (command >> 3) & 0xfff;

		if (LOG_CMDFIFO) logerror("  PACKET TYPE 1: count=%d inc=%d reg=%04X\n", count, inc, target);

		/* loop over all registers and write them one at a time */
		for (i = 0; i < count; i++, target += inc)
			if ((target & 0x800) && v->type >= VOODOO_BANSHEE)
				cycles += banshee_2d_w(v, target, *src++);
			else
				cycles += register_w(v, target, *src++);
		break;

	/*
	 * * Packet type 2: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:3  = 2D Register mask
	 * *     0   2:0  = Packet type (2)
	 * *     1  31:0  = Data word
	 */
	case 2 :
		if (LOG_CMDFIFO) logerror("  PACKET TYPE 2: mask=%X\n", (command >> 3) & 0x1ffffff);

		/* loop over all registers and write them one at a time */
		for (i = 3; i <= 31; i++)
			if (command & (1 << i)) {
				if (v->type >= VOODOO_BANSHEE)
					cycles += banshee_2d_w(v, blt2dClip0Min + (i - 3), *src++);
				else
					cycles += register_w(v, bltSrcBaseAddr + (i - 3), *src++);
			}
		break;

	/*
	 * * Packet type 3: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:29 = Number of dummy entries following the data
	 * *     0   28   = Packed color data?
	 * *     0   25   = Disable ping pong sign correction (0=normal, 1=disable)
	 * *     0   24   = Culling sign (0=positive, 1=negative)
	 * *     0   23   = Enable culling (0=disable, 1=enable)
	 * *     0   22   = Strip mode (0=strip, 1=fan)
	 * *     0   17   = Setup S1 and T1
	 * *     0   16   = Setup W1
	 * *     0   15   = Setup S0 and T0
	 * *     0   14   = Setup W0
	 * *     0   13   = Setup Wb
	 * *     0   12   = Setup Z
	 * *     0   11   = Setup Alpha
	 * *     0   10   = Setup RGB
	 * *     0   9:6  = Number of vertices
	 * *     0   5:3  = Command (0=Independent tris, 1=Start new strip, 2=Continue strip)
	 * *     0   2:0  = Packet type (3)
	 * *     1  31:0  = Data word
	 */
	case 3 :

		/* extract parameters */
		count = (command >> 6) & 15;
		code = (command >> 3) & 7;

		if (LOG_CMDFIFO) logerror("  PACKET TYPE 3: count=%d code=%d mask=%03X smode=%02X pc=%d\n", count, code, (command >> 10) & 0xfff, (command >> 22) & 0x3f, (command >> 28) & 1);

		/* copy relevant bits into the setup mode register */
		v->reg[sSetupMode].u = ((command >> 10) & 0xff) | ((command >> 6) & 0xf0000);

		/* loop over triangles */
		for (i = 0; i < count; i++) {
			/* always extract X/Y */
			svert.x = *(float*)src++;
			svert.y = *(float*)src++;

			/* load ARGB values if packed */
			if (command & (1 << 28)) {
				if (command & (3 << 10)) {
					UINT32 argb = *src++;
					if (command & (1 << 10)) {
						svert.r = RGB_RED(argb);
						svert.g = RGB_GREEN(argb);
						svert.b = RGB_BLUE(argb);
					}
					if (command & (1 << 11))
						svert.a = RGB_ALPHA(argb);
				}
			}
			/* load ARGB values if not packed */
			else {
				if (command & (1 << 10)) {
					svert.r = *(float*)src++;
					svert.g = *(float*)src++;
					svert.b = *(float*)src++;
				}
				if (command & (1 << 11))
					svert.a = *(float*)src++;
			}

			/* load Z and Wb values */
			if (command & (1 << 12))
				svert.z = *(float*)src++;
			if (command & (1 << 13))
				svert.wb = *(float*)src++;

			/* load W0, S0, T0 values */
			if (command & (1 << 14))
				svert.w0 = *(float*)src++;
			if (command & (1 << 15)) {
				svert.s0 = *(float*)src++;
				svert.t0 = *(float*)src++;
			}

			/* load W1, S1, T1 values */
			if (command & (1 << 16))
				svert.w1 = *(float*)src++;
			if (command & (1 << 17)) {
				svert.s1 = *(float*)src++;
				svert.t1 = *(float*)src++;
			}

			/* if we're starting a new strip, or if this is the first of a set of verts */
			/* for a series of individual triangles, initialize all the verts */
			if ((code == 1 && i == 0) || (code == 0 && i % 3 == 0)) {
				v->fbi.sverts = 1;
				v->fbi.svert[0] = v->fbi.svert[1] = v->fbi.svert[2] = svert;
			}
			/* otherwise, add this to the list */
			else {
				/* for strip mode, shuffle vertex 1 down to 0 */
				if (!(command & (1 << 22)))
					v->fbi.svert[0] = v->fbi.svert[1];

				/* copy 2 down to 1 and add our new one regardless */
				v->fbi.svert[1] = v->fbi.svert[2];
				v->fbi.svert[2] = svert;

				/* if we have enough, draw */
				if (++v->fbi.sverts >= 3)
					cycles += setup_and_draw_triangle(v);
			}
		}

		/* account for the extra dummy words */
		src += command >> 29;
		break;

	/*
	 * * Packet type 4: 1 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:29 = Number of dummy entries following the data
	 * *     0  28:15 = General register mask
	 * *     0  14:3  = Register base
	 * *     0   2:0  = Packet type (4)
	 * *     1  31:0  = Data word
	 */
	case 4 :

		/* extract parameters */
		target = (command >> 3) & 0xfff;

		if (LOG_CMDFIFO) logerror("  PACKET TYPE 4: mask=%X reg=%04X pad=%d\n", (command >> 15) & 0x3fff, target, command >> 29);

		/* loop over all registers and write them one at a time */
		for (i = 15; i <= 28; i++)
			if (command & (1 << i))
				cycles += register_w(v, target + (i - 15), *src++);

		/* account for the extra dummy words */
		src += command >> 29;
		break;

	/*
	 * * Packet type 5: 2 + N words
	 *
	 * *   Word  Bits
	 * *     0  31:30 = Space (0,1=reserved, 2=LFB, 3=texture)
	 * *     0  29:26 = Byte disable W2
	 * *     0  25:22 = Byte disable WN
	 * *     0  21:3  = Num words
	 * *     0   2:0  = Packet type (5)
	 * *     1  31:30 = Reserved
	 * *     1  29:0  = Base address [24:0]
	 * *     2  31:0  = Data word
	 */
	case 5 :

		/* extract parameters */
		count = (command >> 3) & 0x7ffff;
		target = *src++ / 4;

		/* handle LFB writes */
		switch (command >> 30) {
		case 0 : /* Linear FB */
			if (LOG_CMDFIFO) logerror("  PACKET TYPE 5: FB count=%d dest=%08X bd2=%X bdN=%X\n", count, target, (command >> 26) & 15, (command >> 22) & 15);
			/* the memory can be read by the queued rendering */
			voodoo_wait(v);
			if (v->gl_active && count)
				voodoo_gl_memory_write(v, target * 4, count * 4);
			for (i = 0; i < count; i++) {
				UINT32 data = *src++;
				if (target * 4 <= v->fbi.mask)
					((UINT32*)v->fbi.ram)[target] = data;
				target++;
			}
			break;

		case 1 : /* Planar YUV */
			src += count;
			target += count;
			break;

		case 2 : /* 3D LFB */
			if (LOG_CMDFIFO) logerror("  PACKET TYPE 5: LFB count=%d dest=%08X bd2=%X bdN=%X\n", count, target, (command >> 26) & 15, (command >> 22) & 15);

			/* loop over words */
			for (i = 0; i < count; i++)
				cycles += lfb_w(v, target++, *src++, 0, FALSE);
			break;

		case 3 : /* Texture Port */
			if (LOG_CMDFIFO) logerror("  PACKET TYPE 5: textureRAM count=%d dest=%08X bd2=%X bdN=%X\n", count, target, (command >> 26) & 15, (command >> 22) & 15);

			/* loop over words */
			for (i = 0; i < count; i++)
				cycles += texture_w(v, target++, *src++);
			break;
		}
		break;

	default :
		fprintf(stderr, "PACKET TYPE %d\n", command & 7);
		break;
	}

	/* by default just update the read pointer past all the data we consumed */
	f->rdptr = 4 * (src - fifobase);
	return cycles;
}

/**
 * Handle execution if we're ready
 */
static INT32 cmdfifo_execute_if_ready(voodoo_state* v, cmdfifo_info* f)
{
	int needed_depth;
	int cycles;

	/* all CMDFIFO commands need at least one word */
	if (f->depth == 0)
		return -1;

	/* see if we have enough for the current command */
	needed_depth = cmdfifo_compute_expected_depth(v, f);
	if (f->depth < needed_depth)
		return -1;

	/* execute */
	cycles = cmdfifo_execute(v, f);
	f->depth -= needed_depth;
	return cycles;
}

/**
 * Handle writes to the CMD FIFO
 */
static void cmdfifo_w(voodoo_state* v, cmdfifo_info* f, offs_t offset, UINT32 data)
{
	UINT32 addr = f->base + offset * 4;
	UINT32* fifobase = v->fbi.ram;

	if (LOG_CMDFIFO_VERBOSE) logerror("CMDFIFO_w(%04X) = %08X\n", offset, data);

	/* write the data */
	if (addr < f->end)
		fifobase[addr / 4] = data;

	/* count holes? */
	if (f->count_holes) {
		/* in-order, no holes */
		if (f->holes == 0 && addr == f->amin + 4) {
			f->amin = f->amax = addr;
			f->depth++;
		}
		/* out-of-order, below the minimum */
		else if (addr < f->amin) {
			if (f->holes != 0)
				logerror("Unexpected CMDFIFO: AMin=%08X AMax=%08X Holes=%d WroteTo:%08X\n",
					f->amin, f->amax, f->holes, addr);
			f->holes += (addr - f->base) / 4;
			f->amin = f->base;
			f->amax = addr;
			f->depth++;
		}
		/* out-of-order, but within the min-max range */
		else if (addr < f->amax) {
			f->holes--;
			if (f->holes == 0) {
				f->depth += (f->amax - f->amin) / 4;
				f->amin = f->amax;
			}
		}
		/* out-of-order, bumping max */
		else {
			f->holes += (addr - f->amax) / 4 - 1;
			f->amax = addr;
		}
	}

	/* execute if we can */
	if (!v->pci.op_pending) {
		INT32 cycles = cmdfifo_execute_if_ready(v, f);
		if (cycles > 0) {
			v->pci.op_pending = TRUE;
			v->pci.op_end_time = add_subseconds_to_mame_time(mame_timer_get_time(), (subseconds_t)cycles * v->subseconds_per_cycle);

			if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:direct write start at %d.%08X%08X end at %d.%08X%08X\n", v->index,
					mame_timer_get_time().seconds, (UINT32)(mame_timer_get_time().subseconds >> 32), (UINT32)mame_timer_get_time().subseconds,
					v->pci.op_end_time.seconds, (UINT32)(v->pci.op_end_time.subseconds >> 32), (UINT32)v->pci.op_end_time.subseconds);
		}
	}
}

/**
 * Stall the activecpu until we are
 * ready
 */
static void stall_cpu_callback(void* param)
{
	check_stalled_cpu(param, mame_timer_get_time());
}

static void check_stalled_cpu(voodoo_state* v, mame_time current_time)
{
	int resume = FALSE;

	/* flush anything we can */
	if (v->pci.op_pending)
		flush_fifos(v, current_time);

	/* if we're just stalled until the LWM is passed, see if we're ok now */
	if (v->pci.stall_state == STALLED_UNTIL_FIFO_LWM) {
		/* if there's room in the memory FIFO now, we can proceed */
		if (FBIINIT0_ENABLE_MEMORY_FIFO(v->reg[fbiInit0].u)) {
			if (fifo_items(&v->fbi.fifo) < 2 * 32 * FBIINIT0_MEMORY_FIFO_HWM(v->reg[fbiInit0].u))
				resume = TRUE;
		} else if (fifo_space(&v->pci.fifo) > 2 * FBIINIT0_PCI_FIFO_LWM(v->reg[fbiInit0].u))
			resume = TRUE;
	}
	/* if we're stalled until the FIFOs are empty, check now */
	else if (v->pci.stall_state == STALLED_UNTIL_FIFO_EMPTY) {
		if (FBIINIT0_ENABLE_MEMORY_FIFO(v->reg[fbiInit0].u)) {
			if (fifo_empty(&v->fbi.fifo) && fifo_empty(&v->pci.fifo))
				resume = TRUE;
		} else if (fifo_empty(&v->pci.fifo))
			resume = TRUE;
	}

	/* resume if necessary */
	if (resume || !v->pci.op_pending) {
		if (LOG_FIFO) logerror("VOODOO.%d.FIFO:Stall condition cleared; resuming\n", v->index);
		v->pci.stall_state = NOT_STALLED;

		/* either call the callback, or trigger the trigger */
		if (v->pci.stall_callback)
			(*v->pci.stall_callback)(FALSE);
		else
			cpu_trigger(v->trigger);
	}
	/* if not, set a timer for the next one */
	else {
		mame_timer_adjust_ptr(v->pci.continue_timer, sub_mame_times(v->pci.op_end_time, current_time), time_never);
	}
}

static void stall_cpu(voodoo_state* v, int state, mame_time current_time)
{
	/* sanity check */
	if (!v->pci.op_pending) fatalerror("FIFOs not empty, no op pending!");

	/* set the state and update statistics */
	v->pci.stall_state = state;
	v->stats.stalls++;

	/* either call the callback, or spin the CPU */
	if (v->pci.stall_callback)
		(*v->pci.stall_callback)(TRUE);
	else
		cpu_spinuntil_trigger(v->trigger);

	/* set a timer to clear the stall */
	mame_timer_adjust_ptr(v->pci.continue_timer, sub_mame_times(v->pci.op_end_time, current_time), time_never);
}

static INT32 register_w(voodoo_state* v, offs_t offset, UINT32 data)
{
	UINT32 origdata = data;
	INT32 cycles = 0;
	INT64 data64;
	UINT8 regnum;
	UINT8 chips;

	/* statistics */
	v->stats.reg_writes++;

	v->gl_pixel_state = 0;

	/* determine which chips we are addressing */
	chips = (offset >> 8) & 0xf;
	if (chips == 0)
		chips = 0xf;
	chips &= v->chipmask;

	/* the first 64 registers can be aliased differently */
	if ((offset & 0x800c0) == 0x80000 && v->alt_regmap)
		regnum = register_alias_map[offset & 0x3f];
	else
		regnum = offset & 0xff;

	/* first make sure this register is readable */
	if (!(v->regaccess[regnum] & REGISTER_WRITE)) {
		logerror("VOODOO.%d.ERROR:Invalid attempt to write %s\n", v->index, v->regnames[regnum]);
		return 0;
	}

	/* switch off the register */
	switch (regnum) {
	/* Vertex data is 12.4 formatted fixed point */
	case fvertexAx :
		data = float_to_int32(data, 4);
	case vertexAx :
		if (chips & 1) v->fbi.ax = (INT16)data;
		break;

	case fvertexAy :
		data = float_to_int32(data, 4);
	case vertexAy :
		if (chips & 1) v->fbi.ay = (INT16)data;
		break;

	case fvertexBx :
		data = float_to_int32(data, 4);
	case vertexBx :
		if (chips & 1) v->fbi.bx = (INT16)data;
		break;

	case fvertexBy :
		data = float_to_int32(data, 4);
	case vertexBy :
		if (chips & 1) v->fbi.by = (INT16)data;
		break;

	case fvertexCx :
		data = float_to_int32(data, 4);
	case vertexCx :
		if (chips & 1) v->fbi.cx = (INT16)data;
		break;

	case fvertexCy :
		data = float_to_int32(data, 4);
	case vertexCy :
		if (chips & 1) v->fbi.cy = (INT16)data;
		break;

	/* RGB data is 12.12 formatted fixed point */
	case fstartR :
		data = float_to_int32(data, 12);
	case startR :
		if (chips & 1) v->fbi.startr = (INT32)(data << 8) >> 8;
		break;

	case fstartG :
		data = float_to_int32(data, 12);
	case startG :
		if (chips & 1) v->fbi.startg = (INT32)(data << 8) >> 8;
		break;

	case fstartB :
		data = float_to_int32(data, 12);
	case startB :
		if (chips & 1) v->fbi.startb = (INT32)(data << 8) >> 8;
		break;

	case fstartA :
		data = float_to_int32(data, 12);
	case startA :
		if (chips & 1) v->fbi.starta = (INT32)(data << 8) >> 8;
		break;

	case fdRdX :
		data = float_to_int32(data, 12);
	case dRdX :
		if (chips & 1) v->fbi.drdx = (INT32)(data << 8) >> 8;
		break;

	case fdGdX :
		data = float_to_int32(data, 12);
	case dGdX :
		if (chips & 1) v->fbi.dgdx = (INT32)(data << 8) >> 8;
		break;

	case fdBdX :
		data = float_to_int32(data, 12);
	case dBdX :
		if (chips & 1) v->fbi.dbdx = (INT32)(data << 8) >> 8;
		break;

	case fdAdX :
		data = float_to_int32(data, 12);
	case dAdX :
		if (chips & 1) v->fbi.dadx = (INT32)(data << 8) >> 8;
		break;

	case fdRdY :
		data = float_to_int32(data, 12);
	case dRdY :
		if (chips & 1) v->fbi.drdy = (INT32)(data << 8) >> 8;
		break;

	case fdGdY :
		data = float_to_int32(data, 12);
	case dGdY :
		if (chips & 1) v->fbi.dgdy = (INT32)(data << 8) >> 8;
		break;

	case fdBdY :
		data = float_to_int32(data, 12);
	case dBdY :
		if (chips & 1) v->fbi.dbdy = (INT32)(data << 8) >> 8;
		break;

	case fdAdY :
		data = float_to_int32(data, 12);
	case dAdY :
		if (chips & 1) v->fbi.dady = (INT32)(data << 8) >> 8;
		break;

	/* Z data is 20.12 formatted fixed point */
	case fstartZ :
		data = float_to_int32(data, 12);
	case startZ :
		if (chips & 1) v->fbi.startz = (INT32)data;
		break;

	case fdZdX :
		data = float_to_int32(data, 12);
	case dZdX :
		if (chips & 1) v->fbi.dzdx = (INT32)data;
		break;

	case fdZdY :
		data = float_to_int32(data, 12);
	case dZdY :
		if (chips & 1) v->fbi.dzdy = (INT32)data;
		break;

	/* S,T data is 14.18 formatted fixed point, converted to 16.32 internally */
	case fstartS :
		data64 = float_to_int64(data, 32);
		if (chips & 2) v->tmu[0].starts = data64;
		if (chips & 4) v->tmu[1].starts = data64;
		break;
	case startS :
		if (chips & 2) v->tmu[0].starts = (INT64)(INT32)data << 14;
		if (chips & 4) v->tmu[1].starts = (INT64)(INT32)data << 14;
		break;

	case fstartT :
		data64 = float_to_int64(data, 32);
		if (chips & 2) v->tmu[0].startt = data64;
		if (chips & 4) v->tmu[1].startt = data64;
		break;
	case startT :
		if (chips & 2) v->tmu[0].startt = (INT64)(INT32)data << 14;
		if (chips & 4) v->tmu[1].startt = (INT64)(INT32)data << 14;
		break;

	case fdSdX :
		data64 = float_to_int64(data, 32);
		if (chips & 2) v->tmu[0].dsdx = data64;
		if (chips & 4) v->tmu[1].dsdx = data64;
		break;
	case dSdX :
		if (chips & 2) v->tmu[0].dsdx = (INT64)(INT32)data << 14;
		if (chips & 4) v->tmu[1].dsdx = (INT64)(INT32)data << 14;
		break;

	case fdTdX :
		data64 = float_to_int64(data, 32);
		if (chips & 2) v->tmu[0].dtdx = data64;
		if (chips & 4) v->tmu[1].dtdx = data64;
		break;
	case dTdX :
		if (chips & 2) v->tmu[0].dtdx = (INT64)(INT32)data << 14;
		if (chips & 4) v->tmu[1].dtdx = (INT64)(INT32)data << 14;
		break;

	case fdSdY :
		data64 = float_to_int64(data, 32);
		if (chips & 2) v->tmu[0].dsdy = data64;
		if (chips & 4) v->tmu[1].dsdy = data64;
		break;
	case dSdY :
		if (chips & 2) v->tmu[0].dsdy = (INT64)(INT32)data << 14;
		if (chips & 4) v->tmu[1].dsdy = (INT64)(INT32)data << 14;
		break;

	case fdTdY :
		data64 = float_to_int64(data, 32);
		if (chips & 2) v->tmu[0].dtdy = data64;
		if (chips & 4) v->tmu[1].dtdy = data64;
		break;
	case dTdY :
		if (chips & 2) v->tmu[0].dtdy = (INT64)(INT32)data << 14;
		if (chips & 4) v->tmu[1].dtdy = (INT64)(INT32)data << 14;
		break;

	/* W data is 2.30 formatted fixed point, converted to 16.32 internally */
	case fstartW :
		data64 = float_to_int64(data, 32);
		if (chips & 1) v->fbi.startw = data64;
		if (chips & 2) v->tmu[0].startw = data64;
		if (chips & 4) v->tmu[1].startw = data64;
		break;
	case startW :
		if (chips & 1) v->fbi.startw = (INT64)(INT32)data << 2;
		if (chips & 2) v->tmu[0].startw = (INT64)(INT32)data << 2;
		if (chips & 4) v->tmu[1].startw = (INT64)(INT32)data << 2;
		break;

	case fdWdX :
		data64 = float_to_int64(data, 32);
		if (chips & 1) v->fbi.dwdx = data64;
		if (chips & 2) v->tmu[0].dwdx = data64;
		if (chips & 4) v->tmu[1].dwdx = data64;
		break;
	case dWdX :
		if (chips & 1) v->fbi.dwdx = (INT64)(INT32)data << 2;
		if (chips & 2) v->tmu[0].dwdx = (INT64)(INT32)data << 2;
		if (chips & 4) v->tmu[1].dwdx = (INT64)(INT32)data << 2;
		break;

	case fdWdY :
		data64 = float_to_int64(data, 32);
		if (chips & 1) v->fbi.dwdy = data64;
		if (chips & 2) v->tmu[0].dwdy = data64;
		if (chips & 4) v->tmu[1].dwdy = data64;
		break;
	case dWdY :
		if (chips & 1) v->fbi.dwdy = (INT64)(INT32)data << 2;
		if (chips & 2) v->tmu[0].dwdy = (INT64)(INT32)data << 2;
		if (chips & 4) v->tmu[1].dwdy = (INT64)(INT32)data << 2;
		break;

	/* setup bits */
	case sARGB :
		if (chips & 1) {
			v->reg[sAlpha].f = RGB_ALPHA(data);
			v->reg[sRed].f = RGB_RED(data);
			v->reg[sGreen].f = RGB_GREEN(data);
			v->reg[sBlue].f = RGB_BLUE(data);
		}
		break;

	/* mask off invalid bits for different cards */
	case fbzColorPath :
		if (v->type < VOODOO_2)
			data &= 0x0fffffff;
		if (chips & 1) v->reg[fbzColorPath].u = data;
		break;

	case fbzMode :
		if (v->type < VOODOO_2)
			data &= 0x001fffff;
		if (chips & 1) v->reg[fbzMode].u = data;
		break;

	case fogMode :
		if (v->type < VOODOO_2)
			data &= 0x0000003f;
		if (chips & 1) v->reg[fogMode].u = data;
		break;

	/* triangle drawing */
	case triangleCMD :
		v->fbi.cheating_allowed = (v->fbi.ax != 0 || v->fbi.ay != 0 || v->fbi.bx > 50 || v->fbi.by != 0 || v->fbi.cx != 0 || v->fbi.cy > 50);
		v->fbi.sign = data;
		cycles = triangle(v);
		break;

	case ftriangleCMD :
		v->fbi.cheating_allowed = TRUE;
		v->fbi.sign = data;
		cycles = triangle(v);
		break;

	case sBeginTriCMD :
		cycles = begin_triangle(v);
		break;

	case sDrawTriCMD :
		cycles = draw_triangle(v);
		break;

	/* other commands */
	case nopCMD :
		if (data & 1)
			reset_counters(v);
		if (data & 2)
			v->reg[fbiTrianglesOut].u = 0;
		break;

	case fastfillCMD :
		cycles = fastfill(v);
		break;

	case swapbufferCMD :
		cycles = swapbuffer(v, data);
		break;

	case userIntrCMD :
		/* the interrupt tells that the previous commands are completed */
		voodoo_wait(v);
		if (v->reg[intrCtrl].u & INTRCTRL_USER_ENABLE) {
			v->reg[intrCtrl].u &= ~(INTRCTRL_EXTERNAL_PIN_ACTIVE | INTRCTRL_USER_TAG_MASK);
			v->reg[intrCtrl].u |= ((data << 10) & INTRCTRL_USER_TAG_MASK) | INTRCTRL_USER_GENERATED;
			if (v->fbi.pciint_client)
				(*v->fbi.pciint_client)(TRUE);
		}
		break;

	case intrCtrl :
		if (chips & 1) {
			v->reg[intrCtrl].u = data;

			/* bit 31 clears the PCI interrupts */
			if ((data & INTRCTRL_EXTERNAL_PIN_ACTIVE) && v->fbi.pciint_client)
				(*v->fbi.pciint_client)(FALSE);
		}
		break;

	/* gamma table access -- Voodoo/Voodoo2 only */
	case clutData :
		if (v->type <= VOODOO_2 && (chips & 1)) {
			if (!FBIINIT1_VIDEO_TIMING_RESET(v->reg[fbiInit1].u)) {
				int index = data >> 24;
				if (index <= 32) {
					v->fbi.clut[index] = data;
					v->fbi.clut_dirty = TRUE;
				}
			} else
				logerror("clutData ignored because video timing reset = 1\n");
		}
		break;

	/* external DAC access -- Voodoo/Voodoo2 only */
	case dacData :
		if (v->type <= VOODOO_2 && (chips & 1)) {
			if (!(data & 0x800))
				dacdata_w(&v->dac, (data >> 8) & 7, data & 0xff);
			else
				dacdata_r(&v->dac, (data >> 8) & 7);
		}
		break;

	/* video dimensions -- Voodoo/Voodoo2 only */
	case videoDimensions :
		if (v->type <= VOODOO_2 && (chips & 1)) {
			/*
			 * The register holds the width minus 1, and the full height, like
			 * 511x384 in the games that then set a clip of 512x384. But the Konami
			 * games write the full width, so only the odd values are incremented.
			 */
			if (data & 0x3ff)
				v->fbi.width = ((data & 0x3ff) + 1) & ~1;
			if (data & 0x3ff0000)
				v->fbi.height = (data >> 16) & 0x3ff;
			if (!voodoo_fixed_screen[v->index])
				set_visible_area(0, v->fbi.width - 1, 0, v->fbi.height - 1);
			timer_adjust_ptr(v->fbi.vblank_timer, cpu_getscanlinetime(v->fbi.height), TIME_NEVER);
			recompute_video_memory(v);
		}
		break;

	/* vertical sync rate -- Voodoo/Voodoo2 only */
	case hSync :
	case vSync :
		if (v->type <= VOODOO_2 && (chips & 1)) {
			v->reg[regnum].u = data;
			if (v->reg[hSync].u != 0 && v->reg[vSync].u != 0) {
				float vtotal = (v->reg[vSync].u >> 16) + (v->reg[vSync].u & 0xffff);
				float stdfps = 15750 / vtotal, stddiff = fabs(stdfps - Machine->drv->frames_per_second);
				float medfps = 25000 / vtotal, meddiff = fabs(medfps - Machine->drv->frames_per_second);
				float vgafps = 31500 / vtotal, vgadiff = fabs(vgafps - Machine->drv->frames_per_second);

				if (stddiff < meddiff && stddiff < vgadiff)
					set_refresh_rate(stdfps);
				else if (meddiff < vgadiff)
					set_refresh_rate(medfps);
				else
					set_refresh_rate(vgafps);
			}
		}
		break;

	/* fbiInit0 can only be written if initEnable says we can -- Voodoo/Voodoo2 only */
	case fbiInit0 :
		if (v->type <= VOODOO_2 && (chips & 1) && INITEN_ENABLE_HW_INIT(v->pci.init_enable)) {
			v->reg[fbiInit0].u = data;
			if (FBIINIT0_GRAPHICS_RESET(data))
				soft_reset(v);
			if (FBIINIT0_FIFO_RESET(data))
				fifo_reset(&v->pci.fifo);
			recompute_video_memory(v);
		}
		break;

	/* fbiInit5-7 are Voodoo 2-only; ignore them on anything else */
	case fbiInit5 :
	case fbiInit6 :
		if (v->type < VOODOO_2)
			break;
	/* else fall through... */

	/* fbiInitX can only be written if initEnable says we can -- Voodoo/Voodoo2 only */
	/* most of these affect memory layout, so always recompute that when done */
	case fbiInit1 :
	case fbiInit2 :
	case fbiInit4 :
		if (v->type <= VOODOO_2 && (chips & 1) && INITEN_ENABLE_HW_INIT(v->pci.init_enable)) {
			v->reg[regnum].u = data;
			recompute_video_memory(v);
		}
		break;

	case fbiInit3 :
		if (v->type <= VOODOO_2 && (chips & 1) && INITEN_ENABLE_HW_INIT(v->pci.init_enable)) {
			v->reg[regnum].u = data;
			v->alt_regmap = FBIINIT3_TRI_REGISTER_REMAP(data);
			v->fbi.yorigin = FBIINIT3_YORIGIN_SUBTRACT(v->reg[fbiInit3].u);
			recompute_video_memory(v);
		}
		break;

	case fbiInit7 :
/* case swapPending: -- Banshee */
		if (v->type == VOODOO_2 && (chips & 1) && INITEN_ENABLE_HW_INIT(v->pci.init_enable)) {
			v->reg[regnum].u = data;
			v->fbi.cmdfifo[0].enable = FBIINIT7_CMDFIFO_ENABLE(data);
			v->fbi.cmdfifo[0].count_holes = !FBIINIT7_DISABLE_CMDFIFO_HOLES(data);
		} else if (v->type >= VOODOO_BANSHEE)
			v->fbi.swaps_pending++;
		break;

	/* cmdFifo -- Voodoo2 only */
	case cmdFifoBaseAddr :
		if (v->type == VOODOO_2 && (chips & 1)) {
			v->reg[regnum].u = data;
			v->fbi.cmdfifo[0].base = (data & 0x3ff) << 12;
			v->fbi.cmdfifo[0].end = (((data >> 16) & 0x3ff) + 1) << 12;
		}
		break;

	case cmdFifoBump :
		if (v->type == VOODOO_2 && (chips & 1))
			fatalerror("cmdFifoBump");
		break;

	case cmdFifoRdPtr :
		if (v->type == VOODOO_2 && (chips & 1))
			v->fbi.cmdfifo[0].rdptr = data;
		break;

	case cmdFifoAMin :
/* case colBufferAddr: -- Banshee */
		if (v->type == VOODOO_2 && (chips & 1))
			v->fbi.cmdfifo[0].amin = data;
		else if (v->type >= VOODOO_BANSHEE && (chips & 1)) {
			v->fbi.rgb[1] = (UINT16*)((UINT8*)v->fbi.ram + (data & v->fbi.mask & ~0x0f));
			v->fbi.rgbmax[1] = (UINT16*)((UINT8*)v->fbi.ram + v->fbi.mask + 1) - v->fbi.rgb[1];
		}
		break;

	case cmdFifoAMax :
/* case colBufferStride: -- Banshee */
		if (v->type == VOODOO_2 && (chips & 1))
			v->fbi.cmdfifo[0].amax = data;
		else if (v->type >= VOODOO_BANSHEE && (chips & 1)) {
			if (data & 0x8000)
				v->fbi.rowpixels = (data & 0x7f) << 6;
			else
				v->fbi.rowpixels = (data & 0x3fff) >> 1;
		}
		break;

	case cmdFifoDepth :
/* case auxBufferAddr: -- Banshee */
		if (v->type == VOODOO_2 && (chips & 1))
			v->fbi.cmdfifo[0].depth = data;
		else if (v->type >= VOODOO_BANSHEE && (chips & 1)) {
			v->fbi.aux = (UINT16*)((UINT8*)v->fbi.ram + (data & v->fbi.mask & ~0x0f));
			v->fbi.auxmax = (UINT16*)((UINT8*)v->fbi.ram + v->fbi.mask + 1) - v->fbi.aux;
		}
		break;

	case cmdFifoHoles :
/* case auxBufferStride: -- Banshee */
		if (v->type == VOODOO_2 && (chips & 1))
			v->fbi.cmdfifo[0].holes = data;
		else if (v->type >= VOODOO_BANSHEE && (chips & 1)) {
			int rowpixels;

			if (data & 0x8000)
				rowpixels = (data & 0x7f) << 6;
			else
				rowpixels = (data & 0x3fff) >> 1;
			if (v->fbi.rowpixels != rowpixels)
				fatalerror("aux buffer stride differs from color buffer stride");
		}
		break;

	/* nccTable entries are processed and expanded immediately */
	case nccTable + 0 :
	case nccTable + 1 :
	case nccTable + 2 :
	case nccTable + 3 :
	case nccTable + 4 :
	case nccTable + 5 :
	case nccTable + 6 :
	case nccTable + 7 :
	case nccTable + 8 :
	case nccTable + 9 :
	case nccTable + 10 :
	case nccTable + 11 :
		/* the NCC lookup is recomputed by prepare_tmu(), the palette is written here */
		v->gl_lookup_dirty[0] = v->gl_lookup_dirty[1] = 1;
		if (chips & 2) {
			unshare_palette(v, &v->tmu[0], regnum - nccTable, data);
			ncc_table_write(&v->tmu[0].ncc[0], regnum - nccTable, data);
		}
		if (chips & 4) {
			unshare_palette(v, &v->tmu[1], regnum - nccTable, data);
			ncc_table_write(&v->tmu[1].ncc[0], regnum - nccTable, data);
		}
		break;

	case nccTable + 12 :
	case nccTable + 13 :
	case nccTable + 14 :
	case nccTable + 15 :
	case nccTable + 16 :
	case nccTable + 17 :
	case nccTable + 18 :
	case nccTable + 19 :
	case nccTable + 20 :
	case nccTable + 21 :
	case nccTable + 22 :
	case nccTable + 23 :
		/* the NCC lookup is recomputed by prepare_tmu() */
		v->gl_lookup_dirty[0] = v->gl_lookup_dirty[1] = 1;
		if (chips & 2) ncc_table_write(&v->tmu[0].ncc[1], regnum - (nccTable + 12), data);
		if (chips & 4) ncc_table_write(&v->tmu[1].ncc[1], regnum - (nccTable + 12), data);
		break;

	/* fogTable entries are processed and expanded immediately */
	case fogTable + 0 :
	case fogTable + 1 :
	case fogTable + 2 :
	case fogTable + 3 :
	case fogTable + 4 :
	case fogTable + 5 :
	case fogTable + 6 :
	case fogTable + 7 :
	case fogTable + 8 :
	case fogTable + 9 :
	case fogTable + 10 :
	case fogTable + 11 :
	case fogTable + 12 :
	case fogTable + 13 :
	case fogTable + 14 :
	case fogTable + 15 :
	case fogTable + 16 :
	case fogTable + 17 :
	case fogTable + 18 :
	case fogTable + 19 :
	case fogTable + 20 :
	case fogTable + 21 :
	case fogTable + 22 :
	case fogTable + 23 :
	case fogTable + 24 :
	case fogTable + 25 :
	case fogTable + 26 :
	case fogTable + 27 :
	case fogTable + 28 :
	case fogTable + 29 :
	case fogTable + 30 :
	case fogTable + 31 :
		if (chips & 1) {
			int base = 2 * (regnum - fogTable);

			/* the queued triangles reference the fog table */
			voodoo_wait(v);
			v->gl_fog_dirty = 1;
			v->fbi.fogdelta[base + 0] = (data >> 0) & 0xff;
			v->fbi.fogblend[base + 0] = (data >> 8) & 0xff;
			v->fbi.fogdelta[base + 1] = (data >> 16) & 0xff;
			v->fbi.fogblend[base + 1] = (data >> 24) & 0xff;
		}
		break;

	/* texture modifications cause us to recompute everything */
	case textureMode :
	case tLOD :
	case tDetail :
	case texBaseAddr :
	case texBaseAddr_1 :
	case texBaseAddr_2 :
	case texBaseAddr_3_8 :
		if (chips & 2) {
			v->tmu[0].reg[regnum].u = data;
			v->tmu[0].regdirty = TRUE;
		}
		if (chips & 4) {
			v->tmu[1].reg[regnum].u = data;
			v->tmu[1].regdirty = TRUE;
		}
		break;

	/* by default, just feed the data to the chips */
	default :
		if (chips & 1) v->reg[0x000 + regnum].u = data;
		if (chips & 2) v->reg[0x100 + regnum].u = data;
		if (chips & 4) v->reg[0x200 + regnum].u = data;
		if (chips & 8) v->reg[0x300 + regnum].u = data;
		break;
	}

	if (LOG_REGISTERS) {
		if (regnum < fvertexAx || regnum > fdWdY)
			logerror("VOODOO.%d.REG:%s(%d) write = %08X\n", v->index, (regnum < 0x384 / 4) ? v->regnames[regnum] : "oob", chips, origdata);
		else
			logerror("VOODOO.%d.REG:%s(%d) write = %f\n", v->index, (regnum < 0x384 / 4) ? v->regnames[regnum] : "oob", chips, u2f(origdata));
	}

	return cycles;
}

static INT32 lfb_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask, int forcefront)
{
	UINT16* dest, * depth;
	UINT32 destmax, depthmax;
	int sr[2], sg[2], sb[2], sa[2], sw[2];
	int x, y, scry, mask;
	int pixel, destbuf;

	/* the LFB writes are ordered with the queued rendering */
	voodoo_wait(v);

	/* statistics */
	v->stats.lfb_writes++;

	/* byte swizzling */
	if (LFBMODE_BYTE_SWIZZLE_WRITES(v->reg[lfbMode].u)) {
		data = FLIPENDIAN_INT32(data);
		mem_mask = FLIPENDIAN_INT32(mem_mask);
	}

	/* word swapping */
	if (LFBMODE_WORD_SWAP_WRITES(v->reg[lfbMode].u)) {
		data = (data << 16) | (data >> 16);
		mem_mask = (mem_mask << 16) | (mem_mask >> 16);
	}

	/* extract default depth and alpha values */
	sw[0] = sw[1] = v->reg[zaColor].u & 0xffff;
	sa[0] = sa[1] = v->reg[zaColor].u >> 24;

	/* first extract A,R,G,B from the data */
	switch (LFBMODE_WRITE_FORMAT(v->reg[lfbMode].u) + 16 * LFBMODE_RGBA_LANES(v->reg[lfbMode].u)) {
	case 16 * 0 + 0 : /* ARGB, 16-bit RGB 5-6-5 */
	case 16 * 2 + 0 : /* RGBA, 16-bit RGB 5-6-5 */
		EXTRACT_565_TO_888(data, sr[0], sg[0], sb[0]);
		EXTRACT_565_TO_888(data >> 16, sr[1], sg[1], sb[1]);
		mask = LFB_RGB_PRESENT | (LFB_RGB_PRESENT << 4);
		offset <<= 1;
		break;
	case 16 * 1 + 0 : /* ABGR, 16-bit RGB 5-6-5 */
	case 16 * 3 + 0 : /* BGRA, 16-bit RGB 5-6-5 */
		EXTRACT_565_TO_888(data, sb[0], sg[0], sr[0]);
		EXTRACT_565_TO_888(data >> 16, sb[1], sg[1], sr[1]);
		mask = LFB_RGB_PRESENT | (LFB_RGB_PRESENT << 4);
		offset <<= 1;
		break;

	case 16 * 0 + 1 : /* ARGB, 16-bit RGB x-5-5-5 */
		EXTRACT_x555_TO_888(data, sr[0], sg[0], sb[0]);
		EXTRACT_x555_TO_888(data >> 16, sr[1], sg[1], sb[1]);
		mask = LFB_RGB_PRESENT | (LFB_RGB_PRESENT << 4);
		offset <<= 1;
		break;
	case 16 * 1 + 1 : /* ABGR, 16-bit RGB x-5-5-5 */
		EXTRACT_x555_TO_888(data, sb[0], sg[0], sr[0]);
		EXTRACT_x555_TO_888(data >> 16, sb[1], sg[1], sr[1]);
		mask = LFB_RGB_PRESENT | (LFB_RGB_PRESENT << 4);
		offset <<= 1;
		break;
	case 16 * 2 + 1 : /* RGBA, 16-bit RGB x-5-5-5 */
		EXTRACT_555x_TO_888(data, sr[0], sg[0], sb[0]);
		EXTRACT_555x_TO_888(data >> 16, sr[1], sg[1], sb[1]);
		mask = LFB_RGB_PRESENT | (LFB_RGB_PRESENT << 4);
		offset <<= 1;
		break;
	case 16 * 3 + 1 : /* BGRA, 16-bit RGB x-5-5-5 */
		EXTRACT_555x_TO_888(data, sb[0], sg[0], sr[0]);
		EXTRACT_555x_TO_888(data >> 16, sb[1], sg[1], sr[1]);
		mask = LFB_RGB_PRESENT | (LFB_RGB_PRESENT << 4);
		offset <<= 1;
		break;

	case 16 * 0 + 2 : /* ARGB, 16-bit ARGB 1-5-5-5 */
		EXTRACT_1555_TO_8888(data, sa[0], sr[0], sg[0], sb[0]);
		EXTRACT_1555_TO_8888(data >> 16, sa[1], sr[1], sg[1], sb[1]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | ((LFB_RGB_PRESENT | LFB_ALPHA_PRESENT) << 4);
		offset <<= 1;
		break;
	case 16 * 1 + 2 : /* ABGR, 16-bit ARGB 1-5-5-5 */
		EXTRACT_1555_TO_8888(data, sa[0], sb[0], sg[0], sr[0]);
		EXTRACT_1555_TO_8888(data >> 16, sa[1], sb[1], sg[1], sr[1]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | ((LFB_RGB_PRESENT | LFB_ALPHA_PRESENT) << 4);
		offset <<= 1;
		break;
	case 16 * 2 + 2 : /* RGBA, 16-bit ARGB 1-5-5-5 */
		EXTRACT_5551_TO_8888(data, sr[0], sg[0], sb[0], sa[0]);
		EXTRACT_5551_TO_8888(data >> 16, sr[1], sg[1], sb[1], sa[1]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | ((LFB_RGB_PRESENT | LFB_ALPHA_PRESENT) << 4);
		offset <<= 1;
		break;
	case 16 * 3 + 2 : /* BGRA, 16-bit ARGB 1-5-5-5 */
		EXTRACT_5551_TO_8888(data, sb[0], sg[0], sr[0], sa[0]);
		EXTRACT_5551_TO_8888(data >> 16, sb[1], sg[1], sr[1], sa[1]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | ((LFB_RGB_PRESENT | LFB_ALPHA_PRESENT) << 4);
		offset <<= 1;
		break;

	case 16 * 0 + 4 : /* ARGB, 32-bit RGB x-8-8-8 */
		EXTRACT_x888_TO_888(data, sr[0], sg[0], sb[0]);
		mask = LFB_RGB_PRESENT;
		break;
	case 16 * 1 + 4 : /* ABGR, 32-bit RGB x-8-8-8 */
		EXTRACT_x888_TO_888(data, sb[0], sg[0], sr[0]);
		mask = LFB_RGB_PRESENT;
		break;
	case 16 * 2 + 4 : /* RGBA, 32-bit RGB x-8-8-8 */
		EXTRACT_888x_TO_888(data, sr[0], sg[0], sb[0]);
		mask = LFB_RGB_PRESENT;
		break;
	case 16 * 3 + 4 : /* BGRA, 32-bit RGB x-8-8-8 */
		EXTRACT_888x_TO_888(data, sb[0], sg[0], sr[0]);
		mask = LFB_RGB_PRESENT;
		break;

	case 16 * 0 + 5 : /* ARGB, 32-bit ARGB 8-8-8-8 */
		EXTRACT_8888_TO_8888(data, sa[0], sr[0], sg[0], sb[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT;
		break;
	case 16 * 1 + 5 : /* ABGR, 32-bit ARGB 8-8-8-8 */
		EXTRACT_8888_TO_8888(data, sa[0], sb[0], sg[0], sr[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT;
		break;
	case 16 * 2 + 5 : /* RGBA, 32-bit ARGB 8-8-8-8 */
		EXTRACT_8888_TO_8888(data, sr[0], sg[0], sb[0], sa[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT;
		break;
	case 16 * 3 + 5 : /* BGRA, 32-bit ARGB 8-8-8-8 */
		EXTRACT_8888_TO_8888(data, sb[0], sg[0], sr[0], sa[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT;
		break;

	case 16 * 0 + 12 : /* ARGB, 32-bit depth+RGB 5-6-5 */
	case 16 * 2 + 12 : /* RGBA, 32-bit depth+RGB 5-6-5 */
		sw[0] = data >> 16;
		EXTRACT_565_TO_888(data, sr[0], sg[0], sb[0]);
		mask = LFB_RGB_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;
	case 16 * 1 + 12 : /* ABGR, 32-bit depth+RGB 5-6-5 */
	case 16 * 3 + 12 : /* BGRA, 32-bit depth+RGB 5-6-5 */
		sw[0] = data >> 16;
		EXTRACT_565_TO_888(data, sb[0], sg[0], sr[0]);
		mask = LFB_RGB_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;

	case 16 * 0 + 13 : /* ARGB, 32-bit depth+RGB x-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_x555_TO_888(data, sr[0], sg[0], sb[0]);
		mask = LFB_RGB_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;
	case 16 * 1 + 13 : /* ABGR, 32-bit depth+RGB x-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_x555_TO_888(data, sb[0], sg[0], sr[0]);
		mask = LFB_RGB_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;
	case 16 * 2 + 13 : /* RGBA, 32-bit depth+RGB x-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_555x_TO_888(data, sr[0], sg[0], sb[0]);
		mask = LFB_RGB_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;
	case 16 * 3 + 13 : /* BGRA, 32-bit depth+RGB x-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_555x_TO_888(data, sb[0], sg[0], sr[0]);
		mask = LFB_RGB_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;

	case 16 * 0 + 14 : /* ARGB, 32-bit depth+ARGB 1-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_1555_TO_8888(data, sa[0], sr[0], sg[0], sb[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;
	case 16 * 1 + 14 : /* ABGR, 32-bit depth+ARGB 1-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_1555_TO_8888(data, sa[0], sb[0], sg[0], sr[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;
	case 16 * 2 + 14 : /* RGBA, 32-bit depth+ARGB 1-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_5551_TO_8888(data, sr[0], sg[0], sb[0], sa[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;
	case 16 * 3 + 14 : /* BGRA, 32-bit depth+ARGB 1-5-5-5 */
		sw[0] = data >> 16;
		EXTRACT_5551_TO_8888(data, sb[0], sg[0], sr[0], sa[0]);
		mask = LFB_RGB_PRESENT | LFB_ALPHA_PRESENT | LFB_DEPTH_PRESENT_MSW;
		break;

	case 16 * 0 + 15 : /* ARGB, 16-bit depth */
	case 16 * 1 + 15 : /* ARGB, 16-bit depth */
	case 16 * 2 + 15 : /* ARGB, 16-bit depth */
	case 16 * 3 + 15 : /* ARGB, 16-bit depth */
		sw[0] = data & 0xffff;
		sw[1] = data >> 16;
		mask = LFB_DEPTH_PRESENT | (LFB_DEPTH_PRESENT << 4);
		offset <<= 1;
		break;

	default : /* reserved */
		return 0;
	}

	/* compute X,Y */
	x = (offset << 0) & ((1 << v->fbi.lfb_stride) - 1);
	y = (offset >> v->fbi.lfb_stride) & ((1 << v->fbi.lfb_stride) - 1);

	/* adjust the mask based on which half of the data is written */
	if ((mem_mask & 0x0000ffff) == 0x0000ffff)
		mask &= ~(0x0f - LFB_DEPTH_PRESENT_MSW);
	if ((mem_mask & 0xffff0000) == 0xffff0000)
		mask &= ~(0xf0 + LFB_DEPTH_PRESENT_MSW);

	/* select the target buffer */
	destbuf = (v->type >= VOODOO_BANSHEE) ? (!forcefront) : LFBMODE_WRITE_BUFFER_SELECT(v->reg[lfbMode].u);
	switch (destbuf) {
	case 0 : /* front buffer */
		dest = v->fbi.rgb[v->fbi.frontbuf];
		destmax = v->fbi.rgbmax[v->fbi.frontbuf];
		break;

	case 1 : /* back buffer */
		dest = v->fbi.rgb[v->fbi.backbuf];
		destmax = v->fbi.rgbmax[v->fbi.backbuf];
		break;

	default : /* reserved */
		return 0;
	}
	depth = v->fbi.aux;
	depthmax = v->fbi.auxmax;

	if (v->gl_active) {
		int is_pipeline = LFBMODE_ENABLE_PIXEL_PIPELINE(v->reg[lfbMode].u);
		int buffer = destbuf ? v->fbi.backbuf : v->fbi.frontbuf;

		if (!destbuf)
			v->front_drawn = TRUE;
		scry = y;
		if (is_pipeline ? FBZMODE_Y_ORIGIN(v->reg[fbzMode].u) : LFBMODE_Y_ORIGIN(v->reg[lfbMode].u))
			scry = (v->fbi.yorigin - y) & 0x3ff;
		for (pixel = 0; mask; ++pixel, ++x, mask >>= 4) {
			if (mask & 0x0f) {
				int present = mask & (LFB_RGB_PRESENT | LFB_ALPHA_PRESENT);
				if (mask & (LFB_DEPTH_PRESENT | LFB_DEPTH_PRESENT_MSW))
					present |= LFB_DEPTH_PRESENT;
				voodoo_gl_pixel(v, buffer, x, scry, present, MAKE_ARGB(sa[pixel], sr[pixel], sg[pixel], sb[pixel]), sw[pixel]);
				v->reg[fbiPixelsOut].u++;
				if (is_pipeline)
					v->reg[fbiPixelsIn].u++;
			}
		}
		return 0;
	}

	/* simple case: no pipeline */
	if (!LFBMODE_ENABLE_PIXEL_PIPELINE(v->reg[lfbMode].u)) {
		UINT32 bufoffs;

		if (LOG_LFB) logerror("VOODOO.%d.LFB:write raw mode %X (%d,%d) = %08X & %08X\n", v->index, LFBMODE_WRITE_FORMAT(v->reg[lfbMode].u), x, y, data, mem_mask);

		/* determine the screen Y */
		scry = y;
		if (LFBMODE_Y_ORIGIN(v->reg[lfbMode].u))
			scry = (v->fbi.yorigin - y) & 0x3ff;

		/* advance pointers to the proper row */
		bufoffs = scry * v->fbi.rowpixels + x;

		/* loop over up to two pixels */
		for (pixel = 0; mask; pixel++) {
			/* make sure we care about this pixel */
			if (mask & 0x0f) {
				/* write to the RGB buffer */
				if ((mask & LFB_RGB_PRESENT) && bufoffs < destmax) {
					/* apply dithering and write to the screen */
					APPLY_DITHER(v->reg[fbzMode].u, x, y, sr[pixel], sg[pixel], sb[pixel]);
					dest[bufoffs] = ((sr[pixel] & 0xf8) << 8) | ((sg[pixel] & 0xfc) << 3) | ((sb[pixel] & 0xf8) >> 3);
				}

				/* make sure we have an aux buffer to write to */
				if (depth && bufoffs < depthmax) {
					/* write to the alpha buffer */
					if ((mask & LFB_ALPHA_PRESENT) && FBZMODE_ENABLE_ALPHA_PLANES(v->reg[fbzMode].u))
						depth[bufoffs] = sa[pixel];

					/* write to the depth buffer */
					if ((mask & (LFB_DEPTH_PRESENT | LFB_DEPTH_PRESENT_MSW)) && !FBZMODE_ENABLE_ALPHA_PLANES(v->reg[fbzMode].u))
						depth[bufoffs] = sw[pixel];
				}

				/* track pixel writes to the frame buffer regardless of mask */
				v->reg[fbiPixelsOut].u++;
			}

			/* advance our pointers */
			bufoffs++;
			x++;
			mask >>= 4;
		}
	}
	/* tricky case: run the full pixel pipeline on the pixel */
	else {
		poly_extra_data extra;
		UINT32 pixels = 0;

		setup_extra_regs(v, &extra);

		if (LOG_LFB) logerror("VOODOO.%d.LFB:write pipelined mode %X (%d,%d) = %08X & %08X\n", v->index, LFBMODE_WRITE_FORMAT(v->reg[lfbMode].u), x, y, data, mem_mask);

		/* determine the screen Y */
		scry = y;
		if (FBZMODE_Y_ORIGIN(v->reg[fbzMode].u))
			scry = (v->fbi.yorigin - y) & 0x3ff;

		/* advance pointers to the proper row */
		dest += scry * v->fbi.rowpixels;
		if (depth)
			depth += scry * v->fbi.rowpixels;

		/* loop over up to two pixels */
		for (pixel = 0; mask; pixel++) {
			/* make sure we care about this pixel */
			if (mask & 0x0f) {
				/* the written depth is the most significant fractional part of W, */
				/* or zaColor if selected */
				INT64 iterw = LFBMODE_WRITE_W_SELECT(v->reg[lfbMode].u) ? (UINT32)(extra.zacolor << 16) : (UINT32)sw[pixel] << 16;
				INT32 iterz = sw[pixel] << 12;

				++pixels;

				/* pixel pipeline part 1 handles depth testing and stippling */
				PIXEL_PIPELINE_BEGIN_LFB(&extra, x, y, scry, extra.fbzmode, sw[pixel]);

				/* use the RGBA we stashed above */
				r = sr[pixel];
				g = sg[pixel];
				b = sb[pixel];
				a = sa[pixel];

				/* apply chroma key, alpha mask, and alpha testing */
				APPLY_CHROMAKEY(&extra, extra.fbzmode, MAKE_RGB(r, g, b));
				APPLY_ALPHAMASK(&extra, extra.fbzmode, a);
				APPLY_ALPHATEST(&extra, extra.alphamode, a);

				/* pixel pipeline part 2 handles color combine, fog, alpha, and final output */
				PIXEL_PIPELINE_FINISH(&extra, x, y, dest, depth, extra.fbzmode, extra.fbzcp, extra.alphamode, extra.fogmode, iterz, iterw, extra.zacolor);
			}

			/* advance our pointers */
			x++;
			mask >>= 4;
		}

		/* the pixel counters are estimated as for the triangles */
		v->reg[fbiPixelsIn].u += pixels;
		v->reg[fbiPixelsOut].u += pixels;
		v->stats.total_pixels_in += pixels;
		v->stats.total_pixels_out += pixels;
	}

	return 0;
}

static INT32 texture_w(voodoo_state* v, offs_t offset, UINT32 data)
{
	int tmunum = (offset >> 19) & 0x03;
	tmu_state* t;

	/* statistics */
	v->stats.tex_writes++;

	/* point to the right TMU */
	if (!(v->chipmask & (2 << tmunum)))
		return 0;
	t = &v->tmu[tmunum];

	if (TEXLOD_TDIRECT_WRITE(t->reg[tLOD].u))
		fatalerror("Texture direct write!");

	/* update texture info if dirty */
	if (t->regdirty)
		recompute_texture_params(t);

	/* swizzle the data */
	if (TEXLOD_TDATA_SWIZZLE(t->reg[tLOD].u))
		data = FLIPENDIAN_INT32(data);
	if (TEXLOD_TDATA_SWAP(t->reg[tLOD].u))
		data = (data >> 16) | (data << 16);

	/* 8-bit texture case */
	if (TEXMODE_FORMAT(t->reg[textureMode].u) < 8) {
		int lod, tt, ts;
		UINT32 tbaseaddr;
		UINT8* dest;

		/* extract info */
		if (v->type <= VOODOO_2) {
			lod = (offset >> 15) & 0x0f;
			tt = (offset >> 7) & 0xff;

			/* old code has a bit about how this is broken in gauntleg unless we always look at TMU0 */
			if (TEXMODE_SEQ_8_DOWNLD(v->tmu[0].reg /*t->reg*/[textureMode].u))
				ts = (offset << 2) & 0xfc;
			else
				ts = (offset << 1) & 0xfc;

			/* validate parameters */
			if (lod > 8)
				return 0;

			/* compute the base address */
			tbaseaddr = t->lodoffset[lod];
			tbaseaddr += tt * ((t->wmask >> lod) + 1) + ts;

			if (LOG_TEXTURE_RAM) logerror("Texture 8-bit w: lod=%d s=%d t=%d data=%08X\n", lod, ts, tt, data);
		} else {
			tbaseaddr = t->lodoffset[0] + offset * 4;

			if (LOG_TEXTURE_RAM) logerror("Texture 16-bit w: offset=%X data=%08X\n", offset * 4, data);
		}

		/* write the four bytes in little-endian order */
		dest = t->ram;
		tbaseaddr &= t->mask;
		if (v->gl_active) {
			if (v->type >= VOODOO_BANSHEE)
				voodoo_gl_memory_write(v, tbaseaddr, 4);
			else
				voodoo_gl_texture_write(v, tmunum, tbaseaddr);
		}
		if (texture_pending(t, tbaseaddr))
			voodoo_wait(v);
		dest[BYTE4_XOR_LE(tbaseaddr + 0)] = (data >> 0) & 0xff;
		dest[BYTE4_XOR_LE(tbaseaddr + 1)] = (data >> 8) & 0xff;
		dest[BYTE4_XOR_LE(tbaseaddr + 2)] = (data >> 16) & 0xff;
		dest[BYTE4_XOR_LE(tbaseaddr + 3)] = (data >> 24) & 0xff;
	}
	/* 16-bit texture case */
	else {
		int lod, tt, ts;
		UINT32 tbaseaddr;
		UINT16* dest;

		/* extract info */
		if (v->type <= VOODOO_2) {
			tmunum = (offset >> 19) & 0x03;
			lod = (offset >> 15) & 0x0f;
			tt = (offset >> 7) & 0xff;
			ts = (offset << 1) & 0xfe;

			/* validate parameters */
			if (lod > 8)
				return 0;

			/* compute the base address */
			tbaseaddr = t->lodoffset[lod];
			tbaseaddr += 2 * (tt * ((t->wmask >> lod) + 1) + ts);

			if (LOG_TEXTURE_RAM) logerror("Texture 16-bit w: lod=%d s=%d t=%d data=%08X\n", lod, ts, tt, data);
		} else {
			tbaseaddr = t->lodoffset[0] + offset * 4;

			if (LOG_TEXTURE_RAM) logerror("Texture 16-bit w: offset=%X data=%08X\n", offset * 4, data);
		}

		/* write the two words in little-endian order */
		dest = (UINT16*)t->ram;
		tbaseaddr &= t->mask;
		if (v->gl_active) {
			if (v->type >= VOODOO_BANSHEE)
				voodoo_gl_memory_write(v, tbaseaddr, 4);
			else
				voodoo_gl_texture_write(v, tmunum, tbaseaddr);
		}
		if (texture_pending(t, tbaseaddr))
			voodoo_wait(v);
		tbaseaddr >>= 1;
		dest[BYTE_XOR_LE(tbaseaddr + 0)] = (data >> 0) & 0xffff;
		dest[BYTE_XOR_LE(tbaseaddr + 1)] = (data >> 16) & 0xffff;
	}

	return 0;
}

static void flush_fifos(voodoo_state* v, mame_time current_time)
{
	static UINT8 in_flush;

	/* check for recursive calls */
	if (in_flush)
		return;
	in_flush = TRUE;

	if (!v->pci.op_pending) fatalerror("flush_fifos called with no pending operation");

	if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:flush_fifos start -- pending=%d.%08X%08X cur=%d.%08X%08X\n", v->index,
			v->pci.op_end_time.seconds, (UINT32)(v->pci.op_end_time.subseconds >> 32), (UINT32)v->pci.op_end_time.subseconds,
			current_time.seconds, (UINT32)(current_time.subseconds >> 32), (UINT32)current_time.subseconds);

	/* loop while we still have cycles to burn */
	while (compare_mame_times(v->pci.op_end_time, current_time) <= 0) {
		INT32 extra_cycles = 0;
		INT32 cycles;

		/* loop over 0-cycle stuff; this constitutes the bulk of our writes */
		do{
			fifo_state* fifo;
			UINT32 address;
			UINT32 data;

			/* we might be in CMDFIFO mode */
			if (v->fbi.cmdfifo[0].enable) {
				/* if we don't have anything to execute, we're done for now */
				cycles = cmdfifo_execute_if_ready(v, &v->fbi.cmdfifo[0]);
				if (cycles == -1) {
					v->pci.op_pending = FALSE;
					in_flush = FALSE;
					if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:flush_fifos end -- CMDFIFO empty\n", v->index);
					return;
				}
			} else if (v->fbi.cmdfifo[1].enable) {
				/* if we don't have anything to execute, we're done for now */
				cycles = cmdfifo_execute_if_ready(v, &v->fbi.cmdfifo[1]);
				if (cycles == -1) {
					v->pci.op_pending = FALSE;
					in_flush = FALSE;
					if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:flush_fifos end -- CMDFIFO empty\n", v->index);
					return;
				}
			}
			/* else we are in standard PCI/memory FIFO mode */
			else {
				/* choose which FIFO to read from */
				if (!fifo_empty(&v->fbi.fifo))
					fifo = &v->fbi.fifo;
				else if (!fifo_empty(&v->pci.fifo))
					fifo = &v->pci.fifo;
				else {
					v->pci.op_pending = FALSE;
					in_flush = FALSE;
					if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:flush_fifos end -- FIFOs empty\n", v->index);
					return;
				}

				/* extract address and data */
				address = fifo_remove(fifo);
				data = fifo_remove(fifo);

				/* target the appropriate location */
				if ((address & (0xc00000 / 4)) == 0)
					cycles = register_w(v, address, data);
				else if (address & (0x800000 / 4))
					cycles = texture_w(v, address, data);
				else {
					UINT32 mem_mask = 0;

					/* compute mem_mask */
					if (address & 0x80000000)
						mem_mask |= 0xffff0000;
					if (address & 0x40000000)
						mem_mask |= 0x0000ffff;
					address &= 0xffffff;

					cycles = lfb_w(v, address, data, mem_mask, FALSE);
				}
			}

			/* accumulate smaller operations */
			if (cycles < ACCUMULATE_THRESHOLD) {
				extra_cycles += cycles;
				cycles = 0;
			}
		}while (cycles == 0);

		/* account for extra cycles */
		cycles += extra_cycles;

		/* account for those cycles */
		v->pci.op_end_time = add_subseconds_to_mame_time(v->pci.op_end_time, (subseconds_t)cycles * v->subseconds_per_cycle);

		if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:update -- pending=%d.%08X%08X cur=%d.%08X%08X\n", v->index,
				v->pci.op_end_time.seconds, (UINT32)(v->pci.op_end_time.subseconds >> 32), (UINT32)v->pci.op_end_time.subseconds,
				current_time.seconds, (UINT32)(current_time.subseconds >> 32), (UINT32)current_time.subseconds);
	}

	if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:flush_fifos end -- pending command complete at %d.%08X%08X\n", v->index,
			v->pci.op_end_time.seconds, (UINT32)(v->pci.op_end_time.subseconds >> 32), (UINT32)v->pci.op_end_time.subseconds);

	in_flush = FALSE;
}

/**
 * Handle a write to the Voodoo
 * memory space
 */
static void voodoo_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	int stall = FALSE;

	profiler_mark(PROFILER_USER1);

	/* should not be getting accesses while stalled */
	if (v->pci.stall_state != NOT_STALLED)
		logerror("voodoo_w while stalled!\n");

	/* if we have something pending, flush the FIFOs up to the current time */
	if (v->pci.op_pending)
		flush_fifos(v, mame_timer_get_time());

	/* special handling for registers */
	if ((offset & 0xc00000 / 4) == 0) {
		UINT8 access;

		/* some special stuff for Voodoo 2 */
		if (v->type >= VOODOO_2) {
			/* we might be in CMDFIFO mode */
			if (FBIINIT7_CMDFIFO_ENABLE(v->reg[fbiInit7].u)) {
				/* if bit 21 is set, we're writing to the FIFO */
				if (offset & 0x200000 / 4) {
					/* check for byte swizzling (bit 18) */
					if (offset & 0x40000 / 4)
						data = FLIPENDIAN_INT32(data);
					cmdfifo_w(v, &v->fbi.cmdfifo[0], offset & 0xffff, data);
					profiler_mark(PROFILER_END);
					return;
				}

				/* we're a register access; but only certain ones are allowed */
				access = v->regaccess[offset & 0xff];
				if (!(access & REGISTER_WRITETHRU)) {
					/* track swap buffers regardless */
					if ((offset & 0xff) == swapbufferCMD)
						v->fbi.swaps_pending++;

					if (LOG_CMDFIFO)
						logerror("Ignoring write to %s in CMDFIFO mode\n", v->regnames[offset & 0xff]);
					profiler_mark(PROFILER_END);
					return;
				}
			}
			/* if not, we might be byte swizzled (bit 20) */
			else if (offset & 0x100000 / 4)
				data = FLIPENDIAN_INT32(data);
		}

		/* check the access behavior; note that the table works even if the */
		/* alternate mapping is used */
		access = v->regaccess[offset & 0xff];

		/* ignore if writes aren't allowed */
		if (!(access & REGISTER_WRITE)) {
			profiler_mark(PROFILER_END);
			return;
		}

		/* if this is a non-FIFO command, let it go to the FIFO, but stall until it completes */
		if (!(access & REGISTER_FIFO))
			stall = TRUE;

		/* track swap buffers */
		if ((offset & 0xff) == swapbufferCMD)
			v->fbi.swaps_pending++;
	}

	/* if we don't have anything pending, or if FIFOs are disabled, just execute */
	if (!v->pci.op_pending || !INITEN_ENABLE_PCI_FIFO(v->pci.init_enable)) {
		int cycles;

		/* target the appropriate location */
		if ((offset & (0xc00000 / 4)) == 0)
			cycles = register_w(v, offset, data);
		else if (offset & (0x800000 / 4))
			cycles = texture_w(v, offset, data);
		else
			cycles = lfb_w(v, offset, data, mem_mask, FALSE);

		/* if we ended up with cycles, mark the operation pending */
		if (cycles) {
			v->pci.op_pending = TRUE;
			v->pci.op_end_time = add_subseconds_to_mame_time(mame_timer_get_time(), (subseconds_t)cycles * v->subseconds_per_cycle);

			if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:direct write start at %d.%08X%08X end at %d.%08X%08X\n", v->index,
					mame_timer_get_time().seconds, (UINT32)(mame_timer_get_time().subseconds >> 32), (UINT32)mame_timer_get_time().subseconds,
					v->pci.op_end_time.seconds, (UINT32)(v->pci.op_end_time.subseconds >> 32), (UINT32)v->pci.op_end_time.subseconds);
		}
		profiler_mark(PROFILER_END);
		return;
	}

	/* modify the offset based on the mem_mask */
	if (mem_mask) {
		if (mem_mask & 0xffff0000)
			offset |= 0x80000000;
		if (mem_mask & 0x0000ffff)
			offset |= 0x40000000;
	}

	/* if there's room in the PCI FIFO, add there */
	if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:voodoo_w adding to PCI FIFO @ %08X=%08X\n", v->index, offset, data);
	if (!fifo_full(&v->pci.fifo)) {
		fifo_add(&v->pci.fifo, offset);
		fifo_add(&v->pci.fifo, data);
	} else
		fatalerror("PCI FIFO full");

	/* handle flushing to the memory FIFO */
	if (FBIINIT0_ENABLE_MEMORY_FIFO(v->reg[fbiInit0].u) &&
		fifo_space(&v->pci.fifo) <= 2 * FBIINIT4_MEMORY_FIFO_LWM(v->reg[fbiInit4].u)) {
		UINT8 valid[4];

		/* determine which types of data can go to the memory FIFO */
		valid[0] = TRUE;
		valid[1] = FBIINIT0_LFB_TO_MEMORY_FIFO(v->reg[fbiInit0].u);
		valid[2] = valid[3] = FBIINIT0_TEXMEM_TO_MEMORY_FIFO(v->reg[fbiInit0].u);

		/* flush everything we can */
		if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:voodoo_w moving PCI FIFO to memory FIFO\n", v->index);
		while (!fifo_empty(&v->pci.fifo) && valid[(fifo_peek(&v->pci.fifo) >> 22) & 3]) {
			fifo_add(&v->fbi.fifo, fifo_remove(&v->pci.fifo));
			fifo_add(&v->fbi.fifo, fifo_remove(&v->pci.fifo));
		}

		/* if we're above the HWM as a result, stall */
		if (FBIINIT0_STALL_PCIE_FOR_HWM(v->reg[fbiInit0].u) &&
			fifo_items(&v->fbi.fifo) >= 2 * 32 * FBIINIT0_MEMORY_FIFO_HWM(v->reg[fbiInit0].u)) {
			if (LOG_FIFO) logerror("VOODOO.%d.FIFO:voodoo_w hit memory FIFO HWM -- stalling\n", v->index);
			stall_cpu(v, STALLED_UNTIL_FIFO_LWM, mame_timer_get_time());
		}
	}

	/* if we're at the LWM for the PCI FIFO, stall */
	if (FBIINIT0_STALL_PCIE_FOR_HWM(v->reg[fbiInit0].u) &&
		fifo_space(&v->pci.fifo) <= 2 * FBIINIT0_PCI_FIFO_LWM(v->reg[fbiInit0].u)) {
		if (LOG_FIFO) logerror("VOODOO.%d.FIFO:voodoo_w hit PCI FIFO free LWM -- stalling\n", v->index);
		stall_cpu(v, STALLED_UNTIL_FIFO_LWM, mame_timer_get_time());
	}

	/* if we weren't ready, and this is a non-FIFO access, stall until the FIFOs are clear */
	if (stall) {
		if (LOG_FIFO_VERBOSE) logerror("VOODOO.%d.FIFO:voodoo_w wrote non-FIFO register -- stalling until clear\n", v->index);
		stall_cpu(v, STALLED_UNTIL_FIFO_EMPTY, mame_timer_get_time());
	}

	profiler_mark(PROFILER_END);
}

/**
 * Handle a register read
 */
static UINT32 register_r(voodoo_state* v, offs_t offset)
{
	int regnum = offset & 0xff;
	UINT32 result;

	/* statistics */
	v->stats.reg_reads++;

	/* first make sure this register is readable */
	if (!(v->regaccess[regnum] & REGISTER_READ)) {
		logerror("VOODOO.%d.ERROR:Invalid attempt to read %s\n", v->index, v->regnames[regnum]);
		return 0xffffffff;
	}

	/* default result is the FBI register value */
	result = v->reg[regnum].u;

	/* some registers are dynamic; compute them */
	switch (regnum) {
	case status :

		/* start with a blank slate */
		result = 0;

		/* bits 5:0 are the PCI FIFO free space */
		if (fifo_empty(&v->pci.fifo))
			result |= 0x3f << 0;
		else {
			int temp = fifo_space(&v->pci.fifo) / 2;
			if (temp > 0x3f)
				temp = 0x3f;
			result |= temp << 0;
		}

		/* bit 6 is the vertical retrace */
		result |= v->fbi.vblank << 6;

		/* bit 7 is FBI graphics engine busy */
		if (v->pci.op_pending)
			result |= 1 << 7;

		/* bit 8 is TREX busy */
		if (v->pci.op_pending)
			result |= 1 << 8;

		/* bit 9 is overall busy */
		if (v->pci.op_pending)
			result |= 1 << 9;

		/* Banshee is different starting here */
		if (v->type < VOODOO_BANSHEE) {
			/* bits 11:10 specifies which buffer is visible */
			result |= v->fbi.frontbuf << 10;

			/* bits 27:12 indicate memory FIFO freespace */
			if (!FBIINIT0_ENABLE_MEMORY_FIFO(v->reg[fbiInit0].u) || fifo_empty(&v->fbi.fifo))
				result |= 0xffff << 12;
			else {
				int temp = fifo_space(&v->fbi.fifo) / 2;
				if (temp > 0xffff)
					temp = 0xffff;
				result |= temp << 12;
			}
		} else {
			/* bit 10 is 2D busy */

			/* bit 11 is cmd FIFO 0 busy */
			if (v->fbi.cmdfifo[0].enable && v->fbi.cmdfifo[0].depth > 0)
				result |= 1 << 11;

			/* bit 12 is cmd FIFO 1 busy */
			if (v->fbi.cmdfifo[1].enable && v->fbi.cmdfifo[1].depth > 0)
				result |= 1 << 12;
		}

		/* bits 30:28 are the number of pending swaps */
		if (v->fbi.swaps_pending > 7)
			result |= 7 << 28;
		else
			result |= v->fbi.swaps_pending << 28;

		/* bit 31 is not used */

		/* eat some cycles since people like polling here */
		activecpu_eat_cycles(1000);
		break;

	/* bit 2 of the initEnable register maps this to dacRead */
	case fbiInit2 :
		if (INITEN_REMAP_INIT_TO_DAC(v->pci.init_enable))
			result = v->dac.read_result;
		break;

	/* return the current scanline for now */
	case vRetrace :
		result = cpu_getscanline();
		break;

	/* reserved area in the TMU read by the Vegas startup sequence */
	case hvRetrace :
		result = 0x200 << 16; /* should be between 0x7b and 0x267 */
		result |= 0x80; /* should be between 0x17 and 0x103 */
		break;

	/* cmdFifo -- Voodoo2 only */
	case cmdFifoRdPtr :
		result = v->fbi.cmdfifo[0].rdptr;

		/* eat some cycles since people like polling here */
		activecpu_eat_cycles(1000);
		break;

	case cmdFifoAMin :
		result = v->fbi.cmdfifo[0].amin;
		break;

	case cmdFifoAMax :
		result = v->fbi.cmdfifo[0].amax;
		break;

	case cmdFifoDepth :
		result = v->fbi.cmdfifo[0].depth;
		break;

	case cmdFifoHoles :
		result = v->fbi.cmdfifo[0].holes;
		break;

	/* all counters are 24-bit only */
	case fbiPixelsIn :
	case fbiChromaFail :
	case fbiZfuncFail :
	case fbiAfuncFail :
	case fbiPixelsOut :
		/* the counters are updated when the triangles are queued, see triangle() */
		result = v->reg[regnum].u;
	/* fall through */
	case fbiTrianglesOut :
		result &= 0xffffff;
		break;
	}

	if (LOG_REGISTERS) {
		int logit = TRUE;

		/* don't log multiple identical status reads from the same address */
		if (regnum == status) {
			offs_t pc = activecpu_get_pc();
			if (pc == v->last_status_pc && result == v->last_status_value)
				logit = FALSE;
			v->last_status_pc = pc;
			v->last_status_value = result;
		}
		if (regnum == cmdFifoRdPtr)
			logit = FALSE;

		if (logit)
			logerror("VOODOO.%d.REG:%s read = %08X\n", v->index, v->regnames[regnum], result);
	}

	return result;
}

/**
 * Handle an LFB read
 */
static UINT32 lfb_r(voodoo_state* v, offs_t offset, int forcefront)
{
	UINT16* buffer;
	UINT32 bufmax;
	UINT32 bufoffs;
	UINT32 data;
	int x, y, scry, destbuf;

	/* read the frame buffer with all the queued rendering */
	voodoo_wait(v);
	if (v->gl_present)
		voodoo_gl_suspend(v);

	/* statistics */
	v->stats.lfb_reads++;

	/* compute X,Y */
	x = (offset << 1) & 0x3fe;
	y = (offset >> 9) & 0x3ff;

	/* select the target buffer */
	destbuf = (v->type >= VOODOO_BANSHEE) ? (!forcefront) : LFBMODE_READ_BUFFER_SELECT(v->reg[lfbMode].u);
	switch (destbuf) {
	case 0 : /* front buffer */
		buffer = v->fbi.rgb[v->fbi.frontbuf];
		bufmax = v->fbi.rgbmax[v->fbi.frontbuf];
		break;

	case 1 : /* back buffer */
		buffer = v->fbi.rgb[v->fbi.backbuf];
		bufmax = v->fbi.rgbmax[v->fbi.backbuf];
		break;

	case 2 : /* aux buffer */
		buffer = v->fbi.aux;
		bufmax = v->fbi.auxmax;
		if (!buffer)
			return 0xffffffff;
		break;

	default : /* reserved */
		return 0xffffffff;
	}

	/* determine the screen Y */
	scry = y;
	if (LFBMODE_Y_ORIGIN(v->reg[lfbMode].u))
		scry = (v->fbi.yorigin - y) & 0x3ff;

	/* advance pointers to the proper row */
	bufoffs = scry * v->fbi.rowpixels + x;
	if (bufoffs >= bufmax)
		return 0xffffffff;

	/* compute the data */
	data = buffer[bufoffs + 0] | (buffer[bufoffs + 1] << 16);

	/* word swapping */
	if (LFBMODE_WORD_SWAP_READS(v->reg[lfbMode].u))
		data = (data << 16) | (data >> 16);

	/* byte swizzling */
	if (LFBMODE_BYTE_SWIZZLE_READS(v->reg[lfbMode].u))
		data = FLIPENDIAN_INT32(data);

	if (LOG_LFB) logerror("VOODOO.%d.LFB:read (%d,%d) = %08X\n", v->index, x, y, data);
	return data;
}

/**
 * Handle a read from the Voodoo
 * memory space
 */
static UINT32 voodoo_r(voodoo_state* v, offs_t offset)
{
	/* if we have something pending, flush the FIFOs up to the current time */
	if (v->pci.op_pending)
		flush_fifos(v, mame_timer_get_time());

	/* target the appropriate location */
	if (!(offset & (0xc00000 / 4)))
		return register_r(v, offset);
	else if (!(offset & (0x800000 / 4)))
		return lfb_r(v, offset, FALSE);

	return 0xffffffff;
}

/**
 * Handle a read from the Banshee
 * I/O space
 */
static UINT32 banshee_agp_r(voodoo_state* v, offs_t offset, UINT32 mem_mask)
{
	UINT32 result;

	offset &= 0x1ff / 4;

	/* switch off the offset */
	switch (offset) {
	case cmdRdPtrL0 :
		result = v->fbi.cmdfifo[0].rdptr;
		break;

	case cmdAMin0 :
		result = v->fbi.cmdfifo[0].amin;
		break;

	case cmdAMax0 :
		result = v->fbi.cmdfifo[0].amax;
		break;

	case cmdFifoDepth0 :
		result = v->fbi.cmdfifo[0].depth;
		break;

	case cmdHoleCnt0 :
		result = v->fbi.cmdfifo[0].holes;
		break;

	case cmdRdPtrL1 :
		result = v->fbi.cmdfifo[1].rdptr;
		break;

	case cmdAMin1 :
		result = v->fbi.cmdfifo[1].amin;
		break;

	case cmdAMax1 :
		result = v->fbi.cmdfifo[1].amax;
		break;

	case cmdFifoDepth1 :
		result = v->fbi.cmdfifo[1].depth;
		break;

	case cmdHoleCnt1 :
		result = v->fbi.cmdfifo[1].holes;
		break;

	default :
		result = v->banshee.agp[offset];
		break;
	}

	if (LOG_REGISTERS)
		logerror("%08X:banshee_r(AGP:%s)\n", activecpu_get_pc(), banshee_agp_reg_name[offset]);
	return result;
}

static UINT32 banshee_r(voodoo_state* v, offs_t offset, UINT32 mem_mask)
{
	UINT32 result = 0xffffffff;

	/* if we have something pending, flush the FIFOs up to the current time */
	if (v->pci.op_pending)
		flush_fifos(v, mame_timer_get_time());

	if (offset < 0x80000 / 4)
		result = banshee_io_r(v, offset, mem_mask);
	else if (offset < 0x100000 / 4)
		result = banshee_agp_r(v, offset, mem_mask);
	else if (offset < 0x200000 / 4)
		logerror("%08X:banshee_r(2D:%X)\n", activecpu_get_pc(), (offset * 4) & 0xfffff);
	else if (offset < 0x600000 / 4)
		result = register_r(v, offset & 0x1fffff / 4);
	else if (offset < 0x800000 / 4)
		logerror("%08X:banshee_r(TEX:%X)\n", activecpu_get_pc(), (offset * 4) & 0x1fffff);
	else if (offset < 0xc00000 / 4)
		logerror("%08X:banshee_r(RES:%X)\n", activecpu_get_pc(), (offset * 4) & 0x3fffff);
	else if (offset < 0x1000000 / 4)
		logerror("%08X:banshee_r(YUV:%X)\n", activecpu_get_pc(), (offset * 4) & 0x3fffff);
	else if (offset < 0x2000000 / 4) {
		UINT8 temp = v->fbi.lfb_stride;
		v->fbi.lfb_stride = 11;
		result = lfb_r(v, offset & 0xffffff / 4, FALSE);
		v->fbi.lfb_stride = temp;
	}
	return result;
}

static UINT32 banshee_fb_r(voodoo_state* v, offs_t offset, UINT32 mem_mask)
{
	UINT32 result = 0xffffffff;

	/* if we have something pending, flush the FIFOs up to the current time */
	if (v->pci.op_pending)
		flush_fifos(v, mame_timer_get_time());

	if (offset < v->fbi.lfb_base) {
		/* read the frame buffer memory with all the queued rendering */
		voodoo_wait(v);
		if (v->gl_present)
			voodoo_gl_suspend(v);
		logerror("%08X:banshee_fb_r(%X)\n", activecpu_get_pc(), offset * 4);
		if (offset * 4 <= v->fbi.mask)
			result = ((UINT32*)v->fbi.ram)[offset];
	} else
		result = lfb_r(v, offset - v->fbi.lfb_base, FALSE);
	return result;
}

static UINT8 banshee_vga_r(voodoo_state* v, offs_t offset)
{
	UINT8 result = 0xff;

	offset &= 0x1f;

	/* switch off the offset */
	switch (offset + 0x3c0) {
	/* attribute access */
	case 0x3c0 :
		if (v->banshee.vga[0x3c1 & 0x1f] < ARRAY_LENGTH(v->banshee.att))
			result = v->banshee.att[v->banshee.vga[0x3c1 & 0x1f]];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_att_r(%X)\n", activecpu_get_pc(), v->banshee.vga[0x3c1 & 0x1f]);
		break;

	/* Input status 0 */
	case 0x3c2 :
		/*
		 * * bit 7 = Interrupt Status. When its value is ?1?, denotes that an interrupt is pending.
		 * * bit 6:5 = Feature Connector. These 2 bits are readable bits from the feature connector.
		 * * bit 4 = Sense. This bit reflects the state of the DAC monitor sense logic.
		 * * bit 3:0 = Reserved. Read back as 0.
		 */
		result = 0x00;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_vga_r(%X)\n", activecpu_get_pc(), 0x300 + offset);
		break;

	/* Sequencer access */
	case 0x3c5 :
		if (v->banshee.vga[0x3c4 & 0x1f] < ARRAY_LENGTH(v->banshee.seq))
			result = v->banshee.seq[v->banshee.vga[0x3c4 & 0x1f]];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_seq_r(%X)\n", activecpu_get_pc(), v->banshee.vga[0x3c4 & 0x1f]);
		break;

	/* Feature control */
	case 0x3ca :
		result = v->banshee.vga[0x3da & 0x1f];
		v->banshee.attff = 0;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_vga_r(%X)\n", activecpu_get_pc(), 0x300 + offset);
		break;

	/* Miscellaneous output */
	case 0x3cc :
		result = v->banshee.vga[0x3c2 & 0x1f];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_vga_r(%X)\n", activecpu_get_pc(), 0x300 + offset);
		break;

	/* Graphics controller access */
	case 0x3cf :
		if (v->banshee.vga[0x3ce & 0x1f] < ARRAY_LENGTH(v->banshee.gc))
			result = v->banshee.gc[v->banshee.vga[0x3ce & 0x1f]];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_gc_r(%X)\n", activecpu_get_pc(), v->banshee.vga[0x3ce & 0x1f]);
		break;

	/* CRTC access */
	case 0x3d5 :
		if (v->banshee.vga[0x3d4 & 0x1f] < ARRAY_LENGTH(v->banshee.crtc))
			result = v->banshee.crtc[v->banshee.vga[0x3d4 & 0x1f]];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_crtc_r(%X)\n", activecpu_get_pc(), v->banshee.vga[0x3d4 & 0x1f]);
		break;

	/* Input status 1 */
	case 0x3da :
		/*
		 * * bit 7:6 = Reserved. These bits read back 0.
		 * * bit 5:4 = Display Status. These 2 bits reflect 2 of the 8 pixel data outputs from the Attribute
		 * *             controller, as determined by the Attribute controller index 0x12 bits 4 and 5.
		 * * bit 3 = Vertical sync Status. A ?1? indicates vertical retrace is in progress.
		 * * bit 2:1 = Reserved. These bits read back 0x2.
		 * * bit 0 = Display Disable. When this bit is 1, either horizontal or vertical display end has occurred,
		 * *             otherwise video data is being displayed.
		 */
		result = 0x04;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_vga_r(%X)\n", activecpu_get_pc(), 0x300 + offset);
		break;

	default :
		result = v->banshee.vga[offset];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_vga_r(%X)\n", activecpu_get_pc(), 0x300 + offset);
		break;
	}
	return result;
}

static UINT32 banshee_io_r(voodoo_state* v, offs_t offset, UINT32 mem_mask)
{
	UINT32 result;

	offset &= 0xff / 4;

	/* switch off the offset */
	switch (offset) {
	case io_status :
		result = register_r(v, 0);
		break;

	case io_dacData :
		result = v->fbi.clut[v->banshee.io[io_dacAddr] & 0x1ff] = v->banshee.io[offset];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_dac_r(%X)\n", activecpu_get_pc(), v->banshee.io[io_dacAddr] & 0x1ff);
		break;

	case io_vgab0 :  case io_vgab4 :  case io_vgab8 :  case io_vgabc :
	case io_vgac0 :  case io_vgac4 :  case io_vgac8 :  case io_vgacc :
	case io_vgad0 :  case io_vgad4 :  case io_vgad8 :  case io_vgadc :
		result = 0;
		if (!(mem_mask & 0x000000ff))
			result |= banshee_vga_r(v, offset * 4 + 0) << 0;
		if (!(mem_mask & 0x0000ff00))
			result |= banshee_vga_r(v, offset * 4 + 1) << 8;
		if (!(mem_mask & 0x00ff0000))
			result |= banshee_vga_r(v, offset * 4 + 2) << 16;
		if (!(mem_mask & 0xff000000))
			result |= banshee_vga_r(v, offset * 4 + 3) << 24;
		break;

	default :
		result = v->banshee.io[offset];
		if (LOG_REGISTERS)
			logerror("%08X:banshee_io_r(%s)\n", activecpu_get_pc(), banshee_io_reg_name[offset]);
		break;
	}

	return result;
}

static UINT32 banshee_rom_r(voodoo_state* v, offs_t offset, UINT32 mem_mask)
{
	logerror("%08X:banshee_rom_r(%X)\n", activecpu_get_pc(), offset * 4);
	return 0xffffffff;
}

static void banshee_agp_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	offset &= 0x1ff / 4;

	/* switch off the offset */
	switch (offset) {
	case cmdBaseAddr0 :
		COMBINE_DATA(&v->banshee.agp[offset]);
		v->fbi.cmdfifo[0].base = (data & 0xffffff) << 12;
		v->fbi.cmdfifo[0].end = v->fbi.cmdfifo[0].base + (((v->banshee.agp[cmdBaseSize0] & 0xff) + 1) << 12);
		break;

	case cmdBaseSize0 :
		COMBINE_DATA(&v->banshee.agp[offset]);
		v->fbi.cmdfifo[0].end = v->fbi.cmdfifo[0].base + (((v->banshee.agp[cmdBaseSize0] & 0xff) + 1) << 12);
		v->fbi.cmdfifo[0].enable = (data >> 8) & 1;
		v->fbi.cmdfifo[0].count_holes = (~data >> 10) & 1;
		break;

	case cmdBump0 :
		fatalerror("cmdBump0");
		break;

	case cmdRdPtrL0 :
		v->fbi.cmdfifo[0].rdptr = data;
		break;

	case cmdAMin0 :
		v->fbi.cmdfifo[0].amin = data;
		break;

	case cmdAMax0 :
		v->fbi.cmdfifo[0].amax = data;
		break;

	case cmdFifoDepth0 :
		v->fbi.cmdfifo[0].depth = data;
		break;

	case cmdHoleCnt0 :
		v->fbi.cmdfifo[0].holes = data;
		break;

	case cmdBaseAddr1 :
		COMBINE_DATA(&v->banshee.agp[offset]);
		v->fbi.cmdfifo[1].base = (data & 0xffffff) << 12;
		v->fbi.cmdfifo[1].end = v->fbi.cmdfifo[1].base + (((v->banshee.agp[cmdBaseSize1] & 0xff) + 1) << 12);
		break;

	case cmdBaseSize1 :
		COMBINE_DATA(&v->banshee.agp[offset]);
		v->fbi.cmdfifo[1].end = v->fbi.cmdfifo[1].base + (((v->banshee.agp[cmdBaseSize1] & 0xff) + 1) << 12);
		v->fbi.cmdfifo[1].enable = (data >> 8) & 1;
		v->fbi.cmdfifo[1].count_holes = (~data >> 10) & 1;
		break;

	case cmdBump1 :
		fatalerror("cmdBump1");
		break;

	case cmdRdPtrL1 :
		v->fbi.cmdfifo[1].rdptr = data;
		break;

	case cmdAMin1 :
		v->fbi.cmdfifo[1].amin = data;
		break;

	case cmdAMax1 :
		v->fbi.cmdfifo[1].amax = data;
		break;

	case cmdFifoDepth1 :
		v->fbi.cmdfifo[1].depth = data;
		break;

	case cmdHoleCnt1 :
		v->fbi.cmdfifo[1].holes = data;
		break;

	default :
		COMBINE_DATA(&v->banshee.agp[offset]);
		break;
	}

	if (LOG_REGISTERS)
		logerror("%08X:banshee_w(AGP:%s) = %08X & %08X\n", activecpu_get_pc(), banshee_agp_reg_name[offset], data, ~mem_mask);
}

static void banshee_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	/* if we have something pending, flush the FIFOs up to the current time */
	if (v->pci.op_pending)
		flush_fifos(v, mame_timer_get_time());

	if (offset < 0x80000 / 4)
		banshee_io_w(v, offset, data, mem_mask);
	else if (offset < 0x100000 / 4)
		banshee_agp_w(v, offset, data, mem_mask);
	else if (offset < 0x200000 / 4)
		logerror("%08X:banshee_w(2D:%X) = %08X & %08X\n", activecpu_get_pc(), (offset * 4) & 0xfffff, data, ~mem_mask);
	else if (offset < 0x600000 / 4) {
		/* bit 20 swaps the bytes, bit 21 selects the alternate register map */
		offset -= 0x200000 / 4;
		if (offset & 0x100000 / 4)
			data = FLIPENDIAN_INT32(data);
		register_w(v, offset, data);
	} else if (offset < 0x800000 / 4)
		logerror("%08X:banshee_w(TEX:%X) = %08X & %08X\n", activecpu_get_pc(), (offset * 4) & 0x1fffff, data, ~mem_mask);
	else if (offset < 0xc00000 / 4)
		logerror("%08X:banshee_w(RES:%X) = %08X & %08X\n", activecpu_get_pc(), (offset * 4) & 0x3fffff, data, ~mem_mask);
	else if (offset < 0x1000000 / 4)
		logerror("%08X:banshee_w(YUV:%X) = %08X & %08X\n", activecpu_get_pc(), (offset * 4) & 0x3fffff, data, ~mem_mask);
	else if (offset < 0x2000000 / 4) {
		UINT8 temp = v->fbi.lfb_stride;
		v->fbi.lfb_stride = 11;
		lfb_w(v, offset & 0xffffff / 4, data, mem_mask, FALSE);
		v->fbi.lfb_stride = temp;
	}
}

static void banshee_fb_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	UINT32 addr = offset * 4;

	/* if we have something pending, flush the FIFOs up to the current time */
	if (v->pci.op_pending)
		flush_fifos(v, mame_timer_get_time());

	if (offset < v->fbi.lfb_base) {
		if (v->fbi.cmdfifo[0].enable && addr >= v->fbi.cmdfifo[0].base && addr < v->fbi.cmdfifo[0].end)
			cmdfifo_w(v, &v->fbi.cmdfifo[0], (addr - v->fbi.cmdfifo[0].base) / 4, data);
		else if (v->fbi.cmdfifo[1].enable && addr >= v->fbi.cmdfifo[1].base && addr < v->fbi.cmdfifo[1].end)
			cmdfifo_w(v, &v->fbi.cmdfifo[1], (addr - v->fbi.cmdfifo[1].base) / 4, data);
		else {
			/* the direct writes are ordered with the queued rendering */
			voodoo_wait(v);
			if (offset * 4 <= v->fbi.mask) {
				if (v->gl_active)
					voodoo_gl_memory_write(v, offset * 4, 4);
				COMBINE_DATA(&((UINT32*)v->fbi.ram)[offset]);
			}
			logerror("%08X:banshee_fb_w(%X) = %08X & %08X\n", activecpu_get_pc(), offset * 4, data, ~mem_mask);
		}
	} else
		lfb_w(v, offset - v->fbi.lfb_base, data, mem_mask, FALSE);
}

static void banshee_vga_w(voodoo_state* v, offs_t offset, UINT8 data)
{
	offset &= 0x1f;

	/* switch off the offset */
	switch (offset + 0x3c0) {
	/* attribute access */
	case 0x3c0 :
	case 0x3c1 :
		if (v->banshee.attff == 0) {
			v->banshee.vga[0x3c1 & 0x1f] = data;
			if (LOG_REGISTERS)
				logerror("%08X:banshee_vga_w(%X) = %02X\n", activecpu_get_pc(), 0x3c0 + offset, data);
		} else {
			if (v->banshee.vga[0x3c1 & 0x1f] < ARRAY_LENGTH(v->banshee.att))
				v->banshee.att[v->banshee.vga[0x3c1 & 0x1f]] = data;
			if (LOG_REGISTERS)
				logerror("%08X:banshee_att_w(%X) = %02X\n", activecpu_get_pc(), v->banshee.vga[0x3c1 & 0x1f], data);
		}
		v->banshee.attff ^= 1;
		break;

	/* Sequencer access */
	case 0x3c5 :
		if (v->banshee.vga[0x3c4 & 0x1f] < ARRAY_LENGTH(v->banshee.seq))
			v->banshee.seq[v->banshee.vga[0x3c4 & 0x1f]] = data;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_seq_w(%X) = %02X\n", activecpu_get_pc(), v->banshee.vga[0x3c4 & 0x1f], data);
		break;

	/* Graphics controller access */
	case 0x3cf :
		if (v->banshee.vga[0x3ce & 0x1f] < ARRAY_LENGTH(v->banshee.gc))
			v->banshee.gc[v->banshee.vga[0x3ce & 0x1f]] = data;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_gc_w(%X) = %02X\n", activecpu_get_pc(), v->banshee.vga[0x3ce & 0x1f], data);
		break;

	/* CRTC access */
	case 0x3d5 :
		if (v->banshee.vga[0x3d4 & 0x1f] < ARRAY_LENGTH(v->banshee.crtc))
			v->banshee.crtc[v->banshee.vga[0x3d4 & 0x1f]] = data;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_crtc_w(%X) = %02X\n", activecpu_get_pc(), v->banshee.vga[0x3d4 & 0x1f], data);
		break;

	default :
		v->banshee.vga[offset] = data;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_vga_w(%X) = %02X\n", activecpu_get_pc(), 0x3c0 + offset, data);
		break;
	}
}

static void banshee_io_w(voodoo_state* v, offs_t offset, UINT32 data, UINT32 mem_mask)
{
	UINT32 old;

	offset &= 0xff / 4;
	old = v->banshee.io[offset];

	/* switch off the offset */
	switch (offset) {
	case io_vidProcCfg :
		COMBINE_DATA(&v->banshee.io[offset]);
		if ((v->banshee.io[offset] ^ old) & 0x2800)
			v->fbi.clut_dirty = TRUE;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_io_w(%s) = %08X & %08X\n", activecpu_get_pc(), banshee_io_reg_name[offset], data, ~mem_mask);
		break;

	case io_dacData :
		COMBINE_DATA(&v->banshee.io[offset]);
		if (v->banshee.io[offset] != v->fbi.clut[v->banshee.io[io_dacAddr] & 0x1ff]) {
			v->fbi.clut[v->banshee.io[io_dacAddr] & 0x1ff] = v->banshee.io[offset];
			v->fbi.clut_dirty = TRUE;
		}
		if (LOG_REGISTERS)
			logerror("%08X:banshee_dac_w(%X) = %08X & %08X\n", activecpu_get_pc(), v->banshee.io[io_dacAddr] & 0x1ff, data, ~mem_mask);
		break;

	case io_miscInit0 :
		COMBINE_DATA(&v->banshee.io[offset]);
		v->fbi.yorigin = (data >> 18) & 0xfff;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_io_w(%s) = %08X & %08X\n", activecpu_get_pc(), banshee_io_reg_name[offset], data, ~mem_mask);
		break;

	case io_vidScreenSize :
		/* warning: this is a hack for now! We should really compute the screen size */
		/* from the CRTC registers */
		COMBINE_DATA(&v->banshee.io[offset]);
		if (data & 0xfff)
			v->fbi.width = data & 0xfff;
		if (data & 0xfff000)
			v->fbi.height = (data >> 12) & 0xfff;
		if (!voodoo_fixed_screen[v->index])
			set_visible_area(0, v->fbi.width - 1, 0, v->fbi.height - 1);
		timer_adjust_ptr(v->fbi.vblank_timer, cpu_getscanlinetime(v->fbi.height), TIME_NEVER);
		if (LOG_REGISTERS)
			logerror("%08X:banshee_io_w(%s) = %08X & %08X\n", activecpu_get_pc(), banshee_io_reg_name[offset], data, ~mem_mask);
		break;

	case io_lfbMemoryConfig :
		v->fbi.lfb_base = (data & 0x1fff) << 10;
		v->fbi.lfb_stride = ((data >> 13) & 7) + 9;
		if (LOG_REGISTERS)
			logerror("%08X:banshee_io_w(%s) = %08X & %08X\n", activecpu_get_pc(), banshee_io_reg_name[offset], data, ~mem_mask);
		break;

	case io_vgab0 :  case io_vgab4 :  case io_vgab8 :  case io_vgabc :
	case io_vgac0 :  case io_vgac4 :  case io_vgac8 :  case io_vgacc :
	case io_vgad0 :  case io_vgad4 :  case io_vgad8 :  case io_vgadc :
		if (!(mem_mask & 0x000000ff))
			banshee_vga_w(v, offset * 4 + 0, data >> 0);
		if (!(mem_mask & 0x0000ff00))
			banshee_vga_w(v, offset * 4 + 1, data >> 8);
		if (!(mem_mask & 0x00ff0000))
			banshee_vga_w(v, offset * 4 + 2, data >> 16);
		if (!(mem_mask & 0xff000000))
			banshee_vga_w(v, offset * 4 + 3, data >> 24);
		break;

	default :
		COMBINE_DATA(&v->banshee.io[offset]);
		if (LOG_REGISTERS)
			logerror("%08X:banshee_io_w(%s) = %08X & %08X\n", activecpu_get_pc(), banshee_io_reg_name[offset], data, ~mem_mask);
		break;
	}
}

/* bytes per pixel of the 2D surface formats */
static const UINT8 banshee_blt_bpp[16] = { 1, 1, 1, 2, 3, 4, 1, 1, 2, 2, 1, 1, 1, 1, 1, 1 };

/**
 * Copy a rectangle inside the frame buffer memory
 */
static void banshee_screen_to_screen(voodoo_state* v, INT32 srcx, INT32 srcy)
{
	const UINT32* reg = v->banshee.blt;
	UINT32 cmd = reg[blt2dCommand];
	UINT32 srcaddr = reg[blt2dSrcBaseAddr];
	UINT32 dstaddr = reg[blt2dDstBaseAddr];
	UINT32 srcfmt = reg[blt2dSrcFormat];
	UINT32 dstfmt = reg[blt2dDstFormat];
	UINT32 clipmin = reg[(cmd & (1 << 23)) ? blt2dClip1Min : blt2dClip0Min];
	UINT32 clipmax = reg[(cmd & (1 << 23)) ? blt2dClip1Max : blt2dClip0Max];
	INT32 width = reg[blt2dDstSize] & 0xfff;
	INT32 height = (reg[blt2dDstSize] >> 16) & 0xfff;
	INT32 bpp = banshee_blt_bpp[(dstfmt >> 16) & 7];
	int left = (cmd >> 14) & 1;
	int up = (cmd >> 15) & 1;
	UINT8 rop = cmd >> 24;
	INT32 srcstride, dststride;
	INT32 dstx, dsty, x0, y0, x1, y1, span, i, b;
	UINT8 r0, r1, r2, r3;

	if (banshee_blt_bpp[(srcfmt >> 16) & 15] != bpp || width == 0 || height == 0) {
		logerror("Unsupported 2D screen to screen: src format %08X, dst format %08X, %dx%d\n", srcfmt, dstfmt, width, height);
		return;
	}

	/*
	 * The stride of a tiled surface is in tiles of 128 bytes. The 3D side stores
	 * the tiled color buffers linearly with that stride, so they are linear also
	 * here.
	 */
	srcstride = (srcaddr & 0x80000000) ? (srcfmt & 0x7f) * 128 : (srcfmt & 0x3fff);
	dststride = (dstaddr & 0x80000000) ? (dstfmt & 0x7f) * 128 : (dstfmt & 0x3fff);
	srcaddr &= 0xffffff;
	dstaddr &= 0xffffff;

	/* with a negative direction the coordinates are the ones of the opposite edge */
	dstx = v->banshee.blt_dst_x;
	dsty = v->banshee.blt_dst_y;
	if (left) {
		srcx -= width - 1;
		dstx -= width - 1;
	}
	if (up) {
		srcy -= height - 1;
		dsty -= height - 1;
	}

	/* clip the destination, and move the source with it */
	x0 = MAX(dstx, (INT32)(clipmin & 0xfff));
	y0 = MAX(dsty, (INT32)((clipmin >> 16) & 0xfff));
	x1 = MIN(dstx + width, (INT32)(clipmax & 0xfff));
	y1 = MIN(dsty + height, (INT32)((clipmax >> 16) & 0xfff));
	srcx += x0 - dstx;
	srcy += y0 - dsty;
	span = (x1 - x0) * bpp;

	/* raster operation of source and destination, with the pattern at 0 */
	r0 = (rop & 1) ? 0xff : 0;
	r1 = (rop & 2) ? 0xff : 0;
	r2 = (rop & 4) ? 0xff : 0;
	r3 = (rop & 8) ? 0xff : 0;

	if (v->gl_active && span > 0 && y1 > y0) {
		/* the copies of what is drawn by OpenGL are done there, if not they change the memory */
		if (bpp == 2 && rop == 0xcc
			&& voodoo_gl_copy(v, srcaddr, srcstride, srcx, srcy, dstaddr, dststride, x0, y0, x1 - x0, y1 - y0))
			goto done;
		voodoo_gl_memory_write(v, dstaddr + y0 * dststride, (y1 - y0) * dststride);
	}

	/* the rows go in the direction of the command, to copy the overlapped rectangles */
	for (i = 0; i < y1 - y0 && span > 0; ++i) {
		INT32 row = up ? y1 - y0 - 1 - i : i;
		INT64 srcrow = (INT64)srcaddr + (INT64)(srcy + row) * srcstride + srcx * bpp;
		INT64 dstrow = (INT64)dstaddr + (INT64)(y0 + row) * dststride + x0 * bpp;
		const UINT8* s;
		UINT8* d;

		if (srcrow < 0 || srcrow + span > (INT64)v->fbi.mask + 1 || dstrow + span > (INT64)v->fbi.mask + 1)
			continue;

		s = (UINT8*)v->fbi.ram + srcrow;
		d = (UINT8*)v->fbi.ram + dstrow;
		if (rop == 0xcc)
			memmove(d, s, span);
		else
			for (b = 0; b < span; ++b) {
				INT32 k = left ? span - 1 - b : b;
				UINT8 src = s[k];
				UINT8 dst = d[k];
				d[k] = (~src & ~dst & r0) | (~src & dst & r1) | (src & ~dst & r2) | (src & dst & r3);
			}
	}

done:
	/* move the destination after the command */
	if (cmd & (1 << 10))
		v->banshee.blt_dst_x += left ? -width : width;
	if (cmd & (1 << 11))
		v->banshee.blt_dst_y += up ? -height : height;
}

/**
 * Copy a word of the host to the frame buffer memory
 */
static void banshee_host_to_screen(voodoo_state* v, UINT32 data)
{
	const UINT32* reg = v->banshee.blt;
	INT32 bpp = banshee_blt_bpp[(reg[blt2dDstFormat] >> 16) & 7];
	UINT32 addr = (reg[blt2dDstBaseAddr] & 0xffffff) + v->banshee.blt_dst_y * (reg[blt2dDstFormat] & 0x3fff) + v->banshee.blt_dst_x * bpp;

	/* 24 bits per pixel are not supported */
	if (bpp != 3 && addr + 3 <= v->fbi.mask) {
		UINT8* d = (UINT8*)v->fbi.ram + addr;
		int swap = bpp - 1;
		int i;

		if (v->gl_active)
			voodoo_gl_memory_write(v, addr, 4);
		for (i = 0; i < 4; ++i)
			d[i ^ swap] = data >> (8 * i);
	}

	v->banshee.blt_dst_x += (bpp == 1) ? 4 : (bpp == 2) ? 2 : 1;
	if (v->banshee.blt_dst_x >= (INT32)(reg[blt2dDstSize] & 0xfff)) {
		v->banshee.blt_dst_x = 0;
		++v->banshee.blt_dst_y;
	}
}

/**
 * Write a 2D register of the Banshee
 */
static INT32 banshee_2d_w(voodoo_state* v, offs_t offset, UINT32 data)
{
	offset &= 0x7f;
	v->banshee.blt[offset] = data;

	if (offset == blt2dCommand) {
		v->banshee.blt_cmd = data & 0xf;
		v->banshee.blt_dst_x = v->banshee.blt[blt2dDstXY] & 0xfff;
		v->banshee.blt_dst_y = (v->banshee.blt[blt2dDstXY] >> 16) & 0xfff;
	} else if (offset >= blt2dLaunch && offset < blt2dLaunch + 0x20) {
		/* the 2D engine works on the rendered frame buffer */
		voodoo_wait(v);

		switch (v->banshee.blt_cmd) {
		case 0 : /* wait for idle */
			break;
		case 1 :
			banshee_screen_to_screen(v, data & 0xfff, (data >> 16) & 0xfff);
			break;
		case 3 :
			banshee_host_to_screen(v, data);
			break;
		default :
			logerror("Unsupported 2D command %d\n", v->banshee.blt_cmd);
			break;
		}
	}

	return 1;
}

static INT32 fastfill(voodoo_state* v)
{
	int sx = (v->reg[clipLeftRight].u >> 16) & 0x3ff;
	int ex = (v->reg[clipLeftRight].u >> 0) & 0x3ff;
	int sy = (v->reg[clipLowYHighY].u >> 16) & 0x3ff;
	int ey = (v->reg[clipLowYHighY].u >> 0) & 0x3ff;
	UINT16* drawbuf = NULL;
	poly_extra_data* extra;
	int x, y;

	/* if we're not clearing either, take no time */
	if (!FBZMODE_RGB_BUFFER_MASK(v->reg[fbzMode].u) &&
		!FBZMODE_AUX_BUFFER_MASK(v->reg[fbzMode].u))
		return 0;

	/* determine the draw buffer */
	if (FBZMODE_RGB_BUFFER_MASK(v->reg[fbzMode].u)) {
		int destbuf = (v->type >= VOODOO_BANSHEE) ? 1 : FBZMODE_DRAW_BUFFER(v->reg[fbzMode].u);
		switch (destbuf) {
		case 0 : /* front buffer */
			drawbuf = v->fbi.rgb[v->fbi.frontbuf];
			v->front_drawn = TRUE;
			break;

		case 1 : /* back buffer */
			drawbuf = v->fbi.rgb[v->fbi.backbuf];
			break;

		default : /* reserved */
			return 0;
		}
	}

	if (v->gl_active) {
		voodoo_gl_fastfill(v, drawbuf == v->fbi.rgb[v->fbi.frontbuf] ? v->fbi.frontbuf : v->fbi.backbuf);
		if (drawbuf)
			v->reg[fbiPixelsOut].u += (ey - sy) * (ex - sx);
		return ((ey - sy) * (ex - sx)) / 2;
	}

	if (v->type >= VOODOO_BANSHEE)
		banshee_target_wait(v, drawbuf);

	extra = poly_get_extra_data(v->poly);
	setup_extra_regs(v, extra);

	/* determine the dither pattern */
	if (drawbuf) {
		for (y = 0; y < 4; y++)
			for (x = 0; x < 4; x++) {
				int r = RGB_RED(v->reg[color1].u);
				int g = RGB_GREEN(v->reg[color1].u);
				int b = RGB_BLUE(v->reg[color1].u);

				APPLY_DITHER(v->reg[fbzMode].u, x, y, r, g, b);
				extra->dither[y * 4 + x] = ((r & 0xf8) << 8) | ((g & 0xfc) << 3) | ((b & 0xf8) >> 3);
			}

		/* track pixel writes to the frame buffer regardless of mask */
		v->reg[fbiPixelsOut].u += (ey - sy) * (ex - sx);
	}

	/* queue the fill as scanlines; an empty rectangle fills nothing */
	if (sx < ex && sy < ey) {
		for (y = sy; y < ey; y++) {
			v->extents[y - sy].startx = sx;
			v->extents[y - sy].stopx = ex;
		}
		poly_render_triangle_custom(v->poly, drawbuf, NULL, raster_fastfill, sy, ey - sy, v->extents);
		v->pending = TRUE;
	}

	/* 2 pixels per clock */
	return ((ey - sy) * (ex - sx)) / 2;
}

static INT32 swapbuffer(voodoo_state* v, UINT32 data)
{
	/* set the don't swap value for Voodoo 2 */
	v->fbi.vblank_swap_pending = TRUE;
	v->fbi.vblank_swap = (data >> 1) & 0xff;
	v->fbi.vblank_dont_swap = (data >> 9) & 1;

	/* if we're not syncing to the retrace, process the command immediately */
	if (!(data & 1)) {
		swap_buffers(v);
		return 0;
	}

	/* determine how many cycles to wait; we deliberately overshoot here because */
	/* the final count gets updated on the VBLANK */
	return (v->fbi.vblank_swap + 1) * v->freq / 30;
}

/**
 * Compute the scanline extents of the current triangle in v->extents with
 * the integer edge walking of the original rasterizers, so the covered
 * pixels don't change. Returns the number of pixels.
 */
static INT32 compute_triangle_extents(voodoo_state* v, INT32* pstarty, INT32* pnumscan)
{
	INT32 dxdy_minmid, dxdy_minmax, dxdy_midmax;
	INT32 minx, miny, midx, midy, maxx, maxy;
	INT32 starty, stopy, y;
	INT32 pixels = 0;

	/* sort the vertices */
	if (v->fbi.ay <= v->fbi.by) {
		if (v->fbi.by <= v->fbi.cy) {
			minx = v->fbi.ax; miny = v->fbi.ay;
			midx = v->fbi.bx; midy = v->fbi.by;
			maxx = v->fbi.cx; maxy = v->fbi.cy;
		} else if (v->fbi.ay <= v->fbi.cy) {
			minx = v->fbi.ax; miny = v->fbi.ay;
			midx = v->fbi.cx; midy = v->fbi.cy;
			maxx = v->fbi.bx; maxy = v->fbi.by;
		} else {
			minx = v->fbi.cx; miny = v->fbi.cy;
			midx = v->fbi.ax; midy = v->fbi.ay;
			maxx = v->fbi.bx; maxy = v->fbi.by;
		}
	} else {
		if (v->fbi.ay <= v->fbi.cy) {
			minx = v->fbi.bx; miny = v->fbi.by;
			midx = v->fbi.ax; midy = v->fbi.ay;
			maxx = v->fbi.cx; maxy = v->fbi.cy;
		} else if (v->fbi.by <= v->fbi.cy) {
			minx = v->fbi.bx; miny = v->fbi.by;
			midx = v->fbi.cx; midy = v->fbi.cy;
			maxx = v->fbi.ax; maxy = v->fbi.ay;
		} else {
			minx = v->fbi.cx; miny = v->fbi.cy;
			midx = v->fbi.bx; midy = v->fbi.by;
			maxx = v->fbi.ax; maxy = v->fbi.ay;
		}
	}

	/* compute the slopes as 16.16 numbers */
	dxdy_minmid = (miny == midy) ? 0 : ((midx - minx) << 16) / (midy - miny);
	dxdy_minmax = (miny == maxy) ? 0 : ((maxx - minx) << 16) / (maxy - miny);
	dxdy_midmax = (midy == maxy) ? 0 : ((maxx - midx) << 16) / (maxy - midy);

	/* clamp to full pixels */
	starty = (miny + 7) >> 4;
	stopy = (maxy + 7) >> 4;

	/* loop in Y */
	for (y = starty; y < stopy; y++) {
		poly_extent* extent = &v->extents[y - starty];
		INT32 fully = (y << 4) + 8;
		INT32 startx, stopx;

		/* compute X endpoints */
		startx = minx + (((fully - miny) * dxdy_minmax) >> 16);
		if (fully < midy)
			stopx = minx + (((fully - miny) * dxdy_minmid) >> 16);
		else
			stopx = midx + (((fully - midy) * dxdy_midmax) >> 16);

		/* clamp to full pixels */
		startx = (startx + 7) >> 4;
		stopx = (stopx + 7) >> 4;

		/* force start < stop */
		if (startx > stopx) {
			INT32 temp = startx;
			startx = stopx;
			stopx = temp;
		}

		extent->startx = startx;
		extent->stopx = stopx;
		pixels += stopx - startx;
	}

	*pstarty = starty;
	*pnumscan = stopy > starty ? stopy - starty : 0;
	return pixels;
}

static INT32 triangle(voodoo_state* v)
{
	poly_extra_data serial_extra;
	poly_extra_data* extra;
	raster_info* info;
	int texcount = 0;
	UINT16* drawbuf;
	int destbuf;
	INT32 starty, numscan, pixels;
	int serial;

	profiler_mark(PROFILER_USER2);

	/* perform subpixel adjustments */
	if (FBZCP_CCA_SUBPIXEL_ADJUST(v->reg[fbzColorPath].u)) {
		INT32 dx = 8 - (v->fbi.ax & 15);
		INT32 dy = 8 - (v->fbi.ay & 15);

		v->fbi.startr += (dy * v->fbi.drdy + dx * v->fbi.drdx) >> 4;
		v->fbi.startg += (dy * v->fbi.dgdy + dx * v->fbi.dgdx) >> 4;
		v->fbi.startb += (dy * v->fbi.dbdy + dx * v->fbi.dbdx) >> 4;
		v->fbi.starta += (dy * v->fbi.dady + dx * v->fbi.dadx) >> 4;
		v->fbi.startw += (dy * v->fbi.dwdy + dx * v->fbi.dwdx) >> 4;
		v->fbi.startz += fixed_mul_shift(dy, v->fbi.dzdy, 4) + fixed_mul_shift(dx, v->fbi.dzdx, 4);

		v->tmu[0].startw += (dy * v->tmu[0].dwdy + dx * v->tmu[0].dwdx) >> 4;
		v->tmu[0].starts += (dy * v->tmu[0].dsdy + dx * v->tmu[0].dsdx) >> 4;
		v->tmu[0].startt += (dy * v->tmu[0].dtdy + dx * v->tmu[0].dtdx) >> 4;

		if (v->chipmask & 0x04) {
			v->tmu[1].startw += (dy * v->tmu[1].dwdy + dx * v->tmu[1].dwdx) >> 4;
			v->tmu[1].starts += (dy * v->tmu[1].dsdy + dx * v->tmu[1].dsdx) >> 4;
			v->tmu[1].startt += (dy * v->tmu[1].dtdy + dx * v->tmu[1].dtdx) >> 4;
		}
	}

	/* determine the draw buffer */
	destbuf = (v->type >= VOODOO_BANSHEE) ? 1 : FBZMODE_DRAW_BUFFER(v->reg[fbzMode].u);
	switch (destbuf) {
	case 0 : /* front buffer */
		drawbuf = v->fbi.rgb[v->fbi.frontbuf];
		v->front_drawn = TRUE;
		break;

	case 1 : /* back buffer */
		drawbuf = v->fbi.rgb[v->fbi.backbuf];
		break;

	default : /* reserved */
		return TRIANGLE_SETUP_CLOCKS;
	}

	/* set up the textures */
	texcount = 0;
	if (!FBIINIT3_DISABLE_TMUS(v->reg[fbiInit3].u) && FBZCP_TEXTURE_ENABLE(v->reg[fbzColorPath].u)) {
		texcount = 1;
		prepare_tmu(v, &v->tmu[0]);
		v->stats.texture_mode[TEXMODE_FORMAT(v->tmu[0].reg[textureMode].u)]++;

		/* see if we need to deal with a second TMU */
		if (v->chipmask & 0x04) {
			texcount = 2;
			prepare_tmu(v, &v->tmu[1]);
			v->stats.texture_mode[TEXMODE_FORMAT(v->tmu[1].reg[textureMode].u)]++;
		}
	}

	/* find a rasterizer that matches our current state */
	info = find_rasterizer(v, texcount);

	if (v->gl_active) {
		voodoo_gl_triangle(v, destbuf ? v->fbi.backbuf : v->fbi.frontbuf, info->eff_tex_mode_0, info->eff_tex_mode_1);
		/* the same timing of the software rendering */
		pixels = compute_triangle_extents(v, &starty, &numscan);
		v->reg[fbiPixelsIn].u += pixels;
		v->reg[fbiPixelsOut].u += pixels;
		v->reg[fbiTrianglesOut].u++;
		profiler_mark(PROFILER_END);
		return TRIANGLE_SETUP_CLOCKS + pixels;
	}

	serial = FALSE;
	if (v->type >= VOODOO_BANSHEE) {
		if (info->eff_tex_mode_0 != TEXMODE_NONE)
			texture_wait(v, &v->tmu[0]);
		if (info->eff_tex_mode_1 != TEXMODE_NONE)
			texture_wait(v, &v->tmu[1]);
		banshee_target_wait(v, drawbuf);
		/* a triangle that reads what it draws depends on the order of its rows */
		if (info->eff_tex_mode_0 != TEXMODE_NONE)
			serial |= texture_sample(v, &v->tmu[0]);
		if (info->eff_tex_mode_1 != TEXMODE_NONE)
			serial |= texture_sample(v, &v->tmu[1]);
	}

	/*
	 * The rotating stipple advances the register at every pixel, so the
	 * result depends on the pixel order. Render these triangles serially,
	 * after the queued ones, with the register rotated in place.
	 */
	serial |= FBZMODE_ENABLE_STIPPLE(v->reg[fbzMode].u) && FBZMODE_STIPPLE_PATTERN(v->reg[fbzMode].u) == 0;
	if (serial) {
		voodoo_wait(v);
		extra = &serial_extra;
	} else
		extra = poly_get_extra_data(v->poly);

	/* sample all the parameters, the registers can change before the rendering */
	setup_extra_regs(v, extra);
	extra->ax = v->fbi.ax;
	extra->ay = v->fbi.ay;
	extra->startr = v->fbi.startr;
	extra->startg = v->fbi.startg;
	extra->startb = v->fbi.startb;
	extra->starta = v->fbi.starta;
	extra->startz = v->fbi.startz;
	extra->startw = v->fbi.startw;
	extra->drdx = v->fbi.drdx;
	extra->dgdx = v->fbi.dgdx;
	extra->dbdx = v->fbi.dbdx;
	extra->dadx = v->fbi.dadx;
	extra->dzdx = v->fbi.dzdx;
	extra->dwdx = v->fbi.dwdx;
	extra->drdy = v->fbi.drdy;
	extra->dgdy = v->fbi.dgdy;
	extra->dbdy = v->fbi.dbdy;
	extra->dady = v->fbi.dady;
	extra->dzdy = v->fbi.dzdy;
	extra->dwdy = v->fbi.dwdy;
	/*
	 * Only the TMUs that run are sampled and captured, as the others don't
	 * read their textures and lookups. The generic rasterizers read the
	 * normalized texture modes, with TEXMODE_NONE for the TMUs that don't
	 * run; the normalization keeps the behavior of the texture pipeline.
	 */
	if (info->eff_tex_mode_0 != TEXMODE_NONE) {
		setup_extra_tmu(&extra->tmu[0], &v->tmu[0], info->eff_tex_mode_0);
		capture_tmu(&v->tmu[0]);
	}
	if (info->eff_tex_mode_1 != TEXMODE_NONE) {
		setup_extra_tmu(&extra->tmu[!info->swap_tmu], &v->tmu[1], info->eff_tex_mode_1);
		capture_tmu(&v->tmu[1]);
	}

	pixels = compute_triangle_extents(v, &starty, &numscan);

	/*
	 * The pixel counters are estimated here, so the rasterizers don't count
	 * and the reads don't wait for the rendering: all the covered pixels go
	 * in and out, as if none failed the clipping, stipple, chroma key,
	 * alpha and depth tests, whose counters stay unchanged.
	 */
	v->reg[fbiPixelsIn].u += pixels;
	v->reg[fbiPixelsOut].u += pixels;
	v->stats.total_pixels_in += pixels;
	v->stats.total_pixels_out += pixels;

	if (serial) {
		INT32 i;

		/* the queue is empty, render the scanlines here in order */
		for (i = 0; i < numscan; ++i)
			(*info->callback)(drawbuf, starty + i, &v->extents[i], extra, 0);
		v->pending = TRUE;
	} else if (numscan > 0) {
		poly_render_triangle_custom(v->poly, drawbuf, NULL, info->callback, starty, numscan, v->extents);
		v->pending = TRUE;
	}

	info->polys++;
	info->hits += pixels;

	/* update stats */
	v->reg[fbiTrianglesOut].u++;

	if (LOG_REGISTERS) logerror("cycles = %d\n", TRIANGLE_SETUP_CLOCKS + pixels);

	/* update stats */
	v->stats.total_triangles++;

	profiler_mark(PROFILER_END);

	/* 1 pixel per clock, plus some setup time */
	return TRIANGLE_SETUP_CLOCKS + pixels;
}

static INT32 begin_triangle(voodoo_state* v)
{
	setup_vertex* sv = &v->fbi.svert[2];

	/* extract all the data from registers */
	sv->x = v->reg[sVx].f;
	sv->y = v->reg[sVy].f;
	sv->wb = v->reg[sWb].f;
	sv->w0 = v->reg[sWtmu0].f;
	sv->s0 = v->reg[sS_W0].f;
	sv->t0 = v->reg[sT_W0].f;
	sv->w1 = v->reg[sWtmu1].f;
	sv->s1 = v->reg[sS_Wtmu1].f;
	sv->t1 = v->reg[sT_Wtmu1].f;
	sv->a = v->reg[sAlpha].f;
	sv->r = v->reg[sRed].f;
	sv->g = v->reg[sGreen].f;
	sv->b = v->reg[sBlue].f;

	/* spread it across all three verts and reset the count */
	v->fbi.svert[0] = v->fbi.svert[1] = v->fbi.svert[2];
	v->fbi.sverts = 1;

	return 0;
}

static INT32 draw_triangle(voodoo_state* v)
{
	setup_vertex* sv = &v->fbi.svert[2];
	int cycles = 0;

	/* for strip mode, shuffle vertex 1 down to 0 */
	if (!(v->reg[sSetupMode].u & (1 << 16)))
		v->fbi.svert[0] = v->fbi.svert[1];

	/* copy 2 down to 1 regardless */
	v->fbi.svert[1] = v->fbi.svert[2];

	/* extract all the data from registers */
	sv->x = v->reg[sVx].f;
	sv->y = v->reg[sVy].f;
	sv->wb = v->reg[sWb].f;
	sv->w0 = v->reg[sWtmu0].f;
	sv->s0 = v->reg[sS_W0].f;
	sv->t0 = v->reg[sT_W0].f;
	sv->w1 = v->reg[sWtmu1].f;
	sv->s1 = v->reg[sS_Wtmu1].f;
	sv->t1 = v->reg[sT_Wtmu1].f;
	sv->a = v->reg[sAlpha].f;
	sv->r = v->reg[sRed].f;
	sv->g = v->reg[sGreen].f;
	sv->b = v->reg[sBlue].f;

	/* if we have enough verts, go ahead and draw */
	if (++v->fbi.sverts >= 3)
		cycles = setup_and_draw_triangle(v);

	return cycles;
}

static INT32 setup_and_draw_triangle(voodoo_state* v)
{
	float dx1, dy1, dx2, dy2;
	float divisor, tdiv;

	/* grab the X/Ys at least */
	v->fbi.ax = (INT16)(v->fbi.svert[0].x * 16.0);
	v->fbi.ay = (INT16)(v->fbi.svert[0].y * 16.0);
	v->fbi.bx = (INT16)(v->fbi.svert[1].x * 16.0);
	v->fbi.by = (INT16)(v->fbi.svert[1].y * 16.0);
	v->fbi.cx = (INT16)(v->fbi.svert[2].x * 16.0);
	v->fbi.cy = (INT16)(v->fbi.svert[2].y * 16.0);

	/* compute the divisor */
	divisor = 1.0f / ((v->fbi.svert[0].x - v->fbi.svert[1].x) * (v->fbi.svert[0].y - v->fbi.svert[2].y) -
		(v->fbi.svert[0].x - v->fbi.svert[2].x) * (v->fbi.svert[0].y - v->fbi.svert[1].y));

	/* backface culling */
	if (v->reg[sSetupMode].u & 0x20000) {
		int culling_sign = (v->reg[sSetupMode].u >> 18) & 1;
		int divisor_sign = (divisor < 0);

		/* if doing strips and ping pong is enabled, apply the ping pong */
		if ((v->reg[sSetupMode].u & 0x90000) == 0x00000)
			culling_sign ^= (v->fbi.sverts - 3) & 1;

		/* if our sign matches the culling sign, we're done for */
		if (divisor_sign == culling_sign)
			return TRIANGLE_SETUP_CLOCKS;
	}

	/* compute the dx/dy values */
	dx1 = v->fbi.svert[0].y - v->fbi.svert[2].y;
	dx2 = v->fbi.svert[0].y - v->fbi.svert[1].y;
	dy1 = v->fbi.svert[0].x - v->fbi.svert[1].x;
	dy2 = v->fbi.svert[0].x - v->fbi.svert[2].x;

	/* set up R,G,B */
	tdiv = divisor * 4096.0f;
	if (v->reg[sSetupMode].u & (1 << 0)) {
		v->fbi.startr = (INT32)(v->fbi.svert[0].r * 4096.0f);
		v->fbi.drdx = (INT32)(((v->fbi.svert[0].r - v->fbi.svert[1].r) * dx1 - (v->fbi.svert[0].r - v->fbi.svert[2].r) * dx2) * tdiv);
		v->fbi.drdy = (INT32)(((v->fbi.svert[0].r - v->fbi.svert[2].r) * dy1 - (v->fbi.svert[0].r - v->fbi.svert[1].r) * dy2) * tdiv);
		v->fbi.startg = (INT32)(v->fbi.svert[0].g * 4096.0f);
		v->fbi.dgdx = (INT32)(((v->fbi.svert[0].g - v->fbi.svert[1].g) * dx1 - (v->fbi.svert[0].g - v->fbi.svert[2].g) * dx2) * tdiv);
		v->fbi.dgdy = (INT32)(((v->fbi.svert[0].g - v->fbi.svert[2].g) * dy1 - (v->fbi.svert[0].g - v->fbi.svert[1].g) * dy2) * tdiv);
		v->fbi.startb = (INT32)(v->fbi.svert[0].b * 4096.0f);
		v->fbi.dbdx = (INT32)(((v->fbi.svert[0].b - v->fbi.svert[1].b) * dx1 - (v->fbi.svert[0].b - v->fbi.svert[2].b) * dx2) * tdiv);
		v->fbi.dbdy = (INT32)(((v->fbi.svert[0].b - v->fbi.svert[2].b) * dy1 - (v->fbi.svert[0].b - v->fbi.svert[1].b) * dy2) * tdiv);
	}

	/* set up alpha */
	if (v->reg[sSetupMode].u & (1 << 1)) {
		v->fbi.starta = (INT32)(v->fbi.svert[0].a * 4096.0);
		v->fbi.dadx = (INT32)(((v->fbi.svert[0].a - v->fbi.svert[1].a) * dx1 - (v->fbi.svert[0].a - v->fbi.svert[2].a) * dx2) * tdiv);
		v->fbi.dady = (INT32)(((v->fbi.svert[0].a - v->fbi.svert[2].a) * dy1 - (v->fbi.svert[0].a - v->fbi.svert[1].a) * dy2) * tdiv);
	}

	/* set up Z */
	if (v->reg[sSetupMode].u & (1 << 2)) {
		v->fbi.startz = (INT32)(v->fbi.svert[0].z * 4096.0);
		v->fbi.dzdx = (INT32)(((v->fbi.svert[0].z - v->fbi.svert[1].z) * dx1 - (v->fbi.svert[0].z - v->fbi.svert[2].z) * dx2) * tdiv);
		v->fbi.dzdy = (INT32)(((v->fbi.svert[0].z - v->fbi.svert[2].z) * dy1 - (v->fbi.svert[0].z - v->fbi.svert[1].z) * dy2) * tdiv);
	}

	/* set up Wb */
	tdiv = divisor * 65536.0f * 65536.0f;
	if (v->reg[sSetupMode].u & (1 << 3)) {
		v->fbi.startw = v->tmu[0].startw = v->tmu[1].startw = (INT64)(v->fbi.svert[0].wb * 65536.0f * 65536.0f);
		v->fbi.dwdx = v->tmu[0].dwdx = v->tmu[1].dwdx = ((v->fbi.svert[0].wb - v->fbi.svert[1].wb) * dx1 - (v->fbi.svert[0].wb - v->fbi.svert[2].wb) * dx2) * tdiv;
		v->fbi.dwdy = v->tmu[0].dwdy = v->tmu[1].dwdy = ((v->fbi.svert[0].wb - v->fbi.svert[2].wb) * dy1 - (v->fbi.svert[0].wb - v->fbi.svert[1].wb) * dy2) * tdiv;
	}

	/* set up W0 */
	if (v->reg[sSetupMode].u & (1 << 4)) {
		v->tmu[0].startw = v->tmu[1].startw = (INT64)(v->fbi.svert[0].w0 * 65536.0f * 65536.0f);
		v->tmu[0].dwdx = v->tmu[1].dwdx = ((v->fbi.svert[0].w0 - v->fbi.svert[1].w0) * dx1 - (v->fbi.svert[0].w0 - v->fbi.svert[2].w0) * dx2) * tdiv;
		v->tmu[0].dwdy = v->tmu[1].dwdy = ((v->fbi.svert[0].w0 - v->fbi.svert[2].w0) * dy1 - (v->fbi.svert[0].w0 - v->fbi.svert[1].w0) * dy2) * tdiv;
	}

	/* set up S0,T0 */
	if (v->reg[sSetupMode].u & (1 << 5)) {
		v->tmu[0].starts = v->tmu[1].starts = (INT64)(v->fbi.svert[0].s0 * 65536.0f * 65536.0f);
		v->tmu[0].dsdx = v->tmu[1].dsdx = ((v->fbi.svert[0].s0 - v->fbi.svert[1].s0) * dx1 - (v->fbi.svert[0].s0 - v->fbi.svert[2].s0) * dx2) * tdiv;
		v->tmu[0].dsdy = v->tmu[1].dsdy = ((v->fbi.svert[0].s0 - v->fbi.svert[2].s0) * dy1 - (v->fbi.svert[0].s0 - v->fbi.svert[1].s0) * dy2) * tdiv;
		v->tmu[0].startt = v->tmu[1].startt = (INT64)(v->fbi.svert[0].t0 * 65536.0f * 65536.0f);
		v->tmu[0].dtdx = v->tmu[1].dtdx = ((v->fbi.svert[0].t0 - v->fbi.svert[1].t0) * dx1 - (v->fbi.svert[0].t0 - v->fbi.svert[2].t0) * dx2) * tdiv;
		v->tmu[0].dtdy = v->tmu[1].dtdy = ((v->fbi.svert[0].t0 - v->fbi.svert[2].t0) * dy1 - (v->fbi.svert[0].t0 - v->fbi.svert[1].t0) * dy2) * tdiv;
	}

	/* set up W1 */
	if (v->reg[sSetupMode].u & (1 << 6)) {
		v->tmu[1].startw = (INT64)(v->fbi.svert[0].w1 * 65536.0f * 65536.0f);
		v->tmu[1].dwdx = ((v->fbi.svert[0].w1 - v->fbi.svert[1].w1) * dx1 - (v->fbi.svert[0].w1 - v->fbi.svert[2].w1) * dx2) * tdiv;
		v->tmu[1].dwdy = ((v->fbi.svert[0].w1 - v->fbi.svert[2].w1) * dy1 - (v->fbi.svert[0].w1 - v->fbi.svert[1].w1) * dy2) * tdiv;
	}

	/* set up S1,T1 */
	if (v->reg[sSetupMode].u & (1 << 7)) {
		v->tmu[1].starts = (INT64)(v->fbi.svert[0].s1 * 65536.0f * 65536.0f);
		v->tmu[1].dsdx = ((v->fbi.svert[0].s1 - v->fbi.svert[1].s1) * dx1 - (v->fbi.svert[0].s1 - v->fbi.svert[2].s1) * dx2) * tdiv;
		v->tmu[1].dsdy = ((v->fbi.svert[0].s1 - v->fbi.svert[2].s1) * dy1 - (v->fbi.svert[0].s1 - v->fbi.svert[1].s1) * dy2) * tdiv;
		v->tmu[1].startt = (INT64)(v->fbi.svert[0].t1 * 65536.0f * 65536.0f);
		v->tmu[1].dtdx = ((v->fbi.svert[0].t1 - v->fbi.svert[1].t1) * dx1 - (v->fbi.svert[0].t1 - v->fbi.svert[2].t1) * dx2) * tdiv;
		v->tmu[1].dtdy = ((v->fbi.svert[0].t1 - v->fbi.svert[2].t1) * dy1 - (v->fbi.svert[0].t1 - v->fbi.svert[1].t1) * dy2) * tdiv;
	}

	/* draw the triangle */
	v->fbi.cheating_allowed = 1;
	return triangle(v);
}

static UINT32 voodoo_pointer_to_offset(const voodoo_state* v, const void* ptr)
{
	return ptr ? (const UINT8*)ptr - (const UINT8*)v->fbi.ram : 0xffffffff;
}

static void* voodoo_offset_to_pointer(const voodoo_state* v, UINT32 offset)
{
	return offset <= v->fbi.mask ? (UINT8*)v->fbi.ram + offset : NULL;
}

/**
 * The lookup tables return in their own storage, that is the one saved
 */
static void voodoo_preload(void* param)
{
	voodoo_wait(param);
}

/**
 * Prepare the frame buffer for a save state
 *
 * With OpenGL the images are not read back, so just after a load the screen can be the one of
 * the last drawing in software, until the game completes a new frame.
 */
static void voodoo_presave(void* param)
{
	voodoo_state* v = param;
	int i;

	voodoo_wait(v);

	for (i = 0; i < 3; ++i)
		v->state_offset.rgb[i] = voodoo_pointer_to_offset(v, v->fbi.rgb[i]);
	v->state_offset.aux = voodoo_pointer_to_offset(v, v->fbi.aux);
	v->state_offset.fifo = voodoo_pointer_to_offset(v, v->fbi.fifo.base);
}

static void voodoo_postload(void* param)
{
	voodoo_state* v = param;
	int i;

	for (i = 0; i < 3; ++i)
		v->fbi.rgb[i] = voodoo_offset_to_pointer(v, v->state_offset.rgb[i]);
	v->fbi.aux = voodoo_offset_to_pointer(v, v->state_offset.aux);
	v->fbi.fifo.base = voodoo_offset_to_pointer(v, v->state_offset.fifo);

	for (i = 0; i < MAX_TMU; ++i)
		if (v->chipmask & (2 << i)) {
			/* the parameters are computed again from the registers */
			v->tmu[i].regdirty = TRUE;
			update_tmu_lookup(&v->tmu[i]);
		}

	/* forget the images already drawn */
	memset(v->target, 0, sizeof(v->target));
	v->target_next = 0;
	if (v->gl_present)
		voodoo_gl_suspend(v);
}

static void voodoo_state_save_register(voodoo_state* v)
{
	int i, n;

	state_save_register_item("voodoo", v->index, v->extra_cycles);
	state_save_register_item("voodoo", v->index, v->alt_regmap);
	state_save_register_item("voodoo", v->index, v->overlay_stride);
	state_save_register_item("voodoo", v->index, v->front_drawn);
	state_save_register_item_pointer("voodoo", v->index, ((UINT32*)v->reg), sizeof(v->reg) / sizeof(UINT32));
	state_save_register_item("voodoo", v->index, v->pci.fifo.size);
	state_save_register_item("voodoo", v->index, v->pci.fifo.in);
	state_save_register_item("voodoo", v->index, v->pci.fifo.out);
	state_save_register_item_array("voodoo", v->index, v->pci.fifo_mem);
	state_save_register_item("voodoo", v->index, v->pci.init_enable);
	state_save_register_item("voodoo", v->index, v->pci.stall_state);
	state_save_register_item("voodoo", v->index, v->pci.op_pending);
	state_save_register_item("voodoo", v->index, v->pci.op_end_time.seconds);
	state_save_register_item("voodoo", v->index, v->pci.op_end_time.subseconds);
	state_save_register_item_array("voodoo", v->index, v->dac.reg);
	state_save_register_item("voodoo", v->index, v->dac.read_result);
	state_save_register_item_pointer("voodoo_ram", v->index, ((UINT8*)v->fbi.ram), v->fbi.mask + 1);
	state_save_register_item_array("voodoo", v->index, v->state_offset.rgb);
	state_save_register_item("voodoo", v->index, v->state_offset.aux);
	state_save_register_item("voodoo", v->index, v->state_offset.fifo);
	state_save_register_item_array("voodoo", v->index, v->fbi.rgbmax);
	state_save_register_item("voodoo", v->index, v->fbi.auxmax);
	state_save_register_item("voodoo", v->index, v->fbi.frontbuf);
	state_save_register_item("voodoo", v->index, v->fbi.backbuf);
	state_save_register_item("voodoo", v->index, v->fbi.swaps_pending);
	state_save_register_item("voodoo", v->index, v->fbi.yorigin);
	state_save_register_item("voodoo", v->index, v->fbi.lfb_base);
	state_save_register_item("voodoo", v->index, v->fbi.lfb_stride);
	state_save_register_item("voodoo", v->index, v->fbi.width);
	state_save_register_item("voodoo", v->index, v->fbi.height);
	state_save_register_item("voodoo", v->index, v->fbi.rowpixels);
	state_save_register_item("voodoo", v->index, v->fbi.tile_width);
	state_save_register_item("voodoo", v->index, v->fbi.tile_height);
	state_save_register_item("voodoo", v->index, v->fbi.x_tiles);
	state_save_register_item_array("voodoo", v->index, v->fbi.pen);
	state_save_register_item_array("voodoo", v->index, v->fbi.clut);
	state_save_register_item("voodoo", v->index, v->fbi.clut_dirty);
	state_save_register_item("voodoo", v->index, v->fbi.vblank);
	state_save_register_item("voodoo", v->index, v->fbi.vblank_count);
	state_save_register_item("voodoo", v->index, v->fbi.vblank_swap_pending);
	state_save_register_item("voodoo", v->index, v->fbi.vblank_swap);
	state_save_register_item("voodoo", v->index, v->fbi.vblank_dont_swap);
	state_save_register_item("voodoo", v->index, v->fbi.fifo.size);
	state_save_register_item("voodoo", v->index, v->fbi.fifo.in);
	state_save_register_item("voodoo", v->index, v->fbi.fifo.out);
	state_save_register_item_array("voodoo", v->index, v->fbi.fogblend);
	state_save_register_item_array("voodoo", v->index, v->fbi.fogdelta);
	state_save_register_item("voodoo", v->index, v->fbi.sign);
	state_save_register_item("voodoo", v->index, v->fbi.ax);
	state_save_register_item("voodoo", v->index, v->fbi.ay);
	state_save_register_item("voodoo", v->index, v->fbi.bx);
	state_save_register_item("voodoo", v->index, v->fbi.by);
	state_save_register_item("voodoo", v->index, v->fbi.cx);
	state_save_register_item("voodoo", v->index, v->fbi.cy);
	state_save_register_item("voodoo", v->index, v->fbi.startr);
	state_save_register_item("voodoo", v->index, v->fbi.startg);
	state_save_register_item("voodoo", v->index, v->fbi.startb);
	state_save_register_item("voodoo", v->index, v->fbi.starta);
	state_save_register_item("voodoo", v->index, v->fbi.startz);
	state_save_register_item("voodoo", v->index, v->fbi.startw);
	state_save_register_item("voodoo", v->index, v->fbi.drdx);
	state_save_register_item("voodoo", v->index, v->fbi.dgdx);
	state_save_register_item("voodoo", v->index, v->fbi.dbdx);
	state_save_register_item("voodoo", v->index, v->fbi.dadx);
	state_save_register_item("voodoo", v->index, v->fbi.dzdx);
	state_save_register_item("voodoo", v->index, v->fbi.dwdx);
	state_save_register_item("voodoo", v->index, v->fbi.drdy);
	state_save_register_item("voodoo", v->index, v->fbi.dgdy);
	state_save_register_item("voodoo", v->index, v->fbi.dbdy);
	state_save_register_item("voodoo", v->index, v->fbi.dady);
	state_save_register_item("voodoo", v->index, v->fbi.dzdy);
	state_save_register_item("voodoo", v->index, v->fbi.dwdy);
	state_save_register_item("voodoo", v->index, v->fbi.sverts);
	state_save_register_memory("voodoo", v->index, "v.fbi.svert", v->fbi.svert, sizeof(float), sizeof(v->fbi.svert) / (sizeof(float)));
	for (i = 0; i < 2; ++i) {
		int index = v->index * 2 + i;

		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].enable);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].count_holes);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].base);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].end);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].rdptr);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].amin);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].amax);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].depth);
		state_save_register_item("voodoo_cmdfifo", index, v->fbi.cmdfifo[i].holes);
	}
	state_save_register_item_array("voodoo", v->index, v->banshee.io);
	state_save_register_item_array("voodoo", v->index, v->banshee.agp);
	state_save_register_item_array("voodoo", v->index, v->banshee.vga);
	state_save_register_item_array("voodoo", v->index, v->banshee.crtc);
	state_save_register_item_array("voodoo", v->index, v->banshee.seq);
	state_save_register_item_array("voodoo", v->index, v->banshee.gc);
	state_save_register_item_array("voodoo", v->index, v->banshee.att);
	state_save_register_item("voodoo", v->index, v->banshee.attff);
	state_save_register_item_array("voodoo", v->index, v->banshee.blt);
	state_save_register_item("voodoo", v->index, v->banshee.blt_cmd);
	state_save_register_item("voodoo", v->index, v->banshee.blt_dst_x);
	state_save_register_item("voodoo", v->index, v->banshee.blt_dst_y);
	for (i = 0; i < MAX_TMU; ++i) {
		int index = v->index * MAX_TMU + i;
		tmu_state* t = &v->tmu[i];

		if (!(v->chipmask & (2 << i)))
			continue;
		if (v->type <= VOODOO_2)
			state_save_register_item_pointer("voodoo_texture", index, t->ram, t->mask + 1);
		state_save_register_item("voodoo_tmu", index, t->starts);
		state_save_register_item("voodoo_tmu", index, t->startt);
		state_save_register_item("voodoo_tmu", index, t->startw);
		state_save_register_item("voodoo_tmu", index, t->dsdx);
		state_save_register_item("voodoo_tmu", index, t->dtdx);
		state_save_register_item("voodoo_tmu", index, t->dwdx);
		state_save_register_item("voodoo_tmu", index, t->dsdy);
		state_save_register_item("voodoo_tmu", index, t->dtdy);
		state_save_register_item("voodoo_tmu", index, t->dwdy);
		state_save_register_item_array("voodoo_tmu", index, t->palette_own);
		state_save_register_item_array("voodoo_tmu", index, t->palettea_own);
		for (n = 0; n < 2; ++n) {
			state_save_register_item("voodoo_ncc", index * 2 + n, t->ncc[n].dirty);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].ir);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].ig);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].ib);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].qr);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].qg);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].qb);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].y);
			state_save_register_item_array("voodoo_ncc", index * 2 + n, t->ncc[n].texel_own);
		}
	}

	state_save_register_func_preload_ptr(voodoo_preload, v);
	state_save_register_func_presave_ptr(voodoo_presave, v);
	state_save_register_func_postload_ptr(voodoo_postload, v);
	timer_register_callback_ptr(vblank_off_callback, v);
}

static raster_info* add_rasterizer(voodoo_state* v, const raster_info* cinfo)
{
	raster_info* info = &v->rasterizer[v->next_rasterizer++];
	int hash = compute_raster_hash(cinfo);

	assert_always(v->next_rasterizer <= MAX_RASTERIZERS, "Out of space for new rasterizers!");

	/* make a copy of the info */
	*info = *cinfo;

	/* fill in the data */
	info->hits = 0;
	info->polys = 0;

	/* hook us into the hash table */
	info->next = v->raster_hash[hash];
	v->raster_hash[hash] = info;

	if (LOG_RASTERIZERS)
		printf("Adding rasterizer @ %p : %08X %08X %08X %08X %08X %08X (hash=%d)\n",
			(void*)info->callback,
			info->eff_color_path, info->eff_alpha_mode, info->eff_fog_mode, info->eff_fbz_mode,
			info->eff_tex_mode_0, info->eff_tex_mode_1, hash);

	return info;
}

static raster_info* find_rasterizer(voodoo_state* v, int texcount)
{
	raster_info* info, * prev = NULL;
	raster_info curinfo;
	int hash;

	/* build an info struct with all the parameters */
	curinfo.eff_color_path = normalize_color_path(v->reg[fbzColorPath].u);
	curinfo.eff_alpha_mode = normalize_alpha_mode(v->reg[alphaMode].u);
	curinfo.eff_fog_mode = normalize_fog_mode(v->reg[fogMode].u);
	curinfo.eff_fbz_mode = normalize_fbz_mode(v->reg[fbzMode].u);
	curinfo.eff_tex_mode_0 = TEXMODE_NONE;
	curinfo.eff_tex_mode_1 = TEXMODE_NONE;
	/* A minimum LOD over 8, the last one, disables the TMU before rasterization. */
	if (texcount >= 1 && v->tmu[0].lodmin <= (8 << 8))
		curinfo.eff_tex_mode_0 = normalize_tex_mode(v->tmu[0].reg[textureMode].u);
	if (texcount >= 2 && v->tmu[1].lodmin <= (8 << 8))
		curinfo.eff_tex_mode_1 = normalize_tex_mode(v->tmu[1].reg[textureMode].u);
	normalize_tmus(curinfo.eff_color_path, &curinfo.eff_tex_mode_0, &curinfo.eff_tex_mode_1);

	/* compute the hash */
	hash = compute_raster_hash(&curinfo);

	/* find the appropriate hash entry */
	for (info = v->raster_hash[hash]; info; prev = info, info = info->next)
		if (info->eff_color_path == curinfo.eff_color_path &&
			info->eff_alpha_mode == curinfo.eff_alpha_mode &&
			info->eff_fog_mode == curinfo.eff_fog_mode &&
			info->eff_fbz_mode == curinfo.eff_fbz_mode &&
			info->eff_tex_mode_0 == curinfo.eff_tex_mode_0 &&
			info->eff_tex_mode_1 == curinfo.eff_tex_mode_1) {
			/* got it, move us to the head of the list */
			if (prev) {
				prev->next = info->next;
				info->next = v->raster_hash[hash];
				v->raster_hash[hash] = info;
			}

			/* return the result */
			return info;
		}

	/* attempt to generate one */
#ifdef VOODOO_DRC
	curinfo.callback = generate_rasterizer(v);
	curinfo.is_generic = FALSE;
	if (curinfo.callback == NULL)
#endif
	{
		curinfo.swap_tmu = curinfo.eff_tex_mode_0 == TEXMODE_NONE && curinfo.eff_tex_mode_1 != TEXMODE_NONE;
		curinfo.callback = find_family_rasterizer(&curinfo);
		if (!curinfo.callback)
			curinfo.callback = (curinfo.eff_tex_mode_0 == TEXMODE_NONE && !curinfo.swap_tmu) ? raster_generic_0tmu
				: (curinfo.eff_tex_mode_0 == TEXMODE_NONE || curinfo.eff_tex_mode_1 == TEXMODE_NONE) ? raster_generic_1tmu : raster_generic_2tmu;
		curinfo.is_generic = TRUE;
	}

	return add_rasterizer(v, &curinfo);
}

static void dump_rasterizer_stats(voodoo_state* v)
{
	raster_info* cur, * best;
	int hash;

	printf("----\n");

	/* loop until we've displayed everything */
	while (1) {
		best = NULL;

		/* find the highest entry */
		for (hash = 0; hash < RASTER_HASH_SIZE; hash++)
			for (cur = v->raster_hash[hash]; cur; cur = cur->next)
				if (!best || cur->hits > best->hits)
					best = cur;

		/* if we're done, we're done */
		if (!best || best->hits == 0)
			break;

		/* print it */
		printf("%9d  %10d %c  ( 0x%08X,  0x%08X, 0x%08X, 0x%08X, 0x%08X, 0x%08X )\n",
			best->polys,
			best->hits,
			best->is_generic ? '*' : ' ',
			best->eff_color_path,
			best->eff_alpha_mode,
			best->eff_fog_mode,
			best->eff_fbz_mode,
			best->eff_tex_mode_0,
			best->eff_tex_mode_1);

		/* reset */
		best->hits = best->polys = 0;
	}
}

RASTERIZER(generic_0tmu, 0, extra->fbzcp, extra->fbzmode, extra->alphamode,
	extra->fogmode, 0, 0)

RASTERIZER(generic_1tmu, 1, extra->fbzcp, extra->fbzmode, extra->alphamode,
	extra->fogmode, extra->tmu[0].texmode, 0)

RASTERIZER(generic_2tmu, 2, extra->fbzcp, extra->fbzmode, extra->alphamode,
	extra->fogmode, extra->tmu[0].texmode, extra->tmu[1].texmode)

/*
 * Family rasterizers
 *
 * The games of Konami Viper use many hundreds of combinations of modes, too many
 * for the table of the specific rasterizers, but most of them share the same color
 * path, fog, blending and texture equation. These rasterizers have only those as
 * constants, and read the other bits at runtime.
 */

/* bits of the fbzMode register read at runtime, and value of the other ones */
#define FAMILY_FBZ_MASK 0x000207f7
#define FAMILY_FBZ_VALUE 0x00001008

/* bits of the alphaMode register read at runtime */
#define FAMILY_ALPHA_MASK 0xff00000f

/* bits of the textureMode register read at runtime, and value of the other ones */
#define FAMILY_TEX_MASK 0x00000fc7
#define FAMILY_TEX_VALUE 0x08241000

#define FAMILY_RASTERIZER(name, TMUS, FBZCP, ALPHA, FOG) \
	RASTERIZER(name, TMUS, FBZCP, (extra->fbzmode & FAMILY_FBZ_MASK) | FAMILY_FBZ_VALUE, \
		(extra->alphamode & FAMILY_ALPHA_MASK) | ALPHA, FOG, \
		(extra->tmu[0].texmode & FAMILY_TEX_MASK) | FAMILY_TEX_VALUE, 0)

/* all the combinations: untextured, or with a texture, with or without fog and blending */
#define FAMILY_TABLE \
	FAMILY_ENTRY(1, 0x11022401, 0x00000000, 0x00000000) \
	FAMILY_ENTRY(1, 0x11022401, 0x00000000, 0x00000041) \
	FAMILY_ENTRY(1, 0x11022401, 0x00045110, 0x00000000) \
	FAMILY_ENTRY(1, 0x11022401, 0x00045110, 0x00000041) \
	FAMILY_ENTRY(1, 0x10482405, 0x00000000, 0x00000000) \
	FAMILY_ENTRY(1, 0x10482405, 0x00000000, 0x00000041) \
	FAMILY_ENTRY(1, 0x10482405, 0x00045110, 0x00000000) \
	FAMILY_ENTRY(1, 0x10482405, 0x00045110, 0x00000041) \
	FAMILY_ENTRY(1, 0x10484104, 0x00000000, 0x00000000) \
	FAMILY_ENTRY(1, 0x10484104, 0x00045110, 0x00000000) \
	FAMILY_ENTRY(0, 0x11024100, 0x00000000, 0x00000000) \
	FAMILY_ENTRY(0, 0x11024100, 0x00045110, 0x00000000)

#define FAMILY_ENTRY(TMUS, FBZCP, ALPHA, FOG) \
	FAMILY_RASTERIZER(family_ ## TMUS ## _ ## FBZCP ## _ ## ALPHA ## _ ## FOG, TMUS, FBZCP, ALPHA, FOG)

FAMILY_TABLE

#undef FAMILY_ENTRY

/**
 * Find a family rasterizer for the modes, or return 0 if there is none
 */
static poly_draw_scanline_func find_family_rasterizer(const raster_info* info)
{
#define FAMILY_ENTRY(TMUS, FBZCP, ALPHA, FOG) \
	{ TMUS, FBZCP, ALPHA, FOG, raster_family_ ## TMUS ## _ ## FBZCP ## _ ## ALPHA ## _ ## FOG },
	static const struct {
		int tmus;
		UINT32 fbzcp, alpha, fog;
		poly_draw_scanline_func callback;
	} table[] = {
		FAMILY_TABLE
	};
#undef FAMILY_ENTRY
	UINT32 tex = info->swap_tmu ? info->eff_tex_mode_1 : info->eff_tex_mode_0;
	int tmus = (info->eff_tex_mode_0 != TEXMODE_NONE) + (info->eff_tex_mode_1 != TEXMODE_NONE);
	unsigned i;

	if ((info->eff_fbz_mode & ~FAMILY_FBZ_MASK) != FAMILY_FBZ_VALUE)
		return 0;
	if (tmus == 1 && (tex & ~FAMILY_TEX_MASK) != FAMILY_TEX_VALUE)
		return 0;

	for (i = 0; i < sizeof(table) / sizeof(table[0]); ++i)
		if (table[i].tmus == tmus && table[i].fbzcp == info->eff_color_path
			&& table[i].alpha == (info->eff_alpha_mode & ~FAMILY_ALPHA_MASK) && table[i].fog == info->eff_fog_mode)
			return table[i].callback;

	return 0;
}

static void raster_fastfill(void* destbase, INT32 y, const poly_extent* extent, const void* extradata, int threadid)
{
	const poly_extra_data* extra = (const poly_extra_data*)extradata;
	INT32 startx = extent->startx;
	INT32 stopx = extent->stopx;
	INT32 scry, x;

	/* determine the screen Y */
	scry = y;
	if (FBZMODE_Y_ORIGIN(extra->fbzmode))
		scry = (extra->yorigin - y) & 0x3ff;

	/* fill the RGB buffer; destbase is NULL if not cleared */
	if (destbase) {
		const UINT16* ditherow = &extra->dither[(y & 3) * 4];
		UINT16* dest = (UINT16*)destbase + scry * extra->rowpixels;

		for (x = startx; x < stopx; x++)
			dest[x] = ditherow[x & 3];
	}

	/* fill the depth buffer */
	if (FBZMODE_AUX_BUFFER_MASK(extra->fbzmode) && extra->aux) {
		UINT16 color = extra->zacolor;
		UINT16* dest = extra->aux + scry * extra->rowpixels;

		for (x = startx; x < stopx; x++)
			dest[x] = color;
	}
}

#else

/*
 * Specific rasterizers
 *
 * Table from MAME (voodoo_rast.ipp before the 2021 rewrite) merged with
 * the AdvanceMAME entries and with the entries profiled on nbashowt,
 * cartfury, sf2049, sfrush, hangplt, calspeed, hyprdriv, roadburn,
 * tenthdeg, sscope and sscope2, in the attract mode and in recorded races of sfrush, cartfury
 * and calspeed. The entries are
 * normalized as find_rasterizer() does: the alpha ref value is ignored
 * and read at runtime, the identity texture equations are all written as
 * 0x08241000, and the TMUs that don't change the texel are TEXMODE_NONE
 * (see normalize_tmus()).
 */

/* blitz ------> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00000035, 0x00000000, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00515110, 0x00000000, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00515110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00515110, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000000, 0x000B073B, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000000, 0x000B07F9, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00515119, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00515119, 0x00000000, 0x000B0799, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00515119, 0x00000000, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422439, 0x00000000, 0x00000000, 0x000B073B, 0x082410C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00000000, 0x00000000, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00515110, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000000, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00006136, 0x00515119, 0x00000000, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00515110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00515119, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00515110, 0x00000000, 0x000B0739, 0x08241AC9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00515010, 0x00000000, 0x000B0739, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422C39, 0x00045110, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)

/* blitz99 ----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00000035, 0x00000009, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00000009, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422C39, 0x00045110, 0x00000000, 0x000B073B, 0x082410C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00515110, 0x00000000, 0x000B073B, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00000009, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00008035, 0x00000009, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000000, 0x000B073B, 0x082410C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00515110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)

/* blitz2k ----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00514110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000000, 0x000B073B, 0x082410CF, 0xFFFFFFFF)

/* carnevil ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x00030279, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002425, 0x00045119, 0x00000000, 0x00030679, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00486116, 0x00045119, 0x00000000, 0x00030279, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x00030679, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480015, 0x00045119, 0x00000000, 0x000306F9, 0x08241AC9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x000302F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482415, 0x00045119, 0x00000000, 0x000306F9, 0x082418C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482415, 0x00045119, 0x00000000, 0x000306F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000306F9, 0x08241AC9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482415, 0x00045119, 0x00000000, 0x00030679, 0x082418C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482415, 0x00045119, 0x00000000, 0x00030279, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x000B0779, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x00030679, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x000306F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422409, 0x00045119, 0x00000000, 0x00030679, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482415, 0x00045119, 0x00000000, 0x00030279, 0x082418C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482415, 0x00045119, 0x00000000, 0x00030679, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480015, 0x00045119, 0x00000000, 0x000306F9, 0x08241A0F, 0xFFFFFFFF)

/* calspeed ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000B07F9, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022819, 0x00000009, 0x00000001, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000B0739, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022819, 0x00000009, 0x00000001, 0x000B073B, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022C19, 0x00000009, 0x00000001, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000A0723, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602819, 0x00045119, 0x00000001, 0x000B07F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022819, 0x00000009, 0x00000001, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000B07F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C15, 0x00045119, 0x00000001, 0x000B0739, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000A0321, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022819, 0x00000009, 0x00000001, 0x000B07FB, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480015, 0x00045119, 0x00000001, 0x000B0339, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022819, 0x00000009, 0x00000001, 0x000B07F9, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000B0339, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022819, 0x00000009, 0x00000001, 0x000B07F9, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480015, 0x00045119, 0x00000001, 0x000B0339, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022C19, 0x00000009, 0x00000001, 0x000B073B, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C15, 0x00045119, 0x00000001, 0x000B07F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022C19, 0x00000009, 0x00000001, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0102001A, 0x00045119, 0x00000001, 0x000A0321, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C15, 0x00045119, 0x00000001, 0x000A0321, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C15, 0x00045119, 0x00000001, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482C35, 0x00045119, 0x00000001, 0x000A0321, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C15, 0x00045119, 0x00000001, 0x000B0339, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x00000001, 0x000B07F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C15, 0x00045119, 0x00000001, 0x000B07FB, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482C35, 0x00045119, 0x00000001, 0x000A0321, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480015, 0x00045119, 0x00000001, 0x000B0339, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01022C19, 0x00000009, 0x00000001, 0x000B07FB, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C15, 0x00045119, 0x00000001, 0x000A0321, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002815, 0x00045119, 0x00000001, 0x000A07E3, 0x082410CF, 0xFFFFFFFF)

/* hyprdriv ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000001, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000001, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000001, 0x000B07F9, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00045119, 0x00000001, 0x00030279, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00515110, 0x00000001, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00000000, 0x00000001, 0x000B073B, 0x08241A1F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00045110, 0x00000001, 0x000B073B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000001, 0x000B0739, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000001, 0x000B0739, 0x08241A1F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422429, 0x00000000, 0x00000001, 0x000B0739, 0x08241A1F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422429, 0x00000000, 0x00000001, 0x000B0739, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422429, 0x00000000, 0x00000001, 0x000B073B, 0x08241A1F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420039, 0x00000000, 0x00000001, 0x000B073B, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00045110, 0x00000001, 0x000B03F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422429, 0x00000000, 0x00000001, 0x000B073B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422C19, 0x00000000, 0x00000001, 0x000B073B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422C19, 0x00000000, 0x00000001, 0x000B0739, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00515110, 0x00000001, 0x000B0739, 0x08241AC9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00000000, 0x00000001, 0x000B073B, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00000000, 0x00000001, 0x000B0739, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422C19, 0x00000000, 0x00000000, 0x000B073B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142612A, 0x00000000, 0x00000000, 0x000B0739, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00515110, 0x00000000, 0x000B0739, 0x08241AC9, 0xFFFFFFFF)

/* mace -------> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x08241ADF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000000, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x00000000, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x0824108F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0379, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000000, 0x000B0379, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0379, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0739, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045117, 0x00000000, 0x000B0339, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0379, 0x0824188F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x0824188F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x0824180F, 0xFFFFFFFF)

/* sfrush -----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x0824101F)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x082410DF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0xFFFFFFFF, 0x0824101F)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x0824181F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0xFFFFFFFF, 0x082410DF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x0824181F)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x0824181F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000001, 0x000B0779, 0x082410DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0xFFFFFFFF, 0x0824181F)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x082410DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0379, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000000, 0x000B077B, 0xFFFFFFFF, 0x082410DB)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000001, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000001, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000001, 0x000B077B, 0x082410DB, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000001, 0x000B077B, 0xFFFFFFFF, 0x082410DB)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000001, 0x000B0779, 0x082410DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000001, 0x000B0779, 0x08241ADF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x082418DF)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000001, 0x000B077B, 0x082410DB, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x082708DF, 0x0824101F)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x082700DF, 0x0824101F)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B077B, 0x082410DB, 0xFFFFFFFF)

/* sfrushrk ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x082708DF, 0x0824101F)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000001, 0x000B0379, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0x082700DF, 0x0824101F)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000001, 0x000B0779, 0xFFFFFFFF, 0x082418DF)

/* vaportrx ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00482405, 0x00000000, 0x00000000, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00000000, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B07F9, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x000B0339, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00000009, 0x00000000, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142613A, 0x00045119, 0x00000000, 0x000B07F9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0339, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00000000, 0x00000000, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x000B0339, 0x0824184F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0339, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B07F9, 0x082410C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0339, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0739, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x000B0339, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0339, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00000009, 0x00000000, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0339, 0x08241A8F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0339, 0x0824184F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142613A, 0x00045119, 0x00000000, 0x000B0739, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045110, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)

/* wg3dh ------> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x0824181F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x0824189F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x0824109F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x0824101F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x08241AD9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x000B0779, 0x082418DF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00480035, 0x00045119, 0x00000000, 0x000B0779, 0x0824109F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0379, 0x0824181F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x000B0779, 0x0824105F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x000B0779, 0x082410DF, 0xFFFFFFFF)

/* gauntleg ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x0824100F)
RASTERIZER_ENTRY(0x00600039, 0x00045119, 0x00000000, 0x000B0779, 0x0C22400F, 0x08241ACF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0x08241A4F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0x0824104F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600039, 0x00045119, 0x00000000, 0x000B0779, 0x0C2240CF, 0x08241ACF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x08241A4F)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x00000000, 0x000B0779, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x00000000, 0x000B0779, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x0824104F)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x08241ACF)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x0824180F)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x08241ACF)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x00000000, 0x000B0379, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00600C09, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x08241A0F)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x00000000, 0x000B0379, 0xFFFFFFFF, 0x0824180F)

/* gauntdl ----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x08241ACF)
RASTERIZER_ENTRY(0x0060743A, 0x00045119, 0x000000C1, 0x000B0779, 0x0C22400F, 0x08241ACF)
RASTERIZER_ENTRY(0x0060743A, 0x00045110, 0x000000C1, 0x000B0779, 0x0C22400F, 0x08241ACF)
RASTERIZER_ENTRY(0x0060743A, 0x00045119, 0x000000C1, 0x000B0779, 0x0C22480F, 0x08241ACF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x082418CF)
RASTERIZER_ENTRY(0x00602439, 0x00045119, 0x000000C1, 0x000B0379, 0xFFFFFFFF, 0x0824180F)
RASTERIZER_ENTRY(0x00602439, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x08241A0F)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602439, 0x00045110, 0x000000C1, 0x000B0379, 0xFFFFFFFF, 0x0824180F)
RASTERIZER_ENTRY(0x0060743A, 0x00045119, 0x000000C1, 0x000B0779, 0x0C22488F, 0x08241ACF)
RASTERIZER_ENTRY(0x0060743A, 0x00045119, 0x000000C1, 0x000B0379, 0x0C22480F, 0x08241ACF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x082410CF)
RASTERIZER_ENTRY(0x0060743A, 0x00045110, 0x000000C1, 0x000B0379, 0x0C22480F, 0x08241ACF)
RASTERIZER_ENTRY(0x00602439, 0x00044110, 0x00000000, 0x000B0379, 0xFFFFFFFF, 0x0824100F)
RASTERIZER_ENTRY(0x00602439, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x0824180F)
RASTERIZER_ENTRY(0x0060743A, 0x00045110, 0x000000C1, 0x000B0779, 0x0C22480F, 0x08241ACF)
RASTERIZER_ENTRY(0x00602439, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x0824100F)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0060743A, 0x00045110, 0x000000C1, 0x000B0779, 0x0C22408F, 0x08241ACF)
RASTERIZER_ENTRY(0x00602439, 0x00044119, 0x00000000, 0x000B0379, 0xFFFFFFFF, 0x0824188F)

/* gradius4 ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030BFB, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0000303A, 0x00004119, 0x00000000, 0x00030BFB, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030F7B, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02422E12, 0x00005119, 0x00000000, 0x00030F7B, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00005119, 0x00000000, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000015, 0x00005119, 0x00000000, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030FFB, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580021, 0x00005119, 0x00000000, 0x00030FFB, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030B7B, 0x08241A07, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02420002, 0x00000009, 0x00000000, 0x00030F7B, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424A11, 0x00000009, 0x00000000, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030BFB, 0x08241A47, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030BFB, 0x08241A07, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00005119, 0x00000000, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000015, 0x00005119, 0x00000000, 0x00030F7B, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00001419, 0x00000000, 0x00030B7B, 0x08241A07, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000005, 0x00005119, 0x00000000, 0x00030B7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420021, 0x00000119, 0x00000000, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420021, 0x00005119, 0x00000000, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)

/* gtfore06 ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x00010F79, 0x08241ACD, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002425, 0x00045119, 0x000000C1, 0x00010F79, 0x0C224A0D, 0x08241ACD)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x00010F79, 0xFFFFFFFF, 0x08241ACD)
RASTERIZER_ENTRY(0x00002425, 0x00045110, 0x000000C1, 0x00010FF9, 0xFFFFFFFF, 0x08241ACD)
RASTERIZER_ENTRY(0x00002429, 0x00000000, 0x000000C1, 0x00010FF9, 0xFFFFFFFF, 0x08241A0F)
RASTERIZER_ENTRY(0x00002425, 0x00045119, 0x000000C1, 0x00010FF9, 0xFFFFFFFF, 0x08241ACD)
RASTERIZER_ENTRY(0x00002425, 0x00045119, 0x000000C1, 0x00010F79, 0x0C224A0D, 0x08241A0D)
RASTERIZER_ENTRY(0x00002425, 0x00045119, 0x00000000, 0x00010F79, 0x0C224A0D, 0x08241A0D)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x00010FF9, 0x08241ACD, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x00010FF9, 0x08241ACD, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002429, 0x00000000, 0x00000000, 0x00010FF9, 0xFFFFFFFF, 0x08241A0F)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x00010FF9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x00010FF9, 0xFFFFFFFF, 0x08241ACD)

/* virtpool ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00002421, 0x00000000, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002421, 0x00000000, 0x00000000, 0x000B07F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045110, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045110, 0x00000000, 0x000B0739, 0x08241A09, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002421, 0x00000000, 0x00000000, 0x000B073B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045110, 0x00000000, 0x000B073B, 0x08241A0F, 0xFFFFFFFF)

/* roadburn ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x00000000, 0x000B0779, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x00000000, 0x000B0779, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x082418CF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x0824100F)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x0824180F)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x00000000, 0x000B0779, 0xFFFFFFFF, 0x082418CF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x00000000, 0x000B0779, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x00000000, 0x000B0779, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0x082418CF, 0xFFFFFFFF)

/* cartfury ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x000000C1, 0x00030F39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x000000C1, 0x00030F39, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142A409, 0x00000000, 0x000000C1, 0x00030F3B, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045119, 0x00000000, 0x00030F39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00422439, 0x00000000, 0x000000C1, 0x00030F3B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x00000000, 0x00030BF9, 0x082410C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142A409, 0x00000000, 0x00000000, 0x00030B39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00045119, 0x000000C1, 0x00030B39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142A409, 0x00000000, 0x00000000, 0x00030F3B, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x00000000, 0x00030FF9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x00000000, 0x00030F3B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x000000C1, 0x00030F39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045110, 0x000000C1, 0x00030BF9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x00000000, 0x00030F3B, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x00000000, 0x00030F39, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142A409, 0x00000000, 0x000000C1, 0x00030F3B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0042613A, 0x00000000, 0x000000C1, 0x00030FF9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x000000C1, 0x00030FF9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x000000C1, 0x00030BF9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x000000C1, 0x00030BF9, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142613A, 0x00045110, 0x000000C1, 0x00030BF9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00045110, 0x000000C1, 0x00030B39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142613A, 0x00045110, 0x00000000, 0x00030BF9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x00000000, 0x00030BF9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142A409, 0x00000000, 0x00000000, 0x00030F3B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x000000C1, 0x00030BF9, 0x082410C9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00045110, 0x000000C1, 0x00030BF9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x000000C1, 0x00030F3B, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0042613A, 0x00000000, 0x00000000, 0x00030FF9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x000000C1, 0x00030FF9, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00420039, 0x00000000, 0x00000000, 0x00030F39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00045119, 0x000000C1, 0x00030B39, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x000000C1, 0x00030BF9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420019, 0x00045110, 0x00000000, 0x00030B39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x000000C1, 0x00030F39, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000035, 0x00045110, 0x000000C1, 0x00030BF9, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0142A409, 0x00000000, 0x00000000, 0x00030F39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00580035, 0x00045110, 0x00000000, 0x00030B39, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00422439, 0x00000000, 0x000000C1, 0x00030F3B, 0x08241ACF, 0xFFFFFFFF)

/* warfa ------> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00602439, 0x00045119, 0x000000C1, 0x000B0779, 0x0C22400F, 0x08241ACF)
RASTERIZER_ENTRY(0x00602419, 0x00045119, 0x000000C1, 0x000B0779, 0x0C22400F, 0x08241A0F)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x000000C1, 0x000B0779, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x0824180F)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x00000000, 0x000B0779, 0x104008CF, 0x082418CF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0x10400ACF, 0x082418CF)
RASTERIZER_ENTRY(0x00602439, 0x00045119, 0x000000C1, 0x000B0779, 0x0C22480F, 0x08241ACF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0x104000CF, 0x082418CF)
RASTERIZER_ENTRY(0x00602C19, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x0824100F)
RASTERIZER_ENTRY(0x00602439, 0x00044119, 0x000000C1, 0x000B0779, 0x0582480F, 0x0824180F)
RASTERIZER_ENTRY(0x00602C09, 0x00045119, 0x000000C1, 0x000B0779, 0x0482400F, 0x08241ACF)

/* sf2049se ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B0379, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x0824100F)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B0379, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x0A452A0F, 0x0E47200F)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045117, 0x000000C1, 0x000B0339, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x00030279, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0339, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B0379, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B0379, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x0824188F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x000B0379, 0x0824180F, 0xFFFFFFFF)

/* sf2049 playback: common modes previously handled by generic rasterizers. */
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B03F9, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B03F9, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B03F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x000B0379, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x000B0379, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x000B0379, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x000B0379, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x000B0379, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B03F9, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0xFFFFFFFF, 0x0824180F)
RASTERIZER_ENTRY(0x00000030, 0x00045119, 0x000000C1, 0x000B0379, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x000B0379, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00000030, 0x00045119, 0x000000C1, 0x000B03F9, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482435, 0x00045119, 0x000000C1, 0x000B0779, 0x082418CF, 0xFFFFFFFF)

/* nbapbp -----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00424219, 0x00000000, 0x00000001, 0x00030B7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002809, 0x00004110, 0x00000001, 0x00030FFB, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00424219, 0x00000000, 0x00000001, 0x00030F7B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x0200421A, 0x00001510, 0x00000001, 0x00030F7B, 0xFFFFFFFF, 0xFFFFFFFF)

/* hangplt ----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000001, 0x00030F7B, 0xFFFFFFFF, 0x08241087)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000001, 0x00030F7B, 0xFFFFFFFF, 0x08241007)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000001, 0x00030F7B, 0xFFFFFFFF, 0x082410C7)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000001, 0x00030F7B, 0xFFFFFFFF, 0x08241047)
RASTERIZER_ENTRY(0x02000019, 0x00001510, 0x00000001, 0x00030F7B, 0x082410C1, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000001, 0x00030F7B, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000021, 0x00030F7B, 0x08241007, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02422C12, 0x00000000, 0x00000000, 0x00030F7B, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000021, 0x00030F7B, 0xFFFFFFFF, 0x082410C7)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000001, 0x00030F7B, 0x08241087, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000000, 0x00030F7B, 0x08241007, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000000, 0x00030F7B, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02424211, 0x00000000, 0x00000001, 0x00030F7B, 0xFFFFFFFF, 0x082410C7)
RASTERIZER_ENTRY(0x02424211, 0x00000000, 0x00000001, 0x00030F7B, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02426E11, 0x00000000, 0x00000001, 0x00030F7B, 0x08241007, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x02422C12, 0x00000000, 0x00000001, 0x00030F7B, 0xFFFFFFFF, 0xFFFFFFFF)

/* nbashowt ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00002435, 0x00045119, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582C35, 0x00045110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00045119, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00045119, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00044110, 0x00000000, 0x000A0321, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422439, 0x00044119, 0x00000000, 0x000A0321, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00045110, 0x00000000, 0x000A0321, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00045119, 0x00000000, 0x000B0799, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x00000000, 0x000B0739, 0x08241AC9, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00582435, 0x00045110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424039, 0x00045110, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00004035, 0x00045119, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424039, 0x00045110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00586535, 0x0004411D, 0x00000000, 0x000B0779, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422C39, 0x00045110, 0x00000000, 0x000B0739, 0x08241ACF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00002C35, 0x00044119, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)

/* sf2049 -----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x00000000, 0x000B0779, 0x082418CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x00030279, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x0A452A0F, 0x0E472ACF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x082410CF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602401, 0x00045119, 0x000000C1, 0x00030279, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0379, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00482405, 0x00045119, 0x000000C1, 0x000B0379, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00602409, 0x00045119, 0x000000C1, 0x000B0779, 0x0A452A0F, 0x0E4720CF)

/* tenthdeg ---> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x00006C15, 0x00045419, 0x00000000, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00006C15, 0x00045419, 0x00000000, 0x000B07F9, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00006C05, 0x00045419, 0x00000000, 0x000B0739, 0x08241A0F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01044035, 0x00045419, 0x00000000, 0x000B07F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00006C05, 0x00045419, 0x00000000, 0x000B07F9, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00006C15, 0x00045419, 0x00000000, 0x000B0739, 0x0824180F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00006C05, 0x00045419, 0x00000000, 0x000B0739, 0xFFFFFFFF, 0x04041000)
RASTERIZER_ENTRY(0x00006C05, 0x00045419, 0x00000000, 0x000B0739, 0x0824100F, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00006136, 0x00005119, 0x00000000, 0x000B07F9, 0x0824180F, 0xFFFFFFFF)

/* sscope -----> fbzColorPath alphaMode   fogMode,    fbzMode,    texMode0,   texMode1 */
RASTERIZER_ENTRY(0x01424031, 0x00000119, 0x00000000, 0x000306FB, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003067B, 0x08241007, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00005110, 0x00000000, 0x000306FB, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00000119, 0x00000000, 0x000316FF, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00005119, 0x00000000, 0x0003067B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005119, 0x00000000, 0x000312FF, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00000119, 0x00000000, 0x0003067B, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00586E16, 0x00005110, 0x00000000, 0x0003027F, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003167F, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005119, 0x00000000, 0x000302FB, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00005110, 0x00000000, 0x000316FF, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003067B, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003067B, 0x08241A07, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00000119, 0x00000000, 0x0003167F, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01260232, 0x00004119, 0x00000000, 0x0003027B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01420231, 0x00000119, 0x00000000, 0x0003067B, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264032, 0x00004119, 0x00000000, 0x0003027B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01266831, 0x00005119, 0x00000001, 0x0003167F, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01266831, 0x00005119, 0x00000001, 0x0003167F, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003067B, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424032, 0x00005119, 0x00000000, 0x000312FF, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005119, 0x00000000, 0x000302FB, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003167F, 0x08241087, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422A31, 0x00000009, 0x00000000, 0x0003067B, 0x08241087, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01270031, 0x00000009, 0x00000000, 0x000312FF, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005019, 0x00000000, 0x000312FF, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01262431, 0x00004419, 0x00000000, 0x000312FF, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003067B, 0x08241087, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01266831, 0x00005119, 0x00000001, 0x0003167F, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005119, 0x00000000, 0x000302FB, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00586E16, 0x00005110, 0x00000000, 0x0003027F, 0x08241007, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01266831, 0x00005119, 0x00000001, 0x0003067B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005110, 0x00000000, 0x000312FF, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003067B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003167F, 0x08241007, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424032, 0x00000009, 0x00000000, 0x000312FF, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00004119, 0x00000000, 0x0003027B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01266831, 0x00005119, 0x00000000, 0x000302FB, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005110, 0x00000000, 0x000312FF, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01260231, 0x00005119, 0x00000000, 0x0003067B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003167F, 0x08241A07, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000001, 0x0003167F, 0x08241047, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01260231, 0x00005119, 0x00000000, 0x0003027B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01260231, 0x00005119, 0x00000000, 0x0003167F, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01260231, 0x00005119, 0x00000000, 0x0003127F, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005119, 0x00000000, 0x000312FF, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424031, 0x00005119, 0x00000000, 0x0003067B, 0x08241A87, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01260231, 0x00004219, 0x00000000, 0x000312FF, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00586E16, 0x00005110, 0x00000000, 0x0003027F, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00586E16, 0x00005110, 0x00000000, 0x0003027F, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005119, 0x00000000, 0x0003027B, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01266831, 0x00005119, 0x00000001, 0x0003167F, 0x08241A07, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01260231, 0x00004210, 0x00000000, 0x000302FF, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01426831, 0x00000009, 0x00000000, 0x0003067B, 0x08241087, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01422A31, 0x00000009, 0x00000000, 0x0003067B, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x00586E16, 0x00005110, 0x00000000, 0x0003027F, 0x08241A07, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424032, 0x00005119, 0x00000000, 0x000302FB, 0xFFFFFFFF, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01264031, 0x00005119, 0x00000000, 0x000312DF, 0x082410C7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01266831, 0x00005119, 0x00000000, 0x000312FF, 0x08241AC7, 0xFFFFFFFF)
RASTERIZER_ENTRY(0x01424032, 0x00004219, 0x00000000, 0x0003067B, 0xFFFFFFFF, 0xFFFFFFFF)

#endif

