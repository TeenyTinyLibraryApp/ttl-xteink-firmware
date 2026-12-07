// TTL X4 simulator page glue: fake SD (IndexedDB), on-screen buttons, app loading.
// All device behaviour lives in the compiled firmware (ttl-sim.js / program.wasm).
'use strict';
const SD = '/sd';
const statusEl = document.getElementById('status');
const logEl = document.getElementById('sd-log');
const setStatus = (t) => { statusEl.textContent = t; };
const sdLog = (t) => { logEl.textContent = t; };

// --- minimal .zip reader (stored + deflate), browser DecompressionStream ---
async function unzip(buf) {
  const v = new DataView(buf), u8 = new Uint8Array(buf), out = [];
  let eocd = -1;
  for (let i = buf.byteLength - 22; i >= 0; i--) if (v.getUint32(i, true) === 0x06054b50) { eocd = i; break; }
  if (eocd < 0) throw new Error('not a zip');
  let p = v.getUint32(eocd + 16, true);
  const n = v.getUint16(eocd + 10, true), dec = new TextDecoder();
  for (let k = 0; k < n; k++) {
    const method = v.getUint16(p + 10, true), csize = v.getUint32(p + 20, true);
    const nlen = v.getUint16(p + 28, true), xlen = v.getUint16(p + 30, true), clen = v.getUint16(p + 32, true);
    const lho = v.getUint32(p + 42, true), name = dec.decode(u8.subarray(p + 46, p + 46 + nlen));
    p += 46 + nlen + xlen + clen;
    if (name.endsWith('/')) continue;
    const start = lho + 30 + v.getUint16(lho + 26, true) + v.getUint16(lho + 28, true);
    let data = u8.slice(start, start + csize);
    if (method === 8) data = new Uint8Array(await new Response(new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer());
    else if (method !== 0) throw new Error('unsupported zip method ' + method);
    out.push({ name, data });
  }
  return out;
}

function writeFile(path, data) {
  const FS = Module.FS, parts = path.split('/').filter(Boolean);
  let dir = '';
  for (const part of parts.slice(0, -1)) { dir += '/' + part; try { FS.mkdir(dir); } catch (e) { /* exists */ } }
  FS.writeFile(path, data);
}
const persist = () => new Promise((res) => Module.FS.syncfs(false, () => res()));

// App zips are either SD-rooted (TTL/System/Apps/<id>/...) or a bare app (app.json + app.wasm).
async function installFiles(files) {
  const json = files.find((f) => /(^|\/)app\.json$/.test(f.name));
  if (!files.some((f) => f.name.startsWith('TTL/')) && json) {
    const id = JSON.parse(new TextDecoder().decode(json.data)).id;
    const base = json.name.slice(0, json.name.length - 'app.json'.length);
    files = files.filter((f) => f.name.startsWith(base))
      .map((f) => ({ name: `TTL/System/Apps/${id}/System/${f.name.slice(base.length)}`, data: f.data }));
  }
  for (const f of files) writeFile(`${SD}/${f.name}`, f.data);
  await persist();
  return files.length;
}

async function seedIfEmpty() {
  try { Module.FS.stat(`${SD}/TTL/System/Apps/click/System/app.wasm`); return; } catch (e) { /* seed */ }
  const buf = await (await fetch('sd-seed.zip')).arrayBuffer();
  await installFiles(await unzip(buf));
}

var Module = {
  canvas: document.getElementById('canvas'),
  print: (t) => console.log(t),
  printErr: (t) => console.warn(t),
  setStatus: (t) => setStatus(t || ''),
  preRun: [(m) => {
    const FS = m.FS;
    m.ENV.CROSSPOINT_SIM_SD = SD;
    m.ENV.SDL_RENDER_DRIVER = 'software';  // 2D canvas: screenshots work
    FS.mkdir(SD);
    FS.mount(m.IDBFS || FS.filesystems.IDBFS, {}, SD);
    m.addRunDependency('sd');
    FS.syncfs(true, () => seedIfEmpty().catch((e) => sdLog('seed failed: ' + e)).finally(() => m.removeRunDependency('sd')));
  }],
  onRuntimeInitialized: () => {
    setStatus('');
    window.ttlSim.ready = true;
    setInterval(persist, 3000);  // flush app state (Out/state.json, settings) to IndexedDB
  },
};
window.Module = Module;

// --- buttons: the same key events as the physical-keyboard shortcuts ---
const KEYS = { Escape: ['Escape', 27], Enter: ['Enter', 13], ArrowLeft: ['ArrowLeft', 37], ArrowUp: ['ArrowUp', 38],
  ArrowRight: ['ArrowRight', 39], ArrowDown: ['ArrowDown', 40], p: ['KeyP', 80] };
function sendKey(type, key) {
  const [code, keyCode] = KEYS[key];
  const ev = new KeyboardEvent(type, { key, code, bubbles: true, cancelable: true });
  Object.defineProperty(ev, 'keyCode', { get: () => keyCode });
  Object.defineProperty(ev, 'which', { get: () => keyCode });
  window.dispatchEvent(ev);
}
for (const b of document.querySelectorAll('[data-key]')) {
  const key = b.dataset.key;
  let down = false;
  const up = () => { if (down) { down = false; b.classList.remove('down'); sendKey('keyup', key); } };
  b.addEventListener('pointerdown', (e) => { e.preventDefault(); down = true; b.classList.add('down'); sendKey('keydown', key); });
  b.addEventListener('pointerup', up);
  b.addEventListener('pointerleave', up);
}
// Scripted presses for tests / demos: await ttlSim.press('Enter')
window.ttlSim = { persist, press: (key, ms = 120) => new Promise((r) => { sendKey('keydown', key); setTimeout(() => { sendKey('keyup', key); r(); }, ms); }) };

// --- SD tools ---
// .tta packages (and their .sha256 sidecars) go to the SD inbox; on the device screen Apps -> Install
// then verifies and installs them, exactly as for a card. Other zips are unpacked onto the SD.
document.getElementById('zip').addEventListener('change', async (e) => {
  const files = [...e.target.files]; if (!files.length) return;
  try {
    for (const f of files) {
      const data = new Uint8Array(await f.arrayBuffer());
      if (/\.tta(\.sha256)?$/i.test(f.name)) {
        writeFile(`${SD}/TTL/System/Apps/.inbox/${f.name}`, data);
        await persist();
        sdLog(`${f.name} is in the inbox. Open Apps and press Install.`);
      } else {
        sdLog(`Installed ${await installFiles(await unzip(data.buffer))} files. Reload the page to restart the device.`);
      }
    }
  } catch (err) { sdLog('Load failed: ' + err.message); }
});
document.getElementById('folder').addEventListener('change', async (e) => {
  const files = await Promise.all([...e.target.files].map(async (f) => ({ name: f.webkitRelativePath, data: new Uint8Array(await f.arrayBuffer()) })));
  try { sdLog(`Installed ${await installFiles(files)} files. Reload the page to restart the device.`); }
  catch (err) { sdLog('Load failed: ' + err.message); }
});
document.getElementById('reset-sd').addEventListener('click', () => {
  if (!confirm('Erase the simulated SD card in this browser?')) return;
  indexedDB.deleteDatabase(SD);  // IDBFS uses the mount path as the database name
  location.reload();
});
document.getElementById('shot').addEventListener('click', () => {
  const a = document.createElement('a');
  a.href = document.getElementById('canvas').toDataURL('image/png');
  a.download = 'ttl-x4-sim.png';
  a.click();
});
