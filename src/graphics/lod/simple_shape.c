// simple_shape.c - see simple_shape.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "simple_shape.h"

#include "../../utils/numbers.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// Along how many steps of each side a triangle's color is looked up if it is as large as those of the simple shape
/// are on average; smaller ones in fewer, as many of them become one, and in so many at least.
static constexpr float COLOR_STEPS = 12.0f;
static constexpr float LEAST_COLOR_STEPS = 3.0f;
/// How much more than the surface an open edge counts: it is part of the outline.
static constexpr double EDGE_COUNTS = 2.0;
/// What has less than this share of the model's height or width left looks like something else: it was all thin pieces.
static constexpr float LEAST_SIZE = 0.8f;
/// What has less than this share of the model's surface left has lost boards and rails, and is better made finer.
static constexpr double LEAST_SURFACE = 0.65;
/// The end of a list of corners.
static constexpr int32_t NONE = -1;

/// How far a place is from some planes: the sum of the squares, in the ten numbers of a symmetric matrix.
typedef struct {
    double numbers[10];
} Planes;

/// A point.
typedef struct {
    Planes planes; ///< Of the triangles it had.
    float place[3];
    float color[3]; ///< Times weight.
    float glow[3]; ///< The same.
    float weight;
    int32_t first; ///< The first of the corners that lie on it: three for each triangle.
    uint32_t changes; ///< Counts them: what was worked out before the last is out of date.
    uint32_t round; ///< The last in which it was made a pair with another (consider_around).
    bool gone; ///< It was drawn into another.
} Point;

/// Two points that can be drawn together.
typedef struct {
    double cost;
    int32_t from;
    int32_t into;
    uint32_t from_changes; ///< What `changes` were when it was worked out.
    uint32_t into_changes;
    float place[3]; ///< Where to.
} Pair;

/// Everything there is while a shape is worked on.
typedef struct {
    Point* points;
    int32_t (*triangles)[3];
    int32_t* next; ///< For each corner the next on the same point.
    bool* dead; ///< Triangles that have no surface any more.
    bool* both_sides; ///< Those that were there once for each side.
    int32_t point_count;
    uint32_t round; ///< Counts the points whose pairs were looked for.
    int32_t count; ///< Of triangles.
    int32_t living;
    double surface; ///< Of all triangles as they were.
    Pair* pairs; ///< A heap: the first costs least.
    size_t pair_count;
    size_t pair_room;
    bool failed; ///< There was no memory.
} Work;

/// Takes one place from another.
///
/// @param first   The one.
/// @param second  The other.
/// @param out     Receives the way from `second` to `first`.
static void way(const float first[3], const float second[3], double out[3]) {
    for (size_t i = 0; i < 3; i++) {
        out[i] = (double)first[i] - (double)second[i];
    }
}

/// Works out which way is square to two others.
///
/// @param first   The one.
/// @param second  The other.
/// @param out     Receives it, 1 long, or 0 if they go the same way.
/// @return The size of the surface between them.
static double square_to(const double first[3], const double second[3], double out[3]) {
    out[0] = first[1] * second[2] - first[2] * second[1];
    out[1] = first[2] * second[0] - first[0] * second[2];
    out[2] = first[0] * second[1] - first[1] * second[0];
    const double length = sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
    for (size_t i = 0; i < 3 && length > 0.0; i++) {
        out[i] /= length;
    }
    return length;
}

/// Works out which way a triangle faces.
///
/// @param corner_one    Its corners.
/// @param corner_two    The same.
/// @param corner_three  The same.
/// @param normal        Receives it.
/// @return Twice its surface.
static double faces(const float corner_one[3], const float corner_two[3], const float corner_three[3],
                    double normal[3]) {
    double first[3];
    double second[3];
    way(corner_two, corner_one, first);
    way(corner_three, corner_one, second);
    return square_to(first, second, normal);
}

