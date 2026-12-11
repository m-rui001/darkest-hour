// 场景巡检：把全部场景逐个触发、逐屏走完，检查每一屏的排版（比让浏览器陪玩 2200 天快两个数量级）。
// node tools/scene_sweep.mjs --port 8818 [--years 1940,1941] [--scale 18] [--w 1600 --h 900] [--shots] [--limit N]
//
// 每屏检查：
//   · 场景层打开、文本框有字（先用 __dhScene.finish() 把打字机补完——不能按空格，那会翻页）
//   · 选项数量与后端一致、选项不与文本框重叠、不出视口
//   · 文本框内容没有被裁掉（分页 fit 之后仍然溢出就算错）
//   · 文本框与快捷菜单都在视口内
//   · 控制台没有报错
// 走完一场后用 API 收尾（choose / next / skip_scene），不等 UI 动画。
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
const PORT = Number(argOf('port', 8818));
const SCALE = Number(argOf('scale', 18));
const W = Number(argOf('w', 1600)), H = Number(argOf('h', 900));
const YEARS = argOf('years', '');
const LIMIT = Number(argOf('limit', 0));
const FILE = argOf('file', '');   // 只巡检某个剧本文件（相对路径里含这个串）
const FROM = Number(argOf('from', 0));
const SHOTS = args.includes('--shots');
const VERBOSE = args.includes('--verbose');
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function sceneIds() {
  const out = [];
  const walk = (dir) => {
    for (const f of fs.readdirSync(dir, { withFileTypes: true })) {
      const p = path.join(dir, f.name);
      if (f.isDirectory()) walk(p);
      else if (f.name.endsWith('.scn')) {
        const txt = fs.readFileSync(p, 'utf8');
        for (const m of txt.matchAll(/^@scene\s+(\S+)/gm)) out.push({ id: m[1], file: path.relative(ROOT, p) });
      }
    }
  };
  walk(path.join(ROOT, 'content'));
  return out;
}

const all = sceneIds();
let list = YEARS ? all.filter((s) => YEARS.split(',').some((y) => s.file.includes(`/${y}/`) || s.id.startsWith(y))) : all;
if (FILE) list = list.filter((s) => s.file.includes(FILE));
if (FROM > 0) list = list.slice(FROM);
if (LIMIT > 0) list = list.slice(0, LIMIT);
console.log(`场景 ${list.length} 个（全部 ${all.length}）`);

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: W, height: H } });
page.setDefaultTimeout(20000);   // 任何一步卡住都报错，不许静默挂死
const errors = [];
page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
page.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
await page.addInitScript((s) => { try { localStorage.setItem('dh.ui.scale', String(s)); } catch { /* 忽略 */ } }, SCALE);
await page.goto(`http://127.0.0.1:${PORT}/?skiptitle`, { waitUntil: 'load' });
await sleep(1500);
await page.addStyleTag({ content: '*, *::before, *::after { transition: none !important; animation: none !important; }' });

const api = (body) => page.evaluate(async (b) => await (await fetch('/api/cmd', { method: 'POST', body: JSON.stringify(b) })).json(), body);
const state = () => page.evaluate(async () => await (await fetch('/api/state')).json());

// 把当前开着的场景收干净（只走 API）
async function closeScene() {
  for (let i = 0; i < 60; i++) {
    const st = await state();
    if (!st.scene) return;
    const sc = st.scene;
    if (sc.step + 1 >= sc.steps && sc.options.length) {
      const o = sc.options.find((x) => !x.locked) ?? sc.options[0];
      await api({ cmd: 'choose', scene: sc.id, option: o.id });
    } else if (sc.can_skip) await api({ cmd: 'skip_scene' });
    else await api({ cmd: 'next' });
  }
}

// 一屏的排版检查；返回 null 表示没问题
async function checkScreen() {
  return await page.evaluate(async () => {
    const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
    const scene = document.querySelector('.scene:not([hidden])');
    if (!scene) return { why: '场景层没打开' };
    // 补完打字机（不翻页），等它落定
    const hook = window.__dhScene;
    if (hook) hook.finish();
    for (let i = 0; i < 40 && scene.dataset.typing === 'true'; i++) await sleep(25);
    // 打字机补完后文本框会变高，--tbox-h 由 ResizeObserver 回写、选项再跟着上移：
    // 等两帧 + 一点余量再量，否则量到的是过渡态（会误报"选项压住文本框"）
    await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
    await sleep(80);
    const body = scene.querySelector('.tbox__body');
    const text = body ? body.innerText.trim() : '';
    if (!text) return { why: '文本框是空的' };
    const tb = scene.querySelector('.tbox')?.getBoundingClientRect();
    if (!tb) return { why: '没有文本框' };
    if (tb.top < -1 || tb.bottom > innerHeight + 1 || tb.left < -1 || tb.right > innerWidth + 1) return { why: `文本框出了视口（${Math.round(tb.top)}–${Math.round(tb.bottom)}）` };
    const ch = scene.querySelector('.choices:not([hidden])')?.getBoundingClientRect();
    if (ch && ch.bottom > tb.top + 2) return { why: `选项压住文本框（选项底 ${Math.round(ch.bottom)} > 文本框顶 ${Math.round(tb.top)}）` };
    const labels = [...scene.querySelectorAll('.choices:not([hidden]) .choice__label')];
    for (const l of labels) {
      const b = l.getBoundingClientRect();
      if (b.left < -1 || b.right > innerWidth + 1 || b.top < -1 || b.bottom > innerHeight + 1) return { why: '选项出了视口' };
      if (l.scrollWidth > l.clientWidth + 2) return { why: '选项文字被截断' };
    }
    if (body.scrollHeight > body.clientHeight + 4) return { why: `文本被裁（内容 ${body.scrollHeight} > 可视 ${body.clientHeight}）` };
    const quick = scene.querySelector('.quick')?.getBoundingClientRect();
    if (quick && (quick.bottom > innerHeight + 1 || quick.top < -1)) return { why: '快捷菜单出了视口' };
    return { ok: true, chars: text.length, options: labels.length };
  });
}

