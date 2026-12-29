// sky_suns.c - changing the suns' color (see sky_suns.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "sky_suns.h"

#include "../../platform/game/sky_models.h"
#include "../../platform/game/sky_things.h"
#include "../../utils/fields.h"

#include <string.h>

/// Looks at each model that is loaded. The game sets every model's color anew in every frame.
WSModSkyFound wsmod_sky_suns_brighten(uint8_t* sky, const float times) {
    WSModSkyFound found = {};
    uint64_t count;
    uint8_t* models = wsmod_sky_models(sky, &count);
    for (uint64_t i = 0; i < count; i++) {
        uint8_t* place = models + i * WSMOD_SKY_MODEL_BYTES;
        const WSModSkyThing* thing = wsmod_sky_thing((uint64_t)(uintptr_t)wsmod_pointer_at(place));
        if (!thing) {
            continue;
        }
        if (thing->kind == WSMOD_SKY_THING_SUN) {
            float color[3];
            memcpy(color, place + WSMOD_SKY_MODEL_COLOR, sizeof color);
            for (size_t k = 0; k < 3; k++) {
                color[k] *= times;
            }
            memcpy(place + WSMOD_SKY_MODEL_COLOR, color, sizeof color);
            found.suns++;
        }
        found.painted = found.painted || thing->kind == WSMOD_SKY_THING_CANOPY;
    }
    return found;
}
