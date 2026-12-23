// license:BSD-3-Clause
// copyright-holders:R. Belmont, Ville Linde, Andrea Mazzoleni
/*
 * Sega Model 3 video, tilemap generator and Real3D interface.
 *
 * Tilemap registers:
 *
 * 0xf1180020: xxxxxxxx -------- -------- -------- ?
 *             -------- xxxx---- -------- -------- Layer 3-0 bitdepth (0 = 8-bit, 1 = 4-bit)
 *             -------- ----xxxx -------- -------- Layer 3-0 priority (0 = below 3D, 1 = above 3D)
 *
 * 0xf1180040: color offset of the layers 0 and 1, and at 0xf1180044 of the
 *             layers 2 and 3, a signed byte for red, green and blue.
 *
 * 0xf1180060: x------- -------- -------- -------- Layer 0 enable
 *             -------x xxxxxxxx -------- -------- Layer 0 Y scroll position
 *             -------- -------- x------- -------- Layer 0 X scroll from the table of the lines
 *             -------- -------- -------x xxxxxxxx Layer 0 X scroll position
 *             and the same at 0xf1180064, 0xf1180068 and 0xf118006c for the other layers.
 *
 * The layers are in two pairs, 0 and 1, and 2 and 3. In each strip of 32
 * pixels of a line only one layer of the pair is visible, selected by a mask.
 */

/*
 * Differences from MAME:
 *
 * Based on model3_v.cpp, with these differences:
 *
 * - The emulation doesn't share any memory with the renderer. What the games
 *   write in the Real3D is recorded in a log, applied by the asynchronous
 *   thread when the display list is complete. The pages of the tilemaps that
 *   are changed are copied at each frame. The emulation has to wait only if
 *   the renderer is late by more than one frame.
 * - The tilemaps are drawn directly in the screen, without intermediate
 *   bitmaps, with the bits of the mask selected by the position in the screen,
 *   with the scroll of the lines enabled by its register, and with the color
 *   offset.
 * - The fog over the tilemaps is emulated.
 * - The 3D is drawn by m3geo.c and m3raster.c.
 */

#ifdef _OPENMP
#include <omp.h>
#endif
#include "driver.h"
#include "osdepend.h"
#include "state.h"
#include "osdgl.h"
#include "includes/model3.h"
#include "vidhrdw/m3video.h"

/*
 * Memory of the tilemap generator
 */

#define PAGE_SHIFT 12
#define CHAR_SIZE 0x100000
#define TILE_SIZE 0x8000
#define PALETTE_SIZE 0x20000

/* offsets in the memory of the characters */
#define SCROLL_OFFSET 0xf6000
#define MASK_OFFSET 0xf7000

struct tile_memory {
	UINT64* data;
	UINT8 dirty[CHAR_SIZE >> PAGE_SHIFT]; /* pages to copy */
	UINT8* copy; /* used by the asynchronous thread */
	unsigned size;
};

static struct tile_memory char_ram;
static struct tile_memory tile_ram;
static struct tile_memory palette_ram;

static UINT64 vid_reg0;
static UINT16 layer_control;
static UINT32 layer_offset[2]; /* color, with the bytes swapped */
static UINT64 layer_scroll[2];
static int flip_line;

INLINE void tile_memory_write(struct tile_memory* ram, offs_t offset, UINT64 data, UINT64 mem_mask)
{
	COMBINE_DATA(&ram->data[offset]);
	ram->dirty[offset >> (PAGE_SHIFT - 3)] = 1;
}

READ64_HANDLER(model3_char_r)
{
	return char_ram.data[offset];
}

WRITE64_HANDLER(model3_char_w)
{
	tile_memory_write(&char_ram, offset, data, mem_mask);
}

READ64_HANDLER(model3_tile_r)
{
	return tile_ram.data[offset];
}

WRITE64_HANDLER(model3_tile_w)
{
	tile_memory_write(&tile_ram, offset, data, mem_mask);
}

READ64_HANDLER(model3_palette_r)
{
	return palette_ram.data[offset];
}

WRITE64_HANDLER(model3_palette_w)
{
	tile_memory_write(&palette_ram, offset, data, mem_mask);
}

READ64_HANDLER(model3_vid_reg_r)
{
	switch (offset) {
	case 0x00 / 8 : return vid_reg0;
	case 0x08 / 8 : return ~(UINT64)0; /* unknown */
	case 0x20 / 8 : return (UINT64)layer_control << 48;
	case 0x40 / 8 : return ((UINT64)layer_offset[0] << 32) | layer_offset[1];
	default : logerror("model3_vid_reg_r: %02X\n", offset * 8); break;
	}
	return 0;
}

