// license:BSD-3-Clause
// copyright-holders:ElSemi, kingshriek, Deunan Knute, R. Belmont
/*
 * Sega/Yamaha AICA emulation
 * By ElSemi, kingshriek, Deunan Knute, and R. Belmont
 *
 * This is effectively a 64-voice SCSP, with the following differences:
 * - No FM mode
 * - A third sample format (ADPCM) has been added
 * - Some minor other tweeks (no EGHOLD, slighly more capable DSP)
 */

/*
 * Differences from MAME:
 * The MAME 0.162 AICA uses the legacy sound stream and timer interfaces.
 * The driver connects shared sound RAM and interrupt callbacks explicitly.
 * The MIDI port has the output, the status flags and the interrupts of
 * Flycast, for the drive boards of the NAOMI racing games.
 * Two chips are supported, and the external inputs of one can be the outputs
 * of the other, for the sound boards of the Hikaru.
 */

#include <math.h>
#include "driver.h"
#include "streams.h"
#include "aica.h"
#include "aicadsp.h"

enum AICA_STATE { AICA_ATTACK, AICA_DECAY1, AICA_DECAY2, AICA_RELEASE };

struct AICA_LFO_t {
	unsigned short phase;
	UINT32 phase_step;
	int* table;
	int* scale;
};

struct AICA_EG_t {
	int volume;
	int state; /* AICA_STATE */
	int step;
	/* step vals */
	int AR; /* Attack */
	int D1R; /* Decay1 */
	int D2R; /* Decay2 */
	int RR; /* Release */

	int DL; /* Decay level */
	UINT8 LPLINK;
};

struct AICA_SLOT {
	union {
		UINT16 data[0x40]; /* only 0x1a bytes used */
		UINT8 datab[0x80];
	} udata;
	UINT8 active; /* this slot is currently playing */
	UINT8* base; /* samples base address */
	UINT32 prv_addr; /* previous play address (for ADPCM) */
	UINT32 cur_addr; /* current play address (24.8) */
	UINT32 nxt_addr; /* next play address */
	UINT32 step; /* pitch step (24.8) */
	UINT8 Backwards; /* the wave is playing backwards */
	struct AICA_EG_t EG; /* Envelope */
	struct AICA_LFO_t PLFO; /* Phase LFO */
	struct AICA_LFO_t ALFO; /* Amplitude LFO */
	int slot;
	int cur_sample; /* current ADPCM sample */
	int cur_quant; /* current ADPCM step */
	int curstep;
	int cur_lpquant, cur_lpsample, cur_lpstep;
	UINT8* adbase, * adlpbase;
	UINT32 adbase_offset; /* adbase in the save states */
	UINT8 lpend;
};

#define MIDI_STACK_SIZE 64
#define AICA_NO_ADBASE 0xffffffff /* adbase not set */

struct aica_state {
	union {
		UINT16 data[0xc0 / 2];
		UINT8 datab[0xc0];
	} udata;

	UINT16 IRQL, IRQR;
	UINT16 EFSPAN[0x48];
	struct AICA_SLOT Slots[64];
	signed short RINGBUF[64];
	unsigned char BUFPTR;
	unsigned char* AICARAM;
	UINT32 AICARAM_LENGTH, RAM_MASK, RAM_MASK16;
	sound_stream* stream;

	UINT32 IrqTimA;
	UINT32 IrqTimBC;
	UINT32 IrqMidi;

	UINT8 MidiStack[MIDI_STACK_SIZE];
	UINT8 MidiW, MidiR;
	void (*midi_output)(UINT8 data);

	int LPANTABLE[0x20000];
	int RPANTABLE[0x20000];

	int TimPris[3];
	int TimCnt[3];

	UINT16 mcieb, mcipd;

	/* timers */
	mame_timer* timerA, * timerB, * timerC;

	/* DMA stuff */
	struct {
		UINT32 dmea;
		UINT16 drga;
		UINT16 dlg;
		UINT8 dgate;
		UINT8 ddir;
	} dma;

	int ARTABLE[64], DRTABLE[64];

	struct AICADSP DSP;

	stream_sample_t* bufferl;
	stream_sample_t* bufferr;
	stream_sample_t** external; /* the two external inputs, 0 if not connected */

	signed short* RBUFDST; /* this points to where the sample will be stored in the RingBuf */
	INT32 EG_TABLE[0x400];
	int PLFO_TRI[256], PLFO_SQR[256], PLFO_SAW[256], PLFO_NOI[256];
	int ALFO_TRI[256], ALFO_SQR[256], ALFO_SAW[256], ALFO_NOI[256];
	int PSCALES[8][256];
	int ASCALES[8][256];
	struct aica_interface intf;
};

static unsigned char DecodeSCI(struct aica_state* chip, unsigned char irq);
static void ResetInterrupts(struct aica_state* chip);
static void CheckPendingIRQ(struct aica_state* chip);
static void CheckPendingIRQ_SH4(struct aica_state* chip);
static int Get_AR(struct aica_state* chip, int base, int R);
static int Get_DR(struct aica_state* chip, int base, int R);
static int Get_RR(struct aica_state* chip, int base, int R);
static void Compute_EG(struct aica_state* chip, struct AICA_SLOT* slot);
static int EG_Update(struct aica_state* chip, struct AICA_SLOT* slot);
static UINT32 Step(struct aica_state* chip, struct AICA_SLOT* slot);
static void Compute_LFO(struct aica_state* chip, struct AICA_SLOT* slot);
static void InitADPCM(struct aica_state* chip, int* PrevSignal, int* PrevQuant);
static signed short DecodeADPCM(struct aica_state* chip, int* PrevSignal, unsigned char Delta, int* PrevQuant);
static void StartSlot(struct aica_state* chip, struct AICA_SLOT* slot);
static void StopSlot(struct aica_state* chip, struct AICA_SLOT* slot, int keyoff);
static void Init(struct aica_state* chip);
static void UpdateSlotReg(struct aica_state* chip, int s, int r);
static void UpdateReg(struct aica_state* chip, int reg);
static void UpdateSlotRegR(struct aica_state* chip, int slot, int reg);
static void UpdateRegR(struct aica_state* chip, int reg);
static void w16(struct aica_state* chip, unsigned int addr, unsigned short val);
static unsigned short r16(struct aica_state* chip, unsigned int addr);
static void TimersAddTicks(struct aica_state* chip, int ticks);
static INT32 UpdateSlot(struct aica_state* chip, struct AICA_SLOT* slot);
static void DoMasterSamples(struct aica_state* chip, int nsamples);
static void aica_exec_dma(struct aica_state* chip);
static void AICALFO_Init(struct aica_state* chip);
static signed int AICAPLFO_Step(struct aica_state* chip, struct AICA_LFO_t* LFO);
static signed int AICAALFO_Step(struct aica_state* chip, struct AICA_LFO_t* LFO);
static void AICALFO_ComputeStep(struct aica_state* chip, struct AICA_LFO_t* LFO, UINT32 LFOF, UINT32 LFOWS, UINT32 LFOS, int ALFO);

#define ICLIP16(x) (x < -32768) ? -32768 : ((x > 32767) ? 32767 : x)

#define SHIFT 12
#define FIX(v) ((UINT32)((float)(1 << SHIFT) * (v)))

#define EG_SHIFT 16
#define LFO_SHIFT 8

#define LFIX(v) ((unsigned int)((float)(1 << LFO_SHIFT) * (v)))

/* Convert DB to multiply amplitude */
#define DB(v) LFIX(powf(10.0f, v / 20.0f))

/* Convert cents to step increment */
#define CENTS(v) LFIX(powf(2.0f, v / 1200.0f))

/*
 * AICA features 64 programmable slots
 * that can generate PCM and ADPCM (from ROM/RAM) sound
 */

/* SLOT PARAMETERS */
#define KEYONEX(slot) ((slot->udata.data[0x0] >> 0x0) & 0x8000)
#define KEYONB(slot) ((slot->udata.data[0x0] >> 0x0) & 0x4000)
#define SSCTL(slot) ((slot->udata.data[0x0] >> 0xA) & 0x0001)
#define LPCTL(slot) ((slot->udata.data[0x0] >> 0x9) & 0x0001)
#define PCMS(slot) ((slot->udata.data[0x0] >> 0x7) & 0x0003)

#define SA(slot) (((slot->udata.data[0x0] & 0x7F) << 16) | (slot->udata.data[0x4 / 2]))

#define LSA(slot) (slot->udata.data[0x8 / 2])

#define LEA(slot) (slot->udata.data[0xc / 2])

#define D2R(slot) ((slot->udata.data[0x10 / 2] >> 0xB) & 0x001F)
#define D1R(slot) ((slot->udata.data[0x10 / 2] >> 0x6) & 0x001F)
#define AR(slot) ((slot->udata.data[0x10 / 2] >> 0x0) & 0x001F)

#define LPSLNK(slot) ((slot->udata.data[0x14 / 2] >> 0x0) & 0x4000)
#define KRS(slot) ((slot->udata.data[0x14 / 2] >> 0xA) & 0x000F)
#define DL(slot) ((slot->udata.data[0x14 / 2] >> 0x5) & 0x001F)
#define RR(slot) ((slot->udata.data[0x14 / 2] >> 0x0) & 0x001F)

#define TL(slot) ((slot->udata.data[0x28 / 2] >> 0x8) & 0x00FF)

