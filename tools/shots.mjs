// 截图巡检：推进到 5 月 24 日，然后逐个房间截图。node tools/shots.mjs [宽] [高] [端口]
import { createRequire } from 'node:module';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const require = createRequire(path.join(ROOT, 'frontend', 'package.json'));
const { chromium } = require('playwright');
const W = Number(process.argv[2] || 1600), H = Number(process.argv[3] || 900), PORT = Number(process.argv[4] || 8788);
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: W, height: H } });
const errors = [];
const downloads = [];
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
page.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
page.on('download', (d) => downloads.push(d.url()));
await page.goto(`http://127.0.0.1:${PORT}/?skiptitle`, { waitUntil: 'load' });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
await sleep(1500);
for (let i = 0; i < 1200; i++) {
  const st = await page.evaluate(() => {
    const sc = document.querySelector('.scene');
    if (sc && !sc.hidden) return document.querySelector('.choices:not([hidden])') ? 'choices' : 'text';
    return 'shell';
  });
  if (st === 'choices') await page.keyboard.press('1');
  else if (st === 'text') await page.keyboard.press('Space');
  else {
    const day = await page.evaluate(() => Number(document.querySelector('.datepage__day')?.textContent || 0));
    if (day >= 24) break;
    await page.evaluate(() => { const b = document.querySelector('.speed__advance'); if (b && !b.disabled) b.click(); });
  }
  await sleep(70);
}
await sleep(600);
const rooms = ['map', 'focus', 'cabinet', 'study', 'chartwell', 'diary'];
for (const r of rooms) {
  await page.evaluate((id) => {
    const tabs = [...document.querySelectorAll('.room-tab')];
    const idx = ['map', 'focus', 'cabinet', 'study', 'chartwell', 'diary'].indexOf(id);
    if (tabs[idx]) tabs[idx].click();
  }, r);
  await sleep(700);
  await page.screenshot({ path: path.join(ROOT, 'shots', `v7-${r}.png`) });
}
// 场景层里的日记弹窗
await page.keyboard.press('d');
await sleep(500);
await page.screenshot({ path: path.join(ROOT, 'shots', 'v7-diary-modal.png') });
await page.keyboard.press('Escape');
// 人物详情
await page.evaluate(() => { const tabs = [...document.querySelectorAll('.room-tab')]; tabs[2].click(); });
await sleep(400);
await page.evaluate(() => { const m = document.querySelector('.minister'); if (m) m.click(); });
await sleep(500);
await page.screenshot({ path: path.join(ROOT, 'shots', 'v7-person.png') });
await page.keyboard.press('Escape');
// 设置弹窗
await page.keyboard.press('o');
await sleep(400);
await page.screenshot({ path: path.join(ROOT, 'shots', 'v7-settings.png') });
await page.keyboard.press('Escape');
console.log('errors', JSON.stringify(errors.slice(0, 6)));
console.log('downloads', JSON.stringify(downloads.slice(0, 6)));
console.log('drawMs', await page.evaluate(() => document.querySelector('.mapc')?.dataset.drawMs));
await browser.close();
