// scenery_age.c - the scenery map's age (see scenery_age.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "scenery_age.h"

/// From now on it is new.
void wsmod_scenery_age_drawn(WSModSceneryAge* age, const uint64_t now_ms) {
    age->drawn_ms = now_ms;
    age->maps_since = 0;
}

/// Keeps the time.
void wsmod_scenery_age_given(WSModSceneryAge* age, const uint64_t now_ms) {
    age->asked_ms = now_ms;
}

/// By the later of the two times.
WSModShadowReuseWish wsmod_scenery_age_wish(const WSModSceneryAge* age, const uint64_t now_ms) {
    const uint64_t last_ms = age->drawn_ms > age->asked_ms ? age->drawn_ms : age->asked_ms;
    const uint64_t since_ms = now_ms - last_ms;
    if (since_ms <= WSMOD_SCENERY_ASK_MS) {
        return WSMOD_SHADOW_REUSE_AS_USUAL;
    }
    return since_ms <= WSMOD_SCENERY_INSIST_MS ? WSMOD_SHADOW_REUSE_WANTED : WSMOD_SHADOW_REUSE_NEEDED;
}

/// Too old by the time and by the count.
bool wsmod_scenery_age_map_drawn(WSModSceneryAge* age, const uint64_t now_ms) {
    if (age->maps_since <= WSMOD_SCENERY_FORGET_MAPS) {
        age->maps_since++;
    }
    return age->maps_since > WSMOD_SCENERY_FORGET_MAPS && now_ms - age->drawn_ms > WSMOD_SCENERY_FORGET_MS;
}
