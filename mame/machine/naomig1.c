// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andrea Mazzoleni

/*
 * Differences from MAME:
 * The G1 DMA registers use legacy C handlers shared by the Atomiswave and
 * NAOMI cartridge boards. The whole transfer is copied when it starts, and
 * its interrupt is raised after the time of the bus transfer. The timing
 * registers with no implemented behavior are unmapped. The start address
 * is aligned to 32 bytes, as in Flycast.
 */

#include "driver.h"
#include "machine/dc.h"
#include "machine/naomig1.h"

static const struct naomi_g1_board* g1_board;
static mame_timer* g1_timer;
static UINT32 g1_gdstar;
static UINT32 g1_gdlen;
static UINT32 g1_gddir;
static UINT32 g1_gden;
static UINT32 g1_gdst;

static void naomi_g1_done(int param)
{
	if (g1_gdst) {
		g1_gdst = 0;
		dc_g1_irq();
	}
}

void naomi_g1_init(const struct naomi_g1_board* board)
{
	g1_board = board;
	g1_timer = timer_alloc(naomi_g1_done);

	state_save_register_global(g1_gdstar);
	state_save_register_global(g1_gdlen);
	state_save_register_global(g1_gddir);
	state_save_register_global(g1_gden);
	state_save_register_global(g1_gdst);
}

void naomi_g1_reset(void)
{
	g1_gdstar = g1_gdlen = g1_gddir = g1_gden = g1_gdst = 0;
	timer_adjust(g1_timer, TIME_NEVER, 0, TIME_NEVER);
}

static void naomi_g1_transfer(void)
{
	/* Deunan says round up to 32, the low bit is ignored */
	UINT32 remaining = ((g1_gdlen & ~1U) + 31) & ~31U;
	UINT32 address = g1_gdstar;

	while (remaining) {
		UINT32 limit;
		const UINT8* data = g1_board->dma_get(&limit);
		if (!limit)
			break;
		limit = MIN(limit, remaining);
		dc_dma_write(address, data, limit);
		g1_board->dma_advance(limit);
		address += limit;
		remaining -= limit;
	}

	/* past the end of the data the transfer is completed with zeros */
	while (remaining) {
		static const UINT8 zero[32];
		UINT32 limit = MIN(remaining, sizeof(zero));
		dc_dma_write(address, zero, limit);
		address += limit;
		remaining -= limit;
	}

	/* Completion remains asynchronous even though the data is copied at start. */
	timer_adjust(g1_timer, TIME_IN_NSEC(g1_gdlen * g1_board->byte_time), 0, TIME_NEVER);
}

static UINT32 naomi_g1_read(unsigned address)
{
	switch (address) {
	case 0x04 : return g1_gdstar;
	case 0x08 : return g1_gdlen;
	case 0x0c : return g1_gddir;
	case 0x14 : return g1_gden;
	case 0x18 : return g1_gdst;
	}
	return 0;
}

static void naomi_g1_write(unsigned address, UINT32 data, UINT32 mem_mask)
{
	UINT32 old;
	switch (address) {
	case 0x04 :
		COMBINE_DATA(&g1_gdstar);
		/*
		 * The destination is 32 byte aligned, as in Flycast: Virtua Tennis
		 * splits a transfer with unaligned destinations and aligned ROM
		 * offsets, and the unaligned copies shift its data.
		 */
		g1_gdstar &= 0x1fffffe0;
		break;
	case 0x08 :
		COMBINE_DATA(&g1_gdlen);
		break;
	case 0x0c :
		COMBINE_DATA(&g1_gddir);
		g1_gddir &= 1;
		break;
	case 0x14 :
		COMBINE_DATA(&g1_gden);
		g1_gden &= 1;
		break;
	case 0x18 :
		old = g1_gdst;
		COMBINE_DATA(&g1_gdst);
		g1_gdst &= 1;
		if (!old && g1_gdst && g1_gden)
			naomi_g1_transfer();
		break;
	}
}

READ64_HANDLER(naomi_g1_r)
{
	UINT64 value = 0;
	if ((UINT32)mem_mask != 0xffffffff)
		value = naomi_g1_read(offset * 8);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		value |= (UINT64)naomi_g1_read(offset * 8 + 4) << 32;
	return value;
}

WRITE64_HANDLER(naomi_g1_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		naomi_g1_write(offset * 8, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		naomi_g1_write(offset * 8 + 4, data >> 32, mem_mask >> 32);
}

