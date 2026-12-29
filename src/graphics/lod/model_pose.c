// model_pose.c - see model_pose.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "model_pose.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

// The file's head: its bones, the table by which parts number them, and the box. Lists are counted from its end.
static constexpr size_t HEAD_BYTES = 0x630;
static constexpr size_t BONES_AT = 0x180;
static constexpr size_t NUMBERS_AT = 0x1b0;
static constexpr size_t BOX_MIN = 0x410;
static constexpr size_t BOX_MAX = 0x420;

/// A bone's record: the bone it hangs on (16 bits, below 0: none), its tracks, and the way from the model to it. Each
/// track has how many keys there are, and where their times and values are, counted from the records' end.
static constexpr size_t BONE_BYTES = 0x160;
static constexpr size_t BONE_HANGS_ON = 0x04;
static constexpr size_t BONE_TRACKS = 0x10;
static constexpr size_t BONE_TO_IT = 0x110;
static constexpr size_t TRACK_BYTES = 0x18;
static constexpr size_t TRACK_VALUES = 0x10;
/// Which tracks are what: three of sizes, two of turns, and one of the place.
static constexpr size_t TRACK_TURN = 3 + 1;
static constexpr size_t TRACK_PLACE = 6;
static constexpr float TURN_UNITS = 16383.0f;
/// More bones than any model has.
static constexpr uint64_t MOST_BONES = 1024;

/// A part's: its first point and how many, and where its bones begin in the table.
static constexpr size_t PART_POINT = 0x04;
static constexpr size_t PART_POINTS = 0x0c;
static constexpr size_t PART_BONES = 0x10;

/// Points fill a box if all its sides together are off by less than this share of its largest measure.
static constexpr float FILLS = 0.1f;
/// A shape that is so many times larger than its box is not right.
static constexpr float MOST_TIMES_LARGER = 1.5f;

/// A way from one place to another: a row for each axis and one for the middle; a place is a row before it.
typedef struct {
    float rows[4][3];
} Way;

/// Puts one way after another.
///
/// @param first  The one.
/// @param then   The other.
/// @return Both.
static Way way_after(const Way* first, const Way* then) {
    Way both;
    for (size_t row = 0; row < 4; row++) {
        for (size_t column = 0; column < 3; column++) {
            both.rows[row][column] = row == 3 ? then->rows[3][column] : 0.0f;
            for (size_t i = 0; i < 3; i++) {
                both.rows[row][column] += first->rows[row][i] * then->rows[i][column];
            }
        }
    }
    return both;
}

/// The way of a turn.
///
/// @param turn  It, a quaternion.
/// @return It.
static Way way_of_turn(const float turn[4]) {
    const float length = turn[0] * turn[0] + turn[1] * turn[1] + turn[2] * turn[2] + turn[3] * turn[3];
    const float scale = length > 1e-6f ? 2.0f / length : 0.0f;
    const Way way = {
            .rows = {
                {
                    1.0f - scale * (turn[1] * turn[1] + turn[2] * turn[2]),
                    scale * (turn[0] * turn[1] + turn[2] * turn[3]),
                    scale * (turn[0] * turn[2] - turn[1] * turn[3])
                },
                {
                    scale * (turn[0] * turn[1] - turn[2] * turn[3]),
                    1.0f - scale * (turn[0] * turn[0] + turn[2] * turn[2]),
                    scale * (turn[1] * turn[2] + turn[0] * turn[3])
                },
                {
                    scale * (turn[0] * turn[2] + turn[1] * turn[3]), scale * (turn[1] * turn[2] - turn[0] * turn[3]),
                    1.0f - scale * (turn[0] * turn[0] + turn[1] * turn[1])
                },
            },
        };
    return way;
}

/// Reads the first value of a bone's track: how it is while nothing moves.
///
/// @param file    The file.
/// @param bone    The bone's record.
/// @param track   Which track.
/// @param values  What the values' places are counted from.
/// @param out     Receives it, unless the track has none.
/// @param size    How many bytes it has.
/// @return False if it has none.
static bool first_value(const WSModModelFile* file, const uint64_t bone, const size_t track, const uint64_t values,
                        void* out, const size_t size) {
    uint64_t count = 0;
    uint64_t at = 0;
    const uint64_t record = bone + BONE_TRACKS + track * TRACK_BYTES;
    return wsmod_file_copy(file, record, &count, sizeof count) && count > 0 &&
        wsmod_file_copy(file, record + TRACK_VALUES, &at, sizeof at) && at < file->size &&
        wsmod_file_copy(file, values + at, out, size);
}

