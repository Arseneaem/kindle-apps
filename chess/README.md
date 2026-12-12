# GNU Chess for Kindle

A chess application for jailbroken Kindle devices, featuring GNU Chess 6.x running in-process.

The application uses GTK2 and Cairo for its interface and supports partial screen updates through the Kindle's i.MX6 EPDC.

## Compatibility

**Tested on:**
- Kindle Basic 7th Generation (KT2)
- Firmware 5.12.2.2
- Jailbreak installed
- KUAL installed

The application was tested on a physical Kindle Basic 7th Generation. The board rendered correctly, piece movements worked, GNU Chess responded with its own moves, and the application exited normally.

Other Kindle models and firmware versions have not been verified.

## Features

- GTK2 graphical interface
- GNU Chess 6.x engine linked statically
- Opening book (`book.bin`)
- Undo, Hint, Play, Flip, New Game and Menu controls
- Partial and full e-ink screen updates
- KUAL launcher integration
## Installation

1. Make sure your Kindle is jailbroken and KUAL is installed.
2. Connect your Kindle to your computer via USB.
3. Open the Kindle's `extensions` directory.
4. Create a folder named `chess`.
5. Extract the contents of `chess-kindlepw2.zip` into that folder.

The resulting directory structure should look like this:

```text
extensions/
└── chess/
    ├── chess-kindlepw2
    ├── config.xml
    ├── menu.json
    └── book.bin

- `chess.cpp` — Main application and interface.
- `epdc.cpp` — Kindle e-ink display update handling.
- `book.bin` — PolyGlot opening book.
- `kual/` — KUAL launcher configuration.
- `dist/` — Distribution files and installation package.

## Architecture

The chess engine is GNU Chess 6.x, linked statically into the application.

The graphical interface uses GTK2 and Cairo. Screen updates are handled through the Kindle's i.MX6 EPDC interface.

The application uses the Kindle firmware's runtime libraries for GTK2 and related components.

## Notes

- The opening book contains approximately 31,000 positions.
- The application uses partial screen updates to improve responsiveness.
- Full screen updates are used when necessary for better display quality.

## Version

**v1.0-kt2-tested**

This is the first tested release for the Kindle Basic 7th Generation (KT2).

