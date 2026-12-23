// license:BSD-3-Clause
// copyright-holders:R. Belmont, Andrea Mazzoleni
/***************************************************************************

    Sega/VideoLogic 315-6289 "ELAN"

    NAOMI 2 transform & lighting processor.  Turns model data in its 32MB
    of SDRAM into tile accelerator parameters for both CLX2s.

***************************************************************************/

/*
 * Differences from MAME:
 * The device is a set of C functions with 64-bit memory handlers.
 * A single PowerVR2 draws the whole screen, as in Flycast, so nothing is sent
 * twice.
 * The vertices are written directly in the geometry buffer of the PowerVR2,
 * without building the parameters of the tile accelerator and parsing them
 * again, for speed.
 * The polygons outside the screen, and the vertices used only by triangles
 * turned away, are discarded before lighting them.
 * The vertices are lit in groups of four with vector operations, with an
 * approximated power for the specular lights, for speed.
 * The modifier volumes are skipped, because the PowerVR2 emulation ignores
 * them.
 * The culling mode of the polygons is adjusted for the winding of the model
 * and of the projection as in Flycast, and applied by the PowerVR2. MAME does
 * not cull them.
 */

#include "driver.h"
#include "cpu/sh4/sh4.h"
#include "vidhrdw/elan.h"
#include "vidhrdw/elansimd.h"
#include "vidhrdw/powervr2.h"
#include "vidhrdw/powervr2gl.h"
#include <math.h>

/* registers */
enum {
	ELAN_ID = 0x00 / 4,
	ELAN_REVISION = 0x04 / 4,
	ELAN_RESET = 0x08 / 4,
	ELAN_QUEUE = 0x0c / 4,
	ELAN_SH4_CTRL = 0x10 / 4,
	ELAN_SDRAM_REFRESH = 0x14 / 4,
	ELAN_SDRAM_CONFIG = 0x1c / 4,
	ELAN_TILER = 0x30 / 4,
	ELAN_IRQ_STATUS = 0x74 / 4,
	ELAN_IRQ_MASK = 0x78 / 4
};

/* interrupt status */
#define IRQ_DMA_DONE 0x01
#define IRQ_COMMAND_DONE 0x02
#define IRQ_ERROR 0x10

/* commands */
enum {
	CMD_NULL = 0x0,
	CMD_PROJECTION = 0x3,
	CMD_MATRIX_LIGHT = 0x4,
	CMD_GMP = 0x5,
	CMD_ICH = 0x7,
	CMD_MODEL = 0x8,
	CMD_REGISTER_WAIT = 0xe,
	CMD_LINK = 0xf
};

/* optional parts of an ICH list vertex */
#define VTX_NORMAL 0x004
#define VTX_UV 0x008
#define VTX_COLOR 0x040
#define VTX_BUMP 0x100

/* light routing */
#define ROUTE_SPECULAR_OFFSET 0x1
#define ROUTE_DIFFUSE_OFFSET 0x2
#define ROUTE_ALPHA 0x4
#define ROUTE_SUBTRACT 0x8

#define MAX_LIGHTS 16
#define MAX_DEPTH 8
#define MAX_LINKS 0x100000
#define MAX_VERTICES 0x10000

/* size of the area drawn by the PowerVR2 */
#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480

/* access the 32-bit words of the 64-bit memory */
#define WORD(p, i) ((p)[DWORD_XOR_LE((i) * 4) / 4])
#define FWORD(p, i) u2f(WORD(p, i))
#define BIT_FIELD(value, shift, bits) (((value) >> (shift)) & ((1U << (bits)) - 1))

struct elan_light {
	int parallel;
	float color[3];
	float direction[3];
	float position[3];
	int routing, dmode, smode;
	int dist_inverse, dist_attenuation, angle_attenuation;
	float dist_a, dist_b;
	float angle_a, angle_b;
};

struct elan_vertex {
	float view[3]; /* view space */
	float uv[2];
	float base[4]; /* ARGB */
	float offs[4];
};

struct elan_strip {
	UINT32 index; /* first index */
	UINT32 count;
	int crossing;
};

static UINT32* elan_ram;
static UINT32 elan_regs[0x100 / 4];
static UINT32 elan_fifo[8];
static mame_timer* elan_dma_timer;
static int elan_dma_pending;

/* tile accelerator parameters passing through */
static unsigned elan_pass_remaining;
static unsigned elan_pass_vertex_words;

/* geometry state */
static UINT32 elan_user_clip;
static float elan_projection[4]; /* fx, tx, fy, ty */
static int elan_matrix_valid;
static float elan_matrix[4][3]; /* model to view space */
static float elan_normal_matrix[3][3];
static float elan_near, elan_far;
static float elan_envmap_offset[2];

static int elan_gmp_valid;
static UINT32 elan_gmp_select;
static float elan_gmp_gloss;
static float elan_gmp_diffuse[4];
static float elan_gmp_specular[4];

static int elan_light_model_valid;
static UINT32 elan_light_model_flags;
static UINT32 elan_diffuse_mask, elan_specular_mask;
static float elan_ambient_base[3];
static float elan_ambient_offset[3];
static struct elan_light elan_lights[MAX_LIGHTS];
static UINT32 elan_lights_valid;

/* model in progress */
static int elan_shadow_volume;
static int elan_model_reversed;
static UINT32 elan_model_tsp;

