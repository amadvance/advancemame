// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andrea Mazzoleni
#ifndef MIEZ80_H
#define MIEZ80_H

/* Sega 315-6146 MIE with its Z80, for the hosts accessing its memory and ports */

struct miez80_interface {
	int cpunum;
	/* the pins of the ports A to H in input, 0xff if not set */
	UINT8 (*port_read)(int port);
	/* a port in output changed, optional */
	void (*port_write)(int port, UINT8 data);
	unsigned boards; /* JVS boards, already set with mie_init() */
};

void miez80_init(const struct miez80_interface* intf);
void miez80_reset(void);

/* the level of a port in output, 0xff if in input */
UINT8 miez80_port_output(int port);

/* the host bus */
UINT8 miez80_host_port_r(offs_t offset);
void miez80_host_port_w(offs_t offset, UINT8 data);
UINT8 miez80_host_mem_r(offs_t offset);
void miez80_host_mem_w(offs_t offset, UINT8 data);
void miez80_busrq_w(int state);
int miez80_busak_r(void);

MACHINE_DRIVER_EXTERN(miez80);

#endif

