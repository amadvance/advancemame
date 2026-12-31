// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Andrea Mazzoleni
/*
 * Gaelco 3D OpenGL renderer
 *
 * The emulation thread queues the polygons and the changes of the palette, and
 * at the video update it passes them to the graphic thread, that draws them in
 * the same order. The two threads never use the same queue at the same time.
 *
 * As in the hardware, the image and the depth buffer are never cleared: each
 * polygon is drawn over the previous ones, also of the previous frames. The
 * parameters of a polygon are attributes of its vertices, and the texture ROM
 * is a single object, so consecutive polygons with the same state are drawn
 * together.
 *
 * The depth is the integer distance of the software renderer, computed for
 * each pixel. The one interpolated by the GPU has not enough precision for the
 * polygons over other ones, that the games draw at the same distance.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * Compared to the software renderer, the colors have 8 bits instead of 5.
 */

#include "driver.h"
#include "osdepend.h"
#include "gaelco3d.h"
#include "osdgl.h"
#include "vidhrdw/polylgcy.h"
#include "vidhrdw/gaelco3dgl.h"

#define GL_RED 0x1903
#define GL_RG 0x8227
#define GL_R8 0x8229
#define GL_RG8 0x822B
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_RGB5_A1 0x8057

/* the texture ROM has one or two banks, stored in the components of the texture */
#define TEXTURE_WIDTH 4096
#define TEXTURE_HEIGHT 4096
#define TEXTURE_BANK (TEXTURE_WIDTH * TEXTURE_HEIGHT)

/* the palette has a row for each color of the polygons */
#define PALETTE_WIDTH 256
#define PALETTE_HEIGHT 128

/* more than enough for some frames, if nothing draws them the oldest are lost */
#define VERTEX_MAX 0x40000

struct gl_vertex {
	float x, y;
	float ooz[3], uoz[3], voz[3]; /* variation in the bitmap, and value at the origin */
	float param[4]; /* column and row of the texture, color, distance */
};

struct gl_draw {
	int blend; /* mix with the image */
	int always; /* ignore the depth of the image */
	int palette; /* first palette row to change before drawing, or -1 */
	int palette_count;
	unsigned first, count; /* indices */
};

struct gl_palette {
	int row;
	UINT16 color[PALETTE_WIDTH];
};

struct gl_queue {
	struct gl_vertex* vertex;
	unsigned vertex_count, vertex_max;
	UINT32* index;
	unsigned index_count, index_max;
	struct gl_draw* draw;
	unsigned draw_count, draw_max;
	struct gl_palette* palette;
	unsigned palette_count, palette_max;
};

/* used only by the emulation thread, with the exception of the pointer to the queue to draw */
static struct {
	struct gl_queue queue[2];
	struct gl_queue* current; /* filled by the emulation */
	struct gl_queue* ready; /* drawn by the graphic thread, that empties it */
	UINT16 color[PALETTE_HEIGHT][PALETTE_WIDTH];
	UINT8 dirty[PALETTE_HEIGHT]; /* rows changed after the last polygon */
	int dirty_any;
	int skipped; /* the last polygons queued are of a skipped frame */
	int width, height;
} work;

/* used only by the graphic thread */
static struct {
	struct osd_gl_api api;
	GLuint vertex_array;
	GLuint vertex_buffer;
	GLuint index_buffer;
	GLuint texture;
	GLuint mask;
	GLuint palette;
	GLuint program;
	GLint scale;
	GLuint framebuffer;
	GLuint target;
	GLuint depth;
	int width, height; /* size of the target */
	unsigned drawn, draws, polygons, uploads; /* statistics */
	/* the palette to restore in a new context */
	UINT16 color[PALETTE_HEIGHT][PALETTE_WIDTH];
} gpu;

/*
 * Preparation, in the emulation thread
 */

static void* vector_grow(void* data, unsigned* max, unsigned count, unsigned size)
{
	*max = MAX(count, *max * 2);
	*max = MAX(*max, 1024);
	data = realloc(data, *max * (size_t)size);
	if (!data)
		fatalerror("Out of memory for the Gaelco 3D video\n");
	return data;
}

