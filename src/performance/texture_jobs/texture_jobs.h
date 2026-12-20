// texture_jobs - the texture loader's jobs, run on threads of WSMod's own without the game's job-system lock
//
// Every texture the game loads is a chain of five small jobs: the header's read, the header job (FUN_1402af030), the
// data's read, the decode job (FUN_1402affc0), and the making of the D3D texture on the renderer's loading thread. Each
// takes the job system's one global lock several times, which every thread of the game shares, so the burst of loads
// when the player first runs into a place crowds it (docs/first-visit-stutter.md, docs/texture-jobs-design.md).
//
// This hands the texture loader light jobs (light_job) instead of the game's: they answer the calls the game's code
// makes on its jobs, and are tracked with atomics. Hooks (build 16042, each checked against the bytes it has):
//   FUN_1402aee80   the loader's header read (slot 3): marks the thread as in the texture loader while it runs
//   FUN_14019e010   makes an object job: light for a texture's making (work class C_140b61fd8), and for a file read
//                   (work class C_140b5ff20) made in the texture loader
//   FUN_14019dca0   makes a function job: light for the header and decode jobs when what they depend on is light
//   FUN_14019e200   reports a job's result: a light job's goes to it
//   FUN_1402aebb0   the loader's start, and FUN_1402b1ae0, its readiness check: with start_loads_off_main, the start
//                   runs on a thread of WSMod's and the check waits for it where it may (load_starts)
// A light function job runs on the pool with the job-system thread record the game's work expects (its current job
// at +0x08, so the work finds the read it depended on); file reads still run on the stream's queue and the asset
// threads, and a texture's making on the renderer's loading thread: only their jobs change.
//
// A job the game makes that would depend on a light job cannot exist (the game's lists would never hear it was done),
// so a header or decode job whose read is light is always made light, or fails like a failed schedule (the loader then
// gives up that texture) if it cannot be.
//
// Off by default: experimental. Turning it off takes a restart: jobs made light stay light.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_TEXTURE_JOBS_H
#define WSMOD_TEXTURE_JOBS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_texture_jobs_feature;

#endif