WRITE64_HANDLER(model3_vid_reg_w)
{
	switch (offset) {
	case 0x00 / 8 :
		vid_reg0 = data;
		break;
	case 0x08 / 8 :
		if (!(mem_mask & U64(0xffffffff00000000)))
			flip_line = model3_swap32(data >> 32) & 0x1ff;
		break;
	case 0x10 / 8 : /* vertical blanking interrupt acknowledge */
		if (!(mem_mask & U64(0xff00000000000000)))
			model3_set_irq_line(data >> 56, CLEAR_LINE);
		break;
	case 0x20 / 8 :
		if (!(mem_mask & U64(0xffff000000000000)))
			layer_control = data >> 48;
		break;
	case 0x40 / 8 :
		if (!(mem_mask & U64(0xffffffff00000000)))
			layer_offset[0] = data >> 32;
		if (!(mem_mask & U64(0x00000000ffffffff)))
			layer_offset[1] = data;
		break;
	case 0x60 / 8 :
	case 0x68 / 8 :
		COMBINE_DATA(&layer_scroll[offset - 0x60 / 8]);
		break;
	default :
		logerror("model3_vid_reg_w: %02X = %08X%08X\n", offset * 8, (UINT32)(data >> 32), (UINT32)data);
		break;
	}
}

/**
 * Get the scanline when the Real3D changes the buffer.
 */
int model3_flip_line(void)
{
	return flip_line;
}

/*
 * Log of the writes in the Real3D
 */

#define LOG_COPY_CULLING 0 /* offset, data */
#define LOG_COPY_DISPLAY 1
#define LOG_COPY_POLYGON 2
#define LOG_FIFO 3 /* 0, texture records, that can continue in the next entry */
#define LOG_VROM 4 /* 0, addresses in the VROM of texture records for the step 1.0, otherwise groups of three words with address, texture header, and one unknown */
#define LOG_SWAP 0x80 /* the bytes of the words are swapped */

#define LOG_SLOT_MAX 4 /* logs waiting to be applied */
#define LOG_FLUSH (0x400000 / 4) /* apply the log also with the display list not complete */

struct log_entry {
	UINT32 type;
	UINT32 offset;
	UINT32 count; /* words that follow */
};
#define LOG_ENTRY_SIZE (sizeof(struct log_entry) / sizeof(UINT32))

struct log_slot {
	UINT32* data;
	unsigned size, max; /* words */
	unsigned last; /* position of the last entry, valid if the size is not 0 */
	int complete; /* the display list is complete */
	unsigned id; /* function that applies it */
	int busy;
};

static struct log_slot log_slot[LOG_SLOT_MAX];
static unsigned log_index;

static UINT32* log_add(struct log_slot* log, UINT32 type, UINT32 offset, unsigned count)
{
	struct log_entry* entry;

	if (log->size + LOG_ENTRY_SIZE + count > log->max) {
		log->max = MAX(log->max * 2, log->size + LOG_ENTRY_SIZE + count);
		log->max = MAX(log->max, 0x40000);
		log->data = realloc(log->data, log->max * sizeof(UINT32));
		if (!log->data)
			fatalerror("Out of memory for the Model 3 video\n");
	}
	if (log->size) {
		/* join the consecutive writes */
		entry = (struct log_entry*)&log->data[log->last];
		if (entry->type == type && entry->offset + entry->count == offset) {
			UINT32* data = &log->data[log->size];
			entry->count += count;
			log->size += count;
			return data;
		}
	}
	log->last = log->size;
	entry = (struct log_entry*)&log->data[log->size];
	entry->type = type;
	entry->offset = offset;
	entry->count = count;
	log->size += LOG_ENTRY_SIZE + count;
	return &log->data[log->size - count];
}

/*
 * Memory of the Real3D, owned by the asynchronous thread
 */

#define FIFO_SIZE (0x100000 / 4)

static struct m3_memory memory;
static UINT32* texture_fifo;
static UINT32 texture_fifo_count;

/* incremented with each new display list, used by the asynchronous thread */
static unsigned display_generation;

/* if the 3D is drawn by OpenGL */
static int gl_active;

/* order of the texels in the blocks of 8x8 */
static const UINT8 texture_order16[64] =
{
	1, 0, 5, 4, 9, 8, 13, 12,
	3, 2, 7, 6, 11, 10, 15, 14,
	17, 16, 21, 20, 25, 24, 29, 28,
	19, 18, 23, 22, 27, 26, 31, 30,
	33, 32, 37, 36, 41, 40, 45, 44,
	35, 34, 39, 38, 43, 42, 47, 46,
	49, 48, 53, 52, 57, 56, 61, 60,
	51, 50, 55, 54, 59, 58, 63, 62
};

