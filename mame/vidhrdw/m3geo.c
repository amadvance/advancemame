// license:BSD-3-Clause
// copyright-holders:R. Belmont, Ville Linde, Andrea Mazzoleni
/*
 * Sega Model 3 display list, from the culling nodes to the polygons in screen
 * coordinates.
 *
 * The Real3D uses the eye coordinates with the order forward, right and down.
 */

/*
 * Differences from MAME:
 *
 * Based on the description of the memory structures of model3_v.cpp, with
 * these differences:
 *
 * - The nodes outside the view and too small are not drawn, and the level of
 *   detail is selected, both as the hardware does. The number of nodes is
 *   limited, as some games have loops in them at the boot.
 * - The scale, the texture offset, the color table and the transparency of the
 *   nodes are emulated.
 * - The faces in the back are not drawn.
 * - The polygons are lighted with the normal of the face, or of the vertices, or
 *   with a fixed value, with the specular reflection.
 * - The polygons are divided in classes, that the renderers draw in order.
 * - The models are processed by all the available threads.
 */

#include <math.h>
#include <float.h>
#ifdef _OPENMP
#include <omp.h>
#endif
#include "driver.h"
#include "vidhrdw/m3video.h"

#define NEAR_PLANE 0.01f
#define GUARD_BAND 4096.0f /* pixels around the screen where the polygons don't need to be clipped */

#define NODE_MAX 65536 /* nodes for frame, over it the display list is not valid */
#define CHAIN_MAX 16384
#define DEPTH_MAX 32 /* the hardware has 15 levels */
#define INSTANCE_MAX 16384

/* row major, with the translation in the last column */
typedef float m3_matrix[3][4];

struct node_state {
	m3_matrix matrix;
	float scale;
	float alpha;
	int always_visible;
	int texture_offset; /* if the ones that follow are used */
	int texture_page, texture_x, texture_y;
};

/* projection and light of a viewport */
struct eye {
	const float* matrix_base;
	const float* lod_table;
	m3_matrix base; /* coordinate system */
	float left_z, left_x, top_z, top_y, right_z, right_x, bottom_z, bottom_y; /* planes */
	float cotangent;
	float scale_x, scale_y; /* pixels for the unitary tangent */
	float center_x, center_y;
	float sun[3];
	float sun_intensity, ambient;
};

struct instance {
	const UINT32* model;
	const UINT32* model_end;
	UINT32 color_table;
	unsigned view;
	struct node_state state;
};

static struct {
	const struct m3_memory* memory;
	struct m3_frame* frame;
	int step;
	int offset; /* words missing in the nodes of the step 1.0 */
	int light_unclamped;
	unsigned node_count;
	UINT32 color_table;
	UINT32 chain[CHAIN_MAX];
	unsigned chain_count;
	struct eye eye[M3_VIEW_MAX];
	struct instance* instance;
	unsigned instance_count;
	float power[4][257]; /* specular reflection for each shininess */
} geo;

INLINE float to_float(UINT32 value)
{
	union {
		UINT32 i;
		float f;
	} u;

	u.i = value;
	return u.f;
}

/**
 * Convert the 16 bit floating point numbers, always positive, with an exponent
 * of 6 bits in two's complement, and a mantissa of 10 bits.
 */
static float half_to_float(UINT32 value)
{
	int exponent = (value >> 10) & 0x3f;
	float mantissa = 1.0f + ((value & 0x3ff) * (1.0f / 1024.0f));

	if (exponent >= 32)
		exponent -= 64;
	return ldexpf(mantissa, exponent);
}

INLINE float clampf(float value, float min, float max)
{
	return value < min ? min : value > max ? max : value;
}

/**
 * Get the pointer of a node, 0 if the address is not valid.
 */
static const UINT32* node_pointer(UINT32 address)
{
	if (address & 0x800000) {
		address &= 0x7fffff;
		return address < M3_DISPLAY_SIZE ? geo.memory->display + address : 0;
	}
	return address < M3_CULLING_SIZE ? geo.memory->culling + address : 0;
}

static void matrix_load(m3_matrix out, const float* in)
{
	int i;

	for (i = 0; i < 3; ++i) {
		out[i][0] = in[3 + i * 3];
		out[i][1] = in[4 + i * 3];
		out[i][2] = in[5 + i * 3];
		out[i][3] = in[i];
	}
}

static void matrix_multiply(m3_matrix m, const float* in)
{
	m3_matrix b;
	int i, j;

	matrix_load(b, in);
	for (i = 0; i < 3; ++i) {
		float r0 = m[i][0];
		float r1 = m[i][1];
		float r2 = m[i][2];
		for (j = 0; j < 4; ++j)
			m[i][j] = r0 * b[0][j] + r1 * b[1][j] + r2 * b[2][j] + (j == 3 ? m[i][3] : 0);
	}
}

