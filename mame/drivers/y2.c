// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen, R. Belmont, David Haywood
/*
 * SI Electronics System Board Y2 (2009)
 * Emulation by Peter Wilhelmsen and R. Belmont, based on a skeleton by David Haywood
 */

/*
 * Differences from MAME:
 *
 * The existing MIPS III/IV core executes the VR5500 instruction set.
 * Devices use C handlers, timers and the CUSTOM sound interface.
 * Graphics use the shared polylgcy manager. Coin edges are sampled per frame.
 * The BIOS-only set allocates small empty NAND placeholders; it has no loader.
 * Boot entry is deferred until the CPU reset callbacks have completed.
 */
#include "driver.h"
#include "cpu/mips/mips3.h"
#include "sound/roland_rpp324.h"
#include "includes/y2.h"
#include <math.h>

#define Y2_TIMER_HZ (266666666.0 / 32)
#define GFX_LIST_WORDS 0x40000
#define Y2_COMBINE(p) (*(p) = (*(p) & ~mem_mask) | (data & mem_mask))
UINT32* y2_ram;
UINT32 y2_rdc[0x1100 / 4];
static UINT32 y2_voc[0x1c4 / 4], y2_gec[0x80 / 4], y2_int_select[5], y2_irq_sources;
static UINT32 y2_dma[0x80 / 4], y2_jvs_status[2], y2_gfx_base[2], y2_gfx_words[2];
static UINT8 y2_gfx_slot;
static UINT32* y2_gfx_list;
static UINT32 y2_mvc[0x60 / 4], y2_mvc_sram[0x940 / 4], y2_yuv[0x200 / 4];
static int y2_mvc_command_ready[3], y2_mvc_block_ready[18];
static UINT8 y2_mvc_command_pos, y2_mvc_block_pos;
static UINT32 y2_timer[2][4];
static UINT64 y2_timer_epoch[2];
static UINT16 y2_rtc[0x20], y2_coin_control;
static UINT8 y2_coin_pending[2];
static unsigned old_coins;
static void* y2_vint_timer, * y2_sound_command_timer, * y2_jvs_timer[2];
static UINT32* backup;
static double y2_idct_basis[8][8];
static UINT32 io_ram[8], jvs_ram[0x4000 / 4];

static UINT64 timer_ticks(void)
{
	return timer_get_time() * Y2_TIMER_HZ;
}
static UINT32 timer_read(unsigned n, offs_t offset)
{
	return y2_timer[n][offset] + ((offset == 0 && (y2_timer[n][2] & 1)) ? (UINT32)(timer_ticks() - y2_timer_epoch[n]) : 0);
}
static void timer_latch(unsigned n)
{
	y2_timer[n][0] = timer_read(n, 0);
	y2_timer_epoch[n] = timer_ticks();
}
static int y2_byte_read(UINT32 address)
{
	return address < Y2_RAM_SIZE ? (y2_ram[address / 4] >> ((address & 3) * 8)) & 255 : 0;
}
static int mvc_sample(UINT32 base, UINT32 plane, unsigned width, unsigned pw, unsigned ph, int x, int y)
{
	return y2_byte_read((base & 0x0fffffe0) + plane + CLAMP(y, 0, (int)ph - 1) * width + CLAMP(x, 0, (int)pw - 1));
}
static int mvc_prediction(int chroma, int x, int y, UINT32 plane, unsigned width, unsigned pw, unsigned ph, UINT32 base, UINT32 vector)
{
	int vx = (INT16)vector, vy = (INT16)(vector >> 16);
	int sx, sy, a, b, c, d;
	if (chroma) {
		vx /= 2; vy /= 2;
	}
	sx = x + (vx >> 1); sy = y + (vy >> 1);
	a = mvc_sample(base, plane, width, pw, ph, sx, sy);
	b = mvc_sample(base, plane, width, pw, ph, sx + (vx & 1), sy);
	c = mvc_sample(base, plane, width, pw, ph, sx, sy + (vy & 1));
	d = mvc_sample(base, plane, width, pw, ph, sx + (vx & 1), sy + (vy & 1));
	return (a + b + c + d + 2) / 4;
}
static int y2_yuv_sample(unsigned width, unsigned reg, unsigned x, unsigned y)
{
	return y2_byte_read((y2_yuv[reg / 4] & 0x0fffffff) + y * width + x);
}
static void jvs_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static UINT32 coin_r(void);
static void coin_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void coin_control_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void rtc_w(offs_t offset, UINT16 data, UINT16 mem_mask);
static void timer6_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void timer7_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void update_irqs(void);
static UINT32 irq_r(offs_t offset);
static void irq_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void schedule_vint(unsigned event);
static UINT32 voc_r(offs_t offset);
static void dma_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void voc_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void rdc_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void gec_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void geometry_start(void);
static void render_start(void);
static int execute_list(const UINT32* list, unsigned words, int render);
static int buffer_clear(UINT32 control, UINT32 depth, UINT32 color);
static void mvc_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void mvc_sram_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void mvc_process(void);
static void yuv_w(offs_t offset, UINT32 data, UINT32 mem_mask);
static void jvs_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	y2_jvs_status[offset] &= ~((data & mem_mask) >> 16);
	if (data & mem_mask & 1) {
		timer_adjust(y2_jvs_timer[offset], TIME_IN_MSEC(2), offset, 0);
	}
}

static UINT32 coin_r(void)
{
	return (readinputportbytag("COINS") & 0x0101) | (y2_coin_pending[0] << 2) | (y2_coin_pending[1] << 10);
}

static void coin_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	const UINT16 command = (data & mem_mask) >> 16;
	for (unsigned chute = 0; chute < 2; ++chute) {
		if (BIT(command, chute * 4) && y2_coin_pending[chute]) {
			--y2_coin_pending[chute];
		}
		if (((command >> (2 + chute * 4)) & 3) == 3) {
			coin_counter_w(chute, 1);
			coin_counter_w(chute, 0);
		}
	}
}

static void coin_control_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	const UINT16 value = (data & mem_mask) >> 16;
	if ((mem_mask & 0xff000000) != 0xff000000 || (value & 0xff00) != 0xbd00) {
		return;
	}
	y2_coin_control = (y2_coin_control & ~(mem_mask >> 16)) | (value & 0x0044);
	for (unsigned chute = 0; chute < 2; ++chute) {
		if (BIT(value, chute * 4)) {
			y2_coin_pending[chute] = 0;
		}
		coin_lockout_w(chute, BIT(y2_coin_control, 2 + chute * 4));
	}
}

static void rtc_w(offs_t offset, UINT16 data, UINT16 mem_mask)
{
	if ((data & mem_mask & 0xff00) == 0xbd00 && offset < 0x1e) {
		y2_rtc[offset] = data & 0xff;
	}
}

static void timer6_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	timer_latch(0);
	Y2_COMBINE(&y2_timer[0][offset]);
}

static void timer7_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	timer_latch(1);
	UINT32* const regs = y2_timer[1];
	if (offset == 3) {
		regs[3] &= ~(data & mem_mask);
	} else {
		Y2_COMBINE(&regs[offset]);
	}
	if (BIT(regs[2], 0)) {
		const UINT32 ticks = regs[1] - regs[0];
		timer_adjust(y2_sound_command_timer, (ticks ? (double)ticks : 4294967296.0) / Y2_TIMER_HZ, 0, 0);
	} else {
		timer_adjust(y2_sound_command_timer, TIME_NEVER, 0, 0);
	}
	update_irqs();
}

