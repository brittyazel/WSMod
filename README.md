# modding

Client-side mod loader experiments for `WildStar64.exe`. Code and built DLLs live here.

## version_stub/
Test proxy for `VERSION.dll` (statically imported by the exe, so a copy in the game folder is loaded
before the entry point). Forwards all 16 exports to the real system DLL and logs load info to
`version_stub.log` next to the host exe.

- `src/` sources (`version_stub.c`, `version.def`, `probe.c` = stand-in program)
- `build.sh` builds with MinGW into `out/` (`version.dll`, `probe.exe`)
- Tested only against `probe.exe` under Wine, not yet against the game.

Notes: the exe has ASLR on (use `GetModuleHandle(NULL)` + `addr - 0x140000000`); d3d9/d3d11/dxgi are
loaded by full system path, so they cannot be proxied from the game folder.