static void matrix_translate(m3_matrix m, float x, float y, float z)
{
	int i;

	for (i = 0; i < 3; ++i)
		m[i][3] += m[i][0] * x + m[i][1] * y + m[i][2] * z;
}

/**
 * Replace the rotation with the one of the coordinate system, keeping the
 * position and the scale. It's used by the images always facing the viewer.
 */
static void matrix_billboard(m3_matrix m, m3_matrix base)
{
	float scale = sqrtf(m[0][0] * m[0][0] + m[1][0] * m[1][0] + m[2][0] * m[2][0]);
	int i, j;

	for (i = 0; i < 3; ++i)
		for (j = 0; j < 3; ++j)
			m[i][j] = base[i][j] * scale;
}

static void model_add(UINT32 address, const struct node_state* state)
{
	const struct m3_memory* memory = geo.memory;
	struct instance* instance;

	address &= 0xffffff;
	if (geo.instance_count == INSTANCE_MAX || state->alpha < 1.0f / 32.0f)
		return;
	instance = &geo.instance[geo.instance_count++];
	/* the polygon RAM hides the first part of the VROM */
	if (address < M3_POLYGON_SIZE) {
		instance->model = memory->polygon + address;
		instance->model_end = memory->polygon + M3_POLYGON_SIZE;
	} else {
		instance->model = memory->vrom + address;
		instance->model_end = memory->vrom + M3_VROM_SIZE;
	}
	instance->color_table = geo.color_table;
	instance->view = geo.frame->view_count;
	instance->state = *state;
}

static void node_chain(UINT32 address, const struct node_state* parent, int depth);

static void node_link(UINT32 link, const struct node_state* state, int depth)
{
	UINT32 address = link & 0xffffff;

	if (address == 0)
		return;
	switch ((link >> 24) & 5) {
	case 0 : /* node */
		node_chain(address, state, depth);
		break;
	case 1 : /* model */
		model_add(address, state);
		break;
	case 4 : /* list of nodes */
		for (;; ++address) {
			const UINT32* node = node_pointer(address);
			if (!node || geo.node_count >= NODE_MAX)
				break;
			++geo.node_count;
			if (!(*node & 0x01000000))
				node_chain(*node & 0xffffff, state, depth);
			if (*node & 0x02000000)
				break;
		}
		break;
	}
}

static void node_draw(const UINT32* node, const struct node_state* parent, int depth)
{
	const struct eye* eye = &geo.eye[geo.frame->view_count];
	const UINT32* data = node - geo.offset;
	const float* lod;
	struct node_state state = *parent;
	UINT32 child = data[7] & 0x7ffffff;
	unsigned matrix = data[3] & 0xfff;
	unsigned table = (data[3] >> 12) & 0x7f;
	float x, y, z, radius, size;

	/* the color table remains also for the nodes that follow */
	if (node[0] & 0x04)
		geo.color_table = ((data[3] >> 19) | ((data[7] >> 28) << 13) | ((data[8] >> 25) << 17)) & (M3_POLYGON_SIZE - 1);

	if (!geo.offset) {
		if (node[1] & 1)
			state.scale = to_float(node[1] & ~3U);
		if (node[1] & 2)
			state.always_visible = 1;
		if (node[2] & 0x8000) {
			state.texture_offset = 1;
			state.texture_page = (node[2] >> 14) & 1;
			state.texture_x = ((node[2] >> 7) & 0x3f) * 32;
			state.texture_y = (node[2] & 0x1f) * 32;
		}
	}

	if (node[0] & 0x10)
		matrix_translate(state.matrix, to_float(data[4]), to_float(data[5]), to_float(data[6]));
	else if (matrix)
		matrix_multiply(state.matrix, eye->matrix_base + matrix * 12);
	if (node[0] & 0x80)
		matrix_billboard(state.matrix, (float(*)[4]) eye->base);

	z = state.matrix[0][3];
	x = state.matrix[1][3];
	y = state.matrix[2][3];

	size = FLT_MAX;
	if (!state.always_visible) {
		radius = half_to_float(data[9] & 0xffff) * state.scale;
		if (z * eye->left_z + x * eye->left_x < -radius
			|| z * eye->top_z + y * eye->top_y < -radius
			|| z * eye->right_z + x * eye->right_x < -radius
			|| z * eye->bottom_z + y * eye->bottom_y < -radius)
			return;
		if (table != 0x7f) {
			float distance = sqrtf(x * x + y * y + z * z);
			size = half_to_float(data[9] >> 16) * state.scale;
			size = distance > 0 ? clampf(size / distance, 0, FLT_MAX) : FLT_MAX;
		}
	}

	/* four levels, each one with the minimum size, and with the change of the transparency under which it's mixed with the next one */
	lod = eye->lod_table + table * 8;
	if (table != 0x7f && !state.always_visible && size < lod[3 * 2])
		return;

	if (node[0] & 0x08) {
		const UINT32* list = node_pointer(child & 0xffffff);
		float alpha, level_alpha;
		int level;

		if (!list)
			return;
		for (level = 0; level < 3; ++level)
			if (size >= lod[level * 2] && (list[level] & 0x01000000))
				break;
		alpha = state.alpha;
		level_alpha = clampf(lod[level * 2 + 1] * (size - lod[level * 2]), 0, 1);
		if (level_alpha > 31.0f / 32.0f)
			level_alpha = 1;
		for (;;) {
			state.alpha = alpha * level_alpha;
			if (child & 0x01000000)
				model_add(list[level], &state);
			else
				node_chain(list[level] & 0xffffff, &state, depth + 1);
			if (level_alpha == 1 || level == 3)
				break;
			/* the next level completes the transparency of the first one */
			++level;
			alpha *= 1 - level_alpha;
			level_alpha = 1;
		}
	} else {
		if (table != 0x7f)
			state.alpha *= clampf(lod[3 * 2 + 1] * (size - lod[3 * 2]), 0, 1);
		node_link(child, &state, depth + 1);
	}
}

