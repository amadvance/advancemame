/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2026 Andrea Mazzoleni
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
#include "glueint.h"

#include "advance.h"

#include "../../mame/ui_text.h"

#if !defined(__MSDOS__) && !defined(__WIN32__)
#define USE_REMOTE 1
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#endif

/***************************************************************************/
/* State */

#define REMOTE_STOP 0 /**< The emulation waits for a command. */
#define REMOTE_RUN 1 /**< Running a fixed number of frames. */
#define REMOTE_SAVELOAD 2 /**< Waiting the completion of a save or load. */
#define REMOTE_PLAY 3 /**< Running at normal speed with the real inputs. */

#define REMOTE_INPUT_MAX 32 /**< Max number of inputs active at the same time. */
#define REMOTE_LINE_MAX 65536 /**< Max length of a command. */
#define REMOTE_READ_LINE 16 /**< Number of bytes in each line of a memory dump. */

/**
 * Simulated input.
 */
struct remote_input {
	unsigned port; /**< Port in the unique format. */
	adv_bool analog_flag; /**< If it's the position of an analog control, and not a digital input. */
	int value; /**< Value of the analog control. */
	unsigned frames; /**< Remaining frames, 0 until released. */
};

/**
 * What is not in a save state, but is needed to repeat exactly the same frames.
 */
struct remote_state {
	struct remote_state* next;
	char name[64];
	input_port_sample* sample; /**< Inputs already read by the core for the next frame. */
	struct remote_input input_map[REMOTE_INPUT_MAX];
	unsigned input_mac;
	unsigned frame_counter; /**< Frames from the start, used for the startup time. */
};

/**
 * Copy of the image of the last frame.
 */
struct remote_image {
	adv_bool valid_flag;
	unsigned char* ptr;
	size_t ptr_size;
	unsigned size_x;
	unsigned size_y;
	unsigned bytes_per_pixel;
	unsigned bytes_per_scanline;
	adv_color_def color_def;
	adv_color_rgb* palette_map; /**< Palette, 0 if the image is RGB. */
	unsigned palette_max;
	unsigned orientation;
};

static struct {
	char path[FILE_MAXPATH]; /**< Path of the socket, empty if disabled. */
	adv_bool active_flag; /**< If the remote control is enabled. */
	int mode; /**< One of REMOTE_*. */
	int listen_handle;
	int client_handle; /**< Connected client, -1 if none. */
	unsigned run_counter; /**< Frames still to run. */
	int frame_last; /**< Last emulated frame seen. */
	adv_bool popup_clear_flag; /**< Remove the message of the core about the save and load. */
	adv_bool capture_flag; /**< If the frame in progress must be copied in the image. */
	adv_bool hidden_flag; /**< If the frame in progress must not be displayed. */
	unsigned snap_counter; /**< Number of the last snapshot. */
	struct remote_input input_map[REMOTE_INPUT_MAX];
	unsigned input_mac;
	struct remote_state* state_list; /**< States saved by this process. */
	char state_name[64]; /**< State in progress of saving or loading. */
	adv_bool state_load_flag; /**< If the state is loading, and not saving. */
	struct remote_image image;
	char line[REMOTE_LINE_MAX]; /**< Data received from the client. */
	unsigned line_size; /**< Size of the data received. */
	unsigned line_used; /**< Size of the data already processed. */
} STATE;

/**
 * Check if the remote control is enabled.
 */
adv_bool advance_remote_is_active(void)
{
	return STATE.active_flag;
}

/**
 * Check if the emulation has to run without throttle and without the real inputs.
 */
adv_bool advance_remote_is_free(void)
{
	return STATE.active_flag && STATE.mode != REMOTE_PLAY;
}

/***************************************************************************/
/* Input */

static struct remote_input* remote_input_find(unsigned port, adv_bool analog_flag)
{
	unsigned i;

	for (i = 0; i < STATE.input_mac; ++i)
		if (STATE.input_map[i].port == port && STATE.input_map[i].analog_flag == analog_flag)
			return &STATE.input_map[i];

	return 0;
}

/**
 * Check if a digital input is pressed by the remote control.
 * \param port Port in the unique format.
 */
adv_bool advance_remote_input(unsigned port)
{
	return remote_input_find(port, 0) != 0;
}

/**
 * Get the sensitivity and the position of an analog control of the game.
 */
static adv_bool remote_analog_state(unsigned type, unsigned player, int* sensitivity, int* position)
{
	input_port_analog_state map[64];
	int mac = input_port_analog_state_get(map, sizeof(map) / sizeof(map[0]));
	int i;

	for (i = 0; i < mac; ++i) {
		if (map[i].port->type == type && map[i].port->player == player) {
			*sensitivity = map[i].port->analog.sensitivity;
			*position = map[i].value;
			return *sensitivity != 0;
		}
	}

	return 0;
}

/**
 * Get the value of an analog control set by the remote control.
 * It replaces the value of the real devices.
 */
