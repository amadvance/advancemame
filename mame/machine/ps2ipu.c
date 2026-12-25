// license:BSD-2-Clause
// copyright-holders:Jean-Philip Desjardins, Andrea Mazzoleni
/*
 * PlayStation 2 image processing unit.
 *
 * It decodes the macroblocks of the MPEG-2 streams, and it converts them in RGB. The
 * motion compensation is done by the CPU.
 *
 * The commands run immediately until they need more input, or until the output is not
 * accepted. All of them can be suspended at each code of the stream.
 */

/*
 * Differences from MAME:
 *
 * MAME doesn't emulate this device. It's derived from the Play! emulator, with a
 * decoder of the codes using lookup tables, and an integer transform.
 */

#include "driver.h"
#include "ps2.h"

#define IPU_CMD 0x00
#define IPU_CTRL 0x10
#define IPU_BP 0x20
#define IPU_TOP 0x30

#define IPU_BUSY 0x80000000
#define CTRL_ECD 0x00004000 /* error in the stream */
#define CTRL_SCD 0x00008000 /* start code found */
#define CTRL_RESET 0x40000000
#define CTRL_MASK 0x3fff0000
#define CTRL_MPEG1 0x00800000
#define CTRL_QST 0x00400000 /* not linear quantiser scale */
#define CTRL_IVF 0x00200000 /* second table for the intra blocks */
#define CTRL_AS 0x00100000 /* alternate scan */

/* number of the commands, in the last four bits of the register */
enum {
	COMMAND_BCLR,
	COMMAND_IDEC,
	COMMAND_BDEC,
	COMMAND_VDEC,
	COMMAND_FDEC,
	COMMAND_SETIQ,
	COMMAND_SETVQ,
	COMMAND_CSC,
	COMMAND_PACK,
	COMMAND_SETTH
};

/* result of the decoding */
enum {
	IPU_OK,
	IPU_WAIT, /* not enough data, or output not accepted */
	IPU_ERROR,
	IPU_START_CODE
};

#define TYPE_QUANT 0x10 /* macroblock type with a new scale */

#define FIFO_QUADS 8
#define BLOCK_MAX 6
#define OUTPUT_QUADS 64 /* a RGB32 macroblock */
#define IDEC_DELAY 1000 /* clocks */

/**
 * Code with a variable length.
 */
struct vlc_code {
	UINT16 code;
	UINT16 length;
	UINT16 value;
};

#define COEFFICIENT_ESCAPE 0xffff
#define COEFFICIENT_END 0xfffe
#define RUN_LEVEL(run, level) ((run) << 8 | (level))

/* macroblock address increment, with the stuffing and the escape */
static const struct vlc_code code_address_increment[] = {
	{ 0x1, 1, 0x1 }, { 0x3, 3, 0x2 }, { 0x2, 3, 0x3 }, { 0x3, 4, 0x4 }, { 0x2, 4, 0x5 }, { 0x3, 5, 0x6 }, { 0x2, 5, 0x7 }, { 0x7, 7, 0x8 },
	{ 0x6, 7, 0x9 }, { 0xb, 8, 0xa }, { 0xa, 8, 0xb }, { 0x9, 8, 0xc }, { 0x8, 8, 0xd }, { 0x7, 8, 0xe }, { 0x6, 8, 0xf }, { 0x17, 10, 0x10 },
	{ 0x16, 10, 0x11 }, { 0x15, 10, 0x12 }, { 0x14, 10, 0x13 }, { 0x13, 10, 0x14 }, { 0x12, 10, 0x15 }, { 0x23, 11, 0x16 }, { 0x22, 11, 0x17 }, { 0x21, 11, 0x18 },
	{ 0x20, 11, 0x19 }, { 0x1f, 11, 0x1a }, { 0x1e, 11, 0x1b }, { 0x1d, 11, 0x1c }, { 0x1c, 11, 0x1d }, { 0x1b, 11, 0x1e }, { 0x1a, 11, 0x1f }, { 0x19, 11, 0x20 },
	{ 0x18, 11, 0x21 }, { 0xf, 11, 0x22 }, { 0x8, 11, 0x23 }
};

/* macroblock type, for the three types of picture */
static const struct vlc_code code_type_i[] = {
	{ 0x1, 1, 0x1 }, { 0x1, 2, 0x11 }
};

static const struct vlc_code code_type_p[] = {
	{ 0x1, 1, 0xa }, { 0x1, 2, 0x2 }, { 0x1, 3, 0x8 }, { 0x3, 5, 0x1 }, { 0x2, 5, 0x1a }, { 0x1, 5, 0x12 }, { 0x1, 6, 0x11 }
};

static const struct vlc_code code_type_b[] = {
	{ 0x2, 2, 0xc }, { 0x3, 2, 0xe }, { 0x2, 3, 0x4 }, { 0x3, 3, 0x6 }, { 0x2, 4, 0x8 }, { 0x3, 4, 0xa }, { 0x3, 5, 0x1 }, { 0x2, 5, 0x1e },
	{ 0x3, 6, 0x1a }, { 0x2, 6, 0x16 }, { 0x1, 6, 0x11 }
};

/* motion vectors */
static const struct vlc_code code_motion[] = {
	{ 0x1, 1, 0x0 }, { 0x2, 3, 0x1 }, { 0x3, 3, 0xffff }, { 0x2, 4, 0x2 }, { 0x3, 4, 0xfffe }, { 0x2, 5, 0x3 }, { 0x3, 5, 0xfffd }, { 0x6, 7, 0x4 },
	{ 0x7, 7, 0xfffc }, { 0xa, 8, 0x5 }, { 0xb, 8, 0xfffb }, { 0x8, 8, 0x6 }, { 0x9, 8, 0xfffa }, { 0x6, 8, 0x7 }, { 0x7, 8, 0xfff9 }, { 0x16, 10, 0x8 },
	{ 0x17, 10, 0xfff8 }, { 0x14, 10, 0x9 }, { 0x15, 10, 0xfff7 }, { 0x12, 10, 0xa }, { 0x13, 10, 0xfff6 }, { 0x22, 11, 0xb }, { 0x23, 11, 0xfff5 }, { 0x20, 11, 0xc },
	{ 0x21, 11, 0xfff4 }, { 0x1e, 11, 0xd }, { 0x1f, 11, 0xfff3 }, { 0x1c, 11, 0xe }, { 0x1d, 11, 0xfff2 }, { 0x1a, 11, 0xf }, { 0x1b, 11, 0xfff1 }, { 0x18, 11, 0x10 },
	{ 0x19, 11, 0xfff0 }
};

static const struct vlc_code code_dual_prime[] = {
	{ 0x0, 1, 0x0 }, { 0x2, 2, 0x1 }, { 0x3, 2, 0xffff }
};

