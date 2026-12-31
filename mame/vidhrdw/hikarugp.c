// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Hikaru command processor, 315-6083 "Antarctic"
 *
 * registers:
 *  000000 screen mode and memory layout -000054, except the three below
 *  00000c texture transfer, address of the table in the command RAM
 *  000010 texture transfer, number of entries of the table
 *  000014 texture transfer, start and busy
 *  000058 start of the command list, with 3
 *  000070 address of the command list
 *  000074 two stack pointers of the command list -000078
 *  000084 interrupt mask, a bit set stops the interrupt
 *  000088 interrupt status, a bit written 0 is cleared:
 *         0 - end of the texture transfer, 2 - end of the command list,
 *         7 - interrupt of the 2D chip, the others are errors
 *  00008c order of the texture memory seen from the bus,
 *         01010101 - as is, 02020202 - in lines
 *  002000 bit 0, the board is the first revision, 837-13402
 *  002800 counters of the primitives -002848
 *
 * The table of the texture transfer has 4 words for entry: the source address,
 * the size in bytes including the smaller levels, the texture, and the bank of
 * the texture memory in the bit 0.
 */

#include <math.h>
#include "driver.h"
#include "timer.h"
#include "includes/hikaru.h"
#include "vidhrdw/hikaru3d.h"

#define ANTARCTIC_TABLE (0x0c / 4)
#define ANTARCTIC_ENTRIES (0x10 / 4)
#define ANTARCTIC_TRANSFER (0x14 / 4)
#define ANTARCTIC_LIST (0x70 / 4)
#define ANTARCTIC_STACK (0x74 / 4)
#define ANTARCTIC_MASK (0x84 / 4)
#define ANTARCTIC_STATUS (0x88 / 4)
#define ANTARCTIC_ORDER (0x8c / 4)

#define STATUS_TRANSFER 0x01
#define STATUS_LIST 0x04
#define STATUS_DISPLAY 0x80

/* origin of the slots of the textures, 16x16 texels each */
#define TEXTURE_SLOT_X 0x80
#define TEXTURE_SLOT_Y 0xc0

/* size of the tables */
#define VIEWPORT_STACK 32
#define MATERIAL_MAX 65536
#define TEXTURE_MAX 65536
#define LIGHT_MAX 1024
#define LIGHTSET_MAX 256

/* bits of the header of the vertices, with the alpha in the bits 24-31 */
#define VERTEX_BOTH_FACES 0x800000
#define VERTEX_TRANSLATE 0x4000
#define VERTEX_ROTATE 0x2000
#define VERTEX_SECOND_MATRIX 0x1000
#define VERTEX_TRIANGLE 0x0e00
#define VERTEX_PIVOT 0x0002

#define VERTEX_NEW 0xffffffff

/* the limit of a list, that some games leave in a jump to itself */
#define LIST_MAX 4000000
#define LIST_COMMAND_TIME 20e-9

static UINT32 antarctic_regs[0x100 / 4];
static UINT32 transfer_left; /* entries of the table */
static UINT8 list_running;
static mame_timer* transfer_timer;
static mame_timer* list_timer;

UINT16* hikaru_texram[HIKARU_TEXTURE_BANKS];

unsigned hikaru_texture_version;
unsigned hikaru_tile_version[HIKARU_TEXTURE_BANKS][HIKARU_TEXTURE_HEIGHT / HIKARU_TILE][HIKARU_TEXTURE_WIDTH / HIKARU_TILE];

/*
 * The one of the running list, the last one completed, the one chosen for the
 * next frame, and the one used by the threads that draw. They can be all
 * different.
 */
static struct hikaru_scene scenes[4];
static UINT8 scene_next, scene_last, scene_latched, scene_taken;
static UINT8 scene_lost; /* mask of the buffers with a picture never drawn, with the frames skipped */
static unsigned scene_serial; /* of the last list, always different in this process */

struct matrix {
	float row[4][3];
};

struct material {
	struct hikaru_material state;
	UINT8 color[4], color2[4], specular[4];
	UINT16 ambient[4];
	UINT32 alpha; /* index in the table of the thresholds */
};

struct strip_vertex {
	struct hikaru_vertex vertex;
	UINT32 index[2]; /* in the scene, for the front and for the back */
};

static struct hikaru_scene* list_scene; /* made by the running list */

/* state of the command processor, that is also in the saved states, so it has no pointers */
static struct {
	UINT32 pc, sp;
	int state_changed; /* a new mesh is needed */

	struct hikaru_viewport viewport, viewport_next;
	struct hikaru_viewport viewport_table[8];
	struct hikaru_viewport viewport_stack[VIEWPORT_STACK];
	unsigned viewport_depth;

	struct matrix matrix, matrix_second, matrix_local, matrix_mixed;
	int matrix_local_used, matrix_changed;

	struct material material;
	struct material material_table[MATERIAL_MAX];
	unsigned material_base;
	UINT32 alpha_table[64];

	struct hikaru_texture texture;
	struct hikaru_texture texture_table[TEXTURE_MAX];
	unsigned texture_base;
	INT16 texture_offset[4][2];

	struct hikaru_light light;
	struct hikaru_light light_table[LIGHT_MAX];
	UINT16 lightset_table[LIGHTSET_MAX][HIKARU_LIGHTS]; /* number of the lights plus one, 0 if never sent */
	struct hikaru_lightset lightset;
	unsigned lightset_base;
	UINT32 lights_off;
	UINT32 ramp[4][32];

	UINT8 type, alpha, pattern;
	UINT32 pattern_stack;
	int depth_bias;
	float static_scale;
	UINT32 blend, combiner;
	UINT8 clear[4];

	float sphere_center[3];
	float sphere_radius, sphere_distance;
	int sphere_flag, sphere_compared;
	unsigned sphere_branch;

	struct strip_vertex strip[3];
	UINT8 strip_order[3]; /* from the oldest one */
	unsigned strip_count;
	int strip_opened;
} gp;

static void antarctic_irq_update(void)
{
	hikaru_gpu_irq((antarctic_regs[ANTARCTIC_STATUS] & ~antarctic_regs[ANTARCTIC_MASK] & 0xff) != 0);
}

/**
 * The handlers of the games clear the status before the cause in the 2D
 * chip, so the bit follows the cause instead of keeping it.
 */
void hikaru_antarctic_display_irq(int state)
{
	if (state)
		antarctic_regs[ANTARCTIC_STATUS] |= STATUS_DISPLAY;
	else
		antarctic_regs[ANTARCTIC_STATUS] &= ~STATUS_DISPLAY;
	antarctic_irq_update();
}

int hikaru_antarctic_running(void)
{
	return list_running;
}

static void transfer_schedule(void)
{
	timer_adjust(transfer_timer, transfer_left ? TIME_IN_SEC(1.0 / HIKARU_LINES_PER_SECOND) : TIME_NEVER, 0, 0);
}

/**
 * Each level is halfway from the previous one to the right and bottom edges
 * of the texture memory, in the other bank.
 */
