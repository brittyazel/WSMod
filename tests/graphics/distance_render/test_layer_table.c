// test_layer_table.c - host unit tests of `distance_render`'s `layer_table`, on a table made up here
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/distance_render/layer_table.h"

#include <string.h>

static constexpr size_t HEAD = 0x60;
static constexpr size_t ROWS_START = 48;
static constexpr size_t ROW = 104;

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static uint8_t table[HEAD + ROWS_START + 2 * ROW + 64];
    memcpy(table, "LBTD", 4);
    const uint64_t numbers[][2] = {{0x18, ROW}, {0x20, 20}, {0x30, 2}, {0x40, ROWS_START}};
    for (size_t i = 0; i < 4; i++) {
        memcpy(table + numbers[i][0], &numbers[i][1], sizeof numbers[i][1]);
    }
    uint8_t* rows = table + HEAD + ROWS_START;
    const uint32_t ids[2] = {400, 44};
    const float metres[2] = {16.0f, 32.0f};
    const uint32_t averages[2] = {0xa27c82a5, 0x7d6b3521};
    const uint32_t texts[2] = {2 * ROW, 2 * ROW + 12};
    for (size_t i = 0; i < 2; i++) {
        memcpy(rows + i * ROW, &ids[i], 4);
        memcpy(rows + i * ROW + 32, &metres[i], 4);
        memcpy(rows + i * ROW + 40, &texts[i], 4);
        memcpy(rows + i * ROW + 56, &averages[i], 4);
    }
    memcpy(rows + 2 * ROW, u"a.tex", 12);
    memcpy(rows + 2 * ROW + 12, u"R\\b.tex", 16);

    WSModLayer layer;
    CHECK(wsmod_layer_find(table, sizeof table, 44, &layer));
    CHECK(layer.metres == 32.0f && layer.average[0] == 0x6b && layer.average[1] == 0x35 && layer.average[2] == 0x21);
    CHECK(memcmp(layer.file, u"R\\b.tex", 16) == 0);
    CHECK(wsmod_layer_find(table, sizeof table, 400, &layer) && layer.metres == 16.0f);
    CHECK(memcmp(layer.file, u"a.tex", 12) == 0);
    CHECK(!wsmod_layer_find(table, sizeof table, 45, &layer));
    CHECK(!wsmod_layer_find(nullptr, 0, 44, &layer)); // no such file
    CHECK(!wsmod_layer_find(table, HEAD + ROWS_START + ROW, 44, &layer)); // cut short
    table[0x20] = 21; // another build's
    CHECK(!wsmod_layer_find(table, sizeof table, 44, &layer));
    return check_report();
}
