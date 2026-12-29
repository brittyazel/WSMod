// model_sizes.c - see model_sizes.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_sizes.h"

#include "../../utils/text.h"

#include <stddef.h>
#include <string.h>

/// How many models are remembered: a power of 2, and twice as many as all maps have of the largest type that is asked
/// for.
static constexpr size_t PLACES = 4096;
/// With so many all are forgotten, so that there is always a free place to end a search at.
static constexpr size_t MOST = PLACES / 4 * 3;

/// A model.
typedef struct {
    uint64_t mark; ///< 0: the place is free.
    float radius;
} Known;

static Known g_known[PLACES];
static size_t g_count;

/// Letter by letter.
uint64_t wsmod_model_mark(const uint16_t* name) {
    uint64_t mark = 14695981039346656037u;
    for (; *name != 0; name++) {
        mark = (mark ^ wsmod_small_letter(*name)) * 1099511628211u;
    }
    return mark != 0 ? mark : 1;
}

/// Finds a model's place, or the free one it would have.
///
/// @param mark  Its mark.
/// @return It.
static Known* find(const uint64_t mark) {
    size_t place = (size_t)(mark % PLACES);
    while (g_known[place].mark != 0 && g_known[place].mark != mark) {
        place = (place + 1) % PLACES;
    }
    return &g_known[place];
}

/// From its place.
bool wsmod_model_radius(const uint64_t mark, float* radius) {
    const Known* known = find(mark);
    *radius = known->radius;
    return known->mark == mark;
}

/// In its place, or the first free one after it.
void wsmod_model_radius_note(const uint64_t mark, const float radius) {
    Known* known = find(mark);
    if (known->mark == 0 && g_count == MOST) {
        memset(g_known, 0, sizeof g_known);
        g_count = 0;
        known = find(mark);
    }
    if (known->mark == 0) {
        g_count++;
    }
    known->mark = mark;
    known->radius = radius;
}
