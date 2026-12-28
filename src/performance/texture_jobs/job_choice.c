// job_choice.c - which jobs are made light (see job_choice.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "job_choice.h"

/// Goes by the dependency, and by the switch where there is none.
WSModJobChoice wsmod_job_choice(const WSModJobDependency dependency, const bool known, const bool off) {
    if (dependency == WSMOD_DEPENDS_ON_LIGHT) {
        return known ? WSMOD_JOB_LIGHT : WSMOD_JOB_REFUSED;
    }
    if (dependency == WSMOD_DEPENDS_ON_NOTHING && known && !off) {
        return WSMOD_JOB_LIGHT;
    }
    return WSMOD_JOB_GAMES;
}
