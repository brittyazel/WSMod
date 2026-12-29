// test_terrain_detail.c - tests of `terrain_detail`: which draws get the shader with detail, on the thread
// that renders and on those that record, and that none does while the off switch is there
//
// A Windows program, run under Wine by run_wine_test.sh. It stands in for the game, its shaders, and the shared hooks.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "graphics/terrain_detail/land_fixture.h"
#include "graphics/terrain_detail/terrain_detail.h"
#include "platform/d3d11/hooks.h"
#include "platform/d3d11/marks.h"
#include "platform/files.h"
#include "platform/log.h"

#include <windows.h>
#include <d3d11.h>

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/// A shader: how often it is held, and what is noted on it.
typedef struct {
    ID3D11PixelShader shader; ///< First: the feature sees this.
    long references;
    IUnknown* mark;
} FakeShader;

static const WSModD3D11Listener* g_listener;
static FakeShader g_land, g_other, g_detail; ///< The game's two shaders, and the one made with detail.
static FakeShader* g_bound; ///< What the context has.
static bool g_switch_on; ///< The off switch file is there.
static bool g_refuses; ///< The device makes no shader.
static unsigned g_made; ///< Shaders the feature had made.
static unsigned g_cached, g_uncached; ///< Marks read each way.
static char g_logged[400]; ///< The last line.

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    va_list values;
    va_start(values, format);
    vsnprintf(g_logged, sizeof g_logged, format, values);
    va_end(values);
}

/// Holds a shader.
///
/// @param shader  The shader.
/// @return How often it is held.
static ULONG STDMETHODCALLTYPE add_reference(ID3D11PixelShader* shader) {
    FakeShader* made = (FakeShader*)shader;
    made->references++;
    return (ULONG)made->references;
}

/// Lets go of a shader.
///
/// @param shader  The shader.
/// @return How often it is held.
static ULONG STDMETHODCALLTYPE release(ID3D11PixelShader* shader) {
    FakeShader* made = (FakeShader*)shader;
    made->references--;
    return (ULONG)made->references;
}

/// Gives the bound shader, with a reference.
static void STDMETHODCALLTYPE get_shader([[maybe_unused]] ID3D11DeviceContext* context, ID3D11PixelShader** shader,
                                         [[maybe_unused]] ID3D11ClassInstance** instances,
                                         [[maybe_unused]] UINT* count) {
    *shader = g_bound != nullptr ? &g_bound->shader : nullptr;
    if (g_bound != nullptr) {
        g_bound->references++;
    }
}

/// Keeps the listener.
bool wsmod_d3d11_listen([[maybe_unused]] const char* name, const WSModD3D11Listener* listener) {
    g_listener = listener;
    return true;
}

/// Makes the one with detail.
HRESULT wsmod_d3d11_create_pixel_shader([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                                        ID3D11PixelShader** shader) {
    CHECK(memcmp(bytecode, "DXBC", 4) == 0 && size > sizeof LAND_FIXTURE);
    if (g_refuses) {
        return E_INVALIDARG;
    }
    g_made++;
    g_detail.references = 1;
    *shader = &g_detail.shader;
    return S_OK;
}

/// Notes it, with a reference.
bool wsmod_d3d11_mark_set_interface(ID3D11DeviceChild* object, [[maybe_unused]] const GUID* guid, IUnknown* value) {
    ((FakeShader*)object)->mark = value;
    ((FakeShader*)value)->references++;
    return true;
}

/// Reads it.
IUnknown* wsmod_d3d11_mark_interface(ID3D11DeviceChild* object, [[maybe_unused]] const GUID* guid) {
    g_uncached++;
    return ((FakeShader*)object)->mark;
}

/// Reads it, through the cache.
IUnknown* wsmod_d3d11_mark_interface_cached(WSModD3D11MarkCache* cache, ID3D11DeviceChild* object,
                                            [[maybe_unused]] const GUID* guid) {
    CHECK(cache != nullptr);
    g_cached++;
    return ((FakeShader*)object)->mark;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, const char* relative) {
    CHECK(strcmp(relative, "wsmod\\terrain_detail_off") == 0);
    return true;
}

/// Follows g_switch_on.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool changed = file_switch->on != g_switch_on;
    file_switch->on = g_switch_on;
    return changed;
}

/// Draws with a shader on both ways, and checks which one is used.
///
/// @param context  The context.
/// @param shader   The game's, or nullptr for none.
/// @param detail   It must be drawn with the one with detail.
static void check_draws(ID3D11DeviceContext* context, FakeShader* shader, const bool detail) {
    g_bound = shader;
    const long references = shader != nullptr ? shader->references : 0;
    ID3D11PixelShader* expected = detail ? &g_detail.shader : nullptr;
    CHECK(g_listener->before_draw(context) == expected);
    const unsigned cached = g_cached;
    CHECK(g_listener->before_recorded_draw(context, nullptr, nullptr) == expected);
    CHECK(g_cached == cached); // the cache is for one thread
    CHECK(shader == nullptr || shader->references == references);
}

/// Runs the test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    static ID3D11PixelShaderVtbl shader_functions = {.AddRef = add_reference, .Release = release};
    static ID3D11DeviceContextVtbl context_functions = {.PSGetShader = get_shader};
    static ID3D11DeviceContext context = {.lpVtbl = &context_functions};
    g_land.shader.lpVtbl = g_other.shader.lpVtbl = g_detail.shader.lpVtbl = &shader_functions;
    g_land.references = g_other.references = 1;

    const WSModIniSection settings = {};
    wsmod_terrain_detail_feature.apply(&settings);
    if (g_listener == nullptr) {
        CHECK(false);
        return check_report();
    }
    g_refuses = true;
    g_listener->pixel_shader_made(nullptr, LAND_FIXTURE, sizeof LAND_FIXTURE, &g_land.shader);
    CHECK(strstr(g_logged, "stays as it was") != nullptr);
    check_draws(&context, &g_land, false);
    g_refuses = false;
    g_listener->pixel_shader_made(nullptr, LAND_FIXTURE, sizeof LAND_FIXTURE, &g_land.shader);
    g_listener->pixel_shader_made(nullptr, OTHER_FIXTURE, sizeof OTHER_FIXTURE, &g_other.shader);
    CHECK(g_made == 1 && g_detail.references == 1); // the game's shader keeps it
    check_draws(&context, &g_land, true);
    check_draws(&context, &g_other, false);
    check_draws(&context, nullptr, false);
    CHECK(g_cached > 0 && g_uncached > 0);

    g_switch_on = true;
    check_draws(&context, &g_land, true); // it changes between frames only
    g_listener->before_present(nullptr);
    CHECK(strstr(g_logged, "terrain_detail: off") != nullptr);
    check_draws(&context, &g_land, false);
    g_listener->pixel_shader_made(nullptr, LAND_FIXTURE, sizeof LAND_FIXTURE, &g_land.shader); // still made
    CHECK(g_made == 2);
    g_switch_on = false;
    g_listener->before_present(nullptr);
    CHECK(strstr(g_logged, "terrain_detail: back on") != nullptr);
    check_draws(&context, &g_land, true);
    return check_report();
}
