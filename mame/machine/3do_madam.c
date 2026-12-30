// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Wilbert Pol
/**
 * 3DO Madam address decoder, DMA and CEL engine.
 */
/*
 * Differences from MAME:
 * Use direct RAM DMA, the legacy timers and 32-bit memory handlers. Pixel
 * decoder tuples are C structures and the fixed CEL buffer is allocated at start.
 * CELs with a step between one and two pixels fill the screen pixels up to the
 * next source pixel, otherwise the truncated positions leave uncovered lines
 * (black lines over the orbatak floor).
 */
#include "includes/3do.h"
#include <math.h>
#define BITS(x, n, w) (((x) >> (n)) & ((1U << (w)) - 1))
#undef COMBINE_DATA
#define COMBINE_DATA(p) (*(p) = (*(p) & ~mem_mask) | (data & mem_mask))
#undef ACCESSING_BITS_0_7
#undef ACCESSING_BITS_8_15
#undef ACCESSING_BITS_0_15
#undef ACCESSING_BITS_16_31
#define ACCESSING_BITS_0_7 (mem_mask & 0xff)
#define ACCESSING_BITS_8_15 (mem_mask & 0xff00)
#define ACCESSING_BITS_0_15 (mem_mask & 0xffff)
#define ACCESSING_BITS_16_31 (mem_mask & 0xffff0000)

typedef struct { u32 v0, v1; } tuple2;
typedef struct { u8 v0, v1, v2; } tuple3;
typedef struct { u8 v0, v1, v2, v3; } tuple4;
static uint32_t m_revision;
static uint32_t m_msysbits;
static uint32_t m_mctl;
static uint32_t m_sltime;
static uint32_t m_abortbits;
static uint32_t m_privbits;
static uint32_t m_statbits;
static uint32_t m_diag;
static uint32_t m_ccobctl0;
static uint32_t m_ppmpc;
static uint32_t m_regctl0;
static uint32_t m_regctl1;
static uint32_t m_regctl2;
static uint32_t m_regctl3;
static uint32_t m_xyposh;
static uint32_t m_xyposl;
static uint32_t m_linedxyh;
static uint32_t m_linedxyl;
static uint32_t m_dxyh;
static uint32_t m_dxyl;
static uint32_t m_ddxyh;
static uint32_t m_ddxyl;
static uint32_t m_pip[16];
static uint32_t m_fence[4];
static uint32_t m_mmu[64];
static uint32_t m_dma[32][4];
static s32 m_mult[40];
static uint32_t m_mult_control;
static uint32_t m_mult_status;
enum {
	DMA_RAM_TO_DSPP0 = 0,
	DMA_RAM_TO_DSPP1,
	DMA_RAM_TO_DSPP2,
	DMA_RAM_TO_DSPP3,
	DMA_RAM_TO_DSPP4,
	DMA_RAM_TO_DSPP5,
	DMA_RAM_TO_DSPP6,
	DMA_RAM_TO_DSPP7,
	DMA_RAM_TO_DSPP8,
	DMA_RAM_TO_DSPP9,
	DMA_RAM_TO_DSPP10,
	DMA_RAM_TO_DSPP11,
	DMA_RAM_TO_DSPP12,

	DMA_RAM_TO_UNCLE,
	DMA_RAM_TO_EXTERNAL,
	DMA_RAM_TO_DSPP_NSTACK,

	DMA_DSPP_TO_RAM0,
	DMA_DSPP_TO_RAM1,
	DMA_DSPP_TO_RAM2,
	DMA_DSPP_TO_RAM3,

	DMA_EXP0,
	DMA_UNCLE_TO_RAM,
	DMA_EXTERNAL_TO_RAM,

	DMA_CONTROL_PORT,
	DMA_CLUT_MID,
	DMA_VIDEO_MID,
	DMA_CEL_CONTROL,
	DMA_CEL_DATA,

	DMA_COMMAND_GRABBER,
	DMA_FRAME_GRABBER
};

static u16 m_display_hclocks;
static struct {
	u32 address;
	u16 scanlines;
	u16 modulo;
	u32 fb_address;
	bool fetch;
	u16 y_dest;
	u16 y_src;
	u32 link;
	bool video_dma;
} m_vdlp;
enum cel_state_t {
	IDLE,
	FETCH_PARAMS,
	DECOMPRESS,
	DRAW
};
static struct {
	u16 v_output_force_high, v_output_mask;

	u8 v_output_bit;

	bool ascall;
} m_cel_master_sw;
enum { PACKED_PITCH = 0x400 };
enum { CEL_TRANSPARENT = 1 << 31 };
enum { CEL_AMV_SHIFT = 16 };
static struct {
	enum cel_state_t state;
	u32 address;
	u32 current_ccb;
	bool skip, last, ccbpre, packed, bgnd, useav, pxor;
	bool plutpos;
	u8 pluta;
	u32 next_ptr;
	u32 source_ptr;
	u32 plut_ptr;
	double xpos, ypos;
	double hdx, hdy, vdx, vdy;
	double hddx, hddy;
	u32 pixc, pre0, pre1;
	u8 pixc_1s[2];
	u8 pixc_ms[2];
	u8 pixc_mf[2];
	u8 pixc_df[2];
	u8 pixc_2s[2];
	u8 pixc_av[2];
	u8 pixc_2d[2];
	u32 pover_force_high, pover_mask;

	u32* buffer;
} m_cel;
static struct {
	u16 fb_pitch[2];
	u16 xclip, yclip;
} m_regis;

static u32 mctl_r(void);
static void mctl_w(offs_t offset, u32 data, u32 mem_mask);

static u32 regctl0_r(void);
static void regctl0_w(offs_t offset, u32 data, u32 mem_mask);
static void mult_start_process_w(offs_t offset, u32 data, u32 mem_mask);
static void cel_start_w(offs_t offset, u32 data, u32 mem_mask);
static void cel_stop_w(offs_t offset, u32 data, u32 mem_mask);
static void cel_continue_w(offs_t offset, u32 data, u32 mem_mask);
static void ccobctl0_w(offs_t offset, u32 data, u32 mem_mask);

static u32 cel_decompress(void);

typedef u32 (*get_pixel_func)(int x, int y, u16 woffset);
static u32 get_pixel_invalid(int x, int y, u16 woffset);
static u32 get_pixel_0bpp_coded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_1bpp_coded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_2bpp_coded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_4bpp_coded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_6bpp_coded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_8bpp_coded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_8bpp_uncoded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_16bpp_uncoded_lrform0(int x, int y, u16 woffset);
static u32 get_pixel_16bpp_uncoded_lrform1(int x, int y, u16 woffset);
static u32 get_pixel_packed(int x, int y, u16 woffset);

typedef u16 (*get_woffset_func)(u32 ptr);
static u16 get_woffset8(u32 ptr);
static u16 get_woffset10(u32 ptr);
static tuple2 fetch_byte(u32 ptr, u8 frac);

typedef tuple2 (*fetch_rle_func)(u32 ptr, u8 frac);
static tuple2 get_unemulated(u32 ptr, u8 frac);
static tuple2 get_coded_1bpp(u32 ptr, u8 frac);
static tuple2 get_coded_2bpp(u32 ptr, u8 frac);
static tuple2 get_coded_4bpp(u32 ptr, u8 frac);
static tuple2 get_coded_6bpp(u32 ptr, u8 frac);
static tuple2 get_coded_8bpp(u32 ptr, u8 frac);
static tuple2 get_uncoded_8bpp(u32 ptr, u8 frac);
static tuple2 get_coded_16bpp(u32 ptr, u8 frac);
static tuple2 get_uncoded_16bpp(u32 ptr, u8 frac);
static bool check_y_clip_normal(int ypos);
static bool check_x_clip_normal(int xpos);
static u16 get_fb_pixel(int xpos, int ypos);
static void set_fb_pixel(int xpos, int ypos, u16 pix_data);
static tuple3 convert_cel_primary_source(u32 cel_data, bool p_mode);
static tuple3 convert_secondary_source(u16 pix_data, bool p_mode);
static tuple3 convert_fb_primary_source(u16 fb_data, u32 cel_data, bool p_mode);

typedef tuple4 (*pixc_ms_func)(u32 cel_data, bool p_mode);
static tuple4 pixc_ms_0(u32 cel_data, bool p_mode);
static tuple4 pixc_ms_1(u32 cel_data, bool p_mode);
static tuple4 pixc_ms_2(u32 cel_data, bool p_mode);
static tuple4 pixc_ms_3(u32 cel_data, bool p_mode);

