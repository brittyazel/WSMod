// registry.c - the list of shipped features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "args_fixer/args_fixer.h"
#include "custom_server/custom_server.h"
#include "stack_dump/stack_dump.h"
#include "url_mapper/url_mapper.h"
#include "winhttp_timeout/winhttp_timeout.h"

// order matters: the command line is settled first (the program name goes before arguments are supplied), then the
// other features, then diagnostics
static const WSModFeature* const FEATURES[] = {
    &wsmod_args_fixer_feature,
    &wsmod_custom_server_feature,
    &wsmod_winhttp_timeout_feature,
    &wsmod_url_mapper_feature,
    &wsmod_stack_dump_feature,
};

/// Returns the static list.
const WSModFeature* const* wsmod_registry_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}
