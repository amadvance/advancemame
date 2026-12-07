// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Atari Food Fight hardware
 */

WRITE16_HANDLER( foodf_paletteram_w );

void foodf_set_flip(int flip);
VIDEO_START( foodf );
VIDEO_UPDATE( foodf );
