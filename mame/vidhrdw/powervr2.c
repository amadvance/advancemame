// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andrea Mazzoleni
/*
 * Dreamcast video emulation
 */

/*
 * Differences from MAME:
 * The PowerVR2 rasterizer from MAME 0.162 uses legacy bitmaps, 64-bit
 * memory handlers and timers. It rasterizes on the OSD worker and
 * schedules PowerVR2 interrupts on the emulation thread.
 * Direct scanout displays the 32-bit render targets and packs them into
 * RGB555 or RGB565 only when the emulated framebuffer contents are needed.
 * The vertex colors are interpolated on each pixel only for the strips
 * with different base colors or with an offset color: the others are
 * modulated by a constant color, or not at all when it is white.
 * The triangles are culled by their winding as selected by the polygons,
 * as the games draw the rooms around the camera as closed boxes.
 * The scanline timer skips rows without HBL, VBL or Maple events while
 * retaining the per-line scheduler when every line needs an interrupt.
 * The texture RAM and the framebuffer RAM are separate as in MAME, and a
 * render with the bit 24 of FB_W_SOF1 writes the texture RAM, as in Flycast.
 * The bilinear filter requested by the game is applied only with
 * options.render_accurate, as it reads four texels per pixel. It also tests the
 * alpha of the punch through list.
 * The mirror and clamp modes of the textures are applied, but without the
 * filter only to the triangles with coordinates outside the texture, to keep
 * them out of the pixel loop of the others.
 * The polygons of the translucent list are blended also when they don't use
 * the alpha, as in Flycast, for the lights on the road of Initial D.
 * PVR_RENDER_SORT_TRANSLUCENT sorts by depth the translucent strips, used by the
 * NAOMI and System SP games, which draw the background after the lights over it.
 * Only the opaque pixels of the sorted strips write the depth.
 * The background plane is opaque if it does not use the alpha, as in Flycast,
 * for the sea and the shots of Exzeal in Shooting Love 2007, blended with the
 * destination alpha.
 * An OpenGL renderer, in powervr2gl.c, can replace the software one. The
 * timing and the interrupts are the same.
 * The save states contain the lists received by the tile accelerator, and they
 * can be loaded with both renderers. The images rendered with OpenGL are not
 * saved, and the last screens are rendered again at the load.
 */

#include <math.h>
#ifdef _OPENMP
#include <omp.h>
#endif
#include "driver.h"
#include "osdepend.h"
#include "powervr2.h"
#include "powervr2gl.h"
#include "osdgl.h"
#include "voodsimd.h"
#ifdef CONFIG_SSE2
#include <emmintrin.h>
#endif
#ifdef CONFIG_NEON
#include <arm_neon.h>
#endif

#define NUM_BUFFERS 4
#define NUM_BUFFERS_GL 8 /* more for the renders queued to the graphic thread */
#define PVR_RASTER_WIDTH 640
#define PVR_RASTER_HEIGHT 480
#define PVR_SCANLINES 532
#define PVR_RGB16_PITCH (PVR_RASTER_WIDTH * 2)
#define PVR_RGB16_BYTES (PVR_RGB16_PITCH * PVR_RASTER_HEIGHT)
/* 8 MB on Atomiswave, 16 MB on NAOMI */
#define PVR_VRAM_MASK pvr_vram_mask
#define PVR_SCANOUT_BANK_BYTES ((PVR_VRAM_MASK + 1) / 2)
#define PVR_VQ_CACHE_BITS 7
#define PVR_VQ_CACHE_SIZE (1 << PVR_VQ_CACHE_BITS)
#define PVR_VQ_ENTRIES (256 * 4)
#define PVR_VQ_CODEBOOK_BYTES (PVR_VQ_ENTRIES * 2)
#define PVR_VQ_TEXTURE_SET_BITS 4
#define PVR_VQ_TEXTURE_SETS (1 << PVR_VQ_TEXTURE_SET_BITS)
#define PVR_VQ_TEXTURE_WAYS 4
#define PVR_VQ_TEXTURE_PIXELS (256 * 256)

static UINT32 pvr_vram_mask;
static mame_bitmap* fake_accumulationbuffer_bitmap;
static void pvr_dma_execute(void);

/* A valid target can stay in use after its dirty contents are packed into VRAM. */
struct pvr_scanout {
	mame_bitmap* bitmap;
	UINT32 base;
	int rgb565; /* framebuffer format of the cached render, RGB555 otherwise */
	int valid;
	int dirty;
};

static struct pvr_scanout scanouts[2];
static unsigned pvr_render_flags;

/**
 * Screen plane equations of the b, g, r, a channels of the base color and of
 * the b, g, r channels of the offset color, in the 0-255 range.
 */
#define PVR_SHADE_CHANNELS 7
struct pvr_shade {
	float origin[PVR_SHADE_CHANNELS], dx[PVR_SHADE_CHANNELS], dy[PVR_SHADE_CHANNELS];
};

enum {
	TEX_FILTER_NEAREST = 0,
	TEX_FILTER_BILINEAR,
	TEX_FILTER_TRILINEAR_A,
	TEX_FILTER_TRILINEAR_B
};

enum {
	PVR_SAMPLE_GENERIC,
	PVR_SAMPLE_TWIDDLED_VQ,
	PVR_SAMPLE_LINEAR_VQ
};

/* how the texture is read, a constant in the specialized rows */
enum {
	PVR_FILTER_POINT, /* nearest texel, repeating the texture */
	PVR_FILTER_POINT_WRAP, /* nearest texel, with the clamp and flip modes */
	PVR_FILTER_BILINEAR /* four texels, with the clamp and flip modes */
};

static int pvr_parameterconfig[128];
UINT32 dilated0[15][1024];
UINT32 dilated1[15][1024];
static int dilatechose[64];
static float wbuffer[PVR_RASTER_HEIGHT][PVR_RASTER_WIDTH];
static UINT32 vq_keys[PVR_VQ_CACHE_SIZE];
static UINT32 vq_colors[PVR_VQ_CACHE_SIZE][PVR_VQ_ENTRIES];

struct pvr_vq_texture {
	UINT32 base, address, layout;
	UINT32 used;
	int ready;
};

static struct pvr_vq_texture vq_textures[PVR_VQ_TEXTURE_SETS * PVR_VQ_TEXTURE_WAYS];
static UINT32* vq_texture_pixels;
static UINT32 vq_render_generation;
static UINT32 vq_texture_dirty[(PVR_VRAM_MAX_MASK + 1) >> PVR_TEXTURE_PAGE_SHIFT];

static int tafifo_pos, tafifo_mask, tafifo_vertexwords, tafifo_listtype;
static int start_render_received;
static int renderselect;
static struct {
	unsigned id;
	unsigned count;
	UINT32 background;
	UINT16 tile[4096];
	mame_bitmap* scanout;
	UINT64* ram; /* framebuffer RAM, or texture RAM for a render to texture */
	int bilinear; /* filter the textures as requested by the game, otherwise point sample them */
	UINT32 alpha_ref; /* minimum alpha of the punch through list */
	int pending;
} render_job;
static int listtype_used;
static int alloc_ctrl_OPB_Mode, alloc_ctrl_PT_OPB, alloc_ctrl_TM_OPB, alloc_ctrl_T_OPB, alloc_ctrl_OM_OPB, alloc_ctrl_O_OPB;
static receiveddata grab[NUM_BUFFERS_GL];
static int grab_count; /* buffers in use */
static int pvr_gl_active; /* the OpenGL renderer replaces the software one */

/* last screens rendered with OpenGL, from the newest one, to render them again after loading a save state */
static struct gl_screen {
	struct pvr_gl_target target;
	int list; /* buffer of the scene, negative if none */
} gl_screen[3];
static int grabsel;
static int grabsellast;
static UINT32 paracontrol, paratype, endofstrip, listtype, global_paratype, parameterconfig;
static UINT32 groupcontrol, groupen, striplen, userclip;
static rectangle userclip_rect;
static UINT32 sprite_color, sprite_offset;
static UINT32 objcontrol, shadow, volume, coltype, texture, offfset, gouraud, uv16bit;
static UINT32 texturesizes, textureaddress, scanorder, pixelformat;
static UINT32 blend_mode, srcselect, dstselect, fogcontrol, colorclamp, use_alpha;
static UINT32 ignoretexalpha, flipuv, clampuv, filtermode, sstexture, mmdadjust, tsinstruction;
static UINT32 depthcomparemode, cullingmode, zwritedisable, cachebypass, dcalcctrl, volumeinstruction, mipmapped, vqcompressed, strideselect, paletteselector;
/* a, r, g, b of the intensity color types, the type 3 reuses the previous one */
static float face_color[4], face_offset[4];

static UINT64* dc_texture_ram;
static UINT64* dc_framebuffer_ram;

static mame_timer* hbin_timer;
static mame_timer* lightgun_timer;
static UINT32 spg_trigger_pos;
static int lightgun_last;
static mame_timer* endofrender_timer_isp;
static mame_timer* yuv_timer_end;
static mame_timer* list_timer[5]; /* interrupt at the end of each list */
static int list_pending[5];
static mame_timer* pvr_dma_timer;
static UINT32 tafifo_buff[32];
static int scanline;
static int next_y;
static int hbin_first_line;
static mame_time hbin_first_time;
static subseconds_t hbin_line_step;

/* Core registers */
static UINT32 softreset;
static UINT32 param_base, region_base;
static UINT32 vo_border_col;
static UINT32 fb_r_ctrl, fb_w_ctrl, fb_w_linestride, fb_r_sof1, fb_r_sof2, fb_r_size, fb_w_sof1, fb_w_sof2, fb_x_clip, fb_y_clip;
static UINT32 fpu_param_cfg;
static UINT32 isp_backgnd_t;
static UINT32 spg_hblank_int, spg_vblank_int, spg_control, spg_hblank, spg_load, spg_vblank, spg_width;
static UINT32 vo_control, vo_startx, vo_starty;
static UINT32 text_control;
static UINT32 pal_ram_ctrl;
static UINT32 pt_alpha_ref;

/* TA registers */
static UINT32 ta_ol_base, ta_ol_limit, ta_isp_base, ta_isp_limit;
static UINT32 ta_next_opb, ta_itp_current, ta_alloc_ctrl, ta_next_opb_init;
static UINT32 ta_yuv_tex_base, ta_yuv_tex_ctrl, ta_yuv_tex_cnt;
static UINT32 ta_yuv_index;
static int ta_yuv_x, ta_yuv_y;
static int ta_yuv_x_size, ta_yuv_y_size;
static UINT8 yuv_fifo[384];

/* Other registers */
static UINT32 fog_table[0x80];
static UINT32 palette[0x400];
static UINT32 palette_argb[3][ARRAY_LENGTH(palette)];

/* PD DMA registers */
static UINT32 sb_pdstap, sb_pdstar, sb_pdlen, sb_pddir, sb_pdtsel, sb_pden, sb_pdst, sb_pdapro;

static struct {
	UINT32 pvr_addr;
	UINT32 sys_addr;
	UINT32 size;
	UINT8 sel;
	UINT8 dir;
	UINT8 flag;
	UINT8 start;
} m_pvr_dma;

static void (*pvr_irq)(unsigned source);
static void (*pvr_maple_trigger)(void);

static double pvr_cpu_time(unsigned cycles)
{
	return TIME_IN_CYCLES(cycles, 0);
}

static inline INT32 clamp(INT32 in, INT32 min, INT32 max);
static inline UINT32 bla(UINT32 c, UINT32 a);
static inline UINT32 blia(UINT32 c, UINT32 a);
static inline UINT32 blc(UINT32 c1, UINT32 c2);
static inline UINT32 blic(UINT32 c1, UINT32 c2);
static inline UINT32 bls(UINT32 c1, UINT32 c2);
static UINT32 bl00(UINT32 s, UINT32 d);
static UINT32 bl01(UINT32 s, UINT32 d);
static UINT32 bl02(UINT32 s, UINT32 d);
static UINT32 bl03(UINT32 s, UINT32 d);
static UINT32 bl04(UINT32 s, UINT32 d);
static UINT32 bl05(UINT32 s, UINT32 d);
static UINT32 bl06(UINT32 s, UINT32 d);
static UINT32 bl07(UINT32 s, UINT32 d);
static UINT32 bl10(UINT32 s, UINT32 d);
static UINT32 bl11(UINT32 s, UINT32 d);
static UINT32 bl12(UINT32 s, UINT32 d);
static UINT32 bl13(UINT32 s, UINT32 d);
static UINT32 bl14(UINT32 s, UINT32 d);
static UINT32 bl15(UINT32 s, UINT32 d);
static UINT32 bl16(UINT32 s, UINT32 d);
static UINT32 bl17(UINT32 s, UINT32 d);
static UINT32 bl20(UINT32 s, UINT32 d);
static UINT32 bl21(UINT32 s, UINT32 d);
static UINT32 bl22(UINT32 s, UINT32 d);
static UINT32 bl23(UINT32 s, UINT32 d);
static UINT32 bl24(UINT32 s, UINT32 d);
static UINT32 bl25(UINT32 s, UINT32 d);
static UINT32 bl26(UINT32 s, UINT32 d);
static UINT32 bl27(UINT32 s, UINT32 d);
static UINT32 bl30(UINT32 s, UINT32 d);
static UINT32 bl31(UINT32 s, UINT32 d);
static UINT32 bl32(UINT32 s, UINT32 d);
static UINT32 bl33(UINT32 s, UINT32 d);
static UINT32 bl34(UINT32 s, UINT32 d);
static UINT32 bl35(UINT32 s, UINT32 d);
static UINT32 bl36(UINT32 s, UINT32 d);
static UINT32 bl37(UINT32 s, UINT32 d);
static UINT32 bl40(UINT32 s, UINT32 d);
static UINT32 bl41(UINT32 s, UINT32 d);
static UINT32 bl42(UINT32 s, UINT32 d);
static UINT32 bl43(UINT32 s, UINT32 d);
static UINT32 bl44(UINT32 s, UINT32 d);
static UINT32 bl45(UINT32 s, UINT32 d);
static UINT32 bl46(UINT32 s, UINT32 d);
static UINT32 bl47(UINT32 s, UINT32 d);
static UINT32 bl50(UINT32 s, UINT32 d);
static UINT32 bl51(UINT32 s, UINT32 d);
static UINT32 bl52(UINT32 s, UINT32 d);
static UINT32 bl53(UINT32 s, UINT32 d);
static UINT32 bl54(UINT32 s, UINT32 d);
static UINT32 bl55(UINT32 s, UINT32 d);
static UINT32 bl56(UINT32 s, UINT32 d);
static UINT32 bl57(UINT32 s, UINT32 d);
static UINT32 bl60(UINT32 s, UINT32 d);
static UINT32 bl61(UINT32 s, UINT32 d);
static UINT32 bl62(UINT32 s, UINT32 d);
static UINT32 bl63(UINT32 s, UINT32 d);
static UINT32 bl64(UINT32 s, UINT32 d);
static UINT32 bl65(UINT32 s, UINT32 d);
static UINT32 bl66(UINT32 s, UINT32 d);
static UINT32 bl67(UINT32 s, UINT32 d);
static UINT32 bl70(UINT32 s, UINT32 d);
static UINT32 bl71(UINT32 s, UINT32 d);
static UINT32 bl72(UINT32 s, UINT32 d);
static UINT32 bl73(UINT32 s, UINT32 d);
static UINT32 bl74(UINT32 s, UINT32 d);
static UINT32 bl75(UINT32 s, UINT32 d);
static UINT32 bl76(UINT32 s, UINT32 d);
static UINT32 bl77(UINT32 s, UINT32 d);
static inline UINT32 cv_1555(UINT16 c);
static inline UINT32 cv_1555z(UINT16 c);
static inline UINT32 cv_565(UINT16 c);
static inline UINT32 cv_565z(UINT16 c);
static inline UINT32 cv_4444(UINT16 c);
static inline UINT32 cv_4444z(UINT16 c);
static inline UINT32 cv_yuv(UINT16 c1, UINT16 c2, int x);
static UINT32 tex_r_yuv_n(texinfo* t, float x, float y);
static UINT32 tex_r_yuv_tw(texinfo* t, float x, float y);
/* UINT32 tex_r_yuv_vq(texinfo *t, float x, float y); */
static UINT32 tex_r_1555_n(texinfo* t, float x, float y);
static UINT32 tex_r_1555_tw(texinfo* t, float x, float y);
static UINT32 tex_r_1555_vq(texinfo* t, float x, float y);
static UINT32 tex_r_565_n(texinfo* t, float x, float y);
static UINT32 tex_r_565_tw(texinfo* t, float x, float y);
static UINT32 tex_r_565_vq(texinfo* t, float x, float y);
static UINT32 tex_r_4444_n(texinfo* t, float x, float y);
static UINT32 tex_r_4444_tw(texinfo* t, float x, float y);
static UINT32 tex_r_4444_vq(texinfo* t, float x, float y);

static UINT32 tex_r_nt_palint(texinfo* t, float x, float y);

static UINT32 tex_r_default(texinfo* t, float x, float y);
static void tex_get_info(texinfo* t);

static void render_span(mame_bitmap* bitmap, texinfo* ti, int first_y, int end_y,
	const struct pvr_shade* shade, int filter,
	float y0, float y1,
	float xl, float xr,
	float ul, float ur,
	float vl, float vr,
	float wl, float wr,
	float dxldy, float dxrdy,
	float duldy, float durdy,
	float dvldy, float dvrdy,
	float dwldy, float dwrdy);
static void sort_vertices(const vert* v, int* i0, int* i1, int* i2);
static void render_tri_sorted(mame_bitmap* bitmap, texinfo* ti, int first_y, int end_y, const struct pvr_shade* shade, const vert* v0, const vert* v1, const vert* v2);
static void render_tri(mame_bitmap* bitmap, texinfo* ti, int first_y, int end_y, const vert* v);
static void render_to_accumulation_buffer(mame_bitmap* bitmap, UINT32 background);
static void pvr_accumulationbuffer_to_framebuffer(int x, int y);
static void pvr_drawframebuffer(mame_bitmap* bitmap, const rectangle* cliprect);
static mame_bitmap* pvr_prepare_scanout(void);
static void pvr_scanout_vram_access(UINT32 address, int write);
static UINT32 dilate0(UINT32 value, int bits);
static UINT32 dilate1(UINT32 value, int bits);
static void computedilated();
static void pvr_build_parameterconfig();
static void process_ta_fifo();
static void update_screen_format();
static void pvr_resume_scanline_timer(void);

static void fb_convert_0555krgb_to_555rgb(int x, int y);
static void fb_convert_0555krgb_to_565rgb(int x, int y);
static void fb_convert_0555krgb_to_888rgb24(int x, int y);
static void fb_convert_0555krgb_to_888rgb32(int x, int y);

static void fb_convert_0565rgb_to_555rgb(int x, int y);
static void fb_convert_0565rgb_to_565rgb(int x, int y);
static void fb_convert_0565rgb_to_888rgb24(int x, int y);
static void fb_convert_0565rgb_to_888rgb32(int x, int y);

static void fb_convert_1555argb_to_555rgb(int x, int y);
static void fb_convert_1555argb_to_565rgb(int x, int y);
static void fb_convert_1555argb_to_888rgb24(int x, int y);
static void fb_convert_1555argb_to_888rgb32(int x, int y);

static void fb_convert_888rgb_to_555rgb(int x, int y);
static void fb_convert_888rgb_to_565rgb(int x, int y);
static void fb_convert_888rgb_to_888rgb24(int x, int y);
static void fb_convert_888rgb_to_888rgb32(int x, int y);

static void fb_convert_8888argb_to_555rgb(int x, int y);
static void fb_convert_8888argb_to_565rgb(int x, int y);
static void fb_convert_8888argb_to_888rgb24(int x, int y);
static void fb_convert_8888argb_to_888rgb32(int x, int y);

static const int pvr_parconfseq[] = { 1, 2, 3, 2, 3, 4, 5, 6, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 13, 14, 15, 16, 17, 16, 17, 0, 0, 0, 0, 0, 18, 19, 20, 19, 20, 21, 22, 23, 22, 23 };
static const int pvr_wordsvertex[24] = { 8, 8, 8, 8, 8, 16, 16, 8, 8, 8, 8, 8, 8, 8, 8, 8, 16, 16, 8, 16, 16, 8, 16, 16 };
static const int pvr_wordspolygon[24] = { 8, 8, 8, 8, 8, 8, 8, 8, 8, 8, 16, 16, 8, 8, 8, 8, 8, 8, 16, 16, 16, 8, 8, 8 };

static UINT32 pvr_float_color(const UINT32* argb)
{
	UINT32 color = 0;
	int i;

	for (i = 0; i < 4; i++)
		color = (color << 8) | (UINT32)(MAX(0.0f, MIN(1.0f, u2f(argb[i]))) * 255.0f);
	return color;
}

static UINT32 pvr_intensity_color(const float* face, float intensity)
{
	UINT32 color = (UINT32)(MAX(0.0f, MIN(1.0f, face[0])) * 255.0f);
	int i;

	for (i = 1; i < 4; i++)
		color = (color << 8) | (UINT32)(MAX(0.0f, MIN(1.0f, face[i] * intensity)) * 255.0f);
	return color;
}

/**
 * Get the ARGB base color and the RGB offset color of a polygon vertex.
 * The intensity modes multiply the colors of the face by the intensities of
 * the vertex, keeping the alpha of the face. The untextured two volume
 * vertices have the color in the word 4.
 */
static void pvr_vertex_colors(UINT32* base, UINT32* offset)
{
	int word = !texture && volume ? 4 : 6;
	int use_offset = texture && offfset;

	*offset = 0;
	switch (coltype) {
	case 0 :
		*base = tafifo_buff[word];
		if (use_offset)
			*offset = tafifo_buff[7];
		break;
	case 1 :
		if (texture) {
			*base = pvr_float_color(tafifo_buff + 8);
			if (use_offset)
				*offset = pvr_float_color(tafifo_buff + 12);
		} else
			*base = pvr_float_color(tafifo_buff + 4);
		break;
	default :
		*base = pvr_intensity_color(face_color, u2f(tafifo_buff[word]));
		if (use_offset)
			*offset = pvr_intensity_color(face_offset, u2f(tafifo_buff[7]));
		break;
	}

	/* without use_alpha the vertex alpha is one, the offset alpha is the fog, not emulated */
	if (!use_alpha)
		*base |= 0xff000000;
	*offset &= 0x00ffffff;
}

/**
 * Set the colors of a new strip from its first vertex.
 */
static void pvr_set_color(texinfo* t, UINT32 base, UINT32 offset)
{
	t->color_uniform = 1;
	t->offset_used = offset != 0;
	t->flat = !gouraud;
	t->shading = tsinstruction;
	t->color = base;
}

/**
 * Add the colors of a following vertex of the strip.
 */
static void pvr_add_color(texinfo* t, UINT32 base, UINT32 offset)
{
	if (base != t->color)
		t->color_uniform = 0;
	if (offset)
		t->offset_used = 1;
}

/**
 * Choose how the colors of a strip are applied. The strips with the same base
 * color on all the vertices and without offset color keep the fast paths,
 * modulated by a constant factor, the white ones also without it. The others
 * interpolate the colors of the vertices on each pixel.
 */
static void pvr_prepare_color(texinfo* t)
{
	UINT32 color = t->color;

	t->modulate = 0;
	t->shade = 0;

	if (!t->textured) {
		t->shade = !t->color_uniform;
		t->nontextured_pal_int = color;
		return;
	}

	/* the decal ignores the base color, the decal alpha mixes it with the texture */
	if (t->offset_used || t->shading == 2 || (t->shading != 0 && !t->color_uniform)) {
		t->shade = 1;
		return;
	}
	if (t->shading == 0)
		return;

	/* the decal alpha is applied only by modulate alpha */
	if (t->shading != 3)
		color |= 0xff000000;

	t->modulate = color != 0xffffffff;
	if (!t->modulate)
		return;

	t->mod[0] = t->mod[4] = (color & 0xff) + ((color >> 7) & 1);
	t->mod[1] = t->mod[5] = ((color >> 8) & 0xff) + ((color >> 15) & 1);
	t->mod[2] = t->mod[6] = ((color >> 16) & 0xff) + ((color >> 23) & 1);
	t->mod[3] = t->mod[7] = (color >> 24) + (color >> 31);
}

/**
 * Multiply the four channels of a texel by the factors of the strip.
 */
static inline UINT32 pvr_modulate(UINT32 c, const UINT16* mod)
{
#if defined(CONFIG_SSE2)
	__m128i v = _mm_unpacklo_epi8(_mm_cvtsi32_si128(c), _mm_setzero_si128());

	v = _mm_srli_epi16(_mm_mullo_epi16(v, _mm_loadl_epi64((const __m128i*)mod)), 8);
	return _mm_cvtsi128_si32(_mm_packus_epi16(v, v));
#elif defined(CONFIG_NEON)
	uint16x8_t v = vmovl_u8(vreinterpret_u8_u32(vdup_n_u32(c)));

	v = vmulq_u16(v, vld1q_u16(mod));
	return vget_lane_u32(vreinterpret_u32_u8(vshrn_n_u16(v, 8)), 0);
#else
	return ((((c >> 24) * mod[3]) & 0xff00) << 16) |
		((((c >> 16) & 0xff) * mod[2] & 0xff00) << 8) |
		(((c >> 8) & 0xff) * mod[1] & 0xff00) |
		(((c & 0xff) * mod[0]) >> 8);
#endif
}

static inline INT32 clamp(INT32 in, INT32 min, INT32 max)
{
	if (in < min) return min;
	if (in > max) return max;
	return in;
}

/**
 * Apply the clamp and flip modes to a texel coordinate. The samplers only repeat.
 */
static inline int texel_coord(int x, int size, int clamp_mode, int flip_mode)
{
	if (clamp_mode)
		return clamp(x, 0, size - 1);
	/* every other repetition is mirrored */
	if (flip_mode && (x & size))
		x = ~x;
	return x & (size - 1);
}

/**
 * Multiply with alpha value in bits 31-24
 */
static inline UINT32 bla(UINT32 c, UINT32 a)
{
	a = a >> 24;
	return ((((c & 0xff00ff) * a) & 0xff00ff00) >> 8) | ((((c >> 8) & 0xff00ff) * a) & 0xff00ff00);
}

/**
 * Multiply with 1-alpha value in bits 31-24
 */
static inline UINT32 blia(UINT32 c, UINT32 a)
{
	a = 0x100 - (a >> 24);
	return ((((c & 0xff00ff) * a) & 0xff00ff00) >> 8) | ((((c >> 8) & 0xff00ff) * a) & 0xff00ff00);
}

/**
 * Per-component multiply with color value
 */
static inline UINT32 blc(UINT32 c1, UINT32 c2)
{
	UINT32 cr =
		(((c1 & 0x000000ff) * (c2 & 0x000000ff) & 0x0000ff00) >> 8) |
		(((c1 & 0x0000ff00) * (c2 & 0x0000ff00) & 0xff000000) >> 16);
	c1 >>= 16;
	c2 >>= 16;
	cr |=
		(((c1 & 0x000000ff) * (c2 & 0x000000ff) & 0x0000ff00) << 8) |
		(((c1 & 0x0000ff00) * (c2 & 0x0000ff00) & 0xff000000));
	return cr;
}

/**
 * Per-component multiply with 1-color value
 */
static inline UINT32 blic(UINT32 c1, UINT32 c2)
{
	UINT32 cr =
		(((c1 & 0x000000ff) * (0x00100 - (c2 & 0x000000ff)) & 0x0000ff00) >> 8) |
		(((c1 & 0x0000ff00) * (0x10000 - (c2 & 0x0000ff00)) & 0xff000000) >> 16);
	c1 >>= 16;
	c2 >>= 16;
	cr |=
		(((c1 & 0x000000ff) * (0x00100 - (c2 & 0x000000ff)) & 0x0000ff00) << 8) |
		(((c1 & 0x0000ff00) * (0x10000 - (c2 & 0x0000ff00)) & 0xff000000));
	return cr;
}

/**
 * Add two colors with saturation
 */
static inline UINT32 bls(UINT32 c1, UINT32 c2)
{
	UINT32 cr1, cr2;
	cr1 = (c1 & 0x00ff00ff) + (c2 & 0x00ff00ff);
	if (cr1 & 0x0000ff00)
		cr1 = (cr1 & 0xffff00ff) | 0x000000ff;
	if (cr1 & 0xff000000)
		cr1 = (cr1 & 0x00ffffff) | 0x00ff0000;

	cr2 = ((c1 >> 8) & 0x00ff00ff) + ((c2 >> 8) & 0x00ff00ff);
	if (cr2 & 0x0000ff00)
		cr2 = (cr2 & 0xffff00ff) | 0x000000ff;
	if (cr2 & 0xff000000)
		cr2 = (cr2 & 0x00ffffff) | 0x00ff0000;
	return cr1 | (cr2 << 8);
}

/**
 * All 64 blending modes, 3 top bits are source mode, 3 bottom bits are destination mode
 */
