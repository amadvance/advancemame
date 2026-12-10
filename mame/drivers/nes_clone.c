// license:BSD-3-Clause
// copyright-holders:David Haywood, Ernesto Corvi, Brad Oliver, Fabio Priuli

/*
    NES clones that don't fit anywhere else / Plug & Play (non-VT)
*/

/*
Differences from MAME:
- The video uses the 2C03B PPU emulation with the palette of the 2C02. On
  PAL boards the vblank and the NMI are delayed to the Dendy position. The
  color emphasis is not emulated.
- The PRG ROM is stored in a separate region and the selected banks are copied
  in the CPU region, where the APU also reads the DPCM samples.
- The sound uses the NTSC APU clock also on PAL boards, and the writes at
  0x4011 go to a DAC.
- The select button is mapped to button 3, and the Sudoku keys 8 and 4 to the
  service buttons.
- Popstar Karaoke is not included, as it has no ROM and needs a cartridge.
*/

#include <math.h>
#include "driver.h"
#include "vidhrdw/ppu2c03b.h"
#include "sound/nes_apu.h"
#include "sound/dac.h"
#include "cpu/m6502/m6502.h"

#define NTSC_CPU_CLOCK		(21477272 / 12)
#define PAL_CPU_CLOCK		(26601712 / 15)

#define NTSC_FPS			60.0988
#define PAL_FPS				50.007

/* scanlines of delay of the vblank on PAL boards with Dendy timing */
#define PAL_VBLANK_DELAY	50

static UINT8 *prg_rom;
static int prg_size;
static int prg_page[4];

static UINT8 latch[2];
static UINT8 previous_strobe;
static UINT8 regs[4];

/*************************************
 *
 *  Common
 *
 *************************************/

/**
 * Map a PRG bank starting at the 8k slot.
 * The bank is copied in the CPU region, where the APU also reads the DPCM
 * samples. It's copied only when changed, as some games rewrite the same value
 * continuously.
 */
static void prg_bank(int slot, int pages, int bank)
{
	UINT8 *cpu = memory_region(REGION_CPU1) + 0x8000;
	int i;

	for (i = 0; i < pages; ++i)
	{
		int offset = ((bank * pages + i) * 0x2000) & (prg_size - 1);

		if (prg_page[slot + i] != offset)
		{
			prg_page[slot + i] = offset;
			memcpy(cpu + (slot + i) * 0x2000, prg_rom + offset, 0x2000);
		}
	}
}

static void chr_bank(int bank)
{
	ppu2c03b_set_videorom_bank(0, 0, 8, bank, 512);
}

static void common_reset(void)
{
	int i;

	prg_rom = memory_region(REGION_USER1);
	prg_size = memory_region_length(REGION_USER1);

	for (i = 0; i < 4; ++i)
		prg_page[i] = -1;

	latch[0] = 0;
	latch[1] = 0;
	previous_strobe = 0;

	ppu2c03b_reset(0, 1);
}

static void pal_reset(void)
{
	ppu2c03b_set_scanlines_per_frame(0, 312);
	ppu2c03b_set_vblank_delay(0, PAL_VBLANK_DELAY);
}

static WRITE8_HANDLER( sprite_dma_w )
{
	ppu2c03b_spriteram_dma(data);
}

static READ8_HANDLER( psg_4015_r )
{
	return NESPSG_0_r(0x15);
}

static WRITE8_HANDLER( psg_4015_w )
{
	NESPSG_0_w(0x15, data);
}

static WRITE8_HANDLER( psg_4017_w )
{
	NESPSG_0_w(0x17, data);
}

static READ8_HANDLER( in0_r )
{
	int ret = 0x40 | (latch[0] & 1);

	latch[0] >>= 1;

	return ret;
}

static READ8_HANDLER( in1_r )
{
	int ret = 0x40 | (latch[1] & 1);

	latch[1] >>= 1;

	return ret;
}

static WRITE8_HANDLER( in0_w )
{
	if ((data & 0x01) && !(previous_strobe & 0x01))
	{
		latch[0] = readinputport(0);
		latch[1] = readinputport(1);
	}

	previous_strobe = data;
}

/* ranges common to all the boards, the ones listed before take precedence */
#define NES_CLONE_RANGES \
	AM_RANGE(0x0000, 0x07ff) AM_RAM \
	AM_RANGE(0x2000, 0x3fff) AM_READWRITE(ppu2c03b_0_r, ppu2c03b_0_w) \
	AM_RANGE(0x4011, 0x4011) AM_WRITE(DAC_0_data_w) \
	AM_RANGE(0x4000, 0x4013) AM_READWRITE(NESPSG_0_r, NESPSG_0_w) \
	AM_RANGE(0x4014, 0x4014) AM_WRITE(sprite_dma_w) \
	AM_RANGE(0x4015, 0x4015) AM_READWRITE(psg_4015_r, psg_4015_w) \
	AM_RANGE(0x4016, 0x4016) AM_READWRITE(in0_r, in0_w) \
	AM_RANGE(0x4017, 0x4017) AM_READWRITE(in1_r, psg_4017_w) \
	AM_RANGE(0x8000, 0xffff) AM_ROM

static ADDRESS_MAP_START( nes_clone_map, ADDRESS_SPACE_PROGRAM, 8 )
	NES_CLONE_RANGES
ADDRESS_MAP_END

/*************************************
 *
 *  Dance 2000 and Sudoku
 *
 *************************************/

static WRITE8_HANDLER( bank32_w )
{
	prg_bank(0, 4, data);
}

