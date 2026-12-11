// 地图性能测量：拖动平移 / 滚轮缩放 / hover 扫过 / 不同 DPR / 一次 update()。
// node tools/perf_map.mjs --url http://localhost:5198 --label before [--dprs 1,1.5,2] [--shots]
//   --url    前端地址（默认 http://127.0.0.1:8798；用 vite dev 时传 http://localhost:5198）
//   --label  输出标签（写进 shots/t8/perf_<label>.json）
//   --dprs   要测的 devicePixelRatio 列表
//   --shots  顺便截三张图（默认视图 / 区域级放大 / 聚焦战区）到 shots/t8/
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
const URL_ = argOf('url', 'http://127.0.0.1:8798');
const LABEL = argOf('label', 'run');
const DPRS = argOf('dprs', '1,2').split(',').map(Number);
const SHOTS = args.includes('--shots');
const W = Number(argOf('w', 1600)), H = Number(argOf('h', 900));
const OUTDIR = path.join(ROOT, 'shots', 't8');
fs.mkdirSync(OUTDIR, { recursive: true });
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// 后端没起来就自己起一个（端口 8798）
const API = 'http://127.0.0.1:8798';
async function ensureBackend() {
  const up = async () => { try { return (await fetch(`${API}/api/state`)).ok; } catch { return false; } };
  if (await up()) return;
  const { spawn } = await import('node:child_process');
  const child = spawn(path.join(ROOT, 'core', 'build', 'darkest_hour.exe'), ['--port', '8798', '--no-prologue'], { cwd: ROOT, stdio: 'ignore', detached: true });
  child.unref();
  for (let i = 0; i < 40; i++) { await sleep(250); if (await up()) return; }
  throw new Error('后端没能起来（8798）');
}
await ensureBackend();

function installProbe() {
  const w = window;
  if (w.__probe) return;
  w.__probe = { frames: [], long: [], on: false, cr0: 0 };
  w.__mapSeg = {};
  w.__mapHoverSeg = {};
  try {
    new PerformanceObserver((l) => { for (const e of l.getEntries()) if (w.__probe.on) w.__probe.long.push(e.duration); }).observe({ entryTypes: ['longtask'] });
  } catch { /* 不支持 */ }
  let last = performance.now();
  const tick = (t) => { if (w.__probe.on) w.__probe.frames.push(t - last); last = t; requestAnimationFrame(tick); };
  requestAnimationFrame(tick);
}

const q = (sorted, x) => (sorted.length ? sorted[Math.min(sorted.length - 1, Math.floor(sorted.length * x))] : null);
const r1 = (v) => (v == null ? null : Math.round(v * 10) / 10);

