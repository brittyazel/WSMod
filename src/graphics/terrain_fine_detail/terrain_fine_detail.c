// terrain_fine_detail.c - patching the game's terrain shaders and drawing with them (see terrain_fine_detail.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "terrain_fine_detail.h"

#include "land_patch.h"
#include "options.h"

#include "../../platform/d3d11_hooks.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdatomic.h>
#include <stdlib.h>

// where the patched shader is kept on the game's (an interface, so it lives as long as the game's shader does)
static constexpr GUID DETAIL_GUID = {
        .Data1 = 0x6c1f3b52, .Data2 = 0x9a4e, .Data3 = 0x4d17, .Data4 = {0xb2, 0x8e, 0x3f, 0x51, 0x0c, 0x77, 0xd4, 0x9a}
    };

#define RELEASE(object) do { if (object) { (object)->lpVtbl->Release(object); } } while (0)

// The grain's settings, fixed: added as it is, 8x finer than the ground's textures (turned by the matrix (8 -3; 3 8),
// so 8.54x; at 4x small copies of a texture's own shapes, such as clover leaves, could be made out), fading in from
// where a texel spans half a pixel to where it spans about four, to the bumps too. A reach of 4 showed it twice as
// far but cost about twice as much GPU time (measured with debug_log_cost). A bicubic read of the magnified ground,
// with a light unsharp mask, was tried and dropped: no visible difference, for up to six more reads per layer
static WSModLandDetail g_detail = {.scale = 8.0f, .strength = 1.0f, .reach = 2.0f, .normals = true};
static ID3D11Device* g_device; // the game keeps it for as long as it runs
static ID3D11DeviceContext* _Atomic g_context; // the game's immediate context; only compared

static atomic_bool g_said_patched;
static atomic_bool g_said_failed;

// the shader the last draw had (with a reference, so its address is not reused while it is remembered) and the one
// drawn in its place (nullptr: the game's); only touched on the thread that renders
static ID3D11PixelShader* g_last_shader;
static ID3D11PixelShader* g_last_detail;

/// When the game makes a pixel shader: if it is a terrain shader, makes it again with detail and keeps that on it.
static void pixel_shader_made(ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    if (!wsmod_land_patch_is_land(bytecode, size)) {
        return;
    }
    const size_t capacity = wsmod_land_patch_max_size(size);
    uint8_t* patched = malloc(capacity);
    if (!patched) {
        return;
    }
    uint32_t reads = 0;
    const size_t patched_size = wsmod_land_patch(bytecode, size, &g_detail, patched, capacity, &reads);
    ID3D11PixelShader* detail = nullptr;
    HRESULT hr = E_FAIL;
    if (patched_size) {
        hr = wsmod_d3d11_create_pixel_shader(device, patched, patched_size, &detail);
    }
    free(patched);
    if (FAILED(hr) || !detail) {
        // a variant with no layers has nothing to patch (patched_size 0); a shader the device refused is logged once
        if (patched_size && !atomic_exchange(&g_said_failed, true)) {
            wsmod_log("terrain_fine_detail: the device would not make a patched terrain shader (0x%08lx); that one "
                      "stays as it was", (unsigned long)hr);
        }
        return;
    }
    if (FAILED(ID3D11PixelShader_SetPrivateDataInterface(shader, &DETAIL_GUID, (const IUnknown*)detail))) {
        RELEASE(detail);
        return;
    }
    RELEASE(detail); // the game's shader keeps it now
    if (!atomic_exchange(&g_said_patched, true)) {
        wsmod_log("terrain_fine_detail: drawing the game's terrain with detail (first shader: %u layer reads)", reads);
    }
}

/// The shader that pixel_shader_made kept on `bound`, or nullptr for none: read without any cache, so it can be
/// asked on several threads at once (it only reads the shader's private data). The game's shader keeps the
/// reference, so the one returned lives as long as `bound` does.
static ID3D11PixelShader* kept_detail(ID3D11PixelShader* bound) {
    ID3D11PixelShader* detail = nullptr;
    UINT size = sizeof detail;
    if (FAILED(ID3D11PixelShader_GetPrivateData(bound, &DETAIL_GUID, &size, &detail)) || size != sizeof detail) {
        detail = nullptr;
    }
    RELEASE(detail); // GetPrivateData added a reference; the game's shader holds one for as long as it lives
    return detail;
}

