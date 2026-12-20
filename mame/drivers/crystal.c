// license:BSD-3-Clause
// copyright-holders:ElSemi, Angelo Salese
/*
 *     CRYSTAL SYSTEM by Brezzasoft (2001)
 *     using VRender0 System on a Chip
 *
 *     The VRender0 (http://www.mesdigital.com/english/Products/product_vrender0.asp) chip contains:
 *         - CPU Core SE3208 (info at www.adc.co.kr) @ 43Mhz
 *         - 2 DMA chans
 *         - 4 Timers
 *         - 32 PIO pins
 *         - PWM output
 *         - 32 channels wavetable synth (8bit linear, 16bit linear and 8bit ulaw sample format)
 *         - Custom 2D video rendering device (texture mapping, alphablend, roz)
 *
 *     The SMART-IC protection PIC authenticates over a bit-banged serial link and returns
 *     encrypted address/data records. The main CPU decrypts these records and repairs
 *     deliberately damaged instructions after copying the program from flash to RAM.
 *     Patching flash alone leaves failed authentication results behind: Donghaer
 *     contains timer handlers that then corrupt arbitrary work RAM.
 *
 *     MAME driver by ElSemi
 *     Additional work and refactoring by Angelo Salese
 *
 * The Crystal of Kings
 * Brezza Soft Corporation (Japan), 2001
 *
 * This game runs on a small cartridge-based PCB known as the 'Crystal System'
 * There are only two known games running on this system, Crystal of Kings and Evolution Soccer.
 * The main PCB is small (approx 6" square) and contains only a few components. All of the processing
 * work is done by the large IC in the middle of the PCB. The system looks a bit like IGS's PGM System, in
 * that it's housed in a plastic case and has a single slot for insertion of a game cart. However this
 * system and the game carts are approx. half the size of the PGM carts.
 * On bootup, the screen is black and the system outputs a vertical white line on the right side of the screen.
 * The HSync is approx 20kHz, the screen is out of sync on a standard 15kHz arcade monitor.
 * After approx. 15-20 seconds, the screen changes to white and has some vertical stripes on it and the HSync
 * changes to 15kHz. After a few more seconds the game boots to a white screen and a blue 'Brezza Soft' logo.
 * Without a cart plugged in, the screen stays at the first vertical line screen.
 *
 * Main PCB Layout
 *
 * Brezza Soft MAGIC EYES AMG0110B
 *   |----------------------------------------------------|
 *   |TDA1519   VOL     3.6V_BATT  SW1 SW2 SW3            |
 * |-|                                                    |
 * |                              DS1233                  |
 * |                                                |---| |
 * |                                       GM76256  |   | |
 * |        DA1133A                        |-----|  |   | |
 * |                HY57V651620  32.768kHz |MX27L|  |   | |
 * |                               DS1302  |1000 |  |   | |
 * |J                  |-------------|     |-----|  |   | |
 * |A                  |             |LED1          |   | |
 * |M                  |             |LED2          |CN1| |
 * |M      HY57V651620 | VRENDERZERO |              |   | |
 * |A                  |             |              |   | |
 * |                   |             |              |   | |
 * |                   |-------------| HY57V651620  |   | |
 * |                                                |   | |
 * |              14.31818MHz                       |   | |
 * |                              PAL               |---| |
 * |                                    TD62003           |
 * |-|                                                    |
 *   | |---------------| DSW(8)                           |
 *   |-|     CN2       |----------------------------------|
 *     |---------------|
 *
 * Notes:
 *       GM76C256   : Hyundai GM76C256 32k x8 SRAM (SOP28)
 *       MX27L1000  : Macronix MX27L1000QC-12 128k x8 EEPROM (BIOS, PLCC32)
 *       PAL        : Atmel ATF16V8-10PC PAL (DIP20)
 *       HY57V651620: Hyundai HY57V651620 4M x16 SDRAM (SSOP54)
 *       DA1311A    : Philips DA1311A DAC (SOIC8)
 *       DS1233     : Dallas DS1233 master reset IC (SOIC4)
 *       DS1302     : Dallas DS1302 real time clock IC (DIP8)
 *       VRENDERZERO: MESGraphics VRenderZERO (all-in-one main CPU/graphics/sound, QFP240)
 *       SW1        : Push button reset switch
 *       SW2        : Push button service switch
 *       SW3        : Push button test switch
 *       TDA1519    : Philips TDA1519 dual 6W stereo power amplifier (SIP9)
 *       VOL        : Master volume potentiometer
 *       3.6V_BATT  : 3.6 Volt NiCad battery 65mAh (for RTC)
 *       TD62003    : Toshiba TD62003 PNP 50V 0.5A quad darlington switch, for driving coin meters (DIP16)
 *       CN1        : PCI-type slot for extension riser board (for game cart connection at 90 degrees to the main PCB)
 *       CN2        : IDC 34-way flat cable connector (purpose unknown)
 *       VSync      : 60Hz
 *
 * Game cart PCB
 * Cart sticker: 'THE CRYSTAL OF KINGS      BCSV0000'
 * PCB printing: Brezza Soft MAGIC EYES AMG0111B
 * |------------------------------|
 * |                              |
 * |PIC16xxx?                     |
 * |           U8   U7   U6   U5  |
 * |3.57945Mhz                    |
 * |                              |
 * |                              |
 * |                              |
 * |                              |
 * |74HC138                       |
 * |           U4   U3   U2   U1  |
 * |                              |
 * |                              |
 * |                              |
 * |-|                          |-|
 *   |--------------------------|
 *
 * Notes:
 *       The cart PCB is single sided and contains only...
 *       1x 3.579545MHz crystal
 *       1x 74HC138 logic chip
 *       1x 18 pin unknown chip (DIP18, surface scratched but it's probably a PIC16xxx, labelled 'dgSMART-PR3 MAGIC EYES')
 *       3x Intel E28F128J3A 128MBit surface mounted FlashROMs (TSOP56, labelled 'BREZZASOFT BCSV0004Fxx', xx=01, 02, 03)
 *          Note: there are 8 spaces total for FlashROMs. Only U1, U2 & U3 are populated in this cart.
 */

/*
 * Differences from MAME:
 * - The Crystal of Kings, Evolution Soccer and Top Blade V patch the
 *   instructions repaired by the protection directly in flash, instead of
 *   simulating or executing the PIC.
 * - The protection HLE implements only the newer serial protocol used by
 *   Donggul Donggul Haerong and Maldaliza!. Its EEPROM, which holds only the
 *   authentication counters, is not saved and starts cleared at every boot.
 * - The VRender0 is emulated by the old driver code with a fixed screen
 *   resolution per game, not programmed by the CRT controller registers.
 * - The SE3208 executes one instruction per cycle, and the CPU is suspended
 *   while it waits for the frame flip.
 */

#include "driver.h"
#include "cpu/se3208/se3208.h"
#include "vidhrdw/vrender0.h"
#include "machine/ds1302.h"
#include "sound/vrender0.h"
#include "machine/ticket.h"

#define IDLE_LOOP_SPEEDUP

#ifdef IDLE_LOOP_SPEEDUP
static UINT8 FlipCntRead;
#endif

static UINT32* workram, * textureram, * frameram;
static UINT32* sysregs, * vidregs;
static UINT32 Bank;
static UINT8 FlipCount, IntHigh;
static UINT32 Timer0ctrl, Timer1ctrl, Timer2ctrl, Timer3ctrl;
static void* Timer0, * Timer1, * Timer2, * Timer3;
static UINT32 FlashCmd, PIO;
static UINT32 DMA0ctrl, DMA1ctrl;
static UINT8 OldPort4;
static UINT32* ResetPatch;
static UINT32 cpu_clock;
static int crystal_prize;

/**
 * Protection HLE for the undumped PICs of the games using the newer serial
 * protocol, with the DES round function and rolling serial XOR masks. The
 * SE3208 performs the authentication, decrypts the returned records and
 * writes its own RAM. The key and the DES tables are decoded from the
 * protection module stored in the cartridge flash.
 */