typedef u16 (*pixc_mix_func)(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_cel_0(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_cel_ccb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_cel_fb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_cel_cel(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_fb_0(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_fb_ccb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_fb_fb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);
static u16 pixc_fb_cel(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode);

typedef u16 (*pixc_math_func)(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s);
static u16 pixc_math_normal(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s);
static u16 pixc_math_useav(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s);
static u16 pixc_math_pxor(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s);

typedef u16 (*vh_interpolate_func)(int xpos, int ypos, u16 cel_data, u16 pix_data);
static u16 vh_interpolate_subposition(int xpos, int ypos, u16 cel_data, u16 pix_data);
static u16 vh_interpolate_plut(int xpos, int ypos, u16 cel_data, u16 pix_data);

static const pixc_ms_func pixc_ms_table[4];
static const pixc_mix_func pixc_mix_table[8];
static const pixc_math_func pixc_math_table[4];
static const vh_interpolate_func vh_interpolate_table[2];
static const get_woffset_func get_woffset_table[2];
static const fetch_rle_func fetch_rle_table[16];
static const get_pixel_func get_pixel_table[32 + 1];
static mame_timer* m_dma_exp_timer, * m_dma_playerbus_timer, * m_cel_timer;
static bool m_dma_exp_enable;
static void dma_exp_cb(int param);
static void dma_playerbus_cb(int param);
static void cel_tick_cb(int param);
static u32 dspp_dma_read(offs_t offset) { return dspp_host_dma_r(offset >> 2, offset & 3); }
static void dspp_dma_write(offs_t offset, u32 data) { dspp_host_dma_w(offset >> 2, offset & 3, data); }
void madam_start(void)
{
	m_revision = 0x01020200;
	m_msysbits = 0x51;
	m_display_hclocks = 320;
	m_dma_exp_timer = timer_alloc(dma_exp_cb);
	m_dma_playerbus_timer = timer_alloc(dma_playerbus_cb);
	m_cel_timer = timer_alloc(cel_tick_cb);
	m_cel.buffer = auto_malloc(PACKED_PITCH * 0x800 * sizeof(u32));
	three_do_memory_config(m_msysbits & 0x7f);
}

void madam_reset(void)
{
	m_vdlp.address = 0x200000;
	m_mctl = 0;
	m_cel.state = IDLE;
	m_statbits = 0;
	m_dma_exp_enable = false;
	clio_arm_ctl(1);
	timer_adjust(m_dma_exp_timer, TIME_NEVER, 0, 0);
	timer_adjust(m_dma_playerbus_timer, TIME_NEVER, 0, 0);
	timer_adjust(m_cel_timer, TIME_NEVER, 0, 0);
	for (unsigned i = 0; i < PACKED_PITCH * 0x800; ++i) m_cel.buffer[i] = CEL_TRANSPARENT;
	memset(m_mult, 0, sizeof(m_mult));
}

void madam_abort(u32 bits) { m_abortbits |= bits; }

READ32_HANDLER(madam_r)
{
	const offs_t word = offset;
	mem_mask = ~mem_mask;
	if (word == 0x0) {
		return m_revision;
	}

	if (word == 0x1) {
		return m_msysbits;
	}

	if (word == 0x2) {
		return mctl_r();
	}

	if (word == 0x3) {
		return m_sltime;
	}

	if (word == 0x8) {
		return m_abortbits;
	}

	if (word == 0x9) {
		return m_privbits;
	}

	if (word == 0xa) {
		return m_statbits;
	}

	if (word == 0x10) {
		return m_diag;
	}

	if (word == 0x44) {
		return m_ccobctl0;
	}

	if (word == 0x48) {
		return m_ppmpc;
	}

	if (word == 0x4c) {
		return regctl0_r();
	}

	if (word == 0x4d) {
		return m_regctl1;
	}

	if (word == 0x4e) {
		return m_regctl2;
	}

	if (word == 0x4f) {
		return m_regctl3;
	}

	if (word == 0x50) {
		return m_xyposh;
	}

	if (word == 0x51) {
		return m_xyposl;
	}

	if (word == 0x52) {
		return m_linedxyh;
	}

	if (word == 0x53) {
		return m_linedxyl;
	}

	if (word == 0x54) {
		return m_dxyh;
	}

	if (word == 0x55) {
		return m_dxyl;
	}

	if (word == 0x56) {
		return m_ddxyh;
	}

	if (word == 0x57) {
		return m_ddxyl;
	}

	if (word >= 0x60 && word <= 0x7f) {
		offs_t offset = word - 0x60;
		const u16 reg = offset >> 1;
		if (offset & 1)
			return m_pip[reg & 0x0f] >> 16;

		return m_pip[reg & 0x0f] & 0xffff;
	}

	if (word >= 0x8c && word <= 0x8f) {
		offs_t offset = word - 0x8c;
		const u16 reg = offset >> 1;
		if (offset & 1)
			return m_fence[reg] >> 16;

		return m_fence[reg] & 0xffff;
	}

	if (word >= 0x9c && word <= 0x9f) {
		offs_t offset = word - 0x9c;
		const u16 reg = offset >> 1;
		if (offset & 1)
			return m_fence[reg | 2] >> 16;

		return m_fence[reg | 2] & 0xffff;
	}

	if (word >= 0xc0 && word <= 0xff) {
		offs_t offset = word - 0xc0;
		return m_mmu[offset & 0x3f];
	}

	if (word >= 0x100 && word <= 0x17f) {
		offs_t offset = word - 0x100;
		const u16 channel = (offset >> 2) & 0x1f;
		const u8 reg = offset & 3;
		if (channel <= DMA_RAM_TO_DSPP12 || (channel >= DMA_DSPP_TO_RAM0 && channel <= DMA_DSPP_TO_RAM3))
			return dspp_dma_read(offset & 0x7f) & 0x3ffffc;
		return m_dma[channel][reg] & 0x3ffffc;
	}

	if (word >= 0x180 && word <= 0x1a7) {
		offs_t offset = word - 0x180;

		return m_mult[offset & 0x3f];
	}

	if (word == 0x1fc) {
		return m_mult_control;
	}

	if (word == 0x1fe) {
		return m_mult_status;
	}
	return 0;
}

WRITE32_HANDLER(madam_w)
{
	const offs_t word = offset;
	mem_mask = ~mem_mask;
	if (word == 0x0) {
		return;
	}

	if (word == 0x1) {
		const u8 old_config = (m_msysbits & 0x7f);
		COMBINE_DATA(&m_msysbits);
		if ((m_msysbits & 0x7f) != old_config)
			three_do_memory_config((m_msysbits & 0x7f));
		return;
	}

	if (word == 0x2) {
		offs_t offset = word - 0x2;
		mctl_w(offset, data, mem_mask);
		return;
	}

	if (word == 0x3) {
		COMBINE_DATA(&m_sltime);
		return;
	}

	if (word == 0x8) {
		COMBINE_DATA(&m_abortbits);
		return;
	}

	if (word == 0x9) {
		COMBINE_DATA(&m_privbits);
		return;
	}

	if (word == 0xa) {
		COMBINE_DATA(&m_statbits);
		return;
	}

	if (word == 0x10) {
		m_diag = 1;
		return;
	}

	if (word == 0x40) {
		offs_t offset = word - 0x40;
		cel_start_w(offset, data, mem_mask);
		return;
	}

	if (word == 0x41) {
		offs_t offset = word - 0x41;
		cel_stop_w(offset, data, mem_mask);
		return;
	}

	if (word == 0x42) {
		offs_t offset = word - 0x42;
		cel_continue_w(offset, data, mem_mask);
		return;
	}

	if (word == 0x44) {
		offs_t offset = word - 0x44;
		ccobctl0_w(offset, data, mem_mask);
		return;
	}

	if (word == 0x48) {
		COMBINE_DATA(&m_ppmpc);
		return;
	}

	if (word == 0x4c) {
		offs_t offset = word - 0x4c;
		regctl0_w(offset, data, mem_mask);
		return;
	}

	if (word == 0x4d) {
		COMBINE_DATA(&m_regctl1);
		m_regis.xclip = m_regctl1 & 0xffff;
		m_regis.yclip = m_regctl1 >> 16;
		return;
	}

	if (word == 0x4e) {
		COMBINE_DATA(&m_regctl2);
		return;
	}

	if (word == 0x4f) {
		COMBINE_DATA(&m_regctl3);
		return;
	}

	if (word == 0x50) {
		COMBINE_DATA(&m_xyposh);
		return;
	}

	if (word == 0x51) {
		COMBINE_DATA(&m_xyposl);
		return;
	}

	if (word == 0x52) {
		COMBINE_DATA(&m_linedxyh);
		return;
	}

	if (word == 0x53) {
		COMBINE_DATA(&m_linedxyl);
		return;
	}

	if (word == 0x54) {
		COMBINE_DATA(&m_dxyh);
		return;
	}

	if (word == 0x55) {
		COMBINE_DATA(&m_dxyl);
		return;
	}

	if (word == 0x56) {
		COMBINE_DATA(&m_ddxyh);
		return;
	}

	if (word == 0x57) {
		COMBINE_DATA(&m_ddxyl);
		return;
	}

	if (word >= 0x60 && word <= 0x7f) {
		offs_t offset = word - 0x60;
		if (offset & 0x10) {
			return;
		}

		COMBINE_DATA(&m_pip[offset & 0xf]);
		return;
	}

	if (word >= 0x86 && word <= 0x87) {
		offs_t offset = word - 0x86;

		COMBINE_DATA(&m_fence[offset]);
		return;
	}

	if (word >= 0x8e && word <= 0x8f) {
		offs_t offset = word - 0x8e;

		COMBINE_DATA(&m_fence[offset | 2]);
		return;
	}

	if (word >= 0xc0 && word <= 0xff) {
		offs_t offset = word - 0xc0;

		COMBINE_DATA(&m_mmu[offset & 0x3f]);
		return;
	}

	if (word >= 0x100 && word <= 0x17f) {
		offs_t offset = word - 0x100;
		const u16 channel = (offset >> 2) & 0x1f;
		const u8 reg = offset & 3;

		if (channel <= DMA_RAM_TO_DSPP12 || (channel >= DMA_DSPP_TO_RAM0 && channel <= DMA_DSPP_TO_RAM3)) {
			dspp_dma_write(offset & 0x7f, data & 0x3ffffc);
			return;
		}
		COMBINE_DATA(&m_dma[channel][reg]);

		m_dma[channel][reg] &= 0x3ffffc;
		return;
	}

	if (word >= 0x180 && word <= 0x1a7) {
		offs_t offset = word - 0x180;

		COMBINE_DATA(&m_mult[offset & 0x3f]);
		return;
	}

	if (word == 0x1fc) {
		m_mult_control |= data;

		return;
	}

	if (word == 0x1fd) {
		m_mult_control &= ~data;
		return;
	}

	if (word == 0x1ff) {
		offs_t offset = word - 0x1ff;
		mult_start_process_w(offset, data, mem_mask);
		return;
	}
}

static u32 mctl_r()
{
	return m_mctl;
}

static void mctl_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (ACCESSING_BITS_8_15) {
		if (!BIT(m_mctl, 15) && BIT(data, 15)) {
			timer_adjust(m_dma_playerbus_timer, (2) / (double)(THREE_DO_CLOCK), 0, 0);

			for (int i = 0; i < 3; i++)
				three_do_dma_write32(m_dma[DMA_CONTROL_PORT][2] + (i + 1) * 4, three_do_playerbus_read(i));
		}
		if (BIT(m_mctl, 15) && !BIT(data, 15)) {
			timer_adjust(m_dma_playerbus_timer, TIME_NEVER, 0, 0);
		}

		amy_dac_enable(!!BIT(data, 13));
	}

	COMBINE_DATA(&m_mctl);
}

static void dma_playerbus_cb(int param)
{
	if (!BIT(m_mctl, 15))
		return;

	u32 count = m_dma[DMA_CONTROL_PORT][1];

	if (BIT(count, 31)) {
		m_mctl &= ~(1 << 15);
		clio_dply(1);
		timer_adjust(m_dma_playerbus_timer, TIME_NEVER, 0, 0);
		return;
	}

	u32 src = m_dma[DMA_CONTROL_PORT][2];
	u32 dst = m_dma[DMA_CONTROL_PORT][0];

	const u32 data = three_do_dma_read32(src);
	three_do_dma_write32(dst, data);

	count -= 4;
	src += 4;
	dst += 4;
	m_dma[DMA_CONTROL_PORT][0] = dst;
	m_dma[DMA_CONTROL_PORT][1] = count;
	m_dma[DMA_CONTROL_PORT][2] = src;

	timer_adjust(m_dma_playerbus_timer, (2) / (double)(THREE_DO_CLOCK), 0, 0);
}

void madam_exp_dma_req(int state)
{
	m_dma_exp_enable = state;
	clio_dexp(0);
	if (state) {
		clio_arm_ctl(0);
		timer_adjust(m_dma_exp_timer, (8) / (double)(THREE_DO_CLOCK), 0, 0);
	} else {
		clio_arm_ctl(1);
		timer_adjust(m_dma_exp_timer, TIME_NEVER, 0, 0);
	}
}

static void dma_exp_cb(int param)
{
	if (!m_dma_exp_enable) {
		return;
	}

	u32 count = m_dma[DMA_EXP0][1];

	if (BIT(count, 31)) {
		m_dma_exp_enable = false;
		clio_arm_ctl(1);
		clio_dexp(1);
		timer_adjust(m_dma_exp_timer, TIME_NEVER, 0, 0);
		return;
	}

	u32 dst = m_dma[DMA_EXP0][0];

	u32 data = 0;
	for (int i = 0; i < 4; ++i) data = (data << 8) | cr560b_dma_read();

	three_do_dma_write32(dst, data);

	count -= 4;
	dst += 4;
	m_dma[DMA_EXP0][0] = dst;
	m_dma[DMA_EXP0][1] = count;

	timer_adjust(m_dma_exp_timer, (8) / (double)(THREE_DO_CLOCK), 0, 0);
}

void madam_vdlp_start(int state)
{
	if (state || !BIT(m_mctl, 14)) {
		m_vdlp.fetch = false;
		return;
	}

	m_vdlp.address = m_dma[DMA_CLUT_MID][0];
	m_vdlp.scanlines = 0;
	m_vdlp.fetch = true;
	m_vdlp.y_dest = 6;
}

void madam_vdlp_continue(int state)
{
	if (!state || !BIT(m_mctl, 14) || !m_vdlp.fetch)
		return;

	for (int hops = 0; m_vdlp.scanlines == 0; hops++) {
		if (hops >= 16) {
			m_vdlp.fetch = false;

			return;
		}

		if (!(m_vdlp.address & 0x200000)) {
			m_vdlp.fetch = false;

			return;
		}

		const u32 control_word = three_do_dma_read32(m_vdlp.address);

		m_vdlp.scanlines = (control_word & 0x1ff);

		const u16 clut_words = MIN((control_word >> 9) & 0x3f, 34) << 2;
		static const u16 modulo_values[8] = { 320, 384, 512, 640, 1024, 1, 1, 1 };
		m_vdlp.modulo = modulo_values[(control_word >> 23) & 7] >> 1;
		if (m_vdlp.modulo == 0) {
			m_vdlp.fetch = false;
			logerror("3do_madam.cpp: undocumented modulo fetch %08x", (control_word >> 23) & 7);
			return;
		}

		const bool current_fb = !!BIT(control_word, 16);
		m_vdlp.video_dma = !!BIT(control_word, 21);

		if (current_fb) {
			m_vdlp.fb_address = three_do_dma_read32(m_vdlp.address + 0x04);
		}

		for (int c = 0; c < clut_words; c += 4)
			amy_clut_write(three_do_dma_read32(m_vdlp.address + 0x10 + c));

		m_vdlp.link = three_do_dma_read32(m_vdlp.address + 0x0c);

		m_vdlp.y_src = (m_vdlp.fb_address & 2) >> 1;

		if (m_vdlp.scanlines == 0)
			m_vdlp.address = m_vdlp.link;
	}

	if (m_vdlp.video_dma) {
		u32 y_base = (m_vdlp.y_src & ~1) * (m_vdlp.modulo);
		u8 shift = (~m_vdlp.y_src & 1) * 16;
		for (int x = 0; x < m_display_hclocks; x++) {
			const u32 dot = three_do_dma_read32(m_vdlp.fb_address + ((x + y_base) << 2));
			amy_pixel_xfer(x, m_vdlp.y_dest, dot >> shift);
		}
	} else
		amy_blank_line(m_vdlp.y_dest);

	m_vdlp.scanlines--;
	m_vdlp.y_dest++;
	m_vdlp.y_src++;
	if (m_vdlp.scanlines == 0) {
		m_vdlp.address = m_vdlp.link;
	}
}

static u32 regctl0_r()
{
	return m_regctl0;
}

static void regctl0_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (ACCESSING_BITS_0_15 && data != m_regctl0) {
		COMBINE_DATA(&m_regctl0);
		for (int i = 0; i < 2; i++) {
			const u8 bit_base = i << 8;
			u16 g1 = 0, g2 = 0;
			bool illegal = false;
			switch ((m_regctl0 >> bit_base) & 0xf) {
			case 0x00 :  break;
			case 0x01 :  g1 += 32; break;
			case 0x04 :  g1 += 256; break;
			case 0x08 :  g1 += 1024; break;
			default :    illegal = true; break;
			}

			switch ((m_regctl0 >> bit_base) & 0xf0) {
			case 0x00 :  break;
			case 0x10 :  g2 += 64; break;
			case 0x20 :  g2 += 128; break;
			case 0x40 :  g2 += 256; break;
			default :    illegal = true; break;
			}

			if (illegal) {
				logerror("3do_madam.cpp: illegal regctl0 setup %04x", m_regctl0);
				return;
			}

			m_regis.fb_pitch[i] = (g1 + g2) >> 1;
		}
	}
}

static void cel_start_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_cel.state = FETCH_PARAMS;

	m_cel.address = m_dma[DMA_CEL_CONTROL][1];

	m_statbits |= 1 << 4;
	m_statbits &= ~(1 << 6);

	m_cel.next_ptr = 0;
	timer_adjust(m_cel_timer, (1) / (double)(THREE_DO_CLOCK), 0, 0);
}

