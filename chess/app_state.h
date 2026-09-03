// chess/app_state.h — global application state shared across modules.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// One big struct (g_app) that holds everything the modules need to
// cooperate: the current board position, the engine handle, the game
// mode, the human's side, selection / move state for the touch UI,
// GTK widgets, the path to settings.cfg, and the screen geometry.
//
// Modules do not own their own state — they read/write g_app. This is
// the same pattern vncviewer/ uses (see vncviewer/app_state.h).
//
// KINDLE_APP_TITLE is the magic window-title string that the Kindle
// window manager (awesome / Matchbox) parses. The "L:A" prefix moves
// the window into the application layer (so it owns touches and
// covers the system UI), "PC:N" puts the Pillow / chrome process to
// sleep, and "ID:org.kindlemodding.chess" registers the app with the
// session manager so the WM restores the home screen on close.

#pragma once

#include <stdint.h>
#include <gtk/gtk.h>     // GtkWidget, guint
#include "board.h"       // Board, PieceColor, Move

#define KINDLE_APP_TITLE "L:A_N:application_PC:N_ID:org.kindlemodding.chess_O:UDLR"

// Forward declarations: keep the engine header out of every TU that
// only needs to talk to the engine through a pointer.
class Engine;

enum GameMode   : int { MODE_PVE = 0, MODE_EVE = 1, MODE_PVP = 2 };
enum GameResult : int { GAME_PLAYING = 0, GAME_WHITE_WINS, GAME_BLACK_WINS,
                        GAME_DRAW, GAME_STALEMATE };
// PieceColor lives in board.h (WHITE = 0, BLACK = 1).

struct AppState {
    // --- GTK widgets (owned by main.cpp / ui_renderer.cpp) -----------
    GtkWidget* main_window   = nullptr;
    GtkWidget* da            = nullptr;   // drawing area for the board

    // --- Game state --------------------------------------------------
    Board         board;                   // current position
    Engine*       engine = nullptr;        // non-owning; created by main.cpp
    GameMode      mode              = MODE_PVE;
    PieceColor    human_side        = WHITE;
    int           skill_level       = 10;     // 0..20 (UCI "Skill Level")
    int           think_ms          = 1000;   // engine thinking time
    GameResult    result            = GAME_PLAYING;
    bool          engine_thinking   = false;  // true while Engine::go is pending

    // --- Touch / selection state -------------------------------------
    int           selected_sq       = -1;     // 0..63, or -1 if nothing
    int           last_from         = -1;     // for "last move" highlight
    int           last_to           = -1;
    int           settings_open     = 0;
    int           last_engine_pick_ms = 0;    // tick() debounce for EVE mode
    int           hint_from         = -1;     // підказка: звідки (0..63)
    int           hint_to           = -1;     // підказка: куди (0..63)

    // --- Status bar --------------------------------------------------
    char          status_text[128]  = "GNU Chess — your move";

    // --- Display geometry (computed once on configure-event) --------
    int           fb_w              = 1072;   // PW3 default
    int           fb_h              = 1448;
    int           board_x0 = 0, board_y0 = 0; // top-left of the 8x8 board
    int           cell_size = 0;             // pixels per square
    int           status_y0 = 0;             // top of the status bar
    int           toolbar_y0        = 0;      // top of the bottom toolbar
    int           toolbar_h         = 76;     // height of the toolbar buttons

    // --- Top/bottom player cards and the moves-log box (computed in
    //     compute_layout() alongside the rest of the geometry). The
    //     renderer reads these on every expose; they're cheap because
    //     they're integers, not objects. -------------------------------
    int           top_card_y        = 0;
    int           top_card_h        = 50;
    int           bottom_card_y     = 0;
    int           bottom_card_h     = 50;
    int           moves_box_y       = 0;
    int           moves_box_h       = 0;

    // --- Cached material evaluation (see ui_renderer for definition).
    //     Refreshed in game.cpp after every make/unmake so the renderer
    //     doesn't have to rescan the board every frame. -------------
    int           mat_white_score   = 39;     // starting material
    int           mat_black_score   = 39;
    int           mat_white_captured[7] = {}; // counts by piece type (PAWN..QUEEN)
    int           mat_black_captured[7] = {};

    // --- EPDC throttler + auto-clean counter --------------------------
    // EPDC_MIN_INTERVAL_MS захищає контролер i.MX6 EPDC від колізій хвиль
    // при серійних expose-event'ах (як у vncviewer): якщо надіслати два
    // MXCFB_SEND_UPDATE підряд за <80мс, другий ігнорується, і клітинки
    // можуть залишитися старими.
    // partial_counter++ виконується в game.cpp лише при РЕАЛЬНИХ ходах, а
    // не в on_expose — інакше лічильник миттєво сягає AUTO_CLEAN_LIMIT і
    // запускає GC16-перемигування екрана після кожного кліку.
    uint64_t      last_epdc_ms      = 0;
    const uint64_t EPDC_MIN_INTERVAL_MS = 80;
    const int     AUTO_CLEAN_LIMIT  = 60;    // full refresh every N real moves
    int           partial_counter   = 0;

    // --- Floating menu button (☰) — застаріле, замінено на Toolbar ----
    int           btn_ux            = 30;    // top-left in user coords
    int           btn_uy            = 30;
    const int     btn_size          = 70;
    int           button_visible    = 0;     // завжди приховано
    guint         auto_hide_timer    = 0;
    int           rotation           = 0;     // 0/90/180/270, see vncviewer

    // --- Settings (persisted to settings.cfg) -----------------------
    char          config_path[512]  = "settings.cfg";
};

extern AppState g_app;
