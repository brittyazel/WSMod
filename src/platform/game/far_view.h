// far_view - lets features draw on the land behind the view distance
//
// One feature draws that land, late in the frame, over the finished light of the world. Right after, with its state
// still bound, it lets whoever wants to draw there too: they need its depth, the light, and the haze, which
// far_view.hlsl reads. Only on the thread that renders.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_GAME_FAR_VIEW_H
#define WSMOD_GAME_FAR_VIEW_H

#define COBJMACROS
#include <windows.h>
#include <d3d11.h>

#include <stdint.h>

/// How the far view is seen and lit: far_view.hlsl's cbuffer Far.
typedef struct {
    float sky[9][4];
    float sun[4];
    float to_sun[4];
    float light_axes[3][4];
    float middle[4];
    float haze[4];
    float to_picture[4];
    float to_clip[4][4];
    float eye[4];
    float axes[3][4];
    float view[4];
    float screen[4]; ///< 1 / its size; and where the detailed world starts to fade, and where it is gone.
    float glow[4]; ///< How bright what glows by itself is drawn: a WSModFarGlow.
    float clouds[4]; ///< Where their shadows are measured from, relative to the middle; and how dark they are at most.
    float clouds_way[4]; ///< The way to them, and how far along it they are (WSModClouds).
    float clouds_plane[4];
} WSModFarConstants;

/// The registers of far_view.hlsl, which none of the game's shaders use. Those from WSMOD_FAR_FREE_TEXTURES on are for
/// who draws there.
constexpr UINT WSMOD_FAR_CONSTANTS_SLOT = 11;
constexpr UINT WSMOD_FAR_SAMPLERS_SLOT = 14; ///< Two, which wrap around: one anisotropic, one smooth.
constexpr UINT WSMOD_FAR_CLOUDS_SLOT = 18; ///< The sky all around: its last channel is how much cloud is there.
constexpr UINT WSMOD_FAR_DEPTH_SLOT = 25; ///< The detailed world's.
constexpr UINT WSMOD_FAR_SKY_SLOT = 26;
constexpr UINT WSMOD_FAR_FREE_TEXTURES = 27;

/// What there is to draw on.
typedef struct {
    /// Bound on it: what far_view.hlsl reads, the light as the target, blended by the alpha, the land's depth, the
    /// viewport, and a triangle list without a layout.
    ID3D11DeviceContext* context;
    const uint8_t* scene; ///< The world's scene, for wsmod_scene_view_box_hidden.
    const WSModFarConstants* constants;
    ID3D11DepthStencilState* nearest; ///< Draws what is nearer than that depth, and writes its own; not bound yet.
    ID3D11DepthStencilState* same; ///< Draws what has that depth: only the nearest, once all have written theirs.
    ID3D11BlendState* over; ///< What is bound: by the alpha, over what is there.
    ID3D11BlendState* nothing; ///< Leaves the light as it is, to write depths alone.
} WSModFarView;

/// Draws there. The shaders, the index buffer, the depth state, and textures from WSMOD_FAR_FREE_TEXTURES on can be
/// changed; everything else is to be left as it is, and `over` bound again.
///
/// @param view  What there is.
typedef void WSModFarDraw(const WSModFarView* view);

/// How many can draw there.
constexpr size_t WSMOD_MOST_FAR_DRAWS = 4;

/// Call from a feature's apply to draw there.
///
/// @param draw  The function that does.
/// @return False if there are too many (logged).
[[nodiscard]] bool wsmod_far_view_draw_on(WSModFarDraw* draw);

/// Call once the land is drawn, to let the others draw.
///
/// @param view  What there is to draw on.
void wsmod_far_view_drawn(const WSModFarView* view);

#endif