UINT32 bl00(UINT32 s, UINT32 d) { return 0; }
UINT32 bl01(UINT32 s, UINT32 d) { return d; }
UINT32 bl02(UINT32 s, UINT32 d) { return blc(d, s); }
UINT32 bl03(UINT32 s, UINT32 d) { return blic(d, s); }
UINT32 bl04(UINT32 s, UINT32 d) { return bla(d, s); }
UINT32 bl05(UINT32 s, UINT32 d) { return blia(d, s); }
UINT32 bl06(UINT32 s, UINT32 d) { return bla(d, d); }
UINT32 bl07(UINT32 s, UINT32 d) { return blia(d, d); }
UINT32 bl10(UINT32 s, UINT32 d) { return s; }
UINT32 bl11(UINT32 s, UINT32 d) { return bls(s, d); }
UINT32 bl12(UINT32 s, UINT32 d) { return bls(s, blc(s, d)); }
UINT32 bl13(UINT32 s, UINT32 d) { return bls(s, blic(d, s)); }
UINT32 bl14(UINT32 s, UINT32 d) { return bls(s, bla(d, s)); }
UINT32 bl15(UINT32 s, UINT32 d) { return bls(s, blia(d, s)); }
UINT32 bl16(UINT32 s, UINT32 d) { return bls(s, bla(d, d)); }
UINT32 bl17(UINT32 s, UINT32 d) { return bls(s, blia(d, d)); }
UINT32 bl20(UINT32 s, UINT32 d) { return blc(d, s); }
UINT32 bl21(UINT32 s, UINT32 d) { return bls(blc(d, s), d); }
UINT32 bl22(UINT32 s, UINT32 d) { return bls(blc(d, s), blc(s, d)); }
UINT32 bl23(UINT32 s, UINT32 d) { return bls(blc(d, s), blic(d, s)); }
UINT32 bl24(UINT32 s, UINT32 d) { return bls(blc(d, s), bla(d, s)); }
UINT32 bl25(UINT32 s, UINT32 d) { return bls(blc(d, s), blia(d, s)); }
UINT32 bl26(UINT32 s, UINT32 d) { return bls(blc(d, s), bla(d, d)); }
UINT32 bl27(UINT32 s, UINT32 d) { return bls(blc(d, s), blia(d, d)); }
UINT32 bl30(UINT32 s, UINT32 d) { return blic(s, d); }
UINT32 bl31(UINT32 s, UINT32 d) { return bls(blic(s, d), d); }
UINT32 bl32(UINT32 s, UINT32 d) { return bls(blic(s, d), blc(s, d)); }
UINT32 bl33(UINT32 s, UINT32 d) { return bls(blic(d, s), blic(s, d)); }
UINT32 bl34(UINT32 s, UINT32 d) { return bls(blic(s, d), bla(d, s)); }
UINT32 bl35(UINT32 s, UINT32 d) { return bls(blic(s, d), blia(d, s)); }
UINT32 bl36(UINT32 s, UINT32 d) { return bls(blic(s, d), bla(d, d)); }
UINT32 bl37(UINT32 s, UINT32 d) { return bls(blic(s, d), blia(d, d)); }
UINT32 bl40(UINT32 s, UINT32 d) { return bla(s, s); }
UINT32 bl41(UINT32 s, UINT32 d) { return bls(bla(s, s), d); }
UINT32 bl42(UINT32 s, UINT32 d) { return bls(bla(s, s), blc(s, d)); }
UINT32 bl43(UINT32 s, UINT32 d) { return bls(bla(s, s), blic(d, s)); }
UINT32 bl44(UINT32 s, UINT32 d) { return bls(bla(s, s), bla(d, s)); }
UINT32 bl45(UINT32 s, UINT32 d)
{
	/* Complementary weights keep each truncated channel sum at or below 255. */
	return bla(s, s) + blia(d, s);
}
UINT32 bl46(UINT32 s, UINT32 d) { return bls(bla(s, s), bla(d, d)); }
UINT32 bl47(UINT32 s, UINT32 d) { return bls(bla(s, s), blia(d, d)); }
UINT32 bl50(UINT32 s, UINT32 d) { return blia(s, s); }
UINT32 bl51(UINT32 s, UINT32 d) { return bls(blia(s, s), d); }
UINT32 bl52(UINT32 s, UINT32 d) { return bls(blia(s, s), blc(s, d)); }
UINT32 bl53(UINT32 s, UINT32 d) { return bls(blia(s, s), blic(d, s)); }
UINT32 bl54(UINT32 s, UINT32 d) { return bls(blia(s, s), bla(d, s)); }
UINT32 bl55(UINT32 s, UINT32 d) { return bls(blia(s, s), blia(d, s)); }
UINT32 bl56(UINT32 s, UINT32 d) { return bls(blia(s, s), bla(d, d)); }
UINT32 bl57(UINT32 s, UINT32 d) { return bls(blia(s, s), blia(d, d)); }
UINT32 bl60(UINT32 s, UINT32 d) { return bla(s, d); }
UINT32 bl61(UINT32 s, UINT32 d) { return bls(bla(s, d), d); }
UINT32 bl62(UINT32 s, UINT32 d) { return bls(bla(s, d), blc(s, d)); }
UINT32 bl63(UINT32 s, UINT32 d) { return bls(bla(s, d), blic(d, s)); }
UINT32 bl64(UINT32 s, UINT32 d) { return bls(bla(s, d), bla(d, s)); }
UINT32 bl65(UINT32 s, UINT32 d) { return bls(bla(s, d), blia(d, s)); }
UINT32 bl66(UINT32 s, UINT32 d) { return bls(bla(s, d), bla(d, d)); }
UINT32 bl67(UINT32 s, UINT32 d) { return bls(bla(s, d), blia(d, d)); }
UINT32 bl70(UINT32 s, UINT32 d) { return blia(s, d); }
UINT32 bl71(UINT32 s, UINT32 d) { return bls(blia(s, d), d); }
UINT32 bl72(UINT32 s, UINT32 d) { return bls(blia(s, d), blc(s, d)); }
UINT32 bl73(UINT32 s, UINT32 d) { return bls(blia(s, d), blic(d, s)); }
UINT32 bl74(UINT32 s, UINT32 d) { return bls(blia(s, d), bla(d, s)); }
UINT32 bl75(UINT32 s, UINT32 d) { return bls(blia(s, d), blia(d, s)); }
UINT32 bl76(UINT32 s, UINT32 d) { return bls(blia(s, d), bla(d, d)); }
UINT32 bl77(UINT32 s, UINT32 d) { return bls(blia(s, d), blia(d, d)); }

static UINT32(*const blend_functions[64])(UINT32 s, UINT32 d) = {
	bl00, bl01, bl02, bl03, bl04, bl05, bl06, bl07,
	bl10, bl11, bl12, bl13, bl14, bl15, bl16, bl17,
	bl20, bl21, bl22, bl23, bl24, bl25, bl26, bl27,
	bl30, bl31, bl32, bl33, bl34, bl35, bl36, bl37,
	bl40, bl41, bl42, bl43, bl44, bl45, bl46, bl47,
	bl50, bl51, bl52, bl53, bl54, bl55, bl56, bl57,
	bl60, bl61, bl62, bl63, bl64, bl65, bl66, bl67,
	bl70, bl71, bl72, bl73, bl74, bl75, bl76, bl77,
};

static inline UINT32 cv_1555(UINT16 c)
{
	return
		(c & 0x8000 ? 0xff000000 : 0) |
		((c << 9) & 0x00f80000) | ((c << 4) & 0x00070000) |
		((c << 6) & 0x0000f800) | ((c << 1) & 0x00000700) |
		((c << 3) & 0x000000f8) | ((c >> 2) & 0x00000007);
}

static inline UINT32 cv_1555z(UINT16 c)
{
	return
		(c & 0x8000 ? 0xff000000 : 0) |
		((c << 9) & 0x00f80000) |
		((c << 6) & 0x0000f800) |
		((c << 3) & 0x000000f8);
}

static inline UINT32 cv_565(UINT16 c)
{
	return
		0xff000000 |
		((c << 8) & 0x00f80000) | ((c << 3) & 0x00070000) |
		((c << 5) & 0x0000fc00) | ((c >> 1) & 0x00000300) |
		((c << 3) & 0x000000f8) | ((c >> 2) & 0x00000007);
}

static inline UINT32 cv_565z(UINT16 c)
{
	return
		0xff000000 |
		((c << 8) & 0x00f80000) |
		((c << 5) & 0x0000fc00) |
		((c << 3) & 0x000000f8);
}

static inline UINT32 cv_4444(UINT16 c)
{
	return
		(((UINT32)c << 16) & 0xf0000000) | ((c << 12) & 0x0f000000) |
		((c << 12) & 0x00f00000) | ((c << 8) & 0x000f0000) |
		((c << 8) & 0x0000f000) | ((c << 4) & 0x00000f00) |
		((c << 4) & 0x000000f0) | ((c) & 0x0000000f);
}

static inline UINT32 cv_4444z(UINT16 c)
{
	return
		(((UINT32)c << 16) & 0xf0000000) |
		((c << 12) & 0x00f00000) |
		((c << 8) & 0x0000f000) |
		((c << 4) & 0x000000f0);
}

static inline UINT32 cv_yuv(UINT16 c1, UINT16 c2, int x)
{
	int u = 11 * ((c1 & 0xff) - 128);
	int v = 11 * ((c2 & 0xff) - 128);
	int y = (x & 1 ? c2 : c1) >> 8;
	int r = y + v / 8;
	int g = y - u / 32 - v / 16;
	int b = y + (3 * u) / 16;
	r = r < 0 ? 0 : r > 255 ? 255 : r;
	g = g < 0 ? 0 : g > 255 ? 255 : g;
	b = b < 0 ? 0 : b > 255 ? 255 : b;
	return 0xff000000 | (r << 16) | (g << 8) | b;
}

static UINT32 tex_r_yuv_n(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (t->stride * yt + (xt & ~1)) * 2;
	UINT16 c1 = *(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK));
	UINT16 c2 = *(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp + 2) & PVR_VRAM_MASK));
	return cv_yuv(c1, c2, xt);
}

static UINT32 tex_r_yuv_tw(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (dilated1[t->cd][xt & ~1] + dilated0[t->cd][yt]) * 2;
	UINT16 c1 = *(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK));
	UINT16 c2 = *(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp + 4) & PVR_VRAM_MASK));
	return cv_yuv(c1, c2, xt);
}

static UINT32 tex_r_1555_n(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (t->stride * yt + xt) * 2;
	return cv_1555z(*(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK)));
}

static UINT32 tex_r_1555_tw(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (dilated1[t->cd][xt] + dilated0[t->cd][yt]) * 2;
	return cv_1555(*(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK)));
}

static inline UINT16 vq_read_color(UINT32 address)
{
	const UINT8* texture = (const UINT8*)dc_texture_ram;
	UINT16 texel;

	memcpy(&texel, texture + WORD2_XOR_LE(address & PVR_VRAM_MASK), sizeof(texel));
	return texel;
}

static inline unsigned vq_texel_index(const texinfo* t, float x, float y)
{
	const UINT8* texture = (const UINT8*)dc_texture_ram;
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	UINT32 index_address = t->address + dilated1[t->cd][xt >> 1] + dilated0[t->cd][yt >> 1];
	unsigned index = texture[BYTE8_XOR_LE(index_address & PVR_VRAM_MASK)];

	/* Each codebook entry stores a twiddled 2 by 2 block of 16-bit texels. */
	return index * 4 + (xt & 1) * 2 + (yt & 1);
}

static inline UINT16 texel_vq16(const texinfo* t, float x, float y)
{
	return vq_read_color(t->vqbase + vq_texel_index(t, x, y) * 2);
}

/**
 * The fields of a texinfo read by the samplers inlined in the specialized
 * rows and by the modulation. The rows copy them in a local structure kept
 * in registers: the stores to the bitmap and to the depth buffer could
 * change the texinfo for the compiler, which would reload its fields at
 * each pixel.
 */
struct pvr_fetch {
	const UINT32* colors; /* the decoded VQ texture or codebook, or the palette */
	UINT32 address;
	int xmask, ymask, sizex, cd;
	int modulate;
	UINT16 mod[8];
};

static inline void pvr_fetch_init(struct pvr_fetch* f, const texinfo* t, int palette)
{
	f->colors = palette ? t->palette_colors : t->vq_colors;
	f->address = t->address;
	f->xmask = t->sizex - 1;
	f->ymask = t->sizey - 1;
	f->sizex = t->sizex;
	f->cd = t->cd;
	f->modulate = t->modulate;
	memcpy(f->mod, t->mod, sizeof(f->mod));
}

static inline UINT32 fetch_vq_cached(const struct pvr_fetch* f, int x, int y)
{
	const UINT8* texture = (const UINT8*)dc_texture_ram;
	int xt = x & f->xmask;
	int yt = y & f->ymask;
	UINT32 index_address = f->address + dilated1[f->cd][xt >> 1] + dilated0[f->cd][yt >> 1];
	unsigned index = texture[BYTE8_XOR_LE(index_address & PVR_VRAM_MASK)];

	/* Each codebook entry stores a twiddled 2 by 2 block of 16-bit texels. */
	return f->colors[index * 4 + (xt & 1) * 2 + (yt & 1)];
}

static inline UINT32 fetch_vq_linear(const struct pvr_fetch* f, int x, int y)
{
	unsigned col = x & f->xmask;
	unsigned row = y & f->ymask;
	return f->colors[row * f->sizex + col];
}

static inline UINT32 fetch_p4_tw(const struct pvr_fetch* f, int x, int y)
{
	int xt = x & f->xmask;
	int yt = y & f->ymask;
	int off = dilated1[f->cd][xt] + dilated0[f->cd][yt];
	int addrp = f->address + (off >> 1);
	int c = ((((UINT8*)(dc_texture_ram)))[BYTE8_XOR_LE((addrp) & PVR_VRAM_MASK)] >> ((off & 1) << 2)) & 0xf;
	return f->colors[c];
}

static UINT32 tex_r_vq_cached(texinfo* t, float x, float y)
{
	struct pvr_fetch f;
	pvr_fetch_init(&f, t, 0);
	return fetch_vq_cached(&f, (int)x, (int)y);
}

static void pvr_decode_codebook(UINT32* colors, UINT32 base, int format)
{
	unsigned i;

	switch (format) {
	case 0 :
		for (i = 0; i < PVR_VQ_ENTRIES; i++)
			colors[i] = cv_1555(vq_read_color(base + i * 2));
		break;
	case 1 :
		for (i = 0; i < PVR_VQ_ENTRIES; i++)
			colors[i] = cv_565(vq_read_color(base + i * 2));
		break;
	case 2 :
		for (i = 0; i < PVR_VQ_ENTRIES; i++)
			colors[i] = cv_4444(vq_read_color(base + i * 2));
		break;
	}
}

static void pvr_cache_codebook(texinfo* t)
{
	UINT32 base = t->vqbase & PVR_VRAM_MASK;
	/* Texture addresses are eight-byte aligned. Zero marks an empty slot. */
	UINT32 key = base | (t->pf + 1);
	unsigned slot = (key * 0x9e3779b9U) >> (32 - PVR_VQ_CACHE_BITS);
	UINT32* colors = vq_colors[slot];

	/* All bands share these entries until the render job has finished. */
	if (vq_keys[slot] && vq_keys[slot] != key)
		return;
	if (!vq_keys[slot]) {
		pvr_decode_codebook(colors, base, t->pf);
		vq_keys[slot] = key;
	}
	t->vq_colors = colors;
	t->r = tex_r_vq_cached;
}

static void pvr_clear_vq_textures(void)
{
	memset(vq_textures, 0, sizeof(vq_textures));
	memset(vq_texture_dirty, 0, sizeof(vq_texture_dirty));
	vq_render_generation = 1;
}

static void pvr_vq_texture_write(UINT32 first, UINT32 last)
{
	/* Callers have joined the render. These writes span at most two pages. */
	vq_texture_dirty[(first & PVR_VRAM_MASK) >> PVR_TEXTURE_PAGE_SHIFT] = vq_render_generation;
	vq_texture_dirty[(last & PVR_VRAM_MASK) >> PVR_TEXTURE_PAGE_SHIFT] = vq_render_generation;
}

static void pvr_vq_texture_write_range(UINT32 first, UINT32 last)
{
	for (UINT32 page = first >> PVR_TEXTURE_PAGE_SHIFT; page <= last >> PVR_TEXTURE_PAGE_SHIFT; ++page)
		vq_texture_dirty[page & (PVR_VRAM_MASK >> PVR_TEXTURE_PAGE_SHIFT)] = vq_render_generation;
}

static int pvr_vq_texture_modified(UINT32 address, unsigned bytes, UINT32 last_use)
{
	unsigned first_page = address >> PVR_TEXTURE_PAGE_SHIFT;
	unsigned last_page = (address + bytes - 1) >> PVR_TEXTURE_PAGE_SHIFT;

	/* Writes after a render carry that render's generation. */
	for (unsigned page = first_page; page <= last_page; page++)
		if (vq_texture_dirty[page & (PVR_VRAM_MASK >> PVR_TEXTURE_PAGE_SHIFT)] >= last_use)
			return 1;
	return 0;
}

static UINT32 tex_r_vq_linear(texinfo* t, float x, float y)
{
	struct pvr_fetch f;
	pvr_fetch_init(&f, t, 0);
	return fetch_vq_linear(&f, (int)x, (int)y);
}

static void pvr_decode_vq_texture(const texinfo* t, UINT32* pixels)
{
	const UINT8* texture = (const UINT8*)dc_texture_ram;
	const UINT32* columns = dilated1[t->cd];
	UINT32 colors[PVR_VQ_ENTRIES];

	pvr_decode_codebook(colors, t->vqbase, t->pf);
	for (int y = 0; y < t->sizey; y += 2) {
		UINT32 base = t->address + dilated0[t->cd][y >> 1];
		UINT32* top = pixels + y * t->sizex;
		UINT32* bottom = top + t->sizex;

		for (int x = 0; x < t->sizex; x += 2) {
			UINT32 address = base + columns[x >> 1];
			const UINT32* block = colors + 4 * texture[BYTE8_XOR_LE(address & PVR_VRAM_MASK)];
			top[x] = block[0];
			bottom[x] = block[1];
			top[x + 1] = block[2];
			bottom[x + 1] = block[3];
		}
	}
}

static int pvr_cache_vq_texture(texinfo* t)
{
	UINT32 base = t->vqbase & PVR_VRAM_MASK;
	UINT32 address = t->address & PVR_VRAM_MASK;
	UINT32 layout = (t->sizes << 2) | t->pf;
	UINT32 hash = (base >> 3) * 0x9e3779b9U + (address >> 3) * 0x85ebca6bU + layout;
	struct pvr_vq_texture* set = vq_textures + (hash >> (32 - PVR_VQ_TEXTURE_SET_BITS)) * PVR_VQ_TEXTURE_WAYS;
	struct pvr_vq_texture* victim = set;
	UINT32* pixels;

	if (t->sizex * t->sizey > PVR_VQ_TEXTURE_PIXELS)
		return 0;

	for (unsigned way = 0; way < PVR_VQ_TEXTURE_WAYS; way++) {
		struct pvr_vq_texture* entry = &set[way];
		if (entry->used && entry->base == base && entry->address == address && entry->layout == layout) {
			pixels = vq_texture_pixels + (entry - vq_textures) * PVR_VQ_TEXTURE_PIXELS;
			if (entry->used != vq_render_generation) {
				unsigned bytes = dilated1[t->cd][(t->sizex >> 1) - 1] +
					dilated0[t->cd][(t->sizey >> 1) - 1] + 1;
				if (pvr_vq_texture_modified(base, PVR_VQ_CODEBOOK_BYTES, entry->used) ||
					pvr_vq_texture_modified(address, bytes, entry->used))
					entry->ready = 0;
				else if (!entry->ready) {
					pvr_decode_vq_texture(t, pixels);
					entry->ready = 1;
				}
				entry->used = vq_render_generation;
			}
			if (!entry->ready)
				return 0;
			t->vq_colors = pixels;
			t->r = tex_r_vq_linear;
			return 1;
		}
		if (entry->used < victim->used)
			victim = entry;
	}

	/*
	 * Surfaces referenced by the current job stay valid through all bands.
	 * Wait for reuse before decoding a newly seen or rewritten texture.
	 */
	if (victim->used != vq_render_generation) {
		victim->base = base;
		victim->address = address;
		victim->layout = layout;
		victim->used = vq_render_generation;
		victim->ready = 0;
	}
	return 0;
}

static UINT32 tex_r_1555_vq(texinfo* t, float x, float y)
{
	return cv_1555(texel_vq16(t, x, y));
}

static UINT32 tex_r_565_n(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (t->stride * yt + xt) * 2;
	return cv_565z(*(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK)));
}

static UINT32 tex_r_565_tw(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (dilated1[t->cd][xt] + dilated0[t->cd][yt]) * 2;
	return cv_565(*(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK)));
}

static UINT32 tex_r_565_vq(texinfo* t, float x, float y)
{
	return cv_565(texel_vq16(t, x, y));
}

static UINT32 tex_r_4444_n(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (t->stride * yt + xt) * 2;
	return cv_4444z(*(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK)));
}

static UINT32 tex_r_4444_tw(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + (dilated1[t->cd][xt] + dilated0[t->cd][yt]) * 2;
	return cv_4444(*(UINT16*)((((UINT8*)(dc_texture_ram))) + WORD2_XOR_LE((addrp) & PVR_VRAM_MASK)));
}

static UINT32 tex_r_4444_vq(texinfo* t, float x, float y)
{
	return cv_4444(texel_vq16(t, x, y));
}

static UINT32 tex_r_nt_palint(texinfo* t, float x, float y)
{
	return t->nontextured_pal_int;
}

static UINT32 tex_r_p4_tw(texinfo* t, float x, float y)
{
	struct pvr_fetch f;
	pvr_fetch_init(&f, t, 1);
	return fetch_p4_tw(&f, (int)x, (int)y);
}

static UINT32 tex_r_p4_vq(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int idx = (((UINT8*)(dc_texture_ram)))[BYTE8_XOR_LE((t->address + dilated1[t->cd][xt >> 1] + dilated0[t->cd][yt >> 1]) & PVR_VRAM_MASK)];
	int addrp = t->vqbase + 8 * idx + dilated1[t->cd][xt & 1] + dilated0[t->cd][yt & 3];
	int c = (((UINT8*)(dc_texture_ram)))[BYTE8_XOR_LE((addrp) & PVR_VRAM_MASK)] & 0xf;
	return t->palette_colors[c];
}

static UINT32 tex_r_p8_tw(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int addrp = t->address + dilated1[t->cd][xt] + dilated0[t->cd][yt];
	int c = (((UINT8*)(dc_texture_ram)))[BYTE8_XOR_LE((addrp) & PVR_VRAM_MASK)];
	return t->palette_colors[c];
}

static UINT32 tex_r_p8_vq(texinfo* t, float x, float y)
{
	int xt = ((int)x) & (t->sizex - 1);
	int yt = ((int)y) & (t->sizey - 1);
	int idx = (((UINT8*)(dc_texture_ram)))[BYTE8_XOR_LE((t->address + dilated1[t->cd][xt >> 1] + dilated0[t->cd][yt >> 1]) & PVR_VRAM_MASK)];
	int addrp = t->vqbase + 8 * idx + dilated1[t->cd][xt & 1] + dilated0[t->cd][yt & 3];
	int c = (((UINT8*)(dc_texture_ram)))[BYTE8_XOR_LE((addrp) & PVR_VRAM_MASK)];
	return t->palette_colors[c];
}

static UINT32 tex_r_default(texinfo* t, float x, float y)
{
	return ((int)x ^ (int)y) & 4 ? 0xffffff00 : 0xff0000ff;
}

/**
 * Set the pointers of the texture from its other fields
 */
static void tex_set_functions(texinfo* t)
{
	/* the compressed textures ignore the scan order, and the palettized ones are always twiddled */
	static UINT32(*const samplers[8][4])(texinfo*, float, float) = {
		{ tex_r_1555_tw, tex_r_1555_n, tex_r_1555_vq, tex_r_1555_vq },
		{ tex_r_565_tw, tex_r_565_n, tex_r_565_vq, tex_r_565_vq },
		{ tex_r_4444_tw, tex_r_4444_n, tex_r_4444_vq, tex_r_4444_vq },
		{ tex_r_yuv_tw, tex_r_yuv_n, tex_r_default, tex_r_default },
		{ tex_r_default, tex_r_default, tex_r_default, tex_r_default }, /* bump map */
		{ tex_r_p4_tw, tex_r_p4_tw, tex_r_p4_vq, tex_r_p4_vq },
		{ tex_r_p8_tw, tex_r_p8_tw, tex_r_p8_vq, tex_r_p8_vq },
		{ tex_r_default, tex_r_default, tex_r_default, tex_r_default }
	};

	/* all the color types are converted to packed colors */
	t->r = t->textured ? samplers[t->pf][t->mode] : tex_r_nt_palint;
	t->blend = t->blend_enabled ? blend_functions[t->blend_mode] : bl10;
	t->palette_colors = NULL;
	if (t->textured && (t->pf == 5 || t->pf == 6))
		t->palette_colors = (t->palette_format == 3 ? palette : palette_argb[t->palette_format]) + t->palette_base;
}

static void tex_get_info(texinfo* t)
{
	int miptype = 0;

	t->textured = texture;
	t->cull = cullingmode >= 2 ? cullingmode : 0;

	/* not textured, abort. */
/* if (!t->textured) return; */

	t->address = textureaddress;
	t->pf = pixelformat;
	t->palette = 0;

	t->mode = (vqcompressed << 1);

	/*
	 * scanorder is ignored for palettized textures (palettized textures are ALWAYS twiddled)
	 * (the same bits are used for palette select instead)
	 */
	if ((t->pf == 5) || (t->pf == 6)) {
		t->palette = paletteselector;
	} else {
		t->mode |= scanorder;
	}

	/* When scan order is 1 (non-twiddled) mipmap is ignored */
	t->mipmapped = t->mode & 1 ? 0 : mipmapped;

	/* Mipmapped textures are always square, ignore v size */
	if (t->mipmapped) {
		t->sizes = (texturesizes & 0x38) | ((texturesizes & 0x38) >> 3);
	} else {
		t->sizes = texturesizes;
	}

	t->sizex = 1 << (3 + ((t->sizes >> 3) & 7));
	t->sizey = 1 << (3 + (t->sizes & 7));

	/* Stride select is used only in the non-twiddled case */
	t->stride = (t->mode & 1) && strideselect ? (text_control & 0x1f) << 5 : t->sizex;

	t->blend_mode = blend_mode;
	t->filter_mode = filtermode;
	t->flip_u = (flipuv >> 1) & 1;
	t->flip_v = flipuv & 1;
	t->clamp_u = (clampuv >> 1) & 1;
	t->clamp_v = clampuv & 1;

	t->cd = dilatechose[t->sizes];
	t->vqbase = t->address;
	/*
	 * Without use_alpha only the vertex alpha is one, the texture alpha still
	 * blends outside the opaque list. When both are one, the translucent list
	 * still blends with the other factors, as the lights of the cars multiplied
	 * on the road in Initial D, unless the result is only the source.
	 */
	t->blend_enabled = use_alpha || (tafifo_listtype != 0 && !ignoretexalpha)
		|| (tafifo_listtype == 2 && !(((blend_mode >> 3) == 1 || (blend_mode >> 3) == 4) && ((blend_mode & 7) == 0 || (blend_mode & 7) == 5)));
	t->ignore_alpha = ignoretexalpha;
	t->list = tafifo_listtype;
	t->depth_alpha = 0; /* set when the strips are sorted */
	t->modulate = 0;
	t->shade = 0;

	if (t->textured) {
		switch (t->pf) {
		case 0 : /* 1555 */
		case 1 : /* 565 */
		case 2 : /* 4444 */
			miptype = 2;
			if (t->mode & 2) {
				miptype = 3;
				t->address += 0x800;
			}
			break;

		case 3 : /* yuv422 */
			if (!(t->mode & 2))
				miptype = -1;
			break;

		case 5 : /* 4bpp palette */
		case 6 : /* 8bpp palette */
			miptype = t->pf == 6;
			if (t->mode & 2) {
				miptype = 3;
				t->address += 0x800;
			}
			t->palette_format = pal_ram_ctrl & 3;
			t->palette_base = (t->palette & (t->pf == 6 ? 0x30 : 0x3f)) << 4;
			break;
		}
	}
	tex_set_functions(t);

	if (t->mipmapped) {
		/*
		 * full offset tables for reference,
		 * we don't do mipmapping, so don't use anything < 8x8
		 * first table is half-bytes
		 */

		/*
		 * 4BPP palette textures
		 * Texture size _4-bit_ offset value for starting address
		 * 1x1          0x00003
		 * 2x2          0x00004
		 * 4x4          0x00008
		 * 8x8          0x00018
		 * 16x16        0x00058
		 * 32x32        0x00158
		 * 64x64        0x00558
		 * 128x128      0x01558
		 * 256x256      0x05558
		 * 512x512      0x15558
		 * 1024x1024    0x55558
		 */

		/*
		 * 8BPP palette textures
		 * Texture size Byte offset value for starting address
		 * 1x1          0x00003
		 * 2x2          0x00004
		 * 4x4          0x00008
		 * 8x8          0x00018
		 * 16x16        0x00058
		 * 32x32        0x00158
		 * 64x64        0x00558
		 * 128x128      0x01558
		 * 256x256      0x05558
		 * 512x512      0x15558
		 * 1024x1024    0x55558
		 */

		/*
		 * Non-palette textures
		 * Texture size Byte offset value for starting address
		 * 1x1          0x00006
		 * 2x2          0x00008
		 * 4x4          0x00010
		 * 8x8          0x00030
		 * 16x16        0x000B0
		 * 32x32        0x002B0
		 * 64x64        0x00AB0
		 * 128x128      0x02AB0
		 * 256x256      0x0AAB0
		 * 512x512      0x2AAB0
		 * 1024x1024    0xAAAB0
		 */

		/*
		 * VQ textures
		 * Texture size Byte offset value for starting address
		 * 1x1          0x00000
		 * 2x2          0x00001
		 * 4x4          0x00002
		 * 8x8          0x00006
		 * 16x16        0x00016
		 * 32x32        0x00056
		 * 64x64        0x00156
		 * 128x128      0x00556
		 * 256x256      0x01556
		 * 512x512      0x05556
		 * 1024x1024    0x15556
		 */

		static const int mipmap_4_8_offset[8] = { 0x00018, 0x00058, 0x00158, 0x00558, 0x01558, 0x05558, 0x15558, 0x55558 }; /* 4bpp (4bit offset) / 8bpp (8bit offset) */
		static const int mipmap_np_offset[8] = { 0x00030, 0x000B0, 0x002B0, 0x00AB0, 0x02AB0, 0x0AAB0, 0x2AAB0, 0xAAAB0 }; /* nonpalette textures */
		static const int mipmap_vq_offset[8] = { 0x00006, 0x00016, 0x00056, 0x00156, 0x00556, 0x01556, 0x05556, 0x15556 }; /* vq textures */

		switch (miptype) {
		case 0 : /* 4bpp */
			t->address += mipmap_4_8_offset[(t->sizes) & 7] >> 1;
			break;

		case 1 : /* 8bpp */
			t->address += mipmap_4_8_offset[(t->sizes) & 7];
			break;

		case 2 : /* nonpalette */
			t->address += mipmap_np_offset[(t->sizes) & 7];
			break;

		case 3 : /* vq */
			t->address += mipmap_vq_offset[(t->sizes) & 7];
			break;
		}
	}

}

