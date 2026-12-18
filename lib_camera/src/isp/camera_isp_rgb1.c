// Copyright 2023-2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdint.h>
#include <stdio.h>

#include <debug_print.h>
#include <xcore/assert.h>

#include "camera.h"
#include "camera_isp.h"
#include "camera_utils.h"

#include "kernels_rgb.h"


extern void demosaic_2ln_raw8_to_rgb(
    int8_t * img_ptr, int8_t * tmp_buff, 
    unsigned img_ln, unsigned img_width, unsigned tmp_width);

void camera_isp_raw8_to_rgb1(image_cfg_t* image, int8_t* data_in, unsigned sensor_ln) {
    // 4 rows of MODE_RGB1_MAX_SIZE pixels
    static int8_t input_rows[4][MODE_RGB1_MAX_SIZE] ALIGNED_8 = { {0} };
    const unsigned width = image->width;
    const int8_t* src = data_in + image->config->x1;
    const unsigned roi_ln = sensor_ln - image->config->y1;           // y1 is odd with vertical flip

    // even line: move rows 2, 3 to 0, 1 (one copy), new line in row 2
    if ((roi_ln & 1) == 0) {
        xmemcpy(&input_rows[0][0], &input_rows[2][0], MODE_RGB1_MAX_SIZE + width);
        xmemcpy(&input_rows[2][0], src, width);
        return;
    }

    // odd line: new line in row 3
    xmemcpy(&input_rows[3][0], src, width);

    // skip until rows 0 .. 3 are in
    if (roi_ln < 3) {return;}

    // demosaic the middle rows roi_ln - 2 and roi_ln - 1 (first and last rows are never converted, see README)
    const unsigned row0 = roi_ln - 2;
    const unsigned row1 = row0 + 1;
    const int8_t* row0_ptr = camera_isp_row_ptr(image, row0);
    const int8_t* row1_ptr = camera_isp_row_ptr(image, row1);
    demosaic_2ln_raw8_to_rgb(image->ptr, &input_rows[0][0], row0, width, MODE_RGB1_MAX_SIZE);

    // notify the converted rows
    camera_isp_line_callback(image, row0, row0_ptr);
    camera_isp_line_callback(image, row1, row1_ptr);
}
