// chess/ui_renderer.cpp — GTK / Cairo UI renderer (touch input + 8x8 board drawing).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Стратегія рендерингу — повна відмалбовка сцени в Cairo при кожному
// expose-event, БЕЗ мікрокліпінгу окремих клітинок. Чому це працює на
// Kindle краще за точковий invalidation:
//
// 1) Контролер i.MX6 EPDC при waveform A2 (WAVEFORM_MODE_A2) порівнює
//    попередній і новий кадр у framebuffer'і на апаратному рівні і
//    фізично змінює колір тільки тих мікрокапсул, де пікселі реально
//    відрізняються. Решта екрана не торкається і не блимає.
//
// 2) Без cairo_clip(e->area) cairo_paint() не затирає сусідні
//    клітинки, а контури вибраної клітинки та пунктир last_from не
//    обрізаються по краях, бо ми малюємо ВСЮ сцену за один прохід.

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

static const int STATUS_BAR_PX     = 70;
static const int STATUS_FONT_PX    = 24;
static const int MENU_FONT_PX      = 20;

// Чіткий чорно-білий контраст без напівпрозорих відтінків
static const double LIGHT_SQ[3]    = { 1.00, 1.00, 1.00 }; // Чистий білий
static const double DARK_SQ [3]    = { 0.40, 0.40, 0.40 }; // Чіткий темний
static const double BG_BAR    [3]  = { 0.10, 0.10, 0.10 };
static const double BG_BAR_TXT[3]  = { 1.00, 1.00, 1.00 };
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

static void draw_cairo_button(cairo_t* cr, double x, double y, double w,
                              double h, const char* text, int is_active,
                              int font_px = MENU_FONT_PX) {
    cairo_set_source_rgb(cr, is_active ? 0.0 : 1.0, is_active ? 0.0 : 1.0,
                         is_active ? 0.0 : 1.0);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, is_active ? 1.0 : 0.0, is_active ? 1.0 : 0.0,
                         is_active ? 1.0 : 0.0);
    cairo_set_line_width(cr, 3.0);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, is_active ? 1.0 : 0.0, is_active ? 1.0 : 0.0,
                         is_active ? 1.0 : 0.0);
    draw_cairo_text(cr, text, x + w / 2.0, y + h / 2.0,
                    font_px, 1, 1, is_active ? TEXT_LIGHT : TEXT_DARK);
}

// Контурна рамка навколо клітинки без напівпрозорої заливки
static void draw_square_frame(cairo_t* cr, int sq, double line_width, bool is_dashed) {
    int cs = g_app.cell_size;
    int f = sq_file(sq), r = sq_rank(sq);
    int rf = render_file(f), rr = render_rank(r);

    double inset = line_width / 2.0 + 1.0;
    double x = g_app.board_x0 + rf * cs + inset;
    double y = g_app.board_y0 + rr * cs + inset;
    double w = cs - 2 * inset;
    double h = cs - 2 * inset;

    bool dark = ((f + r) & 1) == 0;
    if (dark) cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    else      cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);

    cairo_set_line_width(cr, line_width);
    if (is_dashed) {
        double dashes[] = { 10.0, 6.0 };
        cairo_set_dash(cr, dashes, 2, 0);
    } else {
        cairo_set_dash(cr, nullptr, 0, 0);
    }
    cairo_rectangle(cr, x, y, w, h);
    cairo_stroke(cr);
    cairo_set_dash(cr, nullptr, 0, 0);
}