static void update_irqs(void)
{
	y2_irq_sources = ((y2_rdc[0x10 / 4] & y2_rdc[0x14 / 4] & 0x0f77) ? 8 : 0)
		| ((y2_gec[0x10 / 4] & y2_gec[0x14 / 4] & 3) ? 16 : 0)
		| ((BIT(y2_voc[0x14 / 4], 31) && (y2_voc[0x10 / 4] & y2_voc[0x14 / 4] & 0x307)) ? 32 : 0);
	if (y2_mvc[0x10 / 4] & y2_mvc[0x14 / 4] & 15) {
		y2_irq_sources |= 1U << 27;
	}
	if (y2_yuv[0x10 / 4] & y2_yuv[0x14 / 4] & 3) {
		y2_irq_sources |= 1U << 28;
	}

	if (BIT(y2_timer[1][3], 0)) {
		y2_irq_sources |= 1U << 30;
	}

	if (BIT(y2_dma[0x1c / 4] | y2_dma[0x2c / 4] | y2_dma[0x5c / 4] | y2_dma[0x6c / 4], 31)) {
		y2_irq_sources |= 1U << 11;
	}
	for (unsigned i = 0; i < 5; ++i) {
		cpunum_set_input_line(0, MIPS3_IRQ0 + i, (y2_irq_sources & y2_int_select[i]) ? ASSERT_LINE : CLEAR_LINE);
	}
}

static UINT32 irq_r(offs_t offset)
{
	if (offset == 0) {
		return y2_irq_sources;
	}
	if (offset == 9) {
		return BIT(y2_timer[1][3], 0) ? (1U << 20) : 0;
	}
	if (offset >= 4 && offset < 9) {
		return y2_irq_sources & y2_int_select[offset - 4];
	}
	if (offset >= 12 && offset < 17) {
		return y2_int_select[offset - 12];
	}
	return 0;
}

static void irq_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (offset >= 12 && offset < 17) {
		Y2_COMBINE(&y2_int_select[offset - 12]);
	}
	update_irqs();
}

static void schedule_vint(unsigned event)
{
	const unsigned line = (y2_voc[0x1c / 4] >> (event * 16)) & 0x7ff;
	timer_adjust(y2_vint_timer, cpu_getscanlinetime(line % 525), event, 0);
}

static UINT32 voc_r(offs_t offset)
{
	if (offset == 0x0c / 4) {
		return (cpu_getscanline() << 16) | cpu_gethorzbeampos();
	}
	return y2_voc[offset] | ((offset == 0x10 / 4 && BIT(y2_voc[0x14 / 4], 31)
		&& (y2_voc[offset] & y2_voc[0x14 / 4] & 0x307)) ? 0x80000000 : 0);
}

static void dma_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	const unsigned reg = offset * 4;
	if (reg == 0x1c || reg == 0x2c || reg == 0x5c || reg == 0x6c) {
		y2_dma[offset] &= ~(data & mem_mask & 0x80000000);
		if (data & mem_mask & 1) {
			const UINT32 source = y2_dma[offset - 3];
			const UINT32 dest = y2_dma[offset - 2];
			const UINT32 size = y2_dma[offset - 1];

			if (dest < Y2_RAM_SIZE && size <= Y2_RAM_SIZE - dest && !(size & 3) && !(dest & 3) && size <= 0x2000000) {
				for (UINT32 pos = 0; pos < size; pos += 4) {
					y2_ram[(dest + pos) / 4] = program_read_dword_32le(source + pos);
				}
				mips3_ram_written(dest, size);
				y2_dma[offset] = 0x80000000;
			} else {
				logerror("YATA DMA: unsupported transfer\n");
			}
		}
	} else {
		Y2_COMBINE(&y2_dma[offset]);
	}
	update_irqs();
}

static void voc_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (offset == 0x10 / 4) {
		y2_voc[offset] &= ~(data & mem_mask);
	} else {
		Y2_COMBINE(&y2_voc[offset]);
	}
	if (offset == 0 && (y2_voc[0] & 0xffff0000) == 0x59470000) {
		timer_adjust(y2_vint_timer, TIME_NEVER, 0, 0);
		if (BIT(y2_voc[0], 0)) {
			schedule_vint(0);
		} else {
			y2_voc[0x10 / 4] = 0;
		}
	}
	update_irqs();
}

static void rdc_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (offset == 0x10 / 4) {
		y2_rdc[offset] &= ~(data & mem_mask);
	} else {
		Y2_COMBINE(&y2_rdc[offset]);
	}
	if (offset == 0x80 / 4 || offset == 0x20 / 4) {
	}
	if (offset == 0x80 / 4) {
		render_start();
	}
	update_irqs();
}

static void gec_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (offset == 0x10 / 4) {
		y2_gec[offset] &= ~(data & mem_mask);
	} else {
		Y2_COMBINE(&y2_gec[offset]);
	}
	if (offset == 0x20 / 4) {
		geometry_start();
	}
	update_irqs();
}

static void geometry_start(void)
{
	y2_poly_flush("Geometry start");
	const unsigned slot = y2_gfx_slot;
	UINT32* const list = &y2_gfx_list[slot * GFX_LIST_WORDS];
	y2_gfx_words[slot] = 0;
	unsigned words = 0;
	UINT32 glt = y2_gec[0x34 / 4] & 0x0ffffff8;
	if (BIT(y2_gec[0x30 / 4], 4)) {
		return;
	}
	for (unsigned entry = 0; entry < 4096 && glt < Y2_RAM_SIZE - 7; ++entry, glt += 8) {
		const UINT32 base = y2_ram[glt / 4];
		const UINT32 length = y2_ram[glt / 4 + 1];
		if (base == 0x80000000) {
			if (!execute_list(list, words, 0)) {
				return;
			}

			for (unsigned other = 0; other < 2; ++other) {
				if (y2_gfx_base[other] == y2_rdc[0x30 / 4]) {
					y2_gfx_words[other] = 0;
				}
			}
			y2_gfx_base[slot] = y2_rdc[0x30 / 4];
			y2_gfx_words[slot] = words;
			y2_gfx_slot ^= 1;
			y2_gec[0x18 / 4] = glt + 8;
			y2_gec[0x10 / 4] |= 1;
			y2_rdc[0x10 / 4] |= 0x10;
			if (BIT(y2_rdc[0x2c / 4], 0)) {
				render_start();
			}
			return;
		}
		const UINT32 count = (length + 8) / 4;
		if ((base & 0xf0000007) || (length & 7) || length >= 0x100000 || base >= Y2_RAM_SIZE
			|| length + 8 > Y2_RAM_SIZE - base || count > GFX_LIST_WORDS - words) {
			break;
		}
		memcpy(&list[words], &y2_ram[base / 4], (count) * sizeof(*(&y2_ram[base / 4])));
		words += count;
	}
	logerror("YATA GEC: unsupported/malformed GLT at %08x\n", glt);
}

