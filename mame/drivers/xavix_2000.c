// license:BSD-3-Clause
// copyright-holders:David Haywood
/*
 * XaviX 2000 type CPU hardware titles (2nd XaviX generation?)
 *
 * These use the SSD 2000 NEC 85605-621 type CPU.
 *
 * This CPU type adds extra opcodes that don't appear to be present in the 97/98 types.
 * It does not appear to support the bitmap modes or 16-bit ROMs found in the 2002 type.
 *
 * It is possible some games in the regular XaviX drivers use this type, there
 * does not appear to be a way to tell unless the extra opcodes are used or the CPU
 * has been decapped.
 *
 * Differences from MAME:
 * - The Super XaviX bitmap layer and extended registers are not emulated.
 * - The sound is generated at the sound sample rate instead of the one of the
 *   sound sequencer.
 */

#include "driver.h"
#include "includes/xavix.h"

static READ8_HANDLER(lightgun_r)
{
	return 0xff;
}

static ADDRESS_MAP_START(extbus_8mb_readmem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x000000, 0x7fffff) AM_READ(MRA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(extbus_8mb_writemem, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x000000, 0x7fffff) AM_WRITE(MWA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(lowbus_readmem, ADDRESS_SPACE_DATA, 8)
	AM_RANGE(0x0000, 0x3fff) AM_READ(MRA8_RAM)
	AM_RANGE(0x4000, 0x4fff) AM_READ(xavix_memoryemu_txarray_r)
	AM_RANGE(0x6000, 0x67ff) AM_READ(MRA8_RAM)
	AM_RANGE(0x6800, 0x68ff) AM_READ(MRA8_RAM)
	AM_RANGE(0x6900, 0x69ff) AM_READ(MRA8_RAM)
	AM_RANGE(0x6a00, 0x6a1f) AM_READ(MRA8_RAM)
	AM_RANGE(0x6fc8, 0x6fcf) AM_READ(xavix_tmap1_regs_r)
	AM_RANGE(0x6fd0, 0x6fd7) AM_READ(xavix_tmap2_regs_r)
	AM_RANGE(0x6fd8, 0x6fd8) AM_READ(xavix_spriteregs_r)
	AM_RANGE(0x6fe0, 0x6fe0) AM_READ(xavix_spritefragment_dma_status_r)
	AM_RANGE(0x6fe8, 0x6fe8) AM_READ(xavix_arena_start_r)
	AM_RANGE(0x6fe9, 0x6fe9) AM_READ(xavix_arena_end_r)
	AM_RANGE(0x6fea, 0x6fea) AM_READ(xavix_arena_control_r)
	AM_RANGE(0x6ff0, 0x6ff2) AM_READ(MRA8_RAM)
	AM_RANGE(0x6ff8, 0x6ff8) AM_READ(xavix_dispctrl_6ff8_r)
	AM_RANGE(0x6ff9, 0x6ff9) AM_READ(xavix_pal_ntsc_r)
	AM_RANGE(0x6ffa, 0x6ffb) AM_READ(MRA8_RAM)
	AM_RANGE(0x6ffc, 0x6fff) AM_READ(lightgun_r)
	AM_RANGE(0x7400, 0x757f) AM_READ(MRA8_RAM)
	AM_RANGE(0x75f0, 0x75f1) AM_READ(xavix_sound_voice_startstop_r)
	AM_RANGE(0x75f2, 0x75f3) AM_READ(xavix_sound_voice_updateenv_r)
	AM_RANGE(0x75f4, 0x75f5) AM_READ(xavix_sound_voice_status_r)
	AM_RANGE(0x75f6, 0x75f6) AM_READ(xavix_sound_volume_r)
	AM_RANGE(0x75f7, 0x75f7) AM_READ(xavix_sound_regbase_r)
	AM_RANGE(0x75f8, 0x75f8) AM_READ(xavix_sound_cyclerate_r)
	AM_RANGE(0x75f9, 0x75f9) AM_READ(xavix_sound_mixer_r)
	AM_RANGE(0x75fa, 0x75fd) AM_READ(xavix_sound_tp_r)
	AM_RANGE(0x75fe, 0x75fe) AM_READ(xavix_sound_irq_status_r)
	AM_RANGE(0x75ff, 0x75ff) AM_READ(xavix_sound_dac_control_r)
	AM_RANGE(0x7900, 0x7902) AM_READ(xavix_extintrf_790x_r)
	AM_RANGE(0x7980, 0x7980) AM_READ(xavix_rom_dmastat_r)
	AM_RANGE(0x7981, 0x7987) AM_READ(MRA8_RAM)
	AM_RANGE(0x7a00, 0x7a00) AM_READ(xavix_io0_data_r)
	AM_RANGE(0x7a01, 0x7a01) AM_READ(xavix_io1_data_r)
	AM_RANGE(0x7a02, 0x7a02) AM_READ(xavix_io0_direction_r)
	AM_RANGE(0x7a03, 0x7a03) AM_READ(xavix_io1_direction_r)
	AM_RANGE(0x7a80, 0x7a80) AM_READ(xavix_ioevent_enable_r)
	AM_RANGE(0x7a81, 0x7a81) AM_READ(xavix_ioevent_irqstate_r)
	AM_RANGE(0x7b00, 0x7b01) AM_READ(xavix_anport_r)
	AM_RANGE(0x7b10, 0x7b11) AM_READ(xavix_anport2_r)
	AM_RANGE(0x7b80, 0x7b80) AM_READ(xavix_adc_7b80_r)
	AM_RANGE(0x7b81, 0x7b81) AM_READ(xavix_adc_7b81_r)
	AM_RANGE(0x7c00, 0x7c00) AM_READ(xavix_timer_status_r)
	AM_RANGE(0x7c01, 0x7c01) AM_READ(xavix_timer_baseval_r)
	AM_RANGE(0x7c02, 0x7c02) AM_READ(xavix_timer_freq_r)
	AM_RANGE(0x7c03, 0x7c03) AM_READ(xavix_timer_curval_r)
	AM_RANGE(0x7ff0, 0x7ff1) AM_READ(xavix_barrel_r)
	AM_RANGE(0x7ff2, 0x7ff4) AM_READ(xavix_mult_param_r)
	AM_RANGE(0x7ff5, 0x7ff6) AM_READ(xavix_mult_r)
	AM_RANGE(0x7ffa, 0x7ffa) AM_READ(xavix_nmi_vector_lo_r)
	AM_RANGE(0x7ffb, 0x7ffb) AM_READ(xavix_nmi_vector_hi_r)
	AM_RANGE(0x7ffc, 0x7ffc) AM_READ(xavix_irq_source_r)
	AM_RANGE(0x7ffe, 0x7ffe) AM_READ(xavix_irq_vector_lo_r)
	AM_RANGE(0x7fff, 0x7fff) AM_READ(xavix_irq_vector_hi_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(lowbus_writemem, ADDRESS_SPACE_DATA, 8)
	AM_RANGE(0x0000, 0x3fff) AM_WRITE(MWA8_RAM) AM_BASE(&xavix_mainram)
	AM_RANGE(0x4000, 0x4fff) AM_WRITE(xavix_memoryemu_txarray_w)
	AM_RANGE(0x6000, 0x67ff) AM_WRITE(xavix_spriteram_w) AM_BASE(&xavix_fragment_sprite)
	AM_RANGE(0x6800, 0x68ff) AM_WRITE(xavix_palram_sh_w) AM_BASE(&xavix_palram_sh)
	AM_RANGE(0x6900, 0x69ff) AM_WRITE(xavix_palram_l_w) AM_BASE(&xavix_palram_l)
	AM_RANGE(0x6a00, 0x6a1f) AM_WRITE(MWA8_RAM) AM_BASE(&xavix_segment_regs)
	AM_RANGE(0x6fc8, 0x6fcf) AM_WRITE(xavix_tmap1_regs_w)
	AM_RANGE(0x6fd0, 0x6fd7) AM_WRITE(xavix_tmap2_regs_w)
	AM_RANGE(0x6fd8, 0x6fd8) AM_WRITE(xavix_spriteregs_w)
	AM_RANGE(0x6fe0, 0x6fe0) AM_WRITE(xavix_spritefragment_dma_trg_w)
	AM_RANGE(0x6fe1, 0x6fe2) AM_WRITE(xavix_spritefragment_dma_params_1_w)
	AM_RANGE(0x6fe5, 0x6fe6) AM_WRITE(xavix_spritefragment_dma_params_2_w)
	AM_RANGE(0x6fe8, 0x6fe8) AM_WRITE(xavix_arena_start_w)
	AM_RANGE(0x6fe9, 0x6fe9) AM_WRITE(xavix_arena_end_w)
	AM_RANGE(0x6fea, 0x6fea) AM_WRITE(xavix_arena_control_w)
	AM_RANGE(0x6ff0, 0x6ff2) AM_WRITE(MWA8_RAM)
	AM_RANGE(0x6ff8, 0x6ff8) AM_WRITE(xavix_dispctrl_6ff8_w)
	AM_RANGE(0x6ffa, 0x6ffa) AM_WRITE(xavix_dispctrl_posirq_x_w) AM_BASE(&xavix_posirq_x)
	AM_RANGE(0x6ffb, 0x6ffb) AM_WRITE(xavix_dispctrl_posirq_y_w) AM_BASE(&xavix_posirq_y)
	AM_RANGE(0x7400, 0x757f) AM_WRITE(MWA8_RAM)
	AM_RANGE(0x75f0, 0x75f1) AM_WRITE(xavix_sound_voice_startstop_w)
	AM_RANGE(0x75f2, 0x75f3) AM_WRITE(xavix_sound_voice_updateenv_w)
	AM_RANGE(0x75f6, 0x75f6) AM_WRITE(xavix_sound_volume_w)
	AM_RANGE(0x75f7, 0x75f7) AM_WRITE(xavix_sound_regbase_w)
	AM_RANGE(0x75f8, 0x75f8) AM_WRITE(xavix_sound_cyclerate_w)
	AM_RANGE(0x75f9, 0x75f9) AM_WRITE(xavix_sound_mixer_w)
	AM_RANGE(0x75fa, 0x75fd) AM_WRITE(xavix_sound_tp_w)
	AM_RANGE(0x75fe, 0x75fe) AM_WRITE(xavix_sound_irq_status_w)
	AM_RANGE(0x75ff, 0x75ff) AM_WRITE(xavix_sound_dac_control_w)
	AM_RANGE(0x7810, 0x7810) AM_WRITE(xavix_slotreg_7810_w)
	AM_RANGE(0x7900, 0x7902) AM_WRITE(xavix_extintrf_790x_w)
	AM_RANGE(0x7980, 0x7980) AM_WRITE(xavix_rom_dmatrg_w)
	AM_RANGE(0x7981, 0x7983) AM_WRITE(xavix_rom_dmasrc_w) AM_BASE(&xavix_rom_dma_src)
	AM_RANGE(0x7984, 0x7985) AM_WRITE(xavix_rom_dmadst_w) AM_BASE(&xavix_rom_dma_dst)
	AM_RANGE(0x7986, 0x7987) AM_WRITE(xavix_rom_dmalen_w) AM_BASE(&xavix_rom_dma_len)
	AM_RANGE(0x7a00, 0x7a00) AM_WRITE(xavix_io0_data_w)
	AM_RANGE(0x7a01, 0x7a01) AM_WRITE(xavix_io1_data_w)
	AM_RANGE(0x7a02, 0x7a02) AM_WRITE(xavix_io0_direction_w)
	AM_RANGE(0x7a03, 0x7a03) AM_WRITE(xavix_io1_direction_w)
	AM_RANGE(0x7a80, 0x7a80) AM_WRITE(xavix_ioevent_enable_w)
	AM_RANGE(0x7a81, 0x7a81) AM_WRITE(xavix_ioevent_irqack_w)
	AM_RANGE(0x7b00, 0x7b01) AM_WRITE(xavix_anport_w)
	AM_RANGE(0x7b10, 0x7b11) AM_WRITE(xavix_anport_w)
	AM_RANGE(0x7b80, 0x7b80) AM_WRITE(xavix_adc_7b80_w)
	AM_RANGE(0x7b81, 0x7b81) AM_WRITE(xavix_adc_7b81_w)
	AM_RANGE(0x7c00, 0x7c00) AM_WRITE(xavix_timer_control_w)
	AM_RANGE(0x7c01, 0x7c01) AM_WRITE(xavix_timer_baseval_w)
	AM_RANGE(0x7c02, 0x7c02) AM_WRITE(xavix_timer_freq_w)
	AM_RANGE(0x7ff0, 0x7ff1) AM_WRITE(xavix_barrel_w)
	AM_RANGE(0x7ff2, 0x7ff4) AM_WRITE(xavix_mult_param_w)
	AM_RANGE(0x7ff5, 0x7ff6) AM_WRITE(xavix_mult_w)
	AM_RANGE(0x7ff9, 0x7ff9) AM_WRITE(xavix_vector_enable_w)
	AM_RANGE(0x7ffa, 0x7ffa) AM_WRITE(xavix_nmi_vector_lo_w)
	AM_RANGE(0x7ffb, 0x7ffb) AM_WRITE(xavix_nmi_vector_hi_w)
	AM_RANGE(0x7ffc, 0x7ffc) AM_WRITE(xavix_irq_source_w)
	AM_RANGE(0x7ffe, 0x7ffe) AM_WRITE(xavix_irq_vector_lo_w)
	AM_RANGE(0x7fff, 0x7fff) AM_WRITE(xavix_irq_vector_hi_w)
ADDRESS_MAP_END

#define XAVIX_DIPS(name) \
	PORT_DIPNAME(0x01, 0x00, name) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x01, DEF_STR(On)) \
	PORT_DIPNAME(0x02, 0x00, DEF_STR(Unknown)) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x02, DEF_STR(On)) \
	PORT_DIPNAME(0x04, 0x00, DEF_STR(Unknown)) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x04, DEF_STR(On)) \
	PORT_DIPNAME(0x08, 0x00, DEF_STR(Unknown)) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x08, DEF_STR(On)) \
	PORT_DIPNAME(0x10, 0x00, DEF_STR(Unknown)) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x10, DEF_STR(On)) \
	PORT_DIPNAME(0x20, 0x00, DEF_STR(Unknown)) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x20, DEF_STR(On)) \
	PORT_DIPNAME(0x40, 0x00, DEF_STR(Unknown)) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x40, DEF_STR(On)) \
	PORT_DIPNAME(0x80, 0x00, DEF_STR(Unknown)) \
	PORT_DIPSETTING(0x00, DEF_STR(Off)) \
	PORT_DIPSETTING(0x80, DEF_STR(On))

