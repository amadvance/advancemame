// license:BSD-3-Clause
// copyright-holders:Nicola Salmoria,Hiromitsu Shioya
/*
 * Konami PCM controller
 */

/*
 *   Changelog, Hiromitsu Shioya 02/05/2002
 *   fix start address decode timing. (sample loop bug.)
 *
 *     Changelog, Mish, August 1999:
 *         Removed interface support for different memory regions per channel.
 *         Removed interface support for differing channel volume.
 *
 *         Added bankswitching.
 *         Added support for multiple chips.
 *
 *         (Nb:  Should different memory regions per channel be needed
 *         the bankswitching function can set this up).
 *
 * NS990821
 * support for the K007232_VOL() macro.
 * added external port callback, and functions to set the volume of the channels
 */

#include "sndintrf.h"
#include "streams.h"
#include "k007232.h"
#include <math.h>

#define  KDAC_A_PCM_MAX (2) /* Channels per chip */

typedef struct kdacApcm {
	unsigned char vol[KDAC_A_PCM_MAX][2]; /* volume for the left and right channel */
	unsigned int addr[KDAC_A_PCM_MAX];
	unsigned int start[KDAC_A_PCM_MAX];
	unsigned int step[KDAC_A_PCM_MAX];
	unsigned int bank[KDAC_A_PCM_MAX];
	int play[KDAC_A_PCM_MAX];

	unsigned char wreg[0x10]; /* write data */
	unsigned char* pcmbuf[2]; /* Channel A & B pointers */
	UINT32 pcmbuf_offset[2]; /* offsets of pcmbuf, used only by the save states */

	unsigned int clock; /* chip clock */
	unsigned int pcmlimit;

	sound_stream* stream;
	const struct K007232_interface* intf;
	float fncode[0x200];
} KDAC_A_PCM;

#define   BASE_SHIFT (12)

static void KDAC_A_make_fncode(struct kdacApcm* info)
{
	int i;
	for ( i = 0; i < 0x200; i++ ) {
		info->fncode[i] = ((0x200 * 55.2) / (0x200 - i)) / (440.00 / 2);
	}

}

static void KDAC_A_update(void* param, stream_sample_t** inputs, stream_sample_t** buffer, int buffer_len)
{
	struct kdacApcm* info = param;
	int i;

	memset(buffer[0], 0, buffer_len * sizeof(*buffer[0]));
	memset(buffer[1], 0, buffer_len * sizeof(*buffer[1]));

	for ( i = 0; i < KDAC_A_PCM_MAX; i++ ) {
		if (info->play[i]) {
			int volA, volB, j, out;
			unsigned int addr, old_addr;

			/* PCM setup */
			addr = info->start[i] + ((info->addr[i] >> BASE_SHIFT) & 0x000fffff);
			volA = info->vol[i][0] * 2;
			volB = info->vol[i][1] * 2;

			for ( j = 0; j < buffer_len; j++ ) {
				old_addr = addr;
				addr = info->start[i] + ((info->addr[i] >> BASE_SHIFT) & 0x000fffff);
				while (old_addr <= addr) {
					if ((info->pcmbuf[i][old_addr] & 0x80) || old_addr >= info->pcmlimit) {
						/* end of sample */

						if (info->wreg[0x0d] & (1 << i)) {
							/* loop to the beginning */
							info->start[i] =
								((((unsigned int)info->wreg[i * 0x06 + 0x04] << 16) & 0x00010000) |
								(((unsigned int)info->wreg[i * 0x06 + 0x03] << 8) & 0x0000ff00) |
								(((unsigned int)info->wreg[i * 0x06 + 0x02]) & 0x000000ff) |
								info->bank[i]);
							addr = info->start[i];
							info->addr[i] = 0;
							old_addr = addr; /* skip loop */
						} else {
							/* stop sample */
							info->play[i] = 0;
						}
						break;
					}

					old_addr++;
				}

				if (info->play[i] == 0)
					break;

				info->addr[i] += info->step[i];

				out = (info->pcmbuf[i][addr] & 0x7f) - 0x40;

				buffer[0][j] += out * volA;
				buffer[1][j] += out * volB;
			}
		}
	}
}

