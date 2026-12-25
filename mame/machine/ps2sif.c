// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 interface between the EE and the IOP.
 *
 * The EE sends commands with a DMA to a fixed address of the IOP, and it
 * receives the answers in a buffer, with an interrupt. On top of it there are
 * the remote procedures, with servers in C or in the modules of the IOP.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator,
 * converted to C, and with a list of the pending calls for each queue of the IOP.
 */

#include "driver.h"
#include "ps2iop.h"

/* addresses used to recognize the transfers */
#define ADDRESS_RECEIVE 0xdeadbef0
#define ADDRESS_RESET 0
#define ADDRESS_COMMAND 0x3000
#define COMMAND_SIZE 0x100
#define SERVER_XOR 0xacacacac

#define CMD_SET_SREG 0x80000001
#define CMD_INIT 0x80000002
#define CMD_RESET 0x80000003
#define CMD_END 0x80000008
#define CMD_BIND 0x80000009
#define CMD_CALL 0x8000000a
#define CMD_OTHER_DATA 0x8000000c

#define SERVER_LOADFILE 0x80000006
#define SERVER_SYSMEM 0x80000003

#define PACKET_DATA 0x80000000 /* flag of the target, no interrupt is raised */
#define PACKET_DELAY 2.0 /* us */
#define BIND_TIMEOUT 1000.0 /* us */

#define C_SERVER_MAX 32
#define SERVER_MAX 64
#define CALL_MAX 32
#define BIND_MAX 16
#define SREG_MAX 32
#define HANDLER_MAX 32
#define QUEUE_MAX 0x4000 /* words */
#define COMMAND_QUEUE_MAX 0x1000 /* words */
#define TRANSFER_MAX 32
#define END_SIZE 12 /* words */
#define RET_MAX 0x1000 /* words */

/* words of the server data in the memory of the IOP */
enum {
	SD_ID, SD_FUNCTION, SD_BUFFER, SD_SIZE, SD_CFUNCTION, SD_CBUFFER, SD_CSIZE, SD_RSIZE, SD_RID, SD_QUEUE
};

static struct {
	UINT32 main_address;
	UINT32 main_flag;
	UINT32 receive; /* buffer of the EE */
	UINT32 data; /* arguments of the next call */
	UINT32 busy; /* the EE is processing a packet */
	UINT32 queue_size;
	UINT32 queue[QUEUE_MAX]; /* size, target, data */
	UINT32 order;
	struct {
		UINT32 id;
		UINT32 data; /* server data, 0 if not used */
		UINT32 pending; /* order of the pending call, 0 if none */
	} server[SERVER_MAX];
	struct {
		UINT32 used;
		UINT32 id;
		UINT32 receive;
		UINT32 receive_size;
		UINT32 end[END_SIZE];
	} call[CALL_MAX];
	struct {
		UINT32 used;
		UINT32 id;
		UINT32 end[END_SIZE];
	} bind[BIND_MAX];
	UINT32 sreg[SREG_MAX];
	UINT32 handler[HANDLER_MAX][2]; /* function and parameter */
	UINT32 user_handler; /* address of the ones of the user */
	UINT32 user_handler_max;
	UINT32 command_busy;
	UINT32 command_size;
	UINT32 command[COMMAND_QUEUE_MAX];
	UINT32 transfer_next;
	UINT32 transfer_end[TRANSFER_MAX]; /* cycle */
} s;

static struct {
	UINT32 id;
	ps2_sif_server call;
} c_server[C_SERVER_MAX];
static int c_server_count;

static mame_timer* packet_event;

static void* ee_ptr(UINT32 address)
{
	return ps2_ram + (address & (ps2_ram_size - 1));
}

/*
 * Packets to the EE
 */

static void packet_schedule(void)
{
	if (!s.busy && s.queue_size)
		timer_adjust(packet_event, TIME_IN_USEC(PACKET_DELAY), 0, 0);
}

static void packet_callback(int param)
{
	UINT32 position = 0;
	int data;

	if (s.busy || !s.queue_size)
		return;

	/* the data is always followed by its packet */
	do {
		data = (s.queue[position + 1] & PACKET_DATA) != 0;
		memcpy(ee_ptr(s.queue[position + 1]), s.queue + position + 2, s.queue[position]);
		position += 2 + (s.queue[position] + 3) / 4;
	} while (data && position < s.queue_size);

	s.queue_size -= position;
	memmove(s.queue, s.queue + position, s.queue_size * 4);
	s.busy = 1;
	ps2_dma_interrupt(PS2_DMA_SIF0);
}

