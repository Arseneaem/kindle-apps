// vncviewer — libvncclient glue (connect / tick / disconnect / refresh).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vnc_client.h"
#include "app_state.h"
#include "epdc.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char* vnc_get_password(rfbClient* client) {
    (void)client;
    return (g_app.vnc_pass[0] != '\0') ? strdup(g_app.vnc_pass) : NULL;
}

gboolean vnc_tick(gpointer data) {
    (void)data;
    if (!g_app.cl || !g_app.is_ready) {
        g_app.vnc_timer_id = 0;
        return FALSE;
    }

    int packets = 0;
    while (WaitForMessage(g_app.cl, 0) > 0) {
        if (!HandleRFBServerMessage(g_app.cl)) {
            TRACE("Server closed connection.");
            disconnect_vnc();
            return FALSE;
        }
        packets++;
        if (packets > 6) break;
    }

    if (packets > 0 && g_app.da) {
        gtk_widget_queue_draw(g_app.da);
    }

    return TRUE;
}

void vnc_connect() {
    if (g_app.cl) {
        disconnect_vnc();
    }

    g_app.cl = rfbGetClient(8, 3, 4);
    g_app.cl->serverHost = g_strdup(g_app.vnc_host);
    g_app.cl->serverPort = g_app.vnc_port;
    g_app.cl->GetPassword = vnc_get_password;

    if (rfbInitClient(g_app.cl, NULL, NULL)) {
        g_app.is_ready = 1;

        if (g_app.render_buffer) free(g_app.render_buffer);
        g_app.render_buffer = (unsigned char*)malloc(g_app.cl->width * g_app.cl->height * 4);

        g_app.vnc_timer_id = g_timeout_add(16, vnc_tick, NULL);
        hardware_refresh_full();
    } else {
        // rfbInitClient() on failure already calls rfbClientCleanup() and
        // frees `cl` internally — calling disconnect_vnc() here would
        // double-free it and segfault. Just drop our reference.
        TRACE("Unable to connect to VNC server %s:%d", g_app.vnc_host, g_app.vnc_port);
        g_app.cl = NULL;
        g_app.is_ready = 0;
        if (g_app.da) gtk_widget_queue_draw(g_app.da);
    }
}

void disconnect_vnc() {
    if (g_app.vnc_timer_id) {
        g_source_remove(g_app.vnc_timer_id);
        g_app.vnc_timer_id = 0;
    }
    if (g_app.cl) {
        TRACE("Closing dead VNC connection...");
        rfbClientCleanup(g_app.cl);
        g_app.cl = NULL;
    }
    g_app.is_ready = 0;
    if (g_app.da) gtk_widget_queue_draw(g_app.da);
    hardware_refresh_full();
    TRACE("VNC Disconnected cleanly.");
}

void request_vnc_full_update() {
    if (g_app.cl && g_app.is_ready) {
        if (!SendFramebufferUpdateRequest(g_app.cl, 0, 0, g_app.cl->width, g_app.cl->height, FALSE)) {
            disconnect_vnc();
            return;
        }
        while (WaitForMessage(g_app.cl, 0) > 0) {
            if (!HandleRFBServerMessage(g_app.cl)) {
                disconnect_vnc();
                break;
            }
        }
    }
}
