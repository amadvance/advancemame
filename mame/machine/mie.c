// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
/*
 * Differences from Flycast:
 * Backported from core/hw/maple/maple_jvs.cpp as a high level emulation
 * of the MIE maple to JVS bridge, instead of the Z80 and firmware
 * emulation of MAME. The JVS I/O boards are configuration tables instead
 * of classes, reading the MAME input ports with the MAME values and coin
 * counters. The Sega boards 837-13551, 837-13844 and 837-13938 are here,
 * their variants and the Namco boards of Flycast are in the driver, with
 * optional functions reading the analog and lightgun inputs. The RS422
 * port is a set of callbacks. The MIE EEPROM is saved with the NVRAM. The
 * system settings of the EEPROM are configured from the cartridge header
 * as done by Flycast in core/hw/naomi/naomi_flashrom.cpp (Copyright 2020
 * flyinghead), without the region and free play options.
 */

#include "driver.h"
#include "machine/mie.h"

#define MIE_MAX_BOARDS 4

#define MDC_DeviceRequest 0x01
#define MDC_AllStatusReq 0x02
#define MDC_DeviceReset 0x03
#define MDC_DeviceKill 0x04
#define MDC_JVSUploadFirmware 0x80
#define MDC_JVSGetId 0x82
#define MDC_JVSSelfTest 0x84
#define MDC_JVSCommand 0x86

#define MDRS_DeviceStatus 0x05
#define MDRS_DeviceStatusAll 0x06
#define MDRS_DeviceReply 0x07
#define MDRE_UnknownCmd 0xfd
#define MDRS_JVSGetIdReply 0x83
#define MDRS_JVSSelfTestReply 0x85
#define MDRS_JVSReply 0x87

const struct jvs_board jvs_837_13551 = {
	"SEGA ENTERPRISES,LTD.;I/O BD JVS;837-13551 ;Ver1.00;98/10",
	2, 13, 2, 8, 0, 0, 6,
	"TILT", { "P1", "P2" }, "COINS",
	{ "A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7" },
	{ 0 }, { 0 }
};

const struct jvs_board jvs_837_13844 = {
	"SEGA ENTERPRISES,LTD.;837-13844-01 I/O CNTL BD2 ;Ver1.00;99/07",
	2, 12, 2, 8, 0, 0, 22,
	"TILT", { "P1", "P2" }, "COINS",
	{ "A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7" },
	{ 0 }, { 0 }
};

const struct jvs_board jvs_837_13938 = {
	"SEGA ENTERPRISES,LTD.;837-13938 ENCORDER BD  ;Ver0.01;99/08",
	1, 9, 0, 0, 4, 0, 8,
	0, { 0 }, 0,
	{ 0 },
	{ "R0", "R1", "R2", "R3" }, { 0 }
};

static const struct jvs_board* const* mie_boards;
static unsigned mie_board_count;
static const UINT8* mie_eeprom_default;

static int crazy_mode;
static int hotd2p;
static UINT8 jvs_repeat_request[32][256];
static UINT8 jvs_receive_buffer[32][258];
static UINT32 jvs_receive_length[32];
static UINT8 eeprom[128];
static UINT8 firmware[0x10000];
static UINT16 jvs_coin_count[MIE_MAX_BOARDS][2];
static UINT8 jvs_coin_last[MIE_MAX_BOARDS];
static const struct mie_rs422_pipe* rs422_pipe;

/* the current maple frames, as bytes in the bus order */
static const UINT8* dma_buffer_in;
static UINT32 dma_count_in;
static UINT8* dma_buffer_out;
static UINT32 dma_count_out;

INLINE void w8(UINT8 data)
{
	*dma_buffer_out++ = data;
	dma_count_out++;
}

INLINE void w32(UINT32 data)
{
	w8(data);
	w8(data >> 8);
	w8(data >> 16);
	w8(data >> 24);
}

static void wptr(const void* src, UINT32 size)
{
	memcpy(dma_buffer_out, src, size);
	dma_buffer_out += size;
	dma_count_out += size;
}

static void reply(UINT8 code, UINT8 sizew)
{
	w8(code);
	w8(0x00);
	w8(0x20);
	w8(sizew);
}

#define PRIME32_1 2654435761U
#define PRIME32_2 2246822519U
#define PRIME32_3 3266489917U
#define PRIME32_4 668265263U
#define PRIME32_5 374761393U

INLINE UINT32 rotl32(UINT32 x, int r)
{
	return (x << r) | (x >> (32 - r));
}

INLINE UINT32 read32le(const UINT8* p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((UINT32)p[3] << 24);
}

/**
 * The xxHash 32 of the firmware, to identify the firmware with the Flycast values
 */
