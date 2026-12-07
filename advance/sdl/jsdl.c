/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2002, 2003 Andrea Mazzoleni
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

#if HAVE_CONFIG_H
#include <config.h>
#endif

#include "portable.h"

#include "jsdl.h"
#include "log.h"
#include "error.h"
#include "snstring.h"

#include "ossdl.h"

#include "SDL.h"

/***************************************************************************/
/* SDL2 compatibility */

/**
 * The driver is written with the SDL3 names, mapped here to the SDL2 ones.
 * The numeric values of the gamepad buttons and axes are the same in both versions.
 * In SDL2 the device id is the device index, in SDL3 it's the instance id.
 */
#if SDL_MAJOR_VERSION == 2
#define SDL_Gamepad                       SDL_GameController
#define SDL_INIT_GAMEPAD                  SDL_INIT_GAMECONTROLLER
#define SDL_IsGamepad                     SDL_IsGameController
#define SDL_OpenGamepad                   SDL_GameControllerOpen
#define SDL_CloseGamepad                  SDL_GameControllerClose
#define SDL_GetGamepadJoystick            SDL_GameControllerGetJoystick
#define SDL_GetGamepadButton              SDL_GameControllerGetButton
#define SDL_GetGamepadAxis                SDL_GameControllerGetAxis
#define SDL_OpenJoystick                  SDL_JoystickOpen
#define SDL_CloseJoystick                 SDL_JoystickClose
#define SDL_JoystickConnected             SDL_JoystickGetAttached
#define SDL_UpdateJoysticks               SDL_JoystickUpdate
#define SDL_GetJoystickName               SDL_JoystickName
#define SDL_GetJoystickVendor             SDL_JoystickGetVendor
#define SDL_GetJoystickProduct            SDL_JoystickGetProduct
#define SDL_GetNumJoystickAxes            SDL_JoystickNumAxes
#define SDL_GetNumJoystickButtons         SDL_JoystickNumButtons
#define SDL_GetNumJoystickHats            SDL_JoystickNumHats
#define SDL_GetNumJoystickBalls           SDL_JoystickNumBalls
#define SDL_GetJoystickAxis               SDL_JoystickGetAxis
#define SDL_GetJoystickButton             SDL_JoystickGetButton
#define SDL_GetJoystickHat                SDL_JoystickGetHat
#define SDL_GetJoystickBall               SDL_JoystickGetBall
#define SDL_GetJoystickAxisInitialState   SDL_JoystickGetAxisInitialState
#define SDL_GetGamepadMapping             SDL_GameControllerMapping
#define SDL_AddGamepadMappingsFromFile    SDL_GameControllerAddMappingsFromFile
#define SDL_GAMEPAD_BUTTON_SOUTH          SDL_CONTROLLER_BUTTON_A
#define SDL_GAMEPAD_BUTTON_EAST           SDL_CONTROLLER_BUTTON_B
#define SDL_GAMEPAD_BUTTON_WEST           SDL_CONTROLLER_BUTTON_X
#define SDL_GAMEPAD_BUTTON_NORTH          SDL_CONTROLLER_BUTTON_Y
#define SDL_GAMEPAD_BUTTON_BACK           SDL_CONTROLLER_BUTTON_BACK
#define SDL_GAMEPAD_BUTTON_GUIDE          SDL_CONTROLLER_BUTTON_GUIDE
#define SDL_GAMEPAD_BUTTON_START          SDL_CONTROLLER_BUTTON_START
#define SDL_GAMEPAD_BUTTON_LEFT_STICK     SDL_CONTROLLER_BUTTON_LEFTSTICK
#define SDL_GAMEPAD_BUTTON_RIGHT_STICK    SDL_CONTROLLER_BUTTON_RIGHTSTICK
#define SDL_GAMEPAD_BUTTON_LEFT_SHOULDER  SDL_CONTROLLER_BUTTON_LEFTSHOULDER
#define SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER SDL_CONTROLLER_BUTTON_RIGHTSHOULDER
#define SDL_GAMEPAD_BUTTON_DPAD_UP        SDL_CONTROLLER_BUTTON_DPAD_UP
#define SDL_GAMEPAD_BUTTON_DPAD_DOWN      SDL_CONTROLLER_BUTTON_DPAD_DOWN
#define SDL_GAMEPAD_BUTTON_DPAD_LEFT      SDL_CONTROLLER_BUTTON_DPAD_LEFT
#define SDL_GAMEPAD_BUTTON_DPAD_RIGHT     SDL_CONTROLLER_BUTTON_DPAD_RIGHT
#define SDL_GAMEPAD_BUTTON_MISC1          SDL_CONTROLLER_BUTTON_MISC1
#define SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1  SDL_CONTROLLER_BUTTON_PADDLE1
#define SDL_GAMEPAD_BUTTON_LEFT_PADDLE1   SDL_CONTROLLER_BUTTON_PADDLE2
#define SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2  SDL_CONTROLLER_BUTTON_PADDLE3
#define SDL_GAMEPAD_BUTTON_LEFT_PADDLE2   SDL_CONTROLLER_BUTTON_PADDLE4
#define SDL_GAMEPAD_BUTTON_TOUCHPAD       SDL_CONTROLLER_BUTTON_TOUCHPAD
#define SDL_GAMEPAD_BUTTON_COUNT          SDL_CONTROLLER_BUTTON_MAX
#define SDL_GAMEPAD_AXIS_LEFTX            SDL_CONTROLLER_AXIS_LEFTX
#define SDL_GAMEPAD_AXIS_LEFTY            SDL_CONTROLLER_AXIS_LEFTY
#define SDL_GAMEPAD_AXIS_RIGHTX           SDL_CONTROLLER_AXIS_RIGHTX
#define SDL_GAMEPAD_AXIS_RIGHTY           SDL_CONTROLLER_AXIS_RIGHTY
#define SDL_GAMEPAD_AXIS_LEFT_TRIGGER     SDL_CONTROLLER_AXIS_TRIGGERLEFT
#define SDL_GAMEPAD_AXIS_RIGHT_TRIGGER    SDL_CONTROLLER_AXIS_TRIGGERRIGHT
#define SDL_GAMEPAD_AXIS_COUNT            SDL_CONTROLLER_AXIS_MAX
#endif

