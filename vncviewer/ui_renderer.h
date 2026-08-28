// vncviewer — GTK / Cairo UI renderer (touch input + drawing pipeline).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <gtk/gtk.h>
#include <cairo.h>

void show_and_reset_button_timer();
gboolean on_hide_button_timeout(gpointer data);
void close_menu_and_full_refresh();

gboolean on_expose(GtkWidget* w, GdkEventExpose* e, gpointer data);
gboolean on_button_press(GtkWidget* widget, GdkEventButton* event, gpointer data);
gboolean on_motion_notify(GtkWidget* widget, GdkEventMotion* event, gpointer data);
gboolean on_button_release(GtkWidget* widget, GdkEventButton* event, gpointer data);
