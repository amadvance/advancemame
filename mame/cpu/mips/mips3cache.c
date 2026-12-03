// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/* Primary data cache. */

/*
    Differences from MAME:

    Only VR5500 lines explicitly allocated by Create Dirty Exclusive are
    stored. While these lines exist, memory instructions leave compiled
    blocks so accesses use the cache-aware interpreter memory functions.
*/

static int vr5500_cache_find(offs_t address, offs_t physical)
{
	unsigned first, way;
	int hit = -1;
	if (address >= 0xa0000000 && address < 0xc0000000)
		return -1;
	first = ((address >> 5) & 511) * 2;
	for (way = 0; way < 2; ++way)
		if (mips3.cache_state[first + way] && mips3.cache_tag[first + way] == (physical & ~31U))
			hit = first + way;
	if (hit < 0)
		return -1;
	if (address >= 0x80000000 && address < 0xa0000000)
		return (mips3.cpr[0][COP0_Config] & 7) == 2 ? -1 : hit;
	for (unsigned n = 0; n < 48; ++n)
	{
		UINT32 mask = mips3.tlb[n].page_mask | 0x1fff;
		UINT64 *lo = mips3.tlb[n].entry_lo;
		if ((address & ~mask) == ((UINT32)mips3.tlb[n].entry_hi & ~mask)
			&& ((lo[0] & lo[1] & 1) || (mips3.tlb[n].entry_hi & 255) == (mips3.cpr[0][COP0_EntryHi] & 255)))
			return ((lo[(address & ((mask + 1) >> 1)) != 0] >> 3) & 7) == 2 ? -1 : hit;
	}
	return -1;
}

static int vr5500_cache_read(offs_t address, offs_t physical, unsigned size, UINT64 *data)
{
	int line = vr5500_cache_find(address, physical);
	unsigned offset = physical & 31;
	if (line < 0 || offset + size > 32)
		return 0;
	*data = 0;
	for (unsigned n = 0; n < size; ++n)
		*data |= (UINT64)mips3.cache_data[line][offset + n] << (8 * n);
	mips3.cache_lru[line / 2] = (line + 1) & 1;
	return 1;
}

static int vr5500_cache_write(offs_t address, offs_t physical, unsigned size, UINT64 data)
{
	int line = vr5500_cache_find(address, physical);
	unsigned offset = physical & 31;
	if (line < 0 || offset + size > 32)
		return 0;
	for (unsigned n = 0; n < size; ++n)
		mips3.cache_data[line][offset + n] = data >> (8 * n);
	mips3.cache_state[line] = 2;
	mips3.cache_lru[line / 2] = (line + 1) & 1;
	return 1;
}

static void vr5500_cache_writeback(unsigned line)
{
	if (mips3.cache_state[line] == 2)
	{
		UINT32 tag = mips3.cache_tag[line];
		for (unsigned n = 0; n < 32; ++n)
			(*mips3.memory.writebyte)(tag + n, mips3.cache_data[line][n]);
		mips3.cache_state[line] = 1;
		mips3_ram_written(tag, 32);
	}
}

static void vr5500_cache_op(UINT32 op)
{
	UINT32 address, physical, tlb;
	unsigned set, indexed, operation = RTREG, before = mips3.cache_valid;
	int hit;
	if (mips3.cpr[0][COP0_PRId] != 0x5500 || (operation & 3) != 1)
		return;
	address = RSVAL32 + SIMMVAL;
	tlb = mips3.tlb_table[address >> 12];
	if (tlb == 0xffffffff)
	{
		generate_tlb_exception(EXCEPTION_TLBLOAD, address);
		return;
	}
	physical = (tlb & ~0xfff) | (address & 0xfff);
	set = (address >> 5) & 511;
	indexed = set * 2 + (address & 1);
	hit = vr5500_cache_find(address, physical);
	switch (operation)
	{
		case 0x01:
			vr5500_cache_writeback(indexed);
			if (mips3.cache_state[indexed]) --mips3.cache_valid;
			mips3.cache_state[indexed] = 0;
			break;
		case 0x09:
			if (!(mips3.cpr[0][28] & 0xc0))
			{
				if (mips3.cache_state[indexed]) --mips3.cache_valid;
				mips3.cache_state[indexed] = 0;
				mips3.cache_lru[set] = (mips3.cpr[0][28] >> 4) & 1;
			}
			break;
		case 0x0d:
		{
			unsigned line = hit >= 0 ? hit : set * 2 + mips3.cache_lru[set];
			if (hit < 0) vr5500_cache_writeback(line);
			if (!mips3.cache_state[line]) ++mips3.cache_valid;
			mips3.cache_tag[line] = physical & ~31U;
			mips3.cache_state[line] = 2;
			mips3.cache_lru[set] = (line + 1) & 1;
			break;
		}
		case 0x11: case 0x15: case 0x19:
			if (hit >= 0)
			{
				if (operation != 0x11) vr5500_cache_writeback(hit);
				if (operation != 0x19)
				{
					mips3.cache_state[hit] = 0;
					--mips3.cache_valid;
				}
			}
			break;
	}
	/* old blocks must not bypass newly allocated cache lines; normal RAM
	   accesses can be compiled again when the last explicit line is gone */
	if ((!before) != (!mips3.cache_valid)) jit_flush();
}
