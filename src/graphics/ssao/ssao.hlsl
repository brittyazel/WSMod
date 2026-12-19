// ssao.hlsl - the shaders of the ssao feature: a full-screen triangle, the occlusion pass, a two-pass blur and the
// pass that puts the result out at the screen's size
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
// The normal the occlusion uses is the geometry's, from the depth of the pixels beside it: the G-buffer's normal
// (the target the lighting reads as t2, octahedral, view space) has the textures' bumps in it, and with those tilts
// flat ground rose above itself within the radius and came out in dark, grainy blotches that followed the textures.
//
// The occlusion and the blurs can run at half the screen's size (`scale` 2): each of their texels stands for the
// top-left screen pixel of its 2x2 block, and apply_ps brings the result back to the screen's size, weighting the
// four nearest texels by how close their depth is to the pixel's so the occlusion does not bleed across edges.
//
// One radius cannot see both scales: the test points sit at fractions of it, so a wide one (for roofs and corners)
// steps over the gaps between grass blades. The detail passes look again with a short radius, at the screen's own
// size, turning the kernel by a 4x4 pattern that a 4x4 depth-aware average then evens out; apply_detail_ps multiplies
// the two.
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
    float radius;   // world units the samples reach
    float strength; // 1 = full occlusion
    float bias;     // world units a point must rise above the surface (along its normal) to count
    float scale;    // screen pixels per texel of the occlusion: 1 or 2
    float detail_radius;   // the same three for the detail passes
    float detail_strength;
    float detail_bias;
    float direct;   // 0..1: how much of the occlusion the sun's and the lamps' light gets too
    float fade_start; // world units from the camera where the occlusion starts to fade, and where it is gone
    float fade_end;
    float detail_fade_start; // the same for the detail passes
    float detail_fade_end;
};

Texture2D<float> depth_texture : register(t0);
Texture2D<float4> before_texture : register(t1); // the direct passes: the lit image as it was before the round
Texture2D<float> ao_texture : register(t2);
Texture2D<float> detail_texture : register(t3);

// one triangle that covers the screen, from the vertex number alone (no vertex buffer)
//
// @param id  The vertex number, 0-2.
// @return The corner's clip-space position.
float4 fullscreen_vs(uint id : SV_VertexID) : SV_Position {
    const float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}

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