/* blocks present in the macroblock */
static const struct vlc_code code_block_pattern[] = {
	{ 0x7, 3, 0x3c }, { 0xd, 4, 0x4 }, { 0xc, 4, 0x8 }, { 0xb, 4, 0x10 }, { 0xa, 4, 0x20 }, { 0x13, 5, 0xc }, { 0x12, 5, 0x30 }, { 0x11, 5, 0x14 },
	{ 0x10, 5, 0x28 }, { 0xf, 5, 0x1c }, { 0xe, 5, 0x2c }, { 0xd, 5, 0x34 }, { 0xc, 5, 0x38 }, { 0xb, 5, 0x1 }, { 0xa, 5, 0x3d }, { 0x9, 5, 0x2 },
	{ 0x8, 5, 0x3e }, { 0xf, 6, 0x18 }, { 0xe, 6, 0x24 }, { 0xd, 6, 0x3 }, { 0xc, 6, 0x3f }, { 0x17, 7, 0x5 }, { 0x16, 7, 0x9 }, { 0x15, 7, 0x11 },
	{ 0x14, 7, 0x21 }, { 0x13, 7, 0x6 }, { 0x12, 7, 0xa }, { 0x11, 7, 0x12 }, { 0x10, 7, 0x22 }, { 0x1f, 8, 0x7 }, { 0x1e, 8, 0xb }, { 0x1d, 8, 0x13 },
	{ 0x1c, 8, 0x23 }, { 0x1b, 8, 0xd }, { 0x1a, 8, 0x31 }, { 0x19, 8, 0x15 }, { 0x18, 8, 0x29 }, { 0x17, 8, 0xe }, { 0x16, 8, 0x32 }, { 0x15, 8, 0x16 },
	{ 0x14, 8, 0x2a }, { 0x13, 8, 0xf }, { 0x12, 8, 0x33 }, { 0x11, 8, 0x17 }, { 0x10, 8, 0x2b }, { 0xf, 8, 0x19 }, { 0xe, 8, 0x25 }, { 0xd, 8, 0x1a },
	{ 0xc, 8, 0x26 }, { 0xb, 8, 0x1d }, { 0xa, 8, 0x2d }, { 0x9, 8, 0x35 }, { 0x8, 8, 0x39 }, { 0x7, 8, 0x1e }, { 0x6, 8, 0x2e }, { 0x5, 8, 0x36 },
	{ 0x4, 8, 0x3a }, { 0x7, 9, 0x1f }, { 0x6, 9, 0x2f }, { 0x5, 9, 0x37 }, { 0x4, 9, 0x3b }, { 0x3, 9, 0x1b }, { 0x2, 9, 0x27 }, { 0x1, 9, 0x0 }
};

/* size of the difference of the first coefficient */
static const struct vlc_code code_dc_luminance[] = {
	{ 0x0, 2, 0x1 }, { 0x1, 2, 0x2 }, { 0x4, 3, 0x0 }, { 0x5, 3, 0x3 }, { 0x6, 3, 0x4 }, { 0xe, 4, 0x5 }, { 0x1e, 5, 0x6 }, { 0x3e, 6, 0x7 },
	{ 0x7e, 7, 0x8 }, { 0xfe, 8, 0x9 }, { 0x1fe, 9, 0xa }, { 0x1ff, 9, 0xb }
};

static const struct vlc_code code_dc_chrominance[] = {
	{ 0x0, 2, 0x0 }, { 0x1, 2, 0x1 }, { 0x2, 2, 0x2 }, { 0x6, 3, 0x3 }, { 0xe, 4, 0x4 }, { 0x1e, 5, 0x5 }, { 0x3e, 6, 0x6 }, { 0x7e, 7, 0x7 },
	{ 0xfe, 8, 0x8 }, { 0x1fe, 9, 0x9 }, { 0x3fe, 10, 0xa }, { 0x3ff, 10, 0xb }
};

/* run and level of the coefficients, without the sign */
static const struct vlc_code code_coefficient_0[] = {
	{ 0x2, 2, COEFFICIENT_END },
	{ 0x3, 2, RUN_LEVEL(0, 1) }, { 0x3, 3, RUN_LEVEL(1, 1) }, { 0x4, 4, RUN_LEVEL(0, 2) }, { 0x5, 4, RUN_LEVEL(2, 1) }, { 0x5, 5, RUN_LEVEL(0, 3) }, { 0x7, 5, RUN_LEVEL(3, 1) },
	{ 0x6, 5, RUN_LEVEL(4, 1) }, { 0x6, 6, RUN_LEVEL(1, 2) }, { 0x7, 6, RUN_LEVEL(5, 1) }, { 0x5, 6, RUN_LEVEL(6, 1) }, { 0x4, 6, RUN_LEVEL(7, 1) }, { 0x1, 6, COEFFICIENT_ESCAPE },
	{ 0x6, 7, RUN_LEVEL(0, 4) }, { 0x4, 7, RUN_LEVEL(2, 2) }, { 0x7, 7, RUN_LEVEL(8, 1) }, { 0x5, 7, RUN_LEVEL(9, 1) }, { 0x26, 8, RUN_LEVEL(0, 5) }, { 0x21, 8, RUN_LEVEL(0, 6) },
	{ 0x25, 8, RUN_LEVEL(1, 3) }, { 0x24, 8, RUN_LEVEL(3, 2) }, { 0x27, 8, RUN_LEVEL(10, 1) }, { 0x23, 8, RUN_LEVEL(11, 1) }, { 0x22, 8, RUN_LEVEL(12, 1) }, { 0x20, 8, RUN_LEVEL(13, 1) },
	{ 0xa, 10, RUN_LEVEL(0, 7) }, { 0xc, 10, RUN_LEVEL(1, 4) }, { 0xb, 10, RUN_LEVEL(2, 3) }, { 0xf, 10, RUN_LEVEL(4, 2) }, { 0x9, 10, RUN_LEVEL(5, 2) }, { 0xe, 10, RUN_LEVEL(14, 1) },
	{ 0xd, 10, RUN_LEVEL(15, 1) }, { 0x8, 10, RUN_LEVEL(16, 1) }, { 0x1d, 12, RUN_LEVEL(0, 8) }, { 0x18, 12, RUN_LEVEL(0, 9) }, { 0x13, 12, RUN_LEVEL(0, 10) }, { 0x10, 12, RUN_LEVEL(0, 11) },
	{ 0x1b, 12, RUN_LEVEL(1, 5) }, { 0x14, 12, RUN_LEVEL(2, 4) }, { 0x1c, 12, RUN_LEVEL(3, 3) }, { 0x12, 12, RUN_LEVEL(4, 3) }, { 0x1e, 12, RUN_LEVEL(6, 2) }, { 0x15, 12, RUN_LEVEL(7, 2) },
	{ 0x11, 12, RUN_LEVEL(8, 2) }, { 0x1f, 12, RUN_LEVEL(17, 1) }, { 0x1a, 12, RUN_LEVEL(18, 1) }, { 0x19, 12, RUN_LEVEL(19, 1) }, { 0x17, 12, RUN_LEVEL(20, 1) }, { 0x16, 12, RUN_LEVEL(21, 1) },
	{ 0x1a, 13, RUN_LEVEL(0, 12) }, { 0x19, 13, RUN_LEVEL(0, 13) }, { 0x18, 13, RUN_LEVEL(0, 14) }, { 0x17, 13, RUN_LEVEL(0, 15) }, { 0x16, 13, RUN_LEVEL(1, 6) }, { 0x15, 13, RUN_LEVEL(1, 7) },
	{ 0x14, 13, RUN_LEVEL(2, 5) }, { 0x13, 13, RUN_LEVEL(3, 4) }, { 0x12, 13, RUN_LEVEL(5, 3) }, { 0x11, 13, RUN_LEVEL(9, 2) }, { 0x10, 13, RUN_LEVEL(10, 2) }, { 0x1f, 13, RUN_LEVEL(22, 1) },
	{ 0x1e, 13, RUN_LEVEL(23, 1) }, { 0x1d, 13, RUN_LEVEL(24, 1) }, { 0x1c, 13, RUN_LEVEL(25, 1) }, { 0x1b, 13, RUN_LEVEL(26, 1) }, { 0x1f, 14, RUN_LEVEL(0, 16) }, { 0x1e, 14, RUN_LEVEL(0, 17) },
	{ 0x1d, 14, RUN_LEVEL(0, 18) }, { 0x1c, 14, RUN_LEVEL(0, 19) }, { 0x1b, 14, RUN_LEVEL(0, 20) }, { 0x1a, 14, RUN_LEVEL(0, 21) }, { 0x19, 14, RUN_LEVEL(0, 22) }, { 0x18, 14, RUN_LEVEL(0, 23) },
	{ 0x17, 14, RUN_LEVEL(0, 24) }, { 0x16, 14, RUN_LEVEL(0, 25) }, { 0x15, 14, RUN_LEVEL(0, 26) }, { 0x14, 14, RUN_LEVEL(0, 27) }, { 0x13, 14, RUN_LEVEL(0, 28) }, { 0x12, 14, RUN_LEVEL(0, 29) },
	{ 0x11, 14, RUN_LEVEL(0, 30) }, { 0x10, 14, RUN_LEVEL(0, 31) }, { 0x18, 15, RUN_LEVEL(0, 32) }, { 0x17, 15, RUN_LEVEL(0, 33) }, { 0x16, 15, RUN_LEVEL(0, 34) }, { 0x15, 15, RUN_LEVEL(0, 35) },
	{ 0x14, 15, RUN_LEVEL(0, 36) }, { 0x13, 15, RUN_LEVEL(0, 37) }, { 0x12, 15, RUN_LEVEL(0, 38) }, { 0x11, 15, RUN_LEVEL(0, 39) }, { 0x10, 15, RUN_LEVEL(0, 40) }, { 0x1f, 15, RUN_LEVEL(1, 8) },
	{ 0x1e, 15, RUN_LEVEL(1, 9) }, { 0x1d, 15, RUN_LEVEL(1, 10) }, { 0x1c, 15, RUN_LEVEL(1, 11) }, { 0x1b, 15, RUN_LEVEL(1, 12) }, { 0x1a, 15, RUN_LEVEL(1, 13) }, { 0x19, 15, RUN_LEVEL(1, 14) },
	{ 0x13, 16, RUN_LEVEL(1, 15) }, { 0x12, 16, RUN_LEVEL(1, 16) }, { 0x11, 16, RUN_LEVEL(1, 17) }, { 0x10, 16, RUN_LEVEL(1, 18) }, { 0x14, 16, RUN_LEVEL(6, 3) }, { 0x1a, 16, RUN_LEVEL(11, 2) },
	{ 0x19, 16, RUN_LEVEL(12, 2) }, { 0x18, 16, RUN_LEVEL(13, 2) }, { 0x17, 16, RUN_LEVEL(14, 2) }, { 0x16, 16, RUN_LEVEL(15, 2) }, { 0x15, 16, RUN_LEVEL(16, 2) }, { 0x1f, 16, RUN_LEVEL(27, 1) },
	{ 0x1e, 16, RUN_LEVEL(28, 1) }, { 0x1d, 16, RUN_LEVEL(29, 1) }, { 0x1c, 16, RUN_LEVEL(30, 1) }, { 0x1b, 16, RUN_LEVEL(31, 1) }
};