/* order of the pairs of 8 bit texels in the blocks of 8x8 */
static const UINT8 texture_order8[32] =
{
	1, 3, 5, 7,
	0, 2, 4, 6,
	9, 11, 13, 15,
	8, 10, 12, 14,
	17, 19, 21, 23,
	16, 18, 20, 22,
	25, 27, 29, 31,
	24, 26, 28, 30
};

/**
 * Copy a block with a side smaller than 8 texels, found only in the smallest
 * mipmaps. The order of the texels is the same of the bigger blocks, made of
 * squares of 2x2 texels.
 */
static void texture_write_small(UINT16* out, int width, int height, int depth16, UINT16 mask, const UINT16* data)
{
	int x, y;

	for (y = 0; y < height; ++y, out += M3_SHEET_WIDTH)
		for (x = 0; x < width; ++x) {
			int square = (y / 2) * (width / 2) + x / 2;
			if (depth16)
				out[x] = data[square * 4 + (y & 1) * 2 + (~x & 1)];
			else {
				UINT16 texel = data[square * 2 + (~y & 1)];
				texel = (x & 1 ? texel & 0xff : texel >> 8) * 0x101;
				out[x] = (out[x] & ~mask) | (texel & mask);
			}
		}
}

/**
 * Copy a texture in the sheet, returns the number of 16 bit words used.
 * The mask selects the bytes to write with the 8 bit textures.
 */
static unsigned texture_write(int page, int xpos, int ypos, int width, int height, int depth16, UINT16 mask, const UINT16* data, const UINT16* data_end)
{
	const UINT16* begin = data;
	int block_width = MIN(width, 8);
	int block_height = MIN(height, 8);
	int block_size = block_width * block_height / (depth16 ? 1 : 2);
	int x, y, i, j;

	if (xpos + width > M3_SHEET_WIDTH || ypos + height > M3_SHEET_HEIGHT)
		return 0;
	for (y = ypos; y < ypos + height; y += 8)
		for (x = xpos; x < xpos + width; x += 8) {
			UINT16* out = &memory.sheet[page][y * M3_SHEET_WIDTH + x];
			if (data + block_size > data_end)
				return 0;
			if (block_width < 8 || block_height < 8) {
				texture_write_small(out, block_width, block_height, depth16, mask, data);
				data += block_size;
			} else if (depth16) {
				for (i = 0; i < 64; i += 8, out += M3_SHEET_WIDTH)
					for (j = 0; j < 8; ++j)
						out[j] = data[texture_order16[i + j]];
				data += 64;
			} else {
				for (i = 0; i < 32; i += 4, out += M3_SHEET_WIDTH)
					for (j = 0; j < 8; ++j) {
						UINT16 texel = data[texture_order8[i + j / 2]];
						texel = (j & 1 ? texel & 0xff : texel >> 8) * 0x101;
						out[j] = (out[j] & ~mask) | (texel & mask);
					}
				data += 32;
			}
		}
	if (gl_active)
		m3_gl_texture_changed(page, xpos, ypos, width, height);
	else
		m3_texture_changed(page, xpos, ypos, width, height);
	return data - begin;
}

/**
 * Load a texture in the sheets.
 */
static void texture_load(UINT32 header, const UINT32* data, const UINT32* data_end)
{
	const UINT16* in = (const UINT16*)data;
	const UINT16* in_end = (const UINT16*)data_end;
	int width = 32 << ((header >> 14) & 7);
	int height = 32 << ((header >> 17) & 7);
	int x = (header & 0x3f) * 32;
	int y = ((header >> 7) & 0x1f) * 32;
	int page = (header >> 20) & 1;
	int depth16 = (header >> 23) & 1;
	UINT16 mask = (header & 0x400000 ? 0xff00 : 0) | (header & 0x200000 ? 0x00ff : 0);
	int type = header >> 24;
	int level = 0;

	switch (type) {
	case 0x00 : /* with mipmaps */
	case 0x01 : /* without mipmaps */
		in += texture_write(page, x, y, width, height, depth16, mask, in, in_end);
		if (type != 0)
			break;
		level = 1;
	/* fallthrough */
	case 0x02 : /* only mipmaps */
		for (level = 1; width > 2 && height > 2; ++level) {
			unsigned size;
			width /= 2;
			height /= 2;
			size = texture_write(page, m3_mipmap_x(x, level), m3_mipmap_y(y, level), width, height, depth16, mask, in, in_end);
			if (!size)
				break;
			in += size;
		}
		break;
	case 0x80 : /* gamma table */
		break;
	default :
		logerror("model3: unknown texture type %02X\n", type);
		break;
	}
}

/**
 * Get the number of words of a texture record, with the ones of the length and of the header.
 */
