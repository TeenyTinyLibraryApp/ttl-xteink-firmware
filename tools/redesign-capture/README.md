# redesign-capture

Simulator screenshot capture for UI redesign briefs.

- The simulator patch in `sim/simulator/src/HalDisplay.cpp` writes every refreshed frame as
  `frame-NNN.ppm` (800x480 landscape) into the directory named by `SIM_FRAME_DUMP`.
- `capture.sh <x4|pro> <name> <seed-sd-dir> "<input script>" [out-root]` copies the seed SD fresh,
  runs the headless sim with the scripted keys/taps, and saves distinct frames rotated to
  480x800 portrait as `frame-NNN.png`. Pick and rename the good frames afterwards.
- `contact-sheet.py <dir> <out.png> [cols]` makes a labelled contact sheet of `NN-*.png` files.

Example:

    pio run -e sim_native
    tools/redesign-capture/capture.sh x4 lib /path/to/seed '3000:DOWN;4000:DOWN;5000:DOWN;6000:DOWN;7000:ENTER;12000:QUIT'
- `compare-sheet.py <top.png> <bottom.png> <out.png> [top-label] [bottom-label]` stacks two contact sheets vertically with titles (phone-readable before/after).

## Capture all screens

Build both simulators first (`pio run -e sim_native -e sim_native_x4pro`), then run:

    /usr/bin/python3 tools/redesign-capture/capture-all.py both /workspace/ttl-recapture

This writes 32 numbered screens plus an extra Tamil article to `<output>/x4` and
`<output>/pro`, and generates `contact-sheet.png` and `compare-v0206-vs-redesign.png`.
Use `x4` or `pro` instead of `both` for one board, or `--only blogs,magazine,settings`
to rerun selected scenarios into the same output. Logs and per-screen text checks remain
in `<output>/<board>/_runs/`.

The defaults use `/workspace/ttl-mocks/redesign-seed`, local mock-account fixtures under
`/workspace/ttl-mocks/redesign-ui-pro-runs/`, and the local mock server in
`/workspace/ttl-mocks/redesign-src/mock/slowserver.py` (started if port 8765 is free).
Override these paths with the options shown by `--help`. Pairing uses canned responses.

Sync uses `SIM_FRAME_DUMP`, with matching `[SIM] Dumped frame` log lines, because blocking
network calls delay scripted screenshots until synchronization finishes.
