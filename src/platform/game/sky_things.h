// sky_things - what each model of a sky is, for all that ask
//
// Told by the name of its file (game/sky_models), once for each model: what is found is kept by the model's address,
// for as long as the sky it is in is worked out. Once that is gone another model may come to be there. Every call is on
// the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_SKY_THINGS_H
#define WSMOD_GAME_SKY_THINGS_H

#include <stddef.h>
#include <stdint.h>

/// What a model is.
typedef enum {
    WSMOD_SKY_THING_OTHER,
    WSMOD_SKY_THING_SUN,
    WSMOD_SKY_THING_SUN_GLARE,
    WSMOD_SKY_THING_GLARE, ///< Of the one that is up, sun or moon.
    WSMOD_SKY_THING_MOON,
    WSMOD_SKY_THING_MOON_FLAMES, ///< Around Galeras's moon.
    WSMOD_SKY_THING_RING,
    WSMOD_SKY_THING_RING_AROUND, ///< The ring's other layer.
    WSMOD_SKY_THING_INNER_RING,
    WSMOD_SKY_THING_PLANET,
    WSMOD_SKY_THING_PLANET_GLOW, ///< Around Galeras's planet.
    WSMOD_SKY_THING_STARS,
    WSMOD_SKY_THING_NEBULA, ///< Algoroc's colorful one.
    WSMOD_SKY_THING_GREEN_NEBULA,
    WSMOD_SKY_THING_CANOPY, ///< The painted one of a forest, which is Celestion's sky.
    WSMOD_SKY_THING_KINDS, ///< How many there are.
} WSModSkyKind;

/// What is known of a model.
typedef struct {
    uint64_t model;
    WSModSkyKind kind;
    /// Nexus has one sky, and what is in it is at one place whatever zone it is seen from: a sun's hours behind the
    /// first, or a planet's degrees ahead of it; 0 for the rest.
    float apart;
    unsigned round; ///< The last in which a sky had it (wsmod_sky_things_age).
    /// For the feature that moves them (skybox) to note, false at the start: a ring's picture does not slide any more;
    /// and where a sun's disc is in the model's own axes, once that was measured.
    bool still;
    bool measured;
    float own[3];
} WSModSkyThing;

/// Call to learn what a model is, looking at it if it was not seen before.
///
/// @param model  The model.
/// @return It, until the next call; nullptr if it cannot be told yet, or there are too many (logged).
[[nodiscard]] WSModSkyThing* wsmod_sky_thing(uint64_t model);

/// Call to learn what a model is by its name alone, before it is loaded.
///
/// @param name  The name of its file, in lower case.
/// @return What it is.
[[nodiscard]] WSModSkyKind wsmod_sky_kind(const char* name);

/// Call to go through those known.
///
/// @param at  From 0 up.
/// @return One; nullptr past the last.
[[nodiscard]] WSModSkyThing* wsmod_sky_thing_at(size_t at);

/// Call once a frame from each feature that asks, whether it asks in that frame or not: forgets the models that no sky
/// has had lately.
void wsmod_sky_things_age();

#endif
