// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Hikaru draw list
 *
 * It's what the two renderers have in common. The emulation thread copies the
 * textures that are new or changed, because the texture memory can change at
 * any time. The asynchronous thread sorts the polygons and prepares the draws
 * of a scene. The two threads never use the same data at the same time,
 * because the emulation starts a new frame only after the others are idle.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * The rules of the drawing are not documented, and what follows is a guess
 * that gives the pictures expected in the games:
 * - The order of the types, the background, the polygons with holes, the opaque
 *   ones, the shadows and the translucent ones.
 * - The unit of the depth bias.
 *
 * The hardware sorts the translucent pixels. Here the triangles are sorted.
 */

#include <math.h>
#include "driver.h"
#include "vidhrdw/hikaru3d.h"

#define TEXTURE_HASH 1024
#define TEXTURE_BYTES_MAX (64 * 1024 * 1024)
#define TEXTURE_AGE_MIN 4 /* scenes before evicting a texture */

/* depth of a unit of the bias when sorting */
#define BIAS_SORT (1.0f / 65536)

#define STATE_HASH 1024

struct cached_texture {
	UINT32 key; /* 0 if not used */
	UINT16 next;
	unsigned version; /* of the texture memory when it was copied */
	unsigned checked; /* last version compared */
	unsigned used; /* last scene */
	unsigned bytes;
};

struct unique {
	struct hikaru_state state;
	UINT32 next; /* index + 1 in the list of the hash */
};

/* state of the emulation thread, and of the asynchronous one */
static struct {
	unsigned frame;
	unsigned serial; /* of the last scene */
	struct cached_texture texture[HIKARU_TEXTURE_MAX];
	UINT16 hash[TEXTURE_HASH];
	UINT16 unused[HIKARU_TEXTURE_MAX];
	unsigned unused_count;
	unsigned bytes;
	HIKARU_VECTOR(UINT16, scene_texture); /* index of the textures of the scene */
	struct sorted {
		float depth;
		UINT32 order;
		UINT32 mesh, index;
	}* sorted;
	unsigned sorted_max;
	HIKARU_VECTOR(struct unique, unique); /* states of the scene */
	UINT32 unique_hash[STATE_HASH]; /* index + 1 */
	HIKARU_VECTOR(UINT32, mesh_unique); /* state of each mesh */
} build;

struct hikaru_draw_list hikaru_work;

/*
 * Textures, in the emulation thread
 */

static unsigned texture_levels(const struct hikaru_texture* t)
{
	return MIN(t->width, t->height) + 1;
}

static int area_changed(unsigned bank, unsigned x, unsigned y, unsigned width, unsigned height, unsigned version)
{
	unsigned row, column;

	for (row = y / HIKARU_TILE; row <= (y + height - 1) / HIKARU_TILE; ++row)
		for (column = x / HIKARU_TILE; column <= (x + width - 1) / HIKARU_TILE; ++column)
			if (hikaru_tile_version[bank][row][column] > version)
				return 1;
	return 0;
}

static int texture_changed(const struct hikaru_texture* t, unsigned version)
{
	unsigned bank, x, y, width, height;
	unsigned level;

	for (level = 0; level < texture_levels(t); ++level)
		if (hikaru_texture_level(t, level, &bank, &x, &y, &width, &height) && area_changed(bank, x, y, width, height, version))
			return 1;
	return 0;
}

/**
 * Convert a level, with a separate loop for each format to let the compiler
 * vectorize them.
 */
