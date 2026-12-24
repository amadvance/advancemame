// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, Andreas Naive, Andrea Mazzoleni

/*
 * Naomi ROM board info from ElSemi:
 *
 * NAOMI_ROM_OFFSETH = 0x5f7000,
 * NAOMI_ROM_OFFSETL = 0x5f7004,
 * NAOMI_ROM_DATA = 0x5f7008,
 * NAOMI_DMA_OFFSETH = 0x5f700C,
 * NAOMI_DMA_OFFSETL = 0x5f7010,
 * NAOMI_DMA_COUNT = 0x5f7014,
 * NAOMI_COMM_OFFSET = 0x5F7050,
 * NAOMI_COMM_DATA = 0x5F7054,
 * NAOMI_BOARDID_WRITE = 0x5F7078,
 * NAOMI_BOARDID_READ = 0x5F707C,
 * each port is 16 bit wide, to access the rom in PIO mode, just set an offset in ROM_OFFSETH/L and read from ROM_DATA, each access reads 2 bytes and increases the offset by 2.
 *
 * the BOARDID regs access the password protected eeprom in the game board. the main board eeprom is read through port 0x1F800030
 *
 * To access the board using DMA, use the DMA_OFFSETL/H. DMA_COUNT is in units of 0x20 bytes. Then trigger a GDROM DMA request.
 *
 * Cartridge protection info from Deunan Knute:
 *
 * NAOMI cart can hold up to 512MB of data, so the highest bits are used for other, dark and scary purposes.
 * I call those bits "mode selector".
 *
 * First it's important to note that DMA and PIO seem to have separate address counters, as well as separate mode selector registers.
 *
 * * bit 31 (mode bit 3) is auto-advance bit
 * When set to one the address will be automatically incremented when data is read, so you need only set it once and can just keep polling
 * the PIO port. When zero it will stay on current address.
 *
 * * bit 30 (mode bit 2)
 * DMA_OFFSET: 0 = enable DMA (all cart types)
 * ROM_OFFSET:
 *   "M2" type carts: 1 = select decryption/decompression device registers or its RAM space
 *   "M4" type carts: 1 = enable data decryption, for both PIO and DMA.
 *
 * * bit 29 (mode bit 1)
 * "M2" type carts: ROM_OFFSET - ROM size/mapping select, 0 - 4MB ROM-mode, 1 - 8MB ROM mode. for both PIO and DMA
 * "M1" type carts: DMA_OFFSET 0 = enable decryptyon/decompression during DMA transfer, ROM_OFFSET - ROM size/mapping select similar to M2 cart type
 * "M4" type carts: ROM_OFFSET bit 29 when read return 1 if security PIC present
 *
 * * bit 28 (mode bit 0)
 * "M2" type carts: ROM_OFFSET - master/slave ROM board select
 *
 * Decoder for M4-type NAOMI cart encryption
 * In hardware, the decryption is managed by the XC3S50 Xilinx Spartan FPGA (IC2)
 * and the annexed PIC16C621A PIC MCU (IC3).
 * The decryption algorithm itself implements a stream cipher built on top of a 16-bits block cipher.
 * The underlying block-cipher is a SP-network of 2 rounds (both identical in structure). In every
 * round, the substitution phase is done using 4 fixed 4-to-4 sboxes acting on every nibble. The permutation
 * phase is indeed a nibble-based linear combination.
 * With that block cipher, a stream cipher is constructed by feeding the output result of the 1st round
 * of a certain 16-bits block as a whitening value for the next block. The cart dependent data used by
 * the algorithm is a 32-bits key stored in the PIC16C621A. The hardware auto-reset the feed value
 * to the cart-based IV every 16 blocks (32 bytes); that reset is not address-based, but index-based.
 */

