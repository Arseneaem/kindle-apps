// vncviewer — a VNC client for jailbroken Kindle e-ink devices.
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
//
// The application is split into a few focused modules; this file is
// just the entry point that wires them together and runs the GTK main
// loop.
//
//   app_state.h   — global AppState (one big struct, defined in
//                   app_state.cpp)
//   config.*      — settings.cfg load/save + config path resolution
//   epdc.*        — i.MX6 EPDC direct hardware refresh + fbdev ioctl
//   filters.*     — contrast / dithering filters (Turbo 1-Bit,
//                   Atkinson, Floyd-Steinberg, Bayer 4x4 / 8x8,
//                   Halftone, LUT curves)
//   vnc_client.*  — libvncclient glue (connect / tick / disconnect /
//                   full-frame refresh request)
//   ui_renderer.* — GTK + Cairo touch UI: floating button, settings
//                   menu, expose pipeline, drag handler

#include "app_state.h"
#include "epdc.h"
#include "filters.h"
#include "config.h"
#include "vnc_client.h"
#include "ui_renderer.h"
#include <signal.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char** argv) {
    signal(SIGPIPE, SIG_IGN);

    init_contrast_luts();
    init_config_path(argv[0]);
    load_settings();

    g_app.render_buffer = (unsigned char*)malloc(1448 * 1072 * 4);

    if (argc > 1) strncpy(g_app.vnc_host, argv[1], 255);
    if (argc > 2) g_app.vnc_port = atoi(argv[2]);
    if (argc > 3) strncpy(g_app.vnc_pass, argv[3], 255);

    setenv("DISPLAY", ":0", 0);
    gtk_init(&argc, &argv);

    epdc_init();

    g_app.main_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
#ifdef HOST_BUILD
    gtk_window_set_title(GTK_WINDOW(g_app.main_window), "Kindle VNC Viewer (Host Dev)");
    gtk_window_set_default_size(GTK_WINDOW(g_app.main_window), 700, 900);
    gtk_window_set_position(GTK_WINDOW(g_app.main_window), GTK_WIN_POS_CENTER);
#else
    gtk_window_set_title(GTK_WINDOW(g_app.main_window), KINDLE_APP_TITLE);
    gtk_window_fullscreen(GTK_WINDOW(g_app.main_window));
#endif

    g_app.da = gtk_drawing_area_new();
    gtk_widget_set_can_focus(g_app.da, FALSE);
    gtk_widget_set_events(g_app.da, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK);
    gtk_container_add(GTK_CONTAINER(g_app.main_window), g_app.da);

    g_signal_connect(g_app.da, "expose-event", G_CALLBACK(on_expose), NULL);
    g_signal_connect(g_app.da, "button-press-event", G_CALLBACK(on_button_press), NULL);
    g_signal_connect(g_app.da, "button-release-event", G_CALLBACK(on_button_release), NULL);
    g_signal_connect(g_app.da, "motion-notify-event", G_CALLBACK(on_motion_notify), NULL);

    gtk_widget_show_all(g_app.main_window);

    show_and_reset_button_timer();
    hardware_refresh_full();
    gtk_main();

    save_settings();

    if (g_app.cl) disconnect_vnc();
    if (g_app.render_buffer) free(g_app.render_buffer);
    epdc_cleanup();

    return 0;
}