/* the pointers to the banks of the ROM are saved as offsets */
static void k007232_presave(void* param)
{
	struct kdacApcm* info = param;
	unsigned char* base = memory_region(info->intf->bank);

	info->pcmbuf_offset[0] = info->pcmbuf[0] - base;
	info->pcmbuf_offset[1] = info->pcmbuf[1] - base;
}

static void k007232_postload(void* param)
{
	struct kdacApcm* info = param;
	unsigned char* base = memory_region(info->intf->bank);

	info->pcmbuf[0] = base + info->pcmbuf_offset[0];
	info->pcmbuf[1] = base + info->pcmbuf_offset[1];
}

/**
 * Register the state of the chip
 */
static void k007232_state_save_register(struct kdacApcm* info, int index)
{
	state_save_register_item_2d_array("k007232", index, info->vol);
	state_save_register_item_array("k007232", index, info->addr);
	state_save_register_item_array("k007232", index, info->start);
	state_save_register_item_array("k007232", index, info->step);
	state_save_register_item_array("k007232", index, info->bank);
	state_save_register_item_array("k007232", index, info->play);
	state_save_register_item_array("k007232", index, info->wreg);
	state_save_register_func_presave_ptr(k007232_presave, info);
	state_save_register_func_postload_ptr(k007232_postload, info);
}

static void* k007232_start(int sndindex, int clock, const void* config)
{
	int i;
	struct kdacApcm* info;

	info = auto_malloc(sizeof(*info));
	memset(info, 0, sizeof(*info));

	info->intf = config;

	/* Set up the chips */

	info->pcmbuf[0] = (unsigned char*)memory_region(info->intf->bank);
	info->pcmbuf[1] = (unsigned char*)memory_region(info->intf->bank);
	info->pcmlimit = (unsigned int)memory_region_length(info->intf->bank);

	info->clock = clock;

	for ( i = 0; i < KDAC_A_PCM_MAX; i++ ) {
		info->start[i] = 0;
		info->step[i] = 0;
		info->play[i] = 0;
		info->bank[i] = 0;
	}
	info->vol[0][0] = 255; /* channel A output to output A */
	info->vol[0][1] = 0;
	info->vol[1][0] = 0;
	info->vol[1][1] = 255; /* channel B output to output B */

	for ( i = 0; i < 0x10; i++ ) info->wreg[i] = 0;

	info->stream = stream_create(0, 2, Machine->sample_rate, info, KDAC_A_update);

	KDAC_A_make_fncode(info);

	k007232_state_save_register(info, sndindex);

	return info;
}

static void K007232_WriteReg(int r, int v, int chip)
{
	struct kdacApcm* info = sndti_token(SOUND_K007232, chip);
	int data;

	stream_update(info->stream, 0);

	info->wreg[r] = v; /* stock write data */

	if (r == 0x0c) {
		/* external port, usually volume control */
		if (info->intf->portwritehandler) (*info->intf->portwritehandler)(v);
		return;
	} else if (r == 0x0d) {
		/* loopflag. */
		return;
	} else {
		int reg_port;

		reg_port = 0;
		if (r >= 0x06) {
			reg_port = 1;
			r -= 0x06;
		}

		switch (r) {
		case 0x00 :
		case 0x01 :
			/* address step */
			data = (((((unsigned int)info->wreg[reg_port * 0x06 + 0x01]) << 8) & 0x0100) | (((unsigned int)info->wreg[reg_port * 0x06 + 0x00]) & 0x00ff));

			info->step[reg_port] =
				((7850.0 / (float)Machine->sample_rate)) *
				info->fncode[data] *
				((float)info->clock / (float)4000000) *
				(1 << BASE_SHIFT);
			break;

		case 0x02 :
		case 0x03 :
		case 0x04 :
			break;
		case 0x05 :
			/* start address */
			info->start[reg_port] =
				((((unsigned int)info->wreg[reg_port * 0x06 + 0x04] << 16) & 0x00010000) |
				(((unsigned int)info->wreg[reg_port * 0x06 + 0x03] << 8) & 0x0000ff00) |
				(((unsigned int)info->wreg[reg_port * 0x06 + 0x02]) & 0x000000ff) |
				info->bank[reg_port]);
			if (info->start[reg_port] < info->pcmlimit) {
				info->play[reg_port] = 1;
				info->addr[reg_port] = 0;
			}
			break;
		}
	}
}