/*
 * Differences from MAME:
 * The ROM, M1, M2 and M4 boards are a single C module selected by a type,
 * with the key and id given by the driver instead of ROM parameters. The
 * decompressed and decrypted streams are consumed from a read position and
 * compacted only when exhausted, instead of moving the buffer at every
 * read. Reads past the end of the ROM return 0xff, as in Flycast, except
 * the M4 DMA, which reads 0 (MAME reads 0 also by the M4 PIO). The
 * cartridge serial EEPROM is the single X76F100 of x76f100.c. The header
 * of the cartridge is read for the driver as in Flycast, in plain text or
 * decrypted for the M4 boards, after the first 8 MB for the Namco M2
 * cartridges. The DIMM board of the GD-ROM games is a board type with the
 * decrypted program of naomigd.c, mirrored in its memory as in MAME. The
 * System SP board is a M4 board type which reaches the other devices of
 * segasp.c over the ROM space, because MAME uses the plain M4 board. The
 * decompression of the M1 boards is available alone, for the ROM board of
 * NASCAR Arcade on the Sega Hikaru.
 */

#include "driver.h"
#include "machine/naomibd.h"
#include "machine/naomig1.h"
#include "machine/naomigd.h"
#include "machine/sega315_5881.h"
#include "machine/segasp.h"
#include "machine/x76f100.h"

#define STREAM_SIZE 32768
#define M2_RAM_SIZE 65536

static struct naomi_board_config bd;
static UINT8* bd_rom;
static UINT32 bd_size;
static UINT32 rom_offset;
static UINT32 dma_offset;
static UINT32 dma_count;
static int pio_ready;
static int dma_ready;
static UINT32 rom_cur_address;

/* M1 and M4 decoded stream */
static UINT8 stream[STREAM_SIZE];
static UINT32 stream_pos;
static UINT32 stream_size;
static int encryption;

/* M1 */
static UINT32 m1_key;
static UINT8 dict[111];
static UINT8 hist[2];
static unsigned hist_count;
static UINT64 avail_val;
static int avail_bits;
static int stream_ended;

/* M2 */
static UINT8 m2_ram[M2_RAM_SIZE];
static UINT8 m2_decrypt[2];

/* M4 */
static UINT16 subkey1, subkey2;
static UINT16* one_round;
static UINT16 iv;
static UINT8 counter;
static int cfi_mode;

static const UINT8 ff_fill[32] = {
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
	0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff
};

static const UINT8 k_sboxes[4][16] = {
	{ 9, 8, 2, 11, 1, 14, 5, 15, 12, 6, 0, 3, 7, 13, 10, 4 },
	{ 2, 10, 0, 15, 14, 1, 11, 3, 7, 12, 13, 8, 4, 9, 5, 6 },
	{ 4, 11, 3, 8, 7, 2, 15, 13, 1, 5, 14, 9, 6, 12, 0, 10 },
	{ 1, 13, 8, 2, 0, 5, 6, 14, 4, 11, 15, 10, 12, 3, 7, 9 }
};

/* from S29GL512N datasheet */
static const UINT8 cfidata[] = {
	0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x51, 0x00, 0x52, 0x00, 0x59, 0x00, 0x02, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x27, 0x00, 0x36, 0x00, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00,
	0x07, 0x00, 0x0a, 0x00, 0x00, 0x00, 0x01, 0x00, 0x05, 0x00, 0x04, 0x00, 0x00, 0x00, 0x1a, 0x00, 0x02, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0xff, 0x00, 0x01, 0x00, 0x00, 0x00,
	0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
	0x50, 0x00, 0x52, 0x00, 0x49, 0x00, 0x31, 0x00, 0x33, 0x00, 0x10, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0xb5, 0x00, 0xc5, 0x00, 0x04, 0x00,
	0x01, 0x00
};

