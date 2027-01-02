// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * 3dfx Voodoo 1/2/3 and Banshee OpenGL renderer
 *
 * The emulation thread queues the triangles, the fills, the pixels written
 * by the CPU, and the changes of the textures and of the tables, in the order
 * of the emulated commands. The graphic thread executes them with its own
 * copy of the texture memory. The emulation never waits, and a job belongs
 * to a single thread at a time.
 *
 * The images have the resolution of the output, and stay in the GPU. The boot
 * tests of the games read back what they draw, so the rendering starts in
 * software, and it moves to OpenGL when the frame buffer is not read for some
 * time. If it's read again, the rendering returns in software.
 *
 * The Voodoo 1/2 have two or three buffers with the size of the screen, and a
 * separate texture memory. The Banshee and the Voodoo 3 have a single memory, where
 * the games put any number of buffers, that are also used as textures. See
 * struct vgl_buffer.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * It favors the speed over the accuracy. The colors are not dithered, as the
 * frame buffer has 8 bits for color, and the depth is a linear function of W
 * instead of the 16 bits floating point format. The stipple, the alpha planes
 * and the detail textures are not emulated, and the trilinear filter only if the
 * levels are split between the two TMUs.
 */

#include <math.h>
#include "driver.h"
#include "osdepend.h"
#include "voodoo.h"
#include "polylgcy.h"
#include "voodsimd.h"
#include "vooddefs.h"
#include "osdgl.h"
#include "voodoogl.h"

#define GL_RGB 0x1907
#define GL_RED 0x1903
#define GL_R8 0x8229
#define GL_RGBA4 0x8056
#define GL_RGB5_A1 0x8057
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_LINEAR_MIPMAP_NEAREST 0x2701
#define GL_NEAREST_MIPMAP_NEAREST 0x2700
#define GL_NEAREST_MIPMAP_LINEAR 0x2702
#define GL_TEXTURE_MAX_LEVEL 0x813D
#define GL_UNPACK_ALIGNMENT 0x0CF5

#define PAGE_SIZE (1 << VOODOO_GL_PAGE_SHIFT)
#define JOB_MAX 32 /* power of two */
#define TARGET_MAX 3 /* front, back and the third buffer, only Voodoo 1/2 */
#define IMAGE_MAX 32 /* bits of a mask */
#define DEPTH_INDEX TARGET_MAX /* image of the only depth buffer of the Voodoo 1/2 */
#define IMAGE_COLOR 0
#define IMAGE_DEPTH 1
#define IMAGE_RAW 2 /* 16 bits values of a depth prepared by the CPU */
#define MONITOR_MAX 2
#define SIZE_MAX_X 1024
#define SIZE_MAX_Y 1024
#define TEXTURE_HASH 1024
#define TEXTURE_BYTES_MAX (64 * 1024 * 1024)
#define TEXTURE_COUNT_MAX 4096
#define TEXTURE_AGE_MIN 4 /* jobs before evicting a texture */
#define SUSPEND_FRAMES 30 /* frames without reads before leaving the software rendering */
#define SUSPEND_FRAMES_SHARED 240 /* the same for the shared memory, that isn't updated by OpenGL */

#define PRESENT_RGB 1
#define PRESENT_ALPHA 2
#define PRESENT_DEPTH 4

/* growing array */
struct vgl_array {
	void* data;
	unsigned count, max;
};

/* registers read by the pixel pipeline */
struct vgl_tmu {
	UINT32 texmode; /* TEXMODE_NONE if not used */
	UINT32 base[9]; /* address of each level */
	UINT32 lodmask;
	INT32 lodmin, lodmax, lodbias;
	UINT16 width, height; /* size of the level 0 */
	int image; /* image used as texture, -1 for none */
	int trilinear; /* interpolate the levels */
};

struct vgl_state {
	int target; /* color image */
	int aux; /* depth image, -1 for none */
	int present; /* only for the pixels written by the CPU */
	int raw; /* pixels written without the pixel pipeline */
	UINT32 fbzcp, fbzmode, alphamode, fogmode;
	UINT32 const0, const1, chromakey, chromarange, fogcolor, zacolor;
	int left, top, right, bottom;
	struct vgl_tmu tmu[MAX_TMU];
};

struct vgl_vertex {
	float x, y, z, w; /* z is the source of the depth */
	float r, g, b, a;
	float s0, t0, w0;
	float s1, t1, w1;
};

struct vgl_pixel {
	UINT16 x, y;
	rgb_t color;
};

/* copy of the 2D engine */
struct vgl_copy {
	int source, target;
	int source_x, source_y, x, y, width, height;
	int step; /* -1 if the source rows go up while the destination goes down */
	UINT32 fbzmode; /* type of the depth */
};

enum {
	VGL_DRAW, /* triangles */
	VGL_CLEAR,
	VGL_PIXELS,
	VGL_PAGE, /* page of texture memory */
	VGL_LOOKUP, /* colors of the textures of a TMU */
	VGL_FOG,
	VGL_IMAGE, /* new use of the image tmu, of kind page, and width count */
	VGL_ROWS, /* height of the image tmu in count */
	VGL_LOAD, /* rows of the image tmu, starting from page, with the pixels in the data */
	VGL_COPY
};

struct vgl_command {
	int type;
	unsigned state; /* index of the state */
	unsigned first, count; /* vertices, pixels or offset of the data */
	unsigned tmu, page;
};

/* drawing up to a swap of the buffers */
struct vgl_job {
	struct vgl_array command, state, vertex, pixel, depth, data, copy;
	unsigned targets; /* mask of the changed images */
	unsigned needed; /* mask of the images used with their previous content */
	unsigned cleared; /* mask of the images cleared, or new */
	int width, height;
};

/*
 * Image drawn by the graphics card in the shared memory of the Banshee and the
 * Voodoo 3. The buffers have no fixed position, and the games use as texture what
 * they draw, or what they copy from the frame buffer with the 2D engine.
 *
 * The memory of the emulation doesn't contain these images. If the CPU
 * writes there, the image is forgotten, and the memory is used again.
 */
struct vgl_buffer {
	UINT32 address, stride; /* in bytes, the stride is 0 if not used */
	UINT32 start, end; /* part of the memory used, the first rows may be of another buffer */
	int kind;
	int is_tracked; /* forget the image if its memory is overwritten */
	int height; /* rows of the image */
	unsigned used; /* last use */
};

UINT8 voodoo_gl_dirty[MAX_TMU][VOODOO_GL_PAGES];
UINT32 voodoo_gl_drawn[VOODOO_GL_PAGES];

/* state of the emulation thread */
static struct {
	int age; /* frames after the last read of the frame buffer */
	UINT32 pages[MAX_TMU];
	int width, height;
	int is_shared; /* the TMUs and the buffers have the same memory */
	struct vgl_buffer buffer[IMAGE_MAX];
	unsigned used; /* counter of the uses of the buffers */
	rgb_t* lookup[MAX_TMU]; /* last lookup sent */
	rgb_t lookup_data[MAX_TMU][256];
	rgb_t clut[33];
	/* statistics */
	unsigned jobs, joined, resumes, suspends;
} emu;

/*
 * Queue of the jobs. The indexes only increase. The emulation thread owns
 * the jobs from published to tail, with the last one still growing. The graphic
 * thread owns the ones from head to published, that changes only when it is
 * idle, in VIDEO_UPDATE.
 */
static struct vgl_job jobs[JOB_MAX];
static unsigned job_tail;
static unsigned job_published;
static unsigned job_head;

/* published with the jobs */
static struct {
	int visible;
	struct vgl_monitor {
		int target; /* -1 if not shown */
		int x, y, width, height; /* position in the bitmap */
		int source_x, source_y, source_width, source_height; /* position in the image */
		int flip; /* rotated by 180 degrees */
	} monitor[MONITOR_MAX];
	int width, height; /* size of the bitmap */
	unsigned update; /* mask of the monitors to draw */
	rgb_t clut[33];
	int clut_identity;
	unsigned clut_version;
} display;

struct vgl_texture_key {
	UINT32 address, layout, size, levels;
	UINT32 lookup_low, lookup_high;
};

struct vgl_texture {
	struct vgl_texture_key key;
	struct vgl_texture* next;
	GLuint name;
	unsigned bytes;
	unsigned decoded; /* version of the texture memory */
	unsigned used; /* last job that used it */
	int sampler; /* sampler already set, -1 for none */
	int levels;
};

/* key of a program, the fields not used are 0 */
struct vgl_program_key {
	UINT32 fbzcp, fbzmode, alphamode, fogmode, tex0, tex1, pixels;
};

struct vgl_program {
	struct vgl_program_key key;
	struct vgl_program* next;
	GLuint name;
	GLint scale, depth, const0, const1, chroma, chroma_high, fogcolor, alpha_ref, bias, image[MAX_TMU];
};

struct vgl_image {
	int kind;
	int width, height; /* size for the game, 0 if not created */
	int image_width, image_height; /* size with the resolution of the output */
	float scale_x, scale_y;
	GLuint texture, framebuffer; /* color */
	GLuint depth; /* renderbuffer */
	int attached; /* depth image of the framebuffer, -1 for none */
	int undefined; /* depth never cleared */
	int clear_area; /* pixels of the biggest clear of the depth */
	float depth_scale; /* biggest W with a linear depth */
};

/* flags of vgl_program_key.pixels */
#define PIXELS_ENABLE 1
#define PIXELS_RAW 2
#define PIXELS_MASK 4 /* not all the pixels of the rectangle are written */
#define PIXELS_DEPTH 8 /* each pixel has its depth */
#define TEXTURE_LIMIT 16 /* keep the coordinates inside the texels of the triangle */
#define TEXTURE_IMAGE(tmu) (32 << (3 * (tmu))) /* the texture is an image */
#define TEXTURE_IMAGE_CLAMP_S(tmu) (64 << (3 * (tmu)))
#define TEXTURE_IMAGE_CLAMP_T(tmu) (128 << (3 * (tmu)))

/* state of the graphic thread */
static struct {
	struct osd_gl_api api;
	UINT8* ram[MAX_TMU]; /* the same if the memory is shared */
	UINT32 mask[MAX_TMU];
	int is_shared;
	unsigned page_version[MAX_TMU][VOODOO_GL_PAGES];
	unsigned version; /* counter of the page changes, never 0 */
	UINT32 lookup[MAX_TMU][256];
	UINT64 lookup_hash[MAX_TMU];
	unsigned job; /* counter of the jobs */
	int width, height; /* size of the frame buffers for the game */
	float output_x, output_y; /* scale of the output */
	struct vgl_image image[IMAGE_MAX];
	GLuint screen, screen_framebuffer; /* image with the CLUT applied, and all the monitors */
	int screen_width, screen_height;
	unsigned screen_valid; /* mask of the monitors already drawn */
	int screen_target[MONITOR_MAX];
	unsigned displayed; /* mask of the images displayed at least once */
	int skipped; /* some frames were not displayed after the last one */
	unsigned screen_clut;
	GLuint fog, clut;
	unsigned clut_version;
	GLuint pixel_color, pixel_aux, pixel_framebuffer;
	GLuint vertex_array, vertex_buffer, limit_buffer;
	struct vgl_array limit; /* limits of the texture coordinates, only with scaled images */
	GLuint quad_array, quad_buffer;
	struct vgl_texture* hash[TEXTURE_HASH];
	unsigned texture_bytes, texture_count;
	struct vgl_program* program;
	GLuint screen_program;
	int bound, bound_aux; /* images bound, -1 for none */
	UINT32 decode[256 * 256];
	UINT32 color[SIZE_MAX_X * SIZE_MAX_Y];
	UINT32 aux[SIZE_MAX_X * SIZE_MAX_Y];
	/* statistics */
	unsigned drawn, replaced, triangles, draws, decoded, pages, pixels, programs;
	double decoded_bytes;
} gpu;

static void* vgl_array_add(struct vgl_array* array, unsigned size, unsigned count)
{
	void* data;

	if (array->count + count > array->max) {
		array->max = MAX(array->count + count, 2 * array->max);
		array->max = MAX(array->max, 64);
		array->data = realloc(array->data, array->max * size);
		if (!array->data)
			fatalerror("Out of memory for the Voodoo OpenGL queue\n");
	}
	data = (UINT8*)array->data + array->count * size;
	array->count += count;
	return data;
}

static struct vgl_job* vgl_job_open(void)
{
	return &jobs[job_tail % JOB_MAX];
}

static void vgl_job_reset(struct vgl_job* job)
{
	job->command.count = job->state.count = job->vertex.count = 0;
	job->pixel.count = job->depth.count = job->data.count = job->copy.count = 0;
	job->targets = 0;
	job->needed = 0;
	job->cleared = 0;
	job->width = emu.width;
	job->height = emu.height;
}

/**
 * Complete the job in progress. With a full queue continue in the same job,
 * as the commands say the buffer where to draw.
 */
static void vgl_job_close(void)
{
	if (!vgl_job_open()->command.count)
		return;
	if (job_tail + 1 - __atomic_load_n(&job_head, __ATOMIC_ACQUIRE) == JOB_MAX) {
		++emu.joined;
		return;
	}
	++emu.jobs;
	++job_tail;
	vgl_job_reset(vgl_job_open());
}

/**
 * Register the images read, or changed only in part.
 */
static void vgl_job_need(unsigned mask)
{
	struct vgl_job* job = vgl_job_open();

	job->needed |= mask & ~job->cleared;
}

static struct vgl_command* vgl_command_add(int type)
{
	struct vgl_command* command = vgl_array_add(&vgl_job_open()->command, sizeof(struct vgl_command), 1);

	memset(command, 0, sizeof(*command));
	command->type = type;
	return command;
}

static void* vgl_command_data(int type, unsigned tmu, unsigned page, unsigned size)
{
	struct vgl_job* job = vgl_job_open();
	struct vgl_command* command = vgl_command_add(type);

	command->tmu = tmu;
	command->page = page;
	command->first = job->data.count;
	return vgl_array_add(&job->data, 1, size);
}

/**
 * Get the command where to add something drawn with a state, the previous
 * one if nothing changed.
 */
static struct vgl_command* vgl_command_state(int type, const struct vgl_state* state, unsigned first)
{
	struct vgl_job* job = vgl_job_open();
	struct vgl_command* command;
	struct vgl_state* last = 0;
	unsigned mask;

	if (job->state.count)
		last = (struct vgl_state*)job->state.data + job->state.count - 1;
	if (last && memcmp(last, state, sizeof(*state)) == 0) {
		command = (struct vgl_command*)job->command.data + job->command.count - 1;
		if (command->type == type && command->state == job->state.count - 1 && type != VGL_CLEAR)
			return command;
	} else {
		last = vgl_array_add(&job->state, sizeof(*state), 1);
		*last = *state;
	}

	command = vgl_command_add(type);
	command->state = job->state.count - 1;
	command->first = first;
	mask = (1U << state->target) | (state->aux >= 0 ? 1U << state->aux : 0);
	vgl_job_need(mask);
	job->targets |= mask;
	return command;
}

/**
 * Forget the image of a buffer.
 */
static void vgl_buffer_drop(int index)
{
	struct vgl_buffer* buffer = &emu.buffer[index];
	UINT32 page;

	if (buffer->is_tracked)
		for (page = buffer->start >> VOODOO_GL_PAGE_SHIFT; page <= (buffer->end - 1) >> VOODOO_GL_PAGE_SHIFT && page < VOODOO_GL_PAGES; ++page)
			voodoo_gl_drawn[page] &= ~(1U << index);
	buffer->stride = 0;
}

/**
 * Forget the images in a range of memory, with the exception of one.
 *
 * The ones used as depth buffer are never forgotten, but only recognized by
 * address and stride, as the games use the same depth memory for buffers of
 * different size, clearing it before.
 */
