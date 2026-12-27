// license:BSD-3-Clause
// copyright-holders:smf
/*
 * National Semiconductor ADC12130 / ADC12132 / ADC12138
 *
 * Self-calibrating 12-bit Plus Sign Serial I/O A/D Converters with MUX
 * and Sample/Hold
 *
 * TODO:
 * - Only ADC12138 currently supported
 */

#include "driver.h"
#include "machine/adc1213x.h"

struct adc1213x_chip {
	double (*input_callback)(int input);
	int cycle;
	int data_out;
	int data_in;
	int data_out_sign;
	int input_shift_reg;
	int output_shift_reg;
	int end_conv;
};

static struct adc1213x_chip adc1213x[MAX_ADC1213X_CHIPS];

void adc1213x_init(int chip, double (*input_callback)(int input))
{
	struct adc1213x_chip* c = &adc1213x[chip];

	memset(c, 0, sizeof(*c));
	c->input_callback = input_callback;
	c->data_out_sign = 1;

	state_save_register_item("adc1213x", chip, c->cycle);
	state_save_register_item("adc1213x", chip, c->data_out);
	state_save_register_item("adc1213x", chip, c->data_in);
	state_save_register_item("adc1213x", chip, c->data_out_sign);
	state_save_register_item("adc1213x", chip, c->input_shift_reg);
	state_save_register_item("adc1213x", chip, c->output_shift_reg);
	state_save_register_item("adc1213x", chip, c->end_conv);
}

void adc1213x_reset(int chip)
{
	adc1213x[chip].data_out_sign = 1;
}

void adc1213x_di_w(int chip, int state)
{
	adc1213x[chip].data_in = state & 1;
}

static void adc1213x_convert(struct adc1213x_chip* c, int channel, int bits16, int lsbfirst)
{
	/* input selected by the low three bits of the command, the other ones are differential */
	static const int single_ended[8] = { 0, 2, 4, 6, 1, 3, 5, 7 };
	int bits;
	int input_value;
	int i;

	if (bits16)
		fatalerror("ADC1213X: 16-bit mode not supported");
	if (lsbfirst)
		fatalerror("ADC1213X: LSB first not supported");
	if (!(channel & 8))
		fatalerror("ADC1213X: unsupported channel %02X", channel);

	input_value = c->input_callback(single_ended[channel & 7]) * 2047.0;

	bits = 12;

	/* sign-extend if needed */
	if (c->data_out_sign) {
		input_value = input_value | ((input_value & 0x800) << 1);
		++bits;
	}

	c->output_shift_reg = 0;
	for (i = 0; i < bits; ++i)
		if (input_value & (1 << ((bits - 1) - i)))
			c->output_shift_reg |= 1 << i;

	c->data_out = c->output_shift_reg & 1;
	c->output_shift_reg >>= 1;
}

void adc1213x_cs_w(int chip, int state)
{
	struct adc1213x_chip* c = &adc1213x[chip];

	if (!state)
		return;

	if (c->cycle >= 8) {
		int mode = c->input_shift_reg >> (c->cycle - 8);

		switch (mode & 0xf) {
		case 0x0 : /* X X X X L L L L - 12 or 13 Bit MSB First conversion */
			adc1213x_convert(c, (mode >> 4) & 0xf, 0, 0);
			break;
		case 0x1 : /* X X X X L L L H - 16 or 17 Bit MSB First conversion */
			adc1213x_convert(c, (mode >> 4) & 0xf, 1, 0);
			break;
		case 0x4 : /* X X X X L H L L - 12 or 13 Bit LSB First conversion */
			adc1213x_convert(c, (mode >> 4) & 0xf, 0, 1);
			break;
		case 0x5 : /* X X X X L H L H - 16 or 17 Bit LSB First conversion */
			adc1213x_convert(c, (mode >> 4) & 0xf, 1, 1);
			break;
		default :
			switch (mode) {
			case 0x08 : /* L L L L H L L L - Auto cal */
			case 0x0e : /* L L L L H H H L - Acquisition time 6 CCLK cycles */
			case 0x0f : /* L L L L H H H H - User mode */
				break;
			case 0x8d : /* H L L L H H L H - Data out with sign */
				c->data_out_sign = 1;
				break;
			default :
				fatalerror("ADC1213X: unknown config mode %02X", mode);
			}
			break;
		}
	}

	c->cycle = 0;
	c->input_shift_reg = 0;
	c->end_conv = 0;
}

void adc1213x_sclk_w(int chip, int state)
{
	struct adc1213x_chip* c = &adc1213x[chip];

	if (!state)
		return;

	c->input_shift_reg = (c->input_shift_reg << 1) | c->data_in;

	c->data_out = c->output_shift_reg & 1;
	c->output_shift_reg >>= 1;

	++c->cycle;
}

void adc1213x_conv_w(int chip, int state)
{
	adc1213x[chip].end_conv = 1;
}

int adc1213x_do_r(int chip)
{
	return adc1213x[chip].data_out;
}

int adc1213x_eoc_r(int chip)
{
	return adc1213x[chip].end_conv;
}