static UINT32 m1_get_decrypted_32b(void)
{
	UINT8 a, b, c, d;

	if (rom_cur_address + 4 > bd_size) {
		rom_cur_address += 4;
		return 0xffffffff;
	}

	a = bd_rom[rom_cur_address];
	b = bd_rom[rom_cur_address + 1];
	c = bd_rom[rom_cur_address + 2];
	d = bd_rom[rom_cur_address + 3];
	rom_cur_address += 4;

	return m1_key ^ (((b ^ d) << 24) | ((a ^ c) << 16) | (b << 8) | a);
}

INLINE UINT32 m1_lookb(int bits)
{
	if (bits > avail_bits) {
		avail_val = (avail_val << 32) | m1_get_decrypted_32b();
		avail_bits += 32;
	}
	return (avail_val >> (avail_bits - bits)) & ((1 << bits) - 1);
}

INLINE void m1_skipb(int bits)
{
	avail_bits -= bits;
}

INLINE UINT32 m1_getb(int bits)
{
	UINT32 res = m1_lookb(bits);
	m1_skipb(bits);
	return res;
}

/**
 * The delta mode subtracts from the byte written two positions before.
 */
static void m1_wb(UINT8 byte)
{
	if ((dict[0] & 64) && hist_count >= 2)
		byte = hist[0] - byte;
	hist[0] = hist[1];
	hist[1] = byte;
	hist_count++;
	stream[stream_size++] = byte;
}

static void m1_fill(void)
{
	while (stream_size < STREAM_SIZE && !stream_ended) {
		int addr;
		switch (m1_lookb(3)) {
		/* 00+2 - 0000+esc */
		case 0 : case 1 :
			m1_skipb(2);
			addr = m1_getb(2);
			if (addr)
				m1_wb(dict[addr]);
			else
				m1_wb(m1_getb(8));
			break;

		/* 010+2 */
		case 2 :
			m1_skipb(3);
			m1_wb(dict[m1_getb(2) + 4]);
			break;

		/* 011+3 */
		case 3 :
			m1_skipb(3);
			m1_wb(dict[m1_getb(3) + 8]);
			break;

		/* 10+5 */
		case 4 : case 5 :
			m1_skipb(2);
			m1_wb(dict[m1_getb(5) + 16]);
			break;

		/* 11+6 */
		case 6 : case 7 :
			m1_skipb(2);
			addr = m1_getb(6) + 48;
			if (addr == 111)
				stream_ended = 1;
			else
				m1_wb(dict[addr]);
			break;
		}
	}

	while (stream_size < STREAM_SIZE)
		stream[stream_size++] = 0;
}

static void m1_reset_stream(void)
{
	int i;
	avail_val = 0;
	avail_bits = 0;
	stream_ended = 0;
	hist_count = 0;
	stream_pos = stream_size = 0;
	for (i = 0; i < ARRAY_LENGTH(dict); i++)
		dict[i] = m1_getb(8);
}

static void m1_state_register(void)
{
	state_save_register_global(rom_cur_address);
	state_save_register_global_array(stream);
	state_save_register_global(stream_pos);
	state_save_register_global(stream_size);
	state_save_register_global_array(dict);
	state_save_register_global_array(hist);
	state_save_register_global(hist_count);
	state_save_register_global(avail_val);
	state_save_register_global(avail_bits);
	state_save_register_global(stream_ended);
}

void naomi_m1_init(UINT32 key, UINT8* rom, UINT32 size)
{
	bd_rom = rom;
	bd_size = size;
	m1_key = FLIPENDIAN_INT32(key);
	m1_state_register();
}

void naomi_m1_start(void)
{
	rom_cur_address = 0;
	m1_reset_stream();
	m1_fill();
}

UINT8 naomi_m1_read(void)
{
	if (stream_pos >= stream_size) {
		stream_pos = stream_size = 0;
		m1_fill();
	}
	return stream[stream_pos++];
}