static void vgl_buffer_overwrite(UINT32 start, UINT32 end, int keep)
{
	UINT32 mask = 0;
	UINT32 page;
	int i;

	if (start >= end)
		return;
	for (page = start >> VOODOO_GL_PAGE_SHIFT; page <= (end - 1) >> VOODOO_GL_PAGE_SHIFT && page < VOODOO_GL_PAGES; ++page)
		mask |= voodoo_gl_drawn[page];
	for (i = 0; mask; ++i, mask >>= 1)
		if ((mask & 1) && i != keep && emu.buffer[i].start < end && emu.buffer[i].end > start)
			vgl_buffer_drop(i);
}

void voodoo_gl_overwrite(UINT32 address, UINT32 length)
{
	vgl_buffer_overwrite(address, address + length, -1);
}

static int vgl_buffer_find(UINT32 address, UINT32 stride)
{
	int i;

	for (i = 0; i < IMAGE_MAX; ++i)
		if (emu.buffer[i].stride == stride && emu.buffer[i].address == address) {
			emu.buffer[i].used = ++emu.used;
			return i;
		}
	return -1;
}

/**
 * Find the image that contains a buffer to display, and its first row in the image.
 *
 * The address displayed is the one of the first row visible, that can be different from
 * the one used to draw.
 */
static int vgl_buffer_find_row(UINT32 address, UINT32 stride, int* row)
{
	int index = vgl_buffer_find(address, stride);
	int i;

	*row = 0;
	for (i = 0; i < IMAGE_MAX && index < 0; ++i) {
		const struct vgl_buffer* buffer = &emu.buffer[i];
		if (buffer->stride == stride && buffer->kind == IMAGE_COLOR && buffer->address < address && buffer->end > address
			&& (address - buffer->address) % stride == 0) {
			*row = (address - buffer->address) / stride;
			index = vgl_buffer_find(buffer->address, stride);
		}
	}
	return index;
}

/**
 * Send to an image the memory of the emulation.
 */
static void vgl_buffer_load(voodoo_state* v, int index, int first, int last)
{
	const struct vgl_buffer* buffer = &emu.buffer[index];
	int width = MIN(buffer->stride / 2, SIZE_MAX_X);
	struct vgl_job* job = vgl_job_open();
	UINT8* pixel;
	int x, y;

	last = MIN(last, (int)((v->fbi.mask + 1 - buffer->address) / buffer->stride));
	if (first >= last)
		return;

	pixel = vgl_command_data(VGL_LOAD, index, first, width * (last - first) * 4);
	((struct vgl_command*)job->command.data)[job->command.count - 1].count = last - first;
	vgl_job_need(1U << index);
	job->targets |= 1U << index;
	for (y = first; y < last; ++y) {
		const UINT16* source = (UINT16*)((UINT8*)v->fbi.ram + buffer->address + y * buffer->stride);
		for (x = 0; x < width; ++x, pixel += 4) {
			if (buffer->kind == IMAGE_RAW) {
				pixel[0] = source[x];
				pixel[1] = source[x] >> 8;
				pixel[2] = 0xff;
			} else {
				EXTRACT_565_TO_888(source[x], pixel[0], pixel[1], pixel[2]);
			}
			pixel[3] = 0xff;
		}
	}
}

/**
 * Register the rows used of a buffer, from top to rows excluded, as its height is
 * known only from its use.
 *
 * The rows before the first used must not be registered. With the origin at the bottom
 * of the screen, a game can draw a buffer smaller than the screen at the end of a bigger
 * one, that starts inside another buffer, like for the rifle of Silent Scope EX.
 */
static void vgl_buffer_extend(voodoo_state* v, int index, int top, int rows, int is_load)
{
	struct vgl_buffer* buffer = &emu.buffer[index];
	int first = (buffer->start - buffer->address) / buffer->stride;
	int last = (buffer->end - buffer->address) / buffer->stride;
	UINT32 start, end;
	UINT32 page;

	if (first == last)
		first = last = top;
	top = MIN(top, first);
	rows = MAX(rows, last);
	if (top == first && rows == last)
		return;
	start = buffer->address + top * buffer->stride;
	end = buffer->address + rows * buffer->stride;
	if (buffer->is_tracked) {
		vgl_buffer_overwrite(start, buffer->address + first * buffer->stride, index);
		vgl_buffer_overwrite(buffer->address + last * buffer->stride, end, index);
		for (page = start >> VOODOO_GL_PAGE_SHIFT; page <= (end - 1) >> VOODOO_GL_PAGE_SHIFT && page < VOODOO_GL_PAGES; ++page)
			voodoo_gl_drawn[page] |= 1U << index;
	}
	buffer->start = start;
	buffer->end = end;
	if (rows > buffer->height) {
		struct vgl_command* command = vgl_command_add(VGL_ROWS);
		buffer->height = (rows + 63) & ~63;
		/* the buffers of the screen start directly with their final size */
		if (buffer->stride > (unsigned)emu.width)
			buffer->height = MAX(buffer->height, emu.height);
		command->tmu = index;
		command->count = buffer->height;
	}
	if (is_load) {
		vgl_buffer_load(v, index, top, first);
		vgl_buffer_load(v, index, last, rows);
	}
}

/**
 * Start to use an image for a buffer, replacing the one not used for more time.
 */
static int vgl_buffer_add(UINT32 address, UINT32 stride, int kind, int is_tracked)
{
	struct vgl_command* command;
	struct vgl_buffer* buffer;
	int index = -1, i;

	for (i = 0; i < IMAGE_MAX; ++i) {
		/* the displayed images are read after all the commands */
		if (i == display.monitor[0].target || i == display.monitor[1].target)
			continue;
		if (!emu.buffer[i].stride) {
			index = i;
			break;
		}
		if (index < 0 || emu.buffer[i].used < emu.buffer[index].used)
			index = i;
	}
	buffer = &emu.buffer[index];
	if (buffer->stride)
		vgl_buffer_drop(index);
	buffer->address = buffer->start = buffer->end = address;
	buffer->stride = stride;
	buffer->kind = kind;
	buffer->is_tracked = is_tracked;
	buffer->height = 0;
	buffer->used = ++emu.used;

	command = vgl_command_add(VGL_IMAGE);
	command->tmu = index;
	command->page = kind;
	command->count = MIN(stride / 2, SIZE_MAX_X);
	vgl_job_open()->cleared |= 1U << index;
	return index;
}

/**
 * Get the image of a buffer to draw.
 */
static int vgl_buffer_get(voodoo_state* v, const UINT16* pointer, UINT32 stride, int top, int rows, int kind)
{
	UINT32 address = (UINT8*)pointer - (UINT8*)v->fbi.ram;
	int index = vgl_buffer_find(address, stride);

	if (index >= 0 && emu.buffer[index].kind != kind) {
		vgl_buffer_drop(index);
		index = -1;
	}
	if (index < 0)
		index = vgl_buffer_add(address, stride, kind, kind != IMAGE_DEPTH);
	/* the depth is always cleared before using it */
	vgl_buffer_extend(v, index, top, rows, kind == IMAGE_COLOR);
	return index;
}

/**
 * Select the images where to draw, after the clipping is known.
 */
static void vgl_state_target(voodoo_state* v, struct vgl_state* state, int target, int is_depth)
{
	UINT32 stride = MAX(v->fbi.rowpixels, 1) * 2;
	int top, rows;

	if (!emu.is_shared) {
		state->target = target;
		state->aux = DEPTH_INDEX;
		return;
	}
	rows = MAX(MIN(state->bottom, emu.height), 1);
	top = MIN(MAX(state->top, 0), rows - 1);
	state->target = vgl_buffer_get(v, v->fbi.rgb[target], stride, top, rows, IMAGE_COLOR);
	state->aux = is_depth && v->fbi.aux ? vgl_buffer_get(v, v->fbi.aux, stride, top, rows, IMAGE_DEPTH) : -1;
}

/**
 * Check if a triangle needs the depth.
 */
static int vgl_state_is_depth(const struct vgl_state* state)
{
	return FBZMODE_AUX_BUFFER_MASK(state->fbzmode)
		|| (FBZMODE_ENABLE_DEPTHBUF(state->fbzmode) && FBZMODE_DEPTH_FUNCTION(state->fbzmode) != 7);
}

/**
 * Copy inside the frame buffer memory, with 16 bits for pixel.
 *
 * Return 0 if no image is involved, and the copy must be done in the memory.
 */
int voodoo_gl_copy(voodoo_state* v, UINT32 source_address, UINT32 source_stride, int source_x, int source_y,
	UINT32 address, UINT32 stride, int x, int y, int width, int height)
{
	struct vgl_job* job;
	struct vgl_command* command;
	struct vgl_copy* copy;
	int source, target, kind;

	if (!source_stride || !stride)
		return 0;
	source = vgl_buffer_find(source_address, source_stride);
	target = vgl_buffer_find(address, stride);

	/* a depth prepared by the CPU is used only by a depth buffer */
	if (source >= 0 && emu.buffer[source].kind == IMAGE_RAW && (target < 0 || emu.buffer[target].kind != IMAGE_DEPTH)) {
		vgl_buffer_drop(source);
		source = -1;
	}
	if (source < 0 && target < 0)
		return 0;
	if (source < 0) {
		/* an image prepared by the CPU, usually copied again at each frame */
		source = vgl_buffer_add(source_address, source_stride, emu.buffer[target].kind == IMAGE_DEPTH ? IMAGE_RAW : IMAGE_COLOR, 1);
	}
	/* load more rows together, as they are usually copied one at a time */
	vgl_buffer_extend(v, source, source_y & ~63, (source_y + height + 63) & ~63, emu.buffer[source].kind != IMAGE_DEPTH);
	kind = emu.buffer[source].kind == IMAGE_COLOR ? IMAGE_COLOR : IMAGE_DEPTH;
	if (target >= 0 && emu.buffer[target].kind != kind) {
		vgl_buffer_drop(target);
		target = -1;
	}
	if (target < 0)
		target = vgl_buffer_add(address, stride, kind, 1);
	vgl_buffer_extend(v, target, y, y + height, 0);
	/* nothing to do if they are the same memory */
	if (source == target || !emu.buffer[source].stride)
		return 1;

	/* the games copy one row for each command, also inverting the order of the rows */
	job = vgl_job_open();
	if (job->command.count) {
		command = (struct vgl_command*)job->command.data + job->command.count - 1;
		if (command->type == VGL_COPY) {
			copy = (struct vgl_copy*)job->copy.data + command->first;
			if (copy->source == source && copy->target == target && copy->fbzmode == v->reg[fbzMode].u && copy->source_x == source_x && copy->x == x && copy->width == width
				&& copy->y + copy->height == y) {
				if (copy->height == 1 && height == 1 && copy->source_y - 1 == source_y)
					copy->step = -1;
				if ((copy->step < 0 && height == 1 && copy->source_y - copy->height == source_y)
					|| (copy->step > 0 && copy->source_y + copy->height == source_y)) {
					copy->height += height;
					return 1;
				}
			}
		}
	}
	command = vgl_command_add(VGL_COPY);
	command->first = job->copy.count;
	copy = vgl_array_add(&job->copy, sizeof(*copy), 1);
	copy->source = source;
	copy->target = target;
	copy->source_x = source_x;
	copy->source_y = source_y;
	copy->x = x;
	copy->y = y;
	copy->width = width;
	copy->height = height;
	copy->step = 1;
	copy->fbzmode = v->reg[fbzMode].u;
	vgl_job_need((1U << source) | (1U << target));
	job->targets |= 1U << target;
	return 1;
}

/**
 * Sample the registers. The unused fields are 0, to compare the states.
 */
static void vgl_state_get(voodoo_state* v, struct vgl_state* state)
{
	memset(state, 0, sizeof(*state));
	state->fbzcp = v->reg[fbzColorPath].u;
	state->fbzmode = v->reg[fbzMode].u;
	state->alphamode = v->reg[alphaMode].u;
	state->fogmode = FOGMODE_ENABLE_FOG(v->reg[fogMode].u) ? v->reg[fogMode].u : 0;
	state->const0 = v->reg[color0].u;
	state->const1 = v->reg[color1].u;
	if (FBZMODE_ENABLE_CHROMAKEY(state->fbzmode)) {
		state->chromakey = v->reg[chromaKey].u;
		state->chromarange = v->reg[chromaRange].u;
	}
	if (state->fogmode)
		state->fogcolor = v->reg[fogColor].u;
	state->zacolor = v->reg[zaColor].u;
	state->tmu[0].texmode = state->tmu[1].texmode = TEXMODE_NONE;
	state->tmu[0].image = state->tmu[1].image = -1;
	if (FBZMODE_ENABLE_CLIPPING(state->fbzmode)) {
		state->left = (v->reg[clipLeftRight].u >> 16) & 0x3ff;
		state->right = v->reg[clipLeftRight].u & 0x3ff;
		state->top = (voodoo_get_clip_rows(v) >> 16) & 0x3ff;
		state->bottom = voodoo_get_clip_rows(v) & 0x3ff;
	} else {
		state->right = SIZE_MAX_X;
		state->bottom = SIZE_MAX_Y;
	}
}

/**
 * Send what changed of the memory read by a texture. The other changes wait
 * for a texture that needs them, to not send again a page still to complete.
 */
static void vgl_pages_send(const tmu_state* t, unsigned tmu)
{
	int lod;

	for (lod = t->lodfirst; lod <= t->lodlast; ++lod) {
		UINT32 last, i;

		if (!((t->lodmask >> lod) & 1))
			continue;
		last = (t->lodoffset[lod] + t->lodsize[lod] - 1) >> VOODOO_GL_PAGE_SHIFT;
		for (i = t->lodoffset[lod] >> VOODOO_GL_PAGE_SHIFT; i <= last; ++i) {
			UINT32 page = i & (emu.pages[tmu] - 1);
			if (voodoo_gl_dirty[tmu][page]) {
				voodoo_gl_dirty[tmu][page] = 0;
				memcpy(vgl_command_data(VGL_PAGE, tmu, page, PAGE_SIZE), t->ram + page * PAGE_SIZE, PAGE_SIZE);
			}
		}
	}
}

static void vgl_tmu_get(voodoo_state* v, struct vgl_tmu* state, unsigned tmu, UINT32 texmode)
{
	tmu_state* t = &v->tmu[tmu];
	unsigned format;

	if (texmode == TEXMODE_NONE)
		return;

	/* the normalized mode doesn't keep the exact format, as the software rendering reads it with the lookup */
	texmode = (texmode & TEXMODE_EQUATION_MASK) | (t->reg[textureMode].u & ~TEXMODE_EQUATION_MASK);
	format = TEXMODE_FORMAT(texmode);

	state->image = -1;
	if (emu.is_shared && format >= 8) {
		int first = MIN(t->lodmin >> 8, 8);
		state->image = vgl_buffer_find(t->lodoffset[first], 2 * MAX((t->wmask + 1) >> first, 1));
		if (state->image >= 0 && emu.buffer[state->image].kind != IMAGE_COLOR)
			state->image = -1;
		if (state->image >= 0) {
			/* a texture always starts from the first row */
			vgl_buffer_extend(v, state->image, 0, 1, 1);
			vgl_job_need(1U << state->image);
		}
	}

	/* a clear flag means that there is nothing to send for any texture */
	if (v->gl_texture_dirty && state->image < 0)
		vgl_pages_send(t, emu.is_shared ? 0 : tmu);

	/* the tables change in place, or moving to another one */
	if ((format < 10 || format > 12) && (v->gl_lookup_dirty[tmu] || emu.lookup[tmu] != t->lookup)) {
		v->gl_lookup_dirty[tmu] = 0;
		emu.lookup[tmu] = t->lookup;
		if (memcmp(emu.lookup_data[tmu], t->lookup, sizeof(emu.lookup_data[tmu])) != 0) {
			memcpy(emu.lookup_data[tmu], t->lookup, sizeof(emu.lookup_data[tmu]));
			memcpy(vgl_command_data(VGL_LOOKUP, tmu, 0, sizeof(emu.lookup_data[tmu])), t->lookup, sizeof(emu.lookup_data[tmu]));
		}
	}

	state->texmode = texmode;
	memcpy(state->base, t->lodoffset, sizeof(state->base));
	state->lodmask = t->lodmask;
	state->lodmin = t->lodmin;
	state->lodmax = t->lodmax;
	state->lodbias = t->lodbias;
	state->width = t->wmask + 1;
	state->height = t->hmask + 1;
}