static void texture_decode(UINT8* out, unsigned format, const UINT16* in, unsigned width, unsigned height)
{
	unsigned x, y;

	for (y = 0; y < height; ++y, in += HIKARU_TEXTURE_WIDTH) {
		UINT16* restrict out16 = (UINT16*)out;
		UINT32* restrict out32 = (UINT32*)out;

		switch (format) {
		case HIKARU_FORMAT_1555 :
			for (x = 0; x < width; ++x)
				out16[x] = in[x] << 11 | (in[x] << 1 & 0x07c0) | (in[x] >> 9 & 0x003e) | in[x] >> 15;
			out += width * 2;
			break;
		case HIKARU_FORMAT_4444 :
			for (x = 0; x < width; ++x)
				out16[x] = in[x] << 12 | (in[x] << 4 & 0x0f00) | (in[x] >> 4 & 0x00f0) | in[x] >> 12;
			out += width * 2;
			break;
		case HIKARU_FORMAT_I4 :
			for (x = 0; x < width; ++x) {
				out16[x * 2] = (in[x] >> 12) * 0x1111;
				out16[x * 2 + 1] = (in[x] >> 8 & 0xf) * 0x1111;
				out16[width * 2 + x * 2] = (in[x] >> 4 & 0xf) * 0x1111;
				out16[width * 2 + x * 2 + 1] = (in[x] & 0xf) * 0x1111;
			}
			out += width * 8;
			break;
		default :
			for (x = 0; x < width; ++x)
				out32[x] = (in[x] & 0xff) * 0x010101 | (UINT32)(in[x] >> 8) << 24;
			out += width * 4;
			break;
		}
	}
}

static void texture_upload(unsigned index, const struct hikaru_texture* t)
{
	/* bytes of the texels for each word of the memory */
	unsigned bytes = t->format == HIKARU_FORMAT_I4 ? 8 : t->format == HIKARU_FORMAT_LA8 ? 4 : 2;
	unsigned deep = t->format == HIKARU_FORMAT_I4;
	unsigned bank, x, y, width, height;
	struct hikaru_upload* upload;
	unsigned size = 0;
	unsigned level;

	for (level = 0; level < texture_levels(t); ++level)
		size += bytes << (t->width + t->height - level * 2);
	/* the alignment of the biggest texel */
	size = (size + 3) & ~3;
	HIKARU_RESERVE(&hikaru_work, upload, 1);
	HIKARU_RESERVE(&hikaru_work, texel, size);
	upload = &hikaru_work.upload[hikaru_work.upload_count++];
	memset(upload, 0, sizeof(*upload));
	upload->texture = index;
	upload->width = 1 << (t->width + deep);
	upload->height = 1 << (t->height + deep);
	upload->levels = texture_levels(t);
	upload->format = t->format == HIKARU_FORMAT_1555 ? HIKARU_TEXEL_5551 : t->format == HIKARU_FORMAT_LA8 ? HIKARU_TEXEL_8888 : HIKARU_TEXEL_4444;
	upload->offset = hikaru_work.texel_count;

	build.bytes += size - build.texture[index].bytes;
	build.texture[index].bytes = size;

	size = hikaru_work.texel_count;
	for (level = 0; level < texture_levels(t); ++level) {
		if (hikaru_texture_level(t, level, &bank, &x, &y, &width, &height))
			texture_decode(hikaru_work.texel + size, t->format, hikaru_texram[bank] + y * HIKARU_TEXTURE_WIDTH + x, width, height);
		else
			memset(hikaru_work.texel + size, 0, bytes << (t->width + t->height - level * 2));
		size += bytes << (t->width + t->height - level * 2);
	}
	hikaru_work.texel_count = (size + 3) & ~3;
}

/**
 * Get the index of a texture, queuing its upload if it's new or changed.
 */
static unsigned texture_get(const struct hikaru_texture* t)
{
	UINT32 key = 1 | (t->x / 16) << 1 | (t->y / 16) << 8 | t->bank << 14 | t->format << 15 | (t->width - 4) << 18 | (t->height - 4) << 21;
	unsigned hash = (key * 0x9e3779b1U) >> 22;
	struct cached_texture* g;
	unsigned index;

	if (t->format != HIKARU_FORMAT_1555 && t->format != HIKARU_FORMAT_4444 && t->format != HIKARU_FORMAT_I4 && t->format != HIKARU_FORMAT_LA8)
		return 0;
	for (index = build.hash[hash]; index; index = build.texture[index].next)
		if (build.texture[index].key == key)
			break;
	g = &build.texture[index];
	if (!index) {
		if (!build.unused_count)
			return 0;
		index = build.unused[--build.unused_count];
		g = &build.texture[index];
		g->key = key;
		g->next = build.hash[hash];
		g->bytes = 0;
		build.hash[hash] = index;
	} else {
		if (g->checked == hikaru_texture_version || !texture_changed(t, g->version)) {
			g->checked = hikaru_texture_version;
			g->used = build.frame;
			return index;
		}
	}
	texture_upload(index, t);
	g->version = g->checked = hikaru_texture_version;
	g->used = build.frame;
	return index;
}

