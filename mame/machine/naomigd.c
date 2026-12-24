// license:BSD-3-Clause
// copyright-holders:Olivier Galibert, flyinghead, Andrea Mazzoleni

/*
 * Sega NAOMI GD-ROM DIMM board
 *
 *  GPIO pins(main board: EEPROM, DIMM SPDs, option board: PIC16, JPs)
 *   |
 *  SH4 <-> 315-6154 <-> PCI bus -> Sega 315-6322 -> Host system interface (NAOMI, Triforce, Chihiro)
 *   |         |                                  -> 2x DIMM RAM modules
 *  RAM       RAM                -> Altera (PCI IDE Bus Master Controller) -> IDE bus -> GD-ROM or CF
 * 16MB       4MB                -> PCnet-FAST III -> Ethernet
 *
 * 315-6154 - SH4 CPU to PCI bridge and SDRAM controller, also used in Sega Hikaru (2x)
 * 315-6322 - DIMM SDRAM controller, DES decryption, host system communication
 *
 * Dimm board communication registers software level usage:
 *
 * Name:                   Naomi   Dimm Bd.
 * NAOMI_DIMM_COMMAND    = 5f703c  14000014 (16 bit):
 *     if bits all 1 no dimm board present and other registers not used
 *     bit 15: during an interrupt is 1 if the dimm board has a command to be executed
 *     bit 14-9: 6 bit command number (naomi bios understands 0 1 3 4 5 6 8 9 a)
 *     bit 7-0: higher 8 bits of 24 bit offset parameter
 * NAOMI_DIMM_OFFSETL    = 5f7040  14000018 (16 bit):
 *     bit 15-0: lower 16 bits of 24 bit offset parameter
 * NAOMI_DIMM_PARAMETERL = 5f7044  1400001c (16 bit)
 * NAOMI_DIMM_PARAMETERH = 5f7048  14000020 (16 bit)
 * NAOMI_DIMM_STATUS     = 5f704c  14000024 (16 bit):
 *     bit 0: when 0 signal interrupt from naomi to dimm board
 *     bit 8: when 0 signal interrupt from dimm board to naomi
 *
 * The DIMM firmware reads from the GD-ROM the file named in the security
 * PIC, which holds the name of the program file, and decrypts it with the
 * DES key of the PIC into the DIMM memory, read by the NAOMI as a cartridge.
 */

/*
 * Differences from MAME:
 * The DIMM board is a high level emulation derived from Flycast, without
 * the DIMM SH-4 and its firmware, the security PIC, the PCI bridge and the
 * IDE GD-ROM. As in MAME, the program file is found from the name and the
 * key in the PIC binary and decrypted for the cartridge interface of the
 * NAOMI, but as in Flycast it is read from the CHD and decrypted in 16 KB
 * segments when first accessed instead of all at startup. The high
 * density area is read for the GD-ROMs and the start of the disc for the
 * CD-ROMs, instead of selecting it with the network flag of the PIC, which
 * is set also for the GD-ROMs of Dragon Treasure. As in Flycast, the CD-ROMs
 * have the program in the ROM directory or in the root, the first .BIN
 * file is the program if the name of the PIC is not found, the names are
 * compared ignoring the case for the lowercase names of mj1, and the
 * DIMM answers the startup command of the BIOS, reports its memory,
 * firmware 1.02 and serial ID, polls the test requests of the BIOS once per
 * second and fails the network commands. Virtua Fighter 4 Final Tuned gets
 * the firmware 3.17 that it requires. The Virtua Fighter 4 games start with
 * the connection to VF.NET, closed long ago, disabled in the defaults of
 * their settings, otherwise at each boot they wait 90 seconds for the
 * server; it can still be enabled in the test menu. Ikaruga skips the screen to
 * adjust the brightness of the monitor, otherwise at each boot it waits 300
 * seconds, or the start button. The epr-21576e BIOS does not
 * send the startup command and stops with the error 22, so the games
 * default to the h revisions.
 */

#include "driver.h"
#include "cdrom.h"
#include "machine/dc.h"
#include "machine/naomigd.h"

#define SEGMENT_SIZE 0x4000
#define SECTOR_SIZE 2048
#define FILENAME_LENGTH 24

/* the area of the NAOMI RAM where the DIMM board writes its information */
#define DIMM_INFO 0x0c01fc00

static cdrom_file* gd_cdrom;
static UINT8* gd_data;
static UINT8* gd_loaded;
static UINT32 gd_size;
static UINT32 gd_file_start;
static UINT32 gd_file_sectors;
static UINT32 gd_subkeys[32];
static const UINT8* gd_serial;

static UINT32 gd_firmware;

/**
 * Offsets in the program of the game, and of its test mode, of the default of
 * the network setting, and of the instructions that enable it in the region Japan
 */
struct naomi_gdrom_network {
	const char* name;
	UINT32 setting[3];
	UINT32 store[2];
};

