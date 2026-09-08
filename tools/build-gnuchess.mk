# build-gnuchess.mk — clone GNU Chess (if not present), cross-compile
# it as a static library (libgnuchess.a) into the Kindle sysroot, and
# install its public headers. Mirrors tools/build-libvncclient.mk.

# --- Paths ----------------------------------------------------------------
GC_DIR        := $(PROJECT_ROOT)/gnuchess

ifeq ($(KINDLE_TARGET),host)
  GC_BUILD_DIR  := $(GC_DIR)/build-host
  GC_LIB        := $(GC_BUILD_DIR)/libgnuchess.a
  GC_INC_DST    := $(GC_BUILD_DIR)/include/gnuchess
else
  GC_BUILD_DIR  := $(GC_DIR)/build-$(KINDLE_TARGET)
  GC_LIB        := $(SYSROOT)/usr/lib/libgnuchess.a
  GC_INC_DST    := $(SYSROOT)/usr/include/gnuchess
endif

# --- GNU Chess source file list ------------------------------------------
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

GC_ADAPTER_SRC := $(GC_DIR)/src/adapter/board.cpp \
                  $(GC_DIR)/src/adapter/fen.cpp \
                  $(GC_DIR)/src/adapter/square.cpp

GC_SRC := $(GC_ENGINE_SRC) $(GC_ADAPTER_SRC)

GC_DEFS := -DNDEBUG -DHAVE_CONFIG_H -DVERSION='"6.2.5e"'
GC_INC  := -I$(GC_DIR)/src -I$(GC_BUILD_DIR)

# --- Default goal ---------------------------------------------------------
.PHONY: build-gnuchess
build-gnuchess: $(GC_LIB)

# --- Local patches -------------------------------------------------------
GC_PATCH_DIR := $(PROJECT_ROOT)/patches
GC_PATCHES   := $(wildcard $(GC_PATCH_DIR)/gnuchess-*.patch)

# --- Clone step -----------------------------------------------------------
$(GC_SRC) $(GC_DIR)/src/engine/search.h:
	@if [ ! -d "$(GC_DIR)/src" ]; then \
		echo "==> GNU Chess: cloning https://github.com/madnight/gnuchess.git"; \
		git clone --depth=1 https://github.com/madnight/gnuchess.git $(GC_DIR); \
	fi

# --- Patch step -----------------------------------------------------------
$(GC_DIR)/.gc_patches_applied: $(GC_DIR)/src/engine/search.h $(GC_PATCHES)
	@if [ -n "$(GC_PATCHES)" ]; then \
		echo "==> GNU Chess: applying $(words $(GC_PATCHES)) local patch(es)"; \
		cd $(GC_DIR) && for p in $(GC_PATCHES); do \
			echo "    - $$p"; \
			git apply --whitespace=nowarn "$$p" || { \
				echo "==> GNU Chess: FAILED to apply $$p"; \
				echo "    Reverting gnuchess/ and re-run for a clean apply."; \
				exit 1; \
			}; \
		done; \
	fi
	@touch $@

# --- Install headers ------------------------------------------------------
$(GC_INC_DST)/search.h: $(GC_DIR)/src/engine/search.h $(GC_DIR)/.gc_patches_applied
ifneq ($(KINDLE_TARGET),host)
	@chmod -R u+w $(SYSROOT) 2>/dev/null || true
endif
	@mkdir -p $(GC_INC_DST)
	@cp $(GC_DIR)/src/engine/*.h $(GC_INC_DST)/ 2>/dev/null || true
	@touch $@

# --- Build + archive ------------------------------------------------------
$(GC_BUILD_DIR)/config.h: $(GC_DIR)/src/engine/search.h $(GC_DIR)/.gc_patches_applied
	@echo "==> GNU Chess: generating config.h via configure"
ifeq ($(KINDLE_TARGET),host)
	@cd $(GC_DIR) && test -f config.h || (autoreconf -i 2>/dev/null && ./configure >/dev/null 2>&1) || true
else
	@cd $(GC_DIR) && test -f config.h || (autoreconf -i 2>/dev/null && ./configure --host=$(KINDLE_TARGET) >/dev/null 2>&1) || true
endif
	@mkdir -p $(GC_BUILD_DIR)
	@cp $(GC_DIR)/config.h $(GC_BUILD_DIR)/config.h 2>/dev/null || true
	@touch $(GC_BUILD_DIR)/config.h

$(GC_BUILD_DIR)/configmake.h: $(GC_BUILD_DIR)/config.h
	@{ echo '/* DO NOT EDIT! GENERATED AUTOMATICALLY! */'; \
	   echo '#define PKGDATADIR "/usr/share/gnuchess"'; \
	 } > $@

# --- Build rules ----------------------------------------------------------
$(GC_BUILD_DIR)/engine/%.o: $(GC_DIR)/src/engine/%.cpp $(GC_INC_DST)/search.h $(GC_BUILD_DIR)/config.h $(GC_BUILD_DIR)/configmake.h $(GC_DIR)/.gc_patches_applied
	@mkdir -p $(dir $@)
	@echo "  CXX   $<"
	@$(CXX) $(ARCH_FLAGS) -O3 -ffast-math -std=c++14 -fPIC -pthread \
		$(GC_DEFS) $(GC_INC) -c $< -o $@

$(GC_BUILD_DIR)/adapter/%.o: $(GC_DIR)/src/adapter/%.cpp $(GC_INC_DST)/search.h $(GC_BUILD_DIR)/config.h $(GC_BUILD_DIR)/configmake.h $(GC_DIR)/.gc_patches_applied
	@mkdir -p $(dir $@)
	@echo "  CXX   $<"
	@$(CXX) $(ARCH_FLAGS) -O3 -ffast-math -std=c++14 -fPIC -pthread \
		$(GC_DEFS) $(GC_INC) -c $< -o $@

GC_OBJS := $(patsubst $(GC_DIR)/src/engine/%.cpp,$(GC_BUILD_DIR)/engine/%.o,$(GC_ENGINE_SRC)) \
           $(patsubst $(GC_DIR)/src/adapter/%.cpp,$(GC_BUILD_DIR)/adapter/%.o,$(GC_ADAPTER_SRC))

$(GC_LIB): $(GC_OBJS)
	@echo "  AR    $@"
	@$(AR) rcs $@ $^
	@echo "==> GNU Chess: $@ ($$(find $(GC_BUILD_DIR) -name '*.o' | wc -l) object files)"

ifneq ($(OBJ),)
$(OBJ): $(GC_LIB) $(GC_INC_DST)/search.h
$(APP_BIN): $(GC_LIB)
endif

.PHONY: clean-gnuchess
clean-gnuchess:
	@rm -rf $(GC_BUILD_DIR)
	@rm -f $(GC_LIB) $(GC_INC_DST)/*.h
	@rm -f $(GC_DIR)/.gc_patches_applied
