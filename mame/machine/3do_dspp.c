// license:BSD-3-Clause
// copyright-holders:Philip Bennett, R. Belmont
/**
 * 3DO DSPP audio processor.
 */
/*
 * Differences from MAME:
 * Use direct instruction/data RAM and the Green chipset register map, with
 * the interpreter scheduled by the DAC timer. The Bulldog and DRC are omitted.
 * The idle cycles after the program sleeps are skipped at once, and the FIFO
 * DMA channels are scanned again only after their state changes, because
 * the per cycle scan was most of the emulation time. The result is the same
 * of the per cycle execution.
 */
#include "includes/3do.h"
#include <assert.h>
enum    {
	DSPX_CONTROL_GWILLING             = 0x0001,
	DSPX_CONTROL_STEP_CYCLE           = 0x0002,
	DSPX_CONTROL_STEP_PC              = 0x0004,
	DSPX_CONTROL_SNOOP                = 0x0008,

	DSPX_RESET_DSPP                   = 0x0001,
	DSPX_RESET_INPUT                  = 0x0002,
	DSPX_RESET_OUTPUT                 = 0x0004,

	DSPX_F_DMA_NEXTVALID              = 0x0001,
	DSPX_F_DMA_GO_FOREVER             = 0x0002,
	DSPX_F_INT_DMANEXT_EN             = 0x0004,
	DSPX_F_SHADOW_SET_DMANEXT         = 0x00040000,
	DSPX_F_SHADOW_SET_FOREVER         = 0x00020000,
	DSPX_F_SHADOW_SET_NEXTVALID       = 0x00010000,
	DSPX_F_SHADOW_SET_ADDRESS_COUNT   = 0x80000000,

	DSPX_F_INT_TIMER                  = 0x00000100,
	DSPX_F_INT_INPUT_UNDER            = 0x00000080,
	DSPX_F_INT_INPUT_OVER             = 0x00000040,
	DSPX_F_INT_OUTPUT_UNDER           = 0x00000020,
	DSPX_F_INT_OUTPUT_OVER            = 0x00000010,
	DSPX_F_INT_UNDEROVER              = 0x00000008,
	DSPX_F_INT_CONSUMED               = 0x00000002,
	DSPX_F_INT_DMANEXT                = 0x00000001,

	DSPX_F_INT_ALL_DMA                = (DSPX_F_INT_DMANEXT | DSPX_F_INT_CONSUMED | DSPX_F_INT_UNDEROVER),

	DSPX_FLD_INT_SOFT_WIDTH           = 16,
	DSPX_FLD_INT_SOFT_SHIFT           = 16,
	DSPX_FLD_INT_SOFT_MASK            = 0xffff0000
};

enum { PC_STACK_DEPTH = 4 };
enum { MAX_OPERANDS = 8 };

enum { NUM_DMA_CHANNELS = 32 };
enum { DMA_FIFO_DEPTH = 8 };
enum { DMA_FIFO_MASK = DMA_FIFO_DEPTH - 1 };

enum { NUM_INPUTS = 2 };
enum { NUM_OUTPUTS = 8 };
enum { OUTPUT_FIFO_DEPTH = 8 };
enum { OUTPUT_FIFO_MASK = OUTPUT_FIFO_DEPTH - 1 };

struct dspp_internal_state {
	int m_icount;
	uint16_t m_pc;
	uint16_t m_stack[PC_STACK_DEPTH];
	uint32_t m_stack_ptr;
	uint16_t m_rbase[4];
	uint32_t m_rmap;
	uint32_t m_rbase_xor;
	uint32_t m_acc;
	uint32_t m_tclock;

	uint32_t m_flag_carry;
	uint32_t m_flag_zero;
	uint32_t m_flag_neg;
	uint32_t m_flag_over;
	uint32_t m_flag_exact;
	uint32_t m_flag_audlock;
	uint32_t m_flag_sleep;

	uint32_t m_partial_int;
	uint16_t m_op;
	uint32_t m_opidx;
	int32_t m_writeback;

	struct {
		uint32_t value;
		uint32_t addr;
	} m_operands[MAX_OPERANDS];

	uint32_t m_dspx_control;
};

static struct dspp_internal_state local_core;
static struct dspp_internal_state* const m_core = &local_core;
static uint16_t m_semaphore_status;
static uint16_t m_semaphore_data;
static uint32_t m_frame_period = 568;
static int32_t m_frame_counter;
static bool m_frame_sync;
static uint16_t m_tick;
struct fifo_dma {
	uint32_t m_current_addr;
	int32_t m_current_count;
	uint32_t m_next_addr;
	uint32_t m_next_count;
	uint32_t m_prev_value;
	uint32_t m_prev_current;
	uint8_t m_go_forever;
	uint8_t m_next_valid;
	uint8_t m_reserved;
	uint16_t m_fifo[DMA_FIFO_DEPTH];
	uint32_t m_dma_ptr;
	uint32_t m_dspi_ptr;
	uint32_t m_depth;
};
static struct fifo_dma m_fifo_dma[NUM_DMA_CHANNELS];
static uint16_t m_outputs[NUM_OUTPUTS];
static uint16_t m_output_fifo[OUTPUT_FIFO_DEPTH];
static uint32_t m_output_fifo_start;
static uint32_t m_output_fifo_count;
static uint32_t m_dspx_int_enable;
static uint32_t m_dspx_channel_enable;
static uint32_t m_dspx_channel_complete;
static uint32_t m_dspx_channel_direction;
static uint32_t m_dspx_channel_8bit;
static uint32_t m_dspx_channel_sqxd;
static uint32_t m_dspx_dmanext_int;
static uint32_t m_dspx_dmanext_enable;
static uint32_t m_dspx_consumed_int;
static uint32_t m_dspx_consumed_enable;
static uint32_t m_dspx_underover_int;
/**
 * No channel needed a DMA transfer at the last scan. The scan depends only
 * on the enable, complete and direction masks and on the FIFO depths, so it
 * is repeated only after one of them changes.
 */
