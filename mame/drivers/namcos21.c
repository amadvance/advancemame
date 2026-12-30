// license:BSD-3-Clause
// copyright-holders:Phil Stroffolino
/*
 * Namco System 21
 *
 *     There are at least three hardware variations, all of which are based on
 *     Namco System2:
 *
 *     1. Winning Run was a mass-produced prototype; it uses 3 68k CPUs; all others use 2 68k CPUs.
 *
 *     2. Cyber Sled uses 4xTMS320C25
 *
 *     3. Starblade uses 5xTMS320C20
 *
 * The main 68k CPUs populate a chunk of shared RAM with an display list describing a scene to be rendered.
 * The main CPUs also specify attributes for a master camera which provides additional global transformations.
 * The display list contains references to specific 3d objects and their position/orientation in 3d space.
 *
 * The master DSP parses the display list and applies high level geometry, emitting matrices and object
 * references.
 *
 * An intermediate device (*) expands object references to the primitive data from point ROMs interleaved with
 * local transforms, making this data available as input to the slave DSP.
 *
 * The slave DSP applies the view transform to each primitive's vertices, projection, and clipping,
 * and outputs quad descriptors.  Each quad has a reference color (shared across vertices),
 * and for each vertex the tuple: (screenx,screeny,z-code).  The z-code scalar accounts for depth bias.
 * A zbuffer is used while rendering quads.
 *
 * Starblade, Solvalou, Cyber Sled and Air Combat (5 C67 DSPs) are in namcos21_c67.c.
 *
 * STATUS:
 *     Winning Run
 *         ?
 *
 *     Winning Run 92
 *         ?
 *
 *     Driver's Eyes
 *         ?
 *
 * TODO:   Unify memory maps.
 *
 * TODO:   Fix emulation to support other games (likely caused by dspram16_r hacks).
 *
 * TODO:   Determine purpose of additional (unemulated) DSPs.  I believe they are additional slave DSPs that
 *         run in parallel, but it is difficult to know for sure without having access to the DSP bios code.
 *         The single slave DSP isn't powerful enough to update the polygon layer at 60fps.
 *
 * TODO:   (*) Extract master DSP's BIOS (via trojan if possible).
 *         Certain tasks currently implemented in C (see TransferDspData) are quite likely done explicitly
 *         by the master DSP.
 *
 * TODO:   Determine how "point ram" (tested by main 68k cpu on boot) is actually used.
 *
 * TODO:   namcoic.c: in StarBlade, the sprite list is stored at a different location during startup tests.
 *         Is there a register that controls this?
 *
 * TODO:   Starblade has some missing background graphics (i.e. the spaceport runway at
 *     beginning of stage#1, various large startship cruisers drifting in space, etc.
 *         Even with (mostly complete) DSP emulation, it is a complete mystery why this isn't working.
 *     The main CPU doesn't write descriptors for these objects in its display list, nor does it
 *     write any obvious "high level commands" to control background graphics sequencing.
 *
 * TODO:   CyberSled appears to use the "POSIRQ" feature seen in various Namco System 2 games for
 *         split screen effects.  This IRQ is triggered at a designated scanline.  Confirm that this
 *         works as expected.
 *
 * TODO:   Map lamps/vibration outputs as used by StarBlade (and possibly other titles).
 *         These likely involve the MCU.
 *
 * DSP RAM is shared with the 68000 CPUs and master DSP.
 * This memory map reflects DSP RAM as seen by the 68000 CPUs.
 *
 *     0x200000..0x2000ff  populated with ASCII Text during self-tests:
 *         ROM:
 *         RAM:
 *         PTR:
 *         SMU:
 *         IDC:
 *         CPU:ABORT
 *         DSP:
 *         CRC:OK  from cpu
 *         CRC:    from dsp
 *         ID:
 *         B-M:    P-M:    S-M:    SET UP
 *
 *     0x200100    status: 2=upload needed, 4=error (abort)
 *     0x200102    status
 *     0x200104    0x0002
 *     0x200106    addr written by main cpu
 *     0x20010a    checksum (starblade expects 0xed53)
 *     0x20010c    checksum (starblade expects 0xd5df)
 *     0x20010e    1 : upload-code-to-dsp request trigger
 *     0x200110    status
 *     0x200112    status
 *     0x200114    master dsp code size
 *     0x200116    slave dsp code size
 *     0x200120    upload source1 addr hi
 *     0x200122    upload source1 addr lo
 *     0x200124    upload source2 addr hi
 *     0x200126    upload source2 addr lo
 *
 *     0x200200    enable
 *     0x200202    status
 *     0x200206    work page select
 *
 *     0x208000..0x2080ff  camera attributes for page#0
 *     0x208200..0x208fff  3d object attribute display list for page#0
 *
 *     0x20c000..0x20c0ff  camera attributes for page#1
 *     0x20c200..0x20cfff  3d object attribute display list for page#1
 *
 * Thanks to Aaron Giles for originally making sense of the Point ROM data.
 *
 * Point data in ROMS (signed 24 bit words) encodes the 3d primitives.
 *
 * The first part of the Point ROMs is an address table.  The first entry serves
 * a special (unknown) purpose.
 *
 * Given an object index, this table provides an address into the second part of
 * the ROM.
 *
 * The second part of the ROM is a series of display lists.
 * This is a sequence of pointers to actual polygon data. There may be
 * more than one, and the list is terminated by $ffffff.
 *
 * The remainder of the ROM is a series of polygon data. The first word of each
 * entry is the length of the entry (in words, not counting the length word).
 *
 * The rest of the data in each entry is organized as follows:
 *
 * length (1 word)
 * unknown value (1 word) - this increments with each entry
 * vertex count (1 word) - the number of vertices encoded
 * unknown value (1 word) - almost always 0; depth bias
 * vertex list (n x 3 words)
 * quad count (1 word) - the number of quads to draw
 * quad primitives (n x 5 words) - indices of four verticies plus color code
 *
 * Board 1 : DSP Board - 1st PCB. (Uppermost)
 * DSP Type 1 : 4 x TMS320C25 connected x 4 x Namco Custom chip 67 (68 pin PLCC) (Cybersled)
 * DSP Type 2 : 5 x TMS320C20 (Starblade)
 * OSC: 40.000MHz
 * RAM: HM62832 x 2, M5M5189 x 4, ISSI IS61C68 x 16
 * ROMS: TMS27C040
 * Custom Chips:
 * 4 x Namco Custom 327 (24 pin NDIP), each one located next to a chip 67.
 * 4 x Namco Custom chip 342 (160 pin PQFP), there are 3 leds (red/green/yellow) connected to each 342 chip. (12 leds total)
 * 2 x Namco Custom 197 (28 pin NDIP)
 * Namco Custom chip 317 IDC (180 pin PQFP)
 * Namco Custom chip 195 (160 pin PQFP)
 * Board 2 : Unknown Board - 2nd PCB (no roms)
 * OSC: 20.000MHz
 * RAM: HM62256 x 10, 84256 x 4, CY7C128 x 5, M5M5178 x 4
 * OTHER Chips:
 * MB8422-90LP
 * L7A0565 316 (111) x 1 (100 PIN PQFP)
 * 150 (64 PIN PQFP)
 * 167 (128 PIN PQFP)
 * L7A0564 x 2 (100 PIN PQFP)
 * 157 x 16 (24 PIN NDIP)
 * Board 3 : CPU Board - 3rd PCB (looks very similar to Namco System 2 CPU PCB)
 * CPU: MC68000P12 x 2 @ 12 MHz (16-bit)
 * Sound CPU: MC68B09EP (3 MHz)
 * Sound Chips: C140 24-channel PCM (Sound Effects), YM2151 (Music), YM3012 (?)
 * XTAL: 3.579545 MHz
 * OSC: 49.152 MHz
 * RAM: MB8464 x 2, MCM2018 x 2, HM65256 x 4, HM62256 x 2
 *
 * Other Chips:
 * Sharp PC900 - Opto-isolator
 * Sharp PC910 - Opto-isolator
 * HN58C65P (EEPROM)
 * MB3771
 * MB87077-SK x 2 (24 pin NDIP, located in sound section)
 * LB1760 (16 pin DIP, located next to SYS87B-2B)
 * CY7C132 (48 PIN DIP)
 *
 * Namco Custom:
 * 148 x 2 (64 pin PQFP)
 * C68 (64 pin PQFP)
 * 139 (64 pin PQFP)
 * 137 (28 pin NDIP)
 * 149 (28 pin NDIP, near C68)
 * Board 4 : 4th PCB (bottom-most)
 * OSC: 38.76922 MHz
 * There is a 6 wire plug joining this PCB with the CPU PCB. It appears to be video cable (RGB, Sync etc..)
 * Jumpers:
 * JP7 INTERLACE = SHORTED (Other setting is NON-INTERLACE)
 * JP8 68000 = SHORTED (Other setting is 68020)
 * Namco Custom Chips:
 * C355 (160 pin PQFP)
 * 187 (120 pin PQFP)
 * 138 (64 pin PQFP)
 * 165 (28 pin NDIP)
 *
 * Air Combat by NAMCO
 * malcor
 *
 * Location        Device     File ID      Checksum
 * CPU68  1J       27C4001    MPR-L.AC1      9859   [ main program ]  [ rev AC1 ]
 * CPU68  3J       27C4001    MPR-U.AC1      97F1   [ main program ]  [ rev AC1 ]
 * CPU68  1J       27C4001    MPR-L.AC2      C778   [ main program ]  [ rev AC2 ]
 * CPU68  3J       27C4001    MPR-U.AC2      6DD9   [ main program ]  [ rev AC2 ]
 * CPU68  1C      MB834000    EDATA1-L.AC1   7F77   [    data      ]
 * CPU68  3C      MB834000    EDATA1-U.AC1   FA2F   [    data      ]
 * CPU68  3A      MB834000    EDATA-U.AC1    20F2   [    data      ]
 * CPU68  1A      MB834000    EDATA-L.AC1    9E8A   [    data      ]
 * CPU68  8J        27C010    SND0.AC1       71A8   [  sound prog  ]
 * CPU68  12B     MB834000    VOI0.AC1       08CF   [   voice 0    ]
 * CPU68  12C     MB834000    VOI1.AC1       925D   [   voice 1    ]
 * CPU68  12D     MB834000    VOI2.AC1       C498   [   voice 2    ]
 * CPU68  12E     MB834000    VOI3.AC1       DE9F   [   voice 3    ]
 * CPU68  4C        27C010    SPR-L.AC1      473B   [ slave prog L ]  [ rev AC1 ]
 * CPU68  6C        27C010    SPR-U.AC1      CA33   [ slave prog U ]  [ rev AC1 ]
 * CPU68  4C        27C010    SPR-L.AC2      08CE   [ slave prog L ]  [ rev AC2 ]
 * CPU68  6C        27C010    SPR-U.AC2      A3F1   [ slave prog U ]  [ rev AC2 ]
 * OBJ(B) 5S       HN62344    OBJ0.AC1       CB72   [ object data  ]
 * OBJ(B) 5X       HN62344    OBJ1.AC1       85E2   [ object data  ]
 * OBJ(B) 3S       HN62344    OBJ2.AC1       89DC   [ object data  ]
 * OBJ(B) 3X       HN62344    OBJ3.AC1       58FF   [ object data  ]
 * OBJ(B) 4S       HN62344    OBJ4.AC1       46D6   [ object data  ]
 * OBJ(B) 4X       HN62344    OBJ5.AC1       7B91   [ object data  ]
 * OBJ(B) 2S       HN62344    OBJ6.AC1       5736   [ object data  ]
 * OBJ(B) 2X       HN62344    OBJ7.AC1       6D45   [ object data  ]
 * OBJ(B) 17N     PLHS18P8    3P0BJ3         4342
 * OBJ(B) 17N     PLHS18P8    3POBJ4         1143
 * DSP    2N       HN62344    AC1-POIL.L     8AAF   [   DSP data   ]
 * DSP    2K       HN62344    AC1-POIL.L     CF90   [   DSP data   ]
 * DSP    2E       HN62344    AC1-POIH       4D02   [   DSP data   ]
 * DSP    17D     GAL16V8A    3PDSP5         6C00
 *
 * NOTE:  CPU68  - CPU board        2252961002  (2252971002)
 *        OBJ(B) - Object board     8623961803  (8623963803)
 *        DSP    - DSP board        8623961703  (8623963703)
 *        PGN(C) - PGN board        2252961300  (8623963600)
 *
 *        Namco System 21 Hardware
 *
 *        ROMs that have the same locations are different revisions
 *        of the same ROMs (AC1 or AC2).
 *
 * Jumper settings:
 *
 * Location    Position set    alt. setting
 *
 * CPU68 PCB:
 *
 *   JP2          /D-ST           /VBL
 *   JP3
 */

