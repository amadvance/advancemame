// license:BSD-3-Clause
// copyright-holders:Peter Wilhelmsen
/**
 * Yamaha YGV625 "PVDC6R" sprite processor / CRTC
 *
 * All of the information below was derived from observing the Amuzy
 * games, since no programming manual for this chip is available.
 *
 * Sprite attribute entry (16 bytes, big-endian words):
 *
 *   +0  bit 11      transparency enable (the transparent colour index is
 *                   taken from the sprite header, 0x0001 for direct colour)
 *       bit 10      palette bit 8
 *       bits 7..0   palette number
 *   +2  bits 15..8  height - 1 (low 8 bits)
 *       bits 7..0   width - 1 (low 8 bits)
 *   +4  CG memory byte address of the sprite data (32-bit)
 *   +8  bits 11..0  Y position of the sprite centre (signed)
 *       bit 12      height - 1, bit 8
 *       bit 15      Y flip
 *   +10 bits 11..0  X position of the sprite centre (signed)
 *       bit 12      width - 1, bit 8
 *       bit 15      X flip
 *   +12 bits 15..8  vertical zoom factor, 0x40 = 1.0
 *       bits 7..0   horizontal zoom factor, 0x40 = 1.0
 *       (quadrilateral mode: bits 7..0 index the corner table instead,
 *       entry = 0x2000 + index * 8; the games set bits 15..8 to 0x84/0xc4)
 *   +14 bit 15      quadrilateral mode: the sprite is mapped onto the four
 *                   corners given by the corner table entry: Y (positive
 *                   upwards) and X pairs for the bottom-left, top-left,
 *                   top-right and bottom-right corners, 11-bit two's
 *                   complement pixel offsets from the centre position.
 *       bit 14      last entry of the display list
 *       bit 13      entry disabled
 *       bit 12      entry enabled
 *
 * Window layout: 0x0000-0x1fff attribute table (512 entries), 0x2000-
 * corner table (16 bytes per entry), 0x3800-0x38ff colour table,
 * 0x3c00- registers.
 *
 * Registers (word offsets from 0x3c00):
 *
 *   0x3c06-0x3c0e  palette table base addresses in CG memory, in 32 byte
 *                  units, for 4, 5, 6, 7 and 8 bit per pixel sprites;
 *                  a palette of 2^depth colours (RGB565, big-endian) is at
 *                  base + palette * 2^(depth+1).  Palettes 0x100 and up
 *                  come from the colour table in the chip (0x3800) instead.
 *   0x3c30-0x3c46  CRTC timing (0x3c3e/0x3c42 horizontal display 72..392,
 *                  0x3c3c/0x3c40 vertical display 14..254)
 *   0x3c4c         status: bit 0 vblank, bit 3 busy, bit 8 CG read error,
 *                  bit 14 CG read data ready
 *   0x3c4e         control: bit 5 "update display" (self clearing)
 *   0x3c50         bit 15 busy
 *   0x3c6c/0x3c6e  CG memory read address (bit 15 of 0x3c6c starts a read)
 *   0x3c70         CG memory read data
 *
 * Sprite data in CG memory starts with a format byte:
 *
 *   0x01  raw 4 bpp, 16x16 blocks        0x21  raw 8 bpp, 16x16 blocks
 *   0x80/0x81  SPINET 4 bpp              0x88/0x89  SPINET 5 bpp
 *   0x90/0x91  SPINET 6 bpp              0x98/0x99  SPINET 7 bpp
 *   0xa0/0xa1  SPINET 8 bpp              0xa8  SPINET RGB565 direct colour
 *
 * Bit 0 of the format byte means a transparent colour index byte follows.
 *
 * SPINET (indexed): header fmt,[transparent],b2,b3 where
 *   b2 = 1 F1 F0 M2 M1 M0 T2, b3 = T1 T0 Z2 Z1 Z0 W2 W1 W0
 *   cmax = M+1 (long literal width), cth = T+1 (short literal width),
 *   esc = Z+1 (escape run width), Wn = W+1 (run width), FF = flag layout.
 * Stream (MSB first): k(3) 00000, then per 16x16 block:
 *   scan(2) p0(k+1) override-flags [3-bit data per overridden parameter]
 *   and tokens until 255 differences have been produced:
 *     00 run(Wn)      run==0 -> run(esc)
 *     01 s            repeat the last difference, negated if s
 *     10 tc(cth)      short two's complement literal difference
 *     11 tc(cmax)     long two's complement literal difference
 * Pixel values wrap modulo 2^depth.  The repeat token is seeded with p0.
 *
 * SPINET RGB565: header fmt,b2,b3 then k(3) 00000 FF23(2) f1(6) f2(6) f3(6):
 *   planes 2-3 parameters cmax=(f1>>3)+1 cth=(f1&7)+1 esc=(f2>>3)+1 Wn=(f2&7)+1,
 *   k2 = f3>>3, block 0 scan = (f3>>1)&3, block 0 G msb = f3&1.
 * Per block: [scan(2) Gmsb(1) for blocks > 0] G low(k bits) [flags for plane 1
 * with the header parameters] R(k2+1 bits) B(k2+1 bits) [flags for planes 2-3]
 * then the G (6-bit), R (5-bit) and B (5-bit) planes as above.  The colour
 * 0x0001 is transparent, as on the YGV629.
 */