static const struct vlc_code code_coefficient_1[] = {
	{ 0x6, 4, COEFFICIENT_END },
	{ 0x2, 2, RUN_LEVEL(0, 1) }, { 0x2, 3, RUN_LEVEL(1, 1) }, { 0x6, 3, RUN_LEVEL(0, 2) }, { 0x7, 4, RUN_LEVEL(0, 3) }, { 0x5, 5, RUN_LEVEL(2, 1) }, { 0x7, 5, RUN_LEVEL(3, 1) },
	{ 0x6, 5, RUN_LEVEL(1, 2) }, { 0x1c, 5, RUN_LEVEL(0, 4) }, { 0x1d, 5, RUN_LEVEL(0, 5) }, { 0x6, 6, RUN_LEVEL(4, 1) }, { 0x7, 6, RUN_LEVEL(5, 1) }, { 0x5, 6, RUN_LEVEL(0, 6) },
	{ 0x4, 6, RUN_LEVEL(0, 7) }, { 0x1, 6, COEFFICIENT_ESCAPE }, { 0x79, 7, RUN_LEVEL(1, 3) }, { 0x7a, 7, RUN_LEVEL(10, 1) }, { 0x7, 7, RUN_LEVEL(2, 2) }, { 0x5, 7, RUN_LEVEL(8, 1) },
	{ 0x78, 7, RUN_LEVEL(9, 1) }, { 0x6, 7, RUN_LEVEL(6, 1) }, { 0x4, 7, RUN_LEVEL(7, 1) }, { 0x7b, 7, RUN_LEVEL(0, 8) }, { 0x7c, 7, RUN_LEVEL(0, 9) }, { 0x26, 8, RUN_LEVEL(3, 2) },
	{ 0x21, 8, RUN_LEVEL(11, 1) }, { 0x25, 8, RUN_LEVEL(12, 1) }, { 0x24, 8, RUN_LEVEL(13, 1) }, { 0x27, 8, RUN_LEVEL(1, 4) }, { 0xfc, 8, RUN_LEVEL(2, 3) }, { 0xfd, 8, RUN_LEVEL(4, 2) },
	{ 0xfa, 8, RUN_LEVEL(0, 12) }, { 0xfb, 8, RUN_LEVEL(0, 13) }, { 0xfe, 8, RUN_LEVEL(0, 14) }, { 0xff, 8, RUN_LEVEL(0, 15) }, { 0x23, 8, RUN_LEVEL(0, 10) }, { 0x22, 8, RUN_LEVEL(0, 11) },
	{ 0x20, 8, RUN_LEVEL(1, 5) }, { 0x4, 9, RUN_LEVEL(5, 2) }, { 0x5, 9, RUN_LEVEL(14, 1) }, { 0x7, 9, RUN_LEVEL(15, 1) }, { 0xd, 10, RUN_LEVEL(16, 1) }, { 0xc, 10, RUN_LEVEL(2, 4) },
	{ 0x1c, 12, RUN_LEVEL(3, 3) }, { 0x12, 12, RUN_LEVEL(4, 3) }, { 0x1e, 12, RUN_LEVEL(6, 2) }, { 0x15, 12, RUN_LEVEL(7, 2) }, { 0x11, 12, RUN_LEVEL(8, 2) }, { 0x1f, 12, RUN_LEVEL(17, 1) },
	{ 0x1a, 12, RUN_LEVEL(18, 1) }, { 0x19, 12, RUN_LEVEL(19, 1) }, { 0x17, 12, RUN_LEVEL(20, 1) }, { 0x16, 12, RUN_LEVEL(21, 1) }, { 0x16, 13, RUN_LEVEL(1, 6) }, { 0x15, 13, RUN_LEVEL(1, 7) },
	{ 0x14, 13, RUN_LEVEL(2, 5) }, { 0x13, 13, RUN_LEVEL(3, 4) }, { 0x12, 13, RUN_LEVEL(5, 3) }, { 0x11, 13, RUN_LEVEL(9, 2) }, { 0x10, 13, RUN_LEVEL(10, 2) }, { 0x1f, 13, RUN_LEVEL(22, 1) },
	{ 0x1e, 13, RUN_LEVEL(23, 1) }, { 0x1d, 13, RUN_LEVEL(24, 1) }, { 0x1c, 13, RUN_LEVEL(25, 1) }, { 0x1b, 13, RUN_LEVEL(26, 1) }, { 0x1f, 14, RUN_LEVEL(0, 16) }, { 0x1e, 14, RUN_LEVEL(0, 17) },
	{ 0x1d, 14, RUN_LEVEL(0, 18) }, { 0x1c, 14, RUN_LEVEL(0, 19) }, { 0x1b, 14, RUN_LEVEL(0, 20) }, { 0x1a, 14, RUN_LEVEL(0, 21) }, { 0x19, 14, RUN_LEVEL(0, 22) }, { 0x18, 14, RUN_LEVEL(0, 23) },
	{ 0x17, 14, RUN_LEVEL(0, 24) }, { 0x16, 14, RUN_LEVEL(0, 25) }, { 0x15, 14, RUN_LEVEL(0, 26) }, { 0x14, 14, RUN_LEVEL(0, 27) }, { 0x13, 14, RUN_LEVEL(0, 28) }, { 0x12, 14, RUN_LEVEL(0, 29) },
	{ 0x11, 14, RUN_LEVEL(0, 30) }, { 0x10, 14, RUN_LEVEL(0, 31) }, { 0x18, 15, RUN_LEVEL(0, 32) }, { 0x17, 15, RUN_LEVEL(0, 33) }, { 0x16, 15, RUN_LEVEL(0, 34) }, { 0x15, 15, RUN_LEVEL(0, 35) },
	{ 0x14, 15, RUN_LEVEL(0, 36) }, { 0x13, 15, RUN_LEVEL(0, 37) }, { 0x12, 15, RUN_LEVEL(0, 38) }, { 0x11, 15, RUN_LEVEL(0, 39) }, { 0x10, 15, RUN_LEVEL(0, 40) }, { 0x1f, 15, RUN_LEVEL(1, 8) },
	{ 0x1e, 15, RUN_LEVEL(1, 9) }, { 0x1d, 15, RUN_LEVEL(1, 10) }, { 0x1c, 15, RUN_LEVEL(1, 11) }, { 0x1b, 15, RUN_LEVEL(1, 12) }, { 0x1a, 15, RUN_LEVEL(1, 13) }, { 0x19, 15, RUN_LEVEL(1, 14) },
	{ 0x13, 16, RUN_LEVEL(1, 15) }, { 0x12, 16, RUN_LEVEL(1, 16) }, { 0x11, 16, RUN_LEVEL(1, 17) }, { 0x10, 16, RUN_LEVEL(1, 18) }, { 0x14, 16, RUN_LEVEL(6, 3) }, { 0x1a, 16, RUN_LEVEL(11, 2) },
	{ 0x19, 16, RUN_LEVEL(12, 2) }, { 0x18, 16, RUN_LEVEL(13, 2) }, { 0x17, 16, RUN_LEVEL(14, 2) }, { 0x16, 16, RUN_LEVEL(15, 2) }, { 0x15, 16, RUN_LEVEL(16, 2) }, { 0x1f, 16, RUN_LEVEL(27, 1) },
	{ 0x1e, 16, RUN_LEVEL(28, 1) }, { 0x1d, 16, RUN_LEVEL(29, 1) }, { 0x1c, 16, RUN_LEVEL(30, 1) }, { 0x1b, 16, RUN_LEVEL(31, 1) }
};

