// license:GPL-2.0+
// copyright-holders:David Haywood, MetalliC, flyinghead, Andrea Mazzoleni
/*
 * Sega System SP devices
 *
 * Unlike a regular NAOMI M4 board, the ROM board of System SP has not only
 * the ROM itself, but also other hardware:
 * 0x00000000 - 0x1fffffff - FlashROM, like in a regular NAOMI M4 cartridge
 * 0x39xxxxxx - SRAM (128KB)
 * 0x3axxxxxx - CF IDE registers (0 - data, 4 - error, 8 - sector count, etc)
 * 0x3bxxxxxx - CF IDE AltStatus/Device Ctrl register
 * 0x3dxxxxxx - Network aka Media board shared buffer/RAM
 * 0x3fxxxxxx - Network board present flag (0x01)
 *
 * The SRAM and the present flag are 8 bit devices on a 16 bit bus, each even
 * byte accesses the actual data, each odd byte is 0xff.
 *
 * The ROM board is accessed by the G1 bus PIO or DMA, or directly by the
 * banked area 0x0100xxxx of the SH-4 address space.
 */
/*
 * Differences from MAME:
 * MAME has only the bank register, the inputs and the serial EEPROM. All the
 * other devices are derived from Flycast, as C handlers of the legacy 64 bit
 * SH-4 map.
 *
 * Differences from Flycast:
 * The network board only answers to the BIOS, reporting its firmware and its
 * address. All the socket operations fail, as without a cable. The game of the
 * CompactFlash card is copied in the flash memory at the start, to avoid the
 * long installation of the BIOS, that still works if the copy fails.
 */

#include "driver.h"
#include "harddisk.h"
#include "machine/dc.h"
#include "machine/naomibd.h"
#include "machine/segasp.h"

#define SRAM_SIZE 0x20000
#define EEPROM_SIZE 0x80
#define NETWORK_SIZE 0x800000

/* devices in the bits 24-29 of the ROM board address */
#define DEVICE_SRAM 0x39
#define DEVICE_CF 0x3a
#define DEVICE_CF_CONTROL 0x3b
#define DEVICE_NETWORK 0x3d
#define DEVICE_NETWORK_PRESENT 0x3f

static const struct segasp_interface* sp_intf;
static UINT8* sp_rom;
static UINT32 sp_rom_size;
static UINT8 sp_sram[SRAM_SIZE];
static UINT16 sp_bank;
static UINT8 sp_pending;

/*
 * Serial EEPROM AT93C46 of the ROM board, organized in 16 bit words
 */

static UINT8 eep_data[EEPROM_SIZE];
static UINT8 eep_cs;
static UINT8 eep_clock;
static UINT8 eep_input;
static UINT8 eep_unlocked;
static UINT32 eep_command; /* received bits, including the start bit */
static UINT8 eep_count;
static UINT32 eep_out; /* bits to send, the output is the bit 16 */
static UINT8 eep_out_count;

static UINT16 eep_read(unsigned address)
{
	return (eep_data[address * 2] << 8) | eep_data[address * 2 + 1];
}

static void eep_write(unsigned address, UINT16 data)
{
	if (!eep_unlocked)
		return;
	eep_data[address * 2] = data >> 8;
	eep_data[address * 2 + 1] = data;
}

static void eep_execute(void)
{
	unsigned i;

	if (eep_count == 9) {
		unsigned address = eep_command & 0x3f;

		switch ((eep_command >> 6) & 3) {
		case 0 :
			if ((address >> 4) == 0)
				eep_unlocked = 0;
			else if ((address >> 4) == 3)
				eep_unlocked = 1;
			else if ((address >> 4) == 2) {
				for (i = 0; i < EEPROM_SIZE / 2; ++i)
					eep_write(i, 0xffff);
			} else
				return; /* write all, wait for the data */
			break;
		case 1 :
			return; /* write, wait for the data */
		case 2 :
			/* a dummy 0 bit precedes the data */
			eep_out = eep_read(address);
			eep_out_count = 17;
			break;
		case 3 :
			eep_write(address, 0xffff);
			break;
		}
		eep_count = 0;
	} else if (eep_count == 25) {
		if (((eep_command >> 22) & 3) == 1)
			eep_write((eep_command >> 16) & 0x3f, eep_command);
		else {
			for (i = 0; i < EEPROM_SIZE / 2; ++i)
				eep_write(i, eep_command);
		}
		eep_count = 0;
	}
}

