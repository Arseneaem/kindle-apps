// chess/ui_renderer.cpp — GTK / Cairo UI renderer for Kindle E-ink.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui_renderer.h"
#include "app_state.h"
#include "epdc.h"
#include "game.h"
#include "engine.h"
#include "settings.h"

#include <pango/pangocairo.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cmath>
#include <vector>
#include <string>

static const int STATUS_FONT_PX    = 24;
static const int MENU_FONT_PX      = 20;

static const double LIGHT_SQ[3]    = { 1.00, 1.00, 1.00 }; 
static const double DARK_SQ [3]    = { 0.76, 0.76, 0.76 };
static const double TEXT_DARK [3]  = { 0.10, 0.10, 0.10 };
static const double TEXT_LIGHT[3]  = { 1.00, 1.00, 1.00 };

static const char* piece_glyph_solid(PieceType t) {
    switch (t) {
        case KING:   return "♚";
        case QUEEN:  return "♛";
        case ROOK:   return "♜";
        case BISHOP: return "♝";
        case KNIGHT: return "♞";
        case PAWN:   return "♟";
        default:     return "";
    }
}
static const char* piece_glyph_outline(PieceType t) {
    switch (t) {
        case KING:   return "♔";
        case QUEEN:  return "♕";
        case ROOK:   return "♖";
        case BISHOP: return "♗";
        case KNIGHT: return "♘";
        case PAWN:   return "♙";
        default:     return "";
    }
}

static inline int render_rank(int r) {
    return (g_app.human_side == BLACK) ? r : (7 - r);
}

static inline int render_file(int f) {
    return (g_app.human_side == BLACK) ? (7 - f) : f;
}

static inline int screen_to_rank(int sr) {
    return (g_app.human_side == BLACK) ? sr : (7 - sr);
}

static inline int screen_to_file(int sf) {
    return (g_app.human_side == BLACK) ? (7 - sf) : sf;
}

static void get_user_coords(int tx, int ty, int* ux, int* uy) {
    int fb_w = epdc_get_fb_width();
    int fb_h = epdc_get_fb_height();
    int win_w = (g_app.da && g_app.da->allocation.width > 200) ? g_app.da->allocation.width : fb_w;
    int win_h = (g_app.da && g_app.da->allocation.height > 200) ? g_app.da->allocation.height : fb_h;

    if (g_app.rotation == 90) {
        *ux = ty;
        *uy = win_w - tx;
    } else if (g_app.rotation == 270) {
        *ux = win_h - ty;
        *uy = tx;
    } else if (g_app.rotation == 180) {
        *ux = win_w - tx;
        *uy = win_h - ty;
    } else {
        *ux = tx;
        *uy = ty;
    }
}

static void draw_capture_target(cairo_t* cr, int sq) {
    int cs = g_app.cell_size;
    int f = sq_file(sq), r = sq_rank(sq);
    int rf = render_file(f), rr = render_rank(r);

    int x0 = g_app.board_x0 + rf * cs;
    int y0 = g_app.board_y0 + rr * cs;

    bool dark = ((f + r) & 1) == 0;
    if (dark) cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    else      cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);

    cairo_antialias_t old_aa = cairo_get_antialias(cr);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);

    int t = 3;
    int inset = 2;
    int arm = std::max(6, cs / 5);

    // ┌ Верхній лівий
    cairo_rectangle(cr, x0 + inset, y0 + inset, arm, t);
    cairo_rectangle(cr, x0 + inset, y0 + inset + t, t, arm - t);

    // ┐ Верхній правий
    cairo_rectangle(cr, x0 + cs - inset - arm, y0 + inset, arm, t);
    cairo_rectangle(cr, x0 + cs - inset - t, y0 + inset + t, t, arm - t);

    // └ Нижній лівий
    cairo_rectangle(cr, x0 + inset, y0 + cs - inset - t, arm, t);
    cairo_rectangle(cr, x0 + inset, y0 + cs - inset - arm, t, arm - t);

    // ┘ Нижній правий
    cairo_rectangle(cr, x0 + cs - inset - arm, y0 + cs - inset - t, arm, t);
    cairo_rectangle(cr, x0 + cs - inset - t, y0 + cs - inset - arm, t, arm - t);

    cairo_fill(cr);
    cairo_set_antialias(cr, old_aa);
}