static READ32_HANDLER(id_r)
{
	return 0x17fd11db;
}

static READ32_HANDLER(revision_r)
{
	return 0x00000011;
}

static READ32_HANDLER(softreset_r)
{
	return softreset;
}

static void pvr_wait_render(void)
{
	if (render_job.pending) {
		osd_async_wait(render_job.id);
		grab[renderselect].busy = 0;
		render_job.pending = 0;
	}
}

static WRITE32_HANDLER(softreset_w)
{
	COMBINE_DATA(&softreset);
	/*
	 * The TA reset touches only the TA state of this thread: the render of the
	 * previous frame goes on, as games reset the TA every frame while it runs.
	 */
	if (softreset & 1) {
		listtype_used = 0;
	}
	if (softreset & 2) {
		/* the core reset frees the buffers the render can be reading */
		pvr_wait_render();
		if (start_render_received == 1) {
			for (int a = 0; a < grab_count; a++)
				if (grab[a].busy == 1)
					grab[a].busy = 0;
			start_render_received = 0;
		}
	}
}

static void pvr_render_async(void* arg)
{
	unsigned i;

	(void)arg;

	if (render_job.scanout) {
		render_to_accumulation_buffer(render_job.scanout, render_job.background);
		return;
	}

	render_to_accumulation_buffer(fake_accumulationbuffer_bitmap, render_job.background);
	for (i = 0; i < render_job.count; i++) {
		UINT16 tile = render_job.tile[i];
		int x = (tile & 0x3f) * 32;
		int y = (tile >> 6) * 32;
		pvr_accumulationbuffer_to_framebuffer(x, y);
		/* The decoded VQ textures over the rendered rows are stale. */
		if (render_job.ram == dc_texture_ram && vq_texture_pixels) {
			UINT32 first = fb_w_sof1 + y * (fb_w_linestride << 3);
			pvr_vq_texture_write_range(first, first + 32 * (fb_w_linestride << 3) - 1);
		}
	}
}

/**
 * Queue the render of the selected tiles to the graphic thread.
 */
/**
 * Extend the tiles to their bounding rectangle. The NAOMI 2 games divide the
 * screen between the two CLX2 as a chessboard, and this one draws it all.
 */
static void pvr_fill_tiles(void)
{
	unsigned left = 63, top = 63, right = 0, bottom = 0;
	unsigned i, x, y;

	for (i = 0; i < render_job.count; ++i) {
		x = render_job.tile[i] & 63;
		y = render_job.tile[i] >> 6;
		left = MIN(left, x);
		top = MIN(top, y);
		right = MAX(right, x);
		bottom = MAX(bottom, y);
	}
	render_job.count = 0;
	for (y = top; y <= bottom; ++y)
		for (x = left; x <= right; ++x)
			render_job.tile[render_job.count++] = (y << 6) | x;
}

struct pvr_strip_order {
	int pass;
	float depth;
	int index;
};

static int pvr_strip_compare(const void* void_a, const void* void_b)
{
	const struct pvr_strip_order* a = void_a;
	const struct pvr_strip_order* b = void_b;

	if (a->pass != b->pass)
		return a->pass - b->pass;
	if (a->depth != b->depth)
		return a->depth < b->depth ? -1 : 1;
	return a->index - b->index;
}

/**
 * Get the minimum alpha of the pixels that write the depth in a sorted strip.
 * Only the pixels hiding what is behind them can discard the strips drawn later.
 * The others are blended by the hardware in any case, and a strip sorted in the
 * wrong order must not disappear, like the flames in The House of the Dead 2.
 */
static int pvr_sorted_depth_alpha(const texinfo* t)
{
	if (!t->blend_enabled || (t->blend_mode & 7) == 0) /* zero as destination factor */
		return 0;
	if ((t->blend_mode & 7) == 5) /* inverse of the source alpha */
		return 255;
	return PVR_DEPTH_NEVER;
}

/**
 * Sort the strips as drawn by the hardware: the opaque ones, the punch-through
 * ones, and at the end the translucent ones, from the farthest to the nearest
 * if the game leaves their sorting to the hardware. The hardware sorts every
 * pixel, here the order is by the farthest vertex of the strip.
 */
static void pvr_sort_strips(receiveddata* data, int auto_sort)
{
	static struct pvr_strip_order order[PVR_STRIP_MAX];
	static strip sorted[PVR_STRIP_MAX];
	int moved = 0;
	int i, vertex;

	for (i = 0; i < data->strips_size; ++i) {
		strip* s = &data->strips[i];
		int depth_alpha = auto_sort && s->ti.list == 2 ? pvr_sorted_depth_alpha(&s->ti) : 0;

		/* like the order, it is already set if the same scene is rendered again */
		if (s->ti.depth_alpha != depth_alpha)
			s->ti.depth_alpha = depth_alpha;
		order[i].pass = s->ti.list == 2 ? 2 : s->ti.list == 4;
		order[i].depth = 0;
		order[i].index = i;
		if (auto_sort && order[i].pass == 2 && s->evert >= s->svert) {
			order[i].depth = data->verts[s->svert].w;
			for (vertex = s->svert + 1; vertex <= s->evert; ++vertex)
				order[i].depth = MIN(order[i].depth, data->verts[vertex].w);
		}
		moved |= i && pvr_strip_compare(&order[i - 1], &order[i]) > 0;
	}

	/*
	 * If the same scene is rendered again the strips are already sorted, and they
	 * must not be written, because the graphic thread can be still reading them.
	 */
	if (!moved)
		return;
	qsort(order, data->strips_size, sizeof(order[0]), pvr_strip_compare);
	for (i = 0; i < data->strips_size; ++i)
		sorted[i] = data->strips[order[i].index];
	memcpy(data->strips, sorted, data->strips_size * sizeof(sorted[0]));
}

static void pvr_gl_screen_forget(void)
{
	int i;

	for (i = 0; i < ARRAY_LENGTH(gl_screen); ++i)
		gl_screen[i].list = -1;
}

static void pvr_gl_screen_add(const struct pvr_gl_target* target, int list)
{
	int i = 0;

	/* replace the same screen, or the oldest one */
	while (i < ARRAY_LENGTH(gl_screen) - 1 && (gl_screen[i].list < 0 || gl_screen[i].target.base != target->base))
		++i;
	for (; i > 0; --i)
		gl_screen[i] = gl_screen[i - 1];
	gl_screen[0].target = *target;
	gl_screen[0].list = list;
}

/**
 * Check if a buffer has the scene of a screen that can be still displayed
 */
static int pvr_gl_screen_uses(int list)
{
	int i;

	for (i = 0; i < ARRAY_LENGTH(gl_screen); ++i)
		if (gl_screen[i].list == list)
			return 1;
	return 0;
}

static void pvr_gl_start_render(receiveddata* data)
{
	struct pvr_gl_target target;
	unsigned i;

	target.base = fb_w_sof1 & PVR_VRAM_MASK;
	target.pitch = fb_w_linestride ? fb_w_linestride << 3 : PVR_RGB16_PITCH;
	target.texture = (fb_w_sof1 & 0x01000000) != 0;
	target.background = render_job.background;
	target.alpha_ref = pt_alpha_ref & 0xff;
	target.left = PVR_RASTER_WIDTH;
	target.top = PVR_RASTER_HEIGHT;
	target.right = target.bottom = 0;
	for (i = 0; i < render_job.count; i++) {
		int x = (render_job.tile[i] & 0x3f) * 32;
		int y = (render_job.tile[i] >> 6) * 32;
		target.left = MIN(target.left, x);
		target.top = MIN(target.top, y);
		target.right = MAX(target.right, x + 32);
		target.bottom = MAX(target.bottom, y + 32);
	}
	target.right = MIN(target.right, PVR_RASTER_WIDTH);
	target.bottom = MIN(target.bottom, PVR_RASTER_HEIGHT);
	pvr_gl_render(data, &target);
	if (!target.texture)
		pvr_gl_screen_add(&target, data - grab);
}

static WRITE32_HANDLER(startrender_w)
{
	int a;

	pvr_wait_render();
	for (a = 0; a < grab_count; a++) {
		if (grab[a].ispbase == param_base && grab[a].valid) {
			unsigned stride = fpu_param_cfg & 0x200000 ? 24 : 20;
			unsigned address = region_base;
			unsigned tile;
			unsigned count = ARRAY_LENGTH(render_job.tile);

			renderselect = a;
			/* with OpenGL the buffers are released when drawn, and not by the core reset */
			if (!pvr_gl_active) {
				grab[a].busy = 1;
				start_render_received = 1;
			}
			grab[a].fbwsof1 = fb_w_sof1;
			grab[a].fbwsof2 = fb_w_sof2;

			/* Read the tile table before the worker writes the framebuffer. */
			render_job.background = program_read_dword_64le(0x05000000 |
					((((isp_backgnd_t & 0xfffff8) >> 1) + 24) & PVR_VRAM_MASK));
			/*
			 * Without the use alpha bit in the TSP word the plane is opaque, whatever
			 * the alpha of its color. The games blend with the destination alpha over it.
			 */
			if (!(program_read_dword_64le(0x05000000 |
				((((isp_backgnd_t & 0xfffff8) >> 1) + 4) & PVR_VRAM_MASK)) & 0x100000))
				render_job.background |= 0xff000000;
			for (tile = 0; tile < count; tile++, address += stride) {
				UINT32 entry = program_read_dword_64le(0x05000000 | (address & PVR_VRAM_MASK));
				render_job.tile[tile] = (entry >> 2) & 0xfff;
				if (entry & 0x80000000)
					break;
			}

			render_job.count = tile < count ? tile + 1 : count;
			if (pvr_render_flags & PVR_RENDER_FULL_SCREEN)
				pvr_fill_tiles();
			if (pvr_render_flags & PVR_RENDER_SORT_TRANSLUCENT) {
				/* the bit 29 of the first tile disables the sorting */
				pvr_sort_strips(&grab[a], !(fpu_param_cfg & 0x200000)
					|| !(program_read_dword_64le(0x05000000 | (region_base & PVR_VRAM_MASK)) & 0x20000000));
			}
			if (pvr_gl_active) {
				pvr_gl_start_render(&grab[a]);
				timer_adjust(endofrender_timer_isp, pvr_cpu_time(tile * 25 + 2000000), 0, TIME_NEVER);
				break;
			}
			/*
			 * With the bit 24 of the address, the render goes to the 64-bit
			 * texture area, as in Flycast, and the games draw it as a texture
			 * (Virtua Tennis in the attract mode). It leaves the cached
			 * screens unchanged.
			 */
			if (fb_w_sof1 & 0x01000000) {
				render_job.ram = dc_texture_ram;
				render_job.scanout = NULL;
			} else {
				render_job.ram = dc_framebuffer_ram;
				render_job.scanout = scanouts[0].bitmap ? pvr_prepare_scanout() : NULL;
			}
			render_job.bilinear = options.render_accurate;
			render_job.alpha_ref = MAX(pt_alpha_ref & 0xff, 1);
			render_job.pending = 1;
			render_job.id = osd_async_run(pvr_render_async, NULL);
			timer_adjust(endofrender_timer_isp, pvr_cpu_time(tile * 25 + 2000000), 0, TIME_NEVER);
			break;
		}
	}
}

static READ32_HANDLER(param_base_r)
{
	return param_base;
}

static WRITE32_HANDLER(param_base_w)
{
	COMBINE_DATA(&param_base);
}

static READ32_HANDLER(region_base_r)
{
	return region_base;
}

static WRITE32_HANDLER(region_base_w)
{
	COMBINE_DATA(&region_base);
}

static READ32_HANDLER(vo_border_col_r)
{
	return vo_border_col;
}

static WRITE32_HANDLER(vo_border_col_w)
{
	COMBINE_DATA(&vo_border_col);
}

static READ32_HANDLER(fb_r_ctrl_r)
{
	return fb_r_ctrl;
}

static WRITE32_HANDLER(fb_r_ctrl_w)
{
	pvr_wait_render();
	COMBINE_DATA(&fb_r_ctrl);
}

static READ32_HANDLER(fb_w_ctrl_r)
{
	return fb_w_ctrl;
}

static WRITE32_HANDLER(fb_w_ctrl_w)
{
	pvr_wait_render();
	COMBINE_DATA(&fb_w_ctrl);
}

static READ32_HANDLER(fb_w_linestride_r)
{
	return fb_w_linestride;
}

static WRITE32_HANDLER(fb_w_linestride_w)
{
	pvr_wait_render();
	COMBINE_DATA(&fb_w_linestride);
}

static READ32_HANDLER(fb_r_sof1_r)
{
	return fb_r_sof1;
}

static WRITE32_HANDLER(fb_r_sof1_w)
{
	COMBINE_DATA(&fb_r_sof1);
}

static READ32_HANDLER(fb_r_sof2_r)
{
	return fb_r_sof2;
}

static WRITE32_HANDLER(fb_r_sof2_w)
{
	COMBINE_DATA(&fb_r_sof2);
}

static READ32_HANDLER(fb_r_size_r)
{
	return fb_r_size;
}

static WRITE32_HANDLER(fb_r_size_w)
{
	COMBINE_DATA(&fb_r_size);
}

static READ32_HANDLER(fb_w_sof1_r)
{
	return fb_w_sof1;
}

static WRITE32_HANDLER(fb_w_sof1_w)
{
	pvr_wait_render();
	COMBINE_DATA(&fb_w_sof1);
}

static READ32_HANDLER(fb_w_sof2_r)
{
	return fb_w_sof2;
}

static WRITE32_HANDLER(fb_w_sof2_w)
{
	COMBINE_DATA(&fb_w_sof2);
}

static READ32_HANDLER(fb_x_clip_r)
{
	return fb_x_clip;
}

static WRITE32_HANDLER(fb_x_clip_w)
{
	COMBINE_DATA(&fb_x_clip);
}

static READ32_HANDLER(fb_y_clip_r)
{
	return fb_y_clip;
}

static WRITE32_HANDLER(fb_y_clip_w)
{
	COMBINE_DATA(&fb_y_clip);
}

static READ32_HANDLER(fpu_param_cfg_r)
{
	return fpu_param_cfg;
}

static WRITE32_HANDLER(fpu_param_cfg_w)
{
	COMBINE_DATA(&fpu_param_cfg);
}

static READ32_HANDLER(isp_backgnd_t_r)
{
	return isp_backgnd_t;
}

static WRITE32_HANDLER(isp_backgnd_t_w)
{
	COMBINE_DATA(&isp_backgnd_t);
}

static READ32_HANDLER(spg_hblank_int_r)
{
	return spg_hblank_int;
}

static WRITE32_HANDLER(spg_hblank_int_w)
{
	UINT32 previous = spg_hblank_int;
	COMBINE_DATA(&spg_hblank_int);
	if ((previous ^ spg_hblank_int) & 0x33ff)
		pvr_resume_scanline_timer();
}

static READ32_HANDLER(spg_vblank_int_r)
{
	return spg_vblank_int;
}

static WRITE32_HANDLER(spg_vblank_int_w)
{
	UINT32 previous = spg_vblank_int;
	COMBINE_DATA(&spg_vblank_int);
	if ((previous ^ spg_vblank_int) & 0x03ff03ff)
		pvr_resume_scanline_timer();
}

static READ32_HANDLER(spg_control_r)
{
	return spg_control;
}

static WRITE32_HANDLER(spg_control_w)
{
	UINT32 previous = spg_control;
	COMBINE_DATA(&spg_control);
	if ((previous ^ spg_control) & 0x10)
		pvr_resume_scanline_timer();
	update_screen_format();
}

static READ32_HANDLER(spg_hblank_r)
{
	return spg_hblank;
}

static WRITE32_HANDLER(spg_hblank_w)
{
	COMBINE_DATA(&spg_hblank);
	update_screen_format();
}

static READ32_HANDLER(spg_load_r)
{
	return spg_load;
}

static WRITE32_HANDLER(spg_load_w)
{
	COMBINE_DATA(&spg_load);
	update_screen_format();
}

static READ32_HANDLER(spg_vblank_r)
{
	return spg_vblank;
}

static WRITE32_HANDLER(spg_vblank_w)
{
	COMBINE_DATA(&spg_vblank);
	update_screen_format();
}

static READ32_HANDLER(spg_width_r)
{
	return spg_width;
}

static WRITE32_HANDLER(spg_width_w)
{
	COMBINE_DATA(&spg_width);
	update_screen_format();
}

static READ32_HANDLER(text_control_r)
{
	return text_control;
}

static WRITE32_HANDLER(text_control_w)
{
	COMBINE_DATA(&text_control);
}

static READ32_HANDLER(vo_control_r)
{
	return vo_control;
}

static WRITE32_HANDLER(vo_control_w)
{
	COMBINE_DATA(&vo_control);
}

static READ32_HANDLER(vo_startx_r)
{
	return vo_startx;
}

static WRITE32_HANDLER(vo_startx_w)
{
	COMBINE_DATA(&vo_startx);
	update_screen_format();
}

static READ32_HANDLER(vo_starty_r)
{
	return vo_starty;
}

static WRITE32_HANDLER(vo_starty_w)
{
	COMBINE_DATA(&vo_starty);
	update_screen_format();
}

static READ32_HANDLER(pal_ram_ctrl_r)
{
	return pal_ram_ctrl;
}

static WRITE32_HANDLER(pal_ram_ctrl_w)
{
	COMBINE_DATA(&pal_ram_ctrl);
}

static READ32_HANDLER(spg_trigger_pos_r)
{
	return spg_trigger_pos;
}

static void lightgun_latch(int position)
{
	spg_trigger_pos = position;
}

double pvr_aim_lightgun(int x, int y)
{
	int line = ((spg_vblank_int >> 16) & 0x3ff) + y;
	int position = (line << 16) | (x + 286);
	double delay = cpu_getscanlinetime(line);

	/* the games take a position equal to the previous one as off screen, */
	/* only in this case move it by one pixel */
	if (position == lightgun_last)
		position ^= 1;
	lightgun_last = position;

	timer_adjust(lightgun_timer, delay, position, TIME_NEVER);
	return delay;
}

static READ32_HANDLER(spg_status_r)
{
	UINT32 fieldnum = (cpu_getcurrentframe() & 1) ? 1 : 0;
	INT32 spg_hbstart = spg_hblank & 0x3ff;
	INT32 spg_hbend = (spg_hblank >> 16) & 0x3ff;
	INT32 spg_vbstart = spg_vblank & 0x3ff;
	INT32 spg_vbend = (spg_vblank >> 16) & 0x3ff;

	UINT32 vsync = ((cpu_getscanline() >= spg_vbstart) || (cpu_getscanline() < spg_vbend)) ? 0 : 1;
	UINT32 hsync = ((cpu_gethorzbeampos() >= spg_hbstart) || (cpu_gethorzbeampos() < spg_hbend)) ? 0 : 1;
	/* FIXME: following is just a wild guess */
	UINT32 blank = ((cpu_getscanline() >= spg_vbstart) || (cpu_getscanline() < spg_vbend) ||
		(cpu_gethorzbeampos() >= spg_hbstart) || (cpu_gethorzbeampos() < spg_hbend)) ? 0 : 1;
	if (vo_control & 4) {
		blank ^= 1;
	}
	if (vo_control & 2) {
		vsync ^= 1;
	}
	if (vo_control & 1) {
		hsync ^= 1;
	}

	return (vsync << 13) | (hsync << 12) | (blank << 11) | (fieldnum << 10) | (cpu_getscanline() & 0x3ff);
}

static READ32_HANDLER(ta_ol_base_r)
{
	return ta_ol_base;
}

static WRITE32_HANDLER(ta_ol_base_w)
{
	COMBINE_DATA(&ta_ol_base);
}

static READ32_HANDLER(ta_isp_base_r)
{
	return ta_isp_base;
}

static WRITE32_HANDLER(ta_isp_base_w)
{
	COMBINE_DATA(&ta_isp_base);
}

static READ32_HANDLER(ta_ol_limit_r)
{
	return ta_ol_limit;
}

static WRITE32_HANDLER(ta_ol_limit_w)
{
	COMBINE_DATA(&ta_ol_limit);
}

static READ32_HANDLER(ta_isp_limit_r)
{
	return ta_isp_limit;
}

static WRITE32_HANDLER(ta_isp_limit_w)
{
	COMBINE_DATA(&ta_isp_limit);
}

static READ32_HANDLER(ta_next_opb_r)
{
	return ta_next_opb;
}

static READ32_HANDLER(ta_itp_current_r)
{
	return ta_itp_current;
}

static READ32_HANDLER(ta_alloc_ctrl_r)
{
	return ta_alloc_ctrl;
}

static WRITE32_HANDLER(ta_alloc_ctrl_w)
{
	COMBINE_DATA(&ta_alloc_ctrl);
}

static READ32_HANDLER(ta_list_init_r)
{
	return 0; /* bit 31 always return 0, a probable left-over in Crazy Taxi reads this and discards the read (?) */
}

/**
 * Ensure that a buffer is free for a new list. The ones of the queued renders,
 * and of the last screens, must not be found again with the ISP address of the
 * new list.
 */
static void pvr_gl_prepare_list(void)
{
	int a, available = 0;

	pvr_gl_reclaim();
	for (a = 0; a < grab_count; a++) {
		if (!grab[a].busy && !pvr_gl_screen_uses(a))
			available = 1;
		else if (grab[a].ispbase == ta_isp_base)
			grab[a].ispbase = 0xffffffff;
	}
	if (available)
		return;

	/* the save states are less important than the speed */
	pvr_gl_screen_forget();
	for (a = 0; a < grab_count; a++)
		if (!grab[a].busy)
			return;
	pvr_gl_flush();
}

static WRITE32_HANDLER(ta_list_init_w)
{
	if (data & 0x80000000) {
		/* Preserve the current list slot when the TA reuses its ISP address. */
		if (render_job.pending && grab[renderselect].ispbase == ta_isp_base)
			pvr_wait_render();
		tafifo_pos = 0;
		tafifo_mask = 7;
		tafifo_vertexwords = 8;
		tafifo_listtype = -1;
		ta_next_opb = ta_next_opb_init;
		ta_itp_current = ta_isp_base;
		alloc_ctrl_OPB_Mode = ta_alloc_ctrl & 0x100000; /* 0 up 1 down */
		alloc_ctrl_PT_OPB = (4 << ((ta_alloc_ctrl >> 16) & 3)) & 0x38; /* number of 32 bit words (0,8,16,32) */
		alloc_ctrl_TM_OPB = (4 << ((ta_alloc_ctrl >> 12) & 3)) & 0x38;
		alloc_ctrl_T_OPB = (4 << ((ta_alloc_ctrl >> 8) & 3)) & 0x38;
		alloc_ctrl_OM_OPB = (4 << ((ta_alloc_ctrl >> 4) & 3)) & 0x38;
		alloc_ctrl_O_OPB = (4 << ((ta_alloc_ctrl >> 0) & 3)) & 0x38;
		listtype_used |= (1 + 4);
		/* use ta_isp_base and select buffer for grab data */
		grabsel = -1;
		if (pvr_gl_active)
			pvr_gl_prepare_list();
		/* try to find already used buffer but not busy */
		for (int a = 0; a < grab_count; a++)
			if ((grab[a].ispbase == ta_isp_base) && (grab[a].busy == 0) && (grab[a].valid == 1)) {
				grabsel = a;
				break;
			}

		/* try a buffer not used yet */
		if (grabsel < 0)
			for (int a = 0; a < grab_count; a++)
				if (grab[a].valid == 0) {
					grabsel = a;
					break;
				}

		/* find a non busy buffer starting from the last one used */
		if (grabsel < 0)
			for (int a = 1; a <= grab_count; a++) {
				int candidate = (grabsellast + a) % grab_count;
				if (!grab[candidate].busy && !pvr_gl_screen_uses(candidate)) {
					grabsel = candidate;
					break;
				}
			}

		if (grabsel < 0)
			assert_always(0, "TA grabber error B!\n");
		grabsellast = grabsel;
		grab[grabsel].ispbase = ta_isp_base;
		grab[grabsel].busy = 0;
		grab[grabsel].valid = 1;
		grab[grabsel].verts_size = 0;
		grab[grabsel].strips_size = 0;

	}
}

static READ32_HANDLER(ta_yuv_tex_base_r)
{
	return ta_yuv_tex_base;
}

static WRITE32_HANDLER(ta_yuv_tex_base_w)
{
	COMBINE_DATA(&ta_yuv_tex_base);

	ta_yuv_index = 0;
	ta_yuv_x = 0;
	ta_yuv_y = 0;

}

static READ32_HANDLER(ta_yuv_tex_ctrl_r)
{
	return ta_yuv_tex_ctrl;
}

static WRITE32_HANDLER(ta_yuv_tex_ctrl_w)
{
	COMBINE_DATA(&ta_yuv_tex_ctrl);
	ta_yuv_x_size = ((ta_yuv_tex_ctrl & 0x3f) + 1) * 16;
	ta_yuv_y_size = (((ta_yuv_tex_ctrl >> 8) & 0x3f) + 1) * 16;
	if (ta_yuv_tex_ctrl & 0x01010000)
		fatalerror("YUV with setting %08x", ta_yuv_tex_ctrl);
}

/**
 * TODO
 */
static READ32_HANDLER(ta_yuv_tex_cnt_r)
{
	return ta_yuv_tex_cnt;
}

static WRITE32_HANDLER(ta_yuv_tex_cnt_w)
{
	COMBINE_DATA(&ta_yuv_tex_cnt);
}

static WRITE32_HANDLER(ta_list_cont_w)
{
	if (data & 0x80000000) {
		tafifo_listtype = -1; /* no list being received */
		listtype_used |= (1 + 4);
	}
}

static READ32_HANDLER(ta_next_opb_init_r)
{
	return ta_next_opb_init;
}

static WRITE32_HANDLER(ta_next_opb_init_w)
{
	COMBINE_DATA(&ta_next_opb_init);
}

static READ32_HANDLER(pt_alpha_ref_r)
{
	return pt_alpha_ref;
}

static WRITE32_HANDLER(pt_alpha_ref_w)
{
	COMBINE_DATA(&pt_alpha_ref);
}

static READ32_HANDLER(fog_table_r)
{
	return fog_table[offset];
}

static WRITE32_HANDLER(fog_table_w)
{
	COMBINE_DATA(fog_table + offset);
}

static READ32_HANDLER(palette_r)
{
	return palette[offset];
}

static void pvr_decode_palette_entry(unsigned offset)
{
	UINT16 color = palette[offset];

	/* Pending lists can still use the palette format selected when they were submitted. */
	palette_argb[0][offset] = cv_1555(color);
	palette_argb[1][offset] = cv_565(color);
	palette_argb[2][offset] = cv_4444(color);
}

static WRITE32_HANDLER(palette_w)
{
	if (pvr_gl_active) {
		COMBINE_DATA(palette + offset);
		pvr_gl_palette_write();
		return;
	}
	pvr_wait_render();
	COMBINE_DATA(palette + offset);
	pvr_decode_palette_entry(offset);
}

