// job_signals - the job system's jobs, without a system event each
//
// Every job of the game's job system has an event for those who wait until it is done. It is made with the job
// (CreateEventW) and closed with it, and signalled when the job is done (SetEvent, in FUN_1401c6280), while the worker
// holds the job system's one lock, which every thread of the game takes. Most jobs nobody waits for: 80% of the signals
// had no thread waiting (2026-12-19). Under Wine making an event takes about 11 us, its first signal 13 and closing
// it 11, as each is a call to another process (measured 2026-12-27, with ntsync).
//
// So a job's event gets nothing of the system's behind it. Its state is kept in the 4 unused bytes of the event object
// (signal_gate), and a thread that waits sleeps on those (address_wait). The job is still marked done and signalled
// together, under the lock: only what a signal costs changes, never when it comes. Moving it out of the lock hung the
// game, as jobs are used again.
//
// Hooks (build 16042), each checked against the bytes this build has:
//   FUN_1401a1070  makes an event (class C_140b5e790, the only maker of the class): one asked for by the job
//                  constructor FUN_1401c5c80 (return address 0x1c5d4c) is made here, with a gate and no handle, which
//                  the event's release allows for; any other event is the game's, and its word is cleared so that it
//                  never reads as a gate
//   FUN_1401a0020, FUN_1401a0030, FUN_1401a0040  the class's set, reset and wait (slots 2-4, the only code that uses
//                  the event's handle): a gate answers itself, any other event goes to the game
//
// Experimental, on by default. While the file wsmod\job_signals_off is there, new jobs get a system event as the game
// makes it, and it is used in the game's way; those made before keep what they have.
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