int advance_remote_analog(unsigned type, unsigned player, int* analog_type)
{
	struct remote_input* input = remote_input_find(MAME_PORT_PLAYER(type, player + 1), 1);
	int sensitivity;
	int position;

	switch (type) {
	case IPT_LIGHTGUN_X :
	case IPT_LIGHTGUN_Y :
		/* the core accepts only movements for the lightguns, so move from the current position to the wanted one */
		if (input && remote_analog_state(type, player, &sensitivity, &position)) {
			*analog_type = ANALOG_TYPE_RELATIVE;
			return (long long)(input->value - position) * 100 / sensitivity;
		}
		break;
	case IPT_DIAL :
	case IPT_DIAL_V :
	case IPT_TRACKBALL_X :
	case IPT_TRACKBALL_Y :
	case IPT_MOUSE_X :
	case IPT_MOUSE_Y :
		/* the core uses 512 units for each step, before applying the sensitivity */
		if (input && remote_analog_state(type, player, &sensitivity, &position)) {
			*analog_type = ANALOG_TYPE_RELATIVE;
			return (long long)input->value * 512 * 100 / sensitivity;
		}
		break;
	default :
		/* always report a position, to center the control when it's released */
		*analog_type = ANALOG_TYPE_ABSOLUTE;
		return input ? input->value : 0;
	}

	*analog_type = ANALOG_TYPE_NONE;
	return 0;
}

#ifdef USE_REMOTE

/**
 * Count a frame for the inputs with a limited duration.
 */
static void remote_input_frame(void)
{
	unsigned i = 0;

	while (i < STATE.input_mac) {
		struct remote_input* input = &STATE.input_map[i];

		if (input->frames != 0 && --input->frames == 0)
			*input = STATE.input_map[--STATE.input_mac];
		else
			++i;
	}
}

/***************************************************************************/
/* Output */

static void remote_client_close(void)
{
	if (STATE.client_handle != -1)
		close(STATE.client_handle);
	STATE.client_handle = -1;
	STATE.line_size = 0;
	STATE.line_used = 0;
}

static void remote_write(const char* data, size_t size)
{
	while (size != 0 && STATE.client_handle != -1) {
		ssize_t r = send(STATE.client_handle, data, size, MSG_NOSIGNAL);
		if (r < 0) {
			if (errno == EINTR)
				continue;
			/* the client can leave before the answer, the emulation only waits for the next one */
			remote_client_close();
			return;
		}
		data += r;
		size -= r;
	}
}

static void remote_print(const char* format, ...) __attribute__((format(printf, 1, 2)));

static void remote_print(const char* format, ...)
{
	char buffer[FILE_MAXPATH + 256];
	va_list arg;

	va_start(arg, format);
	vsnprintf(buffer, sizeof(buffer), format, arg);
	va_end(arg);

	remote_write(buffer, strlen(buffer));
}

/**
 * Complete a command with success.
 * \param extra Other information for the client, or an empty string.
 */
static void remote_ok(const char* extra)
{
	remote_print("ok frame=%d%s%s\n", cpu_getcurrentframe(), *extra ? " " : "", extra);
}

static void remote_error(const char* format, ...) __attribute__((format(printf, 1, 2)));

static void remote_error(const char* format, ...)
{
	char buffer[FILE_MAXPATH + 128];
	va_list arg;

	va_start(arg, format);
	vsnprintf(buffer, sizeof(buffer), format, arg);
	va_end(arg);

	remote_print("error %s\n", buffer);
}

/***************************************************************************/
/* Commands */

/**
 * Extract the next word from the arguments.
 * \return The word, empty if there are no more arguments.
 */
static char* remote_word(char** arg)
{
	char* begin = *arg + strspn(*arg, " \t");
	char* end = begin + strcspn(begin, " \t");

	if (*end)
		*end++ = 0;
	*arg = end + strspn(end, " \t");

	return begin;
}

static adv_bool remote_number(const char* s, unsigned* value)
{
	char* end;
	unsigned long v;

	if (!isdigit((unsigned char)*s))
		return 0;
	errno = 0;
	v = strtoul(s, &end, 10);
	if (errno != 0 || *end || v > 0x7fffffff)
		return 0;

	*value = v;
	return 1;
}

/**
 * Parse an optional number of frames.
 */
static adv_bool remote_frames(const char* s, unsigned* frames)
{
	*frames = 0;
	if (*s && (!remote_number(s, frames) || *frames == 0)) {
		remote_error("invalid number of frames '%s'", s);
		return 0;
	}
	return 1;
}

/**
 * Check if the game has the specified input.
 */
static adv_bool remote_port_is_used(unsigned port)
{
	const input_port_entry* i;

	for (i = Machine->input_ports; i->type != IPT_END; ++i) {
		unsigned n;
		for (n = glue_port_seq_begin(i->type); n < glue_port_seq_end(i->type); ++n)
			if (input_port_active(i) && glue_port_convert(i->type, i->player, glue_port_seqtype(i->type, n), i->name) == port)
				return 1;
	}

	return 0;
}

static void remote_input_set(unsigned port, adv_bool analog_flag, int value, unsigned frames)
{
	struct remote_input* input = remote_input_find(port, analog_flag);

	if (!input) {
		if (STATE.input_mac == REMOTE_INPUT_MAX) {
			remote_error("too many active inputs");
			return;
		}
		input = &STATE.input_map[STATE.input_mac++];
	}

	input->port = port;
	input->analog_flag = analog_flag;
	input->value = value;
	input->frames = frames;

	remote_ok("");
}

