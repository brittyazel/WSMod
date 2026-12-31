// registry.c - the list of shipped gameplay features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "autoloot/autoloot.h"
#include "map_zoom/map_zoom.h"

// the order they run in, and that of their sections in a new settings.ini
static const WSModFeature* const FEATURES[] = {
        &wsmod_map_zoom_feature,
        &wsmod_autoloot_feature,
    };

// the group's banner text, which WSMOD_SETTINGS_GROUP writes between two rules
#define GAMEPLAY_BANNER \
        "# GAMEPLAY: a game that is nicer to use. Set enabled = yes or no to turn one on or off.\n"

static const WSModSettingsGroup GROUP = WSMOD_SETTINGS_GROUP(FEATURES, GAMEPLAY_BANNER);

/// Returns the static list.
const WSModFeature* const* wsmod_gameplay_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_gameplay_settings_group() {
    return &GROUP;
}