#define OCT(slot) ((slot->udata.data[0x18 / 2] >> 0xB) & 0x000F)
#define FNS(slot) ((slot->udata.data[0x18 / 2] >> 0x0) & 0x03FF)

#define LFORE(slot) ((slot->udata.data[0x1c / 2] >> 0x0) & 0x8000)
#define LFOF(slot) ((slot->udata.data[0x1c / 2] >> 0xA) & 0x001F)
#define PLFOWS(slot) ((slot->udata.data[0x1c / 2] >> 0x8) & 0x0003)
#define PLFOS(slot) ((slot->udata.data[0x1c / 2] >> 0x5) & 0x0007)
#define ALFOWS(slot) ((slot->udata.data[0x1c / 2] >> 0x3) & 0x0003)
#define ALFOS(slot) ((slot->udata.data[0x1c / 2] >> 0x0) & 0x0007)

#define ISEL(slot) ((slot->udata.data[0x20 / 2] >> 0x0) & 0x000F)
#define IMXL(slot) ((slot->udata.data[0x20 / 2] >> 0x4) & 0x000F)

#define DISDL(slot) ((slot->udata.data[0x24 / 2] >> 0x8) & 0x000F)
#define DIPAN(slot) ((slot->udata.data[0x24 / 2] >> 0x0) & 0x001F)

#define EFSDL(slot) ((chip->EFSPAN[(slot) * 4] >> 8) & 0x000f)
#define EFPAN(slot) ((chip->EFSPAN[(slot) * 4] >> 0) & 0x001f)

/* Envelope times in ms */
static const double ARTimes[64] = { 100000 /*infinity*/, 100000 /*infinity*/, 8100.0, 6900.0, 6000.0, 4800.0, 4000.0, 3400.0, 3000.0, 2400.0, 2000.0, 1700.0, 1500.0,
				    1200.0, 1000.0, 860.0, 760.0, 600.0, 500.0, 430.0, 380.0, 300.0, 250.0, 220.0, 190.0, 150.0, 130.0, 110.0, 95.0,
				    76.0, 63.0, 55.0, 47.0, 38.0, 31.0, 27.0, 24.0, 19.0, 15.0, 13.0, 12.0, 9.4, 7.9, 6.8, 6.0, 4.7, 3.8, 3.4, 3.0, 2.4,
				    2.0, 1.8, 1.6, 1.3, 1.1, 0.93, 0.85, 0.65, 0.53, 0.44, 0.40, 0.35, 0.0, 0.0 };
static const double DRTimes[64] = { 100000 /*infinity*/, 100000 /*infinity*/, 118200.0, 101300.0, 88600.0, 70900.0, 59100.0, 50700.0, 44300.0, 35500.0, 29600.0, 25300.0, 22200.0, 17700.0,
				    14800.0, 12700.0, 11100.0, 8900.0, 7400.0, 6300.0, 5500.0, 4400.0, 3700.0, 3200.0, 2800.0, 2200.0, 1800.0, 1600.0, 1400.0, 1100.0,
				    920.0, 790.0, 690.0, 550.0, 460.0, 390.0, 340.0, 270.0, 230.0, 200.0, 170.0, 140.0, 110.0, 98.0, 85.0, 68.0, 57.0, 49.0, 43.0, 34.0,
				    28.0, 25.0, 22.0, 18.0, 14.0, 12.0, 11.0, 8.5, 7.1, 6.1, 5.4, 4.3, 3.6, 3.1 };

#define MEM4B(aica) ((chip->udata.data[0] >> 0x0) & 0x0200)
#define DAC18B(aica) ((chip->udata.data[0] >> 0x0) & 0x0100)
#define MVOL(aica) ((chip->udata.data[0] >> 0x0) & 0x000F)
#define RBL(aica) ((chip->udata.data[2] >> 0xD) & 0x0003)
#define RBP(aica) ((chip->udata.data[2] >> 0x0) & 0x0fff)
#define MOFULL(aica) ((chip->udata.data[4] >> 0x0) & 0x1000)
#define MOEMPTY(aica) ((chip->udata.data[4] >> 0x0) & 0x0800)
#define MIOVF(aica) ((chip->udata.data[4] >> 0x0) & 0x0400)
#define MIFULL(aica) ((chip->udata.data[4] >> 0x0) & 0x0200)
#define MIEMPTY(aica) ((chip->udata.data[4] >> 0x0) & 0x0100)

#define AFSEL(aica) ((chip->udata.data[0xc / 2] >> 0x0) & 0x4000)
#define MSLC(aica) ((chip->udata.data[0xc / 2] >> 0x8) & 0x3F)

#define SCILV0(aica) ((chip->udata.data[0xa8 / 2] >> 0x0) & 0xff)
#define SCILV1(aica) ((chip->udata.data[0xac / 2] >> 0x0) & 0xff)
#define SCILV2(aica) ((chip->udata.data[0xb0 / 2] >> 0x0) & 0xff)

#define MCIEB(aica) ((chip->udata.data[0xb4 / 2] >> 0x0) & 0xff)
#define MCIPD(aica) ((chip->udata.data[0xb8 / 2] >> 0x0) & 0xff)
#define MCIRE(aica) ((chip->udata.data[0xbc / 2] >> 0x0) & 0xff)

#define SCIEX0 0
#define SCIEX1 1
#define SCIEX2 2
#define SCIMID 3
#define SCIDMA 4
#define SCIIRQ 5
#define SCITMA 6
#define SCITMB 7

static const float SDLT[16] = { -1000000.0, -42.0, -39.0, -36.0, -33.0, -30.0, -27.0, -24.0, -21.0, -18.0, -15.0, -12.0, -9.0, -6.0, -3.0, 0.0 };

static unsigned char DecodeSCI(struct aica_state* chip, unsigned char irq)
{
	unsigned char SCI = 0;
	unsigned char v;
	v = (SCILV0((AICA)) & (1 << irq)) ? 1 : 0;
	SCI |= v;
	v = (SCILV1((AICA)) & (1 << irq)) ? 1 : 0;
	SCI |= v << 1;
	v = (SCILV2((AICA)) & (1 << irq)) ? 1 : 0;
	SCI |= v << 2;
	return SCI;
}

static void ResetInterrupts(struct aica_state* chip)
{
#if 0
	UINT32 reset = chip->udata.data[0xa4 / 2];

	if (reset & 0x40)
		chip->intf.irq_callback(-chip->IrqTimA);
	if (reset & 0x180)
		chip->intf.irq_callback(-chip->IrqTimBC);
#endif
}

static void CheckPendingIRQ(struct aica_state* chip)
{
	UINT32 pend = chip->udata.data[0xa0 / 2];
	UINT32 en = chip->udata.data[0x9c / 2];

	if (!pend)
		return;
	if (pend & 0x08)
		if (en & 0x08) {
			chip->IRQL = chip->IrqMidi;
			chip->intf.irq_callback(1);
			return;
		}
	if (pend & 0x40)
		if (en & 0x40) {
			chip->IRQL = chip->IrqTimA;
			chip->intf.irq_callback(1);
			return;
		}
	if (pend & 0x80)
		if (en & 0x80) {
			chip->IRQL = chip->IrqTimBC;
			chip->intf.irq_callback(1);
			return;
		}
	if (pend & 0x100)
		if (en & 0x100) {
			chip->IRQL = chip->IrqTimBC;
			chip->intf.irq_callback(1);
			return;
		}
}

static void CheckPendingIRQ_SH4(struct aica_state* chip)
{
	if (chip->mcipd & chip->mcieb)
		chip->intf.main_irq_callback(1);

	if ((chip->mcipd & chip->mcieb) == 0)
		chip->intf.main_irq_callback(0);
}

static void timerA_cb(void* param)
{
	struct aica_state* chip = param;
	chip->TimCnt[0] = 0xFFFF;
	chip->udata.data[0xa0 / 2] |= 0x40;
	chip->mcipd |= 0x40;
	chip->udata.data[0x90 / 2] &= 0xff00;
	chip->udata.data[0x90 / 2] |= chip->TimCnt[0] >> 8;

	CheckPendingIRQ(chip);
	CheckPendingIRQ_SH4(chip);

}

static void timerB_cb(void* param)
{
	struct aica_state* chip = param;
	chip->TimCnt[1] = 0xFFFF;
	chip->udata.data[0xa0 / 2] |= 0x80;
	chip->mcipd |= 0x80;
	chip->udata.data[0x94 / 2] &= 0xff00;
	chip->udata.data[0x94 / 2] |= chip->TimCnt[1] >> 8;

	CheckPendingIRQ(chip);
	CheckPendingIRQ_SH4(chip);
}

static void timerC_cb(void* param)
{
	struct aica_state* chip = param;
	chip->TimCnt[2] = 0xFFFF;
	chip->udata.data[0xa0 / 2] |= 0x100;
	chip->mcipd |= 0x100;
	chip->udata.data[0x98 / 2] &= 0xff00;
	chip->udata.data[0x98 / 2] |= chip->TimCnt[2] >> 8;

	CheckPendingIRQ(chip);
	CheckPendingIRQ_SH4(chip);
}

static int Get_AR(struct aica_state* chip, int base, int R)
{
	int Rate = base + (R << 1);
	if (Rate > 63) Rate = 63;
	if (Rate < 0) Rate = 0;
	return chip->ARTABLE[Rate];
}

static int Get_DR(struct aica_state* chip, int base, int R)
{
	int Rate = base + (R << 1);
	if (Rate > 63) Rate = 63;
	if (Rate < 0) Rate = 0;
	return chip->DRTABLE[Rate];
}

