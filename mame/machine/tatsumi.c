// license:BSD-3-Clause
// copyright-holders:Bryan McPhail
#include "driver.h"
#include "tatsumi.h"
#include "sound/2151intf.h"
#include "sound/okim6295.h"

/*static*/ UINT16 tatsumi_control_word = 0;
static UINT16 tatsumi_last_control = 0;

UINT16* tatsumi_68k_ram;

void tatsumi_reset(void)
{
	tatsumi_last_control = 0;
	tatsumi_control_word = 0;

	state_save_register_global(tatsumi_last_control);
	state_save_register_global(tatsumi_control_word);
}

READ8_HANDLER(roundup_v30_z80_r)
{
	UINT8 value;

	/* Each Z80 byte maps to a V30 word */
	if (tatsumi_control_word & 0x20)
		offset += 0x8000 * 2; /* Upper half */

	cpuintrf_push_context(2);
	value = program_read_byte(offset / 2);
	cpuintrf_pop_context();
	return value;
}

WRITE8_HANDLER(roundup_v30_z80_w)
{
	/* Only 8 bits of the V30 data bus are connected - ignore writes to the other half */
	if (offset & 1)
		return;

	if (tatsumi_control_word & 0x20)
		offset += 0x10000; /* Upper half of Z80 address space */

	cpuintrf_push_context(2);
	program_write_byte(offset / 2, data & 0xff);
	cpuintrf_pop_context();
}

WRITE8_HANDLER(roundup5_control_w)
{
	if (offset == 1) tatsumi_control_word = (tatsumi_control_word & 0xff) | (data << 8);
	else tatsumi_control_word = (tatsumi_control_word & 0xff00) | (data & 0xff);

	if (tatsumi_control_word & 0x10)
		cpunum_set_input_line(1, INPUT_LINE_HALT, ASSERT_LINE);
	else
		cpunum_set_input_line(1, INPUT_LINE_HALT, CLEAR_LINE);

	if (tatsumi_control_word & 0x4)
		cpunum_set_input_line(2, INPUT_LINE_HALT, ASSERT_LINE);
	else
		cpunum_set_input_line(2, INPUT_LINE_HALT, CLEAR_LINE);

	/*
	 * Bank:
	 *
	 *  0x0017  :   OBJ banks
	 *  0x0018  :   68000 RAM       mask 0x0380 used to save bits when writing
	 *  0x0c10  :   68000 ROM
	 *
	 *  0x0040  :   Z80 rom (lower half) mapped to 0x10000
	 *  0x0060  :   Z80 rom (upper half) mapped to 0x10000
	 *
	 *  0x0100  :   watchdog.
	 *
	 *  0x0c00  :   vram bank (bits 0x7000 also set when writing vram)
	 *
	 *  0x8000  :   set whenever writing to palette ram?
	 *
	 *  Changed bank to 0060 (0)
	 */

	if ((tatsumi_control_word & 0x8) == 0 && !(tatsumi_last_control & 0x8))
		cpunum_set_input_line(1, INPUT_LINE_IRQ4, ASSERT_LINE);

	if (tatsumi_control_word == 0x3a00) {

	}

	tatsumi_last_control = tatsumi_control_word;
}

WRITE16_HANDLER(roundup5_d0000_w)
{
	COMBINE_DATA(&roundup5_d0000_ram[offset]);
}

WRITE16_HANDLER(roundup5_e0000_w)
{
	/*
	 * Bit 0x10 is road bank select,
	 * Bit 0x100 is used, but unknown
	 */

	COMBINE_DATA(&roundup5_e0000_ram[offset]);
	cpunum_set_input_line(1, INPUT_LINE_IRQ4, CLEAR_LINE); /* guess, probably wrong */

}

READ16_HANDLER(cyclwarr_control_r)
{
	return tatsumi_control_word;
}

WRITE16_HANDLER(cyclwarr_control_w)
{
	COMBINE_DATA(&tatsumi_control_word);

/*
 * 0x1 - watchdog
 * 0x4 - cpu bus lock
 */

	if ((tatsumi_control_word & 4) == 4 && (tatsumi_last_control & 4) == 0) {
		cpunum_set_input_line(1, INPUT_LINE_HALT, ASSERT_LINE);
	}

	if ((tatsumi_control_word & 4) == 0 && (tatsumi_last_control & 4) == 4) {
		cpunum_set_input_line(1, INPUT_LINE_HALT, CLEAR_LINE);
	}

	/* hack */
	if (activecpu_get_pc() == 0x2c3c34) {
	}

	tatsumi_last_control = tatsumi_control_word;
}

READ8_HANDLER(tatsumi_v30_68000_r)
{
	const UINT16* rom = (UINT16*)memory_region(REGION_CPU2);

	/* Read from 68k RAM */
	if ((tatsumi_control_word & 0x1f) == 0x18) {

		/* hack to make roundup 5 boot */
		if (activecpu_get_pc() == 0xec575) {
			UINT8* dst = memory_region(REGION_CPU1);
			dst[0xec57a] = 0x46;
			dst[0xec57b] = 0x46;

			dst[0xfc520] = 0x46; /* code that stops cpu after coin counter goes mad.. */
			dst[0xfc521] = 0x46;
			dst[0xfc522] = 0x46;
			dst[0xfc523] = 0x46;
			dst[0xfc524] = 0x46;
			dst[0xfc525] = 0x46;
		}

		if ((offset & 1) == 0) return tatsumi_68k_ram[offset / 2] & 0xff;
		return (tatsumi_68k_ram[offset / 2] >> 8) & 0xff;
	}

	/* Read from 68k ROM */
	offset += (tatsumi_control_word & 0x7) * 0x10000;

	if ((offset & 1) == 0) return rom[offset / 2] & 0xff;
	return (rom[offset / 2] >> 8) & 0xff;
}

WRITE8_HANDLER(tatsumi_v30_68000_w)
{
	UINT16 d = tatsumi_68k_ram[offset / 2];
	if ((offset & 1) == 0) d = (d & 0xff00) | data;
	else d = (d & 0xff) | (data << 8);

	if ((tatsumi_control_word & 0x1f) != 0x18)
		logerror("68k write in bank %05x\n", tatsumi_control_word);

	tatsumi_68k_ram[offset / 2] = d;
}

/**
 * Todo:  Current YM2151 doesn't seem to raise the busy flag quickly enough for the
 * self-test in Tatsumi games.  Needs fixed, but hack it here for now.
 */
READ8_HANDLER(tatsumi_hack_ym2151_r)
{
	int r = YM2151_status_port_0_r(0);

	if (activecpu_get_pc() == 0x2aca || activecpu_get_pc() == 0x29fe
		|| activecpu_get_pc() == 0x1b96 || activecpu_get_pc() == 0x1c65) /* BigFight */
		return 0x80;
	return r;
}

/**
 * Todo:  Tatsumi self-test fails if OKI doesn't respond (when sound off).
 * Mame really should emulate the OKI status reads even with Mame sound off.
 */
READ8_HANDLER(tatsumi_hack_oki_r)
{
	int r = OKIM6295_status_0_r(0);

	/* Cycle Warriors and Big Fight access this with reversed activeness. */
	/* this is particularly noticeable with the "We got em" sample played in CW at stage clear: */
	/* gets cut too early with the old hack below. */
	/*
	 * fwiw returning normal oki status doesn't work at all, both games don't make any sound.
	 * TODO: verify with HW
	 */
	return r ^ 0xff;
}

