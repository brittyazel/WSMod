// sky_suns.c - telling a sky's models apart by name, and changing the suns' colour (see sky_suns.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_suns.h"

#include <string.h>

/// Where a sky keeps its models (a pointer to an array) and how many there are.
static constexpr size_t SKY_MODELS = 0x118;
static constexpr size_t SKY_MODEL_COUNT = 0x120;
/// More than this are not believed (the game's skies have up to about 40).
static constexpr uint64_t MOST_MODELS = 256;
/// One of them: the model (nullptr until it is loaded), its height and way round (degrees), and its colour (four
/// floats).
static constexpr size_t MODEL_BYTES = 0x20;
static constexpr size_t MODEL_COLOUR = 0x10;
/// Where a model keeps what it was loaded from, and that its file's name (a pointer).
static constexpr size_t MODEL_RESOURCE = 0x38;
static constexpr size_t RESOURCE_NAME = 0x18;
static constexpr size_t LONGEST_NAME = 260;
/// How much of a name is read at once, in bytes.
static constexpr size_t PIECE = 64;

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

/// Reads a pointer field.
///
/// @param at  Where it is.
/// @return The pointer.
static uint8_t* read_pointer(const uint8_t* at) {
    uint8_t* pointer;
    memcpy(&pointer, at, sizeof pointer);
    return pointer;
}

/// Whether a name holds a word, in any case.
///
/// @param name  The name. May be nullptr.
/// @param word  The word, in lower case.
/// @return True if it does.
static bool holds(const uint16_t* name, const char* word) {
    const size_t length = strlen(word);
    for (size_t start = 0; name && start < LONGEST_NAME && name[start] != 0; start++) {
        size_t same = 0;
        while (same < length) {
            const uint16_t letter = name[start + same];
            const uint16_t lower = letter >= 'A' && letter <= 'Z' ? (uint16_t)(letter - 'A' + 'a') : letter;
            if (lower != (uint16_t)word[same]) {
                break;
            }
            same++;
        }
        if (same == length) {
            return true;
        }
    }
    return false;
}

/// By the words in it.
bool wsmod_sky_is_sun(const uint16_t* name) {
    return holds(name, "sky_celestial_") && holds(name, "sun");
}

/// By the zone's name among the skies' own models.
bool wsmod_sky_is_painting(const uint16_t* name) {
    return holds(name, "sky_celestion_canopy");
}

/// Reads the name of the file a model was loaded from.
///
/// @param model  The model.
/// @param read   Reads memory.
/// @param name   Receives it, ended.
/// @return False if it cannot be read (it may not be there yet).
static bool read_name(const uint64_t model, WSModSkyRead* read, uint16_t name[LONGEST_NAME]) {
    uint64_t resource;
    uint64_t text;
    if (!read(model + MODEL_RESOURCE, &resource, sizeof resource) ||
        !read(resource + RESOURCE_NAME, &text, sizeof text)) {
        return false;
    }
    if (text % sizeof name[0] != 0) {
        return false;
    }
    size_t at = 0;
    while (at < LONGEST_NAME) {
        // up to where PIECE divides the address: such a piece is all on one page, so it is there if its start is
        const uint64_t from = text + at * sizeof name[0];
        const size_t to_edge = (PIECE - (size_t)(from % PIECE)) / sizeof name[0];
        const size_t letters = to_edge < LONGEST_NAME - at ? to_edge : LONGEST_NAME - at;
        if (!read(from, &name[at], letters * sizeof name[0])) {
            return false;
        }
        for (size_t i = 0; i < letters; i++) {
            if (name[at + i] == 0) {
                return true;
            }
        }
        at += letters;
    }
    return false;
}

/// What a model is.
///
/// @param model  The model.
/// @param read   Reads memory.
/// @return It; neither if its name cannot be read (it is asked again next time).
static Known look_at(const uint64_t model, WSModSkyRead* read) {
    for (size_t i = 0; i < g_known_count; i++) {
        if (g_known[i].model == model) {
            return g_known[i];
        }
    }
    Known known = {.model = model};
    uint16_t name[LONGEST_NAME];
    if (read_name(model, read, name)) {
        known.sun = wsmod_sky_is_sun(name);
        known.painting = wsmod_sky_is_painting(name);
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
    memcpy(colour, place + MODEL_COLOUR, sizeof colour);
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
    memcpy(place + MODEL_COLOUR, colour, sizeof colour);
    g_given[at].model = place;
    memcpy(g_given[at].given, colour, sizeof colour);
}

/// Looks at each model that is loaded.
WSModSkyFound wsmod_sky_suns_brighten(uint8_t* sky, const float times, WSModSkyRead* read) {
    WSModSkyFound found = {};
    g_skies++;
    if (g_skies >= FORGOTTEN_AFTER) {
        g_skies = 0;
        g_known_count = 0;
    }
    uint8_t* models = read_pointer(sky + SKY_MODELS);
    uint64_t count;
    memcpy(&count, sky + SKY_MODEL_COUNT, sizeof count);
    if (!models || count > MOST_MODELS) {
        return found;
    }
    for (uint64_t i = 0; i < count; i++) {
        uint8_t* place = models + i * MODEL_BYTES;
        uint64_t model;
        memcpy(&model, place, sizeof model);
        if (model == 0) {
            continue;
        }
        const Known known = look_at(model, read);
        if (known.sun) {
            brighten(place, times);
            found.suns++;
        }
        found.painted = found.painted || known.painting;
    }
    return found;
}