static int Get_RR(struct aica_state* chip, int base, int R)
{
	int Rate = base + (R << 1);
	if (Rate > 63) Rate = 63;
	if (Rate < 0) Rate = 0;
	return chip->DRTABLE[Rate];
}

static void Compute_EG(struct aica_state* chip, struct AICA_SLOT* slot)
{
	int octave = (OCT(slot) ^ 8) - 8;
	int rate;
	if (KRS(slot) != 0xf)
		rate = octave + 2 * KRS(slot) + ((FNS(slot) >> 9) & 1);
	else
		rate = 0; /* rate=((FNS(slot)>>9)&1); */

	slot->EG.volume = 0x17f << EG_SHIFT;
	slot->EG.AR = Get_AR(chip, rate, AR(slot));
	slot->EG.D1R = Get_DR(chip, rate, D1R(slot));
	slot->EG.D2R = Get_DR(chip, rate, D2R(slot));
	slot->EG.RR = Get_RR(chip, rate, RR(slot));
	slot->EG.RR = Get_RR(chip, rate, RR(slot));
	slot->EG.DL = 0x1f - DL(slot);
}

static int EG_Update(struct aica_state* chip, struct AICA_SLOT* slot)
{
	switch (slot->EG.state) {
	case AICA_ATTACK :
		slot->EG.volume += slot->EG.AR;
		if (slot->EG.volume >= (0x3ff << EG_SHIFT)) {
			if (!LPSLNK(slot) && slot->EG.D1R) {
				slot->EG.state = AICA_DECAY1;
				if (slot->EG.D1R >= (1024 << EG_SHIFT) && slot->EG.D2R) /* Skip DECAY1, go directly to DECAY2 */
					slot->EG.state = AICA_DECAY2;
			}
			slot->EG.volume = 0x3ff << EG_SHIFT;
		}
		break;
	case AICA_DECAY1 :
		slot->EG.volume -= slot->EG.D1R;
		if (slot->EG.volume <= 0)
			slot->EG.volume = 0;
		if (slot->EG.volume >> (EG_SHIFT + 5) <= slot->EG.DL)
			slot->EG.state = AICA_DECAY2;
		break;
	case AICA_DECAY2 :
		if (D2R(slot) == 0)
			return (slot->EG.volume >> EG_SHIFT) << (SHIFT - 10);
		slot->EG.volume -= slot->EG.D2R;
		if (slot->EG.volume <= 0)
			slot->EG.volume = 0;

		break;
	case AICA_RELEASE :
		slot->EG.volume -= slot->EG.RR;
		if (slot->EG.volume <= 0) {
			slot->EG.volume = 0;
			StopSlot(chip, slot, 0);
/*
 * slot->EG.volume=0x17f<<EG_SHIFT;
 * slot->EG.state=AICA_ATTACK;
 */
		}
		break;
	default :
		return 1 << SHIFT;
	}
	return (slot->EG.volume >> EG_SHIFT) << (SHIFT - 10);
}

static UINT32 Step(struct aica_state* chip, struct AICA_SLOT* slot)
{
	int octave = (OCT(slot) ^ 8) - 8 + SHIFT - 10;
	UINT32 Fn = FNS(slot) + (0x400);
	if (octave >= 0)
		Fn <<= octave;
	else
		Fn >>= -octave;
	return Fn;
}

static void Compute_LFO(struct aica_state* chip, struct AICA_SLOT* slot)
{
	if (PLFOS(slot) != 0)
		AICALFO_ComputeStep(chip, &(slot->PLFO), LFOF(slot), PLFOWS(slot), PLFOS(slot), 0);
	if (ALFOS(slot) != 0)
		AICALFO_ComputeStep(chip, &(slot->ALFO), LFOF(slot), ALFOWS(slot), ALFOS(slot), 1);
}

#define ADPCMSHIFT 8
#define ADFIX(f) (int)((float)f * (float)(1 << ADPCMSHIFT))

static const int TableQuant[8] = { ADFIX(0.8984375), ADFIX(0.8984375), ADFIX(0.8984375), ADFIX(0.8984375), ADFIX(1.19921875), ADFIX(1.59765625), ADFIX(2.0), ADFIX(2.3984375) };
static const int quant_mul[16] = { 1, 3, 5, 7, 9, 11, 13, 15, -1, -3, -5, -7, -9, -11, -13, -15 };

static void InitADPCM(struct aica_state* chip, int* PrevSignal, int* PrevQuant)
{
	*PrevSignal = 0;
	*PrevQuant = 0x7f;
}

static signed short DecodeADPCM(struct aica_state* chip, int* PrevSignal, unsigned char Delta, int* PrevQuant)
{
	int x = *PrevQuant * quant_mul [Delta & 15];
	x = *PrevSignal + ((int)(x + ((UINT32)x >> 29)) >> 3);
	*PrevSignal = ICLIP16(x);
	*PrevQuant = (*PrevQuant * TableQuant[Delta & 7]) >> ADPCMSHIFT;
	*PrevQuant = (*PrevQuant < 0x7f) ? 0x7f : ((*PrevQuant > 0x6000) ? 0x6000 : *PrevQuant);
	return *PrevSignal;
}

static void StartSlot(struct aica_state* chip, struct AICA_SLOT* slot)
{
	UINT64 start_offset;

	slot->active = 1;
	slot->Backwards = 0;
	slot->cur_addr = 0; slot->nxt_addr = 1 << SHIFT; slot->prv_addr = -1;
	start_offset = SA(slot); /* AICA can play 16-bit samples from any boundry */
	slot->base = &chip->AICARAM[start_offset];
	slot->step = Step(chip, slot);
	Compute_EG(chip, slot);
	slot->EG.state = AICA_ATTACK;
	slot->EG.volume = 0x17f << EG_SHIFT;
	Compute_LFO(chip, slot);

	if (PCMS(slot) >= 2) {
		slot->curstep = 0;
		slot->adbase = (unsigned char*)(chip->AICARAM + ((SA(slot)) & 0x7fffff));
		InitADPCM(chip, &(slot->cur_sample), &(slot->cur_quant));
		InitADPCM(chip, &(slot->cur_lpsample), &(slot->cur_lpquant));

		/* on real hardware this creates undefined behavior. */
		if (LSA(slot) > LEA(slot)) {
			slot->udata.data[0xc / 2] = 0xffff;
		}
	}
}

static void StopSlot(struct aica_state* chip, struct AICA_SLOT* slot, int keyoff)
{
	if (keyoff /*&& slot->EG.state!=AICA_RELEASE*/) {
		slot->EG.state = AICA_RELEASE;
	} else {
		slot->active = 0;
		slot->lpend = 1;
	}
	slot->udata.data[0] &= ~0x4000;
}

#define log_base_2(n) (log((float)n) / log((float)2))

static void Init(struct aica_state* chip)
{
	int i;

	chip->IrqTimA = chip->IrqTimBC = chip->IrqMidi = 0;
	chip->MidiR = chip->MidiW = 0;

	chip->timerA = timer_alloc_ptr(timerA_cb, chip);
	chip->timerB = timer_alloc_ptr(timerB_cb, chip);
	chip->timerC = timer_alloc_ptr(timerC_cb, chip);

	for (i = 0; i < 0x400; ++i) {
		float envDB = ((float)(3 * (i - 0x3ff))) / 32.0f;
		float scale = (float)(1 << SHIFT);
		chip->EG_TABLE[i] = (INT32)(powf(10.0f, envDB / 20.0f) * scale);
	}

	for (i = 0; i < 0x20000; ++i) {
		int iTL = (i >> 0x0) & 0xff;
		int iPAN = (i >> 0x8) & 0x1f;
		int iSDL = (i >> 0xD) & 0x0F;
		float TL = 1.0;
		float SegaDB = 0;
		float fSDL = 1.0;
		float PAN = 1.0;
		float LPAN, RPAN;

		if (iTL & 0x01) SegaDB -= 0.4f;
		if (iTL & 0x02) SegaDB -= 0.8f;
		if (iTL & 0x04) SegaDB -= 1.5f;
		if (iTL & 0x08) SegaDB -= 3.0f;
		if (iTL & 0x10) SegaDB -= 6.0f;
		if (iTL & 0x20) SegaDB -= 12.0f;
		if (iTL & 0x40) SegaDB -= 24.0f;
		if (iTL & 0x80) SegaDB -= 48.0f;

		TL = powf(10.0f, SegaDB / 20.0f);

		SegaDB = 0;
		if (iPAN & 0x1) SegaDB -= 3.0f;
		if (iPAN & 0x2) SegaDB -= 6.0f;
		if (iPAN & 0x4) SegaDB -= 12.0f;
		if (iPAN & 0x8) SegaDB -= 24.0f;

		if ((iPAN & 0xf) == 0xf) PAN = 0.0;
		else PAN = powf(10.0f, SegaDB / 20.0f);

		if (iPAN < 0x10) {
			LPAN = PAN;
			RPAN = 1.0;
		} else {
			RPAN = PAN;
			LPAN = 1.0;
		}

		if (iSDL)
			fSDL = powf(10.0f, (SDLT[iSDL]) / 20.0f);
		else
			fSDL = 0.0;

		chip->LPANTABLE[i] = FIX((4.0f * LPAN * TL * fSDL));
		chip->RPANTABLE[i] = FIX((4.0f * RPAN * TL * fSDL));
	}

	chip->ARTABLE[0] = chip->DRTABLE[0] = 0; /* Infinite time */
	chip->ARTABLE[1] = chip->DRTABLE[1] = 0; /* Infinite time */
	for (i = 2; i < 64; ++i) {
		double t, step, scale;
		t = ARTimes[i]; /* In ms */
		if (t != 0.0) {
			step = (1023 * 1000.0) / (44100.0 * t);
			scale = (double)(1 << EG_SHIFT);
			chip->ARTABLE[i] = (int)(step * scale);
		} else
			chip->ARTABLE[i] = 1024 << EG_SHIFT;

		t = DRTimes[i]; /* In ms */
		step = (1023 * 1000.0) / (44100.0 * t);
		scale = (double)(1 << EG_SHIFT);
		chip->DRTABLE[i] = (int)(step * scale);
	}

	/* make sure all the slots are off */
	for (i = 0; i < 64; ++i) {
		chip->Slots[i].slot = i;
		chip->Slots[i].active = 0;
		chip->Slots[i].base = NULL;
		chip->Slots[i].EG.state = AICA_RELEASE;
		chip->Slots[i].lpend = 1;
	}

	AICALFO_Init(chip);

	/* no "pend" */
	chip->udata.data[0xa0 / 2] = 0;
	/* AICA[1].udata.data[0x20/2] = 0; */
	chip->TimCnt[0] = 0xffff;
	chip->TimCnt[1] = 0xffff;
	chip->TimCnt[2] = 0xffff;
}