/**
 * Differences from MAME:
 *
 * - The decoded sprites are kept in a direct mapped cache instead of a
 *   least recently used one.
 * - The frame is rendered when the game requests it and shown at the end
 *   of the frame, without the partial screen update before rendering.
 */

#include "driver.h"
#include "includes/ygv625.h"

#include <math.h>

#define YGV625_CACHE_SIZE 4096

struct ygv625_sprite {
	UINT64 key;
	int used;
	UINT16 width;
	UINT16 height;
	UINT8 depth; /* bits per pixel for indexed formats, 16 for direct colour */
	UINT8 transparent; /* transparent colour index from the sprite header */
	int has_transparent;
	int valid;
	UINT16* pixels;
	UINT32 pixels_size;
};

struct ygv625_bit_reader {
	const UINT8* base;
	UINT32 size;
	UINT64 pos;
};

struct ygv625_plane_params {
	UINT8 cmax, cth, esc, wn;
};

static UINT8* ygv_cg;
static UINT32 ygv_cg_length;
static UINT16 ygv_ram[0x1e00];
static UINT16 ygv_regs[0x200];
static UINT32* ygv_bitmap;
static struct ygv625_sprite* ygv_cache;
static UINT16 ygv_cg_read_data;
static int ygv_cg_read_ready;
static UINT8 ygv_scan_tables[4][256][2];

#define YGV_BITMAP_SIZE 512

static int sext(UINT32 value, int bits)
{
	return (int)(value << (32 - bits)) >> (32 - bits);
}

static UINT8 cg_byte(UINT32 addr)
{
	return addr < ygv_cg_length ? ygv_cg[addr] : 0;
}

static UINT16 cg_word(UINT32 addr)
{
	return (cg_byte(addr) << 8) | cg_byte(addr + 1);
}

static UINT32 rgb565(UINT16 c)
{
	return (pal5bit(c >> 11) << 16) | (pal6bit(c >> 5) << 8) | pal5bit(c);
}

/**
 * 16x16 block scan orders: each function maps the n-th decoded value of a
 * block to its (row, column). All of them work ping-pong: every other line
 * is walked in the opposite direction, and the two sub-block orders also
 * visit their sub-blocks ping-pong.
 */
static void scan_order(UINT32 scan, UINT32 index, UINT32* row, UINT32* col)
{
	UINT32 si, bx, by, j, r, c;

	switch (scan) {
	case 0 : /* rows */
		*row = index >> 4;
		*col = (*row & 1) ? 15 - (index & 15) : index & 15;
		break;
	case 1 : /* columns */
		*col = index >> 4;
		*row = (*col & 1) ? 15 - (index & 15) : index & 15;
		break;
	case 2 : /* 8x4 sub-blocks visited row by row, each one scanned column by column */
		si = index >> 5;
		by = si >> 1;
		bx = (by & 1) ^ (si & 1);
		j = (index >> 2) & 7;
		c = (by & 1) ? 7 - j : j;
		r = index & 3;
		if ((j + si) & 1)
			r = 3 - r;
		*row = by * 4 + r;
		*col = bx * 8 + c;
		break;
	default : /* 4x8 sub-blocks visited column by column, each one scanned row by row */
		si = index >> 5;
		bx = si >> 1;
		by = (bx & 1) ^ (si & 1);
		j = (index >> 2) & 7;
		r = (bx & 1) ? 7 - j : j;
		c = index & 3;
		if ((j + si) & 1)
			c = 3 - c;
		*row = by * 8 + r;
		*col = bx * 4 + c;
		break;
	}
}

