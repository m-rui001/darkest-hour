// 任务 7：红盒子滑动 / 全局合成层开销探针。
//   node tools/perf_redbox.mjs [--port 8797] [--shots] [--label before]
// 测 A 红盒子列表滚动帧时间 + 长任务；B 抽屉开合耗时；C 单次 tick 阻塞；D 全页贵样式元素统计。
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { spawn, execSync } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
const here = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(here, '..');
const require = createRequire(path.join(ROOT, 'frontend', 'package.json'));
const { chromium } = require('playwright');
const args = process.argv.slice(2);
const argOf = (n, d) => { const i = args.indexOf(`--${n}`); return i >= 0 && args[i + 1] ? args[i + 1] : d; };
const PORT = Number(argOf('port', 8797));
const VITE = Number(argOf('vite', 5196));
const LABEL = argOf('label', 'run');
const SHOTS = args.includes('--shots');
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// 只在端口上已经有旧实例时才 taskkill（别的 agent 也在跑同一个 exe，不能无差别杀）
try {
  const r = await fetch(`http://127.0.0.1:${PORT}/api/state`);
  if (r.ok) { try { execSync('taskkill /F /IM darkest_hour.exe', { stdio: 'ignore' }); } catch { /* ignore */ } await sleep(800); }
} catch { /* 端口空着 */ }
const srv = spawn(path.join(ROOT, 'core', 'build', 'darkest_hour.exe'), ['--port', String(PORT)], { cwd: ROOT, stdio: 'ignore', detached: true });
let srvDead = false;
srv.on('exit', () => { srvDead = true; });
const up = async () => {
  for (let i = 0; i < 80; i++) {
    try { const r = await fetch(`http://127.0.0.1:${PORT}/api/state`); if (r.ok) return; } catch { /* 还没起来 */ }
    await sleep(250);
  }
  throw new Error('服务没起来');
};
await up();
// 前端走 vite dev（源码即改即生效），不碰 dist —— 别的 agent 在用构建产物
const viteUp = async () => { try { return (await fetch(`http://localhost:${VITE}/`)).ok; } catch { return false; } };
let vite = null;
if (!(await viteUp())) {
  vite = spawn(process.execPath, [path.join(ROOT, 'frontend', 'node_modules', 'vite', 'bin', 'vite.js'), '--config', path.join(here, '_t7_vite.config.mjs'), '--port', String(VITE), '--strictPort'], { cwd: path.join(ROOT, 'frontend'), stdio: 'ignore', detached: true });
  for (let i = 0; i < 120; i++) { if (await viteUp()) break; await sleep(250); }
  if (!(await viteUp())) throw new Error('vite dev 没起来');
}

const browser = await chromium.launch();
const page = await browser.newPage({ viewport: { width: 1600, height: 900 } });
await page.goto(`http://localhost:${VITE}/?skiptitle`, { waitUntil: 'load' });
await sleep(2500);
// 别的 agent 也在跑同一个 exe（taskkill 按镜像名杀），请求失败就重试几次
const retry = async (fn, n = 4) => { for (let i = 0; ; i++) { try { return await fn(); } catch (e) { if (i >= n) throw e; await sleep(700); } } };
const cmd = (b) => retry(() => page.evaluate(async (x) => await (await fetch('/api/cmd', { method: 'POST', body: JSON.stringify(x) })).json(), b));
const state = () => retry(() => page.evaluate(async () => await (await fetch('/api/state')).json()));
// 收掉开场场景
for (let i = 0; i < 60; i++) {
  const st = await state();
  if (!st.scene) break;
  if (st.scene.step + 1 >= st.scene.steps && st.scene.options.length) {
    const o = st.scene.options.find((x) => !x.locked) ?? st.scene.options[0];
    await cmd({ cmd: 'choose', scene: st.scene.id, option: o.id });
  } else if (st.scene.can_skip) await cmd({ cmd: 'skip_scene' });
  else await cmd({ cmd: 'next' });
  await sleep(80);
}
// 推进若干段，让盒子里堆出待决件（上限 8）；中途冒出来的场景一律收掉，保证测的是房间态
const clearScene = async () => {
  for (let i = 0; i < 40; i++) {
    const st = await state();
    if (!st.scene) return;
    if (st.scene.step + 1 >= st.scene.steps && st.scene.options.length) {
      const o = st.scene.options.find((x) => !x.locked) ?? st.scene.options[0];
      await cmd({ cmd: 'choose', scene: st.scene.id, option: o.id });
    } else if (st.scene.can_skip) await cmd({ cmd: 'skip_scene' });
    else await cmd({ cmd: 'next' });
    await sleep(60);
  }
};
for (let i = 0; i < 16; i++) { await cmd({ cmd: 'advance' }); await sleep(60); await clearScene(); }
await sleep(400);
// 确保红盒子是展开的（有待决件时会自动展开一次）
const opened = await page.evaluate(() => {
  const el = document.querySelector('.redbox');
  if (el && el.classList.contains('is-collapsed')) document.querySelector('.redbox__rail')?.click();
  return !!el;
});
await sleep(900);
const boxInfo = await page.evaluate(() => {
  const l = document.querySelector('.redbox__list');
  return {
    mood: document.documentElement.dataset.mood,
    scene: !!document.querySelector('.scene.is-open'),
    opened: !!document.querySelector('.redbox:not(.is-collapsed)'),
    files: document.querySelectorAll('.redbox__list .file').length,
    scrollH: l ? l.scrollHeight : 0,
    clientH: l ? l.clientHeight : 0,
    dom: document.querySelectorAll('*').length,
  };
});

