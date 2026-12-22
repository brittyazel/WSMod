// dxvk_load.c - the game on DXVK from its own folder (see dxvk_load.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "dxvk_load.h"

#include "image.h"

#include "../dll.h"
#include "../files.h"
#include "../hook.h"
#include "../log.h"

#include <windows.h>

#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <wchar.h>

/// DXVK's DLLs that WildStar loads from the system folder, in the order it loads them (and they are loaded here).
static const char* const DLLS[] = {"dxgi.dll", "d3d11.dll"};
static const wchar_t* const DLLS_WIDE[] = {L"dxgi.dll", L"d3d11.dll"};
static constexpr size_t DLL_COUNT = sizeof DLLS / sizeof DLLS[0];

/// A folder DXVK's pair may be in.
typedef struct DxvkFolder {
    const char* relative; ///< Its path from the game folder, ending in a backslash ("" for the game folder).
    const wchar_t* suffix; ///< What it adds to the game folder's path, in UTF-16 ("" for the game folder).
    const char* name; ///< Its name, for the log.
} DxvkFolder;

/// The folders, in the order they are tried: the game folder first (DXVK copied in by hand), then wsmod\mods (an
/// add-on installer's).
static const DxvkFolder FOLDERS[] = {
        {.relative = "", .suffix = L"", .name = "the game folder"},
        {.relative = "wsmod\\mods\\", .suffix = L"\\wsmod\\mods", .name = "wsmod\\mods"},
    };
static constexpr size_t FOLDER_COUNT = sizeof FOLDERS / sizeof FOLDERS[0];

/// The settings file DXVK reads, and the environment variable that names another one.
static const char* const DXVK_CONF = "dxvk.conf";
static const wchar_t* const DXVK_CONF_WIDE = L"dxvk.conf";
static const wchar_t* const DXVK_CONFIG_FILE_VARIABLE = L"DXVK_CONFIG_FILE";

/// The game's two calls to GetSystemDirectoryW before it loads dxgi.dll and d3d11.dll (FUN_140276670, build 16042):
/// `mov edx, edi` (the buffer's size, 260), `call [rip + GetSystemDirectoryW]`, then the lines after it.
static constexpr uint32_t DXGI_CALL_RVA = 0x2766a3;
static constexpr uint8_t DXGI_CALL_BYTES[] = {
        0x8b, 0xd7, // mov edx, edi
        0xff, 0x15, 0xd5, 0x2e, 0x6e, 0x00, // call qword ptr [rip + 0x6e2ed5]: GetSystemDirectoryW
        0x45, 0x33, 0xff, // xor r15d, r15d
        0x85, 0xc0, // test eax, eax
    };
static constexpr uint32_t D3D11_CALL_RVA = 0x276746;
static constexpr uint8_t D3D11_CALL_BYTES[] = {
        0x8b, 0xd7, // mov edx, edi
        0xff, 0x15, 0x32, 0x2e, 0x6e, 0x00, // call qword ptr [rip + 0x6e2e32]: GetSystemDirectoryW
        0x85, 0xc0, // test eax, eax
        0x75, 0x05, // jne +5
    };
/// The room in the game's path buffer, in characters with the terminator (`mov edi, 0x104` in FUN_140276670), and
/// the most the game adds to the folder: "\\d3d11.dll", 10 characters.
static constexpr UINT GAME_PATH_ROOM = 260;
static constexpr UINT LONGEST_NAME_ADDED = 10;
/// Each call's return address: the byte after the 6-byte call, which starts 2 bytes into its run.
static constexpr uint32_t DXGI_RETURN_RVA = DXGI_CALL_RVA + 8;
static constexpr uint32_t D3D11_RETURN_RVA = D3D11_CALL_RVA + 8;

/// kernel32!GetSystemDirectoryW: writes the system folder's path into `buffer`.
///
/// @param buffer  Receives the path, NUL-terminated.
/// @param size    Room in `buffer`, in characters.
/// @return The path's length without the terminator, or, if it does not fit, the room it needs with the terminator
///         (0 on failure).
typedef UINT WINAPI SystemDirectory(LPWSTR buffer, UINT size);

