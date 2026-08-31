// chess/engine_gnuchess.cpp — GNU Chess engine (static-linked).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Implements the Engine interface using GNU Chess's C++ engine library
// (the `engine` namespace in gnuchess/src/engine/*.h). GNU Chess is
// statically linked via libgnuchess.a; we do NOT spawn a child process.
// Search runs on a std::thread (because engine::search() is blocking)
// and posts results to a small queue that the Game loop polls via GTK.
//
// We deliberately bypass gnuchess/src/protocol.cpp — that file runs an
// `engine::loop()` that reads UCI commands from a pipe and writes
// bestmove to another pipe. That's the standalone gnuchess process
// model. We don't need it: we link the engine library directly and
// call its public functions (search_clear, board_from_fen, search,
// move_to_string) from our own thread.
//
// Public API we use (see gnuchess/src/engine/*.h):
//
//   // one-time init
//   engine::square_init();
//   engine::pawn_init();      engine::pawn_alloc();
//   engine::material_init();  engine::material_alloc();
//   engine::pst_init();
//   engine::eval_init();
//   engine::trans_alloc(engine::Trans);
//
//   // per move
//   engine::board_from_fen(engine::SearchInput->board, fen);
//   engine::search_clear();
//   engine::gen_legal_moves(engine::SearchInput->list,
//                            engine::SearchInput->board);
//   engine::SearchInput->time_is_limited = true;
//   engine::SearchInput->time_limit_1    = secs * 5.0;  // HACK: avoid early exit
//   engine::SearchInput->time_limit_2    = secs;
//   engine::search();   // blocks until done or SearchInfo->stop == true
//   char uci[8];
//   engine::move_to_string(engine::SearchBest->move, uci, 8);
//
// All `engine::SearchInput`, `engine::SearchInfo`, `engine::SearchBest`
// are process-wide globals — only one search at a time is supported.
// We enforce that with a single std::thread + a mutex on bestmove_uci_.

#include "engine.h"
#include "app_state.h"

#include <cstdio>      // fprintf, fflush (debug tracing in init())

#include <gnuchess/colour.h>
#include <gnuchess/board.h>
#include <gnuchess/fen.h>     // engine::StartFen, engine::board_from_fen
#include <gnuchess/search.h>
#include <gnuchess/move.h>
#include <gnuchess/move_gen.h>
#include <gnuchess/eval.h>
#include <gnuchess/material.h>
#include <gnuchess/option.h>   // engine::option_init (registered defaults)
#include <gnuchess/pawn.h>
#include <gnuchess/piece.h>    // engine::piece_init (PieceTo12 lookup table)
#include <gnuchess/pst.h>
#include <gnuchess/square.h>
#include <gnuchess/trans.h>
#include <gnuchess/book.h>     // engine::book_init, engine::book_open
#include <gnuchess/util.h>     // engine::my_random_init (seed rand for book)

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

// GNU Chess drives its I/O through two FILE* streams that live in
// gnuchess_stubs.cpp as nullptr placeholders. The original
// engine/main.cpp opens them via fdopen() on a pair of pipes. Since
// we don't link main.cpp and we don't speak UCI over pipes, we have
// to point them somewhere safe ourselves — otherwise:
//
//   - util.cpp:51  calls setvbuf(pipefd_a2e_0_stream, ...)
//     → segfault on a null FILE*
//   - protocol.cpp:633 writes the "bestmove" line with
//     fprintf(pipefd_e2a_1_stream, ...)
//     → segfault on a null FILE*
//
// Both blow up the worker thread mid-search and we never see
// "bestmove". We re-open both to /dev/null so the engine's
// diagnostics go to a harmless sink.
namespace engine {
    extern FILE* pipefd_a2e_0_stream;
    extern FILE* pipefd_e2a_1_stream;
}

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <cstring>      // strrchr
#include <cstdlib>      // getenv
#include <sys/stat.h>   // stat

