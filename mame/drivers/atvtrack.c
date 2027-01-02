// license:BSD-3-Clause
// copyright-holders:Samuele Zannoli, Peter Wilhelmsen
/**
 * ATV Track and Gaelco Football (Gaelco, 2002)
 * Smashing Drive (Gaelco, 2000)
 *
 * Dual SH-4, Altera FLEX FPGA, PowerVR Neon 250.
 */

/*
 * Differences from MAME:
 * Use the legacy SH-4 core, shared memory maps, ADC0834 and DACs.
 * Read the boot loader from the FPGA ROM and implement the small-page NAND
 * command protocol locally. The FPGA outputs driving the cabinet motors
 * are not used by the emulator. Only the NAND pages written by the game are
 * saved in the NVRAM, because the others are the same as in the ROMs.
 * Gaelco Football simulates the ball sensors.
 * ATV Track and Smashing Drive get a full turn of the steering at boot, because
 * they learn its range from the positions seen since the reset, and otherwise
 * the centered control steers to one side until both ends are reached.
 * The PowerVR 250 renderer uses a separate PMX1 CPU, whose polling loop is
 * fast forwarded. Cabinet link is unimplemented.
 * The loops where the two SH-4 wait for each other are skipped.
 */

#include "driver.h"
#include "cpu/sh4/sh4.h"
#include "machine/adc083x.h"
#include "machine/generic.h"
#include "machine/intelfsh.h"
#include "sound/dac.h"
#include "vidhrdw/powervr250.h"
#include <math.h>

#define CPU_CLOCK (33000000 * 6)
#define NAND_PAGES 32768
#define NAND_PAGE_SIZE 528

#define STEERING_MIN 0x10
#define STEERING_MAX 0xf0
#define STEERING_SWEEP_MIN 256 /* conversions reading the minimum */
#define STEERING_SWEEP_END 384 /* conversions of the whole sweep */

static UINT64* shared_ram;
static UINT64* main_ram;
static UINT64* sub_ram;
static UINT32 boot[256];

/* main loop of each CPU, where it waits for the other one */
struct wait_loop {
	UINT32 pc; /* instruction reading the mailbox */
	UINT32 pr; /* return address of the routine reading it, 0 if in the loop */
};

static const struct wait_loop* wait_loop;
static int is_smashdrv;
static int is_football;
static UINT32 control;
static UINT16 porta;
static int subcpu_enable;
static mame_timer* gpu_irq_timer;
static mame_timer* audio_timer;
static UINT16 audio_buf[32];
static unsigned audio_pos;
static int audio_irq;
static unsigned steering_sweep;

static UINT32 ball_frame[2];
static UINT32 ball_swing[2];
static UINT32 ball_kick[2];
static UINT8 ball_data[2];
static UINT8 ball_away[2];
static int ball_clock;
static unsigned ball_edges;
static double ball_edge_time;

enum { NAND_IDLE, NAND_READ, NAND_PROGRAM, NAND_ERASE, NAND_STATUS, NAND_ID };

struct nand_chip {
	UINT8* data;
	int mode;
	int field;
	unsigned cycles;
	unsigned page;
	unsigned column;
	UINT8 status;
	UINT8 buffer[NAND_PAGE_SIZE];
	UINT8 changed[NAND_PAGES]; /* pages written by the game, the only ones saved */
};

static struct nand_chip nand[4];

static void nand_command(struct nand_chip* chip, UINT8 data)
{
	switch (data) {
	case 0xff :
		chip->mode = NAND_IDLE;
		chip->field = 0;
		chip->status = 0xc0;
		break;
	case 0x00 :
	case 0x01 :
	case 0x50 :
		chip->mode = NAND_READ;
		chip->field = data == 0x50 ? 512 : data == 0x01 ? 256 : 0;
		chip->cycles = 0;
		break;
	case 0x80 :
		chip->mode = NAND_PROGRAM;
		chip->cycles = 0;
		memset(chip->buffer, 0xff, sizeof(chip->buffer));
		break;
	case 0x10 :
		chip->status = 0xc0;
		if (chip->mode == NAND_PROGRAM && chip->page < NAND_PAGES) {
			UINT8* dest = chip->data + chip->page * NAND_PAGE_SIZE;
			for (int i = 0; i < NAND_PAGE_SIZE; ++i)
				dest[i] &= chip->buffer[i];
			chip->changed[chip->page] = 1;
		} else
			chip->status |= 1;
		chip->mode = NAND_IDLE;
		break;
	case 0x60 :
		chip->mode = NAND_ERASE;
		chip->page = 0;
		chip->cycles = 0;
		break;
	case 0xd0 :
		chip->status = 0xc0;
		if (chip->mode == NAND_ERASE && chip->page < NAND_PAGES) {
			memset(chip->data + (chip->page & ~31U) * NAND_PAGE_SIZE, 0xff, 32 * NAND_PAGE_SIZE);
			memset(chip->changed + (chip->page & ~31U), 1, 32);
		} else
			chip->status |= 1;
		chip->mode = NAND_IDLE;
		if (chip->field == 256)
			chip->field = 0;
		break;
	case 0x70 :
		chip->mode = NAND_STATUS;
		break;
	case 0x90 :
		chip->mode = NAND_ID;
		chip->cycles = 0;
		break;
	default :
		logerror("NAND command %02x unknown\n", data);
		chip->mode = NAND_IDLE;
		break;
	}
}