// 装监听
await page.evaluate(() => {
  const w = window;
  w.__p = { long: [], frames: [], on: false };
  try {
    new PerformanceObserver((l) => { for (const e of l.getEntries()) if (w.__p.on) w.__p.long.push(e.duration); }).observe({ entryTypes: ['longtask'] });
  } catch { /* 不支持 */ }
  let last = performance.now();
  const tick = (t) => { if (w.__p.on) w.__p.frames.push(t - last); last = t; requestAnimationFrame(tick); };
  requestAnimationFrame(tick);
});
const mark = (on) => page.evaluate((v) => { window.__p.on = v; window.__p.frames = []; window.__p.long = []; }, on);
const stat = (f) => {
  const s = [...f].sort((a, b) => a - b);
  const q = (x) => (s.length ? Math.round(s[Math.min(s.length - 1, Math.floor(s.length * x))] * 10) / 10 : null);
  return { n: s.length, p50: q(0.5), p95: q(0.95), max: s.length ? Math.round(s[s.length - 1] * 10) / 10 : null };
};

// ---------- 测 A：列表滚动 2 秒 ×3 ----------
const As = [];
for (let r = 0; r < 3; r++) {
  await mark(true);
  const A = await page.evaluate(async () => {
    const l = document.querySelector('.redbox__list');
    const max = Math.max(0, l.scrollHeight - l.clientHeight);
    const t0 = performance.now();
    await new Promise((res) => {
      const step = (t) => {
        const k = (t - t0) / 2000;
        // 上下往复
        l.scrollTop = max * (0.5 - 0.5 * Math.cos(k * Math.PI * 4));
        if (k >= 1) res(); else requestAnimationFrame(step);
      };
      requestAnimationFrame(step);
    });
    const p = window.__p;
    return { frames: p.frames.slice(2), long: p.long.slice() };
  });
  await mark(false);
  As.push({
    frame: stat(A.frames),
    long: { n: A.long.length, sum: Math.round(A.long.reduce((a, b) => a + b, 0)), max: A.long.length ? Math.round(Math.max(...A.long)) : 0 },
  });
  await sleep(300);
}
const Aframe = { p50: As.map((x) => x.frame.p50).sort((a, b) => a - b)[1], p95: As.map((x) => x.frame.p95).sort((a, b) => a - b)[1], max: Math.max(...As.map((x) => x.frame.max)), n: As.reduce((a, x) => a + x.frame.n, 0) };
const Along = { n: As.reduce((a, x) => a + x.long.n, 0), sum: As.reduce((a, x) => a + x.long.sum, 0), max: Math.max(...As.map((x) => x.long.max)) };

