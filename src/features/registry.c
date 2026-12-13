// registry.c - the list of shipped features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "custom_server/custom_server.h"
#include "stack_dump/stack_dump.h"
#include "wine_exit/wine_exit.h"
#include "winhttp_timeout/winhttp_timeout.h"

// order matters: the command line is settled first, then the other features, then diagnostics
static const WSModFeature* const FEATURES[] = {
    &wsmod_custom_server_feature,
    &wsmod_wine_exit_feature,
    &wsmod_winhttp_timeout_feature,
    &wsmod_stack_dump_feature,
};

/// Returns the static list.
const WSModFeature* const* wsmod_registry_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}
