// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * PowerVR2 OpenGL renderer
 *
 * The emulation thread queues a job for each render, with the geometry
 * received by the Tile Accelerator, and a copy of the pages of the texture
 * RAM and of the palette changed after the previous job. The graphic thread
 * applies the changes to its own copy of the texture RAM, and draws. The
 * emulation never waits, and the two threads never share the same memory.
 *
 * The images have the resolution of the output. They stay in the GPU, and
 * they are never read back in the framebuffer RAM. The screens drawn by the
 * CPU are displayed from it.
 */

/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * It favors the speed over the accuracy. The strips are drawn in the order
 * of submission, or sorted by powervr2.c if the driver requires it, without
 * the sorting of the translucent pixels, and always comparing the depth, as
 * in the software renderer. The depth is always written, except by the not
 * opaque pixels of the sorted strips. Only the opaque strips are grouped
 * by state, to reduce the number of draws, because the depth comparison
 * makes their order irrelevant. The modifier volumes, the fog, the bump
 * mapping and the mipmaps are not emulated, and the few pixels written by
 * the CPU over a rendered image are not displayed.
 */

#include <math.h>
#include "driver.h"
#include "osdepend.h"
#include "osdgl.h"
#include "powervr2gl.h"

#define GL_RGB 0x1907
#define GL_RGBA4 0x8056
#define GL_RGB5_A1 0x8057
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_UNPACK_ALIGNMENT 0x0CF5

#define PAGE_SIZE (1 << PVR_TEXTURE_PAGE_SHIFT)
#define PVR_WIDTH 640
#define PVR_HEIGHT 480
#define JOB_MAX 32 /* power of two, enough for the longest frameskip */
#define SCREEN_MAX 4
#define TARGET_MAX 8
#define TEXTURE_HASH 1024
#define TEXTURE_BYTES_MAX (96 * 1024 * 1024)
#define TEXTURE_COUNT_MAX 4096
#define TEXTURE_AGE_MIN 4 /* renders before evicting a texture */
#define DRAW_MAX 65536
#define DRAW_HASH 1024
#define INDEX_MAX (3 * PVR_VERTEX_MAX)

struct pvr_job {
	receiveddata* data; /* 0 if a following render replaces it */
	struct pvr_gl_target target;
	unsigned page_count;
	unsigned page_max;
	UINT16 page[PVR_TEXTURE_PAGES];
	UINT8* page_data;
	int palette_changed;
	UINT32 palette[PVR_PALETTE_SIZE];
};

UINT8 pvr_gl_dirty[PVR_TEXTURE_PAGES];

/* state of the emulation thread */
static struct {
	const UINT8* texture_ram;
	const UINT32* palette_ram;
	UINT32 mask;
	int palette_dirty;
	unsigned reclaimed; /* first job with the geometry not released yet */
	struct {
		UINT32 base, pitch;
		UINT32 written; /* bytes written by the CPU after the render */
		int valid;
		unsigned used;
	} screen[SCREEN_MAX];
	unsigned screen_clock;
	/* statistics */
	unsigned renders, replaced, dropped, waits;
} emu;

/*
 * Queue of the jobs. The indexes only increase. The emulation thread owns
 * the jobs from published to tail, and it can still change them. The graphic
 * thread owns the ones from head to published, that changes only when it is
 * idle, in VIDEO_UPDATE after osd_game_bitmap_wait().
 */
static struct pvr_job jobs[JOB_MAX];
static unsigned job_tail;
static unsigned job_published;
static unsigned job_head;

/* published with the jobs */
static struct {
	struct pvr_gl_view view;
	int visible;
	int reset; /* forget all the images */
} display;

struct pvr_texture_key {
	UINT32 address, vqbase, layout, stride;
	UINT32 palette_low, palette_high;
};

struct pvr_texture {
	struct pvr_texture_key key;
	struct pvr_texture* next;
	GLuint name;
	UINT32 first, last; /* pages of the texels */
	unsigned bytes;
	unsigned decoded; /* last render that decoded it */
	unsigned checked; /* last render that used it */
	int sampler; /* sampler already set, -1 for none */
};

struct pvr_target {
	GLuint texture, framebuffer;
	UINT32 base, pitch;
	int is_texture;
	int valid;
	unsigned used; /* last render */
};

/* drawing state of consecutive strips */
struct pvr_draw {
	int program, sampler;
	int blend; /* source and destination, -1 to disable */
	int depth_write; /* all the pixels write the depth */
	int depth_opaque; /* only the opaque pixels write the depth, in a separate pass */
	struct pvr_texture* texture;
	struct pvr_target* target; /* rendered texture, used instead of texture */
	float scale_u, scale_v, offset_v;
	int left, top, right, bottom;
	unsigned first, count; /* indices */
	unsigned head, tail; /* segments of the draw */
};

/* consecutive indices of a draw */
struct pvr_segment {
	unsigned first, count;
	unsigned next;
};

struct pvr_program {
	GLuint name;
	GLint depth, map, alpha_ref;
	unsigned frame; /* last render that set the uniforms */
	float map_scale_u, map_scale_v, map_offset_v;
};

/* variants of the fragment program */
#define PROGRAM_SHADING 3 /* as in the TSP instruction */
#define PROGRAM_UNTEXTURED 4
#define PROGRAM_OFFSET 8
#define PROGRAM_IGNORE_ALPHA 16
#define PROGRAM_TEST_ZERO 32 /* discard the fully transparent pixels */
#define PROGRAM_TEST_REF 64 /* discard the pixels under the reference */
#define PROGRAM_LIMIT 128 /* keep the coordinates inside the texels of the strip */
#define PROGRAM_TEST_OPAQUE 256 /* discard the pixels not opaque */
#define PROGRAM_MAX 512

/* state of the graphic thread */
static struct {
	struct osd_gl_api api;
	UINT8 vram[PVR_VRAM_MAX_MASK + 1];
	unsigned page_version[PVR_TEXTURE_PAGES]; /* render that changed it */
	UINT32 mask;
	UINT32 palette[4][PVR_PALETTE_SIZE]; /* colors of each format in the layout of the textures */
	UINT64 palette_hash[PVR_PALETTE_SIZE / 16];
	unsigned render; /* counter of the renders, never 0 */
	struct pvr_texture* hash[TEXTURE_HASH];
	unsigned texture_bytes;
	unsigned texture_count;
	struct pvr_target target[TARGET_MAX];
	GLuint depth;
	GLuint vertex_array, vertex_buffer, index_buffer;
	struct pvr_program program[PROGRAM_MAX];
	struct pvr_draw draw[DRAW_MAX];
	unsigned draw_count;
	unsigned draw_barrier; /* first draw that can still be extended */
	unsigned draw_hash[DRAW_HASH]; /* last opaque draw of each state */
	struct pvr_segment segment[DRAW_MAX];
	unsigned segment_count;
	UINT32 index[2 * INDEX_MAX]; /* followed by the ones of the draws with more segments */
	unsigned index_count;
	UINT32 pixels[1024 * 1024];
	int width, height; /* size of the images */
	float limit[PVR_VERTEX_MAX][4]; /* limits of the texture coordinates, only with scaled images */
	GLuint limit_buffer;
	/* statistics */
	unsigned rendered, replaced, decoded, draws, pages;
	double decoded_bytes;
} gpu;

void pvr_gl_reclaim(void)
{
	unsigned head = __atomic_load_n(&job_head, __ATOMIC_ACQUIRE);

	for (; emu.reclaimed != head; ++emu.reclaimed) {
		struct pvr_job* job = &jobs[emu.reclaimed % JOB_MAX];
		if (job->data)
			--job->data->busy;
		job->data = 0;
	}
}

