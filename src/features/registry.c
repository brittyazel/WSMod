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
    };

/// Returns the static list.
const WSModFeature* const* wsmod_registry_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}
