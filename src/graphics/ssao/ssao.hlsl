// ssao.hlsl - the shaders of the ssao feature: a half-size copy of the distances, the occlusion, its blur, and the
// passes that put the result out (each drawn with d3d11/fullscreen's triangle)
//
// Compiled ahead of time into ssao_shaders.h by tools/build_shaders.py (Microsoft fxc under Wine); the loader
// carries the bytecode, so nothing is compiled while the game runs.
//
// The game's lighting shaders (LightSunSkyPS) work out where each pixel is from three constants in their cb0,
// and the feature copies those into the Camera buffer here, so this code sees the camera exactly as the game's
// lighting does:
//   uv        = (pixel - 0.5) * screen_to_uv.xy + screen_to_uv.zw   (pixel = SV_Position.xy)
//   distance  = linearize.x / (depth * linearize.y + linearize.z)   (depth = the 0..1 value in the depth buffer)
//   view pos  = float3((uv * uv_to_ray.xy + uv_to_ray.zw) * distance, -distance)   (the camera looks down -z)
// (distance_from works the distance out without the game's rounding error: see there)
// Two normals say what rises above a surface, and a point has to rise above both. The geometry's, from the depth of the
// pixels beside it, is flat over each triangle: alone it made a round body's triangles show, each darkened by itself.
// The G-buffer's (the target the lighting reads as t2, octahedral, view space) is smoothed over the triangles but has
// the textures' bumps in it: alone it made flat ground rise above itself within the radius, in dark, grainy blotches
// that followed the textures.
//
// One radius cannot see both scales: the test points sit at fractions of it, so a wide one (for roofs and corners)
// steps over the gaps between grass blades. So there are two looks, a wide one and a short one for detail, and the
// occlusion is the two multiplied.
//
// The sky's light gets all of the occlusion, through the G-buffer's alpha; the sun's and the lamps' get `direct` of it,
// at the round's end, from the direct passes (see direct_part).
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

cbuffer Camera : register(b0) {
    float4 screen_to_uv;
    float4 uv_to_ray;
    float4 linearize;
};

cbuffer Settings : register(b1) {
    float radius;   // the wide look's reach, in world units
    float strength; // 1 = full occlusion
    float bias;     // world units a point must rise above the surface (along its normal) to count
    float direct;   // 0..1: how much of the occlusion the sun's and the lamps' light gets too
    float detail_radius; // the first three for the detail; strength 0: no detail
    float detail_strength;
    float detail_bias;
    float unused;
    float fade_start; // world units from the camera where the occlusion starts to fade, and where it is gone
    float fade_end;
    float detail_fade_start; // the same for the detail
    float detail_fade_end;
};

Texture2D<float> depth_texture : register(t0);
// looks_ps, blur_ps, raise_ps: texel k is the distance at screen pixel 2k, or SKY
Texture2D<float> half_distances : register(t1);
Texture2D<float4> before_texture : register(t1); // direct_ps: the lit image as it was before the round
Texture2D<float2> looks_texture : register(t2); // blur_ps: the raw looks; raise_ps: the averaged ones; the passes after
                                                // it: the finished ones, at the screen's size
Texture2D<float4> normals : register(t3); // looks_ps: the G-buffer's, in .xy

#define SKY 1.0e6 // world units, in half_distances: too far to hide anything
#define FAINT 0.1 // the wide look: up to this much hidden, a strength above 1 adds nothing; from DEEP, it all counts
#define DEEP 0.35

// The distance at a depth. In game the terms are 307.2, -3071.9 and 3072 (near 0.1, far 3072), so the game's
// depth * y + z takes two numbers near 3072 from each other far away and keeps only the last bits of their difference:
// an error of 6e-7 * distance^2, as large as the depth buffer's own step. Here it is (y + z) + y * (depth - 1): both
// sums are exact (Sterbenz), and `precise` keeps fxc from folding them back.
//
// @param depth  The 0..1 value in the depth buffer.
// @return The distance from the camera, in world units.
float distance_from(float depth) {
    precise const float denominator = (linearize.y + linearize.z) + linearize.y * (depth - 1);
    return linearize.x / denominator;
}

