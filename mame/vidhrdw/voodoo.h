// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * 3dfx Voodoo Graphics SST-1 emulator
 *
 * driver by Aaron Giles
 */

#define MAX_VOODOO 2

/* enumeration specifying which model of Voodoo we are emulating */
enum {
	VOODOO_1,
	VOODOO_2,
	VOODOO_BANSHEE,
	VOODOO_3
};

int voodoo_start(int which, int type, int fbmem_in_mb, int tmem0_in_mb, int tmem1_in_mb);
void voodoo_update(int which, mame_bitmap* bitmap, const rectangle* cliprect);
int voodoo_update_skip(int which);
int voodoo_update_monitor(int which, mame_bitmap* bitmap, const rectangle* cliprect, int monitor, int row, int flip);
int voodoo_update_zoom(int which, mame_bitmap* bitmap, const rectangle* area, const rectangle* position);
void voodoo_reset(int which);
int voodoo_get_type(int which);
int voodoo_is_stalled(int which);
UINT32 voodoo_get_overlay_stride(int which);
UINT32 voodoo_get_overlay_address(int which);
void voodoo_set_init_enable(int which, UINT32 newval);
void voodoo_set_vblank_callback(int which, void (*vblank)(int));
void voodoo_set_pciint_callback(int which, void (*pciint)(int));
void voodoo_set_stall_callback(int which, void (*stall)(int));
void voodoo_set_fixed_screen(int which, int fixed);

READ32_HANDLER(voodoo_0_r);
WRITE32_HANDLER(voodoo_0_w);

READ32_HANDLER(voodoo_1_r);
WRITE32_HANDLER(voodoo_1_w);

READ32_HANDLER(banshee_0_r);
WRITE32_HANDLER(banshee_0_w);
READ32_HANDLER(banshee_fb_0_r);
WRITE32_HANDLER(banshee_fb_0_w);
READ32_HANDLER(banshee_io_0_r);
WRITE32_HANDLER(banshee_io_0_w);
READ32_HANDLER(banshee_rom_0_r);

READ32_HANDLER(banshee_1_r);
WRITE32_HANDLER(banshee_1_w);
READ32_HANDLER(banshee_fb_1_r);
WRITE32_HANDLER(banshee_fb_1_w);
READ32_HANDLER(banshee_io_1_r);
WRITE32_HANDLER(banshee_io_1_w);
READ32_HANDLER(banshee_rom_1_r);

