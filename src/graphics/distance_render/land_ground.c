// land_ground.c - see land_ground.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "land_ground.h"

#include "bc1.h"
#include "ground_texture.h"
#include "land_file.h"
#include "land_ranges.h"
#include "land_squares.h"
#include "layer_table.h"

#include "../../platform/com.h"
#include "../../platform/d3d11/hooks.h"
#include "../../platform/game/image.h"
#include "../../platform/game/world.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// FUN_1401b6d00: reads a whole file, from the archives or the disk (any thread).
///
/// @param unused  Not read by the function.
/// @param name    The file's name.
/// @param buffer  Receives a buffer object with its bytes; release it.
/// @return An HRESULT.
typedef uint64_t ReadGameFile(void* unused, const uint16_t* name, void** buffer);
static constexpr uint32_t READ_FILE_RVA = 0x1b6d00;
#define READ_FILE_START \
    "48 89 4C 24 08 56 48 83 EC 30 49 8B F0 4D 85 C0 75 0B B8 57 00 07 80 48 83 C4 30 5E C3 48 8B 0D"

// a buffer object's functions, by place in its class's table
typedef void ReleaseBuffer(void* buffer);
typedef uint64_t BufferSize(void* buffer);
typedef const void* BufferBytes(void* buffer);
static constexpr size_t RELEASE = 1;
static constexpr size_t BUFFER_SIZE = 2;
static constexpr size_t BUFFER_BYTES = 4;

/// Where a scene has the map its far land is from, and that its folder and name. The map's class, by its table.
static constexpr size_t SCENE_FAR_MAP = 0x20;
static constexpr uint32_t MAP_CLASS_RVA = 0xb62d20;
static constexpr size_t MAP_FOLDER = 0x10;
static constexpr size_t MAP_NAME = 0x218;

/// The game's table of ground textures.
static constexpr uint16_t LAYER_TABLE[] = u"DB\\WorldLayer.tbl";

/// How many sizes each texture has: the heights down to a pixel a square, the shares down to a block a cell, the tint
/// down to a block a square, the ground textures down to 4 pixels.
#define HEIGHT_SIZES 9
#define SHARE_SIZES 4
#define TINT_SIZES 8
#define LAYER_SIZES 6
/// How many ground textures there is room for; number 0 stands for none.
#define LAYER_SLOTS 256
/// The world reaches no further than this from its middle, in metres.
static constexpr float MOST_M = (float)WSMOD_MIDDLE_SQUARE * WSMOD_SQUARE_M;
/// How often it is looked whether the map is another, in milliseconds.
static constexpr uint64_t MAP_INTERVAL_MS = 100;
/// How much a ground covers that does not say it, in metres.
static constexpr float USUAL_METRES = 32.0f;

/// All sizes of a square picture together, in pixels, are less than this many times the full size.
#define ALL_SIZES(side) ((side) * (side) * 4 / 3 + 1)
static constexpr size_t PIXELS = WSMOD_LAND_PIXELS;
static constexpr size_t LAYER_SIDE = WSMOD_GROUND_TEXTURE_SIDE;

/// A square ready for the textures: each picture's sizes one after the other, the full one first.
typedef struct {
    uint16_t heights[ALL_SIZES(WSMOD_LAND_HEIGHTS)];
    uint8_t shares[ALL_SIZES(WSMOD_LAND_PIXELS) / 2 + 8]; ///< BC1: half a byte a pixel.
    uint8_t tint[ALL_SIZES(WSMOD_LAND_PIXELS) / 2 + 8];
    WSModLandRanges ranges;
} Square;

/// The places of a square's cells in the array of ground textures.
typedef struct {
    uint8_t slots[WSMOD_LAND_CELLS * WSMOD_LAND_CELLS][WSMOD_CELL_LAYERS];
} Cells;

/// A ground texture ready for the array: four bytes a pixel, its sizes one after the other.
typedef struct {
    uint8_t pixels[ALL_SIZES(WSMOD_GROUND_TEXTURE_SIDE)][4];
} Layer;