static void pvr_gl_job_drop(struct pvr_job* job)
{
	if (job->data) {
		--job->data->busy;
		job->data = 0;
	}
}

void pvr_gl_flush(void)
{
	unsigned i;

	++emu.waits;
	osd_game_bitmap_wait();
	pvr_gl_reclaim();
	/*
	 * The graphic thread is idle. The jobs still there are the not published
	 * ones, and the ones of a frame that was not drawn. Keep them in the queue
	 * for their changes of the texture RAM.
	 * This loses also the renders to texture, but outside a reset it happens
	 * only with all the geometry buffers queued. They are enough, as a render
	 * takes at least 10 ms, no more than 4 consecutive frames are skipped, and
	 * the replaced screens release their buffer.
	 */
	for (i = emu.reclaimed; i != job_tail; ++i)
		pvr_gl_job_drop(&jobs[i % JOB_MAX]);
}

static void pvr_gl_invalidate(void)
{
	unsigned i;

	memset(pvr_gl_dirty, 1, sizeof(pvr_gl_dirty));
	emu.palette_dirty = 1;
	for (i = 0; i < SCREEN_MAX; ++i)
		emu.screen[i].valid = 0;
}

void pvr_gl_reset(void)
{
	pvr_gl_flush();
	pvr_gl_invalidate();
	display.visible = 0;
	display.reset = 1;
}

void pvr_gl_palette_write(void)
{
	emu.palette_dirty = 1;
}

/**
 * Copy in a job what changed in the texture RAM and in the palette.
 */
static void pvr_gl_job_update(struct pvr_job* job)
{
	unsigned pages = (emu.mask + 1) >> PVR_TEXTURE_PAGE_SHIFT;
	unsigned page;

	for (page = 0; page < pages; page += 8) {
		UINT64 group;
		unsigned i;

		memcpy(&group, pvr_gl_dirty + page, sizeof(group));
		if (!group)
			continue;
		for (i = page; i < page + 8; ++i) {
			if (!pvr_gl_dirty[i])
				continue;
			pvr_gl_dirty[i] = 0;
			if (job->page_count == job->page_max) {
				job->page_max = job->page_max ? 2 * job->page_max : 64;
				job->page_data = realloc(job->page_data, job->page_max * PAGE_SIZE);
				if (!job->page_data)
					fatalerror("Out of memory for the PowerVR2 texture updates\n");
			}
			job->page[job->page_count] = i;
			memcpy(job->page_data + job->page_count * PAGE_SIZE, emu.texture_ram + i * PAGE_SIZE, PAGE_SIZE);
			++job->page_count;
		}
	}
	if (emu.palette_dirty) {
		emu.palette_dirty = 0;
		job->palette_changed = 1;
		memcpy(job->palette, emu.palette_ram, sizeof(job->palette));
	}
}

static void pvr_gl_screen_render(const struct pvr_gl_target* target)
{
	unsigned i, slot = 0;

	for (i = 0; i < SCREEN_MAX; ++i) {
		if (emu.screen[i].valid && emu.screen[i].base == target->base) {
			slot = i;
			break;
		}
		if (!emu.screen[i].valid)
			slot = i;
		else if (emu.screen[slot].valid && emu.screen[i].used - emu.screen[slot].used > 0x80000000U)
			slot = i;
	}
	emu.screen[slot].valid = 1;
	emu.screen[slot].base = target->base;
	emu.screen[slot].pitch = target->pitch;
	emu.screen[slot].written = 0;
	emu.screen[slot].used = ++emu.screen_clock;
}

void pvr_gl_render(receiveddata* data, const struct pvr_gl_target* target)
{
	struct pvr_job* job;
	unsigned i;

	pvr_gl_reclaim();
	++emu.renders;
	if (!target->texture)
		pvr_gl_screen_render(target);

	/*
	 * With the frames skipped or late, a screen not published yet is never
	 * displayed if it is rendered again. Its updates must stay in the queue.
	 * Only the address is compared, because all the games tested render the
	 * whole screen. The renders to texture are never replaced, as the
	 * following renders can use them.
	 */
	if (!target->texture) {
		for (i = job_published; i != job_tail; ++i) {
			job = &jobs[i % JOB_MAX];
			if (job->data && !job->target.texture && job->target.base == target->base) {
				pvr_gl_job_drop(job);
				++emu.replaced;
			}
		}
	}

	/* without space drop the render, the changes are kept for the next one */
	if (job_tail - emu.reclaimed == JOB_MAX) {
		++emu.dropped;
		return;
	}

	job = &jobs[job_tail % JOB_MAX];
	job->data = data;
	++data->busy;
	job->target = *target;
	job->page_count = 0;
	job->palette_changed = 0;
	pvr_gl_job_update(job);
	++job_tail;
}

int pvr_gl_screen_valid(UINT32 base)
{
	unsigned i;

	for (i = 0; i < SCREEN_MAX; ++i)
		if (emu.screen[i].valid && emu.screen[i].base == base)
			return 1;
	return 0;
}

void pvr_gl_framebuffer_write(UINT32 address, unsigned bytes)
{
	unsigned i;

	for (i = 0; i < SCREEN_MAX; ++i) {
		UINT32 size = emu.screen[i].pitch * PVR_HEIGHT;
		if (emu.screen[i].valid && address - emu.screen[i].base < size) {
			/* the CPU is drawing a full screen, not something over the image */
			emu.screen[i].written += bytes;
			if (emu.screen[i].written > size / 2)
				emu.screen[i].valid = 0;
		}
	}
}

int pvr_gl_display(const struct pvr_gl_view* view)
{
	unsigned i;

	display.view = *view;
	display.visible = 0;
	for (i = 0; i < SCREEN_MAX; ++i) {
		if (emu.screen[i].valid && view->base - emu.screen[i].base < emu.screen[i].pitch * PVR_HEIGHT) {
			display.visible = 1;
			break;
		}
	}
	job_published = job_tail;
	return display.visible;
}

static UINT32 pvr_color_convert(unsigned format, UINT32 color)
{
	switch (format) {
	case 0 : /* 1555 to 5551 */
		return ((color << 1) | ((color >> 15) & 1)) & 0xffff;
	case 1 : /* 565 */
		return color & 0xffff;
	case 2 : /* 4444 with the alpha moved at the end */
		return ((color << 4) | ((color >> 12) & 15)) & 0xffff;
	default : /* 8888 */
		return (color & 0xff00ff00) | ((color >> 16) & 0xff) | ((color & 0xff) << 16);
	}
}

static void pvr_palette_update(const UINT32* palette)
{
	unsigned format, i, bank;

	for (format = 0; format < 4; ++format)
		for (i = 0; i < PVR_PALETTE_SIZE; ++i)
			gpu.palette[format][i] = pvr_color_convert(format, palette[i]);
	for (bank = 0; bank < PVR_PALETTE_SIZE / 16; ++bank) {
		UINT64 hash = U64(0xcbf29ce484222325);
		for (i = 0; i < 16; ++i)
			hash = (hash ^ palette[bank * 16 + i]) * U64(0x9e3779b97f4a7c15) + (hash >> 29);
		gpu.palette_hash[bank] = hash;
	}
}

static inline UINT32 pvr_read16(UINT32 address)
{
	const UINT8* p = gpu.vram + (address & gpu.mask & ~1);
	return p[0] | (p[1] << 8);
}

