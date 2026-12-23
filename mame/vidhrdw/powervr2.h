// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andrea Mazzoleni
#ifndef __POWERVR2_H__
#define __POWERVR2_H__

enum {
	EOXFER_YUV_IRQ,
	EOXFER_OPLST_IRQ,
	EOXFER_OPMV_IRQ,
	EOXFER_TRLST_IRQ,
	EOXFER_TRMV_IRQ,
	EOXFER_PTLST_IRQ,
	VBL_IN_IRQ,
	VBL_OUT_IRQ,
	HBL_IN_IRQ,
	EOR_VIDEO_IRQ,
	EOR_TSP_IRQ,
	EOR_ISP_IRQ,
	DMA_PVR_IRQ,
	ERR_ISP_LIMIT_IRQ,
	ERR_PVRIF_ILL_ADDR_IRQ
};

enum {
	PVR_RENDER_DIRECT_SCANOUT = 1 << 0,
	PVR_RENDER_FAST_2D = 1 << 1,
	PVR_RENDER_VQ_TEXTURE_CACHE = 1 << 2,
	PVR_RENDER_CROP_448 = 1 << 3, /* show only the central 448 lines */
	PVR_RENDER_VRAM_16MB = 1 << 4, /* 16 MB of video RAM, 8 MB otherwise */
	PVR_RENDER_FULL_SCREEN = 1 << 5, /* draw also the tiles left to the second CLX2 of the NAOMI 2 */
	PVR_RENDER_SORT_TRANSLUCENT = 1 << 6 /* draw the translucent strips from the farthest one */
};

void pvr_start(UINT64* texture, UINT64* framebuffer, void (*irq)(unsigned), unsigned render_flags);
void pvr_reset(void);
void pvr_set_maple_trigger(void (*trigger)(void));

/*
 * Latch the light gun position, in framebuffer pixels, when the beam reaches
 * it. Return the seconds needed.
 */
double pvr_aim_lightgun(int x, int y);
void pvr_dma_trigger(int pending);
void pvr_texture_write(offs_t offset, UINT64 data, UINT64 mem_mask, int mode);

WRITE64_HANDLER(pvr_texture_ram_w);
READ64_HANDLER(pvr_framebuffer_r);
WRITE64_HANDLER(pvr_framebuffer_w);
READ64_HANDLER(pvr_ta_r);
WRITE64_HANDLER(pvr_ta_w);
READ64_HANDLER(pvr_dma_r);
WRITE64_HANDLER(pvr_dma_w);
WRITE64_HANDLER(ta_fifo_poly_w);
WRITE64_HANDLER(pvr_yuv_w);
VIDEO_UPDATE(powervr2);

#endif

