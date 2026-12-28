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

#include "faad_internal.h"
#include "sfb_tables.h"
#include "dequant_tables.h"
#include "huffman_tables.h"
#include <math.h>

void init_dequant_tables(void)
{
    build_dequant_tables();
}

float intensity_scale(int position)
{
    if (position < -IS_POS_RANGE) position = -IS_POS_RANGE;
    if (position > IS_POS_RANGE) position = IS_POS_RANGE;
    return sf_scale_lut[IS_POS_RANGE - position];
}

void setup_sfb_offsets(ICSInfo *ics, uint32_t sample_rate)
{
    memset(ics->sfb_offsets, 0, sizeof(ics->sfb_offsets));
    int sr_idx = get_sr_index(sample_rate);
    ics->sample_rate_index = (int8_t)sr_idx;
    if (sr_idx < 0) {
        ics->num_sfbs = 0;      /* faad_decoder_open() rejects such rates */
        return;
    }
#ifndef FAAD_DISABLE_DAB
    bool is_960 = ICS_IS_960(ics);
    if (ics->window_sequence == EIGHT_SHORT_SEQUENCE) {
        ics->num_sfbs = is_960 ? num_sfbs_120[sr_idx] : num_sfbs_128[sr_idx];
        const uint16_t *offsets = is_960 ? sfb_offsets_120[sr_idx] : sfb_offsets_128[sr_idx];
        for (int i = 0; i <= ics->num_sfbs && i < 68; i++) {
            ics->sfb_offsets[i] = offsets[i];
        }
    } else {
        ics->num_sfbs = is_960 ? num_sfbs_960[sr_idx] : num_sfbs_1024[sr_idx];
        const uint16_t *offsets = is_960 ? sfb_offsets_960[sr_idx] : sfb_offsets_1024[sr_idx];
        for (int i = 0; i <= ics->num_sfbs && i < 68; i++) {
            ics->sfb_offsets[i] = offsets[i];
        }
    }
#else
    if (ics->window_sequence == EIGHT_SHORT_SEQUENCE) {
        ics->num_sfbs = num_sfbs_128[sr_idx];
        const uint16_t *offsets = sfb_offsets_128[sr_idx];
        for (int i = 0; i <= ics->num_sfbs && i < 68; i++) {
            ics->sfb_offsets[i] = offsets[i];
        }
    } else {
        ics->num_sfbs = num_sfbs_1024[sr_idx];
        const uint16_t *offsets = sfb_offsets_1024[sr_idx];
        for (int i = 0; i <= ics->num_sfbs && i < 68; i++) {
            ics->sfb_offsets[i] = offsets[i];
        }
    }
#endif
}

void init_huffman_luts(void)
{
    build_huffman_luts();
}

/* One codeword of book (1..12): the decoded tuple. */
static inline uint32_t huff_decode(BitReader *bs, int book)
{
    /* Reuse the same lookahead when a long code needs the second table. */
    uint32_t lookahead = bits_show_fast(bs, HUFF_MAX_LEN);
    HuffEntry e = huff_lut[book - 1][lookahead >> (HUFF_MAX_LEN - HUFF_LUT_BITS)];
    if (e & 15) {
        bits_skip(bs, e & 15);
        return e >> 4;
    }
    int t = e >> 4;
    if (t < 0 || t >= HUFF_SUBTREES) return 0;
    int depth = huff_subtree[t].depth;
    uint32_t rest = (lookahead >> (HUFF_MAX_LEN - HUFF_LUT_BITS - depth)) & ((1U << depth) - 1);
    e = huff_sub[huff_subtree[t].start + rest];
    uint32_t skip = e & 15;
    if (skip == 0 && depth > 0) return 0;
    bits_skip(bs, HUFF_LUT_BITS + skip);
    return e >> 4;
}

#define DECODE_HUFF_SF(bs) ((int)huff_decode((bs), 12))

#if MAX_CHANNELS >= 3
int decode_coupling_gain(BitReader *bs)
{
    return DECODE_HUFF_SF(bs) - 60;
}
#endif

