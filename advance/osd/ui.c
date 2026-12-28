/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2003, 2004 Andrea Mazzoleni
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

#include "glueint.h"

#include "advance.h"

/**************************************************************************/
/* Internal */

static inline adv_bool ui_alpha(adv_color_def color_def)
{
	return color_def_type_get(color_def) == adv_color_type_rgb;
}

/**
 * Put a bitmap over a layer that the GPU draws over the image.
 * The image isn't available here, so the result keeps the colors multiplied
 * by the alpha, and in the high byte how much of the image is visible.
 */
static void ui_put_layer(adv_bitmap* dst, int dst_x, int dst_y, const adv_bitmap* src)
{
	int x, y;
	int x0 = dst_x < 0 ? -dst_x : 0;
	int y0 = dst_y < 0 ? -dst_y : 0;
	int x1 = src->size_x;
	int y1 = src->size_y;

	if (dst_x + x1 > (int)dst->size_x)
		x1 = dst->size_x - dst_x;
	if (dst_y + y1 > (int)dst->size_y)
		y1 = dst->size_y - dst_y;

	for (y = y0; y < y1; ++y) {
		const uint32* s = (const uint32*)adv_bitmap_pixel(src, 0, y);
		uint32* d = (uint32*)adv_bitmap_pixel(dst, 0, dst_y + y);
		for (x = x0; x < x1; ++x) {
			unsigned a = s[x] >> 24;
			unsigned t = 255 - a;
			unsigned shift;
			uint32 r = ((d[dst_x + x] >> 24) * t + 127) / 255 << 24;

			for (shift = 0; shift < 24; shift += 8)
				r |= (((s[x] >> shift) & 0xff) * a + ((d[dst_x + x] >> shift) & 0xff) * t + 127) / 255 << shift;
			d[dst_x + x] = r;
		}
	}
}

static void ui_put_alpha(struct advance_ui_context* context, adv_bitmap* dst, int x, int y, const adv_bitmap* src, adv_color_def def)
{
	if (advance_gl_is_active())
		ui_put_layer(dst, x, y, src);
	else
		adv_bitmap_put_alpha(dst, x, y, def, src, 0, 0, src->size_x, src->size_y, context->state.buffer_def);
}

static void ui_text_center(struct advance_ui_context* context, adv_bitmap* dst, int x, int y, const char* begin, const char* end, struct ui_color cf, struct ui_color cb, adv_pixel* map, adv_color_def def)
{
	int size_x;
	int pos_x, pos_y;

	size_x = adv_font_sizex_string(context->state.ui_font, begin, end);

	pos_x = x - size_x / 2;
	pos_y = y;

	if (ui_alpha(def))
		adv_font_put_string_map(context->state.ui_font, dst, pos_x, pos_y, begin, end, map);
	else
		adv_font_put_string(context->state.ui_font, dst, pos_x, pos_y, begin, end, cf.p, cb.p);
}

static void ui_text_left(struct advance_ui_context* context, adv_bitmap* dst, int x, int y, const char* begin, const char* end, struct ui_color cf, struct ui_color cb, adv_pixel* map, adv_color_def def)
{
	int pos_x, pos_y;

	pos_x = x;
	pos_y = y;

	if (ui_alpha(def))
		adv_font_put_string_map(context->state.ui_font, dst, pos_x, pos_y, begin, end, map);
	else
		adv_font_put_string(context->state.ui_font, dst, pos_x, pos_y, begin, end, cf.p, cb.p);
}

static void ui_text_right(struct advance_ui_context* context, adv_bitmap* dst, int x, int y, const char* begin, const char* end, struct ui_color cf, struct ui_color cb, adv_pixel* map, adv_color_def def)
{
	int size_x;
	int pos_x, pos_y;

	size_x = adv_font_sizex_string(context->state.ui_font, begin, end);

	pos_x = x - size_x;
	pos_y = y;

	if (ui_alpha(def))
		adv_font_put_string_map(context->state.ui_font, dst, pos_x, pos_y, begin, end, map);
	else
		adv_font_put_string(context->state.ui_font, dst, pos_x, pos_y, begin, end, cf.p, cb.p);
}

static void ui_dft(struct advance_ui_context* context, adv_bitmap* dst, unsigned x, unsigned y, unsigned dx, unsigned dy, double* m, unsigned n, double cut1, double cut2, struct ui_color cf, struct ui_color cb, struct ui_color ct, adv_color_def def)
{
	unsigned i;
	char buffer[32];
	const char* begin;
	const char* end;
	int xv1, xv2;

	adv_bitmap_box(dst, x, y, dx, dy, 1, ct.f);

	++x;
	++y;
	dx -= 2;
	dy -= 2;

	adv_bitmap_clear(dst, x, y, dx, dy, cf.b);

	for (i = 0; i < dx; ++i) {
		int vi;
		double v;

		v = m[i * (n / 2) / (dx - 1)];

		v /= 10;

		if (v < 1E-4)
			v = 1E-4;
		if (v > 1)
			v = 1;

		v = 20.0 * log10(v);

		vi = v * dy / -80.0;
		if (vi < 0)
			vi = 0;
		if (vi > dy)
			vi = dy;

		adv_bitmap_clear(dst, x + i, y + vi, 1, dy - vi, cb.b);
	}

	xv1 = x + cut1 * 2 * dx;
	xv2 = x + cut2 * 2 * dx;

	adv_bitmap_clear(dst, xv1, y, 1, dy, ct.f);
	adv_bitmap_clear(dst, xv2, y, 1, dy, ct.f);

	adv_bitmap_clear(dst, x, y + dy / 4, dx, 1, ct.f);
	adv_bitmap_clear(dst, x, y + dy / 2, dx, 1, ct.f);
	adv_bitmap_clear(dst, x, y + dy * 3 / 4, dx, 1, ct.f);
}

static void ui_menu(struct advance_ui_context* context, adv_bitmap* dst, struct ui_menu_entry* menu_map, unsigned menu_mac, int menu_sel, struct ui_color entry_f, struct ui_color entry_b, adv_pixel* entry_map, struct ui_color select_f, struct ui_color select_b, adv_pixel* select_map, struct ui_color title_f, struct ui_color title_b, adv_pixel* title_map, adv_color_def def)
{
	int step_x, step_y;
	int border_x, border_y;
	int size_x, size_y;
	int pos_x, pos_y;
	int pos_r;
	int pos_s;
	int size_r;
	unsigned i;
	unsigned y;
	unsigned dft_dx;
	unsigned dft_dy;
	int up;
	int down;
	adv_bitmap* flat;

	step_x = adv_font_sizex(context->state.ui_font);
	step_y = adv_font_sizey(context->state.ui_font);

	dft_dx = dst->size_x * 3 / 4;
	dft_dy = dst->size_y * 2 / 5;

	border_x = step_x;
	border_y = step_y / 2;

	/* compute the size of the menu */

	size_x = border_x * 2;
	size_y = border_y * 2;

	/* search the selected position */
	pos_r = 0;
	pos_s = 0;
	for (i = 0; i < menu_mac; ++i) {
		switch (menu_map[i].type) {
		case ui_menu_text :
		case ui_menu_option :
			if (menu_sel == pos_r) {
				pos_s = i;
			}
			++pos_r;
			break;
		default :
			break;
		}
	}

	up = 0;
	down = 0;
	size_r = 0;
	pos_r = pos_s;

	while (1) {
		unsigned width;
		unsigned height;

		if (size_r == 0) {
			i = pos_r;
		} else if (up <= down && pos_r > 0) {
			i = pos_r - 1;
		} else if (up > down && pos_r + size_r < menu_mac) {
			i = pos_r + size_r;
		} else if (pos_r > 0) {
			i = pos_r - 1;
		} else if (pos_r + size_r < menu_mac) {
			i = pos_r + size_r;
		} else {
			break;
		}

		switch (menu_map[i].type) {
		case ui_menu_title :
			width = border_x * 2 + adv_font_sizex_string(context->state.ui_font, menu_map[i].text_buffer, menu_map[i].text_buffer + strlen(menu_map[i].text_buffer));
			height = step_y;
			break;
		case ui_menu_text :
			width = border_x * 2 + adv_font_sizex_string(context->state.ui_font, menu_map[i].text_buffer, menu_map[i].text_buffer + strlen(menu_map[i].text_buffer));
			height = step_y;
			break;
		case ui_menu_option :
			width = border_x * 2 + adv_font_sizex_string(context->state.ui_font, menu_map[i].text_buffer, menu_map[i].text_buffer + strlen(menu_map[i].text_buffer));
			width += border_x * 3 + adv_font_sizex_string(context->state.ui_font, menu_map[i].option_buffer, menu_map[i].option_buffer + strlen(menu_map[i].option_buffer));
			height = step_y;
			break;
		case ui_menu_dft :
			width = dft_dx;
			height = dft_dy;
			break;
		default :
			width = 0;
			height = 0;
			break;
		}

		if (size_y + height > dst->size_y)
			break;

		size_y += height;

		if (size_x < width)
			size_x = width;

		if (i == pos_r) {
			++size_r;
		} else if (i < pos_r) {
			up += height;
			--pos_r;
			++size_r;
		} else if (i > pos_r) {
			down += height;
			++size_r;
		}
	}

	if (size_x > dst->size_x)
		size_x = dst->size_x;

	/* position */
	pos_x = dst->size_x / 2 - size_x / 2;
	pos_y = dst->size_y / 2 - size_y / 2;

	if (ui_alpha(def))
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(context->state.buffer_def));
	else
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(def));

	/* put */
	adv_bitmap_box(flat, 0, 0, size_x, size_y, 1, entry_f.f);
	adv_bitmap_clear(flat, 1, 1, size_x - 2, size_y - 2, entry_b.b);

	y = border_y;

	for (i = 0; i < size_r; ++i) {
		struct ui_menu_entry* e = &menu_map[i + pos_r];
		struct ui_color cef;
		struct ui_color ceb;
		struct ui_color ctf;
		struct ui_color ctb;
		adv_pixel* cem;
		adv_pixel* ctm;

		unsigned height = e->type == ui_menu_dft ? dft_dy : step_y;
		unsigned width = size_x - 2 * border_x;

		if (i + pos_r == pos_s) {
			cef = select_f;
			ceb = select_b;
			cem = select_map;
			ctf = select_f;
			ctb = select_b;
			ctm = select_map;
		} else {
			cef = entry_f;
			ceb = entry_b;
			cem = entry_map;
			ctf = title_f;
			ctb = title_b;
			ctm = title_map;
		}

		adv_bitmap_clear(flat, border_x / 2, y, size_x - (border_x / 2) * 2, height, ceb.b);

		if (e->type == ui_menu_option) {
			const char* begin = e->text_buffer;
			const char* end = e->text_buffer + strlen(e->text_buffer);

			end = adv_font_sizex_limit(context->state.ui_font, begin, end, width);

			ui_text_left(context, flat, border_x, y, begin, end, cef, ceb, cem, def);

			width -= adv_font_sizex_string(context->state.ui_font, begin, end);

			begin = e->option_buffer;
			end = e->option_buffer + strlen(e->option_buffer);

			end = adv_font_sizex_limit(context->state.ui_font, begin, end, width);

			ui_text_right(context, flat, size_x - border_x, y, begin, end, ctf, ctb, ctm, def);
		} else if (e->type == ui_menu_title || e->type == ui_menu_text) {
			const char* begin = e->text_buffer;
			const char* end = e->text_buffer + strlen(e->text_buffer);

			adv_bool title = e->type == ui_menu_title;

			end = adv_font_sizex_limit(context->state.ui_font, begin, end, width);

			ui_text_center(context, flat, size_x / 2, y, begin, end, title ? ctf : cef, title ? ctb : ceb, title ? ctm : cem, def);
		} else if (e->type == ui_menu_dft) {
			ui_dft(context, flat, border_x, y + border_y, size_x - border_x * 2, height - border_y * 2, e->m, e->n, e->cut1, e->cut2, cef, ceb, ctf, def);
		}

		y += height;
	}

	if (ui_alpha(def))
		ui_put_alpha(context, dst, pos_x, pos_y, flat, def);
	else
		adv_bitmap_put(dst, pos_x, pos_y, flat, 0, 0, flat->size_x, flat->size_y);

	adv_bitmap_free(flat);
}

