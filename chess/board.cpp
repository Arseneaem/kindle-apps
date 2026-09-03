// chess/board.cpp — board model and move generator.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Self-contained move generator. The generator is intentionally
// engine-agnostic so the UI and input layers do not depend on either
// Stockfish or GNU Chess internals. FEN-based exchange with the engine
// happens through to_fen()/load_fen() — both engines speak UCI with a
// `position fen` command, so a single string is enough.

#include "board.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

// --- Castling bit flags --------------------------------------------------
static const int CASTLE_WK = 1;
static const int CASTLE_WQ = 2;
static const int CASTLE_BK = 4;
static const int CASTLE_BQ = 8;

// --- Direction tables ----------------------------------------------------
// Knight offsets (8 of them, in (df, dr) pairs).
static const int KNIGHT_DX[8] = { 1, 2,  2,  1, -1, -2, -2, -1 };
static const int KNIGHT_DY[8] = { 2, 1, -1, -2, -2, -1,  1,  2 };
// King / sliding-piece offsets.
static const int KING_DX[8]   = { 1, 1, 1, 0, 0, -1, -1, -1 };
static const int KING_DY[8]   = { 1, 0, -1, 1, -1, 1, 0, -1 };
// Sliding directions (bishop + rook + queen).
static const int SLIDER_DX[8] = { 1, 1, -1, -1, 1, 0, -1,  0 };
static const int SLIDER_DY[8] = { 1, -1, 1, -1, 0, 1, 0, -1 };

// --- Square helpers ------------------------------------------------------
static bool on_board(int f, int r) { return f >= 0 && f < 8 && r >= 0 && r < 8; }

Board::Board() { reset(); }

void Board::reset() {
    // Стандартна початкова позиція. Індекси йдуть a1..h1, потім a2..h2,
    // ..., a8..h8 (sq = rank*8 + file, тобто sq 0..63).
    static const int initial[64] = {
        // Rank 1: sq 0..7 (a1..h1)
        make_piece(WHITE, ROOK),   make_piece(WHITE, KNIGHT), make_piece(WHITE, BISHOP), make_piece(WHITE, QUEEN),
        make_piece(WHITE, KING),   make_piece(WHITE, BISHOP), make_piece(WHITE, KNIGHT), make_piece(WHITE, ROOK),
        // Rank 2: sq 8..15 (a2..h2)
        make_piece(WHITE, PAWN),   make_piece(WHITE, PAWN),   make_piece(WHITE, PAWN),   make_piece(WHITE, PAWN),
        make_piece(WHITE, PAWN),   make_piece(WHITE, PAWN),   make_piece(WHITE, PAWN),   make_piece(WHITE, PAWN),
        // Ranks 3..6: sq 16..47 — порожні
        0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
        0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
        // Rank 7: sq 48..55 (a7..h7)
        make_piece(BLACK, PAWN),   make_piece(BLACK, PAWN),   make_piece(BLACK, PAWN),   make_piece(BLACK, PAWN),
        make_piece(BLACK, PAWN),   make_piece(BLACK, PAWN),   make_piece(BLACK, PAWN),   make_piece(BLACK, PAWN),
        // Rank 8: sq 56..63 (a8..h8)
        make_piece(BLACK, ROOK),   make_piece(BLACK, KNIGHT), make_piece(BLACK, BISHOP), make_piece(BLACK, QUEEN),
        make_piece(BLACK, KING),   make_piece(BLACK, BISHOP), make_piece(BLACK, KNIGHT), make_piece(BLACK, ROOK),
    };
    // Кількість ініціалізаторів у масиві точно дорівнює 64; компілятор
    // інакше видасть "excess elements in array initializer" — це пастка,
    // яка вже траплялася і зсувала фігури по клітинках на 1+ ранґ.
    static_assert(sizeof(initial) / sizeof(initial[0]) == 64,
                  "Board::reset(): initial[] must have exactly 64 elements");
    std::memcpy(squares, initial, sizeof(squares));
    side     = WHITE;
    castling = CASTLE_WK | CASTLE_WQ | CASTLE_BK | CASTLE_BQ;
    ep_sq    = -1;
    halfmove = 0;
    fullmove = 1;
}