static UINT32 pvr_yuv(UINT32 c1, UINT32 c2, int x)
{
	int u = 11 * ((int)(c1 & 0xff) - 128);
	int v = 11 * ((int)(c2 & 0xff) - 128);
	int y = (x & 1 ? c2 : c1) >> 8;
	int r = y + v / 8;
	int g = y - u / 32 - v / 16;
	int b = y + (3 * u) / 16;

	r = r < 0 ? 0 : r > 255 ? 255 : r;
	g = g < 0 ? 0 : g > 255 ? 255 : g;
	b = b < 0 ? 0 : b > 255 ? 255 : b;
	return 0xff000000 | (b << 16) | (g << 8) | r;
}

/**
 * Decode a texture.
 * \param width Columns to decode, less than the size with a shorter stride.
 */
static void pvr_texture_decode(const texinfo* t, int width)
{
	const UINT32* column = dilated1[t->cd];
	const UINT32* row = dilated0[t->cd];
	const UINT32* colors = gpu.palette[t->palette_format] + t->palette_base;
	int indexed = t->pf == 5 || t->pf == 6;
	int wide = t->pf == 3 || (indexed && t->palette_format == 3);
	UINT16* out16 = (UINT16*)gpu.pixels;
	UINT32* out32 = gpu.pixels;
	UINT32 mask = gpu.mask;
	const UINT8* vram = gpu.vram;
	int x, y;

	if (t->pf < 3 && (t->mode & 2)) {
		/* each byte selects four texels in twiddled order */
		UINT16 book[256][4];

		for (x = 0; x < 256 * 4; ++x)
			book[x >> 2][x & 3] = pvr_color_convert(t->pf, pvr_read16(t->vqbase + x * 2));
		for (y = 0; y < t->sizey; y += 2) {
			UINT16* out = out16 + y * width;
			UINT32 line = t->address + row[y >> 1];
			for (x = 0; x < width; x += 2) {
				const UINT16* c = book[vram[(line + column[x >> 1]) & mask]];
				out[x] = c[0];
				out[x + width] = c[1];
				out[x + 1] = c[2];
				out[x + width + 1] = c[3];
			}
		}
		return;
	}

	for (y = 0; y < t->sizey; ++y, out16 += width, out32 += width) {
		if (t->pf < 3) {
			if (t->mode & 1) {
				UINT32 line = t->address + y * t->stride * 2;
				for (x = 0; x < width; ++x)
					out16[x] = pvr_color_convert(t->pf, pvr_read16(line + x * 2));
			} else {
				UINT32 line = t->address + row[y] * 2;
				for (x = 0; x < width; ++x)
					out16[x] = pvr_color_convert(t->pf, pvr_read16(line + column[x] * 2));
			}
		} else if (t->pf == 3) {
			for (x = 0; x < width; ++x) {
				UINT32 address, step;
				if (t->mode & 1) {
					address = t->address + (y * t->stride + (x & ~1)) * 2;
					step = 2;
				} else {
					address = t->address + (row[y] + column[x & ~1]) * 2;
					step = 4;
				}
				out32[x] = pvr_yuv(pvr_read16(address), pvr_read16(address + step), x);
			}
		} else {
			for (x = 0; x < width; ++x) {
				UINT32 c;
				if (t->mode & 2) {
					UINT32 code = vram[(t->address + column[x >> 1] + row[y >> 1]) & mask];
					c = vram[(t->vqbase + 8 * code + column[x & 1] + row[y & 3]) & mask];
					if (t->pf == 5)
						c &= 0xf;
				} else {
					UINT32 offset = column[x] + row[y];
					if (t->pf == 5)
						c = (vram[(t->address + (offset >> 1)) & mask] >> ((offset & 1) << 2)) & 0xf;
					else
						c = vram[(t->address + offset) & mask];
				}
				if (wide)
					out32[x] = colors[c];
				else
					out16[x] = colors[c];
			}
		}
	}
}

/**
 * Compute the size in bytes of the texels in the texture RAM.
 */
static unsigned pvr_texture_size(const texinfo* t)
{
	int x = t->sizex, y = t->sizey;
	unsigned texels;

	if (t->mode & 1 && !(t->mode & 2) && t->pf <= 3)
		return t->stride * y * 2;
	if (t->mode & 2)
		return dilated1[t->cd][(x >> 1) - 1] + dilated0[t->cd][(y >> 1) - 1] + 1;
	texels = dilated1[t->cd][x - 1] + dilated0[t->cd][y - 1] + 1;
	return t->pf == 5 ? (texels + 1) / 2 : t->pf == 6 ? texels : texels * 2;
}

static int pvr_range_changed(UINT32 first, UINT32 last, unsigned version)
{
	UINT32 page;

	for (page = first; page <= last; ++page)
		if (gpu.page_version[page & (gpu.mask >> PVR_TEXTURE_PAGE_SHIFT)] > version)
			return 1;
	return 0;
}

static void pvr_texture_upload(struct pvr_texture* texture, const texinfo* t)
{
	const struct osd_gl_api* gl = &gpu.api;
	int width = MIN(t->sizex, t->mode & 1 && t->pf <= 3 ? t->stride : t->sizex);
	unsigned format = t->pf < 3 ? t->pf : t->pf == 3 ? 3 : t->palette_format;
	static const struct {
		GLint internal;
		GLenum format, type;
		unsigned bytes;
	} formats[4] = {
		{ GL_RGB5_A1, GL_RGBA, GL_UNSIGNED_SHORT_5_5_5_1, 2 },
		{ GL_RGB, GL_RGB, GL_UNSIGNED_SHORT_5_6_5, 2 },
		{ GL_RGBA4, GL_RGBA, GL_UNSIGNED_SHORT_4_4_4_4, 2 },
		{ GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4 }
	};

	if (!width)
		width = t->sizex;
	pvr_texture_decode(t, width);

	/* a new storage doesn't wait the GPU still using the previous one */
	gl->TexImage2D(GL_TEXTURE_2D, 0, formats[format].internal, t->sizex, t->sizey, 0,
		formats[format].format, formats[format].type, width == t->sizex ? gpu.pixels : 0);
	if (width != t->sizex)
		gl->TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, width, t->sizey, formats[format].format, formats[format].type, gpu.pixels);

	gpu.texture_bytes -= texture->bytes;
	texture->bytes = t->sizex * t->sizey * formats[format].bytes;
	gpu.texture_bytes += texture->bytes;
	++gpu.decoded;
	gpu.decoded_bytes += texture->bytes;
}

