// license:GPL-2.0+
// copyright-holders:Peter Trauner
#include "driver.h"

#include "includes/comquest.h"

static struct {
	UINT8 data[128][8];
	void* timer;
	int line;
	int dma_activ;
	int state;
	int count;
} comquest_video = { { { 0 } } };

VIDEO_START(comquest)
{
	(void)comquest_video;
	return 0;
}

VIDEO_UPDATE(comquest)
{
	int x, y, j;

	for (y = 0; y < 128; y++) {
		for (x = 0, j = 0; j < 8; j++, x += 8 * 4) {
		}
	}
}

