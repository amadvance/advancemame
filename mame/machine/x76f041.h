// license:BSD-3-Clause
// copyright-holders:smf
/*
 * Secure SerialFlash
 */

#if !defined(X76F041_H)
#define X76F041_H (1)

#define X76F041_MAXCHIP (1)

#define X76F041_SIZE (0x224)

extern void x76f041_init(int chip, UINT8* data);
extern void x76f041_reset(int chip);
extern void x76f041_cs_write(int chip, int cs);
extern void x76f041_rst_write(int chip, int rst);
extern void x76f041_scl_write(int chip, int scl);
extern void x76f041_sda_write(int chip, int sda);
extern int x76f041_sda_read(int chip);
extern void x76f041_nvram(int chip, nvram_file* file, const char* tag, int read_or_write);

#endif

