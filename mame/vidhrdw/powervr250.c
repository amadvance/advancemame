// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/**
 * NEC / VideoLogic PowerVR 250 (PMX1, sold on cards as Neon 250).
 */

/*
 * Differences from MAME:
 * Use the legacy timer and video interfaces and a separate PMX1 CPU.
 * Read the scene synchronously, and draw it in the OSD async thread
 * (osd_async_run) with the rows in parallel with OpenMP. It's waited for
 * before the next scene, and when its pixels are displayed or accessed.
 * Keep decoded textures in a page-invalidated cache. Clear the accumulation
 * buffer at each scene, because its old content is not in the save states.
 * The PMX1 sees the end of a render in the interrupt status until it clears
 * it, even if the host has already cleared its own, because the delays used by
 * MAME to let the PMX1 look first are not enough with the legacy scheduler.
 */

#include "driver.h"
#include "osdepend.h"
#include "powervr250.h"
#include <stdbool.h>
#include <math.h>

typedef UINT8 u8;
typedef UINT16 u16;
typedef UINT32 u32;
typedef UINT64 u64;
typedef INT16 s16;
typedef INT32 s32;

#define BITS2(x, n) BIT(x, n)
#define BITS3(x, n, len) (((x) >> (n)) & ((1U << (len)) - 1))
#define SELECT_BITS(_1, _2, _3, NAME, ...) NAME
#define BITS(...) SELECT_BITS(__VA_ARGS__, BITS3, BITS2)(__VA_ARGS__)
#define CLAMP(x, lo, hi) MIN(MAX(x, lo), hi)
#define TILE_WIDTH 32
#define TILE_HEIGHT 16
#define BAND_HEIGHT 4 /* rows drawn together by a thread, a divisor of TILE_HEIGHT */
#define TA_STRIP_WORDS (8 * 18)
#define MAX_SPANS 64
#define MAX_REGIONS 0x10000
#define MAX_POINTERS 0x100000
#define PAGE_SHIFT 12
#define TEXTURE_BUCKETS 4096
#define MAX_KEPT_TEXELS (16 * 1024 * 1024)

static unsigned popcount(u32 value) { return __builtin_popcount(value); }
static unsigned trailing_zeroes(u32 value) { return __builtin_ctz(value); }
static u32 bitmask(int bits) { return bits == 32 ? ~0U : (1U << bits) - 1; }
static int sign_extend(u32 data, int bits)
{
	u32 sign = 1U << (bits - 1);
	return ((data & ((sign << 1) - 1)) ^ sign) - sign;
}
static void (*irq_callback)(int);
enum    {
	REG_THREAD_ENABLE   = 0x000,
	REG_THREAD_RECOVER  = 0x008,
	REG_RESET_VECTOR_LO = 0x010,
	REG_RESET_VECTOR_HI = 0x011,
	REG_SOFT_INTERRUPT  = 0x012,
	REG_VIDEO_CLOCK_DIV = 0x013,
	REG_DAC_FLOW        = 0x0a0,
	REG_DAC_HS_FRONT    = 0x0a3,
	REG_DAC_HS_BACK     = 0x0a4,
	REG_DAC_HS_WIDTH    = 0x0a5,
	REG_DAC_SYNC        = 0x0a6,
	REG_DAC_CONTROL     = 0x0a9,
	REG_THREAD_KICKER   = 0x100,
	REG_INDEX_ADDRESS   = 0x104,
	REG_INDEX_DATA      = 0x105,
	REG_IIC_A           = 0x118,
	REG_IIC_B           = 0x119,
	REG_DAC_PLL0        = 0x120,
	REG_DAC_PLL1        = 0x121,
	REG_DAC_LINE_COMPARE = 0x128,
	REG_DAC_LINE_COUNT  = 0x129,
	REG_INTERRUPT_STATUS = 0x14c,
	REG_INTERRUPT_MASK  = 0x14d,
	REG_VGA_PAGE        = 0x168,
	REG_SOFTWARE_RESET  = 0x169,
	REG_PCI_DEVICE_ID   = 0x258,
	REG_PCI_VENDOR_ID   = 0x259,
	REG_SDRAM_CONFIG0   = 0x280,
	REG_3D_ADDRESS_BASE = 0x286,
	REG_FB_OFFSET       = 0x287
};
enum    {
	IRQ_DAC_LINE = 1U << 0,
	IRQ_DAC_VS   = 1U << 2,
	IRQ_PVR      = 1U << 7,
	IRQ_C1_0     = 1U << 8,
	IRQ_MASTER   = 1U << 15
};
enum    {
	REG3D_START_RENDER      = 0x014,
	REG3D_OBJECT_BASE       = 0x020,
	REG3D_REGION_BASE       = 0x02c,
	REG3D_INDEX_REF         = 0x040,
	REG3D_WRITE_CONTROL1    = 0x048,
	REG3D_WRITE_STRIDE      = 0x04c,
	REG3D_INDEX_FB_OFFSET   = 0x054,
	REG3D_TEXTURE_REF       = 0x05c,
	REG3D_TEXTURE_FB_OFFSET = 0x064,
	REG3D_WRITE_X_CLIP      = 0x068,
	REG3D_WRITE_Y_CLIP      = 0x06c,
	REG3D_SHADOW_SCALE      = 0x074,
	REG3D_CULL_VALUE        = 0x078,
	REG3D_HALF_OFFSET       = 0x080,
	REG3D_BACKGROUND_DEPTH  = 0x088,
	REG3D_BACKGROUND_TAG    = 0x08c,
	REG3D_SORT_CONTROL      = 0x098,
	REG3D_WRITE_CONTROL2    = 0x0a4,
	REG3D_FOG_TABLE_COLOR   = 0x0b0,
	REG3D_FOG_VERTEX_COLOR  = 0x0b4,
	REG3D_FOG_DENSITY       = 0x0b8,
	REG3D_FOG_CLAMP_MAX     = 0x0bc,
	REG3D_FOG_CLAMP_MIN     = 0x0c0,
	REG3D_TEXTURE_CONTROL   = 0x0e4,
	REG3D_SCALER_CONTROL    = 0x0f4,
	REG3D_FOG_TABLE         = 0x200
};
enum    {
	TA_MTILE_OLAP = 1U << 0,
	TA_AA_X       = 1U << 1,
	TA_HALFCULL   = 1U << 2,
	TA_CULL       = 1U << 3,
	TA_Z          = 1U << 4,
	TA_COPY       = 1U << 5,
	TA_SHAD       = 1U << 6,
	TA_AA_Y       = 1U << 7,

	TA_CO         = 1U << 30,
	TA_EOL        = 1U << 31
};

typedef struct { u8 left, right, top, bottom; } ta_box;
static const ta_box empty_box = { 1, 0, 1, 0 };
typedef struct {
	u32 address;
	u16 line, lines, pixels;
	u8 format;
	bool blank;
} dac_span;

static const u32 m_vram_size = 32 * 1024 * 1024;
static const u32 m_mask = 32 * 1024 * 1024 - 1;
static u32* m_vram;
static u32* page_written;
static u32 render_serial;
static bool draw_pending; /* a scene is queued in the async thread */
static unsigned draw_id;
static u32 draw_first; /* memory written by the queued scene */
static u32 draw_size;
static u32 draw_read_first; /* memory with the textures read by the queued scene */
static u32 draw_read_size;
static mame_timer* m_dac_timer;
static mame_timer* m_render_timer;
static u32 m_config[0x40];
static u8 m_core_pll[4];
static u16 m_implicit[0x400];
static u32 m_war;
static u32 m_rar[2];
static u32 m_regs3d[0x200];
static u16 m_index_low;
static bool m_index_low_held;
static bool m_irq_level;
static bool m_render_ended; /* end of the last render, not yet cleared by the PMX1 */
static u32 m_ta_list_page[4];
static u64 m_ta_setup;
static u64 m_ta_clip;
static u32 m_ta_copy_dest;
static u32 m_ta_copy_limit;
static u32 m_ta_copy_words;
static bool m_ta_tiling;
static u16 m_ta_list_words;
static u16 m_ta_list_position;
static u32 m_ta_vertex_page[2];
static u32 m_ta_header[5];
static u8 m_ta_header_words;
static u32 m_ta_pointer;
static ta_box m_ta_triangle[6];
static ta_box m_ta_strip;
static u8 m_ta_tile_x;
static u8 m_ta_tile_y;
static u64 m_ta_status;
static u32 m_dac_reg[4];
static u32 m_dac_pll;
static bool m_dac_busy;
static u16 m_dac_line;
static u16 m_dac_htotal;
static dac_span m_dac_feeding[MAX_SPANS];
static dac_span m_dac_showing[MAX_SPANS];
static u8 m_dac_feeding_count;
static u8 m_dac_showing_count;

static u32 reg3d(u16 index) { return m_regs3d[index >> 2]; }
static u8 byte(u32 address) { return m_vram[(address & m_mask) >> 2] >> (8 * (address & 3)); }
static u16 word(u32 address) { return m_vram[(address & m_mask) >> 2] >> (8 * (address & 2)); }
static u32 dword(u32 address) { return m_vram[(address & m_mask) >> 2]; }
static void render(void);
static void render_init(void);
static void update_irq(void);
static void index_data_w(u16 data);
static void ta_next_status(void);
static bool ta_next_strip(void);
static u32 ta_find_tile(void);
static u32 core_frequency(void);
static u32 pixel_frequency(void);
static void render_done(int param);
static void dac_span_done(int param);

void pvr250_init(void (*irq)(int))
{
	irq_callback = irq;
	m_vram = auto_malloc(m_vram_size);
	page_written = auto_malloc((m_vram_size >> PAGE_SHIFT) * sizeof(*page_written));
	memset(page_written, 0, (m_vram_size >> PAGE_SHIFT) * sizeof(*page_written));
	render_serial = 0;
	draw_pending = false;
	draw_size = 0;
	draw_read_size = 0;
	memset(m_vram, 0, m_vram_size);
	m_dac_timer = timer_alloc(dac_span_done);
	m_render_timer = timer_alloc(render_done);
	render_init();
}

/**
 * Wait for the scene drawn in the async thread.
 */
static void draw_wait(void)
{
	if (draw_pending) {
		osd_async_wait(draw_id);
		draw_pending = false;
		draw_size = 0;
		draw_read_size = 0;
	}
}

u32 pvr250_fb_read(u32 address)
{
	if (address - draw_first < draw_size)
		draw_wait();
	return address < m_vram_size ? m_vram[address >> 2] : 0;
}

void pvr250_fb_write(u32 address, u32 data, u32 mask)
{
	if (address - draw_first < draw_size || address - draw_read_first < draw_read_size)
		draw_wait();
	if (address < m_vram_size) {
		u32* dest = &m_vram[address >> 2];
		*dest = (*dest & ~mask) | (data & mask);
		page_written[address >> PAGE_SHIFT] = render_serial;
	}
}

static void mark_written(u32 offset, u32 bytes)
{
	if (!bytes)
		return;
	u32 first = (offset & m_mask) >> PAGE_SHIFT;
	u32 last = ((offset + bytes - 1) & m_mask) >> PAGE_SHIFT;
	for (u32 page = first; ; page = (page + 1) & (m_mask >> PAGE_SHIFT)) {
		page_written[page] = render_serial;
		if (page == last)
			break;
	}
}