static const struct mame_port* remote_port_parse(const char* name)
{
	const struct mame_port* i;

	for (i = mame_port_list(); i->name; ++i) {
		if (strcmp(i->name, name) == 0) {
			if (!mame_port_is_ui(i->port) && !remote_port_is_used(i->port)) {
				remote_error("the game doesn't have the input '%s', see the command 'inputs'", name);
				return 0;
			}
			return i;
		}
	}

	remote_error("unknown input '%s', see the command 'inputs'", name);
	return 0;
}

static const struct mame_analog* remote_analog_parse(const char* name)
{
	const struct mame_analog* i;

	for (i = mame_analog_list(); i->name; ++i) {
		if (strcmp(i->name, name) == 0) {
			if (!remote_port_is_used(i->port)) {
				remote_error("the game doesn't have the analog control '%s', see the command 'inputs'", name);
				return 0;
			}
			return i;
		}
	}

	remote_error("unknown analog control '%s', see the command 'inputs'", name);
	return 0;
}

static void remote_press(char* arg, adv_bool hold_flag)
{
	const struct mame_port* port = remote_port_parse(remote_word(&arg));
	unsigned frames;

	if (!port)
		return;

	if (!remote_frames(arg, &frames))
		return;
	if (hold_flag != (frames == 0)) {
		remote_error(hold_flag ? "unexpected number of frames" : "missing number of frames");
		return;
	}

	remote_input_set(port->port, 0, 0, frames);
}

static void remote_release(char* arg)
{
	char* name = remote_word(&arg);
	const struct mame_port* port;
	const struct mame_analog* analog;
	unsigned i = 0;

	if (!*name) {
		STATE.input_mac = 0;
		remote_ok("");
		return;
	}

	for (port = mame_port_list(); port->name; ++port)
		if (strcmp(port->name, name) == 0)
			break;
	for (analog = mame_analog_list(); analog->name; ++analog)
		if (strcmp(analog->name, name) == 0)
			break;

	while (i < STATE.input_mac) {
		struct remote_input* input = &STATE.input_map[i];
		if (input->port == (input->analog_flag ? analog->port : port->port)
			&& (input->analog_flag ? analog->name : port->name) != 0) {
			*input = STATE.input_map[--STATE.input_mac];
			remote_ok("");
			return;
		}
		++i;
	}

	remote_error("the input '%s' is not active", name);
}

static adv_bool remote_analog_is_relative(unsigned type)
{
	return type == IPT_DIAL || type == IPT_DIAL_V
		|| type == IPT_TRACKBALL_X || type == IPT_TRACKBALL_Y
		|| type == IPT_MOUSE_X || type == IPT_MOUSE_Y;
}

static adv_bool remote_analog_is_pedal(unsigned type)
{
	return type == IPT_PEDAL || type == IPT_PEDAL2 || type == IPT_PEDAL3;
}

static void remote_analog(char* arg)
{
	const struct mame_analog* analog = remote_analog_parse(remote_word(&arg));
	const char* text;
	unsigned type;
	unsigned frames;
	double value;
	double limit;
	char* end;

	if (!analog)
		return;

	text = remote_word(&arg);
	value = strtod(text, &end);
	type = MAME_PORT_TYPE_GET(analog->port);
	limit = remote_analog_is_relative(type) ? 1000 : 100;
	if (!*text || *end || !(value >= (remote_analog_is_pedal(type) ? 0 : -limit) && value <= limit)) {
		remote_error("invalid value '%s'", text);
		return;
	}

	if (!remote_frames(arg, &frames))
		return;

	/* the core uses the negative range for the pedals */
	if (remote_analog_is_pedal(type))
		value = -value;
	if (!remote_analog_is_relative(type))
		value = value * 65536 / 100;

	remote_input_set(analog->port, 1, value, frames);
}

static void remote_inputs(void)
{
	const input_port_entry* i;

	for (i = Machine->input_ports; i->type != IPT_END; ++i) {
		unsigned n;

		if (!input_port_active(i) || !input_port_condition(i))
			continue;

		for (n = glue_port_seq_begin(i->type); n < glue_port_seq_end(i->type); ++n) {
			unsigned port = glue_port_convert(i->type, i->player, glue_port_seqtype(i->type, n), i->name);
			const struct mame_port* p = mame_port_find(port);
			if (port != 0 && p)
				remote_print("%s: %s\n", p->name, i->name != IP_NAME_DEFAULT ? i->name : p->desc);
		}

		if (port_type_is_analog(i->type)) {
			const struct mame_analog* a = mame_analog_find(MAME_PORT_PLAYER(i->type, i->player + 1));
			if (a)
				remote_print("%s: analog, %s\n", a->name,
					remote_analog_is_relative(i->type) ? "steps for each frame"
					: remote_analog_is_pedal(i->type) ? "position from 0 to 100" : "position from -100 to 100");
		}
	}

	remote_ok("");
}

/**
 * List the DIP switches, or change one.
 */
