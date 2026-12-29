// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria
ADDRESS_MAP_EXTERN(timeplt_sound_readmem);
ADDRESS_MAP_EXTERN(timeplt_sound_writemem);
ADDRESS_MAP_EXTERN(locomotn_sound_readmem);
ADDRESS_MAP_EXTERN(locomotn_sound_writemem);
extern struct AY8910interface timeplt_ay8910_interface;
SOUND_START(timeplt);
WRITE8_HANDLER(timeplt_sh_irqtrigger_w);

extern struct AY8910interface chkun_ay8910_interface;
extern struct CustomSound_interface chkun_voice_interface;
ADDRESS_MAP_EXTERN(peni_sound_map);