/**
 * Draw a node, with its siblings before it, starting from the last one.
 */
static void node_chain(UINT32 address, const struct node_state* parent, int depth)
{
	unsigned base = geo.chain_count;

	if (depth == DEPTH_MAX)
		return;
	while (geo.chain_count < CHAIN_MAX && geo.node_count < NODE_MAX) {
		const UINT32* node = node_pointer(address);
		if (!node || (node[0] & 3) == 0 || (node[0] & 0x300) == 0x300)
			break;
		++geo.node_count;
		geo.chain[geo.chain_count++] = address;
		/* the sibling of the nodes with a color table is not valid, and it can also be a loop */
		if ((node[0] & 7) == 6 && !(node[0] & 0x10000000))
			break;
		address = node[8 - geo.offset] & 0x1ffffff;
		if (address == 0 || (address & 0x1000000))
			break;
	}
	while (geo.chain_count > base)
		node_draw(node_pointer(geo.chain[--geo.chain_count]), parent, depth);
}

/**
 * Get the components of the 3 bit colors.
 */
static void color_get(float* out, unsigned color)
{
	out[0] = (color >> 2) & 1;
	out[1] = (color >> 1) & 1;
	out[2] = color & 1;
}

static void view_draw(const UINT32* node)
{
	struct m3_view* view = &geo.frame->view[geo.frame->view_count];
	struct eye* eye = &geo.eye[geo.frame->view_count];
	struct node_state state;
	const UINT32* base;
	const UINT32* lod;
	float range;
	int i;

	base = node_pointer(node[0x16] & 0xffffff);
	lod = node_pointer(node[0x17] & 0xffffff);
	if (!base || !lod)
		return;

	eye->matrix_base = (const float*)base;
	eye->lod_table = (const float*)lod;
	matrix_load(eye->base, eye->matrix_base);
	/* at the boot vf3 has matrices never initialized */
	range = 0;
	for (i = 0; i < 3; ++i)
		range += fabsf(eye->base[0][i]);
	if (!(range > 1e-10f && range < 1e10f))
		return;

	view->priority = (node[0] >> 3) & 3;
	view->x = (node[0x1a] & 0xffff) * (1.0f / 16.0f);
	view->y = (node[0x1a] >> 16) * (1.0f / 16.0f);
	view->width = (node[0x14] & 0xffff) * (1.0f / 4.0f);
	view->height = (node[0x14] >> 16) * (1.0f / 4.0f);
	view->min_x = MAX(0, (int)view->x);
	view->min_y = MAX(0, (int)view->y);
	/* the width of the full screen is one quarter of pixel less */
	view->max_x = MIN(M3_WIDTH, (int)ceilf(view->x + view->width)) - 1;
	view->max_y = MIN(M3_HEIGHT, (int)(view->y + view->height)) - 1;

	eye->cotangent = to_float(node[0x03]);
	eye->scale_x = view->width * to_float(node[0x08]);
	eye->scale_y = view->height * to_float(node[0x09]);
	eye->center_y = view->y + view->height * to_float(node[0x0a]);
	eye->center_x = view->x + view->width * to_float(node[0x0b]);
	eye->left_z = to_float(node[0x0c]);
	eye->left_x = to_float(node[0x0d]);
	eye->top_z = to_float(node[0x0e]);
	eye->top_y = to_float(node[0x0f]);
	eye->right_z = to_float(node[0x10]);
	eye->right_x = to_float(node[0x11]);
	eye->bottom_z = to_float(node[0x12]);
	eye->bottom_y = to_float(node[0x13]);

	for (i = 0; i < 3; ++i)
		eye->sun[i] = to_float(node[0x04 + i]);
	eye->sun_intensity = clampf(to_float(node[0x07]), 0, 1);
	eye->ambient = ((node[0x24] >> 8) & 0xff) * (1.0f / 255.0f);

	view->fog_start = (INT16)(node[0x25] & 0xffff) * (1.0f / 255.0f);
	/* the density can be negative (oceanhun), and it's 99999 if the fog is disabled */
	view->fog_density = fabsf(to_float(node[0x23]));
	if (!(view->fog_density < 99999.0f))
		view->fog_density = 0;
	view->fog_enabled = view->fog_density > 0 || view->fog_start > 0;
	view->fog_ambient = ((node[0x25] >> 16) & 0xff) * (1.0f / 255.0f);
	for (i = 0; i < 3; ++i)
		view->fog_color[i] = ((node[0x22] >> (16 - i * 8)) & 0xff) * view->fog_ambient;
	view->scroll_fog = (node[0x20] & 0xff) * (1.0f / 255.0f);

	color_get(view->spot_color, (node[0x20] >> 11) & 7);
	color_get(view->spot_fog_color, (node[0x20] >> 8) & 7);
	for (i = 0; i < 3; ++i)
		view->spot_fog_color[i] *= ((node[0x22] >> (16 - i * 8)) & 0xff) * ((node[0x24] >> 16) & 0xff) * (1.0f / 255.0f);
	view->spot_enabled = ((node[0x20] >> 8) & 0x3f) != 0;
	view->spot_x = (INT16)(node[0x1e] & 0xffff) * (1.0f / 8.0f);
	view->spot_y = (INT16)(node[0x1d] & 0xffff) * (1.0f / 8.0f);
	view->spot_kx = MAX(1, node[0x1e] >> 16) * (1.0f / 2047.0f);
	view->spot_ky = MAX(1, node[0x1d] >> 16) * (1.0f / 2047.0f);
	range = to_float(node[0x21]);
	view->spot_start = range != 0 ? 1.0f / range : FLT_MAX;
	view->spot_extent = fabsf(to_float(node[0x1f]));

	memcpy(state.matrix, eye->base, sizeof(state.matrix));
	state.scale = 1;
	state.alpha = 1;
	state.always_visible = 0;
	state.texture_offset = 0;
	state.texture_page = 0;
	state.texture_x = 0;
	state.texture_y = 0;
	node_link(node[2], &state, 0);
	++geo.frame->view_count;
}