static void eep_lines_w(UINT8 data)
{
	UINT8 clock = (data >> 2) & 1;

	eep_input = data & 1;
	eep_cs = (data >> 1) & 1;
	if (!eep_cs) {
		eep_count = 0;
		eep_out_count = 0;
	} else if (clock && !eep_clock) {
		if (eep_out_count) {
			eep_out <<= 1;
			--eep_out_count;
		}
		if (!eep_out_count && (eep_count || eep_input)) {
			if (!eep_count)
				eep_command = 0;
			eep_command = (eep_command << 1) | eep_input;
			++eep_count;
			eep_execute();
		}
	}
	eep_clock = clock;
}

static int eep_line_r(void)
{
	/* when not sending data the line is high, the EEPROM is ready */
	return eep_out_count ? (eep_out >> 16) & 1 : 1;
}

/*
 * CompactFlash card, read by the BIOS to program the flash memory
 */

#define CF_SECTOR 512
#define CF_COMMAND_TIME TIME_IN_USEC(10)

/* status */
#define CF_DRQ 0x08
#define CF_DSC 0x10
#define CF_DF 0x20
#define CF_RDY 0x40
#define CF_BSY 0x80

/* device control */
#define CF_NIEN 0x02
#define CF_SRST 0x04

static hard_disk_file* cf_disk; /* 0 without a card */
static mame_timer* cf_timer;

static struct {
	UINT8 count;
	UINT8 number;
	UINT8 cylinder_low;
	UINT8 cylinder_high;
	UINT8 head;
	UINT8 status;
	UINT8 control;
	UINT8 buffer[CF_SECTOR];
	UINT16 index; /* next byte to read, CF_SECTOR if there is nothing */
} cf;

/*
 * Interrupts
 */

static void sp_interrupt_update(void)
{
	UINT8 pending = sp_pending;

	/* the card can disable its interrupt */
	if (cf.control & CF_NIEN)
		pending &= ~SEGASP_INT_ATA;
	if (pending)
		dc_sysctrl[SB_ISTEXT] |= IST_EXT_DIMM;
	else
		dc_sysctrl[SB_ISTEXT] &= ~IST_EXT_DIMM;
	dc_update_interrupts();
}

void segasp_interrupt(UINT8 mask)
{
	sp_pending |= mask;
	sp_interrupt_update();
}

/*
 * UARTs of the ROM board
 */

#define UART_FIFO_SIZE 1024 /* power of two */

static struct uart {
	void (*write)(int index, UINT8 data);
	UINT8 fifo[UART_FIFO_SIZE]; /* bytes to receive */
	UINT16 head;
	UINT16 count;
} uart[2];

void segasp_uart_connect(int index, void (*write)(int index, UINT8 data))
{
	uart[index].write = write;
}

void segasp_uart_send(int index, const UINT8* data, unsigned size)
{
	struct uart* u = &uart[index];
	unsigned i;

	for (i = 0; i < size && u->count < UART_FIFO_SIZE; ++i) {
		u->fifo[(u->head + u->count) & (UART_FIFO_SIZE - 1)] = data[i];
		++u->count;
	}
}

static void uart_interrupt(int index)
{
	segasp_interrupt(index ? SEGASP_INT_UART2 : SEGASP_INT_UART1);
}

static UINT8 uart_read(int index, unsigned reg)
{
	struct uart* u = &uart[index];
	UINT8 data;

	switch (reg) {
	case 0 :
		if (!u->count)
			return 0;
		data = u->fifo[u->head];
		u->head = (u->head + 1) & (UART_FIFO_SIZE - 1);
		if (--u->count == 0)
			uart_interrupt(index);
		return data;
	case 2 :
		return MIN(u->count, 0xff);
	case 6 :
		return u->count ? 0x08 : 0;
	}
	return 0;
}

static void uart_write(int index, unsigned reg, UINT8 data)
{
	struct uart* u = &uart[index];

	switch (reg) {
	case 0 :
		if (u->write) {
			u->write(index, data);
			uart_interrupt(index);
		}
		break;
	case 10 :
	case 11 :
		/* a change of the baud rate drops the received data */
		u->count = 0;
		break;
	}
}

static void cf_done(int param)
{
	cf.status = (cf.status & ~CF_BSY) | CF_RDY;
	segasp_interrupt(SEGASP_INT_ATA);
}

