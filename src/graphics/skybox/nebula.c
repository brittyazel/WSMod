// nebula.c - see nebula.h
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "nebula.h"

#include "../../platform/game/image.h"
#include "../../platform/hook.h"
#include "../../platform/log.h"
#include "../../platform/memory.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

/// FUN_1402b08b0: makes a texture from its unpacked picture (the renderer's loading thread).
///
/// @param loader  The texture's loader.
/// @param job     Passed on.
typedef void MakeTexture(uint8_t* loader, void* job);
static constexpr uint32_t MAKE_TEXTURE_RVA = 0x2b08b0;
#define MAKE_TEXTURE_START "48 89 5C 24 08 57 48 83 EC 20 4C 8B C2 48 8B D9 48 85 D2 74 46 48 8B 02 49 8B C8"
static MakeTexture make_texture_detour;
static MakeTexture* g_real_make_texture;

/// FUN_1402affc0: unpacks a texture's picture (a job of the loader's).
///
/// @param loader  The loader.
/// @return An HRESULT.
typedef uint32_t Unpack(uint8_t* loader);
static constexpr uint32_t UNPACK_RVA = 0x2affc0;
#define UNPACK_START "40 55 53 57 41 55 48 8D AC 24 28 FC FF FF 48 81 EC D8 04 00 00"
static Unpack unpack_detour;
static Unpack* g_real_unpack;
/// What it is unpacked to, if the loader is to say; 0: as the game's setting for textures has it, packed anew for the
/// graphics card with all but "Ultra". 1 is four bytes a pixel.
static constexpr size_t LOADER_FORMAT = 0x5c;
static constexpr uint32_t FORMAT_FOUR_BYTES = 1;

// the loader: the file as it was read (an object, whose fifth function gives the bytes), what Direct3D is told of the
// texture (width, height, mips, array size, format, ...), and where the picture and its smaller versions are
static constexpr size_t LOADER_FILE = 0x160;
static constexpr size_t FILE_BYTES_SLOT = 4;
static constexpr size_t LOADER_DESC = 0x6c;
static constexpr size_t LOADER_PICTURES = 0x98;
/// DXGI_FORMAT_R8G8B8A8_UNORM and its neighbor in sRGB, DXGI_FORMAT_B8G8R8A8_UNORM and its.
static const uint32_t FOUR_BYTES[] = {28, 29, 87, 91};
/// The file: "XFG", then its version, width, height, two more, and the mips; and the packed size of each mip.
static constexpr size_t FILE_WIDTH = 0x08;
static constexpr size_t FILE_SIZES = 0x38;
static constexpr uint32_t MOST_MIPS = 10;

/// What is done to a picture.
typedef enum {
    SMOOTH, ///< A nebula's.
    SMOOTH_AND_FADE, ///< The colorful one's: the green one's haze is out before its sides.
    ROUND, ///< The sun's.
} Mending;

/// A picture that is mended, known by its size and the packed sizes of its three largest versions.
typedef struct {
    const char* name; ///< For the log.
    uint32_t width;
    uint32_t height;
    uint32_t mips;
    uint32_t packed[3];
    Mending mending;
} Known;

static const Known KNOWN[] = {
        {"a nebula's", 512, 256, 10, {2000, 5360, 15344}, SMOOTH},
        {"a nebula's", 512, 256, 10, {2144, 5936, 16896}, SMOOTH_AND_FADE},
        {"the sun's", 256, 256, 9, {384, 1088, 3008}, ROUND},
    };

/// One picture for Direct3D (D3D11_SUBRESOURCE_DATA).
typedef struct {
    uint8_t* pixels;
    uint32_t pitch;
    uint32_t slice;
} Picture;

static constexpr int COLOR_REACH = 6; ///< In pixels of half the size.
static constexpr float COLOR_SPREAD = 3.0f;
static constexpr float AS_BRIGHT = 30.0f; ///< Of 255: colors come from pixels about this near in brightness.
static constexpr float SOFT = 0.12f; ///< The share of each neighbor in the brightness.