static void draw_board(cairo_t* cr) {
    int cs = g_app.cell_size;
    if (cs <= 0) return;

    // 1. Усі 64 клітинки шахівниці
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

    // 2. Підсвітка останнього ходу
    if (g_app.last_from >= 0 && g_app.last_from < 64) {
        draw_square_frame(cr, g_app.last_from, 3.5, true);
    }
    if (g_app.last_to >= 0 && g_app.last_to < 64) {
        draw_square_frame(cr, g_app.last_to, 4.0, false);
    }

    // 2.5 Підсвітка підказки (Hint) — пунктирними рамками
    if (g_app.hint_from >= 0 && g_app.hint_to >= 0) {
        draw_square_frame(cr, g_app.hint_from, 4.5, true);
        draw_square_frame(cr, g_app.hint_to, 5.0, true);
    }

    // 3. Вибрана клітинка та крапки ходів
    if (g_app.selected_sq >= 0 && g_app.selected_sq < 64) {
        draw_square_frame(cr, g_app.selected_sq, 5.5, false);

        std::vector<Move> legal = g_app.board.legal_moves_from(g_app.selected_sq);
        for (const Move& m : legal) {
            int tf = sq_file(m.to), tr = sq_rank(m.to);
            int rtf = render_file(tf), rtr = render_rank(tr);
            double cx = g_app.board_x0 + rtf * cs + cs / 2.0;
            double cy = g_app.board_y0 + rtr * cs + cs / 2.0;
            int captured = g_app.board.piece_at(m.to);
            bool target_dark = ((tf + tr) & 1) == 0;

            if (target_dark) cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
            else             cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);

            if (captured != 0) {
                cairo_set_line_width(cr, 4.5);
                cairo_arc(cr, cx, cy, cs * 0.38, 0, 2 * M_PI);
                cairo_stroke(cr);
            } else {
                cairo_arc(cr, cx, cy, cs * 0.13, 0, 2 * M_PI);
                cairo_fill(cr);
            }
        }
    }

    // 4. Фігури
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
            // Біла фігура: чорна підводка, біла заливка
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
            // Чорна фігура: біла підводка, чорна заливка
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

static void draw_status_bar(cairo_t* cr, int win_w, int win_h) {
    int cs = g_app.cell_size;
    if (cs <= 0) return;
    int bar_y = g_app.board_y0 + 8 * cs;
    int bar_h = win_h - bar_y;
    if (bar_h <= 0) return;

    cairo_set_source_rgb(cr, BG_BAR[0], BG_BAR[1], BG_BAR[2]);
    cairo_rectangle(cr, 0, bar_y, win_w, bar_h);
    cairo_fill(cr);

    char txt[160];
    if (g_app.result == GAME_WHITE_WINS) {
        std::snprintf(txt, sizeof(txt), "Checkmate — White wins. Tap [New game].");
    } else if (g_app.result == GAME_BLACK_WINS) {
        std::snprintf(txt, sizeof(txt), "Checkmate — Black wins. Tap [New game].");
    } else if (g_app.result == GAME_DRAW) {
        std::snprintf(txt, sizeof(txt), "Draw (50-move / insufficient material).");
    } else if (g_app.result == GAME_STALEMATE) {
        std::snprintf(txt, sizeof(txt), "Stalemate. Tap [New game].");
    } else if (g_app.engine_thinking) {
        std::snprintf(txt, sizeof(txt), "GNU Chess thinking... (skill %d, %d ms)",
                      g_app.skill_level, g_app.think_ms);
    } else {
        const char* side_str = (g_app.board.side_to_move() == WHITE) ? "White" : "Black";
        std::snprintf(txt, sizeof(txt), "Your move — %s to play", side_str);
    }
    draw_cairo_text(cr, txt, win_w / 2.0, bar_y + bar_h / 2.0,
                    STATUS_FONT_PX, 1, 1, BG_BAR_TXT);
}

