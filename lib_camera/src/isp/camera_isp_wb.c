// Copyright 2025-2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include <xcore/assert.h>

#include <print.h>
#include "camera_isp.h"
#include "kernels_awb.h"

// defined in rgb_img_wb.S
extern void wb_scale_image(
    image_cfg_t* image,
    const int8_t vk[32], 
    const int8_t vc[32],
    const int16_t vsat[16]
);

// defined in rgb_img_wb_blg.S
extern void rgb_img_wb_blg(
    uint8_t* Y,
    const uint8_t* X,
    const uint8_t lut[3][256],
    const unsigned n_pix
);

void camera_isp_white_balance(image_cfg_t* image)
{
    xassert(image->ptr != NULL && "image pointer is NULL");
    xassert(image->size > 12 && "image size should be > 12 bytes");
    wb_scale_image(image, vk_rgb, vc_rgb, vsat);
}

void camera_isp_white_balance_rows(image_cfg_t* image, unsigned row, unsigned num_rows)
{
    xassert(image->ptr != NULL && "image pointer is NULL");
    xassert(row + num_rows <= image->height && "rows out of range");
    if (num_rows == 0) {
        return;
    }
    // wb_scale_image always runs its loop once: needs at least 4 pixels
    xassert(num_rows * image->width >= 4 && "white balance needs at least 4 pixels");
    image_cfg_t rows = *image;
    rows.height = num_rows;
    rows.size = num_rows * image->width * image->channels;
    rows.ptr = image->ptr + (row * image->width * image->channels);
    wb_scale_image(&rows, vk_rgb, vc_rgb, vsat);
}

void camera_isp_white_balance_black_level_gamma(image_cfg_t* image)
{
    xassert(image->ptr != NULL && "image pointer is NULL");
    xassert(image->channels == 3 && "image must be RGB");
    uint8_t* ptr = (uint8_t*)image->ptr;
    rgb_img_wb_blg(ptr, ptr, wb_bl_gamma_lut, image->height * image->width);
}

void camera_isp_white_balance_black_level_gamma_rows(image_cfg_t* image, unsigned row, unsigned num_rows)
{
    xassert(image->ptr != NULL && "image pointer is NULL");
    xassert(image->channels == 3 && "image must be RGB");
    xassert(row + num_rows <= image->height && "rows out of range");
    uint8_t* ptr = (uint8_t*)image->ptr + (row * image->width * image->channels);
    rgb_img_wb_blg(ptr, ptr, wb_bl_gamma_lut, num_rows * image->width);
}
