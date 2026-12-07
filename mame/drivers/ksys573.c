// license:BSD-3-Clause
// copyright-holders:R. Belmont, smf
/*
 *   Konami System 573
 *   Driver by R. Belmont & smf
 *
 *   NOTE: The first time you run each game, it will go through a special initialization
 *   procedure.  This can be quite lengthy (in the case of Dark Horse Legend).  Let it
 *   complete all the way before exiting MAME and you will not have to do it again!
 *
 *   NOTE 2: The first time you run Konami 80's Gallery, it will dump you on a clock
 *   setting screen.  Press DOWN to select "SAVE AND EXIT" then press player 1 START
 *   to continue.
 *
 *   Note 4: Some games require you to press f2 to skip the rtc cleared note.
 *
 *   System 573 Hardware Overview
 *   Konami, 1998-2001
 *
 *   This system uses Konami PSX-based hardware with an ATAPI CDROM drive.
 *   GunMania (and probably GunMania Zone Plus) has no CDROM drive.
 *   There is a slot for a security cart (cart is installed in CN14) and also a PCMCIA card slot.
 *   The main board and CDROM drive are housed in a black metal box. GunMania doesn't have that box.
 *   The games can be swapped by exchanging the CDROM disc and the security cart, whereby the main-board
 *   FlashROMs are re-programmed after a small wait. On subsequent power-ups, there is a check to test if the
 *   contents of the FlashROMs matches the CDROM, then the game boots up immediately.
 *
 *   PCMCIA card slot is used by Dance Dance Revolution (2ndMIX link ver. and later),
 *   GUITARFREAKS (2ndMIX link ver. and later), drummania (7thMIX and later), and GunMania.
 *   DDR and GF: 32M flash card is used to store edit data (players can edit data by PlayStation
 *   console, and send data to arcade machine via PS memory card).
 *   DM and GF: network PCB unit (for e-AMUSEMENT) is connected via PCMCIA slot.
 *   GM: unknown (program data is stored in flash card?)
 *
 *   The games that run on this system include...
 *
 *   Game                                                Year       Hardware Code     CD Code
 * P Anime Champ                                         2000.12    GCA07 JA          (no CD)
 * P Bass Angler                                         1998.03    GE765 JA          765 JA A02
 * P Bass Angler 2                                       1998.07    GC865 JA          865 JA A02
 * K Dance Dance Revolution Karaoke MIX (DAM-DDR)        1999.11    GQ921 JB          921 JB B02
 * K Dance Dance Revolution Karaoke MIX (DAM-DDR) 2nd    2000.07    GQ947 JA          947 JA A02
 * A Dance Dance Revolution                              1998.09    GC845 JA          845 JA(missing)/UA A01 / 845 JA A02
 * A Dance Dance Revolution Internet Ranking ver.        1998.11    GC845 JB          845 JB A01 / 845 JA/UA A02
 * A Dance Dance Revolution 2ndMIX                       1999.01    GC895 JA          895 JA A02
 * A Dance Dance Revolution 2ndMIX LINK version          1999.04    GE885 JA          885 JA A02
 * A DDR 2ndMIX with bmIIDX CLUB ver.                    1999.05    GN896 JA          896 JA A01
 * A DDR 2ndMIX AND bmIIDX substream CLUB ver. 2         1999.05    GE984 JA          984 JA A01
 * D Dance Dance Revolution Solo BASS MIX                1999.08    GQ894 JA          894 JA A02
 * D Dance Dance Revolution 3rdMIX                       1999.10    GN887 AA/JA/KA    887 AA/JA/KA A02
 * D Dance Dance Revolution Solo 2000                    1999.12    GC905 AA/JA       905 AA/JA A02
 * D Dance Dance Revolution 3rdMIX PLUS                  2000.06    GCA22 JA          A22 JA A02
 * D Dance Dance Revolution 4thMIX                       2000.08    GCA33 JA          A33 JA A02
 * D Dance Dance Revolution 4thMIX PLUS                  2000.12    GCA34 JA          A34 JA A02
 * D Dance Dance Revolution 5thMIX                       2001.03    GCA27 JA          A27 JA A02
 * D DDRMAX Dance Dance Revolution 6thMIX                2001.10    GCB19 JA          B19 JA A02
 * D DDRMAX2 Dance Dance Revolution 7thMIX               2002.03    GCB20 JA          B20 JA A02
 * D Dance Dance Revolution EXTREME                      2002.12    GCC36 JA          C36 JA A02
 * D Dance Maniax                                        2000.06    GE874 JA          874 JA A(needs redump)
 * D Dance Maniax 2ndMIX                                 2000.12    GCA39 JA          A39 JA A02
 * D Dance Maniax 2ndMIX APPEND J PARADISE               2001.04
 * A Dancing Stage                                       1999.08    GN845 EA          845 EA(needs redump)
 * D Dancing Stage Euro Mix                              2000       GE936 EA          936 EA A(needs redump)
 * D Dancing Stage Euro Mix 2                            2000       G*C23 EA          C23 EA A02
 * D Dancing Stage featuring Disney's Rave               2000.11    GCA37 JA          A37 JA A02
 * D Dancing Stage featuring DREAMS COME TRUE            1999.12    GC910 JA          910 JA/JC A02
 * A Dancing Stage featuring TRUE KiSS DESTiNATiON       1999.07    G*884 JA          884 JA A02
 * P Dark Horse Legend                                   1998.03    GX706 JA          706 JA A02
 * A drummania                                           1999.07    GQ881 JA          881 JA D01 / 881 JA A02
 * D drummania 2ndMIX                                    2000.03    GE912 JA          912 JA B02
 * D drummania 3rdMIX                                    2000.09    GCA23 JA          A23 JA A02
 * D drummania 4thMIX                                    2001.03    GEA25 JA          A25 JA A02
 * D drummania 5thMIX                                    2001.09    GCB05 JA          B05 JA A02
 * D drummania 6thMIX                                    2002.02    GCB16 JA          B16 JA A02
 * N drummania 7thMIX                                    2002.08    GCC07 JA          C07 JA A02
 * N drummania 7thMIX power-up ver.                      2002.08    GEC07 JB          C07 JC A02
 * N drummania 8thMIX                                    2003.04    GCC38 JA          C38 JA A02
 * N drummania 9thMIX                                    2003.10    GCD09 JA          D09 JA A02
 * N drummania 10thMIX                                   2004.04
 * ? Fighting Mania                                      2000
 * P Fisherman's Bait                                    1998.06    GE765 UA          765 UA B02
 * P Fisherman's Bait 2                                  1998       GC865 UA          865 UA B02
 * P Fisherman's Bait Marlin Challenge                   1999       GX889             889 AA/EA/JA/UA(needs redump)
 * P Gacha Gachamp                                       1999.01    GQ877 JA          GE877-JA(PCMCIA card)
 * P Great Bishi Bashi Champ                             2002.??    GBA48 JA          (no CD)
 * A GUITARFREAKS                                        1999.02    GQ886 EA/JA/UA/AA 886 ** A02/C02/D02
 * A GUITARFREAKS 2ndMIX                                 1999.07    GQ883 JA          883 ** A02
 * A GUITARFREAKS 2ndMIX Link Kit 1                      1999.09    GE929 JA          929 JA A02
 * A GUITARFREAKS 2ndMIX Link Kit 2                      1999.11    GC929 JB          929 JB B02
 * D GUITARFREAKS 3rdMIX                                 2000.04    GE949 JA          949 JA C01 / 949 JA C02
 * D GUITARFREAKS 4thMIX                                 2000.08    GEA24 JA          A24 JA A02
 * D GUITARFREAKS 5thMIX                                 2001.03    GCA26 JA          A26 JA A02
 * D GUITARFREAKS 6thMIX                                 2001.09    GCB06 JA          B06 JA A02
 * D GUITARFREAKS 7thMIX                                 2002.02    GCB17 JA          B17 JA A02
 * N GUITARFREAKS 8thMIX                                 2002.08    GCC08 JA          C08 JA A02
 * N GUITARFREAKS 8thMIX power-up ver.                   2002.11    GEC08 JB          C08 JB A02
 * N GUITARFREAKS 9thMIX                                 2003.04    GCC39 JA          C39 JA A02
 * N GUITARFREAKS 10thMIX                                2003.10    GCD10 JA          D10 JA A02
 * N GUITARFREAKS 11thMIX                                2004.04
 * G GunMania                                            2000.07    G?906 JA          (no CD)
 * ? *GunMania Zone Plus                                 2000.10    GCA15 JA
 * P Handle Champ                                        1997.12    GQ710 JA          (no CD)
 * P Hyper Bishi Bashi Champ                             1998.07    GC876 EA          (no CD)
 * P Hyper Bishi Bashi Champ - 2 Player                  1999.08    GC908 JA          908    A02
 * P Jikkyou Pawafuru Puro Yakyu EX                      1998.04    GX802 JA          802 JA B02
 * P Jikkyou Pawafuru Puro Yakyu EX 98                   1998.08
 * AA Kick & Kick                                        2001       GNA36 EA          (no CD)
 * P Konami 80's Arcade Gallery                          1998.11    GC826 JA          826 JA A01
 * P Konami 80's AC Special                              1998       GC826 UA          826 UA A01
 * D Mambo a GoGo                                        2001.06
 * D Punchmania Hokuto no Ken                            2000.03                      918 JA B02
 * D Punchmania Hokuto no Ken 2                          2000.12                      A09 JA A02
 * P *Salary Man Champ
 * P Salary Man Champ - 2 Player                         2001.02    GCA18 JA          A18 JA(needs redump)
 * P Step Champ                                          1999.12
 *
 * P: plain System573
 * A: uses ext. analog I/O board GX700-PWB(F)
 * AA: uses alt. ext. analog I/O board GX700-PWB(K)
 * D: uses ext. digital sound and I/O board GX894-PWB(B)
 * N: uses network PCB unit GUC07 + ext. digital sound and I/O board GX894-PWB(B)
 * G: gun mania only, drives air soft gun (this game uses real BB bullet)
 * K: uses karaoke I/O board GX921-PWB(B)
 *
 *   Note:
 *        Not all games listed above are confirmed to run on System 573.
 *        * - denotes undumped.
 *
 *   Main PCB Layout
 *                                                      External controls port
 *   GX700-PWB(A)B                                               ||
 *   (C)1997 KONAMI CO. LTD.                                     \/
 *   |-----------------------------------------------------==============-------|
 *   |   CN15            CNA                     CN10                           |
 *   |        CN16                                                              |
 *   |                                                 |------------------------|
 *   | PQ30RV21                                        |                        |
 *   |                         |-------|               |                        |
 *   |             KM416V256   |SONY   |               |     PCMCIA SLOT        |
 *   |                         |CXD2925|               |                        |
 *   |                         |-------|               |                        |
 *   |                                                 |                        |
 *   |                                                 |------------------------|
 *   | |-----|                                        CN21                      |
 *   | |32M  |  |---------|     |---------|                                     |
 *   | |-----|  |SONY     |     |SONY     |                                     |
 *   |          |CXD8561Q |     |CXD8530CQ|           29F016   29F016   |--|    |
 *   | |-----|  |         |     |         |                             |  |    |
 *   | |32M  |  |         |     |         |                             |  |    |
 *   | |-----|  |---------|     |---------|           29F016   29F016   |  |    |
 *   |      53.693175MHz    67.7376MHz                                  |  |    |
 *   |                                     |-----|                      |  |CN14|
 *   |      KM48V514      KM48V514         |9536 |    29F016   29F016   |  |    |
 *   |            KM48V514       KM48V514  |     |                      |  |    |
 *   |      KM48V514      KM48V514         |-----|                      |  |    |
 *   |            KM48V514      KM48V514              29F016   29F016   |--|    |
 *   | MC44200FT                          M48T58Y-70PC1                         |
 *   |                                                                      CN12|
 *   |                                    700A01.22                             |
 *   |                             14.7456MHz                                   |
 *   |                  |-------|                                               |
 *   |                  |KONAMI |    |----|                               LA4705|
 *   |   058232         |056879 |    |3644|                            SM5877   |
 *   |                  |       |    |----|         ADC0834                LM358|
 *   |                  |-------|            ADM485           CN4               |
 *   |                              CN5                        CN3      CN17    |
 *   |                                TEST_SW  DIP4 USB   CN8     RCA-L/R   CN9 |
 *   |--|          JAMMA            |-------------------------------------------|
 *      |---------------------------|
 *   Notes:
 *   CNA       - 40-pin IDE cable connector
 *   CN3       - 10-pin connector labelled 'ANALOG', connected to a 9-pin DSUB connector mounted in the
 *               front face of the housing, labelled 'OPTION1'
 *   CN4       - 12-pin connector labelled 'EXT-OUT'
 *   CN5       - 10-pin connector labelled 'EXT-IN', connected to a 9-pin DSUB connector mounted in the
 *               front face of the housing, labelled 'OPTION2'
 *   CN8       - 15-pin DSUB plug labelled 'VGA-DSUB15' extending from the front face of the housing
 *               labelled 'RGB'. Use of this connector is optional because the video is output via the
 *               standard JAMMA connector
 *   CN9       - 4-pin connector for amplified stereo sound output to 2 speakers
 *   CN10      - Custom 80-pin connector (for mounting an additional plug-in board for extra controls,
 *               possibly with CN21 also)
 *   CN12      - 4-pin CD-DA input connector (for Red-Book audio from CDROM drive to main board)
 *   CN14      - 44-pin security cartridge connector. The cartridge only contains a small PCB labelled
 *               'GX700-PWB(D) (C)1997 KONAMI' and has locations for 2 ICs only
 *               IC1 - Small SOIC8 chip, identified as a XICOR X76F041 security supervisor containing 4X
 *               128 x8 secureFLASH arrays, stamped '0038323 E9750'
 *               IC2 - Solder pads for mounting of a PLCC68 or QFP68 packaged IC (not populated)
 *   CN15      - 4-pin CDROM power connector
 *   CN16      - 2-pin fan connector
 *   CN17      - 6-pin power connector, connected to an 8-pin power plug mounted in the front face
 *               of the housing. This can be left unused because the JAMMA connector supplies all power
 *               requirements to the PCB
 *   CN21      - Custom 30-pin connector (purpose unknown, but probably for mounting an additional
 *               plug-in board with CN10 also)
 *   TEST_SW   - Push-button test switch
 *   DIP4      - 4-position DIP switch
 *   USB       - USB connector extended from the front face of the housing labelled 'I/O'
 *   RCA-L/R   - RCA connectors for left/right audio output
 *   PQ30RV21  - Sharp PQ30RV21 low-power voltage regulator (5 Volt to 3 Volt)
 *   LA4705    - Sanyo LA4705 15W 2-channel power amplifier (SIP18)
 *   LM358     - National Semiconductor LM358 low power dual operational amplifier (SOIC8, @ 33C)
 *   CXD2925Q  - Sony CXD2925Q SPU (QFP100, @ 15Q)
 *   CXD8561Q  - Sony CXD8561Q GPU (QFP208, @ 10M) Also found CXD8561BQ in some units
 *   CXD8530CQ - Sony CXD8530CQ R3000-based CPU (QFP208, @ 17M)
 *   9536      - Xilinx XC9536 in-system-programmable CPLD (PLCC44, @ 22J)
 *   3644      - Hitachi H8/3644 HD6473644H microcontroller with 32k ROM & 1k RAM (QFP64, @ 18E,
 *               labelled '700 02 38920')
 *   056879    - Konami 056879 custom IC (QFP120, @ 13E)
 *   MC44200FT - Motorola MC44200FT Triple 8-bit Video DAC (QFP44)
 *   058232    - Konami 058232 custom ceramic IC (SIP14, @ 6C)
 *   SM5877    - Nippon Precision Circuits SM5877 2-channel D/A converter (SSOP24, @32D)
 *   ADM485    - Analog Devices ADM485 low power EIA RS-485 transceiver (SOIC8, @ 20C)
 *   ADC0834   - National Semiconductor ADC0834 8-Bit Serial I/O A/D Converter with Multiplexer
 *               Option (SOIC14, @ 24D)
 *   M48T58Y-70- STMicroelectronics M48T58Y-70PC1 8k x8 Timekeeper RAM (DIP32, @ 22H)
 *               Note that this is not used for protection. If you put in a new blank Timekeeper RAM
 *               it will be programmed with some data on power-up. If you swap games, the Timekeeper
 *               is updated with the new game data
 *   29F016      Fujitsu 29F016A-90PFTN 2M x8 FlashROM (TSOP48, @ 27H/J/L/M & 31H/J/L/M)
 *               Also found Sharp LH28F016S (2M x8 TSOP40) in some units
 *   KM416V256 - Samsung Electronics KM416V256BT-7 256k x 16 DRAM (TSOP44/40, @ 11Q labelled 'SPUDR4M')
 *   KM48V514  - Samsung Electronics KM48V514BJ-6 512k x 8 EDO DRAM (SOJ28, @ 16G/H, 14G/H, 12G/H, 9G/H labelled 'HDR4M8SJ')
 *               Also found NEC 424805AL-A60 in some units
 *   32M       - NEC D481850GF-A12 128k x 32Bit x 2 Banks SGRAM (QFP100, @ 4P & 4L)
 *               Also found Samsung KM4132G271Q-12 in some units
 *   Software  -
 *               - 700A01.22G 4M MaskROM (DIP32, @ 22G). AMD 27C040 is also used
 *               - SONY ATAPI CDROM drive, with CDROM disc containing program + graphics + sound
 *                 Some System 573 units contain a CR-583 drive dated October 1997, some contain a
 *                 CR-587 drive dated March 1998. Note that the CR-587 will not read CDR discs ;-)
 *
 *   Auxiliary Controls PCB
 *
 *   GE765-PWB(B)A (C)1998 KONAMI CO. LTD.
 *   |-----------------------------|
 *   |          CN33     C2242     |
 *   |                   C2242     |
 *   |       NRPS11-G1A            |
 *   |                         CN35|
 *   |  D4701                      |
 *   |        74LS14     PC817     |-----------------|
 *   |                                               |
 *   |  PAL         PAL                              |
 *   | (E765B1)    (E765B2)         LCX245           |
 *   |                                               |
 *   |  74LS174     PAL                              |
 *   |             (E765B1)                          |
 *   |                                               |
 *   |              74LS174       CN31               |
 *   |-----------------------------------------------|
 *   Notes: (all IC's shown)
 *         This PCB is known to be used for the fishing reel controls on all of the fishing games (at least).
 *
 *         CN31       - Connector joining this PCB to the MAIN PCB
 *         CN33       - Connector used to join the external controls connector mounted on the outside of the
 *                      metal case to this PCB.
 *         CN35       - Power connector
 *         NRPS11-G1A - Relay?
 *         D4701      - NEC uPD4701 Encoder (SOP24)
 *         C2242      - 2SC2242 Transistor
 *         PC817      - Sharp PC817 Photo-coupler IC (DIP4)
 *         PAL        - AMD PALCE16V8Q, stamped 'E765Bx' (DIP20)
 *
 * GX700-PWB(K)A (C)2000 KONAMI
 * |-----------------------------|
 * |    CN9        CN4         |
 * |         CN3          CN5    |
 * |                             |
 * |   U2 U1                     |
 * |                             |-----------------|
 * |                                    CN6        |
 * |         U3   U4 U5   U6                       |
 * |   U7    U8                         U9-U16     |
 * |               U17  U18                        |
 * |                                               |
 * |    U19                                        |
 * |         U20   U21            CN1              |
 * |        CN7   CN8             CN2              |
 * |-----------------------------------------------|
 * Notes: (all ICs shown)
 *
 *         CN1        - (bottom) Connector joining this PCB to the MAIN PCB
 *         CN2        - (unpopulated custom 80-pin)
 *         CN3        - JST ??12
 *         CN4        - JST ??12
 *         CN5        - JST ??12
 *         CN6        - JST ??10
 *         CN7        - (unpopulated 5-pin)
 *         CN8        - (unpopulated 8-pin)
 *         CN9        - (unpopulated 4-pin)
 *         U1         - Maxim DS2401 (SOIC6)
 *         U2         - (unpopulated SOIC8)
 *         U3         - Motorola 74LS74A (SOIC14)
 *         U4,U5,U6   - Motorola 74LS244 (SOIC20)
 *         U7         - (unpopulated 4-pad)
 *         U8         - AMD PALCE16V8Q-15, stamped 'X700K01' (DIP20)
 *         U9-16      - Sharp PC817XF (DIP4)
 *         U17        - TI 74LV245A (SOIC20)
 *         U18        - Motorola 74LS273 (SOIC20)
 *         U19        - (unpopulated PLCC44 socket)
 *         U20        - (unpopulated SOIC16)
 *         U21        - (unpopulated SOIC16)
 */

