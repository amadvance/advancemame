// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
/*
 * NAOMI and Hikaru devices on the SH-4 serial port, on the MIE RS422 port and
 * on the AICA MIDI port.
 */
/*
 * Differences from Flycast:
 * The devices are sets of callbacks of the SH-4 SCIF instead of classes,
 * with MAME timers and input ports. The touch positions are read from the
 * lightgun ports TOUCH.X0/Y0 and TOUCH.X1/Y1 in screen pixels, the touch
 * and charge buttons from the port TOUCH.BTN. The card readers start
 * without a card, the game loads a new card from the dispenser. The last
 * card of Virtual-On 4 and of the readers on the SH-4 is kept in the NVRAM,
 * instead of in a card file, and it is inserted again with the port CARD.
 * The card of Derby Owners Club is kept only in memory and in the saved
 * states. The settings and credits of the hopper boards are kept only in
 * memory and in the saved states, without the configuration file. The
 * medal input is the port HOPPER. The drive board only answers with the
 * position of the wheel, without driving any force feedback device.
 */

#include "driver.h"
#include "cpu/sh4/sh4.h"
#include "machine/mie.h"
#include "machine/naomiser.h"
#include "sound/aica.h"

/* bytes to send to the SH-4 */
static UINT8 ser_fifo[64];
static unsigned ser_count;

static int ser_available(void)
{
	return ser_count;
}

static UINT8 ser_read(void)
{
	UINT8 data = ser_fifo[0];
	memmove(ser_fifo, ser_fifo + 1, --ser_count);
	return data;
}

/**
 * Sends a message followed by its checksum, drops it if the receiver is too slow
 */
static void ser_send(const UINT8* msg, unsigned size)
{
	UINT8 sum = 0;
	unsigned i;

	if (ser_count >= 32)
		return;
	for (i = 0; i < size; i++) {
		ser_fifo[ser_count++] = msg[i];
		sum += msg[i];
	}
	ser_fifo[ser_count++] = 256 - sum;
}

/*
 * 837-14672 TOUCHSCREEN SENSOR BOARD
 * used by Manic Panic Ghosts and Touch De Zunou
 */

static mame_timer* touch_timer;
static UINT8 touch_started;
static UINT8 touch_down[2];

static void touch_report(int param)
{
	static const char* const xtag[2] = { "TOUCH.X0", "TOUCH.X1" };
	static const char* const ytag[2] = { "TOUCH.Y0", "TOUCH.Y1" };
	UINT32 buttons = readinputportbytag_safe("TOUCH.BTN", 0);
	UINT32 pack[2];
	UINT8 msg[8];
	int i;

	for (i = 0; i < 2; i++) {
		int x = readinputportbytag_safe(xtag[i], 0);
		int y = readinputportbytag_safe(ytag[i], 0);
		UINT32 hit = (buttons >> (i * 2)) & 1;
		UINT32 charge = (buttons >> (i * 2 + 1)) & 1;

		x = MIN(MAX(x, 0), 1023);
		y = MIN(MAX(y, 0), 1023);
		/* touches require bits 20, 21 and 22, drag needs bit 22 off, bit 23 is charge */
		pack[i] = (charge << 23) | (hit << 21) | (hit << 20) | (y << 10) | x;
		if (!touch_down[i])
			pack[i] |= hit << 22;
		touch_down[i] = hit;
	}

	msg[0] = 0xaa;
	msg[1] = 0x10;
	msg[2] = pack[0] >> 16;
	msg[3] = pack[0] >> 8;
	msg[4] = pack[0];
	msg[5] = pack[1] >> 16;
	msg[6] = pack[1] >> 8;
	msg[7] = pack[1];
	ser_send(msg, sizeof(msg));
}

static void touch_write(UINT8 data)
{
	if (data == 0x39) {
		/* status request */
		static const UINT8 status[] = { 0xaa, 0x39, 0 };
		ser_send(status, sizeof(status));
	}
	if (!touch_started) {
		timer_adjust(touch_timer, TIME_IN_HZ(60), 0, TIME_IN_HZ(60));
		touch_started = 1;
	}
}

static const struct sh4_scif_pipe touch_pipe = {
	touch_write, 0, ser_available, ser_read
};

/*
 * SANWA CRP-1231BR-10 AND CRP-1231LR-10 CARD READER/WRITER
 * used by Derby Owners Club on the MIE RS422 port and by Initial D on the SH-4
 *
 * SEND PKT: [START 02][LEN][CMD][0][0][0]{optional data}[STOP 03][CRC]
 * RECV ACK: [OK 06]
 * SEND REQ: [RQ 05]
 * RECV PKT: [START 02][LEN][CMD][RESULT1][RESULT2][RESULT3]{optional data}[STOP 03][CRC]
 */

#define CARD_STX 2
#define CARD_ETX 3
#define CARD_ENQ 5
#define CARD_ACK 6
#define CARD_TRACK_SIZE 0x45

static UINT8 card_in[256];
static unsigned card_in_count;
static UINT8 card_out[512];
static unsigned card_out_pos;
static unsigned card_out_count;
static UINT8 card_command[256];
static unsigned card_command_length;
static UINT8 card_data[CARD_TRACK_SIZE * 3];
static UINT8 card_inserted;
static UINT8 card_door_open;
static UINT8 card_issued; /* the data is of a card taken from the dispenser */
static UINT8 card_key;
static int card_lr;

static UINT8 card_crc(const UINT8* data, unsigned size)
{
	UINT8 crc = 0;
	while (size--)
		crc ^= *data++;
	return crc;
}

