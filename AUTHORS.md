# Authors

## Project lead & maintainer

- **AzaOne** — project lead, sole author and copyright holder of the
  application code (`vncviewer/`, `hello-world/`, `chess/`, build tooling).
  GitHub: <https://github.com/AzaOne>

## Per-app contributions

### `vncviewer/`

Copyright © 2026 AzaOne.

AzaOne wrote the entire application: EPDC direct hardware control,
cairo/pango vector UI, libvncclient integration, contrast / dithering
pipeline, and the touch-driven settings menu.

### `hello-world/`

Trivial smoke test — intentionally not attributed to anyone. Adding a
copyright line for "hello world" would be overkill, so the file carries
no per-author header.

### `chess/`

Copyright © 2026 AzaOne.

AzaOne wrote the application: GTK/Cairo board renderer, touch input
dispatcher, game controller, settings.cfg persistence, and the
`Engine` C++ abstraction that ties the backend in.

The chess engine backend is vendored as a static library — the chess
app links it in but does not modify its sources.

#### GNU Chess backend

The `gnuchess/` source tree is shallow-cloned on demand by
`tools/build-gnuchess.mk` from the upstream **GNU Chess** engine
repository at <https://github.com/bwisniewski/GnuChess>. The chess
app statically links `libgnuchess.a` built from the cloned sources.

- Copyright © Free Software Foundation and GNU Chess contributors
  (various years, see upstream `AUTHORS` and `COPYING`).
- License: **GPL-3.0-or-later** (compatible with the chess app's
  GPL-3.0-or-later license).
- The chess app uses the public C++ API in
  `<gnuchess/game.h>` (`Gnuchess::Game::NewGame`, `SetPosition`,
  `SetSearchDepth`, `SetSearchTime`, `ComputeMove`, `StopThinking`,
  `GetMove`) — no engine sources are modified, only the build flags
  in `tools/build-gnuchess.mk`.

For the full list of GNU Chess contributors, see the upstream `AUTHORS`
file once the source tree has been cloned.

## License compatibility note

Both components of `chess/` (the app, GNU Chess) are
licensed under **GPL-3.0-or-later**, so the resulting binary is
GPL-3.0-or-later as well. Anyone redistributing the binary must
comply with GPL-3.0-or-later terms, including providing complete
corresponding source code for all three components.
