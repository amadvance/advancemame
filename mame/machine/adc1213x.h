// license:BSD-3-Clause
// copyright-holders:smf
/*
 * National Semiconductor ADC12130 / ADC12132 / ADC12138
 *
 * Self-calibrating 12-bit Plus Sign Serial I/O A/D Converters with MUX
 * and Sample/Hold
 */

#ifndef __ADC1213X_H
#define __ADC1213X_H

#define MAX_ADC1213X_CHIPS 2

/* the callback returns the voltage of the input, from 0 to 1 */
void adc1213x_init(int chip, double (*input_callback)(int input));
void adc1213x_reset(int chip);
void adc1213x_di_w(int chip, int state);
void adc1213x_cs_w(int chip, int state);
void adc1213x_sclk_w(int chip, int state);
void adc1213x_conv_w(int chip, int state);
int adc1213x_do_r(int chip);
int adc1213x_eoc_r(int chip);

#endif

