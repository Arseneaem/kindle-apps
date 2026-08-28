// vncviewer — contrast / dithering filters for VNC framebuffer → EPDC.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "filters.h"
#include "app_state.h"
#include <algorithm>
#include <string.h>
#include <stdlib.h>

static unsigned char contrast_lut[3][256];

static const int bayer4x4[4][4] = {
    {   0, 128,  32, 160 },
    { 192,  64, 224,  96 },
    {  48, 176,  16, 144 },
    { 240, 112, 208,  80 }
};

static const int bayer8x8[8][8] = {
    {  0, 32,  8, 40,  2, 34, 10, 42 },
    { 48, 16, 56, 24, 50, 18, 58, 26 },
    { 12, 44,  4, 36, 14, 46,  6, 38 },
    { 60, 28, 52, 20, 62, 30, 54, 22 },
    {  3, 35, 11, 43,  1, 33,  9, 41 },
    { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47,  7, 39, 13, 45,  5, 37 },
    { 63, 31, 55, 23, 61, 29, 53, 21 }
};

static const int halftone4x4[4][4] = {
    { 190,  60,  80, 170 },
    { 130,   0,  20, 140 },
    { 110,  90,  70, 160 },
    { 210, 230, 240, 250 }
};

void init_contrast_luts() {
    for (int i = 0; i < 256; i++) {
        if (i < 140) {
            int val = (i * i) / 140;
            contrast_lut[0][i] = (unsigned char)std::max(0, val);
        } else {
            int val = 140 + ((i - 140) * 115) / 115;
            contrast_lut[0][i] = (unsigned char)std::min(255, (val > 225) ? 255 : val);
        }

        if (i < 50) {
            int val = (i * i) / 50;
            contrast_lut[1][i] = (unsigned char)std::max(0, val);
        } else {
            int val = 160 + ((i - 50) * 95) / 205;
            contrast_lut[1][i] = (unsigned char)std::min(255, (val > 210) ? 255 : val);
        }

        int inv = 255 - i;
        if (inv < 140) {
            int val = (inv * inv) / 140;
            contrast_lut[2][i] = (unsigned char)std::max(0, val);
        } else {
            int val = 140 + ((inv - 140) * 115) / 115;
            contrast_lut[2][i] = (unsigned char)std::min(255, (val > 225) ? 255 : val);
        }
    }
}

const char* get_contrast_mode_name(int mode) {
    switch (mode) {
        case CONTRAST_TURBO_1BIT:      return "Contrast: Turbo 1-Bit (Max Speed)";
        case CONTRAST_LIGHT_BOOST:     return "Contrast: Light Boost";
        case CONTRAST_DARK_BOOST:      return "Contrast: Dark Boost";
        case CONTRAST_INVERT:          return "Contrast: Invert";
        case CONTRAST_ATKINSON:        return "Contrast: Atkinson (Mac)";
        case CONTRAST_FLOYD_STEINBERG: return "Contrast: Floyd-Steinberg";
        case CONTRAST_BAYER8:          return "Contrast: Bayer 8x8";
        case CONTRAST_BAYER4:          return "Contrast: Bayer 4x4";
        case CONTRAST_HALFTONE:        return "Contrast: Halftone Dot";
        case CONTRAST_NORMAL:          return "Contrast: Normal (Raw)";
        default:                       return "Contrast: Normal";
    }
}

