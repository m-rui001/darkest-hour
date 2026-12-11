// 场景层巡检：最大界面缩放下，标题画面、第一页、选项页各截一张。
import { createRequire } from 'node:module';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const require = createRequire(path.join(ROOT, 'frontend', 'package.json'));
const { chromium } = require('playwright');
const W = Number(process.argv[2] || 1600), H = Number(process.argv[3] || 900), PORT = Number(process.argv[4] || 8790), SCALE = Number(process.argv[5] || 22);
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: W, height: H } });
const errors = [];
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
page.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
await page.addInitScript((s) => { try { if (s > 0) localStorage.setItem('dh.ui.scale', String(s)); else localStorage.removeItem('dh.ui.scale'); } catch { /* 忽略 */ } }, SCALE);
await page.goto(`http://127.0.0.1:${PORT}/`, { waitUntil: 'load' });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
await sleep(1500);
await page.screenshot({ path: path.join(ROOT, 'shots', 'v10-title.png') });
await page.evaluate(() => { const b = [...document.querySelectorAll('.title__btn')].find((x) => x.textContent.startsWith('新游戏')); b?.click(); });
await sleep(600);
for (let i = 0; i < 60; i++) {
  const st = await page.evaluate(() => (document.querySelector('.choices:not([hidden])') ? 'c' : 't'));
  if (st === 'c') break;
  await page.keyboard.press('Space');
  await sleep(110);
}
await page.keyboard.press('Space');   // 打完这一页
await sleep(500);
await page.screenshot({ path: path.join(ROOT, 'shots', 'v10-choices.png') });
const m = await page.evaluate(() => {
  const r = (sel) => { const e = document.querySelector(sel); if (!e) return null; const b = e.getBoundingClientRect(); return [Math.round(b.top), Math.round(b.bottom)]; };
  return { root: getComputedStyle(document.documentElement).fontSize, choices: r('.choices'), tbox: r('.tbox'), scale: document.querySelector('.tbox__body')?.style.getPropertyValue('--tx-scale') };
});
console.log(JSON.stringify(m));
console.log('errors', JSON.stringify(errors.slice(0, 5)));
await browser.close();
