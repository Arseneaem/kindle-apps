// vncviewer — i.MX6 EPDC direct hardware control.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

void epdc_init();
void epdc_cleanup();
void epdc_hardware_refresh(int x, int y, int w, int h, int is_full);
void hardware_refresh_full();
uint64_t get_current_time_ms();

int epdc_get_fb_width();
int epdc_get_fb_height();
