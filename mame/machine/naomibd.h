// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andreas Naive, Andrea Mazzoleni
#ifndef NAOMIBD_H
#define NAOMIBD_H

/* Sega NAOMI cartridge boards */

enum {
	NAOMI_BOARD_ROM, /* plain ROM board */
	NAOMI_BOARD_M1, /* 171-8132 with Actel compression */
	NAOMI_BOARD_M2, /* 315-5881 decryption */
	NAOMI_BOARD_M4, /* Spartan and PIC decryption */
	NAOMI_BOARD_SP, /* M4 with the other devices of System SP, initialized by segasp_board_init() before */
	NAOMI_BOARD_GDROM /* DIMM board, initialized by naomi_gdrom_init() before */
};

struct naomi_board_config {
	int type;
	UINT32 key; /* M1 and M2 key */
	UINT16 id; /* M1 Actel id and M4 id */
};

/* pic is the M4 PIC readout, rom and size are not used by the DIMM board */
void naomi_board_init(const struct naomi_board_config* config, UINT8* rom, UINT32 size, const UINT8* pic);
void naomi_board_reset(void);
void naomi_board_header(UINT8* dst, unsigned size);
UINT16 naomi_board_m4_decrypt(UINT16 enc);
int naomi_board_header_valid(const UINT8* header);
READ64_HANDLER(naomi_board_r);
WRITE64_HANDLER(naomi_board_w);

/* the decompression of the M1 boards alone, always from the start of the ROM */
void naomi_m1_init(UINT32 key, UINT8* rom, UINT32 size);
void naomi_m1_start(void);
UINT8 naomi_m1_read(void);

#endif