/// The shader to draw with in place of `bound`, from what pixel_shader_made kept on it; nullptr for none.
static ID3D11PixelShader* detail_for(ID3D11PixelShader* bound) {
    if (bound == g_last_shader) {
        return g_last_detail;
    }
    ID3D11PixelShader* detail = kept_detail(bound);
    RELEASE(g_last_shader);
    ID3D11PixelShader_AddRef(bound);
    g_last_shader = bound;
    g_last_detail = detail;
    return detail;
}

// ---------------------------------------------------------------------------------------------------------------
// debug_log_cost: the GPU time of the game's terrain draws, with and without detail
//
// The terrain is drawn in runs of draws in a row. Each run is timed with GPU timestamps, from before its first draw
// to before the first draw after it. Every WINDOW_DRAWS terrain draws the terrain switches between drawing with
// detail and without, so the two are timed on the same view; every LOG_WINDOWS windows the averages are logged.

#define TIMINGS 64
#define WINDOW_DRAWS 20000
#define LOG_WINDOWS 6

typedef struct {
    bool pending;
    bool with_detail;
    uint32_t draws;
    ID3D11Query* disjoint;
    ID3D11Query* start;
    ID3D11Query* end;
} Timing;

static bool g_log_cost;
static Timing g_timings[TIMINGS];
static unsigned g_timing_next;
static int g_run = -1; // the slot timing the run of terrain draws going on, or -1
static bool g_in_run;
static bool g_window_detail = true; // whether this window draws with detail
static uint32_t g_window_draws;
static unsigned g_windows;
static double g_ms[2]; // [0] without detail, [1] with, since the last line
static uint64_t g_draws[2];

/// Starts timing a run, if a slot is free. Returns the slot, or -1.
static int timing_begin(ID3D11DeviceContext* c) {
    Timing* t = &g_timings[g_timing_next];
    if (t->pending) {
        return -1; // the GPU is that far behind: skip this run
    }
    if (!t->disjoint) {
        const D3D11_QUERY_DESC disjoint = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
        const D3D11_QUERY_DESC stamp = {.Query = D3D11_QUERY_TIMESTAMP};
        if (FAILED(ID3D11Device_CreateQuery(g_device, &disjoint, &t->disjoint)) ||
            FAILED(ID3D11Device_CreateQuery(g_device, &stamp, &t->start)) ||
            FAILED(ID3D11Device_CreateQuery(g_device, &stamp, &t->end))) {
            wsmod_log("terrain_fine_detail: could not make timing queries; debug_log_cost is off");
            g_log_cost = false;
            return -1;
        }
    }
    ID3D11DeviceContext_Begin(c, (ID3D11Asynchronous*)t->disjoint);
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous*)t->start);
    t->with_detail = g_window_detail;
    t->draws = 0;
    const int slot = (int)g_timing_next;
    g_timing_next = (g_timing_next + 1) % TIMINGS;
    return slot;
}

static void timing_end(ID3D11DeviceContext* c, const int slot) {
    Timing* t = &g_timings[slot];
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous*)t->end);
    ID3D11DeviceContext_End(c, (ID3D11Asynchronous*)t->disjoint);
    t->pending = true;
}

/// Adds up the runs the GPU has finished, without waiting.
static void timing_collect(ID3D11DeviceContext* c) {
    for (int i = 0; i < TIMINGS; i++) {
        Timing* t = &g_timings[i];
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint;
        if (!t->pending || ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous*)t->disjoint, &disjoint,
                                                       sizeof disjoint, D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue;
        }
        UINT64 start = 0;
        UINT64 end = 0;
        if (ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous*)t->start, &start, sizeof start,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK ||
            ID3D11DeviceContext_GetData(c, (ID3D11Asynchronous*)t->end, &end, sizeof end,
                                        D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
            continue;
        }
        t->pending = false;
        if (disjoint.Disjoint || disjoint.Frequency == 0 || end < start) {
            continue;
        }
        g_ms[t->with_detail] += (double)(end - start) * 1000.0 / (double)disjoint.Frequency;
        g_draws[t->with_detail] += t->draws;
    }
}