static void update_screen_format(void)
{
	static const int clocks[4] = { 26944080, 13458568, 13462800, 26944080 };
	int width = (spg_load & 0x3ff) + 1;
	int height = ((spg_load >> 16) & 0x3ff) + 1;
	int visible_width = (int)(spg_hblank & 0x3ff) - (int)((spg_hblank >> 16) & 0x3ff);
	int clock = clocks[(spg_control >> 6) & 3] * (1 + ((spg_control >> 4) & 1));
	float refresh = (float)clock / (width * height);
	int start_x = (int)(vo_startx & 0x3ff) - (int)((spg_hblank >> 16) & 0x3ff);
	/* crop the black borders of the active area around the 640 pixels framebuffer */
	int left = MAX(start_x, 0);
	int right = MIN(left + 640, visible_width) - 1;
	/* games drawing only 448 lines leave 16 black ones above and below */
	int top = (pvr_render_flags & PVR_RENDER_CROP_448) ? 16 : 0;
	int bottom = 479 - top;
	int resize = right - left + 1 >= 320 && visible_width <= Machine->drv->screen_width
		&& (left != Machine->visible_area.min_x || right != Machine->visible_area.max_x
		|| top != Machine->visible_area.min_y || bottom != Machine->visible_area.max_y);
	int retime = width >= 640 && height >= 240 && refresh != Machine->refresh_rate;

	/* Keep the already scheduled line on the old clock, as in per-line mode. */
	if (resize || retime)
		pvr_resume_scanline_timer();
	if (resize)
		set_visible_area(left, right, top, bottom);
	if (retime)
		set_refresh_rate(refresh);
}

static READ32_HANDLER(sb_pdstap_r)
{
	return sb_pdstap;
}

static WRITE32_HANDLER(sb_pdstap_w)
{
	COMBINE_DATA(&sb_pdstap);
	m_pvr_dma.pvr_addr = sb_pdstap;
}

static READ32_HANDLER(sb_pdstar_r)
{
	return sb_pdstar;
}

static WRITE32_HANDLER(sb_pdstar_w)
{
	COMBINE_DATA(&sb_pdstar);
	m_pvr_dma.sys_addr = sb_pdstar;
}

static READ32_HANDLER(sb_pdlen_r)
{
	return sb_pdlen;
}

static WRITE32_HANDLER(sb_pdlen_w)
{
	COMBINE_DATA(&sb_pdlen);
	m_pvr_dma.size = sb_pdlen;
}

static READ32_HANDLER(sb_pddir_r)
{
	return sb_pddir;
}

static WRITE32_HANDLER(sb_pddir_w)
{
	COMBINE_DATA(&sb_pddir);
	m_pvr_dma.dir = sb_pddir;
}

static READ32_HANDLER(sb_pdtsel_r)
{
	return sb_pdtsel;
}

static WRITE32_HANDLER(sb_pdtsel_w)
{
	COMBINE_DATA(&sb_pdtsel);
	m_pvr_dma.sel = sb_pdtsel & 1;
}

static READ32_HANDLER(sb_pden_r)
{
	return sb_pden;
}

static WRITE32_HANDLER(sb_pden_w)
{
	COMBINE_DATA(&sb_pden);
	m_pvr_dma.flag = sb_pden & 1;
}

static READ32_HANDLER(sb_pdst_r)
{
	return sb_pdst;
}

static WRITE32_HANDLER(sb_pdst_w)
{
	COMBINE_DATA(&sb_pdst);

	UINT32 old = m_pvr_dma.start & 1;
	m_pvr_dma.start = sb_pdst & 1;

	if (((old & 1) == 0) && m_pvr_dma.flag && m_pvr_dma.start && ((m_pvr_dma.sel & 1) == 0)) /* 0 -> 1 */
		pvr_dma_execute();
}

static READ32_HANDLER(sb_pdapro_r)
{
	return sb_pdapro;
}

static WRITE32_HANDLER(sb_pdapro_w)
{
	COMBINE_DATA(&sb_pdapro);
}

static void pvr_list_irq(int list)
{
	list_pending[list] = 0;
	pvr_irq(EOXFER_OPLST_IRQ + list);
}

/**
 * End of a list. The timers are allocated because the save states are not
 * possible with the temporary ones running.
 */
static void pvr_list_end(int list)
{
	/* never lose an interrupt */
	if (list_pending[list])
		pvr_list_irq(list);
	list_pending[list] = 1;
	timer_adjust(list_timer[list], TIME_IN_USEC(100), list, TIME_NEVER);
}

static void pvr_set_clip(strip* ts)
{
	ts->clip_mode = userclip;
	ts->clip = userclip_rect;
	ts->ti.min_x = 0;
	ts->ti.max_x = PVR_RASTER_WIDTH;
}

/**
 * Check if there is room for a new strip, or for more vertices of the current one.
 */
static int pvr_strip_room(const receiveddata* rd, int count)
{
	return rd->verts_size <= PVR_VERTEX_MAX - count && rd->strips_size < PVR_STRIP_MAX;
}

static void process_ta_fifo()
{
	/*
	 * first byte in the buffer is the Parameter Control Word
	 *
	 * pppp pppp gggg gggg oooo oooo oooo oooo
	 *
	 * p = para control
	 * g = group control
	 * o = object control
	 */

	receiveddata* rd = &grab[grabsel];

	/* The active geometry buffer belongs to the worker until it completes. */
	if (renderselect == grabsel)
		pvr_wait_render();

	/* Para Control */
	paracontrol = (tafifo_buff[0] >> 24) & 0xff;
	/*
	 * 0 end of list
	 * 1 user tile clip
	 * 2 object list set
	 * 3 reserved
	 * 4 polygon/modifier volume
	 * 5 sprite
	 * 6 reserved
	 * 7 vertex
	 */
	paratype = (paracontrol >> 5) & 7;
	endofstrip = (paracontrol >> 4) & 1;
	listtype = (paracontrol >> 0) & 7;
	if ((paratype >= 4) && (paratype <= 6)) {
		global_paratype = paratype;
		/* Group Control */
		groupcontrol = (tafifo_buff[0] >> 16) & 0xff;
		groupen = (groupcontrol >> 7) & 1;
		striplen = (groupcontrol >> 2) & 3;
		userclip = (groupcontrol >> 0) & 3;
		/* Obj Control */
		objcontrol = (tafifo_buff[0] >> 0) & 0xffff;
		shadow = (objcontrol >> 7) & 1;
		volume = (objcontrol >> 6) & 1;
		coltype = (objcontrol >> 4) & 3;
		texture = (objcontrol >> 3) & 1;
		offfset = (objcontrol >> 2) & 1;
		gouraud = (objcontrol >> 1) & 1;
		uv16bit = (objcontrol >> 0) & 1;
	}

	/* check if we need 8 words more */
	if (tafifo_mask == 7) {
		parameterconfig = pvr_parameterconfig[objcontrol & 0x3d];
		/* decide number of words per vertex */
		if (paratype == 7) {
			if ((global_paratype == 5) || (tafifo_listtype == 1) || (tafifo_listtype == 3))
				tafifo_vertexwords = 16;
			if (tafifo_vertexwords == 16) {
				tafifo_mask = 15;
				tafifo_pos = 8;
				return;
			}
		}
		/* decide number of words when not a vertex */
		tafifo_vertexwords = pvr_wordsvertex[parameterconfig];
		if ((paratype == 4) && ((listtype != 1) && (listtype != 3)))
			if (pvr_wordspolygon[parameterconfig] == 16) {
				tafifo_mask = 15;
				tafifo_pos = 8;
				return;
			}
	}
	tafifo_mask = 7;

	/*
	 * now we heve all the needed words
	 * here we should generate the data for the various tiles
	 * for now, just interpret their meaning
	 */
	if (paratype == 0) { /* end of list */
		/* Process transfer FIFO done irqs here */
		/* FIXME: timing of these */
		if (tafifo_listtype >= 0 && tafifo_listtype < ARRAY_LENGTH(list_timer))
			pvr_list_end(tafifo_listtype);
		tafifo_listtype = -1; /* no list being received */
		listtype_used |= (2 + 8);
	} else if (paratype == 1) { /* user tile clip, in units of 32x32 tiles with inclusive maximums */
		userclip_rect.min_x = (tafifo_buff[4] & 0x3f) * 32;
		userclip_rect.min_y = (tafifo_buff[5] & 0x3f) * 32;
		userclip_rect.max_x = ((tafifo_buff[6] & 0x3f) + 1) * 32;
		userclip_rect.max_y = ((tafifo_buff[7] & 0x3f) + 1) * 32;
	} else if (paratype > 3) { /* object list set and unknown types are ignored */
		/*
		 * global parameter or vertex parameter
		 * set type of list currently being received
		 */
		if ((paratype == 4) || (paratype == 5) || (paratype == 6)) {
			if (tafifo_listtype < 0) {
				tafifo_listtype = listtype;
			}
		}
		listtype_used = listtype_used ^ (listtype_used & 3);

		if ((paratype == 4) || (paratype == 5)) { /* quad or polygon */
			depthcomparemode = (tafifo_buff[1] >> 29) & 7;
			cullingmode = (tafifo_buff[1] >> 27) & 3;
			zwritedisable = (tafifo_buff[1] >> 26) & 1;
			cachebypass = (tafifo_buff[1] >> 21) & 1;
			dcalcctrl = (tafifo_buff[1] >> 20) & 1;
			volumeinstruction = (tafifo_buff[1] >> 29) & 7;

			/* sprites have their base and offset colors in the global parameter */
			if (paratype == 5) {
				sprite_color = use_alpha ? tafifo_buff[4] : tafifo_buff[4] | 0xff000000;
				sprite_offset = texture && offfset ? tafifo_buff[5] & 0x00ffffff : 0;
			}

			/*
			 * textureusize=1 << (3+((tafifo_buff[2] >> 3) & 7));
			 * texturevsize=1 << (3+(tafifo_buff[2] & 7));
			 */
			texturesizes = tafifo_buff[2] & 0x3f;
			blend_mode = tafifo_buff[2] >> 26;
			srcselect = (tafifo_buff[2] >> 25) & 1;
			dstselect = (tafifo_buff[2] >> 24) & 1;
			fogcontrol = (tafifo_buff[2] >> 22) & 3;
			colorclamp = (tafifo_buff[2] >> 21) & 1;
			use_alpha = (tafifo_buff[2] >> 20) & 1;
			ignoretexalpha = (tafifo_buff[2] >> 19) & 1;
			flipuv = (tafifo_buff[2] >> 17) & 3;
			clampuv = (tafifo_buff[2] >> 15) & 3;
			filtermode = (tafifo_buff[2] >> 13) & 3;
			sstexture = (tafifo_buff[2] >> 12) & 1;
			mmdadjust = (tafifo_buff[2] >> 8) & 1;
			tsinstruction = (tafifo_buff[2] >> 6) & 3;
			if (texture == 1) {
				textureaddress = (tafifo_buff[3] & 0x1FFFFF) << 3;
				scanorder = (tafifo_buff[3] >> 26) & 1;
				pixelformat = (tafifo_buff[3] >> 27) & 7;
				mipmapped = (tafifo_buff[3] >> 31) & 1;
				vqcompressed = (tafifo_buff[3] >> 30) & 1;
				strideselect = (tafifo_buff[3] >> 25) & 1;
				paletteselector = (tafifo_buff[3] >> 21) & 0x3F;
			}
			if (paratype == 4 && coltype == 2) {
				/*
				 * The two volume and the textured offset parameters are longer, the first color is at word 8.
				 * The offset parameters have the offset color of the face in the words 12-15.
				 */
				int i, offset = texture && offfset && !volume;
				for (i = 0; i < 4; i++) {
					face_color[i] = u2f(tafifo_buff[(volume || offset ? 8 : 4) + i]);
					face_offset[i] = offset ? u2f(tafifo_buff[12 + i]) : 0;
				}
			}
		}

		if (paratype == 7) { /* vertex */
			/* modifier volume vertices are ignored */
			if ((tafifo_listtype == 1) || (tafifo_listtype == 3))
				;
			else if (global_paratype == 5) {
				if (texture == 1) {
					if (pvr_strip_room(rd, 4)) {
						strip* ts;
						vert* tv = &rd->verts[rd->verts_size];
						tv[0].x = u2f(tafifo_buff[0x1]);
						tv[0].y = u2f(tafifo_buff[0x2]);
						tv[0].w = u2f(tafifo_buff[0x3]);
						tv[1].x = u2f(tafifo_buff[0x4]);
						tv[1].y = u2f(tafifo_buff[0x5]);
						tv[1].w = u2f(tafifo_buff[0x6]);
						tv[3].x = u2f(tafifo_buff[0x7]);
						tv[3].y = u2f(tafifo_buff[0x8]);
						tv[3].w = u2f(tafifo_buff[0x9]);
						tv[2].x = u2f(tafifo_buff[0xa]);
						tv[2].y = u2f(tafifo_buff[0xb]);
						tv[2].w = tv[0].w + tv[3].w - tv[1].w;
						tv[0].u = u2f(tafifo_buff[0xd] & 0xffff0000);
						tv[0].v = u2f(tafifo_buff[0xd] << 16);
						tv[1].u = u2f(tafifo_buff[0xe] & 0xffff0000);
						tv[1].v = u2f(tafifo_buff[0xe] << 16);
						tv[3].u = u2f(tafifo_buff[0xf] & 0xffff0000);
						tv[3].v = u2f(tafifo_buff[0xf] << 16);
						tv[2].u = tv[0].u + tv[3].u - tv[1].u;
						tv[2].v = tv[0].v + tv[3].v - tv[1].v;
						tv[0].base = tv[1].base = tv[2].base = tv[3].base = sprite_color;
						tv[0].offset = tv[1].offset = tv[2].offset = tv[3].offset = sprite_offset;

						ts = &rd->strips[rd->strips_size++];
						tex_get_info(&ts->ti);
						pvr_set_color(&ts->ti, sprite_color, sprite_offset);
						pvr_set_clip(ts);
						ts->svert = rd->verts_size;
						ts->evert = rd->verts_size + 3;

						rd->verts_size += 4;
					}
				}
			} else if (global_paratype == 4) {
				if (pvr_strip_room(rd, 4)) {
					/* add a vertex to our list */
					/* this is used for 3d stuff, ie most of the graphics (see guilty gear, confidential mission, maze of the kings etc.) */
					/* -- this is also wildly inaccurate! */
					strip* ts;
					vert* tv = &rd->verts[rd->verts_size];

					tv->x = u2f(tafifo_buff[1]);
					tv->y = u2f(tafifo_buff[2]);
					tv->w = u2f(tafifo_buff[3]);
					if (texture && uv16bit) {
						/* u in the upper and v in the lower half of the word 4, as the upper halves of floats */
						tv->u = u2f(tafifo_buff[4] & 0xffff0000);
						tv->v = u2f(tafifo_buff[4] << 16);
					} else {
						tv->u = u2f(tafifo_buff[4]);
						tv->v = u2f(tafifo_buff[5]);
					}
					pvr_vertex_colors(&tv->base, &tv->offset);

					if ((!rd->strips_size) ||
						rd->strips[rd->strips_size - 1].evert != -1) {
						ts = &rd->strips[rd->strips_size++];
						tex_get_info(&ts->ti);
						pvr_set_color(&ts->ti, tv->base, tv->offset);
						pvr_set_clip(ts);
						ts->svert = rd->verts_size;
						ts->evert = -1;
					} else {
						ts = &rd->strips[rd->strips_size - 1];
						pvr_add_color(&ts->ti, tv->base, tv->offset);
					}
					if (endofstrip)
						ts->evert = rd->verts_size;
					rd->verts_size++;
				}
			}
		}
	}
}

static void push_ta_word(UINT32 data)
{
	tafifo_buff[tafifo_pos] = data;
	tafifo_pos = (tafifo_pos + 1) & tafifo_mask;
	if (tafifo_pos == 0)
		process_ta_fifo();
}

int pvr_ta_list(void)
{
	return tafifo_listtype;
}

unsigned pvr_ta_parameter_words(UINT32 pcw, unsigned* vertex_words)
{
	int list = tafifo_listtype < 0 ? (pcw >> 24) & 7 : tafifo_listtype;

	switch (pcw >> 29) {
	case 4 : /* polygon or modifier volume */
		if (list & 1) {
			*vertex_words = 16;
		} else {
			int config = pvr_parameterconfig[pcw & 0x3d];
			*vertex_words = pvr_wordsvertex[config];
			return pvr_wordspolygon[config];
		}
		break;
	case 5 : /* sprite */
		*vertex_words = 16;
		break;
	case 7 : /* vertex */
		return *vertex_words;
	}
	return 8;
}

void pvr_ta_parameter(const UINT32* data)
{
	int i;

	for (i = 0; i < 8; ++i)
		push_ta_word(data[i]);
}

vert* pvr_strip_begin(int count)
{
	receiveddata* rd = &grab[grabsel];

	return pvr_strip_room(rd, count) ? &rd->verts[rd->verts_size] : 0;
}

void pvr_strip_end(int count)
{
	receiveddata* rd = &grab[grabsel];
	const vert* v = &rd->verts[rd->verts_size];
	strip* ts = &rd->strips[rd->strips_size++];
	int i;

	tex_get_info(&ts->ti);
	pvr_set_color(&ts->ti, v[0].base, v[0].offset);
	for (i = 1; i < count; ++i)
		pvr_add_color(&ts->ti, v[i].base, v[i].offset);
	pvr_set_clip(ts);
	ts->svert = rd->verts_size;
	rd->verts_size += count;
	ts->evert = rd->verts_size - 1;
}

WRITE64_HANDLER(ta_fifo_poly_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		push_ta_word((UINT32)data);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		push_ta_word(data >> 32);
}

static void yuv_convert_end(int param)
{
	pvr_irq(EOXFER_YUV_IRQ);
	timer_adjust(yuv_timer_end, TIME_NEVER, 0, TIME_NEVER);
}

static WRITE8_HANDLER(ta_fifo_yuv_w)
{
	yuv_fifo[ta_yuv_index] = data;
	ta_yuv_index++;

	if (ta_yuv_index == 0x180) {
		pvr_wait_render();
		ta_yuv_index = 0;
		for (int y = 0; y < 16; y++) {
			UINT32 row_addr = ta_yuv_tex_base + ta_yuv_x * 2 + (ta_yuv_y + y) * ta_yuv_x_size * 2;
			if (pvr_gl_active) {
				pvr_gl_dirty[(row_addr & PVR_VRAM_MASK) >> PVR_TEXTURE_PAGE_SHIFT] = 1;
				pvr_gl_dirty[((row_addr + 31) & PVR_VRAM_MASK) >> PVR_TEXTURE_PAGE_SHIFT] = 1;
			}
			if (vq_texture_pixels)
				pvr_vq_texture_write(row_addr, row_addr + 31);
			for (int x = 0; x < 16; x += 2) {
				UINT32 dst_addr = row_addr + x * 2;
				int u, v, y0, y1;

				u = yuv_fifo[0x00 + (x >> 1) + ((y >> 1) * 8)];
				v = yuv_fifo[0x40 + (x >> 1) + ((y >> 1) * 8)];
				y0 = yuv_fifo[0x80 + ((x & 8) ? 0x40 : 0x00) + ((y & 8) ? 0x80 : 0x00) + (x & 6) + ((y & 7) * 8)];
				y1 = yuv_fifo[0x80 + ((x & 8) ? 0x40 : 0x00) + ((y & 8) ? 0x80 : 0x00) + (x & 6) + ((y & 7) * 8) + 1];

				*(UINT8*)((((UINT8*)(dc_texture_ram))) + BYTE8_XOR_LE((dst_addr) & PVR_VRAM_MASK)) = u;
				*(UINT8*)((((UINT8*)(dc_texture_ram))) + BYTE8_XOR_LE((dst_addr + 1) & PVR_VRAM_MASK)) = y0;
				*(UINT8*)((((UINT8*)(dc_texture_ram))) + BYTE8_XOR_LE((dst_addr + 2) & PVR_VRAM_MASK)) = v;
				*(UINT8*)((((UINT8*)(dc_texture_ram))) + BYTE8_XOR_LE((dst_addr + 3) & PVR_VRAM_MASK)) = y1;
			}
		}

		ta_yuv_x += 16;
		if (ta_yuv_x == ta_yuv_x_size) {
			ta_yuv_x = 0;
			ta_yuv_y += 16;
			if (ta_yuv_y == ta_yuv_y_size) {
				ta_yuv_y = 0;
				/* TODO: timing */
				timer_adjust(yuv_timer_end, pvr_cpu_time((ta_yuv_x_size / 16) * (ta_yuv_y_size / 16) * 0x180), 0, TIME_NEVER);
			}
		}
	}
}

void pvr_texture_write(offs_t offset, UINT64 data, UINT64 mem_mask, int mode)
{
	UINT64* vram = mode & 1 ? dc_framebuffer_ram : dc_texture_ram;
	if (pvr_gl_active) {
		offset &= PVR_VRAM_MASK / 8;
		if (mode & 1)
			pvr_gl_framebuffer_write(offset * 8, 8);
		else
			pvr_gl_dirty[offset >> (PVR_TEXTURE_PAGE_SHIFT - 3)] = 1;
		COMBINE_DATA(&vram[offset]);
		return;
	}
	pvr_wait_render();
	offset &= PVR_VRAM_MASK / 8;
	if ((mode & 1) && scanouts[0].bitmap)
		pvr_scanout_vram_access(offset * 8, 1);
	if (!(mode & 1) && vq_texture_pixels)
		pvr_vq_texture_write(offset * 8, offset * 8 + 7);
	COMBINE_DATA(&vram[offset]);
}

WRITE64_HANDLER(pvr_texture_ram_w)
{
	pvr_texture_write(offset, data, mem_mask, 0);
}

READ64_HANDLER(pvr_framebuffer_r)
{
	pvr_wait_render();
	if (scanouts[0].bitmap)
		pvr_scanout_vram_access(offset * 8, 0);
	return dc_framebuffer_ram[offset];
}

WRITE64_HANDLER(pvr_framebuffer_w)
{
	pvr_texture_write(offset, data, mem_mask, 1);
}

/**
 * Test video start
 */
static UINT32 dilate0(UINT32 value, int bits) /* dilate first "bits" bits in "value" */
{
	UINT32 x, m1, m2, m3;
	int a;

	x = value;
	for (a = 0; a < bits; a++) {
		m2 = 1 << (a << 1);
		m1 = m2 - 1;
		m3 = (~m1) << 1;
		x = (x & m1) + (x & m2) + ((x & m3) << 1);
	}
	return x;
}

static UINT32 dilate1(UINT32 value, int bits) /* dilate first "bits" bits in "value" */
{
	UINT32 x, m1, m2, m3;
	int a;

	x = value;
	for (a = 0; a < bits; a++) {
		m2 = 1 << (a << 1);
		m1 = m2 - 1;
		m3 = (~m1) << 1;
		x = (x & m1) + ((x & m2) << 1) + ((x & m3) << 1);
	}
	return x;
}

static void computedilated()
{
	int a, b;

	for (b = 0; b <= 14; b++)
		for (a = 0; a < 1024; a++) {
			dilated0[b][a] = dilate0(a, b);
			dilated1[b][a] = dilate1(a, b);
		}
	for (b = 0; b <= 7; b++)
		for (a = 0; a <= 7; a++)
			dilatechose[(b << 3) + a] = 3 + (a < b ? a : b);
}

#if defined(CONFIG_SSE2) || defined(CONFIG_NEON)
#define PVR_SIMD 1

/* Four ARGB pixels, or four lane masks. */
#ifdef CONFIG_SSE2
typedef __m128i pvr_v4;

static inline pvr_v4 v_load(const void* p) { return _mm_loadu_si128((const __m128i*)p); }
static inline void v_store(void* p, pvr_v4 a) { _mm_storeu_si128((__m128i*)p, a); }
static inline pvr_v4 v_set(UINT32 a, UINT32 b, UINT32 c, UINT32 d) { return _mm_setr_epi32(a, b, c, d); }
static inline pvr_v4 v_dup(UINT32 a) { return _mm_set1_epi32(a); }
static inline pvr_v4 v_and(pvr_v4 a, pvr_v4 b) { return _mm_and_si128(a, b); }
static inline pvr_v4 v_or(pvr_v4 a, pvr_v4 b) { return _mm_or_si128(a, b); }
/**
 * A and not b
 */
static inline pvr_v4 v_bic(pvr_v4 a, pvr_v4 b) { return _mm_andnot_si128(b, a); }
static inline pvr_v4 v_eq(pvr_v4 a, pvr_v4 b) { return _mm_cmpeq_epi32(a, b); }
static inline int v_any(pvr_v4 m) { return _mm_movemask_epi8(m) != 0; }
static inline int v_all(pvr_v4 m) { return _mm_movemask_epi8(m) == 0xffff; }
static inline pvr_v4 v_alpha(pvr_v4 a) { return _mm_srli_epi32(a, 24); }
static inline pvr_v4 v_depth_pass(float w, const float* depth)
{
	return _mm_castps_si128(_mm_cmpge_ps(_mm_set1_ps(w), _mm_loadu_ps(depth)));
}
static inline pvr_v4 v_adds8(pvr_v4 a, pvr_v4 b) { return _mm_adds_epu8(a, b); }

/**
 * (a * f) >> 8 on each channel, with f up to 256
 */
static inline pvr_v4 v_modulate(pvr_v4 a, const UINT16* f)
{
	__m128i zero = _mm_setzero_si128();
	__m128i vf = _mm_loadu_si128((const __m128i*)f);
	__m128i lo = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(a, zero), vf), 8);
	__m128i hi = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(a, zero), vf), 8);

	return _mm_packus_epi16(lo, hi);
}

/**
 * (a * alpha) >> 8, or (a * (256 - alpha)) >> 8 if inverse, alpha one per pixel
 */
static inline pvr_v4 v_mul_alpha(pvr_v4 a, pvr_v4 alpha, int inverse)
{
	__m128i zero = _mm_setzero_si128();
	__m128i full = _mm_set1_epi16(256);
	__m128i flo, fhi, lo, hi;

	alpha = _mm_or_si128(alpha, _mm_slli_epi32(alpha, 16));
	flo = _mm_unpacklo_epi32(alpha, alpha);
	fhi = _mm_unpackhi_epi32(alpha, alpha);
	if (inverse) {
		flo = _mm_sub_epi16(full, flo);
		fhi = _mm_sub_epi16(full, fhi);
	}
	lo = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpacklo_epi8(a, zero), flo), 8);
	hi = _mm_srli_epi16(_mm_mullo_epi16(_mm_unpackhi_epi8(a, zero), fhi), 8);
	return _mm_packus_epi16(lo, hi);
}
#else
typedef uint32x4_t pvr_v4;

static inline pvr_v4 v_load(const void* p) { return vld1q_u32((const uint32_t*)p); }
static inline void v_store(void* p, pvr_v4 a) { vst1q_u32((uint32_t*)p, a); }
static inline pvr_v4 v_set(UINT32 a, UINT32 b, UINT32 c, UINT32 d)
{
	const uint32_t v[4] = { a, b, c, d };
	return vld1q_u32(v);
}
static inline pvr_v4 v_dup(UINT32 a) { return vdupq_n_u32(a); }
static inline pvr_v4 v_and(pvr_v4 a, pvr_v4 b) { return vandq_u32(a, b); }
static inline pvr_v4 v_or(pvr_v4 a, pvr_v4 b) { return vorrq_u32(a, b); }
/**
 * A and not b
 */
static inline pvr_v4 v_bic(pvr_v4 a, pvr_v4 b) { return vbicq_u32(a, b); }
static inline pvr_v4 v_eq(pvr_v4 a, pvr_v4 b) { return vceqq_u32(a, b); }
static inline int v_any(pvr_v4 m)
{
	uint32x2_t v = vorr_u32(vget_low_u32(m), vget_high_u32(m));
	return (vget_lane_u32(v, 0) | vget_lane_u32(v, 1)) != 0;
}
static inline int v_all(pvr_v4 m)
{
	uint32x2_t v = vand_u32(vget_low_u32(m), vget_high_u32(m));
	return (vget_lane_u32(v, 0) & vget_lane_u32(v, 1)) == 0xffffffffU;
}
static inline pvr_v4 v_alpha(pvr_v4 a) { return vshrq_n_u32(a, 24); }
static inline pvr_v4 v_depth_pass(float w, const float* depth)
{
	return vcgeq_f32(vdupq_n_f32(w), vld1q_f32(depth));
}
static inline pvr_v4 v_adds8(pvr_v4 a, pvr_v4 b)
{
	return vreinterpretq_u32_u8(vqaddq_u8(vreinterpretq_u8_u32(a), vreinterpretq_u8_u32(b)));
}

/**
 * (a * f) >> 8 on each channel, with f up to 256
 */
static inline pvr_v4 v_modulate(pvr_v4 a, const UINT16* f)
{
	uint8x16_t b = vreinterpretq_u8_u32(a);
	uint16x8_t vf = vld1q_u16(f);
	uint8x8_t lo = vshrn_n_u16(vmulq_u16(vmovl_u8(vget_low_u8(b)), vf), 8);
	uint8x8_t hi = vshrn_n_u16(vmulq_u16(vmovl_u8(vget_high_u8(b)), vf), 8);

	return vreinterpretq_u32_u8(vcombine_u8(lo, hi));
}

