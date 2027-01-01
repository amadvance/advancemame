/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2001, 2002, 2003, 2004 Andrea Mazzoleni
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 * In addition, as a special exception, Andrea Mazzoleni
 * gives permission to link the code of this program with
 * the MAME library (or with modified versions of MAME that use the
 * same license as MAME), and distribute linked combinations including
 * the two.  You must obey the GNU General Public License in all
 * respects for all of the code used other than MAME.  If you modify
 * this file, you may extend this exception to your version of the
 * file, but you are not obligated to do so.  If you do not wish to
 * do so, delete this exception statement from your version.
 */

#include "portable.h"
#include "osdepend.h"

#include "emu.h"

#include "advance.h"

#include <zlib.h>

/***************************************************************************/
/* Sound */

#define SOUND_FREQUENCY_ERROR 0.01

static unsigned SOUND_FREQUENCY_MAP[] = {
	48000, /* MPEG1 */
	44100, /* MPEG1 */
	32000, /* MPEG1 */
	24000, /* MPEG2 */
	22050, /* MPEG2 */
	16000, /* MPEG2 */
	12000, /* MPEG2.5 */
	11025, /* MPEG2.5 */
	8000, /* MPEG2.5 */
	0
};

static void sound_cancel(struct advance_record_sound_state* sound)
{
	if (!sound->active_flag)
		return;

	sound->active_flag = 0;

	fclose(sound->f);
	remove(sound->file_buffer);
}

static adv_error sound_start(struct advance_record_sound_state* sound, const char* file, double frequency, int stereo)
{
	unsigned* f;

	if (sound->active_flag)
		return -1;

	/* adjust the frequency to match the MP3 standard */
	f = SOUND_FREQUENCY_MAP;
	while (*f) {
		double v = *f;
		v /= frequency;
		if (v > 1)
			v = 1 / v;
		v = 1 - v;
		if (v < SOUND_FREQUENCY_ERROR) {
			sound->frequency = *f;
			break;
		}
		++f;
	}
	if (!*f)
		sound->frequency = frequency;

	sound->stereo_flag = stereo;
	sound->sample_counter = 0;
	sound->sample_size = 2;
	if (stereo)
		sound->sample_size *= 2;
	sound->stopped_flag = 0;

	sncpy(sound->file_buffer, sizeof(sound->file_buffer), file);

	sound->f = fopen(sound->file_buffer, "wb");
	if (!sound->f) {
		log_std(("ERROR: opening file %s\n", sound->file_buffer));
		return -1;
	}

	if (wave_write(sound->f, sound->stereo_flag ? 2 : 1, 16, 0, sound->frequency) != 0) {
		log_std(("ERROR: writing file %s\n", sound->file_buffer));
		fclose(sound->f);
		remove(sound->file_buffer);
		return -1;
	}

	sound->active_flag = 1;

	return 0;
}

/**
 * Insert some data in the sound recording. Automatically save if full.
 * \param map samples buffer
 * \param mac number of 16 bit samples mono or stereo in little endian format
 */
static adv_error sound_update(struct advance_record_sound_state* sound, const short* map, unsigned mac, unsigned max_time, adv_bool notify)
{
	unsigned i;

	if (!sound->active_flag)
		return -1;

	if (sound->stopped_flag) {
		return 0;
	}

	if (max_time && sound->sample_counter / sound->frequency >= max_time) {
		if (notify)
			advance_global_message(&CONTEXT.global, "Sound recording full");
		sound->stopped_flag = 1;
		return 0;
	}

	/* RIFF/WAV sizes are 32-bit, including the 36-byte container overhead. */
	if (mac > (0xffffffffU - 36) / sound->sample_size - sound->sample_counter) {
		log_std(("Sound recording reached WAV size limit: %s\n", sound->file_buffer));
		sound->stopped_flag = 1;
		return 0;
	}

	for (i = 0; i < mac * sound->sample_size / 2; ++i) {
		unsigned char p[2];
		le_uint16_write(p, map[i]);
		if (fwrite(p, 2, 1, sound->f) != 1)
			goto err;
	}

	sound->sample_counter += mac;

	return 0;
err:
	log_std(("ERROR: writing file %s\n", sound->file_buffer));
	sound_cancel(sound);
	return -1;
}

