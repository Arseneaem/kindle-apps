// vncviewer — global application state shared across modules.
// Copyright (C) 2026  AzaOne
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.

#pragma once

#include <gtk/gtk.h>
#include <rfb/rfbclient.h>
#include <stdint.h>

#define KINDLE_APP_TITLE "L:A_N:application_PC:N_ID:org.kindlemodding.vnc_O:UDLR"
#define TRACE(fmt, ...) { printf("[VNC-VIEWER] " fmt "\n", ##__VA_ARGS__); fflush(stdout); }

enum ContrastMode {
    CONTRAST_TURBO_1BIT = 0,
    CONTRAST_LIGHT_BOOST,
    CONTRAST_DARK_BOOST,
    CONTRAST_INVERT,
    CONTRAST_ATKINSON,
    CONTRAST_FLOYD_STEINBERG,
    CONTRAST_BAYER8,
    CONTRAST_BAYER4,
    CONTRAST_HALFTONE,
    CONTRAST_NORMAL,
    CONTRAST_MODE_COUNT
};

struct AppState {
    rfbClient* cl = NULL;
    GtkWidget *da = NULL;
    GtkWidget *main_window = NULL;
    unsigned char* render_buffer = NULL;
    guint vnc_timer_id = 0;

#ifdef HOST_BUILD
    int rotation = 0;   // На ПК екран вже горизонтальний
#else
    int rotation = 90;  // На Kindle повертаємо 1072x1448 у ландшафт
#endif
    int is_ready = 0;

    // UI & Menu States
    int menu_open = 0;
    int button_visible = 1;
    guint auto_hide_timer = 0;

    // Draggable Button
    int btn_ux = 30;
    int btn_uy = 30;
    const int btn_size = 70;
    int is_dragging_btn = 0;
    int has_dragged = 0;
    int drag_start_touch_x = 0;
    int drag_start_touch_y = 0;
    int drag_orig_btn_x = 0;
    int drag_orig_btn_y = 0;

    // Modes & Opts
    int fast_mode = 1;
    int contrast_mode = CONTRAST_TURBO_1BIT;
    int partial_frame_counter = 0;
    const int AUTO_CLEAN_LIMIT = 80;

    // Throttler
    uint64_t last_epdc_time = 0;
    const uint64_t MIN_REFRESH_INTERVAL_MS = 80;

    // Network credentials
    char vnc_host[256] = "127.0.0.1";
    int vnc_port = 5900;
    char vnc_pass[256] = "";

    // Config path
    char config_path[512] = "settings.cfg";
};

extern AppState g_app;
