// Copyright 2025-2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdint.h>
#include "kernels_yuv.h"

// BT.601 x128, U and V rows sum to 0 (grey -> neutral chroma), Y row sums to 128 (full range)
static const int8_t a = 38, b = 75, c = 15;
#if (CONFIG_APPLY_YUV_GAMMA)
// chroma x1.75, as Y gets the gamma (camera_isp_yuv_gamma_rows)
static const int8_t d = -38, e = -74, f = 112;
static const int8_t g = 112, h = -94, i = -18;
#else
static const int8_t d = -22, e = -42, f = 64;
static const int8_t g = 64, h = -54, i = -10;
#endif

// white balance gains in Q6 (1.531, 1.0, 1.594) and offsets k = 128 - 128 / gain (signed int8 domain)
static const int8_t WB_GR = 98, WB_GG = 64, WB_GB = 102;
#if (CONFIG_APPLY_YUV_GAMMA)
// black level 16 subtracted too: k - 16
static const int8_t WB_KR = 28, WB_KG = -16, WB_KB = 32;
#else
static const int8_t WB_KR = 44, WB_KG = 0, WB_KB = 48;
#endif

// block in vR: row 0 is R G R G ..., row 1 is G B G B ...
const int8_t kernels_yuv422_wb_g[32] ALIGNED_4 = {
    WB_GR, WB_GG, WB_GR, WB_GG, WB_GR, WB_GG, WB_GR, WB_GG,
    WB_GR, WB_GG, WB_GR, WB_GG, WB_GR, WB_GG, WB_GR, WB_GG,
    WB_GG, WB_GB, WB_GG, WB_GB, WB_GG, WB_GB, WB_GG, WB_GB,
    WB_GG, WB_GB, WB_GG, WB_GB, WB_GG, WB_GB, WB_GG, WB_GB,
};
const int8_t kernels_yuv422_wb_k[32] ALIGNED_4 = {
    WB_KR, WB_KG, WB_KR, WB_KG, WB_KR, WB_KG, WB_KR, WB_KG,
    WB_KR, WB_KG, WB_KR, WB_KG, WB_KR, WB_KG, WB_KR, WB_KG,
    WB_KG, WB_KB, WB_KG, WB_KB, WB_KG, WB_KB, WB_KG, WB_KB,
    WB_KG, WB_KB, WB_KG, WB_KB, WB_KG, WB_KB, WB_KG, WB_KB,
};

