// sky_things - what each model of a sky is to skybox
//
// Told by the names of their files (game/sky_models), once for each: what is found is kept by the model's address, for as
// long as the sky it is in is worked out. Once that is gone another model may come to be there. Every call is on the
// thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SKY_THINGS_H
#define WSMOD_SKY_THINGS_H

#include <stdint.h>

/// What a model is.
typedef enum {
    WSMOD_SKY_THING_OTHER,
    WSMOD_SKY_THING_SUN,
    WSMOD_SKY_THING_SUN_GLARE,
    WSMOD_SKY_THING_GLARE, ///< Of the one that is up, sun or moon.
    WSMOD_SKY_THING_MOON,
    WSMOD_SKY_THING_MOON_FLAMES, ///< Round Galeras's moon.
    WSMOD_SKY_THING_RING,
    WSMOD_SKY_THING_RING_AROUND, ///< The ring's other layer.
    WSMOD_SKY_THING_INNER_RING,
    WSMOD_SKY_THING_PLANET,
    WSMOD_SKY_THING_PLANET_GLOW, ///< Round Galeras's planet.
    WSMOD_SKY_THING_STARS,
    WSMOD_SKY_THING_FAR, ///< Nebulas that stay where the game has them.
    WSMOD_SKY_THING_NEBULA, ///< Algoroc's colourful one.
    WSMOD_SKY_THING_GREEN_NEBULA,
} WSModSkyKind;

/// What is known of a model.
typedef struct {
    uint64_t model;
    WSModSkyKind kind;
    /// Nexus has one sky, and what is in it is at one place whatever zone it is seen from: a sun's hours behind the
    /// first, or a planet's degrees ahead of it; 0 for the rest.
    float apart;
    bool measured; ///< `own` is known.
    float own[3]; ///< Where a sun's disc is in the model's own axes.
    bool still; ///< A ring's picture does not slide any more.
    unsigned idle; ///< For how many frames no sky had it.
} WSModSkyThing;

/// Call to learn what a model is, looking at it if it was not seen before.
///
/// @param model  The model.
/// @return It, until the next call; nullptr if it cannot be told yet, or there are too many (logged).
[[nodiscard]] const WSModSkyThing* wsmod_sky_thing(uint64_t model);

/// Call to learn what a model was found to be.
///
/// @param model  The model.
/// @return As above; nullptr if it was not looked at.
[[nodiscard]] const WSModSkyThing* wsmod_sky_thing_seen(uint64_t model);

/// Call once a frame: forgets the models that no sky has had lately.
void wsmod_sky_things_age();

/// Call to forget all, when the skies are the game's again.
void wsmod_sky_things_drop();

/// Call once a frame: measures where the suns' discs are on their models, as the frame drew them (sun_disc).
///
/// @param scene  The world's scene.
void wsmod_sky_things_measure(const uint8_t* scene);

#endif
