// registry.c - the list of shipped graphics features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "cmaa2/cmaa2.h"
#include "distance_render/distance_render.h"
#include "foliage/foliage.h"
#include "godrays/godrays.h"
#include "lighting/lighting.h"
#include "lod/lod.h"
#include "shadows/shadows.h"
#include "skybox/skybox.h"
#include "ssao/ssao.h"
#include "terrain_detail/terrain_detail.h"
#include "weather/weather.h"

// order matters: each feature registers its D3D11 listener as it runs, listeners are told in that order, and where
// two answer the same call the first wins (platform/d3d11/hooks.h). This is the order they have always run in,
// but for godrays: it goes first, to find the lighting draws as the game made them. weather comes after skybox and
// lighting, which put the sun in its place and brighten it, to hide it behind its clouds (game/sky_set has the order).
static const WSModFeature* const FEATURES[] = {
        &wsmod_godrays_feature,
        &wsmod_skybox_feature,
        &wsmod_ssao_feature,
        &wsmod_shadows_feature,
        &wsmod_terrain_detail_feature,
        &wsmod_foliage_feature,
        &wsmod_lighting_feature,
        &wsmod_weather_feature,
        &wsmod_distance_render_feature,
        &wsmod_lod_feature,
        &wsmod_cmaa2_feature,
    };

// The sections of a new settings.ini under the GRAPHICS banner: the one players notice most first.
static const WSModFeature* const SETTINGS_ORDER[] = {
        &wsmod_shadows_feature,
        &wsmod_ssao_feature,
        &wsmod_cmaa2_feature,
        &wsmod_terrain_detail_feature,
        &wsmod_foliage_feature,
        &wsmod_lighting_feature,
        &wsmod_distance_render_feature,
        &wsmod_lod_feature,
        &wsmod_godrays_feature,
        &wsmod_skybox_feature,
        &wsmod_weather_feature,
    };
static_assert(sizeof SETTINGS_ORDER == sizeof FEATURES, "SETTINGS_ORDER must list every feature in FEATURES");

// the group's banner text, which WSMOD_SETTINGS_GROUP writes between two rules
#define GRAPHICS_BANNER \
        "# GRAPHICS: better rendering. On by default.\n"

static const WSModSettingsGroup GROUP = WSMOD_SETTINGS_GROUP(SETTINGS_ORDER, GRAPHICS_BANNER);

/// Returns the static list.
const WSModFeature* const* wsmod_graphics_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_graphics_settings_group() {
    return &GROUP;
}
