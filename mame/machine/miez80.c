// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andrea Mazzoleni
/*
 * MIE aka Sega 315-6146, MAPLE-JVS bridge Z80-based MCU
 *
 * Todos:
 * - ports 00-0f is identical to Sega 315-5338A/315-5649 I/O ICs
 *   (used in Sega H1, Model 2, etc). devicefication needed.
 *
 * - ports 10-15 and 20-25 is standard 8250/16xxx UARTs.
 *
 * - both memory and I/O address spaces can be directly accessed by host system (used in Hikaru)
 */

/*
 * Differences from MAME:
 * C interface with a single chip. It is used only by the Hikaru, whose CPUs
 * access directly its memory and ports, so the Maple interface is left out
 * and its registers are plain storage. The NAOMI uses the high level
 * emulation of mie.c, that also provides here the JVS I/O boards. The Z80
 * is stopped when it gives its bus to the host. The JVS receive buffer is
 * discarded also when the UART FIFO is reset. The ports 09-0e, that MAME
 * does not have, drive the RS422 line of the card reader of Virtual-On.
 */

#include "driver.h"
#include "cpu/z80/z80.h"
#include "machine/mie.h"
#include "machine/miez80.h"

#define JVS_BUFFER 520 /* a frame of 255 bytes with all of them escaped */

static const struct miez80_interface* miez80_intf;
static UINT8* mie_ram_base; /* 7800-ffff */
static UINT8 maple_regs[0x40];
static UINT8 gpio_val[8];
static UINT8 gpio_dir;
static UINT8 irq_enable;
static UINT8 irq_pending;
static UINT8 maple_irqlevel;
static UINT8 jvs_control;
static UINT8 jvs_lcr;
static int jvs_addressed;
static int busrq;
static UINT8 jvs_send[JVS_BUFFER];
static UINT32 jvs_send_size;
static UINT8 jvs_recv[JVS_BUFFER];
static UINT32 jvs_recv_size;
static UINT32 jvs_recv_pos;
static UINT8 serial_data;
static UINT8 serial_reply[2];
static UINT8 serial_status;

static void recalc_irq(void)
{
	cpunum_set_input_line(miez80_intf->cpunum, 0, (irq_enable & irq_pending & 0x7f) ? ASSERT_LINE : CLEAR_LINE);
}

/**
 * The Z80 stops when it gives its bus. The program allows it with the bit 6
 * of the interrupt enable, also after the request.
 */
static void update_bus(void)
{
	cpunum_set_input_line(miez80_intf->cpunum, INPUT_LINE_HALT, miez80_busak_r() ? ASSERT_LINE : CLEAR_LINE);
}

static int irq_callback(int irqline)
{
	int level;

	for (level = 0; level < 7; ++level)
		if (irq_enable & irq_pending & (1 << level)) {
			irq_pending &= ~(1 << level);
			recalc_irq();
			return 0xf2 + 2 * level;
		}
	return 0xff;
}

static UINT8 gpio_r(int port)
{
	if (gpio_dir & (1 << port))
		return miez80_intf->port_read ? miez80_intf->port_read(port) : 0xff;
	return gpio_val[port];
}

static void gpio_w(int port, UINT8 data)
{
	gpio_val[port] = data;
	if (!(gpio_dir & (1 << port)) && miez80_intf->port_write)
		miez80_intf->port_write(port, data);
}

static void gpio_dir_w(UINT8 data)
{
	UINT8 enabled = gpio_dir & ~data;
	int i;

	gpio_dir = data;
	for (i = 0; i < 8; ++i)
		if (enabled & (1 << i))
			gpio_w(i, gpio_val[i]);
}

UINT8 miez80_port_output(int port)
{
	return (gpio_dir & (1 << port)) ? 0xff : gpio_val[port];
}

/**
 * Append a reply byte with the escape of the sync and mark codes.
 */
static void jvs_push(UINT8 data)
{
	if (data == 0xd0 || data == 0xe0) {
		jvs_recv[jvs_recv_size++] = 0xd0;
		--data;
	}
	jvs_recv[jvs_recv_size++] = data;
}

/**
 * The frame is complete when the program disables the RS-485 driver.
 */
