// license:BSD-3-Clause
// copyright-holders:Ville Linde, Angelo Salese, hap
/*
 * Taito JC video hardware.
 */
/*
 * Differences from MAME:
 * - The polygon commands are stored, and rendered all together when the DSP starts
 *   the rendering, instead of rendering each command when it is completed.
 * - A single frame buffer is used, cleared at the start of the rendering, because
 *   the whole frame is always rendered in one step.
 * - The horizontal scroll of the first bank of objects is emulated, to align the
 *   objects to the 3D view.
 */
#include <math.h>
#include "driver.h"
#include "taitojc.h"

typedef struct _poly_extra_data poly_extra_data;
struct _poly_extra_data {
	mame_bitmap* zbuffer;
	UINT8* texture;

	int tex_base_x;
	int tex_base_y;
	int tex_wrap_x;
	int tex_wrap_y;
};

#define JC_BITMAP16(b, y, x) ((UINT16*)((mame_bitmap*)(b))->line[y] + (x))
typedef struct { float x, y, p[4]; } jc_vertex;
typedef struct { int startx, stopx; struct { float start, dpdx; } param[4]; } poly_extent;
static poly_extra_data jc_extra;
typedef void (*jc_scan_callback)(void*, INT32, const poly_extent*, const void*, int);

/**
 * Round a coordinate like MAME, with a pixel covered if its center is inside
 */
INLINE int jc_round(float value)
{
	return (int)ceilf(value - 0.5f);
}

typedef struct {
	const jc_vertex* v1;
	const jc_vertex* v2;
	float dxdy;
	float dpdy[4];
} jc_edge;

/**
 * Build the list of the edges from the top vertex to the bottom one, in one of the two directions
 */
static void jc_build_edges(jc_edge* edge, const jc_vertex* v, int count, int params, int minv, int maxv, int step)
{
	int cur = minv;

	while (cur != maxv) {
		int next = (cur + step) % count;
		const jc_vertex* v1 = &v[cur];
		const jc_vertex* v2 = &v[next];

		/* the horizontal edges never define the limit of a scanline */
		if (v1->y != v2->y) {
			float ooy = 1.0f / (v2->y - v1->y);
			int i;
			edge->v1 = v1;
			edge->v2 = v2;
			edge->dxdy = (v2->x - v1->x) * ooy;
			for (i = 0; i < params; ++i)
				edge->dpdy[i] = (v2->p[i] - v1->p[i]) * ooy;
			++edge;
		}

		cur = next;
	}
}

/**
 * Render a triangle or a quad.
 *
 * The parameters are interpolated first along the left and right edges, and
 * then along the scanline. A quad cannot be split in two triangles, because
 * without perspective correction the texture bends at the diagonal, and the
 * lines of the road become a zigzag.
 */
static void jc_render_polygon(mame_bitmap* dest, const rectangle* clip, jc_scan_callback scan, int params, const jc_vertex* v, int count)
{
	jc_edge forward[3];
	jc_edge backward[3];
	const jc_edge* left;
	const jc_edge* right;
	int minv = 0;
	int maxv = 0;
	int y, miny, maxy;
	int i;

	for (i = 1; i < count; ++i) {
		if (v[i].y < v[minv].y)
			minv = i;
		else if (v[i].y > v[maxv].y)
			maxv = i;
	}

	/* this also excludes the polygons without height, that have no edges */
	miny = MAX(jc_round(v[minv].y), clip->min_y);
	maxy = MIN(jc_round(v[maxv].y), clip->max_y + 1);
	if (miny >= maxy)
		return;

	jc_build_edges(forward, v, count, params, minv, maxv, 1);
	jc_build_edges(backward, v, count, params, minv, maxv, count - 1);

	/* compare the slopes if the first vertex is shared, otherwise the positions */
	if (forward[0].v1 == backward[0].v1 ? forward[0].dxdy < backward[0].dxdy : forward[0].v1->x < backward[0].v1->x) {
		left = forward;
		right = backward;
	} else {
		left = backward;
		right = forward;
	}

	for (y = miny; y < maxy; ++y) {
		float center = y + 0.5f;
		float startx, stopx;
		poly_extent extent;

		while (center > left->v2->y && center < v[maxv].y)
			++left;
		while (center > right->v2->y && center < v[maxv].y)
			++right;

		startx = left->v1->x + (center - left->v1->y) * left->dxdy;
		stopx = right->v1->x + (center - right->v1->y) * right->dxdy;
		extent.startx = jc_round(startx);
		extent.stopx = jc_round(stopx);

		/* the sides of a crossed quad are exchanged after the crossing */
		if (extent.startx > extent.stopx) {
			int swap = extent.startx;
			extent.startx = extent.stopx;
			extent.stopx = swap;
		}

		extent.startx = MAX(extent.startx, clip->min_x);
		extent.stopx = MIN(extent.stopx, clip->max_x + 1);

		if (extent.startx < extent.stopx) {
			float oox = 1.0f / (stopx - startx);
			for (i = 0; i < params; ++i) {
				float lparam = left->v1->p[i] + (center - left->v1->y) * left->dpdy[i];
				float rparam = right->v1->p[i] + (center - right->v1->y) * right->dpdy[i];
				float dpdx = (rparam - lparam) * oox;
				extent.param[i].start = lparam + (extent.startx + 0.5f - startx) * dpdx;
				extent.param[i].dpdx = dpdx;
			}
			/* render now, because the texture and depth buffers may change at the next DSP command */
			scan(dest, y, &extent, &jc_extra, 0);
		}
	}
}

