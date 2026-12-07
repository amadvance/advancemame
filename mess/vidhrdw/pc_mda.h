// license:BSD-3-Clause
// copyright-holders:Wilbert Pol, Miodrag Milanovic
#include "vidhrdw/pc_video.h"


void pc_mda_init_video(void);
void pc_mda_europc_init(void);

void pc_mda_timer(void);

VIDEO_START ( pc_mda );
pc_video_update_proc pc_mda_choosevideomode(int *width, int *height, struct crtc6845 *crtc);

WRITE8_HANDLER ( pc_MDA_w );
 READ8_HANDLER ( pc_MDA_r );

extern unsigned char mda_palette[4][3];
extern gfx_layout pc_mda_charlayout;
extern gfx_layout pc_mda_gfxlayout_1bpp;
extern gfx_decode pc_mda_gfxdecodeinfo[];
extern unsigned short mda_colortable[256*2+1*2];

PALETTE_INIT( pc_mda );

/* internal use */
void pc_mda_cursor(struct crtc6845_cursor *cursor);
