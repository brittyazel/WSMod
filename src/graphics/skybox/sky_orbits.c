// sky_orbits.c - see sky_orbits.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_orbits.h"

#include "galaxy.h"
#include "model_matrices.h"
#include "orbit.h"
#include "ring_shape.h"
#include "sky_things.h"

#include "../../platform/game/day_clock.h"
#include "../../platform/game/sky_day.h"
#include "../../platform/game/sky_models.h"
#include "../../platform/game/sky_set.h"
#include "../../platform/log.h"
#include "../../utils/fields.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

// a sky: the angles its light on things comes from
static constexpr size_t SKY_LIGHT_ANGLES = 0x9d0;
static constexpr size_t SKY_LIGHT_COLOR = 0x9b0; // its red, green and blue
// the file: whether it has a sun (bit 0), then which model it is
static constexpr size_t FILE_FLAGS = 0x8;
static constexpr size_t FILE_SUN = 0xc;
// and its models: how many, and where they are, in the order of the sky's array; of each the layer comes first (16 bits)
static constexpr size_t FILE_MODEL_COUNT = 0x2e8;
static constexpr size_t FILE_MODELS = 0x2f0;
static constexpr size_t FILE_MODEL_BYTES = 0x30;
// a model: its layer. What is seen through is drawn from the lowest up, and only in one layer the farthest first. The
// game sets it from the file as it loads the sky (FUN_1407d24d0), and reads it for each frame.
static constexpr size_t MODEL_LAYER = 0x130;

/// The layers of what goes round, the nearer the higher: all of a sky's models lie round the viewer, so how far they are
/// says nothing, and the files have them for where the things were. In the game's skies that go round these are above
/// every sun and star, and below all that is nearer than the sky (Whitevale's mist has 400, mountains 700).
static const uint32_t LAYERS[] = {
        [WSMOD_SKY_THING_PLANET_GLOW] = 381,
        [WSMOD_SKY_THING_PLANET] = 382,
        [WSMOD_SKY_THING_RING] = 383, // the one that the moon is in
        [WSMOD_SKY_THING_RING_AROUND] = 384,
        [WSMOD_SKY_THING_MOON_FLAMES] = 385,
        [WSMOD_SKY_THING_MOON] = 386,
        [WSMOD_SKY_THING_INNER_RING] = 387,
    };

// all on the thread that renders
static bool g_on;
static float g_hour;
static float g_inner_hour; ///< Where on its circle the inner ring is: it does not start anew each day.
static bool g_turned_light; ///< The light on things is to come from g_light_angles.
static float g_light_angles[2];
static bool g_turns; ///< The sky being worked out has a sun and a day.
static constexpr unsigned SHOWN_FOR = 60; ///< Frames.
static unsigned g_shown; ///< For how many frames more the sky counts as one with a sun.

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

/// What the model at a place in a sky's array is.
///
/// @param models  The array.
/// @param at      Which place.
/// @return It; nullptr if there is no model yet, or it cannot be told yet.
static const WSModSkyThing* thing_at(const uint8_t* models, const uint64_t at) {
    return wsmod_sky_thing((uint64_t)(uintptr_t)wsmod_pointer_at(models + at * WSMOD_SKY_MODEL_BYTES));
}

/// Whether a sky has a sun.
///
/// @param sky  The sky.
/// @return True if so.
static bool has_sun(const uint8_t* sky) {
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
    float* matrix = wsmod_model_matrix(model);
    if (matrix) {
        wsmod_orbit_band(orbit, hour, axis, width, matrix);
    }
}