/// Adds a plane.
///
/// @param planes  To these.
/// @param normal  Which way it faces.
/// @param on      A place on it.
/// @param weight  How much it counts.
static void add_plane(Planes* planes, const double normal[3], const float on[3], const double weight) {
    const double plane[4] = {
            normal[0], normal[1], normal[2],
            -(normal[0] * (double)on[0] + normal[1] * (double)on[1] + normal[2] * (double)on[2]),
        };
    size_t k = 0;
    for (size_t i = 0; i < 4; i++) {
        for (size_t j = i; j < 4; j++) {
            planes->numbers[k] += weight * plane[i] * plane[j];
            k++;
        }
    }
}

/// How far a place is from planes.
///
/// @param planes  Them.
/// @param place   It.
/// @return The sum of the squares.
static double distance_to(const Planes* planes, const float place[3]) {
    const double* numbers = planes->numbers;
    const double x = (double)place[0];
    const double y = (double)place[1];
    const double z = (double)place[2];
    return numbers[0] * x * x + numbers[4] * y * y + numbers[7] * z * z + numbers[9] +
        2.0 * (numbers[1] * x * y + numbers[2] * x * z + numbers[3] * x + numbers[5] * y * z + numbers[6] * y +
            numbers[8] * z);
}

/// Finds the place that is nearest to planes.
///
/// @param planes  Them.
/// @param place   Receives it.
/// @return False if there is no one such place.
static bool nearest_place(const Planes* planes, float place[3]) {
    const double* numbers = planes->numbers;
    // the matrix's minors: n is xx xy xz x yy yz y zz z 1
    const double xx = numbers[4] * numbers[7] - numbers[5] * numbers[5];
    const double xy = numbers[2] * numbers[5] - numbers[1] * numbers[7];
    const double xz = numbers[1] * numbers[5] - numbers[2] * numbers[4];
    const double yy = numbers[0] * numbers[7] - numbers[2] * numbers[2];
    const double yz = numbers[1] * numbers[2] - numbers[0] * numbers[5];
    const double zz = numbers[0] * numbers[4] - numbers[1] * numbers[1];
    const double all = numbers[0] * xx + numbers[1] * xy + numbers[2] * xz;
    const double size = numbers[0] + numbers[4] + numbers[7];
    if (!(fabs(all) > 1e-6 * size * size * size)) {
        return false;
    }
    place[0] = (float)(-(xx * numbers[3] + xy * numbers[6] + xz * numbers[8]) / all);
    place[1] = (float)(-(xy * numbers[3] + yy * numbers[6] + yz * numbers[8]) / all);
    place[2] = (float)(-(xz * numbers[3] + yz * numbers[6] + zz * numbers[8]) / all);
    return true;
}

/// Puts a pair into the heap.
///
/// @param work  The work.
/// @param pair  It.
static void push(Work* work, const Pair* pair) {
    if (work->pair_count == work->pair_room) {
        const size_t room = work->pair_room > 0 ? work->pair_room * 2 : 4096;
        Pair* more = realloc(work->pairs, room * sizeof *more);
        if (!more) {
            work->failed = true;
            return;
        }
        work->pairs = more;
        work->pair_room = room;
    }
    size_t at = work->pair_count;
    work->pair_count++;
    while (at > 0 && work->pairs[(at - 1) / 2].cost > pair->cost) {
        work->pairs[at] = work->pairs[(at - 1) / 2];
        at = (at - 1) / 2;
    }
    work->pairs[at] = *pair;
}

/// Takes the pair that costs least out of the heap, which has one.
///
/// @param work  The work.
/// @return It.
static Pair pop(Work* work) {
    const Pair least = work->pairs[0];
    work->pair_count--;
    const Pair last = work->pairs[work->pair_count];
    size_t at = 0;
    for (;;) {
        size_t below = 2 * at + 1;
        if (below >= work->pair_count) {
            break;
        }
        if (below + 1 < work->pair_count && work->pairs[below + 1].cost < work->pairs[below].cost) {
            below++;
        }
        if (work->pairs[below].cost >= last.cost) {
            break;
        }
        work->pairs[at] = work->pairs[below];
        at = below;
    }
    work->pairs[at] = last;
    return least;
}