static void render_start(void)
{
	/* the previous list may still render (y2_poly_fence); with frame skip */
	/* no video update has waited for it */
	y2_poly_flush("Render start");
	for (unsigned slot = 0; slot < 2; ++slot) {
		if (y2_gfx_words[slot] && y2_gfx_base[slot] == y2_rdc[0x90 / 4]) {
			if (execute_list(&y2_gfx_list[slot * GFX_LIST_WORDS], y2_gfx_words[slot], 1)) {
				y2_gfx_words[slot] = 0;
				y2_rdc[0x10 / 4] |= 1;
			}
			return;
		}
	}
	logerror("YATA RC: no decoded list at %08x\n", y2_rdc[0x90 / 4]);
}

static int execute_list(const UINT32* list, unsigned words, int render)
{
	static const UINT8 GE_PARAM_WORDS[] = {
		2, 6, 10, 0, 4, 4, 2, 0, 4, 4, 4, 4, 8
	};
	UINT32 attr[4] = {
		0
	};
	y2_vertex strip[3] = {
		0
	};
	unsigned vertices = 0;
	for (unsigned pos = 0; pos + 1 < words; ) {
		const UINT32* p = list + pos;
		const UINT32 command = p[0];
		unsigned count = 0;
		switch (command >> 28) {
		case 0 : count = 2; break;
		case 1 : count = (command == 0x10000001) ? 8 : (command == 0x10000002) ? 16 : 0; break;
		case 2 : count = 4; break;
		case 6 : count = ((command & 0xfffffff) < sizeof(GE_PARAM_WORDS)) ? GE_PARAM_WORDS[command & 0xfffffff] : 0; break;
		case 7 : count = (command & 7) ? (BIT(command, 3) ? 18 : 14) : 2; break;
		case 11 : count = 4; break;
		case 12 : count = attr[0] ? (4 + 2 * BIT(attr[0], 17) + 2 * BIT(attr[0], 16)) : 0; break;
		case 15 : {
			if (render)
				y2_poly_fence();
			return 1;
		}
		}
		if (!count || count > words - pos) {
			logerror("YATA graphics: unsupported command %08x %08x at stream +%x (%u words)\n", command, p[1], pos * 4, words);
			{
				if (render)
					y2_poly_fence();
				return 0;
			}
		}
		if (command >> 28 == 11) {
			memcpy(attr, p, (4) * sizeof(*(p)));
			vertices = 0;
		}
		if (command >> 28 == 12) {
			if ((attr[0] & 0x0ffcff20) || !BIT(attr[0], 17)) {
				logerror("YATA GE: unsupported attribute %08x\n", attr[0]);
				{
					if (render)
						y2_poly_fence();
					return 0;
				}
			}
			if (BIT(command, 0)) {
				vertices = 0;
			}
			y2_vertex v = {
				u2f(p[1]), u2f(p[2]), u2f(p[3]), 0, 0, p[4]
			};
			if (BIT(attr[0], 16)) {
				v.u = u2f(p[6]);
				v.v = u2f(p[7]);
			}
			if (!isfinite(v.x) || !isfinite(v.y) || !isfinite(v.z) || !isfinite(v.u) || !isfinite(v.v)
				|| fabs(v.x) > 65536 || fabs(v.y) > 65536 || fabs(v.u) > 65536 || fabs(v.v) > 65536) {
				{
					if (render)
						y2_poly_fence();
					return 0;
				}
			}
			strip[vertices % 3] = v;
			if (++vertices >= 3 && render && !y2_draw_triangle(attr, strip[0], strip[1], strip[2])) {
				{
					if (render)
						y2_poly_fence();
					return 0;
				}
			}
		}
		if (render) {
			if (command >> 28 == 2 || (command == 0x10000002 && memcmp(p + 2, &y2_rdc[0x98 / 4], 4 * sizeof(*p)))) {
				y2_poly_flush("Target change");
			}
			if (command == 0x10000001) {
				memcpy(&y2_rdc[0x48 / 4], p + 2, (6) * sizeof(*(p + 2)));
			} else if (command == 0x10000002) {
				memcpy(&y2_rdc[0x98 / 4], p + 2, (14) * sizeof(*(p + 2)));
			} else if (command >> 28 == 2 && !buffer_clear(p[1], p[2], p[3])) {
				{
					if (render)
						y2_poly_fence();
					return 0;
				}
			}
		}
		pos += count;
	}
	logerror("YATA graphics: missing end command\n");
	{
		if (render)
			y2_poly_fence();
		return 0;
	}
}

static int buffer_clear(UINT32 control, UINT32 depth, UINT32 color)
{
	const UINT32 count = control & 0x007ffff8;
	const unsigned mode = (y2_rdc[0xa0 / 4] >> 16) & 3;
	const UINT32 base = y2_rdc[0x9c / 4] & 0x0ffffff0;
	const UINT32 bytes = count * ((mode == 3) ? 4 : 2);
	const int clear_depth = BIT(control, 31) && BIT(y2_rdc[0xa0 / 4], 23);
	const UINT32 db = y2_rdc[0x98 / 4] & 0x0fffff00;
	const int depth_wide = BIT(y2_rdc[0xa0 / 4], 22);
	const UINT32 depth_bytes = count * (depth_wide ? 4 : 2);
	if ((BIT(control, 30) && bytes > Y2_RAM_SIZE - base)
		|| (clear_depth && depth_bytes > Y2_RAM_SIZE - db)) {
		return 0;
	}
	if (clear_depth) {
		/* db is 256-byte aligned and count a multiple of 8: whole words */
		const UINT32 value = y2_depth_encode(u2f(depth), depth_wide);
		const UINT32 word = depth_wide ? value : (value | (value << 16));
		for (UINT32 i = 0; i < depth_bytes / 4; ++i)
			y2_ram[db / 4 + i] = word;
	}
	if (BIT(control, 30)) {
		UINT32 packed = y2_pack_pixel(color, mode);
		if (mode != 3) {
			packed |= packed << 16;
		}
		for (unsigned fill_i = 0; fill_i < (bytes / 4); ++fill_i)
			(&y2_ram[base / 4])[fill_i] = packed;
	}
	return 1;
}

static void mvc_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (offset == 0x10 / 4) {
		y2_mvc[offset] = (y2_mvc[offset] & ~(data & mem_mask & 15)) | (data & mem_mask & 0x1f30);
	} else {
		Y2_COMBINE(&y2_mvc[offset]);
	}
	if (offset == 0x20 / 4 || (offset == 0 && BIT(data & mem_mask, 0))) {
		for (unsigned fill_i = 0; fill_i < sizeof(y2_mvc_command_ready) / sizeof((y2_mvc_command_ready)[0]); ++fill_i)
			(y2_mvc_command_ready)[fill_i] = 0;
		for (unsigned fill_i = 0; fill_i < sizeof(y2_mvc_block_ready) / sizeof((y2_mvc_block_ready)[0]); ++fill_i)
			(y2_mvc_block_ready)[fill_i] = 0;
		y2_mvc_command_pos = y2_mvc_block_pos = 0;
		y2_mvc[0x28 / 4] = offset ? 1 : 0;
		y2_mvc[0x10 / 4] &= ~15U;
	}
	if (offset == 0x24 / 4) {
		y2_mvc[0x28 / 4] = 0;
		y2_mvc[0x10 / 4] |= 2;
	}
	update_irqs();
}

