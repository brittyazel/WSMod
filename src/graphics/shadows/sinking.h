// sinking - how far what goes down has gone since a shadow map was drawn. Pure C (host-testable).
//
// The game's map and the scenery map are drawn in turn, so one of them is always a frame old (shadow_reuse). A lift on
// its way down lay below where that one has it, by up to 16 cm at 60 frames a second: in its own shadow, in every
// second frame. On its way up it is above, and nothing shows. So a map's lookups allow for as far as the large things
// around the player have sunk since it was drawn. Meanwhile a shadow begins that much below what casts it.
// Not everything is in both maps: what is far off is not in the scenery's, and what is behind the camera may be left
// out of the game's. A map is allowed only for what is in it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_SINKING_H
#define WSMOD_SHADOW_SINKING_H

#include <stddef.h>
#include <stdint.h>

/// How many things are kept in mind; others go without.
#define WSMOD_SINKING_THINGS 32
/// For so many frames what a map is allowed stays: it changes in turn with the maps, and shadows would with it.
#define WSMOD_SINKING_HELD_FRAMES 4
/// The most that is allowed, in metres: a fast lift, with the camera leaping on (reuse_rule).
#define WSMOD_SINKING_MOST_M 2.0f

/// The maps that are drawn in turn.
typedef enum {
    WSMOD_SINKING_GAMES,
    WSMOD_SINKING_SCENERY,
    WSMOD_SINKING_MAPS,
} WSModSinkingMap;

/// A thing.
typedef struct {
    const void* model; ///< Which it is; never read.
    float now; ///< How high it is...
    bool in[WSMOD_SINKING_MAPS]; ///< Whether it is in each map, as that was last drawn...
    float drawn[WSMOD_SINKING_MAPS]; ///< ...and how high it was then.
    uint32_t seen; ///< In which frame it was last seen.
} WSModSinkingThing;

/// What is remembered from frame to frame: zero it to start.
typedef struct {
    WSModSinkingThing things[WSMOD_SINKING_THINGS];
    size_t count;
    bool full; ///< There was no room for one.
    uint32_t frame;
    float sunk[WSMOD_SINKING_HELD_FRAMES][WSMOD_SINKING_MAPS]; ///< In the last frames.
} WSModSinking;

/// Call for each large thing that goes into one of the maps, before that is drawn.
///
/// @param sinking  What is remembered.
/// @param model    Which it is.
/// @param height   How high it is, in the world.
void wsmod_sinking_see(WSModSinking* sinking, const void* model, float height);

/// Call once in each frame, after that.
///
/// @param sinking  What is remembered.
/// @param drawn    Which map is drawn in this frame: what was seen in it is in that map now, and nothing else.
void wsmod_sinking_frame(WSModSinking* sinking, WSModSinkingMap drawn);

/// Call to learn what to allow for.
///
/// @param sinking  What is remembered.
/// @param map      The map.
/// @return How far something has sunk since it was drawn, in metres; 0: nothing has.
[[nodiscard]] float wsmod_sinking_allowed(const WSModSinking* sinking, WSModSinkingMap map);

#endif
