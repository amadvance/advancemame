// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
#ifndef SEGASPCR_H
#define SEGASPCR_H

/* Card devices of the System SP games */

enum {
	SEGASP_CARD_NONE,
	SEGASP_CARD_RFID, /* a RFID chip for each player and the bar code reader */
	SEGASP_CARD_RFID_US, /* the same, with the chips of the USA games */
	SEGASP_CARD_BARCODE, /* only the bar code reader */
	SEGASP_CARD_HIROCON /* the reader of IC cards of the China games and the bar code reader */
};

void segasp_card_init(int type);
void segasp_card_reset(void);
void nvram_handler_segasp_card(nvram_file* file, int read_or_write);

/* poll the bar code reader, called at each frame */
void segasp_card_update(void);

#endif

