// license:BSD-3-Clause
// copyright-holders:Aaron Giles
/*
 * Implementation of ASIC65
 */

/*
 * Differences from MAME:
 *
 * Hard Drivin's Airborne: the commands 0x0b, 0x0c, 0x26, 0x27, 0x28 and 0x2a are
 * implemented, to show the red boxes of the flight path in the head-up display,
 * and to get their bonus. In MAME they are unknown, and a message is shown at any
 * read. The program of the chip is not dumped, so the behavior is deduced from
 * how the game uses the results: the size of the boxes is the one checked by the
 * game for the bonus, and the focal length is measured from the 3D view.
 */

#include "driver.h"
#include "includes/atarig42.h"
#include "asic65.h"
#include <math.h>

#define LOG_ASIC 0

static UINT8 asic65_type;
static int asic65_command;
static UINT16 asic65_param[32];
static UINT16 asic65_yorigin = 0x1800;
static UINT8 asic65_param_index;
static UINT8 asic65_result_index;
static UINT8 asic65_reset_state;
static UINT8 asic65_last_bank;

static FILE* asic65_log;

WRITE16_HANDLER(asic65_w);
WRITE16_HANDLER(asic65_data_w);

READ16_HANDLER(asic65_r);
READ16_HANDLER(asic65_io_r);

#define PARAM_WRITE 0
#define COMMAND_WRITE 1
#define DATA_READ 2

#define OP_UNKNOWN 0
#define OP_REFLECT 1
#define OP_CHECKSUM 2
#define OP_VERSION 3
#define OP_RAMTEST 4
#define OP_RESET 5
#define OP_SIN 6
#define OP_COS 7
#define OP_ATAN 8
#define OP_TMATRIXMULT 9
#define OP_MATRIXMULT 10
#define OP_TRANSFORM 11
#define OP_YORIGIN 12
#define OP_INITBANKS 13
#define OP_SETBANK 14
#define OP_VERIFYBANK 15
#define OP_SETMATRIX 16
#define OP_SETORIGIN 17
#define OP_GATECOUNT 18
#define OP_GATEPOINT 19
#define OP_GATEPROJECT 20
#define OP_GATEREAD 21

#define MAX_COMMANDS 0x2b

static const UINT8 command_map[4][MAX_COMMANDS] =
{
	{
		/* standard version */
		OP_UNKNOWN, OP_REFLECT, OP_CHECKSUM, OP_VERSION, /* 00-03 */
		OP_RAMTEST, OP_UNKNOWN, OP_UNKNOWN, OP_RESET, /* 04-07 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 08-0b */
		OP_UNKNOWN, OP_UNKNOWN, OP_TMATRIXMULT, OP_UNKNOWN, /* 0c-0f */
		OP_MATRIXMULT, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 10-13 */
		OP_SIN, OP_COS, OP_YORIGIN, OP_TRANSFORM, /* 14-17 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 18-1b */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 1c-1f */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 20-23 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 24-27 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN /* 28-2a */
	},
	{
		/* Steel Talons version */
		OP_UNKNOWN, OP_REFLECT, OP_CHECKSUM, OP_VERSION, /* 00-03 */
		OP_RAMTEST, OP_UNKNOWN, OP_UNKNOWN, OP_RESET, /* 04-07 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 08-0b */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 0c-0f */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 10-13 */
		OP_TMATRIXMULT, OP_UNKNOWN, OP_MATRIXMULT, OP_UNKNOWN, /* 14-17 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 18-1b */
		OP_UNKNOWN, OP_UNKNOWN, OP_SIN, OP_COS, /* 1c-1f */
		OP_ATAN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 20-23 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 24-27 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN /* 28-2a */
	},
	{
		/* Guardians version */
		OP_UNKNOWN, OP_REFLECT, OP_CHECKSUM, OP_VERSION, /* 00-03 */
		OP_RAMTEST, OP_UNKNOWN, OP_UNKNOWN, OP_RESET, /* 04-07 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 08-0b */
		OP_UNKNOWN, OP_UNKNOWN, OP_INITBANKS, OP_SETBANK, /* 0c-0f */
		OP_VERIFYBANK, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 10-13 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 14-17 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 18-1b */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 1c-1f */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 20-23 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 24-27 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN /* 28-2a */
	},
	{
		/* Hard Drivin's Airborne version */
		OP_UNKNOWN, OP_REFLECT, OP_CHECKSUM, OP_VERSION, /* 00-03 */
		OP_RAMTEST, OP_UNKNOWN, OP_UNKNOWN, OP_RESET, /* 04-07 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_SETMATRIX, /* 08-0b */
		OP_SETORIGIN, OP_UNKNOWN, OP_TMATRIXMULT, OP_UNKNOWN, /* 0c-0f */
		OP_MATRIXMULT, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 10-13 */
		OP_SIN, OP_COS, OP_YORIGIN, OP_TRANSFORM, /* 14-17 */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 18-1b */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 1c-1f */
		OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, OP_UNKNOWN, /* 20-23 */
		OP_UNKNOWN, OP_UNKNOWN, OP_GATECOUNT, OP_GATEPOINT, /* 24-27 */
		OP_GATEPROJECT, OP_UNKNOWN, OP_GATEREAD /* 28-2a */
	}
};