/// Logs the averages once enough windows of both kinds have been timed.
static void log_cost() {
    if (g_draws[0] == 0 || g_draws[1] == 0) {
        return;
    }
    const double without = g_ms[0] * 100.0 / (double)g_draws[0];
    const double with = g_ms[1] * 100.0 / (double)g_draws[1];
    wsmod_log("terrain_fine_detail: GPU time per 100 terrain draws %.3f ms with detail, %.3f ms without (%+.0f%%; "
              "%llu and %llu draws timed)", with, without, without > 0 ? (with - without) * 100.0 / without : 0.0,
              (unsigned long long)g_draws[1], (unsigned long long)g_draws[0]);
    g_ms[0] = g_ms[1] = 0;
    g_draws[0] = g_draws[1] = 0;
}

/// Before each draw, with debug_log_cost: follows the runs of terrain draws and times them. Returns whether this
/// terrain draw is made with detail.
static bool cost_step(ID3D11DeviceContext* c, const bool terrain) {
    if (!terrain) {
        if (g_in_run) {
            if (g_run >= 0) {
                timing_end(c, g_run);
            }
            g_in_run = false;
            g_run = -1;
            timing_collect(c);
        }
        return false;
    }
    if (!g_in_run) {
        if (g_window_draws >= WINDOW_DRAWS) {
            g_window_draws = 0;
            g_window_detail = !g_window_detail;
            if (++g_windows % LOG_WINDOWS == 0) {
                log_cost();
            }
        }
        g_in_run = true;
        g_run = timing_begin(c);
    }
    if (g_run >= 0) {
        g_timings[g_run].draws++;
    }
    g_window_draws++;
    return g_window_detail;
}

/// Before each of the game's draws: a terrain draw is made with the shader that has detail.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return nullptr;
    }
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    ID3D11PixelShader* detail = bound ? detail_for(bound) : nullptr;
    RELEASE(bound); // the context keeps it, and g_last_shader holds a reference
    if (g_log_cost && !cost_step(c, detail != nullptr)) {
        return nullptr;
    }
    return detail;
}

/// Before each of the game's draws recorded on another thread (parallel_draws): a terrain draw is made with the
/// shader that has detail, as on the immediate context. Thread-safe: no cache, and debug_log_cost's switching and
/// timing are for the immediate context's draws only. It keeps no state for a recording (`session` is nullptr).
static ID3D11PixelShader* before_recorded_draw(ID3D11DeviceContext* c, [[maybe_unused]] void* session,
                                               [[maybe_unused]] const WSModD3D11Draw* draw) {
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    ID3D11PixelShader* detail = bound ? kept_detail(bound) : nullptr;
    RELEASE(bound); // the context keeps it
    return detail;
}

static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_device = device;
    atomic_store(&g_context, immediate);
    wsmod_log("terrain_fine_detail: the game made its D3D11 device; waiting for its terrain shaders");
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made, .before_draw = before_draw,
        .before_recorded_draw = before_recorded_draw,
    };

/// Reads the settings and asks to be told about the game's device.
///
/// @param settings  The [terrain_fine_detail] section of settings.ini.
static void apply(const WSModIniSection* settings) {
    WSModTerrainFineDetailOptions options;
    char error[160];
    if (!wsmod_terrain_fine_detail_options_read(settings, &options, error, sizeof error)) {
        wsmod_log("terrain_fine_detail: [terrain_fine_detail] rejected, nothing changed (%s)", error);
        return;
    }
    g_detail.show = options.debug_show_detail;
    g_log_cost = options.debug_log_cost;
    if (!wsmod_d3d11_listen("terrain_fine_detail", &LISTENER)) {
        return;
    }
    wsmod_log("terrain_fine_detail: on%s%s",
              options.debug_log_cost ? ", debug_log_cost (the detail goes off and on every few seconds)" : "",
              options.debug_show_detail ? ", debug_show_detail (green: drawn with detail, red: how much)" : "");
}

const WSModFeature wsmod_terrain_fine_detail_feature = {
        .name = "terrain_fine_detail",
        .enabled_by_default = true,
        .description = WSMOD_TERRAIN_FINE_DETAIL_DESCRIPTION,
        .default_settings = WSMOD_TERRAIN_FINE_DETAIL_DEFAULT_SETTINGS,
        .keys = WSMOD_TERRAIN_FINE_DETAIL_KEYS,
        .apply = apply,
    };