async function boot(browser, dpr) {
  const ctx = await browser.newContext({ viewport: { width: W, height: H }, deviceScaleFactor: dpr });
  const page = await ctx.newPage();
  const errors = [];
  page.on('pageerror', (e) => errors.push('PAGEERROR ' + e.message));
  page.on('console', (m) => { if (m.type() === 'error') errors.push(m.text()); });
  page.on('response', (r) => { if (r.status() >= 400) errors.push(`${r.status()} ${r.url()}`); });
  await page.addInitScript(() => { try { localStorage.setItem('dh.ui.scale', '18'); } catch { /* 忽略 */ } });
  await page.goto(`${URL_}/?skiptitle`, { waitUntil: 'load' });
  await sleep(1800);
  // 字体被别的 agent 抢走后端时可能加载失败：重试一次
  for (let attempt = 0; attempt < 3; attempt++) {
    const bad = await page.evaluate(() => [...document.fonts].some((f) => f.status === 'error'));
    if (!bad) break;
    await ensureBackend();
    await sleep(500);
    await page.reload({ waitUntil: 'load' });
    await sleep(1800);
  }
  const cmd = async (b) => {
    for (let i = 0; i < 3; i++) {
      try {
        const r = await page.evaluate(async (x) => {
          const res = await fetch('/api/cmd', { method: 'POST', body: JSON.stringify(x) });
          const t = await res.text();
          try { return JSON.parse(t); } catch { return null; }
        }, b);
        return r;
      } catch { await ensureBackend(); await sleep(300); }
    }
    return null;
  };
  const state = async () => {
    for (let i = 0; i < 3; i++) {
      try {
        const r = await page.evaluate(async () => {
          const res = await fetch('/api/state');
          const t = await res.text();
          try { return JSON.parse(t); } catch { return null; }
        });
        if (r) return r;
      } catch { /* 重试 */ }
      await ensureBackend(); await sleep(300);
    }
    return { scene: null };
  };
  // 收掉开场场景
  for (let i = 0; i < 60; i++) {
    const s = await state();
    if (!s.scene) break;
    if (s.scene.step + 1 >= s.scene.steps && s.scene.options.length) {
      const o = s.scene.options.find((x) => !x.locked) ?? s.scene.options[0];
      await cmd({ cmd: 'choose', scene: s.scene.id, option: o.id });
    } else if (s.scene.can_skip) await cmd({ cmd: 'skip_scene' });
    else await cmd({ cmd: 'next' });
    await sleep(60);
  }
  await cmd({ cmd: 'debug', action: 'jump_date', date: '1940-06-15' });
  await sleep(500);
  for (let i = 0; i < 12; i++) {
    const open = await page.locator('.scene:not([hidden])').count();
    if (!open) break;
    const opts = await page.locator('.choices:not([hidden]) .choice__label').count();
    if (opts) await page.locator('.choices:not([hidden]) .choice__label').first().click();
    else await page.keyboard.press('Space');
    await sleep(200);
  }
  await page.evaluate(() => { [...document.querySelectorAll('.room-tab')][0]?.click(); });
  await sleep(1500);
  await page.evaluate(() => { document.querySelector('.theater-panel__close, .panel__close')?.click(); });
  await sleep(400);
  // 等字体、底图、地图数据全部到位（不然量到的是加载而不是交互）
  for (let i = 0; i < 60; i++) {
    const ok = await page.evaluate(() => {
      const st = document.querySelector('.mapc');
      const c = document.querySelector('.mapc__canvas');
      return !!st && st.dataset.synthetic === 'false' && Number(st.dataset.cacheRenders ?? 0) > 0 && c.width > 300
        && [...document.fonts].filter((f) => f.status === 'loaded').length > 0;
    });
    if (ok) break;
    await sleep(250);
  }
  await page.evaluate(() => document.fonts.ready);
  await sleep(800);
  // 热身：先拖一下、缩一下，把 JIT / 首次分配排除在测量之外
  {
    const r0 = await page.evaluate(() => { const r = document.querySelector('.mapc__canvas').getBoundingClientRect(); return { x: r.left, y: r.top, w: r.width, h: r.height }; });
    await page.mouse.move(r0.x + r0.w / 2, r0.y + r0.h / 2);
    await page.mouse.down();
    for (let i = 0; i < 20; i++) { await page.mouse.move(r0.x + r0.w / 2 - i * 6, r0.y + r0.h / 2 + i * 3); await sleep(8); }
    await page.mouse.up();
    for (let i = 0; i < 6; i++) { await page.mouse.wheel(0, i % 2 ? 120 : -120); await sleep(60); }
    await sleep(700);
  }
  // 探针：帧间隔 + 长任务 +（如果 MapCanvas 开了分段计时）draw 各阶段
  await page.evaluate(installProbe);
  const rect = await page.evaluate(() => {
    const c = document.querySelector('.mapc__canvas');
    const r = c.getBoundingClientRect();
    return { x: r.left, y: r.top, w: r.width, h: r.height, bw: c.width, bh: c.height };
  });
  if (rect.w < 100 || rect.bw <= 300) throw new Error(`地图画布没就绪：${JSON.stringify(rect)}（后端要带 --no-prologue）`);
  const start = async () => {
    await page.evaluate(installProbe);
    await page.evaluate(() => {
      const p = window.__probe;
      p.frames = []; p.long = []; p.on = true;
      p.cr0 = Number(document.querySelector('.mapc')?.dataset?.cacheRenders ?? 0);
      window.__mapSeg = {}; window.__mapHoverSeg = {};
    });
  };
  const stop = async () => {
    const r = await page.evaluate(() => {
      const p = window.__probe;
      p.on = false;
      const st = document.querySelector('.mapc');
      return {
        frames: p.frames.slice(1), long: p.long,
        drawMs: st?.dataset?.drawMs, cacheRenders: Number(st?.dataset?.cacheRenders ?? 0) - p.cr0,
        seg: window.__mapSeg && window.__mapSeg.n ? { ...window.__mapSeg } : null,
        hover: window.__mapHoverSeg && window.__mapHoverSeg.n ? { ...window.__mapHoverSeg } : null,
      };
    });
    const f = r.frames.slice().sort((a, b) => a - b);
    const seg = r.seg ? { n: r.seg.n, cache: r1(r.seg.cache / r.seg.n), blit: r1(r.seg.blit / r.seg.n), dyn: r1(r.seg.dyn / r.seg.n), total: r1((r.seg.total ?? 0) / r.seg.n), cacheSum: r1(r.seg.cache) } : null;
    const hov = r.hover ? { n: r.hover.n, hit: r1(r.hover.hit / r.hover.n) } : null;
    return {
      n: f.length,
      p50: r1(q(f, 0.5)), p95: r1(q(f, 0.95)), max: r1(f.length ? f[f.length - 1] : null),
      mean: r1(f.length ? f.reduce((a, b) => a + b, 0) / f.length : null),
      long: r.long.length, longMax: r1(r.long.length ? Math.max(...r.long) : 0),
      drawMs: r.drawMs, cacheRenders: r.cacheRenders, seg, hover: hov,
    };
  };
  return { ctx, page, errors, rect, start, stop, cmd };
}