static inline void decode_quad(BitReader *bs, int book, int *v, int *w, int *x, int *y)
{
    /* Quad books (1..4) carry values in {-1,0,1} and have no escape path. */
    uint32_t t = huff_decode(bs, book);
    int v_val = (int)(t & 3), w_val = (int)((t >> 2) & 3), x_val = (int)((t >> 4) & 3), y_val = (int)((t >> 6) & 3);
    if (book <= 2) {
        /* signed 4-tuple: values in {-1, 0, 1} */
        *v = v_val - 1; *w = w_val - 1; *x = x_val - 1; *y = y_val - 1;
    } else {
        /* unsigned 4-tuple: a sign bit follows for each non-zero value */
        uint32_t count = (v_val != 0) + (w_val != 0) + (x_val != 0) + (y_val != 0);
        uint32_t signs = count ? bits_get_fast(bs, count) : 0;
        uint32_t remaining = count;
        int sign;
        /* Zero stays zero under either sign, avoiding per-value branches. */
        remaining -= v_val != 0;
        sign = (int)((signs >> remaining) & 1U);
        v_val = (v_val ^ -sign) + sign;
        remaining -= w_val != 0;
        sign = (int)((signs >> remaining) & 1U);
        w_val = (w_val ^ -sign) + sign;
        remaining -= x_val != 0;
        sign = (int)((signs >> remaining) & 1U);
        x_val = (x_val ^ -sign) + sign;
        remaining -= y_val != 0;
        sign = (int)((signs >> remaining) & 1U);
        y_val = (y_val ^ -sign) + sign;
        *v = v_val; *w = w_val; *x = x_val; *y = y_val;
    }
}

/* The escape prefix has at most 8 ones, so a magnitude never exceeds 8191; a
 * longer run is corrupt and is clamped instead of shifting out of range. */
static inline int decode_escape(BitReader *bs)
{
    int prefix = 0;
    while (prefix < 8 && bits_get_1(bs)) prefix++;
    if (prefix == 8) bits_get_1(bs);
    return (1 << (prefix + 4)) + (int)bits_get_fast(bs, (uint32_t)prefix + 4);
}

static inline void decode_pair(BitReader *bs, int book, int *x, int *y)
{
    uint32_t t = huff_decode(bs, book);
    *x = (int)(t & 63);
    *y = (int)(t >> 6);

    if (book == 5 || book == 6) {
        /* signed 2-tuples in [-4, 4], no sign bits */
        *x -= 4;
        *y -= 4;
    } else if (book == 11) {
        /* the sign bits of both values come right after the codeword, the
         * escape sequences (for a magnitude of 16) after those */
        int abs_x = *x, abs_y = *y;
        bool neg_x = abs_x && bits_get_1(bs);
        bool neg_y = abs_y && bits_get_1(bs);
        if (abs_x == 16) {
            abs_x = decode_escape(bs);
#ifdef FAAD_STATS
            g_faadStats.escbookMagnitudeEscapes++;
#endif
        }
        if (abs_y == 16) {
            abs_y = decode_escape(bs);
#ifdef FAAD_STATS
            g_faadStats.escbookMagnitudeEscapes++;
#endif
        }
        *x = neg_x ? -abs_x : abs_x;
        *y = neg_y ? -abs_y : abs_y;
    } else {
        /* unsigned 2-tuple: a sign bit follows for each non-zero value */
        if (*x) if (bits_get_1(bs)) *x = -*x;
        if (*y) if (bits_get_1(bs)) *y = -*y;
    }
}

faad_status decode_scale_factor_data(BitReader *bs, ICSInfo *ics, uint32_t sample_rate)
{
    setup_sfb_offsets(ics, sample_rate);

    int sf = ics->global_gain;
    int is_pos = 0;
    int pns_energy = ics->global_gain - 90; /* §4.6.13.3: noise_nrg starts from global_gain, not the running sf */
    bool is_first_pns = true;

    int max_sfb = ics->max_sfb < ics->num_sfbs ? ics->max_sfb : ics->num_sfbs;
    if (max_sfb > MAX_SFB) max_sfb = MAX_SFB;
    for (int g = 0; g < ics->num_window_groups && g < 8; g++) {
        for (int sfb = 0; sfb < max_sfb; sfb++) {
            int cb = ics->sfb_cb[g][sfb];
#ifdef FAAD_STATS
            g_faadStats.totalBands++;
#endif
            if (cb == 0) {
                continue;
            } else if (cb == 13) { /* PNS */
#ifdef FAAD_STATS
                g_faadStats.pnsBands++;
#endif
                if (is_first_pns) {
                    pns_energy += (int)bits_get(bs, 9) - 256;
                    is_first_pns = false;
                } else {
                    int dpns = DECODE_HUFF_SF(bs);
                    pns_energy += dpns - 60;
                }
                ics->scalefactors[g][sfb] = (int16_t)pns_energy;
            } else if (cb == 14 || cb == 15) { /* Intensity stereo */
#ifdef FAAD_STATS
                g_faadStats.isBands++;
#endif
                int dis = DECODE_HUFF_SF(bs);
                is_pos += dis - 60; /* signed: negative positions boost the right channel */
                ics->scalefactors[g][sfb] = (int16_t)is_pos;
            } else {
                int dsf = DECODE_HUFF_SF(bs);
                sf += dsf - 60;
                if (sf < 0) sf = 0;
                if (sf > 255) sf = 255;
                ics->scalefactors[g][sfb] = (int16_t)sf;
            }
        }
    }
    return FAAD_OK;
}

