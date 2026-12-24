// license:BSD-3-Clause
// copyright-holders:Samuele Zannoli, Andrea Mazzoleni
/*
 * Sega 315-6154 PCI bridge and bus controller for SH-4
 *
 * features:
 *  - x2 PCI interfaces "B" and "C", may be used for bridge-to-bridge linking
 *  - "local bus" - canonical data/address bus, have 29 dedicated address lines (e.g. addresses space below 0x40000000), reuses one of PCI interfaces as data bus.
 *  - SDRAM interface for local RAM
 *  - 64bit interface "A" to SH-4 CPU, uses MPX and DDT DMA mode, CS lines usage:
 *     /ACS0 - aperture 2
 *     /ACS1 - bridge control registers
 *     /ACS4 - bridge local SDRAM
 *     /ACS5 - aperture 0
 *     /ACS6 - aperture 1
 *
 * registers:
 *  00   xxxxxxxx xxxxxxxx xxxxxxxx xxxxxxxx bridge ID, 0 = main, otherwise slave
 *  04   ---M---- -------- ---Dmmmm mmssssss s/m - slave/main bridge bus errors, D - DMA done status (all prev bits cleared by writing 1), M - presumable DMA done interrupt mask
 *  10   33333333 22222222 11111111 00000000 Aperture 0 page 0/1/2/3 addresses(*)
 *  14   33333333 22222222 11111111 00000000 Aperture 1 page 0/1/2/3 addresses(*)
 *  18   33333333 22222222 11111111 00000000 Aperture 2 page 0/1/2/3 addresses(*)
 *  1C   -------- -------3 2222---- ------10 0/1 - switch aperture 0/1 to PCI Config space access mode, 2 - unknown (may be writen by DIMM), 3 - unknown always 1
 *  20   xxxxxxxx xxxxxxxx xxxxxxxx xxxxxxxx unknown configuration-related, always 0x00fe00fe
 *  24   hhhhgggg ffffeeee ddddcccc bbbbaaaa pages config(**), e - aperture 2 page 2, f - aperture 2 page 3, g/h - DMA source/destination, other is unknown
 *  28   -------- -------- -------- -------x unknown, 1 writen by DIMM firmware
 *  30   xxxxxxxx xxxxxxxx xxxxxxxx xxxxxxxx DMA source address(*)
 *  34   xxxxxxxx xxxxxxxx xxxxxxxx xxxxxxxx DMA destination address(*)
 *  38   -------s llllllll llllllll llllllll l - DMA length in 32bit units, s - DMA start/busy
 *
 *  (*)  - meaning of top address bit(s) is not clear, possible if bit 31=1 and bit 30=0 this means "local bus access"
 *  (**) - function of config bits is unknown, value is 0-6 optionally |=8, top bit usually 1 for pages mapped to "local bus" area and 0 for PCI-mapped pages
 */

/*
 * Differences from MAME:
 * C interface with up to two bridges and callbacks for the bus, instead of
 * a PCI host device with its address spaces. The devices are always mapped
 * at the addresses the software programs. The DMA can copy whole blocks of
 * memory through a callback, as it moves the textures and the samples. Its
 * end is delayed by the time of the transfer. The CPU waits for each read, as
 * the games detect the missing devices counting the reads.
 */

#include "driver.h"
#include "machine/s3156154.h"

#define S3156154_REGS 16

/* the estimated speed of the transfers, a 32 bits bus at 66 MHz */
#define DMA_WORDS_PER_SECOND 66000000.0

/*
 * The estimated cycles that the SH-4 waits for a read, 0.25 us. The games
 * count the reads to detect the devices that don't answer.
 */
#define READ_CYCLES 50

static const struct s3156154_interface* bridge_intf[S3156154_MAX];
static UINT32 bridge_regs[S3156154_MAX][S3156154_REGS];
static mame_timer* bridge_timer[S3156154_MAX];

static void bridge_irq_update(int which)
{
	UINT32 status = bridge_regs[which][0x04 / 4];
	bridge_intf[which]->irq((status & 0xffff & (status >> 16)) != 0);
}

/**
 * The bit 31 is always set for the local bus, where it has no known effect.
 */
static UINT32 bus_address(UINT32 address)
{
	return address < 0xc0000000 ? address & 0x7fffffff : address;
}

UINT32 s3156154_page(int which, unsigned page)
{
	const UINT32* regs = bridge_regs[which];

	if ((page == 0 && (regs[0x1c / 4] & 1)) || (page == 4 && (regs[0x1c / 4] & 2)))
		return 0xffffffff;
	return bus_address(((regs[0x10 / 4 + page / 4] >> ((page & 3) * 8)) & 0xff) << 24);
}

static void bridge_dma_done(int which)
{
	bridge_regs[which][0x38 / 4] &= ~(1 << 24);
	bridge_regs[which][0x04 / 4] |= 1 << 12;
	bridge_irq_update(which);
}

static void bridge_dma_start(int which)
{
	const struct s3156154_interface* intf = bridge_intf[which];
	UINT32 source = bus_address(bridge_regs[which][0x30 / 4]);
	UINT32 destination = bus_address(bridge_regs[which][0x34 / 4]);
	UINT32 length = bridge_regs[which][0x38 / 4] & 0xffffff;

	timer_adjust(bridge_timer[which], TIME_IN_SEC(length / DMA_WORDS_PER_SECOND), which, 0);

	while (length) {
		UINT32 done = intf->copy(source, destination, length);
		if (!done) {
			intf->write(destination, intf->read(source, 0), 0);
			done = 1;
		}
		source += done * 4;
		destination += done * 4;
		length -= done;
	}
}