static adv_bool ui_recognize_title(const char* begin, const char* end)
{
	const char* i;

	while (begin != end && isspace(end[-1]))
		--end;

	if (begin == end)
		return 0;

	if (end[-1] == ':' && isupper(begin[0]))
		return 1;

	if (begin[0] == '-' && end[-1] == '-')
		return 1;

	for (i = begin; i != end; ++i)
		if (islower(*i))
			break;
	if (i == end && end[-1] != '.' && isupper(begin[0]))
		return 1;

	return 0;
}

static void ui_scroll(struct advance_ui_context* context, adv_bitmap* dst, char* begin, char* end, unsigned pos, struct ui_color text_f, struct ui_color text_b, adv_pixel* text_map, struct ui_color title_f, struct ui_color title_b, adv_pixel* title_map, adv_color_def def)
{
	unsigned size_r;
	unsigned size_v;
	int step_x, step_y;
	int border_x, border_y;
	int size_x, size_y;
	int pos_x, pos_y;
	int limit_x;
	char* i;
	char* start;
	unsigned n;
	adv_bitmap* flat;

	step_x = adv_font_sizex(context->state.ui_font);
	step_y = adv_font_sizey(context->state.ui_font);

	border_x = step_x;
	border_y = step_y / 2;

	/* remove unprintable chars */
	i = begin;
	while (i != end) {
		if (!((*i >= ' ' && *i <= '~') || *i == '\n'))
			*i = ' ';
		++i;
	}

	/* count size_r and compute width and wrap long line */
	limit_x = dst->size_x - 6 * border_x;
	size_r = 0;
	size_x = 0;
	i = begin;
	start = begin;
	while (i != end) {
		unsigned width;
		char* j = i;

		width = 0;
		while (j != end && *j != '\n') {
			unsigned char_width;

			char_width = adv_font_sizex_char(context->state.ui_font, *j);
			if (width + char_width > limit_x) {
				char* b = j;
				/* search first space backward */
				while (b != i && !isspace(*b))
					--b;
				if (b != i) {
					/* adjust the position */
					if (pos > size_r)
						++pos;
					/* insert a break */
					*b = '\n';
					j = b;
					break;
				}
			} else {
				width += char_width;
			}
			++j;
		}

		if (size_r == pos)
			start = i;

		++size_r;
		width = adv_font_sizex_string(context->state.ui_font, i, j);
		if (width > size_x)
			size_x = width;

		if (j != end)
			i = j + 1;
		else
			i = j;
	}

	/* size */
	size_x += 2 * border_x;
	if (size_x > dst->size_x)
		size_x = dst->size_x;
	size_v = (dst->size_y - 4 * border_y) / step_y;
	if (size_v > size_r)
		size_v = size_r;
	size_y = size_v * step_y + 2 * border_y;

	/* position */
	pos_x = dst->size_x / 2 - size_x / 2;
	pos_y = dst->size_y / 2 - size_y / 2;

	if (ui_alpha(def))
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(context->state.buffer_def));
	else
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(def));

	/* put */
	adv_bitmap_box(flat, 0, 0, size_x, size_y, 1, text_f.f);
	adv_bitmap_clear(flat, 1, 1, size_x - 2, size_y - 2, text_b.b);

	n = 0;
	i = start;
	while (i != end && n < size_v) {
		struct ui_color f;
		struct ui_color b;
		adv_pixel* m;
		char* k;
		char* j = i;
		const char* je;
		while (j != end && *j != '\n')
			++j;

		je = adv_font_sizex_limit(context->state.ui_font, i, j, size_x - 2 * border_x);

		for (k = i; k != j; ++k) {
			if (islower(*k))
				break;
		}
		if (ui_recognize_title(i, j)) {
			f = title_f;
			b = title_b;
			m = title_map;
		} else {
			f = text_f;
			b = text_b;
			m = text_map;
		}

		ui_text_left(context, flat, border_x, border_y + n * step_y, i, je, f, b, m, def);

		if (j != end)
			i = j + 1;
		else
			i = j;
		++n;
	}

	if (ui_alpha(def))
		ui_put_alpha(context, dst, pos_x, pos_y, flat, def);
	else
		adv_bitmap_put(dst, pos_x, pos_y, flat, 0, 0, flat->size_x, flat->size_y);

	adv_bitmap_free(flat);
}

static void ui_messagebox_center(struct advance_ui_context* context, adv_bitmap* dst, int x, int y, const char* begin, const char* end, struct ui_color cf, struct ui_color cb, adv_pixel* map, adv_color_def def)
{
	int border_x, border_y;
	int size_x, size_y;
	int pos_x, pos_y;
	adv_bitmap* flat;

	border_x = adv_font_sizex(context->state.ui_font);
	border_y = adv_font_sizey(context->state.ui_font) / 2;

	end = adv_font_sizex_limit(context->state.ui_font, begin, end, dst->size_x - border_x * 2);

	size_x = border_x * 2 + adv_font_sizex_string(context->state.ui_font, begin, end);
	size_y = border_y * 2 + adv_font_sizey(context->state.ui_font);

	pos_x = x - size_x / 2;
	pos_y = y - size_y / 2;

	if (ui_alpha(def))
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(context->state.buffer_def));
	else
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(def));

	adv_bitmap_box(flat, 0, 0, size_x, size_y, 1, cf.f);
	adv_bitmap_clear(flat, 1, 1, size_x - 2, size_y - 2, cb.b);

	if (ui_alpha(def))
		adv_font_put_string_map(context->state.ui_font, flat, border_x, border_y, begin, end, map);
	else
		adv_font_put_string(context->state.ui_font, flat, border_x, border_y, begin, end, cf.p, cb.p);

	if (ui_alpha(def))
		ui_put_alpha(context, dst, pos_x, pos_y, flat, def);
	else
		adv_bitmap_put(dst, pos_x, pos_y, flat, 0, 0, flat->size_x, flat->size_y);

	adv_bitmap_free(flat);
}

/**************************************************************************/
/* Commands */

void advance_ui_menu_init(struct ui_menu* menu)
{
	menu->mac = 0;
	menu->max = 256;
	menu->map = (struct ui_menu_entry*)malloc(menu->max * sizeof(struct ui_menu_entry));
}

static unsigned ui_menu_select(struct ui_menu* menu)
{
	unsigned i, count;

	count = 0;
	for (i = 0; i < menu->mac; ++i) {
		switch (menu->map[i].type) {
		case ui_menu_text :
		case ui_menu_option :
			++count;
			break;
		default :
			break;
		}
	}

	return count;
}

void advance_ui_menu_dft_insert(struct ui_menu* menu, double* m, unsigned n, double cut1, double cut2)
{
	struct ui_menu_entry* entry = &menu->map[menu->mac];

	assert(menu->mac < menu->max);
	if (menu->mac == menu->max)
		return;

	entry->type = ui_menu_dft;
	entry->m = m;
	entry->n = n;
	entry->cut1 = cut1;
	entry->cut2 = cut2;

	++menu->mac;
}

void advance_ui_menu_title_insert(struct ui_menu* menu, const char* title)
{
	struct ui_menu_entry* entry = &menu->map[menu->mac];

	assert(menu->mac < menu->max);
	if (menu->mac == menu->max)
		return;

	entry->type = ui_menu_title;
	sncpy(entry->text_buffer, sizeof(entry->text_buffer), title);

	++menu->mac;
}

unsigned advance_ui_menu_text_insert(struct ui_menu* menu, const char* text)
{
	struct ui_menu_entry* entry = &menu->map[menu->mac];

	assert(menu->mac < menu->max);
	if (menu->mac == menu->max)
		return -1;

	entry->type = ui_menu_text;
	sncpy(entry->text_buffer, sizeof(entry->text_buffer), text);

	++menu->mac;

	return ui_menu_select(menu) - 1;
}

unsigned advance_ui_menu_option_insert(struct ui_menu* menu, const char* text, const char* option)
{
	struct ui_menu_entry* entry = &menu->map[menu->mac];

	assert(menu->mac < menu->max);
	if (menu->mac == menu->max)
		return -1;

	entry->type = ui_menu_option;
	sncpy(entry->text_buffer, sizeof(entry->text_buffer), text);
	sncpy(entry->option_buffer, sizeof(entry->option_buffer), option);
	++menu->mac;

	return ui_menu_select(menu) - 1;
}

/**
 * Display a menu.
 */
unsigned advance_ui_menu_done(struct ui_menu* menu, struct advance_ui_context* context, unsigned menu_sel)
{
	unsigned count, i;

	context->state.ui_menu_flag = 1;
	free(context->state.ui_menu_map);
	context->state.ui_menu_map = menu->map;
	context->state.ui_menu_mac = menu->mac;
	context->state.ui_menu_sel = menu_sel;

	return ui_menu_select(menu);
}