/**
 * Join the levels of a texture split between the two TMUs for the trilinear
 * filter, that OpenGL does with a single texture.
 */
static void vgl_trilinear_join(struct vgl_state* state)
{
	struct vgl_tmu* t0 = &state->tmu[0];
	struct vgl_tmu* t1 = &state->tmu[1];
	int i;

	if (t0->texmode == TEXMODE_NONE || t1->texmode == TEXMODE_NONE || !TEXMODE_TRILINEAR(t0->texmode) || TEXMODE_TC_MSELECT(t0->texmode) != 5
		|| (t0->lodmask ^ t1->lodmask) != 0x1ff || t0->width != t1->width || t0->height != t1->height
		|| TEXMODE_FORMAT(t0->texmode) != TEXMODE_FORMAT(t1->texmode))
		return;
	for (i = 0; i <= 8; ++i)
		if ((t1->lodmask >> i) & 1)
			t0->base[i] = t1->base[i];
	t0->lodmask = 0x1ff;
	t0->trilinear = 1;
	t0->texmode = (t0->texmode & ~TEXMODE_EQUATION_MASK) | TEXMODE_EQUATION_IDENTITY;
	memset(t1, 0, sizeof(*t1));
	t1->texmode = TEXMODE_NONE;
	t1->image = -1;
}

static void vgl_fog_send(voodoo_state* v)
{
	if (!v->gl_fog_dirty)
		return;
	v->gl_fog_dirty = 0;
	memcpy(vgl_command_data(VGL_FOG, 0, 0, 64), v->fbi.fogblend, 64);
}

void voodoo_gl_triangle(voodoo_state* v, int target, UINT32 texmode0, UINT32 texmode1)
{
	const double COLOR = 1.0 / (4096.0 * 255.0);
	const double FIXED = 1.0 / 4294967296.0;
	const fbi_state* f = &v->fbi;
	struct vgl_state state;
	struct vgl_command* command;
	struct vgl_vertex* vertex;
	double zsource, zscale;
	double x[3], y[3];
	int i;

	vgl_state_get(v, &state);
	vgl_state_target(v, &state, target, vgl_state_is_depth(&state));
	vgl_tmu_get(v, &state.tmu[0], 0, texmode0);
	vgl_tmu_get(v, &state.tmu[1], 1, texmode1);
	vgl_trilinear_join(&state);
	if (state.fogmode)
		vgl_fog_send(v);

	command = vgl_command_state(VGL_DRAW, &state, vgl_job_open()->vertex.count);
	command->count += 3;
	vertex = vgl_array_add(&vgl_job_open()->vertex, sizeof(*vertex), 3);

	x[0] = f->ax / 16.0;
	y[0] = f->ay / 16.0;
	x[1] = f->bx / 16.0;
	y[1] = f->by / 16.0;
	x[2] = f->cx / 16.0;
	y[2] = f->cy / 16.0;
	zsource = FBZMODE_WBUFFER_SELECT(state.fbzmode) && !FBZMODE_DEPTH_FLOAT_SELECT(state.fbzmode);
	zscale = FBZMODE_WBUFFER_SELECT(state.fbzmode) ? 1.0 / 268435456.0 : 1.0 / (4096.0 * 65535.0);

	/* the start values are for the center of the pixel of the vertex A */
	for (i = 0; i < 3; ++i, ++vertex) {
		double dx = x[i] - 0.5 - (f->ax >> 4);
		double dy = y[i] - 0.5 - (f->ay >> 4);

		vertex->x = x[i];
		vertex->y = FBZMODE_Y_ORIGIN(state.fbzmode) ? f->yorigin + 1 - y[i] : y[i];
		vertex->w = (f->startw + dx * f->dwdx + dy * f->dwdy) * FIXED;
		vertex->z = zsource ? vertex->w : (f->startz + dx * f->dzdx + dy * f->dzdy) * zscale;
		vertex->r = (f->startr + dx * f->drdx + dy * f->drdy) * COLOR;
		vertex->g = (f->startg + dx * f->dgdx + dy * f->dgdy) * COLOR;
		vertex->b = (f->startb + dx * f->dbdx + dy * f->dbdy) * COLOR;
		vertex->a = (f->starta + dx * f->dadx + dy * f->dady) * COLOR;
		vertex->s0 = vertex->t0 = vertex->s1 = vertex->t1 = 0;
		vertex->w0 = vertex->w1 = 1;
		if (state.tmu[0].texmode != TEXMODE_NONE) {
			const tmu_state* t = &v->tmu[0];
			vertex->s0 = (t->starts + dx * t->dsdx + dy * t->dsdy) * FIXED / state.tmu[0].width;
			vertex->t0 = (t->startt + dx * t->dtdx + dy * t->dtdy) * FIXED / state.tmu[0].height;
			if (TEXMODE_ENABLE_PERSPECTIVE(texmode0))
				vertex->w0 = (t->startw + dx * t->dwdx + dy * t->dwdy) * FIXED;
		}
		if (state.tmu[1].texmode != TEXMODE_NONE) {
			const tmu_state* t = &v->tmu[1];
			vertex->s1 = (t->starts + dx * t->dsdx + dy * t->dsdy) * FIXED / state.tmu[1].width;
			vertex->t1 = (t->startt + dx * t->dtdx + dy * t->dtdy) * FIXED / state.tmu[1].height;
			if (TEXMODE_ENABLE_PERSPECTIVE(texmode1))
				vertex->w1 = (t->startw + dx * t->dwdx + dy * t->dwdy) * FIXED;
		}
	}
}

void voodoo_gl_fastfill(voodoo_state* v, int target)
{
	struct vgl_job* job = vgl_job_open();
	struct vgl_state state;
	int width = job->width, height = job->height;

	vgl_state_get(v, &state);
	state.left = (v->reg[clipLeftRight].u >> 16) & 0x3ff;
	state.right = v->reg[clipLeftRight].u & 0x3ff;
	state.top = (v->reg[clipLowYHighY].u >> 16) & 0x3ff;
	state.bottom = v->reg[clipLowYHighY].u & 0x3ff;
	if (FBZMODE_Y_ORIGIN(state.fbzmode)) {
		int top = state.top;
		state.top = (int)v->fbi.yorigin + 1 - state.bottom;
		state.bottom = (int)v->fbi.yorigin + 1 - top;
	}
	if (state.left >= state.right || state.top >= state.bottom)
		return;
	vgl_state_target(v, &state, target, FBZMODE_AUX_BUFFER_MASK(state.fbzmode));
	if (emu.is_shared) {
		const struct vgl_buffer* buffer = &emu.buffer[state.target];
		width = MIN(buffer->stride / 2, (unsigned)width);
		height = (buffer->end - buffer->address) / buffer->stride;
	}
	if (state.left <= 0 && state.top <= 0 && state.right >= width && state.bottom >= height) {
		if (FBZMODE_RGB_BUFFER_MASK(state.fbzmode))
			job->cleared |= 1U << state.target;
		if (FBZMODE_AUX_BUFFER_MASK(state.fbzmode) && state.aux >= 0)
			job->cleared |= 1U << state.aux;
	}
	vgl_command_state(VGL_CLEAR, &state, 0);
}

void voodoo_gl_pixel(voodoo_state* v, int target, int x, int y, int present, rgb_t color, UINT16 depth)
{
	struct vgl_job* job = vgl_job_open();
	struct vgl_state state;
	struct vgl_command* command;
	struct vgl_pixel* pixel;

	if (x < 0 || y < 0 || x >= SIZE_MAX_X || y >= SIZE_MAX_Y || (!emu.is_shared && (x >= job->width || y >= job->height)))
		return;

	/* the registers don't change between most of the pixels */
	if (v->gl_pixel_state && job->command.count) {
		command = (struct vgl_command*)job->command.data + job->command.count - 1;
		if (command->type == VGL_PIXELS && v->gl_pixel_state == 1 + target + 4 * present)
			goto add;
	}

	if (!LFBMODE_ENABLE_PIXEL_PIPELINE(v->reg[lfbMode].u)) {
		memset(&state, 0, sizeof(state));
		state.raw = 1;
		state.right = emu.width;
		state.bottom = emu.height;
		state.fbzmode = v->reg[fbzMode].u;
	} else {
		vgl_state_get(v, &state);
		if (state.fogmode)
			vgl_fog_send(v);
	}
	vgl_state_target(v, &state, target, (present & PRESENT_DEPTH) || (!state.raw && vgl_state_is_depth(&state)));
	state.present = present;
	command = vgl_command_state(VGL_PIXELS, &state, job->pixel.count);
	v->gl_pixel_state = 1 + target + 4 * present;

add:
	++command->count;
	pixel = vgl_array_add(&job->pixel, sizeof(*pixel), 1);
	pixel->x = x;
	pixel->y = y;
	pixel->color = color;
	*(UINT16*)vgl_array_add(&job->depth, sizeof(UINT16), 1) = depth;
}

void voodoo_gl_swap(voodoo_state* v)
{
	vgl_job_close();
	v->gl_pixel_state = 0;
}

/**
 * Move the rendering to OpenGL, with the frame buffers drawn until now.
 */
void voodoo_gl_resume(voodoo_state* v)
{
	unsigned tmu;
	int i, x, y;

	v->gl_active = 1;
	++emu.resumes;
	vgl_job_close();
	vgl_job_reset(vgl_job_open());

	memset(voodoo_gl_dirty, 1, sizeof(voodoo_gl_dirty));
	v->gl_texture_dirty = 1;
	v->gl_fog_dirty = 1;
	for (tmu = 0; tmu < MAX_TMU; ++tmu)
		v->gl_lookup_dirty[tmu] = 1;
	v->gl_pixel_state = 0;

	/* the buffers of the shared memory are loaded when they are used */
	if (emu.is_shared) {
		memset(emu.buffer, 0, sizeof(emu.buffer));
		memset(voodoo_gl_drawn, 0, sizeof(voodoo_gl_drawn));
		return;
	}

	for (i = 0; i < TARGET_MAX; ++i) {
		struct vgl_state state = { 0 };

		if (!v->fbi.rgb[i])
			continue;
		state.target = i;
		state.aux = DEPTH_INDEX;
		state.raw = 1;
		state.right = SIZE_MAX_X;
		state.bottom = SIZE_MAX_Y;
		state.fbzmode = v->reg[fbzMode].u;
		state.present = PRESENT_RGB | (i == 0 && v->fbi.aux ? PRESENT_DEPTH : 0);
		for (y = 0; y < emu.height; ++y) {
			for (x = 0; x < MIN(emu.width, (int)v->fbi.rowpixels); ++x) {
				UINT32 offset = y * v->fbi.rowpixels + x;
				struct vgl_pixel* pixel;
				int r = 0, g = 0, b = 0;

				if (offset < v->fbi.rgbmax[i]) {
					EXTRACT_565_TO_888(v->fbi.rgb[i][offset], r, g, b);
				}
				++vgl_command_state(VGL_PIXELS, &state, vgl_job_open()->pixel.count)->count;
				pixel = vgl_array_add(&vgl_job_open()->pixel, sizeof(*pixel), 1);
				pixel->x = x;
				pixel->y = y;
				pixel->color = MAKE_RGB(r, g, b);
				*(UINT16*)vgl_array_add(&vgl_job_open()->depth, sizeof(UINT16), 1) = offset < v->fbi.auxmax ? v->fbi.aux[offset] : 0;
			}
		}
	}
	vgl_job_close();
}

void voodoo_gl_suspend(voodoo_state* v)
{
	emu.age = 0;
	if (v->gl_active) {
		v->gl_active = 0;
		++emu.suspends;
	}
}

/**
 * Check if the CLUT doesn't change the colors.
 */
static int vgl_clut_is_identity(const rgb_t* clut)
{
	int i;

	for (i = 0; i <= 32; ++i) {
		int value = MIN(i * 8, 255);
		if (abs((int)RGB_RED(clut[i]) - value) > 5 || abs((int)RGB_GREEN(clut[i]) - value) > 5 || abs((int)RGB_BLUE(clut[i]) - value) > 5)
			return 0;
	}
	return 1;
}

/**
 * Set the size of the images used from the next job.
 */
static void vgl_size_get(const voodoo_state* v)
{
	if (emu.is_shared) {
		emu.width = v->fbi.width;
		emu.height = v->fbi.height;
	} else {
		emu.width = MIN(MAX((int)v->fbi.width, Machine->visible_area.max_x + 1), SIZE_MAX_X);
		emu.height = MIN(MAX((int)v->fbi.height, Machine->visible_area.max_y + 1), SIZE_MAX_Y);
	}
}

int voodoo_gl_is_ready(voodoo_state* v)
{
	vgl_size_get(v);
	display.visible = 0;
	return ++emu.age >= (emu.is_shared ? SUSPEND_FRAMES_SHARED : SUSPEND_FRAMES);
}

/**
 * Convert the CLUT to the 33 entries of the Voodoo 1/2.
 */
static void vgl_clut_get(const voodoo_state* v, rgb_t* clut)
{
	int i;

	if (v->type <= VOODOO_2) {
		memcpy(clut, v->fbi.clut, 33 * sizeof(*clut));
	} else {
		UINT32 config = v->banshee.io[io_vidProcCfg];
		for (i = 0; i <= 32; ++i) {
			int value = MIN(i * 8, 255);
			clut[i] = (config & (1 << 11)) ? MAKE_RGB(value, value, value) : v->fbi.clut[((config >> 13) & 1) * 256 + value];
		}
	}
}

void voodoo_gl_publish(voodoo_state* v)
{
	/* used from the next job */
	vgl_size_get(v);

	/* show also what is drawn directly in the displayed buffer */
	if (v->front_drawn) {
		voodoo_gl_swap(v);
		v->front_drawn = 0;
	}
	job_published = job_tail;
}

void voodoo_gl_display(voodoo_state* v, const rectangle* area, const rectangle* position, int monitor, int flip)
{
	struct vgl_monitor* m = &display.monitor[monitor];
	rgb_t clut[33];
	int target = v->fbi.frontbuf;
	int row = 0;
	int i;

	if (emu.is_shared) {
		UINT32 stride = v->fbi.rowpixels * 2;
		unsigned count = vgl_job_open()->command.count;
		if (v->overlay_stride)
			stride = (v->banshee.io[io_vidProcCfg] & (1 << 25)) ? (v->overlay_stride & 0x7f) << 7 : v->overlay_stride;
		if (!stride) {
			/* the game has still to set the display */
			display.visible = 0;
			voodoo_gl_publish(v);
			return;
		}
		i = vgl_buffer_find_row((UINT8*)v->fbi.rgb[target] - (UINT8*)v->fbi.ram, stride, &row);
		if (row) {
			target = i;
			vgl_buffer_extend(v, target, row, row + area->max_y + 1, 1);
		} else
			target = vgl_buffer_get(v, v->fbi.rgb[target], stride, 0, area->max_y + 1, IMAGE_COLOR);
		/* an image not drawn is loaded now, and it must be published */
		if (vgl_job_open()->command.count != count)
			vgl_job_close();
	}
	voodoo_gl_publish(v);

	vgl_clut_get(v, clut);
	if (memcmp(emu.clut, clut, sizeof(emu.clut)) != 0 || !display.clut_version) {
		memcpy(emu.clut, clut, sizeof(emu.clut));
		memcpy(display.clut, clut, sizeof(display.clut));
		/* some of the Midway games write 0 to the last entry when they obviously mean FF */
		if (v->type <= VOODOO_2 && (display.clut[32] & 0xffffff) == 0 && (display.clut[31] & 0xffffff) != 0)
			display.clut[32] = 0x20ffffff;
		display.clut_identity = vgl_clut_is_identity(display.clut);
		++display.clut_version;
	}
	display.visible = v->type >= VOODOO_BANSHEE || !FBIINIT1_SOFTWARE_BLANK(v->reg[fbiInit1].u);
	m->target = target;
	m->x = position->min_x;
	m->y = position->min_y;
	m->width = position->max_x + 1 - position->min_x;
	m->height = position->max_y + 1 - position->min_y;
	m->source_x = area->min_x;
	m->source_y = area->min_y + row;
	m->source_width = area->max_x + 1 - area->min_x;
	m->source_height = area->max_y + 1 - area->min_y;
	m->flip = flip;
	display.width = display.height = 0;
	for (i = 0; i < MONITOR_MAX; ++i) {
		display.width = MAX(display.width, display.monitor[i].x + display.monitor[i].width);
		display.height = MAX(display.height, display.monitor[i].y + display.monitor[i].height);
	}
	display.update |= 1U << monitor;
}

