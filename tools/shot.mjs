// 截图脚本：Playwright 无头 Chromium，1920×1080。
// 用法：node tools/shot.mjs [--port 4173] [--only shell,scene,redbox]
// 静态服务 frontend/dist（并把 /assets 映射到仓库根的 assets，与 C++ 服务器行为一致）。
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import http from 'node:http';
import fs from 'node:fs';

const here = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(here, '..');
const DIST = path.join(ROOT, 'frontend', 'dist');
const ASSETS = path.join(ROOT, 'assets');
const OUT = path.join(ROOT, 'shots');

const require = createRequire(path.join(ROOT, 'frontend', 'package.json'));
const { chromium } = require('playwright');

const args = process.argv.slice(2);
const argOf = (name, fallback) => {
  const i = args.indexOf(`--${name}`);
  return i >= 0 && args[i + 1] ? args[i + 1] : fallback;
};
const PORT = Number(argOf('port', 4173));
const ONLY = argOf('only', '').split(',').filter(Boolean);

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.mjs': 'text/javascript; charset=utf-8',
  '.css': 'text/css; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.svg': 'image/svg+xml',
  '.png': 'image/png',
  '.jpg': 'image/jpeg',
  '.jpeg': 'image/jpeg',
  '.webp': 'image/webp',
  '.woff2': 'font/woff2',
  '.ico': 'image/x-icon',
};

function serve() {
  const server = http.createServer((req, res) => {
    const url = new URL(req.url ?? '/', 'http://localhost');
    let pathname = decodeURIComponent(url.pathname);
    if (pathname === '/' || pathname === '') pathname = '/index.html';
    // 先按 dist 找；/assets/* 再回退到仓库根的 assets（与 C++ 服务器一致）
    const candidates = [path.join(DIST, pathname)];
    if (pathname.startsWith('/assets/')) candidates.push(path.join(ASSETS, pathname.slice('/assets'.length)));
    const file = candidates.map((f) => path.normalize(f)).find((f) => (f.startsWith(DIST) || f.startsWith(ASSETS)) && fs.existsSync(f));
    if (!file) {
      res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' }).end('404');
      return;
    }
    fs.readFile(file, (err, data) => {
      if (err) {
        res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' }).end('404');
        return;
      }
      res.writeHead(200, { 'Content-Type': MIME[path.extname(file).toLowerCase()] ?? 'application/octet-stream', 'Cache-Control': 'no-store' });
      res.end(data);
    });
  });
  return new Promise((resolve) => server.listen(PORT, '127.0.0.1', () => resolve(server)));
}

const BASE = `http://127.0.0.1:${PORT}`;
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

async function openPage(browser, query) {
  const ctx = await browser.newContext({ viewport: { width: 1920, height: 1080 }, deviceScaleFactor: 1, locale: 'zh-CN' });
  const page = await ctx.newPage();
  const problems = [];
  page.on('pageerror', (e) => problems.push(`pageerror: ${e.message}`));
  page.on('console', (m) => {
    if (m.type() === 'error' && !/404|Failed to load resource/.test(m.text())) problems.push(`console: ${m.text()}`);
  });
  await page.goto(`${BASE}/${query}`, { waitUntil: 'load' });
  await page.waitForSelector('.shell:not([hidden])', { timeout: 15000 });
  await page.evaluate(() => document.fonts.ready);
  await sleep(1400); // 入场动画 + 推镜起步
  return { ctx, page, problems };
}

async function shot(page, name) {
  const file = path.join(OUT, name);
  await page.screenshot({ path: file, fullPage: false });
  console.log('  ✓', path.relative(ROOT, file));
}

async function main() {
  if (!fs.existsSync(path.join(DIST, 'index.html'))) {
    console.error('找不到 frontend/dist/index.html，请先运行 npm run build');
    process.exit(1);
  }
  fs.mkdirSync(OUT, { recursive: true });
  const server = await serve();
  const browser = await chromium.launch({ headless: true });
  const allProblems = [];
  const want = (k) => !ONLY.length || ONLY.includes(k);

  try {
    // 1. 外壳
    if (want('shell')) {
      console.log('外壳 ?mock=1');
      const { ctx, page, problems } = await openPage(browser, '?mock=1');
      await shot(page, '01-shell.png');
      allProblems.push(...problems);
      await ctx.close();
    }

    // 2. 场景层（开场页）
    if (want('scene')) {
      console.log('场景层 ?mock=1&scene=1');
      const { ctx, page, problems } = await openPage(browser, '?mock=1&scene=1');
      await page.waitForSelector('.scene.is-open .tbox');
      await sleep(3200); // 打字机走完第一页
      await shot(page, '02-scene.png');

      // 翻到对白页（说话人高亮）
      for (let i = 0; i < 4; i++) {
        await page.keyboard.press('Space');
        await sleep(160);
      }
      await page.keyboard.press('Space'); // 补完当前页
      await sleep(700);
      await shot(page, '04-scene-dialogue.png');

      // 翻到选项
      for (let i = 0; i < 14; i++) {
        if (await page.locator('.choices:not([hidden]) .choice').count()) break;
        await page.keyboard.press('Space');
        await sleep(140);
      }
      await sleep(900);
      await shot(page, '05-scene-options.png');

      // 日记弹窗
      await page.click('.qbtn[title^="日记"]');
      await sleep(700);
      await shot(page, '06-scene-diary.png');
      allProblems.push(...problems);
      await ctx.close();
    }

    // 3. 红盒子打开态
    if (want('redbox')) {
      console.log('红盒子打开态');
      const { ctx, page, problems } = await openPage(browser, '?mock=1');
      await page.click('.file >> nth=0');
      await sleep(700);
      await shot(page, '03-redbox.png');
      // 切到书房看一眼摘要卡
      await page.click('.room-tab >> nth=2');
      await sleep(700);
      await shot(page, '07-study.png');
      allProblems.push(...problems);
      await ctx.close();
    }
  } finally {
    await browser.close();
    server.close();
  }

  if (allProblems.length) {
    console.log('\n页面问题：');
    for (const p of allProblems) console.log('  !', p);
    process.exitCode = 1;
  } else {
    console.log('\n无页面错误。');
  }
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