/* Save and stop the current file recording */
static adv_error sound_stop(struct advance_record_sound_state* sound, unsigned* time)
{
	if (!sound->active_flag)
		return -1;

	sound->active_flag = 0;

	if (wave_write_size(sound->f, sound->sample_size * sound->sample_counter) != 0) {
		log_std(("ERROR: writing header file %s\n", sound->file_buffer));
		fclose(sound->f);
		remove(sound->file_buffer);
		return -1;
	}

	fclose(sound->f);

	*time = sound->sample_counter / sound->frequency;

	return 0;
}

/*************************************************************************************/
/* PNG/MNG orientation */

static void png_orientation_size(unsigned* width, unsigned* height, unsigned orientation)
{
	if (orientation & OSD_ORIENTATION_SWAP_XY) {
		SWAP(unsigned, *width, *height);
	}
}

static void png_orientation(const uint8** ptr, unsigned* width, unsigned* height, int* pixel_pitch, int* line_pitch, unsigned orientation)
{
	if ((orientation & OSD_ORIENTATION_SWAP_XY) != 0) {
		SWAP(unsigned, *width, *height);
		SWAP(int, *pixel_pitch, *line_pitch);
	}

	if ((orientation & OSD_ORIENTATION_FLIP_X) != 0) {
		*ptr += *pixel_pitch * (*width - 1);
		*pixel_pitch = -*pixel_pitch;
	}

	if ((orientation & OSD_ORIENTATION_FLIP_Y) != 0) {
		*ptr += *line_pitch * (*height - 1);
		*line_pitch = -*line_pitch;
	}
}

/*************************************************************************************/
/* Video */

/* Cancel a video recording */
static void video_cancel(struct advance_record_context* context)
{
	if (!context->state.video_active_flag)
		return;

	context->state.video_active_flag = 0;

	fzclose(context->state.video_f);
	remove(context->state.video_file_buffer);
}

static void video_freq_step(unsigned* base, unsigned* step, double freq)
{
	unsigned b = 0;
	unsigned s;
	double err;

	do {
		double r;

		++b;

		s = b / freq;
		if (s < 1)
			s = 1;

		r = b / (double)s;

		err = (r - freq) / freq;
		if (err < 0)
			err = -err;

		/* no more than 1:1000000 error */
	} while (err > 1E-6);

	*base = b;
	*step = s;
}

static adv_error video_start(struct advance_record_context* context, const char* file, double frequency, unsigned width, unsigned height, unsigned orientation)
{
	unsigned mng_frequency;
	unsigned mng_step;
	unsigned pix_width;
	unsigned pix_height;

	if (context->state.video_active_flag)
		return -1;

	context->state.video_frequency = frequency;
	context->state.video_sample_counter = 0;
	context->state.video_stopped_flag = 0;

	sncpy(context->state.video_file_buffer, sizeof(context->state.video_file_buffer), file);

	context->state.video_f = fzopen(context->state.video_file_buffer, "wb");
	if (!context->state.video_f) {
		log_std(("ERROR: opening file %s\n", context->state.video_file_buffer));
		return -1;
	}

	if (adv_mng_write_signature(context->state.video_f, 0) != 0) {
		log_std(("ERROR: writing signature in file %s\n", context->state.video_file_buffer));
		fzclose(context->state.video_f);
		remove(context->state.video_file_buffer);
		return -1;
	}

	video_freq_step(&mng_frequency, &mng_step, frequency / context->config.video_interlace);

	context->state.video_freq_base = mng_frequency;
	context->state.video_freq_step = mng_step;

	pix_width = width;
	pix_height = height;

	png_orientation_size(&pix_width, &pix_height, orientation);

	if (adv_mng_write_mhdr(pix_width, pix_height, context->state.video_freq_base, 1, context->state.video_f, 0) != 0) {
		log_std(("ERROR: writing header in file %s\n", context->state.video_file_buffer));
		fzclose(context->state.video_f);
		remove(context->state.video_file_buffer);
		return -1;
	}

	context->state.video_active_flag = 1;

	return 0;
}

/**
 * Insert some data in the video recording. Automatically save if full.
 * \param map samples buffer
 * \param mac number of 16 bit samples mono or stereo in little endian format
 */