static void* list_grow(void* data, unsigned* max, unsigned size)
{
	*max = *max ? *max * 2 : 1024;
	data = realloc(data, *max * size);
	if (!data)
		fatalerror("Out of memory for the Model 3 polygons\n");
	return data;
}

/* vertex in the coordinates of the eye */
struct eye_vertex {
	float z, x, y;
	float u, v;
	float light;
	float specular;
};

/* vertex shared with the next polygon */
struct model_vertex {
	float z, x, y;
	UINT32 uv;
	INT8 normal[3];
};

/**
 * Clip a polygon with the plane where the equation is zero.
 */
static unsigned polygon_clip(struct eye_vertex* out, const struct eye_vertex* in, unsigned count, float z, float x, float y, float k)
{
	const struct eye_vertex* a = &in[count - 1];
	float da = a->z * z + a->x * x + a->y * y + k;
	unsigned out_count = 0;
	unsigned i, j;

	for (i = 0; i < count; ++i) {
		const struct eye_vertex* b = &in[i];
		float db = b->z * z + b->x * x + b->y * y + k;
		if ((da >= 0) != (db >= 0)) {
			float t = da / (da - db);
			for (j = 0; j < sizeof(*out) / sizeof(float); ++j)
				((float*)&out[out_count])[j] = ((const float*)a)[j] + (((const float*)b)[j] - ((const float*)a)[j]) * t;
			++out_count;
		}
		if (db >= 0)
			out[out_count++] = *b;
		a = b;
		da = db;
	}
	return out_count;
}

/**
 * Project a polygon and add it to the list if it covers some pixels.
 */
