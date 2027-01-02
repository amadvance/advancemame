// license:LGPL-2.1+
// copyright-holders:David Haywood, Angelo Salese, ElSemi, Andrew Gardner

/*
 * Hyper NeoGeo 64 video
 */

/*
 * Differences from MAME:
 *
 * - The 3D lists are queued and drawn at the screen update, instead of when the
 *   game sends them, to skip the drawing in the skipped frames. As in MAME, the
 *   image is cleared only after the swap requested by the game.
 * - The frame is drawn in the OSD async thread (osd_async_run) from a copy of
 *   the registers, while the emulation continues. The layers are mixed in
 *   parallel, in bands of rows.
 * - The triangles are drawn while they are decoded, without keeping a list of
 *   them, and the clip is skipped for the ones completely inside.
 * - The change of the animated tiles redraws only the tiles that use it, and
 *   the lines of the tilemaps are drawn here, without tilemap_draw_roz().
 */

#include "driver.h"
#include "includes/hng64.h"
#include "polylgcy.h"
#include "osdepend.h"

#include <math.h>
#define BITMAP_ADDR16(bitmap, y, x) (&((UINT16*)(bitmap)->line[y])[x])
#define BITMAP_ADDR32(bitmap, y, x) (&((UINT32*)(bitmap)->line[y])[x])

UINT32 hng64_packets[HNG64_MAX_PACKETS][8];
unsigned hng64_packet_count;

UINT32* hng64_videoram;

UINT32* hng64_spriteram, * hng64_spriteregs;
UINT32* hng64_videoregs;

UINT32* hng64_tcram;
UINT8 hng64_texture_wrap[32];
UINT32* hng64_fbregs;
int hng64_roadedge_3d, hng64_samurai_3d;

static void matmul4(float* product, const float* a, const float* b);
static void vecmatmul4(float* product, const float* a, const float* b);

static float uToF(UINT16 input);
static void SetIdentity(float* matrix);

static float* depthBuffer;
static UINT16* hng64_3d_buffer;
static const UINT8* hng64_texture_rom;
static poly_manager* hng64_poly;

#define WORD_AT(buffer, offset) (((const UINT16*)(buffer))[(offset) / 2])

static mame_bitmap* hng64_sprite_bitmap, * hng64_sprite_depth;
static unsigned hng64_sprite_groups;
static int hng64_3d_clear;

/* bands of rows mixed in parallel */
#define HNG64_BANDS 8

#define HNG64_SPRITES (0xc000 / 32)

/*
 * Frame to draw. It's drawn in the async thread while the emulation goes on,
 * so here there is a copy of all what the CPU can write.
 */
static struct {
	unsigned id;
	mame_bitmap* bitmap;
	rectangle clip;
	UINT32 spriteram[0xc000 / 4];
	UINT32 spriteregs[2];
	UINT32 videoregs[13];
	UINT32 tcram[0x60 / 4];
	UINT32 fbregs[4];
	UINT32 scroll[0x10000]; /* only the rows used by the layers */
	mame_bitmap* pixmap[4]; /* tiles of the layers, 0 for a disabled layer */
	pen_t pens[0x1000];
	pen_t black;
	UINT8 texture_wrap[32];
	UINT32 packets[HNG64_MAX_PACKETS][8];
	unsigned packet_count;
	int clear; /* clear the 3D image before drawing */
} job;

/* sprites to draw, with their rows */
static struct {
	unsigned entry;
	int min_y, max_y;
} hng64_sprite_list[HNG64_SPRITES];
static unsigned hng64_sprite_count;

/**
 * Wait for the drawing of the last frame, before changing what it uses
 */
static void hng64_frame_wait(void)
{
	osd_async_wait(job.id);
	job.id = 0;
}

static int hng64_sprite_position(UINT32 raw)
{
	unsigned pos = raw & 0x3ff;
	return (pos & 0x200) ? (int)pos - 0x400 : pos;
}

static void hng64_list_sprites(void)
{
	const int reverse_z = (job.spriteregs[0] & 0x01000000) != 0;
	const unsigned zoom_shift = job.spriteregs[0] & 0x08000000 ? 4 : 8;
	unsigned entry, next;

	hng64_sprite_count = 0;
	for (entry = 0; entry < HNG64_SPRITES; entry = next) {
		const UINT32* sprite = job.spriteram + entry * 8;
		unsigned cols = ((sprite[2] >> 4) & 15) + 1;
		unsigned rows = (sprite[2] & 15) + 1;
		unsigned dx = (sprite[1] & 0xffff) << zoom_shift;
		unsigned dy = (sprite[1] >> 16) << zoom_shift;
		int min_y, max_y;

		next = entry + ((sprite[2] & 0x100) ? cols * rows : 1);
		if (!dx || !dy || (!reverse_z && !(sprite[2] & 0x7ff0000)))
			continue;

		min_y = hng64_sprite_position((sprite[0] >> 16) + (job.spriteregs[1] >> 16));
		max_y = min_y + (int)(((rows << 20) + dy - 1) / dy) - 1;
		if (min_y > job.clip.max_y || max_y < job.clip.min_y)
			continue;

		hng64_sprite_list[hng64_sprite_count].entry = entry;
		hng64_sprite_list[hng64_sprite_count].min_y = min_y;
		hng64_sprite_list[hng64_sprite_count].max_y = max_y;
		++hng64_sprite_count;
	}
}

/**
 * Draw the sprites in their bitmap, returning the mask of the groups found
 */