static adv_error video_update(struct advance_record_context* context, const void* video_buffer, unsigned video_width, unsigned video_height, unsigned video_bytes_per_pixel, unsigned video_bytes_per_scanline, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
	const uint8* pix_ptr;
	unsigned pix_width;
	unsigned pix_height;
	int pix_pixel_pitch;
	int pix_scanline_pitch;

	if (!context->state.video_active_flag)
		return -1;

	if (context->state.video_stopped_flag)
		return 0;

	if (!context->state.free_flag && context->state.video_sample_counter / context->state.video_frequency >= context->config.video_time) {
		advance_global_message(&CONTEXT.global, "Video recording full");
		context->state.video_stopped_flag = 1;
		return 0;
	}

	context->state.video_sample_counter += 1;

	/* skip frames */
	if (context->state.video_sample_counter % context->config.video_interlace != 0) {
		return 0;
	}

	pix_ptr = video_buffer;
	pix_width = video_width;
	pix_height = video_height;
	pix_pixel_pitch = video_bytes_per_pixel;
	pix_scanline_pitch = video_bytes_per_scanline;

	png_orientation(&pix_ptr, &pix_width, &pix_height, &pix_pixel_pitch, &pix_scanline_pitch, orientation);

	if (adv_mng_write_fram(context->state.video_freq_step, context->state.video_f, 0) != 0) {
		log_std(("ERROR: writing image frame in file %s\n", context->state.video_file_buffer));
		goto err;
	}

	if (adv_png_write_raw_def(pix_width, pix_height, color_def, pix_ptr, pix_pixel_pitch, pix_scanline_pitch, palette_map, palette_max, 1, context->state.video_f, 0) != 0) {
		log_std(("ERROR: writing image data in file %s\n", context->state.video_file_buffer));
		goto err;
	}

	return 0;

err:
	video_cancel(context);
	return -1;
}

/* Save and stop the current file recording */
static adv_error video_stop(struct advance_record_context* context, unsigned* time)
{
	if (!context->state.video_active_flag)
		return -1;

	context->state.video_active_flag = 0;

	if (adv_mng_write_mend(context->state.video_f, 0) != 0) {
		goto err;
	}

	fzclose(context->state.video_f);

	*time = context->state.video_sample_counter / context->state.video_frequency;

	return 0;

err:
	log_std(("ERROR: closing file %s\n", context->state.video_file_buffer));
	fzclose(context->state.video_f);
	remove(context->state.video_file_buffer);
	return -1;
}

/*************************************************************************************/
/* Snapshot */

static adv_error snapshot_start(struct advance_record_context* context, const char* file)
{
	context->state.snapshot_active_flag = 1;

	sncpy(context->state.snapshot_file_buffer, sizeof(context->state.snapshot_file_buffer), file);

	return 0;
}

adv_error advance_record_png_write(adv_fz* f, const void* video_buffer, unsigned video_width, unsigned video_height, unsigned video_bytes_per_pixel, unsigned video_bytes_per_scanline, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
	const uint8* pix_ptr;
	unsigned pix_width;
	unsigned pix_height;
	int pix_pixel_pitch;
	int pix_scanline_pitch;

	if (adv_png_write_signature(f, 0) != 0) {
		return -1;
	}

	pix_ptr = video_buffer;
	pix_width = video_width;
	pix_height = video_height;
	pix_pixel_pitch = video_bytes_per_pixel;
	pix_scanline_pitch = video_bytes_per_scanline;

	png_orientation(&pix_ptr, &pix_width, &pix_height, &pix_pixel_pitch, &pix_scanline_pitch, orientation);

	if (adv_png_write_raw_def(pix_width, pix_height, color_def, pix_ptr, pix_pixel_pitch, pix_scanline_pitch, palette_map, palette_max, 1, f, 0) != 0) {
		return -1;
	}

	return 0;
}

static adv_error snapshot_update(struct advance_record_context* context, const void* video_buffer, unsigned video_width, unsigned video_height, unsigned video_bytes_per_pixel, unsigned video_bytes_per_scanline, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
	const char* file = context->state.snapshot_file_buffer;
	adv_fz* f;

	if (!context->state.snapshot_active_flag) {
		return -1;
	}

	context->state.snapshot_active_flag = 0;

	f = fzopen(file, "wb");
	if (!f) {
		log_std(("ERROR: opening file %s\n", file));
		return -1;
	}

	if (advance_record_png_write(f, video_buffer, video_width, video_height, video_bytes_per_pixel, video_bytes_per_scanline, color_def, palette_map, palette_max, orientation) != 0) {
		log_std(("ERROR: writing file %s\n", file));
		fzclose(f);
		remove(file);
		return -1;
	}

	fzclose(f);

	return 0;
}

