// test_work_plan.c - host unit tests of `parallel_draws`' `work_plan`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "performance/parallel_draws/work_plan.h"

/// A weight read from an array of them, passed as the context.
///
/// @param index    The call.
/// @param context  The array of weights.
/// @return The call's weight.
static uint64_t from_array(const size_t index, const void* context) {
    return ((const uint64_t*)context)[index];
}

/// Whether `ranges` cover `count` calls in order, each at least one, and their weights add up.
///
/// @param ranges     The runs, one per recorder.
/// @param recorders  How many runs.
/// @param count      The calls.
/// @param weights    The calls' weights, or nullptr for a weight of 1 each.
/// @return True if they do.
static bool covers(const WSModWorkRange* ranges, const size_t recorders, const size_t count, const uint64_t* weights) {
    size_t next = 0;
    for (size_t recorder = 0; recorder < recorders; recorder++) {
        if (ranges[recorder].first != next || ranges[recorder].end <= ranges[recorder].first) {
            return false;
        }
        uint64_t sum = 0;
        for (size_t i = ranges[recorder].first; i < ranges[recorder].end; i++) {
            sum += weights ? weights[i] : 1;
        }
        if (sum != ranges[recorder].weight) {
            return false;
        }
        next = ranges[recorder].end;
    }
    return next == count;
}

/// wsmod_work_recorders gives one recorder per `per_recorder` calls, at most the ones available, and 1 when that is
/// under 2.
static void test_recorders() {
    CHECK(wsmod_work_recorders(362, 8, 5) == 5); // plenty: every recorder
    CHECK(wsmod_work_recorders(24, 8, 5) == 3); // three recorders' worth
    CHECK(wsmod_work_recorders(15, 8, 5) == 1); // not two recorders' worth: not shared out
    CHECK(wsmod_work_recorders(1000, 8, 1) == 1); // the main thread alone
    CHECK(wsmod_work_recorders(0, 8, 5) == 1);
}

/// Without weights the calls are split into runs of nearly equal length, down to one call each.
static void test_even() {
    WSModWorkRange ranges[5];
    wsmod_work_share(10, 3, nullptr, nullptr, ranges);
    CHECK(covers(ranges, 3, 10, nullptr));
    CHECK(ranges[0].end == 3 && ranges[1].end == 6 && ranges[2].end == 10);
    wsmod_work_share(5, 5, nullptr, nullptr, ranges);
    CHECK(covers(ranges, 5, 5, nullptr)); // one each
}

/// With weights the runs come out about equally heavy, and every run still gets at least one call when one call
/// outweighs the rest or the weight is all at the end.
static void test_weighted() {
    // the model pass's shape: many light batches first, then few heavy ones
    uint64_t weights[40];
    for (size_t i = 0; i < 40; i++) {
        weights[i] = i < 30 ? 7 : 50;
    }
    WSModWorkRange ranges[4];
    wsmod_work_share(40, 4, from_array, weights, ranges);
    CHECK(covers(ranges, 4, 40, weights));
    uint64_t lightest = UINT64_MAX;
    uint64_t heaviest = 0;
    for (size_t recorder = 0; recorder < 4; recorder++) {
        lightest = ranges[recorder].weight < lightest ? ranges[recorder].weight : lightest;
        heaviest = ranges[recorder].weight > heaviest ? ranges[recorder].weight : heaviest;
    }
    CHECK(heaviest - lightest <= 50); // within one heavy call of each other
    CHECK(ranges[0].end - ranges[0].first > ranges[3].end - ranges[3].first); // more light calls than heavy

    // one call far heavier than the rest: it gets a run of its own, and every run still gets a call
    uint64_t lopsided[6] = {1000, 1, 1, 1, 1, 1};
    WSModWorkRange three[3];
    wsmod_work_share(6, 3, from_array, lopsided, three);
    CHECK(covers(three, 3, 6, lopsided));
    CHECK(three[0].end == 1);

    // as many calls as recorders, however heavy
    uint64_t heavy_last[3] = {1, 1, 1000};
    wsmod_work_share(3, 3, from_array, heavy_last, three);
    CHECK(covers(three, 3, 3, heavy_last));

    // all the weight at the end: the runs before it still get one call each
    uint64_t zeros[5] = {0, 0, 0, 0, 9};
    WSModWorkRange two[2];
    wsmod_work_share(5, 2, from_array, zeros, two);
    CHECK(covers(two, 2, 5, zeros));
}

/// wsmod_work_add_growth adds each count's growth, also for a count that wrapped past its largest value.
static void test_growth() {
    uint32_t growth[2] = {5, 0};
    const uint32_t before[2] = {10, 0xfffffff0u};
    const uint32_t now[2] = {25, 0x10u}; // the second wrapped past its largest value
    wsmod_work_add_growth(growth, now, before, 2);
    CHECK(growth[0] == 20 && growth[1] == 0x20u);
}

/// Runs test_recorders, test_even, test_weighted, and test_growth.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_recorders();
    test_even();
    test_weighted();
    test_growth();
    return check_report();
}