/// Works out what it costs to draw two points together, and where to.
///
/// @param work  The work; receives the pair.
/// @param from  The one.
/// @param into  The other.
static void consider(Work* work, const int32_t from, const int32_t into) {
    const Point* removed = &work->points[from];
    const Point* kept = &work->points[into];
    Planes both;
    float places[4][3];
    double apart = 0.0;
    for (size_t i = 0; i < sizeof both.numbers / sizeof both.numbers[0]; i++) {
        both.numbers[i] = removed->planes.numbers[i] + kept->planes.numbers[i];
    }
    for (size_t i = 0; i < 3; i++) {
        places[0][i] = removed->place[i];
        places[1][i] = kept->place[i];
        places[2][i] = (removed->place[i] + kept->place[i]) / 2.0f;
        apart += ((double)removed->place[i] - (double)kept->place[i]) *
            ((double)removed->place[i] - (double)kept->place[i]);
    }
    size_t count = 3;
    if (nearest_place(&both, places[3])) {
        double off[3];
        way(places[3], places[2], off);
        // on nearly flat ground it can be far away
        if (off[0] * off[0] + off[1] * off[1] + off[2] * off[2] < 4.0 * apart) {
            count++;
        }
    }
    Pair pair = {
            .cost = INFINITY, .from = from, .into = into, .from_changes = removed->changes,
            .into_changes = kept->changes,
        };
    for (size_t i = 0; i < count; i++) {
        const double cost = distance_to(&both, places[i]);
        if (cost < pair.cost) {
            pair.cost = cost;
            memcpy(pair.place, places[i], sizeof pair.place);
        }
    }
    if (isfinite(pair.cost)) {
        push(work, &pair);
    }
}

/// What a model's colors are taken from.
typedef struct {
    WSModPartTextures* textures; ///< One of these for each part.
    WSModPartTextures* glows; ///< The same, for what says how much glows.
    uint32_t side; ///< How many pixels each has in each direction.
} Pictures;

/// How much of a layer glows at a pixel.
///
/// @param layer   The layer.
/// @param pixel   Its texture's there; nullptr: it has none.
/// @param second  That of the texture that says it; nullptr: none does.
/// @return 0 to 1.
static float glow_at(const WSModModelLayer* layer, const uint8_t* pixel, const uint8_t* second) {
    if (!(layer->glow > 0.0f)) {
        return 0.0f;
    }
    float share = 0.0f;
    switch (layer->glow_from) {
    case WSMOD_GLOW_EVEN:
        share = 1.0f;
        break;
    case WSMOD_GLOW_ALPHA:
        share = pixel ? (float)pixel[3] / 255.0f : 0.0f;
        break;
    case WSMOD_GLOW_NOT_ALPHA:
        share = pixel ? 1.0f - (float)pixel[3] / 255.0f : 0.0f;
        break;
    case WSMOD_GLOW_BLUE:
        share = second ? (float)second[2] / 255.0f : 0.0f;
        break;
    case WSMOD_GLOW_NOT_BLUE:
        share = second ? 1.0f - (float)second[2] / 255.0f : 0.0f;
        break;
    case WSMOD_GLOW_RED:
        share = second ? (float)second[0] / 255.0f : 0.0f;
        break;
    case WSMOD_GLOW_NOT_RED:
        share = second ? 1.0f - (float)second[0] / 255.0f : 0.0f;
        break;
    }
    return wsmod_smaller(share * layer->glow, 1.0f);
}

