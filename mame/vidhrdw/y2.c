// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen, R. Belmont, David Haywood, Andrea Mazzoleni
/*
 * SI Electronics System Board Y2 (2009).
 */

/*
 * Differences from MAME:
 *
 * Triangles use polylgcy custom extents and its scanline worker threads.
 * Palettes are captured in polygon data; textures are sampled from RAM.
 * Feedback draws wait for queued work and execute in scanline order.
 * The triangles of a list render in the background after its end, in the
 * OSD async thread (POLYFLAG_ASYNC and y2_poly_fence), while the status
 * and the interrupt still say at once that the list is done. The games
 * touch the buffers and the textures of a list only after the frame is
 * shown, and the DMA and the movie decoder don't write them meanwhile, so
 * the driver waits for the rendering (y2_poly_flush) only at the video
 * update, at the start of the next geometry and render lists, at a change
 * of the render target, at the feedback draws and at reset.
 * Unfiltered textured triangles on an RGB565 target with a 16-bit or no
 * depth buffer (nearly all the pixels of KOF 2002 UM) use a specialized
 * span with plane equations set up once per triangle, as FBNeo does with
 * RenderSpanFast; its rounding differs slightly from render_span.
 */
#include "driver.h"
#include "includes/y2.h"
#include "vidhrdw/polylgcy.h"
#include <math.h>
#define ARGB(a, r, g, b) (((UINT32)(a) << 24) | ((UINT32)(r) << 16) | ((UINT32)(g) << 8) | (b))
#define PIXEL_LANES 8
#define COORD_LIMIT 524288.0f
static UINT16 TEXTURE_MORTON[64];
typedef struct y2_plane
{
	float dx, dy, base;
} y2_plane;
static poly_manager *y2_poly;
static poly_extent *y2_extents;
typedef struct y2_polygon
{
	y2_vertex a, b, c;
	float area;
	UINT32 control;
	UINT32 color;
	int textured;
	int perspective;
	int constant_color;

	UINT32 fb;
	UINT32 db;
	unsigned stride;
	unsigned mode;
	int linear;
	int depth_enabled;
	int depth_wide;

	UINT32 texbase;
	UINT32 palette;
	unsigned tw, th;
	float ftw, fth;								/* tw and th as floats, for render_span_fast */
	unsigned texmode;
	unsigned pmode;
	unsigned bits;
	int clamp_u, clamp_v;
	int power2_u, power2_v;
	int swizzled;
	int complete_tiles;
	int alpha_weighted;
	int decoded_palette;
	const UINT32 *pixels;
	int filter;

	/* render_span_fast: at the pixel (x, y) an attribute is base + dx * x + dy * y */
	y2_plane plane_z, plane_u, plane_v;			/* u and v scaled by the texture size */
	y2_plane plane_uz, plane_vz;				/* the same multiplied by z, for perspective */
	y2_plane plane_color[4];					/* B, G, R, A of Gouraud shading */
	UINT32 palette_copy[256];
} y2_polygon;

static int positive_depths(const float *z)
{
	for (unsigned n = 0; n < PIXEL_LANES; ++n)
		if (z[n] <= 0)
			return 0;
	return 1;
}
static unsigned blend_factor(UINT32 src, UINT32 dst, unsigned which, unsigned shift)
{
	switch (which)
	{
	case 0: return 0;
	case 1: return 255;
	case 2: return (dst >> shift) & 255;
	case 3: return 255 - ((dst >> shift) & 255);
	case 4: return src >> 24;
	case 5: return 255 - (src >> 24);
	case 6: return dst >> 24;
	default: return 255 - (dst >> 24);
	}
}
UINT32 y2_pixel_read(UINT32 address, unsigned mode)
{
	if (address >= Y2_RAM_SIZE)
	{
		return 0;
	}
	const UINT32 p = y2_ram[address / 4] >> ((mode == 3) ? 0 : ((address & 2) * 8));
	switch (mode)
	{
	case 0: return ARGB(BIT(p, 15) ? 255 : 0, pal5bit(p >> 10), pal5bit(p >> 5), pal5bit(p));
	case 1: return ARGB(255, pal5bit(p >> 11), pal6bit(p >> 5), pal5bit(p));
	case 2: return ARGB(pal4bit(p >> 12), pal4bit(p >> 8), pal4bit(p >> 4), pal4bit(p));
	default: return p;
	}
}

UINT32 y2_pack_pixel(UINT32 color, unsigned mode)
{
	switch (mode)
	{
	case 0: return ((color >> 16) & 0x8000) | ((color >> 9) & 0x7c00) | ((color >> 6) & 0x3e0) | ((color >> 3) & 0x1f);
	case 1: return ((color >> 8) & 0xf800) | ((color >> 5) & 0x7e0) | ((color >> 3) & 0x1f);
	case 2: return ((color >> 16) & 0xf000) | ((color >> 12) & 0xf00) | ((color >> 8) & 0xf0) | ((color >> 4) & 0xf);
	default: return color;
	}
}

void y2_pixel_write(UINT32 address, unsigned mode, UINT32 color)
{
	if (address >= Y2_RAM_SIZE)
	{
		return;
	}
	const unsigned shift = (mode == 3) ? 0 : ((address & 2) * 8);
	const UINT32 mask = (mode == 3) ? ~0U : (0xffffU << shift);
	y2_ram[address / 4] = (y2_ram[address / 4] & ~mask) | (y2_pack_pixel(color, mode) << shift);
}

