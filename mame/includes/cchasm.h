// license:BSD-3-Clause
// copyright-holders:Mathis Rosenhauer
/*
 * Cinematronics Cosmic Chasm hardware
 */

#include "sound/custom.h"

READ16_HANDLER(cchasm_6840_r);
WRITE16_HANDLER(cchasm_6840_w);

WRITE16_HANDLER(cchasm_led_w);

READ8_HANDLER(cchasm_snd_io_r);
WRITE8_HANDLER(cchasm_snd_io_w);

WRITE16_HANDLER(cchasm_io_w);
READ16_HANDLER(cchasm_io_r);

void* cchasm_sh_start(int clock, const struct CustomSound_interface* config);

extern UINT16* cchasm_ram;

WRITE16_HANDLER(cchasm_refresh_control_w);
VIDEO_START(cchasm);

void cchasm_sound_state_save_register(void);

void cchasm_machine_state_save_register(void);