/// Looks a color up in the textures of a part, mixed as its points say: what of it the light falls on, and what glows.
///
/// @param pictures  The model's.
/// @param number    The part's.
/// @param layers    The part's layers.
/// @param picture   Where on them.
/// @param shares    How much there is of each.
/// @param color     Receives the one.
/// @param glow      Receives the other.
static void look_up(const Pictures* pictures, const size_t number, const WSModModelLayer layers[WSMOD_MODEL_LAYERS],
                    const float picture[2], const float shares[WSMOD_MODEL_LAYERS], float color[3], float glow[3]) {
    const uint32_t side = pictures->side;
    const uint32_t x = (uint32_t)((picture[0] - floorf(picture[0])) * (float)side) & (side - 1);
    const uint32_t y = (uint32_t)((picture[1] - floorf(picture[1])) * (float)side) & (side - 1);
    const size_t at = ((size_t)y * side + x) * 4;
    memset(color, 0, 3 * sizeof *color);
    memset(glow, 0, 3 * sizeof *glow);
    for (size_t layer = 0; layer < WSMOD_MODEL_LAYERS; layer++) {
        const uint8_t* texture = pictures->textures[number][layer];
        const uint8_t* second = pictures->glows[number][layer];
        const uint8_t* pixel = texture ? texture + at : nullptr;
        const float glowing = glow_at(&layers[layer], pixel, second ? second + at : nullptr);
        for (size_t i = 0; i < 3; i++) {
            const float seen = shares[layer] * (pixel ? (float)pixel[i] / 255.0f : 0.5f);
            color[i] += seen * (1.0f - glowing);
            glow[i] += seen * glowing * layers[layer].glow_color[i];
        }
    }
}

/// Gives a triangle's colors to its points, each the more the nearer it is.
///
/// @param work      The work.
/// @param corners   Which points they are.
/// @param of        The model's points there.
/// @param pictures  The model's textures.
/// @param number    The part's.
/// @param layers    The part's layers.
/// @param surface   The triangle's.
/// @param usual     That of the simple shape's triangles.
static void add_colors(const Work* work, const int32_t corners[3], const WSModModelPoint* const of[3],
                       const Pictures* pictures, const size_t number,
                       const WSModModelLayer layers[WSMOD_MODEL_LAYERS], const float surface, const float usual) {
    const float wanted = wsmod_larger(COLOR_STEPS * sqrtf(surface / usual), LEAST_COLOR_STEPS);
    const uint32_t steps = (uint32_t)wsmod_smaller(wanted, COLOR_STEPS);
    const float step = 1.0f / (float)steps;
    const float part = surface * 2.0f / (float)(steps * (steps + 1)); // of the surface, that each lookup stands for
    for (uint32_t row = 0; row < steps; row++) {
        for (uint32_t column = 0; row + column < steps; column++) {
            const float first = ((float)row + 1.0f / 3.0f) * step;
            const float second = ((float)column + 1.0f / 3.0f) * step;
            const float share[3] = {first, second, 1.0f - first - second};
            WSModModelPoint here = {};
            for (size_t corner = 0; corner < 3; corner++) {
                for (size_t i = 0; i < 2; i++) {
                    here.picture[i] += share[corner] * of[corner]->picture[i];
                }
                for (size_t i = 0; i < 3; i++) {
                    here.color[i] += share[corner] * of[corner]->color[i];
                }
                for (size_t i = 0; i < WSMOD_MODEL_LAYERS; i++) {
                    here.shares[i] += share[corner] * of[corner]->shares[i];
                }
            }
            float seen[3];
            float glow[3];
            look_up(pictures, number, layers, here.picture, here.shares, seen, glow);
            for (size_t corner = 0; corner < 3; corner++) {
                Point* point = &work->points[corners[corner]];
                const float weight = share[corner] * share[corner] * part;
                for (size_t i = 0; i < 3; i++) {
                    point->color[i] += weight * seen[i] * here.color[i] * 2.0f;
                    point->glow[i] += weight * glow[i]; // the points' colors are for the light alone
                }
                point->weight += weight;
            }
        }
    }
}

/// A point of the model and its number, to sort them by place.
typedef struct {
    float place[3];
    uint32_t number;
} Placed;

/// Compares two of them for qsort.
///
/// @param one    A Placed.
/// @param other  Another.
/// @return Below 0 if the first comes first; 0 only for points in the same place.
static int compare_places(const void* one, const void* other) {
    const Placed* first = one;
    const Placed* second = other;
    for (size_t i = 0; i < 3; i++) {
        if (first->place[i] != second->place[i]) {
            return first->place[i] < second->place[i] ? -1 : 1;
        }
    }
    return 0;
}

