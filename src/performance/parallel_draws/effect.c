// effect.c - see effect.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "effect.h"

#include "../../utils/fields.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/// An item's part of its model (what is shown of it) and its emitter.
static constexpr size_t ITEM_SHOWN = 0x38;
static constexpr size_t ITEM_EMITTER = 0x40;

/// Of the part: two opacities, and whether it is shown at all (uint16_t).
static constexpr size_t SHOWN_OPACITY = 0x20;
static constexpr size_t SHOWN_OPACITY_2 = 0x24;
static constexpr size_t SHOWN_AT_ALL = 0x34;

/// Of an emitter: its record in the model's file, and (particles) how many it has.
static constexpr size_t EMITTER_RECORD = 0x08;
static constexpr size_t EMITTER_PARTICLES = 0x468;
/// The bytes of a particle, all of which go to the graphics card.
static constexpr uint64_t PARTICLE_BYTES = 0x1c;
/// Of a ribbon's emitter: its pieces, and the points across it if it has a cross-section (both uint32_t). It writes two
/// rows of points more than it has pieces.
static constexpr size_t EMITTER_PIECES = 0x530;
static constexpr size_t EMITTER_POINTS_ACROSS = 0x55c;
static constexpr uint64_t MORE_ROWS = 2;
/// The points across a flat ribbon, and the most bytes of a point.
static constexpr uint32_t FLAT_POINTS_ACROSS = 3;
static constexpr uint64_t RIBBON_POINT_BYTES = 0x24;

/// Of the record: its space, and whether that follows the ground, which counts for every space but the one it names.
static constexpr size_t RECORD_SPACE = 0x08;
static constexpr size_t RECORD_ON_GROUND = 0x28;
static constexpr uint32_t SPACE_WITHOUT_GROUND = 2;

/// The emitters' vtables.
static constexpr uint32_t PARTICLES_VTABLE_RVA = 0xb64260;
static constexpr uint32_t RIBBON_VTABLE_RVA = 0xb643c0;
static constexpr uint32_t DRAWLESS_VTABLE_RVA = 0xb64310;

/// The item's pointer.
void* wsmod_effect_emitter(const void* item) {
    return item ? (void*)wsmod_pointer_at((const uint8_t*)item + ITEM_EMITTER) : nullptr;
}

/// By the emitter's vtable.
WSModEffectKind wsmod_effect_kind(const void* item, WSModEffectRvaOf* rva_of) {
    const uint8_t* emitter = wsmod_effect_emitter(item);
    if (!emitter) {
        return WSMOD_EFFECT_UNKNOWN;
    }
    switch (rva_of(wsmod_pointer_at(emitter))) {
    case PARTICLES_VTABLE_RVA:
        return WSMOD_EFFECT_PARTICLES;
    case RIBBON_VTABLE_RVA:
        return WSMOD_EFFECT_RIBBON;
    case DRAWLESS_VTABLE_RVA:
        return WSMOD_EFFECT_DRAWLESS;
    default:
        return WSMOD_EFFECT_UNKNOWN;
    }
}

/// How many particles an emitter has.
///
/// @param emitter  A particle emitter.
/// @return Their number.
static uint64_t particles_of(const uint8_t* emitter) {
    uint64_t count;
    memcpy(&count, emitter + EMITTER_PARTICLES, sizeof count);
    return count;
}

/// The most room the points of an effect take.
///
/// @param emitter  Its emitter.
/// @param kind     Its kind: particles or a ribbon.
/// @return The bytes.
static uint64_t points_bytes_of(const uint8_t* emitter, const WSModEffectKind kind) {
    if (kind == WSMOD_EFFECT_PARTICLES) {
        return particles_of(emitter) * PARTICLE_BYTES;
    }
    const uint32_t noted = wsmod_number_at(emitter, EMITTER_POINTS_ACROSS); // a flat one may have fewer there
    const uint64_t across = noted > FLAT_POINTS_ACROSS ? noted : FLAT_POINTS_ACROSS;
    return (wsmod_number_at(emitter, EMITTER_PIECES) + MORE_ROWS) * across * RIBBON_POINT_BYTES;
}

/// The draw's own tests, in its order.
bool wsmod_effect_draws_nothing(const void* item, const WSModEffectKind kind) {
    if (kind == WSMOD_EFFECT_DRAWLESS) {
        return true;
    }
    const uint8_t* emitter = wsmod_effect_emitter(item);
    const uint8_t* shown = item ? wsmod_pointer_at((const uint8_t*)item + ITEM_SHOWN) : nullptr;
    if (kind == WSMOD_EFFECT_UNKNOWN || !emitter || !shown) {
        return false;
    }
    if (kind == WSMOD_EFFECT_PARTICLES && particles_of(emitter) == 0) {
        return true;
    }
    uint16_t at_all;
    memcpy(&at_all, shown + SHOWN_AT_ALL, sizeof at_all);
    return at_all == 0 ||
        (wsmod_float_at(shown, SHOWN_OPACITY) == 0.0f && wsmod_float_at(shown, SHOWN_OPACITY_2) == 0.0f);
}

/// What draws nothing always can; then the space, and the room for its points.
bool wsmod_effect_recordable(const void* item, const WSModEffectKind kind, const uint64_t points_bytes) {
    if (kind == WSMOD_EFFECT_UNKNOWN) {
        return false;
    }
    if (wsmod_effect_draws_nothing(item, kind)) {
        return true;
    }
    const uint8_t* emitter = wsmod_effect_emitter(item);
    const uint8_t* record = emitter ? wsmod_pointer_at(emitter + EMITTER_RECORD) : nullptr;
    if (!record) {
        return false;
    }
    if (wsmod_number_at(record, RECORD_ON_GROUND) != 0 &&
        wsmod_number_at(record, RECORD_SPACE) != SPACE_WITHOUT_GROUND) {
        return false;
    }
    return points_bytes_of(emitter, kind) <= points_bytes;
}