/***************************************************************************/
/* State */

#define SDL_JOYSTICK_MAX        8  /**< Max number of joysticks */
#define SDL_JOYSTICK_BUTTON_MAX 64 /**< Max number of buttons of a joystick */
#define SDL_JOYSTICK_STICK_MAX  8  /**< Max number of sticks of a joystick */
#define SDL_JOYSTICK_AXE_MAX    8  /**< Max number of axes of a stick */
#define SDL_JOYSTICK_REL_MAX    8  /**< Max number of relative axes of a joystick */
#define SDL_JOYSTICK_NAME_MAX   16 /**< Max length of a control name */

/** Sources of the state of a control */
enum joystick_source {
	SOURCE_JOY_BUTTON,  /**< Joystick button. */
	SOURCE_JOY_AXE,     /**< Joystick axe. */
	SOURCE_JOY_HAT_X,   /**< Horizontal direction of a joystick hat. */
	SOURCE_JOY_HAT_Y,   /**< Vertical direction of a joystick hat. */
	SOURCE_PAD_BUTTON,  /**< Gamepad button. */
	SOURCE_PAD_AXE,     /**< Gamepad axe. */
	SOURCE_PAD_TRIGGER, /**< Gamepad trigger axe used as a button. */
	SOURCE_PAD_DPAD_X,  /**< Horizontal direction of the gamepad dpad. */
	SOURCE_PAD_DPAD_Y   /**< Vertical direction of the gamepad dpad. */
};

struct joystick_button_context {
	enum joystick_source source;
	int index; /**< Index of the button, axe or hat in the source. */
	int revbind;
	adv_bool state;
	char name[SDL_JOYSTICK_NAME_MAX];
};

struct joystick_axe_context {
	enum joystick_source source;
	int index; /**< Index of the axe or hat in the source. */
	int min;
	int max;
	int value_adj;    /**< Value adjusted in range -JOYSTICK_DRIVER_BASE, JOYSTICK_DRIVER_BASE. */
	adv_bool trigger; /**< If the axe rests at its minimum and increases when pressed. */
	char name[SDL_JOYSTICK_NAME_MAX];
};

struct joystick_stick_context {
	unsigned axe_mac;
	struct joystick_axe_context axe_map[SDL_JOYSTICK_AXE_MAX];
	char name[SDL_JOYSTICK_NAME_MAX];
};

struct joystick_rel_context {
	int value;
	char name[SDL_JOYSTICK_NAME_MAX];
};

struct joystick_item_context {
	SDL_Joystick* joystick;
	SDL_Gamepad* gamepad; /**< Gamepad interface, or 0 if the device isn't recognized as a gamepad. */
	char desc[DEVICE_NAME_MAX];
	unsigned vendor;
	unsigned product;
	unsigned stick_mac;
	struct joystick_stick_context stick_map[SDL_JOYSTICK_STICK_MAX];
	unsigned button_mac;
	struct joystick_button_context button_map[SDL_JOYSTICK_BUTTON_MAX];
	unsigned ball_mac; /**< Number of balls. Each ball is reported as two consecutive relative axes. */
	unsigned rel_mac;
	struct joystick_rel_context rel_map[SDL_JOYSTICK_REL_MAX];
	int bind_map[JOYB_MAX];
};

struct joystickb_sdl_context {
	unsigned mac; /**< Number of joysticks active */
	struct joystick_item_context map[SDL_JOYSTICK_MAX];
};

static struct joystickb_sdl_context sdl_state;

static adv_device DEVICE[] = {
	{ "auto", -1, "SDL joystick" },
	{ 0, 0, 0 }
};

/***************************************************************************/
/* Setup */

static void joystickb_sdl_button_add(struct joystick_item_context* item, enum joystick_source source, int index, const char* name, int bind)
{
	struct joystick_button_context* button;

	if (item->button_mac >= SDL_JOYSTICK_BUTTON_MAX)
		return;

	button = item->button_map + item->button_mac;
	button->source = source;
	button->index = index;
	button->state = 0;
	button->revbind = bind;
	sncpy(button->name, sizeof(button->name), name);

	/* the ordinal code is always mapped, the named code only if present */
	item->bind_map[item->button_mac] = item->button_mac;
	if (bind >= 0)
		item->bind_map[bind] = item->button_mac;

	++item->button_mac;
}

