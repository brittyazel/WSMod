/*
 * wsmod_api.h - the interface between the mod loader and mod DLLs.
 *
 * A mod is a DLL placed in  <game folder>\wsmod\mods\  that exports
 *
 *     WSMOD_EXPORT bool WsModInit(const WsModApi *api);
 *
 * The loader calls it once, on the main thread, after all of the game's DLLs
 * are loaded and just before the game's own entry point runs. Return false to
 * report failure (it is logged; the game still starts). The `api` pointer stays
 * valid for the life of the process, so a mod may keep it.
 *
 * C++ mods work too (the header is extern "C"-safe), but WsModInit must be declared extern "C".
 * The only things crossing the boundary are plain C types, so the compiler's C++ ABI never matters.
 *
 * Addresses are RVAs: an offset from the image base. A decompiler address
 * (0x14034a3a0) minus WSMOD_PREFERRED_BASE (0x140000000) is the RVA.
 * Never hard-code absolute addresses: the image may be relocated.
 *
 * SPDX-License-Identifier: MIT
 * Part of WildStar-Mod-Loader. See the LICENSE file in the repository root.
 */

#ifndef WSMOD_API_H
#define WSMOD_API_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WSMOD_API_VERSION     1u
#define WSMOD_PREFERRED_BASE  0x140000000ull

#ifdef _WIN32
#define WSMOD_EXPORT __declspec(dllexport)
#else
#define WSMOD_EXPORT
#endif

typedef struct WsModApi {
    uint32_t  version;      /* WSMOD_API_VERSION the loader was built with */
    uint32_t  struct_size;  /* sizeof(WsModApi) of the loader; check before using newer fields */
    uintptr_t image_base;   /* where WildStar64.exe is loaded now */

    /* Appends one printf-formatted line to wsmod.log. */
    void (*log)(const char *format, ...);

    /* Pointer to `rva` inside the game image, or NULL if [rva, rva+length) is outside it. */
    void *(*rva_to_ptr)(uint32_t rva, size_t length);

    /*
     * Detours the function at `rva` to `detour`. `*original` receives a pointer that
     * calls the unmodified function (the "trampoline"); call it from the detour to
     * continue with the game's own behaviour. The detour must use the same calling
     * convention and signature as the target. Returns false on failure (logged).
     */
    bool (*hook_install)(uint32_t rva, void *detour, void **original);
} WsModApi;

typedef bool (*WsModInitFn)(const WsModApi *api);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif
