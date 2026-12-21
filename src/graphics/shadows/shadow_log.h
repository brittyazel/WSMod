// shadow_log - the shadows' diagnostic, debug_log_shadow
//
// Every 10 seconds it reads back and logs the shadowed lighting's cb1 and cb0 (cb0 rows 10-12 turn view-space
// directions into world space) with what they mean, and the filter's and the character map's counts; every minute it
// catches the first draws that render the map (the game renders it before the lighting, so in a later frame) and logs
// their vertex shaders' constants (where the matrix that renders the map must be), depth bias and viewport. When the
// file wsmod\dump_shadow_draws is made, it logs every draw of the next shadow pass (the census), to find which draws
// are characters, and deletes the file. It also logs, once each, the pixel shaders that have the map bound without
// declaring a comparison sampler. Shaders are named by their DXBC checksum, noted as the game makes them.
//
// What it needs of the rest of the feature (the game's own state under the map pass, and which draws are
// characters') comes through WSModShadowLogHooks. Every call is on the thread that renders, with the game's immediate
// context, but two: wsmod_shadow_log_shader_made, on whichever thread makes the shader; and wsmod_shadow_log_on, read
// from any thread (as shaders and textures are made, and by draws recorded on other threads), a plain flag that only
// the thread that renders turns off.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_SHADOW_LOG_H
#define WSMOD_SHADOW_LOG_H

#include "../../platform/d3d11/constants.h"

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>

/// The game's own rasterizer state and first viewport for the draw into the map now bound (the feature's may be bound
/// in their place for the pass).
///
/// @param c            The immediate context, before the draw.
/// @param raster       Receives the game's rasterizer state's description, when it has one.
/// @param have_raster  Receives whether it has one (false: the default state).
/// @param viewport     Receives the game's first viewport.
typedef void WSModShadowLogGameMapState(ID3D11DeviceContext* c, D3D11_RASTERIZER_DESC* raster, bool* have_raster,
                                        D3D11_VIEWPORT* viewport);

/// Whether the draw into the map now bound is a character's (it is drawn into the character map too).
///
/// @param c  The immediate context, before the draw.
/// @return True if it is.
typedef bool WSModShadowLogIsCharacter(ID3D11DeviceContext* c);

/// What the diagnostic asks of the rest of the feature.
typedef struct {
    WSModShadowLogGameMapState* game_map_state;
    WSModShadowLogIsCharacter* is_character;
} WSModShadowLogHooks;

/// Call from the feature's apply, with debug_log_shadow on.
void wsmod_shadow_log_enable();

/// Whether debug_log_shadow is on: enabled, and nothing it needed failed (a failure turns it off, logged).
///
/// @return True if on.
[[nodiscard]] bool wsmod_shadow_log_on();

/// Call when the game makes its device.
///
/// @param device     The game's device.
/// @param context1   Its immediate context's ID3D11DeviceContext1, for constant buffers bound with an offset. May be
///                   nullptr.
/// @param constants  Reads the game's constants (d3d11/constants). May be nullptr: copied directly.
/// @param hooks      What it asks of the rest of the feature; kept.
void wsmod_shadow_log_device_made(ID3D11Device* device, ID3D11DeviceContext1* context1,
                                  WSModD3D11Constants* constants, const WSModShadowLogHooks* hooks);

/// When the game makes a shader (on any thread): notes its checksum, to name it in the log, if on.
///
/// @param shader    The shader made.
/// @param bytecode  Its DXBC bytecode.
/// @param size      Its size in bytes.
void wsmod_shadow_log_shader_made(ID3D11DeviceChild* shader, const void* bytecode, SIZE_T size);

/// When the game binds the map to render it: if the census's trigger file is there, deletes it and logs every draw of
/// this pass.
void wsmod_shadow_log_map_bound();

/// Before each of the game's draws: logs what has reached the CPU, and catches the draws into the map when armed.
///
/// @param c         The immediate context.
/// @param into_map  Whether the game's depth target now is the map.
void wsmod_shadow_log_before_draw(ID3D11DeviceContext* c, bool into_map);

/// At a lighting draw that reads the map: copies its cb1 and cb0 on the GPU, to be logged a few draws later, at most
/// every 10 seconds.
///
/// @param c       The immediate context, at the lighting draw.
/// @param shader  The draw's pixel shader, for the log (identity only).
/// @param map     The shadow map, for its size in the log. May be nullptr.
void wsmod_shadow_log_lighting(ID3D11DeviceContext* c, ID3D11PixelShader* shader, ID3D11Resource* map);

/// At a draw whose pixel shader is not marked as reading a shadow map: if the map is bound to it anyway, logs the
/// shader once (by checksum) and the slot. The refit zooms the map, so a shader that read it without the lookup the
/// refit corrects would see it wrong. A slot can also hold the map left over from an earlier draw without the shader
/// reading it: tools/frame_map.py names the shader, its disassembly says whether it does.
///
/// @param c       The immediate context.
/// @param shader  The draw's pixel shader. May be nullptr.
/// @param map     The shadow map. May be nullptr: nothing is checked.
void wsmod_shadow_log_other_reader(ID3D11DeviceContext* c, ID3D11PixelShader* shader, ID3D11Resource* map);

/// Counts characters' draws drawn into the character map, for the next log.
///
/// @param draws  How many.
void wsmod_shadow_log_characters_drawn(unsigned draws);

#endif
