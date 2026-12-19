// lighting_shaders - which of the game's pixel shaders draw its lighting
//
// The checksums of every variant of FillPS (2), LightSunSkyPS (96) and LightPS (30) in the game's
// Shaders/*.ps_4_0.sho files, sorted for a binary search, with LightSunSkyPS's variant number (its place in the
// file). Made with tools/frame_map.py's shader_names(). From fxc's disassembly of all 96: variants 48-95 read the
// hardware depth and linearise it with cb0[2], variants 0-47 read a depth that is already linear; the odd variants
// multiply the sky light by the G-buffer's ambient occlusion (t2.w), and each even one is the same shader without
// that multiply.
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "lighting_shaders.h"

#include <string.h>

typedef struct {
    const char checksum[17]; // 16 bytes, and the literal's terminator
    WSModLightingRole role;
    int8_t variant; // LightSunSkyPS's variant number, -1 for the others
} Shader;

static constexpr Shader SHADERS[] = {
        {
            .checksum = "\x00\x83\x8f\x34\xfd\xf3\xde\x36\x84\x88\x5e\x6a\xce\x84\xcc\xbd",
            .role = WSMOD_LIGHTING_SUN, .variant = 44
        },
        {
            .checksum = "\x01\x6e\xd4\xbe\x87\xf9\x1c\xa9\x97\x4c\x4f\x71\x5d\xc5\x1a\x19",
            .role = WSMOD_LIGHTING_SUN, .variant = 40
        },
        {
            .checksum = "\x02\x48\xe0\xf7\x1d\x0d\xaf\x48\x25\xad\x32\x83\x5b\x2e\x1c\xdc",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 48
        },
        {
            .checksum = "\x03\x21\x0d\x6a\x6f\x56\x53\x6e\x91\xc6\xbf\x57\xe7\xbd\x2e\xde",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#25
        {
            .checksum = "\x04\xe1\x0b\x72\x1b\xba\x8d\xa6\xe2\xaf\x8b\xfb\xa0\xa8\x58\x38",
            .role = WSMOD_LIGHTING_SUN, .variant = 20
        },
        {
            .checksum = "\x06\xd4\xef\x67\x03\xdd\x49\xb2\x8d\xbb\x57\x01\xbe\xde\x11\xb2",
            .role = WSMOD_LIGHTING_SUN, .variant = 8
        },
        {
            .checksum = "\x07\x6b\x90\x68\xb7\x80\x43\x25\x95\xac\xc0\xca\xc7\xec\x3d\x42",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 81
        },
        {
            .checksum = "\x09\xe4\x49\x52\xc5\x3c\x5b\xba\x47\xee\xa3\xa5\xa4\xc8\x56\x9a",
            .role = WSMOD_LIGHTING_SUN, .variant = 46
        },
        {
            .checksum = "\x0a\x09\x23\x12\xc9\x12\x5c\x61\x2d\xf2\x14\xc6\xaf\xf8\x57\x5e",
            .role = WSMOD_LIGHTING_SUN, .variant = 13
        },
        {
            .checksum = "\x0a\x24\x62\xc6\x9d\x3e\xd1\x53\xd1\xea\x50\x8d\x23\x6c\xd7\x42",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#0
        {
            .checksum = "\x0b\x2d\x13\x1b\x24\xb9\xfb\x4b\x97\xd8\xfa\x3f\x9a\x60\x45\xda",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 49
        },
        {
            .checksum = "\x11\x9a\xd7\xdc\x44\xc3\x95\xf8\xef\xd7\xae\x94\xf1\xdd\x51\x3d",
            .role = WSMOD_LIGHTING_SUN, .variant = 27
        },
        {
            .checksum = "\x12\xf9\x97\xf3\x0d\xc8\xe3\xed\xfc\x73\x6a\x48\xe5\xee\x4c\x04",
            .role = WSMOD_LIGHTING_SUN, .variant = 38
        },
        {
            .checksum = "\x14\xc4\xa4\x16\xe8\x50\xa1\xe1\xfa\x08\x35\xd1\x0e\xde\x2e\x39",
            .role = WSMOD_LIGHTING_SUN, .variant = 7
        },
        {
            .checksum = "\x15\xe3\xca\xfb\x11\xc6\x4f\x26\xbf\x4f\x1d\xe8\x7c\x75\x68\xab",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 69
        },
        {
            .checksum = "\x16\x5d\x1b\xd2\x4d\xbc\xea\x50\x98\xeb\xea\xea\xfe\xe4\xab\xa7",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 57
        },
        {
            .checksum = "\x16\x8a\x36\xce\xb9\x23\x3c\x3d\x43\x22\x31\xe6\x69\xe9\x33\x2a",
            .role = WSMOD_LIGHTING_SUN, .variant = 19
        },
        {
            .checksum = "\x18\xc9\xc0\x78\xa3\x5a\xe9\x70\x06\xe4\x01\x45\x94\x0c\xc6\x6a",
            .role = WSMOD_LIGHTING_SUN, .variant = 39
        },
        {
            .checksum = "\x19\x41\xb9\xd1\x06\x1d\xf5\x1b\xdd\xe8\x9f\xad\xfb\x88\x51\xa7",
            .role = WSMOD_LIGHTING_SUN, .variant = 0
        },
        {
            .checksum = "\x1b\x75\x77\x2c\x98\x27\x54\x4b\x23\x82\x68\x81\xe0\x59\x63\x84",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#4
        {
            .checksum = "\x1c\x47\xdf\xdb\x35\x6d\x0d\x88\x92\x6d\x55\x85\x3f\x44\xd4\xa1",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 80
        },
        {
            .checksum = "\x26\x85\xc3\x5a\x57\x5a\xf4\x1d\x6e\x5e\xc6\x39\xbf\xdf\x7b\x7a",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 56
        },
        {
            .checksum = "\x29\xd4\x7a\xce\x37\x65\xd8\x41\x6a\x3e\x6e\xc1\x09\xc4\x6d\x10",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 83
        },
        {
            .checksum = "\x2b\x82\x27\xd9\xef\x60\x73\x60\xa7\x46\x92\x6e\xb0\x06\x76\xd5",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#3
        {
            .checksum = "\x2d\x86\x86\x80\xb8\x36\x4a\x66\xf0\xdb\x76\xbd\x02\x7c\xff\xd6",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 77
        },
        {
            .checksum = "\x2e\xa8\x5a\x8f\xb4\x02\x7f\xf6\xb4\xae\x31\x5d\xc3\x65\x41\x1e",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 90
        },
        {
            .checksum = "\x2e\xab\xf3\xc0\xa6\x41\x81\x4b\xb4\xb7\x2c\x5c\xcd\xe4\xfb\x88",
            .role = WSMOD_LIGHTING_SUN, .variant = 32
        },
        {
            .checksum = "\x2e\xff\x04\xcc\x52\xea\x9d\xe3\x1e\x10\x86\x9d\x7c\xf1\xa8\xb0",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 91
        },
        {
            .checksum = "\x31\x18\x64\xf5\xd5\x6e\xed\x26\x3e\x94\x35\x2d\x37\xdc\x27\xec",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#21
        {
            .checksum = "\x32\xee\x16\x50\xeb\x64\x7d\x3f\x34\x8d\x2d\x24\xf3\xba\x0f\xd9",
            .role = WSMOD_LIGHTING_SUN, .variant = 45
        },
        {
            .checksum = "\x37\x68\x60\xb1\x74\xd4\x68\x7a\x73\xd1\xf1\x00\xed\x34\x7b\xbf",
            .role = WSMOD_LIGHTING_FILL, .variant = -1
        }, // FillPS#1
        {
            .checksum = "\x43\xf2\xb9\x47\x51\xd9\x88\x48\x68\x12\x0c\xac\xaf\xea\xa2\x1d",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 66
        },
        {
            .checksum = "\x44\x42\xcb\x8d\x41\x0c\x3e\xef\xe3\x9d\x84\x37\x11\x6f\x9e\x20",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#7
        {
            .checksum = "\x45\x22\x2c\x9c\x66\x0d\x27\x8c\xc4\x28\x42\x45\x80\x90\x9e\x1f",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 50
        },
        {
            .checksum = "\x46\x03\xef\x53\xcb\xcc\x5c\xda\x7d\x54\xcd\x53\xf2\x8e\xdd\x87",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 78
        },
        {
            .checksum = "\x4a\x8e\xf0\xd1\x75\xe4\x61\x96\x78\x75\x3c\xeb\xfa\x5f\x16\x39",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#24
        {
            .checksum = "\x4d\x9f\x8a\xce\x7b\x37\xf9\xb6\x40\xcf\xb7\x5f\x86\xd5\x67\x9f",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 62
        },
        {
            .checksum = "\x4f\xfd\xd5\x98\xbb\x17\x4a\x0f\x1a\x89\x96\xab\x5e\xa7\xa5\xfa",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#5
        {
            .checksum = "\x51\x5a\x24\x16\xef\x63\xf3\x44\xbc\xc3\xe6\x86\x80\x85\x97\xaa",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 76
        },
        {
            .checksum = "\x51\x8a\x09\x34\x12\xab\x12\xc0\x39\xc4\xe4\x11\xbd\x75\x06\x72",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 63
        },
        {
            .checksum = "\x51\xa3\x9c\x63\xe9\x15\x82\x94\xa1\xb4\x5a\x44\xbe\xff\x24\xa6",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 68
        },
        {
            .checksum = "\x53\x86\x8f\x07\xc4\x83\x8d\x5f\xfa\x13\x9d\x5d\xbc\xaf\x9a\x04",
            .role = WSMOD_LIGHTING_SUN, .variant = 14
        },
        {
            .checksum = "\x56\xb3\xff\xed\x84\x65\x84\x96\xf8\xbf\x03\xae\x43\x7a\xa6\xf0",
            .role = WSMOD_LIGHTING_SUN, .variant = 28
        },
        {
            .checksum = "\x57\x2c\x16\x94\xfa\xa2\x84\xb6\x99\x23\xe6\x3d\x43\x68\x6b\x0b",
            .role = WSMOD_LIGHTING_SUN, .variant = 1
        },
        {
            .checksum = "\x57\x58\x82\x13\xdd\xa6\xbf\xd9\xa4\x06\xf5\xb4\x12\xfa\xb3\xe2",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#11
        {
            .checksum = "\x58\x58\x5a\xe1\xb9\x3c\xf5\x62\xbb\x1e\x8d\xa5\xcb\xbc\x6b\xca",
            .role = WSMOD_LIGHTING_SUN, .variant = 25
        },
        {
            .checksum = "\x59\x01\xd3\xb1\xd8\x23\x67\x49\x38\x8b\x92\xae\xde\xca\xd0\xad",
            .role = WSMOD_LIGHTING_SUN, .variant = 6
        },
        {
            .checksum = "\x5a\x38\x9a\xfc\x27\x76\x71\x13\xeb\x16\xb1\x1f\x6b\xc8\x0b\x18",
            .role = WSMOD_LIGHTING_SUN, .variant = 5
        },
        {
            .checksum = "\x5b\x42\x83\xc1\x57\xdc\xe5\xd8\x99\x8c\xf3\x02\x96\x55\x5f\x29",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#20
        {
            .checksum = "\x5d\x60\xec\x62\xff\xf0\x5d\x99\xdd\x33\xa5\xdc\x20\xff\x86\xa5",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 54
        },
        {
            .checksum = "\x5e\x6f\xd0\xc2\x7e\xe1\xfa\xbb\xe7\x0f\xbb\x25\x1c\x8d\x40\xb2",
            .role = WSMOD_LIGHTING_SUN, .variant = 3
        },
        {
            .checksum = "\x5f\x6e\x35\xd5\x6a\x60\x5f\xe0\x33\x48\x06\x7d\xed\xd6\x74\x54",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#27
        {
            .checksum = "\x60\x9f\x90\x7d\x4d\xe7\xf8\x92\xe0\xe7\x26\xdb\x37\xd8\x06\x8b",
            .role = WSMOD_LIGHTING_SUN, .variant = 11
        },
        {
            .checksum = "\x61\xe9\x1e\x3f\xb5\xe1\xb0\x6e\x0a\x54\x5b\x79\x6a\xd2\x26\xf9",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 95
        },
        {
            .checksum = "\x64\x6a\x0d\x94\x40\xa7\x41\x18\xd2\xd1\xde\xd4\x32\x44\x97\x30",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 70
        },
        {
            .checksum = "\x68\x4b\xcf\x04\xe8\x49\x0f\x49\x60\x79\x50\x52\x68\xc3\xb9\xa2",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 88
        },
        {
            .checksum = "\x69\x47\xd5\x4b\x4a\xb2\xe5\xd7\xb3\xaa\xf5\xa7\x80\xbc\x06\xb0",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#29
        {
            .checksum = "\x69\xfc\x04\xc6\x3d\x12\x23\xe2\x9b\xd6\x9d\x99\xb9\x3e\x9c\x74",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 94
        },
        {
            .checksum = "\x6a\x9c\x9d\xbd\xd2\x0b\x92\x4f\xbb\x7c\x9c\x68\x4b\xcd\xce\x66",
            .role = WSMOD_LIGHTING_SUN, .variant = 9
        },
        {
            .checksum = "\x6d\xea\x0c\xef\xaa\xa5\x6d\xf7\x62\x36\xfb\x4f\x81\x79\x3d\xd0",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 58
        },
        {
            .checksum = "\x6e\xdc\x62\xab\x91\x9b\xf2\xe3\x43\x67\x6e\xa1\x33\x32\x4d\xcd",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#19
        {
            .checksum = "\x71\x71\xf0\x41\xfe\x32\x54\xd0\xde\x12\xa7\xca\x79\xb1\xfb\xd9",
            .role = WSMOD_LIGHTING_SUN, .variant = 43
        },
        {
            .checksum = "\x71\xe5\x44\xf6\x0d\xed\xc1\x82\xf2\x70\xf8\xad\xa5\xf2\x12\x6a",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#23
        {
            .checksum = "\x7e\x71\x47\xcd\xd4\xe3\x62\x76\xc4\x3e\xb0\x10\x71\x0b\x29\xef",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#12
        {
            .checksum = "\x7f\x60\x55\x09\xc9\xdf\xa0\xae\x56\x63\xff\x5a\xaa\x62\x66\xb3",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 92
        },
        {
            .checksum = "\x80\xe1\xe2\x03\x82\xd5\x3e\xd9\x80\x93\x15\xfc\xce\x51\x64\x8b",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 93
        },
        {
            .checksum = "\x84\x8f\x95\x48\x1a\xfe\x25\x75\x55\x0c\x11\x37\x9f\xb8\xed\x3c",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#2
        {
            .checksum = "\x89\x15\x7f\x24\xf4\x9e\x45\xe7\xc4\x79\x3d\x05\x5e\x2b\x64\x4c",
            .role = WSMOD_LIGHTING_SUN, .variant = 4
        },
        {
            .checksum = "\x8a\x01\x0e\x63\x09\xcd\x09\xe3\x77\xa0\xbe\x92\x29\x6d\xc0\x86",
            .role = WSMOD_LIGHTING_SUN, .variant = 34
        },
        {
            .checksum = "\x8b\x96\x15\x1e\x2e\x5f\xf4\x3e\x5d\x02\x8f\x2c\x27\x14\x6c\x40",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 52
        },
        {
            .checksum = "\x8c\x57\x05\xbb\x3b\xbb\x5b\x0a\x5e\x04\xf4\xe1\x94\x8a\x4a\xe4",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 72
        },
        {
            .checksum = "\x8e\x27\x0e\xc6\xa3\x23\xe3\x3d\xb7\x67\x85\x3a\x75\x0e\x55\x34",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 79
        },
        {
            .checksum = "\x8f\x3b\x65\x7a\x37\x66\x30\x8a\x0c\xae\x9d\x18\xd6\x07\x12\x66",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 75
        },
        {
            .checksum = "\x8f\x6c\xd0\x84\x11\x2e\x50\x2e\x60\x2e\x45\x94\x56\x15\xf7\xdc",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 71
        },
        {
            .checksum = "\x90\x35\x3e\x5a\x42\x05\x6c\xe6\xa9\x9d\xa1\x2b\xf9\x17\x22\xba",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 73
        },
        {
            .checksum = "\x91\x33\x51\x1e\x49\x64\x00\x75\xb3\x36\xd5\x7c\xe7\xda\x7b\xc8",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#15
        {
            .checksum = "\x92\x65\x54\xf5\x24\xb9\xd2\x71\xf1\x26\xa8\x7b\x73\x3a\x6d\x0a",
            .role = WSMOD_LIGHTING_SUN, .variant = 16
        },
        {
            .checksum = "\x93\x0f\x3c\x57\xd3\xfd\x39\x9b\xbb\x75\xe4\x64\x1a\x6b\x95\x9f",
            .role = WSMOD_LIGHTING_SUN, .variant = 22
        },
        {
            .checksum = "\x93\x16\xb4\x83\x32\xce\xed\x7d\xeb\xb4\x78\x75\x81\xea\x8d\xa6",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#6
        {
            .checksum = "\x94\xb2\xf1\x08\x23\x83\x82\x4c\x15\xae\x30\xab\xab\xc7\xa4\xcf",
            .role = WSMOD_LIGHTING_SUN, .variant = 30
        },
        {
            .checksum = "\x95\x49\xf3\xec\xdf\xe1\xe8\xbe\x38\xb1\x7a\x15\x5b\xdf\x3c\xc3",
            .role = WSMOD_LIGHTING_SUN, .variant = 37
        },
        {
            .checksum = "\x99\x52\x1f\x19\xe6\x1d\x1e\xca\x76\x98\xd5\x27\x9e\x51\x1a\x4b",
            .role = WSMOD_LIGHTING_SUN, .variant = 26
        },
        {
            .checksum = "\x9e\xb4\xa0\xc5\x0e\x3c\x1f\x80\x62\xa2\xd4\xaf\x10\x63\xf8\x2b",
            .role = WSMOD_LIGHTING_SUN, .variant = 17
        },
        {
            .checksum = "\x9f\x61\xeb\xd4\xfa\x82\xb2\x3e\xc6\xe7\xc8\x31\x1d\x63\x54\x1e",
            .role = WSMOD_LIGHTING_SUN, .variant = 31
        },
        {
            .checksum = "\x9f\xd0\x58\xbb\x3e\x3f\x2f\x9a\x17\x77\x11\x01\x32\x33\xba\x39",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 59
        },
        {
            .checksum = "\xa1\x09\x57\xc3\xee\x2b\xd3\x86\x24\xc9\x21\x56\x43\xb3\x0f\x51",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 60
        },
        {
            .checksum = "\xa2\x5b\x86\x71\x09\xc8\x34\xce\x12\xbf\x77\x8c\x8f\xf7\x26\xe9",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#28
        {
            .checksum = "\xa4\x66\xd9\x55\x52\x7a\x1d\x0b\x46\x14\xf5\x3a\xad\x22\x14\x5b",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 53
        },
        {
            .checksum = "\xa7\x80\xfe\xcb\x38\x6f\x6d\x52\x56\x9b\x0c\x95\x34\x51\xe9\x8f",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 86
        },
        {
            .checksum = "\xa8\x9d\x81\xe4\xff\xc8\x95\xd5\x4b\xf6\xfc\xbf\x02\x3e\x60\xd4",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 85
        },
        {
            .checksum = "\xa9\xc5\x48\xac\xf3\x35\x6c\xa3\x18\x11\x46\xb9\xdd\x79\x07\x92",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 65
        },
        {
            .checksum = "\xac\x8c\x69\x34\x9d\x5c\x5e\xb3\x21\xa2\x7e\xe8\x23\xcc\xb2\x07",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 61
        },
        {
            .checksum = "\xad\xae\x7d\x06\xcf\x5f\x1c\x85\xb7\xba\x96\xe9\x92\x0a\xfc\x72",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#26
        {
            .checksum = "\xaf\x6f\x27\x3e\xe9\x2c\xde\xa7\xf6\x5b\x49\xcc\xf2\x4f\x8a\x9b",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 67
        },
        {
            .checksum = "\xbe\xae\x54\x41\x26\xc9\xc4\x69\x69\x3a\x5f\xa1\xa4\xa3\x4f\xa2",
            .role = WSMOD_LIGHTING_SUN, .variant = 23
        },
        {
            .checksum = "\xbe\xbf\x65\xd3\xb5\xda\x74\x30\x7f\x99\xcd\xe6\xb3\x9b\x4c\x3a",
            .role = WSMOD_LIGHTING_SUN, .variant = 29
        },
        {
            .checksum = "\xc0\xb5\xaa\xde\x3b\xd5\x74\x37\x5b\x6c\xf2\xa4\xae\x4a\x51\xcc",
            .role = WSMOD_LIGHTING_SUN, .variant = 42
        },
        {
            .checksum = "\xc2\xe6\x3f\x63\xa2\x02\xd7\xf9\x9f\x90\x23\x68\x50\xe7\x76\x56",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 89
        },
        {
            .checksum = "\xc4\xf3\xdd\x51\x09\xa7\x22\x29\x1e\x06\xc8\xe3\x1a\xcb\x59\x23",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#1
        {
            .checksum = "\xc6\x5d\x69\xea\x84\x6f\x85\x7b\xe2\xdd\x18\xaf\x31\xc2\x3d\x97",
            .role = WSMOD_LIGHTING_SUN, .variant = 18
        },
        {
            .checksum = "\xc6\x9a\xbb\xcd\x63\x94\x27\xa6\x89\xc8\x1b\x1e\xfa\xbf\x46\xd2",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 55
        },
        {
            .checksum = "\xcb\x81\xa9\x4a\x89\x03\x09\xe9\x2f\xd4\x57\x99\xb1\x64\xb4\x6c",
            .role = WSMOD_LIGHTING_SUN, .variant = 35
        },
        {
            .checksum = "\xcb\xd3\x2c\x2a\xde\xb3\x3b\xad\x7d\x2a\x67\x6d\xe4\x3f\x4e\xc9",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#14
        {
            .checksum = "\xcc\x7e\x8d\xdc\xd0\xd5\xbc\xcc\x0c\xa5\x50\xab\x9d\x1e\x7e\x9b",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#22
        {
            .checksum = "\xd0\x1d\x1c\x90\x6b\xc1\x11\x84\x8f\xa8\x3b\x5c\x84\xa9\x6e\x83",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#8
        {
            .checksum = "\xd0\x34\xfb\x80\x3a\xaf\xe3\x2d\x71\x97\xd6\x8f\xb5\xd0\x83\x55",
            .role = WSMOD_LIGHTING_SUN, .variant = 24
        },
        {
            .checksum = "\xd1\x62\x84\x94\x6e\x82\x01\x4e\xeb\x3f\x0b\x54\x35\x11\x78\xe5",
            .role = WSMOD_LIGHTING_SUN, .variant = 41
        },
        {
            .checksum = "\xd2\xab\xdc\xaf\x35\xc6\x0c\xbc\x66\xc1\xe0\x28\x36\xa5\x3d\x03",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#10
        {
            .checksum = "\xd3\xe4\x32\x22\x28\x0a\xa2\x07\xed\xf8\x54\x43\x0a\x21\x86\x62",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 82
        },
        {
            .checksum = "\xd4\x49\x9b\x60\x92\xe4\x92\xf2\xb7\x04\x1e\xc0\x12\x27\x2f\x13",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 51
        },
        {
            .checksum = "\xd5\x50\x50\x73\x12\x89\x45\x0b\x31\x70\xc4\x9a\x92\x6b\x91\x75",
            .role = WSMOD_LIGHTING_SUN, .variant = 12
        },
        {
            .checksum = "\xd7\xc1\xdc\xe0\xd4\x56\x45\xed\xb1\x59\xad\xfa\x6c\x43\xb0\xab",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 84
        },
        {
            .checksum = "\xd8\x1f\x78\x0d\x9d\x27\x8d\xb3\x61\x86\x50\x03\x79\xe6\x39\x91",
            .role = WSMOD_LIGHTING_SUN, .variant = 36
        },
        {
            .checksum = "\xd8\xfa\xa3\x79\x29\x7a\xa6\x9b\x22\xc2\x83\x65\x7f\xfc\x85\x42",
            .role = WSMOD_LIGHTING_SUN, .variant = 2
        },
        {
            .checksum = "\xdc\x56\xc0\x5d\xf6\x39\xb1\x44\xa3\x05\x4a\x65\xf0\xfd\x89\xa5",
            .role = WSMOD_LIGHTING_FILL, .variant = -1
        }, // FillPS#0
        {
            .checksum = "\xdd\x10\xfc\xbf\xbd\x1d\x86\xbb\x2f\xe9\x3b\xdf\xfc\x6a\xeb\x6c",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#16
        {
            .checksum = "\xe0\xcc\xca\xab\x8e\x3a\x90\x36\x62\x3f\xf4\x3c\x29\x93\x63\x2b",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#9
        {
            .checksum = "\xe2\x27\xb5\xe0\xa1\xae\xaf\xc7\x07\xca\xf0\xe2\xee\x2c\xe1\xf8",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#18
        {
            .checksum = "\xe8\x75\x7c\xea\x94\x08\x96\x5c\xac\x21\x0e\x07\x59\xd1\x1f\xbf",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 87
        },
        {
            .checksum = "\xea\x4c\xba\x8c\x82\xea\x7e\x44\xe9\x15\xab\x93\x04\x47\x43\x99",
            .role = WSMOD_LIGHTING_SUN, .variant = 47
        },
        {
            .checksum = "\xeb\x02\x2f\x16\x10\xd8\xa0\x34\xee\x9f\xce\x14\xc6\x56\x3e\x93",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 74
        },
        {
            .checksum = "\xed\x99\x99\x72\xd1\x47\x0d\x50\xad\x4b\xc0\x6d\xf2\xe0\xc1\x74",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#17
        {
            .checksum = "\xf0\xfa\x6e\xe1\x39\x94\x16\xd3\x82\x5d\x6e\xef\x9d\xae\xc4\x81",
            .role = WSMOD_LIGHTING_POINT, .variant = -1
        }, // LightPS#13
        {
            .checksum = "\xf3\x67\xf8\xe9\xe8\x12\xd4\x4c\xcd\xdb\xac\x18\x71\x05\x71\x35",
            .role = WSMOD_LIGHTING_SUN, .variant = 15
        },
        {
            .checksum = "\xf5\xaf\x73\x7c\xf5\xac\xf9\x9c\x17\xde\x9a\xe3\x04\x1d\xdb\x27",
            .role = WSMOD_LIGHTING_SUN, .variant = 21
        },
        {
            .checksum = "\xf7\xc7\x9b\x49\xdf\xd3\x36\x0e\x59\x52\xf5\x98\x2a\x19\x9a\xc2",
            .role = WSMOD_LIGHTING_SUN, .variant = 33
        },
        {
            .checksum = "\xf8\xff\x2e\xc4\xc9\x32\x17\x74\x31\x7f\x2b\x24\x98\x3a\xab\x2f",
            .role = WSMOD_LIGHTING_SUN, .variant = 10
        },
        {
            .checksum = "\xfa\x60\x18\x07\x72\x20\xfb\xc0\xc4\xbd\xed\x04\x43\x74\xab\x49",
            .role = WSMOD_LIGHTING_SUN_DEPTH, .variant = 64
        },
    };

/// Looks the bytecode's DXBC checksum up in SHADERS, which is sorted by it: a binary search.
WSModLightingShader wsmod_lighting_shader(const void* bytecode, const size_t size) {
    const WSModLightingShader none = {.role = WSMOD_LIGHTING_NONE, .variant = -1};
    if (!bytecode || size < 20 || memcmp(bytecode, "DXBC", 4) != 0) {
        return none;
    }
    const unsigned char* checksum = (const unsigned char*)bytecode + 4;
    size_t low = 0;
    size_t high = sizeof SHADERS / sizeof SHADERS[0];
    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        const int order = memcmp(checksum, SHADERS[middle].checksum, 16);
        if (order == 0) {
            const WSModLightingShader found = {.role = SHADERS[middle].role, .variant = SHADERS[middle].variant};
            return found;
        }
        if (order < 0) {
            high = middle;
        }
        else {
            low = middle + 1;
        }
    }
    return none;
}