static struct joystick_stick_context* joystickb_sdl_stick_add(struct joystick_item_context* item, const char* name)
{
	struct joystick_stick_context* stick;

	if (item->stick_mac >= SDL_JOYSTICK_STICK_MAX)
		return 0;

	stick = item->stick_map + item->stick_mac;
	stick->axe_mac = 0;
	sncpy(stick->name, sizeof(stick->name), name);

	++item->stick_mac;

	return stick;
}

static void joystickb_sdl_axe_add(struct joystick_stick_context* stick, enum joystick_source source, int index, const char* name, int min, int max, adv_bool trigger)
{
	struct joystick_axe_context* axe;

	if (stick->axe_mac >= SDL_JOYSTICK_AXE_MAX)
		return;

	axe = stick->axe_map + stick->axe_mac;
	axe->source = source;
	axe->index = index;
	axe->min = min;
	axe->max = max;
	axe->value_adj = 0;
	axe->trigger = trigger;
	sncpy(axe->name, sizeof(axe->name), name);

	++stick->axe_mac;
}

/**
 * Setup a device without a gamepad mapping.
 * The controls are reported as they are, with the same names used by the "event" driver
 * for the most common cases.
 */
static void joystickb_sdl_setup_joystick(struct joystick_item_context* item)
{
	static const char* AXE_NAME[] = { "x", "y", "z", "rx", "ry", "rz" };
	SDL_Joystick* joy = item->joystick;
	struct joystick_stick_context* stick;
	int count;
	int i;

	stick = 0;
	count = SDL_GetNumJoystickAxes(joy);
	for (i = 0; i < count; ++i) {
		char name[SDL_JOYSTICK_NAME_MAX];
		adv_bool trigger;
		Sint16 state;

		/* split in more sticks the axes over the limit of a single stick */
		if (i % SDL_JOYSTICK_AXE_MAX == 0) {
			if (i == 0)
				sncpy(name, sizeof(name), "stick");
			else
				snprintf(name, sizeof(name), "stick%d", i / SDL_JOYSTICK_AXE_MAX + 1);
			stick = joystickb_sdl_stick_add(item, name);
			if (!stick)
				break;
		}

		if (i < sizeof(AXE_NAME) / sizeof(AXE_NAME[0]))
			sncpy(name, sizeof(name), AXE_NAME[i]);
		else
			snprintf(name, sizeof(name), "axe%d", i + 1);

		/* without the knowledge of the axe type, recognize triggers and pedals */
		/* from their rest position at the minimum, as a centered axe would be */
		/* a half pressed pedal at rest; the first two axes are always the main stick */
		trigger = i >= 2
			&& SDL_GetJoystickAxisInitialState(joy, i, &state)
			&& state < -32768 + 32768 / 8;

		joystickb_sdl_axe_add(stick, SOURCE_JOY_AXE, i, name, -32768, 32767, trigger);
	}

	count = SDL_GetNumJoystickHats(joy);
	for (i = 0; i < count; ++i) {
		char name[SDL_JOYSTICK_NAME_MAX];

		if (i == 0)
			sncpy(name, sizeof(name), "hat");
		else
			snprintf(name, sizeof(name), "hat%d", i + 1);

		stick = joystickb_sdl_stick_add(item, name);
		if (!stick)
			break;

		joystickb_sdl_axe_add(stick, SOURCE_JOY_HAT_X, i, "x", -1, 1, 0);
		joystickb_sdl_axe_add(stick, SOURCE_JOY_HAT_Y, i, "y", -1, 1, 0);
	}

	count = SDL_GetNumJoystickButtons(joy);
	for (i = 0; i < count; ++i) {
		char name[SDL_JOYSTICK_NAME_MAX];
		snprintf(name, sizeof(name), "button%d", i + 1);
		joystickb_sdl_button_add(item, SOURCE_JOY_BUTTON, i, name, -1);
	}

	count = SDL_GetNumJoystickBalls(joy);
	for (i = 0; i < count && item->rel_mac + 2 <= SDL_JOYSTICK_REL_MAX; ++i) {
		struct joystick_rel_context* rel = item->rel_map + item->rel_mac;

		if (i == 0) {
			sncpy(rel[0].name, sizeof(rel[0].name), "x");
			sncpy(rel[1].name, sizeof(rel[1].name), "y");
		} else {
			snprintf(rel[0].name, sizeof(rel[0].name), "x%d", i + 1);
			snprintf(rel[1].name, sizeof(rel[1].name), "y%d", i + 1);
		}
		rel[0].value = 0;
		rel[1].value = 0;

		item->rel_mac += 2;
		++item->ball_mac;
	}
}

/**
 * Setup a device with a gamepad mapping.
 * The buttons and axes are named and ordered as the "event" driver does
 * for a standard gamepad, to make the configurations compatible.
 * The buttons are positional, "a" is the bottom face button and "b" the right one.
 */