enum {
	TABLE_ADDRESS_INCREMENT,
	TABLE_TYPE_I,
	TABLE_TYPE_P,
	TABLE_TYPE_B,
	TABLE_MOTION,
	TABLE_DUAL_PRIME,
	TABLE_BLOCK_PATTERN,
	TABLE_DC_LUMINANCE,
	TABLE_DC_CHROMINANCE,
	TABLE_COEFFICIENT_0,
	TABLE_COEFFICIENT_1,
	TABLE_MAX
};

#define CODES(table) { table, sizeof(table) / sizeof(table[0]) }

static const struct {
	const struct vlc_code* code;
	int count;
} vlc_source[TABLE_MAX] = {
	CODES(code_address_increment),
	CODES(code_type_i),
	CODES(code_type_p),
	CODES(code_type_b),
	CODES(code_motion),
	CODES(code_dual_prime),
	CODES(code_block_pattern),
	CODES(code_dc_luminance),
	CODES(code_dc_chrominance),
	CODES(code_coefficient_0),
	CODES(code_coefficient_1)
};

/*
 * Lookup tables in two levels of 8 bits. An entry has the length in the low 8 bits, and
 * the value in the high 16. With a zero length the value is the second level table.
 */
#define VLC_INVALID 0xff
#define VLC_MAX 64

static UINT32 vlc_lookup[VLC_MAX][256];

/* position in the block for each index in the stream */
static UINT8 scan_table[2][64];

static const UINT8 zigzag_index[64] = {
	0, 1, 5, 6, 14, 15, 27, 28,
	2, 4, 7, 13, 16, 26, 29, 42,
	3, 8, 12, 17, 25, 30, 41, 43,
	9, 11, 18, 24, 31, 40, 44, 53,
	10, 19, 23, 32, 39, 45, 52, 54,
	20, 22, 33, 38, 46, 51, 55, 60,
	21, 34, 37, 47, 50, 56, 59, 61,
	35, 36, 48, 49, 57, 58, 62, 63
};

static const UINT8 alternate_index[64] = {
	0, 4, 6, 20, 22, 36, 38, 52,
	1, 5, 7, 21, 23, 37, 39, 53,
	2, 8, 19, 24, 34, 40, 50, 54,
	3, 9, 18, 25, 35, 41, 51, 55,
	10, 17, 26, 30, 42, 46, 56, 60,
	11, 16, 27, 31, 43, 47, 57, 61,
	12, 15, 28, 32, 44, 48, 58, 62,
	13, 14, 29, 33, 45, 49, 59, 63
};

static const UINT8 quantiser_scale[32] = {
	0, 1, 2, 3, 4, 5, 6, 7,
	8, 10, 12, 14, 16, 18, 20, 22,
	24, 28, 32, 36, 40, 44, 48, 52,
	56, 64, 72, 80, 88, 96, 104, 112
};

static const UINT8 default_intra_weight[64] = {
	8, 16, 19, 22, 26, 27, 29, 34,
	16, 16, 22, 24, 27, 29, 34, 37,
	19, 22, 26, 27, 29, 34, 34, 38,
	22, 22, 26, 27, 29, 34, 37, 40,
	22, 26, 27, 29, 32, 35, 40, 48,
	26, 27, 29, 32, 35, 40, 48, 58,
	26, 27, 29, 34, 38, 46, 56, 69,
	27, 29, 35, 38, 46, 56, 69, 83
};

static struct ipu_state {
	UINT32 ctrl;
	UINT32 command;
	UINT32 last; /* number of the last command */
	UINT32 result;
	UINT32 busy;
	UINT32 delayed; /* the start of the command is delayed */
	UINT32 step; /* position in the command */
	UINT32 count; /* elements or macroblocks processed */
	UINT32 threshold[2];

	/* input FIFO */
	UINT32 position; /* in bits */
	UINT32 quads;

	/* output not yet accepted */
	UINT32 output_first;
	UINT32 output_count;

	/* macroblock */
	UINT32 intra;
	UINT32 field;
	UINT32 scale;
	UINT32 pattern;
	UINT32 block; /* blocks completed */
	UINT32 index; /* coefficients completed in the block */
	UINT32 sum; /* of the coefficients */
	INT32 predictor[3]; /* first coefficient of the previous block of the channel */

	/* read by the CSC and PACK commands */
	UINT32 bytes;
} ipu;

/* more space than needed, to always read 8 bytes */
static UINT8 ipu_fifo[(FIFO_QUADS + 1) * 16];
static r5900_quad ipu_output[OUTPUT_QUADS];
static INT16 ipu_block[BLOCK_MAX][64];
static UINT8 ipu_pixel[1024];
static UINT8 ipu_weight[2][64]; /* intra and not intra */
static UINT16 ipu_clut[16];

static int ipu_receiving; /* the input is already provided by the caller */
static mame_timer* ipu_timer;

/*
 * Input.
 */

static inline UINT32 fifo_available(void)
{
	UINT32 bits = ipu.quads * 128;

	/* the position can be set before receiving the data */
	return bits > ipu.position ? bits - ipu.position : 0;
}

/**
 * Get the next 32 bits. The ones over the available size are undefined.
 */
