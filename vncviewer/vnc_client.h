// vncviewer — libvncclient glue (connect / tick / disconnect / refresh).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <gtk/gtk.h>
#include <rfb/rfbclient.h>

void vnc_connect();
void disconnect_vnc();
gboolean vnc_tick(gpointer data);
void request_vnc_full_update();
char* vnc_get_password(rfbClient* client);
