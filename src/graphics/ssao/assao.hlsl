// assao.hlsl - ASSAO, Intel's adaptive screen space ambient occlusion, at its high quality, for the ssao feature
//
// From https://github.com/GameTechDev/ASSAO (ASSAO.hlsl, 2016-09-07, by Filip Strugar), cut down to what its quality 2
// needs. Every pixel is worked out: the screen is dealt into four pictures of half its size, each with its own turn of
// the samples, which read faster than one, and apply_ps lays them together again.
//
// Changed for WSMod: distances and view rays come from the game's own lighting constants (see Camera); a sample has
// to rise above two normals, the G-buffer's (smooth, but with the textures' bumps in it) and the geometry's (flat over
// each triangle), as either alone showed bumps or triangles; edges come from the depth only; leaves and blades too far
// away to be told apart are left alone (loose_part); and what a pass needs is in a constant buffer that never changes.
//
// Compiled ahead of time into assao_shaders.h by tools/build_shaders.py.
//
// Copyright (c) 2016, Intel Corporation
// Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated
// documentation files (the "Software"), to deal in the Software without restriction, including without limitation
// the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to
// permit persons to whom the Software is furnished to do so, subject to the following conditions:
// The above copyright notice and this permission notice shall be included in all copies or substantial portions of
// the Software.
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO
// THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
// TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.
//
// SPDX-License-Identifier: MIT

// The game's lighting shaders (LightSunSkyPS) work out where each pixel is from three constants in their cb0, and the
// feature copies those here, so this code sees the camera exactly as the game's lighting does:
//   uv        = (pixel - 0.5) * screen_to_uv.xy + screen_to_uv.zw   (pixel = SV_Position.xy)
//   distance  = linearize.x / (depth * linearize.y + linearize.z)   (depth = the 0..1 value in the depth buffer)
//   view pos  = float3((uv * uv_to_ray.xy + uv_to_ray.zw) * distance, -distance)   (the camera looks down -z)
cbuffer Camera : register(b0) {
    float4 screen_to_uv;
    float4 uv_to_ray;
    float4 linearize;
};

cbuffer Picture : register(b1) {
    float2 pixel; // 1 / the screen's size
    float2 half_pixel; // 1 / the size of the four pictures
    int2 offset; // which of each 2x2 pixels this picture has
    float radius; // in meters
    float strength;
    float power;
    float most; // the most that is taken away
    float horizon; // how far above the surface something must rise, as a sine
    float detail; // the strength of the look at the pixels right beside
    float fade_multiply; // the fading out far away: distance * this + the next, 0 to 1
    float fade_add;
    float blunt; // how much is averaged over an edge
    float only_new; // 1: only what was not there in distances_before shows; 0: everything does
    float loose_multiply; // where loose_part counts, by the distance as in the fading out: 0 to 1
    float loose_add;
    float loose_least; // how rough the distances around a point may be, in meters ...
    float loose_most; // ... and how rough where nothing is taken away
    float edge; // a step in distance is an edge from this share of the distance
    float3 unused;
    float4 turns[5]; // 2x2 matrices: the samples' turn and scale
};

SamplerState point_clamp : register(s0);
SamplerState linear_clamp : register(s1);
SamplerState point_mirror : register(s2);

Texture2D<float> depth_texture : register(t0); // split_ps: the game's hardware depth
// smaller_ps: the four pictures' distances; look_ps: the one's, in all its sizes
Texture2D<float> distances_0 : register(t0);
Texture2D<float> distances_1 : register(t1);
Texture2D<float> distances_2 : register(t2);
Texture2D<float> distances_3 : register(t3);
Texture2D<float4> normals : register(t1); // look_ps: the G-buffer's, in .xy
Texture2D<float> distances_before : register(t3); // look_ps, with only_new: the picture's, without the plants
Texture2D<float2> looked : register(t2); // blur_ps: look_ps's result
Texture2DArray<float2> pictures : register(t4); // apply_ps: the four

#define TAPS 12 // each read twice, mirrored
#define HALO_LESS 0.6 // how much less something far in front counts
#define SMALLER_FROM -4.3 // how far out the smaller sizes are read

// progressive poisson-like pattern: x, y; the weight; log2 of the length
static const float4 PATTERN[TAPS] = {
    float4(0.78488064, 0.56661671, 1.500000, -0.126083),
    float4(0.26022232, -0.29575172, 1.500000, -1.064030),
    float4(0.10459357, 0.08372527, 1.110000, -2.730563),
    float4(-0.68286800, 0.04963045, 1.090000, -0.498827),
    float4(-0.13570161, -0.64190155, 1.250000, -0.532765),
    float4(-0.26193795, -0.08205118, 0.670000, -1.783245),
    float4(-0.61177456, 0.66664219, 0.710000, -0.044234),
    float4(0.43675563, 0.25119025, 0.610000, -1.167283),
    float4(0.07884444, 0.86618668, 0.640000, -0.459002),
    float4(-0.12790935, -0.29869005, 0.600000, -1.729424),
    float4(-0.04031125, 0.02413622, 0.600000, -4.792042),
    float4(0.16201244, -0.52851415, 0.790000, -1.067055)
};