static void jvs_commit(void)
{
	UINT8 frame[JVS_BUFFER];
	UINT8 reply[512];
	unsigned size = 0, length, node, i;

	jvs_recv_size = jvs_recv_pos = 0;
	for (i = 0; i < jvs_send_size; ++i) {
		if (jvs_send[i] == 0xe0)
			size = 0;
		else if (jvs_send[i] == 0xd0) {
			if (++i < jvs_send_size)
				frame[size++] = jvs_send[i] + 1;
		} else
			frame[size++] = jvs_send[i];
	}
	jvs_send_size = 0;

	/* node, length with the checksum, commands, checksum */
	if (size < 4 || frame[1] + 2 > size)
		return;
	length = frame[1] - 1;
	if (frame[2] == 0xf0) {
		jvs_addressed = 0;
		return;
	}

	for (node = 1; node <= miez80_intf->boards; ++node)
		if (frame[0] == 0xff || frame[0] == node) {
			unsigned count = mie_jvs_message(node, frame + 2, length, reply);
			if (!count)
				continue;
			if (frame[2] == 0xf1 && node == miez80_intf->boards)
				jvs_addressed = 1;
			jvs_recv[jvs_recv_size++] = reply[0];
			for (i = 1; i < count; ++i)
				jvs_push(reply[i]);
			break;
		}
}

#define SERIAL_READY 0x08 /* the reply of a send or of a request is available */
#define SERIAL_LOOP_READY 0x04 /* the reply of a loopback is available */

/**
 * Control of the RS422 line. The program puts a byte in the port 0a, starts
 * an operation with the port 09, waits for the status in the port 0d, and
 * takes the reply from the ports 0b and 0c. The bits 0 and 1 of the status
 * tell that the operation is running, but here it ends at once.
 */
static void serial_control_w(UINT8 data)
{
	const struct mie_rs422_pipe* pipe = mie_get_rs422();
	UINT8 reply = serial_data;

	serial_status = SERIAL_READY;
	switch (data) {
	case 0x01 : /* send the byte, that comes back as reply */
		if (pipe)
			pipe->write(serial_data);
		break;
	case 0x80 : /* request to the adapter */
	case 0x81 :
		if (serial_data == 0x80) /* the bit 6 tells that a byte was received */
			reply = pipe && pipe->available() ? 0x40 : 0;
		else
			reply = pipe && pipe->available() ? pipe->read() : 0;
		break;
	case 0x55 : /* loopback */
		serial_status = SERIAL_LOOP_READY;
		break;
	default :
		serial_status = 0;
		return;
	}
	serial_reply[0] = data;
	serial_reply[1] = reply;
}

static READ8_HANDLER(port_r)
{
	offset &= 0xff;
	if (offset < 8)
		return gpio_r(offset);
	switch (offset) {
	case 0x08 : return gpio_dir;
	case 0x0b : return serial_reply[0];
	case 0x0c :
		serial_status = 0;
		return serial_reply[1];
	case 0x0d : return serial_status;
	case 0x0f : return 0; /* the ADC, not connected */
	case 0x10 :
		if ((jvs_lcr & 0x80) || jvs_recv_pos >= jvs_recv_size)
			return 0;
		return jvs_recv[jvs_recv_pos++];
	case 0x15 :
		/* 01 = ready for reading, 20 = ready for writing, 40 = sending done */
		return 0x60 | (jvs_recv_pos < jvs_recv_size);
	case 0x25 : return 0x60;
	case 0x30 : return irq_enable;
	case 0x50 : return maple_irqlevel;
	case 0x70 : return irq_pending;
	case 0x91 : return 0x8c | (jvs_addressed ? 2 : 0) | (miez80_intf->boards ? 0 : 1);
	}
	logerror("MIE: unknown port %02x read, pc=%04x\n", offset, activecpu_get_pc());
	return 0xff;
}

static WRITE8_HANDLER(port_w)
{
	offset &= 0xff;
	if (offset < 8) {
		gpio_w(offset, data);
		return;
	}
	switch (offset) {
	case 0x08 :
		gpio_dir_w(data);
		break;
	case 0x09 :
		serial_control_w(data);
		break;
	case 0x0a :
		serial_data = data;
		break;
	case 0x0d :
	case 0x0e :
		serial_status = 0;
		break;
	case 0x10 :
		if (!(jvs_lcr & 0x80) && jvs_send_size < JVS_BUFFER)
			jvs_send[jvs_send_size++] = data;
		break;
	case 0x12 :
		if (data & 2)
			jvs_recv_size = jvs_recv_pos = 0;
		break;
	case 0x13 :
		jvs_lcr = data;
		break;
	case 0x30 :
		irq_enable = data;
		recalc_irq();
		update_bus();
		break;
	case 0x50 :
		maple_irqlevel = data;
		break;
	case 0x70 :
		irq_pending = data;
		recalc_irq();
		break;
	case 0x90 :
		if ((jvs_control & 1) && !(data & 1))
			jvs_commit();
		jvs_control = data;
		break;
	default :
		logerror("MIE: unknown port %02x = %02x, pc=%04x\n", offset, data, activecpu_get_pc());
		break;
	}
}