INLINE void card_push(UINT8 data)
{
	card_out[card_out_count++] = data;
}

static UINT8 card_status1(void)
{
	if (card_lr)
		return card_inserted ? '1' : '0';
	/* shutter, stocker full, card loaded */
	return ((card_door_open ? 2 : 1) << 6) | 0x20 | (card_inserted ? 0x18 : 0);
}

/**
 * Inserts again the last card on the press of the port CARD
 */
static void card_poll(void)
{
	UINT8 key = readinputportbytag_safe("CARD", 0) & 1;
	if (key && !card_key && card_issued)
		card_inserted = 1;
	card_key = key;
}

/**
 * The track number selects the offset and size of the data
 */
static unsigned card_track(UINT8 track, unsigned* size)
{
	switch (track) {
	case '0' : *size = CARD_TRACK_SIZE; return 0;
	case '1' : *size = CARD_TRACK_SIZE; return CARD_TRACK_SIZE;
	case '2' : *size = CARD_TRACK_SIZE; return CARD_TRACK_SIZE * 2;
	case '3' : *size = CARD_TRACK_SIZE * 2; return 0;
	case '5' : *size = CARD_TRACK_SIZE * 2; return CARD_TRACK_SIZE;
	case '6' : *size = CARD_TRACK_SIZE * 3; return 0;
	}
	*size = 0;
	return 0;
}

static void card_handle_command(void)
{
	unsigned start, offset, size, i;
	UINT8 status1, status3;

	if (card_command_length == 0)
		return;

	/* the previous answer is read before a new request */
	if (card_out_pos == card_out_count)
		card_out_pos = card_out_count = 0;
	if (card_out_count + 16 + CARD_TRACK_SIZE * 3 > sizeof(card_out))
		return;

	status3 = '0';
	switch (card_command[0]) {
	case 0xd0 : /* door */
		card_door_open = card_command[4] == '1';
		break;
	case 0xb0 : /* new card from the dispenser */
		card_inserted = 1;
		card_issued = 1;
		card_door_open = 0;
		break;
	case 0x53 : /* write, 4: mode, 5: parity, 6: track */
		if (card_command[6] == '4') {
			memcpy(card_data, card_command + 7, CARD_TRACK_SIZE);
			memcpy(card_data + CARD_TRACK_SIZE * 2, card_command + 7 + CARD_TRACK_SIZE, CARD_TRACK_SIZE);
		} else {
			offset = card_track(card_command[6], &size);
			memcpy(card_data + offset, card_command + 7, size);
		}
		break;
	case 0x33 : /* read, 4: mode, 5: parity, 6: track */
		if (!card_inserted || card_door_open)
			status3 = card_inserted ? '0' : '4';
		break;
	case 0x80 : /* eject */
		card_inserted = 0;
		break;
	}
	status1 = card_status1();

	card_push(CARD_STX);
	start = card_out_count;
	card_push(6); /* length up to ETX */
	card_push(card_command[0]);
	card_push(status1);
	card_push('0');
	card_push(status3);
	if (card_command[0] == 0x33 && card_inserted && !card_door_open && card_command[4] != '2') {
		if (card_command[6] == '4') {
			for (i = 0; i < CARD_TRACK_SIZE; i++)
				card_push(card_data[i]);
			offset = CARD_TRACK_SIZE * 2;
			size = CARD_TRACK_SIZE;
			card_out[start] += CARD_TRACK_SIZE;
		} else
			offset = card_track(card_command[6], &size);
		for (i = 0; i < size; i++)
			card_push(card_data[offset + i]);
		card_out[start] += size;
	}
	card_push(CARD_ETX);
	card_push(card_crc(card_out + start, card_out_count - start));
}

static void card_write(UINT8 data)
{
	unsigned length;

	if (card_in_count == 0 && data == CARD_ENQ) {
		card_handle_command();
		return;
	}
	card_in[card_in_count++] = data;
	if (card_in_count < 3)
		return;
	if (card_in[0] != CARD_STX) {
		card_in_count = 0;
		return;
	}
	length = card_in[1];
	if (card_in_count < length + 2) {
		if (card_in_count == sizeof(card_in))
			card_in_count = 0;
		return;
	}
	if (card_crc(card_in + 1, card_in_count - 2) == card_in[card_in_count - 1]) {
		if (card_out_pos == card_out_count)
			card_out_pos = card_out_count = 0;
		if (card_out_count < sizeof(card_out))
			card_push(CARD_ACK);
		card_command_length = MIN(card_in_count - 3, sizeof(card_command));
		memcpy(card_command, card_in + 2, card_command_length);
	}
	card_in_count = 0;
}

static int card_available(void)
{
	card_poll();
	return card_out_count - card_out_pos;
}

static UINT8 card_read(void)
{
	return card_out_pos < card_out_count ? card_out[card_out_pos++] : 0;
}

static const struct mie_rs422_pipe card_pipe = {
	card_write, card_available, card_read
};

static const struct sh4_scif_pipe card_initd_pipe = {
	card_write, 0, card_available, card_read
};

/*
 * SANWA CR-1231R CARD READER/WRITER
 * used by Club Kart on the SH-4 serial port
 *
 * SEND CMD: [START 02][CMD char1][CMD char2]{parameter char}{data}[STOP 03][CRC]
 * RECV ACK: [OK 06]
 * RECV PKT: [START 02]['O']['K']{data}[STOP 03][CRC]
 *
 * The answer to the read command waits for a card.
 */

