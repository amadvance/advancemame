// license:BSD-3-Clause
// copyright-holders:Peter Trauner
#ifndef __SID_H_
#define __SID_H_

/*
 * approximation of the sid6581 chip
 * this part is for one chip,
 */

#include "sound/sid6581.h"
#include "sidvoice.h"
#include "streams.h"

/* private area */
typedef struct _SID6581
{
    sound_stream *mixer_channel; /* mame stream/ mixer channel */

    int (*ad_read) (int which);
    SIDTYPE type;
    UINT32 clock;

    UINT16 PCMfreq; /* samplerate of the current systems soundcard/DAC */
    UINT32 PCMsid, PCMsidNoise;

	int reg[0x20];

/* bool sidKeysOn[0x20], sidKeysOff[0x20]; */

	UINT8 masterVolume;
	UINT16 masterVolumeAmplIndex;


	struct
	{
		bool Enabled;
		UINT8 Type, CurType;
		float Dy, ResDy;
		UINT16 Value;
	} filter;

	sidOperator optr1, optr2, optr3;
    int optr3_outputmask;
} SID6581;

void sid6581_init (SID6581 *This);

bool sidEmuReset(SID6581 *This);

int sid6581_port_r (SID6581 *This, int offset);
void sid6581_port_w (SID6581 *This, int offset, int data);

void sid_set_type(SID6581 *This, SIDTYPE type);

void initMixerEngine(void);
void filterTableInit(void);
extern void MixerInit(bool threeVoiceAmplify);

void sidEmuFillBuffer(SID6581 *This, stream_sample_t *buffer, UINT32 bufferLen );


#endif
