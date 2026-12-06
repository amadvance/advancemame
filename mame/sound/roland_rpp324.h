// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/*
 * Roland RPP-324 host interface.
 */

/*
 * Differences from MAME:
 *
 * Host accesses use C memory handlers and the CUSTOM sound configuration.
 */

#ifndef ROLAND_RPP324_H
#define ROLAND_RPP324_H
#include "sound/custom.h"
extern struct CustomSound_interface roland_rpp324_interface;
READ16_HANDLER(roland_rpp324_host_r);
WRITE16_HANDLER(roland_rpp324_host_w);
READ16_HANDLER(roland_rpp324_status_r);
READ16_HANDLER(roland_rpp324_control_r);
WRITE16_HANDLER(roland_rpp324_control_w);
#endif