static void polygon_add(struct m3_list* list, int type, const struct eye* eye, const struct m3_view* view, const struct eye_vertex* in, unsigned count, float lod)
{
	struct eye_vertex clip[2][10];
	float min_x, min_y, max_x, max_y;
	struct m3_vertex* out;
	struct m3_polygon* polygon;
	int clipped = 0;
	unsigned i;

	for (i = 0; i < count; ++i)
		if (in[i].z < NEAR_PLANE)
			break;
	if (i < count) {
		count = polygon_clip(clip[0], in, count, 1, 0, 0, -NEAR_PLANE);
		if (count == 0)
			return;
		in = clip[0];
	}

	if (list->vertex_count + 10 > list->vertex_max)
		list->vertex = list_grow(list->vertex, &list->vertex_max, sizeof(struct m3_vertex));
	for (;;) {
		out = &list->vertex[list->vertex_count];
		min_x = min_y = FLT_MAX;
		max_x = max_y = -FLT_MAX;
		for (i = 0; i < count; ++i) {
			float w = 1.0f / in[i].z;
			out[i].x = eye->center_x + eye->scale_x * in[i].x * w;
			out[i].y = eye->center_y + eye->scale_y * in[i].y * w;
			out[i].w = w;
			out[i].u = in[i].u;
			out[i].v = in[i].v;
			out[i].light = in[i].light;
			out[i].specular = in[i].specular;
			min_x = MIN(min_x, out[i].x);
			max_x = MAX(max_x, out[i].x);
			min_y = MIN(min_y, out[i].y);
			max_y = MAX(max_y, out[i].y);
		}
		/* the centers of the pixels are at half */
		min_x = MAX(min_x, view->min_x + 0.5f);
		max_x = MIN(max_x, view->max_x + 0.5f);
		if (!(ceilf(min_x - 0.5f) <= max_x - 0.5f))
			return;
		if (!(ceilf(MAX(min_y, view->min_y + 0.5f) - 0.5f) <= MIN(max_y, view->max_y + 0.5f) - 0.5f))
			return;
		if (clipped)
			break;
		clipped = 1;
		for (i = 0; i < count; ++i)
			if (!(fabsf(out[i].x) < GUARD_BAND && fabsf(out[i].y) < GUARD_BAND))
				break;
		if (i == count)
			break;
		/* too big coordinates don't have enough precision */
		count = polygon_clip(clip[1], in, count, eye->center_x - view->x + 1, eye->scale_x, 0, 0);
		if (count)
			count = polygon_clip(clip[0], clip[1], count, view->x + view->width - eye->center_x + 1, -eye->scale_x, 0, 0);
		if (count)
			count = polygon_clip(clip[1], clip[0], count, eye->center_y - view->y + 1, 0, eye->scale_y, 0);
		if (count)
			count = polygon_clip(clip[0], clip[1], count, view->y + view->height - eye->center_y + 1, 0, -eye->scale_y, 0);
		if (count == 0)
			return;
		in = clip[0];
	}

	if (list->polygon_count[type] == list->polygon_max[type])
		list->polygon[type] = list_grow(list->polygon[type], &list->polygon_max[type], sizeof(struct m3_polygon));
	polygon = &list->polygon[type][list->polygon_count[type]++];
	polygon->vertex = list->vertex_count;
	polygon->material = list->material_count - 1;
	polygon->lod = lod;
	polygon->min_y = (int)ceilf(MAX(min_y, view->min_y + 0.5f) - 0.5f);
	polygon->max_y = (int)floorf(MIN(max_y, view->max_y + 0.5f) - 0.5f);
	polygon->count = count;
	list->vertex_count += count;
}

/**
 * Set the material of a polygon from its header.
 */
