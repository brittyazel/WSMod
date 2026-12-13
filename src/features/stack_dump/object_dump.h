// object_dump - what a stuck thread's registers point to
//
// Part of the stack_dump feature: logs the objects the saved registers of a stack frame point to. Meant to be
// given to wsmod_stack_log_all_threads as its per-frame callback.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_OBJECT_DUMP_H
#define WSMOD_OBJECT_DUMP_H

#include "../../platform/stack_trace.h"

/// Call once per frame of a thread, innermost first (frame 0 starts a new thread), to log the objects the
/// frame's saved registers point to. It has the shape wsmod_stack_log_all_threads expects.
///
/// @param frame      Index of the frame in the thread's stack, 0 being the innermost.
/// @param registers  The frame's saved register values.
void wsmod_object_dump_frame(int frame, const WSModFrameRegisters* registers);

#endif