struct crystal_prot_config {
	UINT32 key_offset;
	UINT32 mask_offset;
	char identifier[20];
	UINT32 records[8];
};

#define PROT_PC1 0x000
#define PROT_PC2 0x038
#define PROT_KEY_BYTES 0x068
#define PROT_KEY_BITS 0x098
#define PROT_IP 0x0c8
#define PROT_FP 0x108
#define PROT_EXPAND 0x148
#define PROT_SBOX 0x178
#define PROT_PERMUTE 0x278
#define PROT_TABLES_SIZE 0x298

#define PROT_OUTPUT_SIZE 512

enum {
	PROT_BOOT_TX, PROT_BOOT_RX, PROT_COMMAND, PROT_AUTH, PROT_AUTH_REPLY, PROT_ECHO, PROT_EE_ADDRESS, PROT_EE_COUNT, PROT_EE_WRITE
};

static const struct crystal_prot_config* prot_config;
static UINT8 prot_keys[128];
static UINT8 prot_tables[PROT_TABLES_SIZE];
static UINT8 prot_patch[32];
static UINT8 prot_auth[8];
static UINT8 prot_session[8];
static UINT8 prot_eeprom[128];
static UINT8 prot_input[256];
static UINT8 prot_output[PROT_OUTPUT_SIZE];
static int prot_in_count, prot_expected, prot_out_head, prot_out_count;
static UINT8 prot_state, prot_mask, prot_status, prot_rx_key, prot_tx_key, prot_address, prot_command;
static int prot_reset, prot_receiving;
static int prot_host_data, prot_line; /* released levels of the two shared-line drivers */
static int prot_rx_bit, prot_tx_bit;
static UINT8 prot_rx_byte, prot_rx_parity, prot_tx_byte, prot_tx_parity;
static void* prot_rx_timer, * prot_tx_timer;
static int pic_data;

static void IntReq(int num);

static UINT64 get_u64le(const UINT8* data)
{
	UINT64 value = 0;
	int i;

	for (i = 7; i >= 0; --i)
		value = (value << 8) | data[i];
	return value;
}

static void put_u64le(UINT8* data, UINT64 value)
{
	int i;

	for (i = 0; i < 8; ++i)
		data[i] = value >> (8 * i);
}

static void prot_make_schedule(const UINT8* key)
{
	UINT64 raw = get_u64le(key) & U64(0x00ffffffffffffff);
	UINT64 cd = 0;
	UINT32 c, d;
	int r, i;

	for (i = 0; i < 56; ++i)
		cd |= ((raw >> prot_tables[PROT_PC1 + i]) & 1) << i;
	c = cd & 0x0fffffff;
	d = cd >> 28;
	memset(prot_keys, 0, sizeof(prot_keys));
	for (r = 0; r < 16; ++r) {
		int shift = (r == 0 || r == 1 || r == 8 || r == 15) ? 1 : 2;
		UINT64 packed = 0;

		c = ((c >> shift) | (c << (28 - shift))) & 0x0fffffff;
		d = ((d >> shift) | (d << (28 - shift))) & 0x0fffffff;
		cd = c | ((UINT64)d << 28);
		for (i = 0; i < 48; ++i)
			packed |= ((cd >> prot_tables[PROT_PC2 + i]) & 1) << i;
		for (i = 0; i < 48; ++i)
			prot_keys[8 * r + i / 6] |= ((packed >> (8 * prot_tables[PROT_KEY_BYTES + i] + prot_tables[PROT_KEY_BITS + i])) & 1) << (i % 6);
	}
}

static void prot_transform(UINT8* data)
{
	int r, g, i;

	for (r = 0; r < 16; ++r) {
		int src = (r & 1) ? 4 : 0;
		int dst = src ^ 4;
		UINT8 groups[8];
		UINT8 sub[4];

		for (g = 0; g < 8; ++g) {
			groups[g] = 0;
			for (i = 0; i < 6; ++i) {
				UINT8 bit = prot_tables[PROT_EXPAND + 6 * g + i];
				groups[g] |= ((data[src + bit / 8] >> (bit & 7)) & 1) << i;
			}
			groups[g] ^= prot_keys[8 * r + g];
		}
		for (i = 0; i < 4; ++i)
			sub[i] = (prot_tables[PROT_SBOX + 64 * i + groups[2 * i]] & 0x0f) | (prot_tables[PROT_SBOX + 64 * i + groups[2 * i + 1]] & 0xf0);
		for (g = 0; g < 4; ++g) {
			for (i = 0; i < 8; ++i) {
				UINT8 bit = prot_tables[PROT_PERMUTE + 8 * g + i];
				data[dst + g] ^= ((sub[bit / 8] >> (bit & 7)) & 1) << i;
			}
		}
	}
}

static void prot_permutation(UINT8* data, const UINT8* table)
{
	UINT64 raw = get_u64le(data);
	UINT64 result = 0;
	int i;

	for (i = 0; i < 64; ++i)
		result |= ((raw >> table[i]) & 1) << i;
	put_u64le(data, result);
}

static void prot_encrypt(UINT8* data)
{
	int i;

	prot_permutation(data, &prot_tables[PROT_IP]);
	for (i = 0; i < 4; ++i) {
		UINT8 v = data[i];
		data[i] = data[i + 4];
		data[i + 4] = v;
	}
	prot_transform(data);
	prot_permutation(data, &prot_tables[PROT_FP]);
}

static int prot_data_r(void)
{
	return prot_host_data && prot_line;
}

static void pic_line_w(int state)
{
	/* the Crystal of Kings detects the serial start bit with IRQ 20, the later games poll PIOEDAT */
	if (pic_data && !state)
		IntReq(20);
	pic_data = state;
}

static void prot_output_w(int state)
{
	int old_line = prot_data_r();

	prot_line = state;
	if (old_line != prot_data_r())
		pic_line_w(prot_data_r());
}

static void prot_device_reset(void)
{
	timer_adjust(prot_rx_timer, TIME_NEVER, 0, 0);
	timer_adjust(prot_tx_timer, TIME_NEVER, 0, 0);
	prot_state = PROT_BOOT_TX;
	prot_mask = 0x11;
	prot_status = 0;
	prot_rx_key = 0;
	prot_tx_key = 0;
	prot_in_count = 0;
	prot_expected = 0;
	prot_out_head = 0;
	prot_out_count = 0;
	prot_receiving = 0;
	prot_output_w(1);
	prot_address = 0;
	prot_command = 0;
	prot_rx_bit = 0;
	prot_rx_byte = 0;
	prot_rx_parity = 0;
	prot_tx_byte = 0;
	prot_tx_parity = 0;
	prot_tx_bit = -1;
	memset(prot_auth, 0, sizeof(prot_auth));
	memset(prot_session, 0, sizeof(prot_session));
}

static void prot_expect(UINT8 state, int count)
{
	prot_state = state;
	prot_in_count = 0;
	prot_expected = count;
}

static void prot_send(UINT8 data)
{
	prot_output[(prot_out_head + prot_out_count++) % PROT_OUTPUT_SIZE] = data;
	if (prot_out_count == 1)
		timer_adjust(prot_tx_timer, TIME_IN_USEC(200), 0, 0);
}

static void prot_tx_tick(int param)
{
	if (prot_tx_bit == -1) {
		int i;

		prot_tx_byte = prot_output[prot_out_head] ^ prot_tx_key++;
		prot_tx_parity = 0;
		for (i = 0; i < 8; ++i)
			prot_tx_parity ^= (prot_tx_byte >> i) & 1;
		prot_tx_bit = 0;
	}
	if (prot_tx_bit == 0)
		prot_output_w(0);
	else if (prot_tx_bit <= 8)
		prot_output_w((prot_tx_byte >> (prot_tx_bit - 1)) & 1);
	else if (prot_tx_bit == 9)
		prot_output_w(prot_tx_parity);
	else
		prot_output_w(1);
	if (++prot_tx_bit == 12) {
		prot_tx_bit = -1;
		prot_out_head = (prot_out_head + 1) % PROT_OUTPUT_SIZE;
		if (--prot_out_count)
			timer_adjust(prot_tx_timer, TIME_IN_USEC(300), 0, 0);
	} else {
		timer_adjust(prot_tx_timer, TIME_IN_HZ(9600), 0, 0);
	}
}

