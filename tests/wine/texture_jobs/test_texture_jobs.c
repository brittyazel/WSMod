// test_texture_jobs.c - test of `texture_jobs` as a whole, on stand-ins for the game's texture loader and job system
//
// A Windows program, run under Wine by run_wine_test.sh. A piece of memory stands in for the game's image: the few
// places the feature looks at are filled in. The loader here makes the jobs the game's does, in the same order, through
// the functions the feature hooked; the test reports the reads and the makings, as the game's other threads would.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "support/check.h"
#include "support/options_check.h"
#include "performance/texture_jobs/light_job.h"
#include "performance/texture_jobs/texture_jobs.h"
#include "platform/files.h"
#include "platform/game/image.h"
#include "platform/game/job_layout.h"
#include "platform/game/time_limit.h"
#include "platform/hook.h"
#include "platform/log.h"
#include "platform/process.h"

#include <windows.h>

#include <stdarg.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/// Where the feature looks in the game (build 16042).
static constexpr uint32_t MAKE_FUNCTION_JOB_RVA = 0x19dca0;
static constexpr uint32_t MAKE_OBJECT_JOB_RVA = 0x19e010;
static constexpr uint32_t REPORT_RESULT_RVA = 0x19e200;
static constexpr uint32_t LOADER_READ_HEADER_RVA = 0x2aee80;
static constexpr uint32_t HEADER_JOB_RVA = 0x2af030;
static constexpr uint32_t DECODE_JOB_RVA = 0x2affc0;
static constexpr uint32_t OTHER_JOB_RVA = 0x300000; ///< not a texture load's
static constexpr uint32_t MAKE_TEXTURE_WORK_VTABLE_RVA = 0xb61fd8;
static constexpr uint32_t FILE_READ_WORK_VTABLE_RVA = 0xb5ff20;
static constexpr uint32_t OTHER_WORK_VTABLE_RVA = 0xb70000; ///< not a texture load's
static constexpr size_t IMAGE_SIZE = 0xc64000;

static constexpr uint32_t LOGICAL_CPUS = 8;
static constexpr uint32_t FAILED_HR = 0x80004005;
/// How many loads are under way at once in test_many.
enum { MANY = 500 };

/// What the function-job maker is given.
typedef struct {
    uint32_t flags;
    uint32_t call_type;
    void* context;
    void* function;
    void* argument;
    uint32_t result_count;
} JobDescription;

typedef uint64_t MakeFunctionJob(const JobDescription* description, uint64_t options, void* dependency, void** out);
typedef uint64_t MakeObjectJob(void* unused1, void* work, void* unused3, void* dependency, void** out);
typedef void ReportResult(void* job, uint32_t hr, uint64_t index);
typedef uint32_t LoaderReadHeader(void* loader);

/// A work object: a read or a texture's making. It keeps the job it is started with, for the test to report.
typedef struct {
    const void* const* vtable;
    atomic_int references;
    void* _Atomic job;
} Work;

/// A texture's loader: its works, and the jobs in the order they are made.
typedef struct {
    Work header_read;
    Work data_read;
    Work making;
    void* header_read_job;
    void* header_job;
    void* data_read_job;
    void* decode_job;
    void* making_job;
    uint32_t data_read_result; ///< What the decode job sees of the data's read.
} Loader;

static uint8_t* g_image;
static uint8_t g_system[0x100];
static bool g_known_build;
static atomic_bool g_off; ///< The off switch's file is there.
static char g_log[4096]; ///< Every line so far.
static DWORD g_main_thread;

// what the feature hooked with
static MakeFunctionJob* g_make_function;
static MakeObjectJob* g_make_object;
static ReportResult* g_report;
static LoaderReadHeader* g_read_header;

// what reached the game's own functions
static atomic_int g_game_functions;
static atomic_int g_game_objects;
static atomic_int g_game_reports;

// the game's functions

