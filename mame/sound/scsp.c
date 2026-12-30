// license:BSD-3-Clause
// copyright-holders:ElSemi, R. Belmont
/*
 * Sega/Yamaha YMF292-F (SCSP = Saturn Custom Sound Processor) emulation
 * By ElSemi
 * MAME/M1 conversion and cleanup by R. Belmont
 *
 * This chip has 32 voices.  Each voice can play a sample or be part of
 * an FM construct.  Unlike traditional Yamaha FM chips, the base waveform
 * for the FM still comes from the wavetable RAM.
 *
 * Unsupported:
 *     - FM mode (VF3 uses it, Hanagumi might late in the title song...)
 *     - on-board programmable DSP and related functionality
 *
 * ChangeLog:
 * * November 25, 2003 (ES) Fixed buggy timers and envelope overflows.
 *                         (RB) Improved sample rates other than 44100, multiple
 *                      chips now works properly.
 * * December 02, 2003 (ES) Added DISDL register support, improves mix.
 * * April 28, 2004    (ES) Corrected envelope rates, added key-rate scaling,
 *                          added ringbuffer support.
 * * January 8, 2005   (RB) Added ability to specify region offset for RAM.
 */

#include <math.h>
#include "sndintrf.h"
#include "streams.h"
#include "cpuintrf.h"
#include "scsp.h"

#define ICLIP16(x) (x < -32768) ? -32768 : ((x > 32767) ? 32767 : x)

#define SHIFT 12
#define FIX(v) ((UINT32)((float)(1 << SHIFT) * (v)))

#define EG_SHIFT 8

/* include the LFO handling code */
#include "scsplfo.c"

/*
 * SCSP features 32 programmable slots
 * that can generate FM and PCM (from ROM/RAM) sound
 */

/* SLOT PARAMETERS */
#define KEYONEX(slot) ((slot->udata.data[0x0] >> 0x0) & 0x1000)
#define KEYONB(slot) ((slot->udata.data[0x0] >> 0x0) & 0x0800)
#define SBCTL(slot) ((slot->udata.data[0x0] >> 0x9) & 0x0003)
#define SSCTL(slot) ((slot->udata.data[0x0] >> 0x7) & 0x0003)
#define LPCTL(slot) ((slot->udata.data[0x0] >> 0x5) & 0x0003)
#define PCM8B(slot) ((slot->udata.data[0x0] >> 0x0) & 0x0010)

#define SA(slot) (((slot->udata.data[0x0] & 0xF) << 16) | (slot->udata.data[0x1]))

#define LSA(slot) (slot->udata.data[0x2])

#define LEA(slot) (slot->udata.data[0x3])

#define D2R(slot) ((slot->udata.data[0x4] >> 0xB) & 0x001F)
#define D1R(slot) ((slot->udata.data[0x4] >> 0x6) & 0x001F)
#define EGHOLD(slot) ((slot->udata.data[0x4] >> 0x0) & 0x0020)
#define AR(slot) ((slot->udata.data[0x4] >> 0x0) & 0x001F)

#define LPSLNK(slot) ((slot->udata.data[0x5] >> 0x0) & 0x4000)
#define KRS(slot) ((slot->udata.data[0x5] >> 0xA) & 0x000F)
#define DL(slot) ((slot->udata.data[0x5] >> 0x5) & 0x001F)
#define RR(slot) ((slot->udata.data[0x5] >> 0x0) & 0x001F)

#define STWINH(slot) ((slot->udata.data[0x6] >> 0x0) & 0x0200)
#define SDIR(slot) ((slot->udata.data[0x6] >> 0x0) & 0x0100)
#define TL(slot) ((slot->udata.data[0x6] >> 0x0) & 0x00FF)

#define MDL(slot) ((slot->udata.data[0x7] >> 0xB) & 0x0007)
#define MDXSL(slot) ((slot->udata.data[0x7] >> 0x6) & 0x003F)
#define MDYSL(slot) ((slot->udata.data[0x7] >> 0x0) & 0x003F)

#define OCT(slot) ((slot->udata.data[0x8] >> 0xB) & 0x000F)
#define FNS(slot) ((slot->udata.data[0x8] >> 0x0) & 0x03FF)

#define LFORE(slot) ((slot->udata.data[0x9] >> 0x0) & 0x8000)
#define LFOF(slot) ((slot->udata.data[0x9] >> 0xA) & 0x001F)
#define PLFOWS(slot) ((slot->udata.data[0x9] >> 0x8) & 0x0003)
#define PLFOS(slot) ((slot->udata.data[0x9] >> 0x5) & 0x0007)
#define ALFOWS(slot) ((slot->udata.data[0x9] >> 0x3) & 0x0003)
#define ALFOS(slot) ((slot->udata.data[0x9] >> 0x0) & 0x0007)

#define ISEL(slot) ((slot->udata.data[0xA] >> 0x3) & 0x000F)
#define IMXL(slot) ((slot->udata.data[0xA] >> 0x0) & 0x0007)

#define DISDL(slot) ((slot->udata.data[0xB] >> 0xD) & 0x0007)
#define DIPAN(slot) ((slot->udata.data[0xB] >> 0x8) & 0x001F)
#define EFSDL(slot) ((slot->udata.data[0xB] >> 0x5) & 0x0007)
#define EFPAN(slot) ((slot->udata.data[0xB] >> 0x0) & 0x001F)

/* Envelope times in ms */
static const double ARTimes[64] = { 100000 /*infinity*/, 100000 /*infinity*/, 8100.0, 6900.0, 6000.0, 4800.0, 4000.0, 3400.0, 3000.0, 2400.0, 2000.0, 1700.0, 1500.0,
				    1200.0, 1000.0, 860.0, 760.0, 600.0, 500.0, 430.0, 380.0, 300.0, 250.0, 220.0, 190.0, 150.0, 130.0, 110.0, 95.0,
				    76.0, 63.0, 55.0, 47.0, 38.0, 31.0, 27.0, 24.0, 19.0, 15.0, 13.0, 12.0, 9.4, 7.9, 6.8, 6.0, 4.7, 3.8, 3.4, 3.0, 2.4,
				    2.0, 1.8, 1.6, 1.3, 1.1, 0.93, 0.85, 0.65, 0.53, 0.44, 0.40, 0.35, 0.0, 0.0 };
static const double DRTimes[64] = { 100000 /*infinity*/, 100000 /*infinity*/, 118200.0, 101300.0, 88600.0, 70900.0, 59100.0, 50700.0, 44300.0, 35500.0, 29600.0, 25300.0, 22200.0, 17700.0,
				    14800.0, 12700.0, 11100.0, 8900.0, 7400.0, 6300.0, 5500.0, 4400.0, 3700.0, 3200.0, 2800.0, 2200.0, 1800.0, 1600.0, 1400.0, 1100.0,
				    920.0, 790.0, 690.0, 550.0, 460.0, 390.0, 340.0, 270.0, 230.0, 200.0, 170.0, 140.0, 110.0, 98.0, 85.0, 68.0, 57.0, 49.0, 43.0, 34.0,
				    28.0, 25.0, 22.0, 18.0, 14.0, 12.0, 11.0, 8.5, 7.1, 6.1, 5.4, 4.3, 3.6, 3.1 };

