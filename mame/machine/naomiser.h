// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
#ifndef NAOMISER_H
#define NAOMISER_H

/* device on the SH-4 serial port or on the MIE RS422 port */
enum {
	NAOMI_SERIAL_NONE,
	NAOMI_SERIAL_TOUCHSCREEN,
	NAOMI_SERIAL_CARD_BR, /* Sanwa CRP-1231BR-10 card reader on the MIE */
	NAOMI_SERIAL_CARD_LR, /* Sanwa CRP-1231LR-10 card reader on the MIE */
	NAOMI_SERIAL_HOPPER, /* NAOMI hopper board, the medal input is the port HOPPER */
	NAOMI_SERIAL_HOPPER_14438 /* Sega 837-14438 hopper board, the medal input is the port HOPPER */
};

void naomi_serial_init(int device);
void naomi_serial_reset(void);

#endif