/// Takes the steps out at the edges of squares of 8, but where the picture itself has as much going on.
///
/// @param line    The first value.
/// @param stride  How far it is to the next.
/// @param count   How many.
static void smooth_edges(float* line, const size_t stride, const size_t count) {
    static const float SHARES[4] = {0.44f, 0.30f, 0.16f, 0.06f};
    for (size_t edge = 8; edge + 4 <= count; edge += 8) {
        const float before = line[(edge - 1) * stride];
        const float after = line[edge * stride];
        const float step = after - before;
        const float busy = fabsf(before - line[(edge - 3) * stride]) + fabsf(line[(edge + 2) * stride] - after);
        const float much = fmaxf(fminf(1.6f - busy / (fabsf(step) + 4.0f), 1.0f), 0.0f);
        for (size_t i = 0; i < 4; i++) {
            line[(edge - 1 - i) * stride] += step * much * SHARES[i];
            line[(edge + i) * stride] -= step * much * SHARES[i];
        }
    }
}

/// Keeps a place inside.
///
/// @param at     The place.
/// @param count  How many there are.
/// @return It, or the nearest there is.
static size_t inside(const ptrdiff_t at, const size_t count) {
    if (at < 0) {
        return 0;
    }
    if ((size_t)at >= count) {
        return count - 1;
    }
    return (size_t)at;
}

/// Adds a little of the pixels beside each.
///
/// @param values   The values.
/// @param scratch  As many.
/// @param width    The picture's.
/// @param height   The same.
static void soften(float* values, float* scratch, const size_t width, const size_t height) {
    for (size_t y = 0; y < height; y++) {
        for (size_t x = 0; x < width; x++) {
            const float beside = values[y * width + inside((ptrdiff_t)x - 1, width)] +
                values[y * width + inside((ptrdiff_t)x + 1, width)];
            const float above = values[inside((ptrdiff_t)y - 1, height) * width + x] +
                values[inside((ptrdiff_t)y + 1, height) * width + x];
            scratch[y * width + x] = values[y * width + x] * (1.0f - 4.0f * SOFT) + (beside + above) * SOFT;
        }
    }
    memcpy(values, scratch, width * height * sizeof *values);
}

/// The color at a pixel of the picture from one of half the size.
///
/// @param color   That.
/// @param x       The pixel.
/// @param y       The same.
/// @param width   The half picture's.
/// @param height  The same.
/// @return It.
static float between(const float* color, const size_t x, const size_t y, const size_t width, const size_t height) {
    const float across = ((float)x + 0.5f) / 2.0f - 0.5f;
    const float down = ((float)y + 0.5f) / 2.0f - 0.5f;
    const ptrdiff_t left = (ptrdiff_t)floorf(across);
    const ptrdiff_t top = (ptrdiff_t)floorf(down);
    const float right = across - (float)left;
    const float low = down - (float)top;
    const float* upper = color + inside(top, height) * width;
    const float* lower = color + inside(top + 1, height) * width;
    const size_t left_pixel = inside(left, width);
    const size_t right_pixel = inside(left + 1, width);
    return (upper[left_pixel] * (1.0f - right) + upper[right_pixel] * right) * (1.0f - low) +
        (lower[left_pixel] * (1.0f - right) + lower[right_pixel] * right) * low;
}

/// A byte from a value.
///
/// @param value  The value.
/// @return It.
static uint8_t byte_of(const float value) {
    return (uint8_t)lroundf(fmaxf(fminf(value, 255.0f), 0.0f));
}

/// A picture that is being smoothed. The half ones are of half its size each way.
typedef struct {
    size_t width;
    size_t height;
    size_t half_width;
    size_t half_height;
    size_t half_count; ///< How many pixels a half one has.
    float* bright; ///< How bright each pixel is.
    float* solid; ///< Its last channel.
    float* scratch; ///< Room for one more.
    float* half_bright;
    float* half_color; ///< What each color is above the brightness: three pictures, one after another.
    float* wide_color; ///< The same, over a wide area.
} Smoothing;

/// Takes the brightness and the last channel out of the pixels.
///
/// @param pixels  The pixels.
/// @param pitch   How many bytes a row has.
/// @param work    Receives them.
static void take_apart(const uint8_t* pixels, const size_t pitch, const Smoothing* work) {
    for (size_t y = 0; y < work->height; y++) {
        const uint8_t* row = pixels + y * pitch;
        for (size_t x = 0; x < work->width; x++) {
            const uint8_t* pixel = row + x * 4;
            work->bright[y * work->width + x] = 0.25f * (float)pixel[0] + 0.5f * (float)pixel[1] +
                0.25f * (float)pixel[2];
            work->solid[y * work->width + x] = (float)pixel[3];
        }
    }
}

