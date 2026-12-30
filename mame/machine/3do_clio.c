// license:BSD-3-Clause
// copyright-holders:Angelo Salese, Wilbert Pol
/**
 * 3DO Clio I/O controller.
 */
/*
 * Differences from MAME:
 * Legacy timers generate scanline and system timer callbacks. DSPP audio
 * is scheduled in DAC slices, and CD-ROM signals are connected directly.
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
#include "sound/dac.h"
static uint32_t m_revision;
static uint32_t m_csysbits;
static uint32_t m_vint0;
static uint32_t m_vint1;
static uint32_t m_audin;
static uint32_t m_audout;
static uint32_t m_cstatbits;
static uint32_t m_wdog;
static uint32_t m_seed;
static uint32_t m_random;
static uint32_t m_irq[2];
static uint32_t m_irq_enable[2];
static uint32_t m_mode;
static uint32_t m_badbits;
static uint32_t m_hdelay;
static uint32_t m_adbio;
static uint32_t m_adbctl;
static uint32_t m_timer_count[16];
static uint32_t m_timer_backup[16];
static uint64_t m_timer_ctrl;
static uint32_t m_slack;
static uint32_t m_dma_enable;
static uint32_t m_expctl;
static uint32_t m_type0_4;
static uint32_t m_xfrcnt;
static uint32_t m_dipir1;
static uint32_t m_dipir2;
static uint32_t m_sel;
static uint32_t m_poll;
static u8 m_xbus_dev[0x10];
enum {
	IRQ_VINT0 = 0,
	IRQ_VINT1,
	IRQ_EXINT,
	IRQ_TIMINT15,
	IRQ_TIMINT13,
	IRQ_TIMINT11,
	IRQ_TIMINT9,
	IRQ_TIMINT7,
	IRQ_TIMINT5,
	IRQ_TIMINT3,
	IRQ_TIMINT1,
	IRQ_DSPPINT,

	IRQ_DDRINT0,
	IRQ_DDRINT1,
	IRQ_DDRINT2,
	IRQ_DDRINT3,

	IRQ_DRDINT0,
	IRQ_DRDINT1,
	IRQ_DRDINT2,
	IRQ_DRDINT3,
	IRQ_DRDINT4,
	IRQ_DRDINT5,
	IRQ_DRDINT6,
	IRQ_DRDINT7,
	IRQ_DRDINT8,
	IRQ_DRDINT9,
	IRQ_DRDINT10,
	IRQ_DRDINT11,
	IRQ_DRDINT12,
	IRQ_DEXINT,

	IRQ_SW,

	IRQ_SCNDPINT,
	IRQ_PLYINT = 0,
	IRQ_DIPIR,
	IRQ_PDINT,

	IRQ_DMARAM_DSPPN,
	IRQ_DMA_TO_UNCLE,
	IRQ_DMA_FROM_UNCLE,
	IRQ_DMA_TO_EXTERNAL,
	IRQ_DMA_FROM_EXTERNAL,
	IRQ_BADBITS,

	IRQ_DSPP_UNDERFLOW,
	IRQ_DSPP_OVERFLOW
};
static mame_timer* m_scan_timer, * m_dac_timer, * m_system_timer;
static int scanline_number, frame_number;
static void scan_timer_cb(int param);
static void system_timer_cb(int param);
static void dac_update_cb(int param);
static void request_fiq(unsigned N, u32 irq_req);
static void clio_firq(int state) { cpunum_set_input_line(0, 1, state ? ASSERT_LINE : CLEAR_LINE); }
static void clio_abort(int state)
{
	if (state) {
		madam_abort(4);
		activecpu_set_input_line(2, INTERNAL_ASSERT_LINE);
		activecpu_set_input_line(2, INTERNAL_CLEAR_LINE);
	}
}

static void xbus_select(u8 data) { cr560b_enable_w(data != 0); }
static u8 xbus_read(offs_t offset) { return offset == 0 ? cr560b_read() : 0; }
static void xbus_write(offs_t offset, u8 data)
{
	if (!offset) {
		cr560b_cmd_w(0);
		cr560b_write(data);
	} else cr560b_cmd_w(1);
}

static u8 xbus_data_read(offs_t offset) { return offset ? 0xff : cr560b_dma_read(); }
static void xbus_data_write(offs_t offset, u8 data)
{
	if (!offset) {
		cr560b_cmd_w(1);
		cr560b_write(data);
		cr560b_cmd_w(0);
	}
}

static void clio_dac_l(u16 data) { DAC_signed_data_16_w(0, data ^ 0x8000); }
static void clio_dac_r(u16 data) { DAC_signed_data_16_w(1, data ^ 0x8000); }
void clio_start(void)
{
	m_revision = 0x02020000;
	m_expctl = 0x80;
	m_scan_timer = timer_alloc(scan_timer_cb);
	m_system_timer = timer_alloc(system_timer_cb);
	m_dac_timer = timer_alloc(dac_update_cb);
	timer_adjust(m_dac_timer, TIME_IN_HZ(44100), 0, 0);
}

void clio_dspp_interrupt(int state) { if (state) request_fiq(0, 1U << IRQ_DSPPINT); }
void clio_dspp_rollover(unsigned channel, u32 data)
{
	if (channel < 13) {
		if (BIT(m_mode, 16 + channel)) request_fiq(0, 1U << (IRQ_DRDINT0 + channel));
	} else if (channel >= 16 && channel < 20) request_fiq(0, 1U << (IRQ_DDRINT0 + channel - 16));
}

void clio_reset(void)
{
	m_cstatbits = 0x01;

	m_irq_enable[0] = m_irq_enable[1] = 0;
	m_irq[0] = m_irq[1] = 0;
	m_timer_ctrl = 0;
	m_vint0 = m_vint1 = 0xffffffff;
	m_slack = 336;
	m_adbio = 0x00;
	memset(m_xbus_dev, 0x00, sizeof(m_xbus_dev));
	m_xfrcnt = 0;
	m_sel = 0;
	m_poll = 0;
	m_dipir1 = m_dipir2 = 0;
	timer_adjust(m_system_timer, (m_slack + 64) / (double)(THREE_DO_CLOCK * 2), 0, 0);
	timer_adjust(m_scan_timer, 0, 0, 0);
}

void clio_dply(int state)
{
	if (state)
		request_fiq(1, 1 << IRQ_PLYINT);
}

void clio_xbus_int(int state)
{
	if (state) {
		m_xbus_dev[0] |= 0x10;
		if (m_xbus_dev[0] & 1)
			request_fiq(0, 1 << IRQ_EXINT);
	} else
		m_xbus_dev[0] &= ~0x10;
}

void clio_xbus_wr(int state)
{
	if (state) {
		m_xbus_dev[0] |= 0x20;
		if (m_xbus_dev[0] & 2)
			request_fiq(0, 1 << IRQ_EXINT);
	} else
		m_xbus_dev[0] &= ~0x20;
}

void clio_xbus_media(int state)
{
	if (!state) {
		return;
	}

	m_xbus_dev[0] |= 0x80;
	if (!BIT(m_dipir1, 15)) {
		m_dipir1 = 0x8000 | 0;
	} else {
		m_dipir2 = 0x8000 | 0;
	}
	request_fiq(1, 1 << IRQ_DIPIR);
}

static bool xbus_unit_present(void)
{
	return (m_sel == 0x00) || (m_sel == 0x8f);
}

static void xbus_timeout(void)
{
	clio_abort(1);
	clio_abort(0);
}

void clio_dexp(int state)
{
	if (state) {
		m_expctl &= ~(1 << 10);
		request_fiq(0, 1 << IRQ_DEXINT);
	}
}

void clio_arm_ctl(int state)
{
	if (state) {
		m_expctl |= 0x80;

		m_dma_enable &= ~(1 << 20);
	} else {
		m_expctl &= ~0x80;
		m_expctl |= (1 << 10);
	}
}

READ32_HANDLER(clio_r)
{
	const offs_t word = offset;
	mem_mask = ~mem_mask;
	if (word == 0x0) {
		return m_revision;
	}

	if (word == 0x1) {
		return m_csysbits;
	}

	if (word == 0x8) {
		return m_audin;
	}

	if (word == 0x9) {
		return m_audout;
	}

	if (word == 0xa) {
		return m_cstatbits;
	}

	if (word == 0xc) {
		return MIN(1559, (int)(timer_timeelapsed(m_scan_timer) * THREE_DO_FPS * THREE_DO_LINES * 1560));
	}

	if (word == 0xd) {
		return ((frame_number & 1) << 11) | scanline_number;
	}

	if (word == 0xe) {
		return m_seed;
	}

	if (word == 0xf) {
		return m_random;
	}

	if (word >= 0x10 && word <= 0x11) {
		return m_irq[0];
	}

	if (word >= 0x12 && word <= 0x13) {
		return m_irq_enable[0] | (1 << IRQ_SCNDPINT);
	}

	if (word >= 0x18 && word <= 0x19) {
		return m_irq[1];
	}

	if (word >= 0x1a && word <= 0x1b) {
		return m_irq_enable[1];
	}

	if (word == 0x20) {
		return m_hdelay;
	}

	if (word == 0x21) {
		return m_adbio;
	}

	if (word == 0x22) {
		return m_adbctl;
	}

	if (word >= 0x40 && word <= 0x5f) {
		offs_t offset = word - 0x40;
		if (offset & 1)
			return m_timer_backup[(offset & 0x3f) >> 1];
		return m_timer_count[(offset & 0x3f) >> 1];
	}

	if (word >= 0x80 && word <= 0x83) {
		offs_t offset = word - 0x80;
		const u8 shift = BIT(offset, 1) ? 32 : 0;

		return (u32)(m_timer_ctrl >> shift);
	}

	if (word == 0x88) {
		return m_slack;
	}

	if (word >= 0xc1 && word <= 0xc2) {
		return m_dma_enable;
	}

	if (word >= 0xe0 && word <= 0xef) {
		offs_t offset = word - 0xe0;
		return dspp_host_fifo_status_r(offset);
	}

	if (word >= 0xf0 && word <= 0xff) {
		offs_t offset = word - 0xf0;
		return dspp_host_fifo_status_r(16 + offset);
	}

	if (word >= 0x100 && word <= 0x101) {
		return m_expctl;
	}

	if (word == 0x103) {
		return m_xfrcnt;
	}

	if (word == 0x104) {
		return m_dipir1;
	}

	if (word == 0x105) {
		return m_dipir2;
	}

	if (word >= 0x140 && word <= 0x14f) {
		return m_sel;
	}

	if (word >= 0x150 && word <= 0x15f) {
		if (!xbus_unit_present()) {
			xbus_timeout();
			return 0xff;
		}

		u8 res = (m_sel == 0) ? m_xbus_dev[0] : m_poll;
		return res;
	}

	if (word >= 0x160 && word <= 0x16f) {
		if (!xbus_unit_present()) {
			xbus_timeout();
			return 0xff;
		}
		return xbus_read(m_sel & 0x8f);
	}

	if (word >= 0x170 && word <= 0x17f) {
		if (!xbus_unit_present()) {
			xbus_timeout();
			return 0xff;
		}
		return xbus_data_read(m_sel & 0x8f);
	}

	if (word == 0x5f4) {
		return (dspp_semaphore_status_r() << 16) | dspp_semaphore_data_r();
	}

	if (word == 0x5fc) {
		return mame_rand() & 0xffff;
	}

	if (word >= 0xe00 && word <= 0xe7f) {
		offs_t offset = word - 0xe00;
		uint32_t res = 0;
		res = dspp_host_eo_read(((offset << 1) + 0)) << 16;
		res |= dspp_host_eo_read(((offset << 1) + 1));
		return res;
	}

	if (word >= 0xf00 && word <= 0xfff) {
		offs_t offset = word - 0xf00;
		return dspp_host_eo_read(offset);
	}
	return 0;
}

WRITE32_HANDLER(clio_w)
{
	const offs_t word = offset;
	mem_mask = ~mem_mask;
	if (word == 0x1) {
		COMBINE_DATA(&m_csysbits);
		return;
	}

	if (word == 0x2) {
		COMBINE_DATA(&m_vint0);

		if (mem_mask & 0xffffffff && data != 0xffffffff)
			logerror("vint0 %08x & %08x", data, mem_mask);
		return;
	}

	if (word == 0x3) {
		COMBINE_DATA(&m_vint1);
		return;
	}

	if (word == 0x8) {
		COMBINE_DATA(&m_audin);
		return;
	}

	if (word == 0x9) {
		COMBINE_DATA(&m_audout);
		return;
	}

	if (word == 0xa) {
		if (BIT(data, 4)) {
			m_cstatbits = 0x40;
			m_dipir1 = BIT(m_dipir1, 15) ? ((m_dipir1 & 0xff) | 0x4000) : 0;
			m_dipir2 = BIT(m_dipir2, 15) ? ((m_dipir2 & 0xff) | 0x4000) : 0;
			m_irq[1] &= ~(1 << IRQ_DIPIR);
			request_fiq(1, 0);
			three_do_soft_reset(1);
			three_do_soft_reset(0);
		} else if (BIT(data, 5)) {
			m_dipir1 &= ~0x8000;
			m_dipir2 &= ~0x8000;
			m_irq[1] &= ~(1 << IRQ_DIPIR);
			request_fiq(1, 0);
		} else
			COMBINE_DATA(&m_cstatbits);
		return;
	}

	if (word == 0xb) {
		COMBINE_DATA(&m_wdog);
		return;
	}

	if (word == 0xc) {
		return;
	}

	if (word == 0xd) {
		return;
	}

	if (word == 0xe) {
		COMBINE_DATA(&m_seed);
		m_seed &= 0x0fff0fff;
		return;
	}

	if (word >= 0x10 && word <= 0x11) {
		offs_t offset = word - 0x10;
		if (offset)
			m_irq[0] &= ~data;
		else
			m_irq[0] |= data;

		request_fiq(0, 0);
		return;
	}

	if (word >= 0x12 && word <= 0x13) {
		offs_t offset = word - 0x12;
		if (offset)
			m_irq_enable[0] &= ~data;
		else
			m_irq_enable[0] |= data;

		request_fiq(0, 0);
		return;
	}

	if (word >= 0x14 && word <= 0x15) {
		offs_t offset = word - 0x14;
		if (offset)
			m_mode &= ~data;
		else
			m_mode |= data;

		return;
	}

	if (word == 0x16) {
		COMBINE_DATA(&m_badbits);
		return;
	}

	if (word >= 0x18 && word <= 0x19) {
		offs_t offset = word - 0x18;
		if (offset)
			m_irq[1] &= ~data;
		else
			m_irq[1] |= data;

		request_fiq(1, 0);
		return;
	}

	if (word >= 0x1a && word <= 0x1b) {
		offs_t offset = word - 0x1a;
		if (offset)
			m_irq_enable[1] &= ~data;
		else
			m_irq_enable[1] |= data;

		request_fiq(1, 0);
		return;
	}

	if (word == 0x20) {
		COMBINE_DATA(&m_hdelay);
		return;
	}

	if (word == 0x21) {
		if (ACCESSING_BITS_0_7 && data != m_adbio) {
			if (BIT(data, 6))
				three_do_bios_bank(BIT(data, 2));

			COMBINE_DATA(&m_adbio);
			m_adbio &= 0xff;
		}
		return;
	}

	if (word == 0x22) {
		COMBINE_DATA(&m_adbctl);
		return;
	}

	if (word >= 0x40 && word <= 0x5f) {
		offs_t offset = word - 0x40;
		const u8 which = (offset & 0x3f) >> 1;
		if (offset & 1) {
			COMBINE_DATA(&m_timer_backup[which]);
			m_timer_backup[which] &= 0xffff;
		} else {
			COMBINE_DATA(&m_timer_count[which]);
			m_timer_count[which] &= 0xffff;
		}

		return;
	}

	if (word >= 0x80 && word <= 0x83) {
		offs_t offset = word - 0x80;
		const u8 shift = BIT(offset, 1) ? 32 : 0;
		const u64 mask = ((u64)data << shift);
		if (offset & 1)
			m_timer_ctrl &= ~mask;
		else
			m_timer_ctrl |= mask;

		return;
	}

	if (word == 0x88) {
		COMBINE_DATA(&m_slack);
		m_slack &= 0x7ff;

		timer_adjust(m_system_timer, (m_slack + 64) / (double)(THREE_DO_CLOCK * 2), 0, 0);
		return;
	}

	if (word == 0xc0) {
		dspp_host_fifo_init_w(data);
		return;
	}

	if (word >= 0xc1 && word <= 0xc2) {
		offs_t offset = word - 0xc1;
		if (offset)
			m_dma_enable &= ~data;
		else
			m_dma_enable |= data;

		madam_exp_dma_req(BIT(m_dma_enable, 20) && BIT(m_expctl, 11));

		if (data & 0x000f1fff)
			dspp_host_channel_enable_w(offset ? 0 : (data & 0x000f1fff), offset ? (data & 0x000f1fff) : 0);
		return;
	}

	if (word >= 0x100 && word <= 0x101) {
		offs_t offset = word - 0x100;
		if (ACCESSING_BITS_0_15) {
			if (offset)
				m_expctl &= ~(data & 0xca80);
			else
				m_expctl |= (data & 0xca80);

			madam_exp_dma_req(BIT(m_dma_enable, 20) && BIT(m_expctl, 11));
		}
		return;
	}

	if (word == 0x102) {
		COMBINE_DATA(&m_type0_4);
		return;
	}

	if (word == 0x103) {
		COMBINE_DATA(&m_xfrcnt);
		return;
	}

	if (word >= 0x140 && word <= 0x14f) {
		COMBINE_DATA(&m_sel);
		m_sel &= 0xff;

		xbus_select(data);

		return;
	}

	if (word >= 0x150 && word <= 0x15f) {
		if (ACCESSING_BITS_0_7) {
			if (!xbus_unit_present())
				xbus_timeout();
			else if (m_sel == 0) {
				m_xbus_dev[0] = (data & 0xf) | (m_xbus_dev[0] & 0xf0);

				if (BIT(data, 7))
					m_xbus_dev[0] &= ~0x80;
			} else
				m_poll = data & 0x0f;
		}
		return;
	}

	if (word >= 0x160 && word <= 0x16f) {
		if (!xbus_unit_present()) {
			xbus_timeout();
			return;
		}
		xbus_write(m_sel & 0x8f, data & 0xff);
		return;
	}

	if (word >= 0x170 && word <= 0x17f) {
		if (!xbus_unit_present()) {
			xbus_timeout();
			return;
		}
		xbus_data_write(m_sel & 0x8f, data & 0xff);
		return;
	}

	if (word == 0x5f4) {
		dspp_host_semaphore_w(data);
		return;
	}

	if (word == 0x5f5) {
		if (ACCESSING_BITS_16_31)
			dspp_host_semaphore_ack_w(data >> 16);
		return;
	}

	if (word == 0x5f9) {
		dspp_host_tick_reset(false);
		return;
	}

	if (word == 0x5fa) {
		dspp_host_tick_reset(true);
		return;
	}

	if (word == 0x5ff) {
		dspp_host_gw_control_write(0, data);
		return;
	}

	if (word >= 0x600 && word <= 0x7ff) {
		offs_t offset = word - 0x600;
		if (ACCESSING_BITS_16_31)
			dspp_host_n_write((offset << 1) + 0, data >> 16);
		if (ACCESSING_BITS_0_15)
			dspp_host_n_write((offset << 1) + 1, data & 0xffff);
		return;
	}

	if (word >= 0x800 && word <= 0xbff) {
		offs_t offset = word - 0x800;
		if (ACCESSING_BITS_0_15)
			dspp_host_n_write(offset, data);
		return;
	}

	if (word >= 0xc00 && word <= 0xc7f) {
		offs_t offset = word - 0xc00;
		if (ACCESSING_BITS_16_31)
			dspp_host_ei_write(((offset << 1) + 0), data);
		if (ACCESSING_BITS_0_15)
			dspp_host_ei_write(((offset << 1) + 1), data);
		return;
	}

	if (word >= 0xd00 && word <= 0xdff) {
		offs_t offset = word - 0xd00;
		if (ACCESSING_BITS_0_15)
			dspp_host_ei_write(offset, data);
		return;
	}
}

static void request_fiq(unsigned N, uint32_t irq_req)
{
	if (N)
		m_irq[1] |= irq_req;
	else
		m_irq[0] |= irq_req;

	if (m_irq[1] & m_irq_enable[1])
		m_irq[0] |= 1 << IRQ_SCNDPINT;
	else
		m_irq[0] &= ~(1 << IRQ_SCNDPINT);

	clio_firq((m_irq[0] & (m_irq_enable[0] | (1 << IRQ_SCNDPINT))) != 0);
}

static void scan_timer_cb(int param)
{
	int scanline = param;
	scanline_number = scanline;
	if (!scanline) ++frame_number;

	if (scanline == m_vint1) {
		request_fiq(0, 1 << IRQ_VINT1);
	}

	if (scanline == 0) {
		madam_vdlp_start(1);
	} else if (scanline == 22 - 6) {
		madam_vdlp_start(0);
	} else if (scanline > 22 - 6) {
		madam_vdlp_continue(1);
		madam_vdlp_continue(0);
	}

	scanline++;
	scanline %= THREE_DO_LINES;

	timer_adjust(m_scan_timer, 1.0 / (THREE_DO_FPS * THREE_DO_LINES), scanline, 0);
}

static void system_timer_cb(int param)
{
	static const u32 timer_irqs[8] = {
		1 << IRQ_TIMINT1, 1 << IRQ_TIMINT3, 1 << IRQ_TIMINT5, 1 << IRQ_TIMINT7,
			1 << IRQ_TIMINT9, 1 << IRQ_TIMINT11, 1 << IRQ_TIMINT13, 1 << IRQ_TIMINT15
	};
	u8 timer_flag;
	u8 carry_val;

	carry_val = 1;

	for (int i = 0; i < 16; i++) {
		timer_flag = (m_timer_ctrl >> (i * 4)) & 0xf;

		if (BIT(timer_flag, 0)) {
			if (BIT(timer_flag, 2))
				m_timer_count[i] -= carry_val;
			else
				m_timer_count[i]--;

			if (BIT(m_timer_count[i], 31)) {
				if (i & 1)
					request_fiq(0, timer_irqs[i >> 1]);

				carry_val = 1;

				if (BIT(timer_flag, 1))
					m_timer_count[i] = m_timer_backup[i];
				else {
					m_timer_count[i] = 0xffff;
					m_timer_ctrl &= ~(1ULL << (i * 4));
				}
			} else
				carry_val = 0;
		}
	}

	timer_adjust(m_system_timer, (m_slack + 64) / (double)(THREE_DO_CLOCK * 2), 0, 0);
}

static void dac_update_cb(int param)
{
	dspp_run(568);
	clio_dac_l(dspp_read_output_fifo());
	clio_dac_r(dspp_read_output_fifo());
	dspp_frame_sync();
	timer_adjust(m_dac_timer, TIME_IN_HZ(44100), 0, 0);
}

/**
 * Register the state of the machine
 */