static void cel_stop_w(offs_t offset, u32 data, u32 mem_mask)
{
	m_cel.state = IDLE;
	m_statbits &= ~(1 << 4);
	timer_adjust(m_cel_timer, TIME_NEVER, 0, 0);
}

static void cel_continue_w(offs_t offset, u32 data, u32 mem_mask)
{
}

static void ccobctl0_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (ACCESSING_BITS_16_31 && data != m_ccobctl0) {
		const u8 b15pos = BITS(data, 30, 2);
		const u8 b0pos = BITS(data, 28, 2);

		m_cel_master_sw.v_output_force_high = b15pos == 1 ? 1 : 0;
		m_cel_master_sw.v_output_mask = b15pos == 0 ? 0 : 1;

		const bool swaphv = BIT(data, 27);
		m_cel_master_sw.v_output_bit = swaphv ? 0 : 15;

		m_cel_master_sw.ascall = BIT(data, 26);
	}
	COMBINE_DATA(&m_ccobctl0);
}

static void cel_tick_cb(int param)
{
	u32 tick_time;

	switch (m_cel.state) {
	case IDLE :
		break;
	case FETCH_PARAMS :
	{
		tick_time = 1;

		m_cel.current_ccb = three_do_dma_read32(m_cel.address);

		m_cel.skip = !!BIT(m_cel.current_ccb, 31);
		m_cel.last = !!BIT(m_cel.current_ccb, 30);
		const bool npabs = !!BIT(m_cel.current_ccb, 29);

		const u32 next_addr = three_do_dma_read32(m_cel.address + 0x04);

		if (npabs)
			m_cel.next_ptr = next_addr;
		else {
			m_cel.next_ptr = m_cel.address + (s32)next_addr + 8;
		}

		if (!m_cel.last && (!m_cel.next_ptr || m_cel.next_ptr & ~0x3FFFFF)) {
			m_cel.last = 1;
		}

		if (m_cel.skip && m_cel.last) {
			m_statbits |= (1 << 6);
			cel_stop_w(0, 0, 0xffffffff);
			return;
		} else if (m_cel.skip) {
			m_cel.state = FETCH_PARAMS;
			m_cel.address = m_cel.next_ptr;
			timer_adjust(m_cel_timer, (1 * 2) / (double)(THREE_DO_CLOCK), 0, 0);
			return;
		} else if (!m_cel.last) {
			tick_time += 1;
		}

		const bool spabs = !!BIT(m_cel.current_ccb, 28);
		const bool ppabs = !!BIT(m_cel.current_ccb, 27);
		const bool ldsize = !!BIT(m_cel.current_ccb, 26);
		const bool ldprs = !!BIT(m_cel.current_ccb, 25);
		const bool ldpixc = !!BIT(m_cel.current_ccb, 24);

		const bool ldplut = !!BIT(m_cel.current_ccb, 23);
		m_cel.ccbpre = !!BIT(m_cel.current_ccb, 22);
		const bool yoxy = !!BIT(m_cel.current_ccb, 21);

		m_cel.pxor = !!BIT(m_cel.current_ccb, 11);
		m_cel.useav = !!BIT(m_cel.current_ccb, 10);
		m_cel.packed = !!BIT(m_cel.current_ccb, 9);

		m_cel.bgnd = !!BIT(m_cel.current_ccb, 5);
		m_cel.pluta = (m_cel.current_ccb & 0xe);

		const u8 pover = (m_cel.current_ccb & 0x180) >> 7;

		m_cel.plutpos = !!BIT(m_cel.current_ccb, 6);

		m_cel.pover_force_high = pover == 3 ? 0x00008000 : 0x00000000;
		m_cel.pover_mask = pover == 2 ? 0xffff7fff : 0xffffffff;

		if (m_cel.pluta)
			logerror("3do_madam.cpp: unsupported PLUTA CEL %d", m_cel.pluta);

		const u32 source_addr = three_do_dma_read32(m_cel.address + 0x08);
		if (spabs)
			m_cel.source_ptr = source_addr;
		else {
			m_cel.source_ptr = m_cel.address + (s32)source_addr + 0xc;
		}
		tick_time++;

		if (ldplut) {
			const u32 plut_addr = three_do_dma_read32(m_cel.address + 0x0c);
			if (ppabs)
				m_cel.plut_ptr = plut_addr;
			else {
				m_cel.plut_ptr = m_cel.address + (s32)plut_addr + 0x10;
			}

			tick_time++;
		}

		if (yoxy) {
			const s32 xpos = (s32)(three_do_dma_read32(m_cel.address + 0x10));
			const s32 ypos = (s32)(three_do_dma_read32(m_cel.address + 0x14));

			m_cel.xpos = (double)xpos / 65536.0;
			m_cel.ypos = (double)ypos / 65536.0;

			tick_time += 2;
		}

		u32 opt_base = 0x18;

		if (ldsize) {
			const s32 hdx = (s32)three_do_dma_read32(m_cel.address + opt_base + 0x00);
			const s32 hdy = (s32)three_do_dma_read32(m_cel.address + opt_base + 0x04);
			const s32 vdx = (s32)three_do_dma_read32(m_cel.address + opt_base + 0x08);
			const s32 vdy = (s32)three_do_dma_read32(m_cel.address + opt_base + 0x0c);
			m_cel.hdx = (double)hdx / 1048576.0;
			m_cel.hdy = (double)hdy / 1048576.0;
			m_cel.vdx = (double)vdx / 65536.0;
			m_cel.vdy = (double)vdy / 65536.0;

			tick_time += 4;
			opt_base += 0x10;
		}

		if (ldprs) {
			const s32 hddx = (s32)three_do_dma_read32(m_cel.address + opt_base + 0x00);
			const s32 hddy = (s32)three_do_dma_read32(m_cel.address + opt_base + 0x04);
			m_cel.hddx = (double)hddx / 1048576.0;
			m_cel.hddy = (double)hddy / 1048576.0;

			tick_time += 2;
			opt_base += 8;
		}

		if (ldpixc) {
			m_cel.pixc = three_do_dma_read32(m_cel.address + opt_base);
			tick_time += 1;

			const u8 df_table[4] = { 4, 1, 2, 3 };

			for (int i = 0; i < 2; i++) {
				const u8 nibble = i * 16;

				m_cel.pixc_1s[i] = BIT(m_cel.pixc, 15 + nibble);

				m_cel.pixc_ms[i] = BITS(m_cel.pixc, 13 + nibble, 2);

				m_cel.pixc_mf[i] = BITS(m_cel.pixc, 10 + nibble, 3) + 1;

				m_cel.pixc_df[i] = df_table[BITS(m_cel.pixc, 8 + nibble, 2)];

				m_cel.pixc_2s[i] = BITS(m_cel.pixc, 6 + nibble, 2);

				m_cel.pixc_av[i] = BITS(m_cel.pixc, 1 + nibble, 4);

				m_cel.pixc_2d[i] = BIT(m_cel.pixc, 0 + nibble);

				if (m_cel.useav && (m_cel.pixc_av[i] & 0x18) == 0x18)
					logerror("3do_madam.cpp: unemulated USEAV with PIXC AV[%d] SDV == 3", i);
			}

			opt_base += 4;
		}

		if (m_cel.ccbpre) {
			m_cel.pre0 = three_do_dma_read32(m_cel.address + opt_base);
			tick_time++;
			opt_base += 4;

			if (!m_cel.packed) {
				m_cel.pre1 = three_do_dma_read32(m_cel.address + opt_base);

				tick_time++;
				opt_base += 4;
			}

		} else {
			m_cel.pre0 = three_do_dma_read32(m_cel.source_ptr + 0x00);
			m_cel.source_ptr += 4;
			tick_time++;

			if (!m_cel.packed) {
				m_cel.pre1 = three_do_dma_read32(m_cel.source_ptr + 0x00);
				m_cel.source_ptr += 4;
				tick_time++;
			}
		}

		m_cel.state = m_cel.packed ? DECOMPRESS : DRAW;
		timer_adjust(m_cel_timer, (1 + (tick_time >> 2)) / (double)(THREE_DO_CLOCK), 0, 0);

		break;
	}
	case DECOMPRESS :
	{
		tick_time = cel_decompress();
		if (tick_time) {
			m_cel.state = DRAW;
			timer_adjust(m_cel_timer, (1 + (tick_time >> 2)) / (double)(THREE_DO_CLOCK), 0, 0);
		}
		break;
	}
	case DRAW :
	{
		tick_time = 1;

		const u16 vcnt = ((m_cel.pre0 >> 6) & 0x3ff) + 1;
		const bool uncoded = !!BIT(m_cel.pre0, 4);
		const u8 bpp = (m_cel.pre0 >> 0) & 0x7;
		static const char* const BPP_VALUES[8] = { "<0 reserved>", "1bpp", "2bpp", "4bpp", "6bpp", "8bpp", "16bpp", "<7 reserved>" };

		const u8 skipx = (m_cel.pre0 >> 24) & 0xf;

		const u16 woffset8 = ((m_cel.pre1 >> 24) & 0xff) + 2;
		const u16 woffset10 = ((m_cel.pre1 >> 16) & 0x3ff) + 2;

		const u16 woffset = bpp >= 5 ? woffset10 : woffset8;
		const bool lrform = !!BIT(m_cel.pre1, 11);
		const u16 tlhpcnt = ((m_cel.pre1 >> 0) & 0x7ff) + 1;

		const u8 actual_src_mode = m_cel.packed ? 32 : (bpp << 2) | (uncoded << 1) | lrform;

		{
			double actual_hdx = m_cel.hdx;
			double actual_hdy = m_cel.hdy;

			u8 pixc_mode_setting[2];

			pixc_mode_setting[0] = (m_cel.pixc_1s[0] << 2) | (m_cel.pixc_2s[0] << 0);
			pixc_mode_setting[1] = (m_cel.pixc_1s[1] << 2) | (m_cel.pixc_2s[1] << 0);

			const u8 op_mode = (m_cel.pxor << 1) | m_cel.useav;

			const double abs_hdx = fabs(m_cel.hdx);
			const double abs_vdy = fabs(m_cel.vdy);
			const bool projector_fill = (abs_hdx >= 2.0 || abs_vdy >= 2.0) && m_cel.hddx == 0.0 && m_cel.hddy == 0.0;

			const double proj_x_max = projector_fill ? MAX(abs_hdx, 1.0) : 0.0;
			const double proj_y_max = projector_fill ? MAX(abs_vdy, 1.0) : 0.0;

			const double proj_x_dir = m_cel.hdx >= 0.0 ? 1 : -1;
			const double proj_y_dir = m_cel.vdy >= 0.0 ? 1 : -1;

			/*
			 * With a step between one and two pixels the position of the
			 * source pixels sometimes advances by two, and the truncation
			 * leaves a line not covered by any of them. The orbatak floor
			 * has a vertical step of 1.011, which leaves black lines over
			 * the cleared frame. Fill up to the next source pixel instead.
			 */
			const bool gap_fill = !projector_fill && (abs_hdx > 1.0 || abs_vdy > 1.0);

			for (int y = 0; y < vcnt << lrform; y++) {
				for (int x = 0; x < tlhpcnt - skipx; x++) {
					int ypos = (s32)(m_cel.ypos + y * m_cel.vdy + x * actual_hdy);
					if (!check_y_clip_normal(ypos))
						continue;

					int xpos = (s32)(m_cel.xpos + x * actual_hdx + y * m_cel.vdx);
					if (!check_x_clip_normal(xpos))
						continue;

					u32 src_data = get_pixel_table[actual_src_mode](x + skipx, y, woffset);

					if ((!(src_data & 0x7fff) && !m_cel.bgnd) || src_data & CEL_TRANSPARENT)
						continue;

					src_data |= m_cel.pover_force_high;
					src_data &= m_cel.pover_mask;

					const bool p_mode = BIT(src_data, 15);
					const u8 pixc_mode = pixc_mode_setting[p_mode];

					u16 res_data = pixc_mix_table[pixc_mode](xpos, ypos, src_data, p_mode, op_mode);

					res_data = vh_interpolate_table[m_cel.plutpos](xpos, ypos, src_data, res_data);

					set_fb_pixel(xpos, ypos, res_data);

					if (gap_fill) {
						int ynext = (s32)(m_cel.ypos + (y + 1) * m_cel.vdy + x * actual_hdy);
						int xnext = (s32)(m_cel.xpos + (x + 1) * actual_hdx + y * m_cel.vdx);
						int ystep = ynext >= ypos ? 1 : -1;
						int xstep = xnext >= xpos ? 1 : -1;
						if (abs(ynext - ypos) < 2)
							ynext = ypos + ystep;
						if (abs(xnext - xpos) < 2)
							xnext = xpos + xstep;
						for (int ypos_i = ypos; ypos_i != ynext; ypos_i += ystep) {
							if (!check_y_clip_normal(ypos_i))
								continue;
							for (int xpos_i = xpos; xpos_i != xnext; xpos_i += xstep) {
								if ((xpos_i == xpos && ypos_i == ypos) || !check_x_clip_normal(xpos_i))
									continue;
								res_data = pixc_mix_table[pixc_mode](xpos_i, ypos_i, src_data, p_mode, op_mode);
								res_data = vh_interpolate_table[m_cel.plutpos](xpos_i, ypos_i, src_data, res_data);
								set_fb_pixel(xpos_i, ypos_i, res_data);
							}
						}
					}

					for (double yi = 0; yi < proj_y_max; yi += 1.0) {
						for (double xi = 0; xi < proj_x_max; xi += 1.0) {
							int ypos_i = (s32)(ypos + yi * proj_y_dir);
							if (!check_y_clip_normal(ypos_i))
								continue;

							int xpos_i = (s32)(xpos + xi * proj_x_dir);
							if (!check_x_clip_normal(xpos_i))
								continue;

							u16 res_data = pixc_mix_table[pixc_mode](xpos_i, ypos_i, src_data, p_mode, op_mode);

							res_data = vh_interpolate_table[m_cel.plutpos](xpos_i, ypos_i, src_data, res_data);

							set_fb_pixel(xpos_i, ypos_i, res_data);
						}
					}

					tick_time += 3;
				}

				actual_hdx += m_cel.hddx;
				actual_hdy += m_cel.hddy;
			}
		}

		if (m_cel.last) {
			m_statbits |= (1 << 6);
			cel_stop_w(0, 0, 0xffffffff);
		} else {
			m_cel.state = FETCH_PARAMS;
			m_cel.address = m_cel.next_ptr;
			timer_adjust(m_cel_timer, (1 + (tick_time >> 2)) / (double)(THREE_DO_CLOCK), 0, 0);
		}

		break;
	}
	}
}

