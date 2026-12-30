# The game's rendering, function by function

A walk through what the client does to draw a frame, looking for bugs, wasted work, and methods that have a better one
today. Done on 2026-12-29 for `WildStar64.exe` build 16042, from the decompiled code, the machine code, and the shipped
shaders. **It was done by reading alone.** What was built from it since says so.

`FUN_14xxxxxxx` names and `0x14xxxxxxx` addresses are full addresses, at an image base of `0x140000000`; `+0x...` is an
offset into an object. How sure each claim is:

- **Proven**: follows from the code, checked in the machine code or the shader as well, or worked out from the game's
  own numbers.
- **Read**: seen in the decompiled code only.
- **Open**: what it does to the picture or the frame rate is not known.

Read [tried-and-dropped.md](tried-and-dropped.md) before building on any of this.

## What was found

| # | Finding | Kind | How sure | Fix |
|---|---|---|---|---|
| 1 | Grass bends less the higher the frame rate: about 6 times less at 165 FPS than at 30 | bug | proven, seen in the game | done: `steady_wind` |
| 2 | The sky's reflection cube is drawn and filtered anew every frame | waste | proven, measured in the game | done: `sky_reflections` |
| 3 | Model and building shaders can divide 0 by 0 where layers meet; the terrain's are guarded | bug | proven; not once seen in the game | not needed |
| 4 | Particles lose weak forces at high frame rates | bug | proven; whether it shows is open | medium |
| 5 | Tube-shaped ribbons sort one of their pieces by the depth of the other end | bug | proven; not seen in the game | not needed |
| 6 | Each constant update binds an empty buffer first, on Windows' own Direct3D with some drivers | waste | proven; cost open | small |
| 7 | The main thread spins while it waits for the graphics card | waste | read | small |
| 8 | Smaller things, and dated methods | mixed | see below | - |

### 1. The wind depends on the frame rate

`FUN_14035dbe0` keeps a small simulation of the wind around the player in three textures: the force (scene `+0x1598`),
the speed (`+0x15a0`), and how far things are pushed (`+0x15a8`). `ClutterVS` bends grass and small plants by the last.
Each frame it does this, with `dt` the frame's time, at most 0.05 s:

    force = wind sources - 30 * push
    speed = 0.92 * speed + dt * force
    push  = 0.92 * push  + dt * speed

The 0.92 is one minus a setting of 0.08 (its values are at `0x140c444b0`) and is applied **once a frame**, not once per
unit of time. It reaches the blending as the alpha that `WindPhysicsPS` writes: the two passes blend with "one" and
"source alpha" (blend table at `0x140ae8040`). So a plant is held back 165 times a second at 165 FPS, and 30 at 30.

Simulated with the game's numbers, for a wind force of 1:

| FPS | Steady push | Peak of a gust of 0.5 s |
|---|---|---|
| 20 | 0.0307 | 0.0430 |
| 30 | 0.0280 | 0.0351 |
| 60 | 0.0189 | 0.0200 |
| 90 | 0.0122 | 0.0124 |
| 120 | 0.0082 | 0.0082 |
| 165 | 0.0049 | 0.0049 |
| 240 | 0.0025 | 0.0025 |

At low frame rates a gust also swings past its steady push, which makes plants sway; from about 90 FPS on they only
lean. The simulation does run in the game: a frame captured on 2026-12-15 had its passes.

**Fixed** on 2026-12-29 by `steady_wind` (`src/fixes/`): while the function runs, the setting holds `1 - 0.92 ^ (30 *
dt)`, and the game's own number again after, as the game saves its settings when it closes. The steady push is then
0.0276 to 0.0281 from 20 to 240 FPS. With 60 in place of 30 it would be 0.0183 to 0.0202. Which of the two the artists
saw is not known; both were compared in the game, and the stronger sway of 30 was chosen. The grass that `foliage`
adds bends by the same texture.

### 2. The sky's cube map, every frame