static void material_set(struct m3_material* material, const UINT32* header, const struct instance* instance, float alpha)
{
	const struct node_state* state = &instance->state;
	UINT32 color;
	float scale;

	memset(material, 0, sizeof(*material));
	material->view = instance->view;
	material->alpha = alpha;
	material->fog = ((header[6] >> 11) & 0x1f) * (1.0f / 16.0f);
	if (!(header[6] & 0x10000))
		material->flags |= M3_FLAG_LIGHTED;

	if (header[1] & 0x02)
		color = header[4] >> 8;
	else
		color = geo.memory->polygon[(instance->color_table + ((header[4] >> 8) & 0xfff)) & (M3_POLYGON_SIZE - 1)];
	/* the translator map has more range */
	scale = header[4] & 0x80 ? 16.0f / 255.0f : 1.0f / 255.0f;
	material->color[0] = ((color >> 16) & 0xff) * scale;
	material->color[1] = ((color >> 8) & 0xff) * scale;
	material->color[2] = (color & 0xff) * scale;

	if (header[6] & 0x400) {
		unsigned width = (header[3] >> 3) & 7;
		unsigned height = header[3] & 7;
		unsigned format = (header[6] >> 7) & 7;
		int contour = (header[6] & 0x80000000) != 0 && format != 7;

		if (width >= 6)
			width = 0;
		if (height >= 6)
			height = 0;
		material->flags |= M3_FLAG_TEXTURE;
		material->plane = contour && format >= 1 && format <= 4 ? format + 7 : format;
		material->page = (header[4] >> 6) & 1;
		material->x = (((header[4] & 0x1f) << 1) | ((header[5] >> 7) & 1)) * 32;
		material->y = (header[5] & 0x1f) * 32;
		if (state->texture_offset) {
			material->x = (material->x + state->texture_x) & (M3_SHEET_WIDTH - 1);
			material->y = (material->y + state->texture_y) & (M3_SHEET_HEIGHT - 1);
			material->page ^= state->texture_page;
		}
		material->width = 5 + width;
		material->height = 5 + height;
		material->levels = 4 + MIN(width, height);
		if (header[2] & 0x02)
			material->flags |= M3_FLAG_MIRROR_U;
		if (header[2] & 0x01)
			material->flags |= M3_FLAG_MIRROR_V;
		/* the wrap of the filter would put the border of the opposite side around the images with a contour */
		if ((header[3] & 0x80) && !(header[6] & 0x80000000))
			material->flags |= M3_FLAG_SMOOTH_U;
		if ((header[3] & 0x40) && !(header[6] & 0x80000000))
			material->flags |= M3_FLAG_SMOOTH_V;
		if (contour)
			material->flags |= M3_FLAG_CONTOUR;
		else if (header[6] & 0x80000007)
			material->flags |= M3_FLAG_ALPHA;
		if (((header[6] >> 24) & 0x7f) == 2)
			material->flags |= M3_FLAG_INVERTED;
		if (header[2] & 0x10) {
			material->flags |= M3_FLAG_MICRO;
			material->micro_id = (header[2] >> 5) & 7;
			material->micro_lod = (header[2] >> 2) & 3;
		}
	}
}

