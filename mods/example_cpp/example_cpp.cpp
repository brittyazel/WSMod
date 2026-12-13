// example_cpp - the smallest C++ mod: shows what changes compared with a C mod.
//
// Only two things: WsModInit must be declared extern "C" (so its exported name is not mangled),
// and nothing C++-specific may cross the loader boundary (no exceptions, no std:: types in
// the API). Inside the mod, use C++ freely. It does not hook anything; it logs once at startup.
//
// Build:  meson compile -C buildDir         (produces buildDir/mods/example_cpp.dll)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../include/wsmod_api.h"

namespace {
    // greeting: the text the mod logs; a plain constant to show ordinary C++ inside a mod.
    constexpr const char* greeting = "example_cpp: hello from a C++ mod";
} // namespace

// WsModInit: the mod entry point. Returns false if the loader's API version is not the one this
// mod was built against; otherwise logs the greeting and succeeds.
extern "C" WSMOD_EXPORT bool WsModInit(const WsModApi* api) {
    if (api->version != WSMOD_API_VERSION) {
        return false;
    }
    api->log("%s", greeting);
    return true;
}