static s32 tile_of(float coordinate, int size) { return CLAMP(floorf(coordinate / size), -1.0f, 128.0f); }
void pvr250_reset(void)
{
	memset(m_config, 0, sizeof(m_config));
	m_config[0x00 / 4] = 0x00671033;
	m_config[0x08 / 4] = 0x03000002;

	m_core_pll[1] = 0x21;
	m_core_pll[2] = 0x00;
	m_core_pll[3] = 0x00;
	cpunum_set_clock(2, core_frequency());

	memset(m_implicit, 0, sizeof(m_implicit));
	m_implicit[REG_THREAD_ENABLE] = 0x0001;
	m_implicit[REG_RESET_VECTOR_LO] = 0xfff8;
	m_implicit[REG_RESET_VECTOR_HI] = 0x0403;
	m_implicit[REG_DAC_PLL0] = 0x0021;
	m_implicit[REG_INTERRUPT_MASK] = 0xffff;
	m_implicit[REG_SOFTWARE_RESET] = 0x7fff;
	m_implicit[REG_PCI_DEVICE_ID] = 0x0067;
	m_implicit[REG_PCI_VENDOR_ID] = 0x1033;
	m_implicit[REG_SDRAM_CONFIG0] = 0x8981;
	m_implicit[0x281] = 0x1040;
	m_implicit[0x282] = 0x3101;
	m_implicit[0x283] = 0x0020;
	m_implicit[0x284] = 0x001f;
	m_implicit[0x285] = 0x0003;
	m_implicit[0x289] = 0x00ff;
	m_implicit[0x28b] = 0x00ff;
	m_implicit[0x28d] = 0x00ff;
	m_implicit[0x292] = 0xffff;

	m_war = 0;
	m_rar[0] = m_rar[1] = 0;
	memset(m_regs3d, 0, sizeof(m_regs3d));
	m_index_low = 0;
	m_index_low_held = false;
	m_render_ended = false;
	update_irq();

	pmx1_set_reset_vector(((u32)(m_implicit[REG_RESET_VECTOR_HI]) << 16) | m_implicit[REG_RESET_VECTOR_LO]);
	pmx1_set_fb_offset(m_implicit[REG_FB_OFFSET] & 0x3f);
	for (u32 thread = 0; thread < 4; thread++)
		pmx1_set_thread_enable(thread, BITS(m_implicit[REG_THREAD_ENABLE + thread], 0));
	pmx1_core_reset_w(BITS(m_implicit[REG_SOFTWARE_RESET], 2));

	memset(m_ta_list_page, 0, sizeof(m_ta_list_page));
	m_ta_setup = 0;
	m_ta_clip = 0;
	m_ta_copy_dest = 0;
	m_ta_copy_limit = 0;
	m_ta_copy_words = 0;
	m_ta_tiling = false;
	m_ta_list_words = 0;
	m_ta_list_position = 0;
	memset(m_ta_vertex_page, 0, sizeof(m_ta_vertex_page));
	memset(m_ta_header, 0, sizeof(m_ta_header));
	m_ta_header_words = 3;
	m_ta_pointer = 0;
	for (int i = 0; i < 6; ++i) m_ta_triangle[i] = empty_box;
	m_ta_strip = empty_box;
	m_ta_tile_x = m_ta_strip.left;
	m_ta_tile_y = m_ta_strip.top;
	m_ta_status = TA_EOL;
	timer_adjust(m_render_timer, TIME_NEVER, 0, 0);

	memset(m_dac_reg, 0, sizeof(m_dac_reg));
	m_dac_pll = m_implicit[REG_DAC_PLL0];
	m_dac_busy = false;
	m_dac_line = 0;
	m_dac_htotal = 0;
	m_dac_feeding_count = 0;
	m_dac_showing_count = 0;
	timer_adjust(m_dac_timer, TIME_NEVER, 0, 0);
}

static u32 pll_frequency(u32 m, u32 n, u32 p)
{

	const u32 divider = (m + 1) << popcount(p);
	return (u32)((u64)(14318181) * (n + 1) / divider);
}

static u32 core_frequency(void)
{
	return pll_frequency(BITS(m_core_pll[1], 0, 5), (BITS(m_core_pll[2], 0, 4) << 3) | BITS(m_core_pll[1], 5, 3), BITS(m_core_pll[2], 4, 3));
}

static u32 pixel_frequency(void)
{

	return pll_frequency(BITS(m_dac_pll, 0, 5), BITS(m_dac_pll, 5, 7), BITS(m_dac_pll, 12, 3));
}

u32 pvr250_config_r(offs_t offset)
{
	return m_config[offset & 0x3f];
}

void pvr250_config_w(offs_t offset, u32 data, u32 mem_mask)
{
	offset &= 0x3f;

	switch (offset) {
	case 0x00 / 4 :
	case 0x08 / 4 :
		break;

	case 0x70 / 4 :
	{

		const u32 before = m_config[offset];
		m_config[offset] = (m_config[offset] & ~mem_mask) | (data & mem_mask);
		if (BITS(m_config[offset], 14) && !BITS(before, 14)) {
			const u32 address = BITS(m_config[offset], 8, 6);
			if (address >= 1 && address <= 3)
				m_core_pll[address] = m_config[offset] & 0xff;
		}
	}
	break;

	default :
		m_config[offset] = (m_config[offset] & ~mem_mask) | (data & mem_mask);
		break;
	}
}

static void write_access_w(offs_t offset, u32 data, u32 mem_mask)
{

	m_war = (m_war & ~mem_mask) | (data & mem_mask);
	switch (BITS(m_war, 30, 2)) {
	case 0 :
		if (BITS(m_war, 26, 4) == 0x1)
			m_rar[0] = (m_war & 0xffff0000) | pvr250_implicit_r(BITS(m_war, 16, 10));
		else if (BITS(m_war, 26, 4) == 0x9)
			m_rar[1] = (m_war & 0xffff0000) | pvr250_implicit_r(BITS(m_war, 16, 10));
		else
			logerror("write access register %08x, unknown route\n", m_war);
		break;
	case 1 :
		pvr250_implicit_w(BITS(m_war, 16, 10), m_war & 0xffff, 0xffff);
		break;
	default :
		logerror("write access register %08x, neither read nor write\n", m_war);
		break;
	}
}

static void update_irq(void)
{

	const u16 mask = m_implicit[REG_INTERRUPT_MASK];
	const bool level = !(mask & IRQ_MASTER) && ((m_implicit[REG_INTERRUPT_STATUS] & ~mask & 0x7fff) != 0);
	if (level != m_irq_level) {
		m_irq_level = level;
		irq_callback(level ? 1 : 0);
	}
}

static void set_irq(u16 bits)
{

	m_implicit[REG_INTERRUPT_STATUS] |= bits & 0x7fff;
	update_irq();
}

static u32* memory(u32 address, u32 words)
{

	const u32 offset = address & 0x03fffffc;
	if ((address >> 26) != (m_implicit[REG_FB_OFFSET] & 0x3f) || offset >= m_vram_size || words > ((m_vram_size - offset) >> 2))
		return 0;
	return &m_vram[offset >> 2];
}

u16 pvr250_implicit_r(offs_t offset)
{
	offset &= 0x3ff;
	switch (offset) {
	case REG_INTERRUPT_STATUS :
		return m_implicit[offset] | ((m_implicit[offset] & 0x7fff) ? IRQ_MASTER : 0);

	case REG_INDEX_DATA :
	{
		const u32 data = m_regs3d[BITS(m_implicit[REG_INDEX_ADDRESS], 2, 9)];
		return BITS(m_implicit[REG_INDEX_ADDRESS], 15) ? (data >> 16) : data;
	}

	case REG_DAC_LINE_COUNT :
		return m_dac_line & 0x0fff;

	default :
		return m_implicit[offset];
	}
}

void pvr250_implicit_w(offs_t offset, u16 data, u16 mem_mask)
{
	offset &= 0x3ff;

	const u16 before = m_implicit[offset];
	const u16 after = (before & ~mem_mask) | (data & mem_mask);
	data &= mem_mask;

	switch (offset) {
	case REG_THREAD_ENABLE : case REG_THREAD_ENABLE + 1 : case REG_THREAD_ENABLE + 2 : case REG_THREAD_ENABLE + 3 :
		m_implicit[offset] = after & 1;
		pmx1_set_thread_enable(offset - REG_THREAD_ENABLE, BITS(after, 0));
		break;

	case REG_RESET_VECTOR_LO :
	case REG_RESET_VECTOR_HI :
		m_implicit[offset] = after;
		pmx1_set_reset_vector(((u32)(m_implicit[REG_RESET_VECTOR_HI]) << 16) | m_implicit[REG_RESET_VECTOR_LO]);
		break;

	case REG_SOFT_INTERRUPT :

		m_implicit[offset] = after;
		if (after & ~before & 0x000f)
			set_irq((after & ~before & 0x000f) << 8);
		break;

	case REG_THREAD_KICKER : case REG_THREAD_KICKER + 1 : case REG_THREAD_KICKER + 2 : case REG_THREAD_KICKER + 3 :
		pmx1_kick(offset - REG_THREAD_KICKER, data);
		break;

	case REG_INDEX_ADDRESS :

		m_implicit[offset] = after;
		m_index_low_held = false;
		break;

	case REG_INDEX_DATA :
		m_implicit[offset] = after;
		index_data_w(after);
		break;

	case REG_DAC_PLL1 :

		m_implicit[offset] = after;
		m_dac_pll = (BITS(after, 0, 2) << 16) | m_implicit[REG_DAC_PLL0];
		break;

	case REG_INTERRUPT_STATUS :

		m_implicit[offset] &= ~data;
		update_irq();
		break;

	case REG_INTERRUPT_MASK :
		m_implicit[offset] = after;
		update_irq();
		break;

	case REG_SOFTWARE_RESET :

		m_implicit[offset] = after;
		if (BITS(after, 2) && !BITS(before, 2))
			cpunum_set_clock(2, core_frequency());
		pmx1_core_reset_w(BITS(after, 2));
		break;

	case REG_FB_OFFSET :
		m_implicit[offset] = after;
		pmx1_set_fb_offset(after & 0x3f);

		break;

	default :
		m_implicit[offset] = after;
		break;
	}
}

/**
 * Read of an implicit register from the PMX1.
 * Before starting a render, its microcode polls the interrupt status for the
 * end of the previous one, and gives up only after about 60 ms. The interrupt
 * handler of the host clears the same bit in about 2 us, and in our scheduler
 * it normally runs before the PMX1 has the time to look. Then the PMX1 must
 * see the bit until it clears it, as it does before each render, otherwise
 * the games draw only about 16 images per second.
 */
u16 pvr250_core_implicit_r(offs_t offset)
{
	u16 data = pvr250_implicit_r(offset);
	if ((offset & 0x3ff) == REG_INTERRUPT_STATUS && m_render_ended)
		data |= IRQ_MASTER | IRQ_PVR;
	return data;
}

/**
 * Write of an implicit register from the PMX1.
 */
void pvr250_core_implicit_w(offs_t offset, u16 data)
{
	if ((offset & 0x3ff) == REG_INTERRUPT_STATUS && (data & IRQ_PVR))
		m_render_ended = false;
	pvr250_implicit_w(offset, data, 0xffff);
}

static void index_data_w(u16 data)
{

	const u16 index = m_implicit[REG_INDEX_ADDRESS];
	const u16 address = index & 0x07fc;
	u32* value_ref = &m_regs3d[address >> 2];
	if (!BITS(index, 15)) {
		(*value_ref) = ((*value_ref) & 0xffff0000) | data;
	} else if (!m_index_low_held) {
		m_index_low = data;
		m_index_low_held = true;
		return;
	} else {
		(*value_ref) = ((u32)(data) << 16) | m_index_low;
		m_index_low_held = false;
	}

	if (address == REG3D_START_RENDER) {

		render();
		timer_adjust(m_render_timer, TIME_IN_MSEC(2), 0, 0);
	}

	if (BITS(index, 14))
		m_implicit[REG_INDEX_ADDRESS] = (index & 0xf800) | ((index + 4) & 0x07ff);
}

static void render_done(int param)
{
	m_render_ended = true;
	set_irq(IRQ_PVR);
}

