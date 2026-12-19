// terrain_fine_detail.c - patching the game's terrain shaders and drawing with them (see terrain_fine_detail.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "terrain_fine_detail.h"

#include "land_patch.h"
#include "options.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/timer.h"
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


// The grain's settings, fixed: added as it is, 8x finer than the ground's textures (turned by the matrix (8 -3; 3 8),
// so 8.54x; at 4x small copies of a texture's own shapes, such as clover leaves, could be made out), fading in from
// where a texel spans half a pixel to where it spans about four, to the bumps too. A reach of 4 showed it twice as
// far but cost about twice as much GPU time (measured with debug_log_cost). A bicubic read of the magnified ground,
// with a light unsharp mask, was tried and dropped: no visible difference, for up to six more reads per layer
static WSModLandDetail g_detail = {.scale = 8.0f, .strength = 1.0f, .reach = 2.0f, .normals = true};
static ID3D11DeviceContext* _Atomic g_context; // the game's immediate context; only compared

static atomic_bool g_said_patched;
static atomic_bool g_said_failed;

// the shader the last draw had (with a reference, so its address is not reused while it is remembered) and the one
// drawn in its place (nullptr: the game's); only touched on the thread that renders
static ID3D11PixelShader* g_last_shader;
static ID3D11PixelShader* g_last_detail;

/// When the game makes a pixel shader: if it is a terrain shader, makes it again with detail and keeps that on it.
///
/// @param device    The game's device.
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader the device made from it, which keeps the patched one (DETAIL_GUID).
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
        WSMOD_RELEASE(detail);
        return;
    }
    WSMOD_RELEASE(detail); // the game's shader keeps it now
    if (!atomic_exchange(&g_said_patched, true)) {
        wsmod_log("terrain_fine_detail: drawing the game's terrain with detail (first shader: %u layer reads)", reads);
    }
}

/// The shader that pixel_shader_made kept on `bound`: read without any cache, so it can be asked on several
/// threads at once (it only reads the shader's private data). The game's shader keeps the reference, so the one
/// returned lives as long as `bound` does.
///
/// @param bound  The game's pixel shader.
/// @return The patched shader, without a reference of its own, or nullptr for none.
static ID3D11PixelShader* kept_detail(ID3D11PixelShader* bound) {
    ID3D11PixelShader* detail = nullptr;
    UINT size = sizeof detail;
    if (FAILED(ID3D11PixelShader_GetPrivateData(bound, &DETAIL_GUID, &size, &detail)) || size != sizeof detail) {
        detail = nullptr;
    }
    WSMOD_RELEASE(detail); // GetPrivateData added a reference; the game's shader holds one for as long as it lives
    return detail;
}