void ps2_sif_packet_processed(void)
{
	s.busy = 0;
	packet_schedule();
}

static void packet_send(const void* packet, UINT32 size, UINT32 target)
{
	UINT32 words = 2 + (size + 3) / 4;

	if (s.queue_size + words > QUEUE_MAX) {
		logerror("ps2sif: Queue full\n");
		return;
	}

	s.queue[s.queue_size] = size;
	s.queue[s.queue_size + 1] = target;
	memcpy(s.queue + s.queue_size + 2, packet, size);
	s.queue_size += words;
	packet_schedule();
}

void ps2_sif_send(const void* packet, UINT32 size)
{
	packet_send(packet, size, s.receive);
}

/**
 * Send the answer of a call, and the packet that reports it. The answer must not be
 * visible before the interrupt, because some games check it to know if the call is ended.
 */
static void answer_send(const UINT32* end, UINT32 target, const void* data, UINT32 size)
{
	if (target && size) {
		if (s.queue_size + size / 4 + END_SIZE + 5 > QUEUE_MAX)
			memcpy(ee_ptr(target), data, size);
		else
			packet_send(data, size, target | PACKET_DATA);
	}
	ps2_sif_send(end, END_SIZE * 4);
}

/*
 * Commands to the IOP
 */

/**
 * Call the handler of the next command. They are executed one at a time.
 */
static void command_next(void)
{
	while (s.command_size && !s.command_busy) {
		UINT32 size = (s.command[0] & 0xff) / 4;
		UINT32 id = s.command[2];
		UINT32 n = id & 0x7fffffff;
		UINT32 function = 0;
		UINT32 param = 0;

		size = MAX(size, 4);
		memcpy(ps2_iop_ptr(ADDRESS_COMMAND), s.command, size * 4);
		s.command_size -= MIN(size, s.command_size);
		memmove(s.command, s.command + size, s.command_size * 4);

		if (id & 0x80000000) {
			if (n < HANDLER_MAX) {
				function = s.handler[n][0];
				param = s.handler[n][1];
			}
		} else if (n < s.user_handler_max && s.user_handler) {
			function = IOP32(s.user_handler + n * 8);
			param = IOP32(s.user_handler + n * 8 + 4);
		}

		if (function) {
			s.command_busy = 1;
			ps2_iop_call_delay(function, ADDRESS_COMMAND, param, 0, 0, 0, IOP_DONE_SIF_COMMAND);
		} else {
			logerror("ps2sif: Command %08x without handler\n", id);
		}
	}
}

void ps2_sif_command_done(void)
{
	s.command_busy = 0;
	command_next();
}

static void command_queue(const UINT32* packet)
{
	UINT32 size = MAX((packet[0] & 0xff) / 4, 4);

	if (s.command_size + size > COMMAND_QUEUE_MAX) {
		logerror("ps2sif: Command queue full\n");
		return;
	}
	memcpy(s.command + s.command_size, packet, size * 4);
	s.command_size += size;
	command_next();
}

/*
 * Remote procedures
 */

static ps2_sif_server c_server_find(UINT32 id)
{
	int i;

	for (i = 0; i < c_server_count; ++i) {
		if (c_server[i].id == id)
			return c_server[i].call;
	}

	return 0;
}

static int server_find(UINT32 id)
{
	int i;

	for (i = 0; i < SERVER_MAX; ++i) {
		if (s.server[i].data && s.server[i].id == id)
			return i;
	}

	return -1;
}

void ps2_sif_register(UINT32 id, ps2_sif_server server)
{
	int i;

	for (i = 0; i < c_server_count && c_server[i].id != id; ++i);
	if (i == C_SERVER_MAX)
		return;
	c_server[i].id = id;
	c_server[i].call = server;
	if (i == c_server_count)
		++c_server_count;
}

/**
 * Prepare the packet for the end of a request.
 */
