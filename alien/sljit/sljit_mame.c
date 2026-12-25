/***************************************************************************

    sljit_mame.c

    Builds the bundled sljit once for the recompilers in this core, on
    the hosts they support (see sljit_mame.h); empty elsewhere.

***************************************************************************/

/* the core builds with _XOPEN_SOURCE=500, which on macOS hides MAP_ANON and
   MAP_JIT (sljit's executable memory allocator needs them): ask for the
   Darwin extensions too, before any system header */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif

#include "sljit_mame.h"

#if SLJIT_MAME_SUPPORTED
/* chunks of 1 MB instead of 64 KB: the SH-4 recompiler never frees its
   blocks, so its code only grows by many MB, and larger chunks need fewer
   mmap calls and leave fewer unused chunk tails in the free list scanned by
   the allocations. The pages not yet written take no physical memory */
#define CHUNK_SIZE (sljit_uw)0x100000
#include "sljitLir.c"
#include "sljit_mame_simd.c"

sljit_uw sljit_mame_code_size(void)
{
	return sljit_allocated_size;
}
#else
/* ISO C forbids an empty translation unit */
typedef int sljit_mame_unused;
#endif