/**
 * Forget all the textures.
 */
static void texture_clear(void)
{
	unsigned i;

	memset(build.texture, 0, sizeof(build.texture));
	memset(build.hash, 0, sizeof(build.hash));
	build.unused_count = 0;
	/* the index 0 is not used */
	for (i = HIKARU_TEXTURE_MAX - 1; i > 0; --i)
		build.unused[build.unused_count++] = i;
	build.bytes = 0;
	hikaru_work.upload_count = hikaru_work.texel_count = 0;
}

/**
 * Delete the textures not used recently, when they are too many.
 */
static void texture_evict(void)
{
	unsigned age, i;

	for (age = 256; (build.bytes > TEXTURE_BYTES_MAX || build.unused_count < HIKARU_TEXTURE_MAX / 4) && age >= TEXTURE_AGE_MIN; age /= 4)
		for (i = 0; i < TEXTURE_HASH; ++i) {
			UINT16* link = &build.hash[i];
			while (*link) {
				unsigned index = *link;
				struct cached_texture* t = &build.texture[index];
				struct hikaru_upload* upload;
				if (build.frame - t->used < age) {
					link = &t->next;
					continue;
				}
				*link = t->next;
				t->key = 0;
				build.bytes -= t->bytes;
				build.unused[build.unused_count++] = index;
				HIKARU_RESERVE(&hikaru_work, upload, 1);
				upload = &hikaru_work.upload[hikaru_work.upload_count++];
				memset(upload, 0, sizeof(*upload));
				upload->texture = index;
				upload->remove = 1;
			}
		}
}

void hikaru_draw_texture(const struct hikaru_scene* scene)
{
	unsigned i;

	if (hikaru_work.lost) {
		hikaru_work.lost = 0;
		build.serial = ~0;
		texture_clear();
	}
	if (scene->serial == build.serial)
		return;
	build.serial = scene->serial;
	++build.frame;
	hikaru_work.scene_changed = 1;

	build.scene_texture_count = 0;
	HIKARU_RESERVE(&build, scene_texture, scene->texture_count);
	for (i = 0; i < scene->texture_count; ++i) {
		/* the size is never 0, but for the materials without texture */
		build.scene_texture[i] = scene->texture[i].width ? texture_get(&scene->texture[i]) : 0;
	}
	build.scene_texture_count = scene->texture_count;
	texture_evict();
}

/*
 * Polygons, in the asynchronous thread
 */

static unsigned sampler_get(const struct hikaru_texture* t)
{
	unsigned u = t->mirror_u ? 1 : t->repeat_u ? 0 : 2;
	unsigned v = t->mirror_v ? 1 : t->repeat_v ? 0 : 2;
	unsigned filter = t->filter == HIKARU_FILTER_NEAREST ? 0 : t->filter == HIKARU_FILTER_BILINEAR ? 1 : 2;

	return filter * 9 + v * 3 + u;
}

/**
 * A light sent without a direction reaches all the sides.
 */
static int light_flat(const struct hikaru_light* l)
{
	return l->type == HIKARU_ATTENUATION_LINEAR && l->attenuation[0] == 1 && l->attenuation[1] == 1
		&& (l->flags & HIKARU_LIGHT_DIRECTION) && l->direction[0] == 0 && l->direction[1] == 0 && l->direction[2] == 0;
}

static int light_used(const struct hikaru_light* l)
{
	return (l->flags & HIKARU_LIGHT_ON) && (l->color[0] || l->color[1] || l->color[2]);
}

static int light_cone(const struct hikaru_light* l)
{
	return (l->flags & HIKARU_LIGHT_POSITION) && (l->flags & HIKARU_LIGHT_CONE) && (l->cone[0] != 0 || l->cone[1] != 0 || l->cone[2] != 0);
}

