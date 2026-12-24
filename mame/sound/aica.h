// license:BSD-3-Clause
// copyright-holders:ElSemi, kingshriek, Deunan Knute, R. Belmont
#ifndef AICA_H
#define AICA_H

struct aica_interface {
	void (*irq_callback)(int state);
	void (*main_irq_callback)(int state);
	int external; /* with the two external inputs, see aica_connect() */
};

void aica_set_ram(int which, void* ram, UINT32 size);
READ16_HANDLER(aica_r);
WRITE16_HANDLER(aica_w);
READ16_HANDLER(aica_1_r);
WRITE16_HANDLER(aica_1_w);
/* connects the outputs of a chip to the external inputs of another */
void aica_connect(int which, int source);

/* MIDI port: bytes sent by the sound program, and bytes received from outside */
void aica_set_midi_output(void (*output)(UINT8 data));
void aica_midi_in(UINT8 data);

#endif