void m3do_clio_machine_state_save_register(void)
{
	state_save_register_item("3do_clio", 0, m_revision);
	state_save_register_item("3do_clio", 0, m_csysbits);
	state_save_register_item("3do_clio", 0, m_vint0);
	state_save_register_item("3do_clio", 0, m_vint1);
	state_save_register_item("3do_clio", 0, m_audin);
	state_save_register_item("3do_clio", 0, m_audout);
	state_save_register_item("3do_clio", 0, m_cstatbits);
	state_save_register_item("3do_clio", 0, m_wdog);
	state_save_register_item("3do_clio", 0, m_seed);
	state_save_register_item_array("3do_clio", 0, m_irq);
	state_save_register_item_array("3do_clio", 0, m_irq_enable);
	state_save_register_item("3do_clio", 0, m_mode);
	state_save_register_item("3do_clio", 0, m_badbits);
	state_save_register_item("3do_clio", 0, m_hdelay);
	state_save_register_item("3do_clio", 0, m_adbio);
	state_save_register_item("3do_clio", 0, m_adbctl);
	state_save_register_item_array("3do_clio", 0, m_timer_count);
	state_save_register_item_array("3do_clio", 0, m_timer_backup);
	state_save_register_item("3do_clio", 0, m_slack);
	state_save_register_item("3do_clio", 0, m_dma_enable);
	state_save_register_item("3do_clio", 0, m_expctl);
	state_save_register_item("3do_clio", 0, m_type0_4);
	state_save_register_item("3do_clio", 0, m_xfrcnt);
	state_save_register_item("3do_clio", 0, m_dipir1);
	state_save_register_item("3do_clio", 0, m_dipir2);
	state_save_register_item("3do_clio", 0, m_sel);
	state_save_register_item("3do_clio", 0, m_poll);
	state_save_register_item_array("3do_clio", 0, m_xbus_dev);
	state_save_register_item("3do_clio", 0, scanline_number);
	state_save_register_item("3do_clio", 0, frame_number);
	state_save_register_memory("3do_clio", 0, "m_timer_ctrl", &m_timer_ctrl, sizeof(m_timer_ctrl), 1);
}

