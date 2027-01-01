// last_frame.hlsl - half of the last frame mixed into this one (see last_frame.h)
//
// Compiled ahead of time into last_frame_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

cbuffer Mix : register(b0) { // laid out as Constants (last_frame.c)
    float4 rows[3]; // from a place on the screen now to that in the last frame (view_motion.h)
    float2 size; // in pixels
    float2 depth_of; // a depth is the first plus the second over the meters along the view
    float follows; // 1: the last frame is of use
    float nearness_of_far; // 1 / the meters that what has no depth is taken to be away
    float past_white; // 1: the picture goes past white, and is folded
    float unused;
};

Texture2D<float4> picture : register(t0);
Texture2D<float4> last : register(t1); // the alpha: whether something near was there, 0 to 1
Texture2D<float> world_depth : register(t2);
Texture2D<float4> drawn : register(t3); // the picture as the game drew it
SamplerState smooth_clamped : register(s0);

#include "fold.hlsl"

static const int2 AROUND[4] = {int2(0, -1), int2(-1, 0), int2(1, 0), int2(0, 1)};
static const int2 CORNERS[4] = {int2(-1, -1), int2(1, -1), int2(-1, 1), int2(1, 1)};
static const float KEPT = 0.5; // how much of the last frame is mixed in: more of it is little calmer, and blurs
// Far away whole things are smaller than a pixel. They are gone from one frame and there in the next, so more is kept,
// and what is kept may be a little off the colors around: held to those, what is gone now was forgotten at once. Not
// where something near was: that is no far thing which flickers, and left ghosts of the player's character behind it.
static const float KEPT_FAR = 0.65;
static const float SLACK_FAR = 0.08;
static const float NEAR_M = 60; // up to here a thing is near, ...
static const float FAR_M = 150; // ... and from here on far
static const float LEAST_MOVED = 0.5; // pixels: below that both places are as good

// The last frame between its pixels, without the blur that a plain mean of four adds in every frame: a cubic curve
// (Catmull-Rom), from nine smooth reads.
//
// at  The place, in pixels.
float3 last_at(float2 at) {
    const float2 middle = floor(at - 0.5) + 0.5;
    const float2 offset = at - middle;
    const float2 w0 = offset * (-0.5 + offset * (1 - 0.5 * offset));
    const float2 w1 = 1 + offset * offset * (-2.5 + 1.5 * offset);
    const float2 w2 = offset * (0.5 + offset * (2 - 1.5 * offset));
    const float2 w3 = offset * offset * (-0.5 + 0.5 * offset);
    const float2 w12 = w1 + w2;
    const float2 p0 = (middle - 1) / size;
    const float2 p12 = (middle + w2 / w12) / size;
    const float2 p3 = (middle + 2) / size;
    float3 sum = 0;
    sum += last.SampleLevel(smooth_clamped, float2(p0.x, p0.y), 0).rgb * w0.x * w0.y;
    sum += last.SampleLevel(smooth_clamped, float2(p12.x, p0.y), 0).rgb * w12.x * w0.y;
    sum += last.SampleLevel(smooth_clamped, float2(p3.x, p0.y), 0).rgb * w3.x * w0.y;
    sum += last.SampleLevel(smooth_clamped, float2(p0.x, p12.y), 0).rgb * w0.x * w12.y;
    sum += last.SampleLevel(smooth_clamped, float2(p12.x, p12.y), 0).rgb * w12.x * w12.y;
    sum += last.SampleLevel(smooth_clamped, float2(p3.x, p12.y), 0).rgb * w3.x * w12.y;
    sum += last.SampleLevel(smooth_clamped, float2(p0.x, p3.y), 0).rgb * w0.x * w3.y;
    sum += last.SampleLevel(smooth_clamped, float2(p12.x, p3.y), 0).rgb * w12.x * w3.y;
    sum += last.SampleLevel(smooth_clamped, float2(p3.x, p3.y), 0).rgb * w3.x * w3.y;
    return sum;
}

// How much two colors differ.
float apart(float3 first, float3 second) {
    const float3 off = abs(first - second);
    return off.r + off.g + off.b;
}

float4 last_frame_ps(float4 position : SV_Position) : SV_Target {
    const int3 at = int3(position.xy, 0);
    float3 now = picture.Load(at).rgb;
    float between_steps = 0;
    [branch] if (past_white > 0) {
        // folded, a step is a leap once it is unfolded: what lies between them goes into the mix, not onto it
        const float3 whole = folded(max(drawn.Load(at).rgb, 0));
        now += whole - in_steps(whole);
        between_steps = 0.5 / 255;
    }
    // the nearest thing here or beside: a thing's edge goes with it, not with what is behind
    float nearest = world_depth.Load(at);
    float3 around[4];
    float3 least = now;
    float3 most = now;
    for (int i = 0; i < 4; i++) {
        const int3 beside = int3(clamp(at.xy + AROUND[i], 0, int2(size) - 1), 0);
        const float3 corner = picture.Load(int3(clamp(at.xy + CORNERS[i], 0, int2(size) - 1), 0)).rgb;
        around[i] = picture.Load(beside).rgb;
        nearest = min(nearest, world_depth.Load(beside));
        least = min(least, min(around[i], corner));
        most = max(most, max(around[i], corner));
    }
    const float nearness = nearest < 1 ? (nearest - depth_of.x) / depth_of.y : nearness_of_far;
    const float2 place = position.xy / size * float2(2, -2) + float2(-1, 1);
    const float4 seen = float4(place, 1, nearness);
    const float along = dot(rows[2], seen);
    const float2 was = float2(dot(rows[0], seen), dot(rows[1], seen)) / along;
    const float2 from = (was * float2(0.5, -0.5) + 0.5) * size;
    const float near = smoothstep(1 / FAR_M, 1 / NEAR_M, nearness);
    [branch] if (follows <= 0 || along <= 0 || any(from < 0) || any(from > size)) {
        return float4(now, near);
    }
    const float far = 1 - near;
    float3 before;
    const float2 moved = from - position.xy;
    bool stayed = false;
    [branch] if (far < 1 && dot(moved, moved) > LEAST_MOVED * LEAST_MOVED) {
        // the player's character stays where it is on the screen: whichever place is more like this one. Not far away,
        // where nothing goes along and things flicker: there the wrong one was often more alike
        float with_camera = apart(now, last.SampleLevel(smooth_clamped, from / size, 0).rgb);
        float with_screen = apart(now, last.Load(at).rgb);
        for (int k = 0; k < 4; k++) {
            with_camera += apart(around[k], last.SampleLevel(smooth_clamped, (from + AROUND[k]) / size, 0).rgb);
            with_screen += apart(around[k], last.Load(int3(clamp(at.xy + AROUND[k], 0, int2(size) - 1), 0)).rgb);
        }
        stayed = with_screen < with_camera;
    }
    [branch] if (stayed) {
        before = last.Load(at).rgb;
    }
    else {
        before = last_at(from);
    }
    const float4 near_then = last.GatherAlpha(smooth_clamped, from / size);
    const float still_far = min(far, 1 - max(max(near_then.x, near_then.y), max(near_then.z, near_then.w)));
    const float slack = SLACK_FAR * still_far + between_steps;
    return float4(lerp(now, clamp(before, least - slack, most + slack), lerp(KEPT, KEPT_FAR, still_far)), near);
}
