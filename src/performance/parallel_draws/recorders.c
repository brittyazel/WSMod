// recorders.c - the recorders and one fork (see recorders.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "recorders.h"

#include "game_locks.h"
#include "game_renderer.h"

#include "../../platform/clock.h"
#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/d3d11/state.h"
#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../platform/spin.h"
#include "../../platform/worker_pool.h"

#include <stdatomic.h>
#include <string.h>

/// One thread's share of the recording: a copy of the renderer on its own deferred context, and the calls it draws.
typedef struct {
    WSModRendererCopy* copy; ///< Its copy of the renderer, on its own deferred context.
    WSModWorkRange share; ///< The calls it is given (SHARES), or, in the other ways, how many it drew (from 0).
    ID3D11CommandList* list; ///< What it recorded (SHARES and ANY_ORDER), for the main thread to play back.
    HRESULT result; ///< FinishCommandList's result for `list`.
    uint32_t failures; ///< Constants its copy could not hand out, over all its lists.
    /// How much its copy's running counts grew, over all its lists (each refresh starts the copy's own again).
    uint32_t growth[WSMOD_RENDERER_COUNTS];
    int64_t began; ///< Performance-counter ticks when it started recording,
    int64_t ended; ///< and when its last command list was finished.
} Recorder;

static Recorder g_recorders[WSMOD_MAX_RECORDERS];
static size_t g_recorder_count;
static bool g_said_failures; ///< Constants that could not be handed out are logged once.
static WSModWorkerPool* g_pool; ///< Recorder i (from 1) is drawn by its thread i.
static WSModRouter* g_router;
static WSModD3D11State* g_state; ///< The immediate context's state at the fork.
/// The fork's renderer, which every recorder copies, and what each records.
static uint8_t* g_fork_renderer;
static WSModRecordRange* g_record;

/// The fork's way (WSModForkWay), written before the pool's threads are woken.
static WSModForkWay g_way;

// ORDERED_PIECES: the recorders take pieces from g_next_piece; each piece's list goes in its place
/// About this many pieces for each recorder: each costs a command list of its own (writing the state, refreshing the
/// copy, finishing the list and playing it back).
static constexpr size_t PIECES_PER_RECORDER = 3;
/// The fewest calls in a piece.
static constexpr size_t MIN_PIECE = 16;
/// Played back as recorded (see wsmod_recorders_make), about this many pieces for each recording thread: the thread
/// that renders waits for the first ones before it can start, so they are smaller; each costs a command list.
static constexpr size_t STREAMED_PIECES_PER_THREAD = 4;
static constexpr size_t MAX_PIECES = WSMOD_MAX_RECORDERS *
    (STREAMED_PIECES_PER_THREAD > PIECES_PER_RECORDER ? STREAMED_PIECES_PER_THREAD : PIECES_PER_RECORDER);
static WSModWorkRange g_pieces[MAX_PIECES];
static ID3D11CommandList* g_piece_lists[MAX_PIECES];
static HRESULT g_piece_results[MAX_PIECES];
/// Set (release) once a piece's list and result are written, for the thread that renders to play it back.
static atomic_bool g_piece_ready[MAX_PIECES];
static size_t g_piece_count;
static atomic_size_t g_next_piece;

// Playing the pieces back as they are recorded: when the driver does not record command lists (Windows' runtime then
// plays each one back by sending its calls to the driver again, on the thread that renders, which costs as much as
// recording it), the thread that renders records nothing and plays each piece back, in order, as soon as it is done.
/// Whether the driver records command lists itself (D3D11_FEATURE_THREADING's DriverCommandLists).
static bool g_driver_lists;
/// The file whose presence makes the forks play back the other way than the driver's default, to compare (and to
/// test playing back as recorded where the driver records command lists), and how often it is looked for.
#define OTHER_PLAYBACK_PATH "wsmod\\parallel_draws_other_playback"
static constexpr uint64_t OTHER_PLAYBACK_CHECK_MS = 1000;
static WSModFileSwitch g_other_playback;
/// Rounds of waiting for a piece that only pause the CPU before each yields: a piece takes tens of microseconds.
static constexpr uint32_t PIECE_PAUSE_ROUNDS = 4096;