static void nand_address(struct nand_chip* chip, UINT8 data)
{
	switch (chip->mode) {
	case NAND_READ :
	case NAND_PROGRAM :
		if (chip->cycles == 0) {
			chip->page = 0;
			chip->column = chip->field + (chip->field == 512 ? (data & 15) : data);
			if (chip->field == 256)
				chip->field = 0;
		} else if (chip->cycles < 3)
			chip->page |= data << ((chip->cycles - 1) * 8);
		break;
	case NAND_ERASE :
		if (chip->cycles < 2)
			chip->page |= data << (chip->cycles * 8);
		break;
	case NAND_ID :
		if (!chip->cycles)
			chip->column = data;
		break;
	default :
		break;
	}
	++chip->cycles;
}

static UINT8 nand_read(struct nand_chip* chip)
{
	switch (chip->mode) {
	case NAND_STATUS : return chip->status;
	case NAND_ID : {
		static const UINT8 id[2] = { 0xec, 0x73 };
		return chip->column < 2 ? id[chip->column++] : 0;
	}
	case NAND_READ : {
		UINT8 data = 0xff;
		if (chip->page < NAND_PAGES && chip->column < NAND_PAGE_SIZE)
			data = chip->data[chip->page * NAND_PAGE_SIZE + chip->column];
		/* The four chips support sequential reading across page boundaries. */
		if (++chip->column == NAND_PAGE_SIZE) {
			if (chip->page == NAND_PAGES - 1)
				--chip->column;
			else {
				++chip->page;
				chip->column = chip->field == 512 ? 512 : 0;
			}
		}
		return data;
	}
	default : return 0;
	}
}

static READ64_HANDLER(nand_data_r)
{
	UINT64 data = 0;
	for (int i = 0; i < 8; ++i)
		if (!(mem_mask & (U64(0xff) << (i * 8))))
			data |= (UINT64)nand_read(&nand[i & 3]) << (i * 8);
	return data;
}

static WRITE64_HANDLER(nand_data_w)
{
	for (int i = 0; i < 8; ++i) {
		if (!(mem_mask & (U64(0xff) << (i * 8)))) {
			struct nand_chip* chip = &nand[i & 3];
			if (chip->mode == NAND_PROGRAM && chip->column < NAND_PAGE_SIZE)
				chip->buffer[chip->column++] = data >> (i * 8);
		}
	}
}

static WRITE64_HANDLER(nand_command_w)
{
	for (int i = 0; i < 8; ++i)
		if (!(mem_mask & (U64(0xff) << (i * 8))))
			nand_command(&nand[i & 3], data >> (i * 8));
}

static WRITE64_HANDLER(nand_address_w)
{
	for (int i = 0; i < 8; ++i)
		if (!(mem_mask & (U64(0xff) << (i * 8))))
			nand_address(&nand[i & 3], data >> (i * 8));
}

static void update_subcpu_reset(void)
{
	cpunum_set_input_line(1, INPUT_LINE_RESET, ((control & 4) && subcpu_enable) ? CLEAR_LINE : ASSERT_LINE);
}

static READ64_HANDLER(control_r)
{
	return U64(0xffffffff);
}

static WRITE64_HANDLER(control_w)
{
	if ((mem_mask & U64(0xffffffff)) != U64(0xffffffff)) {
		UINT32 mask = mem_mask;
		control = (control & mask) | (data & ~mask);
		update_subcpu_reset();
	}
}

static double adc_input(int input)
{
	/*
	 * The games start from a narrow steering range, and at every frame move
	 * its ends by one step toward the position read, taking the center as the
	 * middle of the two. Turning only to one side leaves the center wrong, so
	 * both ends are shown at boot. ATV Track converts once per frame, but it
	 * updates the range regularly only after about 135 conversions, and it
	 * needs 91 steps for each side. Smashing Drive needs 79 steps, and updates
	 * the range from the start. The sweep ends before the attract mode.
	 */
	if (input == ADC083X_CH0 && steering_sweep < STEERING_SWEEP_END) {
		++steering_sweep;
		return (steering_sweep <= STEERING_SWEEP_MIN ? STEERING_MIN : STEERING_MAX) * 5.0 / 255.0;
	}
	if (input < 4)
		return readinputport(4 + input) * 5.0 / 255.0;
	return input == ADC083X_VREF ? 5.0 : 0.0;
}

static UINT32 adc_data_r(void* param)
{
	return adc083x_do_read(0);
}

static UINT32 ball1_r(void* param)
{
	return ball_data[0];
}

static UINT32 ball2_r(void* param)
{
	return ball_data[1];
}

static int ball_kicked(unsigned which)
{
	int forward = MAX((int)readinputport(5 + which * 3) - 0x80, 0);
	int side = (int)readinputport(4 + which * 3) - 0x80;
	UINT32 swing = forward * forward + side * side;

	if (ball_away[which]) {
		ball_away[which] = swing != 0;
		return 0;
	}

	if (swing > ball_swing[which]) {
		double scale = (swing > 127 * 127 ? 127.0 / sqrt(swing) : 1.0) / sqrt(2.0);
		UINT8 left = 0x80 + MAX(lround((forward - side) * scale), 0);
		UINT8 right = 0x80 + MAX(lround((forward + side) * scale), 0);
		ball_kick[which] = ((UINT32)right << 16) | ((UINT32)left << 8) | readinputport(6 + which * 3);
		ball_swing[which] = swing;
		return 0;
	}
	if (!ball_swing[which])
		return 0;
	ball_swing[which] = 0;
	ball_away[which] = swing != 0;
	return 1;
}

