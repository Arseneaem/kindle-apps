// chess/game.cpp — game controller: glues Board + Engine together
// for PVE / EVE / PVP modes.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// See game.h for an overview. The short version: we own the Board
// (g_app.board) and the Engine* (g_app.engine), and we decide whose
// turn it is. Human input arrives via game_apply_human_move(); the
// engine's bestmove arrives via game_tick(). The engine is non-
// blocking — we just poll has_result() from the GTK main loop.

#include "game.h"
#include "engine.h"        // Engine interface
#include "app_state.h"     // g_app
#include "board.h"         // sq_name (diagnostics)
#include "epdc.h"          // hardware_refresh_full (auto-clean refresh)

#include <cstring>         // strcmp
#include <cstdio>          // fprintf, fflush
#include <ctime>           // clock_gettime, CLOCK_MONOTONIC
#include <string>
#include <vector>

namespace {

// --- Move history (для Undo) ----------------------------------------------
// Зберігаємо кожен зроблений хід разом з UndoInfo, яка потрібна для
// коректного відкату позиції назад. У PvE Undo відкочує одразу 2
// півходи (свій + рушія), у PvP — 1.
struct HistoryEntry {
    Move     m;
    UndoInfo u;
};
std::vector<HistoryEntry> g_history;

// --- Material evaluation cache ------------------------------------------
// The renderer (draw_player_card, draw_moves_box) reads the captured-
// piece counts and the score difference on every expose. Recomputing
// from scratch (scan 64 squares) each frame is cheap but pointless —
// the material only changes when make()/unmake() runs, which is
// exactly when game.cpp knows. Refresh in lockstep with the board.

// Material value table indexed by PieceType (NO_PIECE..KING = 0..6).
// KING is listed as 0 because it can't be captured — both sides start
// with one and it's never a piece on the captured list.
constexpr int PIECE_VALUE[7] = { 0, 1, 3, 3, 5, 9, 0 };

void refresh_material_cache() {
    const int initial[2][7] = {
        // PAWN N B R Q K — both sides start with the same army.
        { 0, 8, 2, 2, 2, 1, 1 },
        { 0, 8, 2, 2, 2, 1, 1 }
    };
    int current[2][7] = {};

    for (int sq = 0; sq < 64; ++sq) {
        int p = g_app.board.piece_at(sq);
        if (p == 0) continue;
        PieceColor c = piece_color(p);
        PieceType  t = piece_type(p);
        if ((int)t < 7) {
            current[c][t]++;
        }
    }

    g_app.mat_white_score = 0;
    g_app.mat_black_score = 0;
    for (int c = 0; c < 2; ++c) {
        for (int t = PAWN; t <= KING; ++t) {
            if (t != KING) {
                if (c == WHITE) g_app.mat_white_score += current[c][t] * PIECE_VALUE[t];
                else            g_app.mat_black_score += current[c][t] * PIECE_VALUE[t];
            }
            int cap = initial[c][t] - current[c][t];
            if      (c == WHITE) g_app.mat_white_captured[t] = (cap > 0) ? cap : 0;
            else                 g_app.mat_black_captured[t] = (cap > 0) ? cap : 0;
        }
    }
}

// --- Timing helpers -------------------------------------------------------
// game_tick() debounces back-to-back engine moves in EVE mode so the
// user can see the position on the e-ink display before the next
// search starts. Without this, the engine would fire e2e4 → e7e5
// faster than the display can refresh.
constexpr int EVE_TICK_DEBOUNCE_MS = 250;

// Monotonic ms since some arbitrary epoch. Used for the debounce.
long now_monotonic_ms() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long)(ts.tv_sec) * 1000L + (long)(ts.tv_nsec / 1000000L);
}

// --- Turn classification --------------------------------------------------
// Returns true if it's currently the *engine's* turn to move — i.e.
// the engine is the player who has to make a move in this mode.
// PVP mode is always "human's turn" (the engine is never asked to
// think). PVE mode flips on human_side. EVE mode is always "engine's
// turn" (it plays both sides).
bool engine_to_move_now() {
    if (g_app.mode == MODE_PVP) return false;
    if (g_app.mode == MODE_EVE) return true;
    // PVE: engine moves for the side that is NOT the human.
    return g_app.board.side_to_move() != g_app.human_side;
}

