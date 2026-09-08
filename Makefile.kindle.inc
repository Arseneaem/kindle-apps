# Makefile.kindle.inc — shared Kindle cross-compilation rules.
#
# Per-app Makefiles include this file. Each app is expected to define:
#   APP_NAME    — output binary name (e.g. "vncviewer")
#   SRC         — list of .cpp sources (e.g. "main.cpp" or "main.cpp foo.cpp")
# Optional:
#   PKGS        — pkg-config packages to link against (e.g. "gtk+-2.0 libvncclient")
#   EXTRA_CFLAGS / EXTRA_LDFLAGS — appended to CXXFLAGS / LDFLAGS
#
# The app's Makefile should look like:
#
#   APP_NAME := myapp
#   SRC      := main.cpp
#   PKGS     := gtk+-2.0
#   include ../../Makefile.kindle.inc
#
# All cross-toolchain knowledge lives here, so adding a new app is just a
# folder with main.cpp + a 3-line Makefile.
#
# koxtoolchain: https://github.com/koreader/koxtoolchain/releases
# Kindle SDK:   https://github.com/KindleModding/kindle-sdk

# --- Configurable defaults ---------------------------------------------------
KINDLE_TARGET ?= kindlepw2
ALL_KINDLE_TARGETS := kindle kindle5 kindlehf kindlepw2

# koxtoolchain release URL pattern (override to pin a different release)
KOXTOOLCHAIN_RELEASE ?= 2026.08
KOXTOOLCHAIN_BASE    ?= https://github.com/koreader/koxtoolchain/releases/download/$(KOXTOOLCHAIN_RELEASE)

# --- Project paths -----------------------------------------------------------
# KINDLE_INC_DIR is the directory of the .inc file — i.e. the repo root.
# We compute it relative to each including Makefile, not $(CURDIR), so
# recursive `make` from a per-app dir still finds the right place.
KINDLE_INC_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
PROJECT_ROOT  := $(KINDLE_INC_DIR)
TOOLCHAINS_DIR ?= $(PROJECT_ROOT)/.toolchains