static bool m_dma_idle;

static void update_pc(void);
static void update_ticks(void);
static uint32_t get_interrupt_state(void);
static void update_host_interrupt(void);
static void parse_operands(uint32_t numops);
static uint16_t read_next_operand(void);
static void write_next_operand(uint16_t value);
static void push_pc(void);
static uint16_t pop_pc(void);
static void set_rbase(uint32_t base, uint32_t addr);
static void set_rmap(uint32_t rmap, uint32_t rbase);
static uint16_t translate_reg(uint16_t reg);
static void exec_super_special(void);
static void exec_special(void);
static void exec_branch(void);
static void exec_complex_branch(void);
static void exec_control(void);
static void exec_arithmetic(void);
static void write_dma_to_fifo(int32_t channel, int16_t value);
static void write_dspp_to_fifo(int32_t channel, int16_t value);
static int16_t read_fifo_to_dspp(int32_t channel);
static int16_t read_fifo_to_dma(int32_t channel);
static void process_next_dma(int32_t channel);
static int16_t decode_sqxd(int8_t data, int16_t prev);
static void service_output_dma(int32_t channel);
static void service_input_dma(int32_t channel);
static bool update_fifo_dma(void);
static void output_w(offs_t offset, uint16_t data);
static void pc_w(uint16_t data);
static void clock_w(uint16_t data);
static void semaphore_ack_w(uint16_t data);
static void new_frame(void);
static uint16_t tick_r(void);
static void tick_w(uint16_t data);
static uint16_t fifo_peek_r(offs_t offset);
static void fifo_head_w(offs_t offset, uint16_t data);
static uint16_t fifo_status_r(offs_t offset);
static uint16_t outfifo_status_r(offs_t offset);
static uint16_t fifo_pop_r(offs_t offset);
static void outfifo_w(offs_t offset, uint16_t data);
static u16 code_ram[0x400], data_ram[0x400];
static int32_t sign_extend(u32 value, unsigned bits) { return (INT32)(value << (32 - bits)) >> (32 - bits); }
static u16 read_op(offs_t pc) { return code_ram[pc & 0x3ff]; }
static u16 read_data(offs_t addr)
{
	addr &= 0x3ff;
	if (addr >= 0x70 && addr <= 0x7e) return fifo_peek_r(addr - 0x70);
	if (addr >= 0xd0 && addr <= 0xde) return fifo_status_r(addr - 0xd0);
	if (addr >= 0xe0 && addr <= 0xe3) return outfifo_status_r(addr - 0xe0);
	switch (addr) {
	case 0xea : return mame_rand();
	case 0xec : return dspp_semaphore_status_r();
	case 0xed : return dspp_semaphore_data_r();
	case 0xee : return dspp_pc_r();
	case 0xef : return dspp_clock_r();
	case 0x3ee : return tick_r();
	}
	if (addr >= 0xf0 && addr <= 0xfe) return fifo_pop_r(addr - 0xf0);
	if (addr >= 0x200 && addr <= 0x2ff) addr -= 0x100;
	return data_ram[addr];
}

static void write_data(offs_t addr, u16 data)
{
	addr &= 0x3ff;
	if (addr >= 0x70 && addr <= 0x7e) {
		fifo_head_w(addr - 0x70, data);
		return;
	}
	if (addr >= 0x3f0 && addr <= 0x3f3) {
		outfifo_w(addr - 0x3f0, data);
		return;
	}
	switch (addr) {
	case 0xee : pc_w(data); return;
	case 0xef : case 0x3ef : clock_w(data); return;
	case 0x3eb : m_core->m_flag_audlock = BIT(data, 15); return;
	case 0x3ec : semaphore_ack_w(data); return;
	case 0x3ed : m_semaphore_status = 4; m_semaphore_data = data; return;
	case 0x3ee : tick_w(data); return;
	case 0x3fe : case 0x3ff : output_w(addr - 0x3fe, data); return;
	}
	if (addr >= 0x200 && addr <= 0x2ff) addr -= 0x100;
	data_ram[addr] = data;
}

void dspp_host_semaphore_w(u32 data)
{
	m_semaphore_status = 8;
	m_semaphore_data = data;
}

void dspp_run(int cycles)
{
	m_core->m_icount = cycles;
	do {
		const int start = m_core->m_icount;
		update_ticks();
		bool serviced = update_fifo_dma();
		if (!m_core->m_flag_sleep && (m_core->m_dspx_control & DSPX_CONTROL_GWILLING)) {
			m_core->m_op = read_op(m_core->m_pc);
			update_pc();
			if (BIT(m_core->m_op, 15))
				exec_control();
			else
				exec_arithmetic();
		} else if (!serviced && !m_frame_sync) {
			/*
			 * The program completes once per frame and then sleeps. While it
			 * sleeps only the FIFO DMA changes the state, and a cycle in which
			 * no channel needed service is followed by other idle cycles until
			 * the next frame restarts the program. Skip them at once, stopping
			 * exactly at the frame boundary, because the per cycle loop is
			 * most of the emulation time. A pending frame sync restarts the
			 * program at the end of this cycle, so nothing can be skipped.
			 */
			int skip = m_core->m_icount;
			if (!m_core->m_flag_audlock && m_frame_counter - 1 < skip)
				skip = m_frame_counter - 1;
			if (skip > 0) {
				m_core->m_icount -= skip;
				m_core->m_tclock -= skip;
			}
		}
		m_frame_counter -= start - m_core->m_icount;
		if (m_frame_sync || (!m_core->m_flag_audlock && m_frame_counter <= 0))
			new_frame();
	} while (m_core->m_icount > 0);
}