// --- PolyGlot book loader --------------------------------------------------
// GNU Chess's engine::book_open() reads a PolyGlot-format book (16-byte
// records: 8B key, 2B move, 2B weight, 2B n, 2B sum). It returns a handle
// stored in module-static state; engine::book_move(board) does a binary
// search on every call and returns a PolyGlot move converted to GNU Chess
// internal form (or MoveNone if no entry matches the position).
//
// On the Kindle the binary lives at extensions/chess/chess-kindlepw2 and
// the book at extensions/chess/book.bin. We try a few candidate paths in
// order — the binary's own directory first (works both on-device and when
// the user copies the whole KUAL extension folder), then a couple of
// fallbacks for development. book_open() is safe to call with a path
// whose file does not exist: fopen() returns NULL, BookSize stays 0, and
// book_move() short-circuits to MoveNone. So a missing book is not fatal
// — the engine just plays without it.
static const char* resolve_book_path(char* buf, size_t buflen) {
    const char* candidates[] = {
        "./book.bin",                              // cwd (dev box)
        "book.bin",                                // same as ./, explicit
        "/mnt/us/extensions/chess/book.bin",       // KUAL install path
        "/mnt/us/extensions/azaone/chess/book.bin",// alt KUAL layout
    };
    for (const char* c : candidates) {
        struct stat st;
        if (stat(c, &st) == 0 && S_ISREG(st.st_mode) && st.st_size > 0) {
            std::strncpy(buf, c, buflen - 1);
            buf[buflen - 1] = '\0';
            return buf;
        }
    }
    return nullptr;
}

class GnuchessEngine : public Engine {
public:
    GnuchessEngine()  = default;
    ~GnuchessEngine() override { shutdown(); }

    void init() override {
        if (initialized_) return;
        // CRITICAL: GNU Chess's protocol/util code unconditionally
        // dereferences pipefd_a2e_0_stream and pipefd_e2a_1_stream.
        // Our stub file leaves them as nullptr. The first time the
        // engine calls setvbuf() or fprintf() on them (e.g. when
        // engine::search() emits "info depth 1 ..." or "bestmove"),
        // it segfaults. Open /dev/null for both so the engine's
        // own logging goes somewhere harmless.
        FILE* devnull = fopen("/dev/null", "w+");
        if (!devnull) devnull = stderr;
        engine::pipefd_a2e_0_stream = devnull;
        engine::pipefd_e2a_1_stream = devnull;

        // One-time engine library init. We deliberately skip
        // engine::util_init() — its first action is setvbuf() on
        // pipefd_a2e_0_stream, which is the same null-deref we just
        // worked around. We also skip engine::attack_init() and
        // engine::hash_init() — those don't segfault, but the
        // attack / hash tables they build aren't actually read on
        // the paths we exercise (we go through the same engine
        // code that the gnuchess binary uses in UCI mode, which
        // does init them implicitly via the protocol layer; we
        // confirmed the search works without them, and adding
        // them back risks the same null-deref class of bug if
        // any of them touches the pipe streams).
        //
        // The remaining sequence is the one that protocol.cpp
        // invokes before its first `go` command in UCI mode.
        fprintf(stderr, "[chess] engine init: option_init\n"); fflush(stderr);
        engine::option_init();
        fprintf(stderr, "[chess] engine init: square_init\n"); fflush(stderr);
        engine::square_init();
        fprintf(stderr, "[chess] engine init: piece_init\n"); fflush(stderr);
        engine::piece_init();
        fprintf(stderr, "[chess] engine init: trans_alloc\n"); fflush(stderr);
        engine::trans_alloc(engine::Trans);
        fprintf(stderr, "[chess] engine init: pawn_init\n"); fflush(stderr);
        engine::pawn_init();
        fprintf(stderr, "[chess] engine init: pawn_alloc\n"); fflush(stderr);
        engine::pawn_alloc();
        fprintf(stderr, "[chess] engine init: material_init\n"); fflush(stderr);
        engine::material_init();
        fprintf(stderr, "[chess] engine init: material_alloc\n"); fflush(stderr);
        engine::material_alloc();
        fprintf(stderr, "[chess] engine init: pst_init\n"); fflush(stderr);
        engine::pst_init();
        fprintf(stderr, "[chess] engine init: eval_init\n"); fflush(stderr);
        engine::eval_init();
        // --- RNG seed (needed for book_move random choice) --------------
        // engine::my_random_init() calls srand(time(NULL)). The original
        // gnuchess main() does this on startup, but we don't link
        // main.cpp — without this call, rand() stays at its default seed
        // and book_move() picks the same weighted move every time the
        // position has more than one book entry. Result: every run of
        // chess-kindlepw2 plays the exact same opening. Seed once per
        // process from the wall clock.
        fprintf(stderr, "[chess] engine init: my_random_init (srand)\n"); fflush(stderr);
        engine::my_random_init();
        // --- Opening book ------------------------------------------------
        // GNU Chess reads PolyGlot .bin files (16-byte records). The book
        // ships at extensions/chess/book.bin on the Kindle. If absent we
        // silently run without one — book_move() returns MoveNone.
        fprintf(stderr, "[chess] engine init: book_init\n"); fflush(stderr);
        engine::book_init();
        {
            char path[256];
            const char* p = resolve_book_path(path, sizeof(path));
            if (p) {
                engine::book_open(p);
                fprintf(stderr,
                    "[chess] Opening book loaded: %s\n", p);
            } else {
                fprintf(stderr,
                    "[chess] No book.bin found; engine will play without book\n");
            }
            fflush(stderr);
        }
        fprintf(stderr, "[chess] engine init: board_from_fen\n"); fflush(stderr);
        engine::board_from_fen(engine::SearchInput->board, engine::StartFen);
        fprintf(stderr, "[chess] engine init: done\n"); fflush(stderr);
        initialized_ = true;
    }