static UINT32 xxh32(const UINT8* p, UINT32 len, UINT32 seed)
{
	const UINT8* end = p + len;
	UINT32 h;

	if (len >= 16) {
		const UINT8* limit = end - 16;
		UINT32 v1 = seed + PRIME32_1 + PRIME32_2;
		UINT32 v2 = seed + PRIME32_2;
		UINT32 v3 = seed;
		UINT32 v4 = seed - PRIME32_1;
		do{
			v1 = rotl32(v1 + read32le(p) * PRIME32_2, 13) * PRIME32_1;
			v2 = rotl32(v2 + read32le(p + 4) * PRIME32_2, 13) * PRIME32_1;
			v3 = rotl32(v3 + read32le(p + 8) * PRIME32_2, 13) * PRIME32_1;
			v4 = rotl32(v4 + read32le(p + 12) * PRIME32_2, 13) * PRIME32_1;
			p += 16;
		} while (p <= limit);
		h = rotl32(v1, 1) + rotl32(v2, 7) + rotl32(v3, 12) + rotl32(v4, 18);
	} else
		h = seed + PRIME32_5;

	h += len;
	while (p + 4 <= end) {
		h += read32le(p) * PRIME32_3;
		h = rotl32(h, 17) * PRIME32_4;
		p += 4;
	}
	while (p < end) {
		h += *p * PRIME32_5;
		h = rotl32(h, 11) * PRIME32_1;
		p++;
	}
	h ^= h >> 15;
	h *= PRIME32_2;
	h ^= h >> 13;
	h *= PRIME32_3;
	h ^= h >> 16;
	return h;
}

static UINT32 read_port(const char* tag, UINT32 value)
{
	return tag ? readinputportbytag_safe(tag, value) : value;
}

#define JVS_OUT(b) buffer_out[length++] = b
#define JVS_STATUS1() JVS_OUT(1)

static void jvs_coins(unsigned board)
{
	const struct jvs_board* bd = mie_boards[board];
	UINT8 coins = read_port(bd->coin, 0);
	UINT8 pressed = coins & ~jvs_coin_last[board];
	int i;

	for (i = 0; i < 2; i++)
		if (pressed & (1 << i)) {
			jvs_coin_count[board][i]++;
			if (jvs_coin_count[board][i] == 16384)
				jvs_coin_count[board][i] = 0;
		}
	jvs_coin_last[board] = coins;
}

