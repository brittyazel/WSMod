// sky_places.c - see sky_places.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_places.h"

#include "model_matrices.h"
#include "orbit.h"
#include "ring_shape.h"

#include "../../platform/game/day_clock.h"
#include "../../platform/game/sky_models.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/game/sky_things.h"
#include "../../utils/fields.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// a sky's file: whether it has a sun (bit 0), then which model it is
static constexpr size_t FILE_FLAGS = 0x8;
static constexpr size_t FILE_SUN = 0xc;
// and its models: how many, and where they are, in the order of the sky's array; of each the layer comes first (16
// bits)
static constexpr size_t FILE_MODEL_COUNT = 0x2e8;
static constexpr size_t FILE_MODELS = 0x2f0;
static constexpr size_t FILE_MODEL_BYTES = 0x30;
// then how many keys it has over the day, and where they are: each begins with its two angles, and ends with how solid
// it is (FUN_1407d3560)
static constexpr size_t FILE_MODEL_KEY_COUNT = 0x18;
static constexpr size_t FILE_MODEL_KEYS = 0x28;
static constexpr size_t FILE_KEY_BYTES = 0x20;
static constexpr size_t FILE_KEY_ALPHA = 0x1c;
// a model: its layer. What is seen through is drawn from the lowest up, and only in one layer the farthest first. The
// game sets it from the file as it loads the sky (FUN_1407d24d0), and reads it for each frame.
static constexpr size_t MODEL_LAYER = 0x130;

/// How each kind of thing goes. What is far off goes around on the sun's circle, as Nexus turns, but the farther the
/// slower. The nebulas are among the stars, and go with them.
///
/// The nearer the higher the layer: all of a sky's models lie around the viewer, so how far they are says nothing, and
/// the files have them for where the things were. In the game's skies that go around these are above every sun and
/// star, and below all that is nearer than the sky (Whitevale's mist has 400, mountains 700).
static const struct {
    uint32_t layer; ///< 0: the file's.
    float speed; ///< Against the sun's.
    /// By day it goes back to where it is at sunset. What is slower than once a day has to be brought back somewhere,
    /// and the stars are above the ground all day: at noon, at once, they leapt by 90 degrees.
    bool returns;
    /// Where it is at midnight, in degrees past its highest. The planet is up all night, and passes the nebulas. Those
    /// are where the moon never comes near: it is painted half clear, and they would show through it.
    float at;
    /// How solid it is at night at least. The game's planet was so faint that the stars and nebulas behind it showed
    /// through, and its inner ring, 0.15, was hardly there.
    float solid;
} KINDS[WSMOD_SKY_THING_KINDS] = {
        [WSMOD_SKY_THING_STARS] = {.speed = 0.25f, .returns = true},
        [WSMOD_SKY_THING_NEBULA] = {.speed = 0.25f, .returns = true, .at = 40.0f},
        [WSMOD_SKY_THING_GREEN_NEBULA] = {.speed = 0.25f, .returns = true, .at = 5.0f},
        [WSMOD_SKY_THING_PLANET_GLOW] = {.layer = 381, .speed = 0.9f, .at = -10.0f},
        [WSMOD_SKY_THING_PLANET] = {.layer = 382, .speed = 0.9f, .at = -10.0f, .solid = 1.0f},
        [WSMOD_SKY_THING_RING] = {.layer = 383}, // the one that the moon is in
        [WSMOD_SKY_THING_RING_AROUND] = {.layer = 384},
        [WSMOD_SKY_THING_MOON_FLAMES] = {.layer = 385},
        [WSMOD_SKY_THING_MOON] = {.layer = 386},
        [WSMOD_SKY_THING_INNER_RING] = {.layer = 387, .solid = 0.45f},
    };

