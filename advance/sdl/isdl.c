/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2002, 2003, 2005 Andrea Mazzoleni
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

#include "isdl.h"
#include "log.h"
#include "target.h"
#include "error.h"
#include "ossdl.h"

#include "SDL.h"

#define SDL_KEY_NONE (~0U)

struct inputb_sdl_context {
	unsigned last;  /**< Last key pressed. */
	unsigned shift; /**< Shift state counter. If >0 the state is shifted. */
};

static struct inputb_sdl_context sdl_state;

static adv_device DEVICE[] = {
	{ "auto", -1, "SDL input" },
	{ 0, 0, 0 }
};

adv_error inputb_sdl_init(int inputb_id)
{
	log_std(("inputb:sdl: inputb_sdl_init(id:%d)\n", inputb_id));

	if (!os_internal_sdl_get()) {
		error_set("Unsupported without the SDL library.\n");
		return -1;
	}

	if (!os_internal_sdl_is_video_active()) {
		error_set("Not supported without the SDL video driver.\n");
		return -1;
	}

	return 0;
}

void inputb_sdl_done(void)
{
	log_std(("inputb:sdl: inputb_sdl_done()\n"));
}

adv_error inputb_sdl_enable(adv_bool graphics)
{
	log_std(("inputb:sdl: inputb_sdl_enable(graphics:%d)\n", (int)graphics));

	if (!os_internal_sdl_is_video_active()) {
		error_set("Not supported without the SDL video driver.\n");
		return -1;
	}

	sdl_state.last = SDL_KEY_NONE;
	sdl_state.shift = 0;

	return 0;
}

void inputb_sdl_disable(void)
{
	log_std(("inputb:sdl: inputb_sdl_disable()\n"));
}

adv_bool inputb_sdl_hit(void)
{
	log_debug(("inputb:sdl: inputb_sdl_count_get()\n"));

	return sdl_state.last != SDL_KEY_NONE;
}

#define SHIFT(l, u) (sdl_state.shift ? (u) : (l))

