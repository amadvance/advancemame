// license:BSD-3-Clause
// copyright-holders:MetalliC, Andrea Mazzoleni
// thanks-to: Stefano Teso, Wind, DreamZzz, CaH4e3
/* Sega Hikaru / 'Samurai' */

/*

Sega Hikaru Hardware Overview (last updated 5th August 2009 at 3:45pm)
-----------------------------

Note! This document will be updated from time to time when more dumps are available.

This document covers all the known Sega Hikaru games. The graphics are quite breathtaking
and this system is said to be one of the most expensive arcade boards developed by Sega.
The games on this system include....
Air Trix                     (C) Sega, 2001
Brave Fire Fighters          (C) Sega, 1999
Cyber Troopers Virtual On 4  (C) Sega, 2001
Nascar Arcade                (C) Sega, 2000
Planet Harriers              (C) Sega, 2001
Star Wars Racer Arcade       (C) Sega, 2000

The Sega Hikaru system comprises the following PCBs.....
Main board     - 2 known versions exists. They're mostly the same. It contains many thin BGAs,
                 lots of RAM, 2x SH4 CPUs and 1x 16MBit boot EPROM. Because of the use of many thin BGA
                 ICs, the main board is VERY fragile and is mounted inside a metal box.
ROM PCB        - 2 known versions exist. They contain EPROMs, up to 16x TSOP48 flashROMs or SOP44
                 maskROMs, a small amount of SRAM and some security ICs that are also used on
                 NAOMI ROM carts (315-5881 - with a unique 317-xxxx number per game, a couple
                 of PLCC FPGAs and a X76F100 secured EEPROM). Plugs into mainboard into CONN3 and CONN4
Network PCB    - Contains a 68000, some SRAM, a few Sega ICs and a CPLD. Plugs into the top of the ROM board
AICA PCB       - Contains one RAM and one QFP100 IC. Plugs into the mainboard into CONN5
I/O PCB        - Uses a standard Sega JVS I/O board. Contains USB connectors type A & B, a
                 couple of long IDC cable connectors for controls and a Toshiba TMP90PH44 MCU
Filter PCB     - Contains external connectors for power, network, USB, audio and video. This board is mounted
                 to the metal box and plugs into the main board into CONN1 and CONN2


Main Board
----------
Version 1 - 837-13402 171-7639E SEGA 1998
Version 2 - 837-14097 171-7639F SEGA 1998
|------------------------------------------------------------------------------------|
|       MC33470.103            DSW(4)                           CONN4                |
|                                    93C46.115                                       |
|                          SH-4.13                          62256.72       93C46.78  |-|
|        SH-4.21                               PAL1         62256.73                 | |
|                        5264165FTTA60.15      (GAL16V8)                    3771     | |
|                        5264165FTTA60.16                      315-6146.74           | |
|    5264165FTTA60.22    5264165FTTA60.17S                               14.7456MHz  | |
|    5264165FTTA60.23    5264165FTTA60.18S                               32MHz       | |CONN1
|    5264165FTTA60.24S                                                               | |
|    5264165FTTA60.25S                                         3771 3771             | |
|                         315-6154.19                                                | |
|      315-6154.26                                                          PC910.102| |
|               33.3333MHz                                        CY37128.95         | |
|               CY2308SC.4                         CY2292SL.1     (=315-6202)        |-|
|HY57V161610.28                                                           ADM485.80  |
| PAL2                      CONN3                                 62256.91S          |
| (GAL16V8)                                                       62256.92S          |
|HY57V161610.35                                                                      |
|HY57V161610.36S                 315-6087.43  HY57V161610.44                         |-|
|HY57V161610.33 315-6083A.31                  HY57V161610.45S         EPR-23400(A).94| |
|HY57V161610.34S          D432232.32                   24.576MHz                     | |
|(PAL on V2 MB)                              HY57V161610.46   ADV7120      BATTERY   | |CONN2
|LED1                                        HY57V161610.47S  ADV7120                | |
|LED2                                                                                | |
|LED3                                                                                |-|
|LED4               315-6197.38                     315-6084.41  CONN5               |
|SW1                                315-6085.40                        K4S641632.98  |
|SW2                                                                                 |
|SW3    315-6086.37                                                   315-6232.96    |
|                                                   315-6084.42                      |
|                   315-6197.39     CY2308SC.2                  33.8688MHz           |
|(LED 1-4 moved here)          41.6666MHz                       25MHz                |
|(on V2 MB)                                                                          |
|------------------------------------------------------------------------------------|
Notes:
      In test mode, the ROM test will show only 'GOOD' for all ROMs. On test completion
      the screen will show 'PRESS TEST BUTTON TO EXIT'
      However if the SERVICE button is pressed, the screen will show the byte
      checksums of all ROMs.


ROM PCB
-------

Type 1 - 837-14140   171-8144B
|------------------------------------------------------------------------------------|
|                                                                                    |
|   IC45   IC41   IC37   IC50   IC46   IC42   IC38                                   |
|                                                                                    |
|                                                                        LATTICE     |
|   IC49   IC57   IC53   IC66   IC62   IC58   IC54                       M4A3-32/32  |
|                                                                        (315-6323)  |
|                                                                  X76F100           |
|   IC61                                                                             |
|                                                                         CY7C1399   |
|                                                                         CY7C1399   |
|   IC65                                                                             |
|           IC29  IC30  IC31  IC32  IC33  IC34  IC35  IC36                           |
|                                                                       28MHz        |
|                                                                            LATTICE |
|                                                                 315-5881   PLSI2032|
|                                                                          (315-6050)|
|------------------------------------------------------------------------------------|
ROM usage -                                                   CRC (from ROM test)
           Game       Sega Part No.     ROM Type              Byte   Word
           --------------------------------------------------------------
           Air Trix -
                      MPR-23573.IC37    128M TSOP48 mask ROM  B9A5   9E67
                      MPR-23577.IC38    "                     A52A   BCE0
                      MPR-23574.IC41    "                     DABB   B621
                      MPR-23578.IC42    "                     4BD4   5E6B
                      MPR-23575.IC45    "                     0D06   AD63
                      MPR-23579.IC46    "                     790F   A27E
                      MPR-23576.IC49    "                     BDBB   4F01
                      MPR-23580.IC50    "                     14A7   6A4E
                      IC53, IC54, IC57, \
                      IC58, IC61, IC62,  Not Used
                      IC65, IC66        /

                      EPR-23601A.IC29   27C322 EPROM          FEE8   C889
                      EPR-23602A.IC30   "                     97C2   620C
                      other EPROM sockets not used

                      315-5881 stamped 317-0294-COM


                                                              CRC (from ROM test)
           Game       Sega Part No.     ROM Type              Byte   Word
           --------------------------------------------------------------
           Planet Harriers -
                      MPR-23549.IC37    128M TSOP48 mask ROM  7F16   2C37
                      MPR-23553.IC38    "                     1F9F   AAE5
                      MPR-23550.IC41    "                     986C   8D7A
                      MPR-23554.IC42    "                     BD1D   5304
                      MPR-23551.IC45    "                     9784   B33D
                      MPR-23555.IC46    "                     CB75   B08B
                      MPR-23552.IC49    "                     5056   B3A9
                      MPR-23556.IC50    "                     CBDE   BE85
                      MPR-23557.IC53    "                     3D36   05BF
                      MPR-23561.IC54    "                     D629   8ED6
                      MPR-23558.IC57    "                     B9F5   0082
                      MPR-23562.IC58    "                     5875   8163
                      MPR-23559.IC61    "                     B19D   E7CC
                      MPR-23563.IC62    "                     158C   D180
                      MPR-23560.IC65    "                     34BC   677B
                      MPR-23564.IC66    "                     5524   349E

                      EPR-23565A.IC29   27C322 EPROM          8AC6
                      EPR-23566A.IC30   "                     1CC3
                      EPR-23567A.IC31   "                     388C   13B5
                      EPR-23568A.IC32   "                     D289   5910
                      EPR-23569A.IC33   "                     09A8   578F
                      EPR-23570A.IC34   "                     73E5   94F7
                      EPR-23571A.IC35   "                     B1DE   6DAD
                      EPR-23572A.IC36   "                     9019   6DD5
                      all EPROM sockets populated

                      315-5881 stamped 317-0297-COM


Type 2 - 837-13403   171-7640B
|------------------------------------------------------------------------------------|
|               LATTICE        CY7C199               X76F100                         |
|  315-5881     PLSI2032                                                             |
|                       28MHz  CY7C199               MACH111                         |
|                                                    (315-6203A)         IC30   IC32 |
|                                                                                    |
| IC37  IC39  IC41  IC43  IC45  IC47  IC49  IC51                                     |
|                                                                                    |
|                                                                                    |
| IC53  IC55  IC57  IC59  IC61  IC63  IC65  IC67  <-- these on other side of PCB     |
|                                                                                    |
|                                                                                    |
| IC38  IC40  IC42  IC44  IC46  IC48  IC50  IC52                                     |
|                                                                                    |
|                                                IC29  IC31  IC33  IC35  IC34  IC36  |
| IC54  IC56  IC58  IC60  IC62  IC64  IC66  IC68 <-- these on other side of PCB      |
|                                                                                    |
|------------------------------------------------------------------------------------|
ROM usage -                                                   CRC (from ROM test)
           Game       Sega Part No.     ROM Type              Byte   Word
           --------------------------------------------------------------
           Star Wars Racer Arcade
                      MPR-23086.IC37    64M SOP44 mask ROM    7993  8E18
                      MPR-23087.IC38    "                     4D44  D239
                      MPR-23088.IC39    "                     4135  BEAB
                      MPR-23089.IC40    "                     F0C8  04E2
                      MPR-23090.IC41    "                     9532  4C1C
                      MPR-23091.IC42    "                     925D  02FB
                      MPR-23092.IC43    "                     0809  7050
                      MPR-23093.IC44    "                     72BC  9311
                      MPR-23094.IC45    "                     DE84  9D8A
                      MPR-23095.IC46    "                     7A5C  E7FC
                      MPR-23096.IC47    "                     6806  1392
                      MPR-23097.IC48    "                     EDF1  7BD1
                      MPR-23098.IC49    "                     B82D  E114
                      MPR-23099.IC50    "                     5792  E5E5
                      MPR-23100.IC51    "                     3AF3  A97C
                      MPR-23101.IC52    "                     A8CC  721D
                      MPR-23102.IC53    "                     CED7  D3CF
                      MPR-23103.IC54    "                     6B67  FC76
                      MPR-23104.IC55    "                     586C  6954
                      MPR-23105.IC56    "                     13A0  DB38
                      MPR-23106.IC57    "                     4F03  42BF
                      MPR-23107.IC58    "                     8EA6  ADB6
                      MPR-23108.IC59    "                     8645  FC30
                      MPR-23109.IC60    "                     3847  CA6B
                      MPR-23110.IC61    "                     4140  01C4
                      MPR-23111.IC62    "                     EBE6  8085
                      MPR-23112.IC63    "                     B68B  7467
                      MPR-23113.IC64    "                     4715  4787
                      MPR-23114.IC65    "                     3CD6  144A
                      MPR-23115.IC66    "                     E5D3  BA35
                      MPR-23116.IC67    "                     E668  08ED
                      MPR-23117.IC68    "                     1FE8  C4A1

                      EPR-23174.IC29    27C322 EPROM          3B2E
                      EPR-23175.IC30    "                     F377
                      EPR-23176.IC31    "                     5F01   4174
                      EPR-23177.IC32    "                     3594   38B3
                      other EPROM sockets not used

                      315-5881 stamped 317-0277-COM


AICA PCB
--------------

837-13629  171-7911B  SEGA 1998
|------------------------|
|       K4S641632        |
|                        |
|                        |
|                        |
| C                      |
| N                    C |
| 1      315-6232      N |
|                      3 |
|                        |
|                        |
|      CN4         CN2   |
|------------------------|
Notes:
      K4S641632 - Samsung K4S641632 64Mbit SDRAM (1M x 16Bit x 4 Banks Synchronous DRAM)
      CN2       - AICA JTAG connector. Pinout:
                   VTref  1  8  GND
                   nTRST  2  9  GND
                   TDI    3 10  GND
                   TMS    4 11  GND
                   TCK    5 12  GND
                   TDO    6 13  RESET
                   VTref  7 14  GND

Network PCB
-----------

837-13404  171-7641B
|-----------------------------------|
| 40MHz      LATTICE     315-5917   |
|            PLSI2032               |
|            (315-5958A)    315-5917|
|   PAL                             |
|                          62256    |
|             315-5804     62256    |
|                          62256    |
|                          62256    |
|  68000          PAL               |
|  62256                            |
|  62256          PAL               |
|-----------------------------------|
Notes:
      62256 - 32k x8 SRAM


I/O PCB
-------

837-13551  171-7780D
|----------------------------|
|CN4  CN5     CN6     CN7 CN8|
| LED2  ADM485               |
|       TMP90PH44            |
|    14.745MHz          LED1 |
|CN1 CN2     CN3             |
|----------------------------|
Notes:
      TMP90PH44 - Toshiba TMP90PH44 TLCS-90 series microcontroller with
                  16k internal OTP PROM and 512 bytes internal RAM
            CN1 - 5 pin connector for +12v
            CN2 - 5 pin connector for +12v
            CN3 - 60 pin flat cable connector for digital controls & buttons
            CN4 - USB connector
            CN5 - USB connector
            CN6 - 26 pin flat cable connector for analog controls
            CN7 - 4 pin connector for +5v
            CN8 - 4 pin connector for +5v


Filter PCB
----------

839-1079  171-7789B SEGA 1998
|----------------------------------------------------|
|                CN6                CN11        CN9  |
|                               CN12   CN10          |
|                CN5  CN4   CN3           CN2   CN1  |
|                                                    |
|                                                    |
|  CNTX CNRX CN7       DN2               DN1         |
|----------------------------------------------------|
Notes:
      CN1  - 8 pin JVS power connector
      CN2  - 6 pin JVS power connector
      CN3  - 15 pin VGA connector 24k/31k
      CN4  - 15 pin VGA connector 24k/31k. Not populated
      CN5  - red/white RCA audio connectors
      CN6  - red/white RCA audio connectors
      CN7  - USB connector. Plugs into JVS I/O PCB using common A-B USB cable
      CN8  - Optical network connector, re-labelled CNTX. Sometimes not populated
      CN9  - Optical network connector, re-labelled CNTR. Sometimes not populated
      CN10 - Unknown. Not populated
      CN11 - RS422 connector. Not populated
      CN12 - Midi connector. Not populated
   DN1/DN2 - Connectors joining to main board. These connectors
             are on the other side of the PCB

*/