static UINT32 br_read(struct ygv625_bit_reader* br, UINT32 bits)
{
	UINT32 value = 0;

	while (bits--) {
		UINT64 byte = br->pos >> 3;
		UINT32 bit = 0;
		if (byte < br->size)
			bit = (br->base[byte] >> (~br->pos & 7)) & 1;
		value = (value << 1) | bit;
		++br->pos;
	}

	return value;
}

static int br_overrun(const struct ygv625_bit_reader* br)
{
	return br->pos > (UINT64)br->size * 8;
}

/**
 * Per block parameter override flags. The parameters are grouped as
 * (cmax,cth) (esc,Wn); FF bit 1 splits cth off, FF bit 0 splits Wn off,
 * split groups are appended after the two main groups.
 */
static void read_overrides(struct ygv625_bit_reader* br, struct ygv625_plane_params* p, const struct ygv625_plane_params* base, UINT32 flag_layout)
{
	UINT32 nflags = 2 + ((flag_layout >> 1) & 1) + (flag_layout & 1);
	UINT32 flags = br_read(br, nflags);
	UINT32 over = 0;
	int bit = nflags - 1;

	*p = *base;

	/* expand the flags (MSB first) into a mask of overridden parameters: bit 0 cmax, 1 cth, 2 esc, 3 Wn */
	if ((flags >> bit--) & 1)
		over |= (flag_layout & 2) ? 0x1 : 0x3;
	if ((flags >> bit--) & 1)
		over |= (flag_layout & 1) ? 0x4 : 0xc;
	if ((flag_layout & 2) && ((flags >> bit--) & 1))
		over |= 0x2;
	if ((flag_layout & 1) && ((flags >> bit--) & 1))
		over |= 0x8;

	if (over & 1)
		p->cmax = br_read(br, 3) + 1;
	if (over & 2)
		p->cth = br_read(br, 3) + 1;
	if (over & 4)
		p->esc = br_read(br, 3) + 1;
	if (over & 8)
		p->wn = br_read(br, 3) + 1;
}

/* decode 256 values of one plane (one 16x16 block) in scan order */
static int decode_plane(struct ygv625_bit_reader* br, const struct ygv625_plane_params* p, int p0, UINT32 mod, UINT16* out)
{
	int cur = p0;
	int lastd = p0;
	UINT32 n = 1;

	out[0] = cur & (mod - 1);

	while (n < 256) {
		UINT32 tok;

		if (br_overrun(br))
			return 0;

		tok = br_read(br, 2);
		if (tok == 0) {
			UINT32 run = br_read(br, p->wn);
			UINT32 i;
			if (run == 0) {
				run = br_read(br, p->esc);
				if (run == 0)
					return 0;
			}
			if (run > 256 - n)
				return 0;
			for (i = 0; i < run; ++i)
				out[n++] = cur & (mod - 1);
		} else if (tok == 1) {
			int d = br_read(br, 1) ? -lastd : lastd;
			cur += d;
			lastd = d;
			out[n++] = cur & (mod - 1);
		} else {
			UINT32 w = (tok == 2) ? p->cth : p->cmax;
			int v = sext(br_read(br, w), w);
			cur += v;
			if (v)
				lastd = v;
			out[n++] = cur & (mod - 1);
		}
	}

	return 1;
}

static void sprite_alloc(struct ygv625_sprite* spr, UINT16 fill)
{
	UINT32 bw = (spr->width + 15) / 16;
	UINT32 bh = (spr->height + 15) / 16;
	UINT32 size = bw * 16 * bh * 16;
	UINT32 i;

	if (size > spr->pixels_size) {
		free(spr->pixels);
		spr->pixels = malloc(size * sizeof(UINT16));
		spr->pixels_size = size;
	}

	for (i = 0; i < size; ++i)
		spr->pixels[i] = fill;
}