/// A job of the game's: only told apart from a light one, by its methods.
static const void* const GAME_JOB_METHODS[21] = {};
static const void* const* g_game_job = GAME_JOB_METHODS;

/// FUN_14019dca0: only counted.
static uint64_t game_make_function([[maybe_unused]] const JobDescription* description,
                                   [[maybe_unused]] const uint64_t options, void* dependency, void** out) {
    CHECK(!wsmod_light_job_is(dependency)); // the game's lists would never hear of it
    atomic_fetch_add(&g_game_functions, 1);
    *out = &g_game_job;
    return 0;
}

/// FUN_14019e010: only counted.
static uint64_t game_make_object([[maybe_unused]] void* unused1, [[maybe_unused]] void* work,
                                 [[maybe_unused]] void* unused3, void* dependency, void** out) {
    CHECK(!wsmod_light_job_is(dependency));
    atomic_fetch_add(&g_game_objects, 1);
    *out = &g_game_job;
    return 0;
}

/// FUN_14019e200: only counted.
static void game_report(void* job, [[maybe_unused]] const uint32_t hr, [[maybe_unused]] const uint64_t index) {
    CHECK(!wsmod_light_job_is(job));
    atomic_fetch_add(&g_game_reports, 1);
}

/// FUN_14001c520: this limit is only its count: no limit when negative, else used up by the first wait.
static int32_t time_left(WSModGameTimeLimit* limit) {
    const int32_t left = limit->ms;
    if (left < 0) {
        return -1;
    }
    limit->ms = 0;
    return left;
}

/// A work's slots 0 and 1.
static uint64_t work_add_reference(Work* work) {
    return (uint64_t)atomic_fetch_add(&work->references, 1);
}

/// See work_add_reference.
static uint64_t work_release(Work* work) {
    return (uint64_t)atomic_fetch_sub(&work->references, 1);
}

/// Slot 2: started with its job.
static void work_start(Work* work, void* job) {
    atomic_store(&work->job, job);
}

/// Slot 3: a cancel, which nothing here does.
static uint64_t work_cancel([[maybe_unused]] Work* work) {
    CHECK(false);
    return 0;
}

static const void* const WORK_METHODS[4] = {
        (const void*)work_add_reference, (const void*)work_release, (const void*)work_start, (const void*)work_cancel,
    };

/// The job the calling thread runs, as the game's texture code finds it: in its record of the job system.
///
/// @return It.
static const WSModLightJob* current_job() {
    DWORD slot;
    memcpy(&slot, g_system + WSMOD_JOB_SYSTEM_TLS_SLOT, sizeof slot);
    void* const* record = TlsGetValue(slot);
    CHECK(record != nullptr);
    return record != nullptr ? record[1] : nullptr;
}

/// Makes a function job as the texture loader does.
///
/// @param rva         Its function.
/// @param loader      Its context.
/// @param dependency  The read it runs after.
/// @param out         Receives the job.
/// @return What the maker returns.
static uint64_t make_function(const uint32_t rva, Loader* loader, void* dependency, void** out) {
    const JobDescription description = {
            .flags = 0xc, .call_type = 2, .context = loader, .function = g_image + rva, .result_count = 1,
        };
    return g_make_function(&description, 0, dependency, out);
}

/// FUN_1402aee80, the loader's header read: makes the read, and the header job after it.
static uint32_t game_read_header(void* context) {
    Loader* loader = context;
    CHECK(g_make_object(nullptr, &loader->header_read, nullptr, nullptr, &loader->header_read_job) == 0);
    CHECK(make_function(HEADER_JOB_RVA, loader, loader->header_read_job, &loader->header_job) == 0);
    return 0x1234;
}

/// FUN_1402af030, the header job's work: makes the data's read, and the decode job after it.
static uint32_t header_work(Loader* loader) {
    CHECK(GetCurrentThreadId() != g_main_thread);
    CHECK(current_job()->dependency == loader->header_read_job);
    CHECK(g_make_object(nullptr, &loader->data_read, nullptr, nullptr, &loader->data_read_job) == 0);
    CHECK(make_function(DECODE_JOB_RVA, loader, loader->data_read_job, &loader->decode_job) == 0);
    return 0;
}