/// Makes one point of all that are in the same place: where textures meet the model has several.
///
/// @param shape   The model's shape.
/// @param points  Receives them.
/// @param same    Receives for each of the model's which it is.
/// @return How many there are; 0 if there is no memory.
static int32_t join_points(const WSModModelShape* shape, Point* points, int32_t* same) {
    Placed* placed = malloc(shape->point_count * sizeof *placed);
    if (!placed) {
        return 0;
    }
    for (uint32_t i = 0; i < shape->point_count; i++) {
        memcpy(placed[i].place, shape->points[i].place, sizeof placed[i].place);
        placed[i].number = i;
    }
    qsort(placed, shape->point_count, sizeof *placed, compare_places);
    int32_t count = 0;
    for (uint32_t i = 0; i < shape->point_count; i++) {
        if (i == 0 || compare_places(&placed[i], &placed[i - 1]) != 0) {
            memcpy(points[count].place, placed[i].place, sizeof points[count].place);
            points[count].first = NONE;
            count++;
        }
        same[placed[i].number] = count - 1;
    }
    free(placed);
    return count;
}

/// Finds a triangle of the same three points: many models have some of their surfaces twice, once for each side.
///
/// @param work     The work.
/// @param corners  The points.
/// @param turned   Receives whether it goes around the other way.
/// @return Its number, or NONE.
static int32_t find_same(const Work* work, const int32_t corners[3], bool* turned) {
    for (int32_t at = work->points[corners[0]].first; at != NONE; at = work->next[at]) {
        const int32_t* other = work->triangles[at / 3];
        const int32_t second = other[(at + 1) % 3];
        const int32_t third = other[(at + 2) % 3];
        *turned = second == corners[2] && third == corners[1];
        if (*turned || (second == corners[1] && third == corners[2])) {
            return at / 3;
        }
    }
    return NONE;
}

/// Adds up the surface of a model's triangles.
///
/// @param shape  The model's shape.
/// @return It.
static double whole_surface(const WSModModelShape* shape) {
    double whole = 0.0;
    for (uint32_t i = 0; i + 3 <= shape->index_count; i += 3) {
        double normal[3];
        const uint16_t* corners = &shape->indices[i];
        whole += faces(shape->points[corners[0]].place, shape->points[corners[1]].place,
                       shape->points[corners[2]].place, normal) / 2.0;
    }
    return whole;
}

/// Takes the model's triangles over, with their planes and colors.
///
/// @param work      The work; its points are there.
/// @param shape     The model's shape.
/// @param pictures  Its textures, or nullptr: no colors are taken.
/// @param most      How many triangles are to be left.
/// @param same      Which point each of the model's is.
static void take_triangles(Work* work, const WSModModelShape* shape, const Pictures* pictures, const int32_t most,
                           const int32_t* same) {
    const float usual = pictures ? (float)(whole_surface(shape) / most) : 0.0f;
    for (uint32_t part = 0; part < shape->part_count; part++) {
        if (shape->parts[part].layers[0].holes) {
            continue; // moss that hangs down, say: without its holes it would be a board
        }
        const uint32_t end = shape->parts[part].first + shape->parts[part].count;
        for (uint32_t i = shape->parts[part].first; i + 3 <= end; i += 3) {
            int32_t* corners = work->triangles[work->count];
            const WSModModelPoint* of[3];
            for (size_t corner = 0; corner < 3; corner++) {
                corners[corner] = same[shape->indices[i + corner]];
                of[corner] = &shape->points[shape->indices[i + corner]];
            }
            double normal[3];
            const double surface = faces(of[0]->place, of[1]->place, of[2]->place, normal) / 2.0;
            if (!(surface > 0.0)) {
                continue;
            }
            bool turned;
            const int32_t same_one = find_same(work, corners, &turned);
            if (same_one != NONE) {
                work->both_sides[same_one] = work->both_sides[same_one] || turned;
                continue;
            }
            work->surface += surface;
            for (int32_t corner = 0; corner < 3; corner++) {
                Point* point = &work->points[corners[corner]];
                add_plane(&point->planes, normal, of[0]->place, surface);
                work->next[work->count * 3 + corner] = point->first;
                point->first = work->count * 3 + corner;
            }
            if (pictures) {
                add_colors(work, corners, of, pictures, part, shape->parts[part].layers, (float)surface, usual);
            }
            work->count++;
        }
    }
    work->living = work->count;
}