/*
 * Differences from MAME:
 * - Only the plain System 573 is emulated, with the X76F041 security cassette, the
 *   GE765-PWB(B)A fishing reel board and the GX700-PWB(K) Kick & Kick board. The
 *   games using the analog GX700-PWB(F), the digital GX894-PWB(B), the karaoke
 *   board, the other security cassettes, the PC cards, the JVS devices and the
 *   network are not included.
 * - The ATAPI interface is emulated in the driver, connected to a CR-589 drive
 *   with a reduced MMC command set.
 * - The uPD4701 of the fishing reel board is emulated in the driver.
 * - In the fishing games the unused inputs are removed and the reel switch is
 *   on the player 1 button 1. In the Bass Challenge games the player 1 button 1
 *   also acts as start to cast the line, and the reel switch is on the player 1
 *   button 2.
 * - The onboard flash is a single 16MB region, with the eight chips in the
 *   order of the flash banks.
 * - The visible area is limited to the display range set by the game, without
 *   the black borders, and the default visible area of each game is the one
 *   used during the game play.
 */

#include "driver.h"
#include "state.h"
#include "cdrom.h"
#include "cpu/mips/psx.h"
#include "includes/psx.h"
#include "machine/intelfsh.h"
#include "machine/cr589.h"
#include "machine/timekpr.h"
#include "machine/adc083x.h"
#include "machine/ds2401.h"
#include "machine/x76f041.h"
#include "sound/psx.h"
#include "sound/cdda.h"