/**
 * Display a message.
 * This function cannot be called from the video thread.
 */
void advance_ui_message(struct advance_ui_context* context, const char* text, ...)
{
	va_list arg;
	va_start(arg, text);
	advance_ui_message_va(context, text, arg);
	va_end(arg);
}

/**
 * Display a message.
 * This function cannot be called from the video thread.
 */
void advance_ui_message_va(struct advance_ui_context* context, const char* text, va_list arg)
{
	context->state.ui_message_flag = 1;
	context->state.ui_message_stop_time = advance_timer() + 2; /* 2 seconds */
	vsnprintf(context->state.ui_message_buffer, sizeof(context->state.ui_message_buffer), text, arg);
}

void advance_ui_direct_text(struct advance_ui_context* context, const char* text)
{
	context->state.ui_direct_text_flag = 1;
	sncpy(context->state.ui_direct_buffer, sizeof(context->state.ui_direct_buffer), text);
}

void advance_ui_direct_slow(struct advance_ui_context* context, int flag)
{
	if (context->config.ui_speedmark_flag)
		context->state.ui_direct_slow_flag = flag;
}

void advance_ui_direct_frameskip(struct advance_ui_context* context, int flag)
{
	if (context->config.ui_speedmark_flag)
		context->state.ui_direct_frameskip_flag = flag;
}

void advance_ui_direct_fast(struct advance_ui_context* context, int flag)
{
	if (context->config.ui_speedmark_flag)
		context->state.ui_direct_fast_flag = flag;
}

void advance_ui_help(struct advance_ui_context* context)
{
	context->state.ui_help_flag = !context->state.ui_help_flag;
	if (!context->state.help_image)
		context->state.ui_help_flag = 0;
}

void advance_ui_osd(struct advance_ui_context* context, const char* text, int val, int def, int min, int max)
{
	context->state.ui_osd_flag = 1;
	context->state.ui_osd_value = val;
	context->state.ui_osd_def = val;
	context->state.ui_osd_min = min;
	context->state.ui_osd_max = max;
	sncpy(context->state.ui_osd_buffer, sizeof(context->state.ui_osd_buffer), text);
}

void advance_ui_scroll(struct advance_ui_context* context, const char* begin, const char* end, int* scroll)
{
	int pos;
	unsigned size_r;
	const char* i;

	/* count size_r */
	size_r = 0;
	i = begin;
	while (i != end) {
		const char* j = i;
		while (j != end && *j != '\n')
			++j;
		++size_r;
		if (j != end)
			i = j + 1;
		else
			i = j;
	}

	if (scroll) {
		pos = *scroll;
		if (pos >= size_r)
			pos = size_r - 1;
		if (pos < 0)
			pos = 0;
		*scroll = pos;
	} else {
		pos = 0;
	}

	context->state.ui_scroll_flag = 1;
	free(context->state.ui_scroll_begin);
	context->state.ui_scroll_begin = malloc(end - begin);
	memcpy(context->state.ui_scroll_begin, begin, end - begin);
	context->state.ui_scroll_end = context->state.ui_scroll_begin + (end - begin);
	context->state.ui_scroll_pos = pos;
}

adv_bool advance_ui_buffer_active(struct advance_ui_context* context)
{
	return __atomic_load_n(&context->state.ui_extra_flag, __ATOMIC_SEQ_CST)
		|| context->state.ui_message_flag
		|| context->state.ui_help_flag
		|| context->state.ui_menu_flag
		|| context->state.ui_osd_flag
		|| context->state.ui_scroll_flag;
}

adv_bool advance_ui_direct_active(struct advance_ui_context* context)
{
	return context->state.ui_direct_text_flag
		|| context->state.ui_direct_slow_flag
		|| context->state.ui_direct_frameskip_flag
		|| context->state.ui_direct_fast_flag;
}

/**************************************************************************/
/* Update */

static void ui_message_update(struct advance_ui_context* context, adv_bitmap* dst, struct ui_color_set* color)
{
	if (context->state.ui_message_stop_time < advance_timer()) {
		context->state.ui_message_flag = 0;
	}

	ui_messagebox_center(context, dst, dst->size_x / 2, dst->size_y / 2, context->state.ui_message_buffer, context->state.ui_message_buffer + strlen(context->state.ui_message_buffer), color->ui_f, color->ui_b, color->ui_alpha, color->def);
}

#define UI_MAP_MAX 256

static void ui_help_update_key(adv_bitmap* dst, adv_bitmap* src, int x, int y, int kx, int ky, int kdx, int kdy, unsigned cf, unsigned cb, unsigned pb)
{
	unsigned cy, cx;

	for (cy = 0; cy < kdy; ++cy) {
		for (cx = 0; cx < kdx; ++cx) {
			unsigned c;
			if ((adv_bitmap_pixel_get(src, kx + cx, ky + cy)) != pb) {
				c = cf;
			} else {
				c = cb;
			}
			adv_bitmap_pixel_put(dst, x + kx + cx, y + ky + cy, c);
		}
	}
}

#define UI_HELP_GAP 10 /**< Space between the help items. */
#define UI_HELP_ANALOG_SIZE 40 /**< Size of the analog control drawings. */
#define UI_HELP_ANALOG_HOLD 15 /**< Frames to keep highlighted an analog control after its last use. */
#define UI_HELP_LABEL_GAP 2 /**< Space between an analog control and its label. */
#define UI_HELP_FONT_DX 5 /**< Width of the label characters. */
#define UI_HELP_FONT_DY 9 /**< Height of the label characters. */
#define UI_HELP_FONT_SPACE 1 /**< Space between the label characters. */

/**
 * Font of the analog control labels, for 0-9 and A-Z.
 * It's the same font of the internal keyboard image.
 */
static const unsigned char UI_HELP_FONT[36][UI_HELP_FONT_DY] = {
	{ 0x0e, 0x11, 0x13, 0x15, 0x19, 0x11, 0x11, 0x0e, 0x00 }, /* 0 */
	{ 0x04, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00 }, /* 1 */
	{ 0x0e, 0x11, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f, 0x00 }, /* 2 */
	{ 0x0e, 0x11, 0x01, 0x06, 0x01, 0x01, 0x11, 0x0e, 0x00 }, /* 3 */
	{ 0x02, 0x06, 0x06, 0x0a, 0x0a, 0x1f, 0x02, 0x07, 0x00 }, /* 4 */
	{ 0x1f, 0x10, 0x10, 0x1e, 0x01, 0x01, 0x11, 0x0e, 0x00 }, /* 5 */
	{ 0x06, 0x08, 0x10, 0x1e, 0x11, 0x11, 0x11, 0x0e, 0x00 }, /* 6 */
	{ 0x1f, 0x11, 0x01, 0x01, 0x02, 0x02, 0x04, 0x04, 0x00 }, /* 7 */
	{ 0x0e, 0x11, 0x11, 0x0e, 0x11, 0x11, 0x11, 0x0e, 0x00 }, /* 8 */
	{ 0x0e, 0x11, 0x11, 0x11, 0x0f, 0x01, 0x02, 0x0c, 0x00 }, /* 9 */
	{ 0x00, 0x04, 0x0a, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x00 }, /* A */
	{ 0x00, 0x1e, 0x11, 0x11, 0x1e, 0x11, 0x11, 0x1e, 0x00 }, /* B */
	{ 0x00, 0x0e, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0e, 0x00 }, /* C */
	{ 0x00, 0x1c, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1c, 0x00 }, /* D */
	{ 0x00, 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x1f, 0x00 }, /* E */
	{ 0x00, 0x1f, 0x10, 0x10, 0x1e, 0x10, 0x10, 0x10, 0x00 }, /* F */
	{ 0x00, 0x0e, 0x11, 0x10, 0x13, 0x11, 0x11, 0x0f, 0x00 }, /* G */
	{ 0x00, 0x11, 0x11, 0x11, 0x1f, 0x11, 0x11, 0x11, 0x00 }, /* H */
	{ 0x00, 0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1f, 0x00 }, /* I */
	{ 0x00, 0x07, 0x01, 0x01, 0x01, 0x11, 0x11, 0x0e, 0x00 }, /* J */
	{ 0x00, 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11, 0x00 }, /* K */
	{ 0x00, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1f, 0x00 }, /* L */
	{ 0x00, 0x11, 0x1b, 0x15, 0x15, 0x11, 0x11, 0x11, 0x00 }, /* M */
	{ 0x00, 0x11, 0x19, 0x19, 0x15, 0x13, 0x13, 0x11, 0x00 }, /* N */
	{ 0x00, 0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e, 0x00 }, /* O */
	{ 0x00, 0x1e, 0x11, 0x11, 0x1e, 0x10, 0x10, 0x10, 0x00 }, /* P */
	{ 0x00, 0x0e, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e, 0x03 }, /* Q */
	{ 0x00, 0x1e, 0x11, 0x11, 0x1e, 0x14, 0x12, 0x11, 0x00 }, /* R */
	{ 0x00, 0x0e, 0x11, 0x10, 0x0e, 0x01, 0x11, 0x0e, 0x00 }, /* S */
	{ 0x00, 0x1f, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x00 }, /* T */
	{ 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0e, 0x00 }, /* U */
	{ 0x00, 0x11, 0x11, 0x11, 0x0a, 0x0a, 0x04, 0x04, 0x00 }, /* V */
	{ 0x00, 0x11, 0x11, 0x11, 0x15, 0x15, 0x1b, 0x11, 0x00 }, /* W */
	{ 0x00, 0x11, 0x11, 0x0a, 0x04, 0x0a, 0x11, 0x11, 0x00 }, /* X */
	{ 0x00, 0x11, 0x11, 0x0a, 0x04, 0x04, 0x04, 0x04, 0x00 }, /* Y */
	{ 0x00, 0x1f, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1f, 0x00 }, /* Z */
};

struct ui_help_item {
	int x; /**< Position in the help panel. */
	int y;
	int dx; /**< Size. */
	int dy;
	unsigned row; /**< Row in the help panel. */
};

static void ui_help_fill(adv_bitmap* dst, int x, int y, int dx, int dy, adv_pixel c)
{
	int cx, cy;

	for (cy = y; cy < y + dy; ++cy)
		for (cx = x; cx < x + dx; ++cx)
			adv_bitmap_pixel_put(dst, cx, cy, c);
}

