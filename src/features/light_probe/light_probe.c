// light_probe.c - watching the lighting's draws, timing them and logging their constants (see light_probe.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "light_probe.h"

#include "light_facts.h"
#include "options.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/constants.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/marks.h"
#include "../../platform/d3d11/readback.h"
#include "../../platform/d3d11/textures.h"
#include "../../platform/d3d11/timer.h"
#include "../../platform/files.h"
#include "../../platform/game/lighting_shaders.h"
#include "../../platform/game/scene_view.h"
#include "../../platform/log.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

// which of the game's shaders a shader is, is noted on it (a Mark)
static constexpr GUID SHADER_GUID = {
        .Data1 = 0x7c1e55d2, .Data2 = 0x0b7f, .Data3 = 0x4a0e, .Data4 = {0x93, 0x5d, 0x2a, 0xf1, 0x60, 0xc8, 0x14, 0xbe}
    };

/// What is noted on a shader.
typedef struct {
    WSModLightingShader lighting; ///< Role WSMOD_LIGHTING_NONE for WorldPS.
    int32_t world; ///< WorldPS's variant (the last colour pass), or -1.
} Mark;

static_assert(sizeof(Mark) <= WSMOD_D3D11_MARK_MAX_BYTES, "a mark is read through the cache");

// WorldPS's DXBC checksums (bytes 4-19 of the bytecode), from WorldPS.ps_4_0.sho: without and with a grading table
static constexpr size_t CHECKSUM_AT = 4;
static constexpr size_t CHECKSUM_SIZE = 16;
static const uint8_t WORLD_CHECKSUMS[2][CHECKSUM_SIZE] = {
        {0x37, 0x59, 0x7e, 0x1d, 0x35, 0xd6, 0x2f, 0xfb, 0x82, 0xf3, 0x51, 0x27, 0x56, 0xde, 0x34, 0xcc},
        {0xbd, 0x07, 0x61, 0x45, 0xc7, 0xce, 0xbc, 0x46, 0xe8, 0x56, 0x2e, 0x66, 0xf8, 0x8d, 0x91, 0x34},
    };

static const char* const KIND_NAMES[WSMOD_LIGHT_KINDS] = {
        "none", "sun and sky", "sun and sky on plants", "sun and sky on water", "lamps",
    };

/// The draws a snapshot holds, and of them how many lamps at most.
static constexpr size_t MAX_DRAWS = 16;
static constexpr uint32_t MAX_LAMPS = 6;
/// The rows of a draw's two constant buffers that are kept.
static constexpr UINT FIRST_ROWS = 22;
static constexpr UINT SECOND_ROWS = 15;
static constexpr UINT ROW_BYTES = 16;
static constexpr UINT DRAW_BYTES = (FIRST_ROWS + SECOND_ROWS) * ROW_BYTES;
static_assert(SECOND_ROWS >= WSMOD_SUN_ROWS, "wsmod_sun_facts reads these");
/// The textures whose formats are noted: the G-buffer and the depth.
static constexpr UINT TEXTURES = 4;
/// Snapshots on their way back at once.
static constexpr size_t SNAPSHOTS = 2;
/// Timed stretches in flight.
static constexpr size_t TIMER_SLOTS = 256;

/// One draw of a snapshot.
typedef struct {
    Mark mark;
    WSModLightKind kind;
    uintptr_t target; ///< Its render target's texture, as an identity only.
    UINT width; ///< The target's size.
    UINT height;
    DXGI_FORMAT target_format; ///< The view's.
    DXGI_FORMAT texture_formats[TEXTURES]; ///< The views' in t0-t3; DXGI_FORMAT_UNKNOWN: none.
    UINT first_bytes; ///< How much of each constant buffer was copied.
    UINT second_bytes;
} SnapshotDraw;

/// One frame's lighting.
typedef struct {
    SnapshotDraw draws[MAX_DRAWS];
    size_t count;
    uint32_t lamps; ///< Lamp draws in the frame, kept or not.
    float camera[3]; ///< Where the camera was.
} Snapshot;

/// Where a scene keeps its camera's place.
static constexpr size_t SCENE_CAMERA = 0x390;

static WSModLightProbeOptions g_options;
static WSModFileSwitch g_trigger;