void pvr250_ta_instruction_w(u64 data)
{

	switch (BITS(data, 30, 2)) {
	case 0 :
		if (BITS(data, 29)) {
			m_ta_list_page[2] = BITS(data, 0, 20);
			m_ta_list_page[3] = BITS(data, 32, 20);
		} else if (!BITS(data, 63)) {
			m_ta_list_page[0] = BITS(data, 0, 20);
			m_ta_list_page[1] = BITS(data, 32, 20);
		} else {

			m_ta_list_words = BITS(data, 0, 12) + 1;
			m_ta_list_position = 0;
			m_ta_strip = empty_box;
			m_ta_tile_x = m_ta_strip.left;
			m_ta_tile_y = m_ta_strip.top;
			m_ta_tiling = true;
			if (m_ta_setup & (TA_AA_X | TA_AA_Y))
				logerror("TA: anti-aliasing is not emulated\n");
			if (m_ta_setup & TA_MTILE_OLAP)
				logerror("TA: macro tile overlap is not emulated\n");
			if (!(m_ta_setup & TA_COPY)) {
				logerror("TA: tiling without a copy of the strips is not emulated\n");
				m_ta_tiling = false;
			}
			ta_next_status();
		}
		break;

	case 1 :

		m_ta_copy_dest = BITS(data, 34, 30) << 2;
		m_ta_copy_limit = BITS(data, 0, 21) + 1;
		m_ta_copy_words = 0;
		break;

	case 2 :
		m_ta_setup = data;
		break;

	case 3 :
		m_ta_clip = data;
		break;
	}
}

u64 pvr250_ta_status_r(void)
{
	const u64 status = m_ta_status;

	{

		ta_next_status();
	}
	return status;
}

static void ta_next_status(void)
{

	m_ta_status = TA_EOL;
	if (!m_ta_tiling)
		return;

	u32 triangles = ta_find_tile();
	while (!triangles) {
		if (!ta_next_strip()) {
			m_ta_tiling = false;
			return;
		}
		triangles = ta_find_tile();
	}

	const u32 left = BITS(m_ta_setup, 56, 6);
	const u32 across = BITS(m_ta_setup, 48, 6) + 1 - left;
	const u32 tile = (m_ta_tile_x - left) + (m_ta_tile_y - BITS(m_ta_setup, 40, 7)) * across;
	m_ta_status = ((u64)(m_ta_pointer | triangles) << 32) | (tile & 0x1fff);
	m_ta_tile_x++;
}

static u32 ta_find_tile(void)
{

	const u32 clip = BITS(m_ta_clip, 62, 2);
	const u32 clip_left = BITS(m_ta_clip, 56, 6);
	const u32 clip_right = BITS(m_ta_clip, 48, 6);
	const u32 clip_top = BITS(m_ta_clip, 40, 7);
	const u32 clip_bottom = BITS(m_ta_clip, 32, 7);

	for ( ; m_ta_tile_y <= m_ta_strip.bottom; m_ta_tile_y++, m_ta_tile_x = m_ta_strip.left) {
		for ( ; m_ta_tile_x <= m_ta_strip.right; m_ta_tile_x++) {
			const bool inside = m_ta_tile_x >= clip_left && m_ta_tile_x <= clip_right && m_ta_tile_y >= clip_top && m_ta_tile_y <= clip_bottom;
			if (clip == 1 || (clip == 2 && !inside) || (clip == 3 && inside))
				continue;

			u32 triangles = 0;
			for (u32 i = 0; i < 6; i++) {
				const ta_box box = m_ta_triangle[i];
				if (m_ta_tile_x >= box.left && m_ta_tile_x <= box.right && m_ta_tile_y >= box.top && m_ta_tile_y <= box.bottom)
					triangles |= 0x40000000 >> i;
			}
			if (triangles)
				return triangles;
		}
	}
	return 0;
}

static bool ta_list_word(u32* data)
{
	if (m_ta_list_position >= m_ta_list_words)
		return false;

	const u32 address = (m_ta_list_page[m_ta_list_position >> 10] << 12) | ((m_ta_list_position & 0x3ff) << 2);
	const u32* const source = memory(address, 1);
	if (!source) {
		logerror("TA: control list at %08x is outside the frame buffer\n", address);
		return false;
	}
	*data = *source;
	m_ta_list_position++;
	return true;
}

static bool ta_next_strip(void)
{
	/* Copy each strip from the control list and compute the tiles touched
	 * by its triangles. The primary core constructs the per-tile lists. */

	const s32 first_x = BITS(m_ta_setup, 56, 6);
	const s32 last_x = MIN(BITS(m_ta_setup, 48, 6), BITS(m_ta_setup, 24, 6));
	const s32 first_y = BITS(m_ta_setup, 40, 7);
	const s32 last_y = MIN(BITS(m_ta_setup, 32, 7), BITS(m_ta_setup, 16, 7));

	u32 pointer;
	while (ta_list_word(&pointer)) {

		const bool two_volumes = BITS(pointer, 24) && (m_ta_setup & TA_SHAD);
		if (BITS(pointer, 31)) {
			if (!ta_list_word(&m_ta_vertex_page[0]) || !ta_list_word(&m_ta_vertex_page[1]))
				return false;
			m_ta_header_words = two_volumes ? 5 : 3;
			for (u32 i = 0; i < m_ta_header_words; i++) {
				if (!ta_list_word(&m_ta_header[i]))
					return false;
			}
		}

		const u32 mask = BITS(pointer, 25, 6);
		if (!mask)
			continue;

		const u32 size = 3 + BITS(pointer, 21, 3) * (two_volumes ? 2 : 1) + ((m_ta_setup & TA_Z) ? 1 : 0);
		const u32 words = (8 - trailing_zeroes(mask)) * size;

		const u32 start = BITS(pointer, 0, 10);
		const u32 here = MIN(words, 0x400 - start);
		const u32* const source = memory((m_ta_vertex_page[0] & 0xfffff000) | (start << 2), here);
		const u32* const more = (here < words) ? memory(m_ta_vertex_page[1] & 0xfffff000, words - here) : 0;
		if (!source || (here < words && !more)) {
			logerror("TA: strip %08x in pages %08x and %08x is outside the frame buffer\n", pointer, m_ta_vertex_page[0], m_ta_vertex_page[1]);
			return false;
		}
		u32 vertices[TA_STRIP_WORDS];
		memcpy(vertices, source, (here) * sizeof(*(source)));
		if (here < words)
			memcpy(vertices + here, more, (words - here) * sizeof(*(more)));

		m_ta_strip = empty_box;
		for (u32 i = 0; i < 6; i++) {
			ta_box* box = &m_ta_triangle[i];
			*box = empty_box;
			if (!BITS(pointer, 30 - i))
				continue;

			const float x[3] = { u2f(vertices[i * size]), u2f(vertices[(i + 1) * size]), u2f(vertices[(i + 2) * size]) };
			const float y[3] = { u2f(vertices[i * size + 1]), u2f(vertices[(i + 1) * size + 1]), u2f(vertices[(i + 2) * size + 1]) };
			if (!isfinite(x[0]) || !isfinite(x[1]) || !isfinite(x[2]) || !isfinite(y[0]) || !isfinite(y[1]) || !isfinite(y[2]))
				continue;

			const s32 left = MAX(first_x, tile_of(MIN(MIN(x[0], x[1]), x[2]), TILE_WIDTH));
			const s32 right = MIN(last_x, tile_of(MAX(MAX(x[0], x[1]), x[2]), TILE_WIDTH));
			const s32 top = MAX(first_y, tile_of(MIN(MIN(y[0], y[1]), y[2]), TILE_HEIGHT));
			const s32 bottom = MIN(last_y, tile_of(MAX(MAX(y[0], y[1]), y[2]), TILE_HEIGHT));
			if (left > right || top > bottom)
				continue;

			box->left = left;
			box->right = right;
			box->top = top;
			box->bottom = bottom;
			if (m_ta_strip.left > m_ta_strip.right) {
				m_ta_strip = *box;
			} else {
				m_ta_strip.left = MIN(m_ta_strip.left, box->left);
				m_ta_strip.right = MAX(m_ta_strip.right, box->right);
				m_ta_strip.top = MIN(m_ta_strip.top, box->top);
				m_ta_strip.bottom = MAX(m_ta_strip.bottom, box->bottom);
			}
		}

		m_ta_tile_x = m_ta_strip.left;
		m_ta_tile_y = m_ta_strip.top;
		if (!ta_find_tile())
			continue;

		if ((m_ta_header_words + words) > (m_ta_copy_limit - m_ta_copy_words)) {

			m_ta_status |= TA_CO;
			return false;
		}
		const u32 address = m_ta_copy_dest + 4 * m_ta_copy_words;
		u32* const dest = memory(address, m_ta_header_words + words);
		if (!dest) {
			logerror("TA: copy of a strip to %08x is outside the frame buffer\n", address);
			return false;
		}

		memcpy(dest, m_ta_header, (m_ta_header_words) * sizeof(*(m_ta_header)));
		memcpy(dest + m_ta_header_words, vertices, (words) * sizeof(*(vertices)));
		mark_written(address & 0x03fffffc, 4 * (m_ta_header_words + words));

		m_ta_pointer = (pointer & 0x01e00000) | ((BITS(m_ta_copy_dest, 2, 18) + m_ta_copy_words) & 0x001fffff);
		m_ta_copy_words += m_ta_header_words + words;
		return true;
	}
	return false;
}

static int immediate_register(u32 address)
{
	if (address < 0x10) return REG_THREAD_ENABLE + (address >> 2);
	if (address >= 0x20 && address < 0x30) return REG_THREAD_RECOVER + ((address - 0x20) >> 2);
	if (address >= 0xb0 && address < 0xc0) return REG_THREAD_KICKER + ((address - 0xb0) >> 2);
	switch (address) {
	case 0x40 : return REG_RESET_VECTOR_LO;
	case 0x44 : return REG_RESET_VECTOR_HI;
	case 0x48 : return REG_SOFT_INTERRUPT;
	case 0x4c : return REG_VIDEO_CLOCK_DIV;
	case 0x50 : return REG_IIC_A;
	case 0x54 : return REG_IIC_B;
	case 0x60 : return REG_DAC_LINE_COMPARE;
	case 0x64 : return REG_DAC_LINE_COUNT;
	case 0x70 : return REG_INTERRUPT_STATUS;
	case 0x74 : return REG_INTERRUPT_MASK;
	case 0x80 : return REG_DAC_PLL0;
	case 0x84 : return REG_DAC_PLL1;
	case 0xa0 : return REG_VGA_PAGE;
	case 0xa4 : return REG_SOFTWARE_RESET;
	default : return -1;
	}
}

u32 pvr250_reg_r(u32 address)
{
	if (address == 0xc0) return m_war;
	if (address == 0xc4) return m_rar[1];
	if (address == 0xc8) return m_rar[0];
	int reg = immediate_register(address);
	return reg >= 0 ? pvr250_implicit_r(reg) : 0;
}

void pvr250_reg_w(u32 address, u32 data, u32 mask)
{
	if (address == 0xc0) {
		write_access_w(0, data, mask);
		return;
	}
	int reg = immediate_register(address);
	if (reg >= 0 && (mask & 0xffff))
		pvr250_implicit_w(reg, data, mask & 0xffff);
}
static u64 vram_qword(u32 address)
{
	const u32 index = (address & (m_vram_size - 1)) >> 2;
	return ((u64)(m_vram[(index + 1) & ((m_vram_size / 4) - 1)]) << 32) | m_vram[index];
}

int pvr250_dac_busy_r(void)
{
	return m_dac_busy ? 1 : 0;
}

