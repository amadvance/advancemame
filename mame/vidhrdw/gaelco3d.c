// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Andrea Mazzoleni
/*
 * Driver for Gaelco 3D games
 *
 * driver by Aaron Giles
 */

/*
 * Differences from MAME:
 *
 * The polygons are queued with the polylgcy.c manager, as in MAME, and
 * their scanlines are rendered with OpenMP in the OSD async thread
 * (POLYFLAG_ASYNC) while the emulation continues. The rendering is waited
 * for at the same points of MAME: at VBLANK, before the polygons of the
 * next frame (gaelco3d_render), at the palette writes, as the queued
 * scanlines read the palette, and at the video update, before copying the
 * frame.
 *
 * With the fast rendering (misc_render fast, or auto when the emulation
 * doesn't run at full speed) the textures are point sampled instead of
 * bilinear filtered. The mode changes only at VBLANK, after the rendering
 * of the frame has finished.
 *
 * With OpenGL the polygons are only decoded here, also in the skipped frames,
 * and drawn by gaelco3dgl.c in the resolution of the output.
 *
 * The gear of Speed Up is drawn on the screen, because MAME shows it with
 * layout artwork that is not available here.
 */

#include "driver.h"
#include "gaelco3d.h"
#include "osdgl.h"
#include "vidhrdw/polylgcy.h"
#include "vidhrdw/gaelco3dgl.h"

UINT8* gaelco3d_texture;
UINT8* gaelco3d_texmask;
UINT32 gaelco3d_texture_size;
UINT32 gaelco3d_texmask_size;

#define MAX_POLYGONS 4096
#define MAX_POLYDATA (MAX_POLYGONS * 21)

#define DISPLAY_TEXTURE 0
#define LOG_POLYGONS 0
#define DISPLAY_STATS 0

#define IS_POLYEND(x) (((x) ^ ((x) >> 1)) & 0x4000)

static mame_bitmap* screenbits;
static mame_bitmap* zbuffer;
static UINT16* palette;
static UINT32* polydata_buffer;
static UINT32 polydata_count;
static poly_manager* poly;
static int render_pending;
static int bilinear_filter;
static int gl_active;

static int polygons;
static int lastscan;

/* state of the functions */
static int gaelco3d_xv = 0;
static int gaelco3d_yv = 0x1000;

static void gaelco3d_exit(void)
{
	poly_free(poly);
}

VIDEO_START(gaelco3d)
{
	palette = auto_malloc(32768 * sizeof(palette[0]));
	polydata_buffer = auto_malloc(MAX_POLYDATA * sizeof(polydata_buffer[0]));
	polydata_count = 0;
	render_pending = 0;
	polygons = 0;
	lastscan = -1;

	gl_active = osd_gl_is_active();
	if (gl_active)
		return gaelco3d_gl_start();

	screenbits = auto_bitmap_alloc(Machine->drv->screen_width, Machine->drv->screen_height);
	if (!screenbits)
		return 1;

	zbuffer = auto_bitmap_alloc_depth(Machine->drv->screen_width, Machine->drv->screen_height, 16);
	if (!zbuffer)
		return 1;

	poly = poly_alloc(MAX_POLYGONS, sizeof(struct gaelco3d_polydata), POLYFLAG_ASYNC);
	add_exit_callback(gaelco3d_exit);
	bilinear_filter = options.render_accurate;
	options.render_supported = 1;

	state_save_register_global_pointer(palette, 32768);

	state_save_register_global_pointer(polydata_buffer, MAX_POLYDATA);

	state_save_register_global(polydata_count);
	state_save_register_global(render_pending);
	state_save_register_global(bilinear_filter);
	state_save_register_global(polygons);
	state_save_register_global(lastscan);
	state_save_register_global(gaelco3d_xv);
	state_save_register_global(gaelco3d_yv);

	state_save_register_global_bitmap(screenbits);

	return 0;
}

typedef union int_double {
	double d;
	float f[2];
	UINT32 i[2];
} int_double;

