# vncviewer

A VNC client for jailbroken Kindle e-ink devices. Talks to a remote
desktop over RFB, renders the framebuffer through a set of contrast
modes, and pushes the result to the i.MX6 EPDC (electrophoretic
display controller) directly via `/dev/fb0` ioctls — no full-screen
flicker unless the app explicitly asks for a clean refresh.

Tested on a Kindle Paperwhite 3 (PW3, 1072×1448 EPDC) by the author.

## Layout

```
vncviewer/
├── main.cpp                ← entry point: init, signal wiring, GTK main loop
├── app_state.h             ← global AppState struct (g_app) declaration
├── app_state.cpp           ← g_app definition
├── config.h                ← settings.cfg API
├── config.cpp              ← settings.cfg load/save + path resolution
├── epdc.h                  ← i.MX6 EPDC API
├── epdc.cpp                ← MXCFB_SEND_UPDATE ioctl + waveform throttler
├── filters.h               ← contrast / dithering API
├── filters.cpp             ← Turbo 1-Bit, Atkinson, Floyd-Steinberg, Bayer, Halftone, LUT
├── vnc_client.h            ← libvncclient glue API
├── vnc_client.cpp          ← rfbGetClient + tick + graceful cleanup
├── ui_renderer.h           ← GTK / Cairo UI API
├── ui_renderer.cpp         ← floating button, settings menu, expose, drag
├── kual/                   ← KUAL extension payload
│   ├── config.xml
│   └── menu.json
└── Makefile                ← APP_NAME, SRC, PKGS, then include ../Makefile.kindle.inc
```

Each header has a comment listing what it owns and which others it
depends on. `main.cpp` is intentionally tiny — just the entry point.

## Running on a Kindle

The binary is dynamically linked against libraries that are part of the
Kindle firmware:

- `libgtk-x11-2.0`
- `libgdk-x11-2.0`
- `libpango`
- `libcairo`
- `libfontconfig`
- `libfreetype`
- `libbz2`
- `libglib-2.0`
- `libz`
- `libstdc++`
- `libgcc_s`
- `libc`
- `libm`
- `libpthread`

If you see `error while loading shared libraries: libfoo.so.N`, that
lib is missing from the firmware — open an issue.

`libvncclient` is **statically linked** into `vncviewer`, so no extra
`.so` is needed on the device.

## Connecting to a VNC server

Once the binary is on the device and `DISPLAY=:0` is set, launch it
with:

```bash
vncviewer-kindlepw2 [host] [port] [password]
```

`[host]`, `[port]`, and `[password]` are optional CLI args. With no
args, the app uses whatever its settings file says
(`settings.cfg` next to the binary, on first run it falls back to
`127.0.0.1:5900`).
