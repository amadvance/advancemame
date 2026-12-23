// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
/*
 * NAOMI IC card reader/writer 838-14243, connected to a Maple port with the
 * 838-14245-92 Maple to RS232 converter.
 */
/*
 * Differences from Flycast:
 * Only the cards of Virtua Fighter 4 are supported, and not the chips of
 * Mushiking. The cards are kept in the NVRAM, one for each player, instead of
 * in card files. A new card has always the same serial number for each
 * player, instead of a random one, to have a reproducible emulation. The card
 * is inserted and removed with the port CARD.
 */

#include "driver.h"
#include "machine/naomicrd.h"

#define CARD_SIZE 128

/* maple commands and replies */
#define CMD_DEVICE_REQUEST 0x01
#define CMD_ALL_STATUS_REQUEST 0x02
#define CMD_DEVICE_RESET 0x03
#define CMD_DEVICE_KILL 0x04
#define CMD_GET_CONDITION 0x09
#define CMD_UPLOAD_FIRMWARE 0x80
#define CMD_GET_ID 0x82
#define CMD_SELF_TEST 0x84
#define REPLY_DEVICE_STATUS 0x05
#define REPLY_DEVICE_STATUS_ALL 0x06
#define REPLY_DEVICE 0x07
#define REPLY_DATA_TRANSFER 0x08
#define REPLY_GET_ID 0x83
#define REPLY_SELF_TEST 0x85
#define REPLY_UNKNOWN 0xfd
#define REPLY_CARD 0xfe

#define FUNCTION_CUSTOM 0x00100000

struct card_reader {
	UINT8 data[CARD_SIZE];
	UINT8 inserted;
	UINT8 locked;
	UINT8 read_all; /* set if the next read returns the whole card */
	UINT8 key;
};

static struct card_reader card_reader[2];
static int card_used;

static void card_new(struct card_reader* r, UINT8 serial)
{
	memset(r->data, 0, sizeof(r->data));
	r->data[0] = 0x10;
	/* the first Virtua Fighter 4 makes the identifier of the card with these bytes */
	r->data[2] = 0x5a ^ serial;
	r->data[4] = 0x3c;
	r->data[5] = 0x91 + serial;
	r->data[6] = 0xe7;
	r->data[7] = 0x26 ^ serial;
	r->data[12] = 0x04;
	r->data[13] = 0x6c;
	r->data[127] = 0xff;
}

static UINT32 card_status(const struct card_reader* r)
{
	return (r->inserted ? 0 : 1) | (r->locked ? 0x40 : 0);
}

/**
 * The key inserts the card, or removes it if the game is not using it
 */
static void card_poll(struct card_reader* r, unsigned player)
{
	UINT8 key = (readinputportbytag_safe("CARD", 0) >> player) & 1;

	if (key && !r->key && !r->locked)
		r->inserted = !r->inserted;
	r->key = key;
}

static unsigned card_text(UINT8* out, const char* text, unsigned size)
{
	unsigned length = strlen(text);

	memset(out, ' ', size);
	memcpy(out, text, MIN(length, size));
	return size;
}

static unsigned card_identify(UINT8* out)
{
	unsigned size = 0;

	memset(out, 0, 18);
	out[2] = FUNCTION_CUSTOM >> 16;
	out[16] = 0xff; /* worldwide */
	size = 18;
	size += card_text(out + size, "MAPLE/232C CONVERT BD", 30);
	size += card_text(out + size, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 60);
	/* standby and maximum current */
	out[size++] = 0x69;
	out[size++] = 0x00;
	out[size++] = 0x20;
	out[size++] = 0x01;
	return size;
}

static void card_put32(UINT8* out, UINT32 value)
{
	out[0] = value;
	out[1] = value >> 8;
	out[2] = value >> 16;
	out[3] = value >> 24;
}

