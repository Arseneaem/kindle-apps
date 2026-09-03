// chess/game.h — game controller: glues Board + Engine together for
// PVE / EVE / PVP modes.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Game is the brain that decides whose turn it is, asks the
// engine to think when it's the machine's turn, validates the
// engine's response against the local Board, and applies it. It does
// no rendering and no input — those live in ui_renderer.cpp /
// input.cpp. The only thing the main loop has to do for the game is
// call game_tick() from a 50 ms GTK timeout; everything else happens
// here in response to board changes or engine results.
//
// Threading model
// ---------------
// The engine's `go()` is non-blocking: it returns immediately, and
// the engine thinks on its own background thread. The GTK main loop
// stays responsive. game_tick() polls Engine::has_result() and, when
// a result is available, validates it against the local Board and
// applies it. If the engine ever needs to be stopped (user taps
// "New game", "Undo", or quits), game_stop_engine() calls
// Engine::stop() which joins the worker thread.
//
// Modes
// -----
//   MODE_PVE  — human plays the side in `human_side`; engine plays
//               the other side. Initial turn is decided by side-to-move.
//   MODE_EVE  — engine plays both sides. After each completed move the
//               Game fires the next `go()` with a tick debounce
//               (last_engine_pick_ms in app_state) so the user can
//               actually follow the game on e-ink.
//   MODE_PVP  — human plays both sides (local hot-seat). Engine is
//               not asked to think; legal_moves() is the only arbiter.
//
// Promotion in human moves is handled here too: when a human move
// reaches the back rank without a promotion piece set, the Game
// infers QUEEN (the standard default) and applies it. (We could
// pop a UI picker on the Kindle, but e-ink + 50 ms ticks makes a
// popup awkward — users can edit settings.cfg to change the default
// later if we add a setting.)

#pragma once

#include "board.h"      // Board, Move, GameMode, GameResult
#include "app_state.h"  // g_app — we read mode/human_side/skill/think_ms

// Initialize the Game: creates a fresh Board at the starting position,
// initializes the engine, syncs the engine's position. Idempotent —
// safe to call again to "reset everything". Also called from
// main.cpp at startup.
void game_init();

// Reset the board to the starting position and tell the engine to
// start a new game. Does NOT kick off any thinking — game_tick()
// will fire the first engine move (if the mode calls for it) on
// the next tick.
void game_new();

// Apply a move the human entered via the touch UI. Validates that
// it is one of the current side's legal moves. Returns true on
// success, false if the move is illegal (UI should clear selection
// without changing the board). Handles promotion: if the move is a
// pawn-to-back-rank without a promotion set, defaults to QUEEN.
bool game_apply_human_move(const Move& m);

// Poll the engine for results and advance the game by one step if a
// result is ready. Called from a 50 ms GTK timeout. In EVE mode this
// is also where we kick off the next go() after a brief debounce so
// e-ink users can follow the position.
void game_tick();

// Force the engine to stop thinking right now (sends UCI "stop").
// Used by the "New game" and "Quit" UI flows. Safe to call when the
// engine is not thinking.
void game_stop_engine();

// Скасувати останній хід (або два — для PvE). Повертає true, якщо
// був скасований хоча б один півхід. Скидає вибір клітинки та
// синхронізує FEN-позицію з рушієм.
bool game_undo();

// Примусово змусити рушій зробити хід негайно (якщо він думає) або
// попросити рушій зробити хід за поточну сторону (якщо хід людини).
void game_force_move();

// Знайти підказку (найкращий хід) і зберегти її координати для
// підсвічування на дошці.
void game_request_hint();

// Повертає рядок з останніми ходами у стандартній шаховій нотації (SAN)
std::string game_get_moves_log();

// Current game outcome. Mirrors g_app.result but cached so callers
// don't have to know about the AppState layout.
GameResult game_result();