static inline UINT32 fifo_peek(void)
{
	const UINT8* data = ipu_fifo + (ipu.position >> 3);
	UINT32 high = (UINT32)data[0] << 24 | data[1] << 16 | data[2] << 8 | data[3];
	UINT32 bit = ipu.position & 7;

	return bit ? high << bit | data[4] >> (8 - bit) : high;
}

static inline int fifo_skip(UINT32 bits)
{
	if (fifo_available() < bits)
		return IPU_WAIT;

	ipu.position += bits;

	return IPU_OK;
}

/**
 * Remove the quadwords already used.
 */
static void fifo_compact(void)
{
	UINT32 used = MIN(ipu.position / 128, ipu.quads);

	if (used) {
		ipu.quads -= used;
		ipu.position -= used * 128;
		memmove(ipu_fifo, ipu_fifo + used * 16, ipu.quads * 16);
	}
}

/**
 * Decode a code without consuming it.
 */
static inline UINT32 vlc_get(int table, UINT32 bits)
{
	UINT32 entry = vlc_lookup[table][bits >> 24];

	if (!(entry & 0xff))
		entry = vlc_lookup[entry >> 16][(bits >> 16) & 0xff];

	return entry;
}

static int vlc_error(void)
{
	/* the missing bits can make the code invalid */
	return fifo_available() < 16 ? IPU_WAIT : IPU_ERROR;
}

static int vlc_read(int table, UINT32* value)
{
	UINT32 entry = vlc_get(table, fifo_peek());
	UINT32 length = entry & 0xff;

	if (length == VLC_INVALID)
		return vlc_error();
	*value = entry >> 16;

	return fifo_skip(length);
}

/*
 * Output.
 */

/**
 * Send the output to the DMA. Return the number of quadwords not accepted.
 */
static UINT32 output_flush(void)
{
	while (ipu.output_count) {
		UINT32 run = ps2_dma_ipu_write(ipu_output + ipu.output_first, ipu.output_count);
		if (!run)
			break;
		ipu.output_first += run;
		ipu.output_count -= run;
	}

	return ipu.output_count;
}

static void output_set(UINT32 quads)
{
	ipu.output_first = 0;
	ipu.output_count = quads;
}

/*
 * Blocks.
 */

/* sqrt(2) * cos(n * pi / 16) */
#define C1 2841
#define C2 2676
#define C3 2408
#define C5 1609
#define C6 1108
#define C7 565

/**
 * Inverse transform of eight lines, transposing them.
 */
static void idct_pass(INT32* d, const INT32* s, int shift)
{
	INT32 round = 1 << (shift - 1);
	int i;

	for (i = 0; i < 8; ++i) {
		INT32 x0 = s[i] * 2048 + round, x1 = s[8 + i], x2 = s[16 + i], x3 = s[24 + i];
		INT32 x4 = s[32 + i] * 2048, x5 = s[40 + i], x6 = s[48 + i], x7 = s[56 + i];
		INT32 e0 = x0 + x4;
		INT32 e1 = x0 - x4;
		INT32 e2 = x2 * C2 + x6 * C6;
		INT32 e3 = x2 * C6 - x6 * C2;
		INT32 o0 = x1 * C1 + x3 * C3 + x5 * C5 + x7 * C7;
		INT32 o1 = x1 * C3 - x3 * C7 - x5 * C1 - x7 * C5;
		INT32 o2 = x1 * C5 - x3 * C1 + x5 * C7 + x7 * C3;
		INT32 o3 = x1 * C7 - x3 * C5 + x5 * C3 - x7 * C1;

		d[i * 8 + 0] = (e0 + e2 + o0) >> shift;
		d[i * 8 + 7] = (e0 + e2 - o0) >> shift;
		d[i * 8 + 1] = (e1 + e3 + o1) >> shift;
		d[i * 8 + 6] = (e1 + e3 - o1) >> shift;
		d[i * 8 + 2] = (e1 - e3 + o2) >> shift;
		d[i * 8 + 5] = (e1 - e3 - o2) >> shift;
		d[i * 8 + 3] = (e0 - e2 + o3) >> shift;
		d[i * 8 + 4] = (e0 - e2 - o3) >> shift;
	}
}

/**
 * Complete a block with the inverse transform.
 */
static void block_transform(INT16* block)
{
	INT32 low = ipu.intra ? 0 : -256;
	INT32 a[64], b[64];
	int i;

	if (ipu.index <= 1) {
		/* only the first coefficient, or nothing */
		INT32 value = (block[0] + 4) >> 3;
		value = value < low ? low : value > 255 ? 255 : value;
		for (i = 0; i < 64; ++i)
			block[i] = value;
		return;
	}

	for (i = 0; i < 64; ++i)
		a[i] = block[i];
	idct_pass(b, a, 8);
	idct_pass(a, b, 17);
	for (i = 0; i < 64; ++i)
		block[i] = a[i] < low ? low : a[i] > 255 ? 255 : a[i];
}

/**
 * Read the first coefficient of an intra block, coded as the difference from the previous one.
 */
static int block_read_dc(INT16* block, int channel)
{
	UINT32 bits = fifo_peek();
	UINT32 entry = vlc_get(channel ? TABLE_DC_CHROMINANCE : TABLE_DC_LUMINANCE, bits);
	UINT32 length = entry & 0xff;
	UINT32 size = entry >> 16;
	INT32 difference = 0;

	if (length == VLC_INVALID)
		return vlc_error();
	if (fifo_skip(length + size) != IPU_OK)
		return IPU_WAIT;

	if (size) {
		difference = (bits << length) >> (32 - size);
		if (difference < 1 << (size - 1))
			difference -= (1 << size) - 1;
	}

	ipu.predictor[channel] += difference;
	block[0] = ipu.predictor[channel] * (8 >> ((ipu.ctrl >> 16) & 3));
	ipu.sum = block[0];
	ipu.index = 1;

	return IPU_OK;
}

/**
 * Read the coefficients of a block, and dequantise them.
 */
static int block_read(INT16* block, int channel)
{
	const UINT8* scan = scan_table[(ipu.ctrl & CTRL_AS) != 0];
	const UINT8* weight = ipu_weight[!ipu.intra];
	int table = (ipu.intra && (ipu.ctrl & CTRL_IVF)) ? TABLE_COEFFICIENT_1 : TABLE_COEFFICIENT_0;
	int mpeg1 = (ipu.ctrl & CTRL_MPEG1) != 0;
	INT32 scale = (ipu.ctrl & CTRL_QST) ? quantiser_scale[ipu.scale] : ipu.scale * 2;

	if (ipu.index == 0 && ipu.intra) {
		int result = block_read_dc(block, channel);
		if (result != IPU_OK)
			return result;
	}

	while (1) {
		UINT32 bits = fifo_peek();
		UINT32 entry, length, run;
		INT32 level, sign;

		if (ipu.index == 0 && (bits & 0x80000000)) {
			/* in the first coefficient the end code is not possible, and it's a value */
			run = 0;
			level = 1;
			length = 2;
			sign = bits & 0x40000000;
		} else {
			entry = vlc_get(table, bits);
			length = entry & 0xff;
			if (length == VLC_INVALID)
				return vlc_error();
			entry >>= 16;
			if (entry == COEFFICIENT_END) {
				if (fifo_skip(length) != IPU_OK)
					return IPU_WAIT;
				break;
			}
			bits <<= length;
			if (entry == COEFFICIENT_ESCAPE) {
				run = bits >> 26;
				bits <<= 6;
				if (!mpeg1) {
					level = (INT32)bits >> 20;
					length += 18;
				} else {
					level = (INT32)bits >> 24;
					length += 14;
					if ((level & 0x7f) == 0) {
						/* a longer level follows */
						level = (level * 2) | ((bits >> 16) & 0xff);
						length += 8;
					}
				}
				sign = level < 0;
				if (sign)
					level = -level;
			} else {
				run = entry >> 8;
				level = entry & 0xff;
				sign = bits & 0x80000000;
				++length;
			}
		}

		if (fifo_skip(length) != IPU_OK)
			return IPU_WAIT;

		run += ipu.index;
		if (run >= 64)
			return IPU_ERROR;
		ipu.index = run + 1;
		run = scan[run];

		level *= 2;
		if (!ipu.intra)
			++level;
		level = (level * weight[run] * scale) >> 5;
		if (mpeg1 && level && !(level & 1))
			--level;
		if (sign)
			level = level > 2048 ? -2048 : -level;
		else if (level > 2047)
			level = 2047;
		block[run] = level;
		ipu.sum += level;
	}

	/* the sum has to be odd, to not accumulate the errors of the transform */
	if (!mpeg1 && !(ipu.sum & 1)) {
		block[63] ^= 1;
		if (ipu.index < 2)
			ipu.index = 2; /* not a constant block */
	}

	return IPU_OK;
}