static UINT32 jvs_message(unsigned board, const UINT8* buffer_in, UINT32 length_in, UINT8* buffer_out)
{
	const struct jvs_board* bd = mie_boards[board];
	UINT8 jvs_cmd = buffer_in[0];
	UINT32 length = 0;
	UINT8* jvs_length;
	UINT8 calc_crc = 0;
	UINT32 i;

	if (jvs_cmd == 0xf0) /* JVS reset */
		return 0;
	if (jvs_cmd == 0xf1 && (length_in < 2 || buffer_in[1] != board + 1)) /* not for us */
		return 0;

	JVS_OUT(0xe0); /* sync */
	JVS_OUT(0); /* master node id */
	jvs_length = &buffer_out[length++];

	switch (jvs_cmd) {
	case 0xf1 : /* set board address */
		JVS_STATUS1(); /* status */
		JVS_STATUS1(); /* report */
		JVS_OUT(5);
		break;

	case 0x10 : /* read ID data */
	{
		const char* p;
		JVS_STATUS1();
		JVS_STATUS1();
		for (p = bd->id; *p != 0; )
			JVS_OUT(*p++);
		JVS_OUT(0);
	}
	break;

	case 0x11 : /* get command format version */
		JVS_STATUS1();
		JVS_STATUS1();
		JVS_OUT(0x11); /* 1.1 */
		break;

	case 0x12 : /* get JAMMA VIDEO version */
		JVS_STATUS1();
		JVS_STATUS1();
		JVS_OUT(0x20); /* 2.0 */
		break;

	case 0x13 : /* get communication version */
		JVS_STATUS1();
		JVS_STATUS1();
		JVS_OUT(0x10); /* 1.0 */
		break;

	case 0x14 : /* get slave features */
		JVS_STATUS1();
		JVS_STATUS1();

		JVS_OUT(1); /* digital inputs */
		JVS_OUT(bd->players);
		JVS_OUT(bd->digital_bits);
		JVS_OUT(0);

		if (bd->coins > 0) {
			JVS_OUT(2); /* coin inputs */
			JVS_OUT(bd->coins);
			JVS_OUT(0);
			JVS_OUT(0);
		}

		if (bd->analogs > 0) {
			JVS_OUT(3); /* analog inputs */
			JVS_OUT(bd->analogs); /* channel count */
			JVS_OUT(0x10); /* 16 bits per channel */
			JVS_OUT(0);
		}

		if (bd->encoders > 0) {
			JVS_OUT(4); /* rotary encoders */
			JVS_OUT(bd->encoders);
			JVS_OUT(0);
			JVS_OUT(0);
		}

		if (bd->lightguns > 0) {
			JVS_OUT(6); /* light gun */
			JVS_OUT(16); /* X bits */
			JVS_OUT(16); /* Y bits */
			JVS_OUT(bd->lightguns);
		}

		JVS_OUT(0x12); /* general output driver */
		JVS_OUT(bd->outputs);
		JVS_OUT(0);
		JVS_OUT(0);

		JVS_OUT(0); /* end of list */
		break;

	case 0x15 : /* master board ID */
		JVS_STATUS1();
		JVS_STATUS1();
		break;

	case 0x70 :
		JVS_STATUS1();
		JVS_STATUS1();
		if (buffer_in[2] == 3) {
			JVS_OUT(0x10);
			for (i = 0; i < 16; i++)
				JVS_OUT(0x7f);
		} else {
			JVS_OUT(2);
			JVS_OUT(3);
			JVS_OUT(1);
		}
		break;

	default :
		if ((jvs_cmd >= 0x20 && jvs_cmd <= 0x38) || jvs_cmd == 0x74) { /* read inputs and more */
			UINT32 cmdi;

			JVS_STATUS1(); /* status */
			for (cmdi = 0; cmdi < length_in; ) {
				switch (buffer_in[cmdi]) {
				case 0x20 : /* read digital input */
				{
					int player, j;
					JVS_STATUS1(); /* report byte */
					JVS_OUT(read_port(bd->system, 0));
					for (player = 0; player < buffer_in[cmdi + 1]; player++) {
						UINT32 value;
						if (bd->player_read)
							value = bd->player_read(player);
						else
							value = player < 2 ? read_port(bd->player[player], 0) : 0;
						for (j = 0; j < buffer_in[cmdi + 2]; j++)
							JVS_OUT(value >> ((1 - j) << 3));
					}
					cmdi += 3;
				}
				break;

				case 0x21 : /* read coins */
				{
					int slot;
					JVS_STATUS1(); /* report byte */
					jvs_coins(board);
					for (slot = 0; slot < buffer_in[cmdi + 1]; slot++) {
						UINT16 count = slot < 2 ? jvs_coin_count[board][slot] : 0;
						/* status (2 highest bits, 0: normal), coin count MSB */
						JVS_OUT((count >> 8) & 0x3f);
						/* coin count LSB */
						JVS_OUT(count);
					}
					cmdi += 2;
				}
				break;

				case 0x22 : /* read analog inputs */
				{
					int axis;
					JVS_STATUS1(); /* report byte */
					for (axis = 0; axis < buffer_in[cmdi + 1]; axis++) {
						UINT16 value;
						if (bd->analog_read)
							value = bd->analog_read(axis);
						else
							value = axis < 8 ? read_port(bd->analog[axis], 0x8000) : 0x8000;
						JVS_OUT(value >> 8);
						JVS_OUT(value);
					}
					cmdi += 2;
				}
				break;

				case 0x23 : /* read rotary encoders */
				{
					int chan;
					JVS_STATUS1(); /* report byte */
					for (chan = 0; chan < buffer_in[cmdi + 1]; chan++) {
						UINT16 value = chan < 4 ? read_port(bd->rotary[chan], 0x8000) : 0x8000;
						JVS_OUT(value >> 8);
						JVS_OUT(value);
					}
					cmdi += 2;
				}
				break;

				case 0x25 : /* read screen pos inputs */
				{
					UINT16 x, y;
					if (bd->lightgun_read) {
						/* the channel is 1 based */
						bd->lightgun_read(buffer_in[cmdi + 1] - 1, &x, &y);
					} else {
						int hit = read_port(bd->lightgun[2], 0) != 0;
						x = read_port(bd->lightgun[0], 0x0800);
						y = read_port(bd->lightgun[1], 0x0800);
						/* unknown value, needs to be non-zero for touch to actually work */
						if (hit) {
							x |= 0xf000;
							y |= 0xf000;
						}
					}
					JVS_STATUS1(); /* report byte */
					JVS_OUT(x >> 8);
					JVS_OUT(x);
					JVS_OUT(y >> 8);
					JVS_OUT(y);
					cmdi += 2;
				}
				break;

				case 0x32 : /* switched outputs */
					JVS_STATUS1(); /* report byte */
					if (bd->output && buffer_in[cmdi + 1] != 0)
						bd->output(buffer_in[cmdi + 2]);
					cmdi += buffer_in[cmdi + 1] + 2;
					break;

				case 0x33 : /* analog output */
					JVS_STATUS1(); /* report byte */
					cmdi += buffer_in[cmdi + 1] + 2;
					break;

				case 0x30 : /* substract coin */
				case 0x31 : /* add coin */
					if (buffer_in[cmdi + 1] >= 1 && buffer_in[cmdi + 1] <= 2) {
						int count = (buffer_in[cmdi + 2] << 8) + buffer_in[cmdi + 3];
						jvs_coin_count[board][buffer_in[cmdi + 1] - 1] += buffer_in[cmdi] == 0x30 ? -count : count;
					}
					JVS_STATUS1(); /* report byte */
					cmdi += 4;
					break;

				case 0x38 : /* switched output by id */
					JVS_STATUS1(); /* report byte */
					cmdi += 3;
					break;

				case 0x74 : /* custom: used to read and write the board serial port (touch de uno) */
					cmdi += buffer_in[cmdi + 1] + 2;
					JVS_STATUS1(); /* report */
					JVS_OUT(0xf); /* printer ok */
					break;

				default :
					JVS_OUT(2); /* report byte: command error */
					cmdi = length_in; /* ignore subsequent commands */
					break;
				}
			}
		} else
			JVS_OUT(2); /* unknown command */
		break;
	}

	*jvs_length = length - 2;

	for (i = 1; i < length; i++)
		calc_crc = calc_crc + buffer_out[i];
	JVS_OUT(calc_crc);

	return length;
}