/// FUN_1402affc0, the decode job's work: looks at how the read went, and makes the texture's making.
static uint32_t decode_work(Loader* loader) {
    CHECK(GetCurrentThreadId() != g_main_thread);
    const WSModLightJob* read = current_job()->dependency;
    CHECK(read == loader->data_read_job);
    loader->data_read_result = read->results[0].hr;
    CHECK(g_make_object(nullptr, &loader->making, nullptr, nullptr, &loader->making_job) == 0);
    return 0;
}

// the platform

/// Keeps the line.
void wsmod_log(const char* format, ...) {
    const size_t used = strlen(g_log);
    va_list arguments;
    va_start(arguments, format);
    (void)vsnprintf(g_log + used, sizeof g_log - used, format, arguments);
    va_end(arguments);
}

/// Where the stand-in for the game is.
uintptr_t wsmod_game_image_base() {
    return (uintptr_t)g_image;
}

/// See wsmod_game_image_base.
void* wsmod_game_image_rva_to_ptr(const uint32_t rva, [[maybe_unused]] const size_t length) {
    return g_image + rva;
}

/// See wsmod_game_image_base.
uint32_t wsmod_game_image_rva_of(const void* address) {
    return (uint32_t)((const uint8_t*)address - g_image);
}

/// See wsmod_game_image_base.
bool wsmod_game_image_contains(const void* address) {
    return (const uint8_t*)address >= g_image && (const uint8_t*)address < g_image + IMAGE_SIZE;
}

/// As the test says.
bool wsmod_game_image_matches_pattern([[maybe_unused]] const uint32_t rva, [[maybe_unused]] const char* pattern) {
    return g_known_build;
}

/// Adds to the list.
void wsmod_hook_list_add(WSModHookList* list, const uint32_t rva, void* detour, void** original) {
    const WSModHookTarget target = {.rva = rva, .detour = detour, .original = original};
    list->targets[list->count++] = target;
}

/// Keeps each detour, and gives the stand-in for what it replaces.
bool wsmod_hook_list_install(const WSModHookList* list, [[maybe_unused]] const char* owner) {
    CHECK(list->count == 4);
    for (size_t index = 0; index < list->count; index++) {
        const WSModHookTarget* target = &list->targets[index];
        switch (target->rva) {
            case MAKE_FUNCTION_JOB_RVA:
                g_make_function = (MakeFunctionJob*)target->detour;
                *target->original = (void*)game_make_function;
                break;
            case MAKE_OBJECT_JOB_RVA:
                g_make_object = (MakeObjectJob*)target->detour;
                *target->original = (void*)game_make_object;
                break;
            case REPORT_RESULT_RVA:
                g_report = (ReportResult*)target->detour;
                *target->original = (void*)game_report;
                break;
            case LOADER_READ_HEADER_RVA:
                g_read_header = (LoaderReadHeader*)target->detour;
                *target->original = (void*)game_read_header;
                break;
            default:
                CHECK(false);
        }
    }
    return true;
}

/// As the test says.
uint32_t wsmod_process_logical_cpus() {
    return LOGICAL_CPUS;
}

/// Nothing to set up.
bool wsmod_file_switch_init([[maybe_unused]] WSModFileSwitch* file_switch, const char* relative) {
    CHECK(strcmp(relative, "wsmod\\texture_jobs_off") == 0);
    return true;
}

/// As the test says.
bool wsmod_file_switch_changed(WSModFileSwitch* file_switch, [[maybe_unused]] const uint64_t now_ms) {
    const bool off = atomic_load(&g_off);
    const bool changed = file_switch->on != off;
    file_switch->on = off;
    return changed;
}

// the tests