static void system_w(UINT8 data)
{
	coin_counter_w(0, data & 1);
	set_led_status(0, BIT(data, 1));
	set_led_status(1, BIT(data, 2));

	if (is_football) {
		int clock = BIT(data, 7);
		if (clock == ball_clock)
			return;
		ball_clock = clock;
		double now = timer_get_time();
		if (now - ball_edge_time > 0.010)
			ball_edges = 0;
		ball_edge_time = now;
		if (!ball_edges && !clock)
			return;
		for (int i = 0; i < 2; ++i) {
			if (!ball_edges)
				ball_frame[i] = ball_kicked(i) ? ((ball_kick[i] << 2) | 2) : 0;
			ball_data[i] = ball_edges < 26 ? BIT(ball_frame[i], ball_edges) : 1;
		}
		if (++ball_edges == 28)
			ball_edges = 0;
	}
}

static READ64_HANDLER(porta_r)
{
	UINT16 pins = 0xffff;
	for (int group = 0; group < 4; ++group)
		if (!BIT(porta, 11 + group))
			pins &= (readinputport(group) << 3) | 0xf807;
	return pins;
}

static WRITE64_HANDLER(porta_w)
{
	UINT16 pins = data;
	if ((pins & 0xf000) == 0x7000 && BIT(pins, 8)) {
		subcpu_enable = 1;
		update_subcpu_reset();
	}
	if (!BIT(pins, 1) && BIT(data, 22)) {
		UINT8 value = pins >> 3;
		switch ((pins >> 11) & 31) {
		case 0x1f :
			if (!is_football) {
				adc083x_cs_write(0, BIT(value, 3));
				adc083x_clk_write(0, BIT(value, 2));
				adc083x_di_write(0, BIT(value, 0));
			}
			break;
		case 0x0f :
			system_w(value);
			break;
		}
	}
	porta = pins;
}

static void update_audio_irq(void)
{
	cpunum_set_input_line(0, SH4_IRL1, audio_irq ? ASSERT_LINE : CLEAR_LINE);
}

static WRITE64_HANDLER(audio_w)
{
	for (int i = 0; i < 4; ++i) {
		UINT16 mask = mem_mask >> (i * 16);
		UINT16 value = data >> (i * 16);
		if (mask != 0xffff)
			audio_buf[offset * 4 + i] = (audio_buf[offset * 4 + i] & mask) | (value & ~mask);
	}
	if (audio_irq) {
		audio_irq = 0;
		update_audio_irq();
	}
}

static void audio_tick(int param)
{
	for (int i = 0; i < 4; ++i)
		DAC_signed_data_16_w(i, audio_buf[audio_pos * 4 + i] ^ 0x8000);
	audio_pos = (audio_pos + 1) & 7;
	if (!(audio_pos & 3)) {
		audio_irq = 1;
		update_audio_irq();
	}
}

static void gpu_irq_taken(int param)
{
	sh4_set_irln_input(1, 14);
}

static void gpu_irq_w(int state)
{
	if (state)
		timer_adjust(gpu_irq_timer, 26.0 / CPU_CLOCK, 0, 0);
	else {
		timer_adjust(gpu_irq_timer, TIME_NEVER, 0, 0);
		sh4_set_irln_input(1, 15);
	}
}

static READ64_HANDLER(gpu_r)
{
	UINT64 data = 0;
	activecpu_adjust_icount(-36);
	if ((mem_mask & U64(0xffffffff)) != U64(0xffffffff))
		data = pvr250_reg_r(offset * 8);
	if ((mem_mask >> 32) != 0xffffffff)
		data |= (UINT64)pvr250_reg_r(offset * 8 + 4) << 32;
	return data;
}

static WRITE64_HANDLER(gpu_w)
{
	activecpu_adjust_icount(-36);
	if ((mem_mask & U64(0xffffffff)) != U64(0xffffffff))
		pvr250_reg_w(offset * 8, data, ~mem_mask);
	if ((mem_mask >> 32) != 0xffffffff)
		pvr250_reg_w(offset * 8 + 4, data >> 32, ~(mem_mask >> 32));
}

static READ64_HANDLER(gpu_config_r)
{
	UINT64 data = 0;
	activecpu_adjust_icount(-36);
	if ((mem_mask & U64(0xffffffff)) != U64(0xffffffff))
		data = pvr250_config_r(offset * 2);
	if ((mem_mask >> 32) != 0xffffffff)
		data |= (UINT64)pvr250_config_r(offset * 2 + 1) << 32;
	return data;
}

static WRITE64_HANDLER(gpu_config_w)
{
	activecpu_adjust_icount(-36);
	if ((mem_mask & U64(0xffffffff)) != U64(0xffffffff))
		pvr250_config_w(offset * 2, data, ~mem_mask);
	if ((mem_mask >> 32) != 0xffffffff)
		pvr250_config_w(offset * 2 + 1, data >> 32, ~(mem_mask >> 32));
}

