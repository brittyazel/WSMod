// model_matrices.c - see model_matrices.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_matrices.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <string.h>

/// FUN_1402f5fc0: gives a model its matrix. The game makes a sky's from the two angles just before it draws them.
///
/// @param model   The model.
/// @param matrix  Four rows of four.
typedef void SetMatrix(uint8_t* model, const float* matrix);
static constexpr uint32_t SET_MATRIX_RVA = 0x2f5fc0;
#define SET_MATRIX_START "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F1 41 B8 40 00 00 00 48 83 C1 50 48 8B FA"
static SetMatrix set_matrix_detour;
static SetMatrix* g_real_set_matrix;

/// Those that have one of ours. A sky of the game's has up to 8 of them, and a few skies are there at once.
static constexpr size_t MOST_TURNED = 32;

static struct {
    uint64_t model; ///< 0: none.
    unsigned frames; ///< For how many more it counts.
    alignas(16) float matrix[16];
} g_turned[MOST_TURNED];

static size_t g_turned_end; ///< Past the last that is used: this is looked through for every model the game places.

/// Replacement for FUN_1402f5fc0 (see SetMatrix): one of these gets ours.
///
/// @param model   The model.
/// @param matrix  Its matrix, but for those.
static void set_matrix_detour(uint8_t* model, const float* matrix) {
    for (size_t i = 0; i < g_turned_end; i++) {
        if (g_turned[i].model == (uint64_t)(uintptr_t)model) {
            g_real_set_matrix(model, g_turned[i].matrix);
            return;
        }
    }
    g_real_set_matrix(model, matrix);
}

/// Checks the game's code, then hooks it.
bool wsmod_model_matrices_install() {
    return wsmod_game_image_matches_pattern(SET_MATRIX_RVA, SET_MATRIX_START) &&
        wsmod_hook_install(SET_MATRIX_RVA, (void*)set_matrix_detour, (void**)&g_real_set_matrix);
}

/// In a place that is free.
float* wsmod_model_matrix(const uint64_t model) {
    size_t at = 0;
    while (at < MOST_TURNED && g_turned[at].model != model) {
        at++;
    }
    for (size_t i = 0; at == MOST_TURNED && i < MOST_TURNED; i++) {
        at = g_turned[i].model == 0 ? i : at;
    }
    if (at == MOST_TURNED) {
        static bool said;
        if (!said) {
            said = true;
            wsmod_log("skybox: over %u rings, nebulas, and stars at once, the rest stay where the game has them",
                      (unsigned)MOST_TURNED);
        }
        return nullptr;
    }
    g_turned[at].frames = 3;
    g_turned[at].model = model;
    g_turned_end = at >= g_turned_end ? at + 1 : g_turned_end;
    return g_turned[at].matrix;
}

/// Each lives for a few frames.
void wsmod_model_matrices_age() {
    size_t end = 0;
    for (size_t i = 0; i < MOST_TURNED; i++) {
        if (g_turned[i].frames > 0) {
            g_turned[i].frames--;
        }
        if (g_turned[i].frames == 0) {
            g_turned[i].model = 0;
        }
        end = g_turned[i].model != 0 ? i + 1 : end;
    }
    g_turned_end = end;
}

/// Clears the table.
void wsmod_model_matrices_drop() {
    memset(g_turned, 0, sizeof g_turned);
    g_turned_end = 0;
}
