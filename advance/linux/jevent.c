/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2003, 2005 Andrea Mazzoleni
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

#include "jevent.h"
#include "log.h"
#include "oslinux.h"
#include "error.h"
#include "event.h"
#include "snstring.h"

#include <linux/input.h>

#ifndef BTN_PLAY
#define BTN_PLAY 0x13f /* missing in kernel 4.19 but used by joystick */
#endif

#if HAVE_SYS_IOCTL_H
#include <sys/ioctl.h>
#endif

/***************************************************************************/
/* Acts Labs Lightgun */

/**
 * Define to use the Acts Labs Lightgun Reload Hack.
 * For the ACT LABS guns, shooting offscreen, or pressing the side button,
 * causes a BTN_RIGHT event code. Shooting directly at the screen produces
 * an X and Y axis event, aswell as a BTN_LEFT event. For the second button
 * BTN_RIGHT, I set the abs values to offscreen and produce a normal first button
 * event BTN_LEFT.
 */
#define USE_ACTLABS_HACK

#ifdef USE_ACTLABS_HACK
#define ACTLABS_VENDOR      0x061c
#define ACTLABS_DEVICE_1    0xa800
#define ACTLABS_DEVICE_2    0xa700
#define ACTLABS_BUTTON      BTN_RIGHT
#define ACTLABS_FRAME_DELAY 2
#endif

/***************************************************************************/
/* Event */

#define EVENT_JOYSTICK_MAX         8
#define EVENT_JOYSTICK_DEVICE_MAX  32
#define EVENT_JOYSTICK_BUTTON_MAX  64
#define EVENT_JOYSTICK_STICK_MAX   16
#define EVENT_JOYSTICK_NAME_MAX    128
#define EVENT_JOYSTICK_AXE_MAX     8
#define EVENT_JOYSTICK_REL_MAX     8
#define EVENT_JOYSTICK_BINDING_MAX 4 /**< Max number of mapping bindings of a single control */

/** Source of a binding of the gamepad mapping database */
enum joystick_binding_type {
	BINDING_KEY, /**< Key code. */
	BINDING_HAT, /**< Direction of a digital hat axe. */
	BINDING_ABS  /**< Absolute axe. */
};

/**
 * Binding of the gamepad mapping database.
 * It replicates the evaluation done by SDL for the same binding.
 */
struct joystick_binding_context {
	enum joystick_binding_type type;
	int code;    /**< KEY_* or ABS_* code. */
	int in_min;  /**< Raw range of the input used. If in_min > in_max the input is inverted. */
	int in_max;  /**< For BINDING_HAT the sign is the direction, and the value the threshold. */
	int flat;    /**< Dead zone at the center of the input range, or 0 for none. */
	int out_min; /**< Output range in units of JOYSTICK_DRIVER_BASE. */
	int out_max;
	adv_bool digital; /**< If the input is evaluated as a button, giving out_max when pressed. */
};

struct joystick_button_context {
	unsigned code;
	int revbind;
	adv_bool state;
	char name[EVENT_JOYSTICK_NAME_MAX];
	int sort_order;
	adv_bool analog;      /**< For a mapped button, if it's pressed at half of the output of the bindings. */
	unsigned binding_mac; /**< Bindings of a mapped button. */
	struct joystick_binding_context binding_map[EVENT_JOYSTICK_BINDING_MAX];
};

struct joystick_axe_context {
	int code;
	int value;
	int value_adj; /**< Value adjusted in range -JOYSTICK_DRIVER_BASE, JOYSTICK_DRIVER_BASE. */
	int min;
	int max;
	int fuzz;
	int flat;
	int digit_low;
	int digit_high;
	adv_bool trigger; /**< If the axe rests at its minimum and increases when pressed. */
	char name[EVENT_JOYSTICK_NAME_MAX];
	unsigned binding_mac; /**< Bindings of a mapped axe. */
	struct joystick_binding_context binding_map[EVENT_JOYSTICK_BINDING_MAX];
};

struct joystick_stick_context {
	unsigned axe_mac;
	struct joystick_axe_context axe_map[EVENT_JOYSTICK_AXE_MAX];
	char name[EVENT_JOYSTICK_NAME_MAX];
};

struct joystick_rel_context {
	unsigned code;
	int value;
	char name[EVENT_JOYSTICK_NAME_MAX];
};

struct joystick_item_context {
	int f;
	char desc[DEVICE_NAME_MAX];
	unsigned vendor;
	unsigned product;
	unsigned version;
	unsigned bus;
#ifdef USE_ACTLABS_HACK
	adv_bool actlabs_hack_enable;  /**< If the ACT Labs hack is enabled. */
	unsigned actlabs_hack_counter; /**< Poll counter at the hack start. */
#endif
	unsigned char evtype_bitmask[EV_MAX / 8 + 1];
	unsigned stick_mac;
	struct joystick_stick_context stick_map[EVENT_JOYSTICK_STICK_MAX];
	unsigned button_mac;
	struct joystick_button_context button_map[EVENT_JOYSTICK_BUTTON_MAX];
	unsigned rel_mac;
	struct joystick_rel_context rel_map[EVENT_JOYSTICK_REL_MAX];
	int bind_map[JOYB_MAX];
	/**
	 * If the buttons and sticks are defined by the gamepad mapping database.
	 * In this case the state of the controls is computed from the raw state
	 * of keys and axes, and the "code" of buttons and axes is unused.
	 */
	adv_bool mapped;
	unsigned char key_state[KEY_MAX / 8 + 1];   /**< Raw state of the keys of a mapped device. */
	struct input_absinfo abs_info[ABS_MAX + 1]; /**< Raw state of the axes of a mapped device. */
};

struct joystickb_event_context {
	unsigned counter; /**< Poll counter. Increased at every poll. */
	unsigned mac;
	struct joystick_item_context map[EVENT_JOYSTICK_MAX];
};

static struct joystickb_event_context event_state;

/***************************************************************************/

static adv_device DEVICE[] = {
	{ "auto", -1, "Linux input-event joystick" },
	{ 0, 0, 0 }
};

#define ABS_UNASSIGNED -1

static int button_compare(const void* void_a, const void* void_b)
{
	const struct joystick_button_context* a = void_a;
	const struct joystick_button_context* b = void_b;

	if (a->sort_order < b->sort_order)
		return -1;
	if (a->sort_order > b->sort_order)
		return 1;
	return 0;
}

static void joystickb_event_axe_set(struct joystick_axe_context* axe, int value)
{
/*
   The min_value is the minimum value that this particular axis can return, while
   the max_value is the maximum value that it can return. The fuzz element is the
   range of values that can be considered the same (due to mechanical sensor
   tolerances, or some other reason), and is zero for most devices. The flat is the
   range of values about the mid-point in the axes that are indicate a zero
   response (typically, this is the "dead zone" around the null position of a
   joystick).
 */
	int min = axe->min;
	int max = axe->max;
	int fuzz = axe->fuzz;
	int flat = axe->flat;

	axe->value = value;

	if (min >= max) {
		/* adjustment not possible */
		axe->value_adj = 0;
		return;
	}

	if (fuzz) {
		/* detect edge values with some error */

		int fuzz_min = min + fuzz;
		int fuzz_max = max - fuzz;

		if (value < fuzz_min) {
			axe->value_adj = -JOYSTICK_DRIVER_BASE;
			return;
		}

		if (value > fuzz_max) {
			axe->value_adj = JOYSTICK_DRIVER_BASE;
			return;
		}
	}

	if (flat) {
		/* remove the dead zone */

		int middle = (max + min) / 2;
		int flat_min = middle - flat;
		int flat_max = middle + flat;

		if (flat_min <= value && value <= flat_max) {
			/* center position */
			axe->value_adj = 0;
			return;
		}

		if (min + 2 * flat >= max) {
			/* adjustment not possible */
			axe->value_adj = 0;
			return;
		}

		min += flat;
		max -= flat;

		if (value < middle) {
			value += flat;
		} else {
			value -= flat;
		}
	}

	axe->value_adj = joystickb_adjust_analog(value, min, max);
}

/***************************************************************************/
/* Gamepad mapping database */

/*
 * Support of the SDL gamecontrollerdb.txt database.
 *
 * The mappings refer to the controls with the index assigned by the SDL Linux
 * driver, and to the device with the SDL GUID. Both are replicated here
 * to select and apply the same mapping used by SDL, and to report the same
 * buttons and sticks of the "sdl" driver.
 */

/** Buttons of a mapping, in the order they are reported, the same of the "sdl" driver */
static const struct mapping_button_entry {
	const char* key;  /**< Name in the mapping. */
	const char* name; /**< Name of the button. */
	int bind;
	int axe; /**< Index in MAPPING_AXE for a trigger reported as a button, or -1. */
} MAPPING_BUTTON[] = {
	{ "a", "a", JOYB_A, -1 },
	{ "b", "b", JOYB_B, -1 },
	{ "x", "x", JOYB_X, -1 },
	{ "y", "y", JOYB_Y, -1 },
	{ "leftshoulder", "tl", JOYB_TL, -1 },
	{ "rightshoulder", "tr", JOYB_TR, -1 },
	{ "back", "select", JOYB_SELECT, -1 },
	{ "start", "start", JOYB_START, -1 },
	{ "guide", "mode", JOYB_MODE, -1 },
	{ "leftstick", "thumbl", JOYB_THUMBL, -1 },
	{ "rightstick", "thumbr", JOYB_THUMBR, -1 },
	{ 0, "tl2", JOYB_TL2, 2 },
	{ 0, "tr2", JOYB_TR2, 5 },
	{ "misc1", "misc1", -1, -1 },
	{ "paddle1", "paddle1", -1, -1 },
	{ "paddle2", "paddle2", -1, -1 },
	{ "paddle3", "paddle3", -1, -1 },
	{ "paddle4", "paddle4", -1, -1 },
	{ "touchpad", "touchpad", -1, -1 },
	{ "misc2", "misc2", -1, -1 },
	{ "misc3", "misc3", -1, -1 },
	{ "misc4", "misc4", -1, -1 },
	{ "misc5", "misc5", -1, -1 },
	{ "misc6", "misc6", -1, -1 },
};

