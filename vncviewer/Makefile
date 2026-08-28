# VNC viewer for Kindle (E-ink / EPDC).
# All cross-compilation knowledge lives in ../Makefile.kindle.inc.
# This file is intentionally tiny: app name, source list, and what to link.
#
# Sources are split across a few focused modules — see main.cpp for a
# comment listing each file and what it does.
#
# Static: libvncclient (built into the sysroot once per target by
# `make build-libvncclient`).
# Dynamic (already on Kindle firmware): gtk+-2.0, glib, pango, cairo,
# freetype, fontconfig, zlib, bz2.

APP_NAME := vncviewer
SRC      := main.cpp \
           app_state.cpp \
           config.cpp \
           epdc.cpp \
           filters.cpp \
           vnc_client.cpp \
           ui_renderer.cpp
PKGS     := gtk+-2.0 libvncclient

include ../Makefile.kindle.inc
include ../tools/build-libvncclient.mk