void dspp_reset(void)
{
	m_core->m_pc = 0;
	m_core->m_stack_ptr = 0;
	m_output_fifo_start = 0;
	m_output_fifo_count = 0;
	m_semaphore_status = 0;
	m_semaphore_data = 0;

	m_core->m_flag_audlock = 0;
	m_core->m_flag_sleep = 0;
	m_core->m_stack_ptr = 0;
	m_core->m_writeback = ~1;
	m_frame_counter = m_frame_period;
	m_frame_sync = false;
	m_dma_idle = false;
	set_rmap(0, 0);

	m_core->m_partial_int = 0;
	update_host_interrupt();
}

static void update_pc(void)
{
	++m_core->m_pc;
}

static void update_ticks(void)
{
	--m_core->m_tclock;
	--m_core->m_icount;
}

static uint32_t get_interrupt_state(void)
{
	uint32_t host_int = m_core->m_partial_int;

	if (m_dspx_dmanext_int & m_dspx_dmanext_enable)
		host_int |= DSPX_F_INT_DMANEXT;

	if (m_dspx_consumed_int & m_dspx_consumed_enable)
		host_int |= DSPX_F_INT_CONSUMED;

	return host_int;
}

static void update_host_interrupt(void)
{
	clio_dspp_interrupt(get_interrupt_state() & m_dspx_int_enable ? ASSERT_LINE : CLEAR_LINE);
}

static void parse_operands(uint32_t numops)
{
	uint32_t addr, val = 0xBAD;
	uint32_t opidx = 0;
	uint32_t operand = 0;
	uint32_t numregs = 0;

	for (uint32_t i = 0; i < MAX_OPERANDS; ++i) {
		m_core->m_operands[i].value = -1;
		m_core->m_operands[i].addr = -1;
	}

	m_core->m_opidx = 0;

	while (opidx < numops) {
		operand = read_op(m_core->m_pc);
		update_pc();
		update_ticks();

		if (operand & 0x8000) {
			if ((operand & 0xc000) == 0xc000) {
				if (operand & 0x2000) {
					val = (operand & 0x1fff) << 3;
				} else {
					val = (uint16_t)(sign_extend(operand, 13));
				}
				m_core->m_operands[opidx++].value = val;
			} else if ((operand & 0xe000) == 0x8000) {
				addr = operand & 0x03ff;

				if (operand & 0x0400) {
					addr = read_data(addr);
				}
				m_core->m_operands[opidx].addr = addr;

				if (operand & 0x0800) {
					m_core->m_writeback = addr;
				}
				opidx++;
			} else if ((operand & 0xe000) == 0xa000) {
				numregs = (operand & 0x0400) ? 2 : 1;
			}
		} else {
			numregs = 3;
		}

		if (numregs > 0) {
			uint32_t shifter, regdi;

			for (uint32_t i = 0; i < numregs; ++i) {
				shifter = ((numregs - i) - 1) * 5;
				regdi = (operand >> shifter) & 0x1f;
				addr = translate_reg(regdi & 0xf);

				if (regdi & 0x0010) {
					addr = read_data(addr);
				}

				if (numregs == 2) {
					if ((i == 0) && (operand & 0x1000))
						m_core->m_writeback = addr;
					else if ((i == 1) && (operand & 0x0800))
						m_core->m_writeback = addr;
				} else if (numregs == 1) {
					if (operand & 0x800)
						m_core->m_writeback = addr;
				}

				m_core->m_operands[opidx++].addr = addr;
			}
			numregs = 0;
		}
	}
}

static uint16_t read_next_operand(void)
{
	int32_t value = m_core->m_operands[m_core->m_opidx].value;

	if (value < 0) {
		value = read_data(m_core->m_operands[m_core->m_opidx].addr);
	}

	++m_core->m_opidx;

	return value;
}

static void write_next_operand(uint16_t value)
{
	int32_t addr = m_core->m_operands[m_core->m_opidx].addr;

	assert(addr != -1);

	write_data(addr, value);

	++m_core->m_opidx;
}

static void push_pc(void)
{
	if (m_core->m_stack_ptr < PC_STACK_DEPTH)
		m_core->m_stack[m_core->m_stack_ptr++] = m_core->m_pc;
	else
		fatalerror("DSPP stack overflow!");
}

static uint16_t pop_pc(void)
{
	if (m_core->m_stack_ptr == 0)
		fatalerror("DSPP stack underflow!");

	return m_core->m_stack[--m_core->m_stack_ptr];
}

static void set_rbase(uint32_t base, uint32_t addr)
{
	switch (base) {
	case 4 :
		m_core->m_rbase[1] = addr + 4 - base;
		break;
	case 0 :
		m_core->m_rbase[0] = addr;
		m_core->m_rbase[1] = addr + 4 - base;
	/* fall through */

	case 8 :
		m_core->m_rbase[2] = addr + 8 - base;
	/* fall through */
	case 12 :
		m_core->m_rbase[3] = addr + 12 - base;
		break;
	}
}