int hikaru_texture_level(const struct hikaru_texture* texture, int level, unsigned* bank, unsigned* x, unsigned* y, unsigned* width, unsigned* height)
{
	int i;

	*bank = texture->bank ^ (level & 1);
	*x = texture->x;
	*y = texture->y;
	for (i = 0; i < level; ++i) {
		*x += (HIKARU_TEXTURE_WIDTH - *x) / 2;
		*y += (HIKARU_TEXTURE_HEIGHT - *y) / 2;
	}
	*width = MAX((1 << texture->width) >> level, 1);
	*height = MAX((1 << texture->height) >> level, 1);
	return level <= MAX(texture->width, texture->height)
		&& *x + *width <= HIKARU_TEXTURE_WIDTH && *y + *height <= HIKARU_TEXTURE_HEIGHT;
}

static void texture_changed(unsigned bank, unsigned x, unsigned y, unsigned width, unsigned height)
{
	unsigned row, column;

	++hikaru_texture_version;
	for (row = y / HIKARU_TILE; row <= (y + height - 1) / HIKARU_TILE; ++row)
		for (column = x / HIKARU_TILE; column <= (x + width - 1) / HIKARU_TILE; ++column)
			hikaru_tile_version[bank][row][column] = hikaru_texture_version;
}

static void transfer_texture(const UINT32* entry)
{
	struct hikaru_texture texture;
	const UINT16* source;
	const UINT16* limit;
	unsigned bank, x, y, width, height, i, j;
	unsigned left = entry[1] / 2;
	int level;

	switch (entry[0] >> 24) {
	case 0x40 :
	case 0x41 :
		source = (const UINT16*)hikaru_ram[1] + (entry[0] & (HIKARU_RAM_SIZE - 1)) / 2;
		limit = (const UINT16*)hikaru_ram[1] + HIKARU_RAM_SIZE / 2;
		break;
	case 0x48 :
		source = (const UINT16*)hikaru_cmdram + (entry[0] & (HIKARU_CMDRAM_SIZE - 1)) / 2;
		limit = (const UINT16*)hikaru_cmdram + HIKARU_CMDRAM_SIZE / 2;
		break;
	default :
		logerror("antarctic: unknown source of the texture %08x\n", entry[0]);
		return;
	}
	if ((entry[2] & 0xff) < TEXTURE_SLOT_X || ((entry[2] >> 8) & 0xff) < TEXTURE_SLOT_Y) {
		logerror("antarctic: unknown slot of the texture %08x\n", entry[2]);
		return;
	}
	memset(&texture, 0, sizeof(texture));
	texture.x = ((entry[2] & 0xff) - TEXTURE_SLOT_X) * 16;
	texture.y = (((entry[2] >> 8) & 0xff) - TEXTURE_SLOT_Y) * 16;
	texture.width = 4 + ((entry[2] >> 16) & 7);
	texture.height = 4 + ((entry[2] >> 19) & 7);
	texture.bank = entry[3] & 1;

	/* some games give more bytes than the ones of the levels */
	for (level = 0; hikaru_texture_level(&texture, level, &bank, &x, &y, &width, &height) && left >= width * height; ++level) {
		if (limit - source < (int)(width * height))
			return;
		for (i = 0; i < height; ++i) {
			UINT16* dest = hikaru_texram[bank] + (y + i) * HIKARU_TEXTURE_WIDTH + x;
			/* the two texels of each word are swapped, also in the levels one texel wide */
			for (j = 0; j < width; ++j, ++source)
				hikaru_texram[bank][(dest + j - hikaru_texram[bank]) ^ 1] = *source;
		}
		texture_changed(bank, x, y, width, height);
		left -= width * height;
	}
}

/**
 * The time of a transfer is not known: one entry for each line of the screen.
 */
static void transfer_step(int param)
{
	const UINT32* entry = hikaru_cmdram + (antarctic_regs[ANTARCTIC_TABLE] & (HIKARU_CMDRAM_SIZE - 1)) / 4;

	/* the games start it also before they have written the entry */
	if (entry[1]) {
		transfer_texture(entry);
		antarctic_regs[ANTARCTIC_TABLE] += 16;
		--transfer_left;
	}
	if (!transfer_left) {
		antarctic_regs[ANTARCTIC_STATUS] |= STATUS_TRANSFER;
		antarctic_irq_update();
	}
	transfer_schedule();
}

void* hikaru_vector_grow(void* data, unsigned* max, unsigned count, unsigned size)
{
	*max = MAX(count, *max * 2);
	*max = MAX(*max, 256);
	data = realloc(data, *max * (size_t)size);
	if (!data)
		fatalerror("Out of memory for the Hikaru video\n");
	return data;
}

/*
 * Commands
 */

/**
 * Get the float in a word of the commands.
 */
static float word_float(UINT32 word)
{
	union {
		UINT32 i;
		float f;
	} u;
	u.i = word;
	return u.f;
}

static void word_vector(float* v, const UINT32* word)
{
	int i;

	for (i = 0; i < 3; ++i)
		v[i] = word_float(word[i]);
}

static void word_color(UINT8* color, UINT32 word)
{
	color[0] = word;
	color[1] = word >> 8;
	color[2] = word >> 16;
}

static void matrix_row(struct matrix* m, unsigned row, const UINT32* word)
{
	word_vector(m->row[row], word);
}

/**
 * The matrix of the vertices, that go through the local one first.
 */
static const struct matrix* matrix_eye(void)
{
	const struct matrix* l = &gp.matrix_local;
	const struct matrix* m = &gp.matrix;
	int i, j;

	if (!gp.matrix_local_used)
		return m;
	if (gp.matrix_changed) {
		gp.matrix_changed = 0;
		for (i = 0; i < 4; ++i)
			for (j = 0; j < 3; ++j)
				gp.matrix_mixed.row[i][j] = l->row[i][0] * m->row[0][j] + l->row[i][1] * m->row[1][j] + l->row[i][2] * m->row[2][j]
					+ (i == 3 ? m->row[3][j] : 0);
	}
	return &gp.matrix_mixed;
}

static void matrix_rotate(float* out, const struct matrix* m, const float* v)
{
	int i;

	for (i = 0; i < 3; ++i)
		out[i] = v[0] * m->row[0][i] + v[1] * m->row[1][i] + v[2] * m->row[2][i];
}

/**
 * Add an object to the scene, if it's not the last one.
 */