/// Where a place in the textures stands.
typedef enum {
    PLACE_EMPTY, ///< No ground, and none to come.
    PLACE_WANTED, ///< No ground; the thread is to read its square.
    PLACE_READING,
    PLACE_READ, ///< The square is to be put into the textures.
    PLACE_SHOWN,
} PlaceState;

/// A place in the textures.
typedef struct {
    PlaceState state;
    WSModSquare square;
    Cells cells; ///< From PLACE_READ on: they keep the ground textures in the array.
    Square* ready; ///< In PLACE_READ.
} Place;

static SRWLOCK g_lock = SRWLOCK_INIT; ///< Of the eight below, which both threads use.
static Place g_places[WSMOD_SQUARES];
static uint16_t g_folder[WSMOD_SQUARE_NAME_MAX];
static uint16_t g_name[WSMOD_SQUARE_NAME_MAX];
static WSModSquare g_middle; ///< The square the camera is in.
static bool g_paused; ///< Nothing is to be read.
static uint32_t g_map_count; ///< Counts the maps: what was begun for the last one is dropped.
static uint32_t g_slot_layers[LAYER_SLOTS]; ///< Which ground texture is in each slot; 0: none.
static Layer* g_fresh[LAYER_SLOTS]; ///< Those to be put into the array.

/// The ground in each place that is in the textures: only the thread's that renders.
static struct {
    bool there;
    WSModSquare square;
    WSModLandRanges ranges;
} g_ranges[WSMOD_SQUARES];

static HANDLE g_wake; ///< Set when a place is wanted.
static ReadGameFile* g_read_file;
static WSModSquare g_first = {.column = INT32_MIN}; ///< Of the squares around, as last seen.
static uint64_t g_next_map_ms; ///< When the map is looked at again.
static bool g_ready;
static bool g_started;
static ID3D11Texture2D* g_textures[WSMOD_GROUND_TEXTURES];
static ID3D11ShaderResourceView* g_views[WSMOD_GROUND_TEXTURES];

/// Checks the function's first bytes.
bool wsmod_land_ground_known() {
    if (!wsmod_game_image_matches_pattern(READ_FILE_RVA, READ_FILE_START)) {
        wsmod_log("distance_render: the code that reads files is not the build this knows: the far land stays the "
                  "game's");
        return false;
    }
    g_read_file = wsmod_game_image_rva_to_ptr(READ_FILE_RVA, 1);
    return g_read_file != nullptr;
}

/// Finds a function of one of the game's objects.
///
/// @param object  The object.
/// @param place   Its place in the class's table.
/// @return The function.
static void* method(void* object, const size_t place) {
    void* const* const* table = object;
    return (*table)[place];
}

/// A file of the game's, in memory.
typedef struct {
    void* buffer; ///< The game's; nullptr: there is no such file.
    const void* bytes;
    size_t size;
} GameFile;

/// Reads a file.
///
/// @param name  Its name.
/// @return It; close it.
static GameFile open_file(const uint16_t* name) {
    GameFile file = {};
    const int32_t status = (int32_t)g_read_file(nullptr, name, &file.buffer);
    if (status < 0 || !file.buffer) {
        file.buffer = nullptr;
        return file;
    }
    BufferSize* buffer_size = method(file.buffer, BUFFER_SIZE);
    BufferBytes* buffer_bytes = method(file.buffer, BUFFER_BYTES);
    file.size = buffer_size(file.buffer);
    file.bytes = buffer_bytes(file.buffer);
    if (!file.bytes) {
        file.size = 0;
    }
    return file;
}

/// Gives a file's memory back.
///
/// @param file  The file.
static void close_file(const GameFile* file) {
    if (file->buffer) {
        ReleaseBuffer* release = method(file->buffer, RELEASE);
        release(file->buffer);
    }
}

/// Makes a picture half as large.
///
/// @param from      Its pixels.
/// @param side      Its width and height.
/// @param channels  How many bytes a pixel has.
/// @param to        Receives the smaller one; can be `from`.
static void halve(const uint8_t* from, const size_t side, const size_t channels, uint8_t* to) {
    const size_t half = side / 2;
    for (size_t y = 0; y < half; y++) {
        for (size_t x = 0; x < half; x++) {
            for (size_t c = 0; c < channels; c++) {
                const uint8_t* corner = from + (2 * y * side + 2 * x) * channels + c;
                const uint32_t sum = corner[0] + corner[channels] + corner[side * channels] +
                    corner[(side + 1) * channels];
                to[(y * half + x) * channels + c] = (uint8_t)((sum + 2) / 4);
            }
        }
    }
}