void process_and_copy_contrast(const unsigned char* src, unsigned char* dst, int img_w, int img_h) {
    int total_pixels = img_w * img_h;

    // 0. Turbo 1-Bit
    if (g_app.contrast_mode == CONTRAST_TURBO_1BIT) {
        const uint32_t* s32 = (const uint32_t*)src;
        uint32_t* d32 = (uint32_t*)dst;
        int count = total_pixels;

        while (count >= 4) {
            uint32_t p0 = s32[0], p1 = s32[1], p2 = s32[2], p3 = s32[3];
            d32[0] = (((p0 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            d32[1] = (((p1 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            d32[2] = (((p2 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            d32[3] = (((p3 >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            s32 += 4; d32 += 4; count -= 4;
        }
        while (count > 0) {
            d32[0] = (((s32[0] >> 8) & 0xFF) > 120) ? 0xFFFFFFFF : 0xFF000000;
            s32++; d32++; count--;
        }
        return;
    }

    // 1. Atkinson
    if (g_app.contrast_mode == CONTRAST_ATKINSON) {
        int* err0 = (int*)calloc(img_w + 4, sizeof(int));
        int* err1 = (int*)calloc(img_w + 4, sizeof(int));
        int* err2 = (int*)calloc(img_w + 4, sizeof(int));

        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                int val = luma + err0[x + 1];
                val = std::max(0, std::min(255, val));

                unsigned char out_val = (val > 127) ? 255 : 0;
                int err = val - out_val;
                int shift = err >> 3;

                err0[x + 2] += shift;
                err0[x + 3] += shift;
                err1[x]     += shift;
                err1[x + 1] += shift;
                err1[x + 2] += shift;
                err2[x + 1] += shift;

                d_row[0] = out_val; d_row[1] = out_val; d_row[2] = out_val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }

            int* tmp = err0; err0 = err1; err1 = err2; err2 = tmp;
            memset(err2, 0, (img_w + 4) * sizeof(int));
        }
        free(err0); free(err1); free(err2);
        return;
    }

    // 2. Floyd-Steinberg
    if (g_app.contrast_mode == CONTRAST_FLOYD_STEINBERG) {
        int* err0 = (int*)calloc(img_w + 4, sizeof(int));
        int* err1 = (int*)calloc(img_w + 4, sizeof(int));

        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                int val = luma + err0[x + 1];
                val = std::max(0, std::min(255, val));

                unsigned char out_val = (val > 127) ? 255 : 0;
                int err = val - out_val;

                err0[x + 2] += (err * 7) >> 4;
                err1[x]     += (err * 3) >> 4;
                err1[x + 1] += (err * 5) >> 4;
                err1[x + 2] += (err * 1) >> 4;

                d_row[0] = out_val; d_row[1] = out_val; d_row[2] = out_val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }
            int* tmp = err0; err0 = err1; err1 = tmp;
            memset(err1, 0, (img_w + 4) * sizeof(int));
        }
        free(err0); free(err1);
        return;
    }

    // 3. Bayer 8x8
    if (g_app.contrast_mode == CONTRAST_BAYER8) {
        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;
            const int* bayer_row = bayer8x8[y & 7];

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                int threshold = (bayer_row[x & 7] << 2);
                unsigned char val = (luma > threshold) ? 255 : 0;
                d_row[0] = val; d_row[1] = val; d_row[2] = val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }
        }
        return;
    }

    // 4. Bayer 4x4
    if (g_app.contrast_mode == CONTRAST_BAYER4) {
        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;
            const int* bayer_row = bayer4x4[y & 3];

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                unsigned char val = (luma > bayer_row[x & 3]) ? 255 : 0;
                d_row[0] = val; d_row[1] = val; d_row[2] = val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }
        }
        return;
    }

    // 5. Halftone 4x4
    if (g_app.contrast_mode == CONTRAST_HALFTONE) {
        for (int y = 0; y < img_h; y++) {
            int row_offset = y * img_w * 4;
            const unsigned char* s_row = src + row_offset;
            unsigned char* d_row = dst + row_offset;
            const int* h_row = halftone4x4[y & 3];

            for (int x = 0; x < img_w; x++) {
                int luma = (s_row[2] * 77 + s_row[1] * 150 + s_row[0] * 29) >> 8;
                unsigned char val = (luma > h_row[x & 3]) ? 255 : 0;
                d_row[0] = val; d_row[1] = val; d_row[2] = val; d_row[3] = 0xff;
                s_row += 4; d_row += 4;
            }
        }
        return;
    }

    // 6. LUT Curves & Normal
    const unsigned char* lut = (g_app.contrast_mode >= 1 && g_app.contrast_mode <= 3) ? contrast_lut[g_app.contrast_mode - 1] : NULL;
    const unsigned char* s = src;
    unsigned char* d = dst;
    int count = total_pixels;

    while (count >= 4) {
        int l0 = (s[2] * 77 + s[1] * 150 + s[0] * 29) >> 8;
        unsigned char v0 = lut ? lut[l0] : (unsigned char)l0;
        d[0] = v0; d[1] = v0; d[2] = v0; d[3] = 0xff;

        int l1 = (s[6] * 77 + s[5] * 150 + s[4] * 29) >> 8;
        unsigned char v1 = lut ? lut[l1] : (unsigned char)l1;
        d[4] = v1; d[5] = v1; d[6] = v1; d[7] = 0xff;

        int l2 = (s[10] * 77 + s[9] * 150 + s[8] * 29) >> 8;
        unsigned char v2 = lut ? lut[l2] : (unsigned char)l2;
        d[8] = v2; d[9] = v2; d[10] = v2; d[11] = 0xff;

        int l3 = (s[14] * 77 + s[13] * 150 + s[12] * 29) >> 8;
        unsigned char v3 = lut ? lut[l3] : (unsigned char)l3;
        d[12] = v3; d[13] = v3; d[14] = v3; d[15] = 0xff;

        s += 16; d += 16; count -= 4;
    }
    while (count > 0) {
        int l = (s[2] * 77 + s[1] * 150 + s[0] * 29) >> 8;
        unsigned char v = lut ? lut[l] : (unsigned char)l;
        d[0] = v; d[1] = v; d[2] = v; d[3] = 0xff;
        s += 4; d += 4; count--;
    }
}
