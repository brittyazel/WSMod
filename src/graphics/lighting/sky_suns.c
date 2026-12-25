// sky_suns.c - telling a sky's models apart by name, and changing the suns' colour (see sky_suns.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_suns.h"

#include "../../platform/game/sky_models.h"

#include <string.h>

/// What the models last looked at are, by their addresses, so that each name is read only now and then: it is all
/// forgotten after so many skies, as another model may have come to be at an address.
typedef struct {
    uint64_t model;
    bool sun;
    bool painting;
} Known;
static constexpr size_t MOST_KNOWN = 128;
static constexpr unsigned FORGOTTEN_AFTER = 1000;
static Known g_known[MOST_KNOWN];
static size_t g_known_count;
static unsigned g_skies;

/// The colours given last, to know one that the game has not set again since: most stay for a while.
static constexpr size_t REMEMBERED = 16;
static struct {
    const uint8_t* model; ///< Its place in the array.
    float given[3];
} g_given[REMEMBERED];
static size_t g_next_given;

/// What a model is.
///
/// @param model  The model.
/// @return It; neither if its name cannot be read (it is asked again next time).
static Known look_at(const uint64_t model) {
    for (size_t i = 0; i < g_known_count; i++) {
        if (g_known[i].model == model) {
            return g_known[i];
        }
    }
    Known known = {.model = model};
    char name[WSMOD_MODEL_NAME_SIZE];
    if (wsmod_model_name(model, name)) {
        known.sun = wsmod_sky_name_is_sun(name);
        known.painting = strstr(name, "sky_celestion_canopy") != nullptr;
        if (g_known_count < MOST_KNOWN) {
            g_known[g_known_count] = known;
            g_known_count++;
        }
    }
    return known;
}

/// Makes one sun brighter, unless its colour is still the one given last.
///
/// @param place  Its place in the array.
/// @param times  How many times.
static void brighten(uint8_t* place, const float times) {
    float colour[3];
    memcpy(colour, place + WSMOD_SKY_MODEL_COLOR, sizeof colour);
    size_t at = REMEMBERED;
    for (size_t i = 0; i < REMEMBERED; i++) {
        if (g_given[i].model == place) {
            at = i;
        }
    }
    if (at < REMEMBERED && memcmp(g_given[at].given, colour, sizeof colour) == 0) {
        return;
    }
    if (at == REMEMBERED) {
        at = g_next_given;
        g_next_given = (g_next_given + 1) % REMEMBERED;
    }
    for (size_t i = 0; i < 3; i++) {
        colour[i] *= times;
    }
    memcpy(place + WSMOD_SKY_MODEL_COLOR, colour, sizeof colour);
    g_given[at].model = place;
    memcpy(g_given[at].given, colour, sizeof colour);
}

/// Looks at each model that is loaded.
WSModSkyFound wsmod_sky_suns_brighten(uint8_t* sky, const float times) {
    WSModSkyFound found = {};
    g_skies++;
    if (g_skies >= FORGOTTEN_AFTER) {
        g_skies = 0;
        g_known_count = 0;
    }
    uint64_t count;
    uint8_t* models = wsmod_sky_models(sky, &count);
    for (uint64_t i = 0; i < count; i++) {
        uint8_t* place = models + i * WSMOD_SKY_MODEL_BYTES;
        uint64_t model;
        memcpy(&model, place, sizeof model);
        if (model == 0) {
            continue;
        }
        const Known known = look_at(model);
        if (known.sun) {
            brighten(place, times);
            found.suns++;
        }
        found.painted = found.painted || known.painting;
    }
    return found;
}
