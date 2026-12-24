// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Hikaru OpenGL renderer
 *
 * The graphic thread draws the list prepared by the asynchronous one.
 *
 * The coordinates of the vertices are of the eye, and the lights are computed
 * for each pixel, like in the hardware.
 *
 * The picture keeps in the alpha what it covers, with the colors already
 * multiplied by it, to mix it with the layers of the 2D chip. It has the
 * resolution of the output, with the layers enlarged.
 *
 * The time spent by the driver in thousands of draws was the limit of the
 * speed, mainly in Planet Harriers and in the Raspberry Pi, as the translucent
 * triangles are sorted and change the state all the time. The consecutive
 * draws of a pass are joined in a single one, with a program that reads the
 * state in a texture, and that selects the texture and the operations of the
 * polygon with conditions. It's only one, made at the start, because the time
 * to compile it is noticeable in the game.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * The rules of the drawing are not documented, and what follows is a guess
 * that gives the pictures expected in the games:
 * - The holes, with an alpha up to a half.
 * - How the level of the textures is selected.
 */

#include <math.h>
#include "driver.h"
#include "osdgl.h"
#include "vidhrdw/hikaru3d.h"

#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_RGBA4 0x8056
#define GL_RGB5_A1 0x8057

/* biggest size of the image, relative to the original one */
#define SCALE_MAX 4

#define GL_RGBA32F 0x8814

/*
 * Draws worth a join, and limits of a join. The joined pixels are slower, and
 * in the Raspberry Pi they are the limit, with the exception of the scenes
 * with really a lot of draws, of a few triangles each one.
 */
#define JOIN_MIN 4
#define JOIN_MIN_ES 1000
#define JOIN_INDEX_ES 12 /* average indices of the draws */
#define JOIN_TEXTURES 14

/* the states are in columns of the texture, with a size always supported */
#define JOIN_COLUMNS 8
#define JOIN_LINES 1024
#define JOIN_STATES (JOIN_COLUMNS * JOIN_LINES)

/*
 * State of a joined draw in a line of a column of the texture:
 *  0 depth scale, bias of the level, pattern, unit of the texture
 *  1 blend, program
 *  2 ambient
 *  3 lights that reach all the sides
 *  4 lights
 * 20 ramps
 */
#define JOIN_WIDTH (4 + HIKARU_LIGHTS * 8)

struct gl_program {
	GLuint name;
	GLint center, focal, near, depth_scale, lod_bias, ambient, light, ramp, flat_light, fog, fog_color, pattern, blend;
	unsigned frame; /* last values set */
	int viewport, lightset, shading, lod_bias_value, depth_bias, depth_pass, pattern_value, blend_value;
};

struct join {
	unsigned draw, count; /* draws replaced */
	unsigned texture_count;
	UINT16 texture[JOIN_TEXTURES];
	UINT8 sampler[JOIN_TEXTURES];
};

/* state of the graphic thread */
static struct {
	struct osd_gl_api api;
	unsigned frame;
	struct gl_program* program[HIKARU_DRAW_MAX];
	GLuint texture[HIKARU_TEXTURE_MAX];
	GLuint sampler[27];
	GLuint vertex_array, vertex_buffer, index_buffer;

	/* joined draws */
	GLuint join_array, join_buffer, join_texture;
	struct gl_program join_program; /* without the uniforms that are in the texture */
	HIKARU_VECTOR(struct join, join);
	HIKARU_VECTOR(UINT16, join_vertex); /* state + 1 of each vertex of the scene */
	unsigned join_state_count;
	unsigned join_min;
	float join_state[JOIN_LINES][JOIN_COLUMNS][JOIN_WIDTH][4];
	/* value of each state of the scene in the last join that uses it */
	HIKARU_VECTOR(struct join_value {
		UINT32 serial; /* of the join */
		UINT16 value;
	}, join_value);

	GLuint layer_program, picture_program, mix_program;
	GLint mix_factor, mix_clear, mix_solid;
	GLuint layer_array, layer_buffer;
	GLuint layer[2];

	/* the two pictures of the hardware, the one in drawing, and the image with the layers */
	GLuint picture[4], framebuffer[4];
	GLuint depth;
	unsigned buffer[3]; /* where each picture is, the last one is the free one */
	unsigned shown; /* picture of the last scene */
	int width, height; /* size of the targets */
	int valid; /* if the image is complete */
	unsigned drawn, draws, uploads, programs; /* statistics */
} gpu;

/*
 * Drawing, in the graphic thread
 */

static const char* const ATTRIBUTES[] = { "position", "normal", "coord", "color", "color2", "specular", "ambient", "state_index", 0 };

/*
 * The first line of the image is at the bottom, like in the textures.
 * In a joined draw the last vertex of a triangle has its state.
 */
static const char VERTEX_SINGLE[] =
	"uniform vec3 ambient_scale;\n"
	"#define STATE_SET\n";
static const char VERTEX_JOIN[] =
	"in float state_index;\n"
	"flat out highp int state;\n"
	"#define ambient_scale 1.0\n"
	"#define STATE_SET state = int(state_index + 0.5) - 1\n";
static const char VERTEX[] =
	"in vec3 position;\n"
	"in vec3 normal;\n"
	"in vec2 coord;\n"
	"in vec4 color;\n"
	"in vec4 color2;\n"
	"in vec4 specular;\n"
	"in vec3 ambient;\n"
	"out vec3 eye;\n"
	"out vec3 face;\n"
	"out vec2 uv;\n"
	"out vec4 base;\n"
	"out vec3 base2;\n"
	"out vec4 shine;\n"
	"out vec3 glow;\n"
	"uniform vec2 center;\n"
	"uniform vec2 focal;\n"
	"uniform float near;\n"
	"void main() {\n"
	"	STATE_SET;\n"
	"	float w = -position.z;\n"
	"	eye = position;\n"
	"	face = normal;\n"
	"	uv = coord;\n"
	"	base = color;\n"
	"	base2 = color2.rgb;\n"
	"	shine = specular * vec4(vec3(255.0 / 64.0), 255.0);\n"
	"	glow = ambient * ambient_scale;\n"
	"	gl_Position = vec4(center * w + focal * position.xy, w - 2.0 * near, w);\n"
	"}\n";

