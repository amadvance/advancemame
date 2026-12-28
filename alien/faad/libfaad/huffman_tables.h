/*
 * FAAD - Freeware Advanced Audio Decoder
 * Copyright (C) 2026 Nils Schimmelmann
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 */

#ifndef HUFFMAN_TABLES_H
#define HUFFMAN_TABLES_H

#include <stdint.h>
#include <string.h>

#include "huffman_books.h"

/* Decoding is a lookup on the next 8 bits, which resolves the short codes
 * that carry most of the symbols directly; a longer code's 8-bit prefix
 * leads to a second table covering the rest of its subtree, so every code
 * takes at most two lookups. A lookup yields the decoded tuple, not a
 * symbol index: four 2-bit magnitudes for a quad book, two 6-bit values
 * for a pair book (the escape magnitude 16 included), the index itself
 * for the scalefactor book. Rows 0..10 are the spectral books 1..11,
 * row 11 the scalefactor book. */
#define HUFF_LUT_BITS 8
#define HUFF_MAX_LEN  19
#define HUFF_SUBTREES 200  /* 8-bit prefixes shared by longer codes, all books */
#define HUFF_SUB_ENTRIES 3206 /* their second-level entries */
typedef uint16_t HuffEntry; /* len (bits beyond the prefix at level two) | tuple << 4; level one: 0 | subtree << 4 */
typedef struct { uint16_t start; uint8_t depth; } HuffSubtree;

#ifdef FAAC_CONST_TABLES

/* A code of len bits fills 1 << spare consecutive entries. */
#define HUFF_FILL_0(e) e,
#define HUFF_FILL_1(e) HUFF_FILL_0(e) HUFF_FILL_0(e)
#define HUFF_FILL_2(e) HUFF_FILL_1(e) HUFF_FILL_1(e)
#define HUFF_FILL_3(e) HUFF_FILL_2(e) HUFF_FILL_2(e)
#define HUFF_FILL_4(e) HUFF_FILL_3(e) HUFF_FILL_3(e)
#define HUFF_FILL_5(e) HUFF_FILL_4(e) HUFF_FILL_4(e)
#define HUFF_FILL_6(e) HUFF_FILL_5(e) HUFF_FILL_5(e)
#define HUFF_FILL_7(e) HUFF_FILL_6(e) HUFF_FILL_6(e)
#define HUFF_FILL_8(e) HUFF_FILL_7(e) HUFF_FILL_7(e)
#define HUFF_FILL_9(e) HUFF_FILL_8(e) HUFF_FILL_8(e)
#define HUFF_FILL_10(e) HUFF_FILL_9(e) HUFF_FILL_9(e)
#define HUFF_FILL_11(e) HUFF_FILL_10(e) HUFF_FILL_10(e)

#define HUFF_LEN_1(e) HUFF_FILL_7(e)
#define HUFF_LEN_2(e) HUFF_FILL_6(e)
#define HUFF_LEN_3(e) HUFF_FILL_5(e)
#define HUFF_LEN_4(e) HUFF_FILL_4(e)
#define HUFF_LEN_5(e) HUFF_FILL_3(e)
#define HUFF_LEN_6(e) HUFF_FILL_2(e)
#define HUFF_LEN_7(e) HUFF_FILL_1(e)
#define HUFF_LEN_8(e) HUFF_FILL_0(e)

/* huff_tuple() of the builder as a constant expression */
#define HUFF_QUAD(s) ((s) / 27 | (s) / 9 % 3 << 2 | (s) / 3 % 3 << 4 | (s) % 3 << 6)
#define HUFF_PAIR(s, base) ((s) / (base) | (s) % (base) << 6)
#define HUFF_TUPLE(b, s) \
    ((b) == 12 ? (s) : (b) <= 4 ? HUFF_QUAD(s) : \
     HUFF_PAIR(s, (b) <= 6 ? 9 : (b) <= 8 ? 8 : (b) <= 10 ? 13 : 17))

#define S(b, sym, len) HUFF_LEN_##len((len) | HUFF_TUPLE(b, sym) << 4)
#define C(b, sym, rest, spare)
#define G(index, start, depth, codes) (index) << 4,
static const HuffEntry huff_lut[12][1 << HUFF_LUT_BITS] = {
    { HUFF_BOOK_1(1) },
    { HUFF_BOOK_2(2) },
    { HUFF_BOOK_3(3) },
    { HUFF_BOOK_4(4) },
    { HUFF_BOOK_5(5) },
    { HUFF_BOOK_6(6) },
    { HUFF_BOOK_7(7) },
    { HUFF_BOOK_8(8) },
    { HUFF_BOOK_9(9) },
    { HUFF_BOOK_10(10) },
    { HUFF_BOOK_11(11) },
    { HUFF_BOOK_12(12) },
};
#undef S
#undef C
#undef G

#define S(b, sym, len)
#define C(b, sym, rest, spare) HUFF_FILL_##spare((rest) | HUFF_TUPLE(b, sym) << 4)
#define G(index, start, depth, codes) codes
static const HuffEntry huff_sub[HUFF_SUB_ENTRIES] = {
    HUFF_BOOK_1(1)
    HUFF_BOOK_2(2)
    HUFF_BOOK_3(3)
    HUFF_BOOK_4(4)
    HUFF_BOOK_5(5)
    HUFF_BOOK_6(6)
    HUFF_BOOK_7(7)
    HUFF_BOOK_8(8)
    HUFF_BOOK_9(9)
    HUFF_BOOK_10(10)
    HUFF_BOOK_11(11)
    HUFF_BOOK_12(12)
};
#undef G