// ANY_ORDER: the recorders take runs of g_chunk calls from g_next until g_count is reached
/// About this many runs for each recorder, so that one slowed down (sharing its core) takes fewer.
static constexpr size_t RUNS_PER_RECORDER = 8;
/// The fewest calls in a run: each run's first call sets all of its state.
static constexpr size_t MIN_RUN = 4;
static size_t g_count;
static size_t g_chunk;
static atomic_size_t g_next;
static WSModWorkWeight* g_weight;
static const void* g_weight_context;

/// A recorder's calls in a fork in any order: runs taken from the shared count until none is left; its share is
/// set to how many calls it drew (from 0) and their weight, for the cost log.
///
/// @param recorder  The recorder.
static void record_taken_runs(Recorder* recorder) {
    size_t calls = 0;
    uint64_t weight = 0;
    for (;;) {
        const size_t first = atomic_fetch_add_explicit(&g_next, g_chunk, memory_order_relaxed);
        if (first >= g_count) {
            break;
        }
        const size_t end = first + g_chunk < g_count ? first + g_chunk : g_count;
        g_record(first, end);
        calls += end - first;
        for (size_t i = first; g_weight && i < end; i++) {
            weight += g_weight(i, g_weight_context);
        }
    }
    const WSModWorkRange drawn = {.first = 0, .end = calls, .weight = weight};
    recorder->share = drawn;
}

/// Records one command list on a recorder: its deferred context starts from the state at the fork and its copy from
/// the fork's renderer, then the calls are drawn through the copy (`first` to before `end`, or in ANY_ORDER the runs
/// it takes), and the list is finished. If the thread cannot be given its copy, nothing is drawn (it would be on the
/// game's renderer) and the result says so. The copy's constants failures and count growth are added to the recorder's.
///
/// @param recorder  The recorder.
/// @param first     The first call (not in ANY_ORDER).
/// @param end       The one after the last.
/// @param list      Receives the command list, or nullptr.
/// @param result    Receives FinishCommandList's result.
static void record_list(Recorder* recorder, const size_t first, const size_t end, ID3D11CommandList** list,
                        HRESULT* result) {
    ID3D11DeviceContext1* deferred = wsmod_renderer_copy_context(recorder->copy);
    wsmod_d3d11_state_write(g_state, deferred, WSMOD_D3D11_STATE_ONTO_EMPTY); // as a command list starts
    wsmod_renderer_copy_refresh(recorder->copy, g_fork_renderer);
    const bool on_copy = wsmod_router_set_thread_copy(g_router, wsmod_renderer_copy_object(recorder->copy));
    if (!on_copy) {
        const WSModWorkRange none = {};
        recorder->share = none;
    }
    else if (g_way == WSMOD_FORK_ANY_ORDER) {
        record_taken_runs(recorder);
    }
    else {
        g_record(first, end);
    }
    (void)wsmod_router_set_thread_copy(g_router, nullptr);
    wsmod_renderer_copy_close(recorder->copy); // nothing may stay mapped: FinishCommandList would fail on Windows
    *list = nullptr;
    *result = ID3D11DeviceContext1_FinishCommandList(deferred, FALSE, list);
    if (!on_copy) {
        WSMOD_RELEASE_CLEAR(*list);
        *result = E_OUTOFMEMORY; // its draws are missing: the fork fails and the feature gives up
    }
    wsmod_renderer_copy_drop_references(recorder->copy);
    recorder->failures += wsmod_renderer_copy_failures(recorder->copy);
    wsmod_renderer_copy_count_growth(recorder->copy, recorder->growth); // before the next refresh starts it again
}

/// Records a recorder's part of the fork: its share or its taken runs in one list, or the pieces it takes, each in
/// its own list.
///
/// @param recorder  The recorder: its list (or the pieces' lists), result, failures, growth, share and times are set.
static void record_share(Recorder* recorder) {
    recorder->began = wsmod_clock_ticks();
    recorder->failures = 0;
    memset(recorder->growth, 0, sizeof recorder->growth);
    recorder->list = nullptr;
    recorder->result = S_OK;
    if (g_way == WSMOD_FORK_ORDERED_PIECES) {
        size_t calls = 0;
        uint64_t weight = 0;
        for (;;) {
            const size_t piece = atomic_fetch_add_explicit(&g_next_piece, 1, memory_order_relaxed);
            if (piece >= g_piece_count) {
                break;
            }
            record_list(recorder, g_pieces[piece].first, g_pieces[piece].end, &g_piece_lists[piece],
                        &g_piece_results[piece]);
            atomic_store_explicit(&g_piece_ready[piece], true, memory_order_release);
            calls += g_pieces[piece].end - g_pieces[piece].first;
            weight += g_pieces[piece].weight;
        }
        const WSModWorkRange drawn = {.first = 0, .end = calls, .weight = weight};
        recorder->share = drawn;
    }
    else {
        record_list(recorder, recorder->share.first, recorder->share.end, &recorder->list, &recorder->result);
    }
    recorder->ended = wsmod_clock_ticks();
}

