// Copyright 2025-2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include <print.h>
#include <xcore/assert.h>

#include "camera_isp.h"
#include "camera_utils.h"
#include "sensor_wrapper.h"

// debug options
// (can be enabled via: -DDEBUG_PRINT_ENABLE_CAM_ISP_AE=1)
#define DEBUG_UNIT CAM_ISP_AE 
#include <debug_print.h>

#define HIST_BIN_COUNT      (64)
#define HIST_QUANT_BITS     (2)

// Maximum pixels sampled per channel for the histograms. Larger images are subsampled with a fixed pixel stride,
// so the end-of-frame AE computation fits in the vertical blanking in streaming mode.
#ifndef AE_MAX_SAMPLES
#define AE_MAX_SAMPLES      (8192)
#endif

// YUV2 rows sampled for the histogram (camera_isp_ae_row): every 4th row, every 8th pixel
#define AE_ROW_MASK         (3)
#define AE_ROW_PIX_STEP     (8)

#define AE_MARGIN           (0.1)     // default marging for the auto exposure error
#define AE_INIT_EXPOSURE    (35)      // initial exposure value
#define AE_MIN_EXPOSURE     (1)       // minimum value for exposure
#define AE_MAX_EXPOSURE     (80)      // maximum value for exposure
#define AE_MIN_SK           (-1.0)    // minimum skewness value
#define AE_MAX_SK           (1.0)     // maximum skewness value
#define AE_DONE             (0)       // done flag for auto exposure

// Number of frames to reset the AE search (only if continuous AE is enabled)
#if (CONFIG_APPLY_AE == 2) 
#define AE_RESET_COUNT      (30)
#else
#define AE_RESET_COUNT      (0)
#endif

typedef enum {
    CHANNEL_RED = 0,
    CHANNEL_GREEN = 1,
    CHANNEL_BLUE = 2,
    CHANNEL_Y = CHANNEL_RED,
} channel_order_t;

typedef struct {
    uint32_t bins[HIST_BIN_COUNT];
    uint32_t samples;   // pixels counted in the histogram
} channel_histogram_t;

typedef struct {
    uint8_t min;
    uint8_t max;
    uint8_t percentile;
    float skewness;
    float mean;
    uint32_t max_count;
    uint32_t min_count;
    uint32_t per_count;
} channel_stats_t;

typedef struct {
    channel_histogram_t histogram_red;
    channel_histogram_t histogram_green;
    channel_histogram_t histogram_blue;
} histograms_t;

typedef struct {
    channel_stats_t stats_red;
    channel_stats_t stats_green;
    channel_stats_t stats_blue;
} statistics_t;


static
float stats_compute_mean_skewness(statistics_t* stats)
{
    float mean = \
        stats->stats_red.skewness + \
        stats->stats_green.skewness + \
        stats->stats_blue.skewness;
    mean /= 3.0;
    return mean;
}

static
uint8_t AE_compute_new_exposure(float exposure, float skewness)
{
    static float a = AE_MIN_EXPOSURE;    // minimum value for exposure
    static float b = AE_MAX_EXPOSURE;    // maximum value for exposure
    static float fa = AE_MIN_SK;         // minimimum skewness
    static float fb = AE_MAX_SK;         // maximum skewness
    static int count = AE_RESET_COUNT;   // reset counter for exposure

    float c = (float)exposure;
    float fc = skewness;

    // compute low and high bounds, depending on sign of skewness
    if (fa * fc > 0.0f) {
        a = c; fa = fc;
    }
    else {
        b = c; fb = fc;
    }

    // if continous exposure mode (>0), reset the bounds
    if (count > 0) {
        if (--count == 0) {
            a = AE_MIN_EXPOSURE; 
            b = AE_MAX_EXPOSURE;
            fa = AE_MIN_SK; 
            fb = AE_MAX_SK;
            count = AE_RESET_COUNT;
        }
    }

    // Secant step
    float num   = (b - a);
    float denom = (fb - fa);
    if (denom != 0.0f) {
        c = b - fb * (num / denom);
    } else {
        c = 0.5f * (a + b);
    }

    // Clamp to valid range
    if (c < AE_MIN_EXPOSURE) c = AE_MIN_EXPOSURE;
    if (c > AE_MAX_EXPOSURE) c = AE_MAX_EXPOSURE;
    return (uint8_t)c;
}

static inline
uint8_t AE_is_adjusted(float sk)
{
    return (sk < AE_MARGIN && sk > -AE_MARGIN) ? 1 : 0;
}