static UINT32 vgl_color_swap(UINT32 color)
{
	return (color & 0xff00ff00) | ((color >> 16) & 0xff) | ((color & 0xff) << 16);
}

/**
 * Decode a level of a texture.
 */
static void vgl_texture_decode(unsigned tmu, const struct vgl_tmu* t, int level, int width, int height)
{
	unsigned format = TEXMODE_FORMAT(t->texmode);
	const UINT8* ram = gpu.ram[tmu];
	const UINT32* lookup = gpu.lookup[tmu];
	UINT32 mask = gpu.mask[tmu];
	int missing = !((t->lodmask >> level) & 1) && level < 8;
	UINT32 base = t->base[level + missing];
	int stride = MAX(width >> missing, 1);
	int x, y;

	for (y = 0; y < height; ++y) {
		/* a level not owned by the TMU is the next one enlarged */
		UINT32 line = base + (MIN(y >> missing, MAX(height >> missing, 1) - 1) * stride << (format >> 3));
		if (format < 8) {
			UINT32* out = gpu.decode + y * width;
			for (x = 0; x < width; ++x)
				out[x] = lookup[ram[(line + MIN(x >> missing, stride - 1)) & mask]];
		} else if (format >= 10 && format <= 12) {
			UINT16* out = (UINT16*)gpu.decode + y * width;
			for (x = 0; x < width; ++x) {
				UINT32 c = *(const UINT16*)(ram + ((line + 2 * MIN(x >> missing, stride - 1)) & mask & ~1));
				if (format == 11)
					c = (c << 1) | (c >> 15);
				else if (format == 12)
					c = (c << 4) | (c >> 12);
				out[x] = c;
			}
		} else {
			UINT32* out = gpu.decode + y * width;
			for (x = 0; x < width; ++x) {
				UINT32 c = *(const UINT16*)(ram + ((line + 2 * MIN(x >> missing, stride - 1)) & mask & ~1));
				out[x] = (lookup[c & 0xff] & 0xffffff) | ((c & 0xff00) << 16);
			}
		}
	}
}

static int vgl_texture_changed(unsigned tmu, const struct vgl_tmu* t, int first, int last, unsigned version)
{
	unsigned bank = gpu.is_shared ? 0 : tmu;
	int level;

	for (level = first; level <= MIN(last + 1, 8); ++level) {
		UINT32 size = MAX(t->width >> level, 1) * MAX(t->height >> level, 1) << (TEXMODE_FORMAT(t->texmode) >> 3);
		UINT32 end = (t->base[level] + size - 1) >> VOODOO_GL_PAGE_SHIFT;
		UINT32 i;

		if (!((t->lodmask >> level) & 1))
			continue;
		for (i = t->base[level] >> VOODOO_GL_PAGE_SHIFT; i <= end; ++i)
			if (gpu.page_version[bank][i & (gpu.mask[bank] >> VOODOO_GL_PAGE_SHIFT)] > version)
				return 1;
	}
	return 0;
}

static void vgl_texture_upload(struct vgl_texture* texture, unsigned tmu, const struct vgl_tmu* t, int first)
{
	static const struct {
		GLint internal;
		GLenum format, type;
		unsigned bytes;
	} formats[4] = {
		{ GL_RGB, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 2 },
		{ GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, 2 },
		{ GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, 2 },
		{ GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4 }
	};
	const struct osd_gl_api* gl = &gpu.api;
	unsigned format = TEXMODE_FORMAT(t->texmode);
	unsigned i = format >= 10 && format <= 12 ? format - 10 : 3;
	int level;

	gpu.texture_bytes -= texture->bytes;
	texture->bytes = 0;
	for (level = 0; level < texture->levels; ++level) {
		int width = MAX(t->width >> (first + level), 1);
		int height = MAX(t->height >> (first + level), 1);

		vgl_texture_decode(tmu, t, first + level, width, height);
		/* a new storage doesn't wait the GPU still using the previous one */
		gl->TexImage2D(GL_TEXTURE_2D, level, formats[i].internal, width, height, 0, formats[i].format, formats[i].type, gpu.decode);
		texture->bytes += width * height * formats[i].bytes;
	}
	gpu.texture_bytes += texture->bytes;
	++gpu.decoded;
	gpu.decoded_bytes += texture->bytes;
}

static void vgl_sampler_set(struct vgl_texture* texture, UINT32 texmode, int trilinear)
{
	const struct osd_gl_api* gl = &gpu.api;
	int sampler = (texmode & 6) | (TEXMODE_CLAMP_S(texmode) << 3) | (TEXMODE_CLAMP_T(texmode) << 4) | (trilinear << 5);
	GLint min;

	if (texture->sampler == sampler)
		return;
	texture->sampler = sampler;
	if (texture->levels > 1)
		min = trilinear ? (TEXMODE_MINIFICATION_FILTER(texmode) ? GL_LINEAR_MIPMAP_LINEAR : GL_NEAREST_MIPMAP_LINEAR)
			: TEXMODE_MINIFICATION_FILTER(texmode) ? GL_LINEAR_MIPMAP_NEAREST : GL_NEAREST_MIPMAP_NEAREST;
	else
		min = TEXMODE_MINIFICATION_FILTER(texmode) ? GL_LINEAR : GL_NEAREST;
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, TEXMODE_MAGNIFICATION_FILTER(texmode) ? GL_LINEAR : GL_NEAREST);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, TEXMODE_CLAMP_S(texmode) ? GL_CLAMP_TO_EDGE : GL_REPEAT);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, TEXMODE_CLAMP_T(texmode) ? GL_CLAMP_TO_EDGE : GL_REPEAT);
}

/**
 * Bind the texture of a TMU in the active texture unit.
 */
static void vgl_texture_bind(unsigned tmu, const struct vgl_tmu* t)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct vgl_texture_key key = { 0 };
	struct vgl_texture* texture;
	unsigned format = TEXMODE_FORMAT(t->texmode);
	int first = MIN(t->lodmin >> 8, 8);
	int last = MAX(first, MIN(t->lodmax >> 8, 8));
	UINT32 hash;
	int i;

	if (t->image >= 0) {
		GLint filter = TEXMODE_MAGNIFICATION_FILTER(t->texmode) ? GL_LINEAR : GL_NEAREST;
		gl->BindTexture(GL_TEXTURE_2D, gpu.image[t->image].texture);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
		return;
	}

	key.address = t->base[0];
	if (gpu.is_shared) {
		/* each level can have its own address */
		for (i = first; i <= last; ++i)
			key.address = key.address * 0x01000193 + t->base[i];
	}
	key.layout = tmu | (format << 4) | (t->lodmask << 8);
	key.size = t->width | (t->height << 16);
	key.levels = first | (last << 8);
	if (format < 10 || format > 12) {
		/* by content, as the games cycle between few palettes */
		key.lookup_low = gpu.lookup_hash[tmu];
		key.lookup_high = gpu.lookup_hash[tmu] >> 32;
	}
	hash = (key.address >> 3) * 0x9e3779b1U ^ (key.layout + key.levels * 77) * 0x85ebca77U ^ key.lookup_low * 0xc2b2ae3dU;
	hash = (hash ^ (hash >> 15)) % TEXTURE_HASH;

	for (texture = gpu.hash[hash]; texture; texture = texture->next)
		if (memcmp(&texture->key, &key, sizeof(key)) == 0)
			break;
	if (!texture) {
		texture = calloc(1, sizeof(*texture));
		if (!texture)
			fatalerror("Out of memory for the Voodoo textures\n");
		texture->key = key;
		texture->sampler = -1;
		texture->levels = last - first + 1;
		texture->next = gpu.hash[hash];
		gpu.hash[hash] = texture;
		++gpu.texture_count;
		gl->GenTextures(1, &texture->name);
		gl->BindTexture(GL_TEXTURE_2D, texture->name);
		gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, texture->levels - 1);
	} else {
		gl->BindTexture(GL_TEXTURE_2D, texture->name);
	}
	texture->used = gpu.job;
	if (!texture->decoded || (texture->decoded != gpu.version && vgl_texture_changed(tmu, t, first, last, texture->decoded)))
		vgl_texture_upload(texture, tmu, t, first);
	texture->decoded = gpu.version;
	vgl_sampler_set(texture, t->texmode, t->trilinear);
}

/**
 * Delete the textures not used recently, when they are too many.
 */
static void vgl_texture_evict(void)
{
	unsigned age, i;

	for (age = 256; (gpu.texture_bytes > TEXTURE_BYTES_MAX || gpu.texture_count > TEXTURE_COUNT_MAX) && age >= TEXTURE_AGE_MIN; age /= 4) {
		for (i = 0; i < TEXTURE_HASH; ++i) {
			struct vgl_texture** link = &gpu.hash[i];
			while (*link) {
				struct vgl_texture* texture = *link;
				if (gpu.job - texture->used < age) {
					link = &texture->next;
					continue;
				}
				*link = texture->next;
				gpu.api.DeleteTextures(1, &texture->name);
				gpu.texture_bytes -= texture->bytes;
				--gpu.texture_count;
				free(texture);
			}
		}
	}
}

static const char* const ATTRIBUTES[] = { "position", "color", "st0", "st1", "limit0", "limit1", 0 };

/*
 * The coordinates are already projected, and all the values are linear on
 * the screen. The perspective of the textures is computed for each pixel, as
 * each TMU can have its own W.
 *
 * The depth is W, that is linear too. The values up to depth.x are linear,
 * and the bigger ones use the remaining range, as the 2D layers can use values
 * much bigger than the 3D scene. With depth.x 0 the depth is Z.
 */
#define DEPTH_MAP \
	"float depth_map(float w) {\n" \
	"	return w <= depth.x ? 1.0 - 0.95 * (w / depth.x) : 0.05 * (depth.x / w);\n" \
	"}\n"

static const char VERTEX[] =
	"%s"
	"in vec4 position;\n"
	"in vec4 color;\n"
	"in vec3 st0;\n"
	"in vec3 st1;\n"
	"out vec4 shade;\n"
	"out vec3 uv0;\n"
	"out vec3 uv1;\n"
	"out vec2 zw;\n"
	"uniform vec2 scale;\n"
	"uniform vec4 depth;\n" /* linear range, bias, constant enabled, constant */
	DEPTH_MAP
	"void main() {\n"
	"	float d;\n"
	"	if (depth.z != 0.0) d = depth.w;\n"
	"	else if (depth.x == 0.0) d = clamp(position.z + depth.y, 0.0, 1.0);\n"
	"	else d = depth_map(max(position.z * depth.y, 0.0));\n"
	"	shade = color;\n"
	"	uv0 = st0;\n"
	"	uv1 = st1;\n"
	"	zw = position.zw;\n"
	"%s"
	"	gl_Position = vec4(position.xy * scale - 1.0, d * 2.0 - 1.0, 1.0);\n"
	"}\n";

static const char VERTEX_QUAD[] =
	"in vec4 position;\n"
	"out vec2 uv;\n"
	"uniform vec2 scale;\n"
	"uniform vec4 depth;\n"
	"void main() {\n"
	"	uv = position.zw;\n"
	"	gl_Position = vec4(position.xy * scale - 1.0, depth.w * 2.0 - 1.0, 1.0);\n"
	"}\n";

/* convert the 16 bits floating point depth to W, see the wfloat computation of the pixel pipeline */
static float vgl_wfloat(unsigned value)
{
	unsigned exponent = value >> 12;

	return ldexp(2.0 - (value & 0xfff) / 4096.0, -(int)exponent - 1);
}

static char* vgl_print(char* s, const char* format, ...)
{
	va_list arg;

	va_start(arg, format);
	s += vsprintf(s, format, arg);
	va_end(arg);
	return s;
}

static char* vgl_program_tmu(char* s, UINT32 texmode, int tmu, UINT32 pixels)
{
	static const char* const factor[8] = {
		"vec4(0.0)", "l", "vec4(texel.a)", "vec4(l.a)", "vec4(0.0)", "vec4(0.0)", "vec4(0.0)", "vec4(0.0)"
	};

	if (pixels & TEXTURE_IMAGE(tmu)) {
		/* the image can be bigger than the texture, so the wrapping is done here */
		s = vgl_print(s,
				"	{\n	vec2 p = uv%d.xy / uv%d.z;\n"
				"	p = vec2(%s, %s) * image%d.xy;\n"
				"	vec4 l = textureLod(tex%d, clamp(p, image%d.zw, image%d.xy - image%d.zw), 0.0);\n",
				tmu, tmu,
				pixels & TEXTURE_IMAGE_CLAMP_S(tmu) ? "clamp(p.x, 0.0, 1.0)" : "fract(p.x)",
				pixels & TEXTURE_IMAGE_CLAMP_T(tmu) ? "clamp(p.y, 0.0, 1.0)" : "fract(p.y)",
				tmu, tmu, tmu, tmu, tmu);
	} else if (pixels & TEXTURE_LIMIT)
		s = vgl_print(s, "	{\n	vec4 l = texture(tex%d, clamp(uv%d.xy / uv%d.z, range%d.xy, range%d.zw), bias.%c);\n", tmu, tmu, tmu, tmu, tmu, "xy"[tmu]);
	else
		s = vgl_print(s, "	{\n	vec4 l = textureProj(tex%d, uv%d, bias.%c);\n", tmu, tmu, "xy"[tmu]);
	if ((texmode & TEXMODE_EQUATION_MASK) == TEXMODE_EQUATION_IDENTITY)
		return vgl_print(s, "	texel = l;\n	}\n");
	s = vgl_print(s, "	vec4 r = vec4(%s, %s);\n",
			TEXMODE_TC_ZERO_OTHER(texmode) ? "vec3(0.0)" : "texel.rgb",
			TEXMODE_TCA_ZERO_OTHER(texmode) ? "0.0" : "texel.a");
	if (TEXMODE_TC_SUB_CLOCAL(texmode))
		s = vgl_print(s, "	r.rgb -= l.rgb;\n");
	if (TEXMODE_TCA_SUB_CLOCAL(texmode))
		s = vgl_print(s, "	r.a -= l.a;\n");
	s = vgl_print(s, "	r.rgb *= %s%s.rgb;\n", TEXMODE_TC_REVERSE_BLEND(texmode) ? "" : "1.0 - ", factor[TEXMODE_TC_MSELECT(texmode)]);
	s = vgl_print(s, "	r.a *= %s%s.a;\n", TEXMODE_TCA_REVERSE_BLEND(texmode) ? "" : "1.0 - ", factor[TEXMODE_TCA_MSELECT(texmode)]);
	if (TEXMODE_TC_ADD_ACLOCAL(texmode) == 1)
		s = vgl_print(s, "	r.rgb += l.rgb;\n");
	else if (TEXMODE_TC_ADD_ACLOCAL(texmode) == 2)
		s = vgl_print(s, "	r.rgb += l.a;\n");
	if (TEXMODE_TCA_ADD_ACLOCAL(texmode))
		s = vgl_print(s, "	r.a += l.a;\n");
	s = vgl_print(s, "	texel = clamp(r, 0.0, 1.0);\n");
	if (TEXMODE_TC_INVERT_OUTPUT(texmode))
		s = vgl_print(s, "	texel.rgb = 1.0 - texel.rgb;\n");
	if (TEXMODE_TCA_INVERT_OUTPUT(texmode))
		s = vgl_print(s, "	texel.a = 1.0 - texel.a;\n");
	return vgl_print(s, "	}\n");
}