`FUN_1407cd580`, called from the main pass `FUN_14035ff70`, draws the sky into the six faces of a cube map (sky
`+0x19a0`), each with its own walk over the sky's models (`FUN_1407cbe00`) and its own render queue. Then it makes the
smaller levels: for each, six draws that shrink (`FUN_1407cc9a0` or `FUN_1407cd220`) and six that blur
(`FUN_1407cd3f0`, `FilterEnvMapPS`, 10 reads a pixel). A captured frame held 54 of each. All 108 set a target and
clear it.

The cube is in the world's directions, not the camera's. `FUN_14025e420` hands the lighting the inverse of the view
(light helper `+0xe0`), and `LightSunSkyPS` turns each reflection by it before it looks it up. So turning the camera
changes nothing in it, but for sprites that face the camera: only the sky itself does, and that is slow.

**Fixed** on 2026-12-29 by `sky_reflections` (`src/performance/`), which has it drawn every 100 ms. Measured before,
standing still (Wine, DXVK, Radeon RX 7900 XT), with timestamps around the call:

| | Main thread | Graphics card | FPS, every frame | FPS, every 100 ms |
|---|---|---|---|---|
| Thayd, main thread the limit | 0.25 ms | 0.7 ms | 103.4 | 102.9 |
| Crowe Outpost, card 97 to 100% busy | 0.45 ms | 0.50 ms | 129.9 | 141.0 |

At Crowe Outpost no window of 5 seconds of the one overlapped with those of the other; in Thayd the difference is
chance. On the sea at Fool's Hope the reflections looked the same both ways.

### 3. Layers that divide by zero

Materials of several layers weigh them by height: weight = (height * scale + offset) * vertex color, then each weight
squared, divided by the sum of the squares. If all weights are 0, that is 0 / 0. The pixel is then not a number, and
that is stored as 0 in the 8-bit targets: black, without a normal.

`LandPS` adds 0.001 to each weight first. `ModelPS` and `InteriorPS` do not:

| Shader | Versions | That divide unguarded |
|---|---|---|
| `ModelPS` | 16,958 | 11,019 |
| `InteriorPS` | 1,452 | 528 |
| `LandPS` | 1,537 | 0 |

**It does not show** (2026-12-29). A test build had the 6,707 versions that draw solid surfaces paint such pixels in a
color of their own, and counted them twice a second in the picture of the surfaces' colors, before it is lit. There
was not one in 199 looks on a walk through Thayd, nor in 129 in a second place meant to have more rock and moss. That
the test works was shown by painting every pixel of a layered material: 1.43 million in one view, 29% of it. The two
places used 79 of the 6,707, and see-through materials were not looked at. So it is left as it is: worth another look
only if someone reports black specks on models.

### 4. Particles forget weak forces

`FUN_1403174a0` moves a particle. It keeps the speed as three 16-bit floats (particle `+0xc`), unpacks them, adds
acceleration times `dt`, and rounds them back (`FUN_1401c9800`), every frame. Such a float has 11 bits: between 8 and 16
m/s the steps are 0.0078 m/s. What a frame adds is lost if it is under half a step, and the shorter the frame, the less
it adds.

Speed gained in 2 seconds, worked out with such floats:

| Speed at first | Acceleration | 30 FPS | 60 | 120 | 165 | Right |
|---|---|---|---|---|---|---|
| 5.1 | 0.1 | 0.24 | 0.00 | 0.00 | 0.00 | 0.2 |
| 5.1 | 0.3 | 0.71 | 0.47 | 0.94 | 0.00 | 0.6 |
| 10.3 | 0.5 | 0.93 | 0.93 | 1.87 | 0.00 | 1.0 |
| 10.3 | 2 | 4.2 | 3.7 | 3.7 | 5.2 | 4 |
| 10.3 | -9.8 | -19.7 | -19.7 | -19.5 | -19.6 | -19.6 |

Gravity comes out right. Smoke, embers, and sparks in a light draft do not. Open: whether anyone can see it.

**Where the search stands** (2026-12-29, begun and set aside; only read, and no effects counted yet). A frame's change
is lost if the acceleration is under half a step times the frame rate: at 165 FPS that is 0.32 m/s² for speeds of 4 to
8 m/s, 0.64 for 8 to 16, and 1.29 for 16 to 32. To count the effects under it, two things are needed from each
particle emitter in the model files:

