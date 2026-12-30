// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
/*
 * Sega Hikaru 2D chip, 315-6087 "Eurasia"
 *
 * It shows the picture of the 3D chips together with two bitmap layers, kept
 * in 8 MB of its own memory with lines of 4096 bytes. It also has a blitter,
 * the raster position and the interrupts of the screen.
 *
 * registers:
 *  000004 enable, written before each command list
 *  000008 interrupt causes 0-3, one for register, cleared writing 1:
 *  000014   0, 1 - vertical blanking, 2 - 3D picture done, 3
 *  000018 the four causes together, in the bits 0-3
 *  00001c raster position, the line is in the bits 11-21
 *  000024 bit 0, busy with the 3D picture or with the blitter
 *  000080 screen timings: -0000d3
 *         000080 dots of a line, 000084 lines, 00008c last and first shown line
 *  000180 two units with the same layout, and only the first one is known to
 *  000200   be shown. The offsets below are inside the unit:
 *         00-0c areas of the 3D picture
 *         10-1c layers 1 and 2, with two registers each for the first and
 *               the last corner: bits 0-8 are x in units of 4 pixels, and
 *               bits 9-19 are y
 *         30    format, bit 1 for the layer 1 and bit 2 for the layer 2:
 *               0 - ABGR1555, 1 - A2BGR10
 *         34    enable, bits 0-1
 *         38    layer over the 3D picture instead of behind it, bits 0-1
 *         3c    alpha bit used, otherwise all the pixels are solid, bit 0 for
 *               the 3D picture and bits 1-2 for the layers
 *  040000 blitter source, bits 0-10 are x and bits 11-21 are y
 *  040004 blitter destination
 *  040008 blitter size, bits 0-15 are the width and bits 16-31 the height
 *  04000c blitter start, bit 0
 *
 * The pixels of 16 bits are swapped in each word of 32 bits.
 */

#include "driver.h"
#include "osdepend.h"
#include "timer.h"
#include "osdgl.h"
#include "includes/hikaru.h"
#include "vidhrdw/hikaru3d.h"

#define FBRAM_PITCH 4096
#define FBRAM_LINES 2048

#define EURASIA_CAUSE_VBLANK 1
#define EURASIA_CAUSE_PICTURE 2

#define EURASIA_CAUSES (0x08 / 4)
#define EURASIA_RASTER (0x1c / 4)
#define EURASIA_BUSY (0x24 / 4)
#define EURASIA_UNIT0 (0x180 / 4)

#define UNIT_LAYERS (0x10 / 4)
#define UNIT_FORMAT (0x30 / 4)
#define UNIT_ENABLE (0x34 / 4)
#define UNIT_ABOVE (0x38 / 4)
#define UNIT_ALPHA (0x3c / 4)
#define UNIT_REGS 16

UINT32* hikaru_fbram;

static UINT32 eurasia_regs[0x240 / 4];
static UINT32 blitter_regs[4];
static UINT32 shown_unit[UNIT_REGS]; /* of the frame on the screen */
static mame_timer* frame_timer;
static mame_timer* vblank_out_timer;
static UINT8 gp_res_line;
static UINT8 pci1_res_line;

static int gl_active;
static struct hikaru_mix mix;

/* the frame drawn by the asynchronous thread */
static struct {
	unsigned id;
	mame_bitmap* bitmap;
	int accurate; /* the software rendering is the accurate one */
	const struct hikaru_scene* scene;
	UINT32 ram[2][HIKARU_HEIGHT][HIKARU_WIDTH]; /* lines of the layers */
	UINT8 format[2]; /* bit 0 for the transparent pixels, bit 1 for A2BGR10 */
	UINT8 changed[2];
} job;

static UINT32 eurasia_causes(void)
{
	UINT32 status = 0;
	int i;

	for (i = 0; i < 4; ++i)
		status |= (eurasia_regs[EURASIA_CAUSES + i] & 1) << i;
	return status;
}

void hikaru_eurasia_irq_update(void)
{
	hikaru_antarctic_display_irq(eurasia_causes() != 0);
}