static void UpdateSlotReg(struct aica_state* chip, int s, int r)
{
	struct AICA_SLOT* slot = chip->Slots + s;
	int sl;
	switch (r & 0x7f) {
	case 0 :
	case 1 :
		if (KEYONEX(slot)) {
			for (sl = 0; sl < 64; ++sl) {
				struct AICA_SLOT* s2 = chip->Slots + sl;
				{
					if (KEYONB(s2) && s2->EG.state == AICA_RELEASE /*&& !s2->active*/) {
						s2->lpend = 0;
						StartSlot(chip, s2);
#if 0
						printf("StartSlot[%02X]:   SSCTL %01X SA %06X LSA %04X LEA %04X PCMS %01X LPCTL %01X\n", sl, SSCTL(s2), SA(s2), LSA(s2), LEA(s2), PCMS(s2), LPCTL(s2));
						printf("                 AR %02X D1R %02X D2R %02X RR %02X DL %02X KRS %01X LPSLNK %01X\n", AR(s2), D1R(s2), D2R(s2), RR(s2), DL(s2), KRS(s2), LPSLNK(s2) >> 14);
						printf("                 TL %02X OCT %01X FNS %03X\n", TL(s2), OCT(s2), FNS(s2));
						printf("                 LFORE %01X LFOF %02X ALFOWS %01X ALFOS %01X PLFOWS %01X PLFOS %01X\n", LFORE(s2), LFOF(s2), ALFOWS(s2), ALFOS(s2), PLFOWS(s2), PLFOS(s2));
						printf("                 IMXL %01X ISEL %01X DISDL %01X DIPAN %02X\n", IMXL(s2), ISEL(s2), DISDL(s2), DIPAN(s2));
						printf("\n");
						fflush(stdout);
#endif
					}
					if (!KEYONB(s2) /*&& s2->active*/) {
						StopSlot(chip, s2, 1);
					}
				}
			}
			slot->udata.data[0] &= ~0x8000;
		}
		break;
	case 0x18 :
	case 0x19 :
		slot->step = Step(chip, slot);
		break;
	case 0x14 :
	case 0x15 :
		slot->EG.RR = Get_RR(chip, 0, RR(slot));
		slot->EG.DL = 0x1f - DL(slot);
		break;
	case 0x1c :
	case 0x1d :
		Compute_LFO(chip, slot);
		break;
	case 0x24 :
/* printf("[%02d]: %x to DISDL/DIPAN (PC=%x)\n", s, slot->udata.data[0x24/2], arm7_get_register(15)); */
		break;
	}
}

static void UpdateReg(struct aica_state* chip, int reg)
{
	switch (reg & 0xff) {
	case 0x4 :
	case 0x5 :
	{
		unsigned int v = RBL();
		chip->DSP.RBP = RBP();
		if (v == 0)
			chip->DSP.RBL = 8 * 1024;
		else if (v == 1)
			chip->DSP.RBL = 16 * 1024;
		else if (v == 2)
			chip->DSP.RBL = 32 * 1024;
		else if (v == 3)
			chip->DSP.RBL = 64 * 1024;
	}
	break;
	case 0x12 :
	case 0x13 :
	case 0x14 :
	case 0x15 :
	case 0x16 :
	case 0x17 :
		break;

	case 0x80 :
	case 0x81 :
		chip->dma.dmea = ((chip->udata.data[0x80 / 2] & 0xfe00) << 7) | (chip->dma.dmea & 0xfffc);
		/* TODO: $TSCD - MRWINH regs */
		break;

	case 0x84 :
	case 0x85 :
		chip->dma.dmea = (chip->udata.data[0x84 / 2] & 0xfffc) | (chip->dma.dmea & 0x7f0000);
		break;

	case 0x88 :
	case 0x89 :
		chip->dma.drga = (chip->udata.data[0x88 / 2] & 0x7ffc);
		chip->dma.dgate = (chip->udata.data[0x88 / 2] & 0x8000) >> 15;
		break;

	case 0x8c :
	case 0x8d :
		chip->dma.dlg = (chip->udata.data[0x8c / 2] & 0x7ffc);
		chip->dma.ddir = (chip->udata.data[0x8c / 2] & 0x8000) >> 15;
		if (chip->udata.data[0x8c / 2] & 1) /* dexe */
			aica_exec_dma(chip);
		break;

	case 0x90 :
	case 0x91 :
	{
		UINT32 time;

		chip->TimPris[0] = 1 << ((chip->udata.data[0x90 / 2] >> 8) & 0x7);
		chip->TimCnt[0] = (chip->udata.data[0x90 / 2] & 0xff) << 8;

		if ((chip->udata.data[0x90 / 2] & 0xff) != 255) {
			time = (44100 / chip->TimPris[0]) / (255 - (chip->udata.data[0x90 / 2] & 0xff));
			if (time) {
				timer_adjust_ptr(chip->timerA, TIME_IN_HZ(time), TIME_NEVER);
			}
		}
		break;
	}

	case 0x94 :
	case 0x95 :
	{
		UINT32 time;

		chip->TimPris[1] = 1 << ((chip->udata.data[0x94 / 2] >> 8) & 0x7);
		chip->TimCnt[1] = (chip->udata.data[0x94 / 2] & 0xff) << 8;

		if ((chip->udata.data[0x94 / 2] & 0xff) != 255) {
			time = (44100 / chip->TimPris[1]) / (255 - (chip->udata.data[0x94 / 2] & 0xff));
			if (time) {
				timer_adjust_ptr(chip->timerB, TIME_IN_HZ(time), TIME_NEVER);
			}
		}
		break;
	}

	case 0x98 :
	case 0x99 :
	{
		UINT32 time;

		chip->TimPris[2] = 1 << ((chip->udata.data[0x98 / 2] >> 8) & 0x7);
		chip->TimCnt[2] = (chip->udata.data[0x98 / 2] & 0xff) << 8;

		if ((chip->udata.data[0x98 / 2] & 0xff) != 255) {
			time = (44100 / chip->TimPris[2]) / (255 - (chip->udata.data[0x98 / 2] & 0xff));
			if (time) {
				timer_adjust_ptr(chip->timerC, TIME_IN_HZ(time), TIME_NEVER);
			}
		}
		break;
	}

	case 0x9c : /* SCIEB */
	case 0x9d :
		if (chip->udata.data[0x9c / 2] & 0x631)
			logerror("AICA: SCIEB enabled %04x, contact MAME/MESSdev", chip->udata.data[0x9c / 2]);
		break;

	case 0xa4 : /* SCIRE */
	case 0xa5 :
		chip->udata.data[0xa0 / 2] &= ~chip->udata.data[0xa4 / 2];
		ResetInterrupts(chip);

		/*
		 * behavior from real hardware (SCSP, assumed to carry over): if you SCIRE a timer that's expired,
		 * it'll immediately pop up again
		 */
		if (chip->TimCnt[0] >= 0xff00) {
			chip->udata.data[0xa0 / 2] |= 0x40;
		}
		if (chip->TimCnt[1] >= 0xff00) {
			chip->udata.data[0xa0 / 2] |= 0x80;
		}
		if (chip->TimCnt[2] >= 0xff00) {
			chip->udata.data[0xa0 / 2] |= 0x100;
		}
		break;
	case 0xa8 :
	case 0xa9 :
	case 0xac :
	case 0xad :
	case 0xb0 :
	case 0xb1 :
		chip->IrqTimA = DecodeSCI(chip, SCITMA);
		chip->IrqTimBC = DecodeSCI(chip, SCITMB);
		chip->IrqMidi = DecodeSCI(chip, SCIMID);
		break;

	case 0xb4 : /* MCIEB */
	case 0xb5 :
		if (chip->udata.data[0xb4 / 2] & 0x7df)
			logerror("AICA: MCIEB enabled %04x, contact MAME/MESSdev", chip->udata.data[0xb4 / 2]);
		chip->mcieb = chip->udata.data[0xb4 / 2];
		CheckPendingIRQ_SH4(chip);
		break;

	case 0xb8 :
	case 0xb9 :
		if (chip->udata.data[0xb8 / 2] & 0x20)
			chip->mcipd |= 0x20;
		CheckPendingIRQ_SH4(chip);
		break;

	case 0xbc :
	case 0xbd :
		chip->mcipd &= ~chip->udata.data[0xbc / 2];
		CheckPendingIRQ_SH4(chip);
		break;
	}
}