#define SCENE_OBJECT(index, scene, name, object) \
	do { \
		if (!(scene)->name ## _count || memcmp(&(scene)->name[(scene)->name ## _count - 1], object, sizeof(*(object))) != 0) { \
			HIKARU_RESERVE(scene, name, 1); \
			(scene)->name[(scene)->name ## _count++] = *(object); \
		} \
		index = (scene)->name ## _count - 1; \
	} while (0)

static void lightset_get(struct hikaru_lightset* out)
{
	int i, j;

	memset(out, 0, sizeof(*out));
	for (i = 0; i < HIKARU_LIGHTS; ++i) {
		if (!(gp.lightset.light[i].flags & HIKARU_LIGHT_ON) || BIT(gp.lights_off, i))
			continue;
		out->light[i] = gp.lightset.light[i];
		/*
		 * There are four tables for each light, but the games load
		 * the same one in all of them.
		 */
		for (j = 0; j < 16; ++j)
			out->ramp[i][j] = gp.ramp[i][j / 2] >> (j & 1 ? 0 : 16);
	}
}

/**
 * Get the mesh of the current state, for the next triangle.
 */
static struct hikaru_mesh* mesh_get(void)
{
	static const struct hikaru_texture no_texture;
	static const struct hikaru_lightset no_lightset;
	struct hikaru_scene* scene = list_scene;
	struct hikaru_mesh mesh;
	struct hikaru_material material = gp.material.state;
	UINT32 threshold = gp.alpha_table[gp.material.alpha];
	struct hikaru_lightset lightset;

	if (!gp.state_changed)
		return &scene->mesh[scene->mesh_count - 1];
	gp.state_changed = 0;

	memset(&mesh, 0, sizeof(mesh));
	material.alpha_low = threshold;
	material.alpha_high = threshold >> 8;
	/* without lights the color is the one of the material */
	if (gp.lights_off == (1 << HIKARU_LIGHTS) - 1)
		material.shading = HIKARU_SHADING_NONE;
	SCENE_OBJECT(mesh.viewport, scene, viewport, &gp.viewport);
	SCENE_OBJECT(mesh.material, scene, material, &material);
	if (material.texture)
		SCENE_OBJECT(mesh.texture, scene, texture, &gp.texture);
	else
		SCENE_OBJECT(mesh.texture, scene, texture, &no_texture);
	if (material.shading != HIKARU_SHADING_NONE) {
		lightset_get(&lightset);
		SCENE_OBJECT(mesh.lightset, scene, lightset, &lightset);
	} else {
		SCENE_OBJECT(mesh.lightset, scene, lightset, &no_lightset);
	}
	mesh.depth_bias = gp.depth_bias;
	mesh.pattern = gp.pattern;
	mesh.type = gp.type;
	mesh.first = scene->index_count;
	if (scene->mesh_count) {
		struct hikaru_mesh* last = &scene->mesh[scene->mesh_count - 1];
		mesh.first = last->first;
		mesh.count = last->count;
		if (memcmp(&mesh, last, sizeof(mesh)) == 0)
			return last;
		if (!last->count)
			--scene->mesh_count;
		mesh.first = scene->index_count;
		mesh.count = 0;
	}
	HIKARU_RESERVE(scene, mesh, 1);
	scene->mesh[scene->mesh_count] = mesh;
	return &scene->mesh[scene->mesh_count++];
}

/*
 * Vertices
 */

static struct strip_vertex* strip_get(unsigned i)
{
	return &gp.strip[gp.strip_order[i]];
}

static void strip_touch(struct strip_vertex* v)
{
	v->index[0] = v->index[1] = VERTEX_NEW;
}

static void strip_color(struct strip_vertex* v)
{
	const struct material* m = &gp.material;

	memcpy(v->vertex.color, m->color, 3);
	memcpy(v->vertex.color2, m->color2, 3);
	memcpy(v->vertex.specular, m->specular, 4);
	memcpy(v->vertex.ambient, m->ambient, sizeof(m->ambient));
	strip_touch(v);
}

/**
 * Start a new mesh. The last vertices of the strip stay, with the new colors:
 * the color bars of the BIOS are a single strip that changes the material.
 */
static void strip_open(void)
{
	unsigned i;

	if (gp.strip_opened)
		return;
	gp.strip_opened = 1;
	gp.strip_count = MIN(gp.strip_count, 3);
	for (i = 3 - gp.strip_count; i < 3; ++i)
		strip_color(strip_get(i));
}

static UINT32 strip_index(struct strip_vertex* v, unsigned back)
{
	struct hikaru_scene* scene = list_scene;

	if (v->index[back] == VERTEX_NEW) {
		struct hikaru_vertex* out;
		int i;

		HIKARU_RESERVE(scene, vertex, 1);
		out = &scene->vertex[scene->vertex_count];
		*out = v->vertex;
		if (back)
			for (i = 0; i < 3; ++i)
				out->normal[i] = -out->normal[i];
		v->index[back] = scene->vertex_count++;
	}
	return v->index[back];
}

/**
 * Add the triangle closed by the last vertex. The ones that don't face the
 * eye are dropped here, or they are turned with their normals.
 */
static void strip_triangle(UINT32 header)
{
	struct hikaru_scene* scene = list_scene;
	struct strip_vertex* a = strip_get(0);
	struct strip_vertex* b = strip_get(BIT(header, 0) ? 2 : 1);
	struct strip_vertex* c = strip_get(BIT(header, 0) ? 1 : 2);
	const float* pa = a->vertex.position;
	const float* pb = b->vertex.position;
	const float* pc = c->vertex.position;
	float e1[3], e2[3], facing;
	struct hikaru_mesh* mesh;
	unsigned back;
	int i;

	if (gp.strip_count < 3)
		return;
	for (i = 0; i < 3; ++i) {
		e1[i] = pb[i] - pa[i];
		e2[i] = pc[i] - pa[i];
	}
	facing = (e1[1] * e2[2] - e1[2] * e2[1]) * pa[0]
		+ (e1[2] * e2[0] - e1[0] * e2[2]) * pa[1]
		+ (e1[0] * e2[1] - e1[1] * e2[0]) * pa[2];
	if (facing == 0)
		return;
	/* seen from the eye, so also right for the rear mirror of NASCAR Arcade, a view with a negative distance */
	back = facing > 0;
	if (back && !(header & VERTEX_BOTH_FACES))
		return;
	mesh = mesh_get();
	HIKARU_RESERVE(scene, index, 3);
	scene->index[scene->index_count++] = strip_index(a, back);
	scene->index[scene->index_count++] = strip_index(b, back);
	scene->index[scene->index_count++] = strip_index(c, back);
	mesh->count += 3;
}

/**
 * Close a triangle if the header of the vertex asks it.
 */
static void strip_close(UINT32 header)
{
	if ((header & VERTEX_TRIANGLE) == VERTEX_TRIANGLE)
		strip_triangle(header);
}

/**
 * Add a vertex to the strip.
 */
static struct strip_vertex* strip_push(UINT32 header, const float* position, const float* normal)
{
	const struct matrix* m = header & VERTEX_SECOND_MATRIX ? &gp.matrix_second : matrix_eye();
	struct strip_vertex* v;
	UINT8 slot;
	int i;

	strip_open();
	if (header & VERTEX_PIVOT) {
		/* a fan, the oldest vertex stays */
		slot = gp.strip_order[1];
		gp.strip_order[1] = gp.strip_order[2];
	} else {
		slot = gp.strip_order[0];
		gp.strip_order[0] = gp.strip_order[1];
		gp.strip_order[1] = gp.strip_order[2];
	}
	gp.strip_order[2] = slot;
	++gp.strip_count;

	v = &gp.strip[slot];
	memset(&v->vertex, 0, sizeof(v->vertex));
	if (header & VERTEX_ROTATE) {
		matrix_rotate(v->vertex.position, m, position);
		if (normal)
			matrix_rotate(v->vertex.normal, m, normal);
	} else {
		memcpy(v->vertex.position, position, sizeof(v->vertex.position));
		if (normal)
			memcpy(v->vertex.normal, normal, sizeof(v->vertex.normal));
	}
	if (header & VERTEX_TRANSLATE)
		for (i = 0; i < 3; ++i)
			v->vertex.position[i] += m->row[3][i];
	strip_color(v);
	v->vertex.color[3] = ((header >> 24) * gp.alpha + 127) / 255;
	return v;
}

static void strip_texture(struct strip_vertex* v, UINT32 header, UINT32 word)
{
	const struct hikaru_texture* t = &gp.texture;
	unsigned offset = (header >> 18) & 3;
	float scale = t->texel_uv ? 1.0f : 1.0f / 16;
	int deep = t->format == HIKARU_FORMAT_I4;
	float u = (INT16)word * scale;
	float v_ = (INT16)(word >> 16) * scale;

	if (offset) {
		u += gp.texture_offset[offset][0] * (1.0f / 256);
		v_ += gp.texture_offset[offset][1] * (1.0f / 256);
	}
	v->vertex.uv[0] = u / (1 << (t->width + deep));
	v->vertex.uv[1] = v_ / (1 << (t->height + deep));
	strip_touch(v);
}

/*
 * Bounding sphere of a model, to select its level of detail
 */

/**
 * The size on the screen, in 1/16 of pixel.
 */
static float sphere_size(void)
{
	return 32 * gp.sphere_radius * fabsf(gp.viewport.focal_x) / gp.sphere_distance;
}

/**
 * If the sphere touches the volume of the viewport.
 */
static int sphere_visible(void)
{
	const struct hikaru_viewport* v = &gp.viewport;
	float radius = gp.sphere_radius;
	float z = -gp.sphere_center[2];
	int side;

	if (z + radius < v->near)
		return 0;
	for (side = 0; side < 4; ++side) {
		/* the planes go through the eye and one side of the window */
		int vertical = side >= 2;
		float focal = vertical ? v->focal_y : v->focal_x;
		float center = vertical ? gp.sphere_center[1] : gp.sphere_center[0];
		float edge;
		switch (side) {
		case 0 : edge = v->center_x - v->min_x; break;
		case 1 : edge = v->max_x - v->center_x; break;
		case 2 : edge = v->center_y - v->min_y; break;
		default : edge = v->max_y - v->center_y; break;
		}
		if (side == 1 || side == 2)
			center = -center;
		if (center * focal + z * edge < -radius * hypotf(focal, edge))
			return 0;
	}
	return 1;
}

/**
 * Compare the size with two limits.
 */
static void sphere_compare(UINT32 command, UINT32 word)
{
	float size = sphere_size();
	unsigned high = word >> 16;
	unsigned low = word & 0xffff;

	gp.sphere_compared = 1;
	switch ((command >> 12) & 0xf) {
	case 4 :
		gp.sphere_flag = size >= low;
		gp.sphere_branch = size >= high ? low : high;
		break;
	case 8 :
		gp.sphere_flag = size >= high;
		gp.sphere_branch = size >= low ? high : low;
		break;
	default :
		logerror("antarctic: unknown comparison %08x at %08x\n", command, gp.pc);
		break;
	}
}

static int jump_taken(UINT32 command)
{
	unsigned branch = command >> 16;

	switch ((command >> 12) & 0xf) {
	case 0x0 : return 1;
	case 0x1 : return gp.sphere_branch != branch;
	case 0x5 : return sphere_size() >= branch;
	case 0x6 : return !gp.sphere_flag;
	case 0x7 : return gp.sphere_flag;
	case 0x9 : return sphere_size() < branch;
	case 0xd : return gp.sphere_compared ? gp.sphere_branch == branch : sphere_size() >= branch;
	}
	logerror("antarctic: unknown jump %08x at %08x\n", command, gp.pc);
	return 0;
}

static int call_taken(UINT32 command)
{
	switch ((command >> 12) & 0xf) {
	case 0 : return 1;
	case 4 : return !gp.sphere_flag;
	case 8 : return gp.sphere_flag;
	}
	logerror("antarctic: unknown call %08x at %08x\n", command, gp.pc);
	return 0;
}

static UINT32* stack_get(void)
{
	return &hikaru_cmdram[(gp.sp & (HIKARU_CMDRAM_SIZE - 1)) / 4];
}

/*
 * Objects
 */

static void command_viewport(const UINT32* word)
{
	struct hikaru_viewport* v = &gp.viewport_next;

	switch ((word[0] >> 8) & 7) {
	case 0 :
		v->focal_x = word_float(word[1]);
		v->focal_y = word_float(word[2]);
		v->near = word_float(word[3]);
		break;
	case 2 :
		v->center_x = word[1];
		v->center_y = word[1] >> 16;
		v->min_x = word[2];
		v->min_y = word[2] >> 16;
		v->max_x = word[3];
		v->max_y = word[3] >> 16;
		break;
	case 4 :
		v->depth_min = word_float(word[1]);
		v->depth_max = word_float(word[2]);
		v->priority = word[3] >> 29;
		break;
	case 6 :
		v->fog_type = (word[0] >> 18) & 7;
		v->fog_behind = BIT(word[0], 17);
		v->fog_flag = BIT(word[0], 16);
		word_color(v->fog_color, word[1]);
		v->fog_color[3] = word[1] >> 24;
		v->fog_scale = word_float(word[2]);
		v->fog_near = word_float(word[3]);
		break;
	default :
		logerror("antarctic: unknown viewport %08x at %08x\n", word[0], gp.pc);
		break;
	}
}

/**
 * The commands with the vectors: the matrices, the center of the sphere of
 * the model and the lights, already in the coordinates of the eye.
 */
static void command_vector(const UINT32* word)
{
	UINT32 command = word[0];
	unsigned row = (command >> 16) & 3;
	float v[3];
	int i;

	switch ((command >> 8) & 0xf) {
	case 0x1 :
		if ((command & 0xb000) == 0x2000) {
			matrix_row(&gp.matrix_local, row, word + 1);
			gp.matrix_changed = 1;
			/* set in the last row */
			if (command & 0x4000)
				gp.matrix_local_used = 1;
		} else if (command & 0xf000) {
			logerror("antarctic: unknown matrix %08x at %08x\n", command, gp.pc);
		} else if (BIT(command, 18)) {
			matrix_row(&gp.matrix_second, row, word + 1);
		} else {
			/* the games also change one row only */
			matrix_row(&gp.matrix, row, word + 1);
			gp.matrix_local_used = 0;
			gp.matrix_changed = 1;
		}
		break;
	case 0x5 :
		word_vector(v, word + 1);
		matrix_rotate(gp.sphere_center, matrix_eye(), v);
		for (i = 0; i < 3; ++i)
			gp.sphere_center[i] += matrix_eye()->row[3][i];
		gp.sphere_distance = sqrtf(gp.sphere_center[0] * gp.sphere_center[0]
				+ gp.sphere_center[1] * gp.sphere_center[1] + gp.sphere_center[2] * gp.sphere_center[2]);
		break;
	case 0x9 :
		if (command & 0x10000) {
			word_vector(gp.light.position, word + 1);
			gp.light.flags |= HIKARU_LIGHT_POSITION;
		} else {
			word_vector(gp.light.direction, word + 1);
			gp.light.flags |= HIKARU_LIGHT_DIRECTION;
		}
		break;
	case 0xb :
		word_vector(gp.light.cone, word + 1);
		break;
	default :
		logerror("antarctic: unknown vector %08x at %08x\n", command, gp.pc);
		break;
	}
}

static void command_material_flags(UINT32 command)
{
	struct material* m = &gp.material;

	switch ((command >> 8) & 0xf) {
	case 0x0 :
		break;
	case 0x8 :
		m->state.shading = (command >> 16) & 3;
		m->state.fog = BIT(command, 18);
		m->state.texture = BIT(command, 19);
		m->state.two_colors = BIT(command, 20);
		m->state.highlight = BIT(command, 21);
		break;
	case 0xa :
		m->state.blend = (command >> 16) & 3;
		break;
	case 0xc :
		m->alpha = (command >> 16) & 0x3f;
		break;
	default :
		logerror("antarctic: unknown material %08x at %08x\n", command, gp.pc);
		break;
	}
	gp.state_changed = 1;
}

static void command_material_color(const UINT32* word)
{
	struct material* m = &gp.material;

	switch ((word[0] >> 8) & 0xf) {
	case 0x0 :
		word_color(m->color, word[1]);
		break;
	case 0x2 :
		word_color(m->color2, word[1]);
		break;
	case 0x4 :
		word_color(m->specular, word[1]);
		m->specular[3] = word[1] >> 24;
		break;
	case 0x6 :
		m->ambient[0] = word[0] >> 16;
		m->ambient[1] = word[1];
		m->ambient[2] = word[1] >> 16;
		break;
	default :
		/* Brave Firefighters sends the blend mode with the size of the colors */
		command_material_flags(word[0]);
		break;
	}
}

static void command_texture(UINT32 command)
{
	struct hikaru_texture* t = &gp.texture;

	switch ((command >> 8) & 7) {
	case 0 :
		t->filter = (command >> 16) & 3;
		t->bias = command >> 20;
		break;
	case 2 :
		t->texel_uv = BIT(command, 14);
		t->width = 4 + ((command >> 16) & 7);
		t->height = 4 + ((command >> 19) & 7);
		t->repeat_u = BIT(command, 22);
		t->repeat_v = BIT(command, 23);
		t->mirror_u = BIT(command, 24);
		t->mirror_v = BIT(command, 25);
		t->format = (command >> 26) & 7;
		t->combine = command >> 29;
		break;
	case 4 :
		t->bank = BIT(command, 12);
		t->x = (((command >> 16) & 0xff) - TEXTURE_SLOT_X) * 16;
		t->y = ((command >> 24) - TEXTURE_SLOT_Y) * 16;
		break;
	default :
		logerror("antarctic: unknown texture %08x at %08x\n", command, gp.pc);
		break;
	}
	gp.state_changed = 1;
}

static void command_light_color(const UINT32* word)
{
	struct hikaru_light* l = &gp.light;
	unsigned scale;

	switch ((word[0] >> 8) & 7) {
	case 0 :
		l->ambient = (word[0] >> 16) & 0xf;
		l->color[0] = word[1] & 0x3ff;
		l->color[1] = (word[1] >> 10) & 0x3ff;
		l->color[2] = (word[1] >> 20) & 0x3ff;
		break;
	case 4 :
		if (BIT(word[0], 24)) {
			l->flags &= ~HIKARU_LIGHT_CONE;
			break;
		}
		l->flags |= HIKARU_LIGHT_CONE;
		l->cone_cos = (word[1] & 0xffff) / 32768.0f;
		/* a float with 4 bits of exponent and 4 of mantissa */
		scale = (word[1] >> 16) & 0xff;
		l->cone_scale = ldexpf(1 + (scale & 0xf) / 16.0f, scale >> 4);
		break;
	default :
		logerror("antarctic: unknown light %08x at %08x\n", word[0], gp.pc);
		break;
	}
}

/**
 * The sets keep the numbers of the lights, that are read only now.
 */
static void command_lightset(UINT32 command)
{
	unsigned index = (command >> 16) & 0xff;
	const UINT16* set;
	int i;

	if (!BIT(command, 12))
		gp.lightset_base = index;
	set = gp.lightset_table[(index + gp.lightset_base) & (LIGHTSET_MAX - 1)];
	for (i = 0; i < HIKARU_LIGHTS; ++i) {
		if (set[i]) {
			gp.lightset.light[i] = gp.light_table[set[i] - 1];
			gp.lightset.light[i].flags |= HIKARU_LIGHT_ON;
		} else {
			/* never sent */
			memset(&gp.lightset.light[i], 0, sizeof(gp.lightset.light[i]));
		}
	}
	gp.lights_off = (command >> 24) & 0xf;
	gp.state_changed = 1;
}

static void command_viewport_recall(UINT32 command)
{
	const struct hikaru_viewport* v = &gp.viewport_table[(command >> 16) & 7];

	switch ((command >> 12) & 0xf) {
	case 0 :
		gp.viewport = *v;
		break;
	case 2 :
		gp.viewport_stack[gp.viewport_depth] = gp.viewport;
		gp.viewport_depth = (gp.viewport_depth + 1) % VIEWPORT_STACK;
		gp.viewport = *v;
		break;
	case 4 :
		gp.viewport_depth = (gp.viewport_depth + VIEWPORT_STACK - 1) % VIEWPORT_STACK;
		gp.viewport = gp.viewport_stack[gp.viewport_depth];
		break;
	default :
		logerror("antarctic: unknown viewport recall %08x at %08x\n", command, gp.pc);
		break;
	}
	gp.state_changed = 1;
}

static void command_mesh(UINT32 command)
{
	int value;

	switch ((command >> 8) & 0xf) {
	case 0x1 :
		value = (command >> 16) & 0x7ff;
		gp.depth_bias = value & 0x400 ? value - 0x800 : value;
		break;
	case 0x3 :
		/* always 0 */
		break;
	case 0x5 :
		gp.pattern = (command >> 16) & 0x1f;
		break;
	case 0x9 :
		gp.static_scale = ldexpf(1, (int)((command >> 16) & 0xff) - 0x8d - 6);
		break;
	default :
		logerror("antarctic: unknown mesh %08x at %08x\n", command, gp.pc);
		break;
	}
	gp.state_changed = 1;
}

/*
 * Lists
 */

static const UINT32* program_get(UINT32 address, const UINT32** limit)
{
	switch (address >> 24) {
	case 0x40 :
	case 0x41 :
		*limit = hikaru_ram[1] + HIKARU_RAM_SIZE / 4;
		return hikaru_ram[1] + (address & (HIKARU_RAM_SIZE - 1)) / 4;
	case 0x48 :
	case 0x4c :
		*limit = hikaru_cmdram + HIKARU_CMDRAM_SIZE / 4;
		return hikaru_cmdram + (address & (HIKARU_CMDRAM_SIZE - 1)) / 4;
	}
	return 0;
}

static void scene_clear(struct hikaru_scene* scene)
{
	scene->viewport_count = 0;
	scene->material_count = 0;
	scene->texture_count = 0;
	scene->lightset_count = 0;
	scene->mesh_count = 0;
	scene->vertex_count = 0;
	scene->index_count = 0;
}

/**
 * Clear what does not outlive a list. The current viewport, the matrices and
 * the tables do.
 */
static void list_reset(void)
{
	unsigned i;

	gp.type = 0;
	gp.alpha = 0;
	gp.sphere_radius = 0;
	gp.sphere_distance = 0;
	gp.sphere_flag = 0;
	gp.sphere_compared = 0;
	gp.sphere_branch = 0xffff;
	gp.viewport_depth = 0;
	gp.material_base = 0;
	gp.texture_base = 0;
	gp.lightset_base = 0;
	gp.pattern_stack = 0;
	gp.strip_count = 0;
	gp.strip_opened = 0;
	gp.state_changed = 1;
	for (i = 0; i < 3; ++i)
		strip_touch(&gp.strip[i]);
}

/**
 * Run a command list, to make a scene.
 * Returns the number of the commands.
 */
static unsigned list_run(struct hikaru_scene* scene)
{
	const UINT32* limit;
	const UINT32* word;
	unsigned count;

	list_scene = scene;
	gp.pc = antarctic_regs[ANTARCTIC_LIST];
	gp.sp = antarctic_regs[ANTARCTIC_STACK];
	scene_clear(scene);
	list_reset();

	for (count = 0; count < LIST_MAX; ++count) {
		UINT32 command, size, index;
		UINT32 copy[8];
		float position[3], normal[3];
		struct strip_vertex* v;
		int i;

		word = program_get(gp.pc, &limit);
		if (!word) {
			logerror("antarctic: list out of the memory at %08x\n", gp.pc);
			break;
		}
		if (limit - word < 8) {
			memset(copy, 0, sizeof(copy));
			memcpy(copy, word, (limit - word) * 4);
			word = copy;
		}
		command = word[0];
		size = 4 << ((command >> 4) & 3);
		index = command >> 16;

		switch (command & 0x1ff) {

		/* vertices */
		case 0x12c : case 0x12d : case 0x12e : case 0x12f :
			for (i = 0; i < 3; ++i) {
				position[i] = ((INT32)word[1 + i] >> 10) * gp.static_scale;
				normal[i] = (INT16)(word[1 + i] << 6) * (1.0f / 16384);
			}
			strip_push(command, position, normal);
			strip_close(command);
			break;
		case 0x1ac : case 0x1ad : case 0x1ae : case 0x1af :
			word_vector(position, word + 1);
			strip_push(command, position, 0);
			strip_close(command);
			break;
		case 0x1b8 : case 0x1b9 : case 0x1ba : case 0x1bb :
		case 0x1bc : case 0x1bd : case 0x1be : case 0x1bf :
			word_vector(position, word + 1);
			word_vector(normal, word + 5);
			v = strip_push(command, position, normal);
			strip_texture(v, command, word[4]);
			strip_close(command);
			break;
		case 0x158 : case 0x159 : case 0x15a : case 0x15b :
			/* coordinates of the last vertex */
			strip_open();
			strip_texture(strip_get(2), command, word[1]);
			strip_close(command);
			break;
		case 0x0e8 : case 0x0e9 :
			/* coordinates of the last three vertices, from the last one, with their texture */
			index = (index + gp.texture_base) & (TEXTURE_MAX - 1);
			if (memcmp(&gp.texture, &gp.texture_table[index], sizeof(gp.texture)) != 0) {
				gp.texture = gp.texture_table[index];
				gp.state_changed = 1;
			}
			strip_open();
			for (i = 0; i < 3; ++i)
				strip_texture(strip_get(2 - i), 0, word[1 + i]);
			strip_close(command & 0xffff);
			break;

		/* materials */
		case 0x081 :
			command_material_flags(command);
			break;
		case 0x091 :
			command_material_color(word);
			break;
		case 0x083 :
			gp.strip_opened = 0;
			if (BIT(command, 12)) {
				gp.material = gp.material_table[(index + gp.material_base) & (MATERIAL_MAX - 1)];
				gp.state_changed = 1;
			} else {
				gp.material_base = index;
			}
			break;
		case 0x084 :
			gp.strip_opened = 0;
			gp.material_table[(index + gp.material_base) & (MATERIAL_MAX - 1)] = gp.material;
			break;
		case 0x154 :
			gp.strip_opened = 0;
			gp.alpha_table[index & 0x3f] = word[1];
			gp.state_changed = 1;
			break;

		/* textures */
		case 0x0c1 :
			gp.strip_opened = 0;
			command_texture(command);
			break;
		case 0x0c3 :
			gp.strip_opened = 0;
			if (BIT(command, 12)) {
				gp.texture = gp.texture_table[(index + gp.texture_base) & (TEXTURE_MAX - 1)];
				gp.state_changed = 1;
			} else {
				gp.texture_base = index;
			}
			break;
		case 0x0c4 :
			gp.strip_opened = 0;
			gp.texture_table[(index + gp.texture_base) & (TEXTURE_MAX - 1)] = gp.texture;
			break;
		case 0x0d1 :
			gp.strip_opened = 0;
			gp.texture_offset[index & 3][0] = word[1];
			gp.texture_offset[index & 3][1] = word[1] >> 16;
			break;

		/* matrices and vectors */
		case 0x161 :
			gp.strip_opened = 0;
			command_vector(word);
			break;

		/* lights */
		case 0x051 :
			gp.strip_opened = 0;
			command_light_color(word);
			break;
		case 0x061 :
			gp.strip_opened = 0;
			gp.light.type = index & 3;
			gp.light.attenuation[0] = word_float(word[1]);
			gp.light.attenuation[1] = word_float(word[2]);
			gp.light.flags &= ~(HIKARU_LIGHT_POSITION | HIKARU_LIGHT_DIRECTION);
			break;
		case 0x104 :
			gp.strip_opened = 0;
			gp.light_table[index & (LIGHT_MAX - 1)] = gp.light;
			break;
		case 0x064 :
			gp.strip_opened = 0;
			for (i = 0; i < HIKARU_LIGHTS; ++i)
				gp.lightset_table[((index & 0xff) + gp.lightset_base) & (LIGHTSET_MAX - 1)][i] =
					1 + ((word[1 + i / 2] >> (i & 1 ? 16 : 0)) & (LIGHT_MAX - 1));
			break;
		case 0x043 :
			gp.strip_opened = 0;
			command_lightset(command);
			break;
		case 0x194 :
			gp.strip_opened = 0;
			gp.ramp[(command >> 24) & 3][index & 0x1f] = word[1];
			gp.state_changed = 1;
			break;

		/* viewports */
		case 0x021 :
			gp.strip_opened = 0;
			command_viewport(word);
			break;
		case 0x011 :
			gp.strip_opened = 0;
			gp.viewport_next.ambient[0] = index;
			gp.viewport_next.ambient[1] = word[1];
			gp.viewport_next.ambient[2] = word[1] >> 16;
			break;
		case 0x191 :
			gp.strip_opened = 0;
			word_color(gp.viewport_next.clear, word[1]);
			gp.viewport_next.clear[3] = BIT(word[1], 24) ? 0xff : 0;
			memcpy(gp.clear, gp.viewport_next.clear, sizeof(gp.clear));
			break;
		case 0x004 :
			gp.strip_opened = 0;
			gp.viewport_table[index & 7] = gp.viewport_next;
			break;
		case 0x003 :
			gp.strip_opened = 0;
			command_viewport_recall(command);
			break;

		/* state of the meshes */
		case 0x101 :
			gp.strip_opened = 0;
			command_mesh(command);
			break;
		case 0x103 :
		case 0x113 :
			gp.strip_opened = 0;
			gp.type = (command >> 9) & 7;
			gp.alpha = command >> 24;
			gp.state_changed = 1;
			break;
		case 0x181 :
			gp.strip_opened = 0;
			if (((command >> 8) & 7) == 1)
				gp.blend = command;
			else
				gp.combiner = command;
			break;

		/* level of detail */
		case 0x005 :
			gp.strip_opened = 0;
			gp.sphere_radius = word_float(command & 0xfffff000);
			gp.sphere_flag = sphere_visible();
			break;
		case 0x055 :
			gp.strip_opened = 0;
			gp.sphere_radius = word_float(word[1]);
			gp.sphere_compared = 0;
			break;
		case 0x095 :
			gp.strip_opened = 0;
			sphere_compare(command, word[1]);
			break;

		/* control */
		case 0x012 :
			gp.strip_opened = 0;
			if (jump_taken(command)) {
				gp.pc = word[1] * 4 + (BIT(command, 11) ? gp.pc : 0);
				continue;
			}
			break;
		case 0x052 :
			gp.strip_opened = 0;
			if (call_taken(command)) {
				*stack_get() = gp.pc;
				gp.sp -= 4;
				/*
				 * A model of Brave Firefighters leaves its pattern,
				 * but the ones after it are drawn whole.
				 */
				gp.pattern_stack = (gp.pattern_stack << 5) | gp.pattern;
				gp.pc = word[1] * 4 + (BIT(command, 11) ? gp.pc : 0);
				continue;
			}
			break;
		case 0x082 :
			gp.strip_opened = 0;
			if (call_taken(command)) {
				gp.sp += 4;
				gp.pc = *stack_get() + 8;
				gp.pattern = gp.pattern_stack & 0x1f;
				gp.pattern_stack >>= 5;
				gp.state_changed = 1;
				continue;
			}
			break;
		case 0x1c2 :
			goto done;

		case 0x000 :
			break;
		case 0x006 : /* these two are sent around some models */
		case 0x046 :
		case 0x088 : /* before the end */
		case 0x1a1 : /* areas of the picture in the memory of the 2D chip */
			gp.strip_opened = 0;
			break;
		default :
			logerror("antarctic: unknown command %08x at %08x\n", command, gp.pc);
			goto done;
		}
		gp.pc += size;
	}

done:
	scene->blend = gp.blend;
	scene->combiner = gp.combiner;
	memcpy(scene->clear, gp.clear, sizeof(scene->clear));
	return count;
}

static void list_end(int param)
{
	list_running = 0;
	scene_last = scene_next;
	antarctic_regs[ANTARCTIC_STATUS] |= STATUS_LIST;
	hikaru_eurasia_picture_done();
}

/**
 * The list is run at once, with the memory as it is now. The time it takes
 * on the board is not known.
 */
static void list_start(void)
{
	unsigned count;

	for (scene_next = 0; scene_next == scene_last || scene_next == scene_latched || scene_next == scene_taken; ++scene_next)
		;
	count = list_run(&scenes[scene_next]);
	scenes[scene_next].serial = ++scene_serial;
	list_running = 1;
	timer_adjust(list_timer, TIME_IN_SEC(0.001 + count * LIST_COMMAND_TIME), 0, 0);
}

void hikaru_scene_latch(void)
{
	unsigned buffer, kept;

	if (scene_latched == scene_last)
		return;
	if (scene_latched != scene_taken) {
		hikaru_scene_blend(&scenes[scene_latched], &buffer, &kept);
		scene_lost |= 1 << buffer;
	}
	scene_latched = scene_last;
}

const struct hikaru_scene* hikaru_scene_take(void)
{
	unsigned buffer, kept;

	if (scene_taken != scene_latched) {
		scene_taken = scene_latched;
		scenes[scene_taken].lost = scene_lost;
		hikaru_scene_blend(&scenes[scene_taken], &buffer, &kept);
		scene_lost &= ~(1 << buffer);
	}
	return &scenes[scene_taken];
}

/**
 * The hardware has two buffers for the 3D pictures, and a picture can be mixed
 * with the previous one or with the one before it. If that one was not drawn, because its
 * frame was skipped, there is no mix, else a much older picture would be shown.
 */
unsigned hikaru_scene_blend(const struct hikaru_scene* scene, unsigned* buffer, unsigned* kept)
{
	unsigned first = (scene->combiner >> 16) & 3;
	unsigned second = (scene->combiner >> 24) & 3;
	unsigned factor = BIT(scene->blend, 24) ? (scene->blend >> 16) & 0xff : 0;

	*buffer = first < 2 ? first : second < 2 ? second : 0;
	*kept = second & 1;
	return first < 2 && second < 2 && !BIT(scene->lost, *kept) ? factor + (factor >> 7) : 0;
}

UINT32 hikaru_antarctic_r(UINT32 offset, UINT32 mem_mask)
{
	switch (offset) {
	case 0x14 :
		return transfer_left != 0;
	case 0x10 :
	case 0x88 :
		return antarctic_regs[offset / 4];
	}
	/* the board is the second revision, and the counters are not used */
	if (offset != 0x2000 && (offset < 0x2800 || offset >= 0x2850))
		logerror("antarctic: unknown read %06x, pc=%08x\n", offset, activecpu_get_pc());
	return 0;
}

void hikaru_antarctic_w(UINT32 offset, UINT32 data, UINT32 mem_mask)
{
	if (offset >= sizeof(antarctic_regs)) {
		logerror("antarctic: unknown write %06x = %08x, pc=%08x\n", offset, data, activecpu_get_pc());
		return;
	}
	if (offset == 0x88) {
		antarctic_regs[ANTARCTIC_STATUS] &= data | mem_mask;
		hikaru_eurasia_irq_update();
		return;
	}
	COMBINE_DATA(&antarctic_regs[offset / 4]);
	switch (offset) {
	case 0x14 :
		/* it cannot be stopped, the boot ROM clears it when another transfer is already running */
		if (data & 1) {
			transfer_left = antarctic_regs[ANTARCTIC_ENTRIES] & 0xffff;
			transfer_schedule();
		}
		break;
	case 0x58 :
		if ((data & 3) == 3)
			list_start();
		break;
	case 0x84 :
		antarctic_irq_update();
		break;
	}
}

UINT32 hikaru_texram_r(int bank, UINT32 offset)
{
	return ((const UINT32*)hikaru_texram[bank])[offset / 4];
}

/**
 * The position of a texel, with the bits of the two coordinates alternated.
 */
static UINT32 texram_twiddle(UINT32 index)
{
	UINT32 x = 0, y = 0;
	int i;

	for (i = 0; i < 10; ++i) {
		x |= BIT(index, i * 2) << i;
		y |= BIT(index, i * 2 + 1) << i;
	}
	x |= BIT(index, 20) << 10;
	return y * HIKARU_TEXTURE_WIDTH + x;
}

/**
 * Some games write the textures from the ROM in their own order, and with the
 * bytes of the texels swapped.
 */
void hikaru_texram_w(int bank, UINT32 offset, UINT32 data, UINT32 mem_mask)
{
	if (antarctic_regs[ANTARCTIC_ORDER] == 0x01010101) {
		UINT16* texel = hikaru_texram[bank];
		UINT32 position = texram_twiddle(offset / 2);
		texel[position] = ((data & 0xff) << 8) | ((data >> 8) & 0xff);
		/* the next texel is in the same square */
		texel[texram_twiddle(offset / 2 + 1)] = ((data >> 8) & 0xff00) | (data >> 24);
		texture_changed(bank, position % HIKARU_TEXTURE_WIDTH, position / HIKARU_TEXTURE_WIDTH, 1, 1);
	} else {
		COMBINE_DATA(&((UINT32*)hikaru_texram[bank])[offset / 4]);
		texture_changed(bank, offset / 2 % HIKARU_TEXTURE_WIDTH, offset / 2 / HIKARU_TEXTURE_WIDTH, 1, 1);
	}
}

void hikaru_antarctic_reset(void)
{
	int i;

	memset(antarctic_regs, 0, sizeof(antarctic_regs));
	memset(&gp, 0, sizeof(gp));
	for (i = 0; i < 3; ++i)
		gp.strip_order[i] = i;
	/* the last game waits for the interrupts by polling before it writes the mask */
	antarctic_regs[ANTARCTIC_MASK] = 0xff;
	transfer_left = 0;
	list_running = 0;
	transfer_schedule();
	timer_adjust(list_timer, TIME_NEVER, 0, 0);
	antarctic_irq_update();
}

/*
 * Scenes in the saved states: the one of the running list, the last one, and the
 * one chosen for the next frame. A scene of the games uses less than 3 MB.
 */
#define STATE_SCENE_SIZE 0x800000
#define STATE_SCENE_VECTORS 7

static UINT8* state_scene;
static UINT32 state_count[4][STATE_SCENE_VECTORS];
static UINT32 state_mix[4][3]; /* blend, combiner, clear */

struct state_vector {
	void* data;
	UINT32 count;
	UINT32 size; /* of an element */
};

static void scene_vectors(const struct hikaru_scene* scene, struct state_vector* vector)
{
#define VECTOR(n, name) \
	vector[n].data = scene->name; \
	vector[n].count = scene->name ## _count; \
	vector[n].size = sizeof(*scene->name)
	VECTOR(0, viewport);
	VECTOR(1, material);
	VECTOR(2, texture);
	VECTOR(3, lightset);
	VECTOR(4, mesh);
	VECTOR(5, vertex);
	VECTOR(6, index);
#undef VECTOR
}

static void antarctic_presave(void)
{
	UINT8* pos = state_scene;
	int i, n;

	memset(state_scene, 0, STATE_SCENE_SIZE);
	memset(state_count, 0, sizeof(state_count));
	memset(state_mix, 0, sizeof(state_mix));
	for (i = 0; i < 4; ++i) {
		const struct hikaru_scene* scene = &scenes[i];
		struct state_vector vector[STATE_SCENE_VECTORS];
		UINT32 size = 0;

		if (i != scene_latched && i != scene_last && !(list_running && i == scene_next))
			continue;
		scene_vectors(scene, vector);
		for (n = 0; n < STATE_SCENE_VECTORS; ++n)
			size += vector[n].count * vector[n].size;
		/* without the scene the screen has only the layers until the next one */
		if (size > state_scene + STATE_SCENE_SIZE - pos)
			continue;
		for (n = 0; n < STATE_SCENE_VECTORS; ++n) {
			if (!vector[n].count)
				continue;
			memcpy(pos, vector[n].data, vector[n].count * vector[n].size);
			pos += vector[n].count * vector[n].size;
			state_count[i][n] = vector[n].count;
		}
		state_mix[i][0] = scene->blend;
		state_mix[i][1] = scene->combiner;
		memcpy(&state_mix[i][2], scene->clear, sizeof(scene->clear));
	}
}

static void antarctic_postload(void)
{
	const UINT8* pos = state_scene;
	int i, n;

	hikaru_video_wait();
	for (i = 0; i < 4; ++i) {
		struct hikaru_scene* scene = &scenes[i];
		struct state_vector vector[STATE_SCENE_VECTORS];

		scene_clear(scene);
		HIKARU_RESERVE(scene, viewport, state_count[i][0]);
		scene->viewport_count = state_count[i][0];
		HIKARU_RESERVE(scene, material, state_count[i][1]);
		scene->material_count = state_count[i][1];
		HIKARU_RESERVE(scene, texture, state_count[i][2]);
		scene->texture_count = state_count[i][2];
		HIKARU_RESERVE(scene, lightset, state_count[i][3]);
		scene->lightset_count = state_count[i][3];
		HIKARU_RESERVE(scene, mesh, state_count[i][4]);
		scene->mesh_count = state_count[i][4];
		HIKARU_RESERVE(scene, vertex, state_count[i][5]);
		scene->vertex_count = state_count[i][5];
		HIKARU_RESERVE(scene, index, state_count[i][6]);
		scene->index_count = state_count[i][6];
		scene_vectors(scene, vector);
		for (n = 0; n < STATE_SCENE_VECTORS; ++n) {
			if (!vector[n].count)
				continue;
			memcpy(vector[n].data, pos, vector[n].count * vector[n].size);
			pos += vector[n].count * vector[n].size;
		}
		scene->blend = state_mix[i][0];
		scene->combiner = state_mix[i][1];
		memcpy(scene->clear, &state_mix[i][2], sizeof(scene->clear));
		/* the renderers must not reuse what they prepared for the replaced scenes */
		scene->serial = ++scene_serial;
		scene->lost = 0;
	}
	scene_taken = scene_latched;
	scene_lost = 0;
	for (i = 0; i < HIKARU_TEXTURE_BANKS; ++i)
		texture_changed(i, 0, 0, HIKARU_TEXTURE_WIDTH, HIKARU_TEXTURE_HEIGHT);
}

void hikaru_antarctic_init(void)
{
	int i;

	for (i = 0; i < HIKARU_TEXTURE_BANKS; ++i) {
		hikaru_texram[i] = auto_malloc(HIKARU_TEXRAM_SIZE);
		memset(hikaru_texram[i], 0, HIKARU_TEXRAM_SIZE);
	}
	for (i = 0; i < 4; ++i)
		scene_clear(&scenes[i]);
	transfer_timer = timer_alloc(transfer_step);
	list_timer = timer_alloc(list_end);

	state_save_register_global_array(antarctic_regs);
	state_save_register_global(transfer_left);
	state_save_register_global(list_running);
	for (i = 0; i < HIKARU_TEXTURE_BANKS; ++i)
		state_save_register_item_pointer("antarctic_texram", i, hikaru_texram[i], HIKARU_TEXRAM_SIZE / 2);
	/* the fields are all of 32 bits or less, with the same layout in all the platforms with the same byte order */
	state_save_register_memory("antarctic", 0, "gp", (UINT8*)&gp, 1, sizeof(gp));
	state_scene = auto_malloc(STATE_SCENE_SIZE);
	state_save_register_global_pointer(state_scene, STATE_SCENE_SIZE);
	state_save_register_global_2d_array(state_count);
	state_save_register_global_2d_array(state_mix);
	state_save_register_global(scene_next);
	state_save_register_global(scene_last);
	state_save_register_global(scene_latched);
	state_save_register_func_presave(antarctic_presave);
	state_save_register_func_postload(antarctic_postload);
}