static void eurasia_reset(void)
{
	memset(eurasia_regs, 0, sizeof(eurasia_regs));
	memset(blitter_regs, 0, sizeof(blitter_regs));
	memset(shown_unit, 0, sizeof(shown_unit));
}

static void blitter_start(void)
{
	UINT16* ram = (UINT16*)hikaru_fbram;
	unsigned source_x = blitter_regs[0] & 0x7ff;
	unsigned source_y = (blitter_regs[0] >> 11) & 0x7ff;
	unsigned dest_x = blitter_regs[1] & 0x7ff;
	unsigned dest_y = (blitter_regs[1] >> 11) & 0x7ff;
	unsigned width = MIN(blitter_regs[2] & 0xffff, FBRAM_PITCH / 2);
	unsigned height = MIN(blitter_regs[2] >> 16, FBRAM_LINES);
	unsigned x, y;

	for (y = 0; y < height; ++y) {
		const UINT16* source = ram + ((source_y + y) % FBRAM_LINES) * (FBRAM_PITCH / 2);
		UINT16* dest = ram + ((dest_y + y) % FBRAM_LINES) * (FBRAM_PITCH / 2);
		for (x = 0; x < width; ++x)
			dest[((dest_x + x) & 0x7ff) ^ 1] = source[((source_x + x) & 0x7ff) ^ 1];
	}
}

/**
 * The line counter starts from the first shown line.
 */
static UINT32 raster_line(void)
{
	unsigned line = HIKARU_VISIBLE_HEIGHT + timer_timeelapsed(frame_timer) * HIKARU_LINES_PER_SECOND;
	return line % HIKARU_SCREEN_HEIGHT;
}

UINT32 hikaru_eurasia_r(UINT32 offset, UINT32 mem_mask)
{
	if (offset == 0x18)
		return eurasia_causes();
	if (offset == 0x1c)
		return eurasia_regs[EURASIA_RASTER] | (raster_line() << 11);
	if (offset < sizeof(eurasia_regs))
		return eurasia_regs[offset / 4];
	/* waited to be 0 before a new command list by the last games */
	if (offset != 0x8006c)
		logerror("eurasia: unknown read %06x, pc=%08x\n", offset, activecpu_get_pc());
	return 0;
}

void hikaru_eurasia_w(UINT32 offset, UINT32 data, UINT32 mem_mask)
{
	if (offset >= 0x40000 && offset < 0x40010) {
		COMBINE_DATA(&blitter_regs[(offset & 0xf) / 4]);
		if (offset == 0x4000c && (data & ~mem_mask & 1))
			blitter_start();
		return;
	}
	if (offset >= sizeof(eurasia_regs)) {
		logerror("eurasia: unknown write %06x = %08x, pc=%08x\n", offset, data, activecpu_get_pc());
		return;
	}
	switch (offset) {
	case 0x08 :
	case 0x0c :
	case 0x10 :
	case 0x14 :
		eurasia_regs[offset / 4] &= ~(data & ~mem_mask);
		hikaru_eurasia_irq_update();
		break;
	case 0x18 :
	case 0x1c :
		break;
	case 0x24 :
		/* some games write it before the start of the list, and then they don't wait for it */
		eurasia_regs[EURASIA_BUSY] = hikaru_antarctic_running() ? data & 1 : 0;
		break;
	default :
		COMBINE_DATA(&eurasia_regs[offset / 4]);
		break;
	}
}

void hikaru_eurasia_picture_done(void)
{
	eurasia_regs[EURASIA_BUSY] = 0;
	eurasia_regs[EURASIA_CAUSES + EURASIA_CAUSE_PICTURE] |= 1;
	hikaru_eurasia_irq_update();
}

/**
 * The interrupt is at the end of the vertical blanking, and there the
 * layers of the next frame are read.
 */
static void vblank_out(int param)
{
	if (gp_res_line || pci1_res_line)
		return;
	memcpy(shown_unit, eurasia_regs + EURASIA_UNIT0, sizeof(shown_unit));
	hikaru_scene_latch();
	eurasia_regs[EURASIA_CAUSES + EURASIA_CAUSE_VBLANK] |= 1;
	hikaru_eurasia_irq_update();
}