static void joystickb_sdl_setup_gamepad(struct joystick_item_context* item)
{
	static const struct pad_button_entry {
		enum joystick_source source;
		int index;
		const char* name;
		int bind;
	} PAD_BUTTON[] = {
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_SOUTH, "a", JOYB_A },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_EAST, "b", JOYB_B },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_WEST, "x", JOYB_X },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_NORTH, "y", JOYB_Y },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "tl", JOYB_TL },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "tr", JOYB_TR },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_BACK, "select", JOYB_SELECT },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_START, "start", JOYB_START },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_GUIDE, "mode", JOYB_MODE },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_STICK, "thumbl", JOYB_THUMBL },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_STICK, "thumbr", JOYB_THUMBR },
		/* SDL always reports the triggers as axes, also when they are digital */
		/* report them also as buttons, as the "event" driver does for digital triggers */
		/* they are after the standard buttons to keep the same order of the "event" driver */
		/* for the gamepads with analog triggers, as the default mapping depends on it */
		{ SOURCE_PAD_TRIGGER, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, "tl2", JOYB_TL2 },
		{ SOURCE_PAD_TRIGGER, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, "tr2", JOYB_TR2 },
#if SDL_VERSION_ATLEAST(2, 0, 14)
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_MISC1, "misc1", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, "paddle1", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, "paddle2", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_RIGHT_PADDLE2, "paddle3", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_LEFT_PADDLE2, "paddle4", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_TOUCHPAD, "touchpad", -1 },
#endif
#if SDL_MAJOR_VERSION == 3
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_MISC2, "misc2", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_MISC3, "misc3", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_MISC4, "misc4", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_MISC5, "misc5", -1 },
		{ SOURCE_PAD_BUTTON, SDL_GAMEPAD_BUTTON_MISC6, "misc6", -1 },
#endif
	};
	static const struct pad_axe_entry {
		int index;
		const char* name;
		int min;
		adv_bool trigger;
	} PAD_AXE[] = {
		{ SDL_GAMEPAD_AXIS_LEFTX, "x", -32768, 0 },
		{ SDL_GAMEPAD_AXIS_LEFTY, "y", -32768, 0 },
		{ SDL_GAMEPAD_AXIS_LEFT_TRIGGER, "z", 0, 1 },
		{ SDL_GAMEPAD_AXIS_RIGHTX, "rx", -32768, 0 },
		{ SDL_GAMEPAD_AXIS_RIGHTY, "ry", -32768, 0 },
		{ SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, "rz", 0, 1 },
	};
	adv_bool has_button[SDL_GAMEPAD_BUTTON_COUNT];
	adv_bool has_axe[SDL_GAMEPAD_AXIS_COUNT];
	adv_bool digital_axe[SDL_GAMEPAD_AXIS_COUNT];
	adv_bool raw_button_used[SDL_JOYSTICK_BUTTON_MAX];
	struct joystick_stick_context* stick;
	int count;
	int i;
	unsigned j;

	memset(has_button, 0, sizeof(has_button));
	memset(has_axe, 0, sizeof(has_axe));
	memset(digital_axe, 0, sizeof(digital_axe));
	memset(raw_button_used, 0, sizeof(raw_button_used));

	/* get the gamepad controls present in the mapping, and the joystick buttons used by them */
#if SDL_MAJOR_VERSION == 3
	{
		SDL_GamepadBinding** binding_map = SDL_GetGamepadBindings(item->gamepad, &count);
		if (binding_map) {
			for (i = 0; i < count; ++i) {
				SDL_GamepadBinding* binding = binding_map[i];
				if (binding->output_type == SDL_GAMEPAD_BINDTYPE_BUTTON) {
					if (binding->output.button >= 0 && binding->output.button < SDL_GAMEPAD_BUTTON_COUNT)
						has_button[binding->output.button] = 1;
				} else if (binding->output_type == SDL_GAMEPAD_BINDTYPE_AXIS) {
					if (binding->output.axis.axis >= 0 && binding->output.axis.axis < SDL_GAMEPAD_AXIS_COUNT) {
						has_axe[binding->output.axis.axis] = 1;
						if (binding->input_type != SDL_GAMEPAD_BINDTYPE_AXIS)
							digital_axe[binding->output.axis.axis] = 1;
					}
				}
				if (binding->input_type == SDL_GAMEPAD_BINDTYPE_BUTTON) {
					if (binding->input.button >= 0 && binding->input.button < SDL_JOYSTICK_BUTTON_MAX)
						raw_button_used[binding->input.button] = 1;
				}
			}
			SDL_free(binding_map);
		}
	}
#else
	for (i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i) {
		SDL_GameControllerButtonBind binding = SDL_GameControllerGetBindForButton(item->gamepad, i);
		if (binding.bindType != SDL_CONTROLLER_BINDTYPE_NONE)
			has_button[i] = 1;
		if (binding.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) {
			if (binding.value.button >= 0 && binding.value.button < SDL_JOYSTICK_BUTTON_MAX)
				raw_button_used[binding.value.button] = 1;
		}
	}
	for (i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
		SDL_GameControllerButtonBind binding = SDL_GameControllerGetBindForAxis(item->gamepad, i);
		if (binding.bindType != SDL_CONTROLLER_BINDTYPE_NONE)
			has_axe[i] = 1;
		if (binding.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON || binding.bindType == SDL_CONTROLLER_BINDTYPE_HAT)
			digital_axe[i] = 1;
		if (binding.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON) {
			if (binding.value.button >= 0 && binding.value.button < SDL_JOYSTICK_BUTTON_MAX)
				raw_button_used[binding.value.button] = 1;
		}
	}