typedef enum { ATTACK, DECAY1, DECAY2, RELEASE } _STATE;
struct _EG {
	int volume;
	_STATE state;
	int step;
	/* step vals */
	int AR; /* Attack */
	int D1R; /* Decay1 */
	int D2R; /* Decay2 */
	int RR; /* Release */

	int DL; /* Decay level */
	UINT8 EGHOLD;
	UINT8 LPLINK;
};

struct _SLOT {
	union {
		UINT16 data[0x10]; /* only 0x1a bytes used */
		UINT8 datab[0x20];
	} udata;
	UINT8 active; /* this slot is currently playing */
	UINT8* base; /* samples base address */
	UINT32 cur_addr; /* current play address (24.8) */
	UINT32 step; /* pitch step (24.8) */
	struct _EG EG; /* Envelope */
	struct _LFO PLFO; /* Phase LFO */
	struct _LFO ALFO; /* Amplitude LFO */
	int slot;
	signed short Prev; /* Previous sample (for interpolation) */
};

#define MEM4B(scsp) ((scsp->udata.data[0] >> 0x0) & 0x0200)
#define DAC18B(scsp) ((scsp->udata.data[0] >> 0x0) & 0x0100)
#define MVOL(scsp) ((scsp->udata.data[0] >> 0x0) & 0x000F)
#define RBL(scsp) ((scsp->udata.data[1] >> 0x7) & 0x0003)
#define RBP(scsp) ((scsp->udata.data[1] >> 0x0) & 0x003F)
#define MOFULL(scsp) ((scsp->udata.data[2] >> 0x0) & 0x1000)
#define MOEMPTY(scsp) ((scsp->udata.data[2] >> 0x0) & 0x0800)
#define MIOVF(scsp) ((scsp->udata.data[2] >> 0x0) & 0x0400)
#define MIFULL(scsp) ((scsp->udata.data[2] >> 0x0) & 0x0200)
#define MIEMPTY(scsp) ((scsp->udata.data[2] >> 0x0) & 0x0100)

#define SCILV0(scsp) ((scsp->udata.data[0x24 / 2] >> 0x0) & 0xff)
#define SCILV1(scsp) ((scsp->udata.data[0x26 / 2] >> 0x0) & 0xff)
#define SCILV2(scsp) ((scsp->udata.data[0x28 / 2] >> 0x0) & 0xff)

#define SCIEX0 0
#define SCIEX1 1
#define SCIEX2 2
#define SCIMID 3
#define SCIDMA 4
#define SCIIRQ 5
#define SCITMA 6
#define SCITMB 7

struct _SCSP {
	union {
		UINT16 data[0x30 / 2];
		UINT8 datab[0x30];
	} udata;
	struct _SLOT Slots[32];
	signed short RINGBUF[64];
	unsigned char BUFPTR;
	unsigned char* SCSPRAM;
	char Master;
	void (*Int68kCB)(int irq);
	void (*IntMainCB)(int state);
	int MainIRQ;
	sound_stream* stream;

	signed int* buffertmpl, * buffertmpr;

	UINT32 IrqTimA;
	UINT32 IrqTimBC;
	UINT32 IrqMidi;

	UINT8 MidiOutW, MidiOutR;
	UINT8 MidiStack[32]; /* received by the SCSP, from the host */
	UINT8 MidiOutStack[16]; /* sent by the sound CPU, to the host (Model 2) */
	int ReadPopsMidi; /* a register read of the MIDI data byte (not a read-modify-write) */
	UINT8 MidiW, MidiR;

	UINT32 FNS_Table[0x400];

	int LPANTABLE[0x10000];
	int RPANTABLE[0x10000];

	int TimPris[3];
	int TimCnt[3];

	/* DMA stuff */
	UINT32 scsp_dmea;
	UINT16 scsp_drga;
	UINT16 scsp_dtlg;

	int ARTABLE[64], DRTABLE[64];
};

static void dma_scsp(struct _SCSP* SCSP); /*SCSP DMA transfer function*/
#define scsp_dgate scsp_regs[0x416 / 2] & 0x4000
#define scsp_ddir scsp_regs[0x416 / 2] & 0x2000
#define scsp_dexe scsp_regs[0x416 / 2] & 0x1000
#define dma_transfer_end ((scsp_regs[0x424 / 2] & 0x10) >> 4) | (((scsp_regs[0x426 / 2] & 0x10) >> 4) << 1) | (((scsp_regs[0x428 / 2] & 0x10) >> 4) << 2)

static int envelope_gain[0x400];

static const float SDLT[8] = { -1000000.0, -36.0, -30.0, -24.0, -18.0, -12.0, -6.0, 0.0 };

static stream_sample_t* bufferl;
static stream_sample_t* bufferr;

static int length;

static signed short* RBUFDST; /* this points to where the sample will be stored in the RingBuf */

static unsigned char DecodeSCI(struct _SCSP* SCSP, unsigned char irq)
{
	unsigned char SCI = 0;
	unsigned char v;
	v = (SCILV0((SCSP)) & (1 << irq)) ? 1 : 0;
	SCI |= v;
	v = (SCILV1((SCSP)) & (1 << irq)) ? 1 : 0;
	SCI |= v << 1;
	v = (SCILV2((SCSP)) & (1 << irq)) ? 1 : 0;
	SCI |= v << 2;
	return SCI;
}

static void CheckMainIRQ(struct _SCSP* SCSP)
{
	int state = (SCSP->udata.data[0x2c / 2] & SCSP->udata.data[0x2a / 2]) != 0;
	if (SCSP->IntMainCB && state != SCSP->MainIRQ) {
		SCSP->MainIRQ = state;
		SCSP->IntMainCB(state);
	}
}

static void CheckPendingIRQ(struct _SCSP* SCSP)
{
	UINT32 pend = SCSP->udata.data[0x20 / 2];
	UINT32 en = SCSP->udata.data[0x1e / 2];
	if (SCSP->MidiW != SCSP->MidiR && (en & 8)) {
		SCSP->Int68kCB(SCSP->IrqMidi);
		return;
	}
	if (!pend) {
		SCSP->Int68kCB(0);
		return;
	}
	if (pend & 0x40)
		if (en & 0x40) {
			SCSP->Int68kCB(SCSP->IrqTimA);
			return;
		}
	if (pend & 0x80)
		if (en & 0x80) {
			SCSP->Int68kCB(SCSP->IrqTimBC);
			return;
		}
	if (pend & 0x100)
		if (en & 0x100) {
			SCSP->Int68kCB(SCSP->IrqTimBC);
			return;
		}

	SCSP->Int68kCB(0);
}