static const struct naomi_gdrom_network gd_network_table[] = {
	{ "vf4o", { 0x2363f2, 0x2df632 } },
	{ "vf4b", { 0x23f0de, 0x2dfdce, 0x34003a } },
	{ "vf4", { 0x2441c2, 0x34286e } },
	{ "vf4evoa", { 0x2440f6, 0x3685ea }, { 0x45eca, 0x304eea } },
	{ "vf4evob", { 0x250132, 0x3686b2 }, { 0x4650a, 0x304eea } },
	{ "vf4evo", { 0x250132, 0x3686b2 }, { 0x4650a, 0x304eea } },
	{ "vf4tuneda", { 0x2949f2, 0x3d26be }, { 0x480d8, 0x365418 } },
	{ "vf4tunedd", { 0x2939f2, 0x3d26be }, { 0x481f8, 0x365418 } },
	{ "vf4tuned", { 0x2959f2, 0x3d26be }, { 0x48258, 0x3653f8 } },
};

static const struct naomi_gdrom_network* gd_network;

/**
 * Offsets in the program of Ikaruga of the two bytes of the initial value of the countdown
 * of the brightness adjustment screen, 0x4650 frames, shown at each boot
 */
#define IKARUGA_COUNTDOWN_HIGH 0x60896
#define IKARUGA_COUNTDOWN_LOW 0x6089c

static int gd_ikaruga;

static UINT16 dimm_command;
static UINT16 dimm_offsetl;
static UINT16 dimm_parameterl;
static UINT16 dimm_parameterh;
static mame_timer* dimm_timer;

static const UINT32 des_leftswap[] = {
	0x00000000, 0x00000001, 0x00000100, 0x00000101, 0x00010000, 0x00010001, 0x00010100, 0x00010101,
	0x01000000, 0x01000001, 0x01000100, 0x01000101, 0x01010000, 0x01010001, 0x01010100, 0x01010101
};

static const UINT32 des_rightswap[] = {
	0x00000000, 0x01000000, 0x00010000, 0x01010000, 0x00000100, 0x01000100, 0x00010100, 0x01010100,
	0x00000001, 0x01000001, 0x00010001, 0x01010001, 0x00000101, 0x01000101, 0x00010101, 0x01010101,
};

static const UINT32 des_sbox1[] = {
	0x00808200, 0x00000000, 0x00008000, 0x00808202, 0x00808002, 0x00008202, 0x00000002, 0x00008000,
	0x00000200, 0x00808200, 0x00808202, 0x00000200, 0x00800202, 0x00808002, 0x00800000, 0x00000002,
	0x00000202, 0x00800200, 0x00800200, 0x00008200, 0x00008200, 0x00808000, 0x00808000, 0x00800202,
	0x00008002, 0x00800002, 0x00800002, 0x00008002, 0x00000000, 0x00000202, 0x00008202, 0x00800000,
	0x00008000, 0x00808202, 0x00000002, 0x00808000, 0x00808200, 0x00800000, 0x00800000, 0x00000200,
	0x00808002, 0x00008000, 0x00008200, 0x00800002, 0x00000200, 0x00000002, 0x00800202, 0x00008202,
	0x00808202, 0x00008002, 0x00808000, 0x00800202, 0x00800002, 0x00000202, 0x00008202, 0x00808200,
	0x00000202, 0x00800200, 0x00800200, 0x00000000, 0x00008002, 0x00008200, 0x00000000, 0x00808002
};

static const UINT32 des_sbox2[] = {
	0x40084010, 0x40004000, 0x00004000, 0x00084010, 0x00080000, 0x00000010, 0x40080010, 0x40004010,
	0x40000010, 0x40084010, 0x40084000, 0x40000000, 0x40004000, 0x00080000, 0x00000010, 0x40080010,
	0x00084000, 0x00080010, 0x40004010, 0x00000000, 0x40000000, 0x00004000, 0x00084010, 0x40080000,
	0x00080010, 0x40000010, 0x00000000, 0x00084000, 0x00004010, 0x40084000, 0x40080000, 0x00004010,
	0x00000000, 0x00084010, 0x40080010, 0x00080000, 0x40004010, 0x40080000, 0x40084000, 0x00004000,
	0x40080000, 0x40004000, 0x00000010, 0x40084010, 0x00084010, 0x00000010, 0x00004000, 0x40000000,
	0x00004010, 0x40084000, 0x00080000, 0x40000010, 0x00080010, 0x40004010, 0x40000010, 0x00080010,
	0x00084000, 0x00000000, 0x40004000, 0x00004010, 0x40000000, 0x40080010, 0x40084010, 0x00084000
};

