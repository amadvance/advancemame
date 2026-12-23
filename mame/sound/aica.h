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

/* MIDI port: bytes sent by the sound program, and bytes received from outside */
void aica_set_midi_output(void (*output)(UINT8 data));
void aica_midi_in(UINT8 data);

#endif