ifeq ($(KINDLE_TARGET),host)
  PREFIX     :=
  CC         := gcc
  CXX        := g++
  AR         := ar
  RANLIB     := ranlib
  STRIP      := strip
  READELF    := readelf
  SYSROOT    :=
  ARCH_FLAGS := -O2 -g
  OPT_FLAGS  :=
  WARN_FLAGS := -Wall -Wextra
  CXXFLAGS   += -DHOST_BUILD -std=c++14 $(WARN_FLAGS)
  CFLAGS     += -DHOST_BUILD $(WARN_FLAGS)
  LDFLAGS    = $(ARCH_FLAGS) $(EXTRA_LDFLAGS)
  PKG_CONFIG := pkg-config

  # Дозволяємо pkg-config шукати як у системі, так і в локальному .host-prefix
  export PKG_CONFIG_PATH := $(PROJECT_ROOT)/.host-prefix/lib/pkgconfig:$(PROJECT_ROOT)/.host-prefix/lib64/pkgconfig:$(PKG_CONFIG_PATH)

  # Системні бібліотеки через хостовий pkg-config
  ifneq ($(PKGS),)
    PKG_CFLAGS := $(shell PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" $(PKG_CONFIG) --cflags $(PKGS))
    PKG_LIBS   := $(shell PKG_CONFIG_PATH="$(PKG_CONFIG_PATH)" $(PKG_CONFIG) --libs $(PKGS))
    CXXFLAGS   += $(PKG_CFLAGS)
    CFLAGS     += $(PKG_CFLAGS)
    LIBS       += $(PKG_LIBS)
  endif
  APP_BIN    := $(APP_NAME)-host
else
  # --- Toolchain layout --------------------------------------------------------
  # After extracting <target>.tar.zst (with --strip-components=1 to drop the
  # upstream 'x-tools/' prefix), the layout is:
  #   .toolchains/<target>/arm-<target>-linux-gnueabi/
  #   ├── bin/                                  (target compilers: g++, gcc, …)
  #   ├── include/  lib/  share/                (host headers, for KindleTool)
  #   ├── libexec/
  #   └── arm-<target>-linux-gnueabi/
  #       ├── sysroot/                          (TARGET sysroot — what we link against)
  #       ├── include/  lib/                    (target headers and libs)
  #       ├── libexec/  debug-root/  share/
  #       └── bin/  ar, as, ld, …               (host binutils)
  #
  # The OUTER arm-<target>/ is the actual cross-toolchain; the INNER
  # arm-<target>/ is just the target's sysroot + libgcc/libstdc++/libexec +
  # host binutils. gen-sdk.sh computes sysroot = $tc_dir/$tc_target/sysroot
  # (where tc_dir is the outer arm-<target>/), which lands here exactly.
  TC_DIR       := $(TOOLCHAINS_DIR)/$(KINDLE_TARGET)
  TC_BIN_DIR   := $(TC_DIR)/arm-$(KINDLE_TARGET)-linux-gnueabi
  SYSROOT      := $(TC_BIN_DIR)/arm-$(KINDLE_TARGET)-linux-gnueabi/sysroot
  PREFIX       := $(TC_BIN_DIR)/bin/arm-$(KINDLE_TARGET)-linux-gnueabi-

  CC           := $(PREFIX)gcc
  CXX          := $(PREFIX)g++
  AR           := $(PREFIX)ar
  RANLIB       := $(PREFIX)ranlib
  STRIP        := $(PREFIX)strip
  READELF      := $(PREFIX)readelf

  # --- Per-target compiler flags -----------------------------------------------
  # kindlehf uses hardfloat (gnueabihf) — the directory name still has 'gnueabi'
  # in koxtoolchain releases, but the ABI flag differs. Adjust by target.
  ifeq ($(KINDLE_TARGET),kindlehf)
    ARCH_FLAGS := -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=hard
  else
    ARCH_FLAGS := -march=armv7-a -mtune=cortex-a9 -mfpu=neon -mfloat-abi=softfp
  endif

  OPT_FLAGS    := -O3 -ffast-math -fomit-frame-pointer
  WARN_FLAGS   := -Wall -Wextra
  # CXXFLAGS / LDFLAGS use `=` (recursive) instead of `:=` so that
  # EXTRA_CFLAGS / EXTRA_LDFLAGS (set by the including app's Makefile)
  # are captured at use-time, not at include-time. Apps that set
  # EXTRA_* after `include Makefile.kindle.inc` (the natural order for
  # EXTRA_LDFLAGS, since it needs $(SYSROOT) which this file defines)
  # would otherwise get empty flags.
  CXXFLAGS     = $(ARCH_FLAGS) $(OPT_FLAGS) $(WARN_FLAGS) -std=c++14 $(EXTRA_CFLAGS)
  LDFLAGS      = $(ARCH_FLAGS) $(EXTRA_LDFLAGS)

  # --- Sanity check ------------------------------------------------------------
  # Only enforce for goals that actually need a working toolchain. Goals like
  # `download-toolchain` / `setup-sdk` / `setup-all-sdks` / `help` must work
  # before the toolchain exists — sanity-checking them upfront would prevent
  # us from downloading the toolchain in the first place.
  NEED_TC_GOALS := all install info clean $(APP_BIN)
  ifneq ($(filter $(NEED_TC_GOALS),$(MAKECMDGOALS)),)
    ifeq (,$(wildcard $(PREFIX)g++))
      $(error Toolchain not found for target '$(KINDLE_TARGET)'. \
        Run: make download-toolchain KINDLE_TARGET=$(KINDLE_TARGET))
    endif
  endif

  # --- pkg-config environment --------------------------------------------------
  PKG_CONFIG_PATH := $(SYSROOT)/usr/lib/pkgconfig
  PKG_CONFIG_SYSROOT_DIR := $(SYSROOT)
  export PATH := $(TC_BIN_DIR)/bin:$(PATH)
  export PKG_CONFIG_PATH
  export PKG_CONFIG_SYSROOT_DIR

  # --- Optional: gather cflags/libs from PKGS ----------------------------------
  ifneq ($(PKGS),)
    PKG_CFLAGS := $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_PATH) pkg-config --cflags $(PKGS) 2>/dev/null)
    PKG_LIBS   := $(shell PKG_CONFIG_PATH=$(PKG_CONFIG_PATH) pkg-config --libs   $(PKGS) 2>/dev/null | \
                   sed 's/-lvncclient/-Wl,-Bstatic -lvncclient -Wl,-Bdynamic/g; \
                        s/-lvncserver/-Wl,-Bstatic -lvncserver -Wl,-Bdynamic/g')
    ifeq (,$(PKG_LIBS))
      $(warning pkg-config could not resolve [$(PKGS)] in $(SYSROOT). \
        Did you run setup-sdk + build-libvncclient for $(KINDLE_TARGET)?)
    endif
  endif
endif

# --- App-derived names -------------------------------------------------------
# Per-app Makefile sets APP_NAME and SRC before including this file.
# APP_DIR is the directory of the including Makefile.
APP_DIR       := $(abspath $(dir $(firstword $(filter-out $(KINDLE_INC_DIR)/%, $(MAKEFILE_LIST)))))
ifeq ($(APP_DIR),)
  APP_DIR := $(CURDIR)
endif
TARGET        := $(APP_NAME)-$(KINDLE_TARGET)
OBJ           := $(addprefix $(APP_DIR)/,$(SRC:.cpp=.o))
APP_BIN       ?= $(APP_DIR)/$(TARGET)

# --- KUAL packaging (optional) ----------------------------------------------
# If a `kual/` directory exists next to the app sources, we treat it as the
# KUAL extension payload (config.xml + menu.json + binary). Override
# KUAL_DIR in the app's Makefile to point elsewhere, or BUILD_KUAL=0 to
# skip packaging entirely.
KUAL_DIR    ?= $(APP_DIR)/kual
BUILD_KUAL  ?= 1
KUAL_OUT    := $(APP_DIR)/dist/$(APP_NAME)
KUAL_ZIP    := $(APP_DIR)/dist/$(APP_NAME)-$(KINDLE_TARGET).zip

