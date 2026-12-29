// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * Namco System 246 arcade board.
 *
 * It has the controls with the JVS protocol, the additional memory, the backup
 * memory, and a serial port for the steering wheel. The games access them with
 * servers in the IOP, that are here in C.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this board. It's derived from the Play! emulator,
 * converted to C, with the controls read when the game asks for them.
 */

#include "driver.h"
#include "ps2iop.h"

#define EXT_RAM_SIZE 0x6000000
#define BACKUP_RAM_SIZE 0x10000

#define SERVER_MEMORY 0x76500001
#define SERVER_JVS 0x76500003
#define SERVER_FEEDBACK 0x76500004
#define SERVER_SERIAL 0x00830120

/* addresses used in the requests of memory */
#define AREA_EXT_RAM 4
#define AREA_BACKUP 5
#define AREA_BACKUP_OLD 6
#define ADDRESS_JVS_RECEIVE 0x60002000
#define ADDRESS_JVS_SEND 0x60002300

#define JVS_MAGIC 0x3e6f
#define JVS_SYNC 0xe0
#define JVS_STATUS 0x5210

#define SERIAL_MAX 256
#define GUN_MAX 0x3ff

struct ps2_jvs_config ps2_jvs_config;

static UINT8* ext_ram;
static UINT8* backup_ram;

static struct {
	UINT32 receive; /* buffers of the EE */
	UINT32 send;
	UINT32 coin[2];
	UINT32 coin_last;
	UINT32 sequence; /* of the last request */
	UINT32 wheel_report;
	UINT32 wheel_packet;
	UINT32 counter;
	UINT32 serial_size;
	UINT8 serial[SERIAL_MAX];
} jvs;

static UINT8* ee_ptr(UINT32 address)
{
	return ps2_ram + (address & (ps2_ram_size - 1));
}

/**
 * Memory of a transfer. An odd address is in the memory of the IOP.
 */
static UINT8* transfer_ptr(UINT32 address)
{
	if (address & 1)
		return ps2_iop_ptr(address & ~1);
	return ee_ptr(address);
}

/**
 * Copy from or to a memory with a limited size.
 */
static void area_copy(UINT8* area, UINT32 area_size, UINT32 address, void* data, UINT32 size, int write)
{
	if (address >= area_size || size > area_size - address) {
		logerror("ps2jvs: Access out of the memory at %x size %x\n", address, size);
		return;
	}
	if (write)
		memcpy(area + address, data, size);
	else
		memcpy(data, area + address, size);
}

void ps2_ext_ram(UINT32 address, void* data, UINT32 size, int write)
{
	area_copy(ext_ram, EXT_RAM_SIZE, address, data, size, write);
}

/*
 * Controls
 */

static UINT32 input(const char* tag)
{
	return readinputportbytag_safe(tag, 0);
}

static UINT8* put16(UINT8* p, UINT32 value)
{
	*p++ = value >> 8;
	*p++ = value;
	return p;
}

/**
 * Check if a gun is pointed out of the screen. It's when it reaches the border.
 */
static int gun_out(UINT32 gun)
{
	UINT32 x = input(gun ? "GUNX2" : "GUNX");
	UINT32 y = input(gun ? "GUNY2" : "GUNY");

	return x == 0 || x == GUN_MAX || y == 0 || y == GUN_MAX;
}

/**
 * Put the position of a gun.
 */
static UINT8* put_position(UINT8* p, UINT32 gun)
{
	const struct ps2_jvs_config* c = &ps2_jvs_config;
	INT32 x = input(gun ? "GUNX2" : "GUNX");
	INT32 y = input(gun ? "GUNY2" : "GUNY");

	/* with a sensor active out of the screen, the position is still valid */
	if (!c->gun_sensor_out && gun_out(gun)) {
		p = put16(p, 0xffff);
		return put16(p, 0xffff);
	}

	/* the image can be smaller than the screen */
	x = x * c->gun_x_scale / (GUN_MAX + 1) + c->gun_x_offset;
	y = y * c->gun_y_scale / (GUN_MAX + 1) + c->gun_y_offset;

	p = put16(p, MIN(MAX(x, 0), 0xffff));
	return put16(p, MIN(MAX(y, 0), 0xffff));
}

