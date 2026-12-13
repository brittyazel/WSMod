# Architecture

## Startup sequence

```
WildStar64.exe starts
  Windows loads its imports, including our version.dll        (src/proxy)
    DllMain: open log, load the real system version.dll, hook the exe's entry point
  ... all other DLLs finish initialising ...
  the game's entry point runs -> our entry_detour             (src/features/startup.c)
    1. wsmod/server.ini            (custom_server.c -> server_config.c, cmdline_rewrite.c, cmdline_override.c;
                                    creates the file with the Bezgelor defaults if missing)
    2. apply wsmod/patches.ini     (manifest.c -> patch.c -> memory.c)
    3. load wsmod/mods/*.dll       (mod_loader.c), calling each WSModInit(api)
    4. jump to the original entry point
```

Why the entry point: `DllMain` runs under the Windows loader lock, before other DLLs are initialised,
so loading mods or reading files there is unsafe. By the time the entry point runs, none of that applies.

## Modules (one job each)

Three layers:

- `src/utils/`: small generic helpers. They depend on nothing else in the project (no Windows headers, no
  platform, no features), so any layer may use them, and the unit tests build them natively.
- `src/platform/`: the raw base. Every call into Windows, the game image, memory or hooks lives here and is
  exposed as a small checked API. It never includes a feature.
- `src/features/`: what the loader actually does, built only on utils and the platform API. No feature includes
  `<windows.h>`. Modules marked "host-tested" below also never call into the platform layer, so the unit
  tests build them natively too.

**Utils** (`src/utils/`)

| Module | Job |
|---|---|
| `byte_pattern` | parse `48 89 ?? 5C` patterns and match them against bytes |
| `text` | trim / comment stripping / case-insensitive compare |

**Platform** (`src/platform/`)

| Module | Job |
|---|---|
| `game_image` | image base, entry RVA, RVA to pointer (bounds-checked), exe folder/name |
| `memory` | write to code pages (protect, copy, restore, flush) |
| `hook` | detours by RVA, a thin wrapper over MinHook |
| `files` | install-folder paths; read, list, test for and create (never overwrite) text files |
| `dll` | load a DLL and look up its exports |
| `process` | the real command line, and hooking `GetCommandLineW` so only the game sees a different one |
| `encoding` | UTF-8 to UTF-16 conversion |
| `log` | append-only `wsmod.log` |

**Features** (`src/features/`)

| Module | Job | Host-tested |
|---|---|---|
| `manifest` | parse `patches.ini` into patch records | yes |
| `server_config` | the Custom Server setting: defaults (Bezgelor), parse `server.ini`, build the client arguments, text of the created file | yes |
| `cmdline_rewrite` | decide the command line the game should see | yes |
| `patch` | check `expect`, then write; refuse on mismatch | no |
| `cmdline_override` | build the rewritten command line and have the game shown it; no override if the line is already right | no |
| `custom_server` | create/read `server.ini` and apply it at startup | no |
| `mod_loader` | find and load mod DLLs, build the `WSModApi` table | no |
| `startup` | startup order; acts only inside `WSMOD_TARGET_EXE` | no |

## Rules the code follows

- Addresses are RVAs; never absolute.
- A patch is applied only if the current bytes equal `expect` (wildcards allowed). Otherwise it is
  skipped and the actual bytes are logged. Wrong build means no change.
- A manifest with any error is rejected whole; a half-applied patch set is worse than none.
- Every failure is logged and leaves the game running unmodified.
- The `WSModApi` table has static lifetime: mods keep the pointer.
- MinHook is only named in `hook.c`.

## Testing

- `tests/test_core.c`: host tests of `byte_pattern`, `text`, `manifest`, `server_config` and `cmdline_rewrite`, including malformed input and argument-injection attempts.
- `tests/run_wine_test.sh`: builds `probe.exe` and checks, from the program's output and the log, that
  the proxy loads, the entry hook fires, a patch applies, a wrong-bytes patch is refused, and a mod's
  hook runs and passes the call through; and the Custom Server setting: `server.ini` is created with the Bezgelor
  defaults on first start, an edited file is used and kept, `enabled = no` and a broken file stop only the
  supplying, and normal command-line arguments (`/auth host ...`) work with or without the file.

## Not done yet

Graphics hooks (the game loads d3d9/d3d11/dxgi by full system path, so they cannot be proxied from
the game folder; hook the stored function pointers instead), hook-by-manifest, a `wsmod.ini` for
settings, and any real game fix.