// --- FEN ------------------------------------------------------------------
bool Board::load_fen(const char* fen) {
    if (!fen) return false;
    // 1. piece placement.
    // FEN lists ranks from 8 down to 1, left to right. We track the current
    // (file, rank) as we parse, and compute sq = rank*8 + file.
    for (int i = 0; i < 64; ++i) squares[i] = 0;
    int f = 0, r = 7;
    for (const char* p = fen; *p && *p != ' '; ++p) {
        if (*p == '/') {
            if (f != 8) return false;
            f = 0; --r;
            continue;
        }
        if (*p >= '1' && *p <= '8') {
            f += (*p - '0');
            if (f > 8 || r < 0) return false;
            continue;
        }
        PieceColor c = (*p >= 'A' && *p <= 'Z') ? WHITE : BLACK;
        PieceType  t = NO_PIECE;
        switch (*p) {
            case 'p': case 'P': t = PAWN;   break;
            case 'n': case 'N': t = KNIGHT; break;
            case 'b': case 'B': t = BISHOP; break;
            case 'r': case 'R': t = ROOK;   break;
            case 'q': case 'Q': t = QUEEN;  break;
            case 'k': case 'K': t = KING;   break;
            default: return false;
        }
        if (f >= 8 || r < 0) return false;
        squares[sq_make(f, r)] = make_piece(c, t);
        ++f;
    }
    if (f != 8 || r != 0) return false;   // last rank must end exactly at file=8, rank=0
    // 2. side to move
    while (*fen == ' ') ++fen;
    while (*fen && *fen != ' ') ++fen;
    while (*fen == ' ') ++fen;
    if (*fen != 'w' && *fen != 'b') return false;
    side = (*fen == 'w') ? WHITE : BLACK;
    ++fen;
    // 3. castling
    while (*fen == ' ') ++fen;
    castling = 0;
    if (*fen == '-') { ++fen; }
    else {
        for (; *fen && *fen != ' '; ++fen) {
            if      (*fen == 'K') castling |= CASTLE_WK;
            else if (*fen == 'Q') castling |= CASTLE_WQ;
            else if (*fen == 'k') castling |= CASTLE_BK;
            else if (*fen == 'q') castling |= CASTLE_BQ;
        }
    }
    // 4. en-passant
    while (*fen == ' ') ++fen;
    if (*fen == '-') { ep_sq = -1; ++fen; }
    else {
        if (*fen < 'a' || *fen > 'h' || fen[1] < '1' || fen[1] > '8') return false;
        ep_sq = sq_make(*fen - 'a', fen[1] - '1');
        fen += 2;
    }
    // 5. halfmove / fullmove (optional)
    halfmove = 0; fullmove = 1;
    while (*fen == ' ') ++fen;
    if (*fen) {
        std::sscanf(fen, "%d %d", &halfmove, &fullmove);
    }
    return true;
}

std::string Board::to_fen() const {
    char buf[128];
    int  pos = 0;
    for (int r = 7; r >= 0; --r) {
        int empty = 0;
        for (int f = 0; f < 8; ++f) {
            int p = squares[sq_make(f, r)];
            if (p == 0) { ++empty; continue; }
            if (empty) { buf[pos++] = '0' + empty; empty = 0; }
            static const char letter[8] = { 0, 'p', 'n', 'b', 'r', 'q', 'k' };
            char ch = letter[piece_type(p)];
            buf[pos++] = (piece_color(p) == WHITE) ? (ch - 32) : ch;
        }
        if (empty) buf[pos++] = '0' + empty;
        buf[pos++] = (r > 0) ? '/' : ' ';
    }
    buf[pos++] = (side == WHITE) ? 'w' : 'b';
    buf[pos++] = ' ';
    if (castling == 0) { buf[pos++] = '-'; }
    else {
        if (castling & CASTLE_WK) buf[pos++] = 'K';
        if (castling & CASTLE_WQ) buf[pos++] = 'Q';
        if (castling & CASTLE_BK) buf[pos++] = 'k';
        if (castling & CASTLE_BQ) buf[pos++] = 'q';
    }
    buf[pos++] = ' ';
    if (ep_sq < 0) { buf[pos++] = '-'; }
    else {
        buf[pos++] = 'a' + sq_file(ep_sq);
        buf[pos++] = '1' + sq_rank(ep_sq);
    }
    std::snprintf(buf + pos, sizeof(buf) - pos, " %d %d", halfmove, fullmove);
    return std::string(buf);
}