/**
 * (a * alpha) >> 8, or (a * (256 - alpha)) >> 8 if inverse, alpha one per pixel
 */
static inline pvr_v4 v_mul_alpha(pvr_v4 a, pvr_v4 alpha, int inverse)
{
	uint8x16_t b = vreinterpretq_u8_u32(a);
	uint16x8_t half = vreinterpretq_u16_u32(vorrq_u32(alpha, vshlq_n_u32(alpha, 16)));
	uint32x4x2_t pair = vzipq_u32(vreinterpretq_u32_u16(half), vreinterpretq_u32_u16(half));
	uint16x8_t flo = vreinterpretq_u16_u32(pair.val[0]);
	uint16x8_t fhi = vreinterpretq_u16_u32(pair.val[1]);
	uint8x8_t lo, hi;

	if (inverse) {
		flo = vsubq_u16(vdupq_n_u16(256), flo);
		fhi = vsubq_u16(vdupq_n_u16(256), fhi);
	}
	lo = vshrn_n_u16(vmulq_u16(vmovl_u8(vget_low_u8(b)), flo), 8);
	hi = vshrn_n_u16(vmulq_u16(vmovl_u8(vget_high_u8(b)), fhi), 8);
	return vreinterpretq_u32_u8(vcombine_u8(lo, hi));
}
#endif

/**
 * Draw the groups of four pixels of a VQ span with constant V and depth,
 * producing the same result of the scalar loop of render_vq_hline_2d().
 * The linear and opaque_copy arguments are constants, to get a specialized
 * copy of the loop for each case.
 * Return the number of pixels drawn.
 */
static inline __attribute__((always_inline)) int render_vq_hline_2d_simd(const texinfo* ti,
	UINT32* dest, float* depth, int count, int coord, int step, float w,
	const UINT32* colors, UINT32 base, int linear, int opaque_copy)
{
	const UINT8* texture = (const UINT8*)dc_texture_ram;
	const unsigned* columns = dilated1[ti->cd];
	const int umask = ti->sizex - 1;
	const unsigned depth_alpha = ti->depth_alpha;
	union { float f; UINT32 u; } wbits;
	pvr_v4 zero = v_dup(0);
	pvr_v4 full = v_dup(255);
	int x;

	wbits.f = w;

	/* the rows belong to a single thread, the unchanged pixels of a group can be written back */
	for (x = 0; x + 4 <= count; x += 4, coord += 4 * step) {
		pvr_v4 pass, color, alpha, mask, result;

		pass = v_depth_pass(w, depth + x);
		if (!v_any(pass))
			continue;

		if (linear) {
			int first = coord >> 16;
			int last = (coord + 3 * step) >> 16;
			/*
			 * A distance of 3 implies four consecutive texels, as the step is
			 * either not smaller or not bigger than one for all of them.
			 */
			if (last - first == 3 && ((first ^ last) & ~umask) == 0)
				color = v_load(colors + (first & umask));
			else
				color = v_set(colors[first & umask],
						colors[((coord + step) >> 16) & umask],
						colors[((coord + 2 * step) >> 16) & umask],
						colors[last & umask]);
		} else {
			UINT32 texel[4];
			for (int i = 0; i < 4; i++) {
				int col = ((coord + i * step) >> 16) & umask;
				unsigned index = texture[BYTE8_XOR_LE((base + columns[col >> 1]) & PVR_VRAM_MASK)];
				texel[i] = colors[index * 4 + (col & 1) * 2];
			}
			color = v_set(texel[0], texel[1], texel[2], texel[3]);
		}

		if (ti->modulate)
			color = v_modulate(color, ti->mod);

		alpha = v_alpha(color);
		mask = v_bic(pass, v_eq(alpha, zero));
		if (!v_any(mask))
			continue;

		if (opaque_copy) {
			result = color;
		} else {
			/* bl45, the destination term truncates to zero for the opaque pixels */
			result = v_mul_alpha(color, alpha, 0);
			if (!v_all(v_or(v_eq(alpha, full), v_bic(v_dup(~0U), mask))))
				result = v_adds8(result, v_mul_alpha(v_load(dest + x), alpha, 1));
		}

		if (v_all(mask)) {
			v_store(dest + x, result);
			if (!depth_alpha) {
				v_store(depth + x, v_dup(wbits.u));
				continue;
			}
		} else {
			v_store(dest + x, v_or(v_and(result, mask), v_bic(v_load(dest + x), mask)));
		}
		if (depth_alpha == PVR_DEPTH_NEVER)
			continue;
		if (depth_alpha)
			mask = v_and(mask, v_eq(alpha, full));
		v_store(depth + x, v_or(v_and(v_dup(wbits.u), mask), v_bic(v_load(depth + x), mask)));
	}

	return x;
}
#endif

static inline int render_vq_hline_2d(const texinfo* ti, UINT32* dest, float* depth, int count,
	float ul, float dudx, float v, float w, UINT32 (*blend)(UINT32, UINT32), int linear)
{
	const UINT8* texture = (const UINT8*)dc_texture_ram;
	const UINT32* columns = dilated1[ti->cd];
	int umask = ti->sizex - 1;
	unsigned depth_alpha = ti->depth_alpha;
	float inv_w = 1.0f / w;
	float u = ul * inv_w;
	float du = dudx * inv_w;
	float last_u = u + (count - 1) * du;
	int coord, step, row;
	UINT32 base = 0;
	const UINT32* colors;

	v *= inv_w;
	/*
	 * Keep 16.16 coordinates in range and preserve truncation at negative U
	 * by sending spans that cross zero to the perspective sampler.
	 */
	if (!(u >= 0.0f && u < 16384.0f && last_u >= 0.0f && last_u < 16384.0f &&
		v >= -16384.0f && v < 16384.0f))
		return 0;

	coord = (int)(u * 65536.0f);
	step = (int)(du * 65536.0f);
	row = (int)v & (ti->sizey - 1);
	if (linear)
		colors = ti->vq_colors + row * ti->sizex;
	else {
		base = ti->address + dilated0[ti->cd][row >> 1];
		colors = ti->vq_colors + (row & 1);
	}
	int done = 0;
#ifdef PVR_SIMD
	/* the other blend modes are rare, they are left to the scalar loop */
	if (blend == bl45) {
		if (linear)
			done = render_vq_hline_2d_simd(ti, dest, depth, count, coord, step, w, colors, base, 1, 0);
		else
			done = render_vq_hline_2d_simd(ti, dest, depth, count, coord, step, w, colors, base, 0, 0);
	} else if (blend == bl10) {
		done = render_vq_hline_2d_simd(ti, dest, depth, count, coord, step, w, colors, base, linear, 1);
	}
	coord += done * step;
#endif
	for (int x = done; x < count; x++, coord += step) {
		if (w >= depth[x]) {
			int col = (coord >> 16) & umask;
			UINT32 color;
			unsigned alpha;
			if (linear)
				color = colors[col];
			else {
				UINT32 address = base + columns[col >> 1];
				unsigned index = texture[BYTE8_XOR_LE(address & PVR_VRAM_MASK)];
				color = colors[index * 4 + (col & 1) * 2];
			}
			if (ti->modulate)
				color = pvr_modulate(color, ti->mod);
			alpha = color >> 24;
			if (alpha) {
				if (blend == bl10)
					dest[x] = color;
				else if (alpha == 255)
					/* The destination term truncates to zero in bl45. */
					dest[x] = bla(color, 0xff000000);
				else
					dest[x] = blend(color, dest[x]);
				if (alpha >= depth_alpha)
					depth[x] = w;
			}
		}
	}
	return 1;
}

/* a sampler known at compile time, in the specialized rows */
#define PVR_INLINE_SAMPLER(sample, fn) (__builtin_constant_p(sample == fn) && sample == fn)

/**
 * Sample a texel, with the samplers of the specialized rows inlined on the
 * local fields, and the others called through the pointer.
 */
static inline __attribute__((always_inline)) UINT32 pvr_sample(texinfo* ti, const struct pvr_fetch* f,
	UINT32 (*sample)(texinfo*, float, float), float u, float v)
{
	if (PVR_INLINE_SAMPLER(sample, tex_r_vq_linear))
		return fetch_vq_linear(f, (int)u, (int)v);
	if (PVR_INLINE_SAMPLER(sample, tex_r_vq_cached))
		return fetch_vq_cached(f, (int)u, (int)v);
	if (PVR_INLINE_SAMPLER(sample, tex_r_p4_tw))
		return fetch_p4_tw(f, (int)u, (int)v);
	return sample(ti, u, v);
}

static inline UINT16 fetch_tw16(const struct pvr_fetch* f, UINT32 offset)
{
	return *(const UINT16*)((const UINT8*)dc_texture_ram + WORD2_XOR_LE((f->address + offset * 2) & PVR_VRAM_MASK));
}

/**
 * Filter the four texels nearest to a point.
 */
static inline __attribute__((always_inline)) UINT32 pvr_sample_bilinear(texinfo* ti, const struct pvr_fetch* f,
	UINT32 (*sample)(texinfo*, float, float), float u, float v)
{
	/* the texel centers are at half coordinates, in 1/256 of texel */
	int fu = (int)(u * 256.0f) - 128;
	int fv = (int)(v * 256.0f) - 128;
	int x0 = fu >> 8;
	int y0 = fv >> 8;
	int x1 = x0 + 1;
	int y1 = y0 + 1;
	UINT32 c00, c01, c10, c11;

	/* the samplers only repeat */
	if (ti->clamp_u | ti->flip_u) {
		x0 = texel_coord(x0, ti->sizex, ti->clamp_u, ti->flip_u);
		x1 = texel_coord(x1, ti->sizex, ti->clamp_u, ti->flip_u);
	}
	if (ti->clamp_v | ti->flip_v) {
		y0 = texel_coord(y0, ti->sizey, ti->clamp_v, ti->flip_v);
		y1 = texel_coord(y1, ti->sizey, ti->clamp_v, ti->flip_v);
	}

#define PVR_FETCH4(fetch, arg) c00 = fetch(arg, x0, y0), c01 = fetch(arg, x1, y0), c10 = fetch(arg, x0, y1), c11 = fetch(arg, x1, y1)
	if (PVR_INLINE_SAMPLER(sample, tex_r_vq_linear))
		PVR_FETCH4(fetch_vq_linear, f);
	else if (PVR_INLINE_SAMPLER(sample, tex_r_vq_cached))
		PVR_FETCH4(fetch_vq_cached, f);
	else if (PVR_INLINE_SAMPLER(sample, tex_r_p4_tw))
		PVR_FETCH4(fetch_p4_tw, f);
	else if (PVR_INLINE_SAMPLER(sample, tex_r_565_tw) || PVR_INLINE_SAMPLER(sample, tex_r_4444_tw) || PVR_INLINE_SAMPLER(sample, tex_r_1555_tw)) {
		/* the four texels share the twiddled columns and rows */
		UINT32 col0 = dilated1[f->cd][x0 & f->xmask];
		UINT32 col1 = dilated1[f->cd][x1 & f->xmask];
		UINT32 row0 = dilated0[f->cd][y0 & f->ymask];
		UINT32 row1 = dilated0[f->cd][y1 & f->ymask];

		c00 = fetch_tw16(f, col0 + row0);
		c01 = fetch_tw16(f, col1 + row0);
		c10 = fetch_tw16(f, col0 + row1);
		c11 = fetch_tw16(f, col1 + row1);
		if (PVR_INLINE_SAMPLER(sample, tex_r_565_tw))
			c00 = cv_565(c00), c01 = cv_565(c01), c10 = cv_565(c10), c11 = cv_565(c11);
		else if (PVR_INLINE_SAMPLER(sample, tex_r_1555_tw))
			c00 = cv_1555(c00), c01 = cv_1555(c01), c10 = cv_1555(c10), c11 = cv_1555(c11);
		else
			c00 = cv_4444(c00), c01 = cv_4444(c01), c10 = cv_4444(c10), c11 = cv_4444(c11);
	} else
		PVR_FETCH4(sample, ti);
#undef PVR_FETCH4

	/* the pixels without alpha are not drawn, common in the big sprites and layers */
	if (((c00 | c01 | c10 | c11) & 0xff000000) == 0)
		return 0;

	return voodoo_bilinear(c00, c01, c10, c11, fu & 0xff, fv & 0xff);
}

/**
 * Read the nearest texel with the clamp and flip modes.
 */
static inline __attribute__((always_inline)) UINT32 pvr_sample_wrap(texinfo* ti, const struct pvr_fetch* f,
	UINT32 (*sample)(texinfo*, float, float), float u, float v)
{
	/* the shift rounds down also the negative coordinates */
	int x = texel_coord((int)(u * 256.0f) >> 8, ti->sizex, ti->clamp_u, ti->flip_u);
	int y = texel_coord((int)(v * 256.0f) >> 8, ti->sizey, ti->clamp_v, ti->flip_v);

	return pvr_sample(ti, f, sample, x, y);
}

/**
 * Test the alpha of the punch through list. Without the filter the alpha of
 * these textures is only zero or one, but the filter blends it on the borders.
 */
static inline UINT32 pvr_punch_through(const texinfo* ti, UINT32 c)
{
	if (ti->list != 4)
		return c;
	return (c >> 24) >= render_job.alpha_ref ? c | 0xff000000 : 0;
}

/**
 * Draw the pixels of a row. The specialized samplers read the local fields
 * of pvr_fetch. At constant w the row is affine, a constant argument: one
 * reciprocal replaces the two divisions of each pixel.
 */
static inline __attribute__((always_inline)) void render_hline_pixels(texinfo* ti,
	UINT32* tdata, float* wbufline, int count, float ul, float vl, float wl, float dudx, float dvdx, float dwdx,
	UINT32 (*sample)(texinfo*, float, float), UINT32 (*blend)(UINT32, UINT32), int filter, int affine)
{
	float inv_w = affine ? 1.0f / wl : 0.0f;
	unsigned depth_alpha = ti->depth_alpha;
	struct pvr_fetch f;

	pvr_fetch_init(&f, ti, PVR_INLINE_SAMPLER(sample, tex_r_p4_tw));

	while (count-- > 0) {
		if ((wl >= *wbufline)) {
			UINT32 c;
			float u = affine ? ul * inv_w : ul / wl;
			float v = affine ? vl * inv_w : vl / wl;

			if (filter == PVR_FILTER_BILINEAR)
				c = pvr_sample_bilinear(ti, &f, sample, u, v);
			else if (filter == PVR_FILTER_POINT_WRAP)
				c = pvr_sample_wrap(ti, &f, sample, u, v);
			else
				c = pvr_sample(ti, &f, sample, u, v);

			if (f.modulate)
				c = pvr_modulate(c, f.mod);
			if (filter == PVR_FILTER_BILINEAR)
				c = pvr_punch_through(ti, c);

			if (c & 0xff000000) {
				*tdata = blend(c, *tdata);
				if ((c >> 24) >= depth_alpha)
					*wbufline = wl;
			}
		}
		wbufline++;
		tdata++;

		ul += dudx;
		vl += dvdx;
		if (!affine)
			wl += dwdx;
	}
}

/* always inline in render_span(), which passes the specialized samplers and blends as constants */
static inline __attribute__((always_inline)) void render_hline(mame_bitmap* bitmap, texinfo* ti, int y,
	float xl, float xr, float ul, float ur, float vl, float vr, float wl, float wr,
	UINT32 (*sample)(texinfo*, float, float), UINT32 (*blend)(UINT32, UINT32), int filter, int sampler)
{
	int xxl, xxr;
	float dx, ddx, dudx, dvdx, dwdx;
	UINT32* tdata;
	float* wbufline;

	/* untextured cases aren't handled */
/* if (!ti->textured) return; */

	if (xr < 0 || xl >= PVR_RASTER_WIDTH)
		return;

	xxl = round(xl);
	xxr = round(xr);

	if (xxl == xxr)
		return;

	dx = xr - xl;
	dudx = (ur - ul) / dx;
	dvdx = (vr - vl) / dx;
	dwdx = (wr - wl) / dx;

	if (xxl < ti->min_x)
		xxl = ti->min_x;
	if (xxr > ti->max_x)
		xxr = ti->max_x;
	if (xxl >= xxr)
		return;

	/* Target the pixel center */
	ddx = xxl + 0.5f - xl;
	ul += ddx * dudx;
	vl += ddx * dvdx;
	wl += ddx * dwdx;

	tdata = ((UINT32*)bitmap->line[y] + (xxl));
	wbufline = &wbuffer[y][xxl];

	if (sampler != PVR_SAMPLE_GENERIC && (pvr_render_flags & PVR_RENDER_FAST_2D) && xxr - xxl >= 8 &&
		dwdx == 0.0f && dvdx == 0.0f && wl > 0.0f &&
		render_vq_hline_2d(ti, tdata, wbufline, xxr - xxl, ul, dudx, vl, wl, blend, sampler == PVR_SAMPLE_LINEAR_VQ))
		return;

	if (dwdx == 0.0f)
		render_hline_pixels(ti, tdata, wbufline, xxr - xxl, ul, vl, wl, dudx, dvdx, dwdx, sample, blend, filter, 1);
	else
		render_hline_pixels(ti, tdata, wbufline, xxr - xxl, ul, vl, wl, dudx, dvdx, dwdx, sample, blend, filter, 0);
}

/* shading modes of the interpolated rows, the shading instructions and the untextured strips */
enum {
	PVR_SHADE_DECAL,
	PVR_SHADE_MODULATE,
	PVR_SHADE_DECAL_ALPHA,
	PVR_SHADE_MODULATE_ALPHA,
	PVR_SHADE_UNTEXTURED
};

/*
 * The four channels b, g, r, a of the base color, or b, g, r, 0 of the offset
 * color, in 16.16 fixed point, and the function applying them to a texel.
 */
#if defined(CONFIG_SSE2)
typedef __m128i pvr_shade_acc;

static inline pvr_shade_acc shade_load(const INT32* v) { return _mm_loadu_si128((const __m128i*)v); }
static inline pvr_shade_acc shade_add(pvr_shade_acc a, pvr_shade_acc b) { return _mm_add_epi32(a, b); }

/**
 * Apply the base and offset colors to a texel on 16 bit lanes: the
 * products of two channels up to 255 fit them, and the final pack saturates
 * the sum with the offset.
 */
static inline __attribute__((always_inline)) UINT32 shade_pixel(UINT32 c, pvr_shade_acc base, pvr_shade_acc offset, int mode, int use_offset)
{
	const __m128i amask = _mm_setr_epi16(0, 0, 0, -1, 0, 0, 0, 0);
	__m128i zero = _mm_setzero_si128();
	/* base channels in the lanes 0-3, offset channels in the lanes 4-7 */
	__m128i col = _mm_packs_epi32(_mm_srli_epi32(base, 16), use_offset ? _mm_srli_epi32(offset, 16) : zero);
	__m128i t = _mm_unpacklo_epi8(_mm_cvtsi32_si128(c), zero);
	__m128i r, a;

	switch (mode) {
	case PVR_SHADE_DECAL :
		r = t;
		break;
	case PVR_SHADE_MODULATE :
		r = _mm_srli_epi16(_mm_mullo_epi16(t, col), 8);
		r = _mm_or_si128(_mm_andnot_si128(amask, r), _mm_and_si128(amask, t));
		break;
	case PVR_SHADE_DECAL_ALPHA :
		a = _mm_shufflelo_epi16(t, 0xff);
		r = _mm_add_epi16(_mm_srli_epi16(_mm_mullo_epi16(t, a), 8),
				_mm_srli_epi16(_mm_mullo_epi16(col, _mm_sub_epi16(_mm_set1_epi16(256), a)), 8));
		r = _mm_or_si128(_mm_andnot_si128(amask, r), _mm_and_si128(amask, col));
		break;
	case PVR_SHADE_MODULATE_ALPHA :
		r = _mm_srli_epi16(_mm_mullo_epi16(t, col), 8);
		break;
	default :
		/* untextured, without offset */
		return _mm_cvtsi128_si32(_mm_packus_epi16(col, col));
	}
	if (use_offset)
		r = _mm_add_epi16(r, _mm_srli_si128(col, 8));
	return _mm_cvtsi128_si32(_mm_packus_epi16(r, r));
}
#elif defined(CONFIG_NEON)
typedef uint32x4_t pvr_shade_acc;

static inline pvr_shade_acc shade_load(const INT32* v) { return vld1q_u32((const uint32_t*)v); }
static inline pvr_shade_acc shade_add(pvr_shade_acc a, pvr_shade_acc b) { return vaddq_u32(a, b); }

/**
 * Apply the base and offset colors to a texel on 16 bit lanes: the
 * products of two channels up to 255 fit them, and the final narrowing
 * saturates the sum with the offset.
 */
static inline __attribute__((always_inline)) UINT32 shade_pixel(UINT32 c, pvr_shade_acc base, pvr_shade_acc offset, int mode, int use_offset)
{
	static const uint16_t alpha_lane[8] = { 0, 0, 0, 0xffff, 0, 0, 0, 0 };
	uint16x8_t amask = vld1q_u16(alpha_lane);
	/* base channels in the lanes 0-3, offset channels in the lanes 4-7 */
	uint16x8_t col = vcombine_u16(vshrn_n_u32(base, 16), use_offset ? vshrn_n_u32(offset, 16) : vdup_n_u16(0));
	uint16x8_t t = vmovl_u8(vreinterpret_u8_u32(vdup_n_u32(c)));
	uint16x8_t r, a;
	uint16x4_t low;

	switch (mode) {
	case PVR_SHADE_DECAL :
		r = t;
		break;
	case PVR_SHADE_MODULATE :
		r = vbslq_u16(amask, t, vshrq_n_u16(vmulq_u16(t, col), 8));
		break;
	case PVR_SHADE_DECAL_ALPHA :
		a = vdupq_lane_u16(vget_low_u16(t), 3);
		r = vaddq_u16(vshrq_n_u16(vmulq_u16(t, a), 8),
				vshrq_n_u16(vmulq_u16(col, vsubq_u16(vdupq_n_u16(256), a)), 8));
		r = vbslq_u16(amask, col, r);
		break;
	case PVR_SHADE_MODULATE_ALPHA :
		r = vshrq_n_u16(vmulq_u16(t, col), 8);
		break;
	default :
		/* untextured, without offset */
		r = col;
		break;
	}
	low = vget_low_u16(r);
	if (use_offset && mode != PVR_SHADE_UNTEXTURED)
		low = vadd_u16(low, vget_high_u16(col));
	return vget_lane_u32(vreinterpret_u32_u8(vqmovn_u16(vcombine_u16(low, low))), 0);
}
#else
typedef struct {
	INT32 v[4];
} pvr_shade_acc;

static inline pvr_shade_acc shade_load(const INT32* v)
{
	pvr_shade_acc a;
	memcpy(a.v, v, sizeof(a.v));
	return a;
}

static inline pvr_shade_acc shade_add(pvr_shade_acc a, pvr_shade_acc b)
{
	int i;
	for (i = 0; i < 4; i++)
		a.v[i] += b.v[i];
	return a;
}

static inline UINT32 shade_pixel(UINT32 c, pvr_shade_acc base_acc, pvr_shade_acc offset_acc, int mode, int use_offset)
{
	UINT32 base = 0, offset = 0;
	int i;

	for (i = 3; i >= 0; i--) {
		base = (base << 8) | (base_acc.v[i] >> 16);
		offset = (offset << 8) | (offset_acc.v[i] >> 16);
	}
	switch (mode) {
	case PVR_SHADE_MODULATE :
		c = (c & 0xff000000) | (blc(c, base) & 0x00ffffff);
		break;
	case PVR_SHADE_DECAL_ALPHA :
		c = (base & 0xff000000) | (bls(bla(c, c), blia(base, c)) & 0x00ffffff);
		break;
	case PVR_SHADE_MODULATE_ALPHA :
		c = blc(c, base);
		break;
	case PVR_SHADE_UNTEXTURED :
		return base;
	}
	if (use_offset)
		c = (c & 0xff000000) | (bls(c, offset) & 0x00ffffff);
	return c;
}
#endif

/**
 * Draw the pixels of a row interpolating the vertex colors. The texinfo
 * fields and the affine argument are as in render_hline_pixels().
 */
static inline __attribute__((always_inline)) void render_hline_shade_pixels(texinfo* ti,
	UINT32* tdata, float* wbufline, int count, float ul, float vl, float wl, float dudx, float dvdx, float dwdx,
	UINT32 (*sample)(texinfo*, float, float), UINT32 (*blend)(UINT32, UINT32), int filter,
	pvr_shade_acc base, pvr_shade_acc base_step, pvr_shade_acc offset, pvr_shade_acc offset_step,
	int mode, int use_offset, int affine)
{
	float inv_w = affine ? 1.0f / wl : 0.0f;
	unsigned depth_alpha = ti->depth_alpha;
	struct pvr_fetch f;

	pvr_fetch_init(&f, ti, PVR_INLINE_SAMPLER(sample, tex_r_p4_tw));

	while (count-- > 0) {
		if ((wl >= *wbufline)) {
			UINT32 c = 0;

			if (mode != PVR_SHADE_UNTEXTURED) {
				float u = affine ? ul * inv_w : ul / wl;
				float v = affine ? vl * inv_w : vl / wl;

				if (filter == PVR_FILTER_BILINEAR)
					c = pvr_sample_bilinear(ti, &f, sample, u, v);
				else if (filter == PVR_FILTER_POINT_WRAP)
					c = pvr_sample_wrap(ti, &f, sample, u, v);
				else
					c = pvr_sample(ti, &f, sample, u, v);
			}
			c = shade_pixel(c, base, offset, mode, use_offset);
			if (filter == PVR_FILTER_BILINEAR)
				c = pvr_punch_through(ti, c);
			if (c & 0xff000000) {
				*tdata = blend(c, *tdata);
				if ((c >> 24) >= depth_alpha)
					*wbufline = wl;
			}
		}
		wbufline++;
		tdata++;
		base = shade_add(base, base_step);
		if (use_offset)
			offset = shade_add(offset, offset_step);

		ul += dudx;
		vl += dvdx;
		if (!affine)
			wl += dwdx;
	}
}

/**
 * Draw a row interpolating the vertex colors. The mode, the offset use,
 * the sampler and the blend are constants in the specialized copies.
 */
static inline __attribute__((always_inline)) void render_hline_shade(mame_bitmap* bitmap, texinfo* ti, int y,
	float xl, float xr, float ul, float ur, float vl, float vr, float wl, float wr,
	UINT32 (*sample)(texinfo*, float, float), UINT32 (*blend)(UINT32, UINT32), int filter,
	const struct pvr_shade* shade, int mode, int use_offset)
{
	int xxl, xxr, i, last;
	float dx, ddx, dudx, dvdx, dwdx;
	INT32 color[8], step[8];
	pvr_shade_acc base, base_step, offset, offset_step;
	UINT32* tdata;
	float* wbufline;

	if (xr < 0 || xl >= PVR_RASTER_WIDTH)
		return;

	xxl = round(xl);
	xxr = round(xr);

	if (xxl == xxr)
		return;

	dx = xr - xl;
	dudx = (ur - ul) / dx;
	dvdx = (vr - vl) / dx;
	dwdx = (wr - wl) / dx;

	if (xxl < ti->min_x)
		xxl = ti->min_x;
	if (xxr > ti->max_x)
		xxr = ti->max_x;
	if (xxl >= xxr)
		return;

	/* Target the pixel center */
	ddx = xxl + 0.5f - xl;
	ul += ddx * dudx;
	vl += ddx * dvdx;
	wl += ddx * dwdx;

	/*
	 * The colors are linear along the row: clamping them at the first and
	 * last pixel keeps all the pixels between in the 0-255 range, without
	 * a clamp on each pixel. They are stepped in 16.16 fixed point.
	 * The alpha lane of the offset stays zero, as the pack adds it to the alpha.
	 */
	last = xxr - xxl - 1;
	for (i = 0; i < 8; i++) {
		float first, end;

		if (i == 7 || (i >= 4 && !use_offset)) {
			color[i] = 0;
			step[i] = 0;
			continue;
		}
		first = shade->origin[i] + shade->dy[i] * (y + 0.5f) + shade->dx[i] * (xxl + 0.5f);
		end = first + shade->dx[i] * last;
		first = MAX(0.0f, MIN(255.0f, first));
		end = MAX(0.0f, MIN(255.0f, end));
		color[i] = (INT32)(first * 65536.0f) + 32768;
		step[i] = last ? (INT32)((end - first) * 65536.0f / last) : 0;
	}
	base = shade_load(color);
	base_step = shade_load(step);
	offset = shade_load(color + 4);
	offset_step = shade_load(step + 4);

	tdata = ((UINT32*)bitmap->line[y] + (xxl));
	wbufline = &wbuffer[y][xxl];

	/* the untextured rows have no texture coordinates to divide */
	if (mode != PVR_SHADE_UNTEXTURED && dwdx == 0.0f)
		render_hline_shade_pixels(ti, tdata, wbufline, xxr - xxl, ul, vl, wl, dudx, dvdx, dwdx, sample, blend, filter,
			base, base_step, offset, offset_step, mode, use_offset, 1);
	else
		render_hline_shade_pixels(ti, tdata, wbufline, xxr - xxl, ul, vl, wl, dudx, dvdx, dwdx, sample, blend, filter,
			base, base_step, offset, offset_step, mode, use_offset, 0);
}

