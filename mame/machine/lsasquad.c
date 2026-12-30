// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
#include "driver.h"
#include "cpu/z80/z80.h"

static int sound_nmi_enable, pending_nmi, sound_pending, sound_cmd, sound_result;

static void nmi_callback(int param)
{
	if (sound_nmi_enable) cpunum_set_input_line(1, INPUT_LINE_NMI, PULSE_LINE);
	else pending_nmi = 1;
}

WRITE8_HANDLER(lsasquad_sh_nmi_disable_w)
{
	sound_nmi_enable = 0;
}

WRITE8_HANDLER(lsasquad_sh_nmi_enable_w)
{
	sound_nmi_enable = 1;
	if (pending_nmi) {
		cpunum_set_input_line(1, INPUT_LINE_NMI, PULSE_LINE);
		pending_nmi = 0;
	}
}

WRITE8_HANDLER(lsasquad_sound_command_w)
{
	sound_pending |= 0x01;
	sound_cmd = data;
	timer_set(TIME_NOW, data, nmi_callback);
}

READ8_HANDLER(lsasquad_sh_sound_command_r)
{
	sound_pending &= ~0x01;
	return sound_cmd;
}

WRITE8_HANDLER(lsasquad_sh_result_w)
{
	sound_pending |= 0x02;
	sound_result = data;
}

READ8_HANDLER(lsasquad_sound_result_r)
{
	sound_pending &= ~0x02;
	return sound_result;
}

READ8_HANDLER(lsasquad_sound_status_r)
{
	/* bit 0: message pending for sound cpu */
	/* bit 1: message pending for main cpu */
	return sound_pending;
}

READ8_HANDLER(daikaiju_sh_sound_command_r)
{
	sound_pending &= ~0x01;
	sound_pending |= 0x02;
	return sound_cmd;
}

READ8_HANDLER(daikaiju_sound_status_r)
{
	/* bit 0: message pending for sound cpu */
	/* bit 1: message pending for main cpu */
	return sound_pending ^ 3;
}

/*
 * LSA Squad 68705 protection interface
 *
 * The following is ENTIRELY GUESSWORK!!!
 */

static unsigned char from_main, from_mcu;
static int mcu_sent = 0, main_sent = 0;

static unsigned char portA_in, portA_out, ddrA;

READ8_HANDLER(lsasquad_68705_portA_r)
{
	return (portA_out & ddrA) | (portA_in & ~ddrA);
}

WRITE8_HANDLER(lsasquad_68705_portA_w)
{
	portA_out = data;
}

WRITE8_HANDLER(lsasquad_68705_ddrA_w)
{
	ddrA = data;
}

/*
 * Port B connections:
 *
 * all bits are logical 1 when read (+5V pullup)
 *
 * 1   W  when 1->0, enables latch which brings the command from main CPU (read from port A)
 * 2   W  when 0->1, copies port A to the latch for the main CPU
 */

static unsigned char portB_in, portB_out, ddrB;

READ8_HANDLER(lsasquad_68705_portB_r)
{
	return (portB_out & ddrB) | (portB_in & ~ddrB);
}

WRITE8_HANDLER(lsasquad_68705_portB_w)
{

	if ((ddrB & 0x02) && (~data & 0x02) && (portB_out & 0x02)) {
		portA_in = from_main;
		if (main_sent) cpunum_set_input_line(2, 0, CLEAR_LINE);
		main_sent = 0;
	}
	if ((ddrB & 0x04) && (data & 0x04) && (~portB_out & 0x04)) {
		from_mcu = portA_out;
		mcu_sent = 1;
	}

	portB_out = data;
}

WRITE8_HANDLER(lsasquad_68705_ddrB_w)
{
	ddrB = data;
}

WRITE8_HANDLER(lsasquad_mcu_w)
{
	from_main = data;
	main_sent = 1;
	cpunum_set_input_line(2, 0, ASSERT_LINE);
}

READ8_HANDLER(lsasquad_mcu_r)
{
	mcu_sent = 0;
	return from_mcu;
}

READ8_HANDLER(lsasquad_mcu_status_r)
{
	int res = input_port_3_r(0);

	/* bit 0 = when 1, mcu is ready to receive data from main cpu */
	/* bit 1 = when 0, mcu has sent data to the main cpu */
	if (!main_sent) res |= 0x01;
	if (!mcu_sent) res |= 0x02;

	return res;
}

READ8_HANDLER(daikaiju_mcu_status_r)
{
	int res = input_port_3_r(0);

	/* bit 0 = when 1, mcu is ready to receive data from main cpu */
	/* bit 1 = when 0, mcu has sent data to the main cpu */

	if (!main_sent)
		res |= 0x01;
	if (!mcu_sent)
		res |= 0x02;

	res |= ((sound_pending & 0x02) ^ 2) << 3; /* inverted flag */
	sound_pending &= ~0x02;
	return res;
}

/**
 * Register the state of the machine
 */
void lsasquad_machine_state_save_register(void)
{
	state_save_register_global(sound_nmi_enable);
	state_save_register_global(pending_nmi);
	state_save_register_global(sound_pending);
	state_save_register_global(sound_cmd);
	state_save_register_global(sound_result);
	state_save_register_global(from_main);
	state_save_register_global(from_mcu);
	state_save_register_global(mcu_sent);
	state_save_register_global(main_sent);
	state_save_register_global(portA_in);
	state_save_register_global(portA_out);
	state_save_register_global(ddrA);
	state_save_register_global(portB_out);
	state_save_register_global(ddrB);
	timer_register_callback(nmi_callback);
}