/// The rings of Nexus itself, as they are seen from the ground: each is a whole band around whoever looks, but painted
/// on one half only, the one with its ahead in the middle. The game drew the moon as one thing in the first, there, and
/// turned the band with it. The first is two models of one shape: one of them is turned half around, so that together
/// they are a whole ring. This is what they stand at right angles to, in the models' own axes.
static const float RING_AXIS[3] = {-0.7984f, 0.6018f, 0.0209f};
/// How much of its width the ring with the moon keeps: whole, it was streaks all over the sky.
static constexpr float RING_WIDTH = 0.4f;
/// How large the nebulas are: whole, their pictures of 512 pixels were spread over 68 degrees each, and they are to be
/// as far off as the stars.
static constexpr float NEBULA_SIZE = 0.42f;
/// And how much of the game's solidness they keep, about 0.6 of 1 at night: fainter, they are larger without their
/// pixels showing.
static constexpr float NEBULA_SOLID = 0.6f;

/// What the model at a place in a sky's array is.
///
/// @param models  The array.
/// @param at      Which place.
/// @return It; nullptr if there is no model yet, or it cannot be told yet.
static WSModSkyThing* thing_at(const uint8_t* models, const uint64_t at) {
    return wsmod_sky_thing((uint64_t)(uintptr_t)wsmod_pointer_at(models + at * WSMOD_SKY_MODEL_BYTES));
}

/// By its models.
bool wsmod_sky_places_has_sun(const uint8_t* sky) {
    uint64_t count;
    const uint8_t* models = wsmod_sky_models(sky, &count);
    for (uint64_t i = 0; i < count; i++) {
        const WSModSkyThing* thing = thing_at(models, i);
        if (thing && thing->kind == WSMOD_SKY_THING_SUN) {
            return true;
        }
    }
    return false;
}

/// How many hours what shows only against a dark sky takes to come, and to go again.
static constexpr float TWILIGHT_HOURS = 2.0f;

/// How much there is of what shows by night.
///
/// @param hour    0 to 24.
/// @param comes   When it begins to come, in hours from midnight, as in the next.
/// @param goes    When it begins to go.
/// @return 0 by day to 1 by night.
static float night_share(const float hour, const float comes, const float goes) {
    const float from_midnight = wsmod_orbit_from_midnight(hour);
    const float in = fmaxf(fminf((from_midnight - comes) / TWILIGHT_HOURS, 1.0f), 0.0f);
    const float out = fmaxf(fminf((from_midnight - goes) / TWILIGHT_HOURS, 1.0f), 0.0f);
    return in * (1.0f - out);
}

/// Makes a thing more solid at night: from sunset on, and until after sunrise. By day all stays as faint as the game
/// has it, in a bright sky.
///
/// @param place  Its place in the array.
/// @param solid  How solid it is in the night, 0 to 1; never less than the game's.
/// @param hour   The hour.
static void make_solid(uint8_t* place, const float solid, const float hour) {
    float alpha;
    memcpy(&alpha, place + WSMOD_SKY_MODEL_ALPHA, sizeof alpha);
    alpha += fmaxf(solid - alpha, 0.0f) * night_share(hour, WSMOD_SUNSET - 24.0f, WSMOD_SUNRISE);
    memcpy(place + WSMOD_SKY_MODEL_ALPHA, &alpha, sizeof alpha);
}

/// Fades a nebula with the night. The game brings them in while the sky is still light, and against that the dark haze
/// around them showed its edges: they come as the last of the light goes, and are gone before it is back.
///
/// @param place  Its place in the array.
/// @param hour   The hour.
static void fade_nebula(uint8_t* place, const float hour) {
    static constexpr float CLEAR_OF_DAY = 0.25f; // hours after sunset and before sunrise without any
    const float share = night_share(hour, WSMOD_SUNSET + CLEAR_OF_DAY - 24.0f,
                                    WSMOD_SUNRISE - CLEAR_OF_DAY - TWILIGHT_HOURS);
    float alpha;
    memcpy(&alpha, place + WSMOD_SKY_MODEL_ALPHA, sizeof alpha);
    alpha *= NEBULA_SOLID * (share * share * (3.0f - 2.0f * share));
    memcpy(place + WSMOD_SKY_MODEL_ALPHA, &alpha, sizeof alpha);
}

