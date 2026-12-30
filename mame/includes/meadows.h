// license:GPL-2.0+
// copyright-holders:Juergen Buchmueller
/*
 * Meadows S2650 hardware
 */

void meadows_sh_start(void);
void meadows_sh_dac_w(int data);
void meadows_sh_update(void);
extern UINT8 meadows_0c00;
extern UINT8 meadows_0c01;
extern UINT8 meadows_0c02;
extern UINT8 meadows_0c03;

VIDEO_START(meadows);
VIDEO_UPDATE(meadows);
WRITE8_HANDLER(meadows_videoram_w);
WRITE8_HANDLER(meadows_spriteram_w);

void meadows_sound_state_save_register(void);