// ---------- 测 B：开 / 合抽屉 ----------
const toggleTimed = async () => page.evaluate(async () => {
  const rail = document.querySelector('.redbox__rail');
  const head = document.querySelector('.redbox__head');
  const el = document.querySelector('.redbox');
  const wasCollapsed = el.classList.contains('is-collapsed');
  const btn = wasCollapsed ? rail : head;
  const t0 = performance.now();
  btn.click();
  // 同步重绘（含 store 广播）到此结束
  const t1 = performance.now();
  await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
  const t2 = performance.now();
  return { js: Math.round((t1 - t0) * 10) / 10, toFrame: Math.round((t2 - t0) * 10) / 10 };
});
const B = [];
for (let i = 0; i < 3; i++) { B.push(await toggleTimed()); await sleep(500); }
// ---------- 测 C：单次 tick ----------
await mark(true);
const C = [];
for (let i = 0; i < 4; i++) {
  C.push(await page.evaluate(async () => {
    const t0 = performance.now();
    await fetch('/api/cmd', { method: 'POST', body: JSON.stringify({ cmd: 'advance' }) }).then((r) => r.json());
    const t1 = performance.now();
    await new Promise((r) => requestAnimationFrame(() => requestAnimationFrame(r)));
    return { net: Math.round(t1 - t0), toFrame: Math.round(performance.now() - t0) };
  }));
  await sleep(300);
}
const Clong = await page.evaluate(() => ({ n: window.__p.long.length, sum: Math.round(window.__p.long.reduce((a, b) => a + b, 0)), max: window.__p.long.length ? Math.round(Math.max(...window.__p.long)) : 0 }));
const Cframe = stat(await page.evaluate(() => window.__p.frames));
await mark(false);

// ---------- 测 D：贵样式元素统计 ----------
const D = await page.evaluate(() => {
  const out = { backdrop: [], blend: [], filter: [], willchange: [], bigshadow: [], anim: [], total: 0 };
  const all = document.querySelectorAll('*');
  out.total = all.length;
  const vis = (el) => {
    const cs = getComputedStyle(el);
    if (cs.display === 'none' || cs.visibility === 'hidden') return false;
    const r = el.getBoundingClientRect();
    return r.width > 0 && r.height > 0;
  };
  const tag = (el) => `${el.tagName.toLowerCase()}${el.className && typeof el.className === 'string' ? '.' + el.className.trim().split(/\s+/).slice(0, 2).join('.') : ''}`;
  for (const el of all) {
    if (!vis(el)) continue;
    const cs = getComputedStyle(el);
    const r = el.getBoundingClientRect();
    const area = r.width * r.height;
    const vw = innerWidth * innerHeight;
    const big = area > vw * 0.2;
    if (cs.backdropFilter && cs.backdropFilter !== 'none') out.backdrop.push({ el: tag(el), f: cs.backdropFilter, area: Math.round(area / vw * 100) });
    if (cs.mixBlendMode && cs.mixBlendMode !== 'normal') out.blend.push({ el: tag(el), f: cs.mixBlendMode, area: Math.round(area / vw * 100) });
    if (cs.filter && cs.filter !== 'none') out.filter.push({ el: tag(el), f: cs.filter, area: Math.round(area / vw * 100) });
    if (cs.willChange && cs.willChange !== 'auto') out.willchange.push({ el: tag(el), f: cs.willChange, area: Math.round(area / vw * 100) });
    if (cs.animationName && cs.animationName !== 'none' && cs.animationIterationCount === 'infinite') out.anim.push({ el: tag(el), f: cs.animationName, area: Math.round(area / vw * 100) });
    if (cs.boxShadow && cs.boxShadow !== 'none' && big && /(\d+)px/.test(cs.boxShadow)) {
      const m = [...cs.boxShadow.matchAll(/(\d+(?:\.\d+)?)px/g)].map((x) => Number(x[1]));
      if (Math.max(...m) >= 16) out.bigshadow.push({ el: tag(el), area: Math.round(area / vw * 100), max: Math.max(...m) });
    }
  }
  return out;
});

const out = { label: LABEL, box: boxInfo, A: { frame: Aframe, long: Along, runs: As }, B, C: { samples: C, long: Clong, frame: Cframe }, D };
console.log(JSON.stringify(out, null, 1));
fs.writeFileSync(path.join(ROOT, 'tools', `_perf_redbox_${LABEL}.json`), JSON.stringify(out, null, 1));

if (SHOTS) {
  const dir = path.join(ROOT, 'shots', 't7');
  fs.mkdirSync(dir, { recursive: true });
  await page.evaluate(() => { const el = document.querySelector('.redbox'); if (el?.classList.contains('is-collapsed')) document.querySelector('.redbox__rail')?.click(); });
  await sleep(700);
  await page.screenshot({ path: path.join(dir, `${LABEL}-redbox-open.png`) });
  await page.evaluate(() => { const f = document.querySelector('.redbox__list .file'); if (f && !f.classList.contains('is-open')) f.click(); });
  await sleep(800);
  await page.screenshot({ path: path.join(dir, `${LABEL}-redbox-card.png`) });
}
await browser.close();
if (vite) { try { process.kill(-vite.pid); } catch { /* ignore */ } }
if (!srvDead) { try { process.kill(-srv.pid); } catch { /* ignore */ } }
process.exit(0);
