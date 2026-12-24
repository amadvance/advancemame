// license:BSD-3-Clause
// copyright-holders:Andrea Mazzoleni
#ifndef S93C46_H
#define S93C46_H

/* 93C46 serial EEPROM of 1024 bits, for the boards with more than one of them */
struct s93c46 {
	UINT8 data[128];
	int cs, clk, di, org; /* pins, org is 1 for the 16 bits cells */
	int dout;
	int writable;
	int state;
	UINT32 shift; /* bits received or to send */
	int count;
	unsigned address;
};

/* the default content is erased if not set */
void s93c46_init(struct s93c46* chip, const char* name, const UINT8* data);
void s93c46_reset(struct s93c46* chip);
void s93c46_write(struct s93c46* chip, int cs, int clk, int di, int org);
int s93c46_read(const struct s93c46* chip);

#endif