/**
 * The high level bridge asks the information of a board with one command for
 * message, but the program of a real MIE puts them all together.
 */
unsigned mie_jvs_message(unsigned node, const UINT8* data, unsigned length, UINT8* reply)
{
	UINT8 part[512];
	unsigned size = 0, count, i;
	UINT8 checksum = 0;

	if (node - 1 >= mie_board_count)
		return 0;
	while (length) {
		unsigned step = data[0] >= 0x10 && data[0] <= 0x14 ? 1 : length;

		/* sync, master node, length, status, reports, checksum */
		count = jvs_message(node - 1, data, step, part);
		if (!count)
			break;
		if (!size) {
			memcpy(reply, part, 4);
			size = 4;
		}
		memcpy(reply + size, part + 4, count - 5);
		size += count - 5;
		data += step;
		length -= step;
	}
	if (!size)
		return 0;
	reply[2] = size - 2;
	for (i = 1; i < size; ++i)
		checksum += reply[i];
	reply[size++] = checksum;
	return size;
}

static UINT8 sense_line(UINT32 node_id)
{
	return node_id == mie_board_count ? 0x8e : 0x8f;
}

static void send_jvs_message(UINT32 node_id, UINT32 channel, UINT32 length, const UINT8* data)
{
	if (node_id - 1 < mie_board_count) {
		UINT8 temp_buffer[256 + 64];
		UINT32 out_len = jvs_message(node_id - 1, data, length, temp_buffer);
		if (out_len > 0) {
			UINT8* pbuf = &jvs_receive_buffer[channel][jvs_receive_length[channel]];
			if (jvs_receive_length[channel] + out_len + 3 <= sizeof(jvs_receive_buffer[0])) {
				if (crazy_mode) {
					pbuf[0] = 0x00; /* 0: ok, 2: timeout, 3: dest node !=0, 4: checksum failed */
					pbuf[1] = out_len;
					memcpy(&pbuf[2], temp_buffer, out_len);
					jvs_receive_length[channel] += out_len + 2;
				} else {
					pbuf[0] = node_id;
					pbuf[1] = 0x00; /* 0: ok, 2: timeout, 3: dest node !=0, 4: checksum failed */
					pbuf[2] = out_len;
					memcpy(&pbuf[3], temp_buffer, out_len);
					jvs_receive_length[channel] += out_len + 3;
				}
			}
		}
	}
}

static void send_jvs_messages(UINT32 node_id, UINT32 channel, int use_repeat, UINT32 length, const UINT8* data, int repeat_first)
{
	UINT8 temp_buffer[512];
	UINT32 i;

	length = MIN(length, 255);
	if (data)
		memcpy(temp_buffer, data, length);

	if (node_id == 0xff) {
		for (i = 0; i < mie_board_count; i++)
			send_jvs_message(i + 1, channel, length, temp_buffer);
	} else if (node_id >= 1 && node_id <= 32) {
		UINT32 repeat_len = jvs_repeat_request[node_id - 1][0];
		if (use_repeat && repeat_len > 0) {
			if (repeat_first) {
				memmove(temp_buffer + repeat_len, temp_buffer, length);
				memcpy(temp_buffer, &jvs_repeat_request[node_id - 1][1], repeat_len);
			} else
				memcpy(temp_buffer + length, &jvs_repeat_request[node_id - 1][1], repeat_len);
			length += repeat_len;
		}
		send_jvs_message(node_id, channel, length, temp_buffer);
	}
}