#define CARD_KART(a, b) (((a) << 8) | (b))

static UINT8 card_read_pending;

static void card_kart_reply(unsigned command)
{
	unsigned start, i;

	card_push(CARD_STX);
	start = card_out_count;
	if (command == CARD_KART('S', 'S')) {
		/* the last is the dispenser full */
		static const char status[2][7] = { "000001", "000111" };
		for (i = 0; i < 6; i++)
			card_push(status[card_inserted][i]);
	} else {
		card_push('O');
		card_push('K');
		if (command == CARD_KART('R', 'L')) {
			for (i = 0; i < CARD_TRACK_SIZE; i++)
				card_push(card_data[i]);
		}
	}
	card_push(CARD_ETX);
	card_push(card_crc(card_out + start, card_out_count - start));
}

static void card_kart_write(UINT8 data)
{
	unsigned command, length;

	card_in[card_in_count++] = data;
	if (card_in[0] != CARD_STX) {
		card_in_count = 0;
		return;
	}
	if (card_in_count < 3)
		return;

	command = CARD_KART(card_in[1], card_in[2]);
	switch (command) {
	case CARD_KART('W', 'L') : length = CARD_TRACK_SIZE + 5; break;
	case CARD_KART('O', 'T') :
	case CARD_KART('R', 'T') : length = 6; break;
	default : length = 5; break;
	}
	if (card_in_count < length)
		return;
	card_in_count = 0;

	card_read_pending = 0;
	if (card_crc(card_in + 1, length - 2) != card_in[length - 1])
		return;
	if (card_out_pos == card_out_count)
		card_out_pos = card_out_count = 0;
	if (card_out_count + 16 + CARD_TRACK_SIZE > sizeof(card_out))
		return;

	switch (command) {
	case CARD_KART('W', 'L') : /* write */
		memcpy(card_data, card_in + 3, CARD_TRACK_SIZE);
		break;
	case CARD_KART('R', 'L') : /* read */
		if (!card_inserted) {
			card_push(CARD_ACK);
			card_read_pending = 1;
			return;
		}
		break;
	case CARD_KART('O', 'T') : /* eject */
		card_inserted = 0;
		break;
	case CARD_KART('H', 'I') : /* new card from the dispenser */
		card_inserted = 1;
		card_issued = 1;
		break;
	case CARD_KART('I', 'N') : /* init */
	case CARD_KART('C', 'A') : /* cancel */
	case CARD_KART('C', 'L') : /* cleaning */
	case CARD_KART('R', 'T') :
	case CARD_KART('S', 'S') : /* status */
		break;
	default :
		return;
	}
	card_push(CARD_ACK);
	card_kart_reply(command);
}

static int card_kart_available(void)
{
	card_poll();
	if (card_read_pending && card_inserted) {
		card_read_pending = 0;
		card_kart_reply(CARD_KART('R', 'L'));
	}
	return card_out_count - card_out_pos;
}

static const struct sh4_scif_pipe card_kart_pipe = {
	card_kart_write, 0, card_kart_available, card_read
};

static void card_reset(void)
{
	card_in_count = 0;
	card_out_pos = card_out_count = 0;
	card_command_length = 0;
	card_inserted = 0;
	card_door_open = 0;
	card_key = 0;
	card_read_pending = 0;
}

static void card_init(void)
{
	card_issued = 0;
	memset(card_data, 0, sizeof(card_data));
	card_reset();
	state_save_register_global_array(card_in);
	state_save_register_global(card_in_count);
	state_save_register_global_array(card_out);
	state_save_register_global(card_out_pos);
	state_save_register_global(card_out_count);
	state_save_register_global_array(card_command);
	state_save_register_global(card_command_length);
	state_save_register_global_array(card_data);
	state_save_register_global(card_inserted);
	state_save_register_global(card_door_open);
	state_save_register_global(card_issued);
	state_save_register_global(card_key);
	state_save_register_global(card_read_pending);
}

/*
 * NAOMI HOPPER BOARD AND SEGA 837-14438 HOPPER BOARD
 * used by Shootout Pool Prize and The Medal, and by Kick '4' Cash
 *
 * message: 'H' <command> <16 bit length of the message> payload... <checksum>
 */

static mame_timer* hop_timer;
static UINT8 hop_in[1024];
static unsigned hop_in_count;
static unsigned hop_expected;
static UINT8 hop_out[4096];
static unsigned hop_out_pos;
static unsigned hop_out_count;
static int hop_14438;
static UINT8 hop_started;
static UINT8 hop_coin_key;
/* settings and credits */
static UINT32 hop_credit0;
static UINT32 hop_credit1;
static UINT32 hop_total_credit;
static UINT32 hop_premium;
static UINT32 hop_game_number;
static UINT8 hop_free_play;
static UINT8 hop_auto_pay_out;
static UINT8 hop_auto_exchange;
static UINT8 hop_two_way_mode;
static UINT8 hop_coin_discrimination;
static UINT8 hop_bet_button;
static UINT8 hop_currency; /* 0: medal, 1: pound, 2: dollar, 3: euro, 4: token */
static UINT8 hop_medal_exch_rate;
static UINT32 hop_max_pay;
static UINT32 hop_max_credit;
static UINT32 hop_hopper_size;
static UINT32 hop_max_bet;
static UINT32 hop_min_bet;
static UINT32 hop_add_bet;
static UINT32 hop_paid_amount;
static UINT32 hop_won_amount;
static UINT32 hop_cur_base;

