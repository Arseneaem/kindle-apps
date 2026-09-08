# build-libvncclient.mk — static libvncclient build.

ifeq ($(KINDLE_TARGET),host)
  VNC_PREFIX := $(PROJECT_ROOT)/.host-prefix
else
  VNC_PREFIX := $(SYSROOT)/usr
endif

.PHONY: build-libvncclient
build-libvncclient:
	@echo "==> Cloning libvncserver"
	@cd $(PROJECT_ROOT) && git clone --depth=1 https://github.com/LibVNC/libvncserver.git 2>/dev/null || true
ifeq ($(KINDLE_TARGET),host)
	@mkdir -p $(VNC_PREFIX)
	@cd $(PROJECT_ROOT)/libvncserver && rm -rf build-host && mkdir build-host && cd build-host && \
		cmake \
		  -DCMAKE_INSTALL_PREFIX=$(VNC_PREFIX) \
		  -DWITH_SDL=OFF -DWITH_GTK=OFF -DWITH_EXAMPLES=OFF -DWITH_TESTS=OFF \
		  -DWITH_SERVER=OFF -DWITH_GCRYPT=OFF -DWITH_FFMPEG=OFF -DWITH_SYSTEMD=OFF \
		  -DWITH_SASL=OFF -DWITH_GNUTLS=OFF -DWITH_OPENSSL=OFF -DWITH_JPEG=OFF -DWITH_PNG=OFF -DWITH_LZO=OFF \
		  -DBUILD_SHARED_LIBS=OFF .. >/dev/null && \
		$(MAKE) -j$$(nproc) >/dev/null && \
		$(MAKE) install >/dev/null
	@echo "==> libvncclient.a installed in $(VNC_PREFIX)/lib"
else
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
endif