static
unsigned AE_compute_exposure(
    statistics_t* global_stats)
{
    // Initial exposure
    static unsigned new_exp = AE_INIT_EXPOSURE;
    static unsigned skip_ae_control = 0; // if too dark for a certain frames, skip AE control

    // Compute skewness
    float sk = stats_compute_mean_skewness(global_stats);
    debug_printf("AE: skewness (100): %d, exposure: %d\n", (int)(100*sk), new_exp);

    // Compute new exposure
    if (AE_is_adjusted(sk)) {
        return AE_DONE;
    }
    else {
        new_exp = AE_compute_new_exposure((float)new_exp, sk); // new_exp is in [1, 80]
        if (new_exp >= AE_MAX_EXPOSURE) { // Skip AE control if too dark
            skip_ae_control++;
            if (skip_ae_control > 5) {
                skip_ae_control = 0;
                debug_printf("skipping AE control, too dark\n");
                return AE_DONE;
            }
        }
    }
    return new_exp;
}

static
void stats_simple(
    channel_histogram_t* histogram,
    channel_stats_t* stats,
    float inv_img_size)
{
    // Calculate the histogram
    uint8_t temp_min = 0;
    uint8_t temp_max = 0;
    float temp_mean = 0;

    for (int k = 0; k < HIST_BIN_COUNT; k++) {
        uint32_t bin_count = histogram->bins[k];
        // mean
        temp_mean += bin_count * k;
        // max and min
        if (bin_count != 0) {  // the last that is not zero
            temp_max = k;
            if (temp_min == 0) { // first time is zero, then min is set
                temp_min = k;
            }
        }
    }
    // max and min count
    stats->max_count = histogram->bins[temp_max];
    stats->min_count = histogram->bins[temp_min];

    // biased downwards due to truncation
    stats->max = (temp_max << HIST_QUANT_BITS);
    stats->min = (temp_min << HIST_QUANT_BITS);
    stats->mean = (temp_mean) * (1 << HIST_QUANT_BITS) * inv_img_size;
}

static
void stats_skewness(
    channel_histogram_t* histogram,
    channel_stats_t* stats,
    float inv_img_size)
{
    const float zk_values[] = {
      -1.000000, -0.907753, -0.821362, -0.740633, -0.665375, -0.595396,
      -0.530504, -0.470508, -0.415214, -0.364431, -0.317968, -0.275632,
      -0.237231, -0.202574, -0.171468, -0.143721, -0.119142, -0.097538,
      -0.078717, -0.062488, -0.048659, -0.037037, -0.027431, -0.019648,
      -0.013497, -0.008786, -0.005323, -0.002915, -0.001372, -0.000005,
      -0.000108,    -4e-06,     4e-06,  0.000108,  0.000005,  0.001372,
       0.002915,  0.005323,  0.008786,  0.013497,  0.019648,  0.027431,
       0.037037,  0.048659,  0.062488,  0.078717,  0.097538,  0.119142,
       0.143721,  0.171468,  0.202574,  0.237231,  0.275632,  0.317968,
       0.364431,  0.415214,  0.470508,  0.530504,  0.595396,  0.665375,
       0.740633,  0.821362,  0.907753,  1.0 };

    float skew = 0.0;
    for (int k = 0; k < HIST_BIN_COUNT; k++) {
        skew += zk_values[k] * histogram->bins[k];
    }

    // Normnalization
    stats->skewness = skew * inv_img_size;
}

static
void stats_compute_stats(
    statistics_t* stats,
    histograms_t* histograms,
    image_cfg_t* image)
{
    channel_histogram_t* h[3] = {
        &histograms->histogram_red, &histograms->histogram_green, &histograms->histogram_blue};
    channel_stats_t* st[3] = {&stats->stats_red, &stats->stats_green, &stats->stats_blue};

    // YUV: luma only (in red), the same statistics for the three channels
    const int luma = (image->channels == 2);
    const int channels = luma ? 1 : 3;
    for (int c = 0; c < channels; c++) {
        float inv_samples = (h[c]->samples) ? (1.0f / h[c]->samples) : 0.0f;
        stats_simple(h[c], st[c], inv_samples);
        stats_skewness(h[c], st[c], inv_samples);
    }
    if (luma) {
        stats->stats_green = stats->stats_red;
        stats->stats_blue = stats->stats_red;
    }
}

// Adds every step-th value of pix[0, len) to the histogram
static inline
void hist_add(
    channel_histogram_t* hist,
    const int8_t* pix,
    uint32_t len,
    uint32_t step)
{
    uint32_t samples = 0;
    for (uint32_t k = 0; k < len; k += step) {
        const uint8_t val = (uint8_t)pix[k] ^ 0x80; // int8_t to uint8_t
        hist->bins[val >> HIST_QUANT_BITS]++;
        samples++;
    }
    hist->samples += samples;
}

