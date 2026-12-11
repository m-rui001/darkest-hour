// 对真实 C++ 后端截图：node tools/shot_live.mjs [--port 8787] [--out shots/live]
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import fs from 'node:fs';
const here = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(here, '..');
const require = createRequire(path.join(ROOT, 'frontend', 'package.json'));
const { chromium } = require('playwright');
const args = process.argv.slice(2);
const argOf = (n, d) => { const i = args.indexOf(`--${n}`); return i >= 0 && args[i + 1] ? args[i + 1] : d; };
const PORT = Number(argOf('port', 8787));
const OUT = path.join(ROOT, argOf('out', 'shots/live'));
fs.mkdirSync(OUT, { recursive: true });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
const errors = [];
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
page.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
await page.goto(`http://127.0.0.1:${PORT}/`, { waitUntil: 'networkidle' });
await sleep(1500);
await page.screenshot({ path: path.join(OUT, '01-shell.png') });
// 场景：若已打开则截场景；否则推进到场景
let sceneOpen = await page.evaluate(() => !!document.querySelector('.scene-layer, [data-scene]'));
if (!sceneOpen) {
  for (let i = 0; i < 6 && !sceneOpen; i++) {
    const btn = page.locator('button', { hasText: '推进' }).first();
    if (await btn.count()) await btn.click();
    await sleep(900);
    sceneOpen = await page.evaluate(() => !!document.querySelector('.scene-layer, [data-scene]'));
  }
}
await sleep(800);
await page.screenshot({ path: path.join(OUT, '02-scene.png') });
console.log('sceneOpen=' + sceneOpen);
if (errors.length) console.log('ERRORS:\n' + errors.slice(0, 12).join('\n'));
await browser.close();