// --- Engine result application --------------------------------------------
// Validate the engine's UCI move against our local Board, apply it,
// and update the result. Returns true if the move was applied
// (whether it was legal or we had to fall back to a legal move); the
// caller uses this only to decide whether to refresh the board.
//
// The "fallback to a legal move" path is important: if the engine
// returns an illegal move for any reason (corrupted hash, race
// condition, buggy engine port), we don't crash — we pick the first
// legal move and apply that instead. We'd rather play a legal move
// than hang or freeze the UI.
bool apply_engine_result() {
    Move engine_move = g_app.engine->take_result();
    g_app.engine_thinking = false;

    // Empty move → engine had no move to make (e.g. mate/stalemate
    // detected, or it returned "(none)"). game_check_terminal() will
    // pick this up on the next tick.
    if (engine_move.from < 0 || engine_move.to < 0) {
        return false;
    }

    // Validate against local legal_moves. Find the matching legal
    // move (this also resolves any ambiguity about flags like
    // is_castle / is_ep / promotion) and apply that one.
    std::vector<Move> legal = g_app.board.legal_moves();
    Move chosen;
    bool found = false;
    for (const Move& lm : legal) {
        if (lm.from == engine_move.from &&
            lm.to   == engine_move.to   &&
            lm.promotion == engine_move.promotion) {
            chosen  = lm;
            found   = true;
            break;
        }
    }
    if (!found) {
        // Engine sent an illegal move. As a last resort pick the
        // first legal move so the game can continue.
        if (!legal.empty()) {
            chosen = legal.front();
            found  = true;
        } else {
            // No legal moves at all — game is over.
            return false;
        }
    }

    UndoInfo u = g_app.board.make(chosen);
    g_history.push_back({chosen, u});
    refresh_material_cache();
    g_app.hint_from = g_app.hint_to = -1;
    g_app.last_from   = chosen.from;
    g_app.last_to     = chosen.to;

    // Діагностика: повідомити про хід рушія + намалювати дошку.
    std::fprintf(stderr,
        "[CHESS-ENGINE] Engine played: %s -> %s\n",
        sq_name(chosen.from).c_str(), sq_name(chosen.to).c_str());
    std::fflush(stderr);
    g_app.board.print_ascii_board();

    // Лічильник інкрементуємо ТІЛЬКИ при реальних ходах (не в on_expose).
    // Один хід = один інкремент. Повний GC16 refresh виконується раз на
    // 60 ходів для зчищення накопиченого ghosting від A2 waveform.
    g_app.partial_counter++;
    if (g_app.partial_counter >= g_app.AUTO_CLEAN_LIMIT) {
        hardware_refresh_full();
    }

    return true;
}

// --- Terminal-state detection --------------------------------------------
// Recompute g_app.result from the current board. Called after every
// move (human or engine). Sets:
bool check_terminal() {
    // 50-move rule and insufficient material: the Board knows.
    if (g_app.board.is_draw() || g_app.board.is_stalemate()) {
        g_app.result = g_app.board.is_stalemate() ? GAME_STALEMATE
                                                  : GAME_DRAW;
        return true;
    }
    if (g_app.board.is_checkmate()) {
        // The side that just moved delivered mate — the side to move
        // (who is now in checkmate) loses.
        g_app.result = (g_app.board.side_to_move() == WHITE)
                           ? GAME_BLACK_WINS
                           : GAME_WHITE_WINS;
        return true;
    }
    g_app.result = GAME_PLAYING;
    return false;
}

}  // namespace

// --- Public API ----------------------------------------------------------

void game_init() {
    // Reset the board to the standard starting position.
    g_app.board.reset();
    g_app.result          = GAME_PLAYING;
    g_app.selected_sq     = -1;
    g_app.last_from       = -1;
    g_app.last_to         = -1;
    g_app.engine_thinking = false;
    g_app.last_engine_pick_ms = 0;
    g_history.clear();
    g_app.hint_from = g_app.hint_to = -1;

    if (g_app.engine) {
        g_app.engine->init();
        g_app.engine->new_game();
        g_app.engine->set_skill(g_app.skill_level);
        // Push the starting FEN to the engine so its internal board
        // is in sync. (engine->new_game() already does this for most
        // engines, but a redundant set_position is cheap and safer.)
        g_app.engine->set_position(g_app.board.to_fen().c_str());
    }

    refresh_material_cache();

    // Діагностика: початкова позиція + конфігурація сесії.
    std::fprintf(stderr,
        "\n[CHESS-INIT] New session | mode=%d (%s) | human_side=%s | "
        "skill=%d | think=%dms\n",
        (int)g_app.mode,
        (g_app.mode == MODE_PVE) ? "Human vs GNU Chess"
            : (g_app.mode == MODE_EVE) ? "GNU Chess vs GNU Chess"
            : "Hot-seat (2 humans)",
        (g_app.human_side == WHITE) ? "White" : "Black",
        g_app.skill_level, g_app.think_ms);
    std::fflush(stderr);
    g_app.board.print_ascii_board();
}

