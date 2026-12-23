// license:LGPL-2.1+
// copyright-holders:Angelo Salese
/*
 * Sega Dreamcast G2 system bus and DMA controller.
 */

/*
 * Differences from MAME:
 * Legacy 64-bit handlers split the register lanes for the C CPU core.
 * Transfers copy data at start and report completion on emulated time.
 */

#include "driver.h"
#include "dc_g2if.h"

struct g2_channel {
	UINT32 address;
	UINT32 root;
	UINT32 length;
	UINT8 direction;
	UINT8 trigger;
	UINT8 enabled;
	UINT8 active;
	mame_timer* timer;
};

static struct g2_channel channels[4];
static UINT32 root_first, root_last;
static void (*g2_irq)(unsigned channel, unsigned event);

static int root_address_valid(UINT32 address)
{
	unsigned area = (address >> 26) & 7;
	return area == 1 || area == 3;
}

static int g2_address_valid(UINT32 address)
{
	unsigned area = (address >> 26) & 7;
	return area == 0 || area == 5;
}

static void g2_done(int param)
{
	unsigned channel = param >> 1;
	channels[channel].active = 0;
	g2_irq(channel, (param & 1) ? G2_DMA_DONE : G2_DMA_OVERFLOW);
}

void dc_g2_start(void (*irq)(unsigned channel, unsigned event))
{
	unsigned channel;
	g2_irq = irq;
	for (channel = 0; channel < 4; channel++) {
		channels[channel].timer = timer_alloc(g2_done);
		state_save_register_item("dc_g2", channel, channels[channel].address);
		state_save_register_item("dc_g2", channel, channels[channel].root);
		state_save_register_item("dc_g2", channel, channels[channel].length);
		state_save_register_item("dc_g2", channel, channels[channel].direction);
		state_save_register_item("dc_g2", channel, channels[channel].trigger);
		state_save_register_item("dc_g2", channel, channels[channel].enabled);
		state_save_register_item("dc_g2", channel, channels[channel].active);
	}
	state_save_register_global(root_first);
	state_save_register_global(root_last);
}

void dc_g2_reset(void)
{
	unsigned channel;
	for (channel = 0; channel < 4; channel++) {
		struct g2_channel* dma = &channels[channel];
		mame_timer* timer = dma->timer;
		memset(dma, 0, sizeof(*dma));
		dma->timer = timer;
		timer_adjust(timer, TIME_NEVER, 0, TIME_NEVER);
	}
	root_first = 0x08000000;
	root_last = 0x0fffffff;
}

static void g2_transfer(unsigned channel)
{
	struct g2_channel* dma = &channels[channel];
	UINT32 root = dma->root & 0x1fffffff;
	UINT32 device = dma->address & 0x1fffffff;
	UINT32 size = dma->length & 0x001fffe0;
	UINT32 done;

	if (!root_address_valid(root) || !g2_address_valid(device)) {
		dma->enabled = 0;
		g2_irq(channel, G2_DMA_ILLEGAL_ADDRESS);
		return;
	}
	if (!size)
		size = 0x200000;

	dma->active = 1;
	cpuintrf_push_context(0);
	for (done = 0; done < size && root >= root_first && root < root_last; done += 2) {
		if (dma->direction)
			program_write_word_64le(root, program_read_word_64le(device));
		else
			program_write_word_64le(device, program_read_word_64le(root));
		root += 2;
		device += 2;
	}
	cpuintrf_pop_context();
	if (dma->length & 0x80000000)
		dma->enabled = 0;
	dma->root += done;
	dma->address += done;
	dma->length = 0;
	timer_adjust(dma->timer, TIME_IN_HZ(25000000) * (done / 2), (channel << 1) | (done == size), TIME_NEVER);
}

void dc_g2_trigger(int pending)
{
	unsigned channel;
	if (!pending)
		return;
	for (channel = 0; channel < 4; channel++)
		if (channels[channel].enabled && !channels[channel].active && (channels[channel].trigger & 2))
			g2_transfer(channel);
}

static UINT32 g2_read(unsigned address)
{
	if (address < 0x80) {
		const struct g2_channel* dma = &channels[address / 0x20];
		switch (address & 0x1f) {
		case 0x00 : return dma->address;
		case 0x04 : return dma->root;
		case 0x08 : return dma->length;
		case 0x0c : return dma->direction;
		case 0x10 : return dma->trigger;
		case 0x14 : return dma->enabled;
		case 0x18 : return dma->active;
		case 0x1c : return dma->active ? 0 : 0x10;
		}
	}
	return address == 0x80 ? 0x12 : 0;
}

static void g2_write(unsigned address, UINT32 data, UINT32 mem_mask)
{
	if (address < 0x80) {
		unsigned channel = address / 0x20;
		struct g2_channel* dma = &channels[channel];
		switch (address & 0x1f) {
		case 0x00 :
			COMBINE_DATA(&dma->address);
			if (!g2_address_valid(dma->address))
				g2_irq(channel, G2_DMA_ILLEGAL_ADDRESS);
			break;
		case 0x04 :
			COMBINE_DATA(&dma->root);
			if (!root_address_valid(dma->root))
				g2_irq(channel, G2_DMA_ILLEGAL_ADDRESS);
			break;
		case 0x08 :
			COMBINE_DATA(&dma->length);
			break;
		case 0x0c :
			if (!(mem_mask & 0xff))
				dma->direction = data & 1;
			break;
		case 0x10 :
			if (!(mem_mask & 0xff))
				dma->trigger = data & 7;
			break;
		case 0x14 :
			if (!(mem_mask & 0xff))
				dma->enabled = data & 1;
			break;
		case 0x18 :
			if ((data & ~mem_mask & 1) && dma->enabled && !dma->active && !(dma->trigger & 2))
				g2_transfer(channel);
			break;
		}
	} else if (address == 0xbc && !mem_mask && (data >> 16) == 0x4659) {
		root_first = 0x08000000 | ((data & 0x7f00) << 12);
		root_last = 0x080fffff | ((data & 0x7f) << 20);
	}
}

READ64_HANDLER(dc_g2_r)
{
	UINT64 result = 0;
	if ((UINT32)mem_mask != 0xffffffff)
		result = g2_read(offset * 8);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		result |= (UINT64)g2_read(offset * 8 + 4) << 32;
	return result;
}

WRITE64_HANDLER(dc_g2_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		g2_write(offset * 8, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		g2_write(offset * 8 + 4, data >> 32, mem_mask >> 32);
}