UINT32 y2_buffer_offset(unsigned x, unsigned y, unsigned width, int linear)
{
	return linear ? (y * width + x) : (((y / 8) * (width / 8) + x / 8) * 64 + (y & 7) * 8 + (x & 7));
}

UINT32 y2_texture_offset(unsigned x, unsigned y, unsigned width, unsigned height)
{
	const unsigned tx = x & ~63U;
	const unsigned ty = y & ~63U;
	const unsigned w = MIN(64U, width - tx);
	const unsigned h = MIN(64U, height - ty);
	UINT32 index = ty * width + tx * h;
	x &= 63;
	y &= 63;
	if (w == 64 && h == 64)
	{
		index += TEXTURE_MORTON[x] | (TEXTURE_MORTON[y] << 1);
	}
	else
	{
		unsigned ox = 0, oy = 0;
		for (int bit = 5; bit >= 0; --bit)
		{
			const unsigned size = 1U << bit;
			const unsigned q = BIT(x, bit) | (BIT(y, bit) << 1);
			for (unsigned n = 0; n < q; ++n)
			{
				const unsigned xx = ox + (n & 1) * size;
				const unsigned yy = oy + (n >> 1) * size;
				index += ((xx < w) ? MIN(size, w - xx) : 0) * ((yy < h) ? MIN(size, h - yy) : 0);
			}
			ox += (q & 1) * size;
			oy += (q >> 1) * size;
		}
	}
	return index;
}

UINT32 y2_depth_encode(float z, int wide)
{
	const UINT32 value = f2u(MAX(0.0f, z));
	return wide ? value : (value >> 16);
}

UINT32 y2_depth_read(UINT32 base, int wide, UINT32 index)
{
	const UINT32 address = base + index * (wide ? 4 : 2);
	if (address >= Y2_RAM_SIZE)
	{
		return 0;
	}
	return wide ? y2_ram[address / 4] : ((y2_ram[address / 4] >> ((address & 2) * 8)) & 0xffff);
}

void y2_depth_write(UINT32 base, int wide, UINT32 index, UINT32 value)
{
	const UINT32 address = base + index * (wide ? 4 : 2);
	if (address >= Y2_RAM_SIZE)
	{
		return;
	}
	const unsigned shift = wide ? 0 : ((address & 2) * 8);
	const UINT32 mask = wide ? ~0U : (0xffffU << shift);
	y2_ram[address / 4] = (y2_ram[address / 4] & ~mask) | (value << shift);
}

static float edge(const y2_vertex p, y2_vertex q, float x, float y)
{
	return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
}

static unsigned coord(int i, unsigned size, int clamp, int power2)
{
	/* inside the texture, wrap and clamp change nothing (no division) */
	if ((unsigned)i < size)
	{
		return i;
	}
	if (clamp)
	{
		return CLAMP(i, 0, (int)(size) - 1);
	}
	if (power2)
	{
		return (unsigned)(i) & (size - 1);
	}
	const int remainder = i % (int)(size);
	return (remainder < 0) ? (remainder + (int)(size)) : remainder;
}

static int floor_int(float value)
{
	const int truncated = (int)(value);
	if (value >= 0)
	{
		return truncated;
	}
	return (value < (float)(truncated)) ? (truncated - 1) : truncated;
}

static float bound_coord(float value)
{
	if (fabs(value) <= COORD_LIMIT)
	{
		return value;
	}
	return (value > 0) ? COORD_LIMIT : -COORD_LIMIT;
}

static UINT32 fetch(const y2_polygon *poly, unsigned x, unsigned y)
{
	UINT32 index = y * poly->tw + x;
	if (poly->swizzled)
	{
		index = poly->complete_tiles
			? (y & ~63U) * poly->tw + ((x & ~63U) << 6) + TEXTURE_MORTON[x & 63] + (TEXTURE_MORTON[y & 63] << 1)
			: y2_texture_offset(x, y, poly->tw, poly->th);
	}
	if (poly->texmode >= 4)
	{
		return y2_pixel_read(poly->texbase + index * ((poly->texmode == 7) ? 4 : 2), poly->texmode - 4);
	}
	const UINT32 address = poly->texbase + index * poly->bits / 8;
	if (address >= Y2_RAM_SIZE)
	{
		return 0;
	}

	const UINT8 packed = ((const UINT8 *)y2_ram)[BYTE4_XOR_LE(address)];
	const UINT32 entry = (poly->bits == 4) ? ((packed >> ((index & 1) * 4)) & 15) : packed;
	return poly->decoded_palette ? poly->palette_copy[entry] : y2_pixel_read(poly->palette + entry * ((poly->pmode == 3) ? 4 : 2), poly->pmode);
}