void game_new() {
    // Stop any in-flight search before we throw the board away.
    game_stop_engine();
    game_init();
}

bool game_apply_human_move(const Move& m) {
    if (engine_to_move_now()) return false;

    std::vector<Move> legal = g_app.board.legal_moves();
    Move chosen;
    bool found = false;

    int default_promo = 0;
    if (piece_type(m.piece) == PAWN) {
        int to_rank = sq_rank(m.to);
        if (to_rank == 7 || to_rank == 0) {
            default_promo = make_piece(g_app.board.side_to_move(), QUEEN);
        }
    }

    for (const Move& lm : legal) {
        int expected_promo = (m.promotion != 0) ? m.promotion : default_promo;
        if (lm.from == m.from && lm.to == m.to && lm.promotion == expected_promo) {
            chosen = lm;
            found  = true;
            break;
        }
    }
    if (!found) return false;

    UndoInfo u = g_app.board.make(chosen);
    g_history.push_back({chosen, u});
    refresh_material_cache();
    g_app.hint_from = g_app.hint_to = -1;
    g_app.selected_sq   = -1;
    g_app.last_from     = chosen.from;
    g_app.last_to       = chosen.to;

    std::fprintf(stderr,
        "[CHESS-MOVE] Human executed: %s -> %s%s\n",
        sq_name(chosen.from).c_str(), sq_name(chosen.to).c_str(),
        chosen.promotion ? " (Promoted to Queen)" : "");
    std::fflush(stderr);
    g_app.board.print_ascii_board();

    g_app.partial_counter++;
    if (g_app.partial_counter >= g_app.AUTO_CLEAN_LIMIT) {
        hardware_refresh_full();
    }

    if (check_terminal()) return true;

    if (engine_to_move_now() && !g_app.engine_thinking) {
        std::fprintf(stderr,
            "[CHESS-ENGINE] Starting engine search for %s (%d ms)...\n",
            (g_app.board.side_to_move() == WHITE) ? "White" : "Black",
            g_app.think_ms);
        std::fflush(stderr);
        g_app.engine->set_position(g_app.board.to_fen().c_str());
        g_app.engine->go(g_app.think_ms);
        g_app.engine_thinking = g_app.engine->is_thinking();
    }
    return true;
}

void game_tick() {
    if (g_app.settings_open) return;

    // 1) If the game is over, do nothing. The UI will show the result
    //    overlay and the only way out is "New game".
    if (g_app.result != GAME_PLAYING) return;

    // 2) Poll the engine for a result of the current go(). If it has
    //    one, apply it and check for terminal state.
    if (g_app.engine && g_app.engine_thinking && g_app.engine->has_result()) {
        apply_engine_result();
        check_terminal();
    }

    // 3) If the game ended on the engine's last move, stop here.
    if (g_app.result != GAME_PLAYING) return;

    // 4) If the engine should be thinking but isn't, start it (this
    //    is the path for EVE mode and for PVE mode after the human
    //    just moved). We debounce EVE back-to-back moves so the e-ink
    //    display can refresh between them.
    if (engine_to_move_now() && !g_app.engine_thinking) {
        long now = now_monotonic_ms();
        int  debounce = (g_app.mode == MODE_EVE) ? EVE_TICK_DEBOUNCE_MS : 0;
        if (g_app.last_engine_pick_ms == 0 ||
            now - g_app.last_engine_pick_ms >= debounce) {
            std::fprintf(stderr,
                "[CHESS-ENGINE] Starting engine search for %s (%d ms)...\n",
                (g_app.board.side_to_move() == WHITE) ? "White" : "Black",
                g_app.think_ms);
            std::fflush(stderr);
            g_app.engine->set_position(g_app.board.to_fen().c_str());
            g_app.engine->go(g_app.think_ms);
            g_app.engine_thinking = true;
            g_app.last_engine_pick_ms = now;
        }
    }
}

void game_stop_engine() {
    if (!g_app.engine) {
        g_app.engine_thinking = false;
        return;
    }
    if (g_app.engine_thinking) {
        g_app.engine->stop();
    }
    g_app.engine_thinking = false;
}

