/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2002, 2003, 2004, 2005 Andrea Mazzoleni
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

#include "emu.h"
#include "input.h"
#include "hscript.h"

#include "glueint.h"

#include "advance.h"

#include <math.h>

#ifndef __MSDOS__
#include "dvg.h"
#endif

#if HAVE_SYS_MMAN_H
#include <sys/mman.h> /* for mprotect */
#endif

#ifdef MESS
/* This is the list of the MESS recognized devices, it must be syncronized */
/* with the devices names present in the mess/device.c file */
static const char* DEVICES[] = {
	"cartridge",
	"floppydisk",
	"harddisk",
	"cylinder",
	"cassette",
	"punchcard",
	"punchtape",
	"printer",
	"serial",
	"parallel",
	"snapshot",
	"quickload",
	"memcard",
	"cdrom",
	0
};
#endif

struct advance_glue_context {
	machine_config machine; /**< Session configuration with the learned initial area. */
	rectangle visible_area_original; /**< Unmodified source area for removing obsolete overrides. */
	rectangle visible_area_last; /**< Last area, excluding the synthetic startup notification. */
	mame_bitmap* bitmap;
	mame_bitmap* bitmap_alt;
	struct osd_video_option option;

	int video_flag; /** If the video initialization completed with success. */

	int sound_flag; /**< Sound main active flag. */
	unsigned sound_step; /**< Number of sound samples for a single frame. This is the ideal value. */
	unsigned sound_last_count; /** Number of sound samples for the last frame. */
	int sound_latency; /**< Current samples in excess. Updated at every frame. */
	double sound_speed; /**< Current speed adjustment. */
	double sound_fps; /**< Current fps speed. */

	short* sound_silence_buffer; /**< Buffer filled of silence. */
	unsigned sound_silence_count; /**< Number of samples for the silence buffer. */

	const short* sound_current_buffer; /**< Last buffer of samples to play. */
	unsigned sound_current_count; /**< Number of samples in the last buffer. */

	char resolution_buffer[32]; /**< Buffer used by mame_resolution(). */
	char resolutionclock_buffer[32]; /**< Buffer used by mame_resolutionclock(). */
	char software_buffer[256]; /**< Buffer for software name. */

	unsigned input; /**< Last user interface input. */
};

static struct advance_glue_context GLUE;

/***************************************************************************/
/* MAME */

/* MAME internal variables */
extern char* cheatfile;
extern const char* db_filename;

/**
 * Check whether a driver can be launched before inspecting its hardware.
 */
adv_bool mame_game_runnable(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	return (driver->flags & GAME_RESOURCE_FLAGS) == 0;
}

/**
 * Check if the game is working perfectly.
 */
adv_bool mame_game_working(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;

	unsigned mask = GAME_RESOURCE_FLAGS | GAME_NOT_WORKING
		| GAME_UNEMULATED_PROTECTION
		| GAME_WRONG_COLORS
		| GAME_NO_SOUND
		| GAME_IMPERFECT_COLORS
		| GAME_IMPERFECT_SOUND
		| GAME_IMPERFECT_GRAPHICS;

	if ((driver->flags & mask) != 0)
		return 0;

	return 1;
}

const char* mame_game_resolution(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	if (driver->flags & GAME_RESOURCE_FLAGS)
		return "";
	machine_config machine;
	expand_machine_driver(driver->drv, &machine);
	if ((machine.video_attributes & VIDEO_TYPE_VECTOR) == 0) {
		unsigned dx;
		unsigned dy;
		if (driver->flags & ORIENTATION_SWAP_XY) {
			dx = machine.default_visible_area.max_y - machine.default_visible_area.min_y + 1;
			dy = machine.default_visible_area.max_x - machine.default_visible_area.min_x + 1;
		} else {
			dx = machine.default_visible_area.max_x - machine.default_visible_area.min_x + 1;
			dy = machine.default_visible_area.max_y - machine.default_visible_area.min_y + 1;
		}
		snprintf(GLUE.resolution_buffer, sizeof(GLUE.resolution_buffer), "%dx%d", dx, dy);
	} else {
		snprintf(GLUE.resolution_buffer, sizeof(GLUE.resolution_buffer), "%s", "vector");
	}
	return GLUE.resolution_buffer;
}

const char* mame_game_resolutionclock(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	if (driver->flags & GAME_RESOURCE_FLAGS)
		return "";
	machine_config machine;
	expand_machine_driver(driver->drv, &machine);
	if ((machine.video_attributes & VIDEO_TYPE_VECTOR) == 0) {
		unsigned dx;
		unsigned dy;
		unsigned clock;
		if (driver->flags & ORIENTATION_SWAP_XY) {
			dx = machine.default_visible_area.max_y - machine.default_visible_area.min_y + 1;
			dy = machine.default_visible_area.max_x - machine.default_visible_area.min_x + 1;
		} else {
			dx = machine.default_visible_area.max_x - machine.default_visible_area.min_x + 1;
			dy = machine.default_visible_area.max_y - machine.default_visible_area.min_y + 1;
		}
		clock = floor(machine.frames_per_second);
		snprintf(GLUE.resolutionclock_buffer, sizeof(GLUE.resolutionclock_buffer), "%dx%dx%d", dx, dy, clock);
	} else {
		snprintf(GLUE.resolutionclock_buffer, sizeof(GLUE.resolutionclock_buffer), "%s", "vector");
	}
	return GLUE.resolutionclock_buffer;
}

double mame_game_fps(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	if (driver->flags & GAME_RESOURCE_FLAGS)
		return 0;
	machine_config machine;
	expand_machine_driver(driver->drv, &machine);
	return machine.frames_per_second;
}

double mame_emulated_time(void)
{
	return mame_time_to_double(mame_timer_get_time());
}

unsigned mame_game_orientation(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	unsigned orientation = 0;

	if ((driver->flags & ORIENTATION_SWAP_XY) != 0)
		orientation |= OSD_ORIENTATION_SWAP_XY;
	if ((driver->flags & ORIENTATION_FLIP_X) != 0)
		orientation |= OSD_ORIENTATION_FLIP_X;
	if ((driver->flags & ORIENTATION_FLIP_Y) != 0)
		orientation |= OSD_ORIENTATION_FLIP_Y;

	return orientation;
}

/**
 * Return the game name.
 * \return
 * - != 0 Game name.
 * - == 0 Game name not found.
 */
const char* mame_game_name(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;

	if (strcmp(driver->name, "root") == 0)
		return 0;

	return driver->name;
}

/**
 * Return the game description.
 * \return Game description in free format.
 */
const char* mame_game_description(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;

	if (strcmp(driver->name, "root") == 0)
		return "";

	if (!driver->description)
		return "";

	return driver->description;
}

/**
 * Return the game language.
 * \return Game language string in free format.
 */
const char* mame_game_lang(const mame_game* game)
{
	const char* description;
	const char* lang;

	description = mame_game_description(game);

	lang = strchr(description, '(');
	if (!lang)
		return "";

	return lang;
}

/**
 * Return the composed GAME[SOFTWARE] name.
 * \return
 * - != 0 Composed name.
 * - == 0 Software name not found.
 */
const char* mame_software_name(const mame_game* game, adv_conf* context)
{
#ifdef MESS
	const char** i;
	char buffer[256];

	i = DEVICES;
	while (*i) {
		adv_conf_iterator j;
		char software_buffer[256];
		const char* s;

		snprintf(buffer, sizeof(buffer), "dev_%s", *i);

		s = 0;
		conf_iterator_begin(&j, context, buffer);
		while (!conf_iterator_is_end(&j)) {
			const char* arg;
			int p;
			char c;

			arg = conf_iterator_string_get(&j);

			sncpy(software_buffer, sizeof(software_buffer), arg);

			/* convert user input to lower case */
			for (p = 0; software_buffer[p]; ++p)
				software_buffer[p] = tolower(software_buffer[p]);

			p = 0;
			s = stoken(&c, &p, software_buffer, ".=", "");

			if (s && s[0]) {
				break;
			}

			conf_iterator_next(&j);
		}

		if (!conf_iterator_is_end(&j)) {
			const char* n = mame_game_name(game);
			if (s && s[0] && n && n[0]) {
				char name_buffer[256];
				mame_name_adjust(name_buffer, sizeof(name_buffer), s);
				snprintf(GLUE.software_buffer, sizeof(GLUE.software_buffer), "%s[%s]", n, name_buffer);
				return GLUE.software_buffer;
			}
		}

		++i;
	}

	return 0;
#else
	return 0;
#endif
}

/**
 * Return the default option section name to use.
 */
const char* mame_section_name(const mame_game* game, adv_conf* context)
{
	const char* s;

	s = mame_software_name(game, context);
	if (s == 0 || s[0] == 0)
		s = mame_game_name(game);

	if (s == 0 || s[0] == 0)
		s = "";

	return s;
}

/**
 * Return the parent game.
 * \return
 * - == 0 No parent game present.
 * - != 0 Parent game.
 */
const mame_game* mame_game_parent(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	const game_driver* clone_of = driver_get_clone(driver);

	if (clone_of != 0 && clone_of->name != 0 && clone_of->name[0] != 0)
		return (const mame_game*)clone_of;
	else
		return 0;
}

/**
 * Return the game manufacturer.
 * \return Game manufacturer in free format.
 */
const char* mame_game_manufacturer(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;

	if (!driver->manufacturer)
		return "";

	return driver->manufacturer;
}

/**
 * Return the game year.
 * \return Game year in free format.
 */
const char* mame_game_year(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;

	if (!driver->year)
		return "";

	return driver->year;
}

/**
 * Return the game number of player.
 * \return Max number of player of the game.
 */
unsigned mame_game_players(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	if (driver->flags & GAME_RESOURCE_FLAGS)
		return 0;
	input_port_entry* input;
	int nplayer;

	/* memory management for input_port_allocate */
	begin_resource_tracking();

	/* create the input port list */
	input = input_port_allocate(driver->construct_ipt, NULL);

	nplayer = 1;
	while (input->type != IPT_END) {
		if (input->player + 1 > nplayer)
			nplayer = input->player + 1;
		++input;
	}

	/* memory management for input_port_allocate */
	end_resource_tracking();

	return nplayer;
}

/**
 * Return the game number of buttons.
 * \return Number of buttons of the game.
 */
unsigned mame_game_buttons(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	if (driver->flags & GAME_RESOURCE_FLAGS)
		return 0;
	input_port_entry* input;
	int nbutton;

	/* memory management for input_port_allocate */
	begin_resource_tracking();

	/* create the input port list */
	input = input_port_allocate(driver->construct_ipt, NULL);

	nbutton = 0;
	while (input->type != IPT_END) {
		switch (input->type) {
		case IPT_BUTTON1 :
		case IPT_BUTTON_TOP_LEFT :
		case IPT_JOYSTICKLEFT_BUTTON1 :
			if (nbutton < 1) nbutton = 1;
			break;
		case IPT_BUTTON2 :
		case IPT_BUTTON_TOP_CENTER :
		case IPT_JOYSTICKLEFT_BUTTON2 :
			if (nbutton < 2) nbutton = 2;
			break;
		case IPT_BUTTON3 :
		case IPT_BUTTON_TOP_RIGHT :
		case IPT_JOYSTICKRIGHT_BUTTON1 :
			if (nbutton < 3) nbutton = 3;
			break;
		case IPT_BUTTON4 :
		case IPT_BUTTON_BOTTOM_LEFT :
		case IPT_JOYSTICKRIGHT_BUTTON2 :
			if (nbutton < 4) nbutton = 4;
			break;
		case IPT_BUTTON5 :
		case IPT_BUTTON_BOTTOM_CENTER :
			if (nbutton < 5) nbutton = 5;
			break;
		case IPT_BUTTON6 :
		case IPT_BUTTON_BOTTOM_RIGHT :
			if (nbutton < 6) nbutton = 6;
			break;
		case IPT_BUTTON7 :
			if (nbutton < 7) nbutton = 7;
			break;
		case IPT_BUTTON8 :
			if (nbutton < 8) nbutton = 8;
			break;
		case IPT_BUTTON9 :
			if (nbutton < 9) nbutton = 9;
			break;
		case IPT_BUTTON10 :
			if (nbutton < 10) nbutton = 10;
			break;
		}
		++input;
	}

	/* memory management for input_port_allocate */
	end_resource_tracking();

	return nbutton;
}

/**
 * Return the game control string.
 * \return A string like "joy4way" or 0 if unknown.
 */
const char* mame_game_control(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	if (driver->flags & GAME_RESOURCE_FLAGS)
		return "";
	const input_port_entry* input;
	const char* control = 0;

	/* memory management for input_port_allocate */
	begin_resource_tracking();

	/* create the input port list */
	input = input_port_allocate(driver->construct_ipt, NULL);

	while (input->type != IPT_END) {
		switch (input->type) {
		case IPT_JOYSTICK_UP :
		case IPT_JOYSTICK_DOWN :
		case IPT_JOYSTICK_LEFT :
		case IPT_JOYSTICK_RIGHT :
			if (!control) {
				if (input->four_way)
					control = "joy4way";
				else
					control = "joy8way";
			}
			break;
		case IPT_JOYSTICKRIGHT_UP :
		case IPT_JOYSTICKRIGHT_DOWN :
		case IPT_JOYSTICKRIGHT_LEFT :
		case IPT_JOYSTICKRIGHT_RIGHT :
		case IPT_JOYSTICKLEFT_UP :
		case IPT_JOYSTICKLEFT_DOWN :
		case IPT_JOYSTICKLEFT_LEFT :
		case IPT_JOYSTICKLEFT_RIGHT :
			if (!control) {
				if (input->four_way)
					control = "doublejoy4way";
				else
					control = "doublejoy8way";
			}
			break;
		case IPT_PADDLE :
		case IPT_PADDLE_V :
			if (!control) {
				control = "paddle";
			}
			break;
		case IPT_DIAL :
		case IPT_DIAL_V :
			if (!control) {
				control = "dial";
			}
			break;
		case IPT_TRACKBALL_X :
		case IPT_TRACKBALL_Y :
			if (!control) {
				control = "trackball";
			}
			break;
		case IPT_AD_STICK_X :
		case IPT_AD_STICK_Y :
		case IPT_AD_STICK_Z :
		case IPT_AD_STICK2_X :
		case IPT_AD_STICK2_Y :
		case IPT_AD_STICK2_Z :
			if (!control) {
				control = "stick";
			}
			break;
		case IPT_LIGHTGUN_X :
		case IPT_LIGHTGUN_Y :
			if (!control) {
				control = "lightgun";
			}
			break;
		case IPT_MOUSE_X :
		case IPT_MOUSE_Y :
			if (!control) {
				control = "mouse";
			}
			break;
		}

		++input;
	}

	end_resource_tracking();

	return control;
}

/**
 * Return the game at the specified index position.
 * \return
 * - == 0 Last empty position.
 * - != 0 Game at the specified position.
 */
const mame_game* mame_game_at(unsigned i)
{
	return (const mame_game*)drivers[i];
}

/**
 * Print the information database in XML format.
 */
int mame_validate(void)
{
	cpuintrf_init();
	sndintrf_init();
	return mame_validitychecks(-1);
}

void mame_print_xml(FILE* out, int bare)
{
	cpuintrf_init();
	sndintrf_init();
	print_mame_xml(out, bare, drivers);
}

/**
 * Check if a game use a vector display.
 */
adv_bool mame_is_game_vector(const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	if (driver->flags & GAME_RESOURCE_FLAGS)
		return 0;
	machine_config machine;
	expand_machine_driver(driver->drv, &machine);
	return (machine.video_attributes & VIDEO_TYPE_VECTOR) != 0;
}

/**
 * Check if the specified game name is the game specified or a parent.
 */
adv_bool mame_is_game_relative(const char* relative, const mame_game* game)
{
	const game_driver* driver = (const game_driver*)game;
	while (driver && driver->name) {
		unsigned i;
		if (driver->name[0] != 0 && strcmp(driver->name, relative) == 0)
			return 1;
		driver = driver_get_clone(driver);
	}
	return 0;
}

#define INPUT_LOG_MAGIC "ADVINP1"

struct input_log_header {
	char magic[sizeof(INPUT_LOG_MAGIC)];
	char game[DRIVER_NAME_MAX + 1];
};

static adv_bool input_log_header_valid(const struct input_log_header* header, const char* file)
{
	if (memcmp(header->magic, INPUT_LOG_MAGIC, sizeof(header->magic)) != 0) {
		target_err("Unsupported input playback format in '%s'. Record a new input file.\n", file);
		return 0;
	}
	if (!header->game[0] || !memchr(header->game, 0, sizeof(header->game))) {
		target_err("Invalid game name in the input playback file '%s'.\n", file);
		return 0;
	}
	return 1;
}

/**
 * Look for a game specification in a playback file.
 */
const struct mame_game* mame_playback_look(const char* file, int* exit_code)
{
	struct input_log_header header;
	void* playback;
	osd_file_error error;
	const struct mame_game* game;
	unsigned i;

	*exit_code = OS_EXIT_FILE;

	playback = osd_fopen(FILETYPE_INPUTLOG, 0, file, "rb", &error);
	if (!playback) {
		target_err("Error opening the input playback file '%s'.\n", file);
		return 0;
	}

	/* read playback header */
	if (osd_fread(playback, &header, sizeof(header)) != sizeof(header)) {
		osd_fclose(playback);
		target_err("Error reading the input playback file '%s'.\n", file);
		return 0;
	}

	osd_fclose(playback);

	if (!input_log_header_valid(&header, file))
		return 0;

	for (i = 0; (game = mame_game_at(i)) != 0; ++i) {
		if (strcmp(mame_game_name(game), header.game) == 0)
			return game;
	}

	target_err("Unknown game '%s' specified in the playback file.\n", header.game);
	*exit_code = OS_EXIT_GAME;
	return 0;
}