static void end_prepare(UINT32* end, const UINT32* request, UINT32 command)
{
	memset(end, 0, END_SIZE * 4);
	end[0] = END_SIZE * 4;
	end[1] = request[1];
	end[2] = CMD_END;
	end[4] = request[4];
	end[5] = request[5];
	end[6] = request[6];
	end[7] = request[7];
	end[8] = command;
}

static void bind_timeout(int n)
{
	if (!s.bind[n].used)
		return;

	logerror("ps2sif: Server %08x not found\n", s.bind[n].id);
	s.bind[n].used = 0;
	s.bind[n].end[9] = 0;
	ps2_sif_send(s.bind[n].end, END_SIZE * 4);
}

static void command_bind(const UINT32* p)
{
	UINT32 end[END_SIZE];
	UINT32 id = p[8];
	int i;

	logerror("ps2sif: Bind %08x\n", id);
	end_prepare(end, p, CMD_BIND);
	end[9] = id ^ SERVER_XOR; /* 0 if not found */
	end[10] = ADDRESS_RECEIVE;
	end[11] = 0xdeadcafe;

	if (c_server_find(id) || server_find(id) >= 0) {
		ps2_sif_send(end, sizeof(end));
		return;
	}

	/* the server can be registered soon */
	for (i = 0; i < BIND_MAX && s.bind[i].used; ++i);
	if (i == BIND_MAX) {
		end[9] = 0;
		ps2_sif_send(end, sizeof(end));
		return;
	}
	s.bind[i].used = 1;
	s.bind[i].id = id;
	memcpy(s.bind[i].end, end, sizeof(end));
	timer_set(TIME_IN_USEC(BIND_TIMEOUT), i, bind_timeout);
}

static void command_call(const UINT32* p)
{
	UINT32 end[END_SIZE];
	UINT32 id = p[13] ^ SERVER_XOR;
	UINT32* args = ee_ptr(s.data);
	UINT32 function = p[8];
	UINT32 size = p[9];
	ps2_sif_server server = c_server_find(id);
	int n = server_find(id);
	int i;

	end_prepare(end, p, CMD_CALL);

	if (server) {
		/* the answer often overwrites the arguments, then use a copy */
		static UINT32 ret[RET_MAX];
		UINT32 ret_size = MIN(p[11], sizeof(ret));
		int done;

		if (p[10] && ret_size)
			memcpy(ret, ee_ptr(p[10]), ret_size);
		done = server(function, args, size, ret, ret_size);
		if (done) {
			answer_send(end, p[10], ret, ret_size);
			return;
		}
		if (p[10] && ret_size)
			memcpy(ee_ptr(p[10]), ret, ret_size);
	} else if (n >= 0) {
		UINT32* data = ps2_iop_ptr(s.server[n].data);
		UINT32* queue = ps2_iop_ptr(data[SD_QUEUE]);
		/* the DMA transfers quadwords, and some games use the additional data */
		if (data[SD_BUFFER])
			memcpy(ps2_iop_ptr(data[SD_BUFFER]), args, (size + 15) & ~15);
		data[SD_RID] = function;
		data[SD_RSIZE] = size;
		s.server[n].pending = ++s.order;
		ps2_iop_wakeup(queue[0]);
	} else {
		logerror("ps2sif: Call to the server %08x not found\n", id);
		ps2_sif_send(end, sizeof(end));
		return;
	}

	/* the answer is sent later */
	for (i = 0; i < CALL_MAX && s.call[i].used; ++i);
	if (i == CALL_MAX) {
		logerror("ps2sif: Too many calls\n");
		return;
	}
	s.call[i].used = ++s.order;
	s.call[i].id = id;
	s.call[i].receive = p[10];
	s.call[i].receive_size = p[11];
	memcpy(s.call[i].end, end, sizeof(end));
}

void ps2_sif_reply(UINT32 id, const void* data)
{
	int found = -1;
	int i;

	for (i = 0; i < CALL_MAX; ++i) {
		if (s.call[i].used && s.call[i].id == id && (found < 0 || s.call[i].used < s.call[found].used))
			found = i;
	}
	if (found < 0)
		return;

	s.call[found].used = 0;
	answer_send(s.call[found].end, data ? s.call[found].receive : 0, data, (s.call[found].receive_size + 3) & ~3);
}