/**
 * Discard the pixels with the tests on the color and on the alpha.
 */
static char* vgl_program_test(char* s, const struct vgl_program_key* key)
{
	static const char* const compare[8] = { "", "<", "==", "<=", ">", "!=", ">=", "" };
	unsigned function = ALPHAMODE_ALPHAFUNCTION(key->alphamode);

	if (FBZMODE_ENABLE_CHROMAKEY(key->fbzmode)) {
		if (!(key->pixels >> 16)) {
			s = vgl_print(s, "	if (all(lessThan(abs(c_other - chroma), vec3(1.5 / 255.0)))) discard;\n");
		} else {
			UINT32 range = key->pixels >> 16;
			s = vgl_print(s,
					"	bvec3 inside = notEqual(bvec3(all(greaterThan(vec2(c_other.r, chroma_high.r), vec2(chroma.r, c_other.r) - 0.002)),"
					" all(greaterThan(vec2(c_other.g, chroma_high.g), vec2(chroma.g, c_other.g) - 0.002)),"
					" all(greaterThan(vec2(c_other.b, chroma_high.b), vec2(chroma.b, c_other.b) - 0.002))), bvec3(%s, %s, %s));\n"
					"	if (%s(inside)) discard;\n",
					range & 4 ? "true" : "false", range & 2 ? "true" : "false", range & 1 ? "true" : "false", range & 8 ? "any" : "all");
		}
	}
	if (FBZMODE_ENABLE_ALPHA_MASK(key->fbzmode))
		s = vgl_print(s, "	if (mod(floor(a_other * 255.0 + 0.5), 2.0) < 0.5) discard;\n");
	if (ALPHAMODE_ALPHATEST(key->alphamode)) {
		if (function == 0)
			s = vgl_print(s, "	discard;\n");
		else if (function != 7)
			s = vgl_print(s, "	if (!(floor(a_other * 255.0 + 0.5) %s alpha_ref)) discard;\n", compare[function]);
	}
	return s;
}

static char* vgl_program_color(char* s, UINT32 cp)
{
	static const char* const factor[8] = {
		"vec4(0.0)", "c_local", "vec4(a_other)", "vec4(c_local.a)", "vec4(texel.a)", "texel", "vec4(0.0)", "vec4(0.0)"
	};
	static const char* const local[4] = { "shade_c.a", "color0.a", "clamp(zw.x, 0.0, 1.0)", "clamp(zw.y / 255.0, 0.0, 1.0)" };

	if (FBZCP_CC_LOCALSELECT_OVERRIDE(cp))
		s = vgl_print(s, "	vec4 c_local = vec4(texel.a < 0.5 ? shade_c.rgb : color0.rgb, %s);\n", local[FBZCP_CCA_LOCALSELECT(cp)]);
	else
		s = vgl_print(s, "	vec4 c_local = vec4(%s.rgb, %s);\n", FBZCP_CC_LOCALSELECT(cp) ? "color0" : "shade_c", local[FBZCP_CCA_LOCALSELECT(cp)]);
	s = vgl_print(s, "	vec4 c = vec4(%s, %s);\n",
			FBZCP_CC_ZERO_OTHER(cp) ? "vec3(0.0)" : "c_other", FBZCP_CCA_ZERO_OTHER(cp) ? "0.0" : "a_other");
	if (FBZCP_CC_SUB_CLOCAL(cp))
		s = vgl_print(s, "	c.rgb -= c_local.rgb;\n");
	if (FBZCP_CCA_SUB_CLOCAL(cp))
		s = vgl_print(s, "	c.a -= c_local.a;\n");
	s = vgl_print(s, "	c.rgb *= %s%s.rgb;\n", FBZCP_CC_REVERSE_BLEND(cp) ? "" : "1.0 - ", factor[FBZCP_CC_MSELECT(cp)]);
	s = vgl_print(s, "	c.a *= %s%s.a;\n", FBZCP_CCA_REVERSE_BLEND(cp) ? "" : "1.0 - ", factor[FBZCP_CCA_MSELECT(cp) == 5 ? 0 : FBZCP_CCA_MSELECT(cp)]);
	if (FBZCP_CC_ADD_ACLOCAL(cp) == 1)
		s = vgl_print(s, "	c.rgb += c_local.rgb;\n");
	else if (FBZCP_CC_ADD_ACLOCAL(cp) == 2)
		s = vgl_print(s, "	c.rgb += c_local.a;\n");
	if (FBZCP_CCA_ADD_ACLOCAL(cp))
		s = vgl_print(s, "	c.a += c_local.a;\n");
	s = vgl_print(s, "	c = clamp(c, 0.0, 1.0);\n");
	if (FBZCP_CC_INVERT_OUTPUT(cp))
		s = vgl_print(s, "	c.rgb = 1.0 - c.rgb;\n");
	if (FBZCP_CCA_INVERT_OUTPUT(cp))
		s = vgl_print(s, "	c.a = 1.0 - c.a;\n");
	return s;
}

static char* vgl_program_fog(char* s, UINT32 fogmode, int is_pixel)
{
	if (!FOGMODE_ENABLE_FOG(fogmode))
		return s;
	if (FOGMODE_FOG_CONSTANT(fogmode)) {
		s = vgl_print(s, "	vec3 fog = fogcolor;\n");
	} else {
		s = vgl_print(s, "	vec3 fog = %s%s;\n",
				FOGMODE_FOG_ADD(fogmode) ? "vec3(0.0)" : "fogcolor", FOGMODE_FOG_MULT(fogmode) ? "" : " - c.rgb");
		switch (FOGMODE_FOG_ZALPHA(fogmode)) {
		case 0 :
			if (is_pixel) {
				s = vgl_print(s, "	fog *= texture(tex2, vec2((wfloat / 1024.0 + 0.5) / 64.0, 0.5)).r;\n");
			} else {
				/* the same floating point format of the depth */
				s = vgl_print(s,
						"	float w = clamp(zw.y, 1.0 / 65536.0, 0.99999);\n"
						"	float e = floor(-log2(w));\n"
						"	fog *= texture(tex2, vec2((4.0 * (e + 2.0 - w * exp2(e + 1.0)) + 0.5) / 64.0, 0.5)).r;\n");
			}
			break;
		case 1 :
			s = vgl_print(s, "	fog *= %s;\n", is_pixel ? "color1.a" : "shade_c.a");
			break;
		case 2 :
			s = vgl_print(s, "	fog *= %s;\n", is_pixel ? "wfloat / 65535.0" : "clamp(zw.x, 0.0, 1.0)");
			break;
		case 3 :
			s = vgl_print(s, "	fog *= %s;\n", is_pixel ? "0.0" : "clamp(zw.y / 255.0, 0.0, 1.0)");
			break;
		}
	}
	return vgl_print(s, "	c.rgb = clamp(%sfog, 0.0, 1.0);\n", FOGMODE_FOG_MULT(fogmode) ? "" : "c.rgb + ");
}

static struct vgl_program* vgl_program_get(const struct vgl_program_key* key)
{
	static const char* const other[4] = { "shade_c", "texel", "color1", "vec4(0.0)" };
	const struct osd_gl_api* gl = &gpu.api;
	struct vgl_program** link;
	struct vgl_program* program;
	char source[8192];
	char vertex[2048];
	char* s = source;
	GLint sampler;
	int is_pixel = key->pixels & PIXELS_ENABLE;
	int is_limited = key->pixels & TEXTURE_LIMIT;
	unsigned i;

	for (link = &gpu.program; *link; link = &(*link)->next) {
		program = *link;
		if (memcmp(&program->key, key, sizeof(*key)) == 0) {
			/* keep first the last used */
			*link = program->next;
			program->next = gpu.program;
			gpu.program = program;
			return program;
		}
	}

	program = calloc(1, sizeof(*program));
	if (!program)
		fatalerror("Out of memory for the Voodoo programs\n");
	program->key = *key;
	program->next = gpu.program;
	gpu.program = program;
	++gpu.programs;

	if (is_limited)
		sprintf(vertex, VERTEX, "in vec4 limit0;\nin vec4 limit1;\nflat out vec4 range0;\nflat out vec4 range1;\n", "	range0 = limit0;\n	range1 = limit1;\n");
	else
		sprintf(vertex, VERTEX, "", "");
	if (is_limited)
		s = vgl_print(s, "flat in vec4 range0;\nflat in vec4 range1;\n");
	s = vgl_print(s,
			"%s"
			"out vec4 pixel;\n"
			"uniform sampler2D tex0;\n"
			"uniform sampler2D tex1;\n"
			"uniform sampler2D tex2;\n"
			"uniform vec4 color0;\n"
			"uniform vec4 color1;\n"
			"uniform vec3 chroma;\n"
			"uniform vec3 chroma_high;\n"
			"uniform vec3 fogcolor;\n"
			"uniform float alpha_ref;\n"
			"uniform vec4 bias;\n"
			"uniform vec4 image0;\n"
			"uniform vec4 image1;\n"
			"%s",
			is_pixel ? "in vec2 uv;\n" : "in vec4 shade;\nin vec3 uv0;\nin vec3 uv1;\nin vec2 zw;\n",
			is_pixel ? "uniform vec4 depth;\n" DEPTH_MAP : "");
	s = vgl_print(s, "void main() {\n");
	if (is_pixel) {
		s = vgl_print(s, "	vec4 c = texture(tex0, uv);\n");
		if (key->pixels & (PIXELS_MASK | PIXELS_DEPTH))
			s = vgl_print(s, "	vec3 aux = texture(tex1, uv).rgb;\n");
		if (key->pixels & PIXELS_MASK)
			s = vgl_print(s, "	if (aux.b < 0.5) discard;\n");
		if (key->pixels & PIXELS_DEPTH)
			s = vgl_print(s, "	float wfloat = floor(aux.r * 255.0 + 0.5) + floor(aux.g * 255.0 + 0.5) * 256.0;\n");
		else
			s = vgl_print(s, "	float wfloat = depth.y;\n");
		if (!(key->pixels & PIXELS_RAW)) {
			s = vgl_print(s, "	vec3 c_other = c.rgb;\n	float a_other = c.a;\n");
			s = vgl_program_test(s, key);
			s = vgl_program_fog(s, key->fogmode, 1);
		}
		if (key->pixels & PIXELS_DEPTH) {
			s = vgl_print(s,
					"	float e = floor(wfloat / 4096.0);\n"
					"	gl_FragDepth = wfloat >= 65535.0 ? 1.0 : depth.x == 0.0 ? wfloat / 65535.0"
					" : depth_map(exp2(-1.0 - e) * (2.0 - fract(wfloat / 4096.0)));\n");
		}
	} else {
		s = vgl_print(s, "	vec4 shade_c = clamp(shade, 0.0, 1.0);\n	vec4 texel = vec4(0.0);\n");
		if (key->tex1 != TEXMODE_NONE)
			s = vgl_program_tmu(s, key->tex1, 1, key->pixels);
		if (key->tex0 != TEXMODE_NONE)
			s = vgl_program_tmu(s, key->tex0, 0, key->pixels);
		s = vgl_print(s, "	vec3 c_other = %s.rgb;\n	float a_other = %s.a;\n",
				other[FBZCP_CC_RGBSELECT(key->fbzcp)], other[FBZCP_CC_ASELECT(key->fbzcp)]);
		s = vgl_program_test(s, key);
		s = vgl_program_color(s, key->fbzcp);
		s = vgl_program_fog(s, key->fogmode, 0);
	}
	s = vgl_print(s, "	pixel = c;\n}\n");

	program->name = osd_gl_program(gl, is_pixel ? VERTEX_QUAD : vertex, source, ATTRIBUTES);
	if (!program->name)
		logerror("voodoogl: program not compiled:\n%s\n", source);
	gl->UseProgram(program->name);
	for (i = 0; i < 3; ++i) {
		char name[8];
		sprintf(name, "tex%u", i);
		sampler = gl->GetUniformLocation(program->name, name);
		gl->Uniform1i(sampler, i);
	}
	program->scale = gl->GetUniformLocation(program->name, "scale");
	program->depth = gl->GetUniformLocation(program->name, "depth");
	program->const0 = gl->GetUniformLocation(program->name, "color0");
	program->const1 = gl->GetUniformLocation(program->name, "color1");
	program->chroma = gl->GetUniformLocation(program->name, "chroma");
	program->chroma_high = gl->GetUniformLocation(program->name, "chroma_high");
	program->fogcolor = gl->GetUniformLocation(program->name, "fogcolor");
	program->alpha_ref = gl->GetUniformLocation(program->name, "alpha_ref");
	program->bias = gl->GetUniformLocation(program->name, "bias");
	program->image[0] = gl->GetUniformLocation(program->name, "image0");
	program->image[1] = gl->GetUniformLocation(program->name, "image1");
	return program;
}

static GLuint vgl_image_create(int width, int height, GLint internal, GLenum format, GLint filter)
{
	const struct osd_gl_api* gl = &gpu.api;
	GLuint texture;

	gl->GenTextures(1, &texture);
	gl->BindTexture(GL_TEXTURE_2D, texture);
	gl->TexImage2D(GL_TEXTURE_2D, 0, internal, width, height, 0, format, GL_UNSIGNED_BYTE, 0);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
	return texture;
}

/**
 * Set the size of an image. The color is kept, and the depth is cleared.
 */
static void vgl_image_resize(int index, int width, int height)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct vgl_image* image = &gpu.image[index];
	struct vgl_image old = *image;
	int is_raw = image->kind == IMAGE_RAW;
	GLuint framebuffer;

	image->width = width;
	image->height = height;
	image->image_width = is_raw ? width : (int)(width * gpu.output_x + 0.5f);
	image->image_height = is_raw ? height : (int)(height * gpu.output_y + 0.5f);
	image->scale_x = image->image_width / (float)width;
	image->scale_y = image->image_height / (float)height;
	gpu.bound = gpu.bound_aux = -1;

	if (image->kind == IMAGE_DEPTH) {
		if (!image->depth)
			gl->GenRenderbuffers(1, &image->depth);
		gl->BindRenderbuffer(GL_RENDERBUFFER, image->depth);
		gl->RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, image->image_width, image->image_height);
		image->undefined = 1;
		return;
	}

	gl->ActiveTexture(GL_TEXTURE0);
	gl->GenFramebuffers(1, &framebuffer);
	image->texture = osd_gl_target_resize(gl, framebuffer, 0, 0, 0, image->image_width, image->image_height);
	image->framebuffer = framebuffer;
	image->attached = -1;
	gl->Disable(GL_SCISSOR_TEST);
	gl->ColorMask(1, 1, 1, 1);
	gl->ClearColor(0, 0, 0, 1);
	gl->Clear(GL_COLOR_BUFFER_BIT);
	if (old.texture) {
		gl->BindFramebuffer(GL_READ_FRAMEBUFFER, old.framebuffer);
		gl->BlitFramebuffer(0, 0, old.image_width, old.image_height, 0, 0,
			(int)(old.width * image->scale_x + 0.5f), (int)(old.height * image->scale_y + 0.5f), GL_COLOR_BUFFER_BIT,
			old.scale_x == image->scale_x && old.scale_y == image->scale_y ? GL_NEAREST : GL_LINEAR);
		gl->BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
		gl->DeleteFramebuffers(1, &old.framebuffer);
		gl->DeleteTextures(1, &old.texture);
	}
}