/// Packs all sizes of a picture.
///
/// @param pixels  The picture, WSMOD_LAND_PIXELS across; lost.
/// @param sizes   How many sizes.
/// @param out     Receives them.
static void pack_sizes(uint8_t* pixels, const size_t sizes, uint8_t* out) {
    for (size_t i = 0; i < sizes; i++) {
        const size_t side = PIXELS >> i;
        wsmod_bc1_pack(pixels, side, out);
        out += side * side / 2;
        halve(pixels, side, 3, pixels);
    }
}

/// Makes all sizes of the heights.
///
/// @param heights  The heights.
/// @param out      Receives them.
static void shrink_heights(const uint16_t heights[WSMOD_LAND_HEIGHTS][WSMOD_LAND_HEIGHTS], uint16_t* out) {
    memcpy(out, heights, WSMOD_LAND_HEIGHTS * WSMOD_LAND_HEIGHTS * sizeof *out);
    for (size_t side = WSMOD_LAND_HEIGHTS; side > 1; side /= 2) {
        const uint16_t* from = out;
        out += side * side;
        for (size_t y = 0; y < side / 2; y++) {
            for (size_t x = 0; x < side / 2; x++) {
                const uint16_t* corner = from + 2 * y * side + 2 * x;
                const uint32_t sum = corner[0] + corner[1] + corner[side] + corner[side + 1];
                out[y * (side / 2) + x] = (uint16_t)((sum + 2) / 4);
            }
        }
    }
}

/// Reads a ground texture.
///
/// @param table   The game's table of them.
/// @param number  Its number.
/// @return It with all its sizes; free it. One without a file is all its average colour. nullptr if there is none of
///         that number.
static Layer* read_layer(const GameFile* table, const uint32_t number) {
    WSModLayer known;
    if (!wsmod_layer_find(table->bytes, table->size, number, &known)) {
        return nullptr;
    }
    static uint8_t rgb[WSMOD_GROUND_TEXTURE_SIDE][WSMOD_GROUND_TEXTURE_SIDE][3]; // only the thread's
    GameFile file = {};
    if (known.file[0] != 0) {
        file = open_file(known.file);
    }
    const bool read = file.buffer && wsmod_ground_texture_read(file.bytes, file.size, rgb);
    close_file(&file);
    Layer* layer = malloc(sizeof *layer);
    if (!layer) {
        return nullptr;
    }
    const float metres = known.metres >= 1.0f && known.metres <= 255.0f ? known.metres : USUAL_METRES;
    for (size_t i = 0; i < LAYER_SIDE * LAYER_SIDE; i++) {
        memcpy(layer->pixels[i], read ? rgb[i / LAYER_SIDE][i % LAYER_SIDE] : known.average, 3);
        layer->pixels[i][3] = (uint8_t)(metres + 0.5f);
    }
    uint8_t* from = layer->pixels[0];
    for (size_t side = LAYER_SIDE; side > LAYER_SIDE >> (LAYER_SIZES - 1); side /= 2) {
        halve(from, side, 4, from + side * side * 4);
        from += side * side * 4;
    }
    return layer;
}

/// Finds a slot for a ground texture that no square uses. The lock is held.
///
/// @param ours  The slots the square being read has so far.
/// @return It, or 0 if there is none.
static size_t free_slot(const bool ours[LAYER_SLOTS]) {
    bool used[LAYER_SLOTS] = {};
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_places[i].state != PLACE_READ && g_places[i].state != PLACE_SHOWN) {
            continue;
        }
        const uint8_t* slots = g_places[i].cells.slots[0];
        for (size_t k = 0; k < sizeof g_places[i].cells.slots; k++) {
            used[slots[k]] = true;
        }
    }
    size_t unused = 0;
    for (size_t slot = 1; slot < LAYER_SLOTS; slot++) {
        if (g_slot_layers[slot] == 0) {
            return slot;
        }
        if (unused == 0 && !used[slot] && !ours[slot]) {
            unused = slot;
        }
    }
    return unused;
}

