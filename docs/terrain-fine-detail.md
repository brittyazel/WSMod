# How `terrain_fine_detail` works

`terrain_fine_detail` makes the ground sharper up close. It adds fine grain from the ground's own textures where these
are magnified, and changes nothing else: distant ground, the colours and where each texture shows stay as they are.

It is on by default. `wsmod\terrain_fine_detail_off` has the game's own shaders draw while the game runs.

## What the game does

The ground is drawn by one pixel shader, `LandPS`, in 1,537 variants. It blends up to four layers, each with a colour
texture (`t0` to `t3`) and a normal map (`t4` to `t7`), nearly all of 1024 by 1024 texels.

`WorldLayer.tbl` says over how many metres each is stretched, from 1 to 128. An estimate from 140 map tiles of each
continent, chosen at random:

| Metres a texture | up to 4 | 8 | 16 | 32 | 64 | 128 |
|---|---|---|---|---|---|---|
| Size of a texel | up to 4 mm | 8 mm | 16 mm | 3 cm | 6 cm | 12 cm |
| Share of the ground, Eastern | 5% | 27% | 42% | 14% | 9% | 4% |
| Share of the ground, Western | 7% | 32% | 36% | 5% | 10% | 11% |

At 1440 lines a pixel covers about 3 mm of ground 5 m from the camera, so most ground is blurred there. The textures
are already loaded whole and read with 16x anisotropic filtering: no setting of the game's makes them sharper.

## The grain

The same texture is read again 8.54 times finer, less a blurred read of the same place. What is left is only what is
finer than one of the layer's own texels, without the large shapes and the average colour. That is added to the colour,
and to the slopes in the normal map.

- **Where.** From how many pixels a texel spans: none at half a pixel or less, all of it from about four on.
- **A turn that keeps the edges.** The finer coordinates are the layer's times the matrix (8 -3; 3 8). The turn keeps
  the two grids from lining up. The numbers are whole because each piece of the terrain has an offset of its own in the
  textures, and neighbours differ by whole tiles: a matrix of whole numbers keeps those whole, so the grain meets at
  the edges. A turn of 37 degrees made seams.
- **Bumps are turned back** by the same 20.6 degrees, so that they lean the way the colours show them.
- **Never finer than the texture has.** Closer than that both reads would be the same and the grain would vanish.
- **Not to the height.** The normal map's `x` is the height the layers are blended by: with grain in it, other textures
  would show.

**The second grain** is the same once more, 73 times finer than the layer. It starts where the first is all there and
begins to be blurred itself: on the ground stretched over 64 or 128 m, such as many cliffs, and on any other when the
camera is very close.

## How it gets into the game's shader

When the game makes a pixel shader with `LandPS`'s inputs and outputs, `land_patch` writes a copy of its bytecode with
instructions added before and after each layer read, and a new checksum, which Windows checks. The copy is kept on the
game's shader, and each draw with that one is made with the copy, also those that `parallel_draws` records on other
threads. It is a patch and not a shader of our own because of the many variants.

- The added reads are inside a branch: where a texel is small enough, only a few calculations are added.
- They are made with the same gradient in both directions, so they need one lookup each and not up to sixteen.
- Many variants read the normal map first for its height alone, to move the ground by it. That read is left alone:
  the code is followed to see whether anything uses the rest of it (`utils/shader_code`).
- The seven variants without layers have nothing to patch. A variant that is not as expected is left as it is.

## What it costs

The first grain took about 0.5% of a frame's time on the graphics card (measured 2026-12-17, before the reads for the
height alone were left out).

The second was compared with the first alone beside a cliff that has much of it, over half a minute, switching every
nine seconds (2026-12-26): all of the ground took 0.46 ms a frame without it and 0.49 ms with it. Single five-second
averages were 0.43 to 0.56 ms with it, so take the difference as small and not as exact. By the view, all of the ground
with both grains took 0.4 to 1.0 ms that evening.

All with Wine and DXVK on a Radeon RX 7900 XT at 3440x1440. Making the patched shader takes about 0.05 ms, once
for each.

`debug_show_detail` in `diagnostics.ini` tints the ground green where the patched shader draws, red by how much of the
grain it gets and blue by how much of the second.

## What it does not do

- Rocks that stand on the ground, trees and buildings are drawn by other shaders and get no grain. For models see
  [tried-and-dropped.md](tried-and-dropped.md); how much buildings and caves would need it is not known.
- About ten layers in use have a normal map of another size than their colour, and seven a texture that is not square.
  Their grain is a little weaker or softer than it could be.
- The second grain has not been tested on Windows.

A grain only 4 times finer was tried: small copies of a texture's shapes, such as clover leaves, could be made out in
it. So was a start at a texel of a quarter of a pixel: it showed twice as far for about twice the cost. A smoother
(bicubic) read of the magnified ground, with light sharpening, made no visible difference.

## Files

| File | What it does |
|---|---|
| `terrain_fine_detail` | has each of the game's terrain shaders patched, draws with the copy, and the off switch |
| `land_patch` | recognises the shader and adds the grain to its bytecode |
| `options` | the debugging key |

`utils/dxbc` reads the shader's container and writes its checksum, `utils/shader_code` reads and writes instructions.

## Tests

`land_patch` and `utils/shader_code` have host tests, on small shaders of our own with the same inputs and reads.
`tests/wine/terrain_fine_detail` checks which draws get the copy, and the off switch. The game's variants are not in the
repository: after a change to the patch, patch all of them and have Direct3D make the results. How the grain looks has
no automated test.
