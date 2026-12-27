// sky_drawing.c - see sky_drawing.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_drawing.h"

#include "sky_orbits.h"
#include "sky_order.h"
#include "sky_things.h"

#include "../../platform/game/render_sort.h"
#include "../../platform/log.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// How near a kind of model is.
///
/// @param kind  The kind.
/// @param rank  Receives it.
/// @return False for one that stays where the game draws it.
static bool rank_of(const WSModSkyKind kind, WSModSkyRank* rank) {
    switch (kind) {
    case WSMOD_SKY_THING_STARS:
    case WSMOD_SKY_THING_FAR:
    case WSMOD_SKY_THING_NEBULA:
    case WSMOD_SKY_THING_GREEN_NEBULA:
        *rank = WSMOD_SKY_STARS;
        return true;
    case WSMOD_SKY_THING_PLANET_GLOW:
        *rank = WSMOD_SKY_PLANET_GLOW;
        return true;
    case WSMOD_SKY_THING_PLANET:
        *rank = WSMOD_SKY_PLANET;
        return true;
    case WSMOD_SKY_THING_INNER_RING:
        *rank = WSMOD_SKY_INNER_RING;
        return true;
    case WSMOD_SKY_THING_RING:
    case WSMOD_SKY_THING_RING_AROUND:
        *rank = WSMOD_SKY_RING;
        return true;
    case WSMOD_SKY_THING_MOON_FLAMES:
        *rank = WSMOD_SKY_MOON_FLAMES;
        return true;
    case WSMOD_SKY_THING_MOON:
        *rank = WSMOD_SKY_MOON_IN_RING;
        return true;
    default:
        return false;
    }
}

/// The pass a sky's models are drawn in, and the most items its list has: the world's own is longer.
static constexpr int32_t SKY_PASS = 5;
static constexpr int64_t MOST_ITEMS = 256;
/// What the game sorts that pass's items by: a layer, then how far they are.
static constexpr size_t ITEM_LAYER = 0x0c;
static constexpr size_t ITEM_DISTANCE = 0x10;

/// Before the game sorts a pass's list: deals the places of a sky's things out by what they are.
///
/// @param context  Not used.
/// @param list     Where the first item is.
/// @param sorters  Not used.
/// @param sorter   Not used.
/// @param pass     The pass's number.
/// @param count    How many items there are.
/// @return False: the game sorts it.
static bool before_sort([[maybe_unused]] void* context, void* list, [[maybe_unused]] void* sorters,
                        [[maybe_unused]] void* sorter, void* pass, const int64_t count) {
    int32_t number;
    memcpy(&number, pass, sizeof number);
    if (!wsmod_sky_orbits_shown() || number != SKY_PASS || count > MOST_ITEMS) {
        return false;
    }
    uint8_t* items[WSMOD_SKY_MOST_DRAWN];
    WSModSkyDrawn drawn[WSMOD_SKY_MOST_DRAWN];
    size_t found = 0;
    uint8_t* item;
    memcpy(&item, list, sizeof item);
    while (item && found < WSMOD_SKY_MOST_DRAWN) {
        uint64_t model;
        memcpy(&model, item + WSMOD_RENDER_ITEM_MODEL, sizeof model);
        const WSModSkyThing* thing = wsmod_sky_thing_seen(model);
        if (thing && rank_of(thing->kind, &drawn[found].rank)) {
            memcpy(&drawn[found].layer, item + ITEM_LAYER, sizeof drawn[found].layer);
            memcpy(&drawn[found].distance, item + ITEM_DISTANCE, sizeof drawn[found].distance);
            items[found] = item;
            found++;
        }
        memcpy(&item, item + WSMOD_RENDER_ITEM_NEXT, sizeof item);
    }
    wsmod_sky_order(drawn, found);
    for (size_t i = 0; i < found; i++) {
        memcpy(items[i] + ITEM_LAYER, &drawn[i].layer, sizeof drawn[i].layer);
        memcpy(items[i] + ITEM_DISTANCE, &drawn[i].distance, sizeof drawn[i].distance);
    }
    static bool said;
    if (!said && found > 1) {
        said = true;
        wsmod_log("skybox: %u of the sky's things drawn in order", (unsigned)found);
    }
    return false;
}

/// Before the game's own sort.
bool wsmod_sky_drawing_install() {
    const WSModRenderSortHandler handler = {.sort = before_sort};
    return wsmod_render_sort_handle(&handler);
}