- Its acceleration. Its own is the track at `+0x188` of its particle data (`FUN_1403180d0` reads it into emitter
  `+0x2d0`). A second one is handed to it from outside (`FUN_14032f8a0` writes emitter `+0x40`); who calls that, and
  with what, is not looked up. Force fields and wind come on top for the emitters that have them.
- Its speed at the start. `FUN_14032da00` works it out from emitter `+0x310` and `+0x340`; which tracks of the file
  fill those is not found yet.

**Fix.** Round up or down by chance, in proportion to what is left over, in this one call: right on average at any frame
rate, and nearly free. The 28 bytes of a particle have no room for more precise speeds.

### 5. Ribbons sorted by the wrong depth

`FUN_140323d50` draws ribbons and trails. For those that sort (emitter `+0x54c`) it lists a depth for each of their n
+ 1 pieces (`0x140c79df8`, slots 0 to n), and sorts by it. Flat ribbons write the depth of their last point to slot n
+ 1, which the sort does not read. The branch for ribbons with a cross-section writes it to **slot 0** (the
instruction at `0x140324925`), over the depth of the first point, put there just before. So the piece at one end is
sorted as if it were at the other, and is drawn in front of or behind the rest when it should not be.

**It does not show** (2026-12-29). A ribbon sorts if it is blended by its own opacity (emitter record `+0x1c` = 0),
and the wrong branch is for a cross-section other than 0 (its own record, `+0x4`). Of all 34,712 models in the
archives, 21 have such ribbons: 53 of 2,571. In each, one piece is sorted wrongly, of more than 50 in most and of 6 at
the least. The Medic's Discharge has six of them, of 101 pieces each. It was cast again and again in the game with the
ribbons sorted as the game does, sorted right, and not sorted at all, one after the other: the maintainer found all
three identical. So it is left as it is.

**The fix**, if it is ever wanted. Leave that write out: two bytes, `89 08`, become a no-op (`66 90`). Slot 0 is right
without it, and `rax` is loaded anew by the next instruction.

### 6. Constants bound twice

With Direct3D 11.1 the game keeps its shader constants in one large buffer and binds each piece at an offset
(`FUN_14027dd60`, `FUN_14027e770`). If renderer `+0x1940` is 0, it binds an empty buffer first, every time. That field
is `DriverCommandLists`, asked for in `FUN_140276df0`.

