# build-gnuchess.mk — clone GNU Chess (if not present), cross-compile
# it as a static library (libgnuchess.a) into the Kindle sysroot, and
# install its public headers. Mirrors tools/build-libvncclient.mk.
#
# Apps that link against GNU Chess (via the engine:: namespace C++ API
# in gnuchess/src/engine/*.h) include this fragment from their Makefile
# *after* Makefile.kindle.inc, so SYSROOT, PREFIX, ARCH_FLAGS, etc.
# are already set. The fragment adds a `build-gnuchess` target and a
# dependency so the static archive is built before linking.
#
# Usage (in an app's Makefile):
#   include ../../Makefile.kindle.inc
#   include ../../tools/build-gnuchess.mk
#
# Then link the .a directly (chess/Makefile pattern):
#   EXTRA_LDFLAGS := $(SYSROOT)/usr/lib/libgnuchess.a -lstdc++ -lm -lpthread
#
# What we link in
# ---------------
# The upstream GNU Chess 6.x source tree has two layers:
#
#   gnuchess/src/
#   ├── frontend/     ← xboard/cutechess adapters (NOT linked)
#   ├── adapter/      ← UCI/xboard protocol layer (mostly NOT linked)
#   │   ├── board.cpp ← board_from_fen()         (linked)
#   │   ├── fen.cpp   ← board_from_fen() impl    (linked)
#   │   ├── main.cpp  ← engine main loop         (NOT linked)
#   │   ├── engine.cpp← adapter-side engine I/O  (NOT linked)
#   │   ├── protocol.cpp ← UCI parser loop      (NOT linked)
#   │   ├── square.cpp← square_init() impl       (linked)
#   │   └── ...       ← more protocol glue       (NOT linked)
#   └── engine/       ← the actual search engine (linked)
#       ├── attack.cpp board.cpp book.cpp eval.cpp hash.cpp list.cpp
#       ├── material.cpp move.cpp move_check.cpp move_do.cpp
#       ├── move_evasion.cpp move_gen.cpp move_legal.cpp
#       ├── option.cpp pawn.cpp piece.cpp posix.cpp posix.h
#       ├── protocol.cpp pst.cpp random.cpp recog.cpp search.cpp
#       ├── search_full.cpp see.cpp sort.cpp square.cpp
#       ├── trans.cpp util.cpp value.cpp vector.cpp
#       └── main.cpp  ← the engine main() (NOT linked)
#
# We only link the `engine/` layer + the two adapter helpers we need
# (board_from_fen and square_init). That gives us a process-internal
# C++ search engine — no fork, no pipe, no UCI loop. The chess app
# calls engine::search() directly from a std::thread.
#
# We DO NOT link:
#   - frontend/*         (xboard / cutechess glue, irrelevant)
#   - adapter/main.cpp   (engine's own main())
#   - adapter/engine.cpp (pipe-based I/O, irrelevant)
#   - adapter/protocol.cpp (UCI/xboard parser loop, irrelevant)
#   - adapter/io.cpp     (pipe I/O, irrelevant)
#   - engine/main.cpp    (the engine's own main())
#
# We DO link:
#   - all of engine/ EXCEPT engine/main.cpp
#     (engine/posix.cpp IS linked — it provides now_real/now_cpu/pipefd
#      symbols that util.cpp and search_full.cpp reference. We don't
#      rely on the signal-handling parts, but the data symbols are
#      needed or the link fails.)
#   - adapter/board.cpp   (board helpers: board_is_legal, etc.)
#   - adapter/fen.cpp     (board_from_fen — FEN → board_t)
#   - adapter/square.cpp  (square_init impl + a few helpers)
#
# Note on licensing: GNU Chess is GPL-3.0-or-later. The chess app is
# already that (see chess/*.cpp SPDX headers), so the resulting binary
# is GPL-3.0-or-later too.

# --- Paths ----------------------------------------------------------------
GC_DIR        := $(PROJECT_ROOT)/gnuchess
GC_BUILD_DIR  := $(GC_DIR)/build-$(KINDLE_TARGET)
GC_LIB        := $(SYSROOT)/usr/lib/libgnuchess.a
GC_INC_DST    := $(SYSROOT)/usr/include/gnuchess

