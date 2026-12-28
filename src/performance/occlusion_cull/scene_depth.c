// scene_depth.c - see scene_depth.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "scene_depth.h"

#include "../../platform/d3d11/textures.h"
#include "../../platform/game/image.h"
#include "../../platform/game/renderer_layout.h"
#include "../../utils/fields.h"

/// From the renderer to its depth target, and to that one's view.
ID3D11Texture2D* wsmod_scene_depth_now() {
    const uint8_t* place = wsmod_game_image_rva_to_ptr(WSMOD_RENDERER_POINTER_RVA, sizeof(void*));
    const uint8_t* renderer = place ? wsmod_pointer_at(place) : nullptr;
    const uint8_t* target = renderer ? wsmod_pointer_at(renderer + WSMOD_RENDERER_DEPTH_TARGET) : nullptr;
    ID3D11View* view = target ? (ID3D11View*)wsmod_pointer_at(target + WSMOD_DEPTH_TARGET_VIEW) : nullptr;
    return wsmod_d3d11_view_texture(view, nullptr);
}