/**
 * Read the addressed sector, always in LBA mode
 */
static void cf_sector_read(void)
{
	UINT32 lba = ((cf.head & 0x0f) << 24) | (cf.cylinder_high << 16) | (cf.cylinder_low << 8) | cf.number;

	if (!hard_disk_read(cf_disk, lba, 1, cf.buffer))
		memset(cf.buffer, 0, CF_SECTOR);
	cf.index = 0;
	cf.status |= CF_DRQ;
}

static UINT8 cf_data_r(void)
{
	UINT8 data;

	if (cf.index == CF_SECTOR)
		return 0;
	data = cf.buffer[cf.index++];
	if (cf.index == CF_SECTOR) {
		/* the count 0 is for 256 sectors */
		if (--cf.count) {
			if (++cf.number == 0 && ++cf.cylinder_low == 0 && ++cf.cylinder_high == 0)
				++cf.head;
			cf_sector_read();
			segasp_interrupt(SEGASP_INT_ATA);
		} else {
			cf.status &= ~CF_DRQ;
		}
	}
	return data;
}

static UINT16 cf_r(unsigned reg, UINT16 mem_mask)
{
	UINT16 data;

	switch (reg) {
	case 0x00 :
		if (!cf_disk)
			return 0;
		data = cf_data_r();
		if (mem_mask == 0) {
			data |= cf_data_r() << 8;
			/* bit 14 of the bank enables the decryption */
			if (sp_bank & 0x4000)
				data = naomi_board_m4_decrypt(data);
		}
		return data;
	case 0x08 : return cf.count;
	case 0x0c : return cf.number;
	case 0x10 : return cf.cylinder_low;
	case 0x14 : return cf.cylinder_high;
	case 0x18 : return cf.head;
	case 0x1c :
		data = cf.status;
		cf.status &= ~CF_DSC;
		return data;
	}
	return 0;
}

static void cf_w(unsigned reg, UINT8 data)
{
	switch (reg) {
	case 0x08 : cf.count = data; break;
	case 0x0c : cf.number = data; break;
	case 0x10 : cf.cylinder_low = data; break;
	case 0x14 : cf.cylinder_high = data; break;
	case 0x18 : cf.head = data | 0xa0; break;
	case 0x1c :
		if (!cf_disk)
			break;
		switch (data) {
		case 0x20 : /* read sectors */
			cf_sector_read();
			break;
		case 0xe1 : /* idle immediate */
			break;
		default :
			logerror("segasp: unknown CompactFlash command %02x\n", data);
			return;
		}
		cf.status = (cf.status & ~CF_RDY) | CF_BSY;
		timer_adjust(cf_timer, CF_COMMAND_TIME, 0, 0);
		break;
	}
}

static void cf_control_w(UINT8 data)
{
	/* reset at the end of the pulse */
	if ((cf.control & CF_SRST) && !(data & CF_SRST)) {
		cf.index = CF_SECTOR;
		cf.status &= ~CF_DRQ;
	}
	cf.control = data & (CF_NIEN | CF_SRST);
	sp_interrupt_update();
}

/*
 * Flash memory of the ROM board, programmed from the CompactFlash card
 */

#define FLASH_CHIP 0x4000000
#define FLASH_SECTOR 0x20000

enum {
	FLASH_READ,
	FLASH_UNLOCK1, /* after AA at AAA */
	FLASH_UNLOCK2, /* after 55 at 555 */
	FLASH_PROGRAM,
	FLASH_BUFFER_COUNT,
	FLASH_BUFFER,
	FLASH_ERASE, /* after the command 80 */
	FLASH_ERASE_UNLOCK1,
	FLASH_ERASE_UNLOCK2
};

static UINT8 flash_state;
static UINT16 flash_count; /* words of the write buffer still to receive */

static void flash_erase(UINT32 offset, UINT32 size)
{
	offset &= ~(size - 1);
	if (offset < sp_rom_size)
		memset(sp_rom + offset, 0xff, MIN(size, sp_rom_size - offset));
}

static void flash_program(UINT32 offset, UINT16 data)
{
	if (offset + 1 < sp_rom_size) {
		sp_rom[offset] = data;
		sp_rom[offset + 1] = data >> 8;
	}
}

/**
 * Return 0 if the write is not a command
 */
