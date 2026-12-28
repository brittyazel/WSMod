// job_choice - whether a job the game asks for is made light, is the game's own, or is not made at all
//
// A light job may depend only on a light one, and a job of the game's never may: the game's lists would not hear that
// it is done. So what a job depends on decides first, and the off switch only where a job depends on nothing: a part of
// a load begun light goes on light, and the next part that depends on nothing is the game's. Pure C (host-testable).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_JOB_CHOICE_H
#define WSMOD_TEXTURE_JOBS_JOB_CHOICE_H

/// What a job is to depend on.
typedef enum {
    WSMOD_DEPENDS_ON_NOTHING,
    WSMOD_DEPENDS_ON_LIGHT, ///< a light job
    WSMOD_DEPENDS_ON_GAMES, ///< a job of the game's
} WSModJobDependency;

/// What to make.
typedef enum {
    WSMOD_JOB_GAMES, ///< the game's own job
    WSMOD_JOB_LIGHT, ///< a light job
    WSMOD_JOB_REFUSED, ///< none: it fails like a schedule of the game's that fails
} WSModJobChoice;

/// Call for each job the game asks for.
///
/// @param dependency  What it depends on.
/// @param known       It is one of a texture load's jobs, which can be light.
/// @param off         The off switch is on: what can be the game's is.
/// @return What to make.
[[nodiscard]] WSModJobChoice wsmod_job_choice(WSModJobDependency dependency, bool known, bool off);

#endif