static void receive_jvs_messages(UINT32 channel)
{
	const UINT32 header_length = sizeof(UINT32) * 5 + 3;
	UINT32 dword_length = (jvs_receive_length[channel] + header_length - 1) / 4 + 1;

	if (jvs_receive_length[channel] == 0) {
		reply(MDRS_JVSReply, 5);
		w8(0x32);
	} else {
		reply(MDRS_JVSReply, dword_length);
		w8(0x16);
	}
	w8(0xff);
	w8(0xff);
	w8(0xff);
	w32(0xffffff00);
	w32(0);
	w32(0);

	if (jvs_receive_length[channel] == 0) {
		w32(0);
		return;
	}

	w8(0);
	w8(channel);
	if (crazy_mode)
		w8(0x8e);
	else
		/* bit 0 is sense line level. If set during F1 <n>, more I/O boards need addressing */
		w8(sense_line(jvs_receive_buffer[channel][0]));

	memcpy(dma_buffer_out, jvs_receive_buffer[channel], jvs_receive_length[channel]);
	memset(dma_buffer_out + jvs_receive_length[channel], 0, dword_length * 4 - header_length - jvs_receive_length[channel]);
	dma_buffer_out += dword_length * 4 - header_length;
	dma_count_out += dword_length * 4 - header_length;
	jvs_receive_length[channel] = 0;
}

