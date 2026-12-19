// frame_probe - a diagnostic that writes one rendered frame, pass by pass, to wsmod.log
//
// To change how the game renders (ambient occlusion, say) we first need to know what its frame is made of: which
// passes draw into which textures, in what order, at what size, and where the depth, the lighting, the fog, the
// transparent effects and the interface are drawn. This logs that.
//
// From the start it logs every render target and depth texture the game makes (number, size, format) and every
// shader (number and the checksum of its bytecode, which tools/frame_map.py turns into the shader's file name).
// Creating the file wsmod\capture_frame in the game folder then makes the next frame (or `frames` frames) be logged
// from one Present to the next: every draw with its shaders, targets, inputs, viewport, blending and depth state,
// draws of the same pass merged into one line, and every clear, copy and dispatch. With `detail`, each pass also
// gets the textures and samplers its first draw's pixel shader reads (size, format, mips; filter, anisotropy, LOD
// bias). The file is deleted when it is seen. Changes nothing about the game.
//
// How: hooks d3d11!D3D11CreateDevice and dxgi!CreateDXGIFactory/CreateDXGIFactory1; on the game's device the
// methods that make textures and shaders, on its immediate context the draw, clear, copy and dispatch methods, and on
// its swap chain Present, Present1 and ResizeBuffers.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_FRAME_PROBE_H
#define WSMOD_FRAME_PROBE_H

#include "../../core/feature.h"

/// The feature, for the list in registry.c.
extern const WSModFeature wsmod_frame_probe_feature;

#endif
