// license:BSD-3-Clause
// copyright-holders:R. Belmont, Ted Green
/*
 * Incredible Technologies "Eagle" hardware
 *
 * NEC VR4310 CPU and VRC4373 "Nile 3" system controller
 * 3dfx Voodoo graphics, Ensoniq AudioPCI, and IDE hard drive
 * FPGA I/O with an AVR security microcontroller and serial EEPROM
 */

/*
 * Differences from MAME:
 * - the visible area is the one that the games set when they are played, to
 *   select the right video mode from the start.
 */

#include "driver.h"
#include "cpu/mips/mips3.h"
#include "includes/iteagle.h"
#include "machine/eeprom.h"
#include "machine/idectrl.h"
#include "vidhrdw/voodoo.h"
#include <time.h>
#include <zlib.h>

#define BBHCOTW_VERSION 0x02010603

enum {
	NILE_RAM = 0x00 / 4,
	NILE_SIMM = 0x04 / 4,
	NILE_MEM1 = 0x14 / 4,
	NILE_MEM2 = 0x18 / 4,
	NILE_TARGET1 = 0x1c / 4,
	NILE_TARGET2 = 0x20 / 4,
	NILE_IO = 0x24 / 4,
	NILE_PCI_DATA = 0x28 / 4,
	NILE_PCI_ADDR = 0x2c / 4,
	NILE_DMA1 = 0x38 / 4,
	NILE_DMA2 = 0x44 / 4,
	NILE_IRQ = 0x54 / 4,
	NILE_DMA_REMAIN = 0x64 / 4,
	NILE_DMA_MEM = 0x68 / 4,
	NILE_DMA_PCI = 0x6c / 4
};

enum {
	PCI_NILE,
	PCI_PERIPH,
	PCI_IDE,
	PCI_AUDIO,
	PCI_FPGA,
	PCI_VIDEO,
	PCI_EEPROM,
	PCI_COUNT
};

enum {
	PORT_SW5, PORT_IN1, PORT_SYSTEM, PORT_TRACKX, PORT_TRACKY, PORT_GUNX, PORT_GUNY
};

struct pci_function {
	UINT32 id, class_revision;
	UINT16 command_mask;
	UINT32 bar_mask[6];
	UINT32 bar_reset[6];
};

static const struct pci_function pci_functions[PCI_COUNT] =
{
	{ 0x005b1033, 0x06000000, 0x0007 },
	{ 0xc6931080, 0x06010000, 0x0004, { 0xffffff00 }, { 1 } },
	{ 0xc6931080, 0x01010000, 0x0004,
	  { 0xfffffff8, 0xfffffffc, 0xfffffff8, 0xfffffffc, 0xfffffff0 },
	  { 0x1f1, 0x3f5, 0x171, 0x375, 0xf01 } },
	{ 0x13711274, 0x04010004, 0x0007, { 0xffffffc0 }, { 1 } },
	{ 0x33aa55cc, 0xaaaaaaaa, 0xfffc,
	  { 0xffffffe0, 0xfffff800, 0xfffe0000 }, { 0x301, 0xc0000, 0xe0000 } },
	{ 0x0005121a, 0x03000002, 0x0007,
	  { 0xfe000000, 0xfe000000, 0xffffff00 }, { 0xf8000000, 0xf8000008, 0xffffff01 } },
	{ 0x12298086, 0x02000002, 0x0004, { 0, 0xfffffff0 }, { 0, 1 } }
};

static struct {
	UINT32* data;
	UINT32 size, start, mapped;
} dram[5];

static UINT32 nile[0x100 / 4], pci[PCI_COUNT][64];
static UINT32 fpga[8], rtc[0x800 / 4], pool_nvram[0x40 / 4], pool_ram[0x10000 / 4];
static UINT32 periph[0x100 / 4];
static UINT8 cmos[256];
static UINT32 version, seed, sequence, seq_rem1, seq_rem2, gun_pos;
static UINT8 eeprom_hw;
static int eagle1, disk_present;
static mame_timer* dma_timer;

struct serial_channel {
	UINT8 reg[16], pointer;
	UINT8 tx[256], rx[16];
	unsigned int tx_count, rx_count, rx_pos;
};

static struct serial_channel serial[2][2];

static UINT32 pci_read(int io, UINT32 address, UINT32 mem_mask);
static void pci_write(int io, UINT32 address, UINT32 data, UINT32 mem_mask);

static void unmap_dram(void)
{
	int i;

	for (i = 0; i < 5; i++) {
		if (dram[i].mapped) {
			UINT32 end = dram[i].start + dram[i].mapped - 1;
			memory_install_read_handler(0, ADDRESS_SPACE_PROGRAM, dram[i].start, end, 0, 0, STATIC_UNMAP);
			memory_install_write_handler(0, ADDRESS_SPACE_PROGRAM, dram[i].start, end, 0, 0, STATIC_UNMAP);
			dram[i].mapped = 0;
		}
	}
}

static void map_dram(void)
{
	int i, j;
	UINT8* rom = memory_region(REGION_USER1);

	mips3_clear_fastram();
	mips3_add_fastram(0xbfc00000, 0xbfcfffff, 1, rom);

	/* Remove the old address decodes before publishing the new bank bases. */
	unmap_dram();

	for (i = 0; i < 5; i++) {
		UINT32 config = nile[NILE_RAM + i];
		UINT32 size = i ? 0x200000 : 0x400000;
		UINT32 bit = i ? 0x2000 : 0x4000;
		UINT32 limit = i ? 0x40000 : 0x10000;
		UINT32 start, end;

		if (!(config & 8))
			continue;
		while (bit < limit && !(config & bit)) {
			size <<= 1;
			bit <<= 1;
		}
		start = config & (i ? 0x0fe00000 : 0x0fc00000);
		end = start + size - 1;
		if (end >= 0x0f000000)
			continue;

		if (size > dram[i].size)
			fatalerror("Unexpected size of %u bytes for Eagle DRAM bank %d", size, i);
		dram[i].start = start;
		dram[i].mapped = size;
		memory_install_read_handler(0, ADDRESS_SPACE_PROGRAM, start, end, 0, 0, STATIC_BANK1 + i);
		memory_install_write_handler(0, ADDRESS_SPACE_PROGRAM, start, end, 0, 0, STATIC_BANK1 + i);
		memory_set_bankptr(i + 1, dram[i].data);
	}

	/* Leave overlapping banks to the memory map so it resolves their priority. */
	for (i = 0; i < 5; i++)
		for (j = 0; j < i; j++)
			if (dram[i].mapped && dram[j].mapped &&
				dram[i].start < dram[j].start + dram[j].mapped &&
				dram[j].start < dram[i].start + dram[i].mapped)
				return;

	for (i = 0; i < 5; i++) {
		UINT32 start = dram[i].start;
		UINT32 end;
		if (!dram[i].mapped)
			continue;
		end = start + dram[i].mapped - 1;
		mips3_add_fastram(start, end, 0, dram[i].data);
		mips3_add_fastram(start | 0x80000000, end | 0x80000000, 0, dram[i].data);
		mips3_add_fastram(start | 0xa0000000, end | 0xa0000000, 0, dram[i].data);
	}
}

static UINT32 pci_target(UINT32 address)
{
	int i;

	for (i = NILE_TARGET1; i <= NILE_TARGET2; i++) {
		UINT32 config = nile[i];
		UINT32 start = config & 0xffe00000;
		UINT32 mask = ~((config & 0x000fe000) << 8 | 0xf0000000U);
		if ((config & 0x1000) && address >= start && address <= (start | mask))
			return ((config & 0x7ff) << 21) | (address - start);
	}

	return ~0U;
}

static UINT32* dram_word(UINT32 address)
{
	int i;

	for (i = 4; i >= 0; i--)
		if (address - dram[i].start < dram[i].mapped)
			return &dram[i].data[(address - dram[i].start) / 4];
	return NULL;
}

UINT32 iteagle_pci_dma_r(offs_t address)
{
	UINT32* word = dram_word(pci_target(address));
	return word ? *word : ~0U;
}