static struct pvr_texture* pvr_texture_get(const texinfo* t)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct pvr_texture_key key = { 0 };
	struct pvr_texture* texture;
	int indexed = t->pf == 5 || t->pf == 6;
	UINT32 hash;

	key.address = t->address & gpu.mask;
	key.vqbase = t->mode & 2 ? t->vqbase & gpu.mask : 0;
	key.layout = t->sizes | (t->pf << 8) | (t->mode << 12) | (indexed ? t->palette_format << 16 : 0);
	key.stride = t->mode & 1 ? t->stride : 0;
	if (indexed) {
		/* by content, as the games cycle between few palettes */
		UINT64 colors = gpu.palette_hash[t->palette_base / 16];
		if (t->pf == 6) {
			int i;
			for (i = 1; i < 16; ++i)
				colors = (colors ^ gpu.palette_hash[t->palette_base / 16 + i]) * U64(0x9e3779b97f4a7c15) + (colors >> 31);
		}
		key.palette_low = colors;
		key.palette_high = colors >> 32;
	}
	hash = (key.address >> 3) * 0x9e3779b1U ^ key.layout * 0x85ebca77U ^ key.palette_low * 0xc2b2ae3dU;
	hash = (hash ^ (hash >> 15)) % TEXTURE_HASH;

	for (texture = gpu.hash[hash]; texture; texture = texture->next)
		if (memcmp(&texture->key, &key, sizeof(key)) == 0)
			break;
	if (texture && texture->checked == gpu.render)
		return texture;

	if (!texture) {
		texture = calloc(1, sizeof(*texture));
		if (!texture)
			fatalerror("Out of memory for the PowerVR2 textures\n");
		texture->key = key;
		texture->first = key.address >> PVR_TEXTURE_PAGE_SHIFT;
		texture->last = (key.address + pvr_texture_size(t) - 1) >> PVR_TEXTURE_PAGE_SHIFT;
		texture->sampler = -1;
		texture->next = gpu.hash[hash];
		gpu.hash[hash] = texture;
		++gpu.texture_count;
		gl->GenTextures(1, &texture->name);
	} else if (!pvr_range_changed(texture->first, texture->last, texture->decoded)
		&& !(t->mode & 2 && pvr_range_changed(key.vqbase >> PVR_TEXTURE_PAGE_SHIFT,
		(key.vqbase + 0x7ff) >> PVR_TEXTURE_PAGE_SHIFT, texture->decoded))) {
		texture->checked = gpu.render;
		return texture;
	}

	gl->BindTexture(GL_TEXTURE_2D, texture->name);
	pvr_texture_upload(texture, t);
	texture->decoded = texture->checked = gpu.render;
	return texture;
}

/**
 * Delete the textures not used recently, when they are too many.
 */