/* error 16, atp type 4, door open 1, unknown 4 */
#define HOP_STATUS 0

static const char hop_errors[][32] = {
	"UNKNOWN ERROR",
	"ROM IS BAD",
	"LOW BATTERY",
	"ROM HAS CHANGED",
	"RAM DATA IS BAD",
	"I/O ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"COIN IN JAM(HOPPER)",
	"COIN IN JAM(GAME)",
	"HOPPER OVER PAID",
	"HOPPER RUNAWAY",
	"HOPPER EMPTY/JAM",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"COM. TIME OUT",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"I/O BOARD IS BAD",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"UNKNOWN ERROR",
	"ATP NONE\0\0\0\0\0\0\0\0MAX. PAY",
	"HOPPER SIZE\0\0\0\0\0MAX. CREDIT",
	"\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0DOOR IS OPEN"
};

/* the payloads are arrays of 32 bit little endian values, the largest is the power on of the 837-14438 */
static UINT8 hop_payload[0x1ea * 4];

INLINE void hop_put(unsigned index, UINT32 value)
{
	UINT8* p = hop_payload + index * 4;
	p[0] = value;
	p[1] = value >> 8;
	p[2] = value >> 16;
	p[3] = value >> 24;
}

INLINE UINT32 hop_get(unsigned offset)
{
	return hop_in[offset] | (hop_in[offset + 1] << 8) | (hop_in[offset + 2] << 16) | ((UINT32)hop_in[offset + 3] << 24);
}

/**
 * Clears the payload of the given number of values
 */
static void hop_begin(unsigned count)
{
	memset(hop_payload, 0, count * 4);
}

/**
 * Sends the payload of the given number of values, without the last byte as Flycast
 */
static void hop_send(UINT8 command, unsigned count)
{
	unsigned len = count * 4 - 1;
	unsigned total = len + 5;
	UINT8 sum;
	unsigned i;

	if (hop_out_pos == hop_out_count)
		hop_out_pos = hop_out_count = 0;
	if (hop_out_count + total > sizeof(hop_out))
		return;
	hop_out[hop_out_count++] = 'H';
	hop_out[hop_out_count++] = command;
	hop_out[hop_out_count++] = total & 0xff;
	hop_out[hop_out_count++] = total >> 8;
	sum = 'H' + command + (total & 0xff) + (total >> 8);
	for (i = 0; i < len; i++) {
		hop_out[hop_out_count++] = hop_payload[i];
		sum += hop_payload[i];
	}
	hop_out[hop_out_count++] = sum;
}

static void hop_credits(unsigned index)
{
	hop_put(index, hop_credit0);
	hop_put(index + 1, hop_credit1);
	hop_put(index + 2, hop_total_credit);
	hop_put(index + 3, hop_premium);
}

static void hop_settings(unsigned index)
{
	hop_put(index, hop_free_play | (hop_auto_pay_out << 8) | (hop_two_way_mode << 16) | (hop_medal_exch_rate << 24));
	hop_put(index + 1, hop_auto_exchange | (hop_coin_discrimination << 8) | (hop_cur_base << 16) | (hop_bet_button << 24));
	hop_put(index + 2, hop_max_pay);
	hop_put(index + 3, hop_max_credit);
	hop_put(index + 4, hop_hopper_size);
	hop_put(index + 5, hop_max_bet);
	hop_put(index + 6, hop_min_bet);
	hop_put(index + 7, hop_add_bet);
}

static void hop_set_defaults(void)
{
	/* the medal settings, changed for the other currencies */
	hop_medal_exch_rate = 5;
	hop_two_way_mode = 1;
	hop_auto_pay_out = 0;
	hop_coin_discrimination = 1;
	hop_cur_base = 100;
	hop_bet_button = 1;
	hop_max_pay = 1999900;
	hop_max_credit = 1999900;
	hop_hopper_size = 39900;
	hop_max_bet = 10000;
	hop_min_bet = 1000;
	hop_add_bet = 100;
	switch (hop_currency) {
	case 1 : /* pound */
		hop_medal_exch_rate = 0;
		hop_two_way_mode = 0;
		hop_auto_pay_out = 1;
		hop_coin_discrimination = 0;
		hop_cur_base = 5;
		hop_bet_button = 0;
		hop_max_pay = 4000;
		hop_hopper_size = 1999900;
		hop_max_bet = 100;
		hop_min_bet = 100;
		hop_add_bet = 50;
		break;
	case 2 : /* dollar */
	case 3 : /* euro */
		hop_medal_exch_rate = 0;
		hop_two_way_mode = 0;
		hop_coin_discrimination = 0;
		hop_cur_base = 5;
		hop_min_bet = 100;
		break;
	case 4 : /* token */
		hop_medal_exch_rate = 0;
		hop_two_way_mode = 0;
		hop_coin_discrimination = 0;
		hop_min_bet = 100;
		break;
	}
	hop_total_credit = hop_min_bet;
}

/**
 * Coin in, or pay win with the won and paid amounts, the 837-14438 has an error code before the status
 */
static void hop_send_credits(UINT8 command, int pay)
{
	unsigned base = hop_14438 ? 1 : 0;
	unsigned count = (pay ? 9 : 7) + base;
	hop_begin(count);
	hop_put(base + 1, HOP_STATUS);
	hop_credits(base + 2);
	if (pay) {
		hop_put(base + 6, hop_won_amount);
		hop_put(base + 7, hop_paid_amount);
	}
	hop_send(command, count);
}

