// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Model 3 video, declarations shared by the display list parser, by the
 * software renderer and by the OpenGL one.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 */

#ifndef M3VIDEO_H
#define M3VIDEO_H

#define M3_WIDTH 496
#define M3_HEIGHT 384

/* size of a texture sheet, there are two of them */
#define M3_SHEET_WIDTH 2048
#define M3_SHEET_HEIGHT 1024

/* sizes in words */
#define M3_CULLING_SIZE (0x400000 / 4)
#define M3_DISPLAY_SIZE (0x100000 / 4)
#define M3_POLYGON_SIZE (0x400000 / 4)
#define M3_VROM_SIZE (0x4000000 / 4)

/* memory of the Real3D, owned by the asynchronous thread */
struct m3_memory {
	UINT32* culling;
	UINT32* display;
	UINT32* polygon;
	const UINT32* vrom;
	UINT16* sheet[2];
};

/*
 * Kinds of polygons, in the order in which they are drawn. The high priority
 * polygons are drawn after all the others of the same viewport priority, and
 * over them.
 */
#define M3_KIND_OPAQUE 0
#define M3_KIND_LAYERED 1 /* decals and shadows over the opaque polygons, only the first one in each pixel is visible */
#define M3_KIND_TRANSLUCENT 2
#define M3_KIND_MAX 3
#define M3_CLASS(priority, high, kind) (((priority) * 2 + (high)) * M3_KIND_MAX + (kind))
#define M3_PASS_MAX 8 /* each one starts with a clear depth buffer */
#define M3_CLASS_MAX (M3_PASS_MAX * M3_KIND_MAX)

struct m3_vertex {
	float x, y; /* pixels */
	float w; /* inverse of the distance */
	float u, v; /* texels */
	float light; /* 1 for the full color, it can be over */
	float specular; /* added to the color, 1 for white */
};

#define M3_FLAG_TEXTURE 0x0001
#define M3_FLAG_MIRROR_U 0x0002
#define M3_FLAG_MIRROR_V 0x0004
#define M3_FLAG_SMOOTH_U 0x0008 /* filter over the edge of the texture */
#define M3_FLAG_SMOOTH_V 0x0010
#define M3_FLAG_CONTOUR 0x0020 /* the texels are only visible or transparent */
#define M3_FLAG_ALPHA 0x0040 /* the texels are translucent */
#define M3_FLAG_INVERTED 0x0080
#define M3_FLAG_LIGHTED 0x0100
#define M3_FLAG_MICRO 0x0200

struct m3_material {
	UINT16 flags; /* M3_FLAG */
	UINT8 plane; /* format of the texture, see m3_texel_decode() */
	UINT8 page;
	UINT16 x, y; /* position in the sheet */
	UINT8 width, height; /* log2 */
	UINT8 levels; /* number of the smallest mipmap */
	UINT8 view;
	UINT8 micro_id, micro_lod;
	float color[3]; /* 1 for the maximum, it can be over */
	float alpha;
	float fog;
};

struct m3_polygon {
	UINT32 vertex; /* convex, the first of them */
	UINT32 material;
	float lod; /* the mipmap is the log2 of this value for the square of the distance */
	INT16 min_y, max_y; /* rows */
	UINT32 count;
};

/* viewport */
struct m3_view {
	int min_x, min_y, max_x, max_y; /* limits included */
	int priority;
	float x, y, width, height;
	int fog_enabled;
	float fog_start, fog_density;
	float fog_color[3]; /* 0 - 255 */
	float fog_ambient;
	float scroll_fog; /* amount of fog over the tilemaps behind */
	int spot_enabled;
	float spot_x, spot_y; /* center */
	float spot_kx, spot_ky; /* inverse of the radius */
	float spot_start, spot_extent;
	float spot_color[3];
	float spot_fog_color[3]; /* 0 - 255 */
};

/* polygons in the drawing order */
struct m3_list {
	struct m3_vertex* vertex;
	unsigned vertex_count, vertex_max;
	struct m3_material* material;
	unsigned material_count, material_max;
	struct m3_polygon* polygon[M3_CLASS_MAX];
	unsigned polygon_count[M3_CLASS_MAX], polygon_max[M3_CLASS_MAX];
};

#define M3_VIEW_MAX 64
#define M3_LIST_MAX 32

/* reference to a translucent polygon */
struct m3_translucent {
	float w; /* mean */
	UINT32 list;
	UINT32 polygon;
};

/* 3D frame, the drawing order is the one of the lists, with the exception of the translucent polygons */
struct m3_frame {
	struct m3_view view[M3_VIEW_MAX];
	unsigned view_count;
	struct m3_list list[M3_LIST_MAX];
	unsigned list_count;
	struct m3_translucent* translucent; /* from the farthest one */
	unsigned translucent_max;
	unsigned translucent_first[M3_PASS_MAX + 1]; /* first one of each pass */
};

/* m3geo.c */
int m3_geometry_start(void);
void m3_geometry(struct m3_frame* frame, const struct m3_memory* memory, int step, int light_unclamped);

/* m3raster.c */
int m3_raster_start(void);
void m3_raster_prepare(const struct m3_frame* frame, const struct m3_memory* memory, int accurate);
void m3_raster_band(const struct m3_frame* frame, int min_y, int max_y, UINT32* color, float* depth, unsigned stride);
void m3_texture_changed(int page, int x, int y, int width, int height);
UINT32 m3_texel_decode(int plane, UINT16 texel);

/* model3gl.c, all the functions with the exception of start and stop are called by the asynchronous thread */
void m3_gl_start(void);
void m3_gl_stop(void);
UINT32* m3_gl_layer(int layer); /* image of M3_WIDTH * M3_HEIGHT under or over the 3D, 0 if transparent */
void m3_gl_prepare(const struct m3_frame* frame, const struct m3_memory* memory, int frame_changed, int layer_changed);
void m3_gl_texture_changed(int page, int x, int y, int width, int height);

/* position of a mipmap in the sheet */
INLINE int m3_mipmap_x(int x, int level)
{
	return (x >> level) + M3_SHEET_WIDTH - (M3_SHEET_WIDTH >> level);
}

INLINE int m3_mipmap_y(int y, int level)
{
	return (y >> level) + M3_SHEET_HEIGHT - (M3_SHEET_HEIGHT >> level);
}

#endif

