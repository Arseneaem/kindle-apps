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

# PolyGlot opening book (503 KB, ~31 000 positions). Shipped next to
# the binary so engine::book_open() can find it at extensions/chess/.
BOOK_BIN  := book.bin

# GNU Chess uses C++14; game/board code does too. No -std= override.
include ../Makefile.kindle.inc
include ../tools/build-gnuchess.mk

# Override the generic `kual` target from Makefile.kindle.inc so the
# book ships inside the KUAL .zip alongside the binary. Without this,
# book_open() falls back to the no-book code path on the Kindle and
# GNU Chess plays every opening position from a 1000 ms search instead
# of an instant book reply.
kual: $(APP_BIN)
	@if [ "$(BUILD_KUAL)" != "1" ] && [ "$(BUILD_KUAL)" != "true" ]; then \
	  echo "==> BUILD_KUAL=$(BUILD_KUAL), skipping KUAL packaging"; \
	  exit 0; \
	fi
	@if [ ! -d "$(KUAL_DIR)" ]; then \
	  echo "==> No KUAL payload at $(KUAL_DIR), skipping (set KUAL_DIR=... to override)"; \
	  exit 0; \
	fi
	@echo "==> Packaging KUAL extension into $(KUAL_ZIP)"
	@rm -rf $(KUAL_OUT)
	@mkdir -p $(KUAL_OUT)
	@cp $(KUAL_DIR)/* $(KUAL_OUT)/
	@cp $(APP_BIN) $(KUAL_OUT)/
	@if [ -f "$(BOOK_BIN)" ]; then \
	  cp $(BOOK_BIN) $(KUAL_OUT)/; \
	  echo "==> Bundled opening book: $$(stat -c '%s bytes' $(BOOK_BIN))"; \
	else \
	  echo "==> WARNING: $(BOOK_BIN) not found — KUAL package will lack the opening book"; \
	fi
	@rm -f $(KUAL_ZIP)
	@cd $(KUAL_OUT) && zip -qr $(KUAL_ZIP) .
	@echo "==> Built $(KUAL_ZIP)"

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
ifeq ($(KINDLE_TARGET),host)
  CXXFLAGS      += -I$(GC_BUILD_DIR)/include
  EXTRA_LDFLAGS := -L$(GC_BUILD_DIR)
  EXTRA_LIBS    := $(GC_LIB) -lm -lpthread -lrt
else
  EXTRA_LDFLAGS := -L$(SYSROOT)/usr/lib -L$(SYSROOT)/lib
  EXTRA_LIBS    := $(SYSROOT)/lib/libstdc++.a -lm -lpthread -lrt $(SYSROOT)/usr/lib/libgnuchess.a
endif