/// Works out how a bone stands on the one it hangs on.
///
/// @param file    The file.
/// @param bone    Its record.
/// @param values  What its values' places are counted from.
/// @return The way from it to that.
static Way way_of_bone(const WSModModelFile* file, const uint64_t bone, const uint64_t values) {
    Way way = {.rows = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
    for (size_t track = 0; track < TRACK_PLACE; track++) {
        Way step = {.rows = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}};
        uint16_t sizes[3];
        int16_t turn[4];
        if (track < TRACK_TURN && first_value(file, bone, track, values, sizes, sizeof sizes)) {
            for (size_t i = 0; i < 3; i++) {
                step.rows[i][i] = wsmod_whole_float(sizes[i]);
            }
        }
        if (track >= TRACK_TURN && first_value(file, bone, track, values, turn, sizeof turn)) {
            float quaternion[4];
            for (size_t i = 0; i < 4; i++) {
                quaternion[i] = (float)turn[i] / TURN_UNITS;
            }
            step = way_of_turn(quaternion);
        }
        way = way_after(&way, &step);
    }
    (void)first_value(file, bone, TRACK_PLACE, values, way.rows[3], sizeof way.rows[3]);
    return way;
}

/// Reads all bones.
///
/// @param file   The file.
/// @param bones  Their records.
/// @param moves  Receives for each the way of the points fastened to it alone, from where they are stored.
/// @param stand  Room for as many.
static void read_bones(const WSModModelFile* file, const WSModFileList* bones, Way* moves, Way* stand) {
    const uint64_t values = wsmod_file_after(bones, BONE_BYTES);
    for (uint64_t i = 0; i < bones->count; i++) {
        const uint64_t bone = bones->at + i * BONE_BYTES;
        int16_t hangs_on;
        float to_it[4][4];
        (void)wsmod_file_copy(file, bone + BONE_HANGS_ON, &hangs_on, sizeof hangs_on);
        (void)wsmod_file_copy(file, bone + BONE_TO_IT, to_it, sizeof to_it);
        stand[i] = way_of_bone(file, bone, values);
        if (hangs_on >= 0 && (uint64_t)hangs_on < i) {
            stand[i] = way_after(&stand[i], &stand[hangs_on]);
        }
        Way way;
        for (size_t row = 0; row < 4; row++) {
            memcpy(way.rows[row], to_it[row], sizeof way.rows[row]);
        }
        moves[i] = way_after(&way, &stand[i]);
    }
}

/// Moves a point.
///
/// @param file      The file.
/// @param fastened  Where to find what.
/// @param number    The point.
/// @param numbers   The table of bones.
/// @param first     Where its part's begin in it.
/// @param moves     The bones' ways.
/// @param bones     How many there are.
/// @param place     Its place; receives the new one.
static void move_point(const WSModModelFile* file, const WSModFastened* fastened, const uint64_t number,
                       const WSModFileList* numbers, const uint64_t first, const Way* moves, const uint64_t bones,
                       float place[3]) {
    const uint64_t at = fastened->points_at + number * fastened->stride;
    uint8_t of[4] = {};
    uint8_t shares[4] = {255};
    (void)wsmod_file_copy(file, at + fastened->bones_in, of, sizeof of);
    if (fastened->has_shares) {
        (void)wsmod_file_copy(file, at + fastened->shares_in, shares, sizeof shares);
    }
    const float all = (float)(shares[0] + shares[1] + shares[2] + shares[3]);
    float moved[3] = {};
    for (size_t i = 0; i < 4 && all > 0.0f; i++) {
        uint16_t bone = 0;
        if (first + of[i] < numbers->count) {
            (void)wsmod_file_copy(file, numbers->at + (first + of[i]) * sizeof bone, &bone, sizeof bone);
        }
        const Way* way = &moves[bone < bones ? bone : 0];
        for (size_t axis = 0; axis < 3 && shares[i] > 0; axis++) {
            const float there = place[0] * way->rows[0][axis] + place[1] * way->rows[1][axis] +
                place[2] * way->rows[2][axis] + way->rows[3][axis];
            moved[axis] += (float)shares[i] / all * there;
        }
    }
    if (all > 0.0f) {
        memcpy(place, moved, sizeof moved);
    }
}