unsigned inputb_sdl_get(void)
{
	unsigned r;

	log_debug(("inputb:sdl: inputb_sdl_get()\n"));

	r = sdl_state.last;
	sdl_state.last = SDL_KEY_NONE;

	/* US keyboard mapping */
	if (sdl_state.shift) {
		switch (r) {
		case SDLK_COMMA : r = SDLK_LESS; break;
		case SDLK_PERIOD : r = SDLK_GREATER; break;
		case SDLK_SLASH : r = SDLK_QUESTION; break;
		case SDLK_MINUS : r = SDLK_UNDERSCORE; break;
		case SDLK_EQUALS : r = SDLK_PLUS; break;
		case '`' : r = '~'; break;
		case SDLK_BACKSLASH : r = '|'; break;
		case SDLK_SEMICOLON : r = SDLK_COLON; break;
		case '\'' : r = '"'; break;
		case SDLK_LEFTBRACKET : r = '{'; break;
		case SDLK_RIGHTBRACKET : r = '}'; break;
		case SDLK_0 : r = SDLK_RIGHTPAREN; break;
		case SDLK_1 : r = SDLK_EXCLAIM; break;
		case SDLK_2 : r = SDLK_AT; break;
		case SDLK_3 : r = SDLK_HASH; break;
		case SDLK_4 : r = SDLK_DOLLAR; break;
		case SDLK_5 : r = '%'; break;
		case SDLK_6 : r = SDLK_CARET; break;
		case SDLK_7 : r = SDLK_AMPERSAND; break;
		case SDLK_8 : r = SDLK_ASTERISK; break;
		case SDLK_9 : r = SDLK_LEFTPAREN; break;
		}
	}

	switch (r) {
	case SDL_KEY_NONE : return INPUTB_NONE;

	case '%' : return '%';
	case '{' : return '{';
	case '|' : return '|';
	case '}' : return '}';
	case '~' : return '~';

	case SDLK_BACKSPACE : return INPUTB_BACKSPACE;
	case SDLK_TAB : return INPUTB_TAB;
	case SDLK_RETURN : return INPUTB_ENTER;
	case SDLK_ESCAPE : return INPUTB_ESC;
	case SDLK_SPACE : return INPUTB_SPACE;
	case SDLK_EXCLAIM : return '!';
	case '"' : return '"';
	case SDLK_HASH : return '#';
	case SDLK_DOLLAR : return '$';
	case SDLK_AMPERSAND : return '&';
	case '\'' : return '\'';
	case SDLK_LEFTPAREN : return '(';
	case SDLK_RIGHTPAREN : return ')';
	case SDLK_ASTERISK : return '*';
	case SDLK_PLUS : return '+';
	case SDLK_COMMA : return ',';
	case SDLK_MINUS : return '-';
	case SDLK_PERIOD : return '.';
	case SDLK_SLASH : return '/';
	case SDLK_0 : return '0';
	case SDLK_1 : return '1';
	case SDLK_2 : return '2';
	case SDLK_3 : return '3';
	case SDLK_4 : return '4';
	case SDLK_5 : return '5';
	case SDLK_6 : return '6';
	case SDLK_7 : return '7';
	case SDLK_8 : return '8';
	case SDLK_9 : return '9';
	case SDLK_COLON : return ':';
	case SDLK_SEMICOLON : return ';';
	case SDLK_LESS : return '<';
	case SDLK_EQUALS : return '=';
	case SDLK_GREATER : return '>';
	case SDLK_QUESTION : return '?';
	case SDLK_AT : return '@';
	case SDLK_LEFTBRACKET : return '[';
	case SDLK_BACKSLASH : return '\\';
	case SDLK_RIGHTBRACKET : return ']';
	case SDLK_CARET : return '^';
	case SDLK_UNDERSCORE : return '_';
	case '`' : return '`';
	case 'a' : return SHIFT('a', 'A');
	case 'b' : return SHIFT('b', 'B');
	case 'c' : return SHIFT('c', 'C');
	case 'd' : return SHIFT('d', 'D');
	case 'e' : return SHIFT('e', 'E');
	case 'f' : return SHIFT('f', 'F');
	case 'g' : return SHIFT('g', 'G');
	case 'h' : return SHIFT('h', 'H');
	case 'i' : return SHIFT('i', 'I');
	case 'j' : return SHIFT('j', 'J');
	case 'k' : return SHIFT('k', 'K');
	case 'l' : return SHIFT('l', 'L');
	case 'm' : return SHIFT('m', 'M');
	case 'n' : return SHIFT('n', 'N');
	case 'o' : return SHIFT('o', 'O');
	case 'p' : return SHIFT('p', 'P');
	case 'q' : return SHIFT('q', 'Q');
	case 'r' : return SHIFT('r', 'R');
	case 's' : return SHIFT('s', 'S');
	case 't' : return SHIFT('t', 'T');
	case 'u' : return SHIFT('u', 'U');
	case 'v' : return SHIFT('v', 'V');
	case 'w' : return SHIFT('w', 'W');
	case 'x' : return SHIFT('x', 'X');
	case 'y' : return SHIFT('y', 'Y');
	case 'z' : return SHIFT('z', 'Z');
	case SDLK_DELETE : return INPUTB_DEL;
	case SDLK_KP_PERIOD : return '.';
	case SDLK_KP_DIVIDE : return '/';
	case SDLK_KP_MULTIPLY : return '*';
	case SDLK_KP_MINUS : return '-';
	case SDLK_KP_PLUS : return '+';
	case SDLK_KP_ENTER : return INPUTB_ENTER;
	case SDLK_KP_EQUALS : return '=';
	case SDLK_UP : return INPUTB_UP;
	case SDLK_DOWN : return INPUTB_DOWN;
	case SDLK_RIGHT : return INPUTB_RIGHT;
	case SDLK_LEFT : return INPUTB_LEFT;
	case SDLK_INSERT : return INPUTB_INS;
	case SDLK_HOME : return INPUTB_HOME;
	case SDLK_END : return INPUTB_END;
	case SDLK_PAGEUP : return INPUTB_PGUP;
	case SDLK_PAGEDOWN : return INPUTB_PGDN;
	case SDLK_F1 : return INPUTB_F1;
	case SDLK_F2 : return INPUTB_F2;
	case SDLK_F3 : return INPUTB_F3;
	case SDLK_F4 : return INPUTB_F4;
	case SDLK_F5 : return INPUTB_F5;
	case SDLK_F6 : return INPUTB_F6;
	case SDLK_F7 : return INPUTB_F7;
	case SDLK_F8 : return INPUTB_F8;
	case SDLK_F9 : return INPUTB_F9;
	case SDLK_F10 : return INPUTB_F10;
	}

	return INPUTB_NONE;
}

void inputb_sdl_event_press(unsigned code)
{
	log_debug(("inputb:sdl: inputb_sdl_event_press(%d)\n", code));

	/* modifiers must not consume the slot reserved for pending input */
	switch (code) {
	case SDLK_RSHIFT :
	case SDLK_LSHIFT :
		++sdl_state.shift;
		return;
	case SDLK_RCTRL :
	case SDLK_LCTRL :
	case SDLK_RALT :
	case SDLK_LALT :
	case SDLK_RGUI :
	case SDLK_LGUI :
	case SDLK_MODE :
	case SDLK_CAPSLOCK :
	case SDLK_NUMLOCKCLEAR :
	case SDLK_SCROLLLOCK :
		return;
	}

	if (code != SDL_KEY_NONE && sdl_state.last == SDL_KEY_NONE) {
		sdl_state.last = code;
	}
}

void inputb_sdl_event_release(unsigned code)
{
	log_debug(("inputb:sdl: inputb_sdl_event_release(%d)\n", code));

	if (code == SDLK_RSHIFT || code == SDLK_LSHIFT) {
		if (sdl_state.shift > 0)
			--sdl_state.shift;
	}
}

unsigned inputb_sdl_flags(void)
{
	return 0;
}

adv_error inputb_sdl_load(adv_conf* context)
{
	return 0;
}

void inputb_sdl_reg(adv_conf* context)
{
}

/***************************************************************************/
/* Driver */

inputb_driver inputb_sdl_driver = {
	"sdl",
	DEVICE,
	inputb_sdl_load,
	inputb_sdl_reg,
	inputb_sdl_init,
	inputb_sdl_done,
	inputb_sdl_enable,
	inputb_sdl_disable,
	inputb_sdl_flags,
	inputb_sdl_hit,
	inputb_sdl_get
};