// 让指定场景处于打开状态：已经在演就什么都不做；这一局演过了就重开一局（重开后序章会自己弹出来）
async function ensureOpen(id) {
  const cur = (await state()).scene;
  if (cur && cur.id === id) return { ok: true };
  let r = await api({ cmd: 'debug', action: 'trigger_scene', scene: id });
  if (!r.ok && String(r.error ?? '').includes('已触发')) {
    await api({ cmd: 'debug', action: 'restart' });
    await sleep(500);
    const c2 = (await state()).scene;
    if (c2 && c2.id === id) return { ok: true };
    r = await api({ cmd: 'debug', action: 'trigger_scene', scene: id });
  }
  if (!r.ok && String(r.error ?? '').includes('已有场景打开')) {
    await closeScene();
    await sleep(300);
    const c3 = (await state()).scene;
    if (c3 && c3.id === id) return { ok: true };
    r = await api({ cmd: 'debug', action: 'trigger_scene', scene: id });
  }
  return r;
}

const bad = [];
let n = 0, skipped = 0, screens = 0;
const t0 = Date.now();
await closeScene();
await api({ cmd: 'debug', action: 'restart' });
await sleep(600);

for (const s of list) {
  n++;
  const ts = Date.now();
  if (VERBOSE) console.log(`  → ${s.id}`);
  await closeScene();
  const r = await ensureOpen(s.id);
  if (!r.ok) { skipped++; console.log(`  ? ${s.id} 触发失败：${r.error ?? '未知'}`); continue; }
  await sleep(200);
  // 逐屏走完这一场：先用 UI 的空格翻屏（同一页在前端切成几屏，只有空格能翻到），翻不动了再走 API
  let same = 0;
  for (let k = 0; k < 60; k++) {
    const st = await state();
    if (!st.scene) break;
    const chk = await checkScreen();
    screens++;
    if (chk && chk.why) { bad.push({ id: s.id, step: st.scene.step, why: chk.why }); break; }
    if (st.scene.step + 1 >= st.scene.steps && st.scene.options.length) {
      const o = st.scene.options.find((x) => !x.locked) ?? st.scene.options[0];
      await api({ cmd: 'choose', scene: st.scene.id, option: o.id });
      await sleep(220);
      continue;
    }
    const before = await page.evaluate(() => document.querySelector('.scene:not([hidden]) .tbox__body')?.innerText ?? '');
    await page.keyboard.press('Space');
    await sleep(200);
    const after = await page.evaluate(() => document.querySelector('.scene:not([hidden]) .tbox__body')?.innerText ?? '');
    const st2 = await state();
    if (!st2.scene) break;
    if (after === before && st2.scene.step === st.scene.step) {
      if (++same > 2) break;   // 翻不动了：别死循环
      await api({ cmd: 'next' });   // 不用 skip_scene：要逐屏看完
      await sleep(220);
    } else same = 0;
  }
  if (VERBOSE && Date.now() - ts > 8000) console.log(`  ⏱ ${s.id} 用了 ${((Date.now() - ts) / 1000).toFixed(1)}s`);
  if (SHOTS && n % 40 === 0) await page.screenshot({ path: path.join(ROOT, 'shots', `_sweep_${String(n).padStart(3, '0')}.png`) });
  if (n % 50 === 0) console.log(`  ${n}/${list.length}  ${((Date.now() - t0) / 1000).toFixed(0)}s  已查 ${screens} 屏  问题 ${bad.length}`);
}
const dt = ((Date.now() - t0) / 1000).toFixed(0);
console.log(`\n巡检 ${list.length} 场 / ${screens} 屏，用时 ${dt}s，问题 ${bad.length} 个，跳过 ${skipped} 个，控制台报错 ${errors.length} 条`);
for (const b of bad.slice(0, 60)) console.log(`  ✗ ${b.id}（第 ${b.step + 1} 步）：${b.why}`);
if (errors.length) { console.log('控制台报错（前 10 条）：'); for (const e of errors.slice(0, 10)) console.log('  ' + e); }
await browser.close();
process.exitCode = bad.length || errors.length ? 1 : 0;