/**
 * Prepare the read of a macroblock.
 */
static void macroblock_start(int reset)
{
	if (reset) {
		INT32 value = 128 << ((ipu.ctrl >> 16) & 3);
		ipu.predictor[0] = value;
		ipu.predictor[1] = value;
		ipu.predictor[2] = value;
	}
	ipu.block = 0;
	ipu.index = 0;
	ipu.sum = 0;
	memset(ipu_block, 0, sizeof(ipu_block));
}

static int macroblock_read(void)
{
	while (ipu.block < BLOCK_MAX) {
		if (ipu.pattern & (0x20 >> ipu.block)) {
			INT16* block = ipu_block[ipu.block];
			int result = block_read(block, ipu.block < 4 ? 0 : ipu.block - 3);
			if (result != IPU_OK)
				return result;
			block_transform(block);
		}
		++ipu.block;
		ipu.index = 0;
		ipu.sum = 0;
	}

	return IPU_OK;
}

/**
 * Get a line of the luminance, that is in two blocks.
 */
static inline const INT16* macroblock_line(int line, int side)
{
	if (ipu.field)
		return ipu_block[(line & 1) * 2 + side] + (line >> 1) * 8;

	return ipu_block[(line >> 3) * 2 + side] + (line & 7) * 8;
}

/*
 * Pixels.
 */

static inline UINT32 clamp8(INT32 value)
{
	return value < 0 ? 0 : value > 255 ? 255 : value;
}

/**
 * Convert the RGB32 macroblock in RGB16.
 */
static void pack16(UINT16* d, const UINT32* s, int dither)
{
	static const INT8 matrix[4][4] = {
		{ -4, 0, -3, 1 },
		{ 2, -2, 3, -1 },
		{ -3, 1, -4, 0 },
		{ 3, -1, 2, -2 }
	};
	int i;

	for (i = 0; i < 256; ++i) {
		INT32 delta = dither ? matrix[(i >> 4) & 3][i & 3] : 0;
		UINT32 pixel = s[i];
		UINT32 r = clamp8((INT32)(pixel & 0xff) + delta);
		UINT32 g = clamp8((INT32)((pixel >> 8) & 0xff) + delta);
		UINT32 b = clamp8((INT32)((pixel >> 16) & 0xff) + delta);
		d[i] = r >> 3 | (g >> 3) << 5 | (b >> 3) << 10 | ((pixel >> 24) == 0x40) << 15;
	}
}

/**
 * Convert the RGB32 macroblock in indexes of the nearest colors.
 */
static void pack4(UINT8* d, const UINT32* s)
{
	int i, j;

	for (i = 0; i < 256; ++i) {
		INT32 best = 0x7fffffff;
		UINT32 index = 0;

		for (j = 0; j < 16; ++j) {
			INT32 r = (INT32)(s[i] & 0xff) - ((ipu_clut[j] & 0x1f) << 3);
			INT32 g = (INT32)((s[i] >> 8) & 0xff) - (((ipu_clut[j] >> 5) & 0x1f) << 3);
			INT32 b = (INT32)((s[i] >> 16) & 0xff) - (((ipu_clut[j] >> 10) & 0x1f) << 3);
			INT32 distance = r * r + g * g + b * b;
			if (distance < best) {
				best = distance;
				index = j;
			}
		}
		if (i & 1)
			d[i / 2] |= index << 4;
		else
			d[i / 2] = index;
	}
}

/**
 * Convert a macroblock from YCbCr. It has all the luminance, followed by the chrominance.
 */
static void convert_color(const UINT8* data, int rgb16, int dither, UINT32 invert)
{
	UINT32 pixel[256];
	UINT32* d = rgb16 ? pixel : ipu_output[0].w;
	UINT32 low = ipu.threshold[0];
	UINT32 high = ipu.threshold[1];
	int x, y;

	for (y = 0; y < 16; ++y) {
		const UINT8* luminance = data + y * 16;
		const UINT8* cb = data + 256 + (y >> 1) * 8;
		const UINT8* cr = cb + 64;

		for (x = 0; x < 16; ++x) {
			INT32 l = luminance[x] < 16 ? 0 : ((luminance[x] - 16) * 0x95) >> 6;
			INT32 u = cb[x >> 1] - 128;
			INT32 v = cr[x >> 1] - 128;
			UINT32 r = clamp8((l + ((v * 0xcc) >> 6) + 1) >> 1);
			UINT32 g = clamp8((l + ((v * -0x68) >> 6) + ((u * -0x32) >> 6) + 1) >> 1);
			UINT32 b = clamp8((l + ((u * 0x102) >> 6) + 1) >> 1);
			UINT32 m = r > g ? r : g;
			UINT32 a;

			m = m > b ? m : b;
			a = m < low ? 0 : m < high ? 0x40 : 0x80;
			d[y * 16 + x] = (r | g << 8 | b << 16 | a << 24) ^ invert;
		}
	}

	if (rgb16) {
		pack16(ipu_output[0].h, pixel, dither);
		output_set(32);
	} else {
		output_set(64);
	}
}

/*
 * Commands. Each one continues from the step where it was suspended.
 */

static int command_idec(void)
{
	UINT32 code = ipu.command;
	UINT32 value, bits, length;
	int result, i;

	while (1) {
		switch (ipu.step) {
		case 0 :
			if (fifo_skip(code & 0x3f) != IPU_OK)
				return IPU_WAIT;
			ipu.scale = (code >> 16) & 0x1f;
			ipu.pattern = 0x3f;
			ipu.intra = 1;
			ipu.count = 0;
			++ipu.step;
			break;
		case 1 :
			/* type, transform type and scale */
			bits = fifo_peek();
			value = vlc_get(TABLE_TYPE_I, bits);
			length = value & 0xff;
			if (length == VLC_INVALID)
				return vlc_error();
			if (fifo_available() < length + 6)
				return IPU_WAIT;
			bits <<= length;
			ipu.field = 0;
			if (code & 0x01000000) {
				ipu.field = bits >> 31;
				bits <<= 1;
				++length;
			}
			if ((value >> 16) & TYPE_QUANT) {
				ipu.scale = bits >> 27;
				length += 5;
			}
			ipu.position += length;
			macroblock_start(ipu.count == 0);
			++ipu.step;
			break;
		case 2 :
			result = macroblock_read();
			if (result != IPU_OK)
				return result;
			for (i = 0; i < 256; ++i)
				ipu_pixel[i] = macroblock_line(i >> 4, (i >> 3) & 1)[i & 7];
			for (i = 0; i < 128; ++i)
				ipu_pixel[256 + i] = ipu_block[4 + (i >> 6)][i & 63];
			convert_color(ipu_pixel, code & 0x08000000, code & 0x04000000, (code & 0x02000000) ? 0x808080 : 0);
			++ipu.count;
			++ipu.step;
			break;
		case 3 :
			if (output_flush())
				return IPU_WAIT;
			++ipu.step;
			break;
		case 4 :
			/* a start code terminates the command */
			if (fifo_available() < 8)
				return IPU_WAIT;
			if (fifo_peek() >> 24) {
				ipu.step = 6;
				break;
			}
			ipu.position = (ipu.position + 7) & ~7;
			++ipu.step;
			break;
		case 5 :
			/* without other data the zeros are enough to detect it */
			if (fifo_available() < 24)
				return IPU_START_CODE;
			value = fifo_peek() >> 8;
			if (value == 1)
				return IPU_OK;
			if (value != 0)
				return IPU_ERROR;
			ipu.position += 8;
			break;
		case 6 :
			result = vlc_read(TABLE_ADDRESS_INCREMENT, &value);
			if (result != IPU_OK)
				return result;
			ipu.step = 1;
			break;
		}
	}
}

