// license:BSD-3-Clause
// copyright-holders:Olivier Galibert,Andreas Naive

/*
 * Differences from MAME:
 * The Atomiswave cartridge and its G1 DMA registers use legacy C handlers.
 * ROM words and 64-bit DMA blocks are assembled explicitly in little-endian
 * order. Timing registers with no implemented behavior are unmapped.
 */

#include "driver.h"
#include "cpu/sh4/sh4.h"
#include "awboard.h"

struct sbox_set {
	UINT8 S0[32];
	UINT8 S1[16];
	UINT8 S2[16];
	UINT8 S3[8];
};

/*
We are using 8 bits keys with the following subfields' structure:
bits 0-3 is a index of 16-bits XOR (only 11 was used in known games)
bits 4-5 is a index to the sboxes table
bits 6-7 is a index to the permutation table

These subfields could be differing from the "real" ones in the following ways:
- Current keys equal to decrypted game code binary 8-bit sum (of each byte's swapped 4-bit nibbles)
- Every one of the index subfields could be suffering an arbitrary bitswap and XOR
- The 16-bits-XOR subfield could suffer an arbitrary XOR which could depend on the 4 index bits (that is: a different XOR per every index combination)
- Of course, the way in which we are mixing 3 subfields in one only key is arbitrary too.
*/

static const int permutation_table[4][16] =
{
	{ 14, 1, 11, 15, 7, 3, 8, 13, 0, 4, 2, 12, 6, 10, 5, 9 },
	{ 8, 10, 1, 3, 7, 4, 11, 2, 5, 15, 6, 0, 12, 13, 9, 14 },
	{ 4, 5, 9, 6, 1, 13, 7, 11, 10, 0, 14, 12, 8, 15, 2, 3 },
	{ 12, 7, 11, 2, 0, 5, 15, 6, 1, 8, 14, 4, 9, 13, 3, 10 }
};

static const struct sbox_set sboxes_table[4] =
{
	{
		{ 11, 8, 6, 25, 2, 7, 23, 28, 5, 10, 21, 20, 1, 26, 17, 19, 14, 27, 22, 30, 15, 4, 9, 24, 31, 3, 16, 12, 0, 18, 29, 13 },
		{ 13, 5, 9, 6, 4, 2, 11, 10, 12, 0, 8, 1, 3, 14, 15, 7 },
		{ 1, 13, 11, 3, 8, 7, 9, 10, 12, 15, 4, 14, 0, 5, 6, 2 },
		{ 3, 0, 5, 6, 2, 4, 1, 7 }
	},
	{
		{ 9, 15, 28, 7, 13, 24, 2, 23, 21, 1, 22, 16, 18, 8, 17, 31, 27, 6, 30, 12, 4, 20, 5, 19, 0, 25, 3, 29, 10, 14, 11, 26 },
		{ 5, 2, 13, 11, 8, 6, 12, 1, 4, 3, 0, 10, 14, 15, 7, 9 },
		{ 11, 6, 10, 0, 12, 1, 8, 14, 2, 9, 13, 3, 7, 4, 15, 5 },
		{ 1, 5, 6, 2, 4, 7, 3, 0 }
	},
	{
		{ 17, 25, 29, 27, 5, 11, 10, 21, 2, 8, 13, 0, 30, 3, 14, 16, 22, 1, 7, 15, 31, 18, 4, 20, 9, 19, 26, 24, 23, 28, 12, 6 },
		{ 15, 3, 2, 11, 7, 14, 6, 12, 1, 13, 0, 8, 9, 4, 10, 5 },
		{ 6, 12, 5, 7, 4, 8, 2, 3, 1, 14, 13, 11, 9, 10, 0, 15 },
		{ 5, 1, 0, 3, 4, 6, 2, 7 }
	},
	{
		{ 7, 21, 9, 20, 10, 28, 31, 11, 16, 15, 14, 30, 27, 23, 5, 25, 0, 22, 24, 2, 6, 17, 3, 18, 4, 12, 13, 19, 26, 1, 29, 8 },
		{ 10, 6, 5, 1, 13, 0, 9, 2, 15, 14, 7, 11, 8, 3, 12, 4 },
		{ 8, 6, 15, 13, 2, 7, 1, 3, 11, 0, 14, 10, 4, 5, 12, 9 },
		{ 6, 5, 4, 1, 0, 2, 3, 7 }
	}
};

static const int xor_table[16] = // -1 = unknown/unused
{
	0x0000, -1, 0x97CF, 0x4BE3, 0x2255, 0x8DD6, -1, 0xC6A2, 0xA1E8, 0xB3BF, 0x3B1A, 0x547A, -1, 0x935F, -1, -1
};