void iteagle_pci_dma_w(offs_t address, UINT32 data)
{
	UINT32 physical = pci_target(address);
	UINT32* word = dram_word(physical);

	if (word) {
		*word = data;
		mips3_ram_written(physical, 4);
	}
}

static void nile_dma(int channel)
{
	UINT32* control = &nile[channel];
	UINT32 count = nile[NILE_DMA_REMAIN];
	UINT32 mem = nile[NILE_DMA_MEM];
	UINT32 bus = nile[NILE_DMA_PCI];
	int io = !(*control & 0x02000000);
	unsigned int burst = 128;

	if (*control & 0x08000000)
		return;

	while (count && burst--) {
		UINT32* word = dram_word(mem);
		if (*control & 0x20000000) {
			UINT32 data = pci_read(io, bus, 0);
			if (word)
				*word = data;
		} else
			pci_write(io, bus, word ? *word : ~0U, 0);
		mem += 4;
		bus += 4;
		count--;
	}

	if (*control & 0x20000000)
		mips3_ram_written(nile[NILE_DMA_MEM], mem - nile[NILE_DMA_MEM]);
	nile[NILE_DMA_MEM] = mem;
	nile[NILE_DMA_PCI] = bus;
	nile[NILE_DMA_REMAIN] = count;
	if (!count) {
		*control &= ~0x90000000;
		timer_enable(dma_timer, 0);
	}
}

static UINT32 pci_bar_mask(int device, int bar)
{
	if (device == PCI_VIDEO && eagle1)
		return bar == 0 ? 0xff000000 : 0;
	return pci_functions[device].bar_mask[bar];
}

static int pci_device_number(void)
{
	UINT32 address = nile[NILE_PCI_ADDR];
	int device = (address >> 8) & 7;
	int bit;

	if (!(address & 3)) {
		/* Local configuration cycles select a slot with an IDSEL line. */
		for (bit = 11; bit < 24; bit++)
			if (address & (1U << bit))
				break;
		device |= (bit == 24 ? 0 : bit - 10) << 3;
	} else {
		if (address & 0x00ff0000)
			return -1;
		device |= (address >> 8) & 0xf8;
	}

	switch (device) {
	case 0 : return PCI_NILE;
	case 6 << 3 : return PCI_PERIPH;
	case (6 << 3) | 1 : return PCI_IDE;
	case 7 << 3 : return PCI_AUDIO;
	case 8 << 3 : return PCI_FPGA;
	case 9 << 3 : return PCI_VIDEO;
	case 10 << 3 : return PCI_EEPROM;
	}
	return -1;
}

static UINT32 pci_config_r(int device, offs_t reg)
{
	if (device < 0)
		return ~0U;
	if (reg == 0)
		return device == PCI_VIDEO && eagle1 ? 0x0001121a : pci_functions[device].id;
	if (reg == 2) {
		if (device == PCI_VIDEO && eagle1)
			return 2;
		if (device == PCI_IDE)
			return pci_functions[device].class_revision | pci[device][reg];
		return pci_functions[device].class_revision;
	}
	if (device == PCI_VIDEO && reg == 0x40 / 4 && !eagle1)
		return (pci[device][reg] & ~15) | 1;
	if (device == PCI_VIDEO && reg == 0x54 / 4)
		return 0x6002;
	return pci[device][reg];
}

static void pci_config_w(int device, offs_t reg, UINT32 data, UINT32 mem_mask)
{
	UINT32* value;
	UINT32 mask;

	if (device < 0 || reg == 0 || (reg == 2 && device != PCI_IDE))
		return;

	value = &pci[device][reg];
	if (reg == 1) {
		mask = pci_functions[device].command_mask;
		if (device == PCI_VIDEO && eagle1)
			mask = 2;
		mem_mask |= ~mask;
	} else if (reg == 2)
		mem_mask |= ~0x0000ff00U;
	else if (reg >= 4 && reg < 10) {
		mask = pci_bar_mask(device, reg - 4);
		mem_mask |= ~mask;
	}

	COMBINE_DATA(value);
	if (device == PCI_AUDIO && reg == 1)
		iteagle_es1373_bus_master(*value & 4);
	if (device == PCI_VIDEO && reg == 0x40 / 4)
		voodoo_set_init_enable(0, *value);
}

static READ32_HANDLER(nile_r)
{
	if (offset == NILE_PCI_DATA)
		return pci_config_r(pci_device_number(), (nile[NILE_PCI_ADDR] & 0xfc) / 4);
	if (offset == NILE_IRQ)
		return nile[offset] & 0xffff;
	return nile[offset];
}

static WRITE32_HANDLER(nile_w)
{
	UINT32 old = nile[offset];
	UINT32 value;

	COMBINE_DATA(&nile[offset]);
	value = nile[offset];
	if (offset <= NILE_SIMM + 3 && old != value)
		map_dram();
	else if (offset == NILE_PCI_DATA)
		pci_config_w(pci_device_number(), (nile[NILE_PCI_ADDR] & 0xfc) / 4, data, mem_mask);
	else if ((offset == NILE_DMA1 || offset == NILE_DMA2) && !(old & 0x10000000) && (value & 0x10000000)) {
		nile[NILE_DMA_MEM] = nile[offset + 1];
		nile[NILE_DMA_PCI] = nile[offset + 2];
		nile[NILE_DMA_REMAIN] = (value & 0xfffff) >> 2;
		nile[offset] |= 0x80000000;
		timer_adjust(dma_timer, TIME_NOW, offset, TIME_IN_HZ(33000000 / 32));
	}
}

static READ32_HANDLER(nile_config_r)
{
	return pci_config_r(PCI_NILE, offset);
}

static WRITE32_HANDLER(nile_config_w)
{
	pci_config_w(PCI_NILE, offset, data, mem_mask);
}

static UINT8 bcd(int value)
{
	return ((value / 10) << 4) | (value % 10);
}

static void clock_update(void)
{
	time_t now = mame_get_time(NULL);
	struct tm* local = mame_get_localtime(&now);

	rtc[0x7f8 / 4] = ((UINT32)bcd(local->tm_hour) << 24) | (bcd(local->tm_min) << 16) |
		(bcd(local->tm_sec) << 8) | 0x40;
	rtc[0x7fc / 4] = ((UINT32)bcd(local->tm_year % 100) << 24) | (bcd(local->tm_mon + 1) << 16) |
		(bcd(local->tm_mday) << 8) | (local->tm_wday ? local->tm_wday : 7);
}

static void cmos_update(void)
{
	time_t now = mame_get_time(NULL);
	struct tm* local = mame_get_localtime(&now);

	cmos[0] = bcd(local->tm_sec);
	cmos[2] = bcd(local->tm_min);
	cmos[4] = bcd(local->tm_hour);
	cmos[6] = local->tm_wday ? local->tm_wday : 7;
	cmos[7] = bcd(local->tm_mday);
	cmos[8] = bcd(local->tm_mon + 1);
	cmos[9] = bcd(local->tm_year % 100);
	cmos[0xd] = 0x80;
}

static READ32_HANDLER(periph_r)
{
	UINT32 result = periph[offset];

	if (offset == 0x70 / 4) {
		if (!(mem_mask & 0xff00)) {
			if ((result & 0xff) < 10)
				cmos_update();
			result = (result & 0xffff00ff) | (cmos[result & 0xff] << 8);
		}
		if (!(mem_mask & 0xff000000))
			result = (result & 0x00ffffff) | ((UINT32)cmos[(result >> 16) & 0xff] << 24);
	}

	return result;
}

static WRITE32_HANDLER(periph_w)
{
	COMBINE_DATA(&periph[offset]);
	if (offset == 0x70 / 4) {
		if (!(mem_mask & 0xff00))
			cmos[periph[offset] & 0xff] = data >> 8;
		if (!(mem_mask & 0xff000000))
			cmos[(periph[offset] >> 16) & 0xff] = data >> 24;
	}
}