static float dsp_to_float(UINT32 val)
{
	INT32 _mantissa = val << 8;
	INT8 _exponent = (INT32)val >> 24;
	int_double id;

	if (_mantissa == 0 && _exponent == -128)
		return 0;
	else if (_mantissa >= 0) {
		int exponent = (_exponent + 127) << 23;
		id.i[0] = exponent + (_mantissa >> 8);
	} else {
		int exponent = (_exponent + 127) << 23;
		INT32 man = -_mantissa;
		id.i[0] = 0x80000000 + exponent + ((man >> 8) & 0x00ffffff);
	}
	return id.f[0];
}

INLINE int texture_pixel(int u, int v, UINT32 tex, UINT32 color)
{
	offs_t endmask = gaelco3d_texture_size - 1;
	int pixeloffs;
	int paldata, r, g, b, f, tf;

	if (!bilinear_filter) {
		pixeloffs = (tex + ((v + 128) >> 8) * 4096 + ((u + 128) >> 8)) & endmask;
		if (pixeloffs < gaelco3d_texmask_size && gaelco3d_texmask[pixeloffs])
			return -1;
		return palette[color | gaelco3d_texture[pixeloffs]];
	}

	pixeloffs = (tex + (v >> 8) * 4096 + (u >> 8)) & endmask;

	if (pixeloffs < gaelco3d_texmask_size && gaelco3d_texmask[pixeloffs])
		return -1;

	paldata = palette[color | gaelco3d_texture[pixeloffs]];
	tf = f = (~u & 0xff) * (~v & 0xff);
	r = (paldata & 0x7c00) * f;
	g = (paldata & 0x03e0) * f;
	b = (paldata & 0x001f) * f;

	/* Every filter tap wraps at the texture ROM address boundary. */
	paldata = palette[color | gaelco3d_texture[(pixeloffs + 1) & endmask]];
	tf += f = (u & 0xff) * (~v & 0xff);
	r += (paldata & 0x7c00) * f;
	g += (paldata & 0x03e0) * f;
	b += (paldata & 0x001f) * f;

	paldata = palette[color | gaelco3d_texture[(pixeloffs + 4096) & endmask]];
	tf += f = (~u & 0xff) * (v & 0xff);
	r += (paldata & 0x7c00) * f;
	g += (paldata & 0x03e0) * f;
	b += (paldata & 0x001f) * f;

	paldata = palette[color | gaelco3d_texture[(pixeloffs + 4097) & endmask]];
	f = 0x10000 - tf;
	r += (paldata & 0x7c00) * f;
	g += (paldata & 0x03e0) * f;
	b += (paldata & 0x001f) * f;

	return ((r >> 16) & 0x7c00) | ((g >> 16) & 0x03e0) | (b >> 16);
}

static void render_noz_noperspective(void* destbase, INT32 scanline, const poly_extent* extent, const void* extradata, int threadid)
{
	const struct gaelco3d_polydata* extra = extradata;
	mame_bitmap* bitmap = destbase;
	UINT16* dest = bitmap->line[scanline];
	UINT16* zbuf = zbuffer->line[scanline];
	float zbase = 1.0f / extra->ooz_base;
	float uoz_step = extra->uoz_dx * zbase;
	float voz_step = extra->voz_dx * zbase;
	float uoz = (extra->uoz_dy * scanline + extent->startx * extra->uoz_dx + extra->uoz_base) * zbase;
	float voz = (extra->voz_dy * scanline + extent->startx * extra->voz_dx + extra->voz_base) * zbase;
	int zbufval = (int)(-extra->z0 * zbase);
	int x;

	(void)threadid;
	for (x = extent->startx; x < extent->stopx; x++) {
		int u = (int)uoz, v = (int)voz;
		int color = texture_pixel(u, v, extra->tex, extra->color);
		if (color >= 0) {
			dest[x] = color;
			zbuf[x] = zbufval;
		}
		uoz += uoz_step;
		voz += voz_step;
	}
}