/**
 * Check if the input playback ended, completed or stopped by an error.
 */
adv_bool mame_is_playback_finished(void)
{
	return input_playback_finished != 0;
}

#ifdef MAME_DEBUG
int debug_cpu_active = -2;
int debug_break_active;
int debug_watch_active;
static FILE* debug_cpu_trace_file;
static FILE* debug_watch_file;
static FILE* debug_break_file;
static adv_bool debug_capture_failed;
static adv_bool debug_watch_suppressed;

static void debug_capture_error(const char* operation)
{
	target_err("Error %s debug capture file.\n", operation);
	debug_capture_failed = 1;
	debug_cpu_active = -2;
	debug_watch_active = debug_break_active = 0;
	CONTEXT.input.state.input_forced_exit_flag = 1;
}

static FILE* debug_capture_open(const char* suffix)
{
	char path[FILE_MAXPATH];
	FILE* f;
	snprintf(path, sizeof(path), "%s/%s.%s", CONTEXT.record.config.dir_buffer, mame_game_name(CONTEXT.game), suffix);
	f = fopen(path, "w");
	if (!f)
		target_err("Unable to open debug capture file '%s': %s.\n", path, strerror(errno));
	return f;
}

static void debug_capture_close(FILE** f)
{
	if (*f) {
		if (fclose(*f) != 0)
			debug_capture_error("closing");
		*f = 0;
	}
}

/* Used both by instruction traces and by one-shot breakpoint reports. */
static void debug_cpu_dump(FILE* f, int cpu, adv_bool prefix)
{
	char dasm[128];
	const INT8* layout;
	unsigned pc = activecpu_get_pc();
	unsigned width = (activecpu_addrbus_width(ADDRESS_SPACE_PROGRAM) + 3) / 4;
	int i;

	/* Disassemblers may use memory accessors. Do not log their reads as CPU traffic. */
	debug_watch_suppressed = 1;
	activecpu_dasm(dasm, pc);
	if (prefix)
		fprintf(f, "[CPU%d] ", cpu);
	fprintf(f, "%0*X: %-25s | ", width, pc, dasm);
	layout = (const INT8*)activecpu_register_layout();
	if (layout) {
		for (i = 0; i < 32 && layout[i]; ++i) {
			const char* reg;
			if (layout[i] == -1)
				continue;
			reg = activecpu_reg_string(layout[i]);
			if (reg)
				fprintf(f, "%s ", *reg == '~' ? reg + 1 : reg);
		}
	}
	debug_watch_suppressed = 0;
	fprintf(f, "\n");
	if (fflush(f) != 0)
		debug_capture_error("writing");
}

void debug_cpu_hook(void)
{
	struct advance_record_context* context = &CONTEXT.record;
	int cpu = cpu_getactivecpu();
	if (cpu < 0 || context->state.debug_frame_counter < context->config.debug_start)
		return;

	if (debug_cpu_active == -1 || debug_cpu_active == cpu)
		debug_cpu_dump(debug_cpu_trace_file, cpu, debug_cpu_active == -1);

	if (debug_break_active && cpu == context->config.debug_break_cpu
		&& activecpu_get_pc() == context->config.debug_break_address) {
		int i;
		debug_break_active = 0;
		fprintf(debug_break_file, "Frame %u\n", context->state.debug_frame_counter);
		debug_cpu_dump(debug_break_file, cpu, 1);
		if (debug_capture_failed)
			return;
		context->state.debug_break_pending = 1;
		/* Leave timers/video running so even a breakpoint at reset gets a PNG.
		   CPU cores can finish the instruction containing this hook. */
		for (i = 0; i < cpu_gettotalcpu(); ++i)
			cpunum_suspend(i, SUSPEND_REASON_DISABLE, 1);
	}
}

void debug_watch_hook(int space, offs_t address, unsigned size, UINT64 data, int write)
{
	struct advance_record_context* context = &CONTEXT.record;
	UINT64 start = context->config.debug_watch_address;
	UINT64 end = start + context->config.debug_watch_length;
	int cpu = cpu_getactivecpu();
	if (space != ADDRESS_SPACE_PROGRAM || debug_watch_suppressed
		|| cpu != context->config.debug_watch_cpu || cpu != cpu_getexecutingcpu()
		|| context->state.debug_frame_counter < context->config.debug_start
		|| (UINT64)address >= end || (UINT64)address + size <= start)
		return;
	fprintf(debug_watch_file, "Frame %u [CPU%d] PC=%08X %c%u %08X = %0*llX\n",
		context->state.debug_frame_counter, cpu, activecpu_get_previouspc(),
		write ? 'W' : 'R', size * 8, address, size * 2, (unsigned long long)data);
	if (fflush(debug_watch_file) != 0)
		debug_capture_error("writing");
}
#endif

/**
 * State of the check of the save states.
 */
static struct {
	FILE* f; /**< Log of the frames. */
	int phase; /**< 0 before the start, then the number of the current pass. */
	adv_bool save_flag; /**< If the final state of the pass was already requested. */
	unsigned audio_crc; /**< Checksum of the audio of the last frame. */
} debug_state;

static void debug_state_name(char* buffer, unsigned size, unsigned index)
{
	snprintf(buffer, size, "%s-debug%u", mame_game_name(CONTEXT.game), index);
}

/**
 * Check of the save states.
 * The first run saves the state 0 at the start frame, runs some frames, saves the
 * state 1, loads the state 0, runs the same frames again and saves the state 2.
 * With debug_state_load a new process loads the state 0 in the first frame, when the
 * game has not yet configured the hardware, runs the same frames, and saves the state 3.
 * If the states are complete, the states 1, 2 and 3 are equal, and also the logged
 * checksums of the video and audio of each frame.
 * The frames are identified by the emulated frame counter, restored by the load.
 */
void osd_debug_state(mame_bitmap* bitmap)
{
	struct advance_record_config_context* config = &CONTEXT.record.config;
	unsigned frame = cpu_getcurrentframe();
	unsigned end = config->debug_state + config->debug_state_length;
	unsigned start = config->debug_state_load ? 1 : config->debug_state;
	const rectangle* area = &Machine->absolute_visible_area;
	unsigned pixel = bitmap->depth == 32 ? 4 : 2;
	unsigned video_crc = 0;
	char name[256];
	int y;

	advance_remote_popup();

	if (config->debug_state == 0)
		return;

	/* the messages about the save and load must not change the bitmap */
	ui_popup_time(0, " ");

	/* a request can wait more frames for the end of the anonymous timers */
	if (mame_is_saveload_pending())
		return;

	if (debug_state.phase == 0) {
		if (frame < start)
			return;

		snprintf(name, sizeof(name), "%s/%s.%s", config->dir_buffer, mame_game_name(CONTEXT.game), config->debug_state_load ? "load" : "state");
		debug_state.f = fopen(name, "w");
		if (!debug_state.f) {
			target_err("Unable to open debug state file '%s': %s.\n", name, strerror(errno));
			CONTEXT.input.state.input_forced_exit_flag = 1;
			return;
		}

		debug_state_name(name, sizeof(name), 0);
		if (config->debug_state_load) {
			debug_state.phase = 3;
			mame_schedule_load(name);
		} else {
			debug_state.phase = 1;
			mame_schedule_save(name);
		}
		return;
	}

	if (debug_state.save_flag) {
		/* the final state of the pass is now saved */
		debug_state.save_flag = 0;
		if (debug_state.phase != 1) {
			fclose(debug_state.f);
			debug_state.f = 0;
			config->debug_state = 0;
			CONTEXT.input.state.input_forced_exit_flag = 1;
			return;
		}
		debug_state.phase = 2;
		debug_state_name(name, sizeof(name), 0);
		mame_schedule_load(name);
		return;
	}

	video_update_async_wait();
	for (y = area->min_y; y <= area->max_y; ++y)
		video_crc = crc32(video_crc, (unsigned char*)bitmap->base + y * bitmap->rowbytes + area->min_x * pixel, (area->max_x - area->min_x + 1) * pixel);

	fprintf(debug_state.f, "%d %u %08x %08x\n", debug_state.phase, frame, video_crc, debug_state.audio_crc);

	if (frame >= end) {
		debug_state.save_flag = 1;
		debug_state_name(name, sizeof(name), debug_state.phase);
		mame_schedule_save(name);
	}
}

static int input_log_open(const struct mame_option* advance)
{
	const char* playback = advance->playback_file_buffer;
	const char* record = advance->record_file_buffer;
	const char* game = mame_game_name(advance->game);
	struct input_log_header header;

	if (*playback && strcmp(playback, record) == 0) {
		target_err("Use different files for input recording and playback.\n");
		return -1;
	}

	/* validate the playback before opening the recording for writing */
	if (*playback) {
		log_std(("glue: opening playback file %s\n", playback));
		options.playback = mame_fopen(playback, 0, FILETYPE_INPUTLOG, 0);
		if (!options.playback) {
			target_err("Error opening the input playback file '%s'.\n", playback);
			goto error;
		}
		if (mame_fread(options.playback, &header, sizeof(header)) != sizeof(header)) {
			target_err("Error reading the input playback file '%s'.\n", playback);
			goto error;
		}
		if (!input_log_header_valid(&header, playback))
			goto error;
		if (strcmp(header.game, game) != 0) {
			target_err("The playback game '%s' and the requested game '%s' don't match.\n", header.game, game);
			goto error;
		}
	}

	if (*record) {
		log_std(("glue: opening record file %s\n", record));
		options.record = mame_fopen(record, 0, FILETYPE_INPUTLOG, 1);
		if (!options.record) {
			target_err("Error opening the input record file '%s'.\n", record);
			goto error;
		}
		memset(&header, 0, sizeof(header));
		memcpy(header.magic, INPUT_LOG_MAGIC, sizeof(header.magic));
		strncpy(header.game, game, sizeof(header.game) - 1);
		if (mame_fwrite(options.record, &header, sizeof(header)) != sizeof(header)) {
			target_err("Error writing the input record file '%s'.\n", record);
			goto error;
		}
	}

	return 0;

error:
	if (options.playback) {
		mame_fclose(options.playback);
		options.playback = 0;
	}
	if (options.record) {
		mame_fclose(options.record);
		options.record = 0;
	}
	return -1;
}

/**
 * Run a game
 */
#if MAMERR_MISSING_FILES != OS_EXIT_MISSING_FILES || MAMERR_DEVICE != OS_EXIT_DEVICE || MAMERR_FATALERROR != OS_EXIT_EMULATION
#error The MAMERR_* codes must match the OS_EXIT_* ones
#endif

int mame_game_run(struct advance_context* context, const struct mame_option* advance)
{
	int r;
	int game_index;

	/* resources have no runnable hardware configuration */
	if (!advance->game || !mame_game_runnable(advance->game)) {
		target_err("The selected entry is a non-runnable ROM resource.\n");
		return -OS_EXIT_GAME;
	}

	/* store the game pointer */
	context->game = advance->game;

#ifdef MAME_DEBUG
	{
		machine_config machine;
		int count;
		expand_machine_driver(((const game_driver*)context->game)->drv, &machine);
		for (count = 0; count < MAX_CPU && machine.cpu[count].cpu_type != CPU_DUMMY; ++count) {
		}
		if (context->record.config.debug_cpu >= count
			|| context->record.config.debug_watch_cpu >= count
			|| context->record.config.debug_break_cpu >= count) {
			target_err("Debug CPU index out of range: this game has %d CPUs.\n", count);
			return -OS_EXIT_COMMAND_LINE;
		}
	}
	debug_cpu_active = context->record.config.debug_cpu;
	debug_watch_active = context->record.config.debug_watch_cpu >= 0;
	debug_break_active = context->record.config.debug_break_cpu >= 0;
#else
	if (context->record.config.debug_cpu >= -1 || context->record.config.debug_watch_cpu >= 0
		|| context->record.config.debug_break_cpu >= 0) {
		target_err("-debug_cpu, -debug_watch and -debug_break require debugger support (make CONF_DEBUGGER=yes).\n");
		return -OS_EXIT_COMMAND_LINE;
	}
#endif

	options.record = 0;
	options.playback = 0;
	/* the check of the save states compares repeated runs, and the remote control stops the emulation */
	options.fixed_time = context->record.config.debug_state != 0 || advance_remote_is_active();
	options.language_file = 0;
	options.logfile = 0; /* use internal logging */
	options.mame_debug = advance->debug_flag;
	options.cheat = advance->cheat_flag;
	options.jit = context->global.config.jit_flag;
	options.slowdown = context->global.config.slowdown != SLOWDOWN_FAST; /* the auto slowdown starts accurate */
	options.slowdown_supported = 0; /* set by the emulated CPU when reset */
	options.render_accurate = context->global.config.render != RENDER_FAST; /* the software rendering starts accurate */
	options.render_supported = 0; /* set by the emulated graphics hardware when started */
#ifdef MAME_DEBUG
	if (options.mame_debug || debug_cpu_active >= -1 || debug_break_active)
		options.jit = 0;
#endif
	options.gui_host = 1; /* this prevents text mode messages that may stop the execution */
	/* Startup prompts need a visible display. */
	options.skip_disclaimer = context->global.config.quiet_flag || context->video.config.bench_emu_flag || advance_remote_is_active();
	options.skip_gameinfo = options.skip_disclaimer;
	options.skip_warnings = options.skip_disclaimer;
	options.samplerate = advance->samplerate;
	options.use_samples = advance->samples_flag;
	options.brightness = advance->brightness;
	options.pause_bright = context->global.config.pause_brightness;
	options.gamma = advance->gamma;
	options.vector_width = advance->vector_width;
	options.vector_height = advance->vector_height;
	options.ui_orientation = 0;
	if ((advance->ui_orientation & OSD_ORIENTATION_SWAP_XY) != 0)
		options.ui_orientation |= ORIENTATION_SWAP_XY;
	if ((advance->ui_orientation & OSD_ORIENTATION_FLIP_X) != 0)
		options.ui_orientation |= ORIENTATION_FLIP_X;
	if ((advance->ui_orientation & OSD_ORIENTATION_FLIP_Y) != 0)
		options.ui_orientation |= ORIENTATION_FLIP_Y;
	options.beam = advance->beam;
	options.vector_flicker = advance->vector_flicker;
	options.vector_intensity = advance->vector_intensity;
	options.translucency = advance->translucency;
	options.antialias = advance->antialias;
	options.use_artwork = 0;
	if (advance->artwork_backdrop_flag)
		options.use_artwork |= ARTWORK_USE_BACKDROPS;
	if (advance->artwork_overlay_flag)
		options.use_artwork |= ARTWORK_USE_OVERLAYS;
	if (advance->artwork_bezel_flag)
		options.use_artwork |= ARTWORK_USE_BEZELS;
	options.artwork_res = advance->artwork_scale;
	if (options.artwork_res == 0)
		options.artwork_res = 2; /* auto is 2 */
	options.artwork_crop = advance->artwork_crop_flag;
	options.artwork_view = advance->artwork_view_buffer;
	if (advance->savegame_file_buffer[0] != 0)
		options.savegame = advance->savegame_file_buffer;
	else
		options.savegame = 0; /* no savegame file to load */
	options.auto_save = 0; /* 1 to automatically save/restore at startup/quitting time */
	options.debug_width = advance->debug_width;
	options.debug_height = advance->debug_height;
	options.debug_depth = 8;
	options.controller = 0; /* no controller file to load */

#ifdef MESS
	options.ram = advance->ram;
	options.ui_flag = advance->ui_flag;
#endif

	if (!context->game) {
		target_err("No game specified.\n");
		return -1;
	}

	cheatfile = (char*)advance->cheat_file_buffer;
	db_filename = advance->hiscore_file_buffer;

	for (game_index = 0; drivers[game_index]; ++game_index)
		if ((const game_driver*)context->game == drivers[game_index])
			break;
	assert(drivers[game_index] != 0);
	if (!drivers[game_index])
		return -1;

	if (input_log_open(advance) != 0)
		return -OS_EXIT_FILE;

	if (advance->bios_buffer[0] == 0 || strcmp(advance->bios_buffer, "default") == 0)
		options.bios = 0;
	else
		options.bios = strdup(advance->bios_buffer);

	if (advance->language_file_buffer[0])
		options.language_file = mame_fopen(0, advance->language_file_buffer, FILETYPE_LANGUAGE, 0);

	if (context->video.config.record_speed_flag)
		GLUE.sound_speed = 1.0;
	else
		GLUE.sound_speed = context->video.config.fps_speed_factor;
	GLUE.sound_fps = context->video.config.fps_fixed;

	hardware_script_info(mame_game_description(context->game), mame_game_manufacturer(context->game), mame_game_year(context->game), "Loading");

#ifdef MAME_DEBUG
	debug_capture_failed = 0;
	debug_watch_suppressed = 0;
	if (debug_cpu_active >= -1 && !(debug_cpu_trace_file = debug_capture_open("cpu")))
		goto trace_open_error;
	if (debug_watch_active && !(debug_watch_file = debug_capture_open("watch")))
		goto trace_open_error;
	if (debug_break_active) {
		char path[FILE_MAXPATH];
		if (!(debug_break_file = debug_capture_open("break")))
			goto trace_open_error;
		/* A missed breakpoint must not leave a screenshot from a previous run. */
		snprintf(path, sizeof(path), "%s/%s.break.png", context->record.config.dir_buffer, mame_game_name(context->game));
		if (unlink(path) != 0 && errno != ENOENT) {
			target_err("Unable to remove old breakpoint screenshot '%s': %s.\n", path, strerror(errno));
			goto trace_open_error;
		}
	}
#endif

	if (advance_remote_start() != 0) {
		r = -OS_EXIT_COMMAND_LINE;
	} else {
		r = run_game(game_index);
		advance_remote_stop();
	}

#ifdef MAME_DEBUG
	goto trace_done;
trace_open_error:
	r = -OS_EXIT_FILE;
trace_done:
	debug_cpu_active = -2;
	debug_watch_active = debug_break_active = 0;
	debug_capture_close(&debug_cpu_trace_file);
	debug_capture_close(&debug_watch_file);
	debug_capture_close(&debug_break_file);
	if (context->record.state.debug_break_failed)
		target_err("Error writing breakpoint screenshot.\n");
	if (debug_capture_failed || context->record.state.debug_break_failed)
		r = -OS_EXIT_FILE;
#endif

	if (options.bios) {
		free(options.bios);
		options.bios = 0;
	}
	if (options.language_file) {
		mame_fclose(options.language_file);
		options.language_file = 0;
	}
	if (options.record) {
		mame_fclose(options.record);
		options.record = 0;
	}
	if (options.playback) {
		mame_fclose(options.playback);
		options.playback = 0;
	}

	return r;
}

