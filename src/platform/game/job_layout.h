// job_layout - the game's job system: where what is in it, and the lock it and the renderer take
//
// For the features that work on the job system or take the game's lock: what they need of the game's code (build 16042),
// written down once. Each checks the functions' first bytes itself, before it changes anything.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_JOB_LAYOUT_H
#define WSMOD_GAME_JOB_LAYOUT_H

#include <stddef.h>
#include <stdint.h>

/// PTR_140c63758: the job system.
constexpr uint32_t WSMOD_JOB_SYSTEM_POINTER_RVA = 0xc63758;
/// Where it has the index of the thread-local slot of each thread's record (a DWORD).
constexpr size_t WSMOD_JOB_SYSTEM_TLS_SLOT = 0x04;

/// Where a job has its state (an int): 2 queued, 3 running, 4 done.
constexpr size_t WSMOD_JOB_STATE = 0x28;
constexpr int WSMOD_JOB_QUEUED = 2;
constexpr int WSMOD_JOB_DONE = 4;

/// FUN_14003d8f0: takes the game's re-entrant lock.
///
/// @param holder  Receives what WSModGameUnlock is given.
/// @param lock    The lock.
/// @return `holder`.
typedef void* WSModGameLock(void** holder, void* lock);
constexpr uint32_t WSMOD_GAME_LOCK_RVA = 0x3d8f0;
constexpr uint8_t WSMOD_GAME_LOCK_BYTES[] = {
        0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xda, 0x48, 0x8b, 0xf9,
    };

/// FUN_14003d880: releases it.
///
/// @param holder  What the lock was taken with.
typedef void WSModGameUnlock(void** holder);
constexpr uint32_t WSMOD_GAME_UNLOCK_RVA = 0x3d880;
constexpr uint8_t WSMOD_GAME_UNLOCK_BYTES[] = {
        0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0x19, 0x48, 0x8b, 0x43, 0x08, 0x48, 0x83, 0xf8,
    };

#endif
