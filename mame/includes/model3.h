// license:BSD-3-Clause
// copyright-holders:R. Belmont, Ville Linde, Andrea Mazzoleni
/*
 * Sega Model 3 shared declarations.
 */

#ifndef MODEL3_H
#define MODEL3_H

/* drivers/model3.c */
extern int model3_step; /* BCD hardware revision: 0x10, 0x15, 0x20, 0x21 */
extern int model3_draw_crosshair;
extern int model3_light_unclamped; /* the light of the sun can also reduce the ambient one */
extern UINT64* model3_work_ram; /* 8 MB */
extern UINT32* model3_vrom; /* 64 MB */
void model3_set_irq_line(UINT8 bit, int state);

/* machine/model3.c */
void model3_tap_reset(int step);
int model3_tap_read(void);
void model3_tap_write(int tck, int tms, int tdi, int trst);
UINT8 model3_rtc72421_r(int reg);

/* vidhrdw/model3.c */
READ64_HANDLER(model3_char_r);
WRITE64_HANDLER(model3_char_w);
READ64_HANDLER(model3_tile_r);
WRITE64_HANDLER(model3_tile_w);
READ64_HANDLER(model3_vid_reg_r);
WRITE64_HANDLER(model3_vid_reg_w);
READ64_HANDLER(model3_palette_r);
WRITE64_HANDLER(model3_palette_w);
WRITE64_HANDLER(model3_real3d_cmd_w);
WRITE64_HANDLER(model3_real3d_display_list_w);
WRITE64_HANDLER(model3_real3d_culling_ram_w);
WRITE64_HANDLER(model3_real3d_polygon_ram_w);
void model3_real3d_dma(UINT32 src, UINT32 dst, int length, int byteswap);
int model3_flip_line(void);
VIDEO_START(model3);
VIDEO_UPDATE(model3);

INLINE UINT32 model3_swap32(UINT32 x)
{
	return (x >> 24) | ((x >> 8) & 0xff00) | ((x << 8) & 0xff0000) | (x << 24);
}

#endif