static UINT32 switches(UINT32 player)
{
	const struct ps2_jvs_config* c = &ps2_jvs_config;
	UINT32 value;

	if (player > 1)
		return 0;

	value = input(player ? "P2" : "P1");
	if (c->gun_sensor && gun_out(player) == c->gun_sensor_out)
		value |= c->gun_sensor;

	return value;
}

static UINT8* put_feature(UINT8* p, UINT8 a, UINT8 b, UINT8 c, UINT8 d)
{
	*p++ = a;
	*p++ = b;
	*p++ = c;
	*p++ = d;
	return p;
}

static UINT8* put_features(UINT8* p)
{
	p = put_feature(p, 0x02, 2, 0, 0); /* coins */
	p = put_feature(p, 0x01, 2, 16, 0); /* switches */
	switch (ps2_jvs_config.mode) {
	case PS2_JVS_DRIVE :
		p = put_feature(p, 0x03, 3, 16, 0); /* analog */
		break;
	case PS2_JVS_GUN :
		p = put_feature(p, 0x06, 16, 16, 1); /* position */
		p = put_feature(p, 0x12, 16, 0, 0); /* outputs */
		p = put_feature(p, 0x03, 2, 16, 0);
		break;
	case PS2_JVS_TOUCH :
		p = put_feature(p, 0x06, 16, 16, 1);
		break;
	}
	*p++ = 0;
	return p;
}

/**
 * Position of the wheel, gas and brake, in the range expected by the game.
 */
static UINT32 analog(UINT32 i)
{
	static const char* const tag[] = { "WHEEL", "GAS", "BRAKE" };
	const UINT16* limit = ps2_jvs_config.analog[i];
	UINT32 value = input(tag[i]) << 8;

	/* the center 0x80 of the wheel is exactly in the middle of the limits */
	if (limit[1])
		value = limit[0] + (value * (limit[1] - limit[0]) >> 16);
	return value;
}

static UINT8* put_analog(UINT8* p, UINT32 count)
{
	UINT32 i;

	if (ps2_jvs_config.mode == PS2_JVS_GUN)
		return put_position(p, 0);
	for (i = 0; i < count; ++i)
		p = put16(p, i < 3 ? analog(i) : 0);
	return p;
}

/**
 * Execute a packet, writing the answer.
 */
static void jvs_packet(const UINT8* request, UINT8* reply, int repeated)
{
	const UINT8* p = request + 3;
	const UINT8* end = p + request[2] - 1; /* without the checksum */
	UINT8* out = reply;
	const char* id = ps2_jvs_config.board ? ps2_jvs_config.board : "namco ltd.;TSS-I/O;Ver2.11;GUN-EXTENTION";
	UINT32 n, i;

	if (request[0] != JVS_SYNC || request[2] == 0)
		return;

	*out++ = JVS_SYNC;
	*out++ = 0; /* host */
	++out;
	*out++ = 1; /* packet received */

	while (p < end) {
		UINT8 command = *p++;

		switch (command) {
		case 0xf0 : /* reset */
			++p;
			break;
		case 0xf1 : /* set address */
			++p;
			*out++ = 1;
			break;
		case 0x10 : /* identification */
			*out++ = 1;
			strcpy((char*)out, id);
			out += strlen(id) + 1;
			break;
		case 0x11 : /* command revision */
			*out++ = 1;
			*out++ = 0x13;
			break;
		case 0x12 : /* protocol revision */
			*out++ = 1;
			*out++ = 0x30;
			break;
		case 0x13 : /* communication version */
			*out++ = 1;
			*out++ = 0x10;
			break;
		case 0x14 : /* features */
			*out++ = 1;
			out = put_features(out);
			break;
		case 0x15 : /* name of the main board */
			while (p < end && *p)
				++p;
			++p;
			break;
		case 0x20 : /* switches */
			*out++ = 1;
			*out++ = input("SYSTEM") & 0x80;
			for (i = 0; i < p[0]; ++i) {
				UINT32 value = switches(i);
				for (n = 0; n < p[1]; ++n)
					*out++ = n < 2 ? value >> (n * 8) : 0;
			}
			p += 2;
			break;
		case 0x21 : /* coins */
			*out++ = 1;
			for (i = 0; i < p[0]; ++i)
				out = put16(out, i < 2 ? jvs.coin[i] & 0x3fff : 0);
			++p;
			break;
		case 0x22 : /* analog */
			*out++ = 1;
			out = put_analog(out, *p++);
			break;
		case 0x25 : /* position */
			*out++ = 1;
			out = put_position(out, *p++ == 2);
			break;
		case 0x30 : /* decrease the coins */
			if (p[0] >= 1 && p[0] <= 2 && !repeated) {
				n = (p[1] << 8) | p[2];
				jvs.coin[p[0] - 1] -= MIN(n, jvs.coin[p[0] - 1]);
			}
			p += 3;
			*out++ = 1;
			break;
		case 0x35 : /* increase the coins */
			if (p[0] >= 1 && p[0] <= 2 && !repeated)
				jvs.coin[p[0] - 1] += (p[1] << 8) | p[2];
			p += 3;
			*out++ = 1;
			break;
		case 0x32 : /* outputs */
			p += 1 + p[0];
			*out++ = 1;
			break;
		default :
			logerror("ps2jvs: Command %02x not supported\n", command);
			p = end;
			break;
		}
	}

	reply[2] = out - reply - 2; /* with the checksum */
	n = 0;
	for (i = 1; reply + i < out; ++i)
		n += reply[i];
	*out = n;
}

