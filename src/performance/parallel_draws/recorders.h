// recorders - the main thread and the recording threads, each with a copy of the game's renderer on its own deferred
// context, and one fork: share noted calls out, record them, play the command lists back
//
// recorders[0] is the main thread's; the others each have a thread that sleeps until a fork wakes it. At a fork the
// main thread reads the immediate context's state (under the renderer's lock), shares the calls out (work_plan),
// wakes the threads it needs and records its own share; each recorder gives its deferred context that state,
// refreshes its copy from the game's renderer (renderer_copy), sends the game's calls on its renderer to the copy
// (router) while it draws its calls, and finishes its command list. The main thread waits for the last one, adds
// what the copies' running counts grew by to the game's renderer, plays the lists back in order keeping the
// immediate context's state, and tells the graphics features (d3d11_hooks' after_played_back).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RECORDERS_H
#define WSMOD_PARALLEL_DRAWS_RECORDERS_H

#include "options.h"
#include "renderer_copy.h"
#include "router.h"
#include "work_plan.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stddef.h>
#include <stdint.h>

/// The most recorders: the main thread's and WSMOD_PARALLEL_DRAWS_MAX_THREADS threads'.
#define WSMOD_MAX_RECORDERS (1 + WSMOD_PARALLEL_DRAWS_MAX_THREADS)

/// Draws the noted calls from `first` to before `end` on the calling thread: through its copy while it records.
///
/// @param first  The first call.
/// @param end    The one after the last.
typedef void WSModRecordRange(size_t first, size_t end);

/// What a fork did, for debug_log_cost: when each step ended, in performance-counter ticks, and each recorder's share.
typedef struct {
    size_t calls; ///< The calls recorded.
    size_t recorders; ///< The recorders that recorded them.
    uint32_t failures; ///< Constants the copies could not hand out.
    int64_t start; ///< When the fork began,
    int64_t forked; ///< when the state was read and the calls shared out,
    int64_t recorded; ///< when every command list was finished,
    int64_t end; ///< and when they had been played back.
    WSModWorkRange shares[WSMOD_MAX_RECORDERS]; ///< Each recorder's calls,
    int64_t began[WSMOD_MAX_RECORDERS]; ///< when it started recording,
    int64_t ended[WSMOD_MAX_RECORDERS]; ///< and when its command list was finished.
} WSModForkReport;

/// Call once, on the thread that renders, when the renderer has been found: makes the main thread's recorder and up to
/// `threads` recording threads (as many as can be made).
///
/// @param device   The game's device.
/// @param router   The router the copies' calls go through.
/// @param threads  How many recording threads to make.
/// @return False if not even the main thread's recorder could be made; the reason is logged.
[[nodiscard]] bool wsmod_recorders_make(ID3D11Device* device, WSModRouter* router, uint32_t threads);

/// Call to ask how many recorders there are: the main thread's, and the threads'.
///
/// @return The count; 0 before wsmod_recorders_make.
[[nodiscard]] size_t wsmod_recorders_count();

/// Call on the thread that renders to record `count` noted calls on `recorders` recorders and play them back.
///
/// @param count      The calls; at least `recorders`.
/// @param recorders  How many recorders to share them among (wsmod_work_recorders); at least 1.
/// @param record     Draws a run of the calls.
/// @param weight     Each call's weight for sharing them out (work_plan), or nullptr for every call alike.
/// @param context    Passed to `weight`.
/// @param report     Receives what the fork did.
/// @return False if a command list could not be finished (its draws are lost): the caller gives up.
[[nodiscard]] bool wsmod_recorders_fork(size_t count, size_t recorders, WSModRecordRange* record,
                                        WSModWorkWeight* weight, const void* context, WSModForkReport* report);

/// What the thread that renders does while the recording threads record (wsmod_recorders_fork_beside).
///
/// @param context  What the caller passed along.
typedef void WSModMainWork(void* context);

/// Call on the thread that renders to record `count` noted calls on `threads` recording threads, the thread that
/// renders running `beside` meanwhile (drawing other calls on the immediate context, which may change the game's
/// renderer: so each recorder is made ready before its thread is woken), then play them back after.
///
/// @param count           The calls; at least `threads`.
/// @param threads         How many recording threads to share them among; at least 1, fewer than
///                        wsmod_recorders_count().
/// @param record          Draws a run of the calls.
/// @param weight          Each call's weight for sharing them out (work_plan), or nullptr for every call alike.
/// @param context         Passed to `weight`.
/// @param beside          What the thread that renders does meanwhile.
/// @param beside_context  Passed to `beside`.
/// @param report          Receives what the fork did (slot 0: `beside`'s time).
/// @return False if a command list could not be finished (its draws are lost): the caller gives up.
[[nodiscard]] bool wsmod_recorders_fork_beside(size_t count, size_t threads, WSModRecordRange* record,
                                               WSModWorkWeight* weight, const void* context, WSModMainWork* beside,
                                               void* beside_context, WSModForkReport* report);

/// Call to find the copy that `renderer` is.
///
/// @param renderer  A renderer object.
/// @return The recorder's copy, or nullptr when it is the game's own renderer.
[[nodiscard]] WSModRendererCopy* wsmod_recorders_copy_of(const void* renderer);

/// Call while a fork records to get the game's renderer it copied.
///
/// @return The renderer.
[[nodiscard]] uint8_t* wsmod_recorders_fork_renderer();

/// Call to ask whether the calling thread is a recording thread.
///
/// @return Its index (from 1), or -1 for any other thread.
[[nodiscard]] int wsmod_recorders_thread_index();

/// Call to read the performance counter.
///
/// @return Its ticks now.
[[nodiscard]] int64_t wsmod_recorders_ticks();

#endif