static void protection_w(UINT8 data)
{
	UINT32 response, feedback = ((sequence << 4) ^ sequence) >> 7;

	if (!eagle1 && (data & 0x80)) {
		response = version >> (8 * (data & 3));
		fpga[1] = (fpga[1] & ~0xff) | (response & 0xff);
		return;
	}

	/* Eagle 1 and Eagle 2 exchange the commands for the eight- and nine-bit steps. */
	if ((eagle1 ? (data & 1) : !(data & 3))) {
		response = ((sequence & 2) << 6) | ((sequence & 4) << 4) |
			((sequence & 8) << 2) | (sequence & 0x10) |
			((sequence & 0x20) >> 2) | ((sequence & 0x40) >> 4) |
			((sequence & 0x80) >> 6) | ((sequence & 0x100) >> 8);
		sequence = (sequence >> 8) | ((feedback & 0xff) << 16);
	} else {
		response = ((sequence & 2) << 1) | ((sequence & 4) >> 1) | ((sequence & 8) >> 3);
		seq_rem1 = (sequence & 0x10) | ((sequence & 0x20) >> 2) | ((sequence & 0x40) >> 4);
		if ((eagle1 && !(data & 2)) || (!eagle1 && (data & 1))) {
			seq_rem2 = ((sequence & 0x80) >> 1) | ((sequence & 0x100) >> 3) | ((sequence & 0x200) >> 5);
			sequence = (sequence >> 9) | ((feedback & 0x1ff) << 15);
		} else
			sequence = (sequence >> 6) | ((feedback & 0x3f) << 18);
	}
	fpga[1] = (fpga[1] & ~0xff) | ((response + seq_rem1 + seq_rem2) & 0xff);
}

static void serial_irq(void)
{
	int asserted = (serial[1][0].rx_pos < serial[1][0].rx_count && (serial[1][0].reg[1] & 0x18)) ||
		(serial[1][1].rx_pos < serial[1][1].rx_count && (serial[1][1].reg[1] & 0x18));
	cpunum_set_input_line(0, MIPS3_IRQ4, asserted ? ASSERT_LINE : CLEAR_LINE);
}

static UINT32 serial_r(int chip, UINT32 mem_mask)
{
	UINT32 result = 0;
	int lane;

	for (lane = 0; lane < 4; lane++) {
		struct serial_channel* port = &serial[chip][(lane & 1) ^ 1];
		UINT8 value = 0;

		if (mem_mask & (0xffU << (8 * lane)))
			continue;
		if (lane < 2) {
			int reg = port->pointer;
			port->pointer = 0;
			if (reg == 0)
				value = 0x2c | (port->rx_pos < port->rx_count);
			else if (reg == 2 || reg == 12 || reg == 13)
				value = port->reg[reg];
			else if (reg == 3) {
				if (serial[chip][0].rx_pos < serial[chip][0].rx_count)
					value |= 0x20;
				if (serial[chip][1].rx_pos < serial[chip][1].rx_count)
					value |= 0x04;
			}
		} else if (port->rx_pos < port->rx_count)
			value = port->rx[port->rx_pos++];
		result |= (UINT32)value << (8 * lane);
	}
	if (chip)
		serial_irq();
	return result;
}

static void serial_w(int chip, UINT32 data, UINT32 mem_mask)
{
	int lane;

	for (lane = 0; lane < 4; lane++) {
		struct serial_channel* port = &serial[chip][(lane & 1) ^ 1];
		UINT8 value = data >> (8 * lane);
		const char* reply = NULL;

		if (mem_mask & (0xffU << (8 * lane)))
			continue;
		if (lane < 2) {
			if (port->pointer) {
				port->reg[port->pointer] = value;
				port->pointer = 0;
			} else
				port->pointer = value & 15;
			continue;
		}
		if (!chip)
			continue;

		/* The second SCC connects to the cabinet sign and dial-up modem. */
		if (lane == 2) {
			/* The sign acknowledges the complete packet, which can exceed 256 bytes. */
			if (port->tx_count < 8)
				port->tx[port->tx_count] = value;
			port->tx_count++;
			if (port->tx_count >= 8 && port->tx_count >= (port->tx[4] * 256U + port->tx[5]))
				reply = "\x10";
		} else {
			if (port->tx_count == sizeof(port->tx) - 1)
				port->tx_count = 0;
			port->tx[port->tx_count++] = value;
			if (value == '\r') {
				port->tx[port->tx_count] = 0;
				if (strstr((char*)port->tx, "ATI5"))
					reply = "OK\r181\r";
				else if (strstr((char*)port->tx, "ATS0?"))
					reply = "0\r";
				else
					reply = "OK\r";
			}
		}
		if (reply) {
			port->rx_count = strlen(reply);
			memcpy(port->rx, reply, port->rx_count);
			port->rx_pos = 0;
			port->tx_count = 0;
		}
	}
	if (chip)
		serial_irq();
}

static READ32_HANDLER(fpga_r)
{
	switch (offset) {
	case 0 : return (readinputport(PORT_SYSTEM) << 16) | readinputport(PORT_IN1);
	case 1 : return (fpga[1] & 0xff0fffff) | ((readinputport(PORT_SW5) & 15) << 20);
	case 2 : return (readinputport(PORT_TRACKY) << 8) | readinputport(PORT_TRACKX);
	case 3 : return serial_r(0, mem_mask);
	case 5 : return gun_pos;
	case 6 : return 0;
	case 7 : return serial_r(1, mem_mask);
	}
	return fpga[offset];
}

static WRITE32_HANDLER(fpga_w)
{
	COMBINE_DATA(&fpga[offset]);
	switch (offset) {
	case 1 :
		if (ACCESSING_LSB32)
			protection_w(data);
		else if ((~mem_mask & data) & 0x01000000)
			cpunum_set_input_line(0, MIPS3_IRQ1, CLEAR_LINE);
		break;
	case 3 :
		serial_w(0, data, mem_mask);
		break;
	case 5 :
		if (ACCESSING_LSB32 && (data & 1))
			fpga[1] &= ~0x00080000;
		break;
	case 6 :
		if (ACCESSING_LSB32 && (data & 1))
			fpga[1] &= ~0x02000000;
		break;
	case 7 :
		serial_w(1, data, mem_mask);
		break;
	}
}

static void eagle_vblank(int state)
{
	if (state && (fpga[1] & 0x01000000)) {
		int width = Machine->visible_area.max_x - Machine->visible_area.min_x + 1;
		int height = Machine->visible_area.max_y - Machine->visible_area.min_y + 1;
		UINT32 x = readinputport(PORT_GUNX) * (width - 14) / 512;
		UINT32 y = readinputport(PORT_GUNY) * height / 512;

		gun_pos = (y << 16) | x;
		fpga[1] |= 0x00080000;
		cpunum_set_input_line(0, MIPS3_IRQ1, ASSERT_LINE);
	}
}

static READ32_HANDLER(ethernet_r)
{
	return offset == 3 ? EEPROM_read_bit() << 19 : 0;
}

static WRITE32_HANDLER(ethernet_w)
{
	if (offset == 2 && (data & 15) == 1)
		iteagle_pci_dma_w((data & 0xfffffff0) | 4, 0);
	if (offset == 3 && !(mem_mask & 0x00ff0000)) {
		EEPROM_write_bit((data >> 18) & 1);
		EEPROM_set_cs_line(data & 0x00020000 ? CLEAR_LINE : ASSERT_LINE);
		EEPROM_set_clock_line(data & 0x00010000 ? ASSERT_LINE : CLEAR_LINE);
	}
}

static UINT32 ide_port(int bar)
{
	if (bar == 4 || (pci[PCI_IDE][2] & (bar < 2 ? 0x100 : 0x400)))
		return pci[PCI_IDE][4 + bar];
	return pci_functions[PCI_IDE].bar_reset[bar];
}

