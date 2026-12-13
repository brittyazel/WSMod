# Architecture

## Startup sequence

```
WildStar64.exe starts
  Windows loads its imports, including our version.dll        (src/proxy)
    DllMain: open log, load the real system version.dll, hook the exe's entry point
  ... all other DLLs finish initialising ...
  the game's entry point runs -> our entry_detour             (src/features/loader.c)
    1. wsmod/server.ini            (server_settings.c -> server_config.c, cmdline_rewrite.c, cmdline_hook.c;
                                    creates the file with the Bezgelor defaults if missing)
    2. apply wsmod/patches.ini     (manifest.c -> patch.c -> memory.c)
    3. load wsmod/mods/*.dll       (mod_loader.c), calling each WsModInit(api)
    4. jump to the original entry point
```

Why the entry point: `DllMain` runs under the Windows loader lock, before other DLLs are initialised,
so loading mods or reading files there is unsafe. By the time the entry point runs, none of that applies.

## Modules (one job each)

Two layers. `src/platform/` (`game_image`, `memory`, `hook`, `files`, `log`) is the raw base that touches
Windows and the game process. `src/features/` (everything else) is built only on that API. Modules marked
"no" below also never call into the platform layer, so the host unit tests build them natively.

| Module | Job | Windows-only |
|---|---|---|
| `hexbytes` | parse `48 89 ?? 5C` patterns | no (host-tested) |
| `manifest` | parse `patches.ini` into patch records | no (host-tested) |
| `game_image` | image base, entry RVA, RVA to pointer (bounds-checked), exe folder/name | yes |
| `memory` | write to code pages (protect, copy, restore, flush) | yes |
| `patch` | check `expect`, then write; refuse on mismatch | yes |
| `server_config` | the Custom Server setting: defaults (Bezgelor), parse `server.ini`, build the client arguments, text of the created file | no (host-tested) |
| `cmdline_rewrite` | decide the command line the game should see | no (host-tested) |
| `textutil` | trim / comment stripping shared by the parsers | no |
| `files` | read, test for and create (never overwrite) text files in the install folder | yes |
| `cmdline_hook` | hook `GetCommandLineW` (answers only calls from the game image); no hook if the line is already right | yes |
| `server_settings` | create/read `server.ini` and apply it at startup | yes |
| `hook` | detours by RVA, a thin wrapper over MinHook | yes |
| `mod_loader` | find and load mod DLLs, build the `WsModApi` table | yes |
| `loader` | startup order; acts only inside `WSMOD_TARGET_EXE` | yes |
| `log` | append-only `wsmod.log` | yes |

## Rules the code follows

- Addresses are RVAs; never absolute.
- A patch is applied only if the current bytes equal `expect` (wildcards allowed). Otherwise it is
  skipped and the actual bytes are logged. Wrong build means no change.
- A manifest with any error is rejected whole; a half-applied patch set is worse than none.
- Every failure is logged and leaves the game running unmodified.
- The `WsModApi` table has static lifetime: mods keep the pointer.
- MinHook is only named in `hook.c`.

## Testing

- `tests/test_core.c`: host tests of `hexbytes`, `manifest`, `server_config` and `cmdline_rewrite`, including malformed input and argument-injection attempts.
- `tests/run_wine_test.sh`: builds `probe.exe` and checks, from the program's output and the log, that
  the proxy loads, the entry hook fires, a patch applies, a wrong-bytes patch is refused, and a mod's
  hook runs and passes the call through; and the Custom Server setting: `server.ini` is created with the Bezgelor
  defaults on first start, an edited file is used and kept, `enabled = no` and a broken file stop only the
  supplying, and normal command-line arguments (`/auth host ...`) work with or without the file.

## Not done yet

Graphics hooks (the game loads d3d9/d3d11/dxgi by full system path, so they cannot be proxied from
the game folder; hook the stored function pointers instead), hook-by-manifest, a `wsmod.ini` for
settings, and any real game fix.
