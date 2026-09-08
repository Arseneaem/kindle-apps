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

- `libgtk-x11-2.0.so.0`
- `libgdk-x11-2.0.so.0`
- `libpangocairo-1.0.so.0`
- `libatk-1.0.so.0`
- `libgdk_pixbuf-2.0.so.0`
- `libpangoft2-1.0.so.0`
- `libpango-1.0.so.0`
- `libgio-2.0.so.0`
- `libgobject-2.0.so.0`
- `libcairo.so.2`
- `libfontconfig.so.1`
- `libfreetype.so.6`
- `libbz2.so.1.0`
- `libglib-2.0.so.0`
- `libz.so.1`
- `libstdc++.so.6`
- `libm.so.6`
- `libgcc_s.so.1`
- `libpthread.so.0`
- `libc.so.6`
- `ld-linux.so.3`

Run `make info` inside `vncviewer/` to see the actual `readelf -d`
output for your build. If you see `error while loading shared
libraries: libfoo.so.N`, that lib is missing from the firmware — open
an issue.

`libvncclient` is **statically linked** into `vncviewer`, so no extra
`.so` is needed on the device.

## UI

### Floating ☰ button

A draggable 70×70 rounded white button in the top-left corner opens
the settings menu. The button auto-hides after **10 seconds of
inactivity**; any tap on the screen wakes it back up. Drag it to any
corner of the screen and the position is persisted to `settings.cfg`.

### Settings menu

Tap the floating button to open a centered modal box with six rows
(76 px tall, 22 px bold label, 12 px row spacing):

1. **Connect / Connected (Reconnect)** — open or re-open the VNC
   session using the current `host:port` and password.
2. **Mode** — `Fast (A2)` vs `Quality (GC16)`. Fast uses the A2
   partial-update waveform for every frame; Quality forces a full
   GC16 flash per frame (slower but no ghosting).
3. **Contrast** — cycles through the dithering modes defined in
   `filters.h`: Turbo 1-Bit, Light Boost, Dark Boost, Invert,
   Atkinson, Floyd-Steinberg, Bayer 4×4, Bayer 8×8, Halftone,
   Normal.
4. **Rotate** — cycles 90° → 270° → 0° → 180°.
5. **Refresh Screen** — forces a full GC16 e-ink refresh.
6. **Exit** — saves settings and quits.

The ✕ button in the top-right of the menu closes it without changing
anything; tapping outside the box does the same.

## Connecting to a VNC server

Once the binary is on the device and `DISPLAY=:0` is set, launch it
with:

```bash
vncviewer-kindlepw2 [host] [port] [password]
```

`[host]`, `[port]`, and `[password]` are optional CLI args. With no
args, the app uses whatever its settings file says
(`settings.cfg` next to the binary, on first run it falls back to
`127.0.0.1:5900` with an empty password).

CLI args are not persisted — only the values written to `settings.cfg`
survive across runs. The file holds five keys: `rotation`,
`fast_mode`, `contrast_mode`, `btn_ux`, `btn_uy`. To target a
different server permanently, run with CLI args once, then edit
`settings.cfg` by hand (or extend `config.cpp` to persist them).

## Host build (Linux PC / x86_64)

To test contrast filters, dithering algorithms, drag behavior, and RFB protocol interactions on a desktop computer without uploading to a Kindle:

```bash
# 1. Build static libvncclient locally into .host-prefix/ (or use system package)
make build-libvncclient KINDLE_TARGET=host

# 2. Build the viewer
make KINDLE_TARGET=host

# 3. Run against any local or network VNC server
./vncviewer-host 127.0.0.1 5900
```

Or from the repository root:

```bash
make build-libvncclient-host
make -C vncviewer KINDLE_TARGET=host
./vncviewer/vncviewer-host 127.0.0.1 5900
```

On the host:
- E-ink hardware refreshes (`ioctl` and `eips`) are stubbed out as no-ops (`-DHOST_BUILD`), relying on GTK2/X11 to paint frames directly.
- Opens in a centered 700×900 window (`Kindle VNC Viewer (Host Dev)`).
- Default `rotation` is set to `0` (native desktop landscape) rather than the Kindle's 90° orientation.
- `libvncclient.a` compiles into `.host-prefix/` without root privileges, and is automatically picked up via `pkg-config`.
- Allows testing all 10 dithering modes (Turbo 1-Bit, Atkinson, Floyd-Steinberg, Bayer, etc.) and dragging the floating `[ ☰ ]` button with a mouse.

## KUAL packaging

`kual/menu.json` is the dynamic JSON menu used by modern KUAL. It
hard-codes the launch arguments inside the `exec` field — by default
`./vncviewer-kindlepw2 192.168.1.100 5900` (no password). To launch
against a different host, edit `menu.json` and re-run `make kual`.

`make -C vncviewer kual` produces
`vncviewer/dist/vncviewer-kindlepw2.zip` containing `config.xml`,
`menu.json`, and the binary. Copy the unzipped contents into
`/mnt/us/extensions/` on the Kindle.

## License

Source files (`main.cpp`, `app_state.*`, `config.*`, `epdc.*`,
`filters.*`, `vnc_client.*`, `ui_renderer.*`) are released under the
**GNU General Public License v3 or later**. See `LICENSE` at the
repo root for the SPDX header and full terms.