static int command_bdec(void)
{
	UINT32 code = ipu.command;
	int result, i;

	switch (ipu.step) {
	case 0 :
		if (fifo_skip(code & 0x3f) != IPU_OK)
			return IPU_WAIT;
		ipu.scale = (code >> 16) & 0x1f;
		ipu.field = (code >> 25) & 1;
		ipu.intra = (code >> 27) & 1;
		ipu.pattern = 0x3f;
		++ipu.step;
	/* fallthrough */
	case 1 :
		if (!ipu.intra) {
			result = vlc_read(TABLE_BLOCK_PATTERN, &ipu.pattern);
			if (result != IPU_OK)
				return result;
		}
		macroblock_start(code & 0x04000000);
		++ipu.step;
	/* fallthrough */
	case 2 :
		result = macroblock_read();
		if (result != IPU_OK)
			return result;
		for (i = 0; i < 32; ++i)
			memcpy(&ipu_output[i], macroblock_line(i >> 1, i & 1), 16);
		memcpy(&ipu_output[32], ipu_block[4], 256);
		output_set(48);
		++ipu.step;
	/* fallthrough */
	default :
		/* the last quadwords can stay in the output FIFO */
		if (output_flush() > FIFO_QUADS)
			return IPU_WAIT;
		if (fifo_available() >= 8 && !(fifo_peek() >> 24))
			return IPU_START_CODE;
		return IPU_OK;
	}
}

static int command_vdec(void)
{
	UINT32 table = (ipu.command >> 26) & 3;
	UINT32 entry, length;

	if (ipu.step == 0) {
		if (fifo_skip(ipu.command & 0x3f) != IPU_OK)
			return IPU_WAIT;
		++ipu.step;
	}

	switch (table) {
	case 0 :
		table = TABLE_ADDRESS_INCREMENT;
		break;
	case 1 :
		switch ((ipu.ctrl >> 24) & 7) {
		case 2 : table = TABLE_TYPE_P; break;
		case 3 : table = TABLE_TYPE_B; break;
		default : table = TABLE_TYPE_I; break;
		}
		break;
	case 2 :
		table = TABLE_MOTION;
		break;
	case 3 :
		table = TABLE_DUAL_PRIME;
		break;
	}

	entry = vlc_get(table, fifo_peek());
	length = entry & 0xff;
	if (length == VLC_INVALID) {
		int result = vlc_error();
		if (result == IPU_ERROR)
			ipu.result = 0;
		return result;
	}
	if (fifo_skip(length) != IPU_OK)
		return IPU_WAIT;
	ipu.result = length << 16 | entry >> 16;

	return IPU_OK;
}

static int command_fdec(void)
{
	if (ipu.step == 0) {
		if (fifo_skip(ipu.command & 0x3f) != IPU_OK)
			return IPU_WAIT;
		++ipu.step;
	}

	if (fifo_available() < 32)
		return IPU_WAIT;
	ipu.result = fifo_peek();

	return IPU_OK;
}

static int command_setiq(void)
{
	UINT8* weight = ipu_weight[(ipu.command >> 27) & 1];

	if (ipu.step == 0) {
		if (fifo_skip(ipu.command & 0x3f) != IPU_OK)
			return IPU_WAIT;
		++ipu.step;
		ipu.count = 0;
	}

	while (ipu.count < 64) {
		if (fifo_available() < 8)
			return IPU_WAIT;
		weight[scan_table[0][ipu.count]] = fifo_peek() >> 24;
		ipu.position += 8;
		++ipu.count;
	}

	return IPU_OK;
}

static int command_setvq(void)
{
	if (ipu.step == 0) {
		++ipu.step;
		ipu.count = 0;
	}

	while (ipu.count < 16) {
		UINT32 value;
		if (fifo_available() < 16)
			return IPU_WAIT;
		value = fifo_peek() >> 16;
		ipu_clut[ipu.count] = (value >> 8) | (value << 8);
		ipu.position += 16;
		++ipu.count;
	}

	return IPU_OK;
}

/**
 * Commands CSC and PACK, converting macroblocks not compressed.
 */
static int command_convert(int pack)
{
	UINT32 code = ipu.command;
	UINT32 size = pack ? 1024 : 384;

	if (ipu.step == 0) {
		++ipu.step;
		ipu.count = 0;
		ipu.bytes = 0;
	}

	while (1) {
		if (output_flush())
			return IPU_WAIT;
		if (ipu.count == (code & 0x7ff))
			return IPU_OK;

		while (ipu.bytes < size) {
			UINT32 run = MIN(fifo_available() / 8, size - ipu.bytes);
			if (!run)
				return IPU_WAIT;
			/* always aligned to a byte */
			memcpy(ipu_pixel + ipu.bytes, ipu_fifo + ipu.position / 8, run);
			ipu.position += run * 8;
			ipu.bytes += run;
		}

		if (!pack) {
			convert_color(ipu_pixel, code & 0x08000000, code & 0x04000000, 0);
		} else {
			UINT32 pixel[256];
			memcpy(pixel, ipu_pixel, sizeof(pixel));
			if (code & 0x08000000) {
				pack16(ipu_output[0].h, pixel, code & 0x04000000);
				output_set(32);
			} else {
				pack4(ipu_output[0].b, pixel);
				output_set(8);
			}
		}
		ipu.bytes = 0;
		++ipu.count;
	}
}

static int command_run(void)
{
	switch (ipu.last) {
	case COMMAND_BCLR :
		ipu.quads = 0;
		ipu.position = ipu.command & 0x7f;
		return IPU_OK;
	case COMMAND_IDEC :
		return command_idec();
	case COMMAND_BDEC :
		return command_bdec();
	case COMMAND_VDEC :
		return command_vdec();
	case COMMAND_FDEC :
		return command_fdec();
	case COMMAND_SETIQ :
		return command_setiq();
	case COMMAND_SETVQ :
		return command_setvq();
	case COMMAND_CSC :
		return command_convert(0);
	case COMMAND_PACK :
		return command_convert(1);
	case COMMAND_SETTH :
		ipu.threshold[0] = ipu.command & 0x1ff;
		ipu.threshold[1] = (ipu.command >> 16) & 0x1ff;
		return IPU_OK;
	}

	return IPU_OK;
}

/**
 * Fill the input FIFO. Return 0 if there is no more data.
 */
static int ipu_refill(void)
{
	UINT32 before;

	/* if called by the DMA, it's the DMA to continue */
	if (ipu_receiving)
		return 0;

	fifo_compact();
	before = ipu.quads;
	if (before == FIFO_QUADS)
		return 0;

	ipu_receiving = 1;
	ps2_dma_resume(PS2_DMA_IPU_TO);
	ipu_receiving = 0;

	return ipu.quads != before;
}

