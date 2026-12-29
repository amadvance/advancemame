// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
/*
 * Sega System SP card devices
 *
 * RS232C I/F board (838-14244) connected to the RFID Chip R/W board
 * (838-14243 aka Maxell Picochet ME-MR23), one for each UART of the ROM board,
 * and bar code reader connected to the serial port of the SH-4.
 *
 * The RFID chip is in the card dispenser of the cabinet, and it counts the
 * cards sold.
 *
 * The China games have instead a reader/writer of contact IC cards.
 */
/*
 * Differences from MAME:
 * This file does not exist in MAME.
 *
 * Differences from Flycast:
 * The chips are kept in the NVRAM instead of in card files. A new chip has
 * always the same serial number for each player, instead of a random one, to
 * have a reproducible emulation. For the same reason the IC cards of the China
 * games are always the same, already encrypted, and without the DES code. The cards of the bar code reader are selected
 * in the DIP switches menu, instead of being received from the user interface.
 */

#include "driver.h"
#include "cpu/sh4/sh4.h"
#include "machine/segasp.h"
#include "machine/segaspcr.h"

#define CHIP_SIZE 128

#define RFID_OK 0x0a
#define RFID_RETRY 0xca
#define RFID_NG 0x3a
#define RFID_NOT 0x6a

#define RFID_READ 0x0e
#define RFID_SEL 0x2e
#define RFID_CHANGE 0x3e
#define RFID_REQ 0x4e
#define RFID_TEST 0x5e
#define RFID_COUNT 0x6e
#define RFID_RESET 0x7e
#define RFID_WRITE_NOP 0x8e
#define RFID_HALT 0xae
#define RFID_WRITE 0xce
#define RFID_WRITE_ST 0xee

enum {
	STATE_OFF,
	STATE_CONNECTING,
	STATE_CONNECTED,
	STATE_SELECTED /* the key is right, and all the chip is readable */
};

struct rfid {
	UINT8 data[CHIP_SIZE];
	UINT8 state;
	UINT8 row; /* row of 4 bytes to write */
	UINT8 command[12];
	UINT8 count; /* received bytes of the command */
	UINT8 expected; /* length of the command, 0 if waiting for a new one */
};

static int card_type;
static struct rfid rfid[2];

/**
 * Permute the bits of the serial number as required by the Dinosaur King games
 */
static UINT32 dinoking_shuffle(UINT32 value)
{
	static const UINT8 position[32] = {
		22, 29, 3, 6, 25, 15, 7, 0, 30, 8, 9, 28, 16, 31, 10, 2,
		1, 13, 19, 11, 14, 23, 4, 21, 12, 18, 27, 24, 17, 20, 5, 26
	};
	UINT32 result = 0;
	int i;

	for (i = 0; i < 32; ++i)
		result |= ((value >> i) & 1) << position[i];
	return result;
}

static void rfid_new(int index)
{
	static const UINT8 counter[4] = { 0x23, 0xff, 0xff, 0xff };
	UINT8* data = rfid[index].data;
	UINT32 serial = 0x12345678 + index;

	/* the upper two bits are the region */
	if (card_type == SEGASP_CARD_RFID_US)
		serial |= 0x40000000;
	serial = dinoking_shuffle(serial);

	memset(data, 0, CHIP_SIZE);
	data[0] = 0x12;
	data[1] = 0x34;
	data[2] = 0x56;
	data[3] = 0x78 + index;
	data[4] = serial >> 24;
	data[5] = serial >> 16;
	data[6] = serial >> 8;
	data[7] = serial;
	/* extend, access and mode */
	data[12] = 0x05;
	data[13] = 0x40;
	data[15] = 0xaa;
	/* the counters, and their initial values */
	memcpy(data + 16, counter, sizeof(counter));
	memcpy(data + 44, counter, sizeof(counter));
}

static void rfid_send(int index, UINT8 data)
{
	segasp_uart_send(index, &data, 1);
}