static UINT32 texel(const y2_polygon *poly, float u, float v)
{
	const unsigned tw = poly->tw;
	const unsigned th = poly->th;
	if (!poly->filter)
	{
		return fetch(poly, coord(floor_int(u * tw), tw, poly->clamp_u, poly->power2_u), coord(floor_int(v * th), th, poly->clamp_v, poly->power2_v));
	}
	else
	{
		const float uu = u * tw - 0.5f, vv = v * th - 0.5f;
		const int x = floor_int(uu), y = floor_int(vv);
		const float fx = uu - x, fy = vv - y;
		const unsigned tx0 = coord(x, tw, poly->clamp_u, poly->power2_u), tx1 = coord(x + 1, tw, poly->clamp_u, poly->power2_u);
		const unsigned ty0 = coord(y, th, poly->clamp_v, poly->power2_v), ty1 = coord(y + 1, th, poly->clamp_v, poly->power2_v);
		UINT32 p[4];
		if (poly->pixels != 0)
		{
			p[0] = poly->pixels[ty0 * tw + tx0];
			p[1] = poly->pixels[ty0 * tw + tx1];
			p[2] = poly->pixels[ty1 * tw + tx0];
			p[3] = poly->pixels[ty1 * tw + tx1];
		}
		else
		{
			p[0] = fetch(poly, tx0, ty0);
			p[1] = fetch(poly, tx1, ty0);
			p[2] = fetch(poly, tx0, ty1);
			p[3] = fetch(poly, tx1, ty1);
		}

		if (poly->alpha_weighted)
		{
			const unsigned a0 = p[0] >> 24, a1 = p[1] >> 24, a2 = p[2] >> 24, a3 = p[3] >> 24;
			if (!(a0 | a1 | a2 | a3))
			{
				return 0;
			}

			if (a0 != a1 || a0 != a2 || a0 != a3)
			{
				const float top_alpha = a0 * (1 - fx) + a1 * fx;
				const float bottom_alpha = a2 * (1 - fx) + a3 * fx;
				const float alpha = top_alpha * (1 - fy) + bottom_alpha * fy;
				if (alpha <= 0)
				{
					return 0;
				}
				UINT32 result = ((unsigned)(CLAMP((int)(alpha + 0.5f), 0, 255))) << 24;
				for (unsigned shift = 0; shift < 24; shift += 8)
				{
					const float top = ((p[0] >> shift) & 255) * a0 * (1 - fx) + ((p[1] >> shift) & 255) * a1 * fx;
					const float bottom = ((p[2] >> shift) & 255) * a2 * (1 - fx) + ((p[3] >> shift) & 255) * a3 * fx;
					const float color = (top * (1 - fy) + bottom * fy) / alpha;
					result |= ((unsigned)(CLAMP((int)(color + 0.5f), 0, 255))) << shift;
				}
				return result;
			}
		}
		UINT32 result = 0;
		for (unsigned shift = 0; shift < 32; shift += 8)
		{
			const float top = ((p[0] >> shift) & 255) * (1 - fx) + ((p[1] >> shift) & 255) * fx;
			const float bottom = ((p[2] >> shift) & 255) * (1 - fx) + ((p[3] >> shift) & 255) * fx;
			result |= ((unsigned)(CLAMP(((int)(top * (1 - fy) + bottom * fy + 0.5f)), 0, 255))) << shift;
		}
		return result;
	}
}