// what a pixel's center looks along: (uv * RAY_MULTIPLY + RAY_ADD, 1), y as the game has it, z away from the camera
static const float2 RAY_SCALE = screen_to_uv.xy * uv_to_ray.xy;
static const float2 RAY_MULTIPLY = RAY_SCALE / pixel;
static const float2 RAY_ADD = (screen_to_uv.zw - 0.5 * screen_to_uv.xy) * uv_to_ray.xy + uv_to_ray.zw;

// The distance from the camera at a depth. In game the terms are 307.2, -3071.9, and 3072 (near 0.1, far 3072), so the
// game's depth * y + z takes two numbers near 3072 from each other far away and keeps only the last bits of their
// difference. Here it is (y + z) + y * (depth - 1): both sums are exact (Sterbenz), and `precise` keeps fxc from
// folding them back.
float distance_from(float depth) {
    precise const float denominator = (linearize.y + linearize.z) + linearize.y * (depth - 1);
    return linearize.x / denominator;
}

float3 view_position(float2 uv, float distance) {
    return float3((uv * RAY_MULTIPLY + RAY_ADD) * distance, distance);
}

struct Four {
    float first : SV_Target0;
    float second : SV_Target1;
    float third : SV_Target2;
    float fourth : SV_Target3;
};

// the screen's distances dealt into the four pictures
Four split_ps(float4 position : SV_Position) {
    const int3 at = int3(int2(position.xy) * 2, 0);
    Four four;
    four.first = distance_from(depth_texture.Load(at, int2(0, 0)));
    four.second = distance_from(depth_texture.Load(at, int2(1, 0)));
    four.third = distance_from(depth_texture.Load(at, int2(0, 1)));
    four.fourth = distance_from(depth_texture.Load(at, int2(1, 1)));
    return four;
}

// how the radius shrinks close to the camera, and what a squared length is multiplied by for the falloff
void radius_at(float distance, out float here, out float falloff) {
    const float tan_half = 0.5 * abs(RAY_MULTIPLY.y);
    here = radius * (saturate(distance * tan_half / (radius * 1.2)) * 0.8 + 0.2);
    falloff = -1 / (here * here);
}

float smaller(float4 distances) {
    const float closest = min(min(distances.x, distances.y), min(distances.z, distances.w));
    float here;
    float falloff;
    radius_at(closest, here, falloff);
    const float4 behind = distances - closest;
    const float4 weights = saturate(behind * behind * falloff + 1);
    return dot(weights, distances) / dot(weights, 1);
}

float4 four_of(Texture2D<float> from, int2 at) {
    return float4(from.Load(int3(at, 0)), from.Load(int3(at + int2(1, 0), 0)), from.Load(int3(at + int2(0, 1), 0)),
                  from.Load(int3(at + int2(1, 1), 0)));
}

// the four pictures' distances at half the size before
Four smaller_ps(float4 position : SV_Position) {
    const int2 at = int2(position.xy) * 2;
    Four four;
    four.first = smaller(four_of(distances_0, at));
    four.second = smaller(four_of(distances_1, at));
    four.third = smaller(four_of(distances_2, at));
    four.fourth = smaller(four_of(distances_3, at));
    return four;
}

float4 edges_at(float center, float4 beside) {
    const float4 step = beside - center;
    return saturate(1.3 - min(abs(step), abs(step + step.yxwz)) / (center * edge));
}

float pack_edges(float4 edges) {
    return dot(round(saturate(edges) * 3.05), float4(64, 16, 4, 1) / 255.0);
}

float4 unpack_edges(float packed) {
    const uint bits = (uint)(packed * 255.5);
    return saturate(float4((bits >> 6) & 3, (bits >> 4) & 3, (bits >> 2) & 3, bits & 3) / 3.0 + blunt);
}

// the normal the game lights a pixel with, where it is near the geometry's (that of leaves is made up)
float3 smooth_normal(int2 at, float3 flat) {
    const float2 folded = normals.Load(int3(at, 0)).xy * 2 - 1;
    const float up = 1 - abs(folded.x) - abs(folded.y);
    float2 across = folded;
    [flatten]
    if (up < 0) {
        across = (folded >= 0 ? 1 : -1) * (1 - abs(folded.yx));
    }
    const float3 smoothed = normalize(float3(across, -up)); // z away from the camera here
    return normalize(lerp(flat, smoothed, smoothstep(0.5, 0.8, dot(flat, smoothed))));
}

