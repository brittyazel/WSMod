// sinking.c - see sinking.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sinking.h"

#include "../../utils/numbers.h"

/// What was not seen for so many frames is forgotten. In every second frame only what is near the player is listed.
static constexpr uint32_t FORGOTTEN_FRAMES = 16;
/// Nothing sinks so far from one map to the next, in metres: it is somewhere else, or another thing has its place in
/// memory.
static constexpr float JUMP_M = 5.0f;

/// Finds a thing, or makes room for it.
///
/// @param sinking  What is remembered.
/// @param model    Which it is.
/// @param height   How high it is: a new one was there before too.
/// @return It, or nullptr if there is no room.
static WSModSinkingThing* find(WSModSinking* sinking, const void* model, const float height) {
    for (size_t i = 0; i < sinking->count; i++) {
        if (sinking->things[i].model == model) {
            return &sinking->things[i];
        }
    }
    if (sinking->count == WSMOD_SINKING_THINGS) {
        return nullptr;
    }
    WSModSinkingThing* thing = &sinking->things[sinking->count];
    sinking->count++;
    thing->model = model;
    for (size_t map = 0; map < WSMOD_SINKING_MAPS; map++) {
        thing->drawn[map] = height;
    }
    return thing;
}

/// Notes where it is.
void wsmod_sinking_see(WSModSinking* sinking, const void* model, const float height) {
    WSModSinkingThing* thing = find(sinking, model, height);
    if (thing) {
        thing->now = height;
        thing->seen = sinking->frame;
    }
}

/// How far each has sunk since the other map was drawn; the one drawn now has them where they are.
void wsmod_sinking_frame(WSModSinking* sinking, const WSModSinkingMap drawn) {
    float* sunk = sinking->sunk[sinking->frame % WSMOD_SINKING_HELD_FRAMES];
    for (size_t map = 0; map < WSMOD_SINKING_MAPS; map++) {
        sunk[map] = 0.0f;
    }
    size_t kept = 0;
    for (size_t i = 0; i < sinking->count; i++) {
        WSModSinkingThing thing = sinking->things[i];
        if (sinking->frame - thing.seen >= FORGOTTEN_FRAMES) {
            continue;
        }
        if (thing.seen == sinking->frame) {
            thing.drawn[drawn] = thing.now;
            for (size_t map = 0; map < WSMOD_SINKING_MAPS; map++) {
                const float down = thing.drawn[map] - thing.now;
                if (down < JUMP_M && down > -JUMP_M) {
                    sunk[map] = wsmod_larger(sunk[map], wsmod_smaller(down, WSMOD_SINKING_MOST_M));
                }
                else {
                    thing.drawn[map] = thing.now;
                }
            }
        }
        sinking->things[kept] = thing;
        kept++;
    }
    sinking->count = kept;
    sinking->frame++;
}

/// The most of the last frames.
float wsmod_sinking_allowed(const WSModSinking* sinking, const WSModSinkingMap map) {
    float most = 0.0f;
    for (size_t i = 0; i < WSMOD_SINKING_HELD_FRAMES; i++) {
        most = wsmod_larger(most, sinking->sunk[i][map]);
    }
    return most;
}
