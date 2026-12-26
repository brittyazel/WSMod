// far_view.c - see far_view.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "far_view.h"

#include "../log.h"

#include <stddef.h>

static WSModFarDraw* g_draws[WSMOD_MOST_FAR_DRAWS]; ///< Set during startup only.
static size_t g_count;

/// Keeps it.
bool wsmod_far_view_draw_on(WSModFarDraw* draw) {
    if (g_count == WSMOD_MOST_FAR_DRAWS) {
        wsmod_log("game/far_view: too many draw on the far land");
        return false;
    }
    g_draws[g_count] = draw;
    g_count++;
    return true;
}

/// In the order they came.
void wsmod_far_view_drawn(const WSModFarView* view) {
    for (size_t i = 0; i < g_count; i++) {
        g_draws[i](view);
    }
}
