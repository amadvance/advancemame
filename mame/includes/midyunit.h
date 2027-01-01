// license:BSD-3-Clause
// copyright-holders:Alex Pasadyn, Zsolt Vasvari, Ernesto Corvi, Aaron Giles
/*
 * Williams/Midway Y/Z-unit system
 */

/*
 * Pixel clock divided by the total pixels and lines set by the games in the
 * registers of the TMS34010 and TMS34020, as MAME does. All the Y, T, W and X
 * unit games use the same values, only Narc on the Z unit is different.
 */
#define MIDYUNIT_VTOTAL 289
#define MIDYUNIT_FPS (8000000.0 / (506 * MIDYUNIT_VTOTAL)) /* 54.71 Hz */
#define MIDZUNIT_VTOTAL 433
#define MIDZUNIT_FPS (16000000.0 / (674 * MIDZUNIT_VTOTAL)) /* 54.82 Hz */

/* duration in microseconds of the lines not visible */
#define MIDYUNIT_VBLANK(yvis) ((1000000 * (MIDYUNIT_VTOTAL - (yvis))) / (MIDYUNIT_FPS * MIDYUNIT_VTOTAL))
#define MIDZUNIT_VBLANK(yvis) ((1000000 * (MIDZUNIT_VTOTAL - (yvis))) / (MIDZUNIT_FPS * MIDZUNIT_VTOTAL))

extern UINT16* midyunit_cmos_ram;
extern UINT32 midyunit_cmos_page;

WRITE16_HANDLER(midyunit_cmos_w);
READ16_HANDLER(midyunit_cmos_r);

WRITE16_HANDLER(midyunit_cmos_enable_w);
READ16_HANDLER(midyunit_protection_r);

READ16_HANDLER(midyunit_input_r);

DRIVER_INIT(narc);
DRIVER_INIT(trog);
DRIVER_INIT(smashtv);
DRIVER_INIT(hiimpact);
DRIVER_INIT(shimpact);
DRIVER_INIT(strkforc);
DRIVER_INIT(mkyunit);
DRIVER_INIT(mkyturbo);
DRIVER_INIT(mkrep);
DRIVER_INIT(mkyawdim);
DRIVER_INIT(term2);
DRIVER_INIT(term2la2);
DRIVER_INIT(term2la1);
DRIVER_INIT(totcarn);

MACHINE_RESET(midyunit);

WRITE16_HANDLER(midyunit_sound_w);

extern UINT8* midyunit_gfx_rom;
extern size_t midyunit_gfx_rom_size;

VIDEO_START(midyunit_4bit);
VIDEO_START(midyunit_6bit);
VIDEO_START(mkyawdim);
VIDEO_START(midzunit);

READ16_HANDLER(midyunit_gfxrom_r);

WRITE16_HANDLER(midyunit_vram_w);
READ16_HANDLER(midyunit_vram_r);

void midyunit_to_shiftreg(UINT32 address, UINT16* shiftreg);
void midyunit_from_shiftreg(UINT32 address, UINT16* shiftreg);

WRITE16_HANDLER(midyunit_control_w);
WRITE16_HANDLER(midyunit_paletteram_w);

READ16_HANDLER(midyunit_dma_r);
WRITE16_HANDLER(midyunit_dma_w);

void midyunit_display_addr_changed(UINT32 offs, int rowbytes, int scanline);
void midyunit_display_interrupt(int scanline);

WRITE16_HANDLER(midyunit_io_register_w);

VIDEO_EOF(midyunit);
VIDEO_UPDATE(midyunit);

void midyunit_machine_state_save_register(void);