static unsigned card_maple(unsigned player, const UINT32* request, unsigned words, UINT32* reply)
{
	static const char id[57] = "315-6149    COPYRIGHT SEGA ENTERPRISES CO,LTD.  1998    ";
	struct card_reader* r = &card_reader[player];
	UINT8 in[256 * 4];
	UINT8 out[256];
	UINT32 recipient = (request[0] >> 8) & 0xff;
	UINT32 sender = (request[0] >> 16) & 0xff;
	unsigned size = 0, code, i;

	card_poll(r, player);

	memset(in, 0, 32);
	for (i = 1; i < words; ++i)
		card_put32(in + (i - 1) * 4, request[i]);

	switch (request[0] & 0xff) {
	case CMD_DEVICE_REQUEST :
		code = REPLY_DEVICE_STATUS;
		size = card_identify(out);
		break;
	case CMD_ALL_STATUS_REQUEST :
		code = REPLY_DEVICE_STATUS_ALL;
		size = card_identify(out);
		break;
	case CMD_DEVICE_RESET :
	case CMD_DEVICE_KILL :
		code = REPLY_DEVICE;
		break;
	case CMD_GET_CONDITION :
		code = REPLY_DATA_TRANSFER;
		card_put32(out, FUNCTION_CUSTOM);
		size = 4;
		break;
	case CMD_SELF_TEST :
		code = REPLY_SELF_TEST;
		card_put32(out, 0);
		size = 4;
		break;
	case CMD_UPLOAD_FIRMWARE :
		/* the firmware is not executed, only its checksum is returned */
		i = 0;
		if (in[1] != 0xff) {
			UINT32 sum = 0;
			for (; i < 0x1c; ++i)
				sum += in[i];
			reply[0] = CMD_UPLOAD_FIRMWARE | (0x20 << 16) | (1 << 24);
			reply[1] = sum & 0xff;
			i = 2;
		}
		reply[i] = REPLY_DEVICE | (0x20 << 16);
		return i + 1;
	case CMD_GET_ID :
		/* two replies, without the addresses */
		code = REPLY_GET_ID;
		memcpy(out, id, 28);
		card_put32(out + 28, REPLY_GET_ID | (0x20 << 16) | (5 << 24));
		memcpy(out + 32, id + 28, 20);
		reply[0] = REPLY_GET_ID | (0x20 << 16) | (7 << 24);
		for (i = 0; i < 13; ++i)
			reply[i + 1] = out[i * 4] | (out[i * 4 + 1] << 8) | (out[i * 4 + 2] << 16) | ((UINT32)out[i * 4 + 3] << 24);
		return 14;
	case 0xd0 :
		r->read_all = 0;
	/* fall through */
	case 0x90 :
	case 0x91 :
	case 0xa0 :
	case 0xc1 :
		code = REPLY_CARD;
		break;
	case 0xd4 :
		r->read_all = 1;
		code = REPLY_CARD;
		break;
	case 0xa1 : /* read, only the serial numbers before the authentication */
		code = REPLY_CARD;
		size = r->read_all ? CARD_SIZE : 8;
		memcpy(out + 4, r->data, size);
		break;
	case 0xb1 : /* write */
	{
		unsigned offset = in[0] * 4;
		unsigned length = in[1] * 4;
		if (offset < CARD_SIZE)
			memcpy(r->data + offset, in + 4, MIN(length, CARD_SIZE - offset));
		code = REPLY_CARD;
	}
	break;
	case 0xd1 : /* decrement one of the four counters, selected by two bits */
		for (i = 3; i > 0 && in[0] != 3 << (i * 2); --i)
			;
		--r->data[19 - i];
		code = REPLY_CARD;
		break;
	case 0xd9 : /* lock */
		r->locked = 1;
		code = REPLY_CARD;
		break;
	case 0xda : /* eject */
		r->locked = 0;
		r->inserted = 0;
		code = REPLY_CARD;
		break;
	default :
		code = REPLY_UNKNOWN;
		break;
	}

	if (code == REPLY_CARD) {
		card_put32(out, card_status(r));
		size += 4;
		/* the addresses are not swapped, and Final Tuned checks them */
		reply[0] = code | (recipient << 8) | (sender << 16);
	} else {
		reply[0] = code | (sender << 8) | (recipient << 16);
	}
	size /= 4;
	reply[0] |= size << 24;
	for (i = 0; i < size; ++i)
		reply[i + 1] = out[i * 4] | (out[i * 4 + 1] << 8) | (out[i * 4 + 2] << 16) | ((UINT32)out[i * 4 + 3] << 24);
	return size + 1;
}

unsigned naomi_card1_maple(const UINT32* request, unsigned words, UINT32* reply)
{
	return card_maple(0, request, words, reply);
}

unsigned naomi_card2_maple(const UINT32* request, unsigned words, UINT32* reply)
{
	return card_maple(1, request, words, reply);
}

void naomi_ic_card_init(int used)
{
	int i;

	card_used = used;
	memset(card_reader, 0, sizeof(card_reader));
	if (!used)
		return;
	for (i = 0; i < 2; ++i) {
		card_new(&card_reader[i], i);
		state_save_register_item_array("naomicrd", i, card_reader[i].data);
		state_save_register_item("naomicrd", i, card_reader[i].inserted);
		state_save_register_item("naomicrd", i, card_reader[i].locked);
		state_save_register_item("naomicrd", i, card_reader[i].read_all);
		state_save_register_item("naomicrd", i, card_reader[i].key);
	}
}

void naomi_ic_card_reset(void)
{
	int i;

	for (i = 0; i < 2; ++i) {
		card_reader[i].inserted = 0;
		card_reader[i].locked = 0;
		card_reader[i].read_all = 0;
	}
}

void nvram_handler_naomi_ic_card(mame_file* file, int read_or_write)
{
	int i;

	if (!card_used || !file)
		return;
	for (i = 0; i < 2; ++i) {
		UINT8 data[CARD_SIZE];
		if (read_or_write)
			mame_fwrite(file, card_reader[i].data, CARD_SIZE);
		else if (mame_fread(file, data, CARD_SIZE) == CARD_SIZE)
			memcpy(card_reader[i].data, data, CARD_SIZE);
	}
}