static void draw_cairo_text(cairo_t* cr, const char* text, double x, double y,
                            int font_size, int is_bold, int align_center,
                            const double rgb[3]) {
    PangoLayout* layout = pango_cairo_create_layout(cr);
    pango_layout_set_text(layout, text, -1);
    char font_desc[64];
    std::snprintf(font_desc, sizeof(font_desc), "Sans %s %d",
                  is_bold ? "Bold" : "", font_size);
    PangoFontDescription* desc = pango_font_description_from_string(font_desc);
    pango_layout_set_font_description(layout, desc);
    pango_font_description_free(desc);
    int p_w, p_h;
    pango_layout_get_pixel_size(layout, &p_w, &p_h);
    double dx = x;
    double dy = y - (p_h / 2.0);
    if (align_center) dx = x - (p_w / 2.0);
    cairo_set_source_rgb(cr, rgb[0], rgb[1], rgb[2]);
    cairo_move_to(cr, dx, dy);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static void cairo_rounded_rect(cairo_t* cr, double x, double y, double w, double h, double r) {
    if (r <= 0.0) {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r,     r, -M_PI / 2.0, 0.0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0.0,           M_PI / 2.0);
    cairo_arc(cr, x + r,     y + h - r, r, M_PI / 2.0, M_PI);
    cairo_arc(cr, x + r,     y + r,     r, M_PI,       3.0 * M_PI / 2.0);
    cairo_close_path(cr);
}

static void draw_cairo_button(cairo_t* cr, double x, double y, double w,
                              double h, const char* text, int is_active,
                              int font_px = MENU_FONT_PX, double radius = 8.0) {
    // Білий фон (або ледь сірий при натисканні)
    cairo_set_source_rgb(cr, is_active ? 0.94 : 1.0, is_active ? 0.94 : 1.0, is_active ? 0.94 : 1.0);
    cairo_rounded_rect(cr, x, y, w, h, radius);
    cairo_fill_preserve(cr);

    // Рамка 2.0px темно-сірого кольору як на Toolbar
    cairo_set_source_rgb(cr, 0.30, 0.30, 0.30);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    draw_cairo_text(cr, text, x + w / 2.0, y + h / 2.0,
                    font_px, 1, 1, TEXT_DARK);
}

static void draw_moves_box(cairo_t* cr, int win_w, int box_y, int box_h) {
    if (box_h <= 0) return;

    int margin_x = 14;
    int box_w    = win_w - 2 * margin_x;
    double corner_radius = 10.0;

    // 1. Білий фон + рамка у стилі кнопок
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_rounded_rect(cr, margin_x, box_y, box_w, box_h, corner_radius);
    cairo_fill_preserve(cr);

    cairo_set_source_rgb(cr, 0.30, 0.30, 0.30);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    // 2. Багаторядковий текст із автоперенесенням слів
    std::string moves_str = game_get_moves_log();

    PangoLayout* lay = pango_cairo_create_layout(cr);
    pango_layout_set_text(lay, moves_str.c_str(), -1);

    int pad_x = 16;
    int pad_y = 10;
    int text_w = (box_w - 2 * pad_x);

    pango_layout_set_width(lay, text_w * PANGO_SCALE);
    pango_layout_set_wrap(lay, PANGO_WRAP_WORD);
    pango_layout_set_alignment(lay, PANGO_ALIGN_LEFT);

    PangoFontDescription* desc = pango_font_description_from_string("Sans Bold 20");
    pango_layout_set_font_description(lay, desc);
    pango_font_description_free(desc);

    int pw, ph;
    pango_layout_get_pixel_size(lay, &pw, &ph);

    // Вертикальне вирівнювання по центру, якщо рядків небагато
    double ty = box_y + pad_y;
    if (ph < box_h - 2 * pad_y) {
        ty = box_y + (box_h - ph) / 2.0;
    }

    cairo_set_source_rgb(cr, TEXT_DARK[0], TEXT_DARK[1], TEXT_DARK[2]);
    cairo_move_to(cr, margin_x + pad_x, ty);
    pango_cairo_show_layout(cr, lay);

    g_object_unref(lay);
}

static void draw_square_frame(cairo_t* cr, int sq, int line_width) {
    int cs = g_app.cell_size;
    int f = sq_file(sq), r = sq_rank(sq);
    int rf = render_file(f), rr = render_rank(r);

    int x = g_app.board_x0 + rf * cs;
    int y = g_app.board_y0 + rr * cs;

    cairo_antialias_t old_aa = cairo_get_antialias(cr);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);

    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_set_line_width(cr, (double)line_width);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_dash(cr, nullptr, 0, 0);

    double offset = line_width / 2.0;
    cairo_rectangle(cr, x + offset, y + offset, cs - line_width, cs - line_width);
    cairo_stroke(cr);

    cairo_set_antialias(cr, old_aa);
}

static void draw_board_coordinates(cairo_t* cr) {
    int cs = g_app.cell_size;
    int bx = g_app.board_x0;
    int by = g_app.board_y0;
    int board_px = cs * 8;

    int font_sz = 18;

    for (int r = 0; r < 8; ++r) {
        int rr = render_rank(r);
        char rank_str[2] = { (char)('1' + r), '\0' };
        double cy = by + rr * cs + cs / 2.0;
        draw_cairo_text(cr, rank_str, bx - 14, cy, font_sz, 1, 1, TEXT_DARK);
    }

    for (int f = 0; f < 8; ++f) {
        int rf = render_file(f);
        char file_str[2] = { (char)('a' + f), '\0' };
        double cx = bx + rf * cs + cs / 2.0;
        draw_cairo_text(cr, file_str, cx, by + board_px + 14, font_sz, 1, 1, TEXT_DARK);
    }
}