static void hop_bet(void)
{
	int i;

	for (i = 0; i < 2; i++) {
		UINT32 value = hop_get(4 + i * 4);
		UINT32* primary = i == 0 ? &hop_credit0 : &hop_credit1;
		UINT32* second = i == 0 ? &hop_credit1 : &hop_credit0;
		if (*primary >= value)
			*primary -= value;
		else {
			UINT32 residual = value - *primary;
			*primary = 0;
			*second = *second > residual ? *second - residual : 0;
		}
	}
	hop_premium = hop_premium > hop_get(12) ? hop_premium - hop_get(12) : 0;
}

static void hop_message(UINT8 command)
{
	unsigned i;

	switch (command) {
	case 0x20 : /* power on */
		if (hop_currency != hop_in[8]) {
			hop_currency = hop_in[8];
			hop_set_defaults();
		}
		hop_begin(0x13a);
		hop_put(0, hop_game_number);
		hop_put(2, HOP_STATUS);
		hop_settings(3);
		hop_put(11, hop_currency);
		hop_credits(12);
		hop_put(16, hop_won_amount);
		hop_put(17, hop_paid_amount);
		for (i = 0; i < ARRAY_LENGTH(hop_errors); i++)
			memcpy(hop_payload + 0x84 + i * 32, hop_errors[i], 32);
		hop_put(0x139, 1); /* ready */
		hop_send(0x10, 0x13a);
		hop_started = 1;
		break;
	case 0x21 : /* get status */
		hop_begin(3);
		hop_put(1, HOP_STATUS);
		hop_send(0x11, 3);
		break;
	case 0x22 : /* game start */
		hop_bet();
		hop_won_amount = 0;
		hop_paid_amount = 0;
		hop_begin(0x17);
		hop_put(0, ++hop_game_number);
		hop_put(2, HOP_STATUS);
		hop_credits(3);
		hop_send(0x12, 0x17);
		break;
	case 0x23 : /* game end, with the amount to pay */
		if (hop_get(8)) {
			hop_won_amount += hop_get(8);
			if (!hop_auto_pay_out)
				hop_credit0 += hop_get(8);
			else {
				hop_paid_amount += hop_get(8);
				hop_send_credits(3, 1);
			}
		}
		hop_begin(0x15);
		hop_put(0, hop_game_number);
		hop_credits(1);
		hop_send(0x13, 0x15);
		break;
	case 0x24 : /* test start */
		hop_begin(0x33);
		hop_put(1, HOP_STATUS);
		hop_put(0x12, 2023 | (7 << 16) | (19 << 24)); /* year month day */
		hop_put(0x13, (55 << 24) | (48 << 16) | (11 << 8) | 3); /* day of week, hour, minute, second */
		hop_put(0x14, hop_game_number);
		hop_send(0x14, 0x33);
		break;
	case 0x25 : /* backup clear */
		hop_credit0 = hop_credit1 = hop_premium = 0;
		hop_paid_amount = hop_won_amount = 0;
		hop_begin(0x44);
		hop_credits(0);
		hop_put(0x23, 2023 | (7 << 16) | (19 << 24));
		hop_put(0x24, (55 << 24) | (48 << 16) | (11 << 8) | 3);
		hop_put(0x25, hop_game_number);
		hop_send(0x15, 0x44);
		break;
	case 0x26 : /* bet */
		hop_begin(2);
		hop_put(0, hop_get(4));
		hop_send(0x16, 2);
		break;
	case 0x2a : /* configuration */
		if (hop_in[2] == 0x28 && hop_in[3] == 0) {
			hop_free_play = hop_in[4] & 1;
			hop_auto_pay_out = hop_in[5] & 1;
			hop_two_way_mode = hop_in[6] & 1;
			hop_medal_exch_rate = hop_in[7];
			hop_auto_exchange = hop_in[8] & 1;
			hop_coin_discrimination = hop_in[9] & 1;
			hop_cur_base = hop_in[0xa];
			hop_bet_button = hop_in[0xb] & 1;
			hop_max_pay = hop_get(0xc);
			hop_max_credit = hop_get(0x10);
			hop_hopper_size = hop_get(0x14);
			hop_max_bet = hop_get(0x18);
			hop_min_bet = hop_get(0x1c);
			hop_add_bet = hop_get(0x20);
		}
		hop_begin(9);
		hop_settings(0);
		hop_send(0x1a, 9);
		break;
		/* 0x29 switch, 0x2f test data, 0x31 and 0x32 coin acknowledges have no reply */
	}
}

/* 837-14438: free play to add bet for each currency, the first is also the default */
static const UINT32 hop14_defaults[6][8] = {
	{ 0x05010000, 0x01640100, 1999900, 1999900, 39900, 10000, 1000, 100 },
	{ 0x100, 0x50000, 10000, 1999900, 39900, 100, 100, 50 },
	{ 0x100, 0x50000, 10000, 1999900, 39900, 100, 100, 100 },
	{ 0x100, 0x50000, 10000, 1999900, 39900, 100, 100, 100 },
	{ 0, 0x01640000, 1999900, 1999900, 39900, 10000, 100, 100 },
	{ 0x100, 0x50000, 10000, 1999900, 39900, 100, 100, 100 }
};