static void m4_init(void)
{
	int round_input;

	one_round = auto_malloc(0x10000 * sizeof(UINT16));
	for (round_input = 0; round_input < 0x10000; round_input++) {
		UINT8 input_nibble[4];
		UINT8 output_nibble[4];
		UINT8 aux_nibble;
		UINT16 result = 0;
		int nibble_idx, i;

		for (nibble_idx = 0; nibble_idx < 4; ++nibble_idx) {
			input_nibble[nibble_idx] = (round_input >> (nibble_idx * 4)) & 0xf;
			output_nibble[nibble_idx] = 0;
		}

		aux_nibble = input_nibble[3];
		for (nibble_idx = 0; nibble_idx < 4; ++nibble_idx) { /* 4 s-boxes per round */
			aux_nibble ^= k_sboxes[nibble_idx][input_nibble[nibble_idx]];
			for (i = 0; i < 4; ++i) /* diffusion of the bits */
				output_nibble[(nibble_idx - i) & 3] |= aux_nibble & (1 << i);
		}

		for (nibble_idx = 0; nibble_idx < 4; ++nibble_idx)
			result |= (output_nibble[nibble_idx] << (4 * nibble_idx));
		one_round[round_input] = result;
	}
}

INLINE UINT16 m4_decrypt_one_round(UINT16 word, UINT16 subkey)
{
	return one_round[word ^ subkey] ^ subkey;
}

/**
 * Decrypt the next word of the M4 stream
 */
UINT16 naomi_board_m4_decrypt(UINT16 enc)
{
	UINT16 dec = iv;

	iv = m4_decrypt_one_round(enc ^ iv, subkey1);
	dec ^= m4_decrypt_one_round(iv, subkey2);
	counter++;
	if (counter == 16) {
		counter = 0;
		iv = 0;
	}
	return dec;
}

static void m4_fill(void)
{
	while (stream_size < STREAM_SIZE) {
		UINT16 enc = 0xffff;
		UINT16 dec;
		if (rom_cur_address + 2 <= bd_size)
			enc = bd_rom[rom_cur_address] | (bd_rom[rom_cur_address + 1] << 8);
		dec = naomi_board_m4_decrypt(enc);
		stream[stream_size++] = dec;
		stream[stream_size++] = dec >> 8;
		rom_cur_address += 2;
	}
}

static void board_setup_address(UINT32 address, int is_dma)
{
	switch (bd.type) {
	case NAOMI_BOARD_ROM :
		rom_cur_address = address & 0x1fffffff;
		break;
	case NAOMI_BOARD_M1 :
		rom_cur_address = address & 0x1fffffff;
		encryption = !(address & 0x20000000) && is_dma;
		if (encryption) {
			m1_reset_stream();
			m1_fill();
		}
		break;
	case NAOMI_BOARD_M2 :
		rom_cur_address = address;
		break;
	case NAOMI_BOARD_GDROM :
		rom_cur_address = address & (bd_size - 1);
		break;
	case NAOMI_BOARD_M4 :
	case NAOMI_BOARD_SP :
		rom_cur_address = address & 0x1ffffffe;
		encryption = (rom_offset & 0x40000000) != 0;
		if (encryption) {
			stream_pos = stream_size = 0;
			iv = 0;
			counter = 0;
			m4_fill();
		}
		break;
	}
}

static const UINT8* board_rom_buffer(UINT32 address, UINT32* limit)
{
	if (address >= bd_size) {
		*limit = sizeof(ff_fill);
		return ff_fill;
	}
	*limit = bd_size - address;
	return bd_rom + address;
}