static void rfid_execute(int index)
{
	struct rfid* r = &rfid[index];
	const UINT8* command = r->command;

	switch (command[0]) {
	case RFID_TEST :
		if (command[1] == 0x80) {
			r->state = STATE_OFF;
			rfid_send(index, RFID_OK);
		} else if (r->state == STATE_OFF) {
			r->state = STATE_CONNECTING;
			rfid_send(index, RFID_NOT);
		} else {
			rfid_send(index, RFID_OK);
		}
		break;
	case RFID_SEL :
		if ((r->state == STATE_CONNECTED || r->state == STATE_SELECTED)
			&& (command[5] || command[6] || command[7] || command[8]))
			r->state = STATE_SELECTED;
		else
			r->state = STATE_CONNECTED;
		rfid_send(index, RFID_OK);
		break;
	case RFID_COUNT : {
		UINT8 value = 0;

		switch (command[1]) {
		case 0xc0 : value = --r->data[16]; break;
		case 0x30 : value = --r->data[17]; break;
		case 0x0c : value = --r->data[18]; break;
		case 0x03 :
			value = --r->data[19];
			/* the chip is exhausted, replace it */
			if (value == 0)
				rfid_new(index);
			break;
		}
		rfid_send(index, RFID_OK);
		rfid_send(index, value);
		break;
	}
	case RFID_WRITE :
		memcpy(r->data + 4 * (r->row % (CHIP_SIZE / 4)), command + 1, 4);
		rfid_send(index, RFID_OK);
		break;
	default :
		rfid_send(index, RFID_OK);
		break;
	}
}

static void rfid_write(int index, UINT8 data)
{
	struct rfid* r = &rfid[index];

	if (!r->expected) {
		r->count = 0;
		switch (data) {
		case RFID_TEST :
			r->expected = 3;
			break;
		case RFID_CHANGE :
		case RFID_COUNT :
			r->expected = 2;
			break;
		case RFID_HALT :
			r->expected = 5;
			break;
		case RFID_SEL :
			r->expected = 9;
			break;
		case RFID_WRITE_ST :
			r->row = 0;
			r->expected = 5;
			break;
		case RFID_WRITE_NOP :
		case RFID_WRITE :
			++r->row;
			r->expected = 5;
			break;
		case RFID_RESET :
			r->state = STATE_OFF;
			rfid_send(index, RFID_OK);
			return;
		case RFID_READ :
			rfid_send(index, RFID_OK);
			if (r->state == STATE_SELECTED) {
				segasp_uart_send(index, r->data, CHIP_SIZE);
			} else {
				/* only the serial numbers are readable */
				static const UINT8 masked[CHIP_SIZE - 8] = { 0, 0, 0, 0, 0, 0, 0, 0xaa };
				segasp_uart_send(index, r->data, 8);
				segasp_uart_send(index, masked, sizeof(masked));
			}
			return;
		case RFID_REQ :
			if (r->state == STATE_CONNECTED || r->state == STATE_SELECTED) {
				rfid_send(index, RFID_OK);
				segasp_uart_send(index, r->data, 4);
			} else {
				if (r->state == STATE_CONNECTING)
					r->state = STATE_CONNECTED;
				rfid_send(index, RFID_RETRY);
			}
			return;
		default :
			logerror("segasp: unknown RFID command %02x\n", data);
			rfid_send(index, RFID_NG);
			return;
		}
	}

	r->command[r->count++] = data;
	if (r->count == r->expected) {
		r->expected = 0;
		rfid_execute(index);
	}
}

/*
 * Contact IC card reader/writer made by Hirocon, with two cards, connected to
 * the first UART in Dinosaur King (China)
 *
 * Request: AA command 00 length data checksum, with the slot in the first byte
 * of the data. Reply: 55 status 00 length data checksum. The checksum is the
 * XOR of the other bytes.
 */

#define HIROCON_CARD_SIZE 1024
#define HIROCON_FRAME_MAX 260

static struct {
	UINT8 card[2][HIROCON_CARD_SIZE];
	UINT8 frame[HIROCON_FRAME_MAX];
	UINT16 count;
} hirocon;

/**
 * XOR the data with the MD5 of a two bytes salt, that differs from the
 * standard one for the first two shifts of the first round
 */