static void remote_dip(char* arg)
{
	char* value = strchr(arg, '=');
	input_port_entry* i;

	if (value)
		*value++ = 0;

	for (i = Machine->input_ports; i->type != IPT_END; ++i) {
		const input_port_entry* j;
		unsigned setting = i->type == IPT_DIPSWITCH_NAME ? IPT_DIPSWITCH_SETTING : IPT_CONFIG_SETTING;

		if ((i->type != IPT_DIPSWITCH_NAME && i->type != IPT_CONFIG_NAME)
			|| !input_port_active(i) || !input_port_condition(i))
			continue;

		if (*arg && strcasecmp(arg, input_port_name(i)) != 0)
			continue;

		if (value) {
			for (j = i + 1; j->type == setting; ++j) {
				if (input_port_condition(j) && strcasecmp(value, input_port_name(j)) == 0) {
					i->default_value = j->default_value;
					remote_ok("");
					return;
				}
			}
			remote_error("unknown setting '%s' for '%s'", value, arg);
			return;
		}

		remote_print("%s:", input_port_name(i));
		for (j = i + 1; j->type == setting; ++j)
			if (input_port_condition(j))
				remote_print(" %s%s%s", j == i + 1 ? "" : "| ", input_port_name(j), j->default_value == i->default_value ? " (*)" : "");
		remote_print("\n");

		if (*arg) {
			remote_ok("");
			return;
		}
	}

	if (*arg)
		remote_error("unknown DIP switch '%s'", arg);
	else
		remote_ok("");
}

/**
 * Parse an address in the same format of -debug_watch.
 */
static adv_bool remote_address(const char* s, unsigned* cpu, unsigned* address, unsigned* length)
{
	int pos = 0;

	if (length) {
		int value = 0;
		if (sscanf(s, "%u:%x:%i%n", cpu, address, &value, &pos) < 3 || s[pos] || value <= 0) {
			remote_error("invalid address '%s', expected cpu:hex_address:length", s);
			return 0;
		}
		*length = value;
	} else if (sscanf(s, "%u:%x%n", cpu, address, &pos) < 2 || s[pos]) {
		remote_error("invalid address '%s', expected cpu:hex_address", s);
		return 0;
	}

	if (*cpu >= cpu_gettotalcpu()) {
		remote_error("the game has %d CPUs", cpu_gettotalcpu());
		return 0;
	}

	return 1;
}

static void remote_read(char* arg)
{
	char line[REMOTE_READ_LINE * 3 + 32];
	unsigned cpu, address, length;
	unsigned width;

	if (!remote_address(arg, &cpu, &address, &length))
		return;

	width = (cpunum_addrbus_width(cpu, ADDRESS_SPACE_PROGRAM) + 3) / 4;
	while (length != 0) {
		unsigned count = length < REMOTE_READ_LINE ? length : REMOTE_READ_LINE;
		unsigned pos = snprintf(line, sizeof(line), "%0*x:", width, address);
		unsigned i;

		for (i = 0; i < count; ++i)
			pos += snprintf(line + pos, sizeof(line) - pos, " %02x", cpunum_read_byte(cpu, address + i));
		line[pos++] = '\n';
		remote_write(line, pos);

		address += count;
		length -= count;
	}

	remote_ok("");
}

static void remote_write_memory(char* arg)
{
	static unsigned char data[REMOTE_LINE_MAX / 2];
	unsigned cpu, address;
	unsigned count = 0;
	unsigned i;

	if (!remote_address(remote_word(&arg), &cpu, &address, 0))
		return;

	/* check all the values before writing */
	while (*arg) {
		const char* s = remote_word(&arg);
		char* end;
		unsigned long value = strtoul(s, &end, 16);
		if (!isxdigit((unsigned char)*s) || *end || value > 0xff) {
			remote_error("invalid byte '%s'", s);
			return;
		}
		data[count++] = value;
	}
	if (count == 0) {
		remote_error("missing bytes to write");
		return;
	}

	for (i = 0; i < count; ++i)
		cpunum_write_byte(cpu, address + i, data[i]);

	remote_ok("");
}

static void remote_regs(char* arg)
{
	unsigned begin = 0;
	unsigned end = cpu_gettotalcpu();
	unsigned cpu;

	if (*arg) {
		if (!remote_number(arg, &begin) || begin >= end) {
			remote_error("invalid CPU '%s', the game has %u CPUs", arg, end);
			return;
		}
		end = begin + 1;
	}

	for (cpu = begin; cpu < end; ++cpu) {
		const INT8* layout = cpunum_register_layout(cpu);
		offs_t pc = cpunum_get_reg(cpu, REG_PC);
		unsigned i;
#ifdef MAME_DEBUG
		char dasm[128];
#endif

		remote_print("cpu%u: %s, pc %x%s\n", cpu, cpunum_name(cpu), pc,
			cpunum_is_suspended(cpu, SUSPEND_ANY_REASON) ? ", suspended" : "");
#ifdef MAME_DEBUG
		cpunum_dasm(cpu, dasm, pc);
		remote_print("    %s\n", dasm);
#endif
		remote_print("   ");
		for (i = 0; layout ? layout[i] != 0 : i < MAX_REGS; ++i) {
			const char* reg;
			/* the end of a line in the debugger */
			if (layout && layout[i] == -1)
				continue;
			reg = cpunum_reg_string(cpu, layout ? layout[i] : i);
			if (reg && *reg)
				remote_print(" %s", *reg == '~' ? reg + 1 : reg);
		}
		remote_print("\n");
	}

	remote_ok("");
}

