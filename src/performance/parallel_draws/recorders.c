// recorders.c - the recorders and one fork (see recorders.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "recorders.h"

#include "context_state.h"
#include "game_locks.h"
#include "game_renderer.h"

#include "../../platform/d3d11_hooks.h"
#include "../../platform/log.h"

#include <stdatomic.h>
#include <string.h>

/// One thread's share of the recording: a copy of the renderer on its own deferred context, and the calls it draws.
typedef struct {
    WSModRendererCopy* copy;
    HANDLE thread; ///< nullptr for the main thread's.
    HANDLE start; ///< Set to wake the thread for a fork.
    WSModWorkRange share; ///< The calls it draws.
    ID3D11CommandList* list; ///< What it recorded, for the main thread to play back.
    HRESULT result;
    uint32_t failures; ///< Constants its copy could not hand out.
    int64_t began; ///< Performance-counter ticks when it started recording,
    int64_t ended; ///< and when its command list was finished.
} Recorder;

static Recorder g_recorders[WSMOD_MAX_RECORDERS];
static size_t g_recorder_count;
static WSModRouter* g_router;
static WSModContextState* g_state; ///< The immediate context's state at the fork.
static atomic_long g_pending; ///< Threads still recording; the last one sets g_done.
static HANDLE g_done;
/// The fork's renderer, which every recorder copies, and what each records.
static uint8_t* g_fork_renderer;
static WSModRecordRange* g_record;

int64_t wsmod_recorders_ticks() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

/// Draws a recorder's share through its copy, from the state at the fork, into its command list.
static void record_share(Recorder* recorder) {
    recorder->began = wsmod_recorders_ticks();
    ID3D11DeviceContext1* deferred = wsmod_renderer_copy_context(recorder->copy);
    wsmod_context_state_write(g_state, deferred);
    wsmod_renderer_copy_refresh(recorder->copy, g_fork_renderer);
    wsmod_router_set_thread_copy(g_router, wsmod_renderer_copy_object(recorder->copy));
    g_record(recorder->share.first, recorder->share.end);
    wsmod_router_set_thread_copy(g_router, nullptr);
    recorder->list = nullptr;
    recorder->result = ID3D11DeviceContext1_FinishCommandList(deferred, FALSE, &recorder->list);
    wsmod_renderer_copy_drop_references(recorder->copy);
    recorder->failures = wsmod_renderer_copy_failures(recorder->copy);
    recorder->ended = wsmod_recorders_ticks();
}

/// A recording thread: records its share each time it is woken, and the last one to finish wakes the main thread.
/// Runs for as long as the process does.
[[noreturn]] static DWORD WINAPI recorder_thread(void* parameter) {
    Recorder* recorder = parameter;
    for (;;) {
        WaitForSingleObject(recorder->start, INFINITE);
        record_share(recorder);
        if (atomic_fetch_sub_explicit(&g_pending, 1, memory_order_acq_rel) == 1) {
            SetEvent(g_done);
        }
    }
}

/// Makes a recorder: its copy and, unless it is the main thread's, its thread.
///
/// @return False if something could not be made; the reason is logged.
static bool make_recorder(Recorder* recorder, ID3D11Device* device, const bool with_thread) {
    recorder->copy = wsmod_renderer_copy_create(device, wsmod_router_copy_vtable(g_router));
    if (!recorder->copy) {
        return false;
    }
    // the graphics features (terrain_fine_detail's ground grain) are told about the draws recorded on it
    ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(recorder->copy);
    if (!wsmod_d3d11_watch_deferred(deferred)) {
        wsmod_log("parallel_draws: the graphics features are not told about the draws recorded on other threads");
    }
    if (!with_thread) {
        return true;
    }
    recorder->start = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    recorder->thread = recorder->start ? CreateThread(nullptr, 0, recorder_thread, recorder, 0, nullptr) : nullptr;
    if (!recorder->thread) {
        wsmod_log("parallel_draws: could not start a recording thread (error %lu)", GetLastError());
        return false;
    }
    wsmod_game_locks_add_recording_thread(GetThreadId(recorder->thread)); // before it is first woken
    return true;
}

bool wsmod_recorders_make(ID3D11Device* device, WSModRouter* router, const uint32_t threads) {
    g_router = router;
    g_state = wsmod_context_state_create();
    g_done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!g_state || !g_done || !make_recorder(&g_recorders[0], device, false)) {
        return false;
    }
    g_recorder_count = 1;
    while (g_recorder_count < 1 + (size_t)threads && g_recorder_count < WSMOD_MAX_RECORDERS &&
        make_recorder(&g_recorders[g_recorder_count], device, true)) {
        g_recorder_count++;
    }
    return true;
}