static const UINT32 des_sbox3[] = {
	0x00000104, 0x04010100, 0x00000000, 0x04010004, 0x04000100, 0x00000000, 0x00010104, 0x04000100,
	0x00010004, 0x04000004, 0x04000004, 0x00010000, 0x04010104, 0x00010004, 0x04010000, 0x00000104,
	0x04000000, 0x00000004, 0x04010100, 0x00000100, 0x00010100, 0x04010000, 0x04010004, 0x00010104,
	0x04000104, 0x00010100, 0x00010000, 0x04000104, 0x00000004, 0x04010104, 0x00000100, 0x04000000,
	0x04010100, 0x04000000, 0x00010004, 0x00000104, 0x00010000, 0x04010100, 0x04000100, 0x00000000,
	0x00000100, 0x00010004, 0x04010104, 0x04000100, 0x04000004, 0x00000100, 0x00000000, 0x04010004,
	0x04000104, 0x00010000, 0x04000000, 0x04010104, 0x00000004, 0x00010104, 0x00010100, 0x04000004,
	0x04010000, 0x04000104, 0x00000104, 0x04010000, 0x00010104, 0x00000004, 0x04010004, 0x00010100
};

static const UINT32 des_sbox4[] = {
	0x80401000, 0x80001040, 0x80001040, 0x00000040, 0x00401040, 0x80400040, 0x80400000, 0x80001000,
	0x00000000, 0x00401000, 0x00401000, 0x80401040, 0x80000040, 0x00000000, 0x00400040, 0x80400000,
	0x80000000, 0x00001000, 0x00400000, 0x80401000, 0x00000040, 0x00400000, 0x80001000, 0x00001040,
	0x80400040, 0x80000000, 0x00001040, 0x00400040, 0x00001000, 0x00401040, 0x80401040, 0x80000040,
	0x00400040, 0x80400000, 0x00401000, 0x80401040, 0x80000040, 0x00000000, 0x00000000, 0x00401000,
	0x00001040, 0x00400040, 0x80400040, 0x80000000, 0x80401000, 0x80001040, 0x80001040, 0x00000040,
	0x80401040, 0x80000040, 0x80000000, 0x00001000, 0x80400000, 0x80001000, 0x00401040, 0x80400040,
	0x80001000, 0x00001040, 0x00400000, 0x80401000, 0x00000040, 0x00400000, 0x00001000, 0x00401040
};

static const UINT32 des_sbox5[] = {
	0x00000080, 0x01040080, 0x01040000, 0x21000080, 0x00040000, 0x00000080, 0x20000000, 0x01040000,
	0x20040080, 0x00040000, 0x01000080, 0x20040080, 0x21000080, 0x21040000, 0x00040080, 0x20000000,
	0x01000000, 0x20040000, 0x20040000, 0x00000000, 0x20000080, 0x21040080, 0x21040080, 0x01000080,
	0x21040000, 0x20000080, 0x00000000, 0x21000000, 0x01040080, 0x01000000, 0x21000000, 0x00040080,
	0x00040000, 0x21000080, 0x00000080, 0x01000000, 0x20000000, 0x01040000, 0x21000080, 0x20040080,
	0x01000080, 0x20000000, 0x21040000, 0x01040080, 0x20040080, 0x00000080, 0x01000000, 0x21040000,
	0x21040080, 0x00040080, 0x21000000, 0x21040080, 0x01040000, 0x00000000, 0x20040000, 0x21000000,
	0x00040080, 0x01000080, 0x20000080, 0x00040000, 0x00000000, 0x20040000, 0x01040080, 0x20000080
};

static const UINT32 des_sbox6[] = {
	0x10000008, 0x10200000, 0x00002000, 0x10202008, 0x10200000, 0x00000008, 0x10202008, 0x00200000,
	0x10002000, 0x00202008, 0x00200000, 0x10000008, 0x00200008, 0x10002000, 0x10000000, 0x00002008,
	0x00000000, 0x00200008, 0x10002008, 0x00002000, 0x00202000, 0x10002008, 0x00000008, 0x10200008,
	0x10200008, 0x00000000, 0x00202008, 0x10202000, 0x00002008, 0x00202000, 0x10202000, 0x10000000,
	0x10002000, 0x00000008, 0x10200008, 0x00202000, 0x10202008, 0x00200000, 0x00002008, 0x10000008,
	0x00200000, 0x10002000, 0x10000000, 0x00002008, 0x10000008, 0x10202008, 0x00202000, 0x10200000,
	0x00202008, 0x10202000, 0x00000000, 0x10200008, 0x00000008, 0x00002000, 0x10200000, 0x00202008,
	0x00002000, 0x00200008, 0x10002008, 0x00000000, 0x10202000, 0x10000000, 0x00200008, 0x10002008
};

