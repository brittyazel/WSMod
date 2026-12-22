// hooks - one set of hooks on the game's Direct3D 11 device and its swap chain, shared by the features that need them
//
// MinHook cannot hook a function twice, so features that watch or change the game's rendering cannot each hook D3D11
// for themselves. They register a listener here instead; the first listener hooks D3D11CreateDevice, and when the game
// makes its device, its CreatePixelShader, CreateVertexShader and CreateTexture2D, the immediate context's four draw
// calls and its two OMSetRenderTargets calls are hooked once and each listener is told about them. If the game replaces
// that device by another, the listeners are told so and nothing more: the features stay off until the game restarts.
//
// Two more sets are hooked only when a listener asks for them (has one of their callbacks), so the others do not pay
// for them: the immediate context's Dispatch, clears and copies (when the device is made), and the DXGI factory, so
// that the game's swap chain's Present, Present1 and ResizeBuffers are hooked when the game makes it.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#ifndef WSMOD_D3D11_HOOKS_H
#define WSMOD_D3D11_HOOKS_H

/// The most deferred contexts wsmod_d3d11_watch_deferred watches: a recording on any other gets no listener session.
/// A listener that keeps something per recording of one playback needs room for this many (parallel_draws makes one
/// deferred context per recorder, at most 32).
#define WSMOD_D3D11_MAX_WATCHED_DEFERRED 64

#define COBJMACROS
#include <windows.h>
#include <d3d11_1.h>


/// Which of the context's draw calls a draw is.
typedef enum {
    WSMOD_D3D11_DRAW,
    WSMOD_D3D11_DRAW_INDEXED,
    WSMOD_D3D11_DRAW_INSTANCED,
    WSMOD_D3D11_DRAW_INDEXED_INSTANCED,
} WSModD3D11DrawKind;

/// One of the game's draws: the call and its arguments (those the call does not take are 0; `instances` is 1).
typedef struct {
    WSModD3D11DrawKind kind;
    UINT count; // vertices, or indices
    UINT instances;
    UINT first; // the first vertex, or index
    INT base; // added to each index
    UINT first_instance;
} WSModD3D11Draw;

/// Which of the context's copy calls a copy is.
typedef enum {
    WSMOD_D3D11_COPY_RESOURCE, // CopyResource: one whole resource into another
    WSMOD_D3D11_COPY_REGION, // CopySubresourceRegion: a box of one subresource into another
    WSMOD_D3D11_RESOLVE, // ResolveSubresource: a multisampled subresource into a single-sampled one
} WSModD3D11CopyKind;