/// Reads the box in the file's head.
///
/// @param file  The file.
/// @param box   Receives its smallest corner and its largest.
/// @return False if there is none.
static bool read_box(const WSModModelFile* file, float box[2][3]) {
    if (!wsmod_file_copy(file, BOX_MIN, box[0], sizeof box[0]) ||
        !wsmod_file_copy(file, BOX_MAX, box[1], sizeof box[1])) {
        return false;
    }
    return box[1][0] > box[0][0] || box[1][1] > box[0][1] || box[1][2] > box[0][2];
}

/// How far points are from filling a box.
///
/// @param box     Its smallest corner and its largest.
/// @param points  The points.
/// @param count   How many.
/// @return How far its sides are off together, as a share of its largest measure.
static float off_box(const float box[2][3], const WSModModelPoint* points, const uint32_t count) {
    float off = 0.0f;
    float largest = 0.0f;
    for (size_t axis = 0; axis < 3; axis++) {
        float min = INFINITY;
        float max = -INFINITY;
        for (uint32_t i = 0; i < count; i++) {
            min = points[i].place[axis] < min ? points[i].place[axis] : min;
            max = points[i].place[axis] > max ? points[i].place[axis] : max;
        }
        off += fabsf(min - box[0][axis]) + fabsf(max - box[1][axis]);
        largest = fmaxf(largest, box[1][axis] - box[0][axis]);
    }
    return off / largest;
}

/// On a copy, so that a model that fits less well then stays as it is.
void wsmod_model_pose(const WSModModelFile* file, const WSModFastened* fastened, WSModModelShape* shape) {
    float box[2][3];
    WSModFileList bones;
    WSModFileList numbers;
    if (!read_box(file, box)) {
        return;
    }
    const float off = off_box(box, shape->points, shape->point_count);
    if (off <= FILLS) {
        return;
    }
    if (!wsmod_file_list(file, BONES_AT, HEAD_BYTES, BONE_BYTES, &bones) || bones.count == 0 ||
        bones.count > MOST_BONES) {
        return;
    }
    if (!wsmod_file_list(file, NUMBERS_AT, HEAD_BYTES, sizeof(uint16_t), &numbers)) {
        return;
    }
    Way* moves = calloc(bones.count, sizeof *moves);
    Way* stand = calloc(bones.count, sizeof *stand);
    WSModModelPoint* points = malloc(shape->point_count * sizeof *points);
    if (moves && stand && points) {
        read_bones(file, &bones, moves, stand);
        memcpy(points, shape->points, shape->point_count * sizeof *points);
        for (uint64_t i = 0; i < fastened->parts.count; i++) {
            const uint64_t part = fastened->parts.at + i * fastened->part_bytes;
            uint32_t first;
            uint32_t count;
            uint16_t first_bone;
            (void)wsmod_file_copy(file, part + PART_POINT, &first, sizeof first);
            (void)wsmod_file_copy(file, part + PART_POINTS, &count, sizeof count);
            (void)wsmod_file_copy(file, part + PART_BONES, &first_bone, sizeof first_bone);
            for (uint64_t k = first; k < (uint64_t)first + count && k < shape->point_count; k++) {
                memcpy(points[k].place, shape->points[k].place, sizeof points[k].place); // parts can share some
                move_point(file, fastened, k, &numbers, first_bone, moves, bones.count, points[k].place);
            }
        }
        if (off_box(box, points, shape->point_count) < off) {
            memcpy(shape->points, points, shape->point_count * sizeof *points);
        }
    }
    free(moves);
    free(stand);
    free(points);
}

/// By the ways across both.
bool wsmod_model_in_box(const WSModModelFile* file, const WSModModelShape* shape) {
    float box[2][3];
    if (!read_box(file, box)) {
        return true;
    }
    float across = 0.0f;
    float allowed = 0.0f;
    for (size_t axis = 0; axis < 3; axis++) {
        across += (shape->max[axis] - shape->min[axis]) * (shape->max[axis] - shape->min[axis]);
        allowed += (box[1][axis] - box[0][axis]) * (box[1][axis] - box[0][axis]);
    }
    return across <= allowed * MOST_TIMES_LARGER * MOST_TIMES_LARGER;
}