static const char FRAGMENT[] =
	"in vec3 eye;\n"
	"in vec3 face;\n"
	"in vec2 uv;\n"
	"in vec4 base;\n"
	"in vec3 base2;\n"
	"in vec4 shine;\n"
	"in vec3 glow;\n"
	"out vec4 pixel;\n"
	"uniform vec2 fog;\n"
	"uniform vec3 fog_color;\n"
        /* the usual ordered dithering, the 16 patterns more are mirrored */
	"const int RANK[16] = int[16](0, 4, 1, 5, 6, 2, 7, 3, 1, 5, 0, 4, 7, 3, 6, 2);\n";
static const char FRAGMENT_SINGLE[] =
	"uniform sampler2D tex;\n"
	"uniform float lod_bias;\n"
	"uniform float depth_scale;\n"
	"uniform vec4 light[16];\n"
	"uniform vec4 ramp[16];\n"
	"uniform vec3 flat_light;\n"
	"uniform int pattern;\n"
	"uniform vec2 blend;\n"
	"void main() {\n";
/*
 * The bits of the program are HIKARU_DRAW_*, and the numbers in the position
 * of the state are from JOIN_LINES and JOIN_WIDTH.
 */
static const char FRAGMENT_JOIN[] =
	"flat in highp int state;\n"
	"uniform highp sampler2D data;\n"
	"#define DATA(n) texelFetch(data, ivec2(column + (n), line), 0)\n"
	"void main() {\n"
	"	int line = state & 1023;\n"
	"	int column = (state >> 10) * 36;\n"
	"	vec4 data0 = DATA(0);\n"
	"	vec4 data1 = DATA(1);\n"
	"	int program = int(data1.z);\n"
	"	int pattern = int(data0.z);\n"
	"	vec3 c = base.rgb;\n"
	"	float a = base.a;\n"
	"	float w = 1.0 / gl_FragCoord.w;\n"
	"	gl_FragDepth = log2(1.0 + w * data0.x) * (1.0 / 24.0);\n"
	"	if (pattern != 0) {\n"
	"		ivec2 p = ivec2(gl_FragCoord.xy) & 3;\n"
	"		if ((pattern & 16) != 0) p.x = 3 - p.x;\n"
	"		if ((RANK[p.y * 4 + p.x] >= (pattern & 7)) == ((pattern & 8) != 0)) discard;\n"
	"	}\n"
	"	if ((program & 0x0001) != 0) {\n"
	"		vec4 t = texel(int(data0.w), data0.y);\n"
	"		int combine = program & 0x000e;\n"
	"		c = t.rgb;\n"
	"		if ((program & 0x0010) != 0) { c = mix(base.rgb, t.rgb, base.a); a = t.a; }\n"
	"		else if (combine == 0x2) c = mix(base.rgb, t.rgb, t.a);\n"
	"		else {\n"
	"			a *= t.a;\n"
	"			if (combine == 0x4) c = t.rgb * base2;\n"
	"			else if (combine == 0x8) c = base.rgb;\n"
	"			else if (combine == 0xa) c = mix(base.rgb, base2, t.rgb);\n"
	"		}\n"
	"	} else if ((program & 0x0010) != 0) {\n"
	"		c = mix(base.rgb, base2, base.a);\n"
	"		a = 1.0;\n"
	"	}\n"
	"	if ((program & 0x4000) != 0 && a <= 0.5) discard;\n"
	"	if ((program & 0x8000) != 0 && a <= 1.0 / 255.0) discard;\n"
	"	if ((program & 0x0020) != 0) {\n"
	"		int lights = (program & 0x0700) >> 8;\n"
	"		vec3 diffuse = glow * DATA(2).rgb + DATA(3).rgb;\n"
	"		vec3 highlight = vec3(0.0);\n"
	"		vec3 n = normalize(face);\n"
	"		vec3 view = -normalize(eye);\n"
	"		for (int i = 0; i < lights; ++i) {\n"
	"			vec4 place = DATA(4 + i * 4);\n"
	"			vec4 color = DATA(5 + i * 4);\n"
	"			vec4 fade = DATA(6 + i * 4);\n"
	"			vec3 d = place.xyz - eye * place.w;\n"
	"			float r = length(d);\n"
	"			d /= r;\n"
	"			if (fade.z != 0.0) r = fade.z == 1.0 ? r * r : fade.z == 2.0 ? 1.0 / r : 1.0 / (r * r);\n"
	"			float power = clamp(fade.x * (r + fade.y), 0.0, 1.0);\n"
	"			if ((program & 0x0080) != 0) {\n"
	"				vec4 axis = DATA(7 + i * 4);\n"
	"				if (axis.w > 0.0) {\n"
	"					float s = clamp((dot(d, axis.xyz) - fade.w) * axis.w, 0.0, 1.0) * 15.0;\n"
	"					int j = min(int(s), 14);\n"
	"					float s0 = DATA(20 + i * 4 + (j >> 2))[j & 3];\n"
	"					float s1 = DATA(20 + i * 4 + ((j + 1) >> 2))[(j + 1) & 3];\n"
	"					power *= s > 0.0 ? mix(s0, s1, s - float(j)) : 0.0;\n"
	"				}\n"
	"			}\n"
	"			float f = dot(n, d);\n"
	"			diffuse += color.rgb * (power * (max(f, 0.0) + color.a));\n"
	"			if ((program & 0x0040) != 0 && f > 0.0) {\n"
	"				float h = dot(reflect(-d, n), view);\n"
	"				if (h > 0.0) highlight += color.rgb * (power * pow(h, shine.a));\n"
	"			}\n"
	"		}\n"
	"		c = c * diffuse + highlight * shine.rgb;\n"
	"	}\n"
	"	float distance = clamp((w - fog.x) * fog.y, 0.0, 1.0);\n"
	"	if ((program & 0x0800) != 0) c = mix(c, fog_color, distance);\n"
	"	pixel = vec4(c, 1.0);\n"
	"	if ((program & 0x8000) != 0) pixel = vec4(c * max(a, data1.x), a * data1.y);\n"
	"	else if ((program & 0x1000) != 0) {\n"
	"		if (distance == 1.0) discard;\n"
	"		pixel *= 1.0 - distance;\n"
	"	}\n"
	"}\n";

