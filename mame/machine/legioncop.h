// license:LGPL-2.1+
// copyright-holders:Olivier Galibert, Angelo Salese, David Haywood, Tomasz Slanina
#ifndef LEGIONCOP_H
#define LEGIONCOP_H

READ16_HANDLER(legioncop_r);
WRITE16_HANDLER(legioncop_w);
void legioncop_reset(void);
void legioncop_state_save_register(void);

#endif