#define MAPPING_BUTTON_MAX (sizeof(MAPPING_BUTTON) / sizeof(MAPPING_BUTTON[0]))

/** Axes of a mapping, in the order they are reported in the "stick" control */
static const struct mapping_axe_entry {
	const char* key;  /**< Name in the mapping. */
	const char* name; /**< Name of the axe. */
	adv_bool trigger;
} MAPPING_AXE[] = {
	{ "leftx", "x", 0 },
	{ "lefty", "y", 0 },
	{ "lefttrigger", "z", 1 },
	{ "rightx", "rx", 0 },
	{ "righty", "ry", 0 },
	{ "righttrigger", "rz", 1 },
};

#define MAPPING_AXE_MAX (sizeof(MAPPING_AXE) / sizeof(MAPPING_AXE[0]))

/** Directions of the dpad, reported as the "hat" control */
static const char* MAPPING_DPAD[] = { "dpup", "dpdown", "dpleft", "dpright" };

#define MAPPING_DPAD_MAX (sizeof(MAPPING_DPAD) / sizeof(MAPPING_DPAD[0]))

/** Bindings of a control of the mapping */
struct mapping_output {
	unsigned binding_mac;
	struct joystick_binding_context binding_map[EVENT_JOYSTICK_BINDING_MAX];
};

/** Controls numbered as the SDL Linux driver does */
struct mapping_index {
	unsigned button_mac;
	int button_map[KEY_MAX + 1]; /**< KEY_* code of each SDL button. */
	unsigned hat_mac;
	int hat_map[4]; /**< ABS_HAT*X code of each SDL hat. */
	unsigned axe_mac;
	int axe_map[ABS_MAX + 1]; /**< ABS_* code of each SDL axe. */
};

/** CRC16 of SDL, used in the GUID */
static unsigned joystickb_event_crc16(const char* data)
{
	unsigned crc = 0;

	while (*data) {
		unsigned r = (crc ^ (unsigned char)*data) & 0xFF;
		unsigned c = 0;
		unsigned i;
		for (i = 0; i < 8; ++i) {
			c = (((c ^ r) & 1) ? 0xA001 : 0) ^ c >> 1;
			r >>= 1;
		}
		crc = c ^ crc >> 8;
		++data;
	}

	return crc;
}

/**
 * Compute the SDL GUID of the device, as the SDL Linux driver does.
 * \param guid Destination of the 16 bytes of the GUID.
 */
static void joystickb_event_guid(struct joystick_item_context* item, unsigned char* guid)
{
	unsigned crc = joystickb_event_crc16(item->desc);

	memset(guid, 0, 16);
	guid[0] = item->bus & 0xFF;
	guid[1] = item->bus >> 8;
	guid[2] = crc & 0xFF;
	guid[3] = crc >> 8;
	if (item->vendor) {
		guid[4] = item->vendor & 0xFF;
		guid[5] = item->vendor >> 8;
		guid[8] = item->product & 0xFF;
		guid[9] = item->product >> 8;
		guid[12] = item->version & 0xFF;
		guid[13] = item->version >> 8;
	} else {
		/* without vendor the GUID contains the start of the name */
		sncpy((char*)guid + 4, 12, item->desc);
	}
}

static void joystickb_event_guid_log(struct joystick_item_context* item)
{
	unsigned char guid[16];
	char s[33];
	unsigned i;

	joystickb_event_guid(item, guid);
	for (i = 0; i < 16; ++i)
		snprintf(s + 2 * i, 3, "%02x", guid[i]);

	log_std(("joystickb:event: device %04x:%04x '%s' guid %s\n", item->vendor, item->product, item->desc, s));
}

static int joystickb_event_hex(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'f')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'F')
		return c - 'A' + 10;
	return -1;
}

/**
 * Parse the GUID at the start of a mapping line.
 * \return 0 on success.
 */
static adv_error joystickb_event_guid_parse(const char* s, unsigned char* guid)
{
	unsigned i;

	for (i = 0; i < 16; ++i) {
		int h = joystickb_event_hex(s[2 * i]);
		int l = joystickb_event_hex(s[2 * i + 1]);
		if (h < 0 || l < 0)
			return -1;
		guid[i] = h << 4 | l;
	}

	if (s[32] != ',')
		return -1;

	return 0;
}

/**
 * Find a field in a mapping line.
 * \return The value of the field, or 0 if missing.
 */
static const char* joystickb_event_mapping_field(const char* line, const char* key)
{
	unsigned len = strlen(key);
	const char* p = line;

	while (p) {
		if (strncmp(p, key, len) == 0 && p[len] == ':')
			return p + len + 1;
		p = strchr(p, ',');
		if (p)
			++p;
	}

	return 0;
}

/**
 * Check the "platform" and "hint" fields of a mapping line as SDL does.
 * \return If the line has to be used.
 */
static adv_bool joystickb_event_mapping_is_enabled(const char* line)
{
	const char* platform;
	const char* hint;
	const char* end;
	const char* linux_name = "linux";
	unsigned i;

	/* lines without platform are ignored by SDL when loaded from a file */
	platform = joystickb_event_mapping_field(line, "platform");
	if (!platform)
		return 0;
	end = strchr(platform, ',');
	if (!end)
		return 0;
	for (i = 0; platform + i < end; ++i) {
		if (linux_name[i] == 0 || tolower((unsigned char)platform[i]) != linux_name[i])
			return 0;
	}

	hint = joystickb_event_mapping_field(line, "hint");
	if (hint) {
		char name[128];
		adv_bool negate = 0;
		adv_bool value = 0;
		const char* env;

		if (*hint == '!') {
			negate = 1;
			++hint;
		}
		for (i = 0; hint[i] && hint[i] != ',' && hint[i] != ':' && i + 1 < sizeof(name); ++i)
			name[i] = hint[i];
		name[i] = 0;
		if (hint[i] == ':' && hint[i + 1] == '=')
			value = atoi(hint + i + 2) != 0;

		/* the button labels hints select a mapping that SDL converts to positional */
		/* buttons, without the conversion use only the mappings already positional */
		if (strcmp(name, "SDL_GAMECONTROLLER_USE_BUTTON_LABELS") == 0
			|| strcmp(name, "SDL_GAMECONTROLLER_USE_GAMECUBE_LABELS") == 0)
			return negate;

		env = getenv(name);
		if (env)
			value = strcmp(env, "0") != 0 && strcasecmp(env, "false") != 0;
		if (negate)
			value = !value;
		if (!value)
			return 0;
	}

	return 1;
}

/**
 * Load the database in memory, keeping only the mappings usable in Linux.
 * The file is read only once, and the mappings are searched for all the devices.
 * \param file File to load.
 * \param count Destination of the number of mappings loaded.
 * \return The mapping lines, each one terminated by 0, and an empty line at the end, or 0 on error.
 */
