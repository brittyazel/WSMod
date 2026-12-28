// process.c - the process's command line, the machine's CPUs, and ending the process
//
// Plain facts about the process. Changing what the game sees is a feature's job, not done here.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "process.h"

#include "log.h"

#include <windows.h>

#include <stdlib.h>

/// Returns what GetCommandLineW reports.
const wchar_t* wsmod_process_command_line() {
    return GetCommandLineW();
}

/// Counts the RelationProcessorCore entries GetLogicalProcessorInformation reports.
uint32_t wsmod_process_physical_cores() {
    DWORD size = 0;
    if (GetLogicalProcessorInformation(nullptr, &size) || GetLastError() != ERROR_INSUFFICIENT_BUFFER) {
        return 0;
    }
    SYSTEM_LOGICAL_PROCESSOR_INFORMATION* entries = malloc(size);
    if (!entries) {
        return 0;
    }
    uint32_t cores = 0;
    if (GetLogicalProcessorInformation(entries, &size)) {
        const size_t count = size / sizeof entries[0];
        for (size_t i = 0; i < count; i++) {
            if (entries[i].Relationship == RelationProcessorCore) {
                cores++;
            }
        }
    }
    free(entries);
    return cores;
}

/// What GetSystemInfo reports (it does not count beyond the calling thread's processor group, nor does the game).
uint32_t wsmod_process_logical_cpus() {
    SYSTEM_INFO system;
    GetSystemInfo(&system);
    return system.dwNumberOfProcessors != 0 ? (uint32_t)system.dwNumberOfProcessors : 1;
}

/// With an exit code that says it failed.
void wsmod_process_end() {
    wsmod_log("process: ended before the game starts");
    ExitProcess(1);
}