static inline float pow_4_3_fast(int x)
{
    int abs_x = abs(x);
    if (abs_x < POW_4_3_LUT_SIZE) {
        return copysignf(pow_4_3_lut[abs_x], (float)x);
    }
    return copysignf(powf((float)abs_x, 4.0f / 3.0f), (float)x);
}

/* §4.6.4.3: a pulse adds to the quantized value, away from zero, before
 * inverse quantization; the line is re-quantized from its dequantized
 * value, which is exact for the integer magnitudes the books carry. */
static void apply_pulses(const ICSInfo *ics, float *spec, int max_sfb)
{
    for (int i = 0; i < ics->pulse_count; i++) {
        int k = ics->pulse_pos[i];
        int sfb = 0;
        while (sfb < max_sfb && ics->sfb_offsets[sfb + 1] <= k) sfb++;
        if (sfb >= max_sfb) continue;
        int cb = ics->sfb_cb[0][sfb];
        if (cb == 0 || cb >= 13) continue;
        float scale = sf_scale_lut[SF_SCALE_BIAS + ics->scalefactors[0][sfb]]; /* clamped to 0..255 when read */
        float q = floorf(powf(fabsf(spec[k]) / scale, 0.75f) + 0.5f);
        if (spec[k] < 0.0f) q = -q;
        q += (q > 0.0f) ? ics->pulse_amp[i] : -(float)ics->pulse_amp[i];
        spec[k] = copysignf(powf(fabsf(q), 4.0f / 3.0f), q) * scale;
    }
}

faad_status decode_spectral_data(BitReader *bs, ICSInfo *ics, float *spec)
{
    int window_offset = 0;
    const uint16_t * restrict sfb_offsets = ics->sfb_offsets;
    int max_sfb = ics->max_sfb < ics->num_sfbs ? ics->max_sfb : ics->num_sfbs;
    if (max_sfb > MAX_SFB) max_sfb = MAX_SFB;

#ifndef FAAD_DISABLE_DAB
    int short_len = ICS_IS_960(ics) ? 120 : 128;
    int long_len = ICS_IS_960(ics) ? 960 : 1024;
#else
    int short_len = 128;
    int long_len = 1024;
#endif

    for (int g = 0; g < ics->num_window_groups && g < 8; g++) {
        int win_group_len = ics->window_group_length[g];
        for (int sfb = 0; sfb < max_sfb; sfb++) {
            int cb = ics->sfb_cb[g][sfb];
            if (cb == 0 || cb >= 13) continue;
            {
                int sf = ics->scalefactors[g][sfb];
                float scale = (sf >= 0 && sf < 256) ? sf_scale_lut[SF_SCALE_BIAS + sf] : powf(2.0f, 0.25f * (sf - 100));

                int start_k = sfb_offsets[sfb];
                int end_k = sfb_offsets[sfb + 1];
                if (start_k >= long_len) continue;
                if (end_k > long_len) end_k = long_len;

                for (int w = 0; w < win_group_len; w++) {
                    float * restrict ptr = spec + (window_offset + w) * short_len + start_k;
                    int k = start_k;
                    if (cb <= 4) {
                        while (k < end_k) {
                            int v, w_val, x, y;
                            decode_quad(bs, cb, &v, &w_val, &x, &y);
                            ptr[0] = pow_4_3_fast(v) * scale;
                            ptr[1] = pow_4_3_fast(w_val) * scale;
                            ptr[2] = pow_4_3_fast(x) * scale;
                            ptr[3] = pow_4_3_fast(y) * scale;
                            ptr += 4;
                            k += 4;
                        }
                    } else {
                        while (k < end_k) {
                            int x, y;
                            decode_pair(bs, cb, &x, &y);
                            ptr[0] = pow_4_3_fast(x) * scale;
                            ptr[1] = pow_4_3_fast(y) * scale;
                            ptr += 2;
                            k += 2;
                        }
                    }
                }
            }
        }
        window_offset += win_group_len;
    }

    if (ics->pulse_count) apply_pulses(ics, spec, max_sfb);
    return FAAD_OK;
}