static UINT32 pci_read(int io, UINT32 address, UINT32 mem_mask)
{
	UINT32 offset;
	int device, bar;

	/* The video card also decodes the legacy VGA ports. */
	if (io && !eagle1 && address >= 0x3b0 && address < 0x3e0)
		return banshee_io_0_r((address - 0x300) / 4, mem_mask);

	for (device = PCI_COUNT - 1; device > PCI_NILE; device--) {
		if (!(pci[device][1] & (io ? 1 : 2)))
			continue;
		for (bar = 0; bar < 6; bar++) {
			UINT32 mask = pci_bar_mask(device, bar);
			UINT32 base = device == PCI_IDE ? ide_port(bar) : pci[device][4 + bar];
			if (!mask || (base & 1) != io || (address & mask) != (base & mask))
				continue;

			offset = (address & ~mask) / 4;
			switch (device) {
			case PCI_PERIPH : return periph_r(offset, mem_mask);
			case PCI_IDE :
				if (!disk_present)
					return ~0U;
				if (bar == 0) return ide_controller32_0_r(offset + 0x1f0 / 4, mem_mask);
				if (bar == 1) return ide_controller32_0_r(offset + 0x3f4 / 4, mem_mask);
				if (bar == 4 && offset < 2) return ide_bus_master32_0_r(offset, mem_mask);
				return ~0U;
			case PCI_AUDIO : return iteagle_es1373_r(offset, mem_mask);
			case PCI_FPGA :
				if (bar == 0) return fpga_r(offset, mem_mask);
				if (bar == 1) return rtc[offset];
				if (offset < sizeof(pool_nvram) / 4) return pool_nvram[offset];
				if (offset >= 0x10000 / 4) return pool_ram[offset - 0x10000 / 4];
				return ~0U;
			case PCI_VIDEO :
				if (eagle1) return voodoo_0_r(offset, mem_mask);
				if (bar == 0) return banshee_0_r(offset, mem_mask);
				if (bar == 1) return banshee_fb_0_r(offset, mem_mask);
				return banshee_io_0_r(offset, mem_mask);
			case PCI_EEPROM : return ethernet_r(offset, mem_mask);
			}
		}
	}

	return io ? ~0U : iteagle_pci_dma_r(address);
}

static void pci_write(int io, UINT32 address, UINT32 data, UINT32 mem_mask)
{
	UINT32 offset;
	int device, bar;

	if (io && !eagle1 && address >= 0x3b0 && address < 0x3e0) {
		banshee_io_0_w((address - 0x300) / 4, data, mem_mask);
		return;
	}

	for (device = PCI_COUNT - 1; device > PCI_NILE; device--) {
		if (!(pci[device][1] & (io ? 1 : 2)))
			continue;
		for (bar = 0; bar < 6; bar++) {
			UINT32 mask = pci_bar_mask(device, bar);
			UINT32 base = device == PCI_IDE ? ide_port(bar) : pci[device][4 + bar];
			if (!mask || (base & 1) != io || (address & mask) != (base & mask))
				continue;

			offset = (address & ~mask) / 4;
			switch (device) {
			case PCI_PERIPH :
				periph_w(offset, data, mem_mask);
				return;
			case PCI_IDE :
				if (!disk_present)
					return;
				if (bar == 0) ide_controller32_0_w(offset + 0x1f0 / 4, data, mem_mask);
				if (bar == 1) ide_controller32_0_w(offset + 0x3f4 / 4, data, mem_mask);
				if (bar == 4 && offset < 2) ide_bus_master32_0_w(offset, data, mem_mask);
				return;
			case PCI_AUDIO :
				iteagle_es1373_w(offset, data, mem_mask);
				return;
			case PCI_FPGA :
				if (bar == 0)
					fpga_w(offset, data, mem_mask);
				else if (bar == 1) {
					COMBINE_DATA(&rtc[offset]);
					if (offset == 0x7f8 / 4 && (~mem_mask & data & 0x40))
						clock_update();
				} else if (offset < sizeof(pool_nvram) / 4)
					COMBINE_DATA(&pool_nvram[offset]);
				else if (offset >= 0x10000 / 4)
					COMBINE_DATA(&pool_ram[offset - 0x10000 / 4]);
				return;
			case PCI_VIDEO :
				if (eagle1) voodoo_0_w(offset, data, mem_mask);
				else if (bar == 0) banshee_0_w(offset, data, mem_mask);
				else if (bar == 1) banshee_fb_0_w(offset, data, mem_mask);
				else banshee_io_0_w(offset, data, mem_mask);
				return;
			case PCI_EEPROM :
				ethernet_w(offset, data, mem_mask);
				return;
			}
		}
	}

	if (!io) {
		UINT32 physical = pci_target(address);
		UINT32* word = dram_word(physical);
		if (word) {
			COMBINE_DATA(word);
			mips3_ram_written(physical, 4);
		}
	}
}

static int master_window(UINT32* address)
{
	int i;
	static const int windows[] = { NILE_MEM1, NILE_MEM2, NILE_IO };

	for (i = 2; i >= 0; i--) {
		UINT32 config = nile[windows[i]];
		UINT32 start = config & 0xff000000;
		UINT32 end = start | ~((config & 0xfe000) << 11 | 0x80000000U);

		if ((config & 0x1000) && *address >= start && *address <= end) {
			*address = ((config & 0xff) << 24) | (*address - start);
			return i == 2;
		}
	}

	return -1;
}

static READ32_HANDLER(eagle_bus_r)
{
	UINT32 address = offset * 4;
	int io = master_window(&address);

	return io < 0 ? ~0U : pci_read(io, address, mem_mask);
}

static WRITE32_HANDLER(eagle_bus_w)
{
	UINT32 address = offset * 4;
	int io = master_window(&address);

	if (io >= 0)
		pci_write(io, address, data, mem_mask);
}

static ADDRESS_MAP_START(eagle_map, ADDRESS_SPACE_PROGRAM, 32)
	ADDRESS_MAP_FLAGS(AMEF_UNMAP(1))
	AM_RANGE(0x0f000000, 0x0f0000ff) AM_READWRITE(nile_r, nile_w)
	AM_RANGE(0x0f000100, 0x0f0001ff) AM_READWRITE(nile_config_r, nile_config_w)
	AM_RANGE(0x1fc00000, 0x1fcfffff) AM_ROM AM_REGION(REGION_USER1, 0)
	AM_RANGE(0x00000000, 0x1fbfffff) AM_READWRITE(eagle_bus_r, eagle_bus_w)
ADDRESS_MAP_END

static void ide_irq(int state)
{
	cpunum_set_input_line(0, MIPS3_IRQ2, state ? ASSERT_LINE : CLEAR_LINE);
}

static struct ide_interface eagle_ide = { ide_irq };

enum {
	COTW_SECTOR_BYTES = 512,
	COTW_CAL_HEADER_BYTES = 32,
	COTW_CAL_POINT_BYTES = 84,
	COTW_CAL_POINTS = 9,
	COTW_CAL_BYTES = COTW_CAL_POINTS * COTW_CAL_POINT_BYTES,
	COTW_CAL_CRC_OFFSET = COTW_CAL_HEADER_BYTES + COTW_CAL_BYTES
};

static int cotw_calibration_header(const UINT8* data)
{
	/* lasercal.dat has PMAD file number 0x10 and nine calibration points. */
	return memcmp(data, "PMAD\x10\0\0\0", 8) == 0 &&
		memcmp(data + 16, "\xf4\x02\0\0", 4) == 0;
}

