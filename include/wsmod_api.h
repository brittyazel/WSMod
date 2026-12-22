// wsmod_api.h - the interface between the mod loader and mod DLLs.
//
// A mod is a DLL placed in  <game folder>\wsmod\mods\  that exports
//
//     WSMOD_EXPORT bool WSModInit(const WSModApi *api);
//
// The loader calls it once, on the main thread, after all of the game's DLLs
// are loaded and just before the game's own entry point runs. Return false to
// report failure (it is logged; the game still starts). The `api` pointer stays
// valid for the life of the process, so a mod may keep it.
//
// C++ mods work too (the header is extern "C"-safe), but WSModInit must be declared extern "C".
// The only things crossing the boundary are plain C types, so the compiler's C++ ABI never matters.
// The header itself needs only C99 or C++11: a mod may be built with any of them.
//
// Addresses are RVAs: an offset from the image base. A decompiler address
// (0x14034a3a0) minus WSMOD_PREFERRED_BASE (0x140000000) is the RVA.
// Never hard-code absolute addresses: the image may be relocated.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_API_H
#define WSMOD_API_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>
#if !defined(__cplusplus) && (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
#include <stdbool.h> // bool is a keyword only from C23 on
#endif

#ifdef __cplusplus
extern "C" {


#endif

// macros, not constexpr: the header must work for mods built as C before C23

/// Version of this interface. A mod should check WSModApi::version against it.
#define WSMOD_API_VERSION 1u
/// Image base the decompilation addresses assume: a decompiler address minus this is the RVA.
#define WSMOD_PREFERRED_BASE 0x140000000ull

/// Marks a function a DLL exports (put it on WSModInit).
#ifdef _WIN32
#define WSMOD_EXPORT __declspec(dllexport)
#else
#define WSMOD_EXPORT
#endif

/// Tells whether the loader a mod was given has a WSModApi entry: entries added after the first version are appended
/// at the end, so a mod checks this before it calls one (`WSMOD_API_HAS(api, hook_install_api)`). A loader older than
/// the entry simply has a shorter struct_size.
#define WSMOD_API_HAS(api, entry) \
    ((api)->struct_size >= offsetof(WSModApi, entry) + sizeof((api)->entry))

/// What the loader gives each mod: information about the game and a few functions to act on it.
typedef struct WSModApi {
    uint32_t version; ///< WSMOD_API_VERSION the loader was built with.
    uint32_t struct_size; ///< sizeof(WSModApi) of the loader; check before using newer fields.
    uintptr_t image_base; ///< Where WildStar64.exe is loaded now.

    /// Call to append a printf-style line to wsmod.log. The loader puts the date, time and thread id in front of it
    /// and a newline after it; a line longer than 1022 bytes in all is cut there. Any thread may call it.
    ///
    /// @param format  A printf-style format string.
    /// @param ...     The values the format string refers to.
    void (*log)(const char* format, ...);

    /// Call to turn an RVA (a decompiler address minus WSMOD_PREFERRED_BASE) into a pointer you can read or patch.
    ///
    /// @param rva     Offset from the image base.
    /// @param length  How many bytes the caller will access there.
    /// @return The pointer, or nullptr if [rva, rva+length) is outside the image.
    void*(*rva_to_ptr)(uint32_t rva, size_t length);

    /// Call to replace a game function with your own detour. The detour must use the same calling convention
    /// and signature as the target.
    ///
    /// @param rva       Offset of the target function from the image base.
    /// @param detour    The replacement function.
    /// @param original  Receives a pointer that calls the unmodified function (the "trampoline"); call
    ///                  it from the detour to continue with the game's own behaviour.
    /// @return False on failure (logged).
    bool (*hook_install)(uint32_t rva, void* detour, void** original);

    /// Call to replace a function a system DLL exports, such as (L"ws2_32.dll", "connect"), with your own detour:
    /// for functions the game imports, which have no RVA in its image. The DLL is loaded first if the game has not
    /// loaded it yet, so the hook is in place before the game's first call. The detour must use the same calling
    /// convention and signature as the target. Added after WSMod 0.2.0: check WSMOD_API_HAS(api, hook_install_api).
    ///
    /// @param module    Name of the DLL.
    /// @param function  Name of the exported function.
    /// @param detour    The replacement function.
    /// @param original  Receives a pointer that calls the unmodified function (the "trampoline").
    /// @return False on failure (logged).
    bool (*hook_install_api)(const wchar_t* module, const char* function, void* detour, void** original);
} WSModApi;

/// The type of WSModInit.
typedef bool (*WSModInitFn)(const WSModApi* api);

/// Define this in your mod DLL (marked WSMOD_EXPORT): the loader calls it once at startup, on the main thread,
/// just before the game's own entry point runs. Keep `api` if you need it later. Return false to report
/// failure; the game still starts.
///
/// Declared here so the compiler checks your definition against this exact signature.
///
/// @param api  The loader's API. It stays valid for the life of the process, so a mod may keep it.
/// @return False to report failure (it is logged; the game still starts).
WSMOD_EXPORT bool WSModInit(const WSModApi* api);

#ifdef __cplusplus
} // extern "C"
#endif

#endif
