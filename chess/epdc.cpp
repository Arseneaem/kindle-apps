// chess — i.MX6 EPDC direct hardware control.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Прямий інтерфейс до контролера EPDC через ioctl MXCFB_SEND_UPDATE
// без додаткового програмного тротлінгу. Апаратний контролер i.MX6 EPDC
// на Kindle вміє самостійно обробляти до 16 незалежних прямокутників
// оновлення одночасно, тож кожне точкове invalidation з dirty-rect
// підходу передається йому як окремий update_region. Це критично
// важливо під час шахового ходу, коли redraw_board_move() поспіль
// (в межах одного GTK tick) викликає оновлення декількох клітинок:
// раніше стояв захисний 100мс тротлінг (скопійований з vncviewer, де
// він обмежував потік кадрів відео 60 FPS) — він просто викидав усі
// redraw-и, що приходили за 100мс, і клітинки залишалися старими.
//
// Без mmap, без ручних framebuffer-записів — це робить X11 / Xfbdev
// під нами. Ми тільки кажемо EPDC-який прямокутник панелі оновити
// і з яким waveform-режимом (A2 для partial, GC16 для full).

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

#define WAVEFORM_MODE_AUTO 257
#define WAVEFORM_MODE_GC16 2
#define WAVEFORM_MODE_A2   1
#define MXCFB_SEND_UPDATE _IOW('F', 0x2E, struct mxcfb_update_data)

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
    int temp;
    unsigned int flags;
    struct mxcfb_alt_buffer_data alt_buffer_data;
};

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
    // 80мс тротлінг захищає контролер E-ink від колізій хвиль при
    // серійних expose-event'ах (як у vncviewer). Повний refresh завжди
    // проходить без затримки.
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
        upd.waveform_mode = is_full ? WAVEFORM_MODE_GC16 : WAVEFORM_MODE_A2;
        upd.update_mode   = is_full ? 1 : 0;
        upd.temp          = 24;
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
