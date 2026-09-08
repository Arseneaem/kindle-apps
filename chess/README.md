# chess

A GNU Chess frontend for jailbroken Kindle e-ink devices. Runs the
[GnuChess 6.x](https://github.com/madnight/gnuchess) search engine
in-process (no fork, no UCI pipe) and renders the board with GTK 2 +
Cairo through a custom UI. Partial updates are pushed to the i.MX6
EPDC directly via `/dev/fb0` ioctls; the e-ink display only flickers
on a full refresh (every ~60 partial updates, or after a board move).

Tested on a Kindle Paperwhite 3 (PW3, 1072×1448 EPDC) by the author.

## Layout

```
chess/
├── main.cpp                ← entry point: init, signal wiring, GTK main loop
├── app_state.h             ← global AppState struct (g_app) declaration
├── app_state.cpp           ← g_app definition
├── board.h / .cpp          ← Board / Move / Square — pure C++ game model
├── engine.h                ← Engine interface (one impl: GnuchessEngine)
├── engine_gnuchess.cpp     ← gnuchess engine driver, runs in std::thread
├── game.h / .cpp           ← game controller: turns, history, mode logic
├── settings.h / .cpp       ← settings.cfg load/save + path resolution
├── epdc.h / .cpp           ← i.MX6 EPDC API (mirrors vncviewer)
├── ui_renderer.h / .cpp    ← GTK / Cairo UI: 8x8 board, status bar,
│                              bottom quick-access toolbar (Undo, Hint,
│                              Play, Flip, New, Menu), settings overlay
├── gnuchess_stubs.cpp      ← linker stubs for engine/main.cpp symbols
│                              (pipe FDs, sized delete) we don't link
├── kual/                   ← KUAL extension payload
│   ├── config.xml
│   └── menu.json
└── Makefile                ← APP_NAME, SRC, PKGS, then include ../Makefile.kindle.inc
```

Each header has a comment listing what it owns and which others it
depends on. `main.cpp` is intentionally tiny — just the entry point.

## Quick-access toolbar

The bottom of the screen has a static toolbar (drawn by
`draw_toolbar()` in `ui_renderer.cpp`) with six text-labeled buttons:

- **Undo** — in PvE, rolls back both the engine's last move and the
  human's preceding move; in PvP, rolls back a single half-move.
  Resyncs the engine's FEN.
- **Hint** — highlights the engine's suggested move with a dashed
  frame on the from- and to-squares.
- **Play** — if the engine is thinking, sends UCI `stop` so it
  returns its best move now; if it's the human's turn, asks the
  engine to play for the current side.
- **Flip** — toggles `human_side` so the board view flips.
- **New** — resets the board to the starting position and clears
  the move history.
- **Menu** — opens the settings overlay (mode, side, skill, think
  time, exit).

The toolbar replaces an earlier floating menu button that was
sensitive to finger micro-tremor on the e-ink touchscreen.

## Engine: GNU Chess, statically linked

`gnuchess/src/engine/*.cpp` is compiled directly into
`$(SYSROOT)/usr/lib/libgnuchess.a` by `../tools/build-gnuchess.mk`,
and linked into `chess-kindlepw2` after `chess/*.o`. The engine runs
in a `std::thread` driven by a 50 ms GTK timeout (`on_game_tick` →
`game_tick`), so the GTK main loop never blocks. The chess app talks
to the engine via the public `engine::` C++ namespace (search,
trans_alloc, square_init, board_from_fen, …) — no fork, no UCI pipe.

## Opening book (PolyGlot)

A ~503 KB PolyGlot-format opening book (`book.bin`, ~31 000 positions)
ships next to the binary and inside the KUAL .zip. The engine probes
the book first; on a hit it replies instantly without burning the
think_ms budget, which is what makes the first 8–10 plies feel snappy
on the Kindle. The book path is resolved in this order
(`engine_gnuchess.cpp`): `./book.bin`, then the binary's own
directory, then a couple of KUAL layouts. Missing book is not fatal —
`book_open()` leaves `BookFile=NULL` and the engine falls through to
a normal `go(N)` search.

`gnuchess_stubs.cpp` provides the two symbols (`pipefd_a2e*`,
`operator delete(void*, std::size_t)`) that the archive still
references but we deliberately don't link. They are stubbed because:

- `engine/main.cpp` is **not** linked (it has its own `int main()`),
  but the data symbols it would have defined are still referenced
  by `engine/posix.cpp` and `engine/protocol.cpp`. We don't actually
  use the pipe-based I/O paths (`engine_gnuchess.cpp` drives the
  engine directly via `engine::search()`), so the stubs are
  dereference-never, link-satisfying.
- `operator delete(void*, std::size_t)` is the C++14 sized
  deallocation ABI. gcc 14.4 emits a call to it from `chess/*.o`; we
  provide a one-line forwarder to the unsized operator so the link
  is independent of libstdc++'s exact symbol set.

## Build

From the repo root:

```bash
make build-gnuchess   # one-time: clone + patch + cross-compile libgnuchess.a
make chess            # build chess-kindlepw2
```

The `build-gnuchess` step shallow-clones the upstream GNU Chess repo
into `../gnuchess/` and then automatically applies every
`../patches/gnuchess-*.patch` on top. The patches hold a small set of
local fixes that are needed to build the engine against the Kindle
sysroot; upstream is not modified in place, the patch set in
`patches/` is the source of truth. A `.gc_patches_applied` sentinel
inside the cloned tree makes re-runs no-ops. See the root `README.md`
for how to add a new patch or update to a newer upstream.

From the chess/ directory:

```bash
make            # build
make install    # copy binary to ../dist/chess/
make clean      # delete .o / binary
make info       # show size, NEEDED libs, symbols
make kual       # build ../dist/chess-kindlepw2.zip (KUAL extension)
make clean-gnuchess   # delete libgnuchess.a, headers, build dir
```

The Kindle doesn't ship a chess engine, so the static link is
mandatory.

### Host build (Linux PC / x86_64)

For UI development and engine testing on the desktop without uploading to the Kindle:

```bash
make build-gnuchess KINDLE_TARGET=host   # builds gnuchess/build-host/libgnuchess.a via host g++
make KINDLE_TARGET=host                  # produces chess-host
./chess-host
```

Or from the repository root:

```bash
make build-gnuchess-host
make host
./chess/chess-host
```

On the host:
- E-ink hardware refresh (`ioctl` and `eips`) is compiled out (`-DHOST_BUILD`), so the UI renders smoothly via standard GTK2/X11 without lag or flashing.
- Spawns a centered 600×850 window (`Kindle Chess (Host Dev)`) where the entire board, player cards, move list, and bottom toolbar fit standard 1080p displays.
- Links against the system C++ runtime and the locally built `gnuchess/build-host/libgnuchess.a` without requiring `sudo`.
- Instantly probes the bundled PolyGlot book (`./book.bin`).

## Running on a Kindle

The binary is dynamically linked against libraries that are part of
the Kindle firmware:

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
- `libpthread.so.0`
- `librt.so.1`
- `libstdc++.so.6`
- `libm.so.6`
- `libgcc_s.so.1`
- `libc.so.6`
- `ld-linux.so.3`

Run `make info` inside `chess/` to see the actual `readelf -d` output
for your build. If you see `error while loading shared libraries:
libfoo.so.N`, that lib is missing from the firmware — open an issue.

### Via KUAL (recommended)

1. `make -C chess kual` — produces `chess/dist/chess-kindlepw2.zip`.
2. Copy the zip to `/mnt/us/extensions/` on the Kindle.
3. In KUAL, the "GNU Chess" entry launches the binary.

### Standalone (without KUAL)

SSH into the Kindle, then:

```bash
chmod +x /mnt/us/chess/chess-kindlepw2
/mnt/us/chess/chess-kindlepw2
```

The binary expects to find `settings.cfg` next to itself; settings
(mode, side, skill, think time, last FEN) are persisted across runs.

## Notes

- Pieces are drawn as Unicode glyphs (♔♕♖♗♘♙ / ♚♛♜♝♞♟) via Pango.
  The Kindle's default font has them all in its cmap; if a future
  firmware rev ships a font without chess glyphs, swap in a
  `.ttf` via `fontconfig` and the renderer will pick it up.
- The e-ink display flickers only on the "full refresh" waveform
  (A2); most moves use the partial-update waveform. See
  `epdc.cpp` for the throttle and `ui_renderer.cpp` for the call
  sites.
- The engine is intentionally decoupled from the UI: replace
  `engine_gnuchess.cpp` with a different implementation of the
  `Engine` interface and the rest of the app keeps working.