// the inverse of view_position then pixel_to_uv: where on screen a view-space point lands
//
// @param position  The view-space point.
// @return The position in SV_Position terms (pixel i covers i to i + 1).
float2 screen_pixel(float3 position) {
    const float2 uv = (position.xy / -position.z - uv_to_ray.zw) / uv_to_ray.xy;
    return (uv - screen_to_uv.zw) / screen_to_uv.xy + 0.5;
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

// the detail passes' turns of the kernel, one per pixel of a 4x4 block (a Bayer matrix: neighbours differ most)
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
// `reach` in 3D. So a character standing two metres in front of the ground barely darkens it, where a plain depth test
// would draw a dark halo around it. (SAO divides by the squared distance instead of using the cosine; with this
// kernel's many close samples that went black in every crease.)
//
// @param pixel       The screen pixel.
// @param noise       0..1: how far the kernel is turned.
// @param reach       The radius, in world units.
// @param amount      The strength: 1 = full occlusion.
// @param rise        The bias: world units a point must rise above the surface to count.
// @param fade_start  World units from the camera where the occlusion starts to fade.
// @param fade_end    World units from the camera where it is gone.
// @return 1 = open, 0 = fully occluded.
float occlusion(int2 pixel, float noise, float reach, float amount, float rise, float fade_start, float fade_end) {
    const float depth = depth_texture.Load(int3(pixel, 0));
    if (depth >= 1) {
        return 1; // sky
    }
    const float distance = distance_from(depth);
    if (distance >= fade_end) {
        return 1; // faded out: the samples would be wasted
    }
    const float3 here = view_position(pixel_to_uv(float2(pixel) + 0.5), distance);
    const float3 normal = normal_at(pixel, here);

    const float angle = noise * 6.2831853;
    const float3 turn = normalize(float3(cos(angle), sin(angle), noise * 2 - 1));

    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    const float radius2 = reach * reach;
    // a few of the depth buffer's steps on top, so its rounding never counts as rising above the surface far away
    const float lift = rise + 4 * depth_step(distance);
    float sum = 0;
    [unroll] for (int i = 0; i < 12; i++) {
        float3 offset = reflect(KERNEL[i], turn);
        if (dot(offset, normal) < 0) {
            offset = -offset;
        }
        const float2 sample_pixel = screen_pixel(here + offset * reach);
        if (any(sample_pixel < 0) || any(sample_pixel >= float2(size))) {
            continue;
        }
        const int2 at = int2(sample_pixel);
        const float sample_depth = depth_texture.Load(int3(at, 0));
        if (sample_depth >= 1) {
            continue; // sky hides nothing
        }
        const float sample_distance = distance_from(sample_depth);
        const float3 v = view_position(pixel_to_uv(float2(at) + 0.5), sample_distance) - here;
        const float vv = dot(v, v);
        const float vn = dot(v, normal);
        // how steeply the point rises above the surface (the cosine), fading to nothing at the radius
        sum += saturate((vn - lift) / (sqrt(vv) + 0.0001)) * saturate(1 - vv / radius2);
    }
    const float occluded = sum / 12 * amount;
    // fade out toward fade_end rather than stop there
    const float fade = saturate((distance - fade_start) / (fade_end - fade_start));
    return lerp(saturate(1 - occluded), 1, fade);
}

// the wide occlusion into our first texture, one texel per `scale` screen pixels (raw: the 4x4 pattern still shows)
//
// @param position  SV_Position: the texel's centre (+0.5), at our occlusion textures' size.
// @return The occlusion, 1 = open.
float occlusion_ps(float4 position : SV_Position) : SV_Target {
    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    // the screen pixel this texel stands for (the last column or row of an odd-sized screen at half size has none)
    const int2 pixel = min(int2(position.xy) * int(scale), int2(size) - 1);
    // the 4x4 pattern turns the kernel differently at each texel; the blur, about as wide as the pattern repeats, evens
    // it out (interleaved gradient noise left diagonal streaks the blur let through)
    const int2 texel = int2(position.xy);
    const float noise = (PATTERN[(texel.y & 3) * 4 + (texel.x & 3)] + 0.5) / 16;
    return occlusion(pixel, noise, radius, strength, bias, fade_start, fade_end);
}

// the short-radius occlusion, at the screen's size, into a texture of ours (raw: the 4x4 pattern still shows)
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return The occlusion, 1 = open.
float detail_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    const float noise = (PATTERN[(pixel.y & 3) * 4 + (pixel.x & 3)] + 0.5) / 16;
    return occlusion(pixel, noise, detail_radius, detail_strength, detail_bias, detail_fade_start, detail_fade_end);
}

// the raw detail (t3) averaged over a 4x4 block, which holds each of the pattern's turns once; neighbours at a very
// different distance (another blade, the ground behind it) count less
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return The finished detail, 1 = open.
float detail_blur_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    const float centre = distance_at(pixel);
    if (centre >= detail_fade_end) {
        return 1; // the detail is faded out here and in every neighbour that would count
    }
    float total = 0;
    float weight = 0;
    [unroll] for (int y = -2; y < 2; y++) {
        [unroll] for (int x = -2; x < 2; x++) {
            const int2 at = clamp(pixel + int2(x, y), 0, int2(size) - 1);
            const float difference = abs(distance_at(at) - centre) / max(centre, 0.001);
            const float w = saturate(1 - difference * 20);
            total += detail_texture.Load(int3(at, 0)) * w;
            weight += w;
        }
    }
    return total / max(weight, 0.0001);
}

// depth-aware blur of the occlusion (t2) over nine texels in a line: neighbours at a very different distance
// (another object) count less
//
// @param texel  The occlusion texel.
// @param step   The direction: (1, 0) across or (0, 1) down.
// @return The blurred occlusion.
float blur(int2 texel, int2 step) {
    const int s = int(scale);
    uint2 size;
    ao_texture.GetDimensions(size.x, size.y);
    const float centre = distance_at(texel * s);
    if (centre >= fade_end) {
        return 1; // faded out (or sky): the occlusion is 1 here, and neighbours this far apart in depth do not count
    }
    float total = 0;
    float weight = 0;
    [unroll] for (int i = -4; i <= 4; i++) {
        const int2 at = clamp(texel + step * i, 0, int2(size) - 1); // off the edge a Load gives 0, not the edge
        const float difference = abs(distance_at(at * s) - centre) / max(centre, 0.001);
        const float w = exp(-i * i / 8.0) * saturate(1 - difference * 20);
        total += ao_texture.Load(int3(at, 0)) * w;
        weight += w;
    }
    return total / max(weight, 0.0001);
}