/*
    New hardware notes from Stefano Teso:

  - The master SH-4 port A: the bit layout for this thing is (MSB left)

    xxxx xxii iiee eexM

    x = unused
    i = IRQ causes (active low)
    e = Mainboard EEPROM (active low)
    M = connected to the slave SH-4 NMI pin; writing a specific bit
    pattern here (3 ones, 3 zeros, 7 ones) sends an NMI to the slave

    Bit 1 of the slave port A is used for master-slave communication as
    well, but I have yet to figure out how. It doesn't seem to be needed
    for emulation at this point though. Master-slave communication seems
    to work okay after emulating the M bit here.

  - There's an additional indirect-DMA-like device on the GPU at
    150000(0C,10,14). The table indicating where the data is, how long it
    is, and how to operate on it, is located at the bottom of GPU command
    RAM (14xxxxxx), defaulting at 143FC000 (whose bus address, specified
    by 1500000C is 483FC000.) It is used for (my guess) on-the-fly texture
    format conversion. Upon termination, it raises a GPU IRQ. It looks
    like airtrix first uploads the data to be converted somewhere using
    the memory controller's DMA, then instructs the GPU indirect DMA thing
    to read it and perform the conversion.

  - GPU IRQs: it looks like the GPU IRQs are as follows:

    15000088:

    bit 0: the GPU indirect-DMA-like device is done
    bit 1: vblank (or hblank)
    bit 2: the GPU at 15xxxxxx is done and needs feeding (means that
    commands are uploaded to CMDRAM and registers fiddled with, see bit 2
    below.)
    bit 8: any bit of 1A000018 is set

    1A000018:

    bit 1: vblank (or hblank)
    bit 2: GPU at 1Axxxxxx is done and needs feeding (same as bit 2
    above; note that both IRQs must be raised -- not necessarily at the
    same time -- for the whole "let's upload data to the GPU" routine to
    be performed.)

    My gut feeling tells me that there are two different GPUs: one
    processes the command stream and does the rendering on even frames,
    the other does the same for odd frames. Registers 1500007x may specify
    where the command stream start is (the initial GPU PC) and possibly
    the location of two distinct stack pointers (the GPU supports
    subroutines, after all.)

  - the serial device at 0080000(A|C) is not an EEPROM; it's likely some
    weird device that is used to query the hierarchy of the attached
    input/output devices. Probably the naomi has something similar, I
    haven't looked into it yet.

*/

/*
 * Differences from MAME:
 * Written for the legacy C interfaces, with the bus of the two PCI bridges
 * decoded by functions instead of address maps. The bit 0 of the port A of
 * the master is the NMI of the slave, whose handler clears the NMI flag of
 * its DMAC, instead of the IRL3. The Test and Service switches of the board
 * are swapped, as the BIOS reads them. The protection of NASCAR Arcade is
 * emulated, and also the graphics, the sound, and the controls of all the
 * games, that MAME does not have.
 *
 * The EEPROM of the MIE is not empty at the first start, to have the sound in
 * the attract mode, and it's for a cabinet of one player in NASCAR Arcade,
 * that refuses the others. Its country is an option, by default one with
 * the texts in English.
 *
 * The drive board of NASCAR Arcade is not emulated. The game sends the forces
 * of the wheel, but it does not need the replies.
 *
 * Virtual-On 4 has its card reader. The cards are made by another cabinet,
 * that is the same game with the GAME START MODE set to VENDOR in the menu
 * GAME ASSIGNMENTS of the GAME TEST MENU. The last card is kept in the NVRAM
 * and in the normal game is inserted when a Virtuaroid is selected.
 */

#include "driver.h"
#include "cpu/sh4/sh4.h"
#include "includes/hikaru.h"
#include "machine/mie.h"
#include "machine/miez80.h"
#include "machine/naomiser.h"
#include "machine/s3156154.h"
#include "machine/s93c46.h"
#include "machine/naomibd.h"
#include "machine/sega315_5881.h"
#include "machine/x76f100.h"

#define CPU_CLOCK 200000000

#define NVRAM_SIZE 0x10000
#define PROTRAM_SIZE 0x10000

UINT32* hikaru_ram[2];
UINT32* hikaru_cmdram;

static UINT64* master_ram;
static UINT64* slave_ram;
static UINT64* shared_ram;
static UINT32* backup_ram;
static UINT32* prot_ram;
static UINT32 prot_key;
static UINT8 fpga_used; /* the board of NASCAR Arcade, with another protection without its RAM */
static int card_reader; /* one of NAOMI_SERIAL_* */
static UINT32 fpga_control, fpga_data;
static UINT8 gear, gear_buttons; /* of NASCAR Arcade */
static UINT32 eprom_mask; /* of the size of a couple of EPROMs */
static struct s93c46 main_eeprom;
static struct s93c46 mie_eeprom;
static int mie_players; /* of the cabinet */
static UINT8 mie_eeprom_start[128];
static UINT8 irq_pending;
static UINT8 irq_mask;
static UINT8 mie_port_d;
static UINT8 mie_busrq;

static void irq_update(void)
{
	cpunum_set_input_line(HIKARU_CPU_MASTER, SH4_IRL2, (irq_pending & irq_mask) ? ASSERT_LINE : CLEAR_LINE);
}

void hikaru_gpu_irq(int state)
{
	irq_pending = (irq_pending & ~0x01) | (state ? 0x01 : 0);
	cpunum_set_input_line(HIKARU_CPU_SLAVE, SH4_IRL2, state ? ASSERT_LINE : CLEAR_LINE);
	irq_update();
}

void hikaru_sound_irq(int state)
{
	irq_pending = (irq_pending & ~0x10) | (state ? 0x10 : 0);
	irq_update();
}

/**
 * The output pins of the port A of a SH-4, with the others pulled up. The
 * high word is the port configuration, with the bit 0 of each couple set
 * for the outputs.
 */
static UINT16 porta_pins(UINT32 data)
{
	UINT16 pins = 0;
	int i;

	for (i = 0; i < 8; ++i)
		if (!BIT(data, 16 + i * 2) || BIT(data, i))
			pins |= 1 << i;
	return pins;
}

/*
 * main SH4 port A
 * 0 - /NMI Slave SH4 (/IRL3 in MAME)
 * 1 - LED5 (active high)
 * 2 - 93C46 DI / 76F100 SCL
 * 3 - 93C46 SK / 76F100 SDA
 * 4 - 93C46 CS / 76F100 RST
 * 5 - 93C46 DO / 76F100 CS
 * 6 - /INT0 ANT_INT
 * 7 - /INT1 SZK_INT (AICA)
 * 8 - /INT2 CN4_INT
 * 9 - /INT4 CN3_INT1
 */
static READ64_HANDLER(master_porta_r)
{
	return (s93c46_read(&main_eeprom) << 5) | (!BIT(irq_pending, 0) << 6) | (!BIT(irq_pending, 4) << 7)
		| (!BIT(irq_pending, 5) << 8) | (!BIT(irq_pending, 7) << 9);
}

static WRITE64_HANDLER(master_porta_w)
{
	UINT16 pins = porta_pins(data);

	/*
	 * The slave clears the NMI flag of its DMAC in the handler, so this is
	 * the NMI pin.
	 */
	cpunum_set_input_line(HIKARU_CPU_SLAVE, INPUT_LINE_NMI, BIT(pins, 0) ? CLEAR_LINE : ASSERT_LINE);
	s93c46_write(&main_eeprom, BIT(pins, 4), BIT(pins, 3), BIT(pins, 2), 0);
}

/*
 * slave SH4 port A
 * 0 - /IRL3 Main SH4
 * 1 - LED6 (active high)
 * 6-9 - DIPSW 4
 */
static READ64_HANDLER(slave_porta_r)
{
	return readinputportbytag("DIPSW") << 6;
}

static WRITE64_HANDLER(slave_porta_w)
{
	cpunum_set_input_line(HIKARU_CPU_MASTER, SH4_IRL3, BIT(porta_pins(data), 0) ? CLEAR_LINE : ASSERT_LINE);
}

/*
 * MIE GPIO ports:
 *  A not populated DIPSW 6
 *  B pending IRQs (active high)
 *    0 - INT0 ANT_INT
 *    1 - PortF 4
 *    2 - PortF 5
 *    3 - PortF 6
 *    4 - INT1 SZK_INT (AICA)
 *    5 - INT2 CN4_INT
 *    6 - INT3 CN3_INT0
 *    7 - INT4 CN3_INT1
 *  C INT_MASK, for main SH4 IRL2, 1=enabled, as the port B
 *  D Reset (active low) and clock control
 *    0 - System Reset
 *    1 - GP_RES (all GPU ASICs reset)
 *    2 - Slave SH4 Reset
 *    3 - CN4_RES
 *    4 - PCI1_RES (Eurasia)
 *    5 - SND_RES
 *    6 - V S0, video clock PLL control
 *    7 - V S1, video clock PLL control
 *  E LEDs and GPU JTAG
 *    0-3 - LEDs 7-10
 *    4 - TRST
 *    5 - TDO
 *    6 - TMS
 *    7 - TCK
 *  F
 *    0 - 93C46 SK
 *    1 - 93C46 DI
 *    2 - 93C46 ORG
 *    3 - 93C46 CS
 *    4 - PortF 4 interrupt
 *    5 - PortF 5 interrupt
 *    6 - PortF 6 interrupt
 *    7 - GPU JTAG control, 0 - port E, 1 - external
 *  G
 *    0 - 93C46 DO
 *    1 -
 *    2 - /Service SW8
 *    3 - /Test SW7
 *    4 - FAN2 sensor
 *    5 - FAN1 sensor (not populated)
 *    6 - FAN0 sensor (not populated)
 *    7 - GPU JTAG chain TDO input
 */
static UINT8 mie_port_r(int port)
{
	switch (port) {
	case 1 : return irq_pending;
	case 6 : return (readinputportbytag("MIE.6") & 0xfe) | s93c46_read(&mie_eeprom);
	}
	return 0xff;
}

static void mie_resets_w(UINT8 data)
{
	UINT8 changed = data ^ mie_port_d;

	mie_port_d = data;
	if (BIT(changed, 2))
		cpunum_set_input_line(HIKARU_CPU_SLAVE, INPUT_LINE_RESET, BIT(data, 2) ? CLEAR_LINE : ASSERT_LINE);
	if (BIT(changed, 1) || BIT(changed, 4))
		hikaru_video_reset_lines(!BIT(data, 1), !BIT(data, 4));
	if (BIT(changed, 5) && !BIT(data, 5))
		hikaru_sound_reset();
}

static void mie_port_w(int port, UINT8 data)
{
	switch (port) {
	case 2 :
		irq_mask = data;
		irq_update();
		break;
	case 3 :
		mie_resets_w(data);
		break;
	case 5 :
		s93c46_write(&mie_eeprom, BIT(data, 3), BIT(data, 0), BIT(data, 1), BIT(data, 2));
		irq_pending = (irq_pending & ~0x0e) | ((data >> 3) & 0x0e);
		irq_update();
		break;
	}
}