/*
 * Differences from MAME:
 *
 * - This is the legacy emulation of Winning Run and Driver's Eyes, with the
 *   DSPs and the polygon renderer of the original driver, not the modern
 *   namcos21.cpp and namcos21_de.cpp with the shared DSP and 3D devices.
 */
#include "driver.h"
#include "namcos2.h"
#include "cpu/m6809/m6809.h"
#include "cpu/tms32025/tms32025.h"
#include "namcoic.h"
#include "sound/2151intf.h"
#include "sound/c140.h"
#include "namcos21.h"

static UINT16* master_dsp_rom;
static UINT16* master_dsp_ram;
static UINT16* slave_dsp_rom;
static UINT16* slave_dsp_ram;

#define CPU_DSP_SLAVE_REGION REGION_CPU6

#define DSP_BUF_MAX (4096 * 8)
static struct {
	unsigned masterSourceAddr;
	UINT16 slaveInputBuffer[DSP_BUF_MAX];
	size_t slaveInputSize;
	unsigned slaveSourceAddr;

	UINT16 slaveOutputBuffer[DSP_BUF_MAX];
	unsigned slaveOutputSize;

	UINT16 masterDirectDrawBuffer[256];
	unsigned masterDirectDrawSize;
} dsp_state, * mpDspState = &dsp_state;

/* state of the functions */
static int dspram16_count;

/*static*/ void
UpdatePolyFrameBufferAndResetDSPs(void)
{
	memset(mpDspState, 0, sizeof(*mpDspState));
	cpunum_set_input_line(4, INPUT_LINE_RESET, PULSE_LINE); /* DSP: master */
	cpunum_set_input_line(5, INPUT_LINE_RESET, PULSE_LINE); /* DSP: slave */
	namcos21_ClearPolyFrameBuffer();
}

/* globals (shared by videohrdw/namcos21.c) */
UINT16* namcos21_dspram16;
UINT16* namcos21_spritepos;

/* private data */
static UINT16* mpDataROM;
static UINT16* mpSharedRAM1;
static UINT8* mpDualPortRAM;
static UINT16 namcos21_dsp_control[1];

/**
 * Memory handlers for shared DSP RAM (used to pass 3d parameters)
 */
static READ16_HANDLER(uploadhack_r)
{ /* used for memory reads from fake adddress 0xfffffe */
	return 0;
}

void namcos21_enabledsps(void)
{
	master_dsp_rom[1] = 0x0100;
	slave_dsp_rom[1] = 0x0100;
}

static READ16_HANDLER(dspram16_r)
{
	if (namcos21_dspram16[0] == 0x524f) { /* "RO"(M) */
		/* the check above is done so we don't interfere with the DSPRAM test */
		namcos21_dspram16[0x100 / 2] = 2; /* status to fake working DSP */
		namcos21_dspram16[0x102 / 2] = 2; /* status to fake working DSP */
		namcos21_dspram16[0x110 / 2] = 2; /* status to fake working DSP */
		namcos21_dspram16[0x112 / 2] = 0; /* status to fake working DSP */

		/*
		 * The DSPs provide the 68k CPUs with a list of memory chunks to copy.
		 * This is done at boot time, and doesn't appear to actually do anything
		 * important.  For now, we pass artifically constructed parameters that
		 * cause no memory copies to take place.
		 */
		namcos21_dspram16[0x120 / 2] = 0xfffffe >> 16;
		namcos21_dspram16[0x122 / 2] = 0xfffffe & 0xffff;
		namcos21_dspram16[0x124 / 2] = 0xfffffe >> 16;
		namcos21_dspram16[0x126 / 2] = 0xfffffe & 0xffff;

		if (namcos21_dspram16[0x128 / 2] == 1) { /* ??? */
			namcos21_dspram16[0x102 / 2] = 1;
		}

		switch (offset) {
		case 0x010a / 2 :
		case 0x010c / 2 :
			logerror("crc read: %d:0x%08x\n", cpu_getactivecpu(), activecpu_get_pc());
			break;
		default :
			break;
		}

		if (namcos21_dspram16[0x10e / 2] == 0x0001) {
			int i;
			unsigned len;

			/*
			 * This signals that a large chunk of code/data has been written by the main CPU.
			 * The 68k CPU waits for this flag to be cleared.
			 */
			logerror("%d:0x%x upload %d\n",
				cpu_getactivecpu(),
				activecpu_get_pc(),
				dspram16_count++);

			namcos21_dspram16[0x10e / 2] = 0; /* ack */

			/* upload to master dsp */
			len = namcos21_dspram16[0x114 / 2];
			if (len) {
				logerror("upload master\n");
				for ( i = 0; i < len; i++ ) {
					master_dsp_ram[i] = namcos21_dspram16[0x2000 / 2 + i];
				}
				master_dsp_rom[1] = 0x0100;
			}

			/* upload to slave dsp(s) */
			len = namcos21_dspram16[0x116 / 2];
			if (len) {
				logerror("upload slave\n");
				for ( i = 0; i < len; i++ ) {
					slave_dsp_ram[i] = namcos21_dspram16[0xa000 / 2 + i];
				}
				slave_dsp_rom[1] = 0x0100;
			}
		}
	}
	return namcos21_dspram16[offset];
}

static WRITE16_HANDLER(dspram16_w)
{
	COMBINE_DATA(&namcos21_dspram16[offset]);
	if (offset == 0x103) {
		cpu_yield(); /* hack; synchronization for solvalou */
	}
} /* dspram16_w */

static READ16_HANDLER(dsp_port1_r)
{ /* PDP status */
	return 0x8000;
}
static READ16_HANDLER(dsp_port2_r)
{ /* PDP kick */
	return 0;
}

static WRITE16_HANDLER(dsp_port2_w)
{ /* PDP addr set */
	mpDspState->masterSourceAddr = data;
	logerror("port2_w(PDP ADDR): 0x%04x\n", data);
}
static READ16_HANDLER(dsp_port3_r)
{ /* trigger; XF-related? */
	logerror("port3_r(PDP trigger)\n");
	return 0;
}
static WRITE16_HANDLER(dsp_port4_w)
{ /* PDP mode */
	logerror("port4_w(0x%04x)\n", data);
}
static READ16_HANDLER(dsp_port8_r)
{ /* slave status? */
	return 0x0001;
}
static READ16_HANDLER(dsp_port9_r)
{ /* unk status; pre-transmit */
	return 0x0000;
}
static WRITE16_HANDLER(dsp_porta_w)
{ /* unk enable; 0 or 1 */
	logerror("porta_w(0x%04x)\n", data);
}
static WRITE16_HANDLER(dsp_portb_w)
{
	logerror("portb_w(0x%04x)\n", data);
	if (data != 1) { /* only 0->1 transition triggers */
		return;
	}
	if (mpDspState->masterDirectDrawSize == 13) {
		int i;
		int sx[4], sy[4], zcode[4];
		int color = mpDspState->masterDirectDrawBuffer[0];
		for ( i = 0; i < 4; i++ ) {
			sx[i] = NAMCOS21_POLY_FRAME_WIDTH / 2 + (INT16)mpDspState->masterDirectDrawBuffer[i * 3 + 1];
			sy[i] = NAMCOS21_POLY_FRAME_HEIGHT / 2 + (INT16)mpDspState->masterDirectDrawBuffer[i * 3 + 2];
			zcode[i] = mpDspState->masterDirectDrawBuffer[i * 3 + 3];
			logerror("#%d:{%4d,%4d,0x%04x},color=0x%x\n", i, sx[i], sy[i], zcode[i], color);
		}
		if (color & 0x8000) {
			namcos21_DrawQuad(sx, sy, zcode, color);
		} else {
			logerror("indirection used w/ direct draw?\n");
		}
	}
	mpDspState->masterDirectDrawSize = 0;
}
static WRITE16_HANDLER(dsp_portc_w)
{ /* enqueue data for direct-drawn poly */
	logerror("portc_w(0x%04x)\n", data);
	if (mpDspState->masterDirectDrawSize < DSP_BUF_MAX) {
		mpDspState->masterDirectDrawBuffer[mpDspState->masterDirectDrawSize++] = data;
	} else {
		logerror("portc overflow\n");
	}
} /* dsp_portc_w */

static WRITE16_HANDLER(dspcuskey_w)
{
}

static READ16_HANDLER(dspcuskey_r)
{
	return 0;
}

static ADDRESS_MAP_START(master_dsp_program, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x0000, 0x01ff) AM_READ(MRA16_ROM) AM_BASE(&master_dsp_rom) /* internal ROM */
	AM_RANGE(0x8000, 0x8fff) AM_READ(MRA16_ROM) AM_BASE(&master_dsp_ram) /* uploaded code */
ADDRESS_MAP_END

static ADDRESS_MAP_START(master_dsp_data, ADDRESS_SPACE_DATA, 16)
	AM_RANGE(0x2000, 0x200f) AM_READ(dspcuskey_r) AM_WRITE(dspcuskey_w)
	AM_RANGE(0x8000, 0xffff) AM_READ(dspram16_r) AM_WRITE(dspram16_w) /* 0x8000 words */
ADDRESS_MAP_END

static ADDRESS_MAP_START(master_dsp_io, ADDRESS_SPACE_IO, 16)
	AM_RANGE(0x01, 0x01) AM_READ(dsp_port1_r)
	AM_RANGE(0x02, 0x02) AM_READ(dsp_port2_r) AM_WRITE(dsp_port2_w)
	AM_RANGE(0x03, 0x03) AM_READ(dsp_port3_r)
	AM_RANGE(0x04, 0x04) AM_WRITE(dsp_port4_w)
	AM_RANGE(0x08, 0x08) AM_READ(dsp_port8_r)
	AM_RANGE(0x09, 0x09) AM_READ(dsp_port9_r)
	AM_RANGE(0x0a, 0x0a) AM_WRITE(dsp_porta_w)
	AM_RANGE(0x0b, 0x0b) AM_WRITE(dsp_portb_w)
	AM_RANGE(0x0c, 0x0c) AM_WRITE(dsp_portc_w)
	AM_RANGE(TMS32025_HOLD, TMS32025_HOLD)  AM_READ(MRA16_NOP)
	AM_RANGE(TMS32025_HOLDA, TMS32025_HOLDA) AM_WRITE(MWA16_NOP)
	AM_RANGE(TMS32025_XF, TMS32025_XF)    AM_WRITE(MWA16_NOP)
ADDRESS_MAP_END

static void
TransmitWordToSlave(UINT16 data)
{
	if (mpDspState->slaveInputSize < DSP_BUF_MAX) {
		mpDspState->slaveInputBuffer[mpDspState->slaveInputSize++] = data;
	} else {
		logerror("slave input buffer overflow\n");
	}
}

/*
 * On real hardware, the behavior below is almost certainly implemented
 * in DSP bios code, triggered from timer interrupts.
 */