static int Get_AR(struct _SCSP* SCSP, int base, int R)
{
	int Rate = base + (R << 1);
	if (Rate > 63) Rate = 63;
	if (Rate < 0) Rate = 0;
	return SCSP->ARTABLE[Rate];
}

static int Get_DR(struct _SCSP* SCSP, int base, int R)
{
	int Rate = base + (R << 1);
	if (Rate > 63) Rate = 63;
	if (Rate < 0) Rate = 0;
	return SCSP->DRTABLE[Rate];
}

static void Compute_EG(struct _SCSP* SCSP, struct _SLOT* slot)
{
	int octave = OCT(slot);
	int rate;
	if (octave & 8) octave = octave - 16;
	if (KRS(slot) != 0xf)
		rate = 2 * (octave + KRS(slot)) + ((FNS(slot) >> 9) & 1);
	else
		rate = ((FNS(slot) >> 9) & 1);

	slot->EG.volume = 0;
	slot->EG.AR = Get_AR(SCSP, rate, AR(slot));
	slot->EG.D1R = Get_DR(SCSP, rate, D1R(slot));
	slot->EG.D2R = Get_DR(SCSP, rate, D2R(slot));
	slot->EG.RR = Get_DR(SCSP, rate, RR(slot));
	slot->EG.DL = 0x1f - DL(slot);
	slot->EG.EGHOLD = EGHOLD(slot);
}

static void SCSP_StopSlot(struct _SLOT* slot, int keyoff);

static int EG_Update(struct _SLOT* slot)
{
	switch (slot->EG.state) {
	case ATTACK :
		slot->EG.volume += slot->EG.AR;
		if (slot->EG.volume >= (0x3ff << EG_SHIFT)) {
			slot->EG.state = DECAY1;
			if (slot->EG.D1R >= (1024 << EG_SHIFT)) /* Skip DECAY1, go directly to DECAY2 */
				slot->EG.state = DECAY2;
			slot->EG.volume = 0x3ff << EG_SHIFT;
		}
		if (slot->EG.EGHOLD)
			return 0x3ff << (SHIFT - 10);
		break;
	case DECAY1 :
		slot->EG.volume -= slot->EG.D1R;
		if (slot->EG.volume < 0)
			slot->EG.volume = 0;
		if (slot->EG.volume >> (EG_SHIFT + 5) <= slot->EG.DL)
			slot->EG.state = DECAY2;
		break;
	case DECAY2 :
		if (D2R(slot) == 0)
			return (slot->EG.volume >> EG_SHIFT) << (SHIFT - 10);
		slot->EG.volume -= slot->EG.D2R;
		if (slot->EG.volume <= 0)
			slot->EG.volume = 0;

		break;
	case RELEASE :
		slot->EG.volume -= slot->EG.RR;
		if (slot->EG.volume <= 0) {
			SCSP_StopSlot(slot, 0);
			slot->EG.volume = 0;
			slot->EG.state = ATTACK;
		}
		break;
	default :
		return 1 << SHIFT;
	}
	return (slot->EG.volume >> EG_SHIFT) << (SHIFT - 10);
}

static UINT32 SCSP_Step(struct _SLOT* slot)
{
	int octave = OCT(slot);
	int Fo = 44100;
	int Fn;
	if (octave & 8)
		Fo >>= (16 - octave);
	else
		Fo <<= octave;
	Fn = Fo * (((FNS(slot)) << (SHIFT - 10)) | (1 << SHIFT));
	return Fn / (44100);
}

static void Compute_LFO(struct _SLOT* slot)
{
	if (PLFOS(slot) != 0)
		LFO_ComputeStep(&(slot->PLFO), LFOF(slot), PLFOWS(slot), PLFOS(slot), 0);
	if (ALFOS(slot) != 0)
		LFO_ComputeStep(&(slot->ALFO), LFOF(slot), ALFOWS(slot), ALFOS(slot), 1);
}

static void SCSP_StartSlot(struct _SCSP* SCSP, struct _SLOT* slot)
{
	slot->active = 1;
	slot->base = SCSP->SCSPRAM + SA(slot);
	slot->cur_addr = 0;
	slot->step = SCSP_Step(slot);
	Compute_EG(SCSP, slot);
	slot->EG.state = ATTACK;
	slot->EG.volume = 0;
	Compute_LFO(slot);
}

static void SCSP_StopSlot(struct _SLOT* slot, int keyoff)
{
	/* Key-off releases the envelope while the sample keeps playing. */
	if (keyoff)
		slot->EG.state = RELEASE;
	else
		slot->active = 0;
	slot->udata.data[0] &= ~0x800;
}

#define log_base_2(n) (log((float)n) / log((float)2))

