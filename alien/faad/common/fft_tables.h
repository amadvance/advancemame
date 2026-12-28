/*
 * FAAC - Freeware Advanced Audio Coder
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

#ifndef FFT_TABLES_H
#define FFT_TABLES_H

#include <math.h>

#include "const_tables.h"
#include "fft.h"

/* Double, as the extra precision is free in tables built once. */
#ifndef M_PI_DOUBLE
#define M_PI_DOUBLE 3.14159265358979323846
#endif

/* Radix-4 twiddles of the longest transform's first stage, six floats per
 * butterfly (W^j, W^2j, W^3j as cos, -sin). Shorter transforms and later stages
 * need a subset of these angles, so they step through the same entries.
 * Read-only once built, so every handle shares them. */
#define TW_LONG 128 /* butterflies */

#ifdef FAAC_CONST_TABLES

/* The three factors of butterfly j of n */
#define TWIDDLE(j, n) (fftfloat)CT_COSQ((double)(j) / (n)), (fftfloat)-CT_SINQ((double)(j) / (n))
#define TWIDDLES(j, n) TWIDDLE(j, n), TWIDDLE(2 * (j), n), TWIDDLE(3 * (j), n)
#define TWIDDLES_128(j) TWIDDLES(j, 128)

static const fftfloat twiddles[6 * TW_LONG] = { CT_REP128(TWIDDLES_128, 0) };

static void build_twiddles(void) {}

#else

static fftfloat twiddles[6 * TW_LONG];

static void build_twiddles(void)
{
    fftfloat *tw = twiddles;
    int i, m;

    /* W_n^(m*i) = exp(-2*pi*i*m/n) */
    for (m = 1; m <= 3; m++, tw += 2)
    {
        for (i = 0; i < TW_LONG; i++)
        {
            double theta = 2.0 * M_PI_DOUBLE * (double)(m * i) / (double)(4 * TW_LONG);
            tw[6 * i] = (fftfloat)cos(theta);
            tw[6 * i + 1] = (fftfloat)-sin(theta);
        }
    }
}

#endif

#endif