static void draw_board(cairo_t* cr) {
    int cs = g_app.cell_size;
    if (cs <= 0) return;

    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);

    cairo_set_source_rgb(cr, 0.20, 0.20, 0.20);
    cairo_set_line_width(cr, 2.0);
    cairo_rectangle(cr, g_app.board_x0 - 1, g_app.board_y0 - 1, cs * 8 + 2, cs * 8 + 2);
    cairo_stroke(cr);

    for (int r = 0; r < 8; ++r) {
        int rr = render_rank(r);
        for (int f = 0; f < 8; ++f) {
            int rf = render_file(f);
            bool dark = ((f + r) & 1) == 0;
            const double* c = dark ? DARK_SQ : LIGHT_SQ;
            cairo_set_source_rgb(cr, c[0], c[1], c[2]);
            cairo_rectangle(cr, g_app.board_x0 + rf * cs,
                                g_app.board_y0 + rr * cs, cs, cs);
            cairo_fill(cr);
        }
    }

    cairo_set_antialias(cr, CAIRO_ANTIALIAS_GRAY);

    draw_board_coordinates(cr);

    /*
    if (g_app.last_from >= 0 && g_app.last_from < 64) {
        draw_square_frame(cr, g_app.last_from, 2);
    }
    if (g_app.last_to >= 0 && g_app.last_to < 64) {
        draw_square_frame(cr, g_app.last_to, 3);
    }
    */

    if (g_app.hint_from >= 0 && g_app.hint_to >= 0) {
        draw_square_frame(cr, g_app.hint_from, 3);
        draw_square_frame(cr, g_app.hint_to, 3);
    }

// Рамка малюється ТІЛЬКИ коли гравець вибрав фігуру
    if (g_app.selected_sq >= 0 && g_app.selected_sq < 64) {
        // Контрастна 3px чорна рамка навколо вибраної фігури
        draw_square_frame(cr, g_app.selected_sq, 3);

        std::vector<Move> legal = g_app.board.legal_moves_from(g_app.selected_sq);

        for (const Move& m : legal) {
            int captured = g_app.board.piece_at(m.to);

            if (captured != 0) {
                // Взяття: чітка чорна рамка навколо фігури, яку можна забрати
                draw_capture_target(cr, m.to);
            } else {
                // Звичайний хід: чітка контрастна чорна крапка в центрі порожньої клітинки
                int tf = sq_file(m.to), tr = sq_rank(m.to);
                int rtf = render_file(tf), rtr = render_rank(tr);
                int cx = g_app.board_x0 + rtf * cs + cs / 2;
                int cy = g_app.board_y0 + rtr * cs + cs / 2;

                cairo_antialias_t old_aa = cairo_get_antialias(cr);
                cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);

                cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);

                int dot_r = std::max(4, cs / 8);
                cairo_arc(cr, (double)cx, (double)cy, (double)dot_r, 0, 2 * M_PI);
                cairo_fill(cr);

                cairo_set_antialias(cr, old_aa);
            }
        }
    }

    for (int sq = 0; sq < 64; ++sq) {
        int p = g_app.board.piece_at(sq);
        if (p == 0) continue;
        PieceType t = piece_type(p);
        const char* glyph = is_white(p) ? piece_glyph_outline(t)
                                         : piece_glyph_solid(t);
        if (!glyph || !*glyph) continue;

        int f = sq_file(sq), r = sq_rank(sq);
        int rf = render_file(f), rr = render_rank(r);
        double cx = g_app.board_x0 + rf * cs + cs / 2.0;
        double cy = g_app.board_y0 + rr * cs + cs / 2.0;

        PangoLayout* lay = pango_cairo_create_layout(cr);
        pango_layout_set_text(lay, glyph, -1);
        char fd[64];
        int font_px = (int)(cs * 0.72);
        std::snprintf(fd, sizeof(fd), "Sans Bold %d", font_px);
        PangoFontDescription* desc = pango_font_description_from_string(fd);
        pango_layout_set_font_description(lay, desc);
        pango_font_description_free(desc);

        int pw, ph;
        pango_layout_get_pixel_size(lay, &pw, &ph);
        double px = cx - pw / 2.0;
        double py = cy - ph / 2.0;

        if (is_white(p)) {
            cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
            for (int dx = -2; dx <= 2; ++dx) {
                for (int dy = -2; dy <= 2; ++dy) {
                    if (dx == 0 && dy == 0) continue;
                    cairo_move_to(cr, px + dx, py + dy);
                    pango_cairo_show_layout(cr, lay);
                }
            }
            cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
            cairo_move_to(cr, px, py);
            pango_cairo_show_layout(cr, lay);
        } else {
            cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
            for (int dx = -2; dx <= 2; ++dx) {
                for (int dy = -2; dy <= 2; ++dy) {
                    if (dx == 0 && dy == 0) continue;
                    cairo_move_to(cr, px + dx, py + dy);
                    pango_cairo_show_layout(cr, lay);
                }
            }
            cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
            cairo_move_to(cr, px, py);
            pango_cairo_show_layout(cr, lay);
        }
        g_object_unref(lay);
    }
}

