# Contributing

Thanks for helping. A few rules keep this codebase easy for humans to maintain.

## Code standards
- **Clean, modular, small.** One job per module, in four layers, with tools kept apart from what is done with
  them. `src/utils/` holds small generic helpers that depend on nothing else in the project. `src/platform/` is
  the dangerous base: everything that touches Windows, the game's code, or Direct3D 11, including the shared hooks
  features register with instead of hooking the same function each. `src/core/` is WSMod's own rules, built on
  those without touching Windows: the feature contract and settings files, the command-line chain, the mod loader.
  `src/features/<name>/`, `src/fixes/<name>/`, `src/gameplay/<name>/`, `src/performance/<name>/`, and
  `src/graphics/<name>/` are one feature (a fix or an enhancement) per folder, built on the layers below.
  `src/startup.c` orders them all at startup. A feature is never implemented inside the core or platform, the core never names a feature, and features never include each other. Core code never calls Windows
  itself; a feature may include Windows headers to write the detour for a system API. Anything in `src/utils/`
  must be generic, with no loader-specific knowledge. `scripts/check_layering.sh` (run by
  `meson test --suite host`) enforces the include rules. To add a feature, see "Adding a feature" in
  `docs/ARCHITECTURE.md`.
- **Public and private, the C way.** A module's header is its public interface; everything else is private.
  - *Public* functions are declared in the module's `.h` and named `wsmod_<item>_<action>`
    (`wsmod_files_read_text`, `wsmod_hook_install`). The `<item>` is the module, so a name tells you where
    to look. Shared constants and types go in the header too.
  - *Private* functions are `static` in the `.c`, with short unprefixed names (`parse_key`, `load_one`).
    Private state is a file-scope `static` variable (`g_` prefix), and private constants stay in the `.c`.
  - Types that carry plain data (`WSModBytePattern`, `WSModIniSection`) have public fields. A handle whose
    contents callers must not touch is opaque: declare `typedef struct WSModDll WSModDll;` in the header and
    define the struct only in the `.c`.
  - The build enforces this: `-Wmissing-prototypes` fails on a non-`static` function that no header
    declares. The only deliberate exceptions are the VERSION.dll exports (`src/proxy/version_exports.h`),
    `DllMain` (`src/proxy/dllmain.h`), and a mod's `WSModInit` (declared in `include/wsmod_api.h`).
- **Naming and casing.** Files and functions are `snake_case` with the `wsmod_` prefix. Types and the mod
  entry point use `WSMod` (`WSModApi`, `WSModInit`). Macros and constants are `WSMOD_UPPER_CASE`.
  Choose names a stranger would understand: say what the thing is, not how it works. A name of one letter is only for
  a loop's counter (`i`, `j`, `k`) and for coordinates (`x`, `y`, `z`, `w`).
- **Simple and clear before short.** A few more lines are better than a line one has to puzzle over:
  - Every `if`, `else`, `for`, and `while` has its braces, and a line holds one statement.
  - `if` and `else` in place of a `? :` inside another. A single short one (`enabled ? "on" : "off"`) is fine.
  - A condition of many parts gets names for them (`const bool lights_the_sun = ...`), unless it only goes through a
    list of like checks. What must not be worked out before another check has passed stays behind it.
  - Count in a statement of its own: not inside an index, and not by adding a comparison to a number.
  - `strcmp(a, b) == 0` for "is equal", not `!strcmp(a, b)`.
  - A loop counts one thing; what follows from the counter is worked out inside.
  - A long function is split into steps with names.
  - A check that looks odd for a reason, such as `!(x < limit)`, which is also true for what is not a number, says so in
    a comment.
- **American English, and the Oxford comma.** Everything we write is in American spelling (`color`, `center`, `meter`,
  `gray`, `behavior`, `canceled`, `initialize`, `toward`), and a list of three or more has a comma before its "and" or
  "or" (`the sun, the moon, and lamps`). That goes for names in the code, comments, log messages, settings, docs, issue
  templates, and commit messages. What others wrote stays as it is: the game's own names and texts, `libs/`, license
  texts, and quotations.