static unsigned hng64_draw_sprites(const rectangle* clip)
{
	const int reverse_z = (job.spriteregs[0] & 0x01000000) != 0;
	const int four_bit = (job.spriteregs[0] & 0x00800000) != 0;
	const unsigned zoom_shift = job.spriteregs[0] & 0x08000000 ? 4 : 8;
	const gfx_element* gfx = Machine->gfx[four_bit ? 4 : 5];
	unsigned groups = 0;
	unsigned i;

	fillbitmap(hng64_sprite_bitmap, 0, clip);
	fillbitmap(hng64_sprite_depth, reverse_z ? 0x7ff : 0, clip);

	for (i = 0; i < hng64_sprite_count; ++i) {
		const unsigned entry = hng64_sprite_list[i].entry;
		const int y0 = hng64_sprite_list[i].min_y;
		const UINT32* sprite = job.spriteram + entry * 8;
		unsigned flag = sprite[4];
		unsigned z = (sprite[2] >> 16) & 0x7ff;
		unsigned cols = ((sprite[2] >> 4) & 15) + 1;
		unsigned rows = (sprite[2] & 15) + 1;
		int chained = (sprite[2] & 0x100) != 0;
		unsigned dx = (sprite[1] & 0xffff) << zoom_shift;
		unsigned dy = (sprite[1] >> 16) << zoom_shift;
		int x0 = hng64_sprite_position((sprite[0] & 0xffff) + (job.spriteregs[1] & 0xffff));
		unsigned mosaic = (flag >> 28) + 1;
		unsigned attribute = (flag >> 8) & 0xf000;
		int max_x = MIN(x0 + (int)(((cols << 20) + dx - 1) / dx) - 1, clip->max_x);
		int max_y = MIN(hng64_sprite_list[i].max_y, clip->max_y);
		int x, y;

		for (y = MAX(y0, clip->min_y); y <= max_y; ++y) {
			UINT16* pixels = (UINT16*)hng64_sprite_bitmap->line[y];
			UINT16* depth = (UINT16*)hng64_sprite_depth->line[y];
			unsigned sy = (((y - y0) / mosaic) * mosaic * dy) >> 16;
			unsigned last_tile = ~0;
			const UINT8* row = 0;
			unsigned base = 0;

			if (flag & 0x01000000)
				sy = rows * 16 - 1 - sy;

			for (x = MAX(x0, clip->min_x); x <= max_x; ++x) {
				unsigned sx = x - x0;
				unsigned tile_index, pen;

				if ((flag & 0x04000000) && ((x ^ y) & 1))
					continue;
				if (reverse_z ? z >= depth[x] : z < depth[x])
					continue;

				if (mosaic > 1)
					sx -= sx % mosaic;
				sx = (sx * dx) >> 16;
				if (flag & 0x02000000)
					sx = cols * 16 - 1 - sx;

				tile_index = (sy >> 4) * cols + (sx >> 4);
				if (tile_index != last_tile) {
					last_tile = tile_index;
					if (chained && entry + tile_index >= HNG64_SPRITES)
						row = 0;
					else {
						const UINT32* tile = sprite + (chained ? tile_index * 8 : 0);
						unsigned code = tile[4] & 0x7ffff;
						unsigned color = (tile[3] >> 16) & 0xff;
						if (!four_bit) {
							code >>= 1;
							color &= 0xf;
						}
						if (!chained)
							code += tile_index;
						code %= gfx->total_elements;
						row = gfx->gfxdata + code * gfx->char_modulo + (sy & 15) * gfx->line_modulo;
						base = color * gfx->color_granularity;
					}
				}
				if (!row)
					continue;

				if (gfx->flags & GFX_PACKED)
					pen = (row[(sx & 15) / 2] >> ((sx & 1) * 4)) & 15;
				else
					pen = row[sx & 15];
				if (pen) {
					pixels[x] = (base + pen) | attribute;
					groups |= 1 << ((flag >> 20) & 7);
					depth[x] = z;
				}
			}
		}
	}

	return groups;
}

static void hng64_mix_sprites(mame_bitmap* bitmap, const rectangle* clip, unsigned group)
{
	int x, y;
	int alpha = job.tcram[0x4c / 4] & 0x10000;

	for (y = clip->min_y; y <= clip->max_y; ++y) {
		const UINT16* src = (const UINT16*)hng64_sprite_bitmap->line[y];
		UINT32* dst = (UINT32*)bitmap->line[y];
		for (x = clip->min_x; x <= clip->max_x; ++x) {
			UINT16 pixel = src[x];
			UINT32 color;
			if ((pixel & 0x7000) != group || !(pixel & 0xfff))
				continue;
			color = job.pens[pixel & 0xfff];
			if (pixel & 0x8000) {
				UINT32 old = dst[x];
				if (alpha)
					color = ((color & 0xfefefe) >> 1) + ((old & 0xfefefe) >> 1);
				else
					color = MAKE_RGB(MIN(255, RGB_RED(color) + RGB_RED(old)),
							MIN(255, RGB_GREEN(color) + RGB_GREEN(old)),
							MIN(255, RGB_BLUE(color) + RGB_BLUE(old)));
			}
			dst[x] = color;
		}
	}
}

static void transition_control(mame_bitmap* bitmap, const rectangle* clip)
{
	int i, j;

	INT32 finR, finG, finB;

	INT32 darkR, darkG, darkB;
	INT32 brigR, brigG, brigB;

	if (job.tcram[0x00000007] != 0x00000000 || job.tcram[0x0000000a] != 0x00000000) {
		darkR = (INT32)(job.tcram[0x00000007] & 0xff);
		darkG = (INT32)((job.tcram[0x00000007] >> 8) & 0xff);
		darkB = (INT32)((job.tcram[0x00000007] >> 16) & 0xff);

		brigR = (INT32)(job.tcram[0x0000000a] & 0xff);
		brigG = (INT32)((job.tcram[0x0000000a] >> 8) & 0xff);
		brigB = (INT32)((job.tcram[0x0000000a] >> 16) & 0xff);

		for (j = clip->min_y; j <= MIN(clip->max_y, Machine->visible_area.max_y - 1); j++) {
			for (i = Machine->visible_area.min_x; i < Machine->visible_area.max_x; i++) {
				UINT32* thePixel = BITMAP_ADDR32(bitmap, j, i);

				finR = (INT32)RGB_RED(*thePixel);
				finG = (INT32)RGB_GREEN(*thePixel);
				finB = (INT32)RGB_BLUE(*thePixel);

				if (job.tcram[0x00000007] != 0x00000000) {
					finR -= darkR;
					finG -= darkG;
					finB -= darkB;
				}

				if (job.tcram[0x0000000a] != 0x00000000) {
					finR += brigR;
					finG += brigG;
					finB += brigB;
				}

				if (finR > 255) finR = 255;
				if (finG > 255) finG = 255;
				if (finB > 255) finB = 255;

				if (finR < 0) finR = 0;
				if (finG < 0) finG = 0;
				if (finB < 0) finB = 0;

				*thePixel = MAKE_ARGB(255, (UINT8)finR, (UINT8)finG, (UINT8)finB);
			}
		}
	}
}

#define MAX_ONSCREEN_POLYS (10000)

struct polyVert {
	float clipCoords[4];
	float texCoords[2];
};

/* vertices of a triangle after the clip, one more for each plane, and one of margin */
#define MAX_CLIP_VERTS 10

/* last triangle decoded, the next one can share two of its vertices */
struct triangle {
	float world[3][4];
	float tex[3][2];
	float normal[4];
	UINT16 flat_color;
};

/* data of a triangle used to draw its scanlines */
struct polygon {
	const UINT8* texture; /* 0 for a flat color */
	UINT16 texture_page;
	UINT16 palette_base, flat_color;
	UINT16 scroll_x, scroll_y;
	UINT16 wrap_x, wrap_y;
	UINT8 four_bit;
	UINT8 blend;
};