static void handle_86_subcommand(void)
{
	UINT32 subcode;
	UINT8 node_id = 0;
	const UINT8* cmd = 0;
	UINT32 len = 0;
	UINT8 channel = 0;

	if (dma_count_in == 0) {
		reply(MDRS_JVSReply, 0);
		return;
	}
	subcode = dma_buffer_in[0];

	/* CT fw uses 13 as a 17, and 17 as 13 and also uses 19 */
	if (crazy_mode) {
		switch (subcode) {
		case 0x13 :
			subcode = 0x17;
			break;
		case 0x17 :
			subcode = 0x13;
			break;
		}
	}

	if (dma_count_in >= 3) {
		if (subcode != 0x13 && dma_count_in >= 8) {
			node_id = dma_buffer_in[6];
			len = dma_buffer_in[7];
			cmd = &dma_buffer_in[8];
			channel = dma_buffer_in[5] & 0x1f;
		} else {
			node_id = dma_buffer_in[1];
			len = dma_buffer_in[2];
			cmd = &dma_buffer_in[3];
		}
	}

	switch (subcode) {
	case 0x13 : /* store repeated request */
		if (len > 0 && node_id > 0 && node_id <= 0x1f) {
			jvs_repeat_request[node_id - 1][0] = len;
			memcpy(&jvs_repeat_request[node_id - 1][1], cmd, len);
		}
		reply(MDRS_JVSReply, 1);
		w8(dma_buffer_in[0] + 1); /* subcommand + 1 */
		w8(0);
		w8(len + 1);
		w8(0);
		break;

	case 0x15 : /* receive JVS data */
		receive_jvs_messages(dma_buffer_in[1]);
		if (hotd2p) {
			send_jvs_messages(node_id, channel, 1, len, cmd, 0);
			reply(MDRS_JVSReply, 1);
			w8(0x18); /* always */
			w8(channel);
			w8(sense_line(node_id));
			w8(0);
		}
		break;

	case 0x17 : /* transmit without repeat */
		jvs_receive_length[channel] = 0;
		send_jvs_messages(node_id, channel, 0, len, cmd, 0);
		reply(MDRS_JVSReply, 1);
		w8(0x18); /* always */
		w8(channel);
		w8(0x8e);
		w8(0);
		break;

	case 0x19 : /* transmit with repeat */
		jvs_receive_length[channel] = 0;
		send_jvs_messages(node_id, channel, 1, len, cmd, 1);
		reply(MDRS_JVSReply, 1);
		w8(0x18); /* always */
		w8(channel);
		w8(sense_line(node_id));
		w8(0);
		break;

	case 0x21 : /* transmit with repeat */
		jvs_receive_length[channel] = 0;
		send_jvs_messages(node_id, channel, 1, len, cmd, 0);
		reply(MDRS_JVSReply, 1);
		w8(0x18); /* always */
		w8(channel);
		w8(sense_line(node_id));
		w8(0);
		break;

	case 0x35 : /* receive then transmit with repeat (15 then 27) */
		receive_jvs_messages(channel);
	/* fall through */

	case 0x27 : /* transmit with repeat */
	{
		UINT32 cmd_count = dma_buffer_in[6];
		UINT32 idx = 7;
		UINT32 i;

		jvs_receive_length[channel] = 0;
		for (i = 0; i < cmd_count && idx + 2 <= dma_count_in; i++) {
			node_id = dma_buffer_in[idx];
			len = dma_buffer_in[idx + 1];
			cmd = &dma_buffer_in[idx + 2];
			idx += len + 2;
			send_jvs_messages(node_id, channel, 1, len, cmd, 0);
		}

		reply(MDRS_JVSReply, 1);
		w8(0x26);
		w8(channel);
		w8(sense_line(node_id));
		w8(0);
	}
	break;

	case 0x33 : /* receive then transmit with repeat (15 then 21) */
		receive_jvs_messages(channel);
		send_jvs_messages(node_id, channel, 1, len, cmd, 0);
		reply(MDRS_JVSReply, 1);
		w8(0x18); /* always */
		w8(channel);
		w8(sense_line(node_id));
		w8(0);
		break;

	case 0x0b : /* EEPROM write */
	{
		int address = dma_buffer_in[1] % sizeof(eeprom);
		int size = MIN((int)sizeof(eeprom) - address, dma_buffer_in[2]);
		memcpy(eeprom + address, dma_buffer_in + 4, size);
		reply(MDRS_JVSReply, 1);
		wptr(eeprom, 4);
	}
	break;

	case 0x03 : /* EEPROM read */
	{
		int address = dma_buffer_in[1] % sizeof(eeprom);
		int size = sizeof(eeprom) - address;
		reply(MDRS_JVSReply, sizeof(eeprom) / 4);
		wptr(eeprom + address, size);
	}
	break;

	case 0x31 : /* DIP switches */
		reply(MDRS_JVSReply, 5);
		w8(0x32);
		w8(0xff); /* in(0) */
		w8(0xff); /* in(1) */
		w8(0xff); /* in(2) */
		w8(0x00);
		w8(0xff); /* in(4) */
		/* in(5) bit 0: 1=VGA, 0=NTSCi, bits 4-6: test and service buttons */
		w8(read_port("MIE.5", 0xf9));
		w8(0xff); /* in(6) */
		w32(0x00);
		w32(0x00);
		w32(0x00);
		break;

	case 0x01 :
		reply(MDRS_JVSReply, 1);
		w8(0x2);
		w8(0x0);
		w8(0x0);
		w8(0x0);
		break;

	case 0x41 : /* RS422 reset */
		if (rs422_pipe)
			while (rs422_pipe->available())
				rs422_pipe->read();
		break;

	case 0x47 : /* RS422 send data */
		if (rs422_pipe)
			rs422_pipe->write(dma_buffer_in[4]);
		break;

	case 0x49 :
	case 0x4b :
	case 0x4f :
		break;

	case 0x4d : /* RS422 receive data */
	{
		int avail = rs422_pipe ? MIN(rs422_pipe->available(), 0xfe) : 0;
		int i;
		reply(MDRS_JVSReply, 1 + (avail + 3) / 4);
		w8(0);
		w8(0);
		w8(0);
		w8(avail == 0 ? 0xff : avail); /* 0xff is no data, else the byte count */
		for (i = 0; i < ((avail + 3) / 4) * 4; i++)
			w8(i >= avail ? 0 : rs422_pipe->read());
	}
	break;

	default :
		reply(MDRE_UnknownCmd, 0);
		break;
	}
}

static void firmware_loaded(UINT32 hash)
{
	int i;

	hotd2p = hash == 0xa6784e26;
	crazy_mode = hash == 0xa7c50459 /* CT */
		|| hash == 0xae841e36 /* HOTD2 */
		|| hotd2p;
	for (i = 0; i < 32; i++)
		jvs_repeat_request[i][0] = 0;
}

/**
 * The commands with a reply generated by the bridge itself, -1 for the others
 */
static int mie_dma(UINT32 cmd)
{
	switch (cmd) {
	case MDC_JVSSelfTest :
		w32(0);
		return MDRS_JVSSelfTestReply;
	case MDC_DeviceRequest :
		return MDRS_DeviceStatus;
	case MDC_AllStatusReq :
		return MDRS_DeviceStatusAll;
	case MDC_DeviceReset :
	case MDC_DeviceKill :
		return MDRS_DeviceReply;
	}
	return -1;
}

