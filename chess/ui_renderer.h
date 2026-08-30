// chess/ui_renderer.h
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <gtk/gtk.h>
#include <cairo.h>
#include "board.h"

// --- GTK signal callbacks ---
gboolean on_configure(GtkWidget* w, GdkEventConfigure* e, gpointer data);
gboolean on_expose(GtkWidget* w, GdkEventExpose* e, gpointer data);
gboolean on_button_press(GtkWidget* widget, GdkEventButton* event, gpointer data);
gboolean on_motion_notify(GtkWidget* widget, GdkEventMotion* event, gpointer data);
gboolean on_button_release(GtkWidget* widget, GdkEventButton* event, gpointer data);
