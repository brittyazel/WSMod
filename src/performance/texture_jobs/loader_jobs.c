// loader_jobs.c - light jobs for the texture loader (see loader_jobs.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "loader_jobs.h"

#include "job_choice.h"
#include "job_pool.h"
#include "light_job.h"

#include "../../platform/files.h"
#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

// RVAs from the decompilation of build 16042, each with the bytes expected there
static constexpr uint32_t MAKE_FUNCTION_JOB_RVA = 0x19dca0;
#define MAKE_FUNCTION_JOB_START "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 41 56 41 57"
static constexpr uint32_t MAKE_OBJECT_JOB_RVA = 0x19e010;
#define MAKE_OBJECT_JOB_START "48 89 5C 24 08 48 89 74 24 10 48 89 7C 24 18 55 48 8B EC"
static constexpr uint32_t REPORT_RESULT_RVA = 0x19e200;
#define REPORT_RESULT_START "48 89 5C 24 18 55 56 41 56 48 8B EC 48 81 EC 10 01 00 00"
static constexpr uint32_t LOADER_READ_HEADER_RVA = 0x2aee80;
#define LOADER_READ_HEADER_START "48 89 5C 24 18 48 89 74 24 20 57 48 83 EC 60 45 33 C0"

static constexpr uint32_t HEADER_JOB_RVA = 0x2af030; ///< FUN_1402af030, the header job's work
static constexpr uint32_t DECODE_JOB_RVA = 0x2affc0; ///< FUN_1402affc0, the decode job's work
static constexpr uint32_t MAKE_TEXTURE_WORK_VTABLE_RVA = 0xb61fd8; ///< C_140b61fd8: a texture's making
static constexpr uint32_t FILE_READ_WORK_VTABLE_RVA = 0xb5ff20; ///< C_140b5ff20: a stream's read
static constexpr uint32_t CALL_TYPE_CONTEXT = 2; ///< the game's call type: hr = function(context)
static constexpr uint64_t FAILED = 0x80004005; ///< E_FAIL, what a failed schedule returns

/// What the game hands its function-job maker (FUN_14019dca0's first argument).
typedef struct {
    uint32_t flags; ///< 0x00 the job's kind flags
    uint32_t call_type; ///< 0x04
    void* context; ///< 0x08
    void* function; ///< 0x10
    void* argument; ///< 0x18
    uint32_t result_count; ///< 0x20
} JobDescription;

static_assert(offsetof(JobDescription, function) == 0x10 && offsetof(JobDescription, result_count) == 0x20,
              "the game's job description");

/// The game's function-job maker (FUN_14019dca0).
///
/// @param description  What to run.
/// @param options      Bit 0: do not start it.
/// @param dependency   The job it runs after, or nullptr.
/// @param out          Receives the job (with a reference), or nullptr to let it go once started.
/// @return 0, or a failing HRESULT.
typedef uint64_t MakeFunctionJob(const JobDescription* description, uint64_t options, void* dependency, void** out);

/// The game's object-job maker (FUN_14019e010).
///
/// @param unused1     Not read.
/// @param work        The work object.
/// @param unused3     Not read.
/// @param dependency  The job it starts after, or nullptr.
/// @param out         Receives the job (with a reference), or nullptr.
/// @return 0, or a failing HRESULT.
typedef uint64_t MakeObjectJob(void* unused1, void* work, void* unused3, void* dependency, void** out);

/// The game's "a job's result is in" (FUN_14019e200).
///
/// @param job    The job.
/// @param hr     The result.
/// @param index  Which result (the low 32 bits).
typedef void ReportResult(void* job, uint32_t hr, uint64_t index);

/// The texture loader's header read (FUN_1402aee80, slot 3 of C_140b62010).
///
/// @param loader  The loader.
/// @return 0, or a failing HRESULT.
typedef uint32_t LoaderReadHeader(void* loader);

static MakeFunctionJob make_function_detour;
static MakeObjectJob make_object_detour;
static ReportResult report_detour;
static LoaderReadHeader loader_read_header_detour;

static MakeFunctionJob* g_real_make_function;
static MakeObjectJob* g_real_make_object;
static ReportResult* g_real_report;
static LoaderReadHeader* g_real_loader_read_header;

static uintptr_t g_header_job;
static uintptr_t g_decode_job;
static uintptr_t g_make_texture_vtable;
static uintptr_t g_file_read_vtable;

/// How many of the texture loader's header reads the calling thread is in.
static _Thread_local uint32_t t_in_header_read;

/// While this file is there, no load begins on light jobs. Only its own thread looks (watch_loop).
#define OFF_SWITCH_PATH "wsmod\\texture_jobs_off"
static WSModFileSwitch g_off_switch;
static atomic_bool g_off;