unsigned mie_maple(const UINT32* request, unsigned words, UINT32* out)
{
	UINT8 in_bytes[256 * 4] = { 0 };
	UINT8 out_bytes[512 * 4];
	UINT32 cmd;
	unsigned i;
	int resp;

	words = MIN(words, 256);
	for (i = 0; i < words; i++) {
		in_bytes[i * 4] = request[i];
		in_bytes[i * 4 + 1] = request[i] >> 8;
		in_bytes[i * 4 + 2] = request[i] >> 16;
		in_bytes[i * 4 + 3] = request[i] >> 24;
	}

	dma_buffer_in = in_bytes + 4;
	dma_count_in = words * 4 - 4;
	dma_buffer_out = out_bytes + 4;
	dma_count_out = 0;
	cmd = in_bytes[0];

	resp = mie_dma(cmd);
	if (resp >= 0) {
		UINT32 reci = in_bytes[1];
		UINT32 sender = in_bytes[2];
		out_bytes[0] = resp;
		out_bytes[1] = sender;
		out_bytes[2] = reci;
		out_bytes[3] = dma_count_out / 4;
		dma_count_out += 4;
	} else {
		dma_buffer_out = out_bytes;
		switch (cmd) {
		case MDC_JVSCommand :
			handle_86_subcommand();
			break;

		case MDC_JVSUploadFirmware :
			if (dma_buffer_in[1] == 0xff) {
				firmware_loaded(xxh32(firmware, sizeof(firmware), 0));
				memset(firmware, 0, sizeof(firmware));
				reply(MDRS_DeviceReply, 0);
			} else {
				int xfer_bytes = dma_buffer_in[0] == 0xff ? 0x1c : 0x18;
				UINT16 addr = (dma_buffer_in[2] << 8) + dma_buffer_in[3];
				UINT8 sum = 0;
				for (i = 0; i < xfer_bytes && addr + i < sizeof(firmware); i++)
					firmware[addr + i] = dma_buffer_in[4 + i];
				for (i = 0; i < 0x1c; i++)
					sum += dma_buffer_in[i];
				reply(MDC_JVSUploadFirmware, 1);
				w32(sum);
				reply(MDRS_DeviceReply, 0);
			}
			break;

		case MDC_JVSGetId :
		{
			static const char id[56] = "315-6149    COPYRIGHT SEGA ENTERPRISES CO,LTD.  1998";
			reply(MDRS_JVSGetIdReply, 7);
			wptr(id, 28);
			reply(MDRS_JVSGetIdReply, 5);
			wptr(id + 28, 20);
		}
		break;

		default :
			reply(MDRE_UnknownCmd, 0);
			break;
		}
	}

	for (i = 0; i < dma_count_out / 4; i++)
		out[i] = read32le(out_bytes + i * 4);

	/* the buffers are local, don't keep their addresses */
	dma_buffer_in = 0;
	dma_buffer_out = 0;

	return dma_count_out / 4;
}

void mie_init(const struct jvs_board* const* boards, unsigned count)
{
	mie_boards = boards;
	mie_board_count = MIN(count, MIE_MAX_BOARDS);
	mie_eeprom_default = 0;
	rs422_pipe = 0;

	state_save_register_global(crazy_mode);
	state_save_register_global(hotd2p);
	state_save_register_global_2d_array(jvs_repeat_request);
	state_save_register_global_2d_array(jvs_receive_buffer);
	state_save_register_global_array(jvs_receive_length);
	state_save_register_global_array(firmware);
	state_save_register_global_array(eeprom);
	state_save_register_global_array(jvs_coin_last);
	state_save_register_global_array(jvs_coin_count[0]);
	state_save_register_global_array(jvs_coin_count[1]);
	state_save_register_global_array(jvs_coin_count[2]);
	state_save_register_global_array(jvs_coin_count[3]);
}

void mie_set_eeprom(const UINT8* data)
{
	mie_eeprom_default = data;
}

void mie_set_rs422(const struct mie_rs422_pipe* pipe)
{
	rs422_pipe = pipe;
}

const struct mie_rs422_pipe* mie_get_rs422(void)
{
	return rs422_pipe;
}

void mie_reset(void)
{
	crazy_mode = 0;
	hotd2p = 0;
	memset(jvs_repeat_request, 0, sizeof(jvs_repeat_request));
	memset(jvs_receive_length, 0, sizeof(jvs_receive_length));
	memset(jvs_coin_count, 0, sizeof(jvs_coin_count));
	memset(jvs_coin_last, 0, sizeof(jvs_coin_last));
}