static void prot_receive(UINT8 data)
{
	int i;

	data ^= prot_rx_key--;
	if (prot_state == PROT_BOOT_TX) {
		prot_tx_key = data;
		prot_state = PROT_BOOT_RX;
		return;
	}
	if (prot_state == PROT_BOOT_RX) {
		prot_rx_key = data;
		prot_state = PROT_COMMAND;
		return;
	}
	if (prot_state == PROT_COMMAND) {
		prot_command = data & prot_mask;
		switch (prot_command) {
		case 0x10 :
			for (i = 0; i < 20; ++i)
				prot_send(prot_config->identifier[i]);
			prot_mask = 0x31;
			break;
		case 0x20 :
			prot_send(prot_status | 0x80);
			prot_expect(PROT_AUTH, 8);
			break;
		case 0x40 :
			for (i = 0; i < 32; ++i)
				prot_send(prot_patch[i] ^ prot_session[i & 7]);
			prot_mask = 0xff;
			break;
		case 1 :
			prot_send(prot_status | 0x80);
			prot_expect(PROT_ECHO, 16);
			break;
		case 4 :
		case 8 :
			prot_send(prot_status | 0x80);
			prot_expect(PROT_EE_ADDRESS, 1);
			break;
		default :
			prot_status |= 4;
			prot_send(prot_status);
			break;
		}
		return;
	}
	prot_input[prot_in_count++] = data;
	if (prot_in_count != prot_expected)
		return;
	switch (prot_state) {
	case PROT_AUTH :
		memcpy(prot_session, prot_input, 8);
		prot_transform(prot_session);
		memcpy(prot_auth, prot_session, 8);
		for (i = 0; i < 4; ++i)
			prot_send(prot_auth[i]);
		prot_expect(PROT_AUTH_REPLY, 4);
		break;
	case PROT_AUTH_REPLY :
		if (memcmp(prot_input, prot_auth + 4, 4) == 0) {
			++prot_eeprom[127 - 2];
			prot_mask = 0x7f;
			prot_send(prot_status | 0x80);
		} else {
			++prot_eeprom[127 - 3];
			prot_status |= 8;
			prot_send(prot_status);
		}
		prot_state = PROT_COMMAND;
		break;
	case PROT_ECHO :
		for (i = 0; i < 16; ++i)
			prot_send(prot_input[i]);
		prot_state = PROT_COMMAND;
		break;
	case PROT_EE_ADDRESS :
		prot_address = data;
		prot_expect(PROT_EE_COUNT, 1);
		break;
	case PROT_EE_COUNT :
		if (prot_command == 8) {
			prot_expect(PROT_EE_WRITE, data ? data : 256);
		} else {
			int count = data ? data : 256;
			prot_send(prot_status);
			for (i = 0; i < count; ++i)
				prot_send(prot_eeprom[(prot_address + i) & 127]);
			prot_state = PROT_COMMAND;
		}
		break;
	case PROT_EE_WRITE :
		for (i = 0; i < prot_expected; ++i)
			prot_eeprom[(prot_address + i) & 127] = prot_input[i];
		prot_send(prot_status);
		prot_state = PROT_COMMAND;
		break;
	}
}

static void prot_rx_tick(int param)
{
	int line = prot_data_r();

	if (!prot_rx_bit) {
		/* reject pulses shorter than half a bit */
		if (line) {
			prot_receiving = 0;
			return;
		}
	} else if (prot_rx_bit <= 8) {
		prot_rx_byte |= line << (prot_rx_bit - 1);
		prot_rx_parity ^= line;
	} else if (prot_rx_bit == 9) {
		prot_status = (prot_status & ~1) | (prot_rx_parity ^ line);
	} else {
		prot_receiving = 0;
		if (line)
			prot_receive(prot_rx_byte);
		return;
	}
	++prot_rx_bit;
	timer_adjust(prot_rx_timer, TIME_IN_HZ(9600), 0, 0);
}

static void prot_lines_w(int reset, int data)
{
	int old_line = prot_data_r();
	int reset_asserted = reset && !prot_reset;
	int listening;

	prot_reset = reset;
	prot_host_data = data;
	if (reset_asserted)
		prot_device_reset();
	/* the host may start its reply during the final stop bit, when the PIC has already released the line */
	listening = !prot_out_count || (prot_out_count == 1 && prot_tx_bit >= 11);
	if (!reset && !prot_receiving && listening && old_line && !prot_data_r()) {
		prot_receiving = 1;
		prot_rx_bit = 0;
		prot_rx_byte = 0;
		prot_rx_parity = 0;
		/* validate the start bit halfway through */
		timer_adjust(prot_rx_timer, TIME_IN_HZ(19200), 0, 0);
	}
}

static void prot_start(const struct crystal_prot_config* config)
{
	const UINT8* flash = memory_region(REGION_USER1);
	UINT8 mask[4];
	UINT8 key[8];
	int i;

	prot_config = config;

	/* the key and the tables are XORed with the dword at the start of the table area */
	for (i = 0; i < 4; ++i)
		mask[i] = flash[BYTE4_XOR_LE(config->mask_offset + i)];
	for (i = 0; i < 8; ++i)
		key[i] = flash[BYTE4_XOR_LE(config->key_offset + i)] ^ mask[(config->key_offset + i) & 3];
	for (i = 0; i < PROT_TABLES_SIZE; ++i)
		prot_tables[i] = flash[BYTE4_XOR_LE(config->mask_offset + 0x100 + i)] ^ mask[i & 3];
	prot_make_schedule(key);
	for (i = 0; i < 4; ++i) {
		UINT8* record = &prot_patch[8 * i];
		put_u64le(record, config->records[2 * i] | ((UINT64)config->records[2 * i + 1] << 32));
		prot_encrypt(record);
	}

	prot_reset = 0;
	prot_host_data = 1;
	prot_line = 1;
	memset(prot_eeprom, 0, sizeof(prot_eeprom));
	prot_rx_timer = timer_alloc(prot_rx_tick);
	prot_tx_timer = timer_alloc(prot_tx_tick);
}

static void IntReq(int num)
{
	UINT32 IntEn = program_read_dword_32le(0x01800c08);
	UINT32 IntPend = program_read_dword_32le(0x01800c0c);
	if (IntEn & (1 << num)) {
		IntPend |= (1 << num);
		program_write_dword_32le(0x01800c0c, IntPend);
		cpunum_set_input_line(0, SE3208_INT, ASSERT_LINE);
	}
#ifdef IDLE_LOOP_SPEEDUP
	FlipCntRead = 0;
	cpunum_resume(0, SUSPEND_REASON_SPIN);
#endif
}

static READ32_HANDLER(FlipCount_r)
{
#ifdef IDLE_LOOP_SPEEDUP
	UINT32 IntPend = program_read_dword_32le(0x01800c0c);
	FlipCntRead++;
	if (FlipCntRead >= 16 && !IntPend && FlipCount != 0)
		cpunum_suspend(0, SUSPEND_REASON_SPIN, 1);
#endif
	return ((UINT32)FlipCount) << 16;
}

static WRITE32_HANDLER(FlipCount_w)
{
	if ((~mem_mask) & 0x00ff0000) {
		int fc = (data >> 16) & 0xff;
		if (fc == 1)
			FlipCount++;
		else if (fc == 0)
			FlipCount = 0;
	}
}