struct MaterialInfo {
    int white_score;
    int black_score;
    int white_captured_counts[7];
    int black_captured_counts[7];
};

static MaterialInfo calculate_material() {
    MaterialInfo info = { 0, 0, {}, {} };
    int initial[2][7] = {
        { 0, 8, 2, 2, 2, 1, 1 }, // White: P, N, B, R, Q, K
        { 0, 8, 2, 2, 2, 1, 1 }  // Black
    };
    int current[2][7] = {};
    const int val[7] = { 0, 1, 3, 3, 5, 9, 0 };

    for (int sq = 0; sq < 64; ++sq) {
        int p = g_app.board.piece_at(sq);
        if (p == 0) continue;
        PieceColor c = piece_color(p);
        PieceType  t = piece_type(p);
        if ((int)t < 7) {
            current[c][t]++;
            if (c == WHITE) info.white_score += val[t];
            else            info.black_score += val[t];
        }
    }

    for (int t = PAWN; t <= QUEEN; ++t) {
        info.white_captured_counts[t] = std::max(0, initial[WHITE][t] - current[WHITE][t]);
        info.black_captured_counts[t] = std::max(0, initial[BLACK][t] - current[BLACK][t]);
    }

    return info;
}

static std::string format_captured_compact(PieceColor captured_color, const int counts[7]) {
    std::string s = "";
    PieceType order[] = { QUEEN, ROOK, BISHOP, KNIGHT, PAWN };
    
    for (PieceType t : order) {
        int n = counts[t];
        if (n <= 0) continue;
        const char* g = (captured_color == WHITE) ? piece_glyph_outline(t) : piece_glyph_solid(t);
        
        for (int i = 0; i < n; ++i) {
            s += g;
        }
        s += " ";
    }
    return s;
}

static void draw_player_card(cairo_t* cr, PieceColor side, int y0, int h, int user_w, const MaterialInfo& mat) {
    int margin_x = 16;
    double center_y = y0 + h / 2.0;

    cairo_set_source_rgb(cr, 0.98, 0.98, 0.98);
    cairo_rounded_rect(cr, margin_x, y0, user_w - 2 * margin_x, h, 6.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.80, 0.80, 0.80);
    cairo_set_line_width(cr, 1.0);
    cairo_stroke(cr);

    char name_buf[96];
    bool is_bot = (g_app.mode == MODE_EVE) ||
                  (g_app.mode == MODE_PVE && side != g_app.human_side);

    if (is_bot) {
        std::snprintf(name_buf, sizeof(name_buf), "%s GNU Chess (%d)",
                      (side == WHITE) ? "♔" : "♚", g_app.skill_level);
    } else {
        std::snprintf(name_buf, sizeof(name_buf), "%s Human (%s)",
                      (side == WHITE) ? "♔" : "♚",
                      (side == WHITE) ? "White" : "Black");
    }
    draw_cairo_text(cr, name_buf, margin_x + 12, center_y, 22, 1, 0, TEXT_DARK);

    int adv = (side == WHITE) ? (mat.white_score - mat.black_score)
                              : (mat.black_score - mat.white_score);

    double right_pos = user_w - margin_x - 12;

    if (adv > 0) {
        char adv_str[16];
        std::snprintf(adv_str, sizeof(adv_str), "+%d", adv);
        cairo_set_source_rgb(cr, 0.20, 0.20, 0.20);
        cairo_rounded_rect(cr, right_pos - 40, center_y - 14, 40, 28, 4.0);
        cairo_fill(cr);
        draw_cairo_text(cr, adv_str, right_pos - 20, center_y, 18, 1, 1, TEXT_LIGHT);
        right_pos -= 50;
    }

    PieceColor victim_color = (PieceColor)(1 - side);
    const int* counts = (victim_color == WHITE) ? mat.white_captured_counts : mat.black_captured_counts;
    std::string captured_str = format_captured_compact(victim_color, counts);

    if (!captured_str.empty()) {
        PangoLayout* lay = pango_cairo_create_layout(cr);
        pango_layout_set_text(lay, captured_str.c_str(), -1);
        
        PangoFontDescription* desc = pango_font_description_from_string("Sans Bold 20");
        pango_layout_set_font_description(lay, desc);
        pango_font_description_free(desc);
        int pw, ph;
        pango_layout_get_pixel_size(lay, &pw, &ph);

        cairo_set_source_rgb(cr, TEXT_DARK[0], TEXT_DARK[1], TEXT_DARK[2]);
        cairo_move_to(cr, right_pos - pw, center_y - ph / 2.0);
        pango_cairo_show_layout(cr, lay);
        g_object_unref(lay);
    }
}