Microsoft describes this as the way around a fault in how the runtime imitates command lists, and only for [deferred
contexts](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_1/nf-d3d11_1-id3d11devicecontext1-vssetconstantbuffers1).
The game uses the immediate context alone and does not need it. DXVK says yes to [both threading
questions](https://github.com/doitsujin/dxvk/blob/77574d997084fd1bb27f72c4a7d8e6a8ae3d17db/src/d3d11/d3d11_device.cpp),
so nothing is lost there. A driver that says no, on Windows' own Direct3D, gets twice the binds: 2,200 to 3,400 more a
frame in a city with `parallel_draws`, and 5,100 to 10,600 without (counts from 2026-12-22).

**Fix.** Set the field to 1 on the game's own renderer. The copies of `parallel_draws` record on deferred contexts and
must keep the real answer. This can only be measured on Windows without DXVK, on a card whose driver says no.

### 7. Waiting for the graphics card

`FUN_140280950` holds the main thread at the start of a frame until the card has finished an older one. It helps with
queued jobs first. When there are none left it asks again and again without a pause, for up to 10 s. A profile from
2026-12-22 had 3.3% of the main thread there when the card was the limit. It costs no frames, as there is nothing else
to do, but it keeps a core at full power. A short sleep between questions would do, if it does not wake too late:
under Wine that has to be measured.

### 8. Smaller things, and dated methods

**Smaller** (read, unless it says otherwise):

- `FUN_1407ce760` mixes the 16x16x16 color table of the final picture anew each frame, in four passes, though it
  changes only with the sky. There is a second way on the CPU, for cards that cannot draw into such a texture
  (`FUN_1407cdd20`).
- Nearly every renderer call takes a lock and gives it back, even on the thread that already draws alone.
- `FUN_140323d50` works out the logarithm of 2 for each point of a ribbon.
- `FUN_140315e90` samples about 130 points of curves for each particle emitter in each frame. The curve functions were
  about 0.07 ms a frame in a profile: not worth it.
- Time is counted in whole milliseconds (scene `+0x370`). At 165 FPS the steps are 6 and 7 ms. The sum is right.
- `LandWaterDepthPS` and `OceanDepthPS` work out an angle that is 0 / 0 on exactly level ground (proven). That takes
  both slopes at exactly 0: a single pixel now and then, if at all.

**Dated.** These work as they were meant to. Each would be a project of its own and change the look or much code:

| What the game does | What it costs the picture | Today |
|---|---|---|
| Depth in 24 bits, from 0.1 to 3,072 m | steps of 4 cm at 250 m, 15 cm at 500 m, 60 cm at 1 km: far surfaces close together flicker | reversed depth in floats: 0.1 mm at 1 km |
| Normals in two 8-bit numbers | off by 0.34 degrees on average, 0.94 at most: bands in reflections on smooth curves | 10 bits: 0.08 and 0.24 degrees |
| Water shows the ground under it straight, without bending it (`LandWaterPS` reads the scene at the pixel itself) | looks like colored glass | the read moved by the wave's slope |
| No `ALLOW_TEARING` for the swap chain (`FUN_14029d910`; flip model from Windows 8 on, 3 buffers) | in a window, no variable refresh rate on Windows | the flag, since Windows 10 |

The numbers for depth and normals are worked out, not measured in pictures. Normals could be the easiest: the shaders
that write and read them do not care about the format of the target, but it is shared with other values and with decals.

## The way of a frame

What was read, in the order of a frame. "Sound" means that nothing worth changing was found by reading. It is no
measurement.

### Before drawing

| Function | What it does | Verdict |
|---|---|---|
| `FUN_1400097d0` | main loop: time of the frame, spare time for jobs, then the frame | sound |
| `FUN_140280950` | waits for the graphics card | finding 7 |
| `FUN_14036dd50` | world step: time, skies, wind sources, ripples | sound |
| `FUN_140391c30` | moves a wind source | sound: by time |
| `FUN_140310730`, `FUN_140310e70` | poses of the models, level by level, as jobs | sound; `job_workers`, `pose_cull` |

### The scene, `FUN_14036e3a0`

| Function | What it does | Verdict |
|---|---|---|
| `FUN_14036ec90` | camera matrices and view planes | sound; run again after the shadow map, as it has to be |
| `FUN_140355bf0` | which squares of ground are loaded | sound |
| `FUN_1403563c0` | order of what waits to load, when the camera moved | sound |
| `FUN_140350420` | are the shaders loaded | sound: remembers yes |
| `FUN_140359a20` | the room the camera is in, and what is seen through doors | sound |
| `FUN_140359e70` | the squares in range | sound |
| `FUN_14036f190` | the sun's camera for the shadow map | sound: moves in whole texels |
| `FUN_1403640d0` | props in view, left out if small and far | sound; `occlusion_cull` |
| `FUN_14035bdf0` | is a box in view | sound |

### The main pass, `FUN_14035ff70`

| Function | What it does | Verdict |
|---|---|---|
| `FUN_14035dbe0`, `FUN_14035e960`, `FUN_140391f40` | wind around the player | finding 1 |
| `FUN_14035ef20`, `FUN_14035ed70` | four layers of ripples into one texture | sound |
| `FUN_140356560` | the sky's step and mix | sound |
| `FUN_1407cd580` and what it calls | the sky's cube map | finding 2 |
| `FUN_1403613f0`, `FUN_140383920` | terrain | sound; `parallel_draws` |
| `FUN_1402c8500`, `FUN_1402c89c0` | buildings in view | sound |
| `FUN_140310f70` | what is drawn of each model | sound |
| `FUN_1407c2170`, `FUN_1407c2470` | render queue and its sort | sound |
| `FUN_1403283c0` | draws models; the first half was read | sound: skips what the last one set |
| `FUN_140363090`, `FUN_1403638c0` | water: depth, then surface | sound; see "dated" |
| `FUN_1403621e0`, `FUN_140384690` | grass | sound |
| `FUN_140364970` | the round shadows under characters | sound |
| `FUN_140366270`, `FUN_14035eff0` | telegraphs and their edges | sound |
| `FUN_140366730`, `FUN_1403913a0`, `FUN_140390390` | lamps by room | sound |
| `FUN_140315e90`, `FUN_140314d80`, `FUN_1403174a0`, `FUN_14032da00` | particles: draw, step, move, birth | finding 4; births carry their remainder, so their number is right at any frame rate |
| `FUN_140323d50` | ribbons | finding 5 |
| `FUN_14035ce90` | light shafts under water | sound |

### Light and the picture

These belong to the light helper `C_140b60750`, whose slot `0x30` (`FUN_14025a310`) goes from step to step.

| Function | What it does | Verdict |
|---|---|---|
| `FUN_14025b9c0`, `FUN_14025c730` | decals | sound |
| `FUN_1402605a0` | a lamp: marks its volume, then lights it | sound |
| `FUN_1402610d0`, `FUN_14025e420`, `FUN_14025e8c0` | sun and sky | sound |
| `FUN_140261280`, `FUN_14025fa40` | light and haze through doors | sound |
| `FUN_140261650`, `FUN_14025ed60`, `FUN_14025efb0` | haze, over the whole picture | sound |
| `FUN_140258740`, `FUN_1402584d0`, `FUN_140257ad0`, `FUN_140257d20` | glow: five sizes, blurred | sound: right weights, few reads |
| `FUN_140258cc0` | the final picture | sound |
| `FUN_1407ce760`, `FUN_1407cdd20` | color table | finding 8 |
| `FUN_14025a590` | FXAA and the copy to the window | sound; `cmaa2` |

### The renderer, `C_140b61270`

| Function | What it does | Verdict |
|---|---|---|
| `FUN_140276df0` | the device and what it can do | finding 6 |
| `FUN_14027d500`, `FUN_14027dd60` | constants | finding 6 |
| `FUN_14027cc60`, `FUN_14027cf10`, `FUN_14027d050` | vertices and indices that change | sound: one ring buffer |
| `FUN_140279030` | states: looked up by a hash at each change | sound |
| `FUN_14027f460`, `FUN_140279680` | textures: only what changed | sound |
| `FUN_14027fe10` | blending | sound |
| `FUN_140281260`, `FUN_140281450`, `FUN_140281670` | draws | sound |
| `FUN_140286030`, `FUN_140286eb0` | the interface's rectangles | sound; made anew each frame |
| `FUN_14029d910`, `FUN_14029e260`, `FUN_14029e3d0` | swap chain and present | see "dated" |

### Shaders

Every version of the screen, light, sky, water, grass, and wind shaders was disassembled (517), and the first 400 of
each large family (`ModelPS`, `ModelVS`, `LandPS`, `ParticlePS`, `ParticleSpritePS`, `InteriorPS`, `InteriorVS`,
`RibbonPS`, `DecalPS`, `ParticleGPUVS`; fewer where there are fewer). A script listed each division, root, and
logarithm whose operand can be 0. That gave finding 3 and the two water depth shaders. The rest are guarded, or their
operand cannot be 0.

## Not covered

- How a pose is worked out (`FUN_140300fd0`): profiled before, see
  [pose-cull.md](../performance/pose-cull.md).
- Read only in part: `FUN_1403283c0` (its first half), `FUN_14032da00` (its start), `FUN_14036dd50` (time and wind), and
  not to the end `FUN_14025c730`, `FUN_14035ce90`, `FUN_140314d80`, `FUN_140310f70`, and `FUN_140323d50`.
- The vertex shaders of particles, beyond their divisions.
- Texture loading: see [first-visit-stutter.md](first-visit-stutter.md).
- The map, portraits, and the interface's own code. The older renderer for Direct3D 9 (`C_140b60e70`).

## What to do next

Finding 4: count the game's effects that have forces that weak (where the search stands is under the finding). If it
is only a handful, drop it. Then finding 6, on Windows without DXVK.
