// license:GPL-2.0+
// copyright-holders:David Haywood, MetalliC, flyinghead, Andrea Mazzoleni
#ifndef SEGASP_H
#define SEGASP_H

/* System SP devices, on the ROM board and on the G2 bus expansion area */

/* 8 bit ports of the I/O chip */
enum {
	SEGASP_CN9_17, /* IN_PORT0, CN9 17-24 */
	SEGASP_CN9_41, /* IN_PORT1, CN9 41-48 */
	SEGASP_CN9_25, /* IN_PORT3, CN9 25-32 */
	SEGASP_CN9_33, /* CN9 33-40, input or output */
	SEGASP_CN9_49, /* CN9 49-56, output */
	SEGASP_CN10_17, /* CN10 17-24, output */
	SEGASP_DSW, /* DIP switches and jumpers */
	SEGASP_CN10_9, /* G_PORT, CN10 9-16 */
	SEGASP_CONFIG /* ROM board type and BIOS debug mode */
};

struct segasp_interface {
	UINT8 (*port_r)(unsigned port);
	void (*port_w)(unsigned port, UINT8 data);
};

#define SEGASP_INT_UART1 0x01
#define SEGASP_INT_UART2 0x02
#define SEGASP_INT_NETWORK 0x08
#define SEGASP_INT_ATA 0x10

/* rom is the flash memory of the ROM board, also written by the games */
void segasp_board_init(const struct segasp_interface* intf, UINT8* rom, UINT32 size);
/* copy the game of the CompactFlash card in the flash memory, after naomi_board_init() */
void segasp_board_install(void);
void segasp_board_reset(void);
void segasp_interrupt(UINT8 mask);

/*
 * Device connected to one of the two UARTs of the ROM board, 0 or 1. It receives
 * the bytes written by the SH-4, and it answers with segasp_uart_send().
 */
void segasp_uart_connect(int index, void (*write)(int index, UINT8 data));
void segasp_uart_send(int index, const UINT8* data, unsigned size);

/* eeprom is the default data of the serial EEPROM of the ROM board */
void nvram_handler_segasp_board(nvram_file* file, int read_or_write, const UINT8* eeprom);

/* devices over the ROM space, reached by the registers of the cartridge */
int segasp_board_device(UINT32 offset);
UINT16 segasp_board_r(UINT32 offset);
int segasp_board_w(UINT32 offset, UINT16 data);
UINT16 segasp_network_status_r(void);
void segasp_network_status_w(UINT16 data);

/* 0x01000000 - 0x0100ffff, banked access to the ROM board */
READ64_HANDLER(segasp_bank_r);
WRITE64_HANDLER(segasp_bank_w);

/* 0x01010000 - 0x010101ff, registers */
READ64_HANDLER(segasp_reg_r);
WRITE64_HANDLER(segasp_reg_w);

#endif