static void draw_settings_menu(cairo_t* cr, int user_w, int user_h) {
    double box_w = (g_app.rotation == 90 || g_app.rotation == 270) ? 680.0 : 580.0;
    double box_h = 480.0;
    double box_x = (user_w - box_w) / 2.0;
    double box_y = (user_h - box_h) / 2.0;

    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, box_x, box_y, box_w, box_h);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_set_line_width(cr, 4.0);
    cairo_stroke(cr);

    draw_cairo_text(cr, "CHESS SETTINGS", box_x + 30, box_y + 36,
                    22, 1, 0, TEXT_DARK);
    draw_cairo_button(cr, box_x + box_w - 75, box_y + 15, 45, 42, "X", 0);

    double btn_w = box_w - 60.0;
    char label[96];

    const char* mode_str = (g_app.mode == MODE_PVE) ? "vs GNU Chess"
                          : (g_app.mode == MODE_EVE) ? "GNU Chess vs GNU Chess"
                          :                              "Hot-seat (2 humans)";
    std::snprintf(label, sizeof(label), "Mode: %s", mode_str);
    draw_cairo_button(cr, box_x + 30, box_y + 70, btn_w, 52, label,
                      g_app.mode == MODE_PVE);

    const char* side_str = (g_app.human_side == WHITE) ? "White" : "Black";
    std::snprintf(label, sizeof(label), "You play: %s", side_str);
    draw_cairo_button(cr, box_x + 30, box_y + 132, btn_w, 52, label,
                      g_app.human_side == WHITE);

    std::snprintf(label, sizeof(label), "Skill: %d / 20", g_app.skill_level);
    draw_cairo_button(cr, box_x + 30, box_y + 194, btn_w, 52, label,
                      g_app.skill_level >= 10);

    std::snprintf(label, sizeof(label), "Think time: %d ms", g_app.think_ms);
    draw_cairo_button(cr, box_x + 30, box_y + 256, btn_w, 52, label, 0);

    draw_cairo_button(cr, box_x + 30, box_y + 318, btn_w, 52, "New game", 0);
    draw_cairo_button(cr, box_x + 30, box_y + 380, btn_w, 52, "Exit", 0);
}

static void draw_toolbar(cairo_t* cr, int user_w) {
    int margin_x = 12, spacing = 8;
    int total_w  = user_w - 2 * margin_x;
    int btn_w    = (total_w - 5 * spacing) / 6;
    int btn_h    = g_app.toolbar_h;
    int btn_y    = g_app.toolbar_y0;

    static const char* labels[6] = {
        "Undo", "Hint", "Play", "Flip", "New", "Menu"
    };

    // Тонка розділювальна лінія над панеллю
    cairo_set_source_rgb(cr, 0.60, 0.60, 0.60);
    cairo_set_line_width(cr, 1.0);
    cairo_move_to(cr, margin_x, btn_y - 6);
    cairo_line_to(cr, user_w - margin_x, btn_y - 6);
    cairo_stroke(cr);

    // Маленький підпис "QUICK ACTIONS" над панеллю
    draw_cairo_text(cr, "QUICK ACTIONS", user_w / 2.0, btn_y - 22,
                    14, 0, 1, TEXT_DARK);

    for (int i = 0; i < 6; ++i) {
        int btn_x = margin_x + i * (btn_w + spacing);

        // Світло-сірий фон кнопки
        cairo_set_source_rgb(cr, 0.94, 0.94, 0.94);
        cairo_rectangle(cr, btn_x, btn_y, btn_w, btn_h);
        cairo_fill_preserve(cr);
        // Тонка темно-сіра рамка
        cairo_set_source_rgb(cr, 0.55, 0.55, 0.55);
        cairo_set_line_width(cr, 1.5);
        cairo_stroke(cr);

        // Текстовий підпис по центру кнопки (без емодзі/іконок)
        draw_cairo_text(cr, labels[i], btn_x + btn_w / 2.0, btn_y + btn_h / 2.0,
                        24, 1, 1, TEXT_DARK);
    }
}


