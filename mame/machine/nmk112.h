// license:BSD-3-Clause
// copyright-holders:Alex W. Jackson
#ifndef NMK112_H
#define NMK112_H

void NMK112_set_paged_table(int chip, int value);

WRITE8_HANDLER(NMK112_okibank_w);
WRITE16_HANDLER(NMK112_okibank_lsb_w);

void NMK112_state_save_register(void);

#endif

