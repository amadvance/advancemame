// license:BSD-3-Clause
// copyright-holders:Ted Green, R. Belmont
#ifndef ITEAGLE_H
#define ITEAGLE_H

#include "driver.h"
#include "sound/custom.h"

extern const struct CustomSound_interface iteagle_es1373_interface;

READ32_HANDLER( iteagle_es1373_r );
WRITE32_HANDLER( iteagle_es1373_w );
void iteagle_es1373_bus_master(int enable);
UINT32 iteagle_pci_dma_r(offs_t address);
void iteagle_pci_dma_w(offs_t address, UINT32 data);

#endif