/// Makes the half pictures.
///
/// @param pixels  The pixels.
/// @param pitch   How many bytes a row has.
/// @param work    Has the brightness; receives them.
static void halve(const uint8_t* pixels, const size_t pitch, const Smoothing* work) {
    for (size_t y = 0; y < work->half_height; y++) {
        for (size_t x = 0; x < work->half_width; x++) {
            float sums[3] = {};
            float light = 0.0f;
            for (size_t i = 0; i < 4; i++) {
                const uint8_t* pixel = pixels + (y * 2 + i / 2) * pitch + (x * 2 + i % 2) * 4;
                for (size_t k = 0; k < 3; k++) {
                    sums[k] += (float)pixel[k] / 4.0f;
                }
                light += work->bright[(y * 2 + i / 2) * work->width + x * 2 + i % 2] / 4.0f;
            }
            work->half_bright[y * work->half_width + x] = light;
            for (size_t k = 0; k < 3; k++) {
                work->half_color[k * work->half_count + y * work->half_width + x] = sums[k] - light;
            }
        }
    }
}

/// Takes each color as the mean over a wide area, among pixels about as bright.
///
/// @param work  Has the half pictures; receives the wide ones.
static void widen_colors(const Smoothing* work) {
    float near[COLOR_REACH + 1];
    for (int i = 0; i <= COLOR_REACH; i++) {
        near[i] = expf(-0.5f * (float)(i * i) / (COLOR_SPREAD * COLOR_SPREAD));
    }
    for (size_t y = 0; y < work->half_height; y++) {
        for (size_t x = 0; x < work->half_width; x++) {
            const float light = work->half_bright[y * work->half_width + x];
            float sums[3] = {};
            float weights = 0.0f;
            for (int down = -COLOR_REACH; down <= COLOR_REACH; down++) {
                const size_t row = inside((ptrdiff_t)y + down, work->half_height) * work->half_width;
                for (int across = -COLOR_REACH; across <= COLOR_REACH; across++) {
                    const size_t at = row + inside((ptrdiff_t)x + across, work->half_width);
                    const float other = (work->half_bright[at] - light) / AS_BRIGHT;
                    // 1 / (1 + d^2)^2: about a bell, without its cost
                    const float alike = 1.0f / ((1.0f + other * other) * (1.0f + other * other));
                    const float weight = near[abs(down)] * near[abs(across)] * alike;
                    weights += weight;
                    for (size_t k = 0; k < 3; k++) {
                        sums[k] += weight * work->half_color[k * work->half_count + at];
                    }
                }
            }
            for (size_t k = 0; k < 3; k++) {
                work->wide_color[k * work->half_count + y * work->half_width + x] = sums[k] / weights;
            }
        }
    }
}

/// Smooths the brightness and the last channel at the squares' edges, and a little all over.
///
/// @param work  Has them; they are changed.
static void smooth_both(const Smoothing* work) {
    float* const both[2] = {work->bright, work->solid};
    for (size_t i = 0; i < 2; i++) {
        for (size_t y = 0; y < work->height; y++) {
            smooth_edges(both[i] + y * work->width, 1, work->width);
        }
        for (size_t x = 0; x < work->width; x++) {
            smooth_edges(both[i] + x, work->width, work->height);
        }
        soften(both[i], work->scratch, work->width, work->height);
    }
}

/// Makes the pixels of what was smoothed.
///
/// @param work    What was smoothed.
/// @param pixels  Receives them.
/// @param pitch   How many bytes a row has.
static void put_together(const Smoothing* work, uint8_t* pixels, const size_t pitch) {
    for (size_t y = 0; y < work->height; y++) {
        uint8_t* row = pixels + y * pitch;
        for (size_t x = 0; x < work->width; x++) {
            uint8_t* pixel = row + x * 4;
            for (size_t k = 0; k < 3; k++) {
                pixel[k] = byte_of(work->bright[y * work->width + x] +
                    between(work->wide_color + k * work->half_count, x, y, work->half_width, work->half_height));
            }
            pixel[3] = byte_of(work->solid[y * work->width + x]);
        }
    }
}

