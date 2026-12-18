// registry.c - the list of shipped features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "args_fixer/args_fixer.h"
#include "custom_server/custom_server.h"
#include "event_tracer/event_tracer.h"
#include "frame_probe/frame_probe.h"
#include "job_workers/job_workers.h"
#include "message_injector/message_injector.h"
#include "packet_log/packet_log.h"
#include "packet_probe/packet_probe.h"
#include "sender_tracer/sender_tracer.h"
#include "stack_dump/stack_dump.h"
#include "url_mapper/url_mapper.h"
#include "winhttp_timeout/winhttp_timeout.h"

// order matters: the command line is settled first (the program name goes before arguments are supplied), then the
// other features, then diagnostics. frame_probe is last so it hooks D3D11 before the graphics features run (startup.c
// runs this list before graphics/registry.c's)
static const WSModFeature* const FEATURES[] = {
        &wsmod_args_fixer_feature,
        &wsmod_custom_server_feature,
        &wsmod_job_workers_feature,
        &wsmod_winhttp_timeout_feature,
        &wsmod_url_mapper_feature,
        &wsmod_stack_dump_feature,
        &wsmod_event_tracer_feature,
        &wsmod_sender_tracer_feature,
        &wsmod_packet_probe_feature,
        &wsmod_packet_log_feature,
        &wsmod_message_injector_feature,
        &wsmod_frame_probe_feature,
    };

// The sections of a new settings.ini, in groups under banners (startup.c puts graphics/registry.c's group after the
// server group). Together they hold every feature in FEATURES, once.

static const WSModFeature* const SERVER[] = {
        &wsmod_custom_server_feature,
        &wsmod_url_mapper_feature,
        &wsmod_args_fixer_feature,
    };
static const WSModFeature* const PERFORMANCE[] = {
        &wsmod_job_workers_feature,
    };
static const WSModFeature* const FIXES[] = {
        &wsmod_winhttp_timeout_feature,
    };
static const WSModFeature* const DIAGNOSTICS[] = {
        &wsmod_stack_dump_feature,
        &wsmod_event_tracer_feature,
        &wsmod_sender_tracer_feature,
        &wsmod_packet_probe_feature,
        &wsmod_packet_log_feature,
        &wsmod_message_injector_feature,
        &wsmod_frame_probe_feature,
    };
static_assert(sizeof SERVER + sizeof PERFORMANCE + sizeof FIXES + sizeof DIAGNOSTICS == sizeof FEATURES,
              "SERVER, PERFORMANCE, FIXES and DIAGNOSTICS must list every feature in FEATURES");

// each group's banner text, which WSMOD_SETTINGS_GROUP writes between two rules
#define SERVER_BANNER \
        "# SERVER: playing on a community server. On by default; the game needs args_fixer to start.\n"
#define PERFORMANCE_BANNER \
        "# PERFORMANCE: a higher frame rate. On by default.\n"
#define FIXES_BANNER \
        "# FIXES: workarounds that only some need. Off by default.\n"
#define DIAGNOSTICS_BANNER \
        "# DIAGNOSTICS: for finding out how the game works. Off by default: leave them off to play.\n"

static const WSModSettingsGroup SERVER_GROUP = WSMOD_SETTINGS_GROUP(SERVER, SERVER_BANNER);
static const WSModSettingsGroup PERFORMANCE_GROUP = WSMOD_SETTINGS_GROUP(PERFORMANCE, PERFORMANCE_BANNER);
static const WSModSettingsGroup FIXES_GROUP = WSMOD_SETTINGS_GROUP(FIXES, FIXES_BANNER);
static const WSModSettingsGroup DIAGNOSTICS_GROUP = WSMOD_SETTINGS_GROUP(DIAGNOSTICS, DIAGNOSTICS_BANNER);

/// Returns the static list.
const WSModFeature* const* wsmod_features_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_features_server_group() {
    return &SERVER_GROUP;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_features_performance_group() {
    return &PERFORMANCE_GROUP;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_features_fixes_group() {
    return &FIXES_GROUP;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_features_diagnostics_group() {
    return &DIAGNOSTICS_GROUP;
}