static void UpdateSlotRegR(struct aica_state* chip, int slot, int reg)
{
}

static void UpdateRegR(struct aica_state* chip, int reg)
{
	switch (reg & 0xff) {
	case 8 :
	case 9 :
	{
		/* the output is always empty (MOEMP) */
		if (chip->MidiR != chip->MidiW) {
			chip->udata.data[0x8 / 2] = 0x0a00 | chip->MidiStack[chip->MidiR]; /* MIFUL */
			chip->MidiR = (chip->MidiR + 1) % MIDI_STACK_SIZE;
		} else {
			chip->udata.data[0x8 / 2] = 0x0900 | (chip->udata.data[0x8 / 2] & 0xff); /* MIEMP */
		}
	}
	break;

	case 0x10 : /* LP check */
	case 0x11 :
	{
		int slotnum = MSLC();
		struct AICA_SLOT* slot = chip->Slots + slotnum;
		UINT16 LP = 0;
		if (!(AFSEL())) {
			UINT16 SGC;
			int EG;

			LP = slot->lpend ? 0x8000 : 0x0000;
			slot->lpend = 0;
			SGC = (slot->EG.state << 13) & 0x6000;
			EG = slot->active ? slot->EG.volume : 0;
			EG >>= (EG_SHIFT - 13);
			EG = 0x1FFF - EG;
			if (EG < 0) EG = 0;

			chip->udata.data[0x10 / 2] = (EG & 0x1FF8) | SGC | LP;
		} else {
			LP = slot->lpend ? 0x8000 : 0x0000;
			chip->udata.data[0x10 / 2] = LP;
		}
	}
	break;

	case 0x14 : /* CA (slot address) */
	case 0x15 :
	{
		int slotnum = MSLC();
		struct AICA_SLOT* slot = chip->Slots + slotnum;

		/* The playback cursor counts samples for every PCM format. */
		chip->udata.data[0x14 / 2] = slot->cur_addr >> SHIFT;
	}
	break;
	case 0xb8 :
	case 0xb9 :
		chip->udata.data[0xb8 / 2] = chip->mcipd;
		break;
	}
}

static void w16(struct aica_state* chip, unsigned int addr, unsigned short val)
{
	addr &= 0xffff;
	if (addr < 0x2000) {
		int slot = addr / 0x80;
		addr &= 0x7f;
/* printf("%x to slot %d offset %x\n", val, slot, addr); */
		*((unsigned short*)(chip->Slots[slot].udata.datab + (addr))) = val;
		UpdateSlotReg(chip, slot, addr & 0x7f);
	} else if (addr < 0x2800) {
		if (addr <= 0x2044) {
/* printf("%x to EFSxx slot %d (addr %x)\n", val, (addr-0x2000)/4, addr&0x7f); */
			chip->EFSPAN[addr & 0x7f] = val;
		}
	} else if (addr < 0x3000) {
		if (addr < 0x28be) {
/* printf("%x to AICA global @ %x\n", val, addr & 0xff); */
			*((unsigned short*)(chip->udata.datab + ((addr & 0xff)))) = val;
			UpdateReg(chip, addr & 0xff);

		} else if (addr == 0x2d00) {
			chip->IRQL = val;
			logerror("AICA: write to IRQL?");
		} else if (addr == 0x2d04) {
			chip->IRQR = val;

			if (val & 1) {
				chip->intf.irq_callback(0);
			}
			if (val & 0x100)
				logerror("AICA: SH-4 write protection enabled!");

			if (val & 0xfefe)
				logerror("AICA: IRQR %04x!", val);
		}
	} else {
		/* DSP */
		if (addr < 0x3200) /* COEF */
			*((unsigned short*)(chip->DSP.COEF + (addr - 0x3000) / 2)) = val;
		else if (addr < 0x3400)
			*((unsigned short*)(chip->DSP.MADRS + (addr - 0x3200) / 2)) = val;
		else if (addr < 0x3c00) {
			*((unsigned short*)(chip->DSP.MPRO + (addr - 0x3400) / 2)) = val;

			if (addr == 0x3bfe) {
				aica_dsp_start(&chip->DSP);
			}
		} else if (addr < 0x4000) {
			logerror("AICADSP write to undocumented reg %04x -> %04x", addr, val);
		} else if (addr < 0x4400) {
			if (addr & 4)
				chip->DSP.TEMP[(addr >> 3) & 0x7f] = (chip->DSP.TEMP[(addr >> 3) & 0x7f] & 0xffff0000) | (val & 0xffff);
			else
				chip->DSP.TEMP[(addr >> 3) & 0x7f] = (chip->DSP.TEMP[(addr >> 3) & 0x7f] & 0xffff) | (val << 16);
		} else if (addr < 0x4500) {
			if (addr & 4)
				chip->DSP.MEMS[(addr >> 3) & 0x1f] = (chip->DSP.MEMS[(addr >> 3) & 0x1f] & 0xffff0000) | (val & 0xffff);
			else
				chip->DSP.MEMS[(addr >> 3) & 0x1f] = (chip->DSP.MEMS[(addr >> 3) & 0x1f] & 0xffff) | (val << 16);
		} else if (addr < 0x4580) {
			if (addr & 4)
				chip->DSP.MIXS[(addr >> 3) & 0xf] = (chip->DSP.MIXS[(addr >> 3) & 0xf] & 0xffff0000) | (val & 0xffff);
			else
				chip->DSP.MIXS[(addr >> 3) & 0xf] = (chip->DSP.MIXS[(addr >> 3) & 0xf] & 0xffff) | (val << 16);
		} else if (addr < 0x45c0)
			*((unsigned short*)(chip->DSP.EFREG + (addr - 0x4580) / 4)) = val;
		else if (addr < 0x45c8)
			*((unsigned short*)(chip->DSP.EXTS + (addr - 0x45c0) / 2)) = val;
	}
}

static unsigned short r16(struct aica_state* chip, unsigned int addr)
{
	unsigned short v = 0;
	addr &= 0xffff;
	if (addr < 0x2000) {
		int slot = addr / 0x80;
		addr &= 0x7f;
		UpdateSlotRegR(chip, slot, addr & 0x7f);
		v = *((unsigned short*)(chip->Slots[slot].udata.datab + (addr)));
	} else if (addr < 0x3000) {
		if (addr <= 0x2044) {
			v = chip->EFSPAN[addr & 0x7f];
		} else if (addr < 0x28be) {
			UpdateRegR(chip, addr & 0xff);
			v = *((unsigned short*)(chip->udata.datab + ((addr & 0xff))));
			if ((addr & 0xfffe) == 0x2810) chip->udata.data[0x10 / 2] &= 0x7FFF; /* reset LP on read */
		} else if (addr == 0x2d00) {
			return chip->IRQL;
		} else if (addr == 0x2d04) {
			/* logerror("AICA: read to IRQR?"); */
			return chip->IRQR;
		}
	} else {
		if (addr < 0x3200) /* COEF */
			v = *((unsigned short*)(chip->DSP.COEF + (addr - 0x3000) / 2));
		else if (addr < 0x3400)
			v = *((unsigned short*)(chip->DSP.MADRS + (addr - 0x3200) / 2));
		else if (addr < 0x3c00)
			v = *((unsigned short*)(chip->DSP.MPRO + (addr - 0x3400) / 2));
		else if (addr < 0x4000) {
			v = 0xffff;
			logerror("AICADSP read to undocumented reg %04x", addr);
		} else if (addr < 0x4400) {
			if (addr & 4)
				v = chip->DSP.TEMP[(addr >> 3) & 0x7f] & 0xffff;
			else
				v = chip->DSP.TEMP[(addr >> 3) & 0x7f] >> 16;
		} else if (addr < 0x4500) {
			if (addr & 4)
				v = chip->DSP.MEMS[(addr >> 3) & 0x1f] & 0xffff;
			else
				v = chip->DSP.MEMS[(addr >> 3) & 0x1f] >> 16;
		} else if (addr < 0x4580) {
			if (addr & 4)
				v = chip->DSP.MIXS[(addr >> 3) & 0xf] & 0xffff;
			else
				v = chip->DSP.MIXS[(addr >> 3) & 0xf] >> 16;
		} else if (addr < 0x45c0)
			v = *((unsigned short*)(chip->DSP.EFREG + (addr - 0x4580) / 4));
		else if (addr < 0x45c8)
			v = *((unsigned short*)(chip->DSP.EXTS + (addr - 0x45c0) / 2));
	}
/*
 * else if (addr<0x700)
 *     v=chip->RINGBUF[(addr-0x600)/2];
 */
	return v;
}

#define REVSIGN(v) ((~v) + 1)