#endif

	stick = 0;
	for (j = 0; j < sizeof(PAD_AXE) / sizeof(PAD_AXE[0]); ++j) {
		/* a digital trigger is reported only as the "tl2"/"tr2" button, as the "event" driver does */
		if (PAD_AXE[j].trigger && digital_axe[PAD_AXE[j].index])
			continue;
		if (has_axe[PAD_AXE[j].index]) {
			if (!stick)
				stick = joystickb_sdl_stick_add(item, "stick");
			joystickb_sdl_axe_add(stick, SOURCE_PAD_AXE, PAD_AXE[j].index, PAD_AXE[j].name, PAD_AXE[j].min, 32767, PAD_AXE[j].trigger);
		}
	}

	if (has_button[SDL_GAMEPAD_BUTTON_DPAD_LEFT] || has_button[SDL_GAMEPAD_BUTTON_DPAD_RIGHT]
		|| has_button[SDL_GAMEPAD_BUTTON_DPAD_UP] || has_button[SDL_GAMEPAD_BUTTON_DPAD_DOWN]
	) {
		/* the dpad is reported as a hat, as the "event" driver does for most gamepads */
		stick = joystickb_sdl_stick_add(item, "hat");
		joystickb_sdl_axe_add(stick, SOURCE_PAD_DPAD_X, 0, "x", -1, 1, 0);
		joystickb_sdl_axe_add(stick, SOURCE_PAD_DPAD_Y, 0, "y", -1, 1, 0);
	}

	for (j = 0; j < sizeof(PAD_BUTTON) / sizeof(PAD_BUTTON[0]); ++j) {
		adv_bool present;
		if (PAD_BUTTON[j].source == SOURCE_PAD_TRIGGER)
			present = has_axe[PAD_BUTTON[j].index];
		else
			present = has_button[PAD_BUTTON[j].index];
		if (present)
			joystickb_sdl_button_add(item, PAD_BUTTON[j].source, PAD_BUTTON[j].index, PAD_BUTTON[j].name, PAD_BUTTON[j].bind);
	}

	/* arcade encoders are often mapped as gamepads with less buttons than the ones present */
	/* add the joystick buttons not used by the mapping to keep all of them available */
	count = SDL_GetNumJoystickButtons(item->joystick);
	for (i = 0; i < count && i < SDL_JOYSTICK_BUTTON_MAX; ++i) {
		if (!raw_button_used[i]) {
			char name[SDL_JOYSTICK_NAME_MAX];
			snprintf(name, sizeof(name), "button%d", i + 1);
			joystickb_sdl_button_add(item, SOURCE_JOY_BUTTON, i, name, -1);
		}
	}
}

/**
 * Read the raw value of an axe in the range [min, max] of the axe.
 */
static int joystickb_sdl_axe_read(struct joystick_item_context* item, struct joystick_axe_context* axe)
{
	Uint8 hat;

	switch (axe->source) {
	case SOURCE_JOY_AXE :
		return SDL_GetJoystickAxis(item->joystick, axe->index);
	case SOURCE_JOY_HAT_X :
		hat = SDL_GetJoystickHat(item->joystick, axe->index);
		return ((hat & SDL_HAT_RIGHT) != 0) - ((hat & SDL_HAT_LEFT) != 0);
	case SOURCE_JOY_HAT_Y :
		hat = SDL_GetJoystickHat(item->joystick, axe->index);
		return ((hat & SDL_HAT_DOWN) != 0) - ((hat & SDL_HAT_UP) != 0);
	case SOURCE_PAD_AXE :
		return SDL_GetGamepadAxis(item->gamepad, axe->index);
	case SOURCE_PAD_DPAD_X :
		return (SDL_GetGamepadButton(item->gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT) != 0) - (SDL_GetGamepadButton(item->gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT) != 0);
	case SOURCE_PAD_DPAD_Y :
		return (SDL_GetGamepadButton(item->gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN) != 0) - (SDL_GetGamepadButton(item->gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP) != 0);
	default :
		return 0;
	}
}

static adv_bool joystickb_sdl_button_read(struct joystick_item_context* item, struct joystick_button_context* button)
{
	switch (button->source) {
	case SOURCE_JOY_BUTTON :
		return SDL_GetJoystickButton(item->joystick, button->index) != 0;
	case SOURCE_PAD_BUTTON :
		return SDL_GetGamepadButton(item->gamepad, button->index) != 0;
	case SOURCE_PAD_TRIGGER :
		/* pressed at half of the range */
		return SDL_GetGamepadAxis(item->gamepad, button->index) > 32767 / 2;
	default :
		return 0;
	}
}