/**
 * Start a new use of an image, losing the content. The objects are kept if
 * the size will be the same.
 */
static void vgl_image_start(int index, int kind, int width)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct vgl_image* image = &gpu.image[index];

	if (image->texture && (image->kind != kind || image->width != width)) {
		gl->DeleteFramebuffers(1, &image->framebuffer);
		gl->DeleteTextures(1, &image->texture);
		image->texture = image->framebuffer = 0;
		image->height = 0;
		gpu.bound = gpu.bound_aux = -1;
	}
	if (image->kind != kind || image->width != width)
		image->height = 0;
	image->kind = kind;
	image->width = width;
	image->undefined = 1;
	image->clear_area = 0;
	image->depth_scale = 1;
}

static int vgl_is_scaled(void)
{
	return gpu.output_x != 1 || gpu.output_y != 1;
}

/**
 * Bind the images where to draw. The depth is attached to the framebuffer of the
 * color when it changes, as the same depth can be used with more colors.
 */
static void vgl_target_bind(int target, int aux)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct vgl_image* image = &gpu.image[target];
	struct vgl_image* depth = aux >= 0 ? &gpu.image[aux] : 0;

	/* the parts without a depth can't be drawn */
	if (depth && (depth->width < image->width || depth->height < image->height))
		vgl_image_resize(aux, image->width, MAX(image->height, depth->height));
	if (!depth && image->attached >= 0) {
		const struct vgl_image* attached = &gpu.image[image->attached];
		if (attached->kind == IMAGE_DEPTH && attached->width >= image->width && attached->height >= image->height)
			aux = image->attached;
	}
	if (gpu.bound == target && gpu.bound_aux == aux)
		return;
	if (gpu.bound != target) {
		gl->BindFramebuffer(GL_FRAMEBUFFER, image->framebuffer);
		gl->Viewport(0, 0, image->image_width, image->image_height);
	}
	gpu.bound = target;
	gpu.bound_aux = aux;
	if (image->attached != aux) {
		image->attached = aux;
		gl->FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, aux >= 0 ? gpu.image[aux].depth : 0);
	}
	if (depth && depth->undefined) {
		depth->undefined = 0;
		gl->Disable(GL_SCISSOR_TEST);
		gl->DepthMask(1);
		osd_gl_clear_depth(gl, 1);
		gl->Clear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	}
}

/**
 * Limit the drawing to a rectangle, with exclusive maximums.
 */
static void vgl_scissor_set(int left, int top, int right, int bottom)
{
	const struct vgl_image* image = &gpu.image[gpu.bound];
	int x = (int)(left * image->scale_x + 0.5f);
	int y = (int)(top * image->scale_y + 0.5f);

	gpu.api.Scissor(x, y, MAX((int)(right * image->scale_x + 0.5f) - x, 0), MAX((int)(bottom * image->scale_y + 0.5f) - y, 0));
}

/**
 * Follow the resolution of the output, keeping the images, and the size of the frame
 * buffers of the Voodoo 1/2, losing them.
 */
static void vgl_size_set(int width, int height)
{
	float scale_x, scale_y;
	int is_scale, i;

	osd_gl_output_scale(&scale_x, &scale_y);
	is_scale = scale_x != gpu.output_x || scale_y != gpu.output_y;
	gpu.output_x = scale_x;
	gpu.output_y = scale_y;
	if (is_scale)
		gpu.screen_valid = 0;
	if (gpu.is_shared) {
		if (is_scale)
			for (i = 0; i < IMAGE_MAX; ++i)
				if (gpu.image[i].height)
					vgl_image_resize(i, gpu.image[i].width, gpu.image[i].height);
		return;
	}
	if (!is_scale && gpu.width == width && gpu.height == height)
		return;
	for (i = 0; i <= DEPTH_INDEX; ++i) {
		if (gpu.width != width || gpu.height != height) {
			gpu.image[i].width = 0;
			vgl_image_start(i, i == DEPTH_INDEX ? IMAGE_DEPTH : IMAGE_COLOR, width);
		}
		vgl_image_resize(i, width, height);
	}
	gpu.width = width;
	gpu.height = height;
	gpu.screen_valid = 0;
}

/**
 * Get the limits of the texture coordinates of a triangle, to not read the texels next to
 * the ones used at the original resolution. With a scaled image the filter would mix them
 * at the borders, showing lines between the tiles of the 2D graphics. The other triangles
 * have no limits.
 */
static void vgl_limit_get(float* limit, const struct vgl_tmu* t, const struct vgl_vertex* v, int tmu)
{
	float s[3], c[3], left, top, right, bottom, half_s, half_t;
	int first = MIN(t->lodmin >> 8, 8);
	int i;

	limit[0] = limit[1] = -1e9;
	limit[2] = limit[3] = 1e9;
	if (t->texmode == TEXMODE_NONE)
		return;

	/* half of a rectangle parallel to the axes */
	if ((v[0].x != v[1].x && v[1].x != v[2].x && v[2].x != v[0].x) || (v[0].y != v[1].y && v[1].y != v[2].y && v[2].y != v[0].y))
		return;

	for (i = 0; i < 3; ++i) {
		float w = tmu ? v[i].w1 : v[i].w0;
		float w_first = tmu ? v[0].w1 : v[0].w0;
		if (fabsf(w - w_first) > fabsf(w_first) * 1e-4f || w == 0)
			return;
		s[i] = (tmu ? v[i].s1 : v[i].s0) / w;
		c[i] = (tmu ? v[i].t1 : v[i].t0) / w;
	}
	left = MIN(s[0], MIN(s[1], s[2]));
	right = MAX(s[0], MAX(s[1], s[2]));
	top = MIN(c[0], MIN(c[1], c[2]));
	bottom = MAX(c[0], MAX(c[1], c[2]));
	/* with less than a texel use the center */
	half_s = MIN(0.5f * (1 << first) / t->width, (right - left) / 2);
	half_t = MIN(0.5f * (1 << first) / t->height, (bottom - top) / 2);
	limit[0] = left + half_s;
	limit[1] = top + half_t;
	limit[2] = right - half_s;
	limit[3] = bottom - half_t;
}

static void vgl_limit_send(const struct vgl_job* job)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct vgl_state* states = job->state.data;
	const struct vgl_vertex* vertex = job->vertex.data;
	unsigned i, j, k;

	if (!vgl_is_scaled()) {
		gl->BindVertexArray(gpu.vertex_array);
		gl->DisableVertexAttribArray(4);
		gl->DisableVertexAttribArray(5);
		return;
	}

	gpu.limit.count = 0;
	vgl_array_add(&gpu.limit, 8 * sizeof(float), job->vertex.count);
	for (i = 0; i < job->command.count; ++i) {
		const struct vgl_command* c = (const struct vgl_command*)job->command.data + i;
		if (c->type != VGL_DRAW)
			continue;
		for (j = c->first; j < c->first + c->count; j += 3) {
			float* limit = (float*)gpu.limit.data + j * 8;
			for (k = 0; k < 2; ++k)
				vgl_limit_get(limit + k * 4, &states[c->state].tmu[k], vertex + j, k);
			memcpy(limit + 8, limit, 8 * sizeof(float));
			memcpy(limit + 16, limit, 8 * sizeof(float));
		}
	}
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.limit_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, job->vertex.count * 8 * sizeof(float), gpu.limit.data, GL_STREAM_DRAW);
	gl->BindVertexArray(gpu.vertex_array);
	gl->EnableVertexAttribArray(4);
	gl->EnableVertexAttribArray(5);
}

/**
 * Convert a 16 bits depth value.
 */
static float vgl_depth_get(UINT32 fbzmode, unsigned value, float scale)
{
	float w;

	if (value >= 0xffff)
		return 1;
	if (!FBZMODE_WBUFFER_SELECT(fbzmode))
		return value / 65535.0;
	w = vgl_wfloat(value);
	return w <= scale ? 1.0 - 0.95 * (w / scale) : 0.05 * (scale / w);
}

/**
 * Choose the biggest W with a linear depth, for the triangles up to the next
 * clear of the depth. The triangles parallel to the screen don't need it, and
 * the vertices next to the camera are excluded if they are too far from the
 * others for the depth precision.
 */
static void vgl_depth_scale_set(const struct vgl_job* job, unsigned index, int aux)
{
	const struct vgl_command* command = job->command.data;
	const struct vgl_state* states = job->state.data;
	const struct vgl_vertex* vertices = job->vertex.data;
	unsigned count[32] = { 0 };
	unsigned total = 0, sum = 0, i;
	int low, high;

	for (; index < job->command.count; ++index) {
		const struct vgl_command* c = &command[index];
		UINT32 fbzmode = states[c->state].fbzmode;

		if ((c->type != VGL_CLEAR && c->type != VGL_DRAW) || states[c->state].aux != aux)
			continue;
		if (c->type == VGL_CLEAR && FBZMODE_AUX_BUFFER_MASK(fbzmode))
			break;
		if (c->type != VGL_DRAW || !FBZMODE_WBUFFER_SELECT(fbzmode))
			continue;
		for (i = c->first; i < c->first + c->count; i += 3) {
			const struct vgl_vertex* v = &vertices[i];
			int j;
			if (v[0].z == v[1].z && v[0].z == v[2].z)
				continue;
			for (j = 0; j < 3; ++j) {
				int exponent;
				if (!(v[j].z > 0))
					continue;
				frexp(v[j].z, &exponent);
				++count[MAX(0, MIN(31, exponent + 24))];
				++total;
			}
		}
	}
	if (!total)
		return;
	for (low = 0; low < 31; ++low) {
		sum += count[low];
		if (sum > total / 50)
			break;
	}
	for (high = 31; high > low; --high)
		if (count[high])
			break;
	gpu.image[aux].depth_scale = ldexp(1, MIN(high, low + 12) - 24);
}

static void vgl_clear(const struct vgl_job* job, const struct vgl_command* command, const struct vgl_state* state)
{
	const struct osd_gl_api* gl = &gpu.api;
	int left = MAX(state->left, 0), top = MAX(state->top, 0);
	const struct vgl_image* image = &gpu.image[state->target];
	int right = MIN(state->right, image->width), bottom = MIN(state->bottom, image->height);
	GLbitfield mask = 0;

	if (left >= right || top >= bottom)
		return;
	vgl_target_bind(state->target, state->aux);
	if (left == 0 && top == 0 && right == image->width && bottom == image->height) {
		gl->Disable(GL_SCISSOR_TEST);
	} else {
		gl->Enable(GL_SCISSOR_TEST);
		vgl_scissor_set(left, top, right, bottom);
	}
	if (FBZMODE_RGB_BUFFER_MASK(state->fbzmode)) {
		mask |= GL_COLOR_BUFFER_BIT;
		gl->ColorMask(1, 1, 1, 1);
		gl->ClearColor(RGB_RED(state->const1) / 255.0f, RGB_GREEN(state->const1) / 255.0f, RGB_BLUE(state->const1) / 255.0f, 1);
	}
	if (FBZMODE_AUX_BUFFER_MASK(state->fbzmode) && state->aux >= 0) {
		struct vgl_image* depth = &gpu.image[state->aux];
		int area = (right - left) * (bottom - top);
		mask |= GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT;
		/* a clear of a part keeps the scale used by the rest of the buffer */
		if (!gpu.is_shared || area >= depth->clear_area) {
			depth->clear_area = area;
			vgl_depth_scale_set(job, command - (const struct vgl_command*)job->command.data + 1, state->aux);
		}
		gl->DepthMask(1);
		osd_gl_clear_depth(gl, vgl_depth_get(state->fbzmode, state->zacolor & 0xffff, depth->depth_scale));
	}
	if (mask)
		gl->Clear(mask);
}

/**
 * Set everything needed to draw with a state.
 */
