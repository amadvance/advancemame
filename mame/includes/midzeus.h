// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Driver for Midway Zeus games
 */

/*
 * Differences from MAME:
 *
 * C globals and handlers instead of the midzeus_state class. The Zeus 2
 * video hardware (midzeus2.c) is not ported.
 */

#define MIDZEUS_VIDEO_CLOCK 66666700

extern UINT32* zeusbase;

VIDEO_START(midzeus);
VIDEO_UPDATE(midzeus);
/* update the screen in the async thread, with the crosshairs of the guns over it */
void midzeus_frame(mame_bitmap* bitmap, const rectangle* cliprect, int gun_count, int gun[2][2]);

READ32_HANDLER(zeus_r);
WRITE32_HANDLER(zeus_w);