static void set_rmap(uint32_t rmap, uint32_t rbase)
{
	m_core->m_rmap = rmap;
	m_core->m_rbase_xor = rbase;

	for (uint32_t group = 0; group < 4; group++) {
		const bool x = BIT(group, 0);
		const bool y = BIT(group, 1);
		bool sel;

		switch (rmap) {
		case 4 :  sel = y; break;
		case 5 :  sel = !y; break;
		case 6 :  sel = x && y; break;
		case 7 :  sel = x || y; break;
		default : sel = x; break;
		}
		m_core->m_rbase[group] = ((y << 9) | (sel << 8) | (x << 2)) ^ rbase;
	}
}

static uint16_t translate_reg(uint16_t reg)
{
	uint32_t base = (reg >> 2) & 3;
	return m_core->m_rbase[base] + reg - (reg & ~3);
}

static void exec_super_special(void)
{
	uint32_t sel = (m_core->m_op >> 7) & 7;

	switch (sel) {
	case 1 :
	{
		m_core->m_pc = m_core->m_acc >> 4;
		break;
	}
	case 2 :
	{
		set_rmap(m_core->m_rmap, (m_core->m_op & 0x3f) << 2);
		break;
	}
	case 3 :
	{
		set_rmap(m_core->m_op & 7, m_core->m_rbase_xor);
		break;
	}
	case 4 :
	{
		m_core->m_pc = pop_pc();
		break;
	}
	case 5 :
	{
		break;
	}

	case 7 :
	{
		--m_core->m_pc;
		m_core->m_flag_sleep = 1;
		break;
	}

	case 0 :
	case 6 :
		break;
	}
}

static void exec_special(void)
{
	switch ((m_core->m_op >> 10) & 7) {
	case 0 :
	{
		exec_super_special();
		break;
	}
	case 1 :
	{
		m_core->m_pc = m_core->m_op & 0x3ff;
		break;
	}
	case 2 :
	{
		push_pc();
		m_core->m_pc = m_core->m_op & 0x3ff;
		break;
	}
	case 3 :
	{
		break;
	}
	case 4 :
	{
		uint32_t regdi = m_core->m_op & 0x3f;
		uint32_t addr = translate_reg(regdi & 0xf);

		if (regdi & 0x0010) {
			addr = read_data(addr);
		}

		parse_operands(1);
		write_data(addr, read_next_operand());
		break;
	}
	case 5 :
	{
		set_rbase((m_core->m_op & 3) << 2, m_core->m_op & 0x3fc);
		break;
	}
	case 6 :
	{
		parse_operands(1);
		write_data(m_core->m_op & 0x3ff, read_next_operand());
		break;
	}
	case 7 :
	{
		parse_operands(1);
		uint32_t addr = read_data(m_core->m_op & 0x3ff);
		write_data(addr, read_next_operand());
		break;
	}

	default :
		break;
	}
}

static void exec_branch(void)
{
	uint32_t mode = (m_core->m_op >> 13) & 3;
	uint32_t select = (m_core->m_op >> 12) & 1;
	uint32_t mask = (m_core->m_op >> 10) & 3;

	bool flag0, flag1;

	if (select == 0) {
		flag0 = m_core->m_flag_neg;
		flag1 = m_core->m_flag_over;
	} else {
		flag0 = m_core->m_flag_carry;
		flag1 = m_core->m_flag_zero;
	}

	bool mask0 = (mask & 2) != 0;
	bool mask1 = (mask & 1) != 0;

	bool branch = (flag0 || !mask0) && (flag1 || !mask1);

	if (mode == 2)
		branch = !branch;

	if (branch)
		m_core->m_pc = m_core->m_op & 0x3ff;
}

static void exec_complex_branch(void)
{
	uint32_t type = (m_core->m_op >> 10) & 7;

	const bool c = m_core->m_flag_carry;
	const bool z = m_core->m_flag_zero;
	const bool n = m_core->m_flag_neg;
	const bool v = m_core->m_flag_over;
	const bool x = m_core->m_flag_exact;

	bool branch = false;

	switch (type) {
	case 0 :
		branch = (n && !v) || (!n && v);
		break;
	case 1 :
		branch = ((n && !v) || (!n && v)) || z;
		break;
	case 2 :
		branch = ((n && v) || (!n && !v));
		break;
	case 3 :
		branch = ((n && v) || (!n && !v)) && !z;
		break;
	case 4 :
		branch = c && !z;
		break;
	case 5 :
		branch = !c || z;
		break;
	case 6 :
		branch = x;
		break;
	case 7 :
		branch = !x;
		break;
	}

	if (branch)
		m_core->m_pc = m_core->m_op & 0x3ff;
}

static void exec_control(void)
{
	uint32_t mode = (m_core->m_op >> 13) & 3;

	switch (mode) {
	case 0 :
	{
		exec_special();
		break;
	}

	case 1 : case 2 :
	{
		exec_branch();
		break;
	}

	case 3 :
	{
		exec_complex_branch();
		break;
	}

	default :
		fatalerror("Invalid DSPP control instruction mode");
		break;
	}
}

