// license:LGPL-2.1+
// copyright-holders:Olivier Galibert, Angelo Salese, David Haywood, Tomasz Slanina
extern UINT16* cop_mcu_ram;

READ16_HANDLER(denjinmk_mcu_r);
WRITE16_HANDLER(denjinmk_mcu_w);

void seicop_state_save_register(void);