/// Finds a ground texture's slot; reads it if it has none.
///
/// @param table   The game's table of them.
/// @param number  Its number.
/// @param ours    The slots the square being read has so far; changed.
/// @return Its slot, or 0 if there is none for it.
static uint8_t slot_of(const GameFile* table, const uint32_t number, bool ours[LAYER_SLOTS]) {
    if (number == 0) {
        return 0;
    }
    for (size_t slot = 1; slot < LAYER_SLOTS; slot++) {
        if (g_slot_layers[slot] == number) { // only this thread changes them
            ours[slot] = true;
            return (uint8_t)slot;
        }
    }
    Layer* layer = read_layer(table, number);
    if (!layer) {
        return 0;
    }
    AcquireSRWLockExclusive(&g_lock);
    const size_t slot = free_slot(ours);
    if (slot != 0) {
        g_slot_layers[slot] = number;
        Layer* before = g_fresh[slot];
        g_fresh[slot] = layer;
        layer = before;
        ours[slot] = true;
    }
    ReleaseSRWLockExclusive(&g_lock);
    free(layer);
    return (uint8_t)slot;
}

/// Reads a square.
///
/// @param table  The game's table of ground textures.
/// @param name   The square's file.
/// @param cells  Receives where its ground textures are.
/// @return It; free it. nullptr if there is none.
static Square* read_square(const GameFile* table, const uint16_t* name, Cells* cells) {
    static WSModLandGround ground; // 1.7 MB, only the thread's
    const GameFile file = open_file(name);
    const bool read = file.buffer && wsmod_land_file_read(file.bytes, file.size, &ground);
    close_file(&file);
    Square* square = read ? malloc(sizeof *square) : nullptr;
    if (!square) {
        return nullptr;
    }
    bool ours[LAYER_SLOTS] = {};
    for (size_t cell = 0; cell < WSMOD_LAND_CELLS * WSMOD_LAND_CELLS; cell++) {
        for (size_t i = 0; i < WSMOD_CELL_LAYERS; i++) {
            cells->slots[cell][i] = slot_of(table, ground.layers[cell][i], ours);
        }
    }
    wsmod_land_ranges(ground.heights, &square->ranges);
    shrink_heights(ground.heights, square->heights);
    pack_sizes(ground.shares[0][0], SHARE_SIZES, square->shares);
    pack_sizes(ground.tint[0][0], TINT_SIZES, square->tint);
    return square;
}

/// Finds the wanted place whose square is nearest to the camera's. The lock is held.
///
/// @return It, or nullptr if none is wanted or nothing is to be read.
static Place* nearest_wanted() {
    if (g_paused) {
        return nullptr;
    }
    Place* nearest = nullptr;
    int32_t least = INT32_MAX;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const int32_t columns = g_places[i].square.column - g_middle.column;
        const int32_t rows = g_places[i].square.row - g_middle.row;
        const int32_t distance = columns * columns + rows * rows;
        if (g_places[i].state == PLACE_WANTED && distance < least) {
            nearest = &g_places[i];
            least = distance;
        }
    }
    return nearest;
}

/// The thread that reads the squares. Nothing waits for it, and it ends with the game.
///
/// @param unused  Unused.
/// @return Never.
static DWORD WINAPI read_loop([[maybe_unused]] void* unused) {
    const GameFile table = open_file(LAYER_TABLE); // kept as long as the game runs
    for (;;) {
        AcquireSRWLockExclusive(&g_lock);
        Place* place = nearest_wanted();
        if (!place) {
            ReleaseSRWLockExclusive(&g_lock);
            WaitForSingleObject(g_wake, INFINITE);
            continue;
        }
        place->state = PLACE_READING;
        const WSModSquare wanted = place->square;
        const uint32_t map_count = g_map_count;
        uint16_t name[WSMOD_SQUARE_NAME_MAX];
        const bool named = wsmod_square_file_name(g_folder, g_name, wanted, name);
        ReleaseSRWLockExclusive(&g_lock);

        Cells cells = {};
        Square* square = named ? read_square(&table, name, &cells) : nullptr;

        AcquireSRWLockExclusive(&g_lock);
        const bool still = place->state == PLACE_READING && g_map_count == map_count &&
            place->square.column == wanted.column && place->square.row == wanted.row;
        if (still) {
            place->ready = square;
            place->cells = cells;
            place->state = square ? PLACE_READ : PLACE_EMPTY;
            square = nullptr;
        }
        ReleaseSRWLockExclusive(&g_lock);
        free(square); // the place has gone to another square meanwhile
    }
    return 0;
}

