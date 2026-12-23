// shadow_filter - the shadows' own filter for the sun's shadow, put into the game's shadowed lighting
//
// The game's shadowed lighting takes its shadow as lerp(its 3x3 lookup, G-buffer t2.z, fade) and leaves the lookup
// out once the fade reaches 1; t2.z is read for nothing else. At a lighting draw that reads the hardware depth and
// covers the whole target, filter_ps (shadow_filter.hlsl) works the shadow out our way, with the game's fade toward
// t2.z, into a texture of ours; compose_ps writes it into the blue channel of a copy of the G-buffer texture; and the
// draw gets that copy as t2, and the cb1 copy whose fade leaves the game's lookup out. The G-buffer is not touched,
// so ssao's alpha in it, written before (ssao listens first), comes along in the copy.
//
// The shadow is worked out again for each new shadow map, and when one of the game's draws may change the scene: one
// that writes depth (the depth texture bound writable and a depth-stencil state that writes it; the game also binds
// it writable for its light volumes' stencil, which writes no depth) or draws into the G-buffer texture. The copy,
// whenever anything binds the G-buffer texture as a target (ssao does, to write its alpha), or the shadow is new.
// Every call is on the thread that renders, with the game's immediate context.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_FILTER_H
#define WSMOD_SHADOW_FILTER_H

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// One of the maps of what is around the player, for the filter.
typedef struct {
    ID3D11ShaderResourceView* view; ///< The map; nullptr: none for this draw.
    float window[4]; ///< Its uv from the game's map's: uv * [0] + ([1], [2]) (a window around the player); and how much
                     ///< of it fades in over each unit of that uv from its sides.
    float depth[2]; ///< Its depth from the game's map's: depth * [0] + [1].
    float size_m; ///< How much ground it spans.
    float used[4]; ///< Nothing is in it but from uv [0], [1] to [2], [3].
    unsigned drawing; ///< Another number each time it is drawn.
} WSModShadowFilterMap;

/// The two of them.
typedef struct {
    WSModShadowFilterMap characters; ///< Bound as t11: the characters nearest the player.
    WSModShadowFilterMap scenery; ///< Bound as t12: the scenery, and the characters farther off.
} WSModShadowFilterMaps;

/// How many times the filter ran since the last wsmod_shadow_filter_take_counts.
typedef struct {
    unsigned draws; ///< Lighting draws given the filter's shadow.
    unsigned shadows; ///< Shadows worked out.
    unsigned copies; ///< Copies of the G-buffer texture made.
} WSModShadowFilterCounts;

/// Call when the game makes its device.
///
/// @param device    The game's device.
/// @param context1  Its immediate context's ID3D11DeviceContext1, for constant buffers bound with an offset. May be
///                  nullptr.
/// @param ambient   How much of the sky's light a shadow takes away (shadow_darkness_percent / 100).
void wsmod_shadow_filter_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1, float ambient);

/// Makes the filter's shaders, settings buffer and states the first time.
///
/// @return False if any of them failed, now or before (logged then): the game's own filter stays.
[[nodiscard]] bool wsmod_shadow_filter_ready();

/// At a lighting draw that reads the map, once the refit's rows are made: if it reads the hardware depth and lights
/// the whole target, works the shadow out (as needed) and gives the draw the G-buffer copy that holds it, as its t2.
///
/// @param c           The immediate context, at the lighting draw.
/// @param depth       The draw's hardware depth (its t3, if it is a depth texture). May be nullptr: not filtered.
/// @param rows        The refit's copy of the lighting's cb1, bound to the filter's passes.
/// @param maps        The maps of what is around the player.
/// @return True if the draw now reads our shadow: it must get the refit's unshadowed rows as its cb1, and
///         wsmod_shadow_filter_after_draw must follow it.
[[nodiscard]] bool wsmod_shadow_filter_draw(ID3D11DeviceContext* c, ID3D11ShaderResourceView* depth,
                                            ID3D11Buffer* rows, const WSModShadowFilterMaps* maps);

/// Whether the filter works the sun's shadow out in these frames: only it reads the character map, so without it the
/// characters must stay in the game's.
///
/// @return True if wsmod_shadow_filter_draw did its work within the last second.
[[nodiscard]] bool wsmod_shadow_filter_works();

/// After each of the game's draws: puts the game's t2 back, if wsmod_shadow_filter_draw changed it.
///
/// @param c  The immediate context.
void wsmod_shadow_filter_after_draw(ID3D11DeviceContext* c);

/// When anything sets render targets: notes whether the game's draws now write the scene's depth or the G-buffer
/// texture, and makes the copy stale if the G-buffer texture is bound (ssao writes its alpha this way).
///
/// @param count    How many render targets.
/// @param targets  The render targets. May be nullptr.
/// @param depth    The depth target. May be nullptr.
void wsmod_shadow_filter_targets_set(UINT count, ID3D11RenderTargetView* const* targets,
                                     ID3D11DepthStencilView* depth);

/// Whether the filter's own passes are running: the targets they set are not the game's.
///
/// @return True during the passes.
[[nodiscard]] bool wsmod_shadow_filter_in_passes();

/// Before each of the game's draws (and after recorded ones are played back): the shadow is stale if the draw may
/// change the scene.
///
/// @param c  The immediate context.
void wsmod_shadow_filter_draw_seen(ID3D11DeviceContext* c);

/// When the game binds the shadow map to render it: the shadow is worked out again.
void wsmod_shadow_filter_map_new();

/// At the end of each frame (before Present): the shadow and copy are worked out again for the next frame, even if no
/// draw into the scene was seen, so a lighting draw never reads an earlier frame's.
void wsmod_shadow_filter_frame_end();

/// The depth that means nothing there, for the game's comparison (the far end): what the character map is cleared to.
///
/// @return 1, or 0 once the game's sampler is seen to pass for greater depths.
[[nodiscard]] float wsmod_shadow_filter_far_depth();

/// How many times the filter ran since the last call, for debug_log_shadow; the counts start again.
///
/// @return The counts.
[[nodiscard]] WSModShadowFilterCounts wsmod_shadow_filter_take_counts();

#endif
