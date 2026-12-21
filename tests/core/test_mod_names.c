// test_mod_names.c - host unit tests of core's mod_names
//
// Built with AddressSanitizer and UndefinedBehaviorSanitizer. Run: meson test -C buildDir --suite host
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "core/mod_names.h"

/// Each of Direct3D's and DXGI's DLLs is never loaded, in any letter case.
static void test_never_loaded() {
    CHECK(wsmod_mod_names_never_loaded("d3d8.dll"));
    CHECK(wsmod_mod_names_never_loaded("d3d9.dll"));
    CHECK(wsmod_mod_names_never_loaded("d3d10core.dll"));
    CHECK(wsmod_mod_names_never_loaded("d3d11.dll"));
    CHECK(wsmod_mod_names_never_loaded("dxgi.dll"));
    CHECK(wsmod_mod_names_never_loaded("D3D11.DLL"));
    CHECK(wsmod_mod_names_never_loaded("DxGi.Dll"));
}

/// A mod's name, a name that only starts or ends like one of them, and nothing at all are loaded as before.
static void test_mods_still_loaded() {
    CHECK(!wsmod_mod_names_never_loaded("example_trace_c.dll"));
    CHECK(!wsmod_mod_names_never_loaded("d3d11_tweaks.dll"));
    CHECK(!wsmod_mod_names_never_loaded("my_dxgi.dll"));
    CHECK(!wsmod_mod_names_never_loaded("d3d11.dll.off"));
    CHECK(!wsmod_mod_names_never_loaded("d3d10.dll"));
    CHECK(!wsmod_mod_names_never_loaded(""));
    CHECK(!wsmod_mod_names_never_loaded(nullptr));
}

/// Runs test_never_loaded and test_mods_still_loaded.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    test_never_loaded();
    test_mods_still_loaded();
    return check_report();
}
