// license:LGPL-2.1+
// copyright-holders:Angelo Salese
#ifndef DC_G2IF_H
#define DC_G2IF_H

enum {
	G2_DMA_DONE,
	G2_DMA_ILLEGAL_ADDRESS,
	G2_DMA_OVERFLOW
};

void dc_g2_start(void (*irq)(unsigned channel, unsigned event));
void dc_g2_reset(void);
void dc_g2_trigger(int pending);
READ64_HANDLER(dc_g2_r);
WRITE64_HANDLER(dc_g2_w);

#endif

