// job_signals - the job system's done signals, skipped when no thread waits for them
//
// When a job of the game's job system finishes, the worker marks it done and signals its done event (SetEvent,
// FUN_1401c6280) while it holds the job system's one global lock, which every thread of the game takes. Measured
// 2026-12-19 under Wine: 80% of those signals have no thread waiting, and each of those costs ~20 us (a signal with a
// waiter ~2 us), 50-270 ms of lock time a second, most of the time the lock is held. (Likely why: Wine looks a handle
// up in its server the first time it is used, and a job's event that nobody waited on has not been looked up yet.)
//
// This gives each job's done event a gate (signal_gate): 32 bits in the event object's unused padding (+0x0c) with
// a flag, the number of threads waiting on the real event, and whether the real event was ever signalled. A signal
// sets the flag and calls SetEvent only when a thread is waiting; a wait registers first, then answers from the flag
// or waits on the real event. The job is still marked done and signalled together under the lock: only what a
// signal costs changes, never when it happens (moving the signal out of the lock hung the game: jobs are reused).
//
// Hooks (build 16042), each checked against the bytes this build has:
//   FUN_1401a1070  makes an event (class C_140b5e790, the only maker of the class): an event made by the job
//                  constructor FUN_1401c5c80 (return address 0x1c5d4c; manual reset, not signalled, no name) is
//                  gated, every other event's word is cleared so it never reads as a gate
//   FUN_1401a0020, FUN_1401a0030, FUN_1401a0040  the class's set, reset and wait (slots 2-4, the only code that
//                  touches the event's handle): a gated event goes through its gate, any other straight to the game
//
// Off by default: experimental. Turning it off takes a restart, since events gated at start-up stay gated. While the
// file wsmod\job_signals_off is there, every signal goes to the system's event again, as the game does (the gates are
// still kept), to compare.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_JOB_SIGNALS_H
#define WSMOD_JOB_SIGNALS_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. If the game's code is not the build it knows, it logs that and the game
/// runs as before.
extern const WSModFeature wsmod_job_signals_feature;

#endif