/**
 * Max number of port.
 */
#define GLUE_PORT_MAX 2048

/**
 * Single port.
 */
#define S(name, desc, NAME) \
	{ name, desc, MAME_PORT_UI(IPT_ ## NAME) },

/**
 * Unamed single port.
 */
#define SU(name, NAME) \
	{ name, name, MAME_PORT_UI(IPT_ ## NAME) },

/**
 * Player port.
 */
#define P(name, desc, NAME) \
	{ "p1_" name, "Player 1 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 1) }, \
	{ "p2_" name, "Player 2 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 2) }, \
	{ "p3_" name, "Player 3 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 3) }, \
	{ "p4_" name, "Player 4 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 4) }, \
	{ "p5_" name, "Player 5 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 5) }, \
	{ "p6_" name, "Player 6 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 6) }, \
	{ "p7_" name, "Player 7 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 7) }, \
	{ "p8_" name, "Player 8 " desc, MAME_PORT_PLAYER(IPT_ ## NAME, 8) },

/**
 * Player port with double keyboard sequence.
 * The order of the names must match glue_port_seqtype(): the first one is the
 * increment sequence, that moves right or down, and the second one the
 * decrement sequence. The pedals are the exception, with the decrement first.
 */
#define PE(name1, name2, desc1, desc2, NAME) \
	{ "p1_" name1, "Player 1 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 1, 0) }, \
	{ "p1_" name2, "Player 1 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 1, 1) }, \
	{ "p2_" name1, "Player 2 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 2, 0) }, \
	{ "p2_" name2, "Player 2 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 2, 1) }, \
	{ "p3_" name1, "Player 3 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 3, 0) }, \
	{ "p3_" name2, "Player 3 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 3, 1) }, \
	{ "p4_" name1, "Player 4 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 4, 0) }, \
	{ "p4_" name2, "Player 4 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 4, 1) }, \
	{ "p5_" name1, "Player 5 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 5, 0) }, \
	{ "p5_" name2, "Player 5 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 5, 1) }, \
	{ "p6_" name1, "Player 6 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 6, 0) }, \
	{ "p6_" name2, "Player 6 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 6, 1) }, \
	{ "p7_" name1, "Player 7 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 7, 0) }, \
	{ "p7_" name2, "Player 7 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 7, 1) }, \
	{ "p8_" name1, "Player 8 " desc1, MAME_PORT_INDEX(IPT_ ## NAME, 8, 0) }, \
	{ "p8_" name2, "Player 8 " desc2, MAME_PORT_INDEX(IPT_ ## NAME, 8, 1) },

#define K(name) \
	{ "key_" name, "Key " name, { name } },

#define O(name) \
	{ "other_" name, "Other " name, { name } },

#define O1(name, re1) \
	{ "other_" name, "Other " name, { re1 } },

#define O2(name, re1, re2) \
	{ "other_" name, "Other " name, { re1, re2 } },

#define O3(name, re1, re2, re3) \
	{ "other_" name, "Other " name, { re1, re2, re3 } },

#define O4(name, re1, re2, re3, re4) \
	{ "other_" name, "Other " name, { re1, re2, re3, re4 } },

#define K1(name, re1) \
	{ "key_" name, "Key " name, { re1 } },

#define K2(name, re1, re2) \
	{ "key_" name, "Key " name, { re1, re2 } },

#define K3(name, re1, re2, re3) \
	{ "key_" name, "Key " name, { re1, re2, re3 } },

#define K4(name, re1, re2, re3, re4) \
	{ "key_" name, "Key " name, { re1, re2, re3, re4 } },

#define K5(name, re1, re2, re3, re4, re5) \
	{ "key_" name, "Key " name, { re1, re2, re3, re4, re5 } },

struct glue_port_name {
	const char* name;
	char desc[64];
	const char* glob[8];
};

#ifdef MESS
/**
 * Keyboard name definitions.
 * This list defines some common names used in keyboards.
 * Note that the order of definition is relevant on the recognition of
 * the key from it's free form description on the MESS driver port list.
 */
static struct glue_port_name GLUE_KEYBOARD_STD[] = {

	K("q")
	K("w")
	K("e")
	K("r")
	K("t")
	K("y")
	K("u")
	K("i")
	K("o")
	K("p")
	K("a")
	K("s")
	K("d")
	K("f")
	K("g")
	K("h")
	K("j")
	K("k")
	K("l")
	K("z")
	K("x")
	K("c")
	K("v")
	K("b")
	K("n")
	K("m")

	K4("pad_0", "keypad*0", "0*keypad?", "0*kp?", "kp*0")
	K4("pad_1", "keypad*1", "1*keypad?", "1*kp?", "kp*1")
	K4("pad_2", "keypad*2", "2*keypad?", "2*kp?", "kp*2")
	K4("pad_3", "keypad*3", "3*keypad?", "3*kp?", "kp*3")
	K4("pad_4", "keypad*4", "4*keypad?", "4*kp?", "kp*4")
	K4("pad_5", "keypad*5", "5*keypad?", "5*kp?", "kp*5")
	K4("pad_6", "keypad*6", "6*keypad?", "6*kp?", "kp*6")
	K4("pad_7", "keypad*7", "7*keypad?", "7*kp?", "kp*7")
	K4("pad_8", "keypad*8", "8*keypad?", "8*kp?", "kp*8")
	K4("pad_9", "keypad*9", "9*keypad?", "9*kp?", "kp*9")
	K4("pad_enter", "keypad*enter", "enter*keypad?", "enter*kp?", "kp*enter")
	K4("pad_minus", "keypad*-", "-*keypad?", "-*kp?", "kp*-")
	K4("pad_plus", "keypad*+", "+*keypad?", "+*kp?", "kp*+")
	K4("pad_slash", "keypad*/", "/*keypad?", "/*kp?", "kp*/")
	K4("pad_colon", "keypad*.", ".*keypad?", ".*kp?", "kp*.")
	K4("pad_diesis", "keypad*#", "#*keypad?", "#*kp?", "kp*#")
	K4("pad_asterisk", "keypad*\\*", "\\**keypad?", "\\**kp?", "kp*\\*")

	K1("0", "0")
	K1("1", "1")
	K1("2", "2")
	K1("3", "3")
	K1("4", "4")
	K1("5", "5")
	K1("6", "6")
	K1("7", "7")
	K1("8", "8")
	K1("9", "9")

	K2("esc", "esc", "escape")
	K2("enter", "enter", "return")
	K2("backspace", "back*space", "clr")
	K("tab")
	K2("space", "space", "?space?")
	K2("ins", "ins", "insert")
	K2("del", "del", "delete")
	K("home")
	K("end")
	K("fctn")
	K("restore")
	K("store")
	K("play")
	K("print")
	K("hold")
	K("rew")
	K("record")
	K2("break", "break", "brk")
	K("graph")
	K("pause")
	K("menu")
	K("stop")
	K("again")
	K("undo")
	K("move")
	K("copy")
	K("open")
	K("edit")
	K("paste")
	K("find")
	K("cut")
	K("help")
	K("back")
	K("forward")
	K2("capslock", "caps*lock", "shift*lock")
	K1("scrlock", "scroll*lock")
	K1("numlock", "num*lock")
	K("quickload")
	K2("pgup", "pgup", "page*up")
	K2("pgdn", "pgdn", "page*down")

	K2("backquote", "backquote", "`")
	K2("minus", "minus", "-")
	K2("plus", "plus", "+")
	K2("asterisk", "asterisk", "\\*")
	K2("equals", "equals", "=")
	K2("openbrace", "openbrace", "(")
	K2("closebrace", "closebrace", ")")
	K2("semicolon", "semicolon", ";")
	K2("quote", "quote", "'")
	K2("backslash", "backslash", "\\\\")
	K2("less", "less", "<")
	K2("comma", "comma", ",")
	K2("period", "period", ".")
	K2("slash", "slash", "/")
	K2("colon", "colon", ":")
	K2("pound", "pound", "£")
	K2("doublequote", "doublequote", "\"")
	K2("diesis", "diessi", "#")

	K3("lshift", "lshift", "left?shift", "shift?left")
	K3("rshift", "rshift", "right?shift", "shift?right")
	K4("lctrl", "lctrl", "lcontrol", "left?ctrl", "ctrl?left")
	K4("rctrl", "rctrl", "rcontrol", "right?ctrl", "ctrl?right")
	K3("lalt", "lalt", "left?alt", "alt?left")
	K3("ralt", "ralt", "right?alt", "alt?right")
	K2("ctrl", "ctrl", "control")
	K("alt")
	K("shift")

	/* it's safe to have directions as last entries to prevent incorrect */
	/* recognition of "ctrl left" or similar */
	K2("left", "left", "cursor*left")
	K2("right", "right", "cursor*right")
	K2("up", "up", "cursor*up")
	K2("down", "down", "cursor*down")

	K("f1")
	K("f2")
	K("f3")
	K("f4")
	K("f5")
	K("f6")
	K("f7")
	K("f8")
	K("f9")
	K("f10")
	K("f11")
	K("f12")
	K("f13")
	K("f14")
	K("f15")
	K("f16")
	K("f17")
	K("f18")
	K("f19")
	K("f20")
	K("f21")
	K("f22")
	K("f23")
	K("f24")
	{
		0
	}
};
#endif

/**
 * Other port name definitions.
 */
static struct glue_port_name GLUE_OTHER_STD[] = {

	O2("stats", "stats", "statistics")
	O("start")
	O("select")
	O("collect")
	O("enter")
	O("stop")
	O1("stop_1", "stop?1")
	O1("stop_2", "stop?2")
	O1("stop_3", "stop?3")
	O2("pay", "pay", "payout")
	O("bet")
	O1("cancel", "cancel*")
	O1("call", "call*")
	O("confirm")
	O("take")
	O("hp")
	O("play")
	O("small")
	O("big")
	O("double")
	O("analyzer")
	O("advance")
	O("items")
	O1("drop_item", "drop item")
	O1("give_score", "give score")
	O("replay")
	O1("combine_action", "combine action")
	O1("save_game", "save game")
	O("update")
	O("hint")
	O("yes")
	O("no")
	O("chi")
	O("pon")
	O("kan")
	O("reach")
	O("ron")
	O("red")
	O("black")
	O2("grid", "grid", "toggle?grid")
	O1("p1_pad_1", "p1?pad?1")
	O1("p1_pad_2", "p1?pad?2")
	O1("p1_pad_3", "p1?pad?3")
	O1("p1_pad_4", "p1?pad?4")
	O1("p1_pad_5", "p1?pad?5")
	O1("p1_pad_6", "p1?pad?6")
	O1("p1_pad_7", "p1?pad?7")
	O1("p1_pad_8", "p1?pad?8")
	O1("p1_pad_9", "p1?pad?9")
	O1("p2_pad_1", "p2?pad?1")
	O1("p2_pad_2", "p2?pad?2")
	O1("p2_pad_3", "p2?pad?3")
	O1("p2_pad_4", "p2?pad?4")
	O1("p2_pad_5", "p2?pad?5")
	O1("p2_pad_6", "p2?pad?6")
	O1("p2_pad_7", "p2?pad?7")
	O1("p2_pad_8", "p2?pad?8")
	O1("p2_pad_9", "p2?pad?9")

	O("reset")
	O1("memory_reset", "memory?reset")
	O1("hopper_reset", "hopper?reset")
	O1("high_score_reset", "high?score?reset")
	O1("auto_up", "auto?up")
	O1("auto_down", "auto?down")

	O("up")
	O2("down", "down", "key?down")
	O("left")
	O("right")

	O1("top_center", "top?center")
	O1("bottom_center", "bottom?center")
	O1("top_left", "top?left")
	O1("bottom_left", "bottom?left")
	O1("top_right", "top?right")
	O1("bottom_right", "bottom?right")

	O1("hook_right", "hook?right")
	O1("hook_left", "hook?left")

	O1("left_trig", "l?trig")
	O1("right_trig", "r?trig")

	O2("next", "next", "next?game")
	O2("previous", "previous", "previous?game")
	O3("test", "test", "test switch", "test 1")
	O2("operator", "operator", "operator?menu")
	O("suicide")
	O2("center", "center", "move?to?center")

	O2("0", "0", "option?0")
	O3("1", "1", "option?1", "1 / clear")
	O2("2", "2", "option?2")
	O3("3", "3", "option?3", "3 / enter")
	O3("4", "4", "option?4", "4 / space")
	O2("5", "5", "option?5")
	O2("6", "6", "option?6")
	O2("7", "7", "option?7")
	O2("8", "8", "option?8")
	O2("9", "9", "option?9")

	O("q")
	O2("w", "w", "w / amulet")
	O2("e", "e", "e / black mace")
	O2("r", "r", "r / blood sword")
	O2("t", "t", "t / chalice")
	O2("y", "y", "y / coins")
	O2("u", "u", "u / cold fire")
	O2("i", "i", "i / crown")
	O2("o", "o", "o / crystal")
	O("p")
	O3("a", "a", "game?a", "skill?a")
	O2("s", "s", "s / dagger")
	O2("d", "d", "d / great circlet")
	O2("f", "f", "f / hunting horn")
	O2("g", "g", "g / long bow")
	O2("h", "h", "h / medallion")
	O2("j", "j", "j / onyx seal")
	O2("k", "k", "k / orb of quoid")
	O("l")
	O2("z", "z", "z / spell of release")
	O2("x", "x", "x / scepter")
	O4("c", "c", "game?c", "skill?c", "c / spell of seeing")
	O2("v", "v", "v / shield")
	O4("b", "b", "game?b", "skill?b", "b / silver wheat")
	O2("n", "n", "n / staff")
	O2("m", "m", "m / spell of understanding")
	{
		0
	}
};

/**
 * Input ports.
 * The port number are in a special uniqe format which allow to have different
 * values for port which requires a double specification.
 */
static struct mame_port GLUE_PORT[GLUE_PORT_MAX];

/**
 * Constant input ports.
 */
static struct mame_port GLUE_PORT_STD[] = {

	P("up", "Up", JOYSTICK_UP)
	P("down", "Down", JOYSTICK_DOWN)
	P("left", "Left", JOYSTICK_LEFT)
	P("right", "Right", JOYSTICK_RIGHT)

	P("doubleright_up", "Double Right Up", JOYSTICKRIGHT_UP)
	P("doubleright_down", "Double Right Down", JOYSTICKRIGHT_DOWN)
	P("doubleright_left", "Double Right Left", JOYSTICKRIGHT_LEFT)
	P("doubleright_right", "Double Right Right", JOYSTICKRIGHT_RIGHT)
	P("doubleleft_up", "Double Left Up", JOYSTICKLEFT_UP)
	P("doubleleft_down", "Double Left Down", JOYSTICKLEFT_DOWN)
	P("doubleleft_left", "Double Left Left", JOYSTICKLEFT_LEFT)
	P("doubleleft_right", "Double Left Right", JOYSTICKLEFT_RIGHT)

	PE("paddle_right", "paddle_left", "Paddle Right", "Paddle Left", PADDLE)
	PE("paddle_down", "paddle_up", "Paddle Down", "Paddle Up", PADDLE_V)

	PE("stick_right", "stick_left", "Stick Right", "Stick Left", AD_STICK_X)
	PE("stick_down", "stick_up", "Stick Down", "Stick Up", AD_STICK_Y)
	PE("stick_forward", "stick_backward", "Stick Forward", "Stick Backward", AD_STICK_Z)

	PE("stick2_right", "stick2_left", "Stick 2 Right", "Stick 2 Left", AD_STICK2_X)
	PE("stick2_down", "stick2_up", "Stick 2 Down", "Stick 2 Up", AD_STICK2_Y)
	PE("stick2_forward", "stick2_backward", "Stick 2 Forward", "Stick 2 Backward", AD_STICK2_Z)

	PE("lightgun_right", "lightgun_left", "Lightgun Right", "Lightgun Left", LIGHTGUN_X)
	PE("lightgun_down", "lightgun_up", "Lightgun Down", "Lightgun Up", LIGHTGUN_Y)

	PE("pedalgas_push", "pedalgas_release", "Pedal Gas", "Pedal Gas Release", PEDAL)
	PE("pedalbrake_push", "pedalbrake_release", "Pedal Brake", "Pedal Brake Release", PEDAL2)
	PE("pedalother_push", "pedalother_release", "Pedal Other", "Pedal Other Release", PEDAL3)

	PE("dial_right", "dial_left", "Dial Right", "Dial Left", DIAL)
	PE("dial_down", "dial_up", "Dial Down", "Dial Up", DIAL_V)

	PE("trackball_right", "trackball_left", "Trackball Right", "Trackball Left", TRACKBALL_X)
	PE("trackball_down", "trackball_up", "Trackball Down", "Trackball Up", TRACKBALL_Y)

	PE("mouse_right", "mouse_left", "Mouse Right", "Mouse Left", MOUSE_X)
	PE("mouse_down", "mouse_up", "Mouse Down", "Mouse Up", MOUSE_Y)

	P("button1", "Button 1", BUTTON1)
	P("button2", "Button 2", BUTTON2)
	P("button3", "Button 3", BUTTON3)
	P("button4", "Button 4", BUTTON4)
	P("button5", "Button 5", BUTTON5)
	P("button6", "Button 6", BUTTON6)
	P("button7", "Button 7", BUTTON7)
	P("button8", "Button 8", BUTTON8)
	P("button9", "Button 9", BUTTON9)
	P("button10", "Button 10", BUTTON10)

	P("top_left", "Button Top Left", BUTTON_TOP_LEFT)
	P("top_center", "Button Top Center", BUTTON_TOP_CENTER)
	P("top_right", "Button Top Right", BUTTON_TOP_RIGHT)
	P("bottom_left", "Button Bottom Left", BUTTON_BOTTOM_LEFT)
	P("bottom_center", "Button Bottom Center", BUTTON_BOTTOM_CENTER)
	P("bottom_right", "Button Bottom Right", BUTTON_BOTTOM_RIGHT)

	P("doubleleft_button1", "Double Left Button 1", JOYSTICKLEFT_BUTTON1)
	P("doubleleft_button2", "Double Left Button 2", JOYSTICKLEFT_BUTTON2)
	P("doubleright_button1", "Double Right Button 1", JOYSTICKRIGHT_BUTTON1)
	P("doubleright_button2", "Double Right Button 2", JOYSTICKRIGHT_BUTTON2)

	S("start1", "Start 1 Player", START1)
	S("start2", "Start 2 Players", START2)
	S("start3", "Start 3 Players", START3)
	S("start4", "Start 4 Players", START4)
	S("start5", "Start 5 Players", START5)
	S("start6", "Start 6 Players", START6)
	S("start7", "Start 7 Players", START7)
	S("start8", "Start 8 Players", START8)

	S("coin1", "Player 1 Coin", COIN1)
	S("coin2", "Player 2 Coin", COIN2)
	S("coin3", "Player 3 Coin", COIN3)
	S("coin4", "Player 4 Coin", COIN4)
	S("coin5", "Player 5 Coin", COIN5)
	S("coin6", "Player 6 Coin", COIN6)
	S("coin7", "Player 7 Coin", COIN7)
	S("coin8", "Player 8 Coin", COIN8)
	S("bill1", "Player 1 Bill", BILL1)

	S("service_coin1", "Service 1 Coin", SERVICE1)
	S("service_coin2", "Service 2 Coin", SERVICE2)
	S("service_coin3", "Service 3 Coin", SERVICE3)
	S("service_coin4", "Service 4 Coin", SERVICE4)
	S("service_coin5", "Service 5 Coin", SERVICE1)
	S("service_coin6", "Service 6 Coin", SERVICE2)
	S("service_coin7", "Service 7 Coin", SERVICE3)
	S("service_coin8", "Service 8 Coin", SERVICE4)

	S("service", "Service", SERVICE)
	S("tilt", "Tilt", TILT)
	S("interlock", "Door Interlock", INTERLOCK)
	S("volume_up", "Volume Up", VOLUME_UP)
	S("volume_down", "Volume Down", VOLUME_DOWN)

	P("mahjong_a", "Mahjong A", MAHJONG_A)
	P("mahjong_b", "Mahjong B", MAHJONG_B)
	P("mahjong_c", "Mahjong C", MAHJONG_C)
	P("mahjong_d", "Mahjong D", MAHJONG_D)
	P("mahjong_e", "Mahjong E", MAHJONG_E)
	P("mahjong_f", "Mahjong F", MAHJONG_F)
	P("mahjong_g", "Mahjong G", MAHJONG_G)
	P("mahjong_h", "Mahjong H", MAHJONG_H)
	P("mahjong_i", "Mahjong I", MAHJONG_I)
	P("mahjong_j", "Mahjong J", MAHJONG_J)
	P("mahjong_k", "Mahjong K", MAHJONG_K)
	P("mahjong_l", "Mahjong L", MAHJONG_L)
	P("mahjong_m", "Mahjong M", MAHJONG_M)
	P("mahjong_n", "Mahjong N", MAHJONG_N)
	P("mahjong_kan", "Mahjong Kan", MAHJONG_KAN)
	P("mahjong_pon", "Mahjong Pon", MAHJONG_PON)
	P("mahjong_chi", "Mahjong Chi", MAHJONG_CHI)
	P("mahjong_reach", "Mahjong Reach", MAHJONG_REACH)
	P("mahjong_ron", "Mahjong Ron", MAHJONG_RON)
	P("mahjong_bet", "Mahjong Bet", MAHJONG_BET)
	P("mahjong_chance", "Mahjong Last Chance", MAHJONG_LAST_CHANCE)
	P("mahjong_score", "Mahjong Score", MAHJONG_SCORE)
	P("mahjong_double_up", "Mahjong Double Up", MAHJONG_DOUBLE_UP)
	P("mahjong_flip_flop", "Mahjong Flip Flop", MAHJONG_FLIP_FLOP)

	/* MESS Specific */
#ifdef MESS
	P("start", "Start", START)
	P("select", "Select", SELECT)
#endif

	/* UI specific of AdvanceMAME */
	S("ui_mode_next", "Next Mode", UI_MODE_NEXT)
	S("ui_mode_pred", "Pred Mode", UI_MODE_PRED)
	S("ui_record_start", "Record Start", UI_RECORD_START)
	S("ui_record_stop", "Record Stop", UI_RECORD_STOP)
	S("ui_turbo", "Turbo", UI_TURBO)
	S("ui_cocktail", "Cocktail", UI_COCKTAIL)
	S("ui_help", "Help", UI_HELP)
	S("ui_keyboard", "Keyboard", UI_KEYBOARD)
	S("ui_startup", "Startup", UI_STARTUP_END)

	/* UI */
	S("ui_configure", "Configure", UI_CONFIGURE)
	S("ui_on_screen_display", "On Screen Display", UI_ON_SCREEN_DISPLAY)
	S("ui_pause", "Pause", UI_PAUSE)
	S("ui_reset_machine", "Reset", UI_RESET_MACHINE)
	S("ui_soft_reset", "Soft Reset", UI_SOFT_RESET)
	S("ui_show_gfx", "Graphics", UI_SHOW_GFX)
	S("ui_frameskip_dec", "Frameskip Dev", UI_FRAMESKIP_DEC)
	S("ui_frameskip_inc", "Frameskip Inc", UI_FRAMESKIP_INC)
	S("ui_throttle", "Throttle", UI_THROTTLE)
	S("ui_show_fps", "Show FPS", UI_SHOW_FPS)
	S("ui_snapshot", "Snapshot", UI_SNAPSHOT)
	S("ui_toggle_cheat", "Cheat", UI_TOGGLE_CHEAT)
	S("ui_home", "UI Home", UI_HOME)
	S("ui_end", "UI End", UI_END)
	S("ui_up", "UI Up", UI_UP)
	S("ui_down", "UI Down", UI_DOWN)
	S("ui_left", "UI Left", UI_LEFT)
	S("ui_right", "UI Right", UI_RIGHT)
	S("ui_select", "UI Select", UI_SELECT)
	S("ui_cancel", "UI Cancel", UI_CANCEL)
	S("ui_pan_up", "Pan Up", UI_PAN_UP)
	S("ui_pan_down", "Pan Down", UI_PAN_DOWN)
	S("ui_pan_left", "Pan Left", UI_PAN_LEFT)
	S("ui_pan_right", "Pan Right", UI_PAN_RIGHT)
	S("ui_show_profiler", "Profiler", UI_SHOW_PROFILER)
	S("ui_toggle_ui", "User Interface", UI_TOGGLE_UI)
	S("ui_toggle_debug", "Debug", UI_TOGGLE_DEBUG)
	S("ui_save_state", "Save State", UI_SAVE_STATE)
	S("ui_load_state", "Load State", UI_LOAD_STATE)

	SU("ui_add_cheat", UI_ADD_CHEAT)
	SU("ui_delete_cheat", UI_DELETE_CHEAT)
	SU("ui_save_cheat", UI_SAVE_CHEAT)
	SU("ui_watch_value", UI_WATCH_VALUE)
	SU("ui_edit_cheat", UI_EDIT_CHEAT)
	SU("ui_toggle_crosshair", UI_TOGGLE_CROSSHAIR)

	/* specific of AdvanceMAME */
	SU("safequit", MAME_PORT_SAFEQUIT)
	SU("event1", MAME_PORT_EVENT1)
	SU("event2", MAME_PORT_EVENT2)
	SU("event3", MAME_PORT_EVENT3)
	SU("event4", MAME_PORT_EVENT4)
	SU("event5", MAME_PORT_EVENT5)
	SU("event6", MAME_PORT_EVENT6)
	SU("event7", MAME_PORT_EVENT7)
	SU("event8", MAME_PORT_EVENT8)
	SU("event9", MAME_PORT_EVENT9)
	SU("event10", MAME_PORT_EVENT10)
	SU("event11", MAME_PORT_EVENT11)
	SU("event12", MAME_PORT_EVENT12)
	SU("event13", MAME_PORT_EVENT13)
	SU("event14", MAME_PORT_EVENT14)
	{
		0, 0, 0
	}
};

/**
 * Return the list of input port.
 * It's a list in the uniq format, not the MAME format.
 */
struct mame_port* mame_port_list(void)
{
	return GLUE_PORT;
}

struct mame_port* mame_port_find(unsigned port)
{
	struct mame_port* i;
	for (i = mame_port_list(); i->name; ++i)
		if (i->port == port)
			return i;
	return 0;
}

/**
 * Return the player number of a unique port.
 * \param port Port type. It's a port in the unique format, not the mame format.
 * \return 0 for global port, 1 for player 1 and so on...
 */
int mame_port_player(unsigned port)
{
	unsigned type = MAME_PORT_TYPE_GET(port);
	unsigned player = MAME_PORT_PLAYER_GET(port);

	switch (type) {
	case IPT_START1 : return 1;
	case IPT_START2 : return 2;
	case IPT_START3 : return 3;
	case IPT_START4 : return 4;
	case IPT_START5 : return 5;
	case IPT_START6 : return 6;
	case IPT_START7 : return 7;
	case IPT_START8 : return 8;
	case IPT_COIN1 : return 1;
	case IPT_COIN2 : return 2;
	case IPT_COIN3 : return 3;
	case IPT_COIN4 : return 4;
	case IPT_COIN5 : return 5;
	case IPT_COIN6 : return 6;
	case IPT_COIN7 : return 7;
	case IPT_COIN8 : return 8;
	case IPT_BILL1 : return 1;
	}

	return player;
}

/**
 * Convert a sequence from the MAME format to the internal format.
 */
void glue_seq_convert(unsigned* mame_seq, unsigned mame_max, unsigned* seq, unsigned max)
{
	unsigned j, i;
	adv_bool prev_or;
	adv_bool prev_not;

	j = 0;
	i = 0;
	prev_or = 0;
	prev_not = 0;

	while (j < mame_max && mame_seq[j] != CODE_NONE) {
		unsigned c = DIGITAL_SPECIAL_NONE;
		adv_bool c_set;

		switch (mame_seq[j]) {
		case CODE_OR :
			prev_or = 1; /* implicitely remove consecutive or */
			c_set = 0;
			break;
		case CODE_NOT :
			prev_not = 1;
			c_set = 0;
			break;
		case CODE_DEFAULT :
			c = DIGITAL_SPECIAL_AUTO;
			c_set = 1;
			break;
		default :
			c = code_to_oscode(mame_seq[j]);
			if (c != 0) {
				c_set = 1;
			} else {
				char token[128];
				code_to_token(mame_seq[j], token);
				c_set = 0;
				prev_not = 0; /* remove a code specific not */
				log_std(("WARNING:glue: unable to convert MAME code %d %s\n", mame_seq[j], token));
			}
			break;
		}
		if (c_set) {
			if (prev_or) {
				if (i < max) {
					seq[i] = DIGITAL_SPECIAL_OR;
					++i;
				}
				prev_or = 0;
			}
			if (prev_not) {
				if (i < max) {
					seq[i] = DIGITAL_SPECIAL_NOT;
					++i;
				}
				prev_not = 0;
			}
			if (i < max) {
				seq[i] = c;
				++i;
			}
		}
		++j;
	}

	while (i < max) {
		seq[i] = DIGITAL_SPECIAL_NONE;
		++i;
	}
}

/**
 * Convert a sequence to the MAME format from the internal format.
 */
void glue_seq_convertback(unsigned* seq, unsigned max, unsigned* mame_seq, unsigned mame_max)
{
	unsigned j, i;
	adv_bool prev_or;
	adv_bool prev_not;

	j = 0;
	i = 0;
	prev_or = 0;
	prev_not = 0;

	while (j < max && seq[j] != DIGITAL_SPECIAL_NONE) {
		unsigned c = CODE_NONE;
		adv_bool c_set;

		switch (seq[j]) {
		case DIGITAL_SPECIAL_OR :
			prev_or = 1; /* implicitely remove consecutive or */
			c_set = 0;
			break;
		case DIGITAL_SPECIAL_NOT :
			prev_not = 1;
			c_set = 0;
			break;
		case DIGITAL_SPECIAL_AUTO :
			c = CODE_DEFAULT;
			c_set = 1;
			break;
		default :
			c = oscode_to_code(seq[j]);
			/* ignore unmapped codes, it happen if the configuration */
			/* file refers at a control now removed */
			if (c != CODE_NONE) {
				c_set = 1;
			} else {
				c_set = 0;
				prev_not = 0; /* remove a code specific not */
				log_std(("WARNING:glue: unable to convert OSD code %d\n", seq[j]));
			}
			break;
		}
		if (c_set) {
			if (prev_or) {
				if (i < mame_max) {
					mame_seq[i] = CODE_OR;
					++i;
				}
				prev_or = 0;
			}
			if (prev_not) {
				if (i < mame_max) {
					mame_seq[i] = CODE_NOT;
					++i;
				}
				prev_not = 0;
			}
			if (i < mame_max) {
				mame_seq[i] = c;
				++i;
			}
		}
		++j;
	}

	while (i < mame_max) {
		mame_seq[i] = CODE_NONE;
		++i;
	}
}

#ifdef MESS
static unsigned glue_keyboard_find(const char* const_name)
{
	int i;
	char name_buffer[128];
	char* name;
	char* s;
	unsigned name_len;
	unsigned j, k;

	if (!const_name) {
		log_std(("ERROR:glue: keyboard port without a name\n"));
		return 0;
	}

	/* duplicate */
	sncpy(name_buffer, sizeof(name_buffer), const_name);
	name = name_buffer;

	/* comparison is in lower case */
	osd_strlwr(name);

	/* HACK for MESS c128 driver */
	if (strncmp(name, "(64)", 4) == 0)
		name += 4; /* remove starting "(64)" string */

	/* HACK for MESS coleco driver */
	s = strstr(name, "(pad 1)"); /* remove ending "(pad 1)" string */
	if (s && strlen(s) == 7)
		strcpy(s, "");
	s = strstr(name, "(pad 2)"); /* substitute ending "(pad 2)" string */
	if (s && strlen(s) == 7)
		strcpy(s, " keypad");

	/* search for exact match */
	for (j = 0; GLUE_KEYBOARD_STD[j].name; ++j) {
		for (k = 0; GLUE_KEYBOARD_STD[j].glob[k]; ++k) {
			if (sglob(name_buffer, GLUE_KEYBOARD_STD[j].glob[k])) {
				log_std(("glue: map key '%s' to control '%s' (exact)\n", name, GLUE_KEYBOARD_STD[j].name));
				return MAME_PORT_KEYBOARD(j);
			}
		}
	}

	/* search for a partial match */
	i = 0;
	name_len = strlen(name_buffer);
	while (i < name_len) {
		char c;
		const char* t;

		sskip(&i, name_buffer, " ");
		t = stoken(&c, &i, name_buffer, " ", "");

		for (j = 0; GLUE_KEYBOARD_STD[j].name; ++j) {
			for (k = 0; GLUE_KEYBOARD_STD[j].glob[k]; ++k) {
				if (sglob(t, GLUE_KEYBOARD_STD[j].glob[k])) {
					log_std(("glue: map key '%s' to control '%s' (partial)\n", name, GLUE_KEYBOARD_STD[j].name));
					return MAME_PORT_KEYBOARD(j);
				}
			}
		}
	}

	log_std(("WARNING:glue: keyboard port '%s' not recognized\n", name));

	return 0;
}
#endif

static unsigned glue_other_find(const char* const_name)
{
	int i;
	char name_buffer[128];
	char* name;
	char* s;
	unsigned name_len;
	unsigned j, k;

	if (!const_name) {
		log_std(("WARNING:glue: other port without a name\n"));
		return 0;
	}

	/* duplicate */
	sncpy(name_buffer, sizeof(name_buffer), const_name);
	name = name_buffer;

	/* comparison is in lower case */
	osd_strlwr(name);

	/* search for exact match */
	for (j = 0; GLUE_OTHER_STD[j].name; ++j) {
		for (k = 0; GLUE_OTHER_STD[j].glob[k]; ++k) {
			if (sglob(name_buffer, GLUE_OTHER_STD[j].glob[k])) {
				log_std(("glue: map other '%s' to control '%s' (exact)\n", name, GLUE_OTHER_STD[j].name));
				return MAME_PORT_OTHER(j);
			}
		}
	}

	log_std(("WARNING:glue: other port '%s' not recognized\n", name));

	return 0;
}

/**
 * Begin index of sequences for a MAME port type.
 */
unsigned glue_port_seq_begin(unsigned type)
{
	return 0;
}

/**
 * End index of sequences for a MAME port type.
 */
unsigned glue_port_seq_end(unsigned type)
{
	if (port_type_is_analog(type))
		return 2;
	else
		return 1;
}

/**
 * Check if a MAME port type is a pedal.
 * The MAME core moves the pedals only in the negative range, so they are
 * pressed with the decrement sequence and released with the increment one.
 * The first sequence of a pedal, named "push", must then be the decrement one.
 */
static adv_bool port_type_is_pedal(unsigned type)
{
	return type == IPT_PEDAL || type == IPT_PEDAL2 || type == IPT_PEDAL3;
}

/**
 * Return the sequence type of the specified index.
 * \param type Type of the port.
 * \param index Index of the port. The index must be from glue_port_seq_begin() to glue_port_seq_end() - 1;
 */
int glue_port_seqtype(unsigned type, unsigned index)
{
	if (port_type_is_pedal(type)) {
		switch (index) {
		case 0 : return SEQ_TYPE_DECREMENT;
		case 1 : return SEQ_TYPE_INCREMENT;
		}
	} else if (port_type_is_analog(type)) {
		switch (index) {
		case 0 : return SEQ_TYPE_INCREMENT;
		case 1 : return SEQ_TYPE_DECREMENT;
		}
	} else {
		return SEQ_TYPE_STANDARD;
	}

	return 0;
}

/**
 * Return the sequence structure of the specified type.
 * \param port Input port.
 * \param seqtype Sequence type.
 * \return Sequence pointer, or 0 if not available.
 */
input_seq* glue_portdef_seq_get(input_port_default_entry* port, int seqtype)
{
	switch (seqtype) {
	case SEQ_TYPE_STANDARD :
		return &port->defaultseq;
	case SEQ_TYPE_INCREMENT :
		if (port_type_is_analog(port->type))
			return &port->defaultincseq;
		break;
	case SEQ_TYPE_DECREMENT :
		if (port_type_is_analog(port->type))
			return &port->defaultdecseq;
		break;
	}

	return 0;
}

/**
 * Return the sequence structure of the specified type.
 * \param port Input port.
 * \param seqtype Sequence type.
 * \return Sequence pointer, or 0 if not available.
 */
input_seq* glue_port_seq_get(input_port_entry* port, int seqtype)
{
	switch (seqtype) {
	case SEQ_TYPE_STANDARD :
		return &port->seq;
	case SEQ_TYPE_INCREMENT :
		if (port_type_is_analog(port->type))
			return &port->analog.incseq;
		break;
	case SEQ_TYPE_DECREMENT :
		if (port_type_is_analog(port->type))
			return &port->analog.decseq;
		break;
	}

	return 0;
}

/**
 * Return the final evaulation of the sequence structure of the specified type.
 * This structure evaluate any DEFAULT or special code and return the
 * sequence ready for call seq_pressed().
 * \param port Input port.
 * \param seqtype Sequence type.
 * \return Sequence pointer. It's always available.
 */
input_seq* glue_portdef_seqeval_get(input_port_default_entry* port, int seqtype)
{
	return input_port_default_seq(port->type, port->player, seqtype);
}

/**
 * Return the final evaulation of the sequence structure of the specified type.
 * This structure evaluate any DEFAULT or special code and return the
 * sequence ready for call seq_pressed().
 * \param port Input port.
 * \param seqtype Sequence type.
 * \return Sequence pointer, or 0 if not available.
 */
input_seq* glue_port_seqeval_get(input_port_entry* port, int seqtype)
{
	return input_port_seq(port, seqtype);
}

adv_bool glue_is_portplayer(unsigned type)
{
	/* MAME is'nt able to differentiate from player 1 ports and global ports; */
	/* both have the player number 0 in the input_port_entry and input_port_default_entry vectors */
	if ((type >= __ipt_digital_joystick_start && type <= __ipt_digital_joystick_end)
		|| (type >= __ipt_analog_start && type <= __ipt_analog_end)
		|| (type >= IPT_BUTTON1 && type <= IPT_JOYSTICKRIGHT_BUTTON2)
		|| (type >= IPT_MAHJONG_A && type <= IPT_MAHJONG_SMALL)
		|| (type == IPT_SELECT) /* MESS specific */
		|| (type == IPT_START) /* MESS specific */
	) {
		return 1;
	} else {
		return 0;
	}
}

/**
 * Convert a MAME port value to the unique format.
 * \param type Type of the port. One of the IPT_* values.
 * \param player Port player.
 * \param seqtype Port squence type. One of SEQ_TYPE_* defines.
 * \param name Name of the port. Used to recognize keyboard port for mess.
 */
unsigned glue_port_convert(unsigned type, unsigned player, unsigned seqtype, const char* name)
{
	unsigned index;

#ifdef MESS
	/* keyboard ports have a special recognition */
	if (type == IPT_KEYBOARD) {
		return glue_keyboard_find(name);
	}
#endif

	/* other ports have a special recognition */
	if (type == IPT_OTHER) {
		return glue_other_find(name);
	}

	if (port_type_is_pedal(type)) {
		/* the "push" sequence of a pedal is the decrement one, see port_type_is_pedal() */
		switch (seqtype) {
		case SEQ_TYPE_STANDARD : /* used for the mame_analog port */
		case SEQ_TYPE_DECREMENT :
			index = 0;
			break;
		case SEQ_TYPE_INCREMENT :
			index = 1;
			break;
		default :
			log_std(("ERROR:glue: convert unsupported SEQ_TYPE_ constant %d\n", seqtype));
			return 0;
		}
	} else if (port_type_is_analog(type)) {
		switch (seqtype) {
		case SEQ_TYPE_STANDARD : /* used for the mame_analog port */
		case SEQ_TYPE_INCREMENT :
			index = 0;
			break;
		case SEQ_TYPE_DECREMENT :
			index = 1;
			break;
		default :
			log_std(("ERROR:glue: convert unsupported SEQ_TYPE_ constant %d\n", seqtype));
			return 0;
		}
	} else {
		switch (seqtype) {
		case SEQ_TYPE_STANDARD :
			index = 0;
			break;
		default :
			log_std(("ERROR:glue: convert unsupported SEQ_TYPE_ constant %d\n", seqtype));
			return 0;
		}
	}

	if (glue_is_portplayer(type)) {
		/* it's a player port */
		player += 1;
	} else {
		if (player != 0) {
			log_std(("ERROR:glue: convert unexpected player specification for port type %d\n", type));
		}
		/* it's a global port */
		player = 0;
	}

	return MAME_PORT_INDEX(type, player, index);
}

/**
 * Convert a port from the unique format to the MAME format.
 * The conversion works only for global ports. Any game specific
 * port is ignored.
 * \param port Unique port to convert.
 * \param seqtype Resulting sequence type.
 * \return Pointer at the mame port found or 0.
 */
input_port_default_entry* glue_port_convertback(unsigned port, int* seqtype)
{
	input_port_default_entry* j;
	unsigned type;
	unsigned player;
	unsigned index;

	type = MAME_PORT_TYPE_GET(port);

	player = MAME_PORT_PLAYER_GET(port);
	if (glue_is_portplayer(type)) {
		if (player == 0) {
			log_std(("ERROR:glue: convertback missing player specification for port type %d\n", type));
		}
		/* it's a player port */
		player -= 1;
	} else {
		if (player != 0) {
			log_std(("ERROR:glue: convertback unexpected player specification for port type %d\n", type));
		}
		/* it's a global port */
		player = 0;
	}

	index = MAME_PORT_INDEX_GET(port);

	*seqtype = glue_port_seqtype(type, index);

	j = get_input_port_list();
	while (j->type != IPT_END) {
		if (j->type == type && j->player == player) {
			return j;
		}
		++j;
	}

	return 0;
}

/**
 * List of default port types reported at the user interface commmands.
 * These are the MAME user interface port normally not defined in the game driver.
 */
static unsigned PORT_TYPE_REPORT_DEFAULT[] = {
	IPT_UI_MODE_NEXT,
	IPT_UI_MODE_PRED,
	IPT_UI_RECORD_START,
	IPT_UI_RECORD_STOP,
	IPT_UI_TURBO,
	IPT_UI_COCKTAIL,
	IPT_UI_HELP,
	IPT_UI_KEYBOARD,
	IPT_UI_STARTUP_END,

	IPT_UI_CONFIGURE,
	IPT_UI_ON_SCREEN_DISPLAY,
	IPT_UI_PAUSE,
	IPT_UI_RESET_MACHINE,
	/* IPT_UI_SHOW_GFX, */
	IPT_UI_FRAMESKIP_DEC,
	IPT_UI_FRAMESKIP_INC,
	IPT_UI_THROTTLE,
	IPT_UI_SHOW_FPS,
	IPT_UI_SNAPSHOT,
	IPT_UI_TOGGLE_CHEAT,
	IPT_UI_HOME,
	IPT_UI_END,
	IPT_UI_UP,
	IPT_UI_DOWN,
	IPT_UI_LEFT,
	IPT_UI_RIGHT,
	IPT_UI_SELECT,
	IPT_UI_CANCEL,
	IPT_UI_PAN_UP,
	IPT_UI_PAN_DOWN,
	IPT_UI_PAN_LEFT,
	IPT_UI_PAN_RIGHT,
	/* IPT_UI_SHOW_PROFILER, */
	IPT_UI_TOGGLE_UI,
	/* IPT_UI_TOGGLE_DEBUG, */
	IPT_UI_SAVE_STATE,
	IPT_UI_LOAD_STATE,
	/* IPT_UI_ADD_CHEAT, */
	/* IPT_UI_DELETE_CHEAT, */
	/* IPT_UI_SAVE_CHEAT, */
	/* IPT_UI_WATCH_VALUE, */
	/* IPT_UI_EDIT_CHEAT, */
	IPT_UI_TOGGLE_CROSSHAIR,
	0
};

/**
 * Check if a port is a command of the emulator user interface, and not a control of the game.
 */
int mame_port_is_ui(unsigned port)
{
	unsigned k;

	for (k = 0; PORT_TYPE_REPORT_DEFAULT[k] != 0; ++k)
		if (PORT_TYPE_REPORT_DEFAULT[k] == MAME_PORT_TYPE_GET(port))
			return 1;

	return 0;
}

/**
 * List of game port types reported at the user interface commmands.
 * These are the game specific ports defined in the game driver.
 */
static unsigned PORT_TYPE_REPORT_GAME[] = {
#ifdef MESS
	IPT_START,
	IPT_SELECT,
#endif

	IPT_JOYSTICK_UP,
	IPT_JOYSTICK_DOWN,
	IPT_JOYSTICK_LEFT,
	IPT_JOYSTICK_RIGHT,
	IPT_JOYSTICKRIGHT_UP,
	IPT_JOYSTICKRIGHT_DOWN,
	IPT_JOYSTICKRIGHT_LEFT,
	IPT_JOYSTICKRIGHT_RIGHT,
	IPT_JOYSTICKLEFT_UP,
	IPT_JOYSTICKLEFT_DOWN,
	IPT_JOYSTICKLEFT_LEFT,
	IPT_JOYSTICKLEFT_RIGHT,

	/* for the analog ports only the increment and decrement sequences are reported */
	IPT_PADDLE,
	IPT_PADDLE_V,
	IPT_AD_STICK_X,
	IPT_AD_STICK_Y,
	IPT_AD_STICK_Z,
	IPT_AD_STICK2_X,
	IPT_AD_STICK2_Y,
	IPT_AD_STICK2_Z,
	IPT_LIGHTGUN_X,
	IPT_LIGHTGUN_Y,
	IPT_PEDAL,
	IPT_PEDAL2,
	IPT_PEDAL3,
	IPT_DIAL,
	IPT_DIAL_V,
	IPT_TRACKBALL_X,
	IPT_TRACKBALL_Y,
	IPT_MOUSE_X,
	IPT_MOUSE_Y,

	IPT_BUTTON1,
	IPT_BUTTON2,
	IPT_BUTTON3,
	IPT_BUTTON4,
	IPT_BUTTON5,
	IPT_BUTTON6,
	IPT_BUTTON7,
	IPT_BUTTON8,
	IPT_BUTTON9,
	IPT_BUTTON10,
	IPT_BUTTON_TOP_LEFT,
	IPT_BUTTON_TOP_CENTER,
	IPT_BUTTON_TOP_RIGHT,
	IPT_BUTTON_BOTTOM_LEFT,
	IPT_BUTTON_BOTTOM_CENTER,
	IPT_BUTTON_BOTTOM_RIGHT,
	IPT_JOYSTICKLEFT_BUTTON1,
	IPT_JOYSTICKLEFT_BUTTON2,
	IPT_JOYSTICKRIGHT_BUTTON1,
	IPT_JOYSTICKRIGHT_BUTTON2,

	IPT_START1,
	IPT_START2,
	IPT_START3,
	IPT_START4,
	IPT_START5,
	IPT_START6,
	IPT_START7,
	IPT_START8,

	IPT_COIN1,
	IPT_COIN2,
	IPT_COIN3,
	IPT_COIN4,
	IPT_COIN5,
	IPT_COIN6,
	IPT_COIN7,
	IPT_COIN8,
	IPT_BILL1,

	IPT_SERVICE1,
	IPT_SERVICE2,
	IPT_SERVICE3,
	IPT_SERVICE4,

	IPT_SERVICE,
	IPT_TILT,
	IPT_INTERLOCK,
	IPT_VOLUME_UP,
	IPT_VOLUME_DOWN,

	IPT_MAHJONG_A,
	IPT_MAHJONG_B,
	IPT_MAHJONG_C,
	IPT_MAHJONG_D,
	IPT_MAHJONG_E,
	IPT_MAHJONG_F,
	IPT_MAHJONG_G,
	IPT_MAHJONG_H,
	IPT_MAHJONG_I,
	IPT_MAHJONG_J,
	IPT_MAHJONG_K,
	IPT_MAHJONG_L,
	IPT_MAHJONG_M,
	IPT_MAHJONG_N,
	IPT_MAHJONG_KAN,
	IPT_MAHJONG_PON,
	IPT_MAHJONG_CHI,
	IPT_MAHJONG_REACH,
	IPT_MAHJONG_RON,
	IPT_MAHJONG_BET,
	IPT_MAHJONG_LAST_CHANCE,
	IPT_MAHJONG_SCORE,
	IPT_MAHJONG_DOUBLE_UP,
	IPT_MAHJONG_FLIP_FLOP,

	0
};

/**
 * Get a complete list of input ports and their state.
 */
void mame_ui_input_map(unsigned* pdigital_mac, struct mame_digital_map_entry* digital_map, unsigned digital_max)
{
	unsigned digital_mac;
	input_port_entry* i;
	input_port_default_entry* j;

	digital_mac = 0;

	/* get the default ports */
	j = get_input_port_list();
	assert(j != 0);

	while (j->type != IPT_END) {
		if (digital_mac < digital_max) {
			unsigned n;
			for (n = glue_port_seq_begin(j->type); n < glue_port_seq_end(j->type); ++n) {
				unsigned port = glue_port_convert(j->type, j->player, glue_port_seqtype(j->type, n), j->name);
				unsigned k;

				/* only a subset */
				for (k = 0; PORT_TYPE_REPORT_DEFAULT[k] != 0; ++k)
					if (PORT_TYPE_REPORT_DEFAULT[k] == MAME_PORT_TYPE_GET(port))
						break;

				if (PORT_TYPE_REPORT_DEFAULT[k]) {
					input_seq* seq = glue_portdef_seqeval_get(j, glue_port_seqtype(j->type, n));

					digital_map[digital_mac].port = port;
					digital_map[digital_mac].port_state = seq_pressed(seq);
					digital_map[digital_mac].name = 0;

					glue_seq_convert(seq->code, SEQ_MAX, digital_map[digital_mac].seq, MAME_INPUT_MAP_MAX);

					++digital_mac;
				}
			}
		}

		++j;
	}

	/* get the game ports */
	i = Machine->input_ports;
	assert(i != 0);

	while (i->type != IPT_END) {
		if (digital_mac < digital_max) {
			unsigned n;
			for (n = glue_port_seq_begin(i->type); n < glue_port_seq_end(i->type); ++n) {
				unsigned port = glue_port_convert(i->type, i->player, glue_port_seqtype(i->type, n), i->name);
				unsigned k;

				/* only a subset */
				for (k = 0; PORT_TYPE_REPORT_GAME[k] != 0; ++k)
					if (PORT_TYPE_REPORT_GAME[k] == MAME_PORT_TYPE_GET(port))
						break;

				if (PORT_TYPE_REPORT_GAME[k]) {
					input_seq* seq = glue_port_seqeval_get(i, glue_port_seqtype(i->type, n));

					digital_map[digital_mac].port = port;
					digital_map[digital_mac].port_state = seq_pressed(seq);
					digital_map[digital_mac].name = i->name != IP_NAME_DEFAULT ? i->name : 0;

					glue_seq_convert(seq->code, SEQ_MAX, digital_map[digital_mac].seq, MAME_INPUT_MAP_MAX);

					++digital_mac;
				}
			}
		}
		++i;
	}

	*pdigital_mac = digital_mac;
}

/**
 * Analog port types displayed as a single control with two axes.
 */
static struct {
	unsigned type_x;
	unsigned type_y;
	unsigned kind;
	const char* name;
} ANALOG_PAIR[] = {
	{ IPT_AD_STICK_X, IPT_AD_STICK_Y, MAME_ANALOG_STICK, "Stick" },
	{ IPT_AD_STICK2_X, IPT_AD_STICK2_Y, MAME_ANALOG_STICK, "Stick 2" },
	{ IPT_LIGHTGUN_X, IPT_LIGHTGUN_Y, MAME_ANALOG_GUN, "Lightgun" },
	{ IPT_TRACKBALL_X, IPT_TRACKBALL_Y, MAME_ANALOG_BALL, "Trackball" },
	{ IPT_MOUSE_X, IPT_MOUSE_Y, MAME_ANALOG_BALL, "Mouse" },
	{ 0, 0, 0, 0 }
};

#define ANALOG_STATE_MAX 64

/**
 * Minimum displacement of a self centering control to consider it in use.
 * It's about 6% of the range, enough to ignore the jitter of the analog joysticks.
 */
#define ANALOG_ACTIVE_LIMIT 4096

/**
 * Convert the movement of a relative control in steps.
 * A movement smaller than a step is still reported as one step to make it visible.
 */
static int glue_analog_step(int delta)
{
	int step = delta / 512;

	if (step == 0 && delta != 0)
		step = delta > 0 ? 1 : -1;

	return step;
}

/**
 * Set the axis state of an analog control.
 * \param e Entry to set.
 * \param s State of the MAME analog port.
 * \param axe_y If to set the Y axis in a control with two axes.
 */
static void glue_analog_axe(struct mame_analog_map_entry* e, const input_port_analog_state* s, adv_bool axe_y)
{
	int v;

	switch (s->port->type) {
	case IPT_PEDAL :
	case IPT_PEDAL2 :
	case IPT_PEDAL3 :
		/* pedals range only in the negative values, with the negative extreme as fully pressed */
		e->y = -s->value;
		return;
	case IPT_DIAL :
		e->x = s->value;
		return;
	case IPT_DIAL_V :
		/* show the movement, as the position has no limits, 8 steps move the slider at the extreme */
		v = s->delta * 16;
		break;
	case IPT_TRACKBALL_X :
	case IPT_TRACKBALL_Y :
	case IPT_MOUSE_X :
	case IPT_MOUSE_Y :
		v = glue_analog_step(s->delta);
		break;
	default :
		v = s->value;
		break;
	}

	if (axe_y)
		e->y = v;
	else
		e->x = v;
}

/**
 * Check if an analog control is in use.
 */
static adv_bool glue_analog_is_active(const input_port_analog_state* s)
{
	if (s->delta != 0)
		return 1;

	/* self centering controls are in use also when kept still out of the center */
	switch (s->port->type) {
	case IPT_AD_STICK_X :
	case IPT_AD_STICK_Y :
	case IPT_AD_STICK_Z :
	case IPT_AD_STICK2_X :
	case IPT_AD_STICK2_Y :
	case IPT_AD_STICK2_Z :
	case IPT_PEDAL :
	case IPT_PEDAL2 :
	case IPT_PEDAL3 :
		return s->value > ANALOG_ACTIVE_LIMIT || s->value < -ANALOG_ACTIVE_LIMIT;
	}

	return 0;
}

static const char* glue_analog_name(unsigned type)
{
	switch (type) {
	case IPT_PADDLE :
	case IPT_PADDLE_V :
		return "Paddle";
	case IPT_AD_STICK_X :
	case IPT_AD_STICK_Y :
		return "Stick";
	case IPT_AD_STICK_Z :
		return "Stick Z";
	case IPT_AD_STICK2_X :
	case IPT_AD_STICK2_Y :
		return "Stick 2";
	case IPT_AD_STICK2_Z :
		return "Stick 2 Z";
	case IPT_LIGHTGUN_X :
	case IPT_LIGHTGUN_Y :
		return "Lightgun";
	case IPT_PEDAL :
		return "Pedal";
	case IPT_PEDAL2 :
		return "Pedal 2";
	case IPT_PEDAL3 :
		return "Pedal 3";
	case IPT_DIAL :
	case IPT_DIAL_V :
		return "Dial";
	case IPT_TRACKBALL_X :
	case IPT_TRACKBALL_Y :
		return "Trackball";
	case IPT_MOUSE_X :
	case IPT_MOUSE_Y :
		return "Mouse";
	}

	return "Analog";
}

static unsigned glue_analog_kind(unsigned type)
{
	switch (type) {
	case IPT_PADDLE :
	case IPT_AD_STICK_X :
	case IPT_AD_STICK2_X :
	case IPT_LIGHTGUN_X :
		return MAME_ANALOG_SLIDER_X;
	case IPT_PEDAL :
	case IPT_PEDAL2 :
	case IPT_PEDAL3 :
		return MAME_ANALOG_PEDAL;
	case IPT_DIAL :
		return MAME_ANALOG_DIAL;
	case IPT_TRACKBALL_X :
	case IPT_TRACKBALL_Y :
	case IPT_MOUSE_X :
	case IPT_MOUSE_Y :
		return MAME_ANALOG_BALL;
	}

	return MAME_ANALOG_SLIDER_Y;
}

/**
 * Get the list of analog controls and their state.
 * The X and Y axes of the same player and type are merged in a single control.
 */
void mame_ui_analog_map(unsigned* panalog_mac, struct mame_analog_map_entry* analog_map, unsigned analog_max)
{
	input_port_analog_state state[ANALOG_STATE_MAX];
	adv_bool used[ANALOG_STATE_MAX];
	unsigned state_mac;
	unsigned analog_mac;
	unsigned i, j, k;

	state_mac = input_port_analog_state_get(state, ANALOG_STATE_MAX);

	for (i = 0; i < state_mac; ++i)
		used[i] = 0;

	analog_mac = 0;

	for (i = 0; i < state_mac && analog_mac < analog_max; ++i) {
		struct mame_analog_map_entry* e = &analog_map[analog_mac];
		const input_port_entry* port = state[i].port;
		unsigned type = port->type;
		const char* name;
		const char* game_name;

		if (used[i])
			continue;
		used[i] = 1;

		e->player = port->player + 1;
		e->x = 0;
		e->y = 0;
		e->active = glue_analog_is_active(&state[i]);

		/* search for the other axis of a two axes control */
		for (k = 0; ANALOG_PAIR[k].name; ++k)
			if (ANALOG_PAIR[k].type_x == type || ANALOG_PAIR[k].type_y == type)
				break;

		j = state_mac;
		if (ANALOG_PAIR[k].name) {
			unsigned other = ANALOG_PAIR[k].type_x == type ? ANALOG_PAIR[k].type_y : ANALOG_PAIR[k].type_x;
			for (j = i + 1; j < state_mac; ++j)
				if (!used[j] && state[j].port->type == other && state[j].port->player == port->player)
					break;
		}

		game_name = 0;
		if (j < state_mac) {
			/* the two axes have different names, and the control uses the common one */
			used[j] = 1;
			e->kind = ANALOG_PAIR[k].kind;
			name = ANALOG_PAIR[k].name;
			glue_analog_axe(e, &state[i], type == ANALOG_PAIR[k].type_y);
			glue_analog_axe(e, &state[j], type != ANALOG_PAIR[k].type_y);
			e->active = e->active || glue_analog_is_active(&state[j]);
		} else {
			e->kind = glue_analog_kind(type);
			name = glue_analog_name(type);
			if (port->name != IP_NAME_DEFAULT)
				game_name = port->name;
			glue_analog_axe(e, &state[i], e->kind == MAME_ANALOG_SLIDER_Y || type == IPT_TRACKBALL_Y || type == IPT_MOUSE_Y);
		}

		e->name = game_name ? game_name : name;
		if (game_name)
			snprintf(e->desc, sizeof(e->desc), "P%d %s (%s)", e->player, name, game_name);
		else
			snprintf(e->desc, sizeof(e->desc), "P%d %s", e->player, name);

		++analog_mac;
	}

	*panalog_mac = analog_mac;
}

void mame_name_adjust(char* dst, unsigned size, const char* s)
{
	unsigned i;
	adv_bool require_space = 0;

	dst[0] = 0;

	for (i = 0; i < s[i]; ++i) {
		if (isalnum(s[i])) {
			if (require_space)
				sncatc(dst, size, '_');
			require_space = 0;
			sncatc(dst, size, tolower(s[i]));
		} else {
			if (dst[0])
				require_space = 1;
		}
	}
}

#define A(name, NAME) \
	{ "p1_" name, MAME_PORT_PLAYER(IPT_ ## NAME, 1) }, \
	{ "p2_" name, MAME_PORT_PLAYER(IPT_ ## NAME, 2) }, \
	{ "p3_" name, MAME_PORT_PLAYER(IPT_ ## NAME, 3) }, \
	{ "p4_" name, MAME_PORT_PLAYER(IPT_ ## NAME, 4) },

static struct mame_analog ANALOG[] = {
	A("paddlex", PADDLE)
	A("paddley", PADDLE_V)
	A("stickx", AD_STICK_X)
	A("sticky", AD_STICK_Y)
	A("stickz", AD_STICK_Z)
	A("stick2x", AD_STICK2_X)
	A("stick2y", AD_STICK2_Y)
	A("stick2z", AD_STICK2_Z)
	A("lightgunx", LIGHTGUN_X)
	A("lightguny", LIGHTGUN_Y)
	A("pedalgas", PEDAL)
	A("pedalbrake", PEDAL2)
	A("pedalother", PEDAL3)
	A("dialx", DIAL)
	A("dialy", DIAL_V)
	A("trackballx", TRACKBALL_X)
	A("trackbally", TRACKBALL_Y)
	A("mousex", MOUSE_X)
	A("mousey", MOUSE_Y)
	{
		0, 0
	}
};

struct mame_analog* mame_analog_list(void)
{
	return ANALOG;
}

struct mame_analog* mame_analog_find(unsigned port)
{
	struct mame_analog* i;
	for (i = ANALOG; i->name; ++i)
		if (i->port == port)
			return i;
	return 0;
}

/***************************************************************************/
/* MAME callback interface */

unsigned char mame_ui_cpu_read(unsigned cpu, unsigned addr)
{
	unsigned char r = cpunum_read_byte(cpu, addr);
	return r;
}

unsigned mame_ui_frames_per_second(void)
{
	return Machine->drv->frames_per_second;
}

/**
 * Check if a MAME port is active.
 * A port is active if the associated key sequence is pressed.
 * The port values are only values get from the mame_port_list() function.
 */
int mame_ui_port_pressed(unsigned port)
{
	struct advance_safequit_context* safequit_context = &CONTEXT.safequit;
	input_port_default_entry* i;
	unsigned type;
	int seqtype;

	type = MAME_PORT_TYPE_GET(port);

	switch (type) {
	case IPT_MAME_PORT_SAFEQUIT :
		return advance_safequit_can_exit(safequit_context);
	case IPT_MAME_PORT_EVENT1 :
		return (advance_safequit_event_mask(safequit_context) & 0x4) != 0;
	case IPT_MAME_PORT_EVENT2 :
		return (advance_safequit_event_mask(safequit_context) & 0x8) != 0;
	case IPT_MAME_PORT_EVENT3 :
		return (advance_safequit_event_mask(safequit_context) & 0x10) != 0;
	case IPT_MAME_PORT_EVENT4 :
		return (advance_safequit_event_mask(safequit_context) & 0x20) != 0;
	case IPT_MAME_PORT_EVENT5 :
		return (advance_safequit_event_mask(safequit_context) & 0x40) != 0;
	case IPT_MAME_PORT_EVENT6 :
		return (advance_safequit_event_mask(safequit_context) & 0x80) != 0;
	case IPT_MAME_PORT_EVENT7 :
		return (advance_safequit_event_mask(safequit_context) & 0x100) != 0;
	case IPT_MAME_PORT_EVENT8 :
		return (advance_safequit_event_mask(safequit_context) & 0x200) != 0;
	case IPT_MAME_PORT_EVENT9 :
		return (advance_safequit_event_mask(safequit_context) & 0x400) != 0;
	case IPT_MAME_PORT_EVENT10 :
		return (advance_safequit_event_mask(safequit_context) & 0x800) != 0;
	case IPT_MAME_PORT_EVENT11 :
		return (advance_safequit_event_mask(safequit_context) & 0x1000) != 0;
	case IPT_MAME_PORT_EVENT12 :
		return (advance_safequit_event_mask(safequit_context) & 0x2000) != 0;
	case IPT_MAME_PORT_EVENT13 :
		return (advance_safequit_event_mask(safequit_context) & 0x4000) != 0;
	case IPT_MAME_PORT_EVENT14 :
		return (advance_safequit_event_mask(safequit_context) & 0x8000) != 0;
	}

	i = glue_port_convertback(port, &seqtype);

	if (!i)
		return 0;

	return seq_pressed(glue_portdef_seqeval_get(i, seqtype));
}

void mame_ui_area_set(unsigned x1, unsigned y1, unsigned x2, unsigned y2)
{
/* TODO MAME 0.105 changed this call. Check if the panning is affected. */
	ui_set_visible_area(x1, y1, x2, y2);
}

void mame_ui_refresh(void)
{
	schedule_full_refresh();
}

void mame_ui_gamma_factor_set(double gamma)
{
	palette_set_global_gamma(palette_get_global_gamma() * gamma);
}

void mame_ui_render_accurate_set(adv_bool accurate_flag)
{
	options.render_accurate = accurate_flag;
}

adv_bool mame_ui_render_supported(void)
{
	return options.render_supported != 0;
}

adv_bool mame_ui_render_accurate_get(void)
{
	return options.render_accurate != 0;
}

/**
 * If the emulated graphics hardware has an OpenGL renderer, also when it
 * isn't in use.
 */
adv_bool mame_ui_render_opengl_supported(void)
{
	return (Machine->drv->video_attributes & VIDEO_SUPPORTS_OPENGL) != 0;
}

void mame_ui_slowdown_set(adv_bool slowdown_flag)
{
	options.slowdown = slowdown_flag;
}

adv_bool mame_ui_slowdown_get(void)
{
	return options.slowdown != 0;
}

adv_bool mame_ui_slowdown_supported(void)
{
	return options.slowdown_supported != 0;
}

adv_bool mame_ui_inputlog_active(void)
{
	return options.record != 0 || options.playback != 0;
}

/***************************************************************************/
/* OSD */

/**
 * Deinitialize the system.
 */
void osd2_exit(void)
{
}

static adv_bool visible_area_equal(const rectangle* a, const rectangle* b)
{
	return a->min_x == b->min_x && a->max_x == b->max_x
		&& a->min_y == b->min_y && a->max_y == b->max_y;
}

/**
 * Load only the current game's learned area, before the display is created.
 */
static void visible_area_init(void)
{
	adv_conf* cfg = CONTEXT.cfg;
	const char* game = Machine->gamedrv->name;
	const char* value;
	rectangle area;
	long coordinate[4];
	unsigned i;

	GLUE.machine = *Machine->drv;
	GLUE.visible_area_original = Machine->drv->default_visible_area;
	GLUE.visible_area_last = GLUE.visible_area_original;
	if (Machine->drv->video_attributes & VIDEO_TYPE_VECTOR)
		return;
	if (conf_string_section_get(cfg, game, "display_area", &value) != 0)
		return;

	for (i = 0; i < 4; ++i) {
		char* end;
		errno = 0;
		coordinate[i] = strtol(value, &end, 10);
		if (end == value || errno != 0 || coordinate[i] < 0
			|| coordinate[i] >= ((i < 2) ? GLUE.machine.screen_width : GLUE.machine.screen_height))
			goto invalid;
		if (i < 3 && (*end == 0 || strspn(end, " \t\r\n\v\f") == 0))
			goto invalid;
		value = end;
	}
	value += strspn(value, " \t\r\n\v\f");
	if (*value || coordinate[0] > coordinate[1] || coordinate[2] > coordinate[3])
		goto invalid;
	area.min_x = coordinate[0];
	area.max_x = coordinate[1];
	area.min_y = coordinate[2];
	area.max_y = coordinate[3];

	if (visible_area_equal(&area, &GLUE.visible_area_original)) {
		conf_remove(cfg, game, "display_area");
		log_std(("emu:video: remove redundant %s/display_area\n", game));
		return;
	}

	/* Keep the source configuration intact: learning must compare against it,
	 * never against the override used for this session's initial display. */
	GLUE.machine.default_visible_area = area;
	Machine->drv = &GLUE.machine;
	GLUE.visible_area_last = area;
	log_std(("emu:video: load %s/display_area %d %d %d %d\n", game, area.min_x, area.max_x, area.min_y, area.max_y));
	return;

invalid:
	log_std(("WARNING:emu:video: invalid %s/display_area, using the source area\n", game));
}

/**
 * Remember actual game changes in native coordinates, before rotation.
 */
static void visible_area_update(const rectangle* area)
{
	adv_conf* cfg = CONTEXT.cfg;
	const char* game = Machine->gamedrv->name;
	char value[128];

	if (Machine->drv->video_attributes & VIDEO_TYPE_VECTOR)
		return;
	/* The first display notification repeats the initial area. It must not
	 * replace learned state before the game actually programs its timing. */
	if (visible_area_equal(area, &GLUE.visible_area_last))
		return;
	GLUE.visible_area_last = *area;
	if (visible_area_equal(area, &GLUE.visible_area_original)) {
		conf_remove(cfg, game, "display_area");
		log_std(("emu:video: remove %s/display_area (source area restored)\n", game));
	} else {
		snprintf(value, sizeof(value), "%d %d %d %d", area->min_x, area->max_x, area->min_y, area->max_y);
		conf_string_set(cfg, game, "display_area", value);
		log_std(("emu:video: learn %s/display_area %s\n", game, value));
	}
}

/**
 * Initialize the system.
 * \return
 * - == 0 On success.
 * - == -1 On error.
 */
int osd_init(void)
{
	visible_area_init();
	add_pause_callback(osd2_video_pause);
	add_pause_callback(osd2_sound_pause);
	add_exit_callback(osd2_exit);
#ifndef __MSDOS__
	dvg_open();
#endif

	return 0;
}

/**
 * Allocate executable memory.
 * Behave like malloc().
 */
void* osd_alloc_executable(size_t size)
{
	void* p = malloc(size);
#if HAVE_MPROTECT
	if (p) {
		int r;
		r = mprotect(p, size, PROT_READ | PROT_WRITE | PROT_EXEC);
		if (r != 0) {
			log_std(("ERROR:osd: mprotect(%p,%d,...) failed, %s\n", p, (unsigned)size, strerror(errno)));
		}
	}
#endif
	return p;
}

/**
 * Free executable memory.
 * Behave like free().
 */
void osd_free_executable(void* p)
{
	free(p);
}

/**
 * Ensure that a memory region is valid.
 * It can return alwasy 0 if this check is not possible.
 */
int osd_is_bad_read_ptr(const void* ptr, size_t size)
{
	return 0;
}

/**
 * Create the video.
 * \return
 * - ==0 On success.
 * - ==-1 On error.
 */
int osd_create_display(const osd_create_params* params, UINT32* rgb_components)
{
	unsigned width;
	unsigned height;
	unsigned aspect_x;
	unsigned aspect_y;

	log_std(("osd: osd_create_display(width:%d, height:%d, aspect_x:%d, aspect_y:%d, depth:%d, colors:%d, fps:%g, attributes:%d)\n", params->width, params->height, params->aspect_x, params->aspect_y, params->depth, params->colors, (double)params->fps, params->video_attributes));

	/* print any buffered message before setting the video mode */
	target_flush();

	width = params->width;
	height = params->height;
	aspect_x = params->aspect_x;
	aspect_y = params->aspect_y;

	GLUE.video_flag = 0; /* the video isn't initialized */

	GLUE.option.vector_flag = (params->video_attributes & VIDEO_TYPE_VECTOR) != 0;

	/* the OpenGL rendering is available only for some emulated graphics hardware */
	advance_gl_support((params->video_attributes & VIDEO_SUPPORTS_OPENGL) != 0 && !options.mame_debug);

	GLUE.option.aspect_x = aspect_x;
	GLUE.option.aspect_y = aspect_y;

	GLUE.option.bits_per_pixel = params->depth;
	GLUE.option.fps = params->fps;

	if (GLUE.option.bits_per_pixel == 8 || GLUE.option.bits_per_pixel == 16) {
		GLUE.option.color_def = color_def_make_palette_from_size(GLUE.option.bits_per_pixel / 8);
		GLUE.option.rgb_flag = 0;
	} else if (GLUE.option.bits_per_pixel == 15) {
		GLUE.option.color_def = color_def_make_rgb_from_sizelenpos(2, 5, 10, 5, 5, 5, 0);
		GLUE.option.rgb_flag = 1;
	} else if (GLUE.option.bits_per_pixel == 32) {
		GLUE.option.color_def = color_def_make_rgb_from_sizelenpos(4, 8, 16, 8, 8, 8, 0);
		GLUE.option.rgb_flag = 1;
	} else
		return -1;

	GLUE.option.area_size_x = width;
	GLUE.option.area_size_y = height;
	GLUE.option.used_pos_x = 0;
	GLUE.option.used_pos_y = 0;
	GLUE.option.used_size_x = width;
	GLUE.option.used_size_y = height;

	if (GLUE.option.rgb_flag)
		GLUE.option.colors = 0;
	else {
		GLUE.option.colors = params->colors;
	}
	GLUE.option.rgb_components = rgb_components;

	if (osd2_video_init(&GLUE.option) != 0)
		return -1;

	GLUE.video_flag = 1; /* the video is initialized */

	return 0;
}

/**
 * Destroy the video.
 */
void osd_close_display(void)
{
	log_std(("osd: osd_close_display()\n"));
#ifndef __MSDOS__
	dvg_close();
#endif

	if (GLUE.video_flag)
		osd2_video_done();
}

/**
 * Display a menu.
 */
int osd_menu(unsigned menu, int selected)
{
	unsigned input;
	int r;

	log_pedantic(("osd: osd_menu(%d)\n", selected));

	input = 0;

	/* one shot input */
	if (input_ui_pressed(IPT_UI_SELECT))
		input |= OSD_INPUT_SELECT;
	if (input_ui_pressed(IPT_UI_CANCEL))
		input |= OSD_INPUT_CANCEL;
	if (input_ui_pressed(IPT_UI_CONFIGURE))
		input |= OSD_INPUT_CONFIGURE;
	/* continous input */
	if (input_ui_pressed_repeat(IPT_UI_UP, 8))
		input |= OSD_INPUT_UP;
	if (input_ui_pressed_repeat(IPT_UI_DOWN, 8))
		input |= OSD_INPUT_DOWN;
	if (input_ui_pressed_repeat(IPT_UI_LEFT, 8))
		input |= OSD_INPUT_LEFT;
	if (input_ui_pressed_repeat(IPT_UI_RIGHT, 8))
		input |= OSD_INPUT_RIGHT;

	switch (menu) {
	case 0 :
		r = osd2_video_menu(selected, input);
		break;
	case 1 :
		r = osd2_audio_menu(selected, input);
		break;
	default :
		r = -1;
		break;
	}

	if (r < 0)
		return -1;
	else
		return r;
}

/**
 * Compute the sound samples required for the next frame.
 */
static unsigned glue_sound_sample(void)
{
	int samples;
	int limit;

	if (CONTEXT.video.config.measure_time) {
		double fps = CONTEXT.video.config.fps_fixed;

		if (!fps)
			fps = Machine->refresh_rate;

		GLUE.sound_last_count = Machine->sample_rate / (fps * GLUE.sound_speed) + 0.5;
		return GLUE.sound_last_count;
	}

	samples = GLUE.sound_step - GLUE.sound_latency;

	/* Correction for a generic sound buffer underflow. */
	/* Generally happen that the DMA buffer underflow reporting */
	/* a fill state instead of an empty one. */
	/* The value is a guessed estimation which should not */
	/* generated problems on the MAME core */
	limit = 16;

	if (samples < limit) {
		log_std(("WARNING:glue: too small sound samples %d adjusted to %d\n", samples, limit));
		samples = limit;
	}

	GLUE.sound_last_count = samples;

	return GLUE.sound_last_count;
}

/**
 * Update the video frame.
 * \note Called after osd_update_audio_stream().
 */
void osd_game_bitmap_wait(void)
{
	osd2_game_bitmap_wait();
}

void osd_update_video_and_audio(mame_display* display)
{
	struct osd_bitmap game;
	struct osd_bitmap debug;
	struct osd_bitmap* pgame;
	struct osd_bitmap* pdebug;
	unsigned input;
	const short* sample_buffer;
	unsigned sample_count;

	profiler_mark(PROFILER_BLIT);

	/* save the bitmap */
	GLUE.bitmap = display->game_bitmap;

	if (display->game_bitmap != 0) {
		pgame = &game;
		game.size_x = display->game_bitmap->width;
		game.size_y = display->game_bitmap->height;
		game.ptr = display->game_bitmap->base;
		game.bytes_per_scanline = display->game_bitmap->rowbytes;
		advance_gl_layer_take(&game);
	} else {
		pgame = 0;
		log_std(("ERROR:glue: null game bitmap\n"));
	}

	if (display->debug_bitmap != 0) {
		pdebug = &debug;
		debug.size_x = display->debug_bitmap->width;
		debug.size_y = display->debug_bitmap->height;
		debug.ptr = display->debug_bitmap->base;
		debug.bytes_per_scanline = display->debug_bitmap->rowbytes;
	} else {
		pdebug = 0;
	}

	if ((display->changed_flags & DEBUG_FOCUS_CHANGED) != 0) {
		osd2_debugger_focus(display->debug_focus);
	}

	/* update the palette */
	if (!CONTEXT.video.config.bench_emu_flag && (display->changed_flags & GAME_PALETTE_CHANGED) != 0) {
		osd2_palette(display->game_palette_dirty, display->game_palette, display->game_palette_entries);
	}

	/* update the area */
	if ((display->changed_flags & GAME_VISIBLE_AREA_CHANGED) != 0) {
		/*
		 * Remember the area selected by the game and not the one of the display,
		 * that with the artwork is the scaled area of the whole artwork, and it
		 * isn't a valid initial area for the driver.
		 */
		visible_area_update(&Machine->absolute_visible_area);
		osd2_area(display->game_visible_area.min_x, display->game_visible_area.min_y, display->game_visible_area.max_x, display->game_visible_area.max_y);
	}

	/* update the input */
	input = GLUE.input;

	/* update the sound */
	if (GLUE.sound_flag) {
		/* select the buffer to play */
		if (GLUE.sound_current_buffer) {
			/* if the buffer is available use it */

			sample_buffer = GLUE.sound_current_buffer;
			sample_count = GLUE.sound_current_count;

			GLUE.sound_current_buffer = 0;
			GLUE.sound_current_count = 0;
		} else {
			/* if no sound generated use the silence buffer */
			sample_count = CONTEXT.video.config.measure_time ? GLUE.sound_last_count : glue_sound_sample();
			if (sample_count > GLUE.sound_silence_count) {
				log_std(("ERROR:glue: silence underflow! %d %d\n", sample_count, GLUE.sound_silence_count));
				sample_count = GLUE.sound_silence_count;
			}

			sample_buffer = GLUE.sound_silence_buffer;
		}
	} else {
		/* no sound to play */
		sample_buffer = 0;
		sample_count = 0;
	}

	osd2_message();

	GLUE.sound_latency = osd2_frame(
		pgame,
		display->game_bitmap_shared,
		display->game_bitmap_async,
		pdebug,
		display->debug_palette,
		display->debug_palette_entries,
		display->led_state,
		input,
		sample_buffer,
		sample_count,
#ifdef MESS
		0
#else
		display->knocker_state
#endif
	);

	if (CONTEXT.input.state.input_forced_exit_flag) {
		mame_schedule_exit();
	}

	profiler_mark(PROFILER_END);
}

/**
 * Start the audio stream.
 * Also used to start the thread system.
 * \note Called after osd_create_display().
 * \return
 * - >0 The number of samples required for the next frame.
 * - ==0 Disable the sound generation.
 * - ==-1 On error.
 */
int osd_start_audio_stream(int stereo)
{
	unsigned rate = Machine->sample_rate;

	log_std(("osd: osd_start_audio_stream(sample_rate:%d, stereo_flag:%d)\n", rate, stereo));

	assert(GLUE.sound_flag == 0);

	if (osd2_sound_init(&rate, stereo) != 0) {
		log_std(("osd: osd_start_audio_stream return no sound. Disable MAME sound generation.\n"));

		if (osd2_thread_init(Machine->gamedrv->source_file) != 0) {
			return -1;
		}

		/* disable the MAME sound generation */
		Machine->sample_rate = 0;
		return 0;
	}

	if (osd2_thread_init(Machine->gamedrv->source_file) != 0) {
		return -1;
	}

	log_std(("osd: osd_start_audio_stream return %d rate\n", rate));

	/* adjust the MAME sample rate to the effective value */
	Machine->sample_rate = rate;

	GLUE.sound_flag = 1;

	/* compute the rate, any adjustement in the video speed will */
	/* not change the sound speed */
	if (GLUE.sound_fps == 0)
		GLUE.sound_fps = Machine->drv->frames_per_second;
	GLUE.sound_step = rate / (GLUE.sound_fps * GLUE.sound_speed);
	GLUE.sound_latency = 0;

	log_std(("glue: sound samples for frame %d\n", GLUE.sound_step));

	GLUE.sound_silence_count = 2 * GLUE.sound_step; /* double size for safety */
	if (stereo) {
		GLUE.sound_silence_buffer = (short*)malloc(4 * GLUE.sound_silence_count);
		memset(GLUE.sound_silence_buffer, 0, 4 * GLUE.sound_silence_count);
	} else {
		GLUE.sound_silence_buffer = (short*)malloc(2 * GLUE.sound_silence_count);
		memset(GLUE.sound_silence_buffer, 0, 2 * GLUE.sound_silence_count);
	}

	if (CONTEXT.video.config.measure_time)
		return glue_sound_sample();
	return GLUE.sound_step;
}

/**
 * Stop the audio stream.
 */
void osd_stop_audio_stream(void)
{
	log_std(("osd: osd_stop_audio_stream()\n"));

	osd2_thread_done();

	if (GLUE.sound_flag) {
		free(GLUE.sound_silence_buffer);
		osd2_sound_done();

		GLUE.sound_flag = 0;
	}
}

/**
 * Update the audio stream.
 * \return The number of samples required for the next frame.
 */
int osd_update_audio_stream(short* buffer)
{
	log_debug(("osd: osd_update_audio_stream()\n"));

	if (GLUE.sound_flag) {

		if (CONTEXT.record.config.debug_state != 0)
			debug_state.audio_crc = crc32(0, (const unsigned char*)buffer, GLUE.sound_last_count * 4);

		/* save the buffer pointer */
		GLUE.sound_current_buffer = buffer;
		GLUE.sound_current_count = GLUE.sound_last_count;

		/* return the next number of samples required */
		return glue_sound_sample();
	} else {
		return 0;
	}
}

/**
 * Time measure.
 */
cycles_t osd_cycles(void)
{
	return target_clock();
}

/**
 * Time base.
 */
cycles_t osd_cycles_per_second(void)
{
	return TARGET_CLOCKS_PER_SEC;
}

/**
 * Time measure for profiling.
 * It must return the maximum precise timer available.
 * The time base isn't required.
 */
cycles_t osd_profiling_ticks(void)
{
	return target_clock();
}

/**
 * Filter the main exit request.
 * \param result Result until now.
 */
int osd_input_exit_filter(int result)
{
	return advance_input_exit_filter(&CONTEXT.input, &CONTEXT.safequit, result);
}

/**
 * Filter the input port state.
 * \param result Result until now.
 * \param type Port type.
 * \param player Port player.
 * \param seqtype Port squence type. One of SEQ_TYPE_* defines.
 */
int osd_input_port_filter(int result, unsigned type, unsigned player, int seqtype)
{
	/* only the inputs of the remote control, to get always the same result */
	if (advance_remote_is_free())
		result = 0;

	if (!result) {
		unsigned port;

		port = glue_port_convert(type, player, seqtype, 0);

		result = hardware_is_input_simulated(SIMULATE_EVENT, port) || advance_remote_input(port);
	}

	return result;
}

static int on_exit_menu(int selected)
{
	ui_menu_item exit_menu[8];
	int sel;
	int total;

	struct advance_input_context* context = &CONTEXT.input;

	sel = selected;

	total = 0;

#ifdef MESS
	exit_menu[total].text = "Continue";
#else
	exit_menu[total].text = "Insert Coin";
#endif
	exit_menu[total].subtext = 0;
	exit_menu[total].flags = 0;
	++total;

	exit_menu[total].text = "Load";
	exit_menu[total].subtext = 0;
	exit_menu[total].flags = 0;
	++total;

	exit_menu[total].text = "Save";
	exit_menu[total].subtext = 0;
	exit_menu[total].flags = 0;
	++total;

	exit_menu[total].text = "Reset";
	exit_menu[total].subtext = 0;
	exit_menu[total].flags = 0;
	++total;

	exit_menu[total].text = "Exit";
	exit_menu[total].subtext = 0;
	exit_menu[total].flags = 0;
	++total;

	osd_ui_menu(exit_menu, total, sel);

	if (input_ui_pressed_repeat(IPT_UI_DOWN, 8)) {
		sel = (sel + 1) % total;
	}

	if (input_ui_pressed_repeat(IPT_UI_UP, 8)) {
		sel = (sel + total - 1) % total;
	}

	if (input_ui_pressed(IPT_UI_SELECT)) {
		int key0 = 0;
		switch (sel) {
		case 0 : key0 = KEYB_5; sel = -1; break;
		case 1 : sel = -2; break;
		case 2 : sel = -3; break;
		case 3 : sel = -4; break;
		case 4 : sel = -5; break;
		}
		if (key0 != 0) {
			sel = -1;
#ifndef MESS
			advance_input_simulate_key(context, key0, 0, 10);
#endif
		}
	}

	if (input_ui_pressed(IPT_UI_CANCEL)) {
		sel = -1;
	}

	if (sel < 0) {
		/* tell updatescreen() to clean after us */
		schedule_full_refresh();
	}

	return sel;
}

static int on_key_menu(int selected)
{
	ui_menu_item key_menu[16];
	int sel;
	int total;

	struct advance_input_context* context = &CONTEXT.input;

	sel = selected;

	total = 0;

	key_menu[total].text = "1";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "2";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "3";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "4";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "A";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "B";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "REDO";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "BACK";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	key_menu[total].text = "ENTER";
	key_menu[total].subtext = 0;
	key_menu[total].flags = 0;
	++total;

	osd_ui_menu(key_menu, total, sel);

	if (input_ui_pressed_repeat(IPT_UI_DOWN, 8)) {
		sel = (sel + 1) % total;
	}

	if (input_ui_pressed_repeat(IPT_UI_UP, 8)) {
		sel = (sel + total - 1) % total;
	}

	if (input_ui_pressed(IPT_UI_SELECT)) {
		int key0 = 0;
		int key1 = 0;
		switch (sel) {
		case 0 : key0 = KEYB_1; break;
		case 1 : key0 = KEYB_2; break;
		case 2 : key0 = KEYB_3; break;
		case 3 : key0 = KEYB_4; break;
		case 4 : key0 = KEYB_A; break;
		case 5 : key0 = KEYB_B; break;
		case 6 : key0 = KEYB_8; key1 = KEYB_ALT; break;
		case 7 : key0 = KEYB_9; key1 = KEYB_ALT; break;
		case 8 : key0 = KEYB_ENTER; break;
		}
		if (key0 != 0) {
			sel = -1;
			advance_input_simulate_key(context, key0, key1, 10);
		}
	}

	if (input_ui_pressed(IPT_UI_CANCEL) || input_ui_pressed(IPT_UI_KEYBOARD)) {
		sel = -1;
	}

	if (sel < 0) {
		/* tell updatescreen() to clean after us */
		schedule_full_refresh();
	}

	return sel;
}

/**
 * Handle the OSD user interface.
 * \return
 * - ==0 Normal condition.
 * - ==1 User asked to exit
 * - ==2 User asked to reset
 * - ==3 User asked to save
 * - ==4 User asked to load
 */
int osd_handle_user_interface(mame_bitmap* bitmap, int is_menu_active)
{
	unsigned input;

	/* save the bitmap */
	GLUE.bitmap = bitmap;

	if (!is_menu_active) {
		int res = osd_input_exit_filter(input_ui_pressed(IPT_UI_CANCEL));
		if (res > 1)
			return 1;
		if (res != 0) {
			mame_pause(1);

			res = 0;
			while (res >= 0) {
				res = on_exit_menu(res);
				update_video_and_audio();
			}

			mame_pause(0);

			switch (res) {
			case -2 : return 4;
			case -3 : return 3;
			case -4 : return 2;
			case -5 : return 1;
			}
		}
	}

	if (!is_menu_active) {
		int res = input_ui_pressed(IPT_UI_KEYBOARD);
		if (res > 1)
			return 1;
		if (res != 0) {
			mame_pause(1);

			res = 0;
			while (res >= 0) {
				res = on_key_menu(res);
				update_video_and_audio();
			}

			mame_pause(0);
		}
	}

	input = 0;

	/* one shot input */
	if (input_ui_pressed(IPT_UI_THROTTLE))
		input |= OSD_INPUT_THROTTLE;
	if (input_ui_pressed(IPT_UI_FRAMESKIP_DEC))
		input |= OSD_INPUT_FRAMESKIP_DEC;
	if (input_ui_pressed(IPT_UI_FRAMESKIP_INC))
		input |= OSD_INPUT_FRAMESKIP_INC;
	if (input_ui_pressed(IPT_UI_TOGGLE_DEBUG))
		input |= OSD_INPUT_TOGGLE_DEBUG;
	if (input_ui_pressed(IPT_UI_MODE_PRED))
		input |= OSD_INPUT_MODE_PRED;
	if (input_ui_pressed(IPT_UI_MODE_NEXT))
		input |= OSD_INPUT_MODE_NEXT;
	if (input_ui_pressed(IPT_UI_COCKTAIL))
		input |= OSD_INPUT_COCKTAIL;
	if (input_ui_pressed(IPT_UI_HELP))
		input |= OSD_INPUT_HELP;
	if (input_ui_pressed(IPT_UI_SHOW_FPS))
		input |= OSD_INPUT_SHOW_FPS;
	if (input_ui_pressed(IPT_UI_STARTUP_END))
		input |= OSD_INPUT_STARTUP_END;

	/* continous input, a direct MAME function doesn't exist */
	if (seq_pressed(input_port_default_seq(IPT_UI_TURBO, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_TURBO;
	if (seq_pressed(input_port_default_seq(IPT_UI_PAN_RIGHT, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_PAN_RIGHT;
	if (seq_pressed(input_port_default_seq(IPT_UI_PAN_LEFT, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_PAN_LEFT;
	if (seq_pressed(input_port_default_seq(IPT_UI_PAN_UP, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_PAN_UP;
	if (seq_pressed(input_port_default_seq(IPT_UI_PAN_DOWN, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_PAN_DOWN;
	if (seq_pressed(input_port_default_seq(IPT_COIN1, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_COIN1;
	if (seq_pressed(input_port_default_seq(IPT_COIN2, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_COIN2;
	if (seq_pressed(input_port_default_seq(IPT_COIN3, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_COIN3;
	if (seq_pressed(input_port_default_seq(IPT_COIN4, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_COIN4;
	if (seq_pressed(input_port_default_seq(IPT_START1, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_START1;
	if (seq_pressed(input_port_default_seq(IPT_START2, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_START2;
	if (seq_pressed(input_port_default_seq(IPT_START3, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_START3;
	if (seq_pressed(input_port_default_seq(IPT_START4, 0, SEQ_TYPE_STANDARD)))
		input |= OSD_INPUT_START4;

	GLUE.input = input;

	if (input_ui_pressed(IPT_UI_RECORD_START))
		osd_record_start();
	if (input_ui_pressed(IPT_UI_RECORD_STOP))
		osd_record_stop();

	return 0;
}

void osd_log_va(const char* text, va_list arg)
{
	log_va(text, arg);
}

/***************************************************************************/
/* Initialization */

#ifdef MESS
static void mess_init(adv_conf* context)
{
	const char** i;

	options.image_count = 0;

	/* use the old portable ui */
	options.disable_normal_ui = 0;

	i = DEVICES;
	while (*i) {
		char buffer[256];

		snprintf(buffer, sizeof(buffer), "dev_%s", *i);

		conf_string_register_multi(context, buffer);

		++i;
	}

	conf_string_register_default(context, "misc_ramsize", "auto");
	conf_bool_register_default(context, "misc_ui", 1);
}

static int mess_config_load(adv_conf* context, struct mame_option* option)
{
	const char** i;
	const char* s;

	i = DEVICES;
	while (*i) {
		adv_conf_iterator j;
		char buffer[256];

		snprintf(buffer, sizeof(buffer), "dev_%s", *i);

		conf_iterator_begin(&j, context, buffer);
		while (!conf_iterator_is_end(&j)) {
			const char* arg = conf_iterator_string_get(&j);
			int id;

			log_std(("glue: register device %s %s\n", *i, arg));

			id = device_typeid(*i);
			if (id < 0) {
				/* If we get to here, log the error - This is mostly due to a mismatch in the array */
				log_std(("ERROR:glue: unknown mess devices %s\n", *i));
				return -1;
			}

			/* add the user specified a device type */
			options.image_files[options.image_count].name = strdup(arg);
			options.image_files[options.image_count].device_tag = 0;
			options.image_files[options.image_count].device_type = id;
			options.image_files[options.image_count].device_index = -1;
			options.image_count++;

			conf_iterator_next(&j);
		}

		++i;
	}

	s = conf_string_get_default(context, "misc_ramsize");
	if (strcmp(s, "auto") == 0) {
		option->ram = 0;
	} else {
		char* e;
		option->ram = strtol(s, &e, 10);

		if (*e == 'k') {
			option->ram *= 1024;
			++e;
		} else if (*e == 'M') {
			option->ram *= 1024 * 1024;
			++e;
		} else if (*e == 'G') {
			option->ram *= 1024 * 1024 * 1024;
			++e;
		}

		if (option->ram == 0 || *e) {
			target_err("Invalid argument '%s' for option 'misc_ramsize'.\n", s);
			return -1;
		}
	}

	option->ui_flag = conf_bool_get_default(context, "misc_ui");

	return 0;
}

static void mess_done(void)
{
}
#endif

static adv_conf_enum_int OPTION_ARTWORK_MAGNIFY[] = {
	{ "auto", 0 },
	{ "1", 1 },
	{ "2", 2 },
	{ "3", 3 },
	{ "4", 4 }
};

adv_error mame_init(struct advance_context* context)
{
	unsigned i, j;

	/* clear the GLUE context */
	memset(&GLUE, 0, sizeof(GLUE));

	/* clear the MAME global struct */
	/* clear all, if some new options is added it should be safe to have them at 0 */
	memset(&options, 0, sizeof(options));

	/* setup the port list */
	j = 0;

	/* check that port masks don't overlap */
	assert((MAME_PORT_PLAYER_MASK ^ MAME_PORT_TYPE_MASK ^ MAME_PORT_INDEX_MASK) == (MAME_PORT_PLAYER_MASK | MAME_PORT_TYPE_MASK | MAME_PORT_INDEX_MASK));

	/* add the constant ports */
	for (i = 0; GLUE_PORT_STD[i].name; ++i) {
		if (j + 1 < GLUE_PORT_MAX) {
			GLUE_PORT[j] = GLUE_PORT_STD[i];
			++j;
		}
	}

#ifdef MESS
	/* add the keyboard names */
	for (i = 0; GLUE_KEYBOARD_STD[i].name; ++i) {
		if (j + 1 < GLUE_PORT_MAX) {
			GLUE_PORT[j].name = GLUE_KEYBOARD_STD[i].name;
			GLUE_PORT[j].desc = GLUE_KEYBOARD_STD[i].desc;
			GLUE_PORT[j].port = MAME_PORT_KEYBOARD(i);
			++j;
		}
	}
#endif

	/* add the keyboard names */
	for (i = 0; GLUE_OTHER_STD[i].name; ++i) {
		if (j + 1 < GLUE_PORT_MAX) {
			GLUE_PORT[j].name = GLUE_OTHER_STD[i].name;
			GLUE_PORT[j].desc = GLUE_OTHER_STD[i].desc;
			GLUE_PORT[j].port = MAME_PORT_OTHER(i);
			++j;
		}
	}

	if (j + 1 >= GLUE_PORT_MAX) {
		printf("Internal error, increase GLUE_PORT_MAX!\n");
		abort();
	}

	/* mark the end */
	GLUE_PORT[j].name = 0;
	GLUE_PORT[j].desc = 0;
	GLUE_PORT[j].port = 0;

	conf_string_register(context->cfg, "display_area");
	conf_string_register_default(context->cfg, "display_artwork_view", "auto");
	conf_bool_register_default(context->cfg, "display_artwork_backdrop", 1);
	conf_bool_register_default(context->cfg, "display_artwork_overlay", 1);
	conf_bool_register_default(context->cfg, "display_artwork_bezel", 0);
	conf_bool_register_default(context->cfg, "display_artwork_crop", 1);
	conf_int_register_enum_default(context->cfg, "display_artwork_magnify", conf_enum(OPTION_ARTWORK_MAGNIFY), 0);
	conf_bool_register_default(context->cfg, "sound_samples", 1);

	conf_bool_register_default(context->cfg, "display_antialias", 1);
	conf_bool_register_default(context->cfg, "display_translucency", 1);
	conf_float_register_limit_default(context->cfg, "display_beam", 1.0, 16.0, 1.0);
	conf_float_register_limit_default(context->cfg, "display_flicker", 0.0, 100.0, 0.0);
	conf_float_register_limit_default(context->cfg, "display_intensity", 0.5, 3.0, 1.5);

	conf_float_register_limit_default(context->cfg, "display_gamma", 0.5, 2.0, 1.0);
	conf_float_register_limit_default(context->cfg, "display_brightness", 0.1, 10.0, 1.0);

	conf_bool_register_default(context->cfg, "misc_cheat", 0);
	conf_string_register_default(context->cfg, "misc_languagefile", "english.lng");
	conf_string_register_default(context->cfg, "misc_cheatfile", "cheat.dat");

	conf_string_register_default(context->cfg, "misc_hiscorefile", "hiscore.dat");

	conf_string_register_default(context->cfg, "misc_bios", "default");

#ifdef MESS
	mess_init(context->cfg);
#endif

	return 0;
}

void mame_done(struct advance_context* context)
{
#ifdef MESS
	mess_done();
#endif
}

adv_error mame_config_load(adv_conf* cfg_context, struct mame_option* option)
{
	char* s;
	unsigned i, j;

	const char* artwork_view = conf_string_get_default(cfg_context, "display_artwork_view");
	if (strlen(artwork_view) >= sizeof(option->artwork_view_buffer)) {
		printf("artwork: view name is too long\n");
		return -1;
	}
	strcpy(option->artwork_view_buffer, artwork_view);

	option->artwork_backdrop_flag = conf_bool_get_default(cfg_context, "display_artwork_backdrop");
	option->artwork_overlay_flag = conf_bool_get_default(cfg_context, "display_artwork_overlay");
	option->artwork_bezel_flag = conf_bool_get_default(cfg_context, "display_artwork_bezel");
	option->artwork_crop_flag = conf_bool_get_default(cfg_context, "display_artwork_crop");
	option->artwork_scale = conf_int_get_default(cfg_context, "display_artwork_magnify");
	option->samples_flag = conf_bool_get_default(cfg_context, "sound_samples");

	option->antialias = conf_bool_get_default(cfg_context, "display_antialias");
	option->translucency = conf_bool_get_default(cfg_context, "display_translucency");
	option->beam = (int)(0x00010000 * conf_float_get_default(cfg_context, "display_beam"));
	if (option->beam < 0x00010000)
		option->beam = 0x00010000;
	if (option->beam > 0x00100000)
		option->beam = 0x00100000;
	option->vector_intensity = conf_float_get_default(cfg_context, "display_intensity");
	option->vector_flicker = (int)(2.55 * conf_float_get_default(cfg_context, "display_flicker"));
	if (option->vector_flicker < 0)
		options.vector_flicker = 0;
	if (option->vector_flicker > 255)
		options.vector_flicker = 255;

	option->gamma = conf_float_get_default(cfg_context, "display_gamma");
	option->brightness = conf_float_get_default(cfg_context, "display_brightness");

	option->cheat_flag = conf_bool_get_default(cfg_context, "misc_cheat");

	sncpy(option->language_file_buffer, sizeof(option->language_file_buffer), conf_string_get_default(cfg_context, "misc_languagefile"));

	sncpy(option->cheat_file_buffer, sizeof(option->cheat_file_buffer), conf_string_get_default(cfg_context, "misc_cheatfile"));

	sncpy(option->savegame_file_buffer, sizeof(option->savegame_file_buffer), "");

	sncpy(option->bios_buffer, sizeof(option->bios_buffer), conf_string_get_default(cfg_context, "misc_bios"));

	/* convert the dir separator char to ';'. */
	/* the cheat system use always this char in all the operating system */
	for (s = option->cheat_file_buffer; *s; ++s)
		if (*s == file_dir_separator())
			*s = ';';

	sncpy(option->hiscore_file_buffer, sizeof(option->hiscore_file_buffer), conf_string_get_default(cfg_context, "misc_hiscorefile"));

#ifdef MESS
	if (mess_config_load(cfg_context, option) != 0) {
		target_err("Error loading the device configuration options.\n");
		return -1;
	}

#if 0 /* TEST: Print the list of digital controls */
	log_std(("glue: MAME/MESS digital port list\n"));
	j = 0;
	log_std(("\t\t"));
	for (i = 0; GLUE_PORT_STD[i].name; ++i) {
		j += strlen(GLUE_PORT_STD[i].name) + 2;
		log_std(("%s,", GLUE_PORT_STD[i].name));
		if (j > 54) {
			j = 0;
			log_std(("\n\t\t"));
		} else {
			log_std((" "));
		}
	}
	for (i = 0; GLUE_KEYBOARD_STD[i].name; ++i) {
		j += strlen(GLUE_KEYBOARD_STD[i].name) + 2;
		log_std(("%s,", GLUE_KEYBOARD_STD[i].name));
		if (j > 54) {
			j = 0;
			log_std(("\n\t\t"));
		} else {
			log_std((" "));
		}
	}
	for (i = 0; GLUE_OTHER_STD[i].name; ++i) {
		j += strlen(GLUE_OTHER_STD[i].name) + 2;
		log_std(("%s,", GLUE_OTHER_STD[i].name));
		if (j > 54) {
			j = 0;
			log_std(("\n\t\t"));
		} else {
			log_std((" "));
		}
	}
	log_std(("\n"));
#endif
#endif

	return 0;
}