/**
 * Specialize the common samplers and blends of a textured shading mode.
 */
static inline __attribute__((always_inline)) void render_hline_shade_mode(mame_bitmap* bitmap, texinfo* ti, int y,
	float xl, float xr, float ul, float ur, float vl, float vr, float wl, float wr,
	int filter, const struct pvr_shade* shade, int mode, int use_offset)
{
	if (ti->blend == bl10) {
		if (ti->r == tex_r_vq_linear) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_vq_linear, bl10, filter, shade, mode, use_offset);
			return;
		}
		if (ti->r == tex_r_vq_cached) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_vq_cached, bl10, filter, shade, mode, use_offset);
			return;
		}
		if (ti->r == tex_r_p4_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_p4_tw, bl10, filter, shade, mode, use_offset);
			return;
		}
		if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_565_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_565_tw, bl10, filter, shade, mode, use_offset);
			return;
		}
		if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_4444_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_4444_tw, bl10, filter, shade, mode, use_offset);
			return;
		}
		if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_1555_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_1555_tw, bl10, filter, shade, mode, use_offset);
			return;
		}
	} else if (ti->blend == bl45) {
		if (ti->r == tex_r_vq_linear) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_vq_linear, bl45, filter, shade, mode, use_offset);
			return;
		}
		if (ti->r == tex_r_vq_cached) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_vq_cached, bl45, filter, shade, mode, use_offset);
			return;
		}
		if (ti->r == tex_r_p4_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_p4_tw, bl45, filter, shade, mode, use_offset);
			return;
		}
		if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_565_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_565_tw, bl45, filter, shade, mode, use_offset);
			return;
		}
		if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_4444_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_4444_tw, bl45, filter, shade, mode, use_offset);
			return;
		}
		if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_1555_tw) {
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, tex_r_1555_tw, bl45, filter, shade, mode, use_offset);
			return;
		}
	}
	render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, ti->r, ti->blend, filter, shade, mode, use_offset);
}

/**
 * Draw a row interpolating the vertex colors, choosing the specialized copy
 * once per row. The modulations without offset are the common cases.
 */
static inline __attribute__((always_inline)) void render_hline_shaded(mame_bitmap* bitmap, texinfo* ti, int y,
	float xl, float xr, float ul, float ur, float vl, float vr, float wl, float wr,
	int filter, const struct pvr_shade* shade)
{
	if (!ti->textured) {
		if (ti->blend == bl10)
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, 0, bl10, PVR_FILTER_POINT, shade, PVR_SHADE_UNTEXTURED, 0);
		else if (ti->blend == bl45)
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, 0, bl45, PVR_FILTER_POINT, shade, PVR_SHADE_UNTEXTURED, 0);
		else
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, 0, ti->blend, PVR_FILTER_POINT, shade, PVR_SHADE_UNTEXTURED, 0);
		return;
	}

	switch (ti->shading) {
	case PVR_SHADE_MODULATE :
		if (ti->offset_used)
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, ti->r, ti->blend, filter, shade, PVR_SHADE_MODULATE, 1);
		else
			render_hline_shade_mode(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, filter, shade, PVR_SHADE_MODULATE, 0);
		break;
	case PVR_SHADE_MODULATE_ALPHA :
		if (ti->offset_used)
			render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, ti->r, ti->blend, filter, shade, PVR_SHADE_MODULATE_ALPHA, 1);
		else
			render_hline_shade_mode(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, filter, shade, PVR_SHADE_MODULATE_ALPHA, 0);
		break;
	case PVR_SHADE_DECAL :
		render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, ti->r, ti->blend, filter, shade, PVR_SHADE_DECAL, 1);
		break;
	default :
		render_hline_shade(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, ti->r, ti->blend, filter, shade, PVR_SHADE_DECAL_ALPHA, ti->offset_used);
		break;
	}
}

/* not inline, to keep the many copies out of render_span() */
#define PVR_ROW_ARGS mame_bitmap* bitmap, texinfo* ti, int y, \
	float xl, float xr, float ul, float ur, float vl, float vr, float wl, float wr
static __attribute__((noinline)) void render_hline_shaded_point(PVR_ROW_ARGS, const struct pvr_shade* shade)
{
	render_hline_shaded(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, PVR_FILTER_POINT, shade);
}

static __attribute__((noinline)) void render_hline_shaded_wrap(PVR_ROW_ARGS, const struct pvr_shade* shade)
{
	render_hline_shaded(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, PVR_FILTER_POINT_WRAP, shade);
}

static __attribute__((noinline)) void render_hline_shaded_bilinear(PVR_ROW_ARGS, const struct pvr_shade* shade)
{
	render_hline_shaded(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, PVR_FILTER_BILINEAR, shade);
}

/**
 * Draw a row with the bilinear filter, or with the clamp and flip modes,
 * without interpolating the colors.
 */
static inline __attribute__((always_inline)) void render_hline_filter(PVR_ROW_ARGS, int filter)
{
#define PVR_ROW(sample, blend) render_hline(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, sample, blend, filter, PVR_SAMPLE_GENERIC)
	if (ti->r == tex_r_vq_linear && ti->blend == bl10)
		PVR_ROW(tex_r_vq_linear, bl10);
	else if (ti->r == tex_r_vq_linear && ti->blend == bl45)
		PVR_ROW(tex_r_vq_linear, bl45);
	else if (ti->r == tex_r_vq_cached && ti->blend == bl10)
		PVR_ROW(tex_r_vq_cached, bl10);
	else if (ti->r == tex_r_vq_cached && ti->blend == bl45)
		PVR_ROW(tex_r_vq_cached, bl45);
	else if (ti->r == tex_r_p4_tw && ti->blend == bl10)
		PVR_ROW(tex_r_p4_tw, bl10);
	else if (ti->r == tex_r_p4_tw && ti->blend == bl45)
		PVR_ROW(tex_r_p4_tw, bl45);
	else if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_565_tw && ti->blend == bl10)
		PVR_ROW(tex_r_565_tw, bl10);
	else if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_565_tw && ti->blend == bl45)
		PVR_ROW(tex_r_565_tw, bl45);
	else if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_4444_tw && ti->blend == bl10)
		PVR_ROW(tex_r_4444_tw, bl10);
	else if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_4444_tw && ti->blend == bl45)
		PVR_ROW(tex_r_4444_tw, bl45);
	else if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_1555_tw && ti->blend == bl10)
		PVR_ROW(tex_r_1555_tw, bl10);
	else if (filter == PVR_FILTER_BILINEAR && ti->r == tex_r_1555_tw && ti->blend == bl45)
		PVR_ROW(tex_r_1555_tw, bl45);
	else
		PVR_ROW(ti->r, ti->blend);
#undef PVR_ROW
}

static __attribute__((noinline)) void render_hline_wrap(PVR_ROW_ARGS)
{
	render_hline_filter(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, PVR_FILTER_POINT_WRAP);
}

static __attribute__((noinline)) void render_hline_bilinear(PVR_ROW_ARGS)
{
	render_hline_filter(bitmap, ti, y, xl, xr, ul, ur, vl, vr, wl, wr, PVR_FILTER_BILINEAR);
}

static void render_span(mame_bitmap* bitmap, texinfo* ti, int first_y, int end_y,
	const struct pvr_shade* shade, int filter,
	float y0, float y1,
	float xl, float xr,
	float ul, float ur,
	float vl, float vr,
	float wl, float wr,
	float dxldy, float dxrdy,
	float duldy, float durdy,
	float dvldy, float dvrdy,
	float dwldy, float dwrdy)
{
	float dy;
	int yy0, yy1;
	int cached_vq = ti->r == tex_r_vq_cached;
	int linear_vq = ti->r == tex_r_vq_linear;
	int palette4 = ti->r == tex_r_p4_tw;

	/*
	 * The negated comparisons reject also a NaN y, as the isnan() check of MAME. A vertex with NaN
	 * coordinates, as in jingystm, cannot be sorted and round(NaN) would start the rows at INT_MIN.
	 */
	if (!(y1 > first_y && y0 < end_y))
		return;
	if (y1 > end_y)
		y1 = end_y;

	if (y0 < 0) {
		xl += -dxldy * y0;
		xr += -dxrdy * y0;
		ul += -duldy * y0;
		ur += -durdy * y0;
		vl += -dvldy * y0;
		vr += -dvrdy * y0;
		wl += -dwldy * y0;
		wr += -dwrdy * y0;
		y0 = 0;
	}

	yy0 = round(y0);
	yy1 = round(y1);

	if ((yy0 < 0 && y0 > 0) || (yy1 < 0 && y1 > 0)) /* temp handling of int32 overflow, needed by hotd2/totd */
		return;

	dy = yy0 + 0.5f - y0;

	xl += dy * dxldy;
	xr += dy * dxrdy;
	ul += dy * duldy;
	ur += dy * durdy;
	vl += dy * dvldy;
	vr += dy * dvrdy;
	wl += dy * dwldy;
	wr += dy * dwrdy;

	while (yy0 < yy1) {
		/* Keep the subpixel stepping identical at a band boundary. */
		if (yy0 >= first_y) {
			/* Let the common texture paths sample and blend directly inside the pixel loop. */
			if (shade && filter == PVR_FILTER_BILINEAR)
				render_hline_shaded_bilinear(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr, shade);
			else if (shade && filter == PVR_FILTER_POINT_WRAP)
				render_hline_shaded_wrap(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr, shade);
			else if (shade)
				render_hline_shaded_point(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr, shade);
			else if (filter == PVR_FILTER_BILINEAR)
				render_hline_bilinear(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr);
			else if (filter == PVR_FILTER_POINT_WRAP)
				render_hline_wrap(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr);
			else if (linear_vq && ti->blend == bl10)
				render_hline(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr,
					tex_r_vq_linear, bl10, PVR_FILTER_POINT, PVR_SAMPLE_LINEAR_VQ);
			else if (linear_vq && ti->blend == bl45)
				render_hline(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr,
					tex_r_vq_linear, bl45, PVR_FILTER_POINT, PVR_SAMPLE_LINEAR_VQ);
			else if (cached_vq && ti->blend == bl10)
				render_hline(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr,
					tex_r_vq_cached, bl10, PVR_FILTER_POINT, PVR_SAMPLE_TWIDDLED_VQ);
			else if (cached_vq && ti->blend == bl45)
				render_hline(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr,
					tex_r_vq_cached, bl45, PVR_FILTER_POINT, PVR_SAMPLE_TWIDDLED_VQ);
			else if (palette4 && ti->blend == bl10)
				render_hline(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr,
					tex_r_p4_tw, bl10, PVR_FILTER_POINT, PVR_SAMPLE_GENERIC);
			else if (palette4 && ti->blend == bl45)
				render_hline(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr,
					tex_r_p4_tw, bl45, PVR_FILTER_POINT, PVR_SAMPLE_GENERIC);
			else
				render_hline(bitmap, ti, yy0, xl, xr, ul, ur, vl, vr, wl, wr,
					ti->r, ti->blend, PVR_FILTER_POINT, PVR_SAMPLE_GENERIC);
		}

		xl += dxldy;
		xr += dxrdy;
		ul += duldy;
		ur += durdy;
		vl += dvldy;
		vr += dvrdy;
		wl += dwldy;
		wr += dwrdy;
		yy0++;
	}
}

static void sort_vertices(const vert* v, int* i0, int* i1, int* i2)
{
	float miny, maxy;
	int imin, imax, imid;
	miny = maxy = v[0].y;
	imin = imax = 0;

	if (miny > v[1].y) {
		miny = v[1].y;
		imin = 1;
	} else if (maxy < v[1].y) {
		maxy = v[1].y;
		imax = 1;
	}

	if (miny > v[2].y) {
		miny = v[2].y;
		imin = 2;
	} else if (maxy < v[2].y) {
		maxy = v[2].y;
		imax = 2;
	}

	imid = (imin == 0 || imax == 0) ? (imin == 1 || imax == 1) ? 2 : 1 : 0;

	*i0 = imin;
	*i1 = imid;
	*i2 = imax;
}

/**
 * Check if a triangle reads outside the texture along an axis.
 * The coordinates are premultiplied by w, and inside the triangle they never
 * exceed the ones of the vertices.
 */
static inline int pvr_outside(float t0, float t1, float t2, float w0, float w1, float w2, int size)
{
	return t0 < 0 || t1 < 0 || t2 < 0 || t0 > size * w0 || t1 > size * w1 || t2 > size * w2;
}

/**
 * Select how to read the texture of a triangle.
 */
static inline int pvr_filter_select(const texinfo* ti, const vert* v0, const vert* v1, const vert* v2)
{
	if (!ti->textured)
		return PVR_FILTER_POINT;
	if (render_job.bilinear && ti->filter_mode >= TEX_FILTER_BILINEAR)
		return PVR_FILTER_BILINEAR;
	if ((ti->clamp_u | ti->flip_u) && pvr_outside(v0->u, v1->u, v2->u, v0->w, v1->w, v2->w, ti->sizex))
		return PVR_FILTER_POINT_WRAP;
	if ((ti->clamp_v | ti->flip_v) && pvr_outside(v0->v, v1->v, v2->v, v0->w, v1->w, v2->w, ti->sizey))
		return PVR_FILTER_POINT_WRAP;
	return PVR_FILTER_POINT;
}

static void render_tri_sorted(mame_bitmap* bitmap, texinfo* ti, int first_y, int end_y, const struct pvr_shade* shade, const vert* v0, const vert* v1, const vert* v2)
{
	int filter;
	float dy01, dy02, dy12;

	float dx01dy, dx02dy, dx12dy, du01dy, du02dy, du12dy, dv01dy, dv02dy, dv12dy, dw01dy, dw02dy, dw12dy;

	if (v0->y >= end_y || v2->y < first_y)
		return;

	filter = pvr_filter_select(ti, v0, v1, v2);

	dy01 = v1->y - v0->y;
	dy02 = v2->y - v0->y;
	dy12 = v2->y - v1->y;

	dx01dy = dy01 ? (v1->x - v0->x) / dy01 : 0;
	dx02dy = dy02 ? (v2->x - v0->x) / dy02 : 0;
	dx12dy = dy12 ? (v2->x - v1->x) / dy12 : 0;

	du01dy = dy01 ? (v1->u - v0->u) / dy01 : 0;
	du02dy = dy02 ? (v2->u - v0->u) / dy02 : 0;
	du12dy = dy12 ? (v2->u - v1->u) / dy12 : 0;

	dv01dy = dy01 ? (v1->v - v0->v) / dy01 : 0;
	dv02dy = dy02 ? (v2->v - v0->v) / dy02 : 0;
	dv12dy = dy12 ? (v2->v - v1->v) / dy12 : 0;

	dw01dy = dy01 ? (v1->w - v0->w) / dy01 : 0;
	dw02dy = dy02 ? (v2->w - v0->w) / dy02 : 0;
	dw12dy = dy12 ? (v2->w - v1->w) / dy12 : 0;

	if (!dy01) {
		if (!dy12)
			return;

		if (v1->x > v0->x)
			render_span(bitmap, ti, first_y, end_y, shade, filter, v1->y, v2->y, v0->x, v1->x, v0->u, v1->u, v0->v, v1->v, v0->w, v1->w, dx02dy, dx12dy, du02dy, du12dy, dv02dy, dv12dy, dw02dy, dw12dy);
		else
			render_span(bitmap, ti, first_y, end_y, shade, filter, v1->y, v2->y, v1->x, v0->x, v1->u, v0->u, v1->v, v0->v, v1->w, v0->w, dx12dy, dx02dy, du12dy, du02dy, dv12dy, dv02dy, dw12dy, dw02dy);

	} else if (!dy12) {
		if (v2->x > v1->x)
			render_span(bitmap, ti, first_y, end_y, shade, filter, v0->y, v1->y, v0->x, v0->x, v0->u, v0->u, v0->v, v0->v, v0->w, v0->w, dx01dy, dx02dy, du01dy, du02dy, dv01dy, dv02dy, dw01dy, dw02dy);
		else
			render_span(bitmap, ti, first_y, end_y, shade, filter, v0->y, v1->y, v0->x, v0->x, v0->u, v0->u, v0->v, v0->v, v0->w, v0->w, dx02dy, dx01dy, du02dy, du01dy, dv02dy, dv01dy, dw02dy, dw01dy);

	} else {
		if (dx01dy < dx02dy) {
			render_span(bitmap, ti, first_y, end_y, shade, filter, v0->y, v1->y,
				v0->x, v0->x, v0->u, v0->u, v0->v, v0->v, v0->w, v0->w,
				dx01dy, dx02dy, du01dy, du02dy, dv01dy, dv02dy, dw01dy, dw02dy);
			render_span(bitmap, ti, first_y, end_y, shade, filter, v1->y, v2->y,
				v1->x, v0->x + dx02dy * dy01, v1->u, v0->u + du02dy * dy01, v1->v, v0->v + dv02dy * dy01, v1->w, v0->w + dw02dy * dy01,
				dx12dy, dx02dy, du12dy, du02dy, dv12dy, dv02dy, dw12dy, dw02dy);
		} else {
			render_span(bitmap, ti, first_y, end_y, shade, filter, v0->y, v1->y,
				v0->x, v0->x, v0->u, v0->u, v0->v, v0->v, v0->w, v0->w,
				dx02dy, dx01dy, du02dy, du01dy, dv02dy, dv01dy, dw02dy, dw01dy);
			render_span(bitmap, ti, first_y, end_y, shade, filter, v1->y, v2->y,
				v0->x + dx02dy * dy01, v1->x, v0->u + du02dy * dy01, v1->u, v0->v + dv02dy * dy01, v1->v, v0->w + dw02dy * dy01, v1->w,
				dx02dy, dx12dy, du02dy, du12dy, dv02dy, dv12dy, dw02dy, dw12dy);
		}
	}
}

/* guard band of the clipped triangles, far outside the raster */
#define PVR_GUARD_BAND 4096.0

/**
 * Keep the side of the polygon where sign * coordinate is inside the guard band
 */
static int pvr_clip_polygon(const vert* in, int count, vert* out, int y_axis, double sign)
{
	int i, n = 0;

	for (i = 0; i < count; i++) {
		const vert* a = &in[i];
		const vert* b = &in[(i + 1) % count];
		double da = PVR_GUARD_BAND - sign * (y_axis ? a->y : a->x);
		double db = PVR_GUARD_BAND - sign * (y_axis ? b->y : b->x);

		if (da >= 0)
			out[n++] = *a;
		if ((da >= 0) != (db >= 0)) {
			double t = da / (da - db);
			vert* c = &out[n++];
			c->x = a->x + t * ((double)b->x - a->x);
			c->y = a->y + t * ((double)b->y - a->y);
			c->w = a->w + t * ((double)b->w - a->w);
			c->u = a->u + t * ((double)b->u - a->u);
			c->v = a->v + t * ((double)b->v - a->v);
		}
	}
	return n;
}

/**
 * Compute the screen plane equations of the colors of a triangle.
 * The colors are interpolated linearly on the screen, as in MAME, and not
 * with the perspective. Without Gouraud the last vertex gives the color.
 */
static void pvr_shade_plane(const vert* v, int flat, struct pvr_shade* shade)
{
	double dx01 = v[1].x - v[0].x;
	double dy01 = v[1].y - v[0].y;
	double dx02 = v[2].x - v[0].x;
	double dy02 = v[2].y - v[0].y;
	double area = dx01 * dy02 - dx02 * dy01;
	int i;

	for (i = 0; i < PVR_SHADE_CHANNELS; i++) {
		int shift = (i & 3) * 8;
		int c0 = ((i < 4 ? v[0].base : v[0].offset) >> shift) & 0xff;
		int c1 = ((i < 4 ? v[1].base : v[1].offset) >> shift) & 0xff;
		int c2 = ((i < 4 ? v[2].base : v[2].offset) >> shift) & 0xff;
		double dx, dy;

		if (flat || area == 0 || (c0 == c1 && c0 == c2)) {
			shade->origin[i] = c2;
			shade->dx[i] = 0;
			shade->dy[i] = 0;
			continue;
		}
		dx = ((c1 - c0) * dy02 - (c2 - c0) * dy01) / area;
		dy = (dx01 * (c2 - c0) - dx02 * (c1 - c0)) / area;
		shade->origin[i] = c0 - dx * v[0].x - dy * v[0].y;
		shade->dx[i] = dx;
		shade->dy[i] = dy;
	}
}

static void render_tri(mame_bitmap* bitmap, texinfo* ti, int first_y, int end_y, const vert* v)
{
	int i0, i1, i2;
	struct pvr_shade plane;
	const struct pvr_shade* shade = NULL;

	/* the plane is computed on the unclipped triangle, valid also for its clipped parts */
	if (ti->shade) {
		pvr_shade_plane(v, ti->flat, &plane);
		shade = &plane;
	}

	/*
	 * A vertex next to the eye projects far outside the screen, as in hotd2, and the edge walking
	 * in float loses all its precision. Such triangles are clipped to the guard band in double:
	 * the screen position, w and the texture coordinates premultiplied by w are linear on the
	 * screen, so the clip is exact.
	 */
	if (fabs(v[0].x) > PVR_GUARD_BAND || fabs(v[0].y) > PVR_GUARD_BAND
		|| fabs(v[1].x) > PVR_GUARD_BAND || fabs(v[1].y) > PVR_GUARD_BAND
		|| fabs(v[2].x) > PVR_GUARD_BAND || fabs(v[2].y) > PVR_GUARD_BAND) {
		vert poly[8], temp[8];
		int count, i;

		count = pvr_clip_polygon(v, 3, temp, 0, 1);
		count = pvr_clip_polygon(temp, count, poly, 0, -1);
		count = pvr_clip_polygon(poly, count, temp, 1, 1);
		count = pvr_clip_polygon(temp, count, poly, 1, -1);
		for (i = 1; i + 1 < count; i++) {
			vert fan[3];
			fan[0] = poly[0];
			fan[1] = poly[i];
			fan[2] = poly[i + 1];
			sort_vertices(fan, &i0, &i1, &i2);
			render_tri_sorted(bitmap, ti, first_y, end_y, shade, fan + i0, fan + i1, fan + i2);
		}
		return;
	}

	sort_vertices(v, &i0, &i1, &i2);
	render_tri_sorted(bitmap, ti, first_y, end_y, shade, v + i0, v + i1, v + i2);
}

static void pvr_render_strip(mame_bitmap* bitmap, receiveddata* data, const strip* strip,
	texinfo* ti, int first_y, int end_y)
{
	int vertex;

	if (first_y >= end_y || ti->min_x >= ti->max_x)
		return;
	for (vertex = strip->svert; vertex + 2 <= strip->evert; vertex++) {
		const vert* v = data->verts + vertex;

		/*
		 * The games draw the rooms around the camera as closed boxes and cull
		 * the faces turned away, drawing them hides the scene behind them.
		 * The odd triangles of a strip have the opposite winding.
		 * The culling of the small triangles is not emulated.
		 */
		if (ti->cull) {
			float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
			if ((vertex - strip->svert) & 1)
				area = -area;
			if (ti->cull == 2 ? area < 0 : area > 0)
				continue;
		}
		render_tri(bitmap, ti, first_y, end_y, v);
	}
}

static void pvr_render_band(mame_bitmap* bitmap, receiveddata* data, int first_y, int end_y)
{
	int index;

	for (index = 0; index < data->strips_size; index++) {
		strip* strip = &data->strips[index];
		const rectangle* clip = &strip->clip;
		int top, bottom;
		texinfo ti;

		if (strip->clip_mode < 2) {
			pvr_render_strip(bitmap, data, strip, &strip->ti, first_y, end_y);
			continue;
		}

		/* The bands share the strips, so the columns are limited in a copy. */
		ti = strip->ti;
		top = MAX(first_y, MIN(end_y, clip->min_y));
		bottom = MAX(first_y, MIN(end_y, clip->max_y));
		if (strip->clip_mode == 2) {
			/* draw only inside the rectangle */
			ti.min_x = MIN(clip->min_x, PVR_RASTER_WIDTH);
			ti.max_x = MIN(clip->max_x, PVR_RASTER_WIDTH);
			pvr_render_strip(bitmap, data, strip, &ti, top, bottom);
		} else {
			/* draw only outside the rectangle: above, below, left and right */
			pvr_render_strip(bitmap, data, strip, &ti, first_y, top);
			pvr_render_strip(bitmap, data, strip, &ti, bottom, end_y);
			ti.max_x = MIN(clip->min_x, PVR_RASTER_WIDTH);
			pvr_render_strip(bitmap, data, strip, &ti, top, bottom);
			ti.min_x = MIN(clip->max_x, PVR_RASTER_WIDTH);
			ti.max_x = PVR_RASTER_WIDTH;
			pvr_render_strip(bitmap, data, strip, &ti, top, bottom);
		}
	}
}

static void render_to_accumulation_buffer(mame_bitmap* bitmap, UINT32 background)
{
	const rectangle clip = { 0, MIN(bitmap->width - 1, 1023), 0, MIN(bitmap->height - 1, 1023) };
	receiveddata* data = &grab[renderselect];
	int index;

	fillbitmap(bitmap, background, &clip);
	if (!data->strips_size)
		return;

	memset(wbuffer, 0, sizeof(wbuffer));
	if (vq_texture_pixels && ++vq_render_generation == 0)
		pvr_clear_vq_textures();
	/* VRAM can change between render jobs. Rebuild before starting the bands. */
	memset(vq_keys, 0, sizeof(vq_keys));
	for (index = 0; index < data->strips_size; index++) {
		strip* strip = &data->strips[index];
		texinfo* t = &strip->ti;
		int vertex;

		pvr_prepare_color(t);

		if (t->textured && (t->mode & 2) && t->pf < 3) {
			static UINT32(*const vq_samplers[])(texinfo*, float, float) = {
				tex_r_1555_vq, tex_r_565_vq, tex_r_4444_vq
			};
			t->r = vq_samplers[t->pf];
			if (!vq_texture_pixels || !pvr_cache_vq_texture(t))
				pvr_cache_codebook(t);
		}
		for (vertex = strip->svert; vertex <= strip->evert; vertex++) {
			vert* v = data->verts + vertex;
			v->u = v->u * strip->ti.sizex * v->w;
			v->v = v->v * strip->ti.sizey * v->w;
		}
	}

#ifdef _OPENMP
	if (data->strips_size >= 16) {
		int bands = omp_get_max_threads();

		if (bands > 1) {
			/* Preserve draw order within each band. Workers own disjoint rows. */
#pragma omp parallel for schedule(static)
			for (int band = 0; band < bands; band++)
				pvr_render_band(bitmap, data, band * PVR_RASTER_HEIGHT / bands,
					(band + 1) * PVR_RASTER_HEIGHT / bands);
			return;
		}
	}
#endif
	pvr_render_band(bitmap, data, 0, PVR_RASTER_HEIGHT);
}

/*
 * copies the accumulation buffer into the framebuffer, converting to the specified format
 * not accurate, ignores field stuff and just uses SOF1 for now
 * also ignores scale effects (can scale accumulation buffer to half size with filtering etc.)
 * also can specify dither etc.
 * basically, just a crude implementation!
 */

static inline void vram_write_word(UINT64* ram, UINT32 address, UINT16 data)
{
	*(UINT16*)((UINT8*)ram + WORD2_XOR_LE(address & (PVR_VRAM_MASK & ~1))) = data;
}

/**
 * The worker owns the target RAM of the render job while it packs the
 * rendered tiles.
 */
static inline void fb_write_byte(UINT32 address, UINT8 data)
{
	((UINT8*)render_job.ram)[BYTE8_XOR_LE(address & PVR_VRAM_MASK)] = data;
}

static inline void fb_write_word(UINT32 address, UINT16 data)
{
	vram_write_word(render_job.ram, address, data);
}

static inline void fb_write_dword(UINT32 address, UINT32 data)
{
	*(UINT32*)((UINT8*)render_job.ram + DWORD_XOR_LE(address & (PVR_VRAM_MASK & ~3))) = data;
}

static inline UINT16 fb_pack_555(UINT32 color)
{
	return ((color >> 3) & 0x001f) | ((color >> 6) & 0x03e0) | ((color >> 9) & 0x7c00);
}

static inline UINT16 fb_pack_565(UINT32 color)
{
	return ((color >> 3) & 0x001f) | ((color >> 5) & 0x07e0) | ((color >> 8) & 0xf800);
}

static void pvr_pack_scanout(struct pvr_scanout* scanout)
{
	if (!scanout->dirty)
		return;
	for (int y = 0; y < PVR_RASTER_HEIGHT; y++) {
		const UINT32* src = scanout->bitmap->line[y];
		UINT32 address = scanout->base + y * PVR_RGB16_PITCH;
		if (scanout->rgb565) {
			for (int x = 0; x < PVR_RASTER_WIDTH; x++)
				vram_write_word(dc_framebuffer_ram, address + x * 2, fb_pack_565(src[x]));
		} else {
			for (int x = 0; x < PVR_RASTER_WIDTH; x++)
				vram_write_word(dc_framebuffer_ram, address + x * 2, fb_pack_555(src[x]));
		}
	}
	scanout->dirty = 0;
}

static void pvr_pack_scanouts(void)
{
	pvr_wait_render();
	for (unsigned i = 0; i < ARRAY_LENGTH(scanouts); i++)
		pvr_pack_scanout(&scanouts[i]);
}