/**
 * Check if a mesh has a highlight, whose color is in the vertices.
 */
static int mesh_specular(const struct hikaru_scene* scene, const struct hikaru_mesh* mesh)
{
	const UINT32* index = &scene->index[mesh->first];
	unsigned i;

	for (i = 0; i < mesh->count; ++i) {
		const UINT8* specular = scene->vertex[index[i]].specular;
		if (specular[0] | specular[1] | specular[2])
			return 1;
	}
	return 0;
}

/**
 * Get the drawing state of a mesh.
 */
static void mesh_state(struct hikaru_state* state, const struct hikaru_scene* scene, const struct hikaru_mesh* mesh, unsigned pass)
{
	const struct hikaru_material* m = &scene->material[mesh->material];
	const struct hikaru_viewport* v = &scene->viewport[mesh->viewport];
	unsigned i, count;

	memset(state, 0, sizeof(*state));
	state->pass = pass;
	state->viewport = mesh->viewport;
	if (pass != HIKARU_PASS_BACKGROUND)
		state->depth_bias = mesh->depth_bias;
	if (mesh->pattern & 0xf) {
		state->pattern = mesh->pattern & 0x1f;
		state->program |= HIKARU_DRAW_PATTERN;
	}
	if (m->texture) {
		const struct hikaru_texture* t = &scene->texture[mesh->texture];
		state->program |= HIKARU_DRAW_TEXTURE | t->combine << HIKARU_DRAW_COMBINE_SHIFT;
		state->texture = build.scene_texture[mesh->texture];
		state->sampler = sampler_get(t);
		state->lod_bias = t->bias;
	}
	if (m->two_colors)
		state->program |= HIKARU_DRAW_TWO_COLORS;
	if (m->shading != HIKARU_SHADING_NONE) {
		const struct hikaru_lightset* ls = &scene->lightset[mesh->lightset];
		state->shading = m->shading;
		state->lightset = mesh->lightset;
		state->program |= HIKARU_DRAW_LIT;
		if (m->shading != HIKARU_SHADING_PLAIN && mesh_specular(scene, mesh))
			state->program |= HIKARU_DRAW_SPECULAR;
		for (i = count = 0; i < HIKARU_LIGHTS; ++i)
			if (light_used(&ls->light[i]) && !light_flat(&ls->light[i])) {
				++count;
				if (light_cone(&ls->light[i]))
					state->program |= HIKARU_DRAW_CONE;
			}
		state->program |= count << HIKARU_DRAW_LIGHTS_SHIFT;
	}
	if (v->fog_scale > 0 && v->fog_near > 0) {
		if (v->fog_behind) {
			if (v->fog_type == 0 && pass == HIKARU_PASS_SOLID)
				state->program |= HIKARU_DRAW_FADE;
		} else if (m->fog) {
			state->program |= HIKARU_DRAW_FOG;
		}
	}
	if (pass == HIKARU_PASS_SOLID) {
		if (mesh->type == HIKARU_TYPE_TRANSPARENT)
			state->program |= HIKARU_DRAW_HOLES;
	} else {
		state->program |= HIKARU_DRAW_BLEND;
		state->blend = m->blend;
	}
}

/**
 * Get the index of a state, the same for the equal ones.
 */
static UINT32 unique_get(const struct hikaru_state* state)
{
	const UINT8* data = (const UINT8*)state;
	struct unique* u;
	UINT32 hash = 0;
	UINT32 index;
	unsigned i;

	for (i = 0; i < sizeof(*state); ++i)
		hash = hash * 31 + data[i];
	hash = (hash ^ hash >> 10) % STATE_HASH;
	for (index = build.unique_hash[hash]; index; index = build.unique[index - 1].next)
		if (memcmp(&build.unique[index - 1].state, state, sizeof(*state)) == 0)
			return index - 1;
	HIKARU_RESERVE(&build, unique, 1);
	u = &build.unique[build.unique_count++];
	u->state = *state;
	u->next = build.unique_hash[hash];
	build.unique_hash[hash] = build.unique_count;
	return build.unique_count - 1;
}

