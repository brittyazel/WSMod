// numbers - the smaller and the larger of two numbers, for code that runs very often
//
// fminf and fmaxf have rules of their own for what is not a number, so the compiler leaves them to the C library: in
// the DLL each is a call into ucrtbase.dll. These are one instruction. Lives in src/utils/, so it depends on nothing
// else in the project.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_NUMBERS_H
#define WSMOD_NUMBERS_H

/// The smaller of two numbers.
///
/// @param first   The one.
/// @param second  The other; it is what comes out if either is not a number.
/// @return It.
static inline float wsmod_smaller(const float first, const float second) {
    return first < second ? first : second;
}

/// The larger of two numbers.
///
/// @param first   The one.
/// @param second  The other; it is what comes out if either is not a number.
/// @return It.
static inline float wsmod_larger(const float first, const float second) {
    return first > second ? first : second;
}

#endif