/// Where a kind of thing that is far off is on the sun's circle.
///
/// @param kind  The kind.
/// @param hour  The hour.
/// @return How far past its highest, in degrees; below 0 it is still to come there.
static float past_top(const WSModSkyKind kind, const float hour) {
    const bool day = hour >= WSMOD_SUNRISE && hour < WSMOD_SUNSET;
    const float from_midnight = KINDS[kind].returns && day ? 12.0f - hour : wsmod_orbit_from_midnight(hour);
    return KINDS[kind].at + from_midnight * 15.0f * KINDS[kind].speed;
}

/// Lays a ring along a circle. A ring may be known before its data is loaded: its picture is stopped once that is
/// there.
///
/// @param thing  The ring.
/// @param orbit  The circle.
/// @param hour   Where on it its ahead is.
/// @param axis   What it stands at right angles to, in its own axes.
/// @param width  How much of its width it keeps.
static void turn_ring(WSModSkyThing* thing, const WSModOrbit orbit, const float hour, const float axis[3],
                      const float width) {
    float* matrix = wsmod_model_matrix(thing->model);
    if (matrix) {
        wsmod_orbit_band(orbit, hour, axis, width, matrix);
    }
    if (!thing->still && thing->kind != WSMOD_SKY_THING_INNER_RING) {
        thing->still = wsmod_ring_stop_picture(thing->model);
    }
}

/// Their layers alone: the rest the game writes anew for each frame. As its file lists them.
void wsmod_sky_places_give_back(const uint8_t* sky) {
    uint64_t count;
    const uint8_t* models = wsmod_sky_models(sky, &count);
    if (count == 0) {
        return; // its file may not be loaded either
    }
    const uint8_t* file = wsmod_sky_file(sky);
    const uint8_t* listed = wsmod_pointer_at(file + FILE_MODELS);
    uint32_t in_file;
    memcpy(&in_file, file + FILE_MODEL_COUNT, sizeof in_file);
    for (uint64_t i = 0; i < count && i < in_file; i++) {
        uint8_t* model = wsmod_pointer_at(models + i * WSMOD_SKY_MODEL_BYTES);
        if (model) {
            uint16_t layer;
            memcpy(&layer, listed + i * FILE_MODEL_BYTES, sizeof layer);
            const uint32_t whole = layer;
            memcpy(model + MODEL_LAYER, &whole, sizeof whole);
        }
    }
}

/// The keys that a sky's file has over the day for one of its models.
///
/// @param sky    The sky.
/// @param at     Which of its models.
/// @param count  Receives how many; 0 if it is not in the file.
/// @return The first; the next is FILE_KEY_BYTES on.
static const uint8_t* keys_of(const uint8_t* sky, const uint64_t at, uint32_t* count) {
    const uint8_t* file = wsmod_sky_file(sky);
    uint32_t in_file;
    memcpy(&in_file, file + FILE_MODEL_COUNT, sizeof in_file);
    if (at >= in_file) {
        *count = 0;
        return nullptr;
    }
    const uint8_t* listed = (const uint8_t*)wsmod_pointer_at(file + FILE_MODELS) + at * FILE_MODEL_BYTES;
    memcpy(count, listed + FILE_MODEL_KEY_COUNT, sizeof *count);
    return wsmod_pointer_at(listed + FILE_MODEL_KEYS);
}

/// Puts stars back to where the sky's file has them first in its day. In 19 skies the game swings a dome of them to and
/// fro over the day; on top of the turn they get here that had two domes of one sky go different ways (Whitevale's).
///
/// @param sky    The sky.
/// @param at     Which of its models they are.
/// @param place  Their place in the array.
static void hold_stars(const uint8_t* sky, const uint64_t at, uint8_t* place) {
    uint32_t count;
    const uint8_t* keys = keys_of(sky, at, &count);
    if (count > 0) {
        memcpy(place + WSMOD_SKY_MODEL_ANGLES, keys, 2 * sizeof(float));
    }
}