static void exec_arithmetic(void)
{
	uint32_t numops = (m_core->m_op >> 13) & 3;
	uint32_t muxa = (m_core->m_op >> 10) & 3;
	uint32_t muxb = (m_core->m_op >> 8) & 3;
	uint32_t alu_op = (m_core->m_op >> 4) & 0xf;
	uint32_t barrel_code = m_core->m_op & 0xf;

	int32_t mul_res = 0;
	uint32_t alu_res = 0;

	if (numops == 0 && ((muxa == 1) || (muxa == 2) || (muxb == 1) || (muxb == 2)))
		numops = 4;

	if (barrel_code == 8)
		++numops;

	parse_operands(numops);

	if (muxa == 3 || muxb == 3) {
		uint32_t mul_sel = (m_core->m_op >> 12) & 1;

		int32_t op1 = (int16_t)(read_next_operand());
		int32_t op2 = (int16_t)(mul_sel ? read_next_operand() : m_core->m_acc >> 4);

		mul_res = (op1 * op2) >> 11;
	}

	int32_t alu_a, alu_b;

	switch (muxa) {
	case 0 :
	{
		alu_a = m_core->m_acc;
		break;
	}
	case 1 : case 2 :
	{
		alu_a = read_next_operand() << 4;

		break;
	}
	case 3 :
	{
		alu_a = mul_res;
		break;
	}
	}

	switch (muxb) {
	case 0 :
	{
		alu_b = m_core->m_acc;
		break;
	}
	case 1 : case 2 :
	{
		alu_b = read_next_operand() << 4;
		break;
	}
	case 3 :
	{
		alu_b = mul_res;
		break;
	}
	}

	alu_a &= 0x00fffff;
	alu_b &= 0x00fffff;

	switch (alu_op) {
	case 0 :
	{
		alu_res = alu_a;
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 1 :
	{
		alu_res = -alu_b;
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 2 :
	{
		alu_res = alu_a + alu_b;
		m_core->m_flag_over = (((alu_a & 0x80000) == (alu_b & 0x80000) && (alu_a & 0x80000) != (alu_res & 0x80000)));
		m_core->m_flag_carry = (alu_res & 0x00100000) != 0;
		break;
	}
	case 3 :
	{
		alu_res = alu_a + (m_core->m_flag_carry << 4);
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = (alu_res & 0x00100000) != 0;
		break;
	}
	case 4 :
	{
		alu_res = alu_a - alu_b;
		m_core->m_flag_over = ((alu_a & 0x80000) == (~alu_b & 0x80000) && (alu_a & 0x80000) != (alu_res & 0x80000));
		m_core->m_flag_carry = (alu_res & 0x00100000) != 0;
		break;
	}
	case 5 :
	{
		alu_res = alu_a - (m_core->m_flag_carry << 4);
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = (alu_res & 0x00100000) != 0;
		break;
	}
	case 6 :
	{
		alu_res = alu_a + 1;
		m_core->m_flag_over = !(alu_a & 0x80000) && (alu_res & 0x80000);
		m_core->m_flag_carry = 0;
		break;
	}
	case 7 :
	{
		alu_res = alu_a - 1;
		m_core->m_flag_over = (alu_a & 0x80000) && !(alu_res & 0x80000);
		m_core->m_flag_carry = 0;
		break;
	}
	case 8 :
	{
		alu_res = alu_a;
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 9 :
	{
		alu_res = ~alu_a;
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 10 :
	{
		alu_res = alu_a & alu_b;
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 11 :
	{
		alu_res = ~(alu_a & alu_b);
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 12 :
	{
		alu_res = alu_a | alu_b;
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 13 :
	{
		alu_res = ~(alu_a | alu_b);
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 14 :
	{
		alu_res = alu_a ^ alu_b;
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	case 15 :
	{
		alu_res = ~(alu_a ^ alu_b);
		m_core->m_flag_over = 0;
		m_core->m_flag_carry = 0;
		break;
	}
	}

	m_core->m_flag_neg = (alu_res & 0x00080000) != 0;
	m_core->m_flag_zero = (alu_res & 0x000ffff0) == 0;
	m_core->m_flag_exact = (alu_res & 0x0000000f) == 0;

	static const int32_t shifts[8] = { 0, 1, 2, 3, 4, 5, 8, 16 };

	if (barrel_code == 8)
		barrel_code = read_next_operand();

	if (barrel_code & 8) {
		uint32_t shift = shifts[(~barrel_code + 1) & 7];

		if (alu_op < 8) {
			m_core->m_acc = sign_extend(alu_res, 20) >> shift;
		} else {
			m_core->m_acc = (alu_res & 0xfffff) >> shift;
		}

	} else {
		uint32_t shift = shifts[barrel_code];

		if (shift == 16) {
			if (m_core->m_flag_over)
				m_core->m_acc = m_core->m_flag_neg ? 0x7ffff : 0xfff80000;
			else
				m_core->m_acc = sign_extend(alu_res, 20);
		} else {
			m_core->m_acc = sign_extend(alu_res << shift, 20);
		}
	}

	if (m_core->m_writeback >= 0) {
		write_data(m_core->m_writeback, m_core->m_acc >> 4);
		m_core->m_writeback = -1;
	} else if (m_core->m_opidx < numops) {
		write_next_operand(m_core->m_acc >> 4);
	}
}

static void write_dma_to_fifo(int32_t channel, int16_t value)
{
	struct fifo_dma* dma = &m_fifo_dma[channel];

	dma->m_fifo[dma->m_dma_ptr] = value;

	if (dma->m_depth < DMA_FIFO_DEPTH) {
		dma->m_dma_ptr = (dma->m_dma_ptr + 1) & DMA_FIFO_MASK;
		dma->m_depth += 1;
	} else {
		fatalerror("DMA TO FIFO OVERFLOW");
	}
}

static void write_dspp_to_fifo(int32_t channel, int16_t value)
{
	struct fifo_dma* dma = &m_fifo_dma[channel];

	m_dma_idle = false;

	dma->m_fifo[dma->m_dspi_ptr] = value;

	if (dma->m_depth < DMA_FIFO_DEPTH) {
		dma->m_dspi_ptr = (dma->m_dspi_ptr + 1) & DMA_FIFO_MASK;
		dma->m_depth += 1;
	} else {
		fatalerror("DSPP TO FIFO OVERFLOW");
	}
}

static int16_t read_fifo_to_dspp(int32_t channel)
{
	int16_t data = 0;

	struct fifo_dma* dma = &m_fifo_dma[channel];

	m_dma_idle = false;

	if (dma->m_depth > 0) {
		data = dma->m_fifo[dma->m_dspi_ptr];

		dma->m_dspi_ptr = (dma->m_dspi_ptr + 1) & DMA_FIFO_MASK;
		--dma->m_depth;

		if (dma->m_depth == 0) {
			if (m_dspx_channel_complete & (1 << channel)) {
				m_dspx_consumed_int |= 1 << channel;
				update_host_interrupt();
			}
		}

		dma->m_prev_current = data;
	} else {
		m_dspx_underover_int |= 1 << channel;
		update_host_interrupt();
		data = dma->m_prev_current;
	}

	return data;
}

static int16_t read_fifo_to_dma(int32_t channel)
{
	struct fifo_dma* dma = &m_fifo_dma[channel];

	uint32_t data = dma->m_fifo[dma->m_dma_ptr];

	if (dma->m_depth > 0) {
		dma->m_dma_ptr = (dma->m_dma_ptr + 1) & DMA_FIFO_MASK;
		dma->m_depth -= 1;
	} else {
	}
	return data;
}

static void process_next_dma(int32_t channel)
{
	struct fifo_dma* dma = &m_fifo_dma[channel];

	if (dma->m_current_count <= 0) {
		uint32_t chmask = 1 << channel;

		if (dma->m_next_valid) {
			dma->m_current_addr = dma->m_next_addr;
			dma->m_current_count = dma->m_next_count;

			if (!dma->m_go_forever)
				dma->m_next_valid = 0;

			m_dspx_channel_complete &= ~chmask;
			m_dspx_dmanext_int |= chmask;
			update_host_interrupt();
			clio_dspp_rollover(channel, 1);
		} else {
			m_dspx_channel_enable &= ~chmask;
		}
	}
}

static int16_t decode_sqxd(int8_t data, int16_t prev)
{
	int16_t temp = (int8_t)(data & 0xfe);
	int32_t expanded = (temp * abs(temp)) << 1;
	int16_t output;

	if (data & 1) {
		expanded = expanded >> 2;
		output = expanded + prev;
	} else {
		output = expanded;
	}

	return output;
}

static void service_output_dma(int32_t channel)
{
	struct fifo_dma* dma = &m_fifo_dma[channel];

	if (dma->m_current_count == 0)
		return;

	uint32_t count = dma->m_current_count;

	if (count > 4)
		count = 4;

	for (uint32_t i = 0; i < count; ++i) {
		uint16_t sample = read_fifo_to_dma(channel);

		three_do_dma_write8(dma->m_current_addr++, sample >> 8);
		three_do_dma_write8(dma->m_current_addr++, sample & 0xff);
	}

	dma->m_current_count -= count;

	process_next_dma(channel);
}

static void service_input_dma(int32_t channel)
{
	struct fifo_dma* dma = &m_fifo_dma[channel];

	if (dma->m_current_count == 0)
		return;

	uint32_t count = dma->m_current_count;

	if (count > 4)
		count = 4;

	bool is8bit = (m_dspx_channel_8bit & (1 << channel)) != 0;
	bool isSQXD = (m_dspx_channel_sqxd & (1 << channel)) != 0;

	if (is8bit) {
		for (uint32_t i = 0; i < count; ++i) {
			int16_t sample;
			int8_t curbyte = three_do_dma_read8(dma->m_current_addr++);

			if (isSQXD) {
				logerror("SQXD NOT TESTED!");

				sample = decode_sqxd(curbyte, dma->m_prev_value);
				dma->m_prev_value = sample;
			} else {
				sample = curbyte << 8;
			}

			write_dma_to_fifo(channel, sample);
		}
	} else {
		for (uint32_t i = 0; i < count; ++i) {
			int16_t sample;

			sample = three_do_dma_read8(dma->m_current_addr++) << 8;
			sample |= three_do_dma_read8(dma->m_current_addr++);

			write_dma_to_fifo(channel, sample);
		}
	}

	dma->m_current_count -= count;

	process_next_dma(channel);
}

/**
 * Service the highest priority channel that needs a transfer.
 * Return false when no channel needed it.
 */
static bool update_fifo_dma(void)
{
	if (m_dma_idle)
		return false;

	uint32_t mask = m_dspx_channel_enable & ~m_dspx_channel_complete;

	while (mask != 0) {
		uint32_t channel = 31 - __builtin_clz(mask);

		const struct fifo_dma* dma = &m_fifo_dma[channel];

		if (m_dspx_channel_direction & (1 << channel)) {
			if (dma->m_depth >= 4) {
				service_output_dma(channel);
				return true;
			}
		} else {
			if (dma->m_depth <= 4) {
				service_input_dma(channel);
				return true;
			}
		}

		mask &= (1 << channel) - 1;
	}

	m_dma_idle = true;
	return false;
}

static void output_w(offs_t offset, uint16_t data)
{
	m_outputs[offset] = data;
}

uint16_t dspp_pc_r(void)
{
	return m_core->m_pc;
}

static void pc_w(uint16_t data)
{
	m_core->m_pc = data;
}

uint16_t dspp_clock_r(void)
{
	return m_core->m_tclock;
}

static void clock_w(uint16_t data)
{
	m_core->m_tclock = data;
}

uint16_t dspp_semaphore_status_r(void)
{
	return m_semaphore_status;
}

uint16_t dspp_semaphore_data_r(void)
{
	return m_semaphore_data;
}

void dspp_host_semaphore_ack_w(uint16_t data)
{
	m_semaphore_status |= 1 << 1;
}

static void semaphore_ack_w(uint16_t data)
{
	m_semaphore_status |= 1 << 0;
}

void dspp_host_n_write(offs_t offset, u16 data)
{
	code_ram[offset & 0x3ff] = data;
}

u16 dspp_host_eo_read(offs_t offset)
{
	return read_data(0x300 + offset);
}

void dspp_host_ei_write(offs_t offset, u16 data)
{
	write_data(offset, data);
}

void dspp_host_gw_control_write(offs_t offset, u16 data)
{
	if (BIT(data, 2))
		dspp_reset();
	m_core->m_dspx_control = BIT(data, 0) ? DSPX_CONTROL_GWILLING : 0;
	if (data & ~5)
		logerror("host_gw_control_write: %02x\n", data);
}

static void new_frame(void)
{
	m_frame_counter = (m_frame_sync || m_frame_counter > 0) ? m_frame_period : m_frame_counter + m_frame_period;
	m_frame_sync = false;
	m_core->m_pc = 0;
	m_core->m_flag_sleep = 0;

	if (m_output_fifo_count == OUTPUT_FIFO_DEPTH)
		m_output_fifo_start = (m_output_fifo_start + 2) & OUTPUT_FIFO_MASK;
	else
		m_output_fifo_count += 2;
	const uint32_t end = (m_output_fifo_start + m_output_fifo_count - 2) & OUTPUT_FIFO_MASK;
	m_output_fifo[(end + 0) & OUTPUT_FIFO_MASK] = m_outputs[0];
	m_output_fifo[(end + 1) & OUTPUT_FIFO_MASK] = m_outputs[1];
}

void dspp_frame_sync(void)
{
	if (m_core->m_flag_audlock) {
		m_frame_sync = true;
	}
}

void dspp_host_tick_reset(bool default_period)
{
	if (default_period)
		m_frame_period = 568;
	new_frame();
}

static uint16_t tick_r(void)
{
	return m_tick;
}

static void tick_w(uint16_t data)
{
	m_tick = data;
	clio_dspp_interrupt(1);
	clio_dspp_interrupt(0);
}

static uint16_t fifo_peek_r(offs_t offset)
{
	struct fifo_dma* dma = &m_fifo_dma[offset];
	if (dma->m_depth == 0)
		return dma->m_prev_current;
	return dma->m_fifo[dma->m_dspi_ptr];
}

static void fifo_head_w(offs_t offset, uint16_t data)
{
	m_fifo_dma[offset].m_prev_current = data;
}

static uint16_t fifo_status_r(offs_t offset)
{
	return m_fifo_dma[offset].m_depth;
}

static uint16_t outfifo_status_r(offs_t offset)
{
	return m_fifo_dma[16 + offset].m_depth;
}

static uint16_t fifo_pop_r(offs_t offset)
{
	struct fifo_dma* dma = &m_fifo_dma[offset];
	const uint16_t data = read_fifo_to_dspp(offset);
	dma->m_prev_current = data;
	return data;
}

static void outfifo_w(offs_t offset, uint16_t data)
{
	struct fifo_dma* dma = &m_fifo_dma[16 + offset];
	if (dma->m_depth < DMA_FIFO_DEPTH)
		write_dspp_to_fifo(16 + offset, data);
}

uint16_t dspp_host_fifo_status_r(int channel)
{
	return m_fifo_dma[channel & 31].m_depth;
}

void dspp_host_fifo_init_w(uint32_t mask)
{
	m_dma_idle = false;
	for (int channel = 0; channel < NUM_DMA_CHANNELS; channel++) {
		if (BIT(mask, channel)) {
			struct fifo_dma* dma = &m_fifo_dma[channel];
			dma->m_dma_ptr = 0;
			dma->m_dspi_ptr = 0;
			dma->m_depth = 0;
			dma->m_prev_current = 0;
		}
	}
}

void dspp_host_dma_w(int channel, int reg, uint32_t data)
{
	struct fifo_dma* dma = &m_fifo_dma[channel & 31];
	switch (reg & 3) {
	case 0 : dma->m_current_addr = data; break;
	case 1 : dma->m_current_count = (data + 4) >> 1; break;
	case 2 : dma->m_next_addr = data; dma->m_next_valid = 1; dma->m_go_forever = 1; break;
	case 3 : dma->m_next_count = (data + 4) >> 1; dma->m_next_valid = 1; dma->m_go_forever = 1; break;
	}
}

uint32_t dspp_host_dma_r(int channel, int reg)
{
	struct fifo_dma* dma = &m_fifo_dma[channel & 31];
	switch (reg & 3) {
	case 0 : return dma->m_current_addr;
	case 1 : return (dma->m_current_count << 1) - 4;
	case 2 : return dma->m_next_addr;
	case 3 : return (dma->m_next_count << 1) - 4;
	}
	return 0;
}

void dspp_host_channel_enable_w(uint32_t set_mask, uint32_t clr_mask)
{
	m_dma_idle = false;
	m_dspx_channel_enable = (m_dspx_channel_enable | set_mask) & ~clr_mask;
	m_dspx_channel_complete &= ~set_mask;

	m_dspx_channel_direction = 0x000f0000;
}

uint16_t dspp_read_output_fifo(void)
{
	uint16_t data = 0;

	if (m_output_fifo_count == 0) {
		return m_output_fifo[m_output_fifo_start];
	}

	data = m_output_fifo[m_output_fifo_start];

	m_output_fifo_start = (m_output_fifo_start + 1) & OUTPUT_FIFO_MASK;
	--m_output_fifo_count;

	return data;
}

/**
 * Register the state of the machine
 */
void m3do_dspp_machine_state_save_register(void)
{
	int i;

	state_save_register_item("3do_dspp_core", 0, local_core.m_icount);
	state_save_register_item("3do_dspp_core", 0, local_core.m_pc);
	state_save_register_item_array("3do_dspp_core", 0, local_core.m_stack);
	state_save_register_item("3do_dspp_core", 0, local_core.m_stack_ptr);
	state_save_register_item_array("3do_dspp_core", 0, local_core.m_rbase);
	state_save_register_item("3do_dspp_core", 0, local_core.m_rmap);
	state_save_register_item("3do_dspp_core", 0, local_core.m_rbase_xor);
	state_save_register_item("3do_dspp_core", 0, local_core.m_acc);
	state_save_register_item("3do_dspp_core", 0, local_core.m_tclock);
	state_save_register_item("3do_dspp_core", 0, local_core.m_flag_carry);
	state_save_register_item("3do_dspp_core", 0, local_core.m_flag_zero);
	state_save_register_item("3do_dspp_core", 0, local_core.m_flag_neg);
	state_save_register_item("3do_dspp_core", 0, local_core.m_flag_over);
	state_save_register_item("3do_dspp_core", 0, local_core.m_flag_exact);
	state_save_register_item("3do_dspp_core", 0, local_core.m_flag_audlock);
	state_save_register_item("3do_dspp_core", 0, local_core.m_flag_sleep);
	state_save_register_item("3do_dspp_core", 0, local_core.m_partial_int);
	state_save_register_item("3do_dspp_core", 0, local_core.m_op);
	state_save_register_item("3do_dspp_core", 0, local_core.m_opidx);
	state_save_register_item("3do_dspp_core", 0, local_core.m_writeback);
	state_save_register_item("3do_dspp_core", 0, local_core.m_dspx_control);
	for (i = 0; i < MAX_OPERANDS; ++i) {
		state_save_register_item("3do_dspp_core", i, local_core.m_operands[i].value);
		state_save_register_item("3do_dspp_core", i, local_core.m_operands[i].addr);
	}
	state_save_register_item("3do_dspp", 0, m_dspx_int_enable);
	state_save_register_item("3do_dspp", 0, m_dspx_channel_8bit);
	state_save_register_item("3do_dspp", 0, m_dspx_channel_sqxd);
	state_save_register_item("3do_dspp", 0, m_dspx_dmanext_enable);
	state_save_register_item("3do_dspp", 0, m_dspx_consumed_enable);
	state_save_register_item("3do_dspp", 0, m_semaphore_status);
	state_save_register_item("3do_dspp", 0, m_semaphore_data);
	state_save_register_item("3do_dspp", 0, m_frame_period);
	state_save_register_item("3do_dspp", 0, m_frame_counter);
	state_save_register_item("3do_dspp", 0, m_tick);
	for (i = 0; i < 32; ++i) {
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_current_addr);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_current_count);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_next_addr);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_next_count);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_prev_value);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_prev_current);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_go_forever);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_next_valid);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_reserved);
		state_save_register_item_array("m_fifo_dma", i, m_fifo_dma[i].m_fifo);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_dma_ptr);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_dspi_ptr);
		state_save_register_item("m_fifo_dma", i, m_fifo_dma[i].m_depth);
	}
	state_save_register_item_array("3do_dspp", 0, m_outputs);
	state_save_register_item_array("3do_dspp", 0, m_output_fifo);
	state_save_register_item("3do_dspp", 0, m_output_fifo_start);
	state_save_register_item("3do_dspp", 0, m_output_fifo_count);
	state_save_register_item("3do_dspp", 0, m_dspx_channel_enable);
	state_save_register_item("3do_dspp", 0, m_dspx_channel_complete);
	state_save_register_item("3do_dspp", 0, m_dspx_channel_direction);
	state_save_register_item("3do_dspp", 0, m_dspx_dmanext_int);
	state_save_register_item("3do_dspp", 0, m_dspx_consumed_int);
	state_save_register_item("3do_dspp", 0, m_dspx_underover_int);
	state_save_register_item_array("3do_dspp", 0, code_ram);
	state_save_register_item_array("3do_dspp", 0, data_ram);
	state_save_register_memory("3do_dspp", 0, "m_frame_sync", &m_frame_sync, sizeof(m_frame_sync), 1);
	state_save_register_memory("3do_dspp", 0, "m_dma_idle", &m_dma_idle, sizeof(m_dma_idle), 1);
}

