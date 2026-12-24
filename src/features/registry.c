// registry.c - the list of shipped features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "args_fixer/args_fixer.h"
#include "custom_server/custom_server.h"
#include "event_tracer/event_tracer.h"
#include "frame_probe/frame_probe.h"
#include "light_probe/light_probe.h"
#include "message_injector/message_injector.h"
#include "packet_log/packet_log.h"
#include "packet_probe/packet_probe.h"
#include "sender_tracer/sender_tracer.h"
#include "stack_dump/stack_dump.h"
#include "sun_direction/sun_direction.h"
#include "time_of_day/time_of_day.h"
#include "url_mapper/url_mapper.h"

// order matters: the command line is settled first (the program name goes before arguments are supplied), then the
// other features, then diagnostics
static const WSModFeature* const FEATURES[] = {
        &wsmod_args_fixer_feature,
        &wsmod_custom_server_feature,
        &wsmod_url_mapper_feature,
        &wsmod_stack_dump_feature,
        &wsmod_event_tracer_feature,
        &wsmod_sender_tracer_feature,
        &wsmod_packet_probe_feature,
        &wsmod_packet_log_feature,
        &wsmod_message_injector_feature,
        &wsmod_frame_probe_feature,
        &wsmod_light_probe_feature,
        &wsmod_time_of_day_feature,
        &wsmod_sun_direction_feature,
    };

// The sections of a new settings.ini, in groups under banners (startup.c puts the groups of graphics/registry.c and
// performance/registry.c after the server group); DIAGNOSTICS goes into diagnostics.ini instead. Together they hold
// every feature in FEATURES, once.

static const WSModFeature* const SERVER[] = {
        &wsmod_custom_server_feature,
        &wsmod_url_mapper_feature,
        &wsmod_args_fixer_feature,
    };
static const WSModFeature* const DIAGNOSTICS[] = {
        &wsmod_stack_dump_feature,
        &wsmod_event_tracer_feature,
        &wsmod_sender_tracer_feature,
        &wsmod_packet_probe_feature,
        &wsmod_packet_log_feature,
        &wsmod_message_injector_feature,
        &wsmod_frame_probe_feature,
        &wsmod_light_probe_feature,
        &wsmod_time_of_day_feature,
        &wsmod_sun_direction_feature,
    };
static_assert(sizeof SERVER + sizeof DIAGNOSTICS == sizeof FEATURES,
              "SERVER and DIAGNOSTICS must list every feature in FEATURES");

// each group's banner text, which WSMOD_SETTINGS_GROUP writes between two rules
#define SERVER_BANNER \
        "# SERVER: playing on a community server. On by default; the game needs args_fixer to start.\n"
#define DIAGNOSTICS_BANNER \
        "# DIAGNOSTICS: for finding out how the game works. Off by default: leave them off to play.\n"

static const WSModSettingsGroup SERVER_GROUP = WSMOD_SETTINGS_GROUP(SERVER, SERVER_BANNER);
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
const WSModSettingsGroup* wsmod_features_diagnostics_group() {
    return &DIAGNOSTICS_GROUP;
}