/* maximum number of gates, the game limits them to 7 */
#define GATE_MAX 8

/* number of words returned for each gate */
#define GATE_RESULT 9

/* half size of a gate, equal to the limits used by the game to assign the bonus */
#define GATE_HALF_WIDTH 0x600
#define GATE_HALF_HEIGHT 0x800

/* focal length of the 3D view, in the 512x512 coordinates of the head-up display */
#define GATE_FOCAL 512.0

/* minimum distance of a vertex to be projected */
#define GATE_NEAR 0x100

/* maximum screen coordinate of a vertex, to not overflow the 16 bit results */
#define GATE_LIMIT 0x4000

/* distance of the gates that the game doesn't draw */
#define GATE_INVISIBLE 0xff

static INT16 gate_matrix[9]; /* columns with the right, up and forward axes in 2.14 */
static INT32 gate_origin[3];
static INT32 gate_point[GATE_MAX + 1][3];
static INT16 gate_result[GATE_MAX][GATE_RESULT];
static int gate_count;
static int gate_point_index;
static int gate_read_index;

/**
 * Configure the chip
 */
void asic65_config(int asictype)
{
	asic65_type = asictype;
}

/**
 * Reset the chip
 */
void asic65_reset(int state)
{
	/* if reset is being signalled, clear everything */
	if (state && !asic65_reset_state)
		asic65_command = -1;

	/* if reset is going high, latch the command */
	else if (!state && asic65_reset_state) {
		if (asic65_command != -1)
			asic65_data_w(1, asic65_command, 0);
	}

	/* update the state */
	asic65_reset_state = state;
}

/**
 * Project the gates of the flight path of Hard Drivin's Airborne.
 * Each gate is a vertical rectangle centered in a point of the path, and
 * perpendicular to the horizontal direction of the next one.
 * The results are the X and Y of the four vertices, relative to the center of
 * the screen, and the distance in units of 256. The game draws only the gates
 * with a distance between 1 and 254, and takes as passed the ones with a
 * negative distance.
 */