/* 837-14438: ranges of the settings for medal, pound, dollar, euro and token */
static const UINT32 hop14_ranges[5][0x17] = {
	{ 100, 10000, 100 | (499 << 16), 500 | (499 << 16), 500 | (49 << 16), 50, 200, 0, 0, 0, 2000 | (200 << 16), 100, 0,
	  100, 0, 0, 0,
	  100 | (200 << 16), 300 | (400 << 16), 500 | (1000 << 16), 2000 | (2500 << 16), 5000 | (10000 << 16), 0 },
	{ 50, 100, 50 | (5 << 16), 5 | (499 << 16), 500 | (19 << 16), 20, 70, 0, 0, 0, 70 | (70 << 16), 0, 0,
	  5 | (10 << 16), 20 | (50 << 16), 50 | (100 << 16), 200,
	  5 | (10 << 16), 20 | (50 << 16), 100 | (200 << 16), 500 | (1000 << 16), 0, 0 },
	{ 50, 100, 50 | (5 << 16), 5 | (499 << 16), 500 | (19 << 16), 20, 200, 0, 0, 0, 200 | (50 << 16), 10, 0,
	  5 | (10 << 16), 20 | (25 << 16), 50 | (100 << 16), 200 | (100 << 16),
	  5 | (10 << 16), 20 | (25 << 16), 50 | (100 << 16), 200 | (500 << 16), 1000, 0 },
	{ 50, 100, 50 | (5 << 16), 5 | (499 << 16), 500 | (19 << 16), 20, 200, 0, 0, 0, 200 | (50 << 16), 10, 0,
	  5 | (10 << 16), 20 | (50 << 16), 50 | (100 << 16), 200 | (100 << 16),
	  5 | (10 << 16), 20 | (50 << 16), 100 | (200 << 16), 500 | (1000 << 16), 0, 0 },
	{ 100, 10000, 100 | (499 << 16), 500 | (499 << 16), 500 | (19 << 16), 20, 200, 0, 0, 0, 200 | (50 << 16), 10, 0,
	  100, 0, 0, 0,
	  100 | (200 << 16), 300 | (400 << 16), 500 | (1000 << 16), 2000 | (2500 << 16), 5000 | (10000 << 16), 0 }
};

static const UINT32* hop14_default(void)
{
	return hop14_defaults[hop_currency < 6 ? hop_currency : 0];
}

static void hop14_set_defaults(void)
{
	const UINT32* def = hop14_default();
	hop_free_play = def[0] & 1;
	hop_auto_pay_out = (def[0] >> 8) & 1;
	hop_two_way_mode = (def[0] >> 16) & 1;
	hop_medal_exch_rate = def[0] >> 24;
	hop_auto_exchange = def[1] & 1;
	hop_coin_discrimination = (def[1] >> 8) & 1;
	hop_cur_base = (def[1] >> 16) & 0xff;
	hop_bet_button = (def[1] >> 24) & 1;
	hop_max_pay = def[2];
	hop_max_credit = def[3];
	hop_hopper_size = def[4];
	hop_max_bet = def[5];
	hop_min_bet = def[6];
	hop_add_bet = def[7];
	hop_total_credit = hop_min_bet;
}

/**
 * The settings with an unknown value before the max pay and the currency after them
 */
static void hop14_settings(unsigned index)
{
	hop_settings(index);
	hop_put(index + 2, 0);
	hop_put(index + 3, hop_max_pay);
	hop_put(index + 4, hop_max_credit);
	hop_put(index + 5, hop_hopper_size);
	hop_put(index + 6, hop_max_bet);
	hop_put(index + 7, hop_min_bet);
	hop_put(index + 8, hop_add_bet);
	hop_put(index + 9, hop_currency);
}

static void hop14_message(UINT8 command)
{
	const UINT32* def;
	const UINT32* range;
	unsigned i;

	switch (command) {
	case 0x40 : /* version */
		hop_begin(4);
		hop_put(0, 0x00010001);
		hop_put(1, 3);
		hop_send(0x20, 4);
		break;
	case 0x41 : /* power on */
		if (hop_currency != hop_in[8]) {
			hop_currency = hop_in[8];
			hop14_set_defaults();
		}
		hop_begin(0x1ea);
		hop_put(0, hop_game_number);
		hop_put(3, HOP_STATUS);
		hop14_settings(4);
		hop_credits(14);
		hop_put(0x2d, hop_won_amount);
		hop_put(0x32, hop_paid_amount);
		hop_put(0x33, 200); /* max hopper float */
		hop_put(0x37, 0x80); /* data port condition */
		def = hop14_default();
		hop_put(0x1c0, def[0]);
		hop_put(0x1c1, def[1]);
		for (i = 2; i < 8; i++)
			hop_put(0x1c1 + i, def[i]);
		/* the any cash currency has the ranges of the dollar */
		range = hop14_ranges[hop_currency < 5 ? hop_currency : 2];
		for (i = 0; i < 0x17; i++)
			hop_put(0x1c9 + i, range[i]);
		hop_put(0x1e9, 1); /* ready */
		hop_send(0x21, 0x1ea);
		hop_started = 1;
		break;
	case 0x42 : /* get status */
		hop_begin(4);
		hop_put(2, HOP_STATUS);
		hop_send(0x22, 4);
		break;
	case 0x43 : /* game start */
		hop_bet();
		hop_begin(0x1f);
		hop_put(0, ++hop_game_number);
		hop_put(3, HOP_STATUS);
		hop_credits(4);
		hop_send(0x23, 0x1f);
		break;
	case 0x44 : /* game end */
		hop_begin(0x1e);
		hop_put(0, hop_game_number);
		hop_credits(1);
		hop_put(27, 2); /* wins */
		hop_send(0x24, 0x1e);
		break;
	case 0x45 : /* test */
		hop_begin(0x3c);
		hop_put(2, HOP_STATUS);
		hop_send(0x25, 0x3c);
		break;
	case 0x4b : /* configuration */
		if (hop_in[2] == 0x2c && hop_in[3] == 0) {
			hop_free_play = hop_in[4] & 1;
			hop_auto_pay_out = hop_in[5] & 1;
			hop_two_way_mode = hop_in[6] & 1;
			hop_medal_exch_rate = hop_in[7];
			hop_auto_exchange = hop_in[8] & 1;
			hop_coin_discrimination = hop_in[9] & 1;
			hop_cur_base = hop_in[0xa];
			hop_bet_button = hop_in[0xb] & 1;
			hop_max_pay = hop_get(0x10);
			hop_max_credit = hop_get(0x14);
			hop_hopper_size = hop_get(0x18);
			hop_max_bet = hop_get(0x1c);
			hop_min_bet = hop_get(0x20);
			hop_add_bet = hop_get(0x24);
		}
		hop_begin(0xa);
		hop14_settings(0);
		hop_send(0x2b, 0xa);
		break;
		/* 0x4a switch, 0x61 and 0x62 coin acknowledges have no reply */
	}
}