INLINE UINT32 texture_record_words(UINT32 length)
{
	return (length / 2 + 2) / 4;
}

/**
 * Load the textures in the FIFO.
 */
static void texture_fifo_flush(void)
{
	unsigned i = 0;

	while (texture_fifo_count - i >= 2) {
		unsigned length = texture_record_words(texture_fifo[i]);

		/* the last record may be one word short (srally2) */
		if (length < 2 || length > texture_fifo_count - i + 1)
			break;
		texture_load(texture_fifo[i + 1], &texture_fifo[i + 2], &texture_fifo[i + length]);
		i += length;
	}
	texture_fifo_count = 0;
}

static void texture_fifo_add(const UINT32* data, unsigned count)
{
	count = MIN(count, FIFO_SIZE - texture_fifo_count);
	memcpy(texture_fifo + texture_fifo_count, data, count * sizeof(UINT32));
	texture_fifo_count += count;
}

static void texture_vrom_add(const UINT32* data, unsigned count)
{
	unsigned i;

	if (model3_step == 0x10) {
		for (i = 0; i < count; ++i) {
			UINT32 address = data[i] & 0xffffff;
			UINT32 length = texture_record_words(memory.vrom[address]);
			texture_fifo_add(memory.vrom + address, MIN(length, M3_VROM_SIZE - address));
		}
	} else {
		for (i = 0; i + 1 < count; i += 3) {
			UINT32 address = data[i] & 0xffffff;
			if (address < M3_POLYGON_SIZE)
				texture_load(data[i + 1], memory.polygon + address, memory.polygon + M3_POLYGON_SIZE);
			else
				texture_load(data[i + 1], memory.vrom + address, memory.vrom + M3_VROM_SIZE);
		}
	}
}

/**
 * Apply a log. It runs in the asynchronous thread.
 */
static void log_apply(void* arg)
{
	struct log_slot* log = arg;
	unsigned position = 0;
	unsigned i;

	while (position < log->size) {
		const struct log_entry* entry = (const struct log_entry*)&log->data[position];
		UINT32* data = &log->data[position + LOG_ENTRY_SIZE];
		UINT32* out;
		UINT32 mask;

		if (entry->type & LOG_SWAP)
			for (i = 0; i < entry->count; ++i)
				data[i] = model3_swap32(data[i]);

		out = 0;
		mask = 0;
		switch (entry->type & ~LOG_SWAP) {
		case LOG_COPY_CULLING :
			out = memory.culling;
			mask = M3_CULLING_SIZE - 1;
			break;
		case LOG_COPY_DISPLAY :
			out = memory.display;
			mask = M3_DISPLAY_SIZE - 1;
			break;
		case LOG_COPY_POLYGON :
			out = memory.polygon;
			mask = M3_POLYGON_SIZE - 1;
			break;
		case LOG_FIFO :
			texture_fifo_add(data, entry->count);
			break;
		case LOG_VROM :
			texture_vrom_add(data, entry->count);
			break;
		}
		if (out)
			for (i = 0; i < entry->count; ++i)
				out[(entry->offset + i) & mask] = data[i];
		position += LOG_ENTRY_SIZE + entry->count;
	}
	if (log->complete) {
		texture_fifo_flush();
		++display_generation;
	}
}

/**
 * Pass the current log to the asynchronous thread, and start a new one.
 */
static void log_submit(int complete)
{
	struct log_slot* log = &log_slot[log_index];

	log->complete = complete;
	log->busy = 1;
	log->id = osd_async_run(log_apply, log);

	log_index = (log_index + 1) % LOG_SLOT_MAX;
	log = &log_slot[log_index];
	if (log->busy)
		osd_async_wait(log->id);
	log->busy = 0;
	log->size = 0;
}

INLINE void real3d_write(UINT32 type, offs_t offset, UINT64 data, UINT64 mem_mask)
{
	struct log_slot* log = &log_slot[log_index];

	if (!(mem_mask & U64(0xffffffff00000000)))
		*log_add(log, type | LOG_SWAP, offset * 2, 1) = data >> 32;
	if (!(mem_mask & U64(0x00000000ffffffff)))
		*log_add(log, type | LOG_SWAP, offset * 2 + 1, 1) = (UINT32)data;
}

WRITE64_HANDLER(model3_real3d_display_list_w)
{
	real3d_write(LOG_COPY_DISPLAY, offset, data, mem_mask);
}

WRITE64_HANDLER(model3_real3d_culling_ram_w)
{
	real3d_write(LOG_COPY_CULLING, offset, data, mem_mask);
}

WRITE64_HANDLER(model3_real3d_polygon_ram_w)
{
	real3d_write(LOG_COPY_POLYGON, offset, data, mem_mask);
}