// declared through the type, so the compiler checks that the detour matches the function it replaces
static SystemDirectory get_system_directory_detour;

static SystemDirectory* g_real_get_system_directory;
static const void* g_dxgi_return; ///< The return address of the call before the game loads dxgi.dll,
static const void* g_d3d11_return; ///< and of the one before it loads d3d11.dll.
static wchar_t g_dxvk_folder[WSMOD_MAX_PATH]; ///< The folder DXVK's pair is loaded from, without a trailing backslash.
static UINT g_dxvk_folder_length;
/// True once DXVK's pair is loaded: the game's two calls are then answered with its folder.
static atomic_bool g_active;
static atomic_bool g_dxgi_logged;
static atomic_bool g_d3d11_logged;

/// Replacement for kernel32!GetSystemDirectoryW. The game's two calls before it loads dxgi.dll and d3d11.dll get the
/// folder DXVK's pair is in, as GetSystemDirectoryW would give it (logged the first time each); every other call the
/// system folder.
///
/// @param buffer  Receives the path, NUL-terminated.
/// @param size    Room in `buffer`, in characters.
/// @return As GetSystemDirectoryW.
static UINT WINAPI get_system_directory_detour(const LPWSTR buffer, const UINT size) {
    const void* caller = __builtin_return_address(0);
    const bool dxgi = caller == g_dxgi_return;
    if ((!dxgi && caller != g_d3d11_return) || !atomic_load_explicit(&g_active, memory_order_acquire)) {
        return g_real_get_system_directory(buffer, size);
    }
    if (!atomic_exchange_explicit(dxgi ? &g_dxgi_logged : &g_d3d11_logged, true, memory_order_relaxed)) {
        wsmod_log("dxvk_load: the game loads %s from %ls", dxgi ? "dxgi.dll" : "d3d11.dll", g_dxvk_folder);
    }
    if (!buffer || size <= g_dxvk_folder_length) {
        return g_dxvk_folder_length + 1; // the room it needs, with the terminator
    }
    wmemcpy(buffer, g_dxvk_folder, g_dxvk_folder_length + 1);
    return g_dxvk_folder_length;
}

/// Checks that both DLLs are in a folder and are 64-bit DLLs.
///
/// @param folder  The folder.
/// @return True if both are; otherwise false, said why (nothing when neither is there).
static bool pair_ready(const DxvkFolder* folder) {
    size_t found = 0;
    const char* present = nullptr;
    for (size_t i = 0; i < DLL_COUNT; i++) {
        char relative[WSMOD_MAX_PATH];
        char path[WSMOD_MAX_PATH];
        const int length = snprintf(relative, sizeof relative, "%s%s", folder->relative, DLLS[i]);
        if (length < 0 || (size_t)length >= sizeof relative ||
            !wsmod_files_install_path(relative, path, sizeof path) || !wsmod_files_exists(path)) {
            continue;
        }
        if (!wsmod_dll_file_is_x64(path)) {
            wsmod_log("dxvk_load: the %s in %s is not a 64-bit DLL (DXVK's are in its x64 folder): it is not used",
                      DLLS[i], folder->name);
            return false;
        }
        found++;
        present = DLLS[i];
    }
    if (found == 1) {
        wsmod_log("dxvk_load: only %s is in %s, not DXVK's pair (d3d11.dll and dxgi.dll): it is not used",
                  present, folder->name);
    }
    return found == DLL_COUNT;
}

/// Picks the folder DXVK's pair is taken from: the first of FOLDERS that holds a ready pair. Says so when a later
/// folder holds one too, as it is then not used.
///
/// @return The folder, or nullptr if none holds a ready pair.
static const DxvkFolder* pick_folder() {
    const DxvkFolder* picked = nullptr;
    for (size_t i = 0; i < FOLDER_COUNT; i++) {
        if (!pair_ready(&FOLDERS[i])) {
            continue;
        }
        if (!picked) {
            picked = &FOLDERS[i];
        }
        else {
            wsmod_log("dxvk_load: %s holds DXVK's pair too; the pair in %s is used", FOLDERS[i].name, picked->name);
        }
    }
    return picked;
}

