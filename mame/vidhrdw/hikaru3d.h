// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Hikaru 3D scene, made by the command processor and drawn by the
 * software renderer or by the OpenGL one.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 */

#ifndef HIKARU3D_H
#define HIKARU3D_H

#define HIKARU_WIDTH 640
#define HIKARU_HEIGHT 480

/* a bank of the texture memory, in texels of 16 bits */
#define HIKARU_TEXTURE_BANKS 2
#define HIKARU_TEXTURE_WIDTH 2048
#define HIKARU_TEXTURE_HEIGHT 1024
#define HIKARU_TEXTURE_LEVELS 9

/* the viewports are drawn in this order, each one with a clear depth */
#define HIKARU_PRIORITIES 8

#define HIKARU_LIGHTS 4

/* types of the polygons, with the names of the test menu of Planet Harriers */
enum {
	HIKARU_TYPE_OPAQUE = 1,
	HIKARU_TYPE_SHADOW_A = 2,
	HIKARU_TYPE_SHADOW_B = 3,
	HIKARU_TYPE_TRANSPARENT = 4, /* opaque with holes */
	HIKARU_TYPE_BACKGROUND = 5,
	HIKARU_TYPE_TRANSLUCENT = 6,
	HIKARU_TYPES = 8
};

/*
 * The objects of a scene are compared as memory, so they have no padding.
 * The coordinates are of the eye, that looks to the negative z, with y up.
 */
struct hikaru_viewport {
	float focal_x, focal_y; /* distance of the projection plane in pixels, negative to mirror the picture */
	float near;
	float depth_min, depth_max;
	float fog_scale, fog_near; /* 1 / (end - start), near / end */
	INT16 center_x, center_y;
	INT16 min_x, min_y, max_x, max_y;
	UINT16 ambient[3];
	UINT8 priority;
	UINT8 fog_type;
	UINT8 fog_behind; /* fades to what is behind instead of to the color */
	UINT8 fog_flag;
	UINT8 fog_color[4]; /* RGBA */
	UINT8 clear[4]; /* RGBA */
	UINT8 padding[2];
};

enum {
	HIKARU_SHADING_NONE = 0,
	HIKARU_SHADING_LIGHT = 1,
	HIKARU_SHADING_EMISSION = 2,
	HIKARU_SHADING_PLAIN = 3 /* only the lights, without highlight */
};

/* the colors of the material are in the vertices */
struct hikaru_material {
	UINT8 shading;
	UINT8 fog;
	UINT8 texture;
	UINT8 two_colors; /* the alpha of the vertices mixes the two colors */
	UINT8 highlight;
	UINT8 blend; /* 0 - normal, 2 - additive */
	UINT8 alpha_low;
	UINT8 padding;
	UINT32 alpha_high; /* 24 bits */
};

enum {
	HIKARU_FORMAT_1555 = 0,
	HIKARU_FORMAT_4444 = 1,
	HIKARU_FORMAT_I4 = 2, /* 2x2 texels for each word */
	HIKARU_FORMAT_LA8 = 4
};

enum {
	HIKARU_FILTER_NEAREST = 0,
	HIKARU_FILTER_TRILINEAR = 1,
	HIKARU_FILTER_BILINEAR = 2 /* without the mipmaps */
};

struct hikaru_texture {
	UINT16 x, y; /* position in the bank */
	UINT8 bank;
	UINT8 format;
	UINT8 width, height; /* log2 of the words */
	UINT8 repeat_u, repeat_v;
	UINT8 mirror_u, mirror_v;
	UINT8 combine; /* how it is mixed with the colors of the material */
	UINT8 filter;
	INT8 bias; /* of the level */
	UINT8 texel_uv; /* the coordinates are in whole texels, otherwise in 1/16 */
};

#define HIKARU_LIGHT_ON 1 /* sent to the set, otherwise it does nothing */
#define HIKARU_LIGHT_POSITION 2
#define HIKARU_LIGHT_DIRECTION 4
#define HIKARU_LIGHT_CONE 8

enum {
	HIKARU_ATTENUATION_LINEAR = 0,
	HIKARU_ATTENUATION_SQUARE = 1,
	HIKARU_ATTENUATION_INVERSE = 2,
	HIKARU_ATTENUATION_INVERSE_SQUARE = 3
};