#ifdef UNUSED_FUNCTION
static void TimersAddTicks(struct aica_state* chip, int ticks)
{
	if (chip->TimCnt[0] <= 0xff00) {
		chip->TimCnt[0] += ticks << (8 - ((chip->udata.data[0x18 / 2] >> 8) & 0x7));
		if (chip->TimCnt[0] > 0xFF00) {
			chip->TimCnt[0] = 0xFFFF;
			chip->udata.data[0xa0 / 2] |= 0x40;
		}
		chip->udata.data[0x90 / 2] &= 0xff00;
		chip->udata.data[0x90 / 2] |= chip->TimCnt[0] >> 8;
	}

	if (chip->TimCnt[1] <= 0xff00) {
		chip->TimCnt[1] += ticks << (8 - ((chip->udata.data[0x1a / 2] >> 8) & 0x7));
		if (chip->TimCnt[1] > 0xFF00) {
			chip->TimCnt[1] = 0xFFFF;
			chip->udata.data[0xa0 / 2] |= 0x80;
		}
		chip->udata.data[0x94 / 2] &= 0xff00;
		chip->udata.data[0x94 / 2] |= chip->TimCnt[1] >> 8;
	}

	if (chip->TimCnt[2] <= 0xff00) {
		chip->TimCnt[2] += ticks << (8 - ((chip->udata.data[0x1c / 2] >> 8) & 0x7));
		if (chip->TimCnt[2] > 0xFF00) {
			chip->TimCnt[2] = 0xFFFF;
			chip->udata.data[0xa0 / 2] |= 0x100;
		}
		chip->udata.data[0x98 / 2] &= 0xff00;
		chip->udata.data[0x98 / 2] |= chip->TimCnt[2] >> 8;
	}
}
#endif

static inline UINT8 aica_ram_byte(const struct aica_state* chip, UINT32 address)
{
	return chip->AICARAM[BYTE4_XOR_LE(address & chip->RAM_MASK)];
}

static inline UINT16 aica_ram_word(const struct aica_state* chip, UINT32 address)
{
	return aica_ram_byte(chip, address) | (aica_ram_byte(chip, address + 1) << 8);
}

static INT32 UpdateSlot(struct aica_state* chip, struct AICA_SLOT* slot)
{
	INT32 sample;
	int step = slot->step;
	UINT32 addr1, addr2, addr_select; /* current and next sample addresses */
	UINT32* addr[2] = { &addr1, &addr2 }; /* used for linear interpolation */
	UINT32* slot_addr[2] = { &(slot->cur_addr), &(slot->nxt_addr) };
	UINT32 chanlea = LEA(slot);

	if (SSCTL(slot) != 0) /* no FM or noise yet */
		return 0;

	if (PCMS(slot) == 3) /* Red Dog music relies on this */
		chanlea = (chanlea + 3) & ~3;

	if (PLFOS(slot) != 0) {
		step = step * AICAPLFO_Step(chip, &(slot->PLFO));
		step >>= SHIFT;
	}

	if (PCMS(slot) == 1) {
		addr1 = slot->cur_addr >> SHIFT;
		addr2 = slot->nxt_addr >> SHIFT;
	} else if (PCMS(slot) == 0) {
		addr1 = (slot->cur_addr >> (SHIFT - 1)) & chip->RAM_MASK16;
		addr2 = (slot->nxt_addr >> (SHIFT - 1)) & chip->RAM_MASK16;
	} else {
		addr1 = slot->cur_addr >> SHIFT;
		addr2 = slot->nxt_addr >> SHIFT;
	}

	if (PCMS(slot) == 1) { /* 8-bit signed */
		INT8 p1 = aica_ram_byte(chip, SA(slot) + addr1);
		INT8 p2 = aica_ram_byte(chip, SA(slot) + addr2);
		INT32 s;
		INT32 fpart = slot->cur_addr & ((1 << SHIFT) - 1);
		s = (int)(p1 * 256) * ((1 << SHIFT) - fpart) + (int)(p2 * 256) * fpart;
		sample = (s >> SHIFT);
	} else if (PCMS(slot) == 0) { /* 16 bit signed */
		INT16 p1 = aica_ram_word(chip, SA(slot) + addr1);
		INT16 p2 = aica_ram_word(chip, SA(slot) + addr2);
		INT32 s;
		INT32 fpart = slot->cur_addr & ((1 << SHIFT) - 1);
		s = (int)p1 * ((1 << SHIFT) - fpart) + (int)p2 * fpart;
		sample = (s >> SHIFT);
	} else { /* 4-bit ADPCM */
		UINT32 base;
		INT32 s;
		int cur_sample; /* current ADPCM sample */
		int nxt_sample; /* next ADPCM sample */
		INT32 fpart = slot->cur_addr & ((1 << SHIFT) - 1);
		UINT32 steps_to_go = addr1 > addr2 ? chanlea : addr2, curstep = slot->curstep;

		if (slot->adbase) {
			base = slot->adbase - chip->AICARAM;
			cur_sample = slot->cur_sample; /* may already contains current decoded sample */

			/* seek to the interpolation sample */
			while (curstep < steps_to_go) {
				int shift1 = 4 & (curstep << 2);
				unsigned char delta1 = (aica_ram_byte(chip, base) >> shift1) & 0xf;
				DecodeADPCM(chip, &(slot->cur_sample), delta1, &(slot->cur_quant));
				if (!(++curstep & 1))
					base++;
				if (curstep == addr1)
					cur_sample = slot->cur_sample;
				if (curstep == LSA(slot)) {
					slot->cur_lpsample = slot->cur_sample;
					slot->cur_lpquant = slot->cur_quant;
				}
			}
			nxt_sample = slot->cur_sample;

			slot->adbase = chip->AICARAM + (base & chip->RAM_MASK);
			slot->curstep = curstep;

			s = (int)cur_sample * ((1 << SHIFT) - fpart) + (int)nxt_sample * fpart;
		} else {
			s = 0;
		}

		sample = (s >> SHIFT);
	}

	slot->prv_addr = slot->cur_addr;
	slot->cur_addr += step;
	slot->nxt_addr = slot->cur_addr + (1 << SHIFT);

	addr1 = slot->cur_addr >> SHIFT;
	addr2 = slot->nxt_addr >> SHIFT;

	if (addr1 >= LSA(slot)) {
		if (LPSLNK(slot) && slot->EG.state == AICA_ATTACK && slot->EG.D1R)
			slot->EG.state = AICA_DECAY1;
	}

	for (addr_select = 0; addr_select < 2; addr_select++) {
		INT32 rem_addr;
		switch (LPCTL(slot)) {
		case 0 : /* no loop */
			if (*addr[addr_select] >= LSA(slot) && *addr[addr_select] >= chanlea) {
				StopSlot(chip, slot, 0);
			}
			break;
		case 1 : /* normal loop */
			if (*addr[addr_select] >= chanlea) {
				slot->lpend = 1;
				rem_addr = *slot_addr[addr_select] - (chanlea << SHIFT);
				*slot_addr[addr_select] = (LSA(slot) << SHIFT) + rem_addr;

				if (PCMS(slot) >= 2 && addr_select == 0) {
					/* restore the state @ LSA - the sampler will naturally walk to (LSA + remainder) */
					slot->adbase = chip->AICARAM + ((SA(slot) + LSA(slot) / 2) & chip->RAM_MASK);
					slot->curstep = LSA(slot);
					if (PCMS(slot) == 2) {
						slot->cur_sample = slot->cur_lpsample;
						slot->cur_quant = slot->cur_lpquant;
					}

/* printf("Looping: slot_addr %x LSA %x LEA %x step %x base %x\n", *slot_addr[addr_select]>>SHIFT, LSA(slot), LEA(slot), slot->curstep, slot->adbase); */
				}
			}
			break;
		}
	}

	if (ALFOS(slot) != 0) {
		sample = sample * AICAALFO_Step(chip, &(slot->ALFO));
		sample >>= SHIFT;
	}

	if (slot->EG.state == AICA_ATTACK)
		sample = (sample * EG_Update(chip, slot)) >> SHIFT;
	else
		sample = (sample * chip->EG_TABLE[EG_Update(chip, slot) >> (SHIFT - 10)]) >> SHIFT;

	return sample;
}

static void DoMasterSamples(struct aica_state* chip, int nsamples)
{
	stream_sample_t* bufr, * bufl;
	int sl, s, i;

	bufr = chip->bufferr;
	bufl = chip->bufferl;

	for (s = 0; s < nsamples; ++s) {
		INT32 smpl, smpr;

		smpl = smpr = 0;

		/* mix slots' direct output */
		for (sl = 0; sl < 64; ++sl) {
			struct AICA_SLOT* slot = chip->Slots + sl;
			chip->RBUFDST = chip->RINGBUF + chip->BUFPTR;
			if (chip->Slots[sl].active) {
				unsigned int Enc;
				signed int sample;

				sample = UpdateSlot(chip, slot);

				Enc = ((TL(slot)) << 0x0) | ((IMXL(slot)) << 0xd);
				aica_dsp_setsample(&chip->DSP, (sample * chip->LPANTABLE[Enc]) >> (SHIFT - 2), ISEL(slot), IMXL(slot));
				Enc = ((TL(slot)) << 0x0) | ((DIPAN(slot)) << 0x8) | ((DISDL(slot)) << 0xd);
				{
					smpl += (sample * chip->LPANTABLE[Enc]) >> SHIFT;
					smpr += (sample * chip->RPANTABLE[Enc]) >> SHIFT;
				}
			}

			chip->BUFPTR &= 63;
		}

		/* process the DSP */
		aica_dsp_step(&chip->DSP);

		/* mix DSP output */
		for (i = 0; i < 16; ++i) {
			if (EFSDL(i)) {
				unsigned int Enc = ((EFPAN(i)) << 0x8) | ((EFSDL(i)) << 0xd);
				smpl += (chip->DSP.EFREG[i] * chip->LPANTABLE[Enc]) >> SHIFT;
				smpr += (chip->DSP.EFREG[i] * chip->RPANTABLE[Enc]) >> SHIFT;
			}
		}

		/* mix the external inputs, at 16 and 17 after the outputs of the DSP */
		if (chip->external) {
			for (i = 0; i < 2; ++i) {
				/* the output of a chip is at half of the volume */
				int sample = ICLIP16(chip->external[i][s] * 2);
				unsigned int Enc = ((EFPAN(16 + i)) << 0x8) | ((EFSDL(16 + i)) << 0xd);
				/* the DSP reads the last sample */
				chip->DSP.EXTS[i] = sample;
				if (EFSDL(16 + i)) {
					smpl += (sample * chip->LPANTABLE[Enc]) >> SHIFT;
					smpr += (sample * chip->RPANTABLE[Enc]) >> SHIFT;
				}
			}
		}

		*bufl++ = ICLIP16(smpl >> 3);
		*bufr++ = ICLIP16(smpr >> 3);
	}
}