static UINT16 decrypt_word(UINT16 cipherText, UINT32 address, const UINT8 key)
{
	UINT8 b0, b1, b2, b3;
	UINT16 aux;
	const int* pbox = permutation_table[key >> 6];
	const struct sbox_set* ss = &sboxes_table[(key >> 4) & 3];

	aux = BITSWAP16(cipherText,
			pbox[15], pbox[14], pbox[13], pbox[12], pbox[11], pbox[10], pbox[9], pbox[8],
			pbox[7], pbox[6], pbox[5], pbox[4], pbox[3], pbox[2], pbox[1], pbox[0]);
	aux = aux ^ BITSWAP16(address, 13, 5, 2, 14, 10, 9, 4, 15, 11, 6, 1, 12, 8, 7, 3, 0);

	b0 = aux & 0x1f;
	b1 = (aux >> 5) & 0xf;
	b2 = (aux >> 9) & 0xf;
	b3 = aux >> 13;

	b0 = ss->S0[b0];
	b1 = ss->S1[b1];
	b2 = ss->S2[b2];
	b3 = ss->S3[b3];

	return ((b3 << 13) | (b2 << 9) | (b1 << 5) | b0) ^ xor_table[key & 0xf];
}

static struct aw_cart {
	const UINT8* rom;
	UINT32 size;
	UINT8 key;
	void (*irq)(void);
	mame_timer* timer;
	UINT32 mpr_offset;
	UINT32 epr_offset;
	UINT16 mpr_record_index;
	UINT16 mpr_first_file_index;
	UINT32 mpr_file_offset;
	UINT32 dma_offset;
	unsigned mpr_bank;
	UINT32 gdstar;
	UINT32 gdlen;
	UINT32 gddir;
	UINT32 gden;
	UINT32 gdst;
} cart;

static UINT16 raw_word(UINT32 word)
{
	if (word >= cart.size / 2)
		return 0;
	return cart.rom[word * 2] | (cart.rom[word * 2 + 1] << 8);
}

static UINT16 cart_word(UINT32 word)
{
	if (word >= cart.size / 2)
		return 0;
	return decrypt_word(raw_word(word), word, cart.key);
}

static void aw_g1_done(int param)
{
	if (cart.gdst) {
		cart.gdst = 0;
		cart.irq();
	}
}

void aw_board_init(const UINT8* rom, UINT32 size, UINT8 key, void (*irq)(void))
{
	cart.rom = rom;
	cart.size = size;
	cart.key = key;
	cart.irq = irq;
	cart.timer = timer_alloc(aw_g1_done);
	cart.mpr_offset = cart_word(0x58 / 2) | ((UINT32)cart_word(0x5a / 2) << 16);
}

void aw_board_reset(void)
{
	cart.epr_offset = 0;
	cart.mpr_record_index = 0;
	cart.mpr_first_file_index = 0;
	cart.mpr_file_offset = 0;
	cart.dma_offset = 0;
	cart.mpr_bank = 0;
	cart.gdstar = cart.gdlen = cart.gddir = cart.gden = cart.gdst = 0;
	timer_adjust(cart.timer, TIME_NEVER, 0, TIME_NEVER);
}

static void select_epr(void)
{
	cart.dma_offset = cart.epr_offset * 2;
	if (cart.dma_offset >= cart.mpr_offset)
		cart.dma_offset += cart.mpr_bank * 0x8000000;
}

static void select_record(void)
{
	cart.dma_offset = cart.mpr_offset + cart.mpr_record_index * 0x40 + cart.mpr_bank * 0x8000000;
}

static void select_file(void)
{
	UINT32 word = (cart.mpr_bank * 0x8000000 + cart.mpr_offset + cart.mpr_first_file_index * 0x40 + 8) / 2;
	UINT32 file = cart_word(word) | ((UINT32)cart_word(word + 1) << 16);
	cart.dma_offset = (cart.mpr_offset + file + cart.mpr_file_offset * 2) & 0x7ffffff;
	if (cart.dma_offset >= cart.mpr_offset)
		cart.dma_offset += cart.mpr_bank * 0x8000000;
}

READ64_HANDLER(aw_board_r)
{
	if (offset == 0x80 / 8 && (UINT16)mem_mask != 0xffff) {
		UINT32 word = cart.epr_offset & 0x3ffffff;
		if (word >= cart.mpr_offset / 2)
			word += cart.mpr_bank * 0x4000000;
		return raw_word(word);
	}
	return 0;
}

