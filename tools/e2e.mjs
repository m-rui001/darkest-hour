// 端到端冒烟：通过真实 UI 玩若干天。node tools/e2e.mjs [--days 5] [--port 8787]
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
const here = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(here, '..');
const require = createRequire(path.join(ROOT, 'frontend', 'package.json'));
const { chromium } = require('playwright');
const args = process.argv.slice(2);
const argOf = (n, d) => { const i = args.indexOf(`--${n}`); return i >= 0 && args[i + 1] ? args[i + 1] : d; };
const PORT = Number(argOf('port', 8787));
const DAYS = Number(argOf('days', 5));
const FIRST = args.includes('--first');   // 总是选第一个可用选项（史实路线）
const FAST = args.includes('--fast');     // 开启自动日常 + 更短等待
const STEP = FAST ? 110 : 260;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1920, height: 1080 } });
const errors = [];
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
page.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
await page.goto(`http://127.0.0.1:${PORT}/`, { waitUntil: 'load' });
await sleep(1200);
// 标题画面：等它真正出现再点"新游戏"（机器繁忙时启动会慢，点早了会一直停在标题上）。
// 这一局已经走过几步时，第一下只会把按钮换成"再点一次：放弃当前进度"，所以要点到标题真正消失为止。
for (let i = 0; i < 60; i++) {
  const done = await page.evaluate(() => {
    const t = document.querySelector('.title');
    if (!t || t.hidden) return true;
    const b = [...document.querySelectorAll('.title__btn')].find((x) => x.textContent.startsWith('新游戏') || x.textContent.startsWith('再点一次'));
    if (b) b.click();
    return false;
  });
  if (done) break;
  await sleep(250);
}
await sleep(300);
if (FAST) await page.evaluate(async () => { await fetch('/api/cmd', { method: 'POST', body: JSON.stringify({ cmd: 'set_config', key: 'auto_daily', value: true }) }); });
if (args.includes('--continue-1941')) await page.evaluate(async () => { await fetch('/api/cmd', { method: 'POST', body: JSON.stringify({ cmd: 'debug', action: 'skip_1940_end' }) }); });
let startDay = null;   // 序章年份的 day 是负数：进入 1940-05-10 之后再记起点
let steps = 0, scenes = 0, choices = 0;
const MAXSTEPS = Number(argOf('steps', 900));
const seen = new Set();
while (steps++ < MAXSTEPS) {
  const st = await page.evaluate(async () => await (await fetch('/api/state')).json());
  if (st.time.date < '1940-05-10') { /* 序章：继续 */ } else { if (startDay === null) startDay = st.time.day; if (st.time.day - startDay >= DAYS) break; }
  if (st.endings.current) { console.log('  ENDING ' + st.endings.current + ' @' + st.time.date); break; }
  const sceneOpen = await page.locator('.scene:not([hidden])').count();
  if (sceneOpen && st.scene) {
    if (!seen.has(st.scene.id)) { seen.add(st.scene.id); scenes++; console.log(`  ${st.time.date} ${st.time.phase} scene ${st.scene.id} (${st.scene.level}) p${st.scene.step + 1}/${st.scene.steps}`); }
    const optCount = await page.locator('.choices:not([hidden]) .choice__label').count();
    const atLast = st.scene.step + 1 >= st.scene.steps;
    if (atLast && optCount > 0) {
      const idx = FIRST ? 0 : Math.floor(Math.random() * optCount);
      await page.locator('.choices:not([hidden]) .choice__label').nth(idx).click();
      choices++;
    } else {
      await page.keyboard.press('Enter');
    }
    await sleep(STEP);
    continue;
  }
  // 外壳巡检：随机切房间、开弹窗、点待办、开关地图抽屉（只点不改动游戏状态的操作）
  if (Math.random() < 0.5) {
    const act = Math.floor(Math.random() * 6);
    if (act === 0) await page.evaluate(() => { const t = [...document.querySelectorAll('.room-tab')]; t[Math.floor(Math.random() * t.length)]?.click(); });
    else if (act === 1) await page.keyboard.press('d');
    else if (act === 2) await page.keyboard.press('o');
    else if (act === 3) await page.keyboard.press('s');
    else if (act === 4) await page.evaluate(() => { const a = [...document.querySelectorAll('.agenda__item')]; a[Math.floor(Math.random() * a.length)]?.click(); });
    else await page.evaluate(() => { const b = [...document.querySelectorAll('.maprail__btn')]; b[Math.floor(Math.random() * b.length)]?.click(); });
    await sleep(50);
    await page.keyboard.press('Escape');
  }
  const btn = page.locator('.speed__advance');
  if (await btn.count()) await btn.click(); else await page.keyboard.press('Space');
  await sleep(STEP);
}
await page.screenshot({ path: path.join(ROOT, 'shots', 'e2e-end.png') });
const fin = await page.evaluate(async () => await (await fetch('/api/state')).json());
console.log(`days=${fin.time.day - startDay} scenes=${scenes} choices=${choices} date=${fin.time.date} ending=${fin.endings.current}`);
console.log(`mind: V=${fin.mind.valence} A=${fin.mind.activation} ep=${fin.mind.episode} K=${fin.mind.kindling} AL=${fin.mind.allostatic}`);
console.log(`will=${fin.headline.national_will} pc=${fin.headline.political_capital} tonnage=${fin.headline.tonnage}`);
if (errors.length) { console.log('ERRORS:\n' + errors.slice(0, 15).join('\n')); process.exitCode = 1; }
await browser.close();
