// dll.c - loading a DLL and finding its exports
//
// Thin wrappers over LoadLibraryExA and GetProcAddress, and a LoadLibraryW hook that swaps system DLLs for others.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dll.h"

#include "encoding.h"
#include "files.h"
#include "hook.h"
#include "log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdio.h>
#include <wchar.h>

/// kernel32!LoadLibraryW: loads a DLL by its name or path and returns its handle (nullptr on failure).
///
/// @param file_name  The name or path.
/// @return The module, or nullptr.
typedef HMODULE WINAPI LoadLibraryWFunction(LPCWSTR file_name);

/// One system DLL that is loaded from another file.
typedef struct {
    wchar_t from[WSMOD_MAX_PATH]; ///< The system DLL's full path.
    wchar_t to[WSMOD_MAX_PATH]; ///< The file loaded in its place.
    atomic_bool logged; ///< Its first swap was logged.
} Redirect;

/// The most system DLLs swapped.
static constexpr size_t MAX_REDIRECTS = 4;
static Redirect g_redirects[MAX_REDIRECTS];
/// How many are filled in: each is written before the count that includes it is stored (release).
static atomic_size_t g_redirect_count;
static LoadLibraryWFunction* g_real_load_library;

/// Loads the DLL and reports GetLastError if it fails. LOAD_WITH_ALTERED_SEARCH_PATH looks for the DLLs it needs
/// in its own folder first (a mod's own helpers, or a C++ runtime shipped beside it), not only the game's.
WSModDll* wsmod_dll_load(const char* path, unsigned long* error) {
    const HMODULE module = LoadLibraryExA(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!module && error) {
        *error = GetLastError();
    }
    return (WSModDll*)module;
}

/// Looks the name up with GetProcAddress and returns it as a plain pointer.
void* wsmod_dll_export(WSModDll* dll, const char* name) {
    return (void*)GetProcAddress((HMODULE)dll, name);
}

/// Replacement for kernel32!LoadLibraryW: a path equal (case aside) to a swapped system DLL's loads the game folder's
/// copy instead, logged the first time (and should that fail, the system's after all); anything else is loaded as
/// asked.
///
/// @param file_name  The name or path.
/// @return The module, or nullptr.
static HMODULE WINAPI load_library_detour(const LPCWSTR file_name) {
    const size_t count = atomic_load_explicit(&g_redirect_count, memory_order_acquire);
    for (size_t i = 0; file_name && i < count; i++) {
        Redirect* redirect = &g_redirects[i];
        if (_wcsicmp(file_name, redirect->from) != 0) {
            continue;
        }
        const HMODULE module = g_real_load_library(redirect->to);
        const DWORD error = module ? 0 : GetLastError();
        if (!atomic_exchange_explicit(&redirect->logged, true, memory_order_relaxed)) {
            if (module) {
                wsmod_log("dll: %ls loaded as %ls", redirect->from, redirect->to);
            }
            else {
                wsmod_log("dll: %ls could not be loaded (error %lu), so the system's is", redirect->to, error);
            }
        }
        return module ? module : g_real_load_library(file_name);
    }
    return g_real_load_library(file_name);
}

/// Writes `folder\name` into `out`.
///
/// @param out     Receives the path.
/// @param folder  The folder, without a trailing backslash.
/// @param name    The file name.
/// @return False if it does not fit in WSMOD_MAX_PATH characters.
static bool join_path(wchar_t* out, const wchar_t* folder, const wchar_t* name) {
    const int written = swprintf(out, WSMOD_MAX_PATH, L"%ls\\%ls", folder, name);
    return written > 0 && written < WSMOD_MAX_PATH;
}

/// Reads the system folder and the exe's folder in UTF-16 (no conversion of the ANSI code page's paths), fills an
/// entry for each DLL and loads its copy; if all are loaded and LoadLibraryW is hooked, publishes them all at once
/// (release), else lets the loaded copies go.
bool wsmod_dll_use_game_folder_copies(const char* const* names, const size_t count) {
    if (count == 0 || count > MAX_REDIRECTS || atomic_load_explicit(&g_redirect_count, memory_order_relaxed) != 0) {
        wsmod_log("dll: %zu DLLs to swap for the game folder's refused (at most %zu, once)", count, MAX_REDIRECTS);
        return false;
    }
    wchar_t system_folder[WSMOD_MAX_PATH];
    wchar_t game_folder[WSMOD_MAX_PATH];
    const UINT system_length = GetSystemDirectoryW(system_folder, WSMOD_MAX_PATH);
    const DWORD game_length = GetModuleFileNameW(nullptr, game_folder, WSMOD_MAX_PATH);
    wchar_t* slash = game_length > 0 && game_length < WSMOD_MAX_PATH ? wcsrchr(game_folder, L'\\') : nullptr;
    if (system_length == 0 || system_length >= WSMOD_MAX_PATH || !slash) {
        wsmod_log("dll: the system folder or the game's could not be read, the system's DLLs are loaded as before");
        return false;
    }
    *slash = L'\0';

    HMODULE loaded[MAX_REDIRECTS] = {};
    bool ready = true;
    for (size_t i = 0; ready && i < count; i++) {
        Redirect* redirect = &g_redirects[i];
        wchar_t name[WSMOD_MAX_PATH];
        if (!wsmod_encoding_utf8_to_wide(names[i], name, WSMOD_MAX_PATH) ||
            !join_path(redirect->from, system_folder, name) || !join_path(redirect->to, game_folder, name)) {
            wsmod_log("dll: the paths of %s do not fit, the system's DLLs are loaded as before", names[i]);
            ready = false;
            break;
        }
        loaded[i] = LoadLibraryW(redirect->to); // not hooked yet: the copy itself
        if (!loaded[i]) {
            wsmod_log("dll: %ls could not be loaded (error %lu), the system's DLLs are loaded as before",
                      redirect->to, GetLastError());
            ready = false;
            break;
        }
        atomic_store_explicit(&redirect->logged, false, memory_order_relaxed);
    }
    if (ready && !wsmod_hook_install_api(L"kernel32.dll", "LoadLibraryW", (void*)load_library_detour,
                                         (void**)&g_real_load_library)) {
        wsmod_log("dll: LoadLibraryW could not be hooked, the system's DLLs are loaded as before");
        ready = false;
    }
    if (!ready) {
        for (size_t i = 0; i < count; i++) {
            if (loaded[i]) {
                FreeLibrary(loaded[i]);
            }
        }
        return false;
    }
    atomic_store_explicit(&g_redirect_count, count, memory_order_release); // every entry at once
    return true;
}
