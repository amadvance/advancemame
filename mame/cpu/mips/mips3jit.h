// license:BSD-3-Clause
// copyright-holders:Aaron Giles, Andrea Mazzoleni
/***************************************************************************

    mips3jit.h

    Host support of the MIPS3 recompiler: the bundled sljit, configured
    and built once for all the recompilers.

***************************************************************************/

/*
    Differences from MAME:

    Not in MAME, which doesn't use sljit.
*/

#ifndef MIPS3JIT_H
#define MIPS3JIT_H

#include "sljit_mame.h"

#define MIPS3_JIT_SUPPORTED		SLJIT_MAME_SUPPORTED

#endif /* MIPS3JIT_H */
