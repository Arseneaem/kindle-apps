// chess/app_state.cpp — global AppState definition.
// Copyright (C) 2026  AzaOne
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "app_state.h"

// The one and only AppState. Everything else in the program talks to
// this object directly (see vncviewer/app_state.cpp for the same
// pattern).
AppState g_app;