static void mvc_sram_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	Y2_COMBINE(&y2_mvc_sram[offset]);

	if (offset < 0x30 / 4 && (offset & 3) == 3) {
		y2_mvc_command_ready[offset / 4] = 1;
	}
	if (offset >= 0x40 / 4 && ((offset - 0x40 / 4) & 31) == 31) {
		y2_mvc_block_ready[(offset - 0x40 / 4) / 32] = 1;
	}
	mvc_process();
}

static void mvc_process(void)
{
	if (!BIT(y2_mvc[0x28 / 4], 0)) {
		return;
	}
	while (y2_mvc_command_ready[y2_mvc_command_pos]) {
		const UINT32* const cmd = &y2_mvc_sram[y2_mvc_command_pos * 4];
		const unsigned type = cmd[0] >> 28;
		if (type > 4 || y2_mvc[0x50 / 4] != 0x211) {
			logerror("YATA MVC: unsupported command %08x mode %08x\n", cmd[0], y2_mvc[0x50 / 4]);
			return;
		}
		if (type == 4) {
			y2_mvc_command_ready[y2_mvc_command_pos] = 0;
			y2_mvc[0x28 / 4] = 0;
			y2_mvc[0x10 / 4] |= 1;
			update_irqs();
			return;
		}
		unsigned needed = 0;
		for (unsigned b = 0; b < 6; ++b) {
			if (BIT(cmd[0], b)) {
				if (!y2_mvc_block_ready[(y2_mvc_block_pos + needed) % 18]) {
					return;
				}
				++needed;
			}
		}
		const unsigned width = (y2_mvc[0x30 / 4] & 0x3f0) + 16;
		const unsigned height = ((y2_mvc[0x30 / 4] >> 16) & 0x3f0) + 16;
		const unsigned mx = ((cmd[0] >> 16) & 63) * 16, my = ((cmd[0] >> 8) & 63) * 16;
		const UINT32 out = y2_mvc[0x34 / 4] & 0x0fffffe0;
		if (mx >= width || my >= height || out + width * height * 3 / 2 > Y2_RAM_SIZE) {
			logerror("YATA MVC: invalid output rectangle/address\n");
			return;
		}

		for (unsigned block = 0; block < 6; ++block) {
			int residual[64] = {
				0
			};
			if (BIT(cmd[0], 5 - block)) {
				const UINT32* const packed = &y2_mvc_sram[0x40 / 4 + y2_mvc_block_pos * 32];
				int coef[64];
				int dc_only = 1;
				for (unsigned i = 0; i < 64; ++i) {
					coef[i] = ((INT16)(packed[i / 2] >> ((i & 1) * 16)));
					if (i && coef[i]) {
						dc_only = 0;
					}
				}
				if (dc_only) {
					for (unsigned fill_i = 0; fill_i < (64); ++fill_i)
						(residual)[fill_i] = ((int)(lround(coef[0] / 8.0)));
				} else {
					double tmp[8][8] = {
						0
					};
					for (unsigned v = 0; v < 8; ++v) {
						for (unsigned x = 0; x < 8; ++x) {
							for (unsigned u = 0; u < 8; ++u) {
								tmp[v][x] += coef[v * 8 + u] * y2_idct_basis[x][u];
							}
						}
					}
					for (unsigned y = 0; y < 8; ++y) {
						for (unsigned x = 0; x < 8; ++x) {
							double sum = 0;
							for (unsigned v = 0; v < 8; ++v) {
								sum += tmp[v][x] * y2_idct_basis[y][v];
							}
							residual[y * 8 + x] = lround(sum);
						}
					}
				}
				y2_mvc_block_ready[y2_mvc_block_pos] = 0;
				y2_mvc_block_pos = (y2_mvc_block_pos + 1) % 18;
			}
			const int chroma = block >= 4;
			const unsigned pw = chroma ? (width / 2) : width;
			const unsigned ph = chroma ? (height / 2) : height;
			const unsigned bx = chroma ? (mx / 2) : (mx + (block & 1) * 8);
			const unsigned by = chroma ? (my / 2) : (my + (block >> 1) * 8);
			const UINT32 plane = chroma ? (width * height + (block - 4) * width / 2) : 0;
			for (unsigned y = 0; y < 8; ++y) {
				for (unsigned x = 0; x < 8; ++x) {
					int value = residual[y * 8 + x];
					if (type == 1) {
						value += mvc_prediction(chroma, bx + x, by + y, plane, width, pw, ph, y2_mvc[0x38 / 4], cmd[2]);
					}
					if (type == 2) {
						value += mvc_prediction(chroma, bx + x, by + y, plane, width, pw, ph, y2_mvc[0x3c / 4], cmd[3]);
					}
					if (type == 3) {
						value += (mvc_prediction(chroma, bx + x, by + y, plane, width, pw, ph, y2_mvc[0x38 / 4], cmd[2]) + mvc_prediction(chroma, bx + x, by + y, plane, width, pw, ph, y2_mvc[0x3c / 4], cmd[3]) + 1) / 2;
					}
					const UINT32 address = out + plane + (by + y) * width + bx + x;
					const unsigned shift = (address & 3) * 8;
					y2_ram[address / 4] = (y2_ram[address / 4] & ~(255U << shift)) | (((UINT32)(CLAMP(value, 0, 255))) << shift);
				}
			}
		}
		y2_mvc_command_ready[y2_mvc_command_pos] = 0;
		y2_mvc_command_pos = (y2_mvc_command_pos + 1) % 3;
	}
}

static void yuv_w(offs_t offset, UINT32 data, UINT32 mem_mask)
{
	if (offset == 0x10 / 4) {
		y2_yuv[offset] &= ~(data & mem_mask & 3);
	} else {
		Y2_COMBINE(&y2_yuv[offset]);
	}
	if (offset == 0x20 / 4) {
		const UINT32 control = y2_yuv[0x30 / 4];
		const unsigned width = (y2_yuv[0x38 / 4] & 0x3f0) + 16;
		const unsigned height = ((y2_yuv[0x38 / 4] >> 16) & 0x3f0) + 16;
		const unsigned mode = (control >> 12) & 3;

		const int tiled = (mode == 3) || BIT(control, 14);
		const UINT32 out = y2_yuv[0x3c / 4] & 0x0fffffe0;
		if ((control & ~0x7000U) != 0x8100 || out + width * height * ((mode == 3) ? 4 : 2) > Y2_RAM_SIZE) {
			logerror("YATA YUV: unsupported conversion %08x size %08x out %08x\n", control, y2_yuv[0x38 / 4], out);
			return;
		}

		for (unsigned y = 0; y < height; ++y) {
			for (unsigned x = 0; x < width; ++x) {
				const int yy = y2_yuv_sample(width, 0x40, x, y) - 16, u = y2_yuv_sample(width, 0x44, x / 2, y / 2) - 128, v = y2_yuv_sample(width, 0x48, x / 2, y / 2) - 128;
				const int r = CLAMP((298 * yy + 409 * v + 128) >> 8, 0, 255);
				const int g = CLAMP((298 * yy - 100 * u - 208 * v + 128) >> 8, 0, 255);
				const int b = CLAMP((298 * yy + 516 * u + 128) >> 8, 0, 255);
				const UINT32 index = tiled ? y2_texture_offset(x, y, width, height) : (y * width + x);
				y2_pixel_write(out + index * ((mode == 3) ? 4 : 2), mode, ((255U << 24) | (r << 16) | (g << 8) | b));
			}
		}
		y2_yuv[0x10 / 4] = (y2_yuv[0x10 / 4] & ~0x100U) | 1;
	}
	update_irqs();
}

