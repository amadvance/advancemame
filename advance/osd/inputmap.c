/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2002, 2003, 2004 Andrea Mazzoleni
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
#include "inputmap.h"

#include "advance.h"

/*
 * Default controls of the games that depend on the gamepad present, and on
 * the other controls of the same player. The common default mapping of MAME
 * has a fixed control for each type of port, and with some combinations the
 * same one moves two different things.
 *
 * Only the default codes are changed. The ones set by the driver or by the
 * user are always kept.
 */

/**
 * Default codes of all the types of port, before any customization of the user.
 */
static const input_port_default_entry* inputmap_default;

static const input_port_default_entry* inputmap_default_get(int type, int player)
{
	const input_port_default_entry* i = inputmap_default;

	while (i->type != type || i->player != player)
		++i;

	return i;
}

/**
 * Check if a player needs the second stick.
 * It happens when the game has a second stick, or when the first one is already used by another
 * control in the same direction of a paddle or of the analog stick Z.
 * \return != 0 if the second stick is reserved to them.
 */
static int inputmap_second_stick_get(const input_port_entry* list, int player)
{
	const input_port_entry* port;
	int stick_x = 0;
	int stick_y = 0;
	int paddle_x = 0;
	int paddle_y = 0;
	int stick_z = 0;
	int stick2 = 0;

	for (port = list; port->type != IPT_END; ++port) {
		/* the conditional ports are alternatives, and not used at the same time */
		if (port->player != player || port->condition.tag)
			continue;

		switch (port->type) {
		case IPT_AD_STICK_X :
			stick_x = 1;
			break;
		case IPT_AD_STICK_Y :
			stick_y = 1;
			break;
		case IPT_PADDLE :
			paddle_x = 1;
			break;
		case IPT_PADDLE_V :
			paddle_y = 1;
			break;
		case IPT_AD_STICK_Z :
			/*
			 * Only if it rests at the center, like a stick. The others can use a
			 * trigger, that rests at one extreme. Ignore centerdelta, as it's only for
			 * the keys, and some levers without it have to be at the center to start
			 * the game, like in Midnight Landing.
			 */
			if (port->default_value != port->analog.min
				&& port->default_value != port->analog.max)
				stick_z = 1;
			break;
		case IPT_AD_STICK2_X :
		case IPT_AD_STICK2_Y :
		case IPT_AD_STICK2_Z :
			stick2 = 1;
			break;
		}
	}

	return (stick_x && paddle_x) || (stick_y && paddle_y) || stick_z || stick2;
}

/**
 * Set the keys of a control assigned to the second stick.
 * The keys set by the driver or by the user are kept.
 */
static void inputmap_second_stick_seq(input_port_entry* port, input_code dec, input_code inc)
{
	const input_port_default_entry* builtin = inputmap_default_get(port->type, port->player);

	/* only the first player has keys for the second stick */
	if (port->player != 0)
		dec = inc = CODE_NONE;

	if (seq_get_1(&port->analog.decseq) == CODE_DEFAULT
		&& seq_cmp(input_port_default_seq(port->type, port->player, SEQ_TYPE_DECREMENT), &builtin->defaultdecseq) == 0)
		seq_set_1(&port->analog.decseq, dec);
	if (seq_get_1(&port->analog.incseq) == CODE_DEFAULT
		&& seq_cmp(input_port_default_seq(port->type, port->player, SEQ_TYPE_INCREMENT), &builtin->defaultincseq) == 0)
		seq_set_1(&port->analog.incseq, inc);
}

static void inputmap_second_stick_keys(input_port_entry* list)
{
	input_port_entry* port;

	for (port = list; port->type != IPT_END; ++port) {
		if (port->type != IPT_PADDLE && port->type != IPT_PADDLE_V && port->type != IPT_AD_STICK_Z)
			continue;

		if (!inputmap_second_stick_get(list, port->player))
			continue;

		if (port->type == IPT_PADDLE)
			inputmap_second_stick_seq(port, KEYCODE_J, KEYCODE_L);
		else
			inputmap_second_stick_seq(port, KEYCODE_I, KEYCODE_K);
	}
}