static int PerformFrustumClip(struct polyVert* vert);

static void DrawShaded(const struct polygon* p, const struct polyVert* vert, int n);

static float projectionMatrix[16], cameraMatrix[16];
static unsigned paletteState, textureScrollX, textureScrollY;
static float modelScale[3];

void hng64_video_reset(void)
{
	hng64_frame_wait();
	SetIdentity(projectionMatrix);
	SetIdentity(cameraMatrix);
	paletteState = textureScrollX = textureScrollY = 0;
	modelScale[0] = modelScale[1] = modelScale[2] = 1.0f;
	hng64_packet_count = 0;
	hng64_3d_clear = 1;
}

static unsigned hng64_decode_triangle(struct triangle* tri, const UINT8* data, unsigned available,
	unsigned command_flags)
{
	unsigned words, vertices, stride, i, axis;
	UINT16 format;
	const UINT16* src;

	if (available < 6)
		return 0;

	format = WORD_AT(data, 0);
	switch (format) {
	case 0x04 : case 0x0e : case 0x24 : case 0x2e :
		words = 24; vertices = 3; stride = 6;
		break;
	case 0x05 : case 0x0f :
		words = 33; vertices = 3; stride = 9;
		break;
	case 0x87 : case 0x97 : case 0xc7 : case 0xd7 :
		words = 15; vertices = 1; stride = 9;
		break;
	case 0x86 : case 0x96 : case 0xb6 : case 0xc6 : case 0xd6 :
		words = 12; vertices = 1; stride = 6;
		break;
	default :
		return 0;
	}
	if (available < words * 2)
		return 0;

	src = (const UINT16*)data + 3;
	if (vertices == 1) {
		/* the vertex 2 is the same of the last triangle */
		memcpy(tri->world[1], tri->world[0], sizeof(tri->world[1]));
		memcpy(tri->tex[1], tri->tex[0], sizeof(tri->tex[1]));
	}

	for (i = 0; i < vertices; ++i, src += stride) {
		float* world = tri->world[i];
		for (axis = 0; axis < 3; ++axis) {
			world[axis] = uToF(src[axis]);
			if (command_flags & 0x0040)
				world[axis] *= modelScale[axis];
		}
		world[3] = 1.0f;
		tri->tex[i][0] = uToF(src[4]);
		tri->tex[i][1] = uToF(src[5]);
		tri->flat_color = src[4] >> 5;
	}

	if (words != 12)
		for (axis = 0; axis < 3; ++axis)
			tri->normal[axis] = uToF(src[axis]);
	tri->normal[3] = 0.0f;
	return words * 2;
}