static
void stats_compute_hist_channel(
    channel_histogram_t* hist,
    image_cfg_t* image,
    channel_order_t chan_start)
{
    const uint32_t img_size = image->size;
    const int8_t* pix = (int8_t*)image->ptr;
    const unsigned channels = image->channels;
    // pixel stride: odd, so the samples do not line up with image columns
    const uint32_t num_pix = img_size / channels;
    uint32_t stride = (num_pix + AE_MAX_SAMPLES - 1) / AE_MAX_SAMPLES;
    if (stride > 1) {
        stride |= 1;
    }
    const uint32_t step = stride * channels;
    hist_add(hist, pix + chan_start, img_size - chan_start, step);
}

static 
void stats_compute_histograms(
    histograms_t* histograms,
    image_cfg_t* image)
{
    channel_order_t chans[3];
    unsigned img_num_channels = image->channels;
    switch (img_num_channels) {
        case 3:
            chans[0] = CHANNEL_RED;
            chans[1] = CHANNEL_GREEN;
            chans[2] = CHANNEL_BLUE;
            break;
        case 2:
            // YUV422: luma only, in red
            stats_compute_hist_channel(&histograms->histogram_red, image, CHANNEL_Y);
            return;
        default:
            xassert(0); // unsupported channel format
            break;
    }
    stats_compute_hist_channel(&histograms->histogram_red, image, chans[0]);
    stats_compute_hist_channel(&histograms->histogram_green, image, chans[1]);
    stats_compute_hist_channel(&histograms->histogram_blue, image, chans[2]);
}


// AE state, ISP thread only. The histograms live through a capture: YUV2 builds them from its rows.
static histograms_t ae_hist;
static unsigned ae_frame = 0;   // this capture feeds AE (camera_isp_ae_start)
static unsigned ae_rows = 0;    // ae_hist is built from the rows (camera_isp_ae_row)

void camera_isp_ae_start(const image_cfg_t* image)
{
    static unsigned countdown = 1;
    const camera_mode_t mode = image->config->mode;
    ae_frame = 0;
    ae_rows = 0;

    // AE needs CONFIG_APPLY_AE and an RGB/YUV image
    if (!CONFIG_APPLY_AE || mode == MODE_RAW) {
        return;
    }
    // streaming (ring) frames: YUV2 only, every CONFIG_AE_INTERVAL
    if (image->ring_rows) {
        if (mode != MODE_YUV2 || --countdown) {
            return;
        }
        countdown = CONFIG_AE_INTERVAL;
    }
    ae_frame = 1;

    // YUV2: histogram from the rows
    if (mode == MODE_YUV2) {
        memset(&ae_hist, 0, sizeof(ae_hist));
        ae_rows = 1;
    }
}

void camera_isp_ae_row(const image_cfg_t* image, unsigned row, const int8_t* row_data)
{
    // AE captures only, every 4th row
    if (!ae_rows || (row & AE_ROW_MASK)) {
        return;
    }
    // luma at the even bytes, every AE_ROW_PIX_STEP pixels
    hist_add(&ae_hist.histogram_red, row_data + CHANNEL_Y, image->width * 2, 2 * AE_ROW_PIX_STEP);
}

unsigned camera_isp_auto_exposure(image_cfg_t* image)
{   
    static unsigned ae_value = 1;

    if ((ae_value == AE_DONE) && (AE_RESET_COUNT == 0)) {
        return AE_DONE; // already done   
    }
    
    // init statistics
    statistics_t statistics;
    memset(&statistics, 0, sizeof(statistics));

    // compute histograms, unless built from the rows
    if (!ae_rows) {
        memset(&ae_hist, 0, sizeof(ae_hist));
        stats_compute_histograms(&ae_hist, image);
    }

    // compute statistics
    stats_compute_stats(&statistics, &ae_hist, image);

    // compute auto exposure
    ae_value = AE_compute_exposure(&statistics);

    // return to isp new value
    return ae_value;
}

void camera_isp_auto_exposure_state(image_cfg_t* image, unsigned* ae_value)
{
    // AE only on the captures camera_isp_ae_start picked
    if (!ae_frame) {
        *ae_value = AE_DONE;
        return;
    }

    // get new AE value
    *ae_value = camera_isp_auto_exposure(image);
    if (*ae_value) {
        camera_sensor_set_exposure(*ae_value);
    }
}
