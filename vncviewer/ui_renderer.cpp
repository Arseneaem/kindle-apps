// vncviewer — GTK / Cairo UI renderer (touch input + drawing pipeline).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "ui_renderer.h"
#include "app_state.h"
#include "epdc.h"
#include "filters.h"
#include "vnc_client.h"
#include "config.h"
#include <pango/pangocairo.h>
#include <algorithm>
#include <cmath>

static void draw_cairo_text(cairo_t* cr, const char* text, double x, double y, int font_size, int is_bold, int align_center) {
    PangoLayout *layout = pango_cairo_create_layout(cr);
    pango_layout_set_text(layout, text, -1);

    char font_desc[64];
    sprintf(font_desc, "Sans %s %d", is_bold ? "Bold" : "", font_size);
    PangoFontDescription *desc = pango_font_description_from_string(font_desc);
    pango_layout_set_font_description(layout, desc);
    pango_font_description_free(desc);

    int p_w, p_h;
    pango_layout_get_pixel_size(layout, &p_w, &p_h);

    double dx = x;
    double dy = y - (p_h / 2.0);
    if (align_center) {
        dx = x - (p_w / 2.0);
    }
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

static void draw_cairo_button(cairo_t* cr, double x, double y, double w, double h, const char* text, int is_active, double radius = 10.0, int font_px = 22) {
    // Білий фон (або ледь сірий при is_active), темно-сіра рамка —
    // такий самий стиль як у chess/ui_renderer.cpp, щоб обидва
    // застосунки мали однаковий візуал кнопок.
    cairo_set_source_rgb(cr, is_active ? 0.94 : 1.0, is_active ? 0.94 : 1.0, is_active ? 0.94 : 1.0);
    cairo_rounded_rect(cr, x, y, w, h, radius);
    cairo_fill_preserve(cr);

    cairo_set_source_rgb(cr, 0.30, 0.30, 0.30);
    cairo_set_line_width(cr, 2.0);
    cairo_stroke(cr);

    draw_cairo_text(cr, text, x + w / 2.0, y + h / 2.0, font_px, 1, 1);
}

static void get_user_coords(int tx, int ty, int* ux, int* uy) {
    int win_w = (g_app.da && g_app.da->allocation.width > 100) ? g_app.da->allocation.width : epdc_get_fb_width();
    int win_h = (g_app.da && g_app.da->allocation.height > 100) ? g_app.da->allocation.height : epdc_get_fb_height();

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

gboolean on_hide_button_timeout(gpointer data) {
    (void)data;
    if (g_app.button_visible && !g_app.menu_open && !g_app.is_dragging_btn) {
        g_app.button_visible = 0;
        if (g_app.da) gtk_widget_queue_draw(g_app.da);
    }
    g_app.auto_hide_timer = 0;
    return FALSE;
}

void show_and_reset_button_timer() {
    if (g_app.auto_hide_timer != 0) {
        g_source_remove(g_app.auto_hide_timer);
        g_app.auto_hide_timer = 0;
    }

    g_app.button_visible = 1;
    if (g_app.da) gtk_widget_queue_draw(g_app.da);

    if (!g_app.menu_open && !g_app.is_dragging_btn) {
        g_app.auto_hide_timer = g_timeout_add_seconds(10, on_hide_button_timeout, NULL);
    }
}

void close_menu_and_full_refresh() {
    g_app.menu_open = 0;
    show_and_reset_button_timer();
    if (g_app.da) gtk_widget_queue_draw(g_app.da);
    hardware_refresh_full();
}

gboolean on_expose(GtkWidget* w, GdkEventExpose* e, gpointer data) {
    (void)e; (void)data;
    int fb_w = epdc_get_fb_width();
    int fb_h = epdc_get_fb_height();
    int win_w = w->allocation.width > 100 ? w->allocation.width : fb_w;
    int win_h = w->allocation.height > 100 ? w->allocation.height : fb_h;

    // 1. Рендеринг VNC
    if (g_app.is_ready && g_app.cl && g_app.cl->frameBuffer && g_app.render_buffer) {
        process_and_copy_contrast((const unsigned char*)g_app.cl->frameBuffer, g_app.render_buffer, g_app.cl->width, g_app.cl->height);

        GdkPixbuf* pb = gdk_pixbuf_new_from_data(
            g_app.render_buffer, GDK_COLORSPACE_RGB, TRUE, 8, g_app.cl->width, g_app.cl->height, g_app.cl->width * 4, NULL, NULL);

        if (pb) {
            GdkPixbuf* rot = NULL;
            if (g_app.rotation == 90) rot = gdk_pixbuf_rotate_simple(pb, GDK_PIXBUF_ROTATE_CLOCKWISE);
            else if (g_app.rotation == 180) rot = gdk_pixbuf_rotate_simple(pb, GDK_PIXBUF_ROTATE_UPSIDEDOWN);
            else if (g_app.rotation == 270) rot = gdk_pixbuf_rotate_simple(pb, GDK_PIXBUF_ROTATE_COUNTERCLOCKWISE);
            else rot = (GdkPixbuf*)g_object_ref(pb);

            int rw = gdk_pixbuf_get_width(rot);
            int rh = gdk_pixbuf_get_height(rot);

            if (rw == win_w && rh == win_h) {
                gdk_draw_pixbuf(w->window, w->style->fg_gc[GTK_STATE_NORMAL], rot, 0, 0, 0, 0, -1, -1, GDK_RGB_DITHER_NONE, 0, 0);
            } else {
                double vscale = std::min((double)win_w / rw, (double)win_h / rh);
                int tw = (int)(rw * vscale);
                int th = (int)(rh * vscale);
                int off_x = (win_w - tw) / 2;
                int off_y = (win_h - th) / 2;

                GdkPixbuf* sc = gdk_pixbuf_scale_simple(rot, tw, th, GDK_INTERP_NEAREST);
                gdk_draw_rectangle(w->window, w->style->black_gc, TRUE, 0, 0, win_w, win_h);
                gdk_draw_pixbuf(w->window, w->style->fg_gc[GTK_STATE_NORMAL], sc, 0, 0, off_x, off_y, -1, -1, GDK_RGB_DITHER_NONE, 0, 0);
                g_object_unref(sc);
            }

            g_object_unref(rot);
            g_object_unref(pb);
        }
    } else {
        gdk_draw_rectangle(w->window, w->style->white_gc, TRUE, 0, 0, win_w, win_h);
    }

    // 2. Векторний Cairo UI
    cairo_t *cr = gdk_cairo_create(w->window);

    if (g_app.menu_open) {
        cairo_set_source_rgba(cr, 0.0, 0.0, 0.0, 0.40);
        cairo_paint(cr);
    }

    cairo_save(cr);
    int user_w, user_h;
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
        user_w = win_w; user_h = win_h;
    } else {
        user_w = win_w; user_h = win_h;
    }

    // 3. Плаваюча кнопка [ ☰ ] — заокруглений квадрат з трьома
    // горизонтальними рисками, у тому ж візуальному стилі, що й
    // кнопки в chess/ui_renderer.cpp (білий фон, темно-сіра рамка).
    if (g_app.button_visible && !g_app.menu_open) {
        g_app.btn_ux = std::max(10, std::min(g_app.btn_ux, user_w - g_app.btn_size - 10));
        g_app.btn_uy = std::max(10, std::min(g_app.btn_uy, user_h - g_app.btn_size - 10));

        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_rounded_rect(cr, g_app.btn_ux, g_app.btn_uy,
                           g_app.btn_size, g_app.btn_size, 10.0);
        cairo_fill_preserve(cr);

        cairo_set_source_rgb(cr, 0.30, 0.30, 0.30);
        cairo_set_line_width(cr, 2.0);
        cairo_stroke(cr);

        cairo_set_line_width(cr, 4.0);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        double line_w = 40.0;
        double start_x = g_app.btn_ux + (g_app.btn_size - line_w) / 2.0;
        double end_x = start_x + line_w;
        double cy0 = g_app.btn_uy + g_app.btn_size / 2.0 - 17.0;
        double dy  = 17.0;

        cairo_move_to(cr, start_x, cy0);            cairo_line_to(cr, end_x, cy0);            cairo_stroke(cr);
        cairo_move_to(cr, start_x, cy0 + dy);       cairo_line_to(cr, end_x, cy0 + dy);       cairo_stroke(cr);
        cairo_move_to(cr, start_x, cy0 + 2 * dy);   cairo_line_to(cr, end_x, cy0 + 2 * dy);   cairo_stroke(cr);

        cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    }

    // 4. Модальне вікно меню — геометрія і стилістика запозичені з
    // chess/ui_renderer.cpp, щоб обидва застосунки мали однаковий
    // вигляд налаштувань. Кнопки 76 px (як toolbar у chess), рамка
    // 2.0 px замість 4.0, заокруглені кути r=12 на боксі.
    if (g_app.menu_open) {
        double box_w = (g_app.rotation == 90 || g_app.rotation == 270) ? 660.0 : 580.0;
        double box_h = 640.0;
        double box_x = (user_w - box_w) / 2.0;
        double box_y = (user_h - box_h) / 2.0;

        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_rounded_rect(cr, box_x, box_y, box_w, box_h, 12.0);
        cairo_fill_preserve(cr);

        cairo_set_source_rgb(cr, 0.30, 0.30, 0.30);
        cairo_set_line_width(cr, 2.5);
        cairo_stroke(cr);

        draw_cairo_text(cr, "Settings", box_x + 30, box_y + 30, 22, 1, 0);
        draw_cairo_button(cr, box_x + box_w - 64, box_y + 12, 48, 52, "✕", 0, 10.0, 22);

        cairo_set_source_rgb(cr, 0.80, 0.80, 0.80);
        cairo_set_line_width(cr, 1.0);
        cairo_move_to(cr, box_x + 16, box_y + 70);
        cairo_line_to(cr, box_x + box_w - 16, box_y + 70);
        cairo_stroke(cr);

        double btn_w = box_w - 48.0;
        draw_cairo_button(cr, box_x + 24, box_y + 86,  btn_w, 76,
                          g_app.is_ready ? "Connected (Reconnect)" : "Connect",
                          g_app.is_ready);

        char mode_str[64];
        sprintf(mode_str, "Mode: %s", g_app.fast_mode ? "Fast (A2)" : "Quality (GC16)");
        draw_cairo_button(cr, box_x + 24, box_y + 174, btn_w, 76, mode_str, g_app.fast_mode);

        draw_cairo_button(cr, box_x + 24, box_y + 262, btn_w, 76,
                          get_contrast_mode_name(g_app.contrast_mode),
                          (g_app.contrast_mode != CONTRAST_NORMAL));

        char rot_str[64];
        sprintf(rot_str, "Rotate: %s",
                (g_app.rotation == 90)  ? "90° (Landscape)" :
                (g_app.rotation == 270) ? "270° (Landscape)" :
                (g_app.rotation == 0)   ? "0° (Portrait)"   : "180° (Portrait)");
        draw_cairo_button(cr, box_x + 24, box_y + 350, btn_w, 76, rot_str, 0);

        draw_cairo_button(cr, box_x + 24, box_y + 438, btn_w, 76, "Refresh Screen", 0);

        draw_cairo_button(cr, box_x + 24, box_y + 526, btn_w, 76, "Exit", 0);
    }

    cairo_restore(cr);
    cairo_destroy(cr);

    epdc_hardware_refresh(e->area.x, e->area.y, e->area.width, e->area.height, 0);

    g_app.partial_frame_counter++;
    if (g_app.partial_frame_counter >= g_app.AUTO_CLEAN_LIMIT) {
        hardware_refresh_full();
    }

    return FALSE;
}

gboolean on_button_press(GtkWidget* widget, GdkEventButton* event, gpointer data) {
    (void)widget; (void)data;
    if (event->button != 1) return TRUE;

    int ux, uy;
    get_user_coords((int)event->x, (int)event->y, &ux, &uy);

    int fb_w = epdc_get_fb_width();
    int fb_h = epdc_get_fb_height();
    int win_w = (g_app.da && g_app.da->allocation.width > 100) ? g_app.da->allocation.width : fb_w;
    int win_h = (g_app.da && g_app.da->allocation.height > 100) ? g_app.da->allocation.height : fb_h;

    int user_w = (g_app.rotation == 90 || g_app.rotation == 270) ? win_h : win_w;
    int user_h = (g_app.rotation == 90 || g_app.rotation == 270) ? win_w : win_h;

    double box_w = (g_app.rotation == 90 || g_app.rotation == 270) ? 660.0 : 580.0;
    double box_h = 640.0;
    double box_x = (user_w - box_w) / 2.0;
    double box_y = (user_h - box_h) / 2.0;
    double btn_w = box_w - 48.0;

    if (g_app.menu_open) {
        if ((ux >= box_x + box_w - 64 && ux <= box_x + box_w - 16 && uy >= box_y + 12 && uy <= box_y + 64) ||
            (ux < box_x || ux > box_x + box_w || uy < box_y || uy > box_y + box_h)) {
            g_app.menu_open = 0;
            show_and_reset_button_timer();
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            hardware_refresh_full();
            return TRUE;
        }

        if (ux >= box_x + 24 && ux <= box_x + 24 + btn_w && uy >= box_y + 86 && uy <= box_y + 162) {
            vnc_connect();
            g_app.menu_open = 0;
            show_and_reset_button_timer();
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            hardware_refresh_full();
            return TRUE;
        }

        if (ux >= box_x + 24 && ux <= box_x + 24 + btn_w && uy >= box_y + 174 && uy <= box_y + 250) {
            g_app.fast_mode = !g_app.fast_mode;
            save_settings();
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            hardware_refresh_full();
            return TRUE;
        }

        if (ux >= box_x + 24 && ux <= box_x + 24 + btn_w && uy >= box_y + 262 && uy <= box_y + 338) {
            g_app.contrast_mode = (g_app.contrast_mode + 1) % CONTRAST_MODE_COUNT;
            save_settings();
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            epdc_hardware_refresh(0, 0, fb_w, fb_h, 0);
            return TRUE;
        }

        if (ux >= box_x + 24 && ux <= box_x + 24 + btn_w && uy >= box_y + 350 && uy <= box_y + 426) {
            if (g_app.rotation == 90) g_app.rotation = 270;
            else if (g_app.rotation == 270) g_app.rotation = 0;
            else if (g_app.rotation == 0) g_app.rotation = 180;
            else g_app.rotation = 90;

            save_settings();
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            hardware_refresh_full();
            return TRUE;
        }

        if (ux >= box_x + 24 && ux <= box_x + 24 + btn_w && uy >= box_y + 438 && uy <= box_y + 514) {
            g_app.menu_open = 0;
            show_and_reset_button_timer();
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            hardware_refresh_full();
            return TRUE;
        }

        if (ux >= box_x + 24 && ux <= box_x + 24 + btn_w && uy >= box_y + 526 && uy <= box_y + 602) {
            save_settings();
            gtk_main_quit();
            return TRUE;
        }

        return TRUE;
    }

    if (g_app.button_visible && (ux >= g_app.btn_ux && ux <= g_app.btn_ux + g_app.btn_size && uy >= g_app.btn_uy && uy <= g_app.btn_uy + g_app.btn_size)) {
        g_app.is_dragging_btn = 1;
        g_app.has_dragged = 0;
        g_app.drag_start_touch_x = ux;
        g_app.drag_start_touch_y = uy;
        g_app.drag_orig_btn_x = g_app.btn_ux;
        g_app.drag_orig_btn_y = g_app.btn_uy;
        show_and_reset_button_timer();
        return TRUE;
    }

    show_and_reset_button_timer();
    return TRUE;
}

gboolean on_motion_notify(GtkWidget* widget, GdkEventMotion* event, gpointer data) {
    (void)widget; (void)data;
    if (!g_app.is_dragging_btn || g_app.menu_open) return TRUE;

    int ux, uy;
    get_user_coords((int)event->x, (int)event->y, &ux, &uy);

    int dx = ux - g_app.drag_start_touch_x;
    int dy = uy - g_app.drag_start_touch_y;

    if (abs(dx) > 6 || abs(dy) > 6) {
        g_app.has_dragged = 1;
    }

    if (g_app.has_dragged) {
        int fb_w = epdc_get_fb_width();
        int fb_h = epdc_get_fb_height();
        int win_w = (g_app.da && g_app.da->allocation.width > 100) ? g_app.da->allocation.width : fb_w;
        int win_h = (g_app.da && g_app.da->allocation.height > 100) ? g_app.da->allocation.height : fb_h;

        int user_w = (g_app.rotation == 90 || g_app.rotation == 270) ? win_h : win_w;
        int user_h = (g_app.rotation == 90 || g_app.rotation == 270) ? win_w : win_h;

        g_app.btn_ux = g_app.drag_orig_btn_x + dx;
        g_app.btn_uy = g_app.drag_orig_btn_y + dy;

        g_app.btn_ux = std::max(10, std::min(g_app.btn_ux, user_w - g_app.btn_size - 10));
        g_app.btn_uy = std::max(10, std::min(g_app.btn_uy, user_h - g_app.btn_size - 10));

        if (g_app.da) gtk_widget_queue_draw(g_app.da);
        show_and_reset_button_timer();
    }

    return TRUE;
}

gboolean on_button_release(GtkWidget* widget, GdkEventButton* event, gpointer data) {
    (void)widget; (void)data;
    if (event->button != 1) return TRUE;

    if (g_app.is_dragging_btn && !g_app.menu_open) {
        int fb_w = epdc_get_fb_width();
        int fb_h = epdc_get_fb_height();

        if (!g_app.has_dragged) {
            g_app.menu_open = 1;
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            epdc_hardware_refresh(0, 0, fb_w, fb_h, 0);
        } else {
            save_settings();
            if (g_app.da) gtk_widget_queue_draw(g_app.da);
            epdc_hardware_refresh(0, 0, fb_w, fb_h, 0);
        }
        g_app.is_dragging_btn = 0;
        g_app.has_dragged = 0;
        show_and_reset_button_timer();
        return TRUE;
    }

    return TRUE;
}
