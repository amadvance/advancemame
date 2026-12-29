// license:BSD-3-Clause
// copyright-holders:smf, Andrea Mazzoleni
/*
 * Secure SerialFlash
 */

#if !defined(X76F100_H)
#define X76F100_H (1)

/* response to reset, write password, read password, data */
#define X76F100_SIZE (4 + 8 + 8 + 112)

extern void x76f100_init(const UINT8* data);
extern void x76f100_reset(void);
extern void x76f100_cs_write(int cs);
extern void x76f100_rst_write(int rst);
extern void x76f100_scl_write(int scl);
extern void x76f100_sda_write(int sda);
extern int x76f100_sda_read(void);
extern void x76f100_nvram(nvram_file* file, const char* tag, int read_or_write);

#endif