static ADDRESS_MAP_START( dnce2000_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x8000, 0xffff) AM_WRITE(bank32_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( nes_clone )
{
	common_reset();
	prg_bank(0, 4, 0);
}

static MACHINE_RESET( dnce2000 )
{
	common_reset();
	pal_reset();
	prg_bank(0, 4, 0);
}

/*************************************
 *
 *  Virtual TV Soccer and DanZ Kara
 *
 *************************************/

static WRITE8_HANDLER( vtvsocr_bank_w )
{
	regs[offset] = data;
	prg_bank(0, 4, regs[1] >> 1);
}

static ADDRESS_MAP_START( vtvsocr_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x4800, 0x4803) AM_WRITE(vtvsocr_bank_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( vtvsocr )
{
	common_reset();
	memset(regs, 0, sizeof(regs));
	prg_bank(0, 4, 0);
}

static MACHINE_RESET( danzkara )
{
	machine_reset_vtvsocr();
	pal_reset();
}

/*************************************
 *
 *  Twin Dancers
 *
 *************************************/

static void twindncr_update(void)
{
	prg_bank(0, 4, ((regs[0] >> 1) & 0x03) | ((regs[1] & 0x03) << 2));
}

static WRITE8_HANDLER( twindncr_bank_w )
{
	regs[offset] = data;
	twindncr_update();
}

static ADDRESS_MAP_START( twindncr_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x4801, 0x4802) AM_WRITE(twindncr_bank_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( twindncr )
{
	common_reset();
	pal_reset();
	memset(regs, 0, sizeof(regs));
	twindncr_update();
}

/*************************************
 *
 *  Dancing Expert
 *
 *************************************/

static void dancexpt_chr_update(void)
{
	chr_bank((previous_strobe & 0x07) * 4 + (regs[1] & 0x03));
}

static WRITE8_HANDLER( dancexpt_5000_w )
{
	regs[0] = data;
	prg_bank(0, 2, regs[0] & 0x07);
}

static WRITE8_HANDLER( dancexpt_5100_w )
{
	regs[1] = data;
	dancexpt_chr_update();
}

static READ8_HANDLER( dancexpt_in0_r )
{
	return 0xfe;
}

static READ8_HANDLER( dancexpt_in1_r )
{
	return readinputport(0);
}

static WRITE8_HANDLER( dancexpt_in0_w )
{
	/* this board uses the input strobe port to select the character bank */
	previous_strobe = data;
	dancexpt_chr_update();
}

static ADDRESS_MAP_START( dancexpt_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x4016, 0x4016) AM_READWRITE(dancexpt_in0_r, dancexpt_in0_w)
	AM_RANGE(0x4017, 0x4017) AM_READWRITE(dancexpt_in1_r, psg_4017_w)
	AM_RANGE(0x5000, 0x5000) AM_WRITE(dancexpt_5000_w)
	AM_RANGE(0x5100, 0x5100) AM_WRITE(dancexpt_5100_w)
	AM_RANGE(0x5200, 0x5200) AM_WRITE(MWA8_NOP)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( dancexpt )
{
	common_reset();
	memset(regs, 0, sizeof(regs));
	regs[0] = 0x06;
	prg_bank(0, 2, 0);
	prg_bank(2, 2, 7);
	ppu2c03b_set_mirroring(0, PPU_MIRROR_VERT);
}

/*************************************
 *
 *  Rumble Station
 *
 *************************************/

static void rumblstn_update(void)
{
	chr_bank(((regs[0] >> 4) << 3) | ((regs[1] >> 4) & 0x07));
	prg_bank(0, 4, ((regs[0] & 0x0f) << 1) | (regs[1] & 0x01));
}

static WRITE8_HANDLER( rumblstn_6000_w )
{
	regs[0] = data;
	rumblstn_update();
}

static WRITE8_HANDLER( rumblstn_8000_w )
{
	regs[1] = data;
	rumblstn_update();
}

static ADDRESS_MAP_START( rumblstn_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x6000, 0x7fff) AM_WRITE(rumblstn_6000_w)
	AM_RANGE(0x8000, 0xffff) AM_WRITE(rumblstn_8000_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( rumblstn )
{
	common_reset();
	memset(regs, 0, sizeof(regs));
	rumblstn_update();
	ppu2c03b_set_mirroring(0, PPU_MIRROR_HORZ);
}

/*************************************
 *
 *  9-in-1
 *
 *************************************/

static void nes9in1_update(void)
{
	int bank = ((regs[1] >> 3) & 0x03) ^ 0x03;

	chr_bank((regs[0] >> 4) & 0x07);

	if (regs[1] & 0x40)
	{
		prg_bank(0, 2, bank << 1);
		prg_bank(2, 2, (bank << 1) + 1);
	}
	else
	{
		int low = (regs[1] >> 5) & 0x01;

		prg_bank(0, 2, (bank << 1) | low);
		prg_bank(2, 2, (bank << 1) | low);
	}
}

static WRITE8_HANDLER( nes9in1_6000_w )
{
	regs[0] = data;
	nes9in1_update();
}

static WRITE8_HANDLER( nes9in1_6004_w )
{
	regs[1] = data;
	nes9in1_update();
}

static ADDRESS_MAP_START( nes9in1_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x6000, 0x6000) AM_WRITE(nes9in1_6000_w)
	AM_RANGE(0x6004, 0x6004) AM_WRITE(nes9in1_6004_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( nes9in1 )
{
	/* the banks are not cleared, as the program handles the reset itself */
	common_reset();
	nes9in1_update();
	ppu2c03b_set_mirroring(0, PPU_MIRROR_VERT);
}

static DRIVER_INIT( nes9in1 )
{
	memset(regs, 0, sizeof(regs));
}

/*************************************
 *
 *  2 Player Athletics
 *
 *************************************/

static void pathlet_update(void)
{
	int chr = (regs[0] & 0x80) ? (regs[1] & 0x03) : (regs[0] & 0x03);

	chr_bank(chr | (regs[1] & 0x04));

	if (regs[1] & 0x10)
	{
		int bank = (regs[1] >> 6) & 0x03;

		prg_bank(0, 2, bank << 1);
		prg_bank(2, 2, (bank << 1) + 1);
	}
	else
	{
		int bank = (regs[1] >> 5) & 0x07;

		prg_bank(0, 2, bank);
		prg_bank(2, 2, bank);
	}

	ppu2c03b_set_mirroring(0, (regs[1] & 0x08) ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);
}

static READ8_HANDLER( pathlet_6000_r )
{
	return 0x00;
}

static WRITE8_HANDLER( pathlet_8000_w )
{
	regs[0] = data;
	pathlet_update();
}

static WRITE8_HANDLER( pathlet_8800_w )
{
	regs[1] = data;
	pathlet_update();
}

static ADDRESS_MAP_START( pathlet_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x6000, 0x6000) AM_READ(pathlet_6000_r)
	AM_RANGE(0x8000, 0x8000) AM_WRITE(pathlet_8000_w)
	AM_RANGE(0x8800, 0x8800) AM_WRITE(pathlet_8800_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( pathlet )
{
	common_reset();
	memset(regs, 0, sizeof(regs));
	pathlet_update();
}

/*************************************
 *
 *  N-Vision Baseball
 *
 *************************************/

static WRITE8_HANDLER( nvbaseb_bank_w )
{
	/* only the address selects the banks, the data is ignored */
	chr_bank((offset >> 3) & 0x07);
	prg_bank(0, 4, offset & 0x07);
}

static ADDRESS_MAP_START( nvbaseb_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x8000, 0xffff) AM_WRITE(nvbaseb_bank_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

/*************************************
 *
 *  MMC3 like boards
 *
 *************************************/

enum
{
	MMC3_FLASHBACK,		/* CHR RAM */
	MMC3_TAIKEE,		/* CHR ROM with outer bank */
	MMC3_PPONG			/* CHR ROM */
};

static int mmc3_type;
static UINT8 mmc3_banksel;
static UINT8 mmc3_bank[8];
static UINT8 mmc3_extra[4];
static UINT8 mmc3_ramprot;
static int mmc3_irq_counter;
static int mmc3_irq_latch;
static int mmc3_irq_enable;

static void mmc3_update_prg(void)
{
	int mask, outer;
	int bank[4];
	int i;

	/* solder pad area selected, nothing is connected there */
	if (mmc3_extra[1] & 1)
	{
		memset(memory_region(REGION_CPU1) + 0x8000, 0, 0x8000);

		for (i = 0; i < 4; ++i)
			prg_page[i] = -1;

		return;
	}

	if (mmc3_extra[0] & 0x40)
	{
		mask = 0x0f;
		outer = (mmc3_extra[0] & 0x07) << 4;
	}
	else
	{
		mask = 0x1f;
		outer = (mmc3_extra[0] & 0x06) << 4;
	}

	if ((mmc3_extra[3] & 0x03) == 0x00)
	{
		int swap = (mmc3_banksel & 0x40) ? 2 : 0;

		bank[swap] = outer | (mmc3_bank[6] & mask);
		bank[swap ^ 2] = outer | (0x1e & mask);
		bank[1] = outer | (mmc3_bank[7] & mask);
		bank[3] = outer | (0x1f & mask);
	}
	else
	{
		int base = mmc3_bank[6] & mask;

		for (i = 0; i < 4; ++i)
		{
			if ((mmc3_extra[3] & 0x03) == 0x03)
				bank[i] = outer | (base + i);
			else
				bank[i] = outer | (base + (i & 1));
		}
	}

	for (i = 0; i < 4; ++i)
		prg_bank(i, 1, bank[i]);
}

static void mmc3_update_chr(void)
{
	int bank[6] = { 0x00, 0x02, 0x04, 0x05, 0x06, 0x07 };
	int max = memory_region_length(REGION_GFX1) / 0x400 - 1;
	int invert = 0;
	int i;

	if (mmc3_extra[3] & 0x10)
	{
		int outer = (mmc3_extra[2] & 0x0f) << 3;

		for (i = 0; i < 6; ++i)
			bank[i] |= outer;
	}
	else
	{
		int mask = 0x1f;
		int outer = 0;

		if (mmc3_type == MMC3_FLASHBACK)
		{
			outer = (mmc3_extra[0] & 0x30) << 1;
		}
		else if (mmc3_type == MMC3_TAIKEE)
		{
			mask = 0x3f;
			switch (mmc3_extra[0])
			{
				case 0xe0 : outer = 0x20; break;
				case 0xe8 : outer = 0x80; break;
				case 0xf2 : outer = 0x100; break;
				case 0xfb : outer = 0x180; break;
			}
		}
		else
		{
			mask = 0x7f;
		}

		for (i = 0; i < 6; ++i)
			bank[i] = outer | (mmc3_bank[i] & mask);

		if (mmc3_banksel & 0x80)
			invert = 4;
	}

	/* two 2k banks followed by four 1k banks, optionally with A12 inverted */
	for (i = 0; i < 2; ++i)
		ppu2c03b_set_videorom_bank(0, (i * 2) ^ invert, 2, (bank[i] & max) >> 1, 128);

	for (i = 2; i < 6; ++i)
		ppu2c03b_set_videorom_bank(0, (i + 2) ^ invert, 1, bank[i] & max, 64);
}

static void mmc3_update(void)
{
	mmc3_update_prg();
	mmc3_update_chr();
}

static WRITE8_HANDLER( mmc3_6000_w )
{
	int reg = offset & 0x03;

	if (!(mmc3_ramprot & 0x80))
		return;

	/* registers 0 and 3 are locked by the bit 7 of the register 3 */
	if ((reg == 0 || reg == 3) && (mmc3_extra[3] & 0x80))
		return;

	mmc3_extra[reg] = data;
	mmc3_update();
}

static WRITE8_HANDLER( mmc3_8000_w )
{
	switch (offset & 0x6001)
	{
		case 0x0000 :
			mmc3_banksel = data;
			mmc3_update();
			break;
		case 0x0001 :
			mmc3_bank[mmc3_banksel & 0x07] = data;
			mmc3_update();
			break;
		case 0x2000 :
			ppu2c03b_set_mirroring(0, (data & 1) ? PPU_MIRROR_HORZ : PPU_MIRROR_VERT);
			break;
		case 0x2001 :
			mmc3_ramprot = data;
			break;
		case 0x4000 :
			mmc3_irq_counter = data ^ 0xff;
			break;
		case 0x4001 :
			mmc3_irq_latch = data;
			break;
		case 0x6000 :
			cpunum_set_input_line(0, M6502_IRQ_LINE, CLEAR_LINE);
			mmc3_irq_enable = 0;
			break;
		case 0x6001 :
			mmc3_irq_enable = 1;
			break;
	}
}

static void mmc3_scanline(int num, int scanline, int vblank, int blanked)
{
	if (mmc3_irq_enable && !blanked && scanline < 240)
	{
		if (--mmc3_irq_counter == -1)
		{
			mmc3_irq_counter = mmc3_irq_latch;
			cpunum_set_input_line(0, M6502_IRQ_LINE, ASSERT_LINE);
		}
	}
}

static int mmc3_vidaccess(int num, int address, int data)
{
	if (address < 0x2000 && mmc3_type == MMC3_FLASHBACK)
		ppu2c03b_videorom_w(num, address, data);

	return data;
}

static ADDRESS_MAP_START( mmc3_map, ADDRESS_SPACE_PROGRAM, 8 )
	AM_RANGE(0x6000, 0x7fff) AM_WRITE(mmc3_6000_w)
	AM_RANGE(0x8000, 0xffff) AM_WRITE(mmc3_8000_w)
	NES_CLONE_RANGES
ADDRESS_MAP_END

static MACHINE_RESET( mmc3 )
{
	common_reset();
	pal_reset();

	mmc3_banksel = 0;
	mmc3_ramprot = 0;
	mmc3_irq_counter = 0;
	mmc3_irq_latch = 0;
	mmc3_irq_enable = 0;
	memset(mmc3_bank, 0, sizeof(mmc3_bank));
	memset(mmc3_extra, 0, sizeof(mmc3_extra));

	ppu2c03b_set_scanline_callback(0, mmc3_scanline);
	ppu2c03b_set_vidaccess_callback(0, mmc3_vidaccess);
	ppu2c03b_set_mirroring(0, PPU_MIRROR_VERT);

	mmc3_update();
}

static DRIVER_INIT( afbm7800 )
{
	mmc3_type = MMC3_FLASHBACK;
}

static DRIVER_INIT( taikee )
{
	mmc3_type = MMC3_TAIKEE;
}

/* direct reads of the ports, without the shift register */
static READ8_HANDLER( vtvppong_in0_r )
{
	return readinputport(0);
}

static READ8_HANDLER( vtvppong_in1_r )
{
	return readinputport(1);
}

static DRIVER_INIT( vtvppong )
{
	UINT8 *src, *buffer;
	int len, i;

	mmc3_type = MMC3_PPONG;

	/* the address lines of both ROMs are scrambled */
	src = memory_region(REGION_USER1);
	len = memory_region_length(REGION_USER1);
	buffer = malloc_or_die(len);
	for (i = 0; i < len; ++i)
		buffer[i] = src[BITSWAP24(i, 23, 22, 21, 20, 19, 18, 17, 15, 16, 13, 14, 10, 8, 4, 12, 11, 9, 7, 6, 5, 3, 2, 1, 0)];
	memcpy(src, buffer, len);
	free(buffer);

	src = memory_region(REGION_GFX1);
	len = memory_region_length(REGION_GFX1);
	buffer = malloc_or_die(len);
	for (i = 0; i < len; ++i)
	{
		UINT8 data = src[BITSWAP24(i, 23, 22, 21, 20, 19, 18, 17, 16, 12, 14, 13, 15, 4, 10, 8, 11, 6, 7, 5, 9, 3, 2, 1, 0)];

		buffer[i] = (data << 1) | (data >> 7);
	}
	memcpy(src, buffer, len);
	free(buffer);

	memory_install_read8_handler(0, ADDRESS_SPACE_PROGRAM, 0x4016, 0x4016, 0, 0, vtvppong_in0_r);
	memory_install_read8_handler(0, ADDRESS_SPACE_PROGRAM, 0x4017, 0x4017, 0, 0, vtvppong_in1_r);
}

static DRIVER_INIT( sudoku )
{
	static const int swap[8] = { 5, 4, 7, 6, 1, 0, 3, 2 };
	UINT8 *src = memory_region(REGION_USER1);
	int len = memory_region_length(REGION_USER1);
	UINT8 *buffer = malloc_or_die(len);
	int i;

	for (i = 0; i < len; ++i)
		buffer[i] = src[(i & ~7) | swap[i & 7]];

	memcpy(src, buffer, len);
	free(buffer);
}

/*************************************
 *
 *  Input ports
 *
 *************************************/

#define NES_PAD(player, start) \
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(player) PORT_NAME("A") \
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(player) PORT_NAME("B") \
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(player) PORT_NAME("Select") \
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, start ) \
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(player) PORT_8WAY \
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(player) PORT_8WAY \
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(player) PORT_8WAY \
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(player) PORT_8WAY

INPUT_PORTS_START( nes_clone )
	PORT_START_TAG("IO0")
	NES_PAD(1, IPT_START1)

	PORT_START_TAG("IO1")
	NES_PAD(2, IPT_START2)
INPUT_PORTS_END

INPUT_PORTS_START( papsudok )
	PORT_START_TAG("IO0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(1) PORT_NAME("Auto Play")
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_BUTTON4 ) PORT_PLAYER(1) PORT_NAME("7") PORT_CODE(KEYCODE_7_PAD)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1) PORT_NAME("Exit / Menu")
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1) PORT_NAME("Start / Enter")

	PORT_START_TAG("IO1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON5 ) PORT_PLAYER(1) PORT_NAME("1") PORT_CODE(KEYCODE_1_PAD)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON6 ) PORT_PLAYER(1) PORT_NAME("2") PORT_CODE(KEYCODE_2_PAD)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON7 ) PORT_PLAYER(1) PORT_NAME("6") PORT_CODE(KEYCODE_6_PAD)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_BUTTON8 ) PORT_PLAYER(1) PORT_NAME("3") PORT_CODE(KEYCODE_3_PAD)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON9 ) PORT_PLAYER(1) PORT_NAME("9") PORT_CODE(KEYCODE_9_PAD)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_BUTTON10 ) PORT_PLAYER(1) PORT_NAME("5") PORT_CODE(KEYCODE_5_PAD)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_SERVICE1 ) PORT_NAME("8") PORT_CODE(KEYCODE_8_PAD)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_SERVICE2 ) PORT_NAME("4") PORT_CODE(KEYCODE_4_PAD)
INPUT_PORTS_END

INPUT_PORTS_START( dnce2000 )
	PORT_START_TAG("IO0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1) PORT_NAME("Down-Left")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1) PORT_NAME("Down-Right")
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(1) PORT_NAME("Up-Left / Select")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START1 ) PORT_NAME("Up-Right / Start")
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1)

	PORT_START_TAG("IO1")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

INPUT_PORTS_START( twindncr )
	PORT_START_TAG("IO0")
	PORT_BIT( 0x03, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(1) PORT_NAME("Select")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START1 )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1)

	PORT_START_TAG("IO1")
	PORT_BIT( 0x0f, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(2)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(2)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(2)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(2)
INPUT_PORTS_END

INPUT_PORTS_START( dancexpt )
	PORT_START_TAG("IO1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1)
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1)
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1)
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(1)
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_BUTTON4 ) PORT_PLAYER(1)
INPUT_PORTS_END

INPUT_PORTS_START( digezlg )
	PORT_START_TAG("IO0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(1) PORT_NAME("Select")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1) PORT_8WAY
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_START1 )

	PORT_START_TAG("IO1")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

INPUT_PORTS_START( danzkara )
	PORT_START_TAG("IO0")
	NES_PAD(1, IPT_START1)

	PORT_START_TAG("IO1")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

INPUT_PORTS_START( 2pathlet )
	PORT_START_TAG("IO0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1)
	PORT_BIT( 0x7e, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(1)

	PORT_START_TAG("IO1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(2)
	PORT_BIT( 0x7e, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x80, IP_ACTIVE_HIGH, IPT_BUTTON2 ) PORT_PLAYER(2)
INPUT_PORTS_END

INPUT_PORTS_START( nvbaseb )
	PORT_START_TAG("IO0")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_BUTTON1 ) PORT_PLAYER(1) PORT_NAME("Swing")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_UNUSED )
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(1) PORT_NAME("Select")
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START1 )
	PORT_BIT( 0xf0, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START_TAG("IO1")
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

INPUT_PORTS_START( vtvppong )
	PORT_START_TAG("IO0")
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT ) PORT_PLAYER(1)
	PORT_BIT( 0xfd, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START_TAG("IO1")
	PORT_BIT( 0x01, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP ) PORT_PLAYER(1)
	PORT_BIT( 0x02, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT ) PORT_PLAYER(1)
	PORT_BIT( 0x04, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN ) PORT_PLAYER(1)
	PORT_BIT( 0x08, IP_ACTIVE_HIGH, IPT_START1 )
	PORT_BIT( 0x10, IP_ACTIVE_HIGH, IPT_BUTTON3 ) PORT_PLAYER(1) PORT_NAME("Select")
	PORT_BIT( 0xe0, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

/*************************************
 *
 *  Machine drivers
 *
 *************************************/

static void ppu_nmi(int num, int *ppu_regs)
{
	cpunum_set_input_line(0, INPUT_LINE_NMI, PULSE_LINE);
}

static const ppu2c03b_interface ppu_interface =
{
	1,						/* num */
	{ REGION_GFX1 },		/* vrom gfx region, CHR RAM if missing */
	{ 0 },					/* gfxlayout num */
	{ 0 },					/* color base */
	{ PPU_MIRROR_NONE },	/* mirroring */
	{ ppu_nmi }				/* nmi */
};

/* palette of the composite 2C02, converted from the YUV color space */
static PALETTE_INIT( nes_clone )
{
	static const double brightness[3][4] =
	{
		{ 0.50, 0.75, 1.0, 1.0 },
		{ 0.29, 0.45, 0.73, 0.9 },
		{ 0, 0.24, 0.47, 0.77 }
	};
	static const double kr = 0.2989, kb = 0.1145, ku = 2.029, kv = 1.140;
	int i;

	for (i = 0; i < 64; ++i)
	{
		int level = i >> 4;
		int hue = i & 0x0f;
		double y = 0, u = 0, v = 0;
		double rgb[3];
		int c;

		if (hue == 0)
		{
			y = brightness[0][level];
		}
		else if (hue == 13)
		{
			y = brightness[2][level];
		}
		else if (hue < 13)
		{
			double rad = (hue * 30 + 287.0) * M_PI / 180.0;

			y = brightness[1][level];
			u = 0.22 * cos(rad);
			v = 0.22 * sin(rad);
		}

		rgb[0] = y + kv * v;
		rgb[1] = y - (kb * ku * u + kr * kv * v) / (1 - kb - kr);
		rgb[2] = y + ku * u;

		for (c = 0; c < 3; ++c)
		{
			rgb[c] = floor(rgb[c] * 255.0 + 0.5);
			if (rgb[c] < 0)
				rgb[c] = 0;
			if (rgb[c] > 255)
				rgb[c] = 255;
		}

		palette_set_color(i, rgb[0], rgb[1], rgb[2]);
	}
}

static VIDEO_START( nes_clone )
{
	ppu2c03b_init(&ppu_interface);

	return 0;
}

static VIDEO_UPDATE( nes_clone )
{
	ppu2c03b_render(0, bitmap, 0, 0, 0, 0);
}

static struct NESinterface nes_interface =
{
	REGION_CPU1
};

static MACHINE_DRIVER_START( nes_clone )

	/* basic machine hardware */
	MDRV_CPU_ADD_TAG("main", N2A03, NTSC_CPU_CLOCK)
	MDRV_CPU_PROGRAM_MAP(nes_clone_map, 0)

	MDRV_FRAMES_PER_SECOND(NTSC_FPS)
	MDRV_VBLANK_DURATION((int)(1000000.0 / NTSC_FPS * 22 / 262))

	MDRV_MACHINE_RESET(nes_clone)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(32*8, 30*8)
	MDRV_VISIBLE_AREA(0*8, 32*8-1, 0*8, 30*8-1)
	MDRV_PALETTE_LENGTH(4*16)
	MDRV_COLORTABLE_LENGTH(4*8)

	MDRV_PALETTE_INIT(nes_clone)
	MDRV_VIDEO_START(nes_clone)
	MDRV_VIDEO_UPDATE(nes_clone)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_MONO("mono")

	MDRV_SOUND_ADD(NES, 0)
	MDRV_SOUND_CONFIG(nes_interface)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)

	MDRV_SOUND_ADD(DAC, 0)
	MDRV_SOUND_ROUTE(ALL_OUTPUTS, "mono", 0.50)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( nes_clone_pal )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_REPLACE("main", N2A03, PAL_CPU_CLOCK)
	MDRV_FRAMES_PER_SECOND(PAL_FPS)
	MDRV_VBLANK_DURATION((int)(1000000.0 / PAL_FPS * 72 / 312))
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( dnce2000 )
	MDRV_IMPORT_FROM(nes_clone_pal)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(dnce2000_map, 0)
	MDRV_MACHINE_RESET(dnce2000)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( sudoku )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(dnce2000_map, 0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( vtvsocr )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(vtvsocr_map, 0)
	MDRV_MACHINE_RESET(vtvsocr)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( danzkara )
	MDRV_IMPORT_FROM(nes_clone_pal)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(vtvsocr_map, 0)
	MDRV_MACHINE_RESET(danzkara)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( twindncr )
	MDRV_IMPORT_FROM(nes_clone_pal)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(twindncr_map, 0)
	MDRV_MACHINE_RESET(twindncr)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( dancexpt )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(dancexpt_map, 0)
	MDRV_MACHINE_RESET(dancexpt)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( rumblstn )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(rumblstn_map, 0)
	MDRV_MACHINE_RESET(rumblstn)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( nes9in1 )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(nes9in1_map, 0)
	MDRV_MACHINE_RESET(nes9in1)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( 2pathlet )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(pathlet_map, 0)
	MDRV_MACHINE_RESET(pathlet)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( nvbaseb )
	MDRV_IMPORT_FROM(nes_clone)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(nvbaseb_map, 0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( mmc3 )
	MDRV_IMPORT_FROM(nes_clone_pal)
	MDRV_CPU_MODIFY("main")
	MDRV_CPU_PROGRAM_MAP(mmc3_map, 0)
	MDRV_MACHINE_RESET(mmc3)
MACHINE_DRIVER_END

/*************************************
 *
 *  ROM definitions
 *
 *************************************/

ROM_START( afbm7800 )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x100000, REGION_USER1, 0 )
	ROM_LOAD( "atariflashbackmini7800.bin", 0x00000, 0x100000, CRC(da4d9483) SHA1(c04465ff5bd5ca7abf088fe771b8e71c157afb89) )
	ROM_REGION( 0x8000, REGION_GFX1, ROMREGION_ERASE00 )
ROM_END

ROM_START( dnce2000 )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x40000, REGION_USER1, 0 )
	ROM_LOAD( "dance.bin", 0x00000, 0x40000, CRC(0982bb50) SHA1(bd608159d7e624ea345f2a188de51cb1aa116421) )
ROM_END

ROM_START( glkdance )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x80000, REGION_USER1, 0 )
	ROM_LOAD( "glkdance.bin", 0x00000, 0x80000, CRC(1855c027) SHA1(0fac92231b686c61586853b6203c11f9a98aaa19) )
ROM_END

ROM_START( flshdnce )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x100000, REGION_USER1, 0 )
	ROM_LOAD( "noac_dance2_prg_1m.bin", 0x00000, 0x100000, CRC(ce3c0f39) SHA1(ef8c1dcc813bb3e5b1d22ba4fca1add59bb9fd64) )
ROM_END

ROM_START( twindncr )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x80000, REGION_USER1, 0 )
	ROM_LOAD( "twindancers_full_raw.bin", 0x00000, 0x80000, CRC(1d8d7c5b) SHA1(f3399c56d19fa080ba98576972d82d9df277211d) )