/**
 * Copy from the memory of the PowerPC, usually the work RAM, sometimes the ROM,
 * to the Real3D.
 */
void model3_real3d_dma(UINT32 src, UINT32 dst, int length, int byteswap)
{
	const UINT32* ram = (const UINT32*)model3_work_ram;
	struct log_slot* log = &log_slot[log_index];
	UINT32 offset = (dst & 0xffffff) / 4;
	UINT32 type;
	UINT32* data;
	int words = length / 4;
	int i;

	switch (dst >> 24) {
	case 0x88 : /* the display list is complete */
		log_submit(1);
		return;
	case 0x8c :
		type = LOG_COPY_CULLING;
		break;
	case 0x8e :
		type = LOG_COPY_DISPLAY;
		break;
	case 0x98 :
		type = LOG_COPY_POLYGON;
		break;
	case 0x90 : /* VROM texture port */
		type = LOG_VROM;
		offset = 0;
		break;
	case 0x94 : /* texture FIFO */
		type = LOG_FIFO;
		offset = 0;
		break;
	default : /* 0x9c, buffer configuration */
		return;
	}

	data = log_add(log, byteswap ? type | LOG_SWAP : type, offset, words);
	if (src < 0x800000)
		for (i = 0; i < words; ++i, src += 4)
			data[i] = ram[DWORD_XOR_BE(src & 0x7ffffc) / 4];
	else
		for (i = 0; i < words; ++i, src += 4)
			data[i] = program_read_dword_64be(src);
	if (log->size > LOG_FLUSH)
		log_submit(0);
}

WRITE64_HANDLER(model3_real3d_cmd_w)
{
	if (!(mem_mask & U64(0xffffffff00000000)))
		log_submit(1);
}

/*
 * Drawing, in the asynchronous thread
 */

#define BAND_MAX 64
#define FRAME_STRIDE 512 /* also with the margin for the SIMD reads */

/* state copied at each frame */
static struct {
	unsigned id;
	mame_bitmap* bitmap;
	rectangle clip;
	int accurate;
	UINT16 control;
	UINT32 scroll[4];
	UINT32 offset[2];
	int palette_changed;
	int gun_x[2], gun_y[2]; /* light gun crosshairs, not visible if negative */
	int layer_changed; /* something of the tilemaps, with OpenGL */
	int fog_light; /* fog over the tilemaps, with OpenGL */
	UINT32 fog_color;
} job;

static struct m3_frame frame;
static UINT32* frame_color;
static float* frame_depth;
static unsigned frame_generation; /* display list of the frame */

/* colors of the two pairs of layers, 0 if transparent */
static UINT32 palette[2][PALETTE_SIZE / 4];

static void palette_update(void)
{
	const UINT32* in = (const UINT32*)palette_ram.copy;
	int pair, i, j;

	for (pair = 0; pair < 2; ++pair) {
		int offset[3];
		/* the offset is a signed byte, with half of the resolution */
		for (j = 0; j < 3; ++j)
			offset[j] = (INT8)(job.offset[pair] >> (24 - j * 8)) * 2;
		for (i = 0; i < PALETTE_SIZE / 4; ++i) {
			UINT32 data = model3_swap32(in[i ^ 1]);
			UINT32 color = 0;
			if (!(data & 0x8000)) {
				color = 0xff;
				for (j = 0; j < 3; ++j) {
					int c = ((data >> (j * 5)) & 0x1f) * 255 / 31 + offset[j];
					color = (color << 8) | (c < 0 ? 0 : c > 255 ? 255 : c);
				}
			}
			palette[pair][i] = color;
		}
	}
}

/**
 * Draw a part of a line of a layer.
 */
static void layer_strip(UINT32* out, int layer, int x, int y, int count)
{
	const UINT32* colors = palette[layer / 2];
	const UINT16* tiles = (const UINT16*)tile_ram.copy + layer * 0x1000 + (y >> 3) * 64;
	int depth4 = (job.control >> (4 + layer)) & 1;
	int i;

	while (count > 0) {
		int column = (x >> 3) & 0x3f;
		int first = x & 7;
		int size = MIN(8 - first, count);
		UINT16 tile = tiles[column ^ 2];
		unsigned address;
		const UINT8* pattern;

		tile = (tile >> 8) | (tile << 8);
		address = (((tile << 1) & 0x7ffe) | (tile >> 15)) * 32;
		if (depth4) {
			const UINT32* color = colors + (tile & 0x7ff0);
			UINT32 bits;
			/* the memory is made of 64 bit big endian words */
			bits = model3_swap32(*(const UINT32*)(char_ram.copy + address + ((y & 7) ^ 1) * 4));
			bits <<= first * 4;
			for (i = 0; i < size; ++i, bits <<= 4) {
				UINT32 c = color[bits >> 28];
				if (c)
					out[i] = c;
			}
		} else {
			const UINT32* color = colors + (tile & 0x7f00);
			pattern = char_ram.copy + (address & ~63) + (y & 7) * 8;
			for (i = 0; i < size; ++i) {
				UINT32 c = color[pattern[(first + i) ^ 4]];
				if (c)
					out[i] = c;
			}
		}
		out += size;
		x += size;
		count -= size;
	}
}