/// How many triangles have an edge.
///
/// @param work    The work.
/// @param first   The points it is between.
/// @param second  The same.
/// @return So many.
static uint32_t edge_users(const Work* work, const int32_t first, const int32_t second) {
    uint32_t users = 0;
    for (int32_t corner = work->points[first].first; corner != NONE; corner = work->next[corner]) {
        const int32_t* corners = work->triangles[corner / 3];
        if (corners[0] == second || corners[1] == second || corners[2] == second) {
            users++;
        }
    }
    return users;
}

/// Makes a pair of a point and each it shares a triangle with, once: most are in two of its triangles.
///
/// @param work    The work.
/// @param number  The point.
/// @param below   Only with those whose numbers are below this.
static void consider_around(Work* work, const int32_t number, const int32_t below) {
    work->round++;
    work->points[number].round = work->round; // not with itself
    for (int32_t corner = work->points[number].first; corner != NONE; corner = work->next[corner]) {
        for (size_t other_corner = 0; other_corner < 3 && !work->dead[corner / 3]; other_corner++) {
            const int32_t other = work->triangles[corner / 3][other_corner];
            if (other < below && work->points[other].round != work->round) {
                work->points[other].round = work->round;
                consider(work, other, number);
            }
        }
    }
}

/// Goes through all edges: those that only one triangle has are held where they are by a plane that stands on them, and
/// every one is a pair.
///
/// @param work  The work.
static void take_edges(Work* work) {
    for (int32_t i = 0; i < work->count; i++) {
        const int32_t* corners = work->triangles[i];
        for (size_t corner = 0; corner < 3; corner++) {
            Point* start = &work->points[corners[corner]];
            Point* end = &work->points[corners[(corner + 1) % 3]];
            if (edge_users(work, corners[corner], corners[(corner + 1) % 3]) != 1) {
                continue;
            }
            double normal[3];
            double along[3];
            double standing[3];
            (void)faces(start->place, end->place, work->points[corners[(corner + 2) % 3]].place, normal);
            way(end->place, start->place, along);
            const double length = square_to(along, normal, standing);
            add_plane(&start->planes, standing, start->place, length * length * EDGE_COUNTS);
            add_plane(&end->planes, standing, start->place, length * length * EDGE_COUNTS);
        }
    }
    for (int32_t i = 0; i < work->point_count; i++) {
        consider_around(work, i, i);
    }
}

/// Draws two points together.
///
/// @param work  The work.
/// @param pair  Them.
static void draw_together(Work* work, const Pair* pair) {
    Point* into = &work->points[pair->into];
    Point* from = &work->points[pair->from];
    for (size_t i = 0; i < sizeof into->planes.numbers / sizeof into->planes.numbers[0]; i++) {
        into->planes.numbers[i] += from->planes.numbers[i];
    }
    for (size_t i = 0; i < 3; i++) {
        into->color[i] += from->color[i];
        into->glow[i] += from->glow[i];
    }
    into->weight += from->weight;
    memcpy(into->place, pair->place, sizeof into->place);
    into->changes++;
    from->gone = true;
    int32_t last = NONE;
    for (int32_t corner = from->first; corner != NONE; corner = work->next[corner]) {
        work->triangles[corner / 3][corner % 3] = pair->into;
        last = corner;
    }
    if (last != NONE) {
        work->next[last] = into->first;
        into->first = from->first;
    }
    for (int32_t corner = into->first; corner != NONE; corner = work->next[corner]) {
        const int32_t* corners = work->triangles[corner / 3];
        const bool flat = corners[0] == corners[1] || corners[1] == corners[2] || corners[0] == corners[2];
        if (flat && !work->dead[corner / 3]) {
            work->dead[corner / 3] = true;
            work->living--;
        }
    }
    consider_around(work, pair->into, work->point_count);
}