static char* joystickb_event_mapping_load(const char* file, unsigned* count)
{
	FILE* f;
	long pos;
	size_t size;
	char* db;
	char* src;
	char* dst;
	char* end;

	f = fopen(file, "rb");
	if (!f)
		return 0;

	if (fseek(f, 0, SEEK_END) != 0 || (pos = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
		fclose(f);
		return 0;
	}
	size = pos;

	/* space for the terminator of the last line and for the final empty line */
	db = malloc(size + 2);
	if (fread(db, 1, size, f) != size) {
		free(db);
		fclose(f);
		return 0;
	}
	db[size] = 0;

	fclose(f);

	/* compact in place the usable lines, the output is never longer than the input */
	*count = 0;
	src = db;
	dst = db;
	end = db + size;
	while (src < end) {
		unsigned char guid[16];
		char* next;
		size_t len;

		len = strcspn(src, "\r\n");
		next = src + len;
		while (next < end && (*next == '\r' || *next == '\n'))
			++next;
		src[len] = 0;

		if (joystickb_event_guid_parse(src, guid) == 0 && joystickb_event_mapping_is_enabled(src)) {
			memmove(dst, src, len + 1);
			dst += len + 1;
			++*count;
		}

		src = next;
	}
	*dst = 0;

	return db;
}

/**
 * Find the mapping of the device in the database, with the same rules of SDL.
 * The GUID has to match, first with the version and then without it.
 * A mapping with a CRC of the name has the precedence over one without it.
 * \param db Mappings loaded by joystickb_event_mapping_load().
 * \return The mapping line found, or 0.
 */
static const char* joystickb_event_mapping_find(struct joystick_item_context* item, const char* db)
{
	unsigned char guid[16];
	unsigned crc;
	adv_bool use_version;
	const char* buffer;
	const char* best_line;
	unsigned best_level;
	unsigned char best_guid[16];
	unsigned best_crc;

	joystickb_event_guid(item, guid);
	crc = guid[2] | guid[3] << 8;
	guid[2] = 0;
	guid[3] = 0;
	use_version = item->vendor != 0 && item->product != 0;

	best_line = 0;
	best_level = 0;
	best_crc = 0;
	for (buffer = db; *buffer; buffer += strlen(buffer) + 1) {
		unsigned char line_guid[16];
		unsigned line_crc;
		const char* crc_field;
		unsigned level;

		/* the lines are already checked by joystickb_event_mapping_load() */
		joystickb_event_guid_parse(buffer, line_guid);

		/* the CRC is in the GUID, or in the "crc" field */
		line_crc = line_guid[2] | line_guid[3] << 8;
		crc_field = joystickb_event_mapping_field(buffer, "crc");
		if (!line_crc && crc_field)
			line_crc = strtol(crc_field, 0, 16);
		line_guid[2] = 0;
		line_guid[3] = 0;

		/* a mapping with a different CRC never matches */
		if (line_crc && line_crc != crc)
			continue;

		/* levels in order of precedence, as the matching passes of SDL */
		if (memcmp(guid, line_guid, 16) == 0) {
			level = line_crc || !crc ? 1 : 2;
		} else if (use_version) {
			unsigned char a[16];
			unsigned char b[16];
			memcpy(a, guid, 16);
			memcpy(b, line_guid, 16);
			a[12] = a[13] = 0;
			b[12] = b[13] = 0;
			if (memcmp(a, b, 16) != 0)
				continue;
			level = line_crc || !crc ? 3 : 4;
		} else {
			continue;
		}

		/* a better level wins, and at the same level a later definition */
		/* of the same mapping replaces the previous one, as in SDL */
		if (best_level == 0
			|| level < best_level
			|| (level == best_level && best_crc == line_crc && memcmp(best_guid, line_guid, 16) == 0)
		) {
			best_level = level;
			best_crc = line_crc;
			memcpy(best_guid, line_guid, 16);
			best_line = buffer;
		}
	}

	return best_line;
}

/**
 * Number the controls of the device as the SDL Linux driver does.
 */
static void joystickb_event_mapping_index(struct joystick_item_context* item, struct mapping_index* index, unsigned char* key_bitmask, unsigned char* abs_bitmask)
{
	adv_bool hat_digital[4];
	unsigned i;

	index->button_mac = 0;
	for (i = BTN_JOYSTICK; i < KEY_MAX; ++i) {
		if (event_test_bit(i, key_bitmask))
			index->button_map[index->button_mac++] = i;
	}
	for (i = 0; i < BTN_JOYSTICK; ++i) {
		if (event_test_bit(i, key_bitmask))
			index->button_map[index->button_mac++] = i;
	}

	/* a pair of hat axes is a hat only if it's digital, otherwise they are two axes */
	index->hat_mac = 0;
	for (i = 0; i < 4; ++i) {
		unsigned x = ABS_HAT0X + 2 * i;
		adv_bool has[2];
		adv_bool range = 1;
		adv_bool exact = 1;
		unsigned j;

		has[0] = event_test_bit(x, abs_bitmask);
		has[1] = event_test_bit(x + 1, abs_bitmask);
		for (j = 0; j < 2; ++j) {
			struct input_absinfo* info = item->abs_info + x + j;
			if (!has[j])
				continue;
			if (info->minimum != -1 || info->maximum != 1)
				range = 0;
			if (info->fuzz || info->flat || info->resolution)
				exact = 0;
		}

		hat_digital[i] = (has[0] || has[1]) && (range || exact);
		if (hat_digital[i])
			index->hat_map[index->hat_mac++] = x;
	}

	index->axe_mac = 0;
	for (i = 0; i < ABS_MAX; ++i) {
		if (i >= ABS_HAT0X && i <= ABS_HAT3Y && hat_digital[(i - ABS_HAT0X) / 2])
			continue;
		if (event_test_bit(i, abs_bitmask))
			index->axe_map[index->axe_mac++] = i;
	}
}

/**
 * Parse an input of the mapping, like "b2", "h0.4", "-a1" or "a3~".
 * \param out_min, out_max Output range of the binding.
 * \param flat If the dead zone of the axe can be used.
 * \return 0 on success.
 */
static adv_error joystickb_event_mapping_input(struct joystick_item_context* item, struct mapping_index* index, const char* s, struct joystick_binding_context* binding, adv_bool digital, int out_min, int out_max, adv_bool flat)
{
	int half = 0;
	adv_bool invert = 0;
	char type;
	int n;
	char* e;

	if (*s == '+' || *s == '-') {
		half = *s == '+' ? 1 : -1;
		++s;
	}

	type = *s++;
	n = strtol(s, &e, 10);
	if (e == s || n < 0)
		return -1;

	if (*e == '~') {
		invert = 1;
		++e;
	}

	binding->digital = digital;
	binding->out_min = out_min;
	binding->out_max = out_max;
	binding->flat = 0;

	switch (type) {
	case 'b' :
		if (n >= index->button_mac || *e != 0)
			return -1;
		binding->type = BINDING_KEY;
		binding->code = index->button_map[n];
		binding->digital = 1;
		break;
	case 'h' : {
		int mask;
		int code;
		struct input_absinfo* info;

		if (n >= index->hat_mac || *e != '.')
			return -1;
		mask = atoi(e + 1);
		code = index->hat_map[n];
		switch (mask) {
		case 1 : code += 1; half = -1; break; /* up */
		case 2 : half = 1; break;             /* right */
		case 4 : code += 1; half = 1; break;  /* down */
		case 8 : half = -1; break;            /* left */
		default : return -1;
		}
		binding->type = BINDING_HAT;
		binding->code = code;
		binding->digital = 1;
		/* the hat direction is active at a third of the range, as SDL does */
		info = item->abs_info + code;
		binding->in_min = 0;
		binding->in_max = half > 0 ? info->maximum / 3 : info->minimum / 3;
		if (binding->in_max == 0)
			binding->in_max = half; /* only the sign matters for a -1/1 hat */
		break;
	}
	case 'a' : {
		struct input_absinfo* info;
		int middle;

		if (n >= index->axe_mac || *e != 0)
			return -1;
		binding->type = BINDING_ABS;
		binding->code = index->axe_map[n];
		info = item->abs_info + binding->code;
		if (info->minimum >= info->maximum)
			return -1;
		middle = (info->minimum + info->maximum) / 2;
		if (half > 0) {
			binding->in_min = middle;
			binding->in_max = info->maximum;
		} else if (half < 0) {
			binding->in_min = middle;
			binding->in_max = info->minimum;
		} else {
			binding->in_min = info->minimum;
			binding->in_max = info->maximum;
			/* the dead zone is only for centered axes */
			if (flat)
				binding->flat = info->flat;
		}
		if (invert) {
			int t = binding->in_min;
			binding->in_min = binding->in_max;
			binding->in_max = t;
		}
		break;
	}
	default :
		return -1;
	}

	return 0;
}

static void joystickb_event_mapping_output_add(struct mapping_output* output, struct joystick_binding_context* binding)
{
	if (output->binding_mac < EVENT_JOYSTICK_BINDING_MAX)
		output->binding_map[output->binding_mac++] = *binding;
}

/**
 * Check if a binding is pressed, as SDL does for a button.
 */
static adv_bool joystickb_event_binding_button(struct joystick_item_context* item, const struct joystick_binding_context* binding)
{
	int value;
	int threshold;

	switch (binding->type) {
	case BINDING_KEY :
		return event_test_bit(binding->code, item->key_state);
	case BINDING_HAT :
		value = item->abs_info[binding->code].value;
		if (binding->in_max > 0)
			return value >= binding->in_max;
		else
			return value <= binding->in_max;
	default :
		value = item->abs_info[binding->code].value;
		/* pressed at half of the range */
		threshold = binding->in_min + (binding->in_max - binding->in_min) / 2;
		if (binding->in_min < binding->in_max)
			return value >= threshold && value <= binding->in_max;
		else
			return value <= threshold && value >= binding->in_max;
	}
}

/**
 * Compute the output of a binding, as SDL does for an axe.
 * \return The value in the output range, or 0 if not active.
 */
static int joystickb_event_binding_axe(struct joystick_item_context* item, const struct joystick_binding_context* binding)
{
	int value;
	int lo;
	int hi;

	if (binding->digital)
		return joystickb_event_binding_button(item, binding) ? binding->out_max : 0;

	value = item->abs_info[binding->code].value;
	lo = binding->in_min;
	hi = binding->in_max;

	if (binding->flat) {
		/* rounded up, to have 0 as center of ranges like -32768, 32767 */
		int middle = (lo + hi + 1) / 2;
		if (value >= middle - binding->flat && value <= middle + binding->flat)
			value = middle;
	}

	/* scale in the range -JOYSTICK_DRIVER_BASE, JOYSTICK_DRIVER_BASE, using the same */
	/* function of the not mapped axes to have the same center for asymmetric ranges */
	if (lo < hi) {
		if (value < lo || value > hi)
			return 0;
		value = joystickb_adjust_analog(value, lo, hi);
	} else {
		if (value > lo || value < hi)
			return 0;
		value = -joystickb_adjust_analog(value, hi, lo);
	}

	return binding->out_min + (long long)(value + JOYSTICK_DRIVER_BASE) * (binding->out_max - binding->out_min) / (2 * JOYSTICK_DRIVER_BASE);
}

/**
 * Compute the output of a list of bindings, as SDL does for an axe.
 * The first active binding wins.
 */
static int joystickb_event_binding_list_axe(struct joystick_item_context* item, const struct joystick_binding_context* binding_map, unsigned binding_mac)
{
	unsigned i;

	for (i = 0; i < binding_mac; ++i) {
		int value = joystickb_event_binding_axe(item, binding_map + i);
		if (value != 0)
			return value;
	}

	return 0;
}

/**
 * Update the state of the controls of a mapped device from the raw state.
 */
static void joystickb_event_mapping_update(struct joystick_item_context* item)
{
	unsigned i;

	for (i = 0; i < item->stick_mac; ++i) {
		struct joystick_stick_context* stick = item->stick_map + i;
		unsigned j;
		for (j = 0; j < stick->axe_mac; ++j) {
			struct joystick_axe_context* axe = stick->axe_map + j;
			int value = joystickb_event_binding_list_axe(item, axe->binding_map, axe->binding_mac);
			/* a trigger output is from 0, at rest, to JOYSTICK_DRIVER_BASE */
			if (axe->trigger)
				value = 2 * value - JOYSTICK_DRIVER_BASE;
			axe->value = value;
			axe->value_adj = value;
		}
	}

	for (i = 0; i < item->button_mac; ++i) {
		struct joystick_button_context* button = item->button_map + i;
		adv_bool state = 0;
		if (button->analog) {
			state = joystickb_event_binding_list_axe(item, button->binding_map, button->binding_mac) > JOYSTICK_DRIVER_BASE / 2;
		} else {
			unsigned j;
			for (j = 0; j < button->binding_mac; ++j)
				if (joystickb_event_binding_button(item, button->binding_map + j))
					state = 1;
		}
		button->state = state;
	}
}

static struct joystick_button_context* joystickb_event_mapping_button_add(struct joystick_item_context* item, const char* name, int bind, const struct mapping_output* output, adv_bool analog)
{
	struct joystick_button_context* button;

	if (item->button_mac >= EVENT_JOYSTICK_BUTTON_MAX)
		return 0;

	button = item->button_map + item->button_mac;
	button->code = -1; /* not used */
	button->state = 0;
	button->sort_order = item->button_mac;
	button->revbind = bind;
	button->analog = analog;
	button->binding_mac = output->binding_mac;
	memcpy(button->binding_map, output->binding_map, sizeof(button->binding_map));
	sncpy(button->name, sizeof(button->name), name);

	item->bind_map[item->button_mac] = item->button_mac;
	if (bind >= 0)
		item->bind_map[bind] = item->button_mac;

	++item->button_mac;

	return button;
}

static void joystickb_event_mapping_axe_add(struct joystick_stick_context* stick, const char* name, const struct mapping_output* output, adv_bool trigger)
{
	struct joystick_axe_context* axe;

	if (stick->axe_mac >= EVENT_JOYSTICK_AXE_MAX)
		return;

	axe = stick->axe_map + stick->axe_mac;
	axe->code = ABS_UNASSIGNED; /* not used */
	axe->value = 0;
	axe->value_adj = 0;
	axe->min = -JOYSTICK_DRIVER_BASE;
	axe->max = JOYSTICK_DRIVER_BASE;
	axe->fuzz = 0;
	axe->flat = 0;
	/* the digital state is computed from the adjusted value, with the same */
	/* threshold of the not mapped axes, at about a quarter of the range */
	axe->digit_low = -JOYSTICK_DRIVER_BASE / 4;
	axe->digit_high = JOYSTICK_DRIVER_BASE / 4;
	axe->trigger = trigger;
	axe->binding_mac = output->binding_mac;
	memcpy(axe->binding_map, output->binding_map, sizeof(axe->binding_map));
	sncpy(axe->name, sizeof(axe->name), name);

	++stick->axe_mac;
}

/**
 * Setup the buttons and sticks of the device from the gamepad mapping database.
 * \return 0 if the device is in the database, and the controls are set.
 */
static adv_error joystickb_event_mapping_setup(struct joystick_item_context* item, int f, const char* db, unsigned char* key_bitmask, unsigned char* abs_bitmask)
{
	const char* line;
	struct mapping_index* index;
	struct mapping_output button_output[MAPPING_BUTTON_MAX];
	struct mapping_output axe_output[MAPPING_AXE_MAX];
	struct mapping_output dpad_output[MAPPING_DPAD_MAX];
	adv_bool axe_digital[MAPPING_AXE_MAX];
	adv_bool key_used[KEY_MAX + 1];
	struct joystick_stick_context* stick;
	const char* p;
	unsigned i;
	adv_bool has_dpad;

	line = joystickb_event_mapping_find(item, db);
	if (!line)
		return -1;

	log_std(("joystickb:event: mapping %s\n", line));

	/* raw state, used both to number the controls and to compute their state */
	memset(item->abs_info, 0, sizeof(item->abs_info));
	for (i = 0; i <= ABS_MAX; ++i) {
		if (event_test_bit(i, abs_bitmask)) {
			if (ioctl(f, EVIOCGABS(i), item->abs_info + i) < 0) {
				/* SDL ignores the axes it cannot read */
				abs_bitmask[i / 8] &= ~(1 << (i % 8));
				memset(item->abs_info + i, 0, sizeof(item->abs_info[i]));
			}
		}
	}
	memset(item->key_state, 0, sizeof(item->key_state));
	if (ioctl(f, EVIOCGKEY(sizeof(item->key_state)), item->key_state) < 0)
		memset(item->key_state, 0, sizeof(item->key_state));

	/* allocated because big */
	index = malloc(sizeof(struct mapping_index));
	if (!index)
		return -1;
	joystickb_event_mapping_index(item, index, key_bitmask, abs_bitmask);

	/* same counts reported by the "sdl" driver, to check that the numbering is the same */
	log_std(("joystickb:event: axes %u, buttons %u, hats %u\n", index->axe_mac, index->button_mac, index->hat_mac));

	memset(button_output, 0, sizeof(button_output));
	memset(axe_output, 0, sizeof(axe_output));
	memset(dpad_output, 0, sizeof(dpad_output));
	memset(key_used, 0, sizeof(key_used));

	/* skip the GUID and the name */
	p = strchr(line, ',');
	if (p)
		p = strchr(p + 1, ',');

	while (p) {
		char field[128];
		char* value;
		const char* key;
		int half = 0;
		struct joystick_binding_context binding;
		adv_bool bound = 0;
		unsigned j;

		++p;
		for (j = 0; p[j] && p[j] != ',' && j + 1 < sizeof(field); ++j)
			field[j] = p[j];
		field[j] = 0;
		p = strchr(p, ',');

		value = strchr(field, ':');
		if (!value)
			continue;
		*value++ = 0;

		key = field;
		if (*key == '+' || *key == '-') {
			half = *key == '+' ? 1 : -1;
			++key;
		}

		/* buttons */
		for (j = 0; j < MAPPING_BUTTON_MAX; ++j) {
			if (MAPPING_BUTTON[j].key && strcmp(MAPPING_BUTTON[j].key, key) == 0) {
				if (joystickb_event_mapping_input(item, index, value, &binding, 1, 0, 0, 0) == 0) {
					joystickb_event_mapping_output_add(button_output + j, &binding);
					bound = 1;
				}
				break;
			}
		}

		/* dpad, the up and left directions are negative */
		for (j = 0; j < MAPPING_DPAD_MAX; ++j) {
			if (strcmp(MAPPING_DPAD[j], key) == 0) {
				int dir = j % 2 == 0 ? -JOYSTICK_DRIVER_BASE : JOYSTICK_DRIVER_BASE;
				if (joystickb_event_mapping_input(item, index, value, &binding, 1, 0, dir, 0) == 0) {
					joystickb_event_mapping_output_add(dpad_output + j, &binding);
					bound = 1;
				}
				break;
			}
		}

		/* axes, with the output range in the units of JOYSTICK_DRIVER_BASE */
		for (j = 0; j < MAPPING_AXE_MAX; ++j) {
			if (strcmp(MAPPING_AXE[j].key, key) == 0) {
				int out_min;
				int out_max;
				if (MAPPING_AXE[j].trigger || half > 0) {
					out_min = 0;
					out_max = JOYSTICK_DRIVER_BASE;
				} else if (half < 0) {
					out_min = 0;
					out_max = -JOYSTICK_DRIVER_BASE;
				} else {
					out_min = -JOYSTICK_DRIVER_BASE;
					out_max = JOYSTICK_DRIVER_BASE;
				}
				if (joystickb_event_mapping_input(item, index, value, &binding, 0, out_min, out_max, !MAPPING_AXE[j].trigger && !half) == 0) {
					joystickb_event_mapping_output_add(axe_output + j, &binding);
					bound = 1;
				}
				break;
			}
		}

		/* the keys used by the mapping are not reported again as plain buttons */
		if (bound && binding.type == BINDING_KEY)
			key_used[binding.code] = 1;
	}

	/* a trigger without analog input is reported only as a button, as the "sdl" driver does */
	for (i = 0; i < MAPPING_AXE_MAX; ++i) {
		unsigned j;
		axe_digital[i] = 0;
		for (j = 0; j < axe_output[i].binding_mac; ++j)
			if (axe_output[i].binding_map[j].type != BINDING_ABS)
				axe_digital[i] = 1;
	}

	/* the mapping replaces the controls set before */
	item->mapped = 1;
	item->stick_mac = 0;
	item->button_mac = 0;
	for (i = 0; i < JOYB_MAX; ++i)
		item->bind_map[i] = -1;

	stick = 0;
	for (i = 0; i < MAPPING_AXE_MAX; ++i) {
		if (!axe_output[i].binding_mac)
			continue;
		if (MAPPING_AXE[i].trigger && axe_digital[i])
			continue;
		if (!stick) {
			stick = item->stick_map + item->stick_mac++;
			stick->axe_mac = 0;
			sncpy(stick->name, sizeof(stick->name), "stick");
		}
		joystickb_event_mapping_axe_add(stick, MAPPING_AXE[i].name, axe_output + i, MAPPING_AXE[i].trigger);
	}

	has_dpad = 0;
	for (i = 0; i < MAPPING_DPAD_MAX; ++i)
		if (dpad_output[i].binding_mac)
			has_dpad = 1;
	if (has_dpad) {
		/* the dpad is reported as a hat, as the "event" driver does for most gamepads */
		struct mapping_output x;
		struct mapping_output y;
		memset(&x, 0, sizeof(x));
		memset(&y, 0, sizeof(y));
		for (i = 0; i < dpad_output[0].binding_mac; ++i)
			joystickb_event_mapping_output_add(&y, dpad_output[0].binding_map + i);
		for (i = 0; i < dpad_output[1].binding_mac; ++i)
			joystickb_event_mapping_output_add(&y, dpad_output[1].binding_map + i);
		for (i = 0; i < dpad_output[2].binding_mac; ++i)
			joystickb_event_mapping_output_add(&x, dpad_output[2].binding_map + i);
		for (i = 0; i < dpad_output[3].binding_mac; ++i)
			joystickb_event_mapping_output_add(&x, dpad_output[3].binding_map + i);
		stick = item->stick_map + item->stick_mac++;
		stick->axe_mac = 0;
		sncpy(stick->name, sizeof(stick->name), "hat");
		joystickb_event_mapping_axe_add(stick, "x", &x, 0);
		joystickb_event_mapping_axe_add(stick, "y", &y, 0);
	}

	for (i = 0; i < MAPPING_BUTTON_MAX; ++i) {
		int axe = MAPPING_BUTTON[i].axe;
		if (axe >= 0) {
			/* the triggers are also reported as buttons, pressed at half of the range */
			if (axe_output[axe].binding_mac)
				joystickb_event_mapping_button_add(item, MAPPING_BUTTON[i].name, MAPPING_BUTTON[i].bind, axe_output + axe, !axe_digital[axe]);
		} else {
			if (button_output[i].binding_mac)
				joystickb_event_mapping_button_add(item, MAPPING_BUTTON[i].name, MAPPING_BUTTON[i].bind, button_output + i, 0);
		}
	}

	/* add the keys not used by the mapping, to keep all of them available */
	/* with the same name and order of the "sdl" driver */
	for (i = 0; i < index->button_mac; ++i) {
		int code = index->button_map[i];
		if (!key_used[code]) {
			char name[EVENT_JOYSTICK_NAME_MAX];
			struct mapping_output output;
			memset(&output, 0, sizeof(output));
			output.binding_mac = 1;
			output.binding_map[0].type = BINDING_KEY;
			output.binding_map[0].code = code;
			output.binding_map[0].digital = 1;
			snprintf(name, sizeof(name), "button%u", i + 1);
			joystickb_event_mapping_button_add(item, name, -1, &output, 0);
		}
	}

	free(index);

	joystickb_event_mapping_update(item);

	return 0;
}

/***************************************************************************/
/* Setup */

static adv_error joystickb_setup(struct joystick_item_context* item, int f, const char* db)
{
	unsigned char key_bitmask[KEY_MAX / 8 + 1];
	unsigned char abs_bitmask[ABS_MAX / 8 + 1];
	unsigned char rel_bitmask[REL_MAX / 8 + 1];
	unsigned i;
	unsigned short device_info[4];
	int override_begin;
	int override_end;

	struct button_entry {
		int code;
		const char* name;
		int bind;
	} button_map[] = {
#ifdef BTN_TRIGGER
		{ BTN_TRIGGER, "trigger" }, /* joystick */
#endif
#ifdef BTN_THUMB
		{ BTN_THUMB, "thumb" }, /* joystick */
#endif
#ifdef BTN_THUMB2
		{ BTN_THUMB2, "thumb2" }, /* joystick */
#endif
#ifdef BTN_TOP
		{ BTN_TOP, "top" }, /* joystick */
#endif
#ifdef BTN_TOP2
		{ BTN_TOP2, "top2" }, /* joystick */
#endif
#ifdef BTN_PINKIE
		{ BTN_PINKIE, "pinkie" }, /* joystick */
#endif
#ifdef BTN_BASE
		{ BTN_BASE, "base" }, /* joystick */
#endif
#ifdef BTN_BASE2
		{ BTN_BASE2, "base2" }, /* joystick */
#endif
#ifdef BTN_BASE3
		{ BTN_BASE3, "base3" }, /* joystick */
#endif
#ifdef BTN_BASE4
		{ BTN_BASE4, "base4" }, /* joystick */
#endif
#ifdef BTN_BASE5
		{ BTN_BASE5, "base5" }, /* joystick */
#endif
#ifdef BTN_BASE6
		{ BTN_BASE6, "base6" }, /* joystick */
#endif
		{ 0x12c, "extra1" }, /* extra button used incorrectly by some joysticks */
		{ 0x12d, "extra2" }, /* extra button used incorrectly by some joysticks */
		{ 0x12e, "extra3" }, /* extra button used incorrectly by some joysticks */
#ifdef BTN_DEAD
		{ BTN_DEAD, "dead" }, /* not really clear what is it */
#endif
		/* note that the happy name has no meaning */
		/* if not to make "happy" joysticks with many buttons */
#ifdef BTN_TRIGGER_HAPPY1
		{ BTN_TRIGGER_HAPPY1, "happy1" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY2
		{ BTN_TRIGGER_HAPPY2, "happy2" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY3
		{ BTN_TRIGGER_HAPPY3, "happy3" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY4
		{ BTN_TRIGGER_HAPPY4, "happy4" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY5
		{ BTN_TRIGGER_HAPPY5, "happy5" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY6
		{ BTN_TRIGGER_HAPPY6, "happy6" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY7
		{ BTN_TRIGGER_HAPPY7, "happy7" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY8
		{ BTN_TRIGGER_HAPPY8, "happy8" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY9
		{ BTN_TRIGGER_HAPPY9, "happy9" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY10
		{ BTN_TRIGGER_HAPPY10, "happy10" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY11
		{ BTN_TRIGGER_HAPPY11, "happy11" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY12
		{ BTN_TRIGGER_HAPPY12, "happy12" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY13
		{ BTN_TRIGGER_HAPPY13, "happy13" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY14
		{ BTN_TRIGGER_HAPPY14, "happy14" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY15
		{ BTN_TRIGGER_HAPPY15, "happy15" }, /* joystick */
#endif
#ifdef BTN_TRIGGER_HAPPY16
		{ BTN_TRIGGER_HAPPY16, "happy16" }, /* joystick */
#endif
#ifdef BTN_A
		{ BTN_A, "a", JOYB_A }, /* gamepad */
#endif
#ifdef BTN_B
		{ BTN_B, "b", JOYB_B }, /* gamepad */
#endif
#ifdef BTN_C
		{ BTN_C, "c", JOYB_C }, /* gamepad */
#endif
#ifdef BTN_X
		{ BTN_X, "x", JOYB_X }, /* gamepad */
#endif
#ifdef BTN_Y
		{ BTN_Y, "y", JOYB_Y }, /* gamepad */
#endif
#ifdef BTN_Z
		{ BTN_Z, "z", JOYB_Z }, /* gamepad */
#endif
#ifdef BTN_TL
		{ BTN_TL, "tl", JOYB_TL }, /* gamepad (top left) */
#endif
#ifdef BTN_TR
		{ BTN_TR, "tr", JOYB_TR }, /* gamepad (top right) */
#endif
#ifdef BTN_TL2
		{ BTN_TL2, "tl2", JOYB_TL2 }, /* gamepad (top left 2) */
#endif
#ifdef BTN_TR2
		{ BTN_TR2, "tr2", JOYB_TR2 }, /* gamepad (top right 2) */
#endif
#ifdef BTN_SELECT
		{ BTN_SELECT, "select", JOYB_SELECT }, /* gamepad */
#endif
#ifdef BTN_START
		{ BTN_START, "start", JOYB_START }, /* gamepad */
#endif
#ifdef BTN_MODE
		{ BTN_MODE, "mode", JOYB_MODE }, /* gamepad */
#endif
#ifdef BTN_THUMBL
		{ BTN_THUMBL, "thumbl", JOYB_THUMBL }, /* gamepad (thumb left) */
#endif
#ifdef BTN_THUMBR
		{ BTN_THUMBR, "thumbr", JOYB_THUMBR }, /* gamepad (thumb right) */
#endif
#ifdef BTN_PLAY
		{ BTN_PLAY, "play", JOYB_PLAY }, /* gamepad (play) */
#endif
#ifdef BTN_GEAR_DOWN
		{ BTN_GEAR_DOWN, "gear_down", JOYB_GEAR_DOWN }, /* wheel */
#endif
#ifdef BTN_GEAR_UP
		{ BTN_GEAR_UP, "gear_up", JOYB_GEAR_UP }, /* wheel */
#endif
#ifdef BTN_0
		{ BTN_0, "0" }, /* misc */
#endif
#ifdef BTN_1
		{ BTN_1, "1" }, /* misc */
#endif
#ifdef BTN_2
		{ BTN_2, "2" }, /* misc */
#endif
#ifdef BTN_3
		{ BTN_3, "3" }, /* misc */
#endif
#ifdef BTN_4
		{ BTN_4, "4" }, /* misc */
#endif
#ifdef BTN_5
		{ BTN_5, "5" }, /* misc */
#endif
#ifdef BTN_6
		{ BTN_6, "6" }, /* misc */
#endif
#ifdef BTN_7
		{ BTN_7, "7" }, /* misc */
#endif
#ifdef BTN_8
		{ BTN_8, "8" }, /* misc */
#endif
#ifdef BTN_9
		{ BTN_9, "9" }, /* misc */
#endif
#ifdef BTN_LEFT
		{ BTN_LEFT, "left" }, /* ball */
#endif
#ifdef BTN_RIGHT
		{ BTN_RIGHT, "right" }, /* ball */
#endif
#ifdef BTN_MIDDLE
		{ BTN_MIDDLE, "middle" }, /* ball/lightgun first button */
#endif
#ifdef BTN_SIDE
		{ BTN_SIDE, "side" }, /* ball/lightgun second button */
#endif
#ifdef BTN_EXTRA
		{ BTN_EXTRA, "extra" }, /* ball */
#endif
#ifdef BTN_FORWARD
		{ BTN_FORWARD, "forward" }, /* ball */
#endif
#ifdef BTN_BACK
		{ BTN_BACK, "back" } /* ball */
#endif
	};

	/*
	 * The face buttons are named by position, as in SDL and in joverride.py,
	 * with "a" at the bottom, "b" at the right, "x" at the left and "y" at the top,
	 * and not with the labels of the pad. For example, in a SNES pad, "a" is the
	 * button labeled B. The entries are in the order of the buttons reported,
	 * and the first one is the default game button 1.
	 */
	struct override_entry {
		unsigned vendor;
		unsigned product;
		const char* desc;
		unsigned index;
		const char* name;
		int bind;
	} override_map[] = {
		/* QMOX SNES */
		{ 0x0810, 0xe501, "usb gamepad           ", 2, "a", JOYB_A },
		{ 0x0810, 0xe501, "usb gamepad           ", 1, "b", JOYB_B },
		{ 0x0810, 0xe501, "usb gamepad           ", 3, "x", JOYB_X },
		{ 0x0810, 0xe501, "usb gamepad           ", 0, "y", JOYB_Y },
		{ 0x0810, 0xe501, "usb gamepad           ", 4, "tl", JOYB_TL },
		{ 0x0810, 0xe501, "usb gamepad           ", 6, "tr", JOYB_TR },
		{ 0x0810, 0xe501, "usb gamepad           ", 8, "select", JOYB_SELECT },
		{ 0x0810, 0xe501, "usb gamepad           ", 9, "start", JOYB_START },
		/* iNNEXT SNES */
		{ 0x0079, 0x0011, "USB Gamepad ", 2, "a", JOYB_A },
		{ 0x0079, 0x0011, "USB Gamepad ", 1, "b", JOYB_B },
		{ 0x0079, 0x0011, "USB Gamepad ", 3, "x", JOYB_X },
		{ 0x0079, 0x0011, "USB Gamepad ", 0, "y", JOYB_Y },
		{ 0x0079, 0x0011, "USB Gamepad ", 4, "tl", JOYB_TL },
		{ 0x0079, 0x0011, "USB Gamepad ", 5, "tr", JOYB_TR },
		{ 0x0079, 0x0011, "USB Gamepad ", 8, "select", JOYB_SELECT },
		{ 0x0079, 0x0011, "USB Gamepad ", 9, "start", JOYB_START },
		/* 8BITDO SF30 - ANDROID mode (START) */
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 1, "a", JOYB_A },
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 0, "b", JOYB_B },
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 4, "x", JOYB_X },
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 3, "y", JOYB_Y },
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 6, "tl", JOYB_TL },
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 7, "tr", JOYB_TR },
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 10, "select", JOYB_SELECT },
		{ 0x2dc8, 0x2830, "8Bitdo SFC30 GamePad", 11, "start", JOYB_START },
		/* 8BITDO SF30 - PC mode (START+X) */
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 0, "a", JOYB_A },
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 1, "b", JOYB_B },
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 2, "x", JOYB_X },
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 3, "y", JOYB_Y },
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 4, "tl", JOYB_TL },
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 5, "tr", JOYB_TR },
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 6, "select", JOYB_SELECT },
		{ 0x045e, 0x02e0, "8Bitdo SFC30 GamePad(x)", 7, "start", JOYB_START },
		/* 8BITDO SF30 - MAC mode (START+A) */
		/* ... listed as "Wireless Controller" as "input-gaming", but do not show in joystick */
		/* 8BITDO SF30 - SWITCH mode (START+Y) */
		/* 0x57e, 0x2007, ""Pro Controller" - No input is working (need firmare update ?) */
		/* 8Bitdo SF30 Pro - SWITCH mode (START+Y), 8Bitdo N30 Pro - SWITCH mode (POWER+Y) */
		{ 0x057e, 0x2009, "Pro Controller", 0, "a", JOYB_A },
		{ 0x057e, 0x2009, "Pro Controller", 1, "b", JOYB_B },
		{ 0x057e, 0x2009, "Pro Controller", 2, "x", JOYB_X },
		{ 0x057e, 0x2009, "Pro Controller", 3, "y", JOYB_Y },
		{ 0x057e, 0x2009, "Pro Controller", 4, "tl", JOYB_TL },
		{ 0x057e, 0x2009, "Pro Controller", 5, "tr", JOYB_TR },
		{ 0x057e, 0x2009, "Pro Controller", 6, "tl2", JOYB_TL2 },
		{ 0x057e, 0x2009, "Pro Controller", 7, "tr2", JOYB_TR2 },
		{ 0x057e, 0x2009, "Pro Controller", 8, "select", JOYB_SELECT },
		{ 0x057e, 0x2009, "Pro Controller", 9, "start", JOYB_START },
		/* 8Bitdo SF30 Pro - ANDROID (START+B) */
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 1, "a", JOYB_A },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 0, "b", JOYB_B },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 4, "x", JOYB_X },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 3, "y", JOYB_Y },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 6, "tl", JOYB_TL },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 7, "tr", JOYB_TR },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 8, "tl2", JOYB_TL2 },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 9, "tr2", JOYB_TR2 },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 10, "select", JOYB_SELECT },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 11, "start", JOYB_START },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 2, "mode", JOYB_MODE },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 13, "thumbl", JOYB_THUMBL },
		{ 0x2dc8, 0x6100, "8Bitdo SF30 Pro", 14, "thumbr", JOYB_THUMBR },
		/* 8Bitdo SF30 Pro - PC mode (START+Y) */
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 0, "a", JOYB_A },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 1, "b", JOYB_B },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 2, "x", JOYB_X },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 3, "y", JOYB_Y },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 4, "tl", JOYB_TL },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 5, "tr", JOYB_TR },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 6, "select", JOYB_SELECT },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 7, "start", JOYB_START },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 8, "thumbl", JOYB_THUMBL },
		{ 0x045e, 0x02e0, "8Bitdo SF30 Pro", 9, "thumbr", JOYB_THUMBR },
		/* 8Bitdo SF30 Pro - MAC mode (START+A) */
		/* ... listed as "Wireless Controller" as "input-gaming", but do not show in joystick */
		/* 8Bitdo N30 Pro - ANDROID mode (POWER) */
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 1, "a", JOYB_A },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 0, "b", JOYB_B },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 4, "x", JOYB_X },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 3, "y", JOYB_Y },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 6, "tl", JOYB_TL },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 7, "tr", JOYB_TR },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 8, "tl2", JOYB_TL2 },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 9, "tr2", JOYB_TR2 },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 10, "select", JOYB_SELECT },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 11, "start", JOYB_START },
		{ 0x2dc8, 0x3820, "8Bitdo NES30 Pro", 2, "mode", JOYB_MODE },
		/* 8Bitdo N30 Pro - PC mode (POWER+X) */
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 0, "a", JOYB_A },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 1, "b", JOYB_B },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 2, "x", JOYB_X },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 3, "y", JOYB_Y },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 4, "tl", JOYB_TL },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 5, "tr", JOYB_TR },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 6, "select", JOYB_SELECT },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 7, "start", JOYB_START },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 8, "thumbl", JOYB_THUMBL },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 9, "thumbr", JOYB_THUMBR },
		{ 0x045e, 0x02e0, "8Bitdo NES30 Pro(x)", 10, "mode", JOYB_MODE },
		/* 8Bitdo N30 Pro - MAC mode (POWER+A) */
		/* ... listed as "Wireless Controller" as "input-gaming", but do not show in joystick */