static void hop_write(UINT8 data)
{
	if (hop_in_count == 0 && data != 'H')
		return;
	if (hop_in_count == sizeof(hop_in)) {
		hop_in_count = 0;
		hop_expected = 0;
		return;
	}
	hop_in[hop_in_count++] = data;
	if (hop_in_count == 3)
		hop_expected = data;
	else if (hop_in_count == 4)
		hop_expected += data << 8;
	else if (hop_expected > 0 && hop_in_count == hop_expected) {
		if (hop_14438)
			hop14_message(hop_in[1]);
		else
			hop_message(hop_in[1]);
		hop_in_count = 0;
		hop_expected = 0;
	}
}

static int hop_available(void)
{
	return hop_out_count - hop_out_pos;
}

static UINT8 hop_read(void)
{
	return hop_out_pos < hop_out_count ? hop_out[hop_out_pos++] : 0;
}

/**
 * The medal input is sent on the press after the power on
 */
static void hop_poll(int param)
{
	UINT8 key = readinputportbytag_safe("HOPPER", 0) & 1;
	if (hop_started && key && !hop_coin_key) {
		hop_credit0 += 100;
		hop_send_credits(1, 0);
	}
	hop_coin_key = key;
}

static const struct sh4_scif_pipe hop_pipe = {
	hop_write, 0, hop_available, hop_read
};

static void hop_reset(void)
{
	hop_in_count = 0;
	hop_expected = 0;
	hop_out_pos = hop_out_count = 0;
	hop_started = 0;
	hop_coin_key = 0;
}

static void hop_init(int board_14438)
{
	hop_14438 = board_14438;
	hop_credit0 = hop_credit1 = 0;
	hop_total_credit = 100;
	hop_premium = 0;
	hop_game_number = 0;
	hop_free_play = 0;
	hop_auto_exchange = 0;
	hop_currency = 0xff;
	hop_set_defaults();
	hop_min_bet = 100;
	hop_total_credit = 100;
	hop_paid_amount = hop_won_amount = 0;
	hop_reset();

	state_save_register_global_array(hop_in);
	state_save_register_global(hop_in_count);
	state_save_register_global(hop_expected);
	state_save_register_global_array(hop_out);
	state_save_register_global(hop_out_pos);
	state_save_register_global(hop_out_count);
	state_save_register_global(hop_started);
	state_save_register_global(hop_coin_key);
	state_save_register_global(hop_credit0);
	state_save_register_global(hop_credit1);
	state_save_register_global(hop_total_credit);
	state_save_register_global(hop_premium);
	state_save_register_global(hop_game_number);
	state_save_register_global(hop_free_play);
	state_save_register_global(hop_auto_pay_out);
	state_save_register_global(hop_auto_exchange);
	state_save_register_global(hop_two_way_mode);
	state_save_register_global(hop_coin_discrimination);
	state_save_register_global(hop_bet_button);
	state_save_register_global(hop_currency);
	state_save_register_global(hop_medal_exch_rate);
	state_save_register_global(hop_max_pay);
	state_save_register_global(hop_max_credit);
	state_save_register_global(hop_hopper_size);
	state_save_register_global(hop_max_bet);
	state_save_register_global(hop_min_bet);
	state_save_register_global(hop_add_bet);
	state_save_register_global(hop_paid_amount);
	state_save_register_global(hop_won_amount);
	state_save_register_global(hop_cur_base);

	hop_timer = timer_alloc(hop_poll);
	timer_adjust(hop_timer, TIME_IN_HZ(60), 0, TIME_IN_HZ(60));
	sh4_scif_set_pipe(0, &hop_pipe);
}

static int serial_device;

