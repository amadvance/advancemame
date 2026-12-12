// license:BSD-3-Clause
// copyright-holders:ElSemi, kingshriek, Deunan Knute, R. Belmont
#ifndef AICA_H
#define AICA_H

struct aica_interface {
	void (*irq_callback)(int state);
	void (*main_irq_callback)(int state);
};

void aica_set_ram(void* ram, UINT32 size);
READ16_HANDLER(aica_r);
WRITE16_HANDLER(aica_w);

#endif

