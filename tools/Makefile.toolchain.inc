# Makefile.toolchain.inc — shared Kindle toolchain / SDK plumbing.
#
# Unlike Makefile.kindle.inc, this fragment does NOT depend on APP_NAME,
# APP_DIR, or any per-app variables. It can be included from the repo
# root's Makefile (or from anywhere) to expose:
#
#   make download-toolchain  [KINDLE_TARGET=<t>]
#   make setup-sdk          [KINDLE_TARGET=<t>]
#   make setup-all-sdks
#
# directly, without recursing into a per-app directory.
#
# Usage from the repo-root Makefile:
#
#   include tools/Makefile.toolchain.inc
#
# Then `make download-toolchain` and friends work without a Makefile-C hop.

# --- Configurable defaults (mirrors Makefile.kindle.inc) ---------------------
KINDLE_TARGET ?= kindlepw2
ALL_KINDLE_TARGETS := kindle kindle5 kindlehf kindlepw2

# koxtoolchain release URL pattern (override to pin a different release)
KOXTOOLCHAIN_RELEASE ?= 2026.08
KOXTOOLCHAIN_BASE    ?= https://github.com/koreader/koxtoolchain/releases/download/$(KOXTOOLCHAIN_RELEASE)

# --- Project paths -----------------------------------------------------------
# TOOLCHAIN_INC_DIR is the directory of this .inc file (tools/), so we
# resolve PROJECT_ROOT from there rather than from $(CURDIR) — that way
# recursive make invocations still find the right place.
TOOLCHAIN_INC_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
PROJECT_ROOT     := $(abspath $(TOOLCHAIN_INC_DIR)/..)
TOOLCHAINS_DIR   ?= $(PROJECT_ROOT)/.toolchains

# --- Phony targets -----------------------------------------------------------
.PHONY: download-toolchain setup-sdk setup-all-sdks

# --- download-toolchain ------------------------------------------------------
# Tarballs from koreader/koxtoolchain are rooted at `x-tools/`, and inside
# the outermost arm-<target>/ is a nested arm-<target>/ with the actual
# cross toolchain (bin/, sysroot/, lib/, libexec/, include/, debug-root/)
# plus a sibling bin/include/lib/share for host-headers. After stripping
# the `x-tools/` prefix, the layout is:
#   .toolchains/<target>/arm-<target>/{bin, include, lib, share}     (host)
#   .toolchains/<target>/arm-<target>/arm-<target>/{bin, sysroot, ...} (target)
# gen-sdk.sh expects: tc_dir/<tc_target>/sysroot — i.e. it computes
#   sysroot = .toolchains/<t>/arm-<t>/arm-<t>/sysroot
# matching the target's actual location. We pass the OUTER arm-<target>/
# as tc_dir in setup-kindle-sdk.sh.
download-toolchain:
	@mkdir -p $(TOOLCHAINS_DIR)
	@echo "==> Downloading $(KINDLE_TARGET) toolchain (release $(KOXTOOLCHAIN_RELEASE))"
	@cd $(TOOLCHAINS_DIR) && \
	  wget -q --show-progress -O $(KINDLE_TARGET).tar.zst \
	    $(KOXTOOLCHAIN_BASE)/$(KINDLE_TARGET).tar.zst
	@echo "==> Extracting (stripping the x-tools/ prefix)..."
	@cd $(TOOLCHAINS_DIR) && \
	  mkdir -p $(KINDLE_TARGET) && \
	  tar --zstd -xf $(KINDLE_TARGET).tar.zst --strip-components=1 -C $(KINDLE_TARGET) && \
	  rm $(KINDLE_TARGET).tar.zst
	@echo "==> Extracted to $(TOOLCHAINS_DIR)/$(KINDLE_TARGET)/arm-$(KINDLE_TARGET)-linux-gnueabi/."

# --- setup-sdk ---------------------------------------------------------------
# Install the Kindle SDK into the local toolchain's sysroot. Wraps the
# upstream kindle-sdk/gen-sdk.sh with the local toolchain path, so the
# upstream script stays untouched and pull-friendly.
SETUP_SDK := $(PROJECT_ROOT)/tools/setup-kindle-sdk.sh

setup-sdk:
	@if [ ! -x "$(SETUP_SDK)" ]; then \
	  echo "[!] $(SETUP_SDK) missing — re-clone the repo or chmod +x it."; exit 1; \
	fi
	@if [ ! -d "$(TOOLCHAINS_DIR)/$(KINDLE_TARGET)" ]; then \
	  echo "[!] No toolchain for $(KINDLE_TARGET). Run: make download-toolchain KINDLE_TARGET=$(KINDLE_TARGET)"; exit 1; \
	fi
	@echo "==> Installing Kindle SDK for $(KINDLE_TARGET) into $(TOOLCHAINS_DIR)/$(KINDLE_TARGET)"
	$(SETUP_SDK) $(KINDLE_TARGET)

# --- setup-all-sdks ----------------------------------------------------------
# Install the Kindle SDK for every downloaded target (one-time per target).
setup-all-sdks:
	@for t in $(ALL_KINDLE_TARGETS); do \
	  if [ -d "$(TOOLCHAINS_DIR)/$$t" ]; then \
	    echo "==> Installing SDK for $$t"; \
	    $(MAKE) --no-print-directory -f $(TOOLCHAIN_INC_DIR)/Makefile.toolchain.inc \
	      KINDLE_TARGET=$$t setup-sdk || exit 1; \
	  else \
	    echo "==> Skipping $$t (no toolchain in $(TOOLCHAINS_DIR))"; \
	  fi; \
	done