/**
 * TODO: this needs to be timer-ized
 */
static void aica_exec_dma(struct aica_state* chip)
{
	static UINT16 tmp_dma[4];
	int i;

	/* Copy the dma values in a temp storage for resuming later */
	/* (DMA *can't* overwrite its parameters). */
	if (!(chip->dma.ddir)) {
		for (i = 0; i < 4; i++)
			tmp_dma[i] = chip->udata.data[(0x80 + (i * 4)) / 2];
	}

	/* note: we don't use space.read_word / write_word because it can happen that SH-4 enables the DMA instead of ARM like in DCLP tester. */
	/* TODO: don't know if params auto-updates, I guess not ... */
	if (chip->dma.ddir) {
		if (chip->dma.dgate) {
			for (i = 0; i < chip->dma.dlg; i += 2) {
				chip->AICARAM[BYTE4_XOR_LE(chip->dma.dmea & chip->RAM_MASK)] = 0;
				chip->AICARAM[BYTE4_XOR_LE((chip->dma.dmea + 1) & chip->RAM_MASK)] = 0;
				chip->dma.dmea += 2;
			}
		} else {
			for (i = 0; i < chip->dma.dlg; i += 2) {
				UINT16 tmp;
				tmp = r16(chip, chip->dma.drga);
				chip->AICARAM[BYTE4_XOR_LE(chip->dma.dmea & chip->RAM_MASK)] = tmp & 0xff;
				chip->AICARAM[BYTE4_XOR_LE((chip->dma.dmea + 1) & chip->RAM_MASK)] = tmp >> 8;
				chip->dma.dmea += 4;
				chip->dma.drga += 4;
			}
		}
	} else {
		if (chip->dma.dgate) {
			for (i = 0; i < chip->dma.dlg; i += 2) {
				w16(chip, chip->dma.drga, 0);
				chip->dma.drga += 4;
			}
		} else {
			for (i = 0; i < chip->dma.dlg; i += 2) {
				UINT16 tmp;
				tmp = chip->AICARAM[BYTE4_XOR_LE(chip->dma.dmea & chip->RAM_MASK)];
				tmp |= chip->AICARAM[BYTE4_XOR_LE((chip->dma.dmea + 1) & chip->RAM_MASK)] << 8;
				w16(chip, chip->dma.drga, tmp);
				chip->dma.dmea += 4;
				chip->dma.drga += 4;
			}
		}
	}

	/* Resume the values */
	if (!(chip->dma.ddir)) {
		for (i = 0; i < 4; i++)
			chip->udata.data[(0x80 + (i * 4)) / 2] = tmp_dma[i];
	}

	/* Job done, clear DEXE */
	chip->udata.data[0x8c / 2] &= ~1;
	/* request a dma end irq */
	chip->mcipd |= 0x10;
	CheckPendingIRQ_SH4(chip);
}

static const float LFOFreq[32] = { 0.17f, 0.19f, 0.23f, 0.27f, 0.34f, 0.39f, 0.45f, 0.55f, 0.68f, 0.78f, 0.92f, 1.10f, 1.39f, 1.60f, 1.87f, 2.27f,
				   2.87f, 3.31f, 3.92f, 4.79f, 6.15f, 7.18f, 8.60f, 10.8f, 14.4f, 17.2f, 21.5f, 28.7f, 43.1f, 57.4f, 86.1f, 172.3f };
static const float ASCALE[8] = { 0.0f, 0.4f, 0.8f, 1.5f, 3.0f, 6.0f, 12.0f, 24.0f };
static const float PSCALE[8] = { 0.0f, 7.0f, 13.5f, 27.0f, 55.0f, 112.0f, 230.0f, 494.0f };

static void AICALFO_Init(struct aica_state* chip)
{
	int i, s;
	for (i = 0; i < 256; ++i) {
		int a, p;
/* float TL; */
		/* Saw */
		a = 255 - i;
		if (i < 128)
			p = i;
		else
			p = i - 256;
		chip->ALFO_SAW[i] = a;
		chip->PLFO_SAW[i] = p;

		/* Square */
		if (i < 128) {
			a = 255;
			p = 127;
		} else {
			a = 0;
			p = -128;
		}
		chip->ALFO_SQR[i] = a;
		chip->PLFO_SQR[i] = p;

		/* Tri */
		if (i < 128)
			a = 255 - (i * 2);
		else
			a = (i * 2) - 256;
		if (i < 64)
			p = i * 2;
		else if (i < 128)
			p = 255 - i * 2;
		else if (i < 192)
			p = 256 - i * 2;
		else
			p = i * 2 - 511;
		chip->ALFO_TRI[i] = a;
		chip->PLFO_TRI[i] = p;

		/*
		 * noise
		 * a=lfo_noise[i];
		 */
		a = mame_rand() & 0xff;
		p = 128 - a;
		chip->ALFO_NOI[i] = a;
		chip->PLFO_NOI[i] = p;
	}

	for (s = 0; s < 8; ++s) {
		float limit = PSCALE[s];
		for (i = -128; i < 128; ++i) {
			chip->PSCALES[s][i + 128] = CENTS(((limit * (float)i) / 128.0f));
		}
		limit = -ASCALE[s];
		for (i = 0; i < 256; ++i) {
			chip->ASCALES[s][i] = DB(((limit * (float)i) / 256.0f));
		}
	}
}

static signed int AICAPLFO_Step(struct aica_state* chip, struct AICA_LFO_t* LFO)
{
	int p;

	LFO->phase += LFO->phase_step;
#if LFO_SHIFT != 8
	LFO->phase &= (1 << (LFO_SHIFT + 8)) - 1;
#endif
	p = LFO->table[LFO->phase >> LFO_SHIFT];
	p = LFO->scale[p + 128];
	return p << (SHIFT - LFO_SHIFT);
}

static signed int AICAALFO_Step(struct aica_state* chip, struct AICA_LFO_t* LFO)
{
	int p;
	LFO->phase += LFO->phase_step;
#if LFO_SHIFT != 8
	LFO->phase &= (1 << (LFO_SHIFT + 8)) - 1;
#endif
	p = LFO->table[LFO->phase >> LFO_SHIFT];
	p = LFO->scale[p];
	return p << (SHIFT - LFO_SHIFT);
}

static void AICALFO_ComputeStep(struct aica_state* chip, struct AICA_LFO_t* LFO, UINT32 LFOF, UINT32 LFOWS, UINT32 LFOS, int ALFO)
{
	float step = (float)LFOFreq[LFOF] * 256.0f / (float)44100.0f;
	LFO->phase_step = (unsigned int)((float)(1 << LFO_SHIFT) * step);
	if (ALFO) {
		switch (LFOWS) {
		case 0 : LFO->table = chip->ALFO_SAW; break;
		case 1 : LFO->table = chip->ALFO_SQR; break;
		case 2 : LFO->table = chip->ALFO_TRI; break;
		case 3 : LFO->table = chip->ALFO_NOI; break;
		default : printf("Unknown ALFO %d\n", LFOWS);
		}
		LFO->scale = chip->ASCALES[LFOS];
	} else {
		switch (LFOWS) {
		case 0 : LFO->table = chip->PLFO_SAW; break;
		case 1 : LFO->table = chip->PLFO_SQR; break;
		case 2 : LFO->table = chip->PLFO_TRI; break;
		case 3 : LFO->table = chip->PLFO_NOI; break;
		default : printf("Unknown PLFO %d\n", LFOWS);
		}
		LFO->scale = chip->PSCALES[LFOS];
	}
}

static void aica_stream_update(void* param, stream_sample_t** inputs, stream_sample_t** outputs, int samples)
{
	struct aica_state* chip = param;
	chip->bufferl = outputs[0];
	chip->bufferr = outputs[1];
	chip->external = chip->intf.external ? inputs : 0;
	DoMasterSamples(chip, samples);
}

/**
 * The pointer in the sound RAM is saved as an offset
 */
static void aica_presave(void* param)
{
	struct aica_state* chip = param;
	int i;

	for (i = 0; i < 64; ++i) {
		struct AICA_SLOT* slot = &chip->Slots[i];
		slot->adbase_offset = slot->adbase ? slot->adbase - chip->AICARAM : AICA_NO_ADBASE;
	}
}

static void aica_postload(void* param)
{
	struct aica_state* chip = param;
	int i;

	for (i = 0; i < 64; ++i) {
		struct AICA_SLOT* slot = &chip->Slots[i];
		slot->adbase = slot->adbase_offset != AICA_NO_ADBASE ? chip->AICARAM + (slot->adbase_offset & chip->RAM_MASK) : 0;
		/* the tables and the step of the LFO come from the registers */
		Compute_LFO(chip, slot);
	}
}

