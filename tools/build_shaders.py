"""build_shaders.py - compile a feature's HLSL into a C header of bytecode arrays, with Microsoft fxc under Wine.
Usage: python3 tools/build_shaders.py
The loader carries compiled bytecode so the game never compiles a shader. Run this after changing a .hlsl file and
commit the header with it. fxc is the one in the WildStar toolchain (set FXC to use another); Wine must use the
native d3dcompiler_46 next to it, not its own (WINEDLLOVERRIDES below)."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import os
import subprocess
import sys
import tempfile

# the shader compiler, from the toolchain the game was built with
FXC = os.environ.get('FXC', '/mnt/storage/WildStar/toolchain/msvc2012u5/Windows Kits/8.0/bin/x64/fxc.exe')
# the repository, which the paths in SHADERS start from
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# every feature's shaders: (source, header, [(entry point, profile, C array name)])
SHADERS = [
    ('src/graphics/ssao/ssao.hlsl', 'src/graphics/ssao/ssao_shaders.h', [
        ('occlusion_ps', 'ps_4_0', 'ssao_occlusion_ps'),
        ('blur_across_ps', 'ps_4_0', 'ssao_blur_across_ps'),
        ('blur_down_ps', 'ps_4_0', 'ssao_blur_down_ps'),
        ('apply_ps', 'ps_4_0', 'ssao_apply_ps'),
        ('detail_ps', 'ps_4_0', 'ssao_detail_ps'),
        ('detail_blur_ps', 'ps_4_0', 'ssao_detail_blur_ps'),
        ('apply_detail_ps', 'ps_4_0', 'ssao_apply_detail_ps'),
        ('direct_ps', 'ps_4_0', 'ssao_direct_ps'),
        ('direct_detail_ps', 'ps_4_0', 'ssao_direct_detail_ps'),
    ]),
    ('src/graphics/shadows/shadows.hlsl', 'src/graphics/shadows/shadows_shaders.h', [
        ('refit_cs', 'cs_5_0', 'shadows_refit_cs'),
        ('probe_cs', 'cs_5_0', 'shadows_probe_cs'),
    ]),
    ('src/graphics/shadows/shadow_filter.hlsl', 'src/graphics/shadows/shadow_filter_shaders.h', [
        ('filter_ps', 'ps_5_0', 'shadows_filter_ps'),
        ('compose_ps', 'ps_5_0', 'shadows_compose_ps'),
    ]),
    ('src/performance/occlusion_cull/occlusion_cull.hlsl', 'src/performance/occlusion_cull/occlusion_cull_shaders.h', [
        ('reduce_cs', 'cs_5_0', 'occlusion_cull_reduce_cs'),
    ]),
    ('src/platform/d3d11/constants.hlsl', 'src/platform/d3d11/constants_shaders.h', [
        ('copy_cs', 'cs_5_0', 'constants_copy_cs'),
    ]),
    ('src/platform/d3d11/fullscreen.hlsl', 'src/platform/d3d11/fullscreen_shaders.h', [
        ('fullscreen_vs', 'vs_4_0', 'fullscreen_vs'),
    ]),
]


def windows_path(path):
    """Takes an absolute Unix `path` and returns it as fxc under Wine takes it: fxc reads an argument starting with /
    as an option, and Wine maps Z: to the Unix root."""
    return 'Z:' + path.replace('/', '\\')


def compile_one(source, entry, profile, folder):
    """Compiles the shader `entry` (an entry point name) of `source` (the .hlsl's path) for `profile` (such as
    'ps_4_0'), stripped of reflection and debug data, into a file in `folder`, and returns its bytecode as bytes.
    Exits with fxc's output if it fails."""
    out = os.path.join(folder, entry + '.dxbc')
    env = dict(os.environ, WINEDLLOVERRIDES='d3dcompiler_46=n', WINEDEBUG='-all')
    result = subprocess.run(['wine', FXC, '/nologo', '/O3', '/Qstrip_reflect', '/Qstrip_debug', '/T', profile,
                             '/E', entry, '/Fo', windows_path(out), windows_path(source)], env=env, capture_output=True,
                            text=True)
    if result.returncode != 0 or not os.path.exists(out):
        sys.exit(f'{source} {entry}: fxc failed\n{result.stdout}{result.stderr}')
    return open(out, 'rb').read()


def main():
    """Writes each header in SHADERS: a C array of bytecode for each of its shaders, laid out as the IDE formats it.
    Takes no arguments and returns nothing; exits if fxc fails."""
    for source, header, entries in SHADERS:
        lines = [f'// {os.path.basename(header)} - compiled from {os.path.basename(source)} by tools/build_shaders.py. '
                 'Do not edit; run the script.', '//', '// SPDX-License-Identifier: MIT',
                 '// Part of WSMod. See the LICENSE file in the repository root.', '',
                 f'#ifndef WSMOD_{os.path.basename(header)[:-2].upper()}_H',
                 f'#define WSMOD_{os.path.basename(header)[:-2].upper()}_H', '']
        with tempfile.TemporaryDirectory() as folder:
            for entry, profile, name in entries:
                code = compile_one(os.path.join(ROOT, source), entry, profile, folder)
                lines.append(f'// {entry}, {profile}, {len(code)} bytes')
                lines.append(f'static const unsigned char {name}[] = {{')
                for at in range(0, len(code), 16):
                    # laid out as the IDE formats it (8-space continuation, closing brace at 4)
                    lines.append(' ' * 8 + ', '.join(f'0x{b:02x}' for b in code[at:at + 16]) + ',')
                lines.append('    };')
                lines.append('')
        lines.append('#endif')
        open(os.path.join(ROOT, header), 'w').write('\n'.join(lines) + '\n')
        print(f'{header}: {len(entries)} shaders')


if __name__ == '__main__':
    main()