static void hirocon_scramble(const UINT8* salt, const UINT8* in, unsigned size, UINT8* out)
{
	static const UINT32 k[64] = {
		0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
		0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
		0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
		0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
		0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
		0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
		0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
		0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
	};
	static const UINT8 shift[4][4] = {
		{ 12, 7, 17, 22 }, { 5, 9, 14, 20 }, { 4, 11, 16, 23 }, { 6, 10, 15, 21 }
	};
	static const UINT32 initial[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };
	UINT32 a = initial[0], b = initial[1], c = initial[2], d = initial[3];
	UINT32 block[16] = { 0 };
	UINT32 digest[4];
	unsigned i;

	block[0] = salt[0] | (salt[1] << 8) | (0x80 << 16);
	block[14] = 16; /* length in bits */
	for (i = 0; i < 64; ++i) {
		UINT32 f;
		unsigned g, s = shift[i / 16][i & 3];

		switch (i / 16) {
		case 0 : f = (b & c) | (~b & d); g = i; break;
		case 1 : f = (b & d) | (c & ~d); g = (5 * i + 1) & 15; break;
		case 2 : f = b ^ c ^ d; g = (3 * i + 5) & 15; break;
		default : f = c ^ (b | ~d); g = (7 * i) & 15; break;
		}
		f += a + k[i] + block[g];
		a = d;
		d = c;
		c = b;
		b += (f << s) | (f >> (32 - s));
	}
	digest[0] = initial[0] + a;
	digest[1] = initial[1] + b;
	digest[2] = initial[2] + c;
	digest[3] = initial[3] + d;
	for (i = 0; i < size; ++i)
		out[i] = in[i] ^ (digest[(i / 4) & 3] >> ((i & 3) * 8));
}

static void hirocon_new(void)
{
	/* data of the card, encrypted with a modified DES, with the maximum of 999 credits */
	static const UINT8 data[64] = {
		0xe3, 0x72, 0x97, 0x61, 0x46, 0x8c, 0xde, 0x3e, 0x1e, 0x24, 0xbd, 0x95, 0x9f, 0x07, 0x2c, 0xbf,
		0xa7, 0xb1, 0x10, 0xc8, 0x94, 0xcf, 0x5c, 0x8c, 0x00, 0x4a, 0x3b, 0x6d, 0xac, 0x95, 0x36, 0x20,
		0x00, 0x4a, 0x3b, 0x6d, 0xac, 0x95, 0x36, 0x20, 0x00, 0x4a, 0x3b, 0x6d, 0xac, 0x95, 0x36, 0x20,
		0x11, 0x9a, 0x22, 0x9a, 0x03, 0xbc, 0x54, 0x90, 0x13, 0x57, 0x9b, 0xdf, 0x24, 0x68, 0xac, 0xe0
	};
	int i;

	memset(&hirocon, 0, sizeof(hirocon));
	for (i = 0; i < 2; ++i) {
		UINT8* card = hirocon.card[i];

		memcpy(card + 0x20, "BKACHN", 6);
		card[0x29] = 0x12;
		card[0x2a] = 0x34;
		card[0x2b] = 0x56;
		card[0x2c] = 0x78 + i;
		card[0x30] = 0x12;
		memcpy(card + 0x40, data, sizeof(data));
		card[0x80] = 0x7c; /* sum of the data */
		/* check value, also in the encrypted data */
		card[0x3fe] = 0x5a;
		card[0x3ff] = 0xa5;
	}
}

static void hirocon_reply(UINT8 status, const UINT8* data, unsigned size)
{
	UINT8 header[4] = { 0x55, status, 0, size };
	UINT8 sum = header[0] ^ status ^ size;
	unsigned i;

	for (i = 0; i < size; ++i)
		sum ^= data[i];
	segasp_uart_send(0, header, sizeof(header));
	segasp_uart_send(0, data, size);
	segasp_uart_send(0, &sum, 1);
}

static void hirocon_execute(void)
{
	static const UINT8 version[8] = { 'D', 'K', '_', 'C', ' ', '1', '.', '0' };
	const UINT8* frame = hirocon.frame;
	const UINT8* salt = frame + 9;
	unsigned address = (frame[7] << 8) | frame[8];
	UINT8* card = hirocon.card[(frame[4] - 1) & 1];
	UINT8 data[256];
	int size;

	switch (frame[1]) {
	case 0xb0 : /* firmware version */
		hirocon_reply(0, version, sizeof(version));
		break;
	case 0xb9 : /* cards inserted, one bit for each slot */
		hirocon_reply(3, 0, 0);
		break;
	case 0x67 : /* activation */
		data[0] = 1;
		hirocon_scramble(salt, data, 1, data);
		hirocon_reply(0, data, 1);
		break;
	case 0x61 : /* read */
		size = frame[12];
		if (!size || address + size > HIROCON_CARD_SIZE) {
			hirocon_reply(0x70, 0, 0);
			break;
		}
		hirocon_scramble(salt, card + address, size, data);
		hirocon_reply(0, data, size);
		break;
	case 0x60 : /* write */
	case 0x6d :
		size = frame[3] - 7;
		if (size <= 0 || address + size > HIROCON_CARD_SIZE) {
			hirocon_reply(0x70, 0, 0);
			break;
		}
		hirocon_scramble(salt, frame + 11, size, card + address);
		hirocon_reply(0, 0, 0);
		break;
	case 0x63 : /* write the check value */
		hirocon_scramble(salt, frame + 11, 2, card + 0x3fe);
		hirocon_reply(0, 0, 0);
		break;
	case 0x64 : /* verify the check value */
	case 0xb2 : /* power on */
	case 0xb3 : /* power off */
	case 0xc0 : /* result of the check */
		hirocon_reply(0, 0, 0);
		break;
	default :
		logerror("segasp: unknown Hirocon command %02x\n", frame[1]);
		hirocon_reply(0x80, 0, 0);
		break;
	}
}