/// Puts one size of a square's picture into its texture.
///
/// @param context  The game's immediate context.
/// @param which    The texture.
/// @param size     Which size.
/// @param place    The square's place.
/// @param side     The picture's width and height at that size.
/// @param bytes    It.
/// @param stride   How many bytes a row is; of a packed one, a row of blocks.
static void put_picture(ID3D11DeviceContext* context, const WSModGroundTexture which, const UINT size,
                        const size_t place, const size_t side, const void* bytes, const size_t stride) {
    const UINT left = (UINT)(place % WSMOD_SQUARES_ACROSS * side);
    const UINT top = (UINT)(place / WSMOD_SQUARES_ACROSS * side);
    const D3D11_BOX box = {
            .left = left, .top = top, .front = 0, .right = left + (UINT)side, .bottom = top + (UINT)side, .back = 1,
        };
    ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_textures[which], size, &box, bytes,
                                          (UINT)stride, 0);
}

/// Puts a square into the textures.
///
/// @param context  The game's immediate context.
/// @param place    Its place.
/// @param square   It.
static void put_square(ID3D11DeviceContext* context, const size_t place, const Square* square) {
    const uint16_t* heights = square->heights;
    for (UINT size = 0; size < HEIGHT_SIZES; size++) {
        const size_t side = (size_t)WSMOD_LAND_HEIGHTS >> size;
        put_picture(context, WSMOD_GROUND_HEIGHTS, size, place, side, heights, side * sizeof *heights);
        heights += side * side;
    }
    const uint8_t* shares = square->shares;
    for (UINT size = 0; size < SHARE_SIZES; size++) {
        const size_t side = PIXELS >> size;
        put_picture(context, WSMOD_GROUND_SHARES, size, place, side, shares, side * 2);
        shares += side * side / 2;
    }
    const uint8_t* tint = square->tint;
    for (UINT size = 0; size < TINT_SIZES; size++) {
        const size_t side = PIXELS >> size;
        put_picture(context, WSMOD_GROUND_TINT, size, place, side, tint, side * 2);
        tint += side * side / 2;
    }
}

/// Puts a square's cells into their texture; it is seen from then on.
///
/// @param context  The game's immediate context.
/// @param place    Its place.
/// @param cells    The cells.
static void put_cells(ID3D11DeviceContext* context, const size_t place, const Cells* cells) {
    put_picture(context, WSMOD_GROUND_CELLS, 0, place, WSMOD_LAND_CELLS, cells->slots,
                (size_t)WSMOD_LAND_CELLS * WSMOD_CELL_LAYERS);
}

/// Puts the ground textures that were read into the array. The lock is held.
///
/// @param context  The game's immediate context.
static void put_layers(ID3D11DeviceContext* context) {
    for (UINT slot = 1; slot < LAYER_SLOTS; slot++) {
        if (!g_fresh[slot]) {
            continue;
        }
        const uint8_t* pixels = g_fresh[slot]->pixels[0];
        for (UINT size = 0; size < LAYER_SIZES; size++) {
            const UINT side = (UINT)LAYER_SIDE >> size;
            ID3D11DeviceContext_UpdateSubresource(context, (ID3D11Resource*)g_textures[WSMOD_GROUND_LAYERS],
                                                  slot * LAYER_SIZES + size, nullptr, pixels, side * 4, 0);
            pixels += (size_t)side * side * 4;
        }
        free(g_fresh[slot]);
        g_fresh[slot] = nullptr;
    }
}

