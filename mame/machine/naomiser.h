// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
#ifndef NAOMISER_H
#define NAOMISER_H

/* device on the SH-4 serial port or on the MIE RS422 port */
enum {
	NAOMI_SERIAL_NONE,
	NAOMI_SERIAL_TOUCHSCREEN,
	NAOMI_SERIAL_CARD_BR, /* Sanwa CRP-1231BR-10 card reader on the MIE */
	NAOMI_SERIAL_CARD_VON4, /* the same, but the card is inserted with the port CARD, and it's kept in the NVRAM */
	NAOMI_SERIAL_CARD_LR, /* Sanwa CRP-1231LR-10 card reader on the MIE */
	NAOMI_SERIAL_CARD_INITD, /* Sanwa CRP-1231BR-10 card reader on the SH-4, the card is inserted with the port CARD */
	NAOMI_SERIAL_CARD_CLUBKART, /* Sanwa CR-1231R card reader on the SH-4, the card is inserted with the port CARD */
	NAOMI_SERIAL_HOPPER, /* NAOMI hopper board, the medal input is the port HOPPER */
	NAOMI_SERIAL_HOPPER_14438 /* Sega 837-14438 hopper board, the medal input is the port HOPPER */
};

void naomi_serial_init(int device);
void naomi_serial_reset(void);
void nvram_handler_naomi_card(nvram_file* file, int read_or_write);

/* force feedback drive board on the MIDI port of the AICA, the wheel is the port A0 */
void naomi_drive_init(void);
void naomi_drive_reset(void);
UINT16 naomi_drive_wheel_read(void);

#endif