/**
 * The first record of the EEPROM holds the BIOS settings, at the offsets:
 * 0 CRC of the bytes 2-17, 2 vertical screen (bit 0) and attract sound
 * (bit 4), 3 game serial ID, 7 unknown, 8 coin chute type (bit 0) and
 * cabinet type (bits 4-5), 9 coin setting - 1, 10 coin to credit, 11 and
 * 12 chute multipliers, 13 bonus adder, 14-17 coin sequences. The bytes
 * 18-35 repeat the record.
 */
UINT16 mie_eeprom_crc(const UINT8* buf, int size)
{
	UINT32 n = 0xdebdeb00;
	int i, c;

	for (i = 0; i <= size; i++) {
		/* the last round shifts in no data */
		if (i < size)
			n = (n & 0xffffff00) + buf[i];
		for (c = 0; c < 8; c++) {
			if (n & 0x80000000)
				n = (n << 1) + 0x10210000;
			else
				n <<= 1;
		}
	}
	return n >> 16;
}

static void eeprom_write(unsigned offset, UINT8 value)
{
	UINT16 crc;

	eeprom[offset] = value;
	eeprom[offset + 18] = value;
	crc = mie_eeprom_crc(eeprom + 2, 16);
	eeprom[0] = eeprom[18] = crc & 0xff;
	eeprom[1] = eeprom[19] = crc >> 8;
}

/**
 * Sets the game, cabinet and screen orientation with the values of the
 * cartridge header, as the BIOS expects them already configured by the
 * operator, otherwise the games stop with a caution or error screen.
 */
void mie_configure_eeprom(const UINT8* header)
{
	const UINT8* game_id = header + 0x134;
	const UINT8* coin = header + 0x1e0;
	UINT8 cabinet = header[0x429];
	UINT8 vertical = header[0x42b];

	if (memcmp(game_id, eeprom + 3, 4) != 0) {
		int i;

		for (i = 0; i < 4; i++)
			eeprom_write(3 + i, game_id[i]);
		eeprom_write(7, 9);
		if (cabinet & 8)
			eeprom_write(8, 0x30);
		else if (cabinet & 4)
			eeprom_write(8, 0x20);
		else if (cabinet & 2)
			eeprom_write(8, 0x10);
		else
			eeprom_write(8, 0);
		if (coin[0] == 1) {
			/* settings of the cartridge, without the attract sound disable flag */
			eeprom_write(2, (coin[1] & 1) | 0x10);
			if (coin[2] == 1)
				eeprom_write(8, eeprom[8] | 1); /* individual coin chute */
			eeprom_write(9, coin[3] - 1);
			eeprom_write(10, MAX(coin[6], 1));
			eeprom_write(11, MAX(coin[4], 1));
			eeprom_write(12, MAX(coin[5], 1));
			eeprom_write(13, coin[7]);
			eeprom_write(14, coin[8] | (coin[9] << 4));
			eeprom_write(15, coin[10] | (coin[11] << 4));
			eeprom_write(16, coin[12] | (coin[13] << 4));
			eeprom_write(17, coin[14] | (coin[15] << 4));
		} else {
			/* settings of the BIOS */
			eeprom_write(2, (vertical & 2) ? 0x11 : 0x10);
			eeprom_write(9, 0);
			eeprom_write(10, 1);
			eeprom_write(11, 1);
			eeprom_write(12, 1);
			eeprom_write(13, 0);
			eeprom_write(14, 0x11);
			eeprom_write(15, 0x11);
			eeprom_write(16, 0x11);
			eeprom_write(17, 0x11);
		}
	}

	/* screen orientation */
	if (vertical == 2)
		eeprom_write(2, eeprom[2] | 1);
	else if (vertical == 1)
		eeprom_write(2, eeprom[2] & ~1);

	/* number of players */
	if (cabinet != 0 && cabinet < 0x10) {
		int players = eeprom[8] >> 4;
		if (!(cabinet & (1 << players))) {
			UINT8 chute = eeprom[8] & 1;
			if (cabinet & 8)
				eeprom_write(8, 0x30 | chute);
			else if (cabinet & 4)
				eeprom_write(8, 0x20 | chute);
			else if (cabinet & 2)
				eeprom_write(8, 0x10 | chute);
			else
				eeprom_write(8, chute);
		}
	}
}

NVRAM_HANDLER(mie)
{
	if (read_or_write)
		nvram_write(file, "mie_eeprom", eeprom, sizeof(eeprom));
	else if (!nvram_read(file, "mie_eeprom", eeprom, sizeof(eeprom))) {
		if (mie_eeprom_default)
			memcpy(eeprom, mie_eeprom_default, sizeof(eeprom));
		else
			memset(eeprom, 0xff, sizeof(eeprom));
	}
}

