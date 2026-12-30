// recordable.c - see recordable.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "recordable.h"

#include "building.h"
#include "effect.h"
#include "effect_tables.h"
#include "offscreen.h"
#include "renderer_copy.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/game/renderer_layout.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdint.h>

/// Models are recorded only once their draw's two helpers have set up their static data (the game's compiler does
/// not make that safe for two threads at once): each sets bit 0 of its guard, then fills its data. FUN_1403282e0's
/// (the material layers' constants) first runs at the first model drawn with its own constants; FUN_140262d50's runs
/// early. Until both bits are set the model passes are drawn by the game on the thread that renders, which sets them,
/// and a pass is recorded only after one drawn that way has returned. (A wait of 300 frames that stood in for this
/// check before it was written kept the models on the main thread for the first ~5 s in the world.)
static constexpr uint32_t STATIC_GUARD_RVAS[] = {0xdc0e14, 0xdc0c60};
/// The same for the buildings' draw (FUN_1402d8010): until it is set they are drawn on the thread that renders.
static constexpr uint32_t BUILDING_GUARD_RVA = 0xdc0c68;
/// PTR_140c65688, found at install.
static const void* const* g_helper;
static bool g_said_offscreen;
/// wsmod\parallel_buildings_off is there.
static WSModFileSwitch g_buildings_switch;

/// Whether a function of the game's has set up its static data.
///
/// @param guard_rva  Its guard.
/// @return True once bit 0 of it is set.
static bool set_up(const uint32_t guard_rva) {
    const volatile uint8_t* guard = wsmod_game_image_rva_to_ptr(guard_rva, 1);
    return guard && (*guard & 1) != 0;
}

/// By both guards (STATIC_GUARD_RVAS).
bool wsmod_recordable_models_ready() {
    for (size_t i = 0; i < sizeof STATIC_GUARD_RVAS / sizeof STATIC_GUARD_RVAS[0]; i++) {
        if (!set_up(STATIC_GUARD_RVAS[i])) {
            return false;
        }
    }
    return true;
}

/// Whether buildings can be recorded now: their draw's static data is set up, and the switch is not on (a change is
/// logged).
///
/// @return True if they can.
static bool buildings_recordable() {
    wsmod_file_switch_follow(&g_buildings_switch, GetTickCount64(),
                             "parallel_draws: the buildings are drawn on the main thread",
                             "parallel_draws: the buildings are drawn on several threads again");
    return !g_buildings_switch.on && set_up(BUILDING_GUARD_RVA);
}

/// Whether an effect can be recorded; notes in its batch whether it must be drawn alone and whether it draws anything,
/// and has its emitter's table made if it is to be recorded.
///
/// @param batch  The batch.
/// @param item   Its item.
/// @return True if it can.
static bool effect_recordable(WSModBatch* batch, const void* item) {
    const WSModEffectKind kind = wsmod_effect_kind(item, wsmod_game_image_rva_of);
    batch->draws_nothing = wsmod_effect_draws_nothing(item, kind);
    batch->ribbon = kind == WSMOD_EFFECT_RIBBON && !batch->draws_nothing;
    if (batch->count != 1 || !wsmod_effect_recordable(item, kind, WSMOD_RENDERER_COPY_POINTS_BYTES)) {
        return false;
    }
    if (kind == WSMOD_EFFECT_PARTICLES && !batch->draws_nothing) {
        wsmod_effect_tables_make(wsmod_effect_emitter(item));
    }
    return true;
}

/// Whether a batch can be recorded on another thread. Logs once when a batch draws into targets of its own.
///
/// @param batch      The batch.
/// @param buildings  Whether buildings can be.
/// @return True if it can.
static bool can_record(WSModBatch* batch, const bool buildings) {
    if (batch->count == 0) {
        return batch->kind == WSMOD_BATCH_MODELS;
    }
    const void* first = wsmod_batches_items(batch)[0];
    if (batch->kind == WSMOD_BATCH_BUILDING) {
        return buildings && !wsmod_building_loading(first);
    }
    if (batch->kind == WSMOD_BATCH_EFFECT) {
        return effect_recordable(batch, first);
    }
    if (batch->kind != WSMOD_BATCH_MODELS) {
        return false;
    }
    if (batch->pass != 0 || !wsmod_offscreen_batch(batch->handler, first, g_helper ? *g_helper : nullptr)) {
        return true;
    }
    if (!g_said_offscreen) {
        g_said_offscreen = true;
        wsmod_log("parallel_draws: a model batch draws into targets of its own (the model draw's offscreen branch): "
            "the game draws such a batch on the thread that renders, the others are recorded (logged once)");
    }
    return false;
}

/// can_record for each. All before any is drawn: a building whose load is finished by a draw of this pass is drawn on
/// the thread that renders once more.
void wsmod_recordable_mark() {
    const bool buildings = buildings_recordable();
    const size_t count = wsmod_batches_count();
    for (size_t i = 0; i < count; i++) {
        WSModBatch* batch = wsmod_batches_get(i);
        batch->recordable = can_record(batch, buildings);
    }
}

/// The function that makes the emitters' tables.
bool wsmod_recordable_known() {
    return wsmod_effect_tables_known();
}

/// Finds the helper's pointer and sets up the switch.
void wsmod_recordable_install() {
    g_helper = wsmod_game_image_rva_to_ptr(WSMOD_RENDERER_HELPER_POINTER_RVA, sizeof(void*));
    (void)wsmod_file_switch_init(&g_buildings_switch, "wsmod\\parallel_buildings_off"); // else: never off
}