static void render_normal(void* destbase, INT32 scanline, const poly_extent* extent, const void* extradata, int threadid)
{
	const struct gaelco3d_polydata* extra = extradata;
	mame_bitmap* bitmap = destbase;
	UINT16* dest = bitmap->line[scanline];
	UINT16* zbuf = zbuffer->line[scanline];
	float ooz = extra->ooz_dy * scanline + extent->startx * extra->ooz_dx + extra->ooz_base;
	float uoz = extra->uoz_dy * scanline + extent->startx * extra->uoz_dx + extra->uoz_base;
	float voz = extra->voz_dy * scanline + extent->startx * extra->voz_dx + extra->voz_base;
	int x;

	(void)threadid;
	for (x = extent->startx; x < extent->stopx; x++) {
		if (ooz > 0) {
			float z = 1.0f / ooz;
			int zbufval = (int)(extra->z0 * z);
			if (zbufval < zbuf[x] || zbufval < 0) {
				int u = (int)(uoz * z), v = (int)(voz * z);
				int color = texture_pixel(u, v, extra->tex, extra->color);
				if (color >= 0) {
					dest[x] = color;
					zbuf[x] = (zbufval < 0) ? -zbufval : zbufval;
				}
			}
		}
		ooz += extra->ooz_dx;
		uoz += extra->uoz_dx;
		voz += extra->voz_dx;
	}
}

static void render_alphablend(void* destbase, INT32 scanline, const poly_extent* extent, const void* extradata, int threadid)
{
	const struct gaelco3d_polydata* extra = extradata;
	mame_bitmap* bitmap = destbase;
	UINT16* dest = bitmap->line[scanline];
	UINT16* zbuf = zbuffer->line[scanline];
	float ooz = extra->ooz_dy * scanline + extent->startx * extra->ooz_dx + extra->ooz_base;
	float uoz = extra->uoz_dy * scanline + extent->startx * extra->uoz_dx + extra->uoz_base;
	float voz = extra->voz_dy * scanline + extent->startx * extra->voz_dx + extra->voz_base;
	int x;

	(void)threadid;
	for (x = extent->startx; x < extent->stopx; x++) {
		if (ooz > 0) {
			float z = 1.0f / ooz;
			int zbufval = (int)(extra->z0 * z);
			if (zbufval < zbuf[x] || zbufval < 0) {
				int u = (int)(uoz * z), v = (int)(voz * z);
				int color = texture_pixel(u, v, extra->tex, extra->color);
				if (color >= 0) {
					dest[x] = ((dest[x] >> 1) & 0x3def) + ((color >> 1) & 0x3def);
					zbuf[x] = (zbufval < 0) ? -zbufval : zbufval;
				}
			}
		}
		ooz += extra->ooz_dx;
		uoz += extra->uoz_dx;
		voz += extra->voz_dx;
	}
}

static void polygon_fan(const struct gaelco3d_polydata* extra, poly_draw_scanline_func draw, int count, const poly_vertex* vert)
{
	if (gl_active)
		gaelco3d_gl_polygon(extra, count, vert);
	else
		poly_render_triangle_fan(poly, screenbits, &Machine->visible_area, draw, 0, count, vert);
}

