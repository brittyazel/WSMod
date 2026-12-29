// version.h - comparing dotted version numbers ("0.1.10" comes after "0.1.9")
//
// Lives in src/utils/, so it depends on nothing else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_VERSION_COMPARE_H
#define WSMOD_VERSION_COMPARE_H

/// Call to order two version numbers, part by part as whole numbers. A part that is missing counts as 0 (so "0.1" and
/// "0.1.0" are the same, and "" comes before "0.0.1"), and whatever follows a part's digits up to the next dot is
/// ignored ("0.1.10-dev" is "0.1.10").
///
/// @param first   One version.
/// @param second  The other.
/// @return Below 0 if `first` comes before `second`, 0 if they are the same, above 0 if `first` comes after `second`.
[[nodiscard]] int wsmod_version_compare(const char* first, const char* second);

#endif
