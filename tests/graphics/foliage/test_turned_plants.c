// test_turned_plants.c - host unit tests of `foliage`'s `turned_plants`
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/foliage/place_number.h"
#include "graphics/foliage/turned_plants.h"

#include <math.h>
#include <uchar.h>

/// Asks for a plant.
///
/// @param path  Its model's path.
/// @param from  The one angle.
/// @param to    The other.
/// @return How far it turns.
static float most(const char16_t* path, const float from, const float to) {
    return wsmod_turned_plants_most((const uint16_t*)path, from, to);
}

/// The numbers made from places: spread evenly, and those for the lean and the turn have nothing to do with each other.
static void check_place_numbers() {
    unsigned tenths[10] = {};
    double products = 0;
    for (int i = 0; i < 10000; i++) {
        const float position[3] = {1000.0f + (float)(i % 100) * 0.32f, 5.0f, -300.0f + (float)(i / 100) * 0.32f};
        const float turn = wsmod_place_number(position, WSMOD_PLACE_NUMBER_TURN);
        const float lean = wsmod_place_number(position, WSMOD_PLACE_NUMBER_LEAN);
        CHECK(turn >= -1.0f && turn <= 1.0f && lean >= -1.0f && lean <= 1.0f);
        CHECK(turn == wsmod_place_number(position, WSMOD_PLACE_NUMBER_TURN));
        const int tenth = (int)((turn + 1.0f) * 5.0f);
        tenths[tenth < 10 ? tenth : 9]++;
        products += (double)turn * lean;
    }
    for (size_t i = 0; i < 10; i++) {
        CHECK(tenths[i] > 850 && tenths[i] < 1150);
    }
    CHECK(fabs(products / 10000) < 0.02); // 0.33 if they were the same
}

/// Runs the checks: the curls face any direction, a plant with a single angle turns a little, others not at all.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    const char16_t* curl = u"Art\\Terrain\\_Celestian\\Clutter\\Celestian_Clutter_Curly_000.m3";
    const char16_t* pod = u"Art\\Terrain\\_Celestian\\Clutter\\Clutter_Celestion_Plant_PodSpongyMoist_001.m3";
    CHECK(fabsf(most(curl, 0.0f, 0.0f) - 3.14159f) < 0.0001f);
    CHECK(most(curl, -0.838f, 0.925f) == most(curl, 0.0f, 0.0f)); // whatever the table has
    CHECK(most(u"clutter_celestion_plant_CURLY_lifeinfused_010.m3", 0.349f, -0.349f) == most(curl, 0.0f, 0.0f));
    CHECK(fabsf(most(pod, 0.0f, 0.0f) - 0.17453f) < 0.0001f);
    CHECK(most(pod, -2.705f, -2.705f) == most(pod, 0.0f, 0.0f));
    CHECK(most(pod, 0.0f, 6.2831853f) == 0.0f && most(pod, -0.02f, 0.02f) == 0.0f);
    CHECK(most(pod, 0.349f, -0.349f) == 0.0f);
    CHECK(most(u"", 0.0f, 1.0f) == 0.0f && most(u"a_curl", 0.0f, 1.0f) == 0.0f && most(u"cur", 0.0f, 1.0f) == 0.0f);
    check_place_numbers();
    return check_report();
}