static int render_poly(UINT32* polydata, int available)
{
	struct gaelco3d_polydata gl_extra;
	struct gaelco3d_polydata* extra;
	poly_draw_scanline_func draw;
	poly_vertex vert[MAX_POLYGON_VERTS];
	float midx = Machine->drv->screen_width / 2;
	float midy = Machine->drv->screen_height / 2;
	float scale = 1.0f / GAELCO3D_RESOLUTION_DIVIDE;
	float texscale = 256.0f;
	int length, i, count;

	/* A frame boundary can split a packet; never decode vertices beyond it. */
	for (length = 13; length + 1 < available; length += 2)
		if (IS_POLYEND(polydata[length]))
			break;
	if (length + 1 >= available)
		return available;
	length += 2;
	if (length < 19)
		return length;

	if (LOG_POLYGONS && code_pressed(KEYCODE_LSHIFT)) {
		int t;
		printf("poly: %12.2f %12.2f %12.2f %12.2f %12.2f %12.2f %12.2f %12.2f %12.2f %12.2f %08X %08X (%4d,%4d) %08X",
			(double)dsp_to_float(polydata[0]),
			(double)dsp_to_float(polydata[1]),
			(double)dsp_to_float(polydata[2]),
			(double)dsp_to_float(polydata[3]),
			(double)dsp_to_float(polydata[4]),
			(double)dsp_to_float(polydata[5]),
			(double)dsp_to_float(polydata[6]),
			(double)dsp_to_float(polydata[7]),
			(double)dsp_to_float(polydata[8]),
			(double)dsp_to_float(polydata[9]),
			polydata[10],
			polydata[11],
			(INT16)(polydata[12] >> 16), (INT16)(polydata[12] << 2) >> 2, polydata[12]);

		printf(" (%4d,%4d) %08X %08X", (INT16)(polydata[13] >> 16), (INT16)(polydata[13] << 2) >> 2, polydata[13], polydata[14]);
		for (t = 15; !IS_POLYEND(polydata[t - 2]); t += 2)
			printf(" (%4d,%4d) %08X %08X", (INT16)(polydata[t] >> 16), (INT16)(polydata[t] << 2) >> 2, polydata[t], polydata[t + 1]);
		printf("\n");
	}

	extra = gl_active ? &gl_extra : poly_get_extra_data(poly);
	extra->tex = polydata[11];
	extra->color = (polydata[10] & 0x7f) << 8;
	extra->z0 = dsp_to_float(polydata[0]);

	/* Convert the DSP's centered, upward Y coordinates to bitmap coordinates. */
	extra->ooz_dx = dsp_to_float(polydata[4]) * GAELCO3D_RESOLUTION_DIVIDE;
	extra->ooz_dy = -dsp_to_float(polydata[3]) * GAELCO3D_RESOLUTION_DIVIDE;
	extra->ooz_base = dsp_to_float(polydata[8]) - midx * extra->ooz_dx - midy * extra->ooz_dy;
	extra->uoz_dx = dsp_to_float(polydata[6]) * GAELCO3D_RESOLUTION_DIVIDE * texscale;
	extra->uoz_dy = -dsp_to_float(polydata[5]) * GAELCO3D_RESOLUTION_DIVIDE * texscale;
	extra->uoz_base = dsp_to_float(polydata[9]) * texscale - midx * extra->uoz_dx - midy * extra->uoz_dy;
	extra->voz_dx = dsp_to_float(polydata[2]) * GAELCO3D_RESOLUTION_DIVIDE * texscale;
	extra->voz_dy = -dsp_to_float(polydata[1]) * GAELCO3D_RESOLUTION_DIVIDE * texscale;
	extra->voz_base = dsp_to_float(polydata[7]) * texscale - midx * extra->voz_dx - midy * extra->voz_dy;

	if (extra->color == 0x7f00)
		draw = render_alphablend;
	else if (extra->z0 < 0 && extra->ooz_dx == 0 && extra->ooz_dy == 0)
		draw = render_noz_noperspective;
	else
		draw = render_normal;

	count = 0;
	for (i = 13; i < length; i += 2) {
		vert[count].x = midx + ((INT32)polydata[i] >> 16) * scale + 0.5f;
		vert[count].y = midy - ((INT32)(polydata[i] << 18) >> 18) * scale + 0.5f;
		count++;
		if (count == MAX_POLYGON_VERTS) {
			polygon_fan(extra, draw, count, vert);
			/* Continue large fans with the same center and shared edge. */
			vert[1] = vert[count - 1];
			count = 2;
		}
	}
	if (count >= 3)
		polygon_fan(extra, draw, count, vert);

	polygons += (length - 13) / 2 - 2;
	return length;
}

static void wait_for_render(const char* reason)
{
	if (render_pending) {
		poly_wait(poly, reason);
		render_pending = 0;
	}
}

void gaelco3d_render(void)
{
	wait_for_render("Gaelco3D frame");
	/* Keep the filter stable until every worker of this frame has finished. */
	bilinear_filter = options.render_accurate;

#if DISPLAY_STATS
	{
		int scan = cpu_getscanline();
		ui_popup("Polys = %4d  Timeleft = %3d", polygons, (lastscan < scan) ? (scan - lastscan) : (scan + (lastscan - Machine->visible_area.max_y)));
	}
#endif

	polydata_count = 0;
	polygons = 0;
	lastscan = -1;
}