static void vint(int param)
{
	if (BIT(y2_voc[0], 0)) {
		y2_voc[0x10 / 4] |= 1U << param;
		update_irqs();
		schedule_vint(param ^ 1);
	}
}
static void timer7_compare(int param)
{
	y2_timer[1][3] |= 1;
	timer_adjust(y2_sound_command_timer, 4294967296.0 / Y2_TIMER_HZ, 0, 0);
	update_irqs();
}
static void jvs_timeout(int param)
{
	y2_jvs_status[param] |= 0x23;
}

static UINT32 nand_word(unsigned chip, UINT32 address)
{
	UINT8* p = memory_region(chip ? REGION_USER2 : REGION_USER1) + address;
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((UINT32)p[3] << 24);
}
static READ32_HANDLER(nand0_r)
{
	return nand_word(0, offset * 4);
}
static READ32_HANDLER(nand1_r)
{
	return nand_word(1, offset * 4);
}

static READ32_HANDLER(y2_io_r)
{
	UINT32 address = 0xf0000000U + offset * 4;
	if (address == 0xf0000010)
		return roland_rpp324_host_r(0, mem_mask) | ((UINT32)roland_rpp324_host_r(1, mem_mask >> 16) << 16);
	if (address == 0xf0000020)
		return roland_rpp324_control_r(0, mem_mask);
	if (address == 0xf0000024)
		return roland_rpp324_status_r(0, mem_mask);
	if (address == 0xf0400010)
		return readinputportbytag("P1") | (readinputportbytag("P2") << 16);
	if (address == 0xf0400030)
		return coin_r();
	if (address == 0xf0400034)
		return (UINT32)y2_coin_control << 16;
	if (address >= 0xf0500000 && address <= 0xf050003c) {
		unsigned reg = (address - 0xf0500000) / 2;
		return y2_rtc[reg] | ((UINT32)(reg == 0x1e ? 2 : y2_rtc[reg + 1]) << 16);
	}
	if (address == 0xf0540000)
		return readinputportbytag("VOLUME") * 255 / 100;
	if (address == 0xf05c0010)
		return readinputportbytag("DSW");
	if (address >= 0xf0600018 && address <= 0xf060001c)
		return y2_jvs_status[(address - 0xf0600018) / 4] << 16;
	if (address >= 0xf0600020 && address <= 0xf0600024)
		return io_ram[(address - 0xf0600020) / 4];
	if (address >= 0xf0601000 && address <= 0xf0604ffc)
		return jvs_ram[(address - 0xf0601000) / 4];
	if (address == 0xf0800010 || address == 0xf0800018)
		return 0x9551d320;
	if (address == 0xf0800014 || address == 0xf080001c)
		return 0x58;
	return 0;
}
static WRITE32_HANDLER(y2_io_w)
{
	UINT32 address = 0xf0000000U + offset * 4;
	if (address == 0xf0000010) {
		if (ACCESSING_LSW32)
			roland_rpp324_host_w(0, data, mem_mask);
		if (ACCESSING_MSW32)
			roland_rpp324_host_w(1, data >> 16, mem_mask >> 16);
	} else if (address == 0xf0000020 && ACCESSING_LSW32)
		roland_rpp324_control_w(0, data, mem_mask);
	else if (address == 0xf0400030)
		coin_w(0, data, ~mem_mask);
	else if (address == 0xf0400034)
		coin_control_w(0, data, ~mem_mask);
	else if (address >= 0xf0500000 && address <= 0xf050003c) {
		unsigned reg = (address - 0xf0500000) / 2;
		if (ACCESSING_LSW32)
			rtc_w(reg, data, ~mem_mask);
		if (ACCESSING_MSW32)
			rtc_w(reg + 1, data >> 16, ~(mem_mask >> 16));
	} else if (address >= 0xf0600018 && address <= 0xf060001c)
		jvs_w((address - 0xf0600018) / 4, data, ~mem_mask);
	else if (address >= 0xf0600020 && address <= 0xf0600024)
		COMBINE_DATA(&io_ram[(address - 0xf0600020) / 4]);
	else if (address >= 0xf0601000 && address <= 0xf0604ffc)
		COMBINE_DATA(&jvs_ram[(address - 0xf0601000) / 4]);
}

static READ32_HANDLER(y2_regs_r)
{
	UINT32 address = 0x17000000 + offset * 4;
	if (address <= 0x170010fc)
		return y2_rdc[offset] | ((offset == 4 && (y2_rdc[4] & y2_rdc[5] & 0x0f77)) ? 0x80000000 : 0);
	if (address >= 0x17002000 && address <= 0x1700207c)
		return y2_gec[(address - 0x17002000) / 4];
	if (address >= 0x17003000 && address <= 0x170031c0)
		return voc_r((address - 0x17003000) / 4);
	if (address >= 0x17006000 && address <= 0x1700605c)
		return y2_mvc[(address - 0x17006000) / 4];
	if (address >= 0x17007000 && address <= 0x170071fc)
		return y2_yuv[(address - 0x17007000) / 4];
	if (address >= 0x17008000 && address <= 0x1700893c)
		return y2_mvc_sram[(address - 0x17008000) / 4];
	if (address >= 0x18000000 && address <= 0x18000040)
		return irq_r((address - 0x18000000) / 4);
	if (address == 0x18000050)
		return 4;
	if (address >= 0x18002070 && address <= 0x1800207c)
		return timer_read(0, (address - 0x18002070) / 4);
	if (address >= 0x18002080 && address <= 0x1800208c)
		return timer_read(1, (address - 0x18002080) / 4);
	if (address >= 0x18003000 && address <= 0x1800307c)
		return y2_dma[(address - 0x18003000) / 4];
	return 0;
}
static WRITE32_HANDLER(y2_regs_w)
{
	UINT32 address = 0x17000000 + offset * 4;
	mem_mask = ~mem_mask;
	if (address <= 0x170010fc)
		rdc_w(offset, data, mem_mask);
	else if (address >= 0x17002000 && address <= 0x1700207c)
		gec_w((address - 0x17002000) / 4, data, mem_mask);
	else if (address >= 0x17003000 && address <= 0x170031c0)
		voc_w((address - 0x17003000) / 4, data, mem_mask);
	else if (address >= 0x17006000 && address <= 0x1700605c)
		mvc_w((address - 0x17006000) / 4, data, mem_mask);
	else if (address >= 0x17007000 && address <= 0x170071fc)
		yuv_w((address - 0x17007000) / 4, data, mem_mask);
	else if (address >= 0x17008000 && address <= 0x1700893c)
		mvc_sram_w((address - 0x17008000) / 4, data, mem_mask);
	else if (address >= 0x18000000 && address <= 0x18000040)
		irq_w((address - 0x18000000) / 4, data, mem_mask);
	else if (address >= 0x18002070 && address <= 0x1800207c)
		timer6_w((address - 0x18002070) / 4, data, mem_mask);
	else if (address >= 0x18002080 && address <= 0x1800208c)
		timer7_w((address - 0x18002080) / 4, data, mem_mask);
	else if (address >= 0x18003000 && address <= 0x1800307c)
		dma_w((address - 0x18003000) / 4, data, mem_mask);
}
static ADDRESS_MAP_START(y2_map, ADDRESS_SPACE_PROGRAM, 32)
	/* specific RAM windows precede the surrounding register handlers */
	AM_RANGE(0x00000000, 0x0fffffff) AM_RAM AM_BASE(&y2_ram)
	AM_RANGE(0x18000058, 0x1800005b) AM_RAM
	AM_RANGE(0x18001000, 0x18001003) AM_RAM
	AM_RANGE(0x18001010, 0x1800101b) AM_RAM
	AM_RANGE(0x17000000, 0x1800307f) AM_READWRITE(y2_regs_r, y2_regs_w)
	AM_RANGE(0x80000000, 0xbfffffff) AM_READ(nand0_r)
	AM_RANGE(0xc0000000, 0xefffffff) AM_READ(nand1_r)
	AM_RANGE(0xf0200000, 0xf0218fff) AM_RAM AM_BASE(&backup)
	AM_RANGE(0xf0000000, 0xf0800033) AM_READWRITE(y2_io_r, y2_io_w)