INTERRUPT_GEN(hikaru_vblank)
{
	timer_adjust(frame_timer, TIME_NEVER, 0, 0);
	timer_adjust(vblank_out_timer, TIME_IN_SEC((double)(HIKARU_SCREEN_HEIGHT - HIKARU_VISIBLE_HEIGHT) / HIKARU_LINES_PER_SECOND), 0, 0);
	/* the field, that the games use to alternate their two command lists */
	eurasia_regs[EURASIA_RASTER] ^= 0x01800000;
}

/**
 * The schematics call them GP_RES, for all the graphics chips, and PCI1_RES,
 * for the 2D chip only.
 */
void hikaru_video_reset_lines(int gp_res, int pci1_res)
{
	if (gp_res && !gp_res_line)
		hikaru_antarctic_reset();
	if ((gp_res && !gp_res_line) || (pci1_res && !pci1_res_line)) {
		eurasia_reset();
		hikaru_eurasia_irq_update();
	}
	gp_res_line = gp_res;
	pci1_res_line = pci1_res;
}

void hikaru_video_reset(void)
{
	gp_res_line = 0;
	pci1_res_line = 0;
	hikaru_antarctic_reset();
	eurasia_reset();
	hikaru_eurasia_irq_update();
}

VIDEO_START(hikaru)
{
	hikaru_fbram = auto_malloc(HIKARU_FBRAM_SIZE);
	memset(hikaru_fbram, 0, HIKARU_FBRAM_SIZE);
	frame_timer = timer_alloc(0);
	vblank_out_timer = timer_alloc(vblank_out);
	hikaru_antarctic_init();
	memset(&job, 0, sizeof(job));
	job.changed[0] = job.changed[1] = 1;
	gl_active = osd_gl_is_active();
	if (gl_active) {
		hikaru_gl_start();
		add_exit_callback(hikaru_gl_stop);
	} else {
		hikaru_sw_start();
		add_exit_callback(hikaru_sw_stop);
		/* the texture filter and the lights change with options.render_accurate */
		options.render_supported = 1;
	}

	state_save_register_global_pointer(hikaru_fbram, HIKARU_FBRAM_SIZE / 4);
	state_save_register_global_array(eurasia_regs);
	state_save_register_global_array(blitter_regs);
	state_save_register_global_array(shown_unit);
	state_save_register_global(gp_res_line);
	state_save_register_global(pci1_res_line);
	return 0;
}

static UINT32 color_1555(UINT32 data)
{
	unsigned r = data & 0x1f;
	unsigned g = (data >> 5) & 0x1f;
	unsigned b = (data >> 10) & 0x1f;

	return (((r << 3) | (r >> 2)) << 16) | (((g << 3) | (g >> 2)) << 8) | (b << 3) | (b >> 2);
}

/**
 * The games use only the low 8 bits of the components, up to the full
 * brightness, so the others are taken as an overflow.
 */
static UINT32 color_2101010(UINT32 data)
{
	unsigned r = data & 0x3ff;
	unsigned g = (data >> 10) & 0x3ff;
	unsigned b = (data >> 20) & 0x3ff;

	return (MIN(r, 0xff) << 16) | (MIN(g, 0xff) << 8) | MIN(b, 0xff);
}

/**
 * Take the lines of a layer from the memory, that can change while the other
 * threads draw.
 */