static int flash_w(UINT32 offset, UINT16 data)
{
	unsigned address = offset & 0xffe;
	UINT8 state = flash_state;

	flash_state = FLASH_READ;
	switch (state) {
	case FLASH_READ :
		if (address == 0xaaa && data == 0xaa) {
			flash_state = FLASH_UNLOCK1;
			return 1;
		}
		/* confirmation of the write buffer, already in the memory */
		return data == 0x29;
	case FLASH_UNLOCK1 :
		if (address == 0x554 && data == 0x55)
			flash_state = FLASH_UNLOCK2;
		break;
	case FLASH_UNLOCK2 :
		if (data == 0x25)
			flash_state = FLASH_BUFFER_COUNT;
		else if (address == 0xaaa && data == 0xa0)
			flash_state = FLASH_PROGRAM;
		else if (address == 0xaaa && data == 0x80)
			flash_state = FLASH_ERASE;
		break;
	case FLASH_PROGRAM :
		flash_program(offset, data);
		break;
	case FLASH_BUFFER_COUNT :
		flash_count = data + 1;
		flash_state = FLASH_BUFFER;
		break;
	case FLASH_BUFFER :
		flash_program(offset, data);
		if (--flash_count)
			flash_state = FLASH_BUFFER;
		break;
	case FLASH_ERASE :
		if (address == 0xaaa && data == 0xaa)
			flash_state = FLASH_ERASE_UNLOCK1;
		break;
	case FLASH_ERASE_UNLOCK1 :
		if (address == 0x554 && data == 0x55)
			flash_state = FLASH_ERASE_UNLOCK2;
		break;
	case FLASH_ERASE_UNLOCK2 :
		if (address == 0xaaa && data == 0x10)
			flash_erase(offset, FLASH_CHIP);
		else if (data == 0x30)
			flash_erase(offset, FLASH_SECTOR);
		break;
	}
	return 1;
}

static UINT16 le16(const UINT8* data)
{
	return data[0] | (data[1] << 8);
}

static UINT32 le32(const UINT8* data)
{
	return le16(data) | ((UINT32)le16(data + 2) << 16);
}

/**
 * Copy the game from the card to the flash memory, as already installed by the
 * BIOS, that needs two minutes for it.
 *
 * The card has a FAT16 partition with a small descriptor and the image of the
 * flash memory, that is the biggest file. The BIOS always verifies the flash
 * memory, and if this copy is missing or wrong it installs the game by itself.
 */
void segasp_board_install(void)
{
	UINT8 sector[CF_SECTOR];
	UINT8* fat;
	UINT32 start, fat_start, fat_size, root, data, cluster_size, size, offset, i;
	unsigned entries, cluster;

	if (!cf_disk || !hard_disk_read(cf_disk, 0, 1, sector) || le16(sector + 510) != 0xaa55)
		return;
	start = le32(sector + 446 + 8);
	if (!hard_disk_read(cf_disk, start, 1, sector) || le16(sector + 11) != CF_SECTOR)
		return;
	cluster_size = sector[13];
	fat_start = start + le16(sector + 14);
	entries = le16(sector + 17);
	fat_size = le16(sector + 22);
	root = fat_start + sector[16] * fat_size;
	data = root + entries * 32 / CF_SECTOR;

	size = 0;
	cluster = 0;
	for (i = 0; i < entries; ++i) {
		const UINT8* entry = sector + i * 32 % CF_SECTOR;

		if (i * 32 % CF_SECTOR == 0 && !hard_disk_read(cf_disk, root + i * 32 / CF_SECTOR, 1, sector))
			return;
		if (entry[0] == 0)
			break;
		/* skip the deleted files, the directories and the volume names */
		if (entry[0] != 0xe5 && !(entry[11] & 0x18) && le32(entry + 28) > size) {
			size = le32(entry + 28);
			cluster = le16(entry + 26);
		}
	}
	if (size > sp_rom_size)
		return;

	fat = malloc(fat_size * CF_SECTOR);
	if (!fat)
		return;
	for (i = 0; i < fat_size; ++i)
		if (!hard_disk_read(cf_disk, fat_start + i, 1, fat + i * CF_SECTOR))
			size = 0;
	offset = 0;
	while (offset < size && cluster >= 2 && cluster < fat_size * CF_SECTOR / 2) {
		for (i = 0; i < cluster_size && offset + CF_SECTOR <= size; ++i, offset += CF_SECTOR)
			if (!hard_disk_read(cf_disk, data + (cluster - 2) * cluster_size + i, 1, sp_rom + offset))
				size = 0;
		cluster = le16(fat + cluster * 2);
	}
	free(fat);

	/*
	 * Most of the images are encrypted twice, and the BIOS removes the first
	 * layer when it writes the flash memory. The stream restarts every 16 words.
	 */
	for (i = 0; i < 16; ++i) {
		UINT16 word = naomi_board_m4_decrypt(le16(sp_rom + i * 2));
		sector[i * 2] = word;
		sector[i * 2 + 1] = word >> 8;
	}
	if (memcmp(sector, "SystemSP", 8) != 0) {
		for (i = 0; i < size; i += 2) {
			UINT16 word = naomi_board_m4_decrypt(le16(sp_rom + i));
			sp_rom[i] = word;
			sp_rom[i + 1] = word >> 8;
		}
	}
}