static void remote_saveload(const char* name, adv_bool load_flag)
{
	char path[256];

	if (!*name || strlen(name) >= sizeof(STATE.state_name) || strpbrk(name, "/.") != 0) {
		remote_error("invalid state name '%s'", name);
		return;
	}

	snprintf(path, sizeof(path), "%s-%s", mame_game_name(CONTEXT.game), name);

	sncpy(STATE.state_name, sizeof(STATE.state_name), name);
	STATE.state_load_flag = load_flag;

	if (load_flag) {
		/* the image is of a frame that in the loaded state never happened */
		STATE.image.valid_flag = 0;
		mame_schedule_load(path);
	} else {
		mame_schedule_save(path);
	}

	STATE.popup_clear_flag = 1;
	STATE.mode = REMOTE_SAVELOAD;
}

static void remote_snap(const char* arg)
{
	const struct remote_image* image = &STATE.image;
	char path[FILE_MAXPATH];
	char extra[FILE_MAXPATH + 16];
	adv_fz* f;
	adv_error r;

	if (!image->valid_flag) {
		remote_error("no image available, use the command 'run' before");
		return;
	}

	if (*arg)
		sncpy(path, sizeof(path), arg);
	else
		snprintf(path, sizeof(path), "%s/%s_remote_%05u.png", CONTEXT.record.config.dir_buffer, mame_game_name(CONTEXT.game), ++STATE.snap_counter);

	f = fzopen(path, "wb");
	if (!f) {
		remote_error("unable to create '%s': %s", path, strerror(errno));
		return;
	}
	r = advance_record_png_write(f, image->ptr, image->size_x, image->size_y, image->bytes_per_pixel, image->bytes_per_scanline, image->color_def, image->palette_map, image->palette_max, image->orientation);
	if (fzclose(f) != 0)
		r = -1;
	if (r != 0) {
		remove(path);
		remote_error("unable to write '%s'", path);
		return;
	}

	snprintf(extra, sizeof(extra), "file=%s", path);
	remote_ok(extra);
}

/**
 * Start the recording of the video and of the sound, in two files with the same name.
 * \param arg Path of the files without the extension.
 */
static void remote_record_start(const char* arg)
{
	struct advance_record_context* context = &CONTEXT.record;
	char path[FILE_MAXPATH];
	char path_mng[FILE_MAXPATH + 8];
	char path_wav[FILE_MAXPATH + 8];

	if (context->state.video_active_flag || context->state.sound.active_flag) {
		remote_error("a recording is already active, use the command 'record_stop' before");
		return;
	}

	if (*arg)
		sncpy(path, sizeof(path), arg);
	else
		snprintf(path, sizeof(path), "%s/%s_remote_%05u", context->config.dir_buffer, mame_game_name(CONTEXT.game), ++STATE.snap_counter);
	snprintf(path_mng, sizeof(path_mng), "%s.mng", path);
	snprintf(path_wav, sizeof(path_wav), "%s.wav", path);

	if (advance_record_free_start(context, path_mng, path_wav) != 0) {
		remote_error("unable to create '%s' and '%s'", path_mng, path_wav);
		return;
	}
	if (!context->state.video_active_flag && !context->state.sound.active_flag) {
		advance_record_free_stop(context);
		remote_error("the recordings are disabled by the options");
		return;
	}

	remote_ok("");
}

static void remote_record_stop(void)
{
	struct advance_record_context* context = &CONTEXT.record;
	adv_bool video_flag = context->state.video_active_flag;
	adv_bool sound_flag = context->state.sound.active_flag;

	if (!video_flag && !sound_flag) {
		remote_error("no recording active, or interrupted by a write error");
		return;
	}

	if (video_flag)
		remote_print("%.3f seconds: %s\n", context->state.video_sample_counter / context->state.video_frequency, context->state.video_file_buffer);
	if (sound_flag)
		remote_print("%.3f seconds: %s\n", context->state.sound.sample_counter / context->state.sound.frequency, context->state.sound.file_buffer);

	advance_record_free_stop(context);

	remote_ok("");
}

/**
 * Save the current time as the startup time of the game.
 */
static void remote_startup(void)
{
	int time = advance_video_startup_save(&CONTEXT.video, CONTEXT.cfg);
	char extra[32];

	if (time < 0) {
		remote_error("the startup time is too long, the maximum is 180 seconds");
		return;
	}

	snprintf(extra, sizeof(extra), "seconds=%d", time);
	remote_ok(extra);
}

static void remote_exit(void)
{
	CONTEXT.input.state.input_forced_exit_flag = 1;
	mame_schedule_exit();
}