static void command_other_data(const UINT32* p)
{
	UINT32 end[END_SIZE];

	memcpy(ee_ptr(p[9]), ps2_iop_ptr(p[8]), p[10]);
	end_prepare(end, p, CMD_OTHER_DATA);
	ps2_sif_send(end, sizeof(end));
}

/**
 * End of a request of the IOP to the EE.
 */
static void command_end(const UINT32* p)
{
	UINT32* client = ps2_iop_ptr(p[7]);

	if (p[8] == CMD_BIND) {
		client[9] = p[9];
		client[5] = p[10];
		client[6] = p[11];
	} else if (p[8] == CMD_CALL && client[7]) {
		ps2_iop_call(client[7], client[8], 0, 0, 0);
	}
	client[0] = 0;
	ps2_iop_block_end(p[7], 0);
}

static void command_init(const UINT32* p)
{
	if (p[3] == 0) {
		s.receive = p[4];
	} else {
		static const UINT32 packet[6] = { 24, 0, CMD_SET_SREG, 0, 0, 1 };
		ps2_sif_send(packet, sizeof(packet));
	}
}

/**
 * Get the version of the system modules from the image used in the reboot.
 */
static UINT32 reboot_version(const char* path)
{
	static const char* const mark[] = { "PsIIfileio  ", "PsIIsysmem  ", "PsIIloadcore", "ioprp", 0 };
	UINT32 version = 0;
	UINT8* data;
	UINT32 size, i;
	int m;
	int fd = ps2_io_open(path, 1);

	if (fd < 0)
		return 0;
	size = ps2_io_size(fd);
	data = malloc(size + 1);
	if (data) {
		size = ps2_io_read(fd, data, size);
		for (m = 0; mark[m] && !version; ++m) {
			UINT32 length = strlen(mark[m]);
			for (i = 0; i + length + 4 < size && !version; ++i) {
				if (data[i] == mark[m][0] && memcmp(data + i, mark[m], length) == 0) {
					data[i + length + 4] = 0;
					version = atoi((char*)data + i + length);
					if (version < 1000)
						version = 0;
				}
			}
		}
		free(data);
	}
	ps2_io_close(fd);

	return version;
}

static void command_reset(const UINT32* p)
{
	char path[81];
	char* image;
	UINT32 size = MIN(p[4], 80);
	UINT32 version = 0;

	memcpy(path, p + 6, size);
	path[size] = 0;
	logerror("ps2sif: Reset %s\n", path);

	image = strchr(path, ' ');
	if (image)
		version = reboot_version(image + 1);

	ps2_sif_reboot();
	ps2_io_reboot();
	ps2_iop_kernel_reboot(version ? version : 2050);
}

void ps2_sif_to_iop(UINT32 source, UINT32 target, UINT32 size)
{
	const UINT32* p = ee_ptr(source);

	if (target == ADDRESS_RECEIVE) {
		/* the call command follows */
		s.data = source;
	} else if (target == ADDRESS_RESET) {
		if (p[2] == CMD_RESET)
			command_reset(p);
	} else if (target == ADDRESS_COMMAND) {
		switch (p[2]) {
		case CMD_INIT : command_init(p); break;
		case CMD_BIND : command_bind(p); break;
		case CMD_CALL : command_call(p); break;
		case CMD_OTHER_DATA : command_other_data(p); break;
		case CMD_END : command_end(p); break;
		case CMD_SET_SREG :
			if (p[4] < SREG_MAX)
				s.sreg[p[4]] = p[5];
			break;
		case 0x80000004 :
			/* sent after a write in the memory of the IOP */
			break;
		default :
			if (!ps2_jvs_command(p))
				command_queue(p);
			break;
		}
	} else {
		size &= 0x7fffffff;
		target &= ps2_iop_ram_size - 1;
		memcpy(ps2_iop_ram + target, p, MIN(size, ps2_iop_ram_size - target));
	}
}

/*
 * Registers
 */

UINT32 ps2_sif_get(UINT32 index)
{
	switch (index) {
	case 1 : return s.main_address;
	case 2 : return ADDRESS_COMMAND;
	case 3 : return s.main_flag;
	case 4 : return 0x60000; /* the IOP is ready */
	case 0x80000000 : return ADDRESS_RESET;
	case 0x80000002 : return 1; /* remote procedures ready */
	}

	return 0;
}