static void layer_take(int which)
{
	UINT32 corner = shown_unit[UNIT_LAYERS + which * 2];
	UINT8 format = BIT(shown_unit[UNIT_FORMAT], which + 1) << 1 | BIT(shown_unit[UNIT_ALPHA], which + 1);
	unsigned start = (corner & 0x1ff) * 4;
	/* both the formats start at the same byte */
	unsigned pixels = format & 2 ? FBRAM_PITCH / 4 : FBRAM_PITCH / 2;
	unsigned bytes = FBRAM_PITCH / pixels;
	unsigned position = start % pixels * bytes;
	unsigned first = MIN(FBRAM_PITCH - position, HIKARU_WIDTH * bytes);
	unsigned y;

	if (job.format[which] != format) {
		job.format[which] = format;
		job.changed[which] = 1;
	}
	for (y = 0; y < HIKARU_HEIGHT; ++y) {
		const UINT8* source = (const UINT8*)hikaru_fbram + ((corner >> 9) + y) % FBRAM_LINES * FBRAM_PITCH;
		UINT8* dest = (UINT8*)job.ram[which][y];
		if (memcmp(dest, source + position, first) != 0 || memcmp(dest + first, source, HIKARU_WIDTH * bytes - first) != 0) {
			memcpy(dest, source + position, first);
			memcpy(dest + first, source, HIKARU_WIDTH * bytes - first);
			job.changed[which] = 1;
		}
	}
}

static void layer_convert(int which)
{
	int alpha = job.format[which] & 1;
	UINT32* dest = mix.layer[which].pixel;
	unsigned x, y;

	for (y = 0; y < HIKARU_HEIGHT; ++y, dest += HIKARU_WIDTH) {
		if (job.format[which] & 2) {
			const UINT32* source = job.ram[which][y];
			for (x = 0; x < HIKARU_WIDTH; ++x)
				dest[x] = !alpha || (source[x] >> 30) ? color_2101010(source[x]) | 0xff000000 : 0;
		} else {
			const UINT16* source = (const UINT16*)job.ram[which][y];
			for (x = 0; x < HIKARU_WIDTH; ++x)
				dest[x] = !alpha || (source[x ^ 1] & 0x8000) ? color_1555(source[x ^ 1]) | 0xff000000 : 0;
		}
	}
	mix.layer[which].changed = 1;
}

/**
 * Get how the layers and the 3D picture are mixed. A layer can be also an
 * input of the mixer of the 3D pictures, and then it's not shown on its own.
 */
static void mix_get(const struct hikaru_scene* scene)
{
	unsigned first = (scene->combiner >> 16) & 3;
	unsigned second = (scene->combiner >> 24) & 3;
	int which;

	mix.input = -1;
	mix.factor = 0;
	if (first >= 2 || second >= 2) {
		mix.input = second >= 2 ? second - 2 : first - 2;
		mix.factor = BIT(scene->blend, 24) ? ((scene->blend >> 16) & 0xff) / 255.0f : 0;
		if (second < 2)
			mix.factor = 1 - mix.factor;
	}
	for (which = 0; which < 2; ++which) {
		mix.layer[which].shown = which != mix.input && BIT(shown_unit[UNIT_ENABLE], which);
		mix.layer[which].above = BIT(shown_unit[UNIT_ABOVE], which);
	}
	mix.solid = !BIT(shown_unit[UNIT_ALPHA], 0);
	memcpy(mix.clear, scene->clear, sizeof(mix.clear));
}

static void frame_draw(void* arg)
{
	int which;

	for (which = 0; which < 2; ++which)
		if (job.changed[which]) {
			job.changed[which] = 0;
			layer_convert(which);
		}
	hikaru_draw_prepare(job.scene, &mix);
	if (!gl_active)
		hikaru_sw_draw(job.bitmap, job.accurate);
}

/**
 * Wait for the end of the frame in progress, that uses the scenes.
 */
void hikaru_video_wait(void)
{
	osd_async_wait(job.id);
}

VIDEO_UPDATE(hikaru)
{
	int which;

	/* the copies of the memory are in use until the previous frame is complete */
	osd_async_wait(job.id);

	job.scene = hikaru_scene_take();
	job.bitmap = bitmap;
	job.accurate = options.render_accurate;
	mix_get(job.scene);
	for (which = 0; which < 2; ++which)
		if (mix.layer[which].shown || which == mix.input)
			layer_take(which);
	hikaru_draw_texture(job.scene);

	job.id = osd_async_run(frame_draw, 0);
	video_update_async(job.id);
}

