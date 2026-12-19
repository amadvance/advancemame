// license:BSD-3-Clause
// copyright-holders:Morten Shearman Kirkegaard, Samuel Neves, Peter Wilhelmsen, Andrea Bogazzi
/*
 * Atari XGA encryption FPGAs
 */

#ifndef __MACHINE_ATARIXGA__
#define __MACHINE_ATARIXGA__

#include "driver.h"

/* 136094-0072 (Moto Frenzy) */
void atari_136094_0072_init(void);
READ32_HANDLER(atari_136094_0072_r);
WRITE32_HANDLER(atari_136094_0072_w);

/* 136095-0072 (Space Lords, Road Riot's Revenge) */
void atari_136095_0072_init(UINT16 poly_high);
READ32_HANDLER(atari_136095_0072_r);
WRITE32_HANDLER(atari_136095_0072_w);
READ32_HANDLER(atari_136095_0072_polylsb_r);
WRITE32_HANDLER(atari_136095_0072_polylsb_w);

void atarixga_reset(void);

#endif