ROM_END

ROM_START( croaky )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x80000, REGION_USER1, 0 )
	ROM_LOAD( "croakykaraoke_16in1.bin", 0x00000, 0x80000, CRC(5f939fd6) SHA1(9dd56b1ee5f27a7d9b42c2638c6a06fac5554c9b) )
ROM_END

ROM_START( papsudok )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x80000, REGION_USER1, 0 )
	ROM_LOAD( "sudoku2.bin", 0x00000, 0x80000, CRC(d1ffcc1e) SHA1(2010e60933a08d0b9271ef37f338758aacba6d2d) )
ROM_END

ROM_START( nytsudo )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x80000, REGION_USER1, 0 )
	ROM_LOAD( "nytsudoku.bin", 0x00000, 0x80000, CRC(9aab1977) SHA1(6948f34d67204287418cdf79f1ca0fa0c26670e3) )
ROM_END

ROM_START( vtvppong )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x40000, REGION_USER1, 0 )
	ROM_LOAD( "vtvpongcpu.bin", 0x00000, 0x40000, CRC(52df95fa) SHA1(3015bcc90eee862b3568f122b402c9defa566aab) )
	ROM_REGION( 0x20000, REGION_GFX1, 0 )
	ROM_LOAD( "vtvpongppu.bin", 0x00000, 0x20000, CRC(474dfc0c) SHA1(4d0afab111e40172ae0b31e94f1b74b73a18385f) )