static void compute_layout(int win_w, int win_h) {
    int user_w = (g_app.rotation == 90 || g_app.rotation == 270) ? win_h : win_w;
    int user_h = (g_app.rotation == 90 || g_app.rotation == 270) ? win_w : win_h;

    if (user_h >= user_w) {
        g_app.cell_size   = user_w / 8;
        int board_px      = g_app.cell_size * 8;
        g_app.board_x0    = (user_w - board_px) / 2;
        g_app.board_y0    = 0;
        g_app.status_y0   = board_px;
    } else {
        int avail_h       = user_h - STATUS_BAR_PX;
        g_app.cell_size   = avail_h / 8;
        int board_px      = g_app.cell_size * 8;
        g_app.board_x0    = (user_w - board_px) / 2;
        g_app.board_y0    = 0;
        g_app.status_y0   = board_px;
    }

    // Панель швидкого доступу — під статус-баром
    int board_px = g_app.cell_size * 8;
    g_app.toolbar_y0 = board_px + STATUS_BAR_PX + 12;
    g_app.toolbar_h  = 80;
}

// Повний, швидкий і надійний expose без мікрокліпінгу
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

    draw_board(cr);
    draw_status_bar(cr, user_w, user_h);

    if (!g_app.settings_open) {
        draw_toolbar(cr, user_w);
    }

    if (g_app.settings_open) {
        draw_settings_menu(cr, user_w, user_h);
    }

    cairo_restore(cr);
    cairo_destroy(cr);

    // Як у vncviewer: передаємо e->area для точного оновлення зміненої ділянки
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

    double box_w = (g_app.rotation == 90 || g_app.rotation == 270) ? 680.0 : 580.0;
    double box_h = 480.0;
    double box_x = (user_w - box_w) / 2.0;
    double box_y = (user_h - box_h) / 2.0;
    double btn_w = box_w - 60.0;

    auto inside = [&](double bx, double by, double bw, double bh) {
        return ux >= bx && ux <= bx + bw && uy >= by && uy <= by + bh;
    };

    if (inside(box_x + box_w - 75, box_y + 15, 45, 42)) return 1;
    if (ux < box_x || ux > box_x + box_w || uy < box_y || uy > box_y + box_h) return 1;

    if (inside(box_x + 30, box_y + 70,  btn_w, 52)) return 2;
    if (inside(box_x + 30, box_y + 132, btn_w, 52)) return 3;
    if (inside(box_x + 30, box_y + 194, btn_w, 52)) return 4;
    if (inside(box_x + 30, box_y + 256, btn_w, 52)) return 5;
    if (inside(box_x + 30, box_y + 318, btn_w, 52)) return 6;
    if (inside(box_x + 30, box_y + 380, btn_w, 52)) return 7;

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

    if (g_app.button_visible &&
        ux >= g_app.btn_ux && ux <= g_app.btn_ux + g_app.btn_size &&
        uy >= g_app.btn_uy && uy <= g_app.btn_uy + g_app.btn_size) {
        // Застаріла плаваюча кнопка — більше не обробляємо перетягування.
        g_app.button_visible = 0;
        return TRUE;
    }

    // Клік по панелі кнопок (Toolbar) у нижній частині екрана
    if (uy >= g_app.toolbar_y0 && uy <= g_app.toolbar_y0 + g_app.toolbar_h) {
        int fb_w  = epdc_get_fb_width();
        int fb_h  = epdc_get_fb_height();
        int win_w = (g_app.da && g_app.da->allocation.width  > 200) ? g_app.da->allocation.width  : fb_w;
        int win_h = (g_app.da && g_app.da->allocation.height > 200) ? g_app.da->allocation.height : fb_h;
        int user_w = (g_app.rotation == 90 || g_app.rotation == 270) ? win_h : win_w;
        int margin_x = 12, spacing = 8;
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
    // Перетягування кнопки більше не потрібне — тулбар статичний.
    return TRUE;
}

gboolean on_button_release(GtkWidget* /*widget*/, GdkEventButton* /*event*/, gpointer /*data*/) {
    // Перетягування кнопки більше не потрібне — тулбар статичний.
    return TRUE;
}