#define TAITOJC_NUM_TILES 0x80
static UINT8 jc_char_dirty[TAITOJC_NUM_TILES];

static const gfx_layout taitojc_char_layout =
{
	16, 16,
	TAITOJC_NUM_TILES,
	4,
	{ 0, 1, 2, 3 },
	{ 24, 28, 16, 20, 8, 12, 0, 4, 56, 60, 48, 52, 40, 44, 32, 36 },
	{ 0 * 64, 1 * 64, 2 * 64, 3 * 64, 4 * 64, 5 * 64, 6 * 64, 7 * 64, 8 * 64, 9 * 64, 10 * 64, 11 * 64, 12 * 64, 13 * 64, 14 * 64, 15 * 64 },
	16 * 64
};

static void taitojc_tile_info(int tile_index)
{

	UINT32 val = jc.m_tile_ram[tile_index];
	int color = (val >> 22) & 0xff;
	int tile = (val >> 2) & 0x7f;
	SET_TILE_INFO(jc.m_gfx_index, tile, color, 0);
}

READ32_HANDLER(taitojc_tile_r)
{

	return jc.m_tile_ram[offset];
}

READ32_HANDLER(taitojc_char_r)
{

	return jc.m_char_ram[offset];
}

WRITE32_HANDLER(taitojc_tile_w)
{

	COMBINE_DATA(jc.m_tile_ram + offset);
	tilemap_mark_tile_dirty(jc.m_tilemap, offset);
}

WRITE32_HANDLER(taitojc_char_w)
{

	COMBINE_DATA(jc.m_char_ram + offset);
	jc_char_dirty[offset / 32] = 1;
}