static void draw3d(void)
{
	int i, k, l, m;
	unsigned packet;

	float modelViewMatrix[16];
	float objectMatrix[16];

	UINT32 numPolys = 0;

	struct triangle tri = { 0 };

	SetIdentity(modelViewMatrix);
	SetIdentity(objectMatrix);

	/*
	 * Without a swap the image must be kept, because the Samurai Shodown 64
	 * games send a new list only every two frames.
	 */
	if (job.clear) {
		memset(hng64_3d_buffer, 0, 512 * 512 * sizeof(*hng64_3d_buffer));
		for (i = 0; i < 512 * 512; ++i)
			depthBuffer[i] = 100.0f;
	}

	for (packet = 0; packet < job.packet_count; ++packet) {
		const UINT32* workingList = job.packets[packet];
		const int i = 0;

		float left, right, top, bottom, near_, far_, screen_z, z_scale;
		UINT8* threeDRoms;
		UINT8* threeDPointer;
		UINT32 threeDOffset;
		UINT32 geometrySize;
		UINT32 size[4];
		UINT32 address[4];
		UINT32 megaOffset;

		switch ((workingList[i + 0] & 0xffff0000) >> 16) {
		case 0x0012 :

			left = uToF(workingList[i + 5] & 0x0000ffff);
			right = uToF((workingList[i + 5] & 0xffff0000) >> 16);
			top = uToF((workingList[i + 6] & 0xffff0000) >> 16);
			bottom = uToF(workingList[i + 6] & 0x0000ffff);
			z_scale = 1.0f + uToF(workingList[i + 2] >> 16);
			screen_z = uToF(workingList[i + 3] >> 16) * z_scale;
			near_ = uToF(workingList[i + 2] & 0xffff) * z_scale;
			if (right == left || top == bottom || screen_z == 2.0f * near_)
				break;
			far_ = -(screen_z * near_) / (screen_z - 2.0f * near_);
			if (far_ == near_)
				break;

			projectionMatrix[0] = (2.0f * screen_z) / (right - left);
			projectionMatrix[1] = 0.0f;
			projectionMatrix[2] = 0.0f;
			projectionMatrix[3] = 0.0f;

			projectionMatrix[4] = 0.0f;
			projectionMatrix[5] = (2.0f * screen_z) / (top - bottom);
			projectionMatrix[6] = 0.0f;
			projectionMatrix[7] = 0.0f;

			projectionMatrix[8] = (right + left) / (right - left);
			projectionMatrix[9] = (top + bottom) / (top - bottom);
			projectionMatrix[10] = -((far_ + near_) / (far_ - near_));
			projectionMatrix[11] = -1.0f;

			projectionMatrix[12] = 0.0f;
			projectionMatrix[13] = 0.0f;
			projectionMatrix[14] = -((2.0f * far_ * near_) / (far_ - near_));
			projectionMatrix[15] = 0.0f;

			break;

		case 0x0001 :

			cameraMatrix[0] = uToF(workingList[i + 0] & 0x0000ffff);
			cameraMatrix[4] = uToF((workingList[i + 1] & 0xffff0000) >> 16);
			cameraMatrix[8] = uToF(workingList[i + 1] & 0x0000ffff);
			cameraMatrix[3] = 0.0f;

			cameraMatrix[1] = uToF((workingList[i + 2] & 0xffff0000) >> 16);
			cameraMatrix[5] = uToF(workingList[i + 2] & 0x0000ffff);
			cameraMatrix[9] = uToF((workingList[i + 3] & 0xffff0000) >> 16);
			cameraMatrix[7] = 0.0f;

			cameraMatrix[2] = uToF(workingList[i + 3] & 0x0000ffff);
			cameraMatrix[6] = uToF((workingList[i + 4] & 0xffff0000) >> 16);
			cameraMatrix[10] = uToF(workingList[i + 4] & 0x0000ffff);
			cameraMatrix[11] = 0.0f;

			cameraMatrix[12] = uToF((workingList[i + 5] & 0xffff0000) >> 16);
			cameraMatrix[13] = uToF(workingList[i + 5] & 0x0000ffff);
			cameraMatrix[14] = uToF((workingList[i + 6] & 0xffff0000) >> 16);
			cameraMatrix[15] = 1.0f;
			break;

		case 0x0010 :

			break;

		case 0x0011 :

			paletteState = (workingList[i + 4] >> 24) & 0x3f;
			textureScrollX = (workingList[i] & 0x3fff) >> 5;
			textureScrollY = (workingList[i + 1] & 0x3fff0000) >> 21;
			modelScale[0] = (workingList[i + 3] & 0xffff) / 256.0f;
			modelScale[1] = (workingList[i + 3] >> 16) / 256.0f;
			modelScale[2] = (workingList[i + 2] & 0xffff) / 256.0f;

			break;

		case 0x0100 :
		case 0x0101 :

			threeDRoms = memory_region(REGION_GFX4);
			geometrySize = memory_region_length(REGION_GFX4);

			if (workingList[i + 1] >= geometrySize / 6)
				break;
			threeDOffset = workingList[i + 1] * 6;

			if (threeDOffset + 22 > geometrySize)
				break;
			threeDPointer = &threeDRoms[threeDOffset];

			objectMatrix[8 ] = uToF(workingList[i + 3] & 0x0000ffff);
			objectMatrix[4 ] = uToF((workingList[i + 4] & 0xffff0000) >> 16);
			objectMatrix[0 ] = uToF(workingList[i + 4] & 0x0000ffff);
			objectMatrix[3] = 0.0f;

			objectMatrix[9 ] = uToF((workingList[i + 5] & 0xffff0000) >> 16);
			objectMatrix[5 ] = uToF(workingList[i + 5] & 0x0000ffff);
			objectMatrix[1 ] = uToF((workingList[i + 6] & 0xffff0000) >> 16);
			objectMatrix[7] = 0.0f;

			objectMatrix[10] = uToF(workingList[i + 6] & 0x0000ffff);
			objectMatrix[6 ] = uToF((workingList[i + 7] & 0xffff0000) >> 16);
			objectMatrix[2 ] = uToF(workingList[i + 7] & 0x0000ffff);
			objectMatrix[11] = 0.0f;

			objectMatrix[12] = uToF((workingList[i + 2] & 0xffff0000) >> 16);
			objectMatrix[13] = uToF(workingList[i + 2] & 0x0000ffff);
			objectMatrix[14] = uToF((workingList[i + 3] & 0xffff0000) >> 16);
			objectMatrix[15] = 1.0f;

			size[0] = WORD_AT(threeDPointer, (6 << 1));
			size[1] = WORD_AT(threeDPointer, (7 << 1));
			size[2] = WORD_AT(threeDPointer, (9 << 1));
			size[3] = WORD_AT(threeDPointer, (10 << 1));

			megaOffset = (WORD_AT(threeDRoms, (threeDOffset + 4))) << 16;
			address[0] = megaOffset | WORD_AT(threeDPointer, (0 << 1));
			address[1] = megaOffset | WORD_AT(threeDPointer, (1 << 1));
			address[2] = megaOffset | WORD_AT(threeDPointer, (3 << 1));
			address[3] = megaOffset | WORD_AT(threeDPointer, (4 << 1));

			SetIdentity(modelViewMatrix);
			if (!hng64_samurai_3d)
				matmul4(modelViewMatrix, modelViewMatrix, cameraMatrix);
			matmul4(modelViewMatrix, modelViewMatrix, objectMatrix);

			for (k = 0; k < 4; k++) {
				UINT64 chunkOffset = (UINT64)address[k] * 6;
				if (chunkOffset >= geometrySize)
					continue;
				threeDPointer = &threeDRoms[chunkOffset];

				for (l = 0; l < size[k]; l++) {

					unsigned chunkLength;
					struct polygon poly;
					struct polyVert vert[MAX_CLIP_VERTS];
					float eye[3][4];
					UINT16 tex;
					unsigned page;
					int n;

					if (numPolys >= MAX_ONSCREEN_POLYS)
						break;

					/* Each geometry record has its own length, including triangle continuations. */
					chunkLength = hng64_decode_triangle(&tri, threeDPointer,
							threeDRoms + geometrySize - threeDPointer, workingList[i] & 0xffff);
					if (!chunkLength)
						break;

					tex = WORD_AT(threeDPointer, 2);
					poly.texture_page = WORD_AT(threeDPointer, 4);
					threeDPointer += chunkLength;
					++numPolys;

					vecmatmul4(eye[0], modelViewMatrix, tri.world[0]);

					if (workingList[i] & 0x10) {
						float normal[4];

						vecmatmul4(normal, modelViewMatrix, tri.normal);
						if (eye[0][0] * normal[0] + eye[0][1] * normal[1] + eye[0][2] * normal[2] >= 0.0f)
							continue;
					}

					vecmatmul4(eye[1], modelViewMatrix, tri.world[1]);
					vecmatmul4(eye[2], modelViewMatrix, tri.world[2]);
					for (m = 0; m < 3; m++) {
						vecmatmul4(vert[m].clipCoords, projectionMatrix, eye[m]);
						vert[m].texCoords[0] = tri.tex[m][0];
						vert[m].texCoords[1] = tri.tex[m][1];
					}

					n = PerformFrustumClip(vert);

					for (m = 0; m < n; m++) {
						float* clip = vert[m].clipCoords;
						if (!(clip[3] > 0.0f))
							break;
						clip[0] = (clip[0] / clip[3] + 1.0f) * 256.0f;
						clip[1] = 512.0f - (clip[1] / clip[3] + 1.0f) * 256.0f;
						clip[2] = (clip[2] / clip[3] + 1.0f) * 0.5f;
					}
					if (m < n || n < 3)
						continue;

					page = tex & 15;
					poly.texture = (tex & 0x8000) ? hng64_texture_rom + (page << 20) : 0;
					poly.four_bit = !!(tex & 0x1000);
					poly.blend = !!(tex & 0x4000);
					poly.palette_base = ((tex >> 4) & 0xff) << 3;
					if (workingList[i] & 0x100)
						poly.palette_base |= paletteState << 7;
					poly.flat_color = tri.flat_color;
					poly.wrap_x = 1 << MIN(10, job.texture_wrap[page * 2]);
					poly.wrap_y = 1 << MIN(10, job.texture_wrap[page * 2 + 1]);
					poly.scroll_x = (workingList[i] & 0x80) ? textureScrollX : 0;
					poly.scroll_y = (workingList[i] & 0x80) ? textureScrollY : 0;

					DrawShaded(&poly, vert, n);
				}
			}

			break;

		default :
			break;
		}
	}

	poly_wait(hng64_poly, "HNG64 frame");
}

