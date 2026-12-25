// sky_things.c - see sky_things.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_things.h"

#include "sun_disc.h"

#include "../../platform/game/sky_models.h"
#include "../../platform/memory.h"

#include <math.h>
#include <string.h>

/// Where a model keeps its axes in the world: three rows of four floats.
static constexpr uint64_t MODEL_AXES = 0x50;

static constexpr size_t MOST_KNOWN = 128;
static WSModSkyThing g_known[MOST_KNOWN];
static size_t g_known_count;
static size_t g_next_again; ///< The one to look at again next.

/// How far apart from the first of its kind a sun or planet stands, by its name: Nexus has one sky, and what is in it
/// is at one place whatever zone it is seen from.
///
/// @param name  Its file's name, in lower case.
/// @param kind  What it is.
/// @return A sun's hours behind the first, or a planet's degrees ahead of it; 0 for the rest.
static float place_of(const char* name, const WSModSkyKind kind) {
    static const struct {
        const char* name;
        float ahead;
    } PLANETS[] = {
            {"northernwilds_planet_001", 0.0f}, // the red one
            {"planetsmall", -30.0f}, {"northernwilds_planet_000", -60.0f}, {"planet_together", 30.0f},
            {"whitevale_planet_small", 60.0f}, {"planet_orange", -45.0f},
        };
    if (kind == WSMOD_SKY_THING_SUN) {
        return strstr(name, "tiny") || strstr(name, "small") ? 1.0f : 2.0f;
    }
    for (size_t i = 0; kind == WSMOD_SKY_THING_PLANET && i < sizeof PLANETS / sizeof PLANETS[0]; i++) {
        if (strstr(name, PLANETS[i].name)) {
            return PLANETS[i].ahead;
        }
    }
    return 0.0f;
}

/// What a model is, by its file's name.
///
/// @param model  The model.
/// @param kind   Receives it.
/// @param apart  Receives where it stands (place_of).
/// @return False if it cannot be told yet.
static bool kind_of(const uint64_t model, WSModSkyKind* kind, float* apart) {
    char name[WSMOD_MODEL_NAME_SIZE];
    if (model == 0 || !wsmod_model_name(model, name)) {
        return false;
    }
    *kind = WSMOD_SKY_THING_OTHER;
    if (wsmod_sky_name_is_sun(name)) {
        *kind = WSMOD_SKY_THING_SUN;
    }
    else if (strstr(name, "glare")) {
        *kind = WSMOD_SKY_THING_GLARE;
    }
    else if (strstr(name, "moon")) {
        *kind = WSMOD_SKY_THING_MOON;
    }
    else if (strstr(name, "algoroc_ring_001")) {
        *kind = WSMOD_SKY_THING_INNER_RING;
    }
    else if (strstr(name, "algoroc_nebula")) {
        *kind = strstr(name, "nebula_001") ? WSMOD_SKY_THING_NEBULA : WSMOD_SKY_THING_GREEN_NEBULA;
    }
    else if (strstr(name, "nebula")) {
        *kind = WSMOD_SKY_THING_FAR;
    }
    else if (strstr(name, "starbase") || strstr(name, "starfield") ||
        strstr(name, "plasmafield")) {
        *kind = WSMOD_SKY_THING_STARS;
    }
    else if (strstr(name, "algoroc_ring_003")) {
        *kind = WSMOD_SKY_THING_RING_AROUND;
    }
    else if (strstr(name, "algoroc_ring_")) {
        *kind = WSMOD_SKY_THING_RING;
    }
    else if (strstr(name, "planet") && !strstr(name, "halonring") && !strstr(name, "astrovoid")) {
        *kind = WSMOD_SKY_THING_PLANET; // (seen from those two, the planet is Nexus)
    }
    *apart = place_of(name, *kind);
    return true;
}

