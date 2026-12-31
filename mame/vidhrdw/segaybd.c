// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Sega Y-board hardware
 */

/*
 * Differences from MAME:
 * - The gear of Power Drift is drawn on the screen,
 *   because MAME shows it with layout artwork that is not available here.
 */

#include "driver.h"
#include "segaic16.h"
#include "includes/system16.h"

static mame_bitmap* yboard_bitmap;

VIDEO_START(yboard)
{
	/* compute palette info */
	segaic16_palette_init(0x2000);

	/* allocate a bitmap for the yboard layer */
	yboard_bitmap = auto_bitmap_alloc_depth(512, 512, 16);

	/* the pixels not covered by the sprites keep the ones of the previous frames */
	state_save_register_global_bitmap(yboard_bitmap);

	/* initialize the sprites */
	if (segaic16_sprites_init(0, SEGAIC16_SPRITES_YBOARD_16B, 0x800, 0))
		return 1;
	if (segaic16_sprites_init(1, SEGAIC16_SPRITES_YBOARD, 0x1000, 0))
		return 1;

	/* initialize the rotation layer */
	if (segaic16_rotate_init(0, SEGAIC16_ROTATE_YBOARD, 0x000))
		return 1;

	return 0;
}

VIDEO_UPDATE(yboard)
{
	rectangle yboard_clip;

	/* if no drawing is happening, fill with black and get out */
	if (!segaic16_display_enable) {
		fillbitmap(bitmap, get_black_pen(), cliprect);
		return;
	}

	/* draw the yboard sprites */
	yboard_clip.min_x = yboard_clip.min_y = 0;
	yboard_clip.max_x = yboard_clip.max_y = 511;
	segaic16_sprites_draw(1, yboard_bitmap, &yboard_clip);

	/* apply rotation */
	segaic16_rotate_draw(0, bitmap, cliprect, yboard_bitmap);

	/* draw the 16B sprites */
	segaic16_sprites_draw(0, bitmap, cliprect);
}

VIDEO_UPDATE(pdrift)
{
	video_update_yboard(screen, bitmap, cliprect);

	if (segaic16_display_enable) {
		/* at the right of the speed, the bottom right corner shows the position */
		draw_gear_indicator_at(bitmap, cliprect, 240, 9, readinputportbytag("GENERAL") & 0x20, get_red_pen(), get_green_pen());
	}
}

