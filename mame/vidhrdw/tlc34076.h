// license:BSD-3-Clause
// copyright-holders:Philip Bennett
/*
 * Basic implementation of the TLC34076 palette chip and similar
 * compatible chips.
 */

void tlc34076_reset(int dacwidth);

READ8_HANDLER(tlc34076_r);
WRITE8_HANDLER(tlc34076_w);

READ16_HANDLER(tlc34076_lsb_r);
WRITE16_HANDLER(tlc34076_lsb_w);
READ16_HANDLER(tlc34076_msb_r);
WRITE16_HANDLER(tlc34076_msb_w);

void tlc34076_state_save_register(void);