static int K007232_ReadReg(int r, int chip)
{
	struct kdacApcm* info = sndti_token(SOUND_K007232, chip);
	int ch = 0;

	if (r == 0x0005 || r == 0x000b) {
		ch = r / 0x0006;
		r = ch * 0x0006;

		info->start[ch] =
			((((unsigned int)info->wreg[r + 0x04] << 16) & 0x00010000) |
			(((unsigned int)info->wreg[r + 0x03] << 8) & 0x0000ff00) |
			(((unsigned int)info->wreg[r + 0x02]) & 0x000000ff) |
			info->bank[ch]);

		if (info->start[ch] < info->pcmlimit) {
			info->play[ch] = 1;
			info->addr[ch] = 0;
		}
	}
	return 0;
}

WRITE8_HANDLER(K007232_write_port_0_w)
{
	K007232_WriteReg(offset, data, 0);
}

READ8_HANDLER(K007232_read_port_0_r)
{
	return K007232_ReadReg(offset, 0);
}

WRITE8_HANDLER(K007232_write_port_1_w)
{
	K007232_WriteReg(offset, data, 1);
}

READ8_HANDLER(K007232_read_port_1_r)
{
	return K007232_ReadReg(offset, 1);
}

WRITE8_HANDLER(K007232_write_port_2_w)
{
	K007232_WriteReg(offset, data, 2);
}

READ8_HANDLER(K007232_read_port_2_r)
{
	return K007232_ReadReg(offset, 2);
}

void K007232_set_volume(int chip, int channel, int volumeA, int volumeB)
{
	struct kdacApcm* info = sndti_token(SOUND_K007232, chip);
	info->vol[channel][0] = volumeA;
	info->vol[channel][1] = volumeB;
}

void K007232_set_bank(int chip, int chABank, int chBBank)
{
	struct kdacApcm* info = sndti_token(SOUND_K007232, chip);
	info->bank[0] = chABank << 17;
	info->bank[1] = chBBank << 17;
}

static void k007232_set_info(void* token, UINT32 state, sndinfo* info)
{
	switch (state) {
	/* no parameters to set */
	}
}

void k007232_get_info(void* token, UINT32 state, sndinfo* info)
{
	switch (state) {
	/* the following bits of info are returned as 64-bit signed integers */

	/* the following bits of info are returned as pointers to data or functions */
	case SNDINFO_PTR_SET_INFO :                                              info->set_info = k007232_set_info; break;
	case SNDINFO_PTR_START :                                                 info->start = k007232_start; break;
	case SNDINFO_PTR_STOP : /* nothing */ break;
	case SNDINFO_PTR_RESET : /* nothing */ break;

	/* the following bits of info are returned as NULL-terminated strings */
	case SNDINFO_STR_NAME :                                                  info->s = "K007232"; break;
	case SNDINFO_STR_CORE_FAMILY :                                   info->s = "Konami custom"; break;
	case SNDINFO_STR_CORE_VERSION :                                  info->s = "1.0"; break;
	case SNDINFO_STR_CORE_FILE :                                             info->s = __FILE__; break;
	case SNDINFO_STR_CORE_CREDITS :                                  info->s = "Copyright (c) 2004, The MAME Team"; break;
	}
}