static void vgl_state_set(const struct vgl_state* state, unsigned pixels)
{
	static const GLenum source[16] = {
		GL_ZERO, GL_SRC_ALPHA, GL_DST_COLOR, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_DST_COLOR, GL_ZERO,
		GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO
	};
	static const GLenum destination[16] = {
		GL_ZERO, GL_SRC_ALPHA, GL_SRC_COLOR, GL_ONE, GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE_MINUS_SRC_COLOR, GL_ZERO,
		GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_ZERO, GL_SRC_COLOR
	};
	const struct osd_gl_api* gl = &gpu.api;
	struct vgl_program_key key = { 0 };
	struct vgl_program* program;
	int left = MAX(state->left, 0), top = MAX(state->top, 0);
	const struct vgl_image* image = &gpu.image[state->target];
	int right = MIN(state->right, image->width), bottom = MIN(state->bottom, image->height);
	int color_mask, depth_mask, depth_function;
	float depth_scale = state->aux >= 0 ? gpu.image[state->aux].depth_scale : 1;
	float scale = FBZMODE_WBUFFER_SELECT(state->fbzmode) ? depth_scale : 0;
	unsigned i;
	float bias = 0, constant = 0;
	int is_constant = 0;

	key.pixels = pixels;
	key.tex0 = key.tex1 = TEXMODE_NONE;
	if (!state->raw) {
		key.fbzmode = state->fbzmode & ((1 << 1) | (1 << 13)); /* chroma key and alpha mask */
		key.alphamode = state->alphamode & 0xf; /* alpha test */
		key.fogmode = state->fogmode;
		if (CHROMARANGE_ENABLE(state->chromarange) && FBZMODE_ENABLE_CHROMAKEY(state->fbzmode))
			key.pixels |= (0x10 | (CHROMARANGE_UNION_MODE(state->chromarange) ? 8 : 0)
				| (CHROMARANGE_RED_EXCLUSIVE(state->chromarange) ? 4 : 0)
				| (CHROMARANGE_GREEN_EXCLUSIVE(state->chromarange) ? 2 : 0)
				| (CHROMARANGE_BLUE_EXCLUSIVE(state->chromarange) ? 1 : 0)) << 16;
		if (!(pixels & PIXELS_ENABLE)) {
			key.fbzcp = state->fbzcp & 0x07ffffff;
			if (state->tmu[0].texmode != TEXMODE_NONE)
				key.tex0 = state->tmu[0].texmode & TEXMODE_EQUATION_MASK;
			if (state->tmu[1].texmode != TEXMODE_NONE)
				key.tex1 = state->tmu[1].texmode & TEXMODE_EQUATION_MASK;
			if (vgl_is_scaled() && (key.tex0 != TEXMODE_NONE || key.tex1 != TEXMODE_NONE))
				key.pixels |= TEXTURE_LIMIT;
			for (i = 0; i < MAX_TMU; ++i)
				if (state->tmu[i].texmode != TEXMODE_NONE && state->tmu[i].image >= 0)
					key.pixels |= TEXTURE_IMAGE(i)
						| (TEXMODE_CLAMP_S(state->tmu[i].texmode) ? TEXTURE_IMAGE_CLAMP_S(i) : 0)
						| (TEXMODE_CLAMP_T(state->tmu[i].texmode) ? TEXTURE_IMAGE_CLAMP_T(i) : 0);
		}
	}
	program = vgl_program_get(&key);
	gl->UseProgram(program->name);

	if (state->raw) {
		color_mask = state->present & PRESENT_RGB;
		depth_mask = state->present & PRESENT_DEPTH;
		depth_function = 7;
		gl->Disable(GL_BLEND);
	} else {
		color_mask = FBZMODE_RGB_BUFFER_MASK(state->fbzmode);
		depth_mask = FBZMODE_AUX_BUFFER_MASK(state->fbzmode) && !FBZMODE_ENABLE_ALPHA_PLANES(state->fbzmode);
		depth_function = FBZMODE_ENABLE_DEPTHBUF(state->fbzmode) ? FBZMODE_DEPTH_FUNCTION(state->fbzmode) : 7;
		if (ALPHAMODE_ALPHABLEND(state->alphamode)) {
			gl->Enable(GL_BLEND);
			gl->BlendFunc(source[ALPHAMODE_SRCRGBBLEND(state->alphamode)], destination[ALPHAMODE_DSTRGBBLEND(state->alphamode)]);
		} else {
			gl->Disable(GL_BLEND);
		}
		if (FBZMODE_DEPTH_SOURCE_COMPARE(state->fbzmode)) {
			is_constant = 1;
			constant = vgl_depth_get(state->fbzmode, state->zacolor & 0xffff, depth_scale);
		} else if (FBZMODE_ENABLE_DEPTH_BIAS(state->fbzmode)) {
			bias = (INT16)state->zacolor;
		}
	}
	/* the alpha of the frame buffer must stay 1, as without the alpha planes */
	gl->ColorMask(color_mask != 0, color_mask != 0, color_mask != 0, 0);
	if (depth_function == 7 && !depth_mask) {
		gl->Disable(GL_DEPTH_TEST);
	} else {
		gl->Enable(GL_DEPTH_TEST);
		gl->DepthFunc(GL_NEVER + depth_function);
		gl->DepthMask(depth_mask != 0);
	}
	gl->Enable(GL_SCISSOR_TEST);
	vgl_scissor_set(left, top, right, bottom);

	gl->Uniform2f(program->scale, 2.0f / image->width, 2.0f / image->height);
	if (pixels & PIXELS_ENABLE) {
		/* a constant depth when not written with the pixels */
		gl->Uniform4f(program->depth, scale, state->zacolor & 0xffff, 1, vgl_depth_get(state->fbzmode, state->zacolor & 0xffff, depth_scale));
	} else {
		/* the bias is added to a logarithm of W */
		gl->Uniform4f(program->depth, scale, scale ? pow(2, -bias / 4096) : bias / 65535, is_constant, constant);
	}
	if (program->const0 >= 0)
		gl->Uniform4f(program->const0, RGB_RED(state->const0) / 255.0f, RGB_GREEN(state->const0) / 255.0f, RGB_BLUE(state->const0) / 255.0f, RGB_ALPHA(state->const0) / 255.0f);
	if (program->const1 >= 0)
		gl->Uniform4f(program->const1, RGB_RED(state->const1) / 255.0f, RGB_GREEN(state->const1) / 255.0f, RGB_BLUE(state->const1) / 255.0f, RGB_ALPHA(state->const1) / 255.0f);
	if (program->chroma >= 0)
		gl->Uniform3f(program->chroma, RGB_RED(state->chromakey) / 255.0f, RGB_GREEN(state->chromakey) / 255.0f, RGB_BLUE(state->chromakey) / 255.0f);
	if (program->chroma_high >= 0)
		gl->Uniform3f(program->chroma_high, RGB_RED(state->chromarange) / 255.0f, RGB_GREEN(state->chromarange) / 255.0f, RGB_BLUE(state->chromarange) / 255.0f);
	if (program->fogcolor >= 0)
		gl->Uniform3f(program->fogcolor, RGB_RED(state->fogcolor) / 255.0f, RGB_GREEN(state->fogcolor) / 255.0f, RGB_BLUE(state->fogcolor) / 255.0f);
	if (program->alpha_ref >= 0)
		gl->Uniform1f(program->alpha_ref, ALPHAMODE_ALPHAREF(state->alphamode));

	if (state->fogmode) {
		gl->ActiveTexture(GL_TEXTURE0 + 2);
		gl->BindTexture(GL_TEXTURE_2D, gpu.fog);
	}
	if (!(pixels & PIXELS_ENABLE)) {
		/* the hardware truncates the level instead of rounding it */
		if (program->bias >= 0)
			gl->Uniform4f(program->bias, state->tmu[0].lodbias / 256.0f - (state->tmu[0].trilinear ? 0 : 0.5f), state->tmu[1].lodbias / 256.0f - 0.5f, 0, 0);
		for (i = 0; i < MAX_TMU; ++i) {
			if (program->image[i] >= 0) {
				const struct vgl_tmu* t = &state->tmu[i];
				const struct vgl_image* texture = &gpu.image[t->image];
				int first = MIN(t->lodmin >> 8, 8);
				gl->Uniform4f(program->image[i], MAX(t->width >> first, 1) / (float)texture->width, MAX(t->height >> first, 1) / (float)texture->height,
					0.5f / texture->image_width, 0.5f / texture->image_height);
			}
		}
		if (state->tmu[1].texmode != TEXMODE_NONE) {
			gl->ActiveTexture(GL_TEXTURE0 + 1);
			vgl_texture_bind(1, &state->tmu[1]);
		}
		if (state->tmu[0].texmode != TEXMODE_NONE) {
			gl->ActiveTexture(GL_TEXTURE0);
			vgl_texture_bind(0, &state->tmu[0]);
		}
	}
}

static void vgl_quad(float x, float y, float width, float height, float u0, float v0, float u1, float v1)
{
	const struct osd_gl_api* gl = &gpu.api;
	float quad[4][4] = {
		{ x, y, u0, v0 }, { x + width, y, u1, v0 }, { x, y + height, u0, v1 }, { x + width, y + height, u1, v1 }
	};

	gl->BindVertexArray(gpu.quad_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.quad_buffer);
	gl->BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STREAM_DRAW);
	gl->DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

/**
 * Draw the pixels written by the CPU, as a texture with their rectangle.
 */
static void vgl_pixels(const struct vgl_job* job, const struct vgl_command* command, const struct vgl_state* state)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct vgl_pixel* pixel = (const struct vgl_pixel*)job->pixel.data + command->first;
	const UINT16* depth = (const UINT16*)job->depth.data + command->first;
	unsigned flags = PIXELS_ENABLE;
	const struct vgl_image* image = &gpu.image[state->target];
	int left = image->width, top = image->height, right = 0, bottom = 0;
	int width, height, y;
	unsigned i, written = 0;

	for (i = 0; i < command->count; ++i) {
		left = MIN(left, pixel[i].x);
		right = MAX(right, pixel[i].x + 1);
		top = MIN(top, pixel[i].y);
		bottom = MAX(bottom, pixel[i].y + 1);
	}
	right = MIN(right, image->width);
	bottom = MIN(bottom, image->height);
	width = right - left;
	height = bottom - top;
	if (width <= 0 || height <= 0)
		return;

	for (y = 0; y < height; ++y)
		memset(gpu.aux + y * width, 0, width * sizeof(gpu.aux[0]));
	for (i = 0; i < command->count; ++i) {
		int x = pixel[i].x - left;
		y = pixel[i].y - top;
		if (x >= width || y >= height)
			continue;
		written += !gpu.aux[y * width + x];
		gpu.color[y * width + x] = vgl_color_swap(pixel[i].color);
		gpu.aux[y * width + x] = 0xff0000 | depth[i];
	}
	gpu.pixels += written;

	if (state->raw)
		flags |= PIXELS_RAW;
	if (state->present & PRESENT_DEPTH)
		flags |= PIXELS_DEPTH;
	if (written != (unsigned)width * height)
		flags |= PIXELS_MASK;

	vgl_target_bind(state->target, state->aux);
	vgl_state_set(state, flags);
	if (flags & (PIXELS_DEPTH | PIXELS_MASK)) {
		gl->ActiveTexture(GL_TEXTURE0 + 1);
		gl->BindTexture(GL_TEXTURE_2D, gpu.pixel_aux);
		gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, gpu.aux);
	}
	gl->ActiveTexture(GL_TEXTURE0);
	gl->BindTexture(GL_TEXTURE_2D, gpu.pixel_color);
	/* the new storage doesn't wait the GPU still using the previous one */
	gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, gpu.color);
	vgl_quad(left, top, width, height, 0, 0, 1, 1);
	++gpu.draws;
}

/**
 * Store in an image the rows prepared by the CPU.
 */
static void vgl_load(const struct vgl_command* command, const void* data)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct vgl_image* image = &gpu.image[command->tmu];

	gl->ActiveTexture(GL_TEXTURE0);
	if (image->kind == IMAGE_RAW) {
		gl->BindTexture(GL_TEXTURE_2D, image->texture);
		gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, command->page, image->width, command->count, GL_RGBA, GL_UNSIGNED_BYTE, data);
		return;
	}
	gl->BindTexture(GL_TEXTURE_2D, gpu.pixel_color);
	gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image->width, command->count, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
	gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.pixel_framebuffer);
	gl->FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu.pixel_color, 0);
	gl->BindFramebuffer(GL_DRAW_FRAMEBUFFER, image->framebuffer);
	gl->Disable(GL_SCISSOR_TEST);
	gl->ColorMask(1, 1, 1, 1);
	gl->BlitFramebuffer(0, 0, image->width, command->count, 0, (int)(command->page * image->scale_y + 0.5f),
		image->image_width, (int)((command->page + command->count) * image->scale_y + 0.5f), GL_COLOR_BUFFER_BIT, GL_NEAREST);
	gpu.bound = gpu.bound_aux = -1;
}

/**
 * Copy a rectangle between two images.
 */
static void vgl_copy(const struct vgl_job* job, const struct vgl_command* command)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct vgl_copy* c = (const struct vgl_copy*)job->copy.data + command->first;
	const struct vgl_image* source = &gpu.image[c->source];
	const struct vgl_image* target = &gpu.image[c->target];
	int y0 = c->step > 0 ? c->source_y : c->source_y + 1;
	int y1 = y0 + c->step * c->height;
	int is_whole, color;

	if (source->kind == IMAGE_COLOR) {
		gl->BindFramebuffer(GL_READ_FRAMEBUFFER, source->framebuffer);
		gl->BindFramebuffer(GL_DRAW_FRAMEBUFFER, target->framebuffer);
		gl->Disable(GL_SCISSOR_TEST);
		gl->ColorMask(1, 1, 1, 1);
		gl->BlitFramebuffer((int)(c->source_x * source->scale_x + 0.5f), (int)(y0 * source->scale_y + 0.5f),
			(int)((c->source_x + c->width) * source->scale_x + 0.5f), (int)(y1 * source->scale_y + 0.5f),
			(int)(c->x * target->scale_x + 0.5f), (int)(c->y * target->scale_y + 0.5f),
			(int)((c->x + c->width) * target->scale_x + 0.5f), (int)((c->y + c->height) * target->scale_y + 0.5f),
			GL_COLOR_BUFFER_BIT, GL_NEAREST);
		gpu.bound = gpu.bound_aux = -1;
		++gpu.draws;
		return;
	}

	/* the framebuffers to copy the depth need also a color of the same size, that doesn't change */
	for (color = 0; color < IMAGE_MAX; ++color)
		if (gpu.image[color].kind == IMAGE_COLOR && gpu.image[color].texture && gpu.image[color].width == target->width && gpu.image[color].height >= target->height)
			break;
	if (color == IMAGE_MAX)
		return;
	is_whole = c->width * c->height >= target->clear_area;

	if (source->kind == IMAGE_DEPTH) {
		if (is_whole) {
			gpu.image[c->target].clear_area = c->width * c->height;
			gpu.image[c->target].depth_scale = source->depth_scale;
		}
		/* clear the parts never written */
		vgl_target_bind(color, c->target);
		vgl_target_bind(color, c->source);
		gl->BindFramebuffer(GL_DRAW_FRAMEBUFFER, gpu.pixel_framebuffer);
		gl->FramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, gpu.image[color].texture, 0);
		gl->FramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, target->depth);
		gl->Disable(GL_SCISSOR_TEST);
		gl->DepthMask(1);
		gl->BlitFramebuffer((int)(c->source_x * source->scale_x + 0.5f), (int)(y0 * source->scale_y + 0.5f),
			(int)((c->source_x + c->width) * source->scale_x + 0.5f), (int)(y1 * source->scale_y + 0.5f),
			(int)(c->x * target->scale_x + 0.5f), (int)(c->y * target->scale_y + 0.5f),
			(int)((c->x + c->width) * target->scale_x + 0.5f), (int)((c->y + c->height) * target->scale_y + 0.5f),
			GL_DEPTH_BUFFER_BIT, GL_NEAREST);
		gl->FramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
		gpu.bound = gpu.bound_aux = -1;
	} else {
		struct vgl_state state;

		memset(&state, 0, sizeof(state));
		state.target = color;
		state.aux = c->target;
		state.raw = 1;
		state.present = PRESENT_DEPTH;
		state.fbzmode = c->fbzmode;
		state.right = target->width;
		state.bottom = target->height;
		if (is_whole) {
			gpu.image[c->target].clear_area = c->width * c->height;
			vgl_depth_scale_set(job, command - (const struct vgl_command*)job->command.data + 1, c->target);
		}
		vgl_target_bind(color, c->target);
		vgl_state_set(&state, PIXELS_ENABLE | PIXELS_RAW | PIXELS_DEPTH);
		gl->ActiveTexture(GL_TEXTURE0 + 1);
		gl->BindTexture(GL_TEXTURE_2D, source->texture);
		gl->ActiveTexture(GL_TEXTURE0);
		gl->BindTexture(GL_TEXTURE_2D, source->texture);
		vgl_quad(c->x, c->y, c->width, c->height, c->source_x / (float)source->width, y0 / (float)source->height,
			(c->source_x + c->width) / (float)source->width, y1 / (float)source->height);
	}
	++gpu.draws;
}

static void vgl_job_run(const struct vgl_job* job, int visible)
{
	const struct osd_gl_api* gl = &gpu.api;
	const struct vgl_state* states = job->state.data;
	unsigned i, j, current = 0xffffffff;

	++gpu.job;
	vgl_size_set(job->width, job->height);
	if (visible) {
		if (job->vertex.count) {
			gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
			gl->BufferData(GL_ARRAY_BUFFER, job->vertex.count * sizeof(struct vgl_vertex), job->vertex.data, GL_STREAM_DRAW);
			vgl_limit_send(job);
		}
		/* the shared buffers keep the scale of the last clear, also done before the swap */
		if (!gpu.is_shared && !(job->cleared & (1U << DEPTH_INDEX)))
			vgl_depth_scale_set(job, 0, DEPTH_INDEX);
		++gpu.drawn;
	} else {
		++gpu.replaced;
	}

	for (i = 0; i < job->command.count; ++i) {
		const struct vgl_command* c = (const struct vgl_command*)job->command.data + i;
		const UINT8* data = (const UINT8*)job->data.data + c->first;

		switch (c->type) {
		case VGL_PAGE :
			memcpy(gpu.ram[c->tmu] + c->page * PAGE_SIZE, data, PAGE_SIZE);
			gpu.page_version[c->tmu][c->page] = ++gpu.version;
			++gpu.pages;
			current = 0xffffffff;
			break;
		case VGL_LOOKUP : {
			UINT64 hash = U64(0xcbf29ce484222325);
			for (j = 0; j < 256; ++j) {
				UINT32 color;
				memcpy(&color, data + j * 4, 4);
				gpu.lookup[c->tmu][j] = vgl_color_swap(color);
				hash = (hash ^ color) * U64(0x9e3779b97f4a7c15) + (hash >> 29);
			}
			gpu.lookup_hash[c->tmu] = hash;
			current = 0xffffffff;
			break;
		}
		case VGL_FOG :
			gl->ActiveTexture(GL_TEXTURE0 + 2);
			gl->BindTexture(GL_TEXTURE_2D, gpu.fog);
			gl->TexImage2D(GL_TEXTURE_2D, 0, GL_R8, 64, 1, 0, GL_RED, GL_UNSIGNED_BYTE, data);
			break;
		case VGL_IMAGE :
			vgl_image_start(c->tmu, c->page, c->count);
			gpu.displayed &= ~(1U << c->tmu);
			current = 0xffffffff;
			break;
		case VGL_ROWS :
			if ((int)c->count > gpu.image[c->tmu].height)
				vgl_image_resize(c->tmu, gpu.image[c->tmu].width, c->count);
			current = 0xffffffff;
			break;
		case VGL_LOAD :
			if (visible)
				vgl_load(c, data);
			current = 0xffffffff;
			break;
		case VGL_COPY :
			if (visible)
				vgl_copy(job, c);
			current = 0xffffffff;
			break;
		case VGL_CLEAR :
			if (visible)
				vgl_clear(job, c, &states[c->state]);
			current = 0xffffffff;
			break;
		case VGL_PIXELS :
			if (visible)
				vgl_pixels(job, c, &states[c->state]);
			current = 0xffffffff;
			break;
		case VGL_DRAW :
			if (!visible)
				break;
			vgl_target_bind(states[c->state].target, states[c->state].aux);
			if (current != c->state) {
				current = c->state;
				vgl_state_set(&states[c->state], 0);
			}
			gl->BindVertexArray(gpu.vertex_array);
			gl->DrawArrays(GL_TRIANGLES, c->first, c->count);
			gpu.triangles += c->count / 3;
			++gpu.draws;
			break;
		}
	}
	gpu.screen_valid = 0;
}