/* reserve some elements at the end of a vector */
#define VECTOR_RESERVE(v, name, n) \
	do { \
		if ((v)->name ## _count + (n) > (v)->name ## _max) \
		(v)->name = vector_grow((v)->name, &(v)->name ## _max, (v)->name ## _count + (n), sizeof(*(v)->name)); \
	} while (0)

static void queue_empty(struct gl_queue* queue)
{
	queue->vertex_count = queue->index_count = queue->draw_count = queue->palette_count = 0;
}

static void queue_free(struct gl_queue* queue)
{
	free(queue->vertex);
	free(queue->index);
	free(queue->draw);
	free(queue->palette);
}

void gaelco3d_gl_palette(offs_t offset, UINT16 color)
{
	/* the format of OpenGL has the opacity in the lowest bit */
	color = color << 1 | 1;
	if (work.color[offset / PALETTE_WIDTH][offset % PALETTE_WIDTH] != color) {
		work.color[offset / PALETTE_WIDTH][offset % PALETTE_WIDTH] = color;
		work.dirty[offset / PALETTE_WIDTH] = 1;
		work.dirty_any = 1;
	}
}

/**
 * Lose the polygons of the skipped frames, but not their changes of the palette.
 */
static void queue_drop(struct gl_queue* queue)
{
	unsigned i;

	for (i = 0; i < queue->palette_count; ++i) {
		work.dirty[queue->palette[i].row] = 1;
		work.dirty_any = 1;
	}
	queue_empty(queue);
}

/**
 * Get the draw call for a polygon, a new one if the state changes.
 */
static struct gl_draw* draw_get(struct gl_queue* queue, int blend, int always)
{
	struct gl_draw* draw = queue->draw_count ? &queue->draw[queue->draw_count - 1] : 0;
	int i;

	if (draw && !work.dirty_any && draw->blend == blend && draw->always == always)
		return draw;

	VECTOR_RESERVE(queue, draw, 1);
	draw = &queue->draw[queue->draw_count++];
	draw->blend = blend;
	draw->always = always;
	draw->palette = queue->palette_count;
	draw->first = queue->index_count;
	draw->count = 0;
	if (work.dirty_any) {
		for (i = 0; i < PALETTE_HEIGHT; ++i)
			if (work.dirty[i]) {
				VECTOR_RESERVE(queue, palette, 1);
				queue->palette[queue->palette_count].row = i;
				memcpy(queue->palette[queue->palette_count].color, work.color[i], sizeof(work.color[i]));
				++queue->palette_count;
				work.dirty[i] = 0;
			}
		work.dirty_any = 0;
	}
	draw->palette_count = queue->palette_count - draw->palette;
	return draw;
}

void gaelco3d_gl_polygon(const struct gaelco3d_polydata* extra, int count, const poly_vertex* v)
{
	struct gl_queue* queue = work.current;
	/* the polygons parallel to the screen with a negative distance are the backgrounds */
	int flat = extra->z0 < 0 && extra->ooz_dx == 0 && extra->ooz_dy == 0;
	float sign = flat && extra->ooz_base < 0 ? -1 : 1;
	UINT32 tex = extra->tex & (gaelco3d_texture_size - 1);
	struct gl_vertex vertex;
	struct gl_draw* draw;
	UINT32* index;
	int i;

	/*
	 * The games draw the whole image in a single frame, so the one of the skipped frame
	 * is replaced.
	 */
	if (work.skipped)
		queue_drop(queue);
	work.skipped = 0;

	if (queue->vertex_count + count > VERTEX_MAX) {
		/* nothing is drawing, keep only the last polygons, and send again all the palette */
		queue_empty(queue);
		memset(work.dirty, 1, sizeof(work.dirty));
		work.dirty_any = 1;
	}

	vertex.ooz[0] = extra->ooz_dx * sign;
	vertex.ooz[1] = extra->ooz_dy * sign;
	vertex.ooz[2] = extra->ooz_base * sign;
	vertex.uoz[0] = extra->uoz_dx * sign;
	vertex.uoz[1] = extra->uoz_dy * sign;
	vertex.uoz[2] = extra->uoz_base * sign;
	vertex.voz[0] = extra->voz_dx * sign;
	vertex.voz[1] = extra->voz_dy * sign;
	vertex.voz[2] = extra->voz_base * sign;
	/* the address has too many bits for a float */
	vertex.param[0] = tex % TEXTURE_WIDTH;
	vertex.param[1] = tex / TEXTURE_WIDTH;
	vertex.param[2] = extra->color / PALETTE_WIDTH;
	/* the ones with a negative distance ignore the depth, but they write it */
	vertex.param[3] = extra->z0 < 0 ? -extra->z0 : extra->z0;

	draw = draw_get(queue, extra->color == 0x7f00, extra->z0 < 0);
	VECTOR_RESERVE(queue, vertex, count);
	VECTOR_RESERVE(queue, index, (count - 2) * 3);
	index = queue->index + queue->index_count;
	for (i = 2; i < count; ++i) {
		*index++ = queue->vertex_count;
		*index++ = queue->vertex_count + i - 1;
		*index++ = queue->vertex_count + i;
	}
	draw->count += (count - 2) * 3;
	queue->index_count += (count - 2) * 3;
	for (i = 0; i < count; ++i) {
		vertex.x = v[i].x;
		vertex.y = v[i].y;
		queue->vertex[queue->vertex_count++] = vertex;
	}
}

void gaelco3d_gl_update(void)
{
	struct gl_queue* ready = work.ready;

	/* if the previous frame was not drawn, its polygons are needed, as nothing clears the image */
	if (ready->draw_count)
		return;
	work.ready = work.current;
	work.current = ready;
	work.skipped = 0;
}

/**
 * Keep the polygons of a skipped frame, to draw them later if the game doesn't draw
 * another image before.
 */
static void gaelco3d_gl_skip(void)
{
	work.skipped = 1;
}

/*
 * Drawing, in the graphic thread
 */

static const char* const ATTRIBUTES[] = { "position", "ooz", "uoz", "voz", "param", 0 };

static const char VERTEX[] =
	"in vec2 position;\n"
	"in vec3 ooz;\n"
	"in vec3 uoz;\n"
	"in vec3 voz;\n"
	"in vec4 param;\n"
	"flat out vec3 plane_ooz;\n"
	"flat out vec3 plane_uoz;\n"
	"flat out vec3 plane_voz;\n"
	"flat out vec4 tex_param;\n"
	"void main() {\n"
	"	plane_ooz = ooz;\n"
	"	plane_uoz = uoz;\n"
	"	plane_voz = voz;\n"
	"	tex_param = param;\n"
	"	gl_Position = vec4(position * vec2(2.0 / SCREEN_WIDTH, 2.0 / SCREEN_HEIGHT) - 1.0, 0.0, 1.0);\n"
	"}\n";

/*
 * The coordinates of the texture are offsets in the ROM: going over the end of
 * a row continues in the next one, and going over the end of the ROM continues
 * from the start.
 */
static const char FRAGMENT[] =
	"flat in vec3 plane_ooz;\n"
	"flat in vec3 plane_uoz;\n"
	"flat in vec3 plane_voz;\n"
	"flat in vec4 tex_param;\n"
	"out vec4 pixel;\n"
	"uniform sampler2D rom;\n"
	"uniform sampler2D mask;\n"
	"uniform sampler2D palette;\n"
	"uniform vec2 scale;\n"
	"vec3 texel(int a) {\n"
	"	a &= TEXTURE_MASK;\n"
	"	vec2 c = texelFetch(rom, ivec2(a & 4095, (a >> 12) & 4095), 0).rg;\n"
	"	int i = int((a < 16777216 ? c.r : c.g) * 255.0 + 0.5);\n"
	"	return texelFetch(palette, ivec2(i, int(tex_param.z)), 0).rgb;\n"
	"}\n"
	"void main() {\n"
	"	vec3 p = vec3(gl_FragCoord.xy * scale - 0.5, 1.0);\n"
	"	float ooz = dot(plane_ooz, p);\n"
	"	if (ooz <= 0.0) discard;\n"
	"	float z = 1.0 / ooz;\n"
	"	ivec2 t = ivec2(vec2(dot(plane_uoz, p), dot(plane_voz, p)) * z);\n"
	"	ivec2 b = t >> 8;\n"
	"	vec2 f = vec2(t & 255) * (1.0 / 256.0);\n"
	"	int a = int(tex_param.x) + (int(tex_param.y) + b.y) * 4096 + b.x;\n"
	"	int m = a & TEXTURE_MASK;\n"
	"	if (m < MASK_SIZE && texelFetch(mask, ivec2(m & 4095, m >> 12), 0).r > 0.0) discard;\n"
	"	vec3 c = mix(mix(texel(a), texel(a + 1), f.x), mix(texel(a + 4096), texel(a + 4097), f.x), f.y);\n"
	"	pixel = vec4(c, 0.5);\n"
	"	gl_FragDepth = min(floor(tex_param.w * z), 65536.0) * (1.0 / 65536.0);\n"
	"}\n";

/**
 * Create the target with the resolution of the output.
 */
static void target_create(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	float scale_x, scale_y;
	int width, height;

	osd_gl_output_scale(&scale_x, &scale_y);
	width = (int)(work.width * scale_x + 0.5f);
	height = (int)(work.height * scale_y + 0.5f);
	if (gpu.width == width && gpu.height == height)
		return;

	gl->ActiveTexture(GL_TEXTURE0);
	gpu.target = osd_gl_target_resize(gl, gpu.framebuffer, gpu.target, gpu.width, gpu.height, width, height);
	gpu.width = width;
	gpu.height = height;
	gl->BindRenderbuffer(GL_RENDERBUFFER, gpu.depth);
	gl->RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	gl->FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gpu.depth);
	/* the depth is lost, but the games start each frame with a background */
	gl->Disable(GL_SCISSOR_TEST);
	gl->DepthMask(1);
	osd_gl_clear_depth(gl, 1);
	gl->Clear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
}

static void palette_upload(int row, const UINT16* color)
{
	const struct osd_gl_api* gl = &gpu.api;

	memcpy(gpu.color[row], color, sizeof(gpu.color[row]));
	gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, row, PALETTE_WIDTH, 1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, color);
	++gpu.uploads;
}

