# Contributing

Thanks for helping. A few rules keep this codebase easy for humans to maintain.

## Code standards
- **Clean, modular, small.** One job per module under `src/core/`. Code with no Windows dependency
  (parsing, validation) stays separate from code that touches the process, so it can be unit-tested natively.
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
Add a unit test to `tests/test_core.c` for any new pure module, and a check to
`tests/run_wine_test.sh` for any behaviour that needs a running process.

## Scope
This project contains no game code, assets or decompiled output. Please do not include any in
issues or pull requests. Reports about the game's own bugs should name the address (RVA) and build.

By contributing you agree that your contribution is licensed under the MIT licence.