static void model_draw(struct m3_list* list, const struct instance* instance)
{
	static const UINT8 bit_count[16] = { 0, 1, 1, 2, 1, 2, 2, 3, 1, 2, 2, 3, 2, 3, 3, 4 };
	const struct eye* eye = &geo.eye[instance->view];
	const struct m3_view* view = &geo.frame->view[instance->view];
	const float(*m)[4] = (const float(*)[4]) instance->state.matrix;
	const UINT32* model = instance->model;
	const float vertex_scale = geo.step == 0x10 ? 1.0f / 128.0f : 1.0f / 2048.0f;
	const float lod_scale = eye->cotangent * (geo.step == 0x10 ? 1.0f / 4096.0f : 1.0f / 16384.0f);
	const float normal_scale = 1.0f / instance->state.scale;
	struct model_vertex vertex[4];
	UINT32 last[7];
	float sun[3];
	int i;

	/* the light in the coordinates of the model */
	for (i = 0; i < 3; ++i)
		sun[i] = (m[0][i] * eye->sun[0] + m[1][i] * eye->sun[1] + m[2][i] * eye->sun[2]) * normal_scale;

	memset(vertex, 0, sizeof(vertex));
	memset(last, 0xff, sizeof(last));

	for (;;) {
		const UINT32* header = model;
		const UINT32* data = model + 7;
		struct eye_vertex out[4];
		int count, shared, smooth, lighted, type;
		float normal[3], eye_normal[3];
		float side, distance, alpha, lod, uv_scale;

		if (model + 7 + 16 > instance->model_end || header[6] == 0)
			return;
		/* the first polygon can't share vertices */
		if (model == instance->model && (header[0] & 0x0f))
			return;

		count = header[0] & 0x40 ? 4 : 3;
		shared = 0;
		for (i = 0; i < 4; ++i)
			if (header[0] & (1 << i))
				vertex[shared++] = vertex[i];
		for (i = shared; i < count; ++i) {
			float a = ((INT32)data[0] >> 8) * vertex_scale;
			float b = ((INT32)data[1] >> 8) * vertex_scale;
			float c = ((INT32)data[2] >> 8) * vertex_scale;
			vertex[i].z = m[0][0] * a + m[0][1] * b + m[0][2] * c + m[0][3];
			vertex[i].x = m[1][0] * a + m[1][1] * b + m[1][2] * c + m[1][3];
			vertex[i].y = m[2][0] * a + m[2][1] * b + m[2][2] * c + m[2][3];
			vertex[i].normal[0] = data[0] & 0xff;
			vertex[i].normal[1] = data[1] & 0xff;
			vertex[i].normal[2] = data[2] & 0xff;
			vertex[i].uv = data[3];
			data += 4;
		}
		model += 7 + MAX(count - bit_count[header[0] & 0x0f], 0) * 4;

		if ((header[0] & 0x300) == 0x300)
			goto next;

		for (i = 0; i < 3; ++i)
			normal[i] = ((INT32)header[1 + i] >> 8) * (1.0f / 4194304.0f);
		for (i = 0; i < 3; ++i)
			eye_normal[i] = m[i][0] * normal[0] + m[i][1] * normal[1] + m[i][2] * normal[2];
		distance = vertex[0].z * eye_normal[0] + vertex[0].x * eye_normal[1] + vertex[0].y * eye_normal[2];
		side = 1;
		if (distance > 0) {
			if (!(header[1] & 0x10))
				goto next;
			side = -1;
			distance = -distance;
		}

		/* also over 32 is opaque */
		alpha = header[6] & 0x800000 ? 1.0f : MIN(((header[6] >> 18) & 0x3f) * (1.0f / 32.0f), 1.0f);
		if (header[0] & 0x200)
			alpha *= 0.5f;
		alpha *= instance->state.alpha;
		if (alpha < 1.0f / 32.0f)
			goto next;

		/* the fields of the header that don't change the material are the normal, the polygon number, and the shared vertices */
		if ((last[0] ^ header[0]) & 0x300
			|| ((last[1] ^ header[1]) & 0x02)
			|| ((last[2] ^ header[2]) & 0xff)
			|| ((last[3] ^ header[3]) & 0xff)
			|| last[4] != header[4]
			|| ((last[5] ^ header[5]) & 0xff)
			|| last[6] != header[6]
			|| last[0] == 0xffffffff) {
			if (list->material_count == list->material_max)
				list->material = list_grow(list->material, &list->material_max, sizeof(struct m3_material));
			material_set(&list->material[list->material_count++], header, instance, alpha);
			memcpy(last, header, sizeof(last));
			last[0] &= 0x7fffffff;
		}

		lighted = !(header[6] & 0x10000);
		smooth = (header[1] & 0x08) != 0;
		uv_scale = header[1] & 0x40 ? 1.0f : 1.0f / 8.0f;
		for (i = 0; i < count; ++i) {
			const struct model_vertex* v = &vertex[i];
			struct eye_vertex* o = &out[i];
			float shade, light;

			o->z = v->z;
			o->x = v->x;
			o->y = v->y;
			o->u = (v->uv >> 16) * uv_scale;
			o->v = (v->uv & 0xffff) * uv_scale;
			o->specular = 0;

			shade = 0;
			if (smooth) {
				if (lighted)
					shade = (v->normal[0] * sun[0] + v->normal[1] * sun[1] + v->normal[2] * sun[2]) * side * (1.0f / 127.0f);
			} else if (header[1] & 0x20) {
				if (header[0] & 0x80)
					shade = (UINT8)v->normal[0] * (1.0f / 255.0f);
				else
					shade = v->normal[0] * (1.0f / 127.0f);
			} else if (i != 0) {
				o->light = out[0].light;
				o->specular = out[0].specular;
				continue;
			} else if (lighted)
				shade = (normal[0] * sun[0] + normal[1] * sun[1] + normal[2] * sun[2]) * side;

			if (!lighted) {
				/* the luminous polygons of the step 1.5 are brighter */
				if (geo.step != 0x15)
					o->light = 1;
				else if (!smooth && (header[1] & 0x20))
					o->light = MAX(1 + shade + eye->ambient, 0);
				else
					o->light = 1.5f;
				continue;
			}

			shade = clampf(shade, -1, 1);
			if (!geo.light_unclamped || alpha < 1)
				shade = MAX(shade, 0);
			light = shade * eye->sun_intensity + eye->ambient;
			if (geo.step == 0x10)
				light = MIN(light, 1);
			o->light = MAX(light, 0);

			if (header[0] & 0x80) {
				float specular;
				if (smooth)
					specular = geo.power[(header[6] >> 5) & 3][(int)(MAX(shade, 0) * 256)];
				else
					specular = MAX(eye->sun[0] - 2 * shade * side * eye_normal[0] * normal_scale, 0);
				o->specular = specular * eye->sun_intensity * ((header[0] >> 26) * (1.0f / 63.0f));
			}
		}

		type = M3_KIND_OPAQUE;
		if (header[6] & 0x08)
			type = M3_KIND_LAYERED;
		else if (alpha < 1 || (list->material[list->material_count - 1].flags & M3_FLAG_ALPHA))
			type = M3_KIND_TRANSLUCENT;
		type = M3_CLASS(view->priority, (header[6] >> 4) & 1, type);

		lod = -distance * lod_scale * (header[5] >> 8);
		lod = lod > 0 ? 1.0f / lod : FLT_MAX;
		polygon_add(list, type, eye, view, out, count, lod);

next:
		if (header[1] & 0x04)
			return;
	}
}

