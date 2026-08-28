# Top-level Makefile — dispatches to per-app Makefiles.
#
# Apps live in their own subdirectories, each with a Makefile that
# `include`s Makefile.kindle.inc. This file is just a thin facade that
# lets you run `make` from the repo root and target any app.
#
# Usage from the repo root:
#   make                       # build all apps for the default KINDLE_TARGET
#   make hello-world           # build just hello-world
#   make vncviewer             # build just vncviewer
#   make KINDLE_TARGET=kindlehf hello-world
#   make all-targets           # build all apps × all downloaded targets
#   make setup-all-sdks        # install SDK for every downloaded target
#   make clean                 # clean all apps
#
# Per-app commands (install, info, build-libvncclient, …) still work —
# just `cd <app> && make <target>`.

# Each app is a directory with a Makefile. Add a new app by adding a
# directory and appending its name here.
APPS := hello-world vncviewer

.PHONY: all $(APPS) clean all-targets setup-sdk setup-all-sdks download-toolchain help

# `make` with no arg builds every app.
all: $(APPS)

# Convenience: pass through to the first app's Makefile. setup-sdk is a
# per-toolchain operation (one-time per Kindle target), so the choice of
# app dir doesn't matter — it always operates on .toolchains/<target>/.
setup-sdk:
	@$(MAKE) -C $(firstword $(APPS)) setup-sdk

download-toolchain:
	@$(MAKE) -C $(firstword $(APPS)) download-toolchain

# Per-app targets — re-invoke the sub-Makefile.
$(APPS):
	@echo "==> Building $@"
	@$(MAKE) -C $@

# Build every app × every downloaded Kindle target.
all-targets:
	@for app in $(APPS); do \
	  echo "==> $$app"; \
	  $(MAKE) -C $$app all-targets || exit 1; \
	done

# Install the Kindle SDK for every downloaded target (one-time per target).
setup-all-sdks:
	@for app in $(APPS); do \
	  $(MAKE) -C $$app setup-all-sdks || exit 1; \
	done

# Top-level clean: clean every app's build artifacts. Does not touch
# the toolchain or the SDK.
clean:
	@for app in $(APPS); do \
	  $(MAKE) -C $$app clean; \
	done

help:
	@echo "Kindle apps — top-level Makefile"
	@echo ""
	@echo "Apps: $(APPS)"
	@echo ""
	@echo "Targets:"
	@echo "  make                                Build all apps for KINDLE_TARGET (default: kindlepw2)"
	@echo "  make <app>                          Build one app"
	@echo "  make KINDLE_TARGET=<t> <app>        Build app for a specific Kindle target"
	@echo "  make all-targets                    Build every app × every downloaded target"
	@echo "  make download-toolchain [KINDLE_TARGET=<t>]  Download prebuilt toolchain"
	@echo "  make setup-all-sdks                 Install Kindle SDK for every downloaded target"
	@echo "  make clean                          Clean every app's build artifacts"
	@echo ""
	@echo "For per-app commands (install, info, build-libvncclient, setup-sdk), cd into"
	@echo "the app directory and run 'make help' there."