ROM_END

ROM_START( pjoypj001 )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x100000, REGION_USER1, 0 )
	ROM_LOAD( "powerjoy_pj001_lh28f008sc_89a6.bin", 0x00000, 0x100000, CRC(e655e0aa) SHA1(c96d3422e26451c366fee2151fedccb95014cbc7) )
	ROM_REGION( 0x80000, REGION_GFX1, 0 )
	ROM_LOAD( "powerjoy_pj001_te28f400ceb_00894471.bin", 0x00000, 0x80000, CRC(edca9b66) SHA1(f2f6d9043f524748282065b2fa0ca323ddd7d008) )
ROM_END

ROM_START( dancexpt )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x20000, REGION_USER1, 0 )
	ROM_LOAD( "dancingexpert27c010.bin", 0x00000, 0x20000, CRC(658ba2ea) SHA1(c08f6a2735b3c7383cba3a5fa3af905d5af6926f) )
	ROM_REGION( 0x40000, REGION_GFX1, 0 )
	ROM_LOAD( "dancingexpert27c020.bin", 0x00000, 0x40000, CRC(b653c40c) SHA1(9b74e56768ea5b5309df9761fb442b9be0be46e9) )
ROM_END

ROM_START( vtvsocr )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x40000, REGION_USER1, 0 )
	ROM_LOAD16_WORD_SWAP( "virtualtvsoccer.bin", 0x00000, 0x40000, CRC(2cfe42aa) SHA1(c2cafdbd5cc6491c94efd3f1be4b70c9de737b46) )