- **Comment everything.** Every file starts with a header block saying what it is for, plus
  `SPDX-License-Identifier: MIT`. Every function has a description comment directly above it.
  Add inline comments where the *why* is not obvious.
  Functions are documented with Doxygen `///` comments, so IDEs such as CLion show them on hover.
  **Every function has one or the other of these, with no exceptions** (static helpers, hook detours,
  callbacks, test functions, `main`, examples, HLSL functions):
  - **A full block**: a description, then a `///` blank line, `@param` for every parameter, and `@return`
    when it returns a value. A function that takes nothing and returns nothing needs only the description.
  - **A streamlined comment**: only for a function whose full block is already on its declaration in a
    header. Its definition gets a short description of what it does, with no `@param` or `@return`.
  Where each goes:
  - A public function's full block is on its declaration in the header, and the description says
    **how to use it**: when to call it, what to pass, what to check afterward. Write it for the caller.
  - Its definition in the `.c` has the streamlined comment saying **what it does**, directly above the
    function. Write it for whoever maintains the code.
  - Any other function (a `static` one, a detour declared through its type, a test, `main`, a shader
    function) gets the full block above its definition, describing what it does.
  - Python functions get a docstring saying what they do, their arguments, and what they return; shell
    functions a `#` comment above them saying what they do and their arguments.
  - Notes about *how* the code works go inside the body as plain `//` comments, so the doc block stays
    attached to the function.
  Keep a single description per place: do not repeat the header text in the `.c`.
- **C23 for the loader.** Mods may be C or C++ (see `examples/example_trace_cpp/`).
- **Warnings are errors.** The build uses `-Wall -Wextra -Werror`; keep it clean.
- **Addresses are RVAs**, never absolute (the image base can move).
- **Check game code before changing it.** A hook or a code write checks the bytes it expects at the address first
  and changes nothing on a mismatch.

## Build and test
```
meson setup buildDir --cross-file cross/mingw64.txt
meson compile -C buildDir
meson test -C buildDir            # host unit tests + Wine integration test
meson test -C buildDir --suite host        # only the unit tests, with ASan/UBSan
meson test -C buildDir ssao/rounds         # one module's tests
meson test -C buildDir --suite wine        # only the integration test: proxy, entry hook, mod hook and settings
```
Needs [Meson](https://mesonbuild.com) and Ninja, `x86_64-w64-mingw32-gcc` (MinGW-w64), a native `gcc`, and (for the
integration test) Wine. `x86_64-w64-mingw32-g++` is optional: without it the C++ example mod is skipped.

The shaders are compiled ahead into headers that are checked in, so building needs no shader compiler;
`tools/build_shaders.py` remakes them after a change to a `.hlsl` file. That needs Wine and Microsoft's own 64-bit
`d3dcompiler_47.dll` (from `System32` of any Windows since 8.1; Wine's will not do) in `dependencies/`, which git
ignores, or at the path in `D3DCOMPILER`.

The Wine test uses a throwaway Wine prefix (`WSMOD_WINEPREFIX`, default `~/.cache/wsmod-wine-prefix`) and a small
stand-in program, **not the game**. The example mod hooks the function whose RVA is in the environment variable
`WSMOD_TRACE_RVA`.

Add a unit test for any new module in `src/utils/` or any core or feature module that does not call into `src/platform/`, and a check to
`tests/wine/run_wine_test.sh` for any behavior that needs a running process. `tests/` mirrors `src/`: the tests of
`src/<path>/<module>.c` go in `tests/<path>/test_<module>.c` (a feature's are under `tests/features/<name>/`), and
each needs an entry in `host_tests` in `tests/meson.build`, which lists the modules it links. Write them with `CHECK` from
`tests/support/check.h`; a feature's `test_options.c` starts with `check_options` from `tests/support/options_check.h`.
What a module calls and a test does not want for real, the test stands in for. Four of these are there for all, in
`tests/support/stand_in_*`: the log, an off switch, reading memory, and a list of hooks. A host test gets them by not
having its own; a Wine test names the file in its entry.

## Scope
This project contains no game code, assets, or decompiled output. Please do not include any in
issues or pull requests. Reports about the game's own bugs should name the address (RVA) and build.

By contributing you agree that your contribution is licensed under the MIT license.