static bool check_y_clip_normal(int ypos)
{
	return ypos == MIN(MAX(ypos, 0), m_regis.yclip);
}

static bool check_x_clip_normal(int xpos)
{
	return xpos == MIN(MAX(xpos, 0), m_regis.xclip);
}

static u16 get_fb_pixel(int xpos, int ypos)
{
	const u16 fb_pitch = m_regis.fb_pitch[0];

	u32 fb_address = m_regctl2;
	fb_address += ((ypos & ~1) * fb_pitch) << 2;
	fb_address += (xpos << 2);

	u32 dst_data = three_do_dma_read32(fb_address);
	u8 dst_shift = (~ypos & 1) * 16;
	return (dst_data >> dst_shift) & 0x7fff;
}

static void set_fb_pixel(int xpos, int ypos, u16 pix_data)
{
	const u16 fb_pitch = m_regis.fb_pitch[1];

	u32 dst_address = m_regctl3;
	dst_address += ((ypos & ~1) * fb_pitch) << 2;
	dst_address += (xpos << 2);

	u32 dst_data = three_do_dma_read32(dst_address);
	u8 dst_shift = (~ypos & 1) * 16;
	dst_data &= dst_shift ? 0xffff : 0xffff0000;

	three_do_dma_write32(dst_address, (pix_data << dst_shift) | dst_data);
}

