// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Atari Escape hardware
 */

VIDEO_START( eprom );
VIDEO_UPDATE( eprom );
VIDEO_START( guts );
VIDEO_UPDATE( guts );

void eprom_scanline_update(int scanline);