/// Whether a sky's file has a model that it shows at no hour. 12 skies have such a moon, Wilderrun's among them: at night
/// the light came from where nothing was to be seen.
///
/// @param sky  The sky.
/// @param at   Which of its models.
/// @return True if so.
static bool is_never_shown(const uint8_t* sky, const uint64_t at) {
    uint32_t count;
    const uint8_t* keys = keys_of(sky, at, &count);
    for (uint32_t i = 0; i < count; i++) {
        float alpha;
        memcpy(&alpha, keys + i * FILE_KEY_BYTES + FILE_KEY_ALPHA, sizeof alpha);
        if (alpha > 0.0f) {
            return false;
        }
    }
    return count > 0;
}

/// The sun that goes first in a sky: the one its file marks, or else a big one if there is one.
///
/// @param sky     The sky.
/// @param models  Its models.
/// @param count   How many.
/// @return Its place among them; none of theirs if there is no sun.
static uint64_t first_sun(const uint8_t* sky, const uint8_t* models, const uint64_t count) {
    const uint8_t* file = wsmod_sky_file(sky);
    uint32_t flags;
    uint32_t marked;
    memcpy(&flags, file + FILE_FLAGS, sizeof flags);
    memcpy(&marked, file + FILE_SUN, sizeof marked);
    if (flags & 1) {
        return marked;
    }
    uint64_t first = count;
    for (uint64_t i = 0; i < count; i++) {
        const WSModSkyThing* thing = thing_at(models, i);
        if (!thing || thing->kind != WSMOD_SKY_THING_SUN) {
            continue;
        }
        if (thing->apart > 1.0f) {
            return i;
        }
        first = first == count ? i : first;
    }
    return first;
}

/// Where the first planet of a sky stands, for the glow around it: that may be listed before it.
///
/// @param models  The sky's models.
/// @param count   How many.
/// @return How far ahead (WSModSkyThing); 0 if there is none.
static float first_planet(const uint8_t* models, const uint64_t count) {
    for (uint64_t i = 0; i < count; i++) {
        const WSModSkyThing* thing = thing_at(models, i);
        if (thing && thing->kind == WSMOD_SKY_THING_PLANET) {
            return thing->apart;
        }
    }
    return 0.0f;
}

/// What is known of a sky while its things are put in their places: the suns and moons that have theirs already, and
/// where its planet is.
typedef struct {
    bool suns[8]; ///< By their hours behind the first.
    unsigned moons;
    float planet; ///< How far ahead its first planet stands (WSModSkyThing).
} Taken;

/// Puts a sun on its circle.
///
/// @param sun     The sun.
/// @param hour    The hour.
/// @param first   Whether it goes first in its sky.
/// @param taken   What is there already; it is added.
/// @param angles  Receives its two angles.
static void put_sun(const WSModSkyThing* sun, const float hour, const bool first, Taken* taken, float angles[2]) {
    size_t behind = first ? 0 : (size_t)sun->apart;
    while (!first && behind + 1 < sizeof taken->suns && taken->suns[behind]) {
        behind++; // two of one kind
    }
    taken->suns[behind] = true;
    float to[3];
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, hour, (float)behind, to);
    if (sun->measured) {
        wsmod_orbit_model_angles(sun->own, to, angles);
    }
    else {
        wsmod_orbit_angles(to, angles);
    }
}