/// The brightness and what each color has over it, apart; the colors at half the size, as they were packed.
bool wsmod_nebula_smooth(uint8_t* pixels, const size_t width, const size_t height, const size_t pitch) {
    const size_t count = width * height;
    const size_t half_count = (width / 2) * (height / 2);
    float* memory = malloc((3 * count + 7 * half_count) * sizeof *memory);
    if (!memory) {
        return false;
    }
    const Smoothing work = {
            .width = width, .height = height,
            .half_width = width / 2, .half_height = height / 2, .half_count = half_count,
            .bright = memory,
            .solid = memory + count,
            .scratch = memory + 2 * count,
            .half_bright = memory + 3 * count,
            .half_color = memory + 3 * count + half_count,
            .wide_color = memory + 3 * count + 4 * half_count,
        };
    take_apart(pixels, pitch, &work);
    halve(pixels, pitch, &work);
    widen_colors(&work);
    smooth_both(&work);
    put_together(&work, pixels, pitch);
    free(memory);
    return true;
}

/// From 0 to 1 between two values, with no corner at either.
///
/// @param from   Up to here it is 0.
/// @param to     And from here on 1.
/// @param value  The value.
/// @return It.
static float rise(const float from, const float to, const float value) {
    const float share = fmaxf(fminf((value - from) / (to - from), 1.0f), 0.0f);
    return share * share * (3.0f - 2.0f * share);
}

/// How bright it is around each pixel decides; softened over and over, that is about as wide as a cloud's edge.
bool wsmod_nebula_fade(uint8_t* pixels, const size_t width, const size_t height, const size_t pitch) {
    static constexpr int ROUNDS = 24;
    float* bright = malloc(2 * width * height * sizeof *bright);
    if (!bright) {
        return false;
    }
    float* scratch = bright + width * height;
    for (size_t y = 0; y < height; y++) {
        for (size_t x = 0; x < width; x++) {
            const uint8_t* pixel = pixels + y * pitch + x * 4;
            const float light = 0.25f * (float)pixel[0] + 0.5f * (float)pixel[1] + 0.25f * (float)pixel[2];
            bright[y * width + x] = light * (float)pixel[3] / 255.0f;
        }
    }
    for (int i = 0; i < ROUNDS; i++) {
        soften(bright, scratch, width, height);
    }
    for (size_t y = 0; y < height; y++) {
        const float down = fabsf(((float)y + 0.5f) / ((float)height / 2.0f) - 1.0f);
        for (size_t x = 0; x < width; x++) {
            const float across = fabsf(((float)x + 0.5f) / ((float)width / 2.0f) - 1.0f);
            // 1 at the sides, with round corners
            const float out = cbrtf(across * across * across + down * down * down);
            const float haze = 1.0f - rise(0.35f, 0.9f, out);
            const float cloud = 1.0f - rise(0.72f, 0.96f, out);
            const float share = haze + (cloud - haze) * rise(45.0f, 95.0f, bright[y * width + x]);
            uint8_t* solid = pixels + y * pitch + x * 4 + 3;
            *solid = byte_of((float)*solid * share);
        }
    }
    free(bright);
    return true;
}

/// The distance of a pixel from the middle of the disc.
///
/// @param x     The pixel.
/// @param y     The same.
/// @param side  How many there are each way.
/// @return It, in pixels.
static float from_middle(const size_t x, const size_t y, const size_t side) {
    // where the model's four corners in the middle have it: 0.992 and 0.994 of the way
    return hypotf((float)x + 0.5f - 0.992f * (float)side, (float)y + 0.5f - 0.994f * (float)side);
}