ROM_END

ROM_START( danzkara )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x100000, REGION_USER1, 0 )
	ROM_LOAD16_WORD_SWAP( "bs-danz-r2.bin", 0x00000, 0x100000, CRC(806be92b) SHA1(07bad2f383dc578fa8fc83b0c1886001bf1d72b9) )
ROM_END

ROM_START( digezlg )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x200000, REGION_USER1, ROMREGION_ERASE00 )
	ROM_LOAD( "15-in-1_digitalezlg.bin", 0x00000, 0x80000, CRC(11944bf2) SHA1(7c3744926cd1be9d7d81d29333b1839be201fefc) )
ROM_END

ROM_START( racechl8 )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x100000, REGION_USER1, 0 )
	ROM_LOAD( "pro 400 0517.u4", 0x00000, 0x100000, CRC(13f24783) SHA1(a3b8ceb8954495a7471dfe4d6cdaa15c9945fcc5) )
	ROM_REGION( 0x80000, REGION_GFX1, 0 )
	ROM_LOAD( "ppu 401 0517.u5", 0x00000, 0x80000, CRC(51c6d44b) SHA1(6a48ea1185cf0d2d0bcf9a1b2a8cc881e318d978) )
ROM_END

ROM_START( pv95in1 )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x200000, REGION_USER1, 0 )
	ROM_LOAD( "mx29f1610atc.ic1a", 0x00000, 0x200000, CRC(920f123c) SHA1(52f495916662d42a8f1ee2150ae970ddf18b7e5d) )
	ROM_REGION( 0x200000, REGION_GFX1, 0 )
	ROM_LOAD( "mx29f1610atc.ic2a", 0x00000, 0x200000, CRC(ca88e21c) SHA1(559d13806c9539f983ae929a0132af8ef381bd12) )