// ExecuteCommandList(list, TRUE) must leave the immediate context's state as it was: counted when it did not
static uint64_t g_playbacks_changed;
static ULONGLONG g_playbacks_next_log;

/// Compares the immediate context's first viewport after playing back with the one before; logs, at most every 10
/// seconds, how many playbacks changed it (a D3D11 that does not keep the immediate context's state).
///
/// @param immediate     The immediate context, after the command lists were played back.
/// @param before        Its viewports before.
/// @param before_count  How many there were.
static void check_playback_kept_viewport(ID3D11DeviceContext1* immediate, const D3D11_VIEWPORT* before,
                                         const UINT before_count) {
    D3D11_VIEWPORT after[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT after_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    ID3D11DeviceContext1_RSGetViewports(immediate, &after_count, after);
    const bool same = after_count == before_count &&
        (before_count == 0 || memcmp(&after[0], &before[0], sizeof after[0]) == 0);
    if (same) {
        return;
    }
    g_playbacks_changed++;
    const ULONGLONG now = GetTickCount64();
    if (now < g_playbacks_next_log) {
        return;
    }
    g_playbacks_next_log = now + 10000;
    const D3D11_VIEWPORT none = {};
    const D3D11_VIEWPORT* b = before_count ? &before[0] : &none;
    const D3D11_VIEWPORT* a = after_count ? &after[0] : &none;
    wsmod_log("parallel_draws: playing back changed the immediate context's viewport (%llu times so far): before "
              "%.1f %.1f %.0fx%.0f, after %.1f %.1f %.0fx%.0f", (unsigned long long)g_playbacks_changed,
              (double)b->TopLeftX, (double)b->TopLeftY, (double)b->Width, (double)b->Height, (double)a->TopLeftX,
              (double)a->TopLeftY, (double)a->Width, (double)a->Height);
}

/// A share of a fork, on the pool thread `index` or (0) the thread that renders: its recorder's calls.
///
/// @param index    The share: the recorder in g_recorders.
/// @param context  Unused (nullptr).
static void record_job(const size_t index, [[maybe_unused]] void* context) {
    record_share(&g_recorders[index]);
}

/// Makes a recorder's copy of the renderer on its own deferred context, and has d3d11/hooks watch that context.
///
/// @param recorder  Receives the copy.
/// @param device    The game's device.
/// @return False if it could not be made; the reason is logged.
static bool make_recorder(Recorder* recorder, ID3D11Device* device) {
    recorder->copy = wsmod_renderer_copy_create(device, wsmod_router_copy_vtable(g_router));
    if (!recorder->copy) {
        return false;
    }
    // the graphics features (terrain_fine_detail's ground grain) are told about the draws recorded on it
    ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(recorder->copy);
    if (!wsmod_d3d11_watch_deferred(deferred)) {
        wsmod_log("parallel_draws: the graphics features are not told about the draws recorded on other threads");
    }
    return true;
}

/// The main thread's recorder and a copy for each thread asked for (as many as can be made), then a thread for each
/// copy beyond the first, each registered with game_locks before it first records; notes how the lists are played
/// back.
bool wsmod_recorders_make(ID3D11Device* device, WSModRouter* router, const uint32_t threads,
                          const bool driver_lists) {
    g_router = router;
    g_driver_lists = driver_lists;
    (void)wsmod_file_switch_init(&g_other_playback, OTHER_PLAYBACK_PATH, OTHER_PLAYBACK_CHECK_MS); // else: never
    g_state = wsmod_d3d11_state_create();
    if (!g_state || !make_recorder(&g_recorders[0], device)) {
        return false;
    }
    size_t copies = 1;
    while (copies < 1 + (size_t)threads && copies < WSMOD_MAX_RECORDERS &&
        make_recorder(&g_recorders[copies], device)) {
        copies++;
    }
    g_pool = wsmod_worker_pool_create(copies - 1, "parallel_draws recording");
    const size_t started = g_pool ? wsmod_worker_pool_threads(g_pool) : 0;
    wsmod_game_locks_set_pool(g_pool);
    for (size_t i = 1; i <= started; i++) {
        wsmod_game_locks_add_recording_thread(wsmod_worker_pool_thread_id(g_pool, i));
    }
    g_recorder_count = 1 + started;
    return true;
}

/// The count wsmod_recorders_make set: the main thread's recorder and the threads that started.
size_t wsmod_recorders_count() {
    return g_recorder_count;
}

/// Whether a fork plays its pieces back as they are recorded: by default when the driver does not record command
/// lists; the other way while the file switch is there (logged when that changes).
///
/// @return True to play back as recorded.
static bool stream_pieces() {
    if (wsmod_file_switch_changed(&g_other_playback, GetTickCount64())) {
        const char* way = "every recorder records, then the thread that renders plays the lists back";
        if (g_other_playback.on == g_driver_lists) {
            way = "the thread that renders plays each piece back as soon as it is recorded, and records none";
        }
        wsmod_log("parallel_draws: %s (%s %s)", way, OTHER_PLAYBACK_PATH, g_other_playback.on ? "is there" : "is gone");
    }
    return g_other_playback.on == g_driver_lists;
}

/// Waits on the thread that renders until piece `piece` is recorded, doing the work the recording threads hand over
/// meanwhile (one of them may be waiting for it before it can finish the piece).
///
/// @param piece  The piece.
static void wait_for_piece(const size_t piece) {
    uint32_t round = 0;
    while (!atomic_load_explicit(&g_piece_ready[piece], memory_order_acquire)) {
        if (!wsmod_worker_pool_serve(g_pool)) {
            wsmod_spin_wait(&round, PIECE_PAUSE_ROUNDS);
        }
    }
}

/// Plays one command list back on the immediate context, keeping its state, if it was finished.
///
/// @param immediate  The immediate context.
/// @param list       The list, or nullptr.
/// @param result     FinishCommandList's result for it.
/// @return False if it was not finished (its draws are lost).
static bool play_back(ID3D11DeviceContext1* immediate, ID3D11CommandList* list, const HRESULT result) {
    if (FAILED(result) || !list) {
        return false;
    }
    ID3D11DeviceContext1_ExecuteCommandList(immediate, list, TRUE);
    return true;
}

/// Records on every recorder, the thread that renders among them, then plays the lists back in order under the
/// renderer's lock.
///
/// @param immediate  The immediate context.
/// @param recorders  How many recorders.
/// @param report     Its `recorded` is set.
/// @param before     Receives the immediate context's viewports before the playback.
/// @param count      Receives how many.
/// @return False if a command list was not finished.
static bool record_then_play_back(ID3D11DeviceContext1* immediate, const size_t recorders, WSModForkReport* report,
                                  D3D11_VIEWPORT* before, UINT* count) {
    wsmod_game_locks_set_recording(recorders > 1);
    if (recorders > 1) {
        wsmod_worker_pool_run(g_pool, recorders, record_job, nullptr);
    }
    else {
        record_share(&g_recorders[0]);
    }
    wsmod_game_locks_set_recording(false);
    wsmod_game_locks_finish_deferred(); // the loads the recording threads found unfinished, finished here
    report->recorded = wsmod_clock_ticks();

    bool all_finished = true;
    void* holder = nullptr;
    wsmod_game_renderer_lock(&holder);
    wsmod_d3d11_playing_back((ID3D11DeviceContext*)immediate);
    ID3D11DeviceContext1_RSGetViewports(immediate, count, before);
    if (g_way == WSMOD_FORK_ORDERED_PIECES) {
        for (size_t p = 0; p < g_piece_count; p++) {
            all_finished &= play_back(immediate, g_piece_lists[p], g_piece_results[p]);
        }
    }
    else {
        for (size_t i = 0; i < recorders; i++) {
            all_finished &= play_back(immediate, g_recorders[i].list, g_recorders[i].result);
        }
    }
    wsmod_game_renderer_unlock(&holder);
    return all_finished;
}

/// Records the pieces on the recording threads alone, while the thread that renders plays each back, in order, as
/// soon as it is done (taking the renderer's lock for each, not while it waits); with no thread woken, records them
/// all itself first.
///
/// @param immediate  The immediate context.
/// @param recorders  How many recorders: the recording threads are all but the first.
/// @param report     Its `recorded` is set to when the last piece was found done.
/// @param before     Receives the immediate context's viewports before the playback.
/// @param count      Receives how many.
/// @return False if a command list was not finished.
static bool play_back_as_recorded(ID3D11DeviceContext1* immediate, const size_t recorders, WSModForkReport* report,
                                  D3D11_VIEWPORT* before, UINT* count) {
    // a recorder whose thread is not woken (and the thread that renders') keeps nothing from an earlier fork
    for (size_t i = 0; i < recorders; i++) {
        Recorder* r = &g_recorders[i];
        r->began = report->forked;
        r->ended = report->forked;
        r->failures = 0;
        memset(r->growth, 0, sizeof r->growth);
        r->list = nullptr;
        r->result = S_OK;
        r->share = (WSModWorkRange){};
    }
    wsmod_game_locks_set_recording(true);
    if (wsmod_worker_pool_start(g_pool, recorders - 1, record_job, nullptr) == 0) {
        record_share(&g_recorders[0]); // no thread: the pieces are all recorded here first
    }
    bool all_finished = true;
    for (size_t p = 0; p < g_piece_count; p++) {
        wait_for_piece(p);
        if (p + 1 == g_piece_count) {
            report->recorded = wsmod_clock_ticks();
        }
        void* holder = nullptr;
        wsmod_game_renderer_lock(&holder);
        if (p == 0) {
            wsmod_d3d11_playing_back((ID3D11DeviceContext*)immediate);
            ID3D11DeviceContext1_RSGetViewports(immediate, count, before);
        }
        all_finished &= play_back(immediate, g_piece_lists[p], g_piece_results[p]);
        wsmod_game_renderer_unlock(&holder);
    }
    wsmod_worker_pool_finish(g_pool); // every piece is done: the threads are only reporting themselves done
    wsmod_game_locks_set_recording(false);
    wsmod_game_locks_finish_deferred();
    return all_finished;
}

/// Reads the immediate context's state under the renderer's lock, shares the calls out (or cuts the pieces, or sets
/// up the shared count of runs), records on the pool (record_job) and plays the successful lists back in order (the
/// pieces' in theirs), all recorded first or each piece as soon as it is (stream_pieces), then under the lock adds the
/// copies' count growth.
bool wsmod_recorders_fork(const size_t count, const size_t recorders, WSModRecordRange* record,
                          WSModWorkWeight* weight, const void* context, const WSModForkWay way,
                          WSModForkReport* report) {
    uint8_t* renderer = wsmod_game_renderer_object();
    ID3D11DeviceContext1* immediate;
    memcpy(&immediate, renderer + WSMOD_RENDERER_CONTEXT1, sizeof immediate);
    g_record = record;

    report->start = wsmod_clock_ticks();
    void* holder = nullptr;
    wsmod_game_renderer_lock(&holder);
    wsmod_d3d11_state_read(g_state, immediate);
    wsmod_game_renderer_unlock(&holder);
    g_fork_renderer = renderer;
    // written before the pool's threads are woken, which makes them visible to them
    g_way = recorders > 1 ? way : WSMOD_FORK_SHARES;
    bool streamed = false;
    if (recorders > 1 && stream_pieces()) {
        // every way's calls can be cut into ordered pieces: in order is one of any order
        const size_t threads = recorders - 1;
        size_t pieces = threads * STREAMED_PIECES_PER_THREAD;
        if (pieces > count / MIN_PIECE) {
            pieces = count / MIN_PIECE;
        }
        if (pieces > threads) {
            g_way = WSMOD_FORK_ORDERED_PIECES;
            g_piece_count = pieces;
            streamed = true;
        }
    }
    if (!streamed && g_way == WSMOD_FORK_ORDERED_PIECES) {
        size_t pieces = recorders * PIECES_PER_RECORDER;
        if (pieces > count / MIN_PIECE) {
            pieces = count / MIN_PIECE;
        }
        if (pieces <= recorders) {
            g_way = WSMOD_FORK_SHARES; // too few calls to cut finer than the shares
        }
        else {
            g_piece_count = pieces;
        }
    }
    if (g_way == WSMOD_FORK_ORDERED_PIECES) {
        wsmod_work_share(count, g_piece_count, weight, context, g_pieces);
        for (size_t p = 0; p < g_piece_count; p++) {
            atomic_store_explicit(&g_piece_ready[p], false, memory_order_relaxed);
        }
        atomic_store_explicit(&g_next_piece, 0, memory_order_relaxed);
    }
    // the shares by weight, only for the way that uses them: the others set each recorder's share as it records
    WSModWorkRange shares[WSMOD_MAX_RECORDERS] = {};
    if (g_way == WSMOD_FORK_SHARES) {
        wsmod_work_share(count, recorders, weight, context, shares);
    }
    g_count = count;
    const size_t chunk = count / (recorders * RUNS_PER_RECORDER);
    g_chunk = chunk > MIN_RUN ? chunk : MIN_RUN;
    atomic_store_explicit(&g_next, 0, memory_order_relaxed);
    g_weight = weight;
    g_weight_context = context;
    for (size_t i = 0; i < recorders; i++) {
        g_recorders[i].share = shares[i];
        ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(g_recorders[i].copy);
        wsmod_d3d11_recording_begin((ID3D11DeviceContext*)immediate, deferred);
    }
    report->forked = wsmod_clock_ticks();

    D3D11_VIEWPORT before[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE];
    UINT before_count = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    const bool all_finished = streamed
                                  ? play_back_as_recorded(immediate, recorders, report, before, &before_count)
                                  : record_then_play_back(immediate, recorders, report, before, &before_count);
    wsmod_d3d11_state_clear(g_state); // each deferred context holds its own references now

    uint32_t growth[WSMOD_RENDERER_COUNTS] = {};
    for (size_t i = 0; i < recorders; i++) {
        for (size_t c = 0; c < WSMOD_RENDERER_COUNTS; c++) {
            growth[c] += g_recorders[i].growth[c];
        }
    }
    wsmod_game_renderer_lock(&holder);
    wsmod_renderer_copy_add_counts(renderer, growth); // the game's counts include the recorded draws
    check_playback_kept_viewport(immediate, before, before_count);
    wsmod_game_renderer_unlock(&holder);
    for (size_t i = 0; i < recorders; i++) {
        ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(g_recorders[i].copy);
        wsmod_d3d11_recording_end((ID3D11DeviceContext*)immediate, deferred);
    }
    wsmod_d3d11_played_back((ID3D11DeviceContext*)immediate); // what was played back drew into the bound targets

    if (g_way == WSMOD_FORK_ORDERED_PIECES) {
        for (size_t p = 0; p < g_piece_count; p++) {
            if (g_piece_lists[p]) {
                ID3D11CommandList_Release(g_piece_lists[p]);
                g_piece_lists[p] = nullptr;
            }
        }
    }
    report->calls = count;
    report->recorders = recorders;
    report->streamed = streamed;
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
    report->end = wsmod_clock_ticks();
    if (report->failures > 0 && !g_said_failures) {
        g_said_failures = true;
        wsmod_log("parallel_draws: a pass on %zu recorders could not get room for a draw's constants %u times: some "
                  "things were drawn wrong (logged once)", recorders, report->failures);
    }
    return all_finished;
}

/// Compares `renderer` with each recorder's copy.
WSModRendererCopy* wsmod_recorders_copy_of(const void* renderer) {
    for (size_t i = 0; i < g_recorder_count; i++) {
        if (wsmod_renderer_copy_is(g_recorders[i].copy, renderer)) {
            return g_recorders[i].copy;
        }
    }
    return nullptr;
}

/// The renderer the last fork read, kept in g_fork_renderer.
uint8_t* wsmod_recorders_fork_renderer() {
    return g_fork_renderer;
}

/// Looks the calling thread's id up among the pool's threads.
int wsmod_recorders_thread_index() {
    const DWORD self = GetCurrentThreadId();
    for (size_t i = 1; i < g_recorder_count; i++) {
        if (wsmod_worker_pool_thread_id(g_pool, i) == self) {
            return (int)i;
        }
    }
    return -1;
}