static tuple3 convert_cel_primary_source(u32 cel_data, bool p_mode)
{
	u8 ms_mode = m_cel.pixc_ms[p_mode];
	s16 r = (cel_data & 0x7c00) >> 10;
	s16 g = (cel_data & 0x03e0) >> 5;
	s16 b = (cel_data & 0x001f) >> 0;

	u8 pmv_r, pmv_g, pmv_b, pdv;
	{ tuple4 value = pixc_ms_table[ms_mode](cel_data, p_mode); pmv_r = value.v0; pmv_g = value.v1; pmv_b = value.v2; pdv = value.v3; }
	const u8 sdv = m_cel.pixc_2d[p_mode];

	r = MIN(MAX((r * pmv_r) >> (pdv + sdv), 0), 0x1f);
	g = MIN(MAX((g * pmv_g) >> (pdv + sdv), 0), 0x1f);
	b = MIN(MAX((b * pmv_b) >> (pdv + sdv), 0), 0x1f);

	return (tuple3){ r, g, b };
}

static tuple3 convert_secondary_source(u16 pix_data, bool p_mode)
{
	const u8 sdv = m_cel.pixc_2d[p_mode];

	const u8 r = (pix_data & 0x7c00) >> (10 + sdv);
	const u8 g = (pix_data & 0x03e0) >> (5 + sdv);
	const u8 b = (pix_data & 0x001f) >> (0 + sdv);

	return (tuple3){ r, g, b };
}

static tuple3 convert_fb_primary_source(u16 fb_data, u32 cel_data, bool p_mode)
{
	const u8 ms_mode = m_cel.pixc_ms[p_mode];

	u8 pmv_r, pmv_g, pmv_b, pdv;
	{ tuple4 value = pixc_ms_table[ms_mode](cel_data, p_mode); pmv_r = value.v0; pmv_g = value.v1; pmv_b = value.v2; pdv = value.v3; }
	const u8 sdv = m_cel.pixc_2d[p_mode];

	s16 r = (fb_data & 0x7c00) >> 10;
	s16 g = (fb_data & 0x03e0) >> 5;
	s16 b = (fb_data & 0x001f) >> 0;

	r = MIN(MAX((r * pmv_r) >> (pdv + sdv), 0), 0x1f);
	g = MIN(MAX((g * pmv_g) >> (pdv + sdv), 0), 0x1f);
	b = MIN(MAX((b * pmv_b) >> (pdv + sdv), 0), 0x1f);

	return (tuple3){ r, g, b };
}

static const pixc_ms_func pixc_ms_table[4] =
{
	&pixc_ms_0,
	&pixc_ms_1,
	&pixc_ms_2,
	&pixc_ms_3
};

static tuple4 pixc_ms_0(u32 cel_data, bool p_mode)
{
	const u8 pmv = m_cel.pixc_mf[p_mode];
	const u8 pdv = m_cel.pixc_df[p_mode];

	return (tuple4){ pmv, pmv, pmv, pdv };
}

static tuple4 pixc_ms_1(u32 cel_data, bool p_mode)
{
	const u8 pdv = m_cel.pixc_df[p_mode];

	u16 amv_data = (cel_data >> CEL_AMV_SHIFT) & 0x1ff;

	const u8 r_amv = ((amv_data >> 6) & 7) + 1;
	const u8 g_amv = ((amv_data >> 3) & 7) + 1;
	const u8 b_amv = ((amv_data >> 0) & 7) + 1;

	return (tuple4){ r_amv, g_amv, b_amv, pdv };
}

static tuple4 pixc_ms_2(u32 cel_data, bool p_mode)
{
	const u8 pmv = (cel_data & 0x7) + 1;

	const u8 pdv = (cel_data >> 10) & 3;

	return (tuple4){ pmv, pmv, pmv, pdv };
}

static tuple4 pixc_ms_3(u32 cel_data, bool p_mode)
{
	const u8 pmv_r = ((cel_data >> 12) & 7) + 1;
	const u8 pmv_g = ((cel_data >> 7) & 7) + 1;
	const u8 pmv_b = ((cel_data >> 2) & 7) + 1;
	const u8 pdv = 2;

	return (tuple4){ pmv_r, pmv_g, pmv_b, pdv };
}

static const pixc_mix_func pixc_mix_table[8] =
{
	&pixc_cel_0,

	&pixc_cel_ccb,

	&pixc_cel_fb,

	&pixc_cel_cel,

	&pixc_fb_0,

	&pixc_fb_ccb,

	&pixc_fb_fb,

	&pixc_fb_cel
};

static u16 pixc_cel_0(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	{ tuple3 value = convert_cel_primary_source(cel_data, p_mode); r = value.v0; g = value.v1; b = value.v2; }

	if (!op_mode)
		return (r << 10) | (g << 5) | b;

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], 0, r, g, b, 0, 0, 0);
}

static u16 pixc_cel_ccb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	{ tuple3 value = convert_cel_primary_source(cel_data, p_mode); r = value.v0; g = value.v1; b = value.v2; }
	const u8 sdv = m_cel.pixc_2d[p_mode];
	const u8 av = m_cel.pixc_av[p_mode] >> sdv;

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], 0, r, g, b, av, av, av);
}

