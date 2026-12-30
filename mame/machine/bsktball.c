// license:BSD-3-Clause
// copyright-holders:Mike Balfour
/*
 * Atari Basketball hardware
 */

#include "driver.h"
#include "bsktball.h"

static int LD1 = 0;
static int LD2 = 0;
static unsigned int NMION = 0;

/* state of the functions */
static int bsktball_interrupt_i256V = 0;
static int bsktball_in0_DR0 = 0;
static int bsktball_in0_DR1 = 0;
static int bsktball_in0_DR2 = 0;
static int bsktball_in0_DR3 = 0;
static int last_p1_horiz = 0;
static int last_p1_vert = 0;
static int last_p2_horiz = 0;
static int last_p2_vert = 0;

WRITE8_HANDLER(bsktball_nmion_w)
{
	NMION = offset & 0x01;
}

/**
 * NMI every 32V, IRQ every VBLANK
 */
INTERRUPT_GEN(bsktball_interrupt)
{
	/* We mod by 8 because we're interrupting 8x per frame, 1 per 32V */
	bsktball_interrupt_i256V = (bsktball_interrupt_i256V + 1) % 8;

	if (bsktball_interrupt_i256V == 0)
		cpunum_set_input_line(0, 0, HOLD_LINE);
	else if (NMION)
		cpunum_set_input_line(0, INPUT_LINE_NMI, PULSE_LINE);
}

WRITE8_HANDLER(bsktball_ld1_w)
{
	LD1 = (offset & 0x01);
}

WRITE8_HANDLER(bsktball_ld2_w)
{
	LD2 = (offset & 0x01);
}

READ8_HANDLER(bsktball_in0_r)
{
	int p1_horiz;
	int p1_vert;
	int p2_horiz;
	int p2_vert;
	int temp;

	p1_horiz = input_port_0_r(offset);
	p1_vert = input_port_1_r(offset);
	p2_horiz = input_port_2_r(offset);
	p2_vert = input_port_3_r(offset);

	/* Set direction bits */

	/* P1 H DIR */
	if (p1_horiz > last_p1_horiz) {
		if ((p1_horiz - last_p1_horiz) > 128) bsktball_in0_DR2 = 0x40;
		else bsktball_in0_DR2 = 0;
	} else if (p1_horiz < last_p1_horiz) {
		if ((last_p1_horiz - p1_horiz) > 128) bsktball_in0_DR2 = 0;
		else bsktball_in0_DR2 = 0x40;
	}

	/* P1 V DIR */
	if (p1_vert > last_p1_vert) {
		if ((p1_vert - last_p1_vert) > 128) bsktball_in0_DR3 = 0;
		else bsktball_in0_DR3 = 0x80;
	} else if (p1_vert < last_p1_vert) {
		if ((last_p1_vert - p1_vert) > 128) bsktball_in0_DR3 = 0x80;
		else bsktball_in0_DR3 = 0;
	}

	/* P2 H DIR */
	if (p2_horiz > last_p2_horiz) {
		if ((p2_horiz - last_p2_horiz) > 128) bsktball_in0_DR0 = 0x10;
		else bsktball_in0_DR0 = 0;
	} else if (p2_horiz < last_p2_horiz) {
		if ((last_p2_horiz - p2_horiz) > 128) bsktball_in0_DR0 = 0;
		else bsktball_in0_DR0 = 0x10;
	}

	/* P2 V DIR */
	if (p2_vert > last_p2_vert) {
		if ((p2_vert - last_p2_vert) > 128) bsktball_in0_DR1 = 0;
		else bsktball_in0_DR1 = 0x20;
	} else if (p2_vert < last_p2_vert) {
		if ((last_p2_vert - p2_vert) > 128) bsktball_in0_DR1 = 0x20;
		else bsktball_in0_DR1 = 0;
	}

	last_p1_horiz = p1_horiz;
	last_p1_vert = p1_vert;
	last_p2_horiz = p2_horiz;
	last_p2_vert = p2_vert;

	/* D0-D3 = Plyr 1 Horiz, D4-D7 = Plyr 1 Vert */
	if ((LD1)&(LD2)) {
		return (p1_horiz & 0x0F) | ((p1_vert << 4) & 0xF0);
	}
	/* D0-D3 = Plyr 2 Horiz, D4-D7 = Plyr 2 Vert */
	else if (LD2) {
		return (p2_horiz & 0x0F) | ((p2_vert << 4) & 0xF0);
	} else {
		temp = input_port_4_r(offset) & 0x0F;
		/* Remap button 1 back to the Start button */
		/* NOTE:  This is an ADDED feature, not a part of the original hardware! */
		temp = (temp) & (temp >> 2);

		return temp | bsktball_in0_DR0 | bsktball_in0_DR1 | bsktball_in0_DR2 | bsktball_in0_DR3;
	}
}

WRITE8_HANDLER(bsktball_led1_w)
{
	set_led_status(0, offset & 0x01);
}

WRITE8_HANDLER(bsktball_led2_w)
{
	set_led_status(1, offset & 0x01);
}

/**
 * Register the state of the machine
 */
void bsktball_machine_state_save_register(void)
{
	state_save_register_global(LD1);
	state_save_register_global(LD2);
	state_save_register_global(NMION);
	state_save_register_global(bsktball_interrupt_i256V);
	state_save_register_global(bsktball_in0_DR0);
	state_save_register_global(bsktball_in0_DR1);
	state_save_register_global(bsktball_in0_DR2);
	state_save_register_global(bsktball_in0_DR3);
	state_save_register_global(last_p1_horiz);
	state_save_register_global(last_p1_vert);
	state_save_register_global(last_p2_horiz);
	state_save_register_global(last_p2_vert);
}

