# MinHook

- URL: https://github.com/TsudaKageyu/minhook
- Commit: 6c159f4e551edaff1bc00b4dd267fa53bfabca74 (master at 2026-12-12), `.git` removed
- License: BSD 2-Clause (LICENSE.txt); bundles Hacker Disassembler Engine (src/hde, BSD)
- Fetched: 2026-12-12
- Used for: x64 inline hooking (instruction-length decoding, rel32/RIP-relative relocation, trampolines)
  inside the client-side mod loader in `modding/` (wrapped by `modding/src/core/hook.c`).
- Checked before use: no network, process-creation or LoadLibrary calls in `src/` or `include/`.