void pvr250_dac_feed_w(u64 data)
{
	if (BITS(data, 62, 2) == 1) {

		m_dac_reg[BITS(data, 32, 2)] = (u32)(data);
		return;
	}
	if (BITS(data, 62, 2) != 0) {
		logerror("DAC feed instruction %016llx is not known\n", data);
		return;
	}

	const u64 dlw = vram_qword((m_dac_reg[2] & 0xffffff00) + 8 * BITS(data, 55, 5));
	const u32 format = BITS(dlw, 40, 3);
	const bool hsync = BITS(dlw, 39);
	const u32 lines = BITS(data, 42, 11) + 1;
	const u32 words = BITS(data, 32, 10);

	static const u8 PIXEL_BYTES[8] = { 1, 2, 2, 3, 4, 2, 3, 2 };
	const u32 first = BITS(dlw, 20, 3);
	u32 last = 8 * words + BITS(dlw, 24, 3);

	if (PIXEL_BYTES[format] == 3 && BITS(dlw, 24, 3) >= 6 && words)
		last -= 8;
	const u32 pixels = (last >= first) ? ((last - first) / PIXEL_BYTES[format] + 1) : 1;
	if (BITS(dlw, 37))
		logerror("DAC feed span %016llx asks for the scaler, which is not emulated\n", data);

	u32 clocks = pixels;
	if (hsync)
		clocks += BITS(m_implicit[REG_DAC_HS_FRONT], 0, 11) + BITS(m_implicit[REG_DAC_HS_BACK], 0, 11) + BITS(m_implicit[REG_DAC_HS_WIDTH], 0, 11) + 3;

	if (BITS(data, 61)) {
		/* The display feed is double-buffered. Present only the complete
		 * list of scanline spans from the preceding frame. */

		memcpy(m_dac_showing, m_dac_feeding, (m_dac_feeding_count) * sizeof(*(m_dac_feeding)));
		m_dac_showing_count = m_dac_feeding_count;

		u32 top = ~0U, bottom = 0, width = 0;
		for (u32 i = 0; i < m_dac_showing_count; i++) {
			const dac_span span = m_dac_showing[i];
			if (!span.blank) {
				top = MIN(top, span.line);
				bottom = MAX(bottom, span.line + span.lines - 1);
				width = MAX(width, span.pixels);
			}
		}
		if (width && m_dac_htotal >= width && m_dac_line > bottom) {

			if (width <= 1024 && bottom < 1024) {
				if (Machine->visible_area.max_x != width - 1 || Machine->visible_area.min_y != top || Machine->visible_area.max_y != bottom)
					set_visible_area(0, width - 1, top, bottom);
				set_refresh_rate((double)pixel_frequency() / (m_dac_htotal * m_dac_line));
			}
		}
		m_dac_line = 0;
		m_dac_htotal = 0;
		m_dac_feeding_count = 0;
	}

	if (m_dac_feeding_count < MAX_SPANS) {
		dac_span* span = &m_dac_feeding[m_dac_feeding_count++];
		span->address = (BITS(m_dac_reg[3], 0, 7) << 25) | ((u32)(data) & 0x01fffff8);
		span->line = m_dac_line;
		span->lines = lines;
		span->pixels = pixels;
		span->format = format;
		span->blank = BITS(data, 25) || BITS(dlw, 38);
	}
	m_dac_line += lines;
	m_dac_htotal = MAX(m_dac_htotal, clocks);

	if (BITS(dlw, 38))
		set_irq(IRQ_DAC_VS);

	m_dac_busy = true;
	timer_adjust(m_dac_timer, (double)clocks * lines / pixel_frequency(), 0, 0);
}

static void dac_span_done(int param)
{
	m_dac_busy = false;
	pmx1_dac_ready();
}

VIDEO_UPDATE(pvr250)
{
	fillbitmap(bitmap, 0, cliprect);
	const u32 stride = BITS(m_dac_reg[3], 7, 15);

	/* normally the scene in progress goes to the buffer not displayed */
	for (u32 i = 0; i < m_dac_showing_count; i++) {
		const dac_span span = m_dac_showing[i];
		const u32 first = span.address & m_mask;
		if (!span.blank && first < draw_first + draw_size && draw_first < first + span.lines * stride)
			draw_wait();
	}

	for (u32 i = 0; i < m_dac_showing_count; i++) {
		const dac_span span = m_dac_showing[i];
		if (span.blank)
			continue;

		const int right = MIN(cliprect->max_x, span.pixels - 1);
		for (int y = MAX(cliprect->min_y, span.line); y <= MIN(cliprect->max_y, span.line + span.lines - 1); y++) {
			const u32 row = span.address + (y - span.line) * stride;
			u32* const dest = (u32*)bitmap->line[y];
			for (int x = cliprect->min_x; x <= right; x++) {
				switch (span.format) {
				case 1 :
				{
					const u16 pixel = (row & 1) ? (byte(row + x * 2) | (byte(row + x * 2 + 1) << 8)) : word(row + x * 2);
					dest[x] = MAKE_RGB(pal5bit(BITS(pixel, 10, 5)), pal5bit(BITS(pixel, 5, 5)), pal5bit(BITS(pixel, 0, 5)));
				}
				break;
				case 2 :
				{
					const u16 pixel = (row & 1) ? (byte(row + x * 2) | (byte(row + x * 2 + 1) << 8)) : word(row + x * 2);
					dest[x] = MAKE_RGB(pal5bit(BITS(pixel, 11, 5)), pal6bit(BITS(pixel, 5, 6)), pal5bit(BITS(pixel, 0, 5)));
				}
				break;
				case 3 :
					dest[x] = MAKE_RGB(byte(row + x * 3 + 2), byte(row + x * 3 + 1), byte(row + x * 3));
					break;
				case 4 :
					dest[x] = MAKE_RGB(byte(row + x * 4 + 2), byte(row + x * 4 + 1), byte(row + x * 4));
					break;
				default :
					break;
				}
			}
		}
	}
}

typedef struct {
	float dx;
	float dy;
	float c;
} plane;
typedef struct {
	u32 isp;
	bool textured;
	bool offset;
	bool use_alpha;
	bool ignore_texture_alpha;
	bool color_clamp;
	bool bilinear;
	bool source_select;
	bool dest_select;
	u8 source_blend;
	u8 dest_blend;
	u8 fog;
	u8 shading;
	u8 mode_u;
	u8 mode_v;
	u8 lod_adjust;
	u32 texels;
	u32 indexes;
	u16 width;
	u16 height;
	u16 stride;
	u8 log_u;
	u8 log_v;
	u8 format;
	bool vq;
	bool indexed;
	bool scan_order;
	bool mipmapped;
	const u32* decoded;
} surface;
typedef struct {
	float x[3];
	float y[3];
	float slope_long;
	float slope_upper;
	float slope_lower;
	plane depth;
	plane invw;
	plane u;
	plane v;
	plane base[4];
	plane offset[4];
	float lod;
	u32 surface;
	u8 compare;
	bool depth_write;
	bool whole;
} triangle;
typedef struct {
	u32 surface;
	u32 vertices;
	u8 size;
	s32 triangle[6];
} strip;
typedef struct {
	float x, y, depth, invw, u, v;
	u32 base, offset;
} vertex;

typedef struct {
	u32 opaque, opaque_count, translucent, translucent_count;
	s32 background;
	s16 x, y;
	bool presorted, flush;
} tile_pass;

typedef struct {
	u32 key, index;
} strip_entry;

#define STRIP_INDEX_SIZE 65536
static strip_entry* strip_index;
static tile_pass* m_passes;
static triangle* m_tris;
static surface* m_surfaces;
static strip* m_strips;
static u32* m_lists;
static size_t m_passes_count, m_tris_count, m_surfaces_count, m_strips_count, m_lists_count;
static size_t m_passes_capacity, m_tris_capacity, m_surfaces_capacity, m_strips_capacity, m_lists_capacity;
static u32* m_accumulation[2];
static float* m_depth;
static int m_width, m_height;
static int draw_height; /* rows of the scene, the buffers can be taller */

struct texture {
	struct texture* next;
	u64 key1;
	u32 key2;
	u32* pixels;
	u32 texels;
	u32 first[2], bytes[2];
	u32 made, used;
};

static struct texture* textures[TEXTURE_BUCKETS];
static u32 kept_texels;

static void texture_cleanup(int all)
{
	if (!all && kept_texels <= MAX_KEPT_TEXELS)
		return;

	for (int i = 0; i < TEXTURE_BUCKETS; ++i) {
		struct texture** link = &textures[i];
		while (*link) {
			struct texture* entry = *link;
			if (all || entry->used != render_serial) {
				*link = entry->next;
				kept_texels -= entry->texels;
				free(entry->pixels);
				free(entry);
			} else
				link = &entry->next;
		}
	}
}

static void* ensure_capacity(void* data, size_t* capacity, size_t count, size_t item_size)
{
	if (count <= *capacity)
		return data;
	size_t next = MAX(count, *capacity ? *capacity * 2 : 256);
	void* result = realloc(data, next * item_size);
	if (!result)
		fatalerror("PowerVR 250 renderer allocation failed");
	*capacity = next;
	return result;
}

