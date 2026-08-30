// chess — i.MX6 EPDC direct hardware control.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Copied from vncviewer/epdc.h. The chess app reuses the same
// throttled EPDC partial-refresh interface, and falls back to
// `eips` when /dev/fb0 isn't available (host build, non-EPDC FW).
//
// The renderer paints into the X11 drawable; epdc_hardware_refresh()
// then issues the MXCFB_SEND_UPDATE ioctl that tells the e-ink
// controller to push the new pixels to the panel.

#pragma once

#include <stdint.h>

void epdc_init();
void epdc_cleanup();
void epdc_hardware_refresh(int x, int y, int w, int h, int is_full);
void hardware_refresh_full();
uint64_t get_current_time_ms();

int epdc_get_fb_width();
int epdc_get_fb_height();