/*
 * Network board
 */

#define NET_OK 0x8001
#define NET_ERROR 0x8000

static UINT8* net_ram;
static UINT32 net_address;
static UINT32 net_mask;

static UINT16 net_read16(UINT32 offset)
{
	offset &= NETWORK_SIZE - 2;
	return net_ram[offset] | (net_ram[offset + 1] << 8);
}

static void net_write16(UINT32 offset, UINT16 data)
{
	offset &= NETWORK_SIZE - 2;
	net_ram[offset] = data;
	net_ram[offset + 1] = data >> 8;
}

static UINT32 net_read32(UINT32 offset)
{
	return net_read16(offset) | ((UINT32)net_read16(offset + 2) << 16);
}

static void net_write32(UINT32 offset, UINT32 data)
{
	net_write16(offset, data);
	net_write16(offset + 2, data >> 16);
}

/**
 * Execute the request at 0x200, and write the reply at 0
 */
static void net_execute(void)
{
	/* three lines of text for the network test of the BIOS */
	static const char test[0x33] = "CHECKING NETWORK\0NOT CONNECTED   \0--- COMPLETED---";
	UINT8 id = net_ram[0x200];
	UINT16 command = net_read16(0x202);
	UINT16 result = NET_OK;

	memset(net_ram, 0, 32);
	net_ram[0] = id;
	switch (command) {
	case 0x001 : /* init */
		break;
	case 0x100 : /* status, 5 is ready */
		net_write32(4, 5);
		break;
	case 0x101 : /* firmware version 1.25 */
		net_ram[4] = 0x25;
		net_ram[5] = 0x01;
		break;
	case 0x104 : /* get the network type, 5 is Ethernet with a static address */
		net_write32(4, 5);
		net_write32(0x24, net_address);
		net_write32(0x28, net_mask);
		break;
	case 0x204 : /* set the network type */
		net_address = net_read32(0x24);
		net_mask = net_read32(0x28);
		break;
	case 0x301 : /* network test, with the text written in main RAM */
		dc_dma_write(net_read32(0x208), (const UINT8*)test, sizeof(test));
		net_write32(4, 1);
		break;
	default :
		logerror("segasp: network command %03x\n", command);
		result = NET_ERROR;
		break;
	}
	net_write16(2, result);
	segasp_interrupt(SEGASP_INT_NETWORK);
}

UINT16 segasp_network_status_r(void)
{
	return (dc_sysctrl[SB_ISTEXT] & IST_EXT_DIMM) ? 0x8002 : 0x8102;
}

void segasp_network_status_w(UINT16 data)
{
	if (data & 0x100) {
		sp_pending &= ~SEGASP_INT_NETWORK;
		sp_interrupt_update();
	}
	if (!(data & 2))
		net_execute();
}

/*
 * ROM board
 */

int segasp_board_device(UINT32 offset)
{
	return (offset & 0x38000000) == 0x38000000;
}

UINT16 segasp_board_r(UINT32 offset)
{
	switch (offset >> 24) {
	case DEVICE_SRAM :
		return 0xff00 | sp_sram[(offset / 2) & (SRAM_SIZE - 1)];
	case DEVICE_NETWORK :
		return net_read16(offset);
	case DEVICE_NETWORK_PRESENT :
		return 1;
	}
	return 0xffff;
}

/**
 * Return 0 if the write is not handled
 */
