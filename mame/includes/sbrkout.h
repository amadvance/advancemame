// license:BSD-3-Clause
// copyright-holders:Mike Balfour
/*
 * Atari Super Breakout hardware
 */

WRITE8_HANDLER( sbrkout_serve_led_w );
WRITE8_HANDLER( sbrkout_start_1_led_w );
WRITE8_HANDLER( sbrkout_start_2_led_w );
READ8_HANDLER( sbrkout_read_DIPs_r );
INTERRUPT_GEN( sbrkout_interrupt );
READ8_HANDLER( sbrkout_select1_r );
READ8_HANDLER( sbrkout_select2_r );


extern unsigned char *sbrkout_horiz_ram;
extern unsigned char *sbrkout_vert_ram;

VIDEO_UPDATE( sbrkout );