// everything below: only on the thread that renders
static ID3D11DeviceContext* g_context;
static ID3D11DeviceContext1* g_context1;
static WSModD3D11Constants* g_constants;
static WSModD3D11Readback* g_readback;
static WSModD3D11MarkCache g_cache;
static Snapshot g_snapshots[SNAPSHOTS]; ///< What each readback slot's constants belong to.
static int g_taking = WSMOD_D3D11_READBACK_NONE; ///< The slot of the snapshot being taken this frame.
static bool g_due; ///< The next frame is to be taken.
static uint64_t g_next_ms;
static uintptr_t g_first_target; ///< The first target sun and sky were drawn into this frame.

// the times
static WSModGpuTimer* g_timer;
static WSModLightKind g_slot_kinds[TIMER_SLOTS];
static WSModLightKind g_open_kind; ///< The stretch being timed; WSMOD_LIGHT_NONE: none.
static int g_open_slot = WSMOD_GPU_TIMER_NONE;
static double g_ms[WSMOD_LIGHT_KINDS]; ///< Since the last log.
static uint32_t g_missed; ///< Stretches that found no free slot.
static uint32_t g_frames;

/// When the game makes a pixel shader: notes on it which lighting shader, or WorldPS, it is.
///
/// @param device    The game's device (not used).
/// @param bytecode  The bytecode the game passed to CreatePixelShader.
/// @param size      Its size in bytes.
/// @param shader    The shader.
static void pixel_shader_made([[maybe_unused]] ID3D11Device* device, const void* bytecode, const SIZE_T size,
                              ID3D11PixelShader* shader) {
    Mark mark = {.lighting = wsmod_lighting_shader(bytecode, size), .world = -1};
    if (bytecode && size >= CHECKSUM_AT + CHECKSUM_SIZE) {
        const uint8_t* checksum = (const uint8_t*)bytecode + CHECKSUM_AT;
        for (int32_t variant = 0; variant < 2; variant++) {
            if (memcmp(checksum, WORLD_CHECKSUMS[variant], CHECKSUM_SIZE) == 0) {
                mark.world = variant;
            }
        }
    }
    if (mark.lighting.role != WSMOD_LIGHTING_NONE || mark.world >= 0) {
        wsmod_d3d11_mark_set((ID3D11DeviceChild*)shader, &SHADER_GUID, &mark, sizeof mark);
    }
}

/// Ends the stretch being timed, if any.
static void end_stretch() {
    wsmod_gpu_timer_end(g_timer, g_context, g_open_slot);
    g_open_slot = WSMOD_GPU_TIMER_NONE;
    g_open_kind = WSMOD_LIGHT_NONE;
}

/// Follows the timing: draws of one kind in a row are one stretch.
///
/// @param kind  What the next draw is.
static void time_kind(const WSModLightKind kind) {
    if (kind == g_open_kind) {
        return;
    }
    end_stretch();
    if (kind == WSMOD_LIGHT_NONE) {
        return;
    }
    g_open_kind = kind;
    g_open_slot = wsmod_gpu_timer_begin(g_timer, g_context);
    if (g_open_slot == WSMOD_GPU_TIMER_NONE) {
        g_missed++;
        return;
    }
    g_slot_kinds[g_open_slot] = kind;
}

/// Adds a finished timing to its kind's sum (WSModGpuTimed).
///
/// @param slot    The timer slot.
/// @param ms      The GPU's time.
/// @param unused  Nothing.
static void timed(const int slot, const double ms, [[maybe_unused]] void* unused) {
    g_ms[g_slot_kinds[slot]] += ms;
}

/// Notes the formats of the views the draw reads in t0-t3.
///
/// @param c     The immediate context.
/// @param draw  Receives them.
static void note_textures(ID3D11DeviceContext* c, SnapshotDraw* draw) {
    ID3D11ShaderResourceView* views[TEXTURES] = {};
    ID3D11DeviceContext_PSGetShaderResources(c, 0, TEXTURES, views);
    for (UINT i = 0; i < TEXTURES; i++) {
        if (views[i]) {
            D3D11_SHADER_RESOURCE_VIEW_DESC desc;
            ID3D11ShaderResourceView_GetDesc(views[i], &desc);
            draw->texture_formats[i] = desc.Format;
            ID3D11ShaderResourceView_Release(views[i]);
        }
    }
}