size_t wsmod_recorders_count() {
    return g_recorder_count;
}

bool wsmod_recorders_fork(const size_t count, const size_t recorders, WSModRecordRange* record,
                          WSModWorkWeight* weight, const void* context, WSModForkReport* report) {
    uint8_t* renderer = wsmod_game_renderer_object();
    ID3D11DeviceContext1* immediate;
    memcpy(&immediate, renderer + WSMOD_RENDERER_CONTEXT1, sizeof immediate);
    g_record = record;

    report->start = wsmod_recorders_ticks();
    void* holder = nullptr;
    wsmod_game_renderer_lock(&holder);
    wsmod_context_state_read(g_state, immediate);
    wsmod_game_renderer_unlock(&holder);
    g_fork_renderer = renderer;
    WSModWorkRange shares[WSMOD_MAX_RECORDERS];
    wsmod_work_share(count, recorders, weight, context, shares);
    for (size_t i = 0; i < recorders; i++) {
        g_recorders[i].share = shares[i];
        ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(g_recorders[i].copy);
        wsmod_d3d11_recording_begin((ID3D11DeviceContext*)immediate, deferred);
    }
    report->forked = wsmod_recorders_ticks();

    wsmod_game_locks_set_recording(recorders > 1);
    atomic_store_explicit(&g_pending, (long)(recorders - 1), memory_order_release);
    for (size_t i = 1; i < recorders; i++) {
        SetEvent(g_recorders[i].start);
    }
    record_share(&g_recorders[0]);
    if (recorders > 1) {
        WaitForSingleObject(g_done, INFINITE);
    }
    wsmod_game_locks_set_recording(false);
    wsmod_game_locks_finish_deferred(); // the loads the recording threads found unfinished, finished here
    wsmod_context_state_clear(g_state); // each deferred context holds its own references now
    report->recorded = wsmod_recorders_ticks();

    bool all_finished = true;
    uint32_t growth[WSMOD_RENDERER_COUNTS] = {};
    for (size_t i = 0; i < recorders; i++) {
        wsmod_renderer_copy_count_growth(g_recorders[i].copy, growth);
    }
    wsmod_game_renderer_lock(&holder);
    wsmod_renderer_copy_add_counts(renderer, growth); // the game's counts include the recorded draws
    for (size_t i = 0; i < recorders; i++) {
        if (SUCCEEDED(g_recorders[i].result)) {
            ID3D11DeviceContext1_ExecuteCommandList(immediate, g_recorders[i].list, TRUE);
        }
        else {
            all_finished = false;
        }
    }
    wsmod_game_renderer_unlock(&holder);
    for (size_t i = 0; i < recorders; i++) {
        ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(g_recorders[i].copy);
        wsmod_d3d11_recording_end((ID3D11DeviceContext*)immediate, deferred);
    }
    wsmod_d3d11_played_back((ID3D11DeviceContext*)immediate); // what was played back drew into the bound targets

    report->calls = count;
    report->recorders = recorders;
    report->failures = 0;
    for (size_t i = 0; i < recorders; i++) {
        Recorder* r = &g_recorders[i];
        if (r->list) {
            ID3D11CommandList_Release(r->list);
            r->list = nullptr;
        }
        report->failures += r->failures;
        report->shares[i] = r->share;
        report->began[i] = r->began;
        report->ended[i] = r->ended;
    }
    report->end = wsmod_recorders_ticks();
    return all_finished;
}

WSModRendererCopy* wsmod_recorders_copy_of(const void* renderer) {
    for (size_t i = 0; i < g_recorder_count; i++) {
        if (wsmod_renderer_copy_is(g_recorders[i].copy, renderer)) {
            return g_recorders[i].copy;
        }
    }
    return nullptr;
}

uint8_t* wsmod_recorders_fork_renderer() {
    return g_fork_renderer;
}

int wsmod_recorders_thread_index() {
    const DWORD self = GetCurrentThreadId();
    for (size_t i = 1; i < g_recorder_count; i++) {
        if (g_recorders[i].thread && GetThreadId(g_recorders[i].thread) == self) {
            return (int)i;
        }
    }
    return -1;
}
