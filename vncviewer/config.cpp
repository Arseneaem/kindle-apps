// vncviewer — settings persistence (read/write settings.cfg).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "config.h"
#include "app_state.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void init_config_path(const char* argv0) {
    char exe_path[512];
    ssize_t len = readlink("/proc/self/exe", exe_path, sizeof(exe_path) - 1);
    if (len != -1) {
        exe_path[len] = '\0';
        char* dir = strrchr(exe_path, '/');
        if (dir) {
            *dir = '\0';
            snprintf(g_app.config_path, sizeof(g_app.config_path), "%s/settings.cfg", exe_path);
            return;
        }
    }
    if (argv0 && strrchr(argv0, '/')) {
        char tmp[512];
        strncpy(tmp, argv0, sizeof(tmp) - 1);
        char* dir = strrchr(tmp, '/');
        if (dir) {
            *dir = '\0';
            snprintf(g_app.config_path, sizeof(g_app.config_path), "%s/settings.cfg", tmp);
            return;
        }
    }
    snprintf(g_app.config_path, sizeof(g_app.config_path), "settings.cfg");
}

void save_settings() {
    FILE* f = fopen(g_app.config_path, "w");
    if (!f) return;
    fprintf(f, "rotation=%d\n", g_app.rotation);
    fprintf(f, "fast_mode=%d\n", g_app.fast_mode);
    fprintf(f, "contrast_mode=%d\n", g_app.contrast_mode);
    fprintf(f, "btn_ux=%d\n", g_app.btn_ux);
    fprintf(f, "btn_uy=%d\n", g_app.btn_uy);
    fclose(f);
}

void load_settings() {
    FILE* f = fopen(g_app.config_path, "r");
    if (!f) return;
    char key[64], val[64];
    while (fscanf(f, "%63[^=]=%63s\n", key, val) == 2) {
        if (strcmp(key, "rotation") == 0) g_app.rotation = atoi(val);
        else if (strcmp(key, "fast_mode") == 0) g_app.fast_mode = atoi(val);
        else if (strcmp(key, "contrast_mode") == 0) g_app.contrast_mode = atoi(val);
        else if (strcmp(key, "btn_ux") == 0) g_app.btn_ux = atoi(val);
        else if (strcmp(key, "btn_uy") == 0) g_app.btn_uy = atoi(val);
    }
    fclose(f);
    TRACE("Settings loaded from %s", g_app.config_path);
}
