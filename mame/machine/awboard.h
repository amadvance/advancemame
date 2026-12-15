// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andreas Naive, Andrea Mazzoleni
#ifndef AWBOARD_H
#define AWBOARD_H

void aw_board_init(const UINT8* rom, UINT32 size, UINT8 key);
void aw_board_reset(void);
READ64_HANDLER(aw_board_r);
WRITE64_HANDLER(aw_board_w);

#endif