static READ64_HANDLER(gpu_fb_r)
{
	UINT64 data = 0;
	if ((mem_mask & U64(0xffffffff)) != U64(0xffffffff))
		data = pvr250_fb_read(offset * 8);
	if ((mem_mask >> 32) != 0xffffffff)
		data |= (UINT64)pvr250_fb_read(offset * 8 + 4) << 32;
	return data;
}

static WRITE64_HANDLER(gpu_fb_w)
{
	if ((mem_mask & U64(0xffffffff)) != U64(0xffffffff))
		pvr250_fb_write(offset * 8, data, ~mem_mask);
	if ((mem_mask >> 32) != 0xffffffff)
		pvr250_fb_write(offset * 8 + 4, data >> 32, ~(mem_mask >> 32));
}

static READ64_HANDLER(flash_r)
{
	return intelflash_read8_64le(0, offset * 8, mem_mask);
}

static WRITE64_HANDLER(flash_w)
{
	for (int i = 0; i < 8; ++i)
		if (!(mem_mask & (U64(0xff) << (i * 8))))
			intelflash_write(0, offset * 8 + i, (data >> (i * 8)) & 0xff);
}

static READ64_HANDLER(sub_flash_r)
{
	return intelflash_read8_64le(0, offset * 8 + 0x8000, mem_mask);
}

/**
 * The end of the shared RAM holds the flags of the transfers between the CPUs,
 * which spend most of the time waiting there. Only the main loops are skipped:
 * others, as at the boot of Gaelco Football, count the turns in memory for
 * their timeout, and skipping them makes it longer.
 */
static READ64_HANDLER(mailbox_r)
{
	const struct wait_loop* loop = &wait_loop[cpu_getactivecpu()];

	sh4_skip_poll(loop->pc, loop->pr);
	return shared_ram[0x1c0 / 8 + offset];
}