static void pvr_texture_evict(void)
{
	unsigned age, i;

	for (age = 256; (gpu.texture_bytes > TEXTURE_BYTES_MAX || gpu.texture_count > TEXTURE_COUNT_MAX) && age >= TEXTURE_AGE_MIN; age /= 4) {
		for (i = 0; i < TEXTURE_HASH; ++i) {
			struct pvr_texture** link = &gpu.hash[i];
			while (*link) {
				struct pvr_texture* texture = *link;
				if (gpu.render - texture->checked < age) {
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

static const char* const ATTRIBUTES[] = { "position", "coord", "base", "offset", "limit", 0 };

/*
 * The coordinates are already projected, and w is the inverse of the depth.
 * It is linear on the screen, and so any linear function of it is an exact
 * depth. The range of w is not known, and the 2D layers use values much
 * bigger than the 3D scene, up to 1e17 in The King of Route 66. With depth
 * not 0 the values up to it are linear, and the bigger ones use the
 * remaining range with a logarithm, that keeps the order of the layers also
 * when they are huge. Otherwise all the polygons are parallel to the screen,
 * and the logarithm is used for all of them.
 */
static const char VERTEX[] =
	"%s"
	"in vec3 position;\n"
	"in vec2 coord;\n"
	"in vec4 base;\n"
	"in vec4 offset;\n"
	"out vec2 uv;\n"
	"out vec4 color;\n"
	"out vec3 shine;\n"
	"uniform float depth;\n"
	"uniform vec3 map;\n"
	"invariant gl_Position;\n" /* the passes on the same strips must have the same depth */
	"void main() {\n"
	"	float w = clamp(position.z, 1.0e-9, 1.0e30);\n"
	"	float z;\n"
	"	if (depth == 0.0) z = 0.5 - log2(w) * (1.0 / 256.0);\n"
	"	else if (w <= depth) z = 1.0 - 0.9 * (w / depth);\n"
	"	else z = 0.1 - log2(w / depth) * (0.1 / 160.0);\n"
	"	uv = vec2(coord.x * map.x, coord.y * map.y + map.z);\n"
	"%s"
	"	color = base.bgra;\n"
	"	shine = offset.bgr;\n"
	"	gl_Position = vec4(vec3(position.xy * vec2(1.0 / 320.0, 1.0 / 240.0), z * 2.0) - 1.0, 1.0) / min(w, 1.0e9);\n"
	"}\n";

static struct pvr_program* pvr_program_get(int variant)
{
	static const char* const shading[4] = {
		"c = t;",
		"c = vec4(t.rgb * color.rgb, t.a);",
		"c = vec4(mix(color.rgb, t.rgb, t.a), color.a);",
		"c = t * color;"
	};
	const struct osd_gl_api* gl = &gpu.api;
	struct pvr_program* program = &gpu.program[variant];
	const char* limit = variant & PROGRAM_LIMIT ? "clamp(uv, range.xy, range.zw)" : "uv";
	char vertex[2048];
	char source[1024];

	if (program->name)
		return program;

	if (variant & PROGRAM_LIMIT)
		snprintf(vertex, sizeof(vertex), VERTEX, "in vec4 limit;\nflat out vec4 range;\n", "	range = limit;\n");
	else
		snprintf(vertex, sizeof(vertex), VERTEX, "", "");
	snprintf(source, sizeof(source),
		"%s"
		"in vec2 uv;\n"
		"in vec4 color;\n"
		"in vec3 shine;\n"
		"out vec4 pixel;\n"
		"uniform sampler2D tex;\n"
		"uniform float alpha_ref;\n"
		"void main() {\n"
		"	vec4 c;\n"
		"	vec4 t = %s%s%s;\n"
		"	%s\n"
		"	%s\n"
		"	%s\n"
		"	%s\n"
		"	pixel = c;\n"
		"}\n",
		variant & PROGRAM_LIMIT ? "flat in vec4 range;\n" : "",
		variant & PROGRAM_UNTEXTURED ? "color" : "texture(tex, ", variant & PROGRAM_UNTEXTURED ? "" : limit, variant & PROGRAM_UNTEXTURED ? "" : ")",
		variant & PROGRAM_UNTEXTURED ? "c = t;" : variant & PROGRAM_IGNORE_ALPHA ? "t.a = 1.0;" : "",
		variant & PROGRAM_UNTEXTURED ? "" : shading[variant & PROGRAM_SHADING],
		variant & PROGRAM_OFFSET ? "c.rgb += shine;" : "",
		variant & PROGRAM_TEST_REF ? "if (c.a < alpha_ref) discard; c.a = 1.0;"
		: variant & PROGRAM_TEST_OPAQUE ? "if (c.a < 0.998) discard;"
		: variant & PROGRAM_TEST_ZERO ? "if (c.a < 0.002) discard;" : "");
	program->name = osd_gl_program(gl, vertex, source, ATTRIBUTES);
	program->depth = gl->GetUniformLocation(program->name, "depth");
	program->map = gl->GetUniformLocation(program->name, "map");
	program->alpha_ref = gl->GetUniformLocation(program->name, "alpha_ref");
	program->frame = 0;
	return program;
}

static struct pvr_target* pvr_target_find(int is_texture, UINT32 address)
{
	unsigned i;

	for (i = 0; i < TARGET_MAX; ++i) {
		struct pvr_target* target = &gpu.target[i];
		if (target->valid && target->is_texture == is_texture && address - target->base < target->pitch * PVR_HEIGHT)
			return target;
	}
	return 0;
}

/**
 * Set the size of the images from the resolution of the output, keeping the ones
 * already rendered.
 */
static void pvr_size_set(void)
{
	const struct osd_gl_api* gl = &gpu.api;
	float scale_x, scale_y;
	int width, height;
	unsigned i;

	osd_gl_output_scale(&scale_x, &scale_y);
	width = (int)(PVR_WIDTH * scale_x + 0.5f);
	height = (int)(PVR_HEIGHT * scale_y + 0.5f);
	if (gpu.width == width && gpu.height == height)
		return;

	gl->BindRenderbuffer(GL_RENDERBUFFER, gpu.depth);
	gl->RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, width, height);
	for (i = 0; i < TARGET_MAX; ++i) {
		struct pvr_target* target = &gpu.target[i];
		if (target->texture)
			target->texture = osd_gl_target_resize(gl, target->framebuffer, target->texture, gpu.width, gpu.height, width, height);
	}
	gpu.width = width;
	gpu.height = height;
}

/**
 * Get the target of a render, reusing the oldest one.
 */
static struct pvr_target* pvr_target_get(const struct pvr_gl_target* request)
{
	const struct osd_gl_api* gl = &gpu.api;
	struct pvr_target* target = 0;
	unsigned i;

	for (i = 0; i < TARGET_MAX; ++i) {
		struct pvr_target* t = &gpu.target[i];
		if (t->valid && t->is_texture == request->texture && t->base == request->base) {
			target = t;
			break;
		}
		if (!target || (target->valid && (!t->valid || t->used < target->used)))
			target = t;
	}

	if (!target->texture) {
		gl->GenFramebuffers(1, &target->framebuffer);
		target->texture = osd_gl_target_resize(gl, target->framebuffer, 0, 0, 0, gpu.width, gpu.height);
		gl->FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, gpu.depth);
	} else {
		gl->BindFramebuffer(GL_FRAMEBUFFER, target->framebuffer);
	}
	if (!target->valid || target->base != request->base) {
		/* the tiles not rendered are black */
		gl->Disable(GL_SCISSOR_TEST);
		gl->ClearColor(0, 0, 0, 1);
		gl->Clear(GL_COLOR_BUFFER_BIT);
	}
	target->valid = 1;
	target->is_texture = request->texture;
	target->base = request->base;
	target->pitch = request->pitch;
	target->used = gpu.render;
	return target;
}

static void pvr_sampler_set(int sampler)
{
	static const GLint wrap[3] = { GL_REPEAT, GL_MIRRORED_REPEAT, GL_CLAMP_TO_EDGE };
	const struct osd_gl_api* gl = &gpu.api;
	GLint filter = sampler & 1 ? GL_LINEAR : GL_NEAREST;

	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap[(sampler >> 1) & 3]);
	gl->TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap[(sampler >> 3) & 3]);
}

static int pvr_draw_is_same(const struct pvr_draw* a, const struct pvr_draw* b)
{
	return a->program == b->program && a->sampler == b->sampler && a->blend == b->blend
		&& a->depth_write == b->depth_write && a->depth_opaque == b->depth_opaque
		&& a->texture == b->texture && a->target == b->target
		&& a->scale_u == b->scale_u && a->scale_v == b->scale_v && a->offset_v == b->offset_v
		&& a->left == b->left && a->top == b->top && a->right == b->right && a->bottom == b->bottom;
}

/**
 * Add the indices to the last draw with the same state, or to a new one.
 * A sortable draw can be also moved before others, to reduce the number of
 * draws, that are slow for the drivers.
 */
static void pvr_draw_add(const struct pvr_draw* source, int sortable, int left, int top, int right, int bottom)
{
	struct pvr_draw draw = *source;
	struct pvr_draw* last = gpu.draw_count ? &gpu.draw[gpu.draw_count - 1] : 0;
	struct pvr_segment* segment;
	unsigned hash = 0;

	draw.left = MAX(left, draw.left);
	draw.top = MAX(top, draw.top);
	draw.right = MIN(right, draw.right);
	draw.bottom = MIN(bottom, draw.bottom);
	if (draw.left >= draw.right || draw.top >= draw.bottom)
		return;

	if (sortable) {
		hash = ((size_t)draw.texture >> 4) ^ ((size_t)draw.texture >> 14) ^ (draw.program * 37) ^ (draw.sampler * 149);
		hash %= DRAW_HASH;
		if (gpu.draw_hash[hash] >= gpu.draw_barrier && gpu.draw_hash[hash] < gpu.draw_count
			&& pvr_draw_is_same(&gpu.draw[gpu.draw_hash[hash]], &draw))
			last = &gpu.draw[gpu.draw_hash[hash]];
	}

	if (last && pvr_draw_is_same(last, &draw)) {
		segment = &gpu.segment[last->tail];
		if (segment->first + segment->count == draw.first) {
			segment->count += draw.count;
			last->count += draw.count;
			return;
		}
	} else {
		last = 0;
	}

	if (gpu.draw_count == DRAW_MAX || gpu.segment_count == DRAW_MAX)
		return;
	segment = &gpu.segment[gpu.segment_count];
	segment->first = draw.first;
	segment->count = draw.count;
	if (sortable && last && last == &gpu.draw[gpu.draw_hash[hash]]) {
		gpu.segment[last->tail].next = gpu.segment_count;
		last->tail = gpu.segment_count;
		last->count += draw.count;
	} else {
		draw.head = draw.tail = gpu.segment_count;
		if (sortable)
			gpu.draw_hash[hash] = gpu.draw_count;
		gpu.draw[gpu.draw_count++] = draw;
	}
	++gpu.segment_count;
}

/**
 * Make consecutive the indices of the draws with more segments.
 */
static void pvr_draw_join(void)
{
	unsigned i;

	for (i = 0; i < gpu.draw_count; ++i) {
		struct pvr_draw* draw = &gpu.draw[i];
		unsigned j = draw->head;

		draw->first = gpu.segment[j].first;
		if (j == draw->tail)
			continue;
		draw->first = gpu.index_count;
		for (;;) {
			const struct pvr_segment* segment = &gpu.segment[j];
			memcpy(gpu.index + gpu.index_count, gpu.index + segment->first, segment->count * sizeof(gpu.index[0]));
			gpu.index_count += segment->count;
			if (j == draw->tail)
				break;
			j = segment->next;
		}
	}
}

/**
 * Check if a strip is parallel to the screen, as in the 2D graphics.
 */
static int pvr_strip_is_flat(const receiveddata* data, const strip* s)
{
	int i;

	for (i = s->svert + 1; i <= s->evert; ++i)
		if (data->verts[i].w != data->verts[s->svert].w)
			return 0;
	return 1;
}

/**
 * Add the triangles of a strip not culled.
 */
static unsigned pvr_strip_index(const receiveddata* data, const strip* s)
{
	UINT32* out = gpu.index + gpu.index_count;
	UINT32* begin = out;
	int cull = s->ti.cull;
	int i;

	if (gpu.index_count + 3 * (s->evert - s->svert) > INDEX_MAX)
		return 0;
	for (i = s->svert; i + 2 <= s->evert; ++i) {
		int odd = (i - s->svert) & 1;
		if (cull) {
			const vert* v = data->verts + i;
			float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
			if (odd)
				area = -area;
			if (cull == 2 ? area < 0 : area > 0)
				continue;
		}
		/* the last vertex must stay the last, it has the color of the flat triangles */
		out[0] = i + odd;
		out[1] = i + 1 - odd;
		out[2] = i + 2;
		out += 3;
	}
	gpu.index_count += out - begin;
	return out - begin;
}

/**
 * Set the limits of the texture coordinates of a strip, to not read the texels next to
 * the ones used at the original resolution. With a scaled image the filter would mix them
 * at the borders, showing lines between the tiles of the 2D graphics.
 */
static void pvr_strip_limit(const receiveddata* data, const strip* s)
{
	const vert* v = data->verts + s->svert;
	float half_u = 0.5f / s->ti.sizex, half_v = 0.5f / s->ti.sizey;
	float left = v->u, right = v->u, top = v->v, bottom = v->v;
	int i;

	for (i = s->svert + 1; i <= s->evert; ++i) {
		v = data->verts + i;
		left = MIN(left, v->u);
		right = MAX(right, v->u);
		top = MIN(top, v->v);
		bottom = MAX(bottom, v->v);
	}
	/* with less than a texel use the center */
	half_u = MIN(half_u, (right - left) / 2);
	half_v = MIN(half_v, (bottom - top) / 2);
	for (i = s->svert; i <= s->evert; ++i) {
		gpu.limit[i][0] = left + half_u;
		gpu.limit[i][1] = top + half_v;
		gpu.limit[i][2] = right - half_u;
		gpu.limit[i][3] = bottom - half_v;
	}
}

/**
 * Get the biggest inverse depth that must be linear, or 0 if all the
 * polygons are parallel to the screen. The vertices next to the camera are
 * excluded if they are too far from the others for the depth precision.
 *
 * The polygons almost parallel to the screen are also excluded if they are far
 * from the others, because for them the logarithm is as good as a linear depth.
 * The life bars of NeoGeo Battle Coliseum have an inverse depth from 11.001 to
 * 11.002, and including them leaves no precision for the layers of the
 * background, that are at 0.0012 with a distance of only 0.00000001.
 */
static float pvr_depth_range(const receiveddata* data)
{
	unsigned count[256] = { 0 };
	unsigned sloped[256] = { 0 };
	unsigned total = 0, sum = 0;
	int i, low, high;

	for (i = 0; i < data->strips_size; ++i) {
		const strip* s = &data->strips[i];
		float nearest, farthest;
		int vertex, slope;

		if (pvr_strip_is_flat(data, s))
			continue;
		nearest = farthest = data->verts[s->svert].w;
		for (vertex = s->svert + 1; vertex <= s->evert; ++vertex) {
			nearest = MAX(nearest, data->verts[vertex].w);
			farthest = MIN(farthest, data->verts[vertex].w);
		}
		slope = !(nearest - farthest <= nearest * (1.0f / 1024));
		for (vertex = s->svert; vertex <= s->evert; ++vertex) {
			UINT32 bits;
			memcpy(&bits, &data->verts[vertex].w, sizeof(bits));
			if (bits >= 0x80000000 || bits < 0x00800000)
				continue;
			++count[bits >> 23];
			sloped[bits >> 23] |= slope;
			++total;
		}
	}
	if (!total)
		return 0;
	for (low = 0; low < 255; ++low) {
		sum += count[low];
		if (sum > total / 50)
			break;
	}
	high = low;
	for (i = low + 1; i < 255; ++i)
		if (sloped[i] || (count[i] && i - high <= 2))
			high = i;
	high = MIN(high, low + 14);
	return ldexp(1, MAX(-30, MIN(30, high - 126)));
}

static void pvr_draw_build(const struct pvr_gl_target* request, const receiveddata* data)
{
	int scaled = gpu.width != PVR_WIDTH || gpu.height != PVR_HEIGHT;
	int i;

	gpu.draw_count = gpu.index_count = 0;
	gpu.segment_count = gpu.draw_barrier = 0;
	memset(gpu.draw_hash, 0xff, sizeof(gpu.draw_hash)); /* no draw */
	for (i = 0; i < data->strips_size; ++i) {
		const strip* s = &data->strips[i];
		const texinfo* t = &s->ti;
		struct pvr_draw draw = { 0 };
		int sortable;

		if (s->evert - s->svert < 2)
			continue;
		draw.first = gpu.index_count;
		draw.count = pvr_strip_index(data, s);
		if (!draw.count)
			continue;

		draw.left = request->left;
		draw.top = request->top;
		draw.right = request->right;
		draw.bottom = request->bottom;
		draw.blend = t->blend_enabled && t->blend_mode != ((1 << 3) | 0) ? t->blend_mode : -1;
		draw.depth_write = t->depth_alpha == 0;
		/* the order of the strips parallel to the screen is exact, and they don't need the slower pass */
		draw.depth_opaque = t->depth_alpha == 255 && !pvr_strip_is_flat(data, s);
		draw.program = t->list == 4 ? PROGRAM_TEST_REF : t->list != 0 ? PROGRAM_TEST_ZERO : 0;
		if (!t->textured) {
			draw.program |= PROGRAM_UNTEXTURED;
			/* without alpha there is nothing to discard */
			if (!t->blend_enabled)
				draw.program = PROGRAM_UNTEXTURED;
		} else {
			if (t->pf == 4 || t->pf == 7)
				continue;
			draw.program |= t->shading;
			if (t->offset_used)
				draw.program |= PROGRAM_OFFSET;
			if (t->ignore_alpha)
				draw.program |= PROGRAM_IGNORE_ALPHA;
			draw.sampler = (t->filter_mode != 0)
				| ((t->clamp_u ? 2 : t->flip_u) << 1)
				| ((t->clamp_v ? 2 : t->flip_v) << 3);
			draw.scale_u = draw.scale_v = 1;
			if ((t->mode & 3) == 1 && t->pf < 3) {
				draw.target = pvr_target_find(1, t->address & gpu.mask);
				/* the CPU can reuse the memory for another texture */
				if (draw.target && ((UINT32)t->stride * 2 != draw.target->pitch
					|| pvr_range_changed(draw.target->base >> PVR_TEXTURE_PAGE_SHIFT,
					draw.target->base >> PVR_TEXTURE_PAGE_SHIFT, draw.target->used)))
					draw.target = 0;
			}
			if (draw.target) {
				draw.scale_u = t->sizex / (float)PVR_WIDTH;
				draw.scale_v = t->sizey / (float)PVR_HEIGHT;
				draw.offset_v = ((t->address & gpu.mask) - draw.target->base) / draw.target->pitch / (float)PVR_HEIGHT;
			} else {
				draw.texture = pvr_texture_get(t);
				if (scaled && pvr_strip_is_flat(data, s)) {
					draw.program |= PROGRAM_LIMIT;
					pvr_strip_limit(data, s);
				}
			}
		}

		/*
		 * The order of the opaque polygons matters only at the same depth,
		 * that is common only for the ones parallel to the screen. They are
		 * not moved, but the others can be moved before them.
		 */
		sortable = draw.blend < 0 && (t->list == 0 || t->list == 4);
		if (!sortable)
			gpu.draw_barrier = gpu.draw_count + 1;
		else if (s->clip_mode == 3 || pvr_strip_is_flat(data, s))
			sortable = 0;

		if (s->clip_mode < 2) {
			pvr_draw_add(&draw, sortable, 0, 0, PVR_WIDTH, PVR_HEIGHT);
		} else if (s->clip_mode == 2) {
			pvr_draw_add(&draw, sortable, s->clip.min_x, s->clip.min_y, s->clip.max_x, s->clip.max_y);
		} else {
			/* outside the rectangle: above, below, left and right */
			pvr_draw_add(&draw, sortable, 0, 0, PVR_WIDTH, s->clip.min_y);
			pvr_draw_add(&draw, sortable, 0, s->clip.max_y, PVR_WIDTH, PVR_HEIGHT);
			pvr_draw_add(&draw, sortable, 0, s->clip.min_y, s->clip.min_x, s->clip.max_y);
			pvr_draw_add(&draw, sortable, s->clip.max_x, s->clip.min_y, PVR_WIDTH, s->clip.max_y);
		}
	}
	pvr_draw_join();
}

/**
 * Limit the drawing to a rectangle, with exclusive maximums.
 */
static void pvr_scissor_set(int left, int top, int right, int bottom)
{
	const float scale_x = gpu.width / (float)PVR_WIDTH;
	const float scale_y = gpu.height / (float)PVR_HEIGHT;
	int x = (int)(left * scale_x + 0.5f);
	int y = (int)(top * scale_y + 0.5f);

	gpu.api.Scissor(x, y, (int)(right * scale_x + 0.5f) - x, (int)(bottom * scale_y + 0.5f) - y);
}

/**
 * Draw a range of the list. With only_depth write only the depth of the opaque
 * pixels of the sorted strips.
 */
static void pvr_draw_range(const struct pvr_gl_target* request, float depth, unsigned first, unsigned last, int only_depth)
{
	static const GLenum source[8] = {
		GL_ZERO, GL_ONE, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
		GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA
	};
	static const GLenum destination[8] = {
		GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
		GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA
	};
	const struct osd_gl_api* gl = &gpu.api;
	struct pvr_program* program = 0;
	int variant = -1, blend = -1, depth_write = 1;
	int left = 0, top = 0, right = 0, bottom = 0;
	GLuint bound = 0;
	unsigned i;

	gl->Disable(GL_BLEND);
	gl->DepthMask(1);
	for (i = first; i < last; ++i) {
		struct pvr_draw* draw = &gpu.draw[i];
		int draw_variant = draw->program;
		int draw_blend = draw->blend;
		int draw_depth_write = draw->depth_write;

		if (only_depth) {
			if (!draw->depth_opaque)
				continue;
			draw_variant = (draw_variant & ~PROGRAM_TEST_ZERO) | PROGRAM_TEST_OPAQUE;
			draw_blend = -1;
			draw_depth_write = 1;
		}
		if (variant != draw_variant) {
			variant = draw_variant;
			program = pvr_program_get(variant);
			gl->UseProgram(program->name);
			if (program->frame != gpu.render) {
				program->frame = gpu.render;
				gl->Uniform1f(program->depth, depth);
				gl->Uniform1f(program->alpha_ref, MAX(request->alpha_ref, 1) / 255.0f);
				program->map_scale_u = 0;
			}
		}
		if (!(variant & PROGRAM_UNTEXTURED)) {
			GLuint name = draw->target ? draw->target->texture : draw->texture->name;
			if (bound != name) {
				bound = name;
				gl->BindTexture(GL_TEXTURE_2D, name);
			}
			if (draw->texture && draw->texture->sampler != draw->sampler) {
				draw->texture->sampler = draw->sampler;
				pvr_sampler_set(draw->sampler);
			}
			if (program->map_scale_u != draw->scale_u || program->map_scale_v != draw->scale_v || program->map_offset_v != draw->offset_v) {
				program->map_scale_u = draw->scale_u;
				program->map_scale_v = draw->scale_v;
				program->map_offset_v = draw->offset_v;
				gl->Uniform3f(program->map, draw->scale_u, draw->scale_v, draw->offset_v);
			}
		}
		if (blend != draw_blend) {
			if (draw_blend < 0) {
				gl->Disable(GL_BLEND);
			} else {
				if (blend < 0)
					gl->Enable(GL_BLEND);
				gl->BlendFunc(source[draw_blend >> 3], destination[draw_blend & 7]);
			}
			blend = draw_blend;
		}
		if (depth_write != draw_depth_write) {
			depth_write = draw_depth_write;
			gl->DepthMask(depth_write);
		}
		if (left != draw->left || top != draw->top || right != draw->right || bottom != draw->bottom) {
			left = draw->left;
			top = draw->top;
			right = draw->right;
			bottom = draw->bottom;
			pvr_scissor_set(left, top, right, bottom);
		}
		gl->DrawElements(GL_TRIANGLES, draw->count, GL_UNSIGNED_INT, (const void*)(size_t)(draw->first * sizeof(gpu.index[0])));
	}
}

/**
 * Draw the list, with the opaque pixels of the sorted strips writing their
 * depth before all the sorted strips are drawn. In this way they hide what is
 * behind them also when the strips are sorted in the wrong order.
 */
static void pvr_draw_run(const struct pvr_gl_target* request, float depth)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned sorted = 0;

	/* the sorted strips are at the end of the list */
	while (sorted < gpu.draw_count && !gpu.draw[sorted].depth_opaque)
		++sorted;

	pvr_draw_range(request, depth, 0, sorted, 0);
	if (sorted < gpu.draw_count) {
		gl->ColorMask(0, 0, 0, 0);
		pvr_draw_range(request, depth, sorted, gpu.draw_count, 1);
		gl->ColorMask(1, 1, 1, 1);
		pvr_draw_range(request, depth, sorted, gpu.draw_count, 0);
	}
	gpu.draws += gpu.draw_count;
}

