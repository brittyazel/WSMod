// stand_in_log - wsmod_log for the tests of modules that log: keeps the lines for the test to look at
//
// Linked, it takes the place of platform/log. Any thread may log.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_STAND_IN_LOG_H
#define WSMOD_STAND_IN_LOG_H

/// Call to look for something in what was logged. Not while another thread logs.
///
/// @return All lines since the start or the last clear, each with its end; those past 8 KB are missing.
[[nodiscard]] const char* stand_in_log_all();

/// Call to look at the last line only. Not while another thread logs.
///
/// @return It, without an end; empty if there was none since the last clear.
[[nodiscard]] const char* stand_in_log_last();

/// Call to learn how many lines were logged.
///
/// @return How many since the start or the last clear.
[[nodiscard]] int stand_in_log_count();

/// Call to forget all lines so far.
void stand_in_log_clear();

#endif