static const UINT8* board_get_buffer(UINT32* limit, int is_dma)
{
	if (cfi_mode) {
		int fpr_num = bd.id & 0x7f;
		if (((rom_cur_address >> 26) & 0x07) < fpr_num) {
			*limit = 2;
			return &cfidata[rom_cur_address & 0xffff];
		}
	}

	if (encryption) {
		*limit = stream_size - stream_pos;
		return stream + stream_pos;
	}

	switch (bd.type) {
	case NAOMI_BOARD_GDROM :
		return naomi_gdrom_data(rom_cur_address, limit);
	case NAOMI_BOARD_M2 :
		if (rom_cur_address & 0x40000000) {
			if (rom_cur_address == 0x4001fffe) {
				UINT16 value = sega315_5881_do_decrypt();
				m2_decrypt[0] = value >> 8;
				m2_decrypt[1] = value;
				*limit = 2;
				return m2_decrypt;
			}
			*limit = 2;
			return ff_fill;
		}
		if (!(rom_offset & 0x20000000)) {
			/* 4MB mode */
			UINT32 offset4mb = (rom_cur_address & 0x103fffff) | ((rom_cur_address & 0x07c00000) << 1);
			const UINT8* base = board_rom_buffer(offset4mb, limit);
			*limit = MIN(*limit, 0x00400000 - (offset4mb & 0x003fffff));
			return base;
		}
		return board_rom_buffer(rom_cur_address & 0x1fffffff, limit);
	case NAOMI_BOARD_M4 :
	case NAOMI_BOARD_SP :
		/*
		 * Past the end of the ROM, the DMA reads 0 and the PIO reads 0xff, as
		 * in Flycast. Rhythm Tengoku scans its SimpleFlashFS by PIO up to the
		 * last block of the 512 MB space, and loops forever unless it reads
		 * the erased flash value there.
		 */
		if (is_dma && rom_cur_address >= bd_size) {
			static const UINT8 retzero[2] = { 0, 0 };
			*limit = 2;
			return retzero;
		}
		break;
	}
	return board_rom_buffer(rom_cur_address, limit);
}

static void board_advance(UINT32 size)
{
	if (encryption) {
		stream_pos += size;
		if (stream_pos >= stream_size) {
			stream_pos = stream_size = 0;
			if (bd.type == NAOMI_BOARD_M1)
				m1_fill();
			else
				m4_fill();
		}
	} else {
		rom_cur_address += size;
		/* the DIMM memory is mirrored */
		if (bd.type == NAOMI_BOARD_GDROM)
			rom_cur_address &= bd_size - 1;
	}
}

static void board_write(UINT32 offset, UINT16 data)
{
	switch (bd.type) {
	case NAOMI_BOARD_M2 :
		if (offset & 0x40000000) {
			if (offset & 0x00020000) {
				offset &= M2_RAM_SIZE - 1;
				m2_ram[offset] = data;
				m2_ram[offset + 1] = data >> 8;
				return;
			}
			switch (offset & 0x1ffff) {
			case 0x1fff8 : sega315_5881_set_addr_low(data); return;
			case 0x1fffa : sega315_5881_set_addr_high(data); return;
			case 0x1fffc : sega315_5881_set_subkey(data); return;
			}
		}
		break;
	case NAOMI_BOARD_SP :
		if (segasp_board_w(offset & 0x3fffffff, data)) {
			/* the flash memory can be changed under the stream */
			pio_ready = 0;
			break;
		}
	/* fallthrough */
	case NAOMI_BOARD_M4 :
		if (((offset & 0xffff) == 0x00aa) && (data == 0x0098))
			cfi_mode = 1;
		if (((offset & 0xffff) == 0x0000) && (data == 0x00f0))
			cfi_mode = 0;
		break;
	}
}

static UINT16 m2_read_callback(UINT32 addr)
{
	if ((addr & 0xffff0000) == 0x01000000) {
		int base = 2 * (addr & 0x7fff);
		return m2_ram[base + 1] | (m2_ram[base] << 8);
	}
	if (2 * addr + 1 < bd_size)
		return bd_rom[2 * addr + 1] | (bd_rom[2 * addr] << 8);
	return 0xffff;
}

static const UINT8* board_dma_get(UINT32* limit)
{
	if (!dma_ready) {
		board_setup_address(dma_offset, 1);
		dma_ready = 1;
	}
	return board_get_buffer(limit, 1);
}