/**
 * After an error, give back the start code if it's partially consumed. When a movie is
 * stopped in the middle of an image, the last code can include some bits of the end code
 * that follows. The libraries search the start codes only after the position of the error,
 * and without the end code they wait forever for more data.
 */
static void start_code_restore(void)
{
	UINT32 position = ipu.position;
	UINT32 limit = position < 23 ? 0 : position - 23;

	for (ipu.position &= ~7; ipu.position >= limit; ipu.position -= 8) {
		if (fifo_available() >= 24 && fifo_peek() >> 8 == 1)
			return;
		if (ipu.position < 8)
			break;
	}
	ipu.position = position;
}

/**
 * Continue the command until it can.
 */
static void ipu_execute(void)
{
	int result;

	if (!ipu.busy) {
		output_flush();
		return;
	}
	if (ipu.delayed)
		return;

	do {
		result = command_run();
	} while (result == IPU_WAIT && ipu_refill());

	if (result == IPU_WAIT)
		return;

	ipu.busy = 0;
	if (result == IPU_ERROR) {
		start_code_restore();
		ipu.ctrl |= CTRL_ECD;
	}
	if (result == IPU_START_CODE)
		ipu.ctrl |= CTRL_SCD;
	ps2_intc_assert(PS2_INTC_IPU);
	ipu_refill();
}

UINT32 ps2_ipu_receive(r5900_quad* data, UINT32 qwc, int from_memory, int tag)
{
	UINT32 done = 0;

	while (done < qwc) {
		UINT32 run;

		fifo_compact();
		run = MIN(qwc - done, FIFO_QUADS - ipu.quads);
		if (!run)
			break;
		memcpy(ipu_fifo + ipu.quads * 16, data + done, run * 16);
		ipu.quads += run;
		done += run;

		/* if called by a command, the command continues at the return */
		if (!ipu_receiving) {
			ipu_receiving = 1;
			ipu_execute();
			ipu_receiving = 0;
		}
	}

	return done;
}

void ps2_ipu_dma_ready(void)
{
	ipu_execute();
}

void ps2_ipu_fifo_read(r5900_quad* data)
{
	if (!ipu.output_count) {
		memset(data, 0, sizeof(*data));
		return;
	}

	*data = ipu_output[ipu.output_first];
	++ipu.output_first;
	--ipu.output_count;
	ipu_execute();
}

static void ipu_delay(int param)
{
	ipu.delayed = 0;
	ipu_execute();
}

/*
 * Registers.
 */

/**
 * Next bits of the stream, with zeros for the missing ones.
 */
static UINT32 fifo_top(void)
{
	UINT32 bits = fifo_available();

	if (bits == 0)
		return 0;

	return bits < 32 ? fifo_peek() & ~(0xffffffff >> bits) : fifo_peek();
}

UINT32 ps2_ipu_read(UINT32 address)
{
	UINT32 bit, quads, partial;

	fifo_compact();
	bit = ipu.position & 0x7f;
	/* the quadword partially used is not in the FIFO */
	partial = bit && ipu.quads;
	quads = ipu.quads - partial;

	switch (address & 0xff) {
	case IPU_CMD :
		if (ipu.last == COMMAND_VDEC || ipu.last == COMMAND_FDEC)
			return ipu.result;
		return fifo_top();
	case IPU_CMD + 4 :
		return ipu.busy ? IPU_BUSY : 0;
	case IPU_CTRL :
		return ipu.ctrl | (ipu.busy ? IPU_BUSY : 0) | MIN(ipu.output_count, FIFO_QUADS) << 4 | quads;
	case IPU_BP :
		return partial << 16 | quads << 8 | bit;
	case IPU_TOP :
		return ipu.busy ? 0 : fifo_top();
	case IPU_TOP + 4 :
		return (ipu.busy || fifo_available() < 32) ? IPU_BUSY : 0;
	}

	return 0;
}

void ps2_ipu_write(UINT32 address, UINT32 data)
{
	switch (address & 0xff) {
	case IPU_CMD :
		ipu.ctrl &= ~(CTRL_ECD | CTRL_SCD);
		ipu.command = data;
		ipu.last = data >> 28;
		ipu.busy = 1;
		ipu.step = 0;
		if (ipu.last == COMMAND_IDEC) {
			/* some games start the DMA after the command, with the previous one still active */
			ipu.delayed = 1;
			timer_adjust(ipu_timer, TIME_IN_CYCLES(IDEC_DELAY, PS2_CPU_EE), 0, 0);
			return;
		}
		ipu_execute();
		break;
	case IPU_CTRL :
		if (data & CTRL_RESET) {
			ipu.busy = 0;
			ipu.delayed = 0;
			ipu.last = COMMAND_BCLR;
			ipu.position = 0;
			ipu.quads = 0;
			ipu.output_count = 0;
			ipu.threshold[0] = 0;
			ipu.threshold[1] = 0;
			ipu.ctrl &= ~(CTRL_ECD | CTRL_SCD);
		}
		ipu.ctrl = (ipu.ctrl & ~CTRL_MASK) | (data & CTRL_MASK);
		break;
	}
}

static void table_init(void)
{
	int second = TABLE_MAX;
	int i, j, k;

	for (i = 0; i < VLC_MAX; ++i)
		for (j = 0; j < 256; ++j)
			vlc_lookup[i][j] = VLC_INVALID;

	for (i = 0; i < TABLE_MAX; ++i) {
		for (j = 0; j < vlc_source[i].count; ++j) {
			const struct vlc_code* c = &vlc_source[i].code[j];
			UINT32* table = vlc_lookup[i];
			UINT32 code = c->code;
			int left = 8 - c->length;

			if (left < 0) {
				/* long code */
				UINT32* entry = &table[code >> -left];
				if (*entry == VLC_INVALID)
					*entry = second++ << 16;
				table = vlc_lookup[*entry >> 16];
				left += 8;
			}
			code = (code << left) & 0xff;
			for (k = 0; k < 1 << left; ++k)
				table[code + k] = (UINT32)c->value << 16 | c->length;
		}
	}

	for (i = 0; i < 64; ++i) {
		scan_table[0][zigzag_index[i]] = i;
		scan_table[1][alternate_index[i]] = i;
	}
}

void ps2_ipu_reset(void)
{
	memset(&ipu, 0, sizeof(ipu));
	memset(ipu_clut, 0, sizeof(ipu_clut));
	memcpy(ipu_weight[0], default_intra_weight, 64);
	memset(ipu_weight[1], 16, 64);
	timer_adjust(ipu_timer, TIME_NEVER, 0, 0);
}

void ps2_ipu_init(void)
{
	UINT32* state = (UINT32*)&ipu;
	UINT32* output = ipu_output[0].w;
	INT16* block = ipu_block[0];
	UINT8* weight = ipu_weight[0];

	table_init();
	ipu_timer = timer_alloc(ipu_delay);
	ps2_dma_set_receive(PS2_DMA_IPU_TO, ps2_ipu_receive);

	state_save_register_item_pointer("ps2ipu", 0, state, sizeof(ipu) / 4);
	state_save_register_item_pointer("ps2ipu", 0, output, sizeof(ipu_output) / 4);
	state_save_register_item_pointer("ps2ipu", 0, block, sizeof(ipu_block) / 2);
	state_save_register_item_pointer("ps2ipu", 0, weight, sizeof(ipu_weight));
	state_save_register_item_array("ps2ipu", 0, ipu_fifo);
	state_save_register_item_array("ps2ipu", 0, ipu_pixel);
	state_save_register_item_array("ps2ipu", 0, ipu_clut);
}

