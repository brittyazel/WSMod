// lighting.hlsl - the lighting feature's shaders: the game's last color pass (WorldPS) and the first step of its bloom
// (Downsample1_2PS#1) again, and the sky's
//
// In HDR the picture's bright colors are raised, and past white it is the same color times how bright the light was
// (past_white): hdr.hlsl makes light of that for the monitor.
//
// The light target is 16-bit float here, so what it holds can be brighter than 1. WorldPS works out the final picture
// from it: these do what the game's two variants do, and leave colors past white some of their hue. The result is
// still cut off at 1 as an 8-bit target did, since the picture goes into one of the light targets too and later passes
// blend onto it.
//
// Compiled ahead of time into lighting_shaders.h by tools/build_shaders.py.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "../../platform/game/picture_light.h"
#include "../../platform/game/shading.h"
#include "hdr_sizes.h"

// the light, the bloom, and (one variant) the color-grading table, in the game's slots
Texture2D<float4> light_texture : register(t0);
Texture2D<float4> bloom_texture : register(t1);
Texture3D<float4> grading_texture : register(t2);
Texture2D<float4> surfaces : register(t12); // the G-buffer's first picture: color, and how much of it is glow
SamplerState light_sampler : register(s0);
SamplerState bloom_sampler : register(s1);
SamplerState grading_sampler : register(s2);

// WorldPS's constants
cbuffer world : register(b0) {
    float gamma_power; // the last step: the color to this power
    float saturation;
    float contrast; // about contrast_middle
    float gain;
    float4 gray_tint; // rgb: what gray is, times the luminance
    float3 contrast_middle;
    float light_power; // the first step: the light to this power
};

// the feature's settings, laid out as WSModLightingConstants, in a slot none of the game's shaders use
cbuffer settings : register(b12) {
    float light_limit; // the light is cut off at this before the bloom is added
    float bloom_limit; // the brightest light the bloom is given, 1 to 4
    float sky_brightness; // what a sky as bright as white is multiplied by at this hour: 1 at night
    float keep_hue; // how much of its hue a color past white keeps, 0 to 1
    float hdr; // 1: the picture goes past white, for HDR; 0: it is cut off there
    float expand; // how many times as bright white is shown in HDR
    float expand_from; // what is darker than this stays as it is, in the picture's steps (white is 1)
    float glow; // how many times as bright what glows by itself is shown in HDR; 1: as it is; below 0: only that
    float halo; // how many times as bright the bloom is given it, with HDR and without; 1: as it is
    float3 unused;
};

// a color past white keeps some of its hue up to the first brightness, and has none of it left at the second
static const float WHITENING_START = 2.0;
static const float WHITENING_END = 8.0;
// the brightest light the bloom's 8-bit pictures can hold: their alpha is (brightness - 1) / 3
static const float BLOOM_MOST = 4.0;

// a bit of sky as bright as this to the eye gets none of sky_brightness, and from the second on all of it
static const float PALE_FROM = 0.2;
static const float PALE_FULL = 0.7;

// a surface's own glow counts from the first brightness on, and is whole from the second
static const float GLOW_FROM = 0.1;
static const float GLOW_WHOLE = 0.5;
static const float GLOW_HARDLY = 0.03; // so that a channel with next to none says nothing

// what the vertex shader (DefaultVS) hands on, in the order the game's has it
struct Input {
    float4 position : SV_Position;
    float4 color : COLOR;
    float2 uv : TEXCOORD;
};

// a color's brightest channel
//
// @param rgb  The color.
// @return It.
float brightest(float3 rgb) {
    return max(rgb.r, max(rgb.g, rgb.b));
}

// WorldPS up to its color-grading table
//
// Light below 0 is taken as 0, as an 8-bit target stored it. The game's power is of the light without its sign, which
// made dark pixels bright once float kept a sum that light draws had taken below 0.
//
// @param light  The light, from the light target.
// @param uv     Where on the screen.
// @return The color, not cut off.
float3 grade(float3 light, float2 uv) {
    float3 color = pow(clamp(light, 0, light_limit), light_power) + bloom_texture.Sample(bloom_sampler, uv).rgb;
    const float luminance = dot(color, float3(WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE));
    const float3 gray = luminance * gray_tint.rgb;
    color = (color - gray) * saturation + gray;
    color = (color - contrast_middle) * contrast + contrast_middle;
    return color * gain;
}