static READ32_HANDLER(Input_r)
{
	if (offset == 0) {
		/* the unused bits read as 1, like released buttons */
		UINT32 data = readinputport(0) | (readinputport(1) << 16) | 0xff00ff00;
		if (crystal_prize) {
			/* prize dispenser feedback of the motors driven by lamps_w() */
			data &= ~0x00400040;
			data |= (ticket_dispenser_1_r(0) & 0x80) >> 1;
			data |= (ticket_dispenser_0_r(0) & 0x80) << 15;
		}
		return data;
	} else if (offset == 1)
		return readinputport(2) | (readinputport(3) << 16) | 0xff00ff00;
	else if (offset == 2) {
		UINT8 Port4 = readinputport(4);
		if (!(Port4 & 0x10) && ((OldPort4 ^ Port4) & 0x10)) /* coin buttons trigger IRQs */
			IntReq(12);
		if (!(Port4 & 0x20) && ((OldPort4 ^ Port4) & 0x20))
			IntReq(19);
		OldPort4 = Port4;
		return /*dips*/ readinputport(5) | (Port4 << 16) | 0xff00ff00;
	}
	return 0;
}

static WRITE32_HANDLER(IntAck_w)
{
	UINT32 IntPend = program_read_dword_32le(0x01800c0c);
	if ((~mem_mask) & 0xff) {
		IntPend &= ~(1 << (data & 0x1f));
		program_write_dword_32le(0x01800c0c, IntPend);
		if (!IntPend)
			cpunum_set_input_line(0, SE3208_INT, CLEAR_LINE);
	}
	if ((~mem_mask) & 0xff00)
		IntHigh = (data >> 8) & 7;
}

static int icallback(int line)
{
	int i;
	UINT32 IntPend = program_read_dword_32le(0x01800c0c);

	for (i = 0; i < 32; ++i) {
		if (IntPend & (1 << i)) {
			return (IntHigh << 5) | i;
			break;
		}
	}
	return 0; /* This should never happen */
}

static WRITE32_HANDLER(Banksw_w)
{
	Bank = (data >> 1) & 7;
	if (Bank < memory_region_length(REGION_USER1) / 0x1000000)
		memory_set_bankptr(1, memory_region(REGION_USER1) + Bank * 0x1000000);
	else
		memory_set_bankptr(1, memory_region(REGION_USER2));
}

static void Timer0cb(int param)
{
	if (!(Timer0ctrl & 2))
		Timer0ctrl &= ~1;
	IntReq(0);
}

static WRITE32_HANDLER(Timer0_w)
{
	if (((data ^ Timer0ctrl) & 1) && (data & 1)) { /* Timer activate */
		double PD = (data >> 8) & 0xff;
		double TCV = program_read_dword_32le(0x01801404);
		double freq = cpu_clock / ((PD + 1.0) * (TCV + 1.0));

		if (Timer0ctrl & 2)
			timer_adjust(Timer0, TIME_IN_HZ(freq), 0, TIME_IN_HZ(freq));
		else
			timer_adjust(Timer0, TIME_IN_HZ(freq), 0, 0);
	}
	COMBINE_DATA(&Timer0ctrl);
}

static READ32_HANDLER(Timer0_r)
{
	return Timer0ctrl;
}

static void Timer1cb(int param)
{
	if (!(Timer1ctrl & 2))
		Timer1ctrl &= ~1;
	IntReq(1);
}

static WRITE32_HANDLER(Timer1_w)
{
	if (((data ^ Timer1ctrl) & 1) && (data & 1)) { /* Timer activate */
		double PD = (data >> 8) & 0xff;
		double TCV = program_read_dword_32le(0x0180140C);
		double freq = cpu_clock / ((PD + 1.0) * (TCV + 1.0));

		if (Timer1ctrl & 2)
			timer_adjust(Timer1, TIME_IN_HZ(freq), 0, TIME_IN_HZ(freq));
		else
			timer_adjust(Timer1, TIME_IN_HZ(freq), 0, 0);
	}
	COMBINE_DATA(&Timer1ctrl);
}

static READ32_HANDLER(Timer1_r)
{
	return Timer1ctrl;
}

static void Timer2cb(int param)
{
	if (!(Timer2ctrl & 2))
		Timer2ctrl &= ~1;
	IntReq(9);
}

static WRITE32_HANDLER(Timer2_w)
{
	if (((data ^ Timer2ctrl) & 1) && (data & 1)) { /* Timer activate */
		double PD = (data >> 8) & 0xff;
		double TCV = program_read_dword_32le(0x01801414);
		double freq = cpu_clock / ((PD + 1.0) * (TCV + 1.0));

		if (Timer2ctrl & 2)
			timer_adjust(Timer2, TIME_IN_HZ(freq), 0, TIME_IN_HZ(freq));
		else
			timer_adjust(Timer2, TIME_IN_HZ(freq), 0, 0);
	}
	COMBINE_DATA(&Timer2ctrl);
}

static READ32_HANDLER(Timer2_r)
{
	return Timer2ctrl;
}

static void Timer3cb(int param)
{
	if (!(Timer3ctrl & 2))
		Timer3ctrl &= ~1;
	IntReq(10);
}

static WRITE32_HANDLER(Timer3_w)
{
	if (((data ^ Timer3ctrl) & 1) && (data & 1)) { /* Timer activate */
		double PD = (data >> 8) & 0xff;
		double TCV = program_read_dword_32le(0x0180141C);
		double freq = cpu_clock / ((PD + 1.0) * (TCV + 1.0));

		if (Timer3ctrl & 2)
			timer_adjust(Timer3, TIME_IN_HZ(freq), 0, TIME_IN_HZ(freq));
		else
			timer_adjust(Timer3, TIME_IN_HZ(freq), 0, 0);
	}
	COMBINE_DATA(&Timer3ctrl);
}

static READ32_HANDLER(Timer3_r)
{
	return Timer3ctrl;
}

static READ32_HANDLER(FlashCmd_r)
{
	if ((FlashCmd & 0xff) == 0xff) {
		if (Bank < memory_region_length(REGION_USER1) / 0x1000000) {
			UINT32* ptr = (UINT32*)(memory_region(REGION_USER1) + Bank * 0x1000000);
			return ptr[0];
		} else
			return 0xffffffff;
	}
	if ((FlashCmd & 0xff) == 0x90) {
		if (Bank < memory_region_length(REGION_USER1) / 0x1000000)
			return 0x00180089; /* Intel 128MBit */
		else
			return 0xffffffff;
	}
	return 0;
}

static WRITE32_HANDLER(FlashCmd_w)
{
	FlashCmd = data;
}

static READ32_HANDLER(PIO_r)
{
	return PIO;
}

static WRITE32_HANDLER(PIO_w)
{
	UINT32 RST = data & 0x01000000;
	UINT32 CLK = data & 0x02000000;
	UINT32 DAT = data & 0x10000000;

	DS1302_RST(RST ? 1 : 0);
	DS1302_DAT(DAT ? 1 : 0);
	DS1302_CLK(CLK ? 1 : 0);

	COMBINE_DATA(&PIO);

	if (prot_config) {
		prot_lines_w((PIO >> 30) & 1, !((PIO >> 29) & 1));
		/* host writes update the readback without raising the PIC output interrupt */
		pic_data = prot_data_r();
	}
}

static READ32_HANDLER(PIOEDAT_r)
{
	UINT32 data = DS1302_RD() << 28;

	if (prot_config)
		data |= prot_data_r() << 29;
	return data;
}

static WRITE32_HANDLER(lamps_w)
{
	if (!crystal_prize)
		return;
	/* the two prize motors use bit 3 of the first lamp byte and bit 1 of the second */
	if ((~mem_mask) & 0x000000ff)
		ticket_dispenser_0_w(0, (data & 0x00000008) ? 0x80 : 0);
	if ((~mem_mask) & 0x00ff0000)
		ticket_dispenser_1_w(0, (data & 0x00020000) ? 0x80 : 0);
}

