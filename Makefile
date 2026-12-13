# Mod loader build. Needs the MinGW-w64 cross compiler (x86_64-w64-mingw32-gcc).
#
#   make              build out/version.dll (the game's VERSION.dll proxy + loader)
#   make test-host    unit tests of the pure modules, run natively
#   make test-wine    integration test: probe.exe + proxy + patch + hook under Wine
#   make mod-example TRACE_RVA=0x...   build the example mod into out/mods/
#   make clean

CC       := x86_64-w64-mingw32-gcc
MINHOOK  ?= third_party/minhook
CFLAGS   := -std=c11 -O2 -Wall -Wextra -Werror -I$(MINHOOK)/include
LDFLAGS  := -shared -static-libgcc -Wl,--kill-at

CORE   := cmdline commandline_hook files hexbytes hook image loader log manifest memory mod_loader patch server_config server_settings textutil
PROXY  := dllmain version_proxy
OBJS   := $(addprefix core/,$(CORE:=.o)) $(addprefix proxy/,$(PROXY:=.o))
MH_SRC := $(MINHOOK)/src/buffer.c $(MINHOOK)/src/hook.c $(MINHOOK)/src/trampoline.c $(MINHOOK)/src/hde/hde64.c
MH_OBJ := $(patsubst $(MINHOOK)/src/%.c,build/minhook/%.o,$(MH_SRC))

all: out/version.dll

# Two variants of the proxy: the game's, and one that targets probe.exe for tests.
out/version.dll: $(addprefix build/game/,$(OBJS)) $(MH_OBJ) src/proxy/version.def
	@mkdir -p $(@D)
	$(CC) $(LDFLAGS) -o $@ $^

build/test/version.dll: $(addprefix build/test/,$(OBJS)) $(MH_OBJ) src/proxy/version.def
	@mkdir -p $(@D)
	$(CC) $(LDFLAGS) -o $@ $^

build/game/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

build/test/%.o: src/%.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -DWSMOD_TARGET_EXE='"probe.exe"' -c $< -o $@

# Third-party code: built with its own (looser) warning level.
build/minhook/%.o: $(MINHOOK)/src/%.c
	@mkdir -p $(@D)
	$(CC) -std=c11 -O2 -I$(MINHOOK)/include -c $< -o $@

TRACE_RVA ?= 0
mod-example: out/mods/example_trace.dll
out/mods/example_trace.dll: mods/example_trace/example_trace.c include/wsmod_api.h
	@mkdir -p $(@D)
	$(CC) -std=c11 -O2 -Wall -Wextra -Werror -shared -static-libgcc -DTRACE_RVA=$(TRACE_RVA) -o $@ $<

test-host: build/test_core
	./build/test_core
build/test_core: tests/test_core.c src/core/hexbytes.c src/core/manifest.c src/core/server_config.c src/core/cmdline.c src/core/textutil.c
	@mkdir -p $(@D)
	gcc -std=c11 -Wall -Wextra -Werror -O1 -fsanitize=address,undefined -o $@ $^

test-wine: build/test/version.dll
	./tests/run_wine_test.sh

clean:
	rm -rf build

.PHONY: all clean test-host test-wine mod-example