static void render_span(void *dest, INT32 scanline, const poly_extent *extent, const void *extra, int threadid)
{
	const y2_polygon *poly = extra;
	const y2_vertex a = poly->a;
	const y2_vertex b = poly->b;
	const y2_vertex c = poly->c;
	const float area = poly->area;
	const UINT32 control = poly->control;
	const int y = scanline;
	const int row_max = extent->stopx - 1;

	for (int packet_x = extent->startx; packet_x <= row_max; packet_x += PIXEL_LANES)
	{
		float ea[PIXEL_LANES], eb[PIXEL_LANES], ec[PIXEL_LANES], weights_a[PIXEL_LANES], weights_b[PIXEL_LANES], weights_c[PIXEL_LANES];
		for (unsigned lane = 0; lane < PIXEL_LANES; lane++)
		{
			const float x = (float)(packet_x + lane) + 0.5f;
			ea[lane] = edge(b, c, x, y + 0.5f);
			eb[lane] = edge(c, a, x, y + 0.5f);
			ec[lane] = edge(a, b, x, y + 0.5f);
		}
		const unsigned covered = (1U << MIN((int)(PIXEL_LANES), row_max - packet_x + 1)) - 1;
		for (unsigned lane = 0; lane < PIXEL_LANES; lane++)
		{
			weights_a[lane] = ea[lane] / area;
			weights_b[lane] = eb[lane] / area;
			weights_c[lane] = ec[lane] / area;
		}
		float interpolated_z[PIXEL_LANES], interpolated_u[PIXEL_LANES], interpolated_v[PIXEL_LANES];
		for (unsigned lane = 0; lane < PIXEL_LANES; lane++)
		{
			interpolated_z[lane] = weights_a[lane] * a.z + weights_b[lane] * b.z + weights_c[lane] * c.z;
		}
		const int perspective_packet = poly->textured && poly->perspective
					       && positive_depths(interpolated_z);
		if (perspective_packet)
		{
			for (unsigned lane = 0; lane < PIXEL_LANES; lane++)
			{
				interpolated_u[lane] = (weights_a[lane] * a.u * a.z + weights_b[lane] * b.u * b.z + weights_c[lane] * c.u * c.z) / interpolated_z[lane];
				interpolated_v[lane] = (weights_a[lane] * a.v * a.z + weights_b[lane] * b.v * b.z + weights_c[lane] * c.v * c.z) / interpolated_z[lane];
			}
		}
		else
		{
			for (unsigned lane = 0; lane < PIXEL_LANES; lane++)
			{
				interpolated_u[lane] = weights_a[lane] * a.u + weights_b[lane] * b.u + weights_c[lane] * c.u;
				interpolated_v[lane] = weights_a[lane] * a.v + weights_b[lane] * b.v + weights_c[lane] * c.v;
			}
		}
		for (unsigned lane = 0; lane < PIXEL_LANES; lane++)
		{
			if (!BIT(covered, lane))
			{
				continue;
			}
			const int x = packet_x + lane;
			const float wa = weights_a[lane], wb = weights_b[lane], wc = weights_c[lane];
			const UINT32 index = y2_buffer_offset(x, y, poly->stride, poly->linear);
			UINT32 z = 0;
			if (poly->depth_enabled)
			{
				z = y2_depth_encode(interpolated_z[lane], poly->depth_wide);
				const UINT32 oldz = y2_depth_read(poly->db, poly->depth_wide, index);
				const unsigned result = (z < oldz) ? 1 : (z == oldz) ? 2 : 4;
				if (!(((control >> 12) & 7) & result))
				{
					continue;
				}
			}

			float u = interpolated_u[lane], v = interpolated_v[lane];
			if (poly->textured && poly->perspective && !perspective_packet)
			{
				const float rhw = interpolated_z[lane];
				if (rhw > 0)
				{
					u = (wa * a.u * a.z + wb * b.u * b.z + wc * c.u * c.z) / rhw;
					v = (wa * a.v * a.z + wb * b.v * b.z + wc * c.v * c.z) / rhw;
				}
			}
			const UINT32 tex = poly->textured ? texel(poly, bound_coord(u), bound_coord(v)) : poly->color;

			if (poly->textured && ((control >> 16) & 7) == 1 && !BIT(control, 19) && !(tex >> 24))
			{
				continue;
			}
			if (poly->depth_enabled && BIT(control, 15))
			{
				y2_depth_write(poly->db, poly->depth_wide, index, z);
			}
			if (!BIT(control, 11))
			{
				continue;
			}
			UINT32 src = 0;

			if (poly->constant_color && fabs(wa + wb + wc - 1.0f) < (1.0f / 1024.0f))
			{
				if (a.color == 0xffffffff)
				{
					src = tex;
				}
				else
				{
					for (unsigned shift = 0; shift < 32; shift += 8)
					{
						src |= (((a.color >> shift) & 255) * ((tex >> shift) & 255) / 255) << shift;
					}
				}
			}
			else
			{
				for (unsigned shift = 0; shift < 32; shift += 8)
				{
					const unsigned col = CLAMP(((int)(wa * ((a.color >> shift) & 255) + wb * ((b.color >> shift) & 255) + wc * ((c.color >> shift) & 255) + 0.5f)), 0, 255);
					src |= (col * ((tex >> shift) & 255) / 255) << shift;
				}
			}
			const UINT32 address = poly->fb + index * ((poly->mode == 3) ? 4 : 2);

			if ((control & 0x3f) == 8 || ((control & 0x3f) == 0x25 && (src >> 24) == 255))
			{
				y2_pixel_write(address, poly->mode, (((control >> 6) & 3) == 3) ? 0xff000000 : (src | 0xff000000));
				continue;
			}

			if (!(src >> 24) && ((control & 0x3f) == 0x25 || (control & 0x3f) == 0x21))
			{
				static const UINT32 ALPHA_MASK[] = {
					0x8000, 0, 0xf000, 0xff000000
				};
				if (poly->mode != 1 && address < Y2_RAM_SIZE)
				{
					y2_ram[address / 4] |= ALPHA_MASK[poly->mode] << ((poly->mode == 3) ? 0 : ((address & 2) * 8));
				}
				continue;
			}
			const UINT32 dst = y2_pixel_read(address, poly->mode);

			UINT32 color = 0xff000000;
			for (unsigned shift = 0; shift < 24; shift += 8)
			{
				const int s = ((src >> shift) & 255) * blend_factor(src, dst, (control >> 3) & 7, shift);
				const int d = ((dst >> shift) & 255) * blend_factor(src, dst, control & 7, shift);

				const int value = (((control >> 6) & 3) == 3) ? (d - s) : (d + s);
				color |= ((UINT32)(CLAMP((value + 127) / 255, 0, 255))) << shift;
			}
			y2_pixel_write(address, poly->mode, color);
		}
	}
}

/**
 * The plane of an attribute with values pa, pb, pc at the vertices, for pixel centers
 */
static void plane_setup(y2_plane *plane, const y2_polygon *poly, double pa, double pb, double pc)
{
	const y2_vertex *a = &poly->a, *b = &poly->b, *c = &poly->c;
	const double dx = (-(c->y - b->y) * pa - (a->y - c->y) * pb - (b->y - a->y) * pc) / poly->area;
	const double dy = ((c->x - b->x) * pa + (a->x - c->x) * pb + (b->x - a->x) * pc) / poly->area;
	plane->dx = dx;
	plane->dy = dy;
	plane->base = pa + dx * (0.5 - a->x) + dy * (0.5 - a->y);
}

/**
 * Texel of an unfiltered texture at scaled coordinates (kind 4/8: decoded palette, 16: 16-bit pixels)
 */