static void queue_draw(const struct gl_queue* queue)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;
	int j;

	gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.framebuffer);
	gl->Viewport(0, 0, gpu.width, gpu.height);
	gl->Disable(GL_DITHER);
	gl->Disable(GL_CULL_FACE);
	gl->Disable(GL_STENCIL_TEST);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Enable(GL_DEPTH_TEST);
	gl->DepthMask(1);
	gl->BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

	gl->UseProgram(gpu.program);
	gl->Uniform2f(gpu.scale, work.width / (float)gpu.width, work.height / (float)gpu.height);
	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindTexture(GL_TEXTURE_2D, gpu.texture);
	gl->ActiveTexture(GL_TEXTURE0 + 1);
	gl->BindTexture(GL_TEXTURE_2D, gpu.mask);
	gl->ActiveTexture(GL_TEXTURE0 + 2);
	gl->BindTexture(GL_TEXTURE_2D, gpu.palette);
	gl->BindVertexArray(gpu.vertex_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, queue->vertex_count * sizeof(queue->vertex[0]), queue->vertex, GL_STREAM_DRAW);
	gl->BufferData(GL_ELEMENT_ARRAY_BUFFER, queue->index_count * sizeof(queue->index[0]), queue->index, GL_STREAM_DRAW);

	for (i = 0; i < queue->draw_count; ++i) {
		const struct gl_draw* draw = &queue->draw[i];
		for (j = 0; j < draw->palette_count; ++j)
			palette_upload(queue->palette[draw->palette + j].row, queue->palette[draw->palette + j].color);
		if (draw->blend)
			gl->Enable(GL_BLEND);
		else
			gl->Disable(GL_BLEND);
		gl->DepthFunc(draw->always ? GL_ALWAYS : GL_LESS);
		gl->DrawElements(GL_TRIANGLES, draw->count, GL_UNSIGNED_INT, (const void*)(size_t)(draw->first * sizeof(UINT32)));
	}
	gl->ActiveTexture(GL_TEXTURE0);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_BLEND);
	gpu.draws += queue->draw_count;
	gpu.polygons += queue->index_count / 3;
	++gpu.drawn;
}