/// What a texture is like.
typedef struct {
    UINT side;
    UINT sizes;
    UINT count; ///< How many there are in an array.
    DXGI_FORMAT format;
} TextureKind;

/// Makes the textures.
///
/// @param context  The game's immediate context.
/// @return False if one cannot be made.
static bool make_textures(ID3D11DeviceContext* context) {
    static constexpr TextureKind KINDS[WSMOD_GROUND_TEXTURES] = {
            [WSMOD_GROUND_HEIGHTS] = {WSMOD_SQUARES_ACROSS * WSMOD_LAND_HEIGHTS, HEIGHT_SIZES, 1,
                                      DXGI_FORMAT_R16_UNORM},
            [WSMOD_GROUND_CELLS] = {WSMOD_SQUARES_ACROSS * WSMOD_LAND_CELLS, 1, 1, DXGI_FORMAT_R8G8B8A8_UINT},
            [WSMOD_GROUND_SHARES] = {WSMOD_SQUARES_ACROSS * WSMOD_LAND_PIXELS, SHARE_SIZES, 1, DXGI_FORMAT_BC1_UNORM},
            [WSMOD_GROUND_TINT] = {WSMOD_SQUARES_ACROSS * WSMOD_LAND_PIXELS, TINT_SIZES, 1, DXGI_FORMAT_BC1_UNORM},
            [WSMOD_GROUND_LAYERS] = {WSMOD_GROUND_TEXTURE_SIDE, LAYER_SIZES, LAYER_SLOTS, DXGI_FORMAT_R8G8B8A8_UNORM},
        };
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext_GetDevice(context, &device);
    HRESULT hr = S_OK;
    for (size_t i = 0; i < WSMOD_GROUND_TEXTURES && SUCCEEDED(hr); i++) {
        const D3D11_TEXTURE2D_DESC desc = {
                .Width = KINDS[i].side, .Height = KINDS[i].side, .MipLevels = KINDS[i].sizes,
                .ArraySize = KINDS[i].count, .Format = KINDS[i].format, .SampleDesc = {.Count = 1},
                .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
            };
        hr = wsmod_d3d11_create_texture_2d(device, &desc, nullptr, &g_textures[i]);
        if (SUCCEEDED(hr)) {
            hr = ID3D11Device_CreateShaderResourceView(device, (ID3D11Resource*)g_textures[i], nullptr, &g_views[i]);
        }
    }
    WSMOD_RELEASE(device);
    if (FAILED(hr)) {
        wsmod_log("distance_render: could not make the textures of the land (0x%08lx): the far land stays the game's",
                  (unsigned long)hr);
    }
    return SUCCEEDED(hr);
}

/// Makes the textures, without ground, and starts the thread.
///
/// @param context  The game's immediate context.
/// @return False if it cannot be (logged).
static bool start(ID3D11DeviceContext* context) {
    if (!make_textures(context)) {
        return false;
    }
    static const Cells none;
    for (size_t place = 0; place < WSMOD_SQUARES; place++) {
        put_cells(context, place, &none);
    }
    g_wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    const HANDLE thread = g_wake ? CreateThread(nullptr, 0, read_loop, nullptr, 0, nullptr) : nullptr;
    if (!thread) {
        wsmod_log("distance_render: could not start the thread that reads the land: the far land stays the game's");
        return false;
    }
    SetThreadPriority(thread, THREAD_PRIORITY_BELOW_NORMAL);
    CloseHandle(thread);
    return true;
}

/// Copies a text of the game's.
///
/// @param to    Receives it, with an end; empty if it cannot be read.
/// @param from  Where it is, room for WSMOD_SQUARE_NAME_MAX characters.
static void copy_text(uint16_t to[WSMOD_SQUARE_NAME_MAX], const uint64_t from) {
    if (!wsmod_memory_read(from, to, WSMOD_SQUARE_NAME_MAX * sizeof *to)) {
        to[0] = 0;
    }
    to[WSMOD_SQUARE_NAME_MAX - 1] = 0;
}