// --- King / attack detection ---------------------------------------------
int Board::find_king(PieceColor c) const {
    int target = make_piece(c, KING);
    for (int i = 0; i < 64; ++i) if (squares[i] == target) return i;
    return -1;
}

bool Board::attacks_square(int sq, PieceColor by) const {
    int f0 = sq_file(sq), r0 = sq_rank(sq);
    // Pawn attacks
    int pdir = (by == WHITE) ? -1 : 1;
    for (int df : { -1, 1 }) {
        int f = f0 + df, r = r0 + pdir;
        if (!on_board(f, r)) continue;
        int p = squares[sq_make(f, r)];
        if (p != 0 && piece_color(p) == by && piece_type(p) == PAWN) return true;
    }
    // Knight attacks
    for (int k = 0; k < 8; ++k) {
        int f = f0 + KNIGHT_DX[k], r = r0 + KNIGHT_DY[k];
        if (!on_board(f, r)) continue;
        int p = squares[sq_make(f, r)];
        if (p != 0 && piece_color(p) == by && piece_type(p) == KNIGHT) return true;
    }
    // King attacks (adjacent 8 squares).
    for (int k = 0; k < 8; ++k) {
        int f = f0 + KING_DX[k], r = r0 + KING_DY[k];
        if (!on_board(f, r)) continue;
        int p = squares[sq_make(f, r)];
        if (p != 0 && piece_color(p) == by && piece_type(p) == KING) return true;
    }
    // Sliding attacks (bishop / rook / queen).
    for (int d = 0; d < 8; ++d) {
        int f = f0 + SLIDER_DX[d], r = r0 + SLIDER_DY[d];
        while (on_board(f, r)) {
            int p = squares[sq_make(f, r)];
            if (p != 0) {
                if (piece_color(p) == by) {
                    PieceType t = piece_type(p);
                    if (t == QUEEN) return true;
                    if (d < 4) {     // diagonals
                        if (t == BISHOP) return true;
                    } else {          // orthogonals
                        if (t == ROOK) return true;
                    }
                }
                break;
            }
            f += SLIDER_DX[d]; r += SLIDER_DY[d];
        }
    }
    return false;
}

bool Board::in_check(PieceColor c) const {
    int ks = find_king(c);
    if (ks < 0) return false;
    return attacks_square(ks, (PieceColor)(1 - c));
}