static void SCSP_Init(struct _SCSP* SCSP, const struct SCSPinterface* intf)
{
	int i = 0;

	SCSP->IrqTimA = SCSP->IrqTimBC = SCSP->IrqMidi = 0;
	SCSP->MidiR = SCSP->MidiW = 0;
	SCSP->MidiOutR = SCSP->MidiOutW = 0;

	/* get SCSP RAM */
	{
		memset(SCSP, 0, sizeof(*SCSP));

		if (!i) {
			SCSP->Master = 1;
		} else {
			SCSP->Master = 0;
		}

		if (intf->region) {
			SCSP->SCSPRAM = memory_region(intf->region);
			SCSP->SCSPRAM += intf->roffset;
		}
	}

	for (i = 0; i < 0x400; ++i) {
		/* The decay and release stages store attenuation in 3/32 dB steps. */
		envelope_gain[i] = FIX(pow(10.0, (3.0 * (i - 0x3ff)) / 640.0));
		float fcent = 1200.0 * log_base_2((float)((1024.0 + (float)i) / 1024.0));
		fcent = pow(2.0, fcent / 1200.0);
		SCSP->FNS_Table[i] = (float)(1 << SHIFT) * fcent;
	}

	for (i = 0; i < 0x10000; ++i) {
		int iTL = (i >> 0x0) & 0xff;
		int iPAN = (i >> 0x8) & 0x1f;
		int iSDL = (i >> 0xD) & 0x07;
		float TL = 1.0;
		float SegaDB = 0;
		float fSDL = 1.0;
		float PAN = 1.0;
		float LPAN, RPAN;

		if (iTL & 0x01) SegaDB -= 0.4;
		if (iTL & 0x02) SegaDB -= 0.8;
		if (iTL & 0x04) SegaDB -= 1.5;
		if (iTL & 0x08) SegaDB -= 3;
		if (iTL & 0x10) SegaDB -= 6;
		if (iTL & 0x20) SegaDB -= 12;
		if (iTL & 0x40) SegaDB -= 24;
		if (iTL & 0x80) SegaDB -= 48;

		TL = pow(10.0, SegaDB / 20.0);

		SegaDB = 0;
		if (iPAN & 0x1) SegaDB -= 3;
		if (iPAN & 0x2) SegaDB -= 6;
		if (iPAN & 0x4) SegaDB -= 12;
		if (iPAN & 0x8) SegaDB -= 24;

		if (iPAN == 0xf) PAN = 0.0;
		else PAN = pow(10.0, SegaDB / 20.0);

		if (iPAN < 0x10) {
			LPAN = PAN;
			RPAN = 1.0;
		} else {
			RPAN = PAN;
			LPAN = 1.0;
		}

		if (iSDL)
			fSDL = pow(10.0, (SDLT[iSDL]) / 20.0);
		else
			fSDL = 0.0;

		SCSP->LPANTABLE[i] = FIX((4.0 * LPAN * TL * fSDL));
		SCSP->RPANTABLE[i] = FIX((4.0 * RPAN * TL * fSDL));
	}

	SCSP->ARTABLE[0] = SCSP->DRTABLE[0] = 0; /* Infinite time */
	SCSP->ARTABLE[1] = SCSP->DRTABLE[1] = 0; /* Infinite time */
	for (i = 2; i < 64; ++i) {
		double t, step, scale;
		t = ARTimes[i]; /* In ms */
		if (t != 0.0) {
			step = (1023 * 1000.0) / ((float)44100.0f * t);
			scale = (double)(1 << EG_SHIFT);
			SCSP->ARTABLE[i] = (int)(step * scale);
		} else
			SCSP->ARTABLE[i] = 1024 << EG_SHIFT;

		t = DRTimes[i]; /* In ms */
		step = (1023 * 1000.0) / ((float)44100.0f * t);
		scale = (double)(1 << EG_SHIFT);
		SCSP->DRTABLE[i] = (int)(step * scale);
	}

	/* make sure all the slots are off */
	for (i = 0; i < 32; ++i) {
		SCSP->Slots[i].slot = i;
		SCSP->Slots[i].active = 0;
		SCSP->Slots[i].active = 0;
		SCSP->Slots[i].base = NULL;
	}

	LFO_Init();
	SCSP->buffertmpl = (signed int*)auto_malloc(44100 * sizeof(signed int));
	SCSP->buffertmpr = (signed int*)auto_malloc(44100 * sizeof(signed int));
	memset(SCSP->buffertmpl, 0, 44100 * sizeof(signed int));
	memset(SCSP->buffertmpr, 0, 44100 * sizeof(signed int));

	/* no "pend" */
	SCSP[0].udata.data[0x20 / 2] = 0;
	SCSP->TimCnt[0] = 0xffff;
	SCSP->TimCnt[1] = 0xffff;
	SCSP->TimCnt[2] = 0xffff;
}

static void SCSP_UpdateSlotReg(struct _SCSP* SCSP, int s, int r)
{
	struct _SLOT* slot = SCSP->Slots + s;
	int sl;
	switch (r & 0x3f) {
	case 0 :
	case 1 :
		if (KEYONEX(slot)) {
			for (sl = 0; sl < 32; ++sl) {
				struct _SLOT* s2 = SCSP->Slots + sl;
				{
					if (KEYONB(s2) && (!s2->active || s2->EG.state == RELEASE)) {
						SCSP_StartSlot(SCSP, s2);
					}
					if (!KEYONB(s2) && s2->active) {
						SCSP_StopSlot(s2, 1);
					}
				}
			}
			slot->udata.data[0] &= ~0x1000;
		}
		break;
	case 0x10 :
	case 0x11 :
		slot->step = SCSP_Step(slot);
		break;
	case 0xA :
	case 0xB :
		slot->EG.RR = Get_DR(SCSP, 0, RR(slot));
		slot->EG.DL = 0x1f - DL(slot);
		break;
	case 0x12 :
	case 0x13 :
		Compute_LFO(slot);
		break;
	}
}

static void SCSP_UpdateReg(struct _SCSP* SCSP, int reg)
{
	switch (reg & 0x3f) {
	case 0x6 :
	case 0x7 :
		/* MIDI out: to the host (Model 2), not back into the MIDI in queue */
		SCSP->MidiOutStack[SCSP->MidiOutW++] = SCSP->udata.data[0x6 / 2] & 0xff;
		SCSP->MidiOutW &= 15;
		break;
	case 0x12 :
	case 0x13 :
	case 0x14 :
	case 0x15 :
	case 0x16 :
	case 0x17 :
		break;
	case 0x18 :
	case 0x19 :
		if (SCSP->Master || SCSP->IntMainCB) {
			SCSP->TimPris[0] = 1 << ((SCSP->udata.data[0x18 / 2] >> 8) & 0x7);
			SCSP->TimCnt[0] = (SCSP->udata.data[0x18 / 2] & 0xff) << 8;
		}
		break;
	case 0x1a :
	case 0x1b :
		if (SCSP->Master || SCSP->IntMainCB) {
			SCSP->TimPris[1] = 1 << ((SCSP->udata.data[0x1A / 2] >> 8) & 0x7);
			SCSP->TimCnt[1] = (SCSP->udata.data[0x1A / 2] & 0xff) << 8;
		}
		break;
	case 0x1C :
	case 0x1D :
		if (SCSP->Master || SCSP->IntMainCB) {
			SCSP->TimPris[2] = 1 << ((SCSP->udata.data[0x1C / 2] >> 8) & 0x7);
			SCSP->TimCnt[2] = (SCSP->udata.data[0x1C / 2] & 0xff) << 8;
		}
		break;
	case 0x22 : /* SCIRE */
	case 0x23 :

		if (SCSP->Master) {
			SCSP->udata.data[0x20 / 2] &= ~SCSP->udata.data[0x22 / 2];
			CheckPendingIRQ(SCSP);
		}
		break;
	case 0x24 :
	case 0x25 :
	case 0x26 :
	case 0x27 :
	case 0x28 :
	case 0x29 :
		if (SCSP->Master) {
			SCSP->IrqTimA = DecodeSCI(SCSP, SCITMA);
			SCSP->IrqTimBC = DecodeSCI(SCSP, SCITMB);
			SCSP->IrqMidi = DecodeSCI(SCSP, SCIMID);
		}
		break;
	}
}

static void SCSP_UpdateSlotRegR(struct _SCSP* SCSP, int slot, int reg)
{

}