static UINT32 mie_window_r(UINT32 address, UINT32 mem_mask)
{
	UINT32 data = 0xff00ff00;
	int i;

	for (i = 0; i < 2; ++i) {
		UINT32 offset = ((address & 0x3ffff) >> 1) + i;
		if ((mem_mask >> (i * 16)) & 0xff)
			continue;
		data |= (offset < 0x10000 ? miez80_host_port_r(offset) : miez80_host_mem_r(offset)) << (i * 16);
	}
	return data;
}

static void mie_window_w(UINT32 address, UINT32 data, UINT32 mem_mask)
{
	int i;

	for (i = 0; i < 2; ++i) {
		UINT32 offset = ((address & 0x3ffff) >> 1) + i;
		if ((mem_mask >> (i * 16)) & 0xff)
			continue;
		if (offset < 0x10000)
			miez80_host_port_w(offset, data >> (i * 16));
		else
			miez80_host_mem_w(offset, data >> (i * 16));
	}
}

static UINT16 prot_ram_r(UINT32 address)
{
	UINT32 data = prot_ram[(address & 0x7fff) / 2] >> ((address & 1) * 16);
	return ((data & 0xff) << 8) | ((data >> 8) & 0xff);
}

/**
 * The protection of NASCAR Arcade, the 317-0283-COM. It decompresses the data
 * at the start of the mask ROMs, with the method of the NAOMI M1 boards. The
 * game compares it with a text, and if it's different it stops, or it makes
 * the picture always more blurred.
 *
 *  00 control, the bit 31 starts the decompression
 *  04 status, ready with the bits 15 and 31
 *  08 identification
 *  0c not used
 *  10 the next bytes, as many as read
 */
static UINT32 fpga_r(UINT32 address, UINT32 mem_mask)
{
	UINT32 data = 0;
	int i;

	switch (address) {
	case 0x00 :
		return fpga_control;
	case 0x04 :
		return fpga_control & 0x80000000 ? 0x80008000 : 0;
	case 0x08 :
		return 0x4252;
	case 0x0c :
		return fpga_data;
	case 0x10 :
		for (i = 0; i < 32; i += 8)
			if (!((mem_mask >> i) & 0xff) && (fpga_control & 0x80000000))
				data |= naomi_m1_read() << i;
		return data;
	}
	return 0;
}

static void fpga_w(UINT32 address, UINT32 data, UINT32 mem_mask)
{
	UINT32 last = fpga_control;

	switch (address) {
	case 0x00 :
		COMBINE_DATA(&fpga_control);
		if (fpga_control & ~last & 0x80000000)
			naomi_m1_start();
		break;
	case 0x0c :
		COMBINE_DATA(&fpga_data);
		break;
	}
}

static UINT32 prot_r(UINT32 address, UINT32 mem_mask)
{
	/* the ready flag at 0 is active low */
	return address == 0xc && !(mem_mask >> 16) ? (UINT32)sega315_5881_decrypt_r() << 16 : 0;
}

static void prot_w(UINT32 address, UINT32 data, UINT32 mem_mask)
{
	switch (address) {
	case 0x8 :
		if (!(mem_mask & 0xffff))
			sega315_5881_addrlo_w(data);
		if (!(mem_mask >> 16))
			sega315_5881_addrhi_w(data >> 16);
		break;
	case 0xc :
		if (!(mem_mask & 0xffff))
			sega315_5881_set_subkey(data);
		break;
	}
}

/**
 * The memories of the bus read without side effects. Returns also the words
 * up to their end.
 */
static UINT32* bus_memory(UINT32 address, UINT32* words)
{
	UINT32* base;
	UINT32 offset, size;

	switch (address >> 24) {
	case 0x10 :
	case 0x11 :
	case 0x12 :
	case 0x13 :
		/* a couple of EPROMs for each page */
		base = (UINT32*)memory_region(REGION_USER1);
		size = memory_region_length(REGION_USER1);
		offset = (address & 0x3000000) | (address & eprom_mask);
		if (offset >= size)
			return 0;
		*words = (eprom_mask + 1 - (address & eprom_mask)) / 4;
		return base + offset / 4;
	case 0x40 :
	case 0x41 :
		base = hikaru_ram[HIKARU_CPU_SLAVE];
		size = HIKARU_RAM_SIZE;
		offset = address - 0x40000000;
		break;
	case 0x48 :
		base = hikaru_cmdram;
		size = HIKARU_CMDRAM_SIZE;
		offset = address & (HIKARU_CMDRAM_SIZE - 1);
		break;
	case 0x70 :
	case 0x71 :
		base = hikaru_ram[HIKARU_CPU_MASTER];
		size = HIKARU_RAM_SIZE;
		offset = address - 0x70000000;
		break;
	case 0x0c :
	case 0x0d :
		base = hikaru_soundram[(address >> 24) & 1];
		size = HIKARU_SOUNDRAM_SIZE;
		if (!(address & 0x800000))
			return 0;
		offset = address & 0x7fffff;
		break;
	case 0xf3 :
		base = hikaru_fbram;
		size = HIKARU_FBRAM_SIZE;
		offset = address & 0xffffff;
		break;
	default :
		if ((address >> 28) != 2)
			return 0;
		base = (UINT32*)memory_region(REGION_USER2);
		size = memory_region_length(REGION_USER2);
		offset = address - 0x20000000;
		break;
	}
	if (!base || offset >= size)
		return 0;
	*words = (size - offset) / 4;
	return base + offset / 4;
}

static UINT32 bus_r(UINT32 address, UINT32 mem_mask)
{
	UINT32 words;
	UINT32* memory = bus_memory(address, &words);

	if (memory)
		return *memory;

	switch (address >> 24) {
	case 0x00 :
		if (address >= 0x00800000 && address < 0x00840000)
			return mie_window_r(address, mem_mask);
		if (address >= 0x00c00000 && address < 0x00c00000 + NVRAM_SIZE)
			return backup_ram[(address - 0x00c00000) / 4];
		if (address < HIKARU_ANTARCTIC_SIZE)
			return hikaru_antarctic_r(address, mem_mask);
		if (address >= 0x00400000 && address < 0x00800000)
			return 0;
		break;
	case 0x02 :
		return (!miez80_busak_r() << 8) | 0x600;
	case 0x04 :
	case 0x06 :
		if ((address & 0xffffff) < HIKARU_TEXRAM_SIZE)
			return hikaru_texram_r((address >> 25) & 1, address & 0xffffff);
		break;
	case 0x0a :
		if (fpga_used && address < 0x0a000014)
			return fpga_r(address & 0x1f, mem_mask);
		if (!prot_key)
			break;
		if (address < 0x0a000000 + PROTRAM_SIZE)
			return prot_ram[(address & 0xffff) / 4];
		if (address < 0x0a010010)
			return prot_r(address & 0xf, mem_mask);
		break;
	case 0x0c :
	case 0x0d :
		return hikaru_sound_r((address >> 24) & 1, address & 0xffffff, mem_mask);
	case 0x14 :
		return x76f100_sda_read();
	case 0x18 :
	case 0x19 :
	case 0x1a :
	case 0x1b :
	case 0x1c :
	case 0x1d :
	case 0x1e :
	case 0x1f :
		/* the BIOS looks here for another type of ROM board */
		return 0;
	case 0xf2 :
		return hikaru_eurasia_r(address & 0xffffff, mem_mask);
	}
	logerror("cpu %d: unmapped bus read %08x (%08x), pc=%08x\n", cpu_getactivecpu(), address, ~mem_mask, activecpu_get_pc());
	return 0;
}

static void bus_w(UINT32 address, UINT32 data, UINT32 mem_mask)
{
	UINT32 words;
	UINT32* memory;

	if (address < 0x10000000 || address >= 0x30000000) {
		memory = bus_memory(address, &words);
		if (memory) {
			COMBINE_DATA(memory);
			return;
		}
	}

	switch (address >> 24) {
	case 0x00 :
		if (address >= 0x00800000 && address < 0x00840000) {
			mie_window_w(address, data, mem_mask);
			return;
		}
		if (address >= 0x00c00000 && address < 0x00c00000 + NVRAM_SIZE) {
			COMBINE_DATA(&backup_ram[(address - 0x00c00000) / 4]);
			return;
		}
		if (address < HIKARU_ANTARCTIC_SIZE) {
			hikaru_antarctic_w(address, data, mem_mask);
			return;
		}
		if (address >= 0x00400000 && address < 0x00800000)
			return;
		break;
	case 0x02 :
		if (!(mem_mask & 0xff00)) {
			/*
			 * Each CPU has its own request: at boot one asks for the
			 * bus while the other gives it back.
			 */
			UINT8 bit = 1 << cpu_getactivecpu();
			mie_busrq = (mie_busrq & ~bit) | (BIT(data, 8) ? bit : 0);
			miez80_busrq_w(mie_busrq != 0);
		}
		return;
	case 0x04 :
	case 0x06 :
		if ((address & 0xffffff) < HIKARU_TEXRAM_SIZE) {
			hikaru_texram_w((address >> 25) & 1, address & 0xffffff, data, mem_mask);
			return;
		}
		break;
	case 0x0a :
		if (fpga_used && address < 0x0a000014) {
			fpga_w(address & 0x1f, data, mem_mask);
			return;
		}
		if (!prot_key)
			break;
		if (address < 0x0a000000 + PROTRAM_SIZE) {
			COMBINE_DATA(&prot_ram[(address & 0xffff) / 4]);
			return;
		}
		if (address < 0x0a010010) {
			prot_w(address & 0xf, data, mem_mask);
			return;
		}
		break;
	case 0x0c :
	case 0x0d :
		hikaru_sound_w((address >> 24) & 1, address & 0xffffff, data, mem_mask);
		return;
	case 0x14 :
		if (!(mem_mask & 0xff)) {
			x76f100_cs_write(!BIT(data, 2));
			x76f100_rst_write(!BIT(data, 3));
			x76f100_scl_write(BIT(data, 1));
			x76f100_sda_write(BIT(data, 0));
		}
		return;
	case 0xf2 :
		hikaru_eurasia_w(address & 0xffffff, data, mem_mask);
		return;
	}
	logerror("cpu %d: unmapped bus write %08x = %08x (%08x), pc=%08x\n", cpu_getactivecpu(), address, data, ~mem_mask, activecpu_get_pc());
}

static UINT32 bus_copy(UINT32 source, UINT32 destination, UINT32 words)
{
	UINT32 source_words = 0, destination_words = 0;
	const UINT32* from = bus_memory(source, &source_words);
	UINT32* to = bus_memory(destination, &destination_words);

	if (!from || !to || (destination >= 0x10000000 && destination < 0x30000000))
		return 0;
	words = MIN(words, MIN(source_words, destination_words));
	memmove(to, from, words * 4);
	return words;
}

/**
 * The PCI devices are always at the addresses that the software gives to
 * them, so only the identification is needed.
 */
static UINT32 master_config_r(UINT32 address, UINT32 mem_mask)
{
	return address == 0x1000 ? 0x17c711db : 0;
}

static UINT32 slave_config_r(UINT32 address, UINT32 mem_mask)
{
	return address == 0x0800 ? 0x17c311db : 0;
}

static void config_w(UINT32 address, UINT32 data, UINT32 mem_mask)
{
	logerror("cpu %d: PCI config write %08x = %08x (%08x)\n", cpu_getactivecpu(), address, data, ~mem_mask);
}

static void master_bridge_irq(int state)
{
	cpunum_set_input_line(HIKARU_CPU_MASTER, SH4_IRL1, state ? ASSERT_LINE : CLEAR_LINE);
}

static void slave_bridge_irq(int state)
{
	cpunum_set_input_line(HIKARU_CPU_SLAVE, SH4_IRL1, state ? ASSERT_LINE : CLEAR_LINE);
}

static const struct s3156154_interface master_bridge = {
	0, bus_r, bus_w, master_config_r, config_w, bus_copy, master_bridge_irq
};

static const struct s3156154_interface slave_bridge = {
	0xffffffff, bus_r, bus_w, slave_config_r, config_w, bus_copy, slave_bridge_irq
};

