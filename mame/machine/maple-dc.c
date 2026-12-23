// license:BSD-3-Clause
// copyright-holders:Olivier Galibert
/*
 * Sega Dreamcast Maple DMA, Atomiswave controllers and NAOMI devices.
 */

/*
 * Differences from MAME:
 * The driver reads the controller input ports directly. DMA processes the
 * descriptor list synchronously and schedules its completion interrupt for
 * the total command and reply time. Unsupported devices time out. The
 * devices of a port can be replaced by a function that replies to the
 * whole request frames, as the NAOMI MIE and keyboards.
 */

#include "driver.h"
#include "maple-dc.h"

#define MAPLE_ADDR_MASK 0x1fffffff

static UINT32 mdstar;
static UINT32 mdtsel;
static UINT32 mden;
static UINT32 mdst;
static UINT32 msys;
static mame_timer* maple_timer;
static int (*maple_input)(unsigned port, unsigned field);
static void (*maple_irq)(void);
static double (*maple_aim)(unsigned port);
static void (*maple_move)(unsigned port, int* x, int* y);
static unsigned (*maple_device[4])(const UINT32* request, unsigned words, UINT32* reply);

static void maple_dma_done(int param)
{
	mdst = 0;
	maple_irq();
}

void maple_start(int (*input)(unsigned port, unsigned field), void (*irq)(void))
{
	maple_input = input;
	maple_irq = irq;
	maple_aim = NULL;
	maple_move = NULL;
	memset(maple_device, 0, sizeof(maple_device));
	maple_timer = timer_alloc(maple_dma_done);

	state_save_register_global(mdstar);
	state_save_register_global(mdtsel);
	state_save_register_global(mden);
	state_save_register_global(mdst);
	state_save_register_global(msys);
}

void maple_set_device(unsigned port, unsigned (*device)(const UINT32* request, unsigned words, UINT32* reply))
{
	maple_device[port] = device;
}

void maple_set_lightguns(double (*aim)(unsigned port))
{
	maple_aim = aim;
}

void maple_set_mice(void (*move)(unsigned port, int* x, int* y))
{
	maple_move = move;
}

void maple_reset(void)
{
	mdstar = 0;
	mdtsel = 0;
	mden = 0;
	mdst = 0;
	msys = 0;
	timer_adjust(maple_timer, TIME_NEVER, 0, TIME_NEVER);
}

static void maple_text(UINT32* dest, unsigned offset, const char* text, unsigned length)
{
	unsigned i;
	for (i = 0; i < length; i++, offset++) {
		UINT32 byte = *text ? (UINT8)*text++ : ' ';
		unsigned shift = (offset & 3) * 8;
		dest[offset / 4] = (dest[offset / 4] & ~(0xffU << shift)) | (byte << shift);
	}
}

static UINT8 maple_get_input(unsigned port, unsigned field, UINT8 fallback)
{
	int value = maple_input(port, field);
	return value < 0 ? fallback : value;
}

/**
 * Mouse axis, centered and limited to 10 bits
 */
static UINT32 maple_mouse_axis(int delta)
{
	return MAX(0, MIN(0x3ff, delta + 0x200));
}

static unsigned maple_mouse_reply(UINT32* data, unsigned port, UINT8 request)
{
	unsigned words, code;
	int x, y;

	switch (request) {
	case 1 :
	case 2 :
		words = request == 1 ? 29 : 49;
		code = request == 1 ? 5 : 6;
		memset(data, 0, words * sizeof(*data));
		data[1] = 0x00020000;
		data[2] = 0x00070e00; /* three buttons and three axes */
		data[5] = 0xff;
		maple_text(data + 1, 18, "Dreamcast Mouse", 30);
		maple_text(data + 1, 48, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 60);
		data[28] = 0x01f40190;
		if (request == 2)
			maple_text(data + 29, 0, "Version 1.000,1998/05/11,315-6215-AB", 80);
		break;
	case 3 :
		words = 1;
		code = 7;
		break;
	case 9 :
		words = 7;
		code = 8;
		maple_move(port, &x, &y);
		data[1] = 0x00020000;
		data[2] = 0xff; /* no button pressed */
		data[3] = maple_mouse_axis(x) | (maple_mouse_axis(y) << 16);
		data[4] = data[5] = data[6] = 0x02000200;
		break;
	default :
		return 0;
	}
	data[0] = ((words - 1) << 24) | (port << 22) | 0x00200000 | (port << 8) | code;
	return words;
}