/*************************************************************************************/
/* OSD */

static void advance_record_next(struct advance_record_context* context, const mame_game* game, char* path_wav, unsigned size_wav, char* path_mng, unsigned size_mng)
{
	unsigned counter = 0;

	snprintf(path_wav, size_wav, "%s/%s.wav", context->config.dir_buffer, mame_game_name(game));
	snprintf(path_mng, size_mng, "%s/%s.mng", context->config.dir_buffer, mame_game_name(game));

	/* Reserve the unnumbered WAV for automatic debug recording. */
	if (context->config.debug_sound || access(path_wav, F_OK) == 0 || access(path_mng, F_OK) == 0) {
		do {
			snprintf(path_wav, size_wav, "%s/%.4s%04d.wav", context->config.dir_buffer, mame_game_name(game), counter);
			snprintf(path_mng, size_mng, "%s/%.4s%04d.mng", context->config.dir_buffer, mame_game_name(game), counter);
			++counter;
		} while (access(path_wav, F_OK) == 0 || access(path_mng, F_OK) == 0);
	}
}

static void advance_record_terminate(struct advance_record_context* context, unsigned* sound_time, unsigned* video_time)
{
	if (context->config.sound_flag && context->state.sound.active_flag) {
		/* save only if at least 1 second of data is available */
		if (context->state.free_flag || context->state.sound.sample_counter / context->state.sound.frequency > 1.0) {
			if (sound_stop(&context->state.sound, sound_time) != 0) {
				*sound_time = 0;
			}
		} else {
			sound_cancel(&context->state.sound);
			*sound_time = 0;
		}
	} else {
		*sound_time = 0;
	}

	if (context->config.video_flag) {
		/* save only if at least 1 second of data is available */
		if (context->state.free_flag || context->state.video_sample_counter / context->state.video_frequency > 1.0) {
			if (video_stop(context, video_time) != 0) {
				*video_time = 0;
			}
		} else {
			video_cancel(context);
			*video_time = 0;
		}
	} else {
		*video_time = 0;
	}

	context->state.free_flag = 0;
}

/**
 * Start the recordings enabled in the configuration.
 * \return -1 if one of them cannot start.
 */
static adv_error advance_record_begin(struct advance_record_context* context, const char* path_wav, const char* path_mng)
{
	struct advance_sound_context* sound_context = &CONTEXT.sound;
	struct advance_video_context* video_context = &CONTEXT.video;
	adv_error r = 0;

	if (context->config.sound_flag && sound_context->state.rate) {
		if (sound_start(&context->state.sound, path_wav, sound_context->state.rate, sound_context->state.input_mode != SOUND_MODE_MONO) != 0)
			r = -1;
	}

	if (context->config.video_flag) {
		unsigned size_x = video_context->state.game_used_size_x;
		unsigned size_y = video_context->state.game_used_size_y;
		double mng_fps;

		/* restore the original orientation */
		if ((video_context->config.blit_orientation & OSD_ORIENTATION_SWAP_XY) != 0) {
			SWAP(unsigned, size_x, size_y);
		}

		if (video_context->config.record_speed_flag)
			mng_fps = video_context->state.game_native_fps;
		else
			mng_fps = video_context->state.game_fps;

		if (video_start(context, path_mng, mng_fps, size_x, size_y, video_context->config.game_orientation) != 0)
			r = -1;
	}

	return r;
}

void osd_record_start(void)
{
	struct advance_record_context* context = &CONTEXT.record;
	struct advance_sound_context* sound_context = &CONTEXT.sound;
	const mame_game* game = CONTEXT.game;
	char path_wav[FILE_MAXPATH];
	char path_mng[FILE_MAXPATH];

	/* a new recording deletes the one in progress, but the one of the remote control is ended only by a stop */
	if (context->state.free_flag)
		return;

	advance_global_message(&CONTEXT.global, "Start recording");

#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	if (context->config.sound_flag && sound_context->state.rate) {
		sound_cancel(&context->state.sound); /* ignore error */
	}

	if (context->config.video_flag) {
		video_cancel(context); /* ignore error */
	}

	advance_record_next(context, game, path_wav, FILE_MAXPATH, path_mng, FILE_MAXPATH);

	log_std(("osd: osd_record_start()\n"));

	advance_record_begin(context, path_wav, path_mng); /* ignore error */

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif
}

