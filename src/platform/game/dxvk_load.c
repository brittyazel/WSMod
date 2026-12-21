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
#include <wchar.h>

/// DXVK's DLLs that WildStar loads from the system folder.
static const char* const DLLS[] = {"dxgi.dll", "d3d11.dll"};
static constexpr size_t DLL_COUNT = sizeof DLLS / sizeof DLLS[0];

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
static wchar_t g_game_folder[WSMOD_MAX_PATH]; ///< The exe's folder, without a trailing backslash.
static UINT g_game_folder_length;
static atomic_bool g_dxgi_logged;
static atomic_bool g_d3d11_logged;

/// Replacement for kernel32!GetSystemDirectoryW. The game's two calls before it loads dxgi.dll and d3d11.dll get the
/// game's folder, as GetSystemDirectoryW would give it (logged the first time each); every other call the system
/// folder.
///
/// @param buffer  Receives the path, NUL-terminated.
/// @param size    Room in `buffer`, in characters.
/// @return As GetSystemDirectoryW.
static UINT WINAPI get_system_directory_detour(const LPWSTR buffer, const UINT size) {
    const void* caller = __builtin_return_address(0);
    const bool dxgi = caller == g_dxgi_return;
    if (!dxgi && caller != g_d3d11_return) {
        return g_real_get_system_directory(buffer, size);
    }
    if (!atomic_exchange_explicit(dxgi ? &g_dxgi_logged : &g_d3d11_logged, true, memory_order_relaxed)) {
        wsmod_log("dxvk_load: the game loads %s from %ls", dxgi ? "dxgi.dll" : "d3d11.dll", g_game_folder);
    }
    if (!buffer || size <= g_game_folder_length) {
        return g_game_folder_length + 1; // the room it needs, with the terminator
    }
    wmemcpy(buffer, g_game_folder, g_game_folder_length + 1);
    return g_game_folder_length;
}

/// Checks that both DLLs are in the game folder and are 64-bit DLLs.
///
/// @return True if both are; otherwise false, said why (nothing when neither is there).
static bool dlls_ready() {
    size_t found = 0;
    const char* present = nullptr;
    for (size_t i = 0; i < DLL_COUNT; i++) {
        char path[WSMOD_MAX_PATH];
        if (!wsmod_files_install_path(DLLS[i], path, sizeof path) || !wsmod_files_exists(path)) {
            continue;
        }
        if (!wsmod_dll_file_is_x64(path)) {
            wsmod_log("dxvk_load: the game folder's %s is not a 64-bit DLL (DXVK's are in its x64 folder): the game "
                      "loads the system's DirectX", DLLS[i]);
            return false;
        }
        found++;
        present = DLLS[i];
    }
    if (found == 1) {
        wsmod_log("dxvk_load: only %s is in the game folder, not DXVK's pair (d3d11.dll and dxgi.dll): the game loads "
                  "the system's", present);
    }
    return found == DLL_COUNT;
}

/// With both DLLs ready, checks the game's two call sites, reads the exe's folder in UTF-16, then hooks
/// GetSystemDirectoryW.
void wsmod_game_dxvk_load_install() {
    if (!dlls_ready()) {
        return;
    }
    if (!wsmod_game_image_matches(DXGI_CALL_RVA, DXGI_CALL_BYTES, sizeof DXGI_CALL_BYTES) ||
        !wsmod_game_image_matches(D3D11_CALL_RVA, D3D11_CALL_BYTES, sizeof D3D11_CALL_BYTES)) {
        wsmod_log("dxvk_load: the game's DirectX loading is not the build this knows, it loads the system's");
        return;
    }
    const DWORD length = GetModuleFileNameW(nullptr, g_game_folder, WSMOD_MAX_PATH);
    wchar_t* slash = length > 0 && length < WSMOD_MAX_PATH ? wcsrchr(g_game_folder, L'\\') : nullptr;
    if (!slash) {
        wsmod_log("dxvk_load: the game's folder could not be read, it loads the system's DirectX");
        return;
    }
    *slash = L'\0';
    g_game_folder_length = (UINT)(slash - g_game_folder);
    if (g_game_folder_length + LONGEST_NAME_ADDED >= GAME_PATH_ROOM) {
        wsmod_log("dxvk_load: the game's folder's path is too long for the game to add \\d3d11.dll to it (%u "
                  "characters), it loads the system's DirectX", g_game_folder_length);
        return;
    }
    g_dxgi_return = wsmod_game_image_rva_to_ptr(DXGI_RETURN_RVA, 1);
    g_d3d11_return = wsmod_game_image_rva_to_ptr(D3D11_RETURN_RVA, 1);
    if (!wsmod_hook_install_api(L"kernel32.dll", "GetSystemDirectoryW", (void*)get_system_directory_detour,
                                (void**)&g_real_get_system_directory)) {
        wsmod_log("dxvk_load: GetSystemDirectoryW could not be hooked, the game loads the system's DirectX");
        return;
    }
    wsmod_log("dxvk_load: the game loads dxgi.dll and d3d11.dll from its own folder (DXVK's) instead of the system's");
}
