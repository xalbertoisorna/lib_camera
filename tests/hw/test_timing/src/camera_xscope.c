// Copyright 2023-2026 XMOS LIMITED.
// This Software is subject to the terms of the XMOS Public Licence: Version 1.

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include <xs1.h>
#include <platform.h>
#include <xcore/channel.h>
#include <xcore/port.h>
#include <xcore/parallel.h>
#include <xcore/select.h>
#include <xccompat.h>
#include <xscope.h>

#include "camera.h"

#include "camera_mipi.h"
#include "camera_isp.h"

DECLARE_JOB(camera_mipi_rx, (in_buffered_port_32_t, port_t, streaming_chanend_t, streaming_chanend_t));
DECLARE_JOB(camera_isp_thread, (streaming_chanend_t, streaming_chanend_t, chanend_t));
DECLARE_JOB(mipi_tap, (streaming_chanend_t, streaming_chanend_t));

extern void camera_mipi_rx(
    in_buffered_port_32_t p_mipi_rxd,
    port_t p_mipi_rxa,
    streaming_chanend_t c_pkt,
    chanend_t c_ctrl);

// Passes the MIPI buffers between the receiver and the lib ISP, probing each packet
void mipi_tap(streaming_chanend_t c_rx, streaming_chanend_t c_isp) {
    unsigned frame = 0, line = 0;
    xscope_mode_lossless();
    xscope_int(SOF, -1);
    xscope_int(EOF, -1);
    xscope_int(RAW8, -1);
    xscope_int(WC, -1);

    SELECT_RES(
        CASE_THEN(c_isp, on_buffer),
        CASE_THEN(c_rx, on_packet)) {
    on_buffer:
        s_chan_out_word(c_rx, s_chan_in_word(c_isp));
        continue;
    on_packet: {
        const mipi_packet_t* pkt = (const mipi_packet_t*)s_chan_in_word(c_rx);
        const mipi_header_t header = pkt->header;
        xscope_int(WC, MIPI_GET_WORD_COUNT(header));
        switch (MIPI_GET_DATA_TYPE(header)) {
            case MIPI_DT_FRAME_START: xscope_int(SOF, frame); line = 0; break;
            case MIPI_DT_RAW8:        xscope_int(RAW8, line++); break;
            case MIPI_DT_FRAME_END:   xscope_int(EOF, frame++); break;
            default: break;
        }
        s_chan_out_word(c_isp, (unsigned)pkt);
        continue;
        }
    }
}

void camera_main_xscope(chanend_t c_cam){

    // Channels: receiver <-> tap <-> ISP
    streaming_channel_t c_pkt = s_chan_alloc();
    streaming_channel_t c_tap = s_chan_alloc();
    channel_t c_ctrl = s_chan_alloc();

    // Camera Init
    camera_mipi_ctx_t ctx = {
        .p_mipi_clk = CAMERA_PORT_MIPI_CLK,
        .p_mipi_rxa = CAMERA_PORT_MIPI_RXA,
        .p_mipi_rxv = CAMERA_PORT_MIPI_RXV,
        .p_mipi_rxd = CAMERA_PORT_MIPI_RXD,
        .clk_mipi = CAMERA_CLKBLK_MIPI
    };
    camera_mipi_init(&ctx);

    // Parallel Jobs
    PAR_JOBS(
        PJOB(camera_mipi_rx, (ctx.p_mipi_rxd, ctx.p_mipi_rxa, c_pkt.end_a, c_ctrl.end_a)), // camera_mipi_rx.S
        PJOB(mipi_tap, (c_pkt.end_b, c_tap.end_a)),
        PJOB(camera_isp_thread, (c_tap.end_b, c_ctrl.end_b, c_cam))
    );

    s_chan_free(c_pkt);
    s_chan_free(c_tap);
    s_chan_free(c_ctrl);
}