ADDRESS_MAP_END

static UINT16 permute(UINT16 value, const UINT8* bits)
{
	UINT16 result = 0;
	for (unsigned n = 0; n < 16; ++n)
		result |= BIT(value, bits[n]) << n;
	return result;
}
static void decrypt_nand(UINT16 seed, const UINT8* data_bits, const UINT8* key_bits)
{
	static const UINT8 lfsr[4][16] = {
		{
			1, 6, 10, 5, 7, 9, 12, 3, 13, 8, 0, 15, 14, 2, 11, 4
		},
		{
			6, 8, 15, 2, 12, 5, 3, 14, 10, 1, 9, 4, 7, 11, 0, 13
		},
		{
			2, 9, 5, 0, 8, 6, 15, 10, 14, 7, 3, 12, 13, 11, 4, 1
		},
		{
			12, 3, 2, 14, 15, 0, 5, 9, 7, 10, 4, 1, 8, 13, 11, 6
		}
	};
	UINT16 masks[4][0x800];
	UINT16* data_lut = malloc(0x20000), * key_lut = malloc(0x20000);
	if (!data_lut || !key_lut)
		fatalerror("Cannot allocate NAND decoding tables");
	for (unsigned value = 0; value < 0x10000; ++value) {
		data_lut[value] = permute(value, data_bits);
		key_lut[value] = permute(value, key_bits);
	}
	for (unsigned selector = 0; selector < 4; ++selector) {
		UINT16 state = seed;
		for (unsigned n = 0; n < 0x800; ++n) {
			masks[selector][n] = permute(state, lfsr[selector]);
			state = (state >> 1) ^ ((state & 1) ? 0xb400 : 0);
		}
	}
	for (unsigned chip = 0; chip < 2; ++chip) {
		UINT8* nand = memory_region(chip ? REGION_USER2 : REGION_USER1);
		for (unsigned record = 0; record < 0x40000; ++record) {
			UINT8* src = nand + record * 0x1080, * dst = nand + record * 0x1000;
			unsigned n, selector;
			UINT16 key;
			for (n = 0; n < 0x1080 && src[n] == 0xff; ++n) {
			}
			if (n == 0x1080) {
				memset(dst, 0xff, 0x1000); continue;
			}
			key = src[0x1070] | (src[0x1071] << 8);
			selector = BIT(key, 5) | (BIT(key, 12) << 1);
			/* read each word before compacting it; unread source bytes stay ahead */
			for (n = 0; n < 0x800; ++n) {
				unsigned pos = n * 2 + (n >= 0x400 ? 0x40 : 0);
				UINT16 plain = data_lut[(src[pos] | (src[pos + 1] << 8)) ^ masks[selector][n] ^ key_lut[key]];
				dst[n * 2] = plain; dst[n * 2 + 1] = plain >> 8;
			}
		}
	}
	free(data_lut); free(key_lut);
}
static const UINT8 kof_data[16] = {
	3, 12, 8, 11, 9, 2, 6, 5, 14, 0, 13, 7, 4, 15, 1, 10
};
static const UINT8 kof_key[16] = {
	3, 5, 4, 10, 9, 0, 15, 6, 13, 2, 14, 1, 7, 12, 8, 11
};
static DRIVER_INIT(kof2002um)
{
	decrypt_nand(0x41e5, kof_data, kof_key);
}
static DRIVER_INIT(kof2002umj)
{
	decrypt_nand(0xe9d8, kof_data, kof_key);
}
static DRIVER_INIT(higurashi)
{
	static const UINT8 data[16] = {
		2, 14, 5, 9, 8, 1, 11, 6, 13, 7, 0, 10, 3, 4, 12, 15
	};
	static const UINT8 key[16] = {
		9, 14, 0, 13, 15, 3, 5, 8, 6, 11, 10, 7, 1, 4, 12, 2
	};
	decrypt_nand(0x1650, data, key);
}

static void y2_driver_state_save_register(void);

static MACHINE_START(y2)
{
	y2_gfx_list = auto_malloc(2 * GFX_LIST_WORDS * sizeof(UINT32));
	y2_vint_timer = timer_alloc(vint);
	y2_sound_command_timer = timer_alloc(timer7_compare);
	y2_jvs_timer[0] = timer_alloc(jvs_timeout);
	y2_jvs_timer[1] = timer_alloc(jvs_timeout);
	y2_rtc[2] = 0x80;
	for (unsigned x = 0; x < 8; ++x)
		for (unsigned u = 0; u < 8; ++u)
			y2_idct_basis[x][u] = (u ? 0.5 : sqrt(0.125)) * cos((2 * x + 1) * u * M_PI / 16);

	state_save_register_global_pointer(y2_gfx_list, 2 * GFX_LIST_WORDS);

	y2_driver_state_save_register();

	return 0;
}
static void y2_boot(int param);

static MACHINE_RESET(y2)
{
	/* the boot rewrites the RAM that queued triangles may still use */
	y2_poly_flush("Reset");
	memset(y2_voc, 0, sizeof(y2_voc));
	memset(y2_rdc, 0, sizeof(y2_rdc));
	memset(y2_gec, 0, sizeof(y2_gec));
	memset(y2_int_select, 0, sizeof(y2_int_select));
	memset(y2_dma, 0, sizeof(y2_dma));
	memset(y2_timer, 0, sizeof(y2_timer));
	memset(y2_timer_epoch, 0, sizeof(y2_timer_epoch));
	memset(y2_jvs_status, 0, sizeof(y2_jvs_status));
	memset(y2_gfx_words, 0, sizeof(y2_gfx_words));
	y2_gfx_slot = 0;
	memset(y2_mvc, 0, sizeof(y2_mvc));
	memset(y2_yuv, 0, sizeof(y2_yuv));
	memset(y2_mvc_command_ready, 0, sizeof(y2_mvc_command_ready));
	memset(y2_mvc_block_ready, 0, sizeof(y2_mvc_block_ready));
	y2_mvc_command_pos = y2_mvc_block_pos = 0;
	old_coins = 0x101;
	memset(y2_coin_pending, 0, sizeof(y2_coin_pending));
	y2_coin_control = 0;
	coin_lockout_w(0, 0);
	coin_lockout_w(1, 0);
	timer_adjust(y2_vint_timer, TIME_NEVER, 0, 0);
	timer_adjust(y2_sound_command_timer, TIME_NEVER, 0, 0);
	timer_adjust(y2_jvs_timer[0], TIME_NEVER, 0, 0);
	timer_adjust(y2_jvs_timer[1], TIME_NEVER, 0, 0);
	update_irqs();
	/* CPU reset callbacks run after this hook; enter the loader after them. */
	timer_set(TIME_NOW, 0, y2_boot);
}