static ADDRESS_MAP_START(nand_main_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x000001c0, 0x000001ff) AM_READ(mailbox_r)
	AM_RANGE(0x00000000, 0x000003ff) AM_RAM AM_SHARE(1) AM_BASE(&shared_ram)
	AM_RANGE(0x00020000, 0x00020007) AM_READWRITE(control_r, control_w)
	AM_RANGE(0x00020040, 0x0002007f) AM_WRITE(audio_w)
	AM_RANGE(0x0c000000, 0x0c7fffff) AM_RAM AM_MIRROR(0x03800000) AM_BASE(&main_ram)
	AM_RANGE(0x14000000, 0x14000007) AM_READWRITE(nand_data_r, nand_data_w)
	AM_RANGE(0x14100000, 0x14100007) AM_WRITE(nand_command_w)
	AM_RANGE(0x14200000, 0x14200007) AM_WRITE(nand_address_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(smashdrv_main_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x00000000, 0x03ffffff) AM_ROM AM_REGION(REGION_CPU1, 0)
	AM_RANGE(0x0c000000, 0x0c7fffff) AM_RAM AM_MIRROR(0x03800000) AM_BASE(&main_ram)
	AM_RANGE(0x100001c0, 0x100001ff) AM_READ(mailbox_r)
	AM_RANGE(0x10000000, 0x100003ff) AM_RAM AM_SHARE(1) AM_BASE(&shared_ram)
	AM_RANGE(0x10000400, 0x10000407) AM_READWRITE(control_r, control_w)
	AM_RANGE(0x10000440, 0x1000047f) AM_WRITE(audio_w)
	AM_RANGE(0x14000000, 0x143fffff) AM_READWRITE(flash_r, flash_w)
ADDRESS_MAP_END

#define SUB_MAP_COMMON \
	AM_RANGE(0x000001c0, 0x000001ff) AM_READ(mailbox_r) \
	AM_RANGE(0x00000000, 0x000003ff) AM_RAM AM_SHARE(1) \
	AM_RANGE(0x0c000000, 0x0cffffff) AM_RAM AM_MIRROR(0x03000000) AM_BASE(&sub_ram) \
	AM_RANGE(0x14000000, 0x14003fff) AM_READWRITE(gpu_r, gpu_w) \
	AM_RANGE(0x14004000, 0x140040ff) AM_READWRITE(gpu_config_r, gpu_config_w) \
	AM_RANGE(0x18000000, 0x1bffffff) AM_READWRITE(gpu_fb_r, gpu_fb_w)

static ADDRESS_MAP_START(nand_sub_map, ADDRESS_SPACE_PROGRAM, 64)
	SUB_MAP_COMMON
ADDRESS_MAP_END

static ADDRESS_MAP_START(smashdrv_sub_map, ADDRESS_SPACE_PROGRAM, 64)
	SUB_MAP_COMMON
	AM_RANGE(0x00000400, 0x03ffffff) AM_ROM AM_REGION(REGION_CPU1, 0x400)
	AM_RANGE(0x14008000, 0x143fffff) AM_READ(sub_flash_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(main_port, ADDRESS_SPACE_IO, 64)
	AM_RANGE(0, 7) AM_READWRITE(porta_r, porta_w)
	AM_RANGE(8, 0x17) AM_WRITENOP
ADDRESS_MAP_END

static void get_altera10ke_eab(UINT8* dst, const UINT8* pof, int eab)
{
	UINT32 startbit = 0x45b * 8 + 1 + (0x25e6 * 8) * eab;
	for (UINT32 bit = 0; bit < 4096; ++bit) {
		UINT32 tbit = BITSWAP16(bit, 15, 14, 13, 12, 9, 8, 7, 6, 5, 4, 3, 11, 10, 2, 1, 0) ^ 0xfc0;
		UINT32 pofbit = startbit + (tbit & 31) + BIT(tbit, 5) * 63 + ((tbit >> 6) & 63) * 0x4d * 8;
		dst[bit / 8] |= BIT(pof[pofbit / 8], pofbit & 7) << (bit & 7);
	}
}

void powervr250_video_state_save_register(void);

/**
 * Register the state of the driver
 */
static void atvtrack_state_save_register(void)
{
	int i;

	state_save_register_global(control);
	state_save_register_global(porta);
	state_save_register_global(subcpu_enable);
	state_save_register_global_array(audio_buf);
	state_save_register_global(audio_pos);
	state_save_register_global(audio_irq);
	state_save_register_global(steering_sweep);
	state_save_register_global_array(ball_frame);
	state_save_register_global_array(ball_swing);
	state_save_register_global_array(ball_kick);
	state_save_register_global_array(ball_data);
	state_save_register_global_array(ball_away);
	state_save_register_global(ball_clock);
	state_save_register_global(ball_edges);
	state_save_register_global(ball_edge_time);
	for (i = 0; i < 4; ++i) {
		if (!is_smashdrv)
			state_save_register_memory("nand", i, "data", nand[i].data, 1, NAND_PAGES * NAND_PAGE_SIZE);
		state_save_register_item("nand", i, nand[i].mode);
		state_save_register_item("nand", i, nand[i].field);
		state_save_register_item("nand", i, nand[i].cycles);
		state_save_register_item("nand", i, nand[i].page);
		state_save_register_item("nand", i, nand[i].column);
		state_save_register_item("nand", i, nand[i].status);
		state_save_register_item_array("nand", i, nand[i].buffer);
		state_save_register_item_array("nand", i, nand[i].changed);
	}
	powervr250_video_state_save_register();
}

static MACHINE_START(atvtrack)
{
	audio_timer = timer_alloc(audio_tick);
	gpu_irq_timer = timer_alloc(gpu_irq_taken);
	pvr250_init(gpu_irq_w);
	sh4_set_fastram(0, 0x0c000000, 0x0c7fffff, 0x03800000, main_ram);
	sh4_set_fastram(1, 0x0c000000, 0x0cffffff, 0x03000000, sub_ram);

	/*
	 * The PMX1 microcode of all the sets has the same polling loop. Its thread
	 * zero polls the host command queue and the interrupt status, counting
	 * the iterations in register 19 up to register 22 (100000), then sends
	 * a soft interrupt to the host and starts again.
	 */
	pmx1_set_poll_loop(0x18008b38, 19, 22);

	if (!is_football)
		adc083x_init(0, ADC0834, adc_input);
	if (is_smashdrv)
		intelflash_init(0, FLASH_AMD_29F032, memory_region(REGION_USER1));
	else {
		for (int i = 0; i < 4; ++i) {
			nand[i].data = memory_region(REGION_USER1 + i);
			memset(nand[i].changed, 0, sizeof(nand[i].changed));
		}

		/* The FPGA's first two embedded RAM blocks hold the boot program,
		 * and the main CPU fetches it immediately after coming out of reset. */
		UINT8 eab[2][512] = { { 0 } };
		get_altera10ke_eab(eab[0], memory_region(REGION_USER5), 0);
		get_altera10ke_eab(eab[1], memory_region(REGION_USER5), 1);
		for (int i = 0; i < 256; ++i) {
			UINT16 low = eab[1][i * 2] | eab[1][i * 2 + 1] << 8;
			UINT16 high = eab[0][i * 2] | eab[0][i * 2 + 1] << 8;
			low = BITSWAP16(low, 7, 9, 0, 10, 3, 11, 4, 12, 2, 15, 1, 13, 6, 8, 5, 14);
			high = BITSWAP16(high, 5, 10, 7, 9, 6, 13, 3, 15, 2, 11, 1, 8, 0, 12, 4, 14);
			boot[i] = ((UINT32)high << 16) | low;
		}
	}

	atvtrack_state_save_register();

	return 0;
}

static MACHINE_RESET(atvtrack)
{
	control = 0;
	porta = 0;
	subcpu_enable = 0;
	update_subcpu_reset();

	memset(audio_buf, 0, sizeof(audio_buf));
	audio_pos = 0;
	audio_irq = 0;
	update_audio_irq();
	for (int i = 0; i < 4; ++i)
		DAC_signed_data_16_w(i, 0x8000);
	timer_adjust(audio_timer, TIME_IN_HZ(33000000.0 / 1024), 0, TIME_IN_HZ(33000000.0 / 1024));
	timer_adjust(gpu_irq_timer, TIME_NEVER, 0, 0);
	pvr250_reset();
	steering_sweep = 0;

	memset(ball_frame, 0, sizeof(ball_frame));
	memset(ball_swing, 0, sizeof(ball_swing));
	memset(ball_kick, 0, sizeof(ball_kick));
	memset(ball_away, 0, sizeof(ball_away));
	ball_data[0] = ball_data[1] = 1;
	ball_clock = 0;
	ball_edges = 0;
	ball_edge_time = 0;
	system_w(0);
	if (is_smashdrv)
		intelflash_reset(0);
	else {
		for (int i = 0; i < 4; ++i)
			nand_command(&nand[i], 0xff);
		for (int i = 0; i < 128; ++i)
			shared_ram[i] = ((UINT64)boot[i * 2 + 1] << 32) | boot[i * 2];
	}
}

static NVRAM_HANDLER(atvtrack)
{
	if (is_smashdrv)
		nvram_handler_intelflash(0, file, "prg", read_or_write);
	else {
		for (int i = 0; i < 4; ++i) {
			char tag[8];

			snprintf(tag, sizeof(tag), "nand%d", i);
			if (read_or_write)
				nvram_write_pages(file, tag, nand[i].data, NAND_PAGE_SIZE, NAND_PAGES, nand[i].changed);
			else
				nvram_read_pages(file, tag, nand[i].data, NAND_PAGE_SIZE, NAND_PAGES, nand[i].changed);
		}
	}
}

static DRIVER_INIT(atvtrack)
{
	static const struct wait_loop loop[2] = { { 0x8c0738fe, 0x8c0746aa }, { 0x8c0059e8, 0 } };

	wait_loop = loop;
	is_smashdrv = 0;
	is_football = 0;
}

static DRIVER_INIT(gfootbal)
{
	static const struct wait_loop loop[2] = { { 0x8c0ae92c, 0x8c0a30c0 }, { 0x8c008810, 0 } };

	wait_loop = loop;
	is_smashdrv = 0;
	is_football = 1;
}

static DRIVER_INIT(smashdrv)
{
	static const struct wait_loop loop[2] = { { 0x8c059438, 0x8c05a892 }, { 0x8c001362, 0 } };

	wait_loop = loop;
	is_smashdrv = 1;
	is_football = 0;
}
INPUT_PORTS_START(gaelco_sh4)
	PORT_START_TAG("IN0")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_VOLUME_UP)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_VOLUME_DOWN)
	PORT_SERVICE_NO_TOGGLE(0x08, IP_ACTIVE_LOW)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN1")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN2")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("IN3")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