static void SCSP_UpdateRegR(struct _SCSP* SCSP, int reg)
{
	switch (reg & 0x3f) {
	case 4 :
	case 5 :
	{
		/*
		 * * MOFUL/MOEMP/MIOVF/MIFUL/MIEMP and MIBUF, the oldest byte in the
		 * * input FIFO; only reading MIBUF takes the byte
		 */
		unsigned short v = SCSP->MidiStack[SCSP->MidiR];
		if (((SCSP->MidiOutW + 1) & 15) == SCSP->MidiOutR)
			v |= 0x1000;
		if (SCSP->MidiOutR == SCSP->MidiOutW)
			v |= 0x0800;
		if (((SCSP->MidiW + 1) & 31) == SCSP->MidiR)
			v |= 0x0200;
		if (SCSP->MidiR == SCSP->MidiW)
			v |= 0x0100;
		SCSP->udata.data[0x4 / 2] = v;
		if (SCSP->ReadPopsMidi) {
			/*
			 * * reading MIBUF drops the MIDI interrupt; the next event raises
			 * * it again if the FIFO still has bytes. Left raised, the sound
			 * * CPU took it again on an empty FIFO and read stale bytes as
			 * * MIDI data
			 */
			SCSP->Int68kCB(0);
			if (SCSP->MidiR != SCSP->MidiW) {
				++SCSP->MidiR;
				SCSP->MidiR &= 31;
			}
			if (SCSP->MidiR == SCSP->MidiW)
				/* input FIFO empty: no more MIDI interrupt */
				SCSP->udata.data[0x20 / 2] &= ~8;
		}
	}
	break;
	case 8 :
	case 9 :
	{
		unsigned char slot = SCSP->udata.data[0x8 / 2] >> 11;
		struct _SLOT* sl = SCSP->Slots + (slot & 0x1f);
		unsigned int CA = (sl->cur_addr >> (SHIFT + 12)) & 0xf;
		/*
		 * * SGC (envelope state) and EG (attenuation, 0x1f = silent): sound
		 * * drivers read them to know if a voice is free, and with always 0
		 * * the voice looks busy forever (Find Love used only the slot 0
		 * * and had no music)
		 */
		unsigned int SGC = sl->EG.state << 5;
		unsigned int EG = 0x1f - (sl->EG.volume >> (EG_SHIFT + 5));
		/*
		 * * a stopped slot keeps the envelope of the last note: it is silent
		 * * anyway, and the driver must see it as free
		 */
		if (!sl->active) {
			SGC = RELEASE << 5;
			EG = 0x1f;
		}
		SCSP->udata.data[0x8 / 2] &= ~(0x7ff);
		SCSP->udata.data[0x8 / 2] |= (CA << 7) | SGC | EG;
	}
	break;
	}
}

static void SCSP_w16(struct _SCSP* SCSP, unsigned int addr, unsigned short val)
{
	addr &= 0xffff;
	if (addr < 0x400) {
		int slot = addr / 0x20;
		addr &= 0x1f;
		*((unsigned short*)(SCSP->Slots[slot].udata.datab + (addr))) = val;
		SCSP_UpdateSlotReg(SCSP, slot, addr & 0x1f);
	} else if (addr < 0x430) {
		*((unsigned short*)(SCSP->udata.datab + ((addr & 0xff)))) = val;
		SCSP_UpdateReg(SCSP, addr & 0xff);
	} else if (addr >= 0x600 && addr < 0x680)
		SCSP->RINGBUF[(addr - 0x600) / 2] = val;
	/*
	 * the DSP registers (0x430-0x5ff coefficients and addresses, 0x680-0x6ff
	 * temporary memory) are not emulated: writing them as common registers
	 * or ring buffer overflowed the structure (the stream pointer included)
	 */
}

static unsigned short SCSP_r16(struct _SCSP* SCSP, unsigned int addr)
{
	unsigned short v = 0;
	addr &= 0xffff;
	if (addr < 0x400) {
		int slot = addr / 0x20;
		addr &= 0x1f;
		SCSP_UpdateSlotRegR(SCSP, slot, addr & 0x1f);
		v = *((unsigned short*)(SCSP->Slots[slot].udata.datab + (addr)));
	} else if (addr < 0x430) {
		SCSP_UpdateRegR(SCSP, addr & 0xff);
		v = *((unsigned short*)(SCSP->udata.datab + ((addr & 0xff))));
	} else if (addr >= 0x600 && addr < 0x680)
		v = SCSP->RINGBUF[(addr - 0x600) / 2];
	return v;
}

#define REVSIGN(v) ((~v) + 1)

void SCSP_TimersAddTicks(struct _SCSP* SCSP, int ticks)
{
	int i;
	static const int pend_bit[3] = { 0x40, 0x80, 0x100 };

	/*
	 * the timers are 8 bit counters incrementing at 44.1 kHz / 2^prescaler. At
	 * the overflow they raise their pending bit and go on counting from 0, they
	 * never stop: a sound driver can acknowledge the pending bit before polling
	 * it (Find Love timer A, acknowledged by the handler of the timer B), and
	 * then it has to wait the next overflow to find it again
	 */
	for (i = 0; i < 3; ++i) {
		SCSP->TimCnt[i] += ticks << (8 - ((SCSP->udata.data[(0x18 + i * 2) / 2] >> 8) & 0x7));
		if (SCSP->TimCnt[i] > 0xffff) {
			SCSP->TimCnt[i] &= 0xffff;
			SCSP->udata.data[0x20 / 2] |= pend_bit[i];
			SCSP->udata.data[0x2c / 2] |= pend_bit[i];
		}
		SCSP->udata.data[(0x18 + i * 2) / 2] &= 0xff00;
		SCSP->udata.data[(0x18 + i * 2) / 2] |= SCSP->TimCnt[i] >> 8;
	}
}

static signed int* bufl1, * bufr1;
#define SCSPNAME(_8bit, lfo, alfo, loop) \
	static void SCSP_Update ## _8bit ## lfo ## alfo ## loop(struct _SCSP* SCSP, struct _SLOT* slot, unsigned int Enc, unsigned int nsamples)

#define SCSPTMPL(_8bit, lfo, alfo, loop) \
	SCSPNAME(_8bit, lfo, alfo, loop) \
	{ \
		signed int sample; \
		UINT32 addr; \
		unsigned int s; \
		for (s = 0; s < nsamples; ++s) \
		{ \
			int step = slot->step; \
			if (!slot->active) \
			return; \
			if (lfo) \
			{ \
				step = step * PLFO_Step(&(slot->PLFO)); \
				step >>= SHIFT; \
			} \
			addr = slot->cur_addr >> SHIFT; \
			{ \
				UINT32 next = addr + 1; \
				int fraction = slot->cur_addr & ((1 << SHIFT) - 1); \
				int p1, p2; \
				if (next >= LEA(slot)) \
				next = loop == 1 ? LSA(slot) : addr; \
				if (_8bit) \
				{ \
					/* PCM bytes share the sound CPU's word-organized RAM. */ \
					UINT32 base = slot->base - SCSP->SCSPRAM; \
					const INT8* ram = (const INT8*)SCSP->SCSPRAM; \
					p1 = ram[BYTE_XOR_BE(base + addr)] * 256; \
					p2 = ram[BYTE_XOR_BE(base + next)] * 256; \
				} \
				else \
				{ \
					const INT16* ram = (const INT16*)slot->base; \
					p1 = ram[addr]; \
					p2 = ram[next]; \
				} \
				sample = p1 + (((p2 - p1) * fraction) >> SHIFT); \
			} \
			slot->cur_addr += step; \
			addr = slot->cur_addr >> SHIFT; \
			if (loop == 0) \
			{ \
				if (addr > LEA(slot)) \
				{ \
					SCSP_StopSlot(slot, 0); \
				} \
			} \
			if (loop == 1) \
			{ \
				if (addr >= LEA(slot)) \
				slot->cur_addr = LSA(slot) << SHIFT; \
			} \
			if (loop == 2) \
			{ \
				if (addr >= LEA(slot)) \
				{ \
					slot->cur_addr = LEA(slot) << SHIFT; \
					slot->step = REVSIGN(slot->step); \
				} \
				if (addr < LSA(slot) || (addr & 0x80000000)) \
				slot->cur_addr = LEA(slot) << SHIFT; \
			} \
			if (loop == 3) \
			{ \
				if (addr >= LEA(slot)) /*reached end, reverse till start*/ \
				{ \
					slot->cur_addr = LEA(slot) << SHIFT; \
					slot->step = REVSIGN(slot->step); \
				} \
				if (addr <= LSA(slot) || (addr & 0x80000000)) /*reached start or negative*/ \
				{ \
					slot->cur_addr = LSA(slot) << SHIFT; \
					slot->step = REVSIGN(slot->step); \
				} \
			} \
			if (alfo) \
			{ \
				sample = sample * ALFO_Step(&(slot->ALFO)); \
				sample >>= SHIFT; \
			} \
			*RBUFDST = sample; \
 \
			{ \
				int attack = slot->EG.state == ATTACK; \
				int gain = EG_Update(slot); \
				if (!attack) \
				gain = envelope_gain[gain >> (SHIFT - 10)]; \
				sample = (sample * gain) >> SHIFT; \
			} \
 \
			*bufl1 = *bufl1 + ((sample * SCSP->LPANTABLE[Enc]) >> SHIFT); \
			*bufr1 = *bufr1 + ((sample * SCSP->RPANTABLE[Enc]) >> SHIFT); \
			++bufl1; \
			++bufr1; \
		} \
	}

