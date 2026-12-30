// license:BSD-3-Clause
// copyright-holders:Curt Coder
extern void DS1302_RST(UINT8 val);
extern void DS1302_DAT(UINT8 val);
extern void DS1302_CLK(UINT8 val);
extern UINT8 DS1302_RD(void);

void ds1302_state_save_register(void);