/// Builds the full path of a file in the folder DXVK's pair is in.
///
/// @param name      The file's name.
/// @param out       Receives the path.
/// @param out_size  Room in `out`, in characters.
/// @return False if it does not fit.
static bool dxvk_folder_path(const wchar_t* name, wchar_t* out, const size_t out_size) {
    const int length = swprintf(out, out_size, L"%ls\\%ls", g_dxvk_folder, name);
    return length > 0 && (size_t)length < out_size;
}

/// Says so if a load by name alone would not get the DLLs just loaded: another copy of one, loaded before WSMod
/// started (by an overlay that injects itself, say), is found first. The game and WSMod's D3D11 hooks still get DXVK's,
/// by full path, but DXVK's d3d11.dll imports dxgi.dll by name.
///
/// @param loaded  The pair just loaded, in the order of DLLS.
static void warn_if_shadowed(const HMODULE loaded[DLL_COUNT]) {
    for (size_t i = 0; i < DLL_COUNT; i++) {
        const HMODULE by_name = GetModuleHandleW(DLLS_WIDE[i]);
        if (by_name == loaded[i]) {
            continue;
        }
        wchar_t other[WSMOD_MAX_PATH] = L"?";
        if (by_name) {
            (void)GetModuleFileNameW(by_name, other, WSMOD_MAX_PATH);
        }
        wsmod_log("dxvk_load: another %s (%ls) was loaded before WSMod started, and a load by name finds it: "
                  "DXVK may not work with it", DLLS[i], other);
    }
}