#define FLASH_CHIPS ( 8 )
#define FLASH_SIZE ( 0x200000 )

static int has_cassette;
static UINT32 start1_alias;
static UINT32 control;
static int flash_bank;
static UINT32 security_control;
static UINT8 *h8_response;
static int h8_index;
static int h8_clk;

static NVRAM_HANDLER( konami573 )
{
	int i;

	nvram_handler_timekeeper_0( file, read_or_write );

	if( has_cassette )
	{
		nvram_handler_x76f041_0( file, read_or_write );
	}

	for( i = 0; i < FLASH_CHIPS; i++ )
	{
		nvram_handler_intelflash( i, file, read_or_write );
	}
}

/**
 * H8 check at startup
 */
static void h8_clk_w( int state )
{
	if( h8_clk != state )
	{
		if( state && h8_index < memory_region_length( REGION_USER4 ) - 1 )
		{
			h8_index++;
		}

		h8_clk = state;
	}
}

static READ32_HANDLER( jamma_r )
{
	UINT32 data = 0;

	switch( offset )
	{
	case 0:
		data = readinputport( 0 );
		break;

	case 1:
		data = readinputport( 1 );

		data |= ( h8_response[ h8_index ] & 0x0f ) << 4;
		data |= adc083x_do_read( 0 ) << 16;

		if( has_cassette )
		{
			data |= x76f041_sda_read( 0 ) << 18;
		}

		/* no JVS device, the sense line is high and nothing is received */
		data |= 1 << 19;

		/* no PC card */
		data |= ( 1 << 26 ) | ( 1 << 27 );
		break;

	case 2:
		/* the upper half is the JVS receive data */
		data = readinputport( 2 ) & 0xffff;

		/* AdvanceMAME: a button aliased to start, a second port entry on the start bit would cancel it as they are combined with xor */
		if( ( ~data & start1_alias ) != 0 )
		{
			data &= ~0x00008000;
		}
		break;

	case 3:
		data = readinputport( 3 );
		break;
	}

	return data;
}

static WRITE32_HANDLER( jamma_w )
{
	if( offset == 0 && ACCESSING_LSW32 )
	{
		adc083x_cs_write( 0, ( data >> 1 ) & 1 );
		adc083x_clk_write( 0, ( data >> 2 ) & 1 );
		adc083x_di_write( 0, ( data >> 0 ) & 1 );
		adc083x_se_write( 0, 0 );
		h8_clk_w( ( data >> 8 ) & 1 );
	}
}

static READ32_HANDLER( control_r )
{
	return control;
}

static WRITE32_HANDLER( control_w )
{
	COMBINE_DATA( &control );

	/* only the onboard flash banks are populated */
	if( ( control & 0x3c ) == 0x00 )
	{
		flash_bank = ( control & 3 ) * 2;
	}
	else
	{
		flash_bank = -1;
	}
}

static READ32_HANDLER( flash_r )
{
	UINT32 data = 0;

	if( flash_bank < 0 )
	{
		data = 0xffffffff;
	}
	else
	{
		int adr = offset * 2;

		if( ( mem_mask & 0x000000ff ) == 0 )
		{
			data |= ( intelflash_read( flash_bank + 0, adr + 0 ) & 0xff ) << 0;
		}
		if( ( mem_mask & 0x0000ff00 ) == 0 )
		{
			data |= ( intelflash_read( flash_bank + 1, adr + 0 ) & 0xff ) << 8;
		}
		if( ( mem_mask & 0x00ff0000 ) == 0 )
		{
			data |= ( intelflash_read( flash_bank + 0, adr + 1 ) & 0xff ) << 16;
		}
		if( ( mem_mask & 0xff000000 ) == 0 )
		{
			data |= ( intelflash_read( flash_bank + 1, adr + 1 ) & 0xff ) << 24;
		}
	}

	return data;
}

static WRITE32_HANDLER( flash_w )
{
	if( flash_bank >= 0 )
	{
		int adr = offset * 2;

		if( ( mem_mask & 0x000000ff ) == 0 )
		{
			intelflash_write( flash_bank + 0, adr + 0, ( data >> 0 ) & 0xff );
		}
		if( ( mem_mask & 0x0000ff00 ) == 0 )
		{
			intelflash_write( flash_bank + 1, adr + 0, ( data >> 8 ) & 0xff );
		}
		if( ( mem_mask & 0x00ff0000 ) == 0 )
		{
			intelflash_write( flash_bank + 0, adr + 1, ( data >> 16 ) & 0xff );
		}
		if( ( mem_mask & 0xff000000 ) == 0 )
		{
			intelflash_write( flash_bank + 1, adr + 1, ( data >> 24 ) & 0xff );
		}
	}
}

/* ATAPI */

#define ATAPI_CYCLES_PER_SECTOR ( 5000 )

#define ATAPI_STAT_BSY ( 0x80 )
#define ATAPI_STAT_DRDY ( 0x40 )
#define ATAPI_STAT_SERVDSC ( 0x10 )
#define ATAPI_STAT_DRQ ( 0x08 )
#define ATAPI_STAT_CHECK ( 0x01 )

#define ATAPI_INTREASON_COMMAND ( 0x01 )
#define ATAPI_INTREASON_IO ( 0x02 )

#define ATAPI_REG_DATA ( 0 )
#define ATAPI_REG_ERRFEAT ( 1 )
#define ATAPI_REG_INTREASON ( 2 )
#define ATAPI_REG_SAMTAG ( 3 )
#define ATAPI_REG_COUNTLOW ( 4 )
#define ATAPI_REG_COUNTHIGH ( 5 )
#define ATAPI_REG_DRIVESEL ( 6 )
#define ATAPI_REG_CMDSTATUS ( 7 )
#define ATAPI_REG_MAX ( 16 )

#define ATAPI_DATA_SIZE ( 64 * 1024 )

#define MAX_TRANSFER_SIZE ( 63488 )

static UINT8 atapi_regs[ ATAPI_REG_MAX ];
static mame_timer *atapi_timer;
static int has_cdrom;
static UINT8 *atapi_data;
static int atapi_data_ptr, atapi_data_len, atapi_xferlen, atapi_xferbase, atapi_cdata_wait, atapi_xfermod;

static void atapi_next_transfer( void )
{
	if( atapi_xfermod > MAX_TRANSFER_SIZE )
	{
		atapi_xferlen = MAX_TRANSFER_SIZE;
		atapi_xfermod = atapi_xfermod - MAX_TRANSFER_SIZE;
	}
	else
	{
		atapi_xferlen = atapi_xfermod;
		atapi_xfermod = 0;
	}
}

static void atapi_xfer_end( int param )
{
	int i;
	UINT8 sector_buffer[ 2048 ];

	timer_adjust( atapi_timer, TIME_NEVER, 0, 0 );

	while( atapi_xferlen > 0 )
	{
		cr589_read_data( sector_buffer, 2048 );

		atapi_xferlen -= 2048;

		for( i = 0; i < 2048; i += 4 )
		{
			g_p_n_psxram[ atapi_xferbase / 4 ] =
				( sector_buffer[ i + 0 ] << 0 ) |
				( sector_buffer[ i + 1 ] << 8 ) |
				( sector_buffer[ i + 2 ] << 16 ) |
				( sector_buffer[ i + 3 ] << 24 );
			atapi_xferbase += 4;
		}

		/* the data can overwrite code already translated by the recompiler */
		psxcpu_ram_written( &g_p_n_psxram[ ( atapi_xferbase - 2048 ) / 4 ], 2048 );
	}

	atapi_next_transfer();

	if( atapi_xferlen > 0 )
	{
		atapi_regs[ ATAPI_REG_COUNTLOW ] = atapi_xferlen & 0xff;
		atapi_regs[ ATAPI_REG_COUNTHIGH ] = ( atapi_xferlen >> 8 ) & 0xff;

		timer_adjust( atapi_timer, TIME_IN_CYCLES( ATAPI_CYCLES_PER_SECTOR * ( atapi_xferlen / 2048 ), 0 ), 0, 0 );
	}
	else
	{
		atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_DRDY;
		atapi_regs[ ATAPI_REG_INTREASON ] = ATAPI_INTREASON_IO | ATAPI_INTREASON_COMMAND;
	}

	psx_irq_set( 0x400 );
}

static READ32_HANDLER( atapi_r )
{
	UINT32 data;

	/* no drive connected, the bus floats high */
	if( !has_cdrom )
	{
		return 0xffffffff;
	}

	if( offset == 0 && ( mem_mask & 0x0000ffff ) == 0 )
	{
		/* word data port */
		if( atapi_data_ptr == 0 && atapi_data_len == 0 )
		{
			/* fetch the next block from the drive */
			if( atapi_xferlen > 0 )
			{
				cr589_read_data( atapi_data, atapi_xferlen );
				atapi_data_len = atapi_xferlen;
			}

			atapi_next_transfer();

			if( atapi_xferlen != 0 )
			{
				atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_DRQ | ATAPI_STAT_SERVDSC;
				atapi_regs[ ATAPI_REG_INTREASON ] = ATAPI_INTREASON_IO;
			}
			else
			{
				atapi_regs[ ATAPI_REG_CMDSTATUS ] = 0;
				atapi_regs[ ATAPI_REG_INTREASON ] = ATAPI_INTREASON_IO;
			}

			atapi_regs[ ATAPI_REG_COUNTLOW ] = atapi_xferlen & 0xff;
			atapi_regs[ ATAPI_REG_COUNTHIGH ] = ( atapi_xferlen >> 8 ) & 0xff;

			psx_irq_set( 0x400 );
		}

		if( atapi_data_ptr < atapi_data_len )
		{
			data = atapi_data[ atapi_data_ptr++ ];
			data |= atapi_data[ atapi_data_ptr++ ] << 8;
			if( atapi_data_ptr >= atapi_data_len )
			{
				atapi_data_ptr = 0;
				atapi_data_len = 0;

				if( atapi_xferlen == 0 )
				{
					atapi_regs[ ATAPI_REG_CMDSTATUS ] = 0;
					atapi_regs[ ATAPI_REG_INTREASON ] = ATAPI_INTREASON_IO;
					psx_irq_set( 0x400 );
				}
			}
		}
		else
		{
			data = 0;
		}
	}
	else
	{
		data = atapi_regs[ offset * 2 ];
		data |= atapi_regs[ ( offset * 2 ) + 1 ] << 16;
	}

	return data;
}