/// Looks which map the far land is from. While a world is loading not all of this need be there yet, so it is read with
/// care. The lock is held.
///
/// @param scene  The world's scene.
/// @return True if it is another one than before.
static bool map_changed(const uint8_t* scene) {
    uint64_t map = 0;
    const void* map_class = nullptr;
    if (!wsmod_memory_read((uintptr_t)scene + SCENE_FAR_MAP, &map, sizeof map) || map == 0 ||
        !wsmod_memory_read(map, &map_class, sizeof map_class)) {
        map_class = nullptr;
    }
    uint16_t folder[WSMOD_SQUARE_NAME_MAX] = {};
    uint16_t name[WSMOD_SQUARE_NAME_MAX] = {};
    if (map_class && map_class == wsmod_game_image_rva_to_ptr(MAP_CLASS_RVA, sizeof(void*))) {
        copy_text(folder, map + MAP_FOLDER);
        copy_text(name, map + MAP_NAME);
    }
    if (wcscmp((const wchar_t*)folder, (const wchar_t*)g_folder) == 0 &&
        wcscmp((const wchar_t*)name, (const wchar_t*)g_name) == 0) {
        return false;
    }
    memcpy(g_folder, folder, sizeof g_folder);
    memcpy(g_name, name, sizeof g_name);
    return true;
}

/// Gives each place whose square has changed its new one. The lock is held.
///
/// @param context  The game's immediate context.
/// @param all      Every one has changed.
/// @return True if there is something to read.
static bool hand_out(ID3D11DeviceContext* context, const bool all) {
    static const Cells none;
    bool any = false;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        Place* place = &g_places[i];
        const WSModSquare square = wsmod_square_in_place(i, g_first);
        if (!all && place->square.column == square.column && place->square.row == square.row) {
            continue;
        }
        if (place->state == PLACE_SHOWN) {
            put_cells(context, i, &none);
        }
        g_ranges[i].there = false;
        free(place->ready);
        place->ready = nullptr;
        place->square = square;
        place->state = g_name[0] != 0 ? PLACE_WANTED : PLACE_EMPTY;
        any = any || place->state == PLACE_WANTED;
    }
    return any;
}

/// Logs, once a map, that all the land around is there. The lock is held.
static void say_all() {
    static uint32_t said_map;
    if (said_map == g_map_count) {
        return;
    }
    size_t shown = 0;
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        if (g_places[i].state != PLACE_EMPTY && g_places[i].state != PLACE_SHOWN) {
            return;
        }
        shown += g_places[i].state == PLACE_SHOWN;
    }
    size_t layers = 0;
    for (size_t slot = 1; slot < LAYER_SLOTS; slot++) {
        layers += g_slot_layers[slot] != 0;
    }
    said_map = g_map_count;
    wsmod_log("distance_render: %zu of the %d squares of land around are there, of %zu kinds of ground (%ls)", shown,
              WSMOD_SQUARES, layers, (const wchar_t*)g_name);
}

/// Whether all the squares are there that land is drawn of from a place. The lock is held.
///
/// @param camera  The place.
/// @return True if so, or if a missing one has no ground.
static bool all_in_reach(const float camera[3]) {
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        const Place* place = &g_places[i];
        if (place->state == PLACE_SHOWN || place->state == PLACE_EMPTY) {
            continue;
        }
        const float west = (float)(place->square.column - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M - camera[0];
        const float north = (float)(place->square.row - WSMOD_MIDDLE_SQUARE) * WSMOD_SQUARE_M - camera[2];
        const float x = fmaxf(fmaxf(west, -(west + WSMOD_SQUARE_M)), 0.0f);
        const float z = fmaxf(fmaxf(north, -(north + WSMOD_SQUARE_M)), 0.0f);
        if (x * x + z * z < WSMOD_LAND_END_M * WSMOD_LAND_END_M) {
            return false;
        }
    }
    return true;
}