static void hng64_mix_3d(mame_bitmap* bitmap, const rectangle* cliprect)
{
	if (!(job.fbregs[0] & 0x01000000)) {
		int xscroll = (INT32)job.fbregs[2] >> 21;
		unsigned palette_bank = !hng64_roadedge_3d && (job.fbregs[0] & 0x2000) ? 0x800 : 0;
		int y, x;
		for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
			const rectangle* vis = &Machine->visible_area;
			int real_y = (y - vis->min_y) * 512 / (vis->max_y - vis->min_y + 1);
			const UINT16* src = hng64_3d_buffer + (real_y & 511) * 512;
			UINT32* dst = (UINT32*)bitmap->line[y];

			for (x = cliprect->min_x; x <= cliprect->max_x; ++x) {
				UINT16 pixel = src[(x + xscroll + 256) & 511];
				if (pixel & 0x7ff) {
					UINT32 color = job.pens[(pixel & 0x7ff) | palette_bank];
					if (pixel & 0x800)
						color = ((color & 0xfefefe) >> 1) + ((dst[x] & 0xfefefe) >> 1);
					dst[x] = color;
				}
			}
		}
	}
}

static tilemap* hng64_layers[4][3];
static UINT16 hng64_tileflags[4];
static UINT32 hng64_anim_mask, hng64_anim_bits;

static unsigned hng64_layer_flags(const UINT32* regs, int layer)
{
	return (regs[2 + layer / 2] >> ((layer & 1) ? 0 : 16)) & 0xffff;
}

/**
 * Scroll table row at the start of a layer
 */
static unsigned hng64_layer_base(const UINT32* regs, int layer)
{
	return (regs[4 + layer / 2] >> ((layer & 1) ? 0 : 16)) & 0x3fff;
}

static void hng64_tile_info(int index, int layer, int large)
{
	UINT32 data = hng64_videoram[index + (layer << 14)];
	int color = data >> 24;
	int flip = TILE_FLIPYX((data >> 22) & 3);
	int eight_bit = (hng64_layer_flags(hng64_videoregs, layer) >> 10) & 1;

	if ((data & 0x200000) && (hng64_videoregs[1] & 0x10000))
		data = (data & hng64_videoregs[0x0b]) | hng64_videoregs[0x0c];
	data &= 0x1fffff;

	if (eight_bit)
		color >>= 4;
	SET_TILE_INFO(large * 2 + eight_bit, data >> (large * 2 + eight_bit), color, flip);

}

#define HNG64_TILE_INFO(layer) \
	static void hng64_tile ## layer ## _small(int index) { hng64_tile_info(index, layer, 0); } \
	static void hng64_tile ## layer ## _large(int index) { hng64_tile_info(index, layer, 1); }

HNG64_TILE_INFO(0)
HNG64_TILE_INFO(1)
HNG64_TILE_INFO(2)
HNG64_TILE_INFO(3)

void hng64_tile_dirty(unsigned offset)
{
	unsigned layer = offset >> 14;
	int i;

	if (layer < 4)
		for (i = 0; i < 3; ++i)
			tilemap_mark_tile_dirty(hng64_layers[layer][i], offset & 0x3fff);
}

/**
 * Mark dirty only the animated tiles with a different code, as the animation
 * can change at every frame, and the whole maps are slow to draw
 */
static void hng64_anim_dirty(int layer, UINT32 anim_mask, UINT32 anim_bits)
{
	const UINT32* tile = hng64_videoram + (layer << 14);
	unsigned i;

	for (i = 0; i < 0x4000; ++i) {
		UINT32 data = tile[i];
		UINT32 before = (data & hng64_anim_mask) | hng64_anim_bits;
		UINT32 after = (data & anim_mask) | anim_bits;
		if ((data & 0x200000) && ((before ^ after) & 0x1fffff))
			hng64_tile_dirty((layer << 14) + i);
	}
}

/**
 * Draw the pixels of a row of tiles without zoom
 */
static void hng64_draw_run(UINT32* dst, const UINT16* src, int count, unsigned pen_mask)
{
	int i;

	for (i = 0; i < count; ++i)
		if (src[i] & pen_mask)
			dst[i] = job.pens[src[i]];
}

/**
 * Draw a line of a layer, from the specified point of the tiles in 16.16
 */
static void hng64_draw_line(UINT32* dst, const mame_bitmap* pixmap, int count,
	UINT32 x, UINT32 y, int dx, int dy, int wrap, unsigned pen_mask)
{
	/* the size of the pixmap is a power of 2 */
	const UINT32 width = pixmap->width;
	const UINT32 height = pixmap->height;
	const UINT32 x_mask = wrap ? width - 1 : 0xffff;
	const UINT32 y_mask = wrap ? height - 1 : 0xffff;
	int i;

	if (!dy) {
		const UINT16* src;

		y = (y >> 16) & y_mask;
		if (y >= height)
			return;
		src = (const UINT16*)pixmap->line[y];

		if (dx == 0x10000) {
			x >>= 16;
			while (count > 0) {
				UINT32 pos = x & x_mask;
				int run = MIN(count, (int)((pos < width ? width : x_mask + 1) - pos));
				if (pos < width)
					hng64_draw_run(dst, src + pos, run, pen_mask);
				dst += run;
				x += run;
				count -= run;
			}
		} else {
			for (i = 0; i < count; ++i, x += dx) {
				UINT32 pos = (x >> 16) & x_mask;
				if (pos < width && (src[pos] & pen_mask))
					dst[i] = job.pens[src[pos]];
			}
		}
		return;
	}

	for (i = 0; i < count; ++i, x += dx, y += dy) {
		UINT32 col = (x >> 16) & x_mask;
		UINT32 row = (y >> 16) & y_mask;
		if (col < width && row < height) {
			UINT16 pixel = ((const UINT16*)pixmap->line[row])[col];
			if (pixel & pen_mask)
				dst[i] = job.pens[pixel];
		}
	}
}