static void atapi_exec_packet( void )
{
	int dataout;

	atapi_data_ptr = 0;
	atapi_data_len = 0;

	atapi_xferlen = cr589_exec_command( atapi_data, &dataout );

	if( atapi_xferlen >= 0 )
	{
		/* split the transfer when it doesn't fit the byte count registers */
		atapi_xfermod = 0;
		if( atapi_xferlen > MAX_TRANSFER_SIZE )
		{
			atapi_xfermod = atapi_xferlen - MAX_TRANSFER_SIZE;
			atapi_xferlen = MAX_TRANSFER_SIZE;
		}

		atapi_regs[ ATAPI_REG_COUNTLOW ] = atapi_xferlen & 0xff;
		atapi_regs[ ATAPI_REG_COUNTHIGH ] = ( atapi_xferlen >> 8 ) & 0xff;

		if( atapi_xferlen == 0 )
		{
			atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_DRDY;
			atapi_regs[ ATAPI_REG_INTREASON ] = ATAPI_INTREASON_IO | ATAPI_INTREASON_COMMAND;
		}
		else
		{
			atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_DRQ | ATAPI_STAT_SERVDSC;
			atapi_regs[ ATAPI_REG_INTREASON ] = ATAPI_INTREASON_IO;
		}

		if( dataout )
		{
			atapi_cdata_wait = atapi_xferlen;
		}

		switch( atapi_data[ 0 ] )
		{
		case 0x00: /* TEST UNIT READY */
		case 0xbb: /* SET CD SPEED */
			atapi_regs[ ATAPI_REG_CMDSTATUS ] = 0;
			break;

		case 0x45: /* PLAY AUDIO(10) */
			atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_BSY;
			timer_adjust( atapi_timer, TIME_IN_CYCLES( ATAPI_CYCLES_PER_SECTOR, 0 ), 0, 0 );
			break;
		}

		psx_irq_set( 0x400 );
	}
	else
	{
		atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_DRQ | ATAPI_STAT_CHECK;
		atapi_regs[ ATAPI_REG_ERRFEAT ] = 0x50; /* illegal request */
		atapi_regs[ ATAPI_REG_COUNTLOW ] = 0;
		atapi_regs[ ATAPI_REG_COUNTHIGH ] = 0;
	}
}

static void atapi_identify_string( int offset, const char *s, int length )
{
	int i;

	/* ATA strings are stored as big endian words */
	for( i = 0; i < length; i++ )
	{
		atapi_data[ ( offset + i ) ^ 1 ] = *s ? *s++ : ' ';
	}
}

static void atapi_exec_command( int command )
{
	switch( command )
	{
	case 0xa0: /* PACKET */
		atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_DRQ;
		atapi_regs[ ATAPI_REG_INTREASON ] = ATAPI_INTREASON_COMMAND;

		atapi_data_ptr = 0;
		atapi_data_len = 0;
		atapi_xferlen = 0;
		atapi_xfermod = 0;
		atapi_cdata_wait = 0;
		break;

	case 0xa1: /* IDENTIFY PACKET DEVICE */
		atapi_regs[ ATAPI_REG_CMDSTATUS ] = ATAPI_STAT_DRQ;

		atapi_data_ptr = 0;
		atapi_data_len = 512;
		atapi_xferlen = 0;
		atapi_xfermod = 0;

		memset( atapi_data, 0, atapi_data_len );

		/* ATAPI device, command set 5, DRQ within 3 ms of PACKET */
		atapi_data[ 0 ^ 1 ] = 0x85;
		atapi_identify_string( 46, "1.0", 8 );
		atapi_identify_string( 54, "MATSHITA CR-589", 40 );
		/* IORDY may be disabled */
		atapi_data[ 98 ^ 1 ] = 0x04;

		atapi_regs[ ATAPI_REG_COUNTLOW ] = 0;
		atapi_regs[ ATAPI_REG_COUNTHIGH ] = 2;

		psx_irq_set( 0x400 );
		break;

	case 0xef: /* SET FEATURES */
		atapi_regs[ ATAPI_REG_CMDSTATUS ] = 0;

		atapi_data_ptr = 0;
		atapi_data_len = 0;

		psx_irq_set( 0x400 );
		break;

	default:
		logerror( "atapi: unknown command %02x\n", command );
		break;
	}
}

static WRITE32_HANDLER( atapi_w )
{
	if( !has_cdrom )
	{
		return;
	}

	if( offset == 0 && ( mem_mask & 0x0000ffff ) == 0 )
	{
		/* word data port */
		atapi_data[ atapi_data_ptr++ ] = data & 0xff;
		atapi_data[ atapi_data_ptr++ ] = ( data >> 8 ) & 0xff;

		if( atapi_cdata_wait )
		{
			if( atapi_data_ptr == atapi_cdata_wait )
			{
				cr589_write_data( atapi_data, atapi_cdata_wait );

				psx_irq_set( 0x400 );

				atapi_regs[ ATAPI_REG_CMDSTATUS ] = 0;
			}
		}
		else if( atapi_data_ptr == 12 )
		{
			atapi_exec_packet();
		}
	}
	else
	{
		int reg = offset * 2;

		if( ( mem_mask & 0x00ff0000 ) == 0 )
		{
			reg++;
			data >>= 16;
		}

		atapi_regs[ reg ] = data & 0xff;

		if( reg == ATAPI_REG_CMDSTATUS )
		{
			atapi_exec_command( data & 0xff );
		}
	}
}

static READ32_HANDLER( atapi_alt_r )
{
	if( !has_cdrom )
	{
		return 0xffffffff;
	}

	/* the alternate status is the status without the interrupt acknowledge */
	return offset == 3 ? atapi_regs[ ATAPI_REG_CMDSTATUS ] : 0;
}

static void atapi_reset( void )
{
	memset( atapi_regs, 0, sizeof( atapi_regs ) );

	/* ATAPI signature */
	atapi_regs[ ATAPI_REG_ERRFEAT ] = 1;
	atapi_regs[ ATAPI_REG_COUNTLOW ] = 0x14;
	atapi_regs[ ATAPI_REG_COUNTHIGH ] = 0xeb;

	atapi_data_ptr = 0;
	atapi_data_len = 0;
	atapi_cdata_wait = 0;
	atapi_xferlen = 0;
	atapi_xfermod = 0;

	timer_adjust( atapi_timer, TIME_NEVER, 0, 0 );
}

static WRITE32_HANDLER( atapi_reset_w )
{
	if( ACCESSING_LSW32 && !( data & 1 ) )
	{
		atapi_reset();
	}
}

static void cdrom_dma_read( UINT32 n_address, INT32 n_size )
{
}

static void cdrom_dma_write( UINT32 n_address, INT32 n_size )
{
	atapi_xferbase = n_address;

	/* the BIOS fails when the transfer completes in less than 2000 cycles per sector */
	timer_adjust( atapi_timer, TIME_IN_CYCLES( ATAPI_CYCLES_PER_SECTOR * ( atapi_xferlen / 2048 ), 0 ), 0, 0 );
}

static void atapi_init( void )
{
	chd_file *chd = get_disk_handle( 0 );

	has_cdrom = chd != 0;

	cr589_init( has_cdrom ? cdrom_open( chd ) : 0 );

	atapi_data = auto_malloc( ATAPI_DATA_SIZE );
	memset( atapi_data, 0, ATAPI_DATA_SIZE );

	atapi_timer = timer_alloc( atapi_xfer_end );
	timer_adjust( atapi_timer, TIME_NEVER, 0, 0 );

	state_save_register_global_array( atapi_regs );
	state_save_register_global_pointer( atapi_data, ATAPI_DATA_SIZE );
	state_save_register_global( atapi_data_ptr );
	state_save_register_global( atapi_data_len );
	state_save_register_global( atapi_xferlen );
	state_save_register_global( atapi_xferbase );
	state_save_register_global( atapi_cdata_wait );
	state_save_register_global( atapi_xfermod );
}

/**
 * Security cassette
 */
static WRITE32_HANDLER( security_w )
{
	COMBINE_DATA( &security_control );

	if( has_cassette && ACCESSING_LSW32 )
	{
		x76f041_sda_write( 0, ( data >> 0 ) & 1 );
		x76f041_scl_write( 0, ( data >> 1 ) & 1 );
		x76f041_cs_write( 0, ( data >> 2 ) & 1 );
		x76f041_rst_write( 0, ( data >> 3 ) & 1 );
	}
}

static READ32_HANDLER( security_r )
{
	return security_control;
}

static ADDRESS_MAP_START( konami573_map, ADDRESS_SPACE_PROGRAM, 32 )
	AM_RANGE(0x00000000, 0x003fffff) AM_RAM AM_SHARE(1) AM_BASE(&g_p_n_psxram) AM_SIZE(&g_n_psxramsize) /* ram */
	AM_RANGE(0x1f000000, 0x1f3fffff) AM_READWRITE(flash_r, flash_w)
	AM_RANGE(0x1f400000, 0x1f40000f) AM_READWRITE(jamma_r, jamma_w)
	AM_RANGE(0x1f480000, 0x1f48000f) AM_READWRITE(atapi_r, atapi_w)
	AM_RANGE(0x1f4c0000, 0x1f4c000f) AM_READ(atapi_alt_r) AM_WRITENOP
	AM_RANGE(0x1f500000, 0x1f500003) AM_READWRITE(control_r, control_w)
	AM_RANGE(0x1f560000, 0x1f560003) AM_WRITE(atapi_reset_w)
	AM_RANGE(0x1f5c0000, 0x1f5c0003) AM_WRITENOP /* watchdog? */
	AM_RANGE(0x1f600000, 0x1f600003) AM_WRITENOP /* lamps */
	AM_RANGE(0x1f620000, 0x1f623fff) AM_READWRITE(timekeeper_0_32le_lsb16_r, timekeeper_0_32le_lsb16_w)
	AM_RANGE(0x1f680000, 0x1f680003) AM_READNOP AM_WRITENOP /* JVS */
	AM_RANGE(0x1f6a0000, 0x1f6a0003) AM_READWRITE(security_r, security_w)
	AM_RANGE(0x1f800000, 0x1f8003ff) AM_RAM /* scratchpad */
	AM_RANGE(0x1f801000, 0x1f801007) AM_WRITENOP
	AM_RANGE(0x1f801008, 0x1f80100b) AM_RAM /* ?? */
	AM_RANGE(0x1f80100c, 0x1f80102f) AM_WRITENOP
	AM_RANGE(0x1f801010, 0x1f801013) AM_READNOP
	AM_RANGE(0x1f801014, 0x1f801017) AM_READ(psx_spu_delay_r)
	AM_RANGE(0x1f801040, 0x1f80105f) AM_READWRITE(psx_sio_r, psx_sio_w)
	AM_RANGE(0x1f801060, 0x1f80106f) AM_WRITENOP
	AM_RANGE(0x1f801070, 0x1f801077) AM_READWRITE(psx_irq_r, psx_irq_w)
	AM_RANGE(0x1f801080, 0x1f8010ff) AM_READWRITE(psx_dma_r, psx_dma_w)
	AM_RANGE(0x1f801100, 0x1f80112f) AM_READWRITE(psx_counter_r, psx_counter_w)
	AM_RANGE(0x1f801810, 0x1f801817) AM_READWRITE(psx_gpu_r, psx_gpu_w)
	AM_RANGE(0x1f801820, 0x1f801827) AM_READWRITE(psx_mdec_r, psx_mdec_w)
	AM_RANGE(0x1f801c00, 0x1f801dff) AM_READWRITE(psx_spu_r, psx_spu_w)
	AM_RANGE(0x1f802020, 0x1f802033) AM_RAM /* ?? */
	AM_RANGE(0x1f802040, 0x1f802043) AM_WRITENOP
	AM_RANGE(0x1fc00000, 0x1fc7ffff) AM_ROM AM_SHARE(2) AM_REGION(REGION_USER1, 0) /* bios */
	AM_RANGE(0x80000000, 0x803fffff) AM_RAM AM_SHARE(1) /* ram mirror */
	AM_RANGE(0x9fc00000, 0x9fc7ffff) AM_ROM AM_SHARE(2) /* bios mirror */
	AM_RANGE(0xa0000000, 0xa03fffff) AM_RAM AM_SHARE(1) /* ram mirror */
	AM_RANGE(0xbfc00000, 0xbfc7ffff) AM_ROM AM_SHARE(2) /* bios mirror */
	AM_RANGE(0xfffe0130, 0xfffe0133) AM_WRITENOP