/**
 * Store the current state of all the controls.
 * The state is read once at every poll, and not at every request,
 * because the same control is read many times in a frame.
 */
static void joystickb_sdl_update(struct joystick_item_context* item)
{
	unsigned i;

	for (i = 0; i < item->stick_mac; ++i) {
		struct joystick_stick_context* stick = item->stick_map + i;
		unsigned j;
		for (j = 0; j < stick->axe_mac; ++j) {
			struct joystick_axe_context* axe = stick->axe_map + j;
			axe->value_adj = joystickb_adjust_analog(joystickb_sdl_axe_read(item, axe), axe->min, axe->max);
		}
	}

	for (i = 0; i < item->button_mac; ++i)
		item->button_map[i].state = joystickb_sdl_button_read(item, item->button_map + i);

	/* the ball motion is relative to the previous read, accumulate it until requested */
	for (i = 0; i < item->ball_mac; ++i) {
		int dx = 0;
		int dy = 0;
		SDL_GetJoystickBall(item->joystick, i, &dx, &dy);
		item->rel_map[2 * i].value += dx;
		item->rel_map[2 * i + 1].value += dy;
	}
}

static void joystickb_sdl_log(struct joystick_item_context* item)
{
	unsigned i;
	char guid[64];

#if SDL_MAJOR_VERSION == 3
	SDL_GUIDToString(SDL_GetJoystickGUID(item->joystick), guid, sizeof(guid));
#else
	SDL_JoystickGetGUIDString(SDL_JoystickGetGUID(item->joystick), guid, sizeof(guid));
#endif

	log_std(("joystickb:sdl: device %04x:%04x '%s' %s\n", item->vendor, item->product, item->desc, item->gamepad ? "gamepad" : "joystick"));
	log_std(("joystickb:sdl: guid %s, axes %d, buttons %d, hats %d, balls %d\n", guid,
		SDL_GetNumJoystickAxes(item->joystick), SDL_GetNumJoystickButtons(item->joystick),
		SDL_GetNumJoystickHats(item->joystick), SDL_GetNumJoystickBalls(item->joystick)));

	if (item->gamepad) {
		/* the mapping used, to check and fix it with the device_joystick_mapping option */
		char* mapping = SDL_GetGamepadMapping(item->gamepad);
		if (mapping) {
			log_std(("joystickb:sdl: mapping %s\n", mapping));
			SDL_free(mapping);
		}
	}

	for (i = 0; i < item->stick_mac; ++i) {
		struct joystick_stick_context* stick = item->stick_map + i;
		unsigned j;
		for (j = 0; j < stick->axe_mac; ++j)
			log_std(("joystickb:sdl: axe %s:%s%s\n", stick->name, stick->axe_map[j].name, stick->axe_map[j].trigger ? " (trigger)" : ""));
	}

	for (i = 0; i < item->button_mac; ++i)
		log_std(("joystickb:sdl: button %s\n", item->button_map[i].name));

	for (i = 0; i < item->rel_mac; ++i)
		log_std(("joystickb:sdl: rel %s\n", item->rel_map[i].name));
}

/**
 * Open a device.
 * \param id Device index for SDL2, device instance id for SDL3.
 */
static adv_error joystickb_sdl_open(struct joystick_item_context* item, unsigned id)
{
	const char* desc;
	unsigned i;

	item->gamepad = 0;
	if (SDL_IsGamepad(id)) {
		item->gamepad = SDL_OpenGamepad(id);
		if (item->gamepad) {
			item->joystick = SDL_GetGamepadJoystick(item->gamepad);
		} else {
			/* if the mapping fails, fallback to the plain joystick */
			log_std(("joystickb:sdl: failed to open the gamepad %u, %s\n", id, SDL_GetError()));
		}
	}

	if (!item->gamepad) {
		item->joystick = SDL_OpenJoystick(id);
		if (!item->joystick) {
			log_std(("joystickb:sdl: failed to open the joystick %u, %s\n", id, SDL_GetError()));
			return -1;
		}
	}

	desc = SDL_GetJoystickName(item->joystick);
	sncpy(item->desc, sizeof(item->desc), desc ? desc : "");
	item->vendor = SDL_GetJoystickVendor(item->joystick);
	item->product = SDL_GetJoystickProduct(item->joystick);

	for (i = 0; i < JOYB_MAX; ++i)
		item->bind_map[i] = -1;
	item->stick_mac = 0;
	item->button_mac = 0;
	item->ball_mac = 0;
	item->rel_mac = 0;

	if (item->gamepad)
		joystickb_sdl_setup_gamepad(item);
	else
		joystickb_sdl_setup_joystick(item);

	/* read the initial state, as the axes resting at an extreme, like gamepad triggers, */
	/* would read as half pressed until the first poll */
	joystickb_sdl_update(item);

	joystickb_sdl_log(item);

	return 0;
}

static void joystickb_sdl_close(struct joystick_item_context* item)
{
	/* closing the gamepad also closes its joystick */
	if (item->gamepad)
		SDL_CloseGamepad(item->gamepad);
	else
		SDL_CloseJoystick(item->joystick);
}

/***************************************************************************/
/* Interface */