static void draw_status_bar(cairo_t* cr, int win_w, int bar_y, int bar_h) {
    if (bar_h <= 0) return;

    int margin_x = 16;
    double center_y = bar_y + bar_h / 2.0;

    cairo_set_source_rgb(cr, 0.94, 0.94, 0.94);
    cairo_rounded_rect(cr, margin_x, bar_y, win_w - 2 * margin_x, bar_h, 8.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.65, 0.65, 0.65);
    cairo_set_line_width(cr, 1.5);
    cairo_stroke(cr);

    char txt[160];
    int fullmove = g_app.board.fullmove_number();

    if (g_app.result == GAME_WHITE_WINS) {
        std::snprintf(txt, sizeof(txt), "Checkmate — White wins!");
    } else if (g_app.result == GAME_BLACK_WINS) {
        std::snprintf(txt, sizeof(txt), "Checkmate — Black wins!");
    } else if (g_app.result == GAME_DRAW) {
        std::snprintf(txt, sizeof(txt), "Draw (50 moves / insufficient pieces).");
    } else if (g_app.result == GAME_STALEMATE) {
        std::snprintf(txt, sizeof(txt), "Stalemate. The game ended in a draw.");
    } else if (g_app.engine_thinking) {
        std::snprintf(txt, sizeof(txt), "GNU Chess thinking... (%d ms)", g_app.think_ms);
    } else {
        const char* side_str = (g_app.board.side_to_move() == WHITE) ? "White" : "Black";
        std::snprintf(txt, sizeof(txt), "%s to move  (Move %d)", side_str, fullmove);
    }

    draw_cairo_text(cr, txt, win_w / 2.0, center_y, STATUS_FONT_PX, 1, 1, TEXT_DARK);
}

static void draw_settings_menu(cairo_t* cr, int user_w, int user_h) {
    double box_w = (g_app.rotation == 90 || g_app.rotation == 270) ? 660.0 : 580.0;
    double box_h = 420.0;
    double box_x = (user_w - box_w) / 2.0;
    double box_y = (user_h - box_h) / 2.0;
    double btn_w = box_w - 48.0;
    double pad_x = box_x + 24.0;

    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_rounded_rect(cr, box_x, box_y, box_w, box_h, 12.0);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.30, 0.30, 0.30);
    cairo_set_line_width(cr, 2.5);
    cairo_stroke(cr);

    draw_cairo_text(cr, "Settings", pad_x + 6, box_y + 30, 22, 1, 0, TEXT_DARK);
    
    draw_cairo_button(cr, box_x + box_w - 60, box_y + 12, 44, 36, "✕", 0, 18, 8.0);

    cairo_set_source_rgb(cr, 0.80, 0.80, 0.80);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, box_x + 16, box_y + 54);
    cairo_line_to(cr, box_x + box_w - 16, box_y + 54);
    cairo_stroke(cr);

    char label[96];

    const char* mode_str = (g_app.mode == MODE_PVE) ? "Human vs GNU Chess"
                          : (g_app.mode == MODE_EVE) ? "GNU Chess vs GNU Chess"
                          :                              "Hot-seat (PvP)";
    std::snprintf(label, sizeof(label), "Mode:  %s", mode_str);
    draw_cairo_button(cr, pad_x, box_y + 68, btn_w, 48, label, 0, 20);

    const char* side_str = (g_app.human_side == WHITE) ? "White" : "Black";
    std::snprintf(label, sizeof(label), "You play:  %s", side_str);
    draw_cairo_button(cr, pad_x, box_y + 126, btn_w, 48, label, 0, 20);

    std::snprintf(label, sizeof(label), "Skill level:  %d / 20", g_app.skill_level);
    draw_cairo_button(cr, pad_x, box_y + 184, btn_w, 48, label, 0, 20);

    std::snprintf(label, sizeof(label), "Think time:  %d ms", g_app.think_ms);
    draw_cairo_button(cr, pad_x, box_y + 242, btn_w, 48, label, 0, 20);

    double act_w = (btn_w - 12.0) / 2.0;
    draw_cairo_button(cr, pad_x, box_y + 308, act_w, 52, "New game", 0, 21);
    draw_cairo_button(cr, pad_x + act_w + 12.0, box_y + 308, act_w, 52, "Exit", 0, 21);
}


