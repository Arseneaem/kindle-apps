# build-libvncclient.mk — one-time static libvncclient build for a Kindle sysroot.
#
# Apps that link against libvncclient include this fragment from their
# Makefile *after* Makefile.kindle.inc (so SYSROOT, PREFIX, etc. are set).
# It adds a `build-libvncclient` target and a dep so the static library
# is built before linking.
#
# Usage (in an app's Makefile):
#   include ../../Makefile.kindle.inc
#   include ../../tools/build-libvncclient.mk
#
# The static lib is produced once per KINDLE_TARGET, then cached in the
# sysroot. The user's Makefile's PKGS must include "libvncclient" (the
# .inc handles the -Bstatic/-Bdynamic rewrite).

.PHONY: build-libvncclient
build-libvncclient:
	@echo "==> Cloning libvncserver"
	@cd $(PROJECT_ROOT) && git clone --depth=1 https://github.com/LibVNC/libvncserver.git 2>/dev/null || true
	@mkdir -p $(SYSROOT)/usr/lib/pkgconfig
	@chmod -R u+w $(SYSROOT)
	@cd $(PROJECT_ROOT)/libvncserver && rm -rf build && mkdir build && cd build && \
		cmake \
		  -DCMAKE_SYSTEM_NAME=Linux \
		  -DCMAKE_C_COMPILER=$(PREFIX)gcc \
		  -DCMAKE_CXX_COMPILER=$(PREFIX)g++ \
		  -DCMAKE_INSTALL_PREFIX=$(SYSROOT)/usr \
		  -DCMAKE_FIND_ROOT_PATH=$(SYSROOT) \
		  -DCMAKE_FIND_ROOT_PATH_MODE_PROGRAM=NEVER \
		  -DCMAKE_FIND_ROOT_PATH_MODE_LIBRARY=ONLY \
		  -DCMAKE_FIND_ROOT_PATH_MODE_INCLUDE=ONLY \
		  -DWITH_SDL=OFF -DWITH_GTK=OFF -DWITH_EXAMPLES=OFF -DWITH_TESTS=OFF \
		  -DWITH_SERVER=OFF -DWITH_GCRYPT=OFF -DWITH_FFMPEG=OFF -DWITH_SYSTEMD=OFF \
		  -DBUILD_SHARED_LIBS=OFF .. >/dev/null && \
		$(MAKE) -j$$(nproc) >/dev/null && \
		$(MAKE) install >/dev/null
	@echo "==> libvncclient.a installed in $(SYSROOT)/usr/lib"