/**
 * Check if a player has a control of the specified range of types.
 */
static int inputmap_type_is_used(const input_port_entry* list, int player, int type_begin, int type_end)
{
	const input_port_entry* port;

	for (port = list; port->type != IPT_END; ++port) {
		if (port->player == player && port->type >= type_begin && port->type <= type_end)
			return 1;
	}

	return 0;
}

/**
 * Add the triggers and the shoulders of the gamepad to the first four buttons.
 * With the thumbs on the two sticks the buttons at the front cannot be reached.
 * With a light gun the trigger is the natural control to shoot, and another button
 * can be held at the same time, like to look in the scope of Silent Scope.
 */
static void inputmap_trigger_buttons(input_port_entry* list)
{
	static const int CODE_MAP[4] = { JOYCODE_1_TRIGGER_RIGHT, JOYCODE_1_TRIGGER_LEFT, JOYCODE_1_SHOULDER_RIGHT, JOYCODE_1_SHOULDER_LEFT };
	input_port_entry* port;

	for (port = list; port->type != IPT_END; ++port) {
		const input_port_default_entry* builtin;
		const input_seq* seq;
		int button = port->type - IPT_BUTTON1;
		int player_code;
		int joy_code;
		int joy_button;
		int i;

		if (button < 0 || button >= 4)
			continue;

		if (!inputmap_second_stick_get(list, port->player)
			&& !inputmap_type_is_used(list, port->player, IPT_JOYSTICKRIGHT_UP, IPT_JOYSTICKRIGHT_RIGHT)
			&& !inputmap_type_is_used(list, port->player, IPT_LIGHTGUN_X, IPT_LIGHTGUN_Y))
			continue;

		/* the triggers are already used by the pedals, start from the shoulders */
		if (inputmap_type_is_used(list, port->player, IPT_PEDAL, IPT_PEDAL3))
			button += 2;
		if (button >= 4)
			continue;

		/* not present in the gamepad */
		player_code = port->player * (JOYCODE_2_BUTTON1 - JOYCODE_1_BUTTON1);
		joy_code = CODE_MAP[button] + player_code;
		if (code_to_oscode(joy_code) == 0)
			continue;

		/* already used by another button of the game, with its numbered code */
		joy_button = oscode_to_code(code_to_oscode(joy_code)) - (JOYCODE_1_BUTTON1 + player_code);
		if (joy_button >= 0 && IPT_BUTTON1 + joy_button <= IPT_BUTTON10 && inputmap_type_is_used(list, port->player, IPT_BUTTON1 + joy_button, IPT_BUTTON1 + joy_button))
			continue;

		/* keep the codes set by the driver or by the user */
		builtin = inputmap_default_get(port->type, port->player);
		seq = input_port_default_seq(port->type, port->player, SEQ_TYPE_STANDARD);
		if (seq_get_1(&port->seq) != CODE_DEFAULT || seq_cmp(seq, &builtin->defaultseq) != 0)
			continue;

		seq_copy(&port->seq, seq);
		for (i = 0; port->seq.code[i] != CODE_NONE; ++i)
			;
		port->seq.code[i] = CODE_OR;
		port->seq.code[i + 1] = joy_code;
	}
}

/**
 * Replace the codes of the gamepad in a default sequence of alternative codes.
 * The ones of the other devices are kept.
 * \param code Code of the gamepad to use. CODE_NONE to only remove the old ones.
 */