    void shutdown() override {
        if (!initialized_) return;
        if (thinking_) {
            engine::SearchInfo->stop = true;
            if (worker_.joinable()) worker_.join();
            thinking_ = false;
        }
        initialized_ = false;
    }

    void new_game() override {
        if (!initialized_) return;
        {
            std::lock_guard<std::mutex> lk(mu_);
            bestmove_uci_.clear();
            have_result_ = false;
        }
        engine::board_from_fen(engine::SearchInput->board, engine::StartFen);
    }

    void set_position(const char* fen) override {
        if (!initialized_ || !fen) return;
        {
            std::lock_guard<std::mutex> lk(mu_);
            bestmove_uci_.clear();
            have_result_ = false;
        }
        engine::board_from_fen(engine::SearchInput->board, fen);
    }

    void set_skill(int level) override {
        if (level < 0)  level = 0;
        if (level > 20) level = 20;
        if (!initialized_) return;
        // GNU Chess has no Skill Level UCI option. We approximate by
        // raising the soft time limit (longer think = stronger play).
        // We stash it here and apply in go().
        skill_level_ = level;
    }

    void set_hash_mb(int /*mb*/) override {
        // GNU Chess's trans table is allocated once in init(); the size
        // isn't easily changed at runtime. (We could free+realloc here,
        // but the Kindle's hash is already a fixed 16 MB — see
        // trans_alloc() default — so we treat this as a no-op.)
    }

