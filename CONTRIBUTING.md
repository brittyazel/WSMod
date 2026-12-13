# Contributing

Thanks for helping. A few rules keep this codebase easy for humans to maintain.

## Code standards
- **Clean, modular, small.** One job per module, in three layers.
  `src/utils/` holds small generic helpers that depend on nothing else in the project. `src/platform/` is
  the raw, dangerous base: everything that touches Windows, the game image, memory or hooks.
  `src/features/` is what the loader actually does, built on utils and the platform API. Features never
  call Windows themselves, platform code never includes anything from `src/features/`, and utils includes
  nothing from the rest of the project. Anything in `src/utils/` must be generic, with no loader-specific
  knowledge. `scripts/check_layering.sh` (run by `meson test --suite host`) enforces the include rules.
- **Comment everything.** Every file starts with a header block saying what it is for, plus
  `SPDX-License-Identifier: MIT`. Every function has a description comment directly above it.
  Add inline comments where the *why* is not obvious.
- **C23 for the loader.** Mods may be C or C++ (see `examples/example_trace_cpp/`).
- **Warnings are errors.** The build uses `-Wall -Wextra -Werror`; keep it clean.
- **Addresses are RVAs**, never absolute (the image base can move).
- **Verify patches.** A byte patch must carry an `expect` pattern and be refused on mismatch.

## Build and test
```
meson setup buildDir --cross-file cross/mingw64.txt
meson compile -C buildDir
meson test -C buildDir            # host unit tests + Wine integration test
```
Add a unit test to `tests/test_core.c` for any new module in `src/utils/` or any feature module that does not call into `src/platform/`, and a check to
`tests/run_wine_test.sh` for any behaviour that needs a running process.

## Scope
This project contains no game code, assets or decompiled output. Please do not include any in
issues or pull requests. Reports about the game's own bugs should name the address (RVA) and build.

By contributing you agree that your contribution is licensed under the MIT licence.
