// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen, R. Belmont, David Haywood
#ifndef Y2_H
#define Y2_H
#define Y2_RAM_SIZE 0x10000000U
#define CLAMP(v, lo, hi) MIN(MAX((v), (lo)), (hi))
typedef struct {
	float x, y, z, u, v;
	UINT32 color;
} y2_vertex;
extern UINT32* y2_ram;
extern UINT32 y2_rdc[0x1100 / 4];
UINT32 y2_texture_offset(unsigned x, unsigned y, unsigned width, unsigned height);
UINT32 y2_buffer_offset(unsigned x, unsigned y, unsigned width, int linear);
UINT32 y2_pack_pixel(UINT32 color, unsigned mode);
UINT32 y2_depth_encode(float z, int wide);
UINT32 y2_depth_read(UINT32 base, int wide, UINT32 index);
void y2_depth_write(UINT32 base, int wide, UINT32 index, UINT32 value);
UINT32 y2_pixel_read(UINT32 address, unsigned mode);
void y2_pixel_write(UINT32 address, unsigned mode, UINT32 color);
int y2_draw_triangle(const UINT32* attr, y2_vertex a, y2_vertex b, y2_vertex c);
void y2_poly_flush(const char* reason);
void y2_poly_fence(void);
VIDEO_START(y2);
#endif