/// Works out which way a triangle that is left faces.
///
/// @param work      The work.
/// @param triangle  Its number.
/// @param normal    Receives it.
/// @return Twice its surface.
static double faces_now(const Work* work, const int32_t triangle, double normal[3]) {
    const int32_t* corners = work->triangles[triangle];
    return faces(work->points[corners[0]].place, work->points[corners[1]].place, work->points[corners[2]].place,
                 normal);
}

/// Works out which way the surface faces at a corner: as the triangles there do, each the more the larger it is. One
/// that shows both sides counts as facing the way it does next to the others.
///
/// @param work      The work.
/// @param triangle  The corner's.
/// @param point     Where it is.
/// @param out       Receives it, 1 long.
static void faces_at(const Work* work, const int32_t triangle, const Point* point, float out[3]) {
    double own[3];
    double sum[3] = {};
    (void)faces_now(work, triangle, own);
    for (int32_t at = point->first; at != NONE; at = work->next[at]) {
        double normal[3];
        const double surface = work->dead[at / 3] ? 0.0 : faces_now(work, at / 3, normal);
        if (!(surface > 0.0)) {
            continue;
        }
        const bool away = normal[0] * own[0] + normal[1] * own[1] + normal[2] * own[2] < 0.0;
        const bool turned = away && (work->both_sides[triangle] || work->both_sides[at / 3]);
        for (size_t axis = 0; axis < 3; axis++) {
            sum[axis] += (turned ? -normal[axis] : normal[axis]) * surface;
        }
    }
    const double length = sqrt(sum[0] * sum[0] + sum[1] * sum[1] + sum[2] * sum[2]);
    if (!(length > 0.0)) {
        // no way at all: up
        out[0] = 0.0f;
        out[1] = 1.0f;
        out[2] = 0.0f;
        return;
    }
    for (size_t axis = 0; axis < 3; axis++) {
        out[axis] = (float)(sum[axis] / length);
    }
}

/// Packs what a point glows, as lod.hlsl takes it apart.
///
/// @param point  The point.
/// @return It.
static float packed_glow(const Point* point) {
    float packed = 0.0f;
    for (size_t i = 0; i < 3 && point->weight > 0.0f; i++) {
        const float share = point->glow[i] / point->weight / WSMOD_CORNER_GLOW_MOST;
        const float root = sqrtf(wsmod_smaller(wsmod_larger(share, 0.0f), 1.0f));
        packed = packed * (WSMOD_CORNER_GLOW_STEPS + 1.0f) + roundf(root * WSMOD_CORNER_GLOW_STEPS);
    }
    return packed;
}

/// Writes what is left.
///
/// @param work   The work.
/// @param parts  In how many simple shapes.
/// @param out    Receives them.
static void write_shape(const Work* work, const size_t parts, WSModSimpleShape* out) {
    constexpr size_t in_one = WSMOD_SIMPLE_TRIANGLES * 3;
    size_t written = 0;
    for (int32_t i = 0; i < work->count && written < parts * in_one; i++) {
        for (size_t j = 0; j < 3 && !work->dead[i]; j++) {
            const Point* point = &work->points[work->triangles[i][j]];
            WSModSimpleCorner* corner = &out[written / in_one].corners[written % in_one];
            written++;
            memcpy(corner->place, point->place, sizeof corner->place);
            corner->two_sided = work->both_sides[i] ? 1.0f : 0.0f;
            faces_at(work, i, point, corner->normal);
            for (size_t k = 0; k < 3; k++) {
                corner->color[k] = point->weight > 0.0f ? point->color[k] / point->weight : 0.5f;
            }
            corner->glow = packed_glow(point);
        }
    }
}

/// Whether what is left is still about as large as the model.
///
/// @param work   The work.
/// @param shape  The model's shape.
/// @return True if so.
static bool has_size(const Work* work, const WSModModelShape* shape) {
    float low = INFINITY;
    float high = -INFINITY;
    float wide = 0.0f;
    for (int32_t i = 0; i < work->count; i++) {
        for (size_t corner = 0; corner < 3 && !work->dead[i]; corner++) {
            const float* place = work->points[work->triangles[i][corner]].place;
            low = fminf(low, place[1]);
            high = fmaxf(high, place[1]);
            wide = fmaxf(wide, hypotf(place[0], place[2]));
        }
    }
    return high - low >= LEAST_SIZE * (shape->high - shape->low) && wide >= LEAST_SIZE * shape->wide;
}