/// What a feature is told. Any callback may be nullptr. before_draw, after_draw and before_set_targets run on the
/// thread that renders.
typedef struct {
    /// The game made its device, and every hook is in place. `immediate` is the context the draws are watched on.
    void (*device_made)(ID3D11Device* device, ID3D11DeviceContext* immediate);
    /// The game made another device in place of that one (a display error, or its window moved to a monitor of another
    /// graphics card). The listener is told nothing more after this, and must not use the old context again. Only a
    /// listener that uses it outside these callbacks (from a hook of its own) needs this one. On the thread that makes
    /// the device, between frames.
    void (*device_lost)();
    /// The game made a pixel shader (`shader` is the game's; a listener that keeps it takes its own reference).
    /// Can be called on any thread.
    void (*pixel_shader_made)(ID3D11Device* device, const void* bytecode, SIZE_T size, ID3D11PixelShader* shader);
    /// The game made a vertex shader, as pixel_shader_made. Can be called on any thread.
    void (*vertex_shader_made)(ID3D11Device* device, const void* bytecode, SIZE_T size, ID3D11VertexShader* shader);
    /// The game is making a 2D texture as `desc` (a copy, which the listener may change) from the data `initial` (one
    /// entry per mip level and array slice; nullptr if none). May return other data to make it from instead (the first
    /// listener that returns some wins; it must stay valid for as long as the process runs), or nullptr. If the texture
    /// cannot be made as changed, it is made as the game asked. Can be called on any thread.
    const D3D11_SUBRESOURCE_DATA* (*texture_making)(D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* initial);
    /// A 2D texture was made, as `desc` says (with texture_making's changes, if it could be made with them). Can be
    /// called on any thread.
    void (*texture_made)(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc, ID3D11Texture2D* texture);
    /// Before each of the game's draws on the immediate context. May return a pixel shader to draw with in place of
    /// the game's for this one draw (the first listener that returns one wins), or nullptr. A predicate the game set is
    /// off the context meanwhile, so the listener's own draws, dispatches and copies always run.
    ID3D11PixelShader* (*before_draw)(ID3D11DeviceContext* context);
    /// After each of the game's draws on the immediate context: to put back what before_draw changed. The game's
    /// predicate is set, so a draw made again here is skipped when the game's was.
    void (*after_draw)(ID3D11DeviceContext* context);
    /// Before the game sets render targets on the immediate context (both OMSetRenderTargets calls).
    /// `count` can be D3D11_KEEP_RENDER_TARGETS_AND_DEPTH_STENCIL.
    void (*before_set_targets)(ID3D11DeviceContext* context, UINT count, ID3D11RenderTargetView* const* targets,
                               ID3D11DepthStencilView* depth);
    /// Before the game's Dispatch on the immediate context: `x` by `y` by `z` thread groups. Like the three callbacks
    /// after it, only for the game's own calls (made from its code, not WSMod's), and not while command lists of
    /// recorded draws are played back. Asking for any of the four hooks those calls.
    void (*before_dispatch)(ID3D11DeviceContext* context, UINT x, UINT y, UINT z);
    /// Before the game's ClearRenderTargetView on the immediate context, as before_dispatch.
    void (*before_clear_target)(ID3D11DeviceContext* context, ID3D11RenderTargetView* target, const FLOAT color[4]);
    /// Before the game's ClearDepthStencilView on the immediate context, as before_dispatch. `flags` holds
    /// D3D11_CLEAR_DEPTH and/or D3D11_CLEAR_STENCIL: which of `depth` and `stencil` are written.
    void (*before_clear_depth)(ID3D11DeviceContext* context, ID3D11DepthStencilView* target, UINT flags, FLOAT depth,
                               UINT8 stencil);
    /// Before any ClearDepthStencilView on the immediate context, WSMod's own too: true to leave it out, so the target
    /// keeps what it holds. Asking for it hooks the same calls.
    bool (*leave_out_clear_depth)(ID3D11DeviceContext* context, ID3D11DepthStencilView* target);
    /// Before the game's CopyResource, CopySubresourceRegion or ResolveSubresource on the immediate context (`kind`
    /// says which), from `from` into `to`, as before_dispatch.
    void (*before_copy)(ID3D11DeviceContext* context, WSModD3D11CopyKind kind, ID3D11Resource* to,
                        ID3D11Resource* from);
    /// The game made its swap chain, or changed its buffers (ResizeBuffers): its back buffer is a new texture. Asking
    /// for this or before_present hooks the DXGI factory (when the listener registers) and the swap chain.
    void (*swap_chain_buffers)(IDXGISwapChain* swap_chain);
    /// Before the game shows a frame: once for each, whether it calls Present or Present1 (or one through the other,
    /// as DXVK's Present does). On the thread that renders.
    void (*before_present)(IDXGISwapChain* swap_chain);
    /// On the thread that renders, before the game's draws are recorded on other threads (parallel_draws), once for
    /// all of them: false to have them drawn on the immediate context as before (as while the listener captures a
    /// pass of its own).
    bool (*recording_allowed)(ID3D11DeviceContext* immediate);
    /// On the thread that renders, once for each deferred context before its thread records on it (it starts with the
    /// immediate context's state): the listener's state for that recording, started from what it keeps for the
    /// immediate context now, or nullptr. before_recorded_draw is given it; recording_end frees it.
    void* (*recording_begin)(ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred);
    /// On the thread that renders, after that recording was played back on the immediate context.
    void (*recording_end)(ID3D11DeviceContext* immediate, void* session);
    /// Before each draw on a deferred context given to wsmod_d3d11_watch_deferred: the game's draws that are
    /// recorded on other threads (parallel_draws). `session` is what recording_begin returned for the context. May
    /// return a pixel shader to draw with in place of the game's for this one draw (the first listener that returns
    /// one wins), or nullptr. It is called on several threads at once (each with its own session), so what else it
    /// reads must not change meanwhile. `draw` is the draw's call and arguments. These draws are never passed to
    /// before_draw or after_draw.
    ID3D11PixelShader* (*before_recorded_draw)(ID3D11DeviceContext* context, void* session,
                                               const WSModD3D11Draw* draw);
    /// After each such draw, on the thread that records it (for a listener that draws it again: wsmod_d3d11_redraw
    /// and wsmod_d3d11_set_targets work on the deferred context).
    void (*after_recorded_draw)(ID3D11DeviceContext* context, void* session, const WSModD3D11Draw* draw);
    /// Before command lists of recorded draws are played back on the immediate context (wsmod_d3d11_playing_back), on
    /// the thread that renders, once for all of them: their recording is over (what before_recorded_draw noted in
    /// each session can be read), and what the listener puts on the immediate context now comes just before them (a
    /// GPU timestamp, say).
    void (*before_played_back)(ID3D11DeviceContext* immediate);
    /// After command lists of recorded draws were played back on the immediate context (wsmod_d3d11_played_back),
    /// on the thread that renders: for a listener that notes when the game draws into its targets, the draws in
    /// them were made with the targets and states bound now, as if seen by before_draw.
    void (*after_played_back)(ID3D11DeviceContext* immediate);
} WSModD3D11Listener;