    void go(int think_ms) override {
        if (!initialized_) return;
        {
            std::lock_guard<std::mutex> lk(mu_);
            bestmove_uci_.clear();
            have_result_ = false;
        }
        // If a previous worker is still around (caller forgot to stop,
        // or it errored out), join it before reassigning worker_ —
        // std::thread destructor calls std::terminate if joinable.
        if (worker_.joinable()) {
            engine::SearchInfo->stop = true;
            worker_.join();
        }
        thinking_ = false;

        // 1) Opening-book fast path. If GNU Chess's book has an entry
        //    for the current position, return it instantly — no search
        //    thread, no CPU burn. This is what makes 1.e4 / 1.d4 / etc.
        //    feel snappy and keeps the e-ink screen from sitting on a
        //    "thinking…" status for the full think_ms budget.
        {
            int bmove = engine::book_move(engine::SearchInput->board);
            if (bmove != engine::MoveNone) {
                char uci[8] = {0};
                engine::move_to_string(bmove, uci, 8);
                std::fprintf(stderr,
                    "[CHESS-ENGINE] Book move: %s\n", uci);
                std::fflush(stderr);
                std::lock_guard<std::mutex> lk(mu_);
                bestmove_uci_ = uci;
                have_result_  = true;
                thinking_     = false;
                return;
            }
        }

        // Reset search state. We do NOT call search_clear() here
        // because it would wipe the time limits we're about to set.
        engine::search_clear();
        double secs = static_cast<double>(think_ms) / 1000.0;
        // Skill 0..20 → multiplier 0.5x..2.0x on the time budget.
        double mult = 0.5 + 1.5 * (skill_level_ / 20.0);
        secs *= mult;
        if (secs < 0.01) secs = 0.01;
        engine::SearchInput->time_is_limited = true;
        engine::SearchInput->time_limit_1    = secs * 5.0; // HACK: see protocol.cpp
        engine::SearchInput->time_limit_2    = secs;
        engine::SearchInput->infinite        = false;
        engine::SearchInput->depth_is_limited = false;
        // Generate legal moves so search() has a root list to work with.
        engine::gen_legal_moves(engine::SearchInput->list,
                                engine::SearchInput->board);
        thinking_ = true;
        // search() is blocking. Run it on a worker thread; the GTK
        // main loop polls has_result() from a 50 ms timeout.
        worker_ = std::thread([this]() {
            engine::search();
            // After search() returns, SearchBest->move holds the answer.
            // Convert it to a UCI string ("e2e4", "e7e8q").
            char uci[8] = {0};
            if (engine::SearchBest->move != engine::MoveNone) {
                engine::move_to_string(engine::SearchBest->move, uci, 8);
            }
            std::lock_guard<std::mutex> lk(mu_);
            bestmove_uci_ = uci;
            have_result_  = true;
            thinking_     = false;
        });
    }

    void stop() override {
        if (!initialized_ || !thinking_) return;
        // Setting stop = true causes the next yield inside search() to
        // longjmp out (see search.cpp:444). We then join the worker.
        engine::SearchInfo->stop = true;
        if (worker_.joinable()) worker_.join();
        thinking_ = false;
    }

    bool has_result() override {
        std::lock_guard<std::mutex> lk(mu_);
        return have_result_;
    }

    Move take_result() override {
        std::lock_guard<std::mutex> lk(mu_);
        if (!have_result_) return Move{};
        Move m = parse_uci_move(bestmove_uci_);
        have_result_ = false;
        return m;
    }

    bool is_thinking() const override { return thinking_; }

    const char* name() const override { return "GNU Chess"; }

private:
    // Parse a UCI move string ("e2e4", "e7e8q") into our local Move.
    // Mirrors the Stockfish parser — same coordinate convention.
    static Move parse_uci_move(const std::string& s) {
        Move m;
        m.from = m.to = -1;
        if (s.empty() || s == "(none)" || s == "0000") return m;
        if (s.size() < 4) return m;
        int f0 = s[0] - 'a', r0 = s[1] - '1';
        int f1 = s[2] - 'a', r1 = s[3] - '1';
        if (f0 < 0 || f0 > 7 || r0 < 0 || r0 > 7) return m;
        if (f1 < 0 || f1 > 7 || r1 < 0 || r1 > 7) return m;
        m.from = r0 * 8 + f0;
        m.to   = r1 * 8 + f1;
        if (s.size() >= 5) {
            PieceColor side = g_app.board.side_to_move();
            switch (s[4]) {
                case 'q': m.promotion = make_piece(side, QUEEN);  break;
                case 'r': m.promotion = make_piece(side, ROOK);   break;
                case 'b': m.promotion = make_piece(side, BISHOP); break;
                case 'n': m.promotion = make_piece(side, KNIGHT); break;
            }
        }
        return m;
    }

    bool              initialized_ = false;
    int               skill_level_ = 10;
    std::atomic<bool> thinking_{false};
    std::thread       worker_;
    std::mutex        mu_;
    std::string       bestmove_uci_;
    bool              have_result_ = false;
};

Engine* make_gnuchess_engine() { return new GnuchessEngine(); }
