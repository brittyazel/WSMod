// test_wsmod_api.c - include/wsmod_api.h compiles as C17, for mods not built as C23
//
// Built with -std=c17 (see tests/meson.build), so anything the header needs from C23 fails the build.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../include/wsmod_api.h"

#include <stdio.h>

/// Fills a WSModApi with the header's macros and checks the values read back.
///
/// @return 0 if they do, 1 if not.
int main(void) {
    const WSModApi api = {WSMOD_API_VERSION, sizeof api, (uintptr_t)WSMOD_PREFERRED_BASE, 0, 0, 0};
    const bool ok = api.version == 1u && api.image_base == 0x140000000ull && api.hook_install == 0;
    puts(ok ? "all tests passed" : "FAILED");
    return ok ? 0 : 1;
}
