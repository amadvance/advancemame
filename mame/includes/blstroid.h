// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Atari Blasteroids hardware
 */

VIDEO_START( blstroid );
VIDEO_UPDATE( blstroid );

void blstroid_scanline_update(int scanline);

extern UINT16 *blstroid_priorityram;