static inline UINT32 fast_texel(const y2_polygon *poly, float u, float v, const int kind)
{
	/* the scaled bound of bound_coord, so the integer conversion stays defined */
	const float limit = 1073741824.0f;
	unsigned x, y;
	UINT32 index, address;
	/* inside the texture the truncation is the floor, and nothing wraps */
	/* (tw and th are exact as floats, so x < tw and y < th) */
	if (u >= 0 && u < poly->ftw && v >= 0 && v < poly->fth)
	{
		x = (unsigned)u;
		y = (unsigned)v;
	}
	else
	{
		u = (fabs(u) <= limit) ? u : (u > 0) ? limit : -limit;
		v = (fabs(v) <= limit) ? v : (v > 0) ? limit : -limit;
		x = coord(floor_int(u), poly->tw, poly->clamp_u, poly->power2_u);
		y = coord(floor_int(v), poly->th, poly->clamp_v, poly->power2_v);
	}
	index = y * poly->tw + x;
	if (poly->swizzled)
	{
		index = poly->complete_tiles
			? (y & ~63U) * poly->tw + ((x & ~63U) << 6) + TEXTURE_MORTON[x & 63] + (TEXTURE_MORTON[y & 63] << 1)
			: y2_texture_offset(x, y, poly->tw, poly->th);
	}
	if (kind == 16)
	{
		UINT32 p;
		address = poly->texbase + index * 2;
		if (address >= Y2_RAM_SIZE)
			return 0;
		p = y2_ram[address / 4] >> ((address & 2) * 8);
		switch (poly->texmode)
		{
		case 4: return ARGB(BIT(p, 15) ? 255 : 0, pal5bit(p >> 10), pal5bit(p >> 5), pal5bit(p));
		case 5: return ARGB(255, pal5bit(p >> 11), pal6bit(p >> 5), pal5bit(p));
		default: return ARGB(pal4bit(p >> 12), pal4bit(p >> 8), pal4bit(p >> 4), pal4bit(p));
		}
	}
	address = poly->texbase + index * kind / 8;
	if (address >= Y2_RAM_SIZE)
		return 0;
	{
		const UINT8 packed = ((const UINT8 *)y2_ram)[BYTE4_XOR_LE(address)];
		return poly->palette_copy[(kind == 4) ? ((packed >> ((index & 1) * 4)) & 15) : packed];
	}
}

/**
 * render_span for the common case (see y2_fast_span): the attributes come
 * from their planes, so each pixel costs a multiply-add per attribute and,
 * with perspective, one division; the choices that do not depend on the
 * pixel are made once. kind, depth and perspective are constants in each
 * instance.
 */