static void hng64_draw_layer(mame_bitmap* bitmap, const rectangle* cliprect, int layer)
{
	unsigned flags = hng64_layer_flags(job.videoregs, layer);
	unsigned global = job.videoregs[0];
	unsigned base = hng64_layer_base(job.videoregs, layer);
	const mame_bitmap* pixmap = job.pixmap[layer];
	int per_line = !(flags & 0x800);
	int alternative = !!(global & 0x04000000);
	int mosaic = (flags >> 12) + 1;
	int wrap = !!(flags & 0x100);
	unsigned pen_mask = (flags & 0x400) ? 0xff : 0xf; /* the pen 0 is transparent */
	int y;

	if (!pixmap)
		return;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y) {
		UINT32* dst = (UINT32*)bitmap->line[y];
		int source_y = y - y % mosaic;
		UINT32 x = 0, sy = 0;
		int dx = 1 << 16, dy = 1 << 16, dxy = 0, dyx = 0;

		if (!(global & 0x10000)) {
			const UINT32* scroll = job.scroll;
			unsigned index = base * 4;
			unsigned row = ((base + source_y) & 0x3fff) * 4;
			UINT32 middle_x = scroll[index + 1], middle_y;

			x = scroll[index];
			sy = scroll[(per_line ? row : index) + 2];
			middle_y = scroll[(per_line ? row : index) + 3];
			if (per_line) {
				if (!(scroll[row] & 0xff))
					x = scroll[row];
				if (!(scroll[row + 1] & 0xff))
					middle_x = scroll[row + 1];
			} else if (alternative) {
				middle_x = scroll[(index + 4) & 0xffff];
				dyx = (INT32)(scroll[index + 1] - x) / 256;
				dxy = (INT32)(scroll[(index + 6) & 0xffff] - sy) / 256;
			}

			dx = (INT32)(middle_x - x) / 256;
			dy = (INT32)(middle_y - sy) / 256;
			if (per_line && alternative) {
				dxy = dy;
				dy = 0;
			}
		}

		/* start of the source row at the column 0, adjusted for the mosaic */
		x += (UINT32)source_y * dyx;
		sy += (UINT32)source_y * dy;
		if ((global & 1) && !alternative && !per_line && !(global & 0x10000)) {
			UINT32 right = job.videoregs[0x0a];
			UINT32 left = job.videoregs[0x09];
			int middle = MAX(cliprect->min_x, 256);

			hng64_draw_line(dst + middle, pixmap, cliprect->max_x + 1 - middle,
				x + (right << 16) + middle * dx, sy + (right & 0xffff0000) + middle * dxy,
				dx, dxy, wrap, pen_mask);

			hng64_draw_line(dst + cliprect->min_x, pixmap, MIN(cliprect->max_x, 255) + 1 - cliprect->min_x,
				x + (left << 16) + cliprect->min_x * dx, sy + (left & 0xffff0000) + cliprect->min_x * dxy,
				dx, dxy, wrap, pen_mask);
		} else
			hng64_draw_line(dst + cliprect->min_x, pixmap, cliprect->max_x + 1 - cliprect->min_x,
				x + cliprect->min_x * dx, sy + cliprect->min_x * dxy, dx, dxy, wrap, pen_mask);
	}
}

/**
 * Draw the layers and the sprites with a priority from first to last
 */
static void hng64_mix_layers(const rectangle* clip, unsigned groups, int first, int last)
{
	int priority, layer;

	for (priority = first; priority >= last; --priority) {
		for (layer = 0; layer < 4; ++layer)
			if ((hng64_layer_flags(job.videoregs, layer) & 31) == priority)
				hng64_draw_layer(job.bitmap, clip, layer);
		if (!(priority & 3) && (groups & (1 << (priority / 4))))
			hng64_mix_sprites(job.bitmap, clip, (priority / 4) << 12);
	}
}

/**
 * Draw the frame. It runs in the async thread.
 */
static void hng64_frame_async(void* arg)
{
	const int height = job.clip.max_y + 1 - job.clip.min_y;
	unsigned all_groups = 0;
	int band;

	(void)arg;

	hng64_list_sprites();
	draw3d();

	/* everything after the 3D image depends only on the same row */
#pragma omp parallel for schedule(dynamic) reduction(|:all_groups)
	for (band = 0; band < HNG64_BANDS; ++band) {
		rectangle clip = job.clip;
		unsigned groups;

		clip.min_y = job.clip.min_y + height * band / HNG64_BANDS;
		clip.max_y = job.clip.min_y + height * (band + 1) / HNG64_BANDS - 1;
		if (clip.min_y > clip.max_y)
			continue;

		fillbitmap(job.bitmap, job.black, &clip);
		groups = hng64_draw_sprites(&clip);
		hng64_mix_layers(&clip, groups, 31, 16);
		hng64_mix_3d(job.bitmap, &clip);
		hng64_mix_layers(&clip, groups, 15, 0);
		transition_control(job.bitmap, &clip);
		all_groups |= groups;
	}

	hng64_sprite_groups = all_groups;
}

/**
 * Copy what the CPU can change, and update the tiles, that aren't used by the
 * emulation but are drawn from the memory of the CPU
 */
static void hng64_frame_copy(mame_bitmap* bitmap, const rectangle* cliprect)
{
	unsigned global = hng64_videoregs[0];
	int layer, y;

	job.bitmap = bitmap;
	job.clip = *cliprect;
	job.black = get_black_pen();
	memcpy(job.spriteram, hng64_spriteram, sizeof(job.spriteram));
	memcpy(job.spriteregs, hng64_spriteregs, sizeof(job.spriteregs));
	memcpy(job.videoregs, hng64_videoregs, sizeof(job.videoregs));
	memcpy(job.tcram, hng64_tcram, sizeof(job.tcram));
	memcpy(job.fbregs, hng64_fbregs, sizeof(job.fbregs));
	memcpy(job.pens, Machine->pens, sizeof(job.pens));
	memcpy(job.texture_wrap, hng64_texture_wrap, sizeof(job.texture_wrap));

	for (layer = 0; layer < 4; ++layer) {
		unsigned flags = hng64_layer_flags(hng64_videoregs, layer);
		unsigned base = hng64_layer_base(hng64_videoregs, layer);

		job.pixmap[layer] = 0;
		if (!(flags & 0x40))
			continue;
		job.pixmap[layer] = tilemap_get_pixmap(hng64_layers[layer][(flags & 0x200) ? ((global & 0x03000000) ? 2 : 1) : 0]);

		if (!(global & 0x10000)) {
			/* at least two rows, because the second one has also the parameters of the rotation */
			for (y = 0; y <= MAX(cliprect->max_y, 1); ++y) {
				unsigned row = ((base + y) & 0x3fff) * 4;
				memcpy(job.scroll + row, hng64_videoram + 0x10000 + row, 4 * sizeof(UINT32));
			}
		}
	}

	memcpy(job.packets, hng64_packets, hng64_packet_count * sizeof(hng64_packets[0]));
	job.packet_count = hng64_packet_count;
	hng64_packet_count = 0;
	job.clear = hng64_3d_clear;
	hng64_3d_clear = 0;
}