static void cotw_calibration_filter(hard_disk_file* disk, UINT32 lba, UINT8* data)
{
	static const UINT8 original_crc[] = { 0xf7, 0xcb, 0xa4, 0xde };
	static const UINT8 one[] = { 0, 0, 0x80, 0x3f };
	static const int quadrant_origin[] = { 0, 4, 5, 6 };
	UINT8 record[2 * COTW_SECTOR_BYTES];
	UINT8* cal = record + COTW_CAL_HEADER_BYTES;
	UINT32 crc;
	int offset, i;

	if (cotw_calibration_header(data))
		offset = 0;
	else if (lba && memcmp(data + COTW_CAL_CRC_OFFSET - COTW_SECTOR_BYTES, original_crc, sizeof(original_crc)) == 0)
		offset = COTW_SECTOR_BYTES;
	else
		return;

	/*
	 * The complete record must match the cabinet calibration on the dump.
	 * Operator calibrations live in the same file and can move to other sectors.
	 */
	memcpy(record + offset, data, COTW_SECTOR_BYTES);
	if (hard_disk_read(disk, offset ? lba - 1 : lba + 1, 1, record + COTW_SECTOR_BYTES - offset) != 1 ||
		!cotw_calibration_header(record) ||
		memcmp(record + COTW_CAL_CRC_OFFSET, original_crc, sizeof(original_crc)) != 0 ||
		crc32(0, cal, COTW_CAL_BYTES) != 0xdea4cbf7)
		return;

	/*
	 * A virtual gun reports screen coordinates directly. Each calibration
	 * sample therefore lands on its target, with unit gain and zero offset.
	 */
	for (i = 0; i < COTW_CAL_POINTS; i++) {
		UINT8* point = cal + i * COTW_CAL_POINT_BYTES;
		memcpy(point + 44, point + 36, 8);
		memset(point + 52, 0, COTW_CAL_POINT_BYTES - 52);
		memcpy(point + 60, one, sizeof(one));
		memcpy(point + 64, one, sizeof(one));
	}
	for (i = 0; i < ARRAY_LENGTH(quadrant_origin); i++) {
		UINT8* point = cal + quadrant_origin[i] * COTW_CAL_POINT_BYTES;
		memcpy(point + 72, one, sizeof(one));
		memcpy(point + 80, one, sizeof(one));
	}

	crc = crc32(0, cal, COTW_CAL_BYTES);
	for (i = 0; i < 4; i++)
		record[COTW_CAL_CRC_OFFSET + i] = crc >> (8 * i);
	memcpy(data, record + offset, COTW_SECTOR_BYTES);
}

/**
 * Allocate the RAM. All the games use two banks, always with the same size.
 * It must survive the reset, so the BIOS can map the existing banks again.
 */
static void alloc_dram(void)
{
	int i;

	memset(dram, 0, sizeof(dram));
	dram[0].size = 0x800000;
	dram[1].size = eagle1 ? 0x800000 : 0x2000000;
	for (i = 0; i < 2; ++i) {
		dram[i].data = auto_malloc(dram[i].size);
		memset(dram[i].data, 0, dram[i].size);
		state_save_register_item_pointer("dram", i, dram[i].data, dram[i].size / sizeof(UINT32));
	}
}

void iteagle_sound_state_save_register(void);

/**
 * Register the state of the driver
 */
static void iteagle_state_save_register(void)
{
	int i, j;

	/* the windows are mapped again from the registers of the controller */
	state_save_register_func_preload(unmap_dram);
	state_save_register_func_postload(map_dram);
	state_save_register_global_array(nile);
	state_save_register_global_2d_array(pci);
	state_save_register_global_array(fpga);
	state_save_register_global_array(rtc);
	state_save_register_global_array(pool_nvram);
	state_save_register_global_array(pool_ram);
	state_save_register_global_array(periph);
	state_save_register_global_array(cmos);
	state_save_register_global(sequence);
	state_save_register_global(seq_rem1);
	state_save_register_global(seq_rem2);
	state_save_register_global(gun_pos);
	for (i = 0; i < 2; ++i) {
		for (j = 0; j < 2; ++j) {
			state_save_register_item_array("serial", i * 2 + j, serial[i][j].reg);
			state_save_register_item("serial", i * 2 + j, serial[i][j].pointer);
			state_save_register_item_array("serial", i * 2 + j, serial[i][j].tx);
			state_save_register_item_array("serial", i * 2 + j, serial[i][j].rx);
			state_save_register_item("serial", i * 2 + j, serial[i][j].tx_count);
			state_save_register_item("serial", i * 2 + j, serial[i][j].rx_count);
			state_save_register_item("serial", i * 2 + j, serial[i][j].rx_pos);
		}
	}
	iteagle_sound_state_save_register();
}

static MACHINE_START(iteagle)
{
	alloc_dram();
	dma_timer = timer_alloc(nile_dma);
	disk_present = get_disk_handle(0) != NULL;
	if (disk_present) {
		if (ide_controller_init(0, &eagle_ide))
			return 1;
		if (version == BBHCOTW_VERSION)
			ide_set_sector_read_filter(0, cotw_calibration_filter);
	}

	iteagle_state_save_register();

	return 0;
}

static MACHINE_RESET(iteagle)
{
	int i, bar;

	memset(nile, 0, sizeof(nile));
	memset(pci, 0, sizeof(pci));
	memset(fpga, 0, sizeof(fpga));
	memset(serial, 0, sizeof(serial));
	memset(periph, 0, sizeof(periph));
	memset(pool_ram, 0, sizeof(pool_ram));
	map_dram();
	timer_enable(dma_timer, 0);

	pci[PCI_NILE][1] = 0x02800000;
	pci[PCI_PERIPH][1] = 3;
	pci[PCI_PERIPH][3] = 0x00800000;
	pci[PCI_IDE][1] = 3;
	pci[PCI_IDE][0x3c / 4] = 0x010e;
	pci[PCI_AUDIO][0x2c / 4] = 0x13711274;
	pci[PCI_FPGA][1] = 0x55555557;
	pci[PCI_VIDEO][0x3c / 4] = eagle1 ? 0x0105 : 0;
	pci[PCI_EEPROM][1] = 3;

	for (i = 0; i < PCI_COUNT; i++)
		for (bar = 0; bar < 6; bar++)
			pci[i][4 + bar] = pci_functions[i].bar_reset[bar];
	if (eagle1) {
		pci[PCI_VIDEO][4] = 0xff000008;
		pci[PCI_VIDEO][5] = 0;
		pci[PCI_VIDEO][6] = 0;
	}

	periph[0x10 / 4] = 0x00040002;
	fpga[1] = 0x00010000;
	sequence = seed;
	seq_rem1 = seq_rem2 = gun_pos = 0;
	if (disk_present)
		ide_controller_reset(0);
	voodoo_reset(0);
}

static NVRAM_HANDLER(iteagle)
{
	UINT16 defaults[64] =
	{
		0xd000, 0x0022, 0x0000, 0x0003, 0x1200, 0x1111, 0x2222, 0x1234,
		0x0000, 0x0000, 0x0000, 0x0000, 0xcd00, 0x0001, 0x0000, 0x0001
	};
	UINT8 bytes[128];
	int i;

	if (read_or_write) {
		EEPROM_save(file, "pci_0a.0_eeprom");
		nvram_write(file, "pci_08.0_eagle2_rtc", rtc, sizeof(rtc));
		nvram_write(file, "pci_08.0_eagle1_bram", pool_nvram, sizeof(pool_nvram));
		nvram_write(file, "pci_06.0_eagle1_rtc", cmos, sizeof(cmos));
		return;
	}

	memset(rtc, 0, sizeof(rtc));
	memset(pool_nvram, 0xff, sizeof(pool_nvram));
	memset(cmos, 0, sizeof(cmos));
	cmos[0xa] = 0x20;
	cmos[0xb] = 2;
	EEPROM_init(&eeprom_interface_93C46);
	nvram_read(file, "pci_08.0_eagle2_rtc", rtc, sizeof(rtc));
	nvram_read(file, "pci_08.0_eagle1_bram", pool_nvram, sizeof(pool_nvram));
	nvram_read(file, "pci_06.0_eagle1_rtc", cmos, sizeof(cmos));
	if (EEPROM_load(file, "pci_0a.0_eeprom"))
		return;

	defaults[4] |= eeprom_hw;
	defaults[0xe] = version;
	if ((version & 0xffff) == 0x0600 || (version & 0xffff) == 0x0602)
		defaults[0xe] = 0;
	defaults[0x3e] = 2;
	for (i = 0; i < 63; i++)
		defaults[63] += defaults[i];
	for (i = 0; i < 64; i++) {
		bytes[2 * i] = defaults[i] >> 8;
		bytes[2 * i + 1] = defaults[i];
	}
	EEPROM_set_data(bytes, sizeof(bytes));
}

static VIDEO_START(iteagle)
{
	if (eagle1 ? voodoo_start(0, VOODOO_1, 4, 4, 4) : voodoo_start(0, VOODOO_3, 16, 16, 16))
		return 1;
	voodoo_set_vblank_callback(0, eagle_vblank);
	return 0;
}

