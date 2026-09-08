# Kindle Apps — cross-compiled for jailbroken Kindles

Repository for native Kindle applications (target: ARM EABI5, glibc 2.19+).

This project follows the [KindleModding GTK tutorial — Prerequisites](https://kindlemodding.org/kindle-dev/gtk-tutorial/prerequisites.html) workflow, but uses **prebuilt koxtoolchain releases** instead of building the toolchain from source — saves ~30 min per target and produces identical binaries.

Currently shipping:

- [`vncviewer/`](vncviewer/) — VNC viewer with E-ink hardware acceleration.
- [`hello-world/`](hello-world/) — minimal cross-compile smoke test (no external libs).
- [`chess/`](chess/) — chess app with on-device AI (GNU Chess, statically linked) and a bundled PolyGlot opening book.

## Supported hardware

The apps in this repository have only been **physically tested on a
Kindle Paperwhite 3 (PW3)** by the author. PW3 has the i.MX6 EPDC and
reports a framebuffer of 1072×1448 in the default rotation.

Other Kindle models in the `kindlepw2` cross-target family (PW2, PW3)
should work identically — they share the same SoC and EPDC driver. The
toolchain *can* also produce binaries for older targets (`kindle`,
`kindle5`, `kindlehf`), but **they are not part of my daily use and have
not been smoke-tested on real hardware**. If you try one of those, expect
to do a bit of EPDC / waveform tuning.

If you have a different Kindle and the apps work (or don't), please open
an issue — keeping a list of confirmed-working devices makes the project
more useful.

## Layout

```
.
├── README.md                    ← you are here
├── Makefile                     ← top-level: `make`, `make <app>`, `make all-targets`, …
├── Makefile.kindle.inc          ← shared cross-compile rules (included by every app)
├── .toolchains/                 ← one prebuilt toolchain per Kindle target
│   ├── kindle/                  (Kindle 2 / DX / DXg / 3)
│   ├── kindle5/                 (Kindle 4 / Touch / PW1)
│   ├── kindlehf/                (any Kindle on FW >= 5.16.3)
│   └── kindlepw2/               (PW2 / PW3 / … on FW < 5.16.3)
├── .host-prefix/                ← local prefix for host libraries (libvncclient.a)
├── kindle-sdk/                  ← Kindle SDK submodule (upstream, unmodified)
├── libvncserver/                ← cloned on demand by build-libvncclient.mk
├── gnuchess/                    ← cloned on demand by build-gnuchess.mk
├── patches/                     ← frozen local diffs applied on top of cloned engines
│   └── gnuchess-*.patch         (e.g. config.h.in, board.cpp)
 ├── tools/
 │   ├── Makefile.toolchain.inc  ← top-level convenience targets (download-toolchain,
 │   │                              setup-sdk, setup-all-sdks)
 │   ├── setup-kindle-sdk.sh     ← wrapper around gen-sdk.sh — injects local toolchain path
 │   ├── build-libvncclient.mk   ← fragment apps include when they need libvncclient.a
 │   └── build-gnuchess.mk       ← fragment for building libgnuchess.a (clones + patches source on first run)
└── <app>/                       ← one folder per app
    ├── main.cpp
    ├── Makefile                 ← 3 lines: APP_NAME, SRC, optional PKGS, then include ../Makefile.kindle.inc
    ├── README.md                ← per-app on-device notes (NEEDED libs, launch args)
    └── <app>-<target>           (build output)
```

Each app's `README.md` covers the runtime side: which firmware
libraries the binary expects, how to launch it on the device, and any
app-specific arguments. The root README is about building the project;
the per-app READMEs are about running the resulting binary.

- [`vncviewer/README.md`](vncviewer/README.md) — VNC client: dynamic-linked deps + `vncviewer-kindlepw2 [host] [port] [password]`.
- [`hello-world/README.md`](hello-world/README.md) — minimal smoke test: dynamic-linked deps + `hello-world-kindlepw2 [name]`.
- [`chess/README.md`](chess/README.md) — chess app: game modes (PvE / EvE / PvP) against GNU Chess.

## Toolchain & SDK overview

Each Kindle generation needs **two** pieces to build a binary that runs on it:

1. **A cross-toolchain** (`arm-<target>-linux-gnueabi-g++`) — bundled as prebuilt tarballs from [koreader/koxtoolchain](https://github.com/koreader/koxtoolchain/releases).
2. **The Kindle SDK sysroot** — extracted from the device's official firmware image. Provides headers (`gtk+-2.0`, X11, glib, …) and a matching glibc so the linker produces binaries compatible with the Kindle's userspace.

The prebuilt toolchain ships only the compiler/binutils/glibc-headers. The GTK/X11 headers come from `kindle-sdk` (a git submodule) and must be installed **once per target** by mounting the Kindle firmware image.

`kindle-sdk/` is pulled from upstream as a submodule — no patching, no forks. To update: `git submodule update --remote`.

## One-time setup

> For the full original walkthrough, see [kindlemodding.org/kindle-dev/gtk-tutorial/prerequisites.html](https://kindlemodding.org/kindle-dev/gtk-tutorial/prerequisites.html). What follows is the streamlined version that swaps the 30-minute `koxtoolchain` source build for the prebuilt release.

### 1. Clone with submodules

```bash
git clone --recurse-submodules https://github.com/AzaOne/kindle-apps.git
cd kindle-apps
```

If you already cloned without `--recurse-submodules`:

```bash
git submodule update --init --recursive
```

### 2. Download prebuilt toolchain(s)

Each target is ~100 MB compressed, ~420 MB extracted. Choose what you need:

```bash
make download-toolchain KINDLE_TARGET=kindlepw2
make download-toolchain KINDLE_TARGET=kindlehf
make download-toolchain KINDLE_TARGET=kindle5
make download-toolchain KINDLE_TARGET=kindle
```

> Override the koxtoolchain release by setting `KOXTOOLCHAIN_RELEASE=<tag>` (default: latest). The exact tarball URL is built from `https://github.com/koreader/koxtoolchain/releases/download/<tag>/<target>.tar.zst`.

Toolchains land in `.toolchains/<target>/` — fully inside the repo, no `$HOME/x-tools` leakage.

### 3. Install the Kindle SDK for each target

The SDK fetches the official Kindle firmware for the target, mounts it, and copies its `usr/include` and `usr/lib` into the local toolchain's sysroot. This step needs `sudo` (mount + chown).

```bash
make setup-sdk KINDLE_TARGET=kindlepw2
make setup-sdk KINDLE_TARGET=kindlehf
# … repeat per target
```

`make setup-sdk` calls `tools/setup-kindle-sdk.sh`, which wraps the upstream `kindle-sdk/gen-sdk.sh` and passes it the local toolchain path. The upstream script is **unmodified** — `git submodule update` always works cleanly.

After each run, the script prints the path to `meson-crosscompile.txt` — that's a sanity check that the sysroot is in place.

To set up every downloaded target in one shot, use the convenience
target:

```bash
make setup-all-sdks   # setup-sdk for each KINDLE_TARGET that already has a toolchain
```

### 4. Build static `libvncclient` into each sysroot (one-time per target, only for `vncviewer`)

The Kindle firmware doesn't ship a `libvncclient.so`, so `vncviewer` links it in statically. The library has to be cross-compiled **into the right sysroot** for each target.

```bash
cd vncviewer
make build-libvncclient KINDLE_TARGET=kindlepw2
make build-libvncclient KINDLE_TARGET=kindlehf
# … repeat per target you use
```

This downloads `libvncserver` into `../libvncserver/`, configures it via CMake against the target's cross-compiler, and installs `libvncclient.a` into the sysroot. SSL/TLS, gcrypt, systemd, GTK, SDL, FFmpeg are all disabled — none are on the Kindle.

### 5. Build GNU Chess (only for `chess`)

`chess/` statically links **GNU Chess**. The Kindle firmware doesn't ship it, so `libgnuchess.a` has to be cross-compiled into each target's sysroot.

The build fragment clones the engine source on the first run (same pattern as `build-libvncclient.mk`), so you don't have to do anything manually:

```bash
cd chess
make build-gnuchess  KINDLE_TARGET=kindlepw2
# … repeat per target you use
```

What `build-gnuchess` does, in order:

1. **Clones** GNU Chess shallow into `../gnuchess/` (skipped if the tree is already there). The clone is plain upstream — no forks, no patches in the source.
2. **Applies local patches** from `patches/gnuchess-*.patch` on top of the clone. A `.gc_patches_applied` sentinel inside `gnuchess/` tracks that the patch set has been layered in, so re-runs are no-ops. The patches are idempotent (`git apply` with no fuzz).
3. **Generates** `config.h` by running `./configure --host=<target>` (host-side, no cross-compile yet).
4. **Cross-compiles** the `engine/` layer + the three `adapter/` helpers we need (no UCI/xboard glue) with the Kindle cross-toolchain.
5. **Archives** everything into `libgnuchess.a` and installs it under `$(SYSROOT)/usr/lib/`, with public headers in `$(SYSROOT)/usr/include/gnuchess/`.

**Adding a new local patch** to GNU Chess:

```bash
cd gnuchess
# … edit files …
git diff src/path/to/file.cpp > ../patches/gnuchess-…-file.cpp.patch
git checkout -- src/path/to/file.cpp     # discard the local change
cd ..
make -C chess clean-gnuchess            # so the next build re-applies
make -C chess build-gnuchess            # patches re-apply on the fly
```

This way the upstream clone stays clean and reproducible — every local change is a versioned, reviewable diff in `patches/`.

## Building an app

From the repo root:

```bash
make                          # build every app for KINDLE_TARGET (default: kindlepw2)
make hello-world              # build just one app
make vncviewer KINDLE_TARGET=kindlehf
make chess                    # build chess
make all-targets              # build every app × every downloaded target
make clean                    # clean every app
make help                     # full list of targets
```

Or from inside an app directory:

```bash
cd vncviewer
make                          # builds for the default target (kindlepw2)
make KINDLE_TARGET=kindlehf
make all-targets
make install                  # copies binary to ../dist/<app>/
make info                     # shows ELF header + NEEDED libs + size
make clean
make help
```

Output binary is named `<app>-<target>` (e.g. `vncviewer-kindlepw2`, `hello-world-kindlepw2`, `chess-kindlepw2`, or `<app>-host` for host builds) so you can build all targets side by side without overwriting each other.

### Host build (Linux PC / x86_64 development)

To iterate on UI design, test dithering algorithms, or debug the chess engine on a PC without uploading to a Kindle device every time, you can build and run applications natively on your Linux host:

```bash
# Prerequisites (Debian / Ubuntu / Linux Mint)
sudo apt install build-essential libgtk2.0-dev libpango1.0-dev libcairo2-dev pkg-config

# Prerequisites (Arch Linux)
sudo pacman -S gtk2 pango cairo pkgconf

# Prerequisites (Fedora)
sudo dnf install gtk2-devel pango-devel cairo-devel
```

- **GNU Chess (`chess`)**:
  ```bash
  make build-gnuchess-host   # builds gnuchess/build-host/libgnuchess.a via host g++
  make host                  # compiles chess/chess-host
  ./chess/chess-host
  ```
  Runs in a centered 600×850 window with EPDC hardware refresh calls stubbed out as no-ops, instantly loading `./chess/book.bin`.

- **VNC Viewer (`vncviewer`)**:
  ```bash
  make build-libvncclient-host  # compiles static libvncclient into .host-prefix/ without sudo
  make -C vncviewer KINDLE_TARGET=host
  ./vncviewer/vncviewer-host 127.0.0.1 5900
  ```
  Runs in a 700×900 window with `rotation = 0` (native desktop landscape), allowing full mouse interaction with the floating `[ ☰ ]` button, menu, and contrast modes.

### Adding a new app

1. `mkdir my-app && cd my-app`
2. Write `main.cpp`.
3. Create a 3-line `Makefile`:
   ```make
   APP_NAME := my-app
   SRC      := main.cpp
   PKGS     := gtk+-2.0    # omit if no external libs
   include ../Makefile.kindle.inc
   ```
4. Add `my-app` to the `APPS` list in the top-level `Makefile`.

That's it — the shared `.inc` gives you `download-toolchain`, `setup-sdk`, `all-targets`, `install`, `info`, `clean`, `help` for free. If you need libvncclient, also `include ../tools/build-libvncclient.mk`. For chess, also `include ../tools/build-gnuchess.mk` (it pulls in `patches/gnuchess-*.patch` automatically).

## Running on a Kindle

Copy the binary to the device over USB / scp / KUAL helper:

```bash
scp vncviewer/vncviewer-kindlepw2 root@kindle:/mnt/us/extensions/vncviewer/
```

Then on the Kindle (in a shell with `DISPLAY=:0` set, e.g. via KUAL or an SSH session into the framework):

```bash
chmod +x /mnt/us/extensions/vncviewer/vncviewer-kindlepw2
/mnt/us/extensions/vncviewer/vncviewer-kindlepw2 [host] [port] [password]
```

The binary uses dynamic linking against libraries that are part of the Kindle firmware (`libgtk-x11-2.0`, `libgdk-x11-2.0`, `libpango`, `libcairo`, `libfontconfig`, `libfreetype`, `libbz2`, `libglib-2.0`, `libz`, `libstdc++`, `libgcc_s`, `libc`, `libm`, `libpthread`). If you see `error while loading shared libraries: libfoo.so.N`, that lib is missing from the firmware — open an issue.

`libvncclient` is **statically linked** into `vncviewer`, so no extra `.so` is needed on the device.

## What works on which target

| Target | Devices | glibc | x11? | GTK2? | Notes |
|---|---|---|---|---|---|
| `host`      | Linux PC (x86_64 desktop)    | host    | yes | yes | **Dev target.** No-op EPDC, windowed mode. |
| `kindle`    | Kindle 2 / DX / DXg / 3     | old     | no | no  | Not currently used by `vncviewer`. |
| `kindle5`   | Kindle 4 / Touch / PW1       | 2.5     | limited | yes | Old kernel, soft-float. |
| `kindlehf`  | Anything on FW ≥ 5.16.3      | newer   | yes | yes | Hard-float ABI (`-mfloat-abi=hard`). |
| `kindlepw2` | PW2 and newer on FW < 5.16.3 | 2.19    | yes | yes | **Default.** Soft-float ABI, best-tested. |

## Packaging as a KUAL extension

[Kindle Unified Application Launcher](https://www.mobileread.com/forums/showthread.php?t=225030) (KUAL) is the de-facto home for Kindle hacks. Each app lives under `extensions/<name>/` on the Kindle and ships as a `.zip` containing `config.xml`, `menu.json`, and the binary.

If an app folder has a `kual/` subdirectory, the shared `Makefile.kindle.inc` will auto-package it:

```
vncviewer/
├── main.cpp
├── Makefile
├── kual/             ← KUAL payload
│   ├── config.xml
│   └── menu.json
└── dist/             ← generated
    ├── vncviewer/    ← staged KUAL folder
    │   ├── config.xml
    │   ├── menu.json
    │   └── vncviewer-kindlepw2
    └── vncviewer-kindlepw2.zip
```

`config.xml` and `menu.json` are byte-for-byte the files KUAL expects — see the [KUAL documentation](https://www.mobileread.com/forums/showthread.php?t=225030) for the full schema. `menu.json` is the dynamic, JSON-based menu introduced in modern KUAL.

Apps can override the generic `kual` target to ship extra files.
`chess/` does this: the bundled PolyGlot opening book (`book.bin`,
~503 KB, ~31 000 positions) is copied into `dist/chess/` next to the
binary so the engine can load it via `./book.bin` on first move. Without
it the engine falls back to a normal search — slower but functional.

To build just the package:

```sh
cd vncviewer
make kual
# → dist/vncviewer-kindlepw2.zip
```

Or as part of the usual install step:

```sh
make install          # builds the binary + the KUAL .zip into ./dist/
```

Skip the package with `BUILD_KUAL=0`:

```sh
make install BUILD_KUAL=0
# or
make kual BUILD_KUAL=0
```

To override where the KUAL payload lives (e.g. if you want to share one
between multiple apps), set `KUAL_DIR` in the app's Makefile:

```makefile
KUAL_DIR := ../shared/kual-payload
```

To install on the Kindle, copy the contents of `dist/vncviewer/` (i.e. the unzipped folder) into `/mnt/us/extensions/` on the device. KUAL picks it up after a rescan.

## Troubleshooting

**`error: toolchain not found for target 'X'`** — run `make download-toolchain KINDLE_TARGET=X` first.

**`pkg-config couldn't find gtk+-2.0/libvncclient`** — you ran `setup-sdk` or `build-libvncclient` in the wrong order, or for the wrong target. Both need to be re-run for each target after download.

**Linker errors like `cannot find -lbz2`** after moving the repo — pkg-config `.pc` files and symlinks inside `.toolchains/<target>/` may have hardcoded the old absolute path. Re-run:

```bash
cd .toolchains
find . -type l -lname '*/<old-absolute-path>/*' -exec sh -c \
  't=$(readlink "$1"); ln -sf "$(echo "$t" | sed "s|<old-absolute-path>|<new-absolute-path>|g")" "$1"' _ {} \;
find . -type f -name '*.pc' -exec sed -i "s|<old-absolute-path>|<new-absolute-path>|g" {} +
```

**Binary runs but Kindle shows garbage** — check `make info` shows the right interpreter (`/lib/ld-linux.so.3` for kindlepw2/kindle5/kindle, `/lib/ld-linux-armhf.so.3` for kindlehf). If you built with the wrong `KINDLE_TARGET`, the binary won't load.

**Toolchain binaries still leak to `$HOME/x-tools`** — you ran an older `gen-sdk.sh` from before this refactor. Use `make setup-sdk`, which routes through the wrapper. Re-running it with the toolchain already in `.toolchains/` is safe and idempotent.

## License

Application code (`vncviewer/`, `chess/`, `hello-world/`, build tooling)
is released under the **GNU General Public License v3 or later**. See
[`LICENSE`](LICENSE) for the SPDX header and full terms. See
[`AUTHORS.md`](AUTHORS.md) for the list of contributors.

Prebuilt koxtoolchain binaries are © KOReader contributors, distributed
under their own terms. The `kindle-sdk/` submodule is © its upstream
authors and follows whatever license they ship. The `libvncserver/` and `gnuchess/` source trees are cloned on demand by
the build fragments; they are © their respective upstream authors and
follow their own licenses (GNU Chess is GPL-3.0-or-later; see
[`AUTHORS.md`](AUTHORS.md) for details).