static inline void render_span_fast(INT32 scanline, const poly_extent *extent, const y2_polygon *poly, const int kind, const int depth, const int perspective)
{
	const UINT32 control = poly->control;
	const int y = scanline;
	const float fy = (float)y;
	const unsigned depth_func = (control >> 12) & 7;
	const int depth_write = depth && BIT(control, 15);
	const int color_write = BIT(control, 11);
	const int cutout = ((control >> 16) & 7) == 1 && !BIT(control, 19);
	const unsigned blend = control & 0x3f;
	const int subtract = ((control >> 6) & 3) == 3;
	const unsigned src_factor = (control >> 3) & 7, dst_factor = control & 7;
	/* the factors that only depend on the alphas are the same for the three channels */
	const int alpha_factors = (src_factor < 2 || src_factor >= 4) && (dst_factor < 2 || dst_factor >= 4);
	const int gouraud = !poly->constant_color;
	const int white = poly->a.color == 0xffffffff;
	const UINT32 row = poly->linear ? y * poly->stride : (y / 8) * (poly->stride / 8) * 64 + (y & 7) * 8;
	const float z0 = poly->plane_z.base + poly->plane_z.dy * fy, dz = poly->plane_z.dx;
	/* a depth changing along the span needs a division per pixel, one only */
	/* along y one per span, and a constant one none (the same as affine) */
	const int divide = perspective && dz != 0;
	const int span_divide = perspective && dz == 0 && poly->plane_z.dy != 0 && z0 > 0;
	const float r0 = span_divide ? 1.0f / z0 : 0;
	const float u0 = poly->plane_u.base + poly->plane_u.dy * fy, du = poly->plane_u.dx;
	const float v0 = poly->plane_v.base + poly->plane_v.dy * fy, dv = poly->plane_v.dx;
	const float uz0 = poly->plane_uz.base + poly->plane_uz.dy * fy, duz = poly->plane_uz.dx;
	const float vz0 = poly->plane_vz.base + poly->plane_vz.dy * fy, dvz = poly->plane_vz.dx;
	float c0[4], dc[4];
	int x;

	if (gouraud)
		for (x = 0; x < 4; ++x)
		{
			c0[x] = poly->plane_color[x].base + poly->plane_color[x].dy * fy + 0.5f;
			dc[x] = poly->plane_color[x].dx;
		}

	for (x = extent->startx; x < extent->stopx; ++x)
	{
		const float fx = (float)x;
		const float iz = z0 + dz * fx;
		const UINT32 index = poly->linear ? (row + x) : (row + (x / 8) * 64 + (x & 7));
		UINT32 z = 0, depth_address = 0, tex, src, address, dst, color;
		float u, v;

		if (depth)
		{
			UINT32 oldz;
			z = f2u(MAX(0.0f, iz)) >> 16;
			depth_address = poly->db + index * 2;
			oldz = (depth_address < Y2_RAM_SIZE) ? (y2_ram[depth_address / 4] >> ((depth_address & 2) * 8)) & 0xffff : 0;
			if (!(depth_func & ((z < oldz) ? 1 : (z == oldz) ? 2 : 4)))
				continue;
		}

		if (divide && iz > 0)
		{
			const float r = 1.0f / iz;
			u = (uz0 + duz * fx) * r;
			v = (vz0 + dvz * fx) * r;
		}
		else if (span_divide)
		{
			u = (uz0 + duz * fx) * r0;
			v = (vz0 + dvz * fx) * r0;
		}
		else
		{
			u = u0 + du * fx;
			v = v0 + dv * fx;
		}
		tex = fast_texel(poly, u, v, kind);

		/* opaque textured draws keep cutout texels (KOF's paletted font) */
		if (cutout && !(tex >> 24))
			continue;
		if (depth_write && depth_address < Y2_RAM_SIZE)
		{
			const unsigned shift = (depth_address & 2) * 8;
			y2_ram[depth_address / 4] = (y2_ram[depth_address / 4] & ~(0xffffU << shift)) | (z << shift);
		}
		if (!color_write)
			continue;

		if (!gouraud)
		{
			if (white)
				src = tex;
			else
			{
				unsigned shift;
				src = 0;
				for (shift = 0; shift < 32; shift += 8)
					src |= (((poly->a.color >> shift) & 255) * ((tex >> shift) & 255) / 255) << shift;
			}
		}
		else
		{
			unsigned n;
			src = 0;
			for (n = 0; n < 4; ++n)
			{
				const unsigned col = CLAMP((int)(c0[n] + dc[n] * fx), 0, 255);
				src |= (col * ((tex >> (n * 8)) & 255) / 255) << (n * 8);
			}
		}

		address = poly->fb + index * 2;
		if (address >= Y2_RAM_SIZE)
			continue;

		/* SRC=1,DST=0 and opaque source-over pixels do not read the destination */
		if (blend == 8 || (blend == 0x25 && (src >> 24) == 255))
		{
			color = subtract ? 0xff000000 : src;
		}
		else
		{
			/* RGB565 has no alpha bit to update */
			if (!(src >> 24) && (blend == 0x25 || blend == 0x21))
				continue;
			dst = y2_ram[address / 4] >> ((address & 2) * 8);
			dst = ARGB(255, pal5bit(dst >> 11), pal6bit(dst >> 5), pal5bit(dst));
			color = 0;
			if (alpha_factors)
			{
				const int sf = blend_factor(src, dst, src_factor, 0), df = blend_factor(src, dst, dst_factor, 0);
				unsigned shift;
				for (shift = 0; shift < 24; shift += 8)
				{
					const int s = ((src >> shift) & 255) * sf, d = ((dst >> shift) & 255) * df;
					color |= ((UINT32)CLAMP(((subtract ? d - s : d + s) + 127) / 255, 0, 255)) << shift;
				}
			}
			else
			{
				unsigned shift;
				for (shift = 0; shift < 24; shift += 8)
				{
					const int s = ((src >> shift) & 255) * blend_factor(src, dst, src_factor, shift);
					const int d = ((dst >> shift) & 255) * blend_factor(src, dst, dst_factor, shift);
					color |= ((UINT32)CLAMP(((subtract ? d - s : d + s) + 127) / 255, 0, 255)) << shift;
				}
			}
		}
		{
			const unsigned shift = (address & 2) * 8;
			const UINT32 packed = ((color >> 8) & 0xf800) | ((color >> 5) & 0x7e0) | ((color >> 3) & 0x1f);
			y2_ram[address / 4] = (y2_ram[address / 4] & ~(0xffffU << shift)) | (packed << shift);
		}
	}
}

#define Y2_FAST_SPAN(kind, depth, perspective) \
	static void render_span_fast_##kind##_##depth##_##perspective(void *dest, INT32 scanline, const poly_extent *extent, const void *extra, int threadid) \
	{ \
		render_span_fast(scanline, extent, extra, kind, depth, perspective); \
	}
Y2_FAST_SPAN(4, 0, 0) Y2_FAST_SPAN(4, 0, 1) Y2_FAST_SPAN(4, 1, 0) Y2_FAST_SPAN(4, 1, 1)
Y2_FAST_SPAN(8, 0, 0) Y2_FAST_SPAN(8, 0, 1) Y2_FAST_SPAN(8, 1, 0) Y2_FAST_SPAN(8, 1, 1)
Y2_FAST_SPAN(16, 0, 0) Y2_FAST_SPAN(16, 0, 1) Y2_FAST_SPAN(16, 1, 0) Y2_FAST_SPAN(16, 1, 1)

/**
 * The specialized span of a queued triangle, with its planes set up, or 0 for render_span
 */