void ps2_sif_set(UINT32 index, UINT32 data)
{
	switch (index) {
	case 1 : s.main_address = data; break;
	case 3 : s.main_flag = data; break;
	}
}

UINT32 ps2_sif_register_read(int index)
{
	return index < 4 ? ps2_sif_get(index + 1) : 0;
}

void ps2_sif_register_write(int index, UINT32 data)
{
	if (index < 4)
		ps2_sif_set(index + 1, data);
}

/*
 * Library sifman
 */

#define TRANSFER_ID 0x41000000
#define TRANSFER_CYCLES 0x400

/**
 * Transfer from the IOP to the EE. The list has source, target, size, and flags.
 */
static void transfer(UINT32 list, UINT32 count)
{
	while (count--) {
		const UINT32* p = ps2_iop_ptr(list);
		UINT32 size = p[2] & 0x7fffffff;
		UINT32 target = p[1] & (ps2_ram_size - 1);

		if (p[3] & 0x04)
			packet_send(ps2_iop_ptr(p[0]), size, target);
		else
			memcpy(ps2_ram + target, ps2_iop_ptr(p[0]), MIN(size, ps2_ram_size - target));
		list += 16;
	}
}

/**
 * Get the identifier of a new transfer. The data is copied immediately, but some
 * games expect that the transfer isn't completed at once.
 */
static UINT32 transfer_start(void)
{
	UINT32 n = s.transfer_next;

	s.transfer_next = (n + 1) % TRANSFER_MAX;
	s.transfer_end[n] = ps2_iop_cycles() + TRANSFER_CYCLES;

	return TRANSFER_ID + n;
}

void ps2_iop_lib_sifman(UINT32 function)
{
	UINT32 n;

	switch (function) {
	case 7 : /* SifSetDma */
	case 32 : /* SifSetDmaIntr */
		transfer(IOP_A0, IOP_A1);
		n = transfer_start();
		if (function == 32 && IOP_A2)
			ps2_iop_call(IOP_A2, IOP_A3, 0, 0, 0);
		IOP_V0 = n;
		break;
	case 8 : /* SifDmaStat, negative if completed */
		n = IOP_A0 - TRANSFER_ID;
		/* the old times can be before or after the current one, because the counter wraps */
		IOP_V0 = n < TRANSFER_MAX && s.transfer_end[n] - (UINT32)ps2_iop_cycles() - 1 < TRANSFER_CYCLES ? 0 : -1;
		break;
	case 29 : /* SifCheckInit */
		IOP_V0 = 1;
		break;
	default :
		IOP_V0 = 0;
		break;
	}
}

/*
 * Library sifcmd
 */

static UINT32 stack_arg(int n)
{
	return IOP32(IOP_SP + n * 4);
}

static void send_command(void)
{
	UINT32* packet = ps2_iop_ptr(IOP_A1);
	UINT32 target = stack_arg(4);
	UINT32 size = stack_arg(5);

	packet[2] = IOP_A0;
	packet[0] = IOP_A2 & 0xff;
	packet[1] = 0;
	if (size && IOP_A3 && target) {
		packet[0] |= size << 8;
		packet[1] = target;
		target &= ps2_ram_size - 1;
		memcpy(ps2_ram + target, ps2_iop_ptr(IOP_A3), MIN(size, ps2_ram_size - target));
	}
	ps2_sif_send(packet, IOP_A2);
	IOP_V0 = transfer_start();
}

/**
 * Get the first pending call of a queue.
 */
static int queue_next(UINT32 queue)
{
	int found = -1;
	int i;

	for (i = 0; i < SERVER_MAX; ++i) {
		if (s.server[i].data && s.server[i].pending
			&& IOP32(s.server[i].data + SD_QUEUE * 4) == queue
			&& (found < 0 || s.server[i].pending < s.server[found].pending))
			found = i;
	}

	return found;
}

static void server_execute(UINT32 address, int trap)
{
	const UINT32* data = ps2_iop_ptr(address);

	IOP_A0 = data[SD_RID];
	IOP_A1 = data[SD_BUFFER];
	IOP_A2 = data[SD_RSIZE];
	IOP_RA = ps2_iop_trap(trap);
	ps2_iop_jump(data[SD_FUNCTION]);
}