static void draw_toolbar(cairo_t* cr, int user_w) {
    int margin_x = 14, spacing = 8;
    int total_w  = user_w - 2 * margin_x;
    int btn_w    = (total_w - 5 * spacing) / 6;
    int btn_h    = g_app.toolbar_h;
    int btn_y    = g_app.toolbar_y0;
    double corner_radius = 10.0;

    static const char* labels[6] = {
        "Undo", "Hint", "Play", "Flip", "New", "Menu"
    };

    cairo_set_source_rgb(cr, 0.75, 0.75, 0.75);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, margin_x, btn_y - 12);
    cairo_line_to(cr, user_w - margin_x, btn_y - 12);
    cairo_stroke(cr);

    for (int i = 0; i < 6; ++i) {
        int btn_x = margin_x + i * (btn_w + spacing);

        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_rounded_rect(cr, btn_x, btn_y, btn_w, btn_h, corner_radius);
        cairo_fill_preserve(cr);

        cairo_set_source_rgb(cr, 0.30, 0.30, 0.30);
        cairo_set_line_width(cr, 2.0);
        cairo_stroke(cr);

        draw_cairo_text(cr, labels[i],
                        btn_x + btn_w / 2.0,
                        btn_y + btn_h / 2.0,
                        22, 1, 1, TEXT_DARK);
    }
}

static int g_top_bar_y    = 0;
static int g_top_bar_h    = 50;
static int g_bottom_bar_y = 0;
static int g_bottom_bar_h = 50;
static int g_moves_box_y  = 0;
static int g_moves_box_h  = 0;
static int g_status_bar_h = 50;

static void compute_layout(int win_w, int win_h) {
    int user_w = (g_app.rotation == 90 || g_app.rotation == 270) ? win_h : win_w;
    int user_h = (g_app.rotation == 90 || g_app.rotation == 270) ? win_w : win_h;

    g_top_bar_h     = 50;
    g_bottom_bar_h  = 50;
    g_status_bar_h  = 50;
    g_app.toolbar_h = 76;
    const int spacing = 10;

    g_app.toolbar_y0 = user_h - g_app.toolbar_h - 14;
    g_app.status_y0  = g_app.toolbar_y0 - g_status_bar_h - spacing;

    g_top_bar_y = spacing + 4;

    int min_box_h = 60;
    int avail_h = (g_app.status_y0 - spacing) - (g_top_bar_y + g_top_bar_h + spacing)
                  - g_bottom_bar_h - spacing - min_box_h - spacing - 24;
    int avail_w = user_w - 56;

    int cs = std::max(10, std::min(avail_w / 8, avail_h / 8));
    g_app.cell_size = cs;

    int board_px = cs * 8;
    g_app.board_x0 = (user_w - board_px) / 2 + 12;
    g_app.board_y0 = g_top_bar_y + g_top_bar_h + spacing;

    g_bottom_bar_y = g_app.board_y0 + board_px + 28;

    g_moves_box_y = g_bottom_bar_y + g_bottom_bar_h + spacing;
    g_moves_box_h = (g_app.status_y0 - spacing) - g_moves_box_y;
    if (g_moves_box_h < 30) g_moves_box_h = 30;
}

gboolean on_expose(GtkWidget* w, GdkEventExpose* e, gpointer data) {
    (void)data;
    int fb_w = epdc_get_fb_width();
    int fb_h = epdc_get_fb_height();
    int win_w = (w->allocation.width > 200) ? w->allocation.width : fb_w;
    int win_h = (w->allocation.height > 200) ? w->allocation.height : fb_h;

    compute_layout(win_w, win_h);

    cairo_t* cr = gdk_cairo_create(w->window);

    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);

    if (g_app.settings_open) {
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.40);
        cairo_paint(cr);
    }

    cairo_save(cr);
    int user_w = win_w, user_h = win_h;
    if (g_app.rotation == 90) {
        cairo_translate(cr, win_w, 0);
        cairo_rotate(cr, M_PI / 2.0);
        user_w = win_h; user_h = win_w;
    } else if (g_app.rotation == 270) {
        cairo_translate(cr, 0, win_h);
        cairo_rotate(cr, -M_PI / 2.0);
        user_w = win_h; user_h = win_w;
    } else if (g_app.rotation == 180) {
        cairo_translate(cr, win_w, win_h);
        cairo_rotate(cr, M_PI);
    }

    MaterialInfo mat = calculate_material();
    PieceColor opponent_side = (PieceColor)(1 - g_app.human_side);

    draw_player_card(cr, opponent_side, g_top_bar_y, g_top_bar_h, user_w, mat);

    draw_moves_box(cr, user_w, g_moves_box_y, g_moves_box_h);

    draw_board(cr);

    draw_player_card(cr, g_app.human_side, g_bottom_bar_y, g_bottom_bar_h, user_w, mat);

    draw_status_bar(cr, user_w, g_app.status_y0, g_status_bar_h);
    
    if (!g_app.settings_open) {
        draw_toolbar(cr, user_w);
    }

    if (g_app.settings_open) {
        draw_settings_menu(cr, user_w, user_h);
    }

    cairo_restore(cr);
    cairo_destroy(cr);

    epdc_hardware_refresh(e->area.x, e->area.y, e->area.width, e->area.height, 0);

    return FALSE;
}