INPUT_PORTS_START(gaelco_driving)
	PORT_INCLUDE(gaelco_sh4)

	PORT_MODIFY("IN0")
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(adc_data_r, 0)

	PORT_START_TAG("AN0")
	PORT_BIT(0xff, 0x80, IPT_UNUSED)

	PORT_START_TAG("AN1")
	PORT_BIT(0xff, 0x80, IPT_UNUSED)

	PORT_START_TAG("AN2")
	PORT_BIT(0xff, 0x80, IPT_UNUSED)

	PORT_START_TAG("AN3")
	PORT_BIT(0xff, 0x80, IPT_UNUSED)
INPUT_PORTS_END

INPUT_PORTS_START(atvtrack)
	PORT_INCLUDE(gaelco_driving)

	PORT_MODIFY("IN1")
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Left Brake")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Right Brake")
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_OTHER) PORT_TOGGLE PORT_NAME("Emergency Stop") PORT_CODE(KEYCODE_E)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START1) PORT_NAME("Start / View")

	PORT_MODIFY("AN0")
	PORT_BIT(0xff, 0x80, IPT_PADDLE) PORT_MINMAX(STEERING_MIN, STEERING_MAX) PORT_SENSITIVITY(25) PORT_KEYDELTA(25) PORT_REVERSE PORT_NAME("Handlebar")

	PORT_MODIFY("AN1")
	PORT_BIT(0xff, 0x00, IPT_PEDAL) PORT_MINMAX(0, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(20) PORT_NAME("Throttle")
INPUT_PORTS_END

INPUT_PORTS_START(gfootbal)
	PORT_INCLUDE(gaelco_sh4)

	PORT_MODIFY("IN0")
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(ball1_r, 0)
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_SPECIAL) PORT_CUSTOM(ball2_r, 0)

	PORT_MODIFY("IN1")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("P1 Change Player / Long Feint")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("P1 Clear / Short Feint")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_NAME("P1 Run")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START1)

	PORT_MODIFY("IN2")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_PLAYER(2)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_PLAYER(2)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Change Player / Long Feint")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) PORT_NAME("P2 Clear / Short Feint")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2) PORT_NAME("P2 Run")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START2)

	PORT_START_TAG("BALL1_X")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(50) PORT_NAME("P1 Ball Sideways")

	PORT_START_TAG("BALL1_Y")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_REVERSE PORT_SENSITIVITY(25) PORT_KEYDELTA(50) PORT_NAME("P1 Ball Forwards")

	PORT_START_TAG("BALL1_Z")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Z) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(25) PORT_KEYDELTA(50) PORT_NAME("P1 Ball Upwards")

	PORT_START_TAG("BALL2_X")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_PLAYER(2) PORT_SENSITIVITY(25) PORT_KEYDELTA(50) PORT_NAME("P2 Ball Sideways")

	PORT_START_TAG("BALL2_Y")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_PLAYER(2) PORT_REVERSE PORT_SENSITIVITY(25) PORT_KEYDELTA(50) PORT_NAME("P2 Ball Forwards")

	PORT_START_TAG("BALL2_Z")
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Z) PORT_MINMAX(0x00, 0xff) PORT_PLAYER(2) PORT_SENSITIVITY(25) PORT_KEYDELTA(50) PORT_NAME("P2 Ball Upwards")
INPUT_PORTS_END