static u16 pixc_cel_fb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 cel_r, cel_g, cel_b;
	{ tuple3 value = convert_cel_primary_source(cel_data, p_mode); cel_r = value.v0; cel_g = value.v1; cel_b = value.v2; }

	u8 fb_r, fb_g, fb_b;
	{ tuple3 value = convert_secondary_source(get_fb_pixel(xpos, ypos), p_mode); fb_r = value.v0; fb_g = value.v1; fb_b = value.v2; }

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], !m_cel.pixc_2d[p_mode], cel_r, cel_g, cel_b, fb_r, fb_g, fb_b);
}

static u16 pixc_cel_cel(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r_1s, g_1s, b_1s;
	{ tuple3 value = convert_cel_primary_source(cel_data, p_mode); r_1s = value.v0; g_1s = value.v1; b_1s = value.v2; }
	u8 r_2s, g_2s, b_2s;
	{ tuple3 value = convert_secondary_source(cel_data, p_mode); r_2s = value.v0; g_2s = value.v1; b_2s = value.v2; }

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], 0, r_1s, g_1s, b_1s, r_2s, g_2s, b_2s);
}

static u16 pixc_fb_0(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	{ tuple3 value = convert_fb_primary_source(get_fb_pixel(xpos, ypos), cel_data, p_mode); r = value.v0; g = value.v1; b = value.v2; }

	if (!op_mode)
		return (r << 10) | (g << 5) | b;

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], 0, r, g, b, 0, 0, 0);
}

static u16 pixc_fb_ccb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 r, g, b;
	{ tuple3 value = convert_fb_primary_source(get_fb_pixel(xpos, ypos), cel_data, p_mode); r = value.v0; g = value.v1; b = value.v2; }

	const u8 sdv = m_cel.pixc_2d[p_mode];
	const u8 av = m_cel.pixc_av[p_mode] >> sdv;

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], 1, r, g, b, av, av, av);
}

static u16 pixc_fb_fb(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	const u16 fb_data = get_fb_pixel(xpos, ypos);
	u8 r_1s, g_1s, b_1s;
	{ tuple3 value = convert_fb_primary_source(fb_data, cel_data, p_mode); r_1s = value.v0; g_1s = value.v1; b_1s = value.v2; }
	u8 r_2s, g_2s, b_2s;
	{ tuple3 value = convert_secondary_source(fb_data, p_mode); r_2s = value.v0; g_2s = value.v1; b_2s = value.v2; }

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], 0, r_1s, g_1s, b_1s, r_2s, g_2s, b_2s);
}

static u16 pixc_fb_cel(int xpos, int ypos, u32 cel_data, bool p_mode, u8 op_mode)
{
	u8 fb_r, fb_g, fb_b;
	{ tuple3 value = convert_fb_primary_source(get_fb_pixel(xpos, ypos), cel_data, p_mode); fb_r = value.v0; fb_g = value.v1; fb_b = value.v2; }

	u8 cel_r, cel_g, cel_b;
	{ tuple3 value = convert_secondary_source(cel_data, p_mode); cel_r = value.v0; cel_g = value.v1; cel_b = value.v2; }

	return pixc_math_table[op_mode](m_cel.pixc_av[p_mode], 0, fb_r, fb_g, fb_b, cel_r, cel_g, cel_b);
}

static const pixc_math_func pixc_math_table[4] =
{
	&pixc_math_normal,
	&pixc_math_useav,
	&pixc_math_pxor,

	&pixc_math_pxor
};

static u16 pixc_math_normal(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s)
{
	const u16 r = MIN((r1s + r2s) >> avg, 0x1f);
	const u16 g = MIN((g1s + g2s) >> avg, 0x1f);
	const u16 b = MIN((b1s + b2s) >> avg, 0x1f);

	return (r & 0x1f) << 10 | (g & 0x1f) << 5 | (b & 0x1f);
}

static u16 pixc_math_useav(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s)
{
	s16 res_r = (s16)r1s;
	s16 res_g = (s16)g1s;
	s16 res_b = (s16)b1s;

	s16 second_r = (s16)r2s;
	s16 second_g = (s16)g2s;
	s16 second_b = (s16)b2s;

	if (BIT(av_mode, 1)) {
		second_r = (s32)((u32)second_r << 28) >> 28;
		second_g = (s32)((u32)second_g << 28) >> 28;
		second_b = (s32)((u32)second_b << 28) >> 28;
	}

	if (BIT(av_mode, 0)) {
		res_r -= second_r;
		res_g -= second_g;
		res_b -= second_b;
	} else {
		res_r += second_r;
		res_g += second_g;
		res_b += second_b;
	}

	const u8 sdv = (av_mode >> 3) & 3;

	res_r >>= sdv;
	res_g >>= sdv;
	res_b >>= sdv;

	if (!BIT(av_mode, 2)) {
		res_r = MIN(MAX(res_r, 0), 0x1f);
		res_g = MIN(MAX(res_g, 0), 0x1f);
		res_b = MIN(MAX(res_b, 0), 0x1f);
	}

	res_r &= 0x1f;
	res_g &= 0x1f;
	res_b &= 0x1f;

	return res_r << 10 | res_g << 5 | res_b;
}

static u16 pixc_math_pxor(u8 av_mode, bool avg, u8 r1s, u8 g1s, u8 b1s, u8 r2s, u8 g2s, u8 b2s)
{
	const u8 r = (r1s ^ r2s);
	const u8 g = (g1s ^ g2s);
	const u8 b = (b1s ^ b2s);

	return r << 10 | g << 5 | b;
}

static const vh_interpolate_func vh_interpolate_table[2] =
{
	&vh_interpolate_subposition,
	&vh_interpolate_plut
};

static u16 vh_interpolate_subposition(int xpos, int ypos, u16 cel_data, u16 pix_data)
{
	return pix_data;
}

static u16 vh_interpolate_plut(int xpos, int ypos, u16 cel_data, u16 pix_data)
{
	bool v_bit = BIT(cel_data, m_cel_master_sw.v_output_bit);
	v_bit |= m_cel_master_sw.v_output_force_high;
	v_bit &= m_cel_master_sw.v_output_mask;

	return (v_bit << 15) | (pix_data & 0x7fff);
}

static const get_woffset_func get_woffset_table[2] =
{
	&get_woffset8,
	&get_woffset10
};

static u16 get_woffset8(u32 ptr)
{
	return three_do_dma_read8(ptr) + 2;
}

static u16 get_woffset10(u32 ptr)
{
	const u8 vh = three_do_dma_read8(ptr);
	const u8 vl = three_do_dma_read8(ptr + 1);
	return ((vh << 8 | vl) & 0x3ff) + 2;
}

static tuple2 fetch_byte(u32 ptr, u8 frac)
{
	u16 res = three_do_dma_read8(ptr) << frac;
	if (frac) {
		const u8 shift = (8 - frac);
		const u8 mask = 0xff >> shift;
		ptr++;
		res |= (three_do_dma_read8(ptr) >> shift) & mask;
	}
	return (tuple2){ res & 0xff, ptr };
}

static const fetch_rle_func fetch_rle_table[16] =
{
	&get_unemulated,
	&get_unemulated,
	&get_coded_1bpp,
	&get_unemulated,
	&get_coded_2bpp,
	&get_unemulated,
	&get_coded_4bpp,
	&get_unemulated,
	&get_coded_6bpp,
	&get_unemulated,
	&get_coded_8bpp,
	&get_uncoded_8bpp,
	&get_coded_16bpp,
	&get_uncoded_16bpp,
	&get_unemulated,
	&get_unemulated
};

static tuple2 get_unemulated(u32 ptr, u8 frac)
{
	return (tuple2){ 0, ptr + 1 };
};

static tuple2 get_coded_1bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	{ tuple2 value = fetch_byte(ptr, frac); idx = value.v0; }

	idx >>= 6;
	idx &= 0x02;

	return (tuple2){ (three_do_dma_read8(plut_ptr + idx) << 8) | three_do_dma_read8(plut_ptr + idx + 1), ptr };
}

static tuple2 get_coded_2bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	{ tuple2 value = fetch_byte(ptr, frac); idx = value.v0; }

	idx >>= 5;
	idx &= 0x06;

	return (tuple2){ (three_do_dma_read8(plut_ptr + idx) << 8) | three_do_dma_read8(plut_ptr + idx + 1), ptr };
}

static tuple2 get_coded_4bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	{ tuple2 value = fetch_byte(ptr, frac); idx = value.v0; ptr = value.v1; }

	idx >>= 3;
	idx &= 0x1e;

	return (tuple2){ (three_do_dma_read8(plut_ptr + idx) << 8) | three_do_dma_read8(plut_ptr + idx + 1), ptr };
}

static tuple2 get_coded_6bpp(u32 ptr, u8 frac)
{
	u8 idx;
	const u32 plut_ptr = m_cel.plut_ptr;
	{ tuple2 value = fetch_byte(ptr, frac); idx = value.v0; ptr = value.v1; }

	const u16 p_mode = BIT(idx, 7) << 15;

	idx >>= 1;
	idx &= 0x3e;

	const u16 plut_data = ((three_do_dma_read8(plut_ptr + idx) << 8) | three_do_dma_read8(plut_ptr + idx + 1));

	return (tuple2){ (plut_data & 0x7fff) | p_mode, ptr };
}

