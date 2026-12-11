// 截取四个房间：node tools/shot_rooms.mjs [--port 8787]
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
const OUT = path.join(ROOT, 'shots', 'rooms');
fs.mkdirSync(OUT, { recursive: true });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
const errors = [];
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
page.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
await page.goto(`http://127.0.0.1:${PORT}/`, { waitUntil: 'networkidle' });
await sleep(1200);
// 若场景打开：读完并选第一项
for (let i = 0; i < 8; i++) {
  const open = await page.locator('.scene:not([hidden])').count();
  if (!open) break;
  const labels = page.locator('.choices:not([hidden]) .choice__label');
  if (await labels.count()) { await labels.first().click(); await sleep(600); }
  else { await page.keyboard.press('Space'); await sleep(400); }
}
const tabs = [['地图室', 'map'], ['内阁', 'cabinet'], ['书房', 'study'], ['查特韦尔', 'chartwell']];
for (const [label, key] of tabs) {
  const tab = page.locator('button', { hasText: label }).first();
  if (await tab.count()) { await tab.click(); await sleep(1500); }
  await page.screenshot({ path: path.join(OUT, `${key}.png`) });
}
if (errors.length) console.log('ERRORS:\n' + errors.slice(0, 10).join('\n')); else console.log('no console errors');
await browser.close();
