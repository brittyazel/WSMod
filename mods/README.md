# Mods

A mod is a DLL in `<game folder>\wsmod\mods\` exporting `WsModInit` (see `../include/wsmod_api.h`).
Each mod gets its own folder here with a source file and, if needed, a short README.

- `example_trace/` hooks one function and logs its calls; copy it to start a new mod.
- `example_cpp/` is the same idea in C++ (`WsModInit` must be `extern "C"`).