/* polygon in progress */
static UINT32 elan_format;
static int elan_textured;
static int elan_envmap;
static UINT32 elan_base_or; /* bits always set in the base color */
static UINT32 elan_offs_and; /* bits used of the offset color */
static float elan_view[MAX_VERTICES][3];
static vert elan_vert[MAX_VERTICES]; /* vertices ready for the PowerVR2 */
static struct elan_vertex elan_vertex[MAX_VERTICES]; /* vertices to be clipped, only for the polygons crossing the near plane */
static UINT8 elan_used[MAX_VERTICES]; /* set if the vertex is needed by a visible triangle */
static struct elan_strip elan_strip[MAX_VERTICES];
static unsigned elan_strip_size;
static UINT32 elan_index[MAX_VERTICES * 3]; /* the triangles of a fan are separated strips */
static unsigned elan_index_size;
static int elan_crossing; /* set if a visible strip crosses the near plane */

static int elan_execute(const UINT32* data, int fifo, UINT32 size, int depth);

static void CLIB_DECL elan_error(const char* format, ...)
{
	char text[256];
	va_list arg;

	va_start(arg, format);
	vsnprintf(text, sizeof(text), format, arg);
	va_end(arg);
	logerror("elan: %s\n", text);

	elan_regs[ELAN_IRQ_STATUS] |= IRQ_ERROR | IRQ_COMMAND_DONE;
	elan_pass_remaining = 0;
}

static void elan_reset_state(void)
{
	elan_matrix_valid = 0;
	elan_gmp_valid = 0;
	elan_light_model_valid = 0;
	elan_lights_valid = 0;
	elan_shadow_volume = 0;
	elan_model_reversed = 0;
	elan_model_tsp = 0;
}

static void elan_dma_done(int param)
{
	elan_dma_pending = 0;
	elan_regs[ELAN_IRQ_STATUS] |= IRQ_DMA_DONE;
}

static void elan_texture_dma(UINT32 destination, UINT32 size)
{
	struct sh4_ddt_dma ddt = { 0 };

	if (size > PVR_VRAM_MAX_MASK + 1) {
		elan_error("texture too large (%x bytes)", size);
		return;
	}

	/* the channel 2 of the SH-4 provides the data */
	ddt.destination = 0x04000000 | (destination & PVR_VRAM_MAX_MASK);
	ddt.length = size;
	ddt.channel = 2;
	ddt.mode = 25;
	sh4_dma_ddt(0, &ddt);

	/* TODO: 64 bits at 100MHz in theory */
	elan_dma_pending = 1;
	timer_adjust(elan_dma_timer, TIME_IN_CYCLES(512, 0), 0, TIME_NEVER);
}

static void elan_texture_copy(UINT32 source, UINT32 destination, UINT32 size)
{
	UINT32 i;

	if (size > PVR_VRAM_MAX_MASK + 1) {
		elan_error("texture too large (%x bytes)", size);
		return;
	}

	for (i = 0; i < size; i += 8) {
		const UINT32* data = elan_ram + ((source + i) & (ELAN_RAM_SIZE - 8)) / 4;
		pvr_texture_write(((destination + i) & PVR_VRAM_MAX_MASK) / 8, WORD(data, 0) | ((UINT64)WORD(data, 1) << 32), 0, 0);
	}

	elan_dma_pending = 1;
	timer_adjust(elan_dma_timer, TIME_IN_CYCLES(512, 0), 0, TIME_NEVER);
}

/**
 * Send the parameters of the tile accelerator until the next command, returning the bytes used.
 */
static UINT32 elan_pass_through(const UINT32* data, UINT32 size)
{
	UINT32 used = 0;

	while (used < size) {
		UINT32 word[8];
		int i;

		if (!elan_pass_remaining) {
			UINT32 pcw = WORD(data, used / 4);
			if (pcw & 0x08000000)
				break;
			elan_pass_remaining = pvr_ta_parameter_words(pcw, &elan_pass_vertex_words);
		}
		for (i = 0; i < 8; ++i)
			word[i] = WORD(data, used / 4 + i);
		pvr_ta_parameter(word);
		used += 32;
		elan_pass_remaining -= 8;
	}
	return used;
}

static void elan_unpack_color(UINT32 color, float argb[4])
{
	argb[0] = (color >> 24) / 255.0f;
	argb[1] = ((color >> 16) & 0xff) / 255.0f;
	argb[2] = ((color >> 8) & 0xff) / 255.0f;
	argb[3] = (color & 0xff) / 255.0f;
}

static UINT32 elan_pack_color(const float argb[4])
{
	return ((UINT32)(argb[0] * 255.0f) << 24) | ((UINT32)(argb[1] * 255.0f) << 16)
		| ((UINT32)(argb[2] * 255.0f) << 8) | (UINT32)(argb[3] * 255.0f);
}

static float elan_clamp(float value)
{
	return MAX(0.0f, MIN(1.0f, value));
}

