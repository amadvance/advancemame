// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/**
 * Yamaha YGV625 "PVDC6R" sprite processor / CRTC
 */

#ifndef YGV625_H
#define YGV625_H

int ygv625_start(int cg_region);
void ygv625_reset(void);
READ16_HANDLER(ygv625_r);
WRITE16_HANDLER(ygv625_w);
void ygv625_update(mame_bitmap* bitmap, const rectangle* cliprect);

#endif

