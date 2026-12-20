// license:BSD-3-Clause
// copyright-holders:Jonathan Gevaryahu, David Haywood

#include "driver.h"

/* Standalone ROM inventory for archive dependencies and XML consumers. */
ROM_START(cchip)
	ROM_REGION(0x10000, REGION_CPU1, 0)
	ROM_LOAD("cchip_upd78c11.bin", 0x0000, 0x1000, CRC(43021521) SHA1(73bc4b46cd2d6805ec926f39f22af00e38a3f822))
ROM_END

DEVICE(1987, cchip, "Taito", "Taito TC0030CMD (C-Chip)")

