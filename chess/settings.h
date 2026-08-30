// chess/settings.h — settings.cfg load/save API.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// We call this `settings.h` rather than `config.h` to avoid clashing
// with config.h from GNU Chess when both are in the same include path
// (Stockfish has no public config.h, but GNU Chess does). Otherwise
// the file follows the same key=value parser pattern as
// vncviewer/config.h.

#pragma once

// Compute settings.cfg path from argv[0] and stash it in g_app.
// Call once from main() before load_settings().
void init_settings_path(const char* argv0);

// Read settings.cfg from g_app.config_path, populate g_app fields.
// Missing keys keep their default values. On parse error, warn but
// continue (settings.cfg is a convenience, not a contract).
void load_settings();

// Write g_app fields back to g_app.config_path.
void save_settings();
