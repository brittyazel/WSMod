// com.c - the interface IDs WSMod asks for (see com.h)
//
// SPDX-License-Identifier: MIT
// Part of WSMod. See the LICENSE file in the repository root.

#include "com.h"

const GUID WSMOD_IID_ID3D11_DEVICE_CONTEXT1 = {
        .Data1 = 0xbb2c6faa, .Data2 = 0xb5fb, .Data3 = 0x4082, .Data4 = {0x8e, 0x6b, 0x38, 0x8b, 0x8c, 0xfa, 0x90, 0xe1}
    };

const GUID WSMOD_IID_ID3D11_TEXTURE2D = {
        .Data1 = 0x6f15aaf2, .Data2 = 0xd208, .Data3 = 0x4e89, .Data4 = {0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c}
    };

const GUID WSMOD_IID_DXGI_DEVICE = {
        .Data1 = 0x54ec77fa, .Data2 = 0x1377, .Data3 = 0x44e6, .Data4 = {0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c}
    };