/// The shader to draw with in place of `bound`, from what pixel_shader_made kept on it. The last shader's answer
/// is kept, as draws in a row mostly share one; only on the thread that renders.
///
/// @param bound  The game's pixel shader.
/// @return The patched shader, or nullptr for none.
static ID3D11PixelShader* detail_for(ID3D11PixelShader* bound) {
    if (bound == g_last_shader) {
        return g_last_detail;
    }
    ID3D11PixelShader* detail = kept_detail(bound);
    WSMOD_RELEASE(g_last_shader);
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
//
// With parallel_draws, the terrain's draws are recorded on other threads and played back on the immediate context
// together: each recording counts its terrain draws and others in a session, and a playback of terrain draws only is
// timed as one run, from before its command lists to after them. A playback with other draws among them is left out.

#define TIMINGS 64
#define WINDOW_DRAWS 20000
#define LOG_WINDOWS 6
// recordings of one playback that are counted: one per deferred context d3d11/hooks watches, so none goes uncounted
#define MAX_SESSIONS WSMOD_D3D11_MAX_WATCHED_DEFERRED

/// What a timed run was: drawn with detail or without, and how many draws.
typedef struct {
    bool with_detail;
    uint32_t draws;
} Run;

static bool g_log_cost;
static WSModGpuTimer* g_timer;
static Run g_runs[TIMINGS]; // by the timer's slot
static int g_run = WSMOD_GPU_TIMER_NONE; // the slot timing the run of terrain draws going on
static bool g_in_run;
static bool g_window_detail = true; // whether this window draws with detail
static uint32_t g_window_draws;
static unsigned g_windows;
static double g_ms[2]; // [0] without detail, [1] with, since the last line
static uint64_t g_draws[2];
static unsigned g_mixed; // playbacks left out since the last line: other draws among the terrain's

/// What one recording drew (parallel_draws): counted on the thread that records it, read once its recording is over.
typedef struct {
    uint32_t terrain;
    uint32_t other;
} Session;

static Session g_sessions[MAX_SESSIONS]; // the recordings of the playback to come
static size_t g_session_count;
static int g_playback = WSMOD_GPU_TIMER_NONE; // the slot timing the playback going on

/// A run the GPU has finished: added to its kind's time and draws.
///
/// @param slot  The timer's slot, which indexes g_runs.
/// @param ms    The run's GPU time, in milliseconds.
/// @param user  Not used.
static void timed(const int slot, const double ms, [[maybe_unused]] void* user) {
    const Run* run = &g_runs[slot];
    g_ms[run->with_detail] += ms;
    g_draws[run->with_detail] += run->draws;
}

/// Logs the averages once enough windows of both kinds have been timed.
static void log_cost() {
    if (g_draws[0] == 0 || g_draws[1] == 0) {
        return;
    }
    const double without = g_ms[0] * 100.0 / (double)g_draws[0];
    const double with = g_ms[1] * 100.0 / (double)g_draws[1];
    wsmod_log("terrain_fine_detail: GPU time per 100 terrain draws %.3f ms with detail, %.3f ms without (%+.0f%%; "
              "%llu and %llu draws timed; %u recorded playbacks with other draws left out)", with, without,
              without > 0 ? (with - without) * 100.0 / without : 0.0, (unsigned long long)g_draws[1],
              (unsigned long long)g_draws[0], g_mixed);
    g_ms[0] = g_ms[1] = 0;
    g_draws[0] = g_draws[1] = 0;
    g_mixed = 0;
}

/// At the start of a run: once the window has its draws, the next one draws the other way.
static void next_window_if_full() {
    if (g_window_draws >= WINDOW_DRAWS) {
        g_window_draws = 0;
        g_window_detail = !g_window_detail;
        if (++g_windows % LOG_WINDOWS == 0) {
            log_cost();
        }
    }
}

/// Ends the run of terrain draws on the immediate context going on, if there is one, and collects the timings
/// the GPU has finished.
///
/// @param c  The game's immediate context.
static void end_run(ID3D11DeviceContext* c) {
    if (g_in_run) {
        wsmod_gpu_timer_end(g_timer, c, g_run);
        g_in_run = false;
        g_run = WSMOD_GPU_TIMER_NONE;
        wsmod_gpu_timer_collect(g_timer, c, timed, nullptr);
    }
}

/// Before each draw, with debug_log_cost: follows the runs of terrain draws and times them.
///
/// @param c        The game's immediate context.
/// @param terrain  Whether the draw is a terrain draw (its shader has a patched one).
/// @return Whether this terrain draw is made with detail: false for other draws, and in a window without detail.
static bool cost_step(ID3D11DeviceContext* c, const bool terrain) {
    if (!terrain) {
        end_run(c);
        return false;
    }
    if (!g_in_run) {
        next_window_if_full();
        g_in_run = true;
        g_run = wsmod_gpu_timer_begin(g_timer, c);
        if (g_run != WSMOD_GPU_TIMER_NONE) {
            g_runs[g_run].with_detail = g_window_detail;
            g_runs[g_run].draws = 0;
        }
    }
    if (g_run != WSMOD_GPU_TIMER_NONE) {
        g_runs[g_run].draws++;
    }
    g_window_draws++;
    return g_window_detail;
}

/// Before each of the game's draws: a terrain draw is made with the shader that has detail (with debug_log_cost,
/// only in the windows that draw with it).
///
/// @param c  The context the draw is on; only the game's immediate context is followed.
/// @return The patched shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    if (c != atomic_load_explicit(&g_context, memory_order_relaxed)) {
        return nullptr;
    }
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    ID3D11PixelShader* detail = bound ? detail_for(bound) : nullptr;
    WSMOD_RELEASE(bound); // the context keeps it, and g_last_shader holds a reference
    if (g_log_cost && !cost_step(c, detail != nullptr)) {
        return nullptr;
    }
    return detail;
}