VIDEO_UPDATE(hng64)
{
	int layer;
	UINT32 anim_mask = (hng64_videoregs[1] & 0x10000) ? hng64_videoregs[0x0b] : 0xffffffff;
	UINT32 anim_bits = (hng64_videoregs[1] & 0x10000) ? hng64_videoregs[0x0c] : 0;
	int anim_changed = anim_mask != hng64_anim_mask || anim_bits != hng64_anim_bits;

	hng64_frame_wait();

	for (layer = 0; layer < 4; ++layer) {
		unsigned flags = hng64_layer_flags(hng64_videoregs, layer);
		if (anim_changed)
			hng64_anim_dirty(layer, anim_mask, anim_bits);
		if ((flags ^ hng64_tileflags[layer]) & 0x400) {
			int i;
			for (i = 0; i < 3; ++i)
				tilemap_mark_all_tiles_dirty(hng64_layers[layer][i]);
			hng64_tileflags[layer] = flags;
		}
	}
	hng64_anim_mask = anim_mask;
	hng64_anim_bits = anim_bits;

	hng64_frame_copy(bitmap, cliprect);
	job.id = osd_async_run(hng64_frame_async, 0);
	video_update_async(job.id);
}

VIDEO_EOF(hng64)
{
	/*
	 * The game requests the swap of the 3D buffers at the vblank. This is called
	 * also for the skipped frames, and then the list not drawn is already old,
	 * and must not be mixed with the next one.
	 */
	if (hng64_tcram[0x50 / 4] & 0x10000) {
		hng64_3d_clear = 1;
		hng64_packet_count = 0;
	}
}

VIDEO_START(hng64)
{
	static void(*const small[4])(int) =
	{ hng64_tile0_small, hng64_tile1_small, hng64_tile2_small, hng64_tile3_small };
	static void(*const large[4])(int) =
	{ hng64_tile0_large, hng64_tile1_large, hng64_tile2_large, hng64_tile3_large };
	int layer, i;

	for (layer = 0; layer < 4; ++layer) {
		hng64_layers[layer][0] = tilemap_create(small[layer], tilemap_scan_rows, TILEMAP_TRANSPARENT, 8, 8, 128, 128);
		hng64_layers[layer][1] = tilemap_create(large[layer], tilemap_scan_rows, TILEMAP_TRANSPARENT, 16, 16, 128, 128);
		hng64_layers[layer][2] = tilemap_create(large[layer], tilemap_scan_rows, TILEMAP_TRANSPARENT, 16, 16, 256, 64);
		for (i = 0; i < 3; ++i) {
			if (!hng64_layers[layer][i])
				return 1;
			tilemap_set_transparent_pen(hng64_layers[layer][i], 0);
		}
		hng64_tileflags[layer] = 0xffff;
	}
	job.id = 0;
	hng64_sprite_bitmap = auto_bitmap_alloc_depth(768, 528, 16);
	hng64_sprite_depth = auto_bitmap_alloc_depth(768, 528, 16);
	if (!hng64_sprite_bitmap || !hng64_sprite_depth)
		return 1;

	depthBuffer = auto_malloc(512 * 512 * sizeof(*depthBuffer));
	hng64_3d_buffer = auto_malloc(512 * 512 * sizeof(*hng64_3d_buffer));
	hng64_texture_rom = memory_region(REGION_GFX3);
	hng64_poly = poly_alloc(2048, sizeof(struct polygon), 0);

	state_save_register_global_pointer(depthBuffer, 512 * 512);

	state_save_register_global_pointer(hng64_3d_buffer, 512 * 512);

	state_save_register_global_2d_array(hng64_packets);
	state_save_register_global(hng64_packet_count);
	state_save_register_global(hng64_3d_clear);
	state_save_register_global_array(hng64_texture_wrap);
	state_save_register_global(hng64_sprite_groups);
	state_save_register_global_array(projectionMatrix);
	state_save_register_global_array(cameraMatrix);
	state_save_register_global(paletteState);
	state_save_register_global(textureScrollX);
	state_save_register_global(textureScrollY);
	state_save_register_global_array(modelScale);
	state_save_register_global_array(hng64_tileflags);
	state_save_register_global(hng64_anim_mask);
	state_save_register_global(hng64_anim_bits);

	state_save_register_global_bitmap(hng64_sprite_bitmap);

	state_save_register_global_bitmap(hng64_sprite_depth);

	return 0;
}

static void matmul4(float* product, const float* a, const float* b)
{
	int i;
	for (i = 0; i < 4; i++) {
		const float ai0 = a[0 + i];
		const float ai1 = a[4 + i];
		const float ai2 = a[8 + i];
		const float ai3 = a[12 + i];

		product[0 + i] = ai0 * b[0 ] + ai1 * b[1 ] + ai2 * b[2 ] + ai3 * b[3 ];
		product[4 + i] = ai0 * b[4 ] + ai1 * b[5 ] + ai2 * b[6 ] + ai3 * b[7 ];
		product[8 + i] = ai0 * b[8 ] + ai1 * b[9 ] + ai2 * b[10] + ai3 * b[11];
		product[12 + i] = ai0 * b[12] + ai1 * b[13] + ai2 * b[14] + ai3 * b[15];
	}
}

static void vecmatmul4(float* product, const float* a, const float* b)
{
	const float bi0 = b[0];
	const float bi1 = b[1];
	const float bi2 = b[2];
	const float bi3 = b[3];

	product[0] = bi0 * a[0] + bi1 * a[4] + bi2 * a[8 ] + bi3 * a[12];
	product[1] = bi0 * a[1] + bi1 * a[5] + bi2 * a[9 ] + bi3 * a[13];
	product[2] = bi0 * a[2] + bi1 * a[6] + bi2 * a[10] + bi3 * a[14];
	product[3] = bi0 * a[3] + bi1 * a[7] + bi2 * a[11] + bi3 * a[15];
}

static void SetIdentity(float* matrix)
{
	int i;

	for (i = 0; i < 16; i++) {
		matrix[i] = 0.0f;
	}

	matrix[0] = matrix[5] = matrix[10] = matrix[15] = 1.0f;
}

static float uToF(UINT16 input)
{
	float retVal;

	retVal = (float)((INT16)input) / 32768.0f;

	return retVal;
}

#define HNG64_LEFT 0
#define HNG64_RIGHT 1
#define HNG64_TOP 2
#define HNG64_BOTTOM 3
#define HNG64_NEAR 4
#define HNG64_FAR 5