ROM_END

ROM_START( rumblstn )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x100000, REGION_USER1, 0 )
	ROM_LOAD( "prg.u10", 0x00000, 0x100000, CRC(3ff56349) SHA1(3eacc43571baf396815fbccf1f080c2b00358b0f) )
	ROM_REGION( 0x100000, REGION_GFX1, 0 )
	ROM_LOAD( "chr.u9", 0x00000, 0x100000, CRC(53f8d91c) SHA1(34bd1373a06246a63a4942abaf038c716bc5d21a) )
ROM_END

ROM_START( nvbaseb )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x20000, REGION_USER1, ROMREGION_ERASE00 )
	ROM_LOAD( "prg_96k_all_banks.bin", 0x00000, 0x18000, CRC(045efbd1) SHA1(82272b06da2f503a6e28da7dcf3682272bc285a6) )
	ROM_REGION( 0x10000, REGION_GFX1, 0 )
	ROM_LOAD( "chr_64k_all_banks.bin", 0x00000, 0x10000, CRC(896551af) SHA1(cae747dfa1e9e7fc88137539da8237ad286e789f) )
ROM_END

ROM_START( 2pathlet )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x20000, REGION_USER1, 0 )
	ROM_LOAD( "es-a0ya1_4in1_prg.bin", 0x00000, 0x20000, CRC(f77a2663) SHA1(ed60f0c5115d59b3d734f1410a760dd39804cc7e) )
	ROM_REGION( 0x10000, REGION_GFX1, 0 )
	ROM_LOAD( "es-a0ya1_4in1_chr.bin", 0x00000, 0x10000, CRC(aa998ce9) SHA1(98cd446333e948b80fe4ad14dc5d812bbca10d72) )