/**
 * Write the operations of a variant.
 */
static void variant_source(char* source, unsigned variant)
{
	/* how the texel is mixed with the colors of the material */
	static const char* const combine[8] = {
		"	c = t.rgb;\n",
		"	c = mix(base.rgb, t.rgb, t.a); a = base.a;\n",
		"	c = t.rgb * base2;\n",
		"	c = t.rgb;\n",
		"	c = base.rgb;\n",
		"	c = mix(base.rgb, base2, t.rgb);\n",
		"	c = t.rgb;\n",
		"	c = t.rgb;\n"
	};
	unsigned lights = (variant & HIKARU_DRAW_LIGHTS) >> HIKARU_DRAW_LIGHTS_SHIFT;

	source += sprintf(source,
			"	vec3 c = base.rgb;\n"
			"	float a = base.a;\n"
			"	float w = 1.0 / gl_FragCoord.w;\n"
	                /* the projected distance does not distinguish the far polygons */
			"	gl_FragDepth = log2(1.0 + w * depth_scale) * (1.0 / 24.0);\n"
			"%s%s%s%s%s%s",
			variant & HIKARU_DRAW_PATTERN ?
			"	{\n"
			"		ivec2 p = ivec2(gl_FragCoord.xy) & 3;\n"
			"		if ((pattern & 16) != 0) p.x = 3 - p.x;\n"
			"		if ((RANK[p.y * 4 + p.x] >= (pattern & 7)) == ((pattern & 8) != 0)) discard;\n"
			"	}\n": "",
			variant & HIKARU_DRAW_TEXTURE ?
			"	vec4 t = texture(tex, uv, lod_bias);\n"
			"	a *= t.a;\n": "",
			variant & HIKARU_DRAW_TEXTURE ?
			variant & HIKARU_DRAW_TWO_COLORS ?
			"	c = mix(base.rgb, t.rgb, base.a); a = t.a;\n": combine[(variant & HIKARU_DRAW_COMBINE) >> HIKARU_DRAW_COMBINE_SHIFT] : "",
			(variant & (HIKARU_DRAW_TEXTURE | HIKARU_DRAW_TWO_COLORS)) == HIKARU_DRAW_TWO_COLORS ?
			"	c = mix(base.rgb, base2, base.a); a = 1.0;\n": "",
			variant & HIKARU_DRAW_HOLES ? "	if (a <= 0.5) discard;\n" : "",
			variant & HIKARU_DRAW_BLEND ? "	if (a <= 1.0 / 255.0) discard;\n" : "");

	if (variant & HIKARU_DRAW_LIT) {
		if (lights) {
			source += sprintf(source,
					"	vec3 diffuse = glow + flat_light;\n"
					"	vec3 highlight = vec3(0.0);\n"
					"	vec3 n = normalize(face);\n"
					"	vec3 view = -normalize(eye);\n"
					"	for (int i = 0; i < %u; ++i) {\n"
					"		vec4 place = light[i * 4];\n"
					"		vec4 power_color = light[i * 4 + 1];\n"
					"		vec4 fade = light[i * 4 + 2];\n"
					"		vec3 d = place.xyz - eye * place.w;\n"
					"		float r = length(d);\n"
					"		d /= r;\n"
					"		if (fade.z != 0.0) r = fade.z == 1.0 ? r * r : fade.z == 2.0 ? 1.0 / r : 1.0 / (r * r);\n"
					"		float power = clamp(fade.x * (r + fade.y), 0.0, 1.0);\n"
					"%s"
					"		float f = dot(n, d);\n"
					"		diffuse += power_color.rgb * (power * (max(f, 0.0) + power_color.a));\n"
					"%s"
					"	}\n"
					"	c = c * diffuse%s;\n",
					lights,
					variant & HIKARU_DRAW_CONE ?
					"		vec4 axis = light[i * 4 + 3];\n"
					"		if (axis.w > 0.0) {\n"
					"			float s = clamp((dot(d, axis.xyz) - fade.w) * axis.w, 0.0, 1.0) * 15.0;\n"
					"			int j = min(int(s), 14);\n"
					"			float s0 = ramp[i * 4 + (j >> 2)][j & 3];\n"
					"			float s1 = ramp[i * 4 + ((j + 1) >> 2)][(j + 1) & 3];\n"
					"			power *= s > 0.0 ? mix(s0, s1, s - float(j)) : 0.0;\n"
					"		}\n": "",
					variant & HIKARU_DRAW_SPECULAR ?
					"		if (f > 0.0) {\n"
					"			float h = dot(reflect(-d, n), view);\n"
					"			if (h > 0.0) highlight += power_color.rgb * (power * pow(h, shine.a));\n"
					"		}\n": "",
					variant & HIKARU_DRAW_SPECULAR ? " + highlight * shine.rgb" : "");
		} else {
			source += sprintf(source, "	c *= glow + flat_light;\n");
		}
	}
	if (variant & HIKARU_DRAW_FOG)
		source += sprintf(source, "	c = mix(c, fog_color, clamp((w - fog.x) * fog.y, 0.0, 1.0));\n");
	if (variant & HIKARU_DRAW_BLEND)
		sprintf(source, "	pixel = vec4(c * max(a, blend.x), a * blend.y);\n");
	else if (variant & HIKARU_DRAW_FADE)
		sprintf(source,
			"	float fade = clamp((w - fog.x) * fog.y, 0.0, 1.0);\n"
			"	if (fade == 1.0) discard;\n"
			"	pixel = vec4(c, 1.0) * (1.0 - fade);\n");
	else
		sprintf(source, "	pixel = vec4(c, 1.0);\n");
}