// how much something at `to` from the point hides: by how far it rises above both normals' planes, and how near it is
float hides(float3 smoothed, float3 flat, float3 to, float falloff) {
    const float squared = dot(to, to);
    const float rises = min(dot(smoothed, to), dot(flat, to)) / sqrt(max(squared, 1e-8));
    return max(0, rises - horizon) * max(0, squared * falloff + 1);
}

void tap(float2 uv, float size, float weight, float3 here, float3 smoothed, float3 flat, float falloff,
         inout float hidden, inout float total) {
    const float3 to = view_position(uv, distances_0.SampleLevel(point_clamp, uv, size)) - here;
    const float in_front = saturate(2 - max(0, -to.z) / radius);
    const float counts = (HALO_LESS * in_front + (1 - HALO_LESS)) * weight;
    hidden += hides(smoothed, flat, to, falloff) * counts;
    total += counts;
}

// How far off a straight line three distances in a row are, for four such rows, in meters: 0 on any flat surface,
// however it lies, as 1 / distance runs straight over it. A step to something far behind counts as half a meter.
float4 off_line(float4 before, float4 here, float4 after, float square) {
    return min(abs(before + after - 2 * here) * square, 0.5);
}

// How much of a point's surroundings is loose leaves or blades, seen from too far to tell them apart. Their distances
// jump both across and up the screen. A wall, a corner, and a wall's foot run straight at least one of the two ways.
float loose_part(float2 at, float center) {
    const float far = saturate(center * loose_multiply + loose_add);
    [branch] if (far <= 0) {
        return 0;
    }
    // 4x4 texels, as each row's distances from left to right
    const float4 upper_left = distances_0.GatherRed(point_mirror, at * half_pixel);
    const float4 upper_right = distances_0.GatherRed(point_mirror, at * half_pixel, int2(2, 0));
    const float4 lower_left = distances_0.GatherRed(point_mirror, at * half_pixel, int2(0, 2));
    const float4 lower_right = distances_0.GatherRed(point_mirror, at * half_pixel, int2(2, 2));
    const float4 rows[4] = {1 / float4(upper_left.wz, upper_right.wz), 1 / float4(upper_left.xy, upper_right.xy),
                            1 / float4(lower_left.wz, lower_right.wz), 1 / float4(lower_left.xy, lower_right.xy)};
    const float square = center * center;
    const float up = dot(off_line(rows[0], rows[1], rows[2], square) + off_line(rows[1], rows[2], rows[3], square),
                         0.125);
    const float4x4 columns = transpose(float4x4(rows[0], rows[1], rows[2], rows[3]));
    const float across = dot(off_line(columns[0], columns[1], columns[2], square)
                             + off_line(columns[1], columns[2], columns[3], square), 0.125);
    return smoothstep(loose_least, loose_most, min(up, across)) * far;
}