WRITE64_HANDLER(aw_board_w)
{
	UINT16 low = data;
	UINT16 high = data >> 32;
	UINT16 low_mask = mem_mask;
	UINT16 high_mask = mem_mask >> 32;

	/* G1 exposes one 16-bit register in each 32-bit lane of the SH-4 bus. */
	switch (offset * 8) {
	case 0x00 :
		if (low_mask != 0xffff)
			cart.epr_offset = (cart.epr_offset & (0xffff0000 | low_mask)) | (low & ~low_mask);
		if (high_mask != 0xffff)
			cart.epr_offset = (cart.epr_offset & (0xffff | ((UINT32)high_mask << 16))) | ((UINT32)(high & ~high_mask) << 16);
		select_epr();
		break;
	case 0x08 :
		if (high_mask != 0xffff) {
			cart.mpr_record_index = (cart.mpr_record_index & high_mask) | (high & ~high_mask);
			select_record();
		}
		break;
	case 0x10 :
		if (low_mask != 0xffff) {
			cart.mpr_first_file_index = (cart.mpr_first_file_index & low_mask) | (low & ~low_mask);
			select_file();
		}
		if (high_mask != 0xffff) {
			cart.mpr_file_offset = (cart.mpr_file_offset & (0xffff0000 | high_mask)) | (high & ~high_mask);
			select_file();
		}
		break;
	case 0x18 :
		if (low_mask != 0xffff) {
			cart.mpr_file_offset = (cart.mpr_file_offset & (0xffff | ((UINT32)low_mask << 16))) | ((UINT32)(low & ~low_mask) << 16);
			select_file();
		}
		break;
	case 0x80 :
		if (low_mask != 0xffff && cart.epr_offset == 0x7fffff)
			cart.mpr_bank = ((cart.mpr_bank & low_mask) | (low & ~low_mask)) & 3;
		break;
	}
}

static void aw_g1_transfer(void)
{
	UINT32 remaining = ((cart.gdlen & ~1U) + 31) & ~31U;
	UINT32 address = cart.gdstar & 0x1fffffff;

	/* The cartridge feeds decrypted 32-byte blocks to the SH-4 DMA path. */
	while (remaining) {
		struct sh4_ddt_dma ddt = { 0 };
		UINT64 block[4];
		int i;
		for (i = 0; i < 4; i++) {
			UINT32 word = cart.dma_offset / 2 + i * 4;
			block[i] = (UINT64)cart_word(word) | ((UINT64)cart_word(word + 1) << 16)
				| ((UINT64)cart_word(word + 2) << 32) | ((UINT64)cart_word(word + 3) << 48);
		}
		ddt.destination = address;
		ddt.buffer = block;
		ddt.length = 1;
		ddt.size = 32;
		ddt.direction = 1;
		ddt.mode = -1;
		sh4_dma_ddt(0, &ddt);
		cart.dma_offset += 32;
		address += 32;
		remaining -= 32;
	}

	/* Completion remains asynchronous even though the data is copied at start. */
	timer_adjust(cart.timer, TIME_IN_NSEC((double)cart.gdlen * 50), 0, TIME_NEVER);
}

static UINT32 aw_g1_read(unsigned address)
{
	switch (address) {
	case 0x04 : return cart.gdstar;
	case 0x08 : return cart.gdlen;
	case 0x0c : return cart.gddir;
	case 0x14 : return cart.gden;
	case 0x18 : return cart.gdst;
	}
	return 0;
}

static void aw_g1_write(unsigned address, UINT32 data, UINT32 mem_mask)
{
	UINT32 old;
	switch (address) {
	case 0x04 :
		COMBINE_DATA(&cart.gdstar);
		break;
	case 0x08 :
		COMBINE_DATA(&cart.gdlen);
		break;
	case 0x0c :
		COMBINE_DATA(&cart.gddir);
		cart.gddir &= 1;
		break;
	case 0x14 :
		COMBINE_DATA(&cart.gden);
		cart.gden &= 1;
		break;
	case 0x18 :
		old = cart.gdst;
		COMBINE_DATA(&cart.gdst);
		cart.gdst &= 1;
		if (!old && cart.gdst && cart.gden)
			aw_g1_transfer();
		break;
	}
}

READ64_HANDLER(aw_g1_r)
{
	UINT64 value = 0;
	if ((UINT32)mem_mask != 0xffffffff)
		value = aw_g1_read(offset * 8);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		value |= (UINT64)aw_g1_read(offset * 8 + 4) << 32;
	return value;
}

WRITE64_HANDLER(aw_g1_w)
{
	if ((UINT32)mem_mask != 0xffffffff)
		aw_g1_write(offset * 8, (UINT32)data, (UINT32)mem_mask);
	if ((UINT32)(mem_mask >> 32) != 0xffffffff)
		aw_g1_write(offset * 8 + 4, data >> 32, mem_mask >> 32);
}