static READ8_HANDLER(maple_r)
{
	offset &= 0x3f;
	return offset < 0x24 ? maple_regs[offset] : 0;
}

static WRITE8_HANDLER(maple_w)
{
	maple_regs[offset & 0x3f] = data;
}

static ADDRESS_MAP_START(miez80_map, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x07ff) AM_ROM
	AM_RANGE(0x7000, 0x77ff) AM_READWRITE(maple_r, maple_w)
	AM_RANGE(0x7800, 0xffff) AM_RAM AM_BASE(&mie_ram_base)
ADDRESS_MAP_END

static ADDRESS_MAP_START(miez80_port, ADDRESS_SPACE_IO, 8)
	ADDRESS_MAP_FLAGS(AMEF_ABITS(8))
	AM_RANGE(0x00, 0xff) AM_READWRITE(port_r, port_w)
ADDRESS_MAP_END

UINT8 miez80_host_port_r(offs_t offset)
{
	return port_r(offset);
}

void miez80_host_port_w(offs_t offset, UINT8 data)
{
	port_w(offset, data);
}

UINT8 miez80_host_mem_r(offs_t offset)
{
	offset &= 0xffff;
	if (offset >= 0x7800)
		return mie_ram_base[offset - 0x7800];
	if (offset >= 0x7000)
		return maple_r(offset - 0x7000);
	return offset < 0x800 ? memory_region(REGION_CPU1 + miez80_intf->cpunum)[offset] : 0xff;
}

void miez80_host_mem_w(offs_t offset, UINT8 data)
{
	offset &= 0xffff;
	if (offset >= 0x7800)
		mie_ram_base[offset - 0x7800] = data;
	else if (offset >= 0x7000)
		maple_w(offset - 0x7000, data);
}

int miez80_busak_r(void)
{
	return busrq && (irq_enable & 0x40);
}

void miez80_busrq_w(int state)
{
	busrq = state;
	update_bus();
}

void miez80_init(const struct miez80_interface* intf)
{
	UINT8* rom = memory_region(REGION_CPU1 + intf->cpunum);

	miez80_intf = intf;
	cpunum_set_irq_callback(intf->cpunum, irq_callback);

	/*
	 * Skip the RAM test, as MAME: after a reset the SH-4 does not wait
	 * for its end, and it writes the program while the test clears it.
	 */
	rom[0x144] = 0xc3;
	rom[0x145] = 0xd8;
	rom[0x146] = 0x01;
	rom[0x147] = 0x00;

	state_save_register_item_array("mie", 0, maple_regs);
	state_save_register_item_array("mie", 0, gpio_val);
	state_save_register_item("mie", 0, gpio_dir);
	state_save_register_item("mie", 0, irq_enable);
	state_save_register_item("mie", 0, irq_pending);
	state_save_register_item("mie", 0, maple_irqlevel);
	state_save_register_item("mie", 0, jvs_control);
	state_save_register_item("mie", 0, jvs_lcr);
	state_save_register_item("mie", 0, jvs_addressed);
	state_save_register_item("mie", 0, busrq);
	state_save_register_item_array("mie", 0, jvs_send);
	state_save_register_item("mie", 0, jvs_send_size);
	state_save_register_item_array("mie", 0, jvs_recv);
	state_save_register_item("mie", 0, jvs_recv_size);
	state_save_register_item("mie", 0, jvs_recv_pos);
	state_save_register_item("mie", 0, serial_data);
	state_save_register_item_array("mie", 0, serial_reply);
	state_save_register_item("mie", 0, serial_status);
}

void miez80_reset(void)
{
	memset(maple_regs, 0, sizeof(maple_regs));
	memset(gpio_val, 0, sizeof(gpio_val));
	gpio_dir = 0xff;
	irq_enable = 0;
	irq_pending = 0;
	maple_irqlevel = 0xff;
	jvs_control = 0;
	jvs_lcr = 0;
	jvs_addressed = 0;
	busrq = 0;
	jvs_send_size = 0;
	jvs_recv_size = jvs_recv_pos = 0;
	serial_data = 0;
	serial_reply[0] = serial_reply[1] = 0;
	serial_status = 0;
	mie_reset();
}

MACHINE_DRIVER_START(miez80)
	MDRV_CPU_ADD_TAG("mie", Z80, 16000000)
	MDRV_CPU_PROGRAM_MAP(miez80_map, 0)
	MDRV_CPU_IO_MAP(miez80_port, 0)
MACHINE_DRIVER_END