SCSPTMPL(0, 0, 0, 0)
SCSPTMPL(0, 0, 0, 1)
SCSPTMPL(0, 0, 0, 2)
SCSPTMPL(0, 0, 0, 3)
SCSPTMPL(0, 0, 1, 0)
SCSPTMPL(0, 0, 1, 1)
SCSPTMPL(0, 0, 1, 2)
SCSPTMPL(0, 0, 1, 3)
SCSPTMPL(0, 1, 0, 0)
SCSPTMPL(0, 1, 0, 1)
SCSPTMPL(0, 1, 0, 2)
SCSPTMPL(0, 1, 0, 3)
SCSPTMPL(0, 1, 1, 0)
SCSPTMPL(0, 1, 1, 1)
SCSPTMPL(0, 1, 1, 2)
SCSPTMPL(0, 1, 1, 3)
SCSPTMPL(1, 0, 0, 0)
SCSPTMPL(1, 0, 0, 1)
SCSPTMPL(1, 0, 0, 2)
SCSPTMPL(1, 0, 0, 3)
SCSPTMPL(1, 0, 1, 0)
SCSPTMPL(1, 0, 1, 1)
SCSPTMPL(1, 0, 1, 2)
SCSPTMPL(1, 0, 1, 3)
SCSPTMPL(1, 1, 0, 0)
SCSPTMPL(1, 1, 0, 1)
SCSPTMPL(1, 1, 0, 2)
SCSPTMPL(1, 1, 0, 3)
SCSPTMPL(1, 1, 1, 0)
SCSPTMPL(1, 1, 1, 1)
SCSPTMPL(1, 1, 1, 2)
SCSPTMPL(1, 1, 1, 3)

#undef SCSPTMPL
#define SCSPTMPL(_8bit, lfo, alfo, loop) \
	SCSP_Update ## _8bit ## lfo ## alfo ## loop,

typedef void (*_SCSPUpdateModes)(struct _SCSP*, struct _SLOT*, unsigned int, unsigned int);

_SCSPUpdateModes SCSPUpdateModes[] =
{
	SCSPTMPL(0, 0, 0, 0)
	SCSPTMPL(0, 0, 0, 1)
	SCSPTMPL(0, 0, 0, 2)
	SCSPTMPL(0, 0, 0, 3)
	SCSPTMPL(0, 0, 1, 0)
	SCSPTMPL(0, 0, 1, 1)
	SCSPTMPL(0, 0, 1, 2)
	SCSPTMPL(0, 0, 1, 3)
	SCSPTMPL(0, 1, 0, 0)
	SCSPTMPL(0, 1, 0, 1)
	SCSPTMPL(0, 1, 0, 2)
	SCSPTMPL(0, 1, 0, 3)
	SCSPTMPL(0, 1, 1, 0)
	SCSPTMPL(0, 1, 1, 1)
	SCSPTMPL(0, 1, 1, 2)
	SCSPTMPL(0, 1, 1, 3)
	SCSPTMPL(1, 0, 0, 0)
	SCSPTMPL(1, 0, 0, 1)
	SCSPTMPL(1, 0, 0, 2)
	SCSPTMPL(1, 0, 0, 3)
	SCSPTMPL(1, 0, 1, 0)
	SCSPTMPL(1, 0, 1, 1)
	SCSPTMPL(1, 0, 1, 2)
	SCSPTMPL(1, 0, 1, 3)
	SCSPTMPL(1, 1, 0, 0)
	SCSPTMPL(1, 1, 0, 1)
	SCSPTMPL(1, 1, 0, 2)
	SCSPTMPL(1, 1, 0, 3)
	SCSPTMPL(1, 1, 1, 0)
	SCSPTMPL(1, 1, 1, 1)
	SCSPTMPL(1, 1, 1, 2)
	SCSPTMPL(1, 1, 1, 3)
};

static void SCSP_DoMasterSamples(struct _SCSP* SCSP, int nsamples)
{
	stream_sample_t* bufr, * bufl;
	int sl, s;

	for (sl = 0; sl < 32; ++sl) {
		bufr1 = SCSP->buffertmpr;
		bufl1 = SCSP->buffertmpl;

		if (SCSP->Slots[sl].active) {
			struct _SLOT* slot = SCSP->Slots + sl;
			unsigned short Enc = ((TL(slot)) << 0x0) | ((DIPAN(slot)) << 0x8) | ((DISDL(slot)) << 0xd);
			unsigned int mode = LPCTL(slot);

			RBUFDST = SCSP->RINGBUF + SCSP->BUFPTR;
			if (PLFOS(slot))
				mode |= 8;
			if (ALFOS(slot))
				mode |= 4;
			if (PCM8B(slot))
				mode |= 0x10;

			SCSPUpdateModes[mode](SCSP, slot, Enc, nsamples);

			++SCSP->BUFPTR;
			SCSP->BUFPTR &= 63;
		}
	}

	bufr = bufferr;
	bufl = bufferl;
	bufr1 = SCSP->buffertmpr;
	bufl1 = SCSP->buffertmpl;
	for (s = 0; s < nsamples; ++s) {
		signed int smpl = *bufl1 >> 2;
		signed int smpr = *bufr1 >> 2;

		{
			SCSP_TimersAddTicks(SCSP, 1);
			CheckPendingIRQ(SCSP);
			CheckMainIRQ(SCSP);
		}

		*bufl = ICLIP16(smpl);
		*bufr = ICLIP16(smpr);
		*bufl1 = 0;
		*bufr1 = 0;
		++bufl;
		++bufr;
		++bufl1;
		++bufr1;

	}
}