static void draw_object(mame_bitmap* bitmap, const rectangle* cliprect, UINT32 w1, UINT32 w2, int scroll_x)
{

	int x, y, width, height, palette;
	int i, j;
	int x1, x2, y1, y2;
	int ix, iy;
	UINT32 address;
	UINT8* v;
	UINT8 color_depth;

	color_depth = (w2 & 0x10000) >> 16;

	address = (w2 & 0x7fff) * 0x20;
	if (w2 & 0x4000)
		address |= 0x40000;

	x = ((w1 >> 0) & 0x3ff);
	if (x & 0x200)
		x |= ~0x1ff;
	x += scroll_x;

	y = ((w1 >> 16) & 0x3ff);
	if (y & 0x200)
		y |= ~0x1ff;

	width = ((w1 >> 10) & 0x3f) * 16;
	height = ((w1 >> 26) & 0x3f) * 16;
	palette = ((w2 >> 22) & 0x7f) << 8;

	v = (UINT8*)&jc.m_vram[address / 4];

	if (width == 0 || height == 0)
		return;

	/*
	 * The objects with this bit are opaque masks, used to hide the left and
	 * right borders of the screen. They have no graphics data in the VRAM.
	 */
	if (w2 & 0x20000) {
		rectangle mask;
		mask.min_x = MAX(x, cliprect->min_x);
		mask.max_x = MIN(x + width - 1, cliprect->max_x);
		mask.min_y = MAX(y, cliprect->min_y);
		mask.max_y = MIN(y + height - 1, cliprect->max_y);
		if (mask.min_x <= mask.max_x && mask.min_y <= mask.max_y)
			fillbitmap(bitmap, get_black_pen(), &mask);
		return;
	}

	if (address >= 0xf8000)
		return;

	x1 = x;
	x2 = x + width;
	y1 = y;
	y2 = y + height;

	if (x1 > cliprect->max_x || x2 < cliprect->min_x || y1 > cliprect->max_y || y2 < cliprect->min_y) {
		return;
	}

	ix = 0;
	iy = 0;

	if (x1 < cliprect->min_x) {
		ix = abs(cliprect->min_x - x1);
		x1 = cliprect->min_x;
	}
	if (x2 > cliprect->max_x + 1) {
		x2 = cliprect->max_x + 1;
	}
	if (y1 < cliprect->min_y) {
		iy = abs(cliprect->min_y - y1);
		y1 = cliprect->min_y;
	}
	if (y2 > cliprect->max_y + 1) {
		y2 = cliprect->max_y + 1;
	}

	if (!color_depth) {
		for (j = y1; j < y2; j++) {
			UINT16* d = JC_BITMAP16(bitmap, j, 0);
			int index = (iy * (width / 2)) + ix / 2;

			for (i = x1; i < x2; i += 2) {
				UINT8 pen = (v[BYTE4_XOR_BE(index)] & 0xf0) >> 4;
				if (pen != 0) {
					d[i] = palette + pen;
				}
				pen = (v[BYTE4_XOR_BE(index)] & 0x0f);
				if (pen != 0) {
					d[i + 1] = palette + pen;
				}
				index++;
			}

			iy++;
		}
	} else {
		for (j = y1; j < y2; j++) {
			UINT16* d = JC_BITMAP16(bitmap, j, 0);
			int index = (iy * width) + ix;

			for (i = x1; i < x2; i++) {
				UINT8 pen = v[BYTE4_XOR_BE(index)];
				if (pen != 0) {
					d[i] = palette + pen;
				}
				index++;
			}

			iy++;
		}
	}
}

static void taitojc_video_postload(void);

VIDEO_START(taitojc)
{
	for (jc.m_gfx_index = 0; jc.m_gfx_index < MAX_GFX_ELEMENTS; jc.m_gfx_index++)
		if (!Machine->gfx[jc.m_gfx_index]) break;
	jc.m_tilemap = tilemap_create(taitojc_tile_info, tilemap_scan_rows, TILEMAP_TRANSPARENT, 16, 16, 64, 64);
	tilemap_set_transparent_pen(jc.m_tilemap, 0);
	jc.m_char_ram = auto_malloc(0x4000);
	jc.m_tile_ram = auto_malloc(0x4000);
	memset(jc.m_char_ram, 0, 0x4000);
	memset(jc.m_tile_ram, 0, 0x4000);
	memset(jc_char_dirty, 1, sizeof(jc_char_dirty));
	Machine->gfx[jc.m_gfx_index] = allocgfx(&taitojc_char_layout);
	Machine->gfx[jc.m_gfx_index]->colortable = Machine->pens;
	Machine->gfx[jc.m_gfx_index]->total_colors = 32768 / 16;
	jc.m_texture = auto_malloc(0x400000);
	memset(jc.m_texture, 0, 0x400000);
	jc.m_framebuffer = auto_bitmap_alloc_depth(512, 400, 16);
	jc.m_zbuffer = auto_bitmap_alloc_depth(512, 400, 16);
	taitojc_clear_frame();

	state_save_register_item_pointer("jc", 0, jc.m_char_ram, 0x4000 / 4);
	state_save_register_item_pointer("jc", 0, jc.m_tile_ram, 0x4000 / 4);
	state_save_register_item_pointer("jc", 0, jc.m_texture, 0x400000 / sizeof(jc.m_texture[0]));
	state_save_register_bitmap("jc", 0, "m_framebuffer", jc.m_framebuffer);
	state_save_register_bitmap("jc", 0, "m_zbuffer", jc.m_zbuffer);
	state_save_register_item("jc_extra", 0, jc_extra.tex_base_x);
	state_save_register_item("jc_extra", 0, jc_extra.tex_base_y);
	state_save_register_item("jc_extra", 0, jc_extra.tex_wrap_x);
	state_save_register_item("jc_extra", 0, jc_extra.tex_wrap_y);
	state_save_register_func_postload(taitojc_video_postload);

	return 0;
}

