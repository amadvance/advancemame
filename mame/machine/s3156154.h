// license:BSD-3-Clause
// copyright-holders:Samuele Zannoli, Andrea Mazzoleni
#ifndef S3156154_H
#define S3156154_H

/* Sega 315-6154 PCI bridge and bus controller of the SH-4 */

#define S3156154_MAX 2

struct s3156154_interface {
	UINT32 id; /* 0 for the main bridge, else a slave one */
	/* the bus, with the active low masks of the 32 bits accesses */
	UINT32 (*read)(UINT32 address, UINT32 mem_mask);
	void (*write)(UINT32 address, UINT32 data, UINT32 mem_mask);
	/* the PCI configuration space */
	UINT32 (*config_read)(UINT32 address, UINT32 mem_mask);
	void (*config_write)(UINT32 address, UINT32 data, UINT32 mem_mask);
	/* copies up to the given number of words with a faster way, returns the ones copied */
	UINT32 (*copy)(UINT32 source, UINT32 destination, UINT32 words);
	void (*irq)(int state);
	/* the page of an aperture changed, optional */
	void (*page_changed)(void);
};

void s3156154_init(int which, const struct s3156154_interface* intf);
void s3156154_reset(int which);

/* the bus address of an aperture page, 0 to 11, 0xffffffff if it opens on the configuration space */
UINT32 s3156154_page(int which, unsigned page);

READ64_HANDLER(s3156154_0_regs_r);
WRITE64_HANDLER(s3156154_0_regs_w);
READ64_HANDLER(s3156154_0_aperture0_r);
WRITE64_HANDLER(s3156154_0_aperture0_w);
READ64_HANDLER(s3156154_0_aperture1_r);
WRITE64_HANDLER(s3156154_0_aperture1_w);
READ64_HANDLER(s3156154_0_aperture2_r);
WRITE64_HANDLER(s3156154_0_aperture2_w);
READ64_HANDLER(s3156154_1_regs_r);
WRITE64_HANDLER(s3156154_1_regs_w);
READ64_HANDLER(s3156154_1_aperture0_r);
WRITE64_HANDLER(s3156154_1_aperture0_w);
READ64_HANDLER(s3156154_1_aperture1_r);
WRITE64_HANDLER(s3156154_1_aperture1_w);
READ64_HANDLER(s3156154_1_aperture2_r);
WRITE64_HANDLER(s3156154_1_aperture2_w);

#endif