const int8_t kernels_yuv422[16*32] ALIGNED_4 = {
    // kernels_yuv_v6
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, g, h, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, i, 0, 0,
    // kernels_yuv_y7
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, a, b,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, c,
    // kernels_yuv_u6
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, d, e, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, f, 0, 0,
    // kernels_yuv_y6
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, a, b, 0, 0,   
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, c, 0, 0,
    // kernels_yuv_v4
    0, 0, 0, 0, 0, 0, 0, 0, g, h, 0, 0, 0, 0, 0, 0,  
    0, 0, 0, 0, 0, 0, 0, 0, 0, i, 0, 0, 0, 0, 0, 0, 
    // kernels_yuv_y5
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, a, b, 0, 0, 0, 0, 
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, c, 0, 0, 0, 0,  
    // kernels_yuv_u4
    0, 0, 0, 0, 0, 0, 0, 0, d, e, 0, 0, 0, 0, 0, 0,  
    0, 0, 0, 0, 0, 0, 0, 0, 0, f, 0, 0, 0, 0, 0, 0,
    // kernels_yuv_y4
    0, 0, 0, 0, 0, 0, 0, 0, a, b, 0, 0, 0, 0, 0, 0,  
    0, 0, 0, 0, 0, 0, 0, 0, 0, c, 0, 0, 0, 0, 0, 0,
    // kernels_yuv_v2
    0, 0, 0, 0, g, h, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 
    0, 0, 0, 0, 0, i, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 
    // kernels_yuv_y3
    0, 0, 0, 0, 0, 0, a, b, 0, 0, 0, 0, 0, 0, 0, 0, 
    0, 0, 0, 0, 0, 0, 0, c, 0, 0, 0, 0, 0, 0, 0, 0, 
    // kernels_yuv_u2
    0, 0, 0, 0, d, e, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 
    0, 0, 0, 0, 0, f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    // kernels_yuv_y2
    0, 0, 0, 0, a, b, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 
    0, 0, 0, 0, 0, c, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    // kernels_yuv_v0,
    g, h, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, i, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    // kernels_yuv_y1, 
    0, 0, a, b, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, c, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    // kernels_yuv_u0, 
    d, e, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, f, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    // kernels_yuv_y0,
    a, b, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, c, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

const int16_t kernels_yuv422_sat[16] ALIGNED_4 = {
    7,7,7,7,
    7,7,7,7,
    7,7,7,7,
    7,7,7,7,
};

// Y gamma (CONFIG_APPLY_YUV_GAMMA): 255 * clip(y / 239, 0, 1) ^ (1 / 1.8) - 128, y = x + 128,
// indexed by the raw int8 byte x (entry b holds y = b + 128 mod 256)
const uint8_t kernels_yuv422_gamma[256] ALIGNED_4 = {
    0x34, 0x35, 0x36, 0x37, 0x37, 0x38, 0x39, 0x3A, 0x3A, 0x3B, 0x3C, 0x3D, 0x3D, 0x3E, 0x3F, 0x40,
    0x40, 0x41, 0x42, 0x43, 0x43, 0x44, 0x45, 0x46, 0x46, 0x47, 0x48, 0x48, 0x49, 0x4A, 0x4B, 0x4B,
    0x4C, 0x4D, 0x4D, 0x4E, 0x4F, 0x50, 0x50, 0x51, 0x52, 0x52, 0x53, 0x54, 0x54, 0x55, 0x56, 0x56,
    0x57, 0x58, 0x58, 0x59, 0x5A, 0x5B, 0x5B, 0x5C, 0x5D, 0x5D, 0x5E, 0x5F, 0x5F, 0x60, 0x60, 0x61,
    0x62, 0x62, 0x63, 0x64, 0x64, 0x65, 0x66, 0x66, 0x67, 0x68, 0x68, 0x69, 0x6A, 0x6A, 0x6B, 0x6B,
    0x6C, 0x6D, 0x6D, 0x6E, 0x6F, 0x6F, 0x70, 0x70, 0x71, 0x72, 0x72, 0x73, 0x74, 0x74, 0x75, 0x75,
    0x76, 0x77, 0x77, 0x78, 0x78, 0x79, 0x7A, 0x7A, 0x7B, 0x7B, 0x7C, 0x7D, 0x7D, 0x7E, 0x7E, 0x7F,
    0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F, 0x7F,
    0x80, 0x8C, 0x92, 0x96, 0x9A, 0x9E, 0xA1, 0xA4, 0xA7, 0xA9, 0xAC, 0xAE, 0xB0, 0xB3, 0xB5, 0xB7,
    0xB9, 0xBB, 0xBD, 0xBE, 0xC0, 0xC2, 0xC4, 0xC5, 0xC7, 0xC9, 0xCA, 0xCC, 0xCD, 0xCF, 0xD1, 0xD2,
    0xD3, 0xD5, 0xD6, 0xD8, 0xD9, 0xDA, 0xDC, 0xDD, 0xDE, 0xE0, 0xE1, 0xE2, 0xE4, 0xE5, 0xE6, 0xE7,
    0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xFA,
    0xFB, 0xFC, 0xFD, 0xFE, 0xFF, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A,
    0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19,
    0x1A, 0x1B, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F, 0x20, 0x21, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27,
    0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x30, 0x31, 0x32, 0x33, 0x33,
};