# --- GNU Chess source file list ------------------------------------------
# engine/ layer — the search itself.
GC_ENGINE_SRC := $(GC_DIR)/src/engine/attack.cpp \
                 $(GC_DIR)/src/engine/board.cpp \
                 $(GC_DIR)/src/engine/book.cpp \
                 $(GC_DIR)/src/engine/eval.cpp \
                 $(GC_DIR)/src/engine/fen.cpp \
                 $(GC_DIR)/src/engine/hash.cpp \
                 $(GC_DIR)/src/engine/list.cpp \
                 $(GC_DIR)/src/engine/material.cpp \
                 $(GC_DIR)/src/engine/move.cpp \
                 $(GC_DIR)/src/engine/move_check.cpp \
                 $(GC_DIR)/src/engine/move_do.cpp \
                 $(GC_DIR)/src/engine/move_evasion.cpp \
                 $(GC_DIR)/src/engine/move_gen.cpp \
                 $(GC_DIR)/src/engine/move_legal.cpp \
                 $(GC_DIR)/src/engine/option.cpp \
                 $(GC_DIR)/src/engine/pawn.cpp \
                 $(GC_DIR)/src/engine/piece.cpp \
                 $(GC_DIR)/src/engine/posix.cpp \
                 $(GC_DIR)/src/engine/protocol.cpp \
                 $(GC_DIR)/src/engine/pst.cpp \
                 $(GC_DIR)/src/engine/pv.cpp \
                 $(GC_DIR)/src/engine/random.cpp \
                 $(GC_DIR)/src/engine/recog.cpp \
                 $(GC_DIR)/src/engine/search.cpp \
                 $(GC_DIR)/src/engine/search_full.cpp \
                 $(GC_DIR)/src/engine/see.cpp \
                 $(GC_DIR)/src/engine/sort.cpp \
                 $(GC_DIR)/src/engine/square.cpp \
                 $(GC_DIR)/src/engine/trans.cpp \
                 $(GC_DIR)/src/engine/util.cpp \
                 $(GC_DIR)/src/engine/value.cpp \
                 $(GC_DIR)/src/engine/vector.cpp

# adapter/ layer — only the few helpers we actually call from
# engine_gnuchess.cpp (board_from_fen, square_init, etc.). Everything
# else in adapter/ is xboard/UCI glue we don't need.
GC_ADAPTER_SRC := $(GC_DIR)/src/adapter/board.cpp \
                  $(GC_DIR)/src/adapter/fen.cpp \
                  $(GC_DIR)/src/adapter/square.cpp

GC_SRC := $(GC_ENGINE_SRC) $(GC_ADAPTER_SRC)

# GNU Chess uses pthread internally (trans_alloc, book_open use mutexes
# on some platforms). We pass NDEBUG to drop asserts and HAVE_CONFIG_H
# because the upstream sources #include "config.h" for paths/sizes.
GC_DEFS := -DNDEBUG -DHAVE_CONFIG_H -DVERSION='"6.2.5e"'
GC_INC  := -I$(GC_DIR)/src -I$(GC_BUILD_DIR)

# --- Default goal ---------------------------------------------------------
.PHONY: build-gnuchess
build-gnuchess: $(GC_LIB)

# --- Local patches -------------------------------------------------------
# Upstream GNU Chess sources are cloned unmodified, but we apply a few
# small local patches on top (see patches/gnuchess-*.patch). These are
# the same changes that were used to build the bundled libgnuchess.a
# for the current chess release, frozen so a future `git pull` in
# gnuchess/ (or a re-clone after the snapshot is wiped) doesn't
# silently regress. The patches are idempotent: if all of them have
# already been applied, `git apply` exits 0 without changes.
#
# To regenerate a patch after editing gnuchess/ by hand:
#   cd gnuchess
#   git diff src/path/to/file.cpp > ../patches/gnuchess-…-file.cpp.patch
#   git checkout -- src/path/to/file.cpp     # discard the local change
#   cd .. && make build-gnuchess            # patches re-apply on the fly
GC_PATCH_DIR := $(PROJECT_ROOT)/patches
GC_PATCHES   := $(wildcard $(GC_PATCH_DIR)/gnuchess-*.patch)

# --- Clone step -----------------------------------------------------------
# If gnuchess/ doesn't exist, shallow-clone the upstream repo. We only
# do this once — subsequent builds reuse the checkout. (Same pattern
# as build-libvncclient.mk.)
$(GC_DIR)/src/engine/search.h:
	@echo "==> GNU Chess: cloning https://github.com/bwisniewski/GnuChess.git"
	@cd $(PROJECT_ROOT) && git clone --depth=1 https://github.com/bwisniewski/GnuChess.git gnuchess

# --- Patch step -----------------------------------------------------------
# Apply every patches/gnuchess-*.patch on top of the just-cloned tree.
# Runs only when at least one patch is newer than the last apply (or
# nothing has been applied yet). A `.gc_patches_applied` sentinel in
# gnuchess/ tracks that all patches have been layered in.
$(GC_DIR)/.gc_patches_applied: $(GC_DIR)/src/engine/search.h $(GC_PATCHES)
	@echo "==> GNU Chess: applying $(words $(GC_PATCHES)) local patch(es)"
	@cd $(GC_DIR) && for p in $(GC_PATCHES); do \
		echo "    - $$p"; \
		git apply --whitespace=nowarn "$$p" || { \
			echo "==> GNU Chess: FAILED to apply $$p"; \
			echo "    Reverting gnuchess/ and re-run for a clean apply."; \
			exit 1; \
		}; \
	done
	@touch $@