static void inputmap_gamepad_set(input_seq* seq, int player, input_code code)
{
	input_code joy_begin = JOYCODE_1_LEFT + player * (JOYCODE_2_LEFT - JOYCODE_1_LEFT);
	input_code joy_end = joy_begin + (JOYCODE_2_LEFT - JOYCODE_1_LEFT);
	input_seq src;
	int mac = 0;
	int i;

	seq_copy(&src, seq);
	seq_set_0(seq);

	for (i = 0; i < SEQ_MAX && src.code[i] != CODE_NONE; ++i) {
		if (src.code[i] == CODE_OR || (src.code[i] >= joy_begin && src.code[i] < joy_end))
			continue;
		if (mac != 0)
			seq->code[mac++] = CODE_OR;
		seq->code[mac++] = src.code[i];
	}

	if (code != CODE_NONE) {
		if (mac != 0)
			seq->code[mac++] = CODE_OR;
		seq->code[mac++] = code;
	}
}

/**
 * Add the digital triggers of the gamepad to a vertical dial without a free stick.
 * The analog triggers are instead read as a speed, and as buttons they would move the dial
 * at full speed from half of their range.
 * The dials with the default keys are not changed, as the driver has to set other ones
 * to not share them with the first stick.
 */
static void inputmap_second_stick_dial(input_port_entry* list)
{
	input_port_entry* port;

	for (port = list; port->type != IPT_END; ++port) {
		if (port->type != IPT_DIAL_V || !inputmap_second_stick_get(list, port->player))
			continue;

		if (seq_get_1(&port->analog.decseq) != CODE_DEFAULT)
			inputmap_gamepad_set(&port->analog.decseq, port->player, advance_input_pedal_digital_get(port->player, IPT_PEDAL2));
		if (seq_get_1(&port->analog.incseq) != CODE_DEFAULT)
			inputmap_gamepad_set(&port->analog.incseq, port->player, advance_input_pedal_digital_get(port->player, IPT_PEDAL));
	}
}

#define PEDAL_BUTTON_MAX (IPT_BUTTON10 - IPT_BUTTON1 + 1)

/**
 * Check if a port is a numbered button with the default codes.
 * \param seq Codes of the port.
 * \param builtin Codes of the button before any customization.
 */
static int inputmap_button_is_default(const input_port_entry* port, const input_seq* seq, const input_seq* builtin)
{
	int i;

	if (port->type < IPT_BUTTON1 || port->type > IPT_BUTTON10)
		return 0;

	/* changed by the user for all the games */
	if (seq_get_1(&port->seq) == CODE_DEFAULT)
		return seq_cmp(seq, builtin) == 0;

	/* the triggers and shoulders are added after the default codes */
	for (i = 0; i < SEQ_MAX && builtin->code[i] != CODE_NONE; ++i) {
		if (seq->code[i] != builtin->code[i])
			return 0;
	}

	return i != 0;
}

/**
 * Check if a sequence contains a code, also with another name.
 */
static int inputmap_seq_has(const input_seq* seq, input_code code)
{
	os_code oscode = code_to_oscode(code);
	int i;

	/* not present in the gamepad */
	if (oscode == 0)
		return 0;

	for (i = 0; i < SEQ_MAX && seq->code[i] != CODE_NONE; ++i) {
		if (seq->code[i] < CODE_NONE && code_to_oscode(seq->code[i]) == oscode)
			return 1;
	}

	return 0;
}

static int inputmap_code_is_used(input_port_entry* port, input_code code)
{
	return inputmap_seq_has(input_port_seq(port, SEQ_TYPE_STANDARD), code)
		|| inputmap_seq_has(input_port_seq(port, SEQ_TYPE_DECREMENT), code)
		|| inputmap_seq_has(input_port_seq(port, SEQ_TYPE_INCREMENT), code);
}

/**
 * Assign other codes to the buttons of a player that share them with the pedals.
 * If a button is shared, all the buttons of the player are assigned in order to the codes
 * of the numbered buttons not used by any other control. If the codes are not enough, the
 * last buttons are left without one.
 * \param code_begin First code of the device to check, the keyboard or a gamepad.
 * \param code_end Last code of the device to check, not included.
 * \param code_old Filled with the default code of each button. CODE_NONE if missing.
 * \param code_new Filled with the code to use for each button. CODE_NONE if missing.
 */
