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
// The normal is in the G-buffer target the lighting reads as t2, two channels in octahedral form, in view space.
//
// The occlusion and the blurs can run at half the screen's size (`scale` 2): each of their texels stands for the
// top-left screen pixel of its 2x2 block, and apply_ps brings the result back to the screen's size, weighting the
// four nearest texels by how close their depth is to the pixel's so the occlusion does not bleed across edges.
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
};

Texture2D<float> depth_texture : register(t0);
Texture2D<float4> normal_texture : register(t1);
Texture2D<float> ao_texture : register(t2);

// one triangle that covers the screen, from the vertex number alone (no vertex buffer)
float4 fullscreen_vs(uint id : SV_VertexID) : SV_Position {
    const float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}

float distance_at(int2 pixel) {
    const float depth = depth_texture.Load(int3(pixel, 0));
    return linearize.x / (depth * linearize.y + linearize.z);
}

float2 pixel_to_uv(float2 pixel) {
    return (pixel - 0.5) * screen_to_uv.xy + screen_to_uv.zw;
}

float3 view_position(float2 uv, float distance) {
    return float3((uv * uv_to_ray.xy + uv_to_ray.zw) * distance, -distance);
}

// the inverse of view_position then pixel_to_uv: where on screen a view-space point lands
float2 screen_pixel(float3 position) {
    const float2 uv = (position.xy / -position.z - uv_to_ray.zw) / uv_to_ray.xy;
    return (uv - screen_to_uv.zw) / screen_to_uv.xy + 0.5;
}

// the game's own decode (LightSunSkyPS): octahedral, view space
float3 normal_at(int2 pixel) {
    float3 n;
    n.xy = normal_texture.Load(int3(pixel, 0)).xy * 2 - 1;
    n.z = 1 - abs(n.x) - abs(n.y);
    if (n.z < 0) {
        const float2 side = float2(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
        n.xy = side * (1 - abs(n.yx));
    }
    return normalize(n);
}

// world units from the camera where the occlusion starts to fade, and where it is gone
static const float FADE_START = 40;
static const float FADE_END = 80;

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

// 1 = open, 0 = fully occluded. As in Scalable Ambient Obscurance (McGuire, Mara, Luebke, HPG 2012), each sample
// looks up the point the screen really shows there, and that point hides this one by how steeply it rises above the
// surface, fading to nothing at `radius` in 3D. So a character standing two metres in front of the ground barely
// darkens it, where a plain depth test would draw a dark halo around it. (SAO divides by the squared distance
// instead of using the cosine; with this kernel's many close samples that went black in every crease.)
float occlusion_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy) * int(scale); // the screen pixel this texel stands for
    const float depth = depth_texture.Load(int3(pixel, 0));
    if (depth >= 1) {
        return 1; // sky
    }
    const float distance = linearize.x / (depth * linearize.y + linearize.z);
    const float3 here = view_position(pixel_to_uv(float2(pixel) + 0.5), distance);
    const float3 normal = normal_at(pixel);

    // interleaved gradient noise turns the kernel differently at each pixel; the blur evens it out
    const float noise = frac(52.9829189 * frac(dot(position.xy, float2(0.06711056, 0.00583715))));
    const float angle = noise * 6.2831853;
    const float3 turn = normalize(float3(cos(angle), sin(angle), noise * 2 - 1));

    uint2 size;
    depth_texture.GetDimensions(size.x, size.y);
    const float radius2 = radius * radius;
    float sum = 0;
    [unroll] for (int i = 0; i < 12; i++) {
        float3 offset = reflect(KERNEL[i], turn);
        if (dot(offset, normal) < 0) {
            offset = -offset;
        }
        const float2 sample_pixel = screen_pixel(here + offset * radius);
        if (any(sample_pixel < 0) || any(sample_pixel >= float2(size))) {
            continue;
        }
        const int2 at = int2(sample_pixel);
        const float sample_depth = depth_texture.Load(int3(at, 0));
        if (sample_depth >= 1) {
            continue; // sky hides nothing
        }
        const float sample_distance = linearize.x / (sample_depth * linearize.y + linearize.z);
        const float3 v = view_position(pixel_to_uv(float2(at) + 0.5), sample_distance) - here;
        const float vv = dot(v, v);
        const float vn = dot(v, normal);
        // how steeply the point rises above the surface (the cosine), fading to nothing at the radius
        sum += saturate((vn - bias) / (sqrt(vv) + 0.0001)) * saturate(1 - vv / radius2);
    }
    const float occlusion = sum / 12 * strength;
    // far away the depth buffer is too coarse for this (thin dark lines along distant ground): fade it out
    const float fade = saturate((distance - FADE_START) / (FADE_END - FADE_START));
    return lerp(saturate(1 - occlusion), 1, fade);
}

// depth-aware blur: neighbours at a very different distance (another object) count less
float blur(int2 texel, int2 step) {
    const int s = int(scale);
    const float centre = distance_at(texel * s);
    float total = 0;
    float weight = 0;
    [unroll] for (int i = -4; i <= 4; i++) {
        const int2 at = texel + step * i;
        const float difference = abs(distance_at(at * s) - centre) / max(centre, 0.001);
        const float w = exp(-i * i / 8.0) * saturate(1 - difference * 20);
        total += ao_texture.Load(int3(at, 0)) * w;
        weight += w;
    }
    return total / max(weight, 0.0001);
}

float blur_across_ps(float4 position : SV_Position) : SV_Target {
    return blur(int2(position.xy), int2(1, 0));
}

// the finished occlusion, into a texture of ours that later rounds of the same frame reuse
float blur_down_ps(float4 position : SV_Position) : SV_Target {
    return blur(int2(position.xy), int2(0, 1));
}

// half-size occlusion at a screen pixel: the four nearest texels, weighted as a bilinear filter would and by how
// close their depth is to the pixel's; if none is close (a thin edge), the one closest in depth
float upsample(int2 pixel) {
    const float centre = distance_at(pixel);
    const int2 base = pixel / 2;
    const int2 side = int2((pixel.x & 1) ? 1 : -1, (pixel.y & 1) ? 1 : -1);
    float total = 0;
    float weight = 0;
    float nearest = 1;
    float nearest_difference = 1e30;
    [unroll] for (int i = 0; i < 4; i++) {
        const int2 corner = int2(i & 1, i >> 1);
        const int2 at = max(base + corner * side, 0);
        const float difference = abs(distance_at(at * 2) - centre) / max(centre, 0.001);
        const float ao = ao_texture.Load(int3(at, 0));
        const float w = (corner.x ? 0.25 : 0.75) * (corner.y ? 0.25 : 0.75) * saturate(1 - difference * 20);
        total += ao * w;
        weight += w;
        if (difference < nearest_difference) {
            nearest_difference = difference;
            nearest = ao;
        }
    }
    return weight > 0.0001 ? total / weight : nearest;
}

// the finished occlusion (t2) out to the game at the screen's size: the blend state decides where it goes
// (multiplied into the G-buffer's ambient occlusion in alpha, or into the lit image's colour, or shown as it is)
float4 apply_ps(float4 position : SV_Position) : SV_Target {
    const int2 pixel = int2(position.xy);
    const float ao = scale > 1 ? upsample(pixel) : ao_texture.Load(int3(pixel, 0));
    return float4(ao, ao, ao, ao);
}