/* the analog ports of the ADC, the mouse ports and the region */
#define XAVIX_PORTS_AN(mouse0x, mouse0y, mouse1x, mouse1y) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED) \
	PORT_START \
	mouse0x \
	PORT_START \
	mouse0y \
	PORT_START \
	mouse1x \
	PORT_START \
	mouse1y \
	PORT_START \
	PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)

#define XAVIX_MOUSE_UNUSED PORT_BIT(0xff, IP_ACTIVE_HIGH, IPT_UNUSED)

#define XAVIX_PORTS_TAIL XAVIX_PORTS_AN(XAVIX_MOUSE_UNUSED, XAVIX_MOUSE_UNUSED, XAVIX_MOUSE_UNUSED, XAVIX_MOUSE_UNUSED)

INPUT_PORTS_START(ttv_mx)
	PORT_START
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Accel")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Brake")
	PORT_BIT(0x04, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("Pause")
	PORT_BIT(0x08, IP_ACTIVE_HIGH, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP) PORT_NAME("Motion Up")
	PORT_BIT(0x20, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN) PORT_NAME("Motion Down")
	PORT_BIT(0x40, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT) PORT_NAME("Motion Left")
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_NAME("Motion Right")

	PORT_START
	XAVIX_DIPS("IN1")

	XAVIX_PORTS_TAIL
INPUT_PORTS_END

static MACHINE_DRIVER_START(xavix2000)
	MDRV_CPU_ADD_TAG("main", XAVIX2000, XAVIX_MAIN_CLOCK)
	MDRV_CPU_CONFIG(xavix_cpu_config)
	MDRV_CPU_PROGRAM_MAP(extbus_8mb_readmem, extbus_8mb_writemem)
	MDRV_CPU_DATA_MAP(lowbus_readmem, lowbus_writemem)
	MDRV_CPU_VBLANK_INT(xavix_interrupt, 1)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(2500)

	MDRV_MACHINE_START(xavix)
	MDRV_MACHINE_RESET(xavix)

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER)
	MDRV_SCREEN_SIZE(32 * 8, 32 * 8)
	MDRV_VISIBLE_AREA(0 * 8, 32 * 8 - 1, 2 * 8, 30 * 8 - 1)
	MDRV_PALETTE_LENGTH(256)

	MDRV_VIDEO_START(xavix)
	MDRV_VIDEO_UPDATE(xavix)

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")
	MDRV_SOUND_ADD(CUSTOM, 0)
	MDRV_SOUND_CONFIG(xavix_sound_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(xavix2000_i2c)
	MDRV_IMPORT_FROM(xavix2000)
	MDRV_NVRAM_HANDLER(xavix_i2c)
MACHINE_DRIVER_END

ROM_START(tom_jump)
	ROM_REGION(0x800000, REGION_CPU1, ROMREGION_ERASE00)
	ROM_LOAD("tom_jump.bin", 0x000000, 0x800000, CRC(20bf5c17) SHA1(bca7535baa6a54ad3ee0929bd3b74a22cb5139da))
ROM_END

GAME(2005, tom_jump, 0, xavix2000_i2c, ttv_mx, xavix_i2c_24c04, ROT0, "Tomy / SSD Company Ltd.", "TV de Asobitai IDATEN Jump: Gekisou IDATEN Battle (Japan)", GAME_IMPERFECT_SOUND | GAME_SUPPORTS_SAVE)

