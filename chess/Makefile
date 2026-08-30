# chess/Makefile — build the chess app (links GNU Chess statically).
#
# Usage from the chess/ dir:
#   make                  # build chess-kindlepw2
#   make install          # copy binary to ../dist/chess/
#   make build-gnuchess   # cross-compile libgnuchess.a into the sysroot
#   make clean-gnuchess   # delete the libgnuchess.a, headers, build dir
#   make clean            # delete the app's .o / binary
#
# The Kindle doesn't ship a chess engine, so we statically link the
# GNU Chess engine library (gnuchess/src/engine/*.cpp — no fork/exec,
# no UCI pipe loop). The library is built on first `make` invocation
# by the tools/build-gnuchess.mk fragment.

APP_NAME := chess
# Game module + board + engine + GTK UI (mirrors vncviewer's layout).
SRC      := app_state.cpp board.cpp engine_gnuchess.cpp game.cpp settings.cpp \
            epdc.cpp ui_renderer.cpp gnuchess_stubs.cpp main.cpp
PKGS     := gtk+-2.0

# GNU Chess uses C++14; game/board code does too. No -std= override.
include ../Makefile.kindle.inc
include ../tools/build-gnuchess.mk

# Static archive and system libs MUST follow chess/*.o on the link
# line (one-pass GNU ld: .a is only pulled in when an unresolved
# symbol is already on the line). -L paths go via EXTRA_LDFLAGS.
#
# libstdc++.a (NOT -lstdc++): the sysroot ships libstdc++.so.6
# (dynamic) and libstdc++.a (static) under both sysroot/usr/lib and
# sysroot/lib. We want the static archive because chess uses
# std::thread, std::string, and a handful of other C++ runtime
# symbols that are only in libstdc++.a (koxtoolchain gcc 14.4 split
# std::thread::hardware_concurrency-related code out of the .so for
# size; the dynamic .so does not provide `_M_start_thread` and the
# cxx11 basic_string implementation details). Listing the .a by
# absolute path bypasses the `-l:` resolution that would otherwise
# pick the .so.
#
# libgnuchess.a is placed LAST because it references the same
# C++ runtime symbols that libstdc++.a provides. By putting
# libstdc++.a first, the runtime symbols get pulled into the link
# *before* libgnuchess.a is scanned, so any gnuchess TUs that need
# them (e.g. engine/posix.cpp using std::mutex) link cleanly.
EXTRA_LDFLAGS := -L$(SYSROOT)/usr/lib -L$(SYSROOT)/lib
EXTRA_LIBS    := $(SYSROOT)/lib/libstdc++.a -lm -lpthread -lrt $(SYSROOT)/usr/lib/libgnuchess.a