static void ui_help_rect(adv_bitmap* dst, int x, int y, int dx, int dy, adv_pixel cf, adv_pixel cb)
{
	ui_help_fill(dst, x, y, dx, dy, cf);
	ui_help_fill(dst, x + 1, y + 1, dx - 2, dy - 2, cb);
}

/**
 * Get the width of a label.
 */
static int ui_help_text_size(const char* s)
{
	int n = strlen(s);

	if (n == 0)
		return 0;

	return n * (UI_HELP_FONT_DX + UI_HELP_FONT_SPACE) - UI_HELP_FONT_SPACE;
}

/**
 * Draw a label in uppercase. Characters not in the font are drawn as spaces.
 */
static void ui_help_text(adv_bitmap* dst, int x, int y, const char* s, adv_pixel c)
{
	for (; *s; ++s) {
		int ch = toupper((unsigned char)*s);
		int index = -1;

		if (ch >= '0' && ch <= '9')
			index = ch - '0';
		else if (ch >= 'A' && ch <= 'Z')
			index = 10 + ch - 'A';

		if (index >= 0) {
			int cx, cy;
			for (cy = 0; cy < UI_HELP_FONT_DY; ++cy)
				for (cx = 0; cx < UI_HELP_FONT_DX; ++cx)
					if ((UI_HELP_FONT[index][cy] & (0x10 >> cx)) != 0)
						adv_bitmap_pixel_put(dst, x + cx, y + cy, c);
		}

		x += UI_HELP_FONT_DX + UI_HELP_FONT_SPACE;
	}
}

/**
 * Draw a disk with a border.
 */
static void ui_help_circle(adv_bitmap* dst, int cx, int cy, int r, adv_pixel cf, adv_pixel cb)
{
	int x, y;

	for (y = -r; y <= r; ++y) {
		for (x = -r; x <= r; ++x) {
			int d = x * x + y * y;
			if (d <= (r - 1) * (r - 1))
				adv_bitmap_pixel_put(dst, cx + x, cy + y, cb);
			else if (d <= r * r)
				adv_bitmap_pixel_put(dst, cx + x, cy + y, cf);
		}
	}
}

static void ui_help_line(adv_bitmap* dst, int x0, int y0, int x1, int y1, adv_pixel c)
{
	int dx = abs(x1 - x0);
	int dy = -abs(y1 - y0);
	int sx = x0 < x1 ? 1 : -1;
	int sy = y0 < y1 ? 1 : -1;
	int err = dx + dy;

	while (1) {
		int e2;

		adv_bitmap_pixel_put(dst, x0, y0, c);
		if (x0 == x1 && y0 == y1)
			break;
		e2 = 2 * err;
		if (e2 >= dy) {
			err += dy;
			x0 += sx;
		}
		if (e2 <= dx) {
			err += dx;
			y0 += sy;
		}
	}
}

/**
 * Scale an analog position from -65536/65536 to -range/range.
 */
static int ui_help_scale(int v, int range)
{
	if (v > 65536)
		v = 65536;
	if (v < -65536)
		v = -65536;
	return v * range / 65536;
}

/**
 * Draw an analog control.
 * \param x, y Upper left corner of the drawing.
 * \param cf Color of the borders.
 * \param cb Color of the background.
 * \param ci Color of the position indicator.
 */
static void ui_help_analog(adv_bitmap* dst, int x, int y, const struct mame_analog_map_entry* a, adv_pixel cf, adv_pixel cb, adv_pixel ci)
{
	const int s = UI_HELP_ANALOG_SIZE;
	const int c = s / 2;
	const int r = c - 2;
	int px, py;
	double fx, fy, l;

	switch (a->kind) {
	case MAME_ANALOG_STICK :
		ui_help_circle(dst, x + c, y + c, r, cf, cb);
		ui_help_line(dst, x + c - 2, y + c, x + c + 2, y + c, cf);
		ui_help_line(dst, x + c, y + c - 2, x + c, y + c + 2, cf);
		/* the stick moves in a circle, also when the two axes are at the extremes */
		fx = a->x / 65536.0;
		fy = a->y / 65536.0;
		l = sqrt(fx * fx + fy * fy);
		if (l > 1) {
			fx /= l;
			fy /= l;
		}
		px = x + c + (int)(fx * (r - 4));
		py = y + c + (int)(fy * (r - 4));
		ui_help_fill(dst, px - 2, py - 2, 5, 5, ci);
		break;
	case MAME_ANALOG_SLIDER_X :
		ui_help_rect(dst, x + 1, y + c - 6, s - 2, 13, cf, cb);
		ui_help_line(dst, x + c, y + c - 6, x + c, y + c - 4, cf);
		ui_help_line(dst, x + c, y + c + 4, x + c, y + c + 6, cf);
		px = x + c + ui_help_scale(a->x, c - 5);
		ui_help_fill(dst, px - 2, y + c - 4, 5, 9, ci);
		break;
	case MAME_ANALOG_SLIDER_Y :
		ui_help_rect(dst, x + c - 6, y + 1, 13, s - 2, cf, cb);
		ui_help_line(dst, x + c - 6, y + c, x + c - 4, y + c, cf);
		ui_help_line(dst, x + c + 4, y + c, x + c + 6, y + c, cf);
		py = y + c + ui_help_scale(a->y, c - 5);
		ui_help_fill(dst, x + c - 4, py - 2, 9, 5, ci);
		break;
	case MAME_ANALOG_PEDAL :
		ui_help_rect(dst, x + c - 7, y + 1, 15, s - 2, cf, cb);
		py = ui_help_scale(a->y, s - 6);
		if (py > 0)
			ui_help_fill(dst, x + c - 5, y + s - 3 - py, 11, py, ci);
		break;
	case MAME_ANALOG_DIAL :
		ui_help_circle(dst, x + c, y + c, r, cf, cb);
		/* the notch shows the position in the turn */
		l = a->x * 2 * M_PI / 65536;
		px = x + c + (int)(sin(l) * (r - 4));
		py = y + c - (int)(cos(l) * (r - 4));
		ui_help_line(dst, x + c, y + c, px, py, ci);
		ui_help_fill(dst, px - 2, py - 2, 5, 5, ci);
		break;
	case MAME_ANALOG_BALL :
		ui_help_circle(dst, x + c, y + c, r, cf, cb);
		ui_help_fill(dst, x + c - 1, y + c - 1, 3, 3, cf);
		/* the vector shows the direction and the speed of the movement */
		if (a->x != 0 || a->y != 0) {
			fx = a->x;
			fy = a->y;
			l = sqrt(fx * fx + fy * fy);
			if (l * 3 > r - 4) {
				fx = fx * (r - 4) / l;
				fy = fy * (r - 4) / l;
			} else {
				fx *= 3;
				fy *= 3;
			}
			px = x + c + (int)fx;
			py = y + c + (int)fy;
			ui_help_line(dst, x + c, y + c, px, py, ci);
			ui_help_fill(dst, px - 2, py - 2, 5, 5, ci);
		}
		break;
	case MAME_ANALOG_GUN :
		ui_help_rect(dst, x + 1, y + 6, s - 2, s - 12, cf, cb);
		/* the crosshair arms must stay inside the drawing area */
		px = x + c + ui_help_scale(a->x, c - 8);
		py = y + c + ui_help_scale(a->y, c - 12);
		ui_help_line(dst, px - 4, py, px - 2, py, ci);
		ui_help_line(dst, px + 2, py, px + 4, py, ci);
		ui_help_line(dst, px, py - 4, px, py - 2, ci);
		ui_help_line(dst, px, py + 2, px, py + 4, ci);
		adv_bitmap_pixel_put(dst, px, py, ci);
		break;
	}
}

/**
 * Place the analog controls in rows below the keyboard.
 * \param item Items to place.
 * \param mac Number of items.
 * \param keyboard_x, keyboard_y Size of the keyboard image.
 * \param max_x, max_y Max size of the help panel.
 * \param panel_x, panel_y Size of the help panel computed.
 * \return Number of items placed. The items not fitting in the panel are not placed.
 */
static unsigned ui_help_layout(struct ui_help_item* item, unsigned mac, int keyboard_x, int keyboard_y, int max_x, int max_y, int* panel_x, int* panel_y)
{
	int row_width[UI_ANALOG_MAX];
	unsigned row;
	unsigned i;
	int x, y, h;

	if (max_x < keyboard_x)
		max_x = keyboard_x;

	*panel_x = keyboard_x;
	*panel_y = keyboard_y;

	row = 0;
	x = 0;
	y = keyboard_y + UI_HELP_GAP;
	h = 0;
	for (i = 0; i < mac; ++i) {
		if (x != 0 && x + UI_HELP_GAP + item[i].dx > max_x) {
			/* start a new row */
			++row;
			x = 0;
			y += h + UI_HELP_GAP;
			h = 0;
		}

		if (y + item[i].dy > max_y)
			break;

		if (x != 0)
			x += UI_HELP_GAP;
		item[i].x = x;
		item[i].y = y;
		item[i].row = row;
		x += item[i].dx;
		if (h < item[i].dy)
			h = item[i].dy;
		row_width[row] = x;
		if (*panel_x < x)
			*panel_x = x;
		*panel_y = y + h;
	}

	mac = i;

	/* center each row */
	for (i = 0; i < mac; ++i)
		item[i].x += (*panel_x - row_width[item[i].row]) / 2;

	return mac;
}

static adv_pixel ui_help_player_color(struct ui_color_set* color, unsigned player)
{
	switch (player) {
	case 1 : return color->help_p1.b;
	case 2 : return color->help_p2.b;
	case 3 : return color->help_p3.b;
	case 4 : return color->help_p4.b;
	}

	return color->help_c.b;
}

static adv_pixel ui_help_player_indicator(struct ui_color_set* color, unsigned player)
{
	switch (player) {
	case 1 : return color->help_p1.f;
	case 2 : return color->help_p2.f;
	case 3 : return color->help_p3.f;
	case 4 : return color->help_p4.f;
	}

	return color->help_c.f;
}