VIDEO_UPDATE(taitojc)
{

	int i;
	int scroll_x;
	UINT16 start_offs;

	fillbitmap(bitmap, 0, cliprect);

	start_offs = jc.m_objlist[0xfc4 / 4] & 0x2000 ? (0x800 / 4) : (0x400 / 4);

	/*
	 * Horizontal scroll of the objects of the first bank, in 1/16 of pixel.
	 * Side by Side and Densha de GO! set -8 pixels to align the objects to the
	 * 3D view, like the frame of the rear-view mirror. The registers of the other
	 * banks are not used, because they also enable a zoom that is not emulated.
	 */
	scroll_x = start_offs == 0x400 / 4 ? (INT16)(jc.m_objlist[0xd18 / 4] & 0xffff) >> 4 : 0;

	if ((jc.m_objlist[0xfc4 / 4] & 0x0000ffff) != 0x0000 && (jc.m_objlist[0xfc4 / 4] & 0x0000ffff) != 0x2000 && (jc.m_objlist[0xfc4 / 4] & 0x0000ffff) != 0xf000)
		logerror("%08x, unknown object flags", jc.m_objlist[0xfc4 / 4]);

	for (i = start_offs - 2; i >= (start_offs - 0x400 / 4); i -= 2) {
		UINT32 w1 = jc.m_objlist[i + 0];
		UINT32 w2 = jc.m_objlist[i + 1];

		if ((w2 & 0x200000) == 0) {
			draw_object(bitmap, cliprect, w1, w2, scroll_x);
		}
	}

	copybitmap(bitmap, jc.m_framebuffer, 0, 0, 0, 0, cliprect, TRANSPARENCY_PEN, 0);

	for (i = start_offs - 2; i >= (start_offs - 0x400 / 4); i -= 2) {
		UINT32 w1 = jc.m_objlist[i + 0];
		UINT32 w2 = jc.m_objlist[i + 1];

		if ((w2 & 0x200000) != 0) {
			draw_object(bitmap, cliprect, w1, w2, scroll_x);
		}
	}

	{
		int i, dirty = 0;
		for (i = 0; i < TAITOJC_NUM_TILES; i++)
			if (jc_char_dirty[i]) {
				decodechar(Machine->gfx[jc.m_gfx_index], i, (UINT8*)jc.m_char_ram, &taitojc_char_layout);
				jc_char_dirty[i] = 0;
				dirty = 1;
			}
		if (dirty) tilemap_mark_all_tiles_dirty(jc.m_tilemap);
	}
	tilemap_draw(bitmap, cliprect, jc.m_tilemap, 0, 0);

}

static void render_solid_scan(void* dest, INT32 scanline, const poly_extent* extent, const void* extradata, int threadid)
{
	const poly_extra_data* extra = (const poly_extra_data*)extradata;
	mame_bitmap* destmap = (mame_bitmap*)dest;
	float z = extent->param[0].start;
	int color = extent->param[1].start;
	float dz = extent->param[0].dpdx;
	UINT16* fb = JC_BITMAP16(destmap, scanline, 0);
	UINT16* zb;
	int x;

	zb = JC_BITMAP16(extra->zbuffer, scanline, 0);

	for (x = extent->startx; x < extent->stopx; x++) {
		int iz = (int)z & 0xffff;

		if (iz <= zb[x]) {
			fb[x] = color;
			zb[x] = iz;
		}

		z += dz;
	}
}

