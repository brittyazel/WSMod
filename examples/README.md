# Examples

This folder holds example mods only; real mods do not live in this repo. A mod is a DLL in `<game folder>\wsmod\mods\` exporting `WsModInit` (see `../include/wsmod_api.h`).
Each example has its own folder here with a source file and, if needed, a short README.

- `example_trace_c/` hooks one function and logs its calls; copy it to start a new mod.
- `example_trace_cpp/` is the same mod written in C++ (`WsModInit` must be `extern "C"`). Both read `WSMOD_TRACE_RVA`, so load only one at a time.