// the raw occlusion (t2) blurred along x, into our second texture
//
// @param position  SV_Position: the texel's centre (+0.5), at our occlusion textures' size.
// @return The half-blurred occlusion.
float blur_across_ps(float4 position : SV_Position) : SV_Target {
    return blur(int2(position.xy), int2(1, 0));
}

// the half-blurred occlusion (t2) blurred along y: the finished occlusion, into our first texture, which later
// rounds of the same frame reuse
//
// @param position  SV_Position: the texel's centre (+0.5), at our occlusion textures' size.
// @return The finished occlusion.
float blur_down_ps(float4 position : SV_Position) : SV_Target {
    return blur(int2(position.xy), int2(0, 1));
}

// half-size occlusion at a screen pixel: the texels around it, weighted as a bilinear filter would and by how close
// their depth is to the pixel's; if none is close (a thin edge), the one closest in depth. Texel k stands for screen
// pixel 2k, so an even pixel is its texel's own and an odd one lies halfway between two texels.
//
// @param pixel  The screen pixel.
// @return The occlusion there.
float upsample(int2 pixel) {
    const float centre = distance_at(pixel);
    const int2 base = pixel / 2;
    const float2 next = float2(pixel & 1) * 0.5; // the bilinear weight of the next texel on each axis: 0 or 0.5
    uint2 size;
    ao_texture.GetDimensions(size.x, size.y);
    float total = 0;
    float weight = 0;
    float nearest = 1;
    float nearest_difference = 1e30;
    [unroll] for (int i = 0; i < 4; i++) {
        const int2 corner = int2(i & 1, i >> 1);
        const float bilinear = (corner.x ? next.x : 1 - next.x) * (corner.y ? next.y : 1 - next.y);
        if (bilinear == 0) {
            continue; // not between the pixel's texels
        }
        const int2 at = min(base + corner, int2(size) - 1);
        const float difference = abs(distance_at(at * 2) - centre) / max(centre, 0.001);
        const float ao = ao_texture.Load(int3(at, 0));
        const float w = bilinear * saturate(1 - difference * 20);
        total += ao * w;
        weight += w;
        if (difference < nearest_difference) {
            nearest_difference = difference;
            nearest = ao;
        }
    }
    return weight > 0.0001 ? total / weight : nearest;
}

// the finished wide occlusion (t2) at a screen pixel: brought up from half size (`scale` 2) or read as it is
//
// @param pixel  The screen pixel.
// @return The occlusion there.
float wide(int2 pixel) {
    return scale > 1 ? upsample(pixel) : ao_texture.Load(int3(pixel, 0));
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

// the finished occlusion (t2) out to the game at the screen's size: the blend state decides where it goes (the alpha,
// the sky's share, multiplied into the G-buffer's ambient occlusion; or the colour, the occlusion itself, shown)
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return The occlusion in rgb, the sky's share in alpha.
float4 apply_ps(float4 position : SV_Position) : SV_Target {
    const float ao = wide(int2(position.xy));
    return float4(ao, ao, ao, sky_part(ao));
}

// the same, times the finished detail (t3)
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return The occlusion in rgb, the sky's share in alpha.
float4 apply_detail_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    const float ao = wide(pixel) * detail_texture.Load(int3(pixel, 0));
    return float4(ao, ao, ao, sky_part(ao));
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

// the direct pass without the detail passes: the round's light darkened by the wide occlusion's m
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return What darken gives.
float4 direct_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    return darken(pixel, wide(pixel));
}

// the same, with the occlusion times the finished detail (t3), as apply_detail_ps has it
//
// @param position  SV_Position: the pixel's centre (+0.5).
// @return What darken gives.
float4 direct_detail_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    return darken(pixel, wide(pixel) * detail_texture.Load(int3(pixel, 0)));
}
