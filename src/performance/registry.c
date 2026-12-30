// registry.c - the list of shipped performance features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "bone_matrices/bone_matrices.h"
#include "job_signals/job_signals.h"
#include "job_workers/job_workers.h"
#include "occlusion_cull/occlusion_cull.h"
#include "parallel_draws/parallel_draws.h"
#include "pose_cull/pose_cull.h"
#include "script_checks/script_checks.h"
#include "sky_reflections/sky_reflections.h"
#include "texture_jobs/texture_jobs.h"

// the order they run in: job_workers first, as it says how many workers the job system gets, which the others'
// `auto` thread counts follow (wsmod_job_system_workers)
static const WSModFeature* const FEATURES[] = {
        &wsmod_job_workers_feature,
        &wsmod_parallel_draws_feature,
        &wsmod_pose_cull_feature,
        &wsmod_occlusion_cull_feature,
        &wsmod_job_signals_feature,
        &wsmod_texture_jobs_feature,
        &wsmod_script_checks_feature,
        &wsmod_bone_matrices_feature,
        &wsmod_sky_reflections_feature,
    };

// The sections of a new settings.ini under the PERFORMANCE banner.
static const WSModFeature* const SETTINGS_ORDER[] = {
        &wsmod_job_workers_feature,
        &wsmod_parallel_draws_feature,
        &wsmod_pose_cull_feature,
        &wsmod_occlusion_cull_feature,
        &wsmod_job_signals_feature,
        &wsmod_texture_jobs_feature,
        &wsmod_script_checks_feature,
        &wsmod_bone_matrices_feature,
        &wsmod_sky_reflections_feature,
    };
static_assert(sizeof SETTINGS_ORDER == sizeof FEATURES, "SETTINGS_ORDER must list every feature in FEATURES");

// the group's banner text, which WSMOD_SETTINGS_GROUP writes between two rules
#define PERFORMANCE_BANNER \
        "# PERFORMANCE: a higher frame rate. On by default; set enabled = no to turn one off.\n"

static const WSModSettingsGroup GROUP = WSMOD_SETTINGS_GROUP(SETTINGS_ORDER, PERFORMANCE_BANNER);

/// Returns the static list.
const WSModFeature* const* wsmod_performance_list(size_t* count) {
    *count = sizeof FEATURES / sizeof FEATURES[0];
    return FEATURES;
}

/// Returns the static group.
const WSModSettingsGroup* wsmod_performance_settings_group() {
    return &GROUP;
}
