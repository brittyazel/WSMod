"""build_shaders.py - compile a feature's HLSL into a C header of bytecode arrays, with Microsoft fxc under Wine.
Usage: FXC=/path/to/fxc.exe python3 tools/build_shaders.py
The loader carries compiled bytecode so the game never compiles a shader. Run this after changing a .hlsl file and
commit the header with it. FXC is the path of Windows Kit 8.0's fxc.exe (the game's own compiler); Wine must use the
native d3dcompiler_46 next to it, not its own (WINEDLLOVERRIDES below)."""

# SPDX-License-Identifier: MIT
# Part of WSMod. See the LICENSE file in the repository root.

import os
import subprocess
import sys
import tempfile

# the shader compiler: Windows Kit 8.0's fxc.exe, as the game was built with
FXC = os.environ.get('FXC')
# the repository, which the paths in SHADERS start from
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# every feature's shaders: (source, header, [(entry point, profile, C array name)])
SHADERS = [
    ('src/graphics/distance_render/distance_render.hlsl', 'src/graphics/distance_render/distance_render_shaders.h', [
        ('land_vs', 'vs_4_0', 'distance_render_land_vs'),
        ('land_ps', 'ps_4_0', 'distance_render_land_ps'),
        ('nearer_ps', 'ps_4_0', 'distance_render_nearer_ps'),
        ('show_ps', 'ps_4_0', 'distance_render_show_ps'),
        ('blend_ps', 'ps_4_0', 'distance_render_blend_ps'),
        ('shape_ps', 'ps_4_0', 'distance_render_shape_ps'),
    ]),
    ('src/graphics/lighting/lighting.hlsl', 'src/graphics/lighting/lighting_shaders.h', [
        ('world_ps', 'ps_4_0', 'lighting_world_ps'),
        ('world_graded_ps', 'ps_4_0', 'lighting_world_graded_ps'),
        ('world_show_ps', 'ps_4_0', 'lighting_world_show_ps'),
        ('world_graded_show_ps', 'ps_4_0', 'lighting_world_graded_show_ps'),
        ('bloom_ps', 'ps_4_0', 'lighting_bloom_ps'),
        ('sky_ps', 'ps_4_0', 'lighting_sky_ps'),
        ('sky_haze_ps', 'ps_4_0', 'lighting_sky_haze_ps'),
        ('clip_cs', 'cs_5_0', 'lighting_clip_cs'),
    ]),
    ('src/graphics/ssao/assao.hlsl', 'src/graphics/ssao/assao_shaders.h', [
        ('split_ps', 'ps_5_0', 'assao_split_ps'),
        ('smaller_ps', 'ps_5_0', 'assao_smaller_ps'),
        ('look_ps', 'ps_5_0', 'assao_look_ps'),
        ('blur_ps', 'ps_5_0', 'assao_blur_ps'),
        ('apply_ps', 'ps_5_0', 'assao_apply_ps'),
    ]),
    ('src/graphics/ssao/ssao.hlsl', 'src/graphics/ssao/ssao_shaders.h', [
        ('apply_ps', 'ps_5_0', 'ssao_apply_ps'),
        ('direct_ps', 'ps_5_0', 'ssao_direct_ps'),
    ]),
    ('src/graphics/shadows/shadow_lighting.hlsl', 'src/graphics/shadows/shadow_lighting_shaders.h', [
        ('unshadowed_cs', 'cs_5_0', 'shadows_unshadowed_cs'),
    ]),
    ('src/graphics/shadows/shadow_filter.hlsl', 'src/graphics/shadows/shadow_filter_shaders.h', [
        ('filter_ps', 'ps_5_0', 'shadows_filter_ps'),
        ('compose_ps', 'ps_5_0', 'shadows_compose_ps'),
        ('blocks_ps', 'ps_5_0', 'shadows_blocks_ps'),
        ('settle_ps', 'ps_5_0', 'shadows_settle_ps'),
        ('nearest_ps', 'ps_5_0', 'shadows_nearest_ps'),
        ('spread_ps', 'ps_5_0', 'shadows_spread_ps'),
    ]),
    ('src/graphics/sunbeams/sunbeams.hlsl', 'src/graphics/sunbeams/sunbeams_shaders.h', [
        ('march_ps', 'ps_5_0', 'sunbeams_march_ps'),
        ('blur_ps', 'ps_5_0', 'sunbeams_blur_ps'),
        ('along_ps', 'ps_5_0', 'sunbeams_along_ps'),
        ('shrink_ps', 'ps_5_0', 'sunbeams_shrink_ps'),
        ('across_ps', 'ps_5_0', 'sunbeams_across_ps'),
        ('down_ps', 'ps_5_0', 'sunbeams_down_ps'),
        ('color_ps', 'ps_5_0', 'sunbeams_color_ps'),
        ('add_ps', 'ps_5_0', 'sunbeams_add_ps'),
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
    Takes no arguments and returns nothing; exits with the usage text if FXC is not set, or if fxc fails."""
    if not FXC:
        sys.exit(__doc__)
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