static void server_end(UINT32 address)
{
	ps2_sif_reply(IOP32(address), IOP_V0 ? ps2_iop_ptr(IOP_V0) : 0);
}

void ps2_sif_trap(int trap)
{
	int n;

	switch (trap) {
	case IOP_TRAP_RPC_LOOP_END :
		server_end(IOP_S1);
		ps2_iop_jump(ps2_iop_trap(IOP_TRAP_RPC_LOOP));
	/* fall through */
	case IOP_TRAP_RPC_LOOP :
		n = queue_next(IOP_S0);
		if (n >= 0) {
			s.server[n].pending = 0;
			IOP_S1 = s.server[n].data;
			server_execute(IOP_S1, IOP_TRAP_RPC_LOOP_END);
		} else {
			/* check again when resumed. Some servers disable the interrupts */
			psxcpu_set_sr(psxcpu_get_sr() | 1);
			ps2_iop_sleep();
		}
		break;
	case IOP_TRAP_RPC_EXEC_END :
		server_end(IOP_S0);
		IOP_S0 = IOP32(IOP_SP + 0x18);
		IOP_RA = IOP32(IOP_SP + 0x1c);
		IOP_SP += 0x20;
		ps2_iop_jump(IOP_RA);
		break;
	}
}

static void register_server(void)
{
	UINT32* data = ps2_iop_ptr(IOP_A0);
	UINT32 queue = stack_arg(6);
	UINT32 id = IOP_A1;
	int i, n;

	logerror("ps2sif: Register server %08x\n", id);

	data[SD_ID] = id;
	data[SD_FUNCTION] = IOP_A2;
	data[SD_BUFFER] = IOP_A3;
	data[SD_CFUNCTION] = stack_arg(4);
	data[SD_CBUFFER] = stack_arg(5);
	data[SD_QUEUE] = queue;
	if (queue)
		IOP32(queue + 12) = IOP_A0;
	IOP_V0 = 0;

	if (c_server_find(id))
		return;
	n = server_find(id);
	for (i = 0; i < SERVER_MAX && n < 0; ++i) {
		if (!s.server[i].data)
			n = i;
	}
	if (n < 0) {
		logerror("ps2sif: Too many servers\n");
		return;
	}
	s.server[n].id = id;
	s.server[n].data = IOP_A0;
	s.server[n].pending = 0;

	for (i = 0; i < BIND_MAX; ++i) {
		if (s.bind[i].used && s.bind[i].id == id) {
			s.bind[i].used = 0;
			ps2_sif_send(s.bind[i].end, END_SIZE * 4);
		}
	}
}

/**
 * Call a procedure of the EE.
 */
static void client_call(void)
{
	UINT32* client = ps2_iop_ptr(IOP_A0);
	UINT32 size = stack_arg(4);
	UINT32 target = client[5] & (ps2_ram_size - 1);
	UINT32 packet[14];

	client[0] = 0xcafecafe; /* pending */
	client[7] = stack_arg(7);
	client[8] = stack_arg(8);

	memcpy(ps2_ram + target, ps2_iop_ptr(IOP_A3), MIN(size, ps2_ram_size - target));

	memset(packet, 0, sizeof(packet));
	packet[0] = sizeof(packet) | (size << 8);
	packet[1] = client[5];
	packet[2] = CMD_CALL;
	packet[7] = IOP_A0;
	packet[8] = IOP_A1;
	packet[9] = size;
	packet[10] = stack_arg(5);
	packet[11] = stack_arg(6);
	packet[12] = 1;
	packet[13] = client[9];
	ps2_sif_send(packet, sizeof(packet));

	IOP_V0 = 0;
	if (!(IOP_A2 & 1))
		ps2_iop_block(IOP_A0);
}

static void client_bind(void)
{
	UINT32* client = ps2_iop_ptr(IOP_A0);
	UINT32 packet[9];

	client[0] = 0xcafecafe;
	client[7] = 0;
	client[9] = 0;
	memset(packet, 0, sizeof(packet));
	packet[0] = sizeof(packet);
	packet[2] = CMD_BIND;
	packet[7] = IOP_A0;
	packet[8] = IOP_A1;
	ps2_sif_send(packet, sizeof(packet));

	IOP_V0 = 0;
	if (!(IOP_A2 & 1))
		ps2_iop_block(IOP_A0);
}