static void render_shade_scan(void* dest, INT32 scanline, const poly_extent* extent, const void* extradata, int threadid)
{
	const poly_extra_data* extra = (const poly_extra_data*)extradata;
	mame_bitmap* destmap = (mame_bitmap*)dest;
	float z = extent->param[0].start;
	float color = extent->param[1].start;
	float dz = extent->param[0].dpdx;
	float dcolor = extent->param[1].dpdx;
	UINT16* fb = JC_BITMAP16(destmap, scanline, 0);
	UINT16* zb;
	int x;

	zb = JC_BITMAP16(extra->zbuffer, scanline, 0);

	for (x = extent->startx; x < extent->stopx; x++) {
		int ic = (int)color & 0xffff;
		int iz = (int)z & 0xffff;

		if (iz <= zb[x]) {
			fb[x] = ic;
			zb[x] = iz;
		}

		color += dcolor;
		z += dz;
	}
}

static void render_texture_scan(void* dest, INT32 scanline, const poly_extent* extent, const void* extradata, int threadid)
{
	const poly_extra_data* extra = (const poly_extra_data*)extradata;
	mame_bitmap* destmap = (mame_bitmap*)dest;
	float z = extent->param[0].start;
	float u = extent->param[1].start;
	float v = extent->param[2].start;
	float color = extent->param[3].start;
	float dz = extent->param[0].dpdx;
	float du = extent->param[1].dpdx;
	float dv = extent->param[2].dpdx;
	float dcolor = extent->param[3].dpdx;
	UINT16* fb = JC_BITMAP16(destmap, scanline, 0);
	UINT16* zb = JC_BITMAP16(extra->zbuffer, scanline, 0);
	int tex_wrap_x = extra->tex_wrap_x;
	int tex_wrap_y = extra->tex_wrap_y;
	int tex_mask_x = (0x08 << tex_wrap_x) - 1;
	int tex_mask_y = (0x08 << tex_wrap_y) - 1;
	int tex_base_x = extra->tex_base_x;
	int tex_base_y = extra->tex_base_y;
	int x;

	for (x = extent->startx; x < extent->stopx; x++) {
		int iu, iv;
		UINT8 texel;
		int palette = ((int)color & 0x7f) << 8;
		int iz = (int)z & 0xffff;

		if (!tex_wrap_x) {
			iu = ((int)u >> 4) & 0x7ff;
		} else {
			iu = (tex_base_x + (((int)u >> 4) & tex_mask_x)) & 0x7ff;
		}

		if (!tex_wrap_y) {
			iv = ((int)v >> 4) & 0x7ff;
		} else {
			iv = (tex_base_y + (((int)v >> 4) & tex_mask_y)) & 0x7ff;
		}

		texel = extra->texture[(iv * 2048) + iu];

		if (iz <= zb[x] && texel != 0) {
			fb[x] = palette | texel;
			zb[x] = iz;
		}

		u += du;
		v += dv;
		color += dcolor;
		z += dz;
	}
}