static void ui_help_update(struct advance_ui_context* context, adv_bitmap* dst, struct ui_color_set* color)
{
	int size_x;
	int size_y;
	int pos_x;
	int pos_y;
	int keyboard_x;
	unsigned cx;
	unsigned cy;
	unsigned i;
	unsigned pb;
	char msg_buffer[256];
	adv_bitmap* flat;
	adv_color_def def = color->def;
	struct ui_help_item item[UI_ANALOG_MAX];
	char label[UI_ANALOG_MAX][64];
	unsigned item_mac;

	struct mame_digital_map_entry digital_map[UI_MAP_MAX];
	unsigned digital_mac;
	struct mame_analog_map_entry analog_map[UI_ANALOG_MAX];
	unsigned analog_mac;

	mame_ui_input_map(&digital_mac, digital_map, UI_MAP_MAX);
	mame_ui_analog_map(&analog_mac, analog_map, UI_ANALOG_MAX);

	/* the analog controls are placed below the keyboard, with their label */
	for (i = 0; i < analog_mac; ++i) {
		unsigned j;

		/* add the player only if the same control is present more times */
		for (j = 0; j < analog_mac; ++j)
			if (j != i && strcmp(analog_map[j].name, analog_map[i].name) == 0)
				break;
		if (j < analog_mac)
			snprintf(label[i], sizeof(label[i]), "P%d %s", analog_map[i].player, analog_map[i].name);
		else
			sncpy(label[i], sizeof(label[i]), analog_map[i].name);

		item[i].dx = ui_help_text_size(label[i]);
		if (item[i].dx < UI_HELP_ANALOG_SIZE)
			item[i].dx = UI_HELP_ANALOG_SIZE;
		item[i].dy = UI_HELP_ANALOG_SIZE + UI_HELP_LABEL_GAP + UI_HELP_FONT_DY;
	}

	pos_y = dst->size_y / 8;

	item_mac = ui_help_layout(item, analog_mac, context->state.help_image->size_x, context->state.help_image->size_y, dst->size_x - 2 * UI_HELP_GAP, dst->size_y - pos_y, &size_x, &size_y);

	pos_x = dst->size_x / 2 - size_x / 2;
	keyboard_x = (size_x - context->state.help_image->size_x) / 2;

	if (ui_alpha(def))
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(context->state.buffer_def));
	else
		flat = adv_bitmap_alloc(size_x, size_y, color_def_bytes_per_pixel_get(def));

	pb = 0; /* black on RGB format */

	ui_help_fill(flat, 0, 0, size_x, size_y, color->ui_b.b);

	for (cy = 0; cy < context->state.help_image->size_y; ++cy)
		for (cx = 0; cx < context->state.help_image->size_x; ++cx)
			if (adv_bitmap_pixel_get(context->state.help_image, cx, cy) != pb)
				adv_bitmap_pixel_put(flat, keyboard_x + cx, cy, color->ui_f.f);

	msg_buffer[0] = 0;

	for (i = 0; i < digital_mac; ++i) {
		unsigned j;
		adv_bool pred_not = 0;

		/* the name of the analog ports is reported by the analog control drawings */
		if (digital_map[i].port_state && !port_type_is_analog(MAME_PORT_TYPE_GET(digital_map[i].port))) {
			struct mame_port* p;
			p = mame_port_find(digital_map[i].port);
			if (p) {
				unsigned k;

				/* add the port name only one time */
				/* if the port list is broken, a port name may appers more than one time */

				/* different controls may share the same port, like the service */
				/* buttons of a cabinet, skip only a pressed one with the same name */
				for (k = 0; k < i; ++k)
					if (digital_map[k].port == digital_map[i].port
						&& digital_map[k].port_state
						&& (digital_map[k].name == digital_map[i].name
						|| (digital_map[k].name && digital_map[i].name && strcmp(digital_map[k].name, digital_map[i].name) == 0)))
						break;

				if (k == i) {
					if (msg_buffer[0])
						sncat(msg_buffer, sizeof(msg_buffer), ", ");
					sncat(msg_buffer, sizeof(msg_buffer), p->desc);
					if (digital_map[i].name) {
						sncat(msg_buffer, sizeof(msg_buffer), " (");
						sncat(msg_buffer, sizeof(msg_buffer), digital_map[i].name);
						sncat(msg_buffer, sizeof(msg_buffer), ")");
					}
				}
			}
		}

		for (j = 0; j < MAME_INPUT_MAP_MAX && digital_map[i].seq[j] != DIGITAL_SPECIAL_NONE; ++j) {
			if (!pred_not) {
				unsigned k;
				unsigned ckf;
				unsigned ckb;

				if (mame_port_is_ui(digital_map[i].port))
					ckb = color->help_u.b;
				else
					ckb = ui_help_player_color(color, mame_port_player(digital_map[i].port));
				ckf = color->ui_f.f;

				if (digital_map[i].port_state) {
					ckf = color->ui_f.f;
					ckb = color->ui_f.b;
				}

				for (k = 0; k < context->config.help_mac; ++k) {
					if (context->config.help_map[k].code == digital_map[i].seq[j]) {
						struct help_entry* h = context->config.help_map + k;
						ui_help_update_key(flat, context->state.help_image, keyboard_x, 0, h->x, h->y, h->dx, h->dy, ckf, ckb, pb);
					}
				}
			}

			pred_not = digital_map[i].seq[j] == DIGITAL_SPECIAL_NOT;
		}
	}

	for (i = 0; i < item_mac; ++i) {
		const struct mame_analog_map_entry* a = &analog_map[i];
		adv_pixel cb;
		adv_pixel ci;

		/* keep the control highlighted for some frames to make visible also short movements */
		if (a->active)
			context->state.analog_hold[i] = UI_HELP_ANALOG_HOLD;
		else if (context->state.analog_hold[i] > 0)
			--context->state.analog_hold[i];

		if (context->state.analog_hold[i] > 0) {
			cb = color->ui_f.b;
			ci = ui_help_player_indicator(color, a->player);

			if (msg_buffer[0])
				sncat(msg_buffer, sizeof(msg_buffer), ", ");
			sncat(msg_buffer, sizeof(msg_buffer), a->desc);
		} else {
			cb = ui_help_player_color(color, a->player);
			ci = color->ui_f.f;
		}

		/* Keep the pedal track neutral so only the fill shows pedal travel. */
		if (a->kind == MAME_ANALOG_PEDAL) {
			cb = color->ui_f.b;
			ci = ui_help_player_indicator(color, a->player);
		}

		ui_help_analog(flat, item[i].x + (item[i].dx - UI_HELP_ANALOG_SIZE) / 2, item[i].y, a, color->ui_f.f, cb, ci);
		ui_help_text(flat, item[i].x + (item[i].dx - ui_help_text_size(label[i])) / 2, item[i].y + UI_HELP_ANALOG_SIZE + UI_HELP_LABEL_GAP, label[i], color->ui_f.f);
	}

	if (ui_alpha(def))
		ui_put_alpha(context, dst, pos_x, pos_y, flat, def);
	else
		adv_bitmap_put(dst, pos_x, pos_y, flat, 0, 0, flat->size_x, flat->size_y);

	adv_bitmap_free(flat);

	if (msg_buffer[0])
		ui_messagebox_center(context, dst, dst->size_x / 2, pos_y + size_y + adv_font_sizey(context->state.ui_font) * 2, msg_buffer, msg_buffer + strlen(msg_buffer), color->ui_f, color->ui_b, color->ui_alpha, color->def);
}

static void ui_menu_update(struct advance_ui_context* context, adv_bitmap* dst, struct ui_color_set* color)
{
	ui_menu(context, dst, context->state.ui_menu_map, context->state.ui_menu_mac, context->state.ui_menu_sel, color->ui_f, color->ui_b, color->ui_alpha, color->select_f, color->select_b, color->select_alpha, color->title_f, color->title_b, color->title_alpha, color->def);

	free(context->state.ui_menu_map);
	context->state.ui_menu_map = 0;
	context->state.ui_menu_flag = 0;
}

static void ui_osd_update(struct advance_ui_context* context, adv_bitmap* dst, struct ui_color_set* color)
{
	unsigned pos_x, pos_y;

	pos_x = dst->size_x / 2;
	pos_y = dst->size_y * 7 / 8;

	ui_messagebox_center(context, dst, pos_x, pos_y, context->state.ui_osd_buffer, context->state.ui_osd_buffer + strlen(context->state.ui_osd_buffer), color->ui_f, color->ui_b, color->ui_alpha, color->def);

	context->state.ui_osd_flag = 0;
}

static void ui_scroll_update(struct advance_ui_context* context, adv_bitmap* dst, struct ui_color_set* color)
{
	ui_scroll(context, dst, context->state.ui_scroll_begin, context->state.ui_scroll_end, context->state.ui_scroll_pos, color->ui_f, color->ui_b, color->ui_alpha, color->title_f, color->title_b, color->title_alpha, color->def);

	context->state.ui_scroll_flag = 0;
}

/**
 * Size of the direct text along its direction, also when rotated.
 */
static unsigned ui_direct_text_size(struct advance_ui_context* context, const char* begin, const char* end)
{
	if ((context->config.ui_font_orientation & OSD_ORIENTATION_SWAP_XY) != 0)
		return adv_font_sizey_string(context->state.ui_font_oriented, begin, end);
	else
		return adv_font_sizex_string(context->state.ui_font_oriented, begin, end);
}

/**
 * Draw a piece of the direct text at an offset along the line.
 * The text is cut at the border of the screen.
 */
static void ui_direct_text_put(struct advance_ui_context* context, adv_bitmap* dst, struct ui_color_set* color, unsigned line, unsigned offset, const char* begin, const char* end)
{
	adv_font* font = context->state.ui_font_oriented;
	unsigned orientation = context->config.ui_font_orientation;
	int pos_x, pos_y;

	if ((orientation & OSD_ORIENTATION_SWAP_XY) != 0) {
		if (offset >= dst->size_y)
			return;
		end = adv_font_sizey_limit(font, begin, end, dst->size_y - offset);
		pos_x = line * adv_font_sizex(font);
		pos_y = offset;
	} else {
		if (offset >= dst->size_x)
			return;
		end = adv_font_sizex_limit(font, begin, end, dst->size_x - offset);
		pos_x = offset;
		pos_y = line * adv_font_sizey(font);
	}

	if (begin == end)
		return;

	if ((orientation & OSD_ORIENTATION_FLIP_X) != 0) {
		pos_x = dst->size_x - 1 - pos_x;
	}
	if ((orientation & OSD_ORIENTATION_FLIP_Y) != 0) {
		pos_y = dst->size_y - 1 - pos_y;
	}

	adv_font_put_string_oriented(font, dst, pos_x, pos_y, begin, end, color->ui_f.p, color->ui_b.p, orientation);
}

/**
 * Draw each line of the direct text in the top left corner.
 * Tabs split a line in a label, a value and a unit. The values are
 * right aligned in a column after the longest label, and the units
 * follow in a column of their own.
 */
