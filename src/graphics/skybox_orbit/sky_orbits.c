// sky_orbits.c - see sky_orbits.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_orbits.h"

#include "galaxy.h"
#include "orbit.h"
#include "ring_shape.h"
#include "sky_day.h"
#include "sky_order.h"
#include "sun_disc.h"

#include "../../platform/game/image.h"
#include "../../platform/game/render_sort.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// a sky: its file, its manager, its models (an array), and the angles its light on things comes from
static constexpr size_t SKY_FILE = 0x8;
static constexpr size_t SKY_MANAGER = 0x18;
static constexpr size_t SKY_MODELS = 0x118;
static constexpr size_t SKY_MODEL_COUNT = 0x120;
static constexpr size_t SKY_LIGHT_ANGLES = 0x9d0;
static constexpr size_t SKY_LIGHT_COLOR = 0x9b0; // its red, green and blue
// the manager's time, in seconds since midnight, by which a sky is worked out
static constexpr size_t MANAGER_SECONDS = 0x520;
// the file: whether it has a sun (bit 0), then which model it is
static constexpr size_t FILE_FLAGS = 0x8;
static constexpr size_t FILE_SUN = 0xc;
static constexpr size_t PLACE_BYTES = 0x20;
static constexpr size_t PLACE_ANGLES = 0x8;
static constexpr size_t PLACE_ALPHA = 0x1c;
static constexpr uint64_t MOST_MODELS = 256;
// a model: its axes in the world (three rows of four floats), and what it was loaded from, with its name
static constexpr uint64_t MODEL_AXES = 0x50;
static constexpr uint64_t MODEL_RESOURCE = 0x38;
static constexpr uint64_t RESOURCE_NAME = 0x18;
static constexpr size_t LONGEST_NAME = 128;

/// What a model is.
typedef enum {
    KIND_OTHER,
    KIND_SUN,
    KIND_GLARE,
    KIND_MOON,
    KIND_RING,
    KIND_RING_AROUND, ///< The ring's other layer.
    KIND_INNER_RING,
    KIND_PLANET,
    KIND_STARS,
    KIND_FAR, ///< Nebulas that stay where the game has them.
    KIND_NEBULA, ///< Algoroc's colourful one.
    KIND_GREEN_NEBULA,
} Kind;

/// The models seen, by their addresses, so that a name is not read every frame. One of them is looked at again for each
/// sky, as another may have come to be at an address.
typedef struct {
    uint64_t model;
    Kind kind;
    float apart; ///< A sun's hours or a planet's degrees from the first of them (place_of).
    bool measured; ///< `own` is known.
    float own[3]; ///< Where a sun's disc is in the model's own axes.
} Known;
static constexpr size_t MOST_KNOWN = 128;
static Known g_known[MOST_KNOWN];
static size_t g_known_count;
static size_t g_next_again; ///< The one to look at again next.

// all on the thread that renders
static bool g_on;
static float g_hour;
static float g_inner_hour; ///< Where on its circle the inner ring is: it does not start anew each day.
static bool g_turned_light; ///< The light on things is to come from g_light_angles.
static float g_light_angles[2];
static WSModOrbit g_light_of; ///< Which of the two that is.
static uint32_t g_games_seconds; // the manager's time, put back after
static bool g_changed_seconds;
static constexpr unsigned SHOWN_FOR = 60; ///< Frames.
static unsigned g_shown; ///< For how many frames more the sky counts as one with a sun.

/// Reads a model's name in lower case, letter by letter: it may end where the memory does.
///
/// @param model  The model.
/// @param name   Receives it, ended.
/// @return False if it cannot be read (it may not be loaded yet).
static bool read_name(const uint64_t model, char name[LONGEST_NAME]) {
    uint64_t resource = 0;
    uint64_t text = 0;
    if (!wsmod_memory_read(model + MODEL_RESOURCE, &resource, sizeof resource) ||
        !wsmod_memory_read(resource + RESOURCE_NAME, &text, sizeof text)) {
        return false;
    }
    for (size_t i = 0; i < LONGEST_NAME; i++) {
        uint16_t letter;
        if (!wsmod_memory_read(text + i * sizeof letter, &letter, sizeof letter)) {
            return false;
        }
        name[i] = (char)(letter >= 'A' && letter <= 'Z' ? letter - 'A' + 'a' : letter < 128 ? letter : '?');
        if (letter == 0) {
            return true;
        }
    }
    return false;
}