void taitojc_render_polygons(UINT16* polygon_fifo, int length)
{
	/* Solid polygons also need a valid depth buffer before any texture command. */
	jc_extra.zbuffer = jc.m_zbuffer;
	jc_extra.texture = jc.m_texture;

	jc_vertex vert[4];
	int i;
	int ptr;

	ptr = 0;
	while (ptr < length) {
		UINT16 cmd = polygon_fifo[ptr++];

		switch (cmd & 0x7) {
		case 0x01 :
		{
			/* gouraud shaded triangle, used by Landing Gear */
			for (i = 0; i < 3; ++i) {
				vert[i].p[1] = polygon_fifo[ptr++];
				vert[i].y = (INT16)(polygon_fifo[ptr++]);
				vert[i].x = (INT16)(polygon_fifo[ptr++]);
				vert[i].p[0] = (UINT16)(polygon_fifo[ptr++]);
			}

			if (vert[0].p[0] < 0x8000 && vert[1].p[0] < 0x8000 && vert[2].p[0] < 0x8000) {
				if (vert[0].p[1] == vert[1].p[1] && vert[1].p[1] == vert[2].p[1])
					jc_render_polygon(jc.m_framebuffer, &Machine->visible_area, render_solid_scan, 2, vert, 3);
				else
					jc_render_polygon(jc.m_framebuffer, &Machine->visible_area, render_shade_scan, 2, vert, 3);
			}
			break;
		}
		case 0x03 :
		{

			poly_extra_data* extra = (poly_extra_data*)&jc_extra;
			UINT16 texbase;

			texbase = polygon_fifo[ptr++];

			extra->zbuffer = jc.m_zbuffer;
			extra->texture = jc.m_texture;
			extra->tex_base_x = ((texbase >> 0) & 0xff) << 4;
			extra->tex_base_y = ((texbase >> 8) & 0xff) << 4;

			extra->tex_wrap_x = (cmd >> 6) & 3;
			extra->tex_wrap_y = (cmd >> 4) & 3;

			for (i = 0; i < 3; i++) {
				vert[i].p[3] = polygon_fifo[ptr++] + 0.5; /* palette */
				vert[i].p[2] = (INT16)(polygon_fifo[ptr++]);
				vert[i].p[1] = (INT16)(polygon_fifo[ptr++]);
				vert[i].y = (INT16)(polygon_fifo[ptr++]);
				vert[i].x = (INT16)(polygon_fifo[ptr++]);
				vert[i].p[0] = (UINT16)(polygon_fifo[ptr++]);
			}

			if (vert[0].p[0] < 0x8000 && vert[1].p[0] < 0x8000 && vert[2].p[0] < 0x8000) {
				jc_render_polygon(jc.m_framebuffer, &Machine->visible_area, render_texture_scan, 4, vert, 3);
			}
			break;
		}
		case 0x04 :
		{

			for (i = 0; i < 4; i++) {
				vert[i].p[1] = polygon_fifo[ptr++];
				vert[i].y = (INT16)(polygon_fifo[ptr++]);
				vert[i].x = (INT16)(polygon_fifo[ptr++]);
				vert[i].p[0] = (UINT16)(polygon_fifo[ptr++]);
			}

			if (vert[0].p[0] < 0x8000 && vert[1].p[0] < 0x8000 && vert[2].p[0] < 0x8000 && vert[3].p[0] < 0x8000) {
				if (vert[0].p[1] == vert[1].p[1] &&
					vert[1].p[1] == vert[2].p[1] &&
					vert[2].p[1] == vert[3].p[1]) {

					jc_render_polygon(jc.m_framebuffer, &Machine->visible_area, render_solid_scan, 2, vert, 4);
				} else {
					jc_render_polygon(jc.m_framebuffer, &Machine->visible_area, render_shade_scan, 2, vert, 4);
				}
			}
			break;
		}
		case 0x06 :
		{

			poly_extra_data* extra = (poly_extra_data*)&jc_extra;
			UINT16 texbase;

			texbase = polygon_fifo[ptr++];

			extra->zbuffer = jc.m_zbuffer;
			extra->texture = jc.m_texture;
			extra->tex_base_x = ((texbase >> 0) & 0xff) << 4;
			extra->tex_base_y = ((texbase >> 8) & 0xff) << 4;

			extra->tex_wrap_x = (cmd >> 6) & 3;
			extra->tex_wrap_y = (cmd >> 4) & 3;

			for (i = 0; i < 4; i++) {
				vert[i].p[3] = polygon_fifo[ptr++] + 0.5; /* palette */
				vert[i].p[2] = (INT16)(polygon_fifo[ptr++]);
				vert[i].p[1] = (INT16)(polygon_fifo[ptr++]);
				vert[i].y = (INT16)(polygon_fifo[ptr++]);
				vert[i].x = (INT16)(polygon_fifo[ptr++]);
				vert[i].p[0] = (UINT16)(polygon_fifo[ptr++]);
			}

			if (vert[0].p[0] < 0xc000 && vert[1].p[0] < 0xc000 && vert[2].p[0] < 0xc000 && vert[3].p[0] < 0xc000) {
				jc_render_polygon(jc.m_framebuffer, &Machine->visible_area, render_texture_scan, 4, vert, 4);
			}
			break;
		}
		case 0x00 :
		{
			ptr += 6;
			break;
		}
		default :
		{

		}
		}
	}

}

void taitojc_clear_frame(void)
{

	rectangle cliprect;

	cliprect.min_x = 0;
	cliprect.min_y = 0;
	cliprect.max_x = 512 - 1;
	cliprect.max_y = 400 - 1;

	fillbitmap(jc.m_framebuffer, 0, &cliprect);
	fillbitmap(jc.m_zbuffer, 0xffff, &cliprect);
}

/**
 * Draw again everything after loading a state
 */
static void taitojc_video_postload(void)
{
	memset(jc_char_dirty, 1, sizeof(jc_char_dirty));
}