static void ui_direct_text_update(struct advance_ui_context* context, adv_bitmap* dst, struct ui_color_set* color)
{
	static const char spaces[] = "                                                                ";
	adv_font* font = context->state.ui_font_oriented;
	const char* begin;
	unsigned width[3];
	unsigned line_max;
	unsigned space;
	unsigned box;
	unsigned count;
	unsigned line;
	unsigned i;

	if ((context->config.ui_font_orientation & OSD_ORIENTATION_SWAP_XY) != 0)
		line_max = dst->size_x / adv_font_sizex(font);
	else
		line_max = dst->size_y / adv_font_sizey(font);

	/* the widest label, value and unit */
	for (i = 0; i < 3; ++i)
		width[i] = 0;
	for (begin = context->state.ui_direct_buffer; *begin; ) {
		const char* next = begin + strcspn(begin, "\n");
		for (i = 0; i < 3 && begin <= next; ++i) {
			const char* end = begin + strcspn(begin, "\t\n");
			unsigned size = ui_direct_text_size(context, begin, end);
			if (width[i] < size)
				width[i] = size;
			begin = end + 1;
		}
		begin = *next ? next + 1 : next;
	}

	/* a space after the labels and at the end of the box */
	space = ui_direct_text_size(context, spaces, spaces + 1);
	box = width[0] + space + width[1] + width[2] + space;
	count = (box + space - 1) / space;
	if (count > sizeof(spaces) - 1)
		count = sizeof(spaces) - 1;

	/* the lines that don't fit are dropped */
	begin = context->state.ui_direct_buffer;
	for (line = 0; *begin && line < line_max; ++line) {
		const char* next = begin + strcspn(begin, "\n");
		unsigned offset = 0;

		/* the background of the whole box, the text is drawn over it */
		ui_direct_text_put(context, dst, color, line, 0, spaces, spaces + count);

		for (i = 0; i < 3 && begin <= next; ++i) {
			const char* end = begin + strcspn(begin, "\t\n");

			if (i == 1)
				offset = width[0] + space + width[1] - ui_direct_text_size(context, begin, end);
			else if (i == 2)
				offset = width[0] + space + width[1];

			ui_direct_text_put(context, dst, color, line, offset, begin, end);
			begin = end + 1;
		}

		begin = *next ? next + 1 : next;
	}

	context->state.ui_direct_text_flag = 0;
}

static void bitmap_h_set(uint8* dst_ptr, unsigned dp, unsigned count, unsigned color)
{
	if (dp == 1) {
		uint8* dst8 = (uint8*)dst_ptr;
		while (count) {
			*dst8++ = color;
			--count;
		}
	} else if (dp == 2) {
		uint16* dst16 = (uint16*)dst_ptr;
		while (count) {
			*dst16++ = color;
			--count;
		}
	} else if (dp == 4) {
		uint32* dst32 = (uint32*)dst_ptr;
		while (count) {
			*dst32++ = color;
			--count;
		}
	} else {
		uint8* dst8 = (uint8*)dst_ptr;
		while (count) {
			cpu_uint_write(dst8, dp, color);
			dst8 += dp;
			--count;
		}
	}
}

static void adv_bitmap_mark_ur(adv_bitmap* dst, int x, int y, int d, unsigned color)
{
	unsigned dp;
	unsigned ds;
	uint8* dst_ptr;
	unsigned i;
	unsigned c;
	unsigned s;

	if (x < 0 || y < 0)
		return;
	if (x + d > dst->size_x || y + d > dst->size_y)
		return;
	if (d <= 0)
		return;

	c = d / 2;
	s = (d + 1) / 2;

	dp = dst->bytes_per_pixel;
	ds = dst->bytes_per_scanline + dp;

	dst_ptr = adv_bitmap_pixel(dst, x, y);

	for (i = 0; i < d; ++i) {
		bitmap_h_set(dst_ptr, dp, c, color);
		dst_ptr += ds;
		if (i >= s)
			--c;
	}
}

static void adv_bitmap_mark_lr(adv_bitmap* dst, int x, int y, int d, unsigned color)
{
	unsigned dp;
	unsigned ds;
	uint8* dst_ptr;
	unsigned i;
	unsigned c;
	unsigned s;

	if (x < 0 || y < 0)
		return;
	if (x + d > dst->size_x || y + d > dst->size_y)
		return;
	if (d <= 0)
		return;

	c = d / 2;
	s = (d + 1) / 2;

	dp = dst->bytes_per_pixel;
	ds = dst->bytes_per_scanline - dp;

	dst_ptr = adv_bitmap_pixel(dst, x, y + d - 1);

	for (i = 0; i < d; ++i) {
		bitmap_h_set(dst_ptr, dp, c, color);
		dst_ptr -= ds;
		if (i >= s)
			--c;
	}
}

static void adv_bitmap_mark_ul(adv_bitmap* dst, int x, int y, int d, unsigned color)
{
	unsigned dp;
	unsigned ds;
	uint8* dst_ptr;
	unsigned i;
	unsigned c;
	unsigned s;

	if (x < 0 || y < 0)
		return;
	if (x + d > dst->size_x || y + d > dst->size_y)
		return;
	if (d <= 0)
		return;

	c = d / 2;
	s = (d + 1) / 2;

	dp = dst->bytes_per_pixel;
	ds = dst->bytes_per_scanline - dp;

	dst_ptr = adv_bitmap_pixel(dst, x + c, y);

	for (i = 0; i < d; ++i) {
		bitmap_h_set(dst_ptr, dp, c, color);
		dst_ptr += ds;
		if (i >= s) {
			dst_ptr += dp;
			--c;
		}
	}
}

static void adv_bitmap_mark_ll(adv_bitmap* dst, int x, int y, int d, unsigned color)
{
	unsigned dp;
	unsigned ds;
	uint8* dst_ptr;
	unsigned i;
	unsigned c;
	unsigned s;

	if (x < 0 || y < 0)
		return;
	if (x + d > dst->size_x || y + d > dst->size_y)
		return;
	if (d <= 0)
		return;

	c = d / 2;
	s = (d + 1) / 2;

	dp = dst->bytes_per_pixel;
	ds = dst->bytes_per_scanline + dp;

	dst_ptr = adv_bitmap_pixel(dst, x + c, y + d - 1);

	for (i = 0; i < d; ++i) {
		bitmap_h_set(dst_ptr, dp, c, color);
		dst_ptr -= ds;
		if (i >= s) {
			dst_ptr += dp;
			--c;
		}
	}
}

static void ui_direct_mark_update(struct advance_ui_context* context, adv_bitmap* dst, adv_pixel color)
{
	int size;
	int pos_x;
	int pos_y;
	unsigned orientation;

	orientation = context->config.ui_font_orientation;

	if ((orientation & OSD_ORIENTATION_SWAP_XY) != 0) {
		size = dst->size_y / 20;
		pos_x = 0;
		pos_y = dst->size_y - size;
	} else {
		size = dst->size_x / 20;
		pos_x = dst->size_x - size;
		pos_y = 0;
	}

	if ((orientation & OSD_ORIENTATION_FLIP_X) != 0) {
		pos_x = dst->size_x - size - pos_x;
	}
	if ((orientation & OSD_ORIENTATION_FLIP_Y) != 0) {
		pos_y = dst->size_y - size - pos_y;
	}

	if ((orientation & OSD_ORIENTATION_SWAP_XY) != 0) {
		orientation ^= OSD_ORIENTATION_FLIP_X | OSD_ORIENTATION_FLIP_Y;
	}

	if ((orientation & OSD_ORIENTATION_FLIP_Y) != 0) {
		if ((orientation & OSD_ORIENTATION_FLIP_X) != 0) {
			adv_bitmap_mark_ll(dst, pos_x, pos_y, size, color);
		} else {
			adv_bitmap_mark_lr(dst, pos_x, pos_y, size, color);
		}
	} else {
		if ((orientation & OSD_ORIENTATION_FLIP_X) != 0) {
			adv_bitmap_mark_ul(dst, pos_x, pos_y, size, color);
		} else {
			adv_bitmap_mark_ur(dst, pos_x, pos_y, size, color);
		}
	}
}

static void ui_color_rgb_set(struct ui_color* color, const adv_color_rgb* c, adv_color_def color_def, adv_color_def buffer_def, unsigned translucency, adv_pixel* background)
{
	color->c = *c;
	color->p = pixel_make_from_def(c->red, c->green, c->blue, color_def);
	color->f = alpha_make_from_def(c->red, c->green, c->blue, 255, buffer_def);
	if (background)
		color->b = *background;
	else
		color->b = alpha_make_from_def(c->red, c->green, c->blue, translucency, buffer_def);
}

static void ui_color_alpha_set(adv_pixel* map, const adv_color_rgb* fore, const adv_color_rgb* back, adv_color_def buffer_def, unsigned translucency)
{
	unsigned i;
	int t;

	int red_shift, green_shift, blue_shift, alpha_shift;
	adv_pixel red_mask, green_mask, blue_mask, alpha_mask;
	union adv_color_def_union udef;

	udef.ordinal = buffer_def;
	rgb_shiftmask_get(&red_shift, &red_mask, udef.nibble.red_len, udef.nibble.red_pos);
	rgb_shiftmask_get(&green_shift, &green_mask, udef.nibble.green_len, udef.nibble.green_pos);
	rgb_shiftmask_get(&blue_shift, &blue_mask, udef.nibble.blue_len, udef.nibble.blue_pos);
	alpha_shiftmask_get(&alpha_shift, &alpha_mask, buffer_def);

	t = translucency;

	for (i = 0; i < 256; ++i) {
		int cr, cg, cb, ca;
		double F, B, A;
		double I, T;
		double a, b, c;

		/*
		        I = ui foreground/background alpha channel
		        T = ui/game alpha channel

		        a = ui foreground component
		        b = ui background component
		        c = game component

		        the color is computed with

		        a * UI_FOREGROUND + b * UI_BACKGROUND + c * GAME

		        with the corner conditions :

		        T=1 -> a=I,b=1-I,c=0
		        T=0 -> a=I,b=0,c=1-I
		        I=0 -> a=0,b=T,c=1-T
		        I=1 -> a=1,b=0,c=0

		        where always a+b+c = 1

		        the following relations are arbitrarily chosen :

		        a = I
		        b = T * (1-I)
		        c = (1-T) * (1-I)
		 */

		I = i / 255.0;
		T = t / 255.0;

		a = I;
		b = T * (1 - I);
		c = (1 - T) * (1 - I);

		A = 1 - c; /* alpha channel */
		if (A == 0) {
			F = 0;
			B = 0;
		} else {
			/* the alpha component is implicitely applied */
			F = a / A;
			B = b / A;
		}

		cr = fore->red * F + back->red * B;
		cg = fore->green * F + back->green * B;
		cb = fore->blue * F + back->blue * B;
		ca = 255 * A;

		if (cr > 255)
			cr = 255;
		if (cg > 255)
			cg = 255;
		if (cb > 255)
			cb = 255;
		if (ca > 255)
			ca = 255;

		map[i] = rgb_nibble_insert(cr, red_shift, red_mask)
			| rgb_nibble_insert(cg, green_shift, green_mask)
			| rgb_nibble_insert(cb, blue_shift, blue_mask)
			| rgb_nibble_insert(ca, alpha_shift, alpha_mask);
	}

}