static void pvr_discard_scanouts(void)
{
	pvr_wait_render();
	for (unsigned i = 0; i < ARRAY_LENGTH(scanouts); i++)
		scanouts[i].valid = scanouts[i].dirty = 0;
}

static void pvr_scanout_vram_access(UINT32 address, int write)
{
	struct pvr_scanout* scanout = &scanouts[address / PVR_SCANOUT_BANK_BYTES];

	/* Materialize the old pixels before a guest read or a partial write. */
	if (scanout->valid && address - scanout->base < PVR_RGB16_BYTES) {
		pvr_pack_scanout(scanout);
		if (write)
			scanout->valid = 0;
	}
}

static int pvr_full_rgb16_frame(void)
{
	UINT32 tiles[PVR_RASTER_HEIGHT / 32] = { 0 };
	int format = fb_w_ctrl & 7;
	int depth = (fb_r_ctrl >> 2) & 3;

	/* Only ARGB1555 displayed as RGB555 and RGB565 displayed as RGB565. */
	if (!((format == 3 && depth == 0) || (format == 1 && depth == 1)))
		return 0;

	/* Keep each cached framebuffer within one of the two VRAM banks. */
	if (fb_w_linestride != PVR_RGB16_PITCH / 8 ||
		(fb_w_sof1 & 7) || fb_w_sof1 > PVR_VRAM_MASK ||
		fb_w_sof1 % PVR_SCANOUT_BANK_BYTES > PVR_SCANOUT_BANK_BYTES - PVR_RGB16_BYTES)
		return 0;

	/* A cached render can replace the old VRAM contents only if every tile is written. */
	for (unsigned i = 0; i < render_job.count; i++) {
		unsigned x = render_job.tile[i] & 63;
		unsigned y = render_job.tile[i] >> 6;
		if (x >= PVR_RASTER_WIDTH / 32 || y >= ARRAY_LENGTH(tiles))
			return 0;
		tiles[y] |= 1U << x;
	}
	for (unsigned y = 0; y < ARRAY_LENGTH(tiles); y++) {
		if (tiles[y] != (1U << (PVR_RASTER_WIDTH / 32)) - 1)
			return 0;
	}
	return 1;
}

static mame_bitmap* pvr_prepare_scanout(void)
{
	struct pvr_scanout* target;

	if (!pvr_full_rgb16_frame()) {
		/* The normal renderer can write outside either cached rectangle. */
		pvr_pack_scanouts();
		pvr_discard_scanouts();
		return NULL;
	}

	target = &scanouts[fb_w_sof1 / PVR_SCANOUT_BANK_BYTES];
	if (target->base != fb_w_sof1)
		pvr_pack_scanout(target);
	target->base = fb_w_sof1;
	target->rgb565 = (fb_w_ctrl & 7) == 1;
	target->valid = target->dirty = 1;
	return target->bitmap;
}

/**
 * 0555KRGB = 0
 */
static void fb_convert_0555krgb_to_555rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 address = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + x * 2;
		const UINT32* src = (const UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + x;
#ifdef LSB_FIRST
		UINT32 offset = address & (PVR_VRAM_MASK & ~1);
		if (offset <= PVR_VRAM_MASK + 1 - 32 * 2) {
			UINT8* dest = (UINT8*)render_job.ram + offset;
			for (xcnt = 0; xcnt < 32; xcnt++) {
				UINT16 pixel = fb_pack_555(src[xcnt]);
				memcpy(dest + xcnt * 2, &pixel, sizeof(pixel));
			}
			continue;
		}
#endif
		for (xcnt = 0; xcnt < 32; xcnt++)
			fb_write_word(address + xcnt * 2, fb_pack_555(src[xcnt]));
	}
}

static void fb_convert_0555krgb_to_565rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000f800) >> 11)) << 5) |
				((((data & 0x00f80000) >> 19)) << 11);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_0555krgb_to_888rgb24(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 3);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xf8f8f8);

			fb_write_byte(realwriteoffs + xcnt * 3 + 0, newdat >> 0);
			fb_write_byte(realwriteoffs + xcnt * 3 + 1, newdat >> 8);
			fb_write_byte(realwriteoffs + xcnt * 3 + 2, newdat >> 16);
		}
	}
}

static void fb_convert_0555krgb_to_888rgb32(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 4);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xf8f8f8);

			fb_write_dword(realwriteoffs + xcnt * 4, newdat);
		}
	}
}

/**
 * 0565RGB = 1
 */
static void fb_convert_0565rgb_to_555rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000fc00) >> 10)) << 5) |
				((((data & 0x00f80000) >> 19)) << 10);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_0565rgb_to_565rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000fc00) >> 10)) << 5) |
				((((data & 0x00f80000) >> 19)) << 11);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_0565rgb_to_888rgb24(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 3);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xf8fcf8);

			fb_write_byte(realwriteoffs + xcnt * 3 + 0, newdat >> 0);
			fb_write_byte(realwriteoffs + xcnt * 3 + 1, newdat >> 8);
			fb_write_byte(realwriteoffs + xcnt * 3 + 2, newdat >> 16);
		}
	}
}

static void fb_convert_0565rgb_to_888rgb32(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 4);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xf8fcf8);

			fb_write_dword(realwriteoffs + xcnt * 4, newdat);
		}
	}
}

/**
 * 1555ARGB = 3
 */
static void fb_convert_1555argb_to_555rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000f800) >> 11)) << 5) |
				((((data & 0x00f80000) >> 19)) << 10);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_1555argb_to_565rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000f800) >> 11)) << 5) |
				((((data & 0x00f80000) >> 19)) << 11);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_1555argb_to_888rgb24(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 3);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xf8f8f8);

			fb_write_byte(realwriteoffs + xcnt * 3 + 0, newdat >> 0);
			fb_write_byte(realwriteoffs + xcnt * 3 + 1, newdat >> 8);
			fb_write_byte(realwriteoffs + xcnt * 3 + 2, newdat >> 16);
		}
	}
}

static void fb_convert_1555argb_to_888rgb32(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 4);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xf8f8f8);

			fb_write_dword(realwriteoffs + xcnt * 4, newdat);
		}
	}
}

/**
 * 888RGB = 4
 */
static void fb_convert_888rgb_to_555rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000f800) >> 11)) << 5) |
				((((data & 0x00f80000) >> 16)) << 10);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_888rgb_to_565rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000fc00) >> 11)) << 5) |
				((((data & 0x00f80000) >> 16)) << 11);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_888rgb_to_888rgb24(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 3);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xffffff);

			fb_write_byte(realwriteoffs + xcnt * 3 + 0, newdat >> 0);
			fb_write_byte(realwriteoffs + xcnt * 3 + 1, newdat >> 8);
			fb_write_byte(realwriteoffs + xcnt * 3 + 2, newdat >> 16);
		}
	}
}

static void fb_convert_888rgb_to_888rgb32(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 4);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xffffff);

			fb_write_dword(realwriteoffs + xcnt * 4, newdat);
		}
	}
}

/**
 * 8888ARGB = 6
 */
static void fb_convert_8888argb_to_555rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000f800) >> 11)) << 5) |
				((((data & 0x00f80000) >> 16)) << 10);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_8888argb_to_565rgb(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 2);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT16 newdat = ((((data & 0x000000f8) >> 3)) << 0) |
				((((data & 0x0000fc00) >> 11)) << 5) |
				((((data & 0x00f80000) >> 16)) << 11);

			fb_write_word(realwriteoffs + xcnt * 2, newdat);
		}
	}
}

static void fb_convert_8888argb_to_888rgb24(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 3);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xffffff);

			fb_write_byte(realwriteoffs + xcnt * 3 + 0, newdat >> 0);
			fb_write_byte(realwriteoffs + xcnt * 3 + 1, newdat >> 8);
			fb_write_byte(realwriteoffs + xcnt * 3 + 2, newdat >> 16);
		}
	}
}

static void fb_convert_8888argb_to_888rgb32(int x, int y)
{
	int xcnt, ycnt;
	for (ycnt = 0; ycnt < 32; ycnt++) {
		UINT32 realwriteoffs = fb_w_sof1 + (y + ycnt) * (fb_w_linestride << 3) + (x * 4);
		UINT32* src = ((UINT32*)fake_accumulationbuffer_bitmap->line[y + ycnt] + (x));

		for (xcnt = 0; xcnt < 32; xcnt++) {
			/* data starts in 8888 format, downsample it */
			UINT32 data = src[xcnt];
			UINT32 newdat = (data & 0xffffff);

			fb_write_dword(realwriteoffs + xcnt * 4, newdat);
		}
	}
}

/**
 * 0x0 0555 KRGB 16 bit (default) Bit 15 is the value of fb_kval 7.
 * 0x1 565 RGB 16 bit
 * 0x2 4444 ARGB 16 bit
 * 0x3 1555 ARGB 16 bit The alpha value is determined by comparison with the value of fb_alpha_threshold.
 * 0x4 888 RGB 24 bit packed
 * 0x5 0888 KRGB 32 bit K is the value of fk_kval.
 * 0x6 8888 ARGB 32 bit
 * 0x7 Setting prohibited.
 */
static void pvr_accumulationbuffer_to_framebuffer(int x, int y)
{
	/*
	 * the accumulation buffer is always 8888
	 *
	 * the standard format for the framebuffer appears to be 565
	 * yes, this means colour data is lost in the conversion
	 */

	UINT8 packmode = fb_w_ctrl & 0x7;
	UINT8 unpackmode = (fb_r_ctrl & 0x0000000c) >> 2; /* aka fb_depth */

	switch (packmode) {
	/* used by ringout */
	case 0x00 : /* 0555 KRGB */
	{
		switch (unpackmode) {
		case 0x00 : fb_convert_0555krgb_to_555rgb(x, y); break;
		case 0x01 : fb_convert_0555krgb_to_565rgb(x, y); break;
		case 0x02 : fb_convert_0555krgb_to_888rgb24(x, y); break;
		case 0x03 : fb_convert_0555krgb_to_888rgb32(x, y); break;
		}
	}
	break;

	/* used by cleoftp */
	case 0x01 : /* 565 RGB 16 bit */
	{
		switch (unpackmode) {
		case 0x00 : fb_convert_0565rgb_to_555rgb(x, y); break;
		case 0x01 : fb_convert_0565rgb_to_565rgb(x, y); break;
		case 0x02 : fb_convert_0565rgb_to_888rgb24(x, y); break;
		case 0x03 : fb_convert_0565rgb_to_888rgb32(x, y); break;
		}
	}
	break;

	case 0x02 :
		printf("pvr_accumulationbuffer_to_framebuffer buffer to tile at %d,%d - unsupported pack mode %02x (4444 ARGB)\n", x, y, packmode);
		break;

	case 0x03 : /* 1555 ARGB 16 bit */
	{
		switch (unpackmode) {
		case 0x00 : fb_convert_1555argb_to_555rgb(x, y); break;
		case 0x01 : fb_convert_1555argb_to_565rgb(x, y); break;
		case 0x02 : fb_convert_1555argb_to_888rgb24(x, y); break;
		case 0x03 : fb_convert_1555argb_to_888rgb32(x, y); break;
		}
	}
	break;

	/* used by Suchie3 */
	case 0x04 : /* 888 RGB 24-bit */
	{
		switch (unpackmode) {
		case 0x00 : fb_convert_888rgb_to_555rgb(x, y); break;
		case 0x01 : fb_convert_888rgb_to_565rgb(x, y); break;
		case 0x02 : fb_convert_888rgb_to_888rgb24(x, y); break;
		case 0x03 : fb_convert_888rgb_to_888rgb32(x, y); break;
		}
	}
	break;

	case 0x05 :
		printf("pvr_accumulationbuffer_to_framebuffer buffer to tile at %d,%d - unsupported pack mode %02x (0888 KGB 32-bit)\n", x, y, packmode);
		break;

	case 0x06 : /* 8888 ARGB 32 bit */
	{
		switch (unpackmode) {
		case 0x00 : fb_convert_8888argb_to_555rgb(x, y); break;
		case 0x01 : fb_convert_8888argb_to_565rgb(x, y); break;
		case 0x02 : fb_convert_8888argb_to_888rgb24(x, y); break;
		case 0x03 : fb_convert_8888argb_to_888rgb32(x, y); break;
		}
	}
	break;

	case 0x07 :
		printf("pvr_accumulationbuffer_to_framebuffer buffer to tile at %d,%d - unsupported pack mode %02x (Reserved! Don't Use!)\n", x, y, packmode);
		break;
	}

}

static UINT8 fb_byte(UINT32 address)
{
	return ((const UINT8*)dc_framebuffer_ram)[BYTE8_XOR_LE(address & PVR_VRAM_MASK)];
}

static void pvr_drawframebuffer(mame_bitmap* bitmap, const rectangle* cliprect)
{
	UINT32 border_color = 0xff000000 | (vo_border_col & 0xffffff); /* FIXME: Chroma bit? */
	int format = (fb_r_ctrl >> 2) & 3;
	int bytes_per_pixel = format < 2 ? 2 : format + 1;
	int interlace = (spg_control >> 4) & 1;
	int pixel_double = (vo_control >> 8) & 1;
	int line_double = (fb_r_ctrl >> 1) & 1;
	int line_bytes = ((fb_r_size & 0x3ff) + 1) * 4;
	int pitch = line_bytes + (((fb_r_size >> 20) & 0x3ff) - 1) * 4;
	int lines = ((fb_r_size >> 10) & 0x3ff) + 1;
	int start_x = (int)(vo_startx & 0x3ff) - (int)((spg_hblank >> 16) & 0x3ff);
	int start_y = ((int)(vo_starty & 0x3ff) - (int)((spg_vblank >> 16) & 0x3ff)) * (1 << interlace);
	int first_x = MAX(cliprect->min_x, start_x);
	int past_x = MIN(cliprect->max_x + 1, start_x + ((line_bytes / bytes_per_pixel) << pixel_double));
	const mame_bitmap* scanout = NULL;
	int x, y;

	if (!(fb_r_ctrl & 1) || (vo_control & 8) || first_x >= past_x) {
		fillbitmap(bitmap, border_color, cliprect);
		return;
	}
	if (scanouts[0].bitmap) {
		if (format <= 1 && !pixel_double && !line_double && !interlace &&
			pitch == PVR_RGB16_PITCH && line_bytes == pitch && lines <= PVR_RASTER_HEIGHT) {
			UINT32 base = fb_r_sof1 & PVR_VRAM_MASK;
			const struct pvr_scanout* cached = &scanouts[base / PVR_SCANOUT_BANK_BYTES];
			/* A format change reinterprets the pixels, so it needs them in VRAM. */
			if (cached->valid && cached->base == base && cached->rgb565 == format)
				scanout = cached->bitmap;
		}
		if (!scanout)
			pvr_pack_scanouts();
	}
	if (scanout) {
		int first_y = MAX(cliprect->min_y, start_y);
		int past_y = MIN(cliprect->max_y + 1, start_y + lines);
		if (first_y < past_y) {
			const rectangle borders[] = {
				{ cliprect->min_x, cliprect->max_x, cliprect->min_y, first_y - 1 },
				{ cliprect->min_x, cliprect->max_x, past_y, cliprect->max_y },
				{ cliprect->min_x, first_x - 1, first_y, past_y - 1 },
				{ past_x, cliprect->max_x, first_y, past_y - 1 }
			};
			/* The copied rectangle already covers the visible pixels inside the borders. */
			for (unsigned i = 0; i < ARRAY_LENGTH(borders); i++)
				fillbitmap(bitmap, border_color, &borders[i]);
			/*
			 * The worker only writes its own scanout bitmap. Keep rendering
			 * in parallel when the display is reading the other bitmap.
			 */
			if (render_job.pending && scanout == render_job.scanout)
				pvr_wait_render();
			for (y = first_y; y < past_y; y++) {
				const UINT32* src = scanout->line[y - start_y];
				UINT32* dest = bitmap->line[y];
				memcpy(dest + first_x, src + (first_x - start_x), (past_x - first_x) * sizeof(*dest));
			}
		} else {
			fillbitmap(bitmap, border_color, cliprect);
		}
		return;
	}

	fillbitmap(bitmap, border_color, cliprect);
	for (y = cliprect->min_y; y <= cliprect->max_y; y++) {
		int fy = y - start_y;
		UINT32 address;
		UINT32* dest;
		if (fy < 0)
			continue;
		fy >>= line_double;
		if ((fy >> interlace) >= lines)
			continue;
		dest = bitmap->line[y];
		address = (interlace && (fy & 1) ? fb_r_sof2 : fb_r_sof1) + (fy >> interlace) * pitch;
#ifdef LSB_FIRST
		if (!pixel_double && format < 2) {
			UINT32 offset = (address + (first_x - start_x) * 2) & PVR_VRAM_MASK;
			if (offset <= PVR_VRAM_MASK + 1 - (past_x - first_x) * 2) {
				const UINT8* src = (const UINT8*)dc_framebuffer_ram + offset;
				if (format == 0) {
					for (x = first_x; x < past_x; x++, src += 2) {
						UINT16 pixel;
						memcpy(&pixel, src, sizeof(pixel));
						dest[x] = cv_1555(pixel) & 0xffffff;
					}
				} else {
					for (x = first_x; x < past_x; x++, src += 2) {
						UINT16 pixel;
						memcpy(&pixel, src, sizeof(pixel));
						dest[x] = cv_565(pixel) & 0xffffff;
					}
				}
				continue;
			}
		}
#endif
		for (x = first_x; x < past_x; x++) {
			int fx = (x - start_x) >> pixel_double;
			UINT32 pos = address + fx * bytes_per_pixel;
			UINT32 color = fb_byte(pos) | (fb_byte(pos + 1) << 8);
			if (format == 0)
				color = cv_1555(color);
			else if (format == 1)
				color = cv_565(color);
			else
				color |= fb_byte(pos + 2) << 16;
			dest[x] = color & 0xffffff;
		}
	}
}

/**
 * Test video end
 */
static void pvr_build_parameterconfig()
{
	int a, b, c, d, e, p;

	for (a = 0; a <= 63; a++)
		pvr_parameterconfig[a] = -1;
	p = 0;
	/* volume,col_type,texture,offset,16bit_uv */
	for (a = 0; a <= 1; a++)
		for (b = 0; b <= 3; b++)
			for (c = 0; c <= 1; c++)
				if (c == 0) {
					for (d = 0; d <= 1; d++)
						for (e = 0; e <= 1; e++)
							pvr_parameterconfig[(a << 6) | (b << 4) | (c << 3) | (d << 2) | (e << 0)] = pvr_parconfseq[p];
					p++;
				} else
					for (d = 0; d <= 1; d++)
						for (e = 0; e <= 1; e++) {
							pvr_parameterconfig[(a << 6) | (b << 4) | (c << 3) | (d << 2) | (e << 0)] = pvr_parconfseq[p];
							p++;
						}
	for (a = 1; a <= 63; a++)
		if (pvr_parameterconfig[a] < 0)
			pvr_parameterconfig[a] = pvr_parameterconfig[a - 1];
}

static int pvr_next_scanline_event(int first)
{
	int interlace = (spg_control >> 4) & 1;
	int vbin = (spg_vblank_int & 0x3ff) << interlace;
	int vbout = ((spg_vblank_int >> 16) & 0x3ff) << interlace;
	int maple = vbin - 1 - interlace;
	int hblank = spg_hblank_int & 0x1000 ? next_y : spg_hblank_int & 0x3ff;
	int line = PVR_SCANLINES - 1;

	/* Keep the frame boundary callbacks and the HBL-on-every-line mode. */
	if (first <= 1 || (spg_hblank_int & 0x3000) == 0x2000)
		return first;
	if (hblank >= first && hblank < line)
		line = hblank;
	if (vbin >= first && vbin < line)
		line = vbin;
	if (vbout >= first && vbout < line)
		line = vbout;
	if (pvr_maple_trigger && maple >= first && maple < line)
		line = maple;
	return line;
}

static void pvr_schedule_scanline(int first)
{
	int line = pvr_next_scanline_event(first);
	mame_time delay = cpu_getscanlinetime_mt(first);

	hbin_first_line = first;
	scanline = first;
	if (line > first) {
		mame_time event_delay = cpu_getscanlinetime_mt(line);
		mame_time now = mame_timer_get_time();
		hbin_line_step = cpu_getscanlineperiod_mt().subseconds + 1;
		/*
		 * A refresh can re-anchor the scanline clock. This matters when an
		 * SPG change temporarily puts the PVR and screen in different frames.
		 */
		if (compare_mame_times(event_delay,
			add_subseconds_to_mame_time(delay, (line - first) * hbin_line_step)) == 0 &&
			compare_mame_times(add_mame_times(now, event_delay), cpu_getscanline_timing_deadline()) < 0) {
			hbin_first_time = add_mame_times(now, delay);
			scanline = line;
			delay = event_delay;
		}
	}
	timer_adjust(hbin_timer, mame_time_to_double(delay), 0, TIME_NEVER);
}

static void pvr_resume_scanline_timer(void)
{
	mame_time now, deadline, elapsed;
	int line;

	if (hbin_first_line == scanline)
		return;

	/*
	 * A register write can make a skipped line observable. Restore the
	 * first line that has yet to fire using the clock captured at the jump.
	 */
	now = mame_timer_get_time();
	deadline = hbin_first_time;
	line = hbin_first_line;
	if (compare_mame_times(now, deadline) > 0) {
		elapsed = sub_mame_times(now, deadline);
		if (elapsed.seconds)
			return;
		line += (elapsed.subseconds + hbin_line_step - 1) / hbin_line_step;
		if (line >= scanline)
			return;
		deadline = add_subseconds_to_mame_time(deadline, (line - hbin_first_line) * hbin_line_step);
	}
	hbin_first_line = scanline = line;
	timer_adjust(hbin_timer, mame_time_to_double(sub_mame_times(deadline, now)), 0, TIME_NEVER);
}

static void hbin(int param)
{
	hbin_first_line = scanline;
	if (spg_hblank_int & 0x1000) {
		if (scanline == next_y) {
			pvr_irq(HBL_IN_IRQ);
			next_y += spg_hblank_int & 0x3ff;
		}
	} else if ((scanline == (spg_hblank_int & 0x3ff)) || (spg_hblank_int & 0x2000)) {
		pvr_irq(HBL_IN_IRQ);
	}

	{
		int interlace = (spg_control >> 4) & 1;
		int vbin_line = (spg_vblank_int & 0x3ff) << interlace;
		int vbout_line = ((spg_vblank_int >> 16) & 0x3ff) << interlace;
		if (scanline == vbin_line - 1 - interlace && pvr_maple_trigger)
			pvr_maple_trigger();
		if (scanline == vbin_line)
			pvr_irq(VBL_IN_IRQ);
		if (scanline == vbout_line)
			pvr_irq(VBL_OUT_IRQ);
	}

	scanline++;

	if (scanline >= PVR_SCANLINES) {
		scanline = 0;
		next_y = spg_hblank_int & 0x3ff;
	}

	pvr_schedule_scanline(scanline);
}

static void endofrender_isp(int param)
{
	pvr_wait_render();
	pvr_irq(EOR_ISP_IRQ); /* ISP end of render */
	pvr_irq(EOR_TSP_IRQ); /* TSP end of render */
	pvr_irq(EOR_VIDEO_IRQ); /* VIDEO end of render */

	timer_adjust(endofrender_timer_isp, TIME_NEVER, 0, TIME_NEVER);
/* timer_adjust(endofrender_timer_tsp, attotime::from_usec(500) , 0, TIME_NEVER); */
}

/**
 * Display the image of the graphic thread, if the framebuffer was rendered.
 */
static int pvr_gl_drawframebuffer(void)
{
	struct pvr_gl_view view;
	int format = (fb_r_ctrl >> 2) & 3;
	int interlace = (spg_control >> 4) & 1;
	int line_bytes = ((fb_r_size & 0x3ff) + 1) * 4;

	view.base = fb_r_sof1 & PVR_VRAM_MASK;
	view.pitch = line_bytes + (((fb_r_size >> 20) & 0x3ff) - 1) * 4;
	view.bytes_per_pixel = format < 2 ? 2 : format + 1;
	view.columns = line_bytes / view.bytes_per_pixel;
	view.lines = ((fb_r_size >> 10) & 0x3ff) + 1;
	view.width = view.columns << ((vo_control >> 8) & 1);
	view.height = view.lines << (((fb_r_ctrl >> 1) & 1) + interlace);
	view.x = (int)(vo_startx & 0x3ff) - (int)((spg_hblank >> 16) & 0x3ff);
	view.y = ((int)(vo_starty & 0x3ff) - (int)((spg_vblank >> 16) & 0x3ff)) * (1 << interlace);
	view.border = vo_border_col & 0xffffff;
	/* the display is off or blanked */
	if (!(fb_r_ctrl & 1) || (vo_control & 8))
		view.base = 0xffffffff;
	return pvr_gl_display(&view);
}

VIDEO_UPDATE(powervr2)
{
	if (pvr_gl_active) {
		if (!pvr_gl_drawframebuffer()) {
			osd_gl_layer_write(cliprect->min_y, cliprect->max_y);
			pvr_drawframebuffer(bitmap, cliprect);
		}
		return;
	}
	/*
	 * The native framebuffer can overlap the worker's tile writes.
	 * Direct scanout checks the source bitmap before reading it.
	 */
	if (!scanouts[0].bitmap)
		pvr_wait_render();
	/*
	 *   MAME note
	 *
	 * The video update function should NOT be generating interrupts, setting timers or doing _anything_ the game might be able to detect
	 * as it will be called at different times depending on frameskip etc.
	 *
	 * Rendering should happen when the hardware requests it, to the framebuffer(s)
	 *
	 * Everything else should depend on timers.
	 */

/*
 * static int useframebuffer=1;
 * const rectangle &visarea = screen.visible_area();
 * int y,x;
 */

	pvr_drawframebuffer(bitmap, cliprect);

}

static void pvr_dma_irq(int param)
{
	m_pvr_dma.start = sb_pdst = 0;
	pvr_irq(DMA_PVR_IRQ);
}

static void pvr_dma_execute(void)
{

	UINT32 src, dst, size;
	dst = m_pvr_dma.pvr_addr;
	src = m_pvr_dma.sys_addr;
	size = 0;

	/* 0 rounding size = 16 Mbytes */
	if (m_pvr_dma.size == 0) {
		m_pvr_dma.size = 0x100000;
	}

	if (m_pvr_dma.dir == 0) {
		for (; size < m_pvr_dma.size; size += 4) {
			program_write_dword_64le(dst, program_read_dword_64le(src));
			src += 4;
			dst += 4;
		}
	} else {
		for (; size < m_pvr_dma.size; size += 4) {
			program_write_dword_64le(src, program_read_dword_64le(dst));
			src += 4;
			dst += 4;
		}
	}
	/* Note: do not update the params, since this DMA type doesn't support it. */
	/* TODO: timing of this */
	timer_adjust(pvr_dma_timer, pvr_cpu_time(m_pvr_dma.size / 4), 0, TIME_NEVER);
}

struct pvr_register_range {
	unsigned first;
	unsigned last;
	read32_handler read;
	write32_handler write;
};