// how far apart two distances one step of the 24-bit depth buffer apart are, at a distance: its smallest difference
//
// @param distance  The distance from the camera, in world units.
// @return The step, in world units.
float depth_step(float distance) {
    return distance * distance * -linearize.y / linearize.x / 16777216;
}

// the distance from the camera of what a screen pixel shows, from the depth buffer (t0)
//
// @param pixel  The screen pixel.
// @return The distance, in world units.
float distance_at(int2 pixel) {
    return distance_from(depth_texture.Load(int3(pixel, 0)));
}

// a pixel position to the game's uv, as its lighting works it out
//
// @param pixel  The position in SV_Position terms: a pixel's centre is at +0.5.
// @return The uv.
float2 pixel_to_uv(float2 pixel) {
    return (pixel - 0.5) * screen_to_uv.xy + screen_to_uv.zw;
}

// the view-space point at a uv and a distance: along the uv's view ray, the camera looking down -z
//
// @param uv        The uv, from pixel_to_uv.
// @param distance  The distance from the camera, in world units.
// @return The point.
float3 view_position(float2 uv, float distance) {
    return float3((uv * uv_to_ray.xy + uv_to_ray.zw) * distance, -distance);
}

// the view-space point a screen pixel shows, at its centre
//
// @param pixel  The screen pixel.
// @return The point.
float3 position_at(int2 pixel) {
    return view_position(pixel_to_uv(float2(pixel) + 0.5), distance_at(pixel));
}

// the geometry's normal at a pixel, in view space, from the positions beside it: on each axis the side nearer in
// depth, so a pixel at an object's edge takes its own surface's slope
//
// @param pixel  The screen pixel.
// @param here   The view-space point it shows (position_at).
// @return The unit normal, turned toward the camera.
float3 normal_at(int2 pixel, float3 here) {
    const float3 left = here - position_at(pixel - int2(1, 0));
    const float3 right = position_at(pixel + int2(1, 0)) - here;
    const float3 up = here - position_at(pixel - int2(0, 1));
    const float3 down = position_at(pixel + int2(0, 1)) - here;
    const float3 across = abs(left.z) < abs(right.z) ? left : right;
    const float3 along = abs(up.z) < abs(down.z) ? up : down;
    const float3 n = normalize(cross(across, along));
    return dot(n, here) > 0 ? -n : n; // toward the camera
}

// the normal the game lights a pixel with, smoothed over the triangles; where it is far from the geometry's (grass and
// leaves, whose normals are made up) the geometry's takes its place
//
// @param pixel  The screen pixel.
// @param flat   The geometry's unit normal there (normal_at).
// @return The unit normal.
float3 smooth_normal_at(int2 pixel, float3 flat) {
    const float2 folded = normals.Load(int3(pixel, 0)).xy * 2 - 1;
    const float up = 1 - abs(folded.x) - abs(folded.y);
    const float2 side = folded >= 0 ? 1 : -1;
    const float2 across = up < 0 ? side * (1 - abs(folded.yx)) : folded;
    const float3 smoothed = normalize(float3(across, up));
    return normalize(lerp(flat, smoothed, smoothstep(0.5, 0.8, dot(flat, smoothed))));
}