static void pvr_render(const struct pvr_job* job)
{
	static const GLenum depth_attachment[] = { GL_DEPTH_STENCIL_ATTACHMENT };
	static const GLenum all_attachments[] = { GL_COLOR_ATTACHMENT0, GL_DEPTH_STENCIL_ATTACHMENT };
	const struct osd_gl_api* gl = &gpu.api;
	const struct pvr_gl_target* request = &job->target;
	const receiveddata* data = job->data;
	UINT32 c = request->background;

	/* build the list first, to not split the drawing on the tiled GPUs with the uploads of the textures */
	pvr_draw_build(request, data);

	gl->BindVertexArray(gpu.vertex_array);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	if (gpu.draw_count) {
		gl->BufferData(GL_ARRAY_BUFFER, data->verts_size * sizeof(vert), data->verts, GL_STREAM_DRAW);
		if (gpu.width != PVR_WIDTH || gpu.height != PVR_HEIGHT) {
			gl->BindBuffer(GL_ARRAY_BUFFER, gpu.limit_buffer);
			gl->BufferData(GL_ARRAY_BUFFER, data->verts_size * sizeof(gpu.limit[0]), gpu.limit, GL_STREAM_DRAW);
			gl->EnableVertexAttribArray(4);
		} else {
			gl->DisableVertexAttribArray(4);
		}
		gl->BufferData(GL_ELEMENT_ARRAY_BUFFER, gpu.index_count * sizeof(gpu.index[0]), gpu.index, GL_STREAM_DRAW);
	}

	pvr_target_get(request);
	gl->Viewport(0, 0, gpu.width, gpu.height);
	gl->Disable(GL_BLEND);
	gl->Disable(GL_DITHER);
	gl->Enable(GL_SCISSOR_TEST);
	gl->Enable(GL_DEPTH_TEST);
	gl->DepthFunc(GL_LEQUAL);
	gl->DepthMask(1);
	/* with a full clear the tiled GPUs don't load the previous image */
	if (request->left == 0 && request->top == 0 && request->right == PVR_WIDTH && request->bottom == PVR_HEIGHT) {
		gl->Disable(GL_SCISSOR_TEST);
		if (gl->InvalidateFramebuffer)
			gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 2, all_attachments);
	} else {
		pvr_scissor_set(request->left, request->top, request->right, request->bottom);
	}
	gl->ClearColor(((c >> 16) & 0xff) / 255.0f, ((c >> 8) & 0xff) / 255.0f, (c & 0xff) / 255.0f, (c >> 24) / 255.0f);
	gl->Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
	gl->Enable(GL_SCISSOR_TEST);

	pvr_draw_run(request, pvr_depth_range(data));

	if (gl->InvalidateFramebuffer)
		gl->InvalidateFramebuffer(GL_FRAMEBUFFER, 1, depth_attachment);
	gl->Disable(GL_DEPTH_TEST);
	gl->Disable(GL_SCISSOR_TEST);
	gl->Disable(GL_BLEND);
	++gpu.rendered;
}