/**
 * Fill the buffer of the state of the interface, as an answer to the last request.
 */
static void jvs_exchange(UINT32 receive, UINT32 version, int memory_request)
{
	const UINT8* request = ee_ptr(jvs.send);
	const UINT16* in = (const UINT16*)request;
	UINT8* reply = ee_ptr(receive);
	UINT16* out = (UINT16*)reply;

	out[0] = in[0];
	if (in[0] != JVS_MAGIC)
		return;

	out[1] = version;
	if (memory_request) {
		out[0x14] = in[0x08];
		out[0x21] = in[0x0d];
		/*
		 * Dip switches: 0x80 test mode, 0x40 level of the video signal,
		 * 0x20 31 kHz, 0x10 separate sync.
		 */
		reply[0x30] = 0x70 | (input("SYSTEM") & 0x80);
	}
	if (in[0x0c]) {
		/*
		 * The second packet is repeated at any exchange, and the first one is
		 * used for the requests done once, like the decrease of the coins.
		 */
		int second = request[0x122] == JVS_SYNC;
		int repeated = second && jvs.sequence == in[0x0c];
		jvs_packet(request + 0x22, reply + 0x5a, repeated);
		if (second)
			jvs_packet(request + 0x122, reply + 0x15a, 0);
		jvs.sequence = in[0x0c];
		reply[0x57] = ++jvs.counter; /* zoidsinf ends a request when it changes */
		out[0x20] = in[0x0c];
		out[0x21] = in[0x0d];
		out[0x14] = in[0x08];
	}
	if (memory_request || in[0x0c]) {
		out[0x15] = JVS_STATUS;
		out[0x16] = JVS_STATUS;
		out[0x17] = JVS_STATUS;
	}
}

/**
 * Fill the image of the controls, used by Ridge Racer V in place of the packets. The
 * game checks that the counter changes.
 */
static void controls_image(void)
{
	UINT8* image = ee_ptr(jvs.receive);
	UINT32 value = switches(0);
	UINT32 i;

	++jvs.counter;
	image[0x0e] = jvs.counter;
	image[0x0f] = jvs.counter >> 8;
	image[0x40] = value >> 8;
	image[0x41] = value;
	for (i = 0; i < 3; ++i) {
		UINT32 position = analog(i);
		image[0x80 + i * 2] = position;
		image[0x81 + i * 2] = position >> 8;
	}
	image[0xc0] = jvs.coin[0];
	image[0xe2] = input("SYSTEM") & 0x80;
}

/*
 * Servers
 */