static poly_draw_scanline_func y2_fast_span(y2_polygon *poly)
{
	static const poly_draw_scanline_func SPANS[3][2][2] = {
		{ { render_span_fast_4_0_0, render_span_fast_4_0_1 }, { render_span_fast_4_1_0, render_span_fast_4_1_1 } },
		{ { render_span_fast_8_0_0, render_span_fast_8_0_1 }, { render_span_fast_8_1_0, render_span_fast_8_1_1 } },
		{ { render_span_fast_16_0_0, render_span_fast_16_0_1 }, { render_span_fast_16_1_0, render_span_fast_16_1_1 } },
	};
	const y2_vertex *a = &poly->a, *b = &poly->b, *c = &poly->c;
	const double tw = poly->tw, th = poly->th;
	int kind, n;
	if (!poly->textured || poly->filter || poly->mode != 1 || (poly->depth_enabled && poly->depth_wide))
		return 0;
	if (poly->texmode < 4 && poly->decoded_palette)
		kind = (poly->bits == 4) ? 0 : 1;
	else if (poly->texmode >= 4 && poly->texmode <= 6)
		kind = 2;
	else
		return 0;
	poly->ftw = poly->tw;
	poly->fth = poly->th;
	plane_setup(&poly->plane_z, poly, a->z, b->z, c->z);
	plane_setup(&poly->plane_u, poly, a->u * tw, b->u * tw, c->u * tw);
	plane_setup(&poly->plane_v, poly, a->v * th, b->v * th, c->v * th);
	if (poly->perspective)
	{
		plane_setup(&poly->plane_uz, poly, (double)a->u * a->z * tw, (double)b->u * b->z * tw, (double)c->u * c->z * tw);
		plane_setup(&poly->plane_vz, poly, (double)a->v * a->z * th, (double)b->v * b->z * th, (double)c->v * c->z * th);
	}
	if (!poly->constant_color)
		for (n = 0; n < 4; ++n)
			plane_setup(&poly->plane_color[n], poly, (a->color >> (n * 8)) & 255, (b->color >> (n * 8)) & 255, (c->color >> (n * 8)) & 255);
	return SPANS[kind][poly->depth_enabled][poly->perspective];
}

void y2_poly_flush(const char *reason)
{
	poly_wait(y2_poly, reason);
}

/**
 * The end of a list starts rendering its triangles in the background,
 * while the CPU runs on: the status and the interrupt still say at once
 * that the list is done, so the emulation does not change. The games
 * touch the color and depth buffers and the textures of a list only
 * after the frame is shown, and neither the DMA nor the movie decoder
 * write them meanwhile (checked through a whole KOF 2002 UM play and
 * 6000 attract frames); the driver waits at the video update, at the
 * next list and at reset.
 */
void y2_poly_fence(void)
{
	poly_fence(y2_poly);
}

static int edge_inside(y2_vertex p, y2_vertex q, int x, int y)
{
	float value = edge(p, q, x + 0.5f, y + 0.5f);
	int top = q.y < p.y || (q.y == p.y && q.x > p.x);
	return value > 0 || (value == 0 && top);
}

static int clip_edge(y2_vertex p, y2_vertex q, int y, int *xmin, int *xmax)
{
	int increasing = q.y < p.y;
	int low = *xmin, high = *xmax;
	if (q.y == p.y)
		return edge_inside(p, q, low, y);
	if (!edge_inside(p, q, increasing ? high : low, y))
		return 0;
	if (edge_inside(p, q, increasing ? low : high, y))
		return 1;
	while (low + 1 < high)
	{
		int middle = low + (high - low) / 2;
		if (edge_inside(p, q, middle, y) == increasing)
			high = middle;
		else
			low = middle;
	}
	if (increasing)
		*xmin = high;
	else
		*xmax = low;
	return 1;
}

static int overlaps(UINT32 base, UINT32 bytes, UINT32 target, UINT32 size)
{
	return (base & ~3U) < target + size && target < ((base + bytes + 3) & ~3U);
}