/// Applies the feature with a section, as the core does.
static bool apply(const WSModIniSection* section, [[maybe_unused]] void* out, [[maybe_unused]] char* err,
                  [[maybe_unused]] const size_t err_size) {
    wsmod_texture_jobs_feature.apply(section);
    return true;
}

/// Writes a jump to a function into the stand-in for the game's image.
///
/// @param rva       Where.
/// @param function  To what.
static void put_function(const uint32_t rva, const void* function) {
    static const uint8_t LOAD_ADDRESS[] = {0x48, 0xb8}; // mov rax, the 8 bytes that follow
    static const uint8_t JUMP[] = {0xff, 0xe0}; // jmp rax
    uint8_t* at = g_image + rva;
    memcpy(at, LOAD_ADDRESS, sizeof LOAD_ADDRESS);
    memcpy(at + 2, &function, sizeof function);
    memcpy(at + 10, JUMP, sizeof JUMP);
}

/// Makes the stand-in for the game's image.
static void make_image() {
    g_image = VirtualAlloc(nullptr, IMAGE_SIZE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CHECK(g_image != nullptr);
    put_function(WSMOD_TIME_LEFT_RVA, (const void*)time_left);
    put_function(HEADER_JOB_RVA, (const void*)header_work);
    put_function(DECODE_JOB_RVA, (const void*)decode_work);
    memcpy(g_image + MAKE_TEXTURE_WORK_VTABLE_RVA, WORK_METHODS, sizeof WORK_METHODS);
    memcpy(g_image + FILE_READ_WORK_VTABLE_RVA, WORK_METHODS, sizeof WORK_METHODS);
    memcpy(g_image + OTHER_WORK_VTABLE_RVA, WORK_METHODS, sizeof WORK_METHODS);
    const DWORD slot = TlsAlloc();
    memcpy(g_system + WSMOD_JOB_SYSTEM_TLS_SLOT, &slot, sizeof slot);
    const uint8_t* system = g_system;
    memcpy(g_image + WSMOD_JOB_SYSTEM_POINTER_RVA, &system, sizeof system);
}

/// Makes a work, with the reference of whoever makes it.
///
/// @param work  Which.
/// @param rva   Its class.
static void work_init(Work* work, const uint32_t rva) {
    work->vtable = (const void* const*)(g_image + rva);
    atomic_store(&work->references, 1);
    atomic_store(&work->job, nullptr);
}

/// Makes a loader that has not begun.
///
/// @param loader  Which.
static void loader_init(Loader* loader) {
    memset(loader, 0, sizeof *loader);
    work_init(&loader->header_read, FILE_READ_WORK_VTABLE_RVA);
    work_init(&loader->data_read, FILE_READ_WORK_VTABLE_RVA);
    work_init(&loader->making, MAKE_TEXTURE_WORK_VTABLE_RVA);
}

/// Waits for a job as the readiness check does: its slot 4.
///
/// @param job  A light job.
/// @param ms   The budget: 0 only looks, negative has no limit.
/// @return Whether it is done.
static bool wait_for(void* job, const int32_t ms) {
    WSModGameTimeLimit limit = {.ms = ms};
    WSModLightJob* light = job;
    CHECK(wsmod_light_job_is(light));
    return ((uint32_t (*)(WSModLightJob*, WSModGameTimeLimit*))light->vtable[4])(light, &limit) != 0;
}

/// Lets go of a light job: its slot 1.
///
/// @param job  It.
static void let_go(void* job) {
    CHECK(wsmod_light_job_is(job));
    (void)((uint32_t (*)(void*))((WSModLightJob*)job)->vtable[1])(job);
}

/// Waits until no light job is left: the pool lets go of one just after it is done.
///
/// @return Whether that came.
static bool none_left() {
    for (int round = 0; round < 2000 && wsmod_light_jobs_live() != 0; round++) {
        Sleep(1);
    }
    return wsmod_light_jobs_live() == 0;
}

/// Turns the off switch, and waits until the feature must have seen it.
///
/// @param off  Which way.
static void turn_off(const bool off) {
    atomic_store(&g_off, off);
    Sleep(WSMOD_FILE_LOOK_INTERVAL_MS * 2);
}

/// Another build of the game: nothing is hooked.
static void test_other_build() {
    char err[256];
    g_known_build = false;
    CHECK(read_options("texture_jobs", "", apply, nullptr, err, sizeof err));
    CHECK(g_make_function == nullptr);
    CHECK(strstr(g_log, "not the build this knows, nothing changed") != nullptr);
}

/// The feature starts, with one thread less than the CPUs.
static void test_start() {
    char err[256];
    g_known_build = true;
    CHECK(read_options("texture_jobs", "", apply, nullptr, err, sizeof err));
    CHECK(g_make_function != nullptr && g_make_object != nullptr && g_report != nullptr && g_read_header != nullptr);
    CHECK(strstr(g_log, "run on 7 threads of WSMod's own") != nullptr);
}

/// One load from its header's read to its making: every job light, each step only after the one before.
static void test_one_load() {
    static Loader loader;
    loader_init(&loader);
    CHECK(g_read_header(&loader) == 0x1234);
    CHECK(wsmod_light_job_is(loader.header_read_job) && wsmod_light_job_is(loader.header_job));
    CHECK(!wait_for(loader.header_job, 0));
    CHECK(!wait_for(loader.header_job, 20)); // its read is not in
    CHECK(loader.data_read_job == nullptr);

    g_report(atomic_load(&loader.header_read.job), 0, 0);
    CHECK(wait_for(loader.header_job, -1));
    CHECK(wsmod_light_job_is(loader.data_read_job) && wsmod_light_job_is(loader.decode_job));
    CHECK(!wait_for(loader.decode_job, 0));

    g_report(atomic_load(&loader.data_read.job), 0x77, 0);
    CHECK(wait_for(loader.decode_job, -1));
    CHECK(loader.data_read_result == 0x77);
    CHECK(!wait_for(loader.making_job, 0));
    g_report(atomic_load(&loader.making.job), 0, 0);
    CHECK(wait_for(loader.making_job, 0));

    let_go(loader.header_read_job);
    let_go(loader.header_job);
    let_go(loader.data_read_job);
    let_go(loader.decode_job);
    let_go(loader.making_job);
    CHECK(none_left());
    CHECK(atomic_load(&loader.header_read.references) == 1 && atomic_load(&loader.data_read.references) == 1 &&
        atomic_load(&loader.making.references) == 1);
    CHECK(atomic_load(&g_game_functions) == 0 && atomic_load(&g_game_objects) == 0 &&
        atomic_load(&g_game_reports) == 0);
}

/// Many loads at once.
static void test_many() {
    static Loader loaders[MANY];
    for (int index = 0; index < MANY; index++) {
        loader_init(&loaders[index]);
        (void)g_read_header(&loaders[index]);
    }
    for (int index = 0; index < MANY; index++) {
        g_report(atomic_load(&loaders[index].header_read.job), 0, 0);
    }
    for (int index = 0; index < MANY; index++) {
        CHECK(wait_for(loaders[index].header_job, -1));
        g_report(atomic_load(&loaders[index].data_read.job), 0, 0);
    }
    for (int index = 0; index < MANY; index++) {
        CHECK(wait_for(loaders[index].decode_job, -1));
        g_report(atomic_load(&loaders[index].making.job), 0, 0);
        CHECK(wait_for(loaders[index].making_job, 0));
        let_go(loaders[index].header_read_job);
        let_go(loaders[index].header_job);
        let_go(loaders[index].data_read_job);
        let_go(loaders[index].decode_job);
        let_go(loaders[index].making_job);
    }
    CHECK(none_left());
}

/// What is not a texture load's stays the game's, and what would depend on a light job is refused.
static void test_others() {
    Work read;
    Work other;
    void* job = nullptr;
    atomic_store(&g_game_functions, 0);
    atomic_store(&g_game_objects, 0);
    atomic_store(&g_game_reports, 0);

    work_init(&read, FILE_READ_WORK_VTABLE_RVA); // a read, but not the texture loader's
    CHECK(g_make_object(nullptr, &read, nullptr, nullptr, &job) == 0 && !wsmod_light_job_is(job));
    work_init(&other, OTHER_WORK_VTABLE_RVA);
    CHECK(g_make_object(nullptr, &other, nullptr, nullptr, &job) == 0 && !wsmod_light_job_is(job));
    CHECK(make_function(OTHER_JOB_RVA, nullptr, nullptr, &job) == 0 && !wsmod_light_job_is(job));
    CHECK(make_function(HEADER_JOB_RVA, nullptr, job, &job) == 0 && !wsmod_light_job_is(job));
    work_init(&other, MAKE_TEXTURE_WORK_VTABLE_RVA); // a making after a job of the game's
    CHECK(g_make_object(nullptr, &other, nullptr, job, &job) == 0 && !wsmod_light_job_is(job));
    CHECK(atomic_load(&g_game_objects) == 3 && atomic_load(&g_game_functions) == 2);
    g_report(job, 0, 0);
    CHECK(atomic_load(&g_game_reports) == 1);

    Work making;
    void* light = nullptr;
    work_init(&making, MAKE_TEXTURE_WORK_VTABLE_RVA);
    CHECK(g_make_object(nullptr, &making, nullptr, nullptr, &light) == 0 && wsmod_light_job_is(light));
    work_init(&other, OTHER_WORK_VTABLE_RVA);
    CHECK(g_make_object(nullptr, &other, nullptr, light, &job) == FAILED_HR);
    CHECK(make_function(OTHER_JOB_RVA, nullptr, light, &job) == FAILED_HR);
    CHECK(atomic_load(&g_game_objects) == 3 && atomic_load(&g_game_functions) == 2);
    CHECK(strstr(g_log, "a object job depending on a light job could not be light") != nullptr);
    g_report(light, 0, 0);
    let_go(light);
    CHECK(none_left());
}

/// The off switch: a load under way goes over to the game's jobs at the next step that depends on nothing, a new one
/// is the game's from its start, and both are light again once the file is gone.
static void test_off_switch() {
    static Loader under_way;
    static Loader begun_off;
    static Loader begun_after;
    loader_init(&under_way);
    (void)g_read_header(&under_way);
    turn_off(true);
    atomic_store(&g_game_functions, 0);
    atomic_store(&g_game_objects, 0);
    g_report(atomic_load(&under_way.header_read.job), 0, 0);
    CHECK(wait_for(under_way.header_job, -1));
    CHECK(!wsmod_light_job_is(under_way.data_read_job) && !wsmod_light_job_is(under_way.decode_job));
    CHECK(atomic_load(&g_game_objects) == 1 && atomic_load(&g_game_functions) == 1);
    let_go(under_way.header_read_job);
    let_go(under_way.header_job);
    CHECK(none_left());

    loader_init(&begun_off);
    (void)g_read_header(&begun_off);
    CHECK(!wsmod_light_job_is(begun_off.header_read_job) && !wsmod_light_job_is(begun_off.header_job));
    CHECK(atomic_load(&g_game_objects) == 2 && atomic_load(&g_game_functions) == 2);

    turn_off(false);
    loader_init(&begun_after);
    (void)g_read_header(&begun_after);
    CHECK(wsmod_light_job_is(begun_after.header_read_job) && wsmod_light_job_is(begun_after.header_job));
}

/// Runs every test.
///
/// @return 0 if every check passed, 1 if any failed (check_report's result).
int main() {
    g_main_thread = GetCurrentThreadId();
    make_image();
    test_other_build();
    test_start();
    test_one_load();
    test_many();
    test_others();
    test_off_switch();
    return check_report();
}