/**
 * Draw a line of the layers with a priority.
 */
static void layer_line(UINT32* out, int y, int priority)
{
	int pair;

	for (pair = 1; pair >= 0; --pair) {
		UINT32 mask = model3_swap32(((const UINT32*)(char_ram.copy + MASK_OFFSET))[y ^ 1]);
		int visible[2], x[2];
		int i, start;

		mask = pair ? mask & 0xffff : mask >> 16;
		for (i = 0; i < 2; ++i) {
			int layer = pair * 2 + i;
			UINT32 scroll = job.scroll[layer];
			visible[i] = (scroll & 0x80000000) && ((job.control >> layer) & 1) == priority;
			if (scroll & 0x8000) {
				UINT16 line = ((const UINT16*)(char_ram.copy + SCROLL_OFFSET))[(layer * 0x200 + y) ^ 3];
				x[i] = (line >> 8) | ((line & 0xff) << 8);
			} else
				x[i] = scroll;
		}
		if (!visible[0] && !visible[1])
			continue;
		for (start = 0; start < M3_WIDTH; ) {
			int layer = !((mask >> (15 - start / 32)) & 1);
			int end = start + 32;
			/* join the strips of the same layer */
			while (end < M3_WIDTH && (int)((mask >> (15 - end / 32)) & 1) != layer)
				end += 32;
			end = MIN(end, M3_WIDTH);
			if (visible[layer]) {
				int number = pair * 2 + layer;
				layer_strip(out + start, number, x[layer] + start, (y + (job.scroll[number] >> 16)) & 0x1ff, end - start);
			}
			start = end;
		}
	}
}

/**
 * Get the fog over the tilemaps, as a color already multiplied by its alpha,
 * and the light that remains to them, from 0 to 256.
 */
static int fog_get(UINT32* color)
{
	unsigned i;

	*color = 0;
	if (display_generation == 0)
		return 256;
	/* used if some viewport with the same color has also the fog enabled */
	for (i = 0; i < frame.view_count; ++i) {
		const struct m3_view* view = &frame.view[i];
		if (view->scroll_fog > 0 && view->fog_enabled) {
			*color = MAKE_RGB((int)(view->fog_color[0] * view->scroll_fog), (int)(view->fog_color[1] * view->scroll_fog), (int)(view->fog_color[2] * view->scroll_fog));
			return (int)((1 - view->scroll_fog) * 256);
		}
	}
	return 256;
}

/**
 * Draw a line of the tilemaps under the 3D.
 */
static void background_line(UINT32* line, int y, int fog_light, UINT32 fog_color)
{
	int x;

	memset(line, 0, M3_WIDTH * sizeof(UINT32));
	layer_line(line, y, 0);
	if (fog_light != 256)
		for (x = 0; x < M3_WIDTH; ++x) {
			UINT32 c = line[x];
			UINT32 rb = ((c & 0xff00ff) * fog_light >> 8) & 0xff00ff;
			UINT32 g = ((c & 0x00ff00) * fog_light >> 8) & 0x00ff00;
			line[x] = (rb | g) + fog_color;
		}
}

/**
 * Draw a line of the screen.
 */
static void screen_line(int y, int fog_light, UINT32 fog_color)
{
	UINT32 line[M3_WIDTH];
	UINT32* out = (UINT32*)job.bitmap->line[y];
	const UINT32* in = frame_color + y * FRAME_STRIDE;
	int x;

	background_line(line, y, fog_light, fog_color);
	/* the 3D is already multiplied by its alpha */
	for (x = 0; x < M3_WIDTH; ++x) {
		UINT32 c = in[x];
		UINT32 a = c >> 24;
		if (a == 0xff)
			line[x] = c;
		else if (a) {
			UINT32 b = line[x];
			a = 256 - (a + (a >> 7));
			line[x] = c + ((((b & 0xff00ff) * a >> 8) & 0xff00ff) | (((b & 0x00ff00) * a >> 8) & 0x00ff00));
		}
	}
	layer_line(line, y, 1);
	for (x = job.clip.min_x; x <= job.clip.max_x; ++x)
		out[x] = line[x] & 0xffffff;
}