INPUT_PORTS_START(smashdrv)
	PORT_INCLUDE(gaelco_driving)

	PORT_MODIFY("IN1")
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_NAME("Accelerator")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_NAME("Brake")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1) PORT_NAME("Start / Horn")
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_MODIFY("AN0")
	PORT_BIT(0xff, 0x80, IPT_PADDLE) PORT_MINMAX(STEERING_MIN, STEERING_MAX) PORT_SENSITIVITY(25) PORT_KEYDELTA(25) PORT_NAME("Steering Wheel")
INPUT_PORTS_END

static struct sh4_config sh4_pins = { 0xa3 };

static MACHINE_DRIVER_START(atvtrack)
	MDRV_CPU_ADD_TAG("main", SH4LE, CPU_CLOCK)
	MDRV_CPU_CONFIG(sh4_pins)
	MDRV_CPU_PROGRAM_MAP(nand_main_map, 0)
	MDRV_CPU_IO_MAP(main_port, 0)

	MDRV_CPU_ADD_TAG("sub", SH4LE, CPU_CLOCK)
	MDRV_CPU_CONFIG(sh4_pins)
	MDRV_CPU_PROGRAM_MAP(nand_sub_map, 0)

	MDRV_CPU_ADD(PMX1, 14318181)

	MDRV_FRAMES_PER_SECOND(25210000.0 / (804 * 528))
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)
	MDRV_INTERLEAVE(100)
	MDRV_MACHINE_START(atvtrack)
	MDRV_MACHINE_RESET(atvtrack)
	MDRV_NVRAM_HANDLER(atvtrack)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_UPDATE_AT_FRAME_END_ONLY)
	MDRV_SCREEN_SIZE(1024, 1024)
	MDRV_VISIBLE_AREA(0, 639, 0, 479)
	MDRV_PALETTE_LENGTH(32768)
	MDRV_VIDEO_UPDATE(pvr250)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 0.25)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "right", 0.25)
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 0.25)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "right", 0.25)
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "right", 0.5)
	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "left", 0.5)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(smashdrv)
	MDRV_IMPORT_FROM(atvtrack)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(smashdrv_main_map, 0)
	MDRV_CPU_MODIFY("sub")
	MDRV_CPU_PROGRAM_MAP(smashdrv_sub_map, 0)
MACHINE_DRIVER_END

ROM_START(atvtrack)
	ROM_REGION(0x1080000, REGION_USER1, 0)
	ROM_LOAD("k9f2808u0b.ic15", 0x0000000, 0x1080000, CRC(84eaede7) SHA1(6e6230165c3bb35e49c660dfd0d07c132ed89e6a))

	ROM_REGION(0x1080000, REGION_USER2, 0)
	ROM_LOAD("k9f2808u0b.ic20", 0x0000000, 0x1080000, CRC(649dc331) SHA1(0cac2d0c15dd564c7fdebdf4365422958f453d63))

	ROM_REGION(0x1080000, REGION_USER3, 0)
	ROM_LOAD("k9f2808u0b.ic14", 0x0000000, 0x1080000, CRC(67983453) SHA1(05389a0ffc1a1bae9bac16a53a97d78b6eccc626))

	ROM_REGION(0x1080000, REGION_USER4, 0)
	ROM_LOAD("k9f2808u0b.ic19", 0x0000000, 0x1080000, CRC(9fc5c579) SHA1(8829329ef229564952aea2108ef1750dc226cbac))

	ROM_REGION(0x20000, REGION_USER5, ROMREGION_ERASEFF)
	ROM_LOAD("epc1pc8.ic23", 0x0000000, 0x1ff01, CRC(752444c7) SHA1(c77e8fcfcbe15b53eda25553763bdac45f0ef7df))
ROM_END

ROM_START(atvtracka)
	ROM_REGION(0x1080000, REGION_USER1, 0)
	ROM_LOAD("k9f2808u0b.ic15", 0x0000000, 0x1080000, CRC(10730001) SHA1(48c685a6ff7135abd074dc7fb7d10834c44da58f))

	ROM_REGION(0x1080000, REGION_USER2, 0)
	ROM_LOAD("k9f2808u0b.ic20", 0x0000000, 0x1080000, CRC(b0c34433) SHA1(852c79bb3d7082cd2c056140071ae7d71679ec1d))

	ROM_REGION(0x1080000, REGION_USER3, 0)
	ROM_LOAD("k9f2808u0b.ic14", 0x0000000, 0x1080000, CRC(02a12085) SHA1(acb112c9c7b29d92610465fb92268ce787ca06f4))

	ROM_REGION(0x1080000, REGION_USER4, 0)
	ROM_LOAD("k9f2808u0b.ic19", 0x0000000, 0x1080000, CRC(856c1e6a) SHA1(a6b2839120d61811c36cc6b4095de9cefceb394b))

	ROM_REGION(0x20000, REGION_USER5, ROMREGION_ERASEFF)
	ROM_LOAD("epc1pc8.ic23", 0x0000000, 0x1ff01, CRC(752444c7) SHA1(c77e8fcfcbe15b53eda25553763bdac45f0ef7df))
ROM_END