static void ui_color_palette_set(struct ui_color* color, const adv_color_rgb* c, adv_color_rgb* palette_map, unsigned palette_max)
{
	color->c = *c;
	color->p = video_color_find(c->red, c->green, c->blue, palette_map, palette_max);
	color->f = color->p;
	color->b = color->p;
}

static void ui_setup_color(struct advance_ui_context* context, struct ui_color_set* color, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max)
{
	const adv_color_rgb* map = context->config.ui_color;
	adv_color_def buffer_def = context->state.buffer_def;
	unsigned translucency = context->config.ui_translucency;

	switch (color_def_type_get(color_def)) {
	case adv_color_type_rgb :
	case adv_color_type_yuy2 :
		if (color->def != color_def) {
			ui_color_alpha_set(color->ui_alpha, &map[UI_COLOR_INTERFACE_F], &map[UI_COLOR_INTERFACE_B], buffer_def, translucency);
			ui_color_alpha_set(color->title_alpha, &map[UI_COLOR_TAG_F], &map[UI_COLOR_TAG_B], buffer_def, translucency);
			ui_color_alpha_set(color->select_alpha, &map[UI_COLOR_SELECT_F], &map[UI_COLOR_SELECT_B], buffer_def, translucency);
			ui_color_rgb_set(&color->ui_f, &map[UI_COLOR_INTERFACE_F], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->ui_b, &map[UI_COLOR_INTERFACE_B], color_def, buffer_def, translucency, color->ui_alpha);
			ui_color_rgb_set(&color->title_f, &map[UI_COLOR_TAG_F], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->title_b, &map[UI_COLOR_TAG_B], color_def, buffer_def, translucency, color->title_alpha);
			ui_color_rgb_set(&color->select_f, &map[UI_COLOR_SELECT_F], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->select_b, &map[UI_COLOR_SELECT_B], color_def, buffer_def, translucency, color->select_alpha);
			ui_color_rgb_set(&color->help_p1, &map[UI_COLOR_HELP_P1], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->help_p2, &map[UI_COLOR_HELP_P2], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->help_p3, &map[UI_COLOR_HELP_P3], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->help_p4, &map[UI_COLOR_HELP_P4], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->help_u, &map[UI_COLOR_HELP_OTHER], color_def, buffer_def, translucency, 0);
			ui_color_rgb_set(&color->help_c, &map[UI_COLOR_HELP_CABINET], color_def, buffer_def, translucency, 0);
		}
		break;
	case adv_color_type_palette :
		ui_color_palette_set(&color->ui_f, &map[UI_COLOR_INTERFACE_F], palette_map, palette_max);
		ui_color_palette_set(&color->ui_b, &map[UI_COLOR_INTERFACE_B], palette_map, palette_max);
		color->title_f = color->ui_f;
		color->title_b = color->ui_b;
		color->select_f = color->ui_b;
		color->select_b = color->ui_f;
		ui_color_palette_set(&color->help_p1, &map[UI_COLOR_HELP_P1], palette_map, palette_max);
		ui_color_palette_set(&color->help_p2, &map[UI_COLOR_HELP_P2], palette_map, palette_max);
		ui_color_palette_set(&color->help_p3, &map[UI_COLOR_HELP_P3], palette_map, palette_max);
		ui_color_palette_set(&color->help_p4, &map[UI_COLOR_HELP_P4], palette_map, palette_max);
		ui_color_palette_set(&color->help_u, &map[UI_COLOR_HELP_OTHER], palette_map, palette_max);
		ui_color_palette_set(&color->help_c, &map[UI_COLOR_HELP_CABINET], palette_map, palette_max);
		break;
	default :
		assert(0);
		break;
	}

	color->def = color_def;
}

void advance_ui_buffer_update(struct advance_ui_context* context, void* ptr, unsigned dx, unsigned dy, unsigned dw, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max)
{
	adv_bitmap* dst;
	struct ui_color_set* color = &context->state.color_map;

	ui_setup_color(context, color, color_def, palette_map, palette_max);

	dst = adv_bitmap_import_rgb(dx, dy, color_def_bytes_per_pixel_get(color_def), 0, 0, ptr, dw);

	__atomic_store_n(&context->state.ui_extra_flag, 0, __ATOMIC_SEQ_CST);

	if (context->state.ui_help_flag) {
		ui_help_update(context, dst, color);
		context->state.ui_extra_flag = 1;
	}
	if (context->state.ui_menu_flag) {
		ui_menu_update(context, dst, color);
		context->state.ui_extra_flag = 1;
	}
	if (context->state.ui_message_flag) {
		ui_message_update(context, dst, color);
		context->state.ui_extra_flag = 1;
	}
	if (context->state.ui_osd_flag) {
		ui_osd_update(context, dst, color);
		context->state.ui_extra_flag = 1;
	}
	if (context->state.ui_scroll_flag) {
		ui_scroll_update(context, dst, color);
		context->state.ui_extra_flag = 1;
	}

	adv_bitmap_free(dst);
}

void advance_ui_direct_update(struct advance_ui_context* context, void* ptr, unsigned dx, unsigned dy, unsigned dw, adv_color_def color_def, adv_color_rgb* palette_map, unsigned palette_max)
{
	adv_bitmap* dst;
	struct ui_color_set color = context->state.color_map;

	ui_setup_color(context, &color, color_def, palette_map, palette_max);

	dst = adv_bitmap_import_rgb(dx, dy, color_def_bytes_per_pixel_get(color_def), 0, 0, ptr, dw);

	if (context->state.ui_direct_slow_flag) {
		ui_direct_mark_update(context, dst, color.help_p3.p);
		context->state.ui_direct_slow_flag = 0;
	}

	if (context->state.ui_direct_frameskip_flag) {
		ui_direct_mark_update(context, dst, color.help_p1.p);
		context->state.ui_direct_frameskip_flag = 0;
	}

	if (context->state.ui_direct_fast_flag) {
		ui_direct_mark_update(context, dst, color.help_p2.p);
		context->state.ui_direct_fast_flag = 0;
	}

	if (context->state.ui_direct_text_flag) {
		ui_direct_text_update(context, dst, &color);
	}

	adv_bitmap_free(dst);
}

/**************************************************************************/
/* Interface */

adv_error advance_ui_init(struct advance_ui_context* context, adv_conf* cfg_context)
{
	context->state.ui_extra_flag = 0;
	context->state.ui_message_flag = 0;
	context->state.ui_help_flag = 0;
	context->state.ui_menu_map = 0;
	context->state.ui_osd_flag = 0;
	context->state.ui_scroll_flag = 0;
	context->state.ui_scroll_begin = 0;
	context->state.ui_scroll_end = 0;
	context->state.ui_direct_text_flag = 0;
	context->state.ui_direct_slow_flag = 0;
	context->state.ui_direct_frameskip_flag = 0;
	context->state.ui_direct_fast_flag = 0;
	context->state.ui_font = 0;
	context->state.ui_font_oriented = 0;
	context->state.buffer_def = color_def_make_rgb_from_sizelenpos(4, 8, 16, 8, 8, 8, 0); /* BGRA */
	context->state.color_map.def = 0; /* invalidate the color map */

	conf_bool_register_default(cfg_context, "debug_speedmark", 0);
	conf_string_register_multi(cfg_context, "ui_helptag");
	conf_string_register_default(cfg_context, "ui_helpimage", "auto");
	conf_string_register_default(cfg_context, "ui_font", "auto");
	conf_string_register_default(cfg_context, "ui_fontsize", "auto");
	conf_string_register_default(cfg_context, "ui_color[interface]", "000000 ffffff");
	conf_string_register_default(cfg_context, "ui_color[tag]", "247ef0 ffffff");
	conf_string_register_default(cfg_context, "ui_color[select]", "000000 afffff");
	conf_string_register_default(cfg_context, "ui_color[help_p1]", "000000 ffff00");
	conf_string_register_default(cfg_context, "ui_color[help_p2]", "000000 00ff00");
	conf_string_register_default(cfg_context, "ui_color[help_p3]", "000000 ff0000");
	conf_string_register_default(cfg_context, "ui_color[help_p4]", "000000 00ffff");
	conf_string_register_default(cfg_context, "ui_color[help_other]", "000000 808080");
	conf_string_register_default(cfg_context, "ui_color[help_cabinet]", "000000 ff00ff");
	conf_float_register_limit_default(cfg_context, "ui_translucency", 0, 1, 0.80);

	return 0;
}

static int ui_color_hex(adv_color_rgb* rgb, const char* s)
{
	unsigned v;

	if (strspn(s, "0123456789abcdefABCDEF") != strlen(s))
		return -1;
	if (strlen(s) != 6)
		return -1;

	v = strtol(s, 0, 16);

	rgb->red = (v >> 16) & 0xFF;
	rgb->green = (v >> 8) & 0xFF;
	rgb->blue = v & 0xFF;
	rgb->alpha = 0;

	return 0;
}

static int ui_color_load(struct advance_ui_context* context, adv_conf* cfg_context, int f, int b, const char* tag)
{
	const char* fs;
	const char* bs;
	const char* s;
	int p;
	char c;
	char* d;

	s = conf_string_get_default(cfg_context, tag);

	d = strdup(s);

	p = 0;

	fs = stoken(&c, &p, d, " ", "");
	if (c != ' ') {
		target_err("Error in option %s\n", tag);
		return -1;
	}
	sskip(&p, d, " ");
	bs = stoken(&c, &p, d, " ", "");
	if (c != 0) {
		target_err("Error in option %s\n", tag);
		return -1;
	}

	if (f >= 0) {
		if (ui_color_hex(&context->config.ui_color[f], fs) != 0) {
			target_err("Error in option %s\n", tag);
			return -1;
		}
	}

	if (b >= 0) {
		if (ui_color_hex(&context->config.ui_color[b], bs) != 0) {
			target_err("Error in option %s\n", tag);
			return -1;
		}
	}

	free(d);

	return 0;
}