struct hikaru_light {
	float position[3];
	float direction[3];
	float cone[3]; /* axis of the cone, from the light to its target */
	float cone_cos; /* at the edge */
	float cone_scale; /* of the fade from the edge */
	float attenuation[2]; /* scale and offset */
	UINT16 color[3]; /* 10 bits */
	UINT8 ambient; /* part of the color always added, in 1/16 */
	UINT8 flags; /* HIKARU_LIGHT_* */
	UINT8 type; /* of the attenuation */
	UINT8 padding[3];
};

struct hikaru_lightset {
	struct hikaru_light light[HIKARU_LIGHTS];
	UINT16 ramp[HIKARU_LIGHTS][16]; /* tables of the fade of the cone, 1024 for 1 */
};

struct hikaru_vertex {
	float position[3];
	float normal[3]; /* not normalized */
	float uv[2]; /* 1 for the whole texture */
	UINT8 color[4]; /* main color, and alpha */
	UINT8 color2[4]; /* second color */
	UINT8 specular[4]; /* 1/64, with the exponent */
	UINT16 ambient[4]; /* 255 for the full color, it can be over */
};

/* triangles with the same state, in the order of the commands */
struct hikaru_mesh {
	UINT16 viewport, material, texture, lightset;
	INT16 depth_bias;
	UINT8 type;
	UINT8 pattern; /* the pixels drawn, for each 4x4 of the screen */
	UINT32 first, count; /* indices */
};

#define HIKARU_VECTOR(type, name) \
	type* name; \
	unsigned name ## _count, name ## _max

struct hikaru_scene {
	unsigned serial; /* of the list */
	HIKARU_VECTOR(struct hikaru_viewport, viewport);
	HIKARU_VECTOR(struct hikaru_material, material);
	HIKARU_VECTOR(struct hikaru_texture, texture);
	HIKARU_VECTOR(struct hikaru_lightset, lightset);
	HIKARU_VECTOR(struct hikaru_mesh, mesh);
	HIKARU_VECTOR(struct hikaru_vertex, vertex);
	HIKARU_VECTOR(UINT32, index);
	UINT32 blend, combiner; /* commands of the mix with the previous picture */
	UINT8 clear[4]; /* RGBA */
	UINT8 lost; /* mask of the buffers with a picture not drawn, that can't be mixed */
};

/* vidhrdw/hikarugp.c */
void* hikaru_vector_grow(void* data, unsigned* max, unsigned count, unsigned size);