/**
 * Add some triangles, to the last draw if it has the same state.
 */
static void draw_add(const struct hikaru_scene* scene, unsigned unique, unsigned first, unsigned count, int* clear)
{
	struct hikaru_draw* draw = &hikaru_work.draw[hikaru_work.draw_count - 1];

	if (*clear || draw->state_index != unique) {
		HIKARU_RESERVE(&hikaru_work, draw, 1);
		draw = &hikaru_work.draw[hikaru_work.draw_count++];
		draw->state = build.unique[unique].state;
		draw->state_index = unique;
		draw->clear = *clear;
		draw->first = hikaru_work.index_count;
		draw->count = 0;
		*clear = 0;
	}
	HIKARU_RESERVE(&hikaru_work, index, count);
	memcpy(hikaru_work.index + hikaru_work.index_count, scene->index + first, count * sizeof(UINT32));
	hikaru_work.index_count += count;
	draw->count += count;
}

/**
 * Draw all the meshes of a type, in the order of the commands.
 */
static void type_build(const struct hikaru_scene* scene, unsigned priority, unsigned type, int* clear)
{
	unsigned i;

	for (i = 0; i < scene->mesh_count; ++i) {
		const struct hikaru_mesh* mesh = &scene->mesh[i];
		if (mesh->type == type && scene->viewport[mesh->viewport].priority == priority)
			draw_add(scene, build.mesh_unique[i], mesh->first, mesh->count, clear);
	}
}

static int sorted_compare(const void* void_a, const void* void_b)
{
	const struct sorted* a = void_a;
	const struct sorted* b = void_b;

	if (a->depth != b->depth)
		return a->depth > b->depth ? -1 : 1;
	return a->order < b->order ? -1 : 1;
}

/**
 * Draw the translucent triangles from the farthest one.
 */
static void translucent_build(const struct hikaru_scene* scene, unsigned priority, int* clear)
{
	unsigned count = 0;
	unsigned i, j;

	for (i = 0; i < scene->mesh_count; ++i) {
		const struct hikaru_mesh* mesh = &scene->mesh[i];
		float scale;
		if (mesh->type != HIKARU_TYPE_TRANSLUCENT || scene->viewport[mesh->viewport].priority != priority)
			continue;
		if (count + mesh->count / 3 > build.sorted_max)
			build.sorted = hikaru_vector_grow(build.sorted, &build.sorted_max, count + mesh->count / 3, sizeof(*build.sorted));
		scale = -(1 - mesh->depth_bias * BIAS_SORT) / 3;
		for (j = 0; j < mesh->count; j += 3) {
			const UINT32* index = &scene->index[mesh->first + j];
			struct sorted* s = &build.sorted[count];
			s->depth = (scene->vertex[index[0]].position[2] + scene->vertex[index[1]].position[2] + scene->vertex[index[2]].position[2]) * scale;
			s->order = count++;
			s->mesh = i;
			s->index = mesh->first + j;
		}
	}
	if (!count)
		return;
	qsort(build.sorted, count, sizeof(*build.sorted), sorted_compare);

	for (i = 0; i < count; ++i)
		draw_add(scene, build.mesh_unique[build.sorted[i].mesh], build.sorted[i].index, 3, clear);
}