static void renderer_render(struct osd_gl_image* image)
{
	target_create();
	if (work.ready->draw_count) {
		queue_draw(work.ready);
		queue_empty(work.ready);
	}

	memset(image, 0, sizeof(*image));
	image->texture = gpu.target;
	image->width = work.width;
	image->height = work.height;
	image->u1 = image->v1 = 1;
}

static GLuint texture_create(GLint format, int width, int height, GLenum components, GLenum type, const void* data)
{
	const struct osd_gl_api* gl = &gpu.api;
	GLuint name;

	gl->GenTextures(1, &name);
	gl->BindTexture(GL_TEXTURE_2D, name);
	gl->TexImage2D(GL_TEXTURE_2D, 0, format, width, height, 0, components, type, data);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return name;
}

static void rom_create(void)
{
	UINT8* bank;
	UINT8* mask;
	unsigned i;

	if (gaelco3d_texture_size > TEXTURE_BANK) {
		bank = malloc(TEXTURE_BANK * 2);
		if (!bank)
			fatalerror("Out of memory for the Gaelco 3D video\n");
		for (i = 0; i < TEXTURE_BANK; ++i) {
			bank[i * 2] = gaelco3d_texture[i];
			bank[i * 2 + 1] = gaelco3d_texture[TEXTURE_BANK + i];
		}
		gpu.texture = texture_create(GL_RG8, TEXTURE_WIDTH, TEXTURE_HEIGHT, GL_RG, GL_UNSIGNED_BYTE, bank);
		free(bank);
	} else
		gpu.texture = texture_create(GL_R8, TEXTURE_WIDTH, gaelco3d_texture_size / TEXTURE_WIDTH, GL_RED, GL_UNSIGNED_BYTE, gaelco3d_texture);

	mask = malloc(gaelco3d_texmask_size);
	if (!mask)
		fatalerror("Out of memory for the Gaelco 3D video\n");
	for (i = 0; i < gaelco3d_texmask_size; ++i)
		mask[i] = gaelco3d_texmask[i] ? 0xff : 0;
	gpu.mask = texture_create(GL_R8, TEXTURE_WIDTH, gaelco3d_texmask_size / TEXTURE_WIDTH, GL_RED, GL_UNSIGNED_BYTE, mask);
	free(mask);
}