static void gate_project(void)
{
	static const int corner[4][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
	double m[9];
	int i, j, k;

	for (i = 0; i < 9; ++i)
		m[i] = gate_matrix[i] / 16384.0;

	for (i = 0; i < gate_count; ++i) {
		const INT32* p = gate_point[i];
		INT16* result = gate_result[i];
		double dx = (double)gate_point[i + 1][0] - p[0];
		double dz = (double)gate_point[i + 1][2] - p[2];
		double len = sqrt(dx * dx + dz * dz);
		double center[3];
		double distance;
		int visible = len != 0;

		for (k = 0; k < 3; ++k)
			center[k] = (double)p[k] - gate_origin[k];

		distance = floor((center[0] * m[2] + center[1] * m[5] + center[2] * m[8]) / 256.0);
		if (distance < -0x8000)
			distance = -0x8000;
		if (distance > GATE_INVISIBLE)
			distance = GATE_INVISIBLE;

		for (j = 0; j < 4 && visible; ++j) {
			double x = center[0] + corner[j][0] * GATE_HALF_WIDTH * dz / len;
			double y = center[1] + corner[j][1] * GATE_HALF_HEIGHT;
			double z = center[2] - corner[j][0] * GATE_HALF_WIDTH * dx / len;
			double depth = x * m[2] + y * m[5] + z * m[8];
			double sx = GATE_FOCAL * (x * m[0] + y * m[3] + z * m[6]);
			double sy = GATE_FOCAL * (x * m[1] + y * m[4] + z * m[7]);

			if (depth < GATE_NEAR || fabs(sx) >= GATE_LIMIT * depth || fabs(sy) >= GATE_LIMIT * depth) {
				visible = 0;
			} else {
				result[j * 2] = sx / depth;
				result[j * 2 + 1] = sy / depth;
			}
		}

		/* keep the negative distances, because the game uses them to find the passed gates */
		if (!visible && distance > 0)
			distance = GATE_INVISIBLE;

		result[8] = distance;
	}
}

/**
 * Handle the commands of Hard Drivin's Airborne that have no result to read
 */
static void gate_param(int command)
{
	int i;

	switch (command) {
	case OP_SETMATRIX :
		if (asic65_param_index == 9)
			for (i = 0; i < 9; ++i)
				gate_matrix[i] = asic65_param[i];
		break;

	case OP_SETORIGIN :
		if (asic65_param_index == 6)
			for (i = 0; i < 3; ++i)
				gate_origin[i] = (INT32)((asic65_param[i * 2] << 16) | asic65_param[i * 2 + 1]);
		break;

	case OP_GATECOUNT :
		gate_count = asic65_param[0] < GATE_MAX ? asic65_param[0] : GATE_MAX;
		gate_point_index = 0;
		break;

	case OP_GATEPOINT :
		if (asic65_param_index == 6 && gate_point_index <= GATE_MAX) {
			for (i = 0; i < 3; ++i)
				gate_point[gate_point_index][i] = (INT32)((asic65_param[i * 2] << 16) | asic65_param[i * 2 + 1]);
			++gate_point_index;
		}
		break;
	}
}

/**
 * Handle writes to the chip
 */
WRITE16_HANDLER(asic65_data_w)
{
	/* logging */
#if LOG_ASIC
	if (!asic65_log) asic65_log = fopen("asic65.log", "w");
#endif

	/* parameters go to offset 0 */
	if (!(offset & 1)) {
		if (asic65_log) fprintf(asic65_log, " W=%04X", data);

		/* add to the parameter list, but don't overflow */
		asic65_param[asic65_param_index++] = data;
		if (asic65_param_index >= 32)
			asic65_param_index = 32;

		if (asic65_type == ASIC65_AIRBORNE && asic65_command >= 0 && asic65_command < MAX_COMMANDS)
			gate_param(command_map[asic65_type][asic65_command]);
	}
	/* commands go to offset 2 */
	else {
		int command = (data < MAX_COMMANDS) ? command_map[asic65_type][data] : OP_UNKNOWN;
		if (asic65_log) fprintf(asic65_log, "\n(%06X)%c%04X:", activecpu_get_previouspc(), (command == OP_UNKNOWN) ? '*' : ' ', data);

		/* set the command number and reset the parameter/result indices */
		asic65_command = data;
		asic65_result_index = asic65_param_index = 0;

		/* the results are read one gate for each command */
		if (command == OP_GATEPROJECT) {
			gate_project();
			gate_read_index = -1;
		} else if (command == OP_GATEREAD) {
			++gate_read_index;
		}
	}
}

READ16_HANDLER(asic65_r)
{
	int command = (asic65_command < MAX_COMMANDS) ? command_map[asic65_type][asic65_command] : OP_UNKNOWN;
	INT64 element, result64 = 0;
	UINT16 result = 0;

	/* update results */
	switch (command) {
	case OP_UNKNOWN : /* return bogus data */
		ui_popup("ASIC65: Unknown cmd %02X", asic65_command);
		break;

	case OP_REFLECT : /* reflect data */
		if (asic65_param_index >= 1)
			result = asic65_param[--asic65_param_index];
		break;

	case OP_CHECKSUM : /* compute checksum (should be XX27) */
		result = 0x0027;
		break;

	case OP_VERSION : /* get version (returns 1.3) */
		result = 0x0013;
		break;

	case OP_RAMTEST : /* internal RAM test (result should be 0) */
		result = 0;
		break;

	case OP_RESET : /* reset */
		asic65_result_index = asic65_param_index = 0;
		break;

	case OP_SIN : /* sin */
		if (asic65_param_index >= 1)
			result = (int)(16384. * sin(M_PI * (double)(INT16)asic65_param[0] / 32768.));
		break;

	case OP_COS : /* cos */
		if (asic65_param_index >= 1)
			result = (int)(16384. * cos(M_PI * (double)(INT16)asic65_param[0] / 32768.));
		break;

	case OP_ATAN : /* vector angle */
		if (asic65_param_index >= 4) {
			INT32 xint = (INT32)((asic65_param[0] << 16) | asic65_param[1]);
			INT32 yint = (INT32)((asic65_param[2] << 16) | asic65_param[3]);
			double a = atan2((double)yint, (double)xint);
			result = (INT16)(a * 32768. / M_PI);
		}
		break;

	case OP_TMATRIXMULT : /* matrix multiply by transpose */
		/* if this is wrong, the labels on the car selection screen */
		/* in Race Drivin' will be off */
		if (asic65_param_index >= 9 + 6) {
			INT32 v0 = (INT32)((asic65_param[9] << 16) | asic65_param[10]);
			INT32 v1 = (INT32)((asic65_param[11] << 16) | asic65_param[12]);
			INT32 v2 = (INT32)((asic65_param[13] << 16) | asic65_param[14]);

			/* 2 results per element */
			switch (asic65_result_index / 2) {
			case 0 :
				result64 = (INT64)v0 * (INT16)asic65_param[0] +
					(INT64)v1 * (INT16)asic65_param[3] +
					(INT64)v2 * (INT16)asic65_param[6];
				break;

			case 1 :
				result64 = (INT64)v0 * (INT16)asic65_param[1] +
					(INT64)v1 * (INT16)asic65_param[4] +
					(INT64)v2 * (INT16)asic65_param[7];
				break;

			case 2 :
				result64 = (INT64)v0 * (INT16)asic65_param[2] +
					(INT64)v1 * (INT16)asic65_param[5] +
					(INT64)v2 * (INT16)asic65_param[8];
				break;
			}

			/* remove lower 14 bits and pass back either upper or lower words */
			result64 >>= 14;
			result = (asic65_result_index & 1) ? (result64 & 0xffff) : ((result64 >> 16) & 0xffff);
			asic65_result_index++;
		}
		break;

	case OP_MATRIXMULT : /* matrix multiply???? */
		if (asic65_param_index >= 9 + 6) {
			INT32 v0 = (INT32)((asic65_param[9] << 16) | asic65_param[10]);
			INT32 v1 = (INT32)((asic65_param[11] << 16) | asic65_param[12]);
			INT32 v2 = (INT32)((asic65_param[13] << 16) | asic65_param[14]);

			/* 2 results per element */
			switch (asic65_result_index / 2) {
			case 0 :
				result64 = (INT64)v0 * (INT16)asic65_param[0] +
					(INT64)v1 * (INT16)asic65_param[1] +
					(INT64)v2 * (INT16)asic65_param[2];
				break;

			case 1 :
				result64 = (INT64)v0 * (INT16)asic65_param[3] +
					(INT64)v1 * (INT16)asic65_param[4] +
					(INT64)v2 * (INT16)asic65_param[5];
				break;

			case 2 :
				result64 = (INT64)v0 * (INT16)asic65_param[6] +
					(INT64)v1 * (INT16)asic65_param[7] +
					(INT64)v2 * (INT16)asic65_param[8];
				break;
			}

			/* remove lower 14 bits and pass back either upper or lower words */
			result64 >>= 14;
			result = (asic65_result_index & 1) ? (result64 & 0xffff) : ((result64 >> 16) & 0xffff);
			asic65_result_index++;
		}
		break;

	case OP_YORIGIN :
		if (asic65_param_index >= 1)
			asic65_yorigin = asic65_param[asic65_param_index - 1];
		break;

	case OP_TRANSFORM : /* 3d transform */
		if (asic65_param_index >= 2) {
			/* param 0 == 1/z */
			/* param 1 == height */
			/* param 2 == X */
			/* param 3 == Y */
			/* return 0 == scale factor for 1/z */
			/* return 1 == transformed X */
			/* return 2 == transformed Y, taking height into account */
			element = (INT16)asic65_param[0];
			if (asic65_param_index == 2) {
				result64 = (element * (INT16)asic65_param[1]) >> 8;
				result64 -= 1;
				if (result64 > 0x3fff) result64 = 0;
			} else if (asic65_param_index == 3) {
				result64 = (element * (INT16)asic65_param[2]) >> 15;
				result64 += 0xa8;
			} else if (asic65_param_index == 4) {
				result64 = (INT16)((element * (INT16)asic65_param[3]) >> 10);
				result64 = (INT16)asic65_yorigin - result64 - (result64 << 1);
			}
			result = result64 & 0xffff;
		}
		break;

	case OP_INITBANKS : /* initialize banking */
		asic65_last_bank = 0;
		break;

	case OP_SETBANK : /* set a bank */
	{
		static const UINT8 banklist[] =
		{
			1, 4, 0, 4, 4, 3, 4, 2, 4, 4, 4, 4, 4, 4, 4, 4,
			3, 3, 4, 4, 1, 1, 0, 0, 4, 4, 4, 4, 2, 2, 4, 4,
			4, 4
		};
		static const UINT16 bankaddr[][8] =
		{
			{ 0x77c0, 0x77ce, 0x77c2, 0x77cc, 0x77c4, 0x77ca, 0x77c6, 0x77c8 },
			{ 0x77d0, 0x77de, 0x77d2, 0x77dc, 0x77d4, 0x77da, 0x77d6, 0x77d8 },
			{ 0x77e0, 0x77ee, 0x77e2, 0x77ec, 0x77e4, 0x77ea, 0x77e6, 0x77e8 },
			{ 0x77f0, 0x77fe, 0x77f2, 0x77fc, 0x77f4, 0x77fa, 0x77f6, 0x77f8 },
			{ 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
		};
		if (asic65_param_index >= 1) {
			if (asic65_param_index < sizeof(banklist) && banklist[asic65_param[0]] < 4)
				asic65_last_bank = banklist[asic65_param[0]];
			result = bankaddr[asic65_last_bank][(asic65_result_index < 8) ? asic65_result_index : 7];
			asic65_result_index++;
		}
		break;
	}

	case OP_VERIFYBANK : /* verify a bank */
	{
		static const UINT16 bankverify[] =
		{
			0x0eb2, 0x1000, 0x171b, 0x3d28
		};
		result = bankverify[asic65_last_bank];
		break;
	}

	case OP_GATEREAD : /* vertices and distance of a gate */
		if (gate_read_index < gate_count && asic65_result_index < GATE_RESULT)
			result = gate_result[gate_read_index][asic65_result_index++];
		break;
	}

#if LOG_ASIC
	if (!asic65_log) asic65_log = fopen("asic65.log", "w");
#endif
	if (asic65_log) fprintf(asic65_log, " (R=%04X)", result);

	return result;
}

READ16_HANDLER(asic65_io_r)
{
	/* indicate that we always are ready to accept data and always ready to send */
	return 0x4000;
}

/*
 * Information about various versions:
 *
 * Notation:
 *     C = command write
 *     W = write
 *     R = read
 *     7 = wait for bit 7
 *     6 = wait for bit 6
 *
 * Guardians of the Hood:
 *     Version = 0040
 *     Checksum = ????
 *
 *     Command $08: C7
 *     Command $09: C7W6R
 *     Command $0a: C7
 *     Command $0b: C7W7W7W7W7WW7W7W7W
 *     Command $0c: C7W7W7W7W7W7W
 *     Command $0d: C7W7W
 *     Command $0e: C7W7W7W7W7WW7W7W7WWWWWWW6R6R6R6R6R6R
 *     Command $0f: C7W7W7W7W7W7W6R6R6R6R6R6R
 *     Command $10: C7W7W7W7W7WW7W7W7WWWWWWW6R6R6R6R6R6R
 *     Command $11: C7W7W7W7W7W7W6R6R6R6R6R6R
 *     Command $12: C7W7W7W7W7WW7W7W7W6R6R6R6R6R6R6R6R6R
 *     Command $13: C7W7W7W7W7WW7W7W7W
 *     Command $14: C7W6R
 *     Command $15: C7W6R
 *     Command $16: C7W6R6R
 *     Command $17: C7W
 *     Command $18: C76R6R6R6R6R6R6R6R6R
 *     Command $19: C7
 *     Command $1a: C76R6R6R6R6R6R6R6R6R
 *     Command $1b: C7
 *     Command $1c: C76R6R6R6R6R6R6R6R6R
 *     Command $1d: C7
 *     Command $1e: C76R6R6R6R6R6R6R6R6R
 *     Command $1f: C7
 *     Command $20: C76R6R6R6R6R6R6R6R6R
 *     Command $21: C7
 *     Command $22: C76R6R6R6R6R6R6R6R6R
 *     Command $23: C7
 *     Command $24: C7
 *
 *     Command $0e: C76RRRRRRRRR
 *     Command $0f: C7W6RRRRRRRR
 *     Command $16: C7W
 *     Command $17: C7W7W7W7W6R6R6R
 *
 * Road Riot 4WD:
 *     Version = ????
 *     Checksum = ????
 *
 *     Command $08: C7
 *     Command $09: C7W6R
 *     Command $0a: C7
 *     Command $0b: C7W7WWWWWWWW
 *     Command $0c: C7W7WWWWW
 *     Command $0d: C7W7W
 *     Command $0e: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $0f: C7W7WWWWW6RRRRRR
 *     Command $10: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $11: C7W7WWWWW6RRRRRR
 *     Command $12: C7W7WWWWWWWW6RRRRRRRRR
 *     Command $13: C7W7WWWWWWWW
 *     Command $14: C7W6R
 *     Command $15: C7W6R
 *     Command $16: C7W6RR
 *     Command $17: C7W
 *     Command $18: C76RRRRRRRRR
 *     Command $19: C7
 *     Command $1a: C76RRRRRRRRR
 *     Command $1b: C7
 *     Command $1c: C76RRRRRRRRR
 *     Command $1d: C7
 *     Command $1e: C76RRRRRRRRR
 *     Command $1f: C7
 *     Command $20: C76RRRRRRRRR
 *     Command $21: C7
 *     Command $22: C76RRRRRRRRR
 *     Command $23: C7
 *     Command $24: C7
 *
 *     Command $16: C7W
 *     Command $17: C7W7WWW6RRR
 *     Command $17: C7WRWRWR
 *
 * Race Drivin':
 *     Version = ????
 *     Checksum = ????
 *
 *     Command $08: C7
 *     Command $09: C7W6R
 *     Command $0a: C7
 *     Command $0b: C7W7WWWWWWWW
 *     Command $0c: C7W7WWWWW
 *     Command $0d: C7W7W
 *     Command $0e: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $0f: C7W7WWWWW6RRRRRR
 *     Command $10: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $11: C7W7WWWWW6RRRRRR
 *     Command $12: C7W7WWWWWWWW6RRRRRRRRR
 *     Command $13: C7W7WWWWWWWW
 *     Command $14: C7W6R
 *     Command $15: C7W6R
 *     Command $16: C7W6RR
 *     Command $17: C7W
 *     Command $18: C76RRRRRRRRR
 *     Command $19: C7
 *     Command $1a: C76RRRRRRRRR
 *     Command $1b: C7
 *     Command $1c: C76RRRRRRRRR
 *     Command $1d: C7
 *     Command $1e: C76RRRRRRRRR
 *     Command $1f: C7
 *     Command $20: C76RRRRRRRRR
 *     Command $21: C7
 *     Command $22: C76RRRRRRRRR
 *     Command $23: C7
 *     Command $24: C7
 *
 *     Command $0e: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $14: C7W6R
 *     Command $15: C7W6R
 *
 * Steel Talons:
 *     Version = ????
 *     Checksum = ????
 *
 *     Command $08: C7
 *     Command $09: C7W6R
 *     Command $0a: C7
 *     Command $0b: C7W7WWWWWWWW
 *     Command $0c: C7W7WWWWW
 *     Command $0d: C7W7W
 *     Command $14: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $15: C7W7WWWWW6RRRRRR
 *     Command $16: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $17: C7W7WWWWW6RRRRRR
 *     Command $12: C7W7WWWWWWWW6RRRRRRRRR
 *     Command $13: C7W7WWWWWWWW
 *     Command $1e: C7W6R
 *     Command $1f: C7W6R
 *     Command $16: C7W6RR
 *     Command $17: C7W
 *     Command $20: C7W7WWW6R
 *     Command $18: C76RRRRRRRRR
 *     Command $19: C7
 *     Command $1a: C76RRRRRRRRR
 *     Command $1b: C7
 *     Command $1c: C76RRRRRRRRR
 *     Command $1d: C7
 *     Command $1e: C76RRRRRRRRR
 *     Command $1f: C7
 *     Command $20: C76RRRRRRRRR
 *     Command $21: C7
 *     Command $22: C76RRRRRRRRR
 *     Command $23: C7
 *     Command $24: C7
 *
 * Hard Drivin's Airborne:
 *     Version = ????
 *     Checksum = ????
 *
 *     Command $0e: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $14: C7W6R
 *
 *     Command $08: C7
 *     Command $09: C7W6R
 *     Command $0a: C7
 *     Command $0b: C7W7WWWWWWWW
 *     Command $0c: C7W7WWWWW
 *     Command $0d: C7W7W
 *     Command $0e: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $0f: C7W7WWWWW6RRRRRR
 *     Command $10: C7W7WWWWWWWWWWWWWW6RRRRRR
 *     Command $11: C7W7WWWWW6RRRRRR
 *     Command $12: C7W7WWWWWWWW6RRRRRRRRR
 *     Command $13: C7W7WWWWWWWW
 *     Command $14: C7W6R
 *     Command $15: C7W6R
 *     Command $16: C7W6RR
 *     Command $17: C7W
 *     Command $18: C76RRRRRRRRR
 *     Command $19: C7
 *     Command $1a: C76RRRRRRRRR
 *     Command $1b: C7
 *     Command $1c: C76RRRRRRRRR
 *     Command $1d: C7
 *     Command $1e: C76RRRRRRRRR
 *     Command $1f: C7
 *     Command $20: C76RRRRRRRRR
 *     Command $21: C7
 *     Command $22: C76RRRRRRRRR
 *     Command $23: C7
 *     Command $24: C7
 *     Command $26: C7W
 *     Command $27: C7W7WWWWW
 *     Command $28: C7
 *     Command $2a: C76RRRRRRRRR
 */

/**
 * Register the state of the machine
 */
void asic65_machine_state_save_register(void)
{
	state_save_register_global(asic65_type);
	state_save_register_global(asic65_command);
	state_save_register_global_array(asic65_param);
	state_save_register_global(asic65_yorigin);
	state_save_register_global(asic65_param_index);
	state_save_register_global(asic65_result_index);
	state_save_register_global(asic65_reset_state);
	state_save_register_global(asic65_last_bank);
	state_save_register_global_array(gate_matrix);
	state_save_register_global_array(gate_origin);
	state_save_register_global_2d_array(gate_point);
	state_save_register_global(gate_count);
	state_save_register_global(gate_point_index);
	state_save_register_global(gate_read_index);
}

