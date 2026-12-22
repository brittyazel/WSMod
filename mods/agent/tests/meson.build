# mods/agent/tests/meson.build - the agent's tests: a host unit test, and two Wine tests
#
# Included from mods/agent/meson.build, which the top-level meson.build includes after tests/: the Wine tests use
# WSMod's test DLL (test_version, the normal build aimed at probe.exe) and the wine program tests/meson.build found.
#
#   meson test -C buildDir agent/networks     where a run may connect (host, with ASan and UBSan)
#   meson test -C buildDir agent_wine         the agent loaded by WSMod on a stand-in game (Wine)
#   meson test -C buildDir agent_launcher     test_launcher.py on a stand-in client and server (Wine)
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

agent_sanitize = ['-fsanitize=address,undefined']
test('agent/networks', executable(
         'test_agent_networks', files('test_networks.c', '../src/networks.c'),
         native : true,
         c_args : agent_sanitize,
         link_args : agent_sanitize
     ),
     suite : ['host', 'agent']
)

# the stand-in game: the tests copy it in as probe.exe, the name WSMod's test DLL acts in
agent_probe = executable(
    'agent_probe', 'probe.c',
    link_args : ['-lversion', '-lshell32', '-lws2_32'],
    build_by_default : false
)

if wine.found()
    # the agent's networks are what the build says: these tests expect loopback, so they fail on a machine whose
    # mods/agent/networks.local widens it
    test(
        'agent_wine', find_program('run_agent_test.sh'),
        args : [agent_probe, test_version, agent_mod, meson.current_build_dir() / 'agent_work'],
        depends : [agent_probe, test_version, agent_mod],
        suite : ['wine', 'agent'], is_parallel : false, timeout : 300
    )
    test(
        'agent_launcher', find_program('run_launcher_test.sh'),
        args : [agent_probe, test_version, agent_mod, files('../test_launcher.py'),
                meson.current_build_dir() / 'launcher_work'],
        depends : [agent_probe, test_version, agent_mod],
        suite : ['wine', 'agent'], is_parallel : false, timeout : 300
    )
endif