// the turns of the kernel, one per pixel of a 4x4 block (a Bayer matrix: neighbours differ most)
static const float PATTERN[16] = {0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

// 12 points in a half ball, more of them near the centre; turned per pixel and flipped onto the normal's side
static const float3 KERNEL[12] = {
    float3(0.0304, 0.0000, 0.1018),
    float3(-0.0446, 0.0409, 0.1094),
    float3(0.0083, -0.0951, 0.1237),
    float3(0.0859, 0.1120, 0.1417),
    float3(-0.1970, -0.0348, 0.1602),
    float3(0.2305, -0.1466, 0.1760),
    float3(-0.0937, 0.3487, 0.1862),
    float3(-0.2136, -0.4113, 0.1875),
    float3(0.5447, 0.1989, 0.1768),
    float3(-0.6554, 0.2706, 0.1510),
    float3(0.3601, -0.7695, 0.1070),
    float3(0.2990, 0.9533, 0.0417),
};

// As in Scalable Ambient Obscurance (McGuire, Mara, Luebke, HPG 2012), each sample looks up the point the screen
// really shows there, and that point hides this one by how steeply it rises above the surface, fading to nothing at
// the reach in 3D. So a character standing two metres in front of the ground barely darkens it, where a plain depth
// test would draw a dark halo around it. (SAO divides by the squared distance instead of using the cosine; with this
// kernel's many close samples that went black in every crease.)
//
// The two looks turn the same kernel the same way over the same surface, so looks_ps works them out together. Most of
// their cost is reading the depth all over the place (3.5 m is about 1,100 pixels at 5 m), so they read it from a copy
// of half the size (halve_ps): every second texel as it is, not an average, so each still belongs to one screen pixel
// and the point it shows is exact. Smaller copies still were no faster and left smudges on open ground. The looks
// themselves are worked out at half the size too. One 4x4 average evens the pattern out for both (blur_ps), and
// raise_ps brings them up to the screen's size.

// what a pixel's centre looks along: (pixel * RAY_SCALE + RAY_START, -1), pixel_to_uv and view_position in one
static const float2 RAY_SCALE = screen_to_uv.xy * uv_to_ray.xy;
static const float2 RAY_START = (screen_to_uv.zw - 0.5 * screen_to_uv.xy) * uv_to_ray.xy + uv_to_ray.zw;

// the distance at every second screen pixel, into a texture of half the size (rounded up)
//
// @param position  SV_Position: the texel's centre (+0.5).
// @return The distance in world units, or SKY.
float halve_ps(float4 position : SV_Position) : SV_Target {
    const float depth = depth_texture.Load(int3(int2(position.xy) * 2, 0));
    return depth >= 1 ? SKY : distance_from(depth);
}

// where on screen a view-space point lands
//
// @param position  The view-space point.
// @return The position in SV_Position terms (pixel i covers i to i + 1).
float2 lands_on(float3 position) {
    return (position.xy / -position.z - RAY_START) / RAY_SCALE;
}

// how much the point a screen pixel shows hides the surface: how steeply it rises above it (the cosine), fading to
// nothing at the reach. It has to rise above both normals' planes, and the lower of the two counts
//
// @param distance    The pixel's distance from the camera.
// @param pixel       The pixel.
// @param here        The surface's view-space point.
// @param flat        The geometry's normal there.
// @param smoothed    The smoothed one (smooth_normal_at).
// @param lift        World units a point must rise above the surface to count.
// @param per_reach2  1 / the reach squared.
// @return 0 to 1.
float hides(float distance, int2 pixel, float3 here, float3 flat, float3 smoothed, float lift, float per_reach2) {
    const float3 v = float3(((float2(pixel) + 0.5) * RAY_SCALE + RAY_START) * distance, -distance) - here;
    const float vv = dot(v, v);
    const float rise = min(dot(v, flat), dot(v, smoothed));
    return saturate((rise - lift) * rsqrt(vv + 1e-8)) * saturate(1 - vv * per_reach2);
}

// a look's share of light left, from its samples
//
// @param sum         What its 12 samples hide, added up.
// @param amount      Its strength: 1 = full occlusion.
// @param distance    The surface's distance from the camera.
// @param from        Where the look starts to fade.
// @param to          Where it is gone.
// @return 1 = open, 0 = fully occluded.
float light_left(float sum, float amount, float distance, float from, float to) {
    return lerp(saturate(1 - sum / 12 * amount), 1, saturate((distance - from) / (to - from)));
}

// how much a neighbour at one distance counts for a point at another: another object, not at all
//
// @param there  The neighbour's distance from the camera.
// @param here   The point's.
// @return 0 to 1.
float alike(float there, float here) {
    return saturate(1 - abs(there - here) / max(here, 0.001) * 20);
}

// both looks at every second pixel (raw: the 4x4 pattern still shows), into a texture of half the size: a quarter of
// the
// work of every pixel's, and brought up by depth (raise_ps) hard to tell from it
//
// @param position  SV_Position: the texel's centre (+0.5).
// @return The wide occlusion and the detail, 1 = open.
float2 looks_ps(float4 position : SV_Position) : SV_Target {
    const int2 texel = int2(position.xy);
    const int2 pixel = texel * 2;
    const float depth = depth_texture.Load(int3(pixel, 0));
    if (depth >= 1) {
        return 1; // sky
    }
    const float distance = distance_from(depth);
    if (distance >= fade_end) {
        return 1; // faded out: the samples would be wasted
    }
    const float3 here = view_position(pixel_to_uv(float2(pixel) + 0.5), distance);
    const float3 flat = normal_at(pixel, here);
    const float3 smoothed = smooth_normal_at(pixel, flat);
    const float noise = (PATTERN[(texel.y & 3) * 4 + (texel.x & 3)] + 0.5) / 16;
    float2 spin;
    sincos(noise * 6.2831853, spin.y, spin.x);
    const float3 turn = normalize(float3(spin, noise * 2 - 1));

    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    // a few of the depth buffer's steps on top, so its rounding never counts as rising above the surface far away
    const float rounding = 4 * depth_step(distance);
    const bool with_detail = detail_strength > 0 && distance < detail_fade_end;
    float wide_sum = 0;
    float detail_sum = 0;
    [unroll] for (int i = 0; i < 12; i++) {
        float3 offset = reflect(KERNEL[i], turn);
        offset *= dot(offset, smoothed) < 0 ? -1 : 1;

        // off the screen a Load gives 0, a point at the camera, which would hide what is close to it: checked first
        const float2 wide_lands = lands_on(here + offset * radius);
        if (all(wide_lands >= 0) && all(wide_lands < float2(size))) {
            const int2 seen = int2(wide_lands) >> 1;
            wide_sum += hides(half_distances.Load(int3(seen, 0)), seen << 1, here, flat, smoothed, bias + rounding,
                              1 / (radius * radius));
        }
        [branch] if (with_detail) {
            const float2 lands = lands_on(here + offset * detail_radius);
            if (all(lands >= 0) && all(lands < float2(size))) {
                const int2 at = int2(lands) & ~1;
                const float there = half_distances.Load(int3(at >> 1, 0));
                detail_sum += hides(there, at, here, flat, smoothed, detail_bias + rounding,
                                    1 / (detail_radius * detail_radius));
            }
        }
    }
    // Above a strength of 1, only what is well hidden gets all of it (corners, under roofs). What is hidden a little
    // keeps
    // at most 1: at 2.5 all over, a soft dark cloud showed on open ground around everyone standing on it.
    const float well_hidden = smoothstep(FAINT, DEEP, wide_sum / 12);
    const float amount = lerp(min(strength, 1), strength, well_hidden);
    return float2(light_left(wide_sum, amount, distance, fade_start, fade_end),
                  with_detail ? light_left(detail_sum, detail_strength, distance, detail_fade_start, detail_fade_end)
                              : 1);
}

// the raw looks (t2) averaged over the 4x4 texels around, which hold each of the pattern's turns once; neighbours at a
// very different distance (another object) count less. At half the screen's size, as the looks are.
//
// @param position  SV_Position: the texel's centre (+0.5).
// @return The wide occlusion and the detail, 1 = open.
float2 blur_ps(float4 position : SV_Position) : SV_Target {
    const int2 texel = int2(position.xy);
    const float centre = half_distances.Load(int3(texel, 0));
    if (centre >= fade_end) {
        return 1; // faded out here (or sky), and in every neighbour that would count
    }
    float2 total = 0;
    float weight = 0;
    [unroll] for (int y = -2; y < 2; y++) {
        [unroll] for (int x = -2; x < 2; x++) {
            // off the texture a Load gives a distance of 0, which does not count
            const int3 at = int3(texel + int2(x, y), 0);
            const float w = alike(half_distances.Load(at), centre);
            total += looks_texture.Load(at) * w;
            weight += w;
        }
    }
    return total / max(weight, 0.0001);
}

// the averaged looks (t2) brought up to the screen's size: from the four texels around the pixel, by how near they are
// and how close in depth; where none is close (something thin that no texel fell on), from the closest in depth
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return The finished wide occlusion and detail, 1 = open.
float2 raise_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    const float depth = depth_texture.Load(int3(pixel, 0));
    if (depth >= 1) {
        return 1; // sky
    }
    const float here = distance_from(depth);
    if (here >= fade_end) {
        return 1;
    }
    const int2 base = pixel >> 1; // texel k is screen pixel 2k: an even pixel is on its texel, an odd one between two
    const float2 between = float2(pixel & 1) * 0.5;
    float2 total = 0;
    float weight = 0;
    float2 closest = 1;
    float closest_gap = 1e30;
    [unroll] for (int i = 0; i < 4; i++) {
        const int2 corner = int2(i & 1, i >> 1);
        const int3 at = int3(base + corner, 0);
        const float there = half_distances.Load(at); // 0 off the texture: far from any
        const float2 looks = looks_texture.Load(at);
        const float2 near_by = corner ? between : 1 - between;
        const float w = near_by.x * near_by.y * alike(there, here);
        total += looks * w;
        weight += w;
        const float gap = abs(there - here);
        if (gap < closest_gap) {
            closest_gap = gap;
            closest = looks;
        }
    }
    return weight > 0.01 ? total / weight : closest;
}