/// Takes a draw into the snapshot: what it is and, on the GPU, its two constant buffers. A sun and sky draw like one
/// taken already (the same variant on the same target) is left out, and lamps after the first few.
///
/// @param c     The immediate context, at the draw.
/// @param seen  What the draw is.
static void take_draw(ID3D11DeviceContext* c, const SnapshotDraw* seen) {
    Snapshot* snapshot = &g_snapshots[g_taking];
    const bool lamp = seen->mark.lighting.role == WSMOD_LIGHTING_POINT;
    if (lamp) {
        snapshot->lamps++;
    }
    if (seen->mark.lighting.role == WSMOD_LIGHTING_FILL || (lamp && snapshot->lamps > MAX_LAMPS) ||
        snapshot->count == MAX_DRAWS) {
        return;
    }
    for (size_t i = 0; i < snapshot->count && !lamp; i++) {
        const SnapshotDraw* taken = &snapshot->draws[i];
        if (taken->target == seen->target && taken->mark.world == seen->mark.world &&
            taken->mark.lighting.role == seen->mark.lighting.role &&
            taken->mark.lighting.variant == seen->mark.lighting.variant) {
            return;
        }
    }
    SnapshotDraw* draw = &snapshot->draws[snapshot->count];
    *draw = *seen;
    note_textures(c, draw);
    ID3D11Buffer* to = (ID3D11Buffer*)wsmod_d3d11_readback_resource(g_readback, g_taking);
    const UINT at = (UINT)snapshot->count * DRAW_BYTES;
    draw->first_bytes = wsmod_d3d11_constants_copy(g_constants, c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 0, 0, to,
                                                   at, FIRST_ROWS * ROW_BYTES);
    draw->second_bytes = wsmod_d3d11_constants_copy(g_constants, c, g_context1, WSMOD_D3D11_CONSTANTS_PIXEL, 1, 0, to,
                                                    at + FIRST_ROWS * ROW_BYTES, SECOND_ROWS * ROW_BYTES);
    snapshot->count++;
}

/// Works out what a marked draw is made into, and which part of the lighting it is.
///
/// @param c     The immediate context, at the draw.
/// @param mark  Its shader's mark.
/// @param seen  Receives it.
static void look_at_draw(ID3D11DeviceContext* c, const Mark* mark, SnapshotDraw* seen) {
    memset(seen, 0, sizeof *seen);
    seen->mark = *mark;
    ID3D11RenderTargetView* target = nullptr;
    ID3D11DeviceContext_OMGetRenderTargets(c, 1, &target, nullptr);
    D3D11_TEXTURE2D_DESC desc;
    ID3D11Texture2D* texture = wsmod_d3d11_view_texture((ID3D11View*)target, &desc);
    if (texture) {
        D3D11_RENDER_TARGET_VIEW_DESC view;
        ID3D11RenderTargetView_GetDesc(target, &view);
        seen->target = (uintptr_t)texture;
        seen->width = desc.Width;
        seen->height = desc.Height;
        seen->target_format = view.Format;
    }
    WSMOD_RELEASE(texture);
    WSMOD_RELEASE(target);
    D3D11_VIEWPORT viewport = {};
    UINT viewports = 1;
    ID3D11DeviceContext_RSGetViewports(c, &viewports, &viewport);
    WSModLightDraw draw = {
            .shader = mark->lighting, .viewport_width = viewport.Width, .viewport_height = viewport.Height,
            .target_width = seen->width, .target_height = seen->height, .first_target = true,
        };
    seen->kind = wsmod_light_kind(&draw);
    if (seen->kind == WSMOD_LIGHT_SUN) {
        if (g_first_target == 0) {
            g_first_target = seen->target;
        }
        draw.first_target = seen->target == g_first_target;
        seen->kind = wsmod_light_kind(&draw);
    }
}

/// Before each of the game's draws: follows the timing, and takes the draw into a snapshot being taken.
///
/// @param c  The immediate context.
/// @return nullptr: the game's shader is drawn.
static ID3D11PixelShader* before_draw(ID3D11DeviceContext* c) {
    ID3D11PixelShader* bound = nullptr;
    ID3D11DeviceContext_PSGetShader(c, &bound, nullptr, nullptr);
    Mark mark;
    const bool marked = wsmod_d3d11_mark_cached(&g_cache, (ID3D11DeviceChild*)bound, &SHADER_GUID, &mark, sizeof mark);
    WSMOD_RELEASE(bound);
    if (!marked) {
        time_kind(WSMOD_LIGHT_NONE);
        return nullptr;
    }
    SnapshotDraw seen;
    look_at_draw(c, &mark, &seen);
    time_kind(seen.kind);
    if (g_taking != WSMOD_D3D11_READBACK_NONE && (seen.kind != WSMOD_LIGHT_NONE || mark.world >= 0)) {
        take_draw(c, &seen);
    }
    return nullptr;
}