/**
 * Allocate the memory, returns 0 on success.
 */
int m3_geometry_start(void)
{
	/* exponent and gain of the specular reflection */
	static const float exponent[4] = { 8, 16, 32, 64 };
	static const float gain[4] = { 1.6f, 1.6f, 2.4f, 3.2f };
	int i, j;

	for (i = 0; i < 4; ++i)
		for (j = 0; j <= 256; ++j)
			geo.power[i][j] = gain[i] * powf(j * (1.0f / 256.0f), exponent[i]);
	geo.instance = auto_malloc(INSTANCE_MAX * sizeof(struct instance));
	return geo.instance ? 0 : 1;
}

static int translucent_compare(const void* void_a, const void* void_b)
{
	const struct m3_translucent* a = void_a;
	const struct m3_translucent* b = void_b;

	if (a->w != b->w)
		return a->w < b->w ? -1 : 1;
	if (a->list != b->list)
		return a->list < b->list ? -1 : 1;
	return a->polygon < b->polygon ? -1 : 1;
}

/**
 * Sort the translucent polygons.
 */
static void translucent_sort(struct m3_frame* frame)
{
	unsigned pass, l, i, j;
	unsigned count = 0;

	for (l = 0; l < frame->list_count; ++l)
		for (pass = 0; pass < M3_PASS_MAX; ++pass)
			count += frame->list[l].polygon_count[pass * M3_KIND_MAX + M3_KIND_TRANSLUCENT];
	if (count > frame->translucent_max) {
		frame->translucent_max = count * 2;
		frame->translucent = realloc(frame->translucent, frame->translucent_max * sizeof(struct m3_translucent));
		if (!frame->translucent)
			fatalerror("Out of memory for the Model 3 polygons\n");
	}
	count = 0;
	for (pass = 0; pass < M3_PASS_MAX; ++pass) {
		unsigned type = pass * M3_KIND_MAX + M3_KIND_TRANSLUCENT;
		frame->translucent_first[pass] = count;
		for (l = 0; l < frame->list_count; ++l) {
			const struct m3_list* list = &frame->list[l];
			for (i = 0; i < list->polygon_count[type]; ++i) {
				const struct m3_polygon* polygon = &list->polygon[type][i];
				const struct m3_vertex* v = &list->vertex[polygon->vertex];
				struct m3_translucent* t = &frame->translucent[count++];
				float w = 0;
				for (j = 0; j < polygon->count; ++j)
					w += v[j].w;
				t->w = w / polygon->count;
				t->list = l;
				t->polygon = i;
			}
		}
		qsort(frame->translucent + frame->translucent_first[pass], count - frame->translucent_first[pass], sizeof(struct m3_translucent), translucent_compare);
	}
	frame->translucent_first[M3_PASS_MAX] = count;
}

/**
 * Get all the polygons of the display list.
 */
void m3_geometry(struct m3_frame* frame, const struct m3_memory* memory, int step, int light_unclamped)
{
	UINT32 address = 0x800000;
	unsigned loop = 0;
	int count = 1;
	int i;

	geo.memory = memory;
	geo.frame = frame;
	geo.step = step;
	geo.offset = step == 0x10 ? 2 : 0;
	geo.light_unclamped = light_unclamped;
	geo.node_count = 0;
	geo.chain_count = 0;
	geo.color_table = 0x400;
	geo.instance_count = 0;
	frame->view_count = 0;

	/* the list ends with 0x01000000 */
	while ((address & 0xffffff) != 0 && loop < M3_VIEW_MAX) {
		const UINT32* node = node_pointer(address & 0xffffff);
		if (!node)
			break;
		++loop;
		if (!(node[0] & 0x20))
			view_draw(node);
		if (node[1] & 0x01000000)
			break;
		address = node[1];
	}

#ifdef _OPENMP
	/* more lists than threads, as the models have different sizes */
	if (omp_get_max_threads() > 1)
		count = MIN(MIN(omp_get_max_threads() * 4, M3_LIST_MAX), (int)(geo.instance_count / 16) + 1);
#pragma omp parallel for schedule(dynamic)
#endif
	for (i = 0; i < count; ++i) {
		struct m3_list* list = &frame->list[i];
		unsigned j;
		list->vertex_count = 0;
		list->material_count = 0;
		memset(list->polygon_count, 0, sizeof(list->polygon_count));
		for (j = geo.instance_count * i / count; j < geo.instance_count * (i + 1) / count; ++j)
			model_draw(list, &geo.instance[j]);
	}
	frame->list_count = count;
	translucent_sort(frame);
}