void naomi_serial_init(int device)
{
	serial_device = device;
	ser_count = 0;
	touch_timer = 0;
	state_save_register_global_array(ser_fifo);
	state_save_register_global(ser_count);

	switch (device) {
	case NAOMI_SERIAL_TOUCHSCREEN :
		touch_timer = timer_alloc(touch_report);
		touch_started = 0;
		memset(touch_down, 0, sizeof(touch_down));
		state_save_register_global(touch_started);
		state_save_register_global_array(touch_down);
		sh4_scif_set_pipe(0, &touch_pipe);
		break;
	case NAOMI_SERIAL_CARD_BR :
	case NAOMI_SERIAL_CARD_VON4 :
	case NAOMI_SERIAL_CARD_LR :
		card_lr = device == NAOMI_SERIAL_CARD_LR;
		card_init();
		mie_set_rs422(&card_pipe);
		break;
	case NAOMI_SERIAL_CARD_INITD :
		card_lr = 0;
		card_init();
		sh4_scif_set_pipe(0, &card_initd_pipe);
		break;
	case NAOMI_SERIAL_CARD_CLUBKART :
		card_init();
		sh4_scif_set_pipe(0, &card_kart_pipe);
		break;
	case NAOMI_SERIAL_HOPPER :
		hop_init(0);
		break;
	case NAOMI_SERIAL_HOPPER_14438 :
		hop_init(1);
		break;
	}
}

void naomi_serial_reset(void)
{
	ser_count = 0;
	if (touch_timer) {
		timer_adjust(touch_timer, TIME_NEVER, 0, 0);
		touch_started = 0;
	}
	switch (serial_device) {
	case NAOMI_SERIAL_CARD_BR :
	case NAOMI_SERIAL_CARD_VON4 :
	case NAOMI_SERIAL_CARD_LR :
	case NAOMI_SERIAL_CARD_INITD :
	case NAOMI_SERIAL_CARD_CLUBKART :
		card_reset();
		break;
	case NAOMI_SERIAL_HOPPER :
	case NAOMI_SERIAL_HOPPER_14438 :
		hop_reset();
		break;
	}
}

/**
 * The last card of Virtual-On 4 and of the readers on the SH-4, the other games have nothing to save
 */
void nvram_handler_naomi_card(nvram_file* file, int read_or_write)
{
	if (serial_device != NAOMI_SERIAL_CARD_VON4 && serial_device != NAOMI_SERIAL_CARD_INITD && serial_device != NAOMI_SERIAL_CARD_CLUBKART)
		return;
	if (read_or_write) {
		nvram_write(file, "card_issued", &card_issued, 1);
		nvram_write(file, "card", card_data, sizeof(card_data));
	} else {
		nvram_read(file, "card_issued", &card_issued, 1);
		nvram_read(file, "card", card_data, sizeof(card_data));
	}
}

/*
 * FORCE FEEDBACK DRIVE BOARD
 * used by the NAOMI 2 racing games on the AICA MIDI port
 *
 * message: <command | 0x80> <data> <data> <xor of the previous, 7 bits>
 * answer: 0x90 <position, high 7 bits> <position, low 7 bits> <xor>
 *
 * The commands from 0 to 0x0b set the forces, 0x70 the center and 0x7f
 * starts the calibration, ended by the command 0.
 */

#define DRIVE_CENTER 0x2000

static UINT8 drive_in[4];
static unsigned drive_in_count;
static UINT8 drive_calibrating;
static INT32 drive_torque;
static INT32 drive_position; /* 14 bits */

static void drive_write(UINT8 data)
{
	UINT8 high, low;

	/* while calibrating the wheel turns with the torque, and the board waits for its limits */
	drive_position = MIN(MAX(drive_position + drive_torque, 0), 0x3fff);

	if (data & 0x80)
		drive_in_count = 0;
	drive_in[drive_in_count++] = data;
	if (drive_in_count < 4)
		return;
	drive_in_count = 0;
	if (((drive_in[0] ^ drive_in[1] ^ drive_in[2]) & 0x7f) != drive_in[3])
		return;

	switch (drive_in[0] & 0x7f) {
	case 0x00 : /* enable */
		if (drive_in[2] == 0)
			drive_calibrating = 0;
		break;
	case 0x04 : /* torque, from the maximum to the right to the maximum to the left */
		drive_torque = ((drive_in[1] << 7) | drive_in[2]) - 0x80;
		break;
	case 0x7f : /* reset */
		drive_calibrating = 1;
		drive_position = DRIVE_CENTER;
		break;
	}

	if (!drive_calibrating) {
		INT32 wheel = readinputportbytag_safe("A0", 0x8000);
		drive_position = MIN(DRIVE_CENTER - (wheel - 0x8000) / 4, 0x3fff);
	}

	high = drive_position >> 7;
	low = drive_position & 0x7f;
	aica_midi_in(0x90);
	aica_midi_in(high);
	aica_midi_in(low);
	aica_midi_in((0x90 ^ high ^ low) & 0x7f);
}

/**
 * Read the wheel on the analog input, moved by the motor while calibrating.
 *
 * The King of Route 66 stops with an error if the wheel doesn't follow the
 * torque of the motor up to the end of its range. It sends the torque only
 * once, then the position advances at every read.
 */
UINT16 naomi_drive_wheel_read(void)
{
	if (!drive_calibrating)
		return readinputportbytag("A0");
	drive_position = MIN(MAX(drive_position + drive_torque * 8, 0), 0x3fff);
	return MIN(0x8000 + (DRIVE_CENTER - drive_position) * 4, 0xff00);
}

void naomi_drive_init(void)
{
	state_save_register_global_array(drive_in);
	state_save_register_global(drive_in_count);
	state_save_register_global(drive_calibrating);
	state_save_register_global(drive_torque);
	state_save_register_global(drive_position);
	aica_set_midi_output(drive_write);
}

void naomi_drive_reset(void)
{
	drive_in_count = 0;
	drive_calibrating = 0;
	drive_torque = 0;
	drive_position = DRIVE_CENTER;
}

