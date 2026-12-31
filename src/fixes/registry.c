// registry.c - the list of shipped fixes
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "addon_sizes/addon_sizes.h"
#include "asset_names/asset_names.h"
#include "flat_water/flat_water.h"
#include "item_icons/item_icons.h"
#include "sky_seams/sky_seams.h"
#include "steady_wind/steady_wind.h"
#include "wide_map/wide_map.h"

// the order they run in, and that of their sections in a new settings.ini
static const WSModFeature* const FEATURES[] = {
        &wsmod_asset_names_feature,
        &wsmod_sky_seams_feature,
        &wsmod_flat_water_feature,
        &wsmod_steady_wind_feature,
        &wsmod_addon_sizes_feature,
        &wsmod_item_icons_feature,
        &wsmod_wide_map_feature,
    };

// the group's banner text, which WSMOD_SETTINGS_GROUP writes between two rules
#define FIXES_BANNER \
        "# FIXES: mistakes of the game itself, put right. On by default; set enabled = no to turn one off.\n"

static const WSModSettingsGroup GROUP = WSMOD_SETTINGS_GROUP(FEATURES, FIXES_BANNER);

/// Returns the static list.
const WSModFeature* const* wsmod_fixes_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_fixes_settings_group() {
    return &GROUP;
}