gboolean on_configure(GtkWidget* w, GdkEventConfigure* e, gpointer data) {
    (void)data; (void)w;
    int fb_w = epdc_get_fb_width();
    int fb_h = epdc_get_fb_height();
    int win_w = (e->width  > 200) ? e->width  : fb_w;
    int win_h = (e->height > 200) ? e->height : fb_h;
    compute_layout(win_w, win_h);
    return FALSE;
}

static int hit_test_settings(int ux, int uy) {
    int fb_w = epdc_get_fb_width();
    int fb_h = epdc_get_fb_height();
    int win_w = (g_app.da && g_app.da->allocation.width > 200) ? g_app.da->allocation.width : fb_w;
    int win_h = (g_app.da && g_app.da->allocation.height > 200) ? g_app.da->allocation.height : fb_h;
    int user_w = (g_app.rotation == 90 || g_app.rotation == 270) ? win_h : win_w;
    int user_h = (g_app.rotation == 90 || g_app.rotation == 270) ? win_w : win_h;

    double box_w = (g_app.rotation == 90 || g_app.rotation == 270) ? 660.0 : 580.0;
    double box_h = 420.0;
    double box_x = (user_w - box_w) / 2.0;
    double box_y = (user_h - box_h) / 2.0;
    double btn_w = box_w - 48.0;
    double pad_x = box_x + 24.0;

    auto inside = [&](double bx, double by, double bw, double bh) {
        return ux >= bx && ux <= bx + bw && uy >= by && uy <= by + bh;
    };

    if (inside(box_x + box_w - 60, box_y + 12, 44, 36)) return 1;
    if (ux < box_x || ux > box_x + box_w || uy < box_y || uy > box_y + box_h) return 1;

    if (inside(pad_x, box_y + 68, btn_w, 48)) return 2;  // Mode
    if (inside(pad_x, box_y + 126, btn_w, 48)) return 3; // Side
    if (inside(pad_x, box_y + 184, btn_w, 48)) return 4; // Skill
    if (inside(pad_x, box_y + 242, btn_w, 48)) return 5; // Think time

    double act_w = (btn_w - 12.0) / 2.0;
    if (inside(pad_x, box_y + 308, act_w, 52)) return 6;                 // New game
    if (inside(pad_x + act_w + 12.0, box_y + 308, act_w, 52)) return 7; // Exit

    return 0;
}

