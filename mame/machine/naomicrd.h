// license:GPL-2.0+
// copyright-holders:flyinghead, Andrea Mazzoleni
#ifndef NAOMICRD_H
#define NAOMICRD_H

/* IC card readers of the two players on the maple ports 1 and 2, the cards are inserted with the port CARD */
unsigned naomi_card1_maple(const UINT32* request, unsigned words, UINT32* reply);
unsigned naomi_card2_maple(const UINT32* request, unsigned words, UINT32* reply);

void naomi_ic_card_init(int used);
void naomi_ic_card_reset(void);
void nvram_handler_naomi_ic_card(nvram_file* file, int read_or_write);

#endif