/// Loads DXVK's pair by full path, dxgi.dll first, so that every later load of either (by name or by this path)
/// gets these. If one fails, the other is let go again, so the game is left on the system's pair whole.
///
/// @return True if both loaded.
static bool load_pair() {
    HMODULE loaded[DLL_COUNT] = {nullptr};
    for (size_t i = 0; i < DLL_COUNT; i++) {
        wchar_t path[WSMOD_MAX_PATH];
        if (dxvk_folder_path(DLLS_WIDE[i], path, WSMOD_MAX_PATH)) {
            // LOAD_WITH_ALTERED_SEARCH_PATH: what the DLL imports is looked for in its own folder first
            loaded[i] = LoadLibraryExW(path, nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
        }
        if (!loaded[i]) {
            wsmod_log("dxvk_load: %ls\\%s could not be loaded (error %lu), the game loads the system's DirectX",
                      g_dxvk_folder, DLLS[i], GetLastError());
            for (size_t j = 0; j < i; j++) {
                FreeLibrary(loaded[j]);
            }
            return false;
        }
    }
    warn_if_shadowed(loaded);
    return true;
}

/// For a pair in wsmod\mods, points DXVK at the dxvk.conf beside it, if there is one, by setting DXVK_CONFIG_FILE
/// before DXVK is loaded: without it, DXVK reads only a dxvk.conf in the game's working folder. An environment
/// variable that is set already is left as it is.
///
/// @param folder  The folder the pair is in.
static void point_at_dxvk_conf(const DxvkFolder* folder) {
    if (folder->relative[0] == '\0') {
        return; // the game folder's dxvk.conf is the one DXVK finds by itself
    }
    char relative[WSMOD_MAX_PATH];
    char path[WSMOD_MAX_PATH];
    const int length = snprintf(relative, sizeof relative, "%s%s", folder->relative, DXVK_CONF);
    if (length < 0 || (size_t)length >= sizeof relative || !wsmod_files_install_path(relative, path, sizeof path) ||
        !wsmod_files_exists(path)) {
        return;
    }
    wchar_t existing[2];
    if (GetEnvironmentVariableW(DXVK_CONFIG_FILE_VARIABLE, existing, 2) > 0) {
        wsmod_log("dxvk_load: DXVK_CONFIG_FILE is set already, so DXVK reads that file, not %s's dxvk.conf",
                  folder->name);
        return;
    }
    wchar_t conf[WSMOD_MAX_PATH];
    if (!dxvk_folder_path(DXVK_CONF_WIDE, conf, WSMOD_MAX_PATH) ||
        !SetEnvironmentVariableW(DXVK_CONFIG_FILE_VARIABLE, conf)) {
        wsmod_log("dxvk_load: DXVK_CONFIG_FILE could not be set, so DXVK does not read %s's dxvk.conf", folder->name);
        return;
    }
    wsmod_log("dxvk_load: DXVK reads its settings from %ls (DXVK_CONFIG_FILE)", conf);
}

/// Picks the folder, checks the game's two call sites, builds the folder's UTF-16 path, hooks GetSystemDirectoryW
/// (answering the game with the folder only once the pair is loaded), points DXVK at a dxvk.conf beside a pair in
/// wsmod\mods, then loads the pair.
void wsmod_game_dxvk_load_install() {
    const DxvkFolder* folder = pick_folder();
    if (!folder) {
        return;
    }
    if (!wsmod_game_image_matches(DXGI_CALL_RVA, DXGI_CALL_BYTES, sizeof DXGI_CALL_BYTES) ||
        !wsmod_game_image_matches(D3D11_CALL_RVA, D3D11_CALL_BYTES, sizeof D3D11_CALL_BYTES)) {
        wsmod_log("dxvk_load: the game's DirectX loading is not the build this knows, it loads the system's");
        return;
    }
    const DWORD length = GetModuleFileNameW(nullptr, g_dxvk_folder, WSMOD_MAX_PATH);
    wchar_t* slash = length > 0 && length < WSMOD_MAX_PATH ? wcsrchr(g_dxvk_folder, L'\\') : nullptr;
    if (!slash) {
        wsmod_log("dxvk_load: the game's folder could not be read, it loads the system's DirectX");
        return;
    }
    *slash = L'\0';
    const size_t game_folder_length = (size_t)(slash - g_dxvk_folder);
    const size_t suffix_length = wcslen(folder->suffix);
    if (game_folder_length + suffix_length + LONGEST_NAME_ADDED >= GAME_PATH_ROOM) {
        wsmod_log("dxvk_load: %s's path is too long for the game to add \\d3d11.dll to it (%zu characters), it loads "
                  "the system's DirectX", folder->name, game_folder_length + suffix_length);
        return;
    }
    wmemcpy(g_dxvk_folder + game_folder_length, folder->suffix, suffix_length + 1);
    g_dxvk_folder_length = (UINT)(game_folder_length + suffix_length);
    g_dxgi_return = wsmod_game_image_rva_to_ptr(DXGI_RETURN_RVA, 1);
    g_d3d11_return = wsmod_game_image_rva_to_ptr(D3D11_RETURN_RVA, 1);
    // hooked before the pair is loaded and answering only after: a pair loaded with no hook would leave the game
    // loading the system's by full path beside them
    if (!wsmod_hook_install_api(L"kernel32.dll", "GetSystemDirectoryW", (void*)get_system_directory_detour,
                                (void**)&g_real_get_system_directory)) {
        wsmod_log("dxvk_load: GetSystemDirectoryW could not be hooked, the game loads the system's DirectX");
        return;
    }
    point_at_dxvk_conf(folder);
    if (!load_pair()) {
        return;
    }
    atomic_store_explicit(&g_active, true, memory_order_release);
    wsmod_log("dxvk_load: the game loads dxgi.dll and d3d11.dll from %s (DXVK's) instead of the system's",
              folder->name);
}

/// Once DXVK's pair is loaded, its folder, as the game's calls are answered; until then the real GetSystemDirectoryW's.
bool wsmod_game_directx_path(const wchar_t* name, wchar_t* out, const size_t size) {
    if (atomic_load_explicit(&g_active, memory_order_acquire)) {
        return dxvk_folder_path(name, out, size);
    }
    wchar_t folder[WSMOD_MAX_PATH];
    const UINT length = GetSystemDirectoryW(folder, WSMOD_MAX_PATH); // hooked or not: we are not the game's callers
    if (length == 0 || length >= WSMOD_MAX_PATH) {
        return false;
    }
    const int written = swprintf(out, size, L"%ls\\%ls", folder, name);
    return written > 0 && (size_t)written < size;
}