/// How far apart from the first of its kind a sun or planet stands, by its name: Nexus has one sky, and what is in it
/// is at one place whatever zone it is seen from.
///
/// @param name  Its file's name, in lower case.
/// @param kind  What it is.
/// @return A sun's hours behind the first, or a planet's degrees ahead of it; 0 for the rest.
static float place_of(const char* name, const Kind kind) {
    static const struct {
        const char* name;
        float ahead;
    } PLANETS[] = {
            {"northernwilds_planet_001", 0.0f}, // the red one
            {"planetsmall", -30.0f}, {"northernwilds_planet_000", -60.0f}, {"planet_together", 30.0f},
            {"whitevale_planet_small", 60.0f}, {"planet_orange", -45.0f},
        };
    if (kind == KIND_SUN) {
        return strstr(name, "tiny") || strstr(name, "small") ? 1.0f : 2.0f;
    }
    for (size_t i = 0; kind == KIND_PLANET && i < sizeof PLANETS / sizeof PLANETS[0]; i++) {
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
static bool kind_of(const uint64_t model, Kind* kind, float* apart) {
    char name[LONGEST_NAME];
    if (model == 0 || !read_name(model, name)) {
        return false;
    }
    *kind = KIND_OTHER;
    if (strstr(name, "glare")) {
        *kind = KIND_GLARE;
    }
    else if (strstr(name, "moon")) {
        *kind = KIND_MOON;
    }
    else if (strstr(name, "celestial_") && strstr(name, "sun")) {
        *kind = KIND_SUN;
    }
    else if (strstr(name, "algoroc_ring_001")) {
        *kind = KIND_INNER_RING;
    }
    else if (strstr(name, "algoroc_nebula")) {
        *kind = strstr(name, "nebula_001") ? KIND_NEBULA : KIND_GREEN_NEBULA;
    }
    else if (strstr(name, "nebula")) {
        *kind = KIND_FAR;
    }
    else if (strstr(name, "starbase") || strstr(name, "starfield") ||
        strstr(name, "plasmafield")) {
        *kind = KIND_STARS;
    }
    else if (strstr(name, "algoroc_ring_003")) {
        *kind = KIND_RING_AROUND;
    }
    else if (strstr(name, "algoroc_ring_")) {
        *kind = KIND_RING;
    }
    else if (strstr(name, "planet") && !strstr(name, "halonring") && !strstr(name, "astrovoid")) {
        *kind = KIND_PLANET; // (seen from those two, the planet is Nexus)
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

/// Looks at one of the known models again, and forgets it if it is another now.
static void look_again() {
    if (g_known_count == 0) {
        return;
    }
    g_next_again = (g_next_again + 1) % g_known_count;
    Kind kind;
    float apart;
    if (!kind_of(g_known[g_next_again].model, &kind, &apart) || kind != g_known[g_next_again].kind ||
        apart != g_known[g_next_again].apart) {
        g_known_count--;
        g_known[g_next_again] = g_known[g_known_count];
    }
    else if (kind == KIND_RING || kind == KIND_RING_AROUND) {
        still_picture(g_known[g_next_again].model);
    }
}

/// The rings of Nexus itself, as they are seen from the ground: each is a whole band round whoever looks, but painted
/// on one half only, the one with its ahead in the middle. The game drew the moon as one thing in the first, there, and
/// turned the band with it. The first is two models of one shape: one of them is turned half round, so that together
/// they are a whole ring. This is what they stand at right angles to, in the models' own axes.
static const float RING_AXIS[3] = {-0.7984f, 0.6018f, 0.0209f};
/// How much of its width the ring with the moon keeps: whole, it was streaks all over the sky.
static constexpr float RING_WIDTH = 0.4f;
/// How fast the inner ring (ring_shape.h) goes round, against the moon: it is nearer to Nexus, so it is the faster.
static constexpr float INNER_RING_SPEED = 1.3f;
/// How solid it is at night: the game's 0.15 was hardly there.
static constexpr float INNER_RING_SOLID = 0.45f;

/// What is known of a model, looked at the first time.
///
/// @param model  The model.
/// @return It; nullptr if it cannot be told yet.
static Known* look_at(const uint64_t model) {
    for (size_t i = 0; i < g_known_count; i++) {
        if (g_known[i].model == model) {
            return &g_known[i];
        }
    }
    Known known = {.model = model};
    if (g_known_count == MOST_KNOWN || !kind_of(model, &known.kind, &known.apart)) {
        return nullptr;
    }
    g_known[g_known_count] = known;
    return &g_known[g_known_count++];
}

/// The array of a sky's models.
///
/// @param sky    The sky.
/// @param count  Receives how many.
/// @return It, or nullptr.
static uint8_t* models_of(const uint8_t* sky, uint64_t* count) {
    uint8_t* models;
    memcpy(&models, sky + SKY_MODELS, sizeof models);
    memcpy(count, sky + SKY_MODEL_COUNT, sizeof *count);
    return *count <= MOST_MODELS ? models : nullptr;
}

/// The model at a place in the array.
///
/// @param place  The place.
/// @return Its address, or 0.
static uint64_t model_at(const uint8_t* place) {
    uint64_t model;
    memcpy(&model, place, sizeof model);
    return model;
}

/// Whether a sky has a sun.
///
/// @param sky  The sky.
/// @return True if so.
static bool has_sun(const uint8_t* sky) {
    uint64_t count;
    const uint8_t* models = models_of(sky, &count);
    for (uint64_t i = 0; models && i < count; i++) {
        const Known* known = look_at(model_at(models + i * PLACE_BYTES));
        if (known && known->kind == KIND_SUN) {
            return true;
        }
    }
    return false;
}

/// The manager's time.
///
/// @param sky  The sky.
/// @return Where it is.
static uint8_t* seconds_of(const uint8_t* sky) {
    uint8_t* manager;
    memcpy(&manager, sky + SKY_MANAGER, sizeof manager);
    return manager + MANAGER_SECONDS;
}

/// FUN_1402f5fc0: gives a model its matrix. The game makes a sky's from the two angles just before it draws them.
///
/// @param model   The model.
/// @param matrix  Four rows of four.
typedef void SetMatrix(uint8_t* model, const float* matrix);
static constexpr uint32_t SET_MATRIX_RVA = 0x2f5fc0;
#define SET_MATRIX_START "48 89 5C 24 08 48 89 74 24 10 57 48 83 EC 20 48 8B F1 41 B8 40 00 00 00 48 83 C1 50 48 8B FA"
static SetMatrix set_matrix_detour;
static SetMatrix* g_real_set_matrix;

/// The rings, the nebulas and the stars: two angles cannot say how far round something is. Each is dropped soon after
/// its sky is gone.
static constexpr size_t MOST_TURNED = 16;
static struct {
    uint64_t model; ///< 0: none.
    unsigned frames; ///< For how many more it counts.
    alignas(16) float matrix[16];
} g_turned[MOST_TURNED];
static bool g_any_turned;

/// Replacement for FUN_1402f5fc0 (see SetMatrix): one of these gets ours.
///
/// @param model   The model.
/// @param matrix  Its matrix, but for those.
static void set_matrix_detour(uint8_t* model, const float* matrix) {
    for (size_t i = 0; g_any_turned && i < MOST_TURNED; i++) {
        if (g_turned[i].model == (uint64_t)(uintptr_t)model) {
            g_real_set_matrix(model, g_turned[i].matrix);
            return;
        }
    }
    g_real_set_matrix(model, matrix);
}

/// Gives a model a matrix of ours for the next frames.
///
/// @param model  The model.
/// @return Where to write it; nullptr if there are too many.
static float* own_matrix(const uint64_t model) {
    size_t at = 0;
    while (at < MOST_TURNED && g_turned[at].model != model) {
        at++;
    }
    for (size_t i = 0; at == MOST_TURNED && i < MOST_TURNED; i++) {
        at = g_turned[i].model == 0 ? i : at;
    }
    if (at == MOST_TURNED) {
        return nullptr;
    }
    g_turned[at].frames = 3;
    g_turned[at].model = model;
    g_any_turned = true;
    return g_turned[at].matrix;
}

/// What is far off goes round on the sun's circle, as Nexus turns, but the farther the slower: how fast, against the
/// sun. The nebulas are among the stars, and go with them.
static constexpr float STARS_SPEED = 0.25f;
static constexpr float PLANET_SPEED = 0.9f;
/// Where each is at midnight, in degrees past its highest. The planet is up all night, and passes the nebulas. Those
/// are where the moon never comes near: it is painted half clear, and they would show through it.
static constexpr float PLANET_AT = -10.0f;
static constexpr float NEBULA_AT = 40.0f;
static constexpr float GREEN_NEBULA_AT = 5.0f;
/// How large the nebulas are: whole, their pictures of 512 pixels were spread over 68 degrees each, and they are to be
/// as far off as the stars.
static constexpr float NEBULA_SIZE = 0.42f;
/// And how much of the game's solidness they keep, about 0.6 of 1 at night: fainter, they are larger without their
/// pixels showing.
static constexpr float NEBULA_SOLID = 0.6f;

/// How far something has gone round since midnight.
///
/// @param speed  How fast, against the sun.
/// @return In degrees; below 0 before midnight.
static float turned(const float speed) {
    return wsmod_orbit_from_midnight(g_hour) * 15.0f * speed;
}

/// Lays a ring along a circle.
///
/// @param model  The ring.
/// @param orbit  The circle.
/// @param hour   Where on it its ahead is.
/// @param axis   What it stands at right angles to, in its own axes.
/// @param width  How much of its width it keeps.
static void turn_ring(const uint64_t model, const WSModOrbit orbit, const float hour, const float axis[3],
                      const float width) {
    float* matrix = own_matrix(model);
    if (matrix) {
        wsmod_orbit_band(orbit, hour, axis, width, matrix);
    }
}

/// Before the game works a sky out: gives it the hour of its day.
///
/// @param sky  The sky.
static void before_sky(uint8_t* sky) {
    g_changed_seconds = false;
    if (!g_on) {
        return;
    }
    look_again();
    const uint8_t* file;
    memcpy(&file, sky + SKY_FILE, sizeof file);
    if (!has_sun(sky) || !wsmod_sky_has_day(file)) {
        return;
    }
    uint8_t* at = seconds_of(sky);
    memcpy(&g_games_seconds, at, sizeof g_games_seconds);
    const uint32_t seconds = (uint32_t)(wsmod_orbit_sky_hour((float)g_games_seconds / 3600.0f) * 3600.0f);
    memcpy(at, &seconds, sizeof seconds);
    g_changed_seconds = true;
}

/// How much of the night there is for what is made more solid in it. By day all stays as faint as the game has it, in a
/// bright sky.
///
/// @param hour  0 to 24.
/// @return 0 by day to 1 by night.
static float night_at(const float hour) {
    if (hour >= 6.0f && hour < 18.0f) {
        return fmaxf(1.0f - (hour - 6.0f) / 2.0f, 0.0f);
    }
    return hour >= 18.0f ? fminf((hour - 18.0f) / 2.0f, 1.0f) : 1.0f;
}

/// How much of the nebulas there is. The game brings them in while the sky is still light, and against that the dark
/// haze round them showed its edges: they come as the last of the light goes, and are gone before it is back.
///
/// @param hour  0 to 24.
/// @return 0 to 1.
static float nebula_share(const float hour) {
    static constexpr float COMES = -5.75f; // hours from midnight
    static constexpr float GOES = 3.75f;
    static constexpr float TAKES = 2.0f;
    const float from_midnight = wsmod_orbit_from_midnight(hour);
    const float in = fmaxf(fminf((from_midnight - COMES) / TAKES, 1.0f), 0.0f);
    const float out = fmaxf(fminf((from_midnight - GOES) / TAKES, 1.0f), 0.0f);
    const float share = in * (1.0f - out);
    return share * share * (3.0f - 2.0f * share);
}

/// Makes a thing more solid at night. The game's planet was so faint that the stars and nebulas behind it showed
/// through.
///
/// @param place  Its place in the array.
/// @param solid  How solid it is in the night, 0 to 1; never less than the game's.
static void make_solid(uint8_t* place, const float solid) {
    float alpha;
    memcpy(&alpha, place + PLACE_ALPHA, sizeof alpha);
    alpha += fmaxf(solid - alpha, 0.0f) * night_at(g_hour);
    memcpy(place + PLACE_ALPHA, &alpha, sizeof alpha);
}

/// Has the light on things come from where shadows are cast from. The sun's is made weaker where it stands higher than
/// the game had it; the moon's is fine as it is.
///
/// @param sky  The sky, with the game's light for its hour.
static void turn_light(uint8_t* sky) {
    if (g_light_of == WSMOD_ORBIT_SUN) {
        float games[2];
        float from[3];
        float to[3];
        float color[3];
        memcpy(games, sky + SKY_LIGHT_ANGLES, sizeof games);
        memcpy(color, sky + SKY_LIGHT_COLOR, sizeof color);
        wsmod_orbit_direction(games, from);
        wsmod_orbit_direction(g_light_angles, to);
        const float strength = wsmod_orbit_sun_strength(from[1], to[1]);
        for (int k = 0; k < 3; k++) {
            color[k] *= strength;
        }
        memcpy(sky + SKY_LIGHT_COLOR, color, sizeof color);
    }
    memcpy(sky + SKY_LIGHT_ANGLES, g_light_angles, sizeof g_light_angles);
}

/// The sun that goes first in a sky whose file marks none: a big one if there is one.
///
/// @param models  The sky's models.
/// @param count   How many.
/// @return Its place among them, or count.
static uint32_t first_sun(const uint8_t* models, const uint64_t count) {
    uint32_t first = (uint32_t)count;
    for (uint32_t i = 0; models && i < count; i++) {
        const Known* known = look_at(model_at(models + i * PLACE_BYTES));
        if (known && known->kind == KIND_SUN && known->apart > 1.0f) {
            return i;
        }
        if (known && known->kind == KIND_SUN && first == count) {
            first = i;
        }
    }
    return first;
}

/// Once it has: puts the suns, moons and planets on their circles, the ring round with the moon, and the inner ring
/// where it stays.
///
/// @param sky  The sky.
static void after_sky(uint8_t* sky) {
    if (!g_changed_seconds) {
        return;
    }
    memcpy(seconds_of(sky), &g_games_seconds, sizeof g_games_seconds);
    uint64_t count;
    uint8_t* models = models_of(sky, &count);
    const uint8_t* file;
    uint32_t flags;
    uint32_t main_sun;
    memcpy(&file, sky + SKY_FILE, sizeof file);
    memcpy(&flags, file + FILE_FLAGS, sizeof flags);
    memcpy(&main_sun, file + FILE_SUN, sizeof main_sun);
    unsigned moons = 0;
    if ((flags & 1) == 0) {
        main_sun = first_sun(models, count);
    }
    bool taken[8] = {true}; // the places of the suns, by their hours behind the first
    for (uint64_t i = 0; models && i < count; i++) {
        uint8_t* place = models + i * PLACE_BYTES;
        const Known* known = look_at(model_at(place));
        if (!known) {
            continue;
        }
        float angles[2];
        float to[3];
        memcpy(angles, place + PLACE_ANGLES, sizeof angles);
        if (known->kind == KIND_SUN) {
            size_t behind = i == main_sun ? 0 : (size_t)known->apart;
            while (i != main_sun && behind + 1 < sizeof taken && taken[behind]) {
                behind++; // two of one kind
            }
            taken[behind] = true;
            wsmod_orbit_stand(WSMOD_ORBIT_SUN, g_hour, (float)behind, to);
            if (known->measured) {
                wsmod_orbit_model_angles(known->own, to, angles);
            }
            else {
                wsmod_orbit_angles(to, angles);
            }
        }
        else if (known->kind == KIND_GLARE) {
            wsmod_orbit_stand(WSMOD_ORBIT_SUN, g_hour, 0.0f, to);
            wsmod_orbit_angles(to, angles);
        }
        else if (known->kind == KIND_MOON) {
            wsmod_orbit_stand(WSMOD_ORBIT_MOON, g_hour, (float)moons, to);
            wsmod_orbit_angles(to, angles);
            moons++;
        }
        else if (known->kind == KIND_RING || known->kind == KIND_RING_AROUND) {
            const float ahead = known->kind == KIND_RING ? 0.0f : 12.0f; // half round
            turn_ring(known->model, WSMOD_ORBIT_MOON, g_hour + ahead, RING_AXIS, RING_WIDTH);
            continue; // its angles do not count: the matrix goes in their place
        }
        else if (known->kind == KIND_PLANET) {
            wsmod_orbit_on_suns_circle(PLANET_AT + turned(PLANET_SPEED) + known->apart, to);
            wsmod_orbit_angles(to, angles);
            make_solid(place, 1.0f);
        }
        else if (known->kind == KIND_INNER_RING) {
            turn_ring(known->model, WSMOD_ORBIT_INNER_RING, g_inner_hour, WSMOD_INNER_RING_AXIS,
                      1.0f);
            make_solid(place, INNER_RING_SOLID);
            continue;
        }
        else if (known->kind == KIND_NEBULA || known->kind == KIND_GREEN_NEBULA) {
            const float at_midnight = known->kind == KIND_NEBULA ? NEBULA_AT : GREEN_NEBULA_AT;
            float* matrix = own_matrix(known->model);
            if (matrix) {
                wsmod_orbit_far(at_midnight + turned(STARS_SPEED), NEBULA_SIZE, matrix);
            }
            float alpha;
            memcpy(&alpha, place + PLACE_ALPHA, sizeof alpha);
            alpha *= NEBULA_SOLID * nebula_share(g_hour);
            memcpy(place + PLACE_ALPHA, &alpha, sizeof alpha);
            continue;
        }
        else if (known->kind == KIND_STARS) {
            float* matrix = own_matrix(known->model);
            if (matrix) {
                wsmod_orbit_dome(angles, turned(STARS_SPEED), matrix);
            }
            continue;
        }
        else {
            continue;
        }
        memcpy(place + PLACE_ANGLES, angles, sizeof angles);
    }
    if (g_turned_light) {
        turn_light(sky);
    }
    if (wsmod_sky_shows(sky)) {
        g_shown = SHOWN_FOR;
    }
}

/// How near a kind of model is.
///
/// @param kind  The kind.
/// @param rank  Receives it.
/// @return False for one that stays where the game draws it.
static bool rank_of(const Kind kind, WSModSkyRank* rank) {
    switch (kind) {
    case KIND_STARS:
    case KIND_FAR:
    case KIND_NEBULA:
    case KIND_GREEN_NEBULA:
        *rank = WSMOD_SKY_STARS;
        return true;
    case KIND_PLANET:
        *rank = WSMOD_SKY_PLANET;
        return true;
    case KIND_INNER_RING:
        *rank = WSMOD_SKY_INNER_RING;
        return true;
    case KIND_RING:
    case KIND_RING_AROUND:
        *rank = WSMOD_SKY_RING;
        return true;
    case KIND_MOON:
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
    if (!g_on || g_shown == 0 || number != SKY_PASS || count > MOST_ITEMS) {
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
        for (size_t i = 0; i < g_known_count; i++) {
            if (g_known[i].model == model && rank_of(g_known[i].kind, &drawn[found].rank)) {
                memcpy(&drawn[found].layer, item + ITEM_LAYER, sizeof drawn[found].layer);
                memcpy(&drawn[found].distance, item + ITEM_DISTANCE, sizeof drawn[found].distance);
                items[found] = item;
                found++;
                break;
            }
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
        wsmod_log("skybox_orbit: %u of the sky's things drawn in order", (unsigned)found);
    }
    return false;
}

/// Once a frame: lets go of the rings whose sky was not worked out lately.
static void drop_turned() {
    g_any_turned = false;
    for (size_t i = 0; i < MOST_TURNED; i++) {
        if (g_turned[i].frames > 0) {
            g_turned[i].frames--;
        }
        if (g_turned[i].frames == 0) {
            g_turned[i].model = 0;
        }
        g_any_turned = g_any_turned || g_turned[i].model != 0;
    }
}

/// Turns the inner ring on.
///
/// @param passed  The hours since the last frame. The clock may have been set: a leap turns nothing.
static void turn_inner_ring(float passed) {
    passed += passed < -12.0f ? 24.0f : 0.0f; // past midnight
    if (passed > 0.0f && passed < 1.0f) {
        g_inner_hour = fmodf(g_inner_hour + passed * INNER_RING_SPEED, 24.0f);
    }
}

/// Hooks in.
bool wsmod_sky_orbits_install() {
    if (!wsmod_game_image_matches_pattern(SET_MATRIX_RVA, SET_MATRIX_START) || !wsmod_sky_set_known()) {
        wsmod_log("skybox_orbit: the code that draws the sky's models is not the build this knows");
        return false;
    }
    if (!wsmod_galaxy_install()) {
        wsmod_log("skybox_orbit: the nebulas' pictures stay as they are");
    }
    if (!wsmod_ring_shape_install()) {
        wsmod_log("skybox_orbit: the inner ring stays as it is, half a ring");
    }
    const WSModRenderSortHandler sort_handler = {.sort = before_sort};
    if (!wsmod_render_sort_handle(&sort_handler)) {
        wsmod_log("skybox_orbit: the sky is drawn in the game's order");
    }
    const WSModSkyWatcher watcher = {.before = before_sky, .after = after_sky};
    return wsmod_hook_install(SET_MATRIX_RVA, (void*)set_matrix_detour, (void**)&g_real_set_matrix) &&
        wsmod_sky_set_watch(&watcher);
}

/// Measures where the suns' discs are on their models too, as this frame drew them: they move by themselves.
void wsmod_sky_orbits_set(const uint8_t* scene, const float hour, const float* to_light) {
    turn_inner_ring(g_on ? hour - g_hour : 0.0f);
    g_on = true;
    g_hour = hour;
    drop_turned();
    g_shown -= g_shown > 0 ? 1 : 0;
    g_turned_light = to_light != nullptr;
    if (to_light) {
        wsmod_orbit_angles(to_light, g_light_angles);
        g_light_of = wsmod_orbit_of_light(to_light, hour);
    }
    for (size_t i = 0; scene && i < g_known_count; i++) {
        Known* known = &g_known[i];
        float axes[3][4];
        float to_disc[3];
        if (known->kind != KIND_SUN || !wsmod_sun_disc(scene, known->model, to_disc) ||
            !wsmod_memory_read(known->model + MODEL_AXES, axes, sizeof axes)) {
            continue;
        }
        float own[3];
        for (int axis = 0; axis < 3; axis++) {
            own[axis] = to_disc[0] * axes[axis][0] + to_disc[1] * axes[axis][1] + to_disc[2] * axes[axis][2];
        }
        const float squared = own[0] * own[0] + own[1] * own[1] + own[2] * own[2];
        if (squared > 0.98f && squared < 1.02f) { // its axes are unit vectors: it has been placed
            memcpy(known->own, own, sizeof own);
            known->measured = true;
        }
    }
}

/// From the next sky on. The matrices are dropped at once: once the sky is gone another model may come to be at the
/// address of one of its own.
void wsmod_sky_orbits_stop() {
    g_on = false;
    g_shown = 0;
    memset(g_turned, 0, sizeof g_turned);
    g_any_turned = false;
}

/// By how long ago one was put there.
bool wsmod_sky_orbits_shown() {
    return g_shown > 0;
}