void osd_record_stop(void)
{
	struct advance_record_context* context = &CONTEXT.record;

	unsigned sound_time;
	unsigned video_time;

#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	log_std(("osd: osd_record_stop()\n"));

	advance_record_terminate(context, &sound_time, &video_time);

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif

	if (sound_time != 0 || video_time != 0)
		advance_global_message(&CONTEXT.global, "Stop recording %d/%d [s]", sound_time, video_time);
}

/**
 * Start a recording for the remote control.
 * It has no time limits, and it's saved also if short.
 * Like the manual ones, it's deleted if the game exits before the stop.
 */
adv_error advance_record_free_start(struct advance_record_context* context, const char* path_mng, const char* path_wav)
{
	adv_error r;

#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	r = advance_record_begin(context, path_wav, path_mng);
	if (r != 0) {
		sound_cancel(&context->state.sound);
		video_cancel(context);
	} else {
		context->state.free_flag = 1;
	}

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif

	return r;
}

void advance_record_free_stop(struct advance_record_context* context)
{
	unsigned sound_time;
	unsigned video_time;

#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	advance_record_terminate(context, &sound_time, &video_time);

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif
}

static void advance_snapshot_next(struct advance_record_context* context, const mame_game* game, char* path_png, unsigned size)
{
	unsigned counter = 0;

	snprintf(path_png, size, "%s/%s.png", context->config.dir_buffer, mame_game_name(game));

	if (access(path_png, F_OK) == 0) {
		do {
			snprintf(path_png, size, "%s/%.4s%04d.png", context->config.dir_buffer, mame_game_name(game), counter);
			++counter;
		} while (access(path_png, F_OK) == 0);
	}
}

void osd_save_snapshot(void)
{
	struct advance_record_context* context = &CONTEXT.record;
	const mame_game* game = CONTEXT.game;
	char path_png_buffer[FILE_MAXPATH];

	advance_global_message(&CONTEXT.global, "Saved snapshot");

#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	log_std(("osd: osd_save_snapshot()\n"));

	advance_snapshot_next(context, game, path_png_buffer, sizeof(path_png_buffer));

	snapshot_start(context, path_png_buffer);

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif
}

/*************************************************************************************/
/* Advance */

adv_bool advance_record_sound_is_active(struct advance_record_context* context)
{
	return (context->state.sound.active_flag && !context->state.sound.stopped_flag)
		|| (context->config.debug_sound && !context->state.debug_sound_failed && !context->state.debug_sound.stopped_flag);
}

adv_bool advance_record_video_is_active(struct advance_record_context* context)
{
	return context->state.video_active_flag
		&& !context->state.video_stopped_flag;
}

adv_bool advance_record_snapshot_is_active(struct advance_record_context* context)
{
	return context->state.snapshot_active_flag;
}

void advance_record_sound_update(struct advance_record_context* context, const short* sample_buffer, unsigned sample_count)
{
#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	sound_update(&context->state.sound, sample_buffer, sample_count, context->state.free_flag ? 0 : context->config.sound_time, !context->state.video_active_flag);

	if (context->config.debug_sound && !context->state.debug_sound_failed
		&& context->state.debug_frame_counter >= context->config.debug_start) {
		if (!context->state.debug_sound.active_flag) {
			struct advance_sound_context* sound_context = &CONTEXT.sound;
			char path_wav[FILE_MAXPATH];
			snprintf(path_wav, sizeof(path_wav), "%s/%s.wav", context->config.dir_buffer, mame_game_name(CONTEXT.game));
			if (sound_start(&context->state.debug_sound, path_wav, sound_context->state.rate, sound_context->state.input_mode != SOUND_MODE_MONO) != 0) {
				context->state.debug_sound_failed = 1;
				target_err("Error opening debug sound recording '%s'.\n", path_wav);
			} else {
				log_std(("Debug sound recording: %s\n", path_wav));
			}
		}
		if (context->state.debug_sound.active_flag
			&& sound_update(&context->state.debug_sound, sample_buffer, sample_count, 0, 0) != 0) {
			context->state.debug_sound_failed = 1;
			target_err("Error writing debug sound recording.\n");
		}
	}

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif
}