static UINT32 bridge_reg_read(int which, unsigned reg)
{
	return reg ? bridge_regs[which][reg] : bridge_intf[which]->id;
}

static void bridge_reg_write(int which, unsigned reg, UINT32 data, UINT32 mem_mask)
{
	UINT32* value = &bridge_regs[which][reg];

	switch (reg) {
	case 0x04 / 4 :
		*value &= ~(data & ~mem_mask & 0xffff);
		mem_mask |= 0xffff;
		COMBINE_DATA(value);
		bridge_irq_update(which);
		break;
	case 0x10 / 4 :
	case 0x14 / 4 :
	case 0x18 / 4 :
	case 0x1c / 4 :
		COMBINE_DATA(value);
		if (bridge_intf[which]->page_changed)
			bridge_intf[which]->page_changed();
		break;
	case 0x38 / 4 :
		COMBINE_DATA(value);
		if (!(mem_mask >> 24) && (*value & (1 << 24)))
			bridge_dma_start(which);
		break;
	default :
		COMBINE_DATA(value);
		break;
	}
}

static UINT64 bridge_regs_r(int which, offs_t offset, UINT64 mem_mask)
{
	unsigned reg = offset * 2;

	if (reg >= S3156154_REGS)
		return 0;
	return bridge_reg_read(which, reg) | ((UINT64)bridge_reg_read(which, reg + 1) << 32);
}

static void bridge_regs_w(int which, offs_t offset, UINT64 data, UINT64 mem_mask)
{
	unsigned reg = offset * 2;

	if (reg >= S3156154_REGS)
		return;
	if ((UINT32)mem_mask != 0xffffffff)
		bridge_reg_write(which, reg, data, mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		bridge_reg_write(which, reg + 1, data >> 32, mem_mask >> 32);
}

static UINT64 bridge_aperture_r(int which, unsigned aperture, offs_t offset, UINT64 mem_mask)
{
	const struct s3156154_interface* intf = bridge_intf[which];
	UINT32 address = offset * 8;
	UINT32 page = s3156154_page(which, aperture * 4 + (address >> 24));
	UINT32 (*read)(UINT32, UINT32) = intf->read;
	UINT64 data = 0;

	activecpu_adjust_icount(-READ_CYCLES);
	address &= 0xffffff;
	if (page == 0xffffffff)
		read = intf->config_read;
	else
		address |= page;
	if ((UINT32)mem_mask != 0xffffffff)
		data = read(address, mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		data |= (UINT64)read(address + 4, mem_mask >> 32) << 32;
	return data;
}

static void bridge_aperture_w(int which, unsigned aperture, offs_t offset, UINT64 data, UINT64 mem_mask)
{
	const struct s3156154_interface* intf = bridge_intf[which];
	UINT32 address = offset * 8;
	UINT32 page = s3156154_page(which, aperture * 4 + (address >> 24));
	void (*write)(UINT32, UINT32, UINT32) = intf->write;

	address &= 0xffffff;
	if (page == 0xffffffff)
		write = intf->config_write;
	else
		address |= page;
	if ((UINT32)mem_mask != 0xffffffff)
		write(address, data, mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		write(address + 4, data >> 32, mem_mask >> 32);
}

#define BRIDGE_HANDLERS(which) \
	READ64_HANDLER(s3156154_ ## which ## _regs_r) { return bridge_regs_r(which, offset, mem_mask); } \
	WRITE64_HANDLER(s3156154_ ## which ## _regs_w) { bridge_regs_w(which, offset, data, mem_mask); } \
	READ64_HANDLER(s3156154_ ## which ## _aperture0_r) { return bridge_aperture_r(which, 0, offset, mem_mask); } \
	WRITE64_HANDLER(s3156154_ ## which ## _aperture0_w) { bridge_aperture_w(which, 0, offset, data, mem_mask); } \
	READ64_HANDLER(s3156154_ ## which ## _aperture1_r) { return bridge_aperture_r(which, 1, offset, mem_mask); } \
	WRITE64_HANDLER(s3156154_ ## which ## _aperture1_w) { bridge_aperture_w(which, 1, offset, data, mem_mask); } \
	READ64_HANDLER(s3156154_ ## which ## _aperture2_r) { return bridge_aperture_r(which, 2, offset, mem_mask); } \
	WRITE64_HANDLER(s3156154_ ## which ## _aperture2_w) { bridge_aperture_w(which, 2, offset, data, mem_mask); }

BRIDGE_HANDLERS(0)
BRIDGE_HANDLERS(1)

void s3156154_init(int which, const struct s3156154_interface* intf)
{
	bridge_intf[which] = intf;
	bridge_timer[which] = timer_alloc(bridge_dma_done);
	state_save_register_item_array("s3156154", which, bridge_regs[which]);
}

void s3156154_reset(int which)
{
	memset(bridge_regs[which], 0, sizeof(bridge_regs[which]));
	timer_adjust(bridge_timer[which], TIME_NEVER, which, 0);
	bridge_irq_update(which);
}