static READ32_HANDLER(DMA0_r)
{
	return DMA0ctrl;
}

static WRITE32_HANDLER(DMA0_w)
{
	if (((data ^ DMA0ctrl) & (1 << 10)) && (data & (1 << 10))) { /* DMAOn */
		UINT32 CTR = data;
		UINT32 SRC = program_read_dword_32le(0x01800804);
		UINT32 DST = program_read_dword_32le(0x01800808);
		UINT32 CNT = program_read_dword_32le(0x0180080C);
		int i;

		if (CTR & 0x2) { /* 32 bits */
			for (i = 0; i < CNT; ++i) {
				UINT32 v = program_read_dword_32le(SRC + i * 4);
				program_write_dword_32le(DST + i * 4, v);
			}
		} else if (CTR & 0x1) { /* 16 bits */
			for (i = 0; i < CNT; ++i) {
				UINT16 v = program_read_word_32le(SRC + i * 2);
				program_write_word_32le(DST + i * 2, v);
			}
		} else { /* 8 bits */
			for (i = 0; i < CNT; ++i) {
				UINT8 v = program_read_byte_32le(SRC + i);
				program_write_byte_32le(DST + i, v);
			}
		}
		data &= ~(1 << 10);
		program_write_dword_32le(0x0180080C, 0);
		IntReq(7);
	}
	COMBINE_DATA(&DMA0ctrl);
}

static READ32_HANDLER(DMA1_r)
{
	return DMA1ctrl;
}

static WRITE32_HANDLER(DMA1_w)
{
	if (((data ^ DMA1ctrl) & (1 << 10)) && (data & (1 << 10))) { /* DMAOn */
		UINT32 CTR = data;
		UINT32 SRC = program_read_dword_32le(0x01800814);
		UINT32 DST = program_read_dword_32le(0x01800818);
		UINT32 CNT = program_read_dword_32le(0x0180081C);
		int i;

		if (CTR & 0x2) { /* 32 bits */
			for (i = 0; i < CNT; ++i) {
				UINT32 v = program_read_dword_32le(SRC + i * 4);
				program_write_dword_32le(DST + i * 4, v);
			}
		} else if (CTR & 0x1) { /* 16 bits */
			for (i = 0; i < CNT; ++i) {
				UINT16 v = program_read_word_32le(SRC + i * 2);
				program_write_word_32le(DST + i * 2, v);
			}
		} else { /* 8 bits */
			for (i = 0; i < CNT; ++i) {
				UINT8 v = program_read_byte_32le(SRC + i);
				program_write_byte_32le(DST + i, v);
			}
		}
		data &= ~(1 << 10);
		program_write_dword_32le(0x0180081C, 0);
		IntReq(8);
	}
	COMBINE_DATA(&DMA1ctrl);
}

static ADDRESS_MAP_START(crystal_mem, ADDRESS_SPACE_PROGRAM, 32)
	AM_RANGE(0x00000000, 0x0001ffff) AM_ROM AM_WRITENOP

	AM_RANGE(0x01200000, 0x0120000f) AM_READ(Input_r)
	AM_RANGE(0x01280000, 0x01280003) AM_WRITE(Banksw_w)
	AM_RANGE(0x01320000, 0x01320003) AM_WRITE(lamps_w)
	AM_RANGE(0x01400000, 0x0140ffff) AM_RAM AM_BASE(&generic_nvram32) AM_SIZE(&generic_nvram_size)

	AM_RANGE(0x01801400, 0x01801403) AM_READ(Timer0_r) AM_WRITE(Timer0_w)
	AM_RANGE(0x01801408, 0x0180140b) AM_READ(Timer1_r) AM_WRITE(Timer1_w)
	AM_RANGE(0x01801410, 0x01801413) AM_READ(Timer2_r) AM_WRITE(Timer2_w)
	AM_RANGE(0x01801418, 0x0180141b) AM_READ(Timer3_r) AM_WRITE(Timer3_w)
	AM_RANGE(0x01802004, 0x01802007) AM_WRITE(PIO_w) AM_READ(PIO_r)
	AM_RANGE(0x01802008, 0x0180200b) AM_READ(PIOEDAT_r)

	AM_RANGE(0x01800800, 0x01800803) AM_READ(DMA0_r) AM_WRITE(DMA0_w)
	AM_RANGE(0x01800810, 0x01800813) AM_READ(DMA1_r) AM_WRITE(DMA1_w)

	AM_RANGE(0x01800c04, 0x01800c07) AM_WRITE(IntAck_w)
	AM_RANGE(0x01800000, 0x0180ffff) AM_RAM AM_BASE(&sysregs)
	/* mirror accessed by donghaer on later levels */
	AM_RANGE(0x02000000, 0x027fffff) AM_MIRROR(0x00800000) AM_RAM AM_BASE(&workram)

	AM_RANGE(0x030000a4, 0x030000a7) AM_READ(FlipCount_r) AM_WRITE(FlipCount_w)

	AM_RANGE(0x03000000, 0x0300ffff) AM_RAM AM_BASE(&vidregs)
	AM_RANGE(0x03800000, 0x03ffffff) AM_RAM AM_BASE(&textureram)
	AM_RANGE(0x04000000, 0x047fffff) AM_RAM AM_BASE(&frameram)
	AM_RANGE(0x04800000, 0x04800fff) AM_READ(VR0_Snd_Read) AM_WRITE(VR0_Snd_Write)

	AM_RANGE(0x05000000, 0x05000003) AM_READ(FlashCmd_r) AM_WRITE(FlashCmd_w)
	AM_RANGE(0x05000000, 0x05ffffff) AM_READ(MRA32_BANK1)

	AM_RANGE(0x44414F4C, 0x44414F7F) AM_RAM AM_BASE(&ResetPatch)

ADDRESS_MAP_END

static void PatchReset(void)
{
	/*
	 * The test menu reset routine seems buggy
	 * it reads the reset vector from 0x02000000 but it should be
	 * read from 0x00000000. At 0x2000000 there is the bios signature
	 * "LOADED VER....", so it jumps to "LOAD" in hex (0x44414F4C)
	 * I'll add some code there that makes the game stay in a loop
	 * reading the flip register so the idle skip works
	 */

/*
 * Loop1:
 *     LDI 1,%R2
 *     LDI     0x30000a6,%R1
 *     STS %R2,(%R1,0x0)
 *
 * loop:
 *     LDI 0x30000a6,%R1
 *     LDSU    (%R1,0x0),%R2
 *     CMP     %R2,0x0000
 *     JNZ loop
 *
 *     JMP Loop1
 */

#if 1
	static const UINT32 Patch[] =
	{
		0x40c0ea01,
		0xe906400a,
		0x40c02a20,
		0xe906400a,
		0xa1d03a20,
		0xdef4d4fa
	};

	memcpy(ResetPatch, Patch, sizeof(Patch));
#else
	static const UINT8 Patch[] =
	{
		0x01, 0xEA, 0xC0, 0x40, 0x0A, 0x40, 0x06, 0xE9,
		0x20, 0x2A, 0xC0, 0x40, 0x0A, 0x40, 0x06, 0xE9,
		0x20, 0x3A, 0xD0, 0xA1, 0xFA, 0xD4, 0xF4, 0xDE
	};

	memcpy(ResetPatch, Patch, sizeof(Patch));
#endif
}