void advance_record_video_update(struct advance_record_context* context, const void* video_buffer, unsigned video_width, unsigned video_height, unsigned video_bytes_per_pixel, unsigned video_bytes_per_scanline, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	video_update(context, video_buffer, video_width, video_height, video_bytes_per_pixel, video_bytes_per_scanline, color_def, palette_map, palette_max, orientation);

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif
}

void advance_record_snapshot_update(struct advance_record_context* context, const void* video_buffer, unsigned video_width, unsigned video_height, unsigned video_bytes_per_pixel, unsigned video_bytes_per_scanline, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	snapshot_update(context, video_buffer, video_width, video_height, video_bytes_per_pixel, video_bytes_per_scanline, color_def, palette_map, palette_max, orientation);

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif
}

adv_error advance_record_debug_snapshot_update(struct advance_record_context* context, unsigned frame, adv_bool breakpoint, const void* video_buffer, unsigned video_width, unsigned video_height, unsigned video_bytes_per_pixel, unsigned video_bytes_per_scanline, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
	char file[FILE_MAXPATH];
	adv_fz* f;
	const mame_game* game = CONTEXT.game;
	const char* name = game ? mame_game_name(game) : "snap";

#ifdef USE_SMP
	pthread_mutex_lock(&context->state.access_mutex);
#endif

	if (breakpoint)
		snprintf(file, sizeof(file), "%s/%s.break.png", context->config.dir_buffer, name);
	else
		snprintf(file, sizeof(file), "%s/%s_%05u.png", context->config.dir_buffer, name, frame);

	f = fzopen(file, "wb");
	if (!f) {
		log_std(("ERROR: opening debug snapshot file %s\n", file));
#ifdef USE_SMP
		pthread_mutex_unlock(&context->state.access_mutex);
#endif
		return -1;
	}

	if (advance_record_png_write(f, video_buffer, video_width, video_height, video_bytes_per_pixel, video_bytes_per_scanline, color_def, palette_map, palette_max, orientation) != 0) {
		log_std(("ERROR: writing debug snapshot file %s\n", file));
		fzclose(f);
		remove(file);
#ifdef USE_SMP
		pthread_mutex_unlock(&context->state.access_mutex);
#endif
		return -1;
	}

	fzclose(f);

#ifdef USE_SMP
	pthread_mutex_unlock(&context->state.access_mutex);
#endif
	return 0;
}

/* Addresses are hexadecimal; lengths are decimal or prefixed with 0x. */
static adv_error debug_option_parse(const char* option, const char* text, int* cpu, unsigned* address, unsigned* length)
{
	char* end;
	unsigned long value;
	*cpu = -1;
	if (!*text)
		return 0;
	if (*text < '0' || *text > '9')
		goto invalid;
	errno = 0;
	value = strtoul(text, &end, 10);
	if (errno || value >= 16 || *end != ':')
		goto invalid;
	*cpu = value;
	text = end + 1;
	if (!isxdigit((unsigned char)*text))
		goto invalid;
	errno = 0;
	value = strtoul(text, &end, 16);
	if (errno || value > 0xffffffffUL)
		goto invalid;
	*address = value;
	if (!length && !*end)
		return 0;
	if (!length || *end != ':')
		goto invalid;
	text = end + 1;
	if (*text < '0' || *text > '9')
		goto invalid;
	errno = 0;
	value = strtoul(text, &end, text[0] == '0' && (text[1] == 'x' || text[1] == 'X') ? 16 : 10);
	if (errno || *end || !value || value > 0xffffffffUL || value - 1 > 0xffffffffUL - *address)
		goto invalid;
	*length = value;
	return 0;
invalid:
	target_err("Invalid -%s: expected cpu:hex_address%s.\n", option, length ? ":length" : "");
	return -1;
}

