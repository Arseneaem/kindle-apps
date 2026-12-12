// chess — i.MX6 EPDC direct hardware control.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "epdc.h"
#include "app_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <linux/fb.h>

#ifdef HOST_BUILD

// --- Host (Desktop PC) Stubs ---
static int fb_width = 600;
static int fb_height = 850;

int epdc_get_fb_width()  { return fb_width; }
int epdc_get_fb_height() { return fb_height; }

uint64_t get_current_time_ms() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000 + (uint64_t)tv.tv_usec / 1000;
}

void epdc_init() {
    fprintf(stderr, "[chess] Running on HOST (EPDC disabled, window: %dx%d)\n", fb_width, fb_height);
}

void epdc_cleanup() {}

void epdc_hardware_refresh(int /*x*/, int /*y*/, int /*w*/, int /*h*/, int /*is_full*/) {
    // На хості нічого не робимо: GTK2 / Cairo самостійно малюють у буфер X11/Wayland.
}

void hardware_refresh_full() {
    fprintf(stderr, "[chess] Full refresh triggered (no-op on host)\n");
}

#else

// --- Original Kindle EPDC implementation ---
#define WAVEFORM_MODE_AUTO      257
#define WAVEFORM_MODE_GC16      2
#define WAVEFORM_MODE_DU        1
#define WAVEFORM_MODE_GC16_FAST 3
#define TEMP_USE_PAPYRUS        0x1001
#define MXCFB_SEND_UPDATE  _IOW('F', 0x2E, struct mxcfb_update_data)

struct mxcfb_rect {
    uint32_t top;
    uint32_t left;
    uint32_t width;
    uint32_t height;
};

struct mxcfb_alt_buffer_data {
    uint32_t phys_addr;
    uint32_t width;
    uint32_t height;
    struct mxcfb_rect alt_update_region;
};

struct mxcfb_update_data {
    struct mxcfb_rect update_region;
    uint32_t waveform_mode;
    uint32_t update_mode;
    uint32_t update_marker;
    uint32_t hist_bw_waveform_mode;
    uint32_t hist_gray_waveform_mode;
    int temp;
    unsigned int flags;
    struct mxcfb_alt_buffer_data alt_buffer_data;
};

static_assert(sizeof(struct mxcfb_update_data) == 72,
              "KT2 EPDC update structure must be 72 bytes");

static int fb_fd = -1;
static int fb_width = 1072;
static int fb_height = 1448;

int epdc_get_fb_width()  { return fb_width; }
int epdc_get_fb_height() { return fb_height; }

uint64_t get_current_time_ms() {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (uint64_t)tv.tv_sec * 1000 + (uint64_t)tv.tv_usec / 1000;
}

void epdc_init() {
    fb_fd = open("/dev/fb0", O_RDWR);
    if (fb_fd >= 0) {
        struct fb_var_screeninfo vinfo;
        if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) == 0) {
            fb_width  = vinfo.xres;
            fb_height = vinfo.yres;
            fprintf(stderr, "[chess] Direct EPDC initialized. Resolution: %dx%d\n",
                    fb_width, fb_height);
        }
    } else {
        fprintf(stderr, "[chess] /dev/fb0 not available — using eips fallback\n");
    }
}

void epdc_cleanup() {
    if (fb_fd >= 0) {
        close(fb_fd);
        fb_fd = -1;
    }
}

void epdc_hardware_refresh(int x, int y, int w, int h, int is_full) {
    uint64_t now = get_current_time_ms();
    if (!is_full && g_app.last_epdc_ms != 0 &&
        (now - g_app.last_epdc_ms < g_app.EPDC_MIN_INTERVAL_MS)) {
        return;
    }
    g_app.last_epdc_ms = now;

    if (is_full) {
        x = 0; y = 0;
        w = fb_width;
        h = fb_height;
    } else {
        x = std::max(0, std::min(x, fb_width - 1));
        y = std::max(0, std::min(y, fb_height - 1));
        if (x + w > fb_width)  w = fb_width - x;
        if (y + h > fb_height) h = fb_height - y;
    }

    if (w <= 0 || h <= 0) return;

    if (fb_fd >= 0) {
        struct mxcfb_update_data upd;
        memset(&upd, 0, sizeof(upd));
        upd.update_region.top    = y;
        upd.update_region.left   = x;
        upd.update_region.width  = w;
        upd.update_region.height = h;
        upd.waveform_mode = is_full ? WAVEFORM_MODE_GC16 : WAVEFORM_MODE_AUTO;
        upd.update_mode   = is_full ? 1 : 0;
        upd.hist_bw_waveform_mode = WAVEFORM_MODE_DU;
        upd.hist_gray_waveform_mode = is_full ? WAVEFORM_MODE_GC16 : WAVEFORM_MODE_GC16_FAST;
        upd.temp          = TEMP_USE_PAPYRUS;
        upd.flags         = 0;

        if (ioctl(fb_fd, MXCFB_SEND_UPDATE, &upd) == 0) {
            return;
        }
    }

    if (is_full) {
        system("/usr/sbin/eips -c 2>/dev/null || eips -c 2>/dev/null");
    } else {
        system("/usr/sbin/eips '' 2>/dev/null || eips '' 2>/dev/null");
    }
}

void hardware_refresh_full() {
    fprintf(stderr, "[chess] Full clean refresh\n");
    epdc_hardware_refresh(0, 0, fb_width, fb_height, 1);
    g_app.partial_counter = 0;
}

#endif