static float elan_dot(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void elan_normalize(float v[3])
{
	float length = sqrtf(elan_dot(v, v));

	if (length > 0.0f) {
		v[0] /= length;
		v[1] /= length;
		v[2] /= length;
	}
}

static void elan_set_projection(const UINT32* data)
{
	int i;

	for (i = 0; i < 4; ++i)
		elan_projection[i] = FWORD(data, 2 + i);
}

static void elan_set_matrix(const UINT32* data)
{
	int i;

	elan_envmap_offset[0] = FWORD(data, 0x24 / 4);
	for (i = 0; i < 9; ++i)
		elan_normal_matrix[i / 3][i % 3] = FWORD(data, 0x28 / 4 + i);
	elan_envmap_offset[1] = FWORD(data, 0x4c / 4);

	elan_near = FWORD(data, 0x64 / 4);
	for (i = 0; i < 12; ++i)
		elan_matrix[i / 3][i % 3] = FWORD(data, 0x68 / 4 + i);
	elan_far = FWORD(data, 0x98 / 4);
	elan_matrix_valid = 1;
}

static void elan_set_light_model(const UINT32* data)
{
	UINT32 masks = WORD(data, 2);
	float color[4];

	elan_light_model_flags = WORD(data, 1);
	elan_diffuse_mask = masks & 0xffff;
	elan_specular_mask = masks >> 16;
	elan_unpack_color(WORD(data, 3), color);
	memcpy(elan_ambient_base, color + 1, sizeof(elan_ambient_base));
	elan_unpack_color(WORD(data, 4), color);
	memcpy(elan_ambient_offset, color + 1, sizeof(elan_ambient_offset));
	elan_light_model_valid = 1;
}

/**
 * Get a component of the direction, pointing away from the light, of 12 bits with the low ones in the control word.
 */
static float elan_light_direction(UINT32 high, UINT32 low)
{
	return -((INT8)high * 16 + (int)(low & 0xf)) / 2047.0f;
}

static void elan_set_light(const UINT32* data)
{
	UINT32 pcw = WORD(data, 0);
	UINT32 color = WORD(data, 1);
	UINT32 param = WORD(data, 2);
	int id = color & 0xf;
	struct elan_light* l = &elan_lights[id];
	int i;

	l->parallel = (pcw >> 20) & 1;
	l->color[0] = (color >> 24) / 255.0f;
	l->color[1] = ((color >> 16) & 0xff) / 255.0f;
	l->color[2] = ((color >> 8) & 0xff) / 255.0f;
	l->direction[0] = elan_light_direction(param >> 16, pcw >> 16);
	l->direction[1] = elan_light_direction(param >> 8, pcw >> 4);
	l->direction[2] = elan_light_direction(param, pcw);
	l->routing = BIT_FIELD(param, 24, 4);
	l->dist_attenuation = 0;
	l->angle_attenuation = 0;
	if (l->parallel) {
		l->dmode = BIT_FIELD(param, 28, 2);
		l->smode = 0;
	} else {
		UINT32 dist = WORD(data, 6);
		UINT32 angle = WORD(data, 7);

		l->dmode = BIT_FIELD(color, 5, 3);
		l->smode = BIT_FIELD(param, 28, 2);
		for (i = 0; i < 3; ++i)
			l->position[i] = FWORD(data, 3 + i);
		if (!dist && !angle && l->position[0] == 0.0f && l->position[1] == 0.0f && l->position[2] == 0.0f) {
			/* nothing for a point or spot light to work with */
			l->parallel = 1;
		} else {
			/* the upper halves of single precision numbers */
			l->dist_inverse = !(param & 0x80000000);
			l->dist_a = u2f(dist << 16);
			l->dist_b = u2f(dist & 0xffff0000);
			l->angle_a = u2f(angle << 16);
			l->angle_b = u2f(angle & 0xffff0000);
			l->dist_attenuation = l->dist_a != 1.0f || l->dist_b != 0.0f;
			l->angle_attenuation = l->angle_a != 1.0f || l->angle_b != 0.0f;
		}
	}

	/* the cone of a spot light uses it as is */
	if (l->parallel)
		elan_normalize(l->direction);

	/* the black ones have nothing to add */
	if (color & 0xffffff00)
		elan_lights_valid |= 1 << id;
	else
		elan_lights_valid &= ~(1 << id);
}

static void elan_set_gmp(const UINT32* data)
{
	UINT32 gloss = WORD(data, 1);

	elan_gmp_select = WORD(data, 2);
	elan_gmp_gloss = ldexpf(1.0f + (gloss & 0x1f) / 32.0f, (int)BIT_FIELD(gloss, 5, 3) - 1);
	elan_unpack_color(WORD(data, 3), elan_gmp_diffuse);
	elan_unpack_color(WORD(data, 4), elan_gmp_specular);
	elan_gmp_valid = 1;
}

static void elan_fetch_position(const UINT32* data, float view[3])
{
	float x = FWORD(data, 1);
	float y = FWORD(data, 2);
	float z = FWORD(data, 3);

	if (elan_matrix_valid) {
		/* the camera looks down the negative Z axis */
		view[0] = -(elan_matrix[0][0] * x + elan_matrix[1][0] * y + elan_matrix[2][0] * z + elan_matrix[3][0]);
		view[1] = elan_matrix[0][1] * x + elan_matrix[1][1] * y + elan_matrix[2][1] * z + elan_matrix[3][1];
		view[2] = -(elan_matrix[0][2] * x + elan_matrix[1][2] * y + elan_matrix[2][2] * z + elan_matrix[3][2]);
	} else {
		view[0] = x;
		view[1] = y;
		view[2] = z;
	}
}

/**
 * Light four vertices.
 * The colors are the alpha followed by the RGB.
 */
static void elan_light(const v4f view[3], const v4f normal[3], v4f base[4], v4f offs[4])
{
	const v4f zero = v4_set(0.0f);
	v4f diffuse[4] = { zero, zero, zero, zero };
	v4f specular[4] = { zero, zero, zero, zero };
	v4f reflection[3] = { zero, zero, zero };
	UINT32 lights;
	int i, id;

	lights = (elan_diffuse_mask | elan_specular_mask) & elan_lights_valid;
	if (lights & elan_specular_mask) {
		/* what an eye at the origin sees reflected */
		v4f distance = v4_sqrt(view[0] * view[0] + view[1] * view[1] + view[2] * view[2]);
		v4f scale = v4_select(distance > zero, 1.0f / distance, zero);
		v4f incidence = 2.0f * scale * (view[0] * normal[0] + view[1] * normal[1] + view[2] * normal[2]);
		for (i = 0; i < 3; ++i)
			reflection[i] = view[i] * scale - incidence * normal[i];
	}

	for (id = 0; lights; ++id, lights >>= 1) {
		const struct elan_light* l = &elan_lights[id];
		v4f direction[3];
		v4f strength = v4_set(l->routing & ROUTE_SUBTRACT ? -2.0f : 2.0f);

		if (!(lights & 1))
			continue;

		if (l->parallel) {
			for (i = 0; i < 3; ++i)
				direction[i] = v4_set(l->direction[i]);
		} else {
			v4f length, inverse, scale;

			for (i = 0; i < 3; ++i)
				direction[i] = l->position[i] - view[i];
			length = v4_sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
			inverse = 1.0f / length;
			scale = v4_select(length > zero, inverse, zero);
			for (i = 0; i < 3; ++i)
				direction[i] *= scale;
			if (l->dist_attenuation)
				strength *= v4_clamp(l->dist_b * (l->dist_inverse ? inverse : length) + l->dist_a);
			if (l->angle_attenuation) {
				v4f spot = direction[0] * l->direction[0] + direction[1] * l->direction[1] + direction[2] * l->direction[2];
				strength *= v4_clamp((1.0f - v4_max(spot, zero)) * l->angle_b + l->angle_a);
			}
		}

		if ((elan_diffuse_mask >> id) & 1) {
			v4f factor = strength;

			if (l->dmode <= 1) {
				v4f facing = normal[0] * direction[0] + normal[1] * direction[1] + normal[2] * direction[2];
				factor *= l->dmode ? v4_abs(facing) : v4_max(facing, zero);
			}
			if (l->routing & ROUTE_ALPHA) {
				diffuse[0] += l->color[0] * factor;
			} else {
				v4f* target = l->routing & ROUTE_DIFFUSE_OFFSET ? specular : diffuse;
				for (i = 0; i < 3; ++i)
					target[i + 1] += l->color[i] * factor * base[i + 1];
			}
		}
		if ((elan_specular_mask >> id) & 1) {
			v4f factor = strength;

			if (l->smode <= 1) {
				v4f facing = reflection[0] * direction[0] + reflection[1] * direction[1] + reflection[2] * direction[2];
				if (l->smode)
					facing = v4_abs(facing);
				factor *= v4_select(facing > zero, v4_min(v4_pow(facing, v4_set(elan_gmp_gloss)), v4_set(1.0f)), zero);
			}
			if (l->routing & ROUTE_ALPHA) {
				specular[0] += l->color[0] * factor;
			} else {
				v4f* target = l->routing & ROUTE_SPECULAR_OFFSET ? specular : diffuse;
				for (i = 0; i < 3; ++i)
					target[i + 1] += l->color[i] * factor * offs[i + 1];
			}
		}
	}

	for (i = 0; i < 3; ++i) {
		if (elan_light_model_flags & 0x20)
			diffuse[i + 1] += elan_ambient_base[i] * base[i + 1];
		else
			diffuse[i + 1] += elan_ambient_base[i];
		if (elan_light_model_flags & 0x40)
			specular[i + 1] += elan_ambient_offset[i] * offs[i + 1];
		else
			specular[i + 1] += elan_ambient_offset[i];
	}
	diffuse[0] += base[0];
	specular[0] += offs[0];

	for (i = 0; i < 4; ++i) {
		/* what doesn't fit in the base color goes to the offset color */
		if (elan_light_model_flags & 0x200)
			specular[i] += v4_max(diffuse[i] - 1.0f, zero);
		base[i] = v4_clamp(diffuse[i]);
		offs[i] = v4_clamp(specular[i]);
	}
}

INLINE v4i elan_pack_colors(const v4f argb[4])
{
	return (v4_to_int(argb[0] * 255.0f) << 24) | (v4_to_int(argb[1] * 255.0f) << 16)
		| (v4_to_int(argb[2] * 255.0f) << 8) | v4_to_int(argb[3] * 255.0f);
}

/**
 * Compute the texture coordinates and the colors of four vertices of the polygon.
 * The same vertex can be repeated.
 */
static void elan_shade(const UINT32* data, unsigned stride, const UINT32 index[4])
{
	v4f view[3], model[3], normal[3], base[4], offs[4], length, scale;
	v4i base_packed, offs_packed;
	const UINT32* color = 0;
	int i, j;

	for (j = 0; j < 4; ++j) {
		const UINT32* vertex = data + index[j] * stride;
		UINT32 header = WORD(vertex, 0);

		for (i = 0; i < 3; ++i)
			view[i][j] = elan_view[index[j]][i];
		vertex += 4;
		if (elan_format & VTX_NORMAL) {
			for (i = 0; i < 3; ++i)
				model[i][j] = FWORD(vertex, i);
			vertex += 4;
		} else {
			/* the scale is lost in the normalization */
			for (i = 0; i < 3; ++i)
				model[i][j] = (INT8)(header >> (i * 8));
		}
		if (elan_format & VTX_UV) {
			elan_vert[index[j]].u = FWORD(vertex, 0);
			elan_vert[index[j]].v = FWORD(vertex, 1);
			vertex += 2;
		} else {
			elan_vert[index[j]].u = 0.0f;
			elan_vert[index[j]].v = 0.0f;
		}
		if (elan_format & VTX_COLOR) {
			float argb[4];
			color = vertex;
			elan_unpack_color(WORD(color, 0), argb);
			for (i = 0; i < 4; ++i)
				base[i][j] = argb[i];
		}
	}

	for (i = 0; i < 3; ++i)
		normal[i] = elan_matrix_valid ? model[0] * elan_normal_matrix[i][0] + model[1] * elan_normal_matrix[i][1] + model[2] * elan_normal_matrix[i][2] : model[i];
	length = v4_sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
	scale = v4_select(length > 0.0f, 1.0f / length, v4_set(1.0f));
	for (i = 0; i < 3; ++i)
		normal[i] *= scale;

	if (elan_envmap) {
		v4f u = v4_clamp(elan_envmap_offset[0] + normal[0] * 0.5f + 0.5f);
		v4f v = v4_clamp(elan_envmap_offset[1] + normal[1] * 0.5f + 0.5f);
		for (j = 0; j < 4; ++j) {
			elan_vert[index[j]].u = u[j];
			elan_vert[index[j]].v = v[j];
		}
	}

	for (i = 0; i < 4; ++i) {
		if (elan_gmp_valid && (elan_gmp_select & 1))
			base[i] = v4_set(elan_gmp_diffuse[i]);
		else if (!color)
			base[i] = v4_set(1.0f);
		offs[i] = v4_set(elan_gmp_valid && (elan_gmp_select & 2) ? elan_gmp_specular[i] : 0.0f);
	}

	/* GMP can ask for the colors to be left alone */
	if (elan_light_model_valid && !(elan_gmp_valid && (elan_gmp_select & 0x200)))
		elan_light(view, normal, base, offs);

	if (!elan_textured)
		for (i = 0; i < 4; ++i)
			base[i] = v4_min(base[i] + offs[i], v4_set(1.0f));

	base_packed = elan_pack_colors(base);
	offs_packed = elan_pack_colors(offs);
	for (j = 0; j < 4; ++j) {
		elan_vert[index[j]].base = base_packed[j] | elan_base_or;
		elan_vert[index[j]].offset = offs_packed[j] & elan_offs_and;
	}

	if (elan_crossing) {
		for (j = 0; j < 4; ++j) {
			struct elan_vertex* v = &elan_vertex[index[j]];
			memcpy(v->view, elan_view[index[j]], sizeof(v->view));
			v->uv[0] = elan_vert[index[j]].u;
			v->uv[1] = elan_vert[index[j]].v;
			for (i = 0; i < 4; ++i) {
				v->base[i] = base[i][j];
				v->offs[i] = offs[i][j];
			}
		}
	}
}

static void elan_emit_vertex(const struct elan_vertex* v, vert* out)
{
	float w = -1.0f / v->view[2];

	out->x = -(elan_projection[0] * v->view[0] + elan_projection[1] * v->view[2]) * w;
	out->y = (elan_projection[2] * v->view[1] - elan_projection[3] * v->view[2]) * w;
	out->w = w;
	out->u = v->uv[0];
	out->v = v->uv[1];
	out->base = elan_pack_color(v->base) | elan_base_or;
	out->offset = elan_pack_color(v->offs) & elan_offs_and;
}

static int elan_clip_triangle(const struct elan_vertex* const in[3], struct elan_vertex result[4])
{
	float dist[3];
	int count = 0;
	int i, j;

	for (i = 0; i < 3; ++i)
		dist[i] = -in[i]->view[2] - elan_near;
	for (i = 0; i < 3; ++i) {
		int next = (i + 1) % 3;

		if (dist[i] >= 0.0f)
			result[count++] = *in[i];
		if ((dist[i] >= 0.0f) != (dist[next] >= 0.0f)) {
			/* the edge crosses the near plane */
			const struct elan_vertex* a = in[i];
			const struct elan_vertex* b = in[next];
			float t = dist[i] / (dist[i] - dist[next]);
			struct elan_vertex* v = &result[count++];

			for (j = 0; j < 3; ++j)
				v->view[j] = a->view[j] + (b->view[j] - a->view[j]) * t;
			for (j = 0; j < 2; ++j)
				v->uv[j] = a->uv[j] + (b->uv[j] - a->uv[j]) * t;
			for (j = 0; j < 4; ++j) {
				v->base[j] = a->base[j] + (b->base[j] - a->base[j]) * t;
				v->offs[j] = a->offs[j] + (b->offs[j] - a->offs[j]) * t;
			}
		}
	}
	return count;
}

static void elan_emit_triangle(const struct elan_vertex* a, const struct elan_vertex* b, const struct elan_vertex* c)
{
	/* a strip goes around a quad in a Z */
	static const int order[2][4] = { { 0, 1, 2 }, { 0, 1, 3, 2 } };
	const struct elan_vertex* const in[3] = { a, b, c };
	struct elan_vertex clipped[4];
	int count = elan_clip_triangle(in, clipped);
	vert* out;
	int i;

	if (count < 3)
		return;
	out = pvr_strip_begin(count);
	if (!out)
		return;
	for (i = 0; i < count; ++i)
		elan_emit_vertex(&clipped[order[count - 3][i]], &out[i]);
	pvr_strip_end(count);
}

/**
 * End the strip with the indices added after the last one, discarding it if nothing is visible.
 */
static void elan_strip_end(int cull)
{
	unsigned start = elan_strip_size ? elan_strip[elan_strip_size - 1].index + elan_strip[elan_strip_size - 1].count : 0;
	const UINT32* index = elan_index + start;
	int count = elan_index_size - start;
	int behind = 0;
	int visible = 0;
	int i;

	for (i = 0; i < count; ++i)
		if (-elan_view[index[i]][2] - elan_near < 0.0f)
			++behind;

	if (count < 3 || behind == count) {
		elan_index_size = start;
		return;
	}

	if (behind || cull < 2) {
		for (i = 0; i < count; ++i)
			elan_used[index[i]] = 1;
	} else {
		/*
		 * The PowerVR2 discards the triangles turned away with the same
		 * calculation, here it only avoids to light their vertices.
		 */
		for (i = 0; i < count - 2; ++i) {
			const vert* a = &elan_vert[index[i]];
			const vert* b = &elan_vert[index[i + 1]];
			const vert* c = &elan_vert[index[i + 2]];
			float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
			if (i & 1)
				area = -area;
			if (cull == 2 ? area < 0 : area > 0)
				continue;
			elan_used[index[i]] = 1;
			elan_used[index[i + 1]] = 1;
			elan_used[index[i + 2]] = 1;
			visible = 1;
		}
		if (!visible) {
			elan_index_size = start;
			return;
		}
	}

	if (behind)
		elan_crossing = 1;
	elan_strip[elan_strip_size].index = start;
	elan_strip[elan_strip_size].count = count;
	elan_strip[elan_strip_size].crossing = behind != 0;
	++elan_strip_size;
}

static void elan_strip_emit(const struct elan_strip* strip)
{
	const UINT32* index = elan_index + strip->index;
	int count = strip->count;
	int i;

	if (strip->crossing) {
		/* every other triangle of a strip goes around the other way */
		for (i = 0; i < count - 2; ++i)
			elan_emit_triangle(&elan_vertex[index[i + (i & 1)]], &elan_vertex[index[i + 1 - (i & 1)]], &elan_vertex[index[i + 2]]);
	} else {
		vert* out = pvr_strip_begin(count);
		const vert* lit;

		if (!out)
			return;
		i = 0;
		while (!elan_used[index[i]])
			++i;
		lit = &elan_vert[index[i]];
		for (i = 0; i < count; ++i) {
			out[i] = elan_vert[index[i]];
			if (!elan_used[index[i]]) {
				/* never drawn, but a different color makes the strip shaded */
				out[i].u = lit->u;
				out[i].v = lit->v;
				out[i].base = lit->base;
				out[i].offset = lit->offset;
			}
		}
		pvr_strip_end(count);
	}
}

/**
 * Compute the positions of the vertices, and check if some of them can be visible.
 */
static int elan_fetch_view(const UINT32* data, unsigned stride, unsigned count)
{
	float nearest = -1e38f, farthest = 1e38f;
	int outside = 0xf;
	unsigned i;

	for (i = 0; i < count; ++i, data += stride) {
		float* view = elan_view[i];
		float x, y, w;

		elan_fetch_position(data, view);
		w = -view[2];
		nearest = MAX(nearest, view[2]);
		farthest = MIN(farthest, view[2]);

		/*
		 * The sides of the screen are linear also before the perspective division, so a polygon with all the
		 * vertices over the same side stays there after the near clipping. The comparisons are false for the
		 * invalid numbers.
		 */
		x = -(elan_projection[0] * view[0] + elan_projection[1] * view[2]);
		y = elan_projection[2] * view[1] - elan_projection[3] * view[2];
		outside &= (x < 0) | ((x > SCREEN_WIDTH * w) << 1) | ((y < 0) << 2) | ((y > SCREEN_HEIGHT * w) << 3);

		/* used only for the vertices over the near plane */
		w = 1.0f / w;
		elan_vert[i].x = x * w;
		elan_vert[i].y = y * w;
		elan_vert[i].w = w;
	}
	return !outside && farthest <= -elan_near && nearest >= -elan_far;
}

static UINT32 elan_polygon(const UINT32* data, UINT32 size)
{
	UINT32 pcw = WORD(data, 0);
	UINT32 isp = WORD(data, 1);
	UINT32 tsp = WORD(data, 2) ^ elan_model_tsp;
	UINT32 tcw = WORD(data, 3);
	UINT32 format = WORD(data, 6);
	UINT32 count = WORD(data, 7);
	unsigned stride = 4 + (format & VTX_NORMAL ? 4 : 0) + (format & VTX_UV ? 2 : 0) + (format & VTX_COLOR ? 2 : 0) + (format & VTX_BUMP ? 4 : 0);
	UINT32 used;
	UINT32 header[8] = { 0 };
	UINT32 lit[4];
	unsigned lit_size;
	unsigned center, i;
	int list, offset, flip, start, cull;

	if (count > MAX_VERTICES)
		return 0;
	used = 32 + stride * 4 * count;
	if (used > size)
		return 0;
	if ((format & ~(VTX_NORMAL | VTX_UV | VTX_COLOR | VTX_BUMP)) != 0x002) {
		logerror("elan: unknown vertex format %08x\n", format);
		return used;
	}
	if (!count)
		return used;

	list = pvr_ta_list();
	if (list < 0)
		list = BIT_FIELD(pcw, 24, 3);

	if (list & 1) {
		/* a modifier volume only opens its list */
		header[0] = 0x80000000 | (list << 24) | (pcw & 0x40);
		header[1] = isp;
		pvr_ta_parameter(header);
		return used;
	}

	data += 8;
	if (!elan_fetch_view(data, stride, count))
		return used;

	elan_envmap = elan_gmp_valid && (elan_gmp_select & 0x800);
	elan_textured = ((format & VTX_UV) && (pcw & 0x08)) || elan_envmap || (format & VTX_BUMP);
	offset = elan_textured && !elan_envmap && ((pcw & 0x04) || (format & VTX_BUMP));
	if (elan_envmap)
		tsp = (tsp | 0x00100000) & ~0x00080000;

	/* the winding changes with the model, and with the left-handed projections, like the ones of the mirrors */
	flip = elan_model_reversed ^ ((elan_projection[0] < 0) != (elan_projection[2] < 0));

	/* floating point colors, only to have a header of a single block without colors */
	header[0] = 0x80000010 | (list << 24) | (elan_user_clip << 16) | ((pcw ^ (elan_shadow_volume ? 0x80 : 0)) & 0x80)
		| (elan_textured ? 0x08 : 0) | (offset ? 0x04 : 0) | (pcw & 0x02);
	header[1] = isp ^ (flip << 27);
	header[2] = tsp;
	header[3] = tcw;
	pvr_ta_parameter(header);
	elan_base_or = tsp & 0x00100000 ? 0 : 0xff000000;
	elan_offs_and = offset ? 0x00ffffff : 0;

	/* build the strips, marking the vertices needed */
	cull = BIT_FIELD(header[1], 27, 2);
	elan_format = format;
	elan_strip_size = 0;
	elan_index_size = 0;
	elan_crossing = 0;
	memset(elan_used, 0, count);
	center = 0;
	start = 1;
	for (i = 0; i < count; ++i) {
		UINT32 flags = WORD(data, i * stride);

		if (start) {
			center = i;
			start = 0;
		} else if (BIT_FIELD(flags, 29, 2) == 2) {
			/* one more triangle of a fan */
			elan_strip_end(cull);
			elan_index[elan_index_size++] = center;
			elan_index[elan_index_size++] = i - 1;
		}
		elan_index[elan_index_size++] = i;

		if (flags & 0x80000000) {
			elan_strip_end(cull);
			start = 1;
		}
	}
	elan_strip_end(cull);

	lit_size = 0;
	for (i = 0; i < count; ++i) {
		if (elan_used[i]) {
			lit[lit_size++] = i;
			if (lit_size == 4) {
				elan_shade(data, stride, lit);
				lit_size = 0;
			}
		}
	}
	if (lit_size) {
		for (i = lit_size; i < 4; ++i)
			lit[i] = lit[0];
		elan_shade(data, stride, lit);
	}

	for (i = 0; i < elan_strip_size; ++i)
		elan_strip_emit(&elan_strip[i]);
	return used;
}

/**
 * Execute a display list in the RAM.
 */
static int elan_execute_ram(UINT32 address, UINT32 size, int depth)
{
	address &= ELAN_RAM_SIZE - 8;
	return elan_execute(elan_ram + address / 4, 0, MIN(size, ELAN_RAM_SIZE - address), depth);
}

static int elan_execute(const UINT32* data, int fifo, UINT32 size, int depth)
{
	int links = 0;

	if (depth > MAX_DEPTH) {
		elan_error("commands nested too deep");
		return 0;
	}

	while (size >= 32) {
		UINT32 pcw = WORD(data, 0);
		UINT32 used = 32;

		if (elan_pass_remaining || !(pcw & 0x08000000)) {
			used = elan_pass_through(data, size & ~31);
		} else {
			switch (BIT_FIELD(pcw, 8, 4)) {
			case CMD_NULL :
				break;
			case CMD_PROJECTION :
				elan_set_projection(data);
				break;
			case CMD_MATRIX_LIGHT :
				if (WORD(data, 1) == 0xf && WORD(data, 2) == 0x7f) {
					used = 160;
					if (fifo || size < used) {
						elan_error("incomplete matrix");
						return 0;
					}
					elan_set_matrix(data);
				} else if (WORD(data, 1) & 0x10) {
					elan_set_light_model(data);
				} else {
					elan_set_light(data);
				}
				break;
			case CMD_GMP :
				used = 64;
				if (fifo || size < used) {
					elan_error("incomplete GMP");
					return 0;
				}
				elan_set_gmp(data);
				break;
			case CMD_ICH :
				used = fifo ? 0 : elan_polygon(data, size);
				if (!used) {
					elan_error("incomplete polygon");
					return 0;
				}
				break;
			case CMD_MODEL :
				elan_model_reversed = !(WORD(data, 1) & 0x08000000);
				elan_shadow_volume = (pcw >> 7) & 1;
				elan_model_tsp = WORD(data, 2);
				elan_user_clip = BIT_FIELD(pcw, 16, 2);
				if (!elan_execute_ram(WORD(data, 4), WORD(data, 6), depth + 1))
					return 0;
				elan_model_reversed = 0;
				elan_shadow_volume = 0;
				elan_model_tsp = 0;
				break;
			case CMD_REGISTER_WAIT :
				/* waits for bits of a CLX2 register, i.e. the end of a list */
				if (WORD(data, 1) != 0xffffffff && WORD(data, 3))
					elan_reset_state();
				break;
			case CMD_LINK : {
				UINT32 offset = WORD(data, 1);
				UINT32 destination = WORD(data, 2);
				UINT32 length = WORD(data, 3);

				if (offset & 0x80000000) {
					elan_texture_dma(destination, length);
				} else if (offset & 0x20000000) {
					elan_texture_copy(offset, destination, length);
				} else if (size - used < 32) {
					/* a link at the end of a block continues the list rather than nesting */
					if (++links > MAX_LINKS) {
						elan_error("endless display list");
						return 0;
					}
					fifo = 0;
					offset &= ELAN_RAM_SIZE - 8;
					data = elan_ram + offset / 4;
					size = MIN(length, ELAN_RAM_SIZE - offset);
					continue;
				} else if (!elan_execute_ram(offset, length, depth + 1)) {
					return 0;
				}
				break;
			}
			default :
				elan_error("unknown command %08x", pcw);
				return 0;
			}
		}

		data += used / 4;
		size -= used;
	}

	return 1;
}

static UINT32 elan_reg_read(unsigned reg)
{
	switch (reg) {
	case ELAN_ID :
		return 0xe1ad0000;
	case ELAN_REVISION :
		/* the games transfer the textures with the ELAN only when this is 0x10 or greater */
		return 0x10;
	case ELAN_QUEUE :
		/* queued commands, there has to be room for one more */
		return 0;
	case ELAN_SDRAM_REFRESH :
		return 0x2029;
	case ELAN_SDRAM_CONFIG :
		return 0xa7320961;
	}
	return elan_regs[reg];
}

static void elan_reg_write(unsigned reg, UINT32 data, UINT32 mem_mask)
{
	switch (reg) {
	case ELAN_RESET :
		if (!(data & ~mem_mask))
			elan_regs[ELAN_IRQ_STATUS] = 0;
		break;
	case ELAN_IRQ_STATUS :
		elan_regs[reg] &= ~(data & ~mem_mask);
		break;
	default :
		COMBINE_DATA(&elan_regs[reg]);
		break;
	}
}

READ64_HANDLER(elan_r)
{
	return elan_reg_read(offset * 2) | ((UINT64)elan_reg_read(offset * 2 + 1) << 32);
}

WRITE64_HANDLER(elan_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		elan_reg_write(offset * 2, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		elan_reg_write(offset * 2 + 1, data >> 32, mem_mask >> 32);
}

WRITE64_HANDLER(elan_command_w)
{
	unsigned index = (offset & 3) * 2;

	if ((UINT32)mem_mask != 0xffffffff)
		WORD(elan_fifo, index) = (WORD(elan_fifo, index) & (UINT32)mem_mask) | ((UINT32)data & ~(UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff) {
		UINT32 high_mask = mem_mask >> 32;
		WORD(elan_fifo, index + 1) = (WORD(elan_fifo, index + 1) & high_mask) | ((UINT32)(data >> 32) & ~high_mask);
		/* the write of the last word starts the command */
		if (index == 6 && !(high_mask & 0xff000000)
			&& elan_execute(elan_fifo, 1, sizeof(elan_fifo), 0) && !elan_dma_pending)
			elan_regs[ELAN_IRQ_STATUS] |= IRQ_COMMAND_DONE;
	}
}

void elan_start(UINT32* ram)
{
	int i;

	elan_ram = ram;
	elan_dma_timer = timer_alloc(elan_dma_done);

	/* the polygon in progress is never saved, as the commands are atomic */
	state_save_register_global_array(elan_regs);
	state_save_register_global_array(elan_fifo);
	state_save_register_global_array(elan_projection);
	state_save_register_global_array(elan_envmap_offset);
	state_save_register_global_array(elan_gmp_diffuse);
	state_save_register_global_array(elan_gmp_specular);
	state_save_register_global_array(elan_ambient_base);
	state_save_register_global_array(elan_ambient_offset);
	state_save_register_global_2d_array(elan_matrix);
	state_save_register_global_2d_array(elan_normal_matrix);
	state_save_register_global(elan_dma_pending);
	state_save_register_global(elan_pass_remaining);
	state_save_register_global(elan_pass_vertex_words);
	state_save_register_global(elan_user_clip);
	state_save_register_global(elan_matrix_valid);
	state_save_register_global(elan_near);
	state_save_register_global(elan_far);
	state_save_register_global(elan_gmp_valid);
	state_save_register_global(elan_gmp_select);
	state_save_register_global(elan_gmp_gloss);
	state_save_register_global(elan_light_model_valid);
	state_save_register_global(elan_light_model_flags);
	state_save_register_global(elan_diffuse_mask);
	state_save_register_global(elan_specular_mask);
	state_save_register_global(elan_lights_valid);
	state_save_register_global(elan_shadow_volume);
	state_save_register_global(elan_model_reversed);
	state_save_register_global(elan_model_tsp);
	for (i = 0; i < MAX_LIGHTS; ++i) {
		state_save_register_item_array("elan_light", i, elan_lights[i].color);
		state_save_register_item_array("elan_light", i, elan_lights[i].direction);
		state_save_register_item_array("elan_light", i, elan_lights[i].position);
		state_save_register_item("elan_light", i, elan_lights[i].parallel);
		state_save_register_item("elan_light", i, elan_lights[i].routing);
		state_save_register_item("elan_light", i, elan_lights[i].dmode);
		state_save_register_item("elan_light", i, elan_lights[i].smode);
		state_save_register_item("elan_light", i, elan_lights[i].dist_inverse);
		state_save_register_item("elan_light", i, elan_lights[i].dist_attenuation);
		state_save_register_item("elan_light", i, elan_lights[i].angle_attenuation);
		state_save_register_item("elan_light", i, elan_lights[i].dist_a);
		state_save_register_item("elan_light", i, elan_lights[i].dist_b);
		state_save_register_item("elan_light", i, elan_lights[i].angle_a);
		state_save_register_item("elan_light", i, elan_lights[i].angle_b);
	}
}

void elan_reset(void)
{
	memset(elan_regs, 0, sizeof(elan_regs));
	memset(elan_fifo, 0, sizeof(elan_fifo));
	elan_regs[ELAN_TILER] = 0x31;
	elan_dma_pending = 0;
	timer_adjust(elan_dma_timer, TIME_NEVER, 0, TIME_NEVER);
	elan_pass_remaining = 0;
	elan_pass_vertex_words = 8;
	elan_user_clip = 0;
	elan_reset_state();
}

