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
#   make chess                 # build just chess (links GNU Chess)
#   make KINDLE_TARGET=kindlehf hello-world
#   make all-targets           # build all apps × all downloaded targets
#   make download-toolchain    # one-time: download koxtoolchain for KINDLE_TARGET
#   make setup-sdk             # one-time: install Kindle SDK into sysroot
#   make setup-all-sdks        # one-time: SDK for every downloaded target
#   make clean                 # clean all apps
#
# Per-app commands (install, info, build-libvncclient, build-gnuchess, …)
# still work — just `cd <app> && make <target>`.

# Each app is a directory with a Makefile. Add a new app by adding a
# directory and appending its name here.
APPS := hello-world vncviewer chess

.PHONY: all $(APPS) clean all-targets help host build-gnuchess-host build-libvncclient-host

# `make` with no arg builds every app. This MUST be defined before the
# toolchain include — otherwise make picks download-toolchain (the first
# target in tools/Makefile.toolchain.inc) as the default goal.
all: $(APPS)

# Host targets (Linux PC dev/testing)
host:
	$(MAKE) chess KINDLE_TARGET=host

build-gnuchess-host:
	$(MAKE) -C chess build-gnuchess KINDLE_TARGET=host

build-libvncclient-host:
	$(MAKE) -C vncviewer build-libvncclient KINDLE_TARGET=host

# Toolchain / SDK plumbing — defined in tools/Makefile.toolchain.inc,
# works directly here (no `make -C` hop into a per-app dir).
include tools/Makefile.toolchain.inc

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
	@echo "  make                                Build all apps for KINDLE_TARGET (default: $(KINDLE_TARGET))"
	@echo "  make host                           Build chess for host (Linux PC)"
	@echo "  make build-gnuchess-host            Build GNU Chess for host"
	@echo "  make build-libvncclient-host        Build libvncclient for host"
	@echo "  make <app>                          Build one app"
	@echo "  make KINDLE_TARGET=<t> <app>        Build app for a specific Kindle target"
	@echo "  make chess                          Build chess (links GNU Chess)"
	@echo "  make all-targets                    Build every app × every downloaded target"
	@echo "  make download-toolchain [KINDLE_TARGET=<t>]  Download prebuilt toolchain"
	@echo "  make setup-sdk         [KINDLE_TARGET=<t>]  Install Kindle SDK into sysroot"
	@echo "  make setup-all-sdks                           Install SDK for every downloaded target"
	@echo "  make clean                          Clean every app's build artifacts"
	@echo ""
	@echo "For per-app commands (install, info, build-libvncclient, build-gnuchess),"
	@echo "cd into the app directory and run 'make help' there."
