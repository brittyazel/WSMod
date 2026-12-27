// near_casters.c - the walk over the scene's characters, and the pass's items of those (see near_casters.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "near_casters.h"

#include "near_maps.h"
#include "pass_items.h"

#include "../../platform/game/character_list.h"
#include "../../platform/game/image.h"
#include "../../platform/game/model_layout.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <string.h>

/// How far what a character holds or wears may reach out of its box.
static constexpr float HELD_M = 1.0f;
/// What is as wide and goes down is allowed for (sinking): lifts are characters to the game. What is smaller shades
/// little of itself, and every step down a stair would count.
static constexpr float LARGE_M = 4.0f;

static WSModPassItems g_items; ///< The characters'.
static bool g_too_many; ///< There were more of them than have room.
static float g_used[4]; ///< Where in the character map they are.
/// The items of what flies, left out of the game's map while shadows show in the air: a lone bird drew a streak of
/// shade across the sky, in the beams (godrays). What is in our maps has its shadow on the ground all the same.
static WSModPassItems g_flyers;
/// Higher above the player than this it flies: people on the hills round a town stand 10 to 14 m up.
static constexpr float FLYING_M = 15.0f;

static WSModSinking g_sinking;

/// Neither models nor items.
void wsmod_near_casters_clear() {
    g_items.model_count = 0;
    g_items.item_count = 0;
    g_flyers.model_count = 0;
    g_flyers.item_count = 0;
}

/// Notes how high a character is that is in the maps that are drawn in turn, if it is large.
///
/// @param model  Its model.
/// @param min    Its box, HELD_M larger on every side: the smallest corner.
/// @param max    The largest.
static void see_large(const uint8_t* model, const float min[3], const float max[3]) {
    constexpr float least = LARGE_M + 2.0f * HELD_M;
    if (max[0] - min[0] < least && max[2] - min[2] < least) {
        return;
    }
    float place[3];
    memcpy(place, model + WSMOD_MODEL_PLACE, sizeof place);
    wsmod_sinking_see(&g_sinking, model, place[1]);
}

/// One walk over the scene's characters: each by its box against the window.
void wsmod_near_casters_list(const uint8_t* scene, const float to_clip[4][4], const WSModCloseUp* close_up,
                             const bool around) {
    const WSModNearMapKind* kind = wsmod_near_maps_kind(WSMOD_NEAR_CHARACTERS);
    const float edge = kind->edge_m / kind->size_m;
    constexpr float nothing[4] = {1.0f, 1.0f, 0.0f, 0.0f};
    memcpy(g_used, nothing, sizeof g_used);
    float at[3];
    const bool leave_out_flyers = !around && wsmod_scene_view_air_distance() > 0.0f && wsmod_world_player_place(at);
    const uint8_t* next;
    for (const uint8_t* character = wsmod_pointer_at(scene + WSMOD_CHARACTER_LIST); character; character = next) {
        next = wsmod_pointer_at(character + WSMOD_CHARACTER_NEXT);
        float min[3];
        float max[3];
        if (!wsmod_character_box(character, HELD_M, min, max)) {
            continue;
        }
        if (leave_out_flyers && min[1] - at[1] > FLYING_M && g_flyers.model_count < WSMOD_PASS_ITEMS_MODELS) {
            const WSModPassItemsModel flyer = {
                    .model = wsmod_pointer_at(character + WSMOD_CHARACTER_MODEL), .only_later = true,
                };
            g_flyers.models[g_flyers.model_count] = flyer;
            g_flyers.model_count++;
        }
        const WSModCloseUpFit fit = wsmod_close_up_fit(close_up, to_clip, min, max, edge);
        if (fit == WSMOD_CLOSE_UP_OUTSIDE) {
            see_large(wsmod_pointer_at(character + WSMOD_CHARACTER_MODEL), min, max);
            continue;
        }
        const uint8_t* model = wsmod_pointer_at(character + WSMOD_CHARACTER_MODEL);
        const bool has_room = g_items.model_count < WSMOD_PASS_ITEMS_MODELS;
        if (fit == WSMOD_CLOSE_UP_OVERLAPS || !has_room) {
            see_large(model, min, max); // it is in the maps drawn in turn
        }
        if (!has_room) {
            g_too_many = true;
            continue;
        }
        const WSModPassItemsModel wanted = {.model = model, .only_later = fit == WSMOD_CLOSE_UP_INSIDE};
        g_items.models[g_items.model_count] = wanted;
        wsmod_close_up_use(close_up, to_clip, min, max, HELD_M, g_used);
        g_items.model_count++;
    }
}

/// Logs, once each, that there was no room for all characters or their items, or for all large things.
static void note_limits() {
    static bool said_items;
    static bool said_things;
    if (!said_items && (g_too_many || g_items.full || g_flyers.full)) {
        said_items = true;
        wsmod_log("shadows: more characters around the player than there is room for (%zu, of %zu parts): the "
                  "rest stay in the other maps", WSMOD_PASS_ITEMS_MODELS, WSMOD_PASS_ITEMS_MAX);
    }
    if (!said_things && g_sinking.full) {
        said_things = true;
        wsmod_log("shadows: more than %d large characters at once: some may flicker as they go down",
                  WSMOD_SINKING_THINGS);
    }
}

/// Logs that something flying was left out, the first time.
static void note_flyers() {
    static bool said;
    if (!said && g_flyers.item_count > 0) {
        said = true;
        wsmod_log("shadows: what flies more than %.0f m above the player casts no shadow in the air",
                  (double)FLYING_M);
    }
}

/// The characters' first: those wholly in their map are out of the pass then, and are not noted as flying.
void wsmod_near_casters_take(uint8_t* const* head, const uint32_t mask, const bool around) {
    const void* draw = wsmod_game_image_rva_to_ptr(WSMOD_MODEL_DRAW_RVA, 1);
    if (around || g_items.model_count > 0) { // (around the player, for the renderer the scenery is drawn by too)
        wsmod_pass_items_take(&g_items, head, mask, draw);
    }
    if (g_flyers.model_count > 0) {
        wsmod_pass_items_take(&g_flyers, head, mask, draw);
        note_flyers();
    }
    note_limits();
}

/// As the items' walk found it.
uint8_t* wsmod_near_casters_renderer() {
    return g_items.renderer;
}

/// g_used.
const float* wsmod_near_casters_used() {
    return g_used;
}

/// The flyers' masks, then the chain.
bool wsmod_near_casters_only(uint8_t** head) {
    wsmod_pass_items_give_back(&g_flyers);
    if (g_items.item_count == 0) {
        return false;
    }
    wsmod_pass_items_only(&g_items, head);
    return true;
}

/// The chain as it was.
void wsmod_near_casters_put_back(uint8_t** head) {
    wsmod_pass_items_put_back(&g_items, head);
}

/// Told to sinking.
void wsmod_near_casters_in(const WSModSinkingMap drawn) {
    wsmod_sinking_frame(&g_sinking, drawn);
}

/// As sinking allows.
float wsmod_near_casters_sunk(const WSModSinkingMap map) {
    return wsmod_sinking_allowed(&g_sinking, map);
}
