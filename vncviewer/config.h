// vncviewer — settings persistence (read/write settings.cfg).
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

void init_config_path(const char* argv0);
void save_settings();
void load_settings();