// a color past white brought back to it
//
// Each channel is cut off by itself: on ground lit past white the red is at its end, and the green and blue still tell
// one stone from the next, as in the game. All three scaled as one keep the hue, but with it everything that bright is
// one color: red ground in an evening's sun was a flat orange. keep_hue is how much of that is mixed in. The very
// brightest colors go to white.
//
// @param color  The graded color, not cut off.
// @return The color, its brightest channel at most 1.
float3 within_white(float3 color) {
    const float brightness = brightest(color);
    const float3 as_one = lerp(color / max(brightness, 1), 1, smoothstep(WHITENING_START, WHITENING_END, brightness));
    return lerp(min(color, 1), as_one, keep_hue);
}

// a color through the grading table, which is 16 texels a side: 0 and 1 are the middles of its end texels
//
// @param color  The color.
// @return What the table has for it.
float3 look_up(float3 color) {
    return grading_texture.Sample(grading_sampler, color * 0.9375 + 0.03125).rgb;
}

// the last step of WorldPS, cut off at 1 as an 8-bit target does
//
// @param color  The graded color.
// @param alpha  The light target's alpha, which WorldPS hands on.
// @return The pixel.
float4 finish(float3 color, float alpha) {
    return saturate(float4(pow(abs(color), gamma_power), alpha));
}

// the glow a surface has of its own, without any light; 0 if the surfaces are not bound
//
// @param pixel  The pixel.
// @return Its color.
float3 own_glow(int2 pixel) {
    const float4 surface = surfaces.Load(int3(pixel, 0));
    return surface.rgb * surface.a;
}

// the pixel of the surfaces at a place on the screen
//
// @param uv      The place. On the edge of two pixels rounding says which it is.
// @param before  How much further left and up to look, in pixels: half a one from such an edge is a pixel's middle.
// @return It.
int2 pixel_at(float2 uv, float before) {
    float2 size;
    surfaces.GetDimensions(size.x, size.y);
    return int2(uv * size - before);
}

// how much of a pixel glows by itself
//
// The mark is of the surface. What was drawn in front of it later, as grass or smoke, has another color: as far as less of
// the glow's is there, it counts less. By the brightest channel: blue neon is dark to the eye.
//
// @param light  The light, from the light target.
// @param own    The surface's own glow (own_glow).
// @return 0 to 1.
float glowing(float3 light, float3 own) {
    const float3 there = (light + GLOW_HARDLY) / (own + GLOW_HARDLY);
    const float seen = saturate(min(there.r, min(there.g, there.b)));
    return smoothstep(GLOW_FROM, GLOW_WHOLE, brightest(own)) * seen * seen;
}

// how much brighter a pixel is shown in HDR
//
// A day's sky is white to a quarter past it all over, and cut off at white it is one flat color: what was cut off is given
// back, each channel its own, which is the shading of clouds. What is far brighter goes to white and gets its brightness
// alone: in its own color the sun was a dull yellow.
//
// Below white too the brighter a color is the more it gets, up to expand_from nothing: with what is past white alone HDR
// could not be told from without. By the eye, not its brightest channel: orange ground has all of the red white has, and
// was raised as far as white clouds.
//
// @param graded   The graded color, not cut off.
// @param within   The same brought back to white.
// @param picture  The pixel without HDR.
// @param glowing  How much of it glows by itself.
// @return What the picture's channels are multiplied by.
float3 past_white(float3 graded, float3 within, float3 picture, float glowing) {
    const float shown = min(pow(max(brightest(graded), 1), gamma_power), WSMOD_HDR_MOST);
    const float3 cut_off = clamp(pow(max(graded, 0.0001) / max(within, 0.0001), gamma_power), 1, WSMOD_HDR_MOST);
    const float3 past = lerp(cut_off, shown, smoothstep(WSMOD_HDR_OWN_COLOR_TO, WSMOD_HDR_WHITE_FROM, shown));
    const float light = dot(pow(picture, WSMOD_PICTURE_POWER), float3(WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE));
    const float more = lerp(1, expand, smoothstep(expand_from, 1, pow(light, 1 / WSMOD_PICTURE_POWER)));
    return past * pow(max(more, lerp(1, glow, glowing)), 1 / WSMOD_PICTURE_POWER);
}