/**
 * Draw the screen. It runs in the asynchronous thread, and it uses only the
 * state in job, the copies of the memory, and what is in the log applied.
 */
static void screen_draw(void* arg)
{
	int render = frame_generation != display_generation;
	int count = 1;
	int layer_changed = 0;
	int fog_light;
	UINT32 fog_color;
	int i;

	(void)arg;

	if (job.palette_changed)
		palette_update();
	if (render) {
		m3_geometry(&frame, &memory, model3_step, model3_light_unclamped);
		if (!gl_active)
			m3_raster_prepare(&frame, &memory, job.accurate);
		frame_generation = display_generation;
	}
	fog_light = fog_get(&fog_color);
	if (gl_active) {
		/* the tilemaps don't change often */
		layer_changed = job.layer_changed || fog_light != job.fog_light || fog_color != job.fog_color;
		job.fog_light = fog_light;
		job.fog_color = fog_color;
	}

#ifdef _OPENMP
	/* more bands than threads, as the polygons aren't distributed uniformly */
	if (omp_get_max_threads() > 1)
		count = MIN(omp_get_max_threads() * 6, BAND_MAX);
#pragma omp parallel for schedule(dynamic)
#endif
	for (i = 0; i < count; ++i) {
		int min_y = M3_HEIGHT * i / count;
		int max_y = M3_HEIGHT * (i + 1) / count - 1;
		int y;
		if (gl_active) {
			for (y = min_y; layer_changed && y <= max_y; ++y) {
				background_line(m3_gl_layer(0) + y * M3_WIDTH, y, fog_light, fog_color);
				memset(m3_gl_layer(1) + y * M3_WIDTH, 0, M3_WIDTH * sizeof(UINT32));
				layer_line(m3_gl_layer(1) + y * M3_WIDTH, y, 1);
			}
			continue;
		}
		if (render)
			m3_raster_band(&frame, min_y, max_y, frame_color, frame_depth, FRAME_STRIDE);
		for (y = MAX(min_y, job.clip.min_y); y <= MIN(max_y, job.clip.max_y); ++y)
			screen_line(y, fog_light, fog_color);
	}

	if (gl_active) {
		m3_gl_prepare(&frame, &memory, render, layer_changed);
		return;
	}
	for (i = 0; i < 2; ++i)
		if (job.gun_x[i] >= 0)
			draw_crosshair(job.bitmap, job.gun_x[i], job.gun_y[i], &job.clip, i);
}

/*
 * Video
 */

static void tile_memory_start(struct tile_memory* ram, unsigned size)
{
	ram->size = size;
	ram->data = auto_malloc(size);
	ram->copy = auto_malloc(size);
	memset(ram->data, 0, size);
	memset(ram->copy, 0, size);
	memset(ram->dirty, 1, sizeof(ram->dirty));
}

/**
 * Copy the pages changed, returns if there are some.
 */
static int tile_memory_copy(struct tile_memory* ram)
{
	unsigned i;
	int changed = 0;

	for (i = 0; i < ram->size >> PAGE_SHIFT; ++i)
		if (ram->dirty[i]) {
			memcpy(ram->copy + (i << PAGE_SHIFT), (UINT8*)ram->data + (i << PAGE_SHIFT), 1 << PAGE_SHIFT);
			ram->dirty[i] = 0;
			changed = 1;
		}
	return changed;
}

/**
 * Complete the pending work before saving, as the memory is modified by the
 * asynchronous thread.
 */
static void model3_presave(void)
{
	log_submit(0);
	osd_async_drain();
}

static void model3_postload(void)
{
	int i;

	log_slot[log_index].size = 0;
	memset(char_ram.dirty, 1, sizeof(char_ram.dirty));
	memset(tile_ram.dirty, 1, sizeof(tile_ram.dirty));
	memset(palette_ram.dirty, 1, sizeof(palette_ram.dirty));
	for (i = 0; i < 2; ++i) {
		m3_texture_changed(i, 0, 0, M3_SHEET_WIDTH, M3_SHEET_HEIGHT);
		m3_gl_texture_changed(i, 0, 0, M3_SHEET_WIDTH, M3_SHEET_HEIGHT);
	}
	++display_generation;
}

