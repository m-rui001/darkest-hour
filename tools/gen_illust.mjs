// 批量生成关键场景的插画（CG）。原图放 shots/_gen_illust/，再转成 1920x1080 JPG 存进 assets/illust/。
// 用法: node tools/gen_illust.mjs [id ...] [--force]
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
// 密钥只从环境变量读，不写进仓库
const KEY = process.env.IMG_KEY;
if (!KEY) { console.error('请先设置环境变量 IMG_KEY（图片服务密钥）'); process.exit(1); }
const BASE = 'https://oneimg.cc/v1';
const MODEL = process.env.IMG_MODEL || 'gpt-image-2.6';
const OUT = path.join(ROOT, 'shots', '_gen_illust');
const PROMPT_FILES = ['_illust_prompts.json', '_illust_prompts2.json', '_illust_prompts3.json'].map((f) => path.join(ROOT, 'tools', f));
const PROMPTS = Object.assign({}, ...PROMPT_FILES.map((f) => (fs.existsSync(f) ? JSON.parse(fs.readFileSync(f, 'utf8')) : {})));
const args = process.argv.slice(2);
const force = args.includes('--force');
const ids = args.filter((a) => !a.startsWith('--'));
const list = ids.length ? ids : Object.keys(PROMPTS);

fs.mkdirSync(OUT, { recursive: true });
for (const id of list) {
  const prompt = PROMPTS[id];
  if (!prompt) { console.log(`${id}: 没有提示词`); continue; }
  const out = path.join(OUT, `${id}.png`);
  if (fs.existsSync(out) && !force) { console.log(`${id}: 已有，跳过`); continue; }
  const t0 = Date.now();
  try {
    const res = await fetch(`${BASE}/images/generations`, {
      method: 'POST',
      headers: { Authorization: `Bearer ${KEY}`, 'Content-Type': 'application/json' },
      body: JSON.stringify({ model: MODEL, prompt, n: 1, size_tier: '1k', aspect_ratio: '16:9', output_format: 'png', response_format: 'b64_json' }),
      signal: AbortSignal.timeout(180000),
    });
    if (!res.ok) { console.log(`${id}: HTTP ${res.status} ${(await res.text()).slice(0, 160)}`); continue; }
    const j = await res.json();
    const item = j.data?.[0];
    if (!item) { console.log(`${id}: 没有图片`); continue; }
    const buf = item.b64_json ? Buffer.from(item.b64_json, 'base64') : Buffer.from(await (await fetch(item.url)).arrayBuffer());
    fs.writeFileSync(out, buf);
    console.log(`${id}: 完成 ${(buf.length / 1024) | 0} KB，用时 ${((Date.now() - t0) / 1000) | 0}s`);
  } catch (e) {
    console.log(`${id}: 失败 ${String(e).slice(0, 140)}`);
  }
  await new Promise((r) => setTimeout(r, 1200));
}