/// Registers a listener (the struct must outlive the process: a static one). The first call hooks
/// D3D11CreateDevice, and the first that asks for the swap chain hooks the DXGI factory. Call it from a feature's
/// apply, before the game makes its device.
///
/// @param name      The feature's name, for the log.
/// @param listener  What to tell it.
/// @return False if D3D11CreateDevice cannot be hooked or there are too many listeners; the reason is logged. (If only
///         the DXGI factory cannot be hooked, that is logged, and the listener is registered without the swap chain.)
[[nodiscard]] bool wsmod_d3d11_listen(const char* name, const WSModD3D11Listener* listener);

/// Call for each deferred context on which the game's draws are recorded, before the first draw on it: from then
/// on the listeners' before_recorded_draw is told about each draw on it. The first call hooks the deferred contexts'
/// draw calls (when they are not the immediate context's, which are hooked already).
///
/// @param deferred  The deferred context; it must live as long as the process.
/// @return False if the draw calls cannot be hooked or too many contexts are watched; the reason is logged.
[[nodiscard]] bool wsmod_d3d11_watch_deferred(ID3D11DeviceContext* deferred);

/// Call on the thread that renders before recording the game's draws on other threads: asks each listener's
/// recording_allowed.
///
/// @param immediate  The immediate context.
/// @return False if a listener needs the draws on the immediate context this time.
[[nodiscard]] bool wsmod_d3d11_recording_allowed(ID3D11DeviceContext* immediate);

/// Call on the thread that renders before a deferred context given to wsmod_d3d11_watch_deferred records: each
/// listener's recording_begin makes its state for the recording.
///
/// @param immediate  The immediate context.
/// @param deferred   The deferred context.
void wsmod_d3d11_recording_begin(ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred);

/// Call on the thread that renders after that recording was played back: each listener's recording_end.
///
/// @param immediate  The immediate context.
/// @param deferred   The deferred context.
void wsmod_d3d11_recording_end(ID3D11DeviceContext* immediate, ID3D11DeviceContext* deferred);

/// Call right before playing command lists of the game's recorded draws back on the immediate context, on the thread
/// that renders: tells each listener's before_played_back. Until wsmod_d3d11_played_back, the immediate context's
/// draws and target binds are not passed to the listeners: Windows' D3D11 runtime plays a command list back by calling
/// the immediate context's own methods when the driver does not record command lists itself (AMD's), and the
/// listeners had those draws when they were recorded.
///
/// @param immediate  The immediate context.
void wsmod_d3d11_playing_back(ID3D11DeviceContext* immediate);

/// Call after playing command lists of the game's recorded draws back on the immediate context, on the thread that
/// renders: tells each listener's after_played_back.
///
/// @param immediate  The immediate context.
void wsmod_d3d11_played_back(ID3D11DeviceContext* immediate);