static void
TransferDspData(void)
{
	if (mpDspState->masterSourceAddr >= 0x8000 &&
		mpDspState->masterSourceAddr &&
		mpDspState->slaveSourceAddr >= mpDspState->slaveInputSize) {
		const INT32* pPointData = (INT32*)memory_region(REGION_USER2);
		const UINT16* pSource = &namcos21_dspram16[mpDspState->masterSourceAddr - 0x8000];

		mpDspState->slaveInputSize = 0;
		mpDspState->slaveSourceAddr = 0;

		for (;;) {
			int i;
			UINT16 code = *pSource++;
			if (code == 0xffff) {
				UINT16 addr = *pSource++;
				mpDspState->masterSourceAddr = addr;
				return;
			} else if (code == 1) {
				logerror("PDP NOP?\n");
				pSource += code;
			} else if (code == 0x18) {
				TransmitWordToSlave(code);
				for ( i = 0; i < code; i++ ) {
					TransmitWordToSlave(pSource[i]);
				}
				pSource += code;
			} else {
				UINT16 len = *pSource++;
				INT32 masterAddr = pPointData[code];
				for (;;) {
					INT32 subAddr = pPointData[masterAddr++];
					if (subAddr == 0xffffff) {
						break;
					} else {
						int primWords = (UINT16)(pPointData[subAddr++]);
						TransmitWordToSlave(len);

						for ( i = 0; i < len; i++ ) {
							TransmitWordToSlave(pSource[i]);
						}

						TransmitWordToSlave(primWords);
						for ( i = 0; i < primWords; i++ ) {
							TransmitWordToSlave((UINT16)pPointData[subAddr + i]);
						}
					}
				} /* for(;;) */
				pSource += len;
			} /* if( code ... ) */
		} /* for(;;) */
	}
} /* TransferDspData */

static const INT32*
FindPrimitiveDataBySurfaceID(int surfID)
{
	const INT32* pPointData = (INT32*)memory_region(REGION_USER2);
	INT32 last = pPointData[0];
	int i;
	for ( i = 1; i < last; i++ ) {
		INT32 masterAddr = pPointData[i];
		for (;;) {
			INT32 subAddr = pPointData[masterAddr++];
			if (subAddr == 0xffffff) {
				break;
			} else {
				UINT16 len = pPointData[subAddr + 0];
				if (len > 2) {
					int id = pPointData[subAddr + 1];
					UINT16 vertexCount = pPointData[subAddr + 2];
					if (id == surfID) {
						unsigned offs = subAddr + 4 + vertexCount * 3;
						return &pPointData[offs];
					}
				}
			}
		}
	}
	return NULL;
} /* FindPrimitiveDataBySurfaceID */

static void
RenderSlaveOutput(UINT16 data)
{
	if (mpDspState->slaveOutputSize >= 4096) {
		logerror("FATAL ERROR: SLAVE OVERFLOW\n");
		return;
	}
	mpDspState->slaveOutputBuffer[mpDspState->slaveOutputSize++] = data;
	if (1) {
		UINT16* pSource = mpDspState->slaveOutputBuffer;
		UINT16 count = *pSource++;
		if (count && mpDspState->slaveOutputSize > count) {
			UINT16 surfaceID = *pSource++;
			UINT16* pVertexList = pSource;
			int sx[4], sy[4], zcode[4];
			int j;
			if (surfaceID & 0x8000) {
				for ( j = 0; j < 4; j++ ) {
					sx[j] = NAMCOS21_POLY_FRAME_WIDTH / 2 + (INT16)pVertexList[3 * j + 0];
					sy[j] = NAMCOS21_POLY_FRAME_HEIGHT / 2 + (INT16)pVertexList[3 * j + 1];
					zcode[j] = pVertexList[3 * j + 3];
				}
				namcos21_DrawQuad(sx, sy, zcode, surfaceID & 0x7fff);
			} else if (surfaceID) {
				const INT32* pSurf = FindPrimitiveDataBySurfaceID(surfaceID);
				if (pSurf) {
					UINT16 surfCount = *pSurf++;
					while (surfCount--) {
						UINT16 color;
						for ( j = 0; j < 4; j++ ) {
							UINT16 vi = *pSurf++;
							sx[j] = NAMCOS21_POLY_FRAME_WIDTH / 2 + (INT16)pVertexList[3 * vi + 0];
							sy[j] = NAMCOS21_POLY_FRAME_HEIGHT / 2 + (INT16)pVertexList[3 * vi + 1];
							zcode[j] = pVertexList[3 * vi + 2];
						}
						color = *pSurf++;
						namcos21_DrawQuad(sx, sy, zcode, color);
					} /* while( surfCount) */
				} /* if( pSurf ) */
			} /* if( surfaceID ) */
			mpDspState->slaveOutputSize = 0;
		}
	}
} /* RenderSlaveOutput */

static size_t
GetInputBytesAvailableForSlave(void)
{
	return mpDspState->slaveInputSize - mpDspState->slaveSourceAddr;
} /* GetInputBytesAvailableForSlave */

static READ16_HANDLER(slave_port2_r)
{
	UINT16 result;
	TransferDspData();
	result = GetInputBytesAvailableForSlave();
	if (result) {
		logerror("%x : slave port2_r : 0x%04x\n", activecpu_get_pc(), result);
	}
	return result;
} /* slave_port2_r */

static READ16_HANDLER(slave_port0_r)
{ /* read data */
	UINT16 result;
	TransferDspData();
	if (GetInputBytesAvailableForSlave() > 0) { /* data is available */
		result = mpDspState->slaveInputBuffer[mpDspState->slaveSourceAddr++];
	} else {
		result = 0;
	}
	logerror("%x : slave port0_r : 0x%04x\n", activecpu_get_pc(), result);
	return result;
} /* slave_port0_r */

static READ16_HANDLER(slave_port3_r)
{ /* number of bytes in output buffer (slave blocks if too large) */
	UINT16 result = 0;
	return result;
}

static WRITE16_HANDLER(slave_port0_w)
{
	logerror("%x : slave port0_w : 0x%04x\n", activecpu_get_pc(), data);
	RenderSlaveOutput(data);
}

static WRITE16_HANDLER(slave_port3_w)
{ /* ack? */
	logerror("%x : slave port3_w : 0x%04x\n", activecpu_get_pc(), data);
} /* slave_port3_w */

static WRITE16_HANDLER(slave_XF_output_w)
{
	/*
	 * Trigger update of framebuffer and reset slave/master.
	 * This is probably NOT how real hardware works.
	 */
	if (data == 0) {
		UpdatePolyFrameBufferAndResetDSPs();
	}
} /* slave_XF_output_w */

static ADDRESS_MAP_START(slave_dsp_program, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x0000, 0x01ff) AM_READ(MRA16_ROM) AM_BASE(&slave_dsp_rom) /* internal ROM */
	AM_RANGE(0x8000, 0x8fff) AM_READ(MRA16_ROM) AM_BASE(&slave_dsp_ram) /* uploaded code */
ADDRESS_MAP_END

static ADDRESS_MAP_START(slave_dsp_data, ADDRESS_SPACE_DATA, 16)
ADDRESS_MAP_END

static ADDRESS_MAP_START(slave_dsp_io, ADDRESS_SPACE_IO, 16)
	AM_RANGE(0x00, 0x00) AM_READ(slave_port0_r) AM_WRITE(slave_port0_w)
	AM_RANGE(0x02, 0x02) AM_READ(slave_port2_r)
	AM_RANGE(0x03, 0x03) AM_READ(slave_port3_r) AM_WRITE(slave_port3_w)
	AM_RANGE(TMS32025_HOLD, TMS32025_HOLD)  AM_READ(MRA16_NOP)
	AM_RANGE(TMS32025_HOLDA, TMS32025_HOLDA) AM_WRITE(MWA16_NOP)
	AM_RANGE(TMS32025_XF, TMS32025_XF)    AM_WRITE(slave_XF_output_w)
ADDRESS_MAP_END

static WRITE16_HANDLER(namcos21_dsp_control_w)
{ /* serial output; used to pump bits and possibly to trigger IRQs on master DSP */
	static int code;
	static int prev;
	int cur;
	COMBINE_DATA(&namcos21_dsp_control[offset]);
	cur = namcos21_dsp_control[offset];
	if ((prev ^ cur) & 4) {
		code <<= 1;
		code |= cur & 1;
		code &= 0x1ff;
	}
}

static READ16_HANDLER(namcos21_dsp_control_r)
{
	return namcos21_dsp_control[offset];
}

#define PTRAM_SIZE 0x20000
static UINT8* ptram;
static unsigned int ptram_addr;

static WRITE16_HANDLER(namcos21_dsp_data_w)
{
	ptram[ptram_addr++] = data;
	ptram_addr &= (PTRAM_SIZE - 1);
}

static READ16_HANDLER(namcos21_dsp_data_r)
{
	return ptram[ptram_addr];
}

/**
 * Dual port ram memory handlers
 */
static READ16_HANDLER(namcos2_68k_dualportram_word_r)
{
	return mpDualPortRAM[offset];
}

static WRITE16_HANDLER(namcos2_68k_dualportram_word_w)
{
	if (ACCESSING_LSB) {
		mpDualPortRAM[offset] = data & 0xff;
	}
}

static READ8_HANDLER(namcos2_dualportram_byte_r)
{
	return mpDualPortRAM[offset];
}

static WRITE8_HANDLER(namcos2_dualportram_byte_w)
{
	mpDualPortRAM[offset] = data;
}

/**
 * Shared RAM memory handlers
 */
static READ16_HANDLER(shareram1_r)
{
	return mpSharedRAM1[offset];
}

static WRITE16_HANDLER(shareram1_w)
{
	COMBINE_DATA(&mpSharedRAM1[offset]);
}

/**
 * Some games have read-only areas where more ROMs are mapped
 */
static READ16_HANDLER(data_r)
{
	return mpDataROM[offset];
}

static READ16_HANDLER(data2_r)
{
	return mpDataROM[0x100000 / 2 + offset];
}

/**
 * Palette memory handlers
 */
static READ16_HANDLER(paletteram16_r)
{
	return paletteram16[offset];
}

static WRITE16_HANDLER(paletteram16_w)
{
	COMBINE_DATA(&paletteram16[offset]);
}

static WRITE16_HANDLER(NAMCO_C139_SCI_buffer_w)
{
}
static READ16_HANDLER(NAMCO_C139_SCI_buffer_r)
{
	return 0;
}

static WRITE16_HANDLER(NAMCO_C139_SCI_register_w)
{
}
static READ16_HANDLER(NAMCO_C139_SCI_register_r)
{
	return 0;
}

static WRITE16_HANDLER(unk_48000X_w)
{
	/* 0x400 bytes - gamma table? */
}
static UINT16 namcos21_unk_reg;
WRITE16_HANDLER(namcos21_unk_reg_w)
{
	/* 0x40 or 0x00 */
	COMBINE_DATA(&namcos21_unk_reg);
}
static READ16_HANDLER(namcos21_unk_reg_r)
{
	/* 0x40 or 0x00 */
	return namcos21_unk_reg;
}

