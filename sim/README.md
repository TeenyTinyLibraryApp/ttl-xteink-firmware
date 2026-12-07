# TTL X4 web simulator (host-only; never part of the device build)

Runs the real TTL firmware (main.cpp, ActivityManager, Home, Sync/News/Click, the TTA
runner + wasm3) compiled with Emscripten. Design: `ttl-fw-apps-plan/simulator-design.md`.

- `simulator/` — vendored upstream crosspoint-simulator HAL (MIT, pinned, see TTL-VENDOR.txt);
  TTL edits are marked `TTL-SIM`.
- `sim_web.py` — PlatformIO extra script: `env:sim_native` -> Emscripten (`env:sim_web`).
- `web-include/` — force-included header for libc differences (musl/libc++).
- `web/` — page shell: index.html, sim.js (fake SD in IndexedDB, buttons, app loading), sim.css,
  coi-serviceworker (cross-origin isolation for static hosts), `_headers` (Cloudflare Pages).
- `test/serve.mjs` (static server with COOP/COEP) and `test/smoke.mjs` (one Playwright pass).

Build: `sim/build-web.sh [OUT]` (needs emsdk at /workspace/tta-tools/emsdk and libcrypto.a for wasm
at /workspace/tta-tools/openssl-wasm; override with EMSDK_ENV / OPENSSL_WASM).
Native desktop window instead: `pio run -e sim_native -t exec` (needs libsdl2-dev, libssl-dev).
Serve over http(s) (not file://): `node sim/test/serve.mjs OUT 8765`.