#define APPEND(array, value) do { \
		array = ensure_capacity(array, &array ## _capacity, array ## _count + 1, sizeof(*array)); \
		array[array ## _count++] = (value); \
} while (0)

static void render_exit(void)
{
	texture_cleanup(1);
	free(m_passes);
	free(m_tris);
	free(m_surfaces);
	free(m_strips);
	free(m_lists);
	free(m_accumulation[0]);
	free(m_accumulation[1]);
	free(m_depth);
	m_passes = 0;
	m_tris = 0;
	m_surfaces = 0;
	m_strips = 0;
	m_lists = 0;
	m_accumulation[0] = m_accumulation[1] = 0;
	m_depth = 0;
	m_passes_capacity = m_tris_capacity = m_surfaces_capacity = m_strips_capacity = m_lists_capacity = 0;
	m_width = m_height = 0;
}

static float plane_at(plane p, float x, float y)
{
	return p.dx * x + p.dy * y + p.c;
}

static plane through(double x0, double y0, double ax, double ay, double bx, double by,
	double scale, bool flat, double p0, double p1, double p2)
{
	plane result = { 0 };
	if (flat) {
		result.c = p2;
		return result;
	}
	double dx = ((p1 - p0) * by - (p2 - p0) * ay) * scale;
	double dy = ((p2 - p0) * ax - (p1 - p0) * bx) * scale;
	result.dx = dx;
	result.dy = dy;
	result.c = p0 - dx * x0 - dy * y0;
	return result;
}

static void put(u32 offset, u32 value, u32 bits)
{
	u32* dest = &m_vram[(offset & m_mask) >> 2];
	u32 shift = 8 * (offset & 3);
	*dest = (*dest & ~(bitmask(bits) << shift)) | (value << shift);
}

static float bound(float value)
{
	return (value > -32768.0f) ? MIN(value, 32768.0f) : -32768.0f;
}

static u32 widen(u32 value, u32 bits, bool replicate)
{
	return (value << (8 - bits)) | (replicate ? value >> (2 * bits - 8) : 0);
}

static u32 mix(const u32* texels, u32 right, u32 below, u32 shift)
{
	u32 result = 0;
	for (u32 channel = shift; channel < 32; channel += 16) {
		u32 upper = BITS(texels[0], channel, 8) * (256 - right) + BITS(texels[1], channel, 8) * right;
		u32 lower = BITS(texels[2], channel, 8) * (256 - right) + BITS(texels[3], channel, 8) * right;
		result |= ((upper * (256 - below) + lower * below) >> 16) << (channel - shift);
	}
	return result;
}
static u32 m_param_base;
static u32 m_pointer_base;
static u32 m_object_base;
static bool m_zsort;
static bool m_intensity_volumes;
static float m_isp_sample;
static float m_tsp_sample;
static float m_texel_sample;
static float m_cull_value;
static float m_background_depth;
static u32 m_texture_stride;
static u32 m_fog_table_color;
static u32 m_fog_vertex_color;
static float m_fog_scale;
static u16 m_fog_table[128];
static u32 m_clamp_max;
static u32 m_clamp_min;
static u32 m_target;
static u32 m_target_stride;
static u8 m_pack_mode;
static u8 m_alpha_threshold;
static u8 m_kval;
static int m_clip_left;
static int m_clip_right;
static int m_clip_top;
static int m_clip_bottom;
static bool m_host_memory;
static bool m_modifier_volumes;

static void render_init(void)
{
	strip_index = auto_malloc(STRIP_INDEX_SIZE * sizeof(*strip_index));
	add_exit_callback(render_exit);
}
static const u32 MIP_OFFSET[11] = { 0x3, 0x4, 0x8, 0x18, 0x58, 0x158, 0x558, 0x1558, 0x5558, 0x15558, 0x55558 };
static const u32 VQ_MIP_OFFSET[11] = { 0x0, 0x1, 0x2, 0x6, 0x16, 0x56, 0x156, 0x556, 0x1556, 0x5556, 0x15556 };

static u32 spread(u32 value)
{
	value = (value | (value << 8)) & 0x00ff00ff;
	value = (value | (value << 4)) & 0x0f0f0f0f;
	value = (value | (value << 2)) & 0x33333333;
	return (value | (value << 1)) & 0x55555555;
}

static u32 twiddle(u32 x, u32 y, u32 side)
{
	const u32 common = bitmask(side);
	return (((x | y) >> side) << (2 * side)) | (spread(x & common) << 1) | spread(y & common);
}

static u32 mul8(u32 a, u32 b)
{
	const u32 product = a * b + 128;
	return (product + (product >> 8)) >> 8;
}

static int to_byte(float value)
{

	return (value > 0.0f) ? ((value < 255.0f) ? (int)(value + 0.5f) : 255) : 0;
}

static bool depth_test(u32 mode, float depth, float against)
{
	switch (mode) {
	case 0 : return false;
	case 1 : return depth < against;
	case 2 : return depth == against;
	case 3 : return depth <= against;
	case 4 : return depth > against;
	case 5 : return depth != against;
	case 6 : return depth >= against;
	default : return true;
	}
}

static s32 wrap(s32 coordinate, s32 size, u32 mode)
{
	switch (mode) {
	case 1 :
		return ((coordinate & size) ? ~coordinate : coordinate) & (size - 1);
	case 2 :
		return CLAMP(coordinate, 0, size - 1);
	default :
		return coordinate & (size - 1);
	}
}

static s32 floor_int(float value)
{
	const s32 result = (s32)(value);
	return (value < (float)(result)) ? (result - 1) : result;
}

static u32 blend_factor(u32 instruction, u32 source, u32 dest, u32 other, u32 shift)
{
	switch (instruction) {
	case 0 : return 0;
	case 1 : return 255;
	case 2 : return BITS(other, shift, 8);
	case 3 : return 255 - BITS(other, shift, 8);
	case 4 : return source >> 24;
	case 5 : return 255 - (source >> 24);
	case 6 : return dest >> 24;
	default : return 255 - (dest >> 24);
	}
}

static u32 blend(u32 source, u32 dest, u32 source_instruction, u32 dest_instruction)
{
	u32 result = 0;
	if (source_instruction == 4 && dest_instruction == 5) {

		const u32 alpha = source >> 24;
		for (u32 shift = 0; shift < 32; shift += 8)
			result |= MIN(mul8(BITS(source, shift, 8), alpha) + mul8(BITS(dest, shift, 8), 255 - alpha), 255U) << shift;
		return result;
	}

	for (u32 shift = 0; shift < 32; shift += 8) {
		const u32 sum = mul8(BITS(source, shift, 8), blend_factor(source_instruction, source, dest, dest, shift))
			+ mul8(BITS(dest, shift, 8), blend_factor(dest_instruction, source, dest, source, shift));
		result |= MIN(sum, 255U) << shift;
	}
	return result;
}

static void render(void);
static void read_list(u32 pointer);
static s32 find_strip(u32 pointer);
static surface make_surface(u32 isp, u32 tsp, u32 tcw);
static s32 setup_triangle(strip* from, u32 number, bool background);
static bool span(const triangle* tri, float y, int left, int right, int* first_out, int* end_out);
static void render_row(s32 scanline, const tile_pass* tile);
static void shade_tags(s32 scanline, int left, int count, const s32* tag);
static void shade(const triangle* tri, s32 scanline, int first, int end);
static u32 fog_density(float invw);
static void write_row(s32 scanline, int left, int count);
static u32 sample(const surface* surf, float u, float v, u32 level);
static u32 texel(const surface* surf, u32 level, s32 x, s32 y);
static const u32* decoded_texture(const surface* surf);
static u32 decode(u32 format, u32 offset, bool replicate);
/**
 * Draw the scene prepared by render(), in the async thread.
 */
static void draw_async(void* arg)
{
	/*
	 * In the chip this buffer holds only the tile in progress. Without clearing
	 * it, the pixels that the scene never draws would show the previous frame,
	 * that is not in the save states.
	 */
	memset(m_accumulation[0], 0, m_width * m_height * sizeof(u32));

	/*
	 * Each thread draws different rows, and never writes the same words of the
	 * others. In a row the passes keep their order, because the ones over the
	 * same tile depend on the previous.
	 */
#ifdef _OPENMP
#pragma omp parallel for schedule(dynamic)
#endif
	for (int band = 0; band < draw_height; band += BAND_HEIGHT) {
		for (size_t i = 0; i < m_passes_count; ++i) {
			const tile_pass* tile = &m_passes[i];
			if (band < tile->y || band >= tile->y + TILE_HEIGHT)
				continue;
			for (int line = band; line < band + BAND_HEIGHT; ++line)
				render_row(line, tile);
		}
	}
}

static void render(void)
{
	/* the scene in progress uses the data replaced here */
	draw_wait();

	++render_serial;

	const u32 base = m_implicit[REG_3D_ADDRESS_BASE];
	m_param_base = BITS(base, 12, 4) << 28;
	m_pointer_base = BITS(base, 8, 4) << 28;
	m_object_base = reg3d(REG3D_OBJECT_BASE) & 0x0ff00000;
	m_zsort = BITS(reg3d(REG3D_SORT_CONTROL), 1);
	m_intensity_volumes = BITS(reg3d(REG3D_SHADOW_SCALE), 8);

	const u32 sample = reg3d(REG3D_HALF_OFFSET);
	m_isp_sample = BITS(sample, 0) ? 0.5f : 0.0f;
	m_tsp_sample = BITS(sample, 1) ? 0.5f : 0.0f;
	m_texel_sample = BITS(sample, 2) ? 0.5f : 0.0f;
	m_cull_value = u2f(reg3d(REG3D_CULL_VALUE) & 0x7fffffff);
	m_background_depth = u2f(reg3d(REG3D_BACKGROUND_DEPTH) & 0xfffffff0);

	m_texture_stride = BITS(reg3d(REG3D_TEXTURE_CONTROL), 0, 6) * 32;

	const u32 density = reg3d(REG3D_FOG_DENSITY);
	m_fog_scale = ldexp((float)(BITS(density, 8, 8)), sign_extend(density, 8) - 7);
	for (u32 i = 0; i < 128; i++)
		m_fog_table[i] = reg3d(REG3D_FOG_TABLE + 4 * i);
	m_fog_table_color = reg3d(REG3D_FOG_TABLE_COLOR) & 0x00ffffff;
	m_fog_vertex_color = reg3d(REG3D_FOG_VERTEX_COLOR) & 0x00ffffff;
	m_clamp_max = reg3d(REG3D_FOG_CLAMP_MAX);
	m_clamp_min = reg3d(REG3D_FOG_CLAMP_MIN);

	const u32 control = reg3d(REG3D_WRITE_CONTROL1);
	m_pack_mode = BITS(control, 0, 3);
	m_kval = BITS(control, 8, 8);
	m_alpha_threshold = BITS(control, 16, 8);
	m_target_stride = BITS(reg3d(REG3D_WRITE_STRIDE), 0, 9) * 16;
	m_clip_left = BITS(reg3d(REG3D_WRITE_X_CLIP), 0, 11);
	m_clip_right = BITS(reg3d(REG3D_WRITE_X_CLIP), 16, 11);
	m_clip_top = BITS(reg3d(REG3D_WRITE_Y_CLIP), 0, 11);
	m_clip_bottom = BITS(reg3d(REG3D_WRITE_Y_CLIP), 16, 11);
	const u32 target = BITS(reg3d(REG3D_WRITE_CONTROL2), 0, 29) << 3;
	m_target = memory(target, 1) ? (target & 0x03ffffff) : ~(u32)(0);
	if (m_target != ~0U && m_clip_bottom >= m_clip_top)
		mark_written(m_target + m_clip_top * m_target_stride, (m_clip_bottom - m_clip_top + 1) * m_target_stride);
	if (m_target == ~(u32)(0))
		logerror("3D pixels go to %08x, outside the frame buffer\n", target);

	if (reg3d(REG3D_SCALER_CONTROL) & 0x00010800)
		logerror("3D scaler is not emulated\n");

	m_passes_count = 0;
	m_tris_count = 0;
	m_surfaces_count = 0;
	m_strips_count = 0;
	m_lists_count = 0;
	memset(strip_index, 0, STRIP_INDEX_SIZE * sizeof(*strip_index));
	m_host_memory = false;
	m_modifier_volumes = false;

	const u32 tag = reg3d(REG3D_BACKGROUND_TAG);
	s32 background = -1;
	const s32 behind = find_strip(BITS(tag, 3, 25));
	if (behind >= 0)
		background = setup_triangle(&m_strips[behind], MIN(BITS(tag, 0, 3), 5), true);
	if (background < 0) {

		triangle plain = { 0 };
		plain.depth.c = m_background_depth;
		plain.invw.c = 1.0f;
		plain.surface = m_surfaces_count;
		plain.whole = true;
		surface plain_surface = { 0 };
		plain_surface.source_blend = 1;
		plain_surface.fog = 2;
		APPEND(m_surfaces, plain_surface);
		background = m_tris_count;
		APPEND(m_tris, plain);
	}

	const bool presorted = BITS(reg3d(REG3D_SORT_CONTROL), 0);
	u32 address = (BITS(base, 4, 4) << 28) | (reg3d(REG3D_REGION_BASE) & 0x0ffffffc);
	int width = 0;
	int height = 0;
	for (u32 regions = 0; regions < MAX_REGIONS; regions++, address += 20) {
		const u32* const header = memory(address, 5);
		if (!header) {
			m_host_memory = true;
			break;
		}

		tile_pass tile = { 0 };
		tile.x = BITS(header[0], 2, 6) * TILE_WIDTH;
		tile.y = BITS(header[0], 8, 7) * TILE_HEIGHT;
		tile.background = BITS(header[0], 30) ? -1 : background;
		tile.presorted = presorted || BITS(header[0], 29);
		tile.flush = BITS(header[0], 28);
		tile.opaque = m_lists_count;
		read_list(header[1]);
		tile.opaque_count = m_lists_count - tile.opaque;
		tile.translucent = m_lists_count;
		read_list(header[3]);
		tile.translucent_count = m_lists_count - tile.translucent;
		if (!BITS(header[2], 31) || !BITS(header[4], 31))
			m_modifier_volumes = true;
		APPEND(m_passes, tile);

		width = MAX(width, tile.x + TILE_WIDTH);
		height = MAX(height, tile.y + TILE_HEIGHT);
		if (BITS(header[0], 31))
			break;
	}

	if (m_host_memory)
		logerror("3D scene has parts outside the frame buffer, those are not drawn\n");
	if (m_modifier_volumes)
		logerror("3D scene has modifier volumes, those are not emulated\n");

	if (width > m_width || height > m_height) {
		m_width = MAX(m_width, width);
		m_height = MAX(m_height, height);
		free(m_accumulation[0]);
		m_accumulation[0] = calloc(m_width * m_height, sizeof(u32));
		free(m_accumulation[1]);
		m_accumulation[1] = calloc(m_width * m_height, sizeof(u32));
		free(m_depth);
		m_depth = calloc(m_width * m_height, sizeof(float));
		if (!m_accumulation[0] || !m_accumulation[1] || !m_depth) fatalerror("PowerVR 250 renderer allocation failed");
	}

	draw_height = height;
	draw_first = 0;
	draw_size = 0;
	if (m_target != ~0U && m_clip_bottom >= m_clip_top) {
		draw_first = (m_target + m_clip_top * m_target_stride) & m_mask;
		draw_size = (m_clip_bottom - m_clip_top + 1) * m_target_stride;
		if (draw_size > m_vram_size - draw_first) {
			draw_first = 0;
			draw_size = m_vram_size;
		}
	}

	/*
	 * The textures not decoded are read from the memory while drawing, so it
	 * must not change meanwhile. A single range for all of them is enough.
	 */
	u32 read_first = m_vram_size;
	u32 read_end = 0;
	for (size_t i = 0; i < m_surfaces_count; ++i) {
		const surface* surf = &m_surfaces[i];
		if (!surf->textured || surf->decoded)
			continue;
		u32 bytes = MAX(surf->stride, surf->width) * surf->height;
		if (surf->indexed) {
			read_first = MIN(read_first, surf->indexes);
			read_end = MAX(read_end, surf->indexes + bytes);
			bytes = 0x800;
		} else
			bytes *= (surf->format == 5 || surf->format == 7) ? 4 : 2;
		read_first = MIN(read_first, surf->texels);
		read_end = MAX(read_end, surf->texels + bytes);
	}
	draw_read_first = read_end > m_vram_size ? 0 : read_first;
	draw_read_size = read_end ? MIN(read_end, m_vram_size) - draw_read_first : 0;

	draw_pending = true;
	draw_id = osd_async_run(draw_async, 0);

	texture_cleanup(0);
}

static void read_list(u32 pointer)
{
	if (BITS(pointer, 31))
		return;

	u32 address = m_pointer_base | (pointer & 0x0ffffffc);
	for (u32 pointers = 0; pointers < MAX_POINTERS; pointers++) {
		const u32* const source = memory(address, 1);
		if (!source) {
			m_host_memory = true;
			return;
		}

		const u32 object = *source;
		if (BITS(object, 29, 3) == 7) {
			if (BITS(object, 28))
				return;
			address = m_pointer_base | (object & 0x0ffffffc);
			continue;
		}
		address += 4;
		if (BITS(object, 31))
			continue;

		const s32 found = find_strip(object);
		if (found < 0)
			continue;
		for (u32 i = 0; i < 6; i++) {
			if (BITS(object, 30 - i)) {

				strip* from = &m_strips[found];
				if (from->triangle[i] == -2)
					from->triangle[i] = setup_triangle(from, i, false);
				if (from->triangle[i] >= 0)
					APPEND(m_lists, from->triangle[i]);
			}
		}
	}
}

static s32 find_strip(u32 pointer)
{

	u32 key = pointer & 0x01ffffff;
	u32 pos = (key * 2654435761U) >> 16;
	u32 probes = 0;
	while (strip_index[pos].index && probes < STRIP_INDEX_SIZE) {
		if (strip_index[pos].key == key)
			return strip_index[pos].index - 1;
		pos = (pos + 1) & (STRIP_INDEX_SIZE - 1);
		++probes;
	}

	const bool two_volumes = BITS(pointer, 24) && !m_intensity_volumes;
	const u32 words = two_volumes ? 5 : 3;
	const u32 address = m_param_base | ((m_object_base + (BITS(pointer, 0, 21) << 2)) & 0x0ffffffc);
	const u32* const control = memory(address, words);
	if (!control) {
		m_host_memory = true;
		return -1;
	}

	strip result = { 0 };
	result.surface = m_surfaces_count;
	result.vertices = address + 4 * words;

	result.size = 3 + (m_zsort ? 1 : 0) + BITS(pointer, 21, 3) * (two_volumes ? 2 : 1);
	for (int i = 0; i < 6; ++i) result.triangle[i] = -2;
	APPEND(m_surfaces, make_surface(control[0], control[1], control[2]));
	APPEND(m_strips, result);
	if (probes < STRIP_INDEX_SIZE) {
		strip_index[pos].key = key;
		strip_index[pos].index = m_strips_count;
	}
	return m_strips_count - 1;
}

static surface make_surface(u32 isp, u32 tsp, u32 tcw)
{

	surface result = { 0 };
	result.isp = isp;
	result.textured = BITS(isp, 25);
	result.offset = BITS(isp, 24);
	result.source_blend = BITS(tsp, 29, 3);
	result.dest_blend = BITS(tsp, 26, 3);
	result.source_select = BITS(tsp, 25);
	result.dest_select = BITS(tsp, 24);
	result.fog = BITS(tsp, 22, 2);
	result.color_clamp = BITS(tsp, 21);
	result.use_alpha = BITS(tsp, 20);
	result.ignore_texture_alpha = BITS(tsp, 19);
	result.mode_u = BITS(tsp, 17, 2);
	result.mode_v = BITS(tsp, 15, 2);
	result.bilinear = BITS(tsp, 13);
	result.lod_adjust = BITS(tsp, 8, 4);
	result.shading = BITS(tsp, 6, 2);
	if (!result.textured)
		return result;

	result.vq = BITS(tcw, 30);
	result.format = BITS(tcw, 27, 3);
	result.scan_order = BITS(tcw, 26);
	result.indexed = result.vq && BITS(tcw, 21);
	result.mipmapped = BITS(tcw, 31) && !result.scan_order;
	result.log_u = BITS(tsp, 3, 3) + 3;
	result.log_v = result.mipmapped ? result.log_u : (BITS(tsp, 0, 3) + 3);
	result.width = 1U << result.log_u;
	result.height = 1U << result.log_v;
	result.stride = (result.scan_order && BITS(tcw, 25)) ? m_texture_stride : result.width;

	const u32 address = BITS(tcw, 0, 21) << 5;
	const u32 texels = address + (reg3d(REG3D_TEXTURE_FB_OFFSET) << 3);
	const u32 indexes = address + 0x800 + (reg3d(REG3D_INDEX_FB_OFFSET) << 3);
	if ((address >> 16) > BITS(reg3d(REG3D_TEXTURE_REF), 0, 10) || !memory(texels, 1)
		|| (result.vq && ((address >> 16) > BITS(reg3d(REG3D_INDEX_REF), 0, 10) || !memory(indexes, 1)))) {
		m_host_memory = true;
		result.textured = false;
		return result;
	}
	result.texels = texels & 0x03ffffff;
	result.indexes = indexes & 0x03ffffff;
	if (!result.scan_order)
		result.decoded = decoded_texture(&result);
	return result;
}

static s32 setup_triangle(strip* from, u32 number, bool background)
{
	const surface* surf = &m_surfaces[from->surface];
	const u32* const data = memory(from->vertices + 4 * from->size * number, from->size * 2 + 8);
	if (!data) {
		m_host_memory = true;
		return -1;
	}

	vertex corner[3];
	bool finite = true;
	for (u32 i = 0; i < 3; i++) {
		const u32* source = data + from->size * i;
		vertex* v = &corner[i];
		v->x = u2f(*source++);
		v->y = u2f(*source++);
		v->depth = u2f(*source);
		if (m_zsort)
			source++;
		v->invw = u2f(*source++);
		v->u = 0.0f;
		v->v = 0.0f;
		if (BITS(surf->isp, 25)) {
			if (BITS(surf->isp, 22)) {

				v->u = u2f(*source & 0xffff0000);
				v->v = u2f(*source++ << 16);
			} else {
				v->u = u2f(*source++);
				v->v = u2f(*source++);
			}
			if (!isfinite(v->u) || !isfinite(v->v))
				v->u = v->v = 0.0f;
		}
		v->base = *source++;
		v->offset = BITS(surf->isp, 24) ? *source : 0;
		if (!isfinite(v->x) || !isfinite(v->y) || !isfinite(v->depth) || !isfinite(v->invw))
			finite = false;
	}

	if (number & 1) {
		vertex temp = corner[0];
		corner[0] = corner[1];
		corner[1] = temp;
	}

	const double x0 = corner[0].x;
	const double y0 = corner[0].y;
	const double ax = corner[1].x - x0;
	const double ay = corner[1].y - y0;
	const double bx = corner[2].x - x0;
	const double by = corner[2].y - y0;
	const double det = ax * by - bx * ay;
	bool flat = false;
	if (!background) {

		const u32 cull = BITS(surf->isp, 27, 2);
		if (!finite || det == 0.0 || (cull && fabs(det) < m_cull_value) || (cull == 2 && det < 0.0) || (cull == 3 && det > 0.0))
			return -1;
	} else {

		flat = !finite || det == 0.0;
		for (int i = 0; i < 3; ++i) {
			vertex* v = &corner[i];
			if (!(v->invw > 0.0f) || !isfinite(v->invw))
				corner[0].invw = corner[1].invw = corner[2].invw = 1.0f;
		}
	}

	const double scale = flat ? 0.0 : (1.0 / det);

	triangle tri = { 0 };
	tri.surface = from->surface;
	tri.compare = BITS(surf->isp, 29, 3);
	tri.depth_write = !BITS(surf->isp, 26);
	tri.whole = background;
	tri.invw = through(x0, y0, ax, ay, bx, by, scale, flat, corner[0].invw, corner[1].invw, corner[2].invw);
	if (background) {
		tri.depth = (plane){ 0 };
		tri.depth.c = m_background_depth;
	} else {
		tri.depth = through(x0, y0, ax, ay, bx, by, scale, flat, corner[0].depth, corner[1].depth, corner[2].depth);
	}

	for (u32 i = 1; i < 3; i++) {
		if (surf->mode_u == 3)
			corner[i].u -= round(corner[i].u - corner[0].u);
		if (surf->mode_v == 3)
			corner[i].v -= round(corner[i].v - corner[0].v);
	}
	tri.u = through(x0, y0, ax, ay, bx, by, scale, flat, (double)(corner[0].u) * corner[0].invw, (double)(corner[1].u) * corner[1].invw, (double)(corner[2].u) * corner[2].invw);
	tri.v = through(x0, y0, ax, ay, bx, by, scale, flat, (double)(corner[0].v) * corner[0].invw, (double)(corner[1].v) * corner[1].invw, (double)(corner[2].v) * corner[2].invw);

	const bool gouraud = BITS(surf->isp, 23);
	for (u32 channel = 0; channel < 4; channel++) {
		double base[3], offset[3];
		for (u32 i = 0; i < 3; i++) {
			base[i] = (double)(BITS(corner[gouraud ? i : 2].base, 8 * channel, 8)) * corner[i].invw;
			offset[i] = (double)(BITS(corner[gouraud ? i : 2].offset, 8 * channel, 8)) * corner[i].invw;
		}
		tri.base[channel] = through(x0, y0, ax, ay, bx, by, scale, flat, base[0], base[1], base[2]);
		tri.offset[channel] = through(x0, y0, ax, ay, bx, by, scale, flat, offset[0], offset[1], offset[2]);
	}

	tri.lod = 0.0f;
	if (surf->textured && surf->mipmapped) {

		const double x = BITS(surf->isp, 20) ? x0 : 0.0;
		const double y = BITS(surf->isp, 20) ? y0 : 0.0;
		const double r = plane_at(tri.invw, x, y);
		const double cu = plane_at(tri.u, x, y);
		const double cv = plane_at(tri.v, x, y);
		const double dudx = (tri.u.dx * r - tri.invw.dx * cu) * surf->width;
		const double dvdx = (tri.v.dx * r - tri.invw.dx * cv) * surf->height;
		const double dudy = (tri.u.dy * r - tri.invw.dy * cu) * surf->width;
		const double dvdy = (tri.v.dy * r - tri.invw.dy * cv) * surf->height;
		tri.lod = (float)(sqrt(MAX(dudx * dudx + dvdx * dvdx, dudy * dudy + dvdy * dvdy)) * surf->lod_adjust / 4.0);
	}

	u32 order[3] = { 0, 1, 2 };
	if (corner[order[0]].y > corner[order[1]].y) {
		u32 temp = order[0]; order[0] = order[1]; order[1] = temp;
	}
	if (corner[order[1]].y > corner[order[2]].y) {
		u32 temp = order[1]; order[1] = order[2]; order[2] = temp;
	}
	if (corner[order[0]].y > corner[order[1]].y) {
		u32 temp = order[0]; order[0] = order[1]; order[1] = temp;
	}
	for (u32 i = 0; i < 3; i++) {
		tri.x[i] = finite ? corner[order[i]].x : 0.0f;
		tri.y[i] = finite ? corner[order[i]].y : 0.0f;
	}
	tri.slope_long = (tri.y[2] > tri.y[0]) ? ((tri.x[2] - tri.x[0]) / (tri.y[2] - tri.y[0])) : 0.0f;
	tri.slope_upper = (tri.y[1] > tri.y[0]) ? ((tri.x[1] - tri.x[0]) / (tri.y[1] - tri.y[0])) : 0.0f;
	tri.slope_lower = (tri.y[2] > tri.y[1]) ? ((tri.x[2] - tri.x[1]) / (tri.y[2] - tri.y[1])) : 0.0f;

	APPEND(m_tris, tri);
	return m_tris_count - 1;
}

static bool span(const triangle* tri, float y, int left, int right, int* first_out, int* end_out)
{
	if (tri->whole) {
		*first_out = left;
		*end_out = right;
		return true;
	}
	if (!(y >= tri->y[0] && y < tri->y[2]))
		return false;

	const float long_edge = tri->x[0] + (y - tri->y[0]) * tri->slope_long;
	const float short_edge = (y < tri->y[1]) ? (tri->x[0] + (y - tri->y[0]) * tri->slope_upper) : (tri->x[1] + (y - tri->y[1]) * tri->slope_lower);
	const float from = MAX(MIN(long_edge, short_edge) - m_isp_sample, (float)(left));
	const float to = MIN(MAX(long_edge, short_edge) - m_isp_sample, (float)(right));
	if (!(from < to))
		return false;

	*first_out = (int)(ceil(from));
	*end_out = (int)(ceil(to));
	return *first_out < *end_out;
}

static void render_row(s32 scanline, const tile_pass* tile)
{
	/* First resolve opaque visibility per pixel, then shade and blend the
	 * visible triangles and the translucent layers. */
	const int left = tile->x;
	const int right = tile->x + TILE_WIDTH;
	const int count = right - left;
	if (count <= 0 || count > TILE_WIDTH)
		return;

	float depth[TILE_WIDTH];
	s32 tag[TILE_WIDTH];
	float* const kept = &m_depth[scanline * m_width + left];
	if (tile->background >= 0) {
		for (int j = 0; j < count; ++j) depth[j] = m_background_depth;
		for (int j = 0; j < count; ++j) tag[j] = tile->background;
	} else {
		memcpy(depth, kept, (count) * sizeof(*(kept)));
		for (int j = 0; j < count; ++j) tag[j] = -1;
	}

	const float y = scanline + m_isp_sample;
	for (u32 i = 0; i < tile->opaque_count; i++) {
		const s32 number = m_lists[tile->opaque + i];
		const triangle* tri = &m_tris[number];
		int first, end;
		if (!span(tri, y, left, right, &first, &end))
			continue;

		float z = plane_at(tri->depth, first + m_isp_sample, y);
		for (int x = first - left; x < end - left; x++, z += tri->depth.dx) {
			if (depth_test(tri->compare, z, depth[x])) {
				if (tri->depth_write)
					depth[x] = z;
				tag[x] = number;
			}
		}
	}
	shade_tags(scanline, left, count, tag);

	if (tile->translucent_count && tile->presorted) {

		for (u32 i = 0; i < tile->translucent_count; i++) {
			const s32 number = m_lists[tile->translucent + i];
			const triangle* tri = &m_tris[number];
			int first, end;
			if (!span(tri, y, left, right, &first, &end))
				continue;

			for (int j = 0; j < count; ++j) tag[j] = -1;
			float z = plane_at(tri->depth, first + m_isp_sample, y);
			for (int x = first - left; x < end - left; x++, z += tri->depth.dx) {
				if (depth_test(tri->compare, z, depth[x])) {
					if (tri->depth_write)
						depth[x] = z;
					tag[x] = number;
				}
			}
			shade_tags(scanline, left, count, tag);
		}
	} else if (tile->translucent_count) {

		float drawn[TILE_WIDTH];
		s32 drawn_at[TILE_WIDTH];
		for (int j = 0; j < count; ++j) drawn[j] = -INFINITY;
		for (int j = 0; j < count; ++j) drawn_at[j] = -1;
		for (u32 layer = 0; layer < tile->translucent_count; layer++) {
			float farthest[TILE_WIDTH];
			s32 farthest_at[TILE_WIDTH];
			for (int j = 0; j < count; ++j) farthest_at[j] = -1;
			bool found = false;
			for (u32 i = 0; i < tile->translucent_count; i++) {
				const triangle* tri = &m_tris[m_lists[tile->translucent + i]];
				int first, end;
				if (!span(tri, y, left, right, &first, &end))
					continue;

				float z = plane_at(tri->depth, first + m_isp_sample, y);
				for (int x = first - left; x < end - left; x++, z += tri->depth.dx) {
					if (!depth_test(tri->compare, z, depth[x]))
						continue;
					if (!(z > drawn[x] || (z == drawn[x] && (s32)(i) > drawn_at[x])))
						continue;
					if (farthest_at[x] < 0 || z < farthest[x]) {
						farthest[x] = z;
						farthest_at[x] = i;
						found = true;
					}
				}
			}
			if (!found)
				break;

			for (int x = 0; x < count; x++) {
				if (farthest_at[x] >= 0) {
					drawn[x] = farthest[x];
					drawn_at[x] = farthest_at[x];
					tag[x] = m_lists[tile->translucent + farthest_at[x]];
				} else {
					drawn[x] = INFINITY;
					tag[x] = -1;
				}
			}
			shade_tags(scanline, left, count, tag);
		}
	}

	memcpy(kept, depth, (count) * sizeof(*(depth)));
	if (tile->flush)
		write_row(scanline, left, count);
}

static void shade_tags(s32 scanline, int left, int count, const s32* tag)
{
	for (int first = 0; first < count; ) {
		int end = first + 1;
		while (end < count && tag[end] == tag[first])
			end++;
		if (tag[first] >= 0)
			shade(&m_tris[tag[first]], scanline, left + first, left + end);
		first = end;
	}
}

static void shade(const triangle* tri, s32 scanline, int first, int end)
{

	const surface* surf = &m_surfaces[tri->surface];
	const u32* const source = surf->source_select ? &m_accumulation[1][scanline * m_width] : 0;
	u32* const dest = &m_accumulation[surf->dest_select ? 1 : 0][scanline * m_width];
	const float y = scanline + m_tsp_sample;

	for (int x = first; x < end; x++) {
		const float px = x + m_tsp_sample;
		const float invw = plane_at(tri->invw, px, y);
		const float w = 1.0f / invw;

		int color[4];
		int offset[4] = { 0, 0, 0, 0 };
		for (u32 channel = 0; channel < 4; channel++)
			color[channel] = to_byte(plane_at(tri->base[channel], px, y) * w);
		if (!surf->use_alpha)
			color[3] = 255;
		if (surf->offset) {
			for (u32 channel = 0; channel < 4; channel++)
				offset[channel] = to_byte(plane_at(tri->offset[channel], px, y) * w);
		}

		int pixel[4];
		if (surf->textured) {
			u32 level = 0;
			if (surf->mipmapped) {

				const float d = tri->lod * w * w;
				if (d >= 2.0f)
					level = (d < 1024.0f) ? MIN(BITS(f2u(d), 23, 8) - 127, surf->log_u) : surf->log_u;
			}

			const u32 texture = sample(surf, plane_at(tri->u, px, y) * w, plane_at(tri->v, px, y) * w, level);
			const int texture_alpha = surf->ignore_texture_alpha ? 255 : (texture >> 24);
			switch (surf->shading) {
			case 0 :
				for (u32 channel = 0; channel < 3; channel++)
					pixel[channel] = BITS(texture, 8 * channel, 8) + offset[channel];
				pixel[3] = texture_alpha;
				break;
			case 1 :
				for (u32 channel = 0; channel < 3; channel++)
					pixel[channel] = mul8(color[channel], BITS(texture, 8 * channel, 8)) + offset[channel];
				pixel[3] = texture_alpha;
				break;
			case 2 :
				for (u32 channel = 0; channel < 3; channel++)
					pixel[channel] = mul8(BITS(texture, 8 * channel, 8), texture_alpha) + mul8(color[channel], 255 - texture_alpha) + offset[channel];
				pixel[3] = color[3];
				break;
			default :
				for (u32 channel = 0; channel < 3; channel++)
					pixel[channel] = mul8(color[channel], BITS(texture, 8 * channel, 8)) + offset[channel];
				pixel[3] = mul8(color[3], texture_alpha);
				break;
			}
		} else {
			for (u32 channel = 0; channel < 3; channel++)
				pixel[channel] = color[channel] + offset[channel];
			pixel[3] = color[3];
		}
		for (u32 channel = 0; channel < 4; channel++) {
			pixel[channel] = MIN(pixel[channel], 255);
			if (surf->color_clamp)
				pixel[channel] = CLAMP(pixel[channel], BITS(m_clamp_min, 8 * channel, 8), MAX(BITS(m_clamp_min, 8 * channel, 8), BITS(m_clamp_max, 8 * channel, 8)));
		}

		switch (surf->fog) {
		case 0 :
		{
			const u32 density = fog_density(invw);
			for (u32 channel = 0; channel < 3; channel++)
				pixel[channel] = mul8(pixel[channel], 255 - density) + mul8(BITS(m_fog_table_color, 8 * channel, 8), density);
		}
		break;
		case 1 :
			if (surf->offset) {
				for (u32 channel = 0; channel < 3; channel++)
					pixel[channel] = mul8(pixel[channel], 255 - offset[3]) + mul8(BITS(m_fog_vertex_color, 8 * channel, 8), offset[3]);
			}
			break;
		case 2 :
			break;
		case 3 :
			for (u32 channel = 0; channel < 3; channel++)
				pixel[channel] = BITS(m_fog_table_color, 8 * channel, 8);
			pixel[3] = fog_density(invw);
			break;
		}

		const u32 result = source ? source[x] : (((u32)(pixel[3]) << 24) | ((u32)(pixel[2]) << 16) | ((u32)(pixel[1]) << 8) | (u32)(pixel[0]));
		dest[x] = (surf->source_blend == 1 && surf->dest_blend == 0) ? result : blend(result, dest[x], surf->source_blend, surf->dest_blend);
	}
}

static u32 fog_density(float invw)
{

	const float scaled = invw * m_fog_scale;
	if (!(scaled > 1.0f))
		return m_fog_table[0] >> 8;

	const u32 place = (scaled < 256.0f) ? (f2u(scaled) - f2u(1.0f)) : 0x03ffffff;
	const u32 entry = m_fog_table[BITS(place, 19, 7)];

	const u32 weight = BITS(place, 11, 8);
	return (BITS(entry, 8, 8) * (256 - weight) + BITS(entry, 0, 8) * weight) >> 8;
}

static void write_row(s32 scanline, int left, int count)
{
	if (m_target == ~(u32)(0) || scanline < m_clip_top || scanline > m_clip_bottom)
		return;

	u32* target_memory = m_vram;

	const u32* const source = &m_accumulation[0][scanline * m_width];
	const u32 line = m_target + scanline * m_target_stride;
	for (int x = MAX(left, m_clip_left); x < left + count && x <= m_clip_right; x++) {
		const u32 pixel = source[x];
		const u32 a = BITS(pixel, 24, 8);
		const u32 r = BITS(pixel, 16, 8);
		const u32 g = BITS(pixel, 8, 8);
		const u32 b = BITS(pixel, 0, 8);
		switch (m_pack_mode) {
		case 0 :
			put(line + x * 2, ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3), 16);
			break;
		case 1 :
			put(line + x * 2, ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3), 16);
			break;
		case 2 :
			put(line + x * 2, ((a >> 4) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4), 16);
			break;
		case 3 :
			put(line + x * 2, ((a > m_alpha_threshold) ? 0x8000 : 0) | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3), 16);
			break;
		case 4 :
			put(line + x * 3, b, 8);
			put(line + x * 3 + 1, g, 8);
			put(line + x * 3 + 2, r, 8);
			break;
		case 5 :
			target_memory[((line + x * 4) & m_mask) >> 2] = pixel & 0x00ffffff;
			break;
		case 6 :
			target_memory[((line + x * 4) & m_mask) >> 2] = ((u32)(m_kval) << 24) | (pixel & 0x00ffffff);
			break;
		default :
			break;
		}
	}
}