/* SPINET palette formats */
static int decode_indexed(struct ygv625_sprite* spr, UINT32 addr)
{
	static const UINT8 depth_table[] = { 4, 5, 6, 7, 8, 8 };
	UINT8 fmt = cg_byte(addr);
	UINT32 pos = addr + 1;
	UINT8 b2, b3;
	struct ygv625_plane_params base;
	UINT32 flag_layout, mod, k, bw, bh, bi, d;
	struct ygv625_bit_reader br;
	UINT16 block[256];

	spr->has_transparent = fmt & 1;
	if (fmt & 1)
		spr->transparent = cg_byte(pos++);

	b2 = cg_byte(pos);
	b3 = cg_byte(pos + 1);
	pos += 2;

	base.cmax = ((b2 >> 1) & 7) + 1;
	base.cth = (((b2 & 1) << 2) | (b3 >> 6)) + 1;
	base.esc = ((b3 >> 3) & 7) + 1;
	base.wn = (b3 & 7) + 1;
	flag_layout = (b2 >> 4) & 3;

	d = (fmt >> 3) & 7;
	spr->depth = depth_table[d < 5 ? d : 5];
	mod = 1 << spr->depth;

	br.base = ygv_cg;
	br.size = ygv_cg_length;
	br.pos = (UINT64)pos * 8;
	k = br_read(&br, 3);
	br_read(&br, 5);

	bw = (spr->width + 15) / 16;
	bh = (spr->height + 15) / 16;
	sprite_alloc(spr, 0);

	for (bi = 0; bi < bw * bh; ++bi) {
		UINT32 scan = br_read(&br, 2);
		int p0 = br_read(&br, k + 1);
		struct ygv625_plane_params p;
		UINT32 bx, by, i;

		read_overrides(&br, &p, &base, flag_layout);
		if (!decode_plane(&br, &p, p0, mod, block))
			return bi > 0;

		bx = bi % bw;
		by = bi / bw;
		for (i = 0; i < 256; ++i) {
			UINT32 row = ygv_scan_tables[scan][i][0];
			UINT32 col = ygv_scan_tables[scan][i][1];
			spr->pixels[(by * 16 + row) * (bw * 16) + bx * 16 + col] = block[i];
		}
	}

	return 1;
}

/* SPINET RGB565 direct colour */
static int decode_rgb(struct ygv625_sprite* spr, UINT32 addr)
{
	UINT8 b2 = cg_byte(addr + 1);
	UINT8 b3 = cg_byte(addr + 2);
	struct ygv625_plane_params base1, base23;
	UINT32 ff1, k, ff23, f1, f2, f3, k2, bw, bh, bi;
	struct ygv625_bit_reader br;
	UINT16 g[256], r[256], b[256];

	base1.cmax = ((b2 >> 1) & 7) + 1;
	base1.cth = (((b2 & 1) << 2) | (b3 >> 6)) + 1;
	base1.esc = ((b3 >> 3) & 7) + 1;
	base1.wn = (b3 & 7) + 1;
	ff1 = (b2 >> 4) & 3;

	br.base = ygv_cg;
	br.size = ygv_cg_length;
	br.pos = (UINT64)(addr + 3) * 8;
	k = br_read(&br, 3);
	br_read(&br, 5);
	ff23 = br_read(&br, 2);
	f1 = br_read(&br, 6);
	f2 = br_read(&br, 6);
	f3 = br_read(&br, 6);

	base23.cmax = (f1 >> 3) + 1;
	base23.cth = (f1 & 7) + 1;
	base23.esc = (f2 >> 3) + 1;
	base23.wn = (f2 & 7) + 1;
	k2 = f3 >> 3;

	spr->depth = 16;
	bw = (spr->width + 15) / 16;
	bh = (spr->height + 15) / 16;
	sprite_alloc(spr, 0x0001);

	for (bi = 0; bi < bw * bh; ++bi) {
		UINT32 x3 = (bi == 0) ? (f3 & 7) : br_read(&br, 3);
		UINT32 scan = x3 >> 1;
		UINT32 glow = br_read(&br, k);
		struct ygv625_plane_params p1, p23;
		int r0, b0, g0;
		UINT32 bx, by, i;

		read_overrides(&br, &p1, &base1, ff1);
		r0 = br_read(&br, k2 + 1);
		b0 = br_read(&br, k2 + 1);
		g0 = ((x3 & 1) << k) | glow;
		read_overrides(&br, &p23, &base23, ff23);

		if (!decode_plane(&br, &p1, g0, 64, g) || !decode_plane(&br, &p23, r0, 32, r) || !decode_plane(&br, &p23, b0, 32, b))
			return bi > 0;

		bx = bi % bw;
		by = bi / bw;
		for (i = 0; i < 256; ++i) {
			UINT32 row = ygv_scan_tables[scan][i][0];
			UINT32 col = ygv_scan_tables[scan][i][1];
			spr->pixels[(by * 16 + row) * (bw * 16) + bx * 16 + col] = (r[i] << 11) | (g[i] << 5) | b[i];
		}
	}

	return 1;
}

