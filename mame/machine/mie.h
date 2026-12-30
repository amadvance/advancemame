// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
#ifndef MIE_H
#define MIE_H

/* Sega NAOMI MIE maple to JVS bridge with its I/O boards */

/* JVS I/O board, its input ports are read by tag, a missing tag reads as in MAME */
struct jvs_board {
	const char* id;
	UINT8 players;
	UINT8 digital_bits;
	UINT8 coins;
	UINT8 analogs;
	UINT8 encoders;
	UINT8 lightguns;
	UINT8 outputs;
	const char* system; /* test and tilt byte */
	const char* player[2]; /* 16 bits, first byte in the high byte */
	const char* coin; /* coin 1 and 2 in the bits 0 and 1, counted on the rising edge */
	const char* analog[8];
	const char* rotary[4];
	const char* lightgun[3]; /* x, y and hit */
	UINT32 (*player_read)(unsigned player); /* if set, replaces the player ports */
	void (*output)(UINT8 data); /* if set, receives the first byte of the switched outputs */
	UINT16 (*analog_read)(unsigned axis); /* if set, replaces the analog ports */
	void (*lightgun_read)(unsigned channel, UINT16* x, UINT16* y); /* if set, replaces the lightgun ports, the channel starts from 0 */
};

extern const struct jvs_board jvs_837_13551;
extern const struct jvs_board jvs_837_13844;
extern const struct jvs_board jvs_837_13938;

/* device on the RS422 port, through a 838-13661 converter board */
struct mie_rs422_pipe {
	void (*write)(UINT8 data);
	int (*available)(void);
	UINT8 (*read)(void);
};

/* the boards in the order of their JVS node, the first is the node 1 */
void mie_init(const struct jvs_board* const* boards, unsigned count);
void mie_reset(void);
/* connects the RS422 port, after mie_init() */
void mie_set_rs422(const struct mie_rs422_pipe* pipe);
/* the connected device, or 0 */
const struct mie_rs422_pipe* mie_get_rs422(void);
/* the default content of the EEPROM, erased if not set */
void mie_set_eeprom(const UINT8* data);
/* the CRC of the records of the EEPROM, used by the games also in the SRAM */
UINT16 mie_eeprom_crc(const UINT8* buf, int size);
/* configures the system settings of the EEPROM for the cartridge header of 0x430 bytes */
void mie_configure_eeprom(const UINT8* header);
/*
 * a JVS command for a node, from 1, without the frame header and checksum, for the hosts
 * without the high level bridge; returns the length of the reply frame, before the escapes
 */
unsigned mie_jvs_message(unsigned node, const UINT8* data, unsigned length, UINT8* reply);
/* the maple device of the port 0 */
unsigned mie_maple(const UINT32* request, unsigned words, UINT32* reply);
NVRAM_HANDLER(mie);

#endif