static unsigned maple_reply(UINT32* data, unsigned port, UINT8 request)
{
	unsigned words, code;
	int i;
	if (maple_move && port >= 2)
		return maple_mouse_reply(data, port, request);
	/* The Atomiswave steering controller can have only analogue inputs. */
	for (i = 0; i < 8 && maple_input(port, i) < 0; i++)
		;
	if (i == 8)
		return 0;

	switch (request) {
	case 1 :
	case 2 :
		words = request == 1 ? 29 : 49;
		code = request == 1 ? 5 : 6;
		memset(data, 0, words * sizeof(*data));
		data[1] = 0x01000000;
		data[2] = maple_input(port, 0) >= 0 ? 0xff000000 : 0;
		if (maple_input(port, 1) >= 0)
			data[2] |= 0x00ff0000;
		for (i = 2; i < 8; i++)
			if (maple_input(port, i) >= 0)
				data[2] |= 0x100 << (i - 2);
		data[5] = 0xff;
		maple_text(data + 1, 18, "Dreamcast Controller", 30);
		maple_text(data + 1, 48, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 60);
		data[28] = 0x01f401ae;
		if (maple_aim && port >= 2) {
			/* a light gun, with the same button reply of the controller */
			memset(data + 1, 0, (words - 1) * sizeof(*data));
			data[1] = 0x81000000;
			data[3] = 0xfe000000;
			data[5] = 0x01;
			maple_text(data + 1, 18, "Dreamcast Gun", 30);
			maple_text(data + 1, 48, "Produced By or Under License From SEGA ENTERPRISES,LTD.", 60);
			data[28] = 0x01200069;
		}
		if (request == 2)
			maple_text(data + 29, 0, "Version 1.000,1998/05/11,315-6215-AB", 80);
		break;
	case 3 :
		words = 1;
		code = 7;
		break;
	case 9 :
		words = 4;
		code = 8;
		data[1] = 0x01000000;
		data[2] = maple_get_input(port, 0, 0xff)
			| (maple_get_input(port, 1, 0xff) << 8)
			| (maple_get_input(port, 2, 0) << 16)
			| ((UINT32)maple_get_input(port, 3, 0) << 24);
		data[3] = 0;
		for (i = 0; i < 4; i++)
			data[3] |= (UINT32)maple_get_input(port, i + 4, 0x80) << (i * 8);
		break;
	default :
		return 0;
	}
	data[0] = ((words - 1) << 24) | (port << 22) | 0x00200000 | (port << 8) | code;
	return words;
}

static void maple_dma_begin(void)
{
	UINT32 address = mdstar & MAPLE_ADDR_MASK;
	unsigned time = 200;
	double aim_time = 0;
	unsigned frames;

	mdst = 1;
	cpuintrf_push_context(0);
	for (frames = 0; frames < 1024; frames++) {
		UINT32 header = program_read_dword_64le(address);
		UINT32 destination = program_read_dword_64le(address + 4) & MAPLE_ADDR_MASK;
		unsigned pattern = (header >> 8) & 7;
		unsigned port = (header >> 16) & 3;
		unsigned request_words = (header & 255) + 1;
		if (pattern == 0) {
			UINT32 reply[MAPLE_REPLY_WORDS];
			unsigned i;
			unsigned reply_words;
			if (maple_device[port]) {
				UINT32 request[256];
				for (i = 0; i < request_words; i++)
					request[i] = program_read_dword_64le(address + 8 + i * 4);
				reply_words = maple_device[port](request, request_words, reply);
			} else
				reply_words = maple_reply(reply, port, program_read_dword_64le(address + 8));
			if (reply_words)
				for (i = 0; i < reply_words; i++)
					program_write_dword_64le(destination + i * 4, reply[i]);
			else
				program_write_dword_64le(destination, 0xffffffff);
			if (reply_words)
				time += 100;
		}
		/* the light gun protocol asks to latch the position of a gun */
		else if (pattern == 2 && maple_aim && port >= 2)
			aim_time = maple_aim(port);
		if (header & 0x80000000)
			break;
		/* only the normal transfers have a destination and a command */
		address += pattern == 0 ? 8 + request_words * 4 : 4;
	}
	cpuintrf_pop_context();
	/* The guest observes completion after the controller reply and bus delay. */
	/* with a gun the transfer ends only after the beam reaches its position */
	timer_adjust(maple_timer, aim_time + TIME_IN_USEC(time), 0, TIME_NEVER);
}

void maple_hw_trigger(void)
{
	if (mden && mdtsel && !mdst)
		maple_dma_begin();
}

static UINT32 maple_read(unsigned address)
{
	switch (address) {
	case 0x04 : return mdstar;
	case 0x10 : return mdtsel;
	case 0x14 : return mden;
	case 0x18 : return mdst;
	case 0x80 : return msys;
	}
	return 0;
}

static void maple_write(unsigned address, UINT32 data, UINT32 mem_mask)
{
	switch (address) {
	case 0x04 :
		COMBINE_DATA(&mdstar);
		mdstar &= ~31U;
		break;
	case 0x10 :
		COMBINE_DATA(&mdtsel);
		mdtsel &= 1;
		break;
	case 0x14 :
		COMBINE_DATA(&mden);
		mden &= 1;
		break;
	case 0x18 :
		if ((data & ~mem_mask & 1) && mden && !mdtsel && !mdst)
			maple_dma_begin();
		break;
	case 0x80 :
		COMBINE_DATA(&msys);
		break;
	}
}

READ64_HANDLER(maple_r)
{
	UINT64 result = 0;
	if ((UINT32)mem_mask != 0xffffffff)
		result = maple_read(offset * 8);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		result |= (UINT64)maple_read(offset * 8 + 4) << 32;
	return result;
}

WRITE64_HANDLER(maple_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		maple_write(offset * 8, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		maple_write(offset * 8 + 4, data >> 32, mem_mask >> 32);
}