adv_error advance_record_config_load(struct advance_record_context* context, adv_conf* cfg_context)
{
	sncpy(context->config.dir_buffer, sizeof(context->config.dir_buffer), conf_string_get_default(cfg_context, "dir_snap"));
	context->config.sound_time = conf_int_get_default(cfg_context, "record_sound_time");
	context->config.video_time = conf_int_get_default(cfg_context, "record_video_time");
	context->config.video_flag = conf_bool_get_default(cfg_context, "record_video");
	context->config.sound_flag = conf_bool_get_default(cfg_context, "record_sound");
	context->config.video_interlace = conf_int_get_default(cfg_context, "record_video_interleave");
	context->config.debug_snap_step = conf_int_get_default(cfg_context, "debug_snap_step");
	context->config.debug_exit = conf_int_get_default(cfg_context, "debug_exit");
	context->config.debug_start = conf_int_get_default(cfg_context, "debug_start");
	context->config.debug_sound = conf_bool_get_default(cfg_context, "debug_sound");
	context->config.debug_cpu = conf_int_get_default(cfg_context, "debug_cpu");
	context->config.debug_state = conf_int_get_default(cfg_context, "debug_state");
	context->config.debug_state_length = conf_int_get_default(cfg_context, "debug_state_length");
	context->config.debug_state_load = conf_bool_get_default(cfg_context, "debug_state_load");
	context->state.debug_frame_counter = 0;
	context->state.debug_time_start = 0;
	context->state.debug_time_stop = 0;
	context->state.debug_break_pending = 0;
	context->state.debug_break_failed = 0;
	if (debug_option_parse("debug_watch", conf_string_get_default(cfg_context, "debug_watch"),
		&context->config.debug_watch_cpu, &context->config.debug_watch_address, &context->config.debug_watch_length) != 0
		|| debug_option_parse("debug_break", conf_string_get_default(cfg_context, "debug_break"),
		&context->config.debug_break_cpu, &context->config.debug_break_address, 0) != 0)
		return -1;

	/* the check exits by itself, but it needs the free and fixed emulation of debug_exit */
	if (context->config.debug_state != 0 && context->config.debug_exit == 0)
		context->config.debug_exit = 1000000;

	/* override */
	if (context->config.sound_time == 0) {
		context->config.sound_flag = 0;
	}
	if (context->config.video_time == 0) {
		context->config.video_flag = 0;
	}

	return 0;
}

adv_error advance_record_init(struct advance_record_context* context, adv_conf* cfg_context)
{
	conf_int_register_limit_default(cfg_context, "record_sound_time", 1, 1000000, 15);
	conf_int_register_limit_default(cfg_context, "record_video_time", 1, 1000000, 15);
	conf_bool_register_default(cfg_context, "record_sound", 1);
	conf_bool_register_default(cfg_context, "record_video", 1);
	conf_int_register_limit_default(cfg_context, "record_video_interleave", 1, 30, 2);
	conf_int_register_limit_default(cfg_context, "debug_snap_step", 0, 1000000, 0);
	conf_int_register_limit_default(cfg_context, "debug_exit", 0, 1000000, 0);
	conf_int_register_limit_default(cfg_context, "debug_start", 0, 1000000, 0);
	conf_string_register_default(cfg_context, "debug_watch", "");
	conf_string_register_default(cfg_context, "debug_break", "");
	conf_bool_register_default(cfg_context, "debug_sound", 0);
	conf_int_register_limit_default(cfg_context, "debug_cpu", -2, 16, -2);
	conf_int_register_limit_default(cfg_context, "debug_state", 0, 1000000, 0);
	conf_int_register_limit_default(cfg_context, "debug_state_length", 1, 100000, 300);
	conf_bool_register_default(cfg_context, "debug_state_load", 0);

#ifdef USE_SMP
	if (pthread_mutex_init(&context->state.access_mutex, NULL) != 0)
		return -1;
#endif

	return 0;
}

void advance_record_done(struct advance_record_context* context)
{
	/* Debug captures are kept even when shorter than the manual clip minimum. */
	if (context->state.debug_sound.active_flag) {
		unsigned sound_time;
		if (sound_stop(&context->state.debug_sound, &sound_time) != 0)
			target_err("Error finalizing debug sound recording.\n");
	}
	sound_cancel(&context->state.sound);
	video_cancel(context);

#ifdef USE_SMP
	pthread_mutex_destroy(&context->state.access_mutex);
#endif
}