ADDRESS_MAP_END

static double analogue_inputs_callback( int input )
{
	switch( input )
	{
	case ADC083X_CH0:
		return (double)( readinputportbytag( "analog0" ) * 5 ) / 255;
	case ADC083X_CH1:
		return (double)( readinputportbytag( "analog1" ) * 5 ) / 255;
	case ADC083X_CH2:
		return (double)( readinputportbytag( "analog2" ) * 5 ) / 255;
	case ADC083X_CH3:
		return (double)( readinputportbytag( "analog3" ) * 5 ) / 255;
	case ADC083X_AGND:
		return 0;
	case ADC083X_VREF:
		return 5;
	}
	return 0;
}

static void flash_init( void )
{
	int i;
	UINT8 *data = memory_region( REGION_USER3 );

	/* games installed from CD start with an erased flash */
	if( data == 0 )
	{
		data = auto_malloc( FLASH_CHIPS * FLASH_SIZE );
		memset( data, 0xff, FLASH_CHIPS * FLASH_SIZE );
	}

	for( i = 0; i < FLASH_CHIPS; i++ )
	{
		intelflash_init( i, FLASH_FUJITSU_29F016A, data + ( i * FLASH_SIZE ) );
	}
}

static DRIVER_INIT( konami573 )
{
	psx_driver_init();
	psx_gpu_crop_display( 0, 0, 0, 0 );
	atapi_init();
	psx_dma_install_read_handler( 5, cdrom_dma_read );
	psx_dma_install_write_handler( 5, cdrom_dma_write );

	timekeeper_init( 0, TIMEKEEPER_M48T58, memory_region( REGION_USER6 ) );

	has_cassette = memory_region( REGION_USER2 ) != 0;
	start1_alias = 0;
	if( has_cassette )
	{
		x76f041_init( 0, memory_region( REGION_USER2 ) );
	}

	if( memory_region( REGION_USER7 ) != 0 )
	{
		ds2401_init( 0, memory_region( REGION_USER7 ) );
	}

	h8_response = memory_region( REGION_USER4 );

	adc083x_init( 0, ADC0834, analogue_inputs_callback );
	flash_init();

	state_save_register_global( control );
	state_save_register_global( flash_bank );
	state_save_register_global( security_control );
	state_save_register_global( h8_index );
	state_save_register_global( h8_clk );
}

static MACHINE_RESET( konami573 )
{
	psx_machine_init();

	if( has_cassette )
	{
		x76f041_reset( 0 );

		/* the cassette is detected through the serial port DSR */
		psx_sio_input( 1, PSX_SIO_IN_DSR, PSX_SIO_IN_DSR );
	}

	cr589_reset();
	atapi_reset();
	CDDA_set_cdrom( 0, cr589_get_cdrom() );

	control = 0;
	flash_bank = -1;
	security_control = 0;
	h8_index = 0;
	h8_clk = 0;
}

static struct PSXSPUinterface konami573_psxspu_interface =
{
	&g_p_n_psxram,
	psx_irq_set,
	psx_dma_install_read_handler,
	psx_dma_install_write_handler
};

static DRIVER_INIT( powyakex )
{
	init_konami573();

	/* the game leaves 8 black lines at the top and bottom of the display range */
	psx_gpu_crop_display( 0, 0, 8, 8 );
}

/* GE765-PWB(B)A */

static int upd4701_y;
static int upd4701_starty;
static int upd4701_last_y;

static int upd4701_read( int high )
{
	int y = readinputportbytag( "uPD4701_y" ) & 0xfff;
	int switches = ~readinputportbytag( "uPD4701_switches" ) & 7;
	int delta = ( ( y - upd4701_last_y ) << 20 ) >> 20;
	int data;

	upd4701_last_y = y;

	/* the counter saturates at the 12 bit signed range */
	upd4701_y += delta;
	if( upd4701_y - upd4701_starty > 2047 )
	{
		upd4701_y = upd4701_starty + 2047;
	}
	if( upd4701_y - upd4701_starty < -2048 )
	{
		upd4701_y = upd4701_starty - 2048;
	}

	data = ( upd4701_y - upd4701_starty ) & 0xfff;
	if( switches != 0 )
	{
		switches |= 8;
	}
	data |= switches << 12;

	return high ? ( data >> 8 ) & 0xff : data & 0xff;
}

static READ32_HANDLER( ge765pwbba_r )
{
	UINT32 data = 0;

	switch( offset )
	{
	case 0x26:
		if( ( mem_mask & 0x000000ff ) == 0 )
		{
			data |= upd4701_read( 0 ) << 0;
		}
		if( ( mem_mask & 0x00ff0000 ) == 0 )
		{
			data |= upd4701_read( 1 ) << 16;
		}
		break;
	}

	return data;
}

static WRITE32_HANDLER( ge765pwbba_w )
{
	switch( offset )
	{
	case 0x28:
		if( ( mem_mask & 0x000000ff ) == 0 )
		{
			upd4701_starty = upd4701_y;
		}
		break;
	}
}

static DRIVER_INIT( ge765pwbba )
{
	init_konami573();

	upd4701_y = 0;
	upd4701_starty = 0;
	upd4701_last_y = readinputportbytag( "uPD4701_y" ) & 0xfff;

	state_save_register_global( upd4701_y );
	state_save_register_global( upd4701_starty );
	state_save_register_global( upd4701_last_y );

	memory_install_read32_handler( 0, ADDRESS_SPACE_PROGRAM, 0x1f640000, 0x1f6400ff, 0, 0, ge765pwbba_r );
	memory_install_write32_handler( 0, ADDRESS_SPACE_PROGRAM, 0x1f640000, 0x1f6400ff, 0, 0, ge765pwbba_w );
}

static DRIVER_INIT( fbaitbc )
{
	init_ge765pwbba();

	/* AdvanceMAME: the line is cast with start, the unused player 1 button 1 does the same */
	start1_alias = 0x00001000;
}

/**
 * GX700-PWB(K)
 */
static READ32_HANDLER( gx700pwbk_io_r )
{
	switch( offset )
	{
	case 0x20:
		return ( readinputportbytag( "KICK_SENSOR1" ) & 0xfeff ) | ( ds2401_read( 0 ) << 8 );
	case 0x24:
		return readinputportbytag( "KICK_SENSOR2" ) & 0xffff;
	case 0x28:
		return readinputportbytag( "KICK_SENSOR3" ) & 0xffff;
	}

	return 0;
}

static WRITE32_HANDLER( gx700pwbk_io_w )
{
	switch( offset )
	{
	case 0x30:
		if( ( mem_mask & 0x0000ffff ) == 0 )
		{
			ds2401_write( 0, !( ( data >> 15 ) & 1 ) );
		}
		break;
	}
}

static DRIVER_INIT( kicknkick )
{
	init_konami573();

	memory_install_read32_handler( 0, ADDRESS_SPACE_PROGRAM, 0x1f640000, 0x1f6400ff, 0, 0, gx700pwbk_io_r );
	memory_install_write32_handler( 0, ADDRESS_SPACE_PROGRAM, 0x1f640000, 0x1f6400ff, 0, 0, gx700pwbk_io_w );
}

static MACHINE_DRIVER_START( konami573 )
	/* basic machine hardware */
	MDRV_CPU_ADD( PSXCPU, 33868800 / 2 ) /* 33MHz ?? */
	MDRV_CPU_PROGRAM_MAP( konami573_map, 0 )
	MDRV_CPU_VBLANK_INT( psx_vblank, 1 )

	MDRV_FRAMES_PER_SECOND( 60 )
	MDRV_VBLANK_DURATION( 0 )

	MDRV_MACHINE_RESET( konami573 )
	MDRV_NVRAM_HANDLER( konami573 )

	/* video hardware */
	MDRV_VIDEO_ATTRIBUTES( VIDEO_TYPE_RASTER )
	MDRV_SCREEN_SIZE( 1024, 1024 )
	MDRV_VISIBLE_AREA( 0, 318, 0, 239 )
	MDRV_PALETTE_LENGTH( 65536 )

	MDRV_PALETTE_INIT( psx )
	MDRV_VIDEO_START( psx_type2 )
	MDRV_VIDEO_UPDATE( psx )

	/* sound hardware */
	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD( PSXSPU, 0 )
	MDRV_SOUND_CONFIG( konami573_psxspu_interface )
	MDRV_SOUND_ROUTE( 0, "left", 1.0 )
	MDRV_SOUND_ROUTE( 1, "right", 1.0 )

	MDRV_SOUND_ADD( CDDA, 0 )
	MDRV_SOUND_ROUTE( 0, "left", 1.0 )
	MDRV_SOUND_ROUTE( 1, "right", 1.0 )
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( konami573n )
	MDRV_IMPORT_FROM( konami573 )
	MDRV_VISIBLE_AREA( 0, 319, 0, 239 )
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( konami573x )
	MDRV_IMPORT_FROM( konami573 )
	MDRV_VISIBLE_AREA( 0, 314, 10, 233 )
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( powyakex )
	MDRV_IMPORT_FROM( konami573x )
	MDRV_VISIBLE_AREA( 0, 255, 8, 231 )
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( konam80s )
	MDRV_IMPORT_FROM( konami573x )
	MDRV_VISIBLE_AREA( 0, 318, 8, 231 )
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( fbaitbc )
	MDRV_IMPORT_FROM( konami573 )
	MDRV_VISIBLE_AREA( 0, 314, 10, 233 )
MACHINE_DRIVER_END

static MACHINE_DRIVER_START( kicknkick )
	MDRV_IMPORT_FROM( konami573 )
MACHINE_DRIVER_END