static void memory_request(UINT32* info)
{
	UINT32 source = info[1];
	UINT32 target = info[2];
	UINT32 size = info[3];

	if (target == ADDRESS_JVS_SEND) {
		jvs.send = source;
	} else if (source == ADDRESS_JVS_RECEIVE) {
		if (jvs.send)
			jvs_exchange(target, 0x208, 1);
	} else if (source >> 28 == AREA_EXT_RAM) {
		ps2_ext_ram(source & 0x0fffffff, transfer_ptr(target), size, 0);
	} else if (source >> 28 == AREA_BACKUP) {
		area_copy(backup_ram, BACKUP_RAM_SIZE, source & 0x0fffffff, transfer_ptr(target), size, 0);
		info[0] = size;
	} else if (target >> 28 == AREA_EXT_RAM) {
		ps2_ext_ram(target & 0x0fffffff, transfer_ptr(source), size, 1);
	} else if (target >> 28 == AREA_BACKUP) {
		area_copy(backup_ram, BACKUP_RAM_SIZE, target & 0x0fffffff, transfer_ptr(source), size, 1);
		info[0] = size;
	} else {
		logerror("ps2jvs: Memory request from %08x to %08x size %x not supported\n", source, target, size);
	}
}

static int memory_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	UINT32 i;

	if ((function != 2 && function != 3) || args_size < 0x10) {
		logerror("ps2jvs: Memory function %d size %x\n", function, args_size);
		return 1;
	}

	if (args_size >= 0x18) {
		/* old version, with only one transfer */
		UINT32 address = args[2] & 0x0fffffff;
		if (args[2] >> 28 == AREA_EXT_RAM)
			ps2_ext_ram(address, transfer_ptr(args[4]), args[5], function == 3);
		else if (args[2] >> 28 == AREA_BACKUP_OLD)
			area_copy(backup_ram, BACKUP_RAM_SIZE, address, transfer_ptr(args[4]), args[5], function == 3);
		ret[0] = 0;
		ret[1] = args[5];
	} else {
		UINT32* info = (UINT32*)ee_ptr(args[2]);
		for (i = 0; i < args[3]; ++i)
			memory_request(info + i * 4);
		ret[0] = 0;
		ret[1] = args[3];
	}

	return 1;
}

static int jvs_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	if (function == 4) {
		const UINT32* buffers = (const UINT32*)ee_ptr(args[0]);
		jvs.receive = buffers[3];
		jvs.send = buffers[7];
		logerror("ps2jvs: Buffers %08x %08x\n", jvs.receive, jvs.send);
	}
	return 1;
}

static int feedback_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	if (function == 1) {
		ret[0] = 3;
		memcpy(ret + 3, "C01", 3);
	}
	return 1;
}

/**
 * Execute the commands of the board of the steering wheel. Each one has two bytes,
 * and an answer of two bytes.
 */
static void wheel_command(const UINT8* data, UINT8* out, UINT32 size)
{
	UINT32 i;

	for (i = 0; i + 1 < size; i += 2) {
		UINT32 answer = 0x8ca0;
		int report = jvs.wheel_report;

		switch (data[i]) {
		case 0x20 : /* reset */
			jvs.wheel_report = 0;
			report = 0;
			answer = 0xa000;
			break;
		case 0x1f : /* stop the motor, or start the calibration */
			answer = 0x1f00;
			break;
		case 0x11 : /* start the report of the position */
			jvs.wheel_report = 1;
			report = 0;
			answer = 0;
			break;
		case 0x14 : /* state */
			report = 0;
			answer = 0x1a05;
			break;
		}
		if (report)
			answer = 0x0c00 | ((0xff - (input("WHEEL") & 0xff)) << 2);
		out[i] = answer >> 8;
		out[i + 1] = answer;
	}
}

/**
 * Library of the serial port, used by the games with an own server for the steering
 * wheel. The board sends packets of three characters, "C01" when the motor is ready,
 * "C06" when it is off, and "H" with the position in the other two bytes. The game
 * waits for the state it wants, ignoring the others, and then it answers to each
 * position with ten bytes with the forces to apply.
 */