gboolean on_button_press(GtkWidget* widget, GdkEventButton* event, gpointer data) {
    (void)widget; (void)data;
    if (event->button != 1) return TRUE;

    int ux, uy;
    get_user_coords((int)event->x, (int)event->y, &ux, &uy);

    if (g_app.settings_open) {
        int hit = hit_test_settings(ux, uy);
        switch (hit) {
            case 1:
            case 0:
                g_app.settings_open = 0;
                if (g_app.da) gtk_widget_queue_draw(g_app.da);
                hardware_refresh_full();
                return TRUE;
            case 2:
                game_stop_engine();
                g_app.mode = (GameMode)((g_app.mode + 1) % 3);
                save_settings();
                if (g_app.da) gtk_widget_queue_draw(g_app.da);
                return TRUE;
            case 3:
                game_stop_engine();
                g_app.human_side = (PieceColor)(1 - g_app.human_side);
                save_settings();
                if (g_app.da) gtk_widget_queue_draw(g_app.da);
                return TRUE;
            case 4: {
                g_app.skill_level = (g_app.skill_level + 5);
                if (g_app.skill_level > 20) g_app.skill_level = 0;
                if (g_app.engine) g_app.engine->set_skill(g_app.skill_level);
                save_settings();
                if (g_app.da) gtk_widget_queue_draw(g_app.da);
                return TRUE;
            }
            case 5: {
                int cycle[] = { 500, 1000, 2000, 5000 };
                int n = sizeof(cycle) / sizeof(cycle[0]);
                int cur = 0;
                for (int i = 0; i < n; ++i) if (cycle[i] == g_app.think_ms) cur = i;
                g_app.think_ms = cycle[(cur + 1) % n];
                save_settings();
                if (g_app.da) gtk_widget_queue_draw(g_app.da);
                return TRUE;
            }
            case 6: {
                game_new();
                g_app.selected_sq = -1;
                g_app.last_from = g_app.last_to = -1;
                if (g_app.da) gtk_widget_queue_draw(g_app.da);
                hardware_refresh_full();
                return TRUE;
            }
            case 7: {
                save_settings();
                gtk_main_quit();
                return TRUE;
            }
        }
        return TRUE;
    }

    if (uy >= g_app.toolbar_y0 && uy <= g_app.toolbar_y0 + g_app.toolbar_h) {
        int fb_w  = epdc_get_fb_width();
        int fb_h  = epdc_get_fb_height();
        int win_w = (g_app.da && g_app.da->allocation.width  > 200) ? g_app.da->allocation.width  : fb_w;
        int win_h = (g_app.da && g_app.da->allocation.height > 200) ? g_app.da->allocation.height : fb_h;
        int user_w = (g_app.rotation == 90 || g_app.rotation == 270) ? win_h : win_w;
        int margin_x = 14, spacing = 8;
        int total_w  = user_w - 2 * margin_x;
        int btn_w    = (total_w - 5 * spacing) / 6;

        if (ux >= margin_x && ux <= user_w - margin_x) {
            int btn_idx = (ux - margin_x) / (btn_w + spacing);
            switch (btn_idx) {
                case 0: game_undo(); break;
                case 1: game_request_hint(); break;
                case 2: game_force_move(); break;
                case 3:
                    g_app.human_side = (PieceColor)(1 - g_app.human_side);
                    save_settings();
                    break;
                case 4:
                    game_new();
                    hardware_refresh_full();
                    break;
                case 5:
                    game_stop_engine();
                    g_app.settings_open = 1;
                    epdc_hardware_refresh(0, 0, fb_w, fb_h, 0);
                    break;
            }
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            return TRUE;
        }
    }

    int cs = g_app.cell_size;
    if (cs > 0) {
        int bx = g_app.board_x0;
        int by = g_app.board_y0;
        if (ux >= bx && ux < bx + 8 * cs && uy >= by && uy < by + 8 * cs) {
            int screen_f = (ux - bx) / cs;
            int screen_r = (uy - by) / cs;
            int f = screen_to_file(screen_f);
            int r = screen_to_rank(screen_r);
            int sq = sq_make(f, r);
            int piece = g_app.board.piece_at(sq);

            fprintf(stderr, "[CHESS-TOUCH] Tap: (ux=%d, uy=%d) -> Square: %s (sq=%d) | Piece: %s\n",
                    ux, uy, sq_name(sq).c_str(), sq, piece_name(piece));
            fflush(stderr);

            bool human_turn = (g_app.mode == MODE_PVP) ||
                              (g_app.result == GAME_PLAYING &&
                               !g_app.engine_thinking &&
                               g_app.board.side_to_move() == g_app.human_side);
            if (!human_turn) {
                return TRUE;
            }

            if (g_app.selected_sq < 0) {
                if (piece != 0 && piece_color(piece) == g_app.board.side_to_move()) {
                    g_app.selected_sq = sq;
                    if (g_app.da) gtk_widget_queue_draw(g_app.da);

                    std::vector<Move> moves = g_app.board.legal_moves_from(sq);
                    fprintf(stderr, "[CHESS-SELECT] Selected %s on %s. Legal moves count: %zu\n",
                            piece_name(piece), sq_name(sq).c_str(), moves.size());
                    for (const Move& lm : moves) {
                        fprintf(stderr, "  -> %s\n", sq_name(lm.to).c_str());
                    }
                    fflush(stderr);
                }
            } else {
                if (sq == g_app.selected_sq) {
                    g_app.selected_sq = -1;
                    if (g_app.da) gtk_widget_queue_draw(g_app.da);
                } else if (piece != 0 && piece_color(piece) == g_app.board.side_to_move()) {
                    g_app.selected_sq = sq;
                    if (g_app.da) gtk_widget_queue_draw(g_app.da);
                } else {
                    Move m;
                    m.from = g_app.selected_sq;
                    m.to   = sq;
                    m.piece = g_app.board.piece_at(g_app.selected_sq);
                    m.captured = piece;
                    if (piece_type(m.piece) == PAWN && sq == g_app.board.ep_square()) m.is_ep = true;
                    if (piece_type(m.piece) == KING && std::abs(m.to - m.from) == 2) m.is_castle = true;

                    if (piece_type(m.piece) == PAWN && (sq_rank(sq) == 7 || sq_rank(sq) == 0)) {
                        m.promotion = make_piece(g_app.board.side_to_move(), QUEEN);
                    }

                    if (game_apply_human_move(m)) {
                        g_app.selected_sq = -1;
                        if (g_app.da) gtk_widget_queue_draw(g_app.da);
                        return TRUE;
                    } else {
                        g_app.selected_sq = -1;
                        if (g_app.da) gtk_widget_queue_draw(g_app.da);
                    }
                }
            }
            return TRUE;
        }
    }

    return TRUE;
}

gboolean on_motion_notify(GtkWidget* /*widget*/, GdkEventMotion* /*event*/, gpointer /*data*/) {
    return TRUE;
}

gboolean on_button_release(GtkWidget* /*widget*/, GdkEventButton* /*event*/, gpointer /*data*/) {
    return TRUE;
}