ROM_START(gfootbal)
	ROM_REGION(0x1080000, REGION_USER1, 0)
	ROM_LOAD("k9f2808u0b.ic15", 0x0000000, 0x1080000, CRC(876ca493) SHA1(d888be59d924fe23e725c6a8aa9609e9abcab608))

	ROM_REGION(0x1080000, REGION_USER2, 0)
	ROM_LOAD("k9f2808u0b.ic20", 0x0000000, 0x1080000, CRC(df9cf6e2) SHA1(07be171c3768de8f548bceeaf3da8d3bf7cb85d3))

	ROM_REGION(0x1080000, REGION_USER3, 0)
	ROM_LOAD("k9f2808u0b.ic14", 0x0000000, 0x1080000, CRC(48d901a3) SHA1(00f151b67e5603354a97708247bed46a2f1bbe1d))

	ROM_REGION(0x1080000, REGION_USER4, 0)
	ROM_LOAD("k9f2808u0b.ic19", 0x0000000, 0x1080000, CRC(2db6c016) SHA1(490d23e338014b4e5f2f12dd04dfae2a93a15e11))

	ROM_REGION(0x20000, REGION_USER5, ROMREGION_ERASEFF)
	ROM_LOAD("epc1pc8.ic23", 0x0000000, 0x1ff01, CRC(752444c7) SHA1(c77e8fcfcbe15b53eda25553763bdac45f0ef7df))

	ROM_REGION16_LE(0x4010, REGION_USER6, ROMREGION_ERASEFF)
	ROM_LOAD("4r_pic16c710.u1", 0x0000, 0x4010, NO_DUMP)
ROM_END

ROM_START(smashdrv)
	ROM_REGION(0x0400000, REGION_USER1, 0)
	ROM_LOAD("prg_world.ic23", 0x0000000, 0x0400000, CRC(36d0328f) SHA1(22a8008a339168bc68e5a1cef413b8b465bb80e4))

	ROM_REGION64_LE(0x4000000, REGION_CPU1, ROMREGION_ERASEFF)
	ROM_LOAD32_WORD("sdra.ic15", 0x00000000, 0x01000000, CRC(cf702287) SHA1(84cd83c339831deff15fe5fcc353e0b596667500))
	ROM_LOAD32_WORD("sdrb.ic14", 0x00000002, 0x01000000, CRC(39b76f0e) SHA1(529943b6075925e5f72c6e966796e04b2c33686c))
	ROM_LOAD("sdrc.ic20", 0x02000000, 0x01000000, CRC(c9021dd7) SHA1(1d08aab433614810af858a0fc5d7f03c7b782237))

ROM_END

ROM_START(smashdrvb)
	ROM_REGION(0x0400000, REGION_USER1, 0)
	ROM_LOAD("prg.ic23", 0x0000000, 0x0400000, CRC(ac54517a) SHA1(fe53aa4022fdd7f8de786c860b8e4e97e2f44378))

	ROM_REGION64_LE(0x4000000, REGION_CPU1, ROMREGION_ERASEFF)
	ROM_LOAD32_WORD("sdra.ic15", 0x00000000, 0x01000000, CRC(cf702287) SHA1(84cd83c339831deff15fe5fcc353e0b596667500))
	ROM_LOAD32_WORD("sdrb.ic14", 0x00000002, 0x01000000, CRC(39b76f0e) SHA1(529943b6075925e5f72c6e966796e04b2c33686c))
	ROM_LOAD("sdrc.ic20", 0x02000000, 0x01000000, CRC(c9021dd7) SHA1(1d08aab433614810af858a0fc5d7f03c7b782237))

ROM_END

ROM_START(smashdrvs)
	ROM_REGION(0x0400000, REGION_USER1, 0)
	ROM_LOAD("prg_spain.ic23", 0x0000000, 0x0400000, CRC(962a8055) SHA1(4f64536cb15bbfc9bc1a0d387e148b994a19f750))

	ROM_REGION64_LE(0x4000000, REGION_CPU1, ROMREGION_ERASEFF)
	ROM_LOAD32_WORD("sdra.ic15", 0x00000000, 0x01000000, CRC(cf702287) SHA1(84cd83c339831deff15fe5fcc353e0b596667500))
	ROM_LOAD32_WORD("sdrb.ic14", 0x00000002, 0x01000000, CRC(39b76f0e) SHA1(529943b6075925e5f72c6e966796e04b2c33686c))
	ROM_LOAD("sdrc.ic20", 0x02000000, 0x01000000, CRC(c9021dd7) SHA1(1d08aab433614810af858a0fc5d7f03c7b782237))

ROM_END

GAME(2002, atvtrack, 0, atvtrack, atvtrack, atvtrack, ROT0, "Gaelco", "ATV Track (set 1)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(2002, atvtracka, atvtrack, atvtrack, atvtrack, atvtrack, ROT0, "Gaelco", "ATV Track (set 2)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(2002, gfootbal, 0, atvtrack, gfootbal, gfootbal, ROT0, "Gaelco / Zigurat", "Gaelco Football", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(2000, smashdrv, 0, smashdrv, smashdrv, smashdrv, ROT0, "Gaelco", "Smashing Drive (World)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(2000, smashdrvb, smashdrv, smashdrv, smashdrv, smashdrv, ROT0, "Gaelco (Brent Sales license)", "Smashing Drive (UK)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(2000, smashdrvs, smashdrv, smashdrv, smashdrv, smashdrv, ROT0, "Gaelco (Covielsa license)", "Smashing Drive (Spain, Portugal)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)