static int Inside(struct polyVert* v, int plane)
{
	switch (plane) {
	case HNG64_LEFT :
		return (v->clipCoords[0] >= -v->clipCoords[3]) ? 1 : 0;
	case HNG64_RIGHT :
		return (v->clipCoords[0] <= v->clipCoords[3]) ? 1 : 0;

	case HNG64_TOP :
		return (v->clipCoords[1] <= v->clipCoords[3]) ? 1 : 0;
	case HNG64_BOTTOM :
		return (v->clipCoords[1] >= -v->clipCoords[3]) ? 1 : 0;

	case HNG64_NEAR :
		return (v->clipCoords[2] <= v->clipCoords[3]) ? 1 : 0;
	case HNG64_FAR :
		return (v->clipCoords[2] >= -v->clipCoords[3]) ? 1 : 0;
	}

	return 0;
}

static void Intersect(struct polyVert* input0, struct polyVert* input1, struct polyVert* output, int plane)
{
	float t = 0.0f;

	float* Iv0 = input0->clipCoords;
	float* Iv1 = input1->clipCoords;
	float* Ov = output->clipCoords;

	float* It0 = input0->texCoords;
	float* It1 = input1->texCoords;
	float* Ot = output->texCoords;

	switch (plane) {
	case HNG64_LEFT :
		t = (Iv0[0] + Iv0[3]) / (-Iv1[3] + Iv0[3] - Iv1[0] + Iv0[0]);
		break;
	case HNG64_RIGHT :
		t = (Iv0[0] - Iv0[3]) / (Iv1[3] - Iv0[3] - Iv1[0] + Iv0[0]);
		break;
	case HNG64_TOP :
		t = (Iv0[1] - Iv0[3]) / (Iv1[3] - Iv0[3] - Iv1[1] + Iv0[1]);
		break;
	case HNG64_BOTTOM :
		t = (Iv0[1] + Iv0[3]) / (-Iv1[3] + Iv0[3] - Iv1[1] + Iv0[1]);
		break;
	case HNG64_NEAR :
		t = (Iv0[2] - Iv0[3]) / (Iv1[3] - Iv0[3] - Iv1[2] + Iv0[2]);
		break;
	case HNG64_FAR :
		t = (Iv0[2] + Iv0[3]) / (-Iv1[3] + Iv0[3] - Iv1[2] + Iv0[2]);
		break;
	}

	Ov[0] = Iv0[0] + (Iv1[0] - Iv0[0]) * t;
	Ov[1] = Iv0[1] + (Iv1[1] - Iv0[1]) * t;
	Ov[2] = Iv0[2] + (Iv1[2] - Iv0[2]) * t;
	Ov[3] = Iv0[3] + (Iv1[3] - Iv0[3]) * t;

	Ot[0] = It0[0] + (It1[0] - It0[0]) * t;
	Ot[1] = It0[1] + (It1[1] - It0[1]) * t;
}

/**
 * Clip a triangle, returning the number of vertices. The array must have room
 * for MAX_CLIP_VERTS.
 */
static int PerformFrustumClip(struct polyVert* vert)
{
	struct polyVert temp[MAX_CLIP_VERTS];
	int i, j, n;
	int clip = 0;

	/* most of the triangles are completely inside, or completely outside of a plane */
	for (j = 0; j <= HNG64_FAR; j++) {
		int inside = Inside(&vert[0], j) + Inside(&vert[1], j) + Inside(&vert[2], j);
		if (!inside)
			return 0;
		if (inside != 3)
			clip = 1;
	}
	if (!clip)
		return 3;

	n = 3;
	for (j = 0; j <= HNG64_FAR; j++) {
		int count = 0;

		for (i = 0; i < n; i++) {
			struct polyVert* v0 = &vert[i];
			struct polyVert* v1 = &vert[(i + 1) % n];
			int inside0 = Inside(v0, j);
			int inside1 = Inside(v1, j);

			if (count + 2 > MAX_CLIP_VERTS)
				return 0;

			if (inside0 != inside1)
				Intersect(v0, v1, &temp[count++], j);
			if (inside1)
				temp[count++] = *v1;
		}

		n = count;
		memcpy(vert, temp, n * sizeof(struct polyVert));
	}

	return n;
}

static void hng64_scanline(void* dest, INT32 y, const poly_extent* extent, const void* extra, int threadid)
{
	const struct polygon* poly = extra;
	const UINT8* texture = poly->texture;
	float z = extent->param[0].start;
	float w = extent->param[1].start;
	float s = extent->param[2].start;
	float t = extent->param[3].start;
	float* depth = depthBuffer + y * 512;
	UINT16* pixels = hng64_3d_buffer + y * 512;
	int x;

	for (x = extent->startx; x < extent->stopx; ++x) {
		if (z < depth[x] && w > 0) {
			unsigned pen = 0;
			if (texture) {
				int u = (int)(t / w * 1024.0f) + poly->scroll_x;
				int v = (int)(s / w * 1024.0f) + poly->scroll_y;
				if (poly->texture_page & 0x8000) {
					u = (u & (poly->wrap_x - 1)) + (((poly->texture_page >> 7) & 0x7f) << 3);
					v = (v & (poly->wrap_y - 1)) + ((poly->texture_page & 0x7f) << 3);
				}
				u &= 1023;
				v &= 1023;
				if (poly->four_bit)
					pen = (texture[v * 512 + (u >> 1)] >> ((u & 1) * 4)) & 15;
				else
					pen = texture[v * 1024 + u];
			}
			if (!texture || pen) {
				pixels[x] = ((poly->palette_base + (texture ? pen : poly->flat_color)) & 0x7ff) | (poly->blend ? 0x800 : 0);
				depth[x] = z;
			}
		}
		z += extent->param[0].dpdx;
		w += extent->param[1].dpdx;
		s += extent->param[2].dpdx;
		t += extent->param[3].dpdx;
	}
}

static void DrawShaded(const struct polygon* p, const struct polyVert* vert, int n)
{
	static const rectangle clip = { 0, 511, 0, 511 };
	poly_vertex vertices[MAX_CLIP_VERTS];
	struct polygon* extra;
	int i;

	for (i = 0; i < n; ++i) {
		const struct polyVert* v = &vert[i];
		float inverse_w = 1.0f / v->clipCoords[3];
		vertices[i].x = v->clipCoords[0];
		vertices[i].y = v->clipCoords[1];
		vertices[i].p[0] = v->clipCoords[2];
		vertices[i].p[1] = inverse_w;
		vertices[i].p[2] = v->texCoords[0] * inverse_w;
		vertices[i].p[3] = v->texCoords[1] * inverse_w;
	}

	/* used by all the triangles of the fan */
	extra = poly_get_extra_data(hng64_poly);
	*extra = *p;
	poly_render_triangle_fan(hng64_poly, 0, &clip, hng64_scanline, 4, n, vertices);
}