static void remote_execute(char* arg)
{
	char* command = remote_word(&arg);
	size_t len = strlen(arg);
	unsigned frames;

	while (len != 0 && isspace((unsigned char)arg[len - 1]))
		arg[--len] = 0;

	if (STATE.mode == REMOTE_PLAY && strcmp(command, "stop") != 0 && strcmp(command, "status") != 0) {
		remote_error("the game is running, use the command 'stop' before");
		return;
	}

	if (!*command) {
		remote_error("missing command");
	} else if (strcmp(command, "run") == 0) {
		if (!remote_number(arg, &frames) || frames == 0) {
			remote_error("invalid number of frames '%s'", arg);
			return;
		}
		STATE.run_counter = frames;
		STATE.mode = REMOTE_RUN;
	} else if (strcmp(command, "press") == 0) {
		remote_press(arg, 0);
	} else if (strcmp(command, "hold") == 0) {
		remote_press(arg, 1);
	} else if (strcmp(command, "analog") == 0) {
		remote_analog(arg);
	} else if (strcmp(command, "release") == 0) {
		remote_release(arg);
	} else if (strcmp(command, "inputs") == 0) {
		remote_inputs();
	} else if (strcmp(command, "dip") == 0) {
		remote_dip(arg);
	} else if (strcmp(command, "snap") == 0) {
		remote_snap(arg);
	} else if (strcmp(command, "record_start") == 0) {
		remote_record_start(arg);
	} else if (strcmp(command, "record_stop") == 0) {
		remote_record_stop();
	} else if (strcmp(command, "save") == 0) {
		remote_saveload(arg, 0);
	} else if (strcmp(command, "load") == 0) {
		remote_saveload(arg, 1);
	} else if (strcmp(command, "read") == 0) {
		remote_read(arg);
	} else if (strcmp(command, "write") == 0) {
		remote_write_memory(arg);
	} else if (strcmp(command, "regs") == 0) {
		remote_regs(arg);
	} else if (strcmp(command, "reset") == 0) {
		mame_schedule_soft_reset();
		remote_ok("");
	} else if (strcmp(command, "play") == 0) {
		/* the time passed waiting for the commands must not be recovered */
		STATE.mode = REMOTE_PLAY;
		advance_video_update_skip(&CONTEXT.video);
		advance_video_update_sync(&CONTEXT.video);
		remote_ok("");
	} else if (strcmp(command, "stop") == 0) {
		if (STATE.mode != REMOTE_PLAY) {
			remote_error("the game is already stopped");
			return;
		}
		/* run another frame, to get its image */
		STATE.run_counter = 1;
		STATE.mode = REMOTE_RUN;
	} else if (strcmp(command, "startup") == 0) {
		remote_startup();
	} else if (strcmp(command, "status") == 0) {
		char extra[128];
		snprintf(extra, sizeof(extra), "game=%s", mame_game_name(CONTEXT.game));
		remote_ok(extra);
	} else if (strcmp(command, "quit") == 0) {
		remote_ok("");
		remote_exit();
	} else {
		remote_error("unknown command '%s'", command);
	}
}

/***************************************************************************/
/* Server */

/**
 * Get the next command.
 * \param timeout Max time to wait in milliseconds.
 * \return The command, or 0 if not available.
 */
static char* remote_receive(int timeout)
{
	while (1) {
		struct pollfd fd;
		ssize_t r;
		char* begin = STATE.line + STATE.line_used;
		char* end = memchr(begin, '\n', STATE.line_size - STATE.line_used);

		if (end) {
			*end = 0;
			STATE.line_used = end + 1 - STATE.line;
			return begin;
		}

		/* keep only the incomplete command */
		STATE.line_size -= STATE.line_used;
		memmove(STATE.line, begin, STATE.line_size);
		STATE.line_used = 0;

		if (STATE.line_size == sizeof(STATE.line)) {
			remote_error("command too long");
			remote_client_close();
		}

		fd.fd = STATE.client_handle != -1 ? STATE.client_handle : STATE.listen_handle;
		fd.events = POLLIN;
		/* also if interrupted by a signal, to let the caller check for the exit */
		if (poll(&fd, 1, timeout) <= 0)
			return 0;

		if (STATE.client_handle == -1) {
			STATE.client_handle = accept(STATE.listen_handle, 0, 0);
			continue;
		}

		r = recv(STATE.client_handle, STATE.line + STATE.line_size, sizeof(STATE.line) - STATE.line_size, 0);
		if (r > 0)
			STATE.line_size += r;
		else if (r == 0 || errno != EINTR)
			remote_client_close();
	}
}

/**
 * Check if a frame ended after the last call.
 */
static adv_bool remote_frame_end(void)
{
	int frame = cpu_getcurrentframe();

	/* when paused the core only updates the screen, one time for each call */
	if (!mame_is_paused()) {
		if (frame == STATE.frame_last)
			return 0;
		/* a reset of the game restarts the counter */
		if (frame < STATE.frame_last) {
			STATE.frame_last = frame;
			return 0;
		}
	}

	STATE.frame_last = frame;
	remote_input_frame();

	return 1;
}

/**
 * Save or restore what is not in the save state.
 * It's done after the save, because it can advance the emulation.
 */