void hikaru_draw_prepare(const struct hikaru_scene* scene, struct hikaru_mix* mix)
{
	static const UINT8 order[] = {
		HIKARU_TYPE_BACKGROUND, HIKARU_TYPE_TRANSPARENT, HIKARU_TYPE_OPAQUE, HIKARU_TYPE_SHADOW_A, HIKARU_TYPE_SHADOW_B
	};
	unsigned used = 0;
	unsigned priority, i;

	hikaru_work.mix = mix;
	hikaru_work.mix_changed = 1;
	if (!hikaru_work.scene_changed)
		return;
	hikaru_work.scene = scene;
	hikaru_work.index_count = hikaru_work.draw_count = 0;
	build.unique_count = 0;
	memset(build.unique_hash, 0, sizeof(build.unique_hash));
	build.mesh_unique_count = 0;
	HIKARU_RESERVE(&build, mesh_unique, scene->mesh_count);
	for (i = 0; i < scene->mesh_count; ++i) {
		const struct hikaru_mesh* mesh = &scene->mesh[i];
		struct hikaru_state state;
		used |= 1 << scene->viewport[mesh->viewport].priority;
		mesh_state(&state, scene, mesh, mesh->type == HIKARU_TYPE_BACKGROUND ? HIKARU_PASS_BACKGROUND : mesh->type == HIKARU_TYPE_TRANSLUCENT ? HIKARU_PASS_TRANSLUCENT : HIKARU_PASS_SOLID);
		build.mesh_unique[i] = unique_get(&state);
	}
	hikaru_work.state_count = build.unique_count;
	for (priority = 0; priority < HIKARU_PRIORITIES; ++priority) {
		int clear = 1;
		if (!BIT(used, priority))
			continue;
		for (i = 0; i < sizeof(order); ++i)
			type_build(scene, priority, order[i], &clear);
		translucent_build(scene, priority, &clear);
	}
}

/*
 * State of a draw, for the renderers
 */

void hikaru_draw_ambient(const struct hikaru_state* state, float* ambient)
{
	const struct hikaru_viewport* v = &hikaru_work.scene->viewport[state->viewport];
	const float unit = 1.0f / 255;
	int i;

	/* the ambient of the vertices has 255 as the full color */
	for (i = 0; i < 3; ++i)
		ambient[i] = state->shading == HIKARU_SHADING_LIGHT ? v->ambient[i] * unit * unit : state->shading == HIKARU_SHADING_EMISSION ? unit : 0;
}

void hikaru_draw_fog(const struct hikaru_state* state, float* fog)
{
	const struct hikaru_viewport* v = &hikaru_work.scene->viewport[state->viewport];

	fog[0] = v->near / v->fog_near;
	if (!(state->program & HIKARU_DRAW_FADE))
		fog[0] -= 1 / v->fog_scale;
	fog[1] = v->fog_scale;
}

void hikaru_draw_lighting(const struct hikaru_state* state, struct hikaru_lighting* lighting)
{
	const struct hikaru_lightset* ls = &hikaru_work.scene->lightset[state->lightset];
	int i, j;

	memset(lighting, 0, sizeof(*lighting));
	for (i = 0; i < HIKARU_LIGHTS; ++i) {
		const struct hikaru_light* l = &ls->light[i];
		float (*out)[4] = &lighting->light[lighting->count * 4];
		int position = (l->flags & HIKARU_LIGHT_POSITION) && !(l->type == HIKARU_ATTENUATION_LINEAR && l->attenuation[0] == 1 && l->attenuation[1] == 1);
		if (!light_used(l))
			continue;
		if (light_flat(l)) {
			for (j = 0; j < 3; ++j)
				lighting->flat[j] += l->color[j] * (1.0f / 255);
			continue;
		}
		for (j = 0; j < 3; ++j) {
			out[0][j] = position ? l->position[j] : l->direction[j];
			out[1][j] = l->color[j] * (1.0f / 255);
		}
		out[0][3] = position;
		out[1][3] = l->ambient * (1.0f / 16);
		out[2][0] = l->attenuation[0];
		out[2][1] = l->attenuation[1];
		out[2][2] = l->type;
		out[2][3] = l->cone_cos;
		out[3][3] = 0;
		if (position && light_cone(l)) {
			float length = sqrtf(l->cone[0] * l->cone[0] + l->cone[1] * l->cone[1] + l->cone[2] * l->cone[2]);
			for (j = 0; j < 3; ++j)
				out[3][j] = -l->cone[j] / length;
			out[3][3] = l->cone_scale;
			for (j = 0; j < 16; ++j)
				lighting->ramp[lighting->count][j] = ls->ramp[i][j] * (1.0f / 1024);
			lighting->cone = 1;
		}
		++lighting->count;
	}
}

void hikaru_draw_start(void)
{
	texture_clear();
	build.serial = ~0;
}