# --- Install headers ------------------------------------------------------
# The chess app does `#include <gnuchess/search.h>` etc. so we copy the
# public headers from the engine/ layer into the sysroot under
# $(SYSROOT)/usr/include/gnuchess/. The chess app's `-I` then resolves
# `#include <gnuchess/search.h>` correctly. We also bring in colour.h,
# util.h, etc. (no frontend/* / adapter/*).
$(GC_INC_DST)/search.h: $(GC_DIR)/src/engine/search.h
	@chmod -R u+w $(SYSROOT) 2>/dev/null || true
	@mkdir -p $(GC_INC_DST)
	@cp $(GC_DIR)/src/engine/*.h $(GC_INC_DST)/ 2>/dev/null || true
	@touch $@

# --- Build + archive ------------------------------------------------------
# GNU Chess's `engine/` layer ships with autotools (configure +
# Makefile.in), but the actual .cpp files don't need autotools at
# compile time — they just #include "config.h" which is generated
# once by `configure --host=<target>`. We pre-generate config.h in
# gnuchess/ (host-side, doesn't try to cross-compile) and then
# compile the sources directly with the Kindle cross-compiler.
$(GC_BUILD_DIR)/config.h: $(GC_DIR)/src/engine/search.h $(GC_DIR)/.gc_patches_applied
	@echo "==> GNU Chess: generating config.h via configure (host-side)"
	@cd $(GC_DIR) && test -f config.h || (autoreconf -i 2>/dev/null && ./configure --host=$(KINDLE_TARGET) >/dev/null 2>&1) || true
	@mkdir -p $(GC_BUILD_DIR)
	@cp $(GC_DIR)/config.h $(GC_BUILD_DIR)/config.h 2>/dev/null || true
	@touch $(GC_BUILD_DIR)/config.h

# configmake.h is normally generated by src/Makefile (autotools, sees
# `make configmake.h`). It defines PKGDATADIR — the path to the
# data/ dir (book, etc.). We don't ship a book, so this path is
# purely cosmetic. Generate it ourselves before the first .o build.
$(GC_BUILD_DIR)/configmake.h: $(GC_BUILD_DIR)/config.h
	@{ echo '/* DO NOT EDIT! GENERATED AUTOMATICALLY! */'; \
	   echo '#define PKGDATADIR "/usr/share/gnuchess"'; \
	 } > $@

# --- Build rules ----------------------------------------------------------
# We can't use a single stem-pattern rule because the .o files all
# collide on basename (both engine/ and adapter/ have attack.cpp,
# board.cpp, etc.). Two explicit rules preserve the full path.

# 1) engine/ layer — strip the "$(GC_DIR)/src/engine/" prefix to get
#    the bare basename for the .o name.
$(GC_BUILD_DIR)/engine/%.o: $(GC_DIR)/src/engine/%.cpp $(GC_INC_DST)/search.h $(GC_BUILD_DIR)/config.h $(GC_BUILD_DIR)/configmake.h $(GC_DIR)/.gc_patches_applied
	@mkdir -p $(dir $@)
	@echo "  CXX   $<"
	@$(CXX) $(ARCH_FLAGS) -O3 -ffast-math -std=c++14 -fPIC -pthread \
		$(GC_DEFS) $(GC_INC) -c $< -o $@

# 2) adapter/ layer — same trick.
$(GC_BUILD_DIR)/adapter/%.o: $(GC_DIR)/src/adapter/%.cpp $(GC_INC_DST)/search.h $(GC_BUILD_DIR)/config.h $(GC_BUILD_DIR)/configmake.h $(GC_DIR)/.gc_patches_applied
	@mkdir -p $(dir $@)
	@echo "  CXX   $<"
	@$(CXX) $(ARCH_FLAGS) -O3 -ffast-math -std=c++14 -fPIC -pthread \
		$(GC_DEFS) $(GC_INC) -c $< -o $@

# Object list — one .o per source, with subdir under build/.
GC_OBJS := $(patsubst $(GC_DIR)/src/engine/%.cpp,$(GC_BUILD_DIR)/engine/%.o,$(GC_ENGINE_SRC)) \
           $(patsubst $(GC_DIR)/src/adapter/%.cpp,$(GC_BUILD_DIR)/adapter/%.o,$(GC_ADAPTER_SRC))

$(GC_LIB): $(GC_OBJS)
	@echo "  AR    $@"
	@$(AR) rcs $@ $^
	@echo "==> GNU Chess: $@ ($$(find $(GC_BUILD_DIR) -name '*.o' | wc -l) object files)"

# Convenience: a `make clean-gnuchess` rule for the chess app.
.PHONY: clean-gnuchess
clean-gnuchess:
	@rm -rf $(GC_BUILD_DIR)
	@rm -f $(GC_LIB) $(GC_INC_DST)/*.h
	# Forget that patches were applied so the next build re-applies
	# them (in case the source tree was modified by hand in the
	# meantime). The clone itself is preserved — only the sentinel
	# and build artifacts go.
	@rm -f $(GC_DIR)/.gc_patches_applied