/// Gives a sky's models the layers that its file has for them: they may have had ours.
///
/// @param sky  The sky.
static void give_layers_back(const uint8_t* sky) {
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

/// Before the game works a sky out: looks whether it is one that goes round.
///
/// @param sky  The sky.
static void before_sky(uint8_t* sky) {
    g_turns = false;
    if (g_on) {
        g_turns = has_sun(sky) && wsmod_sky_has_day(wsmod_sky_file(sky));
    }
    if (!g_turns) {
        give_layers_back(sky);
    }
}

/// How many hours what shows only against a dark sky takes to come after sunset, and to go again.
static constexpr float TWILIGHT_HOURS = 2.0f;

/// How much of the night there is for what is made more solid in it. By day all stays as faint as the game has it, in a
/// bright sky.
///
/// @param hour  0 to 24.
/// @return 0 by day to 1 by night.
static float night_at(const float hour) {
    if (hour >= WSMOD_SUNRISE && hour < WSMOD_SUNSET) {
        return fmaxf(1.0f - (hour - WSMOD_SUNRISE) / TWILIGHT_HOURS, 0.0f);
    }
    return hour >= WSMOD_SUNSET ? fminf((hour - WSMOD_SUNSET) / TWILIGHT_HOURS, 1.0f) : 1.0f;
}

/// How much of the nebulas there is. The game brings them in while the sky is still light, and against that the dark
/// haze round them showed its edges: they come as the last of the light goes, and are gone before it is back.
///
/// @param hour  0 to 24.
/// @return 0 to 1.
static float nebula_share(const float hour) {
    static constexpr float CLEAR_OF_DAY = 0.25f; // hours after sunset and before sunrise without any
    static constexpr float COMES = WSMOD_SUNSET + CLEAR_OF_DAY - 24.0f; // from midnight
    static constexpr float GOES = WSMOD_SUNRISE - CLEAR_OF_DAY - TWILIGHT_HOURS;
    const float from_midnight = wsmod_orbit_from_midnight(hour);
    const float in = fmaxf(fminf((from_midnight - COMES) / TWILIGHT_HOURS, 1.0f), 0.0f);
    const float out = fmaxf(fminf((from_midnight - GOES) / TWILIGHT_HOURS, 1.0f), 0.0f);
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
    memcpy(&alpha, place + WSMOD_SKY_MODEL_ALPHA, sizeof alpha);
    alpha += fmaxf(solid - alpha, 0.0f) * night_at(g_hour);
    memcpy(place + WSMOD_SKY_MODEL_ALPHA, &alpha, sizeof alpha);
}

/// Has the light on things come from where shadows are cast from, weaker where that is higher than the game had it.
///
/// @param sky  The sky, with the game's light for its hour.
static void turn_light(uint8_t* sky) {
    float games[2];
    float from[3];
    float to[3];
    float color[3];
    memcpy(games, sky + SKY_LIGHT_ANGLES, sizeof games);
    memcpy(color, sky + SKY_LIGHT_COLOR, sizeof color);
    wsmod_orbit_direction(games, from);
    wsmod_orbit_direction(g_light_angles, to);
    const float strength = wsmod_orbit_light_strength(from[1], to[1]);
    for (int k = 0; k < 3; k++) {
        color[k] *= strength;
    }
    memcpy(sky + SKY_LIGHT_COLOR, color, sizeof color);
    memcpy(sky + SKY_LIGHT_ANGLES, g_light_angles, sizeof g_light_angles);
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

/// Where the first planet of a sky stands, for the glow round it: that may be listed before it.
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
/// @param first   Whether it goes first in its sky.
/// @param taken   What is there already; it is added.
/// @param angles  Receives its two angles.
static void put_sun(const WSModSkyThing* sun, const bool first, Taken* taken, float angles[2]) {
    size_t behind = first ? 0 : (size_t)sun->apart;
    while (!first && behind + 1 < sizeof taken->suns && taken->suns[behind]) {
        behind++; // two of one kind
    }
    taken->suns[behind] = true;
    float to[3];
    wsmod_orbit_stand(WSMOD_ORBIT_SUN, g_hour, (float)behind, to);
    if (sun->measured) {
        wsmod_orbit_model_angles(sun->own, to, angles);
    }
    else {
        wsmod_orbit_angles(to, angles);
    }
}

/// Turns the stars or a nebula with the sky, and fades a nebula as the night goes.
///
/// @param thing  Which.
/// @param place  Its place in the array.
static void turn_far(const WSModSkyThing* thing, uint8_t* place) {
    float* matrix = wsmod_model_matrix(thing->model);
    if (thing->kind == WSMOD_SKY_THING_STARS) {
        float angles[2];
        memcpy(angles, place + WSMOD_SKY_MODEL_ANGLES, sizeof angles);
        if (matrix) {
            wsmod_orbit_dome(angles, turned(STARS_SPEED), matrix);
        }
        return;
    }
    const float at_midnight = thing->kind == WSMOD_SKY_THING_NEBULA ? NEBULA_AT : GREEN_NEBULA_AT;
    if (matrix) {
        wsmod_orbit_far(at_midnight + turned(STARS_SPEED), NEBULA_SIZE, matrix);
    }
    float alpha;
    memcpy(&alpha, place + WSMOD_SKY_MODEL_ALPHA, sizeof alpha);
    alpha *= NEBULA_SOLID * nebula_share(g_hour);
    memcpy(place + WSMOD_SKY_MODEL_ALPHA, &alpha, sizeof alpha);
}

/// Puts one thing where it is at this hour. What is turned by a matrix of ours keeps its angles: they do not count.
///
/// @param thing      What it is.
/// @param place      Its place in the array.
/// @param first_sun  Whether it is the sun that goes first.
/// @param taken      The suns and moons there already; it is added.
static void put_thing(const WSModSkyThing* thing, uint8_t* place, const bool first_sun, Taken* taken) {
    float angles[2];
    float to[3];
    if ((size_t)thing->kind < sizeof LAYERS / sizeof LAYERS[0] && LAYERS[thing->kind] != 0) {
        memcpy((uint8_t*)(uintptr_t)thing->model + MODEL_LAYER, &LAYERS[thing->kind], sizeof LAYERS[0]);
    }
    switch (thing->kind) {
    case WSMOD_SKY_THING_SUN:
        put_sun(thing, first_sun, taken, angles);
        break;
    case WSMOD_SKY_THING_SUN_GLARE:
        wsmod_orbit_stand(WSMOD_ORBIT_SUN, g_hour, 0.0f, to);
        wsmod_orbit_angles(to, angles);
        break;
    case WSMOD_SKY_THING_GLARE:
        wsmod_orbit_stand(wsmod_orbit_up(g_hour), g_hour, 0.0f, to);
        wsmod_orbit_angles(to, angles);
        break;
    case WSMOD_SKY_THING_MOON_FLAMES:
        wsmod_orbit_stand(WSMOD_ORBIT_MOON, g_hour, 0.0f, to);
        wsmod_orbit_angles(to, angles);
        break;
    case WSMOD_SKY_THING_MOON:
        wsmod_orbit_stand(WSMOD_ORBIT_MOON, g_hour, (float)taken->moons, to);
        wsmod_orbit_angles(to, angles);
        taken->moons++;
        break;
    case WSMOD_SKY_THING_PLANET:
        wsmod_orbit_on_suns_circle(PLANET_AT + turned(PLANET_SPEED) + thing->apart, to);
        wsmod_orbit_angles(to, angles);
        make_solid(place, 1.0f);
        break;
    case WSMOD_SKY_THING_PLANET_GLOW:
        wsmod_orbit_on_suns_circle(PLANET_AT + turned(PLANET_SPEED) + taken->planet, to);
        wsmod_orbit_angles(to, angles);
        break;
    case WSMOD_SKY_THING_RING:
        turn_ring(thing->model, WSMOD_ORBIT_MOON, g_hour, RING_AXIS, RING_WIDTH);
        return;
    case WSMOD_SKY_THING_RING_AROUND: // half round from the other
        turn_ring(thing->model, WSMOD_ORBIT_MOON, g_hour + 12.0f, RING_AXIS, RING_WIDTH);
        return;
    case WSMOD_SKY_THING_INNER_RING:
        turn_ring(thing->model, WSMOD_ORBIT_INNER_RING, g_inner_hour, WSMOD_INNER_RING_AXIS, 1.0f);
        make_solid(place, INNER_RING_SOLID);
        return;
    case WSMOD_SKY_THING_STARS:
    case WSMOD_SKY_THING_NEBULA:
    case WSMOD_SKY_THING_GREEN_NEBULA:
        turn_far(thing, place);
        return;
    default:
        return;
    }
    memcpy(place + WSMOD_SKY_MODEL_ANGLES, angles, sizeof angles);
}

/// Once it has: puts everything in the sky where it is at this hour.
///
/// @param sky  The sky.
static void after_sky(uint8_t* sky) {
    if (!g_turns) {
        return;
    }
    uint64_t count;
    uint8_t* models = wsmod_sky_models(sky, &count);
    const uint64_t first = first_sun(sky, models, count);
    Taken taken = {.suns = {true}, .planet = first_planet(models, count)};
    for (uint64_t i = 0; i < count; i++) {
        const WSModSkyThing* thing = thing_at(models, i);
        if (thing) {
            put_thing(thing, models + i * WSMOD_SKY_MODEL_BYTES, i == first, &taken);
        }
    }
    if (g_turned_light) {
        turn_light(sky);
    }
    if (wsmod_sky_share(sky) > 0.0f) {
        g_shown = SHOWN_FOR;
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
    if (!wsmod_sky_set_known() || !wsmod_model_matrices_install() || !wsmod_day_clock_install()) {
        wsmod_log("skybox: the code that draws the sky's models is not the build this knows");
        return false;
    }
    if (!wsmod_galaxy_install()) {
        wsmod_log("skybox: the nebulas' pictures stay as they are");
    }
    if (!wsmod_ring_shape_install()) {
        wsmod_log("skybox: the inner ring stays as it is, half a ring");
    }
    const WSModSkyWatcher watcher = {.before = before_sky, .after = after_sky};
    return wsmod_sky_set_watch(&watcher);
}

/// Kept for the next sky; what is turned by itself goes on.
void wsmod_sky_orbits_set(const uint8_t* scene, const float hour, const float* to_light) {
    turn_inner_ring(g_on ? hour - g_hour : 0.0f);
    g_on = true;
    g_hour = hour;
    wsmod_day_clock_stretch(true);
    wsmod_model_matrices_age();
    g_shown -= g_shown > 0 ? 1 : 0;
    g_turned_light = to_light != nullptr;
    if (to_light) {
        wsmod_orbit_angles(to_light, g_light_angles);
    }
    if (scene) {
        wsmod_sky_things_measure(scene);
    }
    wsmod_sky_things_age();
}

/// From the next sky on.
void wsmod_sky_orbits_stop() {
    g_on = false;
    g_shown = 0;
    wsmod_day_clock_stretch(false);
    wsmod_model_matrices_drop();
    wsmod_sky_things_drop();
}

/// By how long ago one was put there.
bool wsmod_sky_orbits_shown() {
    return g_shown > 0;
}
