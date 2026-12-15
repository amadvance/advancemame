// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andrea Mazzoleni
#ifndef NAOMIG1_H
#define NAOMIG1_H

/*
 * G1 bus DMA, used by the cartridge boards
 */

struct naomi_g1_board {
	/* Return the data at the current DMA position and set the bytes available, 0 at the end. */
	const UINT8*(*dma_get)(UINT32* limit);
	/* Move the DMA position after the bytes transferred. */
	void (*dma_advance)(UINT32 size);
	/* Nanoseconds to transfer a byte. */
	double byte_time;
};

void naomi_g1_init(const struct naomi_g1_board* board);
void naomi_g1_reset(void);
READ64_HANDLER(naomi_g1_r);
WRITE64_HANDLER(naomi_g1_w);

#endif