static void inputmap_pedal_buttons_assign(input_port_entry* list, int player, input_code code_begin, input_code code_end, input_code* code_old, input_code* code_new)
{
	int is_used[PEDAL_BUTTON_MAX]; /* if the code is used by another control */
	int is_present[PEDAL_BUTTON_MAX]; /* if the game has the button */
	int is_shared = 0;
	input_port_entry* port;
	int i, j;

	for (i = 0; i < PEDAL_BUTTON_MAX; ++i) {
		const input_seq* builtin = &inputmap_default_get(IPT_BUTTON1 + i, player)->defaultseq;

		code_old[i] = CODE_NONE;
		for (j = 0; j < SEQ_MAX && builtin->code[j] != CODE_NONE; ++j) {
			if (builtin->code[j] >= code_begin && builtin->code[j] < code_end)
				code_old[i] = builtin->code[j];
		}

		is_used[i] = code_old[i] == CODE_NONE || code_to_oscode(code_old[i]) == 0;
		is_present[i] = 0;
	}

	for (port = list; port->type != IPT_END; ++port) {
		int button = -1;

		if (port->player == player && port->type >= IPT_BUTTON1 && port->type <= IPT_BUTTON10) {
			const input_seq* builtin = &inputmap_default_get(port->type, player)->defaultseq;
			if (inputmap_button_is_default(port, input_port_seq(port, SEQ_TYPE_STANDARD), builtin)) {
				button = port->type - IPT_BUTTON1;
				is_present[button] = 1;
			}
		}

		for (i = 0; i < PEDAL_BUTTON_MAX; ++i) {
			/* its own code is going to be reassigned */
			if (i == button || code_old[i] == CODE_NONE)
				continue;
			if (inputmap_code_is_used(port, code_old[i]))
				is_used[i] = 1;
		}
	}

	for (port = list; port->type != IPT_END; ++port) {
		if (port->player != player || port->type < IPT_PEDAL || port->type > IPT_PEDAL3)
			continue;
		for (i = 0; i < PEDAL_BUTTON_MAX; ++i) {
			if (is_present[i] && code_old[i] != CODE_NONE && inputmap_code_is_used(port, code_old[i]))
				is_shared = 1;
		}
	}

	j = 0;
	for (i = 0; i < PEDAL_BUTTON_MAX; ++i) {
		code_new[i] = code_old[i];
		if (!is_shared || !is_present[i])
			continue;
		while (j < PEDAL_BUTTON_MAX && is_used[j])
			++j;
		code_new[i] = j < PEDAL_BUTTON_MAX ? code_old[j++] : CODE_NONE;
	}
}

/**
 * Replace a code in a sequence of alternative codes.
 * \param code_old Code to replace. CODE_NONE to add the new one.
 * \param code_new Code to use. CODE_NONE to only remove the old one.
 */
static void inputmap_seq_replace(input_seq* seq, input_code code_old, input_code code_new)
{
	input_seq src;
	int mac = 0;
	int i;

	seq_copy(&src, seq);
	seq_set_0(seq);

	for (i = 0; i < SEQ_MAX && src.code[i] != CODE_NONE; ++i) {
		input_code code = src.code[i] == code_old ? code_new : src.code[i];
		if (code == CODE_OR || code == CODE_NONE)
			continue;
		if (mac != 0)
			seq->code[mac++] = CODE_OR;
		seq->code[mac++] = code;
	}

	/* the button had no code for this device */
	if (code_old == CODE_NONE && code_new != CODE_NONE) {
		if (mac != 0)
			seq->code[mac++] = CODE_OR;
		seq->code[mac++] = code_new;
	}
}