static struct gl_program* program_get(unsigned variant)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct gl_program* program = gpu.program[variant];
	char vertex[2048];
	char source[8192];

	if (program)
		return program;

	snprintf(vertex, sizeof(vertex), "%s%s", VERTEX_SINGLE, VERTEX);
	snprintf(source, sizeof(source), "%s%s", FRAGMENT, FRAGMENT_SINGLE);
	variant_source(source + strlen(source), variant);
	strcat(source, "}\n");

	program = calloc(1, sizeof(*program));
	if (!program)
		fatalerror("Out of memory for the Hikaru video\n");
	gpu.program[variant] = program;
	++gpu.programs;
	program->name = osd_gl_program(gl, vertex, source, ATTRIBUTES);
	program->center = gl->GetUniformLocation(program->name, "center");
	program->focal = gl->GetUniformLocation(program->name, "focal");
	program->near = gl->GetUniformLocation(program->name, "near");
	program->depth_scale = gl->GetUniformLocation(program->name, "depth_scale");
	program->lod_bias = gl->GetUniformLocation(program->name, "lod_bias");
	program->ambient = gl->GetUniformLocation(program->name, "ambient_scale");
	program->light = gl->GetUniformLocation(program->name, "light");
	program->ramp = gl->GetUniformLocation(program->name, "ramp");
	program->flat_light = gl->GetUniformLocation(program->name, "flat_light");
	program->fog = gl->GetUniformLocation(program->name, "fog");
	program->fog_color = gl->GetUniformLocation(program->name, "fog_color");
	program->pattern = gl->GetUniformLocation(program->name, "pattern");
	program->blend = gl->GetUniformLocation(program->name, "blend");
	gl->UseProgram(program->name);
	gl->Uniform1i(gl->GetUniformLocation(program->name, "tex"), 0);
	return program;
}

/**
 * Make the program of the joined draws.
 */
static void join_program_make(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct gl_program* program = &gpu.join_program;
	char vertex[2048];
	char source[8192];
	char* s = source;
	unsigned i;

	snprintf(vertex, sizeof(vertex), "%s%s", VERTEX_JOIN, VERTEX);
	/* the texture is the same in all the triangle, so the derivatives are valid also in a condition */
	s += sprintf(s, "%suniform sampler2D tex[%u];\nvec4 texel(int unit, float lod_bias) {\n", FRAGMENT, JOIN_TEXTURES);
	for (i = 0; i < JOIN_TEXTURES - 1; ++i)
		s += sprintf(s, "	if (unit == %u) return texture(tex[%u], uv, lod_bias);\n", i, i);
	sprintf(s, "	return texture(tex[%u], uv, lod_bias);\n}\n%s", i, FRAGMENT_JOIN);

	program->name = osd_gl_program(gl, vertex, source, ATTRIBUTES);
	program->center = gl->GetUniformLocation(program->name, "center");
	program->focal = gl->GetUniformLocation(program->name, "focal");
	program->near = gl->GetUniformLocation(program->name, "near");
	program->fog = gl->GetUniformLocation(program->name, "fog");
	program->fog_color = gl->GetUniformLocation(program->name, "fog_color");
	gl->UseProgram(program->name);
	for (i = 0; i < JOIN_TEXTURES; ++i) {
		char name[16];
		snprintf(name, sizeof(name), "tex[%u]", i);
		gl->Uniform1i(gl->GetUniformLocation(program->name, name), i);
	}
	gl->Uniform1i(gl->GetUniformLocation(program->name, "data"), JOIN_TEXTURES);
}

static void texture_run(void)
{
	static const struct {
		GLint internal;
		GLenum type;
		unsigned bytes;
	} formats[3] = {
		{ GL_RGB5_A1, GL_UNSIGNED_SHORT_5_5_5_1, 2 },
		{ GL_RGBA4, GL_UNSIGNED_SHORT_4_4_4_4, 2 },
		{ GL_RGBA8, GL_UNSIGNED_BYTE, 4 }
	};
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;

	gl->ActiveTexture(GL_TEXTURE0);
	for (i = 0; i < hikaru_work.upload_count; ++i) {
		const struct hikaru_upload* u = &hikaru_work.upload[i];
		GLuint* name = &gpu.texture[u->texture];
		const UINT8* texel = hikaru_work.texel + u->offset;
		int level;

		if (u->remove) {
			gl->DeleteTextures(1, name);
			*name = 0;
			continue;
		}
		if (!*name)
			gl->GenTextures(1, name);
		gl->BindTexture(GL_TEXTURE_2D, *name);
		for (level = 0; level < u->levels; ++level) {
			unsigned width = u->width >> level;
			unsigned height = u->height >> level;
			gl->TexImage2D(GL_TEXTURE_2D, level, formats[u->format].internal, width, height, 0, GL_RGBA, formats[u->format].type, texel);
			texel += width * height * formats[u->format].bytes;
		}
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, u->levels - 1);
	}
	gpu.uploads += hikaru_work.upload_count;
	hikaru_work.upload_count = hikaru_work.texel_count = 0;
}

/**
 * Create the targets with the resolution of the output.
 */
static void target_create(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	float scale_x, scale_y;
	int width, height;
	unsigned i;

	osd_gl_output_scale(&scale_x, &scale_y);
	width = (int)(HIKARU_WIDTH * MAX(1, MIN(scale_x, SCALE_MAX)) + 0.5f);
	height = (int)(HIKARU_HEIGHT * MAX(1, MIN(scale_y, SCALE_MAX)) + 0.5f);
	if (gpu.width == width && gpu.height == height)
		return;
	gpu.width = width;
	gpu.height = height;
	gpu.valid = 0;

	if (!gpu.depth) {
		gl->GenTextures(4, gpu.picture);
		gl->GenRenderbuffers(1, &gpu.depth);
		gl->GenFramebuffers(4, gpu.framebuffer);
	}
	gl->BindRenderbuffer(GL_RENDERBUFFER, gpu.depth);
	gl->RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	gl->Disable(GL_SCISSOR_TEST);
	gl->ClearColor(0, 0, 0, 0);
	for (i = 0; i < 4; ++i) {
		gl->BindTexture(GL_TEXTURE_2D, gpu.picture[i]);
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, 0);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
		gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer[i]);
		gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu.picture[i], 0);
		if (i < 3)
			gl->FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gpu.depth);
		gl->Clear(GL_COLOR_BUFFER_BIT);
	}
	for (i = 0; i < 3; ++i)
		gpu.buffer[i] = i;
	/* the last scene must be drawn again */
	hikaru_work.scene_changed = hikaru_work.scene != 0;
}