// --- Pseudo-legal move generation ---------------------------------------
void Board::gen_pseudo_moves(std::vector<Move>& out) const {
    out.clear();
    int promo_rank = (side == WHITE) ? 7 : 0;
    int start_rank = (side == WHITE) ? 1 : 6;
    int fwd        = (side == WHITE) ? 1 : -1;

    for (int sq = 0; sq < 64; ++sq) {
        int p = squares[sq];
        if (p == 0 || piece_color(p) != side) continue;
        PieceType t = piece_type(p);
        int f = sq_file(sq), r = sq_rank(sq);

        // Pawns
        if (t == PAWN) {
            int r1 = r + fwd;
            if (on_board(f, r1) && squares[sq_make(f, r1)] == 0) {
                if (r1 == promo_rank) {
                    for (int pt : { KNIGHT, BISHOP, ROOK, QUEEN }) {
                        Move m; m.from = sq; m.to = sq_make(f, r1);
                        m.piece = p; m.promotion = make_piece(side, (PieceType)pt);
                        out.push_back(m);
                    }
                } else {
                    // 1-step pawn move from any rank — never sets en-passant.
                    // is_double is only true for the 2-step push from the
                    // starting rank (which is the only pawn move that
                    // leaves a square the opposing pawn can capture en-passant).
                    Move m; m.from = sq; m.to = sq_make(f, r1);
                    m.piece = p; m.is_double = false;
                    out.push_back(m);
                    if (r == start_rank) {
                        int r2 = r + 2 * fwd;
                        if (squares[sq_make(f, r2)] == 0) {
                            Move m2 = m; m2.to = sq_make(f, r2); m2.is_double = true;
                            out.push_back(m2);
                        }
                    }
                }
            }
            // Captures
            for (int df : { -1, 1 }) {
                int cf = f + df, cr = r + fwd;
                if (!on_board(cf, cr)) continue;
                int cs = sq_make(cf, cr);
                int cp = squares[cs];
                if (cp != 0 && piece_color(cp) != side) {
                    if (cr == promo_rank) {
                        for (int pt : { KNIGHT, BISHOP, ROOK, QUEEN }) {
                            Move m; m.from = sq; m.to = cs;
                            m.piece = p; m.captured = cp;
                            m.promotion = make_piece(side, (PieceType)pt);
                            out.push_back(m);
                        }
                    } else {
                        Move m; m.from = sq; m.to = cs; m.piece = p; m.captured = cp;
                        out.push_back(m);
                    }
                } else if (cs == ep_sq && cp == 0) {
                    int victim_sq = sq_make(cf, r);
                    int victim = squares[victim_sq];
                    if (victim != 0 && piece_type(victim) == PAWN && piece_color(victim) != side) {
                        Move m; m.from = sq; m.to = cs; m.piece = p;
                        m.captured = victim; m.is_ep = true;
                        out.push_back(m);
                    }
                }
            }
            continue;
        }

        // Knight
        if (t == KNIGHT) {
            for (int k = 0; k < 8; ++k) {
                int nf = f + KNIGHT_DX[k], nr = r + KNIGHT_DY[k];
                if (!on_board(nf, nr)) continue;
                int ns = sq_make(nf, nr);
                int np = squares[ns];
                if (np == 0 || piece_color(np) != side) {
                    Move m; m.from = sq; m.to = ns; m.piece = p; m.captured = np;
                    out.push_back(m);
                }
            }
            continue;
        }

        // King (including castling)
        if (t == KING) {
            for (int d = 0; d < 8; ++d) {
                int nf = f + KING_DX[d], nr = r + KING_DY[d];
                if (!on_board(nf, nr)) continue;
                int ns = sq_make(nf, nr);
                int np = squares[ns];
                if (np == 0 || piece_color(np) != side) {
                    Move m; m.from = sq; m.to = ns; m.piece = p; m.captured = np;
                    out.push_back(m);
                }
            }
            // Castling
            if (side == WHITE && sq == 4) {
                if ((castling & CASTLE_WK) && squares[5] == 0 && squares[6] == 0 &&
                    !attacks_square(4, BLACK) && !attacks_square(5, BLACK) && !attacks_square(6, BLACK)) {
                    Move m; m.from = 4; m.to = 6; m.piece = p; m.is_castle = true; out.push_back(m);
                }
                if ((castling & CASTLE_WQ) && squares[1] == 0 && squares[2] == 0 && squares[3] == 0 &&
                    !attacks_square(4, BLACK) && !attacks_square(3, BLACK) && !attacks_square(2, BLACK)) {
                    Move m; m.from = 4; m.to = 2; m.piece = p; m.is_castle = true; out.push_back(m);
                }
            }
            if (side == BLACK && sq == 60) {
                if ((castling & CASTLE_BK) && squares[61] == 0 && squares[62] == 0 &&
                    !attacks_square(60, WHITE) && !attacks_square(61, WHITE) && !attacks_square(62, WHITE)) {
                    Move m; m.from = 60; m.to = 62; m.piece = p; m.is_castle = true; out.push_back(m);
                }
                if ((castling & CASTLE_BQ) && squares[57] == 0 && squares[58] == 0 && squares[59] == 0 &&
                    !attacks_square(60, WHITE) && !attacks_square(59, WHITE) && !attacks_square(58, WHITE)) {
                    Move m; m.from = 60; m.to = 58; m.piece = p; m.is_castle = true; out.push_back(m);
                }
            }
            continue;
        }

        // Sliding pieces
        int dir_count = (t == BISHOP) ? 4 : (t == ROOK) ? 4 : 8;  // queen = 8
        for (int d = 0; d < dir_count; ++d) {
            int df = (t == BISHOP) ? SLIDER_DX[d] : (t == ROOK ? SLIDER_DX[d + 4] : SLIDER_DX[d]);
            int dr = (t == BISHOP) ? SLIDER_DY[d] : (t == ROOK ? SLIDER_DY[d + 4] : SLIDER_DY[d]);
            int nf = f + df, nr = r + dr;
            while (on_board(nf, nr)) {
                int ns = sq_make(nf, nr);
                int np = squares[ns];
                if (np == 0) {
                    Move m; m.from = sq; m.to = ns; m.piece = p; out.push_back(m);
                } else {
                    if (piece_color(np) != side) {
                        Move m; m.from = sq; m.to = ns; m.piece = p; m.captured = np;
                        out.push_back(m);
                    }
                    break;
                }
                nf += df; nr += dr;
            }
        }
    }
}