/*
 * Include libretro definitions from:
 * https://github.com/libretro/retroarch-joypad-autoconfig/udev
 * and converted with joverride.py.
 *
 * The converted face buttons are named by position, as in SDL, with "a"
 * at the bottom, "b" at the right, "x" at the left and "y" at the top,
 * and not with the SNES names of the libretro RetroPad.
 */
#include "joverride.dat"
	};

	/* WARNING: It must be syncronized with the list in event.c */
	struct stick_entry {
		struct axe_entry {
			int code;
			const char* name;
		} axe_map[7];
		const char* name;
	} stick_map[] = {
		{ { { ABS_X, "x" }, { ABS_Y, "y" }, { ABS_Z, "z" }, { ABS_RX, "rx" }, { ABS_RY, "ry" }, { ABS_RZ, "rz" }, { ABS_UNASSIGNED, 0 } }, "stick" },
#ifdef ABS_GAS
		{ { { ABS_GAS, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "gas" }, /* IT:acceleratore */
#endif
#ifdef ABS_BRAKE
		{ { { ABS_BRAKE, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "brake" }, /* IT:freno */
#endif
#ifdef ABS_WHEEL
		{ { { ABS_WHEEL, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "wheel" }, /* IT:volante */
#endif
#ifdef ABS_HAT0X
		{ { { ABS_HAT0X, "x" }, { ABS_HAT0Y, "y" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "hat" }, /* IT:mini joystick digitale */
#endif
#ifdef ABS_HAT1X
		{ { { ABS_HAT1X, "x" }, { ABS_HAT1Y, "y" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "hat2" },
#endif
#ifdef ABS_HAT2X
		{ { { ABS_HAT2X, "x" }, { ABS_HAT2Y, "y" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "hat3" },
#endif
#ifdef ABS_HAT3X
		{ { { ABS_HAT3X, "x" }, { ABS_HAT3Y, "y" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "hat4" },
#endif
#ifdef ABS_THROTTLE
		{ { { ABS_THROTTLE, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "throttle" },
#endif
#ifdef ABS_RUDDER
		{ { { ABS_RUDDER, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "rudder" }, /* IT:timone */
#endif
		/* { { { ABS_PRESSURE, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "pressure" }, */ /* tablet */
		/* { { { ABS_DISTANCE, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "distance" }, */ /* tablet */
		/* { { { ABS_TILT_X, "x" }, { ABS_TILT_Y, "y" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "tilt" }, */ /* tablet */
		/* { { { ABS_VOLUME, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "volume" }, */ /* not an action control */
#ifdef ABS_MISC
		{ { { ABS_MISC, "mono" }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 }, { ABS_UNASSIGNED, 0 } }, "misc" }
#endif
	};

	struct rel_entry {
		int code;
		const char* name;
	} rel_map[] = {
#ifdef REL_X
		{ REL_X, "x" },
#endif
#ifdef REL_Y
		{ REL_Y, "y" },
#endif
#ifdef REL_Z
		{ REL_Z, "z" },
#endif
#ifdef REL_WHEEL
		{ REL_WHEEL, "wheel" }, /* (IT: rotella del mouse verticale) */
#endif
#ifdef REL_HWHEEL
		{ REL_HWHEEL, "hwheel" }, /* (IT: rotella del mouse orizzontale) */
#endif
#ifdef REL_DIAL
		{ REL_DIAL, "dial" }, /* (IT: manopola che gira) */
#endif
#ifdef REL_MISC
		{ REL_MISC, "misc" }
#endif
	};

	item->f = f;
	item->mapped = 0;

#ifdef USE_ACTLABS_HACK
	item->actlabs_hack_enable = 0;
#endif

	memset(key_bitmask, 0, sizeof(key_bitmask));
	if (event_test_bit(EV_KEY, item->evtype_bitmask)) {
		if (ioctl(f, EVIOCGBIT(EV_KEY, sizeof(key_bitmask)), key_bitmask) < 0) {
			log_std(("event: error in ioctl(EVIOCGBIT(EV_KEY,%d))\n", (int)KEY_MAX));
			return -1;
		}
	}

	for (i = 0; i < JOYB_MAX; ++i)
		item->bind_map[i] = -1;

	/* check if there is an override */
	override_begin = 0;
	override_end = 0;
	for (i = 0; i < sizeof(override_map) / sizeof(override_map[0]); ++i) {
		if (override_map[i].vendor != item->vendor
			|| override_map[i].product != item->product
			|| strcmp(override_map[i].desc, item->desc) != 0
		) {
			if (override_begin != override_end)
				break;
		} else {
			if (override_begin == override_end)
				override_begin = i;
			override_end = i + 1;
		}
	}

	if (override_begin != override_end) {
		log_std(("event: override %04x:%04x '%s' %u %u\n", item->vendor, item->product, item->desc, override_begin, override_end));

		/*
		 * Iterate over all possible buttons
		 *
		 * Start from BTN_MISC like libretro to be compatible with its mapping:
		 * See: https://github.com/libretro/RetroArch/blob/master/input/drivers_joypad/udev_joypad.c
		 */
		unsigned index = 0;
		item->button_mac = 0;
		for (i = BTN_MISC; i < KEY_MAX; ++i) {
			if (event_test_bit(i, key_bitmask)) {
				unsigned j;

				/* search for the override */
				for (j = override_begin; j < override_end; ++j) {
					if (override_map[j].index != index)
						continue;
					break;
				}

				/* if found, map the button */
				if (j < override_end) {
					const char* name = override_map[j].name;
					int bind = override_map[j].bind;

					item->button_map[item->button_mac].code = i;
					item->button_map[item->button_mac].state = 0;
					item->button_map[item->button_mac].sort_order = j;
					item->button_map[item->button_mac].revbind = bind;

					sncpy(item->button_map[item->button_mac].name, sizeof(item->button_map[item->button_mac].name), name);

					++item->button_mac;
					if (item->button_mac >= EVENT_JOYSTICK_BUTTON_MAX)
						break;
				}

				/* increment the index even if the button is unused */
				++index;
			}
		}

		/* sort the button in the defined order */
		qsort(item->button_map, item->button_mac, sizeof(item->button_map[0]), button_compare);

		/* after sorting add the binding */
		for (i = 0; i < item->button_mac; ++i) {
			item->bind_map[item->button_map[i].revbind] = i;
			item->bind_map[i] = i;
		}
	} else {
		/* iterate only over recognized buttons */
		item->button_mac = 0;
		for (i = 0; i < sizeof(button_map) / sizeof(button_map[0]); ++i) {
			if (event_test_bit(button_map[i].code, key_bitmask)) {
				unsigned j;
				const char* name = button_map[i].name;
				int bind = button_map[i].bind;
				int has_device = 0;

				item->button_map[item->button_mac].code = button_map[i].code;
				item->button_map[item->button_mac].state = 0;
				item->button_map[item->button_mac].sort_order = i;

				sncpy(item->button_map[item->button_mac].name, sizeof(item->button_map[item->button_mac].name), name);
				if (bind) {
					item->bind_map[bind] = item->button_mac;
					item->button_map[item->button_mac].revbind = bind;
				} else {
					item->button_map[item->button_mac].revbind = -1;
				}

				item->bind_map[item->button_mac] = item->button_mac;
				++item->button_mac;

				if (item->button_mac >= EVENT_JOYSTICK_BUTTON_MAX)
					break;
			}
		}
	}

	memset(abs_bitmask, 0, sizeof(abs_bitmask));
	if (event_test_bit(EV_ABS, item->evtype_bitmask)) {
		if (ioctl(f, EVIOCGBIT(EV_ABS, sizeof(abs_bitmask)), abs_bitmask) < 0) {
			log_std(("event: error in ioctl(EVIOCGBIT(EV_ABS,%d))\n", (int)ABS_MAX));
			return -1;
		}
	}

	item->stick_mac = 0;
	for (i = 0; i < sizeof(stick_map) / sizeof(stick_map[0]); ++i) {
		if (item->stick_mac < EVENT_JOYSTICK_STICK_MAX) {
			unsigned j;
			struct joystick_stick_context* stick = item->stick_map + item->stick_mac;

			stick->axe_mac = 0;
			sncpy(stick->name, sizeof(stick->name), stick_map[i].name);

			for (j = 0; stick_map[i].axe_map[j].code != ABS_UNASSIGNED; ++j) {
				int code = stick_map[i].axe_map[j].code;
				if (event_test_bit(code, abs_bitmask)) {
					if (stick->axe_mac < EVENT_JOYSTICK_AXE_MAX) {
						struct joystick_axe_context* axe = stick->axe_map + stick->axe_mac;
						int features[5];

						axe->code = code;

						sncpy(axe->name, sizeof(axe->name), stick_map[i].axe_map[j].name);

						/* the Z and RZ axes are triggers only on gamepads, as on joysticks they */
						/* are usually centered axes, like the stick twist or the throttle */
						axe->trigger = 0;
#ifdef ABS_GAS
						if (code == ABS_GAS)
							axe->trigger = 1;
#endif
#ifdef ABS_BRAKE
						if (code == ABS_BRAKE)
							axe->trigger = 1;
#endif
						if ((code == ABS_Z || code == ABS_RZ) && event_test_bit(BTN_GAMEPAD, key_bitmask))
							axe->trigger = 1;

						memset(features, 0, sizeof(features));
						if (ioctl(f, EVIOCGABS(code), features) < 0) {
							axe->min = 0;
							axe->max = 0;
							axe->fuzz = 0;
							axe->flat = 0;
							axe->digit_low = -32;
							axe->digit_high = 32;
							axe->value = 0;
							axe->value_adj = 0;
						} else {
							int middle = (features[1] + features[2]) / 2;
							int size = features[2] - features[1];
							int flat = features[4];
							axe->min = features[1];
							axe->max = features[2];
							axe->fuzz = features[3];
							axe->flat = features[4];
							axe->digit_low = middle - flat - (size - flat) / 8;
							axe->digit_high = middle + flat + (size - flat) / 8;
							/* start from the current position reported by the device and not from the middle, */
							/* as axes resting at an extreme, like gamepad triggers, would read as half pressed */
							/* until their first movement */
							joystickb_event_axe_set(axe, features[0]);
						}

						++stick->axe_mac;
					}
				}
			}

			/* save the stick only if it hash some axes */
			if (stick->axe_mac)
				++item->stick_mac;
		}
	}

	joystickb_event_guid_log(item);

	/* the mapping database, if it has the device, replaces the buttons and sticks set before */
	if (db)
		joystickb_event_mapping_setup(item, f, db, key_bitmask, abs_bitmask);

	memset(rel_bitmask, 0, sizeof(rel_bitmask));
	if (event_test_bit(EV_REL, item->evtype_bitmask)) {
		if (ioctl(f, EVIOCGBIT(EV_REL, sizeof(rel_bitmask)), rel_bitmask) < 0) {
			log_std(("event: error in ioctl(EVIOCGBIT(EV_REL,%d))\n", (int)REL_MAX));
			return -1;
		}
	}

	item->rel_mac = 0;
	for (i = 0; i < sizeof(rel_map) / sizeof(rel_map[0]); ++i) {
		if (event_test_bit(rel_map[i].code, rel_bitmask)) {
			if (item->rel_mac < EVENT_JOYSTICK_REL_MAX) {
				item->rel_map[item->rel_mac].code = rel_map[i].code;
				item->rel_map[item->rel_mac].value = 0;
				sncpy(item->rel_map[item->rel_mac].name, sizeof(item->rel_map[item->rel_mac].name), rel_map[i].name);
				++item->rel_mac;
			}
		}
	}

	return 0;
}

adv_error joystickb_event_init(int joystickb_id)
{
	unsigned i;
	adv_bool eacces = 0;
	struct event_location map[EVENT_JOYSTICK_DEVICE_MAX];
	unsigned mac;
	const char* mapping;
	char* db;

	log_std(("josytickb:event: joystickb_event_init(id:%d)\n", joystickb_id));

	log_std(("joystickb:event: opening joystick from 0 to %d\n", EVENT_JOYSTICK_DEVICE_MAX));

	event_state.counter = 0;

	mac = event_locate(map, EVENT_JOYSTICK_DEVICE_MAX, "event", &eacces);

	/* without the database the devices are recognized with the internal one */
	db = 0;
	mapping = joystickb_mapping_get();
	if (mapping) {
		unsigned count;
		db = joystickb_event_mapping_load(mapping, &count);
		if (!db)
			log_std(("joystickb:event: failed to load the gamepad mapping database '%s'\n", mapping));
		else
			log_std(("joystickb:event: loaded %u gamepad mappings from '%s'\n", count, mapping));
	}

	event_state.mac = 0;
	for (i = 0; i < mac; ++i) {
		int f;
		struct joystick_item_context* item = &event_state.map[event_state.mac];

		if (event_state.mac >= EVENT_JOYSTICK_MAX)
			continue;

		f = event_open(map[i].file, item->evtype_bitmask, sizeof(item->evtype_bitmask));
		if (f == -1) {
			if (errno == EACCES) {
				eacces = 1;
			}
			continue;
		}

		if (!event_is_joystick(f, item->evtype_bitmask)) {
			log_std(("joystickb:event: not a joystick on device %s\n", map[i].file));
			event_close(f);
			continue;
		}

		sncpy(item->desc, sizeof(item->desc), map[i].desc);
		item->vendor = map[i].vendor;
		item->product = map[i].product;
		item->version = map[i].version;
		item->bus = map[i].bus;

		if (joystickb_setup(item, f, db) != 0) {
			event_close(f);
			continue;
		}

		++event_state.mac;
	}

	/* the database is used only to setup the devices */
	free(db);

	if (!event_state.mac) {
		if (eacces)
			error_set("No joystick found. Check the /dev/input/event* permissions.\n");
		else
			error_set("No joystick found.\n");
		return -1;
	}

	return 0;
}

void joystickb_event_done(void)
{
	unsigned i;

	log_std(("josytickb:event: joystickb_event_done()\n"));

	for (i = 0; i < event_state.mac; ++i)
		event_close(event_state.map[i].f);
	event_state.mac = 0;
}

unsigned joystickb_event_count_get(void)
{
	log_debug(("joystickb:event: joystickb_event_count_get()\n"));

	return event_state.mac;
}

int joystickb_event_device_name_get(unsigned joystick, char* name)
{
	log_debug(("joystickb:event: joystickb_device_event_name_get(%u)\n", joystick));

	if (event_state.map[joystick].vendor == 0)
		return -1;

	snprintf(name, DEVICE_NAME_MAX, "%04x_%04x", event_state.map[joystick].vendor, event_state.map[joystick].product);

	return 0;
}

int joystickb_event_device_desc_get(unsigned joystick, char* desc)
{
	log_debug(("joystickb:event: joystickb_device_event_desc_get(%u)\n", joystick));

	if (event_state.map[joystick].desc[0] == 0)
		return -1;

	sncpy(desc, DEVICE_NAME_MAX, event_state.map[joystick].desc);

	return 0;
}

unsigned joystickb_event_stick_count_get(unsigned joystick)
{
	log_debug(("joystickb:event: joystickb_event_stick_count_get()\n"));

	return event_state.map[joystick].stick_mac;
}

unsigned joystickb_event_stick_axe_count_get(unsigned joystick, unsigned stick)
{
	log_debug(("joystickb:event: joystickb_event_stick_axe_count_get()\n"));

	return event_state.map[joystick].stick_map[stick].axe_mac;
}

const char* joystickb_event_stick_name_get(unsigned joystick, unsigned stick)
{
	log_debug(("joystickb:event: joystickb_event_stick_name_get()\n"));

	return event_state.map[joystick].stick_map[stick].name;
}

const char* joystickb_event_stick_axe_name_get(unsigned joystick, unsigned stick, unsigned axe)
{
	log_debug(("joystickb:event: joystickb_event_stick_axe_name_get()\n"));

	return event_state.map[joystick].stick_map[stick].axe_map[axe].name;
}

adv_bool joystickb_event_stick_axe_trigger_get(unsigned joystick, unsigned stick, unsigned axe)
{
	log_debug(("joystickb:event: joystickb_event_stick_axe_trigger_get()\n"));

	return event_state.map[joystick].stick_map[stick].axe_map[axe].trigger;
}

unsigned joystickb_event_stick_axe_digital_get(unsigned joystick, unsigned stick, unsigned axe, unsigned d)
{
	int r;
	log_debug(("joystickb:event: joystickb_event_stick_axe_digital_get()\n"));

	r = event_state.map[joystick].stick_map[stick].axe_map[axe].value;
	if (d)
		return r < event_state.map[joystick].stick_map[stick].axe_map[axe].digit_low;
	else
		return r > event_state.map[joystick].stick_map[stick].axe_map[axe].digit_high;
}

int joystickb_event_stick_axe_analog_get(unsigned joystick, unsigned stick, unsigned axe)
{
	int r;
	log_debug(("joystickb:event: joystickb_event_stick_axe_analog_get()\n"));

#ifdef USE_ACTLABS_HACK
	if (stick == 0
		&& axe < 2
		&& event_state.map[joystick].actlabs_hack_enable) {
		return -JOYSTICK_DRIVER_BASE;
	}
#endif

	r = event_state.map[joystick].stick_map[stick].axe_map[axe].value_adj;

	return r;
}

unsigned joystickb_event_button_count_get(unsigned joystick)
{
	log_debug(("joystickb:event: joystickb_event_button_count_get()\n"));

	return event_state.map[joystick].button_mac;
}

const char* joystickb_event_button_name_get(unsigned joystick, unsigned button)
{
	log_debug(("joystickb:event: joystickb_event_button_name_get()\n"));

	return event_state.map[joystick].button_map[button].name;
}

unsigned joystickb_event_button_get(unsigned joystick, unsigned button)
{
	log_debug(("joystickb:event: joystickb_event_button_get()\n"));

#ifdef USE_ACTLABS_HACK
	if (button == 0
		&& event_state.map[joystick].actlabs_hack_enable
		&& event_state.counter >= event_state.map[joystick].actlabs_hack_counter + ACTLABS_FRAME_DELAY) {
		/* delay at least ACTLABS_FRAME_DELAY poll call before enabling the fake button */
		/* otherwise some games cannot detect the gun movement in time to recognize the shot out-of-screen */
		return 1;
	}

	if (button == 1
		&& event_state.map[joystick].actlabs_hack_enable) {
		return 0;
	}
#endif

	return event_state.map[joystick].button_map[button].state != 0;
}

unsigned joystickb_event_rel_count_get(unsigned joystick)
{
	log_debug(("joystickb:event: joystickb_event_rel_count_get()\n"));

	return event_state.map[joystick].rel_mac;
}

const char* joystickb_event_rel_name_get(unsigned joystick, unsigned rel)
{
	log_debug(("joystickb:event: joystickb_event_button_rel_get()\n"));

	return event_state.map[joystick].rel_map[rel].name;
}

int joystickb_event_rel_get(unsigned joystick, unsigned rel)
{
	int r;

	log_debug(("joystickb:event: joystickb_event_rel_get()\n"));

	r = event_state.map[joystick].rel_map[rel].value;
	event_state.map[joystick].rel_map[rel].value = 0;

	return r;
}

int joystickb_event_bind(unsigned joystick, unsigned code)
{
	log_debug(("joystickb:event: joystickb_event_bind_map()\n"));

	return event_state.map[joystick].bind_map[code];
}

int joystickb_event_revbind(unsigned joystick, unsigned button)
{
	log_debug(("joystickb:event: joystickb_event_revbind()\n"));

	return event_state.map[joystick].button_map[button].revbind;
}

int joystickb_event_poll(void)
{
	unsigned i;
	int type, code, value;
	int error = 0;

	log_debug(("joystickb:event: joystickb_event_poll()\n"));

	++event_state.counter;

	for (i = 0; i < event_state.mac; ++i) {
		struct joystick_item_context* item = event_state.map + i;
		int ret;
		adv_bool changed = 0;
		while ((ret = event_read(item->f, &type, &code, &value)) == 1) {

			if (type == EV_KEY) {
				unsigned j;

				log_debug(("joystickb:event: read type %d (key), code %d, value %d\n", type, code, value));

				if (item->mapped && code >= 0 && code <= KEY_MAX) {
					if (value)
						item->key_state[code / 8] |= 1 << (code % 8);
					else
						item->key_state[code / 8] &= ~(1 << (code % 8));
					changed = 1;
				}

				for (j = 0; j < item->button_mac; ++j) {
					if (code == item->button_map[j].code) {
						item->button_map[j].state = value != 0;
						break;
					}
				}
#ifdef USE_ACTLABS_HACK
				/* recogize the special button and enable the hack */
				if (item->vendor == ACTLABS_VENDOR
					&& (item->product == ACTLABS_DEVICE_1 || item->product == ACTLABS_DEVICE_2)
					&& code == ACTLABS_BUTTON) {
					if (value) {
						item->actlabs_hack_enable = 1;
						item->actlabs_hack_counter = event_state.counter;
					} else {
						item->actlabs_hack_enable = 0;
					}
				}
#endif
			} else if (type == EV_REL) {
				unsigned j;

				log_debug(("joystickb:event: read type %d (rel), code %d, value %d\n", type, code, value));

				for (j = 0; j < item->rel_mac; ++j) {
					if (code == item->rel_map[j].code) {
						item->rel_map[j].value += value;
						break;
					}
				}
			} else if (type == EV_ABS) {

				log_debug(("joystickb:event: read type %d (abs), code %d, value %d\n", type, code, value));

				if (item->mapped && code >= 0 && code <= ABS_MAX) {
					item->abs_info[code].value = value;
					changed = 1;
				}

				unsigned j;
				for (j = 0; j < item->stick_mac; ++j) {
					unsigned k;
					struct joystick_stick_context* stick = item->stick_map + j;
					for (k = 0; k < stick->axe_mac; ++k) {
						struct joystick_axe_context* axe = stick->axe_map + k;
						if (code == axe->code)
							joystickb_event_axe_set(axe, value);
					}
				}
			} else {
				log_debug(("joystickb:event: read type %d (unknown), code %d, value %d\n", type, code, value));
			}
		}

		/* the state of the mapped controls depends on more raw controls, update it once */
		if (changed)
			joystickb_event_mapping_update(item);

		/* keep track of any error */
		if (ret < 0)
			error = -1;
	}

	return error;
}

unsigned joystickb_event_flags(void)
{
	return 0;
}

adv_error joystickb_event_load(adv_conf* context)
{
	return 0;
}

void joystickb_event_reg(adv_conf* context)
{
}

/***************************************************************************/
/* Driver */

joystickb_driver joystickb_event_driver = {
	"event",
	DEVICE,
	joystickb_event_load,
	joystickb_event_reg,
	joystickb_event_init,
	joystickb_event_done,
	0,
	0,
	joystickb_event_flags,
	joystickb_event_count_get,
	joystickb_event_stick_count_get,
	joystickb_event_stick_axe_count_get,
	joystickb_event_stick_name_get,
	joystickb_event_stick_axe_name_get,
	joystickb_event_stick_axe_digital_get,
	joystickb_event_stick_axe_analog_get,
	joystickb_event_button_count_get,
	joystickb_event_button_name_get,
	joystickb_event_button_get,
	joystickb_event_rel_count_get,
	joystickb_event_rel_name_get,
	joystickb_event_rel_get,
	0,
	0,
	joystickb_event_poll,
	joystickb_event_device_name_get,
	joystickb_event_device_desc_get,
	joystickb_event_bind,
	joystickb_event_revbind,
	joystickb_event_stick_axe_trigger_get
};