static void lightset_set(const struct gl_program* program, const struct hikaru_state* state)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct hikaru_lighting lighting;

	hikaru_draw_lighting(state, &lighting);
	if (lighting.count)
		gl->Uniform4fv(program->light, lighting.count * 4, lighting.light[0]);
	if (lighting.cone)
		gl->Uniform4fv(program->ramp, lighting.count * 4, lighting.ramp[0]);
	gl->Uniform3f(program->flat_light, lighting.flat[0], lighting.flat[1], lighting.flat[2]);
}

static void viewport_set(const struct gl_program* program, const struct hikaru_state* state)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct hikaru_viewport* v = &hikaru_work.scene->viewport[state->viewport];
	const float unit = 1.0f / 255;
	float fog[2];

	gl->Uniform2f(program->center, v->center_x * (2.0f / HIKARU_WIDTH) - 1, v->center_y * (2.0f / HIKARU_HEIGHT) - 1);
	gl->Uniform2f(program->focal, v->focal_x * (2.0f / HIKARU_WIDTH), v->focal_y * (-2.0f / HIKARU_HEIGHT));
	gl->Uniform1f(program->near, v->near);
	/* not used by the variants without fog */
	if (v->fog_scale > 0 && v->fog_near > 0) {
		hikaru_draw_fog(state, fog);
		gl->Uniform2f(program->fog, fog[0], fog[1]);
		gl->Uniform3f(program->fog_color, v->fog_color[0] * unit, v->fog_color[1] * unit, v->fog_color[2] * unit);
	}
}

static void program_set(const struct hikaru_draw* draw)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct hikaru_state* state = &draw->state;
	struct gl_program* program = program_get(state->program);

	gl->UseProgram(program->name);
	if (program->frame != gpu.frame) {
		program->frame = gpu.frame;
		program->viewport = program->lightset = program->shading = program->depth_pass = program->pattern_value = program->blend_value = -1;
		program->lod_bias_value = 0x100;
	}
	if (program->viewport != state->viewport) {
		program->viewport = state->viewport;
		program->shading = -1;
		viewport_set(program, state);
	}
	if (program->depth_pass != state->pass || program->depth_bias != state->depth_bias) {
		program->depth_pass = state->pass;
		program->depth_bias = state->depth_bias;
		gl->Uniform1f(program->depth_scale, 1 - state->depth_bias * HIKARU_BIAS_SOLID);
	}
	if (state->program & HIKARU_DRAW_LIT) {
		if (program->shading != state->shading) {
			float ambient[3];
			program->shading = state->shading;
			hikaru_draw_ambient(state, ambient);
			gl->Uniform3f(program->ambient, ambient[0], ambient[1], ambient[2]);
		}
		if (program->lightset != state->lightset) {
			program->lightset = state->lightset;
			lightset_set(program, state);
		}
	}
	if ((state->program & HIKARU_DRAW_TEXTURE) && program->lod_bias_value != state->lod_bias) {
		program->lod_bias_value = state->lod_bias;
		gl->Uniform1f(program->lod_bias, state->lod_bias * 0.125f - 0.5f);
	}
	if ((state->program & HIKARU_DRAW_PATTERN) && program->pattern_value != state->pattern) {
		program->pattern_value = state->pattern;
		gl->Uniform1i(program->pattern, state->pattern);
	}
	if ((state->program & HIKARU_DRAW_BLEND) && program->blend_value != state->blend) {
		program->blend_value = state->blend;
		/* the added colors cover nothing, and the mode 3 has them already multiplied */
		gl->Uniform2f(program->blend, state->blend == 3, state->blend != 2);
	}
}

/**
 * Set the state of the triangles of a draw, in the last vertex of each one.
 * Returns 0 if not possible, because the vertices have already another state.
 */
static int join_draw_mark(const struct hikaru_draw* draw, unsigned value)
{
	UINT32* index = &hikaru_work.index[draw->first];
	unsigned i, j;

	for (i = 0; i < draw->count; i += 3, index += 3) {
		for (j = 0; j < 3; ++j) {
			UINT16* mark = &gpu.join_vertex[index[2]];
			UINT32 last = index[2];
			if (!*mark || *mark == value) {
				*mark = value;
				break;
			}
			index[2] = index[1];
			index[1] = index[0];
			index[0] = last;
		}
		if (j == 3)
			return 0;
	}
	return 1;
}

/**
 * Write a state in the texture, returns 0 if there is no space in the join.
 */
static int join_state_add(struct join* join, const struct hikaru_state* state)
{
	float (*data)[4] = gpu.join_state[gpu.join_state_count % JOIN_LINES][gpu.join_state_count / JOIN_LINES];
	unsigned unit = 0;

	if (gpu.join_state_count == JOIN_STATES)
		return 0;
	if (state->texture) {
		while (unit < join->texture_count && (join->texture[unit] != state->texture || join->sampler[unit] != state->sampler))
			++unit;
		if (unit == JOIN_TEXTURES)
			return 0;
		if (unit == join->texture_count) {
			join->texture[unit] = state->texture;
			join->sampler[unit] = state->sampler;
			++join->texture_count;
		}
	}
	data[0][0] = 1 - state->depth_bias * HIKARU_BIAS_SOLID;
	data[0][1] = state->lod_bias * 0.125f - 0.5f;
	data[0][2] = state->pattern;
	data[0][3] = unit;
	data[1][0] = state->blend == 3;
	data[1][1] = state->blend != 2;
	data[1][2] = state->program;
	if (state->program & HIKARU_DRAW_LIT) {
		struct hikaru_lighting lighting;
		hikaru_draw_ambient(state, data[2]);
		hikaru_draw_lighting(state, &lighting);
		memcpy(data[3], lighting.flat, sizeof(lighting.flat));
		memcpy(data[4], lighting.light, sizeof(lighting.light));
		memcpy(data[4 + HIKARU_LIGHTS * 4], lighting.ramp, sizeof(lighting.ramp));
	}
	++gpu.join_state_count;
	return 1;
}

static int join_possible(const struct hikaru_draw* first, const struct hikaru_draw* draw)
{
	return (draw == first || !draw->clear)
		&& draw->state.pass == first->state.pass
		&& draw->state.viewport == first->state.viewport
		&& !((draw->state.program ^ first->state.program) & HIKARU_DRAW_FADE)
		&& (!draw->state.texture || gpu.texture[draw->state.texture]);
}

/**
 * Search the draws to join.
 */