void ps2_iop_lib_sifcmd(UINT32 function)
{
	UINT32* p;
	UINT32 n;
	int i;

	switch (function) {
	case 4 : /* SifInitCmd */
	case 5 : /* SifExitCmd */
	case 14 : /* SifInitRpc */
		IOP_V0 = 0;
		break;
	case 6 : /* SifGetSreg */
		IOP_V0 = IOP_A0 < SREG_MAX ? s.sreg[IOP_A0] : 0;
		break;
	case 7 : /* SifSetSreg */
		if (IOP_A0 < SREG_MAX)
			s.sreg[IOP_A0] = IOP_A1;
		break;
	case 8 : /* SifSetCmdBuffer */
		IOP_V0 = s.user_handler;
		s.user_handler = IOP_A0;
		s.user_handler_max = IOP_A1;
		break;
	case 10 : /* SifAddCmdHandler */
		n = IOP_A0 & 0x7fffffff;
		if (IOP_A0 & 0x80000000) {
			if (n < HANDLER_MAX) {
				s.handler[n][0] = IOP_A1;
				s.handler[n][1] = IOP_A2;
			}
		} else if (n < s.user_handler_max) {
			IOP32(s.user_handler + n * 8) = IOP_A1;
			IOP32(s.user_handler + n * 8 + 4) = IOP_A2;
		}
		break;
	case 11 : /* SifRemoveCmdHandler */
		n = IOP_A0 & 0x7fffffff;
		if (IOP_A0 & 0x80000000) {
			if (n < HANDLER_MAX)
				s.handler[n][0] = 0;
		} else if (n < s.user_handler_max) {
			IOP32(s.user_handler + n * 8) = 0;
		}
		break;
	case 12 : /* SifSendCmd */
	case 13 : /* iSifSendCmd */
		send_command();
		break;
	case 28 : /* SifSendCmdIntr */
	case 29 : /* iSifSendCmdIntr */
		send_command();
		ps2_iop_call(stack_arg(6), stack_arg(7), 0, 0, 0);
		break;
	case 15 : /* SifBindRpc */
		client_bind();
		break;
	case 16 : /* SifCallRpc */
		client_call();
		break;
	case 17 : /* SifRegisterRpc */
		register_server();
		break;
	case 18 : /* SifCheckStatRpc */
		IOP_V0 = IOP32(IOP_A0) != 0;
		break;
	case 19 : /* SifSetRpcQueue */
		if (IOP_A0) {
			p = ps2_iop_ptr(IOP_A0);
			memset(p, 0, 6 * 4);
			p[0] = IOP_A1;
		}
		break;
	case 20 : /* SifGetNextRequest */
		i = queue_next(IOP_A0);
		IOP_V0 = 0;
		if (i >= 0) {
			s.server[i].pending = 0;
			IOP_V0 = s.server[i].data;
		}
		break;
	case 21 : /* SifExecRequest */
		IOP_SP -= 0x20;
		IOP32(IOP_SP + 0x18) = IOP_S0;
		IOP32(IOP_SP + 0x1c) = IOP_RA;
		IOP_S0 = IOP_A0;
		server_execute(IOP_S0, IOP_TRAP_RPC_EXEC_END);
		break;
	case 22 : /* SifRpcLoop */
		IOP_S0 = IOP_A0;
		ps2_iop_jump(ps2_iop_trap(IOP_TRAP_RPC_LOOP));
		break;
	case 23 : /* SifGetOtherData */
		memcpy(ps2_iop_ptr(IOP_A2), ee_ptr(IOP_A1), IOP_A3);
		IOP32(IOP_A0) = 0;
		IOP_V0 = 0;
		break;
	case 24 : /* SifRemoveRpc */
		for (i = 0; i < SERVER_MAX; ++i) {
			if (s.server[i].data == IOP_A0)
				s.server[i].data = 0;
		}
		IOP_V0 = 1;
		break;
	case 25 : /* SifRemoveRpcQueue */
		IOP_V0 = 1;
		break;
	default :
		logerror("ps2sif: sifcmd %d not supported\n", function);
		IOP_V0 = 0;
		break;
	}
}

/*
 * Servers of the system
 */

