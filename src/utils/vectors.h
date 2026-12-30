// vectors - arithmetic with vectors of three numbers
//
// Lives in src/utils/, so it depends on nothing else in the project. In the header, as it runs for every corner and
// plant: a call costs more than the work.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_VECTORS_H
#define WSMOD_VECTORS_H

#include <math.h>

/// The dot product.
///
/// @param first   One vector.
/// @param second  The other.
/// @return It.
[[nodiscard]] static inline float wsmod_vector_dot(const float first[3], const float second[3]) {
    return first[0] * second[0] + first[1] * second[1] + first[2] * second[2];
}

/// The cross product.
///
/// @param first   One vector.
/// @param second  The other.
/// @param out     Receives `first` x `second`; neither of the two.
static inline void wsmod_vector_cross(const float first[3], const float second[3], float out[3]) {
    out[0] = first[1] * second[2] - first[2] * second[1];
    out[1] = first[2] * second[0] - first[0] * second[2];
    out[2] = first[0] * second[1] - first[1] * second[0];
}

/// How long a vector is.
///
/// @param vector  The vector.
/// @return Its length.
[[nodiscard]] static inline float wsmod_vector_length(const float vector[3]) {
    return sqrtf(vector[0] * vector[0] + vector[1] * vector[1] + vector[2] * vector[2]);
}

/// How far two places are from each other.
///
/// @param first   One.
/// @param second  The other.
/// @return The distance.
[[nodiscard]] static inline float wsmod_vector_distance(const float first[3], const float second[3]) {
    const float between[3] = {first[0] - second[0], first[1] - second[1], first[2] - second[2]};
    return wsmod_vector_length(between);
}

#endif