static void join_prepare(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned total = hikaru_work.draw_count;
	unsigned serial = 0;
	unsigned i, j;

	gpu.join_count = gpu.join_state_count = 0;
	for (i = 0; i < total; i = j) {
		const struct hikaru_draw* draw = &hikaru_work.draw[i];
		const struct hikaru_draw* first = draw;
		struct join* join;

		for (j = i; j < total && j < i + gpu.join_min; ++j)
			if (!join_possible(draw, &draw[j - i]))
				break;
		if (j < i + gpu.join_min || (gl->is_es && draw[JOIN_MIN_ES - 1].first - draw->first > JOIN_MIN_ES * JOIN_INDEX_ES)) {
			/* also the draws after the first one are too few, or too big */
			j = MAX(j, i + 1);
			continue;
		}
		/* also the joins that fail have their own serial, as they leave some values */
		if (!serial++) {
			HIKARU_RESERVE(&gpu, join_vertex, hikaru_work.scene->vertex_count);
			memset(gpu.join_vertex, 0, hikaru_work.scene->vertex_count * sizeof(gpu.join_vertex[0]));
			HIKARU_RESERVE(&gpu, join_value, hikaru_work.state_count);
			memset(gpu.join_value, 0, hikaru_work.state_count * sizeof(gpu.join_value[0]));
		}
		HIKARU_RESERVE(&gpu, join, 1);
		join = &gpu.join[gpu.join_count];
		memset(join, 0, sizeof(*join));
		join->draw = i;
		for (j = i; j < total; ++j, ++draw) {
			struct join_value* value;
			if (!join_possible(first, draw))
				break;
			value = &gpu.join_value[draw->state_index];
			if (value->serial != serial) {
				if (!join_state_add(join, &draw->state))
					break;
				value->serial = serial;
				value->value = gpu.join_state_count;
			}
			if (!join_draw_mark(draw, value->value))
				break;
		}
		join->count = j - i;
		if (join->count)
			++gpu.join_count;
		else
			j = i + 1;
	}
	if (!gpu.join_count)
		return;

	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.join_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, hikaru_work.scene->vertex_count * sizeof(gpu.join_vertex[0]), gpu.join_vertex, GL_STREAM_DRAW);
	gl->ActiveTexture(GL_TEXTURE0 + JOIN_TEXTURES);
	gl->BindTexture(GL_TEXTURE_2D, gpu.join_texture);
	gl->PixelStorei(GL_UNPACK_ROW_LENGTH, JOIN_WIDTH * JOIN_COLUMNS);
	gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, JOIN_WIDTH * ((gpu.join_state_count - 1) / JOIN_LINES + 1), MIN(gpu.join_state_count, JOIN_LINES), GL_RGBA, GL_FLOAT, gpu.join_state);
	gl->PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
	gl->ActiveTexture(GL_TEXTURE0);
}

static void join_draw(const struct join* join)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct hikaru_draw* first = &hikaru_work.draw[join->draw];
	const struct hikaru_draw* last = first + join->count - 1;
	unsigned i;

	gl->UseProgram(gpu.join_program.name);
	viewport_set(&gpu.join_program, &first->state);
	for (i = 0; i < join->texture_count; ++i) {
		gl->ActiveTexture(GL_TEXTURE0 + i);
		gl->BindTexture(GL_TEXTURE_2D, gpu.texture[join->texture[i]]);
		gl->BindSampler(i, gpu.sampler[join->sampler[i]]);
	}
	gl->BindVertexArray(gpu.join_array);
	gl->DrawElements(GL_TRIANGLES, last->first + last->count - first->first, GL_UNSIGNED_INT, (const void*)(size_t)(first->first * sizeof(UINT32)));
	gl->BindVertexArray(gpu.vertex_array);
	for (i = 0; i < join->texture_count; ++i)
		gl->BindSampler(i, 0);
	gl->ActiveTexture(GL_TEXTURE0);
}

/**
 * Draw the polygons in the bound target.
 */
static void draw_run(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	const float scale_x = gpu.width / (float)HIKARU_WIDTH;
	const float scale_y = gpu.height / (float)HIKARU_HEIGHT;
	const struct join* join = gpu.join;
	const struct join* join_end = gpu.join + gpu.join_count;
	struct hikaru_state last;
	int started = 0;
	unsigned i;

	if (!hikaru_work.draw_count)
		return;
	gl->BindVertexArray(gpu.vertex_array);
	gl->BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	gl->DepthFunc(GL_LEQUAL);
	gl->Enable(GL_DEPTH_TEST);
	memset(&last, 0, sizeof(last));
	for (i = 0; i < hikaru_work.draw_count; ++i) {
		const struct hikaru_draw* draw = &hikaru_work.draw[i];
		const struct hikaru_state* state = &draw->state;

		if (draw->clear) {
			gl->Disable(GL_SCISSOR_TEST);
			gl->DepthMask(1);
			gl->Clear(GL_DEPTH_BUFFER_BIT);
			gl->Enable(GL_SCISSOR_TEST);
			started = 0;
		}
		/* without the texture after a change of the context */
		if (state->texture && !gpu.texture[state->texture])
			continue;
		if (!started || last.pass != state->pass || ((last.program ^ state->program) & HIKARU_DRAW_FADE)) {
			if (state->pass != HIKARU_PASS_SOLID || (state->program & HIKARU_DRAW_FADE))
				gl->Enable(GL_BLEND);
			else
				gl->Disable(GL_BLEND);
			gl->DepthMask(state->pass == HIKARU_PASS_SOLID);
		}
		if (!started || last.viewport != state->viewport) {
			const struct hikaru_viewport* v = &hikaru_work.scene->viewport[state->viewport];
			int x0 = (int)(MAX(v->min_x, 0) * scale_x + 0.5f);
			int y0 = (int)(MAX(v->min_y, 0) * scale_y + 0.5f);
			int x1 = (int)(v->max_x * scale_x + 0.5f);
			int y1 = (int)(v->max_y * scale_y + 0.5f);
			gl->Scissor(x0, y0, MAX(x1 - x0, 0), MAX(y1 - y0, 0));
		}
		++gpu.draws;
		if (join < join_end && join->draw == i) {
			join_draw(join);
			i += join->count - 1;
			++join;
			started = 0;
			continue;
		}
		if (!started || last.texture != state->texture)
			gl->BindTexture(GL_TEXTURE_2D, gpu.texture[state->texture]);
		if (!started || last.sampler != state->sampler)
			gl->BindSampler(0, gpu.sampler[state->sampler]);
		program_set(draw);
		gl->DrawElements(GL_TRIANGLES, draw->count, GL_UNSIGNED_INT, (const void*)(size_t)(draw->first * sizeof(UINT32)));
		last = *state;
		started = 1;
	}
	gl->DepthMask(1);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Disable(GL_BLEND);
	gl->BindSampler(0, 0);
}

