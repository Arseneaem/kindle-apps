// chess/engine.h — common engine interface.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The Engine is a thin abstract interface that the game controller
// (game.cpp) talks to. Currently the only implementation is GNU Chess
// (engine_gnuchess.cpp) — we statically link the gnuchess engine
// library and call engine::search() directly from a std::thread, with
// no fork/exec and no UCI pipe loop. The interface is generic enough
// to add more engines later.
//
// The result of a `go` call is polled via has_result() / take_result()
// from a 50 ms GTK timeout; the GTK main loop never blocks on the
// engine.

#pragma once

#include "board.h"   // for Move

class Engine {
public:
    virtual ~Engine() {}

    // Start the background thread and exchange the initial UCI handshake
    // (uci / ucinewgame). Safe to call once per process.
    virtual void init() = 0;

    // Send "stop" and "quit", join the thread, free resources.
    virtual void shutdown() = 0;

    // Send "ucinewgame" — the engine resets hash tables / pawn caches.
    virtual void new_game() = 0;

    // Send "position fen <FEN>". The engine now thinks it's playing
    // from this position.
    virtual void set_position(const char* fen) = 0;

    // UCI "Skill Level" 0..20. 0 = weakest, 20 = strongest.
    virtual void set_skill(int level) = 0;

    // UCI "Hash" in MB. Default 16 on the Kindle to keep RSS under
    // 100 MB. Pass 0 to leave the engine default.
    virtual void set_hash_mb(int mb) = 0;

    // Begin thinking in the background. `think_ms` is wall-clock
    // budget. A previous `go` is implicitly stopped. The engine plays
    // the position set by the most recent set_position().
    virtual void go(int think_ms) = 0;

    // Halt the current go() if any. Safe to call when not thinking.
    virtual void stop() = 0;

    // Has a `bestmove` been emitted since the last go()? Consumed by
    // take_result() below.
    virtual bool has_result() = 0;

    // Pop the most recent bestmove. Only valid if has_result() returned
    // true in the same tick. The Move is in the engine's coordinate
    // system (from, to, promotion); the Game layer validates it against
    // the local Board before applying.
    virtual Move take_result() = 0;

    // True while a go() is in flight. Useful for the status bar
    // ("GNU Chess thinking…").
    virtual bool is_thinking() const = 0;

    // Human-readable name for the status bar and settings menu.
    virtual const char* name() const = 0;
};

// Factory function (defined in engine_gnuchess.cpp). Returns a fresh
// heap-allocated engine. Caller owns and must `delete` it.
Engine* make_gnuchess_engine();