// --- Legal-move filtering -------------------------------------------------
std::vector<Move> Board::legal_moves_from(int sq) const {
    std::vector<Move> pseudo, legal;
    gen_pseudo_moves(pseudo);
    PieceColor me = side;
    for (const auto& m : pseudo) {
        if (m.from != sq) continue;
        Board copy = *this;
        UndoInfo u = copy.make(m);
        bool ok = !copy.in_check(me);
        copy.unmake(m, u);
        if (ok) legal.push_back(m);
    }
    return legal;
}

std::vector<Move> Board::legal_moves() const {
    std::vector<Move> pseudo, legal;
    gen_pseudo_moves(pseudo);
    PieceColor me = side;
    for (const auto& m : pseudo) {
        Board copy = *this;
        UndoInfo u = copy.make(m);
        bool ok = !copy.in_check(me);
        copy.unmake(m, u);
        if (ok) legal.push_back(m);
    }
    return legal;
}

// --- Make / unmake -------------------------------------------------------
UndoInfo Board::make(const Move& m) {
    // Save the bits we need to restore.
    UndoInfo u;
    u.captured_sq    = -1;
    u.captured_piece = 0;
    u.castling       = castling;
    u.ep_sq          = ep_sq;
    u.halfmove       = halfmove;
    u.fullmove       = fullmove;
    u.side           = side;

    int p = squares[m.from];
    halfmove += 1;
    if (piece_type(p) == PAWN || m.captured != 0) halfmove = 0;

    // Castling: move the rook.
    if (m.is_castle) {
        if (m.to == 6)       { squares[5] = squares[7]; squares[7] = 0; }
        else if (m.to == 2)  { squares[3] = squares[0]; squares[0] = 0; }
        else if (m.to == 62) { squares[61] = squares[63]; squares[63] = 0; }
        else if (m.to == 58) { squares[59] = squares[56]; squares[56] = 0; }
    }
    // En-passant: remove the captured pawn (stored for undo).
    if (m.is_ep) {
        int cap_sq = sq_make(sq_file(m.to), sq_rank(m.from));
        u.captured_sq    = cap_sq;
        u.captured_piece = squares[cap_sq];
        squares[cap_sq]  = 0;
    }
    // Place the moving piece (with promotion if applicable).
    squares[m.from] = 0;
    squares[m.to]   = m.promotion ? m.promotion : p;

// Update castling rights: king move or rook move from the corner.
    if (piece_type(p) == KING) {
        if (side == WHITE) castling &= ~(CASTLE_WK | CASTLE_WQ);
        else               castling &= ~(CASTLE_BK | CASTLE_BQ);
    }
    if (m.from == 0 || m.to == 0)   castling &= ~CASTLE_WQ;
    if (m.from == 7 || m.to == 7)   castling &= ~CASTLE_WK;
    if (m.from == 56 || m.to == 56) castling &= ~CASTLE_BQ;
    if (m.from == 63 || m.to == 63) castling &= ~CASTLE_BK;

    // ВАЖЛИВО ДЛЯ POLYGLOT: записуємо ep_sq у FEN ТІЛЬКИ якщо ворожий пішак
    // стоїть на сусідній вертикалі і дійсно може взяти на проході.
    bool ep_possible = false;
    if (m.is_double) {
        int victim_f = sq_file(m.to);
        int victim_r = sq_rank(m.to);
        PieceColor enemy = (PieceColor)(1 - side);
        int enemy_pawn = make_piece(enemy, PAWN);
        if (victim_f > 0 && squares[sq_make(victim_f - 1, victim_r)] == enemy_pawn) ep_possible = true;
        if (victim_f < 7 && squares[sq_make(victim_f + 1, victim_r)] == enemy_pawn) ep_possible = true;
    }
    ep_sq = ep_possible ? sq_make(sq_file(m.to), (sq_rank(m.from) + sq_rank(m.to)) / 2) : -1;

    // Side to move / fullmove.
    if (side == BLACK) fullmove += 1;
    side = (PieceColor)(1 - side);
    return u;
}