static const struct pvr_register_range ta_registers[] = {
	{ 0x0000 / 4, 0x0003 / 4, id_r, NULL },
	{ 0x0004 / 4, 0x0007 / 4, revision_r, NULL },
	{ 0x0008 / 4, 0x000b / 4, softreset_r, softreset_w },
	{ 0x0014 / 4, 0x0017 / 4, NULL, startrender_w },
	{ 0x0020 / 4, 0x0023 / 4, param_base_r, param_base_w },
	{ 0x002c / 4, 0x002f / 4, region_base_r, region_base_w },
	{ 0x0040 / 4, 0x0043 / 4, vo_border_col_r, vo_border_col_w },
	{ 0x0044 / 4, 0x0047 / 4, fb_r_ctrl_r, fb_r_ctrl_w },
	{ 0x0048 / 4, 0x004b / 4, fb_w_ctrl_r, fb_w_ctrl_w },
	{ 0x004c / 4, 0x004f / 4, fb_w_linestride_r, fb_w_linestride_w },
	{ 0x0050 / 4, 0x0053 / 4, fb_r_sof1_r, fb_r_sof1_w },
	{ 0x0054 / 4, 0x0057 / 4, fb_r_sof2_r, fb_r_sof2_w },
	{ 0x005c / 4, 0x005f / 4, fb_r_size_r, fb_r_size_w },
	{ 0x0060 / 4, 0x0063 / 4, fb_w_sof1_r, fb_w_sof1_w },
	{ 0x0064 / 4, 0x0067 / 4, fb_w_sof2_r, fb_w_sof2_w },
	{ 0x0068 / 4, 0x006b / 4, fb_x_clip_r, fb_x_clip_w },
	{ 0x006c / 4, 0x006f / 4, fb_y_clip_r, fb_y_clip_w },
	{ 0x007c / 4, 0x007f / 4, fpu_param_cfg_r, fpu_param_cfg_w },
	{ 0x008c / 4, 0x008f / 4, isp_backgnd_t_r, isp_backgnd_t_w },
	{ 0x00c4 / 4, 0x00c7 / 4, spg_trigger_pos_r, NULL },
	{ 0x00c8 / 4, 0x00cb / 4, spg_hblank_int_r, spg_hblank_int_w },
	{ 0x00cc / 4, 0x00cf / 4, spg_vblank_int_r, spg_vblank_int_w },
	{ 0x00d0 / 4, 0x00d3 / 4, spg_control_r, spg_control_w },
	{ 0x00d4 / 4, 0x00d7 / 4, spg_hblank_r, spg_hblank_w },
	{ 0x00d8 / 4, 0x00db / 4, spg_load_r, spg_load_w },
	{ 0x00dc / 4, 0x00df / 4, spg_vblank_r, spg_vblank_w },
	{ 0x00e0 / 4, 0x00e3 / 4, spg_width_r, spg_width_w },
	{ 0x00e4 / 4, 0x00e7 / 4, text_control_r, text_control_w },
	{ 0x00e8 / 4, 0x00eb / 4, vo_control_r, vo_control_w },
	{ 0x00ec / 4, 0x00ef / 4, vo_startx_r, vo_startx_w },
	{ 0x00f0 / 4, 0x00f3 / 4, vo_starty_r, vo_starty_w },
	{ 0x0108 / 4, 0x010b / 4, pal_ram_ctrl_r, pal_ram_ctrl_w },
	{ 0x010c / 4, 0x010f / 4, spg_status_r, NULL },
	{ 0x011c / 4, 0x011f / 4, pt_alpha_ref_r, pt_alpha_ref_w },
	{ 0x0124 / 4, 0x0127 / 4, ta_ol_base_r, ta_ol_base_w },
	{ 0x0128 / 4, 0x012b / 4, ta_isp_base_r, ta_isp_base_w },
	{ 0x012c / 4, 0x012f / 4, ta_ol_limit_r, ta_ol_limit_w },
	{ 0x0130 / 4, 0x0133 / 4, ta_isp_limit_r, ta_isp_limit_w },
	{ 0x0134 / 4, 0x0137 / 4, ta_next_opb_r, NULL },
	{ 0x0138 / 4, 0x013b / 4, ta_itp_current_r, NULL },
	{ 0x0140 / 4, 0x0143 / 4, ta_alloc_ctrl_r, ta_alloc_ctrl_w },
	{ 0x0144 / 4, 0x0147 / 4, ta_list_init_r, ta_list_init_w },
	{ 0x0148 / 4, 0x014b / 4, ta_yuv_tex_base_r, ta_yuv_tex_base_w },
	{ 0x014c / 4, 0x014f / 4, ta_yuv_tex_ctrl_r, ta_yuv_tex_ctrl_w },
	{ 0x0150 / 4, 0x0153 / 4, ta_yuv_tex_cnt_r, ta_yuv_tex_cnt_w },
	{ 0x0160 / 4, 0x0163 / 4, NULL, ta_list_cont_w },
	{ 0x0164 / 4, 0x0167 / 4, ta_next_opb_init_r, ta_next_opb_init_w },
	{ 0x0200 / 4, 0x03ff / 4, fog_table_r, fog_table_w },
	{ 0x1000 / 4, 0x1fff / 4, palette_r, palette_w },
};

static const struct pvr_register_range dma_registers[] = {
	{ 0x00 / 4, 0x03 / 4, sb_pdstap_r, sb_pdstap_w },
	{ 0x04 / 4, 0x07 / 4, sb_pdstar_r, sb_pdstar_w },
	{ 0x08 / 4, 0x0b / 4, sb_pdlen_r, sb_pdlen_w },
	{ 0x0c / 4, 0x0f / 4, sb_pddir_r, sb_pddir_w },
	{ 0x10 / 4, 0x13 / 4, sb_pdtsel_r, sb_pdtsel_w },
	{ 0x14 / 4, 0x17 / 4, sb_pden_r, sb_pden_w },
	{ 0x18 / 4, 0x1b / 4, sb_pdst_r, sb_pdst_w },
	{ 0x80 / 4, 0x83 / 4, sb_pdapro_r, sb_pdapro_w },
};

static UINT32 pvr_read_register(const struct pvr_register_range* regs, unsigned count, offs_t reg, UINT32 mask)
{
	unsigned i;
	for (i = 0; i < count; i++)
		if (reg >= regs[i].first && reg <= regs[i].last)
			return regs[i].read ? regs[i].read(reg - regs[i].first, mask) : 0;
	return 0;
}

static void pvr_write_register(const struct pvr_register_range* regs, unsigned count, offs_t reg, UINT32 data, UINT32 mask)
{
	unsigned i;
	for (i = 0; i < count; i++)
		if (reg >= regs[i].first && reg <= regs[i].last) {
			if (regs[i].write)
				regs[i].write(reg - regs[i].first, data, mask);
			return;
		}
}

static UINT64 pvr_read(const struct pvr_register_range* regs, unsigned count, offs_t offset, UINT64 mask)
{
	UINT64 result = 0;
	if ((UINT32)mask != 0xffffffff)
		result = pvr_read_register(regs, count, offset * 2, (UINT32)mask);
	if ((UINT32)(mask >> 32) != 0xffffffff)
		result |= (UINT64)pvr_read_register(regs, count, offset * 2 + 1, mask >> 32) << 32;
	return result;
}

static void pvr_write(const struct pvr_register_range* regs, unsigned count, offs_t offset, UINT64 data, UINT64 mask)
{
	if ((UINT32)mask != 0xffffffff)
		pvr_write_register(regs, count, offset * 2, (UINT32)data, (UINT32)mask);
	if ((UINT32)(mask >> 32) != 0xffffffff)
		pvr_write_register(regs, count, offset * 2 + 1, data >> 32, mask >> 32);
}

READ64_HANDLER(pvr_ta_r)
{
	return pvr_read(ta_registers, sizeof(ta_registers) / sizeof(ta_registers[0]), offset, mem_mask);
}

WRITE64_HANDLER(pvr_ta_w)
{
	pvr_write(ta_registers, sizeof(ta_registers) / sizeof(ta_registers[0]), offset, data, mem_mask);
}

READ64_HANDLER(pvr_dma_r)
{
	return pvr_read(dma_registers, sizeof(dma_registers) / sizeof(dma_registers[0]), offset, mem_mask);
}

WRITE64_HANDLER(pvr_dma_w)
{
	pvr_write(dma_registers, sizeof(dma_registers) / sizeof(dma_registers[0]), offset, data, mem_mask);
}

WRITE64_HANDLER(pvr_yuv_w)
{
	int i;
	for (i = 0; i < 8; i++)
		if (!(mem_mask & (U64(0xff) << (i * 8))))
			ta_fifo_yuv_w(offset * 8 + i, data >> (i * 8));
}

void pvr_set_maple_trigger(void (*trigger)(void))
{
	if (pvr_maple_trigger != trigger)
		pvr_resume_scanline_timer();
	pvr_maple_trigger = trigger;
}

void pvr_dma_trigger(int pending)
{
	if (pending && m_pvr_dma.flag && (m_pvr_dma.sel & 1) && !m_pvr_dma.start) {
		m_pvr_dma.start = sb_pdst = 1;
		cpuintrf_push_context(0);
		pvr_dma_execute();
		cpuintrf_pop_context();
	}
}

/*
 * The lists are saved packed in two pools, that contain some of the largest
 * scenes of the NAOMI 2 games, of about 70000 vertices and 12000 strips.
 */
#define PVR_STATE_VERTEX_MAX (PVR_VERTEX_MAX * 2)
#define PVR_STATE_STRIP_MAX (PVR_STRIP_MAX / 2)
#define PVR_STATE_VERTEX_WORDS (sizeof(vert) / sizeof(UINT32))
#define PVR_STATE_STRIP_WORDS (7 + PVR_TEXINFO_PLAIN_SIZE / sizeof(UINT32))

static UINT32* state_verts;
static UINT32* state_strips;
static int state_verts_size[NUM_BUFFERS_GL];
static int state_strips_size[NUM_BUFFERS_GL];

/**
 * Get the buffers in the order of the pools, to drop the less important ones if
 * there is no room: the list in progress, the last rendered one, the ones of
 * the last screens, and all the others.
 */
static void pvr_state_order(int* order)
{
	int candidate[2 + ARRAY_LENGTH(gl_screen) + NUM_BUFFERS_GL];
	int used[NUM_BUFFERS_GL] = { 0 };
	int count = 0;
	int i;

	candidate[count++] = grabsel;
	candidate[count++] = renderselect;
	for (i = 0; i < ARRAY_LENGTH(gl_screen); ++i)
		candidate[count++] = gl_screen[i].list;
	for (i = 0; i < NUM_BUFFERS_GL; ++i)
		candidate[count++] = i;

	for (i = 0; i < count; ++i)
		if (candidate[i] >= 0 && !used[candidate[i]]) {
			used[candidate[i]] = 1;
			*order++ = candidate[i];
		}
}

static void pvr_presave(void)
{
	int order[NUM_BUFFERS_GL];
	int verts = 0, strips = 0;
	int i, j;

	/* the render on the worker writes the framebuffer RAM and the lists */
	pvr_pack_scanouts();
	/* show the image with the colors of the framebuffer RAM, as after loading the state */
	pvr_discard_scanouts();

	/* the CPU can have drawn another image over the rendered one */
	for (i = 0; i < ARRAY_LENGTH(gl_screen); ++i)
		if (gl_screen[i].list >= 0 && !pvr_gl_screen_valid(gl_screen[i].target.base))
			gl_screen[i].list = -1;

	pvr_state_order(order);
	for (i = 0; i < NUM_BUFFERS_GL; ++i) {
		int list = order[i];
		const receiveddata* data = &grab[list];

		state_verts_size[list] = state_strips_size[list] = 0;
		if (!data->valid || verts + data->verts_size > PVR_STATE_VERTEX_MAX || strips + data->strips_size > PVR_STATE_STRIP_MAX)
			continue;
		state_verts_size[list] = data->verts_size;
		state_strips_size[list] = data->strips_size;
		memcpy(state_verts + verts * PVR_STATE_VERTEX_WORDS, data->verts, data->verts_size * sizeof(vert));
		for (j = 0; j < data->strips_size; ++j) {
			const strip* ts = &data->strips[j];
			UINT32* word = state_strips + (strips + j) * PVR_STATE_STRIP_WORDS;
			texinfo ti;

			word[0] = ts->svert;
			word[1] = ts->evert;
			word[2] = ts->clip_mode;
			word[3] = ts->clip.min_x;
			word[4] = ts->clip.max_x;
			word[5] = ts->clip.min_y;
			word[6] = ts->clip.max_y;
			ti = ts->ti;
			/* these fields keep the values of the previous strips if they are not used */
			if (ti.textured)
				ti.nontextured_pal_int = 0;
			if (!ti.modulate)
				memset(ti.mod, 0, sizeof(ti.mod));
			if (!ti.textured || (ti.pf != 5 && ti.pf != 6))
				ti.palette_format = ti.palette_base = 0;
			memcpy(word + 7, &ti, PVR_TEXINFO_PLAIN_SIZE);
		}
		verts += data->verts_size;
		strips += data->strips_size;
	}
}

/**
 * The images are only in the graphic thread, so render again the last screens.
 * Otherwise they are wrong until the game draws the next ones, that never
 * happens if it draws them only once. The textures are the ones of now: if the
 * game already replaced them, as in some loading screens, the image is wrong.
 */
static void pvr_gl_restore_screens(void)
{
	int i;

	for (i = ARRAY_LENGTH(gl_screen) - 1; i >= 0; --i)
		if (gl_screen[i].list >= 0)
			pvr_gl_render(&grab[gl_screen[i].list], &gl_screen[i].target);
}

static void pvr_postload(void)
{
	int order[NUM_BUFFERS_GL];
	int verts = 0, strips = 0;
	int i, j;

	/*
	 * The renders in progress are of the replaced state. They must end before
	 * writing the lists, and pvr_wait_render() cannot be used, because it
	 * releases the buffer in the loaded renderselect.
	 */
	if (render_job.pending) {
		osd_async_wait(render_job.id);
		render_job.pending = 0;
	}
	if (pvr_gl_active)
		pvr_gl_reset();

	pvr_state_order(order);
	for (i = 0; i < NUM_BUFFERS_GL; ++i) {
		int list = order[i];
		receiveddata* data = &grab[list];

		data->busy = 0;
		data->verts_size = state_verts_size[list];
		data->strips_size = state_strips_size[list];
		memcpy(data->verts, state_verts + verts * PVR_STATE_VERTEX_WORDS, data->verts_size * sizeof(vert));
		for (j = 0; j < data->strips_size; ++j) {
			strip* ts = &data->strips[j];
			const UINT32* word = state_strips + (strips + j) * PVR_STATE_STRIP_WORDS;

			ts->svert = word[0];
			ts->evert = word[1];
			ts->clip_mode = word[2];
			ts->clip.min_x = word[3];
			ts->clip.max_x = word[4];
			ts->clip.min_y = word[5];
			ts->clip.max_y = word[6];
			memcpy(&ts->ti, word + 7, PVR_TEXINFO_PLAIN_SIZE);
			tex_set_functions(&ts->ti);
		}
		verts += data->verts_size;
		strips += data->strips_size;
		/* a state saved with OpenGL uses more buffers than the software renderer */
		if (data->valid && list >= grab_count)
			grab_count = NUM_BUFFERS_GL;
	}

	for (i = 0; i < ARRAY_LENGTH(palette); ++i)
		pvr_decode_palette_entry(i);
	pvr_clear_vq_textures();
	pvr_discard_scanouts();
	/* the refresh rate and the visible area are not saved by the core */
	update_screen_format();
	if (pvr_gl_active)
		pvr_gl_restore_screens();
	else
		pvr_gl_screen_forget();
}

static void pvr_register_state(void)
{
	int i;

	state_verts = auto_malloc(PVR_STATE_VERTEX_MAX * sizeof(vert));
	state_strips = auto_malloc(PVR_STATE_STRIP_MAX * PVR_STATE_STRIP_WORDS * sizeof(UINT32));

	state_save_register_item("powervr2", 0, tafifo_pos);
	state_save_register_item("powervr2", 0, tafifo_mask);
	state_save_register_item("powervr2", 0, tafifo_vertexwords);
	state_save_register_item("powervr2", 0, tafifo_listtype);
	state_save_register_item("powervr2", 0, start_render_received);
	state_save_register_item("powervr2", 0, renderselect);
	state_save_register_item("powervr2", 0, listtype_used);
	state_save_register_item("powervr2", 0, alloc_ctrl_OPB_Mode);
	state_save_register_item("powervr2", 0, alloc_ctrl_PT_OPB);
	state_save_register_item("powervr2", 0, alloc_ctrl_TM_OPB);
	state_save_register_item("powervr2", 0, alloc_ctrl_T_OPB);
	state_save_register_item("powervr2", 0, alloc_ctrl_OM_OPB);
	state_save_register_item("powervr2", 0, alloc_ctrl_O_OPB);
	state_save_register_item("powervr2", 0, grabsel);
	state_save_register_item("powervr2", 0, grabsellast);
	state_save_register_item("powervr2", 0, paracontrol);
	state_save_register_item("powervr2", 0, paratype);
	state_save_register_item("powervr2", 0, endofstrip);
	state_save_register_item("powervr2", 0, listtype);
	state_save_register_item("powervr2", 0, global_paratype);
	state_save_register_item("powervr2", 0, parameterconfig);
	state_save_register_item("powervr2", 0, groupcontrol);
	state_save_register_item("powervr2", 0, groupen);
	state_save_register_item("powervr2", 0, striplen);
	state_save_register_item("powervr2", 0, userclip);
	state_save_register_item("powervr2", 0, userclip_rect.min_x);
	state_save_register_item("powervr2", 0, userclip_rect.max_x);
	state_save_register_item("powervr2", 0, userclip_rect.min_y);
	state_save_register_item("powervr2", 0, userclip_rect.max_y);
	state_save_register_item("powervr2", 0, sprite_color);
	state_save_register_item("powervr2", 0, sprite_offset);
	state_save_register_item("powervr2", 0, objcontrol);
	state_save_register_item("powervr2", 0, shadow);
	state_save_register_item("powervr2", 0, volume);
	state_save_register_item("powervr2", 0, coltype);
	state_save_register_item("powervr2", 0, texture);
	state_save_register_item("powervr2", 0, offfset);
	state_save_register_item("powervr2", 0, gouraud);
	state_save_register_item("powervr2", 0, uv16bit);
	state_save_register_item("powervr2", 0, texturesizes);
	state_save_register_item("powervr2", 0, textureaddress);
	state_save_register_item("powervr2", 0, scanorder);
	state_save_register_item("powervr2", 0, pixelformat);
	state_save_register_item("powervr2", 0, blend_mode);
	state_save_register_item("powervr2", 0, srcselect);
	state_save_register_item("powervr2", 0, dstselect);
	state_save_register_item("powervr2", 0, fogcontrol);
	state_save_register_item("powervr2", 0, colorclamp);
	state_save_register_item("powervr2", 0, use_alpha);
	state_save_register_item("powervr2", 0, ignoretexalpha);
	state_save_register_item("powervr2", 0, flipuv);
	state_save_register_item("powervr2", 0, clampuv);
	state_save_register_item("powervr2", 0, filtermode);
	state_save_register_item("powervr2", 0, sstexture);
	state_save_register_item("powervr2", 0, mmdadjust);
	state_save_register_item("powervr2", 0, tsinstruction);
	state_save_register_item("powervr2", 0, depthcomparemode);
	state_save_register_item("powervr2", 0, cullingmode);
	state_save_register_item("powervr2", 0, zwritedisable);
	state_save_register_item("powervr2", 0, cachebypass);
	state_save_register_item("powervr2", 0, dcalcctrl);
	state_save_register_item("powervr2", 0, volumeinstruction);
	state_save_register_item("powervr2", 0, mipmapped);
	state_save_register_item("powervr2", 0, vqcompressed);
	state_save_register_item("powervr2", 0, strideselect);
	state_save_register_item("powervr2", 0, paletteselector);
	state_save_register_item_array("powervr2", 0, face_color);
	state_save_register_item_array("powervr2", 0, face_offset);
	state_save_register_item_array("powervr2", 0, tafifo_buff);
	state_save_register_item_array("powervr2", 0, list_pending);
	state_save_register_item_array("powervr2", 0, yuv_fifo);
	state_save_register_item_array("powervr2", 0, fog_table);
	state_save_register_item_array("powervr2", 0, palette);
	state_save_register_item("powervr2", 0, spg_trigger_pos);
	state_save_register_item("powervr2", 0, lightgun_last);
	state_save_register_item("powervr2", 0, scanline);
	state_save_register_item("powervr2", 0, next_y);
	state_save_register_item("powervr2", 0, hbin_first_line);
	state_save_register_item("powervr2", 0, hbin_first_time.seconds);
	state_save_register_item("powervr2", 0, hbin_first_time.subseconds);
	state_save_register_item("powervr2", 0, hbin_line_step);
	state_save_register_item("powervr2", 0, softreset);
	state_save_register_item("powervr2", 0, param_base);
	state_save_register_item("powervr2", 0, region_base);
	state_save_register_item("powervr2", 0, vo_border_col);
	state_save_register_item("powervr2", 0, fb_r_ctrl);
	state_save_register_item("powervr2", 0, fb_w_ctrl);
	state_save_register_item("powervr2", 0, fb_w_linestride);
	state_save_register_item("powervr2", 0, fb_r_sof1);
	state_save_register_item("powervr2", 0, fb_r_sof2);
	state_save_register_item("powervr2", 0, fb_r_size);
	state_save_register_item("powervr2", 0, fb_w_sof1);
	state_save_register_item("powervr2", 0, fb_w_sof2);
	state_save_register_item("powervr2", 0, fb_x_clip);
	state_save_register_item("powervr2", 0, fb_y_clip);
	state_save_register_item("powervr2", 0, fpu_param_cfg);
	state_save_register_item("powervr2", 0, isp_backgnd_t);
	state_save_register_item("powervr2", 0, spg_hblank_int);
	state_save_register_item("powervr2", 0, spg_vblank_int);
	state_save_register_item("powervr2", 0, spg_control);
	state_save_register_item("powervr2", 0, spg_hblank);
	state_save_register_item("powervr2", 0, spg_load);
	state_save_register_item("powervr2", 0, spg_vblank);
	state_save_register_item("powervr2", 0, spg_width);
	state_save_register_item("powervr2", 0, vo_control);
	state_save_register_item("powervr2", 0, vo_startx);
	state_save_register_item("powervr2", 0, vo_starty);
	state_save_register_item("powervr2", 0, text_control);
	state_save_register_item("powervr2", 0, pal_ram_ctrl);
	state_save_register_item("powervr2", 0, pt_alpha_ref);
	state_save_register_item("powervr2", 0, ta_ol_base);
	state_save_register_item("powervr2", 0, ta_ol_limit);
	state_save_register_item("powervr2", 0, ta_isp_base);
	state_save_register_item("powervr2", 0, ta_isp_limit);
	state_save_register_item("powervr2", 0, ta_next_opb);
	state_save_register_item("powervr2", 0, ta_itp_current);
	state_save_register_item("powervr2", 0, ta_alloc_ctrl);
	state_save_register_item("powervr2", 0, ta_next_opb_init);
	state_save_register_item("powervr2", 0, ta_yuv_tex_base);
	state_save_register_item("powervr2", 0, ta_yuv_tex_ctrl);
	state_save_register_item("powervr2", 0, ta_yuv_tex_cnt);
	state_save_register_item("powervr2", 0, ta_yuv_index);
	state_save_register_item("powervr2", 0, ta_yuv_x);
	state_save_register_item("powervr2", 0, ta_yuv_y);
	state_save_register_item("powervr2", 0, ta_yuv_x_size);
	state_save_register_item("powervr2", 0, ta_yuv_y_size);
	state_save_register_item("powervr2", 0, sb_pdstap);
	state_save_register_item("powervr2", 0, sb_pdstar);
	state_save_register_item("powervr2", 0, sb_pdlen);
	state_save_register_item("powervr2", 0, sb_pddir);
	state_save_register_item("powervr2", 0, sb_pdtsel);
	state_save_register_item("powervr2", 0, sb_pden);
	state_save_register_item("powervr2", 0, sb_pdst);
	state_save_register_item("powervr2", 0, sb_pdapro);
	state_save_register_item("powervr2", 0, m_pvr_dma.pvr_addr);
	state_save_register_item("powervr2", 0, m_pvr_dma.sys_addr);
	state_save_register_item("powervr2", 0, m_pvr_dma.size);
	state_save_register_item("powervr2", 0, m_pvr_dma.sel);
	state_save_register_item("powervr2", 0, m_pvr_dma.dir);
	state_save_register_item("powervr2", 0, m_pvr_dma.flag);
	state_save_register_item("powervr2", 0, m_pvr_dma.start);
	for (i = 0; i < ARRAY_LENGTH(gl_screen); ++i) {
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.base);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.pitch);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.texture);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.left);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.top);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.right);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.bottom);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.background);
		state_save_register_item("powervr2_screen", i, gl_screen[i].target.alpha_ref);
		state_save_register_item("powervr2_screen", i, gl_screen[i].list);
	}
	for (i = 0; i < NUM_BUFFERS_GL; ++i) {
		state_save_register_item("powervr2_list", i, grab[i].ispbase);
		state_save_register_item("powervr2_list", i, grab[i].fbwsof1);
		state_save_register_item("powervr2_list", i, grab[i].fbwsof2);
		state_save_register_item("powervr2_list", i, grab[i].valid);
		state_save_register_item("powervr2_list", i, state_verts_size[i]);
		state_save_register_item("powervr2_list", i, state_strips_size[i]);
	}
	state_save_register_item_pointer("powervr2", 0, state_verts, PVR_STATE_VERTEX_MAX * PVR_STATE_VERTEX_WORDS);
	state_save_register_item_pointer("powervr2", 0, state_strips, PVR_STATE_STRIP_MAX * PVR_STATE_STRIP_WORDS);
	state_save_register_func_presave(pvr_presave);
	state_save_register_func_postload(pvr_postload);
}

void pvr_start(UINT64* texture, UINT64* framebuffer, void (*irq)(unsigned), unsigned render_flags)
{
	int i;

	dc_texture_ram = texture;
	dc_framebuffer_ram = framebuffer;
	pvr_irq = irq;
	pvr_render_flags = render_flags;
	pvr_vram_mask = (render_flags & PVR_RENDER_VRAM_16MB) ? 0xffffff : 0x7fffff;
	pvr_maple_trigger = NULL;
	pvr_build_parameterconfig();
	computedilated();
	hbin_timer = timer_alloc(hbin);
	hbin_first_line = scanline = 0;
	yuv_timer_end = timer_alloc(yuv_convert_end);
	lightgun_timer = timer_alloc(lightgun_latch);
	spg_trigger_pos = lightgun_last = 0;
	endofrender_timer_isp = timer_alloc(endofrender_isp);
	for (i = 0; i < ARRAY_LENGTH(list_timer); ++i)
		list_timer[i] = timer_alloc(pvr_list_irq);
	pvr_dma_timer = timer_alloc(pvr_dma_irq);
	fake_accumulationbuffer_bitmap = auto_bitmap_alloc_depth(2048, 2048, 32);
	memset(scanouts, 0, sizeof(scanouts));
	vq_texture_pixels = NULL;
	pvr_gl_active = 0;
	grab_count = NUM_BUFFERS;
	pvr_register_state();
#ifdef LSB_FIRST
	pvr_gl_active = osd_gl_is_active();
#endif
	if (pvr_gl_active) {
		grab_count = NUM_BUFFERS_GL;
		pvr_gl_start((const UINT8*)texture, PVR_VRAM_MASK, palette);
		add_exit_callback(pvr_gl_stop);
		return;
	}

	/* the texture filter changes with options.render_accurate */
	options.render_supported = 1;

	if (render_flags & PVR_RENDER_VQ_TEXTURE_CACHE)
		vq_texture_pixels = auto_malloc(ARRAY_LENGTH(vq_textures) * PVR_VQ_TEXTURE_PIXELS * sizeof(*vq_texture_pixels));
	if (render_flags & PVR_RENDER_DIRECT_SCANOUT)
		for (i = 0; i < ARRAY_LENGTH(scanouts); ++i)
			scanouts[i].bitmap = auto_bitmap_alloc_depth(PVR_RASTER_WIDTH, PVR_RASTER_HEIGHT, 32);
	add_exit_callback(pvr_wait_render);
}

void pvr_reset(void)
{
	pvr_wait_render();
	pvr_pack_scanouts();
	pvr_discard_scanouts();
	if (pvr_gl_active)
		pvr_gl_reset();
	pvr_clear_vq_textures();
	for (int a = 0; a < grab_count; a++) {
		grab[a].verts_size = grab[a].strips_size = 0;
		grab[a].ispbase = grab[a].fbwsof1 = grab[a].fbwsof2 = 0;
		grab[a].busy = grab[a].valid = 0;
	}
	memset(fog_table, 0, sizeof(fog_table));
	memset(palette, 0, sizeof(palette));
	for (unsigned i = 0; i < ARRAY_LENGTH(palette); i++)
		pvr_decode_palette_entry(i);
	memset(&m_pvr_dma, 0, sizeof(m_pvr_dma));
	softreset = 7;
	param_base = region_base = vo_border_col = 0;
	fb_r_ctrl = fb_w_ctrl = fb_w_linestride = fb_r_sof1 = fb_r_sof2 = fb_r_size = 0;
	fb_w_sof1 = fb_w_sof2 = fb_x_clip = fb_y_clip = fpu_param_cfg = isp_backgnd_t = 0;
	spg_hblank_int = 0x031d0000;
	spg_vblank_int = 0x01500104;
	spg_load = 0x01060359;
	spg_hblank = 0x007e0345;
	spg_vblank = 0x01500104;
	spg_width = spg_control = text_control = pal_ram_ctrl = pt_alpha_ref = 0;
	vo_control = 0x00000108;
	vo_startx = 0x0000009d;
	vo_starty = 0x00150015;
	ta_ol_base = ta_ol_limit = ta_isp_base = ta_isp_limit = ta_next_opb = 0;
	ta_itp_current = ta_alloc_ctrl = ta_next_opb_init = ta_yuv_tex_base = 0;
	ta_yuv_tex_ctrl = ta_yuv_tex_cnt = ta_yuv_index = 0;
	sb_pdstap = sb_pdstar = sb_pdlen = sb_pddir = sb_pdtsel = sb_pden = sb_pdst = sb_pdapro = 0;
	tafifo_pos = 0;
	tafifo_mask = 7;
	tafifo_vertexwords = 8;
	tafifo_listtype = -1;
	start_render_received = listtype_used = 0;
	renderselect = -1;
	grabsel = grabsellast = 0;
	scanline = next_y = 0;
	pvr_schedule_scanline(0);
	timer_adjust(endofrender_timer_isp, TIME_NEVER, 0, TIME_NEVER);
	timer_adjust(yuv_timer_end, TIME_NEVER, 0, TIME_NEVER);
	for (unsigned i = 0; i < ARRAY_LENGTH(list_timer); i++)
		timer_adjust(list_timer[i], TIME_NEVER, 0, TIME_NEVER);
	memset(list_pending, 0, sizeof(list_pending));
	timer_adjust(pvr_dma_timer, TIME_NEVER, 0, TIME_NEVER);
	pvr_gl_screen_forget();
}