/// Before each of the game's draws recorded on another thread (parallel_draws): a terrain draw is made with the
/// shader that has detail, as on the immediate context. Thread-safe: no cache. With debug_log_cost, the draw is
/// counted in its recording's session, and made with detail or without as the window has it (the window changes only
/// on the thread that renders, between recordings).
///
/// @param c        The deferred context the draw is recorded on.
/// @param session  The recording's Session from recording_begin, or nullptr (without debug_log_cost).
/// @param draw     The draw (not used).
/// @return The patched shader, or nullptr to draw with the game's.
static ID3D11PixelShader* before_recorded_draw(ID3D11DeviceContext* c, void* session,
                                               [[maybe_unused]] const WSModD3D11Draw* draw) {
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    ID3D11PixelShader* detail = bound ? kept_detail(bound) : nullptr;
    WSMOD_RELEASE(bound); // the context keeps it
    Session* counts = session;
    if (!counts) {
        return detail;
    }
    if (!detail) {
        counts->other++;
        return nullptr;
    }
    counts->terrain++;
    return g_window_detail ? detail : nullptr;
}

/// With debug_log_cost, before each recording (parallel_draws): a session to count its draws in.
///
/// @param immediate  The immediate context (not used).
/// @param deferred   The deferred context that records (not used).
/// @return The session, or nullptr without debug_log_cost or when all MAX_SESSIONS are taken.
static void* recording_begin([[maybe_unused]] ID3D11DeviceContext* immediate,
                             [[maybe_unused]] ID3D11DeviceContext* deferred) {
    if (!g_log_cost || g_session_count == MAX_SESSIONS) {
        return nullptr;
    }
    Session* session = &g_sessions[g_session_count++];
    session->terrain = 0;
    session->other = 0;
    return session;
}

/// With debug_log_cost, before the recordings are played back: ends the immediate context's run, counts the
/// terrain draws into the window, and times a playback of terrain draws only.
///
/// @param immediate  The immediate context.
static void before_played_back(ID3D11DeviceContext* immediate) {
    if (!g_log_cost) {
        return;
    }
    end_run(immediate); // a run of the immediate context's own ends where the playback starts
    uint32_t terrain = 0;
    uint32_t other = 0;
    for (size_t i = 0; i < g_session_count; i++) {
        terrain += g_sessions[i].terrain;
        other += g_sessions[i].other;
    }
    if (terrain == 0) {
        return;
    }
    g_window_draws += terrain; // drawn the window's way, timed or not
    if (other > 0) {
        g_mixed++;
        return;
    }
    g_playback = wsmod_gpu_timer_begin(g_timer, immediate);
    if (g_playback != WSMOD_GPU_TIMER_NONE) {
        g_runs[g_playback].with_detail = g_window_detail;
        g_runs[g_playback].draws = terrain;
    }
}

/// After they were played back: the timing ends, the next recordings start with no sessions, and with
/// debug_log_cost a full window gives way to the next.
///
/// @param immediate  The immediate context.
static void after_played_back(ID3D11DeviceContext* immediate) {
    g_session_count = 0;
    if (g_playback != WSMOD_GPU_TIMER_NONE) {
        wsmod_gpu_timer_end(g_timer, immediate, g_playback);
        g_playback = WSMOD_GPU_TIMER_NONE;
        wsmod_gpu_timer_collect(g_timer, immediate, timed, nullptr);
    }
    if (g_log_cost) {
        next_window_if_full();
    }
}

/// When the game makes its device: the GPU timer for debug_log_cost, and the immediate context, to tell its draws
/// apart.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    if (g_log_cost) {
        g_timer = wsmod_gpu_timer_create(device, TIMINGS, "terrain_fine_detail");
        g_log_cost = g_timer != nullptr;
    }
    atomic_store(&g_context, immediate);
    wsmod_log("terrain_fine_detail: the game made its D3D11 device; waiting for its terrain shaders");
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .pixel_shader_made = pixel_shader_made, .before_draw = before_draw,
        .before_recorded_draw = before_recorded_draw, .recording_begin = recording_begin,
        .before_played_back = before_played_back, .after_played_back = after_played_back,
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
        .diagnostics_settings = WSMOD_TERRAIN_FINE_DETAIL_DIAGNOSTICS_SETTINGS,
        .keys = WSMOD_TERRAIN_FINE_DETAIL_KEYS,
        .apply = apply,
    };