void Board::unmake(const Move& m, const UndoInfo& u) {
    // Reverse side / fullmove.
    side     = u.side;
    fullmove = u.fullmove;
    halfmove = u.halfmove;
    ep_sq    = u.ep_sq;
    castling = u.castling;

    // Restore moving piece on `from`.
    int p = m.promotion ? make_piece(side, piece_type(m.promotion)) : squares[m.to];
    // squares[m.to] currently holds the moved (or promoted) piece; for a
    // promotion, that's already the promoted type. We want the un-promoted
    // piece back on `from`, so use m.piece for promotions.
    int back_on_from = m.promotion ? m.piece : squares[m.to];

    // Castling: put rook back. make() placed the rook on the square
    // the king crossed (5/3 for white, 61/59 for black) and emptied
    // the rook's start square. unmake() has to undo both moves.
    if (m.is_castle) {
        squares[m.to] = 0;
        if      (m.to == 6)  { squares[5] = 0; squares[7] = make_piece(WHITE, ROOK); }
        else if (m.to == 2)  { squares[3] = 0; squares[0] = make_piece(WHITE, ROOK); }
        else if (m.to == 62) { squares[61] = 0; squares[63] = make_piece(BLACK, ROOK); }
        else if (m.to == 58) { squares[59] = 0; squares[56] = make_piece(BLACK, ROOK); }
    } else if (m.is_ep) {
        // En-passant: to-square is empty, captured pawn goes back.
        squares[m.to] = 0;
        if (u.captured_sq >= 0) squares[u.captured_sq] = u.captured_piece;
    } else {
        squares[m.to] = m.captured;
    }
    squares[m.from] = back_on_from;
    (void)p;
}

// --- Game-state predicates -----------------------------------------------
bool Board::is_checkmate() {
    if (!in_check(side)) return false;
    return legal_moves().empty();
}

bool Board::is_stalemate() {
    if (in_check(side)) return false;
    return legal_moves().empty();
}

bool Board::is_draw() {
    if (is_stalemate()) return true;
    if (halfmove >= 100) return true;     // 50-move rule
    // Insufficient material: K vs K, K+B vs K, K+N vs K, K+B vs K+B (same color).
    int pieces[2][7] = {};
    for (int i = 0; i < 64; ++i) {
        int p = squares[i];
        if (p == 0) continue;
        pieces[piece_color(p)][piece_type(p)]++;
    }
    int total = 0;
    for (int c = 0; c < 2; ++c)
        for (int t = 1; t < 7; ++t)
            total += pieces[c][t];
    if (total == 2) return true;            // K vs K
    if (total == 3 && (pieces[0][BISHOP] + pieces[1][BISHOP] == 1)) return true;
    if (total == 3 && (pieces[0][KNIGHT] + pieces[1][KNIGHT] == 1)) return true;
    return false;
}

// =========================================================================
// Діагностика: вивести ASCII-дошку + FEN у stderr.
// Викликається з ui_renderer.cpp (після кожного тапу) та game.cpp (після
// кожного зробленого ходу). Коштує мікросекунди, тому цілком безпечно
// викликати на кожен дотик — це лише fprintf.
// =========================================================================
void Board::print_ascii_board() const {
    static const char sym[2][7] = {
        { '.', 'P', 'N', 'B', 'R', 'Q', 'K' },  // WHITE
        { '.', 'p', 'n', 'b', 'r', 'q', 'k' }   // BLACK
    };
    std::fprintf(stderr,
        "\n[CHESS-BOARD] ========================================\n");
    std::fprintf(stderr, "  +---+---+---+---+---+---+---+---+\n");
    for (int r = 7; r >= 0; --r) {
        std::fprintf(stderr, "%d |", r + 1);
        for (int f = 0; f < 8; ++f) {
            int p = squares[sq_make(f, r)];
            char ch = '.';
            if (p != 0) ch = sym[piece_color(p)][piece_type(p)];
            std::fprintf(stderr, " %c |", ch);
        }
        std::fprintf(stderr, "\n");
    }
    std::fprintf(stderr, "  +---+---+---+---+---+---+---+---+\n");
    std::fprintf(stderr, "    a   b   c   d   e   f   g   h\n");
    std::fprintf(stderr,
        "Side to move: %s | Fullmove: %d | Halfmove clock: %d\n",
        (side == WHITE) ? "White" : "Black", fullmove, halfmove);
    std::fprintf(stderr, "FEN: %s\n", to_fen().c_str());
    std::fprintf(stderr,
        "========================================\n\n");
    std::fflush(stderr);
}