static MACHINE_RESET(crystal)
{
	cpu_clock = Machine->drv->cpu[0].cpu_clock;
	memset(sysregs, 0, 0x10000);
	memset(vidregs, 0, 0x10000);
	FlipCount = 0;
	IntHigh = 0;
	cpunum_set_irq_callback(0, icallback);
	Bank = 0;
	memory_set_bankptr(1, memory_region(REGION_USER1) + 0);
	FlashCmd = 0xff;
	OldPort4 = 0;

	DMA0ctrl = 0;
	DMA1ctrl = 0;

	Timer0ctrl = 0;
	Timer1ctrl = 0;
	Timer2ctrl = 0;
	Timer3ctrl = 0;

	Timer0 = timer_alloc(Timer0cb);
	timer_adjust(Timer0, TIME_NEVER, 0, 0);

	Timer1 = timer_alloc(Timer1cb);
	timer_adjust(Timer1, TIME_NEVER, 0, 0);

	Timer2 = timer_alloc(Timer2cb);
	timer_adjust(Timer2, TIME_NEVER, 0, 0);

	Timer3 = timer_alloc(Timer3cb);
	timer_adjust(Timer3, TIME_NEVER, 0, 0);

	VR0_Snd_Set_Areas(textureram, frameram);
#ifdef IDLE_LOOP_SPEEDUP
	FlipCntRead = 0;
#endif

	pic_data = 1;
	if (prot_config)
		prot_device_reset();

	PatchReset();
}

static VIDEO_START(crystal)
{
	return 0;
}

static void plot_pixel_rgb(mame_bitmap* bitmap, int x, int y, int color)
{
	/* 565 to 555 */
	color = (color & 0x1f) | ((color >> 1) & 0x7fe0);
	if (Machine->color_depth == 32) {
		UINT32 cb = (color & 0x1f) << 3;
		UINT32 cg = (color & 0x3e0) >> 2;
		UINT32 cr = (color & 0x7c00) >> 7;
		((UINT32*)bitmap->line[y])[x] = cb | (cg << 8) | (cr << 16);
	} else {
		((UINT16*)bitmap->line[y])[x] = color;
	}
}

static UINT16 GetVidReg(UINT16 reg)
{
	return program_read_word_32le(0x03000000 + reg);
}

static void SetVidReg(UINT16 reg, UINT16 val)
{
	program_write_word_32le(0x03000000 + reg, val);
}

static VIDEO_UPDATE(crystal)
{
	int DoFlip;

	UINT32 B0 = 0x0;
	UINT32 B1 = (GetVidReg(0x90) & 0x8000) ? 0x400000 : 0x100000;
	UINT16* Front, * Back;
	UINT16* Visible, * DrawDest;
	UINT16* srcline;
	int x, y;
	UINT16 head, tail;

	if (GetVidReg(0x8e) & 1) {
		Front = (UINT16*)(frameram + B1 / 4);
		Back = (UINT16*)(frameram + B0 / 4);
	} else {
		Front = (UINT16*)(frameram + B0 / 4);
		Back = (UINT16*)(frameram + B1 / 4);
	}

	Visible = (UINT16*)Front;
	DrawDest = (UINT16*)frameram;

	if (GetVidReg(0x8c) & 0x80)
		DrawDest = Front;
	else
		DrawDest = Back;

	srcline = (UINT16*)DrawDest;

	DoFlip = 0;
	head = GetVidReg(0x82);
	tail = GetVidReg(0x80);
	while ((head & 0x7ff) != (tail & 0x7ff)) {
		DoFlip = ProcessPacket(0x03800000 + head * 64, DrawDest, (UINT8*)textureram);
		head++;
		head &= 0x7ff;
		if (DoFlip)
			break;
	}

	if (DoFlip)
		SetVidReg(0x8e, GetVidReg(0x8e) ^ 1);

	srcline = (UINT16*)Visible;
	for (y = cliprect->min_y; y <= cliprect->max_y; y++)
		for (x = cliprect->min_x; x <= cliprect->max_x; x++)
			plot_pixel_rgb(bitmap, x, y, srcline[y * 1024 + x]);

}

VIDEO_EOF(crystal)
{
	UINT16 head, tail;
	int DoFlip = 0;

	head = GetVidReg(0x82);
	tail = GetVidReg(0x80);
	while ((head & 0x7ff) != (tail & 0x7ff)) {
		UINT16 Packet0 = program_read_word_32le(0x03800000 + head * 64);
		if (Packet0 & 0x81)
			DoFlip = 1;
		head++;
		head &= 0x7ff;
		if (DoFlip)
			break;
	}
	SetVidReg(0x82, head);
	if (DoFlip) {
		if (FlipCount)
			FlipCount--;

	}
}

static INTERRUPT_GEN(crystal_interrupt)
{
	IntReq(24); /* VRender0 VBlank */
}

INPUT_PORTS_START(crystal)
	PORT_START_TAG("P12_BUTTONS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(2)

	PORT_START_TAG("P12_DIR")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_PLAYER(1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_PLAYER(1)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_PLAYER(1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_PLAYER(2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_PLAYER(1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_PLAYER(2)

	PORT_START_TAG("P34_BUTTONS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(4)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(4)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(4)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(3)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_BUTTON4) PORT_PLAYER(4)

	PORT_START_TAG("P34_DIR")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_PLAYER(3)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_JOYSTICK_UP) PORT_PLAYER(4)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_PLAYER(3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_JOYSTICK_DOWN) PORT_PLAYER(4)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_PLAYER(3)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_JOYSTICK_LEFT) PORT_PLAYER(4)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_PLAYER(3)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_JOYSTICK_RIGHT) PORT_PLAYER(4)

	PORT_START_TAG("SYSTEM")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_START3)
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_START4)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_SERVICE) PORT_NAME(DEF_STR(Test)) PORT_CODE(KEYCODE_F2)

	PORT_START_TAG("DSW")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Pause))
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, DEF_STR(Free_Play))
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, DEF_STR(Unknown))
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Unknown))
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, DEF_STR(Unknown))
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, DEF_STR(Unknown))
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, DEF_STR(Unknown))
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Test))
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))

INPUT_PORTS_END

INPUT_PORTS_START(topbladv)
	PORT_INCLUDE(crystal)
	PORT_MODIFY("P12_BUTTONS")
	PORT_BIT(0xf0, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P34_BUTTONS")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("P34_DIR")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_MODIFY("SYSTEM")
	PORT_BIT(0x0c, IP_ACTIVE_LOW, IPT_UNUSED)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_SERVICE_NO_TOGGLE(0x40, IP_ACTIVE_LOW)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_SERVICE1)
INPUT_PORTS_END

INPUT_PORTS_START(urachamu)
	PORT_INCLUDE(crystal)
	PORT_MODIFY("P12_BUTTONS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2) PORT_NAME("P2 Blue")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2) PORT_NAME("P2 Yellow")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2) PORT_NAME("P2 Red")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START2)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_MODIFY("P12_DIR")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1) PORT_NAME("P1 Blue")
	PORT_BIT(0x02, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(3) PORT_NAME("P3 Blue")
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1) PORT_NAME("P1 Yellow")
	PORT_BIT(0x08, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(3) PORT_NAME("P3 Yellow")
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1) PORT_NAME("P1 Red")
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(3) PORT_NAME("P3 Red")
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_START1)
	PORT_BIT(0x80, IP_ACTIVE_LOW, IPT_START3)
	PORT_MODIFY("P34_BUTTONS")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_MODIFY("P34_DIR")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_MODIFY("SYSTEM")
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNKNOWN)
INPUT_PORTS_END

