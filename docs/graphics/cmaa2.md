# How `cmaa2` works

`cmaa2` smooths jagged edges with Intel's CMAA2 in place of the game's FXAA, and mixes in a part of the last frame, so
that less flickers as the camera moves.

It is on by default. `wsmod\cmaa2_off` brings FXAA back while the game runs. FXAA has to be on in the game's settings:
its draw is the one that is taken. Other ways of smoothing that were tried are in
[tried-and-dropped.md](../research/tried-and-dropped.md).

## What the game does

FXAA is the last step on a frame of the world, before the interface is drawn. It looks for contrast in brightness in the
finished picture and blurs across it. At its higher levels it also mixes in the pixels around what stands out, which
calms small things but softens textures. It does not see an edge between two colors that are equally bright.

The game also smooths small pictures with it, those of characters in windows. With its setting "Low" it draws the world
at 75% of the screen's size, smooths that, and enlarges it at the end.

## Taking its place

The game has 24 FXAA shaders. The 18 that smooth a picture are told by their checksums (`fxaa_shaders`) and noted as the
game makes them. A draw with one of them is taken if it draws a whole picture and that is the screen's: of its shape,
and from about half of its size on (`picture_size`). The small pictures stay the game's.

Right before that draw:

1. The picture is copied into a texture that CMAA2 can write.
2. CMAA2 smooths the copy.
3. A part of the last frame is mixed in.

The game's draw is then made with a shader that shows the result. So it is never both, and all the game has bound is put
back. If something cannot be made, the game's FXAA stays, and the log says so.

## CMAA2

It works in compute shaders, unchanged from Intel's file but for one line (`libs/cmaa2/SOURCE.md`):

1. find the pixels at edges, of color as well as of brightness;
2. look along each edge for the shape it belongs to, and work out the pixels that change;
3. write only those.

Before the second and the third a small shader writes how many groups they need. CMAA2 runs at the finest of its four
presets, and mixes light, not the stored numbers. An edge is a fixed step to it, a twentieth of white, and the edges of a
night differ by less: they were left as jagged as without smoothing. So dark colors are drawn apart before they are
compared (`edge_curve`). The edges are kept in 8 bits where shaders can read a texture of that
format they also write, else in 32.

## The last frame

CMAA2 changes only what lies along an edge. Grass, twigs, and all that is far away flickered 18 to 36% more with it than
with FXAA. What is smaller than a pixel comes and goes as the camera moves, and no single frame can tell, so
`last_frame` mixes in a part of the last one.

**Where each pixel was** follows from how the camera moved and how far away the pixel is (`view_motion`). The view and
the world's depth are noted once the world is lit and its haze laid (`game/render_stage`), as both are set then.

**The player's character goes along with the camera**, so by that rule it would be looked for in the wrong place. The
same place on the screen is compared too, and the one that is more alike is taken.

**Between the steps, and past white.** With `lighting` the game's picture is 16-bit float, and CMAA2's copy of it has 256
steps a color. What lies between them is added to the result before the last frame is mixed in, so a pixel without an edge
stays as the game drew it.

In HDR the picture also goes past white, which the copy cannot. So it is folded into 0 to 1 for it, about as the player's
monitor shows it (`fold`, from HDR's peak and paper white), and unfolded in the draw. Without HDR the picture ends at
white, and folding leaves it as it is: both go through the same shaders. Two lessons are in it. Added to the result as it
was, the part past white left the sun's edge as jagged as without any smoothing. And folded, two steps are far apart once
they are unfolded, the farther the brighter, so that the sun had patches that moved over it: what is so bright that the
monitor shows no difference any more is one brightness now (thin clouds before the sun do not show as patches then either),
and the last frame is kept in 16 bits a color in HDR, which takes about 40 MB more at 3440x1440.

**No ghosts.** What is taken from the last frame is held to the colors of the 3 by 3 pixels around, so that what is not
there any more is not kept.

**Far away** whole things are smaller than a pixel: gone in one frame and there in the next. Held so tightly they were
forgotten at once. So from 60 to 150 m on more is kept and held a little less tightly, and only the camera is followed.
Each frame notes in its alpha where something near was: there the tighter rule stays, or the player's character left
ghosts in front of the distance.

| | Near, up to 60 m | Far, from 150 m on |
|---|---|---|
| Of the last frame | 50% | 65% |
| May be off the colors around by | nothing | 8% of white |
| Compared with the same place on the screen | yes | no |

More than half near by is hardly calmer, and blurs.

The last frame is not used after one that was not mixed, as in a loading screen, nor when the camera leapt more than
25 m. Without the depth each frame stays by itself, and what stands out is softened by FXAA's own rule instead.

**Bright lines one pixel thin** are softened by that rule in every frame. An edge of metal in the light is there in one
pixel and gone in the next, a row of dashes. They are in the game's own picture, so this makes them fainter and does not
close them.

## Fewer bands

Without HDR the game's draw writes into 8 bits a color, and a slow change of color, as in a sky, showed an edge at each
step. As the picture is finer than that up to there (with `lighting`), the draw adds less than a step of noise, another
amount in each pixel (`d3d11/grain.hlsl`): a pixel between two steps falls on the one or the other, and from afar the change
is smooth. In a captured sky the widest steps went from 57 pixels to 12. It takes no pass of its own. In HDR `lighting`
does the same as it makes the finished frame.

## What it does

Measured on screenshots moved by parts of a pixel, against the same with 16 times the pixels:

- Near things flicker 19 to 30% less than with FXAA, and far ones 41 to 45% less.
- Far things are a little softer than with FXAA.

On a drawn picture that stands still, CMAA2's error was 2.2 of 255 and FXAA's 4.2.

How far edges are from an ideal picture (64 samples a pixel), in percent of white, in a scene drawn darker and darker:

| Brightness | No smoothing | Without HDR, before and now | In HDR, before and now |
|---|---|---|---|
| all | 17.4 | 3.1, 3.1 | 3.2, 3.1 |
| 12% | 2.1 | 1.7, 0.7 | 2.0, 1.0 |
| 7% | 1.2 | 1.2, 0.6 | 1.3, 0.7 |

What moves by itself can leave a short, faint trail: only the camera's movement is known, not that of people or swaying
plants.

## What it costs

| 3440x1440, Radeon RX 7900 XT, DXVK | Graphics card's time a frame |
|---|---|
| FXAA, the game's | 0.13 ms |
| CMAA2 alone | 0.12 ms |
| `cmaa2` with the last frame | 0.22 ms |

Measured outside the game (2026-12-26). That dark edges are looked for too takes 0.02 ms more on a night's frame, and
softening thin lines nothing that could be told (2027-01-01). It takes about 95 MB of video memory at that size.

It has no settings.

## Files

| File | What it does |
|---|---|
| `cmaa2` | finds the game's FXAA draw and takes it |
| `fxaa_shaders` | which of the game's shaders are FXAA |
| `picture_size` | which pictures are the screen's |
| `cmaa2_passes`, `cmaa2.hlsl` | CMAA2's shaders and buffers, and showing the result |
| `fold`, `fold.hlsl` | the picture folded into 8 bits for the monitor, and what lies between their steps |
| `last_frame`, `last_frame.hlsl` | mixing in the last frame |
| `view_motion` | where a pixel was in the last frame |

## Tests

`fxaa_shaders`, `picture_size`, `view_motion`, and `fold` have host tests. `tests/wine/cmaa2_passes` checks what each step reads
and writes, and that nothing is read and written at once; `tests/wine/last_frame` checks which frame is read and which
is drawn into. Both stand in for Direct3D: what the shaders make of a picture has no automated test.