static void quad_draw(GLuint program, GLuint texture)
{
	const struct osd_gl_api* gl = &gpu.api;

	gl->UseProgram(program);
	gl->BindVertexArray(gpu.layer_array);
	gl->BindTexture(GL_TEXTURE_2D, texture);
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/**
 * Draw the scene in one of the two pictures.
 */
static void scene_run(void)
{
	static const GLenum attachments[] = { GL_COLOR_ATTACHMENT0, GL_DEPTH_STENCIL_ATTACHMENT };
	const struct osd_gl_api* gl = &gpu.api;
	unsigned buffer, kept, factor, target;

	join_prepare();
	gl->BindVertexArray(gpu.vertex_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, hikaru_work.scene->vertex_count * sizeof(hikaru_work.scene->vertex[0]), hikaru_work.scene->vertex, GL_STREAM_DRAW);
	gl->BufferData(GL_ELEMENT_ARRAY_BUFFER, hikaru_work.index_count * sizeof(hikaru_work.index[0]), hikaru_work.index, GL_STREAM_DRAW);

	target = gpu.buffer[2];
	gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer[target]);
	gl->ClearColor(0, 0, 0, 0);
	gl->Clear(GL_COLOR_BUFFER_BIT);
	draw_run();
	if (gl->InvalidateFramebuffer)
		gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 1, attachments + 1);

	factor = hikaru_scene_blend(hikaru_work.scene, &buffer, &kept);
	if (factor) {
		gl->Enable(GL_BLEND);
		gl->BlendColor(0, 0, 0, factor * (1.0f / 256));
		gl->BlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
		quad_draw(gpu.picture_program, gpu.picture[gpu.buffer[kept]]);
		gl->Disable(GL_BLEND);
	}
	gpu.buffer[2] = gpu.buffer[buffer];
	gpu.buffer[buffer] = target;
	gpu.shown = target;
}

/**
 * Mix the picture with the layers.
 */
static void mix_run(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct hikaru_mix* mix = hikaru_work.mix;
	int above, i;

	for (i = 0; i < 2; ++i) {
		if (!mix->layer[i].changed)
			continue;
		hikaru_work.mix->layer[i].changed = 0;
		gl->BindTexture(GL_TEXTURE_2D, gpu.layer[i]);
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, HIKARU_WIDTH, HIKARU_HEIGHT, 0, GL_RGBA, GL_UNSIGNED_BYTE, mix->layer[i].pixel);
	}
	gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer[3]);
	gl->ClearColor(0, 0, 0, 0);
	gl->Clear(GL_COLOR_BUFFER_BIT);
	gl->Enable(GL_BLEND);
	gl->BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	for (above = 0; above < 2; ++above) {
		/* the first layer is over the second one */
		for (i = 1; i >= 0; --i)
			if (mix->layer[i].shown && mix->layer[i].above == above)
				quad_draw(gpu.layer_program, gpu.layer[i]);
		if (above || !hikaru_work.scene)
			continue;
		gl->UseProgram(gpu.mix_program);
		gl->Uniform1f(gpu.mix_factor, mix->input >= 0 ? mix->factor : 0);
		gl->Uniform4f(gpu.mix_clear, mix->clear[0] / 255.0f, mix->clear[1] / 255.0f, mix->clear[2] / 255.0f, mix->clear[3] / 255.0f);
		gl->Uniform1i(gpu.mix_solid, mix->solid);
		gl->ActiveTexture(GL_TEXTURE0 + 1);
		gl->BindTexture(GL_TEXTURE_2D, gpu.layer[MAX(mix->input, 0)]);
		gl->ActiveTexture(GL_TEXTURE0);
		quad_draw(gpu.mix_program, gpu.picture[gpu.shown]);
	}
	gl->Disable(GL_BLEND);
}

static void renderer_render(struct osd_gl_image* image)
{
	const struct osd_gl_api* gl = &gpu.api;

	target_create();
	if (hikaru_work.mix && (hikaru_work.scene_changed || hikaru_work.mix_changed || !gpu.valid)) {
		++gpu.frame;
		gl->Viewport(0, 0, gpu.width, gpu.height);
		gl->Disable(GL_DITHER);
		gl->Disable(GL_CULL_FACE);
		gl->Disable(GL_STENCIL_TEST);
		gl->Disable(GL_SCISSOR_TEST);
		gl->Disable(GL_DEPTH_TEST);
		osd_gl_clear_depth(gl, 1);
		texture_run();
		if (hikaru_work.scene_changed)
			scene_run();
		mix_run();
		hikaru_work.scene_changed = hikaru_work.mix_changed = 0;
		gpu.valid = 1;
		++gpu.drawn;
	}

	memset(image, 0, sizeof(*image));
	image->texture = gpu.picture[3];
	image->width = HIKARU_WIDTH;
	image->height = HIKARU_HEIGHT;
	image->u1 = image->v1 = 1;
}

static void vertex_array_init(GLuint array)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;

	gl->BindVertexArray(array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.index_buffer);
	for (i = 0; i < 7; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(struct hikaru_vertex), (const void*)offsetof(struct hikaru_vertex, position));
	gl->VertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(struct hikaru_vertex), (const void*)offsetof(struct hikaru_vertex, normal));
	gl->VertexAttribPointer(2, 2, GL_FLOAT, 0, sizeof(struct hikaru_vertex), (const void*)offsetof(struct hikaru_vertex, uv));
	gl->VertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, 1, sizeof(struct hikaru_vertex), (const void*)offsetof(struct hikaru_vertex, color));
	gl->VertexAttribPointer(4, 4, GL_UNSIGNED_BYTE, 1, sizeof(struct hikaru_vertex), (const void*)offsetof(struct hikaru_vertex, color2));
	gl->VertexAttribPointer(5, 4, GL_UNSIGNED_BYTE, 1, sizeof(struct hikaru_vertex), (const void*)offsetof(struct hikaru_vertex, specular));
	gl->VertexAttribPointer(6, 3, GL_UNSIGNED_SHORT, 0, sizeof(struct hikaru_vertex), (const void*)offsetof(struct hikaru_vertex, ambient));
}