/// Before recorded draws are played back: they are not the lighting's.
///
/// @param immediate  The immediate context (not used).
static void before_played_back([[maybe_unused]] ID3D11DeviceContext* immediate) {
    time_kind(WSMOD_LIGHT_NONE);
}

/// Logs rows of constants, four to a line.
///
/// @param name   The constant buffer.
/// @param rows   Its rows.
/// @param count  How many.
static void log_rows(const char* name, const float rows[][4], const UINT count) {
    char line[700];
    for (UINT first = 0; first < count; first += 4) {
        size_t used = 0;
        for (UINT row = first; row < first + 4 && row < count; row++) {
            const int written = snprintf(line + used, sizeof line - used, " [%u] %.5g %.5g %.5g %.5g", row,
                                         (double)rows[row][0], (double)rows[row][1], (double)rows[row][2],
                                         (double)rows[row][3]);
            if (written < 0 || (size_t)written >= sizeof line - used) {
                break;
            }
            used += (size_t)written;
        }
        wsmod_log("light_probe:     %s%s", name, line);
    }
}

/// Logs one draw of a snapshot.
///
/// @param draw   The draw.
/// @param bytes  Its constants, as take_draw laid them out.
static void log_draw(const SnapshotDraw* draw, const uint8_t* bytes) {
    float first[FIRST_ROWS][4];
    float second[SECOND_ROWS][4];
    memcpy(first, bytes, sizeof first);
    memcpy(second, bytes + sizeof first, sizeof second);
    const bool world = draw->mark.world >= 0;
    const bool lamp = draw->mark.lighting.role == WSMOD_LIGHTING_POINT;
    wsmod_log("light_probe:   %s, variant %d, into %p %ux%u format %d; reads formats %d %d %d %d",
              world ? "last colour pass" : lamp ? "lamp" : KIND_NAMES[draw->kind],
              world ? draw->mark.world : draw->mark.lighting.variant, (void*)draw->target, draw->width, draw->height,
              (int)draw->target_format, (int)draw->texture_formats[0], (int)draw->texture_formats[1],
              (int)draw->texture_formats[2], (int)draw->texture_formats[3]);
    if (!world && !lamp && draw->second_bytes >= WSMOD_SUN_ROWS * ROW_BYTES) {
        WSModSunFacts facts;
        wsmod_sun_facts(second, &facts);
        wsmod_log("light_probe:     sun %.3f %.3f %.3f (%.3f), to it %.2f %.2f %.2f, shadows lifted %.2f; sky on "
                  "average %.3f %.3f %.3f (%.3f); sun / sky %.2f", (double)facts.sun[0], (double)facts.sun[1],
                  (double)facts.sun[2], (double)facts.sun_brightness, (double)facts.to_sun[0], (double)facts.to_sun[1],
                  (double)facts.to_sun[2], (double)facts.shadow_lift, (double)facts.sky[0], (double)facts.sky[1],
                  (double)facts.sky[2], (double)facts.sky_brightness, (double)facts.sun_to_sky);
    }
    log_rows("b0", first, draw->first_bytes / ROW_BYTES);
    log_rows("b1", second, draw->second_bytes / ROW_BYTES);
}

/// Logs the times since the last log, and starts them again from 0.
static void log_times() {
    const double frames = g_frames ? (double)g_frames : 1.0;
    wsmod_log("light_probe: GPU ms a frame over %u frames: sun and sky %.3f, on plants %.3f, on water %.3f, lamps %.3f"
              " (%u stretches not timed)", g_frames, g_ms[WSMOD_LIGHT_SUN] / frames,
              g_ms[WSMOD_LIGHT_SUN_PLANTS] / frames, g_ms[WSMOD_LIGHT_WATER] / frames, g_ms[WSMOD_LIGHT_LAMPS] / frames,
              g_missed);
    memset(g_ms, 0, sizeof g_ms);
    g_frames = 0;
    g_missed = 0;
}

/// Logs the snapshots that have arrived.
static void log_arrived() {
    D3D11_MAPPED_SUBRESOURCE mapped;
    const int slot = wsmod_d3d11_readback_map(g_readback, g_context, &mapped);
    if (slot == WSMOD_D3D11_READBACK_NONE) {
        return;
    }
    const Snapshot* snapshot = &g_snapshots[slot];
    wsmod_log("light_probe: a frame's lighting, camera at %.1f %.1f %.1f, %u lamp draws", (double)snapshot->camera[0],
              (double)snapshot->camera[1], (double)snapshot->camera[2], snapshot->lamps);
    for (size_t i = 0; i < snapshot->count; i++) {
        log_draw(&snapshot->draws[i], (const uint8_t*)mapped.pData + i * DRAW_BYTES);
    }
    wsmod_d3d11_readback_unmap(g_readback, g_context, slot);
}