static const UINT32 des_sbox7[] = {
	0x00100000, 0x02100001, 0x02000401, 0x00000000, 0x00000400, 0x02000401, 0x00100401, 0x02100400,
	0x02100401, 0x00100000, 0x00000000, 0x02000001, 0x00000001, 0x02000000, 0x02100001, 0x00000401,
	0x02000400, 0x00100401, 0x00100001, 0x02000400, 0x02000001, 0x02100000, 0x02100400, 0x00100001,
	0x02100000, 0x00000400, 0x00000401, 0x02100401, 0x00100400, 0x00000001, 0x02000000, 0x00100400,
	0x02000000, 0x00100400, 0x00100000, 0x02000401, 0x02000401, 0x02100001, 0x02100001, 0x00000001,
	0x00100001, 0x02000000, 0x02000400, 0x00100000, 0x02100400, 0x00000401, 0x00100401, 0x02100400,
	0x00000401, 0x02000001, 0x02100401, 0x02100000, 0x00100400, 0x00000000, 0x00000001, 0x02100401,
	0x00000000, 0x00100401, 0x02100000, 0x00000400, 0x02000001, 0x02000400, 0x00000400, 0x00100001
};

static const UINT32 des_sbox8[] = {
	0x08000820, 0x00000800, 0x00020000, 0x08020820, 0x08000000, 0x08000820, 0x00000020, 0x08000000,
	0x00020020, 0x08020000, 0x08020820, 0x00020800, 0x08020800, 0x00020820, 0x00000800, 0x00000020,
	0x08020000, 0x08000020, 0x08000800, 0x00000820, 0x00020800, 0x00020020, 0x08020020, 0x08020800,
	0x00000820, 0x00000000, 0x00000000, 0x08020020, 0x08000020, 0x08000800, 0x00020820, 0x00020000,
	0x00020820, 0x00020000, 0x08020800, 0x00000800, 0x00000020, 0x08020020, 0x00000800, 0x00020820,
	0x08000800, 0x00000020, 0x08000020, 0x08020000, 0x08020020, 0x08000000, 0x00020000, 0x08000820,
	0x00000000, 0x08020820, 0x00020020, 0x08000020, 0x08020000, 0x08000800, 0x08000820, 0x00000000,
	0x08020820, 0x00020800, 0x00020800, 0x00000820, 0x00000820, 0x00020020, 0x08000000, 0x08020800
};

static const UINT32 des_mask_table[] = {
	0x24000000, 0x10000000, 0x08000000, 0x02080000, 0x01000000,
	0x00200000, 0x00100000, 0x00040000, 0x00020000, 0x00010000,
	0x00002000, 0x00001000, 0x00000800, 0x00000400, 0x00000200,
	0x00000100, 0x00000020, 0x00000010, 0x00000008, 0x00000004,
	0x00000002, 0x00000001, 0x20000000, 0x10000000, 0x08000000,
	0x04000000, 0x02000000, 0x01000000, 0x00200000, 0x00100000,
	0x00080000, 0x00040000, 0x00020000, 0x00010000, 0x00002000,
	0x00001000, 0x00000808, 0x00000400, 0x00000200, 0x00000100,
	0x00000020, 0x00000011, 0x00000004, 0x00000002
};

static const UINT8 des_rotate_table[16] = {
	1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1
};

INLINE void des_permutate(UINT32* a, UINT32* b, UINT32 m, int shift)
{
	UINT32 temp = ((*a >> shift) ^ *b) & m;
	*a ^= temp << shift;
	*b ^= temp;
}