static void remote_state_end(void)
{
	struct remote_state* state;

	for (state = STATE.state_list; state; state = state->next)
		if (strcmp(state->name, STATE.state_name) == 0)
			break;

	if (STATE.state_load_flag) {
		if (state) {
			input_port_sample_load(state->sample);
			memcpy(STATE.input_map, state->input_map, sizeof(STATE.input_map));
			STATE.input_mac = state->input_mac;
			CONTEXT.video.state.frame_counter = state->frame_counter;
		} else {
			/* saved by another process */
			STATE.input_mac = 0;
			CONTEXT.video.state.frame_counter = cpu_getcurrentframe();
		}
		return;
	}

	if (!state) {
		state = malloc(sizeof(struct remote_state));
		sncpy(state->name, sizeof(state->name), STATE.state_name);
		state->next = STATE.state_list;
		STATE.state_list = state;
	} else {
		free(state->sample);
	}
	state->sample = input_port_sample_save();
	memcpy(state->input_map, STATE.input_map, sizeof(STATE.input_map));
	state->input_mac = STATE.input_mac;
	state->frame_counter = CONTEXT.video.state.frame_counter;
}

static void remote_saveload_end(void)
{
	STATE.frame_last = cpu_getcurrentframe();
	STATE.mode = REMOTE_STOP;

	if (mame_is_saveload_failed()) {
		remote_error("save or load failed, the reason is in the log of the option -log");
		return;
	}

	/* the frame counter and the image are written by the video thread */
	advance_video_thread_wait(&CONTEXT.video);
	remote_state_end();
	remote_ok((Machine->gamedrv->flags & GAME_SUPPORTS_SAVE) != 0 ? "" : "warning=save_states_not_supported_by_the_game");
}

/**
 * Stop the emulation waiting for the commands.
 * Called before each timeslice of the CPUs, and not inside the update of the screen,
 * because there a state cannot be saved or loaded.
 * \return If the timeslice must be skipped, to complete before a save, a load or the exit.
 */
int osd_debug_remote(void)
{
	if (!STATE.active_flag)
		return 0;

	/* the exit and the reset don't need commands */
	if (mame_is_scheduled_event_pending())
		return 0;

	switch (STATE.mode) {
	case REMOTE_SAVELOAD :
		/* it can need more timeslices for the end of the anonymous timers */
		if (mame_is_saveload_pending())
			return 0;
		remote_saveload_end();
		break;
	case REMOTE_RUN :
		if (!remote_frame_end() || --STATE.run_counter != 0)
			return 0;
		STATE.mode = REMOTE_STOP;
		remote_ok("");
		break;
	case REMOTE_PLAY :
		if (remote_frame_end()) {
			char* line = remote_receive(0);
			if (line) {
				/* the video thread reads the mode */
				advance_video_thread_wait(&CONTEXT.video);
				remote_execute(line);
			}
		}
		return 0;
	}

	/* the image is copied by the video thread, and the memory can be written by the async one */
	advance_video_thread_wait(&CONTEXT.video);
	osd_async_drain();

	while (STATE.mode == REMOTE_STOP) {
		char* line = remote_receive(100);

		if (line) {
			remote_execute(line);
		} else {
			/* keep the window alive */
			os_poll();
			if (os_is_quit())
				remote_exit();
		}

		if (mame_is_scheduled_event_pending())
			return 1;
	}

	return STATE.mode == REMOTE_SAVELOAD;
}

/***************************************************************************/
/* Image */

/**
 * Prepare the next frame to display.
 * Called when the video thread is idle, that then uses flags that don't change.
 */
void advance_remote_frame(void)
{
	/*
	 * Display only the last frame of a run, as the output can be slower than the emulation.
	 * With OpenGL the output is also what draws the image of the game.
	 */
	STATE.hidden_flag = STATE.active_flag
		&& STATE.mode == REMOTE_RUN && STATE.run_counter > 1
		&& !advance_gl_is_active()
		&& CONTEXT.record.config.debug_snap_step == 0
		&& !CONTEXT.record.state.debug_break_pending
		&& !advance_record_sound_is_active(&CONTEXT.record)
		&& !advance_record_video_is_active(&CONTEXT.record)
		&& !advance_record_snapshot_is_active(&CONTEXT.record);

	STATE.capture_flag = STATE.active_flag
		&& (STATE.mode == REMOTE_SAVELOAD || (STATE.mode == REMOTE_RUN && STATE.run_counter == 1));
}

/**
 * Check if the current frame must be emulated without displaying it.
 */
adv_bool advance_remote_is_hidden(void)
{
	return STATE.hidden_flag;
}

/**
 * Check if the current frame must be passed to advance_remote_capture().
 */
adv_bool advance_remote_capture_is_active(void)
{
	return STATE.capture_flag;
}

/**
 * Remove the messages of the core about the save and load, that are not part of the game.
 */
void advance_remote_popup(void)
{
	if (STATE.popup_clear_flag) {
		STATE.popup_clear_flag = 0;
		ui_popup_time(0, " ");
	}
}

/**
 * Copy the image of the frame.
 * It's written in a file only if requested, because the compression is slow.
 */