static void aica_register_state(struct aica_state* chip, int index)
{
	int i;

	for (i = 0; i < 64; ++i) {
		struct AICA_SLOT* slot = &chip->Slots[i];
		int instance = index * 64 + i;

		state_save_register_item_array("aica_slot", instance, slot->udata.data);
		state_save_register_item("aica_slot", instance, slot->active);
		state_save_register_item("aica_slot", instance, slot->prv_addr);
		state_save_register_item("aica_slot", instance, slot->cur_addr);
		state_save_register_item("aica_slot", instance, slot->nxt_addr);
		state_save_register_item("aica_slot", instance, slot->step);
		state_save_register_item("aica_slot", instance, slot->Backwards);
		state_save_register_item("aica_slot", instance, slot->EG.volume);
		state_save_register_item("aica_slot", instance, slot->EG.state);
		state_save_register_item("aica_slot", instance, slot->EG.step);
		state_save_register_item("aica_slot", instance, slot->EG.AR);
		state_save_register_item("aica_slot", instance, slot->EG.D1R);
		state_save_register_item("aica_slot", instance, slot->EG.D2R);
		state_save_register_item("aica_slot", instance, slot->EG.RR);
		state_save_register_item("aica_slot", instance, slot->EG.DL);
		state_save_register_item("aica_slot", instance, slot->EG.LPLINK);
		state_save_register_item("aica_slot", instance, slot->PLFO.phase);
		state_save_register_item("aica_slot", instance, slot->ALFO.phase);
		state_save_register_item("aica_slot", instance, slot->cur_sample);
		state_save_register_item("aica_slot", instance, slot->cur_quant);
		state_save_register_item("aica_slot", instance, slot->curstep);
		state_save_register_item("aica_slot", instance, slot->cur_lpquant);
		state_save_register_item("aica_slot", instance, slot->cur_lpsample);
		state_save_register_item("aica_slot", instance, slot->cur_lpstep);
		state_save_register_item("aica_slot", instance, slot->lpend);
		state_save_register_item("aica_slot", instance, slot->adbase_offset);
	}
	state_save_register_item_array("aica", index, chip->udata.data);
	state_save_register_item_array("aica", index, chip->EFSPAN);
	state_save_register_item_array("aica", index, chip->RINGBUF);
	state_save_register_item_array("aica", index, chip->MidiStack);
	state_save_register_item_array("aica", index, chip->TimPris);
	state_save_register_item_array("aica", index, chip->TimCnt);
	state_save_register_item_array("aica", index, chip->DSP.COEF);
	state_save_register_item_array("aica", index, chip->DSP.MADRS);
	state_save_register_item_array("aica", index, chip->DSP.MPRO);
	state_save_register_item_array("aica", index, chip->DSP.TEMP);
	state_save_register_item_array("aica", index, chip->DSP.MEMS);
	state_save_register_item_array("aica", index, chip->DSP.MIXS);
	state_save_register_item_array("aica", index, chip->DSP.EXTS);
	state_save_register_item_array("aica", index, chip->DSP.EFREG);
	state_save_register_item("aica", index, chip->IRQL);
	state_save_register_item("aica", index, chip->IRQR);
	state_save_register_item("aica", index, chip->BUFPTR);
	state_save_register_item("aica", index, chip->IrqTimA);
	state_save_register_item("aica", index, chip->IrqTimBC);
	state_save_register_item("aica", index, chip->IrqMidi);
	state_save_register_item("aica", index, chip->MidiW);
	state_save_register_item("aica", index, chip->MidiR);
	state_save_register_item("aica", index, chip->mcieb);
	state_save_register_item("aica", index, chip->mcipd);
	state_save_register_item("aica", index, chip->dma.dmea);
	state_save_register_item("aica", index, chip->dma.drga);
	state_save_register_item("aica", index, chip->dma.dlg);
	state_save_register_item("aica", index, chip->dma.dgate);
	state_save_register_item("aica", index, chip->dma.ddir);
	state_save_register_item("aica", index, chip->DSP.RBP);
	state_save_register_item("aica", index, chip->DSP.RBL);
	state_save_register_item("aica", index, chip->DSP.DEC);
	state_save_register_item("aica", index, chip->DSP.Stopped);
	state_save_register_item("aica", index, chip->DSP.LastStep);
	state_save_register_func_presave_ptr(aica_presave, chip);
	state_save_register_func_postload_ptr(aica_postload, chip);
}

static void* aica_start(int index, int clock, const void* config)
{
	const struct aica_interface* intf = config;
	struct aica_state* chip = auto_malloc(sizeof(*chip));
	memset(chip, 0, sizeof(*chip));
	chip->intf = *intf;
	aica_dsp_init(&chip->DSP);
	Init(chip);
	chip->stream = stream_create(intf->external ? 2 : 0, 2, clock / 512, chip, aica_stream_update);
	aica_register_state(chip, index);
	return chip;
}

static void aica_reset(void* token)
{
	struct aica_state* chip = token;
	unsigned i;
	for (i = 0; i < 64; i++)
		StopSlot(chip, &chip->Slots[i], 0);
	memset(&chip->udata, 0, sizeof(chip->udata));
	chip->mcieb = chip->mcipd = 0;
	chip->IRQL = chip->IRQR = 0;
	chip->TimCnt[0] = chip->TimCnt[1] = chip->TimCnt[2] = 0xffff;
	timer_adjust_ptr(chip->timerA, TIME_NEVER, TIME_NEVER);
	timer_adjust_ptr(chip->timerB, TIME_NEVER, TIME_NEVER);
	timer_adjust_ptr(chip->timerC, TIME_NEVER, TIME_NEVER);
	chip->intf.irq_callback(0);
	chip->intf.main_irq_callback(0);
}

void aica_set_ram(int which, void* ram, UINT32 size)
{
	struct aica_state* chip = sndti_token(SOUND_AICA, which);
	chip->AICARAM = ram;
	chip->AICARAM_LENGTH = size;
	chip->RAM_MASK = size - 1;
	chip->RAM_MASK16 = chip->RAM_MASK & ~1U;
	chip->DSP.AICARAM = ram;
	chip->DSP.AICARAM_LENGTH = size / 2;
}

void aica_connect(int which, int source)
{
	struct aica_state* chip = sndti_token(SOUND_AICA, which);
	struct aica_state* source_chip = sndti_token(SOUND_AICA, source);
	stream_set_input(chip->stream, 0, source_chip->stream, 0, 1.0);
	stream_set_input(chip->stream, 1, source_chip->stream, 1, 1.0);
}

void aica_set_midi_output(void (*output)(UINT8 data))
{
	struct aica_state* chip = sndti_token(SOUND_AICA, 0);
	chip->midi_output = output;
}

void aica_midi_in(UINT8 data)
{
	struct aica_state* chip = sndti_token(SOUND_AICA, 0);
	unsigned next = (chip->MidiW + 1) % MIDI_STACK_SIZE;

	if (next == chip->MidiR)
		return;
	chip->MidiStack[chip->MidiW] = data;
	chip->MidiW = next;
	chip->udata.data[0xa0 / 2] |= 0x08;
	chip->mcipd |= 0x08;
	CheckPendingIRQ(chip);
	CheckPendingIRQ_SH4(chip);
}

static UINT16 aica_read(int which, offs_t offset, UINT16 mem_mask)
{
	struct aica_state* chip = sndti_token(SOUND_AICA, which);
	stream_update(chip->stream, 0);
	/* reading only the flags leaves the MIDI byte in the queue */
	if (offset * 2 == 0x2808 && (mem_mask & 0xff) == 0xff)
		return chip->MidiR != chip->MidiW ? 0x0a00 : 0x0900;
	return r16(chip, offset * 2);
}

static void aica_write(int which, offs_t offset, UINT16 data, UINT16 mem_mask)
{
	struct aica_state* chip = sndti_token(SOUND_AICA, which);
	stream_update(chip->stream, 0);
	if (mem_mask)
		data = (r16(chip, offset * 2) & mem_mask) | (data & ~mem_mask);
	w16(chip, offset * 2, data);
	/* MOBUF shares the word with MSLC, whose writes don't transmit */
	if (offset * 2 == 0x280c && (mem_mask & 0xff) == 0 && chip->midi_output)
		chip->midi_output(data);
}

READ16_HANDLER(aica_r)
{
	return aica_read(0, offset, mem_mask);
}

WRITE16_HANDLER(aica_w)
{
	aica_write(0, offset, data, mem_mask);
}

READ16_HANDLER(aica_1_r)
{
	return aica_read(1, offset, mem_mask);
}

WRITE16_HANDLER(aica_1_w)
{
	aica_write(1, offset, data, mem_mask);
}

void aica_get_info(void* token, UINT32 state, sndinfo* info)
{
	switch (state) {
	case SNDINFO_PTR_START :       info->start = aica_start; break;
	case SNDINFO_PTR_RESET :       info->reset = aica_reset; break;
	case SNDINFO_STR_NAME :        info->s = "AICA"; break;
	case SNDINFO_STR_CORE_FAMILY : info->s = "Yamaha AICA"; break;
	case SNDINFO_STR_CORE_FILE :   info->s = __FILE__; break;
	case SNDINFO_STR_CORE_CREDITS : info->s = "ElSemi, kingshriek, Deunan Knute, R. Belmont"; break;
	}
}