static void des_generate_subkeys(UINT64 key, UINT32* subkeys)
{
	UINT32 l = key >> 32;
	UINT32 r = key;
	int round;

	des_permutate(&r, &l, 0x0f0f0f0f, 4);
	des_permutate(&r, &l, 0x10101010, 0);

	l = (des_leftswap[(l >> 0) & 0xf] << 3) |
		(des_leftswap[(l >> 8) & 0xf] << 2) |
		(des_leftswap[(l >> 16) & 0xf] << 1) |
		(des_leftswap[(l >> 24) & 0xf] << 0) |
		(des_leftswap[(l >> 5) & 0xf] << 7) |
		(des_leftswap[(l >> 13) & 0xf] << 6) |
		(des_leftswap[(l >> 21) & 0xf] << 5) |
		(des_leftswap[(l >> 29) & 0xf] << 4);

	r = (des_rightswap[(r >> 1) & 0xf] << 3) |
		(des_rightswap[(r >> 9) & 0xf] << 2) |
		(des_rightswap[(r >> 17) & 0xf] << 1) |
		(des_rightswap[(r >> 25) & 0xf] << 0) |
		(des_rightswap[(r >> 4) & 0xf] << 7) |
		(des_rightswap[(r >> 12) & 0xf] << 6) |
		(des_rightswap[(r >> 20) & 0xf] << 5) |
		(des_rightswap[(r >> 28) & 0xf] << 4);

	l &= 0x0fffffff;
	r &= 0x0fffffff;

	for (round = 0; round < 16; ++round) {
		l = ((l << des_rotate_table[round]) | (l >> (28 - des_rotate_table[round]))) & 0x0fffffff;
		r = ((r << des_rotate_table[round]) | (r >> (28 - des_rotate_table[round]))) & 0x0fffffff;

		subkeys[round * 2] =
			((l << 4) & des_mask_table[0]) |
			((l << 28) & des_mask_table[1]) |
			((l << 14) & des_mask_table[2]) |
			((l << 18) & des_mask_table[3]) |
			((l << 6) & des_mask_table[4]) |
			((l << 9) & des_mask_table[5]) |
			((l >> 1) & des_mask_table[6]) |
			((l << 10) & des_mask_table[7]) |
			((l << 2) & des_mask_table[8]) |
			((l >> 10) & des_mask_table[9]) |
			((r >> 13) & des_mask_table[10]) |
			((r >> 4) & des_mask_table[11]) |
			((r << 6) & des_mask_table[12]) |
			((r >> 1) & des_mask_table[13]) |
			((r >> 14) & des_mask_table[14]) |
			((r >> 0) & des_mask_table[15]) |
			((r >> 5) & des_mask_table[16]) |
			((r >> 10) & des_mask_table[17]) |
			((r >> 3) & des_mask_table[18]) |
			((r >> 18) & des_mask_table[19]) |
			((r >> 26) & des_mask_table[20]) |
			((r >> 24) & des_mask_table[21]);

		subkeys[round * 2 + 1] =
			((l << 15) & des_mask_table[22]) |
			((l << 17) & des_mask_table[23]) |
			((l << 10) & des_mask_table[24]) |
			((l << 22) & des_mask_table[25]) |
			((l >> 2) & des_mask_table[26]) |
			((l << 1) & des_mask_table[27]) |
			((l << 16) & des_mask_table[28]) |
			((l << 11) & des_mask_table[29]) |
			((l << 3) & des_mask_table[30]) |
			((l >> 6) & des_mask_table[31]) |
			((l << 15) & des_mask_table[32]) |
			((l >> 4) & des_mask_table[33]) |
			((r >> 2) & des_mask_table[34]) |
			((r << 8) & des_mask_table[35]) |
			((r >> 14) & des_mask_table[36]) |
			((r >> 9) & des_mask_table[37]) |
			((r >> 0) & des_mask_table[38]) |
			((r << 7) & des_mask_table[39]) |
			((r >> 7) & des_mask_table[40]) |
			((r >> 3) & des_mask_table[41]) |
			((r << 2) & des_mask_table[42]) |
			((r >> 21) & des_mask_table[43]);
	}
}

/**
 * Decrypts a block of 64 bits, the des_encrypt_decrypt() of MAME limited to the decryption,
 * the subkeys are used from the last pair backwards
 */
static UINT64 des_decrypt(UINT64 src, const UINT32* des_subkeys)
{
	UINT32 r = src;
	UINT32 l = src >> 32;
	int subkey = 30;
	int i;

	des_permutate(&l, &r, 0x0f0f0f0f, 4);
	des_permutate(&l, &r, 0x0000ffff, 16);
	des_permutate(&r, &l, 0x33333333, 2);
	des_permutate(&r, &l, 0x00ff00ff, 8);
	des_permutate(&l, &r, 0x55555555, 1);

	for (i = 0; i < 8; ++i) {
		UINT32 temp;

		temp = ((r << 1) | (r >> 31)) ^ des_subkeys[subkey];
		l ^= des_sbox8[(temp >> 0) & 0x3f];
		l ^= des_sbox6[(temp >> 8) & 0x3f];
		l ^= des_sbox4[(temp >> 16) & 0x3f];
		l ^= des_sbox2[(temp >> 24) & 0x3f];
		++subkey;

		temp = ((r >> 3) | (r << 29)) ^ des_subkeys[subkey];
		l ^= des_sbox7[(temp >> 0) & 0x3f];
		l ^= des_sbox5[(temp >> 8) & 0x3f];
		l ^= des_sbox3[(temp >> 16) & 0x3f];
		l ^= des_sbox1[(temp >> 24) & 0x3f];
		subkey -= 3;

		temp = ((l << 1) | (l >> 31)) ^ des_subkeys[subkey];
		r ^= des_sbox8[(temp >> 0) & 0x3f];
		r ^= des_sbox6[(temp >> 8) & 0x3f];
		r ^= des_sbox4[(temp >> 16) & 0x3f];
		r ^= des_sbox2[(temp >> 24) & 0x3f];
		++subkey;

		temp = ((l >> 3) | (l << 29)) ^ des_subkeys[subkey];
		r ^= des_sbox7[(temp >> 0) & 0x3f];
		r ^= des_sbox5[(temp >> 8) & 0x3f];
		r ^= des_sbox3[(temp >> 16) & 0x3f];
		r ^= des_sbox1[(temp >> 24) & 0x3f];
		subkey -= 3;
	}

	des_permutate(&r, &l, 0x55555555, 1);
	des_permutate(&l, &r, 0x00ff00ff, 8);
	des_permutate(&l, &r, 0x33333333, 2);
	des_permutate(&r, &l, 0x0000ffff, 16);
	des_permutate(&r, &l, 0x0f0f0f0f, 4);

	return ((UINT64)r << 32) | l;
}

