// license:BSD-3-Clause
// copyright-holders:Ville Linde, Angelo Salese, hap
#ifndef TAITOJC_H
#define TAITOJC_H

struct taitojc_state {
	int m_texture_x;
	int m_texture_y;
	UINT32 m_dsp_rom_pos;
	UINT16 m_dsp_tex_address;
	UINT16 m_dsp_tex_offset;
	int m_first_dsp_reset;
	int m_viewport_data[3];
	INT32 m_projected_point_x;
	INT32 m_projected_point_y;
	INT32 m_projection_data[5];
	UINT16 m_clip_flags;
	UINT16 m_clip_or;
	UINT16 m_clip_and;
	INT32 m_intersection_data[3];
	UINT8* m_texture;
	mame_bitmap* m_framebuffer;
	mame_bitmap* m_zbuffer;
	UINT32* m_vram;
	UINT32* m_objlist;
	int m_gfx_index;
	UINT32* m_char_ram;
	UINT32* m_tile_ram;
	tilemap* m_tilemap;
	UINT32* m_main_ram;
	UINT16* m_dsp_shared_ram;
	UINT32* m_palette_ram;
	UINT16* m_polygon_fifo;
	int m_polygon_fifo_ptr;
	UINT8 m_mcu_comm_main;
	UINT8 m_mcu_comm_hc11;
	UINT8 m_mcu_data_main;
	UINT8 m_mcu_data_hc11;
	UINT16 m_dsp_idle_pc;
	UINT8 m_has_dsp_hack;
};
extern struct taitojc_state jc;
READ32_HANDLER(taitojc_tile_r);
WRITE32_HANDLER(taitojc_tile_w);
READ32_HANDLER(taitojc_char_r);
WRITE32_HANDLER(taitojc_char_w);
void taitojc_clear_frame(void);
void taitojc_render_polygons(UINT16* fifo, int length);
VIDEO_START(taitojc);
VIDEO_UPDATE(taitojc);
#endif