# --- Phony targets common to every app --------------------------------------
.PHONY: all install info clean help all-targets kual

# Toolchain / SDK targets (download-toolchain, setup-sdk, setup-all-sdks)
# live in tools/Makefile.toolchain.inc and are exposed by the top-level
# Makefile. Per-app Makefiles can still get them by `make -C <app>
# download-toolchain` via the same .inc re-included, but the canonical
# invocation is from the repo root.

# --- Build rules ------------------------------------------------------------
# Default goal for a per-app Makefile is the app's binary.
all: $(APP_BIN)

# Generic compile rule
$(APP_DIR)/%.o: $(APP_DIR)/%.cpp
	$(CXX) $(CXXFLAGS) $(PKG_CFLAGS) -c $< -o $@

# Link rule.
#
# $(EXTRA_LDFLAGS) holds compiler/linker options and -L paths that
# must appear BEFORE the objects. $(EXTRA_LIBS) holds static .a
# archives and system -l... libs that must appear AFTER the objects
# (one-pass GNU ld semantics: a .a is only pulled in when an
# unresolved symbol is already on the line). For apps that don't
# need extra libs, both are empty.
$(APP_BIN): $(OBJ)
	$(CXX) $(LDFLAGS) $(CXXFLAGS) $(PKG_CFLAGS) -o $@ $(OBJ) $(PKG_LIBS) $(EXTRA_LIBS)
	$(STRIP) $@

# --- Install binary to repo-root dist/ --------------------------------------
# By default, also build a KUAL .zip if $(KUAL_DIR) exists. Skip with
# `make install BUILD_KUAL=0`.
install: $(APP_BIN) kual
	@mkdir -p $(PROJECT_ROOT)/dist/$(APP_NAME)
	@cp $(APP_BIN) $(PROJECT_ROOT)/dist/$(APP_NAME)/

# --- KUAL package build -----------------------------------------------------
# Layout of the produced .zip (matches KUAL's expected `extensions/vncviewer/`
# directory on the Kindle):
#   vncviewer-kindlepw2.zip
#   └─ vncviewer/
#      ├─ config.xml
#      ├─ menu.json
#      └─ vncviewer-kindlepw2
#
# The user copies the unzipped folder into `extensions/` on the Kindle.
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
	@rm -f $(KUAL_ZIP)
	@cd $(KUAL_OUT) && zip -qr $(KUAL_ZIP) .
	@echo "==> Built $(KUAL_ZIP)"

# --- Inspect built binary ---------------------------------------------------
info: $(APP_BIN)
	@file $(APP_BIN)
	@echo ""
	@echo "Linked libraries (NEEDED):"
	@$(READELF) -d $(APP_BIN) | grep NEEDED || true
	@echo ""
	@echo "Size: $$(stat -c '%s bytes' $(APP_BIN))"

# --- Per-app clean (does not touch the toolchain or the SDK) ---------------
clean:
	rm -f $(APP_BIN) $(OBJ) $(APP_DIR)/$(APP_NAME)-* 2>/dev/null
	rm -rf $(APP_DIR)/dist 2>/dev/null

# --- Toolchain / SDK plumbing (shared across apps) -------------------------

# Recursive helpers — re-invoke with the per-target KINDLE_TARGET set.
# These are meant to be called from the repo root, but also work in per-app dirs.
all-targets:
	@for t in $(ALL_KINDLE_TARGETS); do \
	  if [ -d "$(TOOLCHAINS_DIR)/$$t" ]; then \
	    echo "==> Building $$t"; \
	    $(MAKE) -C $(APP_DIR) KINDLE_TARGET=$$t || exit 1; \
	  else \
	    echo "==> Skipping $$t (no toolchain in $(TOOLCHAINS_DIR))"; \
	  fi; \
	done

# --- Help --------------------------------------------------------------------
help:
	@echo "$(APP_NAME) — per-app Makefile (using Makefile.kindle.inc)"
	@echo ""
	@echo "Build:"
	@echo "  make                          Build for KINDLE_TARGET (default: $(KINDLE_TARGET))"
	@echo "  make KINDLE_TARGET=<t>        Build for target <t>: $(ALL_KINDLE_TARGETS)"
	@echo "  make all-targets              Build for every downloaded target"
	@echo "  make install                  Copy binary to \$$(PROJECT_ROOT)/dist/$(APP_NAME)/"
	@echo "  make kual                     Build KUAL .zip in vncviewer/dist/ (set BUILD_KUAL=0 to skip)"
	@echo "  make info                     Show ELF header & dependencies"
	@echo "  make clean                    Remove build artifacts"
	@echo ""
	@echo "Toolchain / SDK targets live in the top-level Makefile. Run from the"
	@echo "repo root: 'make help' lists them."