/// The means by distance first, in rings a pixel wide, without the pixels along the sides where the four meet, which
/// are the worst; those softened, and the innermost, which have no other pixels, as the first that has some.
bool wsmod_sun_round(uint8_t* pixels, const size_t side, const size_t pitch, float* off) {
    static constexpr int REACH = 10; // rings each way: wider than the squares of 8 it was packed in
    static constexpr float SPREAD = 4.0f;
    static constexpr float NO_DISC = 12.0f; // of 255
    static constexpr size_t RIM = 4; // pixels
    const size_t rings = side + side / 2 + 1; // to the far corner
    float* sums = calloc(rings * 10, sizeof *sums);
    if (!sums) {
        return false;
    }
    float* means = sums + rings * 5;
    for (size_t y = 0; y + RIM < side; y++) {
        for (size_t x = 0; x + RIM < side; x++) {
            float* ring = sums + (size_t)from_middle(x, y, side) * 5;
            for (size_t k = 0; k < 4; k++) {
                ring[k] += (float)pixels[y * pitch + x * 4 + k];
            }
            ring[4] += 1.0f;
        }
    }
    for (size_t i = 0; i < rings; i++) {
        for (int k = -REACH; k <= REACH; k++) {
            const ptrdiff_t at = (ptrdiff_t)i + k; // within the middle it goes on at the other side
            const size_t ring = at < 0 ? (size_t)(-at - 1) : inside(at, rings);
            const float near = expf(-0.5f * (float)(k * k) / (SPREAD * SPREAD));
            for (size_t c = 0; c < 5; c++) {
                means[i * 5 + c] += near * sums[ring * 5 + c];
            }
        }
    }
    for (size_t i = rings - 1; i-- > 0;) {
        if (means[i * 5 + 4] < 1.0f) {
            memcpy(means + i * 5, means + (i + 1) * 5, 5 * sizeof *means);
        }
    }
    double apart = 0.0;
    for (int write = 0; write < 2; write++) {
        for (size_t y = 0; y < side; y++) {
            for (size_t x = 0; x < side; x++) {
                const float at = fmaxf(from_middle(x, y, side) - 0.5f, 0.0f);
                const size_t ring = inside((ptrdiff_t)at, rings - 1);
                const float* first = means + ring * 5;
                const float* second = first[9] >= 1.0f ? first + 5 : first;
                const float share = at - (float)ring;
                uint8_t* pixel = pixels + y * pitch + x * 4;
                for (size_t k = 0; k < 4; k++) {
                    const float mean = first[k] / first[4] * (1.0f - share) + second[k] / second[4] * share;
                    if (write) {
                        pixel[k] = byte_of(mean);
                    }
                    else {
                        apart += fabs((double)((float)pixel[k] - mean));
                    }
                }
            }
        }
        if (!write) {
            apart /= (double)(side * side * 4);
            if (off) {
                *off = (float)apart;
            }
            if (apart > (double)NO_DISC) {
                free(sums);
                return false;
            }
        }
    }
    free(sums);
    return true;
}

/// The mean of four, or of two where there is only a row or a column left.
void wsmod_nebula_halve(const uint8_t* from, const size_t from_pitch, uint8_t* to, const size_t to_pitch,
                        const size_t width, const size_t height) {
    const size_t to_width = width > 1 ? width / 2 : 1;
    const size_t to_height = height > 1 ? height / 2 : 1;
    for (size_t y = 0; y < to_height; y++) {
        const uint8_t* upper = from + inside((ptrdiff_t)(y * 2), height) * from_pitch;
        const uint8_t* lower = from + inside((ptrdiff_t)(y * 2 + 1), height) * from_pitch;
        for (size_t x = 0; x < to_width; x++) {
            const size_t left = inside((ptrdiff_t)(x * 2), width) * 4;
            const size_t right = inside((ptrdiff_t)(x * 2 + 1), width) * 4;
            for (size_t k = 0; k < 4; k++) {
                const unsigned sum = upper[left + k] + upper[right + k] + lower[left + k] + lower[right + k];
                to[y * to_pitch + x * 4 + k] = (uint8_t)((sum + 2) / 4);
            }
        }
    }
}

/// Which of the pictures a loader's file is.
///
/// @param loader  The loader.
/// @return Its place in KNOWN, or -1 for another, or none.
static int which_file(const uint8_t* loader) {
    /// Gives a file's bytes.
    ///
    /// @param file  The file.
    /// @return Them.
    typedef const uint8_t* FileBytes(void* file);
    void* file;
    memcpy(&file, loader + LOADER_FILE, sizeof file);
    if (!file) {
        return -1;
    }
    FileBytes* const* functions;
    memcpy(&functions, file, sizeof functions);
    const uint8_t* bytes = functions[FILE_BYTES_SLOT](file);
    uint32_t size[2];
    if (!wsmod_memory_read((uint64_t)(uintptr_t)bytes + FILE_WIDTH, size, sizeof size)) {
        return -1;
    }
    for (size_t i = 0; i < sizeof KNOWN / sizeof KNOWN[0]; i++) {
        const Known* known = &KNOWN[i];
        uint32_t packed[3];
        const uint64_t largest = (uint64_t)(uintptr_t)bytes + FILE_SIZES + (known->mips - 3) * sizeof packed[0];
        if (size[0] == known->width && size[1] == known->height &&
            wsmod_memory_read(largest, packed, sizeof packed) && memcmp(known->packed, packed, sizeof packed) == 0) {
            return (int)i;
        }
    }
    return -1;
}

