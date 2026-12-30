// license:BSD-3-Clause
// copyright-holders:Angelo Salese
/**
 * 3DO Amy (Brooktree Bt9103) digital color encoder.
 */
/*
 * Differences from MAME:
 * Render native pixels directly to the legacy 32-bit bitmap, without four
 * copies of each pixel for the raw video clock counter.
 */
#include "includes/3do.h"

static mame_bitmap* output;
static struct { u8 r, g, b; } clut[64];
static u16 clut_mask;
static bool dac_enabled;

void amy_start(void)
{
	output = auto_bitmap_alloc_depth(320, THREE_DO_LINES, 32);
	for (int i = 0; i < 32; ++i) {
		u8 v = pal5bit(i);
		clut[32 + i].r = clut[32 + i].g = clut[32 + i].b = v;
	}
}

void amy_reset(void)
{
	dac_enabled = false;
	clut_mask = 0;
	fillbitmap(output, 0, 0);
}

void amy_clut_write(u32 data)
{
	u8 reg = data >> 24;
	if (!BIT(reg, 7)) {
		u8 which = reg & 31;
		switch (reg & 0x60) {
		case 0 : clut[which].r = data >> 16; clut[which].g = data >> 8; clut[which].b = data; break;
		case 0x20 : clut[which].b = data; break;
		case 0x40 : clut[which].g = data >> 8; break;
		case 0x60 : clut[which].r = data >> 16; break;
		}
	} else if (reg == 0xc0 || reg == 0xc2)
		clut_mask = BIT(data, 25) << 15;
}

void amy_pixel_xfer(int x, int y, u16 dot)
{
	if ((unsigned)y >= THREE_DO_LINES)
		return;
	unsigned select = (dot & clut_mask) >> 10;
	u32 pixel = (clut[select | ((dot >> 10) & 31)].r << 16) | (clut[select | ((dot >> 5) & 31)].g << 8) | clut[select | (dot & 31)].b;
	((u32*)output->line[y])[x] = pixel;
}

void amy_blank_line(int y)
{
	if ((unsigned)y < THREE_DO_LINES)
		memset(output->line[y], 0, 320 * sizeof(u32));
}

void amy_dac_enable(bool enabled) { dac_enabled = enabled; }

VIDEO_UPDATE(three_do)
{
	if (dac_enabled)
		copybitmap(bitmap, output, 0, 0, 0, 0, cliprect, TRANSPARENCY_NONE, 0);
	else
		fillbitmap(bitmap, 0, cliprect);
}

/**
 * Register the state of the video hardware
 */
void m3do_amy_video_state_save_register(void)
{
	state_save_register_global(clut_mask);
	state_save_register_memory("3do_amy", 0, "clut", clut, 1, sizeof(clut));
	state_save_register_bitmap("3do_amy", 0, "output", output);
	state_save_register_memory("3do_amy", 0, "dac_enabled", &dac_enabled, sizeof(dac_enabled), 1);
}