static void hirocon_write(int index, UINT8 data)
{
	unsigned i;
	UINT8 sum = 0;

	/* wait for the start of a frame */
	if (hirocon.count == 0 && data != 0xaa)
		return;
	hirocon.frame[hirocon.count++] = data;
	if (hirocon.count < 5 || hirocon.count < hirocon.frame[3] + 5)
		return;
	for (i = 0; i < hirocon.count; ++i)
		sum ^= hirocon.frame[i];
	hirocon.count = 0;
	if (sum == 0)
		hirocon_execute();
}

/*
 * Bar code reader
 *
 * The cards of the Dinosaur King games, with the codes in the tables of the
 * USA version. The player selects them in the DIP switches menu.
 */

#define DINOSAUR_MAX 51
#define MOVE_SUPER 5 /* move of the element of the dinosaur */

static const char dinosaur_code[DINOSAUR_MAX][9] = {
	"6SBDGRE2", "VRSO3KB3", "OD043BN6", "Y5GFN984", "25DJBVN8", "5JYTDRJ5",
	"65BV7SO9", "IB2FCFD7", "LB5NGEW3", "FCSUY6H8", "YHJ8JKL0", "YTM3NXI1",
	"NYLOPM42", "4KFDK8E3", "2ODERJM0", "QKVLBI52", "RJK2YGS9", "D74JKBN3",
	"82V6JD96", "GLCG3HZ4", "8AEBTRW7", "GY3NFYR8", "SVRNBKI7", "S1RVOKZ2",
	"BYSFYD09", "3UUL8XY0", "CBGHVNA3", "IANJ6DN8", "U9JBRVB5", "MD4EK9F1",
	"DSDHJV17", "NVB6SAU2", "5VDF8JG4", "RCHJWNO9", "T8FDC1V5", "5VNSYTD8",
	"BNFD29H1", "D2IA1VB0", "OMV9QAR2", "9SJV4UF7", "31BKKOS3", "CJLAX6D8",
	"7BBJKSV6", "Z0NJFH34", "V5A9EWR2", "CMDUVP41", "RXY8C2Y4", "0SZMA9O6",
	"ECW68KD8", "4W8UJ3L2", "9ZN1OSI7"
};

/* rock, scissors and paper moves for all the dinosaurs */
static const char move_code[3][MOVE_SUPER][9] = {
	{ "6BAVGVB5", "3C56VBM8", "DCYX6F26", "GMFD41X1", "ABBJHAE0" },
	{ "FJKLG5B1", "4N2Q3FH0", "4BSGKW32", "982HJDA7", "7G1TEWR6" },
	{ "BNAHBSX5", "VFXCTBL7", "ABBE4GA3", "GWQACOF9", "VU78R4J0" }
};

/* the same for only one element: fire, water, lightning, earth, grass and wind */
static const char super_code[3][6][9] = {
	{ "54NDN1G4", "HDLGD8T7", "J7GFDVS9", "X64WG6Z3", "BMJ5KLF8", "87DFVJP5" },
	{ "NHGT83V4", "1DLBVSZ3", "BNV5SJ76", "FBTD67T2", "VS2FBCA8", "CWER4NK1" },
	{ "L4IHZNG6", "73UPA3G8", "7GEO2HW1", "BHCVY1Q2", "XR9DTWH6", "GFVQMAL9" }
};

static UINT8 barcode_fifo[16];
static UINT8 barcode_count;
static UINT8 barcode_keys;
static UINT8 barcode_move[2]; /* next move of each player */

static int barcode_available(void)
{
	return barcode_count;
}

static UINT8 barcode_read(void)
{
	UINT8 data = barcode_fifo[0];

	--barcode_count;
	memmove(barcode_fifo, barcode_fifo + 1, barcode_count);
	return data;
}

