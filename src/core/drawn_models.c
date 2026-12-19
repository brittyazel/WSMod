// drawn_models.c - which models the scene's recorded passes drew in a frame (see drawn_models.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "drawn_models.h"

#include "../utils/array.h"

#include <stdint.h>
#include <stdlib.h>

/// The fewest models a list is made room for.
static constexpr size_t MINIMUM_MODELS = 4096;
/// The most models a list notes before its frame ends: past it (a frame never ended) the rest are left out.
static constexpr size_t MAXIMUM_MODELS = 1u << 20;

/// One pass's models: those being noted this frame, and the ended frame's, sorted and without repeats.
typedef struct {
    const void** noting;
    size_t noting_count;
    size_t noting_capacity;
    const void** ended;
    size_t ended_count;
    size_t ended_capacity;
} PassModels;

static bool g_wanted;
static PassModels g_passes[WSMOD_DRAWN_PASSES];

/// qsort's and bsearch's order of two model pointers.
///
/// @param a  The first pointer's address.
/// @param b  The second's.
/// @return Below, at or above 0 as the first is below, equal to or above the second.
static int compare_models(const void* a, const void* b) {
    const uintptr_t first = (uintptr_t)*(const void* const*)a;
    const uintptr_t second = (uintptr_t)*(const void* const*)b;
    return (first > second) - (first < second);
}

/// Sets the flag.
void wsmod_drawn_models_want() {
    g_wanted = true;
}

/// Reads the flag.
bool wsmod_drawn_models_wanted() {
    return g_wanted;
}

/// Appends the model to the pass's list being noted (one past MAXIMUM_MODELS or the memory there is is left out).
void wsmod_drawn_models_add(const WSModDrawnPass pass, const void* model) {
    PassModels* p = &g_passes[pass];
    if (!model || p->noting_count >= MAXIMUM_MODELS ||
        !wsmod_array_reserve((void**)&p->noting, &p->noting_capacity, p->noting_count + 1, sizeof *p->noting,
                             MINIMUM_MODELS)) {
        return;
    }
    p->noting[p->noting_count++] = model;
}

/// Sorts each pass's noted models into its ended list, without repeats, and empties the noted list.
void wsmod_drawn_models_end_frame() {
    for (size_t i = 0; i < WSMOD_DRAWN_PASSES; i++) {
        PassModels* p = &g_passes[i];
        p->ended_count = 0;
        if (p->noting_count > 0 && wsmod_array_reserve((void**)&p->ended, &p->ended_capacity, p->noting_count,
                                                       sizeof *p->ended, MINIMUM_MODELS)) {
            qsort(p->noting, p->noting_count, sizeof *p->noting, compare_models);
            for (size_t j = 0; j < p->noting_count; j++) {
                if (p->ended_count == 0 || p->ended[p->ended_count - 1] != p->noting[j]) {
                    p->ended[p->ended_count++] = p->noting[j];
                }
            }
        }
        p->noting_count = 0;
    }
}

/// Looks the model up in the pass's ended list.
bool wsmod_drawn_models_contains(const WSModDrawnPass pass, const void* model) {
    const PassModels* p = &g_passes[pass];
    return p->ended_count > 0 && bsearch(&model, p->ended, p->ended_count, sizeof *p->ended, compare_models);
}

/// The ended list's length.
size_t wsmod_drawn_models_count(const WSModDrawnPass pass) {
    return g_passes[pass].ended_count;
}
