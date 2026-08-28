# Running on a Kindle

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