int segasp_board_w(UINT32 offset, UINT16 data)
{
	switch (offset >> 24) {
	case DEVICE_SRAM :
		sp_sram[(offset / 2) & (SRAM_SIZE - 1)] = data;
		return 1;
	case DEVICE_NETWORK :
		net_write16(offset, data);
		/* the BIOS writes the first commands in the reply area, as in Flycast */
		if ((offset & (NETWORK_SIZE - 2)) == 2)
			net_write16(0x202, data);
		return 1;
	}
	if (segasp_board_device(offset))
		return 0;
	return flash_w(offset & 0x1fffffff, data);
}

/**
 * Banked access of 16 bits, or of 8 bits if only one byte is unmasked
 */
static UINT16 bank_read(UINT32 address, UINT16 mem_mask)
{
	UINT32 offset = ((UINT32)(sp_bank & 0x3fff) << 16) | address;

	switch (offset >> 24) {
	case DEVICE_SRAM :
		return segasp_board_r(offset);
	case DEVICE_CF :
		return cf_r(address & 0xffff, mem_mask);
	case DEVICE_CF_CONTROL :
		return cf.status;
	case DEVICE_NETWORK :
		return 0xffff;
	case DEVICE_NETWORK_PRESENT :
		return 0;
	}
	if (offset + 1 < sp_rom_size)
		return sp_rom[offset] | (sp_rom[offset + 1] << 8);
	return 0xffff;
}

static void bank_write(UINT32 address, UINT16 data, UINT16 mem_mask)
{
	UINT32 offset = ((UINT32)(sp_bank & 0x3fff) << 16) | address;

	switch (offset >> 24) {
	case DEVICE_SRAM :
		if (!(mem_mask & 0xff))
			segasp_board_w(offset, data);
		break;
	case DEVICE_CF :
		cf_w(address, data);
		break;
	case DEVICE_CF_CONTROL :
		cf_control_w(data);
		break;
	}
}

READ64_HANDLER(segasp_bank_r)
{
	UINT64 value = 0;
	unsigned i;

	for (i = 0; i < 4; ++i) {
		UINT16 mask = mem_mask >> (i * 16);
		if (mask != 0xffff)
			value |= (UINT64)bank_read(offset * 8 + i * 2, mask) << (i * 16);
	}
	return value;
}

WRITE64_HANDLER(segasp_bank_w)
{
	unsigned i;

	for (i = 0; i < 4; ++i) {
		UINT16 mask = mem_mask >> (i * 16);
		if (mask != 0xffff)
			bank_write(offset * 8 + i * 2, data >> (i * 16), mask);
	}
}

/*
 * Registers
 */

static UINT32 reg_read(unsigned reg)
{
	if (reg >= 0x180 && reg < 0x200)
		return uart_read((reg >> 6) & 1, (reg & 0x3f) / 4);

	switch (reg) {
	case 0x000 :
		return sp_bank;
	case 0x080 : {
		/* interrupt status, cleared by the read */
		UINT8 pending = sp_pending;
		sp_pending = 0;
		sp_interrupt_update();
		return pending;
	}
	case 0x100 : return sp_intf->port_r(SEGASP_CN9_17);
	case 0x104 : return sp_intf->port_r(SEGASP_CN9_41);
	case 0x108 : return sp_intf->port_r(SEGASP_CN9_25);
	case 0x10c : return sp_intf->port_r(SEGASP_CN9_33);
	case 0x110 : return sp_intf->port_r(SEGASP_CN9_49);
	case 0x118 : return sp_intf->port_r(SEGASP_DSW);
	case 0x120 : return sp_intf->port_r(SEGASP_CN10_9);
	case 0x128 : return eep_line_r() << 4;
	case 0x150 : return sp_intf->port_r(SEGASP_CONFIG);
	}
	return 0;
}

static void reg_write(unsigned reg, UINT32 data)
{
	if (reg >= 0x180 && reg < 0x200) {
		uart_write((reg >> 6) & 1, (reg & 0x3f) / 4, data);
		return;
	}

	switch (reg) {
	case 0x000 :
		sp_bank = data;
		break;
	case 0x10c :
		sp_intf->port_w(SEGASP_CN9_33, data);
		break;
	case 0x110 :
		sp_intf->port_w(SEGASP_CN9_49, data);
		break;
	case 0x114 :
		sp_intf->port_w(SEGASP_CN10_17, data);
		break;
	case 0x128 :
		eep_lines_w(data);
		break;
	}
}