static ADDRESS_MAP_START(master_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x00000000, 0x001fffff) AM_ROM AM_REGION(REGION_CPU1, 0)
	AM_RANGE(0x00000000, 0x03ffffff) AM_READWRITE(s3156154_0_aperture2_r, s3156154_0_aperture2_w)
	AM_RANGE(0x04000000, 0x040000ff) AM_READWRITE(s3156154_0_regs_r, s3156154_0_regs_w)
	AM_RANGE(0x0c000000, 0x0dffffff) AM_RAM AM_BASE(&master_ram)
	AM_RANGE(0x14000000, 0x17ffffff) AM_READWRITE(s3156154_0_aperture0_r, s3156154_0_aperture0_w)
	AM_RANGE(0x18000000, 0x1bffffff) AM_READWRITE(s3156154_0_aperture1_r, s3156154_0_aperture1_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(slave_map, ADDRESS_SPACE_PROGRAM, 64)
	AM_RANGE(0x00000000, 0x001fffff) AM_ROM AM_REGION(REGION_CPU1, 0)
	AM_RANGE(0x00000000, 0x03ffffff) AM_READWRITE(s3156154_1_aperture2_r, s3156154_1_aperture2_w)
	AM_RANGE(0x04000000, 0x040000ff) AM_READWRITE(s3156154_1_regs_r, s3156154_1_regs_w)
	AM_RANGE(0x0c000000, 0x0dffffff) AM_RAM AM_BASE(&slave_ram)
	AM_RANGE(0x10000000, 0x103fffff) AM_RAM AM_MIRROR(0x00c00000) AM_BASE(&shared_ram)
	AM_RANGE(0x14000000, 0x17ffffff) AM_READWRITE(s3156154_1_aperture0_r, s3156154_1_aperture0_w)
	AM_RANGE(0x18000000, 0x1bffffff) AM_READWRITE(s3156154_1_aperture1_r, s3156154_1_aperture1_w)
ADDRESS_MAP_END

static ADDRESS_MAP_START(master_port, ADDRESS_SPACE_IO, 64)
	AM_RANGE(0, 7) AM_READWRITE(master_porta_r, master_porta_w)
	AM_RANGE(8, 0x17) AM_NOP
ADDRESS_MAP_END

static ADDRESS_MAP_START(slave_port, ADDRESS_SPACE_IO, 64)
	AM_RANGE(0, 7) AM_READWRITE(slave_porta_r, slave_porta_w)
	AM_RANGE(8, 0x17) AM_NOP
ADDRESS_MAP_END

/**
 * The switches of NASCAR Arcade, with the gear lever that follows the shift
 * buttons. The lever has four positions that stay.
 */
static UINT32 nascar_player_r(unsigned player)
{
	/* lines of up, down, and left of the lever, for the neutral and the four gears */
	static const UINT16 position[5] = { 0x0000, 0x2800, 0x1800, 0x2000, 0x1000 };
	UINT8 buttons, edge;

	if (player == 0)
		return readinputportbytag("P1");
	buttons = readinputportbytag("GEARS");
	edge = buttons & ~gear_buttons;
	gear_buttons = buttons;
	if ((edge & 0x01) && gear < 4)
		++gear;
	if ((edge & 0x02) && gear > 0)
		--gear;
	return position[gear];
}

/* the board of NASCAR Arcade, with more outputs for the drive board */
static const struct jvs_board jvs_837_13741 = {
	"SEGA ENTERPRISES,LTD.;837-13741  I/O CONTROL BD2;Ver0.15;99/06",
	2, 12, 2, 8, 0, 0, 22,
	"TILT", { 0, 0 }, "COINS",
	{ "A0", "A1", "A2", "A3", "A4", "A5", "A6", "A7" },
	{ 0 }, { 0 },
	nascar_player_r
};

static const struct jvs_board* const hikaru_boards[] = { &jvs_837_13551 };
static const struct jvs_board* const nascar_boards[] = { &jvs_837_13741 };

static const struct miez80_interface hikaru_mie = {
	HIKARU_CPU_MIE, mie_port_r, mie_port_w, 1
};

/**
 * Update the checksum of the settings, kept in two copies of 64 bytes. It's
 * the CRC of the first 60 bytes, combined with the next two.
 */
static void mie_eeprom_checksum(UINT8* data)
{
	UINT16 crc = 0x9cd6;
	int i, j;

	for (i = 0; i < 60; ++i) {
		crc ^= data[i] << 8;
		for (j = 0; j < 8; ++j)
			crc = (crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1;
	}
	data[62] = (crc & 0xff) ^ data[61];
	data[63] = (crc >> 8) ^ data[60];
	memcpy(data + 64, data, 64);
}

/**
 * Make the settings of a new board. The byte 4 is the number of players of
 * the cabinet, and the byte 6 the sound in the attract mode. The games fill
 * the rest at the first start.
 */
static void mie_eeprom_make(UINT8* data)
{
	static const UINT8 record[29] = {
		0x00, 0x00, 0x00, 0x00, 0x02, 0x01, 0x01, 0x00, 0x18, 0x00, 0x04, 0x01, 0x01, 0x01, 0x01, 0x00,
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x06
	};

	memset(data, 0, 64);
	memcpy(data, record, sizeof(record));
	data[4] = mie_players;
	mie_eeprom_checksum(data);
}

/**
 * Set the country of the board in the byte 5. No menu changes it, because
 * it was written at the factory.
 */
static void mie_eeprom_country(void)
{
	UINT8 country = readinputportbytag("COUNTRY");

	if (mie_eeprom.data[5] != country) {
		mie_eeprom.data[5] = country;
		mie_eeprom_checksum(mie_eeprom.data);
	}
}

static MACHINE_START(hikaru)
{
	hikaru_ram[HIKARU_CPU_MASTER] = (UINT32*)master_ram;
	hikaru_ram[HIKARU_CPU_SLAVE] = (UINT32*)slave_ram;
	hikaru_cmdram = (UINT32*)shared_ram;
	backup_ram = auto_malloc(NVRAM_SIZE);
	prot_ram = auto_malloc(PROTRAM_SIZE);

	sh4_set_fastram(HIKARU_CPU_MASTER, 0x0c000000, 0x0dffffff, 0, master_ram);
	sh4_set_fastram(HIKARU_CPU_SLAVE, 0x0c000000, 0x0dffffff, 0, slave_ram);
	sh4_set_jit_flags(HIKARU_CPU_MASTER, SH4_JIT_NATIVE_DIVISION);
	sh4_set_jit_flags(HIKARU_CPU_SLAVE, SH4_JIT_NATIVE_DIVISION | SH4_JIT_SKIP_HIKARU_WAIT_LOOP);

	s3156154_init(HIKARU_CPU_MASTER, &master_bridge);
	s3156154_init(HIKARU_CPU_SLAVE, &slave_bridge);
	hikaru_sound_init();
	mie_init(fpga_used ? nascar_boards : hikaru_boards, 1);
	naomi_serial_init(card_reader);
	miez80_init(&hikaru_mie);
	s93c46_init(&main_eeprom, "main_eeprom", memory_region(REGION_USER3));
	mie_eeprom_make(mie_eeprom_start);
	s93c46_init(&mie_eeprom, "mie_eeprom", mie_eeprom_start);
	x76f100_init(memory_region(REGION_USER4));
	if (prot_key)
		sega315_5881_init(prot_key, prot_ram_r);
	if (fpga_used)
		naomi_m1_init(0x56dedf33, memory_region(REGION_USER2), memory_region_length(REGION_USER2));

	state_save_register_global_pointer(backup_ram, NVRAM_SIZE / 4);
	state_save_register_global_pointer(prot_ram, PROTRAM_SIZE / 4);
	state_save_register_global(fpga_control);
	state_save_register_global(fpga_data);
	state_save_register_global(gear);
	state_save_register_global(gear_buttons);
	state_save_register_global(irq_pending);
	state_save_register_global(irq_mask);
	state_save_register_global(mie_port_d);
	state_save_register_global(mie_busrq);
	return 0;
}

static MACHINE_RESET(hikaru)
{
	irq_pending = 0;
	irq_mask = 0;
	mie_port_d = 0xff;
	mie_busrq = 0;
	fpga_control = 0;
	fpga_data = 0;
	gear = 0;
	gear_buttons = 0;
	memset(prot_ram, 0, PROTRAM_SIZE);
	s93c46_reset(&main_eeprom);
	s93c46_reset(&mie_eeprom);
	mie_eeprom_country();
	x76f100_reset();
	if (prot_key)
		sega315_5881_reset();
	s3156154_reset(HIKARU_CPU_MASTER);
	s3156154_reset(HIKARU_CPU_SLAVE);
	miez80_reset();
	naomi_serial_reset();
	hikaru_sound_reset();
	hikaru_video_reset();
	irq_update();
}

static NVRAM_HANDLER(hikaru)
{
	if (read_or_write) {
		nvram_write(file, "nvram", backup_ram, NVRAM_SIZE);
		nvram_write(file, "main_eeprom", main_eeprom.data, sizeof(main_eeprom.data));
		nvram_write(file, "mie_eeprom", mie_eeprom.data, sizeof(mie_eeprom.data));
	} else {
		if (!nvram_read(file, "nvram", backup_ram, NVRAM_SIZE))
			memset(backup_ram, 0, NVRAM_SIZE);
		nvram_read(file, "main_eeprom", main_eeprom.data, sizeof(main_eeprom.data));
		nvram_read(file, "mie_eeprom", mie_eeprom.data, sizeof(mie_eeprom.data));
	}
	x76f100_nvram(file, "rombd_eeprom", read_or_write);
	nvram_handler_naomi_card(file, read_or_write);
}

/* clock mode 5, master mode */
static struct sh4_config sh4_pins = { 0x85 };

/* the 31 kHz mode of the screen */

static MACHINE_DRIVER_START(hikaru)
	MDRV_CPU_ADD_TAG("master", SH4LE, CPU_CLOCK)
	MDRV_CPU_CONFIG(sh4_pins)
	MDRV_CPU_PROGRAM_MAP(master_map, 0)
	MDRV_CPU_IO_MAP(master_port, 0)
	MDRV_CPU_VBLANK_INT(hikaru_vblank, 1)

	MDRV_CPU_ADD_TAG("slave", SH4LE, CPU_CLOCK)
	MDRV_CPU_CONFIG(sh4_pins)
	MDRV_CPU_PROGRAM_MAP(slave_map, 0)
	MDRV_CPU_IO_MAP(slave_port, 0)

	MDRV_IMPORT_FROM(miez80)
	MDRV_IMPORT_FROM(hikaru_sound)

	MDRV_FRAMES_PER_SECOND(HIKARU_LINES_PER_SECOND / HIKARU_SCREEN_HEIGHT)
	MDRV_VBLANK_DURATION((HIKARU_SCREEN_HEIGHT - HIKARU_VISIBLE_HEIGHT) * 1000000 / HIKARU_LINES_PER_SECOND)
	MDRV_INTERLEAVE(100)
	MDRV_MACHINE_START(hikaru)
	MDRV_MACHINE_RESET(hikaru)
	MDRV_NVRAM_HANDLER(hikaru)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT | VIDEO_NEEDS_6BITS_PER_GUN | VIDEO_UPDATE_AT_FRAME_END_ONLY | VIDEO_SUPPORTS_OPENGL)
	MDRV_SCREEN_SIZE(640, 480)
	MDRV_VISIBLE_AREA(0, 639, 0, 479)
	MDRV_PALETTE_LENGTH(32768)
	MDRV_VIDEO_START(hikaru)
	MDRV_VIDEO_UPDATE(hikaru)
MACHINE_DRIVER_END

static INPUT_PORTS_START(hikaru_board)
	PORT_START_TAG("MIE.6")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_SERVICE_NO_TOGGLE(0x08, IP_ACTIVE_LOW)
	PORT_BIT(0xf3, IP_ACTIVE_LOW, IPT_UNUSED)

	PORT_START_TAG("DIPSW")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Unknown)) PORT_DIPLOCATION("SW4:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, DEF_STR(Unknown)) PORT_DIPLOCATION("SW4:2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, DEF_STR(Unknown)) PORT_DIPLOCATION("SW4:3")
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Unknown)) PORT_DIPLOCATION("SW4:4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

	PORT_START_TAG("COUNTRY")
	PORT_DIPNAME(0x03, 0x01, "Country")
	PORT_DIPSETTING(0x00, "Japan")
	PORT_DIPSETTING(0x01, "USA")
	PORT_DIPSETTING(0x02, "Export")

	PORT_START_TAG("TILT")
	PORT_BIT(0x80, IP_ACTIVE_HIGH, IPT_TILT)
	PORT_BIT(0x7f, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("COINS")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_COIN1)
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_COIN2)
	PORT_BIT(0xfc, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

static INPUT_PORTS_START(hikaru)
	PORT_INCLUDE(hikaru_board)

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP) PORT_8WAY
	PORT_BIT(0x1000, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN) PORT_8WAY
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT) PORT_8WAY
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_8WAY
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_BUTTON1)
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_BUTTON2)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON3)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON4)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON5)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON6)
	PORT_BIT(0x400f, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START2)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_JOYSTICK_UP) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x1000, IP_ACTIVE_HIGH, IPT_JOYSTICK_DOWN) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_JOYSTICK_LEFT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_JOYSTICK_RIGHT) PORT_8WAY PORT_PLAYER(2)
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x0040, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_PLAYER(2)
	PORT_BIT(0x0020, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_PLAYER(2)
	PORT_BIT(0x0010, IP_ACTIVE_HIGH, IPT_BUTTON6) PORT_PLAYER(2)
	PORT_BIT(0x400f, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

/* the board turns and leans */
static INPUT_PORTS_START(airtrix)
	PORT_INCLUDE(hikaru_board)

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("Up")
	PORT_BIT(0x1000, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("Down")
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Left")
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Right")
	PORT_BIT(0x4cff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0xffff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A0")
	PORT_BIT(0xff00, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_NAME("Yaw")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A1")
	PORT_BIT(0xff00, 0x80, IPT_AD_STICK2_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_NAME("Roll")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

/* the nozzles turn on a pivot, the limits are the borders of the screen with the default calibration */
static INPUT_PORTS_START(braveff)
	PORT_INCLUDE(hikaru_board)

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("P1 Water") PORT_PLAYER(1)
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("P1 Out of Screen") PORT_PLAYER(1)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("P1 Fog") PORT_PLAYER(1)
	PORT_BIT(0x7c7f, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START2)
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("P2 Water") PORT_PLAYER(2)
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("P2 Out of Screen") PORT_PLAYER(2)
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("P2 Fog") PORT_PLAYER(2)
	PORT_BIT(0x7c7f, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A0")
	PORT_BIT(0xff00, 0x7c, IPT_LIGHTGUN_X) PORT_MINMAX(0x28, 0xd0) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A1")
	PORT_BIT(0xff00, 0x8e, IPT_LIGHTGUN_Y) PORT_MINMAX(0x3c, 0xe0) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_PLAYER(1)
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A2")
	PORT_BIT(0xff00, 0x7c, IPT_LIGHTGUN_X) PORT_MINMAX(0x28, 0xd0) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_PLAYER(2)
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A3")
	PORT_BIT(0xff00, 0x8e, IPT_LIGHTGUN_Y) PORT_MINMAX(0x3c, 0xe0) PORT_SENSITIVITY(25) PORT_KEYDELTA(10) PORT_PLAYER(2)
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

static INPUT_PORTS_START(pharrier)
	PORT_INCLUDE(hikaru_board)

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("View Left")
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_NAME("View Right")
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Bullet")
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Missile")
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("Bomb")
	PORT_BIT(0x707f, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0xffff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A0")
	PORT_BIT(0xff00, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_NAME("Stick Y") PORT_REVERSE
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A1")
	PORT_BIT(0xff00, 0x80, IPT_AD_STICK_X) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(10) PORT_NAME("Stick X")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

/* the two levers are the throttles of the engines */
static INPUT_PORTS_START(swracer)
	PORT_INCLUDE(hikaru_board)

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_BUTTON4) PORT_NAME("Right Button")
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("Left Button")
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Boost")
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Brake")
	PORT_BIT(0x70ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0xffff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A0")
	PORT_BIT(0xff00, 0x80, IPT_AD_STICK_Y) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Left Throttle")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A1")
	PORT_BIT(0xff00, 0x80, IPT_AD_STICK2_Y) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(20) PORT_NAME("Right Throttle")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

static INPUT_PORTS_START(sgnascar)
	PORT_INCLUDE(hikaru_board)

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x1000, IP_ACTIVE_HIGH, IPT_BUTTON3) PORT_NAME("View Change")
	PORT_BIT(0x6fff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0xffff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A0")
	PORT_BIT(0xff00, 0x80, IPT_PADDLE) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(30) PORT_KEYDELTA(30) PORT_NAME("Steering Wheel")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A1")
	PORT_BIT(0xff00, 0x00, IPT_PEDAL) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(40) PORT_NAME("Gas Pedal")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("A2")
	PORT_BIT(0xff00, 0x00, IPT_PEDAL2) PORT_MINMAX(0x00, 0xff) PORT_SENSITIVITY(100) PORT_KEYDELTA(40) PORT_NAME("Brake Pedal")
	PORT_BIT(0x00ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("GEARS") /* converted in the position of the lever by nascar_player_r() */
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON1) PORT_NAME("Shift Up")
	PORT_BIT(0x02, IP_ACTIVE_HIGH, IPT_BUTTON2) PORT_NAME("Shift Down")
	PORT_BIT(0xfc, IP_ACTIVE_HIGH, IPT_UNUSED)
INPUT_PORTS_END

/*
 * The version for the USA has no card reader.
 * The buttons on the levers use the shoulders of the gamepad. The other two
 * buttons take the ones at the front, as their default is also the shoulders.
 */
static INPUT_PORTS_START(von4)
	PORT_INCLUDE(hikaru_board)

	PORT_MODIFY("COUNTRY")
	PORT_DIPNAME(0x03, 0x02, "Country")
	PORT_DIPSETTING(0x00, "Japan")
	PORT_DIPSETTING(0x01, "USA")
	PORT_DIPSETTING(0x02, "Export")

	PORT_START_TAG("P1")
	PORT_BIT(0x8000, IP_ACTIVE_HIGH, IPT_START1)
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_UP) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x1000, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_DOWN) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_LEFT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_RIGHT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_BUTTON1) PORT_NAME("Left Lever Shot Trigger")
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_JOYSTICKLEFT_BUTTON2) PORT_NAME("Left Lever Turbo Button")
	PORT_BIT(0x0080, IP_ACTIVE_HIGH, IPT_BUTTON5) PORT_NAME("P.I.B.") PORT_CODE(KEYCODE_Z) PORT_CODE(JOYCODE_1_BUTTON1)
	PORT_BIT(0x407f, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("P2")
	PORT_BIT(0x2000, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_UP) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x1000, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_DOWN) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0800, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_LEFT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0400, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_RIGHT) PORT_8WAY PORT_PLAYER(1)
	PORT_BIT(0x0200, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_BUTTON1) PORT_NAME("Right Lever Shot Trigger")
	PORT_BIT(0x0100, IP_ACTIVE_HIGH, IPT_JOYSTICKRIGHT_BUTTON2) PORT_NAME("Right Lever Turbo Button")
	PORT_BIT(0xc0ff, IP_ACTIVE_HIGH, IPT_UNUSED)

	PORT_START_TAG("CARD")
	PORT_BIT(0x01, IP_ACTIVE_HIGH, IPT_BUTTON6) PORT_NAME("Insert Card") PORT_CODE(KEYCODE_X) PORT_CODE(JOYCODE_1_BUTTON2)
INPUT_PORTS_END

static void board_set(UINT32 mask, UINT32 key)
{
	eprom_mask = mask;
	prot_key = key;
	fpga_used = 0;
	card_reader = NAOMI_SERIAL_NONE;
	mie_players = 2;
}

static DRIVER_INIT(hikaru)
{
	board_set(0x7fffff, 0);
}

static DRIVER_INIT(braveff)
{
	board_set(0x3fffff, 0);
}

static DRIVER_INIT(von4)
{
	board_set(0x7fffff, 0);
	card_reader = NAOMI_SERIAL_CARD_VON4;
}

static DRIVER_INIT(airtrix)
{
	board_set(0x7fffff, 0x291b02c7);
}

static DRIVER_INIT(pharrier)
{
	board_set(0x7fffff, 0x2912c68a);
}

static DRIVER_INIT(swracer)
{
	board_set(0x7fffff, 0x2903dad5);
}

static DRIVER_INIT(sgnascar)
{
	board_set(0x7fffff, 0);
	fpga_used = 1;
	mie_players = 1;
}

static DRIVER_INIT(hikcheck)
{
	board_set(0x7fffff, 0xffffffff);
}

SYSTEM_BIOS_START(hikaru)
	SYSTEM_BIOS_ADD(0, "bios0", "epr23400a (0.96)")
	SYSTEM_BIOS_ADD(1, "bios1", "epr23400 (0.92)")
	SYSTEM_BIOS_ADD(2, "bios2", "epr21904 (0.84)")
	SYSTEM_BIOS_ADD(3, "bios3", "Development / prototype (0.74)")
SYSTEM_BIOS_END

/*
 * bios 0 is SAMURAI boot rom 0.96 / 2000/8/10
 * bios 1 is SAMURAI boot rom 0.92 / 1999/7/22
 * bios 2 is SAMURAI boot rom 0.84 / 1999/07/22
 * bios 3 is SAMURAI boot rom 0.74 / 1999/5/01 Development version, have options to change country, SCSI ID, boot into debugger mode (will wait for commands from host via SCSI).
 */
#define HIKARU_BIOS \
	ROM_REGION64_LE(0x200000, REGION_CPU1, 0) \
	ROMX_LOAD("epr-23400a.ic94", 0x000000, 0x200000, CRC(2aa906a7) SHA1(098c9909b123ed6c338ac874f2ee90e3b2da4c02), ROM_BIOS(1)) \
	ROMX_LOAD("epr-23400.ic94", 0x000000, 0x200000, CRC(3d557104) SHA1(d39879f5a1acbd54ad8ee4fbd412f870c9ff4aa5), ROM_BIOS(2)) \
	ROMX_LOAD("epr-21904.ic94", 0x000000, 0x200000, CRC(d96298b6) SHA1(d10d837bc7d68eb7125c34beffe21a91305627b0), ROM_BIOS(3)) \
	ROMX_LOAD("prot_bot.ic94", 0x000000, 0x200000, CRC(7cbf2fb6) SHA1(7384e3c9314add7d61f93c9edd9fb7788d08f423), ROM_BIOS(4)) \
	ROM_REGION(0x800, REGION_CPU3, 0) \
	ROM_LOAD("315-6146.bin", 0x000, 0x800, CRC(9b197e35) SHA1(864d14d58732dd4e2ee538ccc71fa8df7013ba06))

#define HIKARU_EEPROM \
	ROM_REGION(0x80, REGION_USER3, 0) \
	ROM_LOAD("93c46.ic115", 0, 0x80, CRC(737dc714) SHA1(852a90319ac2e787b94a4fc769424b79afbaaf9d)) \
	ROM_REGION(0x84, REGION_USER4, 0) \
	ROM_LOAD("x76f100.ic85", 0, 0x84, BAD_DUMP CRC(194c6c18) SHA1(6c2de7dae32bef855d9bc556568c3a170f54caa5))

/* the internal ROM of the MIE, in its own set as in MAME */
ROM_START(mie)
	ROM_REGION(0x800, REGION_CPU3, 0)
	ROM_LOAD("315-6146.bin", 0x000, 0x800, CRC(9b197e35) SHA1(864d14d58732dd4e2ee538ccc71fa8df7013ba06))
ROM_END

ROM_START(hikaru)
	HIKARU_BIOS
	HIKARU_EEPROM
ROM_END

ROM_START(airtrix)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x0800000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-23601a.ic29", 0x0000000, 0x0400000, CRC(cd3ccc05) SHA1(49de32d3588511f37486aff900773453739d706d))
	ROM_LOAD32_WORD("epr-23602a.ic30", 0x0000002, 0x0400000, CRC(24f1bca9) SHA1(719dc4e003c1d13fcbb39604c156c89042c47dfd))
	/* ic31 unpopulated */
	/* ic32 unpopulated */
	/* ic33 unpopulated */
	/* ic34 unpopulated */
	/* ic35 unpopulated */
	/* ic36 unpopulated */

	/* ROM board using 128M TSOP48 mask ROMs */
	ROM_REGION32_LE(0x8000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-23573.ic37", 0x0000000, 0x1000000, CRC(e22a0734) SHA1(fc06d5972d285d09473874aaeb1efed2d19c8f36))
	ROM_LOAD32_WORD("mpr-23577.ic38", 0x0000002, 0x1000000, CRC(d007680d) SHA1(a795057c40b1851adb0e19e5dfb39e16206215bf))
	ROM_LOAD32_WORD("mpr-23574.ic41", 0x2000000, 0x1000000, CRC(a77034a5) SHA1(e6e8e2f747e7a972144436103741acfd7030fe84))
	ROM_LOAD32_WORD("mpr-23578.ic42", 0x2000002, 0x1000000, CRC(db612dd6) SHA1(e6813a1e16099094d67347027e058be582750ad7))
	ROM_LOAD32_WORD("mpr-23575.ic45", 0x4000000, 0x1000000, CRC(fe660f06) SHA1(73916f67d852df719fd65b1ed0f8b977c0c33390))
	ROM_LOAD32_WORD("mpr-23579.ic46", 0x4000002, 0x1000000, CRC(55e656d2) SHA1(5d0b26807cf915ab0ae5cc3a7c9dd6bec43da7b2))
	ROM_LOAD32_WORD("mpr-23576.ic49", 0x6000000, 0x1000000, CRC(c01e0329) SHA1(df1a3c83f338925d69912af56f675197e14e1793))
	ROM_LOAD32_WORD("mpr-23580.ic50", 0x6000002, 0x1000000, CRC(d260f39c) SHA1(e5cdf399defaaa7dbcee62f7ab64b898c28d8f7d))
	/* ic53 unpopulated */
	/* ic54 unpopulated */
	/* ic57 unpopulated */
	/* ic58 unpopulated */
	/* ic61 unpopulated */
	/* ic62 unpopulated */
	/* ic65 unpopulated */
	/* ic66 unpopulated */

	/* 834-14149   2000     317-0294-COM   Hikaru */
ROM_END

ROM_START(airtrixo)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x0800000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-23601.ic29", 0x0000000, 0x0400000, CRC(e0c642cb) SHA1(f04f8e13cc46d462c79ecebcded7dee9b3500bdc))
	ROM_LOAD32_WORD("epr-23602.ic30", 0x0000002, 0x0400000, CRC(fac11d21) SHA1(70b48a7e1ac4268fc09d96d6845c5a5099d4e301))
	/* ROM board using 128M TSOP48 mask ROMs */
	ROM_REGION32_LE(0x8000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-23573.ic37", 0x0000000, 0x1000000, CRC(e22a0734) SHA1(fc06d5972d285d09473874aaeb1efed2d19c8f36))
	ROM_LOAD32_WORD("mpr-23577.ic38", 0x0000002, 0x1000000, CRC(d007680d) SHA1(a795057c40b1851adb0e19e5dfb39e16206215bf))
	ROM_LOAD32_WORD("mpr-23574.ic41", 0x2000000, 0x1000000, CRC(a77034a5) SHA1(e6e8e2f747e7a972144436103741acfd7030fe84))
	ROM_LOAD32_WORD("mpr-23578.ic42", 0x2000002, 0x1000000, CRC(db612dd6) SHA1(e6813a1e16099094d67347027e058be582750ad7))
	ROM_LOAD32_WORD("mpr-23575.ic45", 0x4000000, 0x1000000, CRC(fe660f06) SHA1(73916f67d852df719fd65b1ed0f8b977c0c33390))
	ROM_LOAD32_WORD("mpr-23579.ic46", 0x4000002, 0x1000000, CRC(55e656d2) SHA1(5d0b26807cf915ab0ae5cc3a7c9dd6bec43da7b2))
	ROM_LOAD32_WORD("mpr-23576.ic49", 0x6000000, 0x1000000, CRC(c01e0329) SHA1(df1a3c83f338925d69912af56f675197e14e1793))
	ROM_LOAD32_WORD("mpr-23580.ic50", 0x6000002, 0x1000000, CRC(d260f39c) SHA1(e5cdf399defaaa7dbcee62f7ab64b898c28d8f7d))
	/* 834-14149   2000     317-0294-COM   Hikaru */
ROM_END

ROM_START(pharrier)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x4000000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-23565a.ic29", 0x0000000, 0x0400000, CRC(ca9af8a7) SHA1(e7d6badc03ec5833ee89e49dd389ee19b45da29c))
	ROM_LOAD32_WORD("epr-23566a.ic30", 0x0000002, 0x0400000, CRC(aad0057c) SHA1(c18c0f1797432c74dc21bcd806cb5760916e4936))
	ROM_LOAD32_WORD("epr-23567.ic31", 0x1000000, 0x0400000, CRC(f0e3dcdc) SHA1(422978a13e39f439da54e43a65dcad1a5b1f2f27))
	ROM_LOAD32_WORD("epr-23568.ic32", 0x1000002, 0x0400000, CRC(6eee734c) SHA1(0941761b1690ad4eeac0bf682459992c6f38a930))
	ROM_LOAD32_WORD("epr-23569.ic33", 0x2000000, 0x0400000, CRC(867c7064) SHA1(5cf0d88a1c739ba69b33f1ba3a0e5544331f63f3))
	ROM_LOAD32_WORD("epr-23570.ic34", 0x2000002, 0x0400000, CRC(556ff58b) SHA1(7eb527aee823d037d1045d850427efa42d5da787))
	ROM_LOAD32_WORD("epr-23571.ic35", 0x3000000, 0x0400000, CRC(5a75fa92) SHA1(b5e0c8c995ecc954b74d5eb36f3ae2a732a5986b))
	ROM_LOAD32_WORD("epr-23572.ic36", 0x3000002, 0x0400000, CRC(46054067) SHA1(449800bdc2c40c76aed9bc5e7e8831d8f03ef286))
	/* ROM board using 128M TSOP48 mask ROMs */
	ROM_REGION32_LE(0x10000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-23549.ic37", 0x0000000, 0x1000000, CRC(ed764200) SHA1(ad840a40347345f72a443f284b1bb0ae2b37f7ac))
	ROM_LOAD32_WORD("mpr-23553.ic38", 0x0000002, 0x1000000, CRC(5e70ae78) SHA1(2ae6bdb5aa1434bb60b2b9bca7af12d6476cd35f))
	ROM_LOAD32_WORD("mpr-23550.ic41", 0x2000000, 0x1000000, CRC(841b4d3b) SHA1(d442078b6b4926e6e32b911d88a4408d20a8f0df))
	ROM_LOAD32_WORD("mpr-23554.ic42", 0x2000002, 0x1000000, CRC(5cce99de) SHA1(c39330e4bcfb4cec8b0b59ab184fad5093188765))
	ROM_LOAD32_WORD("mpr-23551.ic45", 0x4000000, 0x1000000, CRC(71f61d04) SHA1(6f24f82ddc5aaf9bbb41b8baddbcb855f1d37a16))
	ROM_LOAD32_WORD("mpr-23555.ic46", 0x4000002, 0x1000000, CRC(582e5453) SHA1(cf9fb8b52a169446b98630d67cdce745de917edc))
	ROM_LOAD32_WORD("mpr-23552.ic49", 0x6000000, 0x1000000, CRC(32487181) SHA1(a885747428c280f77dd861bf802d953da133ef59))
	ROM_LOAD32_WORD("mpr-23556.ic50", 0x6000002, 0x1000000, CRC(45002955) SHA1(85a27c86692ca79fc4e51a64af63a5e970b86cfa))
	ROM_LOAD32_WORD("mpr-23557.ic53", 0x8000000, 0x1000000, CRC(c20dff1b) SHA1(d90d3d85f4fddf39c109502c8f9e9f25a7fc43d1))
	ROM_LOAD32_WORD("mpr-23561.ic54", 0x8000002, 0x1000000, CRC(01237844) SHA1(7a8c6bfdea1d4db5e9f6850fdf1a03d703df3958))
	ROM_LOAD32_WORD("mpr-23558.ic57", 0xa000000, 0x1000000, CRC(e93cc8d7) SHA1(05fc23b8382daaca7ccd1ca80e7c5e93cbf2b6b1))
	ROM_LOAD32_WORD("mpr-23562.ic58", 0xa000002, 0x1000000, CRC(85e0816c) SHA1(28106404d1eef4c85dd425d3535a53c5d71e47a0))
	ROM_LOAD32_WORD("mpr-23559.ic61", 0xc000000, 0x1000000, CRC(1a7f2ba0) SHA1(e2a20138f21297f5313f5368ef9992da8fa23937))
	ROM_LOAD32_WORD("mpr-23563.ic62", 0xc000002, 0x1000000, CRC(e3dc328b) SHA1(d04ccc4025442c98b96f84c1b300671f3687ec6c))
	ROM_LOAD32_WORD("mpr-23560.ic65", 0xe000000, 0x1000000, CRC(24bb7072) SHA1(dad5135c89d292e4a1f96bd0ad28be6a17154be0))
	ROM_LOAD32_WORD("mpr-23564.ic66", 0xe000002, 0x1000000, CRC(255724b6) SHA1(1b382fad165831de3f2e39352c031146759dfc69))
	/* 834-14144   2001     317-0297-COM   Hikaru */
ROM_END

ROM_START(swracer)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x2000000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-23174.ic29", 0x0000000, 0x0400000, CRC(eae62b46) SHA1(f1458072b002d64bbb7c43c582e3191e8031e19a))
	ROM_LOAD32_WORD("epr-23175.ic30", 0x0000002, 0x0400000, CRC(b92da060) SHA1(dd9ecbd0977aef7629441ff45f4ad807b2408603))
	ROM_LOAD32_WORD("epr-23176.ic31", 0x1000000, 0x0400000, CRC(2f2824a7) SHA1(a375719e3cababab5b33d00d8696c7cd62c5af30))
	ROM_LOAD32_WORD("epr-23177.ic32", 0x1000002, 0x0400000, CRC(7a5e3f0f) SHA1(e8ca00cfaaa9be4f9d269e4d8f6bcbbd7de8f6d6))
	/* ic33 unpopulated */
	/* ic34 unpopulated */
	/* ic35 unpopulated */
	/* ic36 unpopulated */

	/* ROM board using 64M SOP44 mask ROM */
	ROM_REGION32_LE(0x10000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-23086.ic37", 0x0000000, 0x0800000, CRC(ef6f20f1) SHA1(11fb66bf71223b4c6650d3adaea21e8709b8d67b))
	ROM_LOAD32_WORD("mpr-23087.ic38", 0x0000002, 0x0800000, CRC(54389822) SHA1(6357f0aa77ef0a5a08a751e085fa026d26ba47d1))
	ROM_LOAD32_WORD("mpr-23088.ic39", 0x1000000, 0x0800000, CRC(9f1a382e) SHA1(b846c3a091d04e49cc1e731237c9326ccac39a64))
	ROM_LOAD32_WORD("mpr-23089.ic40", 0x1000002, 0x0800000, CRC(6aae64fc) SHA1(392b6fba25d20bb41fd72be3a3a9ce95b2374065))
	ROM_LOAD32_WORD("mpr-23090.ic41", 0x2000000, 0x0800000, CRC(ba857872) SHA1(c07ff7955d3d07f2a60d9761b4bd692c0a9c9353))
	ROM_LOAD32_WORD("mpr-23091.ic42", 0x2000002, 0x0800000, CRC(66a73e27) SHA1(c4e7d190a80499225a78b7f788c2abc7ec4ebdca))
	ROM_LOAD32_WORD("mpr-23092.ic43", 0x3000000, 0x0800000, CRC(4f20a0f5) SHA1(0580feba6a6dd01a21d09ec2503ccf77030f8d2a))
	ROM_LOAD32_WORD("mpr-23093.ic44", 0x3000002, 0x0800000, CRC(e74d7d64) SHA1(c28e44319bf08aedd9aed625a12834ec76f1e5e0))
	ROM_LOAD32_WORD("mpr-23094.ic45", 0x4000000, 0x0800000, CRC(90f04c14) SHA1(b55846ea1edd920fd527e3257b13fea8df1f713f))
	ROM_LOAD32_WORD("mpr-23095.ic46", 0x4000002, 0x0800000, CRC(cc67cb5b) SHA1(85e99ec22d1c65139685a94f1ba0c52a0eb33a2e))
	ROM_LOAD32_WORD("mpr-23096.ic47", 0x5000000, 0x0800000, CRC(799ab79e) SHA1(c0ac85ad7f4cf46ff162f1ec2e85a3f22817de5e))
	ROM_LOAD32_WORD("mpr-23097.ic48", 0x5000002, 0x0800000, CRC(f68439de) SHA1(475d0f22e78e3c86431b742e37cbfd764ca8acee))
	ROM_LOAD32_WORD("mpr-23098.ic49", 0x6000000, 0x0800000, CRC(a1e2009c) SHA1(c6a600d47fd2a96d28c637631862150e6f303c3d))
	ROM_LOAD32_WORD("mpr-23099.ic50", 0x6000002, 0x0800000, CRC(ce36f642) SHA1(6cb2e69095efc7969255ebc637e2597c56442751))
	ROM_LOAD32_WORD("mpr-23100.ic51", 0x7000000, 0x0800000, CRC(0f966653) SHA1(1544af662188ea734e0a2e559e05e5f782fb292d))
	ROM_LOAD32_WORD("mpr-23101.ic52", 0x7000002, 0x0800000, CRC(2640fbaa) SHA1(59e9bd143734c71968beb9953122680d3350e69c))
	ROM_LOAD32_WORD("mpr-23102.ic53s", 0x8000000, 0x0800000, CRC(080c5bcb) SHA1(0cf54348420ae9866edd64422cb82464990f1f2f))
	ROM_LOAD32_WORD("mpr-23103.ic54s", 0x8000002, 0x0800000, CRC(19c7758f) SHA1(fed7f45dd91e1cb6bba7d8e80ed17dca27d92e43))
	ROM_LOAD32_WORD("mpr-23104.ic55s", 0x9000000, 0x0800000, CRC(4ca74216) SHA1(0e65971359ba0e2b4fc032a26d1c10d8efadc205))
	ROM_LOAD32_WORD("mpr-23105.ic56s", 0x9000002, 0x0800000, CRC(e2dd35ba) SHA1(2213e3195a49532a177086de8134ce8b753fc7ce))
	ROM_LOAD32_WORD("mpr-23106.ic57s", 0xa000000, 0x0800000, CRC(dd325515) SHA1(8144e1a87f7d72a18791d1d452123a91cfb354dd))
	ROM_LOAD32_WORD("mpr-23107.ic58s", 0xa000002, 0x0800000, CRC(a527a22a) SHA1(54c105b21797c9b0a2a6b2c7091de726c49a55e8))
	ROM_LOAD32_WORD("mpr-23108.ic59s", 0xb000000, 0x0800000, CRC(47817d9a) SHA1(d2c6f1b2e800448eaf694d550733bba2280b6746))
	ROM_LOAD32_WORD("mpr-23109.ic60s", 0xb000002, 0x0800000, CRC(8c61dec4) SHA1(25a1a5b236b3aed013fc94bd9695906ae5d7f305))
	ROM_LOAD32_WORD("mpr-23110.ic61s", 0xc000000, 0x0800000, CRC(4ddae9f1) SHA1(d1c5e3f18932af806f166779cf14909ab17d052c))
	ROM_LOAD32_WORD("mpr-23111.ic62s", 0xc000002, 0x0800000, CRC(c404cb1c) SHA1(e14855ec8a5a5ba243a2339c571928fdcc187157))
	ROM_LOAD32_WORD("mpr-23112.ic63s", 0xd000000, 0x0800000, CRC(d001fe59) SHA1(ab395d2933b5d691259221168dfaa063cf9a4d1c))
	ROM_LOAD32_WORD("mpr-23113.ic64s", 0xd000002, 0x0800000, CRC(f241cfd5) SHA1(5b85e8b50559becff7a76565c95487825bbd9351))
	ROM_LOAD32_WORD("mpr-23114.ic65s", 0xe000000, 0x0800000, CRC(80049d7c) SHA1(56aab53e9317b1b5d10bd2af78fd83e7422d8939))
	ROM_LOAD32_WORD("mpr-23115.ic66s", 0xe000002, 0x0800000, CRC(4fc540fe) SHA1(df580421d856566e067c2b319c8ac4671629682f))
	ROM_LOAD32_WORD("mpr-23116.ic67s", 0xf000000, 0x0800000, CRC(9f567fce) SHA1(c35bcf968f139557e50ceafa9c6bad4deb87154f))
	ROM_LOAD32_WORD("mpr-23117.ic68s", 0xf000002, 0x0800000, CRC(9d4d3529) SHA1(66008445629681ebf2f26b3f181d8524a8576d2f))
	/* 834-14002   2001     317-0277-COM   Hikaru */
ROM_END

ROM_START(braveff)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x4000000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-21994.ic29", 0x0000000, 0x200000, CRC(31b0a754) SHA1(b49c998a15fbc790b780ed6665a56681d4edd369))
	ROM_LOAD32_WORD("epr-21995.ic30", 0x0000002, 0x200000, CRC(bcccb56b) SHA1(6e7a69934e5b47495ae8e90c57759573bc519d24))
	ROM_LOAD32_WORD("epr-21996.ic31", 0x1000000, 0x200000, CRC(a8f88e17) SHA1(dbbd2a73335c740bcf2ff9680c575841af29b340))
	ROM_LOAD32_WORD("epr-21997.ic32", 0x1000002, 0x200000, CRC(36641a7f) SHA1(37931bde1ddebef61fa6d8caca3cb67328fd0b90))
	ROM_LOAD32_WORD("epr-21998.ic33", 0x2000000, 0x200000, CRC(bd1df696) SHA1(fd937894763fab5cb50f33c40f8047e0d3adc93b))
	ROM_LOAD32_WORD("epr-21999.ic34", 0x2000002, 0x200000, CRC(9425eee0) SHA1(0f6a23163022bbd7ec54dd638094f3e317a87919))
	/* ic35 unpopulated */
	/* ic36 unpopulated */

	/* ROM board using 64M SOP44 mask ROM */
	ROM_REGION32_LE(0x10000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-22000.ic37", 0x0000000, 0x800000, CRC(53d641d6) SHA1(f47d7c77d0e36c4ec3b7171fd7a017f9f58ca5a0))
	ROM_LOAD32_WORD("mpr-22001.ic38", 0x0000002, 0x800000, CRC(234bc48f) SHA1(177c46884de0ba4bac1f9b778f99c905410a9345))
	ROM_LOAD32_WORD("mpr-22002.ic39", 0x1000000, 0x800000, CRC(d8f3aa9e) SHA1(f73208034fdd51fed086e912cb8580d2270122b6))
	ROM_LOAD32_WORD("mpr-22003.ic40", 0x1000002, 0x800000, CRC(2560fe98) SHA1(9bb5ffb6212ec6aa3f92e437eb424141f3b15e43))
	ROM_LOAD32_WORD("mpr-22004.ic41", 0x2000000, 0x800000, CRC(4e24d71d) SHA1(503344dd8cdd8e65ec7c801b0efae83b3f1f9ae2))
	ROM_LOAD32_WORD("mpr-22005.ic42", 0x2000002, 0x800000, CRC(2b96c97f) SHA1(707070c85f4b044236694daa13970c241b242d4d))
	ROM_LOAD32_WORD("mpr-22006.ic43", 0x3000000, 0x800000, CRC(f793a3ba) SHA1(80acd1d4f71cafd7328ff9b9ce30e5169b8f4f8c))
	ROM_LOAD32_WORD("mpr-22007.ic44", 0x3000002, 0x800000, CRC(62616e31) SHA1(dbe0d4b8fc085ed97884c105fd527af5cd8fbe79))
	ROM_LOAD32_WORD("mpr-22008.ic45", 0x4000000, 0x800000, CRC(e6905de8) SHA1(6bb4e43b1394788add15f0b78ccd5ab14f86516c))
	ROM_LOAD32_WORD("mpr-22009.ic46", 0x4000002, 0x800000, CRC(c37dfa5c) SHA1(5a3a5f2eb5a13831e36ca215147ec3c9740c50fc))
	ROM_LOAD32_WORD("mpr-22010.ic47", 0x5000000, 0x800000, CRC(b570b46c) SHA1(6e512fd1a2c8835f6aee307865b42d57ddf90ef5))
	ROM_LOAD32_WORD("mpr-22011.ic48", 0x5000002, 0x800000, CRC(d1f5fb58) SHA1(08a1282e00bda52d8d938225c65f67d22abfea05))
	ROM_LOAD32_WORD("mpr-22012.ic49", 0x6000000, 0x800000, CRC(3ab79029) SHA1(d4708446ba700d5f7c89827c80177ad2d1c0b222))
	ROM_LOAD32_WORD("mpr-22013.ic50", 0x6000002, 0x800000, CRC(42d8d00b) SHA1(ddce3c95258d8cf51792f2115f89ca658ffe97b6))
	ROM_LOAD32_WORD("mpr-22014.ic51", 0x7000000, 0x800000, CRC(0f49c00f) SHA1(877c654268edc9526ae3e21e21e3ecca706f300b))
	ROM_LOAD32_WORD("mpr-22015.ic52", 0x7000002, 0x800000, CRC(d3696e61) SHA1(247161c99c7061b8f391543af1812764a82399cb))
	ROM_LOAD32_WORD("mpr-22016.ic53s", 0x8000000, 0x800000, CRC(c1015e00) SHA1(f2ce2009d4f4f0f3cbfcce7a36fab2c54e738b07))
	ROM_LOAD32_WORD("mpr-22017.ic54s", 0x8000002, 0x800000, CRC(222a7cb0) SHA1(9f98ae3f13f85fae4596b671ea508b07c2116ab6))
	ROM_LOAD32_WORD("mpr-22018.ic55s", 0x9000000, 0x800000, CRC(f160e115) SHA1(ecf7f9f58fce6bff220568972ba7763537c9d7d7))
	ROM_LOAD32_WORD("mpr-22019.ic56s", 0x9000002, 0x800000, CRC(468b2f10) SHA1(f3fc0af7d4dd3f30ba84e684f3d9c217730564bb))
	ROM_LOAD32_WORD("mpr-22020.ic57s", 0xa000000, 0x800000, CRC(0c018d8a) SHA1(0447d7ad64061cca4c1231733e660ba51de5a216))
	ROM_LOAD32_WORD("mpr-22021.ic58s", 0xa000002, 0x800000, CRC(43b08604) SHA1(681142d8b95b2f9664d70b23262a64938774d4e3))
	ROM_LOAD32_WORD("mpr-22022.ic59s", 0xb000000, 0x800000, CRC(abd3d888) SHA1(9654c3a38feab46b4983a602831fb29cccdd0526))
	ROM_LOAD32_WORD("mpr-22023.ic60s", 0xb000002, 0x800000, CRC(07f00869) SHA1(92282d09d72d3e65a91128e06bb0d4426bb90be5))
ROM_END

ROM_START(sgnascar)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x0800000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-23485a.ic35", 0x000000, 0x400000, CRC(1072f531) SHA1(ca07a8bfb7247e4aec57e18cb091d24dcef666c1))
	ROM_LOAD32_WORD("epr-23486a.ic36", 0x000002, 0x400000, CRC(02d4aab6) SHA1(b1b0e07dc71dc124177e27dfd8b459444e8ae4d3))
	/* ROM board using 128M TSOP48 mask ROMs */
	ROM_REGION32_LE(0x10000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-23469.ic19", 0x0000000, 0x1000000, CRC(89cbad8d) SHA1(e4f103b96a3a842a90182172ddcf3bc5dfe6cca8))
	ROM_LOAD32_WORD("mpr-23473.ic20", 0x0000002, 0x1000000, CRC(977b87d6) SHA1(079eeebc6f9c60d0a016a46386bbe846d8a354da))
	ROM_LOAD32_WORD("mpr-23470.ic21", 0x2000000, 0x1000000, CRC(faf4940f) SHA1(72fee9ea5b78da260ed99ebe80ca6300f62cdbd7))
	ROM_LOAD32_WORD("mpr-23474.ic22", 0x2000002, 0x1000000, CRC(faf69ac5) SHA1(875c748151bf0e9cd73d86384665414b2f7b6f5a))
	ROM_LOAD32_WORD("mpr-23471.ic23", 0x4000000, 0x1000000, CRC(a3aad8ac) SHA1(afc8f3d1546e50afab4f540d59c87fe27cfb2cdd))
	ROM_LOAD32_WORD("mpr-23475.ic24", 0x4000002, 0x1000000, CRC(5f51597c) SHA1(02c0a5d463714082b7ebb2bec4d0f88aff186f82))
	ROM_LOAD32_WORD("mpr-23472.ic25", 0x6000000, 0x1000000, CRC(2495f678) SHA1(94b3160aabaea0596855c38ab1b63b16b20f2bae))
	ROM_LOAD32_WORD("mpr-23476.ic26", 0x6000002, 0x1000000, CRC(927cf31c) SHA1(7cab22a4113d92080a52e1d235bf075ce95f985f))
	ROM_LOAD32_WORD("mpr-23477.ic27", 0x8000000, 0x1000000, CRC(b4b7c477) SHA1(bcbfe081d509f0b87c6685b9b6617ae146987fe7))
	ROM_LOAD32_WORD("mpr-23481.ic28", 0x8000002, 0x1000000, CRC(27b8eb7d) SHA1(087b1ed13a3e2a0dbda82c454243214784429d24))
	ROM_LOAD32_WORD("mpr-23478.ic29", 0xa000000, 0x1000000, CRC(1fac431c) SHA1(2e3903c8cfd55d414555a1d23ba3a97c335991b3))
	ROM_LOAD32_WORD("mpr-23482.ic30", 0xa000002, 0x1000000, CRC(2e9a0420) SHA1(376d5f0b8274d741a702dc08da50ea5679991740))
	ROM_LOAD32_WORD("mpr-23479.ic31", 0xc000000, 0x1000000, CRC(9704e393) SHA1(0cb1403f4a268def3ce88db42e55d89ca913e2a0))
	ROM_LOAD32_WORD("mpr-23483.ic32", 0xc000002, 0x1000000, CRC(c37adebe) SHA1(e84f6d2cc364c743f7f3b73d8c8d0271952bb093))
	ROM_LOAD32_WORD("mpr-23480.ic33", 0xe000000, 0x1000000, CRC(f517b8b3) SHA1(c04740adb612473c4c9f8186e7e93d2f73d1bb1a))
	ROM_LOAD32_WORD("mpr-23484.ic34", 0xe000002, 0x1000000, CRC(2ebe1aa1) SHA1(16b39f7422da1a334dde27169c2949e1d95bddb3))
	/* 834-14125 317-0283-COM Actel A54SX32 */
	/* ID 0x4252 */
ROM_END

ROM_START(sgnascaro)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x0800000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-23485.ic35", 0x000000, 0x400000, CRC(13b44fbf) SHA1(73416fa7b671ec5c96f0b084a427ff701bf6c399))
	ROM_LOAD32_WORD("epr-23486.ic36", 0x000002, 0x400000, CRC(ac3acd19) SHA1(1ec96be0bfceb2f1f808d78b07425d32056fbde0))
	/* ROM board using 128M TSOP48 mask ROMs */
	ROM_REGION32_LE(0x10000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-23469.ic19", 0x0000000, 0x1000000, CRC(89cbad8d) SHA1(e4f103b96a3a842a90182172ddcf3bc5dfe6cca8))
	ROM_LOAD32_WORD("mpr-23473.ic20", 0x0000002, 0x1000000, CRC(977b87d6) SHA1(079eeebc6f9c60d0a016a46386bbe846d8a354da))
	ROM_LOAD32_WORD("mpr-23470.ic21", 0x2000000, 0x1000000, CRC(faf4940f) SHA1(72fee9ea5b78da260ed99ebe80ca6300f62cdbd7))
	ROM_LOAD32_WORD("mpr-23474.ic22", 0x2000002, 0x1000000, CRC(faf69ac5) SHA1(875c748151bf0e9cd73d86384665414b2f7b6f5a))
	ROM_LOAD32_WORD("mpr-23471.ic23", 0x4000000, 0x1000000, CRC(a3aad8ac) SHA1(afc8f3d1546e50afab4f540d59c87fe27cfb2cdd))
	ROM_LOAD32_WORD("mpr-23475.ic24", 0x4000002, 0x1000000, CRC(5f51597c) SHA1(02c0a5d463714082b7ebb2bec4d0f88aff186f82))
	ROM_LOAD32_WORD("mpr-23472.ic25", 0x6000000, 0x1000000, CRC(2495f678) SHA1(94b3160aabaea0596855c38ab1b63b16b20f2bae))
	ROM_LOAD32_WORD("mpr-23476.ic26", 0x6000002, 0x1000000, CRC(927cf31c) SHA1(7cab22a4113d92080a52e1d235bf075ce95f985f))
	ROM_LOAD32_WORD("mpr-23477.ic27", 0x8000000, 0x1000000, CRC(b4b7c477) SHA1(bcbfe081d509f0b87c6685b9b6617ae146987fe7))
	ROM_LOAD32_WORD("mpr-23481.ic28", 0x8000002, 0x1000000, CRC(27b8eb7d) SHA1(087b1ed13a3e2a0dbda82c454243214784429d24))
	ROM_LOAD32_WORD("mpr-23478.ic29", 0xa000000, 0x1000000, CRC(1fac431c) SHA1(2e3903c8cfd55d414555a1d23ba3a97c335991b3))
	ROM_LOAD32_WORD("mpr-23482.ic30", 0xa000002, 0x1000000, CRC(2e9a0420) SHA1(376d5f0b8274d741a702dc08da50ea5679991740))
	ROM_LOAD32_WORD("mpr-23479.ic31", 0xc000000, 0x1000000, CRC(9704e393) SHA1(0cb1403f4a268def3ce88db42e55d89ca913e2a0))
	ROM_LOAD32_WORD("mpr-23483.ic32", 0xc000002, 0x1000000, CRC(c37adebe) SHA1(e84f6d2cc364c743f7f3b73d8c8d0271952bb093))
	ROM_LOAD32_WORD("mpr-23480.ic33", 0xe000000, 0x1000000, CRC(f517b8b3) SHA1(c04740adb612473c4c9f8186e7e93d2f73d1bb1a))
	ROM_LOAD32_WORD("mpr-23484.ic34", 0xe000002, 0x1000000, CRC(2ebe1aa1) SHA1(16b39f7422da1a334dde27169c2949e1d95bddb3))
	/* 834-14125 317-0283-COM Actel A54SX32 */
	/* ID 0x4252 */
ROM_END

/* known to exists */
/* factory release v7.5: Rev C ic29/30 and no rev ic31/32 */
/* v7.6 update: Rev D ic29/30 and ??? ic31/32 */

/* ROM board: 834-14247, main board: 833-14246-01 VOF */
ROM_START(von4)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x2000000, REGION_USER1, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("epr-23766e.ic29", 0x0000000, 0x0400000, CRC(188e93bc) SHA1(87488bb15e0ecc7d9d38ca151c2579bf4ca6bf4b))
	ROM_LOAD32_WORD("epr-23767e.ic30", 0x0000002, 0x0400000, CRC(d39e7ff1) SHA1(1081d607a955e28abe5d2e1185bad85cc5cf09dd))
	ROM_LOAD32_WORD("epr-23768a.ic31", 0x1000000, 0x0400000, CRC(2e1b3812) SHA1(6217763295a9ee0268033074639a9cd9bd0d0eaa))
	ROM_LOAD32_WORD("epr-23769a.ic32", 0x1000002, 0x0400000, CRC(34e95687) SHA1(ba7749165e177c2aa4cfc8f6b4221e6f3e84a9de))
	/* ROM board using 128M TSOP48 mask ROMs */
	ROM_REGION32_LE(0x10000000, REGION_USER2, ROMREGION_ERASE00)
	ROM_LOAD32_WORD("mpr-23750.ic37", 0x0000000, 0x1000000, CRC(2e40b246) SHA1(3393626787c5481d69cb4973662b28df49f96e25))
	ROM_LOAD32_WORD("mpr-23751.ic38", 0x0000002, 0x1000000, CRC(f345e8b3) SHA1(b5992a12586caef5db9ac3e4cbcf3a5eb0fcee7e))
	ROM_LOAD32_WORD("mpr-23752.ic41", 0x2000000, 0x1000000, CRC(2b8c33e1) SHA1(5616b28edf6ced64468b160dbf29bc6ea21b7e5d))
	ROM_LOAD32_WORD("mpr-23753.ic42", 0x2000002, 0x1000000, CRC(9e928f82) SHA1(05f667d61bbc6c06c2a44073c7c46e67cd361f5c))
	ROM_LOAD32_WORD("mpr-23754.ic45", 0x4000000, 0x1000000, CRC(a7129d77) SHA1(50a6386a67097e8b9227f057b2e14097f96f548c))
	ROM_LOAD32_WORD("mpr-23755.ic46", 0x4000002, 0x1000000, CRC(fbfc0470) SHA1(7293b95f19a10cb008763f10b8901c1d4a9454bf))
	ROM_LOAD32_WORD("mpr-23756.ic49", 0x6000000, 0x1000000, CRC(c5e9abb1) SHA1(385f966ec1d17fa5fb2cb5c68aa22e38db279008))
	ROM_LOAD32_WORD("mpr-23757.ic50", 0x6000002, 0x1000000, CRC(c8f1316e) SHA1(4d5eed238d4ac242e05d8beac4fd8391ccfbae17))
	ROM_LOAD32_WORD("mpr-23758.ic53", 0x8000000, 0x1000000, CRC(054e408a) SHA1(da394e8a58e4676dc2b8869a0a48964f80455323))
	ROM_LOAD32_WORD("mpr-23759.ic54", 0x8000002, 0x1000000, CRC(e49c6ed7) SHA1(8435ff9f7aee9a6f64f036587b6c5787e911c0ea))
	ROM_LOAD32_WORD("mpr-23760.ic57", 0xa000000, 0x1000000, CRC(261c24d0) SHA1(5d49273e48c6e65888cd883441d56234c1cdbe55))
	ROM_LOAD32_WORD("mpr-23761.ic58", 0xa000002, 0x1000000, CRC(be3681fa) SHA1(9ae095b09de8f249f9104089788a91c15ea59a4e))
	ROM_LOAD32_WORD("mpr-23762.ic61", 0xc000000, 0x1000000, CRC(d3aa6caf) SHA1(275adfe5a18bfd53b7e3a108f8cd2728ece9b32d))
	ROM_LOAD32_WORD("mpr-23763.ic62", 0xc000002, 0x1000000, CRC(648aecb0) SHA1(09e3e6cb83599b7b3918d7016f77b304dc07106e))
	ROM_LOAD32_WORD("mpr-23764.ic65", 0xe000000, 0x1000000, CRC(0aa472aa) SHA1(e56b62a80703a6b742f5dd4d85bb8d004e80e30a))
	ROM_LOAD32_WORD("mpr-23765.ic66", 0xe000002, 0x1000000, CRC(d904250f) SHA1(d428484c11862c9829e4fe700fe806d64fae5845))
ROM_END

/* HIKARU CHECK ROM BD, 837-13766 */
/* Development ROM board type, looks same as Type 2/837-13403/171-7640B but have ZIF sockets instead of Mask ROMs and socketed 315-5881 chip. */
ROM_START(hikcheck)
	HIKARU_BIOS
	HIKARU_EEPROM

	ROM_REGION32_LE(0x2000000, REGION_USER1, ROMREGION_ERASE00)
	/* Flash ROM module, label: */
	/* SEGA HIKARU */
	/* Manufacturer Test Use Program (Japanese) */
	/* 2000/5/19 IC 29 3199 */
	ROM_LOAD32_WORD("romc0.ic29", 0x0000000, 0x0400000, CRC(cb2b5b6c) SHA1(390807bc3a2c4832577abaf470eaa85168d68e51))
	/* Flash ROM module, label: */
	/* SEGA HIKARU */
	/* Manufacturer Test Use Program (Japanese) */
	/* 2000/5/19 IC 30 C750 */
	ROM_LOAD32_WORD("romc1.ic30", 0x0000002, 0x0400000, CRC(891c6b2b) SHA1(7cb2e40525dfb7c421c45fdd20f27f4e84ab0977))
	/* ic31 unpopulated */
	/* ic32 unpopulated */
	/* ic33 unpopulated */
	/* ic34 unpopulated */
	/* ic35 socket connected to "RTC BD HIKARU ROM IC35" PCB with M48T35Y Timekeeper */
	ROM_LOAD32_WORD("m48t35y.ic35", 0x1800000, 0x0008000, CRC(1c25150c) SHA1(5ca4fee1515ade91677fe2c8ad7a4d5bc70a9958))
	/* ic36 unpopulated */

	/* SOP44 sockets, no ROMs populated */

	/* 315-5881 populated, have no 317-xxxx stamp, key is unknown. */
ROM_END

GAMEB(1998, mie, 0, hikaru, hikaru, hikaru, hikaru, ROT0, "Sega", "Sega 315-6146 MIE", NOT_A_DRIVER | GAME_IS_DEVICE)
GAMEB(2000, hikaru, mie, hikaru, hikaru, hikaru, hikaru, ROT0, "Sega", "Hikaru BIOS", NOT_A_DRIVER | GAME_IS_BIOS)
GAMEB(1999, braveff, hikaru, hikaru, hikaru, braveff, braveff, ROT0, "Sega", "Brave Firefighters", GAME_SUPPORTS_SAVE)
GAMEB(2000, airtrix, hikaru, hikaru, hikaru, airtrix, airtrix, ROT0, "Sega / Hitmaker", "Air Trix (Rev A)", GAME_SUPPORTS_SAVE)
GAMEB(2000, airtrixo, airtrix, hikaru, hikaru, airtrix, airtrix, ROT0, "Sega / Hitmaker", "Air Trix (original)", GAME_SUPPORTS_SAVE)
GAMEB(2000, hikcheck, hikaru, hikaru, hikaru, hikaru, hikcheck, ROT0, "Sega", "Hikaru Check ROM Board", GAME_SUPPORTS_SAVE)
GAMEB(2000, sgnascar, hikaru, hikaru, hikaru, sgnascar, sgnascar, ROT0, "Sega / Electronic Arts", "NASCAR Arcade (Rev A)", GAME_SUPPORTS_SAVE)
GAMEB(2000, sgnascaro, sgnascar, hikaru, hikaru, sgnascar, sgnascar, ROT0, "Sega / Electronic Arts", "NASCAR Arcade (original)", GAME_SUPPORTS_SAVE)
GAMEB(2000, pharrier, hikaru, hikaru, hikaru, pharrier, pharrier, ROT0, "Sega / Amusement Vision", "Planet Harriers (Rev A)", GAME_SUPPORTS_SAVE)
GAMEB(2000, swracer, hikaru, hikaru, hikaru, swracer, swracer, ROT0, "Sega / Lucas Arts", "Star Wars: Racer Arcade", GAME_SUPPORTS_SAVE)
GAMEB(2001, von4, hikaru, hikaru, hikaru, von4, von4, ROT0, "Sega / Hitmaker", "Cyber Troopers Virtual-On 4: Force (Rev E)", GAME_SUPPORTS_SAVE) /* game version may be switched to 7.5, 7.6 or 7.7 via password in game test mode */