// the occlusion at a screen pixel from the finished looks (t2): both, multiplied
//
// @param pixel  The screen pixel.
// @return The occlusion, 1 = open.
float both_looks(int2 pixel) {
    const float2 looks = looks_texture.Load(int3(pixel, 0));
    return looks.x * looks.y;
}

// The occlusion `ao` reaches the lit image in two parts: the sky's light gets all of it, the rest of the light
// (sun, lamps) `direct` of it. The rest is darkened when the round ends, by multiplying all the light the round added
// by m = lerp(1, ao, direct), which takes the sky's light down by m too; so the G-buffer's alpha gets ao / m, and the
// sky's light comes out ao in the end. (m >= ao, so ao / m is at most 1.)
//
// @param ao  The occlusion, 1 = open.
// @return m.
float direct_part(float ao) {
    return lerp(1, ao, direct);
}

// what the G-buffer's alpha gets: ao / m. Where m is 0 (direct 1 and full occlusion) the direct passes take all the
// light anyway; the floor keeps 0 / 0 from writing NaN into the alpha.
//
// @param ao  The occlusion, 1 = open.
// @return ao / m.
float sky_part(float ao) {
    return ao / max(direct_part(ao), 0.001);
}

// the light the round added, times m: with the blend (colour = source + lit image * source alpha) the lit image
// becomes before + (lit - before) * m, so what was in it before the round (the sky, far land, the round's first
// half) stays as it was
//
// @param pixel  The screen pixel.
// @param ao     The occlusion there, 1 = open.
// @return before * (1 - m) in rgb (t1, the lit image before the round), m in alpha.
float4 darken(int2 pixel, float ao) {
    const float m = direct_part(ao);
    return float4(before_texture.Load(int3(pixel, 0)).rgb * (1 - m), m);
}

// the finished occlusion out to the game: the blend state decides where it goes (the alpha, the sky's share, multiplied
// into the G-buffer's ambient occlusion; or the colour, the occlusion itself, shown)
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return The occlusion in rgb, the sky's share in alpha.
float4 apply_ps(float4 position : SV_Position) : SV_Target {
    const float ao = both_looks(int2(position.xy));
    return float4(ao, ao, ao, sky_part(ao));
}

// the direct pass: the round's light darkened by the occlusion's m
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return What darken gives.
float4 direct_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    return darken(pixel, both_looks(pixel));
}