static void pvr_job_apply(const struct pvr_job* job)
{
	unsigned i;

	for (i = 0; i < job->page_count; ++i) {
		memcpy(gpu.vram + job->page[i] * PAGE_SIZE, job->page_data + i * PAGE_SIZE, PAGE_SIZE);
		gpu.page_version[job->page[i]] = gpu.render;
	}
	gpu.pages += job->page_count;
	if (job->palette_changed)
		pvr_palette_update(job->palette);
}

static int pvr_job_is_replaced(unsigned index)
{
	const struct pvr_job* job = &jobs[index % JOB_MAX];

	if (job->target.texture)
		return 0;
	for (++index; index != job_published; ++index) {
		const struct pvr_job* next = &jobs[index % JOB_MAX];
		if (next->data && !next->target.texture && next->target.base == job->target.base)
			return 1;
	}
	return 0;
}

/**
 * Check if a job is the last one, and it draws a screen not displayed now.
 *
 * The games draw in a screen while they display another one, so with the frames skipped
 * the queue has the two of them, and drawing both the frameskip saves nothing. Leaving the
 * last one in the queue, the next time it's displayed, or it's replaced. Only the last one
 * can wait, because the other jobs need the texture RAM of their position in the queue.
 */
static int pvr_job_is_early(unsigned index)
{
	const struct pvr_job* job = &jobs[index % JOB_MAX];

	return index + 1 == job_published && job->data && !job->target.texture
		&& display.view.base - job->target.base >= job->target.pitch * PVR_HEIGHT;
}