/// Puts one thing where it is at an hour. What is turned by a matrix of ours keeps its angles: they do not count.
///
/// @param thing       What it is.
/// @param place       Its place in the array.
/// @param hour        The hour.
/// @param inner_hour  The inner ring's.
/// @param first_sun   Whether it is the sun that goes first.
/// @param taken       The suns and moons there already; it is added.
static void put_thing(WSModSkyThing* thing, uint8_t* place, const float hour, const float inner_hour,
                      const bool first_sun, Taken* taken) {
    if (KINDS[thing->kind].layer != 0) {
        memcpy((uint8_t*)(uintptr_t)thing->model + MODEL_LAYER, &KINDS[thing->kind].layer,
               sizeof KINDS[thing->kind].layer);
    }
    if (KINDS[thing->kind].solid > 0.0f) {
        make_solid(place, KINDS[thing->kind].solid, hour);
    }
    float angles[2];
    memcpy(angles, place + WSMOD_SKY_MODEL_ANGLES, sizeof angles);
    float to[3];
    float* matrix;
    switch (thing->kind) {
    case WSMOD_SKY_THING_SUN:
        put_sun(thing, hour, first_sun, taken, angles);
        memcpy(place + WSMOD_SKY_MODEL_ANGLES, angles, sizeof angles);
        return;
    case WSMOD_SKY_THING_SUN_GLARE:
        wsmod_orbit_stand(WSMOD_ORBIT_SUN, hour, 0.0f, to);
        break;
    case WSMOD_SKY_THING_GLARE:
        wsmod_orbit_stand(wsmod_orbit_up(hour), hour, 0.0f, to);
        break;
    case WSMOD_SKY_THING_MOON_FLAMES:
        wsmod_orbit_stand(WSMOD_ORBIT_MOON, hour, 0.0f, to);
        break;
    case WSMOD_SKY_THING_MOON:
        wsmod_orbit_stand(WSMOD_ORBIT_MOON, hour, (float)taken->moons, to);
        taken->moons++;
        break;
    case WSMOD_SKY_THING_PLANET:
        wsmod_orbit_on_suns_circle(past_top(thing->kind, hour) + thing->apart, to);
        break;
    case WSMOD_SKY_THING_PLANET_GLOW:
        wsmod_orbit_on_suns_circle(past_top(thing->kind, hour) + taken->planet, to);
        break;
    case WSMOD_SKY_THING_RING:
        turn_ring(thing, WSMOD_ORBIT_MOON, hour, RING_AXIS, RING_WIDTH);
        return;
    case WSMOD_SKY_THING_RING_AROUND: // half around from the other
        turn_ring(thing, WSMOD_ORBIT_MOON, hour + 12.0f, RING_AXIS, RING_WIDTH);
        return;
    case WSMOD_SKY_THING_INNER_RING:
        turn_ring(thing, WSMOD_ORBIT_INNER_RING, inner_hour, WSMOD_INNER_RING_AXIS, 1.0f);
        return;
    case WSMOD_SKY_THING_STARS:
        matrix = wsmod_model_matrix(thing->model);
        if (matrix) {
            wsmod_orbit_dome(angles, past_top(thing->kind, hour), matrix);
        }
        return;
    case WSMOD_SKY_THING_NEBULA:
    case WSMOD_SKY_THING_GREEN_NEBULA:
        matrix = wsmod_model_matrix(thing->model);
        if (matrix) {
            wsmod_orbit_far(past_top(thing->kind, hour), NEBULA_SIZE, matrix);
        }
        fade_nebula(place, hour);
        return;
    default:
        return;
    }
    wsmod_orbit_angles(to, angles);
    memcpy(place + WSMOD_SKY_MODEL_ANGLES, angles, sizeof angles);
}

/// One after another, in the file's order.
void wsmod_sky_places_put(uint8_t* sky, const float hour, const float inner_hour) {
    uint64_t count;
    uint8_t* models = wsmod_sky_models(sky, &count);
    const uint64_t first = first_sun(sky, models, count);
    Taken taken = {.suns = {true}, .planet = first_planet(models, count)};
    for (uint64_t i = 0; i < count; i++) {
        WSModSkyThing* thing = thing_at(models, i);
        uint8_t* place = models + i * WSMOD_SKY_MODEL_BYTES;
        if (thing && thing->kind == WSMOD_SKY_THING_STARS) {
            hold_stars(sky, i, place);
        }
        if (thing && thing->kind == WSMOD_SKY_THING_MOON && is_never_shown(sky, i)) {
            make_solid(place, 1.0f, hour); // as the moon of most other skies is
        }
        if (thing) {
            put_thing(thing, place, hour, inner_hour, i == first, &taken);
        }
    }
}