/**
 * Create the objects in a new context.
 */
static int renderer_start(const struct osd_gl_api* api)
{
	static UINT16 color[PALETTE_HEIGHT][PALETTE_WIDTH];
	const struct osd_gl_api* gl = &gpu.api;
	char vertex[sizeof(VERTEX) + 128];
	char fragment[sizeof(FRAGMENT) + 128];
	int i;

	/* the changes of the palette already applied are not sent again */
	memcpy(color, gpu.color, sizeof(color));
	memset(&gpu, 0, sizeof(gpu));
	memcpy(gpu.color, color, sizeof(color));
	gpu.api = *api;

	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->BindVertexArray(gpu.vertex_array);
	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->GenBuffers(1, &gpu.index_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.index_buffer);
	for (i = 0; ATTRIBUTES[i]; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 2, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, x));
	gl->VertexAttribPointer(1, 3, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, ooz));
	gl->VertexAttribPointer(2, 3, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, uoz));
	gl->VertexAttribPointer(3, 3, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, voz));
	gl->VertexAttribPointer(4, 4, GL_FLOAT, 0, sizeof(struct gl_vertex), (const void*)offsetof(struct gl_vertex, param));

	gl->ActiveTexture(GL_TEXTURE0);
	rom_create();
	gpu.palette = texture_create(GL_RGB5_A1, PALETTE_WIDTH, PALETTE_HEIGHT, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, gpu.color);
	gl->GenRenderbuffers(1, &gpu.depth);
	gl->GenFramebuffers(1, &gpu.framebuffer);

	snprintf(vertex, sizeof(vertex), "#define SCREEN_WIDTH %d.0\n#define SCREEN_HEIGHT %d.0\n%s", work.width, work.height, VERTEX);
	snprintf(fragment, sizeof(fragment), "#define TEXTURE_MASK %u\n#define MASK_SIZE %u\n%s", gaelco3d_texture_size - 1, gaelco3d_texmask_size, FRAGMENT);
	gpu.program = osd_gl_program(gl, vertex, fragment, ATTRIBUTES);
	if (!gpu.program)
		return -1;
	gpu.scale = gl->GetUniformLocation(gpu.program, "scale");
	gl->UseProgram(gpu.program);
	gl->Uniform1i(gl->GetUniformLocation(gpu.program, "rom"), 0);
	gl->Uniform1i(gl->GetUniformLocation(gpu.program, "mask"), 1);
	gl->Uniform1i(gl->GetUniformLocation(gpu.program, "palette"), 2);
	return 0;
}

static const struct osd_gl_renderer renderer = {
	renderer_start,
	renderer_render,
	gaelco3d_gl_skip,
	0
};

static void gaelco3d_gl_stop(void)
{
	osd_game_bitmap_wait();
	osd_gl_renderer_set(0);
	queue_free(&work.queue[0]);
	queue_free(&work.queue[1]);
	logerror("gaelco3dgl: image %dx%d, frames %u, draws %u, triangles %u, palettes %u\n", gpu.width, gpu.height, gpu.drawn, gpu.draws, gpu.polygons, gpu.uploads);
}

int gaelco3d_gl_start(void)
{
	memset(&work, 0, sizeof(work));
	memset(gpu.color, 0, sizeof(gpu.color));
	work.current = &work.queue[0];
	work.ready = &work.queue[1];
	work.width = Machine->drv->screen_width;
	work.height = Machine->drv->screen_height;
	osd_gl_renderer_set(&renderer);
	add_exit_callback(gaelco3d_gl_stop);
	return 0;
}