static const u32* decoded_texture(const surface* surf)
{
	u64 key1 = ((u64)surf->indexes << 32) | surf->texels;
	u32 key2 = (surf->log_v << 16) | (surf->log_u << 8) | (surf->format << 4)
		| (surf->mipmapped ? 4 : 0) | (surf->indexed ? 2 : 0) | (surf->vq ? 1 : 0);
	u32 hash = ((surf->indexes * 0x9e3779b1U) ^ (surf->texels * 0x85ebca6bU) ^ (key2 * 0xc2b2ae35U)) >> 20;
	struct texture* kept = textures[hash];
	while (kept && (kept->key1 != key1 || kept->key2 != key2))
		kept = kept->next;
	if (!kept) {
		kept = calloc(1, sizeof(*kept));
		if (!kept)
			fatalerror("PowerVR 250 texture cache allocation failed");
		kept->key1 = key1;
		kept->key2 = key2;
		kept->next = textures[hash];
		textures[hash] = kept;
	}

	if (kept->used == render_serial)
		return kept->pixels;
	if (kept->pixels) {
		bool good = true;

		/* A cached texture is valid only if none of its source pages has
		 * been written since it was decoded. The VQ codebook and the
		 * indexes can occupy separate parts of the frame buffer. */
		for (u32 i = 0; good && i < 2; ++i) {
			if (kept->bytes[i]) {
				u32 last = ((kept->first[i] + kept->bytes[i] - 1) & m_mask) >> PAGE_SHIFT;
				for (u32 page = (kept->first[i] & m_mask) >> PAGE_SHIFT; good; page = (page + 1) & (m_mask >> PAGE_SHIFT)) {
					good = page_written[page] < kept->made;
					if (page == last)
						break;
				}
			}
		}

		if (good) {
			kept->used = render_serial;
			return kept->pixels;
		}
		kept_texels -= kept->texels;
	}

	u32 levels = surf->mipmapped ? surf->log_u + 1 : 1;
	u32 texels = 0;
	for (u32 level = 0; level < levels; ++level)
		texels += MAX(surf->width >> level, 1) * MAX(surf->height >> level, 1);

	if (!kept->pixels || kept->texels != texels) {
		u32* pixels = realloc(kept->pixels, texels * sizeof(*pixels));
		if (!pixels)
			fatalerror("PowerVR 250 texture allocation failed");
		kept->pixels = pixels;
	}

	u32* dest = kept->pixels;
	for (u32 level = 0; level < levels; ++level) {
		s32 width = MAX(surf->width >> level, 1);
		s32 height = MAX(surf->height >> level, 1);
		for (s32 y = 0; y < height; ++y)
			for (s32 x = 0; x < width; ++x)
				*dest++ = texel(surf, level, x, y);
	}

	u32 bytes = (surf->format == 5 || surf->format == 7) ? 4 : 2;
	kept->first[0] = surf->texels;
	if (surf->vq) {
		kept->bytes[0] = 0x800;
		kept->first[1] = surf->indexes;
		if (surf->indexed)
			kept->bytes[1] = (surf->mipmapped ? MIP_OFFSET[surf->log_u] : 0) + (u32)surf->width * surf->height;
		else
			kept->bytes[1] = (surf->mipmapped ? VQ_MIP_OFFSET[surf->log_u] : 0) + MAX((u32)surf->width * surf->height / 4, 1U);
	} else {
		kept->bytes[0] = ((surf->mipmapped ? MIP_OFFSET[surf->log_u] : 0) + (u32)surf->width * surf->height) * bytes;
		kept->bytes[1] = 0;
	}

	kept->texels = texels;
	kept->made = render_serial;
	kept->used = render_serial;
	kept_texels += texels;
	return kept->pixels;
}