// Downsample1_2PS#1, the bloom's first step: the light at half size, its color up to 1 and what it is times that in
// the alpha. The game's keeps light up to 4; this up to bloom_limit (at 1 it gives what an 8-bit light target gave).
//
// What glows by itself is given to it brighter, and up to 4: the bloom's next step takes off what does not glow yet
// (BrightPassPS), and of a colored lamp, darker than white, hardly anything was left. A pixel here is four of the surfaces'.
//
// @param input  From the vertex shader.
// @return The pixel.
float4 bloom_ps(Input input) : SV_Target {
    float3 light = light_texture.Sample(light_sampler, input.uv).rgb;
    float limit = bloom_limit;
    [branch] if (halo > 1) {
        const int2 first = pixel_at(input.uv, 0.5); // input.uv is the corner the four meet at
        const float3 own = (own_glow(first) + own_glow(first + int2(1, 0)) + own_glow(first + int2(0, 1)) +
            own_glow(first + int2(1, 1))) / 4;
        const float share = glowing(light, own);
        light *= lerp(1, halo, share);
        limit = lerp(bloom_limit, BLOOM_MOST, share);
    }
    const float scale = min(max(brightest(light), 1), limit);
    return saturate(float4(light / scale, (scale - 1) / (BLOOM_MOST - 1)));
}

// SkyPS: the sky behind its clouds (#0), and the picture of it the haze takes its color from (#1)
//
// The game's sky is as bright as white by day, so nothing on it can be brighter: its clouds hardly show. The brighter
// it is to the eye, the more of sky_brightness it gets. Whether it is day is not told by that: it is in sky_brightness.
//
// @param position  Not used.
// @param color     The sky's color, and for #1 its alpha.
// @return The pixel.
float4 sky_haze_ps(float4 position : SV_Position, float4 color : COLOR) : SV_Target {
    const float3 sky = min(color.rgb, 1.5);
    const float pale = smoothstep(PALE_FROM, PALE_FULL, dot(sky, float3(WSMOD_EYE_RED, WSMOD_EYE_GREEN, WSMOD_EYE_BLUE)));
    return float4(sky * lerp(1, sky_brightness, pale), color.a);
}

// SkyPS#0, whose alpha is 0
//
// @param position  Not used.
// @param color     The sky's color.
// @return The pixel.
float4 sky_ps(float4 position : SV_Position, float4 color : COLOR) : SV_Target {
    return float4(sky_haze_ps(position, color).rgb, 0);
}

// WorldPS#0, without a grading table
//
// @param input  From the vertex shader.
// @return The pixel.
float4 world_ps(Input input) : SV_Target {
    [branch] if (glow < 0) {
        return float4(own_glow(pixel_at(input.uv, 0)), 1);
    }
    const float4 light = light_texture.Sample(light_sampler, input.uv);
    const float3 graded = grade(light.rgb, input.uv);
    const float3 within = within_white(graded);
    const float4 shown = finish(within, light.a);
    [branch] if (hdr == 0) {
        return shown;
    }
    float raised = 0;
    [branch] if (glow > 1) {
        raised = glowing(light.rgb, own_glow(pixel_at(input.uv, 0)));
    }
    return float4(shown.rgb * past_white(graded, within, shown.rgb, raised), shown.a);
}

// WorldPS#1, with a grading table
//
// @param input  From the vertex shader.
// @return The pixel.
float4 world_graded_ps(Input input) : SV_Target {
    [branch] if (glow < 0) {
        return float4(own_glow(pixel_at(input.uv, 0)), 1);
    }
    const float4 light = light_texture.Sample(light_sampler, input.uv);
    const float3 graded = grade(light.rgb, input.uv);
    const float3 within = within_white(graded);
    const float4 shown = finish(look_up(within), light.a);
    [branch] if (hdr == 0) {
        return shown;
    }
    float raised = 0;
    [branch] if (glow > 1) {
        raised = glowing(light.rgb, own_glow(pixel_at(input.uv, 0)));
    }
    return float4(shown.rgb * past_white(graded, within, shown.rgb, raised), shown.a);
}