// debug_log_counts' counts since the last look
static bool g_counting;
static atomic_uint g_made_header, g_made_decode, g_made_read, g_made_texture;
static atomic_uint g_refused; ///< jobs that would have depended on a light job but could not be light
static atomic_uint g_bad_reports; ///< a light job's result reported out of range or twice

// ---- the hooks ----------------------------------------------------------------------------------------------------

/// Counts a job that would have depended on a light job but could not be made light, and logs the first of each 10
/// seconds' count (debug_log_counts takes the count back to 0); the caller then fails it like a failed schedule.
///
/// @param what  Which maker, for the log.
static void refuse(const char* what) {
    if (atomic_fetch_add(&g_refused, 1) == 0) {
        wsmod_log("texture_jobs: a %s job depending on a light job could not be light; failed like a schedule", what);
    }
}

/// Reads what the switch's thread last saw.
bool wsmod_loader_jobs_off() {
    return atomic_load_explicit(&g_off, memory_order_relaxed);
}

/// What a job the game asks for is to depend on.
///
/// @param dependency  The job it runs after, or nullptr.
/// @return Which kind that is.
static WSModJobDependency depends_on(const void* dependency) {
    if (dependency == nullptr) {
        return WSMOD_DEPENDS_ON_NOTHING;
    }
    return wsmod_light_job_is(dependency) ? WSMOD_DEPENDS_ON_LIGHT : WSMOD_DEPENDS_ON_GAMES;
}

/// Whether the calling thread is making a texture load's jobs: in the loader's header read, or running a light job's
/// work (the header job makes the data's read).
///
/// @return It.
static bool in_loader() {
    return t_in_header_read != 0 || wsmod_job_pool_is_thread();
}

/// Replacement for the function-job maker: the header and decode jobs, when what they depend on is light, become
/// light jobs; any other job that would depend on a light job fails; everything else is the game's.
///
/// @param description  Passed through.
/// @param options      Passed through.
/// @param dependency   Passed through.
/// @param out          Passed through.
/// @return 0, or a failing HRESULT.
static uint64_t make_function_detour(const JobDescription* description, const uint64_t options, void* dependency,
                                     void** out) {
    const WSModJobDependency depends = depends_on(dependency);
    if (depends != WSMOD_DEPENDS_ON_LIGHT) {
        // no function job begins a load: a header or decode job always runs after a read
        return g_real_make_function(description, options, dependency, out);
    }
    const uintptr_t function = (uintptr_t)description->function;
    const bool known = (function == g_header_job || function == g_decode_job) &&
        description->call_type == CALL_TYPE_CONTEXT && description->result_count == 1 && options == 0 && out != nullptr;
    if (wsmod_job_choice(depends, known, wsmod_loader_jobs_off()) == WSMOD_JOB_LIGHT) {
        WSModLightJob* job = wsmod_light_job_function(description->flags,
                                                      (WSModLightJobFunction*)description->function,
                                                      description->context, description->argument, dependency);
        if (job != nullptr) {
            *out = job;
            wsmod_light_job_start(job);
            if (g_counting) {
                atomic_fetch_add(function == g_header_job ? &g_made_header : &g_made_decode, 1);
            }
            return 0;
        }
    }
    refuse("function");
    return FAILED;
}

/// Replacement for the object-job maker: a texture's making, and a file read made in the texture loader, become light
/// jobs when what they depend on is light, or when that is nothing and the off switch is not on; any other job that
/// would depend on a light job fails; everything else is the game's.
///
/// @param unused1     Passed through.
/// @param work        Passed through.
/// @param unused3     Passed through.
/// @param dependency  Passed through.
/// @param out         Passed through.
/// @return 0, or a failing HRESULT.
static uint64_t make_object_detour(void* unused1, void* work, void* unused3, void* dependency, void** out) {
    const WSModJobDependency depends = depends_on(dependency);
    bool making = false;
    bool reading = false;
    if (work != nullptr && out != nullptr && depends != WSMOD_DEPENDS_ON_GAMES) {
        const uintptr_t vtable = *(const uintptr_t*)work;
        making = vtable == g_make_texture_vtable;
        reading = vtable == g_file_read_vtable && in_loader();
    }
    if (wsmod_job_choice(depends, making || reading, wsmod_loader_jobs_off()) == WSMOD_JOB_LIGHT) {
        WSModLightJob* job = wsmod_light_job_object(work, dependency);
        if (job != nullptr) {
            *out = job;
            wsmod_light_job_start(job);
            if (g_counting) {
                atomic_fetch_add(making ? &g_made_texture : &g_made_read, 1);
            }
            return 0;
        }
    }
    if (depends == WSMOD_DEPENDS_ON_LIGHT) {
        refuse("object");
        return FAILED;
    }
    return g_real_make_object(unused1, work, unused3, dependency, out);
}