static void dma_scsp(struct _SCSP* SCSP)
{
	UINT16 tmp_dma[3], * scsp_regs;
	int dgate, ddir;

	scsp_regs = (UINT16*)SCSP->udata.datab;
	/* DMA can overwrite its own registers; retain the transfer direction. */
	dgate = scsp_dgate;
	ddir = scsp_ddir;

	logerror("SCSP: DMA transfer START\n"
		"DMEA: %04x DRGA: %04x DTLG: %04x\n"
		"DGATE: %d  DDIR: %d\n", SCSP->scsp_dmea, SCSP->scsp_drga, SCSP->scsp_dtlg, scsp_dgate ? 1 : 0, scsp_ddir ? 1 : 0);

	/*
	 * Copy the dma values in a temp storage for resuming later *
	 * (DMA *can't* overwrite his parameters).
	 */
	if (!ddir) {
		tmp_dma[0] = scsp_regs[0x412 / 2];
		tmp_dma[1] = scsp_regs[0x414 / 2];
		tmp_dma[2] = scsp_regs[0x416 / 2];
	}

	if (ddir) {
		for (; SCSP->scsp_dtlg > 0; SCSP->scsp_dtlg -= 2) {
			/* Use the owning chip: DMA may also be started by the sub CPU. */
			if (SCSP->IntMainCB)
				((UINT16*)SCSP->SCSPRAM)[(SCSP->scsp_dmea & 0x7ffff) / 2] = dgate ? 0 : SCSP_r16(SCSP, SCSP->scsp_drga);
			else
				program_write_word(SCSP->scsp_dmea, program_read_word(0x100000 | SCSP->scsp_drga));
			SCSP->scsp_dmea += 2;
			SCSP->scsp_drga += 2;
		}
	} else {
		for (; SCSP->scsp_dtlg > 0; SCSP->scsp_dtlg -= 2) {
			if (SCSP->IntMainCB)
				SCSP_w16(SCSP, SCSP->scsp_drga, dgate ? 0 : ((UINT16*)SCSP->SCSPRAM)[(SCSP->scsp_dmea & 0x7ffff) / 2]);
			else
				program_write_word(0x100000 | SCSP->scsp_drga, program_read_word(SCSP->scsp_dmea));
			SCSP->scsp_dmea += 2;
			SCSP->scsp_drga += 2;
		}
	}

	/* Resume the values */
	if (!ddir) {
		scsp_regs[0x412 / 2] = tmp_dma[0];
		scsp_regs[0x414 / 2] = tmp_dma[1];
		scsp_regs[0x416 / 2] = tmp_dma[2];
	}

	/* Job done,request a dma end irq */
	if (SCSP->IntMainCB) {
		SCSP->udata.data[0x2c / 2] |= 0x10;
		CheckMainIRQ(SCSP);
	} else if (scsp_regs[0x41e / 2] & 0x10)
		cpunum_set_input_line(2, dma_transfer_end, HOLD_LINE);
}

int SCSP_IRQCB(void* param)
{
	CheckPendingIRQ(param);
	return -1;
}

static void SCSP_Update(void* param, stream_sample_t** inputs, stream_sample_t** buf, int samples)
{
	struct _SCSP* SCSP = param;
	bufferl = buf[0];
	bufferr = buf[1];
	length = samples;
	SCSP_DoMasterSamples(SCSP, samples);
}

/**
 * Set the pointers to the tables of the LFO after loading a state
 */
static void SCSP_postload(void* param)
{
	struct _SCSP* SCSP = param;
	int i;

	for (i = 0; i < 32; ++i)
		Compute_LFO(&SCSP->Slots[i]);
}

static void* scsp_start(int sndindex, int clock, const void* config)
{
	const struct SCSPinterface* intf;

	struct _SCSP* SCSP;
	int i;

	SCSP = auto_malloc(sizeof(*SCSP));
	memset(SCSP, 0, sizeof(*SCSP));

	intf = config;

	/* init the emulation */
	SCSP_Init(SCSP, intf);

	/* set up the IRQ callbacks */
	{
		SCSP->Int68kCB = intf->irq_callback;
		SCSP->IntMainCB = intf->main_irq_callback;

		SCSP->stream = stream_create(0, 2, 44100, SCSP, SCSP_Update);
	}

	/* state save (90ff2b28) */
	state_save_register_item_array("scsp", sndindex, SCSP->udata.data);
	state_save_register_item_array("scsp", sndindex, SCSP->RINGBUF);
	state_save_register_item("scsp", sndindex, SCSP->BUFPTR);
	state_save_register_item("scsp", sndindex, SCSP->MainIRQ);
	state_save_register_item("scsp", sndindex, SCSP->IrqTimA);
	state_save_register_item("scsp", sndindex, SCSP->IrqTimBC);
	state_save_register_item("scsp", sndindex, SCSP->IrqMidi);
	state_save_register_item("scsp", sndindex, SCSP->MidiOutW);
	state_save_register_item("scsp", sndindex, SCSP->MidiOutR);
	state_save_register_item_array("scsp", sndindex, SCSP->MidiStack);
	state_save_register_item_array("scsp", sndindex, SCSP->MidiOutStack);
	state_save_register_item("scsp", sndindex, SCSP->MidiW);
	state_save_register_item("scsp", sndindex, SCSP->MidiR);
	state_save_register_item_array("scsp", sndindex, SCSP->TimPris);
	state_save_register_item_array("scsp", sndindex, SCSP->TimCnt);
	state_save_register_item("scsp", sndindex, SCSP->scsp_dmea);
	state_save_register_item("scsp", sndindex, SCSP->scsp_drga);
	state_save_register_item("scsp", sndindex, SCSP->scsp_dtlg);
	for (i = 0; i < 32; ++i) {
		struct _SLOT* slot = &SCSP->Slots[i];
		int inst = sndindex * 32 + i;

		state_save_register_item_array("scsp_slot", inst, slot->udata.data);
		state_save_register_item("scsp_slot", inst, slot->active);
		state_save_register_item_ptr("scsp_slot", inst, slot->base);
		state_save_register_item("scsp_slot", inst, slot->cur_addr);
		state_save_register_item("scsp_slot", inst, slot->step);
		state_save_register_item("scsp_slot", inst, slot->EG.volume);
		state_save_register_memory("scsp_slot", inst, "slot->EG.state", &slot->EG.state, sizeof(slot->EG.state), 1);
		state_save_register_item("scsp_slot", inst, slot->EG.step);
		state_save_register_item("scsp_slot", inst, slot->EG.AR);
		state_save_register_item("scsp_slot", inst, slot->EG.D1R);
		state_save_register_item("scsp_slot", inst, slot->EG.D2R);
		state_save_register_item("scsp_slot", inst, slot->EG.RR);
		state_save_register_item("scsp_slot", inst, slot->EG.DL);
		state_save_register_item("scsp_slot", inst, slot->EG.EGHOLD);
		state_save_register_item("scsp_slot", inst, slot->EG.LPLINK);
		state_save_register_item("scsp_slot", inst, slot->PLFO.phase);
		state_save_register_item("scsp_slot", inst, slot->ALFO.phase);
		state_save_register_item("scsp_slot", inst, slot->Prev);
	}
	state_save_register_func_postload_ptr(SCSP_postload, SCSP);

	return SCSP;
}