static void y2_boot(int param)
{
	UINT8* nand = memory_region(REGION_USER1);
	cpunum_set_input_line(0, INPUT_LINE_HALT, CLEAR_LINE);
	if (memcmp(nand, "YATA_BOOT_HEADER", 16)) {
		cpunum_set_input_line(0, INPUT_LINE_HALT, ASSERT_LINE);
		return;
	}
	/* the NAND loader installs the game TLB mappings and loads the ELF itself */
	for (unsigned n = 0; n < 0x80000; n += 4)
		y2_ram[(0x100000 + n) / 4] = nand_word(0, 0x200 + n);
	cpunum_set_reg(0, MIPS3_PC, 0x80100000);
	cpuintrf_push_context(0);
	mips3_clear_fastram();
	mips3_add_fastram(0, Y2_RAM_SIZE - 1, 0, y2_ram);
	cpuintrf_pop_context();
}
static NVRAM_HANDLER(y2)
{
	if (read_or_write)
		nvram_write(file, "backup", backup, 0x19000);
	else if (!nvram_read(file, "backup", backup, 0x19000))
		memset(backup, 0, 0x19000);
}
static INTERRUPT_GEN(y2_inputs)
{
	unsigned coins = readinputportbytag("COINS");
	for (unsigned chute = 0; chute < 2; ++chute)
		if ((old_coins & ~coins & (1U << (chute * 8))) && !BIT(y2_coin_control, 2 + chute * 4))
			y2_coin_pending[chute] = MIN(7, y2_coin_pending[chute] + 1);
	old_coins = coins;
}
/**
 * An RGB888 pixel of the display buffer, in pixel mode 'mode'
 */
static inline UINT32 y2_display_pixel(UINT32 word, UINT32 address, const unsigned mode)
{
	UINT32 p = word >> ((mode == 3) ? 0 : (address & 2) * 8);
	switch (mode) {
	case 0 : return (pal5bit(p >> 10) << 16) | (pal5bit(p >> 5) << 8) | pal5bit(p);
	case 1 : return (pal5bit(p >> 11) << 16) | (pal6bit(p >> 5) << 8) | pal5bit(p);
	case 2 : return (pal4bit(p >> 8) << 16) | (pal4bit(p >> 4) << 8) | pal4bit(p);
	default : return p & 0xffffff;
	}
}

/**
 * Pixels x0 to x1 of the display row y (mode is a constant in each instance)
 */
static inline void y2_update_row(UINT32* dst, UINT32 base, unsigned width, int y, int x0, int x1, const unsigned mode)
{
	const int linear = BIT(base, 31);
	const unsigned bytes = (mode == 3) ? 4 : 2;
	const UINT32 start = base & 0x0ffffff0;
	const UINT32 row = linear ? y * width : (y / 8) * (width / 8) * 64 + (y & 7) * 8;
	const UINT32 last = start + (linear ? row + x1 : row + (x1 / 8) * 64 + 7) * bytes;
	int x;
	/* the whole row inside the RAM: no check per pixel */
	if (last < Y2_RAM_SIZE) {
		for (x = x0; x <= x1; ++x) {
			const UINT32 address = start + (linear ? row + x : row + (x / 8) * 64 + (x & 7)) * bytes;
			dst[x] = y2_display_pixel(y2_ram[address / 4], address, mode);
		}
		return;
	}
	for (x = x0; x <= x1; ++x) {
		const UINT32 address = start + (linear ? row + x : row + (x / 8) * 64 + (x & 7)) * bytes;
		if (address < Y2_RAM_SIZE)
			dst[x] = y2_display_pixel(y2_ram[address / 4], address, mode);
	}
}

static VIDEO_UPDATE(y2)
{
	/* the frame shown may still render (y2_poly_fence) */
	y2_poly_flush("Video update");
	unsigned width = (y2_voc[0x74 / 4] & 0x7f8) + 8;
	unsigned height = ((y2_voc[0x74 / 4] >> 16) & 0x7ff) + 1;
	UINT32 base = y2_voc[0x70 / 4];
	unsigned mode = (base >> 28) & 7;
	fillbitmap(bitmap, y2_voc[0x48 / 4] & 0xffffff, cliprect);
	if (!BIT(y2_voc[0], 0) || !BIT(y2_voc[0x50 / 4], 0) || mode > 3)
		return;
	const int x1 = MIN(cliprect->max_x, (int)width - 1);
	if (cliprect->min_x > x1)
		return;
	for (int y = cliprect->min_y; y <= cliprect->max_y && y < height; ++y) {
		/* one loop per pixel format, the format being constant */
		switch (mode) {
		case 0 : y2_update_row(bitmap->line[y], base, width, y, cliprect->min_x, x1, 0); break;
		case 1 : y2_update_row(bitmap->line[y], base, width, y, cliprect->min_x, x1, 1); break;
		case 2 : y2_update_row(bitmap->line[y], base, width, y, cliprect->min_x, x1, 2); break;
		default : y2_update_row(bitmap->line[y], base, width, y, cliprect->min_x, x1, 3); break;
		}
	}
}
/**
 * Register the state of the driver
 */
static void y2_driver_state_save_register(void)
{
	state_save_register_global_array(y2_rdc);
	state_save_register_global_array(y2_voc);
	state_save_register_global_array(y2_gec);
	state_save_register_global_array(y2_int_select);
	state_save_register_global(y2_irq_sources);
	state_save_register_global_array(y2_dma);
	state_save_register_global_array(y2_jvs_status);
	state_save_register_global_array(y2_gfx_base);
	state_save_register_global_array(y2_gfx_words);
	state_save_register_global(y2_gfx_slot);
	state_save_register_global_array(y2_mvc);
	state_save_register_global_array(y2_mvc_sram);
	state_save_register_global_array(y2_yuv);
	state_save_register_global_array(y2_mvc_command_ready);
	state_save_register_global_array(y2_mvc_block_ready);
	state_save_register_global(y2_mvc_command_pos);
	state_save_register_global(y2_mvc_block_pos);
	state_save_register_global_2d_array(y2_timer);
	state_save_register_global_array(y2_timer_epoch);
	state_save_register_global_array(y2_rtc);
	state_save_register_global(y2_coin_control);
	state_save_register_global_array(y2_coin_pending);
	state_save_register_global(old_coins);
	state_save_register_global_array(io_ram);
	state_save_register_global_array(jvs_ram);
	timer_register_callback(y2_boot);
}