INLINE UINT32 get_u32le(const UINT8* p)
{
	return p[0] | (p[1] << 8) | (p[2] << 16) | ((UINT32)p[3] << 24);
}

/**
 * Reads 2048 bytes sectors of the GD-ROM at their physical address, the high density area starts at 45000
 */
static void gd_read(UINT32 lba, UINT8* dst, UINT32 count)
{
	for (; count; --count, ++lba, dst += SECTOR_SIZE)
		cdrom_read_data(gd_cdrom, cdrom_phys_frame_to_chd(gd_cdrom, lba), 1, dst, CD_TRACK_MODE1);
}

/**
 * Returns the start sector of the file of an ISO 9660 directory, and its size, 0 if not found.
 * A name starting with '*' matches the file names ending with the rest of it.
 */
static UINT32 find_file(const char* name, const UINT8* dir, UINT32* size)
{
	UINT32 pos;

	for (pos = 0; pos < SECTOR_SIZE && dir[pos] != 0; pos += dir[pos]) {
		char fname[FILENAME_LENGTH + 1];
		int len = MIN(dir[pos + 32], FILENAME_LENGTH);
		int found;
		int i;

		/* skip the directories */
		if (dir[pos + 25] & 2)
			continue;

		for (i = 0; i < len && dir[pos + 33 + i] != ';'; ++i)
			fname[i] = dir[pos + 33 + i];
		fname[i] = 0;

		/* the names are compared ignoring the case, the CD-ROM of mj1 has lowercase names */
		if (name[0] == '*') {
			int skip = strlen(fname) - strlen(name + 1);
			found = skip >= 0 && mame_stricmp(fname + skip, name + 1) == 0;
		} else {
			found = mame_stricmp(fname, name) == 0;
		}

		if (found) {
			*size = get_u32le(dir + pos + 10);
			return get_u32le(dir + pos + 2);
		}
	}

	*size = 0;
	return 0;
}

static void gd_exit(void)
{
	cdrom_close(gd_cdrom);
	gd_cdrom = 0;
}

/**
 * Reads and decrypts a segment of the program, the memory past its end is zero
 */
static void gd_load_segment(UINT32 segment)
{
	UINT64* data = (UINT64*)(gd_data + segment * SEGMENT_SIZE);
	UINT32 sector = segment * (SEGMENT_SIZE / SECTOR_SIZE);
	UINT32 count = 0;
	UINT32 i;

	if (sector < gd_file_sectors)
		count = MIN(SEGMENT_SIZE / SECTOR_SIZE, gd_file_sectors - sector);

	gd_read(gd_file_start + sector, (UINT8*)data, count);
	for (i = 0; i < count * SECTOR_SIZE / 8; ++i)
		data[i] = LITTLE_ENDIANIZE_INT64(des_decrypt(LITTLE_ENDIANIZE_INT64(data[i]), gd_subkeys));
	memset((UINT8*)data + count * SECTOR_SIZE, 0, SEGMENT_SIZE - count * SECTOR_SIZE);

	if (gd_network) {
		for (i = 0; i < 3; ++i)
			if (gd_network->setting[i] && gd_network->setting[i] / SEGMENT_SIZE == segment)
				gd_data[gd_network->setting[i]] = 0;
		for (i = 0; i < 2; ++i) {
			UINT32 store = gd_network->store[i];
			if (store && store / SEGMENT_SIZE == segment) {
				/* nop */
				gd_data[store] = 0x09;
				gd_data[store + 1] = 0x00;
			}
		}
	}

	if (gd_ikaruga && segment == IKARUGA_COUNTDOWN_HIGH / SEGMENT_SIZE) {
		/* the game decrements the countdown before comparing it with 0, so the shortest one is 1 */
		gd_data[IKARUGA_COUNTDOWN_HIGH] = 0;
		gd_data[IKARUGA_COUNTDOWN_LOW] = 1;
	}

	gd_loaded[segment] = 1;
}

const UINT8* naomi_gdrom_data(UINT32 address, UINT32* limit)
{
	UINT32 segment = address / SEGMENT_SIZE;

	if (!gd_loaded[segment])
		gd_load_segment(segment);

	*limit = SEGMENT_SIZE - (address & (SEGMENT_SIZE - 1));
	return gd_data + address;
}

static UINT32 dimm_read32(UINT32 address)
{
	UINT32 value;
	cpuintrf_push_context(0);
	value = program_read_dword_64le(address);
	cpuintrf_pop_context();
	return value;
}

static void dimm_write32(UINT32 address, UINT32 data)
{
	cpuintrf_push_context(0);
	program_write_dword_64le(address, data);
	cpuintrf_pop_context();
}

/**
 * Writes a string with its terminator, as the strcpy() of Flycast
 */