/// Hands out the places anew when the camera is in another square or the map is another, and puts in what was read, a
/// square a frame.
void wsmod_land_ground_update(ID3D11DeviceContext* context, const uint8_t* scene) {
    static bool usable;
    if (!g_started) {
        g_started = true;
        usable = start(context);
    }
    float camera[3];
    g_ready = false;
    // while a world loads the scene need not be there yet, nor known where it is seen from: the middle of the world
    if (!usable || !scene || !wsmod_memory_read((uintptr_t)scene + WSMOD_SCENE_MIDDLE, camera, sizeof camera) ||
        (camera[0] == 0.0f && camera[2] == 0.0f) || !(fabsf(camera[0]) < MOST_M) || !(fabsf(camera[2]) < MOST_M)) {
        return;
    }
    WSModSquare first;
    wsmod_squares_around(camera[0], camera[2], &first);
    AcquireSRWLockExclusive(&g_lock);
    g_middle = wsmod_square_at(camera[0], camera[2]);
    if (g_paused) {
        g_paused = false;
        SetEvent(g_wake);
    }
    const uint64_t now_ms = GetTickCount64();
    const bool look = now_ms >= g_next_map_ms;
    if (look) {
        g_next_map_ms = now_ms + MAP_INTERVAL_MS;
    }
    const bool another_map = look && map_changed(scene);
    if (another_map) {
        g_map_count++;
    }
    if (another_map || first.column != g_first.column || first.row != g_first.row) {
        g_first = first;
        if (hand_out(context, another_map)) {
            SetEvent(g_wake);
        }
    }
    put_layers(context);
    for (size_t i = 0; i < WSMOD_SQUARES; i++) {
        Place* place = &g_places[i];
        if (place->state == PLACE_READ) {
            put_square(context, i, place->ready);
            put_cells(context, i, &place->cells);
            g_ranges[i].there = true;
            g_ranges[i].square = place->square;
            g_ranges[i].ranges = place->ready->ranges;
            free(place->ready);
            place->ready = nullptr;
            place->state = PLACE_SHOWN;
            break;
        }
    }
    g_ready = g_name[0] != 0 && all_in_reach(camera);
    say_all();
    ReleaseSRWLockExclusive(&g_lock);
}

/// The heights on the far sides belong to the next pieces, so those are looked at too.
bool wsmod_land_ground_range(const float west, const float north, const float side, float* low, float* high) {
    constexpr int32_t middle = WSMOD_MIDDLE_SQUARE * WSMOD_RANGES;
    // to whole metres: the corners were worked out relative to the player
    const int32_t first_column = middle + (int32_t)floorf(roundf(west) / WSMOD_RANGE_M);
    const int32_t first_row = middle + (int32_t)floorf(roundf(north) / WSMOD_RANGE_M);
    const int32_t last_column = middle + (int32_t)floorf(roundf(west + side) / WSMOD_RANGE_M);
    const int32_t last_row = middle + (int32_t)floorf(roundf(north + side) / WSMOD_RANGE_M);
    if (first_column < 0 || first_row < 0) {
        return false;
    }
    uint16_t lowest = UINT16_MAX;
    uint16_t highest = 0;
    for (int32_t row = first_row; row <= last_row; row++) {
        for (int32_t column = first_column; column <= last_column; column++) {
            const WSModSquare square = {.column = column / WSMOD_RANGES, .row = row / WSMOD_RANGES};
            const size_t place = wsmod_square_place(square);
            if (!g_ranges[place].there || g_ranges[place].square.column != square.column ||
                g_ranges[place].square.row != square.row) {
                return false;
            }
            const WSModLandRanges* ranges = &g_ranges[place].ranges;
            const uint16_t piece_low = ranges->low[row % WSMOD_RANGES][column % WSMOD_RANGES];
            const uint16_t piece_high = ranges->high[row % WSMOD_RANGES][column % WSMOD_RANGES];
            lowest = piece_low < lowest ? piece_low : lowest;
            highest = piece_high > highest ? piece_high : highest;
        }
    }
    *low = wsmod_land_height_m(lowest);
    *high = wsmod_land_height_m(highest);
    return true;
}

/// The thread finishes the square it is at, then waits.
void wsmod_land_ground_pause() {
    g_ready = false;
    AcquireSRWLockExclusive(&g_lock);
    g_paused = true;
    ReleaseSRWLockExclusive(&g_lock);
}

/// As the last update left it.
bool wsmod_land_ground_ready() {
    return g_ready;
}

/// Made by the first update.
ID3D11ShaderResourceView* const* wsmod_land_ground_views() {
    return g_views;
}