static tuple2 get_coded_8bpp(u32 ptr, u8 frac)
{
	const u32 plut_ptr = m_cel.plut_ptr;
	u8 idx = three_do_dma_read8(ptr);

	const u8 amv = (idx & 0xe0) >> 5;
	const u16 amv_extend = (amv << 6) | (amv << 3) | amv;

	idx <<= 1;
	idx &= 0x3e;

	const u16 src_data = (three_do_dma_read8(plut_ptr + idx) << 8) | three_do_dma_read8(plut_ptr + idx + 1);

	return (tuple2){ src_data | (amv_extend << CEL_AMV_SHIFT), ptr + 1 };
}

static tuple2 get_uncoded_8bpp(u32 ptr, u8 frac)
{
	const u16 src_idx = three_do_dma_read8(ptr);
	const u16 dst_data = (BITS(src_idx, 5, 3) << 12) | (BITS(src_idx, 2, 3) << 7) | (BITS(src_idx, 0, 2) << 3);

	return (tuple2){ dst_data, ptr + 1 };
}

static tuple2 get_coded_16bpp(u32 ptr, u8 frac)
{
	const u32 plut_ptr = m_cel.plut_ptr;
	u8 idx = three_do_dma_read8(ptr + 1);

	idx <<= 1;
	idx &= 0x7e;

	const u16 src_data = (three_do_dma_read8(plut_ptr + idx) << 8) | (three_do_dma_read8(plut_ptr + idx + 1));

	return (tuple2){ src_data, ptr + 2 };
}

static tuple2 get_uncoded_16bpp(u32 ptr, u8 frac)
{
	const u16 src_data = (three_do_dma_read8(ptr) << 8) | three_do_dma_read8(ptr + 1);

	return (tuple2){ src_data, ptr + 2 };
}

static u32 cel_decompress()
{
	u32 tick_time = 1;
	u32 source_ptr = m_cel.source_ptr;

	const u16 vcnt = ((m_cel.pre0 >> 6) & 0x3ff) + 1;
	const bool uncoded = !!BIT(m_cel.pre0, 4);
	const u8 bpp = (m_cel.pre0 >> 0) & 0x7;

	if ((bpp == 7)
		|| (bpp == 1 && uncoded)
		|| (bpp == 2 && uncoded)
		|| (bpp == 3 && uncoded)
		|| (bpp == 4 && uncoded)

	) {
		logerror("3do_madam.cpp: unsupported Packed CEL %d %d %08x", bpp, uncoded, source_ptr);

		m_statbits |= (1 << 6);
		cel_stop_w(0, 0, 0xffffffff);
		return 0;
	}

	if (bpp == 6 && !uncoded)
		logerror("3do_madam.cpp: verify use of coded 16bpp (should have bad colors)");

	u16 tlhpcnt = 1;
	const u8 woffset_type = bpp >= 5;
	const u8 woffset_inc = woffset_type + 1;

	static const u8 frac_bits[8] = { 0, 1, 2, 4, 6, 8, 16, 0 };
	const u8 frac_inc = frac_bits[bpp];
	const u8 actual_rle_mode = (bpp << 1) | uncoded;

	const bool frac_byte_step = bpp == 1 || bpp == 2;
	u16 eol_markers[PACKED_PITCH] = { 0 };

	for (u16 yline = 0; yline < vcnt; yline++) {
		u32 line_ptr = source_ptr;
		u16 woffset = get_woffset_table[woffset_type](line_ptr);
		u32 next_ptr = line_ptr + woffset * 4;
		line_ptr += woffset_inc;
		tick_time += 1;

		u16 xpos = 0;
		u8 frac_bit = 0;
		u8 header = 0;
		while (line_ptr < next_ptr) {
			{ tuple2 value = fetch_byte(line_ptr, frac_bit); header = value.v0; line_ptr = value.v1; }

			const u8 packet_type = header >> 6;
			const u8 num_bytes = (header & 0x3f) + 1;
			u8 src;

			if (frac_bit == 0)
				line_ptr++;
			tick_time++;
			u32 pixel_data = 0;
			switch (packet_type) {
			case 2 :
				for (src = 0; src < num_bytes; src++)
					m_cel.buffer[yline * PACKED_PITCH + ((src + xpos) % PACKED_PITCH)] = CEL_TRANSPARENT;

				tick_time++;
				xpos += num_bytes;

				break;

			case 3 :
			{ tuple2 value = fetch_rle_table[actual_rle_mode](line_ptr, frac_bit); pixel_data = value.v0; line_ptr = value.v1; }
				frac_bit += frac_inc;
				frac_bit &= 7;

				if (!frac_bit && frac_byte_step)
					line_ptr++;

				for (src = 0; src < num_bytes; src++)
					m_cel.buffer[yline * PACKED_PITCH + ((src + xpos) % PACKED_PITCH)] = pixel_data;

				tick_time++;
				xpos += num_bytes;
				break;

			case 1 :
				for (src = 0; src < num_bytes; src++) {
					{ tuple2 value = fetch_rle_table[actual_rle_mode](line_ptr, frac_bit); pixel_data = value.v0; line_ptr = value.v1; }
					frac_bit += frac_inc;
					frac_bit &= 7;
					if (!frac_bit && frac_byte_step)
						line_ptr++;

					tick_time++;
					m_cel.buffer[yline * PACKED_PITCH + ((src + xpos) % PACKED_PITCH)] = pixel_data;
				}

				xpos += num_bytes;
				break;

			case 0 :
				line_ptr = next_ptr;
				break;
			}
		}

		eol_markers[yline] = xpos;
		tlhpcnt = MAX(tlhpcnt, xpos);
		source_ptr = next_ptr;
	}

	m_cel.pre1 = (tlhpcnt - 1);

	{
		for (u16 yline = 0; yline < vcnt; yline++) {
			const u16 x_marker = eol_markers[yline];
			if (x_marker < tlhpcnt) {
				const u32 base_y = yline * PACKED_PITCH;
				for (s16 xpos = x_marker; xpos < tlhpcnt; xpos++)
					m_cel.buffer[base_y + (xpos % PACKED_PITCH)] = CEL_TRANSPARENT;
			}
		}
	}

	return tick_time;
}

static const get_pixel_func get_pixel_table[32 + 1] =
{
	&get_pixel_0bpp_coded_lrform0,
	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_invalid,

	&get_pixel_1bpp_coded_lrform0,
	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_invalid,

	&get_pixel_2bpp_coded_lrform0,
	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_invalid,

	&get_pixel_4bpp_coded_lrform0,
	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_invalid,

	&get_pixel_6bpp_coded_lrform0,
	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_invalid,

	&get_pixel_8bpp_coded_lrform0,
	&get_pixel_invalid,
	&get_pixel_8bpp_uncoded_lrform0,
	&get_pixel_invalid,

	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_16bpp_uncoded_lrform0,
	&get_pixel_16bpp_uncoded_lrform1,

	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_invalid,
	&get_pixel_invalid,

	&get_pixel_packed
};

static u32 get_pixel_invalid(int x, int y, u16 woffset)
{
	u16 src_data = BIT(x + y, 0) ? 0x001f : 0x7fe0;
	return src_data;
}

static u32 get_pixel_0bpp_coded_lrform0(int x, int y, u16 woffset)
{
	const u32 plut_address = m_cel.plut_ptr;

	u16 src_data = (three_do_dma_read8(plut_address) << 8) + (three_do_dma_read8(plut_address + 1));

	return src_data;
}

static u32 get_pixel_1bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~7) >> 3;
	u8 src_shift = ~x & 7;

	u16 plut_data = (three_do_dma_read8(cel_address) >> src_shift) & 0x1;
	plut_data <<= 1;

	u16 src_data = (three_do_dma_read8(plut_address + plut_data) << 8) + (three_do_dma_read8(plut_address + plut_data + 1));

	return src_data;
}

static u32 get_pixel_2bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~3) >> 2;
	u8 src_shift = ~x & 3;

	u16 plut_data = (three_do_dma_read8(cel_address) >> (src_shift * 2)) & 0x3;
	plut_data <<= 1;

	u16 src_data = (three_do_dma_read8(plut_address + plut_data) << 8) + (three_do_dma_read8(plut_address + plut_data + 1));

	return src_data;
}

static u32 get_pixel_4bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~1) >> 1;
	u8 src_shift = ~x & 1;

	u16 plut_data = (three_do_dma_read8(cel_address) >> (src_shift * 4)) & 0xf;
	plut_data <<= 1;

	u16 src_data = (three_do_dma_read8(plut_address + plut_data) << 8) + (three_do_dma_read8(plut_address + plut_data + 1));

	return src_data;
}

static u32 get_pixel_6bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;

	cel_address += (x / 4) * 3;
	u8 src_shift = (~x & 3) * 6;

	u16 plut_data = ((
			(three_do_dma_read8(cel_address + 0) << 16) |
			(three_do_dma_read8(cel_address + 1) << 8) |
			(three_do_dma_read8(cel_address + 2))) >> src_shift) & 0x3f;

	const u16 p_mode = BIT(plut_data, 5) << 15;

	plut_data &= 0x1f;
	plut_data <<= 1;

	const u16 dst_data = (three_do_dma_read8(plut_address + plut_data) << 8) + (three_do_dma_read8(plut_address + plut_data + 1));

	return (dst_data & 0x7fff) | p_mode;
}

static u32 get_pixel_8bpp_coded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;
	u32 plut_address = m_cel.plut_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += x;

	const u8 byte_data = three_do_dma_read8(cel_address);
	u16 plut_data = byte_data & 0x1f;
	plut_data <<= 1;

	const u8 amv = (byte_data & 0xe0) >> 5;
	const u16 amv_extend = (amv << 6) | (amv << 3) | amv;

	const u16 src_data = (three_do_dma_read8(plut_address + plut_data) << 8) + (three_do_dma_read8(plut_address + plut_data + 1));

	return (src_data) | (amv_extend << CEL_AMV_SHIFT);
}