/// Whether enough of the model's surface is left.
///
/// @param work  The work.
/// @return True if so.
static bool has_surface(const Work* work) {
    double left = 0.0;
    for (int32_t i = 0; i < work->count; i++) {
        double normal[3];
        left += work->dead[i] ? 0.0 : faces_now(work, i, normal) / 2.0;
    }
    return left >= LEAST_SURFACE * work->surface;
}

/// Makes room for the work, and begins it.
///
/// @param shape     The model's shape.
/// @param pictures  Its textures, or nullptr: no colors are worked out.
/// @param parts     In how many simple shapes it is to have room; without textures it does not matter.
/// @param work      Receives it. Give it to end_work.
/// @return False if there is no memory.
static bool begin_work(const WSModModelShape* shape, const Pictures* pictures, const size_t parts, Work* work) {
    const size_t triangles = shape->index_count / 3;
    int32_t* same = malloc(shape->point_count * sizeof *same);
    memset(work, 0, sizeof *work);
    work->points = calloc(shape->point_count, sizeof *work->points);
    work->triangles = calloc(triangles, sizeof *work->triangles);
    work->next = calloc(triangles * 3, sizeof *work->next);
    work->dead = calloc(triangles, sizeof *work->dead);
    work->both_sides = calloc(triangles, sizeof *work->both_sides);
    if (same && work->points && work->triangles && work->next && work->dead && work->both_sides) {
        work->point_count = join_points(shape, work->points, same);
    }
    if (work->point_count > 0) {
        take_triangles(work, shape, pictures, (int32_t)(parts * WSMOD_SIMPLE_TRIANGLES), same);
        take_edges(work);
    }
    free(same);
    return work->point_count > 0;
}

/// Draws points together until few enough triangles are left.
///
/// @param work   The work.
/// @param shape  The model's shape.
/// @param parts  In how many simple shapes they are to have room.
/// @return False if there is no memory, or it cannot be made.
static bool make_simple(Work* work, const WSModModelShape* shape, const size_t parts) {
    const int32_t most = (int32_t)(parts * WSMOD_SIMPLE_TRIANGLES);
    while (work->living > most && work->pair_count > 0 && !work->failed) {
        const Pair pair = pop(work);
        const Point* from = &work->points[pair.from];
        const Point* into = &work->points[pair.into];
        if (!from->gone && !into->gone && from->changes == pair.from_changes && into->changes == pair.into_changes) {
            draw_together(work, &pair);
        }
    }
    return !work->failed && work->living <= most && has_size(work, shape);
}

/// Gives the room back.
///
/// @param work  The work.
static void end_work(const Work* work) {
    free(work->points);
    free(work->triangles);
    free(work->next);
    free(work->dead);
    free(work->both_sides);
    free(work->pairs);
}

/// All of it at once.
bool wsmod_simple_shape_make(const WSModModelShape* shape, WSModPartTextures* textures, WSModPartTextures* glows,
                             const uint32_t side, const size_t parts, WSModSimpleShape* out) {
    const Pictures pictures = {.textures = textures, .glows = glows, .side = side};
    Work work;
    memset(out, 0, parts * sizeof *out);
    const bool made = begin_work(shape, &pictures, parts, &work) && make_simple(&work, shape, parts);
    if (made) {
        write_shape(&work, parts, out);
    }
    end_work(&work);
    return made;
}

/// By trying: on the way to the few it comes by the many. Where it goes does not depend on its colors.
size_t wsmod_simple_shape_fewest(const WSModModelShape* shape, const size_t few, const size_t many) {
    Work work;
    size_t fewest = 0;
    if (begin_work(shape, nullptr, few, &work)) {
        fewest = make_simple(&work, shape, many) ? many : 0;
        if (make_simple(&work, shape, few) && has_surface(&work)) {
            fewest = few;
        }
    }
    end_work(&work);
    return fewest;
}