adv_error joystickb_sdl_init(int joystickb_id)
{
	unsigned i;
	unsigned count;
	const char* mapping;
#if SDL_MAJOR_VERSION == 3
	SDL_JoystickID* ids;
	int ids_count;
#endif

	log_std(("josytickb:sdl: joystickb_sdl_init(id:%d)\n", joystickb_id));

	if (!os_internal_sdl_get()) {
		error_set("Unsupported without the SDL library.\n");
		return -1;
	}

#ifdef SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS
	/* use positional buttons also for Nintendo gamepads, as SDL3 and the "event" driver do */
	SDL_SetHint(SDL_HINT_GAMECONTROLLER_USE_BUTTON_LABELS, "0");
#endif

	/* the gamepad subsystem also initializes the joystick one */
#if SDL_MAJOR_VERSION == 3
	if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
#else
	if (SDL_InitSubSystem(SDL_INIT_GAMEPAD) != 0) {
#endif
		error_set("Function SDL_InitSubSystem(SDL_INIT_GAMEPAD) failed, %s.\n", SDL_GetError());
		return -1;
	}

	/* load the mapping database before opening the devices, as it's used to recognize the gamepads */
	/* the mappings loaded replace the ones of the SDL internal database */
	mapping = joystickb_mapping_get();
	if (mapping) {
		int ret = SDL_AddGamepadMappingsFromFile(mapping);
		if (ret < 0)
			log_std(("joystickb:sdl: failed to load the gamepad mapping database '%s', %s\n", mapping, SDL_GetError()));
		else
			log_std(("joystickb:sdl: loaded %d gamepad mappings from '%s'\n", ret, mapping));
	}

	/* the state is read directly at every poll, events are not needed */
#if SDL_MAJOR_VERSION == 3
	SDL_SetJoystickEventsEnabled(false);
	SDL_SetGamepadEventsEnabled(false);
	ids = SDL_GetJoysticks(&ids_count);
	count = ids ? ids_count : 0;
#else
	SDL_JoystickEventState(SDL_IGNORE);
	SDL_GameControllerEventState(SDL_IGNORE);
	count = SDL_NumJoysticks();
#endif

	sdl_state.mac = 0;
	for (i = 0; i < count && sdl_state.mac < SDL_JOYSTICK_MAX; ++i) {
#if SDL_MAJOR_VERSION == 3
		unsigned id = ids[i];
#else
		unsigned id = i;
#endif
		if (joystickb_sdl_open(sdl_state.map + sdl_state.mac, id) == 0)
			++sdl_state.mac;
	}

#if SDL_MAJOR_VERSION == 3
	SDL_free(ids);
#endif

	if (sdl_state.mac == 0) {
		error_set("No joystick found.\n");
		SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
		return -1;
	}

	return 0;
}

void joystickb_sdl_done(void)
{
	unsigned i;

	log_std(("josytickb:sdl: joystickb_sdl_done()\n"));

	for (i = 0; i < sdl_state.mac; ++i)
		joystickb_sdl_close(sdl_state.map + i);
	sdl_state.mac = 0;

	SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
}

unsigned joystickb_sdl_count_get(void)
{
	log_debug(("joystickb:sdl: joystickb_sdl_count_get()\n"));

	return sdl_state.mac;
}

int joystickb_sdl_device_name_get(unsigned joystick, char* name)
{
	log_debug(("joystickb:sdl: joystickb_sdl_device_name_get(%u)\n", joystick));

	/* same format of the "event" driver to share the configuration */
	if (sdl_state.map[joystick].vendor == 0)
		return -1;

	snprintf(name, DEVICE_NAME_MAX, "%04x_%04x", sdl_state.map[joystick].vendor, sdl_state.map[joystick].product);

	return 0;
}

int joystickb_sdl_device_desc_get(unsigned joystick, char* desc)
{
	log_debug(("joystickb:sdl: joystickb_sdl_device_desc_get(%u)\n", joystick));

	if (sdl_state.map[joystick].desc[0] == 0)
		return -1;

	sncpy(desc, DEVICE_NAME_MAX, sdl_state.map[joystick].desc);

	return 0;
}

unsigned joystickb_sdl_stick_count_get(unsigned joystick)
{
	log_debug(("joystickb:sdl: joystickb_sdl_stick_count_get()\n"));

	return sdl_state.map[joystick].stick_mac;
}

unsigned joystickb_sdl_stick_axe_count_get(unsigned joystick, unsigned stick)
{
	log_debug(("joystickb:sdl: joystickb_sdl_stick_axe_count_get()\n"));

	return sdl_state.map[joystick].stick_map[stick].axe_mac;
}

const char* joystickb_sdl_stick_name_get(unsigned joystick, unsigned stick)
{
	log_debug(("joystickb:sdl: joystickb_sdl_stick_name_get()\n"));

	return sdl_state.map[joystick].stick_map[stick].name;
}

const char* joystickb_sdl_stick_axe_name_get(unsigned joystick, unsigned stick, unsigned axe)
{
	log_debug(("joystickb:sdl: joystickb_sdl_stick_axe_name_get()\n"));

	return sdl_state.map[joystick].stick_map[stick].axe_map[axe].name;
}