/// Stops the picture on a ring from sliding along it, which the game's two layers do in opposite directions, at speeds
/// of their own. The model's data has a list of such movements, each with its keys: one that has two is given the first
/// one's value for both. Lasts until the game loads the model again.
///
/// @param model  The ring.
static void still_picture(const uint64_t model) {
    static constexpr uint64_t MODEL_DATA = 0x40;
    static constexpr uint64_t DATA_MOVEMENTS = 0x1e0; // how many, then where
    static constexpr uint64_t MOVEMENT_KEYS = 0x58; // how many, then where their times are, and their values
    uint64_t data = 0;
    uint64_t movements[2] = {};
    uint64_t keys[3] = {};
    float values[2][2];
    if (!wsmod_memory_read(model + MODEL_DATA, &data, sizeof data) ||
        !wsmod_memory_read(data + DATA_MOVEMENTS, movements, sizeof movements) || movements[0] != 1 ||
        !wsmod_memory_read(movements[1] + MOVEMENT_KEYS, keys, sizeof keys) || keys[0] != 2 ||
        !wsmod_memory_read(keys[2], values, sizeof values) || values[0][0] != 0.0f || values[0][1] != 0.0f ||
        values[1][0] != 0.0f || fabsf(values[1][1]) != 1.0f) {
        return; // done, or not what is known
    }
    memset((uint8_t*)(uintptr_t)keys[2] + sizeof values[0], 0, sizeof values[1]);
}

/// By turns.
void wsmod_sky_things_check() {
    if (g_known_count == 0) {
        return;
    }
    g_next_again = (g_next_again + 1) % g_known_count;
    WSModSkyKind kind;
    float apart;
    if (!kind_of(g_known[g_next_again].model, &kind, &apart) || kind != g_known[g_next_again].kind ||
        apart != g_known[g_next_again].apart) {
        g_known_count--;
        g_known[g_next_again] = g_known[g_known_count];
    }
    else if (kind == WSMOD_SKY_THING_RING || kind == WSMOD_SKY_THING_RING_AROUND) {
        still_picture(g_known[g_next_again].model);
    }
}

/// Among those known.
const WSModSkyThing* wsmod_sky_thing_seen(const uint64_t model) {
    for (size_t i = 0; i < g_known_count; i++) {
        if (g_known[i].model == model) {
            return &g_known[i];
        }
    }
    return nullptr;
}

/// Keeps what it finds. With no more room all are forgotten: those still there are soon known again.
const WSModSkyThing* wsmod_sky_thing(const uint64_t model) {
    const WSModSkyThing* seen = wsmod_sky_thing_seen(model);
    if (seen) {
        return seen;
    }
    WSModSkyThing found = {.model = model};
    if (!kind_of(model, &found.kind, &found.apart)) {
        return nullptr;
    }
    if (g_known_count == MOST_KNOWN) {
        g_known_count = 0;
        g_next_again = 0;
    }
    WSModSkyThing* kept = &g_known[g_known_count];
    g_known_count++;
    *kept = found;
    return kept;
}

/// The way to the disc in the world, turned back by the model's axes: a sun's disc moves about on its model.
void wsmod_sky_things_measure(const uint8_t* scene) {
    for (size_t i = 0; i < g_known_count; i++) {
        WSModSkyThing* sun = &g_known[i];
        float axes[3][4];
        float to_disc[3];
        if (sun->kind != WSMOD_SKY_THING_SUN || !wsmod_sun_disc(scene, sun->model, to_disc) ||
            !wsmod_memory_read(sun->model + MODEL_AXES, axes, sizeof axes)) {
            continue;
        }
        float own[3];
        for (int axis = 0; axis < 3; axis++) {
            own[axis] = to_disc[0] * axes[axis][0] + to_disc[1] * axes[axis][1] + to_disc[2] * axes[axis][2];
        }
        const float squared = own[0] * own[0] + own[1] * own[1] + own[2] * own[2];
        if (squared > 0.98f && squared < 1.02f) { // its axes are unit vectors: it has been placed
            memcpy(sun->own, own, sizeof own);
            sun->measured = true;
        }
    }
}
