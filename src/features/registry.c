// registry.c - the list of shipped features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "args_fixer/args_fixer.h"
#include "custom_server/custom_server.h"
#include "event_tracer/event_tracer.h"
#include "frame_probe/frame_probe.h"
#include "ssao/ssao.h"
#include "message_injector/message_injector.h"
#include "packet_log/packet_log.h"
#include "packet_probe/packet_probe.h"
#include "sender_tracer/sender_tracer.h"
#include "shadows/shadows.h"
#include "stack_dump/stack_dump.h"
#include "terrain_fine_detail/terrain_fine_detail.h"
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
        &wsmod_event_tracer_feature,
        &wsmod_sender_tracer_feature,
        &wsmod_packet_probe_feature,
        &wsmod_packet_log_feature,
        &wsmod_message_injector_feature,
        &wsmod_frame_probe_feature,
        &wsmod_ssao_feature,
        &wsmod_shadows_feature,
        &wsmod_terrain_fine_detail_feature,
    };

// the order of the sections in a new settings.ini: the settings players change most first, then the rest in the
// order they run. It holds every feature in FEATURES, once.
static const WSModFeature* const SETTINGS_ORDER[] = {
        &wsmod_custom_server_feature,
        &wsmod_url_mapper_feature,
        &wsmod_shadows_feature,
        &wsmod_ssao_feature,
        &wsmod_terrain_fine_detail_feature,
        &wsmod_args_fixer_feature,
        &wsmod_winhttp_timeout_feature,
        &wsmod_stack_dump_feature,
        &wsmod_event_tracer_feature,
        &wsmod_sender_tracer_feature,
        &wsmod_packet_probe_feature,
        &wsmod_packet_log_feature,
        &wsmod_message_injector_feature,
        &wsmod_frame_probe_feature,
    };
static_assert(sizeof SETTINGS_ORDER == sizeof FEATURES, "SETTINGS_ORDER must list every feature in FEATURES");

/// Returns the static list.
const WSModFeature* const* wsmod_registry_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}

/// Returns the static list in settings.ini's order.
const WSModFeature* const* wsmod_registry_settings_list(size_t* count) {
    *count = sizeof SETTINGS_ORDER / sizeof SETTINGS_ORDER[0];
    return SETTINGS_ORDER;
}
