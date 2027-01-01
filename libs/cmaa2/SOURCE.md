# CMAA2

- URL: https://github.com/GameTechDev/CMAA2
- Commit: 071c6b0857559f4e36f614362e6d2aab1b61938a (master, 2023-01-03), only the files below kept
- License: Apache 2.0 (LICENSE.txt; the repository's license.txt)
- Fetched: 2026-12-25
- Files: `CMAA2.hlsl` (version 2.3, by Filip Strugar), `LICENSE.txt`. Its sample program was left out.
- Changed: two places in `CMAA2.hlsl`, marked `WSMod:`. What colors are compared as can be set from outside
  (`CMAA2_EDGE_DETECTION_CURVE`), as the fixed step an edge has to have passed over those of a night. And the edges are
  read with `[ ]`, not `.Load( )`, which Windows Kit 8.0's
  fxc does not have for a writable texture; both mean the same.
- Used for: the `cmaa2` feature (`src/graphics/cmaa2/cmaa2.hlsl` includes it), compiled to D3D11 bytecode by
  `tools/build_shaders.py`.
- Checked before use: shader source only, no host code.
