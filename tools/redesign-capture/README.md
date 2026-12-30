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
