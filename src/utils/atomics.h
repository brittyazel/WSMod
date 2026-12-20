// atomics.h - small operations on C11 atomics that stdatomic.h lacks
//
// A maximum kept in an atomic, raised by several threads at once (a debug log's longest wait, say): a compare-exchange
// loop, so no larger value is lost. Lives in src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_ATOMICS_H
#define WSMOD_ATOMICS_H

#include <stdatomic.h>
#include <stdint.h>

/// Call from any thread to keep the largest value seen in `maximum` (relaxed order: for counts, not to publish data).
///
/// @param maximum  The maximum so far.
/// @param value    A new value; it replaces the maximum if larger.
void wsmod_atomics_raise_i64(atomic_llong* maximum, int64_t value);

/// Call from any thread to keep the largest value seen in `maximum` (relaxed order: for counts, not to publish data).
///
/// @param maximum  The maximum so far.
/// @param value    A new value; it replaces the maximum if larger.
void wsmod_atomics_raise_u32(atomic_uint* maximum, uint32_t value);

#endif
