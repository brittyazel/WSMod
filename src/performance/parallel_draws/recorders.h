// recorders - the main thread and the recording threads, each with a copy of the game's renderer on its own deferred
// context, and one fork: share noted calls out, record them, play the command lists back
//
// recorders[0] is the main thread's; the others each have a thread that sleeps until a fork wakes it. At a fork the
// main thread reads the immediate context's state (under the renderer's lock), cuts the calls into pieces
// (work_plan), wakes the threads it needs, and records pieces too; each recorder gives its deferred context that state,
// refreshes its copy from the game's renderer (renderer_copy), sends the game's calls on its renderer to the copy
// (router) while it draws its calls, and finishes its command list. The main thread waits for the last one, plays the
// lists back in order keeping the immediate context's state, adds what the copies' running counts grew by to the
// game's renderer, and tells the graphics features about it all through d3d11/hooks: a recording's start and end
// (recording_begin, recording_end) and the playback (playing_back before it, played_back after).
//
// Where the driver does not record command lists (AMD's on Windows), Windows' runtime records them and plays each back
// by sending its calls to the driver again, on the main thread, for about what recording it cost. There the main
// thread records nothing: the recording threads take ordered pieces, and the main thread plays each back as soon as it
// is done, so the two overlap. The file wsmod\parallel_draws_other_playback makes the forks play back the other way
// while it is there, to compare.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_PARALLEL_DRAWS_RECORDERS_H
#define WSMOD_PARALLEL_DRAWS_RECORDERS_H

#include "lock_cost.h"
#include "options.h"
#include "renderer_copy.h"
#include "router.h"
#include "work_plan.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

#include <stddef.h>
#include <stdint.h>

/// The most recorders: the main thread's and the recording threads'.
#define WSMOD_MAX_RECORDERS WSMOD_JOB_SYSTEM_MAX_THREADS

/// Draws the noted calls from `first` to before `end` on the calling thread: through its copy while it records.
///
/// @param first  The first call.
/// @param end    The one after the last.
typedef void WSModRecordRange(size_t first, size_t end);

/// How a fork shares its calls among the recorders.
typedef enum {
    /// Runs cut beforehand by weight (pieces), each in a command list of its own, taken by the recorders as they become
    /// free and played back in the pieces' order: the calls keep their order, and a recorder slowed down (sharing its
    /// core) takes fewer pieces instead of holding the others up. With few calls, one piece for each recorder.
    WSMOD_FORK_ORDERED_PIECES,
    /// Small runs taken from a shared count into each recorder's one command list, in whatever order they are taken:
    /// only for calls whose order does not matter (the shadow map's depth).
    WSMOD_FORK_ANY_ORDER,
} WSModForkWay;

/// What a fork did, for debug_log_cost: when each step ended, in performance-counter ticks, and each recorder's share.
typedef struct {
    size_t calls; ///< The calls recorded.
    size_t recorders; ///< The recorders that recorded them.
    bool streamed; ///< Played back as recorded: the main thread recorded none.
    uint32_t failures; ///< Constants the copies could not hand out.
    WSModLockCost turns; ///< The draws that had to be made one at a time (wsmod_recorders_take_turn).
    int64_t start; ///< When the fork began,
    int64_t forked; ///< when the state was read and the calls shared out,
    /// when every command list was finished (played back as recorded: when the main thread found the last one done),
    int64_t recorded;
    int64_t end; ///< and when they had been played back.
    /// How many calls each recorder drew (from 0), and their weight,
    WSModWorkRange shares[WSMOD_MAX_RECORDERS];
    int64_t began[WSMOD_MAX_RECORDERS]; ///< when it started recording,
    int64_t ended[WSMOD_MAX_RECORDERS]; ///< and when its command list was finished.
} WSModForkReport;

/// Call once, on the thread that renders, when the renderer has been found: makes the main thread's recorder and up to
/// `threads` recording threads (as many as can be made).
///
/// @param device        The game's device.
/// @param router        The router the copies' calls go through.
/// @param threads       How many recording threads to make.
/// @param driver_lists  Whether the driver records command lists itself; if not, the main thread plays each piece
///                      back as soon as it is recorded, and records none.
/// @return False if not even the main thread's recorder could be made; the reason is logged.
[[nodiscard]] bool wsmod_recorders_make(ID3D11Device* device, WSModRouter* router, uint32_t threads,
                                        bool driver_lists);

/// Call to ask how many recorders there are: the main thread's, and the threads'.
///
/// @return The count; 0 before wsmod_recorders_make.
[[nodiscard]] size_t wsmod_recorders_count();

/// Call on the thread that renders to record `count` noted calls on `recorders` recorders and play them back.
///
/// @param count      The calls; at least `recorders`.
/// @param recorders  How many recorders to share them among (wsmod_work_recorders); at least 2.
/// @param record     Draws a run of the calls, assuming nothing drawn before its first.
/// @param weight     Each call's weight for sharing them out (work_plan), or nullptr for every call alike.
/// @param context    Passed to `weight`.
/// @param way        How to share the calls out.
/// @param report     Receives what the fork did.
/// @return False if a command list could not be finished (its draws are lost): the caller gives up.
[[nodiscard]] bool wsmod_recorders_fork(size_t count, size_t recorders, WSModRecordRange* record,
                                        WSModWorkWeight* weight, const void* context, WSModForkWay way,
                                        WSModForkReport* report);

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

/// Call, while drawing noted calls, before a draw that no other recorder may make at the same time, and wait for the
/// turn. The thread that renders does the work the recording threads hand over while it waits: the one whose turn it is
/// may wait for that work.
void wsmod_recorders_take_turn();

/// Call after that draw.
void wsmod_recorders_end_turn();

#endif