int y2_draw_triangle(const UINT32 *attr, y2_vertex a, y2_vertex b, y2_vertex c)
{
	UINT32 control = attr[1];
	int textured = BIT(attr[0], 0);
	unsigned texmode = (attr[2] >> 28) & 7;
	float area = edge(a, b, c.x, c.y);
	poly_extent *extents = y2_extents;
	y2_polygon setup = {
		0
	}, *queued;
	rectangle target;
	unsigned stride = (y2_rdc[0xa0 / 4] & 0x7f8) + 8;
	unsigned mode = (y2_rdc[0xa0 / 4] >> 16) & 3;
	int xmax = MIN((y2_rdc[0xa4 / 4] & 0x7fe) + 1, stride - 1);
	int ymax = (y2_rdc[0xa4 / 4] >> 16) & 0x7ff;
	int x0, x1, y0, y1, first = -1, last = -1, feedback;
	poly_draw_scanline_func span;
	UINT32 target_pixels, color_bytes, depth_bytes, texture_bytes;
	if ((control & 0x00f00300) || ((control >> 6) & 3) == 2
	    || (((control >> 16) & 7) != 1 && ((control >> 16) & 7) != 3)
	    || (textured && (texmode == 1 || texmode == 3)))
		return 0;
	if (area == 0 || (!BIT(control, 11) && !BIT(control, 15)))
		return 1;
	if (area < 0)
	{
		y2_vertex temp = b; b = c; c = temp; area = -area;
	}
	x0 = MAX(0, (int)ceil(MIN(a.x, MIN(b.x, c.x)) - 0.5f));
	y0 = MAX(0, (int)ceil(MIN(a.y, MIN(b.y, c.y)) - 0.5f));
	x1 = MIN(xmax, (int)floor(MAX(a.x, MAX(b.x, c.x)) - 0.5f));
	y1 = MIN(ymax, (int)floor(MAX(a.y, MAX(b.y, c.y)) - 0.5f));
	if (x0 > x1 || y0 > y1)
		return 1;
	setup.a = a; setup.b = b; setup.c = c; setup.area = area;
	setup.control = control; setup.color = attr[2]; setup.textured = textured;
	setup.perspective = BIT(attr[0], 3);
	setup.constant_color = a.color == b.color && b.color == c.color;
	setup.fb = y2_rdc[0x9c / 4] & 0x0fffff00;
	setup.db = y2_rdc[0x98 / 4] & 0x0fffff00;
	setup.stride = stride; setup.mode = mode;
	setup.linear = BIT(y2_rdc[0xa0 / 4], 19);
	setup.depth_wide = BIT(y2_rdc[0xa0 / 4], 22);
	setup.depth_enabled = BIT(y2_rdc[0xa0 / 4], 23);
	setup.texbase = (attr[3] & 0x7fffff) << 5;
	setup.tw = ((attr[2] & 255) + 1) * 8;
	setup.th = (((attr[2] >> 8) & 255) + 1) * 8;
	setup.texmode = texmode;
	setup.pmode = (y2_rdc[0xb0 / 4] >> 16) & 3;
	setup.bits = texmode == 0 ? 4 : 8;
	setup.palette = (y2_rdc[(texmode == 0 ? 0xb4 : 0xbc) / 4] & 0x0ffffe00)
			+ (((attr[2] >> 16) & 255) << setup.bits) * (setup.pmode == 3 ? 4 : 2);
	setup.clamp_u = BIT(attr[2], 26); setup.clamp_v = BIT(attr[2], 27);
	setup.power2_u = !(setup.tw & (setup.tw - 1));
	setup.power2_v = !(setup.th & (setup.th - 1));
	setup.swizzled = BIT(attr[2], 31);
	setup.complete_tiles = !(setup.tw & 63) && !(setup.th & 63);
	setup.alpha_weighted = ((control >> 16) & 7) == 3 && ((control >> 3) & 7) == 4;
	setup.filter = BIT(attr[3], 28);
	target_pixels = y2_buffer_offset(xmax, ymax, stride, setup.linear) + 1;
	color_bytes = target_pixels * (mode == 3 ? 4 : 2);
	depth_bytes = target_pixels * (setup.depth_wide ? 4 : 2);
	texture_bytes = setup.tw * setup.th * (texmode >= 4 ? (texmode == 7 ? 32 : 16) : setup.bits) / 8;
	feedback = setup.depth_enabled && overlaps(setup.db, depth_bytes, setup.fb, color_bytes);
	if (textured)
	{
		UINT32 palette_bytes = (1U << setup.bits) * (setup.pmode == 3 ? 4 : 2);
		feedback |= overlaps(setup.texbase, texture_bytes, setup.fb, color_bytes)
			    || (setup.depth_enabled && overlaps(setup.texbase, texture_bytes, setup.db, depth_bytes));
		if (texmode < 4)
			feedback |= overlaps(setup.palette, palette_bytes, setup.fb, color_bytes)
				    || (setup.depth_enabled && overlaps(setup.palette, palette_bytes, setup.db, depth_bytes));
	}
	/* feedback must see all earlier writes and its own writes in pixel order */
	if (feedback)
		y2_poly_flush("Feedback");
	for (int y = y0; y <= y1; ++y)
	{
		int left = x0, right = x1;
		poly_extent *extent = &extents[y - y0];
		if (clip_edge(b, c, y, &left, &right) && clip_edge(c, a, y, &left, &right) && clip_edge(a, b, y, &left, &right))
		{
			extent->startx = left; extent->stopx = right + 1;
			if (first < 0)
				first = y;
			last = y;
		}
		else
			extent->startx = extent->stopx = 0;
	}
	if (first < 0)
		return 1;
	if (feedback)
	{
		for (int y = first; y <= last; ++y)
			render_span(0, y, &extents[y - y0], &setup, 0);
		return 1;
	}
	queued = poly_get_extra_data(y2_poly);
	*queued = setup;
	if (textured && texmode < 4)
	{
		for (unsigned n = 0; n < (1U << setup.bits); ++n)
			queued->palette_copy[n] = y2_pixel_read(setup.palette + n * (setup.pmode == 3 ? 4 : 2), setup.pmode);
		queued->decoded_palette = 1;
	}
	if (textured && setup.filter && texmode == 7 && !setup.swizzled
		&& setup.texbase + (UINT64)setup.tw * setup.th * 4 <= Y2_RAM_SIZE)
		queued->pixels = &y2_ram[setup.texbase / 4];
	/*
	 * polylgcy copies the spans before returning; workers do not retain
	 * the scratch array, which the next triangle can immediately reuse
	 */
	target.min_x = 0; target.max_x = xmax; target.min_y = 0; target.max_y = ymax;
	span = y2_fast_span(queued);
	poly_render_triangle_custom(y2_poly, 0, &target, span ? span : render_span, first, last - first + 1, &extents[first - y0]);
	return 1;
}

static void y2_video_stop(void)
{
	poly_free(y2_poly);
}

VIDEO_START(y2)
{
	for (unsigned n = 0; n < 64; ++n)
		for (unsigned bit = 0; bit < 6; ++bit)
			TEXTURE_MORTON[n] |= BIT(n, bit) << (bit * 2);
	y2_extents = auto_malloc(2048 * sizeof(*y2_extents));
	y2_poly = poly_alloc(1024, sizeof(y2_polygon), POLYFLAG_ASYNC);
	if (!y2_poly)
		return 1;
	add_exit_callback(y2_video_stop);
	return 0;
}