#define PATH_SIZE 252

static int loadfile_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	char path[PATH_SIZE + 1];
	const char* text = (const char*)args + 8;
	const char* module_args = text + PATH_SIZE;
	int id;

	strncpy(path, text, PATH_SIZE);
	path[PATH_SIZE] = 0;

	switch (function) {
	case 0 : /* load a module */
		logerror("ps2sif: Load module %s\n", path);
		id = ps2_iop_module_load(path);
		ret[0] = id;
		if (ret_size >= 8)
			ret[1] = 0;
		if (id < 0)
			return 1;
		return ps2_iop_module_start(id, path, module_args, MIN(args[0], PATH_SIZE), 0, 0);
	case 1 : /* load an executable of the EE */
	{
		UINT32 size, entry = 0;
		UINT8* data;
		int fd = ps2_io_open(path, 1);
		logerror("ps2sif: Load executable %s\n", path);
		if (fd >= 0) {
			size = ps2_io_size(fd);
			data = malloc(size + 1);
			if (data) {
				ps2_io_read(fd, data, size);
				entry = ps2_kernel_load(data, size);
				free(data);
			}
			ps2_io_close(fd);
		}
		ret[0] = entry ? entry : -1;
		ret[1] = 0;
		return 1;
	}
	case 6 : /* load a module from the memory */
		id = ps2_iop_module_load_memory(args[0], 0);
		ret[0] = id;
		ret[1] = 0;
		if (id < 0)
			return 1;
		return ps2_iop_module_start(id, "", module_args, MIN(args[1], PATH_SIZE), 0, 0);
	case 7 : /* stop a module */
		id = ps2_iop_module_stop(args[0], 0);
		ret[0] = id < 0 ? 0 : args[0];
		return id < 0;
	case 8 : /* unload a module */
		ret[0] = ps2_iop_module_unload(args[0]);
		return 1;
	case 9 : /* search a module */
		ret[0] = ps2_iop_module_find(path);
		return 1;
	case 0xff : /* version */
		ret[0] = ps2_iop_version() == 2020 ? 0x30323032 : ps2_iop_version() == 2000 ? 0x30303032 : 0x2e2e2e2e;
		return 1;
	}

	logerror("ps2sif: loadfile %d not supported\n", function);
	return 1;
}

static int sysmem_server(UINT32 function, UINT32* args, UINT32 args_size, UINT32* ret, UINT32 ret_size)
{
	int fd;

	switch (function) {
	case 1 : ret[0] = ps2_iop_alloc(args[0]); break;
	case 2 : ret[0] = ps2_iop_free(args[0]); break;
	case 3 : /* load a file */
		fd = ps2_io_open((const char*)args + 4, 1);
		ret[0] = -1;
		if (fd >= 0) {
			UINT32 target = args[0] & (ps2_iop_ram_size - 1);
			ps2_io_read(fd, ps2_iop_ram + target, MIN(ps2_io_size(fd), ps2_iop_ram_size - target));
			ps2_io_close(fd);
			ret[0] = 0;
		}
		break;
	case 4 : ret[0] = ps2_iop_alloc_flags(args[0], args[1], args[2]); break;
	case 5 : ret[0] = ps2_iop_memory_size(); break;
	case 6 : ret[0] = ps2_iop_memory_free(0); break;
	case 7 : ret[0] = ps2_iop_memory_free(1); break;
	default :
		logerror("ps2sif: sysmem %d not supported\n", function);
		break;
	}

	return 1;
}

void ps2_sif_reboot(void)
{
	UINT32 receive = s.receive;

	memset(&s, 0, sizeof(s));
	/* the EE doesn't always set it again */
	s.receive = receive;
	timer_adjust(packet_event, TIME_NEVER, 0, 0);
}

void ps2_sif_reset(void)
{
	s.receive = 0;
	ps2_sif_reboot();
}

void ps2_sif_init(void)
{
	UINT32* state = (UINT32*)&s;

	c_server_count = 0;
	ps2_sif_register(SERVER_LOADFILE, loadfile_server);
	ps2_sif_register(SERVER_SYSMEM, sysmem_server);
	packet_event = timer_alloc(packet_callback);
	state_save_register_item_pointer("ps2sif", 0, state, sizeof(s) / 4);
}