/// Which of the pictures a loader has, unpacked to four bytes a pixel.
///
/// @param loader  The loader.
/// @return Its place in KNOWN, or -1 for another.
static int which_picture(const uint8_t* loader) {
    uint32_t desc[5]; // width, height, mips, array size, format
    memcpy(desc, loader + LOADER_DESC, sizeof desc);
    bool four_bytes = false;
    for (size_t i = 0; i < sizeof FOUR_BYTES / sizeof FOUR_BYTES[0]; i++) {
        four_bytes = four_bytes || desc[4] == FOUR_BYTES[i];
    }
    const int which = four_bytes && desc[3] == 1 ? which_file(loader) : -1;
    const bool as_large = which >= 0 && desc[0] == KNOWN[which].width && desc[1] == KNOWN[which].height &&
        desc[2] == KNOWN[which].mips;
    return as_large ? which : -1;
}

/// Replacement for FUN_1402affc0 (see Unpack): a picture we know is unpacked to what can be smoothed, whatever the
/// game's setting.
///
/// @param loader  Passed on.
/// @return Passed on.
static uint32_t unpack_detour(uint8_t* loader) {
    if (which_file(loader) >= 0) {
        memcpy(loader + LOADER_FORMAT, &FORMAT_FOUR_BYTES, sizeof FORMAT_FOUR_BYTES);
    }
    return g_real_unpack(loader);
}

/// Does to a picture what is to be done.
///
/// @param known    The picture.
/// @param picture  Its largest version.
/// @return False if it could not be done.
static bool mend(const Known* known, const Picture* picture) {
    if (known->mending == ROUND) {
        float off = 0.0f;
        const bool done = wsmod_sun_round(picture->pixels, known->width, picture->pitch, &off);
        wsmod_log("skybox: the sun's picture was %.1f of 255 off a round one", (double)off);
        return done;
    }
    if (!wsmod_nebula_smooth(picture->pixels, known->width, known->height, picture->pitch)) {
        return false;
    }
    if (known->mending == SMOOTH_AND_FADE) {
        return wsmod_nebula_fade(picture->pixels, known->width, known->height, picture->pitch);
    }
    return true;
}

/// Half of a side, but at least a pixel.
///
/// @param side   The largest version's.
/// @param times  How many times it is halved.
/// @return It.
static size_t halved(const uint32_t side, const size_t times) {
    return side >> times > 0 ? side >> times : 1;
}

/// Replacement for FUN_1402b08b0 (see MakeTexture): a picture we know is mended first, and its smaller versions made
/// from it.
///
/// @param loader  Passed on.
/// @param job     Passed on.
static void make_texture_detour(uint8_t* loader, void* job) {
    const int which = which_picture(loader);
    if (which >= 0) {
        const Known* known = &KNOWN[which];
        Picture pictures[MOST_MIPS];
        memcpy(pictures, loader + LOADER_PICTURES, known->mips * sizeof pictures[0]);
        bool there = true;
        for (size_t i = 0; i < known->mips; i++) {
            there = there && pictures[i].pitch >= halved(known->width, i) * 4 &&
                wsmod_memory_readable(pictures[i].pixels, pictures[i].pitch * halved(known->height, i));
        }
        if (there && mend(known, &pictures[0])) {
            for (size_t i = 1; i < known->mips; i++) {
                wsmod_nebula_halve(pictures[i - 1].pixels, pictures[i - 1].pitch, pictures[i].pixels,
                                   pictures[i].pitch, halved(known->width, i - 1), halved(known->height, i - 1));
            }
            wsmod_log("skybox: %s picture smoothed", known->name);
        }
        else {
            wsmod_log("skybox: %s picture could not be smoothed, it stays as it is", known->name);
        }
    }
    g_real_make_texture(loader, job);
}

/// Checks the bytes, then hooks both.
bool wsmod_nebula_install() {
    if (!wsmod_game_image_matches_pattern(MAKE_TEXTURE_RVA, MAKE_TEXTURE_START) ||
        !wsmod_game_image_matches_pattern(UNPACK_RVA, UNPACK_START)) {
        return false;
    }
    WSModHookList hooks = {};
    wsmod_hook_list_add(&hooks, MAKE_TEXTURE_RVA, (void*)make_texture_detour, (void**)&g_real_make_texture);
    wsmod_hook_list_add(&hooks, UNPACK_RVA, (void*)unpack_detour, (void**)&g_real_unpack);
    return wsmod_hook_list_install(&hooks, "skybox");
}
