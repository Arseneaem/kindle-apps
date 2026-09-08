// chess — a GNU Chess frontend for jailbroken Kindle e-ink devices.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The application is split into a few focused modules; this file is
// just the entry point that wires them together and runs the GTK
// main loop.
//
//   app_state.h   — global AppState (one big struct, defined in
//                   app_state.cpp) and the magic KINDLE_APP_TITLE
//                   string that tells the Kindle WM to hand us the
//                   full screen + touch events.
//   board.h       — Board / Move / Square — pure C++ game model,
//                   no engine or UI knowledge
//   engine.h      — Engine interface; currently only GnuchessEngine
//                   (engine_gnuchess.cpp), which statically links
//                   the gnuchess engine library
//   game.h        — game controller: drives the engine, maintains
//                   turn / move history, applies human + engine
//                   moves, exposes a 50 ms game_tick() for the
//                   GTK main loop
//   settings.h    — persistent settings load/save (mode, side, skill,
//                   think time, last FEN)
//   epdc.*        — i.MX6 EPDC direct hardware refresh + fbdev ioctl
//                   (mirrors vncviewer's epdc)
//   ui_renderer.* — GTK + Cairo UI: 8x8 board drawing, status bar,
//                   settings menu, floating ☰ button, touch input
//   gnuchess_stubs.cpp — linker stubs for engine/main.cpp symbols
//                        (pipe FDs, sized delete) that we don't link
//                        but the archive still references

#include "app_state.h"
#include "engine.h"
#include "game.h"
#include "settings.h"
#include "epdc.h"
#include "ui_renderer.h"

#include <gtk/gtk.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

// Periodic game tick — drives the engine (polls for results, advances
// state) at ~20 Hz. Repaint strategy: full-repaint-then-A2-diff. We
// just queue a full redraw of the drawing area when anything in the
// game state changes; the i.MX6 EPDC's A2 waveform compares the old
// and new framebuffer contents in hardware and only refreshes the
// pixels that actually differ. The rest of the panel doesn't even
// flicker.
static gboolean on_game_tick(gpointer /*data*/) {
    int prev_result = (int)g_app.result;
    bool prev_thinking = g_app.engine_thinking;
    int prev_halfmove = g_app.board.halfmove_clock();
    int prev_fullmove = g_app.board.fullmove_number();
    PieceColor prev_side = g_app.board.side_to_move();

    game_tick();

    if ((int)g_app.result != prev_result ||
        g_app.engine_thinking != prev_thinking ||
        g_app.board.side_to_move()    != prev_side ||
        g_app.board.halfmove_clock()   != prev_halfmove ||
        g_app.board.fullmove_number()  != prev_fullmove) {
        if (g_app.da) gtk_widget_queue_draw(g_app.da);
    }
    return TRUE;
}

int main(int argc, char** argv) {
    const char hello[] = "[chess] main() entered\n";
    (void)!write(STDERR_FILENO, hello, sizeof(hello) - 1);

    setvbuf(stderr, NULL, _IONBF, 0);
    signal(SIGPIPE, SIG_IGN);

    init_settings_path(argv[0]);
    load_settings();

    g_app.engine = make_gnuchess_engine();

    setenv("DISPLAY", ":0", 0);
    g_type_init();
    gtk_init(&argc, &argv);

    epdc_init();

    // Build the top-level window. The title string is parsed by the
    // Kindle's awesome WM — without "L:A" the WM ignores the window
    // and routes touches through the home screen, and "PC:N" is what
    // tells the Kindle chrome process (Pillow) to back off so we
    // can paint the full screen ourselves. This is the single most
    // important line in the whole program.
    g_app.main_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);

#ifdef HOST_BUILD
    gtk_window_set_title(GTK_WINDOW(g_app.main_window), "Kindle Chess (Host Dev)");
    gtk_window_set_default_size(GTK_WINDOW(g_app.main_window), 600, 850);
    gtk_window_set_position(GTK_WINDOW(g_app.main_window), GTK_WIN_POS_CENTER);
#else
    gtk_window_set_title(GTK_WINDOW(g_app.main_window), KINDLE_APP_TITLE);
    gtk_window_fullscreen(GTK_WINDOW(g_app.main_window));
#endif

    // CRITICAL: tell GTK the drawing area wants the full framebuffer
    // size BEFORE the first expose. Without this, GTK's default
    // 200x200 allocation fires first → on_expose computes layout with
    // 200x200 → user sees a tiny board in the corner for a frame or
    // two, then the resize event corrects it. Setting the size request
    // upfront makes the first allocation == framebuffer dimensions.
    g_app.da = gtk_drawing_area_new();
    gtk_widget_set_size_request(g_app.da, epdc_get_fb_width(), epdc_get_fb_height());
    // can_focus = FALSE matches vncviewer — focus stays on the
    // top-level window so the WM doesn't pass keyboard events to the
    // drawing area in a way that would suppress button events.
    gtk_widget_set_can_focus(g_app.da, FALSE);
    gtk_widget_set_events(g_app.da,
        GDK_BUTTON_PRESS_MASK |
        GDK_BUTTON_RELEASE_MASK |
        GDK_POINTER_MOTION_MASK);
    gtk_container_add(GTK_CONTAINER(g_app.main_window), g_app.da);

    g_signal_connect(g_app.da, "expose-event",         G_CALLBACK(on_expose),         NULL);
    g_signal_connect(g_app.da, "button-press-event",   G_CALLBACK(on_button_press),   NULL);
    g_signal_connect(g_app.da, "button-release-event", G_CALLBACK(on_button_release), NULL);
    g_signal_connect(g_app.da, "motion-notify-event",  G_CALLBACK(on_motion_notify),  NULL);
    g_signal_connect(g_app.main_window, "destroy",     G_CALLBACK(gtk_main_quit),     NULL);

    gtk_widget_show_all(g_app.main_window);

    game_init();

    g_timeout_add(50, on_game_tick, NULL);

    hardware_refresh_full();

    gtk_main();

    save_settings();

    game_stop_engine();
    if (g_app.engine) {
        g_app.engine->shutdown();
        delete g_app.engine;
        g_app.engine = nullptr;
    }
    epdc_cleanup();

    return 0;
}