static void pvr_gl_frame(struct osd_gl_image* image)
{
	const struct pvr_gl_view* view = &display.view;
	struct pvr_target* target;
	unsigned head = job_head;

	if (display.reset) {
		unsigned i;
		display.reset = 0;
		for (i = 0; i < TARGET_MAX; ++i)
			gpu.target[i].valid = 0;
	}

	pvr_size_set();
	for (; head != job_published; ++head) {
		struct pvr_job* job = &jobs[head % JOB_MAX];
		if (pvr_job_is_early(head))
			break;
		++gpu.render;
		pvr_job_apply(job);
		if (job->data) {
			if (pvr_job_is_replaced(head))
				++gpu.replaced;
			else
				pvr_render(job);
		}
		/* now the emulation can reuse the geometry */
		__atomic_store_n(&job_head, head + 1, __ATOMIC_RELEASE);
	}
	pvr_texture_evict();

	memset(image, 0, sizeof(*image));
	image->border = view->border;
	if (!display.visible)
		return;
	target = pvr_target_find(0, view->base);
	if (target) {
		UINT32 offset = view->base - target->base;
		int column = offset % target->pitch / view->bytes_per_pixel;
		int line = offset / target->pitch;
		int columns = MIN(view->columns, PVR_WIDTH - column);
		int lines = view->lines * view->pitch / target->pitch;
		int visible = MIN(lines, PVR_HEIGHT - line);

		if (columns <= 0 || visible <= 0)
			return;
		image->texture = target->texture;
		image->x = view->x;
		image->y = view->y;
		image->width = view->width * columns / view->columns;
		image->height = view->height * visible / lines;
		image->u0 = column / (float)PVR_WIDTH;
		image->v0 = line / (float)PVR_HEIGHT;
		image->u1 = (column + columns) / (float)PVR_WIDTH;
		image->v1 = (line + visible) / (float)PVR_HEIGHT;
	}
}

/**
 * Create the objects in a new context. The copy of the texture RAM is still
 * valid, and the textures are decoded again from it.
 */
static int pvr_gl_create(const struct osd_gl_api* api)
{
	const struct osd_gl_api* gl = &gpu.api;
	unsigned i;

	gpu.api = *api;
	for (i = 0; i < TEXTURE_HASH; ++i) {
		while (gpu.hash[i]) {
			struct pvr_texture* texture = gpu.hash[i];
			gpu.hash[i] = texture->next;
			free(texture);
		}
	}
	gpu.texture_bytes = gpu.texture_count = 0;
	memset(gpu.target, 0, sizeof(gpu.target));
	memset(gpu.program, 0, sizeof(gpu.program));

	gl->GenRenderbuffers(1, &gpu.depth);
	gpu.width = gpu.height = 0;

	gl->GenVertexArrays(1, &gpu.vertex_array);
	gl->BindVertexArray(gpu.vertex_array);
	gl->GenBuffers(1, &gpu.vertex_buffer);
	gl->GenBuffers(1, &gpu.limit_buffer);
	gl->GenBuffers(1, &gpu.index_buffer);
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.vertex_buffer);
	gl->BindBuffer(GL_ELEMENT_ARRAY_BUFFER, gpu.index_buffer);
	for (i = 0; i < 4; ++i)
		gl->EnableVertexAttribArray(i);
	gl->VertexAttribPointer(0, 3, GL_FLOAT, 0, sizeof(vert), (const void*)offsetof(vert, x));
	gl->VertexAttribPointer(1, 2, GL_FLOAT, 0, sizeof(vert), (const void*)offsetof(vert, u));
	gl->VertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, 1, sizeof(vert), (const void*)offsetof(vert, base));
	gl->VertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, 1, sizeof(vert), (const void*)offsetof(vert, offset));
	gl->BindBuffer(GL_ARRAY_BUFFER, gpu.limit_buffer);
	gl->VertexAttribPointer(4, 4, GL_FLOAT, 0, 0, 0);

	/* a common variant, to detect the errors at the start */
	return pvr_program_get(PROGRAM_SHADING)->name ? 0 : -1;
}

static const struct osd_gl_renderer pvr_gl_renderer = {
	pvr_gl_create,
	pvr_gl_frame
};

void pvr_gl_start(const UINT8* texture_ram, UINT32 mask, const UINT32* palette_ram)
{
	memset(&emu, 0, sizeof(emu));
	emu.texture_ram = texture_ram;
	emu.palette_ram = palette_ram;
	emu.mask = mask;
	memset(&display, 0, sizeof(display));
	job_head = job_tail = job_published = 0;
	gpu.mask = mask;
	gpu.render = 1;
	gpu.rendered = gpu.replaced = gpu.decoded = gpu.draws = gpu.pages = 0;
	gpu.decoded_bytes = 0;
	pvr_gl_invalidate();
	osd_gl_renderer_set(&pvr_gl_renderer);
}

void pvr_gl_stop(void)
{
	unsigned i;

	pvr_gl_flush();
	osd_gl_renderer_set(0);
	logerror("pvrgl: renders %u, drawn %u, replaced %u, dropped %u, waits %u\n",
		emu.renders, gpu.rendered, emu.replaced + gpu.replaced, emu.dropped, emu.waits);
	logerror("pvrgl: draws %u, decoded textures %u of %.1f MB, updated pages %u, cached textures %u of %.1f MB\n",
		gpu.draws, gpu.decoded, gpu.decoded_bytes / 1048576, gpu.pages, gpu.texture_count, gpu.texture_bytes / 1048576.0);
	for (i = 0; i < JOB_MAX; ++i) {
		free(jobs[i].page_data);
		jobs[i].page_data = 0;
		jobs[i].page_max = 0;
	}
}

