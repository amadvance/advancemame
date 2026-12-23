// license:LGPL-2.1+
// copyright-holders:Samuele Zannoli, R. Belmont, ElSemi, David Haywood, Angelo Salese, Olivier Galibert, MetalliC, Andrea Mazzoleni
#ifndef DC_H
#define DC_H

/* Sega Dreamcast system bus (Holly), common to Atomiswave and NAOMI */

#define SB_C2DSTAT (0x000 / 4)
#define SB_C2DLEN (0x004 / 4)
#define SB_C2DST (0x008 / 4)
#define SB_SDST (0x020 / 4)
#define SB_LMMODE0 (0x084 / 4)
#define SB_LMMODE1 (0x088 / 4)
#define SB_SBREV (0x09c / 4)
#define SB_ISTNRM (0x100 / 4)
#define SB_ISTEXT (0x104 / 4)
#define SB_ISTERR (0x108 / 4)
#define SB_IML2NRM (0x110 / 4)
#define SB_IML4NRM (0x120 / 4)
#define SB_IML6NRM (0x130 / 4)
#define SB_PDTNRM (0x140 / 4)
#define SB_PDTEXT (0x144 / 4)
#define SB_G2DTNRM (0x150 / 4)
#define SB_G2DTEXT (0x154 / 4)

#define IST_DMA_G1 0x00004000
#define IST_DMA_MAPLE 0x00001000
#define IST_DMA_CH2 0x00080000
#define IST_DMA_SORT 0x00100000
#define IST_DMA_AICA 0x00008000
#define IST_EXT_AICA 0x00000002
#define IST_EXT_DIMM 0x00000008

/* the memories, set by AM_BASE in the memory map of the driver */
extern UINT64* dc_mainram;
extern UINT64* dc_texture;
extern UINT64* dc_framebuffer;
extern UINT32* dc_soundram;
extern UINT32 dc_sysctrl[0x200 / 4];

/* interrupt registers of the second CLX2 of the NAOMI 2, the others are shared with the first one */
extern UINT32 dc_clxb_sysctrl[0x200 / 4];

/* mask of the main RAM addresses, one less than its size */
void dc_start(UINT32 mainram_mask, unsigned pvr_flags);
void dc_reset(void);

/* enable the interrupt controller of the second CLX2 of the NAOMI 2, after dc_start() */
void dc_enable_clxb(void);
void dc_update_interrupts(void);
void dc_g1_irq(void);
void dc_maple_irq(void);

/* copy a DMA transfer to the SH-4 address space, at full speed if in main RAM */
void dc_dma_write(UINT32 address, const UINT8* data, UINT32 length);

READ64_HANDLER(dc_sysctrl_r);
WRITE64_HANDLER(dc_sysctrl_w);
READ64_HANDLER(dc_clxb_sysctrl_r);
WRITE64_HANDLER(dc_clxb_sysctrl_w);
WRITE64_HANDLER(dc_both_sysctrl_w);
READ64_HANDLER(dc_soundram_r);
WRITE64_HANDLER(dc_soundram_w);
READ64_HANDLER(dc_aica_r);
WRITE64_HANDLER(dc_aica_w);
READ64_HANDLER(dc_rtc_r);
WRITE64_HANDLER(dc_rtc_w);
WRITE64_HANDLER(dc_texture0_w);
WRITE64_HANDLER(dc_texture1_w);

/* SH-4 and ARM7 with the AICA, PowerVR2 video, the program map is set by the driver */
MACHINE_DRIVER_EXTERN(dc);

#endif

