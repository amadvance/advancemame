// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
/*
 * defined in vidhrdw/taxidrvr.c
 */

extern UINT8* taxidrvr_vram0, * taxidrvr_vram1, * taxidrvr_vram2, * taxidrvr_vram3;
extern UINT8* taxidrvr_vram4, * taxidrvr_vram5, * taxidrvr_vram6, * taxidrvr_vram7;
extern UINT8* taxidrvr_scroll;
extern int taxidrvr_bghide;

WRITE8_HANDLER(taxidrvr_spritectrl_w);

VIDEO_UPDATE(taxidrvr);

void taxidrvr_video_state_save_register(void);