// one picture's occlusion (x, 1 = open) and its edges (y)
float2 look_ps(float4 position : SV_Position) : SV_Target {
    const float2 at = trunc(position.xy);
    const float4 upper = distances_0.GatherRed(point_mirror, at * half_pixel);
    const float4 lower = distances_0.GatherRed(point_mirror, at * half_pixel, int2(1, 1));
    const float center = upper.y;
    const float4 beside = float4(upper.x, lower.z, upper.z, lower.x); // left, right, above, below
    const float fade = saturate(center * fade_multiply + fade_add);
    const float4 edges = edges_at(center, beside);
    float4 averaged = edges; // over which of them blur_ps and apply_ps average
    [branch] if (only_new > 0) {
        // what is not worked out must not be averaged into what is
        const float4 upper_before = distances_before.GatherRed(point_mirror, at * half_pixel);
        const float4 lower_before = distances_before.GatherRed(point_mirror, at * half_pixel, int2(1, 1));
        if (upper_before.y == center) {
            return float2(1, 0);
        }
        const float4 before = float4(upper_before.x, lower_before.z, upper_before.z, lower_before.x);
        averaged = before == beside ? 0 : edges;
    }
    [branch] if (fade <= 0) {
        return float2(1, pack_edges(averaged));
    }
    const float2 uv = at * 2 * pixel + 0.5 * pixel; // as ASSAO has it, for all four: their offset is under a pixel
    float3 here = view_position(uv, center);
    const float2 texel_m = here.z * RAY_MULTIPLY * 2 * pixel;

    // the four beside it, as steps from the point; the geometry's normal from the nearer in depth on each axis
    const float3 ray = float3(here.xy / here.z, 1);
    const float3 left = float3(-texel_m.x, 0, 0) + ray * (beside.x - center);
    const float3 right = float3(texel_m.x, 0, 0) + ray * (beside.y - center);
    const float3 above = float3(0, -texel_m.y, 0) + ray * (beside.z - center);
    const float3 below = float3(0, texel_m.y, 0) + ray * (beside.w - center);
    const float3 across = abs(left.z) < abs(right.z) ? -left : right;
    const float3 along = abs(above.z) < abs(below.z) ? -above : below;
    float3 flat = normalize(cross(across, along));
    flat = dot(flat, here) > 0 ? -flat : flat;
    const float3 smoothed = smooth_normal(int2(at) * 2 + offset, flat);

    float radius_here;
    float falloff;
    radius_at(length(here), radius_here, falloff);
    const float reach = 0.85 * radius_here / abs(texel_m.x); // in texels
    const float4 turn = turns[uint(at.y * 2 + at.x) % 5] * reach;
    here *= 0.9992; // off the surface, against the distances' rounding

    const float nearer = 4 * falloff; // for the four beside it
    const float4 close_by = float4(hides(smoothed, flat, left, nearer), hides(smoothed, flat, right, nearer),
                                   hides(smoothed, flat, above, nearer), hides(smoothed, flat, below, nearer));
    float hidden = detail * dot(close_by, edges);
    float total = 0;
    const float size = log2(reach) + SMALLER_FROM;
    for (int i = 0; i < TAPS; i++) {
        const float4 one = PATTERN[i];
        const float2 to = round(float2(dot(turn.xy, one.xy), dot(turn.zw, one.xy)));
        tap(uv + to * 2 * pixel, one.w + size, one.z, here, smoothed, flat, falloff, hidden, total);
        tap(uv - to * 2 * pixel, one.w + size, one.z, here, smoothed, flat, falloff, hidden, total);
    }
    hidden = min(strength * hidden / total, most) * fade * (1 - loose_part(at, center));
    // a point with edges on both sides has too little of its own surface around it
    hidden *= saturate(1 - saturate((1 - edges.x - edges.y) * 0.35) - saturate((1 - edges.z - edges.w) * 0.35));
    return float2(pow(saturate(1 - hidden), power), pack_edges(averaged));
}

// one picture averaged with the texels beside, not over its edges
float2 blur_ps(float4 position : SV_Position) : SV_Target {
    const float2 center_uv = position.xy * half_pixel;
    const float packed = looked.Load(int3(position.xy, 0)).y;
    const float4 edges = unpack_edges(packed);
    const float4 upper = looked.GatherRed(point_mirror, center_uv - half_pixel * 0.5);
    const float4 lower = looked.GatherRed(point_mirror, center_uv + half_pixel * 0.5);
    const float sum = upper.y * 0.5 + dot(float4(upper.x, lower.z, upper.z, lower.x), edges);
    return float2(sum / (0.5 + dot(edges, 1)), packed);
}

// the four pictures laid together at the screen's size, each pixel averaged with the ones beside it
float4 apply_ps(float4 position : SV_Position) : SV_Target {
    const int2 at = int2(position.xy);
    const int2 odd = at & 1;
    const float2 own = pictures.Load(int4(at / 2, odd.x + odd.y * 2, 0));
    const float4 edges = unpack_edges(own.y);
    const float2 part = float2(odd);
    const float2 push = float2(edges.y - edges.x, edges.w - edges.z); // away from an edge
    const float2 to_uv = 0.5 * half_pixel;
    const float2 uv_h = (position.xy + float2(part.x + push.x - 0.5, 0.5 - part.y)) * to_uv;
    const float2 uv_v = (position.xy + float2(0.5 - part.x, part.y - 0.5 + push.y)) * to_uv;
    const float2 uv_d = (position.xy + part - 0.5 + push) * to_uv;
    const float beside = pictures.SampleLevel(linear_clamp, float3(uv_h, (1 - odd.x) + odd.y * 2), 0).x;
    const float above = pictures.SampleLevel(linear_clamp, float3(uv_v, odd.x + (1 - odd.y) * 2), 0).x;
    const float across = pictures.SampleLevel(linear_clamp, float3(uv_d, (1 - odd.x) + (1 - odd.y) * 2), 0).x;
    float4 weights;
    weights.x = 1;
    weights.y = (edges.x + edges.y) * 0.5;
    weights.z = (edges.z + edges.w) * 0.5;
    weights.w = (weights.y + weights.z) * 0.5;
    const float ao = dot(float4(own.x, beside, above, across), weights) / dot(weights, 1);
    return ao;
}