/// From now on, logs every 10 seconds the CPU time each listener's callbacks take on the thread that renders (for a
/// feature's debug_log_cost). Call it from apply, after wsmod_d3d11_listen.
void wsmod_d3d11_log_cost();

/// The game's Draw, without the hook: for a feature's own passes, which listeners must not see. The immediate
/// context's Draw: not for a deferred context, whose Draw can be another function (wsmod_d3d11_redraw picks the
/// right one for a recorded draw).
///
/// @param context  The game's immediate context.
/// @param count    How many vertices.
/// @param first    The first vertex.
void wsmod_d3d11_draw(ID3D11DeviceContext* context, UINT count, UINT first);

/// The game's draw being made now, for a listener's before_draw and after_draw (on the thread that renders).
///
/// @return The draw: which call, and its arguments. Only meaningful during those callbacks.
const WSModD3D11Draw* wsmod_d3d11_current_draw();

/// Makes `draw` again, without the hooks, with whatever is bound now: for a listener that draws one of the game's
/// draws a second time into a target of its own (from after_draw, its state bound around it; or from
/// after_recorded_draw, on the deferred context the draw was recorded on).
///
/// @param context  The context to draw on: the immediate one, or the deferred one the draw was recorded on.
/// @param draw     The draw to make again (wsmod_d3d11_current_draw's, or the one given to after_recorded_draw).
void wsmod_d3d11_redraw(ID3D11DeviceContext* context, const WSModD3D11Draw* draw);

/// The game's OMSetRenderTargets, without the hook: before_set_targets is not called for it, so a feature can bind a
/// target of its own in the middle of one of the game's passes without the listeners taking it for the game's. Works on
/// a deferred context given to wsmod_d3d11_watch_deferred too.
///
/// @param context  The context.
/// @param count    How many render targets in `targets`.
/// @param targets  The render-target views, or nullptr when `count` is 0.
/// @param depth    The depth-stencil view, or nullptr for none.
void wsmod_d3d11_set_targets(ID3D11DeviceContext* context, UINT count, ID3D11RenderTargetView* const* targets,
                             ID3D11DepthStencilView* depth);

/// The game's CreatePixelShader, without the hook: pixel_shader_made is not called for it. For a feature's own
/// shaders, after device_made.
///
/// @param device    The game's device.
/// @param bytecode  The compiled shader (a DXBC container with a valid checksum).
/// @param size      Its size in bytes.
/// @param shader    Receives the shader.
/// @return What CreatePixelShader returned.
HRESULT wsmod_d3d11_create_pixel_shader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                        ID3D11PixelShader** shader);

/// The game's CreateVertexShader, without the hook: vertex_shader_made is not called for it. For a feature's own
/// shaders, after device_made.
///
/// @param device    The game's device.
/// @param bytecode  The compiled shader (a DXBC container with a valid checksum).
/// @param size      Its size in bytes.
/// @param shader    Receives the shader.
/// @return What CreateVertexShader returned.
HRESULT wsmod_d3d11_create_vertex_shader(ID3D11Device* device, const void* bytecode, SIZE_T size,
                                         ID3D11VertexShader** shader);

/// The game's CreateTexture2D, without the hook: texture_making and texture_made are not called for it, so a feature's
/// own texture is never changed as if it were the game's. After device_made.
///
/// @param device   The game's device.
/// @param desc     The texture's description.
/// @param initial  Its data, or nullptr.
/// @param texture  Receives the texture.
/// @return What CreateTexture2D returned.
HRESULT wsmod_d3d11_create_texture_2d(ID3D11Device* device, const D3D11_TEXTURE2D_DESC* desc,
                                      const D3D11_SUBRESOURCE_DATA* initial, ID3D11Texture2D** texture);

/// Call to get a context's ID3D11DeviceContext1 interface (the same object), for what only it has: constant buffers
/// bound with an offset, as the game binds its own.
///
/// @param context  The context.
/// @return The interface, with a reference; nullptr if the runtime has none.
[[nodiscard]] ID3D11DeviceContext1* wsmod_d3d11_context1(ID3D11DeviceContext* context);

/// Call, once the game has its device, to learn whether leave_out_clear_depth is asked: its hook can fail alone.
///
/// @return True if it is.
[[nodiscard]] bool wsmod_d3d11_clear_depth_hooked();

#endif
