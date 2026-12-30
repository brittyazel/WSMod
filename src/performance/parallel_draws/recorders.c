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
#include "../../platform/d3d11/full_state.h"
#include "../../platform/files.h"
#include "../../platform/log.h"
#include "../../platform/spin.h"
#include "../../platform/worker_pool.h"
#include "../../utils/interval.h"

#include <stdatomic.h>
#include <string.h>

/// One thread's share of the recording: a copy of the renderer on its own deferred context, and the calls it draws.
typedef struct {
    WSModRendererCopy* copy; ///< Its copy of the renderer, on its own deferred context.
    WSModWorkRange share; ///< How many calls it drew (from 0), and their weight.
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
static WSModD3D11FullState* g_state; ///< The immediate context's state at the fork.
/// The fork's renderer, which every recorder copies, and what each records.
static uint8_t* g_fork_renderer;
static WSModRecordRange* g_record;
static DWORD g_fork_thread; ///< The thread that renders.
/// Held by the recorder whose turn it is (wsmod_recorders_take_turn), and what that cost.
static SRWLOCK g_turn = SRWLOCK_INIT;
static WSModLockCounts g_turns;
/// Rounds of waiting for the turn that only pause the CPU: many times what one of those draws takes.
static constexpr uint32_t TURN_PAUSE_ROUNDS = 4096;

/// The fork's way (WSModForkWay), written before the pool's threads are woken.
static WSModForkWay g_way;

/// About this many pieces for each recorder: each costs a command list of its own (writing the state, refreshing the
/// copy, finishing the list, and playing it back).
static constexpr size_t PIECES_PER_RECORDER = 3;
/// The fewest calls in a piece.
static constexpr size_t MIN_PIECE = 16;
/// Played back as recorded (see wsmod_recorders_make), about this many pieces for each recording thread: the thread
/// that renders waits for the first ones before it can start, so they are smaller; each costs a command list.
static constexpr size_t STREAMED_PIECES_PER_THREAD = 4;
static constexpr size_t MAX_LISTS = WSMOD_MAX_RECORDERS *
    (STREAMED_PIECES_PER_THREAD > PIECES_PER_RECORDER ? STREAMED_PIECES_PER_THREAD : PIECES_PER_RECORDER);

// ORDERED_PIECES: the recorders take pieces from g_next_piece; piece i's list is g_lists[i]
static WSModWorkRange g_pieces[MAX_LISTS];
static atomic_size_t g_next_piece;

/// The fork's command lists, played back in this order: the pieces' (ORDERED_PIECES), or each recorder's (ANY_ORDER).
static ID3D11CommandList* g_lists[MAX_LISTS];
static HRESULT g_results[MAX_LISTS]; ///< FinishCommandList's for each.
/// Set (release) once a list and its result are written, for the thread that renders to play it back.
static atomic_bool g_list_ready[MAX_LISTS];
static size_t g_list_count;

// Playing the pieces back as they are recorded: when the driver does not record command lists (Windows' runtime then
// plays each one back by sending its calls to the driver again, on the thread that renders, which costs as much as
// recording it), the thread that renders records nothing and plays each piece back, in order, as soon as it is done.
/// Whether the driver records command lists itself (D3D11_FEATURE_THREADING's DriverCommandLists).
static bool g_driver_lists;
/// The file whose presence makes the forks play back the other way than the driver's default, to compare (and to
/// test playing back as recorded where the driver records command lists).
#define OTHER_PLAYBACK_PATH "wsmod\\parallel_draws_other_playback"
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
/// the fork's renderer, then the calls are drawn through the copy (`calls`, or in ANY_ORDER the runs it takes), and the
/// list is finished. If the thread cannot be given its copy, nothing is drawn (it would be on the game's renderer) and
/// the result says so. The copy's constants failures and count growth are added to the recorder's.
///
/// @param recorder  The recorder.
/// @param calls     The calls (not in ANY_ORDER).
/// @param at        Which of g_lists it is.
static void record_list(Recorder* recorder, const WSModWorkRange* calls, const size_t at) {
    ID3D11DeviceContext1* deferred = wsmod_renderer_copy_context(recorder->copy);
    wsmod_d3d11_full_state_write(g_state, deferred, WSMOD_D3D11_FULL_STATE_ONTO_EMPTY); // as a command list starts
    wsmod_renderer_copy_refresh(recorder->copy, g_fork_renderer);
    const bool on_copy = wsmod_router_set_thread_copy(g_router, wsmod_renderer_copy_object(recorder->copy));
    if (on_copy && g_way == WSMOD_FORK_ANY_ORDER) {
        record_taken_runs(recorder);
    }
    else if (on_copy) {
        g_record(calls->first, calls->end);
        recorder->share.end += calls->end - calls->first;
        recorder->share.weight += calls->weight;
    }
    (void)wsmod_router_set_thread_copy(g_router, nullptr);
    wsmod_renderer_copy_close(recorder->copy); // nothing may stay mapped: FinishCommandList would fail on Windows
    g_lists[at] = nullptr;
    g_results[at] = ID3D11DeviceContext1_FinishCommandList(deferred, FALSE, &g_lists[at]);
    if (!on_copy) {
        WSMOD_RELEASE_CLEAR(g_lists[at]);
        g_results[at] = E_OUTOFMEMORY; // its draws are missing: the fork fails and the feature gives up
    }
    wsmod_renderer_copy_drop_references(recorder->copy);
    recorder->failures += wsmod_renderer_copy_failures(recorder->copy);
    wsmod_renderer_copy_count_growth(recorder->copy, recorder->growth); // before the next refresh starts it again
    atomic_store_explicit(&g_list_ready[at], true, memory_order_release);
}

/// Records a recorder's part of the fork: the pieces it takes, each in its own list, or its taken runs in one list.
///
/// @param index  The recorder in g_recorders: its failures, growth, share, and times are set.
static void record_part(const size_t index) {
    Recorder* recorder = &g_recorders[index];
    const WSModWorkRange none = {};
    recorder->began = wsmod_clock_ticks();
    recorder->share = none;
    recorder->failures = 0;
    memset(recorder->growth, 0, sizeof recorder->growth);
    if (g_way == WSMOD_FORK_ANY_ORDER) {
        record_list(recorder, nullptr, index);
    }
    else {
        for (;;) {
            const size_t piece = atomic_fetch_add_explicit(&g_next_piece, 1, memory_order_relaxed);
            if (piece >= g_list_count) {
                break;
            }
            record_list(recorder, &g_pieces[piece], piece);
        }
    }
    recorder->ended = wsmod_clock_ticks();
}

/// A share of a fork, on the pool thread `index` or (0) the thread that renders: its recorder's calls.
///
/// @param index    The share: the recorder in g_recorders.
/// @param context  Unused (nullptr).
static void record_job(const size_t index, [[maybe_unused]] void* context) {
    record_part(index);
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
    // the graphics features (terrain_detail's ground grain) are told about the draws recorded on it
    ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(recorder->copy);
    if (!wsmod_d3d11_watch_deferred(deferred)) {
        wsmod_log("parallel_draws: the graphics features are not told about the draws recorded on other threads");
    }
    return true;
}

/// The main thread's recorder and a copy for each thread asked for (as many as can be made), then a thread for each
/// copy beyond the first; tells game_locks how to know them, and notes how the lists are played back.
bool wsmod_recorders_make(ID3D11Device* device, WSModRouter* router, const uint32_t threads,
                          const bool driver_lists) {
    g_router = router;
    g_driver_lists = driver_lists;
    (void)wsmod_file_switch_init(&g_other_playback, OTHER_PLAYBACK_PATH); // else: never
    g_state = wsmod_d3d11_full_state_create();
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
    wsmod_game_locks_set_threads(router, g_pool);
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
    while (!atomic_load_explicit(&g_list_ready[piece], memory_order_acquire)) {
        if (!wsmod_worker_pool_serve(g_pool)) {
            wsmod_spin_wait(&round, PIECE_PAUSE_ROUNDS);
        }
    }
}

/// Plays one of the fork's command lists back on the immediate context, keeping its state, if it was finished.
///
/// @param immediate  The immediate context.
/// @param at         Which of g_lists.
/// @return False if it was not finished (its draws are lost).
static bool play_back(ID3D11DeviceContext1* immediate, const size_t at) {
    if (FAILED(g_results[at]) || !g_lists[at]) {
        return false;
    }
    ID3D11DeviceContext1_ExecuteCommandList(immediate, g_lists[at], TRUE);
    return true;
}

/// Records on every recorder, the thread that renders among them, then plays the lists back in order under the
/// renderer's lock.
///
/// @param immediate  The immediate context.
/// @param recorders  How many recorders.
/// @param report     Its `recorded` is set.
/// @return False if a command list was not finished.
static bool record_then_play_back(ID3D11DeviceContext1* immediate, const size_t recorders, WSModForkReport* report) {
    wsmod_game_locks_set_recording(true);
    wsmod_worker_pool_run(g_pool, recorders, record_job, nullptr);
    wsmod_game_locks_set_recording(false);
    wsmod_game_locks_finish_deferred(); // the loads the recording threads found unfinished, finished here
    report->recorded = wsmod_clock_ticks();

    bool all_finished = true;
    void* holder = nullptr;
    wsmod_game_renderer_lock(&holder);
    wsmod_d3d11_playing_back((ID3D11DeviceContext*)immediate);
    for (size_t i = 0; i < g_list_count; i++) {
        all_finished &= play_back(immediate, i);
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
/// @return False if a command list was not finished.
static bool play_back_as_recorded(ID3D11DeviceContext1* immediate, const size_t recorders, WSModForkReport* report) {
    // a recorder whose thread is not woken (and the thread that renders') keeps nothing from an earlier fork
    for (size_t i = 0; i < recorders; i++) {
        Recorder* recorder = &g_recorders[i];
        recorder->began = report->forked;
        recorder->ended = report->forked;
        recorder->failures = 0;
        memset(recorder->growth, 0, sizeof recorder->growth);
        recorder->share = (WSModWorkRange){};
    }
    wsmod_game_locks_set_recording(true);
    if (wsmod_worker_pool_start(g_pool, recorders - 1, record_job, nullptr) == 0) {
        record_part(0); // no thread: the pieces are all recorded here first
    }
    bool all_finished = true;
    for (size_t piece = 0; piece < g_list_count; piece++) {
        wait_for_piece(piece);
        if (piece + 1 == g_list_count) {
            report->recorded = wsmod_clock_ticks();
        }
        void* holder = nullptr;
        wsmod_game_renderer_lock(&holder);
        if (piece == 0) {
            wsmod_d3d11_playing_back((ID3D11DeviceContext*)immediate);
        }
        all_finished &= play_back(immediate, piece);
        wsmod_game_renderer_unlock(&holder);
    }
    wsmod_worker_pool_finish(g_pool); // every piece is done: the threads are only reporting themselves done
    wsmod_game_locks_set_recording(false);
    wsmod_game_locks_finish_deferred();
    return all_finished;
}

/// How many pieces `count` calls are cut into: `most`, or fewer so that each has MIN_PIECE calls.
///
/// @param count  The calls.
/// @param most   The most pieces.
/// @return The pieces; may be 0.
static size_t pieces_for(const size_t count, const size_t most) {
    const size_t whole = count / MIN_PIECE;
    return whole < most ? whole : most;
}

/// Cuts the calls into pieces, or sets up the shared count of runs, and says what the recorders are to do. Before the
/// pool's threads are woken, which makes it visible to them.
///
/// @param count      How many calls.
/// @param recorders  How many recorders, with the thread that renders.
/// @param weight     How much a call weighs.
/// @param context    For `weight`.
/// @param way        How the calls may be cut.
/// @return True if each piece is played back as soon as it is recorded; the thread that renders then records none.
static bool share_out(const size_t count, const size_t recorders, WSModWorkWeight* weight, const void* context,
                      const WSModForkWay way) {
    g_way = way;
    const size_t threads = recorders - 1;
    const size_t streamed_pieces = pieces_for(count, threads * STREAMED_PIECES_PER_THREAD);
    // every way's calls can be cut into ordered pieces: in order is one of any order
    const bool streamed = stream_pieces() && streamed_pieces > threads;
    if (streamed) {
        g_way = WSMOD_FORK_ORDERED_PIECES;
        g_list_count = streamed_pieces;
    }
    else if (g_way == WSMOD_FORK_ORDERED_PIECES) {
        const size_t pieces = pieces_for(count, recorders * PIECES_PER_RECORDER);
        g_list_count = pieces > recorders ? pieces : recorders;
    }
    else {
        g_list_count = recorders;
    }
    if (g_way == WSMOD_FORK_ORDERED_PIECES) {
        wsmod_work_share(count, g_list_count, weight, context, g_pieces);
        atomic_store_explicit(&g_next_piece, 0, memory_order_relaxed);
    }
    for (size_t i = 0; i < g_list_count; i++) {
        atomic_store_explicit(&g_list_ready[i], false, memory_order_relaxed);
    }
    g_count = count;
    const size_t chunk = count / (recorders * RUNS_PER_RECORDER);
    g_chunk = chunk > MIN_RUN ? chunk : MIN_RUN;
    atomic_store_explicit(&g_next, 0, memory_order_relaxed);
    g_weight = weight;
    g_weight_context = context;
    return streamed;
}

/// Adds what the copies counted to the game's counts, which so include the recorded draws.
///
/// @param renderer   The game's renderer.
/// @param recorders  How many recorders there were.
static void add_growth(uint8_t* renderer, const size_t recorders) {
    uint32_t growth[WSMOD_RENDERER_COUNTS] = {};
    for (size_t i = 0; i < recorders; i++) {
        for (size_t counter = 0; counter < WSMOD_RENDERER_COUNTS; counter++) {
            growth[counter] += g_recorders[i].growth[counter];
        }
    }
    void* holder = nullptr;
    wsmod_game_renderer_lock(&holder);
    wsmod_renderer_copy_add_counts(renderer, growth);
    wsmod_game_renderer_unlock(&holder);
}

/// Adds up what the recorders say of themselves.
///
/// @param recorders  How many there were.
/// @param report     Receives it.
static void add_up_recorders(const size_t recorders, WSModForkReport* report) {
    report->failures = 0;
    for (size_t i = 0; i < recorders; i++) {
        const Recorder* recorder = &g_recorders[i];
        report->failures += recorder->failures;
        report->shares[i] = recorder->share;
        report->began[i] = recorder->began;
        report->ended[i] = recorder->ended;
    }
}

/// Reads the immediate context's state under the renderer's lock, cuts the pieces (or sets up the shared count of
/// runs), records on the pool (record_job), and plays the successful lists back in order, all recorded first or each
/// piece as soon as it is (stream_pieces), then under the lock adds the copies' count growth.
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
    wsmod_d3d11_full_state_read(g_state, immediate);
    wsmod_game_renderer_unlock(&holder);
    g_fork_renderer = renderer;
    g_fork_thread = GetCurrentThreadId();
    const bool streamed = share_out(count, recorders, weight, context, way);
    for (size_t i = 0; i < recorders; i++) {
        ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(g_recorders[i].copy);
        wsmod_d3d11_recording_begin((ID3D11DeviceContext*)immediate, deferred);
    }
    report->forked = wsmod_clock_ticks();

    const bool all_finished = streamed
                                  ? play_back_as_recorded(immediate, recorders, report)
                                  : record_then_play_back(immediate, recorders, report);
    wsmod_d3d11_full_state_clear(g_state); // each deferred context holds its own references now

    add_growth(renderer, recorders);
    for (size_t i = 0; i < recorders; i++) {
        ID3D11DeviceContext* deferred = (ID3D11DeviceContext*)wsmod_renderer_copy_context(g_recorders[i].copy);
        wsmod_d3d11_recording_end((ID3D11DeviceContext*)immediate, deferred);
    }
    wsmod_d3d11_played_back((ID3D11DeviceContext*)immediate); // what was played back drew into the bound targets

    for (size_t i = 0; i < g_list_count; i++) {
        WSMOD_RELEASE_CLEAR(g_lists[i]);
    }
    report->calls = count;
    report->recorders = recorders;
    report->streamed = streamed;
    add_up_recorders(recorders, report);
    report->turns = wsmod_lock_counts_take(&g_turns);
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

/// Waits for the turn when another recorder has it, which is mostly for a few microseconds: so first with pauses only. A
/// recording thread then sleeps until it has it. The thread that renders goes on trying, and serves the pool in between;
/// what it does for the pool (finishing a shader's load) is the game's renderer's: its calls do not go to its copy
/// meanwhile.
static void wait_for_turn() {
    uint32_t round = 0;
    if (GetCurrentThreadId() != g_fork_thread) {
        while (round < TURN_PAUSE_ROUNDS) {
            wsmod_spin_wait(&round, TURN_PAUSE_ROUNDS);
            if (TryAcquireSRWLockExclusive(&g_turn)) {
                return;
            }
        }
        AcquireSRWLockExclusive(&g_turn);
        return;
    }
    void* copy = wsmod_router_thread_copy(g_router);
    (void)wsmod_router_set_thread_copy(g_router, nullptr);
    while (!TryAcquireSRWLockExclusive(&g_turn)) {
        if (!wsmod_worker_pool_serve(g_pool)) {
            wsmod_spin_wait(&round, TURN_PAUSE_ROUNDS);
        }
    }
    (void)wsmod_router_set_thread_copy(g_router, copy); // it was set before, so it can be
}

/// Takes the lock, and counts a wait only when there is one, so the clock is not read otherwise.
void wsmod_recorders_take_turn() {
    if (!TryAcquireSRWLockExclusive(&g_turn)) {
        const int64_t before = wsmod_clock_ticks();
        wait_for_turn();
        wsmod_lock_counts_waited(&g_turns, wsmod_clock_ticks() - before);
    }
    wsmod_lock_counts_took(&g_turns, true);
}

/// Gives the lock back.
void wsmod_recorders_end_turn() {
    ReleaseSRWLockExclusive(&g_turn);
}
