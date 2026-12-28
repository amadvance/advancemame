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

#ifndef CONST_TABLES_H
#define CONST_TABLES_H

/* Lookup tables as constant data (FAAC_CONST_TABLES). C allows no cos() in a
 * static initializer, and only some compilers fold it there, so these macros
 * expand to plain arithmetic that every compiler has to evaluate itself.
 * Tables without a short formula are written out as numbers, which the table
 * tests print when they no longer match the computed ones. */
#ifdef FAAC_CONST_TABLES

/* f(i), f(i + 1), ... for the number of entries in the name */
#define CT_REP2(f, i) f(i), f((i) + 1)
#define CT_REP4(f, i) CT_REP2(f, i), CT_REP2(f, (i) + 2)
#define CT_REP8(f, i) CT_REP4(f, i), CT_REP4(f, (i) + 4)
#define CT_REP16(f, i) CT_REP8(f, i), CT_REP8(f, (i) + 8)
#define CT_REP32(f, i) CT_REP16(f, i), CT_REP16(f, (i) + 16)
#define CT_REP64(f, i) CT_REP32(f, i), CT_REP32(f, (i) + 32)
#define CT_REP128(f, i) CT_REP64(f, i), CT_REP64(f, (i) + 64)
#define CT_REP256(f, i) CT_REP128(f, i), CT_REP128(f, (i) + 128)
#define CT_REP512(f, i) CT_REP256(f, i), CT_REP256(f, (i) + 256)
#define CT_REP1024(f, i) CT_REP512(f, i), CT_REP512(f, (i) + 512)

#define CT_PI 3.14159265358979323846

/* sin(x) for |x| <= pi/2: the Taylor series in z = x * x, whose first dropped
 * term is below 1e-13 */
#define CT_SINC(z) \
    (1 - (z) / 6 * (1 - (z) / 20 * (1 - (z) / 42 * (1 - (z) / 72 * (1 - (z) / 110 * \
    (1 - (z) / 156 * (1 - (z) / 210 * (1 - (z) / 272 * (1 - (z) / 342)))))))))
#define CT_SIN(x) ((x) * CT_SINC((x) * (x)))

/* sin and cos of pi * x for |x| < 31, wrapped to |x| <= 1, where the series
 * needs four more terms */
#define CT_SINC_PI(z) \
    (1 - (z) / 6 * (1 - (z) / 20 * (1 - (z) / 42 * (1 - (z) / 72 * (1 - (z) / 110 * \
    (1 - (z) / 156 * (1 - (z) / 210 * (1 - (z) / 272 * (1 - (z) / 342 * (1 - (z) / 420 * \
    (1 - (z) / 506 * (1 - (z) / 600 * (1 - (z) / 702)))))))))))))
#define CT_WRAP(x) ((x) + 33 - 2 * (int)(((x) + 33) / 2) - 1)
#define CT_SINPI(x) (CT_PI * CT_WRAP(x) * CT_SINC_PI(CT_PI * CT_PI * CT_WRAP(x) * CT_WRAP(x)))
#define CT_COSPI(x) CT_SINPI((x) + 0.5)

/* sin and cos of t quarter turns, for 0 <= t <= 3 */
#define CT_SINQ(t) ((t) <= 1 ? CT_SIN(CT_PI / 2 * (t)) : CT_SIN(CT_PI / 2 * (2 - (t))))
#define CT_COSQ(t) ((t) <= 2 ? CT_SIN(CT_PI / 2 * (1 - (t))) : CT_SIN(CT_PI / 2 * ((t) - 3)))

/* 2^(n/4) for -400 <= n < 500. The power of two is a product of two halves,
 * as a single shift would exceed 64 bits. */
#define CT_POW2_HALF(e) \
    ((e) >= 0 ? (double)(1ull << ((e) >= 0 ? (e) : 0)) : 1.0 / (double)(1ull << ((e) < 0 ? -(e) : 0)))
#define CT_POW2(e) (CT_POW2_HALF((e) / 2) * CT_POW2_HALF((e) - (e) / 2))
#define CT_ROOT(r) \
    ((r) == 0 ? 1.0 : (r) == 1 ? 1.18920711500272106672 : (r) == 2 ? 1.41421356237309504880 : 1.68179283050742908606)
#define CT_EXP2Q(n) (CT_ROOT(((n) + 400) % 4) * CT_POW2(((n) + 400) / 4 - 100))

#endif

#endif
