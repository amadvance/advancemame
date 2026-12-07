// license:BSD-3-Clause
// copyright-holders:Zsolt Vasvari
/*
 * Atari Cops'n Robbers hardware
 */

READ8_HANDLER( copsnrob_gun_position_r );


extern unsigned char *copsnrob_bulletsram;
extern unsigned char *copsnrob_carimage;
extern unsigned char *copsnrob_cary;
extern unsigned char *copsnrob_trucky;
extern unsigned char *copsnrob_truckram;

VIDEO_UPDATE( copsnrob );