static void dimm_write_string(UINT32 address, const char* s)
{
	cpuintrf_push_context(0);
	do {
		program_write_byte_64le(address++, *s);
	} while (*s++);
	cpuintrf_pop_context();
}

static void dimm_irq(void)
{
	dc_sysctrl[SB_ISTEXT] |= IST_EXT_DIMM;
	dc_update_interrupts();
}

static void dimm_return(int failed, UINT16 offsetl, UINT32 parameter)
{
	dimm_command = ((dimm_command & 0x7e00) + 0x400) | (failed ? 0xff : 0x04);
	dimm_offsetl = offsetl;
	dimm_parameterh = parameter >> 16;
	dimm_parameterl = parameter;
	dimm_irq();
}

/**
 * Polls the test requests of the BIOS in the NAOMI memory, after a peek command of the DIMM
 */
static void dimm_tick(int param)
{
	UINT32 request;

	/* the previous command is still pending */
	if (dc_sysctrl[SB_ISTEXT] & IST_EXT_DIMM)
		return;

	/* peek32 of the test request */
	dimm_command = (((DIMM_INFO + 0x08) >> 16) & 0x1ff) | (6 << 9) | 0x8000;
	dimm_offsetl = (DIMM_INFO + 0x08) & 0xffff;
	dimm_parameterl = 0;
	dimm_parameterh = 0;
	dimm_irq();

	request = dimm_read32(DIMM_INFO + 0x08);
	if (request & 1) {
		/* DIMM test of the BIOS */
		dimm_write32(DIMM_INFO + 0x08, request & ~1);
		dimm_write_string(DIMM_INFO + 0x100, "CHECKING DIMM BD");
		dimm_write_string(DIMM_INFO + 0x110, "DIMM0 - GOOD");
		dimm_write_string(DIMM_INFO + 0x120, "DIMM1 - GOOD");
		dimm_write_string(DIMM_INFO + 0x130, "--- COMPLETED---");
		dimm_write32(DIMM_INFO + 0x0c, 0x0102a264);
	} else if (request != 0) {
		dimm_write32(DIMM_INFO + 0x08, 0);
		dimm_write32(DIMM_INFO + 0x0c, 0x03170100);
	}
}

static void dimm_startup(void)
{
	UINT32 modules;
	int i;

	/*
	 * Bits 16-17 the size of the DIMM 0 (none, 128, 256, 512 MB), bit 29 set,
	 * bit 30 GD-ROM connected, the low bits the offset in MB of the DIMM buffers.
	 */
	if (gd_size == 0x20000000)
		modules = 3;
	else if (gd_size == 0x10000000)
		modules = 2;
	else
		modules = 1;
	dimm_write32(DIMM_INFO + 0x04, (modules << 16) | 0x60000000 | (gd_size >> 20));
	dimm_write32(DIMM_INFO + 0x0c, gd_firmware);
	for (i = 0; i < 4; ++i)
		dimm_write32(DIMM_INFO + 0x40 + i * 4, get_u32le(gd_serial + i * 4));

	/* set base address 0c000000 */
	dimm_command = 0x8600;
	dimm_offsetl = 0;
	dimm_parameterl = 0;
	dimm_parameterh = 0x0c00;
	dimm_irq();

	timer_adjust(dimm_timer, TIME_IN_SEC(1), 0, TIME_IN_SEC(1));
}

static void dimm_process(void)
{
	int group = (dimm_command >> 13) & 3;
	int cmd = (dimm_command >> 9) & 0xf;

	if (group == 0) {
		/* the other system commands are the replies of the NAOMI to the commands of the DIMM */
		if (cmd == 0xf)
			dimm_startup();
		return;
	}

	/* the network is not emulated */
	dimm_return(1, 0, 0xffffffff);
}