/* uncompressed 16x16 block data */
static int decode_raw(struct ygv625_sprite* spr, UINT32 addr, UINT32 bpp)
{
	UINT32 bw, bh, bi, pos;

	spr->depth = bpp;
	spr->has_transparent = 1;
	spr->transparent = cg_byte(addr + 1);
	bw = (spr->width + 15) / 16;
	bh = (spr->height + 15) / 16;
	sprite_alloc(spr, 0);

	pos = addr + 2;
	for (bi = 0; bi < bw * bh; ++bi) {
		UINT32 bx = bi % bw;
		UINT32 by = bi / bw;
		UINT32 x, y;
		for (y = 0; y < 16; ++y) {
			for (x = 0; x < 16; ++x) {
				UINT8 v;
				if (bpp == 8) {
					v = cg_byte(pos++);
				} else {
					UINT8 byte = cg_byte(pos + (x >> 1));
					v = (x & 1) ? (byte & 15) : (byte >> 4);
					if (x == 15)
						pos += 8;
				}
				spr->pixels[(by * 16 + y) * (bw * 16) + bx * 16 + x] = v;
			}
		}
	}

	return 1;
}

static int decode_sprite(struct ygv625_sprite* spr, UINT32 addr)
{
	switch (cg_byte(addr)) {
	case 0x01 : return decode_raw(spr, addr, 4);
	case 0x21 : return decode_raw(spr, addr, 8);
	case 0x80 : case 0x81 : case 0x88 : case 0x89 : case 0x90 : case 0x91 :
	case 0x98 : case 0x99 : case 0xa0 : case 0xa1 :
		return decode_indexed(spr, addr);
	case 0xa8 : return decode_rgb(spr, addr);
	}

	return 0;
}

/* decoded sprites are cached by CG address and size, a new sprite replaces the one in its slot */
static const struct ygv625_sprite* get_sprite(UINT32 addr, UINT16 width, UINT16 height)
{
	UINT64 key = ((UINT64)addr << 20) | ((UINT64)width << 10) | height;
	UINT32 hash = (UINT32)(key ^ (key >> 13) ^ (key >> 27)) * 0x9e3779b1;
	struct ygv625_sprite* spr = &ygv_cache[hash >> (32 - 12)];

	if (spr->used && spr->key == key)
		return spr;

	spr->used = 1;
	spr->key = key;
	spr->width = width;
	spr->height = height;
	spr->has_transparent = 0;
	spr->transparent = 0;
	spr->valid = decode_sprite(spr, addr);

	return spr;
}

/**
 * Palette lookup for indexed sprites. The palettes live in CG memory: the
 * five words at 0x3c06-0x3c0e give the base address (in 32 byte units) of
 * the 4, 5, 6, 7 and 8 bit per pixel palette tables, and each table holds
 * consecutive palettes of 2^depth colours.
 */
static UINT32 lookup_colour(UINT32 palette, UINT32 depth, UINT32 index)
{
	UINT32 d = depth < 4 ? 4 : (depth > 8 ? 8 : depth);
	UINT32 base, addr;

	/* palette bit 8 selects the CPU loadable colour table in the chip */
	if (palette & 0x100)
		return rgb565(ygv_ram[0x1c00 + ((((palette & 0xff) << d) + index) & 0x7f)]);

	base = (UINT32)ygv_regs[0x03 + (d - 4)] << 5;
	addr = base + (palette << (d + 1)) + (index << 1);

	return rgb565(cg_word(addr));
}

static void build_clut(const struct ygv625_sprite* spr, UINT32 palette, UINT32* clut)
{
	UINT32 i;

	if (spr->depth <= 8)
		for (i = 0; i < (1u << spr->depth); ++i)
			clut[i] = lookup_colour(palette, spr->depth, i);
}

/*
 * Transparent pixel value: the index given in the sprite header, or the clear
 * colour 0x0001 for direct colour sprites; -1 when the attribute entry
 * disables transparency.
 */
static int transparent_value(const struct ygv625_sprite* spr, int transparency)
{
	if (!transparency)
		return -1;
	if (spr->depth == 16)
		return 0x0001;
	return spr->has_transparent ? spr->transparent : 0;
}

