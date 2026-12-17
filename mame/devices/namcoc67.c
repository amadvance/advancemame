// license:BSD-3-Clause
// copyright-holders:David Haywood

#include "driver.h"

/* Standalone ROM inventory for archive dependencies and XML consumers. */
ROM_START(namcoc67)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD16_WORD("c67.bin", 0, 0x2000, CRC(6bd8988e) SHA1(c9ec18d5f88d53976b94444eedc64d5568155958))
ROM_END

DEVICE(199 ? , namcoc67, "Namco", "Namco C67 (TMS320C25)")