static ADDRESS_MAP_START(namcos21_68k_master, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_READ(MRA16_ROM) AM_WRITE(MWA16_ROM)
	AM_RANGE(0x100000, 0x10ffff) AM_READ(MRA16_RAM) AM_WRITE(MWA16_RAM) /* private work RAM */
	AM_RANGE(0x180000, 0x183fff) AM_READ(NAMCOS2_68K_EEPROM_R) AM_WRITE(NAMCOS2_68K_EEPROM_W) AM_BASE(&namcos2_eeprom) AM_SIZE(&namcos2_eeprom_size)
	AM_RANGE(0x1c0000, 0x1fffff) AM_READ(namcos2_68k_master_C148_r) AM_WRITE(namcos2_68k_master_C148_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(namcos21_68k_slave, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x0fffff) AM_READ(MRA16_ROM) AM_WRITE(MWA16_ROM)
	AM_RANGE(0x100000, 0x13ffff) AM_READ(MRA16_RAM) AM_WRITE(MWA16_RAM) /* private work RAM */
	AM_RANGE(0x1c0000, 0x1fffff) AM_READ(namcos2_68k_slave_C148_r) AM_WRITE(namcos2_68k_slave_C148_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(namcos21_68k_common, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x200000, 0x20ffff) AM_READ(dspram16_r) AM_WRITE(dspram16_w) AM_BASE(&namcos21_dspram16)
	AM_RANGE(0x280000, 0x280001) AM_WRITE(MWA16_NOP) /* written once on startup */
	AM_RANGE(0x400000, 0x400001) AM_READ(namcos21_dsp_control_r) AM_WRITE(namcos21_dsp_control_w)
	AM_RANGE(0x440000, 0x440001) AM_READ(namcos21_dsp_data_r) AM_WRITE(namcos21_dsp_data_w)
	AM_RANGE(0x700000, 0x71ffff) AM_READ(namco_obj16_r) AM_WRITE(namco_obj16_w)
	AM_RANGE(0x720000, 0x720007) AM_READ(namco_spritepos16_r) AM_WRITE(namco_spritepos16_w)
	AM_RANGE(0x740000, 0x75ffff) AM_READ(paletteram16_r) AM_WRITE(paletteram16_w) AM_BASE(&paletteram16)
	AM_RANGE(0x760000, 0x760001) AM_READ(namcos21_unk_reg_r) AM_WRITE(namcos21_unk_reg_w)
	AM_RANGE(0x800000, 0x8fffff) AM_READ(data_r)
	AM_RANGE(0x900000, 0x90ffff) AM_READ(shareram1_r) AM_WRITE(shareram1_w) AM_BASE(&mpSharedRAM1)
	AM_RANGE(0xa00000, 0xa00fff) AM_READ(namcos2_68k_dualportram_word_r) AM_WRITE(namcos2_68k_dualportram_word_w)
	AM_RANGE(0xb00000, 0xb03fff) AM_READ(NAMCO_C139_SCI_buffer_r) AM_WRITE(NAMCO_C139_SCI_buffer_w)
	AM_RANGE(0xb80000, 0xb8000f) AM_READ(NAMCO_C139_SCI_register_r) AM_WRITE(NAMCO_C139_SCI_register_w)
	AM_RANGE(0xc00000, 0xcfffff) AM_READ(data2_r) /* Cyber Sled */
	AM_RANGE(0xd00000, 0xdfffff) AM_READ(data2_r)
	AM_RANGE(0xfffffe, 0xffffff) AM_READ(uploadhack_r)
ADDRESS_MAP_END

/*
 * Winning Run is prototype "System21" hardware that shares
 * very little with the final design.
 */

#define WINRUN_MAX_POLY_PARAM 4096
static UINT16 winrun_dspcomram[0x2000];
static UINT16 winrun_dspcomram_control[8];
static UINT16 winrun_poly_buf[WINRUN_MAX_POLY_PARAM];
static int winrun_poly_index;
static UINT32 winrun_pointrom_addr;
static UINT16* winrun_polydata, * winrun_dspbios, * winrun_gpucomram;

static READ16_HANDLER(winrun_dspcomram_r)
{
	int bank = 1 - (winrun_dspcomram_control[0x4 / 2] & 1);
	UINT16* mem = &winrun_dspcomram[0x1000 * bank];
	return mem[offset];
}
static WRITE16_HANDLER(winrun_dspcomram_w)
{
	int bank = 1 - (winrun_dspcomram_control[0x4 / 2] & 1);
	UINT16* mem = &winrun_dspcomram[0x1000 * bank];
	COMBINE_DATA(&mem[offset]);
}

static READ16_HANDLER(winrun_cuskey_r)
{
	int pc = activecpu_get_pc();
	switch (pc) {
	case 0x0064 :
		return 0xFEBB;
	case 0x006c :
		return 0xFFFF;
	case 0x0073 :
		return 0x0144;

	case 0x0075 :
		return 0x24;

	default :
		break;
	}
	return 0;
}

static WRITE16_HANDLER(winrun_cuskey_w)
{
}

static void
winrun_flushpoly(void)
{
	if (winrun_poly_index > 0) {
		const UINT16* pSource = winrun_poly_buf;
		UINT16 color;
		int sx[4], sy[4], zcode[4];
		int j;
		color = *pSource++;
		if (color & 0x8000) {
			for ( j = 0; j < 4; j++ ) {
				sx[j] = NAMCOS21_POLY_FRAME_WIDTH / 2 + (INT16)*pSource++;
				sy[j] = NAMCOS21_POLY_FRAME_HEIGHT / 2 + (INT16)*pSource++;
				zcode[j] = *pSource++;
			}
			namcos21_DrawQuad(sx, sy, zcode, color & 0x7fff);
		} else {
			int quad_idx = color * 6;
			for (;;) {
				UINT8 code = ptram[quad_idx++];
				color = ptram[quad_idx++];
				for ( j = 0; j < 4; j++ ) {
					UINT8 vi = ptram[quad_idx++];
					sx[j] = NAMCOS21_POLY_FRAME_WIDTH / 2 + (INT16)pSource[vi * 3 + 0];
					sy[j] = NAMCOS21_POLY_FRAME_HEIGHT / 2 + (INT16)pSource[vi * 3 + 1];
					zcode[j] = pSource[vi * 3 + 2];
				}
				namcos21_DrawQuad(sx, sy, zcode, color & 0x7fff);
				if (code & 0x80) {
					break;
				}
			}
		}
		winrun_poly_index = 0;
	}
}

static READ16_HANDLER(winrun_poly_reset_r)
{
	winrun_flushpoly();
	return 0;
}

static WRITE16_HANDLER(winrun_dsp_render_w)
{
	if (winrun_poly_index < WINRUN_MAX_POLY_PARAM) {
		winrun_poly_buf[winrun_poly_index++] = data;
	} else {
		logerror("WINRUN_POLY_OVERFLOW\n");
	}
}

static WRITE16_HANDLER(winrun_dsp_pointrom_addr_w)
{
	if (offset == 0) {
		winrun_pointrom_addr = data;
	} else {
		winrun_pointrom_addr |= (data << 16);
	}
}

static READ16_HANDLER(winrun_dsp_pointrom_data_r)
{
	UINT16* ptrom = (UINT16*)memory_region(REGION_USER2);
	return ptrom[(winrun_pointrom_addr++) & 0x3ffff];
}

static WRITE16_HANDLER(winrun_dsp_complete_w)
{
	if (data) {
		winrun_flushpoly();
		cpunum_set_input_line(5, INPUT_LINE_RESET, PULSE_LINE);
		namcos21_ClearPolyFrameBuffer();
	}
}

static READ16_HANDLER(winrun_table_r)
{
	return winrun_polydata[offset];
}

static ADDRESS_MAP_START(winrun_dsp_program, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x0000, 0x0fff) AM_READ(MRA16_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(winrun_dsp_data, ADDRESS_SPACE_DATA, 16)
	AM_RANGE(0x2000, 0x200f) AM_READWRITE(winrun_cuskey_r, winrun_cuskey_w)
	AM_RANGE(0x4000, 0x4fff) AM_READWRITE(winrun_dspcomram_r, winrun_dspcomram_w)
	AM_RANGE(0x8000, 0xffff) AM_READ(winrun_table_r)
ADDRESS_MAP_END

static ADDRESS_MAP_START(winrun_dsp_io, ADDRESS_SPACE_IO, 16)
	AM_RANGE(0x08, 0x09) AM_READWRITE(winrun_dsp_pointrom_data_r, winrun_dsp_pointrom_addr_w)
	AM_RANGE(0x0a, 0x0a) AM_WRITE(winrun_dsp_render_w)
	AM_RANGE(0x0b, 0x0b) AM_WRITE(MWA16_NOP)
	AM_RANGE(0x0c, 0x0c) AM_WRITE(winrun_dsp_complete_w)
	AM_RANGE(TMS32025_BIO, TMS32025_BIO)   AM_READ(winrun_poly_reset_r)
	AM_RANGE(TMS32025_HOLD, TMS32025_HOLD)  AM_READ(MRA16_NOP)
	AM_RANGE(TMS32025_HOLDA, TMS32025_HOLDA) AM_WRITE(MWA16_NOP)
	AM_RANGE(TMS32025_XF, TMS32025_XF)    AM_WRITE(MWA16_NOP)
ADDRESS_MAP_END

static READ16_HANDLER(gpu_data_r)
{
	const UINT16* pSrc = (UINT16*)memory_region(REGION_USER3);
	return pSrc[offset];
}

static READ16_HANDLER(winrun_gpucomram_r)
{
	return winrun_gpucomram[offset];
}
static WRITE16_HANDLER(winrun_gpucomram_w)
{
	COMBINE_DATA(&winrun_gpucomram[offset]);
}

static WRITE16_HANDLER(winrun_dspbios_w)
{
	COMBINE_DATA(&winrun_dspbios[offset]);
	if (offset == 0xfff) {
		UINT16* mem = (UINT16*)memory_region(REGION_CPU6);
		memcpy(mem, winrun_dspbios, 0x2000);
	}
}

static READ16_HANDLER(winrun_68k_dspcomram_r)
{
	int bank = winrun_dspcomram_control[0x4 / 2] & 1;
	UINT16* mem = &winrun_dspcomram[0x1000 * bank];
	return mem[offset];
}

static WRITE16_HANDLER(winrun_68k_dspcomram_w)
{
	int bank = winrun_dspcomram_control[0x4 / 2] & 1;
	UINT16* mem = &winrun_dspcomram[0x1000 * bank];
	COMBINE_DATA(&mem[offset]);
}

static READ16_HANDLER(winrun_dspcomram_control_r)
{
	return winrun_dspcomram_control[offset];
}

static WRITE16_HANDLER(winrun_dspcomram_control_w)
{
	COMBINE_DATA(&winrun_dspcomram_control[offset]);
}

static INTERRUPT_GEN(namcos2_gpu_vblank)
{
	namcos2_68k_gpu_vblank();
}

static WRITE16_HANDLER(winrun_pointram_control_w)
{
	ptram_addr = 0;
}

static ADDRESS_MAP_START(am_master_winrun, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x03ffff) AM_READ(MRA16_ROM)
	AM_RANGE(0x100000, 0x10ffff) AM_RAM
	AM_RANGE(0x180000, 0x183fff) AM_READWRITE(NAMCOS2_68K_EEPROM_R, NAMCOS2_68K_EEPROM_W) AM_BASE(&namcos2_eeprom) AM_SIZE(&namcos2_eeprom_size)
	AM_RANGE(0x1c0000, 0x1fffff) AM_READWRITE(namcos2_68k_master_C148_r, namcos2_68k_master_C148_w)
	AM_RANGE(0x250000, 0x25ffff) AM_RAM AM_BASE(&winrun_polydata)
	AM_RANGE(0x260000, 0x26ffff) AM_RAM
	AM_RANGE(0x280000, 0x281fff) AM_WRITE(winrun_dspbios_w) AM_BASE(&winrun_dspbios)
	AM_RANGE(0x380000, 0x38000f) AM_READWRITE(winrun_dspcomram_control_r, winrun_dspcomram_control_w)
	AM_RANGE(0x3c0000, 0x3c1fff) AM_READWRITE(winrun_68k_dspcomram_r, winrun_68k_dspcomram_w)
	AM_RANGE(0x400000, 0x400001) AM_WRITE(winrun_pointram_control_w)
	AM_RANGE(0x440000, 0x440001) AM_READWRITE(namcos21_dsp_data_r, namcos21_dsp_data_w)
	AM_RANGE(0x600000, 0x60ffff) AM_READWRITE(winrun_gpucomram_r, winrun_gpucomram_w)
	AM_RANGE(0x800000, 0x87ffff) AM_READ(data_r)
	AM_RANGE(0x900000, 0x90ffff) AM_READWRITE(shareram1_r, shareram1_w) AM_BASE(&mpSharedRAM1)
	AM_RANGE(0xa00000, 0xa00fff) AM_READWRITE(namcos2_68k_dualportram_word_r, namcos2_68k_dualportram_word_w)
	AM_RANGE(0xb00000, 0xb03fff) AM_READWRITE(NAMCO_C139_SCI_buffer_r, NAMCO_C139_SCI_buffer_w)
	AM_RANGE(0xb80000, 0xb8000f) AM_READWRITE(NAMCO_C139_SCI_register_r, NAMCO_C139_SCI_register_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(am_slave_winrun, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x03ffff) AM_READ(MRA16_ROM)
	AM_RANGE(0x100000, 0x13ffff) AM_RAM
	AM_RANGE(0x1c0000, 0x1fffff) AM_READWRITE(namcos2_68k_slave_C148_r, namcos2_68k_slave_C148_w)
	AM_RANGE(0x600000, 0x60ffff) AM_READWRITE(winrun_gpucomram_r, winrun_gpucomram_w)
	AM_RANGE(0x800000, 0x87ffff) AM_READ(data_r)
	AM_RANGE(0x900000, 0x90ffff) AM_READWRITE(shareram1_r, shareram1_w)
	AM_RANGE(0xa00000, 0xa00fff) AM_READWRITE(namcos2_68k_dualportram_word_r, namcos2_68k_dualportram_word_w)
	AM_RANGE(0xb00000, 0xb03fff) AM_READWRITE(NAMCO_C139_SCI_buffer_r, NAMCO_C139_SCI_buffer_w)
	AM_RANGE(0xb80000, 0xb8000f) AM_READWRITE(NAMCO_C139_SCI_register_r, NAMCO_C139_SCI_register_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(am_gpu_winrun, ADDRESS_SPACE_PROGRAM, 16)
	AM_RANGE(0x000000, 0x07ffff) AM_READ(MRA16_ROM)
	AM_RANGE(0x100000, 0x100001) AM_READWRITE(winrun_gpu_color_r, winrun_gpu_color_w)
	AM_RANGE(0x180000, 0x19ffff) AM_RAM
	AM_RANGE(0x1c0000, 0x1fffff) AM_READWRITE(namcos2_68k_gpu_C148_r, namcos2_68k_gpu_C148_w)
	AM_RANGE(0x200000, 0x20ffff) AM_RAM AM_BASE(&winrun_gpucomram)
	AM_RANGE(0x400000, 0x41ffff) AM_READWRITE(paletteram16_r, paletteram16_w) AM_BASE(&paletteram16)
	AM_RANGE(0x600000, 0x6fffff) AM_READ(gpu_data_r)
	AM_RANGE(0xc00000, 0xcfffff) AM_READWRITE(winrun_gpu_videoram_r, winrun_gpu_videoram_w)
	AM_RANGE(0xd00000, 0xd0000f) AM_READWRITE(winrun_gpu_register_r, winrun_gpu_register_w)

ADDRESS_MAP_END

static ADDRESS_MAP_START(readmem_sound, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x3fff) AM_READ(BANKED_SOUND_ROM_R) /* banked */
	AM_RANGE(0x4000, 0x4001) AM_READ(YM2151_status_port_0_r)
	AM_RANGE(0x5000, 0x6fff) AM_READ(C140_r)
	AM_RANGE(0x7000, 0x77ff) AM_READ(namcos2_dualportram_byte_r)
	AM_RANGE(0x7800, 0x7fff) AM_READ(namcos2_dualportram_byte_r) /* mirror */
	AM_RANGE(0x8000, 0x9fff) AM_READ(MRA8_RAM)
	AM_RANGE(0xd000, 0xffff) AM_READ(MRA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(writemem_sound, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x3fff) AM_WRITE(MWA8_ROM)
	AM_RANGE(0x4000, 0x4000) AM_WRITE(YM2151_register_port_0_w)
	AM_RANGE(0x4001, 0x4001) AM_WRITE(YM2151_data_port_0_w)
	AM_RANGE(0x5000, 0x6fff) AM_WRITE(C140_w)
	AM_RANGE(0x7000, 0x77ff) AM_WRITE(namcos2_dualportram_byte_w) AM_BASE(&mpDualPortRAM)
	AM_RANGE(0x7800, 0x7fff) AM_WRITE(namcos2_dualportram_byte_w) /* mirror */
	AM_RANGE(0x8000, 0x9fff) AM_WRITE(MWA8_RAM)
	AM_RANGE(0xa000, 0xbfff) AM_WRITE(MWA8_NOP) /* amplifier enable on 1st write */
	AM_RANGE(0xc000, 0xc001) AM_WRITE(namcos2_sound_bankselect_w)
	AM_RANGE(0xd001, 0xd001) AM_WRITE(MWA8_NOP) /* watchdog */
	AM_RANGE(0xc000, 0xffff) AM_WRITE(MWA8_NOP) /* avoid debug log noise; games write frequently to 0xe000 */
ADDRESS_MAP_END

static ADDRESS_MAP_START(readmem_mcu, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0000, 0x0000) AM_READ(MRA8_NOP)
	AM_RANGE(0x0001, 0x0001) AM_READ(input_port_0_r) /* p1,p2 start */
	AM_RANGE(0x0002, 0x0002) AM_READ(input_port_1_r) /* coins */
	AM_RANGE(0x0003, 0x0003) AM_READ(namcos2_mcu_port_d_r)
	AM_RANGE(0x0007, 0x0007) AM_READ(input_port_10_r) /* fire buttons */
	AM_RANGE(0x0010, 0x0010) AM_READ(namcos2_mcu_analog_ctrl_r)
	AM_RANGE(0x0011, 0x0011) AM_READ(namcos2_mcu_analog_port_r)
	AM_RANGE(0x0008, 0x003f) AM_READ(MRA8_RAM)
	AM_RANGE(0x0040, 0x01bf) AM_READ(MRA8_RAM)
	AM_RANGE(0x01c0, 0x1fff) AM_READ(MRA8_ROM)
	AM_RANGE(0x2000, 0x2000) AM_READ(input_port_11_r) /* dipswitches */
	AM_RANGE(0x3000, 0x3000) AM_READ(input_port_12_r) /* DIAL0 */
	AM_RANGE(0x3001, 0x3001) AM_READ(input_port_13_r) /* DIAL1 */
	AM_RANGE(0x3002, 0x3002) AM_READ(input_port_14_r) /* DIAL2 */
	AM_RANGE(0x3003, 0x3003) AM_READ(input_port_15_r) /* DIAL3 */
	AM_RANGE(0x5000, 0x57ff) AM_READ(namcos2_dualportram_byte_r)
	AM_RANGE(0x6000, 0x6fff) AM_READ(MRA8_NOP) /* watchdog */
	AM_RANGE(0x8000, 0xffff) AM_READ(MRA8_ROM)
ADDRESS_MAP_END

static ADDRESS_MAP_START(writemem_mcu, ADDRESS_SPACE_PROGRAM, 8)
	AM_RANGE(0x0003, 0x0003) AM_WRITE(namcos2_mcu_port_d_w)
	AM_RANGE(0x0010, 0x0010) AM_WRITE(namcos2_mcu_analog_ctrl_w)
	AM_RANGE(0x0011, 0x0011) AM_WRITE(namcos2_mcu_analog_port_w)
	AM_RANGE(0x0000, 0x003f) AM_WRITE(MWA8_RAM)
	AM_RANGE(0x0040, 0x01bf) AM_WRITE(MWA8_RAM)
	AM_RANGE(0x01c0, 0x1fff) AM_WRITE(MWA8_ROM)
	AM_RANGE(0x5000, 0x57ff) AM_WRITE(namcos2_dualportram_byte_w) AM_BASE(&mpDualPortRAM)
	AM_RANGE(0x8000, 0xffff) AM_WRITE(MWA8_ROM)
ADDRESS_MAP_END

static const gfx_layout tile_layout =
{
	16, 16,
	RGN_FRAC(1, 4), /* number of tiles */
	8, /* bits per pixel */
	{ /* plane offsets */
		0, 1, 2, 3, 4, 5, 6, 7
	},
	{ /* x offsets */
		0 * 8, RGN_FRAC(1, 4) + 0 * 8, RGN_FRAC(2, 4) + 0 * 8, RGN_FRAC(3, 4) + 0 * 8,
		1 * 8, RGN_FRAC(1, 4) + 1 * 8, RGN_FRAC(2, 4) + 1 * 8, RGN_FRAC(3, 4) + 1 * 8,
		2 * 8, RGN_FRAC(1, 4) + 2 * 8, RGN_FRAC(2, 4) + 2 * 8, RGN_FRAC(3, 4) + 2 * 8,
		3 * 8, RGN_FRAC(1, 4) + 3 * 8, RGN_FRAC(2, 4) + 3 * 8, RGN_FRAC(3, 4) + 3 * 8
	},
	{ /* y offsets */
		0 * 32, 1 * 32, 2 * 32, 3 * 32,
		4 * 32, 5 * 32, 6 * 32, 7 * 32,
		8 * 32, 9 * 32, 10 * 32, 11 * 32,
		12 * 32, 13 * 32, 14 * 32, 15 * 32
	},
	8 * 64 /* sprite offset */
};

static const gfx_decode gfxdecodeinfo[] =
{
	{ REGION_GFX1, 0x000000, &tile_layout, 0x1000, 0x10 },
	{ -1 }
};

static struct C140interface C140_interface_typeA =
{
	C140_TYPE_SYSTEM21_A,
	REGION_SOUND1
};

static struct C140interface C140_interface_typeB =
{
	C140_TYPE_SYSTEM21_B,
	REGION_SOUND1
};

static MACHINE_START(namcos21)
{
	state_save_register_global_array(namcos21_dsp_control);
	state_save_register_global(dspram16_count);
	state_save_register_global(ptram_addr);
	state_save_register_global(namcos21_unk_reg);
	state_save_register_global_array(winrun_dspcomram);
	state_save_register_global_array(winrun_dspcomram_control);
	state_save_register_global_array(winrun_poly_buf);
	state_save_register_global(winrun_poly_index);
	state_save_register_global(winrun_pointrom_addr);
	if (memory_region(REGION_CPU6)) /* program of the DSP, loaded by the main CPU */
		state_save_register_memory("winrun_dspbios", 0, "program", memory_region(REGION_CPU6), 2, 0x1000);

	namcos2_machine_state_save_register();

	return 0;
}

static MACHINE_DRIVER_START(s21base)
	MDRV_CPU_ADD(M68000, 12288000) /* Master */
	MDRV_CPU_PROGRAM_MAP(namcos21_68k_master, namcos21_68k_common)
	MDRV_CPU_VBLANK_INT(namcos2_68k_master_vblank, 1)

	MDRV_CPU_ADD(M68000, 12288000) /* Slave */
	MDRV_CPU_PROGRAM_MAP(namcos21_68k_slave, namcos21_68k_common)
	MDRV_CPU_VBLANK_INT(namcos2_68k_slave_vblank, 1)

	MDRV_CPU_ADD(M6809, 3072000) /* Sound */
	MDRV_CPU_PROGRAM_MAP(readmem_sound, writemem_sound)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 2)
	MDRV_CPU_PERIODIC_INT(irq1_line_hold, TIME_IN_HZ(120))

	MDRV_CPU_ADD(HD63705, 2048000) /* IO */
	MDRV_CPU_PROGRAM_MAP(readmem_mcu, writemem_mcu)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 1)

	MDRV_CPU_ADD(TMS32025, 24000000) /* 24 MHz? overclocked */
	MDRV_CPU_PROGRAM_MAP(master_dsp_program, 0)
	MDRV_CPU_DATA_MAP(master_dsp_data, 0)
	MDRV_CPU_IO_MAP(master_dsp_io, 0)

	MDRV_CPU_ADD(TMS32025, 24000000) /* 24 MHz?; overclocked */
	MDRV_CPU_PROGRAM_MAP(slave_dsp_program, 0)
	MDRV_CPU_DATA_MAP(slave_dsp_data, 0)
	MDRV_CPU_IO_MAP(slave_dsp_io, 0)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_REAL_60HZ_VBLANK_DURATION)
	MDRV_INTERLEAVE(10 /*0*/)

	MDRV_MACHINE_START(namcos21)
	MDRV_MACHINE_RESET(namcos2)
	MDRV_NVRAM_HANDLER(namcos2)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(NAMCOS21_POLY_FRAME_WIDTH, NAMCOS21_POLY_FRAME_HEIGHT)
	MDRV_VISIBLE_AREA(0, 495, 0, 479)

	MDRV_GFXDECODE(gfxdecodeinfo)
	MDRV_PALETTE_LENGTH(NAMCOS21_NUM_COLORS)
	MDRV_COLORTABLE_LENGTH(NAMCOS21_NUM_COLORS)

	MDRV_VIDEO_START(namcos21)
	MDRV_VIDEO_UPDATE(namcos21_default)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(poly_c140_typeA)
	MDRV_IMPORT_FROM(s21base)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(C140, 8000000 / 374)
	MDRV_SOUND_CONFIG(C140_interface_typeA)
	MDRV_SOUND_ROUTE(0, "left", 0.50)
	MDRV_SOUND_ROUTE(1, "right", 0.50)

	MDRV_SOUND_ADD(YM2151, 3579580)
	MDRV_SOUND_ROUTE(0, "left", 0.30)
	MDRV_SOUND_ROUTE(1, "right", 0.30)
MACHINE_DRIVER_END

static NVRAM_HANDLER(winrun)
{
	int i;
	nvram_handler_namcos2(file, read_or_write);
	if (!read_or_write && nvram_get_size(file, "nvram") != namcos2_eeprom_size && memory_region(REGION_USER4)) {
		const UINT8* defaults = memory_region(REGION_USER4);
		for (i = 0; i < 0x2000; i++)
			namcos2_eeprom[i] = defaults[i];
	}
}

static MACHINE_RESET(winrun)
{
	UINT16* dsp = (UINT16*)memory_region(REGION_CPU6);
	machine_reset_namcos2();
	dsp[0] = 0xff80;
	dsp[1] = 0;
	memset(winrun_dspcomram, 0, sizeof(winrun_dspcomram));
	memset(winrun_dspcomram_control, 0, sizeof(winrun_dspcomram_control));
	winrun_poly_index = 0;
	winrun_pointrom_addr = 0;
	ptram_addr = 0;
}

static MACHINE_DRIVER_START(winrun_base)
	MDRV_CPU_ADD(M68000, 12288000) /* Master */
	MDRV_CPU_PROGRAM_MAP(am_master_winrun, 0)
	MDRV_CPU_VBLANK_INT(namcos2_68k_master_vblank, 1)

	MDRV_CPU_ADD(M68000, 12288000) /* Slave */
	MDRV_CPU_PROGRAM_MAP(am_slave_winrun, 0)
	MDRV_CPU_VBLANK_INT(namcos2_68k_slave_vblank, 1)

	MDRV_CPU_ADD(M6809, 3072000) /* Sound */
	MDRV_CPU_PROGRAM_MAP(readmem_sound, writemem_sound)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 2)
	MDRV_CPU_PERIODIC_INT(irq1_line_hold, TIME_IN_HZ(120))

	MDRV_CPU_ADD(HD63705, 2048000) /* IO */
	MDRV_CPU_PROGRAM_MAP(readmem_mcu, writemem_mcu)
	MDRV_CPU_VBLANK_INT(irq0_line_hold, 1)

	MDRV_CPU_ADD(M68000, 12288000) /* graphics coprocessor */
	MDRV_CPU_PROGRAM_MAP(am_gpu_winrun, 0)
	MDRV_CPU_VBLANK_INT(namcos2_gpu_vblank, 1)

	MDRV_CPU_ADD(TMS32025, 24000000)
	MDRV_CPU_PROGRAM_MAP(winrun_dsp_program, 0)
	MDRV_CPU_DATA_MAP(winrun_dsp_data, 0)
	MDRV_CPU_IO_MAP(winrun_dsp_io, 0)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_REAL_60HZ_VBLANK_DURATION)
	MDRV_INTERLEAVE(100) /* 100 CPU slices per frame */

	MDRV_MACHINE_START(namcos21)
	MDRV_MACHINE_RESET(winrun)
	MDRV_NVRAM_HANDLER(winrun)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_NEEDS_6BITS_PER_GUN)
	MDRV_SCREEN_SIZE(496, 480)
	MDRV_VISIBLE_AREA(0, 495, 0, 479)

	MDRV_PALETTE_LENGTH(NAMCOS21_NUM_COLORS)
	MDRV_COLORTABLE_LENGTH(NAMCOS21_NUM_COLORS)

	MDRV_VIDEO_START(namcos21)
	MDRV_VIDEO_UPDATE(namcos21_winrun)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(winrun_c140_typeA)
	MDRV_IMPORT_FROM(winrun_base)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(C140, 8000000 / 374)
	MDRV_SOUND_CONFIG(C140_interface_typeA)
	MDRV_SOUND_ROUTE(0, "left", 0.50)
	MDRV_SOUND_ROUTE(1, "right", 0.50)

	MDRV_SOUND_ADD(YM2151, 3579580)
	MDRV_SOUND_ROUTE(0, "left", 0.30)
	MDRV_SOUND_ROUTE(1, "right", 0.30)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(winrun_c140_typeB)
	MDRV_IMPORT_FROM(winrun_base)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(C140, 8000000 / 374)
	MDRV_SOUND_CONFIG(C140_interface_typeB)
	MDRV_SOUND_ROUTE(0, "left", 0.50)
	MDRV_SOUND_ROUTE(1, "right", 0.50)

	MDRV_SOUND_ADD(YM2151, 3579580)
	MDRV_SOUND_ROUTE(0, "left", 0.30)
	MDRV_SOUND_ROUTE(1, "right", 0.30)
MACHINE_DRIVER_END

ROM_START(driveyes)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68k code */
	ROM_LOAD16_BYTE("de2_mpub.3j", 0x000000, 0x20000, CRC(f9c86fb5) SHA1(b48d16e8f26e7a2cfecb30285b517c42e5585ac7))
	ROM_LOAD16_BYTE("de2_mplb.1j", 0x000001, 0x20000, CRC(11d8587a) SHA1(ecb1e8fe2ba56b6f6a71a5552d5663b597165786))

	ROM_REGION(0x100000, REGION_CPU2, 0) /* 68k code */
	ROM_LOAD16_BYTE("de1_spub.6c", 0x000000, 0x20000, CRC(231b144f) SHA1(42518614cb083455dc5fec71e699403907ca784b))
	ROM_LOAD16_BYTE("de1_splb.4c", 0x000001, 0x20000, CRC(50cb9f59) SHA1(aec7fa080854f0297d9e90e3aaeb0f332fd579bd))

	ROM_REGION(0x30000, REGION_CPU3, 0) /* Sound */
/*
 * There are 3 seperate complete boards used for this 3 screen version....
 * "Set2" (center screen board?) has de1_snd0 while the other 2 sets have de1_snd0r (rear speakers??)
 * Only "Set2" has voice roms present/dumped?
 * We load the "r" set, then load set2's sound CPU code over it to keep the "r" rom in the set
 */
	ROM_LOAD("de1_snd0r.8j", 0x00c000, 0x004000, CRC(7bbeda42) SHA1(fe840cc9069758928492bbeec79acded18daafd9)) /* Sets 1 & 3 */
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)
	ROM_LOAD("de1_snd0.8j", 0x00c000, 0x004000, CRC(5474f203) SHA1(e0ae2f6978deb0c934d9311a334a6e36bb402aee)) /* Set 2 */
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	ROM_REGION(0x10000, REGION_CPU4, 0) /* I/O MCU */
	BIOS_LOAD("namcoc65", "sys2mcpu.bin", 0x000000, 0x002000, CRC(a342a97e) SHA1(2c420d34dba21e409bf78ddca710fc7de65a6642))
	ROM_LOAD("sys2c65c.bin", 0x008000, 0x008000, CRC(a5b2a4ff) SHA1(068bdfcc71a5e83706e8b23330691973c1c214dc))

	ROM_REGION(0x200000, REGION_GFX1, ROMREGION_DISPOSE) /* sprites */
	ROM_LOAD("de1_obj0.5s", 0x000000, 0x40000, CRC(7438bd53) SHA1(7619c4b56d5c466e845eb45e6157dcaf2a03ad94))
	ROM_LOAD("de1_obj1.5x", 0x040000, 0x40000, CRC(45f2334e) SHA1(95f277a4e43d6662ae44d6b69a57f65c72978319))
	ROM_LOAD("de1_obj2.3s", 0x080000, 0x40000, CRC(8f1a542c) SHA1(2cb59713607d8929815a9b28bf2a384b6a6c9db8))
	ROM_LOAD("de1_obj3.3x", 0x0c0000, 0x40000, CRC(fc94544c) SHA1(6297445c64784ee253716f6438d98e5fcd4e7520))
	ROM_LOAD("de1_obj4.4s", 0x100000, 0x40000, CRC(335f0ea4) SHA1(9ec065d99ad0874b262b372334179a7e7612558e))
	ROM_LOAD("de1_obj5.4x", 0x140000, 0x40000, CRC(9e22999c) SHA1(02624186c359b5e2c96cd3f0e2cb1598ea36dff7))
	ROM_LOAD("de1_obj6.2s", 0x180000, 0x40000, CRC(346df4d5) SHA1(edbadb9db93b7f5a3b064c7f6acb77001cdacce2))
	ROM_LOAD("de1_obj7.2x", 0x1c0000, 0x40000, CRC(9ce325d7) SHA1(de4d788bec14842507ed405244974b4fd4f07515))

	ROM_REGION16_BE(0x100000, REGION_USER1, 0)
	ROM_LOAD16_BYTE("de1_du.3a", 0x00001, 0x80000, CRC(fe65d2ab) SHA1(dbe962dda7efa60357fa3a684a265aaad49df5b5))
	ROM_LOAD16_BYTE("de1_dl.1a", 0x00000, 0x80000, CRC(9bb37aca) SHA1(7f5dffc95cadcf12f53ff7944920afc25ed3cf68))

	ROM_REGION16_BE(0xc0000, REGION_USER2, 0) /* 3d objects */
	ROM_LOAD16_BYTE("de1pt0ub.8j", 0x00000, 0x20000, CRC(3b6b746d) SHA1(40c992ef4cf5187b30aba42c5fe7ce0f8f02bee0))
	ROM_LOAD16_BYTE("de1pt0lb.8d", 0x00001, 0x20000, CRC(9c5c477e) SHA1(c8ae8a663227d636d35bd5f432d23f05d6695942))
	ROM_LOAD16_BYTE("de1pt1u.8l", 0x40000, 0x20000, CRC(23bc72a1) SHA1(083e2955ae2f88d1ad461517b47054d64375b46e))
	ROM_LOAD16_BYTE("de1pt1l.8e", 0x40001, 0x20000, CRC(a05ee081) SHA1(1be4c61ad716abb809856e04d4bb450943706a55))
	ROM_LOAD16_BYTE("de1pt2u.5n", 0x80000, 0x20000, CRC(10e83d81) SHA1(446fedc3b1e258a39fb9467e5327c9f9a9f1ac3f))
	ROM_LOAD16_BYTE("de1pt2l.7n", 0x80001, 0x20000, CRC(3339a976) SHA1(c9eb9c04f7b3f2a85e5ab64ffb2fe4fcfb6c494b))

	ROM_REGION(0x100000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("de1_voi0.12b", 0x00000, 0x40000, CRC(fc44adbd) SHA1(4268bb1f025e47a94212351d1c1cfd0e5029221f))
	ROM_LOAD("de1_voi1.12c", 0x40000, 0x40000, CRC(a71dc55a) SHA1(5e746184db9144ab4e3a97b20195b92b0f56c8cc))
	ROM_LOAD("de1_voi2.12d", 0x80000, 0x40000, CRC(4d32879a) SHA1(eae65f4b98cee9efe4e5dad7298c3717cfb1e6bf))
	ROM_LOAD("de1_voi3.12e", 0xc0000, 0x40000, CRC(e4832d18) SHA1(0460c79d3942aab89a765b0bd8bbddaf19a6d682))
ROM_END

ROM_START(winrun)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68k code */
	ROM_LOAD16_BYTE("wr2-mpub.3k", 0x000000, 0x20000, CRC(3bb0ea17) SHA1(201cedf5865224c1c4a0c9b017982e36ec9b8243))
	ROM_LOAD16_BYTE("wr2-mplb.1k", 0x000001, 0x20000, CRC(95465062) SHA1(7d010ff92e87949b7b9109f8320ab61de7d0400a))

	ROM_REGION(0x40000, REGION_CPU2, 0) /* 68k code */
	ROM_LOAD16_BYTE("wr1-spu.6b", 0x000000, 0x20000, CRC(d4915d44) SHA1(57056051138b259d021b3e7cc1c43a9f951b5cc1))
	ROM_LOAD16_BYTE("wr1-spl.4b", 0x000001, 0x20000, CRC(0c336505) SHA1(edee073bf6fabe45c577b0b9375295183eb30c62))

	ROM_REGION(0x30000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("wr1-snd0.7c", 0x00c000, 0x004000, CRC(698bae12) SHA1(86d22c1c639a9489e3c95820e4e3f04c30407e41))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	ROM_REGION(0x10000, REGION_CPU4, 0) /* I/O MCU */
	BIOS_LOAD("namcoc65", "sys2mcpu.bin", 0x000000, 0x002000, CRC(a342a97e) SHA1(2c420d34dba21e409bf78ddca710fc7de65a6642))
	ROM_LOAD("sys2c65c.bin", 0x008000, 0x008000, CRC(a5b2a4ff) SHA1(068bdfcc71a5e83706e8b23330691973c1c214dc))

	ROM_REGION(0x80000, REGION_CPU5, 0) /* 68k code */
	ROM_LOAD16_BYTE("wr1-gp0u.1k", 0x00000, 0x20000, CRC(c66a43be) SHA1(88ec02c5c18c8bb91a95934c14e9ae530ae09880))
	ROM_LOAD16_BYTE("wr1-gp0l.3k", 0x00001, 0x20000, CRC(91a70e6f) SHA1(e613e2544f63cd386588445a2a199ae6b84d741e))
	ROM_LOAD16_BYTE("wr1-gp1u.1l", 0x40000, 0x20000, CRC(8ff51a3d) SHA1(81fbcd4e8c51742f35607537e1b1a86fd7782827))
	ROM_LOAD16_BYTE("wr1-gp1l.3l", 0x40001, 0x20000, CRC(9360d34e) SHA1(e558eb540c02acfe84f2dfe2d65afd609b7f3207))

	ROM_REGION16_BE(0x80000, REGION_USER1, 0)
	ROM_LOAD16_BYTE("wr1-d0u.3a", 0x00000, 0x20000, CRC(84ea1492) SHA1(56274b39bd5be076c9904d9ed9ce3f6e29d9f038))
	ROM_LOAD16_BYTE("wr1-d0l.1a", 0x00001, 0x20000, CRC(b81508f9) SHA1(51c03c3dff86cece9790667b1557de940ebccbe9))
	ROM_LOAD16_BYTE("wr1-d1u.3b", 0x40000, 0x20000, CRC(bbd1fdd7) SHA1(026e9410525fa0e93f155949bbc1d3b8a2785bd1))
	ROM_LOAD16_BYTE("wr1-d1l.1b", 0x40001, 0x20000, CRC(8ddd7eac) SHA1(b873b253b0a095e66a9f68d45a2cb41fa025ba16))

	ROM_REGION16_BE(0x80000, REGION_USER2, 0) /* 3d objects */
	ROM_LOAD16_BYTE("wr1-pt0u.8j", 0x00000, 0x20000, CRC(7ec4cf6b) SHA1(92ec92567b9f7321efb4a3724cbcdba216eb22f9))
	ROM_LOAD16_BYTE("wr1-pt0l.8d", 0x00001, 0x20000, CRC(58c14b73) SHA1(e34a26866cd870743e166669f7fa5915a82104e9))

	ROM_REGION16_BE(0x100000, REGION_USER3, 0) /* bitmapped graphics */
	ROM_LOAD16_BYTE("wr1-gd0u-2.1p", 0x00000, 0x40000, CRC(9752eef5) SHA1(d6df0faf9c2696247bdf463f53c1e474ec595dd0))
	ROM_LOAD16_BYTE("wr1-gd0l-2.3p", 0x00001, 0x40000, CRC(349c95cc) SHA1(8898eecf5918485ec683900520f123483077df28))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("wr-voi-0.11b", 0x040000, 0x40000, CRC(8040b645) SHA1(7ccafb3073fa79910e26cf9b8b6e8e9ae22e55fc))
	ROM_LOAD("wr-voi-1.11c", 0x0c0000, 0x40000, CRC(d347e904) SHA1(620cd07e6230322c306283e45a43fa1e217028d4))
	ROM_LOAD("wr-voi-2.11d", 0x140000, 0x40000, CRC(b34747af) SHA1(7e0b55631bffa0583bf4f7f5368db9f09e411ba1))
	ROM_LOAD("wr-voi-3.11e", 0x1c0000, 0x40000, CRC(43085303) SHA1(9f743055c20df3548879118194244e37a0b91f7e))
	ROM_REGION(0x20000, REGION_CPU6, ROMREGION_ERASE00)
	ROM_REGION(0x2000, REGION_USER4, 0)
	ROM_LOAD("nvram", 0, 0x2000, CRC(93b4c4b5) SHA1(2fb5b9437304c97a2436b446671284aae69d545d))
ROM_END

ROM_START(winrungp)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68k code */
	ROM_LOAD16_BYTE("sg1-mp-ub.3k", 0x000000, 0x20000, CRC(7f9b855a) SHA1(6d39a3a9959dbcd0047dbaab0fcd68adc81f5508))
	ROM_LOAD16_BYTE("sg1-mp-lb.1k", 0x000001, 0x20000, CRC(a45e8543) SHA1(f9e583a988e4661026ee7873a48d078225778df3))

	ROM_REGION(0x40000, REGION_CPU2, 0) /* 68k code */
	ROM_LOAD16_BYTE("sg1-sp-u.6b", 0x000000, 0x20000, CRC(7c9c3a3f) SHA1(cacb45c9111ac66c6e60b7a0cacd8bf47fd00752))
	ROM_LOAD16_BYTE("sg1-sp-l.4b", 0x000001, 0x20000, CRC(5068fc5d) SHA1(7f6e80f74985959509d824318a4a7ff2b11953da))

	ROM_REGION(0x30000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("sg1-snd0.7c", 0x00c000, 0x004000, CRC(de04b794) SHA1(191f4d79ac2375d7060f3d83ec753185e92f28ea))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	ROM_REGION(0x10000, REGION_CPU4, 0) /* I/O MCU */
	BIOS_LOAD("namcoc65", "sys2mcpu.bin", 0x000000, 0x002000, CRC(a342a97e) SHA1(2c420d34dba21e409bf78ddca710fc7de65a6642))
	ROM_LOAD("sys2c65c.bin", 0x008000, 0x008000, CRC(a5b2a4ff) SHA1(068bdfcc71a5e83706e8b23330691973c1c214dc))

	ROM_REGION(0x80000, REGION_CPU5, 0) /* 68k code */
	ROM_LOAD16_BYTE("sg1-gp0-u.1j", 0x00000, 0x20000, CRC(475da78a) SHA1(6e69bcc6caf2e3cd28fed75796c8992e754f9323))
	ROM_LOAD16_BYTE("sg1-gp0-l.3j", 0x00001, 0x20000, CRC(580479bf) SHA1(ba682190cba0d3cdc49aa4937c898ba7ed2a25f5))
	ROM_LOAD16_BYTE("sg1-gp1-u.1l", 0x40000, 0x20000, CRC(f5f2e927) SHA1(ebf709f16f01f1a634de9121454537cda74e891b))
	ROM_LOAD16_BYTE("sg1-gp1-l.3l", 0x40001, 0x20000, CRC(17ed90a5) SHA1(386bdcb11dcbe400f5be1fe4a7418158b46e50ef))

	ROM_REGION16_BE(0x80000, REGION_USER1, 0)
	ROM_LOAD16_BYTE("sg1-data0-u.3a", 0x00000, 0x20000, CRC(1dde2ac2) SHA1(2d20a434561c04e48b52a2137a8c9047e17c1013))
	ROM_LOAD16_BYTE("sg1-data0-l.1a", 0x00001, 0x20000, CRC(2afeb77e) SHA1(ac1552f6e2788158d3477b6a0981d001d6cbdf13))
	ROM_LOAD16_BYTE("sg1-data1-u.3b", 0x40000, 0x20000, CRC(5664b09e) SHA1(10c1c29614eee2cffcfd69085f0450d81ba2e25f))
	ROM_LOAD16_BYTE("sg1-data1-l.1b", 0x40001, 0x20000, CRC(2dbc7de4) SHA1(824304c95942c7296f8e8dcf8ee7e22bf56154b1))

	ROM_REGION16_BE(0x80000, REGION_USER2, 0) /* 3d objects */
	ROM_LOAD16_BYTE("sg1-pt0-u.8j", 0x00000, 0x20000, CRC(160c3634) SHA1(485d20d6cc459f17d77682201dee07bdf76bf343))
	ROM_LOAD16_BYTE("sg1-pt0-l.8d", 0x00001, 0x20000, CRC(b5a665bf) SHA1(5af6ec492f31395c0492e14590b025b120067b8d))
	ROM_LOAD16_BYTE("sg1-pt1-u.8l", 0x40000, 0x20000, CRC(b63d3006) SHA1(78e78619766b0fd91b1e830cfb066495d6773981))
	ROM_LOAD16_BYTE("sg1-pt1-l.8e", 0x40001, 0x20000, CRC(6385e325) SHA1(d50bceb2e9c0d0a38d7b0f918f99c482649e260d))

	ROM_REGION16_BE(0x100000, REGION_USER3, 0) /* bitmapped graphics */
	ROM_LOAD16_BYTE("sg1-gd0-u.1p", 0x00000, 0x40000, CRC(7838fcde) SHA1(45e31269eed1999b73c41c2f5d2c5bfbbdaf23df))
	ROM_LOAD16_BYTE("sg1-gd0-l.3p", 0x00001, 0x40000, CRC(4bd02b9a) SHA1(b2fdfd1c1325864aaad87f5358ab9bbdd79ff6ae))
	ROM_LOAD16_BYTE("sg1-gd1-u.1s", 0x80000, 0x40000, CRC(271db29b) SHA1(8b35fcf273b9aec28d4c606c41c0626dded697e1))
	ROM_LOAD16_BYTE("sg1-gd1-l.3s", 0x80001, 0x40000, CRC(a6c4da96) SHA1(377dbf21a1bede01de16708c96c112abab4417ce))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("sg-voi-1.11c", 0x080000, 0x80000, CRC(7dcccb31) SHA1(4441b37691434b13eae5dee2d04dc12a56b04d2a))
	ROM_LOAD("sg-voi-3.11e", 0x180000, 0x80000, CRC(a198141c) SHA1(b4ca352e6aedd9d7a7e5e39e840f1d3a7145900e))
	ROM_REGION(0x20000, REGION_CPU6, ROMREGION_ERASE00)
	ROM_REGION(0x2000, REGION_USER4, 0)
	ROM_LOAD("nvram", 0, 0x2000, CRC(93cca84c) SHA1(e39510d9f066266a77780662a6d991c3dd0348d1))
ROM_END

ROM_START(winrun91)
	ROM_REGION(0x100000, REGION_CPU1, 0) /* 68k code */
	ROM_LOAD16_BYTE("r911-mpu.3k", 0x000000, 0x20000, CRC(80a0e5be) SHA1(6613b95e164c2032ea9043e4161130c6b3262492))
	ROM_LOAD16_BYTE("r911-mpl.1k", 0x000001, 0x20000, CRC(942172d8) SHA1(21d8dfd2165b5ceb0399fdb53d9d0f51f1255803))

	ROM_REGION(0x40000, REGION_CPU2, 0) /* 68k code */
	ROM_LOAD16_BYTE("r911-spu.6b", 0x000000, 0x20000, CRC(0221d4b2) SHA1(65fd38b1cfaa6693d71248561d764a9ea1098c56))
	ROM_LOAD16_BYTE("r911-spl.4b", 0x000001, 0x20000, CRC(288799e2) SHA1(2c4bf0cf9c71458fff4dd77e426a76685d9e1bab))

	ROM_REGION(0x30000, REGION_CPU3, 0) /* Sound */
	ROM_LOAD("r911-snd0.7c", 0x00c000, 0x004000, CRC(6a321e1e) SHA1(b2e77cac4ed7609593fa5a462c9d78526451e477))
	ROM_CONTINUE(0x010000, 0x01c000)
	ROM_RELOAD(0x010000, 0x020000)

	ROM_REGION(0x10000, REGION_CPU4, 0) /* I/O MCU */
	BIOS_LOAD("namcoc65", "sys2mcpu.bin", 0x000000, 0x002000, CRC(a342a97e) SHA1(2c420d34dba21e409bf78ddca710fc7de65a6642))
	ROM_LOAD("sys2c65c.bin", 0x008000, 0x008000, CRC(a5b2a4ff) SHA1(068bdfcc71a5e83706e8b23330691973c1c214dc))

	ROM_REGION(0x80000, REGION_CPU5, 0) /* 68k code */
	ROM_LOAD16_BYTE("r911-gp0u.1j", 0x00000, 0x20000, CRC(f5469a29) SHA1(38b6ea1fbe482b69fbb0e2f44f44a0ca2a49f6bc))
	ROM_LOAD16_BYTE("r911-gp0l.3j", 0x00001, 0x20000, CRC(5c18f596) SHA1(215cbda62254e31b4ff6431623384df1639bfdb7))
	ROM_LOAD16_BYTE("r911-gp1u.1l", 0x40000, 0x20000, CRC(146ab6b8) SHA1(aefb89585bf311f8d33f18298fea326ef1f19f1e))
	ROM_LOAD16_BYTE("r911-gp1l.3l", 0x40001, 0x20000, CRC(96c2463c) SHA1(e43db580e7b454af04c22e894108fbb56da0eeb5))

	ROM_REGION16_BE(0x80000, REGION_USER1, 0)
	ROM_LOAD16_BYTE("r911-d0u.3a", 0x00000, 0x20000, CRC(dcb27da5) SHA1(ecd72397d10313fe8dcb8589bdc5d88d4298b26c))
	ROM_LOAD16_BYTE("r911-d0l.1a", 0x00001, 0x20000, CRC(f692a8f3) SHA1(4c29f60400b18d9ef0425de149618da6cf762ca4))
	ROM_LOAD16_BYTE("r911-d1u.3b", 0x40000, 0x20000, CRC(ac2afd1b) SHA1(510eb41931164b086c85ba0a86d6f10b88f5e534))
	ROM_LOAD16_BYTE("r911-d1l.1b", 0x40001, 0x20000, CRC(ebb51af1) SHA1(87b7b64ee662bf652add1e1199e42391d0e2f7e8))

	ROM_REGION16_BE(0x80000, REGION_USER2, 0) /* 3d objects */
	ROM_LOAD16_BYTE("r911-pt0u.8j", 0x00000, 0x20000, CRC(abf512a6) SHA1(e86288039d6c4dedfa95b11cb7e4b87637f90c09))
	ROM_LOAD16_BYTE("r911-pt0l.8d", 0x00001, 0x20000, CRC(ac8d468c) SHA1(d1b457a19a5d3259d0caf933f42b3a02b485867b))
	ROM_LOAD16_BYTE("r911-pt1u.8l", 0x40000, 0x20000, CRC(7e5dab74) SHA1(5bde219d5b4305d38d17b494b2e759f05d05329f))
	ROM_LOAD16_BYTE("r911-pt1l.8e", 0x40001, 0x20000, CRC(38a54ec5) SHA1(5c6017c98cae674868153ff2d64532027cf0ab83))

	ROM_REGION16_BE(0x100000, REGION_USER3, 0) /* bitmapped graphics */
	ROM_LOAD16_BYTE("r911-gd0u.1p", 0x00000, 0x40000, CRC(33f5a19b) SHA1(b1dbd242168007f80e13e11c78b34abc1668883e))
	ROM_LOAD16_BYTE("r911-gd0l.3p", 0x00001, 0x40000, CRC(9a29500e) SHA1(c605f86b138e0a4c3163ffd967482e298a15fbe7))
	ROM_LOAD16_BYTE("r911-gd1u.1s", 0x80000, 0x40000, CRC(17e5a61c) SHA1(272ebd7daa56847f1887809535362331b5465dec))
	ROM_LOAD16_BYTE("r911-gd1l.3s", 0x80001, 0x40000, CRC(64df59a2) SHA1(1e9d0945b94780bb0be16803e767466d2cda07e8))

	ROM_REGION(0x200000, REGION_SOUND1, 0) /* sound samples */
	ROM_LOAD("r911-avo1.11c", 0x080000, 0x80000, CRC(9fb33af3) SHA1(666630a8e5766ca4c3275961963c3e713dfdda2d))
	ROM_LOAD("r911-avo3.11e", 0x180000, 0x80000, CRC(76e22f92) SHA1(0e1b8d35a5b9c20cc3192d935f0c9da1e69679d2))
	ROM_REGION(0x20000, REGION_CPU6, ROMREGION_ERASE00)
	ROM_REGION(0x2000, REGION_USER4, 0)
	ROM_LOAD("nvram", 0, 0x2000, CRC(75bcbc22) SHA1(1e7e785735d27aa8cd8393b16b589a46ecd7956a))
ROM_END

static DRIVER_INIT(winrun)
{
	ptram = auto_malloc(PTRAM_SIZE);
	memset(ptram, 0, PTRAM_SIZE);
	namcos2_gametype = NAMCOS21_WINRUN91;
	mpDataROM = (UINT16*)memory_region(REGION_USER1);

	state_save_register_global_pointer(ptram, PTRAM_SIZE);
}

DRIVER_INIT(driveyes)
{
	namcos2_gametype = NAMCOS21_DRIVERS_EYES;
}

static INPUT_PORTS_START(s21default)
	PORT_START_TAG("PORTB") /* 63B05Z0 - PORT B */
	PORT_BIT(0x3f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START1)

	PORT_START_TAG("PORTC") /* 63B05Z0 - PORT C & SCI */
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_DIPNAME(0x40, 0x40, "Test Switch")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_COIN3)

	PORT_START_TAG("AN0") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 0 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN1") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 1 */
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x60, 0x9f) PORT_SENSITIVITY(15) PORT_KEYDELTA(10)
	PORT_START_TAG("AN2") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 2 */
	PORT_BIT(0xff, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x60, 0x9f) PORT_SENSITIVITY(20) PORT_KEYDELTA(10)
	PORT_START_TAG("AN3") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 3 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN4") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 4 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN5") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 5 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN6") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 6 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("AN7") /* 63B05Z0 - 8 CHANNEL ANALOG - CHANNEL 7 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("PORTH") /* 63B05Z0 - PORT H */
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON4)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON3)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON1)
	PORT_BIT(0xc0, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("DSW") /* 63B05Z0 - $2000 DIP SW */
	PORT_DIPNAME(0x01, 0x01, "DSW1 (Test Mode)")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, "DSW2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, "DSW3")
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, "DSW4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, "DSW5")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, "DSW6")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, "DSW7")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, "DSW8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START_TAG("DIAL0") /* 63B05Z0 - $3000 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("DIAL1") /* 63B05Z0 - $3001 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("DIAL2") /* 63B05Z0 - $3002 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_START_TAG("DIAL3") /* 63B05Z0 - $3003 */
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
INPUT_PORTS_END

static INPUT_PORTS_START(winrun)
	PORT_INCLUDE(s21default)
	PORT_MODIFY("PORTB")
	PORT_BIT(0xcf, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_START1)
	PORT_MODIFY("AN1")
	PORT_BIT(0xff, 0x00, IPT_PEDAL) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(15) PORT_NAME("Gas Pedal")
	PORT_MODIFY("AN2")
	PORT_BIT(0xff, 0x80, IPT_PADDLE) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(50) PORT_KEYDELTA(10) PORT_NAME("Steering Wheel")
	PORT_MODIFY("AN3")
	PORT_BIT(0xff, 0x00, IPT_PEDAL2) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(15) PORT_NAME("Brake Pedal")
	PORT_MODIFY("PORTH")
	PORT_BIT(0xd7, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_NAME("Shift Down")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_NAME("Shift Up")
	PORT_MODIFY("DSW")
	PORT_DIPNAME(0x20, 0x20, "PCM ROM")
	PORT_DIPSETTING(0x20, "2M")
	PORT_DIPSETTING(0x00, "4M")
INPUT_PORTS_END

static INPUT_PORTS_START(winrungp)
	PORT_INCLUDE(winrun)
	PORT_MODIFY("DSW")
	PORT_DIPNAME(0x20, 0x00, "PCM ROM")
	PORT_DIPSETTING(0x20, "2M")
	PORT_DIPSETTING(0x00, "4M")
INPUT_PORTS_END

/* YEAR, NAME,     PARENT,   MACHINE,           INPUT,        INIT,     MONITOR, COMPANY, FULLNAME,             FLAGS */
/* 1992, ShimDrive */
GAME(1988, winrun, 0, winrun_c140_typeA, winrun, winrun, ROT0, "Namco", "Winning Run (World) (89/06/06, Ver.09)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1989, winrungp, 0, winrun_c140_typeB, winrungp, winrun, ROT0, "Namco", "Winning Run: Suzuka GP (Japan) (89/12/03, Ver.02)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1991, winrun91, 0, winrun_c140_typeB, winrungp, winrun, ROT0, "Namco", "Winning Run '91 (Japan) (1991/03/05, Ver 1.0)", GAME_IMPERFECT_GRAPHICS | GAME_SUPPORTS_SAVE)
GAME(1992, driveyes, 0, poly_c140_typeA, s21default, driveyes, ROT0, "Namco", "Driver's Eyes (Japan) (1992/01/10, Main Ver 2.1, Sub Ver 1.1)", GAME_NOT_WORKING)

