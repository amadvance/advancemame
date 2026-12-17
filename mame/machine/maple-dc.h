// license:BSD-3-Clause
// copyright-holders:Olivier Galibert
#ifndef MAPLE_DC_H
#define MAPLE_DC_H

/* Return -1 for an absent controller or input field. */
void maple_start(int (*input)(unsigned port, unsigned field), void (*irq)(void));
void maple_reset(void);
void maple_hw_trigger(void);
/*
 * With aim set, the ports 2 and 3 have light guns. It latches the position of
 * the gun on the video hardware and returns the seconds needed to do it.
 */
void maple_set_lightguns(double (*aim)(unsigned port));

/* connects two mice, or trackballs, to the maple ports 2 and 3, */
/* the callback returns the movement from the previous call */
void maple_set_mice(void (*move)(unsigned port, int* x, int* y));
/* connects a device that replies to the whole frames of a port, at most */
/* MAPLE_REPLY_WORDS words, it returns the reply words, 0 for no reply */
#define MAPLE_REPLY_WORDS 512
void maple_set_device(unsigned port, unsigned (*device)(const UINT32* request, unsigned words, UINT32* reply));
READ64_HANDLER(maple_r);
WRITE64_HANDLER(maple_w);

#endif