/// Before the game shows a frame: ends what was taken of it, logs what has arrived and has the next frame taken when
/// it is time.
///
/// @param swap_chain  The swap chain (not used).
static void before_present([[maybe_unused]] IDXGISwapChain* swap_chain) {
    if (!g_context) {
        return;
    }
    time_kind(WSMOD_LIGHT_NONE);
    wsmod_gpu_timer_collect(g_timer, g_context, timed, nullptr);
    g_frames++;
    g_first_target = 0;
    if (g_taking != WSMOD_D3D11_READBACK_NONE) {
        if (g_snapshots[g_taking].count > 0) { // else a frame without a scene: the next one is taken
            wsmod_d3d11_readback_end(g_readback, g_context, g_taking);
            g_due = false;
        }
        g_taking = WSMOD_D3D11_READBACK_NONE;
    }
    log_arrived();
    const uint64_t now_ms = GetTickCount64();
    if (now_ms >= g_next_ms) {
        g_next_ms = now_ms + (uint64_t)g_options.every_seconds * 1000;
        log_times();
        g_due = true;
    }
    if (wsmod_file_switch_triggered(&g_trigger, now_ms)) {
        g_due = true;
    }
    const uint8_t* scene = wsmod_scene_view_world();
    if (!g_due || !scene) {
        return;
    }
    g_taking = wsmod_d3d11_readback_begin(g_readback);
    if (g_taking != WSMOD_D3D11_READBACK_NONE) {
        Snapshot* snapshot = &g_snapshots[g_taking];
        memset(snapshot, 0, sizeof *snapshot);
        memcpy(snapshot->camera, scene + SCENE_CAMERA, sizeof snapshot->camera);
    }
}

/// When the game makes its device: the timer, the copier and the buffers the constants come back in.
///
/// @param device     The game's device.
/// @param immediate  Its immediate context.
static void device_made(ID3D11Device* device, ID3D11DeviceContext* immediate) {
    g_context1 = wsmod_d3d11_context1(immediate);
    g_constants = wsmod_d3d11_constants_create(device);
    g_timer = wsmod_gpu_timer_create(device, TIMER_SLOTS, "light_probe");
    g_readback = wsmod_d3d11_readback_create_buffers(device, (UINT)MAX_DRAWS * DRAW_BYTES, SNAPSHOTS);
    if (!g_readback) {
        wsmod_log("light_probe: could not make the buffers for the constants: only the times are logged");
    }
    g_context = immediate;
}

/// When the game replaces its device: nothing more is told.
static void device_lost() {
    g_context = nullptr;
}

static const WSModD3D11Listener LISTENER = {
        .device_made = device_made, .device_lost = device_lost, .pixel_shader_made = pixel_shader_made,
        .before_draw = before_draw, .before_present = before_present, .before_played_back = before_played_back,
    };

/// Reads the settings, checks the game's code (before others hook it) and asks to be told about the draws.
///
/// @param settings  The [light_probe] section.
static void apply(const WSModIniSection* settings) {
    char error[160];
    if (!wsmod_light_probe_options_read(settings, &g_options, error, sizeof error)) {
        wsmod_log("light_probe: [light_probe] rejected, nothing watched (%s)", error);
        return;
    }
    if (!wsmod_scene_view_known()) {
        wsmod_log("light_probe: the scene's code is not the build this knows, nothing watched");
        return;
    }
    (void)wsmod_file_switch_init(&g_trigger, "wsmod\\light_snapshot", 500);
    if (!wsmod_d3d11_listen("light_probe", &LISTENER)) {
        return;
    }
    wsmod_log("light_probe: logging a frame's lighting every %u seconds, and when wsmod\\light_snapshot is made",
              g_options.every_seconds);
}

const WSModFeature wsmod_light_probe_feature = {
        .name = "light_probe",
        .enabled_by_default = false,
        .description = WSMOD_LIGHT_PROBE_DESCRIPTION,
        .default_settings = WSMOD_LIGHT_PROBE_DEFAULT_SETTINGS,
        .keys = WSMOD_LIGHT_PROBE_KEYS,
        .apply = apply,
    };