INPUT_PORTS_START(system_board_y2)
	PORT_START_TAG("VOLUME")
	PORT_ADJUSTER(100, "Board Volume")

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(1)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_PLAYER(1)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_PLAYER(1)
	PORT_BIT(0x000f, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0x8000, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x4000, IP_ACTIVE_LOW, IPT_SERVICE2)
	PORT_BIT(0x2000, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x1000, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0800, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0400, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0200, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_LOW, IPT_BUTTON5) PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_LOW, IPT_BUTTON6) PORT_PLAYER(2)
	PORT_BIT(0x000e, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_SERVICE_NO_TOGGLE(0x0001, IP_ACTIVE_LOW)

	PORT_START_TAG("COINS")
	PORT_BIT(0x0001, IP_ACTIVE_LOW, IPT_COIN1) PORT_IMPULSE(2)
	PORT_BIT(0x0100, IP_ACTIVE_LOW, IPT_COIN2) PORT_IMPULSE(2)
	PORT_BIT(0xfefe, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("DSW")
	PORT_SERVICE(0x0001, IP_ACTIVE_LOW)
	PORT_DIPNAME(0x0002, 0x0002, "Cabinet Interface") PORT_DIPLOCATION("SW:2")
	PORT_DIPSETTING(0x0002, "JAMMA")
	PORT_DIPSETTING(0x0000, "JVS")
	PORT_DIPNAME(0x0004, 0x0004, "VGA Sync") PORT_DIPLOCATION("SW:3")
	PORT_DIPSETTING(0x0004, "Separate")
	PORT_DIPSETTING(0x0000, "Composite")
	PORT_DIPNAME(0x0008, 0x0008, "Monitor") PORT_DIPLOCATION("SW:4")
	PORT_DIPSETTING(0x0008, "31 kHz")
	PORT_DIPSETTING(0x0000, "15 kHz")
	PORT_DIPNAME(0x0010, 0x0010, "JAMMA Harness") PORT_DIPLOCATION("SW:5")
	PORT_DIPSETTING(0x0010, "Standard")
	PORT_DIPSETTING(0x0000, "Mahjong")
	PORT_DIPNAME(0x0020, 0x0020, "Unknown")
	PORT_DIPSETTING(0x0020, DEF_STR(Off))
	PORT_DIPSETTING(0x0000, DEF_STR(On))
	PORT_BIT(0xffffffc0, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

static struct mips3_config y2_cpu_config =
{
	32768, 32768, 0
};
static MACHINE_DRIVER_START(system_board_y2)
	MDRV_CPU_ADD(VR5500LE, 266666666)
	MDRV_CPU_CONFIG(y2_cpu_config)
	MDRV_CPU_VBLANK_INT(y2_inputs, 1)
	MDRV_CPU_PROGRAM_MAP(y2_map, 0)
	MDRV_MACHINE_START(y2)
	MDRV_MACHINE_RESET(y2)
	MDRV_NVRAM_HANDLER(y2)
	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(794, 525)
	MDRV_VISIBLE_AREA(0, 639, 0, 479)
	MDRV_PALETTE_LENGTH(256)
	MDRV_VIDEO_START(y2)
	MDRV_VIDEO_UPDATE(y2)
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(roland_rpp324_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END
#define SYSTEM_Y2_FPGA_BITSTREAM \
	ROM_REGION(0x200000, REGION_USER3, 0) \
	ROM_LOAD("system_y2_m25p40.u801", 0x00000, 0x80000, CRC(2b19f490) SHA1(b6a0482926d02fb5bb9a2c05ffdba6a2347fe658))

ROM_START(systemy2)
	SYSTEM_Y2_FPGA_BITSTREAM
	ROM_REGION(0x8000000, REGION_SOUND1, ROMREGION_ERASE00)
	ROM_REGION(0x1000, REGION_USER1, ROMREGION_ERASE00)
	ROM_REGION(0x1000, REGION_USER2, ROMREGION_ERASE00)
ROM_END

ROM_START(kof2002um)
	SYSTEM_Y2_FPGA_BITSTREAM

	ROM_REGION(0x8000000, REGION_SOUND1, 0)
	ROM_LOAD("s29gl01gp11fcr2.u103", 0x0000000, 0x8000000, CRC(722cbad1) SHA1(0292be12255ee4bd586166a3f5cd108c5453295b))

	ROM_REGION(0x42000000, REGION_USER1, 0)
	ROM_LOAD("nand08gw3b2cn6.u101", 0x00000000, 0x42000000, CRC(ddeebb49) SHA1(6907205a0e0b69e2b37528f71647c70b4dd9e0f2))
	ROM_REGION(0x42000000, REGION_USER2, 0)
	ROM_LOAD("nand08gw3b2cn6.u102", 0x00000000, 0x42000000, CRC(ac2dc586) SHA1(5168b4c0c6343b6c040a206da04fa7cdbc3b35b9))
ROM_END

ROM_START(kof2002umj)
	SYSTEM_Y2_FPGA_BITSTREAM

	ROM_REGION(0x8000000, REGION_SOUND1, 0)
	ROM_LOAD("s29gl01gp11fcr2.u103", 0x0000000, 0x8000000, CRC(916c9d68) SHA1(65c09f75b6a71b0d79a827c6829d1c05d8699a32))

	ROM_REGION(0x42000000, REGION_USER1, 0)
	ROM_LOAD("nand08gw3b2cn6.u101", 0x00000000, 0x42000000, CRC(46e03f1d) SHA1(62d8eeb7513e851bf11a26a84b5d310270f3fcf6))
	ROM_REGION(0x42000000, REGION_USER2, 0)
	ROM_LOAD("nand08gw3b2cn6.u102", 0x00000000, 0x42000000, CRC(db931dca) SHA1(1b1fc88732944e9ede09e584c7b07e28a59df3e2))
ROM_END

ROM_START(higurashi)
	SYSTEM_Y2_FPGA_BITSTREAM

	ROM_REGION(0x10000000, REGION_SOUND1, 0)
	ROM_LOAD("s29gl01gp11tfcr2.u103", 0x0000000, 0x8000000, CRC(1a20bb8b) SHA1(49beb0c9d3549355b55192ba4a24e3f06b750038))
	ROM_LOAD("s29gl01gp11tfcr2.u104", 0x8000000, 0x8000000, CRC(ea7a4ba4) SHA1(bd801eb4b21ee1bade906a4faa172cb7eb0fd5ac))

	ROM_REGION(0x42000000, REGION_USER1, 0)
	ROM_LOAD("nand08gw3b2cn6.u101", 0x00000000, 0x42000000, CRC(a1968d7d) SHA1(53621cf9ebe6b428d56630705b16e00c14dc5be9))
	ROM_REGION(0x42000000, REGION_USER2, 0)
	ROM_LOAD("nand08gw3b2cn6.u102", 0x00000000, 0x42000000, CRC(6ba638bb) SHA1(3f92ceb5b486787e51ea7eaaa0cf49179034210e))
ROM_END

BIOS(2009, systemy2, 0, system_board_y2, system_board_y2, 0, ROT0, "SI Electronics", "System Board Y2", 0)
GAME(2009, kof2002um, systemy2, system_board_y2, system_board_y2, kof2002um, ROT0, "SNK Playmore / New Channel", "The King of Fighters - Fuchou Zhi Lu (Chinese/English)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(2009, kof2002umj, kof2002um, system_board_y2, system_board_y2, kof2002umj, ROT0, "SNK Playmore", "The King of Fighters 2002 - Unlimited Match (Japanese/English)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)
GAME(2009, higurashi, systemy2, system_board_y2, system_board_y2, higurashi, ROT0, "AQ Interactive", "Higurashi no Naku Koro ni Jong (Japan)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)

