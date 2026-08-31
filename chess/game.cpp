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
#include <unistd.h>        // usleep (hint poll loop)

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
    // Reject the move if it's not the human's side. (EVE mode and
    // PVE mode when it's the engine's turn both reject human input.)
    if (engine_to_move_now()) return false;

    // Validate: the move must be one of legal_moves(). UI builds
    // candidates from legal_moves_from() so this is normally true,
    // but we re-check here as a safety net.
    std::vector<Move> legal = g_app.board.legal_moves();
    Move chosen;
    bool found = false;

    // First pass: exact match (from, to, promotion). The UI always
    // sends the promotion piece the user picked (q/r/b/n) when a
    // pawn is on the back rank, so this covers every legal move
    // including promotions. (The earlier code had a second pass that
    // required lm.promotion==0 && m.promotion==0 — that condition is
    // impossible to satisfy for a promotion move, so it rejected
    // every promotion. Removed.)
    for (const Move& lm : legal) {
        if (lm.from == m.from && lm.to == m.to &&
            lm.promotion == m.promotion) {
            chosen = lm;
            found  = true;
            break;
        }
    }
    if (!found) return false;

    UndoInfo u = g_app.board.make(chosen);
    g_history.push_back({chosen, u});
    g_app.hint_from = g_app.hint_to = -1;
    g_app.selected_sq   = -1;
    g_app.last_from     = chosen.from;
    g_app.last_to       = chosen.to;

    // Діагностика: повідомити про хід людини + намалювати дошку.
    std::fprintf(stderr,
        "[CHESS-MOVE] Human executed: %s -> %s\n",
        sq_name(chosen.from).c_str(), sq_name(chosen.to).c_str());
    std::fflush(stderr);
    g_app.board.print_ascii_board();

    // Один реальний хід = один інкремент лічильника auto-clean. Без
    // цього counter простоюємо і GC16 не запуститься; або навпаки —
    // наростає без прив'язки до ходів, якщо лічити в on_expose.
    g_app.partial_counter++;
    if (g_app.partial_counter >= g_app.AUTO_CLEAN_LIMIT) {
        hardware_refresh_full();
    }

    if (check_terminal()) return true;

    // If the engine moves next, kick off its search now so game_tick()
    // doesn't have to wait for the next timeout. The engine's go() is
    // non-blocking, so this is fast.
    if (engine_to_move_now() && !g_app.engine_thinking) {
        std::fprintf(stderr,
            "[CHESS-ENGINE] Starting engine search for %s (%d ms)...\n",
            (g_app.board.side_to_move() == WHITE) ? "White" : "Black",
            g_app.think_ms);
        std::fflush(stderr);
        g_app.engine->set_position(g_app.board.to_fen().c_str());
        g_app.engine->go(g_app.think_ms);
        g_app.engine_thinking = true;
    }
    return true;
}

void game_tick() {
    // 0) ЗАМОРОЗКА: якщо відкрито меню налаштувань — нічого не робимо.
    //    Це зупиняє рушій у фоні (CPU/батарея) і запобігає випадковим
    //    ходам у режимі EVE, поки користувач змінює параметри.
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

    // У PvE відкочуємо одразу 2 ходи (бота і свій), щоб після
    // Undo знову був хід людини. У PvP — лише 1 півхід.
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

    g_app.result = GAME_PLAYING;
    g_app.selected_sq = -1;
    g_app.hint_from = g_app.hint_to = -1;

    // Синхронізуємо FEN з рушієм, щоб наступний go() стартував
    // з правильної позиції.
    if (g_app.engine) g_app.engine->set_position(g_app.board.to_fen().c_str());
    return true;
}

void game_force_move() {
    if (g_app.result != GAME_PLAYING) return;
    if (g_app.engine_thinking) {
        // Рушій вже думає — змусити його зупинитись і віддати найкращий хід.
        g_app.engine->stop();
    } else if (g_app.engine) {
        // Хід людини — попросити рушій зробити хід за поточну сторону.
        g_app.engine->set_position(g_app.board.to_fen().c_str());
        g_app.engine->go(g_app.think_ms);
        g_app.engine_thinking = true;
    }
}

void game_request_hint() {
    if (g_app.result != GAME_PLAYING) return;
    if (!g_app.engine) return;

    // Guard: якщо рушій зараз уже думає (типова ситуація у PvE одразу
    // після ходу людини), запускати другий пошук заборонено — він би
    // зупинив поточний і вкрав результат, що зламає черговість ходів.
    // У такому разі показуємо лише fallback (перше взяття) і виходимо.
    if (g_app.engine_thinking) {
        std::vector<Move> legal = g_app.board.legal_moves();
        if (legal.empty()) return;
        Move best = legal.front();
        for (const Move& lm : legal) {
            if (lm.captured != 0) { best = lm; break; }
        }
        g_app.hint_from = best.from;
        g_app.hint_to   = best.to;
        return;
    }

    // Синхронний «мікро-пошук» рушія на 250 мс. Синхронний — бо
    // підказка мусить з'явитися миттєво при натисканні кнопки Hint,
    // а game_tick() викликається лише раз на 50 мс із GTK main loop.
    // Блокуємо main loop, але не більше ніж на 5 секунд (на випадок
    // якщо рушій з якихось причин не поверне результат).
    g_app.engine->set_position(g_app.board.to_fen().c_str());
    g_app.engine->go(250);

    const int HINT_BUDGET_MS   = 5000;
    const int HINT_POLL_USLEEP = 10000;  // 10 мс
    const int HINT_POLL_ITERS  = HINT_BUDGET_MS * 1000 / HINT_POLL_USLEEP;
    int waited_iters = 0;
    while (!g_app.engine->has_result() && waited_iters < HINT_POLL_ITERS) {
        usleep(HINT_POLL_USLEEP);
        waited_iters++;
    }

    if (!g_app.engine->has_result()) {
        // Рушій не вклався — мовчки відміняємо пошук і показуємо
        // fallback. Не валимо UI, бо кнопка Hint не критична.
        g_app.engine->stop();
        std::vector<Move> legal = g_app.board.legal_moves();
        if (legal.empty()) return;
        Move best = legal.front();
        for (const Move& lm : legal) {
            if (lm.captured != 0) { best = lm; break; }
        }
        g_app.hint_from = best.from;
        g_app.hint_to   = best.to;
        return;
    }

    Move m = g_app.engine->take_result();
    if (m.from >= 0 && m.to >= 0) {
        g_app.hint_from = m.from;
        g_app.hint_to   = m.to;
    } else {
        // Рушій повернув невалідний хід (наприклад, MoveNone) — fallback.
        std::vector<Move> legal = g_app.board.legal_moves();
        if (legal.empty()) return;
        Move best = legal.front();
        for (const Move& lm : legal) {
            if (lm.captured != 0) { best = lm; break; }
        }
        g_app.hint_from = best.from;
        g_app.hint_to   = best.to;
    }
}

GameResult game_result() {
    return g_app.result;
}