INPUT_PORTS_START(maldaiza)
	/* the three buttons also join/select, there are no separate start buttons */
	PORT_START_TAG("P12_BUTTONS")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(2)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(2)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(2)
	PORT_BIT(0xaa, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_SPECIAL) /* prize 1 */

	PORT_START_TAG("P12_DIR")
	PORT_BIT(0x01, IP_ACTIVE_LOW, IPT_BUTTON1) PORT_PLAYER(1)
	PORT_BIT(0x04, IP_ACTIVE_LOW, IPT_BUTTON2) PORT_PLAYER(1)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_BUTTON3) PORT_PLAYER(1)
	PORT_BIT(0xaa, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_SPECIAL) /* prize 0 */

	PORT_START_TAG("P34_BUTTONS")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("P34_DIR")
	PORT_BIT(0xff, IP_ACTIVE_LOW, IPT_UNKNOWN)

	PORT_START_TAG("SYSTEM")
	PORT_BIT(0x0f, IP_ACTIVE_LOW, IPT_UNKNOWN)
	PORT_BIT(0x10, IP_ACTIVE_LOW, IPT_COIN1)
	PORT_BIT(0x20, IP_ACTIVE_LOW, IPT_COIN2)
	PORT_BIT(0x40, IP_ACTIVE_LOW, IPT_SERVICE1)
	PORT_SERVICE_NO_TOGGLE(0x80, IP_ACTIVE_LOW)

	/* coinage, demo sound, race length and prize probability are set in the service menu */
	PORT_START_TAG("DSW")
	PORT_DIPNAME(0x01, 0x01, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:1")
	PORT_DIPSETTING(0x01, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x02, 0x02, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:2")
	PORT_DIPSETTING(0x02, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x04, 0x04, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:3")
	PORT_DIPSETTING(0x04, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x08, 0x08, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:4")
	PORT_DIPSETTING(0x08, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x10, 0x10, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:5")
	PORT_DIPSETTING(0x10, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x20, 0x20, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:6")
	PORT_DIPSETTING(0x20, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x40, 0x40, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:7")
	PORT_DIPSETTING(0x40, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
	PORT_DIPNAME(0x80, 0x80, DEF_STR(Unknown)) PORT_DIPLOCATION("DSW:8")
	PORT_DIPSETTING(0x80, DEF_STR(Off))
	PORT_DIPSETTING(0x00, DEF_STR(On))
INPUT_PORTS_END

static NVRAM_HANDLER(crystal)
{
	if (read_or_write)
		mame_fwrite(file, generic_nvram32, generic_nvram_size);
	else if (file)
		mame_fread(file, generic_nvram32, generic_nvram_size);
	else if (memory_region(REGION_USER3) && memory_region_length(REGION_USER3) == generic_nvram_size)
		memcpy(generic_nvram32, memory_region(REGION_USER3), generic_nvram_size);
	else
		memset(generic_nvram32, 0xff, generic_nvram_size); /* donghaer and maldaiza need it to create valid defaults */
}

static struct VR0Interface vr0_interface =
{
	0x04800000
};

static MACHINE_DRIVER_START(crystal)
	MDRV_CPU_ADD_TAG("main", SE3208, 43000000)
	MDRV_CPU_PROGRAM_MAP(crystal_mem, 0)
	MDRV_CPU_VBLANK_INT(crystal_interrupt, 1)

	MDRV_FRAMES_PER_SECOND(60)
	MDRV_VBLANK_DURATION(DEFAULT_60HZ_VBLANK_DURATION)

	MDRV_MACHINE_RESET(crystal)

	MDRV_NVRAM_HANDLER(crystal)

	MDRV_VIDEO_ATTRIBUTES(VIDEO_TYPE_RASTER | VIDEO_RGB_DIRECT)
	MDRV_SCREEN_SIZE(320, 240)
	MDRV_VISIBLE_AREA(0, 319, 0, 239)
	MDRV_PALETTE_LENGTH(8192)

	MDRV_VIDEO_START(crystal)
	MDRV_VIDEO_UPDATE(crystal)
	MDRV_VIDEO_EOF(crystal)

	MDRV_SPEAKER_STANDARD_STEREO("left", "right")

	MDRV_SOUND_ADD(VRENDER0, 0)
	MDRV_SOUND_CONFIG(vr0_interface)
	MDRV_SOUND_ROUTE(0, "left", 1.0)
	MDRV_SOUND_ROUTE(1, "right", 1.0)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(crystal_360)
	MDRV_IMPORT_FROM(crystal)
	MDRV_SCREEN_SIZE(360, 240)
	MDRV_VISIBLE_AREA(0, 359, 0, 239)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(maldaiza)
	MDRV_IMPORT_FROM(crystal)
	/* the game programs the PLL with 0x573c */
	MDRV_CPU_REPLACE("main", SE3208, 14318180 * (87 + 8) / (15 + 2) / 2)
MACHINE_DRIVER_END

static MACHINE_DRIVER_START(crystal_640)
	MDRV_IMPORT_FROM(crystal)
	MDRV_SCREEN_SIZE(640, 480)
	MDRV_VISIBLE_AREA(0, 639, 0, 479)
MACHINE_DRIVER_END

ROM_START(crysbios)
	ROM_REGION(0x20000, REGION_CPU1, 0) /* bios */
	ROM_LOAD("mx27l1000.u14", 0x000000, 0x020000, CRC(BEFF39A9) SHA1(b6f6dda58d9c82273f9422c1bd623411e58982cb))
	ROM_REGION32_LE(0x1000000, REGION_USER1, ROMREGION_ERASEFF)
	ROM_REGION(0x1000000, REGION_USER2, ROMREGION_ERASEFF)
ROM_END

ROM_START(crysking)
	ROM_REGION(0x20000, REGION_CPU1, 0) /* bios */
	ROM_LOAD("mx27l1000.u14", 0x000000, 0x020000, CRC(BEFF39A9) SHA1(b6f6dda58d9c82273f9422c1bd623411e58982cb))

	ROM_REGION32_LE(0x3000000, REGION_USER1, 0) /* Flash */
	ROM_LOAD("bcsv0004f01.u1", 0x0000000, 0x1000000, CRC(8FEFF120) SHA1(2ea42fa893bff845b5b855e2556789f8354e9066))
	ROM_LOAD("bcsv0004f02.u2", 0x1000000, 0x1000000, CRC(0E799845) SHA1(419674ce043cb1efb18303f4cb7fdbbae642ee39))
	ROM_LOAD("bcsv0004f03.u3", 0x2000000, 0x1000000, CRC(659E2D17) SHA1(342c98f3f695ef4dea8b533612451c4d2fb58809))

	ROM_REGION(0x1000000, REGION_USER2, 0) /* Unmapped flash */
	ROM_FILL(0, 0x1000000, 0xff)
ROM_END

ROM_START(evosocc)
	ROM_REGION(0x20000, REGION_CPU1, 0) /* bios */
	ROM_LOAD("mx27l1000.u14", 0x000000, 0x020000, CRC(BEFF39A9) SHA1(b6f6dda58d9c82273f9422c1bd623411e58982cb))

	ROM_REGION32_LE(0x3000000, REGION_USER1, 0) /* Flash */
	ROM_LOAD("bcsv0001u01", 0x0000000, 0x1000000, CRC(2581A0EA) SHA1(ee483ac60a3ed00a21cb515974cec4af19916a7d))
	ROM_LOAD("bcsv0001u02", 0x1000000, 0x1000000, CRC(47EF1794) SHA1(f573706c17d1342b9b7aed9b40b8b648f0bf58db))
	ROM_LOAD("bcsv0001u03", 0x2000000, 0x1000000, CRC(F396A2EC) SHA1(f305eb10856fb5d4c229a6b09d6a2fb21b24ce66))

	ROM_REGION(0x1000000, REGION_USER2, 0) /* Unmapped flash */
	ROM_FILL(0, 0x1000000, 0xff)
ROM_END

ROM_START(urachamu)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("mx27l1000.u14", 0x000000, 0x020000, CRC(beff39a9) SHA1(b6f6dda58d9c82273f9422c1bd623411e58982cb))
	ROM_REGION32_LE(0x4000000, REGION_USER1, 0)
	ROM_LOAD("u1", 0x0000000, 0x1000000, CRC(f341d6fc) SHA1(23ecd9f3e5e20fc2a293cc735c8c4d60d01b68c0))
	ROM_LOAD("u2", 0x1000000, 0x1000000, CRC(ad81d61f) SHA1(5872c1d96e25d1b2a1b8a35c8ff163d67cfdabe4))
	ROM_LOAD("u3", 0x2000000, 0x1000000, CRC(3c7e32a4) SHA1(8a26e745eccc00a2c622062c8ad027781dfc1969))
	ROM_LOAD("u4", 0x3000000, 0x1000000, CRC(c5505627) SHA1(5229f435b4cf218d50ae4a4ae65a6ae13d7b7080))
	ROM_REGION(0x1000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_REGION(0x10000, REGION_USER3, 0)
	ROM_LOAD("nvram", 0, 0x10000, CRC(66df826d) SHA1(09260b76cb17082c841e7e37b89cb076e54ffb8d))
ROM_END

ROM_START(donghaer)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("mx27l1000.u14", 0x000000, 0x020000, CRC(beff39a9) SHA1(b6f6dda58d9c82273f9422c1bd623411e58982cb))
	ROM_REGION32_LE(0x2000000, REGION_USER1, 0)
	ROM_LOAD("u1", 0x0000000, 0x1000000, CRC(61217ad7) SHA1(2593f1356aa850f4f9aa5d00bec822aa59c59224))
	ROM_LOAD("u2", 0x1000000, 0x1000000, CRC(6d82f1a5) SHA1(036bd45f0daac1ffeaa5ad9774fc1b56e3c75ff9))
	ROM_REGION(0x1000000, REGION_USER2, ROMREGION_ERASEFF)
ROM_END

ROM_START(topbladv)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("mx27l1000.u14", 0x000000, 0x020000, CRC(beff39a9) SHA1(b6f6dda58d9c82273f9422c1bd623411e58982cb))
	ROM_REGION32_LE(0x1000000, REGION_USER1, 0)
	ROM_LOAD("flash.u1", 0x0000000, 0x1000000, CRC(bd23f640) SHA1(1d22aa2c828642bb7c1dfea4e13f777f95acc701))
	ROM_REGION(0x1000000, REGION_USER2, ROMREGION_ERASEFF)
	ROM_REGION(0x4300, REGION_USER3, 0)
	ROM_LOAD("top_blade_v_pic16c727.bin", 0x0000, 0x4300, CRC(9cdea57b) SHA1(884156085f9e780cdf719aedc2e8a0fd5983613b))
ROM_END

ROM_START(maldaiza)
	ROM_REGION(0x20000, REGION_CPU1, 0)
	ROM_LOAD("mx27l1000.u14", 0x000000, 0x020000, CRC(beff39a9) SHA1(b6f6dda58d9c82273f9422c1bd623411e58982cb))
	ROM_REGION32_LE(0x2000000, REGION_USER1, 0)
	ROM_LOAD("u1", 0x0000000, 0x1000000, CRC(f484d12b) SHA1(29641cda9138b5bf02c2ece34f8289385fd2ba29))
	ROM_LOAD("u2", 0x1000000, 0x1000000, CRC(86175ebf) SHA1(c1800f7339dafd3ec6c0302eebc8406582a46b04))
	ROM_REGION(0x1000000, REGION_USER2, ROMREGION_ERASEFF)
ROM_END

DRIVER_INIT(crysking)
{
	UINT16* Rom = (UINT16*)memory_region(REGION_USER1);

	/* patch the data feed by the protection */

	Rom[WORD_XOR_LE(0x7bb6 / 2)] = 0xDF01;
	Rom[WORD_XOR_LE(0x7bb8 / 2)] = 0x9C00;

	Rom[WORD_XOR_LE(0x976a / 2)] = 0x901C;
	Rom[WORD_XOR_LE(0x976c / 2)] = 0x9001;

	Rom[WORD_XOR_LE(0x8096 / 2)] = 0x90FC;
	Rom[WORD_XOR_LE(0x8098 / 2)] = 0x9001;

	Rom[WORD_XOR_LE(0x8a52 / 2)] = 0x4000; /* NOP */
	Rom[WORD_XOR_LE(0x8a54 / 2)] = 0x403c; /* NOP */
}

DRIVER_INIT(evosocc)
{
	UINT16* Rom = (UINT16*)memory_region(REGION_USER1);
	Rom += 0x1000000 * 2 / 2;

	Rom[WORD_XOR_LE(0x97388E / 2)] = 0x90FC; /* PUSH R2..R7 */
	Rom[WORD_XOR_LE(0x973890 / 2)] = 0x9001; /* PUSH R0 */

	Rom[WORD_XOR_LE(0x971058 / 2)] = 0x907C; /* PUSH R2..R6 */
	Rom[WORD_XOR_LE(0x971060 / 2)] = 0x9001; /* PUSH R0 */

	Rom[WORD_XOR_LE(0x978036 / 2)] = 0x900C; /* PUSH R2-R3 */
	Rom[WORD_XOR_LE(0x978038 / 2)] = 0x8303; /* LD    (%SP,0xC),R3 */

	Rom[WORD_XOR_LE(0x974ED0 / 2)] = 0x90FC; /* PUSH R7-R6-R5-R4-R3-R2 */
	Rom[WORD_XOR_LE(0x974ED2 / 2)] = 0x9001; /* PUSH R0 */
}

DRIVER_INIT(topbladv)
{
	UINT16* Rom = (UINT16*)memory_region(REGION_USER1);
	Rom[WORD_XOR_LE(0x12d7a / 2)] = 0x90fc;
	Rom[WORD_XOR_LE(0x12d7c / 2)] = 0x9001;
	Rom[WORD_XOR_LE(0x18880 / 2)] = 0x9004;
	Rom[WORD_XOR_LE(0x18882 / 2)] = 0x9001;
	Rom[WORD_XOR_LE(0x2fe18 / 2)] = 0x9001;
	Rom[WORD_XOR_LE(0x2fe1a / 2)] = 0x9200;
	Rom[WORD_XOR_LE(0x2ed44 / 2)] = 0xdfe9;
	Rom[WORD_XOR_LE(0x2ed46 / 2)] = 0xc3c2;
}

/* reconstructed PIC response records, the host applies them to its own RAM */
static const struct crystal_prot_config donghaer_prot = {
	0x00003590, 0x000031c0, "Danbi System HERONG",
	{ 0x02012c42, 0x82029004, 0x02012cd4, 0x92009001, 0x0201a13e, 0x40819004, 0x02029110, 0x9001900c }
};

static const struct crystal_prot_config maldaiza_prot = {
	0x00002e4c, 0x00002a7c, "Danbi System RUN H.",
	{ 0x020196f6, 0x82029004, 0x0201976c, 0x401a4000, 0x0201bf54, 0x4080900c, 0x020194a2, 0x90019004 }
};

DRIVER_INIT(donghaer)
{
	prot_start(&donghaer_prot);
}

DRIVER_INIT(maldaiza)
{
	prot_start(&maldaiza_prot);
	/* the half-second mechanical delay of the prize dispensers is estimated */
	ticket_dispenser_init(500, TICKET_MOTOR_ACTIVE_HIGH, TICKET_STATUS_ACTIVE_HIGH);
	crystal_prize = 1;
}

GAME(2001, crysbios, 0, crystal, crystal, 0, ROT0, "BrezzaSoft", "Crystal System BIOS", NOT_A_DRIVER)
GAME(2001, crysking, crysbios, crystal, crystal, crysking, ROT0, "BrezzaSoft", "The Crystal of Kings", 0)
GAME(2001, evosocc, crysbios, crystal, crystal, evosocc, ROT0, "Evoga / BrezzaSoft", "Evolution Soccer", 0)
GAME(2001, donghaer, crysbios, crystal, crystal, donghaer, ROT0, "Danbi", "Donggul Donggul Haerong", 0)
GAME(2002, urachamu, crysbios, crystal_640, urachamu, 0, ROT0, "GamToU", "Urachacha Mudaeri (Korea)", 0)
GAME(2003, topbladv, crysbios, crystal_360, topbladv, topbladv, ROT0, "Sonokong / Expotato", "Top Blade V", 0)
GAME(2002, maldaiza, crysbios, maldaiza, maldaiza, maldaiza, ROT0, "GamToU", "Maldaliza!", 0)

