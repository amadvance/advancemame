// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andreas Naive
#ifndef AWBOARD_H
#define AWBOARD_H

void aw_board_init(const UINT8* rom, UINT32 size, UINT8 key, void (*irq)(void));
void aw_board_reset(void);
READ64_HANDLER(aw_board_r);
WRITE64_HANDLER(aw_board_w);
READ64_HANDLER(aw_g1_r);
WRITE64_HANDLER(aw_g1_w);

#endif

