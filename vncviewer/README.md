# vncviewer

A VNC client for jailbroken Kindle e-ink devices. Talks to a remote
desktop over RFB, renders the framebuffer through a set of contrast
modes, and pushes the result to the i.MX6 EPDC (electrophoretic
display controller) directly via `/dev/fb0` ioctls — no full-screen
flicker unless the app explicitly asks for a clean refresh.

Tested on a Kindle Paperwhite 3 (PW3, 1072×1448 EPDC) by the author.

## Source layout

```
vncviewer/
├── main.cpp            Entry point: init, signal wiring, GTK main loop.
│                       Trivial — just plumbing.
├── app_state.h/.cpp    One global AppState struct (g_app) holding UI state,
│                       VNC state, settings.
├── config.h/.cpp       Read/write settings.cfg next to the binary; resolve
│                       config path from /proc/self/exe.
├── epdc.h/.cpp         i.MX6 EPDC direct hardware control: MXCFB_SEND_UPDATE
│                       ioctls, waveform modes, throttler. Falls back to
│                       `eips` if the ioctl fails.
├── filters.h/.cpp      Contrast / dithering: Turbo 1-Bit, Atkinson,
│                       Floyd-Steinberg, Bayer 4x4 / 8x8, Halftone, LUT
│                       curves.
├── vnc_client.h/.cpp   libvncclient glue: rfbGetClient + rfbInitClient,
│                       the 16 ms tick, full-frame refresh, graceful
│                       cleanup.
├── ui_renderer.h/.cpp  GTK + Cairo touch UI: floating button, settings
│                       menu modal, expose pipeline, drag handler.
├── kual/
│   ├── config.xml      KUAL extension metadata
│   └── menu.json       KUAL menu entry
└── Makefile            APP_NAME, SRC, PKGS, then include ../Makefile.kindle.inc
```

Each header has a comment listing what it owns and which others it
depends on.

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
