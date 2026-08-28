// vncviewer — contrast / dithering filters for VNC framebuffer → EPDC.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

void init_contrast_luts();
const char* get_contrast_mode_name(int mode);
void process_and_copy_contrast(const unsigned char* src, unsigned char* dst, int img_w, int img_h);