/// Replacement for "a job's result is in": a light job's result goes to it, any other job's to the game.
///
/// @param job    Passed through.
/// @param hr     Passed through.
/// @param index  Passed through.
static void report_detour(void* job, const uint32_t hr, const uint64_t index) {
    if (!wsmod_light_job_is(job)) {
        g_real_report(job, hr, index);
        return;
    }
    if (!wsmod_light_job_report(job, hr, (uint32_t)index) && atomic_fetch_add(&g_bad_reports, 1) == 0) {
        wsmod_log("texture_jobs: a light job's result was reported twice or out of range (index %u)",
                  (unsigned)(uint32_t)index);
    }
}

/// Replacement for the texture loader's header read: marks the thread as in the texture loader while it runs, so the
/// read it makes becomes a light job.
///
/// @param loader  Passed through.
/// @return What the game's header read returned.
static uint32_t loader_read_header_detour(void* loader) {
    t_in_header_read++;
    const uint32_t result = g_real_loader_read_header(loader);
    t_in_header_read--;
    return result;
}

// ---- the off switch -----------------------------------------------------------------------------------------------

/// Looks for the off switch's file.
///
/// @return Whether it came or went.
static bool look_at_switch() {
    const bool changed = wsmod_file_switch_changed(&g_off_switch, GetTickCount64());
    if (changed) {
        atomic_store(&g_off, g_off_switch.on);
    }
    return changed;
}

/// The off switch's thread.
///
/// @param unused  Nothing.
/// @return Nothing: it runs until the game exits.
static DWORD WINAPI watch_loop(void* unused) {
    (void)unused;
    for (;;) {
        Sleep(WSMOD_FILE_LOOK_INTERVAL_MS);
        if (look_at_switch()) {
            wsmod_log("texture_jobs: %s", wsmod_loader_jobs_off()
                                              ? "off (" OFF_SWITCH_PATH " is there): new loads run on the game's jobs"
                                              : "on again");
        }
    }
    return 0;
}

/// Sets the off switch up, looks at it for the first time and starts its thread.
static void start_switch() {
    if (!wsmod_file_switch_init(&g_off_switch, OFF_SWITCH_PATH)) {
        wsmod_log("texture_jobs: no off switch (the path could not be made)");
        return;
    }
    (void)look_at_switch();
    const HANDLE watcher = CreateThread(nullptr, 0, watch_loop, nullptr, 0, nullptr);
    if (watcher == nullptr) {
        wsmod_log("texture_jobs: no thread for the off switch (error %lu)", GetLastError());
        return;
    }
    CloseHandle(watcher);
}

// ---- start-up -----------------------------------------------------------------------------------------------------

/// Checks the bytes at the start of each function.
bool wsmod_loader_jobs_known() {
    return wsmod_game_image_matches_pattern(MAKE_FUNCTION_JOB_RVA, MAKE_FUNCTION_JOB_START) &&
        wsmod_game_image_matches_pattern(MAKE_OBJECT_JOB_RVA, MAKE_OBJECT_JOB_START) &&
        wsmod_game_image_matches_pattern(REPORT_RESULT_RVA, REPORT_RESULT_START) &&
        wsmod_game_image_matches_pattern(LOADER_READ_HEADER_RVA, LOADER_READ_HEADER_START);
}

/// Works out where the works the hooks know are, starts the switch and hooks all four functions as one.
bool wsmod_loader_jobs_install(const bool counting) {
    const uintptr_t base = wsmod_game_image_base();
    g_header_job = base + HEADER_JOB_RVA;
    g_decode_job = base + DECODE_JOB_RVA;
    g_make_texture_vtable = base + MAKE_TEXTURE_WORK_VTABLE_RVA;
    g_file_read_vtable = base + FILE_READ_WORK_VTABLE_RVA;
    g_counting = counting;
    start_switch();

    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, REPORT_RESULT_RVA, (void*)report_detour, (void**)&g_real_report);
    wsmod_hook_list_add(&hooks, MAKE_FUNCTION_JOB_RVA, (void*)make_function_detour, (void**)&g_real_make_function);
    wsmod_hook_list_add(&hooks, MAKE_OBJECT_JOB_RVA, (void*)make_object_detour, (void**)&g_real_make_object);
    wsmod_hook_list_add(&hooks, LOADER_READ_HEADER_RVA, (void*)loader_read_header_detour,
                        (void**)&g_real_loader_read_header);
    if (!wsmod_hook_list_install(&hooks, "texture_jobs")) {
        wsmod_log("texture_jobs: hook failed, the texture loader's jobs stay the game's");
        return false;
    }
    return true;
}

/// Takes each count.
WSModLoaderJobCounts wsmod_loader_jobs_take_counts() {
    const WSModLoaderJobCounts counts = {
            .reads = atomic_exchange(&g_made_read, 0),
            .headers = atomic_exchange(&g_made_header, 0),
            .decodes = atomic_exchange(&g_made_decode, 0),
            .makings = atomic_exchange(&g_made_texture, 0),
            .refused = atomic_exchange(&g_refused, 0),
        };
    return counts;
}