void SCSP_set_ram_base(int which, void* base)
{
	struct _SCSP* SCSP = sndti_token(SOUND_SCSP, which);
	if (SCSP)
		SCSP->SCSPRAM = base;
}

READ16_HANDLER(SCSP_0_r)
{
	struct _SCSP* SCSP = sndti_token(SOUND_SCSP, 0);

	UINT16 v;

	stream_update(SCSP->stream, 0);

	SCSP->ReadPopsMidi = !(mem_mask & 0x00ff);
	v = SCSP_r16(SCSP, offset * 2);
	SCSP->ReadPopsMidi = 0;
	return v;
}

extern UINT32* stv_scu;

static void SCSP_write(struct _SCSP* SCSP, offs_t offset, UINT16 data, UINT16 mem_mask)
{
	UINT16 tmp, * scsp_regs;
	UINT16 pending;

	stream_update(SCSP->stream, 0);

	pending = SCSP->udata.data[0x2c / 2];
	tmp = SCSP_r16(SCSP, offset * 2);
	COMBINE_DATA(&tmp);
	SCSP_w16(SCSP, offset * 2, tmp);

	scsp_regs = (UINT16*)SCSP->udata.datab;

	switch (offset * 2) {
	/* check DMA */
	case 0x412 :
		/* DMEA [15:1] */
		/* Sound memory address */
		SCSP->scsp_dmea = (((scsp_regs[0x414 / 2] & 0xf000) >> 12) * 0x10000) | (scsp_regs[0x412 / 2] & 0xfffe);
		break;
	case 0x414 :
		/* DMEA [19:16] */
		SCSP->scsp_dmea = (((scsp_regs[0x414 / 2] & 0xf000) >> 12) * 0x10000) | (scsp_regs[0x412 / 2] & 0xfffe);
		/* DRGA [11:1] */
		/* Register memory address */
		SCSP->scsp_drga = scsp_regs[0x414 / 2] & 0x0ffe;
		break;
	case 0x416 :
		/* DGATE[14] */
		/* DDIR[13] */
		/* if 0 sound_mem -> reg */
		/* if 1 sound_mem <- reg */
		/* DEXE[12] */
		/* starting bit */
		/* DTLG[11:1] */
		/* size of transfer */
		SCSP->scsp_dtlg = scsp_regs[0x416 / 2] & 0x0ffe;
		if (scsp_dexe) {
			dma_scsp(SCSP);
			scsp_regs[0x416 / 2] ^= 0x1000; /* disable starting bit */
		}
		break;
	/* check main cpu IRQ */
	case 0x42a :
		if (!SCSP->IntMainCB && stv_scu && !(stv_scu[40] & 0x40) /*&& scsp_regs[0x42c/2] & 0x20*/) { /*Main CPU allow sound irq*/
			cpunum_set_input_line_and_vector(0, 9, HOLD_LINE, 0x46);
			logerror("SCSP: Main CPU interrupt\n");
		}
		break;
	case 0x42c :
		SCSP->udata.data[0x2c / 2] = pending | (data & ~mem_mask & 0x20);
		break;
	case 0x42e :
		SCSP->udata.data[0x2c / 2] &= ~(data & ~mem_mask);
		break;
	}
	CheckMainIRQ(SCSP);
}

WRITE16_HANDLER(SCSP_0_w)
{
	SCSP_write(sndti_token(SOUND_SCSP, 0), offset, data, mem_mask);
}

READ16_HANDLER(SCSP_1_r)
{
	struct _SCSP* SCSP = sndti_token(SOUND_SCSP, 1);
	stream_update(SCSP->stream, 0);
	return SCSP_r16(SCSP, offset * 2);
}

WRITE16_HANDLER(SCSP_1_w)
{
	SCSP_write(sndti_token(SOUND_SCSP, 1), offset, data, mem_mask);
}

WRITE16_HANDLER(SCSP_MidiIn)
{
	struct _SCSP* SCSP = sndti_token(SOUND_SCSP, 0);
	SCSP->MidiStack[SCSP->MidiW++] = data;
	SCSP->MidiW &= 31;
	CheckPendingIRQ(SCSP);
}

/**
 * Free room in the MIDI in queue
 */
int SCSP_MidiInFree(void)
{
	struct _SCSP* SCSP = sndti_token(SOUND_SCSP, 0);
	return 31 - ((SCSP->MidiW - SCSP->MidiR) & 31);
}

/**
 * Bytes sent by the sound CPU waiting to be read
 */
int SCSP_MidiOutAvail(void)
{
	struct _SCSP* SCSP = sndti_token(SOUND_SCSP, 0);
	return (SCSP->MidiOutW - SCSP->MidiOutR) & 15;
}

READ16_HANDLER(SCSP_MidiOutR)
{
	struct _SCSP* SCSP = sndti_token(SOUND_SCSP, 0);
	unsigned char val;

	if (SCSP->MidiOutR == SCSP->MidiOutW)
		return 0;
	val = SCSP->MidiOutStack[SCSP->MidiOutR++];
	SCSP->MidiOutR &= 15;
	return val;
}

static void scsp_set_info(void* token, UINT32 state, sndinfo* info)
{
	switch (state) {
	/* no parameters to set */
	}
}

void scsp_get_info(void* token, UINT32 state, sndinfo* info)
{
	switch (state) {
	/* the following bits of info are returned as 64-bit signed integers */

	/* the following bits of info are returned as pointers to data or functions */
	case SNDINFO_PTR_SET_INFO :                                              info->set_info = scsp_set_info; break;
	case SNDINFO_PTR_START :                                                 info->start = scsp_start; break;
	case SNDINFO_PTR_STOP : /* Nothing */ break;
	case SNDINFO_PTR_RESET : /* Nothing */ break;

	/* the following bits of info are returned as NULL-terminated strings */
	case SNDINFO_STR_NAME :                                                  info->s = "SCSP"; break;
	case SNDINFO_STR_CORE_FAMILY :                                   info->s = "Sega/Yamaha custom"; break;
	case SNDINFO_STR_CORE_VERSION :                                  info->s = "1.0"; break;
	case SNDINFO_STR_CORE_FILE :                                             info->s = __FILE__; break;
	case SNDINFO_STR_CORE_CREDITS :                                  info->s = "Copyright (c) 2004, The MAME Team"; break;
	}
}

