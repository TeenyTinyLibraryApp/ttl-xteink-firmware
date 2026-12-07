// TTL-SIM scripted run: key presses, screenshots, page evals and zip uploads (see the step forms below).
// Usage: node smoke.mjs URL OUT_DIR [steps-json]
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const { chromium } = require(process.env.PLAYWRIGHT || 'playwright');
const [url = 'http://localhost:8765/', out = '.', stepsJson = '[]'] = process.argv.slice(2);
const steps = JSON.parse(stepsJson);
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1000, height: 960 } });
const logs = [];
page.on('console', (m) => logs.push(m.text()));
page.on('pageerror', (e) => logs.push('PAGEERROR ' + e.message));
await page.goto(url);
try { await page.waitForFunction(() => window.ttlSim && window.ttlSim.ready, null, { timeout: 60000 }); } catch (e) { logs.push('BOOT TIMEOUT: ' + await page.evaluate(() => document.getElementById('status').textContent + ' crossOriginIsolated=' + crossOriginIsolated)); }
await page.waitForTimeout(4000);
const canvas = page.locator('#canvas');
for (const s of steps) {
  if (s.shot) { await canvas.screenshot({ path: `${out}/${s.shot}` }); continue; }
  if (s.wait) { await page.waitForTimeout(s.wait); continue; }
  // {"eval": "js expression"}: result printed as EVAL <label>: <json> (e.g. fake-SD listings).
  if (s.eval) { console.log(`EVAL ${s.label || ''}: ${JSON.stringify(await page.evaluate(s.eval))}`); continue; }
  // {"reload": true}: flush the fake SD to IndexedDB, then reboot the page (a power cycle).
  if (s.reload) {
    await page.evaluate(() => window.ttlSim.persist());
    await page.reload();
    try { await page.waitForFunction(() => window.ttlSim && window.ttlSim.ready, null, { timeout: 60000 }); } catch (e) { logs.push('BOOT TIMEOUT after reload'); }
    await page.waitForTimeout(s.after || 4000);
    continue;
  }
  // {"upload": "/path/x.zip" | [paths]}: the page's "Load .zip / .tta" input (a .tta lands in the SD inbox).
  if (s.upload) { await page.setInputFiles('#zip', s.upload); await page.waitForTimeout(s.after || 1500); continue; }
  await page.click(`button[data-key="${s.key}"]`, { delay: s.hold || 120 });
  await page.waitForTimeout(s.after || 900);
}
console.log(logs.slice(-(Number(process.env.LOGS) || 60)).join('\n'));
await browser.close();