static INPUT_PORTS_START( konami573 )
	PORT_START_TAG( "IN0" )
	PORT_BIT( 0xffffffff, IP_ACTIVE_LOW, IPT_UNKNOWN )

	PORT_START_TAG( "IN1" )
	PORT_DIPNAME( 0x00000001, 0x00000001, "Unused 1" ) PORT_DIPLOCATION( "DIP SW:1" )
	PORT_DIPSETTING(          0x00000001, DEF_STR( Off ) )
	PORT_DIPSETTING(          0x00000000, DEF_STR( On ) )
	PORT_DIPNAME( 0x00000002, 0x00000002, "Screen Flip" ) PORT_DIPLOCATION( "DIP SW:2" )
	PORT_DIPSETTING(          0x00000002, DEF_STR( Normal ) )
	PORT_DIPSETTING(          0x00000000, "V-Flip" )
	PORT_DIPNAME( 0x00000004, 0x00000004, "Unused 2" ) PORT_DIPLOCATION( "DIP SW:3" )
	PORT_DIPSETTING(          0x00000004, DEF_STR( Off ) )
	PORT_DIPSETTING(          0x00000000, DEF_STR( On ) )
	PORT_DIPNAME( 0x00000008, 0x00000000, "Start Up Device" ) PORT_DIPLOCATION( "DIP SW:4" )
	PORT_DIPSETTING(          0x00000008, "CD-ROM Drive" )
	PORT_DIPSETTING(          0x00000000, "Flash ROM" )
	PORT_BIT( 0x000000f0, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* H8 response */
	PORT_BIT( 0x00000100, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* cassette adc083x do */
	PORT_BIT( 0x00000200, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* cassette adc083x sars */
	PORT_DIPNAME( 0x00001000, 0x00001000, "Network?" )
	PORT_DIPSETTING(          0x00001000, DEF_STR( Off ) )
	PORT_DIPSETTING(          0x00000000, DEF_STR( On ) )
	PORT_BIT( 0x00004000, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* cassette ds2401 */
	PORT_BIT( 0x00010000, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* adc0834 do */
	PORT_BIT( 0x00040000, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* cassette sda */
	PORT_BIT( 0x00080000, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* JVS sense */
	PORT_BIT( 0x00100000, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* JVS receive */
	PORT_BIT( 0x00200000, IP_ACTIVE_HIGH, IPT_UNKNOWN )
	PORT_BIT( 0x01000000, IP_ACTIVE_LOW, IPT_COIN1 )
	PORT_BIT( 0x02000000, IP_ACTIVE_LOW, IPT_COIN2 )
	PORT_BIT( 0x04000000, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* PC card 1 */
	PORT_BIT( 0x08000000, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* PC card 2 */
	PORT_BIT( 0x10000000, IP_ACTIVE_LOW, IPT_SERVICE1 )

	PORT_START_TAG( "IN2" )
	PORT_BIT( 0x00000100, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_8WAY PORT_PLAYER( 1 )
	PORT_BIT( 0x00000200, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_8WAY PORT_PLAYER( 1 )
	PORT_BIT( 0x00000400, IP_ACTIVE_LOW, IPT_JOYSTICK_UP ) PORT_8WAY PORT_PLAYER( 1 )
	PORT_BIT( 0x00000800, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) PORT_8WAY PORT_PLAYER( 1 )
	PORT_BIT( 0x00001000, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER( 1 )
	PORT_BIT( 0x00002000, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER( 1 )
	PORT_BIT( 0x00004000, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER( 1 )
	PORT_BIT( 0x00008000, IP_ACTIVE_LOW, IPT_START1 )
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_8WAY PORT_PLAYER( 2 )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_8WAY PORT_PLAYER( 2 )
	PORT_BIT( 0x00000004, IP_ACTIVE_LOW, IPT_JOYSTICK_UP ) PORT_8WAY PORT_PLAYER( 2 )
	PORT_BIT( 0x00000008, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN ) PORT_8WAY PORT_PLAYER( 2 )
	PORT_BIT( 0x00000010, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER( 2 )
	PORT_BIT( 0x00000020, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER( 2 )
	PORT_BIT( 0x00000040, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER( 2 )
	PORT_BIT( 0x00000080, IP_ACTIVE_LOW, IPT_START2 )

	PORT_START_TAG( "IN3" )
	PORT_BIT( 0x00000100, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER( 1 )
	PORT_BIT( 0x00000200, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER( 1 )
	PORT_SERVICE_NO_TOGGLE( 0x00000400, IP_ACTIVE_LOW )
	PORT_BIT( 0x00000800, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER( 1 )
	PORT_BIT( 0x01000000, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER( 2 )
	PORT_BIT( 0x02000000, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER( 2 )
	PORT_BIT( 0x04000000, IP_ACTIVE_LOW, IPT_UNKNOWN )
	PORT_BIT( 0x08000000, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER( 2 )

	PORT_START_TAG( "analog0" )
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START_TAG( "analog1" )
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START_TAG( "analog2" )
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )

	PORT_START_TAG( "analog3" )
	PORT_BIT( 0xff, IP_ACTIVE_HIGH, IPT_UNUSED )
INPUT_PORTS_END

static INPUT_PORTS_START( hndlchmp )
	PORT_INCLUDE( konami573 )

	PORT_MODIFY( "analog0" )
	PORT_BIT( 0xff, 0xc0, IPT_PEDAL ) PORT_MINMAX( 0xc0, 0xf0 ) PORT_SENSITIVITY( 100 ) PORT_KEYDELTA( 20 ) PORT_PLAYER( 2 )

	PORT_MODIFY( "analog1" )
	PORT_BIT( 0xff, 0xc0, IPT_PEDAL ) PORT_MINMAX( 0xc0, 0xf0 ) PORT_SENSITIVITY( 100 ) PORT_KEYDELTA( 20 ) PORT_PLAYER( 1 )

	PORT_MODIFY( "analog2" )
	PORT_BIT( 0xff, 0x7f, IPT_PADDLE ) PORT_MINMAX( 0x48, 0xb7 ) PORT_SENSITIVITY( 25 ) PORT_KEYDELTA( 30 ) PORT_PLAYER( 2 )

	PORT_MODIFY( "analog3" )
	PORT_BIT( 0xff, 0x7f, IPT_PADDLE ) PORT_MINMAX( 0x48, 0xb7 ) PORT_SENSITIVITY( 25 ) PORT_KEYDELTA( 30 ) PORT_PLAYER( 1 )
INPUT_PORTS_END

static INPUT_PORTS_START( fbait )
	PORT_INCLUDE( konami573 )

	/* the I/O check shows only the player 1 joystick and start as used */
	PORT_MODIFY( "IN2" )
	PORT_BIT( 0x000070ff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_MODIFY( "IN3" )
	PORT_BIT( 0x0f000b00, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START_TAG( "uPD4701_y" )
	PORT_BIT( 0x0fff, 0, IPT_MOUSE_Y ) PORT_NAME( "Reel" ) PORT_MINMAX( 0, 0xfff ) PORT_SENSITIVITY( 15 ) PORT_KEYDELTA( 8 )

	PORT_START_TAG( "uPD4701_switches" )
	PORT_BIT( 0x1, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x2, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME( "Reel Switch" ) PORT_PLAYER( 1 )
	PORT_BIT( 0x4, IP_ACTIVE_LOW, IPT_UNUSED )
INPUT_PORTS_END

static INPUT_PORTS_START( fbaitbc )
	PORT_INCLUDE( fbait )

	/* AdvanceMAME: the button 1 is an alias of start, used to cast the line */
	PORT_MODIFY( "IN2" )
	PORT_BIT( 0x000060ff, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00001000, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_NAME( "Cast" ) PORT_PLAYER( 1 )

	PORT_MODIFY( "uPD4701_switches" )
	PORT_BIT( 0x2, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_NAME( "Reel Switch" ) PORT_PLAYER( 1 )
INPUT_PORTS_END

static INPUT_PORTS_START( fbaitmc )
	PORT_INCLUDE( fbait )

	PORT_MODIFY( "analog0" )
	PORT_BIT( 0xff, 0x80, IPT_AD_STICK_Y ) PORT_MINMAX( 0x20, 0xdf ) PORT_SENSITIVITY( 30 ) PORT_KEYDELTA( 30 ) PORT_PLAYER( 1 ) PORT_REVERSE

	PORT_MODIFY( "analog1" )
	PORT_BIT( 0xff, 0x80, IPT_AD_STICK_X ) PORT_MINMAX( 0x20, 0xdf ) PORT_SENSITIVITY( 30 ) PORT_KEYDELTA( 30 ) PORT_PLAYER( 1 )
INPUT_PORTS_END

static INPUT_PORTS_START( kicknkick )
	PORT_INCLUDE( konami573 )

	PORT_MODIFY( "IN2" )
	PORT_BIT( 0xffff5ffc, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00002000, IP_ACTIVE_LOW, IPT_UNUSED ) /* skips the data verification at boot */
	PORT_BIT( 0x00000001, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT ) PORT_2WAY PORT_PLAYER( 1 ) PORT_NAME( "Select L" )
	PORT_BIT( 0x00000002, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT ) PORT_2WAY PORT_PLAYER( 1 ) PORT_NAME( "Select R" )

	PORT_MODIFY( "IN3" )
	PORT_BIT( 0xfffffbff, IP_ACTIVE_LOW, IPT_UNUSED )

	PORT_START_TAG( "KICK_SENSOR1" )
	PORT_BIT( 0xffff02ff, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00008000, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER( 1 ) PORT_NAME( "F1" )
	PORT_BIT( 0x00004000, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER( 1 ) PORT_NAME( "F2" )
	PORT_BIT( 0x00002000, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER( 1 ) PORT_NAME( "F3" )
	PORT_BIT( 0x00001000, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER( 1 ) PORT_NAME( "F4" )
	PORT_BIT( 0x00000800, IP_ACTIVE_LOW, IPT_BUTTON10 ) PORT_PLAYER( 1 ) PORT_NAME( "H10" )
	PORT_BIT( 0x00000400, IP_ACTIVE_LOW, IPT_BUTTON9 ) PORT_PLAYER( 1 ) PORT_NAME( "H9" )
	PORT_BIT( 0x00000100, IP_ACTIVE_HIGH, IPT_SPECIAL ) /* ds2401 */

	PORT_START_TAG( "KICK_SENSOR2" )
	PORT_BIT( 0xffff00ff, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00008000, IP_ACTIVE_LOW, IPT_BUTTON8 ) PORT_PLAYER( 1 ) PORT_NAME( "H8" )
	PORT_BIT( 0x00004000, IP_ACTIVE_LOW, IPT_BUTTON7 ) PORT_PLAYER( 1 ) PORT_NAME( "H7" )
	PORT_BIT( 0x00002000, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER( 1 ) PORT_NAME( "H6" )
	PORT_BIT( 0x00001000, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER( 1 ) PORT_NAME( "H5" )
	PORT_BIT( 0x00000800, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER( 1 ) PORT_NAME( "H4" )
	PORT_BIT( 0x00000400, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER( 1 ) PORT_NAME( "H3" )
	PORT_BIT( 0x00000200, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER( 1 ) PORT_NAME( "H2" )
	PORT_BIT( 0x00000100, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER( 1 ) PORT_NAME( "H1" )

	PORT_START_TAG( "KICK_SENSOR3" )
	PORT_BIT( 0xffff00ff, IP_ACTIVE_LOW, IPT_UNUSED )
	PORT_BIT( 0x00008000, IP_ACTIVE_LOW, IPT_BUTTON8 ) PORT_PLAYER( 1 ) PORT_NAME( "V8" )
	PORT_BIT( 0x00004000, IP_ACTIVE_LOW, IPT_BUTTON7 ) PORT_PLAYER( 1 ) PORT_NAME( "V7" )
	PORT_BIT( 0x00002000, IP_ACTIVE_LOW, IPT_BUTTON6 ) PORT_PLAYER( 1 ) PORT_NAME( "V6" )
	PORT_BIT( 0x00001000, IP_ACTIVE_LOW, IPT_BUTTON5 ) PORT_PLAYER( 1 ) PORT_NAME( "V5" )
	PORT_BIT( 0x00000800, IP_ACTIVE_LOW, IPT_BUTTON4 ) PORT_PLAYER( 1 ) PORT_NAME( "V4" )
	PORT_BIT( 0x00000400, IP_ACTIVE_LOW, IPT_BUTTON3 ) PORT_PLAYER( 1 ) PORT_NAME( "V3" )
	PORT_BIT( 0x00000200, IP_ACTIVE_LOW, IPT_BUTTON2 ) PORT_PLAYER( 1 ) PORT_NAME( "V2" )
	PORT_BIT( 0x00000100, IP_ACTIVE_LOW, IPT_BUTTON1 ) PORT_PLAYER( 1 ) PORT_NAME( "V1" )
INPUT_PORTS_END

#define SYS573_BIOS_A \
	ROM_REGION32_LE( 0x080000, REGION_USER1, 0 ) \
	ROMX_LOAD( "700a01.22g",           0x0000000, 0x080000, CRC(11812ef8) SHA1(e1284add4aaddd5337bd7f4e27614460d52b5b48), ROM_BIOS(1) ) \
	ROMX_LOAD( "700a01,gchgchmp.22g",  0x000000,  0x080000, CRC(39ebb0ca) SHA1(9aab8c637dd2be84d79007e52f108abe92bf29dd), ROM_BIOS(2) ) \
	ROMX_LOAD( "700b01.22g",           0x0000000, 0x080000, CRC(6cf852af) SHA1(a2421d0a494892c0e71003c96995ce8f945064dd), ROM_BIOS(3) ) \
	ROM_REGION( 0x8000, REGION_USER5, 0 ) \
	ROM_LOAD( "hd6473644h.18e", 0, 0x8000, NO_DUMP) \
	ROM_REGION( 0x40, REGION_USER4, 0 ) \
	ROMX_LOAD( "h8a01.bin",    0x000000, 0x000040, CRC(131e0359) SHA1(967f66578ebc0cf6b044d71af09b59bce1f4a1d0), ROM_BIOS(1) ) \
	ROMX_LOAD( "h8a01.bin",    0x000000, 0x000040, CRC(131e0359) SHA1(967f66578ebc0cf6b044d71af09b59bce1f4a1d0), ROM_BIOS(2) ) \
	ROMX_LOAD( "h8b01.bin",    0x000000, 0x000040, CRC(508b057d) SHA1(779177e6312ef272483eeb64a5e84bbae6e301f2), ROM_BIOS(3) )

SYSTEM_BIOS_START( sys573 )
	SYSTEM_BIOS_ADD( 0, "std",        "Standard" )
	SYSTEM_BIOS_ADD( 1, "gchgchmp",   "Found on Gacha Gachamp" )
	SYSTEM_BIOS_ADD( 2, "dsem2",      "Found on Dancing Stage Euro Mix 2" )
SYSTEM_BIOS_END


ROM_START( sys573 )
	SYS573_BIOS_A
ROM_END

ROM_START( bassangl )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "ge765ja.u1", 0x000000, 0x000224, BAD_DUMP CRC(98141cc7) SHA1(79ed944c556671a00af995e054b9aeafee245015) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "765jaa02", 0, SHA1(dfcf62581e0d0e994945cc2c37ef86827d511628) )
ROM_END

ROM_START( bassang2 )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc865ja.u1", 0x000000, 0x000224, BAD_DUMP CRC(0a25aec3) SHA1(7b3c4da67f862d8d17e84cf5b9fbb3f7554cc409) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "865jaa02", 0, BAD_DUMP SHA1(b98d9aa54f13aa73bea580d6494cb6a7f3217be3) )
ROM_END

ROM_START( cr589fw )
	SYS573_BIOS_A

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "700b04", 0, BAD_DUMP SHA1(2f65f62eb7ae202153a8544989675989ed33316f) )
ROM_END

ROM_START( cr589fwa )
	SYS573_BIOS_A

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "700a04", 0, BAD_DUMP SHA1(554481f48eeb5daf8b4e7be2d66840d6c8454a52) )
ROM_END

ROM_START( darkhleg )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gx706ja.u1", 0x000000, 0x000224, BAD_DUMP CRC(04bb0b14) SHA1(6cdedee6b1e169e0be6e065f93263abd3285a21a) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "706jaa02", 0, SHA1(10101952fad80b7a10b1299158081bf86ce8cbe6) )
ROM_END

ROM_START( fbait2bc )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc865ua.u1", 0x000000, 0x000224, BAD_DUMP CRC(e9f61a3d) SHA1(367914f142811ca592700c43570b4498a32434cd) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "865uab02", 0, BAD_DUMP SHA1(d14dc066d4c16fba1e9b31d5f042ad249c4b5137) )
ROM_END

ROM_START( fbaitbc )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "ge765ua.u1", 0x000000, 0x000224, BAD_DUMP CRC(5bfe59b0) SHA1(a15ae8e95a4fe6a3fa212297af8324b075b315c9) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "765uab02", 0, BAD_DUMP SHA1(07b09e763e4b90108aa924b518221b16667a7133) )
ROM_END

ROM_START( fbaitmc )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gx889ea.u1", 0x000000, 0x000224, BAD_DUMP CRC(ceadb821) SHA1(12da44b0c4f4d4af133d1e8e0089602c0a3d8411) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "889ea", 0, BAD_DUMP SHA1(0b567bf2f03ee8089e0b021ea502a53b3f6fe7ac) )
ROM_END

ROM_START( fbaitmca )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gx889aa.u1", 0x000000, 0x000224, BAD_DUMP CRC(27b5ca87) SHA1(5c3c822b1bd8c03aabdebcd927cf4479fdfc3bff) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "889aa", 0, BAD_DUMP SHA1(0b567bf2f03ee8089e0b021ea502a53b3f6fe7ac) )
ROM_END

ROM_START( fbaitmcj )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gx889ja.u1", 0x000000, 0x000224, BAD_DUMP CRC(d9ef0053) SHA1(56503e668693af092e680fada47314ca4dcfea5f) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "889ja", 0, BAD_DUMP SHA1(0b567bf2f03ee8089e0b021ea502a53b3f6fe7ac) )
ROM_END

ROM_START( fbaitmcu )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gx889ua.u1", 0x000000, 0x000224, BAD_DUMP CRC(dc2e7e3b) SHA1(461910918392037f9e33eb7ed2ac8e494c141fe1) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "889ua", 0, BAD_DUMP SHA1(0b567bf2f03ee8089e0b021ea502a53b3f6fe7ac) )
ROM_END

ROM_START( hndlchmp )
	SYS573_BIOS_A
	ROM_BIOS_DEFAULT( "gchgchmp" )

	ROM_REGION( 0x1000000, REGION_USER3, 0 ) /* onboard flash */
	ROM_LOAD( "710saa.31m",   0x0000000, 0x200000, CRC(0eec3edf) SHA1(9624bbf207e81cdbc2754cce81aeb57d4042ddce) )
	ROM_LOAD( "710saa.27m",   0x0200000, 0x200000, CRC(7571daa8) SHA1(5f07b894a954d1eb13c4da1533a634d8185f4e54) )
	ROM_LOAD( "710saa.31l",   0x0400000, 0x200000, CRC(1dc20303) SHA1(46cc531977865e718ed2049651baef2eccbc233e) )
	ROM_LOAD( "710saa.27l",   0x0600000, 0x200000, CRC(5109ca33) SHA1(11c0ec8773240a002083205dceff21dac2fb7a1a) )
	ROM_LOAD( "710saa.31j",   0x0800000, 0x200000, CRC(bdc05d16) SHA1(ee397950f7e7e910fdc05737f99604e43d288719) )
	ROM_LOAD( "710saa.27j",   0x0a00000, 0x200000, CRC(ad925ed3) SHA1(e3222308961851cccee2de9da804f74854907451) )
	ROM_LOAD( "710saa.31h",   0x0c00000, 0x200000, CRC(dfcef2cd) SHA1(5b5025ae5d64767a17523d7e1559cf03c0609b85) )
	ROM_LOAD( "710saa.27h",   0x0e00000, 0x200000, CRC(eda05636) SHA1(d63ccb52946b1f70874d81ba53e09ca08b0d7f71) )

	ROM_REGION( 0x002000, REGION_USER6, 0 ) /* timekeeper */
	ROM_LOAD( "710saa.22h",   0x000000, 0x002000, CRC(6a8b13b6) SHA1(10218242ea14cd355c139d47598a195d71db6352) )
ROM_END

ROM_START( hndlchmpj )
	SYS573_BIOS_A

	ROM_REGION( 0x1000000, REGION_USER3, 0 ) /* onboard flash */
	ROM_LOAD( "710jab.31m",   0x0000000, 0x200000, CRC(f5f71b1d) SHA1(7d518e5333f44e6ec921a1e882df970953814b6e) )
	ROM_LOAD( "710jab.27m",   0x0200000, 0x200000, CRC(b3d8c037) SHA1(678b88c37111d1fde8996c7d71b66ec1c4f161fe) )
	ROM_LOAD( "710jab.31l",   0x0400000, 0x200000, CRC(78e8556c) SHA1(9f6bb651ddeb042ebf1ba057d4932494149f47d6) )
	ROM_LOAD( "710jab.27l",   0x0600000, 0x200000, CRC(f6a87155) SHA1(269bfdf05ee4ab2e4b87b6e92045e56d0557a576) )
	ROM_LOAD( "710jab.31j",   0x0800000, 0x200000, CRC(bdc05d16) SHA1(ee397950f7e7e910fdc05737f99604e43d288719) )
	ROM_LOAD( "710jab.27j",   0x0a00000, 0x200000, CRC(ad925ed3) SHA1(e3222308961851cccee2de9da804f74854907451) )
	ROM_LOAD( "710jab.31h",   0x0c00000, 0x200000, CRC(a0293108) SHA1(2e5651a4c1b8e021cc3060db138c9fe7c28caa3b) )
	ROM_LOAD( "710jab.27h",   0x0e00000, 0x200000, CRC(aed26efe) SHA1(20b6fccd0bc5495d8258b976f72d330d6315c6f6) )

	ROM_REGION( 0x002000, REGION_USER6, 0 ) /* timekeeper */
	ROM_LOAD( "710jab.22h",   0x000000, 0x002000, CRC(b784de91) SHA1(048157e9ad6df46656dbac6349b0c821254e1c37) )
ROM_END

ROM_START( jppyex98 )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc811ja.u1", 0x000000, 0x000224, BAD_DUMP CRC(fd70efbe) SHA1(206fd4a6424723f082856c19617461897d127638) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "811jaa02", 0, BAD_DUMP SHA1(e9580172d58b38841f643651ae0bcaf24fd5f118) )
ROM_END

ROM_START( konam80a )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc826aa.u1", 0x000000, 0x000224, BAD_DUMP CRC(da4cff17) SHA1(9a7b074d15b7d861132d9588c753cd18a469590f) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "826aaa01", 0, BAD_DUMP SHA1(be5f8b31fd18ba631fe98c2132c56abf20193419) )
ROM_END

ROM_START( konam80j )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc826ja.u1", 0x000000, 0x000224, BAD_DUMP CRC(0479ef71) SHA1(043c01f115dd1434273729d06be3ba9c2d7b7a86) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "826jaa01", 0, SHA1(be5f8b31fd18ba631fe98c2132c56abf20193419) )
ROM_END

ROM_START( konam80k )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc826ka.u1", 0x000000, 0x000224, BAD_DUMP CRC(b4d57749) SHA1(8edbc08bc160350aa45dc4eb75dff29bcfd3d8f0) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "826kaa01", 0, BAD_DUMP SHA1(be5f8b31fd18ba631fe98c2132c56abf20193419) )
ROM_END

ROM_START( konam80s )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc826ea.u1", 0x000000, 0x000224, BAD_DUMP CRC(7c12ec3f) SHA1(7989ed47fe551116a821c7d4bc4de6bbb22eff29) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "826eaa01", 0, BAD_DUMP SHA1(be5f8b31fd18ba631fe98c2132c56abf20193419) )
ROM_END

ROM_START( konam80u )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gc826ua.u1", 0x000000, 0x000224, BAD_DUMP CRC(077fefab) SHA1(2b3db957b6b767854ffeb99edd767040cb981489) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "826uaa01", 0, SHA1(be5f8b31fd18ba631fe98c2132c56abf20193419) )
ROM_END

ROM_START( powyakex )
	SYS573_BIOS_A

	ROM_REGION( 0x0000224, REGION_USER2, 0 ) /* security cassette */
	ROM_LOAD( "gx802ja.u1", 0x000000, 0x000224, BAD_DUMP CRC(82743f7b) SHA1(9019de5f38e79477327e4dde23e1e572e8450d67) )

	DISK_REGION( REGION_DISKS )
	DISK_IMAGE_READONLY( "802jab02", 0, SHA1(460cc9f0b2514ec1da06b0a1d7b52fe43220d181) )
ROM_END

ROM_START( strgchmp )
	SYS573_BIOS_A

	ROM_REGION( 0x1000000, REGION_USER3, 0 ) /* onboard flash */
	ROM_LOAD( "710uaa.31m",   0x0000000, 0x200000, CRC(389f8acb) SHA1(db80af29d53f737a6affd1afd18cce050c294fa6) )
	ROM_LOAD( "710uaa.27m",   0x0200000, 0x200000, CRC(5b5c6e4d) SHA1(a5ad9a459504dfb7ada0148f590f777a604549e9) )
	ROM_LOAD( "710uaa.31l",   0x0400000, 0x200000, CRC(fd9fd9b1) SHA1(f1536f62f68d80cabd5d58e8dfa14a8b3e9a6ae3) )
	ROM_LOAD( "710uaa.27l",   0x0600000, 0x200000, CRC(a0e9b72b) SHA1(7272c54c5dc1d1df2427e301e5a10083c9db1967) )
	ROM_LOAD( "710uaa.31j",   0x0800000, 0x200000, CRC(bf6ebc47) SHA1(59a4812e79c9695a0d161fd62534bbb4ae84a4bc) )
	ROM_LOAD( "710uaa.27j",   0x0a00000, 0x200000, CRC(79669ebd) SHA1(45828fd6c0b63666963c8f3b7cc5d508bc06b845) )
	ROM_LOAD( "710uaa.31h",   0x0c00000, 0x200000, CRC(2a41c844) SHA1(ffa36fef3abc90f2e25e79ccbda199d614edf034) )
	ROM_LOAD( "710uaa.27h",   0x0e00000, 0x200000, CRC(b30556bb) SHA1(b771114c6520fe17e4256b9217c72243ac97f4b5) )

	ROM_REGION( 0x002000, REGION_USER6, 0 ) /* timekeeper */
	ROM_LOAD( "710uaa.22h",   0x000000, 0x002000, CRC(a3e93d49) SHA1(630daa1a02320433a068eb5214f6b30acc06df76) )
ROM_END

ROM_START( kicknkick )
	SYS573_BIOS_A

	ROM_REGION( 0x000008, REGION_USER7, 0 ) /* digital board id */
	ROM_LOAD( "ds2401",        0x000000, 0x000008, CRC(2b977f4d) SHA1(2b108a56653f91cb3351718c45dfcf979bc35ef1) )

	ROM_REGION( 0x1000000, REGION_USER3, 0 ) /* onboard flash */
	ROM_LOAD( "a36eaa.31m",   0x0000000, 0x200000, CRC(f7461ee1) SHA1(60898894237ef2c478eb91c1d11e0f2beda7d55c) )
	ROM_LOAD( "a36eaa.27m",   0x0200000, 0x200000, CRC(80379c73) SHA1(9e226c258570efc6c45b76b277010c23527ce480) )
	ROM_LOAD( "a36eaa.31l",   0x0400000, 0x200000, CRC(a1129729) SHA1(50b8134b2fd6fd82ad1e95db39633f1e338174ea) )
	ROM_LOAD( "a36eaa.27l",   0x0600000, 0x200000, CRC(8f489306) SHA1(d5a27ed048139fd46404cb11e5d42a813989e0ab) )
	ROM_LOAD( "a36eaa.31j",   0x0800000, 0x200000, CRC(4608ab06) SHA1(033e30f0a866bcedd9b718d234e788c8919f7f3a) )
	ROM_LOAD( "a36eaa.27j",   0x0a00000, 0x200000, CRC(1f75eb84) SHA1(c54c4221a2fa0668b688ec2479abf1838461493a) )
	ROM_LOAD( "a36eaa.31h",   0x0c00000, 0x200000, CRC(6475da5f) SHA1(6b1de2ed06504583bfa3e5b11851c459d227e6d8) )
	ROM_LOAD( "a36eaa.27h",   0x0e00000, 0x200000, CRC(1179ab7b) SHA1(19a316cacb6eb87b905884091820e6b53aef64b7) )
ROM_END

BIOSB( 1997, sys573,    0,        sys573, konami573n, konami573, konami573,  ROT0, "Konami", "System 573 BIOS", 0 )
GAMEB( 1997, strgchmp,  sys573,   sys573, konami573n, hndlchmp,  konami573,  ROT0, "Konami", "Steering Champ (GQ710 97/12/18 VER. UAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1997, hndlchmp,  strgchmp, sys573, konami573n, hndlchmp,  konami573,  ROT0, "Konami", "Handle Champ (GQ710 97/12/18 VER. SAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1997, hndlchmpj, strgchmp, sys573, konami573n, hndlchmp,  konami573,  ROT0, "Konami", "Handle Champ (GQ710 1997/12/08 VER. JAB)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, darkhleg,  sys573,   sys573, konami573x, konami573, konami573,  ROT0, "Konami", "Dark Horse Legend (GX706 VER. JAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, fbaitbc,   sys573,   sys573, fbaitbc,    fbaitbc,   fbaitbc,    ROT0, "Konami", "Fisherman's Bait - A Bass Challenge (GE765 VER. UAB)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, bassangl,  fbaitbc,  sys573, fbaitbc,    fbaitbc,   fbaitbc,    ROT0, "Konami", "Bass Angler (GE765 VER. JAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, powyakex,  sys573,   sys573, powyakex,   konami573, powyakex,   ROT0, "Konami", "Jikkyou Pawafuru Puro Yakyu EX (GX802 VER. JAB)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, jppyex98,  sys573,   sys573, powyakex,   konami573, powyakex,   ROT0, "Konami", "Jikkyou Pawafuru Puro Yakyu EX '98 (GC811 VER. JAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, konam80s,  sys573,   sys573, konam80s,   konami573, konami573,  ROT90, "Konami", "Konami 80's AC Special (GC826 VER. EAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, konam80u,  konam80s, sys573, konam80s,   konami573, konami573,  ROT90, "Konami", "Konami 80's AC Special (GC826 VER. UAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, konam80j,  konam80s, sys573, konam80s,   konami573, konami573,  ROT90, "Konami", "Konami 80's Gallery (GC826 VER. JAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, konam80a,  konam80s, sys573, konam80s,   konami573, konami573,  ROT90, "Konami", "Konami 80's AC Special (GC826 VER. AAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, konam80k,  konam80s, sys573, konam80s,   konami573, konami573,  ROT90, "Konami", "Konami 80's AC Special (GC826 VER. KAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, fbait2bc,  sys573,   sys573, fbaitbc,    fbaitbc,   fbaitbc,    ROT0, "Konami", "Fisherman's Bait 2 - A Bass Challenge (GE865 VER. UAB)", GAME_IMPERFECT_SOUND )
GAMEB( 1998, bassang2,  fbait2bc, sys573, fbaitbc,    fbaitbc,   fbaitbc,    ROT0, "Konami", "Bass Angler 2 (GE865 VER. JAA)", GAME_IMPERFECT_SOUND )
GAMEB( 1999, fbaitmc,   sys573,   sys573, fbaitbc,    fbaitmc,   ge765pwbba, ROT0, "Konami", "Fisherman's Bait - Marlin Challenge (GX889 VER. EA)", GAME_IMPERFECT_SOUND )
GAMEB( 1999, fbaitmcu,  fbaitmc,  sys573, fbaitbc,    fbaitmc,   ge765pwbba, ROT0, "Konami", "Fisherman's Bait - Marlin Challenge (GX889 VER. UA)", GAME_IMPERFECT_SOUND )
GAMEB( 1999, fbaitmcj,  fbaitmc,  sys573, fbaitbc,    fbaitmc,   ge765pwbba, ROT0, "Konami", "Fisherman's Bait - Marlin Challenge (GX889 VER. JA)", GAME_IMPERFECT_SOUND )
GAMEB( 1999, fbaitmca,  fbaitmc,  sys573, fbaitbc,    fbaitmc,   ge765pwbba, ROT0, "Konami", "Fisherman's Bait - Marlin Challenge (GX889 VER. AA)", GAME_IMPERFECT_SOUND )
GAMEB( 1999, cr589fw,   sys573,   sys573, konami573,  konami573, konami573,  ROT0, "Konami", "CD-ROM Drive Updater 2.0 (700B04)", GAME_IMPERFECT_SOUND )
GAMEB( 1999, cr589fwa,  sys573,   sys573, konami573,  konami573, konami573,  ROT0, "Konami", "CD-ROM Drive Updater (700A04)", GAME_IMPERFECT_SOUND )
GAMEB( 2001, kicknkick, sys573,   sys573, kicknkick,  kicknkick, kicknkick,  ROT0, "Konami", "Kick & Kick (GNA36 VER. EAA)", GAME_IMPERFECT_SOUND )