/* 20 MB/s, as MAME */
static const struct naomi_g1_board naomi_g1 = {
	board_dma_get,
	board_advance,
	50
};

void naomi_board_init(const struct naomi_board_config* config, UINT8* rom, UINT32 size, const UINT8* pic)
{
	bd = *config;
	bd_rom = rom;
	bd_size = size;
	naomi_g1_init(&naomi_g1);

	switch (bd.type) {
	case NAOMI_BOARD_M1 :
		m1_key = FLIPENDIAN_INT32(bd.key);
		break;
	case NAOMI_BOARD_M2 :
		sega315_5881_init(bd.key, m2_read_callback);
		break;
	case NAOMI_BOARD_GDROM :
		bd_size = naomi_gdrom_size();
		break;
	case NAOMI_BOARD_M4 :
	case NAOMI_BOARD_SP :
		subkey1 = (pic[0x5e2] << 8) | pic[0x5e0];
		subkey2 = (pic[0x5e6] << 8) | pic[0x5e4];
		m4_init();
		break;
	}

	m1_state_register();
	state_save_register_global(rom_offset);
	state_save_register_global(dma_offset);
	state_save_register_global(dma_count);
	state_save_register_global(pio_ready);
	state_save_register_global(dma_ready);
	state_save_register_global(encryption);
	state_save_register_global_array(m2_ram);
	state_save_register_global(iv);
	state_save_register_global(counter);
	state_save_register_global(cfi_mode);
}

void naomi_board_reset(void)
{
	rom_offset = 0;
	dma_offset = 0;
	pio_ready = 0;
	dma_ready = 0;
	rom_cur_address = 0;
	encryption = 0;
	stream_pos = stream_size = 0;
	stream_ended = 0;
	hist_count = 0;
	avail_val = 0;
	avail_bits = 0;
	memset(dict, 0, sizeof(dict));
	memset(m2_ram, 0, sizeof(m2_ram));
	iv = 0;
	counter = 0;
	cfi_mode = 0;
	if (bd.type == NAOMI_BOARD_M2)
		sega315_5881_reset();
	if (bd.type == NAOMI_BOARD_GDROM)
		naomi_gdrom_reset();
	naomi_g1_reset();
	x76f100_reset();
}

static UINT16 rom_data_r(void)
{
	const UINT8* buffer;
	UINT32 size;
	UINT16 res;

	if (bd.type == NAOMI_BOARD_SP && segasp_board_device(rom_offset)) {
		res = segasp_board_r(rom_offset & 0x3fffffff);
		if (rom_offset & 0x80000000)
			rom_offset += 2;
		return res;
	}

	if (!pio_ready) {
		board_setup_address(rom_offset, 0);
		pio_ready = 1;
	}

	buffer = board_get_buffer(&size, 0);
	res = buffer[0] | (buffer[1] << 8);
	if (rom_offset & 0x80000000)
		board_advance(2);
	return res;
}

/**
 * Check if a decrypted header is of a NAOMI or NAOMI 2 game.
 */
int naomi_board_header_valid(const UINT8* header)
{
	return memcmp(header, "NAOMI", 5) == 0 || memcmp(header, "Naomi2", 6) == 0;
}

/**
 * Reads the start of the cartridge as the BIOS, the board must be reset after
 */