READ64_HANDLER(segasp_reg_r)
{
	UINT64 value = 0;

	if ((UINT32)mem_mask != 0xffffffff)
		value = reg_read(offset * 8);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		value |= (UINT64)reg_read(offset * 8 + 4) << 32;
	return value;
}

WRITE64_HANDLER(segasp_reg_w)
{
	/* all the registers are in the low 16 bits, or in the low 8 bits */
	if (!(mem_mask & 0xff))
		reg_write(offset * 8, data);
	if (!((mem_mask >> 32) & 0xff))
		reg_write(offset * 8 + 4, data >> 32);
}

void nvram_handler_segasp_board(nvram_file* file, int read_or_write, const UINT8* eeprom)
{
	UINT8 data[EEPROM_SIZE];
	int i;

	if (read_or_write) {
		nvram_write(file, "sram", sp_sram, SRAM_SIZE);
		/* in memory it's in big-endian format, but MAME saves it in little-endian */
		for (i = 0; i < EEPROM_SIZE; ++i)
			data[i] = eep_data[i ^ 1];
		nvram_write(file, "sp_eeprom", data, EEPROM_SIZE);
	} else {
		if (!nvram_read(file, "sram", sp_sram, SRAM_SIZE))
			memset(sp_sram, 0, SRAM_SIZE);
		if (nvram_read(file, "sp_eeprom", data, EEPROM_SIZE)) {
			for (i = 0; i < EEPROM_SIZE; ++i)
				eep_data[i] = data[i ^ 1];
		} else
			memcpy(eep_data, eeprom, EEPROM_SIZE);
	}
}

void segasp_board_init(const struct segasp_interface* intf, UINT8* rom, UINT32 size)
{
	int i;

	sp_intf = intf;
	sp_rom = rom;
	sp_rom_size = size;
	net_ram = auto_malloc(NETWORK_SIZE);
	memset(uart, 0, sizeof(uart));
	cf_disk = get_disk_handle(0) ? hard_disk_open(get_disk_handle(0)) : 0;
	cf_timer = timer_alloc(cf_done);

	state_save_register_global_array(sp_sram);
	state_save_register_global(sp_bank);
	state_save_register_global(sp_pending);
	state_save_register_global_array(eep_data);
	state_save_register_global(eep_cs);
	state_save_register_global(eep_clock);
	state_save_register_global(eep_input);
	state_save_register_global(eep_unlocked);
	state_save_register_global(eep_command);
	state_save_register_global(eep_count);
	state_save_register_global(eep_out);
	state_save_register_global(eep_out_count);
	state_save_register_global(cf.count);
	state_save_register_global(cf.number);
	state_save_register_global(cf.cylinder_low);
	state_save_register_global(cf.cylinder_high);
	state_save_register_global(cf.head);
	state_save_register_global(cf.status);
	state_save_register_global(cf.control);
	state_save_register_global_array(cf.buffer);
	state_save_register_global(cf.index);
	state_save_register_global(flash_state);
	state_save_register_global(flash_count);
	state_save_register_global_pointer(net_ram, NETWORK_SIZE);
	state_save_register_global(net_address);
	state_save_register_global(net_mask);
	for (i = 0; i < 2; ++i) {
		state_save_register_item_array("segasp_uart", i, uart[i].fifo);
		state_save_register_item("segasp_uart", i, uart[i].head);
		state_save_register_item("segasp_uart", i, uart[i].count);
	}
}

void segasp_board_reset(void)
{
	sp_bank = 0;
	sp_pending = 0;
	memset(&cf, 0, sizeof(cf));
	cf.index = CF_SECTOR;
	cf.head = 0xa0;
	/* drive fault without a card */
	cf.status = CF_DSC | (cf_disk ? CF_RDY : CF_DF);
	timer_adjust(cf_timer, TIME_NEVER, 0, 0);
	flash_state = FLASH_READ;
	uart[0].head = uart[0].count = 0;
	uart[1].head = uart[1].count = 0;
	eep_cs = 0;
	eep_clock = 0;
	eep_input = 0;
	eep_unlocked = 0;
	eep_command = 0;
	eep_count = 0;
	eep_out = 0;
	eep_out_count = 0;
	memset(net_ram, 0, NETWORK_SIZE);
	net_address = 0x641ea8c0; /* 192.168.30.100 */
	net_mask = 0x00ffffff;
}

