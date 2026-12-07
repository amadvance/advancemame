// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Atari GT hardware
 */

extern UINT8 atarigt_is_primrage;


extern UINT16 *atarigt_colorram;

void atarigt_colorram_w(offs_t address, UINT16 data, UINT16 mem_mask);
UINT16 atarigt_colorram_r(offs_t address);

VIDEO_START( atarigt );
VIDEO_UPDATE( atarigt );

void atarigt_scanline_update(int scanline);
