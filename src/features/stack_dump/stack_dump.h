// stack_dump - diagnostic: find out where a hung game is stuck
//
// Not a change to the game but a tool for finding the cause of hangs. A background thread waits for the file
// wsmod\dump_stacks to appear (create it by hand while the game is frozen); it then logs every thread's call
// stack to wsmod.log and deletes the file. Nothing is killed or changed.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STACK_DUMP_H
#define WSMOD_STACK_DUMP_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c. It starts watching for the trigger file from the game's main thread,
/// never fails the caller, and logs if the watcher cannot start.
extern const WSModFeature wsmod_stack_dump_feature;

#endif
