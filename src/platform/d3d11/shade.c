// shade.c - how much more light the shade gets (see shade.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "shade.h"

/// How long a part counts as ready after it was, in milliseconds: some frames, however slow.
static constexpr uint64_t READY_MS = 250;

static float g_asked = 1.0f;
static uint64_t g_ready_until_ms[WSMOD_SHADE_PARTS];

/// Notes it.
void wsmod_shade_ask(const float times) {
    g_asked = times;
}

/// Notes until when.
void wsmod_shade_ready(const WSModShadePart part, const uint64_t now_ms) {
    g_ready_until_ms[part] = now_ms + READY_MS;
}

/// Looks at every part.
float wsmod_shade_times(const uint64_t now_ms) {
    for (int part = 0; part < WSMOD_SHADE_PARTS; part++) {
        if (now_ms >= g_ready_until_ms[part]) {
            return 1.0f;
        }
    }
    return g_asked;
}