ROM_END

ROM_START( nes9in1 )
	ROM_REGION( 0x10000, REGION_CPU1, ROMREGION_ERASE00 )
	ROM_REGION( 0x20000, REGION_USER1, 0 )
	ROM_LOAD( "prg_128kb.bin", 0x00000, 0x20000, CRC(a0d1134e) SHA1(e27ebc6ef994ea254231d611c73cd51c4041d181) )
	ROM_REGION( 0x10000, REGION_GFX1, 0 )
	ROM_LOAD( "chr_64kb.bin", 0x00000, 0x10000, CRC(705af081) SHA1(7dd1d84b3b92a57defb05b59e7564f80c4817e45) )
ROM_END

/*************************************
 *
 *  Game drivers
 *
 *************************************/

GAME( 2004, afbm7800,  0, mmc3,     nes_clone, afbm7800, ROT0, "Atari / Nice Code", "Atari Flashback Mini 7800", 0 )
GAME( 200?, dnce2000,  0, dnce2000, dnce2000,  0,        ROT0, "Shenzhen Soyin Electric Appliance Ind. Co., Ltd.", "Dance 2000 / Hot 2000 (Jin Bao TV Dancing Carpet, SY-2000-04)", 0 )
GAME( 200?, glkdance,  0, dnce2000, dnce2000,  0,        ROT0, "Gold Leopard King", "GLK Dance (36-in-1)", 0 )
GAME( 200?, flshdnce,  0, dnce2000, dnce2000,  0,        ROT0, "<unknown>", "Dance 2000 / Flash Dance", 0 )
GAME( 200?, twindncr,  0, twindncr, twindncr,  0,        ROT0, "ABL", "Twin Dancers", 0 )
GAME( 2002, croaky,    0, dnce2000, nes_clone, 0,        ROT0, "<unknown>", "Croaky Karaoke 16-in-1", GAME_NOT_WORKING )
GAME( 200?, papsudok,  0, sudoku,   papsudok,  sudoku,   ROT0, "Nice Code", "Plug and Play Sudoku Game (NES based)", 0 )
GAME( 200?, nytsudo,   0, sudoku,   papsudok,  sudoku,   ROT0, "Excalibur Electronics / Nice Code", "The New York Times Sudoku", 0 )
GAME( 200?, vtvppong,  0, mmc3,     vtvppong,  vtvppong, ROT0, "<unknown>", "Virtual TV Ping Pong", GAME_NOT_WORKING )
GAME( 200?, pjoypj001, 0, mmc3,     nes_clone, taikee,   ROT0, "Trump Grand", "PowerJoy (PJ001, NES based plug & play)", GAME_NOT_WORKING )
GAME( 200?, dancexpt,  0, dancexpt, dancexpt,  0,        ROT0, "Daidaixing", "Dancing Expert", GAME_NOT_WORKING )
GAME( 200?, vtvsocr,   0, vtvsocr,  nes_clone, 0,        ROT0, "<unknown>", "Virtual TV Soccer", GAME_NOT_WORKING )
GAME( 200?, danzkara,  0, danzkara, danzkara,  0,        ROT0, "Game Star", "DanZ Kara (BS-888)", GAME_NOT_WORKING )
GAME( 200?, digezlg,   0, dnce2000, digezlg,   0,        ROT0, "LG", "Digital ez LG", GAME_NOT_WORKING )
GAME( 2005, racechl8,  0, mmc3,     nes_clone, taikee,   ROT0, "Play Vision / Taikee", "Racing Challenge - 8 Games In 1", 0 )
GAME( 200?, pv95in1,   0, mmc3,     nes_clone, taikee,   ROT0, "Play Vision", "Play Vision 95 Games in 1", GAME_NOT_WORKING )
GAME( 2005, rumblstn,  0, rumblstn, nes_clone, 0,        ROT0, "Systema / Pelican / Color Dreams", "Rumble Station 15-in-1", 0 )
GAME( 2005, nvbaseb,   0, nvbaseb,  nvbaseb,   0,        ROT0, "N-Vision", "Grand Slam Baseball (Home Run Baseball)", 0 )
GAME( 2005, 2pathlet,  0, 2pathlet, 2pathlet,  0,        ROT0, "<unknown>", "2 Player Athletics", 0 )
GAME( 2005, nes9in1,   0, nes9in1,  nes_clone, nes9in1,  ROT0, "<unknown>", "unknown 9-in-1 NES-based TV Game Console", 0 )