static void barcode_write(UINT8 data)
{
}

static const struct sh4_scif_pipe barcode_pipe = {
	barcode_write, 0, barcode_available, barcode_read
};

/**
 * Send the bar code of a card. The first four characters are ignored by the
 * games, that replace them with SEGA.
 */
static void barcode_send(const char* code)
{
	if (barcode_count)
		return;
	memcpy(barcode_fifo, "SEGA", 4);
	memcpy(barcode_fifo + 4, code, 8);
	barcode_fifo[12] = '*';
	barcode_count = 13;
}

/**
 * Swipe the next move card, in the order rock, scissors and paper
 */
static void barcode_send_move(int player, UINT32 cards)
{
	unsigned move = barcode_move[player];
	unsigned dinosaur = cards & 0x3f;
	unsigned selected = (cards >> (6 + 3 * move)) & 7;

	if (selected == MOVE_SUPER) {
		/* the last dinosaurs are again the ones from 36 to 41, in another color */
		unsigned element = dinosaur < 45 ? dinosaur % 6 : dinosaur - 45;
		barcode_send(super_code[move][element]);
	} else {
		barcode_send(move_code[move][selected]);
	}
	barcode_move[player] = (move + 1) % 3;
}

void segasp_card_update(void)
{
	static const char* const tag[2] = { "CARD1", "CARD2" };
	UINT8 keys, pressed;
	int i;

	if (card_type == SEGASP_CARD_NONE)
		return;
	keys = readinputportbytag("SWIPE");
	pressed = keys & ~barcode_keys;
	barcode_keys = keys;
	for (i = 0; i < 2; ++i) {
		UINT32 cards = readinputportbytag(tag[i]);

		if (pressed & (1 << i)) {
			barcode_send(dinosaur_code[cards & 0x3f]);
			barcode_move[i] = 0;
		} else if (pressed & (4 << i)) {
			barcode_send_move(i, cards);
		}
	}
}

void segasp_card_init(int type)
{
	int i;

	card_type = type;
	if (type == SEGASP_CARD_NONE)
		return;
	sh4_scif_set_pipe(0, &barcode_pipe);
	state_save_register_global_array(barcode_fifo);
	state_save_register_global(barcode_count);
	state_save_register_global(barcode_keys);
	state_save_register_global_array(barcode_move);
	if (type == SEGASP_CARD_RFID || type == SEGASP_CARD_RFID_US) {
		for (i = 0; i < 2; ++i) {
			segasp_uart_connect(i, rfid_write);
			state_save_register_item_array("segasp_card", i, rfid[i].data);
			state_save_register_item("segasp_card", i, rfid[i].state);
			state_save_register_item("segasp_card", i, rfid[i].row);
			state_save_register_item_array("segasp_card", i, rfid[i].command);
			state_save_register_item("segasp_card", i, rfid[i].count);
			state_save_register_item("segasp_card", i, rfid[i].expected);
		}
	} else if (type == SEGASP_CARD_HIROCON) {
		segasp_uart_connect(0, hirocon_write);
		state_save_register_global_2d_array(hirocon.card);
		state_save_register_global_array(hirocon.frame);
		state_save_register_global(hirocon.count);
	}
}

void segasp_card_reset(void)
{
	int i;

	hirocon.count = 0;
	barcode_count = 0;
	barcode_keys = 0;
	memset(barcode_move, 0, sizeof(barcode_move));
	for (i = 0; i < 2; ++i) {
		rfid[i].state = STATE_OFF;
		rfid[i].row = 0;
		rfid[i].count = 0;
		rfid[i].expected = 0;
	}
}

void nvram_handler_segasp_card(nvram_file* file, int read_or_write)
{
	int i;

	if (card_type == SEGASP_CARD_HIROCON) {
		if (read_or_write)
			nvram_write(file, "hirocon_card", hirocon.card, sizeof(hirocon.card));
		else if (!nvram_read(file, "hirocon_card", hirocon.card, sizeof(hirocon.card)))
			hirocon_new();
		return;
	}

	if (card_type != SEGASP_CARD_RFID && card_type != SEGASP_CARD_RFID_US)
		return;

	for (i = 0; i < 2; ++i) {
		const char* tag = i ? "rfid_card1" : "rfid_card0";

		if (read_or_write)
			nvram_write(file, tag, rfid[i].data, CHIP_SIZE);
		else if (!nvram_read(file, tag, rfid[i].data, CHIP_SIZE))
			rfid_new(i);
	}
}

