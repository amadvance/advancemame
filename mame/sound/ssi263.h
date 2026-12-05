// license:BSD-3-Clause
// copyright-holders:Ryan Holtz, Olivier Galibert
#ifndef SSI263_H
#define SSI263_H

#include "sound/custom.h"

struct ssi263_interface
{
	void (*request)(int state);
};

void *ssi263_start(int clock, const struct CustomSound_interface *config);
void ssi263_reset(void);
READ8_HANDLER( ssi263_r );
WRITE8_HANDLER( ssi263_w );

#endif
