// license:BSD-3-Clause
// copyright-holders:MetalliC, Andrea Mazzoleni
#ifndef HIKARU_H
#define HIKARU_H

#define HIKARU_CPU_MASTER 0
#define HIKARU_CPU_SLAVE 1
#define HIKARU_CPU_MIE 2
#define HIKARU_CPU_SOUND 3 /* the first of the two ARM7 */

#define HIKARU_RAM_SIZE 0x2000000 /* of each SH-4 */
#define HIKARU_CMDRAM_SIZE 0x400000
#define HIKARU_ANTARCTIC_SIZE 0x100000 /* registers of the command processor */
#define HIKARU_TEXRAM_SIZE 0x400000 /* of each of the two banks */
#define HIKARU_FBRAM_SIZE 0x800000

#define HIKARU_SOUNDRAM_SIZE 0x800000 /* of each of the two boards */

#define HIKARU_PIXEL_CLOCK (51894580 / 2)
#define HIKARU_SCREEN_WIDTH 818
#define HIKARU_SCREEN_HEIGHT 528
#define HIKARU_VISIBLE_HEIGHT 480
#define HIKARU_LINES_PER_SECOND ((double)HIKARU_PIXEL_CLOCK / HIKARU_SCREEN_WIDTH)

/* drivers/hikaru.c */
extern UINT32* hikaru_ram[2];
extern UINT32* hikaru_cmdram;

/* the interrupt of the command processor, ANT_INT */
void hikaru_gpu_irq(int state);

/* the interrupt of the sound boards, SZK_INT */
void hikaru_sound_irq(int state);

/* sndhrdw/hikaru.c */
MACHINE_DRIVER_EXTERN(hikaru_sound);
extern UINT32* hikaru_soundram[2];
void hikaru_sound_init(void);
void hikaru_sound_reset(void);
/* the registers of a sound board, with the active low masks */
UINT32 hikaru_sound_r(int board, UINT32 offset, UINT32 mem_mask);
void hikaru_sound_w(int board, UINT32 offset, UINT32 data, UINT32 mem_mask);

/* vidhrdw/hikaru.c */
INTERRUPT_GEN(hikaru_vblank);
VIDEO_START(hikaru);
VIDEO_UPDATE(hikaru);
void hikaru_video_reset(void);
/* the reset lines, active if not zero */
void hikaru_video_reset_lines(int gp_res, int pci1_res);

/* the registers and the memory of the 2D chip, with the active low masks */
UINT32 hikaru_eurasia_r(UINT32 offset, UINT32 mem_mask);
void hikaru_eurasia_w(UINT32 offset, UINT32 data, UINT32 mem_mask);
void hikaru_eurasia_irq_update(void);
void hikaru_eurasia_picture_done(void);
extern UINT32* hikaru_fbram;

/* vidhrdw/hikarugp.c */
void hikaru_antarctic_init(void);
void hikaru_antarctic_reset(void);
/* the interrupt of the 2D chip, which goes through the command processor */
void hikaru_antarctic_display_irq(int state);
/* if a command list is running */
int hikaru_antarctic_running(void);
UINT32 hikaru_antarctic_r(UINT32 offset, UINT32 mem_mask);
void hikaru_antarctic_w(UINT32 offset, UINT32 data, UINT32 mem_mask);
UINT32 hikaru_texram_r(int bank, UINT32 offset);
void hikaru_texram_w(int bank, UINT32 offset, UINT32 data, UINT32 mem_mask);

#endif