void naomi_gdrom_init(const UINT8* pic, const UINT8* serial)
{
	char name[128];
	UINT8 buffer[SECTOR_SIZE];
	UINT8 dir_sector[SECTOR_SIZE];
	UINT32 file_size;
	UINT64 key;
	int cdrom;
	int i;

	gd_serial = serial;

	/* firmware 3.17 for the only game that checks it, otherwise 1.02 */
	gd_firmware = strncmp(Machine->gamedrv->name, "vf4tuned", 8) == 0 ? 0x03170264 : 0x01020264;

	gd_network = 0;
	for (i = 0; i < sizeof(gd_network_table) / sizeof(gd_network_table[0]); ++i)
		if (strcmp(Machine->gamedrv->name, gd_network_table[i].name) == 0)
			gd_network = &gd_network_table[i];

	gd_ikaruga = strcmp(Machine->gamedrv->name, "ikaruga") == 0;

	gd_cdrom = cdrom_open(get_disk_handle(0));
	if (!gd_cdrom)
		fatalerror("GD-ROM: Cannot open the disk");
	add_exit_callback(gd_exit);

	/* name and key of the PIC binary */
	memset(name, 0, sizeof(name));
	for (i = 0; i < 7; ++i)
		name[i] = pic[0x7c0 + i * 2];
	for (i = 0; i < 7; ++i)
		name[i + 7] = pic[0x7e0 + i * 2];
	key = 0;
	for (i = 0; i < 7; ++i)
		key |= (UINT64)pic[0x780 + i * 2] << (56 - i * 8);
	key |= pic[0x7a0];

	/*
	 * The network flag of the PIC at 0x6ee is set also for the GD-ROM of
	 * Dragon Treasure, which has the program in the high density area as the
	 * other GD-ROMs, so the layout depends on the disc. The CD-ROMs of the
	 * network games have the program in the ROM directory or in the root.
	 */
	cdrom = !(cdrom_get_toc(gd_cdrom)->flags & CD_FLAG_GDROM);

	/* primary volume descriptor, the DIMM firmware starts from the high density area */
	gd_read((cdrom ? 0 : 45000) + 16, buffer, 1);
	/* path table */
	gd_read(get_u32le(buffer + 0x8c), buffer, 1);

	memset(dir_sector, 0, sizeof(dir_sector));
	if (!cdrom) {
		UINT32 file_start;

		/* root directory, the file named in the PIC names the program file */
		gd_read(get_u32le(buffer + 2), dir_sector, 1);
		file_start = find_file(name, dir_sector, &file_size);
		if (file_start && file_size == 0x100) {
			gd_read(file_start, buffer, 1);
			memset(name, 0, sizeof(name));
			memcpy(name, buffer + 0xc0, FILENAME_LENGTH - 1);
		}
	} else {
		/* the ROM directory with the ROM.BIN file, or the root directory, as in Flycast */
		UINT32 dir = get_u32le(buffer + 2);
		i = 0;
		while (i < SECTOR_SIZE && buffer[i] != 0) {
			if (buffer[i] == 3 && buffer[i + 8] == 'R' && buffer[i + 9] == 'O' && buffer[i + 10] == 'M') {
				dir = get_u32le(buffer + i + 2);
				strcpy(name, "ROM.BIN");
				break;
			}
			i += buffer[i] + 8 + (buffer[i] & 1);
		}
		gd_read(dir, dir_sector, 1);
	}

	gd_file_start = find_file(name, dir_sector, &file_size);
	/* the name in the PIC of mj1 is not on the disc, the first .BIN file is the program as in Flycast */
	if (!gd_file_start)
		gd_file_start = find_file("*.BIN", dir_sector, &file_size);
	if (!gd_file_start)
		fatalerror("GD-ROM: Could not find the file %s to decrypt", name);

	gd_file_sectors = (file_size + SECTOR_SIZE - 1) / SECTOR_SIZE;
	for (gd_size = SEGMENT_SIZE; gd_size < gd_file_sectors * SECTOR_SIZE; gd_size <<= 1)
		;

	/* the pages of the memory are committed only when the segments are loaded */
	gd_data = auto_malloc(gd_size);
	gd_loaded = auto_malloc(gd_size / SEGMENT_SIZE);
	memset(gd_loaded, 0, gd_size / SEGMENT_SIZE);

	des_generate_subkeys(FLIPENDIAN_INT64(key), gd_subkeys);

	dimm_timer = timer_alloc(dimm_tick);

	state_save_register_global(dimm_command);
	state_save_register_global(dimm_offsetl);
	state_save_register_global(dimm_parameterl);
	state_save_register_global(dimm_parameterh);
}

UINT32 naomi_gdrom_size(void)
{
	return gd_size;
}

UINT16 naomi_dimm_r(unsigned reg)
{
	switch (reg) {
	case 0 : return dimm_command;
	case 1 : return dimm_offsetl;
	case 2 : return dimm_parameterl;
	case 3 : return dimm_parameterh;
	case 4 : return (dc_sysctrl[SB_ISTEXT] & IST_EXT_DIMM) ? 0x011 : 0x111;
	}
	return 0xffff;
}

void naomi_dimm_w(unsigned reg, UINT16 data)
{
	switch (reg) {
	case 0 : dimm_command = data; break;
	case 1 : dimm_offsetl = data; break;
	case 2 : dimm_parameterl = data; break;
	case 3 : dimm_parameterh = data; break;
	case 4 :
		/* the write of 0 in the bit 8 is ignored, as in Flycast */
		if (data & 0x100) {
			dc_sysctrl[SB_ISTEXT] &= ~IST_EXT_DIMM;
			dc_update_interrupts();
		}
		if (!(data & 1))
			dimm_process();
		break;
	}
}

void naomi_gdrom_reset(void)
{
	dimm_command = 0;
	dimm_offsetl = 0;
	dimm_parameterl = 0;
	dimm_parameterh = 0;
	timer_adjust(dimm_timer, TIME_NEVER, 0, TIME_NEVER);
}

