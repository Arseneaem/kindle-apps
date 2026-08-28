# Running on a Kindle

The binary is dynamically linked against libraries that are part of the
Kindle firmware:

- `libstdc++.so.6`
- `libm.so.6`
- `libgcc_s.so.1`
- `libc.so.6`

If you see `error while loading shared libraries: libfoo.so.N`, that
lib is missing from the firmware — open an issue.

`hello-world` has no GUI and no VNC, so `DISPLAY=:0` is not required.
Stdout goes to a log file when launched from KUAL, or to the console
over SSH.

## Running the smoke test

Once the binary is on the device:

```bash
hello-world-kindlepw2 [name]
```

`[name]` is an optional CLI arg. With no args, the program prints
`hello, Kindle!` and exits 0. With an arg, it prints `hello, <name>!`
and exits 1 — useful as a sanity check that argv parsing works on the
device.
