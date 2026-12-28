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

#ifndef DEQUANT_TABLES_H
#define DEQUANT_TABLES_H

#include <math.h>

#include "const_tables.h"

#define POW_4_3_LUT_SIZE 128

/* 2^((sf - 100)/4) from entry SF_SCALE_BIAS on. The entries before it are the
 * weakest intensity stereo positions, 2^(-position/4). */
#define IS_POS_RANGE 128
#define SF_SCALE_BIAS (IS_POS_RANGE - 100)
#define SF_SCALE_SIZE (SF_SCALE_BIAS + 256)

#ifdef FAAC_CONST_TABLES

static const float pow_4_3_lut[POW_4_3_LUT_SIZE] = {
    0.0f, 1.0f, 2.51984215f, 4.32674885f, 6.34960461f, 8.54988003f, 10.9027243f, 13.3905191f,
    16.0000019f, 18.7207565f, 21.5443497f, 24.4637833f, 27.4731445f, 30.5673542f, 33.7419968f,
    36.993187f, 40.3174782f, 43.711792f, 47.1733513f, 50.6996384f, 54.2883606f, 57.9374161f,
    61.6448746f, 65.4089508f, 69.2279892f, 73.1004562f, 77.02491f, 81.0000076f, 85.0245056f,
    89.0971985f, 93.2169876f, 97.3828125f, 101.593681f, 105.848648f, 110.14682f, 114.487335f,
    118.8694f, 123.292229f, 127.755081f, 132.257263f, 136.798096f, 141.376923f, 145.993134f,
    150.646133f, 155.335358f, 160.060226f, 164.820221f, 169.614853f, 174.443604f, 179.306015f,
    184.201599f, 189.129944f, 194.090607f, 199.083176f, 204.107239f, 209.162415f, 214.248322f,
    219.364594f, 224.51088f, 229.686829f, 234.89209f, 240.126373f, 245.389313f, 250.680649f,
    256.000031f, 261.347229f, 266.721893f, 272.123779f, 277.552582f, 283.008087f, 288.490021f,
    293.998108f, 299.532135f, 305.091827f, 310.676941f, 316.287292f, 321.922638f, 327.582764f,
    333.267426f, 338.97644f, 344.709625f, 350.466705f, 356.247559f, 362.051941f, 367.879669f,
    373.730591f, 379.604492f, 385.501221f, 391.420563f, 397.362396f, 403.326508f, 409.312744f,
    415.320953f, 421.350983f, 427.402649f, 433.47583f, 439.570343f, 445.686066f, 451.822845f,
    457.98053f, 464.158966f, 470.358032f, 476.577606f, 482.817535f, 489.077698f, 495.357971f,
    501.658173f, 507.978241f, 514.318054f, 520.677429f, 527.056274f, 533.454529f, 539.871948f,
    546.308533f, 552.76416f, 559.238708f, 565.731995f, 572.243958f, 578.774536f, 585.323608f,
    591.890991f, 598.476685f, 605.080566f, 611.702454f, 618.342346f, 625.000122f, 631.675659f,
    638.368896f
};

#define SF_SCALE(i) (float)CT_EXP2Q((i) - IS_POS_RANGE)
static const float sf_scale_lut[SF_SCALE_SIZE] = {
    CT_REP256(SF_SCALE, 0), CT_REP16(SF_SCALE, 256), CT_REP8(SF_SCALE, 272), CT_REP4(SF_SCALE, 280)
};

static void build_dequant_tables(void) {}

#else

static float pow_4_3_lut[POW_4_3_LUT_SIZE];
static float sf_scale_lut[SF_SCALE_SIZE];

static void build_dequant_tables(void)
{
    for (int i = 0; i < POW_4_3_LUT_SIZE; i++) {
        pow_4_3_lut[i] = powf((float)i, 4.0f / 3.0f);
    }
    for (int i = 0; i < SF_SCALE_SIZE; i++) {
        sf_scale_lut[i] = powf(2.0f, 0.25f * (i - IS_POS_RANGE));
    }
}

#endif

#endif