/**
 * Avoid to use the same key for the pedals and for the buttons of the game.
 * The keys of the pedals depend on the gamepad, because they use the numbered buttons
 * only without the triggers. The keyboard and the gamepad are independent.
 * The codes set by the driver or by the user are kept.
 */
static void inputmap_pedal_buttons(input_port_entry* list)
{
	int player;

	for (player = 0; player < MAX_PLAYERS; ++player) {
		input_code key_old[PEDAL_BUTTON_MAX];
		input_code key_new[PEDAL_BUTTON_MAX];
		input_code joy_old[PEDAL_BUTTON_MAX];
		input_code joy_new[PEDAL_BUTTON_MAX];
		input_code joy_begin = JOYCODE_1_BUTTON1 + player * (JOYCODE_2_BUTTON1 - JOYCODE_1_BUTTON1);
		input_port_entry* port;

		if (!inputmap_type_is_used(list, player, IPT_PEDAL, IPT_PEDAL3))
			continue;

		/* compute all the codes before changing them, as they depend on the default ones */
		inputmap_pedal_buttons_assign(list, player, KEYCODE_A, JOYCODE_1_LEFT, key_old, key_new);
		inputmap_pedal_buttons_assign(list, player, joy_begin, joy_begin + PEDAL_BUTTON_MAX, joy_old, joy_new);

		for (port = list; port->type != IPT_END; ++port) {
			const input_seq* builtin;
			input_seq seq;
			int button;

			if (port->player != player || port->type < IPT_BUTTON1 || port->type > IPT_BUTTON10)
				continue;

			builtin = &inputmap_default_get(port->type, player)->defaultseq;
			seq_copy(&seq, input_port_seq(port, SEQ_TYPE_STANDARD));
			if (!inputmap_button_is_default(port, &seq, builtin))
				continue;

			button = port->type - IPT_BUTTON1;
			if (key_old[button] == key_new[button] && joy_old[button] == joy_new[button])
				continue;

			inputmap_seq_replace(&seq, key_old[button], key_new[button]);
			inputmap_seq_replace(&seq, joy_old[button], joy_new[button]);
			seq_copy(&port->seq, &seq);
		}
	}
}

/**
 * Setup the default codes of all the types of port from the gamepads present.
 * \param defaults Default codes before any customization of the user. It must remain valid.
 */
void inputmap_default_setup(struct advance_input_context* context, input_port_default_entry* defaults)
{
	input_port_default_entry* i;

	inputmap_default = defaults;

	for (i = defaults; i->type != IPT_END; ++i) {
		unsigned code;

		/*
		 * The pedals with a trigger don't use also the numbered buttons, to leave
		 * them to the buttons of the game. "push" is the decrement sequence.
		 */
		code = advance_input_pedal_digital_get(i->player, i->type);
		if (code != CODE_NONE || advance_input_pedal_analog_get(context, i->player, i->type))
			inputmap_gamepad_set(&i->defaultdecseq, i->player, code);
	}
}

/**
 * Setup the default codes of the ports of a game.
 */
static void inputmap_game_list_setup(input_port_entry* list)
{
	inputmap_second_stick_keys(list);
	inputmap_trigger_buttons(list);
	inputmap_second_stick_dial(list);
	/* the last one, as it keeps the codes added to the buttons by the previous ones */
	inputmap_pedal_buttons(list);
}

/**
 * Setup the controls of a game.
 * It must be called after the customization of the user for all the games, to not
 * override it, and before the one for the game.
 * \param backup Default ports of the game. They are changed in the same way, to not
 * save the codes assigned here as a customization of the user.
 */
void inputmap_game_setup(struct advance_input_context* context, input_port_entry* backup, input_port_entry* list)
{
	unsigned i;

	inputmap_game_list_setup(backup);
	inputmap_game_list_setup(list);

	for (i = 0; i < INPUT_PLAYER_MAX; ++i) {
		if (inputmap_second_stick_get(list, i))
			advance_input_second_stick_set(context, i);
	}
}