static void draw_sprite(const struct ygv625_sprite* spr, int cx, int cy, UINT32 palette, UINT32 zoomx, UINT32 zoomy, int flipx, int flipy, int transparency)
{
	UINT32 stride, clut[256];
	int dw, dh, x0, y0, dy, transparent;

	if (!spr->valid)
		return;

	stride = ((spr->width + 15) / 16) * 16;
	if (zoomx == 0)
		zoomx = 0x40;
	if (zoomy == 0)
		zoomy = 0x40;

	/* displayed size */
	dw = (spr->width * zoomx + 0x20) / 0x40;
	dh = (spr->height * zoomy + 0x20) / 0x40;
	if (dw < 1)
		dw = 1;
	if (dh < 1)
		dh = 1;
	x0 = cx - dw / 2;
	y0 = cy - dh / 2;

	build_clut(spr, palette, clut);
	transparent = transparent_value(spr, transparency);

	for (dy = 0; dy < dh; ++dy) {
		int sy_dst = y0 + dy;
		int sy, dx;
		const UINT16* src;
		UINT32* dst;

		if (sy_dst < 0 || sy_dst >= YGV_BITMAP_SIZE)
			continue;
		sy = (dy * spr->height) / dh;
		if (flipy)
			sy = spr->height - 1 - sy;
		src = &spr->pixels[sy * stride];
		dst = &ygv_bitmap[sy_dst * YGV_BITMAP_SIZE];
		for (dx = 0; dx < dw; ++dx) {
			int sx_dst = x0 + dx;
			int sx;
			UINT16 v;
			if (sx_dst < 0 || sx_dst >= YGV_BITMAP_SIZE)
				continue;
			sx = (dx * spr->width) / dw;
			if (flipx)
				sx = spr->width - 1 - sx;
			v = src[sx];
			if ((int)v == transparent)
				continue;
			dst[sx_dst] = (spr->depth == 16) ? rgb565(v) : clut[v];
		}
	}
}

static double min4(const double* v)
{
	double m = v[0];
	int i;
	for (i = 1; i < 4; ++i)
		if (v[i] < m)
			m = v[i];
	return m;
}

static double max4(const double* v)
{
	double m = v[0];
	int i;
	for (i = 1; i < 4; ++i)
		if (v[i] > m)
			m = v[i];
	return m;
}

static int solve_s(double tt, double hx, double hy, double ex, double ey, double fx, double fy, double gx, double gy, double* ss)
{
	double dx = ex + gx * tt;
	double dy = ey + gy * tt;

	if (fabs(dx) < 1e-9 && fabs(dy) < 1e-9)
		return 0;

	*ss = (fabs(dx) >= fabs(dy)) ? (hx - fx * tt) / dx : (hy - fy * tt) / dy;

	return *ss >= 0.0 && *ss < 1.0 && tt >= 0.0 && tt < 1.0;
}

/*
 * Map the sprite onto an arbitrary quadrilateral (corners TL, TR, BR, BL in
 * screen coordinates), used for rotated and perspective-distorted sprites.
 */