static VIDEO_UPDATE(iteagle)
{
	voodoo_update(0, bitmap, cliprect);
	if ((version & 0x02000000) || version == 0x01000a01) {
		const rectangle* area = &Machine->visible_area;
		int x_max = (version & 0xffff) == 0x0600 ? 0x3ff : 0x1ff;
		int x = area->min_x + readinputport(PORT_GUNX) * (area->max_x - area->min_x) / x_max;
		int y = area->min_y + readinputport(PORT_GUNY) * (area->max_y - area->min_y) / 0x1ff;
		draw_crosshair(bitmap, x, y, cliprect, 0);
	}
}

static struct mips3_config eagle_cpu = { 16384, 8192, 66666666 };

static MACHINE_DRIVER_START(iteagle)
	MDRV_CPU_ADD(R5000LE, 133333333)
	MDRV_CPU_CONFIG(eagle_cpu)
	MDRV_CPU_PROGRAM_MAP(eagle_map, 0)
	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_REAL_60HZ_VBLANK_DURATION)
	MDRV_MACHINE_START(iteagle)
	MDRV_MACHINE_RESET(iteagle)
	MDRV_NVRAM_HANDLER(iteagle)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_RGB_DIRECT)
	MDRV_SCREEN_SIZE(640, 480)
	MDRV_VISIBLE_AREA(0, 511, 0, 383)
	MDRV_PALETTE_LENGTH(65536)
	MDRV_VIDEO_START(iteagle)
	MDRV_VIDEO_UPDATE(iteagle)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(iteagle_es1373_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(bbh)
	MDRV_IMPORT_FROM(iteagle)
	MDRV_VISIBLE_AREA(0, 399, 0, 255)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(virtpool)
	MDRV_IMPORT_FROM(iteagle)
	MDRV_VISIBLE_AREA(0, 511, 0, 383)
MACHINE_DRIVER_END

static void eagle_init(UINT32 board, UINT32 security, UINT8 hardware)
{
	version = board;
	seed = security;
	eeprom_hw = hardware;
	eagle1 = (board & 0xff00) == 0x0200;
}

static DRIVER_INIT(iteagle)
{
	eagle_init(0, 0, 0);
}
static DRIVER_INIT(virtpool)
{
	eagle_init(0x01000202, 0x080808, 7);
}
static DRIVER_INIT(carnking)
{
	eagle_init(0x01000a01, 0x0e0a0a, 9);
}
static DRIVER_INIT(gtfore01)
{
	eagle_init(0x01000401, 0x0b0b0b, 7);
}
static DRIVER_INIT(gtfore02)
{
	eagle_init(0x01000402, 0x020201, 7);
}
static DRIVER_INIT(gtfore03)
{
	eagle_init(0x01000403, 0x0a0b0a, 7);
}
static DRIVER_INIT(gtfore04)
{
	eagle_init(0x01000404, 0x0a020b, 7);
}
static DRIVER_INIT(gtfore05)
{
	eagle_init(0x01000405, 0x0b0a0c, 7);
}
static DRIVER_INIT(gtfore06)
{
	eagle_init(0x01000406, 0x0c0b0d, 9);
}
static DRIVER_INIT(bbh)
{
	eagle_init(0x02010600, 0x0b0a0a, 7);
}
static DRIVER_INIT(bbhsc)
{
	eagle_init(0x02010600, 0x0c0a0a, 7);
}
static DRIVER_INIT(bbh2sp)
{
	eagle_init(0x02010602, 0x0d0a0a, 7);
}
static DRIVER_INIT(bbhcotw)
{
	eagle_init(BBHCOTW_VERSION, 0x080704, 9);
}

static INPUT_PORTS_START(iteagle)

	PORT_START_TAG("SW5")
	PORT_DIPNAME(0x3, 0x1, "Resolution")
	PORT_DIPSETTING(0x1, "Medium")
	PORT_DIPSETTING(0x0, "Low")
	PORT_DIPSETTING(0x2, "Low_Alt")
	PORT_DIPNAME(0x4, 0x0, "SW5-3")
	PORT_DIPSETTING(0x4, DEF_STR(Off))
	PORT_DIPSETTING(0x0, DEF_STR(On))
	PORT_DIPNAME(0x8, 0x0, "SW5-4")
	PORT_DIPSETTING(0x8, DEF_STR(Off))
	PORT_DIPSETTING(0x0, DEF_STR(On))

	PORT_START_TAG("IN1")
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Left")
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Right")
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_NAME("Fly By")
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Backspin")
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0xfe00, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("SYSTEM")
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME("Service")
	PORT_BIT(0x0002, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x000c, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_DIPNAME(0x0010, 0x00, "Operator Mode")
	PORT_DIPSETTING(0x00, DEF_STR(No))
	PORT_DIPSETTING(0x10, DEF_STR(Yes))
	PORT_DIPNAME(0x0020, 0x00, "SW51-2")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x00, "SW51-3")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x00, "SW51-4")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_VOLUME_UP)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_VOLUME_DOWN)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_BILL1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_DIPNAME(0xC000, 0xC000, "Voltage")
	PORT_DIPSETTING(0xC000, "OK")
	PORT_DIPSETTING(0x8000, "Low")
	PORT_DIPSETTING(0x4000, "High")
	PORT_DIPSETTING(0x0000, "Not Detected")

	PORT_START_TAG("TRACKX1")
	PORT_BIT(0xff, 0x00, IPT_TRACKBALL_X) PORT_SENSITIVITY(25) PORT_KEYDELTA(32) PORT_PLAYER(1)

	PORT_START_TAG("TRACKY1")
	PORT_BIT(0xff, 0x00, IPT_TRACKBALL_Y) PORT_SENSITIVITY(25) PORT_KEYDELTA(32) PORT_REVERSE PORT_PLAYER(1)

	PORT_START_TAG("GUNX1")
	PORT_BIT(0x1ff, 0x100, IPT_UNUSED)

	PORT_START_TAG("GUNY1")
	PORT_BIT(0x1ff, 0x100, IPT_UNUSED)

INPUT_PORTS_END

static INPUT_PORTS_START(virtpool)
	PORT_INCLUDE(iteagle)

	PORT_MODIFY("SW5")
	PORT_DIPNAME(0x3, 0x1, "Resolution")
	PORT_DIPSETTING(0x1, "Medium")
	PORT_DIPSETTING(0x0, "Low (Hangs)")
	PORT_DIPSETTING(0x3, "VGA (Buggy)")

	PORT_MODIFY("IN1")
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("English")
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Aim")
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_MODIFY("SYSTEM")
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Slop")
	PORT_DIPNAME(0x0010, 0x00, "SW51-1")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x00, "Operator Mode")
	PORT_DIPSETTING(0x00, DEF_STR(No))
	PORT_DIPSETTING(0x80, DEF_STR(Yes))

INPUT_PORTS_END