void ps2_iop_lib_acuart(UINT32 function)
{
	UINT8 packet[3] = { 'C', '0', '1' };
	UINT32 wheel;

	switch (function) {
	case 8 : /* read */
		if (jvs.wheel_packet == 1) {
			packet[2] = '6';
		} else if (jvs.wheel_packet == 2) {
			wheel = input("WHEEL") & 0xff;
			packet[0] = 'H';
			packet[1] = wheel;
			packet[2] = wheel;
		}
		if (IOP_A1 >= sizeof(packet)) {
			memcpy(ps2_iop_ptr(IOP_A0), packet, sizeof(packet));
			jvs.wheel_packet = (jvs.wheel_packet + 1) % 3;
			IOP_V0 = sizeof(packet);
		} else {
			IOP_V0 = 0;
		}
		break;
	case 9 : /* write */
		jvs.wheel_packet = 2;
		IOP_V0 = IOP_A1;
		break;
	default : /* wait, and attributes */
		IOP_V0 = 0;
		break;
	}
}

static int serial_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	UINT32 size;

	switch (function) {
	case 3 : /* read */
		size = MIN(jvs.serial_size, ret_size - 4);
		memcpy(ret + 1, jvs.serial, size);
		jvs.serial_size -= size;
		memmove(jvs.serial, jvs.serial + size, jvs.serial_size);
		ret[0] = size;
		break;
	case 4 : /* write */
		size = args[0];
		if (size <= SERIAL_MAX - jvs.serial_size) {
			wheel_command((const UINT8*)(args + 1), jvs.serial + jvs.serial_size, size);
			jvs.serial_size += size & ~1;
		}
		ret[0] = size;
		break;
	case 10 : /* write and read */
		size = MIN(args[0], ret_size - 4);
		wheel_command((const UINT8*)(args + 1), (UINT8*)(ret + 1), size);
		ret[0] = size;
		break;
	default :
		ret[0] = 0;
		break;
	}

	return 1;
}

int ps2_jvs_command(const UINT32* packet)
{
	static const UINT32 reply[7] = { 28, 0, 4, 0, 0, 0, 0 };

	if (packet[2] != 3)
		return 0;

	/* flash memory, some games stop without an answer */
	ps2_sif_send(reply, sizeof(reply));
	return 1;
}

void ps2_jvs_vblank(void)
{
	UINT32 coin = input("COIN");
	UINT32 i;

	for (i = 0; i < 2; ++i) {
		if (coin & ~jvs.coin_last & (1 << i))
			++jvs.coin[i];
	}
	jvs.coin_last = coin;

	/* the first games don't ask for the state, but they expect to find it updated */
	if (jvs.receive && jvs.send)
		jvs_exchange(jvs.receive, 0x100, 0);
	else if (jvs.receive)
		controls_image();
}

NVRAM_HANDLER(ps2)
{
	if (read_or_write)
		nvram_write(file, "backup", backup_ram, BACKUP_RAM_SIZE);
	else if (!nvram_read(file, "backup", backup_ram, BACKUP_RAM_SIZE))
		memset(backup_ram, 0, BACKUP_RAM_SIZE);
}

void ps2_jvs_reset(void)
{
	memset(&jvs, 0, sizeof(jvs));
}

void ps2_jvs_init(void)
{
	UINT32* state = (UINT32*)&jvs;

	/* not cleared to avoid allocating it if not used */
	ext_ram = auto_malloc(EXT_RAM_SIZE);
	backup_ram = auto_malloc(BACKUP_RAM_SIZE);

	ps2_sif_register(SERVER_MEMORY, memory_server);
	ps2_sif_register(SERVER_JVS, jvs_server);
	ps2_sif_register(SERVER_FEEDBACK, feedback_server);
	ps2_sif_register(SERVER_SERIAL, serial_server);

	state_save_register_global_pointer(ext_ram, EXT_RAM_SIZE);
	state_save_register_global_pointer(backup_ram, BACKUP_RAM_SIZE);
	state_save_register_item_pointer("ps2jvs", 0, state, sizeof(jvs) / 4);
}