void advance_remote_capture(const void* ptr, unsigned size_x, unsigned size_y, unsigned bytes_per_pixel, unsigned bytes_per_scanline, adv_color_def color_def, const adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
	struct remote_image* image = &STATE.image;
	unsigned row_size = size_x * bytes_per_pixel;
	unsigned y;

	if (image->ptr_size < (size_t)row_size * size_y) {
		image->ptr_size = (size_t)row_size * size_y;
		image->ptr = realloc(image->ptr, image->ptr_size);
	}
	for (y = 0; y < size_y; ++y)
		memcpy(image->ptr + (size_t)y * row_size, (const unsigned char*)ptr + (size_t)y * bytes_per_scanline, row_size);

	free(image->palette_map);
	image->palette_map = 0;
	if (palette_map) {
		image->palette_map = malloc(palette_max * sizeof(adv_color_rgb));
		memcpy(image->palette_map, palette_map, palette_max * sizeof(adv_color_rgb));
	}

	image->size_x = size_x;
	image->size_y = size_y;
	image->bytes_per_pixel = bytes_per_pixel;
	image->bytes_per_scanline = row_size;
	image->color_def = color_def;
	image->palette_max = palette_max;
	image->orientation = orientation;
	image->valid_flag = 1;
}

/***************************************************************************/
/* Start/Stop */

/**
 * Create the socket.
 * It's done before loading the game, so a client can already connect and wait.
 */
adv_error advance_remote_start(void)
{
	struct sockaddr_un address;
	struct stat st;
	int handle;
	int r;

	if (!STATE.active_flag)
		return 0;

	if (strlen(STATE.path) >= sizeof(address.sun_path)) {
		target_err("The path of the socket '%s' is too long.\n", STATE.path);
		return -1;
	}

	memset(&address, 0, sizeof(address));
	address.sun_family = AF_UNIX;
	sncpy(address.sun_path, sizeof(address.sun_path), STATE.path);

	handle = socket(AF_UNIX, SOCK_STREAM, 0);
	if (handle == -1)
		goto err;

	r = bind(handle, (struct sockaddr*)&address, sizeof(address));
	if (r != 0 && errno == EADDRINUSE) {
		/* also a normal file refuses the connection, but it must never be removed */
		if (lstat(STATE.path, &st) != 0 || !S_ISSOCK(st.st_mode)) {
			target_err("The path '%s' is not a socket.\n", STATE.path);
			close(handle);
			return -1;
		}
		/* only a socket left by a dead process refuses the connection */
		r = connect(handle, (struct sockaddr*)&address, sizeof(address));
		if (r == 0 || errno != ECONNREFUSED) {
			target_err("The socket '%s' is already in use.\n", STATE.path);
			close(handle);
			return -1;
		}
		close(handle);
		handle = socket(AF_UNIX, SOCK_STREAM, 0);
		if (handle == -1 || unlink(STATE.path) != 0)
			goto err;
		r = bind(handle, (struct sockaddr*)&address, sizeof(address));
	}
	if (r != 0 || listen(handle, 8) != 0)
		goto err;

	STATE.listen_handle = handle;
	STATE.client_handle = -1;
	STATE.mode = REMOTE_STOP;

	return 0;

err:
	target_err("Unable to create the socket '%s': %s.\n", STATE.path, strerror(errno));
	if (handle != -1)
		close(handle);
	return -1;
}

void advance_remote_stop(void)
{
	if (!STATE.active_flag)
		return;

	if (STATE.mode == REMOTE_RUN || STATE.mode == REMOTE_SAVELOAD)
		remote_error("the game exited");

	/* the client is disconnected only by the end of the process, so it can wait for it */
	close(STATE.listen_handle);
	unlink(STATE.path);

	STATE.active_flag = 0;

	while (STATE.state_list) {
		struct remote_state* state = STATE.state_list;
		STATE.state_list = state->next;
		free(state->sample);
		free(state);
	}
	free(STATE.image.ptr);
	free(STATE.image.palette_map);
	memset(&STATE.image, 0, sizeof(STATE.image));
}

#else

int osd_debug_remote(void)
{
	return 0;
}

void advance_remote_frame(void)
{
}

adv_bool advance_remote_is_hidden(void)
{
	return 0;
}

adv_bool advance_remote_capture_is_active(void)
{
	return 0;
}

void advance_remote_popup(void)
{
}

void advance_remote_capture(const void* ptr, unsigned size_x, unsigned size_y, unsigned bytes_per_pixel, unsigned bytes_per_scanline, adv_color_def color_def, const adv_color_rgb* palette_map, unsigned palette_max, unsigned orientation)
{
}

adv_error advance_remote_start(void)
{
	if (!STATE.active_flag)
		return 0;

	target_err("-debug_remote is not supported in this platform.\n");
	return -1;
}

void advance_remote_stop(void)
{
}

#endif

adv_error advance_remote_config_load(adv_conf* cfg_context)
{
	sncpy(STATE.path, sizeof(STATE.path), conf_string_get_default(cfg_context, "debug_remote"));

	STATE.active_flag = STATE.path[0] != 0;

	if (STATE.active_flag && conf_int_get_default(cfg_context, "debug_state") != 0) {
		target_err("-debug_remote and -debug_state cannot be used together.\n");
		return -1;
	}

	return 0;
}

void advance_remote_init(adv_conf* cfg_context)
{
	conf_string_register_default(cfg_context, "debug_remote", "");
}

