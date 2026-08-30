// chess/board.h — board model and move generator.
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
// The Board is engine-agnostic on purpose: the UI calls into it for
// piece positions, legal moves, and game-state checks, and never
// touches the engine's internal representation. The engine (Stockfish
// or GNU Chess) only consumes FENs and emits UCI moves.

#pragma once

#include <string>
#include <vector>
#include <cstdio>

// --- Piece / color encoding -----------------------------------------------
// We pack piece into a single int: high nibble = color, low nibble = type.
// piece == 0  → empty square.
// color: 0 = white, 1 = black.
// type:  1=pawn, 2=knight, 3=bishop, 4=rook, 5=queen, 6=king.
enum PieceColor : int { WHITE = 0, BLACK = 1 };
enum PieceType  : int { NO_PIECE = 0, PAWN = 1, KNIGHT = 2, BISHOP = 3,
                        ROOK = 4, QUEEN = 5, KING = 6 };

inline int  make_piece(PieceColor c, PieceType t) { return (c << 3) | t; }
inline PieceColor piece_color(int p) { return (PieceColor)(p >> 3); }
inline PieceType  piece_type (int p) { return (PieceType)(p & 7); }
inline int        is_white   (int p) { return p != 0 && piece_color(p) == WHITE; }
inline int        is_black   (int p) { return p != 0 && piece_color(p) == BLACK; }

// --- Square indexing -------------------------------------------------------
// 0 = a1, 1 = b1, ..., 7 = h1, 8 = a2, ..., 63 = h8.
inline int  sq_make(int file, int rank) { return rank * 8 + file; }
inline int  sq_file(int sq) { return sq & 7; }
inline int  sq_rank(int sq) { return sq >> 3; }
inline bool sq_on_board(int sq) { return sq >= 0 && sq < 64; }

// Convert square index (0..63) to algebraic notation ("e4", "a1", "h8").
inline std::string sq_name(int sq) {
    if (sq < 0 || sq >= 64) return "none";
    char buf[4];
    buf[0] = 'a' + sq_file(sq);
    buf[1] = '1' + sq_rank(sq);
    buf[2] = '\0';
    return std::string(buf);
}

// Human-readable piece name, e.g. "White PAWN", "Black KING", "Empty".
inline const char* piece_name(int p) {
    if (p == 0) return "Empty";
    PieceColor c = piece_color(p);
    PieceType  t = piece_type(p);
    const char* col = (c == WHITE) ? "White" : "Black";
    switch (t) {
        case PAWN:   return (c == WHITE) ? "White PAWN"   : "Black PAWN";
        case KNIGHT: return (c == WHITE) ? "White KNIGHT" : "Black KNIGHT";
        case BISHOP: return (c == WHITE) ? "White BISHOP" : "Black BISHOP";
        case ROOK:   return (c == WHITE) ? "White ROOK"   : "Black ROOK";
        case QUEEN:  return (c == WHITE) ? "White QUEEN"  : "Black QUEEN";
        case KING:   return (c == WHITE) ? "White KING"   : "Black KING";
        default:     return "Unknown";
    }
}

// --- Move -----------------------------------------------------------------
struct Move {
    int  from      = -1;
    int  to        = -1;
    int  piece     = 0;        // moving piece
    int  captured  = 0;        // captured piece (0 if none)
    int  promotion = 0;        // promoted-to piece (0 if not a promotion)
    bool is_castle = false;
    bool is_ep     = false;
    bool is_double = false;    // pawn double-step (used for en-passant update)

    bool operator==(const Move& o) const {
        return from == o.from && to == o.to && promotion == o.promotion;
    }
};

// --- Undo info (so make/unmake is fully reversible) ---------------------
struct UndoInfo {
    int         captured_sq;     // square we restored the captured piece to
    int         captured_piece;  // the captured piece value
    int         castling;
    int         ep_sq;
    int         halfmove;
    int         fullmove;
    PieceColor  side;
};

// --- Board ----------------------------------------------------------------
class Board {
public:
    Board();
    void reset();
    bool load_fen(const char* fen);
    std::string to_fen() const;

    PieceColor side_to_move() const { return side; }
    int piece_at(int sq) const { return squares[sq]; }
    int ep_square() const { return ep_sq; }
    int halfmove_clock() const { return halfmove; }
    int fullmove_number() const { return fullmove; }

    // Returns a list of *legal* moves from sq (filters out moves that
    // leave own king in check). The UI uses this for move highlighting.
    std::vector<Move> legal_moves_from(int sq) const;

    // All fully legal moves for the side to move.
    std::vector<Move> legal_moves() const;

    // Apply a move and return undo info. unmake() takes both the move
    // and the UndoInfo to fully restore the previous state.
    UndoInfo make(const Move& m);
    void     unmake(const Move& m, const UndoInfo& u);

    // Game-state queries (each is O(legal_moves) at worst).
    bool in_check(PieceColor c) const;
    bool is_checkmate();
    bool is_stalemate();
    bool is_draw();   // stalemate + 50-move + insufficient material

    // Diagnostics: dump the current position as ASCII art + FEN to stderr.
    // Cheap to call (only used for touch / move logging on the Kindle).
    void print_ascii_board() const;

private:
    int         squares[64]  = {};
    PieceColor  side         = WHITE;
    int         castling     = 0;     // bitmask: 1=K, 2=Q, 4=k, 8=q
    int         ep_sq        = -1;
    int         halfmove     = 0;
    int         fullmove     = 1;

    // Move generation helpers.
    void gen_pseudo_moves(std::vector<Move>& out) const;
    bool attacks_square(int sq, PieceColor by) const;   // does `by` attack sq?
    int  find_king(PieceColor c) const;
};