adv_bool joystickb_sdl_stick_axe_trigger_get(unsigned joystick, unsigned stick, unsigned axe)
{
	log_debug(("joystickb:sdl: joystickb_sdl_stick_axe_trigger_get()\n"));

	return sdl_state.map[joystick].stick_map[stick].axe_map[axe].trigger;
}

int joystickb_sdl_stick_axe_analog_get(unsigned joystick, unsigned stick, unsigned axe)
{
	log_debug(("joystickb:sdl: joystickb_sdl_stick_axe_analog_get()\n"));

	return sdl_state.map[joystick].stick_map[stick].axe_map[axe].value_adj;
}

unsigned joystickb_sdl_stick_axe_digital_get(unsigned joystick, unsigned stick, unsigned axe, unsigned d)
{
	int r;
	log_debug(("joystickb:sdl: joystickb_sdl_stick_axe_digital_get()\n"));

	r = sdl_state.map[joystick].stick_map[stick].axe_map[axe].value_adj;

	if (d)
		return r < -JOYSTICK_DRIVER_BASE / 4; /* -1/4 of the partial range */
	else
		return r > JOYSTICK_DRIVER_BASE / 4; /* +1/4 of the partial range */
}

unsigned joystickb_sdl_button_count_get(unsigned joystick)
{
	log_debug(("joystickb:sdl: joystickb_sdl_button_count_get()\n"));

	return sdl_state.map[joystick].button_mac;
}

const char* joystickb_sdl_button_name_get(unsigned joystick, unsigned button)
{
	log_debug(("joystickb:sdl: joystickb_sdl_button_name_get()\n"));

	return sdl_state.map[joystick].button_map[button].name;
}

unsigned joystickb_sdl_button_get(unsigned joystick, unsigned button)
{
	log_debug(("joystickb:sdl: joystickb_sdl_button_get()\n"));

	return sdl_state.map[joystick].button_map[button].state;
}

unsigned joystickb_sdl_rel_count_get(unsigned joystick)
{
	log_debug(("joystickb:sdl: joystickb_sdl_rel_count_get()\n"));

	return sdl_state.map[joystick].rel_mac;
}

const char* joystickb_sdl_rel_name_get(unsigned joystick, unsigned rel)
{
	log_debug(("joystickb:sdl: joystickb_sdl_rel_name_get()\n"));

	return sdl_state.map[joystick].rel_map[rel].name;
}

int joystickb_sdl_rel_get(unsigned joystick, unsigned rel)
{
	int r;

	log_debug(("joystickb:sdl: joystickb_sdl_rel_get()\n"));

	r = sdl_state.map[joystick].rel_map[rel].value;
	sdl_state.map[joystick].rel_map[rel].value = 0;

	return r;
}

int joystickb_sdl_bind(unsigned joystick, unsigned code)
{
	log_debug(("joystickb:sdl: joystickb_sdl_bind()\n"));

	return sdl_state.map[joystick].bind_map[code];
}

int joystickb_sdl_revbind(unsigned joystick, unsigned button)
{
	log_debug(("joystickb:sdl: joystickb_sdl_revbind()\n"));

	return sdl_state.map[joystick].button_map[button].revbind;
}

int joystickb_sdl_poll(void)
{
	unsigned i;
	int error = 0;

	log_debug(("josytickb:sdl: joystickb_sdl_poll()\n"));

	SDL_UpdateJoysticks();

	for (i = 0; i < sdl_state.mac; ++i) {
		struct joystick_item_context* item = sdl_state.map + i;

		/* report the removal of a device, keeping its last state */
		if (!SDL_JoystickConnected(item->joystick)) {
			error = -1;
			continue;
		}

		joystickb_sdl_update(item);
	}

	return error;
}

unsigned joystickb_sdl_flags(void)
{
	return 0;
}

adv_error joystickb_sdl_load(adv_conf* context)
{
	return 0;
}

void joystickb_sdl_reg(adv_conf* context)
{
}

/***************************************************************************/
/* Driver */

joystickb_driver joystickb_sdl_driver = {
	"sdl",
	DEVICE,
	joystickb_sdl_load,
	joystickb_sdl_reg,
	joystickb_sdl_init,
	joystickb_sdl_done,
	0,
	0,
	joystickb_sdl_flags,
	joystickb_sdl_count_get,
	joystickb_sdl_stick_count_get,
	joystickb_sdl_stick_axe_count_get,
	joystickb_sdl_stick_name_get,
	joystickb_sdl_stick_axe_name_get,
	joystickb_sdl_stick_axe_digital_get,
	joystickb_sdl_stick_axe_analog_get,
	joystickb_sdl_button_count_get,
	joystickb_sdl_button_name_get,
	joystickb_sdl_button_get,
	joystickb_sdl_rel_count_get,
	joystickb_sdl_rel_name_get,
	joystickb_sdl_rel_get,
	0,
	0,
	joystickb_sdl_poll,
	joystickb_sdl_device_name_get,
	joystickb_sdl_device_desc_get,
	joystickb_sdl_bind,
	joystickb_sdl_revbind,
	joystickb_sdl_stick_axe_trigger_get
};