adv_error advance_ui_config_load(struct advance_ui_context* context, adv_conf* cfg_context, struct mame_option* option)
{
	const char* s;
	char* e;

	context->config.ui_speedmark_flag = conf_bool_get_default(cfg_context, "debug_speedmark");

	sncpy(context->config.help_image_buffer, sizeof(context->config.help_image_buffer), conf_string_get_default(cfg_context, "ui_helpimage"));
	sncpy(context->config.ui_font_buffer, sizeof(context->config.ui_font_buffer), conf_string_get_default(cfg_context, "ui_font"));

	context->config.ui_translucency = conf_float_get_default(cfg_context, "ui_translucency") * 255;
	if (context->config.ui_translucency > 255)
		context->config.ui_translucency = 255;

	s = conf_string_get_default(cfg_context, "ui_fontsize");

	context->config.ui_font_sizey = strtol(s, &e, 10);
	while (*e && isspace(*e))
		++e;
	if (*e) {
		context->config.ui_font_sizex = strtol(e, &e, 10);
	} else {
		context->config.ui_font_sizex = 0;
	}

	context->config.ui_font_orientation = option->direct_orientation;

	if (ui_color_load(context, cfg_context, UI_COLOR_INTERFACE_F, UI_COLOR_INTERFACE_B, "ui_color[interface]") != 0
		|| ui_color_load(context, cfg_context, UI_COLOR_TAG_F, UI_COLOR_TAG_B, "ui_color[tag]") != 0
		|| ui_color_load(context, cfg_context, UI_COLOR_SELECT_F, UI_COLOR_SELECT_B, "ui_color[select]") != 0
		|| ui_color_load(context, cfg_context, -1, UI_COLOR_HELP_P1, "ui_color[help_p1]") != 0
		|| ui_color_load(context, cfg_context, -1, UI_COLOR_HELP_P2, "ui_color[help_p2]") != 0
		|| ui_color_load(context, cfg_context, -1, UI_COLOR_HELP_P3, "ui_color[help_p3]") != 0
		|| ui_color_load(context, cfg_context, -1, UI_COLOR_HELP_P4, "ui_color[help_p4]") != 0
		|| ui_color_load(context, cfg_context, -1, UI_COLOR_HELP_OTHER, "ui_color[help_other]") != 0
		|| ui_color_load(context, cfg_context, -1, UI_COLOR_HELP_CABINET, "ui_color[help_cabinet]") != 0)
		return -1;

	return 0;
}

void advance_ui_done(struct advance_ui_context* context)
{
}

#include "help.dat"

void advance_ui_changefont(struct advance_ui_context* context, unsigned screen_width, unsigned screen_height, unsigned aspect_x, unsigned aspect_y)
{
	unsigned sizex;
	unsigned sizey;

	adv_font_free(context->state.ui_font);
	adv_font_free(context->state.ui_font_oriented);

	context->state.ui_font = 0;
	context->state.ui_font_oriented = 0;

	log_std(("emu:ui: font computation: screen %dx%d, aspect %dx%d\n", screen_width, screen_height, aspect_x, aspect_y));

	if (context->config.ui_font_sizey >= 5 && context->config.ui_font_sizey <= 100) {
		sizey = screen_height / context->config.ui_font_sizey;
	} else {
		sizey = screen_height / 30;
	}

	if (context->config.ui_font_sizex >= 5 && context->config.ui_font_sizex <= 200) {
		sizex = screen_width / context->config.ui_font_sizex;
	} else {
		sizex = sizey * (screen_width * aspect_y) / (screen_height * aspect_x);
	}

	log_std(("emu:ui: font pixel size %dx%d\n", sizex, sizey));

	if (strcmp(context->config.ui_font_buffer, "auto") != 0) {
		adv_fz* f;
		const char* file = file_config_file_home(context->config.ui_font_buffer);

		log_std(("emu:ui: load font '%s'\n", file));

		f = fzopen(file, "rb");
		if (f) { /* ignore error */
			context->state.ui_font = adv_font_load(f, sizex, sizey);
			/* ignore error */

			fzclose(f);
		}
	}

	/* use default font otherwise */
	if (!context->state.ui_font)
		context->state.ui_font = adv_font_default(sizex, sizey, 0);

	if (!context->state.ui_font_oriented)
		context->state.ui_font_oriented = adv_font_default(13, 13, 1);

	adv_font_orientation(context->state.ui_font_oriented, context->config.ui_font_orientation);
}

adv_error advance_ui_inner_init(struct advance_ui_context* context, adv_conf* cfg_context)
{
	adv_conf_iterator k;
	adv_color_def def;

	context->state.ui_font = 0;
	context->state.ui_font_oriented = 0;

	if (strcmp(context->config.ui_font_buffer, "auto") != 0) {
		/* try reading the font, the real font is loaded later */
		adv_font* font;
		adv_fz* f;

		const char* file = file_config_file_home(context->config.ui_font_buffer);

		log_std(("emu:ui: font '%s'\n", file));

		f = fzopen(file, "rb");
		if (!f) {
			target_err("Error opening the font %s\n", file);
			return -1;
		}

		font = adv_font_load(f, 16, 16);
		if (!font) {
			target_err("Error reading the font %s\n%s\n", file, error_get());
			return -1;
		}

		adv_font_free(font);

		fzclose(f);
	}

	def = color_def_make_rgb_from_sizelenpos(3, 8, 0, 8, 8, 8, 16);

	if (strcmp(context->config.help_image_buffer, "auto") == 0) {
		adv_fz* f;
		unsigned i;

		log_std(("emu:ui: helpimage auto\n"));

		f = fzopenmemory(HELPIMAGE, HELPIMAGE_SIZE);

		context->state.help_image = adv_bitmap_load_png_rgb(f, def);
		if (!context->state.help_image) {
			target_err("Error reading the internal help image\n");
			return -1;
		}

		fzclose(f);

		log_std(("emu:ui: helptag auto\n"));
		i = 0;
		while (HELPTAG[i]) {
			char* d = strdup(HELPTAG[i]);

			log_std(("emu:ui: helptag '%s'\n", d));

			if (advance_ui_parse_help(context, d) != 0) {
				free(d);
				target_err("Invalid 'ui_helptag' option.\n%s\n", error_get());
				return -1;
			}

			free(d);

			++i;
		}
	} else {
		if (strcmp(context->config.help_image_buffer, "none") != 0) {
			adv_fz* f;
			const char* file = file_config_file_home(context->config.help_image_buffer);

			log_std(("emu:ui: helpimage '%s'\n", file));

			f = fzopen(file, "rb");
			if (!f) {
				target_err("Error opening the help image %s\n", file);
				return -1;
			}

			context->state.help_image = adv_bitmap_load_png_rgb(f, def);
			if (!context->state.help_image) {
				target_err("Error reading the help image %s\n%s\n", file, error_get());
				return -1;
			}

			fzclose(f);
		} else {
			context->state.help_image = 0;
		}

		log_std(("emu:ui: helptag start\n"));
		for (conf_iterator_begin(&k, cfg_context, "ui_helptag"); !conf_iterator_is_end(&k); conf_iterator_next(&k)) {
			char* d = strdup(conf_iterator_string_get(&k));

			log_std(("emu:ui: helptag '%s'\n", d));

			if (advance_ui_parse_help(context, d) != 0) {
				free(d);
				target_err("Invalid 'ui_helptag' option.\n%s\n", error_get());
				return -1;
			}

			free(d);
		}
	}

	return 0;
}

void advance_ui_inner_done(struct advance_ui_context* context)
{
	adv_font_free(context->state.ui_font);
	context->state.ui_font = 0;
	adv_font_free(context->state.ui_font_oriented);
	context->state.ui_font_oriented = 0;

	if (context->state.help_image) {
		adv_bitmap_free(context->state.help_image);
		context->state.help_image = 0;
	}
}

/**************************************************************************/
/* OSD interface */

void osd_ui_message(const char* s, int second)
{
	struct advance_ui_context* context = &CONTEXT.ui;

	advance_ui_message(context, "%s", s);
}

void osd_ui_menu(const ui_menu_item* items, int numitems, int selected)
{
	unsigned menu_mac;
	struct ui_menu menu;
	unsigned menu_sel;
	unsigned i;

	struct advance_ui_context* context = &CONTEXT.ui;

	/* count elements */
	menu_mac = numitems;

	advance_ui_menu_init(&menu);

	/* HACK: Recognize main menu */
	if (items && strstr(items[0].text, "Input") != 0) {
		char buf[128];

		snprintf(buf, sizeof(buf), "%s %s", ADV_TITLE, ADV_VERSION);

		advance_ui_menu_title_insert(&menu, buf);
	}

	/* HACK: Recognize exit menu */
	if (items && strstr(items[0].text, "Continue") != 0) {
		char buf[128];

		snprintf(buf, sizeof(buf), "Select Command");

		advance_ui_menu_title_insert(&menu, buf);
	}

	/* HACK: Recognize key menu */
	if (items && strcmp(items[0].text, "1") == 0) {
		char buf[128];

		snprintf(buf, sizeof(buf), "Simulate Key");

		advance_ui_menu_title_insert(&menu, buf);
	}

	for (i = 0; i < menu_mac; ++i) {
		if (items[i].subtext) {
			/* HACK: Recongnize options "None" and "n/a" */
			if (strcmp(items[i].subtext, "None") == 0
				|| strcmp(items[i].subtext, "n/a") == 0) {
				advance_ui_menu_option_insert(&menu, items[i].text, "<none>");
			} else {
				advance_ui_menu_option_insert(&menu, items[i].text, items[i].subtext);
			}
		} else {
			advance_ui_menu_text_insert(&menu, items[i].text);
		}
	}

	if (selected >= 0 && selected < menu_mac)
		menu_sel = selected;
	else
		menu_sel = menu_mac;

	advance_ui_menu_done(&menu, context, menu_sel);
}

void osd_ui_osd(const char* text, int percentage, int default_percentage)
{
	struct advance_ui_context* context = &CONTEXT.ui;

	advance_ui_osd(context, text, percentage, default_percentage, 0, 100);
}

void osd_ui_scroll(const char* text, int* pos)
{
	struct advance_ui_context* context = &CONTEXT.ui;

	advance_ui_scroll(context, text, text + strlen(text), pos);
}

