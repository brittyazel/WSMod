# mods/agent/meson.build - the agent: a WSMod mod that drives automated test runs (see mods/agent/README.md)
#
# Everything of the agent is in mods/agent: its sources (src/), its launcher (test_launcher.py), its tests (tests/)
# and its README. Included from the top-level meson.build with subdir('mods/agent'), after tests/, whose test DLL the
# agent's Wine tests use. WSMod itself has no testing code: test_launcher.py sets a run up and puts agent.dll in the
# wsmod/mods/ folder of the client view it makes, where WSMod loads it like any mod. It is built with WSMod but never
# part of a release (scripts/package_release.sh takes version.dll alone).
#
#   meson compile -C buildDir                  builds buildDir/version.dll and buildDir/mods/agent/agent.dll
#   meson test -C buildDir --suite agent       runs its tests
#
# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

fs = import('fs')

# The networks the agent lets the game connect to, with prefix lengths, separated by commas: loopback, where a server
# the launcher started on this machine is. They are part of the agent's build, not of the launcher's settings, so
# whoever writes those cannot widen them. To widen them for one machine (a build server's private podman network),
# write them into networks.local next to this file (git ignores it), one or more per line, # starting a comment:
#
#     127.0.0.0/8, ::1/128
#     10.88.0.0/16          # podman's network
#
# and reconfigure (meson setup --reconfigure buildDir); later edits to the file reconfigure by themselves.
agent_networks = '127.0.0.0/8,::1/128'
if fs.is_file('networks.local')
    local_networks = []
    foreach line : fs.read('networks.local').split('\n')
        text = line.split('#')[0].strip()
        if text != ''
            local_networks += text
        endif
    endforeach
    if local_networks.length() == 0
        error('mods/agent/networks.local names no network')
    endif
    agent_networks = ','.join(local_networks)
    message('agent: networks from networks.local: ' + agent_networks)
endif
# the list becomes a C string; the agent checks its form when it starts, so only what could break the string is
# refused here
if agent_networks.contains('"') or agent_networks.contains('\\')
    error('mods/agent/networks.local: quotes and backslashes are not part of a network')
endif

agent_mod = shared_library(
    'agent',
    files('src/agent.c', 'src/connection_guard.c', 'src/networks.c'),
    name_prefix : '',
    c_args : ['-DAGENT_NETWORKS="@0@"'.format(agent_networks)],
    link_args : ['-static-libgcc', '-lws2_32']
)

subdir('tests')