async function testDrag(t) {
  const { page, rect } = t;
  const cx = rect.x + rect.w * 0.55, cy = rect.y + rect.h * 0.55;
  await page.mouse.move(cx, cy);
  await sleep(120);
  await t.start();
  await page.mouse.down();
  const N = 400;
  for (let i = 0; i < N; i++) {
    const a = (i / N) * Math.PI * 2;
    await page.mouse.move(cx + Math.cos(a) * 220 - 220, cy + Math.sin(a) * 160 - 160);
    await sleep(4);
  }
  await page.mouse.up();
  return await t.stop();
}

async function testZoom(t) {
  const { page, rect } = t;
  await page.mouse.move(rect.x + rect.w / 2, rect.y + rect.h / 2);
  await sleep(400);
  await t.start();
  const t0 = Date.now();
  let i = 0;
  while (Date.now() - t0 < 2000) {
    await page.mouse.wheel(0, i % 40 < 20 ? -120 : 120);
    i++;
    await sleep(45);
  }
  return await t.stop();
}

async function testHover(t) {
  const { page, rect } = t;
  // 30 个点扫过整个画布（每点停 60ms）
  const pts = [];
  for (let r = 0; r < 5; r++) for (let c = 0; c < 6; c++) {
    pts.push([rect.x + rect.w * (0.1 + 0.16 * c), rect.y + rect.h * (0.12 + 0.19 * r)]);
  }
  await page.mouse.move(pts[0][0], pts[0][1]);
  await sleep(300);
  await t.start();
  for (const [x, y] of pts) {
    await page.mouse.move(x, y, { steps: 6 });
    await sleep(60);
  }
  return await t.stop();
}

async function testUpdate(t) {
  // 一次后端 tick 之后地图刷新：让战局真的变（跳一天），量接下来 700ms 里的帧
  const { page } = t;
  await page.mouse.move(50, 50);
  await sleep(400);
  await t.start();
  await t.cmd({ cmd: 'debug', action: 'jump_date', date: '1940-06-16' });
  await sleep(700);
  return await t.stop();
}

const browser = await chromium.launch();
const out = { label: LABEL, url: URL_, viewport: [W, H], when: new Date().toISOString(), dpr: {} };
for (const dpr of DPRS) {
  const t = await boot(browser, dpr);
  const row = { canvasBacking: [t.rect.bw, t.rect.bh] };
  row.drag = await testDrag(t);
  row.zoom = await testZoom(t);
  row.hover = await testHover(t);
  row.update = await testUpdate(t);
  row.errors = t.errors.slice(0, 5);
  out.dpr[dpr] = row;
  if (SHOTS && dpr === DPRS[0]) {
    await t.page.screenshot({ path: path.join(OUTDIR, `${LABEL}_default.png`) });
    // 放大到区域级
    await t.page.evaluate(() => {
      const c = document.querySelector('.mapc__canvas');
      const r = c.getBoundingClientRect();
      for (let i = 0; i < 8; i++) c.dispatchEvent(new WheelEvent('wheel', { deltaY: -120, clientX: r.left + r.width / 2, clientY: r.top + r.height / 2, bubbles: true, cancelable: true }));
    });
    await sleep(1200);
    await t.page.screenshot({ path: path.join(OUTDIR, `${LABEL}_zoomed.png`) });
    // 聚焦某战区（点一个区域 → 战区高亮）
    await t.page.mouse.click(t.rect.x + t.rect.w * 0.5, t.rect.y + t.rect.h * 0.5);
    await sleep(900);
    await t.page.screenshot({ path: path.join(OUTDIR, `${LABEL}_focus.png`) });
  }
  await t.ctx.close();
}
await browser.close();
fs.writeFileSync(path.join(OUTDIR, `perf_${LABEL}.json`), JSON.stringify(out, null, 2));
const line = (name, r) => `${name.padEnd(7)} p50 ${String(r.p50).padStart(5)}  p95 ${String(r.p95).padStart(5)}  max ${String(r.max).padStart(6)}  long ${r.long}  帧数 ${String(r.n).padStart(4)}  缓存重画 ${r.cacheRenders}  draw ${r.seg ? `${r.seg.total}ms/帧 (静态层累计 ${r.seg.cacheSum}ms)` : '-'}`;
for (const [dpr, row] of Object.entries(out.dpr)) {
  console.log(`\n== DPR ${dpr}  画布 ${row.canvasBacking.join('x')} ==`);
  console.log(line('拖动', row.drag));
  console.log(line('缩放', row.zoom));
  console.log(line('hover', row.hover));
  console.log(line('update', row.update));
  for (const k of ['drag', 'zoom', 'hover', 'update']) {
    if (row[k].seg) console.log(`  ${k} draw 分段(ms/帧):`, JSON.stringify(row[k].seg));
    if (row[k].hover) console.log(`  ${k} hover 命中(ms/次):`, JSON.stringify(row[k].hover));
  }
  if (row.errors.length) console.log('  页面报错:', JSON.stringify(row.errors));
}
console.log(`\n写入 ${path.join(OUTDIR, `perf_${LABEL}.json`)}`);