WRITE32_HANDLER(gaelco3d_render_w)
{

	polydata_buffer[polydata_count++] = data;
	if (polydata_count >= MAX_POLYDATA)
		fatalerror("Out of polygon buffer space!");

	/* The queue owns the decoded parameters, so the DSP can reuse this packet. */
	if (polydata_count >= 19 && (polydata_count & 1) && IS_POLYEND(polydata_buffer[polydata_count - 2])) {
		/* with OpenGL the image is kept also if completed in a skipped frame, else a game at 30 FPS may never show one */
		if (gl_active || !skip_this_frame()) {
			render_poly(polydata_buffer, polydata_count);
			render_pending = !gl_active;
		}
		polydata_count = 0;
	}
#if DISPLAY_STATS
	lastscan = cpu_getscanline();
#endif
}

INLINE void update_palette_entry(offs_t offset, UINT16 data)
{
	int r = (data >> 10) & 0x1f;
	int g = (data >> 5) & 0x1f;
	int b = (data >> 0) & 0x1f;
	r = (r << 3) | (r >> 2);
	g = (g << 3) | (g >> 2);
	b = (b << 3) | (b >> 2);
	palette[offset] = data;
	if (gl_active)
		gaelco3d_gl_palette(offset, data);
}

WRITE16_HANDLER(gaelco3d_paletteram_w)
{
	/* Queued scanlines still read the palette of the preceding drawing commands. */
	wait_for_render("Gaelco3D palette");
	COMBINE_DATA(&paletteram16[offset]);
	update_palette_entry(offset, paletteram16[offset]);
}

WRITE32_HANDLER(gaelco3d_paletteram_020_w)
{
	wait_for_render("Gaelco3D palette");
	COMBINE_DATA(&paletteram32[offset]);
	update_palette_entry(offset * 2 + 0, paletteram32[offset] >> 16);
	update_palette_entry(offset * 2 + 1, paletteram32[offset]);
}

VIDEO_UPDATE(gaelco3d)
{
	int x, y;

	/* A partial screen update must not copy a framebuffer that is still rendering. */
	wait_for_render("Gaelco3D screen update");

	if (gl_active) {
		gaelco3d_gl_update();
		return;
	}

	if (DISPLAY_TEXTURE && (code_pressed(KEYCODE_Z) || code_pressed(KEYCODE_X))) {
		UINT8* base = gaelco3d_texture;
		int length = gaelco3d_texture_size;

		if (code_pressed(KEYCODE_X)) {
			base = gaelco3d_texmask;
			length = gaelco3d_texmask_size;
		}

		if (code_pressed(KEYCODE_LEFT) && gaelco3d_xv >= 4)
			gaelco3d_xv -= 4;
		if (code_pressed(KEYCODE_RIGHT) && gaelco3d_xv < 4096 - 4)
			gaelco3d_xv += 4;

		if (code_pressed(KEYCODE_UP) && gaelco3d_yv >= 4)
			gaelco3d_yv -= 4;
		if (code_pressed(KEYCODE_DOWN) && gaelco3d_yv < 0x40000)
			gaelco3d_yv += 4;

		for (y = cliprect->min_y; y <= cliprect->max_y; y++) {
			UINT16* dest = bitmap->line[y];
			for (x = cliprect->min_x; x <= cliprect->max_x; x++) {
				int offs = (gaelco3d_yv + y - cliprect->min_y) * 4096 + gaelco3d_xv + x - cliprect->min_x;
				if (offs < length)
					dest[x] = base[offs];
				else
					dest[x] = 0;
			}
		}
		ui_popup("(%04X,%04X)", gaelco3d_xv, gaelco3d_yv);
	} else
		copybitmap(bitmap, screenbits, 0, 0, 0, 0, cliprect, TRANSPARENCY_NONE, 0);

	logerror("---update---\n");
}

VIDEO_UPDATE(speedup)
{
	video_update_gaelco3d(screen, bitmap, cliprect);
	draw_gear_indicator(bitmap, cliprect, (readinputport(0) & 0x40) == 0, get_red_pen(), get_green_pen());
}