VIDEO_START(model3)
{
	int i;

	tile_memory_start(&char_ram, CHAR_SIZE);
	tile_memory_start(&tile_ram, TILE_SIZE);
	tile_memory_start(&palette_ram, PALETTE_SIZE);
	flip_line = 239;

	memory.culling = auto_malloc((M3_CULLING_SIZE + 64) * sizeof(UINT32));
	memory.display = auto_malloc((M3_DISPLAY_SIZE + 64) * sizeof(UINT32));
	memory.polygon = auto_malloc(M3_POLYGON_SIZE * sizeof(UINT32));
	memory.vrom = model3_vrom;
	memset(memory.culling, 0, (M3_CULLING_SIZE + 64) * sizeof(UINT32));
	memset(memory.display, 0, (M3_DISPLAY_SIZE + 64) * sizeof(UINT32));
	memset(memory.polygon, 0, M3_POLYGON_SIZE * sizeof(UINT32));
	for (i = 0; i < 2; ++i) {
		memory.sheet[i] = auto_malloc(M3_SHEET_WIDTH * M3_SHEET_HEIGHT * sizeof(UINT16));
		memset(memory.sheet[i], 0, M3_SHEET_WIDTH * M3_SHEET_HEIGHT * sizeof(UINT16));
	}
	texture_fifo = auto_malloc(FIFO_SIZE * sizeof(UINT32));
	texture_fifo_count = 0;

	frame_color = auto_malloc(FRAME_STRIDE * M3_HEIGHT * sizeof(UINT32));
	frame_depth = auto_malloc(FRAME_STRIDE * M3_HEIGHT * sizeof(float));
	memset(frame_color, 0, FRAME_STRIDE * M3_HEIGHT * sizeof(UINT32));

	if (m3_geometry_start() != 0 || m3_raster_start() != 0)
		return 1;

	gl_active = osd_gl_is_active();
	if (gl_active) {
		m3_gl_start();
		add_exit_callback(m3_gl_stop);
	} else
		/* the texture filter changes with options.render_accurate */
		options.render_supported = 1;

	state_save_register_global(vid_reg0);
	state_save_register_global(layer_control);
	state_save_register_global_array(layer_offset);
	state_save_register_global_array(layer_scroll);
	state_save_register_global(flip_line);
	state_save_register_global_pointer(char_ram.data, CHAR_SIZE / 8);
	state_save_register_global_pointer(tile_ram.data, TILE_SIZE / 8);
	state_save_register_global_pointer(palette_ram.data, PALETTE_SIZE / 8);
	state_save_register_global_pointer(memory.culling, M3_CULLING_SIZE);
	state_save_register_global_pointer(memory.display, M3_DISPLAY_SIZE);
	state_save_register_global_pointer(memory.polygon, M3_POLYGON_SIZE);
	state_save_register_global_pointer(memory.sheet[0], M3_SHEET_WIDTH * M3_SHEET_HEIGHT);
	state_save_register_global_pointer(memory.sheet[1], M3_SHEET_WIDTH * M3_SHEET_HEIGHT);
	state_save_register_global_pointer(texture_fifo, FIFO_SIZE);
	state_save_register_global(texture_fifo_count);
	state_save_register_func_presave(model3_presave);
	state_save_register_func_postload(model3_postload);

	return 0;
}

VIDEO_UPDATE(model3)
{
	int changed;
	int i;

	/* the copies of the memory are in use until the previous frame is complete */
	osd_async_wait(job.id);

	changed = tile_memory_copy(&char_ram);
	changed |= tile_memory_copy(&tile_ram);
	job.palette_changed = tile_memory_copy(&palette_ram);
	for (i = 0; i < 2; ++i) {
		UINT32 scroll0 = model3_swap32(layer_scroll[i] >> 32);
		UINT32 scroll1 = model3_swap32(layer_scroll[i]);
		if (job.offset[i] != layer_offset[i])
			job.palette_changed = 1;
		if (job.scroll[i * 2] != scroll0 || job.scroll[i * 2 + 1] != scroll1)
			changed = 1;
		job.offset[i] = layer_offset[i];
		job.scroll[i * 2] = scroll0;
		job.scroll[i * 2 + 1] = scroll1;
	}
	if (job.control != layer_control)
		changed = 1;
	job.control = layer_control;
	job.layer_changed = changed || job.palette_changed;
	job.bitmap = bitmap;
	job.clip = *cliprect;
	job.accurate = options.render_accurate;

	for (i = 0; i < 2; ++i) {
		job.gun_x[i] = -1;
		if (model3_draw_crosshair) {
			job.gun_x[i] = readinputport(13 + i * 2) * M3_WIDTH / 1024;
			job.gun_y[i] = readinputport(14 + i * 2) * M3_HEIGHT / 1024;
		}
		/* with OpenGL the bitmap is over the image */
		if (gl_active && job.gun_x[i] >= 0) {
			draw_crosshair(bitmap, job.gun_x[i], job.gun_y[i], cliprect, i);
			osd_gl_layer_write(0, M3_HEIGHT - 1);
		}
	}

	job.id = osd_async_run(screen_draw, 0);
	video_update_async(job.id);
}