static INPUT_PORTS_START(bbh)
	PORT_INCLUDE(iteagle)

	PORT_MODIFY("SW5")
	PORT_DIPNAME(0x3, 0x0, "Resolution")
	PORT_DIPSETTING(0x1, "Medium")
	PORT_DIPSETTING(0x0, "Low")
	PORT_DIPSETTING(0x2, "Low_Alt")

	PORT_MODIFY("IN1")
	PORT_BIT(0x0004, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Trigger")
	PORT_BIT(0x0008, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("Pump")
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_MODIFY("SYSTEM")

	PORT_DIPNAME(0x0020, 0x20, "Targeting")
	PORT_DIPSETTING(0x00, "Regular")
	PORT_DIPSETTING(0x20, "Secondary")

	PORT_MODIFY("TRACKX1")
	PORT_BIT(0xff, 0x00, IPT_UNUSED)

	PORT_MODIFY("TRACKY1")
	PORT_BIT(0xff, 0x00, IPT_UNUSED)

	PORT_MODIFY("GUNX1")
	PORT_BIT(0x3ff, 0x200, IPT_LIGHTGUN_X)
	PORT_SENSITIVITY(50) PORT_KEYDELTA(24) PORT_MINMAX(0, 0x3ff)

	PORT_MODIFY("GUNY1")
	PORT_BIT(0x1ff, 0x100, IPT_LIGHTGUN_Y)
	PORT_SENSITIVITY(50) PORT_KEYDELTA(12) PORT_MINMAX(0, 0x1ff)

INPUT_PORTS_END

static INPUT_PORTS_START(bbh2)
	PORT_INCLUDE(bbh)

	PORT_MODIFY("SW5")
	PORT_DIPNAME(0x3, 0x1, "Resolution")
	PORT_DIPSETTING(0x1, "Medium")
	PORT_DIPSETTING(0x0, "Low")
	PORT_DIPSETTING(0x2, "Low_Alt")

	PORT_MODIFY("GUNX1")
	PORT_BIT(0x1ff, 0x100, IPT_LIGHTGUN_X)
	PORT_SENSITIVITY(50) PORT_KEYDELTA(12) PORT_MINMAX(0, 0x1ff)
INPUT_PORTS_END

SYSTEM_BIOS_START(iteagle)
	SYSTEM_BIOS_ADD(1, "209", "Eagle 40MB bootrom 2.09")
	SYSTEM_BIOS_ADD(2, "208", "Eagle 40MB bootrom 2.08")
	SYSTEM_BIOS_ADD(3, "204", "Eagle 40MB bootrom 2.04")
	SYSTEM_BIOS_ADD(4, "201", "Eagle 40MB bootrom 2.01")
	SYSTEM_BIOS_ADD(5, "107", "Eagle 40MB bootrom 1.07")
	SYSTEM_BIOS_ADD(6, "106a", "Eagle 40MB bootrom 1.06a")
	SYSTEM_BIOS_ADD(7, "106", "Eagle 40MB bootrom 1.06")
	SYSTEM_BIOS_ADD(8, "105", "Eagle 40MB bootrom 1.05")
	SYSTEM_BIOS_ADD(9, "103", "Eagle bootrom 1.03")
	SYSTEM_BIOS_ADD(10, "102bbh", "BBH 8meg bootrom 1.02")
	SYSTEM_BIOS_ADD(11, "102", "Eagle bootrom 1.02")
	SYSTEM_BIOS_ADD(12, "101", "Eagle bootrom 1.01")
SYSTEM_BIOS_END

#define EAGLE_BIOS \
	ROM_REGION32_LE(0x100000, REGION_USER1, ROMREGION_ERASE00) \
	ROMX_LOAD("eagle_u15_v209.u15", 0x000000, 0x100000, CRC(e0fc1a16) SHA1(c9524f7ee6b95bd484a3b75bcbe2243cb273f84c), ROM_BIOS(1)) \
	ROMX_LOAD("eagle_u15_v208.u15", 0x000000, 0x100000, CRC(772f2864) SHA1(085063a4e34f29ebe3814823cd2c6323a050da36), ROM_BIOS(2)) \
	ROMX_LOAD("eagle_u15_v204.u15", 0x000000, 0x100000, CRC(f02e5523) SHA1(b979cf72a6992f1ecad9695a08c8d51e315ab537), ROM_BIOS(3)) \
	ROMX_LOAD("eagle_u15_v201.u15", 0x000000, 0x100000, CRC(e180442b) SHA1(4f50821fed5bcd786d989520aa2559d6c416fb1f), ROM_BIOS(4)) \
	ROMX_LOAD("golf_fore_u15_v107.u15", 0x000000, 0x100000, CRC(97a01fc9) SHA1(a421dbf4d097b2f50cc005d3cd0d63e562e03df8), ROM_BIOS(5)) \
	ROMX_LOAD("golf_fore_u15_v106a.u15", 0x000000, 0x100000, CRC(9c79b7ad) SHA1(ccf1c86e79d65bee30f399e0fa33a7839570d93b), ROM_BIOS(6)) \
	ROMX_LOAD("golf_fore_u15_v106.u15", 0x000000, 0x100000, CRC(56bc193d) SHA1(e531d208ef27f777d0784414885f390d1be654b9), ROM_BIOS(7)) \
	ROMX_LOAD("golf_fore_u15_v105.u15", 0x000000, 0x100000, CRC(3870dbe0) SHA1(09be2d86c7259cd81d945c757044b167a76f30db), ROM_BIOS(8)) \
	ROMX_LOAD("golf_fore_u15_v103.u15", 0x000000, 0x100000, CRC(c35f4cf2) SHA1(45301c18c7f8f78754c8ad60ea4d2da5a7dc55fb), ROM_BIOS(9)) \
	ROMX_LOAD("bbh_u15_v102.u15", 0x000000, 0x100000, CRC(1fd39e73) SHA1(d1ac758f94defc5c55c62594b3999a406dd9ef1f), ROM_BIOS(10)) \
	ROMX_LOAD("golf_fore_u15_v102.u15", 0x000000, 0x100000, CRC(4c000c5e) SHA1(4fd5ea2a0874759b621c9cd52cee55d282443e5d), ROM_BIOS(11)) \
	ROMX_LOAD("golf_fore_u15_v101.u15", 0x000000, 0x100000, CRC(2600bc2b) SHA1(c4b89e69c51e4a3bb1874407c4d30b6caed4f396), ROM_BIOS(12)) \
	ROM_REGION(0x30000, REGION_USER3, 0) \
	ROM_LOAD("17s20lpc_sb4.u26", 0x000000, 0x008000, CRC(62c4af8a) SHA1(6eca277b9c66a401990599e98fdca64a9e38cc9a)) \
	ROM_LOAD("17s20lpc_sb5.u26", 0x008000, 0x008000, CRC(c88b9d42) SHA1(b912d0fc50ecdc6a198c626f6e1644e8405fac6e)) \
	ROM_LOAD("17s50a_red1.u26", 0x010000, 0x020000, CRC(f5cf3187) SHA1(83b4a14de9959e5a776d97d424945d43501bda7f)) \
	ROM_REGION(0x2000, REGION_USER4, 0) \
	ROM_LOAD("e2-card1.u22.jed", 0x000000, 0x000bd1, CRC(9d1e1ace) SHA1(287d6a30e9f32137ef4eba54f0effa092c97a6eb)) \
	ROM_LOAD("e2-res3.u117.jed", 0x001000, 0x000bd1, CRC(4f1ff45a) SHA1(213cbdd6cd37ad9b5bfc9545084892a68d29f5ff))

ROM_START(iteagle)
	EAGLE_BIOS
ROM_END

ROM_START(virtpool)
	ROM_REGION32_LE(0x100000, REGION_USER1, ROMREGION_ERASE00)

	ROM_LOAD("eagle1_bootrom_v1p01", 0x000000, 0x080000, CRC(6c8c1593) SHA1(707d5633388f8dd4e9252f4d8d6f27c98c2cb35a))

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("itvp-1.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("virtualpool", 0, SHA1(be8f890c33701ca17fab8112ee6cd7b5e435d8cf))
ROM_END

ROM_START(carnking)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("ck1-us.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("carnival_king_v_1.00.11", 0, SHA1(c819af66d36df173ab17bf42f4045c7cca3203d8))
ROM_END

ROM_START(gtfore01)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("e2-led0.u53", 0x0000, 0x0880, CRC(6ec86dc6) SHA1(01665ad6d92d2b8e917e33ca705fab9258766513))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_v1.00.25", 0, SHA1(6dc445b982aee3bab93ade5c4f5d148471939ecc))
ROM_END

ROM_START(gtfore02)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g42-us-u.u53", 0x0000, 0x0880, CRC(06e0b452) SHA1(f6b865799cb94941e0e77453b9d556d5988b0194))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2002_v2.01.06", 0, SHA1(d1363bc17337c91684148b76fa1e73ac9dd80d8f))
ROM_END

ROM_START(gtfore03)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g43-us-u.u53", 0x0000, 0x0880, CRC(51c6f726) SHA1(9930337315128f89f7202893fb123ee3f0d33649))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2003_v3.00.10", 0, SHA1(d789ef86837a5012beb224c487537dd563d93886))
ROM_END

ROM_START(gtfore03a)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g43-us-u.u53", 0x0000, 0x0880, CRC(51c6f726) SHA1(9930337315128f89f7202893fb123ee3f0d33649))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2003_v3.00.09", 0, SHA1(3c9cf82c3ad87b0d6b5a21089795abd8a08f8dd2))
ROM_END

ROM_START(gtfore04)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g44-us-u.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2004_v4.00.08", 0, SHA1(739a52d6ce13bb6ac7a543ee0e8086fb66be19b9))
ROM_END

ROM_START(gtfore04a)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g44-us-u.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2004_v4.00.00", 0, SHA1(fe7525de89d67e0e3d10c48572fd04382543c19f))
ROM_END

ROM_START(gtfore05)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g45-us-u.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2005_v5.01.06", 0, SHA1(fa465263218d8e39102ec81d116c11447ef07e19))
ROM_END

ROM_START(gtfore05a)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g45-us-u.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2005_v5.01.02", 0, SHA1(6e20d60fb7e9ab6bf0086267fa5b4329d8a9f468))
ROM_END

ROM_START(gtfore05b)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g45-us-u.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2005_v5.01.00", 0, SHA1(d8de569d8cf97b5aaada10ce896eb3c75f1b37f1))
ROM_END

ROM_START(gtfore05c)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g45-us-u.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_2005_v5.00.00", 0, SHA1(4236f57e639cae2e5a3eaa97fb24f5ff80557e84))
ROM_END

ROM_START(gtfore06)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("g4c-us-u.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("golf_fore_complete_v6.00.01", 0, SHA1(e902b91bd739daee0b95b10e5cf33700dd63a76b))
ROM_END

ROM_START(bbh)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("e2-bbh0.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("bbh_v1.00.14", 0, SHA1(dd56f758c3e421005e06ac24c21d12f0f29b0f44))
ROM_END

ROM_START(bbhsc)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("bb15-us.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("bbhsc_v1.60.01", 0, SHA1(8554fdd7193ee27c0fe8ca921aa8db9c0378b313))
ROM_END

ROM_START(bbhsca)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("bb15-us.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("bbhsc_v1.50.07_cf", 0, SHA1(21dcf1f7e5ab901ac64e6afb099c35e273b3bf1f))
ROM_END

ROM_START(bbh2sp)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("bbh2-us.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("bbh2sp_v2.02.11", 0, SHA1(63e41cca534f4774bfba4b4dda9620fe805029b4))
ROM_END

ROM_START(bbh2spa)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("bbh2-us.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("bbh2sp_v2.02.09", 0, SHA1(fac3963b6da35a8c8b00f6826bc10e9c7230b1d6))
ROM_END

ROM_START(bbh2spb)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("bbh2-us.u53", 0x0000, 0x0880, NO_DUMP)

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("bbh2sp_v2.02.08", 0, SHA1(13b9b4ea0465f55dd1c7bc6e2f962c3c9b9566bd))
ROM_END

ROM_START(bbhcotw)
	EAGLE_BIOS

	ROM_REGION(0x0880, REGION_USER2, 0)
	ROM_LOAD("cw-us-8.u53", 0x0000, 0x0880, CRC(c5234b58) SHA1(fb47b2233147a3f633f01edebef9994c358bd162))

	DISK_REGION(REGION_DISKS)
	DISK_IMAGE("bbhcotw_v3.02.05_cf", 0, SHA1(b1fcaab3a5aa51821673a914333c8868d36f77ae))
ROM_END

GAMEB(2000, iteagle, 0, iteagle, iteagle, iteagle, iteagle, ROT0, "Incredible Technologies", "Eagle BIOS", NOT_A_DRIVER | GAME_IS_BIOS)
GAME(1998, virtpool, iteagle, virtpool, virtpool, virtpool, ROT0, "Incredible Technologies", "Virtual Pool", GAME_SUPPORTS_SAVE)
GAMEB(2002, carnking, iteagle, iteagle, iteagle, bbh2, carnking, ROT0, "Incredible Technologies", "Carnival King (v1.00.11)", GAME_SUPPORTS_SAVE)
GAMEB(2000, gtfore01, iteagle, iteagle, iteagle, iteagle, gtfore01, ROT0, "Incredible Technologies", "Golden Tee Fore! (v1.00.25)", GAME_SUPPORTS_SAVE)
GAMEB(2001, gtfore02, iteagle, iteagle, iteagle, iteagle, gtfore02, ROT0, "Incredible Technologies", "Golden Tee Fore! 2002 (v2.01.06)", GAME_SUPPORTS_SAVE)
GAMEB(2002, gtfore03, iteagle, iteagle, iteagle, iteagle, gtfore03, ROT0, "Incredible Technologies", "Golden Tee Fore! 2003 (v3.00.10)", GAME_SUPPORTS_SAVE)
GAMEB(2002, gtfore03a, gtfore03, iteagle, iteagle, iteagle, gtfore03, ROT0, "Incredible Technologies", "Golden Tee Fore! 2003 (v3.00.09)", GAME_SUPPORTS_SAVE)
GAMEB(2003, gtfore04, iteagle, iteagle, iteagle, iteagle, gtfore04, ROT0, "Incredible Technologies", "Golden Tee Fore! 2004 Extra (v4.00.08)", GAME_SUPPORTS_SAVE)
GAMEB(2003, gtfore04a, gtfore04, iteagle, iteagle, iteagle, gtfore04, ROT0, "Incredible Technologies", "Golden Tee Fore! 2004 (v4.00.00)", GAME_SUPPORTS_SAVE)
GAMEB(2004, gtfore05, iteagle, iteagle, iteagle, iteagle, gtfore05, ROT0, "Incredible Technologies", "Golden Tee Fore! 2005 Extra (v5.01.06)", GAME_SUPPORTS_SAVE)
GAMEB(2004, gtfore05a, gtfore05, iteagle, iteagle, iteagle, gtfore05, ROT0, "Incredible Technologies", "Golden Tee Fore! 2005 Extra (v5.01.02)", GAME_SUPPORTS_SAVE)
GAMEB(2004, gtfore05b, gtfore05, iteagle, iteagle, iteagle, gtfore05, ROT0, "Incredible Technologies", "Golden Tee Fore! 2005 Extra (v5.01.00)", GAME_SUPPORTS_SAVE)
GAMEB(2004, gtfore05c, gtfore05, iteagle, iteagle, iteagle, gtfore05, ROT0, "Incredible Technologies", "Golden Tee Fore! 2005 Extra (v5.00.00)", GAME_SUPPORTS_SAVE)
GAMEB(2005, gtfore06, iteagle, iteagle, iteagle, iteagle, gtfore06, ROT0, "Incredible Technologies", "Golden Tee Fore! 2006 Complete (v6.00.01)", GAME_SUPPORTS_SAVE)
GAMEB(2000, bbh, iteagle, iteagle, bbh, bbh, bbh, ROT0, "Incredible Technologies", "Big Buck Hunter (v1.00.14)", GAME_SUPPORTS_SAVE)
GAMEB(2002, bbhsc, iteagle, iteagle, bbh, bbh, bbhsc, ROT0, "Incredible Technologies", "Big Buck Hunter - Shooter's Challenge (v1.60.01)", GAME_SUPPORTS_SAVE)
GAMEB(2002, bbhsca, bbhsc, iteagle, bbh, bbh, bbhsc, ROT0, "Incredible Technologies", "Big Buck Hunter - Shooter's Challenge (v1.50.07)", GAME_SUPPORTS_SAVE)
GAMEB(2004, bbh2sp, iteagle, iteagle, iteagle, bbh2, bbh2sp, ROT0, "Incredible Technologies", "Big Buck Hunter II - Sportsman's Paradise (v2.02.11)", GAME_SUPPORTS_SAVE)
GAMEB(2003, bbh2spa, bbh2sp, iteagle, iteagle, bbh2, bbh2sp, ROT0, "Incredible Technologies", "Big Buck Hunter II - Sportsman's Paradise (v2.02.09)", GAME_SUPPORTS_SAVE)
GAMEB(2003, bbh2spb, bbh2sp, iteagle, iteagle, bbh2, bbh2sp, ROT0, "Incredible Technologies", "Big Buck Hunter II - Sportsman's Paradise (v2.02.08)", GAME_SUPPORTS_SAVE)
GAMEB(2006, bbhcotw, iteagle, iteagle, iteagle, bbh2, bbhcotw, ROT0, "Incredible Technologies", "Big Buck Hunter Call of the Wild (v3.02.5)", GAME_SUPPORTS_SAVE)