/* reserve some elements at the end of a vector */
#define HIKARU_RESERVE(v, name, n) \
	do { \
		if ((v)->name ## _count + (n) > (v)->name ## _max) \
		(v)->name = hikaru_vector_grow((v)->name, &(v)->name ## _max, (v)->name ## _count + (n), sizeof(*(v)->name)); \
	} while (0)

/* the texture memory, with the texels in the order of the lines */
extern UINT16* hikaru_texram[HIKARU_TEXTURE_BANKS];

/* position of a level of a texture, returns 0 if it does not exist */
int hikaru_texture_level(const struct hikaru_texture* texture, int level, unsigned* bank, unsigned* x, unsigned* y, unsigned* width, unsigned* height);

/*
 * Version of the squares of 16x16 texels of the texture memory. The one of a
 * square is the global one of its last change.
 */
#define HIKARU_TILE 16
extern unsigned hikaru_texture_version;
extern unsigned hikaru_tile_version[HIKARU_TEXTURE_BANKS][HIKARU_TEXTURE_HEIGHT / HIKARU_TILE][HIKARU_TEXTURE_WIDTH / HIKARU_TILE];

/* choose the last scene completed for the next frame */
void hikaru_scene_latch(void);
void hikaru_video_wait(void);

/* get the scene chosen, that is not changed until the next call */
const struct hikaru_scene* hikaru_scene_take(void);

/* how the 3D picture is mixed with the layers of the 2D chip */
struct hikaru_layer {
	UINT32 pixel[HIKARU_WIDTH * HIKARU_HEIGHT]; /* with the high byte 0 if transparent */
	UINT8 changed;
	UINT8 shown; /* on its own */
	UINT8 above; /* over the 3D picture */
};

struct hikaru_mix {
	struct hikaru_layer layer[2]; /* the first one is over the second one */
	int input; /* layer mixed with the 3D picture, or -1 */
	float factor; /* weight of the layer */
	int solid; /* the 3D picture has no transparent pixels */
	UINT8 clear[4]; /* RGBA, color of the 3D picture where nothing is drawn */
};

/* get the mix of two pictures of a scene, returns the weight of the kept one, up to 256 */
unsigned hikaru_scene_blend(const struct hikaru_scene* scene, unsigned* buffer, unsigned* kept);

/*
 * Draw list, common to the two renderers
 */

/* depth of a unit of the bias, relative to the distance */
#define HIKARU_BIAS_SOLID (5.6f / 65536)

#define HIKARU_TEXTURE_MAX 8192

/* operations on the pixels, also the variants of the fragment program */
#define HIKARU_DRAW_TEXTURE 0x0001
#define HIKARU_DRAW_COMBINE 0x000e
#define HIKARU_DRAW_COMBINE_SHIFT 1
#define HIKARU_DRAW_TWO_COLORS 0x0010
#define HIKARU_DRAW_LIT 0x0020
#define HIKARU_DRAW_SPECULAR 0x0040
#define HIKARU_DRAW_CONE 0x0080
#define HIKARU_DRAW_LIGHTS 0x0700
#define HIKARU_DRAW_LIGHTS_SHIFT 8
#define HIKARU_DRAW_FOG 0x0800
#define HIKARU_DRAW_FADE 0x1000 /* fades to what is behind */
#define HIKARU_DRAW_PATTERN 0x2000
#define HIKARU_DRAW_HOLES 0x4000
#define HIKARU_DRAW_BLEND 0x8000
#define HIKARU_DRAW_MAX 0x10000

/* passes of a viewport */
enum {
	HIKARU_PASS_BACKGROUND, HIKARU_PASS_SOLID, HIKARU_PASS_TRANSLUCENT
};

/* drawing state, compared as memory */
struct hikaru_state {
	UINT16 program;
	UINT16 texture; /* index of the texture, 0 for none */
	UINT16 viewport, lightset;
	INT16 depth_bias;
	UINT8 sampler;
	INT8 lod_bias;
	UINT8 shading;
	UINT8 pattern;
	UINT8 blend; /* mode of the material */
	UINT8 pass;
};

struct hikaru_draw {
	struct hikaru_state state;
	unsigned state_index; /* the same for the draws with an equal state */
	UINT8 clear; /* start of a priority */
	unsigned first, count; /* indices */
};

/* format of the texels, the last one with alpha in the high byte and red in the low one */
enum {
	HIKARU_TEXEL_5551, HIKARU_TEXEL_4444, HIKARU_TEXEL_8888
};

struct hikaru_upload {
	UINT16 texture;
	UINT16 width, height;
	UINT8 levels;
	UINT8 format;
	UINT8 remove; /* delete the texture */
	unsigned offset; /* in the texels */
};

/* what the drawing thread needs */
struct hikaru_draw_list {
	const struct hikaru_scene* scene;
	struct hikaru_mix* mix;
	HIKARU_VECTOR(UINT32, index);
	HIKARU_VECTOR(struct hikaru_draw, draw);
	unsigned state_count; /* different states of the draws */
	HIKARU_VECTOR(struct hikaru_upload, upload);
	HIKARU_VECTOR(UINT8, texel);
	int scene_changed;
	int mix_changed;
	int lost; /* the renderer has lost all the textures */
};

/* lights of a mesh, without the ones off */
struct hikaru_lighting {
	unsigned count;
	int cone; /* if a light has it */
	/*
	 * position or direction, and 1 for a position
	 * color and ambient
	 * scale, offset and type of the attenuation, and cosine at the edge of the cone
	 * axis of the cone, and scale of its fade, 0 without a cone
	 */
	float light[HIKARU_LIGHTS * 4][4];
	float ramp[HIKARU_LIGHTS][16];
	float flat[3]; /* sum of the lights that reach all the sides */
};

/* vidhrdw/hikarudl.c */
extern struct hikaru_draw_list hikaru_work;
void hikaru_draw_start(void);
/* read the textures of the scene, with the emulation stopped and the other threads idle */
void hikaru_draw_texture(const struct hikaru_scene* scene);
/* make the list of the draws of a scene, and take the mix with the layers */
void hikaru_draw_prepare(const struct hikaru_scene* scene, struct hikaru_mix* mix);
void hikaru_draw_ambient(const struct hikaru_state* state, float* ambient);
/* get the distance where the fog starts, and the inverse of its length */
void hikaru_draw_fog(const struct hikaru_state* state, float* fog);
void hikaru_draw_lighting(const struct hikaru_state* state, struct hikaru_lighting* lighting);

/* vidhrdw/hikarugl.c */
void hikaru_gl_start(void);
void hikaru_gl_stop(void);

/* vidhrdw/hikarusw.c */
void hikaru_sw_start(void);
void hikaru_sw_stop(void);
void hikaru_sw_draw(mame_bitmap* bitmap, int accurate);

#endif