static inline u32 sample_texel(const surface* surf, u32 level, const u32* decoded, s32 width, s32 x, s32 y)
{
	return decoded ? decoded[y * width + x] : texel(surf, level, x, y);
}

static u32 sample(const surface* surf, float u, float v, u32 level)
{

	const s32 width = MAX(surf->width >> level, 1);
	const s32 height = MAX(surf->height >> level, 1);
	float s = bound(u) * width;
	float t = bound(v) * height;
	const u32* decoded = surf->decoded ? surf->decoded + ((u32)surf->width * surf->width - (u32)width * width) * 4 / 3 : 0;

	if (!surf->bilinear)
		return sample_texel(surf, level, decoded, width, wrap(floor_int(s), width, surf->mode_u), wrap(floor_int(t), height, surf->mode_v));

	s -= m_texel_sample;
	t -= m_texel_sample;
	const s32 across = floor_int(s);
	const s32 down = floor_int(t);
	const s32 x0 = wrap(across, width, surf->mode_u);
	const s32 x1 = wrap(across + 1, width, surf->mode_u);
	const s32 y0 = wrap(down, height, surf->mode_v);
	const s32 y1 = wrap(down + 1, height, surf->mode_v);
	const u32 right = (u32)((s - (float)(across)) * 256.0f);
	const u32 below = (u32)((t - (float)(down)) * 256.0f);
	const u32 texels[4] = { sample_texel(surf, level, decoded, width, x0, y0), sample_texel(surf, level, decoded, width, x1, y0), sample_texel(surf, level, decoded, width, x0, y1), sample_texel(surf, level, decoded, width, x1, y1) };

	return mix(texels, right, below, 0) | (mix(texels, right, below, 8) << 8);
}

