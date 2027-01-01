// sky_things.c - see sky_things.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_things.h"

#include "sky_models.h"
#include "../log.h"

#include <string.h>

/// The game's fullest sky has 48 models, and a few skies are there at once.
static constexpr size_t MOST_KNOWN = 256;
/// Every sky there is, is worked out in every frame. Each feature that asks ends a round in a frame.
static constexpr unsigned KEPT_FOR = 8;
static WSModSkyThing g_known[MOST_KNOWN];
static size_t g_known_count;
static unsigned g_round;

/// What the words in a file's name say, in lower case; the first row that fits counts.
static const struct {
    const char* word;
    const char* and_word; ///< nullptr: the first is enough.
    WSModSkyKind kind;
    float apart; ///< WSModSkyThing's.
} NAMES[] = {
        // in every sky the small glare is the sun's. The others are at the moon by night, and Algoroc's at the sun by
        // day
        {"glare", "small", WSMOD_SKY_THING_SUN_GLARE, 0.0f},
        {"glare", nullptr, WSMOD_SKY_THING_GLARE, 0.0f},
        {"lunarflames", nullptr, WSMOD_SKY_THING_MOON_FLAMES, 0.0f},
        {"galeras_glowsmall", nullptr, WSMOD_SKY_THING_PLANET_GLOW, 0.0f},
        {"moon", nullptr, WSMOD_SKY_THING_MOON, 0.0f},
        {"celestial_", "sun_tiny", WSMOD_SKY_THING_SUN, 1.0f},
        {"celestial_", "sun_small", WSMOD_SKY_THING_SUN, 1.0f},
        {"celestial_", "sun", WSMOD_SKY_THING_SUN, 2.0f},
        {"algoroc_ring_001", nullptr, WSMOD_SKY_THING_INNER_RING, 0.0f},
        {"algoroc_ring_003", nullptr, WSMOD_SKY_THING_RING_AROUND, 0.0f},
        {"algoroc_ring_", nullptr, WSMOD_SKY_THING_RING, 0.0f},
        {"algoroc_nebula_001", nullptr, WSMOD_SKY_THING_NEBULA, 0.0f},
        {"algoroc_nebula", nullptr, WSMOD_SKY_THING_GREEN_NEBULA, 0.0f},
        {"starbase", nullptr, WSMOD_SKY_THING_STARS, 0.0f},
        {"starfield", nullptr, WSMOD_SKY_THING_STARS, 0.0f},
        {"plasmafield", nullptr, WSMOD_SKY_THING_STARS, 0.0f},
        // (seen from these two, the planet is Nexus)
        {"halonring", nullptr, WSMOD_SKY_THING_OTHER, 0.0f},
        {"astrovoid", nullptr, WSMOD_SKY_THING_OTHER, 0.0f},
        {"planetsmall", nullptr, WSMOD_SKY_THING_PLANET, -30.0f},
        {"planet_together", nullptr, WSMOD_SKY_THING_PLANET, 30.0f},
        {"whitevale_planet_small", nullptr, WSMOD_SKY_THING_PLANET, 60.0f},
        {"planet", nullptr, WSMOD_SKY_THING_PLANET, 0.0f}, // the red one
        {"celestion_canopy", nullptr, WSMOD_SKY_THING_CANOPY, 0.0f},
    };

static constexpr size_t NAME_ROWS = sizeof NAMES / sizeof NAMES[0];

/// The first row that fits a name.
///
/// @param name  It, in lower case.
/// @return Which; NAME_ROWS if none does.
static size_t row_of(const char* name) {
    size_t i = 0;
    while (i < NAME_ROWS && !(strstr(name, NAMES[i].word) && (!NAMES[i].and_word || strstr(name, NAMES[i].and_word)))) {
        i++;
    }
    return i;
}

/// By the table.
WSModSkyKind wsmod_sky_kind(const char* name) {
    const size_t row = row_of(name);
    return row < NAME_ROWS ? NAMES[row].kind : WSMOD_SKY_THING_OTHER;
}

/// Looks at the name of a model's file.
///
/// @param thing  The model; receives its kind and where it stands.
/// @return False if it cannot be told yet.
static bool look_at(WSModSkyThing* thing) {
    char name[WSMOD_MODEL_NAME_SIZE];
    if (thing->model == 0 || !wsmod_model_name(thing->model, name)) {
        return false;
    }
    const size_t row = row_of(name);
    if (row < NAME_ROWS) {
        thing->kind = NAMES[row].kind;
        thing->apart = NAMES[row].apart;
    }
    return true;
}

/// The last one takes the place of one that goes.
void wsmod_sky_things_age() {
    g_round++;
    size_t at = 0;
    while (at < g_known_count) {
        if (g_round - g_known[at].round > KEPT_FOR) {
            g_known_count--;
            g_known[at] = g_known[g_known_count];
        }
        else {
            at++;
        }
    }
}

/// In no order.
WSModSkyThing* wsmod_sky_thing_at(const size_t at) {
    return at < g_known_count ? &g_known[at] : nullptr;
}

/// Keeps what it finds.
WSModSkyThing* wsmod_sky_thing(const uint64_t model) {
    for (size_t i = 0; i < g_known_count; i++) {
        if (g_known[i].model == model) {
            g_known[i].round = g_round;
            return &g_known[i];
        }
    }
    WSModSkyThing found = {.model = model, .round = g_round};
    if (!look_at(&found)) {
        return nullptr;
    }
    if (g_known_count == MOST_KNOWN) {
        static bool said;
        if (!said) {
            said = true;
            wsmod_log("sky_things: over %u models in the skies at once, the rest stay as the game has them",
                      (unsigned)MOST_KNOWN);
        }
        return nullptr;
    }
    g_known[g_known_count] = found;
    g_known_count++;
    return &g_known[g_known_count - 1];
}