static void draw_sprite_quad(const struct ygv625_sprite* spr, const double* qx, const double* qy, UINT32 palette, int flipx, int flipy, int transparency)
{
	UINT32 stride, clut[256];
	int transparent, bx0, bx1, by0, by1, px, py;
	double ex, ey, fx, fy, gx, gy, area, k2, kef;

	if (!spr->valid)
		return;

	stride = ((spr->width + 15) / 16) * 16;
	build_clut(spr, palette, clut);
	transparent = transparent_value(spr, transparency);

	/* P(s,t) = P0 + s*e + t*f + s*t*g with s, t in [0,1) across the texture */
	ex = qx[1] - qx[0];
	ey = qy[1] - qy[0];
	fx = qx[3] - qx[0];
	fy = qy[3] - qy[0];
	gx = qx[0] - qx[1] + qx[2] - qx[3];
	gy = qy[0] - qy[1] + qy[2] - qy[3];
	area = ex * fy - ey * fx;
	if (fabs(area) < 0.5 && fabs(gx) + fabs(gy) < 0.5)
		return;

	bx0 = (int)floor(min4(qx));
	bx1 = (int)ceil(max4(qx));
	by0 = (int)floor(min4(qy));
	by1 = (int)ceil(max4(qy));
	if (bx0 < 0)
		bx0 = 0;
	if (by0 < 0)
		by0 = 0;
	if (bx1 > YGV_BITMAP_SIZE - 1)
		bx1 = YGV_BITMAP_SIZE - 1;
	if (by1 > YGV_BITMAP_SIZE - 1)
		by1 = YGV_BITMAP_SIZE - 1;

	k2 = gx * fy - gy * fx;
	kef = ex * fy - ey * fx;

	for (py = by0; py <= by1; ++py) {
		UINT32* dst = &ygv_bitmap[py * YGV_BITMAP_SIZE];
		for (px = bx0; px <= bx1; ++px) {
			double hx = (px + 0.5) - qx[0];
			double hy = (py + 0.5) - qy[0];
			double k1 = kef + (hx * gy - hy * gx);
			double k0 = hx * ey - hy * ex;
			double s = -1.0, t = -1.0;
			int found = 0;
			int sx, sy;
			UINT16 v;

			/*
			 * solve k2*t^2 + k1*t + k0 = 0 for t, then s from the row equation; the
			 * quads are usually nearly parallelograms (k2 ~ 0), so use the stable
			 * form of the quadratic formula to keep the small root accurate
			 */
			if (k2 == 0.0) {
				if (k1 == 0.0)
					continue;
				t = -k0 / k1;
				found = solve_s(t, hx, hy, ex, ey, fx, fy, gx, gy, &s);
			} else {
				double disc = k1 * k1 - 4.0 * k0 * k2;
				double w, q;
				if (disc < 0.0)
					continue;
				w = sqrt(disc);
				q = -0.5 * (k1 + ((k1 >= 0.0) ? w : -w));
				if (q != 0.0) {
					t = k0 / q;
					found = solve_s(t, hx, hy, ex, ey, fx, fy, gx, gy, &s);
				}
				if (!found) {
					t = q / k2;
					found = solve_s(t, hx, hy, ex, ey, fx, fy, gx, gy, &s);
				}
			}
			if (!found)
				continue;

			sx = (int)(s * spr->width);
			sy = (int)(t * spr->height);
			if (sx > spr->width - 1)
				sx = spr->width - 1;
			if (sy > spr->height - 1)
				sy = spr->height - 1;
			if (flipx)
				sx = spr->width - 1 - sx;
			if (flipy)
				sy = spr->height - 1 - sy;
			v = spr->pixels[sy * stride + sx];
			if ((int)v == transparent)
				continue;
			dst[px] = (spr->depth == 16) ? rgb565(v) : clut[v];
		}
	}
}

/* walk the attribute table */
static void render_frame(void)
{
	UINT32 entry;

	memset(ygv_bitmap, 0, YGV_BITMAP_SIZE * YGV_BITMAP_SIZE * sizeof(UINT32));

	for (entry = 0; entry < 512; ++entry) {
		const UINT16* a = &ygv_ram[entry * 8];
		UINT16 flags = a[7];

		if ((flags & 0x3000) == 0x1000) {
			UINT32 palette = (a[0] & 0xff) | ((a[0] & 0x0400) ? 0x100 : 0);
			UINT32 width = ((a[1] & 0xff) | ((a[5] & 0x1000) ? 0x100 : 0)) + 1;
			UINT32 height = ((a[1] >> 8) | ((a[4] & 0x1000) ? 0x100 : 0)) + 1;
			UINT32 addr = ((UINT32)a[2] << 16) | a[3];
			int y = sext(a[4] & 0xfff, 12);
			int x = sext(a[5] & 0xfff, 12);

			if (addr < ygv_cg_length) {
				const struct ygv625_sprite* spr = get_sprite(addr, width, height);
				if (flags & 0x8000) {
					/*
					 * quadrilateral mode: +12 bits 7..0 index a 16 byte entry of the
					 * corner table at 0x2000. Each corner is two words, Y (positive
					 * upwards) then X, 11-bit two's complement pixel offsets from the
					 * centre position, in the order bottom-left, top-left, top-right,
					 * bottom-right.
					 */
					const UINT16* q = &ygv_ram[0x1000 + (a[6] & 0xff) * 4];
					double sx[4], sy[4], qx[4], qy[4];
					int c;
					for (c = 0; c < 4; ++c) {
						sx[c] = x + sext(q[c * 2 + 1] & 0x7ff, 11);
						sy[c] = y - sext(q[c * 2] & 0x7ff, 11);
					}
					/* draw_sprite_quad wants TL, TR, BR, BL */
					qx[0] = sx[1];
					qx[1] = sx[2];
					qx[2] = sx[3];
					qx[3] = sx[0];
					qy[0] = sy[1];
					qy[1] = sy[2];
					qy[2] = sy[3];
					qy[3] = sy[0];
					draw_sprite_quad(spr, qx, qy, palette, (a[5] >> 15) & 1, (a[4] >> 15) & 1, (a[0] >> 11) & 1);
				} else {
					draw_sprite(spr, x, y, palette, a[6] & 0xff, a[6] >> 8, (a[5] >> 15) & 1, (a[4] >> 15) & 1, (a[0] >> 11) & 1);
				}
			}
		}
		if (flags & 0x4000)
			break;
	}
}