static u32 texel(const surface* surf, u32 level, s32 x, s32 y)
{
	const u32 bytes = (surf->format == 5 || surf->format == 7) ? 4 : 2;
	if (surf->scan_order) {

		if (surf->indexed)
			return decode(surf->format, surf->texels + byte(surf->indexes + y * surf->stride + x) * 8, false);
		return decode(surf->format, surf->texels + (y * surf->stride + x) * bytes, false);
	}

	const u32 log_u = (surf->log_u > level) ? (surf->log_u - level) : 0;
	const u32 log_v = (surf->log_v > level) ? (surf->log_v - level) : 0;
	const u32 side = MIN(log_u, log_v);
	if (surf->indexed) {

		const u32 index = surf->indexes + (surf->mipmapped ? MIP_OFFSET[log_u] : 0) + twiddle(x, y, side);
		return decode(surf->format, surf->texels + byte(index) * 8, true);
	}
	if (surf->vq) {

		const u32 index = surf->indexes + (surf->mipmapped ? VQ_MIP_OFFSET[log_u] : 0) + twiddle(x >> 1, y >> 1, side ? (side - 1) : 0);
		return decode(surf->format, surf->texels + byte(index) * 8 + twiddle(x & 1, y & 1, 1) * 2, true);
	}
	return decode(surf->format, surf->texels + ((surf->mipmapped ? MIP_OFFSET[log_u] : 0) + twiddle(x, y, side)) * bytes, true);
}

static u32 decode(u32 format, u32 offset, bool replicate)
{

	switch (format) {
	case 0 :
	{
		const u16 pixel = word(offset);
		return (BITS(pixel, 15) ? 0xff000000 : 0) | (widen(BITS(pixel, 10, 5), 5, replicate) << 16) | (widen(BITS(pixel, 5, 5), 5, replicate) << 8) | widen(BITS(pixel, 0, 5), 5, replicate);
	}
	case 1 :
	{
		const u16 pixel = word(offset);
		return 0xff000000 | (widen(BITS(pixel, 11, 5), 5, replicate) << 16) | (widen(BITS(pixel, 5, 6), 6, replicate) << 8) | widen(BITS(pixel, 0, 5), 5, replicate);
	}
	case 2 :
	{
		const u16 pixel = word(offset);
		return (widen(BITS(pixel, 12, 4), 4, replicate) << 24) | (widen(BITS(pixel, 8, 4), 4, replicate) << 16) | (widen(BITS(pixel, 4, 4), 4, replicate) << 8) | widen(BITS(pixel, 0, 4), 4, replicate);
	}
	case 5 :
		return dword(offset);
	case 7 :
		return 0xff000000 | dword(offset);
	default :
		return 0xff808080;
	}
}

/**
 * Forget the decoded textures, the memory they come from is replaced
 */
static void powervr250_video_postload(void)
{
	texture_cleanup(1);
	memset(page_written, 0, (m_vram_size >> PAGE_SHIFT) * sizeof(*page_written));
}

/**
 * Register the state of the video hardware
 */
void powervr250_video_state_save_register(void)
{
	int i;

	state_save_register_global_pointer(m_vram, m_vram_size / sizeof(*m_vram));
	state_save_register_global(render_serial);
	state_save_register_global_array(m_config);
	state_save_register_global_array(m_core_pll);
	state_save_register_global_array(m_implicit);
	state_save_register_global(m_war);
	state_save_register_global_array(m_rar);
	state_save_register_global_array(m_regs3d);
	state_save_register_global(m_index_low);
	state_save_register_global_array(m_ta_list_page);
	state_save_register_global(m_ta_setup);
	state_save_register_global(m_ta_clip);
	state_save_register_global(m_ta_copy_dest);
	state_save_register_global(m_ta_copy_limit);
	state_save_register_global(m_ta_copy_words);
	state_save_register_global(m_ta_list_words);
	state_save_register_global(m_ta_list_position);
	state_save_register_global_array(m_ta_vertex_page);
	state_save_register_global_array(m_ta_header);
	state_save_register_global(m_ta_header_words);
	state_save_register_global(m_ta_pointer);
	for (i = 0; i < 6; ++i) {
		state_save_register_item("m_ta_triangle", i, m_ta_triangle[i].left);
		state_save_register_item("m_ta_triangle", i, m_ta_triangle[i].right);
		state_save_register_item("m_ta_triangle", i, m_ta_triangle[i].top);
		state_save_register_item("m_ta_triangle", i, m_ta_triangle[i].bottom);
	}
	state_save_register_item("m_ta_strip", 0, m_ta_strip.left);
	state_save_register_item("m_ta_strip", 0, m_ta_strip.right);
	state_save_register_item("m_ta_strip", 0, m_ta_strip.top);
	state_save_register_item("m_ta_strip", 0, m_ta_strip.bottom);
	state_save_register_global(m_ta_tile_x);
	state_save_register_global(m_ta_tile_y);
	state_save_register_global(m_ta_status);
	state_save_register_global_array(m_dac_reg);
	state_save_register_global(m_dac_pll);
	state_save_register_global(m_dac_line);
	state_save_register_global(m_dac_htotal);
	for (i = 0; i < 64; ++i) {
		state_save_register_item("m_dac_showing", i, m_dac_showing[i].address);
		state_save_register_item("m_dac_showing", i, m_dac_showing[i].line);
		state_save_register_item("m_dac_showing", i, m_dac_showing[i].lines);
		state_save_register_item("m_dac_showing", i, m_dac_showing[i].pixels);
		state_save_register_item("m_dac_showing", i, m_dac_showing[i].format);
		state_save_register_memory("m_dac_showing", i, "blank", &m_dac_showing[i].blank, sizeof(m_dac_showing[i].blank), 1);
		state_save_register_item("m_dac_feeding", i, m_dac_feeding[i].address);
		state_save_register_item("m_dac_feeding", i, m_dac_feeding[i].line);
		state_save_register_item("m_dac_feeding", i, m_dac_feeding[i].lines);
		state_save_register_item("m_dac_feeding", i, m_dac_feeding[i].pixels);
		state_save_register_item("m_dac_feeding", i, m_dac_feeding[i].format);
		state_save_register_memory("m_dac_feeding", i, "blank", &m_dac_feeding[i].blank, sizeof(m_dac_feeding[i].blank), 1);
	}
	state_save_register_global(m_dac_feeding_count);
	state_save_register_global(m_dac_showing_count);

	state_save_register_memory("powervr250", 0, "m_index_low_held", &m_index_low_held, sizeof(m_index_low_held), 1);
	state_save_register_memory("powervr250", 0, "m_irq_level", &m_irq_level, sizeof(m_irq_level), 1);
	state_save_register_memory("powervr250", 0, "m_render_ended", &m_render_ended, sizeof(m_render_ended), 1);
	state_save_register_memory("powervr250", 0, "m_ta_tiling", &m_ta_tiling, sizeof(m_ta_tiling), 1);
	state_save_register_memory("powervr250", 0, "m_dac_busy", &m_dac_busy, sizeof(m_dac_busy), 1);
	state_save_register_func_postload(powervr250_video_postload);
}

