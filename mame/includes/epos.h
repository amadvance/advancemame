// license:BSD-3-Clause
// copyright-holders:Zsolt Vasvari
/*
 * Epos games
 */

PALETTE_INIT(epos);

WRITE8_HANDLER(epos_videoram_w);
WRITE8_HANDLER(epos_port_1_w);

VIDEO_UPDATE(epos);

void epos_video_state_save_register(void);