/**
 * Mask of the images displayed now.
 */
static unsigned vgl_screen_mask(void)
{
	unsigned mask = 0, i;

	for (i = 0; i < MONITOR_MAX; ++i)
		if (display.monitor[i].width)
			mask |= 1U << display.monitor[i].target;

	return mask;
}

/**
 * Check if a job can be lost, with the frames skipped or late, because the following ones
 * draw again from the start all its images without using them.
 *
 * With more buffers the game draws them in turn, and the last job draws only one of them.
 * With the frames skipped the others are lost too if they are not displayed now, assuming
 * that a game that clears a buffer does it also the next time. It's not always true, so
 * it's not done for the games that only swap more times in a frame, like calspeed. The
 * buffers never displayed are excluded, because they can be textures, drawn only once. The
 * last job is always drawn, as it can be the next one to display.
 */
static int vgl_job_is_replaced(unsigned index, unsigned screens)
{
	const struct vgl_job* job = &jobs[index % JOB_MAX];
	unsigned targets = job->targets;

	if (index + 1 == job_published)
		return !targets;
	for (++index; index != job_published && targets; ++index) {
		const struct vgl_job* next = &jobs[index % JOB_MAX];
		if (next->needed & targets)
			return 0;
		targets &= ~next->cleared;
	}

	if (!gpu.skipped)
		return !targets;
	return !(targets & ~(job->cleared & gpu.displayed & ~screens));
}

/**
 * Draw the monitors with the CLUT applied. The ones not updated keep their image,
 * as their buffer can be already used for the next frame.
 */
static void vgl_screen_draw(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	int width = (int)(display.width * gpu.output_x + 0.5f);
	int height = (int)(display.height * gpu.output_y + 0.5f);
	unsigned update = display.update;
	unsigned i;

	display.update = 0;
	if (gpu.screen_clut != display.clut_version || gpu.screen_width != width || gpu.screen_height != height) {
		gpu.screen_valid = 0;
		update = (1 << MONITOR_MAX) - 1;
	}
	if (gpu.screen_width != width || gpu.screen_height != height) {
		if (gpu.screen)
			gl->DeleteTextures(1, &gpu.screen);
		gpu.screen = osd_gl_target_resize(gl, gpu.screen_framebuffer, 0, 0, 0, width, height);
		/* the monitors may not cover all the screen */
		gl->Disable(GL_SCISSOR_TEST);
		gl->ColorMask(1, 1, 1, 1);
		gl->ClearColor(0, 0, 0, 1);
		gl->Clear(GL_COLOR_BUFFER_BIT);
		gpu.screen_width = width;
		gpu.screen_height = height;
	}
	gpu.screen_clut = display.clut_version;

	for (i = 0; i < MONITOR_MAX; ++i) {
		const struct vgl_monitor* m = &display.monitor[i];
		const struct vgl_image* image = &gpu.image[m->target];
		float u0, v0, u1, v1;

		if (!m->width || !((update >> i) & 1) || !image->texture || (((gpu.screen_valid >> i) & 1) && gpu.screen_target[i] == m->target))
			continue;
		gpu.screen_valid |= 1U << i;
		gpu.screen_target[i] = m->target;

		gl->ActiveTexture(GL_TEXTURE0 + 1);
		gl->BindTexture(GL_TEXTURE_2D, gpu.clut);
		if (gpu.clut_version != display.clut_version) {
			UINT32 clut[33];
			int j;
			gpu.clut_version = display.clut_version;
			for (j = 0; j < 33; ++j)
				clut[j] = vgl_color_swap(display.clut[j]);
			gl->TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 33, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, clut);
		}
		gl->ActiveTexture(GL_TEXTURE0);
		gl->BindTexture(GL_TEXTURE_2D, image->texture);
		gl->BindFramebuffer(GL_FRAMEBUFFER, gpu.screen_framebuffer);
		gl->Viewport(0, 0, width, height);
		gl->Disable(GL_SCISSOR_TEST);
		gl->Disable(GL_DEPTH_TEST);
		gl->Disable(GL_BLEND);
		gl->ColorMask(1, 1, 1, 1);
		gl->UseProgram(gpu.screen_program);
		u0 = (m->source_x + (m->flip ? m->source_width : 0)) / (float)image->width;
		u1 = (m->source_x + (m->flip ? 0 : m->source_width)) / (float)image->width;
		v0 = (m->source_y + (m->flip ? m->source_height : 0)) / (float)image->height;
		v1 = (m->source_y + (m->flip ? 0 : m->source_height)) / (float)image->height;
		vgl_quad(2.0f * m->x / display.width - 1, 2.0f * m->y / display.height - 1,
			2.0f * m->width / display.width, 2.0f * m->height / display.height, u0, v0, u1, v1);
	}
}

static void vgl_frame(struct osd_gl_image* image)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned head = job_head;
	unsigned screens = vgl_screen_mask();

	gpu.bound = gpu.bound_aux = -1;
	if (head != job_published) {
		gl->Disable(GL_DITHER);
		gl->Disable(GL_CULL_FACE);
		gl->PixelStorei(GL_UNPACK_ALIGNMENT, 1);
	}
	for (; head != job_published; ++head) {
		vgl_job_run(&jobs[head % JOB_MAX], !vgl_job_is_replaced(head, screens));
		/* now the emulation can reuse the job */
		__atomic_store_n(&job_head, head + 1, __ATOMIC_RELEASE);
	}
	vgl_texture_evict();
	gpu.displayed |= screens;
	gpu.skipped = 0;

	memset(image, 0, sizeof(*image));
	if (display.visible && gpu.image[display.monitor[0].target].texture) {
		const struct vgl_monitor* m = &display.monitor[0];
		const struct vgl_image* source = &gpu.image[m->target];
		if (display.clut_identity && !display.monitor[1].width) {
			int source_width = MIN(m->source_width, source->width - m->source_x);
			int source_height = MIN(m->source_height, source->height - m->source_y);
			image->texture = source->texture;
			image->x = m->x;
			image->y = m->y;
			image->width = m->width * source_width / m->source_width;
			image->height = m->height * source_height / m->source_height;
			image->u0 = m->source_x / (float)source->width;
			image->v0 = m->source_y / (float)source->height;
			image->u1 = (m->source_x + source_width) / (float)source->width;
			image->v1 = (m->source_y + source_height) / (float)source->height;
		} else {
			vgl_screen_draw();
			image->texture = gpu.screen;
			image->width = display.width;
			image->height = display.height;
			image->u1 = image->v1 = 1;
		}
	}

	/* the state expected by the OSD */
	gl->PixelStorei(GL_UNPACK_ALIGNMENT, 4);
	gl->ActiveTexture(GL_TEXTURE0);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_BLEND);
	gl->ColorMask(1, 1, 1, 1);
}

/**
 * Create the objects in a new context. The copy of the texture memory is still
 * valid, and the textures are decoded again from it.
 */
static int vgl_create(const struct osd_gl_api* api)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;

	gpu.api = *api;
	for (i = 0; i < TEXTURE_HASH; ++i) {
		while (gpu.hash[i]) {
			struct vgl_texture* texture = gpu.hash[i];
			gpu.hash[i] = texture->next;
			free(texture);
		}
	}
	while (gpu.program) {
		struct vgl_program* program = gpu.program;
		gpu.program = program->next;
		free(program);
	}
	gpu.texture_bytes = gpu.texture_count = 0;
	gpu.width = gpu.height = 0;
	gpu.output_x = gpu.output_y = 0;
	for (i = 0; i < IMAGE_MAX; ++i) {
		struct vgl_image* image = &gpu.image[i];
		int kind = image->kind, width = image->width, height = image->height;
		memset(image, 0, sizeof(*image));
		image->attached = -1;
		/* the emulation doesn't declare again the size of the shared buffers */
		if (gpu.is_shared) {
			vgl_image_start(i, kind, width);
			image->height = height;
		}
	}
	gpu.screen = 0;
	gpu.screen_width = gpu.screen_height = 0;
	gpu.screen_valid = 0;
	gpu.clut_version = 0;
	gl->GenFramebuffers(1, &gpu.screen_framebuffer);
	gl->GenFramebuffers(1, &gpu.pixel_framebuffer);

	gl->ActiveTexture(GL_TEXTURE0);
	gpu.fog = vgl_image_create(64, 1, GL_R8, GL_RED, GL_LINEAR);
	gpu.clut = vgl_image_create(33, 1, GL_RGBA8, GL_RGBA, GL_LINEAR);
	gpu.pixel_color = vgl_image_create(1, 1, GL_RGBA8, GL_RGBA, GL_NEAREST);
	gpu.pixel_aux = vgl_image_create(1, 1, GL_RGBA8, GL_RGBA, GL_NEAREST);

	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->BindVertexArray(gpu.vertex_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	for (i = 0; i < 4; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 4, GL_FLOAT, 0, sizeof(struct vgl_vertex), (const void*)offsetof(struct vgl_vertex, x));
	gl->VertexAttribPointer(1, 4, GL_FLOAT, 0, sizeof(struct vgl_vertex), (const void*)offsetof(struct vgl_vertex, r));
	gl->VertexAttribPointer(2, 3, GL_FLOAT, 0, sizeof(struct vgl_vertex), (const void*)offsetof(struct vgl_vertex, s0));
	gl->VertexAttribPointer(3, 3, GL_FLOAT, 0, sizeof(struct vgl_vertex), (const void*)offsetof(struct vgl_vertex, s1));
	gl->GenBuffers(1, &gpu.limit_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.limit_buffer);
	gl->VertexAttribPointer(4, 4, GL_FLOAT, 0, 8 * sizeof(float), 0);
	gl->VertexAttribPointer(5, 4, GL_FLOAT, 0, 8 * sizeof(float), (const void*)(4 * sizeof(float)));

	gl->GenVertexArrays(1, &gpu.quad_array);
	gl->GenBuffers(1, &gpu.quad_buffer);
	gl->BindVertexArray(gpu.quad_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.quad_buffer);
	gl->EnableVertexAttribArray(0);
	gl->VertexAttribPointer(0, 4, GL_FLOAT, 0, 0, 0);

	gpu.screen_program = osd_gl_program(gl,
			"in vec4 position;\n"
			"out vec2 uv;\n"
			"void main() {\n"
			"	uv = position.zw;\n"
			"	gl_Position = vec4(position.xy, 0.0, 1.0);\n"
			"}\n",
			"in vec2 uv;\n"
			"out vec4 pixel;\n"
			"uniform sampler2D tex0;\n"
			"uniform sampler2D tex1;\n"
			"void main() {\n"
			"	vec3 c = (texture(tex0, uv).rgb * 31.875 + 0.5) / 33.0;\n"
			"	pixel = vec4(texture(tex1, vec2(c.r, 0.5)).r, texture(tex1, vec2(c.g, 0.5)).g, texture(tex1, vec2(c.b, 0.5)).b, 1.0);\n"
			"}\n", ATTRIBUTES);
	if (!gpu.screen_program)
		return -1;
	gl->UseProgram(gpu.screen_program);
	gl->Uniform1i(gl->GetUniformLocation(gpu.screen_program, "tex0"), 0);
	gl->Uniform1i(gl->GetUniformLocation(gpu.screen_program, "tex1"), 1);
	return 0;
}

static void vgl_skip(void)
{
	gpu.skipped = 1;
}

static const struct osd_gl_renderer vgl_renderer = {
	vgl_create,
	vgl_frame,
	0,
	vgl_skip
};

static void voodoo_gl_stop(void)
{
	unsigned i;

	osd_game_bitmap_wait();
	osd_gl_renderer_set(0);
	logerror("voodoogl: jobs %u, drawn %u, replaced %u, joined %u, software to OpenGL %u, OpenGL to software %u\n",
		emu.jobs, gpu.drawn, gpu.replaced, emu.joined, emu.resumes, emu.suspends);
	logerror("voodoogl: triangles %u, draws %u, programs %u, pixels %u, decoded textures %u of %.1f MB, updated pages %u, cached textures %u of %.1f MB\n",
		gpu.triangles, gpu.draws, gpu.programs, gpu.pixels, gpu.decoded, gpu.decoded_bytes / 1048576, gpu.pages, gpu.texture_count, gpu.texture_bytes / 1048576.0);
	for (i = 0; i < JOB_MAX; ++i) {
		free(jobs[i].command.data);
		free(jobs[i].state.data);
		free(jobs[i].vertex.data);
		free(jobs[i].pixel.data);
		free(jobs[i].depth.data);
		free(jobs[i].data.data);
		free(jobs[i].copy.data);
	}
	memset(jobs, 0, sizeof(jobs));
	free(gpu.limit.data);
	memset(&gpu.limit, 0, sizeof(gpu.limit));
	if (gpu.ram[1] != gpu.ram[0])
		free(gpu.ram[1]);
	free(gpu.ram[0]);
	gpu.ram[0] = gpu.ram[1] = 0;
}

void voodoo_gl_start(voodoo_state* v, UINT32 tmem0, UINT32 tmem1)
{
	int i;

	v->gl_present = 1;
	memset(&emu, 0, sizeof(emu));
	emu.is_shared = v->type >= VOODOO_BANSHEE;
	emu.pages[0] = tmem0 >> VOODOO_GL_PAGE_SHIFT;
	emu.pages[1] = tmem1 >> VOODOO_GL_PAGE_SHIFT;
	emu.width = 640;
	emu.height = 480;
	memset(&display, 0, sizeof(display));
	for (i = 0; i < MONITOR_MAX; ++i)
		display.monitor[i].target = emu.is_shared ? -1 : 0;
	job_head = job_tail = job_published = 0;
	vgl_job_reset(vgl_job_open());
	gpu.is_shared = emu.is_shared;
	memset(gpu.image, 0, sizeof(gpu.image));
	gpu.displayed = 0;
	gpu.skipped = 0;
	gpu.mask[0] = tmem0 - 1;
	gpu.mask[1] = (emu.is_shared ? tmem0 : tmem1) - 1;
	gpu.ram[0] = calloc(1, tmem0);
	gpu.ram[1] = emu.is_shared ? gpu.ram[0] : calloc(1, MAX(tmem1, PAGE_SIZE));
	if (!gpu.ram[0] || !gpu.ram[1])
		fatalerror("Out of memory for the Voodoo textures\n");
	gpu.version = 1;
	gpu.drawn = gpu.replaced = gpu.triangles = gpu.draws = gpu.decoded = gpu.pages = gpu.pixels = gpu.programs = 0;
	gpu.decoded_bytes = 0;
	add_exit_callback(voodoo_gl_stop);
	osd_gl_renderer_set(&vgl_renderer);

	/* some games never write the CLUT, start with the linear one of the software rendering */
	if (v->type <= VOODOO_2)
		for (i = 0; i <= 32; ++i)
			v->fbi.clut[i] = MAKE_RGB(MIN(i * 8, 255), MIN(i * 8, 255), MIN(i * 8, 255));
}