void naomi_board_header(UINT8* dst, unsigned size)
{
	unsigned i;
	int pass;

	/* the header of the M4 cartridges is usually encrypted, read in plain text first as Flycast */
	for (pass = 0; pass < 2; pass++) {
		rom_offset = pass ? 0xc0000000 : 0x80000000;
		pio_ready = 0;
		for (i = 0; i + 1 < size; i += 2) {
			UINT16 data = rom_data_r();
			dst[i] = data;
			dst[i + 1] = data >> 8;
		}
		if ((bd.type != NAOMI_BOARD_M4 && bd.type != NAOMI_BOARD_SP) || naomi_board_header_valid(dst))
			break;
	}

	/* the Namco M2 cartridges have an empty title, and the header after the first 8 MB, as in Flycast */
	if (bd.type == NAOMI_BOARD_M2 && size >= 0x32 && (dst[0x30] == 0 || (dst[0x30] == 0xff && dst[0x31] == 0xff)) &&
		bd_size >= 0x800000 + size)
		memcpy(dst, bd_rom + 0x800000, size);
}

static UINT16 board_read(unsigned reg)
{
	switch (reg) {
	case 0x04 / 2 :
		return rom_data_r();
	case 0x0a / 2 :
		if (bd.type == NAOMI_BOARD_M1)
			return bd.id;
		break;
	case 0x1a / 2 :
		if (bd.type == NAOMI_BOARD_M4 || bd.type == NAOMI_BOARD_SP)
			return bd.id & 0xff80;
		break;
	case 0x1e / 2 :
	case 0x20 / 2 :
	case 0x22 / 2 :
	case 0x24 / 2 :
	case 0x26 / 2 :
		if (bd.type == NAOMI_BOARD_GDROM)
			return naomi_dimm_r(reg - 0x1e / 2);
		if (bd.type == NAOMI_BOARD_SP && reg == 0x26 / 2)
			return segasp_network_status_r();
		break;
	case 0x3e / 2 :
		return x76f100_sda_read() << 15;
	}
	return 0xffff;
}

static void board_reg_write(unsigned reg, UINT16 data)
{
	switch (reg) {
	case 0x00 / 2 :
		rom_offset = (rom_offset & 0x0000ffff) | ((UINT32)data << 16);
		pio_ready = 0;
		break;
	case 0x02 / 2 :
		rom_offset = (rom_offset & 0xffff0000) | data;
		pio_ready = 0;
		break;
	case 0x04 / 2 :
		board_write(rom_offset, data);
		if (rom_offset & 0x80000000)
			rom_offset += 2;
		break;
	case 0x06 / 2 :
		dma_offset = (dma_offset & 0x0000ffff) | ((UINT32)data << 16);
		dma_ready = 0;
		break;
	case 0x08 / 2 :
		dma_offset = (dma_offset & 0xffff0000) | data;
		dma_ready = 0;
		break;
	case 0x0a / 2 :
		dma_count = data;
		break;
	case 0x1e / 2 :
	case 0x20 / 2 :
	case 0x22 / 2 :
	case 0x24 / 2 :
	case 0x26 / 2 :
		if (bd.type == NAOMI_BOARD_GDROM)
			naomi_dimm_w(reg - 0x1e / 2, data);
		if (bd.type == NAOMI_BOARD_SP && reg == 0x26 / 2)
			segasp_network_status_w(data);
		break;
	case 0x3c / 2 :
		x76f100_cs_write((data >> 2) & 1);
		x76f100_rst_write((data >> 3) & 1);
		x76f100_scl_write((data >> 1) & 1);
		x76f100_sda_write((data >> 0) & 1);
		break;
	}
}

/**
 * The 16 bit registers are in the low half of each 32 bit word
 */
READ64_HANDLER(naomi_board_r)
{
	UINT64 value = 0;
	if ((UINT16)mem_mask != 0xffff)
		value = board_read(offset * 2);
	if ((UINT16)(mem_mask >> 32) != 0xffff)
		value |= (UINT64)board_read(offset * 2 + 1) << 32;
	return value;
}

WRITE64_HANDLER(naomi_board_w)
{
	if ((UINT16)mem_mask != 0xffff)
		board_reg_write(offset * 2, (UINT16)data);
	if ((UINT16)(mem_mask >> 32) != 0xffff)
		board_reg_write(offset * 2 + 1, (UINT16)(data >> 32));
}