static void ygv625_exit(void)
{
	int i;

	for (i = 0; i < YGV625_CACHE_SIZE; ++i)
		free(ygv_cache[i].pixels);
}

int ygv625_start(int cg_region)
{
	UINT32 scan, i, row, col;

	ygv_cg = memory_region(cg_region);
	ygv_cg_length = memory_region_length(cg_region);

	ygv_bitmap = auto_malloc(YGV_BITMAP_SIZE * YGV_BITMAP_SIZE * sizeof(UINT32));
	memset(ygv_bitmap, 0, YGV_BITMAP_SIZE * YGV_BITMAP_SIZE * sizeof(UINT32));

	/* the sprite pixel buffers are reallocated with the sprite size, so the slots are not auto allocated */
	ygv_cache = auto_malloc(YGV625_CACHE_SIZE * sizeof(struct ygv625_sprite));
	memset(ygv_cache, 0, YGV625_CACHE_SIZE * sizeof(struct ygv625_sprite));
	add_exit_callback(ygv625_exit);

	memset(ygv_ram, 0, sizeof(ygv_ram));
	memset(ygv_regs, 0, sizeof(ygv_regs));

	/* precompute the four 16x16 block scan orders */
	for (scan = 0; scan < 4; ++scan) {
		for (i = 0; i < 256; ++i) {
			scan_order(scan, i, &row, &col);
			ygv_scan_tables[scan][i][0] = row;
			ygv_scan_tables[scan][i][1] = col;
		}
	}

	state_save_register_global_array(ygv_ram);
	state_save_register_global_array(ygv_regs);
	state_save_register_global(ygv_cg_read_data);
	state_save_register_global(ygv_cg_read_ready);

	return 0;
}

void ygv625_reset(void)
{
	ygv_cg_read_ready = 0;
	ygv_cg_read_data = 0;
}

READ16_HANDLER(ygv625_r)
{
	if (offset < 0x1e00)
		return ygv_ram[offset];

	offset -= 0x1e00;
	switch (offset) {
	case 0x26 : /* status */
		return (ygv_regs[0x26] & ~0x4109) | (cpu_getvblank() ? 1 : 0) | (ygv_cg_read_ready ? 0x4000 : 0);
	case 0x27 : /* control, bit 5 self clears */
		return ygv_regs[0x27] & ~0x0020;
	case 0x28 : /* busy */
		return ygv_regs[0x28] & 0x7fff;
	case 0x36 : /* CG read address high, bit 15 reads back clear once done */
		return ygv_regs[0x36] & 0x7fff;
	case 0x38 : /* CG read data */
		return ygv_cg_read_data;
	}

	return ygv_regs[offset];
}

WRITE16_HANDLER(ygv625_w)
{
	if (offset < 0x1e00) {
		COMBINE_DATA(&ygv_ram[offset]);
		return;
	}

	offset -= 0x1e00;
	COMBINE_DATA(&ygv_regs[offset]);

	switch (offset) {
	case 0x27 : /* control: bit 5 updates the display */
		if (data & ~mem_mask & 0x0020)
			render_frame();
		break;
	case 0x36 : /* CG read address: bit 15 starts the access */
		if (data & ~mem_mask & 0x8000) {
			UINT32 addr = ((UINT32)(ygv_regs[0x36] & 0x07ff) << 16) | ygv_regs[0x37];
			ygv_cg_read_data = cg_word(addr);
			ygv_cg_read_ready = 1;
			ygv_regs[0x36] &= 0x7fff;
		}
		break;
	}
}

void ygv625_update(mame_bitmap* bitmap, const rectangle* cliprect)
{
	int y;

	for (y = cliprect->min_y; y <= cliprect->max_y; ++y)
		memcpy((UINT32*)bitmap->line[y] + cliprect->min_x, &ygv_bitmap[y * YGV_BITMAP_SIZE + cliprect->min_x], (cliprect->max_x - cliprect->min_x + 1) * sizeof(UINT32));
}