bool game_undo() {
    if (g_history.empty()) return false;
    if (g_app.engine_thinking) game_stop_engine();

    if (g_app.mode == MODE_PVE) {
        if (g_app.board.side_to_move() == g_app.human_side && g_history.size() >= 2) {
            auto e1 = g_history.back(); g_history.pop_back(); g_app.board.unmake(e1.m, e1.u);
            auto e2 = g_history.back(); g_history.pop_back(); g_app.board.unmake(e2.m, e2.u);
        } else if (!g_history.empty()) {
            auto e = g_history.back(); g_history.pop_back(); g_app.board.unmake(e.m, e.u);
        }
    } else {
        auto e = g_history.back(); g_history.pop_back(); g_app.board.unmake(e.m, e.u);
    }

    if (!g_history.empty()) {
        g_app.last_from = g_history.back().m.from;
        g_app.last_to   = g_history.back().m.to;
    } else {
        g_app.last_from = g_app.last_to = -1;
    }

    refresh_material_cache();
    g_app.result = GAME_PLAYING;
    g_app.selected_sq = -1;
    g_app.hint_from = g_app.hint_to = -1;

    if (g_app.engine) g_app.engine->set_position(g_app.board.to_fen().c_str());
    return true;
}

void game_force_move() {
    if (g_app.result != GAME_PLAYING) return;
    if (g_app.engine_thinking) {
        g_app.engine->stop();
    } else if (g_app.engine) {
        g_app.engine->set_position(g_app.board.to_fen().c_str());
        g_app.engine->go(g_app.think_ms);
        g_app.engine_thinking = true;
    }
}

void game_request_hint() {
    if (g_app.result != GAME_PLAYING) return;
    std::vector<Move> legal = g_app.board.legal_moves();
    if (legal.empty()) return;

    Move best = legal.front();
    for (const Move& lm : legal) {
        if (lm.captured != 0) { best = lm; break; }
    }
    g_app.hint_from = best.from;
    g_app.hint_to   = best.to;
}

// Castle destination squares by algebraic file (g1/g8 = king side,
// c1/c8 = queen side). Board indexing: 0=a1, 1=b1, ..., 7=h1, ..., 63=h8.
constexpr int SQ_G1 = 6,  SQ_C1 = 2;
constexpr int SQ_G8 = 62, SQ_C8 = 58;

namespace {

// Format a single half-move as SAN with Unicode chess glyphs (♔♕ etc.).
// Pawn moves use just the destination square ("e4"); piece moves
// prepend the glyph ("♘f3"); captures get "x"; pawn captures get the
// origin file ("♟xe5"); promotions append "=Q".
std::string format_move_figurine(const HistoryEntry& entry) {
    const Move& m = entry.m;
    if (m.is_castle) {
        if (m.to == SQ_G1 || m.to == SQ_G8) return "O-O";
        if (m.to == SQ_C1 || m.to == SQ_C8) return "O-O-O";
    }
    PieceColor c = piece_color(m.piece);
    PieceType  t = piece_type(m.piece);
    std::string s;

    switch (t) {
        case KNIGHT: s += (c == WHITE) ? "♘" : "♞"; break;
        case BISHOP: s += (c == WHITE) ? "♗" : "♝"; break;
        case ROOK:   s += (c == WHITE) ? "♖" : "♜"; break;
        case QUEEN:  s += (c == WHITE) ? "♕" : "♛"; break;
        case KING:   s += (c == WHITE) ? "♔" : "♚"; break;
        default:     break; // Pawns have no prefix glyph in SAN.
    }

    if (m.captured != 0 || m.is_ep) {
        if (t == PAWN) s += (char)('a' + sq_file(m.from));
        s += "x";
    }
    s += sq_name(m.to);

    if (m.promotion != 0) {
        PieceColor pc = piece_color(m.promotion);
        PieceType  pt = piece_type(m.promotion);
        s += "=";
        switch (pt) {
            case QUEEN:  s += (pc == WHITE) ? "♕" : "♛"; break;
            case ROOK:   s += (pc == WHITE) ? "♖" : "♜"; break;
            case BISHOP: s += (pc == WHITE) ? "♗" : "♝"; break;
            case KNIGHT: s += (pc == WHITE) ? "♘" : "♞"; break;
            default: break;
        }
    }
    return s;
}

}  // namespace

std::string game_get_moves_log() {
    if (g_history.empty()) return "Game started — White to move";

    const int max_halfmoves = 24;
    int total  = (int)g_history.size();
    int start  = 0;
    std::string res;

    if (total > max_halfmoves) {
        start = total - max_halfmoves;
        if (start % 2 != 0) start--;
        res = "... ";
    }

    for (int i = start; i < total; ++i) {
        int move_num = (i / 2) + 1;
        if (i % 2 == 0) {
            if (!res.empty() && res != "... ") res += "   ";
            res += std::to_string(move_num) + ". " + format_move_figurine(g_history[i]);
        } else {
            res += " " + format_move_figurine(g_history[i]);
        }
    }
    return res;
}

GameResult game_result() {
    return g_app.result;
}
