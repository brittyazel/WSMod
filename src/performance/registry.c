// registry.c - the list of shipped performance features
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "registry.h"

#include "job_signals/job_signals.h"
#include "job_workers/job_workers.h"
#include "occlusion_cull/occlusion_cull.h"
#include "parallel_draws/parallel_draws.h"
#include "parallel_poses/parallel_poses.h"
#include "parallel_sorts/parallel_sorts.h"
#include "texture_jobs/texture_jobs.h"

// the order they run in: job_workers first, as it says how many workers the job system gets, which the others'
// `auto` thread counts follow (wsmod_job_system_workers); parallel_sorts after parallel_draws, so at the render
// queue's sort (game/render_sort, handlers in the order registered) parallel_draws decides first which recorded pass
// stays unsorted
static const WSModFeature* const FEATURES[] = {
        &wsmod_job_workers_feature,
        &wsmod_parallel_draws_feature,
        &wsmod_parallel_poses_feature,
        &wsmod_occlusion_cull_feature,
        &wsmod_parallel_sorts_feature,
        &wsmod_job_signals_feature,
        &wsmod_texture_jobs_feature,
    };

// The sections of a new settings.ini under the PERFORMANCE banner.
static const WSModFeature* const SETTINGS_ORDER[] = {
        &wsmod_job_workers_feature,
        &wsmod_parallel_draws_feature,
        &wsmod_parallel_poses_feature,
        &wsmod_occlusion_cull_feature,
        &wsmod_parallel_sorts_feature,
        &wsmod_job_signals_feature,
        &wsmod_texture_jobs_feature,
    };
static_assert(sizeof SETTINGS_ORDER == sizeof FEATURES, "SETTINGS_ORDER must list every feature in FEATURES");

// the group's banner text, which WSMOD_SETTINGS_GROUP writes between two rules
#define PERFORMANCE_BANNER \
        "# PERFORMANCE: a higher frame rate. On by default, except what is still experimental.\n"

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