#define G(index, start, depth, codes) { start, depth },
static const HuffSubtree huff_subtree[HUFF_SUBTREES] = {
    HUFF_BOOK_1(1)
    HUFF_BOOK_2(2)
    HUFF_BOOK_3(3)
    HUFF_BOOK_4(4)
    HUFF_BOOK_5(5)
    HUFF_BOOK_6(6)
    HUFF_BOOK_7(7)
    HUFF_BOOK_8(8)
    HUFF_BOOK_9(9)
    HUFF_BOOK_10(10)
    HUFF_BOOK_11(11)
    HUFF_BOOK_12(12)
};
#undef S
#undef C
#undef G

static void build_huffman_luts(void) {}

#else

typedef struct { uint16_t sym : 9; uint16_t len : 5; } HuffDesc;
_Static_assert(sizeof(HuffDesc) == 2, "Huffman descriptor size");
/* Symbol order and code length per book; the lookup tables are rebuilt from
 * them as canonical codes, so full codewords never sit in decoder ROM. */
#define S(b, sym, len) { sym, len },
#define C(b, sym, rest, spare) { sym, (rest) + HUFF_LUT_BITS },
#define G(index, start, depth, codes) codes
static const HuffDesc huff_desc[] = {
    HUFF_BOOK_1(1)
    HUFF_BOOK_2(2)
    HUFF_BOOK_3(3)
    HUFF_BOOK_4(4)
    HUFF_BOOK_5(5)
    HUFF_BOOK_6(6)
    HUFF_BOOK_7(7)
    HUFF_BOOK_8(8)
    HUFF_BOOK_9(9)
    HUFF_BOOK_10(10)
    HUFF_BOOK_11(11)
    HUFF_BOOK_12(12)
};
#undef S
#undef C
#undef G
static const uint16_t huffbook_sizes[13] = { 0, 81, 81, 81, 81, 81, 81, 64, 64, 169, 169, 289, 121 };
/* pair books: index = x * base + y */
static const uint8_t book_base[12] = { 0, 0, 0, 0, 0, 9, 9, 8, 8, 13, 13, 17 };

static HuffEntry huff_lut[12][1 << HUFF_LUT_BITS];
static HuffEntry huff_sub[HUFF_SUB_ENTRIES];
static HuffSubtree huff_subtree[HUFF_SUBTREES];

static uint32_t huff_tuple(int book, int sym)
{
    if (book == 12) return (uint32_t)sym;
    if (book <= 4) { /* v w x y, base 3 */
        return (uint32_t)((sym / 27) | ((sym / 9 % 3) << 2) | ((sym / 3 % 3) << 4) | ((sym % 3) << 6));
    }
    int base = book_base[book];
    return (uint32_t)((sym / base) | ((sym % base) << 6));
}

static void build_huffman_luts(void)
{
    int n_sub = 0, n_entries = 0;
    const HuffDesc *tab = huff_desc;
    for (int book = 1; book <= 12; book++) {
        int n = huffbook_sizes[book];
        uint32_t code = 0;
        int prev_len = 0;
        HuffEntry *lut = huff_lut[book - 1];
        memset(lut, 0, sizeof(huff_lut[0]));

        /* short codes fill their share of the first level; each longer
         * code's prefix gets a subtree as deep as its longest code */
        for (int i = 0; i < n; i++) {
            int len = (int)tab[i].len;
            code = (code + (i != 0)) << (len - prev_len);
            prev_len = len;
            if (len == 0) continue;
            if (len <= HUFF_LUT_BITS) {
                uint32_t start = code << (HUFF_LUT_BITS - len);
                for (uint32_t k = 0; k < (1U << (HUFF_LUT_BITS - len)); k++)
                    lut[start + k] = (HuffEntry)(len | (huff_tuple(book, tab[i].sym) << 4));
            } else {
                uint32_t prefix = code >> (len - HUFF_LUT_BITS);
                if (lut[prefix] == 0) {
                    lut[prefix] = (HuffEntry)(n_sub << 4);
                    huff_subtree[n_sub].depth = 0;
                    n_sub++;
                }
                int t = lut[prefix] >> 4;
                if (len - HUFF_LUT_BITS > huff_subtree[t].depth) huff_subtree[t].depth = (uint8_t)(len - HUFF_LUT_BITS);
            }
        }
        code = 0;
        prev_len = 0;
        for (int i = 0; i < n; i++) {
            int len = (int)tab[i].len;
            code = (code + (i != 0)) << (len - prev_len);
            prev_len = len;
            if (len <= HUFF_LUT_BITS) continue;
            uint32_t prefix = code >> (len - HUFF_LUT_BITS);
            int t = lut[prefix] >> 4;
            if (!(huff_subtree[t].depth & 0x80)) {
                /* first code of this subtree: allocate it */
                huff_subtree[t].start = (uint16_t)n_entries;
                n_entries += 1 << huff_subtree[t].depth;
                memset(huff_sub + huff_subtree[t].start, 0, sizeof(HuffEntry) << huff_subtree[t].depth);
                huff_subtree[t].depth |= 0x80;
            }
            int depth = huff_subtree[t].depth & 0x7F;
            int rest = len - HUFF_LUT_BITS;
            uint32_t tail = code & ((1U << rest) - 1);
            uint32_t start = huff_subtree[t].start + (tail << (depth - rest));
            for (uint32_t k = 0; k < (1U << (depth - rest)); k++)
                huff_sub[start + k] = (HuffEntry)(rest | (huff_tuple(book, tab[i].sym) << 4));
        }
        tab += n;
    }
    for (int t = 0; t < n_sub; t++) huff_subtree[t].depth &= 0x7F;
}

#endif

#endif
