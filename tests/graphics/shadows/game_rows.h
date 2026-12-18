// game_rows.h - the lighting's shadow rows as the game had them, shared by the shadows tests
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TESTS_GAME_ROWS_H
#define WSMOD_TESTS_GAME_ROWS_H

// The lighting's cb1 rows 11-14 as the game had them (debug_log_shadow, 2026-12-16): the map's u and v rows, its
// depth row, and the reach and tap offsets (row 14: taps -1, 0, +1 texel of 4096; w = 1 / 45.25 m squared).
static constexpr float GAME_ROWS[4][4] = {
        {0.0022472f, 0.000689629f, 0.0050865f, 0.66312f},
        {-0.00398523f, 0.00159381f, 0.00360218f, 0.615502f},
        {-9.17712e-12f, -0.000742836f, -0.0004525f, 0.961756f},
        {-0.000244141f, 0.0f, 0.000244141f, 0.000488281f},
    };

#endif