static u32 get_pixel_8bpp_uncoded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += x;

	const u8 src_ram = three_do_dma_read8(cel_address);

	u16 src_data = (BITS(src_ram, 5, 3) << 12) | (BITS(src_ram, 2, 3) << 7) | (BITS(src_ram, 0, 2) << 3);

	return src_data;
}

static u32 get_pixel_16bpp_uncoded_lrform0(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;

	cel_address += (y * woffset) << 2;
	cel_address += (x & ~1) << 1;
	u8 src_shift = ~x & 1;

	const u16 src_data = three_do_dma_read32(cel_address) >> (src_shift * 16);

	return src_data;
}

static u32 get_pixel_16bpp_uncoded_lrform1(int x, int y, u16 woffset)
{
	u32 cel_address = m_cel.source_ptr;

	cel_address += ((y & ~1) * woffset) << 1;
	cel_address += x << 2;
	u8 src_shift = ~y & 1;

	const u16 src_data = three_do_dma_read32(cel_address) >> (src_shift * 16);

	return src_data;
}

static u32 get_pixel_packed(int x, int y, u16 woffset)
{
	const u32 src_address = x + (y * PACKED_PITCH);

	u32 src_data = m_cel.buffer[src_address];
	return src_data;
}

static void mult_start_process_w(offs_t offset, u32 data, u32 mem_mask)
{
	if (mem_mask != 0xffffffff) {
		logerror("Mult: illegal access attempt %08x & %08x", data, mem_mask);
		return;
	}

	switch (data) {
	case 0 :
	{
		for (int i = 0; i < 4; i++)
			m_mult[16 + 8 + i] = m_mult[16 + 12 + i];

		break;
	}

	case 1 :
	case 2 :
	case 3 :
	{
		int x, y;
		s64 matrix_stack[4][4];
		const u8 op_size = 3 + (data == 1);

		for (x = 0; x < op_size; x++)
			m_mult[16 + 8 + x] = m_mult[16 + 12 + x];

		for (y = 0; y < op_size; y++) {
			for (x = 0; x < op_size; x++) {
				matrix_stack[x][y] = m_mult[x + y * 4];
			}
		}

		s64 b_bank[4];
		s64 result[4] = { 0, 0, 0, 0 };

		for (x = 0; x < op_size; x++)
			b_bank[x] = m_mult[16 + x];

		for (x = 0; x < op_size; x++) {
			for (y = 0; y < op_size; y++) {
				result[y] += matrix_stack[x][y] * b_bank[x];
			}
		}

		if (data == 3) {
			s64 n_base = (((s64)m_mult[32] << 32) | ((u32)m_mult[32 + 1]));
			s64 z = result[2];

			s64 n_z = 0;

			if (z != 0)
				n_z = n_base / z;

			result[0] = (result[0] * n_z) >> 16;
			result[1] = (result[1] * n_z) >> 16;
		}

		for (x = 0; x < op_size; x++) {
			m_mult[16 + 12 + x] = (s32)(result[x] >> 16);
		}

		break;
	}

	default :
		logerror("Mult: unemulated or invalid trigger %02x & %08x", data, mem_mask);
		break;
	}
}

/**
 * Register the state of the machine
 */
void m3do_madam_machine_state_save_register(void)
{
	state_save_register_item("3do_madam", 0, m_revision);
	state_save_register_item("3do_madam", 0, m_msysbits);
	state_save_register_item("3do_madam", 0, m_mctl);
	state_save_register_item("3do_madam", 0, m_sltime);
	state_save_register_item("3do_madam", 0, m_abortbits);
	state_save_register_item("3do_madam", 0, m_privbits);
	state_save_register_item("3do_madam", 0, m_statbits);
	state_save_register_item("3do_madam", 0, m_diag);
	state_save_register_item("3do_madam", 0, m_ccobctl0);
	state_save_register_item("3do_madam", 0, m_ppmpc);
	state_save_register_item("3do_madam", 0, m_regctl0);
	state_save_register_item("3do_madam", 0, m_regctl1);
	state_save_register_item("3do_madam", 0, m_regctl2);
	state_save_register_item("3do_madam", 0, m_regctl3);
	state_save_register_item("3do_madam", 0, m_xyposh);
	state_save_register_item("3do_madam", 0, m_xyposl);
	state_save_register_item("3do_madam", 0, m_linedxyh);
	state_save_register_item("3do_madam", 0, m_linedxyl);
	state_save_register_item("3do_madam", 0, m_dxyh);
	state_save_register_item("3do_madam", 0, m_dxyl);
	state_save_register_item("3do_madam", 0, m_ddxyh);
	state_save_register_item("3do_madam", 0, m_ddxyl);
	state_save_register_item_array("3do_madam", 0, m_pip);
	state_save_register_item_array("3do_madam", 0, m_fence);
	state_save_register_item_array("3do_madam", 0, m_mmu);
	state_save_register_item_2d_array("3do_madam", 0, m_dma);
	state_save_register_item_array("3do_madam", 0, m_mult);
	state_save_register_item("3do_madam", 0, m_mult_control);
	state_save_register_item("3do_madam", 0, m_display_hclocks);
	state_save_register_item("m_vdlp", 0, m_vdlp.address);
	state_save_register_item("m_vdlp", 0, m_vdlp.scanlines);
	state_save_register_item("m_vdlp", 0, m_vdlp.modulo);
	state_save_register_item("m_vdlp", 0, m_vdlp.fb_address);
	state_save_register_item("m_vdlp", 0, m_vdlp.y_dest);
	state_save_register_item("m_vdlp", 0, m_vdlp.y_src);
	state_save_register_item("m_vdlp", 0, m_vdlp.link);
	state_save_register_item("m_cel_master_sw", 0, m_cel_master_sw.v_output_force_high);
	state_save_register_item("m_cel_master_sw", 0, m_cel_master_sw.v_output_mask);
	state_save_register_item("m_cel_master_sw", 0, m_cel_master_sw.v_output_bit);
	state_save_register_item("m_cel", 0, m_cel.address);
	state_save_register_item("m_cel", 0, m_cel.current_ccb);
	state_save_register_item("m_cel", 0, m_cel.pluta);
	state_save_register_item("m_cel", 0, m_cel.next_ptr);
	state_save_register_item("m_cel", 0, m_cel.source_ptr);
	state_save_register_item("m_cel", 0, m_cel.plut_ptr);
	state_save_register_item("m_cel", 0, m_cel.xpos);
	state_save_register_item("m_cel", 0, m_cel.ypos);
	state_save_register_item("m_cel", 0, m_cel.hdx);
	state_save_register_item("m_cel", 0, m_cel.hdy);
	state_save_register_item("m_cel", 0, m_cel.vdx);
	state_save_register_item("m_cel", 0, m_cel.vdy);
	state_save_register_item("m_cel", 0, m_cel.hddx);
	state_save_register_item("m_cel", 0, m_cel.hddy);
	state_save_register_item("m_cel", 0, m_cel.pixc);
	state_save_register_item("m_cel", 0, m_cel.pre0);
	state_save_register_item("m_cel", 0, m_cel.pre1);
	state_save_register_item_array("m_cel", 0, m_cel.pixc_1s);
	state_save_register_item_array("m_cel", 0, m_cel.pixc_ms);
	state_save_register_item_array("m_cel", 0, m_cel.pixc_mf);
	state_save_register_item_array("m_cel", 0, m_cel.pixc_df);
	state_save_register_item_array("m_cel", 0, m_cel.pixc_2s);
	state_save_register_item_array("m_cel", 0, m_cel.pixc_av);
	state_save_register_item_array("m_cel", 0, m_cel.pixc_2d);
	state_save_register_item("m_cel", 0, m_cel.pover_force_high);
	state_save_register_item("m_cel", 0, m_cel.pover_mask);
	state_save_register_item_ptr("m_cel", 0, m_cel.buffer);
	state_save_register_item_array("m_regis", 0, m_regis.fb_pitch);
	state_save_register_item("m_regis", 0, m_regis.xclip);
	state_save_register_item("m_regis", 0, m_regis.yclip);
	state_save_register_memory("3do_madam", 0, "m_vdlp.fetch", &m_vdlp.fetch, sizeof(m_vdlp.fetch), 1);
	state_save_register_memory("3do_madam", 0, "m_vdlp.video_dma", &m_vdlp.video_dma, sizeof(m_vdlp.video_dma), 1);
	state_save_register_memory("3do_madam", 0, "m_cel_master_sw.ascall", &m_cel_master_sw.ascall, sizeof(m_cel_master_sw.ascall), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.state", &m_cel.state, sizeof(m_cel.state), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.skip", &m_cel.skip, sizeof(m_cel.skip), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.last", &m_cel.last, sizeof(m_cel.last), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.ccbpre", &m_cel.ccbpre, sizeof(m_cel.ccbpre), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.packed", &m_cel.packed, sizeof(m_cel.packed), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.bgnd", &m_cel.bgnd, sizeof(m_cel.bgnd), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.useav", &m_cel.useav, sizeof(m_cel.useav), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.pxor", &m_cel.pxor, sizeof(m_cel.pxor), 1);
	state_save_register_memory("3do_madam", 0, "m_cel.plutpos", &m_cel.plutpos, sizeof(m_cel.plutpos), 1);
	state_save_register_memory("3do_madam", 0, "m_dma_exp_enable", &m_dma_exp_enable, sizeof(m_dma_exp_enable), 1);
}

