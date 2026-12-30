// license:BSD-3-Clause
// copyright-holders:Zsolt Vasvari

#include "sound/discrete.h"

extern mame_timer* croak_timer;

extern unsigned char* vicdual_characterram;
PALETTE_INIT(vicdual);
WRITE8_HANDLER(vicdual_characterram_w);
READ8_HANDLER(vicdual_characterram_r);
WRITE8_HANDLER(vicdual_palette_bank_w);
VIDEO_UPDATE(vicdual);

extern const char* carnival_sample_names[];
void carnival_sh_start(void);
WRITE8_HANDLER(carnival_audio_1_w);
WRITE8_HANDLER(carnival_audio_2_w);
READ8_HANDLER(carnival_music_port_t1_r);
WRITE8_HANDLER(carnival_music_port_1_w);
WRITE8_HANDLER(carnival_music_port_2_w);

extern const char* depthch_sample_names[];
WRITE8_HANDLER(depthch_sh_port1_w);

extern const char* invinco_sample_names[];
WRITE8_HANDLER(invinco_sh_port2_w);

extern const char* pulsar_sample_names[];
WRITE8_HANDLER(pulsar_sh_port1_w);
WRITE8_HANDLER(pulsar_sh_port2_w);

WRITE8_HANDLER(frogs_sh_port2_w);
void croak_callback(int param);

extern struct Samplesinterface frogs_samples_interface;
extern struct discrete_sound_block frogs_discrete_interface[];

extern struct discrete_sound_block headon_discrete_interface[];
WRITE8_HANDLER(headon_audio_w);

extern const char* nsub_sample_names[];
extern const char* tranqgun_sample_names[];
void vicdual_sample_reset(void);
WRITE8_HANDLER(nsub_audio_w);
WRITE8_HANDLER(tranqgun_audio_w);
PALETTE_INIT(nsub);
VIDEO_UPDATE(nsub);
WRITE8_HANDLER(nsub_palette_bank_w);

void vicdual_video_state_save_register(void);

void vicdual_sound_state_save_register(void);