/**
 * Create the objects in a new context.
 */
static int renderer_start(const struct osd_gl_api* api)
{
	static const char layer_vertex[] =
		"in vec2 position;\n"
		"out vec2 uv;\n"
		"void main() {\n"
		"	uv = position;\n"
		"	gl_Position = vec4(position * 2.0 - 1.0, 0.0, 1.0);\n"
		"}\n";
	static const char layer_fragment[] =
		"in vec2 uv;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"void main() {\n"
		"	pixel = texture(tex, uv).bgra;\n"
		"}\n";
	static const char picture_fragment[] =
		"in vec2 uv;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"void main() {\n"
		"	pixel = texture(tex, uv);\n"
		"}\n";
	static const char mix_fragment[] =
		"in vec2 uv;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"uniform sampler2D layer;\n"
		"uniform float factor;\n"
		"uniform vec4 clear;\n"
		"uniform int solid;\n"
		"void main() {\n"
		"	vec4 p = mix(texture(tex, uv), vec4(texture(layer, uv).bgr, 1.0), factor);\n"
		"	p += (1.0 - p.a) * vec4(clear.rgb, clear.a);\n"
		"	pixel = vec4(p.rgb, solid != 0 || p.a > 0.001 ? 1.0 : 0.0);\n"
		"}\n";
	static const float quad[8] = { 0, 0, 1, 0, 0, 1, 1, 1 };
	static const GLint wrap[3] = { GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE };
	static const GLint min_filter[3] = { GL_NEAREST, GL_LINEAR, GL_LINEAR_MIPMAP_LINEAR };
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;

	for (i = 0; i < HIKARU_DRAW_MAX; ++i)
		free(gpu.program[i]);
	free(gpu.join);
	free(gpu.join_vertex);
	free(gpu.join_value);
	memset(&gpu, 0, sizeof(gpu));
	gpu.api = *api;
	gpu.join_min = api->is_es ? JOIN_MIN_ES : JOIN_MIN;
	/* all is sent again with the next frame */
	hikaru_work.lost = 1;
	hikaru_work.mix_changed = 1;
	if (hikaru_work.mix)
		hikaru_work.mix->layer[0].changed = hikaru_work.mix->layer[1].changed = 1;

	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->GenBuffers(1, &gpu.index_buffer);
	gl->GenBuffers(1, &gpu.join_buffer);
	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->GenVertexArrays(1, &gpu.join_array);
	vertex_array_init(gpu.join_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.join_buffer);
	gl->EnableVertexAttribArray(7);
	gl->VertexAttribPointer(7, 1, GL_UNSIGNED_SHORT, 0, sizeof(UINT16), 0);
	vertex_array_init(gpu.vertex_array);

	gl->GenTextures(1, &gpu.join_texture);
	gl->BindTexture(GL_TEXTURE_2D, gpu.join_texture);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, JOIN_WIDTH * JOIN_COLUMNS, JOIN_LINES, 0, GL_RGBA, GL_FLOAT, 0);

	gl->GenVertexArrays(1, &gpu.layer_array);
	gl->BindVertexArray(gpu.layer_array);
	gl->GenBuffers(1, &gpu.layer_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.layer_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
	gl->EnableVertexAttribArray(0);
	gl->VertexAttribPointer(0, 2, GL_FLOAT, 0, 2 * sizeof(float), 0);

	gl->GenTextures(2, gpu.layer);
	for (i = 0; i < 2; ++i) {
		gl->BindTexture(GL_TEXTURE_2D, gpu.layer[i]);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	}

	gl->GenSamplers(27, gpu.sampler);
	for (i = 0; i < 27; ++i) {
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_MIN_FILTER, min_filter[i / 9]);
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_MAG_FILTER, i / 9 ? GL_LINEAR : GL_NEAREST);
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_WRAP_S, wrap[i % 3]);
		gl->SamplerParameteri(gpu.sampler[i], GL_TEXTURE_WRAP_T, wrap[i / 3 % 3]);
	}

	gpu.layer_program = osd_gl_program(gl, layer_vertex, layer_fragment, ATTRIBUTES);
	gpu.picture_program = osd_gl_program(gl, layer_vertex, picture_fragment, ATTRIBUTES);
	gpu.mix_program = osd_gl_program(gl, layer_vertex, mix_fragment, ATTRIBUTES);
	join_program_make();
	if (!gpu.layer_program || !gpu.picture_program || !gpu.mix_program || !gpu.join_program.name)
		return -1;
	gpu.mix_factor = gl->GetUniformLocation(gpu.mix_program, "factor");
	gpu.mix_clear = gl->GetUniformLocation(gpu.mix_program, "clear");
	gpu.mix_solid = gl->GetUniformLocation(gpu.mix_program, "solid");
	gl->UseProgram(gpu.mix_program);
	gl->Uniform1i(gl->GetUniformLocation(gpu.mix_program, "layer"), 1);
	/* also a common variant, to detect the errors at the start */
	return program_get(HIKARU_DRAW_TEXTURE | HIKARU_DRAW_LIT | HIKARU_DRAW_SPECULAR | 1 << HIKARU_DRAW_LIGHTS_SHIFT)->name ? 0 : -1;
}

static const struct osd_gl_renderer renderer = {
	renderer_start,
	renderer_render
};

void hikaru_gl_start(void)
{
	hikaru_draw_start();
	osd_gl_renderer_set(&renderer);
}

void hikaru_gl_stop(void)
{
	osd_async_drain();
	osd_game_bitmap_wait();
	osd_gl_renderer_set(0);
	logerror("hikarugl: image %dx%d, frames %u, draws %u, uploads %u, programs %u\n", gpu.width, gpu.height, gpu.drawn, gpu.draws, gpu.uploads, gpu.programs);
}

